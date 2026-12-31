// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

///////////////////////////////////////////////////////////////////////////////
// Unit tests for FilterAcceptance — the Wächter–Biegler (θ, φ)-pair filter
// H-type acceptance strategy layered on the switching skeleton
// (SwitchingAcceptance).
//
// FilterAcceptance is concrete: it is exercised through the base's public
// template method is_iterate_acceptable(), observing the accept/reject verdict
// and the public accessors filter_size() / filter_entry() /
// successive_filter_rejections() / filter_resets(). To drive the filter's own
// (H-type) rules deterministically, every "H-type" call below passes
// predicted_reduction.objective = 0: the base's switching condition requires a
// strict descent direction (m_f > 0), so with m_f = 0 the switching test never
// fires and the trial is always routed to the H-type delegate — regardless of
// θ_min. F-type is driven separately with a descent-satisfying predicted
// reduction (see FilterFTypeAcceptDoesNotAugment).
//
// Every scenario's arithmetic is computed BY HAND (shown in the comments) from
// the rules documented in filter_acceptance.h:
//   (1a) acceptable-to-current: barrier ceiling
//          log10(φ_t − φ_c) > 5 + basval  (basval = 1 if |φ_c| ≤ 10, else
//          log10|φ_c|; only when φ_t > φ_c) ⇒ reject; then
//        θ_t ≤ (1−γ_θ)·θ_c  OR  φ_t ≤ φ_c − γ_φ·θ_c   (γ_θ = 1e-5, γ_φ = 1e-8)
//   (1b) acceptable-to-filter: an entry (φ_j, θ_j) blocks iff φ_t > φ_j AND
//        θ_t > θ_j (per-coordinate ≤ dominance)
//   (2)  augment (accepted H-type): store (φ_c − γ_φ·θ_c, (1−γ_θ)·θ_c), pruning
//        entries dominated by the new pair
//   (4)  reset heuristic (per-iteration): the counter advances once per ACCEPT
//        whose line search's last rejection was filter-caused; 5 such successive
//        iterations clear the filter, ≤ 5 times; an accept whose last rejection
//        was non-filter zeroes the run. A kMembership rejection is filter-caused
//        only when the speculatively-evaluated, type-appropriate progress test (Armijo for
//        an f-type trial, (1a) for an h-type one) PASSES — Ipopt-exact
//        attribution; the four AttributionFails* tests below walk this truth
//        table.
//
// UNITY RULE: anonymous namespace does not protect names against the unity
// build — every helper here is prefixed Filter* to stay globally unique across
// tests/cpp/ (grep-confirmed no other "Filter"-prefixed free helper exists).
///////////////////////////////////////////////////////////////////////////////

#include <algorithm>
#include <cmath>
#include <limits>
#include <stdexcept>

#include <gtest/gtest.h>

#include <hven/detail/ipm/globalization/filter_acceptance.h>

#include "ipm/support/progress_measures_test_utils.h"

namespace {

using hven::detail::FilterAcceptance;
using hven::detail::kFilterGammaPhi;
using hven::detail::kFilterGammaTheta;
using hven::detail::kFilterMaxResets;
using hven::detail::kFilterResetTrigger;
using hven::detail::kKappaResto;
using hven::detail::kThetaMaxFact;
using hven::detail::kThetaMinFact;
using HvenTest::pm;

// Priming: run the FIRST is_iterate_acceptable() so the base captures θ₀ and
// calls initialize_bounds(), WITHOUT the priming call touching the filter or
// the counters. The priming trial exceeds θ_max = 1e4·max(1, θ₀), so the base
// rejects it at the ceiling BEFORE the H-type delegate ever runs — the filter
// stays empty and the counters stay zero. Asserts the clean post-prime state.
void FilterPrimeCeilingReject(FilterAcceptance &a, double theta0) {
    const double above_theta_max = 1.0e4 * std::max(1.0, theta0) * 2.0;
    const bool ok = a.is_iterate_acceptable(pm(theta0, 0.0, 0.0), pm(above_theta_max, 0.0, 0.0),
                                            pm(0.0, 0.0, 0.0), 1.0, 1.0);
    EXPECT_FALSE(ok); // above θ_max ⇒ base rejects at the ceiling
    EXPECT_EQ(a.filter_size(), 0u);
    EXPECT_EQ(a.successive_filter_rejections(), 0);
    EXPECT_EQ(a.filter_resets(), 0);
}

// Convenience: an H-type call (m_f = 0) with explicit current/trial (θ, φ). φ is
// carried entirely in `objective` (auxiliary = 0), so φ = objective.
bool FilterHType(FilterAcceptance &a, double theta_current, double phi_current, double theta_trial,
                 double phi_trial) {
    return a.is_iterate_acceptable(pm(theta_current, phi_current, 0.0),
                                   pm(theta_trial, phi_trial, 0.0), pm(0.0, 0.0, 0.0), 1.0, 1.0);
}

// --- Reset-heuristic helpers (all assume the seed entry E = augment(θ_c=4.0,
// φ_c=20.0) ⇒ E = (φ_E ≈ 20, θ_E = (1−1e-5)·4 = 3.99996) is present, and that
// θ₀ was primed to 4.0 ⇒ θ_min = 1e-4·4 = 4e-4, θ_max = 4e4). The reset
// heuristic runs ONCE PER ACCEPT (reading the last rejection's cause), so these
// helpers separate the two events the truth table depends on.

// A MEMBERSHIP rejection: trial (θ_t = 50, φ_t = 30) is dominated by E
// (50 > 3.99996 AND 30 > ≈20) ⇒ rejected at membership (kMembership) ⇒ the last
// rejection is filter-caused. The counter is NOT touched (only accepts touch it).
void FilterMembershipReject(FilterAcceptance &a) {
    EXPECT_FALSE(FilterHType(a, 100.0, 100.0, 50.0, 30.0));
}

// An F-type ACCEPT (θ_c = 1e-5 ≤ θ_min, m_f = 0.01 ⇒ switching holds; Armijo
// passes; membership passes since (φ_t = 9.9999, θ_t = 1e-6) is not dominated by
// E). Runs the reset heuristic (advancing/zeroing the counter per the last
// rejection) but does NOT augment — the filter is left unchanged.
void FilterFTypeAccept(FilterAcceptance &a) {
    EXPECT_TRUE(a.is_iterate_acceptable(pm(1.0e-5, 10.0, 0.0), pm(1.0e-6, 9.9999, 0.0),
                                        pm(0.01, 0.01, 0.0), 1.0, 1.0));
}

// An F-type ARMIJO rejection (switching holds; membership passes; φ_t = 20 fails
// Armijo) ⇒ non-filter rejection (kArmijo) ⇒ last rejection is NOT filter-caused.
void FilterFTypeArmijoReject(FilterAcceptance &a) {
    EXPECT_FALSE(a.is_iterate_acceptable(pm(1.0e-5, 10.0, 0.0), pm(1.0e-6, 20.0, 0.0),
                                         pm(0.01, 0.01, 0.0), 1.0, 1.0));
}

// ===========================================================================
// Empty filter before the first accepted H-type step.
// ===========================================================================

TEST(FilterAcceptance, FilterEmptyBeforeFirstAccept) {
    FilterAcceptance a;
    EXPECT_EQ(a.filter_size(), 0u);
    FilterPrimeCeilingReject(a, /*theta0=*/4.0); // θ_max = 4e4; still empty
    EXPECT_EQ(a.filter_size(), 0u);
}

// ===========================================================================
// (1a) acceptable-to-current truth table (empty filter ⇒ (1b) always passes,
// so the verdict is exactly the (1a) result).
// ===========================================================================

// First margin (θ): θ_t ≤ (1−γ_θ)·θ_c. θ_c = 1.0 ⇒ (1−1e-5)·1 = 0.99999.
//   • θ_t = 0.5 ≤ 0.99999, φ increases but only mildly ⇒ ACCEPT via θ margin.
// φ_t = φ_c ⇒ no barrier-ceiling trip (φ_t > φ_c is false).
TEST(FilterAcceptance, AcceptableToCurrentThetaMarginAccepts) {
    FilterAcceptance a;
    FilterPrimeCeilingReject(a, 1.0);
    EXPECT_TRUE(FilterHType(a, /*θ_c=*/1.0, /*φ_c=*/10.0, /*θ_t=*/0.5, /*φ_t=*/10.0));
}

// Second margin (φ): φ_t ≤ φ_c − γ_φ·θ_c, with θ_t FAILING the first margin.
// θ_c = 1.0 ⇒ threshold θ = 0.99999; take θ_t = 2.0 (> 0.99999 ⇒ first fails).
// φ_c = 10.0, γ_φ·θ_c = 1e-8·1 = 1e-8 ⇒ φ threshold = 10 − 1e-8 = 9.99999999.
//   • φ_t = 9.0 ≤ 9.99999999 ⇒ ACCEPT via φ margin (φ_t < φ_c ⇒ no ceiling).
TEST(FilterAcceptance, AcceptableToCurrentPhiMarginAccepts) {
    FilterAcceptance a;
    FilterPrimeCeilingReject(a, 1.0);
    EXPECT_TRUE(FilterHType(a, /*θ_c=*/1.0, /*φ_c=*/10.0, /*θ_t=*/2.0, /*φ_t=*/9.0));
}

// Both margins FAIL ⇒ REJECT. θ_c = 1.0 ⇒ θ threshold = 0.99999,
// φ threshold = 9.99999999. Trial θ_t = 2.0 (> 0.99999) AND φ_t = 10.0
// (φ_t − φ_c = 0 > −1e-8 ⇒ φ margin fails). φ_t = φ_c ⇒ no ceiling trip.
TEST(FilterAcceptance, AcceptableToCurrentBothMarginsFailRejects) {
    FilterAcceptance a;
    FilterPrimeCeilingReject(a, 1.0);
    EXPECT_FALSE(FilterHType(a, /*θ_c=*/1.0, /*φ_c=*/10.0, /*θ_t=*/2.0, /*φ_t=*/10.0));
}

// θ-margin boundary is inclusive (≤). θ_c = 1.0 ⇒ threshold = (1−1e-5)·1 =
// 0.99999. Trial θ_t EXACTLY at threshold ⇒ ACCEPT (φ_t = φ_c ⇒ no ceiling).
TEST(FilterAcceptance, AcceptableToCurrentThetaBoundaryInclusive) {
    FilterAcceptance a;
    FilterPrimeCeilingReject(a, 1.0);
    const double threshold = (1.0 - kFilterGammaTheta) * 1.0; // 0.99999
    EXPECT_TRUE(FilterHType(a, /*θ_c=*/1.0, /*φ_c=*/10.0, /*θ_t=*/threshold, /*φ_t=*/10.0));
}

// ===========================================================================
// (1a) barrier-objective ceiling (obj_max_inc) truth table.
// ===========================================================================

// Ceiling trips (|φ_c| ≤ 10 ⇒ basval = 1, threshold = 5 + 1 = 6). φ_c = 0,
// φ_t = 1e7 ⇒ log10(1e7 − 0) = 7 > 6 ⇒ REJECT — even though θ_t = 0 would
// otherwise satisfy the θ margin (proving the ceiling is checked FIRST).
TEST(FilterAcceptance, BarrierCeilingRejectsLargeIncrease) {
    FilterAcceptance a;
    FilterPrimeCeilingReject(a, 1.0);
    EXPECT_FALSE(FilterHType(a, /*θ_c=*/1.0, /*φ_c=*/0.0, /*θ_t=*/0.0, /*φ_t=*/1.0e7));
}

// Just under the ceiling: φ_t = 1e6 ⇒ log10(1e6) = 6, NOT > 6 ⇒ ceiling passes;
// then θ_t = 0 ≤ (1−γ_θ)·1 = 0.99999 ⇒ ACCEPT. Contrast with the case above
// (same θ, one order of magnitude less φ growth).
TEST(FilterAcceptance, BarrierCeilingPassesModerateIncrease) {
    FilterAcceptance a;
    FilterPrimeCeilingReject(a, 1.0);
    EXPECT_TRUE(FilterHType(a, /*θ_c=*/1.0, /*φ_c=*/0.0, /*θ_t=*/0.0, /*φ_t=*/1.0e6));
}

// basval scaling: |φ_c| = 1000 > 10 ⇒ basval = log10(1000) = 3, threshold =
// 5 + 3 = 8. φ_c = −1000, φ_t = 1e9 ⇒ φ_t − φ_c = 1e9 + 1000 ≈ 1.000000001e9,
// log10 ≈ 9.0 > 8 ⇒ REJECT (θ_t = 0 would otherwise pass the θ margin).
TEST(FilterAcceptance, BarrierCeilingBasvalScalesWithReference) {
    FilterAcceptance a;
    FilterPrimeCeilingReject(a, 1.0);
    EXPECT_FALSE(FilterHType(a, /*θ_c=*/1.0, /*φ_c=*/-1000.0, /*θ_t=*/0.0, /*φ_t=*/1.0e9));
}

// ===========================================================================
// (2) augmentation stores the exact margined pair; (1b) dominance truth table.
// ===========================================================================

// One accepted H-type step augments with the CURRENT iterate's margined pair.
// current (θ_c = 4.0, φ_c = 20.0), trial (θ_t = 1.0, φ_t = 20.0):
//   (1a): θ_t = 1.0 ≤ (1−1e-5)·4 = 3.99996 ⇒ acceptable-to-current;
//   (1b): empty filter ⇒ acceptable ⇒ ACCEPT ⇒ augment.
// Stored pair (exact):
//   φ_add = φ_c − γ_φ·θ_c = 20 − 1e-8·4 = 20 − 4e-8
//   θ_add = (1−γ_θ)·θ_c   = (1−1e-5)·4 = 3.99996
TEST(FilterAcceptance, AugmentStoresExactMarginedPair) {
    FilterAcceptance a;
    FilterPrimeCeilingReject(a, 4.0);
    ASSERT_TRUE(FilterHType(a, /*θ_c=*/4.0, /*φ_c=*/20.0, /*θ_t=*/1.0, /*φ_t=*/20.0));
    ASSERT_EQ(a.filter_size(), 1u);
    const auto [phi_add, theta_add] = a.filter_entry(0);
    EXPECT_DOUBLE_EQ(phi_add, 20.0 - kFilterGammaPhi * 4.0);
    EXPECT_DOUBLE_EQ(theta_add, (1.0 - kFilterGammaTheta) * 4.0);
}

// Dominance verdict against a stored entry. After the augment above the filter
// holds one entry E = (φ_E = 20 − 4e-8, θ_E = 3.99996).
//   • A trial with φ_t > φ_E AND θ_t > θ_E is blocked by E ⇒ (1b) fails.
//     Use current (θ_c = 100, φ_c = 100) so (1a) passes via the θ margin
//     (θ_t = 50 ≤ (1−1e-5)·100 = 99.999) — isolating the (1b) rejection.
//     Trial (θ_t = 50 > 3.99996, φ_t = 30 > 20−4e-8) ⇒ dominated ⇒ REJECT.
TEST(FilterAcceptance, FilterEntryBlocksDominatedTrial) {
    FilterAcceptance a;
    FilterPrimeCeilingReject(a, 4.0);
    ASSERT_TRUE(FilterHType(a, 4.0, 20.0, 1.0, 20.0)); // seed E
    ASSERT_EQ(a.filter_size(), 1u);
    // φ_t = 30 > 20−4e-8 AND θ_t = 50 > 3.99996 ⇒ blocked by E.
    EXPECT_FALSE(FilterHType(a, /*θ_c=*/100.0, /*φ_c=*/100.0, /*θ_t=*/50.0, /*φ_t=*/30.0));
}

// Not dominated: a trial with θ_t ≤ θ_E (one coordinate ≤) is acceptable w.r.t.
// E even if φ_t > φ_E. E = (≈20, 3.99996). Trial θ_t = 2.0 ≤ 3.99996 ⇒ passes
// (1b). (1a): current (θ_c = 100, φ_c = 100), θ_t = 2.0 ≤ 99.999 ⇒ passes.
// ⇒ ACCEPT (and augments again — filter grows).
TEST(FilterAcceptance, FilterEntryAllowsTrialBelowInOneCoordinate) {
    FilterAcceptance a;
    FilterPrimeCeilingReject(a, 4.0);
    ASSERT_TRUE(FilterHType(a, 4.0, 20.0, 1.0, 20.0)); // seed E
    EXPECT_TRUE(FilterHType(a, /*θ_c=*/100.0, /*φ_c=*/100.0, /*θ_t=*/2.0, /*φ_t=*/30.0));
    EXPECT_EQ(a.filter_size(), 2u); // second accepted step augmented again
}

// Per-coordinate ≤ boundary: a trial EQUAL to E in the θ coordinate is
// acceptable (≤, not <). E = (≈20, θ_E = 3.99996). Trial θ_t = θ_E exactly,
// φ_t > φ_E ⇒ acceptable w.r.t. E (θ_t ≤ θ_E holds with equality).
// (1a): current (θ_c = 100, φ_c = 100), θ_t = 3.99996 ≤ 99.999 ⇒ passes.
TEST(FilterAcceptance, FilterDominanceBoundaryInclusive) {
    FilterAcceptance a;
    FilterPrimeCeilingReject(a, 4.0);
    ASSERT_TRUE(FilterHType(a, 4.0, 20.0, 1.0, 20.0)); // seed E
    const double theta_E = (1.0 - kFilterGammaTheta) * 4.0;
    EXPECT_TRUE(FilterHType(a, /*θ_c=*/100.0, /*φ_c=*/100.0, /*θ_t=*/theta_E, /*φ_t=*/30.0));
}

// ===========================================================================
// (2) augmentation prunes entries the new pair dominates.
// ===========================================================================

// Two augments where the second pair dominates the first ⇒ filter stays size 1
// and holds only the second. Augment order:
//   step 1: current (θ_c = 10, φ_c = 50) ⇒ E1 = (50 − 1e-8·10, (1−1e-5)·10)
//                                             = (50 − 1e-7, 9.9999)
//   step 2: current (θ_c = 5, φ_c = 20)  ⇒ E2 = (20 − 1e-8·5, (1−1e-5)·5)
//                                             = (20 − 5e-8, 4.99995)
// E2 dominates E1: φ_add(E2) = 20−5e-8 ≤ φ(E1) = 50−1e-7 AND
//   θ_add(E2) = 4.99995 ≤ θ(E1) = 9.9999 ⇒ E1 pruned. Filter = {E2}.
// Both steps must ACCEPT: use fresh current iterates that pass (1a) and are not
// blocked by the current filter contents.
//   step 1 trial (θ_t = 1, φ_t = 50): θ_t ≤ (1−1e-5)·10 = 9.9999 ⇒ (1a) ok;
//     empty filter ⇒ (1b) ok.
//   step 2 trial (θ_t = 1, φ_t = 20): θ_t ≤ (1−1e-5)·5 = 4.99995 ⇒ (1a) ok;
//     E1 = (≈50, 9.9999): θ_t = 1 ≤ 9.9999 ⇒ acceptable w.r.t. E1 ⇒ (1b) ok.
TEST(FilterAcceptance, AugmentPrunesDominatedEntries) {
    FilterAcceptance a;
    FilterPrimeCeilingReject(a, 10.0);
    ASSERT_TRUE(FilterHType(a, /*θ_c=*/10.0, /*φ_c=*/50.0, /*θ_t=*/1.0, /*φ_t=*/50.0));
    ASSERT_EQ(a.filter_size(), 1u);
    ASSERT_TRUE(FilterHType(a, /*θ_c=*/5.0, /*φ_c=*/20.0, /*θ_t=*/1.0, /*φ_t=*/20.0));
    ASSERT_EQ(a.filter_size(), 1u); // E1 pruned by E2
    const auto [phi_add, theta_add] = a.filter_entry(0);
    EXPECT_DOUBLE_EQ(phi_add, 20.0 - kFilterGammaPhi * 5.0);
    EXPECT_DOUBLE_EQ(theta_add, (1.0 - kFilterGammaTheta) * 5.0);
}

// Non-dominating second augment keeps both entries. E1 from (θ_c=5, φ_c=10);
// E2 from (θ_c=10, φ_c=5): E2 has SMALLER φ but LARGER θ than E1 ⇒ neither
// dominates the other ⇒ filter size grows to 2.
//   E1 = (10 − 5e-8, 4.99995), E2 = (5 − 1e-7, 9.9999).
//   E2 dominates E1? φ(E2)=5−1e-7 ≤ φ(E1)=10−5e-8 (yes) BUT
//     θ(E2)=9.9999 ≤ θ(E1)=4.99995 (no) ⇒ not dominated ⇒ E1 kept.
// step 2 trial (θ_t = 1, φ_t = 5): θ_t ≤ (1−1e-5)·10 = 9.9999 ⇒ (1a) ok;
//   E1: θ_t = 1 ≤ 4.99995 ⇒ acceptable w.r.t. E1 ⇒ (1b) ok.
TEST(FilterAcceptance, AugmentKeepsNonDominatedEntries) {
    FilterAcceptance a;
    FilterPrimeCeilingReject(a, 10.0);
    ASSERT_TRUE(FilterHType(a, /*θ_c=*/5.0, /*φ_c=*/10.0, /*θ_t=*/1.0, /*φ_t=*/10.0));
    ASSERT_EQ(a.filter_size(), 1u);
    ASSERT_TRUE(FilterHType(a, /*θ_c=*/10.0, /*φ_c=*/5.0, /*θ_t=*/1.0, /*φ_t=*/5.0));
    EXPECT_EQ(a.filter_size(), 2u); // neither dominates the other
}

// ===========================================================================
// (3) F-type accepted step does NOT augment.
// ===========================================================================

// θ₀ = 1.0 ⇒ θ_min = 1e-4·max(1,1) = 1e-4, θ_max = 1e4. First seed the filter
// with one entry via an accepted H-type step (filter_size 1). Then drive an
// F-type accept:
//   current θ = 1e-5 ≤ θ_min, m_f = 0.01 > 0 ⇒ switching tested:
//     lhs = 1·(0.01/1)^2.3 = 0.01^2.3 ≈ 2.511886e-05
//     rhs = 1·(1e-5)^1.1        ≈ 3.162278e-06 ⇒ lhs > rhs ⇒ switching HOLDS.
//   Armijo on φ = obj + aux: φ_trial = 9.9999 ≤ φ_current(10) − 1e-8·0.01
//     = 9.9999999999 ⇒ ACCEPT as F-type ⇒ register_accepted_step is called with
//     h_type = false (no augment) ⇒ filter_size stays 1.
TEST(FilterAcceptance, FTypeAcceptDoesNotAugment) {
    FilterAcceptance a;
    FilterPrimeCeilingReject(a, 1.0);
    // Seed one filter entry (H-type accept): θ_t = 0.5 ≤ (1−1e-5)·1 = 0.99999.
    ASSERT_TRUE(FilterHType(a, /*θ_c=*/1.0, /*φ_c=*/10.0, /*θ_t=*/0.5, /*φ_t=*/10.0));
    ASSERT_EQ(a.filter_size(), 1u);

    const bool ok = a.is_iterate_acceptable(pm(1.0e-5, 10.0, 0.0), pm(1.0e-6, 9.9999, 0.0),
                                            pm(0.01, 0.01, 0.0), 1.0, 1.0);
    EXPECT_TRUE(ok);                // F-type accept
    EXPECT_EQ(a.filter_size(), 1u); // untouched by the F-type step
}

// ===========================================================================
// W&B 2006 step A-7 (set_published_filter_augmentation; experimental
// ipm.line_search_alpha_min): after an accepted step the filter is augmented
// unless (19), read WITHOUT the θ_min gate, and (20) both hold at it. Acceptance
// (A-5.4) keeps its θ_min gate. Each case runs both settings: key = false is the
// v0.2.0 rule (every H-type accept augments), key = true the published one.
// θ₀ = 1 ⇒ θ_min = 1e-4. φ_c = 10 throughout; (19): α·(m_f/α)^2.3 > θ_c^1.1 at α = 1; m_f is
// predicted_reduction.objective (pm's second argument).
// ===========================================================================

// θ_c = 0.5 > θ_min, m_f = 1: (19) 1 > 0.5^1.1 = 0.467 holds; trial (θ 0.4, φ 9):
// (20) 9 ≤ 10 − 1e-8 holds. Acceptance is Case II (θ_c > θ_min): (18b)
// 9 ≤ 10 − 1e-8·0.5 ⇒ ACCEPT. A-7: (19) and (20) hold ⇒ the filter is unchanged
// under the published rule; v0.2.0 augmented it with (10 − 1e-8·0.5, (1 − 1e-5)·0.5).
TEST(FilterAcceptance, A7AboveThetaMinSwitchingAndArmijoHoldLeavesTheFilterUnchanged) {
    for (const bool key : {false, true}) {
        FilterAcceptance a;
        a.set_published_filter_augmentation(key);
        FilterPrimeCeilingReject(a, 1.0);
        EXPECT_TRUE(a.is_iterate_acceptable(pm(0.5, 10.0, 0.0), pm(0.4, 9.0, 0.0),
                                            pm(0.0, 1.0, 0.0), 1.0, 1.0))
            << "key " << key;
        EXPECT_EQ(a.filter_size(), key ? 0u : 1u) << "key " << key;
        if (!key) {
            const auto [phi_add, theta_add] = a.filter_entry(0);
            EXPECT_DOUBLE_EQ(phi_add, 10.0 - kFilterGammaPhi * 0.5);
            EXPECT_DOUBLE_EQ(theta_add, (1.0 - kFilterGammaTheta) * 0.5);
        }
        // The same accepted step through the solver's retraction pair: nothing to give back
        // under the key, the v0.2.0 entry otherwise.
        a.retract_last_acceptance();
        EXPECT_EQ(a.filter_size(), 0u) << "key " << key;
    }
}

// θ_c = 0.5 > θ_min. (a) m_f = 1, (19) holds; trial (θ 0.1, φ 10.5): (20) fails
// (10.5 > 10), (18a) 0.1 ≤ 0.499995 holds (φ ceiling: log10(0.5) < 6) ⇒ ACCEPT, augment.
// (b) m_f = 0.1: (19) 0.1^2.3 = 0.005 < 0.467 fails; trial (θ 0.4, φ 9): (20) would hold,
// (18b) holds ⇒ ACCEPT, augment. Both settings augment both: A-7 asks for (19) AND (20).
TEST(FilterAcceptance, A7AboveThetaMinAugmentsWhenSwitchingOrArmijoFails) {
    for (const bool key : {false, true}) {
        FilterAcceptance a;
        a.set_published_filter_augmentation(key);
        FilterPrimeCeilingReject(a, 1.0);
        EXPECT_TRUE(a.is_iterate_acceptable(pm(0.5, 10.0, 0.0), pm(0.1, 10.5, 0.0),
                                            pm(0.0, 1.0, 0.0), 1.0, 1.0))
            << "key " << key;
        ASSERT_EQ(a.filter_size(), 1u) << "key " << key;
        const auto [phi_add, theta_add] = a.filter_entry(0);
        EXPECT_DOUBLE_EQ(phi_add, 10.0 - kFilterGammaPhi * 0.5);
        EXPECT_DOUBLE_EQ(theta_add, (1.0 - kFilterGammaTheta) * 0.5);

        FilterAcceptance b;
        b.set_published_filter_augmentation(key);
        FilterPrimeCeilingReject(b, 1.0);
        EXPECT_TRUE(b.is_iterate_acceptable(pm(0.5, 10.0, 0.0), pm(0.4, 9.0, 0.0),
                                            pm(0.0, 0.1, 0.0), 1.0, 1.0))
            << "key " << key;
        EXPECT_EQ(b.filter_size(), 1u) << "key " << key;
    }
}

// θ_c = 1e-5 ≤ θ_min: acceptance and augmentation are the v0.2.0 ones under both settings.
// (a) m_f = 0.01: (19) 0.01^2.3 = 2.5e-5 > (1e-5)^1.1 = 3.2e-6 holds; trial (1e-6, 9.9999)
//     passes (20) ⇒ F-type ACCEPT, no augment.
// (b) m_f = 0.01, trial (1e-6, 20): (19) holds, (20) fails ⇒ REJECTED (Case I), although
//     (18a) 1e-6 ≤ 0.99999e-5 holds -- the θ_min gate of acceptance is unchanged.
// (c) m_f = 0: (19) fails; trial (1e-6, 10): (18a) holds ⇒ H-type ACCEPT, augment.
TEST(FilterAcceptance, A7AtOrBelowThetaMinIsTheV020Rule) {
    for (const bool key : {false, true}) {
        FilterAcceptance a;
        a.set_published_filter_augmentation(key);
        FilterPrimeCeilingReject(a, 1.0);
        EXPECT_TRUE(a.is_iterate_acceptable(pm(1.0e-5, 10.0, 0.0), pm(1.0e-6, 9.9999, 0.0),
                                            pm(0.0, 0.01, 0.0), 1.0, 1.0))
            << "key " << key;
        EXPECT_EQ(a.filter_size(), 0u) << "key " << key;
        EXPECT_FALSE(a.is_iterate_acceptable(pm(1.0e-5, 10.0, 0.0), pm(1.0e-6, 20.0, 0.0),
                                             pm(0.0, 0.01, 0.0), 1.0, 1.0))
            << "key " << key;
        EXPECT_EQ(a.filter_size(), 0u) << "key " << key;
        EXPECT_TRUE(FilterHType(a, 1.0e-5, 10.0, 1.0e-6, 10.0)) << "key " << key;
        ASSERT_EQ(a.filter_size(), 1u) << "key " << key;
        const auto [phi_add, theta_add] = a.filter_entry(0);
        EXPECT_DOUBLE_EQ(phi_add, 10.0 - kFilterGammaPhi * 1.0e-5);
        EXPECT_DOUBLE_EQ(theta_add, (1.0 - kFilterGammaTheta) * 1.0e-5);
    }
}

// The experimental ipm.filter_augment_above_theta_min clears the published flag: the two rules
// change the filter in exactly one case. Over a grid of accepted steps (current violation at,
// below and above θ_min = 1e-4; slopes m_f that fail and pass (19); trials that fail and pass (20);
// full and half steps; the round-off relaxation off and on), the published filter and the
// stricter one take the same acceptance verdict, and their filters differ exactly when θ_k >
// θ_min, the ungated (19) and (20) all hold: then the published one stays empty and the stricter
// one holds the current pair. (19) and (20) are evaluated here from their formulas, not read back.
TEST(FilterAcceptance, TheStricterRuleDiffersFromA7ExactlyAboveThetaMinWhenSwitchingAndArmijoHold) {
    using hven::detail::kArmijoEtaPhi;
    using hven::detail::kSwitchingDelta;
    using hven::detail::kSwitchingSPhi;
    using hven::detail::kSwitchingSTheta;
    const double phi_c = 10.0;
    int accepted = 0, differing = 0;
    for (const bool relax : {false, true})
        for (const double theta_c : {1.0e-5, 1.0e-4, 2.0e-4, 0.05, 0.5, 2.0})
            for (const double m_f : {0.0, 0.01, 0.1, 1.0, 3.0})
                for (const double alpha : {1.0, 0.5})
                    for (const double theta_ratio : {0.1, 0.9, 1.0})
                        for (const double dphi : {-2.0, -1.0e-3, 0.0, 0.5}) {
                            const double theta_t = theta_ratio * theta_c;
                            const double phi_t = phi_c + dphi;
                            FilterAcceptance published, stricter;
                            for (FilterAcceptance *f : {&published, &stricter}) {
                                f->set_roundoff_relaxation(relax);
                                FilterPrimeCeilingReject(*f, 1.0); // θ_min = 1e-4
                            }
                            published.set_published_filter_augmentation(true);
                            stricter.set_published_filter_augmentation(false);
                            ASSERT_TRUE(published.published_filter_augmentation());
                            ASSERT_FALSE(stricter.published_filter_augmentation());
                            const bool ok_p = published.is_iterate_acceptable(
                                pm(theta_c, phi_c), pm(theta_t, phi_t), pm(0.0, m_f), 1.0, alpha);
                            const bool ok_s = stricter.is_iterate_acceptable(
                                pm(theta_c, phi_c), pm(theta_t, phi_t), pm(0.0, m_f), 1.0, alpha);
                            SCOPED_TRACE(::testing::Message()
                                         << "relax " << relax << " theta_c " << theta_c << " m_f "
                                         << m_f << " alpha " << alpha << " theta_t " << theta_t
                                         << " phi_t " << phi_t);
                            ASSERT_EQ(ok_p, ok_s);
                            if (!ok_p) {
                                EXPECT_EQ(published.filter_size(), 0u);
                                EXPECT_EQ(stricter.filter_size(), 0u);
                                continue;
                            }
                            ++accepted;
                            const bool switching =
                                m_f > 0.0 &&
                                alpha * std::pow(m_f / alpha, kSwitchingSPhi) >
                                    kSwitchingDelta * std::pow(theta_c, kSwitchingSTheta);
                            const double armijo_rhs = phi_c - kArmijoEtaPhi * m_f;
                            const bool armijo =
                                relax ? (phi_t - phi_c) - (-kArmijoEtaPhi * m_f) <=
                                            10.0 * std::numeric_limits<double>::epsilon() *
                                                std::abs(phi_c)
                                      : phi_t <= armijo_rhs;
                            const bool above = theta_c > kThetaMinFact * 1.0;
                            // A-7: augment unless (19) and (20) hold. Stricter: also above θ_min.
                            const bool augment_published = !(switching && armijo);
                            const bool augment_stricter = !(!above && switching && armijo);
                            EXPECT_EQ(published.filter_size(), augment_published ? 1u : 0u);
                            EXPECT_EQ(stricter.filter_size(), augment_stricter ? 1u : 0u);
                            const bool the_case = above && switching && armijo;
                            EXPECT_EQ(augment_published != augment_stricter, the_case);
                            if (the_case) {
                                ++differing;
                                const auto [phi_add, theta_add] = stricter.filter_entry(0);
                                EXPECT_DOUBLE_EQ(phi_add, phi_c - kFilterGammaPhi * theta_c);
                                EXPECT_DOUBLE_EQ(theta_add, (1.0 - kFilterGammaTheta) * theta_c);
                            }
                        }
    // Non-vacuous: the grid reaches the case and the cases around it.
    EXPECT_GT(differing, 0);
    EXPECT_GT(accepted - differing, differing);
}

// ===========================================================================
// θ_max ceiling rejects before the filter (or the counters) is consulted.
// ===========================================================================

// θ₀ = 4.0 ⇒ θ_max = 1e4·4 = 4e4. Seed a filter entry, then present a trial
// above θ_max that WOULD be acceptable to the filter (θ_t small in the entry
// coordinate). The base rejects at the ceiling ⇒ verdict false, filter_size
// unchanged, and the successive-rejection counter untouched (the H-type
// delegate never runs).
TEST(FilterAcceptance, ThetaMaxCeilingRejectsBeforeFilter) {
    FilterAcceptance a;
    FilterPrimeCeilingReject(a, 4.0);
    ASSERT_TRUE(FilterHType(a, 4.0, 20.0, 1.0, 20.0)); // seed one entry
    ASSERT_EQ(a.filter_size(), 1u);
    ASSERT_EQ(a.successive_filter_rejections(), 0);

    const double over_max = 5.0e4; // > θ_max = 4e4
    EXPECT_FALSE(FilterHType(a, /*θ_c=*/100.0, /*φ_c=*/100.0, /*θ_t=*/over_max, /*φ_t=*/1.0));
    EXPECT_EQ(a.filter_size(), 1u);                 // ceiling reject ⇒ no augment
    EXPECT_EQ(a.successive_filter_rejections(), 0); // delegate never consulted
}

// ===========================================================================
// (4) reset heuristic — PER-ITERATION counter sequences (Ipopt-faithful). The
// heuristic runs once per ACCEPT, reading the cause of the last rejection in the
// line search that produced the accept: a filter-caused last rejection advances
// the successive-iteration counter, any other zeroes it.
// ===========================================================================

// Multiple filter-caused rejections within ONE line search (before the accept
// that ends it) count as ONE increment, not N — the counter is untouched by
// rejections and advances only on the accept.
TEST(FilterAcceptance, MultipleFilterRejectionsBeforeAcceptCountOnce) {
    FilterAcceptance a;
    FilterPrimeCeilingReject(a, 4.0);
    ASSERT_TRUE(FilterHType(a, 4.0, 20.0, 1.0, 20.0)); // seed E
    ASSERT_EQ(a.filter_size(), 1u);

    // Three membership rejections within one search (no accept between them).
    for (int i = 0; i < 3; ++i)
        FilterMembershipReject(a);
    EXPECT_EQ(a.successive_filter_rejections(), 0); // untouched until the accept

    // The single accept that ends the search advances the counter by ONE.
    FilterFTypeAccept(a);
    EXPECT_EQ(a.successive_filter_rejections(), 1);
    EXPECT_EQ(a.filter_size(), 1u); // F-type accept did not augment; E intact
}

// An iteration whose LAST rejection is a non-filter (F-type Armijo) rejection
// zeroes the streak on the next accept.
TEST(FilterAcceptance, ArmijoLastRejectionZeroesStreakOnAccept) {
    FilterAcceptance a;
    FilterPrimeCeilingReject(a, 4.0);
    ASSERT_TRUE(FilterHType(a, 4.0, 20.0, 1.0, 20.0)); // seed E

    // Three filter-caused iterations build the streak to 3.
    for (int i = 1; i <= 3; ++i) {
        FilterMembershipReject(a);
        FilterFTypeAccept(a);
        EXPECT_EQ(a.successive_filter_rejections(), i);
    }
    // An F-type Armijo rejection (non-filter) followed by an accept: the accept
    // reads last_rejection = false ⇒ streak zeroed.
    FilterFTypeArmijoReject(a);
    FilterFTypeAccept(a);
    EXPECT_EQ(a.successive_filter_rejections(), 0);
    EXPECT_EQ(a.filter_size(), 1u); // untouched (F-type accepts do not augment)
}

// ===========================================================================
// (4) reset heuristic — REJECTION-CAUSE ATTRIBUTION on a membership rejection.
// The base speculatively evaluates the type-appropriate progress test (
// Armijo for an f-type trial, the current-iterate test (1a) for an h-type
// one) on every kMembership rejection and hands the verdict to
// notify_trial_rejected() as trial_passed_progress_test; FilterAcceptance
// sets last_rejection_was_filter_ = trial_passed_progress_test for that
// cause (Ipopt-exact: a rejection is filter-caused only when that progress test PASSED).
// The four cases below walk the full truth table — H-type and F-type
// trials, each either failing membership ONLY (progress test passes ⇒ filter-caused)
// or failing BOTH membership AND the progress test (it fails ⇒ not filter-caused).
// ===========================================================================

// H-type, fails BOTH membership and (1a). Seed E = augment(θ_c=4, φ_c=20) =
// (φ_E ≈ 20 − 4e-8, θ_E = 3.99996), as in the tests above.
//   membership: trial (θ_t=50, φ_t=30); 50 > 3.99996 AND 30 > ≈20 ⇒ dominated.
//   (1a) with current (θ_c=10, φ_c=10), trial (θ_t=50, φ_t=30):
//     φ_t(30) > φ_c(10) ⇒ ceiling check: basval=1 (|φ_c|=10, not > 10),
//       log10(30−10)=log10(20)≈1.301 ≤ 5+1=6 ⇒ ceiling passes (no trip);
//     margin: θ_t=50 ≤ (1−1e-5)·10=9.9999? NO. φ_t−φ_c=20 ≤ −1e-8·10=−1e-7? NO.
//     Both margins fail ⇒ (1a) FAILS ⇒ trial_passed_progress_test = false.
// A streak of 1 is built first (via the fails-membership-only H-type case
// below) so the zeroing is visible: the following accept reads flag=false
// and resets the streak to 0, not 2 — the pre-fix code (kMembership ⇒
// unconditionally filter-caused) would have incremented here instead.
TEST(FilterAcceptance, AttributionFailsBothHTypeZeroesStreak) {
    FilterAcceptance a;
    FilterPrimeCeilingReject(a, 4.0);
    ASSERT_TRUE(FilterHType(a, 4.0, 20.0, 1.0, 20.0)); // seed E
    ASSERT_EQ(a.filter_size(), 1u);

    FilterMembershipReject(a); // fails-membership-only ⇒ flag true ⇒ streak 1
    FilterFTypeAccept(a);
    ASSERT_EQ(a.successive_filter_rejections(), 1);

    EXPECT_FALSE(FilterHType(a, /*θ_c=*/10.0, /*φ_c=*/10.0, /*θ_t=*/50.0, /*φ_t=*/30.0));
    FilterFTypeAccept(a);
    EXPECT_EQ(a.successive_filter_rejections(), 0); // zeroed, not incremented to 2
    EXPECT_EQ(a.filter_size(), 1u);                 // F-type accepts never augment; E intact
}

// H-type, fails membership ONLY. Same trial as FilterMembershipReject
// (θ_c=100, φ_c=100, θ_t=50, φ_t=30): membership fails (dominated by E, as
// above) but (1a) PASSES via the θ margin (θ_t=50 ≤ (1−1e-5)·100=99.999) ⇒
// trial_passed_progress_test = true ⇒ filter-caused ⇒ the following accept
// INCREMENTS the streak.
TEST(FilterAcceptance, AttributionFailsMembershipOnlyHTypeIncrementsStreak) {
    FilterAcceptance a;
    FilterPrimeCeilingReject(a, 4.0);
    ASSERT_TRUE(FilterHType(a, 4.0, 20.0, 1.0, 20.0)); // seed E
    ASSERT_EQ(a.successive_filter_rejections(), 0);

    FilterMembershipReject(a);
    FilterFTypeAccept(a);
    EXPECT_EQ(a.successive_filter_rejections(), 1); // incremented
    EXPECT_EQ(a.filter_size(), 1u);                 // F-type accept did not augment; E intact
}

// F-type, fails BOTH membership and Armijo. Switching holds (current
// θ_c=1e-5 ≤ θ_min=4e-4, m_f=0.01 > 0: lhs=0.01^2.3≈2.511886e-05 >
// rhs=(1e-5)^1.1≈3.162278e-06), so the speculative progress test is Armijo, not (1a).
// Trial (θ_t=50, φ_t=30): membership fails (dominated by seed E, same trial
// as the H-type case above) AND Armijo fails (φ_t=30 > φ_c(10) −
// 1e-8·0.01 ≈ 9.9999999999) ⇒ trial_passed_progress_test = false. As in the
// H-type case, a pre-built streak of 1 zeroes on the following accept.
TEST(FilterAcceptance, AttributionFailsBothFTypeZeroesStreak) {
    FilterAcceptance a;
    FilterPrimeCeilingReject(a, 4.0);
    ASSERT_TRUE(FilterHType(a, 4.0, 20.0, 1.0, 20.0)); // seed E

    FilterMembershipReject(a);
    FilterFTypeAccept(a);
    ASSERT_EQ(a.successive_filter_rejections(), 1);

    EXPECT_FALSE(a.is_iterate_acceptable(pm(1.0e-5, 10.0, 0.0), pm(50.0, 30.0, 0.0),
                                         pm(0.01, 0.01, 0.0), 1.0, 1.0));
    FilterFTypeAccept(a);
    EXPECT_EQ(a.successive_filter_rejections(), 0); // zeroed
    EXPECT_EQ(a.filter_size(), 1u);
}

// F-type, fails membership ONLY. Switching holds as above (same current/
// predicted_reduction), so the progress test is Armijo. Uses a SEPARATE, smaller seed
// E' = augment(θ_c=1, φ_c=1) = (φ_E' ≈ 0.99999999, θ_E' = 0.99999) (a fresh
// prime, θ₀=1.0) so a trial can be dominated by E' (large φ relative to
// φ_E') while still passing Armijo (small φ relative to φ_current=10):
// trial (θ_t=2.0, φ_t=5.0).
//   membership: θ_t=2.0 > 0.99999 AND φ_t=5.0 > 0.99999999 ⇒ dominated by E'.
//   Armijo: φ_t=5.0 ≤ φ_c(10) − 1e-8·0.01 ≈ 9.9999999999 ⇒ PASSES.
// ⇒ trial_passed_progress_test = true ⇒ filter-caused ⇒ the following accept
// INCREMENTS the (fresh) streak.
TEST(FilterAcceptance, AttributionFailsMembershipOnlyFTypeIncrementsStreak) {
    FilterAcceptance a;
    FilterPrimeCeilingReject(a, 1.0);
    ASSERT_TRUE(FilterHType(a, /*θ_c=*/1.0, /*φ_c=*/1.0, /*θ_t=*/0.5, /*φ_t=*/1.0)); // seed E'
    ASSERT_EQ(a.successive_filter_rejections(), 0);

    EXPECT_FALSE(a.is_iterate_acceptable(pm(1.0e-5, 10.0, 0.0), pm(2.0, 5.0, 0.0),
                                         pm(0.01, 0.01, 0.0), 1.0, 1.0));
    FilterFTypeAccept(a);
    EXPECT_EQ(a.successive_filter_rejections(), 1); // incremented
}

// Five consecutive filter-caused ITERATIONS (each: a filter-caused last
// rejection then an accept) clear the filter on the fifth accept and count one
// reset.
TEST(FilterAcceptance, FiveFilterCausedIterationsClearFilter) {
    FilterAcceptance a;
    FilterPrimeCeilingReject(a, 4.0);
    ASSERT_TRUE(FilterHType(a, 4.0, 20.0, 1.0, 20.0)); // seed E
    ASSERT_EQ(a.filter_size(), 1u);

    for (int iter = 1; iter <= kFilterResetTrigger; ++iter) {
        FilterMembershipReject(a); // filter-caused last rejection
        FilterFTypeAccept(a);      // accept advances / triggers the heuristic
        if (iter < kFilterResetTrigger) {
            EXPECT_EQ(a.successive_filter_rejections(), iter); // one per iteration
            EXPECT_EQ(a.filter_size(), 1u);                    // not cleared yet
            EXPECT_EQ(a.filter_resets(), 0);
        } else {
            EXPECT_EQ(a.filter_resets(), 1);                // cleared on the 5th accept
            EXPECT_EQ(a.successive_filter_rejections(), 0); // run zeroed
            EXPECT_EQ(a.filter_size(), 0u); // cleared (F-type accept did not re-augment)
        }
    }
}

// The cap holds: after kFilterMaxResets clears no further clear happens (a 6th
// reset never occurs). Each clear leaves an empty filter and the F-type accepts
// do not re-augment, so E is re-seeded before each fresh run of 5 iterations.
// After the cap, a further run of filter-caused iterations neither increments
// the reset count nor clears the re-seeded entry.
TEST(FilterAcceptance, ResetCapNeverExceeded) {
    FilterAcceptance a;
    FilterPrimeCeilingReject(a, 4.0);

    for (int r = 0; r < kFilterMaxResets; ++r) {
        ASSERT_TRUE(FilterHType(a, 4.0, 20.0, 1.0, 20.0)); // (re-)seed E
        ASSERT_EQ(a.filter_size(), 1u);
        for (int i = 1; i <= kFilterResetTrigger; ++i) {
            FilterMembershipReject(a);
            FilterFTypeAccept(a);
        }
        EXPECT_EQ(a.filter_size(), 0u); // cleared on the 5th accept
        EXPECT_EQ(a.filter_resets(), r + 1);
    }
    ASSERT_EQ(a.filter_resets(), kFilterMaxResets);

    // One more run of filter-caused iterations: the cap blocks any further clear.
    ASSERT_TRUE(FilterHType(a, 4.0, 20.0, 1.0, 20.0)); // re-seed E
    ASSERT_EQ(a.filter_size(), 1u);
    for (int i = 1; i <= kFilterResetTrigger + 3; ++i) {
        FilterMembershipReject(a);
        FilterFTypeAccept(a);
    }
    EXPECT_EQ(a.filter_resets(), kFilterMaxResets); // 6th reset never happened
    EXPECT_EQ(a.filter_size(), 1u);                 // entry survives (no clear)
}

// ===========================================================================
// reset() empties the filter and zeroes the counters; the next θ₀ re-arms.
// ===========================================================================

TEST(FilterAcceptance, ResetClearsEverythingAndReArms) {
    FilterAcceptance a;
    FilterPrimeCeilingReject(a, 4.0);
    ASSERT_TRUE(FilterHType(a, 4.0, 20.0, 1.0, 20.0)); // seed E
    ASSERT_EQ(a.filter_size(), 1u);
    // Two filter-caused iterations so the successive-iteration counter is > 0.
    for (int i = 1; i <= 2; ++i) {
        FilterMembershipReject(a);
        FilterFTypeAccept(a);
    }
    ASSERT_EQ(a.successive_filter_rejections(), 2);

    a.reset();
    EXPECT_EQ(a.filter_size(), 0u);
    EXPECT_EQ(a.successive_filter_rejections(), 0);
    EXPECT_EQ(a.filter_resets(), 0);

    // Re-arm on a new phase: prime with a new θ₀, then a fresh augment works.
    FilterPrimeCeilingReject(a, 2.0);
    ASSERT_TRUE(FilterHType(a, /*θ_c=*/2.0, /*φ_c=*/8.0, /*θ_t=*/1.0, /*φ_t=*/8.0));
    EXPECT_EQ(a.filter_size(), 1u);
    const auto [phi_add, theta_add] = a.filter_entry(0);
    EXPECT_DOUBLE_EQ(phi_add, 8.0 - kFilterGammaPhi * 2.0);
    EXPECT_DOUBLE_EQ(theta_add, (1.0 - kFilterGammaTheta) * 2.0);
}

// Under set_fixed_switching_bounds (experimental ipm.line_search_alpha_min) the clear budget is
// the phase's: a barrier-parameter reset() keeps the count, reset_phase() zeroes it. Off the key
// every reset() zeroes it (v0.2.0).
TEST(FilterAcceptance, ClearBudgetSpansThePhaseUnderFixedSwitchingBounds) {
    for (const bool key : {false, true}) {
        FilterAcceptance a;
        a.set_fixed_switching_bounds(key);
        FilterPrimeCeilingReject(a, 4.0);
        ASSERT_TRUE(FilterHType(a, 4.0, 20.0, 1.0, 20.0)); // seed E
        for (int i = 1; i <= kFilterResetTrigger; ++i) {
            FilterMembershipReject(a);
            FilterFTypeAccept(a);
        }
        ASSERT_EQ(a.filter_resets(), 1) << "key " << key;

        a.reset(); // a barrier-parameter event
        EXPECT_EQ(a.filter_resets(), key ? 1 : 0) << "key " << key;
        // The next acceptance test runs the lazy initialize_bounds (a ceiling reject, as in
        // FilterPrimeCeilingReject, whose zero-count check does not hold on the key).
        EXPECT_FALSE(a.is_iterate_acceptable(pm(4.0, 0.0, 0.0), pm(8.0e4, 0.0, 0.0),
                                             pm(0.0, 0.0, 0.0), 1.0, 1.0));
        EXPECT_EQ(a.filter_resets(), key ? 1 : 0) << "key " << key;

        a.reset_phase(); // a phase begin
        EXPECT_EQ(a.filter_resets(), 0) << "key " << key;
    }
}

// ===========================================================================
// The free-mode barrier hook (experimental ipm.acceptance_reset_on_free_mu): the
// stored pairs carry phi of an earlier barrier parameter and are discarded; the
// clear budget, the theta bounds and the stash are not touched.
// ===========================================================================

// BRITGAS, iteration 82 -> 83 (the measured stall, ipm-diag FINDING 4): an H-type
// accept at mu = 1e-12 stored the margined pair of (theta = 4.18e-5,
// phi = -1.2571e-7); the governor's free mode then raised mu to 8.727e-10, at which
// the current point reads (theta = 5.2e-2, phi = 1.45e-7) -- inside the stale
// filter, so every trial that improves on the current point in one coordinate
// only is dominated by the stored pair. After the hook the same trial is accepted.
TEST(FilterAcceptance, FreeModeHookDiscardsTheStaleBarrierHistory) {
    FilterAcceptance a;
    FilterPrimeCeilingReject(a, 4.18e-5);
    ASSERT_TRUE(FilterHType(a, 4.18e-5, -1.2571e-7, 4.0e-5, -1.2571e-7)); // seed at mu = 1e-12
    ASSERT_EQ(a.filter_size(), 1u);
    // mu moved: the current point and a trial that reduces theta by 1 % at a slightly
    // lower phi -- acceptable to the current point, dominated by the stale pair.
    for (double scale = 1.0; scale >= 1e-12; scale *= 0.5)
        EXPECT_FALSE(
            FilterHType(a, 5.2e-2, 1.45e-7, 5.2e-2 * (1.0 - 1e-2 * scale), 1.45e-7 - 1e-9 * scale))
            << "rung " << scale;
    EXPECT_TRUE(a.reset_barrier_history());
    EXPECT_EQ(a.filter_size(), 0u);
    EXPECT_TRUE(FilterHType(a, 5.2e-2, 1.45e-7, 5.2e-2 * (1.0 - 1e-2), 1.45e-7 - 1e-9));
    EXPECT_TRUE(a.reset_barrier_history()) << "the H-type accept stored the current pair";
    EXPECT_EQ(a.filter_size(), 0u);
    EXPECT_FALSE(a.reset_barrier_history()) << "nothing stored: nothing discarded";
}

TEST(FilterAcceptance, FreeModeHookKeepsTheClearBudgetAndTheThetaBounds) {
    FilterAcceptance a;
    FilterPrimeCeilingReject(a, 4.0);
    ASSERT_TRUE(FilterHType(a, 4.0, 20.0, 1.0, 20.0)); // seed E
    for (int i = 1; i <= kFilterResetTrigger; ++i) {
        FilterMembershipReject(a);
        FilterFTypeAccept(a);
    }
    ASSERT_EQ(a.filter_resets(), 1); // the heuristic cleared once
    ASSERT_TRUE(FilterHType(a, 4.0, 20.0, 1.0, 20.0));
    FilterMembershipReject(a);
    FilterFTypeAccept(a);
    ASSERT_EQ(a.successive_filter_rejections(), 1);
    const double theta_min = a.theta_min();
    const double theta_max = a.theta_max();

    EXPECT_TRUE(a.reset_barrier_history());
    EXPECT_EQ(a.filter_size(), 0u);
    EXPECT_EQ(a.successive_filter_rejections(), 0) << "the streak referred to the gone entries";
    EXPECT_EQ(a.filter_resets(), 1) << "the clear budget is neither consumed nor replenished";
    EXPECT_EQ(a.theta_min(), theta_min);
    EXPECT_EQ(a.theta_max(), theta_max);
    // The bounds stay initialized: a trial above the old theta_max is still refused at the
    // ceiling (a reset() would re-arm theta_0 from the next current point instead).
    EXPECT_FALSE(FilterHType(a, 1e6, 20.0, theta_max * 1.5, 20.0));
}

TEST(FilterRestoration, FreeModeHookKeepsTheStash) {
    FilterAcceptance a;
    FilterPrimeCeilingReject(a, 4.0);
    ASSERT_TRUE(FilterHType(a, 4.0, 20.0, 1.0, 20.0));
    a.notify_switch_to_feasibility(pm(2.0, 15.0, 0.0));
    const std::size_t stashed = a.stashed_filter_size();
    ASSERT_GT(stashed, 0u);
    a.reset_barrier_history();
    EXPECT_TRUE(a.in_feasibility_phase());
    EXPECT_EQ(a.stashed_filter_size(), stashed);
}

// θ_min/θ_max across a restoration phase (v0.2.1). The nested l1 phase's first iterate is
// feasible for its own problem (θ₀ = 0), so the phase derives θ_max = 1e4; the original problem
// stood at θ₀ = 5e4 (θ_max = 5e8). With set_restore_switching_bounds_on_return the return puts
// the original pair back, and a trial of the original problem at θ = 1.5e4 -- an h-type
// reduction from 2e4, acceptable to the restored filter (its exit entry is at θ ≈ 2e4) -- is no
// longer refused at the phase's ceiling.
TEST(FilterRestoration, ReturnPutsTheOriginalThetaBoundsBack) {
    FilterAcceptance a;
    a.set_restore_switching_bounds_on_return(true);
    FilterPrimeCeilingReject(a, 5.0e4);
    a.notify_switch_to_feasibility(pm(5.0e4, 0.0, 0.0));
    FilterPrimeCeilingReject(a, 0.0);
    EXPECT_EQ(a.theta_max(), kThetaMaxFact) << "the phase derives its own pair";
    a.notify_switch_to_optimality(pm(2.0e4, 0.0, 0.0));
    EXPECT_EQ(a.theta_min(), kThetaMinFact * 5.0e4);
    EXPECT_EQ(a.theta_max(), kThetaMaxFact * 5.0e4);
    EXPECT_TRUE(FilterHType(a, 2.0e4, 0.0, 1.5e4, 0.0));
}

// Not asked (the proximal switch off the experimental `ipm.line_search_alpha_min`): the phase's
// pair stays in force after the return, as in v0.2.0.
TEST(FilterRestoration, ReturnKeepsThePhasesThetaBoundsWhenNotAsked) {
    FilterAcceptance a;
    FilterPrimeCeilingReject(a, 5.0e4);
    a.notify_switch_to_feasibility(pm(5.0e4, 0.0, 0.0));
    FilterPrimeCeilingReject(a, 0.0);
    a.notify_switch_to_optimality(pm(2.0e4, 0.0, 0.0));
    EXPECT_EQ(a.theta_max(), kThetaMaxFact);
    EXPECT_FALSE(FilterHType(a, 2.0e4, 0.0, 1.5e4, 0.0));
}

// Under set_fixed_switching_bounds (experimental `ipm.line_search_alpha_min`) each
// phase keeps its pair across mu events: the original problem's from θ₀ = 5e4, the restoration
// phase's own from its θ₀ = 0 (Ipopt's restoration acceptor is initialized per restoration
// call); the return restores the original pair and reset_phase() derives a new one.
TEST(FilterRestoration, FixedBoundsHoldPerPhaseAcrossMuEvents) {
    for (const double factor : {kThetaMaxFact, 1.0}) {
        SCOPED_TRACE(factor);
        FilterAcceptance a(factor);
        a.set_fixed_switching_bounds(true);
        a.set_restore_switching_bounds_on_return(true);
        FilterPrimeCeilingReject(a, 5.0e4);
        a.reset();
        FilterHType(a, 3.0, 0.0, 2.0, 0.0);
        EXPECT_EQ(a.theta_max(), factor * 5.0e4);
        a.notify_switch_to_feasibility(pm(2.0e4, 0.0, 0.0));
        FilterPrimeCeilingReject(a, 0.0);
        a.reset();
        FilterHType(a, 3.0, 0.0, 2.0, 0.0);
        EXPECT_EQ(a.theta_max(), factor) << "the phase's own pair, kept across its mu event";
        a.notify_switch_to_optimality(pm(2.0e4, 0.0, 0.0));
        EXPECT_EQ(a.theta_max(), factor * 5.0e4);
        a.reset_phase();
        FilterPrimeCeilingReject(a, 2.0);
        EXPECT_EQ(a.theta_max(), factor * 2.0);
    }
}

TEST(FilterAcceptance, FactorOneAllowsSufficientProgressAtTheCeiling) {
    FilterAcceptance a(1.0);
    a.set_roundoff_relaxation(true);
    constexpr double start = 2.0;
    const double above = std::nextafter(start, std::numeric_limits<double>::infinity());
    EXPECT_FALSE(FilterHType(a, start, 1.0, above, 0.0));
    EXPECT_FALSE(FilterHType(a, start, 1.0, start, 1.0));
    EXPECT_TRUE(FilterHType(a, start, 1.0, start, 0.0));
    EXPECT_EQ(a.theta_max(), start);
}

// ===========================================================================
// Restoration-exit test (Ipopt IpRestoConvCheck / IpRestoFilterConvCheck):
//   θ_trial ≤ max(kKappaResto·θ_ref, restoration_constraint_tol_)   (Tmax floor)
//   AND acceptable to the PRESERVED (stashed) optimality filter
//   AND acceptable w.r.t. the preserved entry pair (= reference, margined).
// The stash is set up via notify_switch_to_feasibility(entry); the entry point
// and the exit test's `reference` are the same frozen point.
// ===========================================================================

// All three clauses pass; the relative floor 0.9·θ_ref dominates the tolerance
// floor. entry/reference = (θ=1, φ=10) ⇒ floor = max(0.9·1, 1e-6) = 0.9. Trial
// (θ=0.5, φ=9): 0.5 ≤ 0.9; not blocked by the stash (φ=9 < entry φ≈10); θ margin
// 0.5 ≤ (1−γθ)·1 ⇒ acceptable-to-reference. ⇒ EXIT.
TEST(FilterRestoration, ExitAllClausesPassRelativeFloorDominates) {
    FilterAcceptance a;
    a.notify_switch_to_feasibility(pm(1.0, 10.0, 0.0));
    EXPECT_TRUE(a.is_infeasibility_sufficiently_reduced(pm(1.0, 10.0, 0.0), pm(0.5, 9.0, 0.0)));
}

// Relative floor rejects independently. Same setup; trial θ = kKappaResto +
// 0.05 = 0.95 > 0.9 = floor ⇒ FALSE, even though the stash does not block it
// and the θ margin (0.95 ≤ 0.99999) would pass acceptable-to-reference.
TEST(FilterRestoration, ExitRelativeFloorRejects) {
    FilterAcceptance a;
    a.notify_switch_to_feasibility(pm(1.0, 10.0, 0.0));
    EXPECT_FALSE(a.is_infeasibility_sufficiently_reduced(pm(1.0, 10.0, 0.0),
                                                         pm(kKappaResto + 0.05, 9.0, 0.0)));
}

// Tolerance floor waives the relative test when θ_ref is tiny. entry/reference =
// (θ=1e-9, φ=10) ⇒ 0.9·1e-9 = 9e-10 < 1e-6 (default tol) ⇒ floor = 1e-6. Trial
// (θ=5e-7, φ=9): 5e-7 ≤ 1e-6 (waived — note 5e-7 > 9e-10, so the relative test
// alone would reject); stash does not block (φ=9 < ≈10); acceptable-to-reference
// via the φ margin (9−10 = −1 ≤ −γφ·1e-9). ⇒ EXIT.
TEST(FilterRestoration, ExitToleranceFloorWaivesRelativeWhenRefTiny) {
    FilterAcceptance a;
    a.notify_switch_to_feasibility(pm(1.0e-9, 10.0, 0.0));
    EXPECT_TRUE(
        a.is_infeasibility_sufficiently_reduced(pm(1.0e-9, 10.0, 0.0), pm(5.0e-7, 9.0, 0.0)));
}

// With the injected tolerance driven below the relative target, the floor no
// longer waives: floor = max(9e-10, 1e-15) = 9e-10, and trial θ = 5e-7 > 9e-10
// ⇒ FALSE. Proves the exit floor reads the injected constraint tolerance.
TEST(FilterRestoration, ExitTinyInjectedTolDoesNotWaive) {
    FilterAcceptance a;
    a.set_restoration_constraint_tol(1.0e-15);
    a.notify_switch_to_feasibility(pm(1.0e-9, 10.0, 0.0));
    EXPECT_FALSE(
        a.is_infeasibility_sufficiently_reduced(pm(1.0e-9, 10.0, 0.0), pm(5.0e-7, 9.0, 0.0)));
}

// Three-way AND: the STASHED optimality filter rejects a trial that passes the
// floor AND acceptable-to-reference. Seed the optimality filter with a small
// dominating entry E_seed = augment(θ_c=0.1, φ_c=0.1) = (0.1−1e-9, 0.0999990)
// BEFORE switching, so the stash holds {E_seed, entry_pair}. Trial (θ=0.5, φ=5):
//   floor: 0.5 ≤ 0.9 ✓ (reference θ=1);
//   acceptable-to-reference: θ=0.5 ≤ 0.99999 ✓;
//   stash: E_seed blocks (φ=5 > 0.1−1e-9 AND θ=0.5 > 0.0999990) ⇒ NOT acceptable
//   ⇒ FALSE. Contrast ExitAllClausesPassRelativeFloorDominates (same floor and
//   acceptable-to-reference, no dominating stash entry ⇒ EXIT).
TEST(FilterRestoration, ExitStashedFilterRejectsOtherwisePassingTrial) {
    FilterAcceptance a;
    FilterPrimeCeilingReject(a, 1.0);
    ASSERT_TRUE(FilterHType(a, /*θ_c=*/0.1, /*φ_c=*/0.1, /*θ_t=*/0.05, /*φ_t=*/0.1)); // seed E_seed
    ASSERT_EQ(a.filter_size(), 1u);

    a.notify_switch_to_feasibility(pm(1.0, 10.0, 0.0));
    ASSERT_EQ(a.stashed_filter_size(), 2u); // E_seed + entry_pair
    ASSERT_EQ(a.filter_size(), 0u);         // working filter reinitialized fresh

    EXPECT_FALSE(a.is_infeasibility_sufficiently_reduced(pm(1.0, 10.0, 0.0), pm(0.5, 5.0, 0.0)));
}

// The nested l1 phase's return test is Ipopt's TestOrigProgress, which tests the frozen entry
// iterate with IsAcceptableToCurrentIterate(..., called_from_restoration = true): no barrier-
// objective ceiling. Entry/reference (θ=1, φ=10); trial (θ=0.5, φ=1e9): log10(1e9 − 10) ≈ 9 >
// 5 + 1 would trip the ceiling, but floor (0.5 ≤ 0.9), stash (θ below the entry pair) and the θ
// margin (0.5 ≤ 0.99999) all pass ⇒ EXIT under the nested test; the other callers keep it.
TEST(FilterRestoration, TheNestedReturnTestHasNoBarrierObjectiveCeiling) {
    for (const bool nested : {false, true}) {
        SCOPED_TRACE(nested);
        FilterAcceptance a;
        a.set_nested_return_test(nested);
        a.notify_switch_to_feasibility(pm(1.0, 10.0, 0.0));
        EXPECT_EQ(a.is_infeasibility_sufficiently_reduced(pm(1.0, 10.0, 0.0), pm(0.5, 1.0e9, 0.0)),
                  nested);
    }
}

// The nested return test has no kappa_resto floor of its own: the solver applies Ipopt's on the
// max-norm. Entry/reference (θ=1, φ=10); trial (θ=0.95, φ=9): above the floor 0.9, but the stash
// (φ below the entry pair) and the θ margin (0.95 ≤ 0.99999) pass ⇒ EXIT only under the nested
// test (contrast ExitRelativeFloorRejects).
TEST(FilterRestoration, TheNestedReturnTestLeavesTheKappaRestoTestToTheSolver) {
    for (const bool nested : {false, true}) {
        SCOPED_TRACE(nested);
        FilterAcceptance a;
        a.set_nested_return_test(nested);
        a.notify_switch_to_feasibility(pm(1.0, 10.0, 0.0));
        EXPECT_EQ(a.is_infeasibility_sufficiently_reduced(pm(1.0, 10.0, 0.0),
                                                          pm(kKappaResto + 0.05, 9.0, 0.0)),
                  nested);
    }
}

// ===========================================================================
// Stash / restore round-trip. Entry augments + stashes the optimality filter,
// reinitializing fresh working state; exit restores it and augments with the
// exit pair (Uno adds at both transitions).
// ===========================================================================

TEST(FilterRestoration, StashRestoreRoundTrip) {
    FilterAcceptance a;
    // Entry (θ=2, φ=8): entry_pair = (8−2e-8, 1.99998).
    a.notify_switch_to_feasibility(pm(2.0, 8.0, 0.0));
    EXPECT_TRUE(a.in_feasibility_phase());
    EXPECT_EQ(a.filter_size(), 0u);         // working state fresh in between
    ASSERT_EQ(a.stashed_filter_size(), 1u); // optimality filter preserved
    {
        const auto [phi_s, theta_s] = a.stashed_filter_entry(0);
        EXPECT_DOUBLE_EQ(phi_s, 8.0 - kFilterGammaPhi * 2.0);
        EXPECT_DOUBLE_EQ(theta_s, (1.0 - kFilterGammaTheta) * 2.0);
    }

    // Exit (θ=0.5, φ=20): exit_pair = (20−5e-9, 0.499995); φ=20 > 8 ⇒ it does not
    // dominate the entry pair, so both survive ⇒ restored filter size 2.
    a.notify_switch_to_optimality(pm(0.5, 20.0, 0.0));
    EXPECT_FALSE(a.in_feasibility_phase());
    ASSERT_EQ(a.filter_size(), 2u);
    {
        const auto [phi0, theta0] = a.filter_entry(0); // preserved entry pair
        EXPECT_DOUBLE_EQ(phi0, 8.0 - kFilterGammaPhi * 2.0);
        EXPECT_DOUBLE_EQ(theta0, (1.0 - kFilterGammaTheta) * 2.0);
        const auto [phi1, theta1] = a.filter_entry(1); // exit pair added
        EXPECT_DOUBLE_EQ(phi1, 20.0 - kFilterGammaPhi * 0.5);
        EXPECT_DOUBLE_EQ(theta1, (1.0 - kFilterGammaTheta) * 0.5);
    }
}

// The nested l1 return adds no exit pair (WB06 Algorithm A step A-9: only the entry pair is
// added; Ipopt adds nothing on the return). Same transitions as StashRestoreRoundTrip: under the
// nested return the restored filter holds the entry pair alone; otherwise the exit pair too.
TEST(FilterRestoration, TheNestedReturnAddsNoExitPair) {
    for (const bool nested : {false, true}) {
        SCOPED_TRACE(nested);
        FilterAcceptance a;
        a.set_nested_return_test(nested);
        a.notify_switch_to_feasibility(pm(2.0, 8.0, 0.0));
        a.notify_switch_to_optimality(pm(0.5, 20.0, 0.0));
        ASSERT_EQ(a.filter_size(), nested ? 1u : 2u);
        const auto [phi0, theta0] = a.filter_entry(0);
        EXPECT_DOUBLE_EQ(phi0, 8.0 - kFilterGammaPhi * 2.0);
        EXPECT_DOUBLE_EQ(theta0, (1.0 - kFilterGammaTheta) * 2.0);
    }
}

// ===========================================================================
// Phase-transition mis-wiring guards: a second entry without an
// intervening exit would run `stashed_filter_ = filter_` while filter_ holds
// the FEASIBILITY working filter, silently clobbering the preserved
// optimality stash; an exit without a preceding entry has no stash to
// restore. Both are solver wiring bugs, not recoverable runtime conditions,
// so both throw std::logic_error.
// ===========================================================================

TEST(FilterRestoration, EntryWithoutInterveningExitThrows) {
    FilterAcceptance a;
    a.notify_switch_to_feasibility(pm(2.0, 8.0, 0.0));
    EXPECT_THROW(a.notify_switch_to_feasibility(pm(1.5, 7.0, 0.0)), std::logic_error);
}

TEST(FilterRestoration, ExitWithoutPrecedingEntryThrows) {
    FilterAcceptance a;
    EXPECT_THROW(a.notify_switch_to_optimality(pm(0.5, 20.0, 0.0)), std::logic_error);
}

// ===========================================================================
// Reset invariant (see (6)): a μ-event reset MID-feasibility-phase clears
// working state only; the stash and the flag survive so exit still restores.
// ===========================================================================

TEST(FilterRestoration, ResetDuringFeasibilityPreservesStash) {
    FilterAcceptance a;
    a.notify_switch_to_feasibility(pm(2.0, 8.0, 0.0));
    ASSERT_EQ(a.stashed_filter_size(), 1u);

    // A feasibility-phase H-type accept populates the WORKING filter (θ₀ = 1.0
    // re-derived from the current iterate; membership empty ⇒ acceptable).
    ASSERT_TRUE(FilterHType(a, /*θ_c=*/1.0, /*φ_c=*/1.0, /*θ_t=*/0.5, /*φ_t=*/1.0));
    ASSERT_EQ(a.filter_size(), 1u);

    // μ-event reset mid-phase.
    a.reset();
    EXPECT_TRUE(a.in_feasibility_phase());  // flag survives
    EXPECT_EQ(a.filter_size(), 0u);         // working state cleared
    EXPECT_EQ(a.stashed_filter_size(), 1u); // stash preserved

    // Exit still restores correctly after the mid-phase reset.
    a.notify_switch_to_optimality(pm(0.5, 20.0, 0.0));
    EXPECT_FALSE(a.in_feasibility_phase());
    EXPECT_EQ(a.filter_size(), 2u); // restored entry pair + exit pair
}

// ===========================================================================
// Reset invariant (see (6)): a reset OUTSIDE the feasibility phase drops the
// leftover stash defensively.
// ===========================================================================

TEST(FilterRestoration, ResetOutsidePhaseClearsLeftoverStash) {
    FilterAcceptance a;
    a.notify_switch_to_feasibility(pm(2.0, 8.0, 0.0));
    a.notify_switch_to_optimality(pm(0.5, 20.0, 0.0));
    // After exit the flag is clear but the stash is a harmless leftover.
    ASSERT_FALSE(a.in_feasibility_phase());
    ASSERT_EQ(a.stashed_filter_size(), 1u);

    a.reset(); // outside the phase ⇒ full clear incl. the leftover stash
    EXPECT_EQ(a.stashed_filter_size(), 0u);
    EXPECT_EQ(a.filter_size(), 0u);
}

} // namespace

// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// test_ipqp_dispatch.cpp -- the driver's kIpqp dispatch, the
// section 2.3 routing chain, and the tier's registration as the third producer
// of exported inequality face prices.
//
// Pins: A7 structural inertness at the default, the section 2.3 routing table
// (one row per measured fixture, both identities on every solve), 6.1 retirement
// and reset, A9 symbolic analysis, R6 export.

#include <cmath>
#include <limits>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include <fmt/format.h>
#include <gtest/gtest.h>

#include <hven/detail/model/problem_access.h>
#include <hven/detail/solver/result_access.h>
#include <hven/detail/sqp/sqp_major_row.h>
#include <hven/detail/sqp/sqp_solver_impl.h>
#include <hven/detail/warmstart/sqp_warm_access.h>
#include <hven/model/nlp.h>
#include <hven/model/problem.h>

#include "model/support/hs_problems.h"
#include "qp/support/ipqp_test_support.h"
#include "support/sqp_walk.h"

using hven::test_support::with_sqp_walk;

using hven::detail::QpSolveOverrides;

namespace {
using hven::detail::SqpWarmAccess;
} // namespace

namespace hven {
namespace {

using hven::test_support::assert_ipqp_escape_census_sums;
using hven::test_support::assert_ipqp_routing_partition;
using hven::test_support::hs_numbers;
using hven::test_support::HsProblem;
using hven::test_support::make_hs;
using hven::test_support::PinnedVariableModel;

// How many subproblems the tier was CONSULTED on: plan section 7 note (k) makes
// it exactly one of {1 analyze, 1 verify} per TIER ENTRY, so their sum IS the
// entry count. Derived at the call sites so A9's own pin fails first if it breaks.
Index tier_entries(const IpqpCounters &c) {
    return c.ipqp_symbolic_analyses + c.ipqp_pattern_verifies;
}

SqpOptions ipm_options() {
    SqpOptions o = with_sqp_walk();
    o.qp_mode = QpMode::kIpqp;
    o.common.max_iterations = 60;
    return o;
}

SqpOptions walk_options() {
    SqpOptions o = with_sqp_walk();
    o.common.max_iterations = 60;
    return o;
}

// EVERY ipqp_* FIELD, read as one object, so "structurally zero" is a
// statement about the struct rather than about the fields a test happened to
// name. Compared against a DEFAULT-CONSTRUCTED IpqpCounters: the alphas are +inf.
::testing::AssertionResult every_ipqp_counter_is_at_its_default(const IpqpCounters &c) {
    // THE FIELD LIST BELOW IS HAND-WRITTEN, so the static_assert must fail when the
    // struct grows: a field added without a line here would drop silently out of
    // A7's coverage.
    static_assert(sizeof(IpqpCounters) == 43 * 8,
                  "IpqpCounters changed size: add the new field to "
                  "every_ipqp_counter_is_at_its_default below (A7's coverage is this list) and "
                  "update this assertion.");
    const IpqpCounters d;
    std::vector<std::string> moved;
    auto check = [&](const char *name, double got, double want) {
        // Bitwise on purpose: +inf == +inf is true and that is the intent, but
        // a NaN that crept into a min-fold would compare unequal to itself and
        // must be reported, not silently accepted.
        if (!(got == want)) {
            moved.push_back(fmt::format("{} = {} (default {})", name, got, want));
        }
    };
    check("ipqp_iters", static_cast<double>(c.ipqp_iters), static_cast<double>(d.ipqp_iters));
    check("ipqp_factorizations", static_cast<double>(c.ipqp_factorizations),
          static_cast<double>(d.ipqp_factorizations));
    check("ipqp_symbolic_analyses", static_cast<double>(c.ipqp_symbolic_analyses),
          static_cast<double>(d.ipqp_symbolic_analyses));
    check("ipqp_solves", static_cast<double>(c.ipqp_solves), static_cast<double>(d.ipqp_solves));
    check("ipqp_pattern_verifies", static_cast<double>(c.ipqp_pattern_verifies),
          static_cast<double>(d.ipqp_pattern_verifies));
    check("ipqp_rho_demanded_max", c.ipqp_rho_demanded_max, d.ipqp_rho_demanded_max);
    check("ipqp_rho_demanded_last", c.ipqp_rho_demanded_last, d.ipqp_rho_demanded_last);
    check("ipqp_inertia_retries", static_cast<double>(c.ipqp_inertia_retries),
          static_cast<double>(d.ipqp_inertia_retries));
    check("ipqp_iters_at_elevated_rho", static_cast<double>(c.ipqp_iters_at_elevated_rho),
          static_cast<double>(d.ipqp_iters_at_elevated_rho));
    check("ipqp_ladder_reclimbs", static_cast<double>(c.ipqp_ladder_reclimbs),
          static_cast<double>(d.ipqp_ladder_reclimbs));
    check("ipqp_iters_ladder_armed_no_advance",
          static_cast<double>(c.ipqp_iters_ladder_armed_no_advance),
          static_cast<double>(d.ipqp_iters_ladder_armed_no_advance));
    check("ipqp_pivot_reroute_primal", static_cast<double>(c.ipqp_pivot_reroute_primal),
          static_cast<double>(d.ipqp_pivot_reroute_primal));
    check("ipqp_pivot_reroute_dual_fallback",
          static_cast<double>(c.ipqp_pivot_reroute_dual_fallback),
          static_cast<double>(d.ipqp_pivot_reroute_dual_fallback));
    check("ipqp_final_inertia_read", static_cast<double>(c.ipqp_final_inertia_read),
          static_cast<double>(d.ipqp_final_inertia_read));
    check("ipqp_reg_decreases", static_cast<double>(c.ipqp_reg_decreases),
          static_cast<double>(d.ipqp_reg_decreases));
    check("ipqp_reg_increases", static_cast<double>(c.ipqp_reg_increases),
          static_cast<double>(d.ipqp_reg_increases));
    check("ipqp_prox_center_updates", static_cast<double>(c.ipqp_prox_center_updates),
          static_cast<double>(d.ipqp_prox_center_updates));
    check("ipqp_restart_repairs", static_cast<double>(c.ipqp_restart_repairs),
          static_cast<double>(d.ipqp_restart_repairs));
    check("ipqp_restart_shift_max", c.ipqp_restart_shift_max, d.ipqp_restart_shift_max);
    check("ipqp_mu_adopted", static_cast<double>(c.ipqp_mu_adopted),
          static_cast<double>(d.ipqp_mu_adopted));
    check("ipqp_warm_restart_abandoned", static_cast<double>(c.ipqp_warm_restart_abandoned),
          static_cast<double>(d.ipqp_warm_restart_abandoned));
    check("ipqp_declined_pinned", static_cast<double>(c.ipqp_declined_pinned),
          static_cast<double>(d.ipqp_declined_pinned));
    check("ipqp_tier_retired_after", static_cast<double>(c.ipqp_tier_retired_after),
          static_cast<double>(d.ipqp_tier_retired_after));
    check("ipqp_face_uncertain", static_cast<double>(c.ipqp_face_uncertain),
          static_cast<double>(d.ipqp_face_uncertain));
    check("ipqp_refine_accepted", static_cast<double>(c.ipqp_refine_accepted),
          static_cast<double>(d.ipqp_refine_accepted));
    check("ipqp_refine_refused", static_cast<double>(c.ipqp_refine_refused),
          static_cast<double>(d.ipqp_refine_refused));
    check("ipqp_to_refine", static_cast<double>(c.ipqp_to_refine),
          static_cast<double>(d.ipqp_to_refine));
    check("ipqp_to_ssn", static_cast<double>(c.ipqp_to_ssn), static_cast<double>(d.ipqp_to_ssn));
    check("ipqp_to_walk", static_cast<double>(c.ipqp_to_walk), static_cast<double>(d.ipqp_to_walk));
    check("ipqp_escapes", static_cast<double>(c.ipqp_escapes), static_cast<double>(d.ipqp_escapes));
    check("ipqp_escape_budget", static_cast<double>(c.ipqp_escape_budget),
          static_cast<double>(d.ipqp_escape_budget));
    check("ipqp_escape_stall", static_cast<double>(c.ipqp_escape_stall),
          static_cast<double>(d.ipqp_escape_stall));
    check("ipqp_escape_indefinite", static_cast<double>(c.ipqp_escape_indefinite),
          static_cast<double>(d.ipqp_escape_indefinite));
    check("ipqp_escape_numerical", static_cast<double>(c.ipqp_escape_numerical),
          static_cast<double>(d.ipqp_escape_numerical));
    check("ipqp_escape_infeasible_suspect", static_cast<double>(c.ipqp_escape_infeasible_suspect),
          static_cast<double>(d.ipqp_escape_infeasible_suspect));
    check("ipqp_alpha_p_min", c.ipqp_alpha_p_min, d.ipqp_alpha_p_min);
    check("ipqp_alpha_d_min", c.ipqp_alpha_d_min, d.ipqp_alpha_d_min);
    check("ipqp_read_kept_tight_sides", static_cast<double>(c.ipqp_read_kept_tight_sides),
          static_cast<double>(d.ipqp_read_kept_tight_sides));
    check("ipqp_read_barrier_noise_sides", static_cast<double>(c.ipqp_read_barrier_noise_sides),
          static_cast<double>(d.ipqp_read_barrier_noise_sides));
    check("ipqp_mu0_derived", static_cast<double>(c.ipqp_mu0_derived),
          static_cast<double>(d.ipqp_mu0_derived));
    check("ipqp_mu0_fallbacks", static_cast<double>(c.ipqp_mu0_fallbacks),
          static_cast<double>(d.ipqp_mu0_fallbacks));
    check("ipqp_mu_floor_binds", static_cast<double>(c.ipqp_mu_floor_binds),
          static_cast<double>(d.ipqp_mu_floor_binds));
    check("ipqp_ladder_zero_trial_skips", static_cast<double>(c.ipqp_ladder_zero_trial_skips),
          static_cast<double>(d.ipqp_ladder_zero_trial_skips));
    if (!moved.empty()) {
        return ::testing::AssertionFailure() << "IpqpCounters is not at its default: "
                                             << fmt::format("{}", fmt::join(moved, "; "));
    }
    return ::testing::AssertionSuccess();
}

// ===========================================================================
// A7 -- STRUCTURAL INERTNESS AT THE DEFAULT (spec section 8.3).
// ===========================================================================

TEST(IpqpDispatch, EveryIpqpCounterIsStructurallyZeroAtKWalkAndKSsn) {
    for (int number : {6, 26, 35}) {
        SCOPED_TRACE(fmt::format("HS{}", number));

        auto walk_p = make_hs(number);
        SqpSolver walk_driver(walk_options());
        const SqpResult walk = walk_driver.solve(hven::detail::problem_ref(*walk_p.model),
                                                 (*walk_p.model).start_point());
        EXPECT_TRUE(every_ipqp_counter_is_at_its_default(walk.counters.diagnostics.ipqp))
            << "at kWalk the dispatch's kWalk arm is the only one entered: no IpqpEngine is "
               "constructed, so nothing can write these";

        auto ssn_p = make_hs(number);
        SqpOptions ssn_opts = walk_options();
        ssn_opts.qp_mode = QpMode::kSsn;
        SqpSolver ssn_driver(ssn_opts);
        const SqpResult ssn =
            ssn_driver.solve(hven::detail::problem_ref(*ssn_p.model), (*ssn_p.model).start_point());
        EXPECT_TRUE(every_ipqp_counter_is_at_its_default(ssn.counters.diagnostics.ipqp))
            << "and kSsn is just as inert: the tier is not the SSN arm's fallback, the walk is";
    }

    // NON-VACUITY. Without this the two loops above pass on a build where the
    // kIpqp arm does nothing either.
    auto ipm_p = make_hs(6);
    SqpSolver ipm_driver(ipm_options());
    const SqpResult ipm =
        ipm_driver.solve(hven::detail::problem_ref(*ipm_p.model), (*ipm_p.model).start_point());
    EXPECT_FALSE(every_ipqp_counter_is_at_its_default(ipm.counters.diagnostics.ipqp))
        << "the same model at kIpm must move the counters, or the assertions above are about a "
           "tier that never runs in any mode";
    EXPECT_GT(ipm.counters.diagnostics.ipqp.ipqp_iters, 0);
}

// ===========================================================================
// THE MODE IS DISPATCHABLE: this replaces the temporary refusal pin that stood in
// test_ipqp_options.cpp (KIpmIsNotYetDispatchable...) before the dispatch existed.
// ===========================================================================

TEST(IpqpDispatch, KIpmValidatesAndSolves) {
    SqpOptions o;
    o.qp_mode = QpMode::kIpqp;
    EXPECT_NO_THROW(validate(o)) << "task 1's temporary \"not yet dispatchable\" refusal is gone";

    const HsProblem p = make_hs(6);
    SqpSolver driver(ipm_options());
    const SqpResult s = driver.solve(hven::detail::problem_ref(*p.model), (*p.model).start_point());
    EXPECT_EQ(s.status, SolveStatus::kOptimal);
    EXPECT_NEAR(s.f, p.f_star, 1e-6);
    EXPECT_GT(s.counters.diagnostics.ipqp.ipqp_iters, 0)
        << "and the tier really solved the subproblems";

    // The default is untouched by any of it.
    SqpOptions defaulted;
    EXPECT_EQ(defaulted.qp_mode, QpMode::kWalk);
}

// ===========================================================================
// THE SECTION 2.3 ROUTING TABLE, ROW BY ROW.
// ===========================================================================

// ROW 1 -- THE DOMAIN GATE DECLINES, PRE-SOLVE, TO THE WALK. A decline is NOT an
// escape: nothing is charged toward the K=3 tally and the tier never runs, so no
// iteration, factorization or analysis is paid; the walk gets its ORDINARY seed.
TEST(IpqpDispatch, AZeroWidthEffectivePairDeclinesToTheWalkAndChargesNothing) {
    PinnedVariableModel pinned(true);
    SqpSolver driver(ipm_options());
    const SqpResult s = driver.solve(hven::detail::problem_ref(pinned), (pinned).start_point());
    const IpqpCounters &c = s.counters.diagnostics.ipqp;

    ASSERT_EQ(s.status, SolveStatus::kOptimal) << "the walk answers a pinned variable exactly";
    EXPECT_GT(c.ipqp_declined_pinned, 0) << "variable 0's declared bounds are equal";
    EXPECT_EQ(c.ipqp_declined_pinned, s.counters.major_iters)
        << "every major declines: the pin is a property of the model, not of an iterate";
    EXPECT_EQ(c.ipqp_to_walk, c.ipqp_declined_pinned)
        << "a decline routes to the walk, and ipqp_to_walk's doc comment names it as its second "
           "contributor";
    EXPECT_EQ(c.ipqp_escapes, 0) << "A DECLINE IS NOT AN ESCAPE";
    EXPECT_EQ(c.ipqp_tier_retired_after, 0)
        << "so no number of declines can retire the tier, whatever K is";
    EXPECT_EQ(c.ipqp_iters, 0);
    EXPECT_EQ(c.ipqp_factorizations, 0);
    EXPECT_EQ(c.ipqp_symbolic_analyses, 0) << "the gate runs BEFORE the engine is entered at all";
    EXPECT_TRUE(assert_ipqp_routing_partition(c, tier_entries(c)));

    // NON-VACUITY: the same model with variable 0's box widened declines
    // nothing and runs the tier.
    PinnedVariableModel unpinned(false);
    SqpSolver free_driver(ipm_options());
    const SqpResult t =
        free_driver.solve(hven::detail::problem_ref(unpinned), (unpinned).start_point());
    EXPECT_EQ(t.counters.diagnostics.ipqp.ipqp_declined_pinned, 0)
        << "the decline is the zero-width pair's doing, not this model's";
    EXPECT_GT(t.counters.diagnostics.ipqp.ipqp_iters, 0);
}

// ROWS 2-5 -- MEASURED COVERAGE OF THE WHOLE TABLE ACROSS THE HS BATTERY. Every
// solve is asserted against both routing identities and the five-way census, and
// the battery takes each row at least once.
TEST(IpqpDispatch, TheRoutingTableIsExercisedAndItsIdentitiesHoldOnEverySolve) {
    Index refine_accepted = 0;
    Index refine_refused = 0;
    Index to_ssn = 0;
    Index to_walk = 0;
    Index escapes = 0;
    Index retirements = 0;

    for (int number : hs_numbers()) {
        SCOPED_TRACE(fmt::format("HS{}", number));
        auto p = make_hs(number);
        SqpSolver driver(with_sqp_walk(ipm_options()));
        const SqpResult s =
            driver.solve(hven::detail::problem_ref(*p.model), (*p.model).start_point());
        const IpqpCounters &c = s.counters.diagnostics.ipqp;

        EXPECT_EQ(s.status, SolveStatus::kOptimal)
            << "the routing chain's whole point: a subproblem the tier cannot finish is handed on, "
               "so the SOLVE still converges";
        // NOT COMPARED TO `f_star` HERE, deliberately: the WALK itself does not drive
        // every HS member to the published optimum, so an f_star assertion would pin the
        // battery rather than the routing. The walk comparison is its own test below.
        EXPECT_TRUE(assert_ipqp_escape_census_sums(c));
        EXPECT_TRUE(assert_ipqp_routing_partition(c, tier_entries(c)));

        refine_accepted += c.ipqp_refine_accepted;
        refine_refused += c.ipqp_refine_refused;
        to_ssn += c.ipqp_to_ssn;
        to_walk += c.ipqp_to_walk;
        escapes += c.ipqp_escapes;
        retirements += (c.ipqp_tier_retired_after > 0) ? 1 : 0;
    }

    EXPECT_GT(refine_accepted, 0) << "row 2: a converged tier exit refined on its own face";
    EXPECT_GT(refine_refused, 0) << "row 3: a refusal";
    EXPECT_EQ(to_ssn, refine_refused)
        << "row 3's destination, with no kIndefinite exit on this battery to add to it";
    EXPECT_GT(escapes, 0) << "row 5: a genuine escape";
    EXPECT_EQ(to_walk, escapes) << "row 5's destination, with no decline on this battery";
    EXPECT_GT(retirements, 0) << "section 6.1 fired at least once";
}

// THE SECTION 6.3 EVIDENCE ARRIVES AT THE FEASIBILITY HOOK, END TO END: a
// real `kInfeasibleSuspect` exit's own evidence is what reaches it, not a rebuilt
// block. HS10 produces such an exit (measured).
TEST(IpqpDispatch, AnInfeasibleSuspectExitsEvidenceReachesTheW2Hook) {
    auto p = make_hs(10);
    SqpSolver driver(ipm_options());
    const SqpResult s = driver.solve(hven::detail::problem_ref(*p.model), (*p.model).start_point());
    const IpqpCounters &c = s.counters.diagnostics.ipqp;

    ASSERT_GT(c.ipqp_escape_infeasible_suspect, 0)
        << "the fixture must produce a section 6.3 escape, or nothing is tested";

    Index rows_with_evidence = 0;
    for (const IterationRecord &row : s.history) {
        if (row.diagnostics.sqp->ipqp_least_infeasible_primal.value_or(0.0) > 0.0 ||
            row.diagnostics.sqp->ipqp_farkas_corroborated.value_or(false)) {
            ++rows_with_evidence;
            EXPECT_GT(row.diagnostics.sqp->ipqp_least_infeasible_primal.value_or(0.0), 0.0)
                << "the least-infeasible point's own primal residual is positive on a solve that "
                   "suspected infeasibility -- a zero here would be the default block";
        }
    }
    EXPECT_GT(rows_with_evidence, 0)
        << "the escaped major's evidence reached the hook and was recorded. A call site that "
           "substituted a default-constructed IpqpInfeasibilityEvidence would leave every row at "
           "0/false and fail here, which is the whole reason these two fields exist";
    EXPECT_LE(rows_with_evidence, c.ipqp_escapes)
        << "and only escaped majors carry it -- the hook is the escape branch's single entry";
}

// ROW 5 -- THE ESCAPED SUBPROBLEM'S ANSWER IS THE WALK'S AND ITS COST IS STILL
// PAID: the answer no longer depends on the tier, and its factorizations are
// CHARGED. That the walk is COLD is a known gap.
TEST(IpqpDispatch, AnEscapedSubproblemIsAnsweredByTheWalkAndItsCostIsStillCharged) {
    // HS10: measured to escape on EVERY major of a cold solve (three entries, all
    // three to the walk, none to SSN), so the whole solve is the escape route. The
    // row moved here from HS24.
    auto p = make_hs(10);
    SqpSolver driver(ipm_options());
    const SqpResult s = driver.solve(hven::detail::problem_ref(*p.model), (*p.model).start_point());
    const IpqpCounters &c = s.counters.diagnostics.ipqp;

    ASSERT_GT(c.ipqp_escapes, 0) << "the fixture must escape, or nothing is tested";
    ASSERT_EQ(c.ipqp_refine_accepted, 0) << "and it must escape on every major, or the arithmetic "
                                            "below is about two routes rather than one";
    EXPECT_EQ(c.ipqp_to_walk, c.ipqp_escapes) << "every escape routed to the walk";
    EXPECT_EQ(c.ipqp_to_ssn, 0) << "and none of them to SSN -- no kIndefinite exit here";
    EXPECT_EQ(s.status, SolveStatus::kOptimal)
        << "the walk answers what the tier could not, which is what the last branch is for";
    EXPECT_GT(s.counters.factorizations, c.ipqp_factorizations)
        << "the escaped attempt's factorizations are CHARGED (they were spent), and the walk's own "
           "are charged on top -- a strict inequality is what says neither set was lost";
}

// ===========================================================================
// SECTION 6.1 -- RETIREMENT, AT THE DRIVER SCALE.
// ===========================================================================

// min sum(x_i^2 / 2 + x_i) subject to sum(x_i) = 1, |x_i| <= half_width. Convex.
struct NarrowBoxModel final : Nlp {
    Index n;
    double half_width;
    NarrowBoxModel(Index n_, double w) : n(n_), half_width(w) {}
    NlpDimensions dimensions() const override {
        return {.n = n, .m = 1, .jacobian_nonzeros = n, .hessian_nonzeros = n};
    }
    void bounds(VecRef l, VecRef u, VecRef cl, VecRef cu) const override {
        l.setConstant(-half_width);
        u.setConstant(half_width);
        cl[0] = cu[0] = 1.0;
    }
    double eval_f(ConstVecRef x) const override { return 0.5 * x.squaredNorm() + x.sum(); }
    void eval_grad_f(ConstVecRef x, VecRef g) const override { g = x.array() + 1.0; }
    void eval_g(ConstVecRef x, VecRef c) const override { c[0] = x.sum(); }
    void jacobian_structure(IndexVecRef r, IndexVecRef c) const override {
        for (Index i = 0; i < n; ++i) {
            r[i] = 0;
            c[i] = i;
        }
    }
    void eval_jacobian(ConstVecRef, VecRef v) const override { v.setOnes(); }
    void hessian_structure(IndexVecRef r, IndexVecRef c) const override {
        for (Index i = 0; i < n; ++i) {
            r[i] = c[i] = i;
        }
    }
    void eval_hessian(ConstVecRef, double w, ConstVecRef, VecRef v) const override {
        v.setConstant(w);
    }
};

// The bounds' curvature overflows in the tier's matrix, on either arm. The escape is named for that
// and not for an indefinite Hessian, which this problem does not have; the solve's own end is the
// walk's.
TEST(IpqpDispatch, AnOverflowInTheTiersMatrixIsNotReportedAsAnIndefiniteHessian) {
    for (const auto dense :
         {hven::linear::DensePolicy::kNever, hven::linear::DensePolicy::kAlways}) {
        for (const Index n : {1, 2}) {
            for (const int e : {-515, -600, -1000}) {
                SCOPED_TRACE(fmt::format("dense policy {}, n = {}, box 2^{}",
                                         static_cast<int>(dense), n, e));
                SqpOptions o = ipm_options();
                o.linear.dense_policy = dense;
                SqpSolver driver(o);
                Problem problem(std::make_shared<NarrowBoxModel>(n, std::ldexp(1.0, e)));
                const SqpResult s = driver.solve(problem, Vec::Zero(n));
                EXPECT_EQ(s.status, SolveStatus::kInfeasible);
                const IpqpCounters &c = s.counters.diagnostics.ipqp;
                EXPECT_GE(c.ipqp_escape_numerical, 1);
                EXPECT_EQ(c.ipqp_escape_indefinite, 0);
                EXPECT_TRUE(assert_ipqp_escape_census_sums(c));
            }
        }
    }
}

// After retirement the remaining majors go to the default engine WITHOUT
// consulting the tier and WITHOUT charging anything. Read off the analysis
// bookkeeping, which counts TIER ENTRIES exactly (plan section 7 note (k)).
TEST(IpqpDispatch, RetirementStopsEveryLaterMajorFromConsultingTheTier) {
    auto p = make_hs(10); // measured: three consecutive escapes, retires at major 3
    SqpOptions o = ipm_options();
    SqpSolver driver(o);
    const SqpResult s = driver.solve(hven::detail::problem_ref(*p.model), (*p.model).start_point());
    const IpqpCounters &c = s.counters.diagnostics.ipqp;

    ASSERT_GT(c.ipqp_tier_retired_after, 0) << "the fixture must retire, or nothing is tested";
    EXPECT_EQ(c.ipqp_escapes, o.advanced.ipqp.max_consecutive_escapes)
        << "exactly K escapes: the (K+1)-th major never entered the tier, so it could not escape";
    const Index entries = c.ipqp_symbolic_analyses + c.ipqp_pattern_verifies;
    EXPECT_EQ(entries, c.ipqp_tier_retired_after)
        << "one entry per major up to and including the retiring one, and none after";
    EXPECT_LT(entries, s.counters.major_iters)
        << "the solve kept going on the default engine, which is what retirement means";
    EXPECT_EQ(s.status, SolveStatus::kOptimal);
}

// A SUCCESS RESETS THE TALLY, observed at the driver scale (the ladder's unit tests pin
// the object's own rules). HS15 escapes twice but not CONSECUTIVELY, so with
// K = 2 the tier does not retire -- section 6.1's "any success resets the count".
TEST(IpqpDispatch, ASuccessfulSubproblemResetsTheConsecutiveEscapeTally) {
    auto p = make_hs(15);
    SqpOptions o = ipm_options();
    o.advanced.ipqp.max_consecutive_escapes = 2;
    SqpSolver driver(o);
    const SqpResult s = driver.solve(hven::detail::problem_ref(*p.model), (*p.model).start_point());
    const IpqpCounters &c = s.counters.diagnostics.ipqp;

    // RE-PREMISED when the proximal EQP and its polish landed: HS15 escapes ONCE
    // now, not twice, because the polished QP answers solve the subproblem that used to produce
    // the second escape. With one escape the "K escapes in TOTAL but never
    // CONSECUTIVELY" reading is no longer available on this cell, so the non-vacuity
    // premise is re-derived to what it reads. THE RULE ITSELF IS STILL ASSERTED, and
    // it is the same assertion: the tier does not retire. With one escape below K = 2
    // it cannot, which is a weaker witness than the reset was -- so the reset's own
    // coverage is REGISTERED as needing a cell that still escapes twice.
    ASSERT_EQ(c.ipqp_escapes, 1) << "the cell escapes twice again: the reset's read-out applies";
    EXPECT_EQ(c.ipqp_tier_retired_after, 0)
        << "fewer than K = 2 consecutive escapes, so the tier does not retire (spec 6.1)";
    EXPECT_GT(c.ipqp_refine_accepted, 0) << "and a refinement was accepted on this cell";
}

// ===========================================================================
// A9 (DRIVER HALF) -- THE SYMBOLIC-ANALYSIS PIN.
// ===========================================================================

// Plan section 7 notes (a) and (k), as amended: exactly one of {1 analyze,
// 1 verify} per TIER ENTRY, hoisted across majors. The claim is the SUM rather
// than `pattern_verifies == analyses` -- compute() analyses without verifying.
TEST(IpqpDispatch, OneAnalysisPerSolveAndOneVerifyPerLaterTierEntry) {
    // HS26: measured 17 majors, every one of them a tier entry, none declined
    // and none retired -- the clean case the claim is written for.
    auto p = make_hs(26);
    SqpSolver driver(ipm_options());
    const SqpResult s = driver.solve(hven::detail::problem_ref(*p.model), (*p.model).start_point());
    const IpqpCounters &c = s.counters.diagnostics.ipqp;

    ASSERT_GT(s.counters.major_iters, 1) << "one major cannot show a hoist";
    ASSERT_EQ(c.ipqp_declined_pinned, 0);
    ASSERT_EQ(c.ipqp_tier_retired_after, 0);
    EXPECT_EQ(c.ipqp_symbolic_analyses, 1) << "ONE analysis for the whole solve (spec 4.1)";
    EXPECT_EQ(c.ipqp_pattern_verifies, s.counters.major_iters - 1)
        << "and one verify on every LATER entry -- the one-time O(nnz) payment per entry, never a "
           "second analysis";
    EXPECT_EQ(c.ipqp_symbolic_analyses + c.ipqp_pattern_verifies, s.counters.major_iters)
        << "exactly one of {analyze, verify} per tier entry";

    // MUTATION NON-VACUITY, through the kill switch the spec provides for
    // exactly this purpose: with hoisting off every entry re-analyses, so the
    // two numbers swap places.
    auto q = make_hs(26);
    SqpOptions off = ipm_options();
    off.advanced.ipqp.hoist_symbolic_analysis = false;
    SqpSolver off_driver(off);
    const SqpResult t =
        off_driver.solve(hven::detail::problem_ref(*q.model), (*q.model).start_point());
    EXPECT_EQ(t.counters.diagnostics.ipqp.ipqp_symbolic_analyses, t.counters.major_iters)
        << "ipqp_hoist_symbolic = false forces a fresh symbolic pass every entry";
    EXPECT_EQ(t.counters.diagnostics.ipqp.ipqp_pattern_verifies, 0)
        << "and an entry that ANALYSED does not also verify -- compute() does not verify";
    EXPECT_GT(t.counters.diagnostics.ipqp.ipqp_symbolic_analyses, c.ipqp_symbolic_analyses)
        << "the hoist is doing real work, not describing a build where every entry analysed anyway";
}

// THE HOIST KEY IS PER SQP SOLVE, so a SECOND solve on the same driver analyses
// again: spec 4.1's "one symbolic analysis per
// SQP solve" holds by construction. Reusing the engine cache across solves is not done.
TEST(IpqpDispatch, EverySqpSolveAnalysesOnceOnItsOwnAccount) {
    auto p = make_hs(26);
    SqpSolver driver(ipm_options());
    const SqpResult first =
        driver.solve(hven::detail::problem_ref(*p.model), (*p.model).start_point());
    ASSERT_EQ(first.counters.diagnostics.ipqp.ipqp_symbolic_analyses, 1);

    const SqpResult second =
        driver.solve(hven::detail::problem_ref(*p.model), (*p.model).start_point());
    const IpqpCounters &c = second.counters.diagnostics.ipqp;
    ASSERT_GT(second.counters.major_iters, 0);
    EXPECT_EQ(c.ipqp_symbolic_analyses, 1)
        << "the key is a per-solve local, so this solve's FIRST tier entry analyses on its own "
           "account rather than inheriting the previous solve's";
    EXPECT_EQ(c.ipqp_pattern_verifies, second.counters.major_iters - 1)
        << "and every LATER entry of it verifies";
    EXPECT_EQ(c.ipqp_symbolic_analyses + c.ipqp_pattern_verifies, second.counters.major_iters)
        << "exactly one of {analyze, verify} per tier entry, in this solve as in the first";
}

// ===========================================================================
// R6 -- THE EXPORT BOUNDARY, WITH THE TIER AS THE THIRD PRODUCER.
// ===========================================================================

// WHAT THE TIER PRODUCES: not its raw barrier prices (every route replaces them)
// but the FACE `refine_on_face` is handed, so the third-producer pin measures the
// refine-accepted path. Mutation partner: tests/sqp/test_scale_smoke.cpp.
TEST(IpqpDispatch, NoNegativeFacePriceEscapesUnderKIpmEither) {
    for (int number : hs_numbers()) {
        SCOPED_TRACE(fmt::format("HS{}", number));
        auto p = make_hs(number);
        SqpSolver driver(with_sqp_walk(ipm_options()));
        const SqpResult s =
            driver.solve(hven::detail::problem_ref(*p.model), (*p.model).start_point());

        if (hven::detail::engine_rows(s).lambda_i.size() > 0) {
            EXPECT_GE(hven::detail::engine_rows(s).lambda_i.minCoeff(), 0.0)
                << "no negative price may escape in SqpResult::lambda_i";
        }
        if (SqpWarmAccess::state(s.sqp_warm_start).lambda_i.size() > 0) {
            EXPECT_GE(SqpWarmAccess::state(s.sqp_warm_start).lambda_i.minCoeff(), 0.0)
                << "nor in SqpWarmStart::lambda_i, the half that reaches the currency";
        }
        // NOTHING ON THIS BATTERY PRICES NEGATIVE under any kernel (the same claim
        // test_sqp_solver.cpp's clean-solve pin makes for the other two), so the sweep
        // must be idle here.
        EXPECT_EQ(s.counters.diagnostics.ssn.ssn_sign_swept, 0);
        EXPECT_DOUBLE_EQ(s.counters.diagnostics.ssn.ssn_sign_sweep_max, 0.0);
    }
}

// THE TIER'S EXPORTED BOUND PRICES PRICE THE QP's OWN BOUNDS AND NOTHING ELSE:
// under a FINITE radius the barrier carries a (zl, zu) pair at every index, so an
// unconditional `zl - zu` prices absent bounds and `SsnEngine::solve` refuses it.
TEST(IpqpDispatch, TheSsnWarmGradeRouteIsReachableAndPricesOnlyRealBounds) {
    // HS3 takes the refusal route on three of its four majors (measured).
    auto p = make_hs(3);
    SqpSolver driver(ipm_options());
    const SqpResult s = driver.solve(hven::detail::problem_ref(*p.model), (*p.model).start_point());
    ASSERT_GT(s.counters.diagnostics.ipqp.ipqp_to_ssn, 0)
        << "the fixture must reach the SSN warm grade, or nothing is tested";
    EXPECT_EQ(s.status, SolveStatus::kOptimal);
    EXPECT_GT(s.counters.diagnostics.ssn.ssn_iters, 0)
        << "and the SSN tier really ran -- ipqp_to_ssn is a routing count, this is the work";
    EXPECT_NEAR(s.f, p.f_star, 1e-6);
}

// ===========================================================================
// FOUR DESIGN DECISIONS REVISED AFTER REVIEW.
// ===========================================================================

// An NLP whose QP subproblem carries the diag(2, -1) SADDLE Hessian: convex
// in x0, concave in x1, both variables inside a real box so the tier has an
// interior to start from. Used for the kIndefinite route.
class SaddleBoxModel : public NlpModel {
  public:
    Index n() const override { return 2; }
    Index me() const override { return 0; }
    Index mi() const override { return 0; }

    double eval_f(const Vec &x) const override { return x(0) * x(0) - x(1) * x(1); }
    Vec eval_grad(const Vec &x) const override {
        Vec g(2);
        g << 2.0 * x(0), -2.0 * x(1);
        return g;
    }
    Vec eval_ce(const Vec &) const override { return Vec(0); }
    Vec eval_ci(const Vec &) const override { return Vec(0); }
    SpMatRM eval_hess(const Vec &, double obj_scale, const Vec &, const Vec &) const override {
        SpMatRM h(2, 2);
        h.insert(0, 0) = 2.0 * obj_scale;
        h.insert(1, 1) = -2.0 * obj_scale;
        h.makeCompressed();
        return h;
    }
    Eigen::SparseMatrix<double, Eigen::RowMajor> eval_jac_e(const Vec &) const override {
        return Eigen::SparseMatrix<double, Eigen::RowMajor>(0, 2);
    }
    Eigen::SparseMatrix<double, Eigen::RowMajor> eval_jac_i(const Vec &) const override {
        return Eigen::SparseMatrix<double, Eigen::RowMajor>(0, 2);
    }
    const Vec &lower() const override {
        static const Vec l = Vec::Constant(2, -2.0);
        return l;
    }
    const Vec &upper() const override {
        static const Vec u = Vec::Constant(2, 2.0);
        return u;
    }
    Vec start_point() const override { return Vec::Constant(2, 0.5); }
};

// ROW 4 END TO END -- the saddle-suspect route through the driver, with a mutation
// partner. The ladder ceiling is LOWERED because `kIndefinite`
// needs the ladder to run out of room; at the shipped max it stops on budget.
TEST(IpqpDispatch, ASaddleSuspectExitRoutesToTheSsnWarmGradeAndNotToTheWalk) {
    SaddleBoxModel model;
    SqpOptions o = ipm_options();
    o.advanced.ipqp.regularization_max = 1.0e-2;
    o.advanced.ipqp.primal_regularization_initial = 1.0e-4;
    o.advanced.ipqp.dual_regularization_initial = 1.0e-4;
    SqpSolver driver(o);
    const SqpResult s = driver.solve(hven::detail::problem_ref(model), (model).start_point());
    const IpqpCounters &c = s.counters.diagnostics.ipqp;

    ASSERT_GT(c.ipqp_escape_indefinite, 0)
        << "the fixture must produce a saddle-suspect exit, or nothing is tested";
    EXPECT_EQ(c.ipqp_escapes, c.ipqp_escape_indefinite) << "and only that kind, on this fixture";
    // THE MUTATION PARTNER: redirecting kIndefinite to the walk with the other
    // escapes moves BOTH of these, in opposite directions.
    EXPECT_EQ(c.ipqp_to_ssn, c.ipqp_escape_indefinite)
        << "section 2.3 item 4: a saddle-suspect exit goes to the SSN warm grade DIRECTLY, with "
           "no refinement attempt -- SSN's bulk flip changes the whole implied active set at once, "
           "which is what a saddle-suspect face needs";
    EXPECT_EQ(c.ipqp_to_walk, 0) << "and NOT to the walk, which would only re-derive the face";
    EXPECT_EQ(c.ipqp_to_refine, c.ipqp_refine_accepted + c.ipqp_refine_refused);
    EXPECT_TRUE(assert_ipqp_routing_partition(c, tier_entries(c)));
    EXPECT_TRUE(assert_ipqp_escape_census_sums(c));
    // `ssn_iters` IS NOT ASSERTED HERE, deliberately: on a two-variable saddle the
    // SSN kernel can exit without taking a Newton step, so zero is a legitimate
    // outcome. That SSN does real work on this path is pinned on HS3 below.
    EXPECT_EQ(s.status, SolveStatus::kOptimal);
}

// THE CROSS-MAJOR CARRY (spec 5.1 flow (b)) IS LIVE, AND IT PAYS. The
// instrument is the warm budget's documented extreme: at 0 every warm entry is
// killed before it can step, so the same solve runs the COLD trajectory.
TEST(IpqpDispatch, TheTierCarriesItsStateAcrossTheMajorsOfOneSolve) {
    auto warm_p = make_hs(77);
    SqpSolver warm_driver(ipm_options());
    const SqpResult warm =
        warm_driver.solve(hven::detail::problem_ref(*warm_p.model), (*warm_p.model).start_point());
    const IpqpCounters &wc = warm.counters.diagnostics.ipqp;

    auto cold_p = make_hs(77);
    SqpOptions cold_opts = ipm_options();
    cold_opts.advanced.ipqp.max_warm_iterations = 0;
    SqpSolver cold_driver(cold_opts);
    const SqpResult cold =
        cold_driver.solve(hven::detail::problem_ref(*cold_p.model), (*cold_p.model).start_point());
    const IpqpCounters &cc = cold.counters.diagnostics.ipqp;

    ASSERT_EQ(warm.status, SolveStatus::kOptimal);
    ASSERT_EQ(cold.status, SolveStatus::kOptimal);
    ASSERT_GT(tier_entries(wc), 1) << "the fixture must enter the tier more than once";
    ASSERT_EQ(tier_entries(wc), tier_entries(cc)) << "same route, same number of tier entries";

    // EVERY ENTRY AFTER THE FIRST STARTED WARM -- the kill can only fire on a
    // warm one, and the only entries it cannot reach are the first (cold) and
    // any whose seed already met the target before the budget was tested.
    EXPECT_GT(cc.ipqp_warm_restart_abandoned, 0);
    EXPECT_LE(cc.ipqp_warm_restart_abandoned, tier_entries(cc) - 1);
    EXPECT_EQ(wc.ipqp_warm_restart_abandoned, 0) << "at the shipped budget nothing is abandoned";

    // AND THE CARRY IS WORTH HAVING: strictly fewer barrier iterations and
    // strictly fewer factorizations for the same answer.
    EXPECT_LT(wc.ipqp_iters, cc.ipqp_iters);
    EXPECT_LT(wc.ipqp_factorizations, cc.ipqp_factorizations);
}

// The carry drops after EVERY genuine escape, `kIndefinite`
// included. Instrument: the warm budget's 0 extreme fires the kill on every WARM
// entry, so a surviving carry shows as a later warm entry.
TEST(IpqpDispatch, AnIndefiniteEscapeDropsTheCarry) {
    SaddleBoxModel model;
    SqpOptions o = ipm_options();
    o.advanced.ipqp.regularization_max = 1.0e-2;
    o.advanced.ipqp.primal_regularization_initial = 1.0e-4;
    o.advanced.ipqp.dual_regularization_initial = 1.0e-4;
    o.advanced.ipqp.max_warm_iterations = 0;
    SqpSolver driver(o);
    const SqpResult s = driver.solve(hven::detail::problem_ref(model), (model).start_point());
    const IpqpCounters &c = s.counters.diagnostics.ipqp;

    ASSERT_GT(c.ipqp_escape_indefinite, 0) << "the fixture must produce saddle-suspect exits";
    ASSERT_EQ(c.ipqp_escapes, c.ipqp_escape_indefinite) << "and only that kind";
    ASSERT_GT(tier_entries(c), 1) << "and must enter the tier more than once";
    EXPECT_EQ(c.ipqp_warm_restart_abandoned, 0)
        << "every entry after an indefinite escape started COLD, so no warm attempt existed to "
           "abandon";

    // NON-VACUITY: the same instrument on a fixture that does NOT escape sees
    // the carry survive and the kill fire.
    auto p = make_hs(77);
    SqpOptions k = ipm_options();
    k.advanced.ipqp.max_warm_iterations = 0;
    SqpSolver hs(k);
    const SqpResult t = hs.solve(hven::detail::problem_ref(*p.model), (*p.model).start_point());
    ASSERT_EQ(t.counters.diagnostics.ipqp.ipqp_escapes, 0);
    EXPECT_GT(t.counters.diagnostics.ipqp.ipqp_warm_restart_abandoned, 0);
}

// ... AND IT IS SCOPED TO ONE SQP SOLVE. The engine outlives the solve, so a
// second solve on the same driver must start its first major cold; otherwise
// two solves of one model would not be two solves of one model.
TEST(IpqpDispatch, TheCarryDoesNotLeakBetweenSolvesOnOneDriver) {
    auto p = make_hs(77);
    SqpOptions o = ipm_options();
    SqpSolver driver(o);
    const SqpResult first =
        driver.solve(hven::detail::problem_ref(*p.model), (*p.model).start_point());
    const SqpResult second =
        driver.solve(hven::detail::problem_ref(*p.model), (*p.model).start_point());
    ASSERT_EQ(first.status, SolveStatus::kOptimal);
    ASSERT_EQ(second.status, SolveStatus::kOptimal);
    EXPECT_EQ(second.counters.diagnostics.ipqp.ipqp_iters,
              first.counters.diagnostics.ipqp.ipqp_iters);
    EXPECT_EQ(second.counters.diagnostics.ipqp.ipqp_factorizations,
              first.counters.diagnostics.ipqp.ipqp_factorizations);
    EXPECT_EQ(second.counters.diagnostics.ipqp.ipqp_restart_repairs,
              first.counters.diagnostics.ipqp.ipqp_restart_repairs);
}

// REVISION 1 (REVERSED IN PART): a converged `kBudget` exit whose
// section 2.2 item 4 certification read the factorization budget refused is a
// SUCCESS for the section 6.1 ladder; the CENSUS still counts it as an escape.
TEST(IpqpDispatch, ThreeConsecutiveConvergedBudgetExitsDoNotRetireTheTier) {
    auto p = make_hs(77);
    SqpOptions o = ipm_options();
    o.common.max_iterations = 3;
    // Tight enough that the item 4 read is refused on a converged solve, loose
    // enough that the solve still converges -- the row's whole premise.
    o.advanced.ipqp.max_factorizations = 7;
    // THE FIXTURE IS HELD COLD ON EVERY MAJOR, through the documented extreme of
    // the warm budget (0 = every warm restart is killed on its first iteration).
    // Left warm, the carry converges the later majors and the premise disappears.
    o.advanced.ipqp.max_warm_iterations = 0;
    SqpSolver driver(o);
    const SqpResult s = driver.solve(hven::detail::problem_ref(*p.model), (*p.model).start_point());
    const IpqpCounters &c = s.counters.diagnostics.ipqp;

    ASSERT_EQ(s.counters.major_iters, 3) << "three majors, so 'all' and 'consecutive' coincide";
    ASSERT_EQ(c.ipqp_escapes, 3);
    ASSERT_EQ(c.ipqp_escape_budget, 3) << "and every one of them is a BUDGET escape";
    ASSERT_EQ(c.ipqp_to_refine, 3)
        << "each routed to the tier-3 refinement, which an escaped exit can only do through the "
           "converged-budget branch of the usability gate -- so each had read == 3, a downgraded "
           "certificate and residuals that met the target";
    ASSERT_EQ(c.ipqp_refine_accepted, 3) << "and each was ACCEPTED as the step";
    ASSERT_EQ(c.ipqp_to_walk, 0) << "none took the cold walk an iteration-cap budget exit takes";

    EXPECT_EQ(c.ipqp_tier_retired_after, 0)
        << "THREE CONSECUTIVE 2c EXITS DO NOT RETIRE THE TIER at the shipped K = 3: each is a "
           "ladder SUCCESS that RESETS the tally, so the tally never reaches 1, let alone K "
           "(settler ruling, fix round 1)";
    EXPECT_TRUE(assert_ipqp_escape_census_sums(c))
        << "the census is unchanged: it says what stopped the tier, not whether the tier is suited";
    EXPECT_TRUE(assert_ipqp_routing_partition(c, tier_entries(c)));

    // AND AT K = 1, where a single charge would fire immediately. This is the
    // sharper reading of "no charge": not merely "fewer than three", but none.
    auto q = make_hs(77);
    SqpOptions k1 = o;
    k1.advanced.ipqp.max_consecutive_escapes = 1;
    SqpSolver k1_driver(k1);
    const SqpResult t =
        k1_driver.solve(hven::detail::problem_ref(*q.model), (*q.model).start_point());
    ASSERT_EQ(t.counters.diagnostics.ipqp.ipqp_escape_budget, 3) << "the same three exits";
    ASSERT_EQ(t.counters.diagnostics.ipqp.ipqp_to_refine, 3);
    EXPECT_EQ(t.counters.diagnostics.ipqp.ipqp_tier_retired_after, 0)
        << "at ipqp_retire_after = 1 a single CHARGED escape retires the tier at the major it "
           "happened on; the tier is still live after three, which is only possible if none of "
           "them was charged";

    // THE MUTATION PARTNER, on the SAME problem: three consecutive GENUINE budget
    // escapes -- the ITERATION cap rather than the factorization cap, so the exits
    // are not 2c -- ARE charged and DO retire the tier at major 3.
    auto r = make_hs(77);
    SqpOptions genuine = ipm_options();
    genuine.common.max_iterations = 6;
    genuine.advanced.ipqp.hard_max_iterations = 2; // stops mid-descent, every major
    SqpSolver genuine_driver(genuine);
    const SqpResult g =
        genuine_driver.solve(hven::detail::problem_ref(*r.model), (*r.model).start_point());
    const IpqpCounters &gc = g.counters.diagnostics.ipqp;
    ASSERT_EQ(gc.ipqp_escape_budget, 3) << "three budget escapes here too";
    EXPECT_EQ(gc.ipqp_to_refine, 0) << "but NOT converged, so none reaches the refinement";
    EXPECT_EQ(gc.ipqp_to_walk, 3) << "each takes the cold walk instead";
    EXPECT_EQ(gc.ipqp_tier_retired_after, 3)
        << "and the third one retires the tier -- which is what says the K = 3 charge is live and "
           "the pin above is about the 2c exemption rather than about a ladder that never fires";
    EXPECT_TRUE(assert_ipqp_routing_partition(gc, tier_entries(gc)));
}

// REVISION 2 (REVERSED): a usable SSN warm-grade exit is refined on
// its own face, exactly as the kSsn arm refines every certifying SSN exit.
// PARITY WITH kSsn IS THE RULE, so the counters are the SSN tier's own pair.
TEST(IpqpDispatch, AUsableSsnWarmGradeExitIsRefinedOnItsOwnFace) {
    // HS3 routes to the SSN warm grade on three of its four majors (measured),
    // and every one of those exits is usable.
    auto p = make_hs(3);
    SqpSolver driver(ipm_options());
    const SqpResult s = driver.solve(hven::detail::problem_ref(*p.model), (*p.model).start_point());
    const SsnCounters &ssn = s.counters.diagnostics.ssn;

    ASSERT_GT(s.counters.diagnostics.ipqp.ipqp_to_ssn, 0)
        << "the fixture must reach the SSN warm grade, or nothing is tested";
    EXPECT_EQ(ssn.ssn_refinements + ssn.ssn_refine_refused, s.counters.diagnostics.ipqp.ipqp_to_ssn)
        << "EVERY usable SSN exit on this route is handed to tier 3 and reports exactly one of "
           "accepted/refused -- the kSsn arm's own discipline, applied to the same kernel reached "
           "through the kIpm chain (settler ruling, fix round 1)";
    EXPECT_GT(ssn.ssn_iters, 0) << "and the SSN tier really did the work";
    // `ssn_refine_factorizations` is NOT asserted positive: `refine_on_face` refuses
    // an empty or rank-deficient face on its PRE-SCREEN, before anything is
    // factorized, and all three of this fixture's refusals are that kind.
    EXPECT_EQ(s.status, SolveStatus::kOptimal);
}

// The SSN warm grade starts from the tier's own iterate, not only from its multipliers. On HS45
// that iterate already meets the SSN engine's test in both hand-offs, so it takes no iteration;
// from a cold primal it takes three.
TEST(IpqpDispatch, TheSsnWarmGradeStartsAtTheTiersIterate) {
    auto p = make_hs(45);
    SqpSolver driver(ipm_options());
    const SqpResult s = driver.solve(hven::detail::problem_ref(*p.model), (*p.model).start_point());

    ASSERT_GT(s.counters.diagnostics.ipqp.ipqp_to_ssn, 0)
        << "the fixture must reach the SSN warm grade, or nothing is tested";
    EXPECT_EQ(s.counters.diagnostics.ssn.ssn_iters, 0);
    EXPECT_EQ(s.status, SolveStatus::kOptimal);
}

// REVISION 3 (NARROWED): `adaptive_mu` is off only for the subproblems
// the TIER solves, so a model whose every major DECLINES must be bit-identical
// under kIpqp and kWalk -- a mode selection may not disable a lever it never used.
TEST(IpqpDispatch, ASolveTheTierNeverRunsIsTheWalkWithTheCallersOwnLevers) {
    SqpOptions walk_opts = walk_options();
    ASSERT_TRUE(walk_opts.advanced.adaptive_dual_regularization)
        << "the schedule is ON by default -- that is the premise";

    PinnedVariableModel walk_model(true);
    SqpSolver walk_driver(walk_opts);
    const SqpResult walk =
        walk_driver.solve(hven::detail::problem_ref(walk_model), (walk_model).start_point());

    PinnedVariableModel ipm_model(true);
    SqpSolver ipm_driver(ipm_options());
    const SqpResult ipm =
        ipm_driver.solve(hven::detail::problem_ref(ipm_model), (ipm_model).start_point());

    ASSERT_GT(ipm.counters.diagnostics.ipqp.ipqp_declined_pinned, 0)
        << "every major declines, by construction";
    EXPECT_EQ(ipm.counters.diagnostics.ipqp.ipqp_declined_pinned, ipm.counters.major_iters);
    EXPECT_EQ(ipm.status, walk.status);
    EXPECT_EQ(ipm.counters.major_iters, walk.counters.major_iters)
        << "the same walk, run the same number of times";
    EXPECT_EQ(ipm.counters.qp_minor_iters, walk.counters.qp_minor_iters)
        << "AND WITH THE SAME LEVERS: a suppressed adaptive-mu schedule changes the walk's "
           "regularization and with it its minor count (settler ruling, fix round 1)";
    EXPECT_EQ(ipm.counters.factorizations, walk.counters.factorizations);
    EXPECT_DOUBLE_EQ(ipm.f, walk.f);
    ASSERT_EQ(ipm.x.size(), walk.x.size());
    EXPECT_EQ(ipm.x, walk.x) << "bit-identical, not merely close";
    ASSERT_FALSE(ipm.history.empty());
    ASSERT_EQ(ipm.history.size(), walk.history.size());
    for (std::size_t k = 0; k < ipm.history.size(); ++k) {
        EXPECT_DOUBLE_EQ(ipm.history[k].sqp->regularization_dual.value_or(0.0),
                         walk.history[k].sqp->regularization_dual.value_or(0.0))
            << "row " << k
            << ": IterationRecord::mu reports what the kernel that solved the row used, "
               "and the kernel here is the walk in both modes";
    }
}

// REVISION 4 (REVERSED): the SSN warm grade participates in the
// proximal carry, because `sqp_warm_state.h` scopes `prox_sigma` to "the maximum
// over any SSN subproblem" and one reached through this chain is one.
TEST(IpqpDispatch, TheSsnWarmGradeExportsTheProximalCarry) {
    // HS43 routes to the SSN warm grade once, and that subproblem's ladder
    // raises sigma (measured) -- which is exactly the evidence the carry
    // exists to transmit.
    auto p = make_hs(43);
    SqpSolver driver(ipm_options());
    const SqpResult s = driver.solve(hven::detail::problem_ref(*p.model), (*p.model).start_point());

    ASSERT_GT(s.counters.diagnostics.ipqp.ipqp_to_ssn, 0)
        << "the fixture must reach the SSN warm grade, or nothing is tested";
    ASSERT_GT(s.counters.diagnostics.ssn.ssn_prox_updates, 0)
        << "and that subproblem's proximal ladder must have moved, or there is no level to carry";
    EXPECT_GT(SqpWarmAccess::state(s.sqp_warm_start).prox_sigma, 0.0)
        << "the level reaches the exported currency. Before the fix-round-1 ruling this path was "
           "excluded from the carry and this read 0, so a continuation loop alternating kSsn and "
           "kIpm re-climbed the ladder with no diagnostic";
}

// THE CLOSED ROUTING PARTITION, PINNED ON HAND-BUILT COUNTERS -- the two rows
// that falsified the first round's two-term identity, neither of which the HS
// battery reaches at the shipped budgets.
TEST(IpqpDispatch, TheRoutingPartitionHelperHoldsOnTheRowsFixturesDoNotReach) {
    // Three entries: one clean refine-accept, one converged-budget exit routed
    // to the refinement (an escape that does NOT reach the walk), and one
    // saddle-suspect exit routed to SSN (an escape that does not either).
    IpqpCounters c;
    c.ipqp_refine_accepted = 2;
    c.ipqp_refine_refused = 0;
    c.ipqp_to_refine = 2;
    c.ipqp_escape_indefinite = 1;
    c.ipqp_to_ssn = 1;
    c.ipqp_to_walk = 0;
    c.ipqp_escapes = 2;
    c.ipqp_escape_budget = 1;
    EXPECT_TRUE(assert_ipqp_routing_partition(c, 3));
    EXPECT_TRUE(assert_ipqp_escape_census_sums(c));

    // A DECLINE lands in `ipqp_to_walk` without the tier having run, so it is
    // subtracted from the first-destination sum rather than counted in it.
    IpqpCounters d = c;
    d.ipqp_declined_pinned = 4;
    d.ipqp_to_walk = 4;
    EXPECT_TRUE(assert_ipqp_routing_partition(d, 3));

    // AND THE HELPER REALLY FAILS. One unrouted entry, one destination
    // double-counted, and one `to_refine` that disagrees with its outcomes.
    EXPECT_FALSE(assert_ipqp_routing_partition(c, 4));
    IpqpCounters lost = c;
    lost.ipqp_to_walk = 1;
    EXPECT_FALSE(assert_ipqp_routing_partition(lost, 3));
    IpqpCounters mismatched = c;
    mismatched.ipqp_to_refine = 3;
    EXPECT_FALSE(assert_ipqp_routing_partition(mismatched, 3));
}

// THE FEASIBILITY HOOK CARRIES SECTION 6.3's EVIDENCE. A FREE function
// for the reason the other seams are: it can be called without a driver, so the
// seam's shape is pinnable rather than merely readable.
TEST(IpqpDispatch, TheFeasibilityHookTakesTheEvidenceAndRunsItsTwoRungLadder) {
    QpProblem qp;
    qp.H.resize(1, 1);
    qp.H.insert(0, 0) = 1.0;
    qp.H.makeCompressed();
    qp.g = (Vec(1) << -2.0).finished();
    qp.Ae.resize(0, 1);
    qp.be = Vec(0);
    qp.Ai.resize(0, 1);
    qp.bi = Vec(0);
    qp.lower = Vec::Constant(1, -10.0);
    qp.upper = Vec::Constant(1, 10.0);

    QpOptions qopts;
    QpEngine engine(qopts, 0, hven::linear::DensePolicy::kNever, hven::detail::QpExperimental{});
    QpSolveOverrides overrides;

    // A POPULATED evidence block: the least-infeasible point and its
    // corroboration, which is what makes the elastic reformulation possible.
    IpqpInfeasibilityEvidence evidence;
    evidence.fired = true;
    evidence.least_infeasible_x = (Vec(1) << 0.25).finished();
    evidence.least_infeasible_primal = 0.125;
    evidence.farkas_corroborated = true;

    NlpEval ev;
    SqpMajorRow row;
    const SqpOptions opts;
    SqpCounters counters;
    std::optional<ElasticLadderReport> report;
    SqpFallbackVerdictTraceEvent verdict;
    const double window = std::numeric_limits<double>::infinity();
    const QpSolution taken = certified_feasibility_fallback(
        engine, qp, ev, nullptr, evidence, overrides, opts, window, counters, row, report, verdict);
    EXPECT_EQ(taken.status, QpStatus::kOptimal);
    ASSERT_EQ(taken.x.size(), 1);
    EXPECT_NEAR(taken.x(0), 2.0, 1e-9) << "the unconstrained minimum of 0.5 x^2 - 2x";
    // RUNG A OWNS THIS ANSWER, and it DISPROVES the suspicion: a subproblem with no rows at all
    // relaxes nothing, so the ladder's slacks are shut and the fallback returns the walk's own
    // minimum with the report attached (plan section 2's row 1).
    ASSERT_TRUE(report.has_value());
    EXPECT_TRUE(report->closed);
    EXPECT_EQ(counters.elastic_activations, 1);

    // THE SEED IS STILL IGNORED: it is accepted by the signature and read by neither rung, so
    // the answer is the one an unseeded call gives.
    QpSolution seed;
    seed.x = (Vec(1) << -9.0).finished();
    seed.bound_state.assign(1, BoundState::kFree);
    SqpMajorRow seeded_row;
    SqpCounters seeded_counters;
    std::optional<ElasticLadderReport> seeded_report;
    SqpFallbackVerdictTraceEvent seeded_verdict;
    const QpSolution seeded =
        certified_feasibility_fallback(engine, qp, ev, &seed, evidence, overrides, opts, window,
                                       seeded_counters, seeded_row, seeded_report, seeded_verdict);
    EXPECT_EQ(seeded.x, taken.x);

    // AND THE EVIDENCE IS RECORDED, not merely accepted: the verdict reads none
    // of it, so without these two a caller passing a default-constructed block would be
    // indistinguishable from one passing the real thing.
    EXPECT_DOUBLE_EQ(row.ipqp_least_infeasible_primal, evidence.least_infeasible_primal);
    EXPECT_EQ(row.ipqp_farkas_corroborated, evidence.farkas_corroborated);

    // THE MUTATION PARTNER, spelled out: a DEFAULT block records zero/false, and being
    // UNFIRED it never enters rung A at all -- the cold walk, and no report.
    SqpMajorRow default_row;
    SqpCounters default_counters;
    std::optional<ElasticLadderReport> default_report;
    SqpFallbackVerdictTraceEvent default_verdict;
    const IpqpInfeasibilityEvidence unset;
    const QpSolution unfired = certified_feasibility_fallback(
        engine, qp, ev, nullptr, unset, overrides, opts, window, default_counters, default_row,
        default_report, default_verdict);
    EXPECT_DOUBLE_EQ(default_row.ipqp_least_infeasible_primal, 0.0);
    EXPECT_FALSE(default_row.ipqp_farkas_corroborated);
    EXPECT_FALSE(default_report.has_value());
    EXPECT_EQ(default_counters.elastic_activations, 0);
    EXPECT_NEAR(unfired.x(0), 2.0, 1e-9);
    EXPECT_NE(row.ipqp_least_infeasible_primal, default_row.ipqp_least_infeasible_primal)
        << "the fixture's evidence must differ from a default one, or the pin cannot see the "
           "substitution it exists to catch";
}

// ===========================================================================
// THE SEAM FUNCTIONS, PINNED ON HAND-BUILT RESULTS: the routing chain's two reads
// off an IpqpResult are free functions, so they are pinnable without a driver.
// ===========================================================================

// A minimal well-formed result: converged, certified, two variables, one row.
IpqpResult make_finished_result() {
    IpqpResult r;
    r.status = QpStatus::kOptimal;
    r.escape_reason = IpqpEscape::kNone;
    r.x = (Vec(2) << 0.25, 0.75).finished();
    r.lambda_e = Vec(0);
    r.lambda_i = (Vec(1) << 2.0).finished();
    r.z = (Vec(2) << 1.5, 0.0).finished();
    r.bound_state = {BoundState::kAtLower, BoundState::kFree};
    r.ineq_active = {true};
    r.tr_active = {false, true};
    r.counters.ipqp_factorizations = 7;
    r.counters.ipqp_symbolic_analyses = 1;
    return r;
}

// `QpSolution::tr_active`'s contract, reproduced (qp_problem.h:102): the flag
// travels to `refine_on_face`, which reads it as PART OF THE FACE. Dropping it
// here would silently hand tier 3 a different face than the one the tier solved.
TEST(IpqpDispatch, TheQpSolutionMappingCarriesTheWholeFaceIncludingTrActive) {
    const IpqpResult r = make_finished_result();
    const QpSolution qs = ipqp_result_to_qp_solution(r, hven::detail::QpExperimental{});

    EXPECT_EQ(qs.status, QpStatus::kOptimal)
        << "forced, exactly as the SSN mapping forces it: the caller has already judged the exit "
           "usable, and the tier's own status is not this currency";
    EXPECT_EQ(qs.x, r.x);
    EXPECT_EQ(qs.lambda_i, r.lambda_i);
    EXPECT_EQ(qs.z, r.z);
    EXPECT_EQ(qs.bound_state, r.bound_state);
    EXPECT_EQ(qs.ineq_active, r.ineq_active);
    EXPECT_EQ(qs.tr_active, r.tr_active) << "QpSolution::tr_active's contract verbatim";
    EXPECT_EQ(qs.counters.factorizations, r.counters.ipqp_factorizations)
        << "the two fields that mean the same physical thing in every kernel";
    EXPECT_EQ(qs.counters.symbolic_analyses, r.counters.ipqp_symbolic_analyses);
}

// THE USABILITY GATE, ROW BY ROW -- including the routing hazard raised in review,
// which is the one row where an ESCAPE still leaves a
// converged iterate in hand.
TEST(IpqpDispatch, TheUsabilityGateAcceptsADowngradedCertificateAndARefusedFinalRead) {
    QpOptions qopts;
    IpqpOptions iopts;
    // Residuals that MEET the barrier phase's target, so the only thing under
    // test below is the escape/downgrade bookkeeping.
    IpqpResiduals met;
    met.stationarity = 1e-12;
    met.primal_eq = 1e-12;
    met.primal_iq = 1e-12;
    met.complementarity = 1e-12;
    ASSERT_TRUE(ipqp_residuals_meet_target(met, qopts, iopts)) << "the fixture's own premise";

    // (a) converged and certified.
    IpqpResult clean = make_finished_result();
    clean.residuals = met;
    EXPECT_TRUE(ipqp_exit_is_a_usable_step(clean, qopts, iopts));

    // (b) DOWNGRADED WITHOUT AN ESCAPE -- `ipqp_require_final_inertia = false`
    // (read == 3) or a mid-solve evidence failure (read == 0). Plan section 7
    // note (j): a downgrade is not an escape, and the point converged.
    IpqpResult downgraded = clean;
    downgraded.status = QpStatus::kNumericalError; // the status rule
    downgraded.certificate_downgraded = true;
    downgraded.counters.ipqp_final_inertia_read = 3;
    EXPECT_TRUE(ipqp_exit_is_a_usable_step(downgraded, qopts, iopts))
        << "the gate reads escape_reason and NEVER status -- a downgraded certificate is a usable "
           "converged point";

    IpqpResult evidence_failed = clean;
    evidence_failed.status = QpStatus::kNumericalError;
    evidence_failed.certificate_downgraded = true;
    evidence_failed.inertia_evidence_failed = true;
    evidence_failed.counters.ipqp_final_inertia_read = 0;
    EXPECT_TRUE(ipqp_exit_is_a_usable_step(evidence_failed, qopts, iopts))
        << "the fifth way to a downgrade, whose final read is a perfectly good 0";

    // (c) THE HAZARD: kBudget with the final read REFUSED on a converged
    // iterate. Routed as a downgraded certificate, not as budget exhaustion.
    IpqpResult refused_read = clean;
    refused_read.status = QpStatus::kNumericalError;
    refused_read.escape_reason = IpqpEscape::kBudget;
    refused_read.certificate_downgraded = true;
    refused_read.counters.ipqp_final_inertia_read = 3;
    EXPECT_TRUE(ipqp_exit_is_a_usable_step(refused_read, qopts, iopts));

    // ... AND ITS THREE NEIGHBOURS, each of which must be REFUSED, because
    // each is what the hazard would be confused with.
    IpqpResult cap = refused_read;
    cap.residuals.stationarity = 1.0; // the iteration cap stopped it mid-descent
    EXPECT_FALSE(ipqp_exit_is_a_usable_step(cap, qopts, iopts))
        << "budget at the ITERATION cap: the residuals did not meet the target, so this is a "
           "genuine escape and the iterate is discarded";

    IpqpResult attempted = refused_read;
    attempted.counters.ipqp_final_inertia_read = 2; // attempted and unusable
    EXPECT_FALSE(ipqp_exit_is_a_usable_step(attempted, qopts, iopts))
        << "read == 2 is the attempted-and-unusable reading (plan note h), a numerical class -- "
           "only the read that NEVER HAPPENED (3) is the refused-certificate row";

    IpqpResult not_downgraded = refused_read;
    not_downgraded.certificate_downgraded = false;
    EXPECT_FALSE(ipqp_exit_is_a_usable_step(not_downgraded, qopts, iopts))
        << "a kBudget exit whose certificate was NOT downgraded is not the refused-read row";

    // (d) THE GENUINE ESCAPES, all refused however good the residuals look.
    for (IpqpEscape reason : {IpqpEscape::kStall, IpqpEscape::kNumerical,
                              IpqpEscape::kInfeasibleSuspect, IpqpEscape::kIndefinite}) {
        IpqpResult escaped = clean;
        escaped.escape_reason = reason;
        EXPECT_FALSE(ipqp_exit_is_a_usable_step(escaped, qopts, iopts))
            << "escape reason " << static_cast<int>(reason);
    }

    // (e) A DECLINE, and a non-finite point that reported no escape.
    IpqpResult declined;
    declined.declined_pinned = true;
    EXPECT_FALSE(ipqp_exit_is_a_usable_step(declined, qopts, iopts));

    IpqpResult nonfinite = clean;
    nonfinite.x(0) = std::numeric_limits<double>::quiet_NaN();
    EXPECT_FALSE(ipqp_exit_is_a_usable_step(nonfinite, qopts, iopts))
        << "the defensive arm: kNone with a point nothing downstream could use";
}

// ===========================================================================
// EQUIVALENCE -- kIpqp IS A DIFFERENT ROUTE TO THE SAME ANSWER.
// ===========================================================================

TEST(IpqpDispatch, KIpmAndKWalkAgreeOnTheAnswerAcrossTheHsBattery) {
    for (int number : hs_numbers()) {
        SCOPED_TRACE(fmt::format("HS{}", number));

        auto walk_p = make_hs(number);
        SqpSolver walk_driver(with_sqp_walk(walk_options()));
        const SqpResult walk = walk_driver.solve(hven::detail::problem_ref(*walk_p.model),
                                                 (*walk_p.model).start_point());
        ASSERT_EQ(walk.status, SolveStatus::kOptimal);

        auto ipm_p = make_hs(number);
        SqpSolver ipm_driver(with_sqp_walk(ipm_options()));
        const SqpResult ipm =
            ipm_driver.solve(hven::detail::problem_ref(*ipm_p.model), (*ipm_p.model).start_point());
        ASSERT_EQ(ipm.status, SolveStatus::kOptimal);

        // HS33 IS A DECLARED EXCEPTION, AND IT IS THE TIER WINNING: the tier
        // stops at HS33's published optimum and the walk at a different local
        // minimizer.
        if (number == 33) {
            EXPECT_NEAR(ipm.f, std::sqrt(2.0) - 6.0, 1e-6)
                << "the kIpm arm reaches HS33's published optimum";
            EXPECT_NEAR(walk.f, -4.0, 1e-6) << "and the walk arm a different KKT point";
            EXPECT_LT(ipm.f, walk.f) << "the tier's point is the better of the two, which is why "
                                        "this row is an exception rather than a regression";
            continue;
        }

        EXPECT_NEAR(ipm.f, walk.f, 1e-6 * std::max(1.0, std::abs(walk.f)))
            << "the two modes solve the same NLP and must agree on its value";
        ASSERT_EQ(ipm.x.size(), walk.x.size());
        // A LOOSER BAND ON x THAN ON f, deliberately: f is flat at an optimum, so two
        // kernels can agree on it to 1e-6 while stopping a few 1e-5 apart. What is
        // asserted is that they stopped at the SAME optimum, not at the same iterate.
        EXPECT_LT((ipm.x - walk.x).template lpNorm<Eigen::Infinity>(),
                  1e-4 * std::max(1.0, walk.x.template lpNorm<Eigen::Infinity>()))
            << "and on where it is";
    }
}

} // namespace
} // namespace hven

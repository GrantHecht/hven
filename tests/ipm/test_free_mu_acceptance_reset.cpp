// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// The experimental key ipm.acceptance_reset_on_free_mu, through the solver: the wiring (the free
// mode's iterations reach the acceptance strategy's barrier-history hook, the monotone mode's do
// not, the funnel discards nothing), its counter, and the key false as the v0.2.0 solve. The
// strategy's own half -- the stale BRITGAS pair, the kept clear budget, bounds and stash -- is in
// test_filter_acceptance.cpp (FilterAcceptance.FreeModeHook*, FilterRestoration.FreeModeHook*).

#include <algorithm>
#include <cmath>
#include <string>

#include <Eigen/Core>
#include <gtest/gtest.h>

#include <hven/detail/model/problem_access.h>
#include <hven/ipm/ipm_solver.h>

#include "model/support/hs_problems.h"
#include "support/ipm_v020_search.h"

namespace {

using hven::Index;
using hven::IpmAcceptanceMode;
using hven::IpmOptions;
using hven::IpmResult;
using hven::SolveStatus;

constexpr const char *kFreeMuKey = "ipm.acceptance_reset_on_free_mu";
constexpr const char *kFreeMuCounter = "ipm.acceptance_free_mu_resets";

IpmResult free_mu_solve_hs(int number, IpmOptions o) {
    o.common.verbosity = hven::Verbosity::kSilent;
    o.common.threads = 1;
    const hven::test_support::HsProblem p = hven::test_support::make_hs(number);
    hven::IpmSolver solver(o);
    return solver.solve(hven::detail::problem_ref(*p.model), p.model->start_point());
}

// The v0.2.0 search: the key acts in the free barrier mode, which the 0.2.1 default (the monotone
// barrier) never enters.
IpmOptions free_mu_options(IpmAcceptanceMode mode, const char *value) {
    IpmOptions o = hven::test_support::ipm_v020_search();
    o.advanced.acceptance_mode = mode;
    if (value != nullptr)
        o.experimental.set(kFreeMuKey, value);
    return o;
}

// Problems whose filter solve stores pairs in the free mode (an H-type accept followed by a
// free-mode iteration): the hook must discard them there and the solve still reach the optimum.
TEST(FreeMuAcceptanceReset, TheFreeModeDiscardsStoredPairsUnderTheFilter) {
    Index discarded = 0;
    for (const int hs : {10, 11, 12, 14, 22, 24, 33, 43}) {
        SCOPED_TRACE(::testing::Message() << "hs" << hs);
        const IpmResult on =
            free_mu_solve_hs(hs, free_mu_options(IpmAcceptanceMode::kFilter, "true"));
        EXPECT_EQ(on.status, SolveStatus::kOptimal) << on.message;
        const double f_star = hven::test_support::make_hs(hs).f_star;
        EXPECT_NEAR(on.f, f_star, 1e-6 * std::max(1.0, std::abs(f_star)));
        ASSERT_TRUE(on.counters.diagnostics.experimental.written(kFreeMuCounter));
        discarded += on.counters.diagnostics.experimental.get(kFreeMuCounter);
    }
    EXPECT_GT(discarded, 0) << "non-vacuous: some free-mode iteration found stored pairs";
}

// The funnel stores no barrier-objective value: the hook discards nothing and the trajectory is
// the key-off one.
TEST(FreeMuAcceptanceReset, TheFunnelIsUnchanged) {
    for (const int hs : {12, 38, 43}) {
        SCOPED_TRACE(::testing::Message() << "hs" << hs);
        const IpmResult on =
            free_mu_solve_hs(hs, free_mu_options(IpmAcceptanceMode::kFunnel, "true"));
        const IpmResult off =
            free_mu_solve_hs(hs, free_mu_options(IpmAcceptanceMode::kFunnel, nullptr));
        EXPECT_EQ(on.counters.diagnostics.experimental.get(kFreeMuCounter), 0);
        EXPECT_EQ(on.iterations, off.iterations);
        EXPECT_EQ(on.x, off.x);
        EXPECT_EQ(on.f, off.f);
    }
}

// The key false is the unset solve, bit for bit, and writes no counter.
TEST(FreeMuAcceptanceReset, TheKeyFalseIsTheUnsetSolve) {
    for (const IpmAcceptanceMode mode : {IpmAcceptanceMode::kFilter, IpmAcceptanceMode::kFunnel}) {
        for (const int hs : {12, 38, 43}) {
            SCOPED_TRACE(::testing::Message() << "mode " << static_cast<int>(mode) << " hs" << hs);
            const IpmResult def = free_mu_solve_hs(hs, free_mu_options(mode, nullptr));
            const IpmResult off = free_mu_solve_hs(hs, free_mu_options(mode, "false"));
            EXPECT_FALSE(off.counters.diagnostics.experimental.written(kFreeMuCounter));
            EXPECT_EQ(def.status, off.status);
            EXPECT_EQ(def.iterations, off.iterations);
            EXPECT_EQ(def.counters.factorizations, off.counters.factorizations);
            EXPECT_EQ(def.x, off.x);
            EXPECT_EQ(def.lambda, off.lambda);
            EXPECT_EQ(def.z, off.z);
            EXPECT_EQ(def.f, off.f);
        }
    }
}

} // namespace

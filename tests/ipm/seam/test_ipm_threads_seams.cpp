// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// THE INTERIOR-POINT THREAD COUNT: common.threads = 0 resolves privately to
// max(1, min(HVEN_DEFAULT_IPM_THREADS, get_core_count())), a positive count is used as it is,
// options() still reports 0, and conditional_reproducibility hands MKL a positive CNR count
// even when common.threads is 0.
//
// The session count is read through IpmSolverAccess::session_num_threads(), which reads
// KktFactorization::session_num_threads() on the live solver. The CNR test observes the
// iparm[33] write at the Pardiso boundary (PardisoIparmObserver, fault_injection.h).

#include <algorithm>
#include <memory>

#include <Eigen/Core>
#include <gtest/gtest.h>

#include <hven/detail/ipm/ipm_solver_impl.h>
#include <hven/detail/model/nlp_adapter.h>
#include <hven/detail/model/non_linear_program.h>
#include <hven/detail/model/problem_access.h>
#include <hven/detail/util/get_core_count.h>
#include <hven/ipm/ipm_solver.h>
#include <hven/linear/dense_policy.h>

#ifndef USE_ACCELERATE_SPARSE
#include <hven/detail/linear/fault_injection.h>
#endif

#include "model/support/hs071_problem.h"

namespace {

using hven_model_tests::hs071_start;
using hven_model_tests::Hs071Problem;

int expected_default_threads() {
    return std::max(1, std::min(HVEN_DEFAULT_IPM_THREADS, hven::detail::get_core_count()));
}

hven::IpmResult solve_hs071(hven::IpmSolver &solver) {
    const auto program = hven::detail::make_nlp_program(std::make_shared<Hs071Problem>());
    return solver.solve(hven::detail::problem_ref(*program), hs071_start());
}

TEST(IpmThreadsSeam, DefaultOptionsChooseTheUsableCoreCountThroughBothDoors) {
    const int expected = expected_default_threads();
    {
        hven::IpmSolver solver{hven::IpmOptions{}};
        const hven::IpmResult result = solve_hs071(solver);
        ASSERT_EQ(result.status, hven::SolveStatus::kOptimal) << result.message;
        EXPECT_EQ(hven::detail::IpmSolverAccess::session_num_threads(solver), expected);
        EXPECT_EQ(solver.options().common.threads, 0);
    }
    {
        hven::IpmSolver solver;
        solver.set_options(hven::IpmOptions{});
        const hven::IpmResult result = solve_hs071(solver);
        ASSERT_EQ(result.status, hven::SolveStatus::kOptimal) << result.message;
        EXPECT_EQ(hven::detail::IpmSolverAccess::session_num_threads(solver), expected);
        EXPECT_EQ(solver.options().common.threads, 0);
    }
}

TEST(IpmThreadsSeam, APositiveCountReachesTheSessionUnchangedThroughBothDoors) {
    constexpr int kExplicit = 37;
    {
        hven::IpmOptions options;
        options.common.threads = kExplicit;
        hven::IpmSolver solver{options};
        const hven::IpmResult result = solve_hs071(solver);
        ASSERT_EQ(result.status, hven::SolveStatus::kOptimal) << result.message;
        EXPECT_EQ(hven::detail::IpmSolverAccess::session_num_threads(solver), kExplicit);
        EXPECT_EQ(solver.options().common.threads, kExplicit);
    }
    {
        hven::IpmOptions options;
        options.common.threads = kExplicit;
        hven::IpmSolver solver;
        solver.set_options(options);
        const hven::IpmResult result = solve_hs071(solver);
        ASSERT_EQ(result.status, hven::SolveStatus::kOptimal) << result.message;
        EXPECT_EQ(hven::detail::IpmSolverAccess::session_num_threads(solver), kExplicit);
        EXPECT_EQ(solver.options().common.threads, kExplicit);
    }
}

#ifndef USE_ACCELERATE_SPARSE
TEST(IpmThreadsSeam, ConditionalReproducibilityWithZeroThreadsHandsMklAPositiveCount) {
    using hven::linear::detail::testing::PardisoIparmObserver;
    PardisoIparmObserver::reset();
    hven::IpmOptions options;
    options.common.threads = 0;
    options.linear.dense_policy = hven::linear::DensePolicy::kNever;
    options.linear.conditional_reproducibility = true;
    hven::IpmSolver solver{options};
    const hven::IpmResult result = solve_hs071(solver);
    ASSERT_EQ(result.status, hven::SolveStatus::kOptimal) << result.message;
    ASSERT_TRUE(PardisoIparmObserver::recorded);
    EXPECT_TRUE(PardisoIparmObserver::cnr_was_written);
    EXPECT_EQ(PardisoIparmObserver::cnr_written_value, expected_default_threads());
    EXPECT_GT(PardisoIparmObserver::cnr_written_value, 0);
}

TEST(IpmThreadsSeam, SetOptionsComparesTheResolvedCountUnderCnr) {
    const int expected = expected_default_threads();
    hven::IpmOptions options;
    options.common.threads = 0;
    options.linear.dense_policy = hven::linear::DensePolicy::kNever;
    options.linear.conditional_reproducibility = true;
    hven::IpmSolver solver{options};
    const auto program = hven::detail::make_nlp_program(std::make_shared<Hs071Problem>());
    const hven::IpmResult result = solver.solve(hven::detail::problem_ref(*program), hs071_start());
    ASSERT_EQ(result.status, hven::SolveStatus::kOptimal) << result.message;
    ASSERT_TRUE(solver.kkt_pattern_is_analyzed(hven::detail::problem_ref(*program)));

    hven::IpmOptions same = solver.options();
    same.common.threads = expected;
    solver.set_options(same);
    EXPECT_TRUE(solver.kkt_pattern_is_analyzed(hven::detail::problem_ref(*program)))
        << "an explicit count resolving to the same number keeps the analysis";

    hven::IpmOptions moved = solver.options();
    moved.common.threads = expected + 1;
    solver.set_options(moved);
    EXPECT_FALSE(solver.kkt_pattern_is_analyzed(hven::detail::problem_ref(*program)))
        << "a count resolving to another number reconfigures the factorization";
}
#endif

} // namespace

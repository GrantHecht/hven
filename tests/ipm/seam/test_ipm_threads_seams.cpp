// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// THE INTERIOR-POINT THREAD COUNT: common.threads = 0 resolves privately to
// max(1, min(HVEN_DEFAULT_IPM_THREADS, get_core_count())), a positive count is used as it is,
// options() still reports 0, conditional_reproducibility hands MKL a positive CNR count even
// when common.threads is 0, and another count costs the next solve one analysis, which it
// reports, unless the limit of MKL's factorization makes it the same count.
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
#include <hven/detail/linear/thread_scope.h>
#endif

#include "model/support/hs071_problem.h"
#include "support/mkl_threading.h"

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
    HVEN_SKIP_IF_MKL_SEQUENTIAL();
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
    EXPECT_EQ(PardisoIparmObserver::cnr_written_value,
              std::min(expected_default_threads(), hven::linear::detail::kMaxFactorizationThreads));
    EXPECT_GT(PardisoIparmObserver::cnr_written_value, 0);
}

class IpmThreadsSeamCnr : public testing::TestWithParam<bool> {};
INSTANTIATE_TEST_SUITE_P(OffAndOn, IpmThreadsSeamCnr, testing::Bool());

// set_options() leaves the analyzed pattern alone: the factor is the one that compares the counts.
TEST_P(IpmThreadsSeamCnr, AnotherCountIsOneAnalysisOfTheNextSolve) {
    HVEN_SKIP_IF_MKL_SEQUENTIAL();
    using hven::linear::detail::testing::PardisoIparmObserver;
    constexpr int kLimit = hven::linear::detail::kMaxFactorizationThreads;
    const int by_itself = expected_default_threads();
    hven::IpmOptions options;
    options.common.threads = 1;
    options.linear.dense_policy = hven::linear::DensePolicy::kNever;
    options.linear.conditional_reproducibility = GetParam();
    hven::IpmSolver solver{options};
    const auto program = hven::detail::make_nlp_program(std::make_shared<Hs071Problem>());
    const auto solve = [&] {
        return solver.solve(hven::detail::problem_ref(*program), hs071_start());
    };
    ASSERT_EQ(solve().status, hven::SolveStatus::kOptimal);

    int used = 1;
    for (const int set : {1, 2, kLimit, kLimit + 1, 2 * kLimit, 1, 0, by_itself}) {
        SCOPED_TRACE(set);
        options.common.threads = set;
        solver.set_options(options);
        EXPECT_TRUE(solver.kkt_pattern_is_analyzed(hven::detail::problem_ref(*program)));
        const hven::IpmResult result = solve();
        ASSERT_EQ(result.status, hven::SolveStatus::kOptimal) << result.message;
        const int now = std::min(set == 0 ? by_itself : set, kLimit);
        EXPECT_EQ(result.counters.symbolic_analyses, now == used ? 0 : 1);
        if (GetParam()) {
            EXPECT_EQ(PardisoIparmObserver::cnr_written_value, now);
        }
        used = now;
    }
}

// The solve Pardiso is asked for: the serial one with nothing set, the parallel one on request.
TEST(IpmThreadsSeam, DefaultOptionsAskPardisoForTheSerialSolve) {
    using hven::linear::detail::testing::PardisoIparmObserver;
    hven::IpmOptions options;
    options.common.threads = 4;
    options.linear.dense_policy = hven::linear::DensePolicy::kNever; // the dense arm has no Pardiso
    const auto written = [&options]() -> int {
        PardisoIparmObserver::reset();
        hven::IpmSolver solver{options};
        const auto program = hven::detail::make_nlp_program(std::make_shared<Hs071Problem>());
        const hven::IpmResult result =
            solver.solve(hven::detail::problem_ref(*program), hs071_start());
        EXPECT_EQ(result.status, hven::SolveStatus::kOptimal) << result.message;
        EXPECT_TRUE(PardisoIparmObserver::recorded);
        EXPECT_TRUE(PardisoIparmObserver::solve_parallelism_was_written);
        return PardisoIparmObserver::solve_parallelism_written_value;
    };
    EXPECT_EQ(written(), 1);
    options.linear.solve_parallelism = hven::IpmSolveParallelism::kAdaptivePartitioning;
    EXPECT_EQ(written(), 0);
}
#endif

} // namespace

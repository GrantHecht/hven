// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// THE INTERIOR-POINT THREAD COUNT ON MKL: another common.threads costs the next solve one
// analysis, which it reports, unless the limit of MKL's factorization makes it the same count.
// With conditional_reproducibility MKL is given the count the analysis runs on, observed at the
// Pardiso boundary (PardisoIparmObserver, fault_injection.h).

#ifndef USE_ACCELERATE_SPARSE

#include <algorithm>
#include <memory>

#include <gtest/gtest.h>

#include <hven/detail/ipm/ipm_solver_impl.h>
#include <hven/detail/linear/fault_injection.h>
#include <hven/detail/linear/thread_scope.h>
#include <hven/detail/model/nlp_adapter.h>
#include <hven/detail/model/non_linear_program.h>
#include <hven/detail/model/problem_access.h>
#include <hven/ipm/ipm_solver.h>
#include <hven/linear/dense_policy.h>

#include "model/support/hs071_problem.h"
#include "support/mkl_threading.h"

namespace {

using hven_model_tests::hs071_start;
using hven_model_tests::Hs071Problem;

class IpmThreadsSeamCnr : public testing::TestWithParam<bool> {};
INSTANTIATE_TEST_SUITE_P(OffAndOn, IpmThreadsSeamCnr, testing::Bool());

// set_options() leaves the analyzed pattern alone: the factor is the one that compares the counts.
TEST_P(IpmThreadsSeamCnr, AnotherCountIsOneAnalysisOfTheNextSolve) {
    HVEN_SKIP_IF_MKL_SEQUENTIAL();
    using hven::linear::detail::testing::PardisoIparmObserver;
    constexpr int kLimit = hven::linear::detail::kMaxFactorizationThreads;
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
    for (const int set : {1, 2, kLimit, kLimit + 1, 2 * kLimit, 1, HVEN_DEFAULT_IPM_THREADS}) {
        SCOPED_TRACE(set);
        options.common.threads = set;
        solver.set_options(options);
        EXPECT_TRUE(solver.kkt_pattern_is_analyzed(hven::detail::problem_ref(*program)));
        const hven::IpmResult result = solve();
        ASSERT_EQ(result.status, hven::SolveStatus::kOptimal) << result.message;
        const int now = std::min(set, kLimit);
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

} // namespace

#endif

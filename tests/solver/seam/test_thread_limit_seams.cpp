// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// common.threads takes any count. One above the limit of MKL's sparse factorization is neither
// refused nor changed in options(); the solve ends as usual, and the analysis, the factorizations
// and the solves of the sparse backend are issued on the limit. Read from ThreadCountObserver
// (hven/detail/linear/fault_injection.h), since no public value tells it. That the dense Cholesky
// factorization of the SQP engine is given such a count unchanged is tested in
// tests/sqp/seam/test_kernel_low_rank_seams.cpp.
//
// OMP_THREAD_LIMIT below that limit lowers it: tests/solver/CMakeLists.txt runs these tests a
// second time with the variable set.

#include <algorithm>
#include <cstdlib>
#include <memory>

#include <gtest/gtest.h>

#include <hven/detail/linear/fault_injection.h>
#include <hven/detail/linear/thread_scope.h>
#include <hven/ipm/ipm_solver.h>
#include <hven/linear/dense_policy.h>
#include <hven/model/problem.h>
#include <hven/solver/solve_result.h>
#include <hven/sqp/sqp_solver.h>

#include "model/support/hs071_problem.h"
#include "support/mkl_threading.h"
#include "support/sqp_walk.h"

namespace {

using hven::linear::detail::kMaxFactorizationThreads;
using hven::linear::detail::testing::ThreadCountObserver;

constexpr int kMany = 64;

// docs/concurrency.md and the option texts name this number: change them with it.
static_assert(kMaxFactorizationThreads == 6);

// The most threads the sparse backend may be given in this process.
int limit_here() {
    const char *set = std::getenv("OMP_THREAD_LIMIT");
    return set == nullptr ? kMaxFactorizationThreads
                          : std::clamp(std::atoi(set), 1, kMaxFactorizationThreads);
}

// The solver is built, keeps the count, solves, and called the sparse backend on the limit.
template <class Solver, class Options> void expect_solve_on_the_limit(Options options) {
    options.common.threads = kMany;
    options.linear.dense_policy = hven::linear::DensePolicy::kNever;
    ThreadCountObserver::reset();
    Solver solver{options};
    // The interior-point constructor lowers the count to the cores of the machine.
    solver.set_options(options);
    EXPECT_EQ(solver.options().common.threads, kMany);
    hven::Problem problem(std::make_shared<hven_model_tests::Hs071Problem>());
    const auto result = solver.solve(problem, hven_model_tests::hs071_start());
    ASSERT_EQ(result.status, hven::SolveStatus::kOptimal) << result.message;
    EXPECT_NEAR(result.f, 17.0140173, 1e-5);
#if !defined(USE_ACCELERATE_SPARSE) && !HVEN_TEST_MKL_SEQUENTIAL
    EXPECT_EQ(ThreadCountObserver::analysis_config_num_threads, limit_here());
    EXPECT_EQ(ThreadCountObserver::factorize_config_num_threads, limit_here());
    EXPECT_EQ(ThreadCountObserver::last_config_num_threads, limit_here());
#endif
}

TEST(ThreadLimitSeam, TheInteriorPointSolverTakesAnyCountAndFactorizesOnTheLimit) {
    expect_solve_on_the_limit<hven::IpmSolver>(hven::IpmOptions{});
}

// The active-set walk, whose KKT matrix goes to the sparse backend. The equality basis is off: its
// own factorizations run on one thread.
TEST(ThreadLimitSeam, TheSqpSolverTakesAnyCountAndFactorizesOnTheLimit) {
    hven::SqpOptions options = hven::test_support::with_sqp_walk();
    options.advanced.equality_basis = false;
    expect_solve_on_the_limit<hven::SqpSolver>(options);
}

} // namespace

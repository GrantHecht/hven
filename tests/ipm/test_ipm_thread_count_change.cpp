// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// Two solves of one program whose factorizations have another thread count: `common.threads`
// changed through set_options(), or the second solve called inside an OpenMP parallel region and a
// third one outside it again. On MKL each change repeats the analysis and reports it. When the
// second solve kept the first one's, made on more threads, its factorizations were wrong or ended
// in a segmentation fault, so the solves of each case run in a child process.

#include <cmath>
#include <cstdlib>
#include <memory>
#include <string>

#include <gtest/gtest.h>

#ifndef USE_ACCELERATE_SPARSE
#include <mkl_service.h>
#endif

#include <hven/detail/linear/thread_scope.h>
#include <hven/detail/model/nlp_adapter.h>
#include <hven/detail/model/non_linear_program.h>
#include <hven/detail/model/problem_access.h>
#include <hven/ipm/ipm_solver.h>
#include <hven/model/nlp.h>

#include "support/mkl_threading.h"

#if defined(_OPENMP) && !defined(USE_ACCELERATE_SPARSE) && !HVEN_TEST_MKL_SEQUENTIAL
#define HVEN_TEST_PARALLEL_REGION 1
// Declared here because the compiler's omp.h need not be installed.
extern "C" int omp_get_thread_num(void);
#endif

namespace {

constexpr int kMost = hven::linear::detail::kMaxFactorizationThreads;

// A made-up control problem on an m x m grid: states y and controls u, -Laplace y + y^3 = u,
// -2 <= u <= 2, the distance of y to a target and the size of u minimized. Its KKT system has
// 3 m^2 rows, too many for the dense factorization from m = 9 on.
struct GridControl : hven::Nlp {
    explicit GridControl(int grid) : m(grid), cells(grid * grid) {}
    int m;
    int cells;

    int neighbours(int c, int (&out)[4]) const {
        int n = 0;
        if (c % m > 0) {
            out[n++] = c - 1;
        }
        if (c % m + 1 < m) {
            out[n++] = c + 1;
        }
        if (c >= m) {
            out[n++] = c - m;
        }
        if (c + m < cells) {
            out[n++] = c + m;
        }
        return n;
    }
    double target(int c) const { return std::sin(0.4 * (c % m)) * std::cos(0.3 * (c / m)); }

    hven::NlpDimensions dimensions() const override {
        // Per cell its own state, its control and each neighbour's state.
        return {2 * cells, cells, 2 * cells + 4 * m * (m - 1), 2 * cells};
    }
    void bounds(hven::VecRef xl, hven::VecRef xu, hven::VecRef gl, hven::VecRef gu) const override {
        xl.head(cells).setConstant(-hven::kInfinity);
        xu.head(cells).setConstant(hven::kInfinity);
        xl.tail(cells).setConstant(-2.0);
        xu.tail(cells).setConstant(2.0);
        gl.setZero();
        gu.setZero();
    }
    double eval_f(hven::ConstVecRef x) const override {
        double f = 0.0;
        for (int c = 0; c < cells; ++c) {
            const double d = x[c] - target(c);
            f += 0.5 * d * d + 0.005 * x[cells + c] * x[cells + c];
        }
        return f;
    }
    void eval_grad_f(hven::ConstVecRef x, hven::VecRef g) const override {
        for (int c = 0; c < cells; ++c) {
            g[c] = x[c] - target(c);
            g[cells + c] = 0.01 * x[cells + c];
        }
    }
    void eval_g(hven::ConstVecRef x, hven::VecRef g) const override {
        int adjacent[4];
        for (int c = 0; c < cells; ++c) {
            g[c] = 4.0 * x[c] + x[c] * x[c] * x[c] - x[cells + c];
            for (int k = neighbours(c, adjacent) - 1; k >= 0; --k) {
                g[c] -= x[adjacent[k]];
            }
        }
    }
    void jacobian_structure(hven::IndexVecRef rows, hven::IndexVecRef cols) const override {
        int adjacent[4];
        int e = 0;
        for (int c = 0; c < cells; ++c) {
            rows[e] = c;
            cols[e++] = c;
            rows[e] = c;
            cols[e++] = cells + c;
            const int n = neighbours(c, adjacent);
            for (int k = 0; k < n; ++k) {
                rows[e] = c;
                cols[e++] = adjacent[k];
            }
        }
    }
    void eval_jacobian(hven::ConstVecRef x, hven::VecRef values) const override {
        int adjacent[4];
        int e = 0;
        for (int c = 0; c < cells; ++c) {
            values[e++] = 4.0 + 3.0 * x[c] * x[c];
            values[e++] = -1.0;
            for (int k = neighbours(c, adjacent); k > 0; --k) {
                values[e++] = -1.0;
            }
        }
    }
    void hessian_structure(hven::IndexVecRef rows, hven::IndexVecRef cols) const override {
        for (int i = 0; i < 2 * cells; ++i) {
            rows[i] = i;
            cols[i] = i;
        }
    }
    void eval_hessian(hven::ConstVecRef x, double obj_factor, hven::ConstVecRef lambda,
                      hven::VecRef values) const override {
        for (int c = 0; c < cells; ++c) {
            values[c] = obj_factor + 6.0 * lambda[c] * x[c];
            values[cells + c] = 0.01 * obj_factor;
        }
    }
    std::string name() const override { return "GridControl"; }
};

// 0: both solves end optimal at one objective, and the second reports `analyses` analyses; 1 or 2:
// that solve does not end optimal; 3: the objectives differ; 4: the number of analyses is another
// one. After a second solve in a region a third one is made outside, which is to end as the first
// did and to report `analyses` analyses too; 5: it does not.
int solve_twice(int grid, int first, int second, int analyses, bool second_in_a_region = false) {
#ifndef USE_ACCELERATE_SPARSE
    // MKL may otherwise use fewer threads than it is given on a machine with few cores.
    mkl_set_dynamic(0);
#endif
#if defined(USE_ACCELERATE_SPARSE) || HVEN_TEST_MKL_SEQUENTIAL
    analyses = 0; // one analysis serves every count
#endif
    const auto program = hven::detail::make_nlp_program(std::make_shared<GridControl>(grid));
    const Eigen::VectorXd start = Eigen::VectorXd::Zero(2 * grid * grid);
    hven::IpmOptions options;
    options.common.verbosity = hven::Verbosity::kSilent;
    options.common.threads = first;
    hven::IpmSolver solver;
    // Not through the constructor, which lowers the count to the cores of the machine.
    solver.set_options(options);
    const hven::IpmResult a = solver.solve(hven::detail::problem_ref(*program), start);
    if (a.status != hven::SolveStatus::kOptimal) {
        return 1;
    }
    options = solver.options();
    options.common.threads = second;
    solver.set_options(options);
    hven::IpmResult b;
    const auto solve_again = [&] { b = solver.solve(hven::detail::problem_ref(*program), start); };
    if (second_in_a_region) {
#ifdef HVEN_TEST_PARALLEL_REGION
#pragma omp parallel num_threads(2)
        if (omp_get_thread_num() == 0) {
            solve_again(); // an exception ends this child process, which fails the test
        }
#endif
    } else {
        solve_again();
    }
    if (b.status != hven::SolveStatus::kOptimal) {
        return 2;
    }
    if (!(std::abs(a.f - b.f) <= 1e-6 * (1.0 + std::abs(a.f)))) {
        return 3;
    }
    if (b.kkt_analyses_total - a.kkt_analyses_total != analyses ||
        b.counters.symbolic_analyses != analyses) {
        return 4;
    }
    if (second_in_a_region) {
        const hven::IpmResult c = solver.solve(hven::detail::problem_ref(*program), start);
        if (c.status != hven::SolveStatus::kOptimal ||
            !(std::abs(a.f - c.f) <= 1e-6 * (1.0 + std::abs(a.f))) ||
            c.counters.symbolic_analyses != analyses) {
            return 5;
        }
    }
    return 0;
}

TEST(IpmThreadCountChangeDeathTest, ASolveOnAnotherCountThanTheOneBeforeEndsAtTheSameOptimum) {
    GTEST_FLAG_SET(death_test_style, "threadsafe");
    EXPECT_EXIT(std::_Exit(solve_twice(12, kMost, 1, 1)), testing::ExitedWithCode(0), "");
    EXPECT_EXIT(std::_Exit(solve_twice(24, kMost, 1, 1)), testing::ExitedWithCode(0), "");
    EXPECT_EXIT(std::_Exit(solve_twice(24, 1, kMost, 1)), testing::ExitedWithCode(0), "");
    EXPECT_EXIT(std::_Exit(solve_twice(12, kMost, kMost, 0)), testing::ExitedWithCode(0), "");
    // Counts that the limit brings to one.
    EXPECT_EXIT(std::_Exit(solve_twice(12, 2 * kMost, kMost, 0)), testing::ExitedWithCode(0), "");
}

#ifdef HVEN_TEST_PARALLEL_REGION
TEST(IpmThreadCountChangeDeathTest, ASolveInsideAParallelRegionEndsAtTheSameOptimum) {
    GTEST_FLAG_SET(death_test_style, "threadsafe");
    EXPECT_EXIT(std::_Exit(solve_twice(12, kMost, kMost, 1, true)), testing::ExitedWithCode(0), "");
    EXPECT_EXIT(std::_Exit(solve_twice(24, kMost, kMost, 1, true)), testing::ExitedWithCode(0), "");
}
#endif

} // namespace

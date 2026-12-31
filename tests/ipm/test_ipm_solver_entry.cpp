// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

#include <cmath>
#include <cstddef>
#include <limits>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <type_traits>
#include <vector>

#include <gtest/gtest.h>

#ifdef USE_ACCELERATE_SPARSE
#include <hven/detail/ipm/accelerate_threads.h>
#endif
#include <hven/detail/ipm/ipm_phase_status.h>
#include <hven/detail/model/nlp_adapter.h>
#include <hven/detail/model/non_linear_program.h>
#include <hven/detail/model/problem_access.h>
#include <hven/detail/solver/result_access.h>
#include <hven/ipm/ipm_solver.h>
#include <hven/model/nlp.h>
#include <hven/trace/trace.h>

#include "ipm/support/declared_route.h" // NOLINT(build/include_subdir)
#include "ipm/support/ipm_row_view.h"
#include "support/ipm_v020_search.h"

namespace {
constexpr double kSolverInf = std::numeric_limits<double>::infinity();
} // namespace

using hven::Nlp;
using hven::detail::ConstEigenRef;

// The canonical Ipopt HS071 example: n=4, one lower-bounded product row, one
// equality sphere row, dense Jacobian and Hessian.
struct Hs071Problem : Nlp {
    hven::NlpDimensions dimensions() const override {
        return {num_vars(), num_cons(), num_jac_nonzeros(), num_hess_nonzeros()};
    }

    int num_vars() const { return 4; }
    int num_cons() const { return 2; }
    int num_jac_nonzeros() const { return 8; }
    int num_hess_nonzeros() const { return 10; }

    void bounds(hven::VecRef xl, hven::VecRef xu, hven::VecRef gl, hven::VecRef gu) const override {
        xl << 1.0, 1.0, 1.0, 1.0;
        xu << 5.0, 5.0, 5.0, 5.0;
        gl << 25.0, 40.0;
        gu << kSolverInf, 40.0;
    }
    double eval_f(hven::ConstVecRef x) const override {
        double f = 0.0;
        f = x[0] * x[3] * (x[0] + x[1] + x[2]) + x[2];
        return f;
    }
    void eval_grad_f(hven::ConstVecRef x, hven::VecRef g) const override {
        g[0] = x[3] * (2.0 * x[0] + x[1] + x[2]);
        g[1] = x[0] * x[3];
        g[2] = x[0] * x[3] + 1.0;
        g[3] = x[0] * (x[0] + x[1] + x[2]);
    }
    void eval_g(hven::ConstVecRef x, hven::VecRef g) const override {
        g[0] = x[0] * x[1] * x[2] * x[3];
        g[1] = x[0] * x[0] + x[1] * x[1] + x[2] * x[2] + x[3] * x[3];
    }
    void jacobian_structure(hven::IndexVecRef r, hven::IndexVecRef c) const override {
        r << 0, 0, 0, 0, 1, 1, 1, 1;
        c << 0, 1, 2, 3, 0, 1, 2, 3;
    }
    void hessian_structure(hven::IndexVecRef r, hven::IndexVecRef c) const override {
        r << 0, 1, 1, 2, 2, 2, 3, 3, 3, 3;
        c << 0, 0, 1, 0, 1, 2, 0, 1, 2, 3;
    }
    void eval_jacobian(hven::ConstVecRef x, hven::VecRef v) const override {
        v[0] = x[1] * x[2] * x[3];
        v[1] = x[0] * x[2] * x[3];
        v[2] = x[0] * x[1] * x[3];
        v[3] = x[0] * x[1] * x[2];
        v[4] = 2.0 * x[0];
        v[5] = 2.0 * x[1];
        v[6] = 2.0 * x[2];
        v[7] = 2.0 * x[3];
    }
    void eval_hessian(hven::ConstVecRef x, double obj_factor, hven::ConstVecRef lambda,
                      hven::VecRef v) const override {
        const double x0 = x[0], x1 = x[1], x2 = x[2], x3 = x[3];
        v[0] = obj_factor * 2 * x3 + lambda[1] * 2;
        v[1] = obj_factor * x3 + lambda[0] * x2 * x3;
        v[2] = lambda[1] * 2;
        v[3] = obj_factor * x3 + lambda[0] * x1 * x3;
        v[4] = lambda[0] * x0 * x3;
        v[5] = lambda[1] * 2;
        v[6] = obj_factor * (2 * x0 + x1 + x2) + lambda[0] * x1 * x2;
        v[7] = obj_factor * x0 + lambda[0] * x0 * x2;
        v[8] = obj_factor * x0 + lambda[0] * x0 * x1;
        v[9] = lambda[1] * 2;
    }
    std::string name() const override { return "Hs071Problem"; }
};

TEST(IpmSolverEntry, Hs071ConvergesToKnownOptimum) {
    const auto program = hven::detail::make_nlp_program(std::make_shared<Hs071Problem>());
    hven::IpmSolver solver;
    hven::IpmResult result;
    {
        auto o = solver.options();
        o.common.verbosity = hven::Verbosity::kSilent;
        solver.set_options(std::move(o));
    }
    Eigen::VectorXd x0(4);
    x0 << 1.0, 5.0, 5.0, 1.0;
    result = solver.solve(hven::detail::problem_ref(*program), x0);
    auto flag = result.status;
    EXPECT_EQ(flag, hven::SolveStatus::kOptimal);
    Eigen::VectorXd x = result.x;
    Eigen::VectorXd expect(4);
    expect << 1.00000000, 4.74299963, 3.82114998, 1.37940829;
    EXPECT_LT((x - expect).lpNorm<Eigen::Infinity>(), 1e-5);
}

// SolveResult::bound_lmults_ pin: HS071's x[0] sits exactly on its active
// lower bound (xl[0] == 1.0 == x*[0]) at the known optimum above, and the
// other three variables are strictly interior. The exposed z must therefore
// be the right dimension (one entry per solver primal, since HS071 has no
// eliminated variables) and follow the sign convention nlp_model.h pins:
// >= 0 at an active lower bound, ~0 when free.
TEST(IpmSolverEntry, Hs071BoundDualsMatchActiveLowerBound) {
    const auto program = hven::detail::make_nlp_program(std::make_shared<Hs071Problem>());
    hven::IpmSolver solver;
    hven::IpmResult result;
    {
        auto o = solver.options();
        o.common.verbosity = hven::Verbosity::kSilent;
        solver.set_options(std::move(o));
    }
    Eigen::VectorXd x0(4);
    x0 << 1.0, 5.0, 5.0, 1.0;
    result = solver.solve(hven::detail::problem_ref(*program), x0);
    ASSERT_EQ(result.status, hven::SolveStatus::kOptimal);

    const Eigen::VectorXd &z = result.z;
    ASSERT_EQ(z.size(), 4);
    EXPECT_GT(z[0], 1e-6);        // active lower bound: z >= 0, and strictly so here
    EXPECT_NEAR(z[1], 0.0, 1e-6); // free
    EXPECT_NEAR(z[2], 0.0, 1e-6); // free
    EXPECT_NEAR(z[3], 0.0, 1e-6); // free
}

// Unconstrained Rosenbrock: exercises the objective-owned Hessian path (no
// constraint rows at all).
struct RosenbrockProblem : Nlp {
    hven::NlpDimensions dimensions() const override {
        return {num_vars(), num_cons(), num_jac_nonzeros(), num_hess_nonzeros()};
    }

    int num_vars() const { return 2; }
    int num_cons() const { return 0; }
    int num_jac_nonzeros() const { return 0; }
    int num_hess_nonzeros() const { return 3; }

    void bounds(hven::VecRef xl, hven::VecRef xu, hven::VecRef, hven::VecRef) const override {
        xl << -kSolverInf, -kSolverInf;
        xu << kSolverInf, kSolverInf;
    }
    double eval_f(hven::ConstVecRef x) const override {
        double f = 0.0;
        const double a = 1.0 - x[0];
        const double b = x[1] - x[0] * x[0];
        f = a * a + 100.0 * b * b;
        return f;
    }
    void eval_grad_f(hven::ConstVecRef x, hven::VecRef g) const override {
        const double b = x[1] - x[0] * x[0];
        g[0] = -2.0 * (1.0 - x[0]) - 400.0 * x[0] * b;
        g[1] = 200.0 * b;
    }
    void eval_g(hven::ConstVecRef, hven::VecRef) const override {}
    void jacobian_structure(hven::IndexVecRef, hven::IndexVecRef) const override {}
    void hessian_structure(hven::IndexVecRef r, hven::IndexVecRef c) const override {
        r << 0, 1, 1;
        c << 0, 0, 1;
    }
    void eval_jacobian(hven::ConstVecRef, hven::VecRef) const override {}
    void eval_hessian(hven::ConstVecRef x, double obj_factor, hven::ConstVecRef,
                      hven::VecRef v) const override {
        const double b = x[1] - x[0] * x[0];
        v[0] = obj_factor * (2.0 - 400.0 * b + 800.0 * x[0] * x[0]);
        v[1] = obj_factor * (-400.0 * x[0]);
        v[2] = obj_factor * 200.0;
    }
    std::string name() const override { return "RosenbrockProblem"; }
};

TEST(IpmSolverEntry, RosenbrockConvergesToKnownOptimum) {
    const auto program = hven::detail::make_nlp_program(std::make_shared<RosenbrockProblem>());
    hven::IpmSolver solver;
    hven::IpmResult result;
    {
        auto o = solver.options();
        o.common.verbosity = hven::Verbosity::kSilent;
        solver.set_options(std::move(o));
    }
    Eigen::VectorXd x0(2);
    x0 << -1.2, 1.0;
    result = solver.solve(hven::detail::problem_ref(*program), x0);
    auto flag = result.status;
    EXPECT_EQ(flag, hven::SolveStatus::kOptimal);
    Eigen::VectorXd x = result.x;
    Eigen::VectorXd expect(2);
    expect << 1.0, 1.0;
    EXPECT_LT((x - expect).lpNorm<Eigen::Infinity>(), 1e-6);
}

// f = x0^2 + x1^2 subject to x0 + x1 = 2 -- optimum (1, 1); the Ipopt-sign
// multiplier satisfies 2*x_i + lambda = 0, so lambda = -2.
struct EqOnlyProblem : Nlp {
    hven::NlpDimensions dimensions() const override {
        return {num_vars(), num_cons(), num_jac_nonzeros(), num_hess_nonzeros()};
    }

    int num_vars() const { return 2; }
    int num_cons() const { return 1; }
    int num_jac_nonzeros() const { return 2; }
    int num_hess_nonzeros() const { return 2; }

    void bounds(hven::VecRef xl, hven::VecRef xu, hven::VecRef gl, hven::VecRef gu) const override {
        xl << -kSolverInf, -kSolverInf;
        xu << kSolverInf, kSolverInf;
        gl << 2.0;
        gu << 2.0;
    }
    double eval_f(hven::ConstVecRef x) const override {
        double f = 0.0;
        f = x[0] * x[0] + x[1] * x[1];
        return f;
    }
    void eval_grad_f(hven::ConstVecRef x, hven::VecRef g) const override {
        g[0] = 2.0 * x[0];
        g[1] = 2.0 * x[1];
    }
    void eval_g(hven::ConstVecRef x, hven::VecRef g) const override { g[0] = x[0] + x[1]; }
    void jacobian_structure(hven::IndexVecRef r, hven::IndexVecRef c) const override {
        r << 0, 0;
        c << 0, 1;
    }
    void hessian_structure(hven::IndexVecRef r, hven::IndexVecRef c) const override {
        r << 0, 1;
        c << 0, 1;
    }
    void eval_jacobian(hven::ConstVecRef, hven::VecRef v) const override {
        v[0] = 1.0;
        v[1] = 1.0;
    }
    void eval_hessian(hven::ConstVecRef, double obj_factor, hven::ConstVecRef,
                      hven::VecRef v) const override {
        v[0] = 2.0 * obj_factor;
        v[1] = 2.0 * obj_factor;
    }
    std::string name() const override { return "EqOnlyProblem"; }
};

TEST(IpmSolverEntry, EqualityMultiplierHasIpoptSign) {
    const auto route = hven_ipm_tests::transcribe(std::make_shared<EqOnlyProblem>());
    hven::IpmSolver solver;
    hven::IpmResult result;
    {
        auto o = solver.options();
        o.common.verbosity = hven::Verbosity::kSilent;
        solver.set_options(std::move(o));
    }
    Eigen::VectorXd x0 = Eigen::VectorXd::Zero(2);
    result = solver.solve(hven::detail::problem_ref(*route.program), x0);
    ASSERT_EQ(result.status, hven::SolveStatus::kOptimal);
    EXPECT_NEAR(
        route.model->compose_user_multipliers(hven::detail::engine_rows(result).lambda_e,
                                              hven::detail::engine_rows(result).lambda_i)[0],
        -2.0, 1e-5);
}

// f = x0^2 subject to x0 >= 1 -- optimum x0 = 1, active lower bound, Ipopt
// multiplier is negative there (lambda = -2).
struct LowerBoundRowProblem : Nlp {
    hven::NlpDimensions dimensions() const override {
        return {num_vars(), num_cons(), num_jac_nonzeros(), num_hess_nonzeros()};
    }

    int num_vars() const { return 1; }
    int num_cons() const { return 1; }
    int num_jac_nonzeros() const { return 1; }
    int num_hess_nonzeros() const { return 1; }

    void bounds(hven::VecRef xl, hven::VecRef xu, hven::VecRef gl, hven::VecRef gu) const override {
        xl << -kSolverInf;
        xu << kSolverInf;
        gl << 1.0;
        gu << kSolverInf;
    }
    double eval_f(hven::ConstVecRef x) const override {
        double f = 0.0;
        f = x[0] * x[0];
        return f;
    }
    void eval_grad_f(hven::ConstVecRef x, hven::VecRef g) const override { g[0] = 2.0 * x[0]; }
    void eval_g(hven::ConstVecRef x, hven::VecRef g) const override { g[0] = x[0]; }
    void jacobian_structure(hven::IndexVecRef r, hven::IndexVecRef c) const override {
        r << 0;
        c << 0;
    }
    void hessian_structure(hven::IndexVecRef r, hven::IndexVecRef c) const override {
        r << 0;
        c << 0;
    }
    void eval_jacobian(hven::ConstVecRef, hven::VecRef v) const override { v[0] = 1.0; }
    void eval_hessian(hven::ConstVecRef, double obj_factor, hven::ConstVecRef,
                      hven::VecRef v) const override {
        v[0] = 2.0 * obj_factor;
    }
    std::string name() const override { return "LowerBoundRowProblem"; }
};

TEST(IpmSolverEntry, LowerBoundedRowActiveWithNegativeIpoptMultiplier) {
    const auto route = hven_ipm_tests::transcribe(std::make_shared<LowerBoundRowProblem>());
    hven::IpmSolver solver;
    hven::IpmResult result;
    {
        auto o = solver.options();
        o.common.verbosity = hven::Verbosity::kSilent;
        solver.set_options(std::move(o));
    }
    Eigen::VectorXd x0(1);
    x0 << 3.0;
    result = solver.solve(hven::detail::problem_ref(*route.program), x0);
    ASSERT_EQ(result.status, hven::SolveStatus::kOptimal);
    EXPECT_NEAR(result.x[0], 1.0, 1e-5);
    EXPECT_NEAR(
        route.model->compose_user_multipliers(hven::detail::engine_rows(result).lambda_e,
                                              hven::detail::engine_rows(result).lambda_i)[0],
        -2.0, 1e-5);
}

// f = (x0-3)^2 subject to 1 <= x0 <= 2 (a Range row) -- optimum x0 = 2, active
// upper end, positive Ipopt multiplier (lambda = +2).
struct RangeRowProblem : Nlp {
    hven::NlpDimensions dimensions() const override {
        return {num_vars(), num_cons(), num_jac_nonzeros(), num_hess_nonzeros()};
    }

    int num_vars() const { return 1; }
    int num_cons() const { return 1; }
    int num_jac_nonzeros() const { return 1; }
    int num_hess_nonzeros() const { return 1; }

    void bounds(hven::VecRef xl, hven::VecRef xu, hven::VecRef gl, hven::VecRef gu) const override {
        xl << -kSolverInf;
        xu << kSolverInf;
        gl << 1.0;
        gu << 2.0;
    }
    double eval_f(hven::ConstVecRef x) const override {
        double f = 0.0;
        const double d = x[0] - 3.0;
        f = d * d;
        return f;
    }
    void eval_grad_f(hven::ConstVecRef x, hven::VecRef g) const override {
        g[0] = 2.0 * (x[0] - 3.0);
    }
    void eval_g(hven::ConstVecRef x, hven::VecRef g) const override { g[0] = x[0]; }
    void jacobian_structure(hven::IndexVecRef r, hven::IndexVecRef c) const override {
        r << 0;
        c << 0;
    }
    void hessian_structure(hven::IndexVecRef r, hven::IndexVecRef c) const override {
        r << 0;
        c << 0;
    }
    void eval_jacobian(hven::ConstVecRef, hven::VecRef v) const override { v[0] = 1.0; }
    void eval_hessian(hven::ConstVecRef, double obj_factor, hven::ConstVecRef,
                      hven::VecRef v) const override {
        v[0] = 2.0 * obj_factor;
    }
    std::string name() const override { return "RangeRowProblem"; }
};

TEST(IpmSolverEntry, RangeRowActiveAtUpperWithPositiveIpoptMultiplier) {
    const auto route = hven_ipm_tests::transcribe(std::make_shared<RangeRowProblem>());
    hven::IpmSolver solver;
    hven::IpmResult result;
    {
        auto o = solver.options();
        o.common.verbosity = hven::Verbosity::kSilent;
        solver.set_options(std::move(o));
    }
    Eigen::VectorXd x0(1);
    x0 << 1.5;
    result = solver.solve(hven::detail::problem_ref(*route.program), x0);
    ASSERT_EQ(result.status, hven::SolveStatus::kOptimal);
    EXPECT_NEAR(result.x[0], 2.0, 1e-5);
    EXPECT_NEAR(
        route.model->compose_user_multipliers(hven::detail::engine_rows(result).lambda_e,
                                              hven::detail::engine_rows(result).lambda_i)[0],
        2.0, 1e-5);
}

// f = (x0-5)^2, n=1, m=1 with the single row unbounded on both sides (a Free
// row the classification drops from the transcription entirely). Solves
// unconstrained to x0 = 5; the dropped row's multiplier reads back as 0.
struct FreeRowProblem : Nlp {
    hven::NlpDimensions dimensions() const override {
        return {num_vars(), num_cons(), num_jac_nonzeros(), num_hess_nonzeros()};
    }

    int num_vars() const { return 1; }
    int num_cons() const { return 1; }
    int num_jac_nonzeros() const { return 1; }
    int num_hess_nonzeros() const { return 1; }

    void bounds(hven::VecRef xl, hven::VecRef xu, hven::VecRef gl, hven::VecRef gu) const override {
        xl << -kSolverInf;
        xu << kSolverInf;
        gl << -kSolverInf;
        gu << kSolverInf;
    }
    double eval_f(hven::ConstVecRef x) const override {
        double f = 0.0;
        const double d = x[0] - 5.0;
        f = d * d;
        return f;
    }
    void eval_grad_f(hven::ConstVecRef x, hven::VecRef g) const override {
        g[0] = 2.0 * (x[0] - 5.0);
    }
    void eval_g(hven::ConstVecRef x, hven::VecRef g) const override { g[0] = x[0]; }
    void jacobian_structure(hven::IndexVecRef r, hven::IndexVecRef c) const override {
        r << 0;
        c << 0;
    }
    void hessian_structure(hven::IndexVecRef r, hven::IndexVecRef c) const override {
        r << 0;
        c << 0;
    }
    void eval_jacobian(hven::ConstVecRef, hven::VecRef v) const override { v[0] = 1.0; }
    void eval_hessian(hven::ConstVecRef, double obj_factor, hven::ConstVecRef,
                      hven::VecRef v) const override {
        v[0] = 2.0 * obj_factor;
    }
    std::string name() const override { return "FreeRowProblem"; }
};

TEST(IpmSolverEntry, FreeRowDroppedFromTranscriptionReadsZeroMultiplier) {
    const auto route = hven_ipm_tests::transcribe(std::make_shared<FreeRowProblem>());
    hven::IpmSolver solver;
    hven::IpmResult result;
    {
        auto o = solver.options();
        o.common.verbosity = hven::Verbosity::kSilent;
        solver.set_options(std::move(o));
    }
    Eigen::VectorXd x0(1);
    x0 << 0.0;
    result = solver.solve(hven::detail::problem_ref(*route.program), x0);
    ASSERT_EQ(result.status, hven::SolveStatus::kOptimal);
    EXPECT_NEAR(result.x[0], 5.0, 1e-5);
    EXPECT_NEAR(
        route.model->compose_user_multipliers(hven::detail::engine_rows(result).lambda_e,
                                              hven::detail::engine_rows(result).lambda_i)[0],
        0.0, 1e-14);
}

// f = (x0-1)^2 + (x1-1)^2, no constraint rows, x1 fixed via x_lower == x_upper.
// Exercises the adapter's native fixed-variable treatment.
struct FixedVarProblem : Nlp {
    hven::NlpDimensions dimensions() const override {
        return {num_vars(), num_cons(), num_jac_nonzeros(), num_hess_nonzeros()};
    }

    int num_vars() const { return 2; }
    int num_cons() const { return 0; }
    int num_jac_nonzeros() const { return 0; }
    int num_hess_nonzeros() const { return 2; }

    void bounds(hven::VecRef xl, hven::VecRef xu, hven::VecRef, hven::VecRef) const override {
        xl << -kSolverInf, 3.0;
        xu << kSolverInf, 3.0;
    }
    double eval_f(hven::ConstVecRef x) const override {
        double f = 0.0;
        const double a = x[0] - 1.0, b = x[1] - 1.0;
        f = a * a + b * b;
        return f;
    }
    void eval_grad_f(hven::ConstVecRef x, hven::VecRef g) const override {
        g[0] = 2.0 * (x[0] - 1.0);
        g[1] = 2.0 * (x[1] - 1.0);
    }
    void eval_g(hven::ConstVecRef, hven::VecRef) const override {}
    void jacobian_structure(hven::IndexVecRef, hven::IndexVecRef) const override {}
    void hessian_structure(hven::IndexVecRef r, hven::IndexVecRef c) const override {
        r << 0, 1;
        c << 0, 1;
    }
    void eval_jacobian(hven::ConstVecRef, hven::VecRef) const override {}
    void eval_hessian(hven::ConstVecRef, double obj_factor, hven::ConstVecRef,
                      hven::VecRef v) const override {
        v[0] = 2.0 * obj_factor;
        v[1] = 2.0 * obj_factor;
    }
    std::string name() const override { return "FixedVarProblem"; }
};

TEST(IpmSolverEntry, FixedVariableSolvesExactlyAtItsFixedValue) {
    const auto program = hven::detail::make_nlp_program(std::make_shared<FixedVarProblem>());
    hven::IpmSolver solver;
    hven::IpmResult result;
    {
        auto o = solver.options();
        o.common.verbosity = hven::Verbosity::kSilent;
        solver.set_options(std::move(o));
    }
    Eigen::VectorXd x0(2);
    x0 << 0.0, 3.0;
    result = solver.solve(hven::detail::problem_ref(*program), x0);
    ASSERT_EQ(result.status, hven::SolveStatus::kOptimal);
    Eigen::VectorXd x = result.x;
    EXPECT_NEAR(x[0], 1.0, 1e-6);
    EXPECT_NEAR(x[1], 3.0, 1e-12);
}

// SolveResult::fixed_variable_treatment_ pin, using the same fixture: under
// the default MakeParameter treatment the fixed variable is eliminated (no
// row added), so eq_lmults_ stays empty; switched to MakeConstraint, the one
// fixed variable becomes one internal fixing row, so eq_lmults_ grows to
// exactly one entry -- pinning both the recorded treatment and the
// treatment-dependent shape documented on eq_lmults_.
TEST(IpmSolverEntry, FixedVariableTreatmentIsRecordedOnSolveResult) {
    {
        const auto program = hven::detail::make_nlp_program(std::make_shared<FixedVarProblem>());
        hven::IpmSolver solver;
        hven::IpmResult result;
        {
            auto o = solver.options();
            o.common.verbosity = hven::Verbosity::kSilent;
            solver.set_options(std::move(o));
        }
        Eigen::VectorXd x0(2);
        x0 << 0.0, 3.0;
        result = solver.solve(hven::detail::problem_ref(*program), x0);
        ASSERT_EQ(result.status, hven::SolveStatus::kOptimal);
        EXPECT_EQ(result.fixed_variable_treatment, hven::IpmFixedVariableTreatment::kMakeParameter);
        EXPECT_EQ(hven::detail::engine_rows(result).lambda_e.size(), 0);
    }
    {
        const auto program = hven::detail::make_nlp_program(std::make_shared<FixedVarProblem>());
        hven::IpmSolver solver;
        hven::IpmResult result;
        {
            auto o = solver.options();
            o.common.verbosity = hven::Verbosity::kSilent;
            o.fixed_variable_treatment = hven::IpmFixedVariableTreatment::kMakeConstraint;
            solver.set_options(std::move(o));
        }
        Eigen::VectorXd x0(2);
        x0 << 0.0, 3.0;
        result = solver.solve(hven::detail::problem_ref(*program), x0);
        ASSERT_EQ(result.status, hven::SolveStatus::kOptimal);
        EXPECT_EQ(result.fixed_variable_treatment,
                  hven::IpmFixedVariableTreatment::kMakeConstraint);
        // THE DECLARED BLOCK IS STILL EMPTY: the problem declares
        // no equality row, and the one row MakeConstraint adds is the
        // TREATMENT's -- reported beside the base, not inside it.
        EXPECT_EQ(hven::detail::engine_rows(result).lambda_e.size(), 0);
        EXPECT_EQ(result.internal_fixed_lambda_e.size(), 1);
        EXPECT_EQ(result.internal_fixed_ce.size(), 1);
    }
}

// IpmResult::z pin against the RelaxBounds -> MakeParameter treatment switch.
// Under RelaxBounds the fixed variable is NOT eliminated, so it reaches the
// solver as a widened two-sided bound and carries a price; switched to
// MakeParameter on the SAME solver instance, the variable is eliminated
// instead, the bound set goes back to null, and the second solve must not
// report the first solve's price.
//
// WHAT THE PIN ASSERTS CHANGED WHEN THE SOLVER MOVED TO AN EXPLICIT PROGRAM ARGUMENT, and for the
// better: the base's z
// is DECLARED-WIDTH unconditionally -- an eliminated coordinate has a 0 there,
// which is what "the reduced problem has no row for it" means in the caller's
// space -- so the failure mode this guarded (a stale REDUCED-width block
// standing at the wrong length) is impossible by construction. What is left to
// assert, and what this now asserts, is the value: zero at the eliminated
// coordinate, from a solve that never priced it.
TEST(IpmSolverEntry, ZIsDeclaredWidthAndZeroAtAnEliminatedCoordinate) {
    const auto program = hven::detail::make_nlp_program(std::make_shared<FixedVarProblem>());
    hven::IpmSolver solver;
    hven::IpmResult result;
    {
        auto o = solver.options();
        o.common.verbosity = hven::Verbosity::kSilent;
        o.fixed_variable_treatment = hven::IpmFixedVariableTreatment::kRelaxBounds;
        solver.set_options(std::move(o));
    }
    Eigen::VectorXd x0(2);
    x0 << 0.0, 3.0;

    result = solver.solve(hven::detail::problem_ref(*program), x0);
    ASSERT_EQ(result.status, hven::SolveStatus::kOptimal);
    ASSERT_EQ(result.z.size(), 2) << "declared width, both treatments";
    const double relaxed_price = result.z[1];

    {
        auto o = solver.options();
        o.fixed_variable_treatment = hven::IpmFixedVariableTreatment::kMakeParameter;
        solver.set_options(std::move(o));
    }
    result = solver.solve(hven::detail::problem_ref(*program), x0);
    ASSERT_EQ(result.status, hven::SolveStatus::kOptimal);
    ASSERT_EQ(result.z.size(), 2);
    EXPECT_EQ(result.z[1], 0.0)
        << "an eliminated coordinate is not priced, and the previous solve's price for it "
           "("
        << relaxed_price << ") must not survive";
}

// EqOnlyProblem plus a starting_multipliers() override that returns true and
// seeds the exact solution multiplier (lambda = -2, see
// EqualityMultiplierHasIpoptSign above) -- proves the seed reaches IpmSolver and
// still converges to the same optimum as the unseeded solve.
struct SeededEqOnlyProblem : EqOnlyProblem, hven_ipm_tests::MultiplierSeedHook {
    bool starting_multipliers(hven::VecRef lambda) const override {
        lambda[0] = -2.0;
        return true;
    }
    std::string name() const override { return "SeededEqOnlyProblem"; }
};

TEST(IpmSolverEntry, SeededSolveConverges) {
    const auto route = hven_ipm_tests::transcribe(std::make_shared<SeededEqOnlyProblem>());
    hven::IpmSolver solver;
    {
        auto o = solver.options();
        o.common.verbosity = hven::Verbosity::kSilent;
        solver.set_options(std::move(o));
    }
    Eigen::VectorXd x0 = Eigen::VectorXd::Zero(2);
    const hven::IpmResult result = hven_ipm_tests::solve_declared(solver, route, x0);
    ASSERT_EQ(result.status, hven::SolveStatus::kOptimal);
    Eigen::VectorXd expect(2);
    expect << 1.0, 1.0;
    EXPECT_LT((result.x - expect).lpNorm<Eigen::Infinity>(), 1e-6);
    // return_multipliers()'s replacement, named in the migration guide.
    EXPECT_NEAR(
        route.model->compose_user_multipliers(hven::detail::engine_rows(result).lambda_e,
                                              hven::detail::engine_rows(result).lambda_i)[0],
        -2.0, 1e-5);
}

// THE NO-ARG ENTRY POINTS ARE GONE WITH THE WRAPPER. They reused
// a start point the wrapper kept between calls; the engine keeps nothing and
// every solve names its own. What survives, and what the second half of the
// retired pair really pinned, is the SIZE REFUSAL: a start point that is not
// the program's variable count is refused rather than solved from.
TEST(IpmSolverEntry, TwoSolvesFromTheSameStartPointAgree) {
    const Eigen::VectorXd x0 = Eigen::VectorXd::Zero(2);

    const auto first_program = hven::detail::make_nlp_program(std::make_shared<EqOnlyProblem>());
    hven::IpmSolver first;
    hven::IpmResult first_result;
    {
        auto o = first.options();
        o.common.verbosity = hven::Verbosity::kSilent;
        first.set_options(std::move(o));
    }
    const hven::IpmResult a = first.solve(hven::detail::problem_ref(*first_program), x0);
    ASSERT_EQ(a.status, hven::SolveStatus::kOptimal);

    const auto second_program = hven::detail::make_nlp_program(std::make_shared<EqOnlyProblem>());
    hven::IpmSolver second;
    hven::IpmResult second_result;
    {
        auto o = second.options();
        o.common.verbosity = hven::Verbosity::kSilent;
        second.set_options(std::move(o));
    }
    const hven::IpmResult b = second.solve(hven::detail::problem_ref(*second_program), x0);
    ASSERT_EQ(b.status, hven::SolveStatus::kOptimal);

    EXPECT_LT((b.x - a.x).lpNorm<Eigen::Infinity>(), 1e-8);
}

TEST(IpmSolverEntry, AStartPointOfTheWrongSizeIsRefused) {
    const auto program = hven::detail::make_nlp_program(std::make_shared<EqOnlyProblem>());
    hven::IpmSolver solver;
    hven::IpmResult result;
    {
        auto o = solver.options();
        o.common.verbosity = hven::Verbosity::kSilent;
        solver.set_options(std::move(o));
    }
    EXPECT_THROW((void)solver.solve(hven::detail::problem_ref(*program), Eigen::VectorXd()),
                 std::invalid_argument);
    EXPECT_THROW((void)solver.solve(hven::detail::problem_ref(*program), Eigen::VectorXd::Zero(3)),
                 std::invalid_argument);
}

// THE WORKER PREPARATION, in place of the jet lifecycle. The
// retired jet_initialize() set exactly one backend thread and print level 10,
// and forced a single partition; worker_options is the first two, and the
// partition count is the PROGRAM's -- which is why the test reads it off the
// program rather than off the preset.
TEST(WorkerOptions, JetPreparationEquivalent) {
    // (1) THE PRESET carries the two settings and nothing else: every other
    //     field of the value handed in survives.
    hven::IpmOptions base;
    base.common.threads = 7;
    base.common.verbosity = hven::Verbosity::kIterations;
    base.common.max_iterations = 123;
    base.objective_scale = 2.5;
    const hven::IpmOptions worker = hven::worker_options(base);
    EXPECT_EQ(worker.common.threads, 1);
    EXPECT_EQ(worker.common.verbosity, hven::Verbosity::kSilent);
    EXPECT_EQ(worker.common.max_iterations, 123);
    EXPECT_EQ(worker.objective_scale, 2.5);
    EXPECT_EQ(worker.common.start_level, base.common.start_level);

    // (2) THE SETTINGS IN FORCE, read off a CONFIGURED SOLVER rather than off
    //     the value: the preset is only worth anything if set_options accepts
    //     it and the solver reports it.
    const auto program = hven::detail::make_nlp_program(std::make_shared<EqOnlyProblem>());
    hven::IpmSolver solver;
    solver.set_options(hven::worker_options(solver.options()));
    EXPECT_EQ(solver.options().common.threads, 1);
    EXPECT_EQ(solver.options().common.verbosity, hven::Verbosity::kSilent);

    // (3) THE THIRD SETTING IS THE PROGRAM'S, and its ADOPTED value is what
    //     negotiate_partition_count reports.
    EXPECT_EQ(program->negotiate_partition_count(1), 1);
    EXPECT_EQ(program->num_partitions_, 1);

    // ... and a worker-configured solve of the worker's own program still runs.
    const hven::IpmResult result =
        solver.solve(hven::detail::problem_ref(*program), Eigen::VectorXd::Zero(2));
    EXPECT_EQ(result.status, hven::SolveStatus::kOptimal);
}

// starting_multipliers() returning a non-finite entry must fail the
// allFinite() guard the seed route applies -- before the payload ever reaches
// the engine, and with a distinct message. That route is the
// caller's (declared_route.h's starting_multiplier_seed).
struct NonFiniteSeedProblem : EqOnlyProblem, hven_ipm_tests::MultiplierSeedHook {
    bool starting_multipliers(hven::VecRef lambda) const override {
        lambda[0] = std::numeric_limits<double>::quiet_NaN();
        return true;
    }
    std::string name() const override { return "NonFiniteSeedProblem"; }
};

TEST(IpmSolverEntry, NonFiniteStartingMultipliersThrow) {
    const auto route = hven_ipm_tests::transcribe(std::make_shared<NonFiniteSeedProblem>());
    hven::IpmSolver solver;
    hven::IpmResult result;
    {
        auto o = solver.options();
        o.common.verbosity = hven::Verbosity::kSilent;
        solver.set_options(std::move(o));
    }
    Eigen::VectorXd x0 = Eigen::VectorXd::Zero(2);
    try {
        (void)hven_ipm_tests::solve_declared(solver, route, x0);
        FAIL() << "expected std::invalid_argument";
    } catch (const std::invalid_argument &e) {
        EXPECT_NE(std::string(e.what()).find("non-finite"), std::string::npos);
    }
}

// Partition count and QP thread count are independent settings on two different
// OBJECTS -- the partition count on the PROGRAM, the thread count in the
// solver's own options value -- and neither touches the other's state. That was
// true of the retired wrapper's two fields and is true of the two objects that
// replaced them, which is what this pins.
//
// AND THE PARTITION COUNT IS CLAMPED, NOT REFUSED: make_nlp
// caps it at num_user_kkt_elems_ / kMinKktElementsPerPartition, so a problem
// this small ADOPTS 1 whatever is asked for. The adopted count is read off the
// program; the REQUEST is not an answer. A non-positive request is a different
// thing and is refused by name.
TEST(IpmSolverEntry, PartitionCountAndQpThreadCountAreSetIndependently) {
    const auto program = hven::detail::make_nlp_program(std::make_shared<EqOnlyProblem>(), 2);
    hven::IpmSolver solver;
    hven::IpmResult result;
    {
        auto o = solver.options();
        o.common.verbosity = hven::Verbosity::kSilent;
        solver.set_options(std::move(o));
    }

    // EqOnlyProblem is far below the 1000-element-per-partition floor, so the
    // adopted count is 1 however many were asked for.
    EXPECT_EQ(program->num_partitions_, 1);
    EXPECT_EQ(program->declaration().partition_count, program->num_partitions_);

    {
        auto o = solver.options();
        o.common.threads = 3;
        solver.set_options(std::move(o));
    }
    EXPECT_EQ(program->negotiate_partition_count(2), 1) << "clamped, and reported as adopted";
    EXPECT_EQ(solver.options().common.threads, 3); // partitions left it alone

    {
        auto o = solver.options();
        o.common.threads = 1;
        solver.set_options(std::move(o));
    }
    EXPECT_EQ(solver.options().common.threads, 1);
    EXPECT_EQ(program->num_partitions_, 1); // and the QP setter left partitions alone

    EXPECT_THROW(program->negotiate_partition_count(0), std::invalid_argument);
    EXPECT_THROW(hven::detail::make_nlp_program(std::make_shared<EqOnlyProblem>(), 0),
                 std::invalid_argument);
    {
        auto o = solver.options();
        o.common.threads = 0;
        EXPECT_NO_THROW(solver.set_options(o));
        EXPECT_EQ(solver.options().common.threads, 0);
    }

    // The worker preset puts the solver on one QP thread; the program's own
    // single partition is negotiated beside it, not by it.
    {
        auto o = solver.options();
        o.common.threads = 4;
        solver.set_options(std::move(o));
    }
    solver.set_options(hven::worker_options(solver.options()));
    EXPECT_EQ(program->negotiate_partition_count(1), 1);
    EXPECT_EQ(solver.options().common.threads, 1);
    EXPECT_EQ(solver.options().common.verbosity, hven::Verbosity::kSilent);
}

// validate()'s checks for bound_push, alpha_red, delta_h, incr_h,
// bound_fraction and decr_h are written as negated comparisons so that a NaN,
// which compares false against every ordinary relational operator, is
// refused rather than silently accepted and stored. These used to be the site-named set_*()
// methods; the checks and the messages are the
// same ones, reached now through set_options().
TEST(InteriorPointSolverSettingsTest, NaNRejectedBySiteNamedSetters) {
    hven::IpmSolver solver;
    hven::IpmResult result;
    const double nan = std::numeric_limits<double>::quiet_NaN();

    try {
        {
            auto o = solver.options();
            o.bound_push = nan;
            solver.set_options(std::move(o));
        }
        FAIL() << "expected std::invalid_argument";
    } catch (const std::invalid_argument &e) {
        EXPECT_NE(std::string(e.what()).find("bound_push"), std::string::npos);
    }
    try {
        {
            auto o = solver.options();
            o.advanced.backtrack_divisor = nan;
            solver.set_options(std::move(o));
        }
        FAIL() << "expected std::invalid_argument";
    } catch (const std::invalid_argument &e) {
        EXPECT_NE(std::string(e.what()).find("advanced.backtrack_divisor"), std::string::npos);
    }
    try {
        {
            auto o = solver.options();
            o.advanced.inertia_correction_initial = nan;
            solver.set_options(std::move(o));
        }
        FAIL() << "expected std::invalid_argument";
    } catch (const std::invalid_argument &e) {
        EXPECT_NE(std::string(e.what()).find("advanced.inertia_correction_initial"),
                  std::string::npos);
    }
    try {
        {
            auto o = solver.options();
            o.advanced.inertia_correction_increase = nan;
            solver.set_options(std::move(o));
        }
        FAIL() << "expected std::invalid_argument";
    } catch (const std::invalid_argument &e) {
        EXPECT_NE(std::string(e.what()).find("advanced.inertia_correction_increase"),
                  std::string::npos);
    }
    try {
        {
            auto o = solver.options();
            o.fraction_to_boundary = nan;
            solver.set_options(std::move(o));
        }
        FAIL() << "expected std::invalid_argument";
    } catch (const std::invalid_argument &e) {
        EXPECT_NE(std::string(e.what()).find("fraction_to_boundary"), std::string::npos);
    }
    try {
        {
            auto o = solver.options();
            o.advanced.inertia_correction_decrease = nan;
            solver.set_options(std::move(o));
        }
        FAIL() << "expected std::invalid_argument";
    } catch (const std::invalid_argument &e) {
        EXPECT_NE(std::string(e.what()).find("advanced.inertia_correction_decrease"),
                  std::string::npos);
    }
    try {
        {
            auto o = solver.options();
            o.bound_interval_push = nan;
            solver.set_options(std::move(o));
        }
        FAIL() << "expected std::invalid_argument";
    } catch (const std::invalid_argument &e) {
        EXPECT_NE(std::string(e.what()).find("bound_interval_push"), std::string::npos);
    }
    try {
        {
            auto o = solver.options();
            o.bound_relax_factor = nan;
            solver.set_options(std::move(o));
        }
        FAIL() << "expected std::invalid_argument";
    } catch (const std::invalid_argument &e) {
        EXPECT_NE(std::string(e.what()).find("bound_relax_factor"), std::string::npos);
    }

    // set_hpert_params delegates to the three setters above, so a NaN in any
    // one argument is refused too -- naming that argument's own setter site,
    // since it is set_delta_h/set_incr_h/set_decr_h that actually throws.
    try {
        {
            auto o = solver.options();
            o.advanced.inertia_correction_initial = nan;
            o.advanced.inertia_correction_increase = 8.0;
            o.advanced.inertia_correction_decrease = 0.1;
            solver.set_options(std::move(o));
        }
        FAIL() << "expected std::invalid_argument";
    } catch (const std::invalid_argument &e) {
        EXPECT_NE(std::string(e.what()).find("advanced.inertia_correction_initial"),
                  std::string::npos);
    }
    try {
        {
            auto o = solver.options();
            o.advanced.inertia_correction_initial = 1e-4;
            o.advanced.inertia_correction_increase = nan;
            o.advanced.inertia_correction_decrease = 0.1;
            solver.set_options(std::move(o));
        }
        FAIL() << "expected std::invalid_argument";
    } catch (const std::invalid_argument &e) {
        EXPECT_NE(std::string(e.what()).find("advanced.inertia_correction_increase"),
                  std::string::npos);
    }
    try {
        {
            auto o = solver.options();
            o.advanced.inertia_correction_initial = 1e-4;
            o.advanced.inertia_correction_increase = 8.0;
            o.advanced.inertia_correction_decrease = nan;
            solver.set_options(std::move(o));
        }
        FAIL() << "expected std::invalid_argument";
    } catch (const std::invalid_argument &e) {
        EXPECT_NE(std::string(e.what()).find("advanced.inertia_correction_decrease"),
                  std::string::npos);
    }
}

// greater_than's four callers (bound_push, alpha_red, delta_h, incr_h) all
// feed a magnitude or rate that downstream arithmetic uses directly, with no
// "infinity means disabled" reading anywhere in the solver -- so +inf is
// refused right alongside NaN, not just accepted as "greater than the bound".
TEST(InteriorPointSolverSettingsTest, InfRejectedByGreaterThanSetters) {
    hven::IpmSolver solver;
    hven::IpmResult result;
    const double inf = std::numeric_limits<double>::infinity();

    try {
        {
            auto o = solver.options();
            o.bound_push = inf;
            solver.set_options(std::move(o));
        }
        FAIL() << "expected std::invalid_argument";
    } catch (const std::invalid_argument &e) {
        EXPECT_NE(std::string(e.what()).find("bound_push"), std::string::npos);
    }
    try {
        {
            auto o = solver.options();
            o.advanced.backtrack_divisor = inf;
            solver.set_options(std::move(o));
        }
        FAIL() << "expected std::invalid_argument";
    } catch (const std::invalid_argument &e) {
        EXPECT_NE(std::string(e.what()).find("advanced.backtrack_divisor"), std::string::npos);
    }
    try {
        {
            auto o = solver.options();
            o.advanced.inertia_correction_initial = inf;
            solver.set_options(std::move(o));
        }
        FAIL() << "expected std::invalid_argument";
    } catch (const std::invalid_argument &e) {
        EXPECT_NE(std::string(e.what()).find("advanced.inertia_correction_initial"),
                  std::string::npos);
    }
    try {
        {
            auto o = solver.options();
            o.advanced.inertia_correction_increase = inf;
            solver.set_options(std::move(o));
        }
        FAIL() << "expected std::invalid_argument";
    } catch (const std::invalid_argument &e) {
        EXPECT_NE(std::string(e.what()).find("advanced.inertia_correction_increase"),
                  std::string::npos);
    }
}

// validate() refuses a NaN for one representative field per helper family that
// has a numeric double-valued invariant. This used to be "the other
// half of the twice-checked pairing" -- the half that caught a NaN written
// directly through the mutable settings() reference, bypassing the per-field
// setter. There is no such reference and no such setter any more: validate() is
// the single door, run from set_options() and again at solve entry, and this
// test calls it directly.
TEST(InteriorPointSolverSettingsTest, NaNRejectedByValidateForEveryHelperFamily) {
    const double nan = std::numeric_limits<double>::quiet_NaN();

    {
        hven::IpmOptions o; // pos_finite
        o.common.optimality_tol = nan;
        try {
            hven::validate(o);
            FAIL() << "expected std::invalid_argument";
        } catch (const std::invalid_argument &e) {
            EXPECT_NE(std::string(e.what()).find("common.optimality_tol"), std::string::npos);
        }
    }
    {
        hven::IpmOptions o; // in_open_unit
        o.fraction_to_boundary = nan;
        try {
            hven::validate(o);
            FAIL() << "expected std::invalid_argument";
        } catch (const std::invalid_argument &e) {
            EXPECT_NE(std::string(e.what()).find("fraction_to_boundary"), std::string::npos);
        }
    }
    {
        hven::IpmOptions o; // greater_than
        o.bound_push = nan;
        try {
            hven::validate(o);
            FAIL() << "expected std::invalid_argument";
        } catch (const std::invalid_argument &e) {
            EXPECT_NE(std::string(e.what()).find("bound_push"), std::string::npos);
        }
    }
    {
        hven::IpmOptions o; // in_open_interval
        o.bound_interval_push = nan;
        try {
            hven::validate(o);
            FAIL() << "expected std::invalid_argument";
        } catch (const std::invalid_argument &e) {
            EXPECT_NE(std::string(e.what()).find("bound_interval_push"), std::string::npos);
        }
    }
    {
        hven::IpmOptions o; // in_closed_interval
        o.bound_relax_factor = nan;
        try {
            hven::validate(o);
            FAIL() << "expected std::invalid_argument";
        } catch (const std::invalid_argument &e) {
            EXPECT_NE(std::string(e.what()).find("bound_relax_factor"), std::string::npos);
        }
    }
}

// A problem whose Hessian structure throws while armed. Transcription reads that
// declaration last, so arming it makes the transcription fault partway through.
struct FaultingSetupProblem : EqOnlyProblem {
    bool armed_ = true;

    void hessian_structure(hven::IndexVecRef rows, hven::IndexVecRef cols) const override {
        if (armed_) {
            throw std::runtime_error("FaultingSetupProblem: hessian_structure armed to throw");
        }
        EqOnlyProblem::hessian_structure(rows, cols);
    }
    std::string name() const override { return "FaultingSetupProblem"; }
};

TEST(IpmSolverEntry, AFaultedTranscriptionCommitsNothingAndRetriesCleanly) {
    auto problem = std::make_shared<FaultingSetupProblem>();

    // A fault on the very first transcription commits nothing at all: the call
    // that builds the program is the call that throws, and it hands back
    // nothing (the wrapper's three members and its retry flag are
    // gone, and with them the whole class of half-replaced state they guarded).
    EXPECT_THROW((void)hven::detail::make_nlp_program(problem), std::runtime_error);

    // Clearing the fault and retrying succeeds; nothing had to be reset by hand.
    problem->armed_ = false;
    const auto program = hven::detail::make_nlp_program(problem);
    ASSERT_NE(program, nullptr);

    hven::IpmSolver solver;
    hven::IpmResult result;
    {
        auto o = solver.options();
        o.common.verbosity = hven::Verbosity::kSilent;
        solver.set_options(std::move(o));
    }
    Eigen::VectorXd x0 = Eigen::VectorXd::Zero(2);
    ASSERT_EQ(solver.solve(hven::detail::problem_ref(*program), x0).status,
              hven::SolveStatus::kOptimal);

    // A fault on a LATER transcription leaves the standing program whole -- the
    // caller still holds the same object, and the failed call produced no
    // second one to be confused with it.
    problem->armed_ = true;
    EXPECT_THROW((void)hven::detail::make_nlp_program(problem), std::runtime_error);
    ASSERT_NE(program, nullptr);

    // ... and a solve against the standing program still runs, because nothing
    // about the failed attempt reached it.
    problem->armed_ = false;
    EXPECT_EQ(solver.solve(hven::detail::problem_ref(*program), x0).status,
              hven::SolveStatus::kOptimal);

    // A fresh transcription is a fresh object; the old one is untouched.
    const auto replacement = hven::detail::make_nlp_program(problem);
    EXPECT_NE(replacement, program);
    EXPECT_EQ(solver.solve(hven::detail::problem_ref(*replacement), x0).status,
              hven::SolveStatus::kOptimal);
}

// Counts the setup-only queries a transcription makes of the problem. bounds,
// jac_structure and hess_structure are asked exactly once per transcription
// and never during a solve, so their totals are a direct count of how many
// transcriptions have happened.
struct TranscriptionCountingProblem : EqOnlyProblem {
    mutable int n_bounds_ = 0, n_jac_structure_ = 0, n_hess_structure_ = 0;
    mutable int n_eval_jac_ = 0, n_eval_hess_ = 0;

    /// Set by the partition pin only. When it is set, every eval_jac call
    /// records the PROGRAM's partition count AT THAT MOMENT -- an observation
    /// made DURING the solve, which is where the count the evaluations actually
    /// run under is visible.
    const hven::detail::NonLinearProgram *watch_ = nullptr;
    mutable std::vector<int> partitions_during_eval_;

    void bounds(hven::VecRef xl, hven::VecRef xu, hven::VecRef gl, hven::VecRef gu) const override {
        n_bounds_++;
        EqOnlyProblem::bounds(xl, xu, gl, gu);
    }
    void jacobian_structure(hven::IndexVecRef r, hven::IndexVecRef c) const override {
        n_jac_structure_++;
        EqOnlyProblem::jacobian_structure(r, c);
    }
    void hessian_structure(hven::IndexVecRef r, hven::IndexVecRef c) const override {
        n_hess_structure_++;
        EqOnlyProblem::hessian_structure(r, c);
    }
    void eval_jacobian(hven::ConstVecRef x, hven::VecRef v) const override {
        n_eval_jac_++;
        if (watch_ != nullptr) {
            partitions_during_eval_.push_back(watch_->num_partitions_);
        }
        EqOnlyProblem::eval_jacobian(x, v);
    }
    void eval_hessian(hven::ConstVecRef x, double obj_factor, hven::ConstVecRef lambda,
                      hven::VecRef v) const override {
        n_eval_hess_++;
        EqOnlyProblem::eval_hessian(x, obj_factor, lambda, v);
    }
    std::string name() const override { return "TranscriptionCountingProblem"; }
};

TEST(IpmSolverEntry, ASecondSolveTranscribesNothingAndSpendsNoFurtherSetupEvaluation) {
    auto problem = std::make_shared<TranscriptionCountingProblem>();
    const auto program = hven::detail::make_nlp_program(problem);
    hven::IpmSolver solver;
    hven::IpmResult result;
    {
        auto o = solver.options();
        o.common.verbosity = hven::Verbosity::kSilent;
        solver.set_options(std::move(o));
    }
    Eigen::VectorXd x0 = Eigen::VectorXd::Zero(2);

    // Exactly one transcription, made by the CALLER before either solve: one
    // bounds query, one of each structure.
    EXPECT_EQ(problem->n_bounds_, 1);
    EXPECT_EQ(problem->n_jac_structure_, 1);
    EXPECT_EQ(problem->n_hess_structure_, 1);

    ASSERT_EQ(solver.solve(hven::detail::problem_ref(*program), x0).status,
              hven::SolveStatus::kOptimal);
    EXPECT_EQ(problem->n_bounds_, 1);
    const int jac_after_first = problem->n_eval_jac_;
    const int hess_after_first = problem->n_eval_hess_;

    ASSERT_EQ(solver.solve(hven::detail::problem_ref(*program), x0).status,
              hven::SolveStatus::kOptimal);
    // Nothing was transcribed a second time, so no setup evaluation happened a
    // second time either: the counts that a transcription and only a
    // transcription moves are unchanged.
    EXPECT_EQ(problem->n_bounds_, 1);
    EXPECT_EQ(problem->n_jac_structure_, 1);
    EXPECT_EQ(problem->n_hess_structure_, 1);
    // The second solve did evaluate -- it is a solve -- so the derivative
    // counts moved; the point is that none of that movement was setup.
    EXPECT_GT(problem->n_eval_jac_, jac_after_first);
    EXPECT_GT(problem->n_eval_hess_, hess_after_first);
}

// THE TERMINAL KKT RESIDUALS ON SolveResult. Four scalars a consumer's outcome
// record needs and could not otherwise obtain: eq_cons_/iq_cons_ carry the
// PRIMAL residuals as vectors, but stationarity and complementarity are not
// reconstructible from a SolveResult at all.
//
// They are the very numbers converge_check gated on, so this pins them against
// the four Settings tolerances that produced the CONVERGED verdict rather than
// against hand-copied constants. A residual reported from some other iterate
// fails the gates; one left at its reset value fails too, because that value is
// NaN and NaN passes neither the finiteness checks nor the < comparisons.
//
// Nothing here reads a clock, and nothing asserts a residual VALUE against a
// literal: the assertion is the relation to the gate.
TEST(IpmSolverEntry, TheReportedKktResidualsAreTheOnesTheConvergenceTestGated) {
    const auto program = hven::detail::make_nlp_program(std::make_shared<Hs071Problem>());
    hven::IpmSolver solver;
    hven::IpmResult result;
    {
        auto o = solver.options();
        o.common.verbosity = hven::Verbosity::kSilent;
        solver.set_options(std::move(o));
    }
    Eigen::VectorXd x0(4);
    x0 << 1.0, 5.0, 5.0, 1.0;

    result = solver.solve(hven::detail::problem_ref(*program), x0);
    ASSERT_EQ(result.status, hven::SolveStatus::kOptimal);

    const auto &settings = solver.options();

    EXPECT_TRUE(std::isfinite(result.convergence.stationarity));
    EXPECT_TRUE(std::isfinite(result.convergence.complementarity));
    EXPECT_TRUE(std::isfinite(result.convergence.equality));
    EXPECT_TRUE(std::isfinite(result.convergence.inequality));

    EXPECT_LT(result.convergence.stationarity, settings.common.optimality_tol);
    EXPECT_LT(result.convergence.complementarity, effective_complementarity_tol(settings));
    EXPECT_LT(result.convergence.equality, settings.common.feasibility_tol);
    EXPECT_LT(result.convergence.inequality, settings.common.feasibility_tol);

    // A residual is a norm: never negative, whatever the exit.
    EXPECT_GE(result.convergence.stationarity, 0.0);
    EXPECT_GE(result.convergence.complementarity, 0.0);
    EXPECT_GE(result.convergence.equality, 0.0);
    EXPECT_GE(result.convergence.inequality, 0.0);

    // HS071 has both row kinds, so neither constraint residual is the vacuous
    // "no rows, therefore zero" reading.
    ASSERT_EQ(hven::detail::engine_rows(result).ce.size(), 1);
    ASSERT_EQ(hven::detail::engine_rows(result).ci.size(), 1);

    // A SECOND CALL RE-REPORTS. reset_accumulators() clears the four at solve
    // entry, so a stale reading cannot survive into a call that never wrote
    // them; here the second call writes them again and lands inside the same
    // gates.
    result = solver.solve(hven::detail::problem_ref(*program), x0);
    ASSERT_EQ(result.status, hven::SolveStatus::kOptimal);
    EXPECT_LT(result.convergence.stationarity, settings.common.optimality_tol);
    EXPECT_LT(result.convergence.complementarity, effective_complementarity_tol(settings));
    EXPECT_LT(result.convergence.equality, settings.common.feasibility_tol);
    EXPECT_LT(result.convergence.inequality, settings.common.feasibility_tol);
}

// A problem whose OBJECTIVE RISES along the solve: min 0.5*|x|^2 subject to
// sum(x) == 3 on a [-2, 2] box, started at the origin. f(x0) = 0 and
// f(x*) = 1.125, so under the shared ordering the best-scoring iterate is an
// EARLY one while the solve still exits CONVERGED. That pairing -- BestIter !=
// last on a converged exit -- is what the pin below needs, and it is not
// reachable with the default ECONS criterion.
struct BestIterateRisingObjectiveProblem : Nlp {
    hven::NlpDimensions dimensions() const override {
        return {num_vars(), num_cons(), num_jac_nonzeros(), num_hess_nonzeros()};
    }

    static constexpr int kN = 4;

    int num_vars() const { return kN; }
    int num_cons() const { return 1; }
    int num_jac_nonzeros() const { return kN; }
    int num_hess_nonzeros() const { return kN; }

    void bounds(hven::VecRef xl, hven::VecRef xu, hven::VecRef gl, hven::VecRef gu) const override {
        xl.setConstant(-2.0);
        xu.setConstant(2.0);
        gl.setConstant(3.0);
        gu.setConstant(3.0);
    }
    double eval_f(hven::ConstVecRef x) const override {
        double f = 0.0;
        f = 0.5 * x.squaredNorm();
        return f;
    }
    void eval_grad_f(hven::ConstVecRef x, hven::VecRef g) const override { g = x; }
    void eval_g(hven::ConstVecRef x, hven::VecRef g) const override { g[0] = x.sum(); }
    void jacobian_structure(hven::IndexVecRef r, hven::IndexVecRef c) const override {
        for (int i = 0; i < kN; i++) {
            r[i] = 0;
            c[i] = i;
        }
    }
    void hessian_structure(hven::IndexVecRef r, hven::IndexVecRef c) const override {
        for (int i = 0; i < kN; i++) {
            r[i] = i;
            c[i] = i;
        }
    }
    void eval_jacobian(hven::ConstVecRef, hven::VecRef v) const override { v.setConstant(1.0); }
    void eval_hessian(hven::ConstVecRef, double obj_factor, hven::ConstVecRef,
                      hven::VecRef v) const override {
        v.setConstant(obj_factor);
    }
    std::string name() const override { return "BestIterateRisingObjective"; }
};

// A sink that keeps every `ipm.iter` record. One event per
// iterate, in order -- the same rows the per-iteration callback is shown, and
// the only stream that still carries this engine's OWN residual columns.
namespace {
class IterateRecordingSink : public hven::test::IpmRowSink {
  public:
    void on_ipqp_iter(const hven::IpqpIterTraceEvent &) override {}
    void on_ipqp_reg(const hven::IpqpRegTraceEvent &) override {}
    void on_ipqp_restart(const hven::IpqpRestartTraceEvent &) override {}
    void on_ipqp_route(const hven::IpqpRouteTraceEvent &) override {}
    void on_ipqp_certify(const hven::IpqpCertifyTraceEvent &) override {}
    void on_ipqp_escape(const hven::IpqpEscapeTraceEvent &) override {}
    void on_qp_mode(const hven::QpModeTraceEvent &) override {}
    void on_fallback_verdict(const hven::SqpFallbackVerdictTraceEvent &) override {}
};
} // namespace

// THE REPORTED ITERATE IS ONE ITERATE. alg_impl's return_best_ substitution --
// the one that makes primals_, obj_val_ and the multiplier blocks describe
// BestIter -- is guarded on the exit NOT being converged, so on a CONVERGED
// exit the result describes the LAST iterate even with return_best_ on, and the
// four residuals must come from that same row. Selecting them unconditionally
// on the setting would report an objective measured at one point beside
// residuals measured at another.
//
// THE FIXTURE PREMISE IS ASSERTED, NOT ASSUMED: the test re-derives BestIter
// from the iterate stream under track_best_iterate's own rule (minimum, ties to
// the LATEST, since it updates on <=) and refuses to proceed unless that pick
// really differs from the last row and really carries different residuals.
TEST(IpmSolverEntry, TheReportedKktResidualsDescribeTheIterateTheResultDescribes) {
    const auto program =
        hven::detail::make_nlp_program(std::make_shared<BestIterateRisingObjectiveProblem>());
    hven::IpmSolver solver;
    hven::IpmResult result;
    {
        auto o = solver.options();
        o.common.verbosity = hven::Verbosity::kSilent;
        solver.set_options(std::move(o));
    }
    {
        auto o = solver.options();
        o.common.return_best = hven::ReturnBest::kOnAnyNonOptimal;
        solver.set_options(std::move(o));
    }

    // THE ITERATE STREAM COMES FROM THE TRACE NOW, not from the
    // late callback this test used to install. The four residuals it reads are
    // this ENGINE's own (kkt_inf and friends), and the shared iteration
    // callback that replaced the late one deliberately does not carry them --
    // it carries the four DECLARED diagnostics instead. The `ipm.iter` event
    // does carry them, is emitted one per iterate exactly as the callback
    // fires, and hands out the record itself, so the pin below is unchanged in
    // substance and reads a stream that still has the fields it names.
    IterateRecordingSink rows_sink;
    solver.attach_trace(&rows_sink);
    const std::vector<hven::test::IpmRowView> &rows = rows_sink.rows;

    const Eigen::VectorXd x0 = Eigen::VectorXd::Zero(BestIterateRisingObjectiveProblem::kN);
    result = solver.solve(hven::detail::problem_ref(*program), x0);
    ASSERT_EQ(result.status, hven::SolveStatus::kOptimal);
    ASSERT_GE(rows.size(), 2u);

    std::size_t best = 0;
    for (std::size_t i = 1; i < rows.size(); i++) {
        if (rows[i].prim_obj <= rows[best].prim_obj) {
            best = i;
        }
    }
    const std::size_t last = rows.size() - 1;
    ASSERT_NE(best, last) << "fixture premise: the OBJ criterion must pick an EARLIER iterate "
                             "than the converged one, or this pin proves nothing";
    ASSERT_NE(rows[best].kkt_inf, rows[last].kkt_inf)
        << "fixture premise: the two candidate rows must carry DIFFERENT residuals";

    // THE PIN: the four residuals are the LAST iterate's -- the one the result
    // describes on a converged exit -- and not the best-scoring one's.
    EXPECT_EQ(result.convergence.stationarity, rows[last].kkt_inf);
    EXPECT_EQ(result.convergence.complementarity, rows[last].barr_inf);
    EXPECT_EQ(result.convergence.equality, rows[last].econ_inf);
    EXPECT_EQ(result.convergence.inequality, rows[last].icon_inf);
    EXPECT_NE(result.convergence.stationarity, rows[best].kkt_inf);

    // AND THE OBJECTIVE AGREES WITH THEM: one point, one set of numbers. The
    // scale is 1 here, so obj_val_ is prim_obj_ unmodified.
    EXPECT_EQ(result.f, rows[last].prim_obj);
}

// NaN IS THE UNMEASURED SENTINEL, not 0.0, matching the SQP side so one outcome
// record reads both engines the same way: a zeroed residual on an engine that
// never measured one reads as a converged solve.
//
// The engine returns its result by value and holds none, so what is
// read here is the value a solve has not written -- which is where the wrapper's
// retired result() read from too, before its first solve.
TEST(IpmSolverEntry, TheKktResidualsOfAResultNoSolveHasWrittenAreUnmeasured) {
    const hven::IpmResult result;
    EXPECT_TRUE(std::isnan(result.convergence.stationarity));
    EXPECT_TRUE(std::isnan(result.convergence.complementarity));
    EXPECT_TRUE(std::isnan(result.convergence.equality));
    EXPECT_TRUE(std::isnan(result.convergence.inequality));
}

///////////////////////////////////////////////////////////////////////////////
// WHAT THE RETIRED WRAPPER'S JOB-MODE SURFACE BECAME.
//
// The retired wrapper folded OptimizationProblemBase into NLPSolver and pinned that
// surface: a job-mode vocabulary of five spellings plus two
// that dispatched to nothing, a jet lifecycle, and the five modes' semantics.
// The semantics had already become an option (IpmOptions::phases) and the wrapper
// is deleted, so the vocabulary and the lifecycle go with it. What
// survives is what they MEANT, and it is pinned below on the option: the five
// spellings are five phase sequences, the two non-dispatching ones are the
// EMPTY sequence validate() refuses, and the mode semantics -- which phase
// runs, which is conditional -- are asserted against the sequences themselves.
///////////////////////////////////////////////////////////////////////////////

using hven::IpmPhase;

// (1) THE VOCABULARY, as sequences.
TEST(IpmPhases, TheFiveRetiredJobModesAreFivePhaseSequences) {
    // THE MAPPING, WHICH IS THE WHOLE OF WHAT THE FIVE NAMES WERE
    // (documented on IpmOptions::phases; the names are retired). Each
    // retired spelling is one sequence value, and a caller writes the sequence.
    using hven::IpmPhase;
    const std::vector<std::pair<const char *, std::vector<IpmPhase>>> table = {
        {"solve", {IpmPhase::kSolve}},
        {"optimize", {IpmPhase::kOptimize}},
        {"solve_optimize", {IpmPhase::kSolve, IpmPhase::kOptimize}},
        {"solve_optimize_solve", {IpmPhase::kSolve, IpmPhase::kOptimize, IpmPhase::kSolve}},
        {"optimize_solve", {IpmPhase::kOptimize, IpmPhase::kSolve}}};
    for (const auto &entry : table) {
        hven::IpmOptions o;
        o.phases = entry.second;
        EXPECT_NO_THROW(hven::validate(o)) << entry.first;
        EXPECT_EQ(o.phases.size(), entry.second.size()) << entry.first;
    }
    // `optimize` is the DEFAULT, which is what made it the wrapper's commonest
    // entry point.
    EXPECT_EQ(hven::IpmOptions{}.phases, (std::vector<IpmPhase>{IpmPhase::kOptimize}));
}

// The two spellings that parsed but dispatched to nothing -- `DoNothing` and
// `NotSet` -- have exactly one successor: the EMPTY sequence, which validate()
// refuses rather than running a solve that reports nothing.
TEST(IpmPhases, TheEmptySequenceIsRefusedByValidate) {
    hven::IpmOptions o;
    o.phases.clear();
    EXPECT_THROW(hven::validate(o), std::invalid_argument);
    hven::IpmSolver solver;
    hven::IpmResult result;
    EXPECT_THROW(solver.set_options(o), std::invalid_argument);
}

// (3) THE WORKER PREPARATION'S OWN OBSERVABLE (in place of the jet
// lifecycle's transcription count). The retired jet_run() was
// initialize-mode-release, and what separated it from a bare mode call was the
// PARTITION COUNT seen DURING the evaluations. That count now belongs to the
// program, is fixed before the solve begins, and is therefore visible from
// inside an evaluation exactly as before -- with the difference that the
// caller, not a lifecycle, decides it.
TEST(IpmSolverEntry, TheProgramsPartitionCountIsWhatEvaluationsSee) {
    auto problem = std::make_shared<TranscriptionCountingProblem>();
    const auto program = hven::detail::make_nlp_program(problem, 7);
    problem->watch_ = program.get();
    hven::IpmSolver solver;
    {
        auto o = solver.options();
        o.common.verbosity = hven::Verbosity::kSilent;
        solver.set_options(std::move(o));
    }

    const hven::IpmResult result =
        solver.solve(hven::detail::problem_ref(*program), Eigen::VectorXd::Zero(2));
    ASSERT_EQ(result.status, hven::SolveStatus::kOptimal);

    // ONE TRANSCRIPTION, and it happened before the solve: the caller made it.
    EXPECT_EQ(problem->n_bounds_, 1);
    EXPECT_EQ(problem->n_jac_structure_, 1);
    EXPECT_EQ(problem->n_hess_structure_, 1);

    // EVERY EVALUATION SAW THE ADOPTED COUNT, which on a problem this small is
    // the CLAMPED 1 rather than the 7 requested -- the clamp is the reason the
    // request is never the answer.
    ASSERT_EQ(program->num_partitions_, 1);
    ASSERT_FALSE(problem->partitions_during_eval_.empty());
    for (int p : problem->partitions_during_eval_) {
        EXPECT_EQ(p, program->num_partitions_);
    }
}

// (4) THE MODE SEMANTICS, as the folded base documented them.
//
// The observable is NOT the ipm.solve pair: one is written per entry-point
// call however many phases run, and its `phases` counts the phases REQUESTED,
// a conditional one later skipped included.
//
// It is `ipm.iter`'s `phase` key. The driver takes current_phase_idx BEFORE
// the conditional-skip check, so a skipped step leaves a GAP in the phases
// that reach the sink, and every executed phase writes an iteration line.
struct IpmPhaseRecordingSink : hven::TraceSink {
    std::vector<int> iter_phases_;
    int begin_phases_ = -1;
    int begins_ = 0;
    int ends_ = 0;

    void on_iter(const hven::IterTraceEvent &event) override {
        if (event.record.ipm) {
            this->iter_phases_.push_back(static_cast<int>(event.record.ipm->phase));
        }
    }
    void on_solve_begin(const hven::SolveBeginTraceEvent &event) override {
        this->begin_phases_ = static_cast<int>(event.ipm->phases);
        this->begins_++;
    }
    void on_solve_end(const hven::SolveEndTraceEvent &) override { this->ends_++; }

    // The eight QP-side events are pure on the sink and unreachable from the
    // interior-point driver; they are stubbed, not recorded.
    void on_ipqp_iter(const hven::IpqpIterTraceEvent &) override {}
    void on_ipqp_reg(const hven::IpqpRegTraceEvent &) override {}
    void on_ipqp_restart(const hven::IpqpRestartTraceEvent &) override {}
    void on_ipqp_route(const hven::IpqpRouteTraceEvent &) override {}
    void on_ipqp_certify(const hven::IpqpCertifyTraceEvent &) override {}
    void on_ipqp_escape(const hven::IpqpEscapeTraceEvent &) override {}
    void on_qp_mode(const hven::QpModeTraceEvent &) override {}
    void on_fallback_verdict(const hven::SqpFallbackVerdictTraceEvent &) override {}

    std::vector<int> distinct_phases() const {
        std::set<int> s(this->iter_phases_.begin(), this->iter_phases_.end());
        return std::vector<int>(s.begin(), s.end());
    }
};

namespace {

/// Runs one PHASE SEQUENCE on a fresh EqOnlyProblem solver with a
/// phase-recording sink attached, optionally capped at @p max_iters so the OPT
/// phase cannot report CONVERGED, and returns the sink.
IpmPhaseRecordingSink run_with_phase_sink(const std::vector<hven::IpmPhase> &phases, int max_iters,
                                          hven::SolveStatus *flag_out) {
    const auto program = hven::detail::make_nlp_program(std::make_shared<EqOnlyProblem>());
    hven::IpmSolver solver;
    hven::IpmResult result;
    {
        auto o = solver.options();
        o.common.verbosity = hven::Verbosity::kSilent;
        o.phases = phases;
        solver.set_options(std::move(o));
    }
    if (max_iters > 0) {
        auto o = solver.options();
        o.common.max_iterations = max_iters;
        solver.set_options(std::move(o));
    }
    IpmPhaseRecordingSink sink;
    solver.attach_trace(&sink);
    const Eigen::VectorXd x0 = Eigen::VectorXd::Zero(2);
    *flag_out = solver.solve(hven::detail::problem_ref(*program), x0).status;
    // The sink outlives every solve made while it is attached, which is the
    // documented contract -- but it does not outlive this function, so detach it
    // rather than leave the solver holding a pointer to a dead object.
    solver.attach_trace(nullptr);
    return sink;
}

} // namespace

TEST(IpmPhaseSemantics, SolveOptimizeSolveSkipsTheTrailingSoeOnlyWhenOptConverged) {
    hven::SolveStatus flag = hven::SolveStatus::kIterationLimit;
    const IpmPhaseRecordingSink converged =
        run_with_phase_sink({IpmPhase::kSolve, IpmPhase::kOptimize, IpmPhase::kSolve}, 0, &flag);
    ASSERT_EQ(flag, hven::SolveStatus::kOptimal);
    EXPECT_EQ(converged.begins_, 1);
    EXPECT_EQ(converged.ends_, 1);
    EXPECT_EQ(converged.begin_phases_, 3); // three REQUESTED, one of them skipped
    EXPECT_EQ(converged.distinct_phases(), (std::vector<int>{0, 1}));

    const IpmPhaseRecordingSink capped =
        run_with_phase_sink({IpmPhase::kSolve, IpmPhase::kOptimize, IpmPhase::kSolve}, 1, &flag);
    ASSERT_NE(flag, hven::SolveStatus::kOptimal);
    EXPECT_EQ(capped.begin_phases_, 3);
    EXPECT_EQ(capped.distinct_phases(), (std::vector<int>{0, 1, 2}));
}

TEST(IpmPhaseSemantics, OptimizeSolveSkipsTheTrailingSoeOnlyWhenOptConverged) {
    hven::SolveStatus flag = hven::SolveStatus::kIterationLimit;
    const IpmPhaseRecordingSink converged =
        run_with_phase_sink({IpmPhase::kOptimize, IpmPhase::kSolve}, 0, &flag);
    ASSERT_EQ(flag, hven::SolveStatus::kOptimal);
    EXPECT_EQ(converged.begin_phases_, 2);
    EXPECT_EQ(converged.distinct_phases(), (std::vector<int>{0}));

    const IpmPhaseRecordingSink capped =
        run_with_phase_sink({IpmPhase::kOptimize, IpmPhase::kSolve}, 1, &flag);
    ASSERT_NE(flag, hven::SolveStatus::kOptimal);
    EXPECT_EQ(capped.begin_phases_, 2);
    EXPECT_EQ(capped.distinct_phases(), (std::vector<int>{0, 1}));
}

// solve_optimize has no conditional step at all: both phases run whatever the
// OPT phase reported, which is what separates it from the two above.
TEST(IpmPhaseSemantics, SolveOptimizeAlwaysRunsBothPhases) {
    hven::SolveStatus flag = hven::SolveStatus::kIterationLimit;
    const IpmPhaseRecordingSink converged =
        run_with_phase_sink({IpmPhase::kSolve, IpmPhase::kOptimize}, 0, &flag);
    ASSERT_EQ(flag, hven::SolveStatus::kOptimal);
    EXPECT_EQ(converged.begin_phases_, 2);
    EXPECT_EQ(converged.distinct_phases(), (std::vector<int>{0, 1}));

    const IpmPhaseRecordingSink capped =
        run_with_phase_sink({IpmPhase::kSolve, IpmPhase::kOptimize}, 1, &flag);
    ASSERT_NE(flag, hven::SolveStatus::kOptimal);
    EXPECT_EQ(capped.begin_phases_, 2);
    EXPECT_EQ(capped.distinct_phases(), (std::vector<int>{0, 1}));
}

// The two single-phase modes, for the contrast: one requested phase, one
// executed, and nothing conditional to skip.
TEST(IpmPhaseSemantics, SolveAndOptimizeEachRunExactlyOnePhase) {
    hven::SolveStatus flag = hven::SolveStatus::kIterationLimit;
    for (const hven::IpmPhase phase : {hven::IpmPhase::kSolve, hven::IpmPhase::kOptimize}) {
        const IpmPhaseRecordingSink sink = run_with_phase_sink({phase}, 0, &flag);
        ASSERT_EQ(flag, hven::SolveStatus::kOptimal);
        EXPECT_EQ(sink.begins_, 1);
        EXPECT_EQ(sink.ends_, 1);
        EXPECT_EQ(sink.begin_phases_, 1);
        EXPECT_EQ(sink.distinct_phases(), (std::vector<int>{0}));
    }
}

// The LIVE iteration-cap pin on the stop reason (the public reason
// is kNone on a cap -- the status names it). HS071 takes
// nine iterations, so one is a cap exhaustion and nothing else; the two labelled
// doors are pinned in test_ipm_stop_reason.cpp.
TEST(IpmSolverEntry, TheIterationCapIsTheRecordedStopReason) {
    const auto program = hven::detail::make_nlp_program(std::make_shared<Hs071Problem>());
    hven::IpmSolver solver;
    hven::IpmResult result;
    {
        auto o = solver.options();
        o.common.verbosity = hven::Verbosity::kSilent;
        o.common.max_iterations = 1;
        solver.set_options(std::move(o));
    }
    Eigen::VectorXd x0(4);
    x0 << 1.0, 5.0, 5.0, 1.0;
    result = solver.solve(hven::detail::problem_ref(*program), x0);
    const hven::SolveStatus flag = result.status;
    ASSERT_EQ(flag, hven::SolveStatus::kIterationLimit);
    EXPECT_EQ(result.stop_reason, hven::StopReason::kNone);
}

// A converged solve takes no labelled door, and the reason is reset per call:
// the capped run above does not leave its label behind on the next one.
TEST(IpmSolverEntry, AConvergedSolveRecordsNoStopReason) {
    const auto program = hven::detail::make_nlp_program(std::make_shared<Hs071Problem>());
    hven::IpmSolver solver;
    hven::IpmResult result;
    {
        auto o = solver.options();
        o.common.verbosity = hven::Verbosity::kSilent;
        solver.set_options(std::move(o));
    }
    Eigen::VectorXd x0(4);
    x0 << 1.0, 5.0, 5.0, 1.0;
    {
        auto o = solver.options();
        o.common.max_iterations = 1;
        solver.set_options(std::move(o));
    }
    result = solver.solve(hven::detail::problem_ref(*program), x0);
    ASSERT_EQ(result.status, hven::SolveStatus::kIterationLimit);
    ASSERT_EQ(result.stop_reason, hven::StopReason::kNone);

    {
        auto o = solver.options();
        o.common.max_iterations = 200;
        solver.set_options(std::move(o));
    }
    result = solver.solve(hven::detail::problem_ref(*program), x0);
    const hven::SolveStatus flag = result.status;
    ASSERT_EQ(flag, hven::SolveStatus::kOptimal);
    EXPECT_EQ(result.stop_reason, hven::StopReason::kNone);
}

// The MULTI-PHASE cap pin. solve_optimize runs the
// feasibility phase and then the optimality phase, both unconditionally. At
// max_iters = 10 the feasibility phase converges inside its budget and the
// optimality phase runs out of iterations: the label belongs to the phase that
// hit the cap, because it is reset per phase and stored without consulting a
// verdict the EARLIER phase wrote. The per-phase terminal loop indices are read
// through the late callback (IpmIterate::iter restarts at 0 in each phase),
// which is what makes "phase 1 ended early, phase 2 ended on its cap" an
// assertion rather than a story.
//
// RECORDED, not asserted as correct: the call reports NOTCONVERGED, because the
// capped phase leaves through the terminal conjunction, which assigns the
// verdict on its way out. The one path on which the REPORTED verdict would be
// the earlier phase's stale CONVERGED is a later phase leaving by EXHAUSTION
// after one of the loop's five `continue`s -- all five are restoration
// transitions, and every fixture that enters restoration in an optimality phase
// does so because the problem is infeasible, which is exactly what stops the
// feasibility phase converging first. No live case was built for it inside the
// fix round's search budget; the verdict's per-CALL lifetime is registered for
// the per-phase results.
TEST(IpmSolverEntry, AMultiPhaseCapIsLabelledByThePhaseThatHitIt) {
    // RE-DERIVED at the declared IPM-default event (2026-09-18): the
    // cap was 10, and it is 7. Nothing about the MECHANISM moved -- a cap is
    // still labelled by the phase that hit it -- but the cap is an instrument,
    // and it has to be tuned to the trajectory it is measuring. Under the old
    // default (classic merit over the free-only governor) this HS071 pair ran
    // kSolve to terminal index 8-or-less and kOptimize past 9, so 10 stopped
    // the optimality phase and nothing else. Under the shipped default (filter
    // over the monitored governor) the same pair runs to terminal indices 5 and
    // 7, measured uncapped, so a cap of 10 stopped neither phase and this test
    // was asserting a verdict the solve no longer reached.
    //
    // 7 is the ONLY value that works, and the two conditions that pin it are
    // the two assertions below: the cap must be <= 7 for the optimality phase
    // to run out (it converges AT index 7), and > 6 for the feasibility phase
    // to end on its own verdict at index 5 with room to spare.
    constexpr int kCap = 7;
    const auto program = hven::detail::make_nlp_program(std::make_shared<Hs071Problem>());
    hven::IpmSolver solver;
    hven::IpmResult result;
    {
        // The v0.2.0 search, whose trajectory the cap is tuned to (0.2.1 moved the default).
        auto o = hven::test_support::ipm_v020_search(solver.options());
        o.common.verbosity = hven::Verbosity::kSilent;
        o.common.max_iterations = kCap;
        o.phases = {IpmPhase::kSolve, IpmPhase::kOptimize}; // what solve_optimize() ran
        solver.set_options(std::move(o));
    }
    std::vector<int> phase_terminal;
    // The shared iteration callback. The per-phase iterate index is
    // the same number the late callback's IpmIterate carried, and the first
    // and last events of each phase are the same events -- one per `ipm.iter`
    // row, in order.
    solver.set_iteration_callback([&phase_terminal](const hven::IterationEvent &ev) {
        const int idx = static_cast<int>(ev.iteration);
        if (idx == 0)
            phase_terminal.push_back(idx);
        else if (!phase_terminal.empty())
            phase_terminal.back() = idx;
        return hven::CallbackAction::kContinue;
    });
    Eigen::VectorXd x0(4);
    x0 << 1.0, 5.0, 5.0, 1.0;
    result = solver.solve(hven::detail::problem_ref(*program), x0);
    const hven::SolveStatus flag = result.status;

    ASSERT_EQ(phase_terminal.size(), 2u);
    EXPECT_LT(phase_terminal[0], kCap - 1) << "the feasibility phase was expected to end on its "
                                              "own verdict, not on the cap";
    EXPECT_EQ(phase_terminal[1], kCap - 1);
    EXPECT_EQ(result.stop_reason, hven::StopReason::kNone);
    EXPECT_EQ(flag, hven::SolveStatus::kIterationLimit);

    // THE PER-PHASE ACCOUNT, ADDED BESIDE THE ABOVE RATHER THAN REPLACING IT
    //. The pin above was written when the verdict's lifetime was
    // the CALL and the reason's was the PHASE, and design §2.3 registered that
    // mismatch as a defect for this task. It did NOT record a stale verdict:
    // this solve leaves through the terminal CONJUNCTION, which assigns the
    // verdict on the way out, so the reported kIterationLimit was always phase 1's own
    // answer. Nothing above flips; what the fix adds is that the same is now
    // true BY CONSTRUCTION rather than by which door this fixture happens to
    // take, and that phase 0's own verdict survives beside it.
    const hven::IpmResult &r = result;
    ASSERT_EQ(r.phases.size(), 2u);
    EXPECT_EQ(r.phases[0].phase, hven::IpmPhase::kSolve);
    EXPECT_EQ(r.phases[1].phase, hven::IpmPhase::kOptimize);
    EXPECT_TRUE(r.phases[0].ran);
    EXPECT_TRUE(r.phases[1].ran);
    // Phase 1 hit the cap and says so; phase 0 did not and says that.
    EXPECT_EQ(r.phases[1].status, hven::SolveStatus::kIterationLimit);
    EXPECT_EQ(r.phases[1].stop_reason, hven::StopReason::kNone);
    EXPECT_EQ(r.phases[0].stop_reason, hven::StopReason::kNone);
    // The call reports the LAST RAN phase, and the solve-level stop reason is
    // that phase's -- the same value, read two ways.
    EXPECT_EQ(r.status, r.phases[1].status);
    EXPECT_EQ(result.stop_reason, r.phases[1].stop_reason);
    // And the per-phase iteration counts sum to the call's.
    EXPECT_EQ(r.iterations, r.phases[0].iterations + r.phases[1].iterations);
}

// The CONVERGE-ON-THE-CAP pins. The cap store in the
// terminal conjunction is guarded on alg_impl's own phase-LOCAL exit code, so
// the label can never contradict the verdict it is reported beside: a phase
// whose last iteration is BOTH the cap iteration and a converged one reads
// kNone, and only a phase that ran out of iterations with nothing better to say
// reads kIterationLimit. The two pins below are the same solve one iteration
// apart, so together they pin the boundary rather than a single point on it.
//
// The converging iteration index is DERIVED, not hard-coded: an uncapped pilot
// reports its terminal loop index through the late callback (IpmIterate::iter
// is alg_impl's own loop variable; result().iterations is the history size, which
// the restoration transitions pop, and is not the loop count). On this box the
// pilot reports 9; the tests assert the relationship, never the number.
namespace hs071_cap_boundary {
namespace {

// The uncapped run's terminal loop index -- the index of the iteration on which
// HS071 is found converged. Installing the callback moves no trajectory: its
// return value is discarded and it is handed read-only views.
int converging_loop_index() {
    const auto pilot_program = hven::detail::make_nlp_program(std::make_shared<Hs071Problem>());
    hven::IpmSolver pilot;
    hven::IpmResult pilot_result;
    {
        auto o = pilot.options();
        o.common.verbosity = hven::Verbosity::kSilent;
        o.common.max_iterations = 200;
        pilot.set_options(std::move(o));
    }
    int last = -1;
    pilot.set_iteration_callback([&last](const hven::IterationEvent &ev) {
        last = static_cast<int>(ev.iteration);
        return hven::CallbackAction::kContinue;
    });
    Eigen::VectorXd x0(4);
    x0 << 1.0, 5.0, 5.0, 1.0;
    pilot_result = pilot.solve(hven::detail::problem_ref(*pilot_program), x0);
    EXPECT_EQ(pilot_result.status, hven::SolveStatus::kOptimal);
    EXPECT_EQ(pilot_result.stop_reason, hven::StopReason::kNone);
    return last;
}

// One capped run, reporting the verdict, the label and the terminal loop index.
struct CappedRun {
    hven::SolveStatus flag = hven::SolveStatus::kIterationLimit;
    hven::StopReason reason = hven::StopReason::kNone;
    int terminal_index = -1;
};

CappedRun run_capped(int cap) {
    const auto program = hven::detail::make_nlp_program(std::make_shared<Hs071Problem>());
    hven::IpmSolver solver;
    hven::IpmResult result;
    {
        auto o = solver.options();
        o.common.verbosity = hven::Verbosity::kSilent;
        o.common.max_iterations = cap;
        solver.set_options(std::move(o));
    }
    CappedRun out;
    solver.set_iteration_callback([&out](const hven::IterationEvent &ev) {
        out.terminal_index = static_cast<int>(ev.iteration);
        return hven::CallbackAction::kContinue;
    });
    Eigen::VectorXd x0(4);
    x0 << 1.0, 5.0, 5.0, 1.0;
    result = solver.solve(hven::detail::problem_ref(*program), x0);
    out.flag = result.status;
    out.reason = result.stop_reason;
    return out;
}

} // namespace
} // namespace hs071_cap_boundary

TEST(IpmSolverEntry, AConvergenceOnTheCapIterationRecordsNoStopReason) {
    const int idx = hs071_cap_boundary::converging_loop_index();
    ASSERT_GT(idx, 0);

    // max_iters = idx + 1 makes the converging iteration the CAP iteration: both
    // disjuncts of "this is the last iteration" hold on it. The label must be
    // kNone -- the convergence stopped the phase, not the budget.
    const hs071_cap_boundary::CappedRun run = hs071_cap_boundary::run_capped(idx + 1);
    EXPECT_EQ(run.terminal_index, idx) << "the capped run was expected to end on the same "
                                          "iteration the uncapped pilot converged on";
    EXPECT_EQ(run.terminal_index, (idx + 1) - 1) << "and that iteration is the cap iteration";
    EXPECT_EQ(run.flag, hven::SolveStatus::kOptimal);
    EXPECT_EQ(run.reason, hven::StopReason::kNone);
}

TEST(IpmSolverEntry, OneIterationShortOfConvergenceRecordsTheCap) {
    const int idx = hs071_cap_boundary::converging_loop_index();
    ASSERT_GT(idx, 1);

    // One iteration short: the same solve, stopped on the iteration BEFORE the
    // converging one. Nothing better to say, so the cap is the whole answer.
    const hs071_cap_boundary::CappedRun run = hs071_cap_boundary::run_capped(idx);
    EXPECT_EQ(run.terminal_index, idx - 1) << "the run was expected to end on its cap iteration";
    EXPECT_EQ(run.flag, hven::SolveStatus::kIterationLimit);
    EXPECT_EQ(run.reason, hven::StopReason::kNone);
}

// ===========================================================================
// The option-selected line-search and barrier oracles.
// ===========================================================================
//
// `opt_ls_mode` and `opt_bar_mode` are public options, and two of the values
// each can take had no test in the tree at all: a coverage read found
// `ClassicMeritAcceptance::ls_lang` and `ls_l1` cold as ONE 104-line run (the
// largest uncovered region in src/ipm/ipm_solver_globalization.cpp), and
// `ClassicAdaptiveGovernor::complementarity`, which only the PROBE (Mehrotra
// predictor-corrector) barrier oracle reaches, cold as another.
//
// A test that merely selected each value and checked for a status would not say
// the option is LIVE. Each case below therefore pins two things: the variant
// solves HS071 to the SAME known optimum the default does -- it is a
// globalization choice, not a different problem -- AND its iterate trajectory
// DIFFERS from the default's, which is only true if the selected variant
// actually drove the accepted steps.

namespace ipm_option_variants {
namespace {

/// One solve of HS071, with the per-iteration trajectory the shared iteration
/// callback reports. The callback moves no trajectory: both invocation sites
/// discard its return value and hand it read-only views.
struct VariantRun {
    hven::SolveStatus status = hven::SolveStatus::kIterationLimit;
    Eigen::VectorXd x;
    std::vector<double> objective_trace;
    std::vector<double> mu_trace;
};

template <class Configure> VariantRun run_hs071(Configure &&configure) {
    const auto program = hven::detail::make_nlp_program(std::make_shared<Hs071Problem>());
    hven::IpmSolver solver;
    {
        auto o = solver.options();
        o.common.verbosity = hven::Verbosity::kSilent;
        o.common.threads = 1;
        configure(o);
        solver.set_options(std::move(o));
    }
    VariantRun run;
    solver.set_iteration_callback([&run](const hven::IterationEvent &ev) {
        run.objective_trace.push_back(ev.f);
        run.mu_trace.push_back(ev.ipm ? ev.ipm->mu : -1.0);
        return hven::CallbackAction::kContinue;
    });

    Eigen::VectorXd x0(4);
    x0 << 1.0, 5.0, 5.0, 1.0;
    const hven::IpmResult result = solver.solve(hven::detail::problem_ref(*program), x0);
    run.status = result.status;
    run.x = result.x;
    return run;
}

Eigen::VectorXd hs071_optimum() {
    Eigen::VectorXd expect(4);
    expect << 1.00000000, 4.74299963, 3.82114998, 1.37940829;
    return expect;
}

void expect_reaches_the_known_optimum(const VariantRun &run, const char *what) {
    EXPECT_EQ(run.status, hven::SolveStatus::kOptimal) << what;
    ASSERT_EQ(run.x.size(), 4) << what;
    EXPECT_LT((run.x - hs071_optimum()).lpNorm<Eigen::Infinity>(), 1e-5) << what;
    EXPECT_FALSE(run.objective_trace.empty()) << what;
}

// THE PRE-EVENT GLOBALIZATION PAIR (2026-09-18), for the two
// opt_ls_mode variant tests below and for nothing else in this file.
//
// opt_ls_mode selects WITHIN the classic-merit line-search family: it is read
// only on the path the classic merit acceptance strategy drives. The shipped
// default is `filter` over the monitored governor, under which no classic
// ladder runs and the option selects nothing -- the two arms then come back
// with byte-identical objective traces, and the tests' own failure message
// said exactly that: "the option selected nothing". That is not a defect in the
// option; it is a fixture asking a question that only has an answer under the
// acceptance strategy the option belongs to.
//
// So both arms of each comparison pin classic_merit over classic_adaptive --
// the pre-event default pair, and ipm_preset("classic")'s values for these two
// fields -- and the comparison stays a comparison of line searches. Written on
// BOTH arms deliberately: pinning only the variant would make the test compare
// two different acceptance strategies and pass for the wrong reason.
void pin_pre_d1_globalization(hven::IpmOptions &o) {
    o = hven::test_support::ipm_v020_search(o); // the pre-change search was on the v0.2.0 keys too
    o.advanced.acceptance_mode = hven::IpmAcceptanceMode::kClassicMerit;
    o.advanced.barrier_governor_mode = hven::IpmBarrierGovernorMode::kClassicAdaptive;
}

} // namespace
} // namespace ipm_option_variants

// IpmLineSearchMode::kLagrangian -- the Lagrangian merit variant (ls_lang). Selected by
// opt_ls_mode, never by a default: the shipped default is kAugmentedLagrangian.
TEST(IpmSolverEntry, TheLagrangianMeritLineSearchSolvesHs071OnItsOwnTrajectory) {
    using hven::IpmLineSearchMode;
    const auto base = ipm_option_variants::run_hs071(
        [](hven::IpmOptions &o) { ipm_option_variants::pin_pre_d1_globalization(o); });
    const auto lang = ipm_option_variants::run_hs071([](hven::IpmOptions &o) {
        ipm_option_variants::pin_pre_d1_globalization(o);
        o.advanced.optimize_line_search_mode = IpmLineSearchMode::kLagrangian;
    });

    ipm_option_variants::expect_reaches_the_known_optimum(base,
                                                          "the default (kAugmentedLagrangian) arm");
    ipm_option_variants::expect_reaches_the_known_optimum(lang, "the kLagrangian arm");
    EXPECT_NE(lang.objective_trace, base.objective_trace)
        << "opt_ls_mode = kLagrangian produced the default line search's trajectory, so the option "
           "selected nothing";
}

// IpmLineSearchMode::kL1 -- the l1 merit variant (ls_l1), the other half of the
// same cold run.
TEST(IpmSolverEntry, TheL1MeritLineSearchSolvesHs071OnItsOwnTrajectory) {
    using hven::IpmLineSearchMode;
    const auto base = ipm_option_variants::run_hs071(
        [](hven::IpmOptions &o) { ipm_option_variants::pin_pre_d1_globalization(o); });
    const auto l1 = ipm_option_variants::run_hs071([](hven::IpmOptions &o) {
        ipm_option_variants::pin_pre_d1_globalization(o);
        o.advanced.optimize_line_search_mode = IpmLineSearchMode::kL1;
    });

    ipm_option_variants::expect_reaches_the_known_optimum(l1, "the kL1 arm");
    EXPECT_NE(l1.objective_trace, base.objective_trace)
        << "opt_ls_mode = kL1 produced the default line search's trajectory, so the option "
           "selected nothing";
}

// IpmBarrierMode::kProbe -- the Mehrotra predictor-corrector oracle. It is the
// ONLY caller of ClassicAdaptiveGovernor::mpc_mu, and mpc_mu is the only caller
// of that governor's own complementarity(): a predictor KKT solve, the
// fraction-to-boundary scaling of the predictor direction, and the ratio rule
// over the predictor point's complementarity pairs.
TEST(IpmSolverEntry, TheProbeBarrierOracleSolvesHs071OnItsOwnBarrierSchedule) {
    using hven::IpmBarrierMode;
    const auto loqo = ipm_option_variants::run_hs071([](hven::IpmOptions &) {});
    const auto probe = ipm_option_variants::run_hs071(
        [](hven::IpmOptions &o) { o.advanced.optimize_barrier_mode = IpmBarrierMode::kProbe; });

    ipm_option_variants::expect_reaches_the_known_optimum(loqo, "the default (kLoqo) arm");
    ipm_option_variants::expect_reaches_the_known_optimum(probe, "the kProbe arm");
    // The two oracles compute mu by different rules, so the barrier schedule --
    // not merely the iterate count -- has to differ.
    EXPECT_NE(probe.mu_trace, loqo.mu_trace)
        << "opt_bar_mode = kProbe produced the LOQO barrier schedule, so the option selected "
           "nothing";
}

// ===========================================================================
// THE IPM TWIN OF THE SQP ENGINE'S START-POINT PROJECTION
// ===========================================================================
//
// THE QUESTION TO ANSWER, and the answer: does the interior-point
// engine's initial push already guarantee an out-of-box `x0` reaches the first
// evaluation INSIDE the declared box? It does, and this is the test that says
// so rather than the reading of the source that suggested it.
//
// The mechanism is `IpmSolver::push_initial_point_interior`
// (src/ipm/ipm_solver.cpp), which runs once per solve, after the gather and
// BEFORE any evaluation, and whose own comment states the contract this pins:
// "A guess sitting on or outside a bound is projected, not rejected."
//
// WHY THE MODEL IS NaN OUTSIDE ITS BOX. A test that merely started outside the
// bounds on an everywhere-evaluable model could not tell a push that happened
// from one that did not. Here `f` and `g` are NaN at the declared start point --
// the property is asserted below, on the model itself -- so reaching `kOptimal`
// at all is only possible if the point was moved before the first evaluation.
//
// THE COUNTER TWIN IS REGISTERED, NOT BUILT. Because the push already handles
// the case, there is nothing for an IPM toggle to switch, and `IpmResult` gains
// no field. If one is ever built it takes `SqpCounters::diagnostics.start_point_clamps`'
// own definition -- components STRICTLY OUTSIDE the box at entry -- and NOT
// "components the push moved", which on this engine is every bounded coordinate
// that was not already at least `bound_push` inside.
namespace {

// min -sqrt(x0) - sqrt(x1) s.t. x0 + x1 = 6, 1 <= x <= 5. Convex on the box;
// minimizer (3, 3), f* = -2*sqrt(3). NaN at any negative coordinate.
struct BoxedSqrtProblem : Nlp {
    hven::NlpDimensions dimensions() const override {
        return {num_vars(), num_cons(), num_jac_nonzeros(), num_hess_nonzeros()};
    }

    int num_vars() const { return 2; }
    int num_cons() const { return 1; }
    int num_jac_nonzeros() const { return 2; }
    int num_hess_nonzeros() const { return 2; }

    void bounds(hven::VecRef xl, hven::VecRef xu, hven::VecRef gl, hven::VecRef gu) const override {
        xl << 1.0, 1.0;
        xu << 5.0, 5.0;
        gl << 6.0;
        gu << 6.0;
    }
    double eval_f(hven::ConstVecRef x) const override {
        double f = 0.0;
        f = -std::sqrt(x[0]) - std::sqrt(x[1]);
        return f;
    }
    void eval_grad_f(hven::ConstVecRef x, hven::VecRef g) const override {
        g[0] = -0.5 / std::sqrt(x[0]);
        g[1] = -0.5 / std::sqrt(x[1]);
    }
    void eval_g(hven::ConstVecRef x, hven::VecRef g) const override { g[0] = x[0] + x[1]; }
    void jacobian_structure(hven::IndexVecRef r, hven::IndexVecRef c) const override {
        r << 0, 0;
        c << 0, 1;
    }
    void hessian_structure(hven::IndexVecRef r, hven::IndexVecRef c) const override {
        r << 0, 1;
        c << 0, 1;
    }
    void eval_jacobian(hven::ConstVecRef, hven::VecRef v) const override {
        v[0] = 1.0;
        v[1] = 1.0;
    }
    void eval_hessian(hven::ConstVecRef x, double obj_factor, hven::ConstVecRef,
                      hven::VecRef v) const override {
        v[0] = obj_factor * 0.25 * std::pow(x[0], -1.5);
        v[1] = obj_factor * 0.25 * std::pow(x[1], -1.5);
    }
    std::string name() const override { return "BoxedSqrtProblem"; }
};

} // namespace

TEST(IpmSolverEntry, AnOutOfBoxStartPointIsPushedInteriorBeforeTheFirstEvaluation) {
    const auto problem = std::make_shared<BoxedSqrtProblem>();

    // THE PREMISE, asserted rather than assumed: the model cannot be evaluated
    // at the start point this test hands the engine.
    Eigen::VectorXd x0(2);
    x0 << -1.0, -1.0;
    double f_at_x0 = 0.0;
    f_at_x0 = problem->eval_f(x0);
    ASSERT_TRUE(std::isnan(f_at_x0))
        << "the fixture must be un-evaluable at x0, or this test cannot tell a push that "
           "happened from one that did not";

    const auto program = hven::detail::make_nlp_program(problem);
    hven::IpmSolver solver;
    {
        auto o = solver.options();
        o.common.verbosity = hven::Verbosity::kSilent;
        solver.set_options(std::move(o));
    }
    const hven::IpmResult result = solver.solve(hven::detail::problem_ref(*program), x0);

    EXPECT_EQ(result.status, hven::SolveStatus::kOptimal);
    EXPECT_TRUE(std::isfinite(result.f));
    EXPECT_NEAR(result.f, -2.0 * std::sqrt(3.0), 1e-6);
    EXPECT_NEAR(result.x[0], 3.0, 1e-5);
    EXPECT_NEAR(result.x[1], 3.0, 1e-5);
    // AND THE POINT IS STRICTLY INSIDE, not merely on the bound: the push moves
    // by bound_push, so no barrier term divides by zero at the first iterate.
    EXPECT_GT(result.x[0], 1.0);
    EXPECT_LT(result.x[0], 5.0);
}

TEST(IpmSolverEntry, AnInBoxStartPointIsUnchangedByTheSameSolve) {
    // The other half of the claim: the push is not a repair that only an
    // out-of-box caller triggers, so an in-box start reaches the same answer.
    const auto problem = std::make_shared<BoxedSqrtProblem>();
    const auto program = hven::detail::make_nlp_program(problem);
    hven::IpmSolver solver;
    {
        auto o = solver.options();
        o.common.verbosity = hven::Verbosity::kSilent;
        solver.set_options(std::move(o));
    }
    Eigen::VectorXd x0(2);
    x0 << 2.0, 4.0;
    const hven::IpmResult result = solver.solve(hven::detail::problem_ref(*program), x0);

    EXPECT_EQ(result.status, hven::SolveStatus::kOptimal);
    EXPECT_NEAR(result.f, -2.0 * std::sqrt(3.0), 1e-6);
}

#ifdef USE_ACCELERATE_SPARSE
// The calling thread's Accelerate threading mode is after a solve what it was before it, whichever
// way the solve's own count goes. Before macOS 15 there is no such mode to put back.
TEST(IpmSolverEntry, ASolveLeavesTheCallersAccelerateThreadingMode) {
#ifdef HVEN_HAS_BLAS_SET_THREADING
    if (__builtin_available(macOS 15.0, *)) {
        const BLAS_THREADING before = BLASGetThreading();
        for (const int threads : {1, 4}) {
            SCOPED_TRACE(threads);
            const BLAS_THREADING mode =
                threads == 1 ? BLAS_THREADING_MULTI_THREADED : BLAS_THREADING_SINGLE_THREADED;
            BLASSetThreading(mode);
            EXPECT_EQ(BLASGetThreading(), mode) << "PREMISE";
            hven::IpmOptions o;
            o.common.verbosity = hven::Verbosity::kSilent;
            o.common.threads = threads;
            hven::IpmSolver solver(o);
            hven::Problem problem(std::make_shared<Hs071Problem>());
            Eigen::VectorXd x0(4);
            x0 << 1.0, 5.0, 5.0, 1.0;
            (void)solver.solve(problem, x0);
            EXPECT_EQ(BLASGetThreading(), mode);
        }
        BLASSetThreading(before);
        return;
    }
#endif
    GTEST_SKIP() << "no per-thread Accelerate threading mode before macOS 15";
}
#endif

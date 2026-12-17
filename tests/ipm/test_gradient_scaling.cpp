// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// v0.2.1: the experimental `ipm.gradient_scaling` (Waechter & Biegler 2006 Sec. 3.8; Ipopt's
// gradient-based scaling, nlp_scaling_max_gradient 100): the objective and each constraint row
// are scaled by min(1, 100 / ||gradient||_inf) at the caller's start point; the tolerances are
// compared with the scaled problem's measures, and what leaves the solver is the caller's.

#include <cmath>
#include <limits>
#include <memory>
#include <string>
#include <vector>

#include <Eigen/Core>
#include <gtest/gtest.h>

#include <hven/detail/solver/result_access.h>
#include <hven/ipm/ipm_solver.h>
#include <hven/model/nlp.h>

#include "ipm/support/declared_route.h" // NOLINT(build/include_subdir)

namespace {

// min 1e4/2 ||x||^2  s.t.  1e3 (x1 + x2) = 1e3,  1e3 x1 <= 4e2. Solution x = (0.4, 0.6),
// f = 2600; stationarity 1e4 x + 1e3 (lambda_e (1, 1) + lambda_i (1, 0)) = 0 gives
// lambda_e = -6, lambda_i = 2. At x0 = (0.1, 0.1): ||grad f||_inf = 1e3, so the objective factor is
// 0.1; both rows' Jacobian norms are 1e3, so both row factors are 0.1. The equality residual
// there is 1e3 * 0.2 - 1e3 = -800, scaled -80.
struct BadlyScaledProblem : hven::Nlp {
    static constexpr double kInf = std::numeric_limits<double>::infinity();
    hven::NlpDimensions dimensions() const override { return {2, 2, 3, 2}; }
    void bounds(hven::VecRef xl, hven::VecRef xu, hven::VecRef gl, hven::VecRef gu) const override {
        xl.setConstant(-kInf);
        xu.setConstant(kInf);
        gl << 1e3, -kInf;
        gu << 1e3, 4e2;
    }
    double eval_f(hven::ConstVecRef x) const override { return 0.5e4 * x.squaredNorm(); }
    void eval_grad_f(hven::ConstVecRef x, hven::VecRef g) const override { g = 1e4 * x; }
    void eval_g(hven::ConstVecRef x, hven::VecRef g) const override {
        g[0] = 1e3 * (x[0] + x[1]);
        g[1] = 1e3 * x[0];
    }
    void jacobian_structure(hven::IndexVecRef r, hven::IndexVecRef c) const override {
        r << 0, 0, 1;
        c << 0, 1, 0;
    }
    void hessian_structure(hven::IndexVecRef r, hven::IndexVecRef c) const override {
        r << 0, 1;
        c << 0, 1;
    }
    void eval_jacobian(hven::ConstVecRef, hven::VecRef v) const override { v.setConstant(1e3); }
    void eval_hessian(hven::ConstVecRef, double obj_factor, hven::ConstVecRef,
                      hven::VecRef v) const override {
        v.setConstant(1e4 * obj_factor);
    }
    std::string name() const override { return "BadlyScaled"; }
};

struct ScaledRun {
    hven::IpmResult result;
    std::vector<hven::IterationRecord> history;
};

ScaledRun solve(bool scaled, double objective_scale = 1.0) {
    const auto route = hven_ipm_tests::transcribe(std::make_shared<BadlyScaledProblem>());
    hven::IpmSolver solver;
    auto o = solver.options();
    o.common.verbosity = hven::Verbosity::kSilent;
    o.objective_scale = objective_scale;
    o.experimental.set("ipm.gradient_scaling", scaled ? "true" : "false");
    solver.set_options(std::move(o));
    ScaledRun r;
    r.result = hven_ipm_tests::solve_declared(solver, route, Eigen::Vector2d(0.1, 0.1));
    r.history = r.result.history;
    return r;
}

} // namespace

// The tested measures are the scaled problem's: at the start row the stationarity the test
// compares is the caller's times the objective factor (0.1), and the feasibility is the scaled
// row's |-80|, where the unscaled solve compares |-800|.
TEST(GradientScaling, TheTestedMeasuresAreTheScaledProblems) {
    const ScaledRun off = solve(false);
    const ScaledRun on = solve(true);
    ASSERT_FALSE(off.history.empty());
    ASSERT_FALSE(on.history.empty());
    const hven::IterationRecord &a = off.history.front();
    const hven::IterationRecord &b = on.history.front();
    EXPECT_NEAR(a.feasibility, 800.0, 1e-9);
    EXPECT_NEAR(b.feasibility, 80.0, 1e-9);
    EXPECT_NEAR(b.stationarity, 0.1 * b.stationarity_caller, 1e-12 * b.stationarity_caller);
    EXPECT_EQ(a.stationarity, a.stationarity_caller);
}

// What leaves the solver is the caller's problem: the same point, objective and multipliers as
// the unscaled solve, and the result's diagnostics measured in the caller's units.
TEST(GradientScaling, TheResultIsTheCallersProblem) {
    for (const double objective_scale : {1.0, 0.5}) {
        SCOPED_TRACE(objective_scale);
        const ScaledRun on = solve(true, objective_scale);
        ASSERT_EQ(on.result.status, hven::SolveStatus::kOptimal) << on.result.message;
        EXPECT_NEAR(on.result.x[0], 0.4, 1e-6);
        EXPECT_NEAR(on.result.x[1], 0.6, 1e-6);
        EXPECT_NEAR(on.result.f, 2600.0, 1e-4);
        const auto &rows = hven::detail::engine_rows(on.result);
        ASSERT_EQ(rows.lambda_e.size(), 1);
        ASSERT_EQ(rows.lambda_i.size(), 1);
        EXPECT_NEAR(rows.lambda_e[0], -6.0, 1e-5);
        EXPECT_NEAR(std::abs(rows.lambda_i[0]), 2.0, 1e-5);
        // The caller-unit residual of the equality row (1e3 (x1 + x2) - 1e3), not the scaled one.
        ASSERT_EQ(rows.ce.size(), 1);
        EXPECT_NEAR(rows.ce[0], 1e3 * (on.result.x[0] + on.result.x[1]) - 1e3, 1e-9);
        EXPECT_LE(on.result.stationarity, 1e-4);
    }
}

// Off, the key moves nothing: the solve is the one without the key.
TEST(GradientScaling, OffIsTheUnscaledSolve) {
    const ScaledRun a = solve(false);
    const auto route = hven_ipm_tests::transcribe(std::make_shared<BadlyScaledProblem>());
    hven::IpmSolver solver;
    auto o = solver.options();
    o.common.verbosity = hven::Verbosity::kSilent;
    solver.set_options(std::move(o));
    const hven::IpmResult b =
        hven_ipm_tests::solve_declared(solver, route, Eigen::Vector2d(0.1, 0.1));
    EXPECT_EQ(a.result.iterations, b.iterations);
    EXPECT_EQ(a.result.f, b.f);
    EXPECT_EQ(a.result.x, b.x);
}

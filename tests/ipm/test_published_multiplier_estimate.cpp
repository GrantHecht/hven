// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// v0.2.1: the experimental `ipm.published_multiplier_estimate` (Waechter & Biegler 2006 Sec. 3.6,
// (36); Ipopt's LeastSquareMultipliers and least_square_mults): the starting equality multipliers
// are the least-squares estimate whose right-hand side carries the bound multipliers, discarded
// when its max-norm exceeds 1e3.

#include <cmath>
#include <limits>
#include <memory>
#include <string>

#include <Eigen/Core>
#include <gtest/gtest.h>

#include <hven/ipm/ipm_solver.h>
#include <hven/model/nlp.h>

#include "ipm/support/declared_route.h" // NOLINT(build/include_subdir)

namespace {

constexpr double kInf = std::numeric_limits<double>::infinity();

// min g0 x0 + 1/2 x1^2  s.t.  x0 - x1 = 0, optionally x0 >= 0 (variable bound) and x1 <= 5 (a
// row). The least-squares estimate minimizes ||grad f - z + J' lambda|| (and, with the row, the
// slack's component -z_s + lambda_I) at the start point.
struct EstimateProblem : hven::Nlp {
    double g0 = 1.0;
    bool x0_bounded = false;
    bool with_row = false;
    hven::NlpDimensions dimensions() const override {
        const int m = with_row ? 2 : 1;
        return {2, m, with_row ? 3 : 2, 1};
    }
    void bounds(hven::VecRef xl, hven::VecRef xu, hven::VecRef gl, hven::VecRef gu) const override {
        xl.setConstant(-kInf);
        xu.setConstant(kInf);
        if (x0_bounded)
            xl[0] = 0.0;
        gl[0] = 0.0;
        gu[0] = 0.0;
        if (with_row) {
            gl[1] = -kInf;
            gu[1] = 5.0;
        }
    }
    double eval_f(hven::ConstVecRef x) const override { return g0 * x[0] + 0.5 * x[1] * x[1]; }
    void eval_grad_f(hven::ConstVecRef x, hven::VecRef g) const override { g << g0, x[1]; }
    void eval_g(hven::ConstVecRef x, hven::VecRef g) const override {
        g[0] = x[0] - x[1];
        if (with_row)
            g[1] = x[1];
    }
    void jacobian_structure(hven::IndexVecRef r, hven::IndexVecRef c) const override {
        if (with_row) {
            r << 0, 0, 1;
            c << 0, 1, 1;
        } else {
            r << 0, 0;
            c << 0, 1;
        }
    }
    void hessian_structure(hven::IndexVecRef r, hven::IndexVecRef c) const override {
        r << 1;
        c << 1;
    }
    void eval_jacobian(hven::ConstVecRef, hven::VecRef v) const override {
        if (with_row)
            v << 1, -1, 1;
        else
            v << 1, -1;
    }
    void eval_hessian(hven::ConstVecRef, double obj_factor, hven::ConstVecRef,
                      hven::VecRef v) const override {
        v[0] = obj_factor;
    }
    std::string name() const override { return "Estimate"; }
};

// |lambda_E| at the start record (iteration 0).
double start_equality_multiplier(const EstimateProblem &p, bool key) {
    const auto route = hven_ipm_tests::transcribe(std::make_shared<EstimateProblem>(p));
    hven::IpmSolver solver;
    auto o = solver.options();
    o.common.verbosity = hven::Verbosity::kSilent;
    o.common.max_iterations = 1;
    o.experimental.set("ipm.unit_multiplier_start", "true"); // z_0 = 1, lambda_I0 = 1
    o.experimental.set("ipm.published_multiplier_estimate", key ? "true" : "false");
    solver.set_options(std::move(o));
    const hven::IpmResult r =
        hven_ipm_tests::solve_declared(solver, route, Eigen::Vector2d(1.0, 1.0));
    const auto &d = r.history.front().diagnostics.ipm;
    return d.has_value() ? d->max_multiplier_eq : std::numeric_limits<double>::quiet_NaN();
}

} // namespace

// An estimate above 1e3 is discarded: grad f = (1e5, 1) gives |lambda| ~ 5e4, so the key starts
// lambda_E at 0; without the key the estimate is kept.
TEST(PublishedMultiplierEstimate, AnEstimateAboveOneThousandIsDiscarded) {
    EstimateProblem p;
    p.g0 = 1e5;
    EXPECT_GT(start_equality_multiplier(p, false), 1e3);
    EXPECT_EQ(start_equality_multiplier(p, true), 0.0);
}

// The right-hand side carries the bound multiplier: x0 >= 0 with z_0 = 1 cancels grad f_0 = 1, so
// the estimate minimizes (0 + lambda)^2 + (1 - lambda)^2 -> 1/2 (grad f_1 = x1 = 1); without the
// key (1 + lambda)^2 + (1 - lambda)^2 -> 0.
TEST(PublishedMultiplierEstimate, TheRightHandSideCarriesTheBoundMultipliers) {
    EstimateProblem p;
    p.x0_bounded = true;
    EXPECT_NEAR(start_equality_multiplier(p, false), 0.0, 1e-12);
    EXPECT_NEAR(start_equality_multiplier(p, true), 0.5, 1e-12);
}

// And the slack's: with the row x1 <= 5 (its slack's bound multiplier z_s = lambda_I0 = 1) and
// grad f = (1, 1), the estimate minimizes (1 + lE)^2 + (1 - lE + lI)^2 + (lI - 1)^2 -> lE = lI = 0;
// without the slack's term, (1 + lE)^2 + (1 - lE + lI)^2 + lI^2 -> lE = -1/3, lI = -2/3.
TEST(PublishedMultiplierEstimate, TheRightHandSideCarriesTheSlacksBoundMultipliers) {
    EstimateProblem p;
    p.with_row = true;
    EXPECT_NEAR(start_equality_multiplier(p, false), 1.0 / 3.0, 1e-10);
    EXPECT_NEAR(start_equality_multiplier(p, true), 0.0, 1e-10);
}

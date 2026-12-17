// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// v0.2.1: the experimental `ipm.primal_divergence_test`. Off (v0.2.0) a solve is diverging when a
// residual (stationarity, either feasibility, complementarity) stays above its
// termination.divergence_*_tol for three iterations. Neither Waechter & Biegler 2006 nor Ipopt has
// a dual-based divergence test: Ipopt stops only when max|x_i| > 1e20 (diverging_iterates_tol).
// On the key the stationarity and complementarity thresholds no longer end a solve and the size of
// the primal iterate does; non-finite residuals and the feasibility thresholds still end it.

#include <cmath>
#include <limits>
#include <memory>
#include <string>

#include <Eigen/Core>
#include <gtest/gtest.h>

#include <hven/detail/ipm/ipm_solver_impl.h>
#include <hven/detail/model/nlp_adapter.h>
#include <hven/detail/model/problem_access.h>
#include <hven/ipm/ipm_solver.h>
#include <hven/model/nlp.h>

#include "support/ipm_v020_search.h"

namespace {

using hven::IpmOptions;
using hven::IpmResult;
using hven::SolveStatus;

// min -x0^3 s.t. x1 = 0: unbounded below along x0. The step from x0 > 0 runs on a Hessian the
// inertia correction convexifies (-6 x0 + delta_w >= 0), so x0 grows geometrically and the
// gradient 3 x0^2 passes 1e15 long before x0 passes 1e20.
struct PrimalDivergenceCubic final : hven::Nlp {
    hven::NlpDimensions dimensions() const override { return {2, 1, 1, 1}; }
    void bounds(hven::VecRef xl, hven::VecRef xu, hven::VecRef gl, hven::VecRef gu) const override {
        xl.setConstant(-std::numeric_limits<double>::infinity());
        xu.setConstant(std::numeric_limits<double>::infinity());
        gl << 0.0;
        gu << 0.0;
    }
    double eval_f(hven::ConstVecRef x) const override { return -x[0] * x[0] * x[0]; }
    void eval_grad_f(hven::ConstVecRef x, hven::VecRef g) const override {
        g << -3.0 * x[0] * x[0], 0.0;
    }
    void eval_g(hven::ConstVecRef x, hven::VecRef g) const override { g << x[1]; }
    void jacobian_structure(hven::IndexVecRef r, hven::IndexVecRef c) const override {
        r << 0;
        c << 1;
    }
    void eval_jacobian(hven::ConstVecRef, hven::VecRef v) const override { v << 1.0; }
    void hessian_structure(hven::IndexVecRef r, hven::IndexVecRef c) const override {
        r << 0;
        c << 0;
    }
    void eval_hessian(hven::ConstVecRef x, double obj_factor, hven::ConstVecRef,
                      hven::VecRef v) const override {
        v << -6.0 * x[0] * obj_factor;
    }
    std::string name() const override { return "PrimalDivergenceCubic"; }
};

// The key on or off on the v0.2.0 search, which isolates it. Under the 0.2.1 default this program
// ends kNumericalError at |x| ~ 3e19: the curvature -6x passes the inertia correction's cap
// kIcDeltaMax = 1e20 before |x| reaches the divergence threshold 1e20.
IpmResult primal_divergence_solve(bool key) {
    IpmOptions o = hven::test_support::ipm_v020_search();
    o.common.verbosity = hven::Verbosity::kSilent;
    o.common.threads = 1;
    o.phases = {hven::IpmPhase::kOptimize};
    o.experimental.set("ipm.primal_divergence_test", key ? "true" : "false");
    const auto program = hven::detail::make_nlp_program(std::make_shared<PrimalDivergenceCubic>());
    hven::IpmSolver solver(o);
    return solver.solve(hven::detail::problem_ref(*program), Eigen::Vector2d(1.0, 0.5));
}

TEST(PrimalDivergenceTest, OffTheKeyTheStationarityThresholdEndsTheSolve) {
    const IpmResult r = primal_divergence_solve(false);
    EXPECT_EQ(r.status, SolveStatus::kDiverging) << r.message;
    EXPECT_LT(std::abs(r.x[0]), hven::detail::kDivergingIteratesTol) << r.message;
}

TEST(PrimalDivergenceTest, OnTheKeyTheSizeOfThePrimalIterateEndsTheSolve) {
    const IpmResult r = primal_divergence_solve(true);
    EXPECT_EQ(r.status, SolveStatus::kDiverging) << r.message;
    EXPECT_GT(std::abs(r.x[0]), hven::detail::kDivergingIteratesTol) << r.message;
}

} // namespace

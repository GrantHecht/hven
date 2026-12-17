// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// v0.2.1: the experimental `ipm.relax_inequality_rows` (Waechter & Biegler 2006 (35); Ipopt
// relaxes d_L and d_U as it relaxes x_L and x_U): the engine's rows c_I(x) <= 0 become
// c_I(x) <= bound_relax_factor; the tolerances read the relaxed rows, and what the caller is told
// about the rows is measured against the original ones.

#include <cmath>
#include <limits>
#include <memory>
#include <string>

#include <Eigen/Core>
#include <gtest/gtest.h>

#include <hven/detail/solver/result_access.h>
#include <hven/ipm/ipm_solver.h>
#include <hven/model/nlp.h>

#include "ipm/support/declared_route.h" // NOLINT(build/include_subdir)

namespace {

// min (x1 - 1)^2 + (x2 - 2)^2  s.t.  x1 - x2 <= 0  and  x2 - x1 <= 0: an opposed pair with an
// empty interior (NET3's structure, 12 such pairs there). Solution x1 = x2 = 1.5, f = 0.5.
struct OpposedPairProblem : hven::Nlp {
    static constexpr double kInf = std::numeric_limits<double>::infinity();
    hven::NlpDimensions dimensions() const override { return {2, 2, 4, 2}; }
    void bounds(hven::VecRef xl, hven::VecRef xu, hven::VecRef gl, hven::VecRef gu) const override {
        xl.setConstant(-kInf);
        xu.setConstant(kInf);
        gl.setConstant(-kInf);
        gu.setConstant(0.0);
    }
    double eval_f(hven::ConstVecRef x) const override {
        return (x[0] - 1.0) * (x[0] - 1.0) + (x[1] - 2.0) * (x[1] - 2.0);
    }
    void eval_grad_f(hven::ConstVecRef x, hven::VecRef g) const override {
        g << 2.0 * (x[0] - 1.0), 2.0 * (x[1] - 2.0);
    }
    void eval_g(hven::ConstVecRef x, hven::VecRef g) const override {
        g << x[0] - x[1], x[1] - x[0];
    }
    void jacobian_structure(hven::IndexVecRef r, hven::IndexVecRef c) const override {
        r << 0, 0, 1, 1;
        c << 0, 1, 0, 1;
    }
    void hessian_structure(hven::IndexVecRef r, hven::IndexVecRef c) const override {
        r << 0, 1;
        c << 0, 1;
    }
    void eval_jacobian(hven::ConstVecRef, hven::VecRef v) const override { v << 1, -1, -1, 1; }
    void eval_hessian(hven::ConstVecRef, double obj_factor, hven::ConstVecRef,
                      hven::VecRef v) const override {
        v.setConstant(2.0 * obj_factor);
    }
    std::string name() const override { return "OpposedPair"; }
};

hven::IpmResult solve(bool relax, const Eigen::Vector2d &x0) {
    const auto route = hven_ipm_tests::transcribe(std::make_shared<OpposedPairProblem>());
    hven::IpmSolver solver;
    auto o = solver.options();
    o.common.verbosity = hven::Verbosity::kSilent;
    o.experimental.set("ipm.relax_inequality_rows", relax ? "true" : "false");
    solver.set_options(std::move(o));
    return hven_ipm_tests::solve_declared(solver, route, x0);
}

} // namespace

// The tested rows are the relaxed ones: from x0 = (2, 0) the first row is violated by 2, and the
// convergence test's feasibility at the start row is smaller by 1e-8 (the default
// bound_relax_factor) with the key than without it.
TEST(RelaxInequalityRows, TheTestedRowsAreRelaxedByTheBoundRelaxFactor) {
    const hven::IpmResult off = solve(false, Eigen::Vector2d(2.0, 0.0));
    const hven::IpmResult on = solve(true, Eigen::Vector2d(2.0, 0.0));
    ASSERT_FALSE(off.history.empty());
    ASSERT_FALSE(on.history.empty());
    EXPECT_NEAR(off.history.front().feasibility - on.history.front().feasibility, 1e-8, 1e-12);
}

// What the caller is told about the rows is measured against the ORIGINAL rows: at the returned
// point each reported constraint value is c_I(x) itself, not c_I(x) - 1e-8.
TEST(RelaxInequalityRows, TheReportedRowsAreTheOriginalOnes) {
    const hven::IpmResult r = solve(true, Eigen::Vector2d(0.0, 0.0));
    ASSERT_EQ(r.status, hven::SolveStatus::kOptimal) << r.message;
    EXPECT_NEAR(r.x[0], 1.5, 1e-6);
    EXPECT_NEAR(r.x[1], 1.5, 1e-6);
    const auto &rows = hven::detail::engine_rows(r);
    ASSERT_EQ(rows.ci.size(), 2);
    // The relaxed solve ends with the pair's rows near +-1e-8 (the relaxed problem's solution);
    // a report against the relaxed rows would be off by 1e-8, two orders above this tolerance.
    EXPECT_NEAR(rows.ci[0], r.x[0] - r.x[1], 1e-10);
    EXPECT_NEAR(rows.ci[1], r.x[1] - r.x[0], 1e-10);
}

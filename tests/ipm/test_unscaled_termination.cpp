// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// v0.2.1: under the experimental `ipm.gradient_scaling` the convergence tests compare the scaled
// problem's measures with the tolerances AND, as Ipopt's OptimalityErrorConvergenceCheck does,
// the caller-unit measures with fixed absolute bounds (optimal: dual_inf_tol 1, constr_viol_tol
// 1e-4, compl_inf_tol 1e-4; acceptable: 1e10, 1e-2, 1e-2). A point that is poor in the caller's
// units is neither optimal nor acceptable however small its scaled residuals are.

#include <cmath>
#include <limits>
#include <memory>
#include <optional>
#include <string>

#include <Eigen/Core>
#include <gtest/gtest.h>

#include <hven/detail/solver/result_access.h>
#include <hven/ipm/ipm_solver.h>
#include <hven/model/nlp.h>
#include <hven/trace/trace.h>

#include "ipm/support/declared_route.h" // NOLINT(build/include_subdir)

namespace {

// min 1e4/2 (x - 3)^2  s.t.  1e6 (x^2 - 1) = 0, from x0 = 2: the row's Jacobian there is 4e6, so
// its gradient-scaling factor is 100 / 4e6 = 2.5e-5 and a scaled residual r is the caller's r /
// 4e4; the objective's gradient there is -1e4, so its factor is 1e-2. Newton on the row from 2
// passes caller residuals of order 5e5, 5e4, 6e2, 1e-1 before it converges: with optimality_tol
// 1e-3 and feasibility_tol 1e-2 the scaled test accepts the 1e-1 point (scaled 2e-6, stationarity
// 2e-4), which Ipopt's unscaled constr_viol_tol (1e-4) refuses.
struct StiffRowProblem : hven::Nlp {
    static constexpr double kInf = std::numeric_limits<double>::infinity();
    hven::NlpDimensions dimensions() const override { return {1, 1, 1, 1}; }
    void bounds(hven::VecRef xl, hven::VecRef xu, hven::VecRef gl, hven::VecRef gu) const override {
        xl.setConstant(-kInf);
        xu.setConstant(kInf);
        gl.setZero();
        gu.setZero();
    }
    double eval_f(hven::ConstVecRef x) const override {
        return 0.5e4 * (x[0] - 3.0) * (x[0] - 3.0);
    }
    void eval_grad_f(hven::ConstVecRef x, hven::VecRef g) const override {
        g[0] = 1e4 * (x[0] - 3.0);
    }
    void eval_g(hven::ConstVecRef x, hven::VecRef g) const override {
        g[0] = 1e6 * (x[0] * x[0] - 1.0);
    }
    void jacobian_structure(hven::IndexVecRef r, hven::IndexVecRef c) const override {
        r << 0;
        c << 0;
    }
    void hessian_structure(hven::IndexVecRef r, hven::IndexVecRef c) const override {
        r << 0;
        c << 0;
    }
    void eval_jacobian(hven::ConstVecRef x, hven::VecRef v) const override { v[0] = 2e6 * x[0]; }
    void eval_hessian(hven::ConstVecRef, double obj_factor, hven::ConstVecRef lambda,
                      hven::VecRef v) const override {
        v[0] = 1e4 * obj_factor + 2e6 * lambda[0];
    }
    std::string name() const override { return "StiffRow"; }
};

struct BeginCapture : hven::TraceSink {
    std::optional<hven::SolveBeginTraceEvent> begin;
    void on_solve_begin(const hven::SolveBeginTraceEvent &e) override { begin = e; }
};

hven::IpmResult solve(bool scaled, bool acceptable_window, hven::TraceSink *sink = nullptr) {
    const auto route = hven_ipm_tests::transcribe(std::make_shared<StiffRowProblem>());
    hven::IpmSolver solver;
    auto o = solver.options();
    o.common.verbosity = hven::Verbosity::kSilent;
    o.common.optimality_tol = 1e-3;
    o.common.feasibility_tol = 1e-2;
    o.termination.acceptable_equality_tol = 1e-2;
    o.termination.acceptable_inequality_tol = 1e-2;
    if (acceptable_window) {
        // A one-iterate acceptable window whose scaled tolerances every late iterate meets.
        o.termination.acceptable_iterations = 1;
        o.termination.acceptable_equality_tol = 1.0;
        o.termination.acceptable_stationarity_tol = 1e10;
        o.termination.acceptable_complementarity_tol = 1e10;
        o.termination.acceptable_inequality_tol = 1e10;
    }
    o.experimental.set("ipm.gradient_scaling", scaled ? "true" : "false");
    solver.set_options(std::move(o));
    if (sink != nullptr)
        solver.attach_trace(sink);
    return hven_ipm_tests::solve_declared(solver, route, Eigen::Matrix<double, 1, 1>(2.0));
}

double caller_residual(const hven::IpmResult &r) { return std::abs(1e6 * (r.x[0] * r.x[0] - 1.0)); }

} // namespace

// The scaled test alone would stop at a point whose caller-unit residual is above 1e-4: the
// history holds such a row with every scaled measure under its tolerance. The solve goes on and
// ends where the caller's residual is under Ipopt's constr_viol_tol.
TEST(UnscaledTermination, TheOptimalExitNeedsTheCallersConstraintViolation) {
    const hven::IpmResult r = solve(true, false);
    ASSERT_EQ(r.status, hven::SolveStatus::kOptimal) << r.message;
    bool scaled_pass_caller_fail = false;
    for (const hven::IterationRecord &rec : r.history) {
        if (rec.feasibility < 1e-2 && rec.stationarity < 1e-3 && rec.complementarity < 1e-3 &&
            rec.feasibility_caller > 1e-4)
            scaled_pass_caller_fail = true;
    }
    EXPECT_TRUE(scaled_pass_caller_fail) << "the problem no longer has the scaled-pass row";
    if (HasFailure())
        for (const hven::IterationRecord &rec : r.history)
            ADD_FAILURE() << "row " << rec.iteration << " feasibility " << rec.feasibility
                          << " caller " << rec.feasibility_caller << " stationarity "
                          << rec.stationarity << " complementarity " << rec.complementarity;
    EXPECT_LE(caller_residual(r), 1e-4);
}

// The acceptable exit takes the same guard at Ipopt's acceptable_constr_viol_tol (1e-2): with a
// one-iterate window whose scaled tolerances every late iterate meets, the scaled test alone
// would end the solve `acceptable` at the first such iterate (caller residual of order 6e2); the
// guard refuses it and the solve ends optimal.
TEST(UnscaledTermination, TheAcceptableExitNeedsTheCallersConstraintViolation) {
    const hven::IpmResult r = solve(true, true);
    ASSERT_EQ(r.status, hven::SolveStatus::kOptimal) << r.message;
    EXPECT_LE(caller_residual(r), 1e-4);
}

// The record's feasibility_caller is the row in the caller's units (the scaled row over its
// factor 2.5e-5), and `ipm.solve.begin` reports the objective factor the solve ran at (1e-2).
// Off, both are the unscaled solve's.
TEST(UnscaledTermination, TheRecordAndTheBeginEventAreInTheCallersUnits) {
    BeginCapture on_sink;
    const hven::IpmResult on = solve(true, false, &on_sink);
    ASSERT_FALSE(on.history.empty());
    const hven::IterationRecord &first = on.history.front();
    EXPECT_NEAR(first.feasibility, 75.0, 1e-9);
    EXPECT_NEAR(first.feasibility_caller, 3e6, 1e-3);
    ASSERT_TRUE(on_sink.begin.has_value());
    ASSERT_TRUE(on_sink.begin->ipm.has_value());
    EXPECT_DOUBLE_EQ(on_sink.begin->ipm->objective_scale, 1e-2);

    BeginCapture off_sink;
    const hven::IpmResult off = solve(false, false, &off_sink);
    ASSERT_TRUE(off_sink.begin.has_value());
    ASSERT_TRUE(off_sink.begin->ipm.has_value());
    EXPECT_EQ(off_sink.begin->ipm->objective_scale, 1.0);
    for (const hven::IterationRecord &rec : off.history)
        EXPECT_EQ(rec.feasibility_caller, rec.feasibility);
}

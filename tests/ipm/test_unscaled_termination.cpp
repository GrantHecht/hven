// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// v0.2.1: under the experimental `ipm.gradient_scaling` the convergence test compares the scaled
// problem's measures with the tolerances AND, as Ipopt's OptimalityErrorConvergenceCheck does,
// the caller-unit measures with fixed absolute bounds (dual_inf_tol 1, constr_viol_tol 1e-4,
// compl_inf_tol 1e-4). v0.2.2: the acceptable tier compares the caller-unit measures with the
// acceptable tolerances themselves (it used Ipopt's loose acceptable caps 1e10, 1e-2, 1e-2). A
// point that is poor in the caller's units is neither optimal nor acceptable however small its
// scaled residuals are.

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

hven::IpmResult solve(bool scaled, bool acceptable_window, hven::TraceSink *sink = nullptr,
                      double window_equality_tol = 1.0) {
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
        o.termination.acceptable_equality_tol = window_equality_tol;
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

// min 1e10 x0 + (x1 - 1)^2 / 2  s.t.  x0 + x1 = 2, x0 >= 0: the objective's gradient is 1e10 at
// any point, so its gradient-scaling factor is 100 / 1e10 = 1e-8, and the bound multiplier at the
// solution (x0 = 0, x1 = 2) is 1e10 + 1 in the caller's units, 100 scaled. A scaled
// complementarity product c is c / 1e-8 in the caller's units.
struct SteepBoundProblem : hven::Nlp {
    static constexpr double kInf = std::numeric_limits<double>::infinity();
    hven::NlpDimensions dimensions() const override { return {2, 1, 2, 1}; }
    void bounds(hven::VecRef xl, hven::VecRef xu, hven::VecRef gl, hven::VecRef gu) const override {
        xl << 0.0, -kInf;
        xu.setConstant(kInf);
        gl << 2.0;
        gu << 2.0;
    }
    double eval_f(hven::ConstVecRef x) const override {
        return 1e10 * x[0] + 0.5 * (x[1] - 1.0) * (x[1] - 1.0);
    }
    void eval_grad_f(hven::ConstVecRef x, hven::VecRef g) const override { g << 1e10, x[1] - 1.0; }
    void eval_g(hven::ConstVecRef x, hven::VecRef g) const override { g[0] = x[0] + x[1]; }
    void jacobian_structure(hven::IndexVecRef r, hven::IndexVecRef c) const override {
        r << 0, 0;
        c << 0, 1;
    }
    void hessian_structure(hven::IndexVecRef r, hven::IndexVecRef c) const override {
        r << 1;
        c << 1;
    }
    void eval_jacobian(hven::ConstVecRef, hven::VecRef v) const override { v << 1.0, 1.0; }
    void eval_hessian(hven::ConstVecRef, double obj_factor, hven::ConstVecRef,
                      hven::VecRef v) const override {
        v[0] = obj_factor;
    }
    std::string name() const override { return "SteepBound"; }
};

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

// The acceptable exit reads the acceptable equality tolerance in the caller's units too. With a
// one-iterate window whose scaled tolerances every late iterate meets and
// acceptable_equality_tol 1, the scaled test alone would end the solve `acceptable` at the first
// such iterate (caller residual of order 6e2); the caller-unit test refuses it and the solve ends
// `acceptable` at the first iterate whose caller residual is <= 1 (of order 1e-1), short of
// optimal. Until v0.2.2 that test read Ipopt's fixed 1e-2 cap, refused the 1e-1 iterate as well,
// and the solve ended optimal.
TEST(UnscaledTermination, TheAcceptableExitNeedsTheCallersConstraintViolation) {
    const hven::IpmResult r = solve(true, true);
    ASSERT_EQ(r.status, hven::SolveStatus::kAcceptable) << r.message;
    EXPECT_LE(caller_residual(r), 1.0);
    EXPECT_GT(caller_residual(r), 1e-4);
    EXPECT_NE(r.message.find("1 consecutive iterates inside the acceptable tolerances"),
              std::string::npos)
        << r.message;
}

// The same window with acceptable_equality_tol 1e-2: the 1e-1 iterate passes the scaled test
// (2.5e-6) and fails the caller-unit one, and the solve ends optimal.
TEST(UnscaledTermination, TheAcceptableExitReadsItsOwnToleranceInTheCallersUnits) {
    const hven::IpmResult r = solve(true, true, nullptr, 1e-2);
    ASSERT_EQ(r.status, hven::SolveStatus::kOptimal) << r.message;
    EXPECT_LE(caller_residual(r), 1e-4);
}

// v0.2.2: an acceptable tier below convergence is read at the convergence tolerances. A
// one-iterate window with every acceptable tolerance 1e-12 (legal, below convergence) and the
// convergence tolerances optimality_tol 0.1, feasibility_tol 1: the tier in effect is (0.1, 1, 1,
// 0.1), in the scaled measures and in the caller's units. The convergence exit's caller-unit
// bounds stay Ipopt's (1, 1e-4, 1e-4), so the iterate whose caller residual is of order 1e-1
// (scaled stationarity 2e-4, caller 2e-2) is not optimal; the effective tier admits it and the
// solve ends `acceptable` there. Read at 1e-12 the tier would admit nothing and the solve would
// end optimal one iterate later.
TEST(UnscaledTermination, AnAcceptableTierBelowConvergenceIsReadAtTheConvergenceTolerances) {
    const auto route = hven_ipm_tests::transcribe(std::make_shared<StiffRowProblem>());
    hven::IpmSolver solver;
    auto o = solver.options();
    o.common.verbosity = hven::Verbosity::kSilent;
    o.common.optimality_tol = 0.1;
    o.common.feasibility_tol = 1.0;
    o.termination.acceptable_iterations = 1;
    o.termination.acceptable_stationarity_tol = 1e-12;
    o.termination.acceptable_equality_tol = 1e-12;
    o.termination.acceptable_inequality_tol = 1e-12;
    o.termination.acceptable_complementarity_tol = 1e-12;
    o.experimental.set("ipm.gradient_scaling", "true");
    solver.set_options(std::move(o));
    const hven::IpmResult r =
        hven_ipm_tests::solve_declared(solver, route, Eigen::Matrix<double, 1, 1>(2.0));
    ASSERT_EQ(r.status, hven::SolveStatus::kAcceptable) << r.message;
    EXPECT_LE(caller_residual(r), 1.0);
    EXPECT_GT(caller_residual(r), 1e-4);
    EXPECT_NE(r.message.find("1 consecutive iterates inside the acceptable tolerances"),
              std::string::npos)
        << r.message;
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

// The barrier parameter's floor carries the caller-unit complementarity tolerance in the solved
// problem's units, as Ipopt's (IpMonotoneMuUpdate: min(tol, compl_inf_tol * obj_scaling) /
// (barrier_tol_factor + 1)), and its smallest value barrier_min is lowered to 0.5 min(tol, that
// term), as Ipopt lowers its default mu_min. With the floor at tol / 11 = 9.1e-8 scaled the
// caller-unit complementarity of SteepBound (objective factor 1e-8) could not go below 9.1; with
// the term (1e-12) but barrier_min 1e-12 it stops at 1e-4 (1 + 5e-11) and the unscaled test
// refuses it (measured: the solve ends acceptable). Both lowered, it ends optimal with
// x0 * (1e10 + 1) <= 1e-4.
TEST(UnscaledTermination, TheBarrierFloorAdmitsTheCallersComplementarity) {
    const auto route = hven_ipm_tests::transcribe(std::make_shared<SteepBoundProblem>());
    hven::IpmSolver solver;
    auto o = solver.options();
    o.common.verbosity = hven::Verbosity::kSilent;
    o.common.max_iterations = 200;
    o.experimental.set("ipm.gradient_scaling", "true");
    solver.set_options(std::move(o));
    const hven::IpmResult r =
        hven_ipm_tests::solve_declared(solver, route, Eigen::Vector2d(1.0, 1.0));
    EXPECT_EQ(r.status, hven::SolveStatus::kOptimal) << r.message;
    EXPECT_LE(r.x[0] * (1e10 + 1.0), 1e-4);
    EXPECT_NEAR(r.x[1], 2.0, 1e-6);
    if (HasFailure())
        for (const hven::IterationRecord &rec : r.history)
            ADD_FAILURE() << "row " << rec.iteration << " stationarity " << rec.stationarity
                          << " caller " << rec.stationarity_caller << " complementarity "
                          << rec.complementarity << " caller " << rec.complementarity_caller
                          << " x0 " << r.x[0];
}

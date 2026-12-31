// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// What a solve claims whose last phase was a feasibility phase (IpmPhase::kSolve). Its convergence
// test asks for feasibility and not for optimality: the status is kOptimal at a feasible point,
// the message says what was not tested, and no field shows a stationarity.

#include <cmath>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include <Eigen/Core>
#include <gtest/gtest.h>

#include <hven/ipm/ipm_solver.h>
#include <hven/model/nlp.h>
#include <hven/model/problem.h>
#include <hven/trace/trace.h>

namespace {

using hven::ConstVecRef;
using hven::IpmPhase;
using hven::SolveStatus;
using hven::VecRef;
using Vec = Eigen::VectorXd;

// min x1^2 + x2^2  s.t.  x1 + x2 = 1,  x1 <= 10, from (5, 1): the feasibility phase ends near
// (2.5, -1.5), the minimizer is (0.5, 0.5).
struct Projection final : hven::Nlp {
    hven::NlpDimensions dimensions() const override { return {2, 1, 2, 2}; }
    void bounds(VecRef xl, VecRef xu, VecRef gl, VecRef gu) const override {
        xl.setConstant(-hven::kInfinity);
        xu << 10.0, hven::kInfinity;
        gl[0] = gu[0] = 1.0;
    }
    double eval_f(ConstVecRef x) const override { return x.squaredNorm(); }
    void eval_grad_f(ConstVecRef x, VecRef out) const override { out = 2.0 * x; }
    void eval_g(ConstVecRef x, VecRef out) const override { out[0] = x[0] + x[1]; }
    void jacobian_structure(hven::IndexVecRef r, hven::IndexVecRef c) const override {
        r << 0, 0;
        c << 0, 1;
    }
    void eval_jacobian(ConstVecRef, VecRef out) const override { out.setOnes(); }
    void hessian_structure(hven::IndexVecRef r, hven::IndexVecRef c) const override {
        r << 0, 1;
        c << 0, 1;
    }
    void eval_hessian(ConstVecRef, double obj_factor, ConstVecRef, VecRef out) const override {
        out.setConstant(2.0 * obj_factor);
    }
    std::string name() const override { return "Projection"; }
};

constexpr double kNearBound = 1e-3;

// x = 0.001 with a lower bound of zero. At a fixed mu its bound multiplier tends to mu / x.
struct NearBoundEquality final : hven::Nlp {
    hven::NlpDimensions dimensions() const override { return {1, 1, 1, 1}; }
    void bounds(VecRef xl, VecRef xu, VecRef gl, VecRef gu) const override {
        xl[0] = 0.0;
        xu[0] = hven::kInfinity;
        gl[0] = gu[0] = kNearBound;
    }
    double eval_f(ConstVecRef x) const override { return x.squaredNorm(); }
    void eval_grad_f(ConstVecRef x, VecRef out) const override { out[0] = 2.0 * x[0]; }
    void eval_g(ConstVecRef x, VecRef out) const override { out[0] = x[0]; }
    void jacobian_structure(hven::IndexVecRef r, hven::IndexVecRef c) const override {
        r[0] = c[0] = 0;
    }
    void eval_jacobian(ConstVecRef, VecRef out) const override { out[0] = 1.0; }
    void hessian_structure(hven::IndexVecRef r, hven::IndexVecRef c) const override {
        r[0] = c[0] = 0;
    }
    void eval_hessian(ConstVecRef, double obj_factor, ConstVecRef, VecRef out) const override {
        out[0] = 2.0 * obj_factor;
    }
};

// min x1^2 / 2 + 2 x2^2 + 3 x1 - x2  s.t.  x1^2 <= x2,  x1 + x2 >= 1, from (3, -2).
struct BetweenTwoRows final : hven::Nlp {
    hven::NlpDimensions dimensions() const override { return {2, 2, 4, 2}; }
    void bounds(VecRef xl, VecRef xu, VecRef gl, VecRef gu) const override {
        xl.setConstant(-hven::kInfinity);
        xu.setConstant(hven::kInfinity);
        gl << -hven::kInfinity, 1.0;
        gu << 0.0, hven::kInfinity;
    }
    double eval_f(ConstVecRef x) const override {
        return 0.5 * x[0] * x[0] + 2.0 * x[1] * x[1] + 3.0 * x[0] - x[1];
    }
    void eval_grad_f(ConstVecRef x, VecRef out) const override {
        out << x[0] + 3.0, 4.0 * x[1] - 1.0;
    }
    void eval_g(ConstVecRef x, VecRef out) const override {
        out << x[0] * x[0] - x[1], x[0] + x[1];
    }
    void jacobian_structure(hven::IndexVecRef r, hven::IndexVecRef c) const override {
        r << 0, 0, 1, 1;
        c << 0, 1, 0, 1;
    }
    void eval_jacobian(ConstVecRef x, VecRef out) const override {
        out << 2.0 * x[0], -1.0, 1.0, 1.0;
    }
    void hessian_structure(hven::IndexVecRef r, hven::IndexVecRef c) const override {
        r << 0, 1;
        c << 0, 1;
    }
    void eval_hessian(ConstVecRef, double obj_factor, ConstVecRef lambda,
                      VecRef out) const override {
        out << obj_factor + 2.0 * lambda[0], 4.0 * obj_factor;
    }
    std::string name() const override { return "BetweenTwoRows"; }
};

// sign(x1) |x1|^0.49 + 0.001 (x2 - 1e4) = 0 from (1, 1e4), with bounds far from every point the
// solve visits. The least step to the linearized row is in x1 and overshoots, so a feasibility
// phase's violation grows until it enters restoration.
struct OvershootingRow final : hven::Nlp {
    static constexpr double kShift = 1e4;
    hven::NlpDimensions dimensions() const override { return {2, 1, 2, 2}; }
    void bounds(VecRef xl, VecRef xu, VecRef gl, VecRef gu) const override {
        xl << -1e3, 0.0;
        xu.setConstant(hven::kInfinity);
        gl[0] = gu[0] = 0.0;
    }
    double eval_f(ConstVecRef x) const override {
        return 0.5 * (x[0] - 1.0) * (x[0] - 1.0) + 0.5 * (x[1] - kShift) * (x[1] - kShift);
    }
    void eval_grad_f(ConstVecRef x, VecRef out) const override { out << x[0] - 1.0, x[1] - kShift; }
    void eval_g(ConstVecRef x, VecRef out) const override {
        out[0] = std::copysign(std::pow(std::abs(x[0]), 0.49), x[0]) + 1e-3 * (x[1] - kShift);
    }
    void jacobian_structure(hven::IndexVecRef r, hven::IndexVecRef c) const override {
        r << 0, 0;
        c << 0, 1;
    }
    void eval_jacobian(ConstVecRef x, VecRef out) const override {
        out << 0.49 * std::pow(std::abs(x[0]), -0.51), 1e-3;
    }
    void hessian_structure(hven::IndexVecRef r, hven::IndexVecRef c) const override {
        r << 0, 1;
        c << 0, 1;
    }
    void eval_hessian(ConstVecRef x, double obj_factor, ConstVecRef lambda,
                      VecRef out) const override {
        const double curvature = 0.49 * -0.51 * std::pow(std::abs(x[0]), -1.51);
        out << obj_factor + lambda[0] * std::copysign(curvature, x[0]), obj_factor;
    }
    std::string name() const override { return "OvershootingRow"; }
};

struct Exits : hven::TraceSink {
    std::vector<hven::IpmIterate> rows;
    void on_ipm_phase_exit(const hven::IpmPhaseExitTraceEvent &e) override {
        rows.push_back(e.iterate);
    }
};

struct SolveRun {
    hven::IpmResult result;
    Exits exits;
};

SolveRun solve(hven::IpmOptions o, std::shared_ptr<hven::Nlp> model, const Vec &x0) {
    o.common.verbosity = hven::Verbosity::kSilent;
    o.common.threads = 1;
    SolveRun run;
    hven::IpmSolver solver(o);
    solver.attach_trace(&run.exits);
    hven::Problem problem(std::move(model));
    run.result = solver.solve(problem, x0);
    return run;
}
SolveRun solve(const hven::IpmOptions &o) {
    return solve(o, std::make_shared<Projection>(), Vec{{5.0, 1.0}});
}

hven::IpmOptions with_acceptable(double tol, int iterations) {
    hven::IpmOptions o;
    o.termination.acceptable_stationarity_tol = tol;
    o.termination.acceptable_complementarity_tol = tol;
    o.termination.acceptable_equality_tol = tol;
    o.termination.acceptable_inequality_tol = tol;
    o.termination.acceptable_iterations = iterations;
    return o;
}

// The largest entry of the objective's gradient along the row: 0 at the minimizer alone.
double slope(const Vec &x) { return std::abs(2.0 * x[0] - 2.0 * x[1]); }

TEST(IpmFeasibilityPhaseEnd, AConvergedFeasibilityPhaseClaimsFeasibilityAlone) {
    hven::IpmOptions o;
    o.phases = {IpmPhase::kSolve};
    const SolveRun run = solve(o);
    const hven::IpmResult &r = run.result;
    ASSERT_EQ(r.status, SolveStatus::kOptimal);
    ASSERT_GT(slope(r.x), 1.0) << "premise: the point is not optimal";
    EXPECT_LE(r.feasibility, o.common.feasibility_tol);
    EXPECT_EQ(r.message, "converged: feasibility tolerance met by a feasibility phase "
                         "(IpmPhase::kSolve); optimality was not tested");
    EXPECT_TRUE(std::isnan(r.stationarity)) << r.stationarity;
    EXPECT_TRUE(std::isnan(r.convergence.stationarity)) << r.convergence.stationarity;
    ASSERT_FALSE(r.history.empty());
    for (const hven::IterationRecord &row : r.history)
        EXPECT_TRUE(std::isnan(row.stationarity_caller)) << row.stationarity_caller;
    ASSERT_EQ(run.exits.rows.size(), 1u);
    EXPECT_TRUE(std::isnan(run.exits.rows[0].kkt_inf)) << run.exits.rows[0].kkt_inf;
    EXPECT_TRUE(std::isnan(run.exits.rows[0].prim_obj)) << run.exits.rows[0].prim_obj;
    // Measured, and reported as before.
    EXPECT_TRUE(std::isfinite(r.complementarity));
    EXPECT_LE(r.convergence.feasibility, o.common.feasibility_tol);
    EXPECT_NEAR(r.f, r.x.squaredNorm(), 1e-12 * (1.0 + r.x.squaredNorm()));
}

// A feasibility phase with x = 0.001 above its bound ends, and its barrier parameter goes on down.
void expect_an_end_near_the_bound(hven::IpmOptions o) {
    o.phases = {IpmPhase::kSolve};
    o.bound_relax_factor = 0.0;
    o.common.max_iterations = 20;
    const hven::IpmResult r = solve(o, std::make_shared<NearBoundEquality>(), Vec{{0.01}}).result;

    ASSERT_EQ(r.status, SolveStatus::kOptimal) << r.message;
    EXPECT_LT(r.iterations, o.common.max_iterations);
    EXPECT_NEAR(r.x[0], kNearBound, o.common.feasibility_tol);
    EXPECT_GT(r.x[0], 0.0);
    EXPECT_LT(r.convergence.complementarity, hven::effective_complementarity_tol(o));
    // At the barrier floor z is still larger than the old stationarity gate allowed.
    EXPECT_GT(r.z[0], o.common.optimality_tol);
    EXPECT_TRUE(std::isnan(r.convergence.stationarity));
    ASSERT_FALSE(r.history.empty());
    ASSERT_TRUE(r.history.back().ipm.has_value());
    // With the old test mu could not get far below 0.02 here.
    EXPECT_LT(r.history.back().ipm->mu, 1e-6);
}

TEST(IpmFeasibilityPhaseEnd, MonotoneBarrierAndConvergenceNearABound) {
    expect_an_end_near_the_bound(hven::IpmOptions{});
}

TEST(IpmFeasibilityPhaseEnd, MonitoredBarrierAndConvergenceNearABound) {
    hven::IpmOptions o;
    o.experimental.set("ipm.monotone_barrier", "false");
    ASSERT_EQ(o.advanced.barrier_governor_mode, hven::IpmBarrierGovernorMode::kMonitored);
    expect_an_end_near_the_bound(o);
}

// A restoration inside a feasibility phase solves a problem that has a stationarity, and its rows
// show it. The phase's own rows show none.
TEST(IpmFeasibilityPhaseEnd, ARestorationInsideThePhaseMeasuresItsStationarity) {
    hven::IpmOptions o;
    o.phases = {IpmPhase::kSolve};
    const hven::IpmResult r =
        solve(o, std::make_shared<OvershootingRow>(), Vec{{1.0, OvershootingRow::kShift}}).result;

    int restoration_rows = 0, nonzero_rows = 0, phase_rows = 0;
    for (const hven::IterationRecord &row : r.history) {
        if (row.tier == hven::IterationTier::kRestoration) {
            ++restoration_rows;
            EXPECT_TRUE(std::isfinite(row.stationarity_caller)) << row.stationarity_caller;
            nonzero_rows += row.stationarity != 0.0;
        } else {
            ++phase_rows;
            EXPECT_EQ(row.stationarity, 0.0);
            EXPECT_TRUE(std::isnan(row.stationarity_caller)) << row.stationarity_caller;
        }
    }
    ASSERT_GT(restoration_rows, 0) << "premise: the phase enters restoration; " << r.message;
    EXPECT_GT(nonzero_rows, 0);
    EXPECT_GT(phase_rows, 0);
}

TEST(IpmFeasibilityPhaseEnd, FeasibleStartNearABoundCanEndOnItsFirstRow) {
    hven::IpmOptions o;
    o.phases = {IpmPhase::kSolve};
    o.bound_relax_factor = 0.0;
    o.common.max_iterations = 1;
    o.bound_push = kNearBound; // the push at entry leaves the start where it is
    // The default unit multiplier already meets this complementarity tolerance at x = 0.001.
    o.termination.complementarity_tol = 2e-3;
    const hven::IpmResult r =
        solve(o, std::make_shared<NearBoundEquality>(), Vec{{kNearBound}}).result;

    ASSERT_EQ(r.status, SolveStatus::kOptimal) << r.message;
    EXPECT_DOUBLE_EQ(r.x[0], kNearBound);
    EXPECT_DOUBLE_EQ(r.convergence.feasibility, 0.0);
    EXPECT_GT(r.z[0], o.common.optimality_tol);
    ASSERT_EQ(r.history.size(), 1u);
    EXPECT_FALSE(r.history.front().step_norm.has_value());
}

// The same through the acceptable tier.
TEST(IpmFeasibilityPhaseEnd, AnAcceptableEndSaysSoToo) {
    hven::IpmOptions o;
    o.phases = {IpmPhase::kSolve};
    o.common.feasibility_tol = 1e-17;
    o.termination.acceptable_iterations = 1;
    const hven::IpmResult r = solve(o).result;
    ASSERT_EQ(r.status, SolveStatus::kAcceptable) << r.message;
    ASSERT_GT(slope(r.x), 1.0) << "premise: the point is not optimal";
    EXPECT_NE(r.message.find("optimality was not tested"), std::string::npos) << r.message;
    EXPECT_TRUE(std::isnan(r.convergence.stationarity)) << r.convergence.stationarity;
}

// A feasibility phase also runs after an optimality phase that ended kAcceptable, and the solve
// ends as that second phase does: the label can become kOptimal without a test of optimality.
TEST(IpmFeasibilityPhaseEnd, AfterAnAcceptableOptimalityPhaseTheLabelIsTheSecondPhases) {
    hven::IpmOptions o = with_acceptable(1.0, 3);
    const hven::IpmResult first = solve(o).result;
    ASSERT_EQ(first.status, SolveStatus::kAcceptable) << first.message;
    EXPECT_EQ(first.message.find("not tested"), std::string::npos) << first.message;
    EXPECT_TRUE(std::isfinite(first.convergence.stationarity));

    o.phases = {IpmPhase::kOptimize, IpmPhase::kSolve};
    const hven::IpmResult both = solve(o).result;
    ASSERT_EQ(both.phases.size(), 2u);
    ASSERT_EQ(both.phases[0].status, SolveStatus::kAcceptable);
    ASSERT_TRUE(both.phases[1].ran);
    ASSERT_EQ(both.status, SolveStatus::kOptimal) << both.message;
    EXPECT_GT(slope(both.x), o.common.optimality_tol) << "premise: the optimality test would fail";
    EXPECT_EQ(both.message, "converged: feasibility tolerance met by a feasibility phase "
                            "(IpmPhase::kSolve); optimality was not tested");
    EXPECT_TRUE(std::isnan(both.stationarity)) << both.stationarity;
    EXPECT_TRUE(std::isnan(both.convergence.stationarity)) << both.convergence.stationarity;
}

// Or it stays kAcceptable, at a worse point than the first phase had reached.
TEST(IpmFeasibilityPhaseEnd, AfterAnAcceptableOptimalityPhaseThePointCanBeWorse) {
    hven::IpmOptions o = with_acceptable(1e-2, 1);
    const Vec x0{{3.0, -2.0}};
    const auto model = std::make_shared<BetweenTwoRows>();
    const hven::IpmResult first = solve(o, model, x0).result;
    ASSERT_EQ(first.status, SolveStatus::kAcceptable) << first.message;

    o.phases = {IpmPhase::kOptimize, IpmPhase::kSolve};
    const hven::IpmResult both = solve(o, model, x0).result;
    ASSERT_EQ(both.phases[0].status, SolveStatus::kAcceptable);
    ASSERT_TRUE(both.phases[1].ran);
    ASSERT_EQ(both.status, SolveStatus::kAcceptable) << both.message;
    EXPECT_GT(both.f, first.f + 0.5) << "premise: the second phase left the minimizer";
    EXPECT_NE(both.message.find("optimality was not tested"), std::string::npos) << both.message;
    EXPECT_TRUE(std::isnan(both.convergence.stationarity)) << both.convergence.stationarity;
}

// Where an optimality phase ended the solve, optimality was tested: after a feasibility phase, as a
// feasibility phase that was skipped, and as a kSolve phase run as an optimality phase.
TEST(IpmFeasibilityPhaseEnd, AnOptimalityPhaseKeepsItsClaim) {
    hven::IpmOptions solve_first, skipped, as_optimize;
    solve_first.phases = {IpmPhase::kSolve, IpmPhase::kOptimize};
    skipped.phases = {IpmPhase::kOptimize, IpmPhase::kSolve};
    as_optimize.phases = {IpmPhase::kSolve};
    as_optimize.advanced.solve_phase_mode = hven::IpmSolvePhaseMode::kOptimize;
    for (const hven::IpmOptions &o : {solve_first, skipped, as_optimize}) {
        const hven::IpmResult r = solve(o).result;
        ASSERT_EQ(r.status, SolveStatus::kOptimal) << r.message;
        EXPECT_LE(slope(r.x), 1e-5);
        EXPECT_EQ(r.message, "converged: optimality and feasibility tolerances met");
        EXPECT_LE(r.convergence.stationarity, o.common.optimality_tol);
        EXPECT_LE(r.history.back().stationarity_caller, o.common.optimality_tol);
    }
}

} // namespace

// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// test_sqp_optimal_answer_seams.cpp — the SQP driver's optimal-answer guard (v0.2.1) through the
// ladder seam's injector (hven/detail/sqp/ladder_testing.h, `corrupt_*`; docs/testing.md, the
// sixth seam). Compiled only into hven_sqp_seam_tests.
//
// A kOptimal subproblem answer whose step or multipliers are missized or not finite is a failed
// subproblem: it takes the failure routing (the main QP), counts as a failed re-solve (the
// second-order correction) or ends the ladder as a non-optimal rung does (an elastic rung). It is
// never measured as a zero step, never added to x and evaluated, and its multipliers are never
// committed. No kernel is known to return such an answer; the injector breaks a solved one.

#include <algorithm>
#include <cmath>
#include <limits>
#include <optional>
#include <string>
#include <vector>

#include <gtest/gtest.h>

#include <hven/detail/model/problem_access.h>
#include <hven/detail/sqp/ladder_testing.h>
#include <hven/detail/sqp/sqp_solver_impl.h>
#include <hven/detail/warmstart/sqp_warm_access.h>
#include <hven/sqp/sqp_solver_types.h>
#include <hven/trace/trace.h>

#include "model/support/hs_problems.h"
#include "support/sqp_walk.h"

using namespace hven::detail;

namespace hven {

using hven::test_support::with_sqp_walk;
namespace {

using Seam = detail::testing::SqpLadderSeam;

struct SeamReset {
    SeamReset() { Seam::reset(); }
    ~SeamReset() { Seam::reset(); }
};

// Counts every model evaluation at a non-finite x: the guard's contract is that none happens.
class Probe {
  public:
    void see(const Vec &x) const {
        if (!x.allFinite()) {
            ++nonfinite_;
        }
    }
    int nonfinite() const { return nonfinite_; }

  private:
    mutable int nonfinite_ = 0;
};

// min 1/2 |x|^2 - x0  s.t.  x0 + x1 = 2,  -10 <= x <= 10.  Optimum (1.5, 0.5).
class LineModel : public NlpModel, public Probe {
  public:
    explicit LineModel(double a, double b) : x0_(2) { x0_ << a, b; }
    Index n() const override { return 2; }
    Index me() const override { return 1; }
    Index mi() const override { return 0; }
    double eval_f(const Vec &x) const override {
        see(x);
        return 0.5 * x.squaredNorm() - x(0);
    }
    Vec eval_grad(const Vec &x) const override {
        see(x);
        Vec g = x;
        g(0) -= 1.0;
        return g;
    }
    Vec eval_ce(const Vec &x) const override {
        see(x);
        Vec c(1);
        c << x(0) + x(1) - 2.0;
        return c;
    }
    Vec eval_ci(const Vec &x) const override {
        see(x);
        return Vec(0);
    }
    SpMatRM eval_hess(const Vec &x, double obj_scale, const Vec &, const Vec &) const override {
        see(x);
        SpMatRM h(2, 2);
        h.insert(0, 0) = obj_scale;
        h.insert(1, 1) = obj_scale;
        h.makeCompressed();
        return h;
    }
    SpMatRM eval_jac_e(const Vec &x) const override {
        see(x);
        SpMatRM j(1, 2);
        j.insert(0, 0) = 1.0;
        j.insert(0, 1) = 1.0;
        j.makeCompressed();
        return j;
    }
    SpMatRM eval_jac_i(const Vec &x) const override {
        see(x);
        return SpMatRM(0, 2);
    }
    const Vec &lower() const override {
        static const Vec l = Vec::Constant(2, -10.0);
        return l;
    }
    const Vec &upper() const override {
        static const Vec u = Vec::Constant(2, 10.0);
        return u;
    }
    Vec start_point() const override { return x0_; }

  private:
    Vec x0_;
};

// Maratos's example (test_sqp_witness_fold_seams.cpp's MaratosModel): the first trial is rejected
// and a second-order correction is solved, and promoted.
class MaratosModel : public NlpModel, public Probe {
  public:
    Index n() const override { return 2; }
    Index me() const override { return 1; }
    Index mi() const override { return 0; }
    double eval_f(const Vec &x) const override {
        see(x);
        return 2.0 * (x(0) * x(0) + x(1) * x(1) - 1.0) - x(0);
    }
    Vec eval_grad(const Vec &x) const override {
        see(x);
        Vec g(2);
        g << 4.0 * x(0) - 1.0, 4.0 * x(1);
        return g;
    }
    Vec eval_ce(const Vec &x) const override {
        see(x);
        Vec c(1);
        c << x(0) * x(0) + x(1) * x(1) - 1.0;
        return c;
    }
    Vec eval_ci(const Vec &x) const override {
        see(x);
        return Vec(0);
    }
    SpMatRM eval_hess(const Vec &x, double obj_scale, const Vec &le, const Vec &) const override {
        see(x);
        SpMatRM h(2, 2);
        h.insert(0, 0) = obj_scale * 4.0 + le(0) * 2.0;
        h.insert(1, 1) = obj_scale * 4.0 + le(0) * 2.0;
        h.makeCompressed();
        return h;
    }
    SpMatRM eval_jac_e(const Vec &x) const override {
        see(x);
        SpMatRM j(1, 2);
        j.insert(0, 0) = 2.0 * x(0);
        j.insert(0, 1) = 2.0 * x(1);
        j.makeCompressed();
        return j;
    }
    SpMatRM eval_jac_i(const Vec &x) const override {
        see(x);
        return SpMatRM(0, 2);
    }
    const Vec &lower() const override {
        static const Vec l = Vec::Constant(2, -1e20);
        return l;
    }
    const Vec &upper() const override {
        static const Vec u = Vec::Constant(2, 1e20);
        return u;
    }
    Vec start_point() const override {
        Vec x(2);
        x << std::cos(0.1), std::sin(0.1);
        return x;
    }
};

// The ladder seam's restoration fixture (test_sqp_ladder_seams.cpp): a valley the trust region
// runs away from; restoration is requested and its sub-driver solves walk subproblems.
class RunawayValleyModel : public NlpModel, public Probe {
  public:
    Index n() const override { return 2; }
    Index me() const override { return 1; }
    Index mi() const override { return 0; }
    double eval_f(const Vec &x) const override {
        see(x);
        return -10.0 * x(1) - 0.01 * x(0) + 0.0005 * (x(0) * x(0) + x(1) * x(1));
    }
    Vec eval_grad(const Vec &x) const override {
        see(x);
        Vec g(2);
        g << 0.001 * x(0) - 0.01, 0.001 * x(1) - 10.0;
        return g;
    }
    Vec eval_ce(const Vec &x) const override {
        see(x);
        Vec c(1);
        c << x(1) + 1000.0 * x(0) * x(0);
        return c;
    }
    Vec eval_ci(const Vec &x) const override {
        see(x);
        return Vec(0);
    }
    SpMatRM eval_hess(const Vec &x, double obj_scale, const Vec &lambda_e,
                      const Vec &) const override {
        see(x);
        SpMatRM h(2, 2);
        h.insert(0, 0) = obj_scale * 0.001 + lambda_e(0) * 2000.0;
        h.insert(1, 1) = obj_scale * 0.001;
        h.makeCompressed();
        return h;
    }
    SpMatRM eval_jac_e(const Vec &x) const override {
        see(x);
        SpMatRM j(1, 2);
        j.insert(0, 0) = 2000.0 * x(0);
        j.insert(0, 1) = 1.0;
        j.makeCompressed();
        return j;
    }
    SpMatRM eval_jac_i(const Vec &x) const override {
        see(x);
        return SpMatRM(0, 2);
    }
    const Vec &lower() const override {
        static const Vec l = Vec::Constant(2, -1e20);
        return l;
    }
    const Vec &upper() const override {
        static const Vec u = Vec::Constant(2, 1e20);
        return u;
    }
    Vec start_point() const override {
        Vec x(2);
        x << 0.0, 0.5;
        return x;
    }
};

SqpOptions quiet() {
    SqpOptions o = with_sqp_walk();
    o.common.verbosity = hven::Verbosity::kSilent;
    o.column_scaling = SqpColumnScaling::kOff;
    return o;
}

SqpResult run(const NlpModel &model, const SqpOptions &o) {
    SqpSolver driver(o);
    return driver.solve(hven::detail::problem_ref(model), model.start_point());
}

// The row of the first attempt (12b-2: record 0 is the start point).
std::optional<QpStatus> first_qp_status(const SqpResult &r) {
    return r.history.size() > 1 && r.history[1].sqp ? r.history[1].sqp->qp_status : std::nullopt;
}

const char *kind_name(int kind) {
    switch (kind) {
    case 1:
        return "NaN step entry";
    case 2:
        return "step one entry too long";
    case 3:
        return "NaN equality multiplier";
    case 4:
        return "inequality multipliers one entry too long";
    case 7:
        return "bound prices one entry too long";
    case 8:
        return "NaN bound price";
    case 9:
        return "bound activity one entry short";
    default:
        return "?";
    }
}

} // namespace

// A BROKEN STEP AT AN INFEASIBLE START (h = 2): the first answer is a failed subproblem whose
// step the retry ladder refuses to reuse (not finite, or not this subproblem's size), at a
// violated linearization, so the failure routing hands it to the elastic ladder; the solve then
// reaches the optimum.
namespace {
void broken_step_at_infeasible_start(int kind) {
    const SeamReset guard;
    Seam::corrupt_optimal_qps = 1;
    Seam::corrupt_kind = kind;
    LineModel model(0.0, 0.0);
    const SqpResult sol = run(model, quiet());

    ASSERT_EQ(Seam::corrupted, 1);
    // The row's own status is the elastic step's (the tier answered the major); the ladder
    // row records the main QP's, which the guard made a working-set termination.
    ASSERT_GE(sol.history.size(), 2u);
    ASSERT_TRUE(sol.history[1].diagnostics.sqp.has_value());
    const std::optional<SqpElasticLadderRow> &ladder = sol.history[1].diagnostics.sqp->ladder;
    ASSERT_TRUE(ladder.has_value());
    EXPECT_EQ(ladder->entry, SqpElasticEntry::kWorkingSetTermination);
    EXPECT_EQ(ladder->main_status, QpStatus::kNumericalError);
    EXPECT_EQ(sol.counters.elastic_activations, 1);
    EXPECT_EQ(model.nonfinite(), 0) << "the model was evaluated at a non-finite point";
    EXPECT_EQ(sol.counters.nonfinite_step_rollbacks, 0);
    ASSERT_EQ(sol.status, SolveStatus::kOptimal) << sol.message;
    EXPECT_NEAR(sol.x(0), 1.5, 1e-6);
    EXPECT_NEAR(sol.x(1), 0.5, 1e-6);
}
} // namespace

TEST(SqpOptimalAnswerSeam, ABrokenMainStepAtAnInfeasibleIterateIsAFailedSubproblem) {
    for (const int kind : {1, 2}) {
        SCOPED_TRACE(kind_name(kind));
        EXPECT_NO_THROW(broken_step_at_infeasible_start(kind));
    }
}

// A BROKEN STEP AT A FEASIBLE START (h = 0): the same failure, with no violation for the elastic
// tier to carry, ends the solve as the subproblem failure it is, at the start point -- the exit a
// kernel's own broken kNumericalError takes there. Never a zero-step acceptance of the start point.
namespace {
void broken_step_at_feasible_start(int kind) {
    const SeamReset guard;
    Seam::corrupt_optimal_qps = 1;
    Seam::corrupt_kind = kind;
    LineModel model(0.0, 2.0);
    const SqpResult sol = run(model, quiet());

    ASSERT_EQ(Seam::corrupted, 1);
    EXPECT_EQ(first_qp_status(sol), QpStatus::kNumericalError);
    EXPECT_EQ(sol.counters.diagnostics.qp_numerical_exits, 1);
    EXPECT_EQ(model.nonfinite(), 0) << "the model was evaluated at a non-finite point";
    EXPECT_EQ(sol.counters.steps_accepted, 0);
    EXPECT_EQ(sol.status, SolveStatus::kNumericalError) << sol.message;
    EXPECT_EQ(sol.stop_reason, StopReason::kSubproblemFailure);
    ASSERT_EQ(sol.x.size(), 2);
    EXPECT_EQ(sol.x(0), 0.0);
    EXPECT_EQ(sol.x(1), 2.0);
}
} // namespace

TEST(SqpOptimalAnswerSeam, ABrokenMainStepAtAFeasibleIterateEndsAsASubproblemFailure) {
    for (const int kind : {1, 2}) {
        SCOPED_TRACE(kind_name(kind));
        EXPECT_NO_THROW(broken_step_at_feasible_start(kind));
    }
}

// BROKEN MULTIPLIERS, A FINITE STEP OF THE RIGHT SIZE: the answer is a failed subproblem with its
// multipliers cleared -- what a refused inexact answer is -- and the failure routing treats its
// step as any failed walk's usable iterate (the retry ladder, or the failed subproblem's own step
// judged as a trial with the multipliers kept). The broken prices are never committed.
namespace {
void broken_multipliers(int kind, double x1) {
    const SeamReset guard;
    Seam::corrupt_optimal_qps = 1;
    Seam::corrupt_kind = kind;
    LineModel model(0.0, x1);
    const SqpResult sol = run(model, quiet());

    ASSERT_EQ(Seam::corrupted, 1);
    EXPECT_EQ(first_qp_status(sol), QpStatus::kNumericalError);
    EXPECT_EQ(sol.counters.diagnostics.qp_numerical_exits, 1);
    EXPECT_GE(sol.counters.qp_failures_routed + sol.counters.diagnostics.qp_failure_steps_judged,
              1);
    EXPECT_EQ(model.nonfinite(), 0) << "the model was evaluated at a non-finite point";
    EXPECT_EQ(sol.counters.nonfinite_step_rollbacks, 0);
    ASSERT_EQ(sol.status, SolveStatus::kOptimal) << sol.message;
    EXPECT_NEAR(sol.x(0), 1.5, 1e-6);
    EXPECT_NEAR(sol.x(1), 0.5, 1e-6);
    EXPECT_TRUE(sol.lambda.allFinite());
}
} // namespace

TEST(SqpOptimalAnswerSeam, BrokenMainMultipliersAreAFailedSubproblem) {
    for (const int kind : {3, 4}) {
        for (const double x1 : {0.0, 2.0}) {
            SCOPED_TRACE(kind_name(kind));
            SCOPED_TRACE(x1);
            EXPECT_NO_THROW(broken_multipliers(kind, x1));
        }
    }
}

// THE SECOND-ORDER CORRECTION: a broken correction is a failed re-solve (soc_qp_infeasible), the
// original rejection stands, and the solve goes on to the optimum. The healthy run's corrections
// all solve, so the count is the injected one's.
TEST(SqpOptimalAnswerSeam, ABrokenSecondOrderCorrectionIsAFailedResolve) {
    SqpOptions o = quiet();
    o.common.optimality_tol = 1e-8;
    o.common.feasibility_tol = 1e-8;
    o.advanced.second_order_correction = true;
    MaratosModel healthy_model;
    const SqpResult healthy = [&] {
        const SeamReset guard;
        return run(healthy_model, o);
    }();
    ASSERT_EQ(healthy.status, SolveStatus::kOptimal);
    ASSERT_GE(healthy.counters.diagnostics.soc_applied, 1) << "premise: a correction is promoted";
    ASSERT_EQ(healthy.counters.diagnostics.soc_qp_infeasible, 0);
    const auto broken_correction = [&o](int kind) {
        const SeamReset guard;
        Seam::corrupt_soc_qps = 1;
        Seam::corrupt_kind = kind;
        MaratosModel model;
        const SqpResult sol = run(model, o);

        ASSERT_EQ(Seam::corrupted, 1);
        EXPECT_EQ(sol.counters.diagnostics.soc_qp_infeasible, 1);
        EXPECT_EQ(model.nonfinite(), 0) << "the model was evaluated at a non-finite point";
        EXPECT_EQ(sol.counters.nonfinite_step_rollbacks, 0);
        ASSERT_EQ(sol.status, SolveStatus::kOptimal) << sol.message;
        EXPECT_NEAR(sol.f, -1.0, 1e-7);
        EXPECT_TRUE(sol.lambda.allFinite());
    };
    for (const int kind : {1, 2, 3, 4}) {
        SCOPED_TRACE(kind_name(kind));
        EXPECT_NO_THROW(broken_correction(kind));
    }
}

// THE ELASTIC LADDER: a QP ended by a working-set termination at h = 2 opens the ladder (the
// seam's own L3 fixture); its first rung's answer is broken. The ladder reads it as a rung that
// did not solve: the final rung's status says so and nothing of it is taken. A NaN in the LAST
// slack alone (kind 5) leaves the step finite: unguarded, its model decrease alone would make the
// rung usable.
namespace {
void broken_elastic_rung(int kind) {
    const SeamReset guard;
    Seam::fail_walk_qps = 1; // an E2 termination: the elastic tier opens
    Seam::corrupt_elastic_rungs = 1;
    Seam::corrupt_kind = kind;
    LineModel model(0.0, 0.0);
    SqpOptions o = quiet();
    o.advanced.qp_failure_step = false; // the seam's failure keeps the solved step
    const SqpResult sol = run(model, o);

    ASSERT_EQ(Seam::forced, 1);
    ASSERT_EQ(Seam::corrupted, 1);
    ASSERT_GE(sol.history.size(), 2u);
    ASSERT_TRUE(sol.history[1].diagnostics.sqp.has_value());
    const std::optional<SqpElasticLadderRow> &ladder = sol.history[1].diagnostics.sqp->ladder;
    ASSERT_TRUE(ladder.has_value());
    EXPECT_EQ(ladder->rung_status, QpStatus::kNumericalError);
    EXPECT_TRUE(ladder->exhausted);
    EXPECT_EQ(model.nonfinite(), 0) << "the model was evaluated at a non-finite point";
    EXPECT_EQ(sol.counters.nonfinite_step_rollbacks, 0);
}
} // namespace

TEST(SqpOptimalAnswerSeam, ABrokenElasticRungIsARungThatDidNotSolve) {
    for (const int kind : {1, 2, 5}) {
        SCOPED_TRACE(kind);
        EXPECT_NO_THROW(broken_elastic_rung(kind));
    }
}

// ---------------------------------------------------------------------------------------------
// THE ANSWER GUARD AT THE SOURCE (v0.2.1 repair): one route per test. The injector breaks one
// kernel answer between the kernel's return and the source guard (SqpLadderSeam::
// corrupt_at_source); each test reads what the driver did with THAT answer before the
// last-defence guard (screen_qp_answer) could see it -- the first qp.mode line written after the
// injection (the route's own line), the route's own counters, the warm data -- and the solve's end.
// Each fails with the source guard removed (the line reads `optimal`, the counter moves the other
// way).
// ---------------------------------------------------------------------------------------------
namespace {

using Route = Seam::Route;

// The qp.mode lines of a solve, each with the injector's count when it was written.
struct ModeLog : TraceSink {
    struct Line {
        QpModeTraceEvent e;
        int corrupted;
    };
    std::vector<Line> lines;
    void on_qp_mode(const QpModeTraceEvent &e) override { lines.push_back({e, Seam::corrupted}); }
    // The line the broken answer's own route wrote: the first one of that mode and site after the
    // injection (a route can run another kernel before its own line: the interior tier's escape
    // runs the fallback's walk first).
    std::optional<QpModeTraceEvent> broken_line(QpTraceMode mode, QpTraceModeSite site) const {
        for (const Line &l : lines) {
            if (l.corrupted > 0 && l.e.mode == mode && l.e.site == site) {
                return l.e;
            }
        }
        return std::nullopt;
    }
};

SqpResult run_traced(const NlpModel &model, const SqpOptions &o, ModeLog &log) {
    SqpSolver driver(o);
    driver.attach_trace(&log);
    return driver.solve(hven::detail::problem_ref(model), model.start_point());
}

void arm(Route route, int kind, bool lifted = false) {
    Seam::source_route = route;
    Seam::source_corruptions = 1;
    Seam::corrupt_kind = kind;
    Seam::source_lifted = lifted;
}

SqpOptions qn() {
    SqpOptions o = with_sqp_walk(quiet());
    o.hessian_mode = SqpHessianMode::kLbfgsDamped;
    o.common.max_iterations = 300;
    o.advanced.max_lbfgs_full_memory_dimension = 0; // the window's lift: auxiliary columns
    return o;
}

void expect_broken_line(const ModeLog &log, QpTraceMode mode, QpTraceModeSite site,
                        QpTraceOutcome outcome) {
    const std::optional<QpModeTraceEvent> l = log.broken_line(mode, site);
    ASSERT_TRUE(l.has_value()) << "no qp.mode line of the route after the injection";
    EXPECT_EQ(l->outcome, outcome) << "the broken answer was traced as something else";
}

} // namespace

// THE WALK: a broken kOptimal walk answer is the failed subproblem its kernel's own broken exit
// is -- traced as one at the walk's own line, never as optimal -- and at a feasible start it ends
// the solve leaving the working set's activity, not the certified export the answer carried
// (finding B3), in the warm data the solve hands back.
TEST(SqpAnswerSourceSeam, Walk) {
    for (const int kind : {1, 3}) {
        SCOPED_TRACE(kind_name(kind));
        const SeamReset guard;
        arm(Route::kWalk, kind);
        Seam::source_with_export = true;
        LineModel model(0.0, 2.0);
        ModeLog log;
        const SqpResult sol = run_traced(model, quiet(), log);

        ASSERT_EQ(Seam::corrupted, 1);
        expect_broken_line(log, QpTraceMode::kWalk, QpTraceModeSite::kDispatch,
                           QpTraceOutcome::kEscaped);
        EXPECT_EQ(first_qp_status(sol), QpStatus::kNumericalError);
        EXPECT_EQ(sol.counters.diagnostics.qp_numerical_exits, 1);
        EXPECT_EQ(model.nonfinite(), 0);
        if (kind == 1) { // a NaN step: not retryable, the solve ends at its start
            EXPECT_EQ(sol.status, SolveStatus::kNumericalError) << sol.message;
            EXPECT_EQ(sol.stop_reason, StopReason::kSubproblemFailure);
            const detail::SqpWarmState &w = detail::SqpWarmAccess::state(sol.sqp_warm_start);
            ASSERT_EQ(w.bound_active.size(), 2u);
            EXPECT_EQ(w.bound_active[0], 0)
                << "the demoted answer's certified export reached the warm data";
        } else { // broken multipliers: the step is a failed walk's usable iterate
            EXPECT_EQ(sol.status, SolveStatus::kOptimal) << sol.message;
            EXPECT_TRUE(sol.lambda.allFinite());
        }
    }
}

// THE SSN TIER: a broken certifying exit (a NaN multiplier with a finite step, which the tier's
// own usability test -- it reads the step only -- let through) is an escape, counted in the
// tier's escape census: the walk re-solves the subproblem, no refinement is counted for it, and
// the proximal centre in the warm data is never stamped from it.
TEST(SqpAnswerSourceSeam, Ssn) {
    SqpOptions o = quiet();
    o.qp_mode = QpMode::kSsn;
    const auto solve = [&](bool broken, ModeLog &log) {
        const SeamReset guard;
        if (broken) {
            arm(Route::kSsn, 3);
        }
        LineModel model(0.0, 0.0);
        const SqpResult r = run_traced(model, o, log);
        EXPECT_EQ(Seam::corrupted, broken ? 1 : 0);
        EXPECT_EQ(model.nonfinite(), 0);
        return r;
    };
    ModeLog hlog;
    const SqpResult healthy = solve(false, hlog);
    ASSERT_EQ(healthy.status, SolveStatus::kOptimal);
    ASSERT_GE(healthy.counters.diagnostics.ssn.ssn_refinements, 1) << "premise: SSN certifies";
    ModeLog log;
    const SqpResult sol = solve(true, log);
    expect_broken_line(log, QpTraceMode::kSsn, QpTraceModeSite::kDispatch, QpTraceOutcome::kRouted);
    EXPECT_EQ(sol.counters.diagnostics.ssn.ssn_escape_singular,
              healthy.counters.diagnostics.ssn.ssn_escape_singular + 1);
    EXPECT_EQ(sol.counters.diagnostics.ssn.ssn_escape_gate_refused,
              healthy.counters.diagnostics.ssn.ssn_escape_gate_refused);
    ASSERT_EQ(sol.status, SolveStatus::kOptimal) << sol.message;
    EXPECT_NEAR(sol.x(0), 1.5, 1e-6);
    EXPECT_TRUE(sol.lambda.allFinite());
    EXPECT_TRUE(detail::SqpWarmAccess::state(sol.sqp_warm_start).prox_center_lambda.allFinite());
}

// THE INTERIOR-POINT TIER: a broken converged exit is the tier's numerical escape (before the
// repair a NaN one threw the engine-invariant logic_error), routed to the walk through the
// certified fallback.
TEST(SqpAnswerSourceSeam, Ipqp) {
    SqpOptions o = quiet();
    o.qp_mode = QpMode::kIpqp;
    for (const int kind : {1, 3}) {
        SCOPED_TRACE(kind_name(kind));
        const SeamReset guard;
        arm(Route::kIpqp, kind);
        LineModel model(0.0, 0.0);
        ModeLog log;
        SqpResult sol;
        ASSERT_NO_THROW(sol = run_traced(model, o, log));
        ASSERT_EQ(Seam::corrupted, 1);
        expect_broken_line(log, QpTraceMode::kIpqp, QpTraceModeSite::kDispatch,
                           QpTraceOutcome::kEscaped);
        EXPECT_EQ(sol.counters.diagnostics.ipqp.ipqp_escape_numerical, 1);
        EXPECT_GE(sol.counters.diagnostics.ipqp.ipqp_to_walk, 1);
        EXPECT_EQ(model.nonfinite(), 0);
        ASSERT_EQ(sol.status, SolveStatus::kOptimal) << sol.message;
        EXPECT_NEAR(sol.x(0), 1.5, 1e-6);
        EXPECT_TRUE(sol.lambda.allFinite());
    }
}

// THE FACE REFINEMENT (the tier-3 EQP the SSN and interior-point tiers hand their face to): a
// broken refined answer is a refused refinement, never an accepted one.
TEST(SqpAnswerSourceSeam, FaceRefinement) {
    SqpOptions o = quiet();
    o.qp_mode = QpMode::kIpqp;
    const SeamReset guard;
    arm(Route::kFace, 1);
    LineModel model(0.0, 0.0);
    ModeLog log;
    const SqpResult sol = run_traced(model, o, log);
    ASSERT_EQ(Seam::corrupted, 1);
    // The first refinement is the interior tier's own (on its face): refused, never accepted.
    EXPECT_EQ(sol.counters.diagnostics.ipqp.ipqp_refine_refused, 1);
    EXPECT_EQ(model.nonfinite(), 0);
    ASSERT_EQ(sol.status, SolveStatus::kOptimal) << sol.message;
    EXPECT_NEAR(sol.x(0), 1.5, 1e-6);
}

// THE CAP RETRY: the walk's capped answer is re-solved at twice the cap; a broken retry answer is
// traced at the retry's own line as the failure it is.
TEST(SqpAnswerSourceSeam, CapRetry) {
    SqpOptions o = quiet();
    o.advanced.qp_iteration_limit_retry = true;
    o.qp.max_iterations = 1;
    {
        const SeamReset guard;
        LineModel model(0.0, 0.0);
        ModeLog hlog;
        const SqpResult healthy = run_traced(model, o, hlog);
        ASSERT_GE(healthy.counters.diagnostics.qp_cap_retries, 1) << "premise: the cap is hit";
    }
    const SeamReset guard;
    arm(Route::kCapRetry, 1);
    LineModel model(0.0, 0.0);
    ModeLog log;
    const SqpResult sol = run_traced(model, o, log);
    ASSERT_EQ(Seam::corrupted, 1);
    expect_broken_line(log, QpTraceMode::kWalk, QpTraceModeSite::kCapRetry,
                       QpTraceOutcome::kEscaped);
    EXPECT_GE(sol.counters.diagnostics.qp_numerical_exits, 1);
    EXPECT_EQ(model.nonfinite(), 0);
    EXPECT_EQ(sol.counters.nonfinite_step_rollbacks, 0);
}

// THE MIXED LIFT: a NaN in an AUXILIARY entry of a lifted walk answer (finding B1) -- the un-lift
// drops that entry, so only a guard in the kernel's lifted dimensions sees it.
TEST(SqpAnswerSourceSeam, MixedLiftAuxiliaryEntry) {
    const SeamReset guard;
    arm(Route::kWalk, 6, /*lifted=*/true);
    test_support::HsProblem p = test_support::make_hs(6);
    ModeLog log;
    const SqpResult sol = run_traced(*p.model, qn(), log);
    ASSERT_EQ(Seam::corrupted, 1);
    expect_broken_line(log, QpTraceMode::kWalk, QpTraceModeSite::kDispatch,
                       QpTraceOutcome::kEscaped);
    EXPECT_GE(sol.counters.diagnostics.qp_numerical_exits, 1);
    ASSERT_EQ(sol.status, SolveStatus::kOptimal) << sol.message;
    EXPECT_NEAR(sol.f, p.f_star, 1e-6);
}

// THE CERTIFIED FALLBACK'S RUNG B: the interior-point tier escapes at its budget, the fallback
// runs the cold walk, and that walk's broken answer is traced at rung B's own line as the
// failure it is.
TEST(SqpAnswerSourceSeam, FallbackRungB) {
    SqpOptions o = quiet();
    o.qp_mode = QpMode::kIpqp;
    o.advanced.ipqp.max_iterations = 1;
    o.advanced.ipqp.hard_max_iterations = 1;
    const SeamReset guard;
    arm(Route::kFallback, 1);
    LineModel model(0.0, 0.0);
    ModeLog log;
    const SqpResult sol = run_traced(model, o, log);
    ASSERT_EQ(Seam::corrupted, 1);
    expect_broken_line(log, QpTraceMode::kWalk, QpTraceModeSite::kFallbackRungB,
                       QpTraceOutcome::kEscaped);
    EXPECT_GE(sol.counters.diagnostics.ipqp_fallback_rung_b +
                  sol.counters.diagnostics.ipqp.ipqp_to_walk,
              1);
    EXPECT_GE(sol.counters.diagnostics.qp_numerical_exits, 1);
    EXPECT_EQ(model.nonfinite(), 0);
}

// AN ELASTIC RUNG under the lift: a NaN in an auxiliary entry of a rung's lifted answer ends the
// ladder as a rung that did not solve (in the exact-Hessian mode the rung's guard already sat
// before every consumer; the lift is where it was blind).
TEST(SqpAnswerSourceSeam, ElasticRungAuxiliaryEntry) {
    const SeamReset guard;
    Seam::pass_walk_qps = 2;
    Seam::fail_walk_qps = 1; // an E2 termination at an infeasible iterate: the ladder opens
    arm(Route::kElastic, 6, /*lifted=*/true);
    test_support::HsProblem p = test_support::make_hs(6);
    SqpOptions o = qn();
    o.advanced.qp_failure_step = false;
    ModeLog log;
    const SqpResult sol = run_traced(*p.model, o, log);
    ASSERT_EQ(Seam::forced, 1);
    ASSERT_EQ(Seam::corrupted, 1);
    expect_broken_line(log, QpTraceMode::kWalk, QpTraceModeSite::kElasticRung,
                       QpTraceOutcome::kEscaped);
    bool seen = false;
    for (const auto &row : sol.history) {
        if (row.diagnostics.sqp && row.diagnostics.sqp->ladder) {
            seen = true;
            EXPECT_EQ(row.diagnostics.sqp->ladder->rung_status, QpStatus::kNumericalError);
        }
    }
    EXPECT_TRUE(seen);
}

// THE SECOND-ORDER CORRECTION under the lift: a NaN in an auxiliary entry of the correction's
// lifted answer is a failed re-solve (as for the rung, the exact mode's guard was already ahead
// of every consumer).
TEST(SqpAnswerSourceSeam, SecondOrderCorrectionAuxiliaryEntry) {
    SqpOptions o = qn();
    o.advanced.second_order_correction = true;
    const SeamReset guard;
    arm(Route::kSoc, 6, /*lifted=*/true);
    test_support::HsProblem p = test_support::make_hs(26);
    ModeLog log;
    const SqpResult sol = run_traced(*p.model, o, log);
    ASSERT_EQ(Seam::corrupted, 1);
    expect_broken_line(log, QpTraceMode::kWalk, QpTraceModeSite::kSocResolve,
                       QpTraceOutcome::kEscaped);
    EXPECT_GE(sol.counters.diagnostics.soc_qp_infeasible, 1);
}

// THE RESTORATION SUB-DRIVER: its walk answers enter through the same source guard; a broken one
// is traced (the sub-driver writes to the parent's sink) as the failure it is.
TEST(SqpAnswerSourceSeam, Restoration) {
    const SeamReset guard;
    arm(Route::kWalk, 1);
    Seam::source_in_restoration = true;
    RunawayValleyModel model;
    SqpOptions o = quiet();
    o.trust_region_initial = 8.0;
    o.common.max_iterations = 200;
    ModeLog log;
    const SqpResult sol = run_traced(model, o, log);
    ASSERT_GE(sol.counters.restoration_entries, 1) << "premise: the phase runs";
    ASSERT_EQ(Seam::corrupted, 1);
    expect_broken_line(log, QpTraceMode::kWalk, QpTraceModeSite::kDispatch,
                       QpTraceOutcome::kEscaped);
    EXPECT_EQ(model.nonfinite(), 0);
}

// ---------------------------------------------------------------------------------------------
// THE ANSWER GUARD, REPAIR ROUND 2 (v0.2.1). A refused answer leaves the state a failed solve
// leaves, everywhere: every returned block is checked for its size (the bound prices and the
// activity too), the walk's border cache is invalidated, the interior-point tier's escape is
// traced as it is counted, and each source guard -- the lifted face, SSN and interior-point
// guards inside the quasi-Newton bridge, the tier-solved elastic rung's -- is exercised on its
// own. Each test fails with its guard removed (docs/testing.md, the sixth seam).
// ---------------------------------------------------------------------------------------------
namespace {

// The qp.mode lines and the ipqp.escape lines of a solve.
struct EscapeLog : ModeLog {
    std::vector<IpqpTraceEscapeReason> escapes;
    void on_ipqp_escape(const IpqpEscapeTraceEvent &e) override { escapes.push_back(e.reason); }
    Index count(IpqpTraceEscapeReason r) const {
        return static_cast<Index>(std::count(escapes.begin(), escapes.end(), r));
    }
};

// Bitwise agreement of two readings, NaN included.
bool same(double a, double b) { return (std::isnan(a) && std::isnan(b)) || a == b; }

SqpResult run_logged(const NlpModel &model, const SqpOptions &o, EscapeLog &log) {
    SqpSolver driver(o);
    driver.attach_trace(&log);
    return driver.solve(hven::detail::problem_ref(model), model.start_point());
}

// ---- Whole-state comparison of two solves (every row, the answer, every counter, the warm data)
// ----

// Equality of two readings: doubles bitwise with NaN equal to NaN, optionals by presence then
// value, anything else by ==.
template <class T> bool eq(const T &a, const T &b) { return a == b; }
bool eq(double a, double b) { return same(a, b); }
template <class T> bool eq(const std::optional<T> &a, const std::optional<T> &b) {
    return a.has_value() == b.has_value() && (!a || eq(*a, *b));
}
bool eq(const Vec &a, const Vec &b) {
    if (a.size() != b.size()) {
        return false;
    }
    for (Index i = 0; i < a.size(); ++i) {
        if (!same(a(i), b(i))) {
            return false;
        }
    }
    return true;
}

// Names of every SqpCounters field (the three tables, and the experimental block) that differs.
std::vector<std::string> differing_counters(const SqpCounters &a, const SqpCounters &b) {
    std::vector<std::string> out;
#define HVEN_CMP(f, absent, doc)                                                                   \
    if (!eq(a.f, b.f))                                                                             \
        out.emplace_back(#f);
    HVEN_SQP_COUNTERS_FIELDS(HVEN_CMP)
#undef HVEN_CMP
#define HVEN_CMP(f, absent, doc)                                                                   \
    if (!eq(a.diagnostics.f, b.diagnostics.f))                                                     \
        out.emplace_back("diagnostics." #f);
    HVEN_SQP_DIAGNOSTIC_COUNTERS_FIELDS(HVEN_CMP)
#undef HVEN_CMP
#define HVEN_CMP(f, absent, doc)                                                                   \
    if (!eq(a.diagnostics.ssn.f, b.diagnostics.ssn.f))                                             \
        out.emplace_back("ssn." #f);
    HVEN_SSN_COUNTERS_FIELDS(HVEN_CMP)
#undef HVEN_CMP
#define HVEN_CMP(f, absent, doc)                                                                   \
    if (!eq(a.diagnostics.ipqp.f, b.diagnostics.ipqp.f))                                           \
        out.emplace_back("ipqp." #f);
    HVEN_IPQP_COUNTERS_FIELDS(HVEN_CMP)
#undef HVEN_CMP
#define HVEN_CMP(f, absent, doc)                                                                   \
    if (!eq(a.diagnostics.terminal_certificate.f, b.diagnostics.terminal_certificate.f))           \
        out.emplace_back("terminal_certificate." #f);
    HVEN_TERMINAL_CERTIFICATE_COUNTERS_FIELDS(HVEN_CMP)
#undef HVEN_CMP
    if (!(a.diagnostics.experimental == b.diagnostics.experimental)) {
        out.emplace_back("experimental");
    }
    return out;
}

void expect_same_rows(const SqpResult &a, const SqpResult &b) {
    ASSERT_EQ(a.history.size(), b.history.size());
    for (std::size_t k = 1; k < a.history.size(); ++k) {
        SCOPED_TRACE(k);
        const IterationRecord &ra = a.history[k];
        const IterationRecord &rb = b.history[k];
        EXPECT_EQ(ra.iteration, rb.iteration);
        EXPECT_EQ(ra.recovering, rb.recovering);
        EXPECT_EQ(ra.tier, rb.tier);
        EXPECT_TRUE(eq(ra.f, rb.f));
        EXPECT_TRUE(eq(ra.f_recovery, rb.f_recovery));
        EXPECT_TRUE(eq(ra.stationarity_caller, rb.stationarity_caller));
        EXPECT_TRUE(eq(ra.feasibility_caller, rb.feasibility_caller));
        EXPECT_TRUE(eq(ra.complementarity_caller, rb.complementarity_caller));
        EXPECT_TRUE(eq(ra.stationarity, rb.stationarity));
        EXPECT_TRUE(eq(ra.feasibility, rb.feasibility));
        EXPECT_TRUE(eq(ra.complementarity, rb.complementarity));
        EXPECT_TRUE(eq(ra.step_norm, rb.step_norm));
        EXPECT_EQ(ra.accepted, rb.accepted);
        EXPECT_EQ(ra.soc, rb.soc);
        EXPECT_EQ(ra.watchdog, rb.watchdog);
        EXPECT_EQ(ra.rolled_back, rb.rolled_back);
        EXPECT_EQ(ra.factorizations, rb.factorizations);
        ASSERT_EQ(ra.sqp.has_value(), rb.sqp.has_value());
        if (ra.sqp) {
            const SqpIterationInfo &ia = *ra.sqp;
            const SqpIterationInfo &ib = *rb.sqp;
            EXPECT_EQ(ia.depth, ib.depth);
            EXPECT_TRUE(eq(ia.trust_radius, ib.trust_radius));
            EXPECT_TRUE(eq(ia.violation_l1, ib.violation_l1));
            EXPECT_TRUE(eq(ia.regularization_dual, ib.regularization_dual));
            EXPECT_EQ(ia.qp_solved, ib.qp_solved);
            EXPECT_EQ(ia.qp_status, ib.qp_status);
            EXPECT_EQ(ia.qp_inexact_reason, ib.qp_inexact_reason);
            EXPECT_EQ(ia.qp_inexact_disposition, ib.qp_inexact_disposition);
            EXPECT_EQ(ia.qp_minor_iterations, ib.qp_minor_iterations);
            EXPECT_EQ(ia.active_set_size, ib.active_set_size);
            EXPECT_EQ(ia.verdict, ib.verdict);
            EXPECT_EQ(ia.elastic, ib.elastic);
            EXPECT_EQ(ia.trust_region_binding, ib.trust_region_binding);
            EXPECT_EQ(ia.step_limit_binding, ib.step_limit_binding);
            EXPECT_EQ(ia.qp_second_order, ib.qp_second_order);
        }
        ASSERT_EQ(ra.diagnostics.sqp.has_value(), rb.diagnostics.sqp.has_value());
        if (ra.diagnostics.sqp) {
            const SqpIterationDiagnostics &da = *ra.diagnostics.sqp;
            const SqpIterationDiagnostics &db = *rb.diagnostics.sqp;
            EXPECT_EQ(da.mode, db.mode);
            EXPECT_EQ(da.qp_factorizations, db.qp_factorizations);
            EXPECT_EQ(da.elastic_clamped, db.elastic_clamped);
            EXPECT_EQ(da.restoration_seed_used, db.restoration_seed_used);
            EXPECT_TRUE(eq(da.ipqp_least_infeasible_primal, db.ipqp_least_infeasible_primal));
            EXPECT_EQ(da.ipqp_farkas_corroborated, db.ipqp_farkas_corroborated);
            EXPECT_EQ(da.active_set_delta, db.active_set_delta);
            EXPECT_EQ(da.weak_active_rows, db.weak_active_rows);
            EXPECT_EQ(da.near_active_rows, db.near_active_rows);
            EXPECT_EQ(da.active_rows, db.active_rows);
            EXPECT_EQ(da.active_lower_sides, db.active_lower_sides);
            EXPECT_EQ(da.active_upper_sides, db.active_upper_sides);
            EXPECT_TRUE(eq(da.switching_ratio, db.switching_ratio));
            EXPECT_EQ(da.ladder.has_value(), db.ladder.has_value());
            EXPECT_TRUE(eq(da.predicted_decrease, db.predicted_decrease));
            EXPECT_TRUE(eq(da.f_trial, db.f_trial));
            EXPECT_TRUE(eq(da.h_trial, db.h_trial));
            EXPECT_TRUE(eq(da.soc_f, db.soc_f));
            EXPECT_TRUE(eq(da.soc_h, db.soc_h));
            EXPECT_TRUE(eq(da.h_lin, db.h_lin));
            EXPECT_EQ(da.qp_minor_iterations_total, db.qp_minor_iterations_total);
            EXPECT_EQ(da.qp_factorizations_total, db.qp_factorizations_total);
        }
    }
}

void expect_same_answer(const SqpResult &a, const SqpResult &b) {
    EXPECT_EQ(a.status, b.status);
    EXPECT_EQ(a.stop_reason, b.stop_reason);
    EXPECT_EQ(a.message, b.message);
    EXPECT_EQ(a.returned_best_iterate, b.returned_best_iterate);
    EXPECT_EQ(a.returned_pre_restoration_point, b.returned_pre_restoration_point);
    EXPECT_EQ(a.infeasibility_certified, b.infeasibility_certified);
    EXPECT_TRUE(eq(a.x, b.x));
    EXPECT_TRUE(eq(a.lambda, b.lambda));
    EXPECT_TRUE(eq(a.z, b.z));
    EXPECT_TRUE(eq(a.g, b.g));
    EXPECT_TRUE(eq(a.f, b.f));
    EXPECT_TRUE(eq(a.stationarity, b.stationarity));
    EXPECT_TRUE(eq(a.feasibility, b.feasibility));
    EXPECT_TRUE(eq(a.complementarity, b.complementarity));
    EXPECT_EQ(a.iterations, b.iterations);
    EXPECT_EQ(a.work.objective_evals, b.work.objective_evals);
    EXPECT_EQ(a.work.gradient_evals, b.work.gradient_evals);
    EXPECT_EQ(a.work.constraint_evals, b.work.constraint_evals);
    EXPECT_EQ(a.work.jacobian_evals, b.work.jacobian_evals);
    EXPECT_EQ(a.work.hessian_evals, b.work.hessian_evals);
    EXPECT_EQ(a.work.factorizations, b.work.factorizations);
    EXPECT_TRUE(eq(a.convergence.stationarity, b.convergence.stationarity));
    EXPECT_TRUE(eq(a.convergence.feasibility, b.convergence.feasibility));
    EXPECT_TRUE(eq(a.convergence.complementarity, b.convergence.complementarity));
    EXPECT_TRUE(eq(a.convergence.kkt_residual, b.convergence.kkt_residual));
}

void expect_same_warm_state(const SqpResult &a, const SqpResult &b) {
    const detail::SqpWarmState &wa = detail::SqpWarmAccess::state(a.sqp_warm_start);
    const detail::SqpWarmState &wb = detail::SqpWarmAccess::state(b.sqp_warm_start);
    EXPECT_TRUE(eq(wa.x, wb.x));
    EXPECT_TRUE(eq(wa.lambda_e, wb.lambda_e));
    EXPECT_TRUE(eq(wa.lambda_i, wb.lambda_i));
    EXPECT_TRUE(eq(wa.z, wb.z));
    EXPECT_EQ(wa.ineq_active, wb.ineq_active);
    EXPECT_EQ(wa.bound_active, wb.bound_active);
    EXPECT_EQ(wa.qp_working_set.bound_state(), wb.qp_working_set.bound_state());
    EXPECT_EQ(wa.qp_working_set.active_ineq(), wb.qp_working_set.active_ineq());
    EXPECT_TRUE(eq(wa.funnel_width, wb.funnel_width));
    EXPECT_TRUE(eq(wa.tr_radius, wb.tr_radius));
    EXPECT_TRUE(eq(wa.primal_delta, wb.primal_delta));
    EXPECT_TRUE(eq(wa.dual_mu, wb.dual_mu));
    EXPECT_EQ(wa.structure_hash, wb.structure_hash);
    EXPECT_EQ(wa.hot == nullptr, wb.hot == nullptr);
    EXPECT_TRUE(eq(wa.prox_center_x, wb.prox_center_x));
    EXPECT_TRUE(eq(wa.prox_center_lambda, wb.prox_center_lambda));
    EXPECT_TRUE(eq(wa.prox_sigma, wb.prox_sigma));
    EXPECT_EQ(wa.has_prox_center, wb.has_prox_center);
    EXPECT_EQ(wa.valid, wb.valid);
    EXPECT_TRUE(eq(wa.column_factors, wb.column_factors));
}

} // namespace

// MISSIZED OR NON-FINITE BOUND PRICES, MISSIZED ACTIVITY (finding 1): a walk answer whose z is
// one entry too long or holds a NaN, or whose bound activity is one entry short, is the failed
// subproblem a broken step is -- traced as one at the walk's own line -- and the solve still
// reaches the optimum from the failed walk's usable iterate.
TEST(SqpAnswerSourceSeam, WrongSizedOrNonFiniteBoundPricesAndActivity) {
    for (const int kind : {7, 8, 9}) {
        SCOPED_TRACE(kind_name(kind));
        const SeamReset guard;
        arm(Route::kWalk, kind);
        LineModel model(0.0, 2.0);
        ModeLog log;
        const SqpResult sol = run_traced(model, quiet(), log);
        ASSERT_EQ(Seam::corrupted, 1);
        expect_broken_line(log, QpTraceMode::kWalk, QpTraceModeSite::kDispatch,
                           QpTraceOutcome::kEscaped);
        EXPECT_EQ(first_qp_status(sol), QpStatus::kNumericalError);
        EXPECT_GE(sol.counters.diagnostics.qp_numerical_exits, 1);
        ASSERT_EQ(sol.status, SolveStatus::kOptimal) << sol.message;
        EXPECT_NEAR(sol.x(0), 1.5, 1e-6);
    }
}

// THE WALK'S HOT STATE (finding 2): a refused walk answer leaves the walk's border cache as the
// walk's own failed exit leaves it -- not reusable -- so the warm data the solve hands back
// carries no hot handle built on the refused answer. A NaN step at a feasible start ends the
// solve right there, so the handle exported is the refused solve's.
TEST(SqpAnswerSourceSeam, ARefusedWalkAnswerLeavesNoHotHandle) {
    {
        const SeamReset guard;
        LineModel model(0.0, 2.0);
        const SqpResult healthy = run(model, quiet());
        ASSERT_EQ(healthy.status, SolveStatus::kOptimal);
        ASSERT_NE(detail::SqpWarmAccess::state(healthy.sqp_warm_start).hot, nullptr)
            << "premise: a solved walk exports a hot handle";
    }
    const SeamReset guard;
    arm(Route::kWalk, 1);
    LineModel model(0.0, 2.0);
    const SqpResult sol = run(model, quiet());
    ASSERT_EQ(Seam::corrupted, 1);
    ASSERT_EQ(sol.status, SolveStatus::kNumericalError) << sol.message;
    EXPECT_EQ(detail::SqpWarmAccess::state(sol.sqp_warm_start).hot, nullptr)
        << "the refused answer's factorization was exported as reusable";
}

// THE SAME STATE AS A FAILED SOLVE (item 5): one solve whose first walk answer is refused by the
// source guard (a NaN equality multiplier, with a certified export reported at a bound), and one
// whose first walk answer is ended by the seam's stand-in for the walk's own N3 exit
// (SqpLadderSeam::fail_walk_qps: kNumericalError, multipliers cleared, the iterate kept, the
// border cache invalidated). From there on the two solves are the same solve: EVERY later row
// (all its fields, the sqp info and diagnostics), the whole answer, EVERY counter in the three
// counter tables and the experimental block, and every field of the warm data. No difference is
// legitimate: the guard charges no counter of its own on the walk route.
// The answer's `ineq_active` and `tr_active` are the one thing NOT compared here: the driver reads
// them only from an answer it accepts as a step, so after a refusal nothing observable at this
// level depends on them; they are held by `QpAnswerGuard.ARefusedWalkAnswerIsTheWalksFailedExit
// InTheAnswerAndTheEngine` (tests/sqp), which fails when a refusal alters either.
TEST(SqpAnswerSourceSeam, ARefusedAnswerLeavesWhatAFailedSolveLeaves) {
    const auto solve = [](bool refused) {
        const SeamReset guard;
        if (refused) {
            arm(Route::kWalk, 3);
            Seam::source_with_export = true;
        } else {
            Seam::fail_walk_qps = 1;
            Seam::as_e2_termination = false;
        }
        LineModel model(0.0, 0.0);
        const SqpResult r = run(model, quiet());
        EXPECT_EQ(refused ? Seam::corrupted : Seam::forced, 1);
        return r;
    };
    const SqpResult a = solve(true);
    const SqpResult b = solve(false);
    ASSERT_EQ(first_qp_status(a), QpStatus::kNumericalError);
    ASSERT_EQ(first_qp_status(b), QpStatus::kNumericalError);
    // No counter is allowed to differ: the refusal (a guard that charges no counter of its own on
    // the walk route) and the forced failure leave the same census, in all three counter tables and
    // the experimental block. Were one legitimately different, it would be named here.
    EXPECT_EQ(differing_counters(a.counters, b.counters), std::vector<std::string>{});
    expect_same_rows(a, b);
    expect_same_answer(a, b);
    expect_same_warm_state(a, b);
}

// THE LIFTED FACE GUARD (qn_lift_bridge.cpp, refine_on_face): a NaN in an auxiliary entry of a
// lifted face refinement -- dropped by the un-lift, so only the guard in the lifted dimensions
// sees it -- is a refused refinement, never an accepted one.
TEST(SqpAnswerSourceSeam, MixedLiftFaceRefinement) {
    SqpOptions o = qn();
    o.qp_mode = QpMode::kIpqp;
    const auto solve = [&](bool broken) {
        const SeamReset guard;
        if (broken) {
            arm(Route::kFace, 6, /*lifted=*/true);
        }
        test_support::HsProblem p = test_support::make_hs(6);
        ModeLog log;
        SqpResult r = run_traced(*p.model, o, log);
        EXPECT_EQ(Seam::corrupted, broken ? 1 : 0);
        return r;
    };
    const SqpResult healthy = solve(false);
    ASSERT_GE(healthy.counters.diagnostics.ipqp.ipqp_refine_accepted, 1)
        << "premise: the tier's face is refined";
    const SqpResult sol = solve(true);
    EXPECT_EQ(sol.counters.diagnostics.ipqp.ipqp_refine_refused,
              healthy.counters.diagnostics.ipqp.ipqp_refine_refused + 1);
}

// THE LIFTED SSN GUARD (qn_lift_bridge.cpp, SsnEngine): a NaN in an auxiliary entry of a lifted
// certifying SSN exit is the tier's singular escape, counted in its census.
TEST(SqpAnswerSourceSeam, MixedLiftSsn) {
    SqpOptions o = qn();
    o.qp_mode = QpMode::kSsn;
    const auto solve = [&](bool broken) {
        const SeamReset guard;
        if (broken) {
            arm(Route::kSsn, 6, /*lifted=*/true);
        }
        test_support::HsProblem p = test_support::make_hs(6);
        ModeLog log;
        SqpResult r = run_traced(*p.model, o, log);
        EXPECT_EQ(Seam::corrupted, broken ? 1 : 0);
        return r;
    };
    const SqpResult healthy = solve(false);
    ASSERT_GE(healthy.counters.diagnostics.ssn.ssn_refinements, 1) << "premise: SSN certifies";
    const SqpResult sol = solve(true);
    EXPECT_EQ(sol.counters.diagnostics.ssn.ssn_escape_singular,
              healthy.counters.diagnostics.ssn.ssn_escape_singular + 1);
}

// THE LIFTED INTERIOR-POINT GUARD (qn_lift_bridge.cpp, IpqpEngine): a NaN in an auxiliary entry
// of a lifted converged exit is the tier's numerical escape, counted and traced once.
TEST(SqpAnswerSourceSeam, MixedLiftIpqp) {
    SqpOptions o = qn();
    o.qp_mode = QpMode::kIpqp;
    const auto solve = [&](bool broken, EscapeLog &log) {
        const SeamReset guard;
        if (broken) {
            arm(Route::kIpqp, 6, /*lifted=*/true);
        }
        test_support::HsProblem p = test_support::make_hs(6);
        SqpResult r = run_logged(*p.model, o, log);
        EXPECT_EQ(Seam::corrupted, broken ? 1 : 0);
        return r;
    };
    EscapeLog hlog;
    const SqpResult healthy = solve(false, hlog);
    EscapeLog log;
    const SqpResult sol = solve(true, log);
    EXPECT_EQ(sol.counters.diagnostics.ipqp.ipqp_escape_numerical,
              healthy.counters.diagnostics.ipqp.ipqp_escape_numerical + 1);
    EXPECT_EQ(log.count(IpqpTraceEscapeReason::kNumerical),
              sol.counters.diagnostics.ipqp.ipqp_escape_numerical);
    EXPECT_EQ(static_cast<Index>(log.escapes.size()), sol.counters.diagnostics.ipqp.ipqp_escapes);
}

// THE INTERIOR-POINT ESCAPE IS TRACED AS IT IS COUNTED (finding 3): a refused clean exit is one
// numerical escape in the census AND one `ipqp.escape` line of reason `numerical` -- the
// stream's escape lines equal the census (trace-schema-v0 section 4.10).
TEST(SqpAnswerSourceSeam, IpqpRefusalIsTracedAsItIsCounted) {
    SqpOptions o = quiet();
    o.qp_mode = QpMode::kIpqp;
    for (const int kind : {3, 7}) {
        SCOPED_TRACE(kind_name(kind));
        const SeamReset guard;
        arm(Route::kIpqp, kind);
        LineModel model(0.0, 0.0);
        EscapeLog log;
        const SqpResult sol = run_logged(model, o, log);
        ASSERT_EQ(Seam::corrupted, 1);
        EXPECT_EQ(sol.counters.diagnostics.ipqp.ipqp_escape_numerical, 1);
        EXPECT_EQ(log.count(IpqpTraceEscapeReason::kNumerical), 1);
        EXPECT_EQ(static_cast<Index>(log.escapes.size()),
                  sol.counters.diagnostics.ipqp.ipqp_escapes);
        ASSERT_EQ(sol.status, SolveStatus::kOptimal) << sol.message;
    }
}

// THE TIER-SOLVED ELASTIC RUNG (solve_elastic_rung_on_tier): a converged rung exit whose bound
// prices are one entry too long -- finite, so the tier's own usability test passes it -- is the
// tier's failed rung: it reads kIterationLimit, the status an unusable tier exit has on this
// ladder, not the kNumericalError of an answer the driver's last defence took back.
TEST(SqpAnswerSourceSeam, TierSolvedElasticRung) {
    const SeamReset guard;
    Seam::pass_walk_qps = 2;
    Seam::fail_walk_qps = 1; // an E2 termination at an infeasible iterate: the ladder opens
    arm(Route::kElastic, 7);
    test_support::HsProblem p = test_support::make_hs(6);
    SqpOptions o = quiet();
    o.advanced.qp_failure_step = false;
    o.advanced.elastic_rung_engine = SqpElasticRungEngine::kTier;
    ModeLog log;
    const SqpResult sol = run_traced(*p.model, o, log);
    ASSERT_EQ(Seam::forced, 1);
    ASSERT_EQ(Seam::corrupted, 1);
    bool seen = false;
    for (const auto &row : sol.history) {
        if (row.diagnostics.sqp && row.diagnostics.sqp->ladder) {
            seen = true;
            EXPECT_EQ(row.diagnostics.sqp->ladder->rung_status, QpStatus::kIterationLimit);
        }
    }
    EXPECT_TRUE(seen);
}

} // namespace hven

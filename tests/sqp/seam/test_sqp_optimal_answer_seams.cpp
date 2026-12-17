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

#include <cmath>
#include <limits>
#include <optional>

#include <gtest/gtest.h>

#include <hven/detail/model/problem_access.h>
#include <hven/detail/sqp/ladder_testing.h>
#include <hven/detail/sqp/sqp_solver_impl.h>
#include <hven/sqp/sqp_solver_types.h>

using namespace hven::detail;

namespace hven {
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

SqpOptions quiet() {
    SqpOptions o;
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

} // namespace hven

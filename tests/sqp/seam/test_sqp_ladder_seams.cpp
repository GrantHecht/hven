// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// test_sqp_ladder_seams.cpp — the failure-ladder driver fixtures through the
// HVEN_TESTING ladder seam (hven/detail/sqp/ladder_testing.h; docs/testing.md,
// the sixth seam). Compiled only into hven_sqp_seam_tests.
//
//   L1  DALLASM's shape: restoration succeeds, the next QP at the feasible point
//       fails, the radius reaches the floor and the once-per-solve cap refuses the
//       second request -- spelled kNumericalError, never kInfeasible, at h <= feas_tol.
//   L3  READING6's shape: a QP ended by an E2 termination at h > feas_tol opens the
//       elastic tier; at a feasible iterate the shrink ladder stays (the DALLASM
//       major-1 guard); a plain kNumericalError keeps the shrink ladder; the guard's
//       h reads the box.
//   SDL-4 a certificate bound-half refusal is routed as an E2 termination, and to the elastic
//       tier at any h when its iterate is past the shrink ladder's box tolerance.
//   CERT-1 a restoration that converges where every row is inside
//       feas_tol but their l1 sum is not certifies nothing (BRITGAS's shape); it now
//       resumes, the resume test reading the convergence test's inf-norm.
//   WC an elastic rung returned kOptimal OFF its rows at s = 0 -- what the
//       uncapped footprint excuse produced -- is not `closed` (the rung-residual bound),
//       and a zero elastic step at h > feas_tol that a report DID call usable is
//       exhaustion, not an unjudged accept: both route to restoration.

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <limits>
#include <string>
#include <utility>
#include <vector>

#include <Eigen/Dense>
#include <fmt/format.h>
#include <gtest/gtest.h>

#include <hven/core/errors.h>
#include <hven/detail/model/problem_access.h>
#include <hven/detail/solver/result_access.h>
#include <hven/detail/sqp/ladder_testing.h>
#include <hven/detail/sqp/sqp_solver_impl.h>
#include <hven/experimental/options.h>
#include <hven/sqp/sqp_solver_types.h>
#include <hven/trace/trace.h>

#include "qp/support/qp_as_nlp_model.h"
#include "sqp/support/unproved_infeasibility.h"

using namespace hven::detail;

namespace hven {
namespace {

using test_support::QpAsNlpModel;
using Seam = detail::testing::SqpLadderSeam;

struct SeamReset {
    SeamReset() { Seam::reset(); }
    ~SeamReset() { Seam::reset(); }
};

// test_sqp_restoration.cpp's RunawayValleyModel (SecondRequestIsCappedAndReported):
// restoration is entered once and RESUMES at a feasible point.
class RunawayValleyModel : public NlpModel {
  public:
    Index n() const override { return 2; }
    Index me() const override { return 1; }
    Index mi() const override { return 0; }
    double eval_f(const Vec &x) const override {
        return -10.0 * x(1) - 0.01 * x(0) + 0.0005 * (x(0) * x(0) + x(1) * x(1));
    }
    Vec eval_grad(const Vec &x) const override {
        Vec g(2);
        g << 0.001 * x(0) - 0.01, 0.001 * x(1) - 10.0;
        return g;
    }
    Vec eval_ce(const Vec &x) const override {
        Vec c(1);
        c << x(1) + 1000.0 * x(0) * x(0);
        return c;
    }
    Vec eval_ci(const Vec &) const override { return Vec(0); }
    SpMatRM eval_hess(const Vec &, double obj_scale, const Vec &lambda_e,
                      const Vec &) const override {
        SpMatRM h(2, 2);
        h.insert(0, 0) = obj_scale * 0.001 + lambda_e(0) * 2000.0;
        h.insert(1, 1) = obj_scale * 0.001;
        h.makeCompressed();
        return h;
    }
    Eigen::SparseMatrix<double, Eigen::RowMajor> eval_jac_e(const Vec &x) const override {
        Eigen::SparseMatrix<double, Eigen::RowMajor> j(1, 2);
        j.insert(0, 0) = 2000.0 * x(0);
        j.insert(0, 1) = 1.0;
        j.makeCompressed();
        return j;
    }
    Eigen::SparseMatrix<double, Eigen::RowMajor> eval_jac_i(const Vec &) const override {
        return Eigen::SparseMatrix<double, Eigen::RowMajor>(0, 2);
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

// min 1/2 |x|^2 - x0  s.t.  x0 + x1 = 2,  -10 <= x <= 10.  Optimum (1.5, 0.5).
QpAsNlpModel line_model(const Vec &x0) {
    QpProblem qp;
    qp.H = SpMatRM(2, 2);
    qp.H.insert(0, 0) = 1.0;
    qp.H.insert(1, 1) = 1.0;
    qp.g = Vec(2);
    qp.g << -1.0, 0.0;
    Eigen::MatrixXd A(1, 2);
    A << 1.0, 1.0;
    qp.Ae = A.sparseView();
    qp.be = Vec::Constant(1, 2.0);
    qp.Ai = SpMatRM(0, 2);
    qp.bi = Vec(0);
    qp.lower = Vec::Constant(2, -10.0);
    qp.upper = Vec::Constant(2, 10.0);
    return QpAsNlpModel(std::move(qp), x0);
}

Vec vec2(double a, double b) {
    Vec v(2);
    v << a, b;
    return v;
}

SqpOptions quiet() {
    SqpOptions o;
    o.common.verbosity = hven::Verbosity::kSilent;
    // THE SEAM'S FORCED FAILURE KEEPS THE OPTIMAL STEP in `qs.x` -- a failure no
    // real walk hands back -- so the failed-subproblem step would simply
    // take it. These fixtures pin the ladder's ROUTING of a failure: it is off here.
    o.advanced.qp_failure_step = false;
    // These fixtures pin every row read against a counted query; the column rule's
    // start-point Jacobian probe (default kAuto) is a counted query
    // that reads no row value, and is pinned in test_column_scaling.cpp.
    o.column_scaling = SqpColumnScaling::kOff;
    return o;
}

void expect_line_optimum(const SqpResult &r) {
    ASSERT_EQ(r.status, SolveStatus::kOptimal);
    EXPECT_NEAR(r.x(0), 1.5, 1e-6);
    EXPECT_NEAR(r.x(1), 0.5, 1e-6);
}

} // namespace

// L1: the DALLASM shape (E2-D3 Q3). Restoration resumes at a feasible point; every QP
// after it fails; the shrink ladder reaches the radius floor; the cap refuses the
// second request. Before the ladder round that refusal was spelled kInfeasible.
TEST(SqpLadderSeam, L1ARefusedRequestAtAFeasiblePointIsNeverInfeasible) {
    const SeamReset guard;
    Seam::fail_walk_qps = 1000;
    Seam::only_after_resume = true;
    RunawayValleyModel model;
    SqpOptions o = quiet();
    o.trust_region_initial = 8.0; // SecondRequestIsCappedAndReported's options
    o.common.max_iterations = 200;
    o.advanced.max_consecutive_qp_failures = 1000; // the shrink ladder runs to the floor
    SqpSolver driver(o);
    const SqpResult sol = driver.solve(hven::detail::problem_ref(model), (model).start_point());

    // The premise: one restoration, serviced, resumed inside feas_tol; then failures.
    ASSERT_EQ(sol.counters.restoration_entries, 1);
    ASSERT_EQ(sol.counters.diagnostics.restoration_sub_status, RestorationSubStatus::kOptimal);
    ASSERT_LE(sol.counters.diagnostics.restoration_h_out, o.common.feasibility_tol);
    ASSERT_LE(sol.counters.diagnostics.restoration_feas_out, o.common.feasibility_tol)
        << "the resume decision's reading";
    ASSERT_GE(Seam::forced, 1);
    // The refused second request: an honest failure, no claim about the model.
    EXPECT_EQ(sol.status, SolveStatus::kNumericalError);
    EXPECT_FALSE(sol.infeasibility_certified);
    // ...at a point inside feas_tol, which is what made kInfeasible false.
    EXPECT_LE(std::abs(model.eval_ce(sol.x)(0)), o.common.feasibility_tol);
    // The F4 guard held: at the feasible iterate the failures took the shrink ladder.
    EXPECT_GE(sol.counters.qp_failures_routed, 1);
}

// G2 (the feasible-start exit): every walk QP fails, at a FEASIBLE start (h = 0), as a plain
// numerical error (no E2 stamp, so no elastic tier). The shrink ladder runs to the radius floor --
// and there, with nothing to restore, the solve ends with the subproblem failure at the start point
// instead of entering restoration (which resumed at once and handed the same QP back, until the
// entry rule refused: MESH/SPANHYD/MSS1's loop).
TEST(SqpLadderSeam, G2ASolverFailureAtAFeasiblePointIsNoRestorationRequest) {
    const SeamReset guard;
    Seam::fail_walk_qps = 1000;
    Seam::as_e2_termination = false;
    QpAsNlpModel model = line_model(vec2(0.0, 2.0));
    SqpOptions o = quiet();
    o.advanced.max_consecutive_qp_failures = 1000; // the shrink ladder runs to the floor
    SqpSolver driver(o);
    const SqpResult sol = driver.solve(hven::detail::problem_ref(model), (model).start_point());

    ASSERT_GE(Seam::forced, 2);
    EXPECT_EQ(sol.counters.restoration_entries, 0);
    EXPECT_EQ(sol.counters.elastic_activations, 0);
    EXPECT_EQ(sol.status, SolveStatus::kNumericalError) << sol.message;
    EXPECT_EQ(sol.stop_reason, StopReason::kSubproblemFailure);
    EXPECT_FALSE(sol.infeasibility_certified);
    EXPECT_NEAR(sol.x(0), 0.0, 1e-12);
    EXPECT_NEAR(sol.x(1), 2.0, 1e-12);
}

// L3: the READING6 shape (E2-D1 Q1). QP 0 at h = 2 ends kNumericalError through an
// E2 termination: the elastic tier opens, and the solve reaches the optimum.
TEST(SqpLadderSeam, L3AnE2TerminationAtAnInfeasibleIterateOpensTheElasticTier) {
    const SeamReset guard;
    Seam::fail_walk_qps = 1;
    QpAsNlpModel model = line_model(vec2(0.0, 0.0));
    SqpSolver driver(quiet());
    const SqpResult sol = driver.solve(hven::detail::problem_ref(model), (model).start_point());

    EXPECT_EQ(Seam::forced, 1);
    EXPECT_GE(sol.counters.elastic_activations, 1);
    EXPECT_EQ(sol.counters.qp_failures_routed, 0);
    ASSERT_GE(sol.history.size(), 2u); // 12b-2: the first attempt is on record 1
    EXPECT_TRUE(sol.history[1].sqp->elastic.value_or(false));
    expect_line_optimum(sol);
}

// L3's control: the same failure WITHOUT an E2 counter keeps the shrink ladder. The
// radius starts at 10 so the halved QP is still feasible and nothing else goes elastic.
TEST(SqpLadderSeam, L3APlainNumericalErrorKeepsTheShrinkLadder) {
    const SeamReset guard;
    Seam::fail_walk_qps = 1;
    Seam::as_e2_termination = false;
    QpAsNlpModel model = line_model(vec2(0.0, 0.0));
    SqpOptions o = quiet();
    o.trust_region_initial = 10.0;
    SqpSolver driver(o);
    const SqpResult sol = driver.solve(hven::detail::problem_ref(model), (model).start_point());

    EXPECT_EQ(Seam::forced, 1);
    ASSERT_FALSE(sol.history.empty());
    EXPECT_FALSE(sol.history[1].sqp->elastic.value_or(false));
    EXPECT_EQ(sol.counters.elastic_activations, 0);
    EXPECT_EQ(sol.counters.qp_failures_routed, 1);
    expect_line_optimum(sol);
}

// L3's guard: the DALLASM major-1 case. At a FEASIBLE iterate (h = 0) the elastic
// QP would carry no slack and be the failed QP again, so the shrink ladder stays.
TEST(SqpLadderSeam, L3AtAFeasibleIterateTheShrinkLadderStays) {
    const SeamReset guard;
    Seam::fail_walk_qps = 1;
    QpAsNlpModel model = line_model(vec2(0.0, 2.0));
    SqpSolver driver(quiet());
    const SqpResult sol = driver.solve(hven::detail::problem_ref(model), (model).start_point());

    EXPECT_EQ(Seam::forced, 1);
    EXPECT_EQ(sol.counters.elastic_activations, 0);
    EXPECT_EQ(sol.counters.qp_failures_routed, 1);
    expect_line_optimum(sol);
}

// L3 x L2: the guard's h reads the box. Rows satisfied (x0 + x1 = 2) but both
// components outside [-10, 10] -- projection off, so the solve stands there. A
// rows-only h is 0 and would shrink; with the box it is 6 and the tier opens.
TEST(SqpLadderSeam, L3TheGuardReadsTheBox) {
    const SeamReset guard;
    Seam::fail_walk_qps = 1;
    QpAsNlpModel model = line_model(vec2(-12.0, 14.0));
    SqpOptions o = quiet();
    o.project_start_point = false;
    o.trust_region_initial = 10.0; // the QP can reach the box: it is kOptimal before the seam
    SqpSolver driver(o);
    const SqpResult sol = driver.solve(hven::detail::problem_ref(model), (model).start_point());

    EXPECT_EQ(Seam::forced, 1);
    EXPECT_GE(sol.counters.elastic_activations, 1);
    EXPECT_EQ(sol.counters.qp_failures_routed, 0);
    expect_line_optimum(sol);
}

// THE BOUND-REFUSAL ROUTE: a certificate bound-half refusal (kNumericalError, formerly kInfeasible)
// whose iterate stands off its box past feas_tol is no step the shrink ladder can retry; it opens
// the elastic tier at every h -- here also at a FEASIBLE iterate, where an E2 termination would
// shrink. Without the route the solve ends kNumericalError at the first major.
TEST(SqpLadderSeam, Sdl4ABoundRefusalOffItsBoxTakesTheElasticTierAtEveryH) {
    for (const Vec &x0 : {vec2(0.0, 2.0), vec2(0.0, 0.0)}) {
        const SeamReset guard;
        SCOPED_TRACE(::testing::Message() << "x0 = (" << x0(0) << ", " << x0(1) << ")");
        Seam::fail_walk_qps = 1;
        Seam::as_e2_termination = false;
        Seam::as_bound_refusal = true;
        Seam::forced_point = {12.0, -10.0}; // rows met, x0 past its upper bound 10
        QpAsNlpModel model = line_model(x0);
        SqpSolver driver(quiet());
        const SqpResult sol = driver.solve(hven::detail::problem_ref(model), (model).start_point());

        EXPECT_EQ(Seam::forced, 1);
        EXPECT_GE(sol.counters.elastic_activations, 1);
        EXPECT_EQ(sol.counters.qp_failures_routed, 0);
        ASSERT_GE(sol.history.size(), 2u); // 12b-2: the first attempt is on record 1
        EXPECT_TRUE(sol.history[1].sqp->elastic.value_or(false));
        expect_line_optimum(sol);
    }
}

// The bound-refusal route's E2 guard: a bound refusal whose iterate the shrink ladder can retry
// (here the solved step, in its box) is routed as an E2 termination -- at a feasible iterate the
// ladder stays.
TEST(SqpLadderSeam, Sdl4ARetryableBoundRefusalAtAFeasibleIterateKeepsTheShrinkLadder) {
    const SeamReset guard;
    Seam::fail_walk_qps = 1;
    Seam::as_e2_termination = false;
    Seam::as_bound_refusal = true;
    QpAsNlpModel model = line_model(vec2(0.0, 2.0));
    SqpSolver driver(quiet());
    const SqpResult sol = driver.solve(hven::detail::problem_ref(model), (model).start_point());

    EXPECT_EQ(Seam::forced, 1);
    EXPECT_EQ(sol.counters.elastic_activations, 0);
    EXPECT_EQ(sol.counters.qp_failures_routed, 1);
    expect_line_optimum(sol);
}

// The bound-refusal route's `linearization_violated ||` disjunct: a bound refusal whose iterate the
// shrink ladder can retry, at h = 2 > feas_tol, opens the elastic tier (a smaller box cannot cure a
// violated linearization). Without the disjunct only the retryability test routes, and this one
// shrinks.
TEST(SqpLadderSeam, Sdl4ARetryableBoundRefusalAtAnInfeasibleIterateTakesTheElasticTier) {
    const SeamReset guard;
    Seam::fail_walk_qps = 1;
    Seam::as_e2_termination = false;
    Seam::as_bound_refusal = true;
    QpAsNlpModel model = line_model(vec2(0.0, 0.0));
    SqpSolver driver(quiet());
    const SqpResult sol = driver.solve(hven::detail::problem_ref(model), (model).start_point());

    EXPECT_EQ(Seam::forced, 1);
    EXPECT_GE(sol.counters.elastic_activations, 1);
    EXPECT_EQ(sol.counters.qp_failures_routed, 0);
    ASSERT_GE(sol.history.size(), 2u); // 12b-2: the first attempt is on record 1
    EXPECT_TRUE(sol.history[1].sqp->elastic.value_or(false));
    expect_line_optimum(sol);
}

// THE ROW-REFUSAL ROUTE: a certificate ROW-HALF refusal (kNumericalError, formerly kInfeasible
// without a verified certificate) keeps its former route at an infeasible iterate: the elastic tier
// opens. Without the route the plain kNumericalError takes the shrink ladder (L3's control).
TEST(SqpLadderSeam, Sdl6ARowRefusalAtAnInfeasibleIterateOpensTheElasticTier) {
    const SeamReset guard;
    Seam::fail_walk_qps = 1;
    Seam::as_e2_termination = false;
    Seam::as_row_refusal = true;
    QpAsNlpModel model = line_model(vec2(0.0, 0.0));
    SqpSolver driver(quiet());
    const SqpResult sol = driver.solve(hven::detail::problem_ref(model), (model).start_point());

    EXPECT_EQ(Seam::forced, 1);
    EXPECT_GE(sol.counters.elastic_activations, 1);
    EXPECT_EQ(sol.counters.qp_failures_routed, 0);
    ASSERT_GE(sol.history.size(), 2u); // 12b-2: the first attempt is on record 1
    EXPECT_TRUE(sol.history[1].sqp->elastic.value_or(false));
    expect_line_optimum(sol);
}

// The bound-refusal route with the failed-subproblem step on: a retryable bound refusal at a
// feasible iterate is a step known past the trust-region window; it is not offered as the failed
// subproblem's step (qp_failure_step ON), so the shrink ladder routes it and nothing is judged.
TEST(SqpLadderSeam, Sdl4ABoundRefusalIsNotOfferedAsAFailureStep) {
    const SeamReset guard;
    Seam::fail_walk_qps = 1;
    Seam::as_e2_termination = false;
    Seam::as_bound_refusal = true;
    QpAsNlpModel model = line_model(vec2(0.0, 2.0));
    SqpOptions o = quiet();
    o.advanced.qp_failure_step = true;
    SqpSolver driver(o);
    const SqpResult sol = driver.solve(hven::detail::problem_ref(model), (model).start_point());

    EXPECT_EQ(Seam::forced, 1);
    EXPECT_EQ(sol.counters.diagnostics.qp_failure_steps_judged, 0);
    EXPECT_EQ(sol.counters.elastic_activations, 0);
    EXPECT_EQ(sol.counters.qp_failures_routed, 1);
    expect_line_optimum(sol);
}

// The row-refusal route's guard (superseded below): at a FEASIBLE iterate the QP is feasible
// (d = 0), so a row refusal there is the walk's, and the shrink ladder stays.
// The QP-failure retry ladder (declared move of the row-refusal pin): a row refusal at a feasible
// iterate goes to the elastic tier, at any h, instead of the shrink ladder.
TEST(SqpLadderSeam, Rf1ARowRefusalAtAFeasibleIterateGoesElastic) {
    const SeamReset guard;
    Seam::fail_walk_qps = 1;
    Seam::as_e2_termination = false;
    Seam::as_row_refusal = true;
    QpAsNlpModel model = line_model(vec2(0.0, 2.0));
    SqpSolver driver(quiet());
    const SqpResult sol = driver.solve(hven::detail::problem_ref(model), (model).start_point());

    EXPECT_EQ(Seam::forced, 1);
    EXPECT_EQ(sol.counters.elastic_activations, 1);
    EXPECT_EQ(sol.counters.qp_failures_routed, 0);
    expect_line_optimum(sol);
}

// The row-refusal route with the failed-subproblem step on: a row refusal at a feasible iterate is
// not a point of the subproblem's feasible set; it is not offered as the failed subproblem's step
// (qp_failure_step ON), and nothing is judged.
TEST(SqpLadderSeam, Sdl6ARowRefusalIsNotOfferedAsAFailureStep) {
    const SeamReset guard;
    Seam::fail_walk_qps = 1;
    Seam::as_e2_termination = false;
    Seam::as_row_refusal = true;
    QpAsNlpModel model = line_model(vec2(0.0, 2.0));
    SqpOptions o = quiet();
    o.advanced.qp_failure_step = true;
    SqpSolver driver(o);
    const SqpResult sol = driver.solve(hven::detail::problem_ref(model), (model).start_point());

    EXPECT_EQ(Seam::forced, 1);
    EXPECT_EQ(sol.counters.diagnostics.qp_failure_steps_judged, 0);
    // Routed to the elastic tier, not the shrink ladder (the retry ladder's row-refusal route).
    EXPECT_EQ(sol.counters.elastic_activations, 1);
    EXPECT_EQ(sol.counters.qp_failures_routed, 0);
    expect_line_optimum(sol);
}

// ---------------------------------------------------------------------------
// The failed subproblem's own step through the seam
// ---------------------------------------------------------------------------

namespace {

// min x0 + 1/2 x1^2  s.t.  -x0 <= 0.  Optimum (0, 0), f* = 0, lambda* = 1. On every
// point with x1 = 0 the price lambda = 1 makes the gradient of the Lagrangian vanish,
// so stationarity alone cannot tell (0.3, 0) from the optimum; complementarity can.
class CarriedPriceModel : public NlpModel {
  public:
    Index n() const override { return 2; }
    Index me() const override { return 0; }
    Index mi() const override { return 1; }
    double eval_f(const Vec &x) const override { return x(0) + 0.5 * x(1) * x(1); }
    Vec eval_grad(const Vec &x) const override { return vec2(1.0, x(1)); }
    Vec eval_ce(const Vec &) const override { return Vec(0); }
    Vec eval_ci(const Vec &x) const override { return Vec::Constant(1, -x(0)); }
    SpMatRM eval_hess(const Vec &, double obj_scale, const Vec &, const Vec &) const override {
        SpMatRM h(2, 2);
        h.insert(1, 1) = obj_scale;
        h.makeCompressed();
        return h;
    }
    SpMatRM eval_jac_e(const Vec &) const override { return SpMatRM(0, 2); }
    SpMatRM eval_jac_i(const Vec &) const override {
        SpMatRM j(1, 2);
        j.insert(0, 0) = -1.0;
        j.makeCompressed();
        return j;
    }
    const Vec &lower() const override { return lo_; }
    const Vec &upper() const override { return up_; }
    Vec start_point() const override { return vec2(0.0, 2.0); }

  private:
    Vec lo_ = Vec::Constant(2, -10.0);
    Vec up_ = Vec::Constant(2, 10.0);
};

// min -x + 10 x^3 on [0, 10] from x = 0: the model at 0 is linear (f'' = 0), so a
// step p > 0 predicts a decrease of p, while f rises for p > 1/sqrt(10).
class CubicRiseModel : public NlpModel {
  public:
    Index n() const override { return 1; }
    Index me() const override { return 0; }
    Index mi() const override { return 0; }
    double eval_f(const Vec &x) const override { return -x(0) + 10.0 * x(0) * x(0) * x(0); }
    Vec eval_grad(const Vec &x) const override {
        return Vec::Constant(1, -1.0 + 30.0 * x(0) * x(0));
    }
    Vec eval_ce(const Vec &) const override { return Vec(0); }
    Vec eval_ci(const Vec &) const override { return Vec(0); }
    SpMatRM eval_hess(const Vec &x, double obj_scale, const Vec &, const Vec &) const override {
        SpMatRM h(1, 1);
        h.insert(0, 0) = obj_scale * 60.0 * x(0);
        h.makeCompressed();
        return h;
    }
    SpMatRM eval_jac_e(const Vec &) const override { return SpMatRM(0, 1); }
    SpMatRM eval_jac_i(const Vec &) const override { return SpMatRM(0, 1); }
    const Vec &lower() const override { return lo_; }
    const Vec &upper() const override { return up_; }
    Vec start_point() const override { return Vec::Zero(1); }

  private:
    Vec lo_ = Vec::Zero(1);
    Vec up_ = Vec::Constant(1, 10.0);
};

SqpOptions failure_step_options() {
    SqpOptions o;
    o.common.verbosity = hven::Verbosity::kSilent;
    o.row_scaling = false; // the seam's forced point is in the engine's variables
    o.trust_region_initial = 1.0;
    o.common.max_iterations = 50;
    EXPECT_TRUE(o.advanced.qp_failure_step) << "the shipped default these fixtures exercise";
    return o;
}

} // namespace

// THE CARRIED PRICE IS NOT A CERTIFICATE. Major 0 prices
// lambda = 1 at (0, 2) and steps to (0, 1). Major 1's walk fails standing on (0.3, 0):
// pred = 0.2 > 0, f 0.5 -> 0.3, h stays 0, so the strategy takes it, keeping lambda = 1
// -- priced at a point where the row was active, carried to one where it is not. There
// stationarity and feasibility are exactly 0 and complementarity is 0.3. Before fix 1
// the test skipped that conjunct and certified kOptimal at f = 0.3; it is now armed for
// carried multipliers, the next major re-prices them, and the solve reaches f* = 0.
TEST(SqpLadderSeam, R2ACarriedPriceIsNotACertificate) {
    const SeamReset guard;
    Seam::pass_walk_qps = 1;
    Seam::fail_walk_qps = 1;
    Seam::as_e2_termination = false;
    Seam::forced_point = {0.3, 0.0};
    CarriedPriceModel model;
    const SqpOptions o = failure_step_options();
    SqpSolver driver(o);
    const SqpResult sol = driver.solve(hven::detail::problem_ref(model), (model).start_point());

    // The premise: one forced failure, at major 1, whose own step was judged and taken.
    ASSERT_EQ(Seam::forced, 1);
    ASSERT_GE(sol.history.size(), 3u);
    EXPECT_EQ(sol.history[2].sqp->qp_status.value_or(hven::QpStatus::kOptimal),
              QpStatus::kNumericalError);
    EXPECT_EQ(sol.history[2].sqp->verdict.value_or(hven::StepVerdict::kReject),
              StepVerdict::kAcceptObjectiveStep);
    EXPECT_EQ(sol.counters.diagnostics.qp_failure_steps_judged, 1);
    EXPECT_EQ(sol.counters.diagnostics.qp_failure_steps_accepted, 1);
    EXPECT_DOUBLE_EQ(sol.history[2].f.value(), 0.3) << "the failed walk's point was taken";
    // The carried price is not a certificate: major 2 is not the last.
    EXPECT_GT(sol.history.size(), 3u) << "converged at (0.3, 0) on a carried multiplier";

    EXPECT_EQ(sol.status, SolveStatus::kOptimal);
    EXPECT_NEAR(sol.f, 0.0, 1e-9);
    EXPECT_NEAR(sol.x(0), 0.0, 1e-9);
    EXPECT_NEAR(sol.x(1), 0.0, 1e-9);
    ASSERT_EQ(hven::detail::engine_rows(sol).lambda_i.size(), 1);
    EXPECT_LE(std::abs(hven::detail::engine_rows(sol).lambda_i(0) * model.eval_ci(sol.x)(0)),
              o.common.optimality_tol);
}

// A JUDGED, REJECTED FAILURE STEP IS NOT CHARGED TO THE BUDGET.
// Three forced failures keep the walk's solved step p = Delta at x = 0. Declared pin
// move: the retry ladder takes R1 once (Delta 1 -> 0.5), then R3 (the other
// algebra) at the SAME radius, whose forced failure is the attempt before it again -- a replay,
// counted and not charged (interpretation 1). So every trial (Delta = 1, 0.5, 0.5) raises f and
// is rejected, routed and uncharged; the third failure has no rung left. The feasible-start G2 exit
// (declared pin move): the iterate is feasible (the model has no rows), so the floor rule no longer
// sends it to a restoration that converged at once and only reset the radius; the solve ends with
// the subproblem failure there. With the step off the same three failures charge two (the replay is
// not charged).
TEST(SqpLadderSeam, R2AJudgedRejectedStepIsNotChargedToTheBudget) {
    for (const bool on : {true, false}) {
        SCOPED_TRACE(on ? "qp_failure_step on" : "qp_failure_step off");
        const SeamReset guard;
        Seam::fail_walk_qps = 3;
        Seam::as_e2_termination = false;
        CubicRiseModel model;
        SqpOptions o = failure_step_options();
        o.advanced.qp_failure_step = on;
        SqpSolver driver(o);
        const SqpResult sol = driver.solve(hven::detail::problem_ref(model), (model).start_point());

        ASSERT_EQ(Seam::forced, 3);
        EXPECT_EQ(sol.status, SolveStatus::kNumericalError) << sol.message;
        EXPECT_EQ(sol.stop_reason, StopReason::kSubproblemFailure);
        EXPECT_EQ(sol.x(0), 0.0) << "the failures' iterate";
        EXPECT_EQ(sol.counters.diagnostics.qp_retry_rung_shrink, 1);
        EXPECT_EQ(sol.counters.diagnostics.qp_retry_rung_algebra, 1);
        EXPECT_EQ(sol.counters.diagnostics.qp_retry_replays, 1);
        EXPECT_EQ(sol.counters.restoration_entries, 0);
        EXPECT_EQ(sol.counters.qp_failures_routed, 3);
        if (on) {
            EXPECT_EQ(sol.counters.diagnostics.qp_failure_steps_judged, 3);
            EXPECT_EQ(sol.counters.diagnostics.qp_failure_steps_accepted, 0);
            EXPECT_EQ(sol.counters.diagnostics.qp_failures_in_a_row_peak, 0)
                << "rejections are never charged";
        } else {
            EXPECT_EQ(sol.counters.diagnostics.qp_failure_steps_judged, 0);
            EXPECT_EQ(sol.counters.diagnostics.qp_failures_in_a_row_peak, 2)
                << "the replay is not charged";
        }
    }
}

namespace {

// THE l1-SUM CERTIFICATE GUARD: K rows that each miss feasibility by
// miss_ < feas_tol (3e-7 default),
//
//     min x1^2  s.t.  cE_k(x) = x0^2 + miss_ = 0 (k < K),  -3 <= x <= 3,
//
// so the l1 violation is at least K*miss_ = 3e-6 > feas_tol everywhere while the
// inf-norm reading miss_ passes feas_tol at x0 = 0 -- and there the rows'
// gradients vanish, BRITGAS's shape (flows at their bounds,
// the pipe rows' Jacobian zero, l1 4.49e-6, inf 4.23e-7, certified).
class SpreadMissModel : public NlpModel {
  public:
    static constexpr Index kRows = 10;
    explicit SpreadMissModel(double miss = 3e-7) : miss_(miss) {}
    const double miss_;
    Index n() const override { return 2; }
    Index me() const override { return kRows; }
    Index mi() const override { return 0; }
    double eval_f(const Vec &x) const override { return x(1) * x(1); }
    Vec eval_grad(const Vec &x) const override {
        Vec g(2);
        g << 0.0, 2.0 * x(1);
        return g;
    }
    Vec eval_ce(const Vec &x) const override { return Vec::Constant(kRows, x(0) * x(0) + miss_); }
    Vec eval_ci(const Vec &) const override { return Vec(0); }
    SpMatRM eval_hess(const Vec &, double obj_scale, const Vec &lambda_e,
                      const Vec &) const override {
        SpMatRM h(2, 2);
        h.insert(0, 0) = 2.0 * lambda_e.sum();
        h.insert(1, 1) = 2.0 * obj_scale;
        h.makeCompressed();
        return h;
    }
    SpMatRM eval_jac_e(const Vec &x) const override {
        SpMatRM j(kRows, 2);
        for (Index k = 0; k < kRows; ++k) {
            j.insert(k, 0) = 2.0 * x(0);
        }
        j.makeCompressed();
        return j;
    }
    SpMatRM eval_jac_i(const Vec &) const override { return SpMatRM(0, 2); }
    const Vec &lower() const override {
        static const Vec l = Vec::Constant(2, -3.0);
        return l;
    }
    const Vec &upper() const override {
        static const Vec u = Vec::Constant(2, 3.0);
        return u;
    }
    Vec start_point() const override { return vec2(1.0, 1.0); }
};

} // namespace

// Every walk QP of the top-level driver fails (a plain kNumericalError), and the elastic ladder
// answers for it: its steps carry the parent toward x0 = 0 until a ladder comes back unusable and
// the elastic requester (row verdict kRestore) sends the solve to restoration, whose own walk is
// untouched and whose sub-solve converges at once at the point it was handed. The resume
// test reads the convergence test's inf-norm, so that point RESUMES; the resumed solve's QPs
// still fail and the once-per-solve cap refuses its next request.
TEST(SqpLadderSeam, CertOneAPointTheConvergenceTestCallsFeasibleIsNoCertificate) {
    const SeamReset guard;
    Seam::fail_walk_qps = 1000;
    Seam::as_e2_termination = false;
    SpreadMissModel model;
    SqpOptions o = quiet();
    o.common.max_iterations = 200;
    o.advanced.max_consecutive_qp_failures = 1000; // every failure is routed
    SqpSolver driver(o);
    // The nesting depth of every row event, in order: the sub-solve's rows arrive at depth 1.
    std::vector<Index> depths;
    driver.set_iteration_callback(
        [&depths](const IterationEvent &e) {
            depths.push_back((e.sqp ? e.sqp->depth : Index{0}));
            return CallbackAction::kContinue;
        },
        IterationPayload::kAll, CallbackScope::kIncludeRestoration);
    const SqpResult sol = driver.solve(hven::detail::problem_ref(model), (model).start_point());

    std::printf(
        "[ snr ] cert-one premise: status=%d reason=%d majors=%ld routed=%ld rungs=%ld/%ld/%ld/%ld "
        "elastic=%ld resto=%ld floor=%ld x=(%.9g, %.9g)\n",
        static_cast<int>(sol.status), static_cast<int>(sol.stop_reason),
        static_cast<long>(sol.counters.major_iters),
        static_cast<long>(sol.counters.qp_failures_routed),
        static_cast<long>(sol.counters.diagnostics.qp_retry_rung_shrink),
        static_cast<long>(sol.counters.diagnostics.qp_retry_rung_cold),
        static_cast<long>(sol.counters.diagnostics.qp_retry_rung_algebra),
        static_cast<long>(sol.counters.diagnostics.qp_retry_rung_regularization),
        static_cast<long>(sol.counters.elastic_activations),
        static_cast<long>(sol.counters.restoration_entries),
        static_cast<long>(sol.counters.diagnostics.trust_region_floor_exits), sol.x(0), sol.x(1));
    // Declared pin move (CONFIG-SPLIT): the retry ladder's after-rungs elastic route now answers
    // every routed failure, and whether a ladder comes back unusable before x0 reaches 0 is decided
    // by the last bits. Release (the reference build): 58 majors, 29 routed (R1 once, R3 28 times),
    // one restoration at x0 = 2.3e-6 -- the premise below. Debug: 46 majors, 23 routed, the elastic
    // steps alone carry x0 to 1.1e-12 and the solve converges without a restoration. Both end
    // kOptimal with no claim; only the reference build reaches the premise, and the Debug route is
    // pinned as read.
#ifndef NDEBUG
    if (sol.counters.restoration_entries == 0) {
        EXPECT_EQ(sol.status, SolveStatus::kOptimal) << sol.message;
        EXPECT_FALSE(sol.infeasibility_certified);
        EXPECT_GE(sol.counters.elastic_activations, 1);
        EXPECT_LE(std::abs(sol.x(0)), 1e-9);
        return;
    }
#endif
    // THE PREMISE: one restoration, its sub-solve converged at a point whose rows are
    // each inside feas_tol (inf) while their l1 sum is not.
    ASSERT_EQ(sol.counters.restoration_entries, 1);
    ASSERT_EQ(sol.counters.diagnostics.restoration_sub_status, RestorationSubStatus::kOptimal);
    ASSERT_GT(sol.counters.diagnostics.restoration_h_out, o.common.feasibility_tol);
    ASSERT_LE(sol.counters.diagnostics.restoration_feas_out, o.common.feasibility_tol);
    const Vec ce = model.eval_ce(sol.x);
    ASSERT_LE(ce.lpNorm<Eigen::Infinity>(), o.common.feasibility_tol);
    ASSERT_GT(ce.lpNorm<1>(), o.common.feasibility_tol);
    std::printf("[ snr ] cert-one: status=%d majors=%ld resto_iters=%ld h_out=%.6g "
                "feas_out=%.6g\n",
                static_cast<int>(sol.status), static_cast<long>(sol.counters.major_iters),
                static_cast<long>(sol.counters.restoration_iters),
                sol.counters.diagnostics.restoration_h_out,
                sol.counters.diagnostics.restoration_feas_out);

    // THE ENTRY RESUMED, located by the event stream rather than by a route's verdict:
    // every request site pushes its own row AFTER the sub-solve, so the first depth-0 event
    // after the depth-1 run is the requester's, and a second one exists only if the parent
    // resumed. The resumed rows stand on the restored point (every later QP fails).
    ASSERT_FALSE(sol.history.empty());
    EXPECT_GT(sol.history.front().sqp->violation_l1, 1.0) << "the requesting phase at x0 = (1, 1)";
    const auto first_nested = std::find(depths.begin(), depths.end(), Index{1});
    ASSERT_NE(first_nested, depths.end()) << "the sub-solve emitted no row";
    const auto requester = std::find(first_nested, depths.end(), Index{0});
    ASSERT_NE(requester, depths.end()) << "the requester's row";
    const auto rows_before = std::count(depths.begin(), first_nested, Index{0});
    EXPECT_EQ(std::count(requester, depths.end(), Index{1}), 0) << "one sub-solve: the cap refused";
    const auto rows_after = std::count(requester, depths.end(), Index{0});
    ASSERT_GE(rows_after, 2) << "the entry did not resume";
    ASSERT_EQ(static_cast<long>(sol.history.size()), rows_before + rows_after);
    const IterationRecord &resumed = sol.history[static_cast<std::size_t>(rows_before + 1)];
    EXPECT_DOUBLE_EQ(resumed.sqp->violation_l1, sol.counters.diagnostics.restoration_h_out);

    // THE CLAIM IS WITHHELD: no certificate and no kInfeasible at a point this
    // solve's own convergence test calls feasible.
    EXPECT_FALSE(sol.infeasibility_certified);
    // Declared pin move with the retry ladder (was kAcceptable at C, kNumericalError before): the
    // resumed solve's failed QPs no longer exhaust a shrink ladder into a refused second request.
    // With the rungs spent at a violated linearization they go to the elastic tier, whose steps
    // finish the solve at the restored point: kOptimal by the convergence test's own inf-norm
    // reading -- the same reading that resumed it. The claim is still withheld.
    EXPECT_EQ(sol.status, SolveStatus::kOptimal) << sol.message;
    EXPECT_EQ(sol.stop_reason, StopReason::kNone);
    EXPECT_GE(sol.counters.elastic_activations, 1);
    EXPECT_EQ(sol.counters.diagnostics.restoration_reduction_resumes, 0)
        << "a feasible resume, not a reduction";
}

// THE SUFFICIENT-REDUCTION RESUME. The model above, entered at x0 = (1, 1)
// (h_in = 10): the first walk QP is forced to fail, and trust_region_min sits just under
// trust_region_initial so the first shrink hits the floor. Each row misses by kNoClaimMiss >
// feas_tol, so the sub-solve's point fails the resume test; it ends kNumericalError, certifying
// nothing (the fixture used to start at the l1-sum guard's inf <= feas_tol point, which, now that
// the resume test reads the inf-norm, resumes plainly). WHAT ENDS THE SUB-SOLVE: its rows bounce
// around x0 = 0, where their gradient vanishes, until a rejected step's shrink crosses the
// inherited trust_region_min and its radius-floor request, nested, is refused. Off: that exit makes
// no claim and ends the solve there. At k = 0.5 it RESUMES, above feas_tol, and is counted. ARM
// UNCOVERED: the reduction resume's other arm, a sub-solve kOptimal without a claim, is not reached
// by this model at any miss in (feas_tol, 2 feas_tol] (the same exit ends it), so no fixture here
// exercises it.
namespace {
constexpr double kNoClaimMiss = 1.5e-6;
SqpResult reduction_resume_solve(double k) {
    const SeamReset guard;
    Seam::fail_walk_qps = 1000;
    Seam::as_e2_termination = false;
    Seam::forced_point = {1.0, 1.0};
    SpreadMissModel model(kNoClaimMiss);
    SqpOptions o = quiet();
    o.common.max_iterations = 200;
    o.trust_region_initial = 1.0;
    o.trust_region_min = 0.75;
    o.advanced.restoration_resume_reduction = k;
    SqpSolver driver(o);
    return driver.solve(hven::detail::problem_ref(model), (model).start_point());
}
} // namespace

TEST(SqpLadderSeam, TheReductionResumeTakesTheNoClaimPointAndCountsIt) {
    const double feas_tol = SqpOptions{}.common.feasibility_tol;
    const SqpResult off = reduction_resume_solve(0.0);
    const SqpResult on = reduction_resume_solve(0.5);
    for (const SqpResult *r : {&off, &on}) {
        // THE PREMISE, both arms: one measured entry at h_in = 10, its sub-solve ended at a
        // point inside half of it but outside feas_tol (the resume test's inf-norm).
        ASSERT_EQ(r->counters.restoration_entries, 1);
        ASSERT_EQ(r->counters.diagnostics.restoration_sub_status,
                  RestorationSubStatus::kNumericalError);
        ASSERT_NEAR(r->counters.diagnostics.restoration_h_in, 10.0, 1e-4);
        ASSERT_GT(r->counters.diagnostics.restoration_h_out, feas_tol);
        ASSERT_LE(r->counters.diagnostics.restoration_h_out,
                  0.5 * r->counters.diagnostics.restoration_h_in);
        ASSERT_GT(r->counters.diagnostics.restoration_feas_out, feas_tol);
        EXPECT_FALSE(r->infeasibility_certified);
    }
    for (const SqpResult *r : {&off, &on}) {
        std::printf("[ p1e ] reduction resume k=%s: h_in=%.6g h_out=%.6g status=%d majors=%ld "
                    "resumes=%ld\n",
                    r == &off ? "0" : "0.5", r->counters.diagnostics.restoration_h_in,
                    r->counters.diagnostics.restoration_h_out, static_cast<int>(r->status),
                    static_cast<long>(r->counters.major_iters),
                    static_cast<long>(r->counters.diagnostics.restoration_reduction_resumes));
    }
    EXPECT_EQ(off.counters.diagnostics.restoration_reduction_resumes, 0);
    EXPECT_EQ(off.status, SolveStatus::kNumericalError) << "the sub-solve's no-claim exit";
    // The sub-solve's own exit decides the parent's, and its words travel.
    EXPECT_EQ(off.message, "numerical error: the feasibility restoration sub-solve failed: a "
                           "restoration request inside it could not be serviced");
    EXPECT_EQ(on.counters.diagnostics.restoration_reduction_resumes, 1);
    EXPECT_GT(on.counters.major_iters, off.counters.major_iters) << "the solve went on";
    EXPECT_NE(on.status, SolveStatus::kInfeasible);
}

// THE ACCEPTABLE LABEL IS THE PARENT'S ALONE. The reduction-resume fixture's off arm:
// the sub-solve ends kNumericalError (its nested request refused) and the parent ends
// restoration_failed at the entry point (h = 10). Under a tier wide enough to admit both points
// the PARENT is labelled kAcceptable and the sub-solve is not: its status is read by the
// parent's switch, and a label there would move the path.
TEST(SqpLadderSeam, Rf1ARestorationFailureIsLabelledAtTheTopLevelOnly) {
    const SeamReset guard;
    Seam::fail_walk_qps = 1000;
    Seam::as_e2_termination = false;
    Seam::forced_point = {1.0, 1.0};
    SpreadMissModel model(kNoClaimMiss);
    SqpOptions o = quiet();
    o.common.max_iterations = 200;
    o.trust_region_initial = 1.0;
    o.trust_region_min = 0.75;
    // The off arm's resume rule: with the phase now handing back its best-h
    // point the default reduction resume (0.1) would fire, and the two arms must differ in the
    // tier only.
    o.advanced.restoration_resume_reduction = 0.0;
    o.termination.acceptable_stationarity_tol = 1e10;
    o.termination.acceptable_equality_tol = 1e10;
    o.termination.acceptable_inequality_tol = 1e10;
    o.termination.acceptable_complementarity_tol = 1e10;
    const SqpResult wide =
        SqpSolver(o).solve(hven::detail::problem_ref(model), (model).start_point());
    const SqpResult off = reduction_resume_solve(0.0);
    EXPECT_EQ(wide.counters.diagnostics.restoration_sub_status,
              RestorationSubStatus::kNumericalError)
        << "the sub-solve keeps its own status";
    EXPECT_EQ(wide.status, SolveStatus::kAcceptable);
    EXPECT_EQ(wide.stop_reason, StopReason::kNone);
    EXPECT_NE(wide.message.find("exit restoration_failed"), std::string::npos) << wide.message;
    EXPECT_EQ(wide.counters.major_iters, off.counters.major_iters);
    EXPECT_EQ(wide.counters.restoration_iters, off.counters.restoration_iters);
    EXPECT_EQ(wide.counters.factorizations, off.counters.factorizations);
    EXPECT_EQ(wide.f, off.f);
}

// QC-1 -- NO CERTIFICATE FROM A NEAR-FEASIBLE ENTRY WHOSE SLACKS SIT INSIDE feas_tol.
//
//     min (x0 - 3)^2 + (x1 - 2)^2  s.t.  cE(x) = 100 (x0 - x1) = 0,  -10 <= x <= 10,
//
// feasible, optimum (2.5, 2.5). Entered at x = (1.5 + kOff, 1.5): the row misses by
// 100 kOff = 2.5e-5 > feas_tol, but the wrapper's slack column is sigma = 100 wide, so the
// slack sits at 2.5e-7 -- INSIDE feas_tol of its zero bound. ACOPR57's shape under a QN arm
// (nonlinear-only, m = 50): the sub-solve read every slack as bound-active, converged at its
// major 0 with zero multipliers, and the parent certified kInfeasible on a feasible problem.
// The first walk QP is forced to fail and trust_region_min sits above half the initial radius, so
// the retry ladder's R1 crosses the floor and restoration is entered at the start point; the
// restart radius (max(trust_region_min, 0.1 x)) is the floor itself, and the resumed solve's QPs
// all succeed. Both curvature sources. Declared change of premise with the retry ladder: the old
// premise -- seven forced failures, each halving the radius down to a floor of 0.01 -- no longer
// reaches restoration at the start point, since the ladder has four rungs and then goes elastic.
namespace {
QpAsNlpModel steep_line_model(const Vec &x0) {
    QpProblem qp;
    qp.H = SpMatRM(2, 2);
    qp.H.insert(0, 0) = 2.0;
    qp.H.insert(1, 1) = 2.0;
    qp.g = Vec(2);
    qp.g << -6.0, -4.0;
    Eigen::MatrixXd A(1, 2);
    A << 100.0, -100.0;
    qp.Ae = A.sparseView();
    qp.be = Vec::Zero(1);
    qp.Ai = SpMatRM(0, 2);
    qp.bi = Vec(0);
    qp.lower = Vec::Constant(2, -10.0);
    qp.upper = Vec::Constant(2, 10.0);
    return QpAsNlpModel(std::move(qp), x0);
}
} // namespace

TEST(SqpLadderSeam, QcOneASlackInsideFeasTolIsNotABoundAtAViolatedRow) {
    constexpr double kOff = 2.5e-7;
    constexpr double kSigma = 100.0; // max(1, ||grad cE||inf) at the entry
    constexpr int kFails = 1;        // R1's shrink 1 -> 0.5 crosses trust_region_min = 0.75
    for (const SqpHessianMode mode : {SqpHessianMode::kExact, SqpHessianMode::kLbfgsDamped}) {
        SCOPED_TRACE(mode == SqpHessianMode::kExact ? "exact" : "lbfgs");
        const SeamReset guard;
        Seam::fail_walk_qps = kFails;
        Seam::as_e2_termination = false;
        QpAsNlpModel model = steep_line_model(vec2(1.5 + kOff, 1.5));
        SqpOptions o = quiet();
        o.hessian_mode = mode;
        o.trust_region_initial = 1.0;
        o.trust_region_min = 0.75;
        SqpSolver driver(o);
        const SqpResult sol = driver.solve(hven::detail::problem_ref(model), (model).start_point());

        // THE PREMISE: one restoration, entered at the start point, whose row misses by more
        // than feas_tol while its sigma-scaled slack sits inside feas_tol of zero.
        ASSERT_EQ(Seam::forced, kFails);
        ASSERT_EQ(sol.counters.restoration_entries, 1);
        ASSERT_NEAR(sol.counters.diagnostics.restoration_h_in, kSigma * kOff, 1e-12);
        ASSERT_GT(sol.counters.diagnostics.restoration_h_in, o.common.feasibility_tol);
        ASSERT_LT(sol.counters.diagnostics.restoration_h_in / kSigma, o.common.feasibility_tol);

        // THE CLAIM IS NEVER MADE, and the phase did real work: a slack whose row is violated
        // beyond feas_tol is not at its bound, so the sub-solve cannot stop at its major 0.
        EXPECT_FALSE(sol.infeasibility_certified);
        EXPECT_NE(sol.status, SolveStatus::kInfeasible);
        EXPECT_GE(sol.counters.restoration_iters, 1);
        EXPECT_LE(sol.counters.diagnostics.restoration_h_out, o.common.feasibility_tol)
            << "the phase restores and resumes";
        EXPECT_LE(sol.counters.diagnostics.restoration_feas_out, o.common.feasibility_tol)
            << "the resume decision's reading";
        // AND THE SOLVE GOES ON TO THE OPTIMUM of the feasible problem.
        EXPECT_EQ(sol.status, SolveStatus::kOptimal);
        EXPECT_NEAR(sol.x(0), 2.5, 1e-6);
        EXPECT_NEAR(sol.x(1), 2.5, 1e-6);
    }
}

// THE ENTRY RULE'S PROGRESS GUARD (SqpOptions::max_restoration_entries).
// L1A's shape with the cap well above one: restoration resumes at a feasible point,
// every QP after it fails, and the loop accepts NO step before it asks again. The
// request comes from the point the phase has just restored, so it is refused exactly
// as the once-per-solve rule refused it -- one entry, kNumericalError, no claim.
TEST(SqpLadderSeam, ARequestWithNoAcceptedStepSinceTheResumeIsRefusedAtAnyCap) {
    for (const Index cap : {Index{1}, Index{10}}) {
        SCOPED_TRACE(cap);
        const SeamReset guard;
        Seam::fail_walk_qps = 1000;
        Seam::only_after_resume = true;
        RunawayValleyModel model;
        SqpOptions o = quiet();
        o.trust_region_initial = 8.0;
        o.common.max_iterations = 200;
        o.advanced.max_consecutive_qp_failures = 1000;
        o.advanced.max_restoration_entries = cap;
        SqpSolver driver(o);
        const SqpResult sol = driver.solve(hven::detail::problem_ref(model), (model).start_point());
        ASSERT_GE(Seam::forced, 1);
        EXPECT_EQ(sol.counters.restoration_entries, 1);
        EXPECT_EQ(sol.status, SolveStatus::kNumericalError);
        EXPECT_FALSE(sol.infeasibility_certified);
        EXPECT_LE(std::abs(model.eval_ce(sol.x)(0)), o.common.feasibility_tol);
    }
}

// THE ENTRY RULE'S CAP. After the first resume FIVE walk subproblems pass
// (the loop accepts their steps) and every later one fails, so the loop asks again from a
// point it has moved to: a cap of one refuses that request, a cap above one services
// it, and the request after the second resume -- with no accepted step since -- is
// refused by the progress guard at any cap.
TEST(SqpLadderSeam, ARequestAfterAnAcceptedStepIsServicedOnlyBelowTheCap) {
    for (const Index cap : {Index{1}, Index{2}, Index{10}}) {
        SCOPED_TRACE(cap);
        const SeamReset guard;
        Seam::fail_walk_qps = 1000;
        Seam::pass_walk_qps = 5;
        Seam::only_after_resume = true;
        RunawayValleyModel model;
        SqpOptions o = quiet();
        o.trust_region_initial = 8.0;
        o.common.max_iterations = 200;
        o.advanced.max_consecutive_qp_failures = 1000;
        o.advanced.max_restoration_entries = cap;
        SqpSolver driver(o);
        const SqpResult sol = driver.solve(hven::detail::problem_ref(model), (model).start_point());
        ASSERT_GE(Seam::forced, 1);
        EXPECT_EQ(sol.counters.restoration_entries, cap == 1 ? 1 : 2);
        EXPECT_EQ(sol.status, SolveStatus::kNumericalError);
        EXPECT_FALSE(sol.infeasibility_certified);
    }
}

// THE PHASE'S CURVATURE SWITCH (SqpOptions::restoration_curvature). min x0 + x1
// s.t. x0^2 + x1^2 = 1, x0 + x1 = 2 is infeasible (test_sqp_restoration.cpp's fixture 1):
// the phase certifies at (1/sqrt 2, 1/sqrt 2). The seam fails the phase's FIRST walk
// subproblem. Under kModelThenRegularized that sub-solve stops there and the phase is
// restarted on the regularized model, whose curvature never reaches the caller's Hessian;
// under kModel the failure is routed by the sub-solve's own shrink ladder; under either the
// same certificate comes back.
namespace {
class CountingCircleLineModel final : public NlpModel {
  public:
    mutable Index n_hess = 0;
    mutable Index n_ce = 0;
    Index n() const override { return 2; }
    Index me() const override { return 2; }
    Index mi() const override { return 0; }
    double eval_f(const Vec &x) const override { return x(0) + x(1); }
    Vec eval_grad(const Vec &) const override { return Vec::Ones(2); }
    Vec eval_ce(const Vec &x) const override {
        ++n_ce;
        Vec c(2);
        c << x(0) * x(0) + x(1) * x(1) - 1.0, x(0) + x(1) - 2.0;
        return c;
    }
    Vec eval_ci(const Vec &) const override { return Vec(0); }
    SpMatRM eval_hess(const Vec &, double, const Vec &lambda_e, const Vec &) const override {
        ++n_hess;
        SpMatRM h(2, 2);
        h.insert(0, 0) = 2.0 * lambda_e(0);
        h.insert(1, 1) = 2.0 * lambda_e(0);
        h.makeCompressed();
        return h;
    }
    Eigen::SparseMatrix<double, Eigen::RowMajor> eval_jac_e(const Vec &x) const override {
        Eigen::SparseMatrix<double, Eigen::RowMajor> j(2, 2);
        j.insert(0, 0) = 2.0 * x(0);
        j.insert(0, 1) = 2.0 * x(1);
        j.insert(1, 0) = 1.0;
        j.insert(1, 1) = 1.0;
        j.makeCompressed();
        return j;
    }
    Eigen::SparseMatrix<double, Eigen::RowMajor> eval_jac_i(const Vec &) const override {
        return Eigen::SparseMatrix<double, Eigen::RowMajor>(0, 2);
    }
    const Vec &lower() const override {
        static const Vec l = Vec::Constant(2, -1e20);
        return l;
    }
    const Vec &upper() const override {
        static const Vec u = Vec::Constant(2, 1e20);
        return u;
    }
    Vec start_point() const override { return Vec::Constant(2, 2.0); }
};
} // namespace

TEST(SqpLadderSeam, AFailedPhaseSubproblemRestartsThePhaseOnTheRegularizedModel) {
    struct Arm {
        SqpRestorationCurvature curvature;
        Index switches;
    };
    for (const Arm arm : {Arm{SqpRestorationCurvature::kModelThenRegularized, 1},
                          Arm{SqpRestorationCurvature::kModel, 0}}) {
        SCOPED_TRACE(static_cast<int>(arm.curvature));
        // The unforced solve first: the premise that no phase QP fails here on its own.
        Index hess_unforced = 0;
        {
            const SeamReset guard;
            CountingCircleLineModel model;
            SqpOptions o = quiet();
            o.common.max_iterations = 200;
            o.advanced.restoration_curvature = arm.curvature;
            const SqpResult sol =
                SqpSolver(o).solve(hven::detail::problem_ref(model), (model).start_point());
            ASSERT_EQ(sol.status, SolveStatus::kInfeasible);
            ASSERT_EQ(sol.counters.diagnostics.restoration_curvature_switches, 0)
                << "fixture premise";
            hess_unforced = model.n_hess;
        }
        const SeamReset guard;
        Seam::fail_restoration_walk_qps = 1;
        CountingCircleLineModel model;
        SqpOptions o = quiet();
        o.common.max_iterations = 200;
        o.advanced.restoration_curvature = arm.curvature;
        const SqpResult sol =
            SqpSolver(o).solve(hven::detail::problem_ref(model), (model).start_point());
        ASSERT_EQ(Seam::forced_restoration, 1);
        ASSERT_EQ(Seam::forced, 0) << "the top-level knobs are off";
        EXPECT_EQ(sol.counters.diagnostics.restoration_curvature_switches, arm.switches);
        // The same certified answer either way.
        EXPECT_EQ(sol.status, SolveStatus::kInfeasible);
        EXPECT_TRUE(hven::test_support::stationary_and_unproved(sol));
        const double t = 1.0 / std::sqrt(2.0);
        EXPECT_NEAR(sol.x(0), t, 1e-5);
        EXPECT_NEAR(sol.x(1), t, 1e-5);
        if (arm.switches > 0) {
            // The restarted phase's curvature is the regularized model's, so the caller's
            // Hessian sees FEWER calls than the unforced exact phase made of it.
            EXPECT_LT(model.n_hess, hess_unforced);
        }
        // EVERY ROW EVALUATION OF THE CALLER'S MODEL IS A COUNTED QUERY, the restart's
        // own start evaluation and the regularized wrapper's reads of h included.
        EXPECT_EQ(model.n_ce, sol.counters.evals_full + sol.counters.diagnostics.evals_values);
    }
}

// A CONSUMER STOP ON THE SWITCH ROW IS HONOURED AT ONCE. The phase's first
// walk subproblem is forced to fail, so the sub-solve's first row is its switch row; a
// callback that returns kStop there must end the solve kInterrupted with no regularized
// restart run after it -- no further depth-1 row, and the restart's own evaluation of
// the caller's model never made.
TEST(SqpLadderSeam, AStopOnTheSwitchRowEndsTheSolveWithoutTheRegularizedRestart) {
    const SeamReset guard;
    Seam::fail_restoration_walk_qps = 1;
    CountingCircleLineModel model;
    SqpOptions o = quiet();
    o.common.max_iterations = 200;
    ASSERT_EQ(o.advanced.restoration_curvature, SqpRestorationCurvature::kModelThenRegularized);
    SqpSolver solver(o);
    int depth1_rows = 0;
    solver.set_iteration_callback(
        [&](const IterationEvent &e) {
            // 12b-2: a phase is counted by its first record (iteration 0); the stop on that row
            // is followed only by the phase's TERMINAL record (same point; its action ignored).
            if ((e.sqp ? e.sqp->depth : Index{0}) >= 1) {
                depth1_rows += e.iteration == 0 ? 1 : 0;
                return CallbackAction::kStop;
            }
            return CallbackAction::kContinue;
        },
        IterationPayload::kAll, CallbackScope::kIncludeRestoration);
    const SqpResult sol = solver.solve(hven::detail::problem_ref(model), (model).start_point());
    ASSERT_EQ(Seam::forced_restoration, 1);
    EXPECT_EQ(sol.counters.diagnostics.restoration_curvature_switches, 1)
        << "the stop came on the switch row";
    EXPECT_EQ(depth1_rows, 1) << "no regularized phase ran after the stop";
    EXPECT_EQ(sol.status, SolveStatus::kInterrupted);
    EXPECT_FALSE(sol.infeasibility_certified);
    EXPECT_EQ(model.n_ce, sol.counters.evals_full + sol.counters.diagnostics.evals_values);
}

// UNDER kLbfgsDamped THE SHIPPED kModelThenRegularized IS kModel: the phase's QN model is
// convex by construction, so a failed phase subproblem is routed by the sub-solve itself
// and no exact-Hessian call is ever made.
TEST(SqpLadderSeam, UnderTheQuasiNewtonModeAFailedPhaseSubproblemDoesNotSwitch) {
    const SeamReset guard;
    Seam::fail_restoration_walk_qps = 1;
    CountingCircleLineModel model;
    SqpOptions o = quiet();
    o.hessian_mode = SqpHessianMode::kLbfgsDamped;
    o.common.max_iterations = 300;
    ASSERT_EQ(o.advanced.restoration_curvature, SqpRestorationCurvature::kModelThenRegularized);
    const SqpResult sol =
        SqpSolver(o).solve(hven::detail::problem_ref(model), (model).start_point());
    ASSERT_EQ(Seam::forced_restoration, 1);
    EXPECT_EQ(sol.counters.diagnostics.restoration_curvature_switches, 0);
    EXPECT_EQ(sol.counters.diagnostics.eval_hess_calls, 0);
    EXPECT_EQ(sol.status, SolveStatus::kInfeasible);
}

// THE SWITCH'S SECOND TRIGGER. The phase's first walk subproblem is
// forced kInfeasible and its elastic ladder exhausted. Under kModelThenRegularized the
// refusal of the nested request is the switch: the phase restarts from the unmoved iterate on
// the regularized model and certifies the same infeasible point. Declared pin move with the retry
// ladder: under kModel the exhausted ladder is now a routed failure inside the phase -- a
// rung is left at that iterate, so the phase goes on and certifies the same point (was: the
// nested request refused, numerical_error, no claim).
TEST(SqpLadderSeam, AnExhaustedElasticTierInsideThePhaseTakesTheRegularizedRestart) {
    for (const auto curvature :
         {SqpRestorationCurvature::kModelThenRegularized, SqpRestorationCurvature::kModel}) {
        const bool switches = curvature == SqpRestorationCurvature::kModelThenRegularized;
        SCOPED_TRACE(switches ? "kModelThenRegularized" : "kModel");
        const SeamReset guard;
        Seam::fail_restoration_walk_qps = 1;
        Seam::exhaust_restoration_elastic = 1;
        CountingCircleLineModel model;
        SqpOptions o = quiet();
        o.common.max_iterations = 200;
        o.advanced.restoration_curvature = curvature;
        const SqpResult sol =
            SqpSolver(o).solve(hven::detail::problem_ref(model), (model).start_point());
        ASSERT_EQ(Seam::forced_restoration, 1);
        ASSERT_EQ(Seam::exhaust_restoration_elastic, 0) << "the forced exit reached the knob";
        EXPECT_GE(sol.counters.elastic_activations, 1) << "the elastic tier ran first";
        EXPECT_EQ(sol.counters.restoration_entries, 1);
        EXPECT_EQ(sol.counters.diagnostics.restoration_curvature_switches, switches ? 1 : 0);
        EXPECT_EQ(sol.status, SolveStatus::kInfeasible);
        EXPECT_TRUE(hven::test_support::stationary_and_unproved(sol));
        const double t = 1.0 / std::sqrt(2.0);
        EXPECT_NEAR(sol.x(0), t, 1e-5);
        EXPECT_NEAR(sol.x(1), t, 1e-5);
        EXPECT_EQ(model.n_ce, sol.counters.evals_full + sol.counters.diagnostics.evals_values);
    }
}

// THE EVALUATION IDENTITY WITH BOTH ROW KINDS. min x0 + x1 s.t.
// x0^2 + x1^2 = 1, 2 - x0 - x1 <= 0 is infeasible with the same h-minimizer as the
// equality pair above. The regularized wrapper reads h at a point it has not evaluated
// through BOTH eval_ce and eval_ci, and that is ONE values query: every row block of the
// caller's model is read exactly once per counted query, on the forced switch and off it.
namespace {
class CountingCircleHalfPlaneModel final : public NlpModel {
  public:
    mutable Index n_ce = 0;
    mutable Index n_ci = 0;
    Index n() const override { return 2; }
    Index me() const override { return 1; }
    Index mi() const override { return 1; }
    double eval_f(const Vec &x) const override { return x(0) + x(1); }
    Vec eval_grad(const Vec &) const override { return Vec::Ones(2); }
    Vec eval_ce(const Vec &x) const override {
        ++n_ce;
        Vec c(1);
        c << x(0) * x(0) + x(1) * x(1) - 1.0;
        return c;
    }
    Vec eval_ci(const Vec &x) const override {
        ++n_ci;
        Vec c(1);
        c << 2.0 - x(0) - x(1);
        return c;
    }
    SpMatRM eval_hess(const Vec &, double, const Vec &lambda_e, const Vec &) const override {
        SpMatRM h(2, 2);
        h.insert(0, 0) = 2.0 * lambda_e(0);
        h.insert(1, 1) = 2.0 * lambda_e(0);
        h.makeCompressed();
        return h;
    }
    Eigen::SparseMatrix<double, Eigen::RowMajor> eval_jac_e(const Vec &x) const override {
        Eigen::SparseMatrix<double, Eigen::RowMajor> j(1, 2);
        j.insert(0, 0) = 2.0 * x(0);
        j.insert(0, 1) = 2.0 * x(1);
        j.makeCompressed();
        return j;
    }
    Eigen::SparseMatrix<double, Eigen::RowMajor> eval_jac_i(const Vec &) const override {
        Eigen::SparseMatrix<double, Eigen::RowMajor> j(1, 2);
        j.insert(0, 0) = -1.0;
        j.insert(0, 1) = -1.0;
        j.makeCompressed();
        return j;
    }
    const Vec &lower() const override {
        static const Vec l = Vec::Constant(2, -1e20);
        return l;
    }
    const Vec &upper() const override {
        static const Vec u = Vec::Constant(2, 1e20);
        return u;
    }
    Vec start_point() const override { return Vec::Constant(2, 2.0); }
};
} // namespace

namespace {
// F9's inconsistent duplicate pair (test_equality_basis_driver.cpp) WITHOUT the equality basis:
// c0 = x0 - 1, c1 = x0 - 1.001, the start (1.0005, 0) their least-squares point and the
// objective's own stationary point, so QP 0 is inconsistent and its elastic optimum is the zero
// step with both slacks open (l1 0.001): an exhausted ladder at h = 0.001.
QpAsNlpModel inconsistent_pair_model() {
    QpProblem qp;
    qp.H = SpMatRM(2, 2);
    qp.H.insert(0, 0) = 2.0;
    qp.H.insert(1, 1) = 2.0;
    qp.g = Vec(2);
    qp.g << -2.0 * 1.0005, 0.0;
    Eigen::MatrixXd A(2, 2);
    A << 1.0, 0.0, 1.0, 0.0;
    qp.Ae = A.sparseView();
    qp.be = vec2(1.0, 1.001);
    qp.Ai = SpMatRM(0, 2);
    qp.bi = Vec(0);
    qp.lower = Vec::Constant(2, -10.0);
    qp.upper = Vec::Constant(2, 10.0);
    return QpAsNlpModel(std::move(qp), vec2(1.0005, 0.0));
}

// The pair's first major under the seam: the ladder ran, the row is an elastic row that
// asked for restoration, and the solve ended where the unseamed control does, far inside
// max_iter -- never the zero step committed to the iteration cap.
void expect_first_major_restores(const SqpResult &sol, const SqpResult &control,
                                 const SqpOptions &o) {
    EXPECT_GE(Seam::off_rows_forced, 1);
    EXPECT_GE(sol.counters.elastic_activations, 1);
    EXPECT_GE(sol.counters.restoration_entries, 1);
    // The solve's first elastic row (QP 0's, with the equality basis off).
    const auto row =
        std::find_if(sol.history.begin(), sol.history.end(),
                     [](const IterationRecord &r) { return r.sqp->elastic.value_or(false); });
    ASSERT_NE(row, sol.history.end());
    EXPECT_EQ(row->sqp->verdict, StepVerdict::kRestore);
    EXPECT_NE(sol.status, SolveStatus::kIterationLimit);
    EXPECT_LT(sol.counters.major_iters, o.common.max_iterations);
    EXPECT_EQ(sol.status, control.status);
}
} // namespace

// WC (3): the rung the excuse returned -- p = 0, s = 0, kOptimal, both rows open by 5e-4 -- read
// `closed` on its slacks and handed the driver a usable zero step. The rung-residual bound reads
// the open rows: not closed, not reduced, no objective promise, so the ladder is exhausted. The
// pair's QP 0 directly (p0 = -5e-4 and p0 = +5e-4), both arms; `report_reads_slacks_only` shows
// the seam reproduces the defect's verdict.
TEST(SqpLadderSeam, WalkCapARungOffItsRowsIsNotClosed) {
    QpProblem qp;
    qp.H = SpMatRM(2, 2);
    qp.H.insert(0, 0) = 2.0;
    qp.H.insert(1, 1) = 2.0;
    qp.g = Vec::Zero(2);
    Eigen::MatrixXd A(2, 2);
    A << 1.0, 0.0, 1.0, 0.0;
    qp.Ae = A.sparseView();
    qp.be = vec2(-5.0e-4, 5.0e-4);
    qp.Ai = SpMatRM(0, 2);
    qp.bi = Vec(0);
    qp.lower = vec2(-10.0 - 1.0005, -10.0);
    qp.upper = vec2(10.0 - 1.0005, 10.0);
    for (const auto policy :
         {SqpOptions{}.linear.dense_policy, hven::linear::DensePolicy::kNever}) {
        for (const bool slacks_only : {false, true}) {
            SCOPED_TRACE(::testing::Message() << "policy " << static_cast<int>(policy)
                                              << " slacks_only " << slacks_only);
            const SeamReset guard;
            Seam::off_rows_rungs = 1;
            Seam::report_reads_slacks_only = slacks_only;
            const SqpOptions o = quiet();
            QpEngine engine(o.qp, 0, policy, hven::detail::QpExperimental{});
            SqpCounters counters;
            const ElasticLadderReport report =
                run_elastic_ladder(engine, qp, ElasticSeedSource{},
                                   std::numeric_limits<double>::infinity(), o, counters);
            ASSERT_EQ(Seam::off_rows_forced, 1);
            ASSERT_EQ(report.qp_status, QpStatus::kOptimal);
            EXPECT_EQ(report.slack_l1, 0.0) << "the seam's rung: every slack shut";
            EXPECT_EQ(report.step_norm, 0.0) << "the seam's rung: the zero step";
            EXPECT_NEAR(report.rung_residual_l1, 1.0e-3, 1e-15) << "both rows open by 5e-4";
            EXPECT_FALSE(report.promises_f);
            if (slacks_only) {
                EXPECT_TRUE(report.closed) << "the defect's verdict, reproduced";
                EXPECT_TRUE(report.usable);
            } else {
                EXPECT_FALSE(report.closed);
                EXPECT_FALSE(report.reduced);
                EXPECT_FALSE(report.usable) << "exhausted: the driver restores";
            }
        }
    }
}

// WC (2): the same rung judged on its slacks alone (the report before the bound) is closed and
// usable, so the driver receives a zero elastic step at h = 0.001 > feas_tol. KLV's ||d|| = 0
// short-circuit would commit it unjudged at every major; it is exhaustion, routed to restoration.
TEST(SqpLadderSeam, WalkCapAZeroElasticStepAtAnInfeasibleIterateIsExhaustion) {
    for (const auto policy :
         {SqpOptions{}.linear.dense_policy, hven::linear::DensePolicy::kNever}) {
        SCOPED_TRACE(static_cast<int>(policy));
        QpAsNlpModel model = inconsistent_pair_model();
        SqpOptions o = quiet();
        o.linear.dense_policy = policy;
        o.common.max_iterations = 100;
        o.advanced.equality_basis = false; // QP 0 carries both rows: the elastic tier's own
        Seam::reset();
        const SqpResult control =
            SqpSolver(o).solve(hven::detail::problem_ref(model), (model).start_point());
        ASSERT_GE(control.history.size(), 2u); // 12b-2: the first attempt is on record 1
        ASSERT_TRUE(control.history[1].sqp->elastic.value_or(false));
        ASSERT_EQ(control.history[1].sqp->verdict.value_or(hven::StepVerdict::kReject),
                  StepVerdict::kRestore)
            << "fixture premise: the genuine ladder is exhausted at major 0";
        const SeamReset guard;
        Seam::off_rows_rungs = 1000;
        Seam::report_reads_slacks_only = true;
        const SqpResult sol =
            SqpSolver(o).solve(hven::detail::problem_ref(model), (model).start_point());
        expect_first_major_restores(sol, control, o);
    }
}

// A RUNG OFF ITS ROWS DOES NOT STOP THE CLIMB. Consistent rows (x0 = 5e-4, twice): the genuine
// first rung is shut and the ladder stops there. With that rung replaced by the zero step off
// its rows (slacks 0, rows open by 1e-3) the slacks read shut but the rows do not, so the ladder
// escalates.
TEST(SqpLadderSeam, WalkCapARungOffItsRowsDoesNotStopTheEscalation) {
    QpProblem qp;
    qp.H = SpMatRM(2, 2);
    qp.H.insert(0, 0) = 2.0;
    qp.H.insert(1, 1) = 2.0;
    qp.g = Vec::Zero(2);
    Eigen::MatrixXd A(2, 2);
    A << 1.0, 0.0, 1.0, 0.0;
    qp.Ae = A.sparseView();
    qp.be = vec2(5.0e-4, 5.0e-4);
    qp.Ai = SpMatRM(0, 2);
    qp.bi = Vec(0);
    qp.lower = vec2(-10.0 - 1.0005, -10.0);
    qp.upper = vec2(10.0 - 1.0005, 10.0);
    Index escalations_control = -1;
    for (const int forced : {0, 1}) {
        SCOPED_TRACE(forced);
        const SeamReset guard;
        Seam::off_rows_inloop_rungs = forced;
        const SqpOptions o = quiet();
        QpEngine engine(o.qp, 0, SqpOptions{}.linear.dense_policy, hven::detail::QpExperimental{});
        SqpCounters counters;
        const ElasticLadderReport report = run_elastic_ladder(
            engine, qp, ElasticSeedSource{}, std::numeric_limits<double>::infinity(), o, counters);
        ASSERT_EQ(Seam::off_rows_forced, forced);
        ASSERT_EQ(report.qp_status, QpStatus::kOptimal);
        if (forced == 0) {
            escalations_control = counters.diagnostics.elastic_escalations;
            EXPECT_EQ(escalations_control, 0) << "fixture premise: the genuine rung is shut";
        } else {
            EXPECT_GE(counters.diagnostics.elastic_escalations, 1)
                << "the off-rows rung is not shut";
        }
    }
}

TEST(SqpLadderSeam, EveryRowBlockIsReadOncePerCountedQueryWithBothRowKinds) {
    for (const int forced : {0, 1}) {
        SCOPED_TRACE(forced);
        const SeamReset guard;
        Seam::fail_restoration_walk_qps = forced;
        CountingCircleHalfPlaneModel model;
        SqpOptions o = quiet();
        o.common.max_iterations = 200;
        const SqpResult sol =
            SqpSolver(o).solve(hven::detail::problem_ref(model), (model).start_point());
        ASSERT_EQ(Seam::forced_restoration, forced);
        ASSERT_GE(sol.counters.restoration_entries, 1) << "fixture premise: the phase runs";
        EXPECT_EQ(sol.counters.diagnostics.restoration_curvature_switches, forced);
        EXPECT_EQ(sol.status, SolveStatus::kInfeasible);
        EXPECT_TRUE(hven::test_support::stationary_and_unproved(sol));
        EXPECT_EQ(model.n_ce, sol.counters.evals_full + sol.counters.diagnostics.evals_values);
        EXPECT_EQ(model.n_ci, sol.counters.evals_full + sol.counters.diagnostics.evals_values);
    }
}

namespace {
// test_sqp_solver.cpp's W2T7ScaledInconsistentEqualitiesModel (the T7F1 fixture): two parallel
// equalities s*(x0 + x1 -+ 2) = 0 on a box, inconsistent, so the solve ends in the restoration
// phase whose feasibility sub-solve is entered at an infeasible stationary point.
class ScaledInconsistentEqualitiesModel : public NlpModel {
  public:
    ScaledInconsistentEqualitiesModel(double s, double b, double a) : s_(s), b_(b), a_(a) {}
    Index n() const override { return 2; }
    Index me() const override { return 2; }
    Index mi() const override { return 0; }
    double eval_f(const Vec &x) const override { return 0.5 * x.squaredNorm(); }
    Vec eval_grad(const Vec &x) const override { return x; }
    Vec eval_ce(const Vec &x) const override {
        Vec c(2);
        c << s_ * (x(0) + x(1) - 2.0), s_ * (x(0) + x(1) + 2.0);
        return c;
    }
    Vec eval_ci(const Vec &) const override { return Vec(0); }
    SpMatRM eval_hess(const Vec &, double obj_scale, const Vec &, const Vec &) const override {
        SpMatRM h(2, 2);
        h.insert(0, 0) = obj_scale;
        h.insert(1, 1) = obj_scale;
        h.makeCompressed();
        return h;
    }
    SpMatRM eval_jac_e(const Vec &) const override {
        SpMatRM j(2, 2);
        j.insert(0, 0) = s_;
        j.insert(0, 1) = s_;
        j.insert(1, 0) = s_;
        j.insert(1, 1) = s_;
        j.makeCompressed();
        return j;
    }
    SpMatRM eval_jac_i(const Vec &) const override { return SpMatRM(0, 2); }
    const Vec &lower() const override {
        lo_ = Vec::Constant(2, -b_);
        return lo_;
    }
    const Vec &upper() const override {
        up_ = Vec::Constant(2, b_);
        return up_;
    }
    Vec start_point() const override { return Vec::Constant(2, a_); }

  private:
    double s_, b_, a_;
    mutable Vec lo_, up_;
};
} // namespace

// ZERO-STEP AGREEMENT (macOS/Accelerate runs 43719577164, 43720140103, 43720765090). Inside the
// restoration sub-solve the walk answered a step of 1.07e-10 where MKL answers exactly 0. The
// walk reads that as no motion (step_tol = feasibility_tol * max(1, |x|), 1e-9); the driver's
// zero-step short-circuit used 1e-12, judged the noise, and the funnel rejected it 34 times: the
// multipliers were discarded, the radius collapsed and the solve ended kNumericalError,
// uncertified. The seam adds 1e-10 to the walk's no-motion restoration steps; the verdict must
// stay the certified kInfeasible the unperturbed solve reaches, on every mode and both arms.
TEST(SqpLadderSeam, ZeroStepANoiseStepTheWalkReadsAsNoMotionIsAZeroStepToTheDriver) {
    for (const auto policy :
         {hven::linear::DensePolicy::kAuto, hven::linear::DensePolicy::kNever}) {
        for (const QpMode mode : {QpMode::kWalk, QpMode::kSsn, QpMode::kIpqp}) {
            SCOPED_TRACE(
                fmt::format("policy {} mode {}", static_cast<int>(policy), static_cast<int>(mode)));
            SqpOptions o = quiet();
            o.linear.dense_policy = policy;
            o.advanced.equality_basis = false;
            o.qp_mode = mode;
            o.common.max_iterations = 60;
            ScaledInconsistentEqualitiesModel model(1.0e2, 2.0, 0.5);
            Seam::reset();
            const SqpResult control =
                SqpSolver(o).solve(hven::detail::problem_ref(model), model.start_point());
            ASSERT_EQ(control.status, SolveStatus::kInfeasible) << "fixture premise";
            ASSERT_TRUE(control.infeasibility_certified);
            const SeamReset guard;
            Seam::perturb_restoration_walk_step = 1.0e-10;
            const SqpResult sol =
                SqpSolver(o).solve(hven::detail::problem_ref(model), model.start_point());
            EXPECT_GE(Seam::perturbed_restoration_steps, 1) << "the seam must have fired";
            EXPECT_GE(sol.counters.restoration_iters, 1);
            EXPECT_EQ(sol.status, SolveStatus::kInfeasible);
            EXPECT_TRUE(sol.infeasibility_certified);
            EXPECT_LT(sol.counters.major_iters, o.common.max_iterations);
        }
    }
}

// ---------------------------------------------------------------------------
// The QP-failure retry ladder, the stagnation projection and the floor exit
// ---------------------------------------------------------------------------

namespace {

Index rungs_taken(const SqpResult &r) {
    return r.counters.diagnostics.qp_retry_rung_shrink + r.counters.diagnostics.qp_retry_rung_cold +
           r.counters.diagnostics.qp_retry_rung_algebra +
           r.counters.diagnostics.qp_retry_rung_regularization;
}

// The feasible-start G2 exit (declared pin move for the four fixtures below that end on spent rungs
// at the FEASIBLE start (0, 2)): the floor rule no longer requests a restoration there -- it
// resumed at once and only reset the radius, after which these fixtures' forced failures had run
// out and the solve finished. The solve now ends with the subproblem failure, at the start point.
void expect_failure_at_line_start(const SqpResult &r) {
    EXPECT_EQ(r.status, SolveStatus::kNumericalError) << r.message;
    EXPECT_EQ(r.stop_reason, StopReason::kSubproblemFailure);
    EXPECT_EQ(r.counters.restoration_entries, 0);
    EXPECT_EQ(r.x(0), 0.0);
    EXPECT_EQ(r.x(1), 2.0);
}

SqpResult solve_line(const Vec &x0, const SqpOptions &o = quiet()) {
    QpAsNlpModel model = line_model(x0);
    SqpSolver driver(o);
    return driver.solve(hven::detail::problem_ref(model), (model).start_point());
}

} // namespace

// Routed failures at one feasible iterate each take a different rung: R1 (the forced step reaches
// past the shrunk radius), R3 (no seed to drop, so R2 is skipped), then none (R4 needs a dependent
// or zero-motion exit), so the floor rule is reached -- at a feasible iterate, where it now ends
// the solve (the feasible-start G2 exit) instead of requesting restoration. The forced iterate is
// the same point each time and the shrink left the walk's counts unchanged: the second attempt is a
// replay.
TEST(Rf1RetryLadderSeam, EachRoutedFailureTakesADifferentRung) {
    const SeamReset guard;
    Seam::fail_walk_qps = 3;
    Seam::as_e2_termination = false;
    Seam::forced_point = {0.5, 1.5};
    const SqpResult sol = solve_line(vec2(0.0, 2.0));
    EXPECT_EQ(Seam::forced, 3);
    EXPECT_EQ(sol.counters.qp_failures_routed, 3);
    EXPECT_EQ(sol.counters.diagnostics.qp_retry_replays, 1);
    EXPECT_EQ(sol.counters.diagnostics.qp_retry_rung_shrink, 1);
    EXPECT_EQ(sol.counters.diagnostics.qp_retry_rung_cold, 0);
    EXPECT_EQ(sol.counters.diagnostics.qp_retry_rung_algebra, 1);
    EXPECT_EQ(rungs_taken(sol), 2);
    expect_failure_at_line_start(sol);
}

// A dependent-blocker failure reaches R4 once the others are spent (budget raised to four).
TEST(Rf1RetryLadderSeam, ADependentBlockerFailureReachesTheRegularizationRung) {
    const SeamReset guard;
    Seam::fail_walk_qps = 4;
    Seam::as_e2_termination = true; // at a feasible iterate the E2 route does not apply
    Seam::forced_point = {0.5, 1.5};
    SqpOptions o = quiet();
    o.advanced.max_consecutive_qp_failures = 4;
    const SqpResult sol = solve_line(vec2(0.0, 2.0), o);
    EXPECT_EQ(Seam::forced, 4);
    EXPECT_EQ(sol.counters.diagnostics.qp_retry_rung_regularization, 1);
    EXPECT_EQ(rungs_taken(sol), 3); // R1, R3, R4
    expect_failure_at_line_start(sol);
}

// THE REPLAY GUARD: three failures with one fingerprint are one charged failure and two replays.
TEST(Rf1RetryLadderSeam, AnIdenticalFailureIsCountedAsAReplayAndNotCharged) {
    const SeamReset guard;
    Seam::fail_walk_qps = 3;
    Seam::as_e2_termination = false;
    Seam::as_replay = true;
    Seam::forced_point = {0.5, 1.5};
    const SqpResult sol = solve_line(vec2(0.0, 2.0));
    EXPECT_EQ(Seam::forced, 3);
    EXPECT_EQ(sol.counters.diagnostics.qp_retry_replays, 2);
    EXPECT_EQ(sol.counters.qp_failures_routed, 3);
    EXPECT_EQ(sol.counters.diagnostics.qp_failures_in_a_row_peak, 1);
    expect_failure_at_line_start(sol);
}

// AFTER THE RUNGS, an infeasible linearization goes to the elastic tier.
TEST(Rf1RetryLadderSeam, SpentRungsAtAnInfeasibleIterateGoElastic) {
    const SeamReset guard;
    Seam::fail_walk_qps = 4;
    Seam::as_e2_termination = false;
    Seam::forced_point = {0.5, 0.5};
    const SqpResult sol = solve_line(vec2(0.0, 0.0));
    EXPECT_EQ(Seam::forced, 4);
    EXPECT_EQ(sol.counters.qp_failures_routed, 3);
    EXPECT_GE(sol.counters.elastic_activations, 1);
    expect_line_optimum(sol);
}

// THE STAGNATION PROJECTION: an off-box stagnation iterate is projected and routed.
TEST(Rf1RetryLadderSeam, AnOffBoxStagnationIterateIsProjectedAndRouted) {
    const SeamReset guard;
    Seam::fail_walk_qps = 1;
    Seam::as_e2_termination = false;
    Seam::as_stagnation_stop = true;
    Seam::forced_point = {0.0, 15.0}; // outside the box [-10, 10]
    const SqpResult sol = solve_line(vec2(0.0, 2.0));
    EXPECT_EQ(Seam::forced, 1);
    EXPECT_EQ(sol.counters.diagnostics.qp_failure_box_projections, 1);
    EXPECT_EQ(sol.counters.qp_failures_routed, 1);
    expect_line_optimum(sol);
}

// ... and only a stagnation stop: any other off-box failure is refused as before.
TEST(Rf1RetryLadderSeam, AnOffBoxFailureOfAnotherKindIsNotProjected) {
    const SeamReset guard;
    Seam::fail_walk_qps = 1;
    Seam::as_e2_termination = false;
    Seam::forced_point = {0.0, 15.0};
    const SqpResult sol = solve_line(vec2(0.0, 2.0));
    EXPECT_EQ(Seam::forced, 1);
    EXPECT_EQ(sol.counters.diagnostics.qp_failure_box_projections, 0);
    EXPECT_EQ(sol.counters.qp_failures_routed, 0);
    EXPECT_NE(sol.status, SolveStatus::kOptimal);
}

// THE FLOOR EXIT: failures that promise nothing at a feasible point end the solve
// stalled at the floor instead of entering a no-op restoration.
TEST(Rf1RetryLadderSeam, ANoMotionFailureAtAFeasiblePointEndsAtTheFloor) {
    const SeamReset guard;
    Seam::fail_walk_qps = 1000;
    Seam::as_e2_termination = false;
    Seam::forced_point = {0.0, 2.0}; // the iterate itself: a zero step, pred 0
    const SqpResult sol = solve_line(vec2(0.0, 2.0));
    EXPECT_EQ(sol.counters.diagnostics.trust_region_floor_exits, 1);
    EXPECT_EQ(sol.counters.restoration_entries, 0);
    EXPECT_EQ(sol.status, SolveStatus::kStalled);
    EXPECT_EQ(sol.stop_reason, StopReason::kTrustRegionFloor);
}

// ... and a failure that still promises a decrease no longer requests restoration at a feasible
// point (the feasible-start G2 exit, reversing the retry ladder's original "requests restoration
// as before"; renamed from AFailureThatPromisesADecreaseStillRequestsRestoration): it ends with
// the subproblem failure.
TEST(Rf1RetryLadderSeam, AFailureThatPromisesADecreaseAtAFeasiblePointEndsWithTheFailure) {
    const SeamReset guard;
    Seam::fail_walk_qps = 1000;
    Seam::as_e2_termination = false;
    Seam::forced_point = {0.5, 1.5};
    const SqpResult sol = solve_line(vec2(0.0, 2.0));
    EXPECT_EQ(sol.counters.diagnostics.trust_region_floor_exits, 0);
    expect_failure_at_line_start(sol);
}

// THE FAILURE STILL PROPAGATES (moved here from SqpSolverQpFailure.RepeatedQpNumericalErrorStill
// Propagates, whose TwinSaddle fixture the retry ladder's rungs now rescue -- that rescue is pinned
// on its own, SqpSolverQpFailure.TheRungsRescueTheTwinSaddleAtABudgetOfOne). Every walk QP is
// forced to fail at a feasible iterate whose forced step still promises a decrease (so the floor
// exit does not apply) with a budget of one routed failure: the first failure takes a rung, the
// second finds the budget spent at h <= feas_tol and ends the solve kSubproblemFailure at the start
// point, in both algebras.
namespace {
SqpResult propagating_failure_solve(QpWorkingSetAlgebra algebra, double acceptable) {
    SqpOptions o = quiet();
    o.qp.working_set_algebra = algebra;
    o.advanced.max_consecutive_qp_failures = 1;
    o.termination.acceptable_stationarity_tol = std::max(acceptable, o.common.optimality_tol);
    o.termination.acceptable_equality_tol = std::max(acceptable, o.common.feasibility_tol);
    o.termination.acceptable_inequality_tol = std::max(acceptable, o.common.feasibility_tol);
    o.termination.acceptable_complementarity_tol = std::max(acceptable, o.common.optimality_tol);
    Seam::reset();
    Seam::fail_walk_qps = 1000;
    Seam::as_e2_termination = false;
    Seam::forced_point = {0.5, 1.5};
    return solve_line(vec2(0.0, 2.0), o);
}

// The same exit with every acceptable tolerance set to @p acceptable as given (v0.2.2: legal
// below convergence) and the convergence optimality_tol set to @p optimality_tol.
SqpResult propagating_failure_solve_raw(double acceptable, double optimality_tol) {
    SqpOptions o = quiet();
    o.advanced.max_consecutive_qp_failures = 1;
    o.common.optimality_tol = optimality_tol;
    o.termination.acceptable_stationarity_tol = acceptable;
    o.termination.acceptable_equality_tol = acceptable;
    o.termination.acceptable_inequality_tol = acceptable;
    o.termination.acceptable_complementarity_tol = acceptable;
    Seam::reset();
    Seam::fail_walk_qps = 1000;
    Seam::as_e2_termination = false;
    Seam::forced_point = {0.5, 1.5};
    return solve_line(vec2(0.0, 2.0), o);
}
} // namespace

TEST(Rf1RetryLadderSeam, ARepeatedSubproblemFailureStillPropagates) {
    const SeamReset guard;
    for (const auto algebra :
         {QpWorkingSetAlgebra::kSchurBorder, QpWorkingSetAlgebra::kRefactorize}) {
        SCOPED_TRACE(algebra == QpWorkingSetAlgebra::kSchurBorder ? "border" : "refactorize");
        const SqpResult sol = propagating_failure_solve(algebra, 0.0);
        std::printf("[ rf1 ] propagate: status=%d reason=%d rows=%zu routed=%ld rungs=%ld "
                    "resto=%ld floor=%ld elastic=%ld msg=%s\n",
                    static_cast<int>(sol.status), static_cast<int>(sol.stop_reason),
                    sol.history.size(), static_cast<long>(sol.counters.qp_failures_routed),
                    static_cast<long>(rungs_taken(sol)),
                    static_cast<long>(sol.counters.restoration_entries),
                    static_cast<long>(sol.counters.diagnostics.trust_region_floor_exits),
                    static_cast<long>(sol.counters.elastic_activations), sol.message.c_str());
        EXPECT_EQ(sol.status, SolveStatus::kNumericalError);
        EXPECT_EQ(sol.stop_reason, StopReason::kSubproblemFailure);
        EXPECT_EQ(sol.message,
                  "numerical error: the QP subproblem failed and its retry budget was spent");
        // 12b-2: the stepless start record, the routed failure's record (same point) and the
        // TERMINAL record of the failure that ended the solve (same point again).
        ASSERT_EQ(sol.history.size(), 3u);
        EXPECT_FALSE(sol.history[0].sqp->qp_solved.has_value());
        for (std::size_t k = 1; k < sol.history.size(); ++k) {
            const IterationRecord &row = sol.history[k];
            EXPECT_EQ(row.sqp->qp_status.value_or(QpStatus::kOptimal), QpStatus::kNumericalError);
            EXPECT_TRUE(row.sqp->qp_solved.value_or(false));
            EXPECT_EQ(row.step_norm, std::optional<double>(0.0));
        }
        EXPECT_EQ(sol.counters.qp_failures_routed, 1);
        EXPECT_EQ(rungs_taken(sol), 1);
        EXPECT_EQ(sol.counters.steps_accepted, 0);
        EXPECT_EQ(sol.counters.restoration_entries, 0);
        EXPECT_EQ(sol.counters.diagnostics.trust_region_floor_exits, 0);
        EXPECT_EQ(sol.counters.elastic_activations, 0);
        EXPECT_EQ(sol.x(0), 0.0) << "the exit is at the start point";
        EXPECT_EQ(sol.x(1), 2.0);
    }
}

// The same exit under a tier wide enough to admit its point (moved here with the fixture above
// from Rf1AcceptableLabel, test_sqp_solver.cpp): the label moves, nothing else does.
TEST(Rf1RetryLadderSeam, ASubproblemFailureAtAnAcceptablePointIsLabelledAndNothingElseMoves) {
    const SeamReset guard;
    const SqpResult tight = propagating_failure_solve(QpWorkingSetAlgebra::kSchurBorder, 0.0);
    const SqpResult wide = propagating_failure_solve(QpWorkingSetAlgebra::kSchurBorder, 1e10);
    ASSERT_EQ(tight.status, SolveStatus::kNumericalError);
    ASSERT_EQ(tight.stop_reason, StopReason::kSubproblemFailure);
    EXPECT_EQ(wide.status, SolveStatus::kAcceptable);
    EXPECT_EQ(wide.stop_reason, StopReason::kNone);
    EXPECT_EQ(wide.message, "converged to an acceptable level: the solve stopped at a point "
                            "inside the acceptable tolerances: exit subproblem_failure");
    EXPECT_EQ(wide.counters.major_iters, tight.counters.major_iters);
    EXPECT_EQ(wide.counters.factorizations, tight.counters.factorizations);
    EXPECT_EQ(wide.history.size(), tight.history.size());
    EXPECT_EQ(wide.f, tight.f);
    ASSERT_EQ(wide.x.size(), tight.x.size());
    EXPECT_TRUE((wide.x.array() == tight.x.array()).all());
}

// v0.2.2: an acceptable tier below convergence is legal and is read at the convergence
// tolerances. The same failure exit with every acceptable tolerance 1e-12 runs exactly as with the
// tier at the convergence tolerances (the `tight` solve above): its point (stationarity 2) fails
// both, the failure stands, and nothing else moves. (On this fixture no convergence tolerance
// admits the exit's point without the start point converging first, at optimality_tol 2; the
// admission side is pinned on the predicate, Rf1AcceptableLabel.TheTierIsReadNoTighterThan
// Convergence, and on the interior-point engine, UnscaledTermination.AnAcceptableTierBelow
// ConvergenceIsReadAtTheConvergenceTolerances.)
TEST(Rf1RetryLadderSeam, AnAcceptableTierBelowConvergenceIsReadAtTheConvergenceTolerances) {
    const SeamReset guard;
    const SqpResult tight = propagating_failure_solve(QpWorkingSetAlgebra::kSchurBorder, 0.0);
    const SqpResult below =
        propagating_failure_solve_raw(1e-12, SqpOptions{}.common.optimality_tol);
    ASSERT_EQ(tight.status, SolveStatus::kNumericalError);
    EXPECT_EQ(below.status, SolveStatus::kNumericalError) << below.message;
    EXPECT_EQ(below.stop_reason, StopReason::kSubproblemFailure);
    EXPECT_EQ(below.message, tight.message);
    EXPECT_EQ(below.counters.major_iters, tight.counters.major_iters);
    EXPECT_EQ(below.counters.factorizations, tight.counters.factorizations);
    EXPECT_EQ(below.history.size(), tight.history.size());
    EXPECT_EQ(below.f, tight.f);
    ASSERT_EQ(below.x.size(), tight.x.size());
    EXPECT_TRUE((below.x.array() == tight.x.array()).all());
}

// THE CALLER'S UNITS ON A ROW-SCALED SOLVE (v0.2.2). The propagating failure under the row layer
// with scaling_max_gradient 2e-5: the objective factor is 1e-5 (the start gradient's inf-norm
// is 2), so the exit's point, whose stationarity is 2 in the caller's units, measures 2e-5 in the
// engine's -- above the convergence tolerance (the start does not converge), inside the default
// acceptable tier (1e-4). The engine-unit test alone would label it; the caller-unit half refuses
// it, and the exit keeps its failure status. Under a tier wide enough for the caller-unit value
// (10) the same exit is labelled, and nothing else moves.
namespace {
SqpResult row_scaled_failure_solve(double acceptable_stationarity,
                                   const NlpModel *model = nullptr) {
    SqpOptions o = quiet();
    o.advanced.max_consecutive_qp_failures = 1;
    o.row_scaling = true;
    o.scaling_max_gradient = 2e-5;
    o.termination.acceptable_stationarity_tol = acceptable_stationarity;
    Seam::reset();
    Seam::fail_walk_qps = 1000;
    Seam::as_e2_termination = false;
    Seam::forced_point = {0.5, 1.5};
    if (model == nullptr) {
        return solve_line(vec2(0.0, 2.0), o);
    }
    SqpSolver driver(o);
    return driver.solve(hven::detail::problem_ref(*model), model->start_point());
}
} // namespace

TEST(Rf1RetryLadderSeam, ARowScaledExitInsideTheTierOnlyInEngineUnitsKeepsItsFailure) {
    const SeamReset guard;
    const double tier = SqpOptions{}.termination.acceptable_stationarity_tol;
    const SqpResult sol = row_scaled_failure_solve(tier);
    ASSERT_TRUE(sol.scaling.active);
    ASSERT_EQ(sol.scaling.objective, 1e-5) << "the fixture's objective factor";
    // The premise: the engine-unit measure passes the tier and fails convergence; the
    // caller-unit stationarity does not pass the tier.
    EXPECT_GT(sol.scaling.scaled_kkt_residual, SqpOptions{}.common.optimality_tol);
    EXPECT_LE(sol.scaling.scaled_kkt_residual, tier);
    EXPECT_GT(sol.stationarity, tier);
    EXPECT_EQ(sol.status, SolveStatus::kNumericalError) << sol.message;
    EXPECT_EQ(sol.stop_reason, StopReason::kSubproblemFailure);
    EXPECT_EQ(sol.message,
              "numerical error: the QP subproblem failed and its retry budget was spent");
    EXPECT_EQ(sol.x(0), 0.0);
    EXPECT_EQ(sol.x(1), 2.0);

    const SqpResult wide = row_scaled_failure_solve(10.0);
    EXPECT_EQ(wide.status, SolveStatus::kAcceptable) << wide.message;
    EXPECT_EQ(wide.stop_reason, StopReason::kNone);
    EXPECT_EQ(wide.counters.evals_full, sol.counters.evals_full)
        << "both exits took the caller-unit re-measurement";
    EXPECT_EQ(wide.counters.major_iters, sol.counters.major_iters);
    EXPECT_EQ(wide.counters.factorizations, sol.counters.factorizations);
    ASSERT_EQ(wide.x.size(), sol.x.size());
    EXPECT_TRUE((wide.x.array() == sol.x.array()).all());
}

// The label's caller-unit re-measurement is a trial evaluation: an EvaluationError there fails
// the label closed (the exit keeps its failure status) and is counted in evaluation_errors, the
// read charged to evals_full, as at every other failed trial evaluation. The line model throws at
// its fire_at-th gradient evaluation; the labelled solve above (tier 10) fixes the count, its last
// gradient read being the label's own.
namespace {
class GradientFaultLineModel final : public NlpModel {
  public:
    explicit GradientFaultLineModel(Index fire_at)
        : base_(line_model(vec2(0.0, 2.0))), fire_at_(fire_at) {}
    Index n() const override { return base_.n(); }
    Index me() const override { return base_.me(); }
    Index mi() const override { return base_.mi(); }
    double eval_f(const Vec &x) const override { return base_.eval_f(x); }
    Vec eval_grad(const Vec &x) const override {
        if (++calls_ == fire_at_) {
            throw hven::EvaluationError("GradientFaultLineModel: cannot evaluate here");
        }
        return base_.eval_grad(x);
    }
    Vec eval_ce(const Vec &x) const override { return base_.eval_ce(x); }
    Vec eval_ci(const Vec &x) const override { return base_.eval_ci(x); }
    SpMatRM eval_hess(const Vec &x, double obj_scale, const Vec &lambda_e,
                      const Vec &lambda_i) const override {
        return base_.eval_hess(x, obj_scale, lambda_e, lambda_i);
    }
    SpMatRM eval_jac_e(const Vec &x) const override { return base_.eval_jac_e(x); }
    SpMatRM eval_jac_i(const Vec &x) const override { return base_.eval_jac_i(x); }
    const Vec &lower() const override { return base_.lower(); }
    const Vec &upper() const override { return base_.upper(); }
    Vec start_point() const override { return base_.start_point(); }
    Index calls() const { return calls_; }

  private:
    QpAsNlpModel base_;
    Index fire_at_;
    mutable Index calls_ = 0;
};
} // namespace

TEST(Rf1RetryLadderSeam, AnEvaluationErrorInTheLabelsCallerUnitMeasurementFailsClosed) {
    const SeamReset guard;
    const GradientFaultLineModel counting(-1);
    const SqpResult ref = row_scaled_failure_solve(10.0, &counting);
    ASSERT_EQ(ref.status, SolveStatus::kAcceptable) << ref.message;
    ASSERT_EQ(ref.evaluation_errors.count, 0);
    ASSERT_GE(counting.calls(), 2);
    const GradientFaultLineModel faulty(counting.calls());
    SqpResult sol;
    ASSERT_NO_THROW(sol = row_scaled_failure_solve(10.0, &faulty));
    EXPECT_EQ(faulty.calls(), counting.calls()) << "the fault is the last gradient read";
    EXPECT_EQ(sol.status, SolveStatus::kNumericalError) << sol.message;
    EXPECT_EQ(sol.stop_reason, StopReason::kSubproblemFailure);
    EXPECT_EQ(sol.evaluation_errors.count, 1);
    EXPECT_NE(std::string::npos, sol.evaluation_errors.last_message.find("GradientFaultLineModel"));
    EXPECT_EQ(sol.counters.evals_full, ref.counters.evals_full) << "charged either way";
    EXPECT_EQ(sol.counters.major_iters, ref.counters.major_iters);
    ASSERT_EQ(sol.x.size(), ref.x.size());
    EXPECT_TRUE((sol.x.array() == ref.x.array()).all());
}

// A stalled phase ends kWorkLimit at its best-h point; the parent labels it
// kRestorationStalled (kStalled), not the caller's kWorkLimit. Re-pin: a window no longer
// cuts before the phase has made kRestorationStallMinPasses passes, so the circle/line fixture
// (a phase of five passes) is not cut at any window, and the phase that is cut here is the
// bouncing spread phase of TheStallExitTakesTheReductionResume, whose best h goes flat.
TEST(Rf1RestorationSeam, AStalledPhaseIsTheRestorationStalledStop) {
    const SeamReset guard;
    Seam::fail_walk_qps = 1000;
    Seam::as_e2_termination = false;
    Seam::forced_point = {1.0, 1.0};
    SpreadMissModel model(kNoClaimMiss);
    SqpOptions o = quiet();
    o.common.max_iterations = 200;
    o.trust_region_initial = 1.0;
    o.trust_region_min = 0.75;
    o.advanced.restoration_stall_factorizations = 2;
    o.advanced.restoration_resume_reduction = 0.0;
    const SqpResult sol =
        SqpSolver(o).solve(hven::detail::problem_ref(model), (model).start_point());
    EXPECT_EQ(sol.counters.restoration_entries, 1);
    EXPECT_EQ(sol.status, SolveStatus::kStalled);
    EXPECT_EQ(sol.stop_reason, StopReason::kRestorationStalled);
    EXPECT_FALSE(sol.infeasibility_certified);
}

// ... and the caller's own ceiling, when it is the smaller bound, stays kWorkLimit.
TEST(Rf1RestorationSeam, TheCallersCeilingInsideThePhaseStaysTheWorkLimit) {
    const SeamReset guard;
    CountingCircleLineModel model;
    SqpOptions o = quiet();
    o.common.max_iterations = 200;
    o.advanced.restoration_stall_factorizations = 100000;
    // Unforced, this fixture enters restoration once; a ceiling reached inside the phase.
    SqpOptions probe = o;
    const SqpResult free_run =
        SqpSolver(probe).solve(hven::detail::problem_ref(model), (model).start_point());
    ASSERT_EQ(free_run.counters.restoration_entries, 1);
    CountingCircleLineModel model2;
    o.common.max_factorizations = free_run.counters.factorizations - 1;
    const SqpResult sol =
        SqpSolver(o).solve(hven::detail::problem_ref(model2), (model2).start_point());
    EXPECT_EQ(sol.status, SolveStatus::kWorkLimit);
}

// Re-pin of the stalled-phase rule's two edges on one phase. The circle/line phase is entered at
// h_in = 1.0015 and certifies at h = 0.5858 in 5 majors; before the pass floor a window of 1
// factorization cut it after one major and a window of 2 let it run. The window now needs
// kRestorationStallMinPasses + 1 observed passes, so a five-pass phase is never cut, at a window of
// 0, 1 or 2 alike (the fall test itself is pinned on the window object, Rf1RestorationStall).
TEST(Rf1RestorationSeam, APhaseShorterThanThePassFloorIsNotCutAtAnyWindow) {
    const auto solve = [](Index window) {
        const SeamReset guard;
        CountingCircleLineModel model;
        SqpOptions o = quiet();
        o.common.max_iterations = 200;
        o.advanced.restoration_stall_factorizations = window;
        return SqpSolver(o).solve(hven::detail::problem_ref(model), (model).start_point());
    };
    const SqpResult none = solve(1000000);
    ASSERT_TRUE(hven::test_support::stationary_and_unproved(none))
        << "fixture premise: the phase ends in its own verdict";
    for (const Index window : {Index{0}, Index{1}, Index{2}}) {
        SCOPED_TRACE(window);
        const SqpResult cut = solve(window);
        EXPECT_NE(cut.status, SolveStatus::kStalled);
        EXPECT_NE(cut.stop_reason, StopReason::kRestorationStalled);
        EXPECT_EQ(cut.status, none.status);
        EXPECT_EQ(cut.counters.restoration_iters, none.counters.restoration_iters);
        EXPECT_EQ(cut.counters.factorizations, none.counters.factorizations);
        EXPECT_EQ(cut.infeasibility_certified, none.infeasibility_certified);
        EXPECT_EQ(cut.infeasibility_second_order, none.infeasibility_second_order);
    }
    const double t = 1.0 / std::sqrt(2.0);
    EXPECT_NEAR(none.x(0), t, 1e-5);
    EXPECT_NEAR(none.x(1), t, 1e-5);
}

// The CRESC50 must-kill: a row refusal on the phase's curvature-switch run
// takes the switch, exactly as a plain failure does; the retry ladder's any-h elastic route would
// run the elastic tier at the phase's feasible start instead and bypass the regularized restart.
TEST(Rf1RestorationSeam, ARowRefusalOnTheSwitchRunTakesTheSwitch) {
    const auto solve = [](bool row_refusal) {
        const SeamReset guard;
        Seam::fail_restoration_walk_qps = 1;
        Seam::restoration_as_row_refusal = row_refusal;
        CountingCircleLineModel model;
        SqpOptions o = quiet();
        o.common.max_iterations = 200;
        SqpResult r = SqpSolver(o).solve(hven::detail::problem_ref(model), (model).start_point());
        EXPECT_EQ(Seam::forced_restoration, 1);
        return r;
    };
    const SqpResult plain = solve(false);
    const SqpResult refused = solve(true);
    ASSERT_EQ(plain.counters.diagnostics.restoration_curvature_switches, 1);
    EXPECT_EQ(refused.counters.diagnostics.restoration_curvature_switches, 1);
    EXPECT_EQ(refused.counters.elastic_activations, plain.counters.elastic_activations);
    EXPECT_EQ(refused.counters.restoration_iters, plain.counters.restoration_iters);
    EXPECT_EQ(refused.status, SolveStatus::kInfeasible);
    EXPECT_TRUE(hven::test_support::stationary_and_unproved(refused));
}

// A must-kill: the reduction resume reads the stall's
// kWorkLimit. reduction_resume_solve's fixture, its phase bouncing around x0 = 0 at h ~ 1e-5
// (h_in = 10): with a window of 2 factorizations the phase stalls and hands back a point below
// 0.1 h_in, which resumes and is counted. With the reduction resume off, the same stall ends
// the solve kStalled / kRestorationStalled: the stall, not another exit, ended the phase.
TEST(Rf1RestorationSeam, TheStallExitTakesTheReductionResume) {
    const auto solve = [](double k) {
        const SeamReset guard;
        Seam::fail_walk_qps = 1000;
        Seam::as_e2_termination = false;
        Seam::forced_point = {1.0, 1.0};
        SpreadMissModel model(kNoClaimMiss);
        SqpOptions o = quiet();
        o.common.max_iterations = 200;
        o.trust_region_initial = 1.0;
        o.trust_region_min = 0.75;
        o.advanced.restoration_stall_factorizations = 2;
        o.advanced.restoration_resume_reduction = k;
        return SqpSolver(o).solve(hven::detail::problem_ref(model), (model).start_point());
    };
    const SqpResult off = solve(0.0);
    EXPECT_EQ(off.status, SolveStatus::kStalled);
    EXPECT_EQ(off.stop_reason, StopReason::kRestorationStalled);
    EXPECT_EQ(off.counters.diagnostics.restoration_reduction_resumes, 0);
    const SqpResult on = solve(0.1);
    EXPECT_EQ(on.counters.restoration_entries, 1);
    EXPECT_EQ(on.counters.diagnostics.restoration_reduction_resumes, 1);
    EXPECT_LE(on.counters.diagnostics.restoration_h_out,
              0.1 * on.counters.diagnostics.restoration_h_in);
    EXPECT_GT(on.counters.major_iters, off.counters.major_iters) << "the solve went on";
    EXPECT_FALSE(on.infeasibility_certified);
    EXPECT_FALSE(hven::test_support::stationary_and_unproved(on)) << "nor to a stationary point";
}

// A must-kill: the sub-driver hands back the point its
// order holds, not its last one. One linear row x0 = 0 entered at x0 = 20: every walk QP of the
// parent fails at its start point and every elastic ladder ends unusable (`off_rows_rungs`), so
// the parent requests restoration at major 0 (h_in = 20). Every phase iterate is feasible for the
// phase and lowers h (19, 17, 13 as the radius doubles), so unseamed the last point IS the best.
// The solve is capped at 4 majors, so the phase ends at the cap after three. With the seam's
// capture limit of 1 the order keeps the phase's first improvement (h = 19), and that point --
// worse than the phase's last (h = 13) -- is the one handed back. No unseamed small model was
// found that ends a phase at a non-optimal exit after a captured point worse than its last (the
// bouncing spread phase is never phase-feasible before it converges; the circle phase's
// walk-tolerance iterates are not capturable; RunawayValley's second phase bounces but captures
// nothing), so the limit makes the two points differ.
namespace {
class LinearRowModel final : public NlpModel {
  public:
    Index n() const override { return 2; }
    Index me() const override { return 1; }
    Index mi() const override { return 0; }
    double eval_f(const Vec &x) const override { return x(1) * x(1); }
    Vec eval_grad(const Vec &x) const override { return vec2(0.0, 2.0 * x(1)); }
    Vec eval_ce(const Vec &x) const override { return Vec::Constant(1, x(0)); }
    Vec eval_ci(const Vec &) const override { return Vec(0); }
    SpMatRM eval_hess(const Vec &, double obj_scale, const Vec &, const Vec &) const override {
        SpMatRM h(2, 2);
        h.insert(1, 1) = 2.0 * obj_scale;
        h.makeCompressed();
        return h;
    }
    SpMatRM eval_jac_e(const Vec &) const override {
        SpMatRM j(1, 2);
        j.insert(0, 0) = 1.0;
        j.makeCompressed();
        return j;
    }
    SpMatRM eval_jac_i(const Vec &) const override { return SpMatRM(0, 2); }
    const Vec &lower() const override {
        static const Vec l = Vec::Constant(2, -100.0);
        return l;
    }
    const Vec &upper() const override {
        static const Vec u = Vec::Constant(2, 100.0);
        return u;
    }
    Vec start_point() const override { return vec2(20.0, 1.0); }
};

SqpResult linear_row_hand_back(int capture_limit) {
    const SeamReset guard;
    Seam::fail_walk_qps = 1000;
    Seam::as_e2_termination = false;
    Seam::forced_point = {20.0, 1.0};
    Seam::off_rows_rungs = 1000;
    Seam::restoration_capture_limit = capture_limit;
    LinearRowModel model;
    SqpOptions o = quiet();
    o.common.max_iterations = 4;
    o.trust_region_initial = 1.0;
    o.trust_region_min = 0.75;
    return SqpSolver(o).solve(hven::detail::problem_ref(model), (model).start_point());
}
} // namespace

// I1 -- THE NO-WORSE EXIT. One variable, two rows that a single x cannot both meet:
//
//     cE_1 = 3 x,   cE_2 = 9.95 + 10/3 - x,   x0 = 10/3,  so cE(x0) = (10, 9.95), inf-norm 10.
//
// The linearization is inconsistent, so the main QP goes elastic; the seam's off-row rungs
// exhaust the ladder and restoration is requested. The phase minimizes the l1 sum, which falls at
// rate 2 as x falls -- while cE_2 RISES at rate 1, so every phase step lowers l1 and raises the
// inf-norm the convergence test reads. The budget stops the phase mid-way (kIterationLimit, no
// verdict): its point is worse than the entry in that measure, so the entry point is reported.
class TwoRowsOneVariableModel final : public NlpModel {
  public:
    Index n() const override { return 1; }
    Index me() const override { return 2; }
    Index mi() const override { return 0; }
    double eval_f(const Vec &x) const override { return 0.5 * x(0) * x(0); }
    Vec eval_grad(const Vec &x) const override { return Vec::Constant(1, x(0)); }
    Vec eval_ce(const Vec &x) const override {
        Vec c(2);
        c << 3.0 * x(0), 9.95 + 10.0 / 3.0 - x(0);
        return c;
    }
    Vec eval_ci(const Vec &) const override { return Vec(0); }
    SpMatRM eval_hess(const Vec &, double obj_scale, const Vec &, const Vec &) const override {
        SpMatRM h(1, 1);
        h.insert(0, 0) = obj_scale;
        h.makeCompressed();
        return h;
    }
    SpMatRM eval_jac_e(const Vec &) const override {
        SpMatRM j(2, 1);
        j.insert(0, 0) = 3.0;
        j.insert(1, 0) = -1.0;
        j.makeCompressed();
        return j;
    }
    SpMatRM eval_jac_i(const Vec &) const override { return SpMatRM(0, 1); }
    const Vec &lower() const override {
        static const Vec l = Vec::Constant(1, -100.0);
        return l;
    }
    const Vec &upper() const override {
        static const Vec u = Vec::Constant(1, 100.0);
        return u;
    }
    Vec start_point() const override { return Vec::Constant(1, 10.0 / 3.0); }
};

TEST(Rf1RestorationSeam, I1AFailedRestorationReportsNoWorseAPointThanItsEntry) {
    const SeamReset guard;
    Seam::off_rows_rungs = 1000; // the main loop's elastic ladder ends unusable
    TwoRowsOneVariableModel model;
    SqpOptions o = quiet();
    o.advanced.equality_basis = false; // both rows in the phase (no equality basis)
    o.common.max_iterations = 3;       // the budget ends the phase mid-way
    o.trust_region_initial = 1.0;
    const SqpResult sol = SqpSolver(o).solve(hven::detail::problem_ref(model), model.start_point());
    // The premise: one restoration, stopped by the budget, whose point lowered l1 and raised the
    // inf-norm above the entry's 10.
    ASSERT_EQ(sol.counters.restoration_entries, 1);
    ASSERT_GE(sol.counters.restoration_iters, 1);
    ASSERT_LT(sol.counters.diagnostics.restoration_h_out,
              sol.counters.diagnostics.restoration_h_in);
    ASSERT_GT(sol.counters.diagnostics.restoration_feas_out, 10.0 + 1e-9)
        << "the phase's point is worse";
    EXPECT_NE(sol.status, SolveStatus::kInfeasible);
    EXPECT_FALSE(sol.infeasibility_certified);
    // The exit reports the entry point, not the worse one.
    EXPECT_DOUBLE_EQ(sol.x(0), 10.0 / 3.0);
    EXPECT_LE(std::max(std::abs(model.eval_ce(sol.x)(0)), std::abs(model.eval_ce(sol.x)(1))),
              10.0 + 1e-12);
}

TEST(Rf1RestorationSeam, ThePhaseHandsBackItsBestPointNotItsLast) {
    const SqpResult free_run = linear_row_hand_back(0);
    ASSERT_EQ(free_run.counters.restoration_entries, 1);
    ASSERT_EQ(free_run.counters.restoration_iters, 3);
    EXPECT_EQ(free_run.status, SolveStatus::kIterationLimit);
    EXPECT_DOUBLE_EQ(free_run.counters.diagnostics.restoration_h_in, 20.0);
    EXPECT_DOUBLE_EQ(free_run.counters.diagnostics.restoration_h_out, 13.0)
        << "the last point is the best";
    const SqpResult limited = linear_row_hand_back(1);
    ASSERT_EQ(limited.counters.restoration_iters, 3) << "the limit moves no iterate";
    EXPECT_DOUBLE_EQ(limited.counters.diagnostics.restoration_h_out, 19.0)
        << "the order's point (the first improvement), not the phase's last";
    // The point that is returned is another one: the phase's iterate with the least largest
    // violation, which the capture limit does not touch.
    EXPECT_DOUBLE_EQ(limited.x(0), 13.0);
    EXPECT_DOUBLE_EQ(limited.x(0), free_run.x(0));
}

// The YORKNET 055-057 must-kill: the curvature-switch run's switch exit hands
// back no best point, so the regularized restart starts from the SWITCH point, as before the
// phase handed back its best point.
// linear_row_hand_back's phase (h 19, 17, 13 as the radius doubles), but its third walk subproblem
// fails, so the first run switches after two steps: its last point is h = 17. With the seam's
// capture limit of 1 the restoration order's best point is the first improvement (h = 19), worse
// than the switch point. The restart's start is the point the run handed back, so a solve with
// the limit must be the solve without it: the same phase rows (read off a callback at depth 1: the
// restart's first row stands at the point it was started from), the same counters, the same point.
// Handing the best point back instead starts the restart at h = 19 and moves them.
TEST(Rf1RestorationSeam, TheSwitchRunHandsBackItsSwitchPointNotItsBestPoint) {
    std::vector<double> rows_free, rows_limited;
    const auto solve = [](int capture_limit, std::vector<double> &phase_rows) {
        const SeamReset guard;
        Seam::fail_walk_qps = 1000;
        Seam::as_e2_termination = false;
        Seam::forced_point = {20.0, 1.0};
        Seam::off_rows_rungs = 1000;
        Seam::pass_restoration_walk_qps = 2;
        Seam::fail_restoration_walk_qps = 1;
        Seam::restoration_capture_limit = capture_limit;
        LinearRowModel model;
        SqpOptions o = quiet();
        o.common.max_iterations = 40;
        o.trust_region_initial = 1.0;
        o.trust_region_min = 0.75;
        SqpSolver solver(o);
        solver.set_iteration_callback(
            [&phase_rows](const IterationEvent &e) {
                if ((e.sqp ? e.sqp->depth : Index{0}) >= 1) {
                    phase_rows.push_back(e.x(0));
                }
                return CallbackAction::kContinue;
            },
            IterationPayload::kAll, CallbackScope::kIncludeRestoration);
        const SqpResult r = solver.solve(hven::detail::problem_ref(model), (model).start_point());
        EXPECT_EQ(Seam::forced_restoration, 1) << "the switch fired once";
        if (capture_limit > 0) {
            EXPECT_EQ(Seam::restoration_captures, 1) << "the premise: the order held h = 19";
        }
        return r;
    };
    const SqpResult free_run = solve(0, rows_free);
    ASSERT_EQ(free_run.counters.restoration_entries, 1);
    ASSERT_EQ(free_run.counters.diagnostics.restoration_curvature_switches, 1) << "fixture premise";
    const SqpResult limited = solve(1, rows_limited);
    EXPECT_EQ(rows_limited, rows_free) << "the restart starts where the switch run ended";
    ASSERT_EQ(limited.counters.diagnostics.restoration_curvature_switches, 1);
    EXPECT_EQ(limited.counters.restoration_iters, free_run.counters.restoration_iters);
    EXPECT_EQ(limited.counters.factorizations, free_run.counters.factorizations);
    EXPECT_EQ(limited.counters.major_iters, free_run.counters.major_iters);
    EXPECT_EQ(limited.counters.diagnostics.restoration_h_out,
              free_run.counters.diagnostics.restoration_h_out);
    EXPECT_EQ(limited.status, free_run.status);
    EXPECT_EQ(limited.x(0), free_run.x(0));
    EXPECT_EQ(limited.x(1), free_run.x(1));
}

// A phase that keeps falling survives its window by the fall test, not by the pass floor
// (the pin the five-pass circle/line fixture could no longer give). LinearRowModel's phase, run to
// its end from a small trust radius (0.25, doubling), takes eight passes with h falling 20 -> 0,
// far more than 10% over any five passes. With a window of one factorization every pass spans the
// window, so only the pass floor and the fall test decide: the phase is past the floor from the
// sixth pass and survives it because its best h has fallen against the reference five passes back.
// It is not cut and the solve equals the solve under a window that never binds. (A radius of 1.0
// ends the phase on its sixth pass, before the floor can be told from the fall test; a radius of
// 0.02 falls under 10% per five passes and is rightly cut.)
TEST(Rf1RestorationSeam, AFallingPhaseSurvivesItsWindowByTheFallTest) {
    const auto solve = [](Index window, std::size_t &phase_rows) {
        const SeamReset guard;
        Seam::fail_walk_qps = 1000;
        Seam::as_e2_termination = false;
        Seam::forced_point = {20.0, 1.0};
        Seam::off_rows_rungs = 1000;
        LinearRowModel model;
        SqpOptions o = quiet();
        o.common.max_iterations = 60;
        o.trust_region_initial = 0.25;
        o.trust_region_min = 0.01;
        o.advanced.restoration_stall_factorizations = window;
        SqpSolver solver(o);
        phase_rows = 0;
        solver.set_iteration_callback(
            [&phase_rows](const IterationEvent &e) {
                if (e.sqp && e.sqp->depth >= 1) {
                    ++phase_rows;
                }
                return CallbackAction::kContinue;
            },
            IterationPayload::kAll, CallbackScope::kIncludeRestoration);
        return solver.solve(hven::detail::problem_ref(model), (model).start_point());
    };
    std::size_t rows_never = 0, rows_one = 0;
    const SqpResult never = solve(1000000, rows_never);
    ASSERT_EQ(never.counters.restoration_entries, 1);
    ASSERT_GE(rows_never, hven::detail::kRestorationStallMinPasses + 3)
        << "fixture premise: the phase outlives the floor by two passes";
    const SqpResult one = solve(1, rows_one);
    EXPECT_NE(one.stop_reason, StopReason::kRestorationStalled);
    EXPECT_EQ(rows_one, rows_never);
    EXPECT_EQ(one.counters.restoration_iters, never.counters.restoration_iters);
    EXPECT_EQ(one.counters.factorizations, never.counters.factorizations);
    EXPECT_EQ(one.status, never.status);
}

// A must-kill: a regularized restart starts a fresh window. LinearRowModel's phase
// is the switch-point fixture's; the spread phase here is the one whose best h goes flat. The first
// run takes `pass` walk subproblems and fails the next, which switches to the regularized restart;
// the stall window is one factorization, so only the pass floor holds the phase open. A restart
// that inherited the first run's samples would be cut after the passes it needs to reach six in
// total; a fresh window needs five passes of the restart's own: the rows after the switch are
// counted, so a change to the first run cannot mask the mutant.
TEST(Rf1RestorationSeam, ARestartNeedsTheFloorsPassesOfItsOwn) {
    constexpr int kFirstRunPasses = 12;
    // Phase rows, in order: each row's subproblem status. The first run's failed subproblem (the
    // only row whose status is not kOptimal before the cut) is the last row of the first run; the
    // rows after it are the restart's own.
    std::vector<QpStatus> statuses;
    const SeamReset guard;
    Seam::fail_walk_qps = 1000;
    Seam::as_e2_termination = false;
    Seam::forced_point = {1.0, 1.0};
    Seam::pass_restoration_walk_qps = kFirstRunPasses;
    Seam::fail_restoration_walk_qps = 1;
    SpreadMissModel model(kNoClaimMiss);
    SqpOptions o = quiet();
    o.common.max_iterations = 200;
    o.trust_region_initial = 1.0;
    o.trust_region_min = 0.75;
    o.advanced.restoration_stall_factorizations = 1;
    o.advanced.restoration_resume_reduction = 0.0;
    SqpSolver solver(o);
    // The model's ten rows are one row ten times. Nine are set aside, and after the stall the phase
    // runs once more over every row: its rows are not the restart's, and are not counted.
    struct Over : hven::TraceSink {
        hven::Index rows = 0; // equality rows of the sub-solve that began last
        void on_solve_begin(const hven::SolveBeginTraceEvent &e) override {
            rows = e.sqp->equality_rows;
        }
    } over;
    solver.attach_trace(&over);
    solver.set_iteration_callback(
        [&statuses, &over](const IterationEvent &e) {
            if (e.sqp && e.sqp->depth >= 1 && over.rows == 1) {
                // An unsolved row's status is absent; it reads as not failed, as the
                // earlier default kOptimal did.
                statuses.push_back(e.sqp->qp_status.value_or(QpStatus::kOptimal));
            }
            return CallbackAction::kContinue;
        },
        IterationPayload::kAll, CallbackScope::kIncludeRestoration);
    const SqpResult sol = solver.solve(hven::detail::problem_ref(model), (model).start_point());
    ASSERT_EQ(sol.counters.diagnostics.restoration_curvature_switches, 1)
        << "fixture premise: a restart ran";
    EXPECT_EQ(sol.status, SolveStatus::kStalled);
    EXPECT_EQ(sol.stop_reason, StopReason::kRestorationStalled);
    const auto failed = std::find_if(statuses.begin(), statuses.end(),
                                     [](QpStatus q) { return q != QpStatus::kOptimal; });
    ASSERT_NE(failed, statuses.end()) << "fixture premise: the first run's failed subproblem";
    const std::size_t first_run_rows = static_cast<std::size_t>(failed - statuses.begin()) + 1;
    // 12b-2: the failed subproblem is on the record AFTER its point -- the first run's TERMINAL
    // record (same point) -- so the first run is its stepless first record, the twelve passes'
    // records and that terminal record.
    ASSERT_EQ(first_run_rows, static_cast<std::size_t>(kFirstRunPasses) + 2)
        << "fixture premise: twelve passes and the failed one";
    // The restart's own rows: the floor's five passes behind the reference, and the sixth is cut.
    // Measured: 6 with the fresh window, 3 without (the first run's twelve passes already behind
    // it). Rows of the first run play no part in this count.
    const std::size_t restart_rows = statuses.size() - first_run_rows;
    EXPECT_EQ(restart_rows, hven::detail::kRestorationStallMinPasses + 1);
}

// ---------------------------------------------------------------------------------------------
// Review fixes: fixtures through the ladder seam.
namespace {

// Every message the solve emitted, the per-kind string copied (the event holds a view).
struct MessageLog final : TraceSink {
    struct Row {
        MessageKind kind;
        std::string s;
    };
    std::vector<Row> rows;
    void on_message(const MessageTraceEvent &e) override {
        rows.push_back({e.kind, e.s ? std::string(*e.s) : std::string()});
    }
    Index count(MessageKind k) const {
        return static_cast<Index>(
            std::count_if(rows.begin(), rows.end(), [k](const Row &r) { return r.kind == k; }));
    }
    std::vector<std::string> strings_of(MessageKind k) const {
        std::vector<std::string> out;
        for (const Row &r : rows) {
            if (r.kind == k) {
                out.push_back(r.s);
            }
        }
        return out;
    }
};

[[maybe_unused]] SqpResult solve_logged(const NlpModel &model, const SqpOptions &o,
                                        MessageLog &log) {
    SqpSolver driver(o);
    driver.attach_trace(&log);
    return driver.solve(hven::detail::problem_ref(model), model.start_point());
}

// Dense equality rows given as function pointers; f = |x|^2 / 2 and an optional diagonal curvature
// on the LAST row (the saddle fixture).
class DenseRowsModel : public NlpModel {
  public:
    using Ce = Vec (*)(const Vec &);
    using Je = Mat (*)(const Vec &);
    DenseRowsModel(Index n, Index me, Ce ce, Je je, Vec x0, Mat last_row_curvature = Mat())
        : n_(n), me_(me), ce_(ce), je_(je), x0_(std::move(x0)), lower_(Vec::Constant(n, -100.0)),
          upper_(Vec::Constant(n, 100.0)), curv_(std::move(last_row_curvature)) {}
    Index n() const override { return n_; }
    Index me() const override { return me_; }
    Index mi() const override { return 0; }
    double eval_f(const Vec &x) const override { return 0.5 * x.squaredNorm(); }
    Vec eval_grad(const Vec &x) const override { return x; }
    Vec eval_ce(const Vec &x) const override { return ce_(x); }
    Vec eval_ci(const Vec &) const override { return Vec(0); }
    SpMatRM eval_hess(const Vec &, double obj_scale, const Vec &lambda_e,
                      const Vec &) const override {
        SpMatRM h(n_, n_);
        for (Index i = 0; i < n_; ++i) {
            double d = obj_scale;
            if (curv_.size() > 0) {
                d += lambda_e(me_ - 1) * curv_(i, i);
            }
            h.insert(i, i) = d;
        }
        h.makeCompressed();
        return h;
    }
    SpMatRM eval_jac_e(const Vec &x) const override {
        const Mat j = je_(x);
        SpMatRM s(me_, n_);
        for (Index r = 0; r < me_; ++r) {
            for (Index c = 0; c < n_; ++c) {
                s.insert(r, c) = j(r, c);
            }
        }
        s.makeCompressed();
        return s;
    }
    SpMatRM eval_jac_i(const Vec &) const override { return SpMatRM(0, n_); }
    const Vec &lower() const override { return lower_; }
    const Vec &upper() const override { return upper_; }
    Vec start_point() const override { return x0_; }

  private:
    Index n_, me_;
    Ce ce_;
    Je je_;
    Vec x0_, lower_, upper_;
    Mat curv_;
};

template <class Model> double inf_rows(const Model &m, const Vec &x) {
    const Vec c = m.eval_ce(x);
    return c.lpNorm<Eigen::Infinity>();
}

} // namespace

// B1: I1 exempts only a CERTIFIED kInfeasible. A second-order-refuted exit is kInfeasible
// and uncertified, and its restored point may be worse than the entry in the convergence test's
// measure. Rows (3u, 9.95 + 10/3 - u, 1 - v^2) at (10/3, 0): the phase lowers the l1 sum by
// lowering u (inf-norm up to 13.28) and stops at the v-saddle, which the check refutes with no
// escape budget.
TEST(Rf1RestorationSeam, B1AnUncertifiedRefutedExitIsNeverWorseThanItsEntry) {
    const SeamReset guard;
    Seam::off_rows_rungs = 1000;
    Mat curv = Mat::Zero(2, 2);
    curv(1, 1) = -2.0;
    DenseRowsModel model(
        2, 3,
        [](const Vec &x) {
            Vec c(3);
            c << 3.0 * x(0), 9.95 + 10.0 / 3.0 - x(0), 1.0 - x(1) * x(1);
            return c;
        },
        [](const Vec &x) {
            Mat j = Mat::Zero(3, 2);
            j(0, 0) = 3.0;
            j(1, 0) = -1.0;
            j(2, 1) = -2.0 * x(1);
            return j;
        },
        vec2(10.0 / 3.0, 0.0), curv);
    SqpOptions o = quiet();
    o.advanced.equality_basis = false;
    o.advanced.max_restoration_escapes = 0;
    o.hessian_mode = SqpHessianMode::kLbfgsDamped;
    o.common.max_iterations = 200;
    o.trust_region_initial = 1.0;
    const SqpResult sol = SqpSolver(o).solve(hven::detail::problem_ref(model), model.start_point());
    ASSERT_EQ(sol.counters.restoration_entries, 1);
    ASSERT_EQ(sol.status, SolveStatus::kNumericalError) << sol.message;
    ASSERT_FALSE(sol.infeasibility_certified);
    ASSERT_EQ(sol.stop_reason, StopReason::kRestorationSecondOrderRefuted);
    ASSERT_GT(sol.counters.diagnostics.restoration_feas_out, 10.0 + 1e-9)
        << "the phase's point is worse";
    EXPECT_LE(inf_rows(model, sol.x), 10.0 + 1e-12) << "reported point is worse than the entry";
}

// B1, the other uncertified route: the certificate gate refuses (restoration_proximity
// > 0 certified stationarity of h + P, not of h) on a convex pair whose restored point is worse in
// the inf-norm than the entry.
TEST(Rf1RestorationSeam, B1ACertificateGateRefusalIsNeverWorseThanItsEntry) {
    const SeamReset guard;
    Seam::off_rows_rungs = 1000;
    TwoRowsOneVariableModel model;
    SqpOptions o = quiet();
    o.advanced.equality_basis = false;
    o.experimental.set<hven::experimental::SqpRestorationProximity>(1.0);
    o.common.max_iterations = 200;
    o.trust_region_initial = 1.0;
    const SqpResult sol = SqpSolver(o).solve(hven::detail::problem_ref(model), model.start_point());
    ASSERT_EQ(sol.counters.restoration_entries, 1);
    ASSERT_EQ(sol.status, SolveStatus::kNumericalError) << sol.message;
    ASSERT_EQ(sol.stop_reason, StopReason::kRestorationNoClaim);
    ASSERT_FALSE(sol.infeasibility_certified);
    ASSERT_EQ(sol.infeasibility_second_order, SecondOrderCheckState::kNotRun) << "the gate refused";
    ASSERT_GT(sol.counters.diagnostics.restoration_feas_out, 10.0 + 1e-9)
        << "the phase's point is worse";
    EXPECT_LE(inf_rows(model, sol.x), 10.0 + 1e-12) << "reported point is worse than the entry";
}

// B2: G2's "feasible" is the convergence test's whole feasibility test. One row of
// gradient 1e4 (row factor 0.01) at residual 5e-5: the engine reads 5e-7 (inside 1e-6), the
// caller's units 5e-5 (outside). The convergence test refuses that point under scaling, so a
// solver failure there is not a failure at a feasible point and restoration is requested.
TEST(SqpLadderSeam, B2G2ReadsTheCallerUnitFeasibilityToo) {
    const SeamReset guard;
    // The failed QP at a row off in the caller's units goes to the elastic rung; that tier is
    // exhausted here so that the failure reaches the exit under test.
    Seam::exhaust_main_elastic = 1000;
    Seam::fail_walk_qps = 1000;
    Seam::as_e2_termination = false;
    DenseRowsModel model(
        2, 1,
        [](const Vec &x) {
            Vec c(1);
            c << 1e4 * (x(0) + x(1) - 2.0);
            return c;
        },
        [](const Vec &) {
            Mat j(1, 2);
            j << 1e4, 1e4;
            return j;
        },
        vec2(0.0, 2.0 + 5e-9));
    SqpOptions o = quiet();
    o.row_scaling = true;
    o.advanced.max_consecutive_qp_failures = 1000;
    const SqpResult sol = SqpSolver(o).solve(hven::detail::problem_ref(model), model.start_point());
    ASSERT_GE(Seam::forced, 2);
    ASSERT_TRUE(sol.scaling.active);
    ASSERT_NEAR(sol.scaling.row_min, 0.01, 1e-12);
    EXPECT_GE(sol.counters.restoration_entries, 1) << "G2 must not read engine units alone";
}

// Follow-up to B2: the trust-region-floor exit reads the same gates. The B2 fixture with every
// failed QP ending at a zero step (pred = 0, below the rounding floor): the engine gate passes
// (5e-7) and the caller-unit gate fails (5e-5). The floor exit must not fire there -- that point
// is not feasible by the convergence test -- so the failure reaches restoration (as in B2)
// instead of ending the solve kStalled / kTrustRegionFloor at once.
TEST(SqpLadderSeam, B2TrustRegionFloorExitReadsTheCallerUnitFeasibilityToo) {
    const SeamReset guard;
    // The failed QP at a row off in the caller's units goes to the elastic rung; that tier is
    // exhausted here so that the failure reaches the exit under test.
    Seam::exhaust_main_elastic = 1000;
    Seam::fail_walk_qps = 1000;
    Seam::as_e2_termination = false;
    Seam::forced_point = {0.0,
                          2.0 + 5e-9}; // the start point itself: a zero step, predicted decrease 0
    DenseRowsModel model(
        2, 1,
        [](const Vec &x) {
            Vec c(1);
            c << 1e4 * (x(0) + x(1) - 2.0);
            return c;
        },
        [](const Vec &) {
            Mat j(1, 2);
            j << 1e4, 1e4;
            return j;
        },
        vec2(0.0, 2.0 + 5e-9));
    SqpOptions o = quiet();
    o.row_scaling = true;
    o.advanced.max_consecutive_qp_failures = 1000;
    const SqpResult sol = SqpSolver(o).solve(hven::detail::problem_ref(model), model.start_point());
    ASSERT_GE(Seam::forced, 2);
    ASSERT_TRUE(sol.scaling.active);
    ASSERT_NEAR(sol.scaling.row_min, 0.01, 1e-12);
    // Restoration is requested (the old head ended the solve at the floor, entries 0). The solve
    // may well end at a floor exit LATER -- the restored point passes both gates -- so the floor
    // exit's count and the final stop reason are not asserted.
    // This holds the route to restoration; the floor exit's own reading of the caller's units is
    // held by QpRowLimitSolves.TheRejectedStepsFloorExitReadsTheCallersUnits.
    EXPECT_GE(sol.counters.restoration_entries, 1)
        << "the floor exit must not pre-empt restoration at a point the caller-unit gate refuses; "
        << "status " << static_cast<int>(sol.status) << ": " << sol.message;
}

// S4: an exhausted elastic ladder at a feasible point (a row-half refusal routes there at
// any h) that then ends the solve through G2 is a counted, traced subproblem failure, exactly once
// -- the same accounting the shared block gives every other failed subproblem.
TEST(SqpLadderSeam, S4AnExhaustedElasticG2ExitIsCountedAndTraced) {
    for (const bool iteration_limit : {false, true}) {
        SCOPED_TRACE(iteration_limit ? "kIterationLimit" : "kNumericalError");
        const SeamReset guard;
        Seam::fail_walk_qps = 1000; // every walk subproblem fails: the shrink ladder runs out
        Seam::as_e2_termination = false;
        Seam::as_iteration_limit = iteration_limit;
        Seam::exhaust_main_elastic = 1;
        // Two rows at +6e-7 and -6e-7: each inside feas_tol (so G2 calls the point feasible) but
        // their l1 sum is not, which is what sends a spent shrink ladder to the elastic tier.
        DenseRowsModel model(
            2, 2,
            [](const Vec &x) {
                Vec c(2);
                c << x(0) + x(1) - 2.0, x(0) - x(1) + 2.0;
                return c;
            },
            [](const Vec &) {
                Mat j(2, 2);
                j << 1.0, 1.0, 1.0, -1.0;
                return j;
            },
            vec2(0.0, 2.0 + 6e-7));
        SqpOptions o = quiet();
        o.advanced.max_consecutive_qp_failures = 1000; // the rungs run out before the budget
        MessageLog log;
        const SqpResult sol = solve_logged(model, o, log);
        ASSERT_GE(Seam::forced, 2) << "the routed failures before the exhausted ladder";
        ASSERT_EQ(Seam::exhaust_main_elastic, 0) << "the elastic ladder was entered and exhausted";
        EXPECT_EQ(sol.counters.restoration_entries, 0);
        // The two statuses the failed subproblem folds into (map_status / the QP-failure finish).
        EXPECT_EQ(sol.status,
                  iteration_limit ? SolveStatus::kStalled : SolveStatus::kNumericalError)
            << sol.message;
        if (!iteration_limit) {
            EXPECT_EQ(sol.stop_reason, StopReason::kSubproblemFailure);
        }
        // Every failed subproblem is one counted exit and one traced message -- the routed ones
        // and the last, which ended the solve through the exhausted-elastic G2 exit.
        const Index counted =
            sol.counters.diagnostics.qp_maxiter_exits + sol.counters.diagnostics.qp_numerical_exits;
        EXPECT_EQ(counted, Seam::forced);
        EXPECT_EQ(iteration_limit ? sol.counters.diagnostics.qp_numerical_exits
                                  : sol.counters.diagnostics.qp_maxiter_exits,
                  0);
        const std::vector<std::string> failures = log.strings_of(MessageKind::kSubproblemFailure);
        ASSERT_EQ(static_cast<Index>(failures.size()), counted) << "the trace-schema identity";
        for (const std::string &f : failures) {
            EXPECT_EQ(f, iteration_limit ? "iteration_limit" : "numerical_error");
        }
    }
}

// AN EXHAUSTED LADDER WHOSE NEXT EXIT ENDS THE SOLVE TAKES A RUNG FIRST, in the main
// driver as in the phase. The first walk subproblem ends through an E2
// termination at an iterate whose rows are inside feas_tol one by one but not in l1 (S4's
// point): the elastic tier opens at once, its ladder is exhausted, and G2 refuses restoration
// there. Before D3 the solve ended kNumericalError on that first failure with every rung unused
// (NET3's end on TRAIN); now a rung is taken at the iterate and the next subproblem, which
// passes, finishes the solve.
TEST(SqpLadderSeam, D3AnExhaustedLadderAtAFeasiblePointTakesARungBeforeTheG2Exit) {
    const SeamReset guard;
    Seam::fail_walk_qps = 1;
    Seam::as_e2_termination = true;
    Seam::exhaust_main_elastic = 1;
    DenseRowsModel model(
        2, 2,
        [](const Vec &x) {
            Vec c(2);
            c << x(0) + x(1) - 2.0, x(0) - x(1) + 2.0;
            return c;
        },
        [](const Vec &) {
            Mat j(2, 2);
            j << 1.0, 1.0, 1.0, -1.0;
            return j;
        },
        vec2(0.0, 2.0 + 6e-7));
    MessageLog log;
    const SqpResult sol = solve_logged(model, quiet(), log);
    ASSERT_EQ(Seam::forced, 1);
    ASSERT_EQ(Seam::exhaust_main_elastic, 0) << "the elastic ladder was entered and exhausted";
    EXPECT_EQ(sol.counters.restoration_entries, 0);
    EXPECT_EQ(sol.counters.diagnostics.qp_retry_rung_shrink +
                  sol.counters.diagnostics.qp_retry_rung_cold +
                  sol.counters.diagnostics.qp_retry_rung_algebra +
                  sol.counters.diagnostics.qp_retry_rung_regularization,
              1);
    // The rung-first exit is a failed subproblem like any other: one status-specific exit
    // (the E2 termination is a kNumericalError) and one traced `subproblem_failure`.
    EXPECT_EQ(sol.counters.qp_failures_routed, 1);
    EXPECT_EQ(sol.counters.diagnostics.qp_numerical_exits, 1);
    EXPECT_EQ(sol.counters.diagnostics.qp_maxiter_exits, 0);
    const std::vector<std::string> failures = log.strings_of(MessageKind::kSubproblemFailure);
    ASSERT_EQ(failures.size(), 1U);
    EXPECT_EQ(failures.front(), "numerical_error");
    EXPECT_EQ(sol.status, SolveStatus::kOptimal) << sol.message;
    EXPECT_NEAR(sol.x(0), 0.0, 1e-6);
    EXPECT_NEAR(sol.x(1), 2.0, 1e-6);
}

// qp-degen D3, the entry-rule exit (SAWPATH sqp-qn's end on TRAIN, where no step had been
// accepted since the resume): the same exhausted ladder at an INFEASIBLE iterate requests
// restoration. Where the entry rule would refuse the request (a cap of 0 refuses every one) a
// rung is taken first and the solve finishes; where it would service it, restoration keeps its
// place and no rung is taken.
TEST(SqpLadderSeam, D3AnExhaustedLadderTakesARungOnlyWhereRestorationWouldBeRefused) {
    for (const Index cap : {Index{0}, Index{1}}) {
        SCOPED_TRACE(cap);
        const SeamReset guard;
        Seam::fail_walk_qps = 1;
        Seam::as_e2_termination = true;
        Seam::exhaust_main_elastic = 1;
        DenseRowsModel model(
            2, 2,
            [](const Vec &x) {
                Vec c(2);
                c << x(0) + x(1) - 2.0, x(0) - x(1) + 2.0;
                return c;
            },
            [](const Vec &) {
                Mat j(2, 2);
                j << 1.0, 1.0, 1.0, -1.0;
                return j;
            },
            vec2(0.5, 2.5));
        SqpOptions o = quiet();
        o.advanced.max_restoration_entries = cap;
        const SqpResult sol =
            SqpSolver(o).solve(hven::detail::problem_ref(model), model.start_point());
        ASSERT_EQ(Seam::forced, 1);
        ASSERT_EQ(Seam::exhaust_main_elastic, 0) << "the elastic ladder was entered and exhausted";
        const Index rungs = sol.counters.diagnostics.qp_retry_rung_shrink +
                            sol.counters.diagnostics.qp_retry_rung_cold +
                            sol.counters.diagnostics.qp_retry_rung_algebra +
                            sol.counters.diagnostics.qp_retry_rung_regularization;
        EXPECT_EQ(sol.counters.restoration_entries, cap == 0 ? 0 : 1);
        EXPECT_EQ(rungs, cap == 0 ? 1 : 0);
        EXPECT_EQ(sol.status, SolveStatus::kOptimal) << sol.message;
        EXPECT_NEAR(sol.x(0), 0.0, 1e-6);
        EXPECT_NEAR(sol.x(1), 2.0, 1e-6);
    }
}

// S3: R1's retained-rows run and its all-rows retry are ONE restoration entry: one
// `restoration_entered`, one `restoration_exited`, `restoration_entries` equal to both. Rows
// (x - 5, 2x + 3) are parallel (the basis keeps one) and inconsistent; restoring the retained row
// alone leaves the other worse than at the entry x = 0, so the all-rows retry runs.
TEST(Rf1RestorationSeam, S3TheRetainedRowsRetryIsOneEntryInTheTrace) {
    const SeamReset guard;
    Seam::fail_walk_qps = 1;        // an E2 termination at h > feas_tol opens the elastic tier,
    Seam::exhaust_main_elastic = 1; // whose exhaustion requests restoration
    DenseRowsModel model(
        1, 2,
        [](const Vec &x) {
            Vec c(2);
            c << x(0) - 5.0, 2.0 * x(0) + 3.0;
            return c;
        },
        [](const Vec &) {
            Mat j(2, 1);
            j << 1.0, 2.0;
            return j;
        },
        Vec::Zero(1));
    SqpOptions o = quiet();
    o.common.max_iterations = 200;
    MessageLog log;
    const SqpResult sol = solve_logged(model, o, log);
    ASSERT_GE(sol.equality_basis.split_dropped_count, 1) << "premise: the basis dropped a row";
    const std::vector<std::string> exits = log.strings_of(MessageKind::kRestorationExited);
    EXPECT_EQ(log.count(MessageKind::kRestorationEntered), sol.counters.restoration_entries);
    EXPECT_EQ(static_cast<Index>(exits.size()), sol.counters.restoration_entries);
    EXPECT_EQ(sol.counters.restoration_entries, 1);
    for (const std::string &e : exits) {
        EXPECT_NE(e, "retained_rows_not_reduced") << "no undeclared exit value";
    }
}

// ---------------------------------------------------------------------------------------------
// SLACK RESET (2026-12 restoration speed): a reset trial the phase funnel judged acceptable but
// the parent-violation test refuses must put the funnel's judgement back (the width the judge
// moved is retracted). A curved row the phase must walk along: min (x - s)^2 s.t.
// a (x^2 - 100) = 0, from x = s = 1000 (test_restoration_speed.cpp, SquareRowModel); the seam
// refuses every acceptable reset trial, the fault path no small fixture takes.
class SquareRowSeamModel : public NlpModel {
  public:
    SquareRowSeamModel(double a, double s) : a_(a), s_(s) {}
    Index n() const override { return 1; }
    Index me() const override { return 1; }
    Index mi() const override { return 0; }
    double eval_f(const Vec &x) const override { return (x(0) - s_) * (x(0) - s_); }
    Vec eval_grad(const Vec &x) const override { return Vec{{2.0 * (x(0) - s_)}}; }
    Vec eval_ce(const Vec &x) const override { return Vec{{a_ * (x(0) * x(0) - 100.0)}}; }
    Vec eval_ci(const Vec &) const override { return Vec(0); }
    SpMatRM eval_hess(const Vec &, double obj_scale, const Vec &le, const Vec &) const override {
        SpMatRM h(1, 1);
        h.insert(0, 0) = 2.0 * obj_scale + 2.0 * a_ * le(0);
        h.makeCompressed();
        return h;
    }
    Eigen::SparseMatrix<double, Eigen::RowMajor> eval_jac_e(const Vec &x) const override {
        Eigen::SparseMatrix<double, Eigen::RowMajor> j(1, 1);
        j.insert(0, 0) = 2.0 * a_ * x(0);
        j.makeCompressed();
        return j;
    }
    Eigen::SparseMatrix<double, Eigen::RowMajor> eval_jac_i(const Vec &) const override {
        return Eigen::SparseMatrix<double, Eigen::RowMajor>(0, 1);
    }
    const Vec &lower() const override {
        static const Vec l{{-1e20}};
        return l;
    }
    const Vec &upper() const override {
        static const Vec u{{1e20}};
        return u;
    }
    Vec start_point() const override { return Vec{{s_}}; }

  private:
    double a_, s_;
};

TEST(SqpLadderSeam, ARefusedSlackResetRestoresThePriorFunnelWidth) {
    SeamReset guard;
    // The refusals the parent-violation test makes by itself (a Newton step on x^2 = 100 from the
    // flat side overshoots: the funnel's h-type test accepts the reset trial -- its rows hold --
    // while the parent violation rises) and, with the seam, every acceptable reset trial. Each
    // refusal must leave the funnel where the judgement found it; the check bites where the
    // judgement moved the width (an h-type acceptance, which the seam forces in the second pass:
    // no small fixture's phase step carries a non-positive predicted decrease).
    struct Cell {
        double a, s;
    };
    const Cell cells[] = {{20.0, 1000.0}, {20.0, 1.0},  {20.0, 0.5},  {20.0, 3.0},
                          {2.0, 1.0},     {200.0, 1.0}, {20.0, 100.0}};
    std::size_t natural = 0, natural_moved = 0, forced = 0, forced_moved = 0, unrestored = 0;
    for (const bool force : {false, true}) {
        for (const Cell &c : cells) {
            Seam::reset();
            Seam::refuse_slack_reset = force;
            Seam::reset_judged_h_type = force;
            const SquareRowSeamModel model(c.a, c.s);
            SqpOptions o;
            o.common.verbosity = hven::Verbosity::kSilent;
            o.common.max_iterations = 300;
            o.experimental.set<hven::experimental::SqpRestorationSlackReset>(true);
            const SqpResult sol =
                SqpSolver(o).solve(hven::detail::problem_ref(model), model.start_point());
            static_cast<void>(sol);
            for (const auto &r : Seam::reset_refusals) {
                (force ? forced : natural) += 1;
                (force ? forced_moved : natural_moved) += r.judged != r.before ? 1 : 0;
                unrestored += r.after != r.before ? 1 : 0;
            }
        }
    }
    std::fprintf(stderr,
                 "RESET refusals natural %zu (width-moving %zu) forced %zu (width-moving %zu)\n",
                 natural, natural_moved, forced, forced_moved);
    EXPECT_EQ(unrestored, 0u) << "a refused reset left the judgement's width move";
    ASSERT_GT(natural + forced, 0u) << "premise: the phase offered acceptable resets";
    EXPECT_GT(natural_moved + forced_moved, 0u)
        << "premise: at least one judgement moved the width, so the check bites";
}

// ---------------------------------------------------------------------------
// THE TRIAL'S BOX (v0.2.2), on a step constructed to cross a bound (replace_optimal_walk_steps):
// the projection, its counters and the projected-zero-step rules, independent of any engine's
// rounding. min x0^2 - x0 + x1^2 + 2 x1 on [-10, 10] x [0, 10] from (0, 0): the optimum (0.5, 0)
// has x1 on its bound, where it starts; the first subproblem's step is (0.5, 0), inside the
// initial trust region (a radius-limited step is never a zero step, so it would test nothing).
// ---------------------------------------------------------------------------
namespace {

QpAsNlpModel box_corner_model() {
    QpProblem qp;
    qp.H = SpMatRM(2, 2);
    qp.H.insert(0, 0) = 2.0;
    qp.H.insert(1, 1) = 2.0;
    qp.g = Vec(2);
    qp.g << -1.0, 2.0;
    qp.Ae = SpMatRM(0, 2);
    qp.be = Vec(0);
    qp.Ai = SpMatRM(0, 2);
    qp.bi = Vec(0);
    qp.lower = vec2(-10.0, 0.0);
    qp.upper = vec2(10.0, 10.0);
    return QpAsNlpModel(std::move(qp), vec2(0.0, 0.0));
}

SqpResult solve_box_corner(const std::vector<double> &replacement) {
    QpAsNlpModel model = box_corner_model();
    Seam::replace_optimal_walk_steps = 1;
    Seam::replacement_step = replacement;
    SqpOptions o;
    o.common.verbosity = hven::Verbosity::kSilent;
    o.trust_region_initial = 10.0; // the first step (0.5, 0) is not radius-limited
    return SqpSolver(o).solve(hven::detail::problem_ref(model), model.start_point());
}

Index exp_get(const SqpResult &r, const char *name) {
    return r.counters.diagnostics.experimental.get(name);
}

} // namespace

// A step crossing x1's bound by 1e-7 alongside a real move: projected, counted (one trial, the
// relative change 1e-7 / 0.5 in epsilons), judged as usual; the solve reaches the optimum.
TEST(SqpBoxTrialsSeam, ACrossingStepIsProjectedAndCounted) {
    const SeamReset guard;
    const SqpResult sol = solve_box_corner({0.5, -1.0e-7});
    ASSERT_EQ(Seam::replaced_optimal_walk_steps, 1) << "the seam must have fired";
    EXPECT_EQ(sol.status, SolveStatus::kOptimal);
    EXPECT_EQ(sol.x(1), 0.0) << "on its bound exactly";
    EXPECT_NEAR(sol.x(0), 0.5, 1e-8);
    EXPECT_EQ(exp_get(sol, "sqp.box_projected_steps"), 1);
    EXPECT_EQ(
        exp_get(sol, "sqp.box_projection_peak_change_eps"),
        static_cast<Index>(std::ceil((1.0e-7 / 0.5) / std::numeric_limits<double>::epsilon())));
    EXPECT_EQ(exp_get(sol, "sqp.box_projection_refused_steps"), 0);
    EXPECT_EQ(exp_get(sol, "sqp.box_projection_converged_steps"), 0);
}

// THE PROJECTED ZERO STEP, REFUSED: a step of norm 1e-7 (above the no-motion tolerance) whose
// only component points out of x1's bound projects to 0. It is not committed as a zero step: the
// answer is refused (a failed subproblem, routed), the next subproblem is solved, and the solve
// reaches the optimum.
TEST(SqpBoxTrialsSeam, AStepTheProjectionZeroesIsARefusedSubproblem) {
    const SeamReset guard;
    const SqpResult sol = solve_box_corner({0.0, -1.0e-7});
    ASSERT_EQ(Seam::replaced_optimal_walk_steps, 1) << "the seam must have fired";
    EXPECT_EQ(exp_get(sol, "sqp.box_projection_refused_steps"), 1);
    EXPECT_EQ(exp_get(sol, "sqp.box_projection_converged_steps"), 0);
    EXPECT_EQ(sol.counters.diagnostics.qp_numerical_exits, 1);
    EXPECT_EQ(sol.counters.qp_failures_routed, 1);
    EXPECT_EQ(sol.status, SolveStatus::kOptimal);
    EXPECT_EQ(sol.x(1), 0.0);
    EXPECT_NEAR(sol.x(0), 0.5, 1e-8);
}

// A PROJECTED ZERO STEP IS x ITSELF: a step already within the no-motion tolerance (1e-10) with
// one component out of x1's bound is a zero step before and after the projection; the trial is
// x, not x + (1e-10, 0), so the point does not move on that major.
TEST(SqpBoxTrialsSeam, AZeroStepTheProjectionChangedCommitsXItself) {
    const SeamReset guard;
    const SqpResult sol = solve_box_corner({1.0e-10, -1.0e-10});
    ASSERT_EQ(Seam::replaced_optimal_walk_steps, 1) << "the seam must have fired";
    EXPECT_EQ(exp_get(sol, "sqp.box_projection_refused_steps"), 0);
    EXPECT_EQ(exp_get(sol, "sqp.box_projection_converged_steps"), 0);
    EXPECT_GE(exp_get(sol, "sqp.box_projected_steps"), 1);
    ASSERT_GE(sol.history.size(), 2u);
    ASSERT_TRUE(sol.history[1].step_norm.has_value());
    EXPECT_EQ(*sol.history[1].step_norm, 0.0) << "the zero step committed x itself";
    EXPECT_EQ(sol.status, SolveStatus::kOptimal);
    EXPECT_NEAR(sol.x(0), 0.5, 1e-8);
}

// ---------------------------------------------------------------------------
// THE PROJECTED ZERO STEP'S TWO RULES (v0.2.2): the convergence test decides first; a refused
// answer carries its projected step and is not offered as the failed subproblem's step. The
// second fixture is a stationary point that needs its multiplier: min x0^2 - 2 x0 + x1^2 + 2 x1
// s.t. x0 = 0.5 on the same box, from (0.5, 0), where grad f = (-1, 2): x1's bound prices its 2,
// the row's multiplier (1) must price the -1, and the start's zero multiplier does not.
// ---------------------------------------------------------------------------
namespace {

QpAsNlpModel box_edge_model() {
    QpProblem qp;
    qp.H = SpMatRM(2, 2);
    qp.H.insert(0, 0) = 2.0;
    qp.H.insert(1, 1) = 2.0;
    qp.g = Vec(2);
    qp.g << -2.0, 2.0;
    qp.Ae = SpMatRM(1, 2);
    qp.Ae.insert(0, 0) = 1.0;
    qp.be = Vec::Constant(1, 0.5);
    qp.Ai = SpMatRM(0, 2);
    qp.bi = Vec(0);
    qp.lower = vec2(-10.0, 0.0);
    qp.upper = vec2(10.0, 10.0);
    return QpAsNlpModel(std::move(qp), vec2(0.5, 0.0));
}

SqpOptions box_options() {
    SqpOptions o;
    o.common.verbosity = hven::Verbosity::kSilent;
    o.trust_region_initial = 10.0; // no step below is radius-limited
    return o;
}

} // namespace

// THE CONVERGENCE TEST DECIDES FIRST: at the stationary point the subproblem answers with its
// multiplier and a step (replaced) pointing only out of x1's bound. x passes the convergence test
// with that multiplier, so the answer is committed as a zero step (x itself) and the next
// iteration ends the solve through the ordinary converged exit. Nothing is refused or routed.
TEST(SqpBoxTrialsSeam, AProjectedZeroStepAtAStationaryPointEndsTheSolveConverged) {
    const SeamReset guard;
    QpAsNlpModel model = box_edge_model();
    Seam::replace_optimal_walk_steps = 1;
    Seam::replacement_step = {0.0, -1.0e-7};
    const SqpResult sol =
        SqpSolver(box_options()).solve(hven::detail::problem_ref(model), model.start_point());
    ASSERT_EQ(Seam::replaced_optimal_walk_steps, 1) << "the seam must have fired";
    EXPECT_EQ(sol.status, SolveStatus::kOptimal);
    EXPECT_EQ(exp_get(sol, "sqp.box_projection_refused_steps"), 0);
    EXPECT_EQ(exp_get(sol, "sqp.box_projection_converged_steps"), 1);
    EXPECT_EQ(sol.counters.qp_failures_routed, 0);
    EXPECT_EQ(sol.counters.diagnostics.qp_numerical_exits, 0);
    EXPECT_EQ(sol.counters.steps_accepted, 1) << "the zero step, committed";
    EXPECT_EQ(sol.x(0), 0.5);
    EXPECT_EQ(sol.x(1), 0.0) << "x itself: the point did not move";
    ASSERT_EQ(sol.history.size(), 2u) << "the first record and the one attempt, its zero step";
    ASSERT_TRUE(sol.history[1].step_norm.has_value());
    EXPECT_EQ(*sol.history[1].step_norm, 0.0);
    ASSERT_TRUE(sol.history[1].sqp.has_value());
    EXPECT_EQ(sol.history[1].sqp->verdict.value_or(StepVerdict::kReject),
              StepVerdict::kAcceptObjectiveStep);
}

// THE PROJECTED ZERO STEP ON A ROW-SCALED SOLVE (v0.2.2): the convergence test that decides first
// (test_answer) holds the optimal tier's caller-unit half on every scaled solve. The
// corner fixture under the row layer alone with scaling_max_gradient 1e-7: the objective factor is
// 5e-8 (grad f(x0) = (-1, 2)), so (0, 0) passes the scaled test (x0's component reads 5e-8, x1's
// sits on its bound with a sign-feasible residual) while x0's component is 1 in the caller's units.
// The convergence test's caller-unit half refuses the start; the first subproblem's step is
// replaced by one pointing only out of x1's bound, which the projection zeroes. The answer's
// multipliers do not make x stationary in the caller's units either, so the answer is refused and
// routed. (Without the caller-unit half in test_answer the zero step was committed as
// converged.) The solve then approaches the optimum (0.5, 0); at an objective factor this small
// the scaled iteration may not resolve x0's component to optimality_tol in the caller's units, in
// which case it ends at the guard's stall exit, labelled acceptable -- never kOptimal short of it.
TEST(SqpBoxTrialsSeam, ARowScaledProjectedZeroStepAtAPointStationaryOnlyScaledIsRefused) {
    const SeamReset guard;
    QpAsNlpModel model = box_corner_model();
    Seam::replace_optimal_walk_steps = 1;
    Seam::replacement_step = {0.0, -1.0e-7};
    SqpOptions o = box_options();
    o.row_scaling = true;
    o.scaling_max_gradient = 1e-7;
    const SqpResult sol = SqpSolver(o).solve(hven::detail::problem_ref(model), model.start_point());
    ASSERT_TRUE(sol.scaling.active);
    ASSERT_FALSE(sol.scaling.columns_active);
    ASSERT_DOUBLE_EQ(sol.scaling.objective, 1e-7 / 2.0);
    ASSERT_EQ(Seam::replaced_optimal_walk_steps, 1) << "the seam must have fired";
    EXPECT_GE(sol.counters.scaled_convergence_refusals, 1) << "the start was refused";
    EXPECT_EQ(exp_get(sol, "sqp.box_projection_refused_steps"), 1);
    EXPECT_EQ(exp_get(sol, "sqp.box_projection_converged_steps"), 0);
    EXPECT_EQ(sol.counters.qp_failures_routed, 1);
    if (sol.status == SolveStatus::kOptimal) {
        EXPECT_LE(sol.convergence.stationarity, o.common.optimality_tol);
    } else {
        EXPECT_EQ(sol.status, SolveStatus::kAcceptable) << sol.message;
        EXPECT_NE(std::string::npos, sol.message.find("caller_stationarity_stalled"))
            << sol.message;
        EXPECT_GT(sol.convergence.stationarity, o.common.optimality_tol);
        EXPECT_LE(sol.convergence.stationarity, o.termination.acceptable_stationarity_tol);
    }
    EXPECT_EQ(sol.x(1), 0.0);
    EXPECT_NEAR(sol.x(0), 0.5, 1e-4);
}

// A REFUSED ANSWER CARRIES ITS PROJECTED STEP. The replaced step leaves x1's bound by 1e-3, far
// beyond the retry test's bound tolerance: the raw step would end the solve at the first failure
// (qp_failure_is_retryable refuses an off-box iterate); the projected one (0, 0) is routed and
// the next subproblem solves the problem.
TEST(SqpBoxTrialsSeam, ARefusedAnswerFarOffItsBoxIsRoutedOnItsProjectedStep) {
    const SeamReset guard;
    const SqpResult sol = solve_box_corner({0.0, -1.0e-3});
    ASSERT_EQ(Seam::replaced_optimal_walk_steps, 1) << "the seam must have fired";
    EXPECT_EQ(exp_get(sol, "sqp.box_projection_refused_steps"), 1);
    EXPECT_EQ(exp_get(sol, "sqp.box_projection_converged_steps"), 0);
    EXPECT_EQ(sol.counters.qp_failures_routed, 1);
    EXPECT_EQ(sol.status, SolveStatus::kOptimal);
    EXPECT_EQ(sol.x(1), 0.0);
    EXPECT_NEAR(sol.x(0), 0.5, 1e-8);
}

// A REFUSED ANSWER IS NOT OFFERED AS THE FAILED SUBPROBLEM'S STEP: its projected step (1e-10, 0)
// is a nonzero step within the no-motion tolerance with a positive predicted decrease, which the
// failure-step offer (on by default) would otherwise judge and could accept.
TEST(SqpBoxTrialsSeam, ARefusedProjectedZeroStepIsNotOfferedAsAFailureStep) {
    const SeamReset guard;
    SqpOptions o = box_options();
    ASSERT_TRUE(o.advanced.qp_failure_step) << "premise: the offer is on";
    QpAsNlpModel model = box_corner_model();
    Seam::replace_optimal_walk_steps = 1;
    Seam::replacement_step = {1.0e-10, -1.0e-7};
    const SqpResult sol = SqpSolver(o).solve(hven::detail::problem_ref(model), model.start_point());
    ASSERT_EQ(Seam::replaced_optimal_walk_steps, 1) << "the seam must have fired";
    EXPECT_EQ(exp_get(sol, "sqp.box_projection_refused_steps"), 1);
    EXPECT_EQ(exp_get(sol, "sqp.box_projection_converged_steps"), 0);
    EXPECT_EQ(sol.counters.diagnostics.qp_failure_steps_judged, 0);
    EXPECT_EQ(sol.counters.qp_failures_routed, 1);
    EXPECT_EQ(sol.status, SolveStatus::kOptimal);
    EXPECT_NEAR(sol.x(0), 0.5, 1e-8);
}

// ---------------------------------------------------------------------------
// A STEP ONTO A BOUND IS NOT REPLACED BY ZERO where only the bound's price times distance keeps x
// from passing. min 1e4 x0 + 2 x1  s.t.  1e7 (x0 - x2) = 0, x0, x1 >= 0, from (5e-10, 0, 5e-10):
// x0's product is 5e-6, and moving x0 alone would break the row. The step replaced below moves x0
// and x2 onto the solution and pushes x1 out of its bound, so the projection changes it.
// ---------------------------------------------------------------------------
namespace {

QpAsNlpModel tied_side_model() {
    const double inf = std::numeric_limits<double>::infinity();
    QpProblem qp;
    qp.H = SpMatRM(3, 3);
    qp.g = (Vec(3) << 1e4, 2.0, 0.0).finished();
    qp.Ae = SpMatRM(1, 3);
    qp.Ae.insert(0, 0) = 1e7;
    qp.Ae.insert(0, 2) = -1e7;
    qp.be = Vec::Zero(1);
    qp.Ai = SpMatRM(0, 3);
    qp.bi = Vec(0);
    qp.lower = (Vec(3) << 0.0, 0.0, -inf).finished();
    qp.upper = (Vec(3) << 10.0, 10.0, inf).finished();
    return QpAsNlpModel(std::move(qp), (Vec(3) << 5e-10, 0.0, 5e-10).finished());
}

void expect_the_step_is_kept(const std::vector<double> &replacement) {
    const SeamReset guard;
    QpAsNlpModel model = tied_side_model();
    Seam::replace_optimal_walk_steps = 1;
    Seam::replacement_step = replacement;
    const SqpResult sol =
        SqpSolver(box_options()).solve(hven::detail::problem_ref(model), model.start_point());
    ASSERT_EQ(Seam::replaced_optimal_walk_steps, 1) << "the seam must have fired";
    EXPECT_EQ(sol.status, SolveStatus::kOptimal) << sol.message;
    EXPECT_EQ(sol.counters.major_iters, 1) << "the projected step, committed";
    EXPECT_EQ(sol.counters.qp_failures_routed, 0);
    EXPECT_EQ(exp_get(sol, "sqp.box_projection_refused_steps"), 0);
    EXPECT_EQ(sol.x(0), 0.0);
    EXPECT_EQ(sol.x(2), 0.0);
}

} // namespace

// A step within the no-motion tolerance that the projection changes.
TEST(SqpBoxTrialsSeam, AZeroStepOntoABoundThatTheTestNeedsIsCommitted) {
    expect_the_step_is_kept({-5e-10, -1e-10, -5e-10});
}

// A step above the tolerance that the projection brings within it.
TEST(SqpBoxTrialsSeam, AProjectedZeroStepOntoABoundThatTheTestNeedsIsCommitted) {
    expect_the_step_is_kept({-5e-10, -1e-7, -5e-10});
}

// The same step kept on the elastic tier at a feasible point: the walk is refused for a row, and
// the elastic answer's step is replaced by one the projection brings within the tolerance.
TEST(SqpBoxTrialsSeam, AnElasticProjectedZeroStepOntoABoundThatTheTestNeedsIsCommitted) {
    const SeamReset guard;
    Seam::fail_walk_qps = 1;
    Seam::as_e2_termination = false;
    Seam::as_row_refusal = true;
    Seam::replace_elastic_answers = 1;
    Seam::replacement_step = {-5e-10, -1e-7, -5e-10};
    QpAsNlpModel model = tied_side_model();
    const SqpResult sol =
        SqpSolver(box_options()).solve(hven::detail::problem_ref(model), model.start_point());
    ASSERT_EQ(Seam::replaced_elastic_answers, 1) << "the seam must have fired";
    EXPECT_EQ(sol.status, SolveStatus::kOptimal) << sol.message;
    EXPECT_EQ(sol.counters.elastic_activations, 1);
    EXPECT_EQ(sol.counters.major_iters, 1) << "the projected step, committed";
    EXPECT_EQ(sol.counters.qp_failures_routed, 0);
    EXPECT_EQ(exp_get(sol, "sqp.box_projection_refused_steps"), 0);
    EXPECT_EQ(sol.x(0), 0.0);
    EXPECT_EQ(sol.x(2), 0.0);
}

// THE SAME ON THE ELASTIC TIER ABOVE feas_tol. The tied pair with two rows on free variables,
// x1 + 6e-7 = 0 and x2 + 6e-7 = 0: each is within feasibility_tol at 0, their sum 1.2e-6 is not. A
// row refusal sends the walk to the elastic tier, whose multipliers (0, -2, -2) make x stationary
// for min 1e4 x0 + 2 (x1 + x2 + x4), x0, x4 >= 0; the product of x0 alone, 5e-6, keeps x from
// passing. The answer's step is replaced by one that moves only the pair, onto the solution. A zero
// step of the elastic tier at h > feas_tol requests restoration; this one ends at a point that
// passes the test and is kept.
namespace {

void expect_no_restoration_at_a_summed_violation(const std::vector<double> &replacement) {
    const SeamReset guard;
    const double inf = std::numeric_limits<double>::infinity();
    QpProblem qp;
    qp.H = SpMatRM(5, 5);
    qp.g = (Vec(5) << 1e4, 2.0, 2.0, 0.0, 2.0).finished();
    qp.Ae = SpMatRM(3, 5);
    qp.Ae.insert(0, 0) = 1e7;
    qp.Ae.insert(0, 3) = -1e7;
    qp.Ae.insert(1, 1) = 1.0;
    qp.Ae.insert(2, 2) = 1.0;
    qp.be = (Vec(3) << 0.0, -6e-7, -6e-7).finished();
    qp.Ai = SpMatRM(0, 5);
    qp.bi = Vec(0);
    qp.lower = (Vec(5) << 0.0, -inf, -inf, -inf, 0.0).finished();
    qp.upper = (Vec(5) << 10.0, inf, inf, inf, 10.0).finished();
    QpAsNlpModel model(std::move(qp), (Vec(5) << 5e-10, 0.0, 0.0, 5e-10, 0.0).finished());
    Seam::fail_walk_qps = 1;
    Seam::as_e2_termination = false;
    Seam::as_row_refusal = true;
    Seam::replace_elastic_answers = 1;
    Seam::replacement_step = replacement;
    const SqpResult sol =
        SqpSolver(box_options()).solve(hven::detail::problem_ref(model), model.start_point());
    ASSERT_EQ(Seam::forced, 1) << "the walk must have been refused";
    ASSERT_EQ(Seam::replaced_elastic_answers, 1) << "the seam must have fired";
    EXPECT_EQ(sol.status, SolveStatus::kOptimal) << sol.message;
    EXPECT_EQ(sol.counters.elastic_activations, 1);
    EXPECT_EQ(sol.counters.restoration_entries, 0);
    EXPECT_EQ(sol.counters.major_iters, 1);
    EXPECT_EQ(sol.x, Vec::Zero(5));
}

} // namespace

// The projection changes this step (x4's bound).
TEST(SqpBoxTrialsSeam, AKeptElasticStepAtASummedViolationIsNoRestorationRequest) {
    expect_no_restoration_at_a_summed_violation({-5e-10, 0.0, 0.0, -5e-10, -1e-10});
}

// The projection leaves this one as it is, and it is asked all the same.
TEST(SqpBoxTrialsSeam, AnUnprojectedElasticZeroStepAtASummedViolationIsAsked) {
    expect_no_restoration_at_a_summed_violation({-5e-10, 0.0, 0.0, -5e-10, 0.0});
}

// NO BOUNDS. Two rows x_i + 6e-7 = 0 are each within feasibility_tol at 0, their sum is not. A row
// refusal sends the walk to the elastic tier, whose multipliers make 0 stationary for min 2 x0 +
// 2 x1; its step, replaced by a zero step, is one the projection cannot change. x passes the whole
// test with those multipliers: x itself is committed and restoration is not entered.
namespace {

void expect_x_is_committed_at_a_point_that_passes(const std::vector<double> &replacement) {
    const SeamReset guard;
    QpProblem qp;
    qp.H = SpMatRM(2, 2);
    qp.g = (Vec(2) << 2.0, 2.0).finished();
    qp.Ae = SpMatRM(2, 2);
    qp.Ae.insert(0, 0) = 1.0;
    qp.Ae.insert(1, 1) = 1.0;
    qp.be = (Vec(2) << -6e-7, -6e-7).finished();
    qp.Ai = SpMatRM(0, 2);
    qp.bi = Vec(0);
    const double inf = std::numeric_limits<double>::infinity();
    qp.lower = Vec::Constant(2, -inf);
    qp.upper = Vec::Constant(2, inf);
    QpAsNlpModel model(std::move(qp), Vec::Zero(2));
    Seam::fail_walk_qps = 1;
    Seam::as_e2_termination = false;
    Seam::as_row_refusal = true;
    Seam::replace_elastic_answers = 1;
    Seam::replacement_step = replacement;
    const SqpResult sol =
        SqpSolver(box_options()).solve(hven::detail::problem_ref(model), model.start_point());
    ASSERT_EQ(Seam::forced, 1) << "the walk must have been refused";
    ASSERT_EQ(Seam::replaced_elastic_answers, 1) << "the seam must have fired";
    EXPECT_EQ(sol.status, SolveStatus::kOptimal) << sol.message;
    EXPECT_EQ(sol.counters.elastic_activations, 1);
    EXPECT_EQ(sol.counters.restoration_entries, 0);
    EXPECT_EQ(sol.counters.major_iters, 1);
    EXPECT_EQ(sol.x, Vec::Zero(2));
    // The record of the attempt is that of p = 0, not of the step the tier answered with.
    ASSERT_EQ(sol.history.size(), 2u);
    ASSERT_TRUE(sol.history[1].diagnostics.sqp.has_value());
    const auto &d = *sol.history[1].diagnostics.sqp;
    ASSERT_TRUE(d.predicted_decrease.has_value());
    EXPECT_EQ(*d.predicted_decrease, 0.0);
    ASSERT_TRUE(d.h_lin.has_value());
    EXPECT_NEAR(*d.h_lin, 1.2e-6, 1e-15);
}

} // namespace

TEST(SqpBoxTrialsSeam, AnElasticZeroStepAtAPointThatPassesIsNoRestorationRequest) {
    expect_x_is_committed_at_a_point_that_passes({0.0, 0.0});
}

// A zero step by the no-motion tolerance that is not exactly zero.
TEST(SqpBoxTrialsSeam, ASmallElasticStepAtAPointThatPassesIsCommittedAsXItself) {
    expect_x_is_committed_at_a_point_that_passes({-5e-10, -5e-10});
}

// THE ELASTIC TIER AT A FEASIBLE POINT: a row refusal sends the main subproblem to the elastic
// tier at h = 0 (the retry ladder's row-refusal route), whose answer's step is replaced by one
// pointing only out of x1's bound. x = (0, 0) is not stationary (grad f = (-1, 2), x0 free), so the
// answer is refused: counted, the ladder exhausted (an elastic row, not accepted), and the retry
// ladder routes the failure; the next subproblem solves the problem.
TEST(SqpBoxTrialsSeam, AnElasticProjectedZeroStepAtAFeasiblePointIsAnExhaustedLadder) {
    const SeamReset guard;
    Seam::fail_walk_qps = 1;
    Seam::as_e2_termination = false;
    Seam::as_row_refusal = true;
    Seam::replace_elastic_answers = 1;
    Seam::replacement_step = {0.0, -1.0e-7};
    QpAsNlpModel model = box_corner_model();
    const SqpResult sol =
        SqpSolver(box_options()).solve(hven::detail::problem_ref(model), model.start_point());
    ASSERT_EQ(Seam::forced, 1);
    ASSERT_EQ(Seam::replaced_elastic_answers, 1) << "the seam must have fired";
    EXPECT_EQ(exp_get(sol, "sqp.box_projection_refused_steps"), 1);
    EXPECT_EQ(exp_get(sol, "sqp.box_projection_converged_steps"), 0);
    EXPECT_EQ(sol.counters.elastic_activations, 1);
    ASSERT_GE(sol.history.size(), 2u);
    ASSERT_TRUE(sol.history[1].sqp.has_value());
    EXPECT_TRUE(sol.history[1].sqp->elastic.value_or(false));
    ASSERT_TRUE(sol.history[1].sqp->verdict.has_value());
    EXPECT_EQ(*sol.history[1].sqp->verdict, StepVerdict::kReject) << "exhausted, then routed";
    EXPECT_EQ(sol.counters.qp_failures_routed, 1);
    EXPECT_EQ(sol.counters.restoration_entries, 0);
    EXPECT_EQ(sol.status, SolveStatus::kOptimal);
    EXPECT_EQ(sol.x(1), 0.0);
    EXPECT_NEAR(sol.x(0), 0.5, 1e-8);
}

// THE ROUTED-FAILURE FLOOR EXIT PRICES THE PROJECTED STEP. Three forced walk failures at the
// stationary-but-unpriced start of the second fixture, each stopping at a step (0, -5e-7) that
// leaves x1's bound within the retry tolerance: the first two take the retry rungs, the third
// has none left. Its raw step predicts a decrease of about 1e-6 (x1's gradient 2 times 5e-7), far
// above the floor; the projected step (0, 0) predicts nothing, so at this feasible point the
// solve ends at the trust-region floor (kStalled) rather than as a subproblem failure.
TEST(SqpBoxTrialsSeam, TheFloorExitPricesTheProjectedStep) {
    const SeamReset guard;
    Seam::fail_walk_qps = 3;
    Seam::as_e2_termination = false;
    Seam::forced_point = {0.5, -5.0e-7};
    QpAsNlpModel model = box_edge_model();
    const SqpResult sol =
        SqpSolver(box_options()).solve(hven::detail::problem_ref(model), model.start_point());
    ASSERT_EQ(Seam::forced, 3);
    EXPECT_EQ(sol.counters.diagnostics.qp_failure_steps_judged, 0);
    EXPECT_EQ(sol.counters.diagnostics.trust_region_floor_exits, 1);
    EXPECT_EQ(sol.stop_reason, StopReason::kTrustRegionFloor);
    EXPECT_EQ(sol.status, SolveStatus::kStalled);
    EXPECT_EQ(sol.counters.qp_failures_routed, 3);
    EXPECT_EQ(sol.x(0), 0.5);
    EXPECT_EQ(sol.x(1), 0.0);
}

} // namespace hven

namespace hven {
namespace {

// Variable 0's stationarity cannot be met: curvature 1e15, gradient 1e-3, so every step leaves x.
// Variable 1 sits on its upper bound with a gradient that holds it there, so each subproblem's
// answer has a working set and a failed one has the cold start to try.
class StandingPairModel : public NlpModel {
  public:
    Index n() const override { return 2; }
    Index me() const override { return 0; }
    Index mi() const override { return 0; }
    double eval_f(const Vec &) const override { return 0.0; }
    Vec eval_grad(const Vec &) const override { return (Vec(2) << 1e-3, -1.0).finished(); }
    Vec eval_ce(const Vec &) const override { return Vec(0); }
    Vec eval_ci(const Vec &) const override { return Vec(0); }
    SpMatRM eval_hess(const Vec &, double s, const Vec &, const Vec &) const override {
        SpMatRM h(2, 2);
        h.insert(0, 0) = s * 1e15;
        h.insert(1, 1) = s;
        h.makeCompressed();
        return h;
    }
    SpMatRM eval_jac_e(const Vec &) const override { return SpMatRM(0, 2); }
    SpMatRM eval_jac_i(const Vec &) const override { return SpMatRM(0, 2); }
    const Vec &lower() const override {
        static const Vec l = Vec::Constant(2, -1e20);
        return l;
    }
    const Vec &upper() const override {
        static const Vec u = (Vec(2) << 1e20, 1.0).finished();
        return u;
    }
    Vec start_point() const override { return Vec::Ones(2); }
};

// The second subproblem is failed once, leaving x. The cold start it takes asks the first
// subproblem again, bit for bit: a retry is not compared, so it is solved, and the end comes one
// major later, when the failed subproblem itself comes up again. Comparing the retry ends a major
// early; forgetting the failed subproblem ends a major late.
TEST(SqpLadderSeams, ARetryOfAnAskedSubproblemIsSolvedAndTheFailedOneStillCounts) {
    const SeamReset reset;
    Seam::pass_walk_qps = 1;
    Seam::fail_walk_qps = 1;
    Seam::forced_point = {1.0, 1.0};
    Seam::as_e2_termination = false;
    SqpOptions o;
    o.common.verbosity = Verbosity::kSilent;
    o.common.max_iterations = 20;
    o.advanced.adaptive_dual_regularization = false; // its first value is the first major's alone
    SqpSolver solver(o);
    const StandingPairModel m;
    const SqpResult r = solver.solve(detail::problem_ref(m), m.start_point());
    EXPECT_EQ(Seam::forced, 1);
    EXPECT_EQ(r.counters.diagnostics.qp_retry_rung_cold, 1);
    EXPECT_EQ(r.status, SolveStatus::kStalled) << r.message;
    EXPECT_EQ(r.counters.major_iters, 4); // one of them with nothing kept
    EXPECT_EQ(r.counters.diagnostics.experimental.get("sqp.repeated_qp_ends"), 1);
    EXPECT_EQ(r.counters.diagnostics.experimental.get("sqp.unjudged_qp_list_peak"), 3);
}

// The further solve after a repeat keeps nothing from earlier QPs, the retry engines' state
// included. In the two tests below a retry engine solves the first QP and no later one, so what it
// keeps at the end is what the further solve left it.
TEST(SqpLadderSeams, TheFurtherSolveDropsWhatTheCapRetryKept) {
    SqpOptions o;
    o.common.verbosity = Verbosity::kSilent;
    o.common.max_iterations = 20;
    o.advanced.qp_iteration_limit_retry = true;
    o.qp.max_iterations = 1; // the first QP needs more, and the retry's 2 are enough
    SqpSolver solver(o);
    const StandingPairModel m;
    const SqpResult r = solver.solve(detail::problem_ref(m), m.start_point());
    EXPECT_EQ(r.counters.diagnostics.qp_cap_retries, 1);
    EXPECT_EQ(r.status, SolveStatus::kStalled) << r.message;
    EXPECT_EQ(r.counters.diagnostics.experimental.get("sqp.repeated_qp_ends"), 1);
    EXPECT_FALSE(detail::SqpSolverAccess::cap_retry_keeps_state(solver));
}

// The retry on the other algebra: from the refactorizing one, so that its engine keeps a border.
TEST(SqpLadderSeams, TheFurtherSolveDropsWhatTheAlgebraRetryKept) {
    const SeamReset reset;
    Seam::fail_walk_qps = 1;
    Seam::as_e2_termination = false;
    SqpOptions o;
    o.common.verbosity = Verbosity::kSilent;
    o.common.max_iterations = 20;
    o.qp.working_set_algebra = QpWorkingSetAlgebra::kRefactorize;
    SqpSolver solver(o);
    const StandingPairModel m;
    const SqpResult r = solver.solve(detail::problem_ref(m), m.start_point());
    EXPECT_EQ(r.counters.diagnostics.qp_retry_rung_algebra, 1);
    EXPECT_EQ(r.status, SolveStatus::kStalled) << r.message;
    EXPECT_EQ(r.counters.diagnostics.experimental.get("sqp.repeated_qp_ends"), 1);
    EXPECT_FALSE(detail::SqpSolverAccess::algebra_retry_keeps_state(solver));
}

} // namespace
} // namespace hven

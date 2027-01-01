// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// A subproblem that ran out of its own minor budget, the counters that say so, and the two levers
// behind toggles.
//
// WHAT THE FIXTURE REPRODUCES. On the CUTEst TRAIN set, nine cells exit
// `numerical_error` through ONE gate: a subproblem hits the minor cap, the driver reports
// `QpStatus::kIterationLimit` as `SolveStatus::kNumericalError`, and the SECOND consecutive such
// failure ends the solve -- the two fatal majors spending the IDENTICAL minor count, which is what
// says a budget and not the arithmetic stopped them (docs/notes/2026-09-m7-w2-sqp-cutest-read.md).
// `BoxPullModel` below is that shape at n = 6, made cheap by an EXPLICIT
// `QpOptions::max_iterations`: the option's own precedence rule (`qp_types.h`) makes a positive
// value an absolute cap, so a fixture can reach in two minors what ACOPP118 reaches in 4 710.
//
// THE PREMISE IS ASSERTED, NOT ASSUMED. Every capped case below first measures
// what the SAME subproblem costs UNCAPPED (`uncapped_first_major_minors`) and
// refuses to run if the cap it then sets is not actually binding -- so a future
// change that made this model solve in one minor fails here loudly instead of
// quietly testing nothing.
//
// Names carry a `QpCap` prefix: this suite's TUs share a link unit.

#include <array>
#include <limits>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

#include <Eigen/Core>
#include <Eigen/SparseCore>
#include <gtest/gtest.h>

#include <hven/core/solver_counters.h>
#include <hven/core/solver_status.h>
#include <hven/detail/model/nlp_model.h>
#include <hven/detail/model/problem_access.h>
#include <hven/detail/sqp/sqp_solver_impl.h>
#include <hven/experimental/options.h>
#include <hven/qp/qp_types.h>
#include <hven/trace/json_lines_trace_sink.h>

#include "qp/support/qp_as_nlp_model.h"
#include "support/sqp_walk.h"

namespace hven {

using hven::test_support::with_sqp_walk;
namespace {

constexpr Index kN = 6;

/// @brief f(x) = 0.5 * sum_i w_i (x_i - t_i)^2 over a box every target sits
///        ABOVE, with one linear inequality row the walk must also price.
///
/// Strictly convex, so the NLP has one minimizer -- the box's upper corner,
/// trimmed by the row. Every variable wants to move up and out, so the
/// subproblem's working set has to GROW: the walk adds bounds one minor at a
/// time, which is what makes the minor count of one subproblem large enough for
/// a small explicit cap to bite. The weights are distinct so no two ratio tests
/// tie, and the row keeps the QP from being a pure box problem.
class BoxPullModel : public NlpModel {
  public:
    Index n() const override { return kN; }
    Index me() const override { return 0; }
    Index mi() const override { return 1; }

    double eval_f(const Vec &x) const override {
        double f = 0.0;
        for (Index i = 0; i < kN; ++i) {
            const double d = x(i) - target(i);
            f += 0.5 * weight(i) * d * d;
        }
        return f;
    }
    Vec eval_grad(const Vec &x) const override {
        Vec g(kN);
        for (Index i = 0; i < kN; ++i) {
            g(i) = weight(i) * (x(i) - target(i));
        }
        return g;
    }
    Vec eval_ce(const Vec &) const override { return Vec(0); }
    /// One row, in hven's own `cI(x) <= 0` convention (`model/nlp_model.h`):
    /// sum(x) <= 3.5, which BINDS at the box corner every variable is pulled
    /// toward (sum = 6 there), so the subproblem prices a row as well as its
    /// bounds. The start point satisfies it.
    Vec eval_ci(const Vec &x) const override {
        Vec c(1);
        c(0) = x.sum() - 3.5;
        return c;
    }

    SpMatRM eval_hess(const Vec &, double obj_scale, const Vec &, const Vec &) const override {
        SpMatRM h(kN, kN);
        for (Index i = 0; i < kN; ++i) {
            h.insert(i, i) = obj_scale * weight(i);
        }
        h.makeCompressed();
        return h;
    }
    SpMatRM eval_jac_e(const Vec &) const override { return SpMatRM(0, kN); }
    SpMatRM eval_jac_i(const Vec &) const override {
        SpMatRM j(1, kN);
        for (Index i = 0; i < kN; ++i) {
            j.insert(0, i) = 1.0;
        }
        j.makeCompressed();
        return j;
    }

    const Vec &lower() const override { return lower_; }
    const Vec &upper() const override { return upper_; }
    Vec start_point() const override { return Vec::Zero(kN); }

  private:
    static double weight(Index i) { return 1.0 + 0.25 * static_cast<double>(i); }
    static double target(Index i) { return 4.0 + static_cast<double>(i); }

    Vec lower_ = Vec::Zero(kN);
    Vec upper_ = Vec::Ones(kN);
};

SqpOptions base_options() {
    SqpOptions o;
    o.common.verbosity = hven::Verbosity::kSilent; // silent
    // THE ROUTING, WRITTEN OUT: every lever here is about what the
    // driver does with a capped subproblem it takes NO step from, so the
    // failed-subproblem step is off; its own row on this fixture is
    // QpFailureStep.TheCappedFixtureConvergesOnItsOwnSteps.
    o.advanced.qp_failure_step = false;
    return o;
}

Vec cold_start() { return Vec::Zero(kN); }

/// The minors the FIRST subproblem costs with no cap in the way -- the premise
/// every capped case below is built on, measured rather than assumed.
Index uncapped_first_major_minors() {
    BoxPullModel model;
    SqpSolver driver(with_sqp_walk(base_options()));
    const SqpResult out = driver.solve(hven::detail::problem_ref(model), cold_start());
    // 12b-2: the first major's subproblem is on record 1.
    EXPECT_GE(out.history.size(), 2u);
    return out.history.size() < 2 ? 0 : out.history[1].sqp->qp_minor_iterations.value_or(0);
}

} // namespace

// ---------------------------------------------------------------------------
// The counters -- the label half. No toggle is touched in this block.
// ---------------------------------------------------------------------------

TEST(QpCapCounters, AHealthySolveCountsNoExitAndRoutesNothing) {
    BoxPullModel model;
    SqpSolver driver(base_options());
    const SqpResult out = driver.solve(hven::detail::problem_ref(model), cold_start());

    ASSERT_EQ(out.status, SolveStatus::kOptimal);
    EXPECT_EQ(out.counters.diagnostics.qp_maxiter_exits, 0);
    EXPECT_EQ(out.counters.diagnostics.qp_numerical_exits, 0);
    EXPECT_EQ(out.counters.qp_failures_routed, 0);
    EXPECT_EQ(out.counters.diagnostics.qp_failures_in_a_row_peak, 0);
    EXPECT_EQ(out.counters.diagnostics.qp_cap_retries, 0);
}

TEST(QpCapCounters, TheCappedExitIsCountedApartFromANumericalOne) {
    // THE NINE CELLS' ROW at unit scale, and the pin on what this engine does
    // TODAY: two majors, each spending the IDENTICAL capped minor count, then
    // `kNumericalError`. The two exit counters are what make the two
    // indistinguishable-by-status failures distinguishable at all.
    const Index uncapped = uncapped_first_major_minors();
    ASSERT_GT(uncapped, 1) << "the fixture no longer needs more than one minor; "
                              "the cap below would not bite";

    SqpOptions o = with_sqp_walk(base_options());
    o.qp.max_iterations = 1; // an EXPLICIT absolute cap; qp_types.h's precedence rule
    // AND AN EXPLICIT BUDGET OF 1, WHICH IS THE ENGINE BEFORE THE FAILURE BUDGET. The
    // SHIPPED budget is 3 (the TRAIN reading, sqp_solver_types.h); this test
    // pins what the field's OFF value reproduces, so it writes it out rather
    // than depending on the default, and `TheDefaultIsThreeAndOneIsTheOldGate`
    // below pins the default itself.
    o.advanced.max_consecutive_qp_failures = 1;
    BoxPullModel model;
    SqpSolver driver(o);
    const SqpResult out = driver.solve(hven::detail::problem_ref(model), cold_start());

    // Declared pin move: a minor-cap exit is kStalled; it was kNumericalError.
    EXPECT_EQ(out.status, SolveStatus::kStalled);
    EXPECT_EQ(out.counters.major_iters, 2);
    // WHAT THE FAILURES WERE: both budget exhaustions, neither a broken
    // factorization. Before the failure budget these two were one number.
    EXPECT_EQ(out.counters.diagnostics.qp_maxiter_exits, 2);
    EXPECT_EQ(out.counters.diagnostics.qp_numerical_exits, 0);
    // WHAT THE DRIVER DID: routed the first, refused the second.
    EXPECT_EQ(out.counters.qp_failures_routed, 1);
    EXPECT_EQ(out.counters.diagnostics.qp_failures_in_a_row_peak, 1);
    EXPECT_EQ(out.counters.diagnostics.qp_cap_retries, 0);
    // `rejected_steps` keeps its meaning and still counts the routed failure,
    // which is what makes qp_failures_routed a SUBSET of it rather than a
    // replacement.
    EXPECT_EQ(out.counters.rejected_steps, 1);

    // THE IDENTICAL MINOR COUNT, which is the fact that says a BUDGET and not
    // the arithmetic stopped these two majors.
    ASSERT_EQ(out.history.size(), 3u); // 12b-2: + the terminal record (the second capped major)
    EXPECT_EQ(out.history[1].sqp->qp_status.value_or(hven::QpStatus::kOptimal),
              QpStatus::kIterationLimit);
    EXPECT_EQ(out.history[2].sqp->qp_status.value_or(hven::QpStatus::kOptimal),
              QpStatus::kIterationLimit);
    EXPECT_EQ(out.history[1].sqp->qp_minor_iterations.value_or(0),
              out.history[2].sqp->qp_minor_iterations.value_or(0));
    EXPECT_EQ(out.history[1].sqp->qp_minor_iterations.value_or(0), 1);
}

// ---------------------------------------------------------------------------
// Lever 1 -- the consecutive-failure budget
// ---------------------------------------------------------------------------

TEST(QpCapBudget, TheDefaultIsThreeAndOneIsTheOldGate) {
    // THE SHIPPED DEFAULT IS 3, chosen on the CUTEst TRAIN 23 by the selection rule
    // (docs/notes/data/2026-09-m7-w2-m1-qp-cap/), and this is the pin on the
    // literal as well as on what it does: a defaulted solve must be the solve
    // an explicit 3 gives, and an explicit 1 must be the engine before the field
    // existed -- two majors, one routed failure -- on the same capped fixture.
    EXPECT_EQ(SqpOptions{}.advanced.max_consecutive_qp_failures, 3);

    BoxPullModel model;

    SqpOptions d = with_sqp_walk(base_options());
    d.qp.max_iterations = 1;
    SqpSolver defaulted(d);
    const SqpResult a = defaulted.solve(hven::detail::problem_ref(model), cold_start());

    SqpOptions three = d;
    three.advanced.max_consecutive_qp_failures = 3;
    SqpSolver written(three);
    const SqpResult b = written.solve(hven::detail::problem_ref(model), cold_start());

    EXPECT_EQ(a.status, b.status);
    EXPECT_EQ(a.counters.major_iters, b.counters.major_iters);
    EXPECT_EQ(a.counters.qp_failures_routed, b.counters.qp_failures_routed);
    EXPECT_EQ(a.f, b.f);
    EXPECT_EQ(a.counters.qp_failures_routed, 3);

    SqpOptions one = d;
    one.advanced.max_consecutive_qp_failures = 1;
    SqpSolver old_gate(one);
    const SqpResult c = old_gate.solve(hven::detail::problem_ref(model), cold_start());

    // Declared pin move: a minor-cap exit is kStalled; it was kNumericalError.
    EXPECT_EQ(c.status, SolveStatus::kStalled);
    EXPECT_EQ(c.counters.major_iters, 2);
    EXPECT_EQ(c.counters.qp_failures_routed, 1);
    EXPECT_EQ(c.counters.diagnostics.qp_failures_in_a_row_peak, 1);
}

TEST(QpCapBudget, ABudgetOfThreeRoutesThreeFailuresAndThenExits) {
    // THE SHIPPED DEFAULT'S OWN ROW, written out: this is what a capped
    // subproblem costs at 3, and the test above pins that the default gives it.
    SqpOptions o = with_sqp_walk(base_options());
    o.qp.max_iterations = 1;
    o.advanced.max_consecutive_qp_failures = 3;
    BoxPullModel model;
    SqpSolver driver(o);
    const SqpResult out = driver.solve(hven::detail::problem_ref(model), cold_start());

    // FOUR majors now: three routed failures, then the fourth is refused.
    // Declared pin move: a minor-cap exit is kStalled; it was kNumericalError.
    EXPECT_EQ(out.status, SolveStatus::kStalled);
    EXPECT_EQ(out.counters.qp_failures_routed, 3);
    EXPECT_EQ(out.counters.diagnostics.qp_failures_in_a_row_peak, 3);
    EXPECT_EQ(out.counters.diagnostics.qp_maxiter_exits, 4);
    EXPECT_EQ(out.counters.diagnostics.qp_numerical_exits, 0);
    EXPECT_EQ(out.counters.major_iters, 4);
    EXPECT_EQ(out.counters.rejected_steps, 3);
    // The peak counts ADMITTED failures, so the one that ENDED the solve is not
    // in it: four exits, three routed, a peak of three.
    EXPECT_EQ(out.counters.diagnostics.qp_cap_retries, 0);
}

TEST(QpCapBudget, ARaisedBudgetChangesNothingOnASolveThatNeverFails) {
    BoxPullModel model;
    SqpSolver off(base_options());
    const SqpResult a = off.solve(hven::detail::problem_ref(model), cold_start());

    SqpOptions o = base_options();
    o.advanced.max_consecutive_qp_failures = 5;
    SqpSolver raised(o);
    const SqpResult b = raised.solve(hven::detail::problem_ref(model), cold_start());

    ASSERT_EQ(a.status, SolveStatus::kOptimal);
    EXPECT_EQ(b.status, SolveStatus::kOptimal);
    EXPECT_EQ(a.f, b.f);
    EXPECT_EQ(a.x, b.x);
#define HVEN_TEST_SAME(f, absent, doc) EXPECT_EQ(a.counters.f, b.counters.f) << #f;
    HVEN_SQP_COUNTERS_FIELDS(HVEN_TEST_SAME)
#undef HVEN_TEST_SAME
#define HVEN_TEST_SAME(f, absent, doc)                                                             \
    EXPECT_EQ(a.counters.diagnostics.f, b.counters.diagnostics.f) << #f;
    HVEN_SQP_DIAGNOSTIC_COUNTERS_FIELDS(HVEN_TEST_SAME)
#undef HVEN_TEST_SAME
}

// ---------------------------------------------------------------------------
// Lever 2 -- the cap retry
// ---------------------------------------------------------------------------

TEST(QpCapRetry, ADoubledCapThatSufficesRecoversTheSolve) {
    // THE CONSTRUCTION: cap the subproblem one minor SHORT of what it needs, so
    // the doubled cap (2 * (m - 1) >= m for every m >= 2) always suffices. The
    // premise is measured, not assumed.
    const Index uncapped = uncapped_first_major_minors();
    ASSERT_GE(uncapped, 2) << "the fixture cannot be capped one minor short";

    SqpOptions o = with_sqp_walk(base_options());
    o.qp.max_iterations = uncapped - 1;
    o.advanced.qp_iteration_limit_retry = true;
    BoxPullModel model;
    SqpSolver driver(o);
    const SqpResult out = driver.solve(hven::detail::problem_ref(model), cold_start());

    EXPECT_EQ(out.status, SolveStatus::kOptimal);
    // THE FIRED-COUNTER: the retry ran. The attempt it RESCUED is not in
    // `qp_maxiter_exits` -- that field counts the exits the driver ACTED on,
    // and the retry replaced this one as the major's answer before the routing
    // ran -- so the pair's invariant is what says a cap was reached at all:
    // `qp_maxiter_exits + qp_cap_retries` is the number of capped subproblem
    // exits that reached the routing site -- not every capped subproblem the
    // solve ran, since the SOC re-solve and the elastic rungs never reach it.
    EXPECT_GE(out.counters.diagnostics.qp_cap_retries, 1);
    EXPECT_GE(out.counters.diagnostics.qp_maxiter_exits + out.counters.diagnostics.qp_cap_retries,
              1);
    // The retry's minors are REAL WORK and are folded in like any subproblem's:
    // the retried major's own ROW carries the RETRY's minor count, because the
    // retry replaces `mj.qs` before the row is written
    // (the old sqp_solver.cpp:5795 against :5888-5892), so the CAPPED
    // attempt's minors live only in the aggregate and the aggregate must exceed
    // the rows' sum by at least them. It is the SOC convention INVERTED: SOC
    // keeps the primary solve on the row and folds its re-solve in.
    Index rows = 0;
    for (const IterationRecord &row : out.history) {
        rows += row.sqp->qp_minor_iterations.value_or(0);
    }
    EXPECT_GT(out.counters.qp_minor_iters, rows);
    // Nothing was routed: the retry ran BEFORE the failure routing, so the
    // rescued major never became a failure at all.
    EXPECT_EQ(out.counters.qp_failures_routed, 0);
}

TEST(QpCapRetry, ADoubledCapThatStillDoesNotSufficeFailsAsTodayAndSaysSo) {
    const Index uncapped = uncapped_first_major_minors();
    ASSERT_GT(uncapped, 2) << "the fixture cannot be capped below half what it needs";

    SqpOptions o = with_sqp_walk(base_options());
    o.qp.max_iterations = 1; // 2 * 1 is still below what the subproblem needs
    o.advanced.qp_iteration_limit_retry = true;
    o.advanced.max_consecutive_qp_failures = 1; // lever 2 ALONE, against the old routing gate
    BoxPullModel model;
    SqpSolver driver(o);
    const SqpResult out = driver.solve(hven::detail::problem_ref(model), cold_start());

    // Declared pin move: a minor-cap exit is kStalled; it was kNumericalError.
    EXPECT_EQ(out.status, SolveStatus::kStalled);
    // TWO majors as today, each having spent its cap TWICE: two attempts and
    // two retries, of which only the RETRIES' exits reach the routing site --
    // so two counted exits, two retries, and four capped attempts by the pair's
    // invariant. The routing on top of them is unchanged.
    EXPECT_EQ(out.counters.major_iters, 2);
    EXPECT_EQ(out.counters.diagnostics.qp_cap_retries, 2);
    EXPECT_EQ(out.counters.diagnostics.qp_maxiter_exits, 2);
    EXPECT_EQ(out.counters.diagnostics.qp_numerical_exits, 0);
    EXPECT_EQ(out.counters.qp_failures_routed, 1);
    EXPECT_EQ(out.counters.diagnostics.qp_failures_in_a_row_peak, 1);
}

// THE TERMINAL RECORD on a subproblem-failure exit: the second major's QP hits its
// (doubled) cap and the solve ends kStalled. That attempt reaches no new point, so it is on one
// more record at the same point -- exactly like a rejected attempt's -- with the failed QP's facts
// (status kIterationLimit, its minors), step 0 and no acceptance; on the callback event too. One
// extra row on this exit only: the counters are the ones the test above pins.
TEST(QpCapRetry, TheSubproblemFailureThatEndsTheSolveIsOnItsLastRecord) {
    SqpOptions o = with_sqp_walk(base_options());
    o.qp.max_iterations = 1;
    o.advanced.qp_iteration_limit_retry = true;
    o.advanced.max_consecutive_qp_failures = 1;
    BoxPullModel model;
    SqpSolver driver(o);
    std::vector<Vec> xs;
    std::vector<std::optional<SqpIterationInfo>> blocks;
    driver.set_iteration_callback(
        [&](const IterationEvent &e) {
            xs.emplace_back(e.x);
            blocks.push_back(e.sqp);
            return CallbackAction::kContinue;
        },
        IterationPayload::kVectors);
    const SqpResult out = driver.solve(hven::detail::problem_ref(model), cold_start());
    ASSERT_EQ(out.status, SolveStatus::kStalled);
    EXPECT_EQ(out.counters.major_iters, 2);
    const std::vector<IterationRecord> &h = out.history;
    ASSERT_EQ(h.size(), 3U) << "the two majors' records plus the terminal record";
    ASSERT_EQ(xs.size(), h.size()) << "one event per record, the terminal one included";
    const IterationRecord &last = h[2];
    EXPECT_EQ(xs[2], xs[1]) << "the same point";
    EXPECT_EQ(last.f, h[1].f);
    EXPECT_EQ(last.sqp->trust_radius, h[1].sqp->trust_radius);
    EXPECT_EQ(last.step_norm, std::optional<double>(0.0));
    EXPECT_NE(last.accepted, std::optional<bool>(true));
    ASSERT_TRUE(last.sqp->qp_status.has_value()) << "the failed QP's facts";
    EXPECT_EQ(*last.sqp->qp_status, QpStatus::kIterationLimit);
    EXPECT_TRUE(last.sqp->qp_minor_iterations.has_value());
    // Record 1 carries the FIRST major's attempt (also capped, routed onward), not the last one.
    ASSERT_TRUE(h[1].sqp->qp_status.has_value());
    ASSERT_TRUE(blocks[2].has_value());
    EXPECT_EQ(blocks[2]->qp_status, last.sqp->qp_status);
    EXPECT_EQ(blocks[2]->verdict, last.sqp->verdict);
}

// A STAGNATION STOP IS NOT RETRIED. The first subproblem stands idle on its row: x1 is
// priced by 1e-5 at primal_delta = 5e3, so each full step moves it a few 1e-9 (above the walk's
// zero-motion tolerance) and lowers the model by a few 1e-14, ten of them under the stagnation
// reading's 1e-12, with nothing to drop and the row met. The walk ends kIterationLimit on the
// reading (walk_engine.h) after 1 + kStagnationSteps + 1 minors, far under its cap; a doubled cap
// would only reach the same stop, so the retry's conjunct refuses it.
TEST(QpCapRetry, AStagnationStopIsNotRetried) {
    QpProblem qp;
    qp.H.resize(2, 2);
    qp.g = Vec::Zero(2);
    qp.g(1) = 1e-5;
    Eigen::MatrixXd Ae(1, 2);
    Ae << 1, 0;
    qp.Ae = Ae.sparseView();
    qp.be = Vec::Zero(1);
    qp.Ai.resize(0, 2);
    qp.bi = Vec(0);
    qp.lower = Vec::Constant(2, -std::numeric_limits<double>::infinity());
    qp.upper = Vec::Constant(2, std::numeric_limits<double>::infinity());
    test_support::QpAsNlpModel model(qp, Vec::Zero(2));

    SqpOptions o = with_sqp_walk(base_options());
    o.qp.primal_regularization = 5e3;
    o.advanced.qp_iteration_limit_retry = true;
    o.common.max_iterations = 2;
    SqpSolver driver(o);
    const SqpResult out = driver.solve(hven::detail::problem_ref(model), (model).start_point());

    // THE PREMISE: the first subproblem ended kIterationLimit on the reading, not on its cap.
    ASSERT_GE(out.history.size(), 2u); // 12b-2: the first subproblem is on record 1
    ASSERT_EQ(out.history[1].sqp->qp_status.value_or(hven::QpStatus::kOptimal),
              QpStatus::kIterationLimit);
    ASSERT_EQ(out.history[1].sqp->qp_minor_iterations.value_or(0), 12);
    // It reached the routing site as a capped exit, and was not retried.
    EXPECT_GE(out.counters.diagnostics.qp_maxiter_exits, 1);
    EXPECT_EQ(out.counters.diagnostics.qp_cap_retries, 0);
}

TEST(QpCapRetry, OffNeverRetriesAndIsTodaysSolveExactly) {
    BoxPullModel model;
    SqpOptions capped = with_sqp_walk(base_options());
    capped.qp.max_iterations = 1;

    SqpSolver off(capped);
    const SqpResult a = off.solve(hven::detail::problem_ref(model), cold_start());

    SqpOptions written = capped;
    written.advanced.qp_iteration_limit_retry = false; // the default, written out
    SqpSolver also_off(written);
    const SqpResult b = also_off.solve(hven::detail::problem_ref(model), cold_start());

    EXPECT_EQ(a.status, b.status);
#define HVEN_TEST_SAME(f, absent, doc) EXPECT_EQ(a.counters.f, b.counters.f) << #f;
    HVEN_SQP_COUNTERS_FIELDS(HVEN_TEST_SAME)
#undef HVEN_TEST_SAME
#define HVEN_TEST_SAME(f, absent, doc)                                                             \
    EXPECT_EQ(a.counters.diagnostics.f, b.counters.diagnostics.f) << #f;
    HVEN_SQP_DIAGNOSTIC_COUNTERS_FIELDS(HVEN_TEST_SAME)
#undef HVEN_TEST_SAME
    EXPECT_EQ(a.counters.diagnostics.qp_cap_retries, 0);
}

TEST(QpCapRetry, ItChangesNothingOnASolveThatNeverHitsTheCap) {
    BoxPullModel model;
    SqpSolver off(with_sqp_walk(base_options()));
    const SqpResult a = off.solve(hven::detail::problem_ref(model), cold_start());

    SqpOptions o = with_sqp_walk(base_options());
    o.advanced.qp_iteration_limit_retry = true;
    SqpSolver on(o);
    const SqpResult b = on.solve(hven::detail::problem_ref(model), cold_start());

    ASSERT_EQ(a.status, SolveStatus::kOptimal);
    EXPECT_EQ(b.status, SolveStatus::kOptimal);
    EXPECT_EQ(a.f, b.f);
    EXPECT_EQ(a.x, b.x);
#define HVEN_TEST_SAME(f, absent, doc) EXPECT_EQ(a.counters.f, b.counters.f) << #f;
    HVEN_SQP_COUNTERS_FIELDS(HVEN_TEST_SAME)
#undef HVEN_TEST_SAME
#define HVEN_TEST_SAME(f, absent, doc)                                                             \
    EXPECT_EQ(a.counters.diagnostics.f, b.counters.diagnostics.f) << #f;
    HVEN_SQP_DIAGNOSTIC_COUNTERS_FIELDS(HVEN_TEST_SAME)
#undef HVEN_TEST_SAME
}

TEST(QpCapRetry, EachRetryAnnouncesItselfOnTheTraceAtItsOwnSite) {
    // THE NON-VACUOUS READING OF THE `cap_retry` SITE. The site-scan suite
    // (tests/sqp/test_qp_mode_sites.cpp) asserts `cap_retry == qp_cap_retries`
    // on cells that all run at this toggle's default, where both are 0; this is
    // the same identity where the lever actually fires.
    const Index uncapped = uncapped_first_major_minors();
    ASSERT_GT(uncapped, 1) << "the fixture no longer needs more than one minor";

    SqpOptions o = with_sqp_walk(base_options());
    o.qp.max_iterations = 1;
    o.advanced.qp_iteration_limit_retry = true;
    BoxPullModel model;
    SqpSolver driver(o);
    std::ostringstream os;
    JsonLinesTraceSink sink(os);
    driver.attach_trace(&sink);
    const SqpResult out = driver.solve(hven::detail::problem_ref(model), cold_start());

    Index lines = 0;
    std::istringstream in(os.str());
    std::string line;
    while (std::getline(in, line)) {
        if (line.find("\"ev\":\"qp.mode\"") != std::string::npos &&
            line.find("\"site\":\"cap_retry\"") != std::string::npos) {
            ++lines;
        }
    }
    EXPECT_GT(out.counters.diagnostics.qp_cap_retries, 0);
    EXPECT_EQ(lines, out.counters.diagnostics.qp_cap_retries);
}

// ---------------------------------------------------------------------------
// Validation and the dump
// ---------------------------------------------------------------------------

TEST(QpCapValidation, ABudgetBelowOneIsRefusedByNameAndByValue) {
    SqpOptions o = base_options();
    o.advanced.max_consecutive_qp_failures = 0;
    try {
        SqpSolver driver(o);
        FAIL() << "a zero failure budget was accepted";
    } catch (const std::invalid_argument &e) {
        const std::string what = e.what();
        EXPECT_NE(what.find("max_consecutive_qp_failures"), std::string::npos) << what;
        EXPECT_NE(what.find("(0)"), std::string::npos) << what;
    }
    o.advanced.max_consecutive_qp_failures = -3;
    EXPECT_THROW(SqpSolver{o}, std::invalid_argument);
}

TEST(QpCapValidation, ABudgetOfOneOrMoreIsAcceptedAndBothRetryStatesAre) {
    SqpOptions o = base_options();
    o.advanced.max_consecutive_qp_failures = 1;
    EXPECT_NO_THROW(SqpSolver{o});
    o.advanced.max_consecutive_qp_failures = 7;
    EXPECT_NO_THROW(SqpSolver{o});
    o.advanced.qp_iteration_limit_retry = true;
    EXPECT_NO_THROW(SqpSolver{o});
    o.advanced.qp_iteration_limit_retry = false;
    EXPECT_NO_THROW(SqpSolver{o});
}

TEST(QpCapValidation, TheDumpCarriesBothLinesInDeclarationPosition) {
    SqpOptions o = base_options();
    o.advanced.max_consecutive_qp_failures = 4;
    o.advanced.qp_iteration_limit_retry = true;
    std::ostringstream os;
    dump_options(o, os);
    const std::string text = os.str();
    EXPECT_NE(text.find("max_consecutive_qp_failures = 4\n"), std::string::npos) << text;
    EXPECT_NE(text.find("qp_iteration_limit_retry = true\n"), std::string::npos) << text;
    // DECLARATION POSITION: both sit after `project_start_point` and before the
    // `common.` block, which is what the drift pin's line count is counting.
    EXPECT_LT(text.find("project_start_point"), text.find("max_consecutive_qp_failures"));
    EXPECT_LT(text.find("max_consecutive_qp_failures"), text.find("qp_iteration_limit_retry"));
    EXPECT_LT(text.find("qp_iteration_limit_retry"), std::string::npos)
        << "the common block is first since M8 AP-2 B3";
}

// ---------------------------------------------------------------------------
// The failed subproblem's own step, on the same capped fixture
// ---------------------------------------------------------------------------

TEST(QpFailureStep, TheCappedFixtureConvergesOnItsOwnSteps) {
    // THE SHIPPED DEFAULT on the fixture every lever above reads with it off.
    // At a one-minor cap every subproblem fails, and every failed walk still
    // stands on a point of its box with a predicted decrease: the strategy takes
    // those points, and the solve reaches the answer the UNCAPPED solve reaches
    // instead of the kNumericalError the routing alone ends on.
    EXPECT_TRUE(SqpOptions{}.advanced.qp_failure_step);
    BoxPullModel model;
    const SqpResult reference = SqpSolver(with_sqp_walk(base_options()))
                                    .solve(hven::detail::problem_ref(model), cold_start());
    ASSERT_EQ(reference.status, SolveStatus::kOptimal);

    SqpOptions o = with_sqp_walk(base_options());
    o.advanced.qp_failure_step = true;
    o.qp.max_iterations = 1;
    SqpSolver driver(o);
    const SqpResult out = driver.solve(hven::detail::problem_ref(model), cold_start());

    EXPECT_EQ(out.status, SolveStatus::kOptimal);
    EXPECT_NEAR(out.f, reference.f, 1e-9);
    EXPECT_GE(out.counters.diagnostics.qp_failure_steps_accepted, 1);
    EXPECT_LE(out.counters.diagnostics.qp_failure_steps_accepted,
              out.counters.diagnostics.qp_failure_steps_judged);
    // Each capped exit was taken or routed -- none ended the solve -- and the
    // budget's run never reached its limit.
    EXPECT_EQ(out.counters.diagnostics.qp_maxiter_exits,
              out.counters.diagnostics.qp_failure_steps_accepted + out.counters.qp_failures_routed);
    EXPECT_LT(out.counters.diagnostics.qp_failures_in_a_row_peak,
              o.advanced.max_consecutive_qp_failures);

    // AND OFF IS THE ROUTING EXACTLY: `base_options()` is the off state.
    SqpOptions off = o;
    off.advanced.qp_failure_step = false;
    const SqpResult routed = SqpSolver(off).solve(hven::detail::problem_ref(model), cold_start());
    // Declared pin move: a minor-cap exit is kStalled; it was kNumericalError.
    EXPECT_EQ(routed.status, SolveStatus::kStalled);
    EXPECT_EQ(routed.counters.diagnostics.qp_failure_steps_judged, 0);
    EXPECT_EQ(routed.counters.diagnostics.qp_failure_steps_accepted, 0);
}

TEST(QpFailureStep, TheDumpCarriesTheLineAfterTheCapRetry) {
    SqpOptions o = base_options();
    o.advanced.qp_failure_step = true;
    std::ostringstream os;
    dump_options(o, os);
    const std::string text = os.str();
    EXPECT_NE(text.find("qp_failure_step = true\n"), std::string::npos) << text;
    EXPECT_LT(text.find("qp_iteration_limit_retry"), text.find("qp_failure_step"));
    EXPECT_LT(text.find("qp_failure_step"), text.find("equality_basis"));
}

// GL-0: three routed failures in a row at one iterate are one run of three: each lands in
// `reject_qp_failed` and in the next bucket of the run histogram.
TEST(QpCapBudget, ConsecutiveRoutedFailuresAreOneRejectionRunInTheGl0Counters) {
    SqpOptions o = with_sqp_walk(base_options());
    o.qp.max_iterations = 1;
    o.advanced.max_consecutive_qp_failures = 3;
    BoxPullModel model;
    SqpSolver driver(o);
    const SqpResult out = driver.solve(hven::detail::problem_ref(model), cold_start());
    const SqpCounters &c = out.counters;
    EXPECT_EQ(c.qp_failures_routed, 3);
    EXPECT_EQ(c.rejected_steps, 3);
    EXPECT_EQ(c.diagnostics.reject_qp_failed, 3);
    EXPECT_EQ(c.diagnostics.reject_funnel_ceiling + c.diagnostics.reject_f_armijo +
                  c.diagnostics.reject_h_funnel + c.diagnostics.reject_other,
              0);
    EXPECT_EQ(c.diagnostics.rejection_run_histogram, (std::array<Index, 5>{1, 1, 1, 0, 0}));
}

// ---------------------------------------------------------------------------
// Status labels: the minor-cap exit is kStalled, and a failure exit at an acceptable
// point is kAcceptable. Labels only: the two arms of each test run the same
// solve and must agree on everything but the label.
// ---------------------------------------------------------------------------

namespace {
SqpOptions rf1_capped(double acceptable) {
    SqpOptions o = base_options();
    o.qp.max_iterations = 1;
    o.advanced.max_consecutive_qp_failures = 1;
    o.termination.acceptable_stationarity_tol = acceptable;
    o.termination.acceptable_equality_tol = acceptable;
    o.termination.acceptable_inequality_tol = acceptable;
    o.termination.acceptable_complementarity_tol = acceptable;
    // A tracked best iterate, so the label's effect on `best_iterate` is visible.
    o.common.return_best = ReturnBest::kOnLimit;
    return o;
}
} // namespace

TEST(Rf1MinorCapExit, TheCappedExitIsStalledBesideItsOwnStopReason) {
    // THE TIGHTEST TIER validate() accepts (the convergence tolerances): the capped
    // point is not acceptable, so the exit keeps its own label.
    BoxPullModel model;
    const SqpResult out = SqpSolver(with_sqp_walk(rf1_capped(SqpOptions{}.common.optimality_tol)))
                              .solve(hven::detail::problem_ref(model), cold_start());
    ASSERT_EQ(out.counters.diagnostics.qp_maxiter_exits, 2) << "premise: both majors capped";
    ASSERT_EQ(out.counters.diagnostics.qp_numerical_exits, 0);
    EXPECT_EQ(out.status, SolveStatus::kStalled);
    EXPECT_EQ(out.stop_reason, StopReason::kSubproblemIterationLimit);
    EXPECT_EQ(out.message, "stalled: the QP subproblem reached its minor-iteration cap and no "
                           "retry was left");
    EXPECT_TRUE(out.best_iterate.has_value()) << "a kStalled exit keeps its best iterate";
}

TEST(Rf1MinorCapExit, AtAnAcceptablePointTheSameExitIsAcceptableAndNothingElseMoves) {
    BoxPullModel model;
    const SqpResult tight = SqpSolver(rf1_capped(SqpOptions{}.common.optimality_tol))
                                .solve(hven::detail::problem_ref(model), cold_start());
    const SqpResult wide =
        SqpSolver(rf1_capped(1e10)).solve(hven::detail::problem_ref(model), cold_start());
    EXPECT_EQ(wide.status, SolveStatus::kAcceptable);
    EXPECT_EQ(wide.stop_reason, StopReason::kNone);
    EXPECT_EQ(wide.message, "converged to an acceptable level: the solve stopped at a point "
                            "inside the acceptable tolerances: exit subproblem_iteration_limit");
    EXPECT_FALSE(wide.best_iterate.has_value()) << "no kAcceptable carries a best iterate";
    // THE LABEL ONLY: the same path, point and work.
    EXPECT_EQ(wide.counters.major_iters, tight.counters.major_iters);
    EXPECT_EQ(wide.counters.factorizations, tight.counters.factorizations);
    EXPECT_EQ(wide.counters.qp_minor_iters, tight.counters.qp_minor_iters);
    EXPECT_EQ(wide.history.size(), tight.history.size());
    EXPECT_EQ(wide.f, tight.f);
    ASSERT_EQ(wide.x.size(), tight.x.size());
    EXPECT_TRUE((wide.x.array() == tight.x.array()).all());
    EXPECT_EQ(wide.feasibility, tight.feasibility);
}

// The same limit on the active-set kernel. How often it tries a capped subproblem again is its own
// affair; what the solve reports of the limit is not.
TEST(QpCapOnTheKernel, ASolveThatTheLimitEndsSaysSo) {
    BoxPullModel model;
    SqpOptions o = rf1_capped(SqpOptions{}.common.optimality_tol);
    o.experimental.set<experimental::SqpActiveSetKernel>(true);
    const SqpResult out = SqpSolver(o).solve(hven::detail::problem_ref(model), cold_start());
    EXPECT_EQ(out.status, SolveStatus::kStalled);
    EXPECT_EQ(out.stop_reason, StopReason::kSubproblemIterationLimit);
    EXPECT_EQ(out.message, "stalled: the QP subproblem reached its minor-iteration cap and no "
                           "retry was left");
    EXPECT_GE(out.counters.diagnostics.qp_maxiter_exits, 1);
    EXPECT_EQ(out.counters.diagnostics.qp_numerical_exits, 0);
    EXPECT_EQ(out.counters.diagnostics.qp_cap_retries, 0);
    ASSERT_GE(out.history.size(), 2u);
    EXPECT_EQ(out.history.back().sqp->qp_status, QpStatus::kIterationLimit);
    EXPECT_EQ(out.history.back().sqp->qp_minor_iterations, 1);
}

TEST(QpCapOnTheKernel, TheLastPointOfACappedSubproblemIsTried) {
    BoxPullModel model;
    SqpOptions o = base_options();
    o.experimental.set<experimental::SqpActiveSetKernel>(true);
    const SqpResult reference = SqpSolver(o).solve(hven::detail::problem_ref(model), cold_start());
    ASSERT_EQ(reference.status, SolveStatus::kOptimal);
    o.advanced.qp_failure_step = true;
    o.qp.max_iterations = 4;
    const SqpResult out = SqpSolver(o).solve(hven::detail::problem_ref(model), cold_start());
    EXPECT_EQ(out.status, SolveStatus::kOptimal);
    EXPECT_NEAR(out.f, reference.f, 1e-9);
    EXPECT_GE(out.counters.diagnostics.qp_maxiter_exits, 1);
    EXPECT_EQ(out.counters.diagnostics.qp_numerical_exits, 0);
    EXPECT_GE(out.counters.diagnostics.qp_failure_steps_accepted, 1);
}

} // namespace hven

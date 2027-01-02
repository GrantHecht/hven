// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// The active-set kernel (SqpSolverImpl::use_active_set_kernel): a refused main subproblem is a
// failed one, and the kernel's last point can be tried as a step. The refusals come in through
// KernelQpAdapterSeam (docs/testing.md); the solves behind them are real. Compiled only into
// hven_sqp_seam_tests.

#include <array>
#include <functional>
#include <limits>
#include <numeric>
#include <stdexcept>
#include <string>
#include <utility>

#include <gtest/gtest.h>

#include <hven/core/stop.h>
#include <hven/detail/model/problem_access.h>
#include <hven/detail/sqp/kernel_qp_adapter.h>
#include <hven/detail/sqp/kernel_qp_adapter_seam.h>
#include <hven/detail/sqp/sqp_solver_impl.h>
#include <hven/detail/warmstart/sqp_warm_access.h>
#include <hven/sqp/sqp_solver_types.h>

#include "model/support/hs_problems.h"
#include "qp/support/qp_as_nlp_model.h"
#include "sqp/support/nlp_kkt_check.h"
#include "sqp/support/two_variable_models.h"
#include "support/sqp_walk.h"

namespace {

using hven::test_support::with_sqp_walk;

using namespace hven;
using hven::detail::InnerPlace;
using hven::detail::KernelQpAdapter;
using hven::detail::KernelQpAnswer;
using hven::detail::KernelQpRefusal;
using hven::detail::QpProblem;
using hven::detail::QpSolution;
using hven::detail::SqpSolverAccess;
using hven::detail::kernel::KernelReason;
using hven::detail::kernel::KernelResult;
using hven::detail::kernel::KernelStatus;
using hven::test_support::CircleProblem;
using hven::test_support::LineProblem;
using hven::test_support::QpAsNlpModel;
using hven::test_support::ValleyProblem;
using Seam = hven::detail::testing::KernelQpAdapterSeam;

constexpr double kInf = std::numeric_limits<double>::infinity();
constexpr double kNan = std::numeric_limits<double>::quiet_NaN();

void refuse(KernelResult &r, KernelReason why = KernelReason::kFeasibilityUncertified) {
    r.status = KernelStatus::kNumericalError;
    r.reason = why;
}

class KernelLastPoint : public ::testing::Test {
  protected:
    void SetUp() override { Seam::reset(); }
    void TearDown() override { Seam::reset(); }
};

// min 1/2 |x|^2 - 3 x0 - x1  s.t.  x0 + x1 = 2, x1 <= 5, |x| <= 4. The solution is (2, 0); with a
// radius of 1 it is (1, 1), and the window holds both.
QpProblem small_qp() {
    QpProblem q;
    q.H = SpMatRM(2, 2);
    q.H.insert(0, 0) = 1.0;
    q.H.insert(1, 1) = 1.0;
    q.g = Vec(2);
    q.g << -3.0, -1.0;
    q.Ae = SpMatRM(1, 2);
    q.Ae.insert(0, 0) = 1.0;
    q.Ae.insert(0, 1) = 1.0;
    q.be = Vec::Constant(1, 2.0);
    q.Ai = SpMatRM(1, 2);
    q.Ai.insert(0, 1) = 1.0;
    q.bi = Vec::Constant(1, 5.0);
    q.lower = Vec::Constant(2, -4.0);
    q.upper = Vec::Constant(2, 4.0);
    return q;
}

KernelQpAnswer ask(const QpProblem &qp, double radius, bool wanted = true) {
    KernelQpAdapter adapter{QpOptions{}};
    return adapter.solve({.qp = qp, .radius = radius, .give_last_point = wanted});
}

// The point, its working set and the sides of the window, as an answer would have them, and no
// multipliers.
TEST_F(KernelLastPoint, IsThePointWithItsWorkingSetAndNoMultipliers) {
    const QpProblem qp = small_qp();
    for (const double radius : {kInf, 1.5}) {
        SCOPED_TRACE(radius);
        Seam::reset();
        const KernelQpAnswer whole = ask(qp, radius);
        ASSERT_TRUE(whole.usable());
        EXPECT_FALSE(whole.last_point);
        ASSERT_NE(whole.solution.lambda_e, Vec::Zero(1));
        Seam::on_result = [](int, KernelResult &r) { refuse(r); };
        EXPECT_FALSE(ask(qp, radius, false).last_point);
        const KernelQpAnswer a = ask(qp, radius);
        ASSERT_TRUE(a.last_point);
        const QpSolution &p = *a.last_point;
        EXPECT_EQ(p.status, QpStatus::kNumericalError);
        EXPECT_FALSE(p.x_stands_in);
        EXPECT_EQ(p.x, whole.solution.x);
        EXPECT_EQ(p.bound_state, whole.solution.bound_state);
        EXPECT_EQ(p.ineq_active, whole.solution.ineq_active);
        EXPECT_EQ(p.tr_active, whole.solution.tr_active);
        EXPECT_EQ(p.tr_active[0], radius == 1.5);
        EXPECT_EQ(p.lambda_e, Vec::Zero(1));
        EXPECT_EQ(p.lambda_i, Vec::Zero(1));
        EXPECT_EQ(p.z, Vec::Zero(2));
        EXPECT_EQ(a.solution.x.size(), 0);
    }
}

// Off a row, outside the box, outside the window alone, not finite: 0 stands in. A miss within the
// tolerance of the reading is none.
TEST_F(KernelLastPoint, APointThatAnAnswerCouldNotHaveIsNotGiven) {
    const QpProblem qp = small_qp();
    const struct {
        const char *name;
        double radius;
        std::array<double, 2> x;
        bool given;
    } cases[] = {{"on the row", kInf, {1.0, 1.0}, true},
                 {"off the row by 1e-10", kInf, {1.0, 1.0 + 1e-10}, true},
                 {"off the row by 1e-6", kInf, {1.0, 1.0 + 1e-6}, false},
                 {"off the row by 1", kInf, {1.0, 2.0}, false},
                 {"outside the box", kInf, {-4.5, 6.5}, false},
                 {"in the window", 2.5, {-0.25, 2.25}, true},
                 {"outside the window", 2.5, {-1.0, 3.0}, false},
                 {"not a number", kInf, {kNan, 1.0}, false},
                 {"infinite", kInf, {1.0, kInf}, false}};
    for (const auto &c : cases) {
        SCOPED_TRACE(c.name);
        Seam::on_result = [&](int, KernelResult &r) {
            refuse(r);
            r.x.assign(c.x.begin(), c.x.end());
        };
        const KernelQpAnswer a = ask(qp, c.radius);
        ASSERT_TRUE(a.last_point);
        EXPECT_EQ(a.last_point->x_stands_in, !c.given);
        EXPECT_EQ(a.last_point->x, c.given ? Vec(Vec::Map(c.x.data(), 2)) : Vec(Vec::Zero(2)));
        EXPECT_EQ(a.last_point->status, QpStatus::kNumericalError);
        EXPECT_EQ(a.last_point->bound_state.size(), 2u);
    }
}

// Nor after a refusal that puts the point itself in doubt, however good it looks.
TEST_F(KernelLastPoint, SomeRefusalsPutThePointInDoubt) {
    using St = KernelStatus;
    using Re = KernelReason;
    const struct {
        St status;
        Re reason;
        KernelQpRefusal refusal;
        bool given;
    } cases[] = {
        {St::kNumericalError, Re::kBasis, KernelQpRefusal::kBasis, true},
        {St::kNumericalError, Re::kFeasibilityUncertified, KernelQpRefusal::kFeasibilityUncertified,
         true},
        {St::kNoVerdict, Re::kInfeasibleUncertified, KernelQpRefusal::kInfeasibleUnproved, true},
        {St::kIterationLimit, Re::kPhase1Budget, KernelQpRefusal::kIterationLimit, true},
        {St::kSizeLimit, Re::kSuperbasicLimit, KernelQpRefusal::kSuperbasicLimit, true},
        {St::kNumericalError, Re::kUnbounded, KernelQpRefusal::kUnbounded, false},
        {St::kNumericalError, Re::kUnboundedUncertified, KernelQpRefusal::kUnbounded, false},
        {St::kNumericalError, Re::kBoxContractViolation, KernelQpRefusal::kKernelDefect, false},
        {St::kIterationLimit, Re::kStopRequested, KernelQpRefusal::kStopped, false},
        {St::kIterationLimit, Re::kTimeLimit, KernelQpRefusal::kTimeLimit, false}};
    for (const auto &c : cases) {
        SCOPED_TRACE(to_string(c.refusal));
        Seam::on_result = [&](int, KernelResult &r) {
            r.status = c.status;
            r.reason = c.reason;
        };
        const KernelQpAnswer a = ask(small_qp(), kInf);
        ASSERT_EQ(a.refusal, c.refusal);
        ASSERT_TRUE(a.last_point);
        EXPECT_EQ(a.last_point->x_stands_in, !c.given);
    }
}

// ---------------------------------------------------------------------------------------------
// The driver.

struct Solved : SqpResult {
    hven::detail::MainKernelCounts kernel;
    hven::detail::InnerFailures inner;
    Index walks(InnerPlace p) const { return inner.walks[static_cast<std::size_t>(p)]; }
    Index walks() const {
        return std::accumulate(inner.walks.begin(), inner.walks.end(), Index{0});
    }
    Index walks_in_restoration() const {
        return std::accumulate(inner.walks_in_restoration.begin(), inner.walks_in_restoration.end(),
                               Index{0});
    }
};

// A radius that holds the whole step of the line problem, also after one shrink.
SqpOptions quiet() {
    SqpOptions o;
    o.common.verbosity = Verbosity::kSilent;
    o.trust_region_initial = 10.0;
    return o;
}

template <class... Args> Solved solve_with(SqpSolver &s, Args &&...args) {
    Solved r{s.solve(std::forward<Args>(args)...), {}, {}};
    r.kernel = SqpSolverAccess::impl(s).kernel_counts();
    r.inner = SqpSolverAccess::impl(s).inner_failures();
    return r;
}

Solved solve(const NlpModel &m, const SqpOptions &o = quiet()) {
    SqpSolver s(o);
    SqpSolverAccess::impl(s).use_active_set_kernel(true);
    return solve_with(s, hven::detail::problem_ref(m), m.start_point());
}

// Refuses the calls from the k-th on, `times` of them, all with a negative number, and hands each
// result to `change` first.
void refuse_from(int k, int times, std::function<void(KernelResult &)> change = nullptr) {
    Seam::on_result = [k, times, change = std::move(change), call = 0](int solve,
                                                                       KernelResult &r) mutable {
        call += solve == 1 ? 1 : 0;
        if (call > k && (times < 0 || call <= k + times)) {
            if (change) {
                change(r);
            }
            refuse(r);
        }
    };
}

void put_off_the_rows(KernelResult &r) {
    for (double &x : r.x) {
        x += 100.0;
    }
}

// From (0, 0) with the multiplier 1: at the solution (1.5, 0.5) of the line problem, whose
// multiplier is -0.5, the stationarity error is 1.5 as long as the multiplier is the old one.
Solved with_a_wrong_multiplier(bool full_step_first) {
    const LineProblem m(0.0, 0.0);
    SqpOptions o = quiet();
    o.advanced.warm_full_step = full_step_first;
    SqpSolver s(o);
    SqpSolverAccess::impl(s).use_active_set_kernel(true);
    const Solved healthy = solve_with(s, hven::detail::problem_ref(m), m.start_point());
    EXPECT_EQ(healthy.status, SolveStatus::kOptimal);
    EXPECT_NEAR(healthy.lambda(0), -0.5, 1e-9);
    hven::detail::SqpWarmState warm = hven::detail::SqpWarmAccess::state(healthy.sqp_warm_start);
    warm.x = m.start_point();
    warm.lambda_e(0) = 1.0;
    warm.hot = nullptr;
    refuse_from(0, 1);
    return solve_with(s, hven::detail::problem_ref(m), m.start_point(),
                      hven::detail::SqpWarmAccess::wrap(std::move(warm)));
}

// The step is taken with the multipliers that the iterate had, the radius does not grow, and the
// answer after it brings the multipliers.
TEST_F(KernelLastPoint, IsTakenAsAStepWithTheOldMultipliers) {
    const Solved r = with_a_wrong_multiplier(false);
    EXPECT_EQ(r.status, SolveStatus::kOptimal) << r.message;
    EXPECT_EQ(r.kernel.asked, 2);
    EXPECT_EQ(r.kernel.last_points, 1);
    EXPECT_EQ(r.kernel.last_points_judged, 1);
    EXPECT_EQ(r.kernel.last_points_accepted, 1);
    EXPECT_EQ(r.counters.diagnostics.qp_failure_steps_accepted, 1);
    EXPECT_EQ(r.walks(), 0);
    ASSERT_GE(r.history.size(), 2u);
    ASSERT_TRUE(r.history[0].sqp && r.history[1].sqp);
    EXPECT_NEAR(r.history[1].feasibility, 0.0, 1e-9);
    EXPECT_NEAR(r.history[1].stationarity, 1.5, 1e-6);
    EXPECT_NEAR(r.lambda(0), -0.5, 1e-9);
}

// The model throws something that is no EvaluationError at the trial that the failed subproblem
// offers: the query was asked, so the partial result counts it.
TEST_F(KernelLastPoint, AnExceptionOutOfTheModelAtThatTrialCountsTheQuery) {
    struct Line final : hven::test_support::TwoVariableModel {
        Line() : TwoVariableModel(0.0, 0.0, 10.0) {}
        double f(double a, double b) const override { return 0.5 * (a * a + b * b) - a; }
        Vec g(double a, double b) const override { return pair(a - 1.0, b); }
        double c(double a, double b) const override { return a + b - 2.0; }
        Vec row(double, double) const override { return pair(1.0, 1.0); }
        Vec curvature(double, double, double s, double) const override { return pair(s, s); }
    } m;
    SqpOptions o = quiet();
    o.advanced.warm_full_step = false; // the point is offered only where a trial is judged
    SqpSolver s(o);
    SqpSolverAccess::impl(s).use_active_set_kernel(true);
    const Solved healthy = solve_with(s, hven::detail::problem_ref(m), m.start_point());
    ASSERT_EQ(healthy.status, SolveStatus::kOptimal) << healthy.message;
    hven::detail::SqpWarmState warm = hven::detail::SqpWarmAccess::state(healthy.sqp_warm_start);
    warm.x = m.start_point();
    warm.lambda_e(0) = 1.0;
    warm.hot = nullptr;
    int subproblems = 0;
    Seam::on_result = [&](int solve, KernelResult &r) {
        subproblems += solve == 1 ? 1 : 0;
        if (subproblems == 1) {
            refuse(r);
        }
    };
    Index points = 0;
    Index gradients = 0;
    m.on_evaluation = [&](hven::test_support::Evaluation e) {
        gradients += e == hven::test_support::Evaluation::kGradient ? 1 : 0;
        // The first is the start, the second the offered trial.
        if (e == hven::test_support::Evaluation::kEqualities && ++points == 2) {
            throw std::runtime_error("model");
        }
    };
    EXPECT_THROW((void)s.solve(hven::detail::problem_ref(m), m.start_point(),
                               hven::detail::SqpWarmAccess::wrap(std::move(warm))),
                 std::runtime_error);
    const SqpCounters c = s.last_result().counters;
    ASSERT_EQ(points, 2) << "premise";
    ASSERT_EQ(subproblems, 1) << "premise: no step of an answered subproblem";
    ASSERT_EQ(c.elastic_activations, 0) << "premise: offered ahead of the ladder";
    EXPECT_EQ(c.evals_full, gradients);
    EXPECT_EQ(c.evals_full + c.diagnostics.evals_values, points);
}

// A step that the radius holds back lets it grow where it is an answer, and not here.
TEST_F(KernelLastPoint, DoesNotLetTheRadiusGrow) {
    const LineProblem m(0.0, 0.0);
    SqpOptions o = quiet();
    o.trust_region_initial = 1.2;
    const Solved answered = solve(m, o);
    ASSERT_GE(answered.history.size(), 2u);
    ASSERT_GT(answered.history[1].sqp->trust_radius, 1.2);
    refuse_from(0, 1);
    const Solved r = solve(m, o);
    ASSERT_EQ(r.kernel.last_points_accepted, 1);
    ASSERT_GE(r.history.size(), 2u);
    EXPECT_EQ(r.history[1].sqp->trust_radius, 1.2);
    EXPECT_EQ(r.status, SolveStatus::kOptimal) << r.message;
}

// Where a warm start takes its first steps without a judge, no such point is tried. Neither retry
// is another question here, for the step is short and the start was cold: the ladder has the major.
TEST_F(KernelLastPoint, IsNotTriedWithoutAJudge) {
    const Solved r = with_a_wrong_multiplier(true);
    EXPECT_EQ(r.status, SolveStatus::kOptimal) << r.message;
    EXPECT_EQ(r.kernel.asked, 1);
    EXPECT_EQ(r.counters.elastic_activations, 1);
    EXPECT_EQ(r.kernel.last_points, 1);
    EXPECT_EQ(r.kernel.last_points_judged, 0);
    EXPECT_EQ(r.walks(), 0);
}

// A point that does not qualify is not tried: the region shrinks and the kernel is asked again.
TEST_F(KernelLastPoint, IsNotTriedOffTheRows) {
    const LineProblem m(0.0, 0.0);
    refuse_from(0, 1, put_off_the_rows);
    const Solved r = solve(m);
    EXPECT_EQ(r.status, SolveStatus::kOptimal) << r.message;
    EXPECT_EQ(r.kernel.refused_uncertified, 1);
    EXPECT_EQ(r.kernel.last_points, 0);
    EXPECT_EQ(r.kernel.last_points_judged, 0);
    EXPECT_EQ(r.counters.diagnostics.qp_failure_steps_judged, 0);
    EXPECT_EQ(r.counters.diagnostics.qp_retry_rung_shrink, 1);
    EXPECT_EQ(r.walks(), 0);
}

// Every retry asks the kernel. The two that change the walk, its algebra and its regularization,
// are not taken. At a feasible point the solve then ends as a failed subproblem.
TEST_F(KernelLastPoint, TheRetriesAskTheKernel) {
    const LineProblem m(1.0, 1.0);
    refuse_from(0, -1, put_off_the_rows);
    SqpOptions o = quiet();
    o.advanced.max_consecutive_qp_failures = 10;
    const Solved r = solve(m, o);
    EXPECT_EQ(r.status, SolveStatus::kNumericalError) << r.message;
    EXPECT_EQ(r.stop_reason, StopReason::kSubproblemFailure);
    EXPECT_GE(r.counters.diagnostics.qp_retry_rung_shrink, 1);
    EXPECT_EQ(r.counters.diagnostics.qp_retry_rung_algebra, 0);
    EXPECT_EQ(r.counters.diagnostics.qp_retry_rung_regularization, 0);
    EXPECT_EQ(r.kernel.asked, 1 + r.counters.diagnostics.qp_retry_rung_shrink +
                                  r.counters.diagnostics.qp_retry_rung_cold);
    EXPECT_EQ(r.walks(), 0);
    EXPECT_GT(r.kernel.iterations, 0);
    EXPECT_EQ(r.counters.qp_minor_iters, r.kernel.iterations);
    EXPECT_EQ(r.counters.factorizations, r.kernel.factorizations);
}

// The point where the kernel gave up is 0 and predicts nothing. That does not say that the model
// has nothing more to give: the solve does not end as stalled at the radius's floor.
TEST_F(KernelLastPoint, SaysNothingOfWhatTheModelPromises) {
    const LineProblem m(1.0, 1.0);
    refuse_from(0, -1, [](KernelResult &r) { r.x.assign(r.x.size(), 0.0); });
    const Solved r = solve(m);
    EXPECT_GE(r.kernel.last_points, 1);
    EXPECT_EQ(r.kernel.last_points_judged, 0);
    EXPECT_EQ(r.counters.diagnostics.trust_region_floor_exits, 0);
    EXPECT_EQ(r.status, SolveStatus::kNumericalError) << r.message;
    EXPECT_EQ(r.stop_reason, StopReason::kSubproblemFailure);
}

// No verdict rests on it. On every problem, with one refusal at each call in turn and with nothing
// but refusals from there on: never infeasible, for each has a solution, and optimal only where the
// returned point and multipliers pass a measurement of their own.
TEST_F(KernelLastPoint, NoVerdictRestsOnIt) {
    Index accepted = 0;
    int solves = 0;
    for (const int number :
         {3, 5, 6, 7, 10, 11, 12, 14, 15, 22, 25, 26, 27, 28, 30, 33, 35, 39, 40, 43, 45, 77, 79}) {
        const auto p = hven::test_support::make_hs(number);
        for (const int times : {1, -1}) {
            for (int k = 0; k < 12; ++k) {
                SCOPED_TRACE(::testing::Message()
                             << "problem " << number << ", from call " << k << ", " << times);
                refuse_from(k, times);
                SqpOptions o = quiet();
                o.common.max_iterations = 100;
                const Solved r = solve(*p.model, o);
                ++solves;
                accepted += r.kernel.last_points_accepted;
                EXPECT_NE(r.status, SolveStatus::kInfeasible) << r.message;
                EXPECT_EQ(r.walks(InnerPlace::kWalk), 0);
                if (r.status == SolveStatus::kOptimal) {
                    const auto kkt =
                        hven::test_support::self_check_kkt(*p.model, r, o.common.feasibility_tol);
                    const double scale = 1.0 + r.lambda.lpNorm<Eigen::Infinity>();
                    EXPECT_LE(kkt.stationarity, 10.0 * o.common.optimality_tol * scale);
                    EXPECT_LE(kkt.primal, 10.0 * o.common.feasibility_tol);
                    EXPECT_LE(kkt.dual_sign, 10.0 * o.common.optimality_tol);
                    EXPECT_LE(kkt.complementarity, 10.0 * o.common.optimality_tol * scale);
                }
                if (r.kernel.asked <= k) {
                    break;
                }
            }
        }
    }
    EXPECT_GE(solves, 100);
    EXPECT_GE(accepted, 100);
}

// An exception in the kernel's call is a failed subproblem without a point.
TEST_F(KernelLastPoint, AnExceptionLeavesNone) {
    Seam::on_result = [call = 0](int, KernelResult &) mutable {
        if (++call == 1) {
            throw std::logic_error("test");
        }
    };
    const Solved r = solve(LineProblem(0.0, 0.0));
    EXPECT_EQ(r.status, SolveStatus::kOptimal) << r.message;
    EXPECT_NE(r.message.find("active-set kernel solve: test"), std::string::npos) << r.message;
    EXPECT_EQ(r.kernel.refused_other, 1);
    EXPECT_EQ(r.kernel.last_points, 0);
    EXPECT_EQ(r.counters.diagnostics.qp_retry_rung_shrink, 1);
    EXPECT_EQ(r.walks(), 0);
}

TEST_F(KernelLastPoint, AStopEndsTheSolve) {
    StopSource source;
    int calls = 0;
    Seam::on_result = [&](int, KernelResult &r) {
        ++calls;
        source.request_stop();
        r.status = KernelStatus::kIterationLimit;
        r.reason = KernelReason::kStopRequested;
    };
    SolveBudget budget;
    budget.stop = source.token();
    const LineProblem m(0.0, 0.0);
    SqpSolver s(quiet());
    SqpSolverAccess::impl(s).use_active_set_kernel(true);
    const Solved r = solve_with(s, hven::detail::problem_ref(m), m.start_point(), budget);
    EXPECT_EQ(calls, 1);
    EXPECT_EQ(r.status, SolveStatus::kInterrupted);
    EXPECT_EQ(r.stop_reason, StopReason::kStopRequested);
    EXPECT_EQ(r.kernel.last_points_judged, 0);
}

// A step whose major the callback stops is not taken, and is not counted as taken.
TEST_F(KernelLastPoint, AStepThatIsStoppedIsNotCounted) {
    const LineProblem m(0.0, 0.0);
    const SqpOptions o = quiet();
    refuse_from(0, 1);
    SqpSolver s(o);
    SqpSolverAccess::impl(s).use_active_set_kernel(true);
    s.set_iteration_callback([&s](const IterationEvent &) {
        return SqpSolverAccess::impl(s).kernel_counts().last_points_accepted > 0
                   ? CallbackAction::kStop
                   : CallbackAction::kContinue;
    });
    const Solved r = solve_with(s, hven::detail::problem_ref(m), m.start_point());
    EXPECT_EQ(r.status, SolveStatus::kInterrupted);
    EXPECT_EQ(r.kernel.last_points_judged, 1);
    EXPECT_EQ(r.kernel.last_points_accepted, 0);
    EXPECT_EQ(r.counters.steps_accepted, 0);
}

// The first subproblem of a hot start is the kernel's, too: the handle is the walk's.
TEST_F(KernelLastPoint, AHotStartAsksTheKernel) {
    SqpOptions o = with_sqp_walk(quiet());
    o.common.start_level = StartLevel::kHot;
    SqpSolver s(o);
    const LineProblem m(0.0, 0.0);
    const SqpResult cold = s.solve(hven::detail::problem_ref(m), m.start_point());
    ASSERT_NE(hven::detail::SqpWarmAccess::state(cold.sqp_warm_start).hot, nullptr);
    SqpSolverAccess::impl(s).use_active_set_kernel(true);
    hven::detail::SqpWarmState warm = hven::detail::SqpWarmAccess::state(cold.sqp_warm_start);
    warm.x = m.start_point();
    const Solved r = solve_with(s, hven::detail::problem_ref(m), m.start_point(),
                                hven::detail::SqpWarmAccess::wrap(std::move(warm)));
    EXPECT_EQ(r.status, SolveStatus::kOptimal);
    EXPECT_GE(r.kernel.asked, 1);
    EXPECT_EQ(r.walks(), 0);
}

// What the walk kept from an earlier solve does not go out with a solve of refusals.
TEST_F(KernelLastPoint, LeavesNoHotHandle) {
    SqpSolver s(quiet());
    const LineProblem m(0.0, 0.0);
    ASSERT_EQ(s.solve(hven::detail::problem_ref(m), m.start_point()).status, SolveStatus::kOptimal);
    SqpSolverAccess::impl(s).use_active_set_kernel(true);
    refuse_from(0, -1);
    const Solved r = solve_with(s, hven::detail::problem_ref(m), m.start_point());
    ASSERT_EQ(r.walks(), 0);
    EXPECT_NE(r.status, SolveStatus::kOptimal);
    EXPECT_EQ(hven::detail::SqpWarmAccess::state(r.sqp_warm_start).hot, nullptr);
}

// The walk's solves by place: none with the kernel, in a restoration neither, and those of a solve
// without it are seen.
TEST_F(KernelLastPoint, TheWalksSolvesAreCountedByPlace) {
    const Solved circle = solve(CircleProblem());
    ASSERT_EQ(circle.status, SolveStatus::kOptimal);
    ASSERT_GE(circle.counters.soc_steps, 1);
    EXPECT_EQ(circle.walks(), 0);
    EXPECT_EQ(circle.walks_in_restoration(), 0);

    SqpOptions o = with_sqp_walk(quiet());
    o.trust_region_initial = 8.0;
    const Solved valley = solve(ValleyProblem(), o);
    ASSERT_GT(valley.counters.restoration_iters, 0);
    EXPECT_EQ(valley.walks(), 0);
    EXPECT_EQ(valley.walks_in_restoration(), 0);

    SqpSolver off(o);
    const ValleyProblem v;
    const Solved walked = solve_with(off, hven::detail::problem_ref(v), v.start_point());
    ASSERT_GT(walked.counters.restoration_iters, 0);
    EXPECT_GE(walked.walks_in_restoration(), walked.counters.restoration_iters);

    SqpSolver plain(with_sqp_walk(quiet()));
    const LineProblem m(0.0, 0.0);
    const Solved walk = solve_with(plain, hven::detail::problem_ref(m), m.start_point());
    EXPECT_EQ(walk.walks(InnerPlace::kWalk), walk.counters.major_iters);
    EXPECT_EQ(walk.kernel.asked, 0);
}

} // namespace

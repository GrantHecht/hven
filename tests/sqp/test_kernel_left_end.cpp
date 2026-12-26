// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

/// A step that a subproblem reached along negative curvature is not taken: the multipliers become
/// those of the first-order point that the subproblem left on its way, and x stays
/// (SqpSolverImpl::take_left_end). Solves on the active-set kernel alone.

#include <chrono>
#include <cmath>
#include <functional>
#include <limits>
#include <memory>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

#include <gtest/gtest.h>

#include <hven/core/errors.h>
#include <hven/detail/model/problem_access.h>
#include <hven/detail/sqp/sqp_solver_impl.h>
#include <hven/model/problem.h>
#include <hven/sqp/sqp_solver_types.h>

#include "sqp/support/quadratic_models.h"

#if defined(HVEN_HAS_QP_KERNEL)

namespace {

using namespace hven;
using namespace hven::detail;
using hven::test_support::BowlWithADistantBound;
using hven::test_support::FlatStartRow;
using hven::test_support::kInf;
using hven::test_support::QuadraticRows;

SqpOptions options(double radius = 1.0) {
    SqpOptions o;
    o.common.verbosity = Verbosity::kSilent;
    o.common.max_iterations = 200;
    o.trust_region_initial = radius;
    return o;
}

struct Solved : SqpResult {
    MainKernelCounts kernel;
};

Solved solve(const NlpModel &model, const SqpOptions &o = options(), bool walk_behind = false) {
    SqpSolver solver(o);
    SqpSolverAccess::impl(solver).use_active_set_kernel(true, walk_behind);
    Solved r{solver.solve(problem_ref(model), model.start_point()), {}};
    r.kernel = SqpSolverAccess::impl(solver).kernel_counts();
    return r;
}

// The concave row is closed at x = 10 by a relaxed subproblem, with the price 100. It is not active
// there, and the Lagrangian bends down along x only by that price. The point that the next
// subproblem leaves is the zero step, with the price 0.
TEST(KernelLeftEnd, ARowThatIsNotActiveLosesItsPrice) {
    const FlatStartRow model(1e-5, 1e-9, 10.0, 1.01, -5.0, 0.0);
    const Solved r = solve(model);
    EXPECT_EQ(r.status, SolveStatus::kOptimal) << r.message;
    EXPECT_EQ(r.lambda(0), 0.0);
    EXPECT_NEAR(r.f, -12.5, 1e-9);
    EXPECT_EQ(r.counters.rejected_steps, 1);
}

// The same row beside two equality rows of which one is twice the other. The subproblems have one
// of them, and the multipliers that are taken are those of both.
TEST(KernelLeftEnd, TheMultipliersOfRowsLeftOutComeBack) {
    const Solved r = solve(hven::test_support::flat_start_beside_a_row_twice());
    ASSERT_EQ(r.equality_basis.split_dropped_rows.size(), 1U) << "the premise";
    EXPECT_EQ(r.status, SolveStatus::kOptimal) << r.message;
    EXPECT_EQ(r.counters.rejected_steps, 1);
    ASSERT_EQ(r.lambda.size(), 3);
    EXPECT_NEAR(r.lambda(0) + 2.0 * r.lambda(1), 0.5, 1e-9);
    EXPECT_EQ(r.lambda(2), 0.0);
}

// From x0 = -1, x1 = -2, with x2 just short of -2.5: the bound on x0 and the equality row can each
// hold the same gradient, and the price of the other row, which bends the Lagrangian down along x1,
// is large with either. The multipliers change from one holder to the other while x stays, and a
// step is taken only once the region is small.
QuadraticRows two_holders() {
    Mat h(3, 3);
    h << 1.0, 0.0, -1.0, 0.0, 0.0, 0.0, -1.0, 0.0, 2.0;
    Mat q = Mat::Zero(3, 3);
    q(1, 1) = q(2, 2) = -1e-5;
    QuadraticRows model(
        h, Vec{{1.0, 0.0, 2.0}}, Vec{{-1.0, -2.0, -2.5017}},
        {{Mat::Zero(3, 3), Vec{{-2e-5, 0.0, 1e-5}}, 5e-6}, {q, Vec{{0.0, -2e-5, 0.0}}, 1.125e-5}},
        1);
    model.lo.head(2) << -1.0, -2.0;
    model.up.head(2) << 2.0, 2.0;
    return model;
}

TEST(KernelLeftEnd, MoreThanOnceAtOnePoint) {
    const Solved r = solve(two_holders());
    EXPECT_EQ(r.status, SolveStatus::kOptimal) << r.message;
    EXPECT_NEAR(r.f, -1.975, 1e-6);
    EXPECT_EQ(r.counters.rejected_steps, 6);
}

// The solve is stopped right after such a step: what it returns are the multipliers that it took,
// with the residuals of these and not of the ones before.
TEST(KernelLeftEnd, AStopRightAfterReturnsThemMeasured) {
    const QuadraticRows model = two_holders();
    std::vector<Vec> lambda;
    std::vector<Vec> x;
    for (const Index limit : {2, 3}) {
        SqpOptions o = options();
        o.common.max_iterations = limit;
        const Solved r = solve(model, o);
        ASSERT_EQ(r.status, SolveStatus::kIterationLimit) << r.message;
        ASSERT_EQ(r.history.back().sqp->verdict, StepVerdict::kReject) << "the premise";
        const Vec gradient = model.eval_grad(r.x) +
                             model.eval_jac_e(r.x).transpose() * r.lambda.head(1) +
                             model.eval_jac_i(r.x).transpose() * r.lambda.tail(1) - r.z;
        EXPECT_NEAR(r.stationarity, gradient.lpNorm<Eigen::Infinity>(), 1e-12);
        lambda.push_back(r.lambda);
        x.push_back(r.x);
    }
    EXPECT_EQ(x[0], x[1]);
    EXPECT_GT(std::abs(lambda[0](0) - lambda[1](0)), 1e3);
    EXPECT_GT(std::abs(lambda[0](1) - lambda[1](1)), 1e3);
}

// min |x| + |y|  s.t.  2 y^2 + y <= 1/10, 0 <= x <= 1, |y| <= 1 from its minimizer 0, with the
// derivatives of another function: the gradient promises a fall along y and the Hessian one along
// x. No step is ever better, and every subproblem leaves a point with a multiplier of its own.
struct NoStepIsBetter final : NlpModel {
    Vec lo = Vec{{0.0, -1.0}}, up = Vec::Ones(2);
    Index n() const override { return 2; }
    Index me() const override { return 0; }
    Index mi() const override { return 1; }
    double eval_f(const Vec &x) const override { return x.lpNorm<1>(); }
    Vec eval_grad(const Vec &) const override { return Vec{{0.0, -1.0}}; }
    Vec eval_ce(const Vec &) const override { return Vec(0); }
    Vec eval_ci(const Vec &x) const override {
        return Vec::Constant(1, 2.0 * x(1) * x(1) + x(1) - 0.1);
    }
    SpMatRM eval_jac_e(const Vec &) const override { return SpMatRM(0, 2); }
    SpMatRM eval_jac_i(const Vec &x) const override {
        SpMatRM j(1, 2);
        j.insert(0, 1) = 4.0 * x(1) + 1.0;
        j.makeCompressed();
        return j;
    }
    SpMatRM eval_hess(const Vec &, double sigma, const Vec &, const Vec &li) const override {
        SpMatRM h(2, 2);
        h.insert(0, 0) = -sigma;
        h.insert(1, 1) = sigma + 4.0 * li(0);
        h.makeCompressed();
        return h;
    }
    const Vec &lower() const override { return lo; }
    const Vec &upper() const override { return up; }
    Vec start_point() const override { return Vec::Zero(2); }
};

// The next subproblem starts from the labels of that point, also where no other had been solved.
TEST(KernelLeftEnd, TheNextSubproblemStartsFromThere) {
    SqpOptions o = options(1.0);
    o.common.max_iterations = 1;
    const Index first = solve(NoStepIsBetter(), o).kernel.iterations;
    o.common.max_iterations = 2;
    const Solved r = solve(NoStepIsBetter(), o);
    ASSERT_EQ(r.counters.rejected_steps, 2);
    EXPECT_LT(r.kernel.iterations - first, first);
}

// What ends such a run is the region alone: halved at each use, it reaches trust_region_min after
// log2(1 / 1e-3) = 9 of them. The tenth rejection asks for a restoration instead.
TEST(KernelLeftEnd, TheRegionEndsTheRun) {
    SqpOptions o = options(1.0);
    o.trust_region_min = 1e-3;
    const Solved r = solve(NoStepIsBetter(), o);
    ASSERT_GE(r.history.size(), 11U);
    for (std::size_t k = 1; k <= 9; ++k) {
        SCOPED_TRACE(k);
        EXPECT_EQ(r.history[k].sqp->verdict, StepVerdict::kReject);
        EXPECT_EQ(r.history[k].sqp->trust_radius, std::ldexp(1.0, -static_cast<int>(k)));
    }
    EXPECT_GE(r.counters.restoration_entries, 1);
    // Each subproblem went down from a point it left: it is asked with that point's labels.
    EXPECT_GE(r.kernel.descents_released, 10);
    EXPECT_NE(r.status, SolveStatus::kOptimal);
}

// min -x^2/2 + c x^4 + 3 y with the row y = 0, from its saddle point 0. The point that is left has
// the multiplier -3, with which 0 passes the test of the first order. `lies`: the objective is
// |x| + 3 y, with the derivatives that -x^2/2 + 3 y has at 0; so 0 is the minimizer, and no step
// is ever better. `wall`: where |x| is above it the gradient is not finite. `on_priced`: runs
// before the Hessian is formed with that multiplier, and may throw; where it returns false an entry
// is not finite. `on_trial`: runs before the objective is evaluated away from 0.
struct Saddle : NlpModel {
    double c = 1.0;
    bool lies = false;
    double wall = kInf;
    std::function<bool()> on_priced;
    std::function<void()> on_trial;
    Vec free_lo = Vec::Constant(2, -kInf), free_up = Vec::Constant(2, kInf);
    Index n() const override { return 2; }
    Index me() const override { return 1; }
    Index mi() const override { return 0; }
    double eval_f(const Vec &x) const override {
        const double s = x(0) * x(0);
        if (on_trial && s > 0.0) {
            on_trial();
        }
        return (lies ? std::abs(x(0)) : s * (c * s - 0.5)) + 3.0 * x(1);
    }
    Vec eval_grad(const Vec &x) const override {
        return Vec{{std::abs(x(0)) > wall ? std::numeric_limits<double>::quiet_NaN()
                                          : x(0) * (lies ? -1.0 : 4.0 * c * x(0) * x(0) - 1.0),
                    3.0}};
    }
    Vec eval_ce(const Vec &x) const override { return Vec::Constant(1, x(1)); }
    Vec eval_ci(const Vec &) const override { return Vec(0); }
    SpMatRM eval_jac_e(const Vec &) const override {
        SpMatRM j(1, 2);
        j.insert(0, 1) = 1.0;
        j.makeCompressed();
        return j;
    }
    SpMatRM eval_jac_i(const Vec &) const override { return SpMatRM(0, 2); }
    SpMatRM eval_hess(const Vec &x, double sigma, const Vec &le, const Vec &) const override {
        const bool finite = le(0) == 0.0 || !on_priced || on_priced();
        SpMatRM h(2, 2);
        h.insert(0, 0) = !finite ? std::numeric_limits<double>::quiet_NaN()
                         : lies  ? -sigma
                                 : sigma * (12.0 * c * x(0) * x(0) - 1.0);
        h.makeCompressed();
        return h;
    }
    const Vec &lower() const override { return free_lo; }
    const Vec &upper() const override { return free_up; }
    Vec start_point() const override { return Vec::Zero(2); }
};
// The kernel answers every subproblem here, so the walk behind it does nothing.
Solved solve_with_walk_behind(const NlpModel &model, const SqpOptions &o = options(),
                              const SolveBudget &budget = {},
                              const IterationCallback &callback = {}) {
    SqpSolver solver(o);
    SqpSolverAccess::impl(solver).use_active_set_kernel(true, /*walk_behind=*/true);
    if (callback) {
        solver.set_iteration_callback(callback);
    }
    return Solved{solver.solve(problem_ref(model), model.start_point(), budget), {}};
}
constexpr const char *kNoStep = "no step along it was accepted, so the point may be no local";
bool says(const Solved &r, const char *what) { return r.message.find(what) != std::string::npos; }

// The test of the first order passes at 0 with the new multiplier, and the way down is still there:
// the subproblem is asked before the solve ends. With c = 1 the first smaller region has a lower
// point. With c = 10 it takes three, and the later subproblems start on the way down, so that they
// leave no point.
TEST(KernelLeftEnd, AWayDownIsAskedForBeforeTheSolveEnds) {
    for (const double c : {1.0, 10.0}) {
        SCOPED_TRACE(c);
        Saddle model;
        model.c = c;
        for (const bool walk_behind : {false, true}) {
            const Solved r = solve(model, options(), walk_behind);
            EXPECT_EQ(r.status, SolveStatus::kOptimal) << r.message;
            EXPECT_NEAR(r.f, -1.0 / (16.0 * c), 1e-10);
            // On the kernel alone the check at the end asks, and it begins at the first radius
            // again.
            EXPECT_EQ(r.counters.rejected_steps, (c == 1.0 ? 1 : 3) + (walk_behind ? 0 : 1));
            EXPECT_FALSE(says(r, "negative curvature")) << r.message;
        }
    }
}

// The step is accepted, and the first-order test passes where it ends. The way down was at the
// point before: nothing is asked here.
TEST(KernelLeftEnd, TheWayDownStaysWithItsPoint) {
    const Solved r = solve_with_walk_behind(Saddle());
    EXPECT_EQ(r.status, SolveStatus::kOptimal) << r.message;
    EXPECT_NEAR(std::abs(r.x(0)), 0.5, 1e-12);
    EXPECT_EQ(r.counters.major_iters, 2);
    EXPECT_EQ(r.counters.diagnostics.eval_hess_calls, 2); // at 0, with two multipliers
}

// The point of an accepted step has no finite gradient, and the solve goes back to 0. There the
// test passes again, and the way down is still known: a smaller region is asked, and has a lower
// point.
TEST(KernelLeftEnd, AStepThatIsTakenBackLeavesTheWayDown) {
    Saddle model;
    model.c = 6.25;
    model.wall = 0.22;
    const Solved r = solve_with_walk_behind(model);
    EXPECT_GE(r.counters.nonfinite_step_rollbacks, 1) << "the premise";
    EXPECT_EQ(r.status, SolveStatus::kOptimal) << r.message;
    EXPECT_NEAR(r.f, -0.01, 1e-10);
}

// No region has a better point: the solve ends optimal where the region can shrink no further,
// with the multiplier that passed, and the message tells of the way down. So it does at any limit
// on the way there, and at a stop. The question costs a Hessian with that multiplier: where a limit
// is reached or a stop is pending it is not asked, and there is only the Hessian of the start.
TEST(KernelLeftEnd, WithoutABetterPointTheEndStandsAndIsSaid) {
    Saddle model;
    model.lies = true;
    const auto check = [](const Solved &r, Index rejected) {
        EXPECT_EQ(r.status, SolveStatus::kOptimal) << r.message;
        EXPECT_EQ(r.stop_reason, StopReason::kNone);
        EXPECT_TRUE(r.x.isZero(0.0));
        EXPECT_NEAR(r.lambda(0), -3.0, 1e-12);
        EXPECT_LE(r.stationarity, 1e-12);
        EXPECT_EQ(r.counters.rejected_steps, rejected);
        EXPECT_EQ(r.counters.restoration_entries, 0);
        EXPECT_EQ(r.counters.diagnostics.eval_hess_calls, rejected == 1 ? 1 : 2);
        EXPECT_TRUE(says(r, kNoStep)) << r.message;
    };
    SqpOptions o = options(1.0);
    o.trust_region_min = 1e-3;
    const Solved whole = solve_with_walk_behind(model, o);
    check(whole, 9); // from 1 to 1/256; the region 1/512 can shrink no further and is not asked
    for (std::size_t k = 1; k < whole.history.size(); ++k) {
        EXPECT_EQ(whole.history[k].sqp->trust_radius, std::ldexp(1.0, -static_cast<int>(k)));
    }
    for (const Index limit : {1, 2, 5}) {
        SCOPED_TRACE(limit);
        o.common.max_iterations = limit;
        check(solve_with_walk_behind(model, o), limit);
    }
    o.common.max_iterations = 200;
    o.common.max_factorizations = 1;
    check(solve_with_walk_behind(model, o), 1);
    o.common.max_factorizations.reset();
    SolveBudget budget;
    budget.max_minor_iterations = 1;
    check(solve_with_walk_behind(model, o, budget), 1);
    { // the first trial takes longer than the solve may
        SqpOptions in_time = o;
        in_time.common.time_limit_seconds = 1.0;
        Saddle slow = model;
        slow.on_trial = [start = std::chrono::steady_clock::now()] {
            std::this_thread::sleep_until(start + std::chrono::milliseconds(1500));
        };
        check(solve_with_walk_behind(slow, in_time), 1);
    }
    for (const Index at : {1, 4}) {
        for (const bool by_token : {false, true}) {
            SCOPED_TRACE(testing::Message() << at << (by_token ? " by the token" : ""));
            StopSource stop;
            budget = {};
            budget.stop = stop.token();
            Index seen = 0;
            check(solve_with_walk_behind(model, o, budget,
                                         [&](const IterationEvent &) {
                                             if (++seen < at) {
                                                 return CallbackAction::kContinue;
                                             }
                                             if (!by_token) {
                                                 return CallbackAction::kStop;
                                             }
                                             stop.request_stop();
                                             return CallbackAction::kContinue;
                                         }),
                  at);
        }
    }
}

// The stop comes when the question has been answered by a step that would be accepted. The step is
// not made, and 0, which had passed the test, is the answer.
TEST(KernelLeftEnd, AStopBeforeTheStepCostsNoEnd) {
    Index seen = 0;
    const Solved r = solve_with_walk_behind(Saddle(), options(), {}, [&](const IterationEvent &) {
        return ++seen >= 2 ? CallbackAction::kStop : CallbackAction::kContinue;
    });
    ASSERT_EQ(r.history.back().sqp->verdict, StepVerdict::kReject) << "the premise: of the first";
    EXPECT_EQ(r.counters.rejected_steps, 1);
    EXPECT_EQ(r.status, SolveStatus::kOptimal) << r.message;
    EXPECT_EQ(r.stop_reason, StopReason::kNone);
    EXPECT_TRUE(r.x.isZero(0.0));
    EXPECT_TRUE(says(r, kNoStep)) << r.message;
}

// The question costs a Hessian at the new multiplier. If it has none, 0 is still the answer, also
// where the start is 0. Another exception than an EvaluationError is the caller's.
TEST(KernelLeftEnd, WithoutAHessianForTheQuestionTheEndStands) {
    Saddle model;
    for (const bool throws : {true, false}) {
        SCOPED_TRACE(throws);
        model.on_priced = [throws] {
            if (throws) {
                throw EvaluationError("no Hessian here");
            }
            return false;
        };
        const Solved r = solve_with_walk_behind(model);
        EXPECT_EQ(r.status, SolveStatus::kOptimal) << r.message;
        EXPECT_EQ(r.stop_reason, StopReason::kNone);
        EXPECT_TRUE(r.x.isZero(0.0));
        EXPECT_NEAR(r.lambda(0), -3.0, 1e-12);
        EXPECT_EQ(r.counters.diagnostics.eval_hess_calls, 2);
        EXPECT_EQ(r.evaluation_errors.count, throws ? 1 : 0);
        EXPECT_TRUE(says(r, kNoStep)) << r.message;
    }
    model.on_priced = []() -> bool { throw std::logic_error("another one"); };
    EXPECT_THROW((void)solve_with_walk_behind(model), std::logic_error);
}

// The same saddle with -x^2/2 + x^4 replaced by -x^2/2 and the row by y = 1024 x^2. The Hessian
// at 0 bends down along x until the row has its price -3: then 0 is a strict minimizer, the
// subproblem that is asked has no step, and nothing is said of a way down.
TEST(KernelLeftEnd, ASubproblemWithoutAStepEndsTheSolve) {
    Mat bend = Mat::Zero(2, 2), row = Mat::Zero(2, 2);
    bend(0, 0) = -1.0;
    row(0, 0) = -2048.0;
    const QuadraticRows model(bend, Vec{{0.0, 3.0}}, Vec::Zero(2), {{row, Vec{{0.0, 1.0}}, 0.0}},
                              1);
    const Solved r = solve_with_walk_behind(model);
    EXPECT_EQ(r.status, SolveStatus::kOptimal) << r.message;
    EXPECT_TRUE(r.x.isZero(0.0));
    EXPECT_NEAR(r.lambda(0), -3.0, 1e-12);
    EXPECT_EQ(r.counters.rejected_steps, 1);
    EXPECT_EQ(r.counters.steps_accepted, 0);
    EXPECT_EQ(r.counters.major_iters, 2);
    EXPECT_FALSE(says(r, "negative curvature")) << r.message;
}

// Saddle with a third variable w >= 0 that starts 5e-9 above its bound and has the price 1e3 there:
// price times distance alone keeps the start from passing the test, and w is moved onto its bound.
// `turns`: the price turns where x goes, and w leaves the bound.
struct SaddleBesideABound final : Saddle {
    bool turns = false;
    Vec lo3 = Vec{{-kInf, -kInf, 0.0}}, up3 = Vec::Constant(3, kInf);
    double curvature() const { return turns ? 1e9 : 1.0; }
    double price(double x) const { return 1e3 * (turns ? 1.0 - x * x / 0.09 : 1.0); }
    double price_slope(double x) const { return turns ? -2e3 * x / 0.09 : 0.0; }
    Index n() const override { return 3; }
    double eval_f(const Vec &x) const override {
        return Saddle::eval_f(x.head(2)) + x(2) * (price(x(0)) + 0.5 * curvature() * x(2));
    }
    Vec eval_grad(const Vec &x) const override {
        Vec g(3);
        g << Saddle::eval_grad(x.head(2)), price(x(0)) + curvature() * x(2);
        g(0) += price_slope(x(0)) * x(2);
        return g;
    }
    SpMatRM eval_jac_e(const Vec &) const override {
        SpMatRM j(1, 3);
        j.insert(0, 1) = 1.0;
        j.makeCompressed();
        return j;
    }
    SpMatRM eval_jac_i(const Vec &) const override { return SpMatRM(0, 3); }
    SpMatRM eval_hess(const Vec &x, double sigma, const Vec &, const Vec &) const override {
        SpMatRM h(3, 3);
        h.insert(0, 0) =
            sigma * (12.0 * c * x(0) * x(0) - 1.0 + (turns ? -2e3 / 0.09 * x(2) : 0.0));
        h.insert(0, 2) = sigma * price_slope(x(0));
        h.insert(2, 2) = sigma * curvature();
        h.makeCompressed();
        return h;
    }
    const Vec &lower() const override { return lo3; }
    const Vec &upper() const override { return up3; }
    Vec start_point() const override { return Vec{{0.0, 0.0, 5e-9}}; }
};
constexpr const char *kMoved = "moved onto";

// The start passes the test only once w is moved. The way down is known by then and is asked for;
// the note on the move is about 0, not about the point where the solve ends. Where the step is not
// taken, 0 is returned with it.
TEST(KernelLeftEnd, TheNoteOfAMoveBelongsToItsPoint) {
    for (const bool turns : {false, true}) {
        SCOPED_TRACE(turns);
        SaddleBesideABound model;
        model.turns = turns;
        const Solved r = solve_with_walk_behind(model);
        EXPECT_EQ(r.status, SolveStatus::kOptimal) << r.message;
        EXPECT_LE(r.f, -0.0625 + 1e-10);
        EXPECT_EQ(r.x(2) > 1e-7, turns);
        EXPECT_FALSE(says(r, kMoved)) << r.message;
    }
    Index seen = 0;
    const Solved stopped =
        solve_with_walk_behind(SaddleBesideABound(), options(), {}, [&](const IterationEvent &) {
            return ++seen >= 2 ? CallbackAction::kStop : CallbackAction::kContinue;
        });
    EXPECT_EQ(stopped.status, SolveStatus::kOptimal) << stopped.message;
    EXPECT_TRUE(stopped.x.isZero(0.0));
    EXPECT_TRUE(says(stopped, kMoved)) << stopped.message;
    // A step that is taken back leaves the note with 0.
    SaddleBesideABound taken_back;
    taken_back.wall = 0.0;
    SqpOptions o = options();
    o.common.max_iterations = 3;
    const Solved back = solve_with_walk_behind(taken_back, o);
    EXPECT_GE(back.counters.nonfinite_step_rollbacks, 1);
    EXPECT_EQ(back.status, SolveStatus::kOptimal) << back.message;
    EXPECT_TRUE(back.x.isZero(0.0));
    EXPECT_TRUE(says(back, kMoved)) << back.message;
    EXPECT_TRUE(says(back, kNoStep)) << back.message;
}

// The start does not pass with the price 4, with which the Lagrangian falls along x. The step is
// rejected, 0 passes with the price 0 of the point that was left, and no evaluation at 0 comes
// after the one at the trial: the row values of the result are still the problem's own, whether the
// end is asked once more, is at a limit, or is at a stop after a step that would be accepted.
TEST(KernelLeftEnd, AnEndAfterARejectedStepHasTheProblemsOwnRowValues) {
    enum { kAsked, kLimit, kStop };
    for (const bool walk_behind : {false, true}) {
        for (const int how : {kAsked, kLimit, kStop}) {
            SCOPED_TRACE(testing::Message() << walk_behind << " " << how);
            const auto nlp = std::make_shared<BowlWithADistantBound>();
            nlp->saddle = how == kStop;
            Problem problem(nlp);
            SqpSolver solver(options());
            SqpSolverAccess::impl(solver).use_active_set_kernel(true, walk_behind);
            Index seen = 0;
            solver.set_iteration_callback([&](const IterationEvent &) {
                return ++seen >= 2 && how == kStop ? CallbackAction::kStop
                                                   : CallbackAction::kContinue;
            });
            SolveBudget budget;
            budget.max_iterations = how == kLimit ? 1 : 100;
            const Vec x = Vec::Zero(2);
            const SqpResult r = solver.solve(
                problem, x, WarmStart::seed(problem, x, Vec::Constant(1, -4.0), Vec::Zero(2)),
                budget);
            EXPECT_EQ(r.status, SolveStatus::kOptimal) << r.message;
            ASSERT_GE(r.counters.rejected_steps, 1);
            if (how != kAsked) {
                ASSERT_NE(nlp->last_x, 0.0) << "the premise";
            }
            EXPECT_TRUE(r.x.isZero(0.0));
            ASSERT_EQ(r.g.size(), 1);
            EXPECT_EQ(r.g[0], 0x1p-21);
        }
    }
}

// (x^2 + y^2)/2 + 10 t with t >= 0, 0 <= x^2 - 25000 t + c <= 1e19 and 1 <= x^2 + 2 <= 1e19, where
// the first row is 2^-24 at x = 0, t = 2^-28.
struct BowlBesideABound final : Nlp {
    static constexpr double kT = 0x1p-28;
    mutable Vec last; // the point of the last row evaluation
    mutable int moved = 0;
    NlpDimensions dimensions() const override { return {3, 2, 3, 2}; }
    void bounds(VecRef xl, VecRef xu, VecRef gl, VecRef gu) const override {
        xl << -kInf, -kInf, 0.0;
        xu.setConstant(kInf);
        gl << 0.0, 1.0;
        gu.setConstant(1e19);
    }
    double eval_f(ConstVecRef x) const override {
        return 0.5 * (x[0] * x[0] + x[1] * x[1]) + 10.0 * x[2];
    }
    void eval_grad_f(ConstVecRef x, VecRef out) const override { out << x[0], x[1], 10.0; }
    void eval_g(ConstVecRef x, VecRef out) const override {
        out << x[0] * x[0] - 25000.0 * (x[2] - kT) + 0x1p-24, x[0] * x[0] + 2.0;
        last = x;
        moved += x[0] == 0.0 && x[2] == 0.0 ? 1 : 0;
    }
    void jacobian_structure(IndexVecRef r, IndexVecRef c) const override {
        r << 0, 0, 1;
        c << 0, 2, 0;
    }
    void eval_jacobian(ConstVecRef x, VecRef out) const override {
        out << 2.0 * x[0], -25000.0, 2.0 * x[0];
    }
    void hessian_structure(IndexVecRef r, IndexVecRef c) const override {
        r << 0, 1;
        c << 0, 1;
    }
    void eval_hessian(ConstVecRef, double s, ConstVecRef l, VecRef out) const override {
        out << s + 2.0 * (l[0] + l[1]), s;
    }
    std::string name() const override { return "BowlBesideABound"; }
};

// The same where a step was accepted and is taken back, since its point has no Hessian: with the
// iterate its own evaluation comes back.
TEST(KernelLeftEnd, AStepThatIsTakenBackLeavesTheRowValues) {
    for (const bool walk_behind : {false, true}) {
        SCOPED_TRACE(walk_behind);
        const auto nlp = std::make_shared<BowlWithADistantBound>();
        nlp->saddle = nlp->only_at_zero = true;
        Problem problem(nlp);
        SqpOptions o = options(0.75);
        o.trust_region_min = 1e-3; // a step near the tolerance would pass itself
        SqpSolver solver(o);
        SqpSolverAccess::impl(solver).use_active_set_kernel(true, walk_behind);
        const Vec x = Vec::Zero(2);
        const SqpResult r = solver.solve(
            problem, x, WarmStart::seed(problem, x, Vec::Constant(1, -4.0), Vec::Zero(2)));
        EXPECT_EQ(r.status, SolveStatus::kOptimal) << r.message;
        ASSERT_GE(r.counters.nonfinite_step_rollbacks, 1) << "the premise";
        ASSERT_NE(nlp->last_x, 0.0) << "the premise";
        EXPECT_TRUE(r.x.isZero(0.0));
        ASSERT_EQ(r.g.size(), 1);
        EXPECT_EQ(r.g[0], 0x1p-21);
    }
}

// The same where another point than a trial was evaluated first. With the price 4 of the start only
// the bound's price times distance keeps it from passing; t is moved onto its bound, and that point
// is dropped, because the row has slack there. Then the step along x is rejected, and at the limit
// the start passes with the price 0. Formed from g(x) - 1e19 the second row would be 0, below its
// bound 1.
TEST(KernelLeftEnd, ADroppedMoveLeavesTheRowValues) {
    const auto nlp = std::make_shared<BowlBesideABound>();
    Problem problem(nlp);
    SqpSolver solver(options());
    SqpSolverAccess::impl(solver).use_active_set_kernel(true, false);
    const Vec x = Vec{{0.0, 0.0, BowlBesideABound::kT}};
    SolveBudget budget;
    budget.max_iterations = 1;
    const SqpResult r = solver.solve(
        problem, x, WarmStart::seed(problem, x, Vec{{-4.0, 0.0}}, Vec{{0.0, 0.0, 100010.0}}),
        budget);
    EXPECT_EQ(r.status, SolveStatus::kOptimal) << r.message;
    ASSERT_GE(nlp->moved, 1) << "the premise";
    ASSERT_EQ(r.counters.rejected_steps, 1) << "the premise";
    ASSERT_NE(nlp->last[0], 0.0) << "the premise";
    EXPECT_EQ(r.x, x);
    ASSERT_EQ(r.g.size(), 2);
    EXPECT_EQ(r.g[0], 0x1p-24);
    EXPECT_EQ(r.g[1], 2.0);
}

} // namespace

#endif // HVEN_HAS_QP_KERNEL

// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

/// The two radius rules of solves on the active-set kernel alone: a step accepted for feasibility
/// with the radius active can widen it (feasibility_step_widens), and the main loop goes on after a
/// restoration with the phase's radius (resumed_radius). The walk, and the kernel with the walk
/// behind it, have neither.

#include <algorithm>
#include <limits>
#include <utility>
#include <vector>

#include <gtest/gtest.h>

#include <hven/detail/model/problem_access.h>
#include <hven/detail/sqp/globalization/trust_region.h>
#include <hven/detail/sqp/sqp_solver_impl.h>
#include <hven/sqp/sqp_solver_types.h>

#include "sqp/support/quadratic_models.h"
#include "support/sqp_walk.h"

namespace {

using hven::test_support::with_sqp_walk;

using namespace hven;
using namespace hven::detail;

using hven::test_support::FlatStartRow;
using hven::test_support::kInf;
using hven::test_support::QuadraticRows;

TEST(KernelRadius, AnOpenStepNeedsItsShareOfThePromisedFall) {
    // Promised: from 1 to 0. A closed step needs none.
    EXPECT_TRUE(feasibility_step_widens(true, 1.0, 0.0, 0.25));
    EXPECT_FALSE(feasibility_step_widens(true, 1.0, 0.0, 0.26));
    EXPECT_TRUE(feasibility_step_widens(false, 1.0, 0.0, 0.99));
}

TEST(KernelRadius, AnOpenStepWithNoPromisedFallKeepsTheRadius) {
    // The violation rose, and the linearization said it would: the two falls have one sign.
    EXPECT_FALSE(feasibility_step_widens(true, 1.0, 1.5, 2.0));
    EXPECT_FALSE(feasibility_step_widens(true, 1.0, 1.0, 0.5));
}

TEST(KernelRadius, TheResumedRadiusKeepsItsBounds) {
    EXPECT_EQ(resumed_radius(3.0, 1e-10, 10.0), 3.0);
    EXPECT_EQ(resumed_radius(1e-7, 1e-10, 10.0), kResumedRadiusFloor);
    EXPECT_EQ(resumed_radius(1e-7, 1e-2, 10.0), 1e-2);
    EXPECT_EQ(resumed_radius(30.0, 1e-10, 10.0), 10.0);
    // The caller's trust_region_max is below the floor: the maximum holds.
    EXPECT_EQ(resumed_radius(1e-7, 1e-10, 1e-5), 1e-5);
}

#if defined(HVEN_HAS_QP_KERNEL)

/// 10 - x + 0.75 x^2 <= 0 from x = 0, no objective: a unit step promises a fall of 1 and the row
/// falls by 0.25.
struct ConvexRow final : NlpModel {
    Vec lo = Vec::Constant(1, -kInf), up = Vec::Constant(1, kInf);
    Index n() const override { return 1; }
    Index me() const override { return 0; }
    Index mi() const override { return 1; }
    double eval_f(const Vec &) const override { return 0.0; }
    Vec eval_grad(const Vec &) const override { return Vec::Zero(1); }
    Vec eval_ce(const Vec &) const override { return Vec(0); }
    Vec eval_ci(const Vec &x) const override {
        return Vec::Constant(1, 10.0 - x(0) + 0.75 * x(0) * x(0));
    }
    SpMatRM eval_jac_e(const Vec &) const override { return SpMatRM(0, 1); }
    SpMatRM eval_jac_i(const Vec &x) const override {
        SpMatRM j(1, 1);
        j.insert(0, 0) = -1.0 + 1.5 * x(0);
        j.makeCompressed();
        return j;
    }
    SpMatRM eval_hess(const Vec &, double, const Vec &, const Vec &li) const override {
        SpMatRM h(1, 1);
        h.insert(0, 0) = 1.5 * li(0);
        h.makeCompressed();
        return h;
    }
    const Vec &lower() const override { return lo; }
    const Vec &upper() const override { return up; }
    Vec start_point() const override { return Vec::Zero(1); }
};

Mat matrix(double a, double b, double c) {
    Mat m(2, 2);
    m << a, b, b, c;
    return m;
}

enum class Engine { kWalk, kKernel };

SqpResult solve(const NlpModel &model, Engine engine, double radius = 1.0,
                double subproblem_radius = kInf) {
    SqpOptions opts;
    opts.common.verbosity = Verbosity::kSilent;
    opts.common.max_iterations = 200;
    opts.trust_region_initial = radius;
    opts.qp.trust_region_radius = subproblem_radius;
    SqpSolver solver(engine != Engine::kWalk ? opts : with_sqp_walk(opts));
    if (engine != Engine::kWalk) {
        SqpSolverAccess::impl(solver).use_active_set_kernel(true);
    }
    return solver.solve(problem_ref(model), model.start_point());
}

/// A solve of the kernel alone, with the feasibility steps, the widest and the last radius of its
/// phases.
struct Followed {
    SqpResult result;
    int feasibility_steps = 0;
    double widest = 0.0;
    double last = 0.0;
};
Followed follow(const NlpModel &model, double radius = 1.0) {
    SqpOptions opts;
    opts.common.verbosity = Verbosity::kSilent;
    opts.common.max_iterations = 200;
    opts.trust_region_initial = radius;
    SqpSolver solver(opts);
    SqpSolverAccess::impl(solver).use_active_set_kernel(true);
    Followed out;
    solver.set_iteration_callback(
        [&out](const IterationEvent &e) {
            if (e.sqp->depth > 0) {
                out.feasibility_steps +=
                    e.sqp->verdict == StepVerdict::kAcceptFeasibilityStep ? 1 : 0;
                out.widest = std::max(out.widest, e.sqp->trust_radius);
                out.last = e.sqp->trust_radius;
            }
            return CallbackAction::kContinue;
        },
        kDefaultIterationPayload, CallbackScope::kIncludeRestoration);
    out.result = solver.solve(problem_ref(model), model.start_point());
    return out;
}

/// The radius at the point of history row @p row.
double radius_at(const SqpResult &result, std::size_t row) {
    return result.history.at(row).sqp->trust_radius;
}

TEST(KernelRadius, AnOpenStepThatReachesItsShareWidensOnTheKernelOnly) {
    const FlatStartRow model(1e-4, 0.0, 3.0, 1.01, 0.0, 1.0);
    const SqpResult kernel = solve(model, Engine::kKernel);
    ASSERT_GT(kernel.history.at(1).sqp->violation_l1, 0.0) << "the premise: the step is open";
    EXPECT_EQ(radius_at(kernel, 1), 2.0);
    EXPECT_EQ(radius_at(solve(model, Engine::kWalk), 1), 1.0);
}

TEST(KernelRadius, AnOpenStepBelowItsShareKeepsTheRadius) {
    const ConvexRow model;
    const SqpResult kernel = solve(model, Engine::kKernel);
    ASSERT_NEAR(kernel.history.at(1).sqp->violation_l1, 9.75, 1e-9)
        << "the premise: a quarter of the fall";
    EXPECT_EQ(radius_at(kernel, 1), 1.0);
}

TEST(KernelRadius, AnOpenStepIsReadOverEveryRow) {
    // 2 x = 0, -x = 3 and 1.8 x = 18 from 6. The subproblem keeps one of the dependent rows. Its
    // step to 5.5 approaches all three together, from 28.2 to 27.6, as their linearization says:
    // the share of the fall that was promised over all rows is reached, and the radius doubles.
    const QuadraticRows model(Mat::Zero(1, 1), Vec{{0.0}}, Vec{{6.0}},
                              {{Mat::Zero(1, 1), Vec{{2.0}}, 0.0},
                               {Mat::Zero(1, 1), Vec{{-1.0}}, -3.0},
                               {Mat::Zero(1, 1), Vec{{1.8}}, -18.0}},
                              3);
    const SqpResult kernel = solve(model, Engine::kKernel, 0.5);
    ASSERT_EQ(kernel.history.at(1).sqp->verdict, StepVerdict::kAcceptFeasibilityStep);
    ASSERT_NEAR(kernel.history.at(1).sqp->violation_l1, 27.6, 1e-9) << "the premise";
    EXPECT_EQ(radius_at(kernel, 1), 1.0);
}

TEST(KernelRadius, ARadiusWithoutAValueStaysSo) {
    // The step is held by the subproblem's own radius. Doubled and cut to trust_region_max, an
    // infinite radius would become a finite one.
    const FlatStartRow model(1e-4, 0.0, 3.0, 1.01, 0.0, 1.0);
    const SqpResult kernel = solve(model, Engine::kKernel, kInf, 1.0);
    ASSERT_EQ(kernel.history.at(1).sqp->verdict, StepVerdict::kAcceptFeasibilityStep);
    ASSERT_EQ(kernel.history.at(1).sqp->trust_region_binding, true);
    EXPECT_EQ(radius_at(kernel, 1), kInf);
}

TEST(KernelRadius, AStepInsideTheRadiusKeepsIt) {
    // x = 2.5 from 2.25: one step of 0.25, and x^2 - 4 x rises on it.
    const QuadraticRows model(Mat::Constant(1, 1, 2.0), Vec{{-4.0}}, Vec{{2.25}},
                              {{Mat::Zero(1, 1), Vec{{1.0}}, -2.5}}, 1);
    const SqpResult kernel = solve(model, Engine::kKernel);
    ASSERT_EQ(kernel.history.at(1).sqp->verdict, StepVerdict::kAcceptFeasibilityStep);
    EXPECT_EQ(radius_at(kernel, 1), 1.0);
}

TEST(KernelRadius, AStepForTheObjectiveAsksForItsShareOfTheObjective) {
    // -x + 0.3 x^3 from 0: a unit step promises a fall of 1 and f falls by 0.7.
    QuadraticRows model(Mat::Zero(1, 1), Vec{{-1.0}}, Vec{{0.0}}, {}, 0);
    model.cubic = 0.3;
    const SqpResult kernel = solve(model, Engine::kKernel);
    ASSERT_EQ(kernel.history.at(1).sqp->verdict, StepVerdict::kAcceptObjectiveStep);
    EXPECT_EQ(radius_at(kernel, 1), 1.0);
}

// A step accepted for feasibility on the radius widens it without the ratio
// (feasibility_step_widens), but not a corrected one, whose first promise is not the step taken.
TEST(KernelRadius, ACorrectedStepOfTheMainLoopDoesNotWidenByThatRule) {
    const QuadraticRows model(matrix(1.0, -0.5, 1.0), Vec{{0.0, -0.5}}, Vec{{1.5, -0.5}},
                              {{matrix(-1.0, 0.0, 0.5), Vec{{-1.0, 1.5}}, -2.0},
                               {Mat::Zero(2, 2), Vec{{-1.0, 1.0}}, 2.5}},
                              1);
    const SqpResult kernel = solve(model, Engine::kKernel);
    int seen = 0;
    for (std::size_t row = 1; row < kernel.history.size(); ++row) {
        const IterationRecord &r = kernel.history[row];
        if (r.soc == std::optional<bool>(true) &&
            r.sqp->verdict == StepVerdict::kAcceptFeasibilityStep &&
            r.sqp->trust_region_binding == std::optional<bool>(true)) {
            SCOPED_TRACE(row);
            ++seen;
            EXPECT_EQ(radius_at(kernel, row), radius_at(kernel, row - 1));
        }
    }
    EXPECT_GE(seen, 1) << "no corrected feasibility step on the radius";
}

TEST(KernelRadius, APhaseOfAKernelSolveHasNoFeasibilityStepAndHandsItsRadiusBack) {
    // From (-3, -3), outside its box, the main loop has no step. A phase of the kernel is judged by
    // the violation and has no feasibility step (restoration.h): its radius grows by the ratio of
    // the fall to the promise alone, here to 4 and back to 1, and the main loop resumes with that.
    QuadraticRows model(matrix(6.0, 0.0, 3.0), Vec{{-2.0, 6.0}}, Vec{{-3.0, -3.0}},
                        {{matrix(0.0, 0.0, 2.0), Vec{{-4.0, 2.0}}, 0.0},
                         {Mat::Zero(2, 2), Vec{{-1.0, 1.0}}, 0.0},
                         {Mat::Zero(2, 2), Vec{{0.0, -3.0}}, 5.0},
                         {matrix(2.0, 0.0, 2.0), Vec{{0.0, 2.0}}, -16.25}},
                        2);
    model.lo(0) = 1.0;
    model.up(1) = 4.0;
    const Followed kernel = follow(model);
    EXPECT_EQ(kernel.result.status, SolveStatus::kOptimal);
    ASSERT_EQ(kernel.result.history.at(1).sqp->verdict, StepVerdict::kRestore);
    EXPECT_EQ(kernel.feasibility_steps, 0);
    EXPECT_EQ(kernel.widest, 4.0);
    EXPECT_EQ(radius_at(kernel.result, 1), 1.0);
}

TEST(KernelRadius, APhaseWithACorrectedStepHasNoFeasibilityStepEither) {
    // The phase takes a second-order correction. Under the funnel it would have feasibility steps
    // here; judged by the violation it has none, and the main loop resumes with its last radius.
    const QuadraticRows model(matrix(1.0, 0.0, 1.0), Vec{{-0.5, -0.5}}, Vec{{1.5, 2.0}},
                              {{matrix(-2.0, 0.0, -1.0), Vec{{-1.0, -0.5}}, 0.0},
                               {matrix(0.0, 0.0, -1.5), Vec{{0.0, 1.0}}, 2.5}},
                              1);
    const Followed kernel = follow(model);
    EXPECT_EQ(kernel.result.status, SolveStatus::kOptimal);
    ASSERT_EQ(kernel.result.counters.restoration_entries, 1) << "the premise";
    std::size_t restored = 0;
    Index corrected_outside = 0;
    for (std::size_t row = 0; row < kernel.result.history.size(); ++row) {
        const IterationRecord &r = kernel.result.history[row];
        corrected_outside += r.soc == std::optional<bool>(true) ? 1 : 0;
        if (r.sqp->verdict == StepVerdict::kRestore) {
            restored = row;
        }
    }
    ASSERT_GT(restored, 0u) << "the premise";
    ASSERT_GT(kernel.result.counters.diagnostics.soc_applied, corrected_outside)
        << "the premise: a corrected step inside the phase";
    EXPECT_EQ(kernel.feasibility_steps, 0);
    EXPECT_EQ(radius_at(kernel.result, restored), kernel.last);
    EXPECT_NE(radius_at(kernel.result, restored - 1), kernel.last) << "the main loop's own";
}

TEST(KernelRadius, TheRadiusHandedBackIsThatOfThePhasesLastSolve) {
    // x^2 = 9 and x^2 >= 5 from the maximum x = 0 of its violation: the phase ends there at once,
    // the second-order check finds the way down, and a second solve of the phase goes to |x| = 3.
    const QuadraticRows model(Mat::Constant(1, 1, 4.0), Vec{{0.0}}, Vec{{0.0}},
                              {{Mat::Constant(1, 1, 1.0), Vec{{0.0}}, -4.5},
                               {Mat::Constant(1, 1, -1.0), Vec{{0.0}}, 2.5}},
                              1);
    const SqpResult kernel = solve(model, Engine::kKernel, 10.0);
    EXPECT_EQ(kernel.status, SolveStatus::kOptimal);
    ASSERT_EQ(kernel.history.at(1).sqp->verdict, StepVerdict::kRestore);
    ASSERT_GE(kernel.counters.diagnostics.restoration_second_order_escapes, 1);
    EXPECT_LT(radius_at(kernel, 1), 10.0) << "the first solve of the phase ended with 10";
}

TEST(KernelRadius, TheKernelGoesOnAfterARestorationWithThePhaseRadius) {
    // Feasible only near x = W: the one step of the main loop leads into a restoration.
    const FlatStartRow model(1e-4, 0.0, 3.0, 1.01, 0.0, 0.0);
    const SqpResult kernel = solve(model, Engine::kKernel);
    EXPECT_EQ(kernel.status, SolveStatus::kOptimal);
    EXPECT_EQ(radius_at(kernel, 1), 1.0);
    // The walk restarts at a tenth of the initial radius.
    EXPECT_DOUBLE_EQ(radius_at(solve(model, Engine::kWalk), 1), 0.1);
}

TEST(KernelRadius, ARowThatIsFlatAtTheStartIsSolvedOnTheKernel) {
    // The linearized row has no solution inside the radius for many steps. A radius that stays
    // where it was spends the whole iteration limit.
    const FlatStartRow model(1e-4, 1e-7, 1000.0, 1.01, -5.0, 0.0);
    const SqpResult kernel = solve(model, Engine::kKernel);
    EXPECT_EQ(kernel.status, SolveStatus::kOptimal);
    EXPECT_LT(kernel.history.size(), 30U);
}

#endif // HVEN_HAS_QP_KERNEL

} // namespace

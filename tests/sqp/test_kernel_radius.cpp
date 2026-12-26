// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

/// The two radius rules of solves on the active-set kernel alone: a step accepted for feasibility
/// with the radius active can widen it (feasibility_step_widens), and the main loop goes on after a
/// restoration with the phase's radius (resumed_radius). The walk, and the kernel with the walk
/// behind it, have neither.

#include <limits>
#include <utility>
#include <vector>

#include <gtest/gtest.h>

#include <hven/detail/model/problem_access.h>
#include <hven/detail/sqp/globalization/trust_region.h>
#include <hven/detail/sqp/sqp_solver_impl.h>
#include <hven/sqp/sqp_solver_types.h>

#include "sqp/support/quadratic_models.h"

namespace {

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

enum class Engine { kWalk, kKernel, kKernelAndWalk };

SqpResult solve(const NlpModel &model, Engine engine, double radius = 1.0,
                double subproblem_radius = kInf) {
    SqpOptions opts;
    opts.common.verbosity = Verbosity::kSilent;
    opts.common.max_iterations = 200;
    opts.trust_region_initial = radius;
    opts.qp.trust_region_radius = subproblem_radius;
    SqpSolver solver(opts);
    if (engine != Engine::kWalk) {
        SqpSolverAccess::impl(solver).use_active_set_kernel(true, engine == Engine::kKernelAndWalk);
    }
    return solver.solve(problem_ref(model), model.start_point());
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
    EXPECT_EQ(radius_at(solve(model, Engine::kKernelAndWalk), 1), 1.0);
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

TEST(KernelRadius, TheRestorationPhaseOfAKernelSolveWidensToo) {
    // From (-4, -2), outside its box, the main loop has no step. The phase widens its radius, and
    // the main loop resumes with 1/8; without the widening in the phase it would be 1/16.
    QuadraticRows model(matrix(5.0, 0.0, 3.0), Vec{{-1.0, 4.0}}, Vec{{-4.0, -2.0}},
                        {{matrix(0.0, 0.0, 1.0), Vec{{-2.0, 0.0}}, 0.0},
                         {Mat::Zero(2, 2), Vec{{-1.0, 1.0}}, -1.0},
                         {Mat::Zero(2, 2), Vec{{0.0, -3.0}}, 4.0},
                         {matrix(2.0, 0.0, 2.0), Vec{{0.0, 2.0}}, -13.25}},
                        2);
    model.lo(0) = 1.0;
    model.up(1) = 4.0;
    const SqpResult kernel = solve(model, Engine::kKernel);
    EXPECT_EQ(kernel.status, SolveStatus::kOptimal);
    ASSERT_EQ(kernel.history.at(1).sqp->verdict, StepVerdict::kRestore);
    EXPECT_EQ(radius_at(kernel, 1), 0.125);
}

TEST(KernelRadius, ACorrectedStepKeepsTheRadius) {
    // The restoration phase takes a corrected step on its radius, which would widen it once more:
    // the main loop resumes with 819.2 and not with twice that.
    const QuadraticRows model(
        matrix(1.0, 0.0, 1.0), Vec{{0.0, 0.5}}, Vec{{-0.5, 1.0}},
        {{matrix(-1.5, 0.0, 2.0), Vec{{0.0, -1.5}}, 0.0}, {Mat::Zero(2, 2), Vec{{0.0, 1.0}}, 3.0}},
        1);
    const SqpResult kernel = solve(model, Engine::kKernel, 0.5);
    EXPECT_EQ(kernel.status, SolveStatus::kOptimal);
    EXPECT_GE(kernel.counters.diagnostics.soc_applied, 1);
    ASSERT_EQ(kernel.history.at(7).sqp->verdict, StepVerdict::kRestore);
    EXPECT_EQ(radius_at(kernel, 7), 819.2);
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
    // The others restart at a tenth of the initial radius.
    EXPECT_DOUBLE_EQ(radius_at(solve(model, Engine::kWalk), 1), 0.1);
    EXPECT_DOUBLE_EQ(radius_at(solve(model, Engine::kKernelAndWalk), 1), 0.1);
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

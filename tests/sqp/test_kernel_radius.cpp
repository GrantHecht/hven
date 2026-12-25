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

namespace {

using namespace hven;
using namespace hven::detail;

constexpr double kInf = std::numeric_limits<double>::infinity();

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

/// min y^2/2 + g y  s.t.  r - s x - q x^2/2 <= 0, 0 <= x <= W, from (x0, 0), with q such that the
/// row is met at x = W by (f - 1) r. The row is concave: its violation falls faster than its
/// linearization says.
struct FlatStartRow final : NlpModel {
    double r, s, q, g, x0;
    Vec lo, up;
    FlatStartRow(double r_in, double s_in, double width, double f, double g_in, double x0_in)
        : r(r_in), s(s_in), q(2.0 * (f * r_in - s_in * width) / (width * width)), g(g_in),
          x0(x0_in), lo(2), up(2) {
        lo << 0.0, -kInf;
        up << width, kInf;
    }
    Index n() const override { return 2; }
    Index me() const override { return 0; }
    Index mi() const override { return 1; }
    double eval_f(const Vec &x) const override { return 0.5 * x(1) * x(1) + g * x(1); }
    Vec eval_grad(const Vec &x) const override {
        Vec out(2);
        out << 0.0, x(1) + g;
        return out;
    }
    Vec eval_ce(const Vec &) const override { return Vec(0); }
    Vec eval_ci(const Vec &x) const override {
        Vec c(1);
        c << r - s * x(0) - 0.5 * q * x(0) * x(0);
        return c;
    }
    SpMatRM eval_jac_e(const Vec &) const override { return SpMatRM(0, 2); }
    SpMatRM eval_jac_i(const Vec &x) const override {
        SpMatRM j(1, 2);
        j.insert(0, 0) = -s - q * x(0);
        j.insert(0, 1) = 0.0;
        j.makeCompressed();
        return j;
    }
    SpMatRM eval_hess(const Vec &, double sigma, const Vec &, const Vec &li) const override {
        SpMatRM h(2, 2);
        h.insert(0, 0) = -q * li(0);
        h.insert(0, 1) = 0.0;
        h.insert(1, 1) = sigma;
        h.makeCompressed();
        return h;
    }
    const Vec &lower() const override { return lo; }
    const Vec &upper() const override { return up; }
    Vec start_point() const override {
        Vec x(2);
        x << x0, 0.0;
        return x;
    }
};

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

/// min x'Hx/2 + g'x over rows x'Qx/2 + a'x + b, `me` of them = 0 and the others <= 0, from x0.
struct QuadraticRows final : NlpModel {
    struct Row {
        Mat Q;
        Vec a;
        double b;
    };
    Mat H;
    Vec g, x0;
    std::vector<Row> rows;
    Index m_e;
    Vec lo, up;
    double cubic = 0.0; ///< f has cubic * x1^3 besides

    QuadraticRows(Mat H_in, Vec g_in, Vec x0_in, std::vector<Row> rows_in, Index me_in)
        : H(std::move(H_in)), g(std::move(g_in)), x0(std::move(x0_in)), rows(std::move(rows_in)),
          m_e(me_in), lo(Vec::Constant(x0.size(), -kInf)), up(Vec::Constant(x0.size(), kInf)) {}
    Index n() const override { return x0.size(); }
    Index me() const override { return m_e; }
    Index mi() const override { return static_cast<Index>(rows.size()) - m_e; }
    double eval_f(const Vec &x) const override {
        return 0.5 * x.dot(H * x) + g.dot(x) + cubic * x(0) * x(0) * x(0);
    }
    Vec eval_grad(const Vec &x) const override {
        Vec out = H * x + g;
        out(0) += 3.0 * cubic * x(0) * x(0);
        return out;
    }
    Vec values(Index from, Index count, const Vec &x) const {
        Vec c(count);
        for (Index k = 0; k < count; ++k) {
            const Row &r = rows[static_cast<std::size_t>(from + k)];
            c(k) = 0.5 * x.dot(r.Q * x) + r.a.dot(x) + r.b;
        }
        return c;
    }
    SpMatRM jacobian(Index from, Index count, const Vec &x) const {
        SpMatRM j(count, n());
        for (Index k = 0; k < count; ++k) {
            const Row &r = rows[static_cast<std::size_t>(from + k)];
            const Vec row = r.Q * x + r.a;
            for (Index i = 0; i < n(); ++i) {
                j.insert(k, i) = row(i);
            }
        }
        j.makeCompressed();
        return j;
    }
    Vec eval_ce(const Vec &x) const override { return values(0, me(), x); }
    Vec eval_ci(const Vec &x) const override { return values(me(), mi(), x); }
    SpMatRM eval_jac_e(const Vec &x) const override { return jacobian(0, me(), x); }
    SpMatRM eval_jac_i(const Vec &x) const override { return jacobian(me(), mi(), x); }
    SpMatRM eval_hess(const Vec &x, double sigma, const Vec &le, const Vec &li) const override {
        Mat sum = sigma * H;
        sum(0, 0) += 6.0 * sigma * cubic * x(0);
        for (std::size_t k = 0; k < rows.size(); ++k) {
            const auto i = static_cast<Index>(k);
            sum += (i < m_e ? le(i) : li(i - m_e)) * rows[k].Q;
        }
        SpMatRM h(n(), n());
        for (Index i = 0; i < n(); ++i) {
            for (Index j = i; j < n(); ++j) {
                h.insert(i, j) = sum(i, j);
            }
        }
        h.makeCompressed();
        return h;
    }
    const Vec &lower() const override { return lo; }
    const Vec &upper() const override { return up; }
    Vec start_point() const override { return x0; }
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
    ASSERT_EQ(kernel.history.at(1).sqp->violation_l1, 9.75) << "the premise: a quarter of the fall";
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

TEST(KernelRadius, AFailedSubproblemsOwnStepKeepsTheRadius) {
    // min -y^2/2 - 4 x + 4 y - w  s.t.  x - y = 1, x >= 0, y >= 0. The kernel ends at x = 1, y = 0
    // with w on the radius. The objective has a negative curvature on the row; one way along it
    // is barred by y >= 0 and the other by the radius on x. The kernel gives no answer.
    Mat h = Mat::Zero(3, 3);
    h(1, 1) = -1.0;
    QuadraticRows model(h, Vec{{-4.0, 4.0, -1.0}}, Vec{{-0.75, 0.25, 0.0}},
                        {{Mat::Zero(3, 3), Vec{{3.0, -3.0, 0.0}}, -3.0}}, 1);
    model.lo(0) = model.lo(1) = 0.0;
    model.up(0) = model.up(2) = 5.0;
    const SqpResult kernel = solve(model, Engine::kKernel);
    const auto &step = *kernel.history.at(1).sqp;
    ASSERT_EQ(step.verdict, StepVerdict::kAcceptFeasibilityStep);
    ASSERT_NE(step.qp_status, QpStatus::kOptimal) << "the premise: a failed subproblem";
    ASSERT_EQ(step.trust_region_binding, true);
    EXPECT_EQ(radius_at(kernel, 1), 1.0);
}

TEST(KernelRadius, TheRestorationPhaseOfAKernelSolveWidensToo) {
    // x/10 + 3/10 = 0 and 7/20 - x^2/20 <= 0 from 1: the main loop has no step, and the phase goes
    // to -3 in steps that widen its radius from 1 to 4.
    const QuadraticRows model(
        Mat::Constant(1, 1, 3.0), Vec{{-4.0}}, Vec{{1.0}},
        {{Mat::Zero(1, 1), Vec{{0.1}}, 0.3}, {Mat::Constant(1, 1, -0.1), Vec{{0.0}}, 0.35}}, 1);
    const SqpResult kernel = solve(model, Engine::kKernel);
    EXPECT_EQ(kernel.status, SolveStatus::kOptimal);
    ASSERT_EQ(kernel.history.at(1).sqp->verdict, StepVerdict::kRestore);
    EXPECT_EQ(radius_at(kernel, 1), 4.0);
}

TEST(KernelRadius, ACorrectedStepKeepsTheRadius) {
    // The restoration phase takes one corrected step on its radius, which would widen it to 8.
    QuadraticRows model(matrix(4.0, 0.0, 2.0), Vec{{-2.0, 3.0}}, Vec{{-2, -1.5}},
                        {{matrix(0.0, 0.0, 2.0), Vec{{-2.0, -1.0}}, 1.0},
                         {Mat::Zero(2, 2), Vec{{-1.0, 1.0}}, -0.5},
                         {Mat::Zero(2, 2), Vec{{0.0, -3.0}}, 5.0},
                         {matrix(2.0, 0.0, 2.0), Vec{{0.0, 2.0}}, -10.25}},
                        2);
    model.lo(0) = 1.0;
    model.up(1) = 4.0;
    const SqpResult kernel = solve(model, Engine::kKernel);
    EXPECT_EQ(kernel.status, SolveStatus::kOptimal);
    EXPECT_GE(kernel.counters.diagnostics.soc_applied, 1);
    ASSERT_EQ(kernel.history.at(5).sqp->verdict, StepVerdict::kRestore);
    EXPECT_EQ(radius_at(kernel, 5), 4.0);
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

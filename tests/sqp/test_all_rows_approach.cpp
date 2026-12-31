// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

/// Relaxed subproblems on a reduced equality basis, in solves on the active-set kernel: an
/// approach is read over every row of the model. The rung is least for the kept rows only, so a
/// refusal there does not prove that no step approaches all rows; it asks for restoration. The
/// walk keeps its rule.

#include <algorithm>
#include <cstddef>
#include <limits>
#include <utility>
#include <vector>

#include <gtest/gtest.h>

#include <hven/detail/model/problem_access.h>
#include <hven/detail/sqp/sqp_solver_impl.h>
#include <hven/sqp/sqp_solver_types.h>

#include "support/sqp_walk.h"

namespace {

using hven::test_support::with_sqp_walk;

#if defined(HVEN_HAS_QP_KERNEL)

using namespace hven;
using namespace hven::detail;

constexpr double kInf = std::numeric_limits<double>::infinity();

/// min curvature x^2/2 + slope x over one variable with rows a x + b, `me` of them = 0 and the
/// others <= 0, from x0.
struct LinearRows final : NlpModel {
    std::vector<std::pair<double, double>> rows; ///< (a, b)
    Index m_e;
    double x0, curvature, slope;
    Vec lo = Vec::Constant(1, -kInf), up = Vec::Constant(1, kInf);
    LinearRows(std::vector<std::pair<double, double>> rows_in, Index me_in, double x0_in,
               double curvature_in = 0.0, double slope_in = 0.0)
        : rows(std::move(rows_in)), m_e(me_in), x0(x0_in), curvature(curvature_in),
          slope(slope_in) {}
    Index n() const override { return 1; }
    Index me() const override { return m_e; }
    Index mi() const override { return static_cast<Index>(rows.size()) - m_e; }
    double eval_f(const Vec &x) const override {
        return 0.5 * curvature * x(0) * x(0) + slope * x(0);
    }
    Vec eval_grad(const Vec &x) const override {
        return Vec::Constant(1, curvature * x(0) + slope);
    }
    Vec values(Index from, Index count, const Vec &x) const {
        Vec c(count);
        for (Index k = 0; k < count; ++k) {
            const auto &row = rows[static_cast<std::size_t>(from + k)];
            c(k) = row.first * x(0) + row.second;
        }
        return c;
    }
    SpMatRM jacobian(Index from, Index count) const {
        SpMatRM j(count, 1);
        for (Index k = 0; k < count; ++k) {
            j.insert(k, 0) = rows[static_cast<std::size_t>(from + k)].first;
        }
        j.makeCompressed();
        return j;
    }
    Vec eval_ce(const Vec &x) const override { return values(0, me(), x); }
    Vec eval_ci(const Vec &x) const override { return values(me(), mi(), x); }
    SpMatRM eval_jac_e(const Vec &) const override { return jacobian(0, me()); }
    SpMatRM eval_jac_i(const Vec &) const override { return jacobian(me(), mi()); }
    SpMatRM eval_hess(const Vec &, double sigma, const Vec &, const Vec &) const override {
        SpMatRM h(1, 1);
        h.insert(0, 0) = sigma * curvature;
        h.makeCompressed();
        return h;
    }
    const Vec &lower() const override { return lo; }
    const Vec &upper() const override { return up; }
    Vec start_point() const override { return Vec::Constant(1, x0); }
};

/// 2 x = 0 and -x = 3 with -2 <= x <= 0, from 0.75: no point meets both, and x = 0 has the least
/// violation.
LinearRows contradiction() {
    LinearRows model({{2.0, 0.0}, {-1.0, -3.0}}, 2, 0.75, 3.0, -1.0);
    model.lo(0) = -2.0;
    model.up(0) = 0.0;
    return model;
}

/// 2 x = 0, -x = 3 and 1.8 x = 18 from 6.
LinearRows three_rows() { return LinearRows({{2.0, 0.0}, {-1.0, -3.0}, {1.8, -18.0}}, 3, 6.0); }

enum class Engine { kWalk, kKernel };
enum class HessianForm { kExact, kMatrix, kWindow };

SqpResult solve(const NlpModel &model, Engine engine, double radius,
                HessianForm form = HessianForm::kExact) {
    SqpOptions opts;
    opts.common.verbosity = Verbosity::kSilent;
    opts.common.max_iterations = 200;
    opts.trust_region_initial = radius;
    if (form != HessianForm::kExact) {
        opts.hessian_mode = SqpHessianMode::kLbfgsDamped;
    }
    if (form == HessianForm::kWindow) {
        opts.advanced.max_lbfgs_full_memory_dimension = 0;
    }
    SqpSolver solver(engine != Engine::kWalk ? opts : with_sqp_walk(opts));
    if (engine != Engine::kWalk) {
        SqpSolverAccess::impl(solver).use_active_set_kernel(true);
    }
    return solver.solve(problem_ref(model), model.start_point());
}

/// The history rows of the main loop: a restoration phase has its own.
std::vector<IterationRecord> main_rows(const SqpResult &r) {
    std::vector<IterationRecord> out;
    for (const IterationRecord &row : r.history) {
        if (row.sqp->depth == 0) {
            out.push_back(row);
        }
    }
    return out;
}

bool taken(const IterationRecord &row) {
    return row.sqp->verdict && (*row.sqp->verdict == StepVerdict::kAcceptObjectiveStep ||
                                *row.sqp->verdict == StepVerdict::kAcceptFeasibilityStep);
}

double largest_violation(const SqpResult &r) {
    double h = 0.0;
    for (const IterationRecord &row : r.history) {
        h = std::max(h, row.sqp->violation_l1);
    }
    return h;
}

void expect_kernel_rule_on_contradiction(HessianForm form) {
    const LinearRows model = contradiction();
    const SqpResult r = solve(model, Engine::kKernel, 0.5, form);
    ASSERT_TRUE(r.equality_basis.computed);
    EXPECT_LE(largest_violation(r), 3.0 + 1e-9);
    EXPECT_EQ(r.status, SolveStatus::kInfeasible);
    EXPECT_TRUE(r.infeasibility_certified);
    EXPECT_NEAR(r.x(0), 0.0, 1e-9);
}

// The subproblem of the kept row alone would go to -1/2, where the violation of both rows is 3.5
// instead of 3.
TEST(AllRowsApproach, NoStepThatRaisesTheViolationOfAllRowsIsTaken) {
    expect_kernel_rule_on_contradiction(HessianForm::kExact);
}

// THE LIMIT. x = 0 three times and 2 x = 20 from 3: h is 23. The rung of the kept row goes to
// h = 23.5 and is refused. Over all rows there is a step to 22.5, which is not looked for:
// restoration is asked at the iterate, and it ends at the point of least violation.
TEST(AllRowsApproach, ARefusalOnTheKeptRowsAsksForRestoration) {
    const LinearRows model({{1.0, 0.0}, {1.0, 0.0}, {1.0, 0.0}, {2.0, -20.0}}, 4, 3.0);
    const SqpResult r = solve(model, Engine::kKernel, 0.5);
    const std::vector<IterationRecord> rows = main_rows(r);
    ASSERT_GE(rows.size(), 2U);
    ASSERT_NEAR(rows[0].sqp->violation_l1, 23.0, 1e-9);
    ASSERT_TRUE(rows[1].diagnostics.sqp->ladder.has_value());
    EXPECT_TRUE(rows[1].diagnostics.sqp->ladder->exhausted);
    EXPECT_EQ(rows[1].sqp->verdict, StepVerdict::kRestore);
    EXPECT_EQ(r.counters.restoration_entries, 1);
    EXPECT_EQ(r.counters.rejected_steps, 0);
    EXPECT_LE(largest_violation(r), 23.0 + 1e-9);
    EXPECT_EQ(r.status, SolveStatus::kInfeasible);
    EXPECT_NEAR(r.x(0), 0.0, 1e-9);
}

// Under the split, a step that approaches all rows is taken, though it misses rows: h 28.2 -> 27.6.
TEST(AllRowsApproach, AStepThatApproachesAllRowsIsTakenUnderTheSplit) {
    const LinearRows model = three_rows();
    const SqpResult r = solve(model, Engine::kKernel, 0.5);
    const std::vector<IterationRecord> rows = main_rows(r);
    ASSERT_GE(rows.size(), 2U);
    ASSERT_NEAR(rows[0].sqp->violation_l1, 28.2, 1e-9);
    EXPECT_TRUE(taken(rows[1]));
    ASSERT_TRUE(rows[1].diagnostics.sqp->ladder.has_value());
    EXPECT_FALSE(rows[1].diagnostics.sqp->ladder->exhausted);
    EXPECT_NEAR(rows[1].sqp->violation_l1, 27.6, 1e-9);
}

// The same with -1.6 x + 10 <= 0: h is 28.6. A step to 5.5 approaches the equalities and takes the
// sum of all rows to 28.8. The least violation is 28.5, at 6.25.
TEST(AllRowsApproach, AnInequalityCountsInTheViolationOfAllRows) {
    const LinearRows model({{2.0, 0.0}, {-1.0, -3.0}, {1.8, -18.0}, {-1.6, 10.0}}, 3, 6.0);
    const SqpResult r = solve(model, Engine::kKernel, 0.5);
    EXPECT_LE(largest_violation(r), 28.6 + 1e-9);
    EXPECT_EQ(r.status, SolveStatus::kInfeasible);
    EXPECT_NEAR(r.x(0), 6.25, 1e-6);
}

// The share is taken of min(1, r): at r = 1e-5 the step lowers h by 1.2e-5, which is more than
// 1e-6 r h = 2.8e-10 and less than 1e-6 h = 2.8e-5.
TEST(AllRowsApproach, TheShareIsTakenOfTheRadius) {
    const LinearRows model = three_rows();
    const SqpResult r = solve(model, Engine::kKernel, 1e-5);
    const std::vector<IterationRecord> rows = main_rows(r);
    ASSERT_GE(rows.size(), 2U);
    EXPECT_TRUE(taken(rows[1]));
    EXPECT_NEAR(rows[0].sqp->violation_l1 - rows[1].sqp->violation_l1, 1.2e-5, 1e-9);
}

// The walk, with the whole or window quasi-Newton matrix, takes the step to h = 3.5.
TEST(AllRowsApproach, OtherSolvesKeepTheirRule) {
    const LinearRows model = contradiction();
    const auto check = [&](Engine engine, HessianForm form) {
        const SqpResult r = solve(model, engine, 0.5, form);
        const std::vector<IterationRecord> rows = main_rows(r);
        ASSERT_EQ(rows.size(), 4U);
        EXPECT_TRUE(taken(rows[1]));
        EXPECT_NEAR(rows[1].sqp->violation_l1, 3.5, 1e-9);
        EXPECT_TRUE(taken(rows[2]));
        EXPECT_EQ(rows[3].sqp->verdict, StepVerdict::kRestore);
        EXPECT_EQ(r.status, SolveStatus::kInfeasible);
    };
    {
        SCOPED_TRACE("walk");
        check(Engine::kWalk, HessianForm::kExact);
    }
    {
        SCOPED_TRACE("quasi-Newton, walk");
        check(Engine::kWalk, HessianForm::kMatrix);
    }
    {
        SCOPED_TRACE("quasi-Newton window, walk");
        check(Engine::kWalk, HessianForm::kWindow);
    }
}

// A quasi-Newton Hessian kept as a matrix does not move a kernel solve to the walk.
TEST(AllRowsApproach, AQuasiNewtonMatrixOnTheKernelFollowsTheKernelsRule) {
    expect_kernel_rule_on_contradiction(HessianForm::kMatrix);
}

// A quasi-Newton Hessian kept as a window does not move a kernel solve to the walk.
TEST(AllRowsApproach, AQuasiNewtonWindowOnTheKernelFollowsTheKernelsRule) {
    expect_kernel_rule_on_contradiction(HessianForm::kWindow);
}

#endif // HVEN_HAS_QP_KERNEL

} // namespace

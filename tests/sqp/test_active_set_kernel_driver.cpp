// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// The internal switch SqpSolverImpl::use_active_set_kernel: which subproblems go to the active-set
// kernel, and what is counted of them. What the driver does after a refusal of the kernel is in
// seam/test_active_set_kernel_driver_seams.cpp: no input is known that leads there reliably.

#include <array>
#include <cmath>
#include <stdexcept>
#include <string>
#include <utility>

#include <gtest/gtest.h>

#include <hven/detail/model/problem_access.h>
#include <hven/detail/sqp/sqp_solver_impl.h>
#include <hven/experimental/options.h>
#include <hven/sqp/sqp_solver_types.h>

#include "model/support/hs_problems.h"
#include "qp/support/qp_as_nlp_model.h"

using namespace hven;
using hven::test_support::make_hs;
using hven::test_support::QpAsNlpModel;

namespace {

// The options, and beside them the switch, which is none of them.
struct Options : SqpOptions {
    bool kernel = false;
};

Options options(bool kernel) {
    Options o;
    o.kernel = kernel;
    o.common.verbosity = Verbosity::kSilent;
    return o;
}

SqpSolver solver(const Options &o) {
    SqpSolver s(o);
    hven::detail::SqpSolverAccess::impl(s).use_active_set_kernel(o.kernel);
    return s;
}

#if !defined(HVEN_HAS_QP_KERNEL)

TEST(ActiveSetKernelDriver, ABuildWithoutTheKernelRefusesTheSwitch) {
    EXPECT_NO_THROW((void)solver(options(false)));
    EXPECT_THROW((void)solver(options(true)), std::invalid_argument);
}

#else

// The Hock-Schittkowski problems on which this route is developed. The others are kept apart.
constexpr std::array kDevelopmentSet{3,  5,  6,  7,  10, 11, 12, 14, 15, 22, 25, 26,
                                     27, 28, 30, 33, 35, 39, 40, 43, 45, 77, 79};

struct Solved : SqpResult {
    hven::detail::MainKernelCounts kernel;
};

template <class... Args> Solved solve_with(SqpSolver &s, Args &&...args) {
    Solved r{s.solve(std::forward<Args>(args)...), {}};
    r.kernel = hven::detail::SqpSolverAccess::impl(s).kernel_counts();
    return r;
}

Solved solve(const NlpModel &m, const Options &o) {
    SqpSolver s = solver(o);
    return solve_with(s, hven::detail::problem_ref(m), m.start_point());
}

Index refusals(const Solved &r) {
    const hven::detail::MainKernelCounts &k = r.kernel;
    return k.refused_stopped + k.refused_limit + k.refused_unproved + k.refused_uncertified +
           k.refused_basis + k.refused_inexact + k.refused_worse_than_zero + k.refused_other;
}

// Every call has one end, and every one without an answer at most one comparison.
void expect_sums(const Solved &r) {
    EXPECT_EQ(r.kernel.asked,
              r.kernel.optimal + r.kernel.inexact + r.kernel.infeasible + refusals(r));
    EXPECT_LE(r.kernel.infeasible_in_window, r.kernel.infeasible);
    EXPECT_LE(r.kernel.walk_step_zero_outside_box + r.kernel.walk_step_zero_misses_within_tol +
                  r.kernel.walk_step_zero_misses_rows + r.kernel.walk_step_read,
              refusals(r));
    EXPECT_LE(r.kernel.walk_step_refused + r.kernel.walk_step_marked + r.kernel.walk_step_converged,
              r.kernel.walk_step_read);
}

// min 1/2 |x - (2, 0)|^2 on x0 + x1 = b, |x_j| <= box.
QpAsNlpModel line(double b, double box, double at) {
    QpProblem q;
    q.H = SpMatRM(2, 2);
    q.H.insert(0, 0) = 1.0;
    q.H.insert(1, 1) = 1.0;
    q.g = Vec(2);
    q.g << -2.0, 0.0;
    q.Ae = SpMatRM(1, 2);
    q.Ae.insert(0, 0) = 1.0;
    q.Ae.insert(0, 1) = 1.0;
    q.be = Vec::Constant(1, b);
    q.Ai = SpMatRM(0, 2);
    q.bi = Vec(0);
    q.upper = Vec::Constant(2, box);
    q.lower = -q.upper;
    return QpAsNlpModel(std::move(q), Vec::Constant(2, at));
}

// No option reaches the kernel: a driver has it off until the switch is set.
TEST(ActiveSetKernelDriver, OffByDefault) {
    const QpAsNlpModel m = line(1.0, 10.0, 0.0);
    SqpSolver s{SqpOptions(options(true))};
    EXPECT_EQ(solve_with(s, hven::detail::problem_ref(m), m.start_point()).kernel.asked, 0);
}

TEST(ActiveSetKernelDriver, NotWithTheWalksOwnStepRule) {
    Options o = options(true);
    o.experimental.set("qp.converged_refinement", "true");
    const Solved r = solve(line(1.0, 10.0, 0.0), o);
    EXPECT_EQ(r.status, SolveStatus::kOptimal);
    EXPECT_EQ(r.kernel.asked, 0);
    EXPECT_GE(r.kernel.not_asked_refinement, 1);
    EXPECT_EQ(r.kernel.not_asked_refinement, r.iterations);

    // The count is of the switch: without it nothing would have been asked. With the option off
    // the same solve asks.
    o.kernel = false;
    EXPECT_EQ(solve(line(1.0, 10.0, 0.0), o).kernel.not_asked_refinement, 0);
    const Solved off = solve(line(1.0, 10.0, 0.0), options(true));
    EXPECT_GE(off.kernel.asked, 1);
    EXPECT_EQ(off.kernel.not_asked_refinement, 0);
}

TEST(ActiveSetKernelDriver, AnsweredSubproblemsAreCountedAndEndTheSolve) {
    const QpAsNlpModel m = line(1.0, 10.0, 0.0);
    Options o = options(true);
    o.trust_region_initial = 10.0;
    const Solved r = solve(m, o);
    ASSERT_EQ(r.status, SolveStatus::kOptimal);
    EXPECT_NEAR(r.x(0), 1.5, 1e-12);
    EXPECT_NEAR(r.x(1), -0.5, 1e-12);
    EXPECT_GE(r.kernel.asked, 1);
    EXPECT_EQ(r.kernel.optimal, r.kernel.asked);
    EXPECT_GE(r.kernel.factorizations, 1);
    EXPECT_EQ(r.counters.qp_minor_iters, r.kernel.iterations);
    EXPECT_EQ(r.counters.factorizations, r.kernel.factorizations);
    expect_sums(r);
    for (const IterationRecord &row : r.history) {
        if (row.sqp && row.sqp->regularization_dual) {
            EXPECT_EQ(*row.sqp->regularization_dual, 0.0);
        }
    }
}

TEST(ActiveSetKernelDriver, WithoutTheSwitchNothingIsCounted) {
    const Solved r = solve(line(1.0, 10.0, 0.0), options(false));
    ASSERT_EQ(r.status, SolveStatus::kOptimal);
    EXPECT_EQ(r.kernel.asked, 0);
    EXPECT_EQ(r.kernel.iterations, 0);
}

// No point of the box meets the row, with or without the window; or only the window is in the way.
TEST(ActiveSetKernelDriver, ProvedInfeasibleGoesToTheElasticLadder) {
    const Solved never = solve(line(4.0, 1.0, 0.0), options(true));
    EXPECT_GE(never.kernel.infeasible, 1);
    expect_sums(never);
    const Solved never_walk = solve(line(4.0, 1.0, 0.0), options(false));
    EXPECT_EQ(never.status, never_walk.status);
    EXPECT_EQ(never.stop_reason, never_walk.stop_reason);
    // The problem's own rows are proved infeasible at the end of the solve, as without the kernel.
    EXPECT_TRUE(never_walk.infeasibility_certified) << never_walk.message;
    EXPECT_TRUE(never.infeasibility_certified) << never.message;

    Options o = options(true);
    o.trust_region_initial = 0.5;
    const Solved window = solve(line(4.0, 10.0, 0.0), o);
    EXPECT_EQ(window.status, SolveStatus::kOptimal);
    EXPECT_GE(window.kernel.infeasible_in_window, 1);
    // Proved, but of the box and the radius together: that says nothing about the problem.
    EXPECT_FALSE(window.infeasibility_certified);
    EXPECT_NEAR(window.x(0), 3.0, 1e-8);
    expect_sums(window);
}

// x^2 = 1 on [0, 1.2] from 0.3, no objective: the row linearized there is met at 1.82 only.
class SquareIsOne final : public NlpModel {
  public:
    Index n() const override { return 1; }
    Index me() const override { return 1; }
    Index mi() const override { return 0; }
    const Vec &lower() const override { return lo_; }
    const Vec &upper() const override { return up_; }
    Vec start_point() const override { return Vec::Constant(1, 0.3); }
    double eval_f(const Vec &) const override { return 0.0; }
    Vec eval_grad(const Vec &) const override { return Vec::Zero(1); }
    Vec eval_ce(const Vec &x) const override { return Vec::Constant(1, x(0) * x(0) - 1.0); }
    Vec eval_ci(const Vec &) const override { return Vec(0); }
    SpMatRM eval_jac_e(const Vec &x) const override { return one(2.0 * x(0)); }
    SpMatRM eval_jac_i(const Vec &) const override { return SpMatRM(0, 1); }
    SpMatRM eval_hess(const Vec &, double, const Vec &le, const Vec &) const override {
        return one(2.0 * le(0));
    }

  private:
    static SpMatRM one(double v) {
        SpMatRM a(1, 1);
        a.insert(0, 0) = v;
        a.makeCompressed();
        return a;
    }
    Vec lo_ = Vec::Zero(1);
    Vec up_ = Vec::Constant(1, 1.2);
};

// A proof that needs no radius, but of the rows linearized at a point that is not the last one.
TEST(ActiveSetKernelDriver, AProofAtTheStartIsNotACertificate) {
    Options o = options(true);
    o.trust_region_initial = 10.0;
    const Solved r = solve(SquareIsOne(), o);
    EXPECT_GE(r.kernel.infeasible - r.kernel.infeasible_in_window, 1);
    EXPECT_EQ(r.status, SolveStatus::kOptimal) << r.message;
    EXPECT_NEAR(r.x(0), 1.0, 1e-6);
    EXPECT_FALSE(r.infeasibility_certified);
}

// InfeasibilityFlag.AFlatFeasibleRowWithinWideBoundsIsNotCertified with the kernel: c x = 1 with
// |x| <= 1e10 holds at x = 1/c, inside the bounds and far outside the radius, for which the kernel
// has a proof.
TEST(ActiveSetKernelDriver, AFlatFeasibleRowWithinWideBoundsIsNotCertified) {
    for (const double c : {5e-7, 1e-7, 1e-9}) {
        for (const bool scaled : {false, true}) {
            SCOPED_TRACE(::testing::Message() << "c = " << c << ", row scaling " << scaled);
            QpProblem q;
            q.H = SpMatRM(1, 1);
            q.H.insert(0, 0) = 1e-12;
            q.g = Vec::Zero(1);
            q.Ae = SpMatRM(1, 1);
            q.Ae.insert(0, 0) = c;
            q.be = Vec::Constant(1, 1.0);
            q.Ai = SpMatRM(0, 1);
            q.bi = Vec(0);
            q.upper = Vec::Constant(1, 1e10);
            q.lower = -q.upper;
            const QpAsNlpModel m(std::move(q), Vec::Zero(1));
            Options o = options(true);
            o.row_scaling = scaled;
            const Solved r = solve(m, o);
            EXPECT_GE(r.kernel.infeasible_in_window, 1);
            expect_sums(r);
            // The status is kInfeasible with and without the kernel, which is a known defect of
            // the restoration's tolerance: compared, not asserted.
            o.kernel = false;
            EXPECT_EQ(r.status, solve(m, o).status);
            EXPECT_FALSE(r.infeasibility_certified) << "x = " << r.x(0) << ": " << r.message;
        }
    }
}

// The smaller of the two radii is the kernel's, as it is the walk's.
TEST(ActiveSetKernelDriver, TheRadiusOfTheSubproblemOptionsHolds) {
    Options o = options(true);
    o.trust_region_initial = 10.0;
    o.qp.trust_region_radius = 0.25;
    const Solved r = solve(line(1.0, 10.0, 0.0), o);
    EXPECT_GE(r.kernel.infeasible_in_window, 1);
    o.trust_region_initial = 0.25;
    o.qp.trust_region_radius = 10.0;
    EXPECT_GE(solve(line(1.0, 10.0, 0.0), o).kernel.infeasible_in_window, 1);
}

// Under the other tiers the walk stands in for some of these subproblems, and the kernel for none.
TEST(ActiveSetKernelDriver, NotUnderTheOtherTiers) {
    for (const QpMode mode : {QpMode::kSsn, QpMode::kIpqp}) {
        SCOPED_TRACE(static_cast<int>(mode));
        Index by_walk = 0;
        for (const int n : kDevelopmentSet) {
            const auto p = make_hs(n);
            Options o = options(true);
            o.qp_mode = mode;
            const Solved r = solve(*p.model, o);
            EXPECT_EQ(r.kernel.asked, 0) << n;
            for (const IterationRecord &row : r.history) {
                by_walk += row.diagnostics.sqp && row.diagnostics.sqp->qp_factorizations &&
                           row.diagnostics.sqp->mode == QpTraceMode::kWalk;
            }
        }
        EXPECT_GT(by_walk, 0) << "the walk took over nowhere";
    }
}

TEST(ActiveSetKernelDriver, NotWithAQuasiNewtonHessian) {
    Options o = options(true);
    o.hessian_mode = SqpHessianMode::kLbfgsDamped;
    const Solved r = solve(line(1.0, 10.0, 0.0), o);
    EXPECT_EQ(r.status, SolveStatus::kOptimal);
    EXPECT_EQ(r.kernel.asked, 0);
}

// A first subproblem that is offered the walk's kept state is the walk's. The rows of the second
// problem have moved, so there is a subproblem.
TEST(ActiveSetKernelDriver, NotWithAHotHandle) {
    const QpAsNlpModel first = line(1.0, 10.0, 0.0);
    const QpAsNlpModel moved = line(2.0, 10.0, 0.0);
    Options o = options(false);
    o.common.start_level = StartLevel::kHot;
    const Solved cold = solve(first, o);
    ASSERT_EQ(cold.status, SolveStatus::kOptimal);
    o.kernel = true;
    SqpSolver s = solver(o);
    const Solved hot = solve_with(s, hven::detail::problem_ref(moved), cold.x, cold.sqp_warm_start);
    EXPECT_EQ(hot.status, SolveStatus::kOptimal);
    ASSERT_EQ(hot.counters.start_level_used, StartLevel::kHot);
    ASSERT_GE(hot.iterations, 1);
    EXPECT_EQ(hot.kernel.asked, hot.iterations - 1);
}

// The state that the walk keeps for a hot start is not of a subproblem the kernel answered.
TEST(ActiveSetKernelDriver, AKernelStepLeavesNoHotHandle) {
    const QpAsNlpModel first = line(1.0, 10.0, 0.0);
    const QpAsNlpModel moved = line(2.0, 10.0, 0.0);
    Options o = options(true);
    o.common.start_level = StartLevel::kHot;
    SqpSolver s = solver(o);
    const Solved one = solve_with(s, hven::detail::problem_ref(first), first.start_point());
    ASSERT_EQ(one.status, SolveStatus::kOptimal);
    ASSERT_GE(one.kernel.optimal, 1);
    const Solved two = solve_with(s, hven::detail::problem_ref(moved), one.x, one.sqp_warm_start);
    EXPECT_EQ(two.status, SolveStatus::kOptimal);
    EXPECT_EQ(two.counters.start_level_used, StartLevel::kWarm);
    EXPECT_GE(two.kernel.asked, 1);
}

// With the kernel and without it.
TEST(ActiveSetKernelDriver, TheHockSchittkowskiProblemsAreSolved) {
    Index asked = 0;
    Index refused = 0;
    for (const int n : kDevelopmentSet) {
        SCOPED_TRACE(n);
        const auto p = make_hs(n);
        const Solved walk = solve(*p.model, options(false));
        const Solved r = solve(*p.model, options(true));
        expect_sums(r);
        asked += r.kernel.asked;
        refused += refusals(r);
        EXPECT_EQ(r.status, walk.status);
        // The walk's end, which is not the best known one for 15, 25 and 33. For 33 it is a point
        // at -4 from which the objective falls along a side with the multiplier 0; the kernel
        // leaves that side and ends at the minimum.
        const double end = n == 33 ? std::sqrt(2.0) - 6.0 : walk.f;
        EXPECT_NEAR(r.f, end, 1e-6 * (1.0 + std::abs(end)));
    }
    RecordProperty("asked", static_cast<int>(asked));
    RecordProperty("refused", static_cast<int>(refused));
    EXPECT_GT(asked, 0);
}

// Problem 33 from (0, 0, 3): the subproblem there has a weak side along which its objective falls.
// Without that step the solve ends "optimal" at -4, which is no local minimum.
TEST(ActiveSetKernelDriver, AWeakSideOfTheSubproblemIsLeftDownhill) {
    const auto p = make_hs(33);
    SqpSolver s(options(true));
    hven::detail::SqpSolverImpl &impl = hven::detail::SqpSolverAccess::impl(s);
    impl.use_active_set_kernel(true, false);
    const SqpResult r = s.solve(hven::detail::problem_ref(*p.model), p.model->start_point());
    EXPECT_EQ(r.status, SolveStatus::kOptimal);
    EXPECT_NEAR(r.f, std::sqrt(2.0) - 6.0, 1e-6);
    EXPECT_EQ(impl.kernel_counts().descents_released, 1);
    EXPECT_FALSE(impl.kernel_counts().descent_left);
}

// Nothing that the kernel keeps goes from one solve to the next: the same solver does the same
// again. The promise is about the kernel's work, in solves in which it answers every main
// subproblem. The work of the whole solve can be less the second time, because the walk, which has
// the elastic and the correction subproblems, keeps its last factorization from solve to solve.
TEST(ActiveSetKernelDriver, ASecondSolveOnTheSameSolverIsTheFirstAgain) {
    int compared = 0;
    for (const int n : kDevelopmentSet) {
        SCOPED_TRACE(n);
        const auto p = make_hs(n);
        SqpSolver s = solver(options(true));
        const auto once = [&] {
            return solve_with(s, hven::detail::problem_ref(*p.model), p.model->start_point());
        };
        const Solved first = once();
        const Solved second = once();
        EXPECT_EQ(second.status, first.status);
        EXPECT_EQ(second.iterations, first.iterations);
        EXPECT_EQ(second.x, first.x);
        EXPECT_EQ(second.lambda, first.lambda);
        EXPECT_EQ(second.z, first.z);
        if (refusals(first) > 0) {
            continue;
        }
        ++compared;
        EXPECT_EQ(refusals(second), 0);
        EXPECT_EQ(second.kernel.asked, first.kernel.asked);
        EXPECT_EQ(second.kernel.optimal, first.kernel.optimal);
        EXPECT_EQ(second.kernel.inexact, first.kernel.inexact);
        EXPECT_EQ(second.kernel.infeasible, first.kernel.infeasible);
        EXPECT_EQ(second.kernel.infeasible_in_window, first.kernel.infeasible_in_window);
        EXPECT_EQ(second.kernel.zero_unproved, first.kernel.zero_unproved);
        EXPECT_EQ(second.kernel.iterations, first.kernel.iterations);
        EXPECT_EQ(second.kernel.factorizations, first.kernel.factorizations);
    }
    EXPECT_GE(compared, 20);
}

// set_options drops the kernel with the options it was built from, and leaves the switch.
TEST(ActiveSetKernelDriver, SetOptionsTakesEffectOnTheKernel) {
    const QpAsNlpModel m = line(1.0, 10.0, 0.0);
    Options o = options(true);
    SqpSolver s = solver(o);
    const Solved first = solve_with(s, hven::detail::problem_ref(m), m.start_point());
    ASSERT_GE(first.kernel.optimal, 1);
    ASSERT_GE(first.kernel.iterations, 2);
    o.qp.max_iterations = 1;
    s.set_options(o);
    const Solved capped = solve_with(s, hven::detail::problem_ref(m), m.start_point());
    EXPECT_GE(capped.kernel.refused_limit, 1);
    hven::detail::SqpSolverAccess::impl(s).use_active_set_kernel(false);
    EXPECT_EQ(solve_with(s, hven::detail::problem_ref(m), m.start_point()).kernel.asked, 0);
}

#endif

} // namespace

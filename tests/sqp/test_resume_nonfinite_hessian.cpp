// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// test_resume_nonfinite_hessian.cpp -- a KNOWN DEFECT of the shipped SQP default path, documented
// as a DISABLED test until its fix lands (scheduled on the qp-indep line; the reproducer is the
// P1 diagnosis of NET3 under qp.metric_free_independence, but the defect is option-independent).
//
// THE DEFECT. A feasibility-restoration RESUME hands its point back to the main loop without ever
// evaluating the Lagrangian Hessian there: the resume test reads f, c, grad f and the Jacobian
// (finite) and the KKT residual, but not the Hessian. The next major's non-finite guard finds the
// Hessian non-finite, the Hessian-free certificate fails, and roll_back_nonfinite_step refuses:
// the rollback can only undo a COMMIT (its snapshot is taken in the commit arm), and the resume is
// not a commit -- here no step was ever accepted, so there is no snapshot at all. The solve ends
// kNumericalError / kNonFiniteIterate on a well-posed NLP.
//
// THE MODEL (min 0.1 x^2 + |y|^1.5 + 1.5 sqrt(0.5) y  s.t. x^2 + 4 (y + 0.5)^2 = 2, x free,
// -10 <= y <= 0, start (0, -0.5)): at the start grad f = 0 and grad c = 0 with c = -2, so the
// linearization is inconsistent and the elastic tier is exhausted at major 0; restoration drives
// c to 0, its step in y overshoots and the walk pins y at its bound 0 EXACTLY, where d2f/dy2 =
// +inf. The NLP's minimizers are (+-1.4142, -0.5), f = 0.02322, with a finite Hessian there.
//
// DISABLED_ResumeNonfiniteHessian.ShippedDefaultsSolveTheWellPosedNlp states what a correct driver
// delivers; enable it with the fix. ResumeNonfiniteHessian.ShippedDefaultsFailHonestly pins the
// CURRENT behaviour, which is an honest failure (kNumericalError, kNonFiniteIterate), not a wrong
// answer: it must be updated -- not deleted -- by the fix.

#include <cmath>
#include <optional>
#include <string>
#include <vector>

#include <Eigen/SparseCore>
#include <gtest/gtest.h>

#include <hven/detail/model/nlp_model.h>
#include <hven/detail/model/problem_access.h>
#include <hven/solver/iteration_record.h>
#include <hven/sqp/sqp_solver.h>
#include <hven/sqp/sqp_solver_types.h>

#include "support/route_reference.h"

using namespace hven;
using hven::detail::NlpModel;

namespace {
constexpr double kInf = 1e20;

class ResumeOntoInfiniteHessianModel final : public NlpModel {
  public:
    // y0 > 0: y in [0, 10]; y0 < 0: the mirror image, y in [-10, 0] (sg = sign(y0)).
    ResumeOntoInfiniteHessianModel(double k, double a, double r2, double y0)
        : k_(k), a_(a), r2_(r2), y0_(y0), sg_(y0 > 0.0 ? 1.0 : -1.0) {
        lo_ = (Vec(2) << -kInf, y0 > 0.0 ? 0.0 : -10.0).finished();
        up_ = (Vec(2) << kInf, y0 > 0.0 ? 10.0 : 0.0).finished();
    }
    Index n() const override { return 2; }
    Index me() const override { return 1; }
    Index mi() const override { return 0; }
    double eval_f(const Vec &x) const override {
        const double y = std::abs(x(1));
        return k_ * x(0) * x(0) + std::pow(y, 1.5) - sg_ * 1.5 * std::sqrt(std::abs(y0_)) * x(1);
    }
    Vec eval_grad(const Vec &x) const override {
        Vec g(2);
        g << 2.0 * k_ * x(0),
            sg_ * (1.5 * std::sqrt(std::abs(x(1))) - 1.5 * std::sqrt(std::abs(y0_)));
        return g;
    }
    Vec eval_ce(const Vec &x) const override {
        Vec c(1);
        c << x(0) * x(0) + a_ * (x(1) - y0_) * (x(1) - y0_) - r2_;
        return c;
    }
    Vec eval_ci(const Vec &) const override { return Vec(0); }
    SpMatRM eval_hess(const Vec &x, double s, const Vec &le, const Vec &) const override {
        SpMatRM h(2, 2);
        h.insert(0, 0) = s * 2.0 * k_ + le(0) * 2.0;
        // s * d2f/dy2 with the s = 0 case exact (the restoration wrapper calls with s = 0): +inf at
        // y = 0.
        h.insert(1, 1) = (s != 0.0 ? s * 0.75 / std::sqrt(std::abs(x(1))) : 0.0) + le(0) * 2.0 * a_;
        h.makeCompressed();
        return h;
    }
    SpMatRM eval_jac_e(const Vec &x) const override {
        SpMatRM j(1, 2);
        j.insert(0, 0) = 2.0 * x(0);
        j.insert(0, 1) = 2.0 * a_ * (x(1) - y0_);
        j.makeCompressed();
        return j;
    }
    SpMatRM eval_jac_i(const Vec &) const override { return SpMatRM(0, 2); }
    const Vec &lower() const override { return lo_; }
    const Vec &upper() const override { return up_; }
    Vec start_point() const override { return (Vec(2) << 0.0, y0_).finished(); }

  private:
    double k_, a_, r2_, y0_, sg_;
    Vec lo_, up_;
};

SqpResult solve_shipped_defaults() {
    const ResumeOntoInfiniteHessianModel m(0.1, 4.0, 2.0, -0.5);
    SqpSolver driver(SqpOptions{});
    return driver.solve(hven::detail::problem_ref(m), m.start_point());
}
} // namespace

// THE FIX'S TARGET: the NLP is well posed; a correct driver solves it on shipped defaults.
TEST(ResumeNonfiniteHessian, DISABLED_ShippedDefaultsSolveTheWellPosedNlp) {
    const SqpResult sol = solve_shipped_defaults();
    EXPECT_EQ(sol.status, SolveStatus::kOptimal) << sol.message;
    EXPECT_NE(sol.stop_reason, StopReason::kNonFiniteIterate) << sol.message;
    EXPECT_NEAR(std::abs(sol.x(0)), std::sqrt(2.0), 1e-6);
    EXPECT_NEAR(sol.x(1), -0.5, 1e-6);
}

// THE CURRENT BEHAVIOUR: an honest failure, not a wrong answer. The fix updates this test.
TEST(ResumeNonfiniteHessian, ShippedDefaultsFailHonestly) {
    const SqpResult sol = solve_shipped_defaults();
    EXPECT_EQ(sol.status, SolveStatus::kNumericalError) << sol.message;
    EXPECT_EQ(sol.stop_reason, StopReason::kNonFiniteIterate) << sol.message;
#if HVEN_TEST_ROUTE_REFERENCE
    // The mechanism (the path is pinned on the reference route only): restoration resumed onto
    // the bound exactly, no step was ever committed, so the rollback had no snapshot.
    EXPECT_GE(sol.counters.restoration_entries, 1);
    EXPECT_EQ(sol.x(1), 0.0) << "resumed onto the bound exactly";
    EXPECT_EQ(sol.counters.steps_accepted, 0) << "no commit ever happened: no snapshot";
    EXPECT_EQ(sol.counters.nonfinite_step_rollbacks, 0);
    EXPECT_EQ(sol.counters.diagnostics.nonfinite_subproblems, 1);
    // 12b-2's terminal record: the attempt that ended the solve -- the subproblem built at the
    // resumed point with a non-finite Hessian, never solved -- is on one more record at that
    // point (step_norm 0), after the restoration hand-back record.
    const std::vector<IterationRecord> &h = sol.history;
    ASSERT_GE(h.size(), 2U);
    const IterationRecord &last = h.back();
    const IterationRecord &before = h[h.size() - 2];
    EXPECT_EQ(last.step_norm, std::optional<double>(0.0)) << "the same point";
    ASSERT_TRUE(last.sqp.has_value() && before.sqp.has_value());
    EXPECT_EQ(last.sqp->qp_solved, std::optional<bool>(false)) << "the subproblem was never solved";
    EXPECT_EQ(before.tier, IterationTier::kRestoration) << "the hand-back record precedes it";
#else
    hven::test_support::record_off_reference_route(
        "resume_nonfinite_hessian_mechanism",
        "restoration_entries=" + std::to_string(sol.counters.restoration_entries) +
            " steps_accepted=" + std::to_string(sol.counters.steps_accepted));
#endif
}

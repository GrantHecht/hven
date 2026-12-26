// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// test_infeasibility_flag.cpp -- SolveResult::infeasibility_certified on whole SQP solves: true
// only when the constraints linearized at the returned point are proved to have no solution
// within the variable bounds. The check itself is tested in test_linearized_infeasibility.cpp.
// And the statement behind kInfeasible with stop reason kNone (detail::infeasible_exit_fault): the
// test of it on its own, and solves that must not end there.

#include <algorithm>
#include <array>
#include <cmath>
#include <functional>
#include <limits>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <tuple>
#include <vector>

#include <gtest/gtest.h>

#include <hven/core/compiler.h>
#include <hven/detail/model/feasible_point.h>
#include <hven/detail/model/nlp_model.h>
#include <hven/detail/model/nlp_problem_model.h>
#include <hven/detail/model/problem_access.h>
#include <hven/detail/sqp/assembly_eval_seam.h>
#include <hven/detail/sqp/column_scaling.h>
#include <hven/detail/sqp/globalization/linearized_infeasibility.h>
#include <hven/detail/sqp/nlp_eval.h>
#include <hven/detail/sqp/sqp_solver_impl.h>
#include <hven/experimental/options.h>
#include <hven/model/nlp.h>
#include <hven/model/problem.h>
#include <hven/sqp/sqp_solver.h>
#include <hven/sqp/sqp_solver_types.h>

#include "sqp/support/curve_through_points.h"

// by-value model callbacks, as every analytic fixture in this directory
HVEN_SUPPRESS_DEPRECATED_BEGIN

namespace hven {
namespace {

constexpr double kInf = std::numeric_limits<double>::infinity();

/// Inequalities and equalities from callables, objective 1/2 w |x|^2, dense patterns.
struct Model final : detail::NlpModel {
    Vec lo, up, start;
    double weight = 1.0;
    double blind_below = -kInf; // the objective is NaN where x(0) is less
    double blind_at = kInf;     // and where x(0) is within 1e-7 of this
    std::function<Vec(const Vec &)> eq = [](const Vec &) { return Vec(0); };
    std::function<Vec(const Vec &)> iq = [](const Vec &) { return Vec(0); };
    std::function<Mat(const Vec &)> eq_jac, iq_jac;
    std::function<Mat(const Vec &, const Vec &, const Vec &)> curvature; // of the constraints
    Index rows_e = 0, rows_i = 0;
    mutable int calls = 0; // of either constraint block
    int poisoned_call = -1;

    explicit Model(Vec x0, double bound = kInf)
        : lo(Vec::Constant(x0.size(), -bound)), up(Vec::Constant(x0.size(), bound)),
          start(std::move(x0)) {
        const Index cols = start.size();
        eq_jac = iq_jac = [cols](const Vec &) { return Mat(0, cols); };
        curvature = [cols](const Vec &, const Vec &, const Vec &) {
            return Mat(Mat::Zero(cols, cols));
        };
    }
    Index n() const override { return start.size(); }
    Index me() const override { return rows_e; }
    Index mi() const override { return rows_i; }
    const Vec &lower() const override { return lo; }
    const Vec &upper() const override { return up; }
    Vec start_point() const override { return start; }
    double eval_f(const Vec &x) const override {
        return x(0) < blind_below || std::abs(x(0) - blind_at) <= 1e-7
                   ? std::numeric_limits<double>::quiet_NaN()
                   : 0.5 * weight * x.squaredNorm();
    }
    Vec eval_grad(const Vec &x) const override { return weight * x; }
    Vec eval_ce(const Vec &x) const override { return eq(x); }
    Vec eval_ci(const Vec &x) const override {
        Vec c = iq(x);
        if (++calls == poisoned_call) {
            c.setConstant(std::numeric_limits<double>::quiet_NaN());
        }
        return c;
    }
    SpMatRM eval_jac_e(const Vec &x) const override { return stored(eq_jac(x)); }
    SpMatRM eval_jac_i(const Vec &x) const override { return stored(iq_jac(x)); }
    SpMatRM eval_hess(const Vec &x, double s, const Vec &le, const Vec &li) const override {
        const Mat h = Mat(curvature(x, le, li)) + s * weight * Mat::Identity(n(), n());
        SpMatRM out(n(), n());
        for (Index r = 0; r < n(); ++r) {
            for (Index c = r; c < n(); ++c) {
                out.insert(r, c) = h(r, c);
            }
        }
        out.makeCompressed();
        return out;
    }

  private:
    static SpMatRM stored(const Mat &a) {
        SpMatRM out(a.rows(), a.cols());
        for (Index r = 0; r < a.rows(); ++r) {
            for (Index c = 0; c < a.cols(); ++c) {
                out.insert(r, c) = a(r, c);
            }
        }
        out.makeCompressed();
        return out;
    }
};

SqpResult solve(const Model &m, const SqpOptions &opts = {}) {
    SqpSolver solver(opts);
    return solver.solve(detail::problem_ref(m), m.start_point());
}
bool says(const SqpResult &r, const std::string &words) {
    return r.message.find(words) != std::string::npos;
}
constexpr const char *kCertified =
    "locally infeasible (certified: the constraints linearized at the returned point have no "
    "solution within the variable bounds; if the constraints are nonlinear, the problem may still "
    "have a feasible point, and another start point may find it";
constexpr const char *kStationary =
    "locally infeasible (uncertified: restoration reached a stationary point of the infeasibility "
    "measure, to first order within the tolerance; it was not proved, with a margin for rounding "
    "errors, that the constraints linearized at the returned point have no solution within the "
    "variable bounds";
constexpr const char *kStillOpen = "; the problem may still have a feasible point)";

/// 1 - x/1e7 <= 0 from 0: feasible (x = 1e7), with a slope below the phase's tolerance, and small
/// against the violation too (relative_end_test.h).
Model small_slope(double bound = kInf) {
    Model m(Vec::Zero(1), bound);
    m.rows_i = 1;
    m.iq = [](const Vec &x) { return Vec{{1.0 - 1e-7 * x(0)}}; };
    m.iq_jac = [](const Vec &) { return Mat{{-1e-7}}; };
    return m;
}

TEST(InfeasibilityFlag, AFeasibleProblemWithASmallSlopeIsNotCertified) {
    const SqpResult r = solve(small_slope());
    ASSERT_EQ(r.status, SolveStatus::kInfeasible) << "the premise: the solve stops at the start";
    EXPECT_FALSE(r.infeasibility_certified);
    EXPECT_EQ(r.stop_reason, StopReason::kNone);
    EXPECT_TRUE(says(r, kStationary)) << r.message;
    // The solutions begin at 1e7.
    EXPECT_TRUE(says(r, "; every solution of these linearized constraints within the bounds "
                        "moves at least one variable by more than 9.99e+06 from the returned "
                        "point, in a direction in which it has no bound"))
        << r.message;
    EXPECT_NE(r.infeasibility_second_order, SecondOrderCheckState::kNotRun);
}

TEST(InfeasibilityFlag, TheSameRowUnderARealBoundIsCertified) {
    const SqpResult r = solve(small_slope(1e5));
    ASSERT_EQ(r.status, SolveStatus::kInfeasible);
    EXPECT_TRUE(r.infeasibility_certified);
    EXPECT_TRUE(says(r, kCertified)) << r.message;
    EXPECT_FALSE(says(r, "moves at least one variable")) << r.message;
    EXPECT_FALSE(says(r, kStillOpen)) << r.message;
}

TEST(InfeasibilityFlag, AFlatFeasibleRowWithinWideBoundsIsNotCertified) {
    // c x = 1 with |x| <= 1e10 holds at x = 1/c, between 2e6 and 1e9 here: inside the bounds.
    for (const double c : {5e-7, 1e-7, 1e-9}) {
        for (const bool scaled : {false, true}) {
            Model m(Vec::Zero(1), 1e10);
            m.weight = 1e-12;
            m.rows_e = 1;
            m.eq = [c](const Vec &x) { return Vec{{c * x(0) - 1.0}}; };
            m.eq_jac = [c](const Vec &) { return Mat{{c}}; };
            SqpOptions opts;
            opts.row_scaling = scaled;
            const SqpResult r = solve(m, opts);
            // Known defect: the status is kInfeasible today, wrong as well, so it is not asserted.
            EXPECT_FALSE(r.infeasibility_certified) << "c = " << c << ", row scaling " << scaled
                                                    << ", x = " << r.x(0) << ": " << r.message;
        }
    }
}

TEST(InfeasibilityFlag, TheRowsAreTheCallersOnAScaledSolve) {
    for (const bool rows : {true, false}) {
        SCOPED_TRACE(rows ? "row scaling" : "column scaling");
        SqpOptions opts;
        opts.row_scaling = rows;
        opts.column_scaling = rows ? SqpColumnScaling::kOff : SqpColumnScaling::kAlways;
        const auto two_rows = [](double bound) {
            Model m = small_slope(bound); // and a second row, x <= 1e9, so that rows differ
            m.rows_i = 2;
            m.iq = [](const Vec &x) { return Vec{{1.0 - 1e-7 * x(0), 1e3 * (x(0) - 1e9)}}; };
            m.iq_jac = [](const Vec &) { return Mat{{-1e-7}, {1e3}}; };
            return m;
        };
        const SqpResult feasible = solve(two_rows(kInf), opts);
        ASSERT_EQ(feasible.status, SolveStatus::kInfeasible) << feasible.message;
        EXPECT_FALSE(feasible.infeasibility_certified) << feasible.message;
        EXPECT_TRUE(says(feasible, "more than 9.99e+06")) << feasible.message;
        const SqpResult infeasible = solve(two_rows(1e5), opts);
        ASSERT_EQ(infeasible.status, SolveStatus::kInfeasible);
        EXPECT_TRUE(infeasible.infeasibility_certified) << infeasible.message;
        EXPECT_TRUE(rows ? infeasible.scaling.active : infeasible.scaling.columns_active)
            << "the premise: the solve ran scaled";
    }
}

TEST(InfeasibilityFlag, ANonFiniteLastEvaluationOfAScaledSolveIsNoProof) {
    const auto scaled_pair = [] {
        Model m(Vec::Constant(1, 0.5), 10.0);
        m.rows_i = 2; // 1e4 (x + 1) <= 0 and 2 - x <= 0
        m.iq = [](const Vec &x) { return Vec{{1e4 * (x(0) + 1.0), 2.0 - x(0)}}; };
        m.iq_jac = [](const Vec &) { return Mat{{1e4}, {-1.0}}; };
        return m;
    };
    SqpOptions opts;
    opts.row_scaling = true;
    const Model clean = scaled_pair();
    const SqpResult r = solve(clean, opts);
    ASSERT_EQ(r.status, SolveStatus::kInfeasible);
    ASSERT_TRUE(r.scaling.active);
    EXPECT_TRUE(r.infeasibility_certified) << r.message;
    // The last evaluation is the one in the caller's units at the returned point. Where it fails,
    // nothing is known about the constraints there, and the verdict goes with the proof.
    Model poisoned = scaled_pair();
    poisoned.poisoned_call = clean.calls;
    const SqpResult p = solve(poisoned, opts);
    EXPECT_EQ(poisoned.calls, clean.calls);
    EXPECT_EQ(p.status, SolveStatus::kNumericalError) << p.message;
    EXPECT_EQ(p.stop_reason, StopReason::kNonFiniteIterate);
    EXPECT_FALSE(p.infeasibility_certified);
}

TEST(InfeasibilityFlag, ContradictoryLinearRowsWithBounds) {
    Model m(Vec::Constant(2, 0.3), 10.0);
    m.rows_e = 2; // x1 + x2 = 1 and = 2
    m.eq = [](const Vec &x) { return Vec{{x(0) + x(1) - 1.0, x(0) + x(1) - 2.0}}; };
    m.eq_jac = [](const Vec &) { return Mat{{1.0, 1.0}, {1.0, 1.0}}; };
    const SqpResult r = solve(m);
    ASSERT_EQ(r.status, SolveStatus::kInfeasible);
    EXPECT_TRUE(r.infeasibility_certified) << r.message;
}

TEST(InfeasibilityFlag, ContradictoryLinearRowsWithoutBoundsCanStayUnproved) {
    // 3x <= 3 and 7x >= 14: infeasible. Weights that cancel the slopes exactly exist near (1, 3/7),
    // for example 0x1.ffffffffffffcp-1 and 0x1.b6db6db6db6d8p-2, but the returned ones do not, and
    // neither do the two roundings of them that are tried: no proof is found.
    Model m(Vec::Zero(1));
    m.rows_i = 2;
    m.iq = [](const Vec &x) { return Vec{{3.0 * x(0) - 3.0, 14.0 - 7.0 * x(0)}}; };
    m.iq_jac = [](const Vec &) { return Mat{{3.0}, {-7.0}}; };
    const SqpResult r = solve(m);
    ASSERT_EQ(r.status, SolveStatus::kInfeasible);
    EXPECT_FALSE(r.infeasibility_certified);
    EXPECT_TRUE(says(r, "; every solution of these linearized constraints within the bounds "
                        "moves at least one variable by more than "))
        << r.message;
}

/// x^2 + 1 <= 0: infeasible.
Model square_plus_one(double x0, double bound) {
    Model m(Vec::Constant(1, x0), bound);
    m.rows_i = 1;
    m.iq = [](const Vec &x) { return Vec{{x(0) * x(0) + 1.0}}; };
    m.iq_jac = [](const Vec &x) { return Mat{{2.0 * x(0)}}; };
    m.curvature = [](const Vec &, const Vec &, const Vec &li) { return Mat{{2.0 * li(0)}}; };
    return m;
}

TEST(InfeasibilityFlag, ACurvedInfeasibleProblemNeedsBoundsOrAnExactZeroSlope) {
    for (const double x0 : {0.0, 0.3, 1.0, 7.7}) {
        SCOPED_TRACE(x0);
        const SqpResult bounded = solve(square_plus_one(x0, 1e3));
        ASSERT_EQ(bounded.status, SolveStatus::kInfeasible);
        EXPECT_TRUE(bounded.infeasibility_certified) << bounded.message;
        const SqpResult free = solve(square_plus_one(x0, kInf));
        ASSERT_EQ(free.status, SolveStatus::kInfeasible);
        EXPECT_EQ(free.infeasibility_certified, free.x(0) == 0.0) << free.message;
    }
}

TEST(InfeasibilityFlag, SpeaksOfTheLinearizationAndNotOfTheProblem) {
    // xyz = 1 is feasible ((1, 1, 1)), but from (1, 0, 1) the solve ends at the origin, where the
    // linearization is -1 = 0. The flag is true, and that is its meaning. The bounds keep the test
    // from needing slopes that are exactly 0: a point near the origin has the same answer.
    Model m(Vec{{1.0, 0.0, 1.0}}, 2.0);
    m.weight = 2.0;
    m.rows_e = 1;
    m.eq = [](const Vec &x) { return Vec{{x(0) * x(1) * x(2) - 1.0}}; };
    m.eq_jac = [](const Vec &x) { return Mat{{x(1) * x(2), x(0) * x(2), x(0) * x(1)}}; };
    m.curvature = [](const Vec &x, const Vec &le, const Vec &) {
        return Mat{{0.0, le(0) * x(2), le(0) * x(1)},
                   {le(0) * x(2), 0.0, le(0) * x(0)},
                   {le(0) * x(1), le(0) * x(0), 0.0}};
    };
    const SqpResult r = solve(m);
    ASSERT_EQ(r.status, SolveStatus::kInfeasible) << "the premise: the solve ends there";
    EXPECT_LE(r.x.lpNorm<Eigen::Infinity>(), 1e-6);
    EXPECT_TRUE(r.infeasibility_certified) << r.message;
    EXPECT_TRUE(says(r, kCertified)) << "the message says what is left open: " << r.message;
}

/// 3 - 3x + s <= 0, twice 1.45x + x^2/4 + s <= 0 and t (1.3x + x^2) <= 0 from 0.5. For x in (0, 1)
/// the sum of the violations has the derivative -0.1 + x + t (1.3 + 2x), so it is least at
/// x = (0.1 - 1.3t) / (1 + 2t), near 0.1 for a small t >= 0. The largest violation there is near
/// 2.7 + s; between 0.5 and 1.4, where restoration is entered, it is less than 2.6 + s.
Model worse_where_the_sum_is_least(double bound, double t, double s = 0.0) {
    Model m(Vec::Constant(1, 0.5), bound);
    m.weight = 1e-3;
    m.rows_i = 4;
    m.iq = [t, s](const Vec &x) {
        const double q = 1.45 * x(0) + 0.25 * x(0) * x(0) + s;
        return Vec{{3.0 - 3.0 * x(0) + s, q, q, t * (1.3 * x(0) + x(0) * x(0))}};
    };
    m.iq_jac = [t](const Vec &x) {
        const double dq = 1.45 + 0.5 * x(0);
        return Mat{{-3.0}, {dq}, {dq}, {t * (1.3 + 2.0 * x(0))}};
    };
    m.curvature = [t](const Vec &, const Vec &, const Vec &li) {
        return Mat{{0.5 * (li(1) + li(2)) + 2.0 * t * li(3)}};
    };
    return m;
}

/// The proximity term moves the phase's answer a little, so that the first-order test refuses it.
SqpOptions with_proximity(double weight = 1e-2) {
    SqpOptions opts;
    opts.experimental.set<experimental::SqpRestorationProximity>(weight);
    return opts;
}

TEST(InfeasibilityFlag, AnUnprovedExitStillReturnsTheRestoredPoint) {
    // Free, and all four rows have weight 1: a proof needs slopes that add up to exactly 0, and the
    // last one, near 1.5e-3, has bits far below those of the others.
    const Model m = worse_where_the_sum_is_least(kInf, 1e-3);
    const SqpResult entry = solve(m, with_proximity());
    const SqpResult r = solve(m);
    ASSERT_EQ(r.status, SolveStatus::kInfeasible);
    ASSERT_FALSE(r.infeasibility_certified) << "the premise: no proof";
    ASSERT_LT(entry.feasibility, r.feasibility) << "the premise: the entry point is the better one";
    // A point that passed the first-order test is returned all the same, proved or not. For
    // t = 1e-3 it is x = 0.0987 / 1.002 = 0.098503, and 3 - 3x = 2.704491 there.
    EXPECT_NEAR(r.x(0), 0.098503, 1e-5);
    EXPECT_NEAR(r.feasibility, 2.704491, 1e-4);
    EXPECT_NE(r.infeasibility_second_order, SecondOrderCheckState::kNotRun);
    EXPECT_TRUE(says(r, kStationary)) << r.message;
    EXPECT_TRUE(says(r, kStillOpen)) << r.message;
}

TEST(InfeasibilityFlag, NothingIsClaimedWhenTheEntryPointIsPutBack) {
    const Model m = worse_where_the_sum_is_least(10.0, 0.0);
    const SqpResult plain = solve(m);
    ASSERT_EQ(plain.status, SolveStatus::kInfeasible);
    EXPECT_NEAR(plain.x(0), 0.1, 1e-5);
    EXPECT_TRUE(plain.infeasibility_certified) << plain.message;

    // The first-order test refuses the phase's answer, and the no-worse rule returns the entry
    // point. The flag speaks only of a point that the phase reached.
    SqpSolver solver(with_proximity());
    const Model first = small_slope(); // leaves a distance behind in the solver object
    const SqpResult before = solver.solve(detail::problem_ref(first), first.start_point());
    ASSERT_TRUE(says(before, "moves at least one variable")) << before.message;
    const SqpResult r = solver.solve(detail::problem_ref(m), m.start_point());
    ASSERT_EQ(r.status, SolveStatus::kNumericalError);
    ASSERT_GT(r.x(0), 0.4) << "the premise: the entry point is back";
    ASSERT_LT(r.feasibility, plain.feasibility) << "the premise: it is the better one";
    EXPECT_EQ(r.stop_reason, StopReason::kRestorationNoClaim);
    EXPECT_FALSE(r.infeasibility_certified);
    EXPECT_EQ(r.infeasibility_second_order, SecondOrderCheckState::kNotRun);
    EXPECT_TRUE(says(r, "the slope of the total violation is not zero")) << r.message;
    EXPECT_FALSE(says(r, "moves at least one variable")) << r.message;
}

TEST(InfeasibilityFlag, TheRowsOfTheRestoredPointProveNothingAboutTheEntryPoint) {
    // As above with s = 1 and 0 <= x <= 1: each of the first three linearized rows is at least 0.99
    // in the whole box, so any positive weight on one of them would be a proof, taken from rows
    // that do not belong to the returned point.
    Model m = worse_where_the_sum_is_least(1.0, 0.0, 1.0);
    m.lo.setZero();
    const SqpResult plain = solve(m);
    ASSERT_EQ(plain.status, SolveStatus::kInfeasible);
    EXPECT_NEAR(plain.x(0), 0.1, 1e-5);
    EXPECT_TRUE(plain.infeasibility_certified) << plain.message;
    // Entered at k, the phase with the proximity weight w = 0.01 stops at (0.1 + w k) / (1 + w):
    // not above 0.11 / 1.01 < 0.109 for any k in [0, 1]. A point beyond that is the entry point.
    const SqpResult r = solve(m, with_proximity(0.01));
    // The end test refuses the phase's point, whose slope is that of the proximity term. The phase
    // then goes on until it gives up or its subproblem comes up again. Both end it as converged.
    ASSERT_EQ(r.status, SolveStatus::kNumericalError) << r.message;
    ASSERT_EQ(r.stop_reason, StopReason::kRestorationNoClaim) << r.message;
    ASSERT_GT(r.x(0), 0.12) << "the premise: the entry point is back";
    ASSERT_LT(r.feasibility, plain.feasibility) << "the premise: it is the better one";
    EXPECT_EQ(r.infeasibility_second_order, SecondOrderCheckState::kNotRun);
    EXPECT_FALSE(r.infeasibility_certified) << r.message;
}

TEST(InfeasibilityFlag, ARestoredPointThatFailsTheFirstOrderTestIsNoVerdict) {
    // x^2 + 1 <= 0 with the proximity term w/2 (d (x - k))^2, k the point where restoration is
    // entered and d = min(1, 1/|k|). The phase stops at x = w d^2 k / (2 + w d^2), between 0 and k,
    // so x is the better point and is returned. For w = 0.1 its slope 2|x| is at most
    // 0.2 / 2.1 < 0.0953 (at |k| = 1), and above 1e-5, ten times the tolerance, from |k| = 1.1e-4
    // on. Within |z| <= 5 the constraint linearized there has no solution, but the proof is tried
    // only behind the verdict.
    for (const double bound : {5.0, kInf}) {
        SCOPED_TRACE(bound);
        const SqpResult r = solve(square_plus_one(0.3, bound), with_proximity(0.1));
        EXPECT_EQ(r.status, SolveStatus::kNumericalError);
        EXPECT_EQ(r.stop_reason, StopReason::kRestorationNoClaim);
        const double x = std::abs(r.x(0));
        ASSERT_GT(2.0 * x, 1e-5) << "the premise: not a stationary point";
        ASSERT_LT(2.0 * x, 0.1);
        EXPECT_EQ(r.infeasibility_second_order, SecondOrderCheckState::kNotRun);
        EXPECT_FALSE(r.infeasibility_certified) << r.message;
        EXPECT_TRUE(says(r, "the slope of the total violation is not zero")) << r.message;
        EXPECT_FALSE(says(r, "moves at least one variable")) << r.message;
    }
}

TEST(InfeasibilityFlag, ARefutedPointIsNotCertifiedAlthoughItsLinearizationIsInfeasible) {
    // 1 - x^2 <= 0 at 0: the linearization reads 1 <= 0, but the violation has a maximum there,
    // which the second-order check sees. 1e4 (x - 50) <= 0 makes the row scaling act.
    Model m(Vec::Zero(1), 100.0);
    m.weight = 1e-3;
    m.rows_i = 2;
    m.iq = [](const Vec &x) { return Vec{{1.0 - x(0) * x(0), 1e4 * (x(0) - 50.0)}}; };
    m.iq_jac = [](const Vec &x) { return Mat{{-2.0 * x(0)}, {1e4}}; };
    m.curvature = [](const Vec &, const Vec &, const Vec &li) { return Mat{{-2.0 * li(0)}}; };
    for (const bool scaled : {false, true}) {
        SCOPED_TRACE(scaled);
        SqpOptions opts;
        opts.advanced.max_restoration_escapes = 0;
        opts.row_scaling = scaled;
        const SqpResult r = solve(m, opts);
        ASSERT_EQ(r.status, SolveStatus::kNumericalError) << r.message;
        ASSERT_EQ(r.stop_reason, StopReason::kRestorationSecondOrderRefuted) << r.message;
        ASSERT_EQ(r.x(0), 0.0);
        EXPECT_EQ(r.scaling.active, scaled);
        EXPECT_FALSE(r.infeasibility_certified);
        EXPECT_EQ(r.infeasibility_second_order, SecondOrderCheckState::kRefuted);
    }
}

/// A point at which the statement of the infeasible exit holds, with every kind of row in it:
/// violated, satisfied with a price inside its interval, and slack. x3 is on its lower bound.
struct ExitPoint {
    Vec x{{0.5, 0.5, 0.0}};
    Vec lo = Vec::Zero(3), up = Vec::Ones(3);
    Vec ce{{3.0, 0.0}}, ci{{2.0, -1.0, 0.0}};
    Mat je{{1.0, 0.0, 1.0}, {0.0, 1.0, 0.0}},
        ji{{-1.0, 0.0, 0.0}, {1.0, 1.0, 0.0}, {0.0, -1.0, 0.0}};
    Vec lambda_e{{1.0, 0.25}}, lambda_i{{1.0, 0.0, 0.25}};
    Vec z{{0.0, 0.0, 1.0}};
    std::optional<Vec> column_factors;

    detail::InfeasibleExitFault fault() const {
        detail::NlpEval rows;
        rows.ce = ce;
        rows.ci = ci;
        rows.Je = je.sparseView();
        rows.Ji = ji.sparseView();
        return detail::infeasible_exit_fault(rows, x, lo, up, lambda_e, lambda_i, z, 1e-6, 1e-7,
                                             column_factors ? &*column_factors : nullptr);
    }
};
using Fault = detail::InfeasibleExitFault;

TEST(InfeasibleExit, HoldsAtAStationaryPointOfTheTotalViolation) {
    EXPECT_EQ(ExitPoint().fault(), Fault::kNone);
}

TEST(InfeasibleExit, NeedsARowBeyondTwiceTheTolerance) {
    // Within 2e-6 a row counts as satisfied, and any price of its interval will do. And the priced
    // violation must exceed one tolerance for every unit of price: 2.5e-6 for the prices here.
    const auto expected = [](double c) {
        return c < 2e-6 ? Fault::kNoViolation : c < 2.5e-6 ? Fault::kSlopeOfRest : Fault::kNone;
    };
    for (const double c : {1.9e-6, 2.1e-6, 2.6e-6}) {
        ExitPoint p;
        p.ce(0) = c;
        p.ci(0) = 0.0;
        EXPECT_EQ(p.fault(), expected(c));
        ExitPoint q;
        q.ce(0) = 0.0;
        q.ci(0) = c;
        EXPECT_EQ(q.fault(), expected(c));
    }
}

TEST(InfeasibleExit, AnEqualityPriceIsTheSignOfItsResidual) {
    for (const double c : {3.0, -3.0}) { // 0 is what a row gets that was left out
        for (const double price : {0.0, 1.0, -1.0}) {
            ExitPoint p;
            p.ce(1) = c;
            p.lambda_e(1) = price;
            p.lambda_i(2) = 0.0;
            p.je(1, 1) = 0.0; // the slope does not notice
            EXPECT_EQ(p.fault(), price * c == 3.0 ? Fault::kNone : Fault::kRowMultipliers)
                << c << " " << price;
        }
    }
    ExitPoint p;
    p.je(1, 1) = 0.0;
    p.lambda_i(2) = 0.0;
    for (const double side : {1.0, -1.0}) { // a satisfied row
        p.lambda_e(1) = side * (1.0 + 5e-8);
        EXPECT_EQ(p.fault(), Fault::kNone);
        p.lambda_e(1) = side * (1.0 + 2e-7);
        EXPECT_EQ(p.fault(), Fault::kRowMultipliers);
    }
    p.ce(1) = 3.0;
    p.lambda_e(1) = 1.0 - 2e-7;
    EXPECT_EQ(p.fault(), Fault::kRowMultipliers);
}

TEST(InfeasibleExit, AnInequalityPriceIsOneWhereViolatedAndZeroWhereSlack) {
    const auto with = [](Index row, double c, double price) {
        ExitPoint p;
        p.lambda_e(1) = 0.0;
        p.lambda_i(2) = 0.0;
        p.ji.row(row).setZero(); // the slope does not notice
        p.je(0, 0) = row == 0 ? 0.0 : 1.0;
        p.ci(row) = c;
        p.lambda_i(row) = price;
        return p.fault();
    };
    EXPECT_EQ(with(0, 2.0, 1.0), Fault::kNone);
    EXPECT_EQ(with(0, 2.0, 0.0), Fault::kRowMultipliers);
    EXPECT_EQ(with(0, 2.0, 1.0 - 2e-7), Fault::kRowMultipliers);
    EXPECT_EQ(with(2, 0.0, 1.0 + 5e-8), Fault::kNone);
    EXPECT_EQ(with(2, 0.0, 1.0 + 2e-7), Fault::kRowMultipliers);
    EXPECT_EQ(with(2, 0.0, -1e-12), Fault::kRowMultipliers);
    // Slack: price times slack.
    EXPECT_EQ(with(1, -1.0, 5e-8), Fault::kNone);
    EXPECT_EQ(with(1, -1000.0, 5e-8), Fault::kRowMultipliers);
}

TEST(InfeasibleExit, TheSlopeIsZeroUpToTheBounds) {
    ExitPoint p;
    p.je(0, 0) = 1.0 + 2e-7;
    EXPECT_EQ(p.fault(), Fault::kSlope);
    p.je(0, 0) = 1.0 + 5e-8;
    EXPECT_EQ(p.fault(), Fault::kNone);
    // On its lower bound a variable stops a violation that falls downwards, not upwards.
    ExitPoint up;
    up.je(0, 2) = -1.0;
    up.z(2) = -1.0;
    EXPECT_EQ(up.fault(), Fault::kSlope);
    up.x(2) = 1.0;
    EXPECT_EQ(up.fault(), Fault::kNone);
    // The bound prices are returned too, and are what is left of the slope.
    for (const double z : {0.5, 1.0 + 2e-7, 1.0 - 2e-7}) {
        ExitPoint price;
        price.z(2) = z;
        EXPECT_EQ(price.fault(), Fault::kBoundPrices) << z;
    }
    ExitPoint both; // a slope that is not zero is said first
    both.je(0, 0) = 1.0 + 2e-7;
    both.z(2) = 0.5;
    EXPECT_EQ(both.fault(), Fault::kSlope);
}

TEST(InfeasibleExit, AScaledSolveIsJudgedByTheRuleOfTheConvergenceTest) {
    // The tolerance is 1e-7 in the caller's units: a slope in the solve's columns is the caller's
    // times the column's factor. Terms of 1e3 that nearly cancel are no excuse.
    ExitPoint p;
    p.ce(0) = 300.0; // large enough for a slope of 5e-5 to be small against it
    p.je(0, 0) = 1e3 + 5e-5;
    p.ji(0, 0) = -1e3;
    EXPECT_EQ(p.fault(), Fault::kSlope);
    p.column_factors = Vec::Ones(3);
    EXPECT_EQ(p.fault(), Fault::kSlope);
    (*p.column_factors)(0) = 0x1p10; // 4.9e-8 in the caller's units
    EXPECT_EQ(p.fault(), Fault::kNone);
    ExitPoint q;
    q.je(0, 0) = 1.0 + 5e-8;
    EXPECT_EQ(q.fault(), Fault::kNone);
    q.column_factors = Vec::Ones(3);
    (*q.column_factors)(0) = 0x1p-10; // 5.1e-5 in the caller's units
    EXPECT_EQ(q.fault(), Fault::kSlope);
}

// x^2 - 1 = 0 in |x| <= 100 at x = 0.001: the linearized row needs a step of 500, so it has no
// solution in the box, and that can be proved. The slope of the violation is 0.002 all the same,
// and x = 1 is feasible: the proof does not stand in for the slope.
TEST(InfeasibleExit, ALinearizationWithoutASolutionDoesNotReplaceTheSlope) {
    detail::NlpEval rows;
    const double x = 1e-3;
    rows.ce = Vec::Constant(1, x * x - 1.0);
    rows.ci = Vec(0);
    rows.Je = Mat::Constant(1, 1, 2.0 * x).sparseView();
    rows.Ji = SpMatRM(0, 1);
    const Vec at = Vec::Constant(1, x), lo = Vec::Constant(1, -100.0), up = -lo;
    ASSERT_TRUE(detail::prove_linearized_infeasible(at, detail::linearized_rows(at, rows), lo, up,
                                                    Vec::Constant(1, -1.0), Vec(0), kInf)
                    .proved);
    for (const double d : {1.0, 0x1p-12}) { // the caller's units, and a column that hides the slope
        detail::NlpEval scaled = rows;
        scaled.Je = Mat::Constant(1, 1, 2.0 * x * d).sparseView();
        const Vec factors = Vec::Constant(1, d);
        EXPECT_EQ(detail::infeasible_exit_fault(scaled, at / d, lo / d, up / d,
                                                Vec::Constant(1, -1.0), Vec(0), Vec::Zero(1), 1e-6,
                                                1e-6, d == 1.0 ? nullptr : &factors),
                  Fault::kSlope)
            << d;
    }
}

TEST(InfeasibleExit, TheSlopeMustBeSmallAgainstTheViolationToo) {
    ExitPoint p; // the slope 5e-8 of x(0) passes the tolerance 1e-7, over the way 0.5 to a bound
    p.je(0, 0) = 1.0 + 5e-8;
    EXPECT_EQ(p.fault(), Fault::kNone);
    p.ce(0) = p.ci(0) = 5e-3;
    EXPECT_EQ(p.fault(), Fault::kSlopeOfRest);
    p.lo(0) = 0.5; // the way is closed
    EXPECT_EQ(p.fault(), Fault::kNone);
}

TEST(InfeasibleExit, AValueThatIsNotFiniteOrMissingIsNoClaim) {
    const double nan = std::numeric_limits<double>::quiet_NaN();
    const std::vector<std::function<void(ExitPoint &)>> spoil = {
        [&](ExitPoint &p) { p.x(1) = nan; },
        [&](ExitPoint &p) { p.ce(1) = nan; },
        [&](ExitPoint &p) { p.ci(1) = -kInf; },
        [&](ExitPoint &p) { p.je(1, 1) = nan; },
        [&](ExitPoint &p) { p.ji(0, 1) = kInf; },
        [&](ExitPoint &p) { p.lambda_e(1) = nan; },
        [&](ExitPoint &p) { p.lambda_i(1) = nan; },
        [&](ExitPoint &p) { p.z(0) = nan; },
        [](ExitPoint &p) { p.lambda_e = Vec::Ones(1); },
        [](ExitPoint &p) { p.lambda_i = Vec::Ones(2); },
        [](ExitPoint &p) { p.z = Vec::Zero(2); },
        [](ExitPoint &p) { p.lo = Vec::Zero(2); },
        [](ExitPoint &p) { p.up = Vec::Ones(2); },
        [](ExitPoint &p) { p.je = Mat::Zero(1, 3); },
        [](ExitPoint &p) { p.ji = Mat::Zero(3, 2); },
    };
    for (std::size_t k = 0; k < spoil.size(); ++k) {
        ExitPoint p;
        spoil[k](p);
        EXPECT_EQ(p.fault(), Fault::kNotMeasured) << k;
    }
}

/// x - 2 = 0, 2x - 4 = 0 and 2x - x^2 <= 0 for |x| <= 4, from -3: feasible at 2. The solve drops
/// the second equality, which depends on the first. At 0 the sum of the other two violations has a
/// minimum, and the sum of all three still falls towards 2.
Model feasible_with_a_dependent_row() {
    Model m(Vec::Constant(1, -3.0), 4.0);
    m.weight = 0.0;
    m.rows_e = 2;
    m.rows_i = 1;
    m.eq = [](const Vec &x) { return Vec{{x(0) - 2.0, 2.0 * x(0) - 4.0}}; };
    m.eq_jac = [](const Vec &) { return Mat{{1.0}, {2.0}}; };
    m.iq = [](const Vec &x) { return Vec{{2.0 * x(0) - x(0) * x(0)}}; };
    m.iq_jac = [](const Vec &x) { return Mat{{2.0 - 2.0 * x(0)}}; };
    m.curvature = [](const Vec &, const Vec &, const Vec &li) { return Mat{{-2.0 * li(0)}}; };
    return m;
}

TEST(InfeasibleExit, IsRefusedAtAPointThatOnlyTheRetainedRowsMakeStationary) {
    // Wherever the iteration limit cuts the solve, the point 0 is never called infeasible.
    const Model m = feasible_with_a_dependent_row();
    int refused = 0;
    for (int cap = 1; cap <= 12; ++cap) {
        SCOPED_TRACE(cap);
        SqpOptions opts;
        opts.common.max_iterations = cap;
        const SqpResult r = solve(m, opts);
        EXPECT_NE(r.status, SolveStatus::kInfeasible) << r.message;
        EXPECT_FALSE(r.infeasibility_certified);
        if (r.stop_reason != StopReason::kRestorationNoClaim) {
            continue;
        }
        ++refused;
        EXPECT_EQ(r.status, SolveStatus::kNumericalError);
        EXPECT_EQ(r.infeasibility_second_order, SecondOrderCheckState::kNotRun);
        EXPECT_EQ(r.equality_basis.dropped_rows.size(), 1u) << "the premise";
        EXPECT_NEAR(r.x(0), 0.0, 1e-6);
        EXPECT_TRUE(says(r, "a constraint that was set aside as dependent is violated, and no "
                            "iterations were left to go on over all constraints"))
            << r.message;
    }
    EXPECT_GT(refused, 0) << "the premise: a limit that ends the solve at that point";
}

/// (1000 + 1e-4) x + 100 <= 0 and 100 - 1000 x <= 0 from 0.5, which contradict each other; x >= 0
/// if bounded. The slope of the total violation is 1e-4 between -0.1 and 0.1, small against the 200
/// that is left.
Model nearly_cancelling_slopes(bool bounded) {
    Model m(Vec::Constant(1, 0.5));
    if (bounded) {
        m.lo.setZero();
    }
    m.rows_i = 2;
    m.iq = [](const Vec &x) { return Vec{{(1e3 + 1e-4) * x(0) + 100.0, -1e3 * x(0) + 100.0}}; };
    m.iq_jac = [](const Vec &) { return Mat{{1e3 + 1e-4}, {-1e3}}; };
    return m;
}

TEST(InfeasibleExit, OnlyTheIterationLimitIsNamedAsTheIterationLimit) {
    const std::string limit = "no iterations were left";
    // A stop on the phase's last row also keeps it from going on over the row that was set aside.
    int stopped = 0;
    for (int stop_at = 1; stop_at <= 12; ++stop_at) {
        SCOPED_TRACE(stop_at);
        const Model m = feasible_with_a_dependent_row();
        SqpSolver solver;
        int rows = 0;
        solver.set_iteration_callback(
            [&](const IterationEvent &ev) {
                return ev.sqp->depth > 0 && ++rows == stop_at ? CallbackAction::kStop
                                                              : CallbackAction::kContinue;
            },
            kDefaultIterationPayload, CallbackScope::kIncludeRestoration);
        const SqpResult r = solver.solve(detail::problem_ref(m), m.start_point());
        EXPECT_NE(r.status, SolveStatus::kInfeasible) << r.message;
        EXPECT_FALSE(says(r, limit)) << r.message;
        stopped += says(r, "do not fit the violations of all constraints") ? 1 : 0;
    }
    EXPECT_GT(stopped, 0) << "the premise: a stop on that row";
    // And a slope that is not zero stays the reason where the limit is spent as well.
    int spent = 0;
    for (int cap = 1; cap <= 12; ++cap) {
        SCOPED_TRACE(cap);
        SqpOptions opts = with_proximity(1.0);
        opts.common.max_iterations = cap;
        const SqpResult r = solve(nearly_cancelling_slopes(false), opts);
        if (r.stop_reason == StopReason::kRestorationNoClaim) {
            EXPECT_TRUE(says(r, "the slope of the total violation is not zero")) << r.message;
            spent += r.counters.restoration_iters + r.iterations + 1 >= cap ? 1 : 0;
        }
    }
    EXPECT_GT(spent, 0) << "the premise: no iterations left";
}

TEST(InfeasibleExit, ADependentRowThatWasDroppedIsPartOfTheVerdict) {
    // From the point 0 the phase goes on over every row, and the solve ends at the solution.
    const SqpResult r = solve(feasible_with_a_dependent_row());
    EXPECT_EQ(r.status, SolveStatus::kOptimal) << r.message;
    EXPECT_NEAR(r.x(0), 2.0, 1e-6);
    EXPECT_EQ(r.equality_basis.dropped_rows, std::vector<Index>{1}) << "the premise";
    EXPECT_EQ(r.counters.restoration_entries, 1) << "the second run belongs to the same entry";
}

TEST(InfeasibleExit, ADroppedRowBringsItsWeightToTheProof) {
    // 3x = 3 and -3x = 1 contradict each other, and s x <= 0 has a small slope. Without the second
    // row the sum of the violations is least at 1, where the other two rows prove nothing. With it
    // the sum is least, 4, on a stretch from -1/3 on, and the weights -1, -1 are a proof.
    for (const double s : {3e-5, 1e-3}) {
        for (const double radius : {1.0, 10.0}) {
            SCOPED_TRACE(::testing::Message() << s << " " << radius);
            Model m(Vec::Constant(1, -0.75));
            m.weight = 2.0;
            m.rows_e = 2;
            m.rows_i = 1;
            m.eq = [](const Vec &x) { return Vec{{3.0 * x(0) - 3.0, -3.0 * x(0) - 1.0}}; };
            m.eq_jac = [](const Vec &) { return Mat{{3.0}, {-3.0}}; };
            m.iq = [s](const Vec &x) { return Vec{{s * x(0)}}; };
            m.iq_jac = [s](const Vec &) { return Mat{{s}}; };
            SqpOptions opts;
            opts.trust_region_initial = radius;
            const SqpResult r = solve(m, opts);
            ASSERT_EQ(r.status, SolveStatus::kInfeasible) << r.message;
            EXPECT_EQ(r.stop_reason, StopReason::kNone);
            EXPECT_EQ(r.equality_basis.dropped_rows.size(), 1u) << "the premise";
            EXPECT_NEAR(r.lambda(0), -1.0, 1e-6);
            EXPECT_NEAR(r.lambda(1), -1.0, 1e-6);
            EXPECT_NEAR(m.eval_ce(r.x).lpNorm<1>(), 4.0, 1e-6);
            EXPECT_TRUE(r.infeasibility_certified) << r.message;
        }
    }
}

TEST(InfeasibleExit, TheSlopeOfAScaledSolveIsReadInTheCallersUnits) {
    // 1 - 2e-6 x <= 0 holds from 5e5 on, and its slope is twice the tolerance. The second row makes
    // the column scaling act: in the scaled variable the slope is far below the tolerance.
    Model m(Vec::Zero(1));
    m.rows_i = 2;
    m.iq = [](const Vec &x) { return Vec{{1.0 - 2e-6 * x(0), 1e3 * (x(0) - 1e9)}}; };
    m.iq_jac = [](const Vec &) { return Mat{{-2e-6}, {1e3}}; };
    SqpOptions opts;
    opts.column_scaling = SqpColumnScaling::kAlways;
    const SqpResult r = solve(m, opts);
    ASSERT_TRUE(r.scaling.columns_active) << "the premise";
    EXPECT_EQ(r.status, SolveStatus::kNumericalError) << r.message;
    EXPECT_EQ(r.stop_reason, StopReason::kRestorationNoClaim);
    EXPECT_TRUE(says(r, "the slope of the total violation is not zero")) << r.message;
}

TEST(InfeasibleExit, TheMessageTellsBoundMultipliersThatDoNotFitFromASlope) {
    // A proximity term balances the slope 1e-4 at an interior point. On the bound 0, where the
    // violation is least, it takes its part of the bound multiplier, which is then not 1e-4. The
    // row scaling allows for the sizes of the two slopes, and the first-order test with a proximity
    // term does not.
    for (const bool bounded : {false, true}) {
        for (const bool scaled : {false, true}) {
            SCOPED_TRACE(::testing::Message() << bounded << " " << scaled);
            const Model m = nearly_cancelling_slopes(bounded);
            SqpOptions opts = with_proximity(bounded ? 2e-4 : 1.0);
            opts.row_scaling = scaled;
            const SqpResult r = solve(m, opts);
            EXPECT_EQ(r.scaling.active, scaled) << "the premise";
            ASSERT_EQ(r.status, SolveStatus::kNumericalError) << r.message;
            EXPECT_EQ(r.stop_reason, StopReason::kRestorationNoClaim);
            EXPECT_NEAR(r.lambda(0), 1.0, 1e-6);
            EXPECT_NEAR(r.lambda(1), 1.0, 1e-6);
            EXPECT_EQ(r.x(0) == 0.0, bounded) << "the premise: on the bound";
            EXPECT_GT(std::abs(1e-4 - r.z(0)), 1e-5) << "the premise: the multiplier is not";
            EXPECT_EQ(says(r, "the bound multipliers found do not fit the slope of the total "
                              "violation"),
                      bounded)
                << r.message;
            EXPECT_EQ(says(r, "the slope of the total violation is not zero to optimality_tol"),
                      !bounded)
                << r.message;
        }
    }
}

#if defined(HVEN_HAS_QP_KERNEL)
/// The same solve with the active-set kernel for the main subproblems. Restoration stays with the
/// walk, and the verdict is the solver's, whoever solved the subproblems before it.
SqpResult solve_with_kernel(const Model &m, const SqpOptions &opts = {}) {
    SqpSolver solver(opts);
    detail::SqpSolverAccess::impl(solver).use_active_set_kernel(true);
    SqpResult r = solver.solve(detail::problem_ref(m), m.start_point());
    const detail::MainKernelCounts &k = detail::SqpSolverAccess::impl(solver).kernel_counts();
    EXPECT_GT(k.optimal + k.inexact + k.infeasible, 0) << "the premise: the kernel has answered";
    return r;
}

TEST(InfeasibleExit, WithTheKernelADroppedRowIsPartOfTheVerdict) {
    const Model m = feasible_with_a_dependent_row();
    const SqpResult r = solve_with_kernel(m);
    EXPECT_EQ(r.status, SolveStatus::kOptimal) << r.message;
    EXPECT_NEAR(r.x(0), 2.0, 1e-6);
    EXPECT_EQ(r.equality_basis.dropped_rows, std::vector<Index>{1}) << "the premise";
    EXPECT_EQ(r.counters.restoration_entries, 1) << "the premise";
    int refused = 0;
    for (int cap = 1; cap <= 12; ++cap) {
        SCOPED_TRACE(cap);
        SqpOptions opts;
        opts.common.max_iterations = cap;
        const SqpResult cut = solve_with_kernel(m, opts);
        EXPECT_NE(cut.status, SolveStatus::kInfeasible) << cut.message;
        refused += cut.stop_reason == StopReason::kRestorationNoClaim ? 1 : 0;
    }
    EXPECT_GT(refused, 0) << "the premise: a limit that ends the solve at the point 0";
}

TEST(InfeasibleExit, WithTheKernelADroppedRowBringsItsMultiplier) {
    // 3x = 3 and -3x = 1 contradict each other; the third row has a small slope.
    Model m(Vec::Constant(1, -0.75));
    m.weight = 2.0;
    m.rows_e = 2;
    m.rows_i = 1;
    m.eq = [](const Vec &x) { return Vec{{3.0 * x(0) - 3.0, -3.0 * x(0) - 1.0}}; };
    m.eq_jac = [](const Vec &) { return Mat{{3.0}, {-3.0}}; };
    m.iq = [](const Vec &x) { return Vec{{1e-3 * x(0)}}; };
    m.iq_jac = [](const Vec &) { return Mat{{1e-3}}; };
    const SqpResult r = solve_with_kernel(m);
    ASSERT_EQ(r.status, SolveStatus::kInfeasible) << r.message;
    EXPECT_EQ(r.stop_reason, StopReason::kNone);
    EXPECT_EQ(r.equality_basis.dropped_rows.size(), 1u) << "the premise";
    EXPECT_NEAR(r.lambda(0), -1.0, 1e-6);
    EXPECT_NEAR(r.lambda(1), -1.0, 1e-6);
    EXPECT_TRUE(r.infeasibility_certified) << r.message;
}
#endif // HVEN_HAS_QP_KERNEL

// NO "INFEASIBLE" AFTER A FEASIBLE POINT: once the solve has held an accepted iterate that is
// feasible within feasibility_tol in the caller's units, restoration's verdict is kStalled.

/// min 1/2 x'Hx + g'x with rows 1/2 x'Q x + a'x + b, the equalities first, each <= 0 after them.
struct Quadratic final : detail::NlpModel {
    Index rows_e = 0, rows_i = 0;
    Mat hessian;
    Vec gradient, shift, lo, up, start;
    double blind_at = kInf; // the objective is NaN where x(0) is within 1e-7 of this
    std::vector<Vec> linear;
    std::vector<Mat> square;
    Index n() const override { return gradient.size(); }
    Index me() const override { return rows_e; }
    Index mi() const override { return rows_i; }
    const Vec &lower() const override { return lo; }
    const Vec &upper() const override { return up; }
    Vec start_point() const override { return start; }
    double eval_f(const Vec &x) const override {
        return std::abs(x(0) - blind_at) <= 1e-7 ? std::numeric_limits<double>::quiet_NaN()
                                                 : 0.5 * x.dot(hessian * x) + gradient.dot(x);
    }
    Vec eval_grad(const Vec &x) const override { return hessian * x + gradient; }
    Vec rows(Index from, Index count, const Vec &x) const {
        Vec c(count);
        for (Index k = 0; k < count; ++k) {
            const auto i = static_cast<std::size_t>(from + k);
            c(k) = 0.5 * x.dot(square[i] * x) + linear[i].dot(x) + shift(from + k);
        }
        return c;
    }
    Vec eval_ce(const Vec &x) const override { return rows(0, rows_e, x); }
    Vec eval_ci(const Vec &x) const override { return rows(rows_e, rows_i, x); }
    SpMatRM jacobian(Index from, Index count, const Vec &x) const {
        SpMatRM out(count, n());
        for (Index k = 0; k < count; ++k) {
            const auto i = static_cast<std::size_t>(from + k);
            const Vec row = square[i] * x + linear[i];
            for (Index c = 0; c < n(); ++c) {
                out.insert(k, c) = row(c);
            }
        }
        out.makeCompressed();
        return out;
    }
    SpMatRM eval_jac_e(const Vec &x) const override { return jacobian(0, rows_e, x); }
    SpMatRM eval_jac_i(const Vec &x) const override { return jacobian(rows_e, rows_i, x); }
    SpMatRM eval_hess(const Vec &, double s, const Vec &le, const Vec &li) const override {
        Mat h = s * hessian;
        for (Index k = 0; k < rows_e; ++k) {
            h += le(k) * square[static_cast<std::size_t>(k)];
        }
        for (Index k = 0; k < rows_i; ++k) {
            h += li(k) * square[static_cast<std::size_t>(rows_e + k)];
        }
        SpMatRM out(n(), n());
        for (Index r = 0; r < n(); ++r) {
            for (Index c = r; c < n(); ++c) {
                out.insert(r, c) = h(r, c);
            }
        }
        out.makeCompressed();
        return out;
    }
};

Mat symmetric(Index n, const std::vector<double> &v) {
    Mat m(n, n);
    for (Index i = 0; i < n * n; ++i) {
        m(i / n, i % n) = v[static_cast<std::size_t>(i)];
    }
    return m;
}

/// One variable, the equalities x^2/2 = 4.5 and 2x = 6, and two inequalities: x = 3 is the only
/// feasible point. From 0 the main iterations stay away from it, a restoration iterate reaches it,
/// and restoration ends at -3, where 2x = 6 is violated by 12.
Quadratic feasible_at_three_only() {
    Quadratic m;
    m.rows_e = 2;
    m.rows_i = 2;
    m.hessian = Mat::Constant(1, 1, 3.0);
    m.gradient = Vec::Constant(1, 2.0);
    m.shift = Vec{{-4.5, 6.0, -1.5, -6.5}};
    m.lo = Vec::Constant(1, -kInf);
    m.up = Vec::Constant(1, kInf);
    m.start = Vec::Zero(1);
    m.linear = {Vec::Zero(1), Vec::Constant(1, -2.0), Vec::Constant(1, 2.0), Vec::Zero(1)};
    m.square = {Mat::Constant(1, 1, 1.0), Mat::Zero(1, 1), Mat::Constant(1, 1, -1.0),
                Mat::Constant(1, 1, 1.0)};
    return m;
}

/// Three variables and one inequality.
Quadratic one_row_in_a_box() {
    Quadratic m;
    m.rows_i = 1;
    m.hessian = symmetric(3, {2, 0, 0, 0, 0, 0, 0, 0, 1});
    m.gradient = Vec{{-2.0, -1.0, -1.0}};
    m.shift = Vec::Constant(1, 0.5);
    m.lo = Vec{{-kInf, -kInf, 0.0}};
    m.up = Vec{{-1.0, kInf, 2.0}};
    m.start = Vec{{-0.75, 2.25, -2.75}};
    m.linear = {Vec{{-0x1.3333333333334p-2, 0.0, -0x1.3333333333334p-2}}};
    const double q = 0x1.999999999999ap-4;
    m.square = {symmetric(3, {-q, q, 0, q, q, 0, 0, 0, 2 * q})};
    return m;
}

/// Three variables, one equality and one inequality.
Quadratic two_rows_in_a_box() {
    Quadratic m;
    m.rows_e = 1;
    m.rows_i = 1;
    m.hessian = symmetric(3, {0, 0, -1, 0, 2, 1, -1, 1, -1});
    m.gradient = Vec{{4.0, 2.0, -1.0}};
    m.shift = Vec{{2.75, -2.875}};
    m.lo = Vec{{-kInf, -2.0, -3.0}};
    m.up = Vec{{-3.0, kInf, 2.0}};
    m.start = Vec{{-0.75, 0.5, 1.0}};
    m.linear = {Vec{{0.75, 0.0, -0.25}}, Vec{{-0.25, 0.0, 0.0}}};
    m.square = {Mat::Zero(3, 3), symmetric(3, {0.5, 0, 0, 0, -0.25, 0, 0, 0, 0.5})};
    return m;
}

/// 0.5 (x^4/4 - 5.5 x^3/3 + 3 x^2) + 1 <= 0 on |x| <= 10, from 4. The row holds at the start,
/// where its slope is 0, and its violation has a local minimum 1 at 0, where the objective x^2/2
/// is least. The first step goes there, and no later point of the solve is feasible.
Model feasible_at_the_start_only() {
    Model m(Vec::Constant(1, 4.0), 10.0);
    m.rows_i = 1;
    m.iq = [](const Vec &x) {
        const double t = x(0);
        return Vec{{0.5 * (t * t * t * t / 4.0 - 5.5 * t * t * t / 3.0 + 3.0 * t * t) + 1.0}};
    };
    m.iq_jac = [](const Vec &x) { return Mat{{0.5 * x(0) * (x(0) - 1.5) * (x(0) - 4.0)}}; };
    m.curvature = [](const Vec &x, const Vec &, const Vec &li) {
        return Mat{{li(0) * 0.5 * (3.0 * x(0) * x(0) - 11.0 * x(0) + 6.0)}};
    };
    return m;
}

/// A model handed in as an Nlp, the route that users have: its equalities and then its
/// inequalities, all returned by one eval_g, with dense patterns. Holds a reference.
struct AsNlp final : Nlp {
    const detail::NlpModel &m;
    mutable int throws_at_gradient = 0; // that many calls of eval_grad_f from now on throw
    explicit AsNlp(const detail::NlpModel &model) : m(model) {}
    Index rows() const { return m.me() + m.mi(); }
    NlpDimensions dimensions() const override {
        NlpDimensions d;
        d.n = m.n();
        d.m = rows();
        d.jacobian_nonzeros = rows() * m.n();
        d.hessian_nonzeros = m.n() * (m.n() + 1) / 2;
        return d;
    }
    void bounds(VecRef xl, VecRef xu, VecRef gl, VecRef gu) const override {
        xl = m.lower();
        xu = m.upper();
        gl.setConstant(-kInfinity);
        gl.head(m.me()).setZero();
        gu.setZero();
    }
    double eval_f(ConstVecRef x) const override { return m.eval_f(x); }
    void eval_grad_f(ConstVecRef x, VecRef g) const override {
        if (throws_at_gradient > 0) {
            --throws_at_gradient;
            throw std::runtime_error("no gradient today");
        }
        g = m.eval_grad(x);
    }
    void eval_g(ConstVecRef x, VecRef g) const override {
        if (m.me() > 0) {
            g.head(m.me()) = m.eval_ce(x);
        }
        if (m.mi() > 0) {
            g.tail(m.mi()) = m.eval_ci(x);
        }
    }
    void jacobian_structure(IndexVecRef r, IndexVecRef c) const override {
        for (Index i = 0, k = 0; i < rows(); ++i) {
            for (Index j = 0; j < m.n(); ++j, ++k) {
                r(k) = i;
                c(k) = j;
            }
        }
    }
    void eval_jacobian(ConstVecRef x, VecRef values) const override {
        const Mat je = m.me() > 0 ? Mat(m.eval_jac_e(x)) : Mat(0, m.n());
        const Mat ji = m.mi() > 0 ? Mat(m.eval_jac_i(x)) : Mat(0, m.n());
        for (Index i = 0, k = 0; i < rows(); ++i) {
            for (Index j = 0; j < m.n(); ++j, ++k) {
                values(k) = i < m.me() ? je(i, j) : ji(i - m.me(), j);
            }
        }
    }
    void hessian_structure(IndexVecRef r, IndexVecRef c) const override {
        for (Index i = 0, k = 0; i < m.n(); ++i) {
            for (Index j = 0; j <= i; ++j, ++k) {
                r(k) = i;
                c(k) = j;
            }
        }
    }
    void eval_hessian(ConstVecRef x, double obj_factor, ConstVecRef lambda,
                      VecRef values) const override {
        const Mat upper =
            Mat(m.eval_hess(x, obj_factor, Vec(lambda.head(m.me())), Vec(lambda.tail(m.mi()))));
        for (Index i = 0, k = 0; i < m.n(); ++i) {
            for (Index j = 0; j <= i; ++j, ++k) {
                values(k) = upper(j, i);
            }
        }
    }
};

Problem problem_over(const detail::NlpModel &m) { return Problem(std::make_shared<AsNlp>(m)); }

SqpResult solve_on(const detail::NlpModel &m, SqpOptions opts, bool kernel) {
    opts.common.max_iterations = 200;
    SqpSolver solver(opts);
    if (kernel) {
#if defined(HVEN_HAS_QP_KERNEL)
        detail::SqpSolverAccess::impl(solver).use_active_set_kernel(true, false);
#else
        ADD_FAILURE() << "built without the kernel";
#endif
    }
    return solver.solve(detail::problem_ref(m), m.start_point());
}

constexpr const char *kHadFeasible =
    "feasibility restoration ended where the constraints are still violated, but this solve had "
    "evaluated feasible points (constraint violation within feasibility_tol), so no infeasibility "
    "is "
    "claimed; the returned point need not be one of them";

void expect_no_claim(const SqpResult &r) {
    EXPECT_EQ(r.status, SolveStatus::kStalled) << r.message;
    EXPECT_EQ(r.stop_reason, StopReason::kNone);
    EXPECT_FALSE(r.infeasibility_certified);
    EXPECT_EQ(r.infeasibility_second_order, SecondOrderCheckState::kNotRun);
    EXPECT_TRUE(says(r, kHadFeasible)) << r.message;
}

TEST(FeasiblePointHeld, TheStartPointCounts) {
    SqpOptions opts;
    opts.trust_region_initial = 10.0;
    const Model m = feasible_at_the_start_only();
    const SqpResult r = solve_on(m, opts, false);
    expect_no_claim(r);
    EXPECT_NEAR(r.x(0), 0.0, 1e-5) << "the restored point is returned";
    EXPECT_NEAR(r.feasibility, 1.0, 1e-5);
}

TEST(FeasiblePointHeld, WithoutAnObjectiveAtTheEndTheEntryPointIsReturned) {
    // The objective is not finite at the restored point 0. An infeasible verdict could rest there;
    // this end is none.
    for (const bool scaled : {false, true}) {
        SCOPED_TRACE(scaled);
        SqpOptions opts;
        opts.trust_region_initial = 10.0;
        opts.row_scaling = scaled;
        Model m = feasible_at_the_start_only();
        m.blind_below = 0.05;
        const SqpResult r = solve_on(m, opts, false);
        expect_no_claim(r);
        EXPECT_GE(r.x(0), m.blind_below);
        EXPECT_TRUE(std::isfinite(r.f)) << r.f;
        EXPECT_TRUE(std::isfinite(r.feasibility)) << r.feasibility;
        EXPECT_GT(r.feasibility, opts.common.feasibility_tol);
    }
}

TEST(FeasiblePointHeld, ReturnBestLeadsToTheFeasiblePoint) {
    const Model m = feasible_at_the_start_only();
    SqpOptions opts;
    opts.trust_region_initial = 10.0;
    opts.column_scaling = SqpColumnScaling::kOff;
    EXPECT_FALSE(solve_on(m, opts, false).best_iterate.has_value());
    opts.common.return_best = ReturnBest::kOnLimit;
    const SqpResult recorded = solve_on(m, opts, false);
    expect_no_claim(recorded);
    EXPECT_FALSE(recorded.returned_best_iterate);
    ASSERT_TRUE(recorded.best_iterate.has_value());
    EXPECT_EQ(recorded.best_iterate->x(0), 4.0);
    EXPECT_LE(recorded.best_iterate->feasibility, opts.common.feasibility_tol);
    opts.common.return_best = ReturnBest::kOnAnyNonOptimal;
    const SqpResult returned = solve_on(m, opts, false);
    expect_no_claim(returned);
    EXPECT_TRUE(returned.returned_best_iterate);
    EXPECT_EQ(returned.x(0), 4.0);
}

TEST(FeasiblePointJudge, AValueThatIsNotFiniteHoldsNothing) {
    const Vec lo = Vec::Constant(1, -kInf), up = Vec::Constant(1, kInf);
    detail::FeasiblePointJudge judge(1e-6);
    const double nan = std::numeric_limits<double>::quiet_NaN();
    EXPECT_TRUE(judge.inequalities_hold(Vec{{0.0, -1.0}}));
    EXPECT_FALSE(judge.inequalities_hold(Vec{{0.0, -kInf}})) << "a row that is -Inf";
    EXPECT_FALSE(judge.inequalities_hold(Vec{{nan}}));
    EXPECT_FALSE(judge.equalities_hold(Vec{{nan}}));
    judge.read(Vec::Zero(1), lo, up, Vec(0), Vec{{-kInf}});
    judge.read(Vec{{nan}}, lo, up, Vec(0), Vec{{0.0}});
    judge.read(Vec::Zero(1), lo, up, Vec{{nan}}, Vec(0));
    EXPECT_FALSE(judge.held());
    judge.read(Vec::Zero(1), lo, up, Vec(0), Vec{{0.0}});
    EXPECT_TRUE(judge.held());
    judge.read(Vec::Zero(1), lo, up, Vec(0), Vec{{1.0}});
    EXPECT_TRUE(judge.held()) << "once held, held";
}

TEST(FeasiblePointJudge, TheBoundsBelongToIt) {
    const Vec lo = Vec::Zero(1), up = Vec::Ones(1);
    detail::FeasiblePointJudge within(1e-6);
    within.rows_hold_at(Vec::Constant(1, 1.0 + 5e-7), lo, up);
    EXPECT_TRUE(within.held());
    detail::FeasiblePointJudge past(1e-6);
    past.rows_hold_at(Vec::Constant(1, 1.0 + 2e-6), lo, up);
    past.rows_hold_at(Vec::Constant(1, -2e-6), lo, up);
    EXPECT_FALSE(past.held());
}

/// x in [0, 1] and four rows of x: x - 0.5 = 0, x <= 0.75, -1 <= x - 0.25 <= 0.5 and a free one.
struct FourKindsOfRow final : Nlp {
    double free_row = 0.0, eq_miss = 0.0, range_miss = 0.0;
    NlpDimensions dimensions() const override {
        NlpDimensions d;
        d.n = 1;
        d.m = 4;
        return d;
    }
    void bounds(VecRef xl, VecRef xu, VecRef gl, VecRef gu) const override {
        xl.setZero();
        xu.setOnes();
        gl = Vec{{0.0, -kInfinity, -1.0, -kInfinity}};
        gu = Vec{{0.0, 0.75, 0.5, kInfinity}};
    }
    double eval_f(ConstVecRef) const override { return 0.0; }
    void eval_grad_f(ConstVecRef, VecRef g) const override { g.setZero(); }
    void eval_g(ConstVecRef x, VecRef g) const override {
        g = Vec{{x(0) - 0.5 + eq_miss, x(0), x(0) - 0.25 + range_miss, free_row}};
    }
};

// Whether the one evaluation at x = 0.5 is held.
bool held_at_the_middle(double free_row, double eq_miss, double range_miss) {
    auto nlp = std::make_shared<FourKindsOfRow>();
    nlp->free_row = free_row;
    nlp->eq_miss = eq_miss;
    nlp->range_miss = range_miss;
    const detail::NlpProblemModel model(nlp);
    detail::FeasiblePointJudge judge(1e-6);
    model.show_rows_to(&judge);
    Vec ce;
    model.eval_ce_in_place(Vec{{0.5}}, ce);
    return judge.held();
}

TEST(FeasiblePointJudge, AnNlpsRowsAreReadAsOneCallGivesThem) {
    const double nan = std::numeric_limits<double>::quiet_NaN();
    EXPECT_TRUE(held_at_the_middle(0.0, 0.0, 0.0)) << "one block is asked for, all rows arrive";
    EXPECT_TRUE(held_at_the_middle(nan, 0.0, 0.0)) << "a free row is no row";
    EXPECT_TRUE(held_at_the_middle(0.0, 5e-7, 0.25 + 5e-7)) << "just within";
    EXPECT_FALSE(held_at_the_middle(0.0, 2e-6, 0.0)) << "the equality";
    EXPECT_FALSE(held_at_the_middle(0.0, 0.0, 0.25 + 2e-6)) << "the upper side of the range";
    EXPECT_FALSE(held_at_the_middle(0.0, 0.0, -1.25 - 2e-6)) << "its lower side";
    EXPECT_FALSE(held_at_the_middle(0.0, 0.0, nan));
}

TEST(FeasiblePointJudge, RowsAlreadyInTheModelsCacheAreNotTakenUnseen) {
    const detail::NlpProblemModel model(std::make_shared<FourKindsOfRow>());
    const Vec x{{0.5}};
    Vec ce;
    model.eval_ce_in_place(x, ce);
    detail::FeasiblePointJudge judge(1e-6);
    model.show_rows_to(&judge);
    model.eval_ce_in_place(x, ce);
    EXPECT_TRUE(judge.held());
}

TEST(FeasiblePointJudge, AColumnScaledSolveShowsItsPointInTheUsersUnits) {
    // x <= 100 and a row that holds there. The solve's variable is a hundredth of the user's.
    Model m(Vec::Zero(1), 100.0);
    m.rows_i = 1;
    m.iq = [](const Vec &) { return Vec{{-1.0}}; };
    const detail::FeasiblePointWitness witness(m);
    const detail::ColumnScaledModel scaled(witness, Vec::Constant(1, 100.0));
    detail::FeasiblePointJudge judge(1e-6);
    witness.show_rows_to(&judge);
    Vec ci;
    scaled.eval_ci_in_place(Vec::Constant(1, 1.0 + 5e-8), ci); // 100 + 5e-6
    EXPECT_FALSE(judge.held());
    scaled.eval_ci_in_place(Vec::Constant(1, 1.0 + 5e-9), ci); // 100 + 5e-7
    EXPECT_TRUE(judge.held());
}

TEST(FeasiblePointHeld, TheWitnessShowsAPointOnlyWithBothBlocksReadThere) {
    Model m(Vec::Constant(1, 0.0));
    m.rows_e = m.rows_i = 1;
    m.eq = [](const Vec &x) { return Vec{{x(0)}}; };
    m.iq = [](const Vec &x) { return Vec{{x(0) - 10.0}}; };
    for (const bool equality_first : {false, true}) {
        SCOPED_TRACE(equality_first);
        const detail::FeasiblePointWitness w(m);
        detail::FeasiblePointJudge judge(1e-6);
        w.show_rows_to(&judge);
        (void)w.eval_ce(Vec{{0.0}});
        (void)w.eval_ci(Vec{{1.0}});
        EXPECT_FALSE(judge.held()) << "the equality at one point, the inequality at another";
        (void)w.eval_ce(Vec{{1.0}});
        EXPECT_FALSE(judge.held()) << "the equality fails there";
        // Told anew, it has read nothing.
        w.show_rows_to(&judge);
        equality_first ? (void)w.eval_ce(Vec{{0.0}}) : (void)w.eval_ci(Vec{{0.0}});
        EXPECT_FALSE(judge.held());
        equality_first ? (void)w.eval_ci(Vec{{0.0}}) : (void)w.eval_ce(Vec{{0.0}});
        EXPECT_TRUE(judge.held());
    }
}

TEST(FeasiblePointHeld, APointWhoseJacobianThrowsInAFullEvaluationIsShown) {
    Model m(Vec::Zero(1));
    m.rows_i = 1;
    m.iq = [](const Vec &x) { return Vec{{x(0) - 0.5}}; };
    bool armed = false; // the bridge reads the patterns at the start point
    m.iq_jac = [&armed](const Vec &) -> Mat {
        if (armed) {
            throw EvaluationError("no slope here");
        }
        return Mat{{1.0}};
    };
    const detail::FeasiblePointWitness w(m);
    detail::NlpModelAssembly bridge(
        std::shared_ptr<const detail::NlpModel>(std::shared_ptr<void>(), &w));
    detail::AssemblyEvalSeam seam(bridge);
    detail::FeasiblePointJudge judge(1e-6);
    w.show_rows_to(&judge);
    armed = true;
    EXPECT_THROW((void)seam.eval_nlp(Vec::Zero(1), Vec(), Vec()), EvaluationError);
    EXPECT_TRUE(judge.held());
}

/// One variable and one row: row(x) = q x^2/2 + a x + b.
Quadratic one_row(bool equality, double q, double a, double b) {
    Quadratic m;
    (equality ? m.rows_e : m.rows_i) = 1;
    m.hessian = Mat::Constant(1, 1, 1.0);
    m.gradient = Vec::Zero(1);
    m.shift = Vec::Constant(1, b);
    m.lo = Vec::Constant(1, -kInf);
    m.up = Vec::Constant(1, kInf);
    m.linear = {Vec::Constant(1, a)};
    m.square = {Mat::Constant(1, 1, q)};
    return m;
}

// ONE MODEL FOR EACH KIND OF EVALUATED POINT. One variable; the path is forced by curves through
// chosen points. At the point named every row holds; it is evaluated and never taken. The row's
// slope at the places where the solve ends is zero, so without that point the word is "infeasible".
struct OneVariable final : detail::NlpModel {
    using Curve = test_support::CurveValue (*)(double);
    Curve f = nullptr, c = nullptr,
          q = nullptr,     // the objective, the row c, an inequality q or none
        u = nullptr;       // and a second one, only beside q
    bool equality = false; // c is c(x) = 0, else c(x) <= 0
    Vec lo = Vec::Constant(1, -kInf), up = Vec::Constant(1, kInf), start = Vec::Zero(1);
    mutable std::vector<double> asked; // where the rows were evaluated

    Index n() const override { return 1; }
    Index me() const override { return equality ? 1 : 0; }
    Index mi() const override { return (equality ? 0 : 1) + (q != nullptr) + (u != nullptr); }
    const Vec &lower() const override { return lo; }
    const Vec &upper() const override { return up; }
    Vec start_point() const override { return start; }
    double eval_f(const Vec &x) const override { return f(x(0)).value; }
    Vec eval_grad(const Vec &x) const override { return Vec::Constant(1, f(x(0)).slope); }
    Vec eval_ce(const Vec &x) const override {
        asked.push_back(x(0));
        return Vec::Constant(1, c(x(0)).value);
    }
    Vec eval_ci(const Vec &x) const override {
        if (!equality) {
            asked.push_back(x(0));
        }
        Vec r(mi());
        Index k = 0;
        if (!equality) {
            r(k++) = c(x(0)).value;
        }
        for (const Curve row : {q, u}) {
            if (row != nullptr) {
                r(k++) = row(x(0)).value;
            }
        }
        return r;
    }
    static SpMatRM column(const std::vector<double> &v) {
        SpMatRM m(static_cast<Index>(v.size()), 1);
        for (std::size_t i = 0; i < v.size(); ++i) {
            m.insert(static_cast<Index>(i), 0) = v[i];
        }
        m.makeCompressed();
        return m;
    }
    SpMatRM eval_jac_e(const Vec &x) const override {
        return equality ? column({c(x(0)).slope}) : column({});
    }
    SpMatRM eval_jac_i(const Vec &x) const override {
        std::vector<double> v;
        if (!equality) {
            v.push_back(c(x(0)).slope);
        }
        for (const Curve row : {q, u}) {
            if (row != nullptr) {
                v.push_back(row(x(0)).slope);
            }
        }
        return column(v);
    }
    SpMatRM eval_hess(const Vec &x, double s, const Vec &le, const Vec &li) const override {
        double h = s * f(x(0)).curvature;
        Index k = 0;
        h += (equality ? le(0) : li(k++)) * c(x(0)).curvature;
        for (const Curve row : {q, u}) {
            if (row != nullptr) {
                h += li(k++) * row(x(0)).curvature;
            }
        }
        return column({h});
    }
};

using test_support::curve_through;
using test_support::CurveValue;

CurveValue half_square(double x) { return {0.5 * x * x, x, 1.0}; }
CurveValue falls_then_high(double x) {
    return curve_through({{0, 0, -4}, {.5, -1, 0}, {1, 5, 0}}, x);
}
CurveValue corrected_objective(double x) {
    return curve_through({{-.5, 5, 0}, {0, 0, -4}, {.5, -1, 0}, {1, 5, 0}}, x);
}
CurveValue elastic_objective(double x) {
    return curve_through({{0, 0, -4}, {.25, -.5, 0}, {.5, 5, 0}}, x);
}
CurveValue main_row(double x) {
    return curve_through({{0, 1, -1}, {.5, .5, 0, 1}, {.75, 1, 0}, {1, 0, -1}}, x);
}
CurveValue main_row_just_within(double x) {
    return curve_through({{0, 1, -1}, {.5, .5, 0, 1}, {.75, 1, 0}, {1, .99e-6, -1}}, x);
}
CurveValue main_row_just_beyond(double x) {
    return curve_through({{0, 1, -1}, {.5, .5, 0, 1}, {.75, 1, 0}, {1, 1.01e-6, -1}}, x);
}
CurveValue corrected_row(double x) {
    return curve_through({{-.5, 0, 0}, {0, 1, -1}, {.5, .5, 0, 1}, {.75, 1, 0}, {1, -1.5, 0}}, x);
}
CurveValue elastic_row(double x) {
    return curve_through({{0, 1, -1}, {.25, .75, 0, 1}, {.375, 1, 0}, {.5, 0, -1}}, x);
}
// The restoration's: the factor 1000 lifts the slack above the funnel's ceiling.
CurveValue phase_row(double x) {
    return curve_through({{2.75, 1000, -1000}, {2.875, 900, 0, 1000}, {2.9375, 1000, 0}, {3, 0, 0}},
                         x);
}
CurveValue phase_inequality(double x) { return curve_through({{2.75, 0, .25}, {3, -1, 0}}, x); }
CurveValue phase_corrected_row(double x) {
    return curve_through(
        {{2.5, 0, 0}, {2.75, 1000, -1000}, {2.875, 900, 0, 1000}, {2.9375, 1000, 0}, {3, 0, 0}}, x);
}
CurveValue phase_corrected_inequality(double x) {
    return curve_through({{2.5, -1, 0}, {2.75, 0, .25}, {2.875, -.25, 0}, {3, .001, 0}}, x);
}

struct Kind {
    OneVariable model;
    double radius = 1.0;
    bool soc = true;
    Index qp_iterations = 0;
    double point = 0.0;           // evaluated and not taken
    double feasibility_tol = 0.0; // 0: the default
};

Kind main_kind(OneVariable::Curve c, OneVariable::Curve f, double radius, double point) {
    Kind k;
    k.model.equality = true;
    k.model.c = c;
    k.model.f = f;
    k.radius = radius;
    k.point = point;
    return k;
}
Kind phase_kind(OneVariable::Curve c, OneVariable::Curve q, double point, bool soc) {
    Kind k;
    k.model.equality = true;
    k.model.c = c;
    k.model.q = q;
    k.model.f = half_square;
    k.model.start = Vec::Constant(1, 2.75);
    k.radius = 0.25;
    k.soc = soc;
    k.point = point;
    return k;
}

// A phase of the kernel is judged by the violation (restoration.h), so a point is left only if its
// violation is not lower, and for it to count each row is within the tolerance, here 0.1. Three
// rows, c = 0, q <= 0 and u <= 0. At 3 only c misses, by 0.25. The linear program steps to 3.125,
// where each row misses by 0.09: a violation of 0.27, and a feasible point. From 3 a shorter step
// reaches 3.0625, where c misses by 0.22 and the phase ends: "infeasible", were no point held.
CurveValue kernel_phase_row(double x) {
    return curve_through(
        {{2.75, 1, -2}, {3, .25, -2}, {3.0625, .22, -.5}, {3.125, .09, 0}, {3.17, .3, 0}}, x);
}
CurveValue kernel_phase_inequality(double x) {
    return curve_through({{2.75, 0, 0}, {3, 0, .2}, {3.0625, 0, 1}, {3.125, .09, 0}, {3.17, 0, 0}},
                         x);
}
// Here the trial at 3.125 misses c by 0.5, and its correction reaches 3.25, where each row misses
// by 0.09.
CurveValue kernel_phase_corrected_row(double x) {
    return curve_through(
        {{2.75, 1, -2}, {3, .25, -2}, {3.0625, .22, -.5}, {3.125, .5, 0}, {3.25, .09, 0}}, x);
}
CurveValue kernel_phase_corrected_inequality(double x) {
    return curve_through({{2.75, 0, 0}, {3, 0, .2}, {3.0625, 0, 1}, {3.125, 0, 0}, {3.25, .09, 0}},
                         x);
}
Kind kernel_phase_kind(OneVariable::Curve c, OneVariable::Curve q, double point, bool soc) {
    Kind k = phase_kind(c, q, point, soc);
    k.model.u = q;
    k.feasibility_tol = 0.1;
    return k;
}

// Walk or kernel, and the model handed in as it is or as an Nlp.
class EvaluatedPoint : public ::testing::TestWithParam<std::tuple<bool, bool>> {
  protected:
    // Solves and checks the premise: the rows were asked at the point, and no iterate stood there.
    SqpResult solve_kind(const Kind &k) {
        SqpOptions o;
        o.common.verbosity = Verbosity::kSilent;
        o.common.max_iterations = 200;
        o.trust_region_initial = k.radius;
        o.trust_region_max = k.radius;
        o.advanced.second_order_correction = k.soc;
        if (k.feasibility_tol > 0.0) {
            o.common.feasibility_tol = k.feasibility_tol;
        }
        if (k.qp_iterations > 0) {
            o.qp.max_iterations = k.qp_iterations;
        }
        SqpSolver solver(o);
        std::vector<double> iterates{k.model.start(0)};
        solver.set_iteration_callback(
            [&](const IterationEvent &e) {
                iterates.push_back(e.x(0));
                return CallbackAction::kContinue;
            },
            kDefaultIterationPayload, CallbackScope::kIncludeRestoration);
        if (std::get<0>(GetParam())) {
#if defined(HVEN_HAS_QP_KERNEL)
            detail::SqpSolverAccess::impl(solver).use_active_set_kernel(true, false);
#else
            ADD_FAILURE() << "built without the kernel";
#endif
        }
        k.model.asked.clear();
        Problem problem =
            std::get<1>(GetParam()) ? problem_over(k.model) : detail::problem_from_model(k.model);
        const SqpResult r = solver.solve(problem, k.model.start);
        const auto near = [&k](double x) { return std::abs(x - k.point) <= 1e-9; };
        EXPECT_TRUE(std::any_of(k.model.asked.begin(), k.model.asked.end(), near))
            << "premise: the rows were asked at " << k.point;
        EXPECT_TRUE(std::none_of(iterates.begin(), iterates.end(), near))
            << "premise: no iterate stood at " << k.point;
        return r;
    }
};

TEST_P(EvaluatedPoint, AMainTrialPointCounts) {
    expect_no_claim(solve_kind(main_kind(main_row, falls_then_high, 1.0, 1.0)));
}
TEST_P(EvaluatedPoint, ThePointOfAFailedSubproblemCounts) {
    Kind k = main_kind(main_row, falls_then_high, 1.0, 1.0);
    k.qp_iterations = 1;
    const SqpResult r = solve_kind(k);
    if (std::get<0>(GetParam())) {
        // One iteration answers no subproblem of the kernel, the phase's neither: it fails, and
        // nothing is claimed.
        EXPECT_EQ(r.status, SolveStatus::kNumericalError) << r.message;
        EXPECT_FALSE(r.infeasibility_certified);
    } else {
        expect_no_claim(r);
    }
    // The first subproblem failed, and the solve went on: the point is that of its attempt.
    EXPECT_GT(r.counters.qp_failures_routed, 0);
    ASSERT_GT(r.history.size(), 1U);
    ASSERT_TRUE(r.history[1].sqp->qp_status.has_value());
    const QpStatus first = *r.history[1].sqp->qp_status;
    EXPECT_TRUE(first == QpStatus::kIterationLimit || first == QpStatus::kNumericalError)
        << "status " << static_cast<int>(first);
    ASSERT_GT(k.model.asked.size(), 1U);
    EXPECT_NEAR(k.model.asked[1], k.point, 1e-9);
}
TEST_P(EvaluatedPoint, ACorrectionPointCounts) {
    expect_no_claim(solve_kind(main_kind(corrected_row, corrected_objective, 2.0, -0.5)));
}
TEST_P(EvaluatedPoint, AnElasticStepsPointCounts) {
    const Kind k = main_kind(elastic_row, elastic_objective, 0.5, 0.5);
    const SqpResult r = solve_kind(k);
    expect_no_claim(r);
    // An elastic step ran, the first attempt's, and the point is that step's.
    EXPECT_GT(r.counters.elastic_activations, 0);
    ASSERT_GT(r.history.size(), 1U);
    EXPECT_EQ(r.history[1].sqp->elastic, std::optional<bool>(true));
    ASSERT_GT(k.model.asked.size(), 1U);
    EXPECT_NEAR(k.model.asked[1], k.point, 1e-9);
}
TEST_P(EvaluatedPoint, ARestorationTrialPointCounts) {
    for (const bool soc : {false, true}) {
        SCOPED_TRACE(soc);
        expect_no_claim(solve_kind(
            std::get<0>(GetParam())
                ? kernel_phase_kind(kernel_phase_row, kernel_phase_inequality, 3.125, soc)
                : phase_kind(phase_row, phase_inequality, 3.0, soc)));
    }
}
TEST_P(EvaluatedPoint, ARestorationCorrectionPointCounts) {
    expect_no_claim(
        solve_kind(std::get<0>(GetParam())
                       ? kernel_phase_kind(kernel_phase_corrected_row,
                                           kernel_phase_corrected_inequality, 3.25, true)
                       : phase_kind(phase_corrected_row, phase_corrected_inequality, 2.5, true)));
}
TEST_P(EvaluatedPoint, APointWithinTheToleranceCountsAndOneBeyondItDoesNot) {
    expect_no_claim(solve_kind(main_kind(main_row_just_within, falls_then_high, 1.0, 1.0)));
    const SqpResult r = solve_kind(main_kind(main_row_just_beyond, falls_then_high, 1.0, 1.0));
    EXPECT_EQ(r.status, SolveStatus::kInfeasible) << r.message;
}

// The start meets the row and is past an upper bound; with the bound at it, it counts.
TEST_P(EvaluatedPoint, APointThatMeetsTheRowsButNotABoundDoesNotCount) {
    SqpOptions o;
    o.project_start_point = false;
    o.trust_region_initial = 10.0;
    o.trust_region_max = 10.0;
    Model m = feasible_at_the_start_only();
    m.up(0) = 3.9999;
    const auto solve = [&] {
        if (!std::get<1>(GetParam())) {
            return solve_on(m, o, std::get<0>(GetParam()));
        }
        o.common.max_iterations = 200;
        SqpSolver solver(o);
        if (std::get<0>(GetParam())) {
#if defined(HVEN_HAS_QP_KERNEL)
            detail::SqpSolverAccess::impl(solver).use_active_set_kernel(true, false);
#endif
        }
        Problem problem = problem_over(m);
        return solver.solve(problem, m.start_point());
    };
    const SqpResult past = solve();
    EXPECT_EQ(past.status, SolveStatus::kInfeasible) << past.message;
    m.up(0) = 4.0;
    expect_no_claim(solve());
}

INSTANTIATE_TEST_SUITE_P(Routes, EvaluatedPoint,
                         ::testing::Combine(::testing::Bool(), ::testing::Bool()),
                         [](const auto &info) {
                             return std::string(std::get<0>(info.param) ? "Kernel" : "Walk") +
                                    (std::get<1>(info.param) ? "Nlp" : "Model");
                         });

// THE PATH THROUGH 1. Two inequalities c <= 0 and q <= 0, from x = 3 with radius 3. At 3 c = 1
// falls towards smaller x and q, which holds, forbids the way: no step, and restoration begins.
// Its linear program goes to 1. There both rows hold within feasibility_tol only, by v, and their
// slopes, of the size of v, still lead on: to 0.75, where both are violated, and from there to -2,
// a strict minimum of the violation, where the run ends. Each step of x is the only solution of a
// linear program, so the path does not depend on rounding.
constexpr double kBarelyViolated = 0x1p-21; // v, below the default feasibility_tol

/// The two inequalities above and one equality, q_e (x - 3)^2 / 2 = 0. Its slope is zero at the
/// start, so it is set aside there and restoration never evaluates it.
Model with_every_equality_set_aside(double q_e) {
    constexpr double v = kBarelyViolated;
    const auto c = [](double x) {
        return test_support::curve_through(
            {{-2.0, -1.0, 0.0}, {0.75, 0.6875, 0.25}, {1.0, v, 4.0 * v}, {3.0, 1.0, 0.5}}, x);
    };
    const auto q = [](double x) {
        return test_support::curve_through({{-2.0, 0.46875, 0.0, 1.0},
                                            {0.75, 0.125, -0.125},
                                            {1.0, v, -2.0 * v},
                                            {3.0, 0.0, -0.25}},
                                           x);
    };
    Model m(Vec::Constant(1, 3.0));
    m.rows_e = 1;
    m.rows_i = 2;
    m.eq = [=](const Vec &x) { return Vec{{0.5 * q_e * (x(0) - 3.0) * (x(0) - 3.0)}}; };
    m.eq_jac = [=](const Vec &x) { return Mat{{q_e * (x(0) - 3.0)}}; };
    m.iq = [=](const Vec &x) { return Vec{{c(x(0)).value, q(x(0)).value}}; };
    m.iq_jac = [=](const Vec &x) { return Mat{{c(x(0)).slope}, {q(x(0)).slope}}; };
    m.curvature = [=](const Vec &x, const Vec &le, const Vec &li) {
        return Mat{{le(0) * q_e + li(0) * c(x(0)).curvature + li(1) * q(x(0)).curvature}};
    };
    return m;
}

TEST(FeasiblePointHeld, AnIterateCountsWhereEveryEqualityIsSetAside) {
    // A restoration iterate reaches 1, where every row holds within the tolerance, and
    // restoration ends at -2. The equality 0 = 0 is set aside and restoration never reads it, but
    // an Nlp returns it with the other rows.
    SqpOptions opts;
    opts.trust_region_initial = 3.0;
    opts.trust_region_max = 3.0;
    opts.common.max_iterations = 200;
    bool phase_at_one = false, main_at_one = false;
    const auto solve = [&](const Model &m) {
        phase_at_one = main_at_one = false;
        SqpSolver solver(opts);
        solver.set_iteration_callback(
            [&](const IterationEvent &ev) {
                if (std::abs(ev.x(0) - 1.0) <= 1e-9) {
                    (ev.sqp->depth == 0 ? main_at_one : phase_at_one) = true;
                }
                return CallbackAction::kContinue;
            },
            kDefaultIterationPayload, CallbackScope::kIncludeRestoration);
        Problem problem = problem_over(m);
        return solver.solve(problem, m.start_point());
    };
    // The solve goes on from 1. The slopes of the two rows are of the size of v there, so it need
    // not end optimal, but it has a feasible point and does not call the problem infeasible.
    const SqpResult resumed = solve(with_every_equality_set_aside(0.0));
    ASSERT_TRUE(phase_at_one) << "the premise";
    EXPECT_TRUE(main_at_one);
    EXPECT_NE(resumed.status, SolveStatus::kInfeasible) << resumed.message;
    EXPECT_FALSE(resumed.infeasibility_certified);
    // Without a value of the objective at 1 it cannot go on from there.
    Model blind = with_every_equality_set_aside(0.0);
    blind.blind_at = 1.0;
    const SqpResult held = solve(blind);
    EXPECT_EQ(held.equality_basis.dropped_peak, 1) << "the premise";
    ASSERT_TRUE(phase_at_one) << "the premise";
    ASSERT_FALSE(main_at_one) << "the premise";
    expect_no_claim(held);
    EXPECT_NEAR(held.x(0), -2.0, 1e-6);
    // 10 (x - 3)^2 = 0: set aside too, and violated by 40 at 1. No point is feasible.
    const SqpResult missed = solve(with_every_equality_set_aside(20.0));
    EXPECT_EQ(missed.equality_basis.dropped_peak, 1) << "the premise";
    ASSERT_TRUE(phase_at_one) << "the premise";
    EXPECT_EQ(missed.status, SolveStatus::kInfeasible) << missed.message;
}

// ONE VARIABLE, NO OBJECTIVE, FROM 0, DEFAULT OPTIONS: e(x) = 0 and c(x) <= 0 with c(0) = 1 a
// peak and e(0) = e'(0) = 0, so e is set aside. On 0.75 <= |x| <= 1.5 e = 0 and c = 2^-21, within
// the tolerance; beyond, c falls to -1 and e rises to 9. The second-order check goes 0.5, 1, 2, 4:
// it evaluates the feasible point 1, takes 2 as lower, finds 2 higher over all rows and ends at 0.
// Without e the solve is optimal. The points are powers of two, so rounding has no part.
Model only_the_check_passes_a_feasible_point(bool with_equality) {
    constexpr double v = kBarelyViolated;
    const auto e = [](double x) {
        return test_support::curve_through({{-1.6, 9, 0},
                                            {-1.5, 0, 0},
                                            {-.75, 0, 0},
                                            {0, 0, 0, 4},
                                            {.75, 0, 0},
                                            {1.5, 0, 0},
                                            {1.6, 9, 0}},
                                           x);
    };
    const auto c = [](double x) {
        return test_support::curve_through({{-1.6, -1, 0},
                                            {-1.5, v, 0},
                                            {-.75, v, 0},
                                            {0, 1, 0, -1},
                                            {.75, v, 0},
                                            {1.5, v, 0},
                                            {1.6, -1, 0}},
                                           x);
    };
    Model m(Vec::Zero(1), 10.0);
    m.weight = 0.0;
    m.rows_i = 1;
    m.iq = [=](const Vec &x) { return Vec{{c(x(0)).value}}; };
    m.iq_jac = [=](const Vec &x) { return Mat{{c(x(0)).slope}}; };
    if (with_equality) {
        m.rows_e = 1;
        m.eq = [=](const Vec &x) { return Vec{{e(x(0)).value}}; };
        m.eq_jac = [=](const Vec &x) { return Mat{{e(x(0)).slope}}; };
    }
    m.curvature = [=](const Vec &x, const Vec &le, const Vec &li) {
        return Mat{{li(0) * c(x(0)).curvature + (with_equality ? le(0) * e(x(0)).curvature : 0.0)}};
    };
    return m;
}

TEST(FeasiblePointHeld, APointOnlyTheSecondOrderCheckPassedCounts) {
    for (const bool kernel : {false, true}) {
#if !defined(HVEN_HAS_QP_KERNEL)
        if (kernel) {
            continue;
        }
#endif
        for (const bool with_equality : {true, false}) {
            SCOPED_TRACE(testing::Message() << "kernel " << kernel << ", e " << with_equality);
            const Model m = only_the_check_passes_a_feasible_point(with_equality);
            SqpSolver solver{SqpOptions{}};
            if (kernel) {
#if defined(HVEN_HAS_QP_KERNEL)
                detail::SqpSolverAccess::impl(solver).use_active_set_kernel(true, false);
#endif
            }
            Problem problem = problem_over(m);
            const SqpResult r = solver.solve(problem, m.start_point());
            if (with_equality) {
                ASSERT_EQ(r.equality_basis.dropped_peak, 1) << "the premise";
                expect_no_claim(r);
            } else {
                EXPECT_EQ(r.status, SolveStatus::kOptimal) << r.message;
            }
        }
    }
}

TEST(FeasiblePointHeld, ASolveThatThrewLeavesNothingToTheNext) {
    SqpOptions opts;
    opts.trust_region_initial = 10.0;
    const Model m = feasible_at_the_start_only();
    const auto nlp = std::make_shared<AsNlp>(m);
    Problem problem(nlp);
    SqpSolver solver(opts);
    nlp->throws_at_gradient = 1; // after the rows of the feasible start have arrived
    EXPECT_THROW((void)solver.solve(problem, Vec{{4.0}}), std::runtime_error);
    const SqpResult after = solver.solve(problem, Vec{{0.5}});
    EXPECT_EQ(after.status, SolveStatus::kInfeasible) << after.message;
    // And the same after one that ended with a feasible point held.
    expect_no_claim(solver.solve(problem, Vec{{4.0}}));
    const SqpResult again = solver.solve(problem, Vec{{0.5}});
    EXPECT_EQ(again.status, SolveStatus::kInfeasible) << again.message;
}

TEST(FeasiblePointHeld, NoSolveLeavesItsJudgeWithTheProblem) {
    // The judge lives as long as the solve: a Problem that kept it would show it the next
    // interior-point solve's rows.
    SqpOptions opts;
    opts.trust_region_initial = 10.0;
    const Model m = feasible_at_the_start_only();
    const auto nlp = std::make_shared<AsNlp>(m);
    Problem as_nlp(nlp);
    Problem as_model = detail::problem_from_model(m);
    SqpSolver solver(opts);
    for (Problem *const problem : {&as_nlp, &as_model}) {
        (void)solver.solve(*problem, Vec{{4.0}});
        EXPECT_EQ(detail::ProblemAccess::show_rows_to(*problem, nullptr), nullptr);
    }
    nlp->throws_at_gradient = 1;
    EXPECT_THROW((void)solver.solve(as_nlp, Vec{{4.0}}), std::runtime_error);
    EXPECT_EQ(detail::ProblemAccess::show_rows_to(as_nlp, nullptr), nullptr);
}

TEST(FeasiblePointHeld, ASolveInsideAnothersCallbackHasItsOwnAnswer) {
    SqpOptions opts;
    opts.trust_region_initial = 10.0;
    const Model m = feasible_at_the_start_only();
    const auto nlp = std::make_shared<AsNlp>(m);
    for (const bool outer_is_the_feasible_one : {false, true}) {
        SCOPED_TRACE(outer_is_the_feasible_one);
        Problem outer(nlp), inner(nlp);
        SqpSolver solver(opts), nested(opts);
        std::optional<SqpResult> inside;
        solver.set_iteration_callback([&](const IterationEvent &) {
            if (!inside) {
                inside = nested.solve(inner, Vec{{outer_is_the_feasible_one ? 0.5 : 4.0}});
            }
            return CallbackAction::kContinue;
        });
        const SqpResult r = solver.solve(outer, Vec{{outer_is_the_feasible_one ? 4.0 : 0.5}});
        ASSERT_TRUE(inside.has_value()) << "the premise";
        const SqpResult &feasible = outer_is_the_feasible_one ? r : *inside;
        const SqpResult &other = outer_is_the_feasible_one ? *inside : r;
        expect_no_claim(feasible);
        EXPECT_EQ(other.status, SolveStatus::kInfeasible) << other.message;
    }
}

TEST(FeasiblePointHeld, AStartThatIsNotFeasibleLeavesTheWord) {
    SqpOptions opts;
    opts.trust_region_initial = 10.0;
    Model m = feasible_at_the_start_only();
    m.start(0) = 0.5;
    const SqpResult r = solve_on(m, opts, false);
    EXPECT_EQ(r.status, SolveStatus::kInfeasible) << r.message;
}

TEST(FeasiblePointHeld, ARowSetAsideAsDependentIsReadInRestorationToo) {
    // x = 1 and -x = 1 contradict each other; the second is set aside, and restoration over the
    // first alone accepts x = 1, where the inequality holds too. No point is feasible.
    Model m(Vec::Zero(1));
    m.weight = 2.0;
    m.rows_e = 2;
    m.rows_i = 1;
    m.eq = [](const Vec &x) { return Vec{{x(0) - 1.0, -x(0) - 1.0}}; };
    m.eq_jac = [](const Vec &) { return Mat{{1.0}, {-1.0}}; };
    m.iq = [](const Vec &x) { return Vec{{1e-3 * (0.5 - x(0))}}; };
    m.iq_jac = [](const Vec &) { return Mat{{-1e-3}}; };
    SqpOptions opts;
    opts.trust_region_initial = 1.0;
    const SqpResult r = solve_on(m, opts, false);
    EXPECT_EQ(r.status, SolveStatus::kInfeasible) << r.message;
    EXPECT_FALSE(says(r, kHadFeasible)) << r.message;
}

TEST(FeasiblePointHeld, TheViolationIsReadInTheCallersUnits) {
    // The model of TheStartPointCounts with a second row 1e6 (x - 4) + 1e-4 <= 0, violated by 1e-4
    // at the start. The row scaling makes that 1e-8, inside the tolerance only in scaled units.
    Model m = feasible_at_the_start_only();
    m.rows_i = 2;
    m.iq = [one = m.iq](const Vec &x) { return Vec{{one(x)(0), 1e6 * (x(0) - 4.0) + 1e-4}}; };
    m.iq_jac = [one = m.iq_jac](const Vec &x) { return Mat{{one(x)(0, 0)}, {1e6}}; };
    m.curvature = [one = m.curvature](const Vec &x, const Vec &le, const Vec &li) {
        return one(x, le, li.head(1));
    };
    SqpOptions opts;
    opts.trust_region_initial = 10.0;
    opts.row_scaling = true;
    const SqpResult r = solve_on(m, opts, false);
    ASSERT_TRUE(r.scaling.active) << "the premise";
    EXPECT_EQ(r.status, SolveStatus::kInfeasible) << r.message;
    EXPECT_FALSE(says(r, kHadFeasible)) << r.message;
}

TEST(FeasiblePointHeld, AProblemWithNoFeasiblePointKeepsItsWord) {
    // x0 + x1 >= 3 in the box [0, 1]^2.
    Model m(Vec::Constant(2, 0.5));
    m.lo.setZero();
    m.up.setOnes();
    m.rows_i = 1;
    m.iq = [](const Vec &x) { return Vec{{3.0 - x(0) - x(1)}}; };
    m.iq_jac = [](const Vec &) { return Mat{{-1.0, -1.0}}; };
    for (const bool kernel : {false, true}) {
        SCOPED_TRACE(kernel);
#if !defined(HVEN_HAS_QP_KERNEL)
        if (kernel) {
            continue;
        }
#endif
        const SqpResult r = solve_on(m, {}, kernel);
        EXPECT_EQ(r.status, SolveStatus::kInfeasible) << r.message;
        EXPECT_TRUE(r.infeasibility_certified) << r.message;
    }
}

// A row c(x) <= 0 with c = 1 and slope -1 at 0, a strict minimum 0.5 of its violation at 0.5, and
// c = 0 at 1, where the Jacobian is not finite or, with `thrown`, cannot be evaluated. From 0 with
// radius 1 the step reaches 1, is undone, and the step of half the length ends at 0.5. With
// `through_restoration` a second row q(x) <= 0, which holds with equality at 0 and forbids the way
// there, sends the solve into restoration first, so that the point 1 is an iterate of restoration
// and not of the main iteration.
Model feasible_only_where_the_jacobian_fails(bool through_restoration, bool thrown) {
    const auto c = [](double x) {
        return test_support::curve_through(
            {{0.0, 1.0, -1.0}, {0.5, 0.5, 0.0, 1.0}, {0.75, 1.0, 0.0}, {1.0, 0.0, -1.0}}, x);
    };
    const auto q = [](double x) {
        return test_support::curve_through({{0.0, 0.0, 0.25}, {0.5, -0.5, 0.0}, {1.0, -1.0, 0.0}},
                                           x);
    };
    Model m(Vec::Zero(1));
    m.rows_i = through_restoration ? 2 : 1;
    m.iq = [=](const Vec &x) {
        return through_restoration ? Vec{{c(x(0)).value, q(x(0)).value}} : Vec{{c(x(0)).value}};
    };
    m.iq_jac = [=](const Vec &x) {
        const bool fails = std::abs(x(0) - 1.0) <= 1e-7;
        if (fails && thrown) {
            throw EvaluationError("no derivative here");
        }
        const double slope = fails ? std::numeric_limits<double>::quiet_NaN() : c(x(0)).slope;
        return through_restoration ? Mat{{slope}, {q(x(0)).slope}} : Mat{{slope}};
    };
    m.curvature = [=](const Vec &x, const Vec &, const Vec &li) {
        return Mat{
            {li(0) * c(x(0)).curvature + (through_restoration ? li(1) * q(x(0)).curvature : 0.0)}};
    };
    return m;
}

TEST(FeasiblePointHeld, APointCountsWhereItsJacobianFails) {
    for (const int arm : {0, 1, 2, 3}) {
        const bool restoration = (arm & 1) != 0, thrown = (arm & 2) != 0;
        for (const bool kernel : {false, true}) {
#if !defined(HVEN_HAS_QP_KERNEL)
            if (kernel) {
                continue;
            }
#endif
            SCOPED_TRACE(testing::Message() << "in restoration " << restoration << ", thrown "
                                            << thrown << ", kernel " << kernel);
            const Model m = feasible_only_where_the_jacobian_fails(restoration, thrown);
            SqpOptions opts;
            opts.trust_region_initial = 1.0;
            opts.common.max_iterations = 200;
            SqpSolver solver(opts);
            if (kernel) {
#if defined(HVEN_HAS_QP_KERNEL)
                detail::SqpSolverAccess::impl(solver).use_active_set_kernel(true, false);
#endif
            }
            bool main_at_one = false, phase_at_one = false;
            solver.set_iteration_callback(
                [&](const IterationEvent &ev) {
                    if (std::abs(ev.x(0) - 1.0) <= 1e-7) {
                        (ev.sqp->depth == 0 ? main_at_one : phase_at_one) = true;
                    }
                    return CallbackAction::kContinue;
                },
                kDefaultIterationPayload, CallbackScope::kIncludeRestoration);
            const SqpResult r = solver.solve(detail::problem_ref(m), m.start_point());
            ASSERT_EQ(phase_at_one, restoration) << "the premise";
            ASSERT_EQ(main_at_one, !restoration) << "the premise";
            ASSERT_EQ(r.counters.restoration_entries, 1) << "the premise";
            ASSERT_GE(r.counters.nonfinite_step_rollbacks, 1) << "the premise";
            expect_no_claim(r);
            EXPECT_NEAR(r.x(0), 0.5, 1e-5);
        }
    }
}

/// The solve goes on from the only feasible point, 3, that restoration passes, and ends there.
void expect_solved_at_three(bool kernel) {
    SqpOptions opts;
    opts.trust_region_initial = 10.0;
    const SqpResult r = solve_on(feasible_at_three_only(), opts, kernel);
    EXPECT_EQ(r.status, SolveStatus::kOptimal) << r.message;
    EXPECT_EQ(r.counters.restoration_entries, 1) << "the premise";
    EXPECT_NEAR(r.x(0), 3.0, 1e-6);
    EXPECT_NEAR(r.f, 19.5, 1e-4); // 3 x^2 / 2 + 2 x
}

TEST(FeasiblePointHeld, TheSolveGoesOnFromAnIterateInsideRestoration) {
    expect_solved_at_three(false);
}

TEST(FeasiblePointHeld, AnIterateInsideRestorationCounts) {
    Quadratic m = feasible_at_three_only();
    m.blind_at = 3.0; // no objective there, so the solve cannot go on from it
    SqpOptions opts;
    opts.trust_region_initial = 10.0;
    const SqpResult r = solve_on(m, opts, false);
    expect_no_claim(r);
    // The restored point is -3, violated by 12; the point restoration was entered from is the
    // better one and is returned, as for any failed restoration.
    EXPECT_NEAR(r.x(0), 1.0, 1e-6);
    EXPECT_NEAR(r.feasibility, 4.0, 1e-6);
}

// THE PATH THROUGH 3. A row c(x) = 0 that holds at 3 and a row q(x) <= 0, from x = 2.75 with radius
// 1/4. At 2.75 c = 1 falls along x and q, which holds, forbids the way: no step, and restoration
// begins. It may miss both rows and goes to 3, where its linear model leaves c a slack of 3/4. The
// rows hold there, but in one step the slack falls to 1/2 only, so the row's linear model at 3
// sends x on to 3.125. There c = 1/2 indeed, a strict minimum along x: the run ends. Each step of
// x is the only solution of a linear program, so the path does not depend on rounding.
constexpr double kPathRadius = 0.25;
test_support::CurveValue path_c(double x) {
    return test_support::curve_through({{2.75, 1.0, -1.0}, {3.0, 0.0, 4.0}, {3.125, 0.5, 0.0, 1.0}},
                                       x);
}
test_support::CurveValue path_q(double x) {
    return test_support::curve_through({{2.75, 0.0, 0.25}, {3.0, -1.0, 0.0}}, x);
}

/// Two variables, x and y, and the rows above. Near x = 3.125 the violation of c also falls along
/// y, by so little that no subproblem follows it: only the second-order check there does.
Model with_a_way_along_y() {
    Model m(Vec{{2.75, 0.0}});
    m.lo(1) = -0.5;
    m.up(1) = 0.5;
    m.rows_e = 1;
    m.rows_i = 1;
    const auto way = [](double x) {
        return test_support::curve_through({{3.0, 0.0, 0.0}, {3.125, 0x1p-30, 0.0}}, x);
    };
    m.eq = [=](const Vec &x) { return Vec{{path_c(x(0)).value - way(x(0)).value * x(1) * x(1)}}; };
    m.eq_jac = [=](const Vec &x) {
        return Mat{
            {path_c(x(0)).slope - way(x(0)).slope * x(1) * x(1), -2.0 * way(x(0)).value * x(1)}};
    };
    m.iq = [](const Vec &x) { return Vec{{path_q(x(0)).value}}; };
    m.iq_jac = [](const Vec &x) { return Mat{{path_q(x(0)).slope, 0.0}}; };
    m.curvature = [=](const Vec &x, const Vec &le, const Vec &li) {
        const double xy = -2.0 * le(0) * way(x(0)).slope * x(1);
        return Mat{{le(0) * (path_c(x(0)).curvature - way(x(0)).curvature * x(1) * x(1)) +
                        li(0) * path_q(x(0)).curvature,
                    xy},
                   {xy, -2.0 * le(0) * way(x(0)).value}};
    };
    return m;
}

/// One variable and the rows above, with c = 0 a second time as -c = 0: one of the two is set aside
/// as dependent, and the path is the same whichever it is.
Model with_a_row_set_aside() {
    Model m(Vec::Constant(1, 2.75));
    m.rows_e = 2;
    m.rows_i = 1;
    m.eq = [](const Vec &x) { return Vec{{path_c(x(0)).value, -path_c(x(0)).value}}; };
    m.eq_jac = [](const Vec &x) { return Mat{{path_c(x(0)).slope}, {-path_c(x(0)).slope}}; };
    m.iq = [](const Vec &x) { return Vec{{path_q(x(0)).value}}; };
    m.iq_jac = [](const Vec &x) { return Mat{{path_q(x(0)).slope}}; };
    m.curvature = [](const Vec &x, const Vec &le, const Vec &li) {
        return Mat{{(le(0) - le(1)) * path_c(x(0)).curvature + li(0) * path_q(x(0)).curvature}};
    };
    return m;
}

/// The runs of a solve's one restoration phase, and the first of them with an iterate at x(0) = 3.
struct Runs {
    int all = 0, first_at_three = 0;
    bool main_at_three = false;
};
SqpResult solve_and_count(const Model &m, bool kernel, Runs &runs) {
    SqpOptions opts;
    opts.trust_region_initial = kPathRadius;
    opts.trust_region_max = kPathRadius;
    opts.common.max_iterations = 200;
    SqpSolver solver(opts);
    if (kernel) {
#if defined(HVEN_HAS_QP_KERNEL)
        detail::SqpSolverAccess::impl(solver).use_active_set_kernel(true, false);
#endif
    }
    solver.set_iteration_callback(
        [&runs](const IterationEvent &ev) {
            const bool there = std::abs(ev.x(0) - 3.0) <= 1e-7;
            if (ev.sqp->depth == 0) {
                runs.main_at_three = runs.main_at_three || there;
            } else {
                runs.all += ev.iteration == 0 ? 1 : 0;
                if (there && runs.first_at_three == 0) {
                    runs.first_at_three = runs.all;
                }
            }
            return CallbackAction::kContinue;
        },
        kDefaultIterationPayload, CallbackScope::kIncludeRestoration);
    return solver.solve(detail::problem_ref(m), m.start_point());
}

TEST(FeasiblePointHeld, AnIterateBeforeRestorationStartsAgainCounts) {
    // The first run passes 3 and ends elsewhere. Restoration starts again, from the lower point
    // that the second-order check found or over the row that was set aside, and the second run
    // meets no feasible point.
    for (const bool aside : {false, true}) {
        for (const bool kernel : {false, true}) {
#if !defined(HVEN_HAS_QP_KERNEL)
            if (kernel) {
                continue;
            }
#endif
            // A phase of the kernel is judged by the violation and ends at the first feasible
            // point, here 3: on these models it has no second run to start again. Its case is in
            // seam/test_kernel_restoration_seams.cpp.
            if (kernel) {
                continue;
            }
            SCOPED_TRACE(testing::Message() << "aside " << aside << ", kernel " << kernel);
            Runs runs;
            Model m = aside ? with_a_row_set_aside() : with_a_way_along_y();
            {
                // With an objective at 3 the solve goes on from there, and 3 is the solution. The
                // run over the row that was set aside is then not needed.
                const SqpResult solved = solve_and_count(m, kernel, runs);
                ASSERT_EQ(runs.all, aside ? 1 : 2) << "the premise";
                ASSERT_EQ(runs.first_at_three, 1) << "the premise";
                EXPECT_EQ(solved.status, SolveStatus::kOptimal) << solved.message;
                EXPECT_NEAR(solved.x(0), 3.0, 1e-6);
                runs = Runs{};
            }
            m.blind_at = 3.0; // no objective there, so the solve cannot go on from it
            const SqpResult r = solve_and_count(m, kernel, runs);
            ASSERT_EQ(r.counters.restoration_entries, 1) << "the premise";
            ASSERT_EQ(runs.all, 2) << "the premise";
            ASSERT_EQ(runs.first_at_three, 1) << "the premise";
            ASSERT_FALSE(runs.main_at_three) << "the premise";
            ASSERT_EQ(r.equality_basis.dropped_rows.size(), aside ? 1u : 0u) << "the premise";
            EXPECT_EQ(r.counters.diagnostics.restoration_second_order_escapes, aside ? 0 : 1);
            expect_no_claim(r);
        }
    }
}

#if defined(HVEN_HAS_QP_KERNEL)
TEST(FeasiblePointHeld, WithTheKernelTheSolveGoesOnFromAnIterateInsideRestoration) {
    expect_solved_at_three(true);
}

// The phase on the kernel ends at the feasible point itself. Without an objective there the solve
// cannot go on from it, and nothing is claimed.
TEST(FeasiblePointHeld, WithTheKernelAPhaseThatEndsWithoutAnObjectiveClaimsNothing) {
    Quadratic m = feasible_at_three_only();
    m.blind_at = 3.0;
    SqpOptions opts;
    opts.trust_region_initial = 10.0;
    const SqpResult r = solve_on(m, opts, true);
    EXPECT_EQ(r.status, SolveStatus::kNumericalError) << r.message;
    EXPECT_FALSE(r.infeasibility_certified);
    EXPECT_TRUE(says(r, "where the model is not finite")) << r.message;
}

TEST(FeasiblePointHeld, WithTheKernelAnAcceptedIterateCounts) {
    const Quadratic m = one_row_in_a_box();
    SqpOptions opts;
    opts.trust_region_initial = 0.5;
    const SqpResult r = solve_on(m, opts, true);
    expect_no_claim(r);
    EXPECT_NEAR(r.feasibility, 0.475, 1e-6);
    EXPECT_NEAR(r.x(0), -1.0, 1e-6);
    EXPECT_NEAR(r.x(1), 1.0, 1e-6);
    EXPECT_NEAR(r.x(2), 1.5, 1e-6);
}

TEST(FeasiblePointHeld, WithTheKernelAnIterateOfAScaledSolveCounts) {
    const Quadratic m = two_rows_in_a_box();
    SqpOptions opts;
    opts.trust_region_initial = 0.5;
    opts.row_scaling = true;
    const SqpResult r = solve_on(m, opts, true);
    expect_no_claim(r);
    EXPECT_GT(r.feasibility, 0.1);
}
#endif // HVEN_HAS_QP_KERNEL

} // namespace
} // namespace hven

HVEN_SUPPRESS_DEPRECATED_END

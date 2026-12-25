// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// test_infeasibility_flag.cpp -- SolveResult::infeasibility_certified on whole SQP solves: true
// only when the constraints linearized at the returned point are proved to have no solution
// within the variable bounds. The check itself is tested in test_linearized_infeasibility.cpp.
// And the statement behind kInfeasible with stop reason kNone (detail::infeasible_exit_fault): the
// test of it on its own, and solves that must not end there.

#include <cmath>
#include <functional>
#include <limits>
#include <optional>
#include <string>
#include <vector>

#include <gtest/gtest.h>

#include <hven/core/compiler.h>
#include <hven/detail/model/nlp_model.h>
#include <hven/detail/model/problem_access.h>
#include <hven/detail/sqp/globalization/linearized_infeasibility.h>
#include <hven/detail/sqp/nlp_eval.h>
#include <hven/detail/sqp/sqp_solver_impl.h>
#include <hven/experimental/options.h>
#include <hven/model/nlp.h>
#include <hven/model/problem.h>
#include <hven/sqp/sqp_solver.h>
#include <hven/sqp/sqp_solver_types.h>

// by-value model callbacks, as every analytic fixture in this directory
HVEN_SUPPRESS_DEPRECATED_BEGIN

namespace hven {
namespace {

constexpr double kInf = std::numeric_limits<double>::infinity();

/// Inequalities and equalities from callables, objective 1/2 w |x|^2, dense patterns.
struct Model final : detail::NlpModel {
    Vec lo, up, start;
    double weight = 1.0;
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
    double eval_f(const Vec &x) const override { return 0.5 * weight * x.squaredNorm(); }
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

/// 1 - x/1e6 <= 0 from 0: feasible (x = 1e6), with a slope below the phase's tolerance.
Model small_slope(double bound = kInf) {
    Model m(Vec::Zero(1), bound);
    m.rows_i = 1;
    m.iq = [](const Vec &x) { return Vec{{1.0 - 1e-6 * x(0)}}; };
    m.iq_jac = [](const Vec &) { return Mat{{-1e-6}}; };
    return m;
}

TEST(InfeasibilityFlag, AFeasibleProblemWithASmallSlopeIsNotCertified) {
    const SqpResult r = solve(small_slope());
    ASSERT_EQ(r.status, SolveStatus::kInfeasible) << "the premise: the solve stops at the start";
    EXPECT_FALSE(r.infeasibility_certified);
    EXPECT_EQ(r.stop_reason, StopReason::kNone);
    EXPECT_TRUE(says(r, kStationary)) << r.message;
    // The solutions begin at 1e6.
    EXPECT_TRUE(says(r, "; every such solution moves at least one variable by more than 9.99e+05 "
                        "in a direction in which it has no bound"))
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
            m.iq = [](const Vec &x) { return Vec{{1.0 - 1e-6 * x(0), 1e3 * (x(0) - 1e9)}}; };
            m.iq_jac = [](const Vec &) { return Mat{{-1e-6}, {1e3}}; };
            return m;
        };
        const SqpResult feasible = solve(two_rows(kInf), opts);
        ASSERT_EQ(feasible.status, SolveStatus::kInfeasible) << feasible.message;
        EXPECT_FALSE(feasible.infeasibility_certified) << feasible.message;
        EXPECT_TRUE(says(feasible, "more than 9.99e+05")) << feasible.message;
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
    EXPECT_TRUE(says(r, "; every such solution moves at least one variable by more than "))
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
    ASSERT_EQ(r.status, SolveStatus::kNumericalError);
    EXPECT_EQ(r.stop_reason, StopReason::kRestorationNoClaim);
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
    // Within 2e-6 a row counts as satisfied, and any price of its interval will do.
    for (const double c : {1.9e-6, 2.1e-6}) {
        ExitPoint p;
        p.ce(0) = c;
        p.ci(0) = 0.0;
        EXPECT_EQ(p.fault(), c < 2e-6 ? Fault::kNoViolation : Fault::kNone);
        ExitPoint q;
        q.ce(0) = 0.0;
        q.ci(0) = c;
        EXPECT_EQ(q.fault(), c < 2e-6 ? Fault::kNoViolation : Fault::kNone);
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

/// (1000 + 5e-4) x + 100 <= 0 and 100 - 1000 x <= 0 from 0.5, which contradict each other; x >= 0
/// if bounded. The slope of the total violation is 5e-4 between -0.1 and 0.1.
Model nearly_cancelling_slopes(bool bounded) {
    Model m(Vec::Constant(1, 0.5));
    if (bounded) {
        m.lo.setZero();
    }
    m.rows_i = 2;
    m.iq = [](const Vec &x) { return Vec{{(1e3 + 5e-4) * x(0) + 100.0, -1e3 * x(0) + 100.0}}; };
    m.iq_jac = [](const Vec &) { return Mat{{1e3 + 5e-4}, {-1e3}}; };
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
    // A proximity term balances the slope 5e-4 at an interior point. On the bound 0, where the
    // violation is least, it takes its part of the bound multiplier, which is then not 5e-4. The
    // row scaling allows for the sizes of the two slopes, and the first-order test with a proximity
    // term does not.
    for (const bool bounded : {false, true}) {
        for (const bool scaled : {false, true}) {
            SCOPED_TRACE(::testing::Message() << bounded << " " << scaled);
            const Model m = nearly_cancelling_slopes(bounded);
            SqpOptions opts = with_proximity(bounded ? 1e-3 : 1.0);
            opts.row_scaling = scaled;
            const SqpResult r = solve(m, opts);
            EXPECT_EQ(r.scaling.active, scaled) << "the premise";
            ASSERT_EQ(r.status, SolveStatus::kNumericalError) << r.message;
            EXPECT_EQ(r.stop_reason, StopReason::kRestorationNoClaim);
            EXPECT_NEAR(r.lambda(0), 1.0, 1e-6);
            EXPECT_NEAR(r.lambda(1), 1.0, 1e-6);
            EXPECT_EQ(r.x(0) == 0.0, bounded) << "the premise: on the bound";
            EXPECT_GT(std::abs(5e-4 - r.z(0)), 1e-5) << "the premise: the multiplier is not";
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

} // namespace
} // namespace hven

HVEN_SUPPRESS_DEPRECATED_END

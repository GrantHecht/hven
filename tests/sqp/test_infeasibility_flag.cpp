// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// test_infeasibility_flag.cpp -- SolveResult::infeasibility_certified on whole SQP solves: true
// only when the constraints linearized at the returned point are proved to have no solution
// within the variable bounds. The check itself is tested in test_linearized_infeasibility.cpp.

#include <cmath>
#include <functional>
#include <limits>
#include <string>

#include <gtest/gtest.h>

#include <hven/core/compiler.h>
#include <hven/detail/model/nlp_model.h>
#include <hven/detail/model/problem_access.h>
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
    "solution within the variable bounds";
constexpr const char *kStationary =
    "locally infeasible (uncertified: restoration reached a stationary point of the infeasibility "
    "measure, to first order within the tolerance; it was not proved, with a margin for rounding "
    "errors, that the constraints linearized at the returned point have no solution within the "
    "variable bounds";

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
        EXPECT_FALSE(feasible.infeasibility_certified) << feasible.message;
        if (feasible.status == SolveStatus::kInfeasible) {
            EXPECT_TRUE(says(feasible, "more than 9.99e+05")) << feasible.message;
        }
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
    // The last evaluation is the one in the caller's units at the returned point.
    Model poisoned = scaled_pair();
    poisoned.poisoned_call = clean.calls;
    const SqpResult p = solve(poisoned, opts);
    EXPECT_EQ(poisoned.calls, clean.calls);
    EXPECT_EQ(p.status, SolveStatus::kInfeasible);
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
    // 3x <= 3 and 7x >= 14: infeasible, but no pair of doubles near (1, 3/7) cancels the slopes.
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
    // linearization is -1 = 0. The flag is true, and that is its meaning.
    Model m(Vec{{1.0, 0.0, 1.0}});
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
}

TEST(InfeasibilityFlag, AnUnprovedExitStillReturnsTheRestoredPoint) {
    // 3 - 3x <= 0, 2.3x <= 0, 1.7x <= 0 from 0.5, free. The sum of the violations is least at 0,
    // where the largest violation (3) is worse than at the start (1.5). A point that passed the
    // first-order test is returned all the same, proved or not; the slopes cancel only for
    // 2.3a + 1.7b = 3, which the doubles near the phase's prices miss.
    Model m(Vec::Constant(1, 0.5));
    m.weight = 1e-3;
    m.rows_i = 3;
    m.iq = [](const Vec &x) { return Vec{{3.0 - 3.0 * x(0), 2.3 * x(0), 1.7 * x(0)}}; };
    m.iq_jac = [](const Vec &) { return Mat{{-3.0}, {2.3}, {1.7}}; };
    const SqpResult r = solve(m);
    ASSERT_EQ(r.status, SolveStatus::kInfeasible);
    ASSERT_FALSE(r.infeasibility_certified) << "the premise: no proof";
    EXPECT_NEAR(r.x(0), 0.0, 1e-6);
    EXPECT_NEAR(r.feasibility, 3.0, 1e-5);
    EXPECT_NE(r.infeasibility_second_order, SecondOrderCheckState::kNotRun);
    EXPECT_TRUE(says(r, kStationary)) << r.message;
}

} // namespace
} // namespace hven

HVEN_SUPPRESS_DEPRECATED_END

// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// test_sqp_scaled_verdicts.cpp -- on a scaled solve `optimal`, `acceptable` and `infeasible` hold
// the slope to the tolerance in the caller's units, whatever the size of the terms it is the sum
// of. Linear programs built by hand whose large terms nearly cancel, solved with the default QP
// engine and with the active-set kernel.

#include <algorithm>
#include <cmath>
#include <limits>
#include <string>
#include <utility>
#include <vector>

#include <gtest/gtest.h>

#include <hven/core/errors.h>
#include <hven/detail/model/problem_access.h>
#include <hven/detail/sqp/column_scaling.h>
#include <hven/detail/sqp/sqp_solver_impl.h>
#include <hven/sqp/sqp_solver_types.h>

#include "qp/support/qp_as_nlp_model.h"
#include "support/build_fp_mode.h"

using namespace hven;
using hven::test_support::QpAsNlpModel;

namespace {

using Row = std::vector<double>;

Vec vec(const Row &v) { return Eigen::Map<const Vec>(v.data(), static_cast<Index>(v.size())); }

SpMatRM rows(const std::vector<Row> &a, Index n) {
    SpMatRM m(static_cast<Index>(a.size()), n);
    for (std::size_t i = 0; i < a.size(); ++i) {
        for (std::size_t j = 0; j < a[i].size(); ++j) {
            if (a[i][j] != 0.0) {
                m.insert(static_cast<Index>(i), static_cast<Index>(j)) = a[i][j];
            }
        }
    }
    m.makeCompressed();
    return m;
}

// min c'x  s.t.  Ae x = 0, Ai x <= bi, |x| <= box, from 0.
QpAsNlpModel lp(const Row &c, const Row &box, const std::vector<Row> &ae,
                const std::vector<Row> &ai = {}, const Row &bi = {}) {
    const Index n = static_cast<Index>(c.size());
    QpProblem qp;
    qp.H = SpMatRM(n, n);
    qp.g = vec(c);
    qp.Ae = rows(ae, n);
    qp.be = Vec::Zero(static_cast<Index>(ae.size()));
    qp.Ai = rows(ai, n);
    qp.bi = vec(bi);
    qp.upper = vec(box);
    qp.lower = -qp.upper;
    return QpAsNlpModel(std::move(qp), Vec::Zero(n));
}

// min b y + b z - a u  s.t.  k (z - u) = 0, y <= 1, y >= 0, |z|, |u| <= 1, from 0 and
// the price -b / k of the first row, b being the double next above a and k = 2^-50. The objective
// factor is its lower clamp, f = 1 / scaling_factor_max, and fl(a f) = fl(b f): at that point every
// scaled slope of z and u is 0, exactly, while yours is b - a in z or u at any price. The point is
// stationary for the scaled test with no step taken. Row y <= 1 gives y a column factor of its own,
// and k is so small that its row's factor stays 1 under column factors up to 1024.
constexpr double kTinyRow = 0x1p-50;

double next_above(double a) { return std::nextafter(a, std::numeric_limits<double>::infinity()); }

SqpOptions priced_options(double a, SqpColumnScaling columns) {
    SqpOptions o;
    o.common.verbosity = Verbosity::kSilent;
    o.row_scaling = true;
    o.column_scaling = columns;
    o.scaling_max_gradient = next_above(a) * 1e-20;
    return o;
}

SqpResult solve_priced(SqpSolver &s, double a) {
    const double b = next_above(a);
    QpProblem qp;
    qp.H = SpMatRM(3, 3);
    qp.g = vec({b, b, -a});
    qp.Ae = rows({{0.0, kTinyRow, -kTinyRow}}, 3);
    qp.be = Vec::Zero(1);
    qp.Ai = rows({{1.0}}, 3);
    qp.bi = Vec::Ones(1);
    qp.lower = vec({0.0, -1.0, -1.0});
    qp.upper = Vec::Ones(3);
    const QpAsNlpModel m(std::move(qp), Vec::Zero(3));
    auto &&problem = detail::problem_ref(m);
    const Vec x0 = Vec::Zero(3);
    const Vec price = vec({-b / kTinyRow, 0.0});
    return s.solve(problem, x0, WarmStart::seed(problem, x0, price, Vec::Zero(3)));
}

// b - a is 3.8e-6 at the first, between the two tolerances, and 2.4e-4 at the second, above both.
constexpr double kSlopeAcceptable = 3.2e10;
constexpr double kSlopeStalled = 2e12;

// The parameter: the active-set kernel in place of the default QP engine.
class SqpScaledVerdicts : public ::testing::TestWithParam<bool> {
  protected:
    SqpResult solve(const NlpModel &m, SqpOptions o = {}) const {
        o.common.verbosity = Verbosity::kSilent;
        SqpSolver s(o);
        use_engine(s);
        SqpResult r = s.solve(detail::problem_ref(m), m.start_point());
        kernel_ = detail::SqpSolverAccess::impl(s).kernel_counts();
        return r;
    }
    void use_engine(SqpSolver &s) const {
        detail::SqpSolverAccess::impl(s).use_active_set_kernel(GetParam());
    }
    mutable detail::MainKernelCounts kernel_; // of the last solve through solve()
};

INSTANTIATE_TEST_SUITE_P(Engines, SqpScaledVerdicts, ::testing::Bool(),
                         [](const ::testing::TestParamInfo<bool> &i) {
                             return std::string(i.param ? "Kernel" : "Walk");
                         });

// min 1e8 x - (1e8 - 0.5) y, 1e8 (x - y) + z = 0, |z| <= 1. Along x = y the objective falls with
// slope 0.5, 2.5e-9 of the terms, down to -1 - box / 2. Default options scale the columns.
TEST_P(SqpScaledVerdicts, ASmallSlopeOfLargeTermsIsFollowedToTheBox) {
    for (const double box : {1.0, 100.0}) {
        const SqpResult r =
            solve(lp({1e8, -(1e8 - 0.5), 0.0}, {box, box, 1.0}, {{1e8, -1e8, 1.0}}));
        ASSERT_TRUE(r.scaling.columns_active);
        EXPECT_EQ(r.status, SolveStatus::kOptimal) << box << " " << r.message;
        EXPECT_NEAR(r.f, -1.0 - 0.5 * box, 1e-4) << box;
        EXPECT_LE(r.stationarity, 1e-5) << box;
    }
}

// The same with the row and objective factors alone: min 1e9 x - (1e9 - 5) y, x = y.
TEST_P(SqpScaledVerdicts, ASmallSlopeOfLargeTermsIsFollowedUnderRowScaling) {
    SqpOptions o;
    o.row_scaling = true;
    const SqpResult r = solve(lp({1e9, -(1e9 - 5.0)}, {100.0, 100.0}, {{1.0, -1.0}}), o);
    ASSERT_TRUE(r.scaling.active);
    ASSERT_FALSE(r.scaling.columns_active);
    EXPECT_EQ(r.status, SolveStatus::kOptimal) << r.message;
    EXPECT_NEAR(r.f, -500.0, 1e-4);
    EXPECT_LE(r.stationarity, 1e-5);
}

// min 1e10 y + 1e3 (1 + 2e-5) z - 1e3 u with z = u and y >= 0, in a box of 1e6: along z = u the
// objective falls with slope 0.02, 1e-5 of the terms, down to -2e4. The objective factor hides that
// slope from the walk, which stays at 0: a stall, not an acceptable point. The kernel is held to
// the slope that this test asks for, and goes to the box.
TEST_P(SqpScaledVerdicts, ASmallSlopeOfLargeTermsIsNotAcceptable) {
    SqpOptions o;
    o.row_scaling = true;
    o.column_scaling = SqpColumnScaling::kOff;
    o.common.max_iterations = 300;
    QpProblem qp;
    qp.H = SpMatRM(3, 3);
    qp.g = vec({1e10, 1e3 * (1.0 + 2e-5), -1e3});
    qp.Ae = rows({{0.0, 1.0, -1.0}}, 3);
    qp.be = Vec::Zero(1);
    qp.Ai = SpMatRM(0, 3);
    qp.bi = Vec(0);
    qp.lower = vec({0.0, -1e6, -1e6});
    qp.upper = Vec::Constant(3, 1e6);
    const SqpResult r = solve(QpAsNlpModel(std::move(qp), Vec::Zero(3)), o);
    ASSERT_TRUE(r.scaling.active);
    if (GetParam()) {
        EXPECT_EQ(r.status, SolveStatus::kOptimal) << r.message;
        EXPECT_NEAR(r.f, -2e4, 1e-2);
        // The kernel answers every subproblem, and none of the steps is the walk's.
        EXPECT_GT(kernel_.asked, 0);
        EXPECT_EQ(kernel_.optimal + kernel_.inexact, kernel_.asked);
        EXPECT_LE(r.stationarity, 1e-5);
        return;
    }
    EXPECT_EQ(r.status, SolveStatus::kStalled) << r.message;
    EXPECT_EQ(r.stop_reason, StopReason::kCallerStationarityStalled);
    EXPECT_GE(r.stationarity, 5e-3);
    // x and the prices stand through the refusals: they are not estimated again from the same.
    EXPECT_GE(r.counters.scaled_convergence_refusals, detail::kRefusalStallWindow);
    EXPECT_LT(r.counters.diagnostics.stationarity_polishes, r.counters.scaled_convergence_refusals);
}

// A feasible program: both rows are below 0 at x = -0.2, y = x + 1e-11, z = -0.1. The sum of the
// violations falls with slope 5e-3 where the solve stops, 2.5e-11 of the terms. Not solved, but not
// called infeasible either.
TEST_P(SqpScaledVerdicts, ASmallSlopeOfTheViolationIsNoInfeasibility) {
    const std::vector<Row> ai = {{1e8, -1e8, 1e-3}, {-(1e8 - 0.01), 1e8, 1e-3}};
    const QpAsNlpModel m = lp({0.0, 0.0, 0.0}, {100.0, 100.0, 0.1}, {}, ai, {-1e-3, -1e-3});
    ASSERT_LT(m.eval_ci(vec({-0.2, -0.2 + 1e-11, -0.1})).maxCoeff(), -5e-5) << "feasible";
    const SqpResult r = solve(m);
    ASSERT_TRUE(r.scaling.columns_active);
    EXPECT_NE(r.status, SolveStatus::kInfeasible) << r.message;
    EXPECT_FALSE(r.infeasibility_certified);
}

// min b y + b z - a u + w s with z = u and y >= 0, where b is the double next above a. The
// objective factor makes the two scaled coefficients of z and u one double, so along z = u the
// scaled slope is 0, while yours is b - a. y sets the factor.
QpAsNlpModel collided_lp(double a, double w) {
    const double b = std::nextafter(a, std::numeric_limits<double>::infinity());
    QpProblem qp;
    qp.H = SpMatRM(4, 4);
    qp.g = vec({b, b, -a, w});
    qp.Ae = rows({{0.0, 1.0, -1.0}}, 4);
    qp.be = Vec::Zero(1);
    qp.Ai = SpMatRM(0, 4);
    qp.bi = Vec(0);
    qp.lower = vec({0.0, -1.0, -1.0, -1.0});
    qp.upper = Vec::Ones(4);
    return QpAsNlpModel(std::move(qp), Vec::Zero(4));
}

SqpOptions collided_options(double a, SqpColumnScaling columns) {
    const double b = std::nextafter(a, std::numeric_limits<double>::infinity());
    SqpOptions o;
    o.row_scaling = true;
    o.column_scaling = columns;
    o.scaling_max_gradient = b * 1e-20;
    return o;
}

// The scaled problem passes the convergence test at the start and yours does not, with the row and
// objective factors and with the columns scaled too.
TEST_P(SqpScaledVerdicts, ACancelledSlopeIsNotOptimal) {
    const double f = 1.0 / SqpOptions{}.scaling_factor_max;
    for (const auto columns : {SqpColumnScaling::kOff, SqpColumnScaling::kAlways}) {
        for (const auto &[a, word] : {std::pair{kSlopeAcceptable, SolveStatus::kAcceptable},
                                      std::pair{kSlopeStalled, SolveStatus::kStalled}}) {
            ASSERT_EQ(a * f, next_above(a) * f) << "the premise: the scaled slopes collide";
            SqpSolver s(priced_options(a, columns));
            use_engine(s);
            const SqpResult r = solve_priced(s, a);
            ASSERT_EQ(r.scaling.objective, f);
            ASSERT_EQ(r.scaling.columns_active, columns == SqpColumnScaling::kAlways);
            ASSERT_EQ(r.iterations, 0) << r.message;
            ASSERT_TRUE(r.x.isZero(0.0));
            ASSERT_GT(r.stationarity, SqpOptions{}.common.optimality_tol);
            ASSERT_EQ(r.stationarity > SqpOptions{}.termination.acceptable_stationarity_tol,
                      word == SolveStatus::kStalled)
                << r.stationarity;
            EXPECT_EQ(r.status, word) << a << " " << r.message;
            EXPECT_EQ(r.stop_reason, StopReason::kNone);
            EXPECT_NE(r.message.find("in your units"), std::string::npos) << r.message;
        }
    }
}

// A solver whose word was taken back carries nothing of that into its next solve.
TEST_P(SqpScaledVerdicts, ASolveAfterAWordTakenBackKeepsItsOwn) {
    for (const auto columns : {SqpColumnScaling::kOff, SqpColumnScaling::kAlways}) {
        SqpSolver s(priced_options(kSlopeStalled, columns));
        use_engine(s);
        ASSERT_EQ(solve_priced(s, kSlopeStalled).status, SolveStatus::kStalled);
        SqpOptions o = s.options();
        o.scaling_max_gradient = SqpOptions{}.scaling_max_gradient;
        s.set_options(o);
        const QpAsNlpModel m = lp({1e3, 2e3}, {1.0, 1.0}, {{1.0, -1.0}});
        const SqpResult r = s.solve(detail::problem_ref(m), m.start_point());
        ASSERT_TRUE(r.scaling.active);
        EXPECT_EQ(r.status, SolveStatus::kOptimal);
        EXPECT_EQ(r.message, "converged: optimality and feasibility tolerances met");
        EXPECT_FALSE(r.best_iterate.has_value());
    }
}

// Column factors alone are powers of two, so the sum in scaled variables rounds as yours does: the
// comparison runs and takes back nothing. min x + 2 y, x = 1024 y.
TEST_P(SqpScaledVerdicts, AColumnScaledSolveThatConvergesKeepsItsWord) {
    SqpOptions o;
    o.column_scaling = SqpColumnScaling::kAlways;
    const SqpResult r = solve(lp({1.0, 2.0}, {1.0, 1.0}, {{1.0, -1024.0}}), o);
    ASSERT_TRUE(r.scaling.columns_active);
    ASSERT_FALSE(r.scaling.active);
    EXPECT_EQ(r.status, SolveStatus::kOptimal) << r.message;
    EXPECT_EQ(r.message, "converged: optimality and feasibility tolerances met");
    EXPECT_LE(r.stationarity, o.common.optimality_tol);
}

// A cold solve of collided_lp, which has a unit row in place of the two small ones, with a second
// slope, 5e-5 in one term, which the test in your units does see: it refuses `optimal` until the
// solve stalls, and the point was then labelled acceptable on a slope of 0 for z and u, where yours
// is 2.4e-4. The stall stands. The kernel is held to the second slope and goes to its bound; what
// is left is the slope that the scaled problem does not have, as in ACancelledSlopeIsNotOptimal.
TEST_P(SqpScaledVerdicts, ACancelledSlopeIsNotAcceptable) {
    for (const auto columns : {SqpColumnScaling::kOff, SqpColumnScaling::kAlways}) {
        const SqpResult r = solve(collided_lp(2e12, 5e-5), collided_options(2e12, columns));
        ASSERT_TRUE(r.scaling.active);
        ASSERT_GT(r.stationarity, SqpOptions{}.termination.acceptable_stationarity_tol);
        EXPECT_EQ(r.status, SolveStatus::kStalled) << r.message;
        if (GetParam()) {
            EXPECT_EQ(r.x(3), -1.0);
            EXPECT_EQ(r.counters.scaled_convergence_refusals, 0);
            EXPECT_EQ(r.stop_reason, StopReason::kNone);
            EXPECT_NE(r.message.find("convergence tolerances in your units"), std::string::npos)
                << r.message;
            continue;
        }
        EXPECT_EQ(r.stop_reason, StopReason::kCallerStationarityStalled);
        EXPECT_NE(r.message.find("acceptable tolerances in your units"), std::string::npos)
            << r.message;
    }
}

TEST_P(SqpScaledVerdicts, AScaledSolveThatConvergesKeepsItsWord) {
    SqpOptions o;
    o.row_scaling = true;
    for (const auto columns : {SqpColumnScaling::kOff, SqpColumnScaling::kAlways}) {
        o.column_scaling = columns;
        const SqpResult r = solve(lp({1e3, 2e3}, {1.0, 1.0}, {{1.0, -1.0}}), o);
        ASSERT_TRUE(r.scaling.active);
        EXPECT_EQ(r.status, SolveStatus::kOptimal);
        EXPECT_EQ(r.message, "converged: optimality and feasibility tolerances met");
    }
}

// The same program, whose gradient is NaN from its `good`-th evaluation on.
class NanGradientAfter : public NlpModel {
  public:
    explicit NanGradientAfter(int good) : good_(good) {}
    Index n() const override { return m_.n(); }
    Index me() const override { return m_.me(); }
    Index mi() const override { return m_.mi(); }
    double eval_f(const Vec &x) const override { return m_.eval_f(x); }
    Vec eval_grad(const Vec &x) const override {
        Vec g = m_.eval_grad(x);
        if (++calls_ > good_) {
            g.setConstant(std::numeric_limits<double>::quiet_NaN());
        }
        return g;
    }
    Vec eval_ce(const Vec &x) const override { return m_.eval_ce(x); }
    Vec eval_ci(const Vec &x) const override { return m_.eval_ci(x); }
    SpMatRM eval_hess(const Vec &x, double s, const Vec &le, const Vec &li) const override {
        return m_.eval_hess(x, s, le, li);
    }
    SpMatRM eval_jac_e(const Vec &x) const override { return m_.eval_jac_e(x); }
    SpMatRM eval_jac_i(const Vec &x) const override { return m_.eval_jac_i(x); }
    const Vec &lower() const override { return m_.lower(); }
    const Vec &upper() const override { return m_.upper(); }
    Vec start_point() const override { return m_.start_point(); }
    mutable int calls_ = 0;

  private:
    QpAsNlpModel m_ = lp({1e3, 2e3}, {1.0, 1.0}, {{1.0, -1.0}});
    int good_;
};

// A final measurement that is not finite gives no success word.
TEST_P(SqpScaledVerdicts, AMeasurementThatIsNotFiniteIsNoSuccess) {
    SqpOptions o;
    o.row_scaling = true;
    for (const auto columns : {SqpColumnScaling::kOff, SqpColumnScaling::kAlways}) {
        o.column_scaling = columns;
        const NanGradientAfter counted(1000);
        ASSERT_EQ(solve(counted, o).status, SolveStatus::kOptimal);
        const SqpResult r = solve(NanGradientAfter(counted.calls_ - 1), o);
        EXPECT_NE(r.status, SolveStatus::kOptimal) << r.message;
        EXPECT_NE(r.status, SolveStatus::kAcceptable) << r.message;
    }
}

// min -1e-3 min(x, L) + 0.5 (y - 1)^2  s.t.  y + miss + 2^-30 (base - min(x, L)) <= 0, y >= 0, with
// L = 1.7e308, from (1.5e308, 0). Every value and derivative is finite at x = +inf too. x gets a
// column factor above 1, so a step that is finite in scaled variables can be infinite in yours.
class FlatBeyond : public NlpModel {
  public:
    FlatBeyond(double base, double miss) : base_(base), miss_(miss) {}
    Index n() const override { return 2; }
    Index me() const override { return 0; }
    Index mi() const override { return 1; }
    double eval_f(const Vec &x) const override {
        return -1e-3 * reached(x) + 0.5 * (x(1) - 1.0) * (x(1) - 1.0);
    }
    Vec eval_grad(const Vec &x) const override { return vec({-1e-3 * slope(x), x(1) - 1.0}); }
    Vec eval_ce(const Vec &) const override { return Vec(0); }
    Vec eval_ci(const Vec &x) const override {
        return Vec::Constant(1, x(1) + miss_ + 0x1p-30 * (base_ - reached(x)));
    }
    SpMatRM eval_hess(const Vec &, double s, const Vec &, const Vec &) const override {
        return stored(2, {0.0, 0.0, 0.0, s});
    }
    SpMatRM eval_jac_e(const Vec &) const override { return SpMatRM(0, 2); }
    SpMatRM eval_jac_i(const Vec &x) const override {
        return stored(1, {-0x1p-30 * slope(x), 1.0});
    }
    const Vec &lower() const override { return lo_; }
    const Vec &upper() const override { return up_; }
    Vec start_point() const override { return vec({1.5e308, 0.0}); }

    static constexpr double kFlat = 1.7e308;
    mutable int asked_at_infinity = 0;

  private:
    double reached(const Vec &x) const {
        asked_at_infinity += x.allFinite() ? 0 : 1;
        return std::min(x(0), kFlat);
    }
    double slope(const Vec &x) const {
        asked_at_infinity += x.allFinite() ? 0 : 1;
        return x(0) < kFlat ? 1.0 : 0.0;
    }
    // With its zeros, so that the pattern is the same at every point.
    static SpMatRM stored(Index m, const Row &v) {
        SpMatRM a(m, 2);
        for (Index i = 0; i < m; ++i) {
            for (Index j = i; j < 2; ++j) {
                a.insert(i, j) = v[static_cast<std::size_t>(2 * i + j)];
            }
        }
        a.makeCompressed();
        return a;
    }
    double base_, miss_;
    Vec lo_ = vec({-std::numeric_limits<double>::infinity(), 0.0});
    Vec up_ = Vec::Constant(2, std::numeric_limits<double>::infinity());
};

// Whether the last point that could not be evaluated was one that is infinite in your variables.
bool met_an_infinite_image(const SqpResult &r) {
    return r.evaluation_errors.last_message.find("not finite in your variables") !=
           std::string::npos;
}

// With the default engine: the other one takes no step of this size.
SqpResult solve_far(const FlatBeyond &m, SqpColumnScaling columns) {
    SqpOptions o;
    o.common.verbosity = Verbosity::kSilent;
    o.column_scaling = columns;
    o.trust_region_initial = 1e306;
    o.trust_region_max = 1e306;
    SqpSolver s(o);
    return s.solve(detail::problem_ref(m), m.start_point());
}

// The answer for constraints that no point meets: `infeasible`, with finite multipliers. In a
// SAFER_FAST build the compiler may form x * x first in the allowance for rounding in the rows'
// values (relative_end_test.cpp). For |x| above 1.3e154 that overflows, and the solve then makes no
// claim, so there this asks only that it claims no success.
void expect_infeasible(const SqpResult &r) {
    if (hven::test_support::kSaferFast) {
        EXPECT_NE(r.status, SolveStatus::kOptimal) << r.message;
        EXPECT_NE(r.status, SolveStatus::kAcceptable) << r.message;
    } else {
        EXPECT_EQ(r.status, SolveStatus::kInfeasible) << r.message;
    }
    EXPECT_TRUE(r.lambda.allFinite());
    EXPECT_TRUE(r.z.allFinite());
}

// A step whose end is infinite in your variables is rejected, like one where the model cannot be
// evaluated: the model is not asked there, and the returned point is finite.
TEST(SqpColumnImage, AStepThatIsInfiniteInYourVariablesIsNotOptimal) {
    for (const auto columns :
         {SqpColumnScaling::kOff, SqpColumnScaling::kAlways, SqpColumnScaling::kAuto}) {
        SCOPED_TRACE(static_cast<int>(columns));
        const FlatBeyond m(0.0, 0.0);
        const SqpResult r = solve_far(m, columns);
        ASSERT_EQ(r.scaling.columns_active, columns != SqpColumnScaling::kOff) << "premise";
        EXPECT_EQ(r.status, SolveStatus::kOptimal) << r.message;
        EXPECT_TRUE(r.x.allFinite());
        EXPECT_GE(r.x(0), FlatBeyond::kFlat);
        EXPECT_EQ(m.asked_at_infinity, 0);
        EXPECT_EQ(met_an_infinite_image(r), r.scaling.columns_active) << "such a step came";
    }
}

TEST(SqpColumnImage, AStepThatIsInfiniteInYourVariablesIsNoInfeasibility) {
    for (const auto columns :
         {SqpColumnScaling::kOff, SqpColumnScaling::kAlways, SqpColumnScaling::kAuto}) {
        SCOPED_TRACE(static_cast<int>(columns));
        const FlatBeyond m(FlatBeyond::kFlat, 1.0); // its row is missed by 1 or more everywhere
        const SqpResult r = solve_far(m, columns);
        ASSERT_EQ(r.scaling.columns_active, columns != SqpColumnScaling::kOff) << "premise";
        expect_infeasible(r);
        EXPECT_TRUE(r.x.allFinite());
        EXPECT_GE(r.x(0), FlatBeyond::kFlat);
        EXPECT_EQ(m.asked_at_infinity, 0);
        EXPECT_EQ(met_an_infinite_image(r), r.scaling.columns_active) << "such a step came";
    }
}

// min (y - 0.5)^2  s.t.  2 exp(-(x - s)^2 / 2) + miss <= 0, -atan(x / 1e308) <= 0, y <= 1, from
// (s, 0), s just below the largest double. All of it is finite at x = +inf too. At the start the
// first row is violated with slope 0, so restoration ends there, and its second-order check offers
// a move of x to either side, 4 sqrt(eps) s at the least: to the right that is infinite. Away from
// s the row is met with miss = -1 and violated by 1 with miss = 1.
class BumpAtTheEnd : public NlpModel {
  public:
    explicit BumpAtTheEnd(double miss) : miss_(miss) {}
    Index n() const override { return 2; }
    Index me() const override { return 0; }
    Index mi() const override { return 3; }
    double eval_f(const Vec &x) const override { return (x(1) - 0.5) * (x(1) - 0.5); }
    Vec eval_grad(const Vec &x) const override { return vec({0.0, 2.0 * (x(1) - 0.5)}); }
    Vec eval_ce(const Vec &) const override { return Vec(0); }
    Vec eval_ci(const Vec &x) const override {
        asked_at_infinity += x.allFinite() ? 0 : 1;
        return vec({bump(x) + miss_, -std::atan(x(0) / 1e308), x(1) - 1.0});
    }
    SpMatRM eval_hess(const Vec &x, double s, const Vec &, const Vec &li) const override {
        const double t = x(0) - kStart;
        SpMatRM h(2, 2);
        h.insert(0, 0) = bump(x) > 0.0 ? li(0) * (t * t - 1.0) * bump(x) : 0.0;
        h.insert(1, 1) = 2.0 * s;
        h.makeCompressed();
        return h;
    }
    SpMatRM eval_jac_e(const Vec &) const override { return SpMatRM(0, 2); }
    SpMatRM eval_jac_i(const Vec &x) const override {
        asked_at_infinity += x.allFinite() ? 0 : 1;
        const double q = x(0) / 1e308;
        SpMatRM a(3, 2);
        a.insert(0, 0) = bump(x) > 0.0 ? -(x(0) - kStart) * bump(x) : 0.0;
        a.insert(1, 0) = -1e-308 / (1.0 + q * q);
        a.insert(2, 1) = 1.0;
        a.makeCompressed();
        return a;
    }
    const Vec &lower() const override { return lo_; }
    const Vec &upper() const override { return up_; }
    Vec start_point() const override { return vec({kStart, 0.0}); }

    static constexpr double kStart = std::numeric_limits<double>::max() * (1.0 - 1e-8);
    mutable int asked_at_infinity = 0;

  private:
    static double bump(const Vec &x) {
        return 2.0 * std::exp(-0.5 * (x(0) - kStart) * (x(0) - kStart));
    }
    double miss_;
    Vec lo_ = Vec::Constant(2, -std::numeric_limits<double>::infinity());
    Vec up_ = Vec::Constant(2, std::numeric_limits<double>::infinity());
};

// With the default radii.
void expect_no_move_to_infinity(SqpColumnScaling columns) {
    ASSERT_TRUE(std::isinf(BumpAtTheEnd::kStart *
                           (1.0 + 4.0 * std::sqrt(std::numeric_limits<double>::epsilon()))))
        << "premise";
    for (const bool feasible : {true, false}) {
        SCOPED_TRACE(feasible);
        const BumpAtTheEnd m(feasible ? -1.0 : 1.0);
        SqpOptions o;
        o.common.verbosity = Verbosity::kSilent;
        o.column_scaling = columns;
        SqpSolver s(o);
        SqpResult r;
        ASSERT_NO_THROW(r = s.solve(detail::problem_ref(m), m.start_point()));
        ASSERT_EQ(r.scaling.columns_active, columns != SqpColumnScaling::kOff) << "premise";
        EXPECT_EQ(r.counters.diagnostics.restoration_second_order_escapes, 1) << "premise";
        if (feasible) {
            EXPECT_EQ(r.status, SolveStatus::kOptimal) << r.message;
        } else {
            expect_infeasible(r);
        }
        EXPECT_TRUE(r.x.allFinite());
        EXPECT_NE(r.x(0), BumpAtTheEnd::kStart) << "the other side was taken";
        EXPECT_EQ(m.asked_at_infinity, 0);
    }
}

TEST(SqpColumnImage, TheSecondOrderCheckMovesNothingToInfinity) {
    expect_no_move_to_infinity(SqpColumnScaling::kOff);
}

TEST(SqpColumnImage, TheSecondOrderCheckMovesNothingToInfinityInYourVariables) {
    expect_no_move_to_infinity(SqpOptions{}.column_scaling);
    expect_no_move_to_infinity(SqpColumnScaling::kAlways);
}

// Without second derivatives the check takes differences of the Jacobian, sqrt(eps) s to the right
// of s, which is infinite. What the model answers there is no ground for a word.
TEST(SqpColumnImage, TheSecondOrderCheckTakesNoDifferenceAtInfinity) {
    for (const auto columns : {SqpColumnScaling::kOff, SqpColumnScaling::kAlways}) {
        SCOPED_TRACE(static_cast<int>(columns));
        const BumpAtTheEnd m(1.0);
        SqpOptions o;
        o.common.verbosity = Verbosity::kSilent;
        o.column_scaling = columns;
        o.hessian_mode = SqpHessianMode::kLbfgsDamped;
        SqpSolver s(o);
        const SqpResult r = s.solve(detail::problem_ref(m), m.start_point());
        EXPECT_EQ(r.counters.diagnostics.restoration_second_order_checks, 1) << "premise";
        EXPECT_EQ(m.asked_at_infinity, 0);
        EXPECT_EQ(r.scaling.columns_active, columns != SqpColumnScaling::kOff) << "premise";
        EXPECT_EQ(r.status, SolveStatus::kNumericalError) << r.message;
        EXPECT_EQ(r.stop_reason, StopReason::kEvaluationFailure);
        EXPECT_TRUE(r.x.allFinite());
    }
}

TEST(SqpColumnImage, TheMapSaysWhetherTheImageIsFinite) {
    const Vec d = vec({0x1p10, 0x1p-10});
    Vec x = vec({1.5, 2048.0});
    EXPECT_TRUE(detail::map_columns(x, d, detail::ColumnMap::kTimes));
    EXPECT_EQ(x(0), 1536.0);
    EXPECT_EQ(x(1), 2.0);
    EXPECT_TRUE(detail::map_columns(x, d, detail::ColumnMap::kOver));
    EXPECT_EQ(x(0), 1.5);
    EXPECT_EQ(x(1), 2048.0);
    for (const double v : {1e307, -1e307, std::numeric_limits<double>::quiet_NaN()}) {
        Vec times = vec({v, 0.0});
        EXPECT_FALSE(detail::map_columns(times, d, detail::ColumnMap::kTimes)) << v;
        Vec over = vec({0.0, v});
        EXPECT_FALSE(detail::map_columns(over, d, detail::ColumnMap::kOver)) << v;
    }
    Vec short_one = Vec::Ones(1);
    EXPECT_THROW((void)detail::map_columns(short_one, d, detail::ColumnMap::kTimes),
                 std::invalid_argument);
}

// min -g x + y  s.t.  c x = -1, c x <= -1, 0 <= x <= 1: x = 0 is the least violation, and there the
// multiplier of x >= 0 is 2 c, for c = 1.2e308 finite in scaled variables only. With g = c the sum
// grad f + J^T lambda is finite all the same, so the final measurement alone does not refuse it.
TEST(SqpColumnImage, ABoundMultiplierThatIsInfiniteInYourUnitsIsNoInfeasibility) {
    const auto solved = [](double c, double g) {
        QpProblem qp;
        qp.H = SpMatRM(2, 2);
        qp.g = vec({-g, 1.0});
        qp.Ae = rows({{c, 0.0}}, 2);
        qp.be = vec({-1.0});
        qp.Ai = rows({{c, 0.0}}, 2);
        qp.bi = vec({-1.0});
        qp.lower = vec({0.0, -1.0});
        qp.upper = vec({1.0, 1.0});
        const QpAsNlpModel m(std::move(qp), Vec::Zero(2));
        SqpOptions o;
        o.common.verbosity = Verbosity::kSilent;
        o.column_scaling = SqpColumnScaling::kAlways;
        SqpSolver s(o);
        return s.solve(detail::problem_ref(m), m.start_point());
    };
    const SqpResult below = solved(1e300, 1e300);
    ASSERT_TRUE(below.scaling.columns_active) << "premise";
    EXPECT_EQ(below.status, SolveStatus::kInfeasible) << below.message;
    EXPECT_EQ(below.z(0), 2e300);
    const SqpResult above = solved(1.2e308, 1.2e308);
    ASSERT_TRUE(above.scaling.columns_active) << "premise";
    ASSERT_FALSE(above.z.allFinite()) << "premise";
    ASSERT_EQ(above.evaluation_errors.count, 0) << "premise: the measurement is finite";
    EXPECT_EQ(above.status, SolveStatus::kNumericalError) << above.message;
    EXPECT_EQ(above.stop_reason, StopReason::kNonFiniteIterate);
    EXPECT_NE(above.message.find("a bound multiplier is not finite in your variables"),
              std::string::npos)
        << above.message;
    EXPECT_FALSE(above.infeasibility_certified);
    EXPECT_TRUE(above.x.allFinite());
    EXPECT_TRUE(above.warm_start.z().allFinite());
}

// The kind of problem above, c = g = 1.2e308: min -g x  s.t.  c x = -1, c x + 1 - y^2 <= 0,
// 0 <= x <= 1, |y| <= 2, from 0. At the start the second row is violated with slope 0 in y and
// falls to either side. With no escape allowed the second-order check refutes the point, which does
// not rest on the multiplier of x >= 0.
class RefutedBesideAnInfiniteMultiplier : public NlpModel {
  public:
    static constexpr double kBig = 1.2e308;
    Index n() const override { return 2; }
    Index me() const override { return 1; }
    Index mi() const override { return 1; }
    double eval_f(const Vec &x) const override { return -kBig * x(0); }
    Vec eval_grad(const Vec &) const override { return vec({-kBig, 0.0}); }
    Vec eval_ce(const Vec &x) const override { return vec({kBig * x(0) + 1.0}); }
    Vec eval_ci(const Vec &x) const override { return vec({kBig * x(0) + 1.0 - x(1) * x(1)}); }
    SpMatRM eval_hess(const Vec &, double, const Vec &, const Vec &li) const override {
        SpMatRM h(2, 2);
        h.insert(1, 1) = -2.0 * li(0);
        h.makeCompressed();
        return h;
    }
    SpMatRM eval_jac_e(const Vec &) const override { return rows({{kBig, 0.0}}, 2); }
    SpMatRM eval_jac_i(const Vec &x) const override {
        SpMatRM a(1, 2);
        a.insert(0, 0) = kBig;
        a.insert(0, 1) = -2.0 * x(1);
        a.makeCompressed();
        return a;
    }
    const Vec &lower() const override { return lo_; }
    const Vec &upper() const override { return up_; }
    Vec start_point() const override { return Vec::Zero(2); }

  private:
    Vec lo_ = vec({0.0, -2.0});
    Vec up_ = vec({1.0, 2.0});
};

TEST(SqpColumnImage, ARefutationStandsBesideABoundMultiplierThatIsInfiniteInYourUnits) {
    const RefutedBesideAnInfiniteMultiplier m;
    SqpOptions o;
    o.common.verbosity = Verbosity::kSilent;
    o.column_scaling = SqpColumnScaling::kAlways;
    o.advanced.max_restoration_escapes = 0;
    SqpSolver s(o);
    const SqpResult r = s.solve(detail::problem_ref(m), m.start_point());
    ASSERT_TRUE(r.scaling.columns_active) << "premise";
    ASSERT_FALSE(r.z.allFinite()) << "premise";
    EXPECT_EQ(r.status, SolveStatus::kNumericalError) << r.message;
    EXPECT_EQ(r.stop_reason, StopReason::kRestorationSecondOrderRefuted) << r.message;
    EXPECT_EQ(r.infeasibility_second_order, SecondOrderCheckState::kRefuted);
}

// A slope that a column factor hides from restoration's sub-solve gives no word. Here x has the
// factor 2^-17 for the sake of a slack row, so the violation of 0.1 x + 1 <= 0 falls with slope 0.1
// in the caller's units and 7.6e-7 in the scaled columns. The slope is a single term, not a
// difference of large ones; x = -10 is feasible.
TEST_P(SqpScaledVerdicts, ASlopeThatOnlyAColumnFactorHidesIsNoInfeasibility) {
    const QpAsNlpModel m = lp({0.0, 0.0}, {1e4, 0.1}, {}, {{0.1, 0.0}, {1e10, 1.0}}, {-1.0, 1e15});
    ASSERT_LE(m.eval_ci(vec({-20.0, 0.0})).maxCoeff(), 0.0) << "feasible";
    const SqpResult r = solve(m);
    ASSERT_TRUE(r.scaling.columns_active);
    ASSERT_LE(0.1 * r.scaling.column_min, 1e-6) << "the premise: hidden from the sub-solve";
    EXPECT_NE(r.status, SolveStatus::kInfeasible) << r.message;
    EXPECT_FALSE(r.infeasibility_certified);
}

// min 0.5 |x - x0|^2  s.t.  a' x <= 1e9, x <= 1, from x0, which misses x(0) <= 1. f can be
// evaluated at x0 only, so the solve ends at x0 through a failure exit.
class OnlyAtStart : public NlpModel {
  public:
    OnlyAtStart(double a0, double a1, double miss)
        : a_(vec({a0, a1})), x0_(vec({1.0 + miss, 1.0})) {}
    Index n() const override { return 2; }
    Index me() const override { return 0; }
    Index mi() const override { return 1; }
    double eval_f(const Vec &x) const override {
        if ((x - x0_).lpNorm<Eigen::Infinity>() > 1e-12) {
            throw EvaluationError("only at the start");
        }
        return 0.5 * (x - x0_).squaredNorm();
    }
    Vec eval_grad(const Vec &x) const override { return x - x0_; }
    Vec eval_ce(const Vec &) const override { return Vec(0); }
    Vec eval_ci(const Vec &x) const override { return Vec::Constant(1, a_.dot(x) - 1e9); }
    SpMatRM eval_hess(const Vec &, double s, const Vec &, const Vec &) const override {
        SpMatRM h(2, 2); // rows() drops zeros, and s can be 0
        h.insert(0, 0) = s;
        h.insert(1, 1) = s;
        h.makeCompressed();
        return h;
    }
    SpMatRM eval_jac_e(const Vec &) const override { return SpMatRM(0, 2); }
    SpMatRM eval_jac_i(const Vec &) const override { return rows({{a_(0), a_(1)}}, 2); }
    const Vec &lower() const override { return lo_; }
    const Vec &upper() const override { return up_; }
    Vec start_point() const override { return x0_; }

  private:
    Vec a_, x0_;
    Vec lo_ = Vec::Constant(2, -10.0);
    Vec up_ = Vec::Ones(2);
};

SqpOptions only_at_start_options(SqpColumnScaling columns) {
    SqpOptions o;
    o.column_scaling = columns;
    o.project_start_point = false;
    o.trust_region_initial = 0.5;
    o.advanced.max_restoration_entries = 0;
    return o;
}

// x(0) has a factor below 1, so its miss of 5e-5 is larger than the tolerance in scaled variables.
TEST_P(SqpScaledVerdicts, AMissInsideTheToleranceInYourUnitsIsAcceptable) {
    const OnlyAtStart m(0x1p14, 0x1p-14, 5e-5);
    for (const auto columns :
         {SqpColumnScaling::kOff, SqpColumnScaling::kAuto, SqpColumnScaling::kAlways}) {
        SCOPED_TRACE(static_cast<int>(columns));
        const SqpResult r = solve(m, only_at_start_options(columns));
        EXPECT_EQ(r.status, SolveStatus::kAcceptable) << r.message;
        EXPECT_NEAR(r.feasibility, 5e-5, 1e-8);
        ASSERT_EQ(r.scaling.columns_active, columns != SqpColumnScaling::kOff) << "premise";
    }
}

// x(0) has a factor above 1: its miss of 1e-2 is about 1e-5 in scaled variables. The status alone
// is a guard: the confirmation after the solve refuses the label too. The message shows that
// `finish` has not given it: it does not say that the confirmation took a label back. The threshold
// makes kAuto take column factors here.
TEST_P(SqpScaledVerdicts, AMissAboveTheToleranceInYourUnitsIsNotAcceptable) {
    const OnlyAtStart m(0x1p-10, 1.0, 1e-2);
    for (const auto columns :
         {SqpColumnScaling::kOff, SqpColumnScaling::kAuto, SqpColumnScaling::kAlways}) {
        SCOPED_TRACE(static_cast<int>(columns));
        SqpOptions options = only_at_start_options(columns);
        options.column_scaling_threshold = 2.0;
        const SqpResult r = solve(m, options);
        EXPECT_NE(r.status, SolveStatus::kAcceptable) << r.message;
        EXPECT_NE(r.status, SolveStatus::kOptimal) << r.message;
        EXPECT_EQ(r.message.find("acceptable tolerances in your units"), std::string::npos)
            << r.message;
        EXPECT_NEAR(r.feasibility, 1e-2, 1e-8);
        ASSERT_EQ(r.scaling.columns_active, columns != SqpColumnScaling::kOff) << "premise";
    }
}

} // namespace

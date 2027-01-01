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

#include <hven/detail/model/problem_access.h>
#include <hven/detail/sqp/sqp_solver_impl.h>
#include <hven/sqp/sqp_solver_types.h>

#include "qp/support/qp_as_nlp_model.h"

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

// One other line can write the word: SqpSolverImpl::map_status, for a QP status kInfeasible at the
// exit after a failed subproblem. No slope is read there. That it does not get that status is known
// from reading the driver only, no test shows it: the iteration hands every kInfeasible to the
// elastic step first, whose answer replaces it or which ends in restoration. Whoever changes that
// order has to guard this line as well.
//
// THE EXIT TEST IS THE ONLY GUARD between restoration's sub-solve and the word. The sub-solve runs
// in the scaled columns and is not told their factors. Here x has the factor 2^-17 for the sake of
// a slack row, so the violation of 0.1 x + 1 <= 0 falls with slope 0.1 in the caller's units and
// 7.6e-7 in the sub-solve's, which calls the point optimal. The slope is a single term, not a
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

} // namespace

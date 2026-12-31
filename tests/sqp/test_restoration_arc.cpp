// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// test_restoration_arc.cpp -- the arc of the restoration's second-order check
// (detail/sqp/globalization/second_order_certificate.h, question iii): a point from which the
// violation h falls along a curved line only.
//
// Every fixture has rows c(x) = x'Qx/2 + a'x + b, with one added power of x1 where a row has to be
// more than quadratic, and is checked at a point whose prices are written down by hand. The
// falls and lengths asserted follow from the fixture's note.

#include <cmath>
#include <initializer_list>
#include <limits>
#include <string>
#include <vector>

#include <Eigen/SparseCore>
#include <gtest/gtest.h>

#include <hven/core/compiler.h>
#include <hven/detail/model/problem_access.h>
#include <hven/detail/sqp/globalization/second_order_certificate.h>
#include <hven/detail/sqp/sqp_solver_impl.h>
#include <hven/sqp/sqp_solver.h>
#include <hven/sqp/sqp_solver_types.h>

#include "support/sqp_walk.h"

// by-value model callbacks, as every analytic fixture in this directory
HVEN_SUPPRESS_DEPRECATED_BEGIN

namespace hven {

using hven::test_support::with_sqp_walk;
namespace {

using detail::check_restoration_second_order;
using detail::NlpModel;
using detail::SecondOrderCheckInput;
using detail::SecondOrderCheckResult;
using detail::SecondOrderLimitedReason;
using detail::SecondOrderOutcome;
using detail::SecondOrderTier;

constexpr double kInf = std::numeric_limits<double>::infinity();

struct Entry {
    Index i, j;
    double v;
};

/// c(x) = x'Qx/2 + a'x + b + quartic x1^4; Q from its entries on and above the diagonal.
struct Quadratic {
    Mat Q;
    Vec a;
    double b = 0.0, quartic = 0.0;
};

Quadratic row(Index n, std::initializer_list<Entry> q, std::initializer_list<Entry> a, double b,
              double quartic = 0.0) {
    Quadratic r;
    r.Q = Mat::Zero(n, n);
    r.a = Vec::Zero(n);
    r.b = b;
    r.quartic = quartic;
    for (const Entry &e : q) {
        r.Q(e.i, e.j) = e.v;
        r.Q(e.j, e.i) = e.v;
    }
    for (const Entry &e : a) {
        r.a(e.i) = e.v;
    }
    return r;
}

/// min |x - goal|^2/2 over the rows and the bounds.
struct QuadraticModel final : NlpModel {
    Index n_;
    std::vector<Quadratic> eq_, in_;
    Vec lo_, up_, goal_, x0_;
    double domain_ = kInf; ///< the equality rows are not finite where |x1| is larger

    QuadraticModel(Index n, std::vector<Quadratic> eq, std::vector<Quadratic> in)
        : n_(n), eq_(std::move(eq)), in_(std::move(in)), lo_(Vec::Constant(n, -kInf)),
          up_(Vec::Constant(n, kInf)), goal_(Vec::Zero(n)), x0_(Vec::Zero(n)) {}

    static Vec values(const std::vector<Quadratic> &rows, const Vec &x) {
        Vec c(static_cast<Index>(rows.size()));
        for (Index k = 0; k < c.size(); ++k) {
            const Quadratic &r = rows[static_cast<std::size_t>(k)];
            c(k) = 0.5 * x.dot(r.Q * x) + r.a.dot(x) + r.b + r.quartic * std::pow(x(0), 4);
        }
        return c;
    }
    SpMatRM jacobian(const std::vector<Quadratic> &rows, const Vec &x) const {
        SpMatRM J(static_cast<Index>(rows.size()), n_);
        for (Index k = 0; k < J.rows(); ++k) {
            const Quadratic &r = rows[static_cast<std::size_t>(k)];
            Vec g = r.Q * x + r.a;
            g(0) += 4.0 * r.quartic * std::pow(x(0), 3);
            for (Index j = 0; j < n_; ++j) {
                J.insert(k, j) = g(j);
            }
        }
        J.makeCompressed();
        return J;
    }
    Index n() const override { return n_; }
    Index me() const override { return static_cast<Index>(eq_.size()); }
    Index mi() const override { return static_cast<Index>(in_.size()); }
    const Vec &lower() const override { return lo_; }
    const Vec &upper() const override { return up_; }
    Vec start_point() const override { return x0_; }
    double eval_f(const Vec &x) const override { return 0.5 * (x - goal_).squaredNorm(); }
    Vec eval_grad(const Vec &x) const override { return x - goal_; }
    Vec eval_ce(const Vec &x) const override {
        return std::abs(x(0)) > domain_ ? Vec(Vec::Constant(me(), std::nan(""))) : values(eq_, x);
    }
    Vec eval_ci(const Vec &x) const override { return values(in_, x); }
    SpMatRM eval_jac_e(const Vec &x) const override { return jacobian(eq_, x); }
    SpMatRM eval_jac_i(const Vec &x) const override { return jacobian(in_, x); }
    SpMatRM eval_hess(const Vec &x, double s, const Vec &le, const Vec &li) const override {
        Mat H = s * Mat::Identity(n_, n_);
        const auto add = [&](const std::vector<Quadratic> &rows, const Vec &y) {
            for (Index k = 0; k < y.size(); ++k) {
                const Quadratic &r = rows[static_cast<std::size_t>(k)];
                H += y(k) * r.Q;
                H(0, 0) += y(k) * 12.0 * r.quartic * x(0) * x(0);
            }
        };
        add(eq_, le);
        add(in_, li);
        SpMatRM S(n_, n_);
        for (Index i = 0; i < n_; ++i) {
            for (Index j = i; j < n_; ++j) {
                S.insert(i, j) = H(i, j);
            }
        }
        S.makeCompressed();
        return S;
    }
};

double violation(const QuadraticModel &m, const Vec &x) {
    return m.eval_ce(x).lpNorm<1>() + m.eval_ci(x).cwiseMax(0.0).sum();
}

SecondOrderCheckResult check(const QuadraticModel &m, const Vec &x, const Vec &le, const Vec &li,
                             bool exact = true) {
    SecondOrderCheckInput in;
    in.model = &m;
    in.x = x;
    in.lambda_e = le;
    in.lambda_i = li;
    in.feas_tol = 1e-6;
    in.stationarity_tol = 1e-6;
    in.exact_hessian = exact;
    return check_restoration_second_order(in);
}

/// Refuted along an arc: the lower point is in the box, its violation is the one reported, and the
/// fall that decided is larger than its rounding.
void expect_refuted_along_an_arc(const QuadraticModel &m, const SecondOrderCheckResult &r) {
    ASSERT_EQ(r.outcome, SecondOrderOutcome::kRefuted)
        << "reason " << static_cast<int>(r.limited_reason);
    ASSERT_EQ(r.x_escape.size(), m.n());
    EXPECT_TRUE((r.x_escape.array() >= m.lo_.array()).all());
    EXPECT_TRUE((r.x_escape.array() <= m.up_.array()).all());
    EXPECT_EQ(r.h_escape, violation(m, r.x_escape));
    EXPECT_LT(r.h_escape, r.h0);
    EXPECT_GT(r.arc_rounding, 0.0);
    EXPECT_GT(r.arc_fall, r.arc_rounding);
}

/// x1 + x2 = 5/2 and |x|^2 >= 9/2 at (3/2, 3/2): the first row is violated by 1/2, the second is on
/// its kink with price 1/3. Along x1 + x2 = 3 the second row leaves its kink inwards and h stays at
/// 1/2; the arc on the circle has curvature -2/3. (5/2, 0) is feasible.
QuadraticModel line_and_circle() {
    QuadraticModel m(2, {row(2, {}, {{0, 0, 1.0}, {1, 0, 1.0}}, -2.5)},
                     {row(2, {{0, 0, -2.0}, {1, 1, -2.0}}, {}, 4.5)});
    return m;
}

TEST(RestorationArc, ACurvedRowOnItsKinkIsFollowed) {
    const QuadraticModel m = line_and_circle();
    const SecondOrderCheckResult r = check(m, Vec{{1.5, 1.5}}, Vec{{1.0}}, Vec{{1.0 / 3.0}});
    ASSERT_NO_FATAL_FAILURE(expect_refuted_along_an_arc(m, r));
    EXPECT_NEAR(r.composite_curvature, -2.0 / 3.0, 1e-12);
    EXPECT_NEAR(r.h0, 0.5, 1e-15);
    EXPECT_NEAR(r.arc_fall, r.probe_step * r.probe_step / 3.0, 1e-3);
}

TEST(RestorationArc, DifferencedSecondDerivativesNeverFollowAnArc) {
    const QuadraticModel m = line_and_circle();
    const SecondOrderCheckResult r = check(m, Vec{{1.5, 1.5}}, Vec{{1.0}}, Vec{{1.0 / 3.0}}, false);
    EXPECT_EQ(r.outcome, SecondOrderOutcome::kLimited);
    EXPECT_EQ(r.hessian_evals, 0);
    EXPECT_EQ(r.arc_fall, 0.0);
}

TEST(RestorationArc, EveryRowOnItsKinkIsHeldAtOnce) {
    // 1 - x^2/2 = 0, y - x^2/2 = 0, z - x^2 = 0 at 0, both last prices 0: w = (0, 1, 2), and h
    // falls as t^2/2 on the arc (t, t^2/2, t^2). Straight, the two rows add 3/2 t^2.
    const QuadraticModel m(3,
                           {row(3, {{0, 0, -1.0}}, {}, 1.0),
                            row(3, {{0, 0, -1.0}}, {{1, 0, 1.0}}, 0.0),
                            row(3, {{0, 0, -2.0}}, {{2, 0, 1.0}}, 0.0)},
                           {});
    const SecondOrderCheckResult r = check(m, Vec::Zero(3), Vec{{1.0, 0.0, 0.0}}, Vec(0));
    ASSERT_NO_FATAL_FAILURE(expect_refuted_along_an_arc(m, r));
    EXPECT_NEAR(r.composite_curvature, -1.0, 1e-12);
    EXPECT_NEAR(r.arc_fall, 0.5 * r.probe_step * r.probe_step, 1e-12);
}

TEST(RestorationArc, ARowAtTheEndOfItsPriceJoinsWhenItWouldCost) {
    // 1 - x^2/2 = 0 and z + x^2/2 <= 0 at 0 with price 0. That price allows the row to fall
    // freely, but along x it rises and costs as much as the first row gains; w = (0, -1) holds it.
    const QuadraticModel m(2, {row(2, {{0, 0, -1.0}}, {}, 1.0)},
                           {row(2, {{0, 0, 1.0}}, {{1, 0, 1.0}}, 0.0)});
    const SecondOrderCheckResult r = check(m, Vec::Zero(2), Vec{{1.0}}, Vec{{0.0}});
    ASSERT_NO_FATAL_FAILURE(expect_refuted_along_an_arc(m, r));
    EXPECT_NEAR(r.composite_curvature, -1.0, 1e-12);
}

TEST(RestorationArc, ABoundWithAPriceMayBeLeft) {
    // h = |1 + z| + max(0, -2z - u^2/2), z <= 0, at 0. The price mu of the inequality is only
    // known to be at least 1/2; with 3/4 the bound on z has the price 1/2. Holding both the row and
    // the bound is impossible, so the prices move until the bound's reaches 0: z = -u^2/4 and
    // h = 1 - u^2/4. (2, -1) is feasible.
    QuadraticModel m(2, {row(2, {}, {{1, 0, 1.0}}, 1.0)},
                     {row(2, {{0, 0, -1.0}}, {{1, 0, -2.0}}, 0.0)});
    m.up_(1) = 0.0;
    const SecondOrderCheckResult r = check(m, Vec::Zero(2), Vec{{1.0}}, Vec{{0.75}});
    ASSERT_NO_FATAL_FAILURE(expect_refuted_along_an_arc(m, r));
    EXPECT_NEAR(r.composite_curvature, -0.5, 1e-12);
    EXPECT_LT(r.x_escape(1), 0.0) << "the bound is left";
}

TEST(RestorationArc, APriceThatIsNotDeterminedRefutesNothing) {
    // 1 + x^2/2 = 0 and -x^2 = 0 at 0. The second row has no gradient, so any price of it is
    // stationary: 4/5 reads the curvature -3/5, -1 reads 3. No arc falls: h = 1 + 3/2 x^2.
    const QuadraticModel m(1, {row(1, {{0, 0, 1.0}}, {}, 1.0), row(1, {{0, 0, -2.0}}, {}, 0.0)},
                           {});
    const SecondOrderCheckResult r = check(m, Vec::Zero(1), Vec{{1.0, 0.8}}, Vec(0));
    EXPECT_EQ(r.outcome, SecondOrderOutcome::kLimited);
    EXPECT_LT(r.generator_curvature, -0.5) << "the fixture's premise";
    EXPECT_EQ(r.value_evals, 0) << "no step was tried";
}

TEST(RestorationArc, ACurvatureThatIsAnErrorOfThePriceRefutesNothing) {
    // 1 + z + x^2/2 = 0 and 2z + x^2 = 0 at 0: the price is -1/2 and its curvature 0. A price
    // wrong by 1e-9 reads -2e-9; the arc on the second row's kink has curvature 0.
    const QuadraticModel m(
        2, {row(2, {{0, 0, 1.0}}, {{1, 0, 1.0}}, 1.0), row(2, {{0, 0, 2.0}}, {{1, 0, 2.0}}, 0.0)},
        {});
    const SecondOrderCheckResult r = check(m, Vec::Zero(2), Vec{{1.0, -0.5 - 1e-9}}, Vec(0));
    EXPECT_EQ(r.outcome, SecondOrderOutcome::kLimited);
    EXPECT_LT(r.generator_curvature, -1e-9) << "the fixture's premise";
    EXPECT_EQ(r.value_evals, 0) << "no step was tried";
}

TEST(RestorationArc, AFallIsOneOnlyBeyondTheRounding) {
    // 1 - k x^2/2 = 0 and z - x^2/2 = 0 at 0. The longest step is 0.1 and the fall there 5e-3 k,
    // against a rounding of 2.3e-13 at the two points. k = 4e-10 falls by 2e-12: small, and more
    // than the rounding. k = 4e-11 promises 2e-13: no step is tried.
    for (const double k : {4e-10, 4e-11}) {
        const QuadraticModel m(
            2, {row(2, {{0, 0, -k}}, {}, 1.0), row(2, {{0, 0, -1.0}}, {{1, 0, 1.0}}, 0.0)}, {});
        const SecondOrderCheckResult r = check(m, Vec::Zero(2), Vec{{1.0, 0.0}}, Vec(0));
        if (k > 1e-10) {
            ASSERT_NO_FATAL_FAILURE(expect_refuted_along_an_arc(m, r));
            EXPECT_LT(r.arc_fall, 3e-12);
            EXPECT_GT(r.arc_rounding, 2e-13);
        } else {
            EXPECT_EQ(r.outcome, SecondOrderOutcome::kLimited);
            EXPECT_EQ(r.value_evals, 0);
        }
    }
}

TEST(RestorationArc, AStepThatDoesNotFallIsHalved) {
    // 1 - x^2/2 + 400 x^4 = 0 and z - x^2/2 = 0 at 0. The second derivatives know nothing of the
    // fourth power: h rises by 1.25e-3 at the first step, 0.05, and falls at half of it.
    const QuadraticModel m(
        2, {row(2, {{0, 0, -1.0}}, {}, 1.0, 400.0), row(2, {{0, 0, -1.0}}, {{1, 0, 1.0}}, 0.0)},
        {});
    const SecondOrderCheckResult r = check(m, Vec::Zero(2), Vec{{1.0, 0.0}}, Vec(0));
    ASSERT_NO_FATAL_FAILURE(expect_refuted_along_an_arc(m, r));
    EXPECT_LT(r.probe_step, 0.03);
    EXPECT_GE(r.value_evals, 2);
}

/// The violated row @p first with z - x^2/2 = 0 at 0, price 0: along x the second row costs what
/// the first may gain, and the arc z = t^2/2 holds it.
QuadraticModel with_a_parabola(const Quadratic &first) {
    return {2, {first, row(2, {{0, 0, -1.0}}, {{1, 0, 1.0}}, 0.0)}, {}};
}
const Vec kParabolaPrices = Vec{{1.0, 0.0}};

TEST(RestorationArc, AFallWithinTheRoundingIsHalvedToo) {
    // 1 - k x^2/2 + p x^4 with k = 4e-9: at the first step, 0.05, the two terms cancel to a fall of
    // 1e-13, below the rounding of 2.3e-13. At half of it h falls by 9e-13.
    const QuadraticModel m = with_a_parabola(row(2, {{0, 0, -4e-9}}, {}, 1.0, 7.84e-7));
    const SecondOrderCheckResult r = check(m, Vec::Zero(2), kParabolaPrices, Vec(0));
    ASSERT_NO_FATAL_FAILURE(expect_refuted_along_an_arc(m, r));
    EXPECT_LT(r.probe_step, 0.03);
}

TEST(RestorationArc, AStepWithoutAValueIsHalved) {
    QuadraticModel m = with_a_parabola(row(2, {{0, 0, -1.0}}, {}, 1.0));
    m.domain_ = 0.03;
    const SecondOrderCheckResult r = check(m, Vec::Zero(2), kParabolaPrices, Vec(0));
    ASSERT_NO_FATAL_FAILURE(expect_refuted_along_an_arc(m, r));
    EXPECT_LE(std::abs(r.x_escape(0)), 0.03);
}

TEST(RestorationArc, ASlopeThatTheStepCannotOvercomeEndsIt) {
    // 1 + 5e-7 x - 1e-6 x^2/2 with x >= 0: h rises up to x = 1 and is lower only beyond 2, far
    // outside the local radius 0.1.
    QuadraticModel m = with_a_parabola(row(2, {{0, 0, -1e-6}}, {{0, 0, 5e-7}}, 1.0));
    m.lo_(0) = 0.0;
    const SecondOrderCheckResult r = check(m, Vec::Zero(2), kParabolaPrices, Vec(0));
    EXPECT_EQ(r.outcome, SecondOrderOutcome::kLimited);
    EXPECT_NEAR(r.composite_curvature, -1e-6, 1e-12) << "the arc was found";
    EXPECT_EQ(r.value_evals, 0);
}

TEST(RestorationArc, ASlopeCountsWithItsSign) {
    // |1 + s x - 1e-6 x^2/2| with s = +-5e-7, a slope below the stationarity tolerance, and the
    // same row with the other sign. Up to the local radius 0.1 the slope is worth 5e-8 and the
    // curvature 5e-9: h falls on the side where the slope falls too, and only there.
    for (const double sigma : {1.0, -1.0}) {
        for (const double s : {5e-7, -5e-7}) {
            const QuadraticModel m =
                with_a_parabola(row(2, {{0, 0, -1e-6 * sigma}}, {{0, 0, s * sigma}}, sigma));
            const SecondOrderCheckResult r =
                check(m, Vec::Zero(2), Vec{{sigma, kParabolaPrices(1)}}, Vec(0));
            ASSERT_NO_FATAL_FAILURE(expect_refuted_along_an_arc(m, r));
            EXPECT_NEAR(r.composite_curvature, -1e-6, 1e-12);
            EXPECT_LT(s * r.x_escape(0), 0.0) << "the side on which h falls";
            EXPECT_GT(r.arc_fall, 5e-9) << "more than the curvature alone gives";
        }
    }
}

TEST(RestorationArc, TheSlopeOfARowThatLeavesItsKinkCounts) {
    // The model of ASlopeThatTheStepCannotOvercomeEndsIt with its slope split between the violated
    // row, -1 + 5e-7, and x <= 0 on its kink with price 1, which every step to x > 0 violates.
    QuadraticModel m = with_a_parabola(row(2, {{0, 0, -1e-6}}, {{0, 0, -1.0 + 5e-7}}, 1.0));
    m.in_.push_back(row(2, {}, {{0, 0, 1.0}}, 0.0));
    m.lo_(0) = 0.0;
    const SecondOrderCheckResult r = check(m, Vec::Zero(2), kParabolaPrices, Vec{{1.0}});
    EXPECT_EQ(r.outcome, SecondOrderOutcome::kLimited);
    EXPECT_NEAR(r.composite_curvature, -1e-6, 1e-12) << "the arc was found";
    EXPECT_EQ(r.value_evals, 0);
}

TEST(RestorationArc, ADirectionThatAPriceExcludesReadsNoFurtherRow) {
    // The model of TwoRowsThatNoOnePriceExcludesAreNeverPassed and an inactive row. The prices end
    // the work on a direction; the arc's own evaluation would read the inactive row first.
    const std::vector<Quadratic> eq = {row(2, {{0, 0, -1.0}, {1, 1, 1.0}}, {}, 1.0),
                                       row(2, {{0, 0, 1.0}, {0, 1, -1.0}}, {}, 0.0)};
    const Vec le{{1.0, 0.0}};
    const SecondOrderCheckResult r = check(QuadraticModel(2, eq, {}), Vec::Zero(2), le, Vec(0));
    const SecondOrderCheckResult with = check(
        QuadraticModel(2, eq, {row(2, {}, {{0, 0, 1.0}}, -10.0)}), Vec::Zero(2), le, Vec::Zero(1));
    EXPECT_EQ(r.outcome, SecondOrderOutcome::kLimited);
    EXPECT_EQ(with.outcome, SecondOrderOutcome::kLimited);
    EXPECT_EQ(with.hessian_evals, r.hessian_evals);
}

TEST(RestorationArc, ABoundOnTheWayEndsTheStep) {
    // z <= 1e-4 is reached at t = 0.0141.
    QuadraticModel m = with_a_parabola(row(2, {{0, 0, -1.0}}, {}, 1.0));
    m.up_(1) = 1e-4;
    const SecondOrderCheckResult r = check(m, Vec::Zero(2), kParabolaPrices, Vec(0));
    ASSERT_NO_FATAL_FAILURE(expect_refuted_along_an_arc(m, r));
    EXPECT_LE(r.probe_step, 0.0142);
}

TEST(RestorationArc, AViolatedRowKeepsItsSign) {
    // 1e-3 - x^2/2 reaches 0 at t = 0.0447.
    const QuadraticModel m = with_a_parabola(row(2, {{0, 0, -1.0}}, {}, 1e-3));
    const SecondOrderCheckResult r = check(m, Vec::Zero(2), kParabolaPrices, Vec(0));
    ASSERT_NO_FATAL_FAILURE(expect_refuted_along_an_arc(m, r));
    EXPECT_LE(r.probe_step, 0.0448);
}

TEST(RestorationArc, ARowThatLeftItsKinkDoesNotComeBack) {
    // 1 - x = 0, x - 25 x^2 <= 0 with price 1, and z - 30 x^2 = 0 with price 0, at 0. Along x > 0
    // the slopes of the first two cancel and the second one leaves its kink; it is back at t =
    // 0.04.
    const QuadraticModel m(
        2, {row(2, {}, {{0, 0, -1.0}}, 1.0), row(2, {{0, 0, -60.0}}, {{1, 0, 1.0}}, 0.0)},
        {row(2, {{0, 0, -50.0}}, {{0, 0, 1.0}}, 0.0)});
    const SecondOrderCheckResult r = check(m, Vec::Zero(2), kParabolaPrices, Vec{{1.0}});
    ASSERT_NO_FATAL_FAILURE(expect_refuted_along_an_arc(m, r));
    EXPECT_NEAR(r.composite_curvature, -50.0, 1e-9);
    EXPECT_LE(r.probe_step, 0.04);
}

TEST(RestorationArc, TheWholeMoveIsBoundedAndNotTheStepAlone) {
    // 1 - x^2/2 = 0 and 1e-6 z - x^2/2 = 0 at 0: w = (0, 1e6), so a step t moves z by 5e5 t^2. The
    // move that decides stays within the local radius 0.1 and the doubled one within 100.
    const QuadraticModel m(
        2, {row(2, {{0, 0, -1.0}}, {}, 1.0), row(2, {{0, 0, -1.0}}, {{1, 0, 1e-6}}, 0.0)}, {});
    const SecondOrderCheckResult r = check(m, Vec::Zero(2), Vec{{1.0, 0.0}}, Vec(0));
    ASSERT_NO_FATAL_FAILURE(expect_refuted_along_an_arc(m, r));
    EXPECT_LE(5e5 * r.probe_step * r.probe_step, 0.1);
    EXPECT_LE(r.x_escape.norm(), 100.0);
}

TEST(RestorationArc, AnInactiveRowBoundsTheStepWithItsThirdOrder) {
    // 1 - x^2/2 = 0 and y - x^2 = 0 at 0, with +-1000 x y <= 1e-3. On the arc y = t^2 the last two
    // rows change by 1000 t^3 alone, which their second derivative along it does not show. They
    // hold up to t = 0.01, and the first step evaluated already falls.
    const QuadraticModel m(
        2, {row(2, {{0, 0, -1.0}}, {}, 1.0), row(2, {{0, 0, -2.0}}, {{1, 0, 1.0}}, 0.0)},
        {row(2, {{0, 1, 1000.0}}, {}, -1e-3), row(2, {{0, 1, -1000.0}}, {}, -1e-3)});
    const SecondOrderCheckResult r = check(m, Vec::Zero(2), Vec{{1.0, 0.0}}, Vec{{0.0, 0.0}});
    ASSERT_NO_FATAL_FAILURE(expect_refuted_along_an_arc(m, r));
    EXPECT_LE(r.probe_step, 0.01);
    EXPECT_EQ(r.value_evals, 2) << "the step that falls, and the doubled one that does not";
}

TEST(RestorationArc, AFixedVariableStaysWhateverItsPrice) {
    // 1 - x^2/2 = 0 and y - x^2/2 = 0 at 0 with y fixed at 0: h = 1 for small x. The bounds' price
    // is 0; read as a bound at the end of its price, y would move and the arc read -1.
    QuadraticModel m(
        2, {row(2, {{0, 0, -1.0}}, {}, 1.0), row(2, {{0, 0, -1.0}}, {{1, 0, 1.0}}, 0.0)}, {});
    m.lo_(1) = m.up_(1) = 0.0;
    const SecondOrderCheckResult r = check(m, Vec::Zero(2), Vec{{1.0, 0.0}}, Vec(0));
    EXPECT_EQ(r.outcome, SecondOrderOutcome::kLimited);
    EXPECT_NEAR(r.composite_curvature, 0.0, 1e-12);
    EXPECT_EQ(r.value_evals, 0);
}

TEST(RestorationArc, TwoRowsThatNoOnePriceExcludesAreNeverPassed) {
    // 1 + (y^2 - x^2)/2 = 0 and (x^2 - 2xy)/2 = 0 at 0, the second price 0. Each direction that
    // the search finds has a price that excludes arcs along it, but h(2t, t) = 1 - 3/2 t^2: the
    // point is no local minimizer, and the check has no answer.
    const QuadraticModel m(2,
                           {row(2, {{0, 0, -1.0}, {1, 1, 1.0}}, {}, 1.0),
                            row(2, {{0, 0, 1.0}, {0, 1, -1.0}}, {}, 0.0)},
                           {});
    EXPECT_LT(violation(m, Vec{{0.2, 0.1}}), 1.0) << "the fixture's premise";
    const SecondOrderCheckResult r = check(m, Vec::Zero(2), Vec{{1.0, 0.0}}, Vec(0));
    EXPECT_EQ(r.outcome, SecondOrderOutcome::kLimited);
}

TEST(RestorationArc, PassedSpeaksOfTheSecondOrderOnly) {
    // h = |1 + xy| + |y - x^2| at 0 has the one price (1, 0) with curvature 0 on the critical line:
    // the second-order necessary condition holds, and h(-t, t^2) = 1 - t^3.
    const QuadraticModel m(
        2, {row(2, {{0, 1, 1.0}}, {}, 1.0), row(2, {{0, 0, -2.0}}, {{1, 0, 1.0}}, 0.0)}, {});
    EXPECT_LT(violation(m, Vec{{-0.1, 0.01}}), 1.0) << "the fixture's premise";
    const SecondOrderCheckResult r = check(m, Vec::Zero(2), Vec{{1.0, 0.0}}, Vec(0));
    EXPECT_EQ(r.outcome, SecondOrderOutcome::kPassed);
}

TEST(RestorationArc, TheHessianEvaluationsStayWithinTheirBound) {
    // The first fixture with as many inactive rows as the check may read second derivatives.
    QuadraticModel m = line_and_circle();
    for (Index k = 0; k < detail::kSecondOrderMaxCurvatureEvals; ++k) {
        m.in_.push_back(row(2, {}, {{0, 0, 1.0}}, -10.0));
    }
    Vec li = Vec::Zero(m.mi());
    li(0) = 1.0 / 3.0;
    const SecondOrderCheckResult r = check(m, Vec{{1.5, 1.5}}, Vec{{1.0}}, li);
    EXPECT_EQ(r.outcome, SecondOrderOutcome::kLimited);
    EXPECT_LE(r.hessian_evals, 3) << "none for a row that could not be read with the others";
}

TEST(RestorationArc, TheLargeTierFollowsTheArcToo) {
    // The fixture of two held rows with separable directions in which h curves up.
    constexpr Index n = 130;
    Quadratic first = row(n, {{0, 0, -1.0}}, {}, 1.0);
    for (Index j = 3; j < n; ++j) {
        first.Q(j, j) = 1.0;
    }
    const QuadraticModel m(n,
                           {first, row(n, {{0, 0, -1.0}}, {{1, 0, 1.0}}, 0.0),
                            row(n, {{0, 0, 2.0}}, {{2, 0, 1.0}}, 0.0)},
                           {});
    const SecondOrderCheckResult r = check(m, Vec::Zero(n), Vec{{1.0, 0.0, 0.0}}, Vec(0));
    EXPECT_EQ(r.tier, SecondOrderTier::kLarge);
    ASSERT_NO_FATAL_FAILURE(expect_refuted_along_an_arc(m, r));
    EXPECT_NEAR(r.composite_curvature, -1.0, 1e-6);
}

// Started at the point itself, with an objective that keeps x1 = x2: without the arc the solve ends
// there, although (5/2, 0) is feasible. On the walk, or with the active-set kernel.
void expect_the_solve_to_go_on(bool kernel) {
    QuadraticModel m = line_and_circle();
    m.goal_ = Vec{{1.5, 1.5}};
    m.x0_ = Vec{{1.5, 1.5}};
    SqpOptions o;
    o.common.max_iterations = 200;
    SqpSolver s(kernel ? o : with_sqp_walk(o));
    if (kernel) {
        detail::SqpSolverAccess::impl(s).use_active_set_kernel(true);
    }
    const SqpResult r = s.solve(detail::problem_ref(m), m.start_point());
    EXPECT_EQ(r.status, SolveStatus::kOptimal);
    EXPECT_LE(violation(m, r.x), 2e-6);
    EXPECT_GE(r.counters.diagnostics.restoration_second_order_escapes, 1);
}

TEST(RestorationArc, ASolveGoesOnFromTheLowerPoint) { expect_the_solve_to_go_on(false); }

TEST(RestorationArc, ASolveOnTheKernelGoesOnFromTheLowerPoint) { expect_the_solve_to_go_on(true); }

} // namespace
} // namespace hven

HVEN_SUPPRESS_DEPRECATED_END

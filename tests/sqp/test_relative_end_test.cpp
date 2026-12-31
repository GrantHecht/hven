// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// test_relative_end_test.cpp -- the slope of the constraint violation against the violation itself
// (detail/sqp/globalization/relative_end_test.h): by hand, against its statement in exact
// arithmetic, and in whole solves. And the point that a failed restoration phase reports.

#include <algorithm>
#include <cmath>
#include <functional>
#include <limits>
#include <optional>
#include <random>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#include <gtest/gtest.h>

#include <hven/detail/model/nlp_model.h>
#include <hven/detail/model/problem_access.h>
#include <hven/detail/sqp/globalization/relative_end_test.h>
#include <hven/detail/sqp/sqp_solver_impl.h>
#include <hven/sqp/sqp_solver_types.h>

#include "qp/support/cert_exact_oracle.h"
#include "support/build_fp_mode.h"
#include "support/sqp_walk.h"

namespace {

using hven::test_support::with_sqp_walk;

using namespace hven;
using hven::detail::RelativeEndTest;
using Mat = Eigen::MatrixXd;
constexpr double kInf = std::numeric_limits<double>::infinity();
constexpr double kTol = 1e-6;

// Rows A x + b + x' diag(q) x (one q per row), the equalities first.
struct Rows {
    Index me = 0;
    Mat A;
    Vec b;
    Mat q;
    Vec x, lo, up;
    Vec y;

    Rows(Index n, Index equalities, Index inequalities)
        : me(equalities), A(Mat::Zero(equalities + inequalities, n)),
          b(Vec::Zero(equalities + inequalities)), q(Mat::Zero(equalities + inequalities, n)),
          x(Vec::Zero(n)), lo(Vec::Constant(n, -kInf)), up(Vec::Constant(n, kInf)),
          y(Vec::Ones(equalities + inequalities)) {}
    Mat jacobian(const Vec &p) const { return A + 2.0 * q * p.asDiagonal(); }
    Vec values(const Vec &p) const { return A * p + b + q * p.cwiseAbs2(); }
    RelativeEndTest test(const Vec *units = nullptr, const SpMatRM *W = nullptr) const {
        const Mat J = jacobian(x);
        const Vec c = values(x);
        const Index mi = c.size() - me;
        return detail::relative_end_test(
            SpMatRM(J.topRows(me).sparseView()), SpMatRM(J.bottomRows(mi).sparseView()), c.head(me),
            c.tail(mi), x, lo, up, y.head(me), y.tail(mi), kTol, units, W);
    }
};

// 5e-7 x = 3e-6, which x = 6 satisfies.
Rows small_unit() {
    Rows r(1, 1, 0);
    r.A(0, 0) = 5e-7;
    r.b(0) = -3e-6;
    r.y(0) = -1.0;
    r.lo(0) = 0.0;
    return r;
}

TEST(RelativeEndTest, ASmallUnitIsNotASmallSlope) {
    Rows r = small_unit(); // violation 3e-6 less the tolerance, slope 5e-7 over the length 1
    EXPECT_NEAR(r.test().miss, 2e-6, 1e-15);
    EXPECT_NEAR(r.test().fall, 5e-7, 1e-15);
    EXPECT_FALSE(r.test().passes());
    r.up(0) = 0.0; // the way to 6 is closed
    EXPECT_EQ(r.test().fall, 0.0);
    EXPECT_TRUE(r.test().passes());
}

TEST(RelativeEndTest, AnInfiniteViolationAllowsNoSlope) {
    Rows r(1, 2, 0); // two values of 1.5e308 and a slope of 2
    r.A << 1.0, 1.0;
    r.b << 1.5e308, 1.5e308;
    EXPECT_EQ(r.test().miss, kInf);
    EXPECT_EQ(r.test().fall, 2.0 + 4.0 * 0x1p-53 * 2.0);
    EXPECT_FALSE(r.test().passes());
}

TEST(RelativeEndTest, TheLengthIsCutOnlyWhereTheViolationFalls) {
    Rows r = small_unit();
    r.x(0) = 0.25; // it falls upwards
    r.up(0) = 0.5;
    EXPECT_NEAR(r.test().fall, 5e-7 * 0.25, 1e-15);
    r.up(0) = kInf;
    EXPECT_NEAR(r.test().fall, 5e-7, 1e-15); // the bound at distance 0.25 below does not count
    r.x(0) = -300.0;
    r.lo(0) = -kInf;
    EXPECT_NEAR(r.test().fall, 5e-7 * 300.0, 1e-13);
}

TEST(RelativeEndTest, ASlopeBelowItsRoundingMayFallToEitherSide) {
    // K x1 - K x2 and -(K - s) x1 + K x2: the slope is s = 5e-7 in x1 and zero in x2, where both
    // rows have entries of 1e7. Only the bound above is near.
    Rows r(2, 0, 2);
    r.A << 1e7, -1e7, -(1e7 - 5e-7), 1e7;
    r.b << 1.0, 1.0;
    r.up << 0.0, 0.0;
    const double error = 4.0 * 0x1p-53 * 2e7;
    EXPECT_GE(r.test().fall, 2.0 * error);
    EXPECT_NEAR(r.test().miss, 2.0, 1e-5);
    r.lo << 0.0, 0.0;
    EXPECT_EQ(r.test().fall, 0.0);
}

TEST(RelativeEndTest, APriceOfTheWrongSignOnAnInequalityCountsAsNone) {
    Rows r(1, 0, 1);
    r.A(0, 0) = 1.0;
    r.b(0) = -5.0; // satisfied: a negative price would count its slack as violation
    r.y(0) = -1.0;
    EXPECT_EQ(r.test().miss, 0.0);
    EXPECT_FALSE(r.test().passes());
}

TEST(RelativeEndTest, ThePricedCurvatureIsTakenOffTheViolation) {
    Rows r(3, 0, 1);
    r.b(0) = 0.25;
    r.x << 3e5, -1e5, 7.0;
    const double plain = r.test().miss;
    Mat dense(3, 3);
    dense << 4.0, 0.5, 0.0, 0.0, -9.0, 0.0, 0.0, 0.0, 0.0;
    SpMatRM W = dense.sparseView(); // two entries in the first two columns, none in the third
    const double expected = 0x1p-43 * (2.0 * 4.0 * 9e10 + 2.0 * 9.0 * 1e10);
    EXPECT_GT(expected, 0.1);
    EXPECT_NEAR(plain - r.test(nullptr, &W).miss, expected, 1e-15);
    EXPECT_EQ(r.test(nullptr, &W).fall, r.test().fall);
    SpMatRM other(2, 2);
    EXPECT_THROW((void)r.test(nullptr, &other), std::invalid_argument);
    W.coeffRef(2, 2) = std::numeric_limits<double>::quiet_NaN();
    EXPECT_FALSE(r.test(nullptr, &W).passes()) << "a NaN is not skipped";
}

TEST(RelativeEndTest, TheVerdictDoesNotChangeWithTheUnitsOfTheColumns) {
    Rows r = small_unit();
    r.x(0) = 0.25;
    r.up(0) = 0.75;
    const RelativeEndTest plain = r.test();
    for (const double d : {0x1p-20, 0x1p10}) { // x = d s: J in s is J d
        Rows s = r;
        s.A *= d;
        s.x /= d;
        s.lo /= d;
        s.up /= d;
        const Vec units = Vec::Constant(1, d);
        EXPECT_DOUBLE_EQ(s.test(&units).fall, plain.fall);
        EXPECT_DOUBLE_EQ(s.test(&units).miss, plain.miss);
    }
}

TEST(RelativeEndTest, ANanDoesNotHoldAndWrongSizesThrow) {
    Rows r = small_unit();
    r.up(0) = 0.0;
    r.y(0) = std::numeric_limits<double>::quiet_NaN();
    EXPECT_FALSE(r.test().passes());
    r.lo = Vec::Zero(2);
    EXPECT_THROW(r.test(), std::invalid_argument);
}

// THE STATEMENT, IN EXACT ARITHMETIC. Affine rows with random doubles, a point x, prices, a box,
// and a point v of the box that meets the rows. Every double is taken for the number it is:
//   1. the computed F is at least the exact one, sum |g_j| r_j with the exact slopes g;
//   2. the computed M is at most the exact one, sum y_i c_i(x) - t |y_i|;
//   3. exact M <= -sum g_j (v_j - x_j), what the way to v wins;
//   4. so where the test holds, v is at least max(1, |x_j|) / theta away in some component j.
// 1 and 2 are the hypotheses about rounding under which 4 is a theorem, 3 is its main step.
TEST(RelativeEndTest, IsOnTheSafeSideOfItsExactStatement) {
    using cert_oracle::dy_abs;
    using cert_oracle::dy_add;
    using cert_oracle::dy_cmp;
    using cert_oracle::dy_mul;
    using cert_oracle::dy_neg;
    using cert_oracle::dy_sub;
    using cert_oracle::dy_zero;
    using cert_oracle::Dyadic;
    const auto ex = [](double v) { return cert_oracle::decode(v); };
    std::mt19937_64 gen(20261224);
    const auto in = [&gen](int a, int b) {
        return a + static_cast<int>(gen() % static_cast<unsigned long>(b - a + 1));
    };
    const auto real = [&in] { return in(-1000000, 1000000) / 999983.0; };
    int met = 0;
    int violated = 0;
    for (int trial = 0; trial < 4000; ++trial) {
        const Index n = in(1, 4);
        const Index me = in(0, 2);
        const Index mi = in(me == 0 ? 1 : 0, 3);
        const Index m = me + mi;
        Rows r(n, me, mi);
        Vec v(n);
        for (Index j = 0; j < n; ++j) {
            const double size = std::pow(10.0, in(-2, 5));
            r.x(j) = size * real();
            v(j) = in(0, 3) == 0 ? r.x(j) : size * real();
            const double low = std::min(v(j), r.x(j));
            const double high = std::max(v(j), r.x(j));
            const int side = in(0, 3); // at x or v, or a little beyond, or absent
            r.lo(j) = side == 0 ? -kInf : side == 1 ? low - 1e-3 : low;
            r.up(j) = in(0, 2) == 0 ? kInf : high;
        }
        for (Index i = 0; i < m; ++i) {
            const double unit = std::pow(10.0, in(-7, 6));
            for (Index j = 0; j < n; ++j) {
                r.A(i, j) = in(0, 2) == 0 ? 0.0 : unit * real();
            }
            r.b(i) = -r.A.row(i).dot(v); // met at v up to rounding
            r.y(i) = i < me ? real() : std::abs(real());
        }
        // Rows two and one of the same direction: slopes that nearly cancel.
        if (m >= 2 && in(0, 1) == 0) {
            r.A.row(m - 1) = -r.A.row(m - 2) * (1.0 + 1e-15 * in(-9, 9));
            r.b(m - 1) = -r.A.row(m - 1).dot(v);
            r.y(m - 1) = std::abs(r.y(m - 2));
            r.y(m - 2) = std::abs(r.y(m - 2));
        }
        const RelativeEndTest got = r.test();
        Dyadic miss = dy_zero();
        Dyadic win = dy_zero();
        Dyadic fall = dy_zero();
        bool v_meets = true;
        for (Index i = 0; i < m; ++i) {
            Dyadic at_x = ex(r.b(i));
            Dyadic at_v = ex(r.b(i));
            for (Index j = 0; j < n; ++j) {
                at_x = dy_add(at_x, dy_mul(ex(r.A(i, j)), ex(r.x(j))));
                at_v = dy_add(at_v, dy_mul(ex(r.A(i, j)), ex(v(j))));
            }
            v_meets = v_meets && dy_cmp(i < me ? dy_abs(at_v) : at_v, ex(kTol)) <= 0;
            miss = dy_add(miss,
                          dy_sub(dy_mul(ex(r.y(i)), at_x), dy_mul(ex(kTol), dy_abs(ex(r.y(i))))));
        }
        if (!v_meets) {
            continue; // rows of size 1e11, rounded by more than the tolerance
        }
        ++met;
        violated += cert_oracle::dy_sign(miss) > 0 ? 1 : 0;
        for (Index j = 0; j < n; ++j) {
            Dyadic g = dy_zero();
            for (Index i = 0; i < m; ++i) {
                g = dy_add(g, dy_mul(ex(r.y(i)), ex(r.A(i, j))));
            }
            const Dyadic step = dy_sub(ex(v(j)), ex(r.x(j)));
            win = dy_sub(win, dy_mul(g, step));
            const double length = std::max(1.0, std::abs(r.x(j)));
            const double bound = cert_oracle::dy_sign(g) > 0 ? r.lo(j) : r.up(j);
            Dyadic way = ex(length);
            if (std::isfinite(bound)) {
                const Dyadic room = dy_abs(dy_sub(ex(r.x(j)), ex(bound)));
                way = dy_cmp(room, way) < 0 ? room : way;
            }
            fall = dy_add(fall, dy_mul(dy_abs(g), way));
        }
        // Not in the allowances: the last places of F, and those of t |y|, which move t by less
        // than one part in 10^15.
        EXPECT_GE(dy_cmp(dy_mul(ex(got.fall), ex(1.0 + 0x1p-48)), fall), 0) << trial;
        const double last_places = 0x1p-50 * kTol * r.y.lpNorm<1>();
        EXPECT_LE(dy_cmp(ex(got.miss), dy_add(miss, ex(last_places))), 0) << trial;
        EXPECT_LE(dy_cmp(miss, win), 0) << trial;
        // No component of v - x is longer than 2.1e5, less than r_j / theta >= 1e6.
        EXPECT_FALSE(got.passes()) << trial;
    }
    EXPECT_GE(met, 3000);
    EXPECT_GE(violated, 1000);
}

// ---------------------------------------------------------------------------------------------
// Whole solves, each with the walk and with the active-set kernel (where the build has it).

class Problem final : public detail::NlpModel {
  public:
    explicit Problem(const Rows &rows) : r(rows), hess(Mat::Zero(r.x.size(), r.x.size())) {
        grad = Vec::Zero(r.x.size());
    }
    Rows r;
    Mat hess;
    Vec grad;
    std::vector<Mat> curvature; // of the rows, beside q; empty for none

    Index n() const override { return r.x.size(); }
    Index me() const override { return r.me; }
    Index mi() const override { return r.b.size() - r.me; }
    double eval_f(const Vec &x) const override {
        return no_objective && no_objective(x) ? std::numeric_limits<double>::quiet_NaN()
                                               : 0.5 * x.dot(hess * x) + grad.dot(x);
    }
    Vec eval_grad(const Vec &x) const override { return hess * x + grad; }
    /// Where it is set and true, the rows are NaN.
    std::function<bool(const Vec &)> unmeasurable;
    /// Where it is set and true, the objective is NaN.
    std::function<bool(const Vec &)> no_objective;
    Vec all(const Vec &x) const {
        Vec c = r.values(x);
        if (unmeasurable && unmeasurable(x)) {
            c.setConstant(std::numeric_limits<double>::quiet_NaN());
        }
        for (std::size_t i = 0; i < curvature.size(); ++i) {
            c(static_cast<Index>(i)) += 0.5 * x.dot(curvature[i] * x);
        }
        return c;
    }
    Vec eval_ce(const Vec &x) const override { return all(x).head(me()); }
    mutable Index inequality_reads = 0;
    Vec eval_ci(const Vec &x) const override {
        ++inequality_reads;
        return all(x).tail(mi());
    }
    SpMatRM jac(const Vec &x, Index from, Index count) const {
        Mat J = r.jacobian(x);
        for (std::size_t i = 0; i < curvature.size(); ++i) {
            J.row(static_cast<Index>(i)) += (curvature[i] * x).transpose();
        }
        SpMatRM out(count, n());
        for (Index i = 0; i < count; ++i) {
            for (Index j = 0; j < n(); ++j) {
                out.insert(i, j) = J(from + i, j);
            }
        }
        out.makeCompressed();
        return out;
    }
    SpMatRM eval_jac_e(const Vec &x) const override { return jac(x, 0, me()); }
    SpMatRM eval_jac_i(const Vec &x) const override { return jac(x, me(), mi()); }
    SpMatRM eval_hess(const Vec &, double sigma, const Vec &le, const Vec &li) const override {
        Vec price(me() + mi());
        price << le, li;
        Mat H = sigma * hess;
        H.diagonal() += 2.0 * r.q.transpose() * price;
        for (std::size_t i = 0; i < curvature.size(); ++i) {
            H += price(static_cast<Index>(i)) * curvature[i];
        }
        SpMatRM out(n(), n());
        for (Index i = 0; i < n(); ++i) {
            for (Index j = i; j < n(); ++j) {
                out.insert(i, j) = H(i, j);
            }
        }
        out.makeCompressed();
        return out;
    }
    const Vec &lower() const override { return r.lo; }
    const Vec &upper() const override { return r.up; }
    Vec start_point() const override { return r.x; }
    double largest_miss(const Vec &x) const {
        double worst = 0.0;
        const Vec c = all(x);
        for (Index i = 0; i < c.size(); ++i) {
            worst = std::max(worst, i < me() ? std::abs(c(i)) : c(i));
        }
        return worst;
    }
};

class RelativeEndTestSolve : public ::testing::TestWithParam<bool> {
  protected:
    void SetUp() override {
#if !defined(HVEN_HAS_QP_KERNEL) || !HVEN_HAS_QP_KERNEL
        if (GetParam()) {
            GTEST_SKIP() << "this build has no active-set kernel";
        }
#endif
    }
    static SqpResult solve(const Problem &p, double radius, bool row_scaling = true,
                           const std::function<void(const Vec &)> &on_phase_row = {},
                           StopToken stop = {}, int cap = 200, int escapes = 3,
                           bool correction = true) {
        SqpOptions o;
        o.common.verbosity = Verbosity::kSilent;
        o.common.max_iterations = cap;
        o.trust_region_initial = radius;
        o.row_scaling = row_scaling;
        o.advanced.max_restoration_escapes = escapes;
        o.advanced.second_order_correction = correction;
        SqpSolver s(GetParam() ? o : with_sqp_walk(o));
        if (on_phase_row) {
            s.set_iteration_callback(
                [&](const IterationEvent &e) {
                    if (e.sqp->depth > 0) {
                        on_phase_row(e.x);
                    }
                    return CallbackAction::kContinue;
                },
                kDefaultIterationPayload, CallbackScope::kIncludeRestoration);
        }
        if (GetParam()) {
            detail::SqpSolverAccess::impl(s).use_active_set_kernel(true);
        }
        SolveBudget budget;
        budget.stop = std::move(stop);
        return s.solve(detail::problem_ref(p), p.start_point(), budget);
    }
};
INSTANTIATE_TEST_SUITE_P(Engines, RelativeEndTestSolve, ::testing::Bool(),
                         [](const auto &i) { return i.param ? "Kernel" : "Walk"; });

// Ways through a phase that are arranged for the walk's. A phase of the kernel is judged by the
// violation and takes others (test_kernel_restoration_seams.cpp).
class RelativeEndTestWalkPhase : public RelativeEndTestSolve {};
INSTANTIATE_TEST_SUITE_P(Engines, RelativeEndTestWalkPhase, ::testing::Values(false),
                         [](const auto &) { return "Walk"; });

// The same facts on the kernel's own phase, which takes other ways than the walk's.
class RelativeEndTestKernelPhase : public RelativeEndTestSolve {};
INSTANTIATE_TEST_SUITE_P(Engines, RelativeEndTestKernelPhase, ::testing::Values(true),
                         [](const auto &) { return "Kernel"; });

TEST_P(RelativeEndTestKernelPhase, AnEntryPointThatIsHandedBackKeepsItsMultipliersOfBothKinds) {
    // x2 = 0.5, then 3 - 3 x1 <= 0 and twice 1.45 x1 + x1^2 / 4 <= 0. The sum of the violations is
    // least at x1 = 0.1, the largest single one at x1 = 1. From x1 = -5 the first inequality is met
    // at 1, where the objective x1 + (x2 - 2.5)^2 / 2 prices it with 1/3 and the equation with 2.
    // No linearized solution is left there. The phase lowers the sum, so the largest violation
    // grows with every step, and near 0.1 the rows have no value: it fails, and the solve hands
    // back the point it was entered from.
    Rows r(2, 1, 3);
    r.A << 0.0, 1.0, -3.0, 0.0, 1.45, 0.0, 1.45, 0.0;
    r.q(2, 0) = 0.25;
    r.q(3, 0) = 0.25;
    r.b << -0.5, 3.0, 0.0, 0.0;
    r.lo << -10.0, -10.0;
    r.up << 10.0, 10.0;
    r.x << -5.0, 0.5;
    Problem p(r);
    p.grad << 1.0, -2.5;
    p.hess.diagonal() << 0.0, 1.0;
    p.unmeasurable = [](const Vec &x) { return std::abs(x(0) - 0.1) < 0.05; };
    double lowest = kInf;
    const SqpResult s =
        solve(p, 3.0, false, [&](const Vec &x) { lowest = std::min(lowest, x(0)); });
    ASSERT_LT(lowest, 0.9) << "premise: a phase that has moved";
    EXPECT_EQ(s.status, SolveStatus::kNumericalError) << s.message;
    EXPECT_EQ(s.stop_reason, StopReason::kRestorationFailed) << s.message;
    EXPECT_NEAR(s.x(0), 1.0, 1e-9);
    EXPECT_NEAR(s.x(1), 0.5, 1e-9);
    ASSERT_EQ(s.lambda.size(), 4);
    EXPECT_NEAR(s.lambda(0), 2.0, 1e-6) << "the equation's price at the entry point";
    EXPECT_NEAR(s.lambda(1), 1.0 / 3.0, 1e-6) << "the inequality's price at the entry point";
    EXPECT_NEAR(s.lambda(2), 0.0, 1e-9);
    EXPECT_NEAR(s.lambda(3), 0.0, 1e-9);
}

TEST_P(RelativeEndTestKernelPhase, APointThatTheSecondOrderCheckRefutedIsNeverCalledInfeasible) {
    // 1 - x1 - x2^2 <= 0 and x1 + 1 <= 0, which (-1, 2) satisfies. Where x2 = 0 the sum of the
    // violations is 2 whatever x1 is, the slopes cancel exactly, and along x2 it falls to either
    // side: a saddle that only the second order shows.
    Rows r(2, 0, 2);
    r.A << -1.0, 0.0, 1.0, 0.0;
    r.q(0, 1) = -1.0;
    r.b << 1.0, 1.0;
    Problem p(r);
    p.hess.diagonal() << 1.0, 1.0;
    ASSERT_LE(p.largest_miss(Vec{{-1.0, 2.0}}), 0.0) << "premise: the problem has a solution";
    // Without a restart the solve ends there, with the check's word.
    const SqpResult stopped = solve(p, 1.0, false, {}, {}, 200, /*escapes=*/0);
    EXPECT_EQ(stopped.counters.diagnostics.restoration_second_order_refuted_stops, 1) << "premise";
    EXPECT_EQ(stopped.status, SolveStatus::kNumericalError) << stopped.message;
    EXPECT_EQ(stopped.stop_reason, StopReason::kRestorationSecondOrderRefuted) << stopped.message;
    EXPECT_FALSE(stopped.infeasibility_certified) << stopped.message;
    // With one the solve goes on from the lower point.
    const SqpResult on = solve(p, 1.0, false);
    EXPECT_GE(on.counters.diagnostics.restoration_second_order_escapes, 1) << "premise";
    EXPECT_EQ(on.status, SolveStatus::kOptimal) << on.message;
    EXPECT_LE(p.largest_miss(on.x), kTol);
}

TEST_P(RelativeEndTestSolve, ASquareWrittenOutThatRoundsAboveZeroIsNotCalledInfeasible) {
    // sum q_j (x_j - a_j)^2 <= rest, written out, from x = a: the slope is zero, the exact value is
    // not positive, and the last place of the terms is 1.5e-5.
    using cert_oracle::dy_add;
    using cert_oracle::dy_mul;
    const auto ex = [](double v) { return cert_oracle::decode(v); };
    std::mt19937 gen(5);
    std::uniform_int_distribution<int> digits(1 << 26, 1 << 27);
    int found = 0;
    for (int trial = 0; trial < 2000 && found < 5; ++trial) {
        Rows r(3, 0, 1);
        r.q << 1.0, 3.0, 1.0;
        cert_oracle::Dyadic sum = cert_oracle::dy_zero();
        double rounded = 0.0;
        for (Index j = 0; j < 3; ++j) {
            r.x(j) = 0x1p-9 * digits(gen);
            r.A(0, j) = -2.0 * r.q(0, j) * r.x(j);
            rounded += r.q(0, j) * r.x(j) * r.x(j);
            sum = dy_add(sum, dy_mul(ex(-r.q(0, j)), dy_mul(ex(r.x(j)), ex(r.x(j)))));
        }
        // The largest double at which the exact value is not positive.
        r.b(0) = std::nextafter(std::nextafter(rounded, kInf), kInf);
        while (cert_oracle::dy_sign(dy_add(sum, ex(r.b(0)))) > 0) {
            r.b(0) = std::nextafter(r.b(0), 0.0);
        }
        const Problem p(r);
        if (!(p.largest_miss(r.x) > 5e-6)) {
            continue; // not violated as evaluated
        }
        ++found;
        SCOPED_TRACE(trial);
        EXPECT_EQ(r.jacobian(r.x).cwiseAbs().maxCoeff(), 0.0) << "premise";
        for (const bool row_scaling : {false, true}) {
            const SqpResult s = solve(p, 1.0, row_scaling);
            // The violation lies on either side of the acceptable tolerance.
            EXPECT_TRUE(s.status == SolveStatus::kAcceptable ||
                        s.status == SolveStatus::kNumericalError)
                << s.message;
            EXPECT_FALSE(s.infeasibility_certified);
            EXPECT_NE(s.message.find("rounding in the values of the constraints"),
                      std::string::npos)
                << s.message;
        }
    }
    EXPECT_EQ(found, 5) << "premise";
}

TEST_P(RelativeEndTestSolve, ASmallUnitBesideABoundIsSolved) {
    for (const int side : {1, -1}) { // x >= 0 and its mirror image, from the bound
        for (const double radius : {0.1, 1.0, 10.0}) {
            Rows r = small_unit();
            if (side < 0) {
                r.A *= -1.0;
                std::swap(r.lo, r.up);
                r.lo(0) = -kInf;
            }
            Problem p(r);
            const SqpResult s = solve(p, radius);
            EXPECT_EQ(s.status, SolveStatus::kOptimal) << side << " " << radius;
            EXPECT_LE(p.largest_miss(s.x), kTol) << side << " " << radius;
        }
    }
}

TEST_P(RelativeEndTestSolve, ASmallUnitWithAnObjectiveIsNotCalledInfeasible) {
    // The objective x pulls back to the bound. With the radius 0.1 the solve ends as a refused
    // restoration, at a point within the tolerance; the status is not asked for here.
    for (const double radius : {0.1, 1.0, 10.0}) {
        Problem p(small_unit());
        p.grad(0) = 1.0;
        const SqpResult s = solve(p, radius);
        EXPECT_NE(s.status, SolveStatus::kInfeasible) << radius << s.message;
        EXPECT_LE(p.largest_miss(s.x), kTol) << radius;
    }
}

TEST_P(RelativeEndTestSolve, TwoLargeRowsThatNearlyCancelAreNotCalledInfeasible) {
    // K (x1 - x2) <= 0 and 1e-5 - (K - d) x1 + K x2 <= 0 hold at x1 = x2 = -1e-5 / d.
    for (const bool box : {false, true}) {
        for (const double d : {5e-7, 9e-7}) {
            for (const double radius : {0.1, 1.0, 10.0}) {
                Rows r(2, 0, 2);
                r.A << 1e7, -1e7, -(1e7 - d), 1e7;
                r.b << 0.0, 1e-5;
                if (box) {
                    r.up.setZero();
                }
                Problem p(r);
                // Without row scaling: with it, the older test did not call these infeasible.
                EXPECT_NE(solve(p, radius, false).status, SolveStatus::kInfeasible)
                    << box << " " << d << " " << radius;
            }
        }
    }
}

TEST_P(RelativeEndTestSolve, AProblemWithoutAFeasiblePointIsStillCalledInfeasible) {
    for (const double s : {3e-6, 1.0, 1e4}) { // s (x1 + x2) >= 3 s in [0, 1]^2
        Rows r(2, 0, 1);
        r.A << -s, -s;
        r.b << 3.0 * s;
        r.lo.setZero();
        r.up.setOnes();
        const SqpResult out = solve(Problem(r), 1.0);
        EXPECT_EQ(out.status, SolveStatus::kInfeasible) << s;
        EXPECT_EQ(out.stop_reason, StopReason::kNone) << s;
    }
    for (const double r1 : {1e-4, 1.0}) { // x <= 1 and x >= 1 + r1, between them the slopes cancel
        Rows r(1, 0, 2);
        r.A << 1.0, -1.0;
        r.b << -1.0, 1.0 + r1;
        EXPECT_EQ(solve(Problem(r), 1.0).status, SolveStatus::kInfeasible) << r1;
    }
}

// A phase that fails at a point whose largest miss is 7.35 after it has measured one of 6.90, where
// its slacks did not yet carry the violation.
Problem failing_phase() {
    Rows r(3, 1, 2);
    r.A << 0, 0, 1, 0, 0, 3, 0, 2, 0;
    r.b << -1, -6, 5;
    r.lo << -kInf, -1, -kInf;
    r.up << kInf, 0, 2;
    r.x << -1.5, 0.75, -0.75;
    Problem p(r);
    p.hess << 3, -1, 0, -1, 2, 0, 0, 0, 4;
    p.grad << 2, 4, 3;
    p.curvature = {Mat{{2, 0, 0}, {0, -1, 0}, {0, 0, 0}}, Mat::Zero(3, 3),
                   Mat{{2, 1, 0}, {1, 1, 0}, {0, 0, 2}}};
    return p;
}

// Another one, which measures points with a smaller sum of violations and a larger largest miss.
Problem failing_phase_with_two_measures() {
    Rows r(3, 0, 3);
    r.A << 0, -3, -1, -3, -1, 3, -3, 0, 3;
    r.A *= 0.1;
    r.b << 0.3, 0.5, 0.6;
    r.up << 8, kInf, 2;
    r.x << 1, 0.75, -1.5;
    Problem p(r);
    p.hess.diagonal() << 2, 0, 4;
    p.grad << 4, 4, -1;
    p.curvature = {Mat{{-0.1, 0, 0}, {0, 0.2, 0}, {0, 0, 0.2}},
                   Mat{{0.2, 0.1, 0}, {0.1, 0.2, 0}, {0, 0, 0.1}}, Mat::Zero(3, 3)};
    return p;
}

TEST_P(RelativeEndTestWalkPhase, AFailedPhaseReportsTheLeastViolationItMeasured) {
    for (const bool two_measures : {false, true}) {
        SCOPED_TRACE(two_measures);
        const Problem p = two_measures ? failing_phase_with_two_measures() : failing_phase();
        double least = kInf;
        const SqpResult s = solve(p, 1e3, false, [&](const Vec &x) {
            least = std::min(least, p.largest_miss(x.head(p.n())));
        });
        if (two_measures && s.status == SolveStatus::kInfeasible) {
            continue; // the last digits decide on which path this one goes
        }
        ASSERT_EQ(s.stop_reason, StopReason::kRestorationFailed) << "premise: " << s.message;
        EXPECT_LE(p.largest_miss(s.x), least + 1e-12);
        EXPECT_NEAR(s.feasibility, p.largest_miss(s.x), 1e-9);
    }
}

// x2 = 1/2, 3 - 3 x1 <= 0 and 16 + 4 x1 + 352 (x2 - 1/2)^2 <= 0. The first step goes from (1, 3/4)
// to (1, 1/2), where all rows linearized at the start hold. There the last row is 20, and no
// linearized step meets it and the one before. The phase goes along x1 to -4, where the sum of the
// two is least: one rises by 3 on the way and the other falls by 4. So the largest violation falls
// from 20 to 8.6 at x1 = -13/7 and rises to 15 again. With kShortRadius the phase has iterates
// in between.
constexpr double kShortRadius = 0.3;
Problem phase_that_passes_its_least_violation() {
    Rows r(2, 1, 2);
    r.A << 0, 1, -3, 0, 4, -352;
    r.b << -0.5, 3, 104;
    r.q(2, 1) = 352;
    r.x << 1, 0.75;
    Problem p(r);
    p.hess(1, 1) = 1;
    p.grad << 1, -2.5;
    return p;
}

TEST_P(RelativeEndTestSolve, APhaseThatEndsWhereTheRowsAreNaNReportsTheLeastViolationItHolds) {
    Problem p = phase_that_passes_its_least_violation();
    int rows = 0;
    double least = kInf;
    double last = kInf;
    (void)solve(p, kShortRadius, false, [&](const Vec &x) {
        ++rows;
        last = p.largest_miss(x.head(p.n()));
        least = std::min(least, last);
    });
    ASSERT_LT(least + 1.0, last) << "premise: a better point than the one the phase ends at";
    // The first reading after the phase's last row is the solve's own, at the point the phase
    // ended at. From then on that point has no values.
    int seen = 0;
    std::optional<Vec> end;
    p.unmeasurable = [&](const Vec &x) {
        if (seen == rows && !end) {
            end = x;
        }
        return end && x == *end;
    };
    const SqpResult s = solve(p, kShortRadius, false, [&](const Vec &) { ++seen; });
    ASSERT_TRUE(end) << "premise";
    EXPECT_EQ(s.status, SolveStatus::kNumericalError);
    EXPECT_EQ(s.stop_reason, StopReason::kRestorationNonFinite);
    EXPECT_NE(s.x, *end);
    EXPECT_NEAR(p.largest_miss(s.x), least, 1e-9) << "the best point that it held";
    EXPECT_NEAR(s.feasibility, p.largest_miss(s.x), 1e-9);
    EXPECT_TRUE(std::isfinite(s.stationarity)) << "with the multipliers held there";
}

TEST_P(RelativeEndTestSolve, AStoppedPhaseReturnsThePointItWasEnteredFrom) {
    // As documented (SolveResult::returned_pre_restoration_point), whatever the phase has measured.
    // The better point that the phase has measured is not evaluated again for this.
    Problem p = phase_that_passes_its_least_violation();
    int rows = 0;
    Vec began; // the phase's first point is the one it was entered from
    (void)solve(p, kShortRadius, false, [&](const Vec &x) {
        if (++rows == 1) {
            began = x.head(p.n());
        }
    });
    ASSERT_GT(rows, 2) << "premise: a phase of several iterations";
    // The same iterate, reached under an iteration limit: with the multipliers held there.
    std::optional<SqpResult> held;
    for (int cap = 1; cap < 20 && !held; ++cap) {
        SqpResult s = solve(p, kShortRadius, false, {}, {}, cap);
        if (s.status == SolveStatus::kIterationLimit &&
            (s.x - began).lpNorm<Eigen::Infinity>() <= 1e-12 && s.lambda.norm() > 0.0) {
            held = std::move(s);
        }
    }
    ASSERT_TRUE(held) << "premise";
    began = held->x; // the phase can begin a last digit beside it
    bool better = false;
    for (int stop_at = 1; stop_at < rows; ++stop_at) {
        SCOPED_TRACE(stop_at);
        StopSource stop;
        int seen = 0;
        std::vector<Vec> points;
        std::vector<Vec> asked_after; // the points of the rows' evaluations after the stop
        p.unmeasurable = [&](const Vec &x) {
            if (seen >= stop_at) {
                asked_after.push_back(x);
            }
            return false;
        };
        const SqpResult s = solve(
            p, kShortRadius, false,
            [&](const Vec &x) {
                ++seen;
                if (seen > stop_at) {
                    return;
                }
                points.push_back(x.head(p.n()));
                if (seen == stop_at) {
                    stop.request_stop();
                }
            },
            stop.token());
        p.unmeasurable = nullptr;
        ASSERT_EQ(s.status, SolveStatus::kInterrupted) << s.message;
        EXPECT_TRUE(s.returned_pre_restoration_point);
        EXPECT_EQ(s.x, began);
        EXPECT_EQ(s.lambda, held->lambda);
        EXPECT_EQ(s.z, held->z);
        for (const Vec &x : asked_after) {
            EXPECT_TRUE(x == points.back() || x == began) << x.transpose();
        }
        for (const Vec &x : points) {
            better = better || (p.largest_miss(x) < p.largest_miss(began) &&
                                p.largest_miss(x) < p.largest_miss(points.back()));
        }
    }
    EXPECT_TRUE(better) << "premise: a point better than the entry and than the last";
}

// A phase from here ends at (-1, 1), where the second-order check refutes it, and has passed (1,
// 1), which satisfies both rows, while its slacks did not yet carry that.
Problem phase_that_passes_a_feasible_point() {
    Rows r(2, 1, 1);
    r.A << -0.25, -0.25, 0, 0.75;
    r.b << 0.5, -0.75;
    r.q << 0, 0, -0.125, 0.125;
    r.lo << -kInf, 1;
    r.up << 3, 2;
    r.x << -2, 0;
    Problem p(r);
    p.hess.diagonal() << -1, 3;
    p.grad << 1, 4;
    return p;
}

// And from here one passes the only feasible point, 3, and ends at -3, which it takes for a point
// of least violation.
Problem phase_that_passes_the_only_feasible_point() {
    Rows r(1, 2, 2);
    r.A << 0, -2, 2, 0;
    r.b << -4.5, 6, -1.5, -6.5;
    r.q << 0.5, 0, -0.5, 0.5;
    Problem p(r);
    p.hess << 3;
    p.grad << 2;
    return p;
}

TEST_P(RelativeEndTestSolve, AFeasiblePointThatThePhaseMeasuredIsResumedFrom) {
    for (const bool only : {false, true}) {
        const Problem p = only ? phase_that_passes_the_only_feasible_point()
                               : phase_that_passes_a_feasible_point();
        const SqpResult s = solve(p, 10.0, !only);
        EXPECT_EQ(s.status, SolveStatus::kOptimal) << only << s.message;
        EXPECT_LE(p.largest_miss(s.x), kTol) << only;
    }
}

TEST_P(RelativeEndTestSolve, AFeasiblePointWithoutAnObjectiveIsNotResumedFrom) {
    // The solve then ends with no verdict: stalled, as one that has held a feasible point, or,
    // where restoration's own end has no objective either, as ended where the model is not finite.
    for (const bool only : {false, true}) {
        SCOPED_TRACE(only);
        Problem p = only ? phase_that_passes_the_only_feasible_point()
                         : phase_that_passes_a_feasible_point();
        p.no_objective = [&p](const Vec &x) { return p.largest_miss(x) <= kTol; };
        const SqpResult s = solve(p, 10.0, !only);
        // The kernel's phase ends at the only feasible point.
        const bool stalled = only && !GetParam();
        EXPECT_EQ(s.status, stalled ? SolveStatus::kStalled : SolveStatus::kNumericalError)
            << s.message;
        EXPECT_EQ(s.stop_reason, stalled ? StopReason::kNone : StopReason::kRestorationNonFinite);
        EXPECT_FALSE(s.infeasibility_certified);
        EXPECT_EQ(s.infeasibility_second_order, SecondOrderCheckState::kNotRun);
        EXPECT_GT(p.largest_miss(s.x), kTol) << "not the point without an objective";
    }
}

TEST_P(RelativeEndTestWalkPhase, AnEntryPointThatIsHandedBackKeepsItsMultipliers) {
    // -x^2 / 2 - 3 x - 6 = 0 has no solution: it is missed by 3 / 2 + (x + 3)^2 / 2, least at -3.
    // Whether a phase gets there or fails on its way is a matter of the last digits, so the way is
    // closed: within 0.32 of -3 the row has a value at one point only, the first at which it is
    // asked for. The main iteration comes to that point (-2.7056), prices the row there and finds
    // no step from it. Every other point that has a value is then worse, by 0.0078 at least, and
    // none of them is stationary: the phase cannot end but as failed, with nothing better found.
    Rows r(1, 1, 0);
    r.A << -3;
    r.b << -6;
    r.q << -0.5;
    r.up << 2;
    r.x << 0.5;
    Problem p(r);
    p.hess << 3;
    p.grad << 2;
    std::optional<double> entry;
    p.unmeasurable = [&](const Vec &x) {
        if (std::abs(x(0) + 3.0) >= 0.32) {
            return false;
        }
        if (!entry) {
            entry = x(0);
        }
        return x(0) != *entry;
    };
    int rows = 0;
    const SqpResult s = solve(p, 1e3, false, [&](const Vec &) { ++rows; });
    ASSERT_TRUE(entry) << "premise";
    EXPECT_NEAR(*entry, -2.7056, 1e-3) << "premise";
    ASSERT_GE(rows, 2) << "premise: a phase that has moved";
    EXPECT_EQ(s.status, SolveStatus::kNumericalError) << s.message;
    EXPECT_EQ(s.stop_reason, StopReason::kRestorationFailed) << s.message;
    EXPECT_EQ(s.x(0), *entry);
    EXPECT_GT(std::abs(s.lambda(0)), 100.0) << "the last subproblem's price, not the phase's";
    // The same iterate, reached under an iteration limit: with the multipliers held there.
    std::optional<SqpResult> held;
    for (int cap = 1; cap < 20 && !held; ++cap) {
        entry.reset();
        SqpResult h = solve(p, 1e3, false, {}, {}, cap);
        if (h.status == SolveStatus::kIterationLimit && h.x == s.x &&
            h.counters.restoration_entries == 0) {
            held = std::move(h);
        }
    }
    ASSERT_TRUE(held) << "premise";
    EXPECT_EQ(s.lambda, held->lambda);
    EXPECT_EQ(s.z, held->z);
}

// 0.3 x <= 3e5 and 0.3 x >= 3e5 + 1e-4 with x >= 0: the slopes cancel at x near 1e6, but what is
// allowed for their rounding, over a length of 1e6, is more than a millionth of the violation.
Rows contradiction_far_out() {
    Rows r(1, 0, 2);
    if (hven::test_support::kSaferFast) {
        // 0.25 and 2.5e5 are binary-exact; fast-math rounds 0.3 * 1e6 - 3e5 nonzero.
        r.A << 0.25, -0.25;
        r.b << -2.5e5, 2.5e5 + 1e-4;
    } else {
        r.A << 0.3, -0.3;
        r.b << -3e5, 3e5 + 1e-4;
    }
    r.lo.setZero();
    return r;
}

// 1e-5 - 1e-9 x - q x^2 <= 0 with 0 <= x <= w: met at w, and linearized at 0 without a solution.
Rows small_slope_that_curves(double q, double w) {
    Rows r(1, 0, 1);
    r.A << -1e-9;
    r.q << -q;
    r.b << 1e-5;
    r.lo.setZero();
    r.up.setConstant(w);
    return r;
}

TEST_P(RelativeEndTestSolve, TheSecondOrderCheckIsAskedWhereOnlyTheSlopeTestFails) {
    const Rows r = small_slope_that_curves(1.0099e-5, 1.0);
    Problem p(r);
    p.grad(0) = 1.0;
    const SqpResult s = solve(p, 1.0);
    EXPECT_EQ(s.status, SolveStatus::kOptimal) << s.message;
    if (!GetParam()) { // the kernel's phase does not come to that point
        EXPECT_GE(s.counters.diagnostics.restoration_second_order_escapes, 1);
    }
    EXPECT_LE(p.largest_miss(s.x), kTol);
}

TEST_P(RelativeEndTestWalkPhase, ARefutedPointThatTheSlopeTestRefusesIsNotCalledInfeasible) {
    // The same problem without an escape to the lower point. The solve gives the slope test's
    // reason, not the second-order check's, and not the one of rounding in the row's values, of
    // which there is none here.
    const Rows r = small_slope_that_curves(1.0099e-5, 1.0);
    Problem p(r);
    p.grad(0) = 1.0;
    SqpOptions o = with_sqp_walk();
    o.common.verbosity = Verbosity::kSilent;
    o.trust_region_initial = 1.0;
    o.advanced.max_restoration_escapes = 0;
    SqpSolver solver(o);
    const SqpResult s = solver.solve(detail::problem_ref(p), p.start_point());
    EXPECT_GE(s.counters.diagnostics.restoration_second_order_refuted_stops, 1) << "premise";
    EXPECT_NE(s.status, SolveStatus::kInfeasible) << s.message;
    EXPECT_EQ(s.infeasibility_second_order, SecondOrderCheckState::kNotRun);
    EXPECT_EQ(s.stop_reason, StopReason::kRestorationNoClaim) << s.message;
    EXPECT_NE(s.message.find("not against the violation left"), std::string::npos) << s.message;
}

TEST_P(RelativeEndTestSolve, AnEntryPointWithASmallerLargestMissKeepsItsMultipliers) {
    // 3 - 3 x <= 0 and twice 1.45 x + x^2 / 4 <= 0: the sum is least at x = 0.1, the largest single
    // miss is less at x = 1. From -5 the first row is met at 1, where the objective x prices it
    // with 1/3. No linearized solution is left there, and a phase that lowers the sum makes the
    // largest miss worse with every step; near 0.1 the rows have no value, so it ends as failed.
    Rows r(1, 0, 3);
    r.A << -3.0, 1.45, 1.45;
    r.q << 0.0, 0.25, 0.25;
    r.b << 3.0, 0.0, 0.0;
    r.lo << -10.0;
    r.up << 10.0;
    r.x << -5.0;
    Problem p(r);
    p.grad(0) = 1.0;
    p.unmeasurable = [](const Vec &x) { return std::abs(x(0) - 0.1) < 0.05; };
    double lowest = kInf;
    const SqpResult s =
        solve(p, 3.0, false, [&](const Vec &x) { lowest = std::min(lowest, x(0)); });
    ASSERT_LT(lowest, 0.9) << "premise: a phase that has moved";
    EXPECT_EQ(s.status, SolveStatus::kNumericalError) << s.message;
    EXPECT_EQ(s.stop_reason, StopReason::kRestorationFailed) << s.message;
    EXPECT_NEAR(s.x(0), 1.0, 1e-9);
    EXPECT_NEAR(s.feasibility, 1.7, 1e-6);
    ASSERT_EQ(s.lambda.size(), 3);
    EXPECT_NEAR(s.lambda(0), 1.0 / 3.0, 1e-6) << "the last subproblem's price, not the phase's 1";
    EXPECT_NEAR(s.lambda(1), 0.0, 1e-9);
    EXPECT_NEAR(s.lambda(2), 0.0, 1e-9);
}

TEST_P(RelativeEndTestSolve, ARefutedPointWithASmallSlopeIsNotCalledInfeasible) {
    // -(2^13 + 2^-20) x1 - x2^2 <= 0 and 2^13 x1 + 2^-18 <= 0, which x1 = -1, x2 = 101 satisfies.
    // At 0 the slopes cancel to 2^-20, within the tolerance but not small against the violation
    // left, and the violation falls along x2 to either side: the second-order check refutes the
    // point, and no escape is allowed. The reason given is the slope's.
    // The numbers are binary ones with the start on the first row, so that no rounding decides the
    // way to 0, and such that prices which cancel the slope in full leave an allowance for its
    // rounding that is still four times the limit. No second-order correction: a trial along x2 can
    // exceed the violation at 0 by a rounding alone, and a correction would then reach a solution.
    Rows r(2, 0, 2);
    r.A << -(0x1p13 + 0x1p-20), 0.0, 0x1p13, 0.0;
    r.q << 0.0, -1.0, 0.0, 0.0;
    r.b << 0.0, 0x1p-18;
    Problem p(r);
    p.grad(0) = 1.0;
    p.hess(0) = 1.0;
    ASSERT_LE(p.largest_miss(Vec{{-1.0, 101.0}}), 0.0) << "premise: the problem has a solution";
    const SqpResult s = solve(p, 1.0, false, {}, {}, 200, 0, false);
    EXPECT_GE(s.counters.diagnostics.restoration_second_order_refuted_stops, 1) << "premise";
    EXPECT_NE(s.status, SolveStatus::kInfeasible) << s.message;
    EXPECT_FALSE(s.infeasibility_certified) << s.message;
    EXPECT_EQ(s.infeasibility_second_order, SecondOrderCheckState::kNotRun);
    EXPECT_EQ(s.stop_reason, StopReason::kRestorationNoClaim) << s.message;
    EXPECT_NE(s.message.find("not against the violation left"), std::string::npos) << s.message;
    // Every query of the model is counted once, also that of the phase's last subproblem, which has
    // no step on the kernel. The one that reads no rows is the column rule's.
    EXPECT_EQ(s.counters.evals_full + s.counters.diagnostics.evals_values, p.inequality_reads + 1);
}

TEST_P(RelativeEndTestSolve, AZeroStepWithNewMultipliersIsNoStandstill) {
    // x1 = x2 - 5e-6 and x1 = x2 + 5e-6 - 1.01e-5 x1^2 in 0 <= x1 <= 1: met near x1 = x2 = 0.995.
    // From 0 the slopes cancel, and the curvature enters with the multipliers of the zero step.
    for (const double radius : {0.1, 1.0, 10.0}) {
        for (const double pull : {0.0, 1.0}) {
            Rows r(2, 2, 0);
            r.A << 1.0, -1.0, -1.0, 1.0;
            r.q(1, 0) = -1.01e-5;
            r.b << 5e-6, 5e-6;
            r.lo << 0.0, -2.0;
            r.up << 1.0, 2.0;
            Problem p(r);
            p.grad(0) = pull;
            const SqpResult s = solve(p, radius, false);
            EXPECT_NE(s.status, SolveStatus::kInfeasible) << radius << " " << pull << s.message;
            if (!GetParam() && pull == 0.0 && hven::test_support::kSaferFast) {
                // This case may be lost in this mode; a claim of an optimum must still hold.
                EXPECT_TRUE(s.x.allFinite());
                if (s.status == SolveStatus::kOptimal) {
                    EXPECT_LE(p.largest_miss(s.x), kTol) << radius;
                } else {
                    ::testing::Test::RecordProperty(
                        "zero_step_walk_radius_" + std::to_string(radius),
                        std::to_string(static_cast<int>(s.status)) + " " + s.message);
                }
            } else if (pull == 0.0) {
                EXPECT_LE(p.largest_miss(s.x), kTol) << radius;
            }
            // With the pull the phase is refused and refuted again and again near 0, each time with
            // a small radius, and three restarts can be too few: the solve then ends as a failed
            // restoration. With ten it reaches the constraints.
            const SqpResult more = solve(p, radius, false, {}, {}, 200, 10);
            EXPECT_NE(more.status, SolveStatus::kInfeasible)
                << radius << " " << pull << more.message;
            EXPECT_LE(p.largest_miss(more.x), kTol) << radius << " " << pull;
        }
    }
}

TEST_P(RelativeEndTestSolve, APhaseThatStandsStillEnds) {
    // From a point of least violation: zero steps, the first of which finds the multipliers. The
    // phase ends at the first reading with the point and the multipliers of the one before.
    for (const double radius : {0.25, 1.0, 16.0}) {
        for (const bool row_scaling : {false, true}) {
            SCOPED_TRACE(radius);
            Rows r = contradiction_far_out();
            r.x(0) = 1e6;
            const Problem p(r);
            SqpOptions o;
            o.common.verbosity = Verbosity::kSilent;
            o.trust_region_initial = radius;
            o.row_scaling = row_scaling;
            SqpSolver solver(GetParam() ? o : with_sqp_walk(o));
            std::vector<std::pair<Vec, Vec>> seen; // the phase's points and multipliers
            solver.set_iteration_callback(
                [&](const IterationEvent &e) {
                    if (e.sqp->depth > 0) {
                        seen.emplace_back(e.x, e.lambda);
                    }
                    return CallbackAction::kContinue;
                },
                kDefaultIterationPayload, CallbackScope::kIncludeRestoration);
            if (GetParam()) {
                detail::SqpSolverAccess::impl(solver).use_active_set_kernel(true);
            }
            const SqpResult s = solver.solve(detail::problem_ref(p), p.start_point());
            EXPECT_NE(s.status, SolveStatus::kOptimal) << s.message;
            EXPECT_EQ(s.counters.restoration_entries, 1);
            ASSERT_GE(seen.size(), 2U) << "premise";
            for (std::size_t k = 1; k < seen.size(); ++k) {
                if (hven::test_support::kSaferFast && !GetParam()) {
                    ASSERT_LE((seen[k].first - seen[0].first).lpNorm<Eigen::Infinity>(), 1e-20)
                        << "premise: only zero steps";
                } else {
                    ASSERT_EQ(seen[k].first, seen[0].first) << "premise: only zero steps";
                }
                const bool same =
                    seen[k].first == seen[k - 1].first && seen[k].second == seen[k - 1].second;
                EXPECT_EQ(same, k + 1 == seen.size()) << "reading " << k << " of " << seen.size();
            }
        }
    }
}

} // namespace

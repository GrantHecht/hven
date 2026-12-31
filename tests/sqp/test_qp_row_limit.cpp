// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// The row limit of a kernel QP (detail/sqp/qp_row_limit.h), without a solve.

#include <cmath>
#include <limits>
#include <stdexcept>
#include <vector>

#include <gtest/gtest.h>

#include <hven/detail/sqp/qp_row_limit.h>
#include <hven/detail/sqp/sqp_solver_impl.h>

#include "support/build_fp_mode.h"

namespace {

using hven::Index;
using hven::SpMatRM;
using hven::Vec;
using hven::detail::caller_row_units;
using hven::detail::CallerRowUnits;
using hven::detail::ProblemScaling;
using hven::detail::qp_row_limit;
using hven::detail::QpProblem;
using hven::detail::row_rounding;

constexpr double kU = 0.5 * std::numeric_limits<double>::epsilon();
constexpr double kInf = std::numeric_limits<double>::infinity();

// One equality row (3, 0, 0) with a stored zero, one inequality row (0, -2, 0), one empty.
QpProblem rows_qp() {
    QpProblem qp;
    qp.H = SpMatRM(3, 3);
    qp.g = Vec::Zero(3);
    std::vector<Eigen::Triplet<double>> e{{0, 0, 3.0}, {0, 2, 0.0}};
    std::vector<Eigen::Triplet<double>> i{{0, 1, -2.0}};
    qp.Ae = SpMatRM(1, 3);
    qp.Ae.setFromTriplets(e.begin(), e.end());
    qp.Ai = SpMatRM(2, 3);
    qp.Ai.setFromTriplets(i.begin(), i.end());
    qp.be = Vec::Constant(1, 50.0);
    qp.bi = Vec::Zero(2);
    qp.lower = Vec(3);
    qp.upper = Vec(3);
    qp.lower << -4.0, -1.0, -kInf;
    qp.upper << 2.0, 7.0, kInf;
    return qp;
}

ProblemScaling factors(double eq, double ineq0, double ineq1) {
    ProblemScaling s;
    s.active = true;
    s.eq_rows = Vec::Constant(1, eq);
    s.ineq_rows = Vec(2);
    s.ineq_rows << ineq0, ineq1;
    return s;
}

double limit(const QpProblem &qp, const Vec &x, double radius, const ProblemScaling &scaling,
             double feasibility_tol, double qp_tol, bool rung = false) {
    return qp_row_limit({qp, x, radius, scaling, feasibility_tol, qp_tol, rung});
}

TEST(QpRowLimit, WithoutScalingTheOption) {
    const QpProblem qp = rows_qp();
    EXPECT_EQ(limit(qp, Vec::Constant(3, 1e12), 1.0, ProblemScaling{}, 1e-30, 1e-9), 1e-9);
}

TEST(QpRowLimit, ATenthOfTheSmallestCallerTolerance) {
    const QpProblem qp = rows_qp();
    const Vec x = Vec::Zero(3);
    const double got = limit(qp, x, 1.0, factors(1.0, 1e-4, 5.0), 1e-6, 1e-9);
    const double want = 1e-6 * 1e-4 / 10.0;
    if (hven::test_support::kSaferFast) {
        const double ulp = std::nextafter(want, std::numeric_limits<double>::infinity()) - want;
        EXPECT_LE(std::abs(got - want), ulp);
    } else {
        EXPECT_EQ(got, want);
    }
    // A factor above 1 does not loosen it, and the option stays the largest it can be.
    EXPECT_EQ(limit(qp, x, 1.0, factors(8.0, 9.0, 5.0), 1e-6, 1e-9), 1e-9);
}

TEST(QpRowLimit, NotBelowTheRoundingOfTheRows) {
    const QpProblem qp = rows_qp();
    Vec x(3);
    x << 1e9, 0.0, 0.0;
    // Row 0: one entry that is not 0, size |x_0| + min(radius, max(4, 2)).
    EXPECT_EQ(limit(qp, x, 10.0, factors(1e-12, 1.0, 1.0), 1e-6, 1e-4),
              3.0 * kU * (3.0 * (1e9 + 4.0)));
}

TEST(QpRowLimit, AnInfiniteRadiusWithAZeroInTheRowStaysFinite) {
    const QpProblem qp = rows_qp(); // column 2 is free and has only a stored zero
    EXPECT_EQ(limit(qp, Vec::Zero(3), kInf, factors(1e-12, 1.0, 1.0), 1e-6, 1.0),
              std::max(1e-6 * 1e-12 / 10.0, 3.0 * kU * 14.0));
}

TEST(QpRowLimit, ARungAddsTheRightHandSide) {
    const QpProblem qp = rows_qp();
    const Vec x = Vec::Zero(3);
    EXPECT_EQ(limit(qp, x, 1.0, factors(1e-12, 1.0, 1.0), 1e-6, 1e-4, true),
              3.0 * kU * (3.0 * 1.0 + 50.0));
}

TEST(QpRowLimit, AnEmptyRowHasNoRounding) {
    const QpProblem qp = rows_qp();
    EXPECT_EQ(row_rounding(qp.Ai, 1, Vec::Constant(3, 1e9)), 0.0);
    EXPECT_EQ(row_rounding(qp.Ai, 0, Vec::Constant(3, 4.0)), 3.0 * kU * 8.0);
}

TEST(QpRowLimit, AWrongPointSizeIsRefused) {
    const QpProblem qp = rows_qp();
    EXPECT_THROW(limit(qp, Vec::Zero(2), 1.0, factors(1.0, 1.0, 1.0), 1e-6, 1e-9),
                 std::invalid_argument);
}

TEST(QpRowLimit, RowUnitsOfTheRowsKept) {
    ProblemScaling s;
    s.active = true;
    s.eq_rows = Vec(3);
    s.eq_rows << 0.5, 4.0, 0.25;
    s.ineq_rows = Vec(2);
    s.ineq_rows << 2.0, 0.125;
    const std::vector<Index> kept{2, 1};
    const CallerRowUnits some = caller_row_units(s, &kept);
    ASSERT_EQ(some.eq.size(), 2);
    EXPECT_EQ(some.eq(0), 0.25);
    EXPECT_EQ(some.eq(1), 1.0);
    ASSERT_EQ(some.ineq.size(), 2);
    EXPECT_EQ(some.ineq(0), 1.0);
    EXPECT_EQ(some.ineq(1), 0.125);
    EXPECT_EQ(caller_row_units(s, nullptr).eq.size(), 3);
    EXPECT_EQ(caller_row_units(ProblemScaling{}, nullptr).eq.size(), 0);
    EXPECT_EQ(caller_row_units(ProblemScaling{}, nullptr).ineq.size(), 0);
}

// FeasibilityGates{engine, caller, caller_guard}. The caller's reading counts on a scaled solve
// only, and there a row off in either unit system puts the point off its rows.
TEST(QpRowLimit, OffTheRowsInEitherUnitSystem) {
    using hven::detail::FeasibilityGates;
    const double tol = 1e-6;
    const FeasibilityGates unscaled{1e-9, 1e-2, false};
    EXPECT_TRUE(unscaled.caller_within(tol));
    EXPECT_FALSE(unscaled.off_rows(1e-9, tol));
    EXPECT_TRUE(unscaled.off_rows(1e-2, tol));
    const FeasibilityGates off_for_the_caller{1e-9, 1e-2, true};
    EXPECT_FALSE(off_for_the_caller.caller_within(tol));
    EXPECT_TRUE(off_for_the_caller.off_rows(1e-9, tol));
    const FeasibilityGates within{1e-9, 1e-9, true};
    EXPECT_TRUE(within.caller_within(tol));
    EXPECT_FALSE(within.off_rows(1e-9, tol));
    EXPECT_TRUE(within.off_rows(1e-2, tol));
}

} // namespace

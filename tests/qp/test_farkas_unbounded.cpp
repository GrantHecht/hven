// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// The Farkas row-half verifier (QpEngine::farkas_certifies) on a coefficient of w = A'y that is
// zero only to rounding. A certificate needs min over the box of w_j x_j to be FINITE; a
// coefficient whose interval [w - e, w + e] contains zero is not zero, and on a column unbounded on
// the side its sign needs it makes that minimum -inf. The verifier refuses such a certificate
// UNLESS the coefficient, evaluated exactly (ExactSum), is zero: an exact cancellation contributes
// nothing and the certificate stands.
//
// Sign convention (from the code's own derivation): rows Ae x = be, Ai x <= bi, y_i >= 0; every
// feasible x has y_e'(Ae x - be) + y_i'(Ai x - bi) <= 0, i.e. w'x <= y'b with w = Ae'y_e + Ai'y_i.
// So the QP is infeasible if min_{l<=x<=u} w'x > y'b: w_j > 0 needs l_j finite, w_j < 0 needs u_j.

#include <gtest/gtest.h>

#include <hven/detail/qp/walk/walk_engine.h>
#include <hven/experimental/counters.h>

#include "qp/support/qp_engine_ordinary_access.h"

using namespace hven;
using namespace hven::detail;

namespace {

// n = 3: x0, x1 free, x2 in [0, 1].
//   r0:  x0 + x1 + x2           <= 0
//   r1: -(1 - 2^-53) x0 - x1    <= -128
// FEASIBLE: x* = (-2^60, 2^60, 0) gives r0 = 0 <= 0 and r1 = (1 - 2^-53) 2^60 - 2^60 = -128 (every
// product and sum exact in binary64). With y = (1, 1): w = (2^-53, 0, 1) -- w_0 is the exact 2^-53,
// w_1 an exact 0 -- and y'b = -128, so a verifier that reads |w_j| <= e on a free column as zero
// sees min w'x = 0 (x2 at its lower bound) > -128 and "certifies" infeasibility.
QpProblem feasible_qp() {
    QpProblem qp;
    qp.H = Eigen::SparseMatrix<double>(3, 3);
    qp.H.setIdentity();
    qp.g = Vec::Zero(3);
    qp.Ae.resize(0, 3);
    qp.be = Vec(0);
    Eigen::MatrixXd Aid(2, 3);
    Aid << 1.0, 1.0, 1.0, -(1.0 - 0x1p-53), -1.0, 0.0;
    qp.Ai = Aid.sparseView();
    qp.bi = Vec(2);
    qp.bi << 0.0, -128.0;
    qp.lower = Vec(3);
    qp.lower << -std::numeric_limits<double>::infinity(), -std::numeric_limits<double>::infinity(),
        0.0;
    qp.upper = Vec(3);
    qp.upper << std::numeric_limits<double>::infinity(), std::numeric_limits<double>::infinity(),
        1.0;
    return qp;
}

bool verifies(const QpProblem &qp, const Vec &y_i) {
    const QpOptions opts;
    const QpEngine eng(opts, 0, hven::linear::DensePolicy::kNever, hven::detail::QpExperimental{});
    return QpEngineTestAccess::farkas_certifies(eng, qp, Vec::Zero(qp.n()), opts, Vec::Zero(0),
                                                y_i);
}

} // namespace

TEST(FarkasUnbounded, TheFixtureIsFeasibleByConstruction) {
    const QpProblem qp = feasible_qp();
    Vec x(3);
    x << -0x1p60, 0x1p60, 0.0;
    const Vec r = qp.Ai * x - qp.bi;
    EXPECT_LE(r(0), 0.0);
    EXPECT_LE(r(1), 0.0);
    EXPECT_TRUE((x.array() >= qp.lower.array()).all());
    EXPECT_TRUE((x.array() <= qp.upper.array()).all());
}

TEST(FarkasUnbounded, ACancellationSizedCoefficientOnAFreeColumnIsNotACertificate) {
    const QpProblem qp = feasible_qp();
    Vec y(2);
    y << 1.0, 1.0;
    EXPECT_FALSE(verifies(qp, y));
}

// The same shape with the free columns' coefficients zero by construction (no used row touches
// them: w_abs = 0, e = 0): the interval is exactly {0}, and the certificate stands.
TEST(FarkasUnbounded, AnExactlyZeroCoefficientOnAFreeColumnStillCertifies) {
    QpProblem qp;
    qp.H = Eigen::SparseMatrix<double>(2, 2);
    qp.H.setIdentity();
    qp.g = Vec::Zero(2);
    qp.Ae.resize(0, 2);
    qp.be = Vec(0);
    Eigen::MatrixXd Aid(1, 2);
    Aid << 0.0, 1.0;
    qp.Ai = Aid.sparseView();
    qp.bi = Vec::Constant(1, -1.0); // x1 <= -1 with x1 in [0, 1]: infeasible
    qp.lower = Vec(2);
    qp.lower << -std::numeric_limits<double>::infinity(), 0.0;
    qp.upper = Vec(2);
    qp.upper << std::numeric_limits<double>::infinity(), 1.0;
    EXPECT_TRUE(verifies(qp, Vec::Constant(1, 1.0)));
}

// A coefficient on a column unbounded only on the side its sign does NOT need is unaffected: the
// proof uses the finite side.
TEST(FarkasUnbounded, ACoefficientOnItsFiniteSideStillCertifies) {
    QpProblem qp;
    qp.H = Eigen::SparseMatrix<double>(1, 1);
    qp.H.setIdentity();
    qp.g = Vec::Zero(1);
    qp.Ae.resize(0, 1);
    qp.be = Vec(0);
    Eigen::MatrixXd Aid(1, 1);
    Aid << 1.0;
    qp.Ai = Aid.sparseView();
    qp.bi = Vec::Constant(1, -1.0); // x <= -1 with x >= 0, no upper bound
    qp.lower = Vec::Zero(1);
    qp.upper = Vec::Constant(1, std::numeric_limits<double>::infinity());
    EXPECT_TRUE(verifies(qp, Vec::Constant(1, 1.0)));
}

// End to end, default options: the feasible QP is never declared infeasible.
TEST(FarkasUnbounded, TheFeasibleQpIsNeverDeclaredInfeasible) {
    const QpProblem qp = feasible_qp();
    for (const bool cr : {false, true}) {
        const QpOptions opts;
        hven::detail::QpExperimental x;
        x.converged_refinement = cr;
        const QpEngine eng(opts, 0, hven::linear::DensePolicy::kNever, x);
        const QpSolution s = eng.solve(qp);
        EXPECT_NE(s.status, QpStatus::kInfeasible)
            << "converged_refinement=" << cr << " dead_end_cert="
            << s.counters.diagnostics.experimental
                   .get<hven::experimental::QpDeadEndFarkasCertificates>()
            << " terminal_certificate=" << s.counters.diagnostics.terminal_farkas_certificates
            << " rounding_refusals=" << s.counters.diagnostics.farkas_rounding_refusals;
    }
}

// ---- the exact evaluation: cancellations the rounded sum misses ---------------------------------

namespace {

// n = 2: x0 FREE-ish (bounds set by the caller), x1 in [0, 1]. Rows (Ai x <= bi), y = (1 - 2^-30,
// 1, y2):
//   r0: (1 + 2^-30) x0 + x1 <= -1
//   r1: -x0                 <= 0
//   r2:  2^-60 x0           <= 0
// Column 0: w_0 = (1+2^-30)(1-2^-30) - 1 + 2^-60 y2 = -2^-60 + 2^-60 y2 EXACTLY (the first product
// is 1 - 2^-60 and rounds to 1, so the rounded sum is 2^-60 y2 and the exact one is 0 at y2 = 1).
// Column 1: w_1 = 1 - 2^-30 > 0 with l_1 = 0 finite. y'b = -(1 - 2^-30) < 0 = min w'x.
QpProblem cancelling_qp(double lo0, double up0) {
    QpProblem qp;
    qp.H = Eigen::SparseMatrix<double>(2, 2);
    qp.H.setIdentity();
    qp.g = Vec::Zero(2);
    qp.Ae.resize(0, 2);
    qp.be = Vec(0);
    Eigen::MatrixXd Aid(3, 2);
    Aid << 1.0 + 0x1p-30, 1.0, -1.0, 0.0, 0x1p-60, 0.0;
    qp.Ai = Aid.sparseView();
    qp.bi = Vec(3);
    qp.bi << -1.0, 0.0, 0.0;
    qp.lower = Vec(2);
    qp.lower << lo0, 0.0;
    qp.upper = Vec(2);
    qp.upper << up0, 1.0;
    return qp;
}

Vec cancelling_y(double y2) {
    Vec y(3);
    y << 1.0 - 0x1p-30, 1.0, y2;
    return y;
}

} // namespace

// The rounded coefficient is 2^-60 (nonzero) on a free column; its exact value is 0. The strict
// interval rule would refuse; the exact evaluation recovers the certificate.
TEST(FarkasUnbounded, AnExactCancellationOnAFreeColumnStillCertifies) {
    const double inf = std::numeric_limits<double>::infinity();
    const QpProblem qp = cancelling_qp(-inf, inf);
    // Premise: the rounded sum A'y does not cancel.
    const Vec y = cancelling_y(1.0);
    const Vec w = Vec(qp.Ai.transpose() * y);
    ASSERT_NE(w(0), 0.0) << "premise: the rounded coefficient is nonzero";
    EXPECT_TRUE(verifies(qp, y));
}

// One more unit of y2 makes the exact coefficient +2^-60: nonzero on a column whose lower side is
// unbounded, so no certificate; the same y on a column with a finite lower bound still certifies
// (min w_0 x_0 = w_0 l_0); and with only the upper side unbounded a NEGATIVE exact coefficient
// is the refused one.
TEST(FarkasUnbounded, ANonzeroExactCoefficientIsJudgedOnItsOwnSign) {
    const double inf = std::numeric_limits<double>::infinity();
    const Vec pos = cancelling_y(2.0); // exact w_0 = +2^-60
    const Vec neg = cancelling_y(0.0); // exact w_0 = -2^-60 (row r2 unused)
    EXPECT_FALSE(verifies(cancelling_qp(-inf, inf), pos));
    EXPECT_TRUE(verifies(cancelling_qp(0.0, inf), pos)) << "finite lower side serves a positive w";
    EXPECT_FALSE(verifies(cancelling_qp(-inf, 0.0), pos));
    EXPECT_FALSE(verifies(cancelling_qp(-inf, inf), neg));
    EXPECT_FALSE(verifies(cancelling_qp(0.0, inf), neg)) << "a negative w needs a finite upper";
    EXPECT_TRUE(verifies(cancelling_qp(-inf, 0.0), neg));
}

// ---- structural selection of unbounded columns; refusal on them rejects -------------------------

namespace {

constexpr double kInfty = std::numeric_limits<double>::infinity();

// n = 1, one coefficient a on the single column, one row of the given kind, bounds [lo, up].
QpProblem one_column_qp(bool equality, double a, double b, double lo, double up) {
    QpProblem qp;
    qp.H = Eigen::SparseMatrix<double>(1, 1);
    qp.H.setIdentity();
    qp.g = Vec::Zero(1);
    Eigen::MatrixXd A(1, 1);
    A << a;
    SpMatRM row = A.sparseView();
    SpMatRM none(0, 1);
    if (equality) {
        qp.Ae = row;
        qp.be = Vec::Constant(1, b);
        qp.Ai = none;
        qp.bi = Vec(0);
    } else {
        qp.Ae = none;
        qp.be = Vec(0);
        qp.Ai = row;
        qp.bi = Vec::Constant(1, b);
    }
    qp.lower = Vec::Constant(1, lo);
    qp.upper = Vec::Constant(1, up);
    return qp;
}

bool verifies_e(const QpProblem &qp, const Vec &y_e) {
    const QpOptions opts;
    const QpEngine eng(opts, 0, hven::linear::DensePolicy::kNever, hven::detail::QpExperimental{});
    return QpEngineTestAccess::farkas_certifies(eng, qp, Vec::Zero(qp.n()), opts, y_e,
                                                Vec::Zero(qp.mi()));
}

} // namespace

// Review finding: columns were selected for exact evaluation by w_abs > 0, and w_abs underflows.
// Ae = 2^-600, be = -2^420 is feasible at x = -2^1020 (finite); with y_e = 2^-500 the exact
// w = 2^-1100 > 0 on a free column, so the box minimum is -inf, but w and w_abs both round to 0.
TEST(FarkasUnbounded, AnUnderflowedCoefficientOnAFreeColumnIsNotACertificate) {
    const QpProblem qp = one_column_qp(true, 0x1p-600, -0x1p420, -kInfty, kInfty);
    const Vec y = Vec::Constant(1, 0x1p-500);
    const Vec w = Vec(qp.Ae.transpose() * y);
    ASSERT_EQ(w(0), 0.0) << "premise: the rounded coefficient underflows to zero";
    EXPECT_FALSE(verifies_e(qp, y));
}

TEST(FarkasUnbounded, AnUnderflowedCoefficientIsNotDeclaredInfeasibleEndToEnd) {
    const QpProblem qp = one_column_qp(true, 0x1p-600, -0x1p420, -kInfty, kInfty);
    const QpEngine eng(QpOptions{}, 0, hven::linear::DensePolicy::kNever,
                       hven::detail::QpExperimental{});
    const QpSolution s = eng.solve(qp);
    EXPECT_NE(s.status, QpStatus::kInfeasible)
        << "dead_end_cert="
        << s.counters.diagnostics.experimental
               .get<hven::experimental::QpDeadEndFarkasCertificates>()
        << " terminal_certificate=" << s.counters.diagnostics.terminal_farkas_certificates;
}

// Refusal (a product below 2^-960) on a column with ONE unbounded side rejects, on an inequality
// row too: the lower side is unbounded, the exact coefficient 2^-1100 is positive, and the
// rounded interval is {0}.
TEST(FarkasUnbounded, ARefusedUnderflowOnAHalfUnboundedColumnRejects) {
    const QpProblem qp = one_column_qp(false, 0x1p-600, -0x1p420, -kInfty, 0.0);
    const Vec y = Vec::Constant(1, 0x1p-500);
    EXPECT_FALSE(verifies(qp, y));
}

// A refused product when the rounded coefficient is NOT zero (2^-1000 < 2^-960) also rejects.
TEST(FarkasUnbounded, ARefusedNonzeroProductOnAFreeColumnRejects) {
    const QpProblem qp = one_column_qp(true, 0x1p-500, -0x1p420, -kInfty, kInfty);
    EXPECT_FALSE(verifies_e(qp, Vec::Constant(1, 0x1p-500)));
}

// Refusal by a non-finite term rejects.
TEST(FarkasUnbounded, ANonFiniteTermOnAFreeColumnRejects) {
    EXPECT_FALSE(
        verifies_e(one_column_qp(true, kInfty, -1.0, -kInfty, kInfty), Vec::Constant(1, 1.0)));
    EXPECT_FALSE(verifies_e(
        one_column_qp(true, std::numeric_limits<double>::quiet_NaN(), -1.0, -kInfty, kInfty),
        Vec::Constant(1, 1.0)));
    EXPECT_FALSE(verifies_e(one_column_qp(true, 1.0, -1.0, -kInfty, kInfty),
                            Vec::Constant(1, std::numeric_limits<double>::quiet_NaN())));
}

// An unbounded column that no used row touches (every y on its rows is zero) is exactly zero and
// does not block an otherwise valid certificate: x0 free, row 0 touches it with y = 0; row 1 is
// x1 <= -1 on x1 in [0, 1] with y = 1.
TEST(FarkasUnbounded, AnUntouchedFreeColumnStillCertifies) {
    QpProblem qp;
    qp.H = Eigen::SparseMatrix<double>(2, 2);
    qp.H.setIdentity();
    qp.g = Vec::Zero(2);
    qp.Ae.resize(0, 2);
    qp.be = Vec(0);
    Eigen::MatrixXd Aid(2, 2);
    Aid << 0x1p-600, 0.0, 0.0, 1.0;
    qp.Ai = Aid.sparseView();
    qp.bi = Vec(2);
    qp.bi << 0.0, -1.0;
    qp.lower = Vec(2);
    qp.lower << -kInfty, 0.0;
    qp.upper = Vec(2);
    qp.upper << kInfty, 1.0;
    Vec y(2);
    y << 0.0, 1.0;
    EXPECT_TRUE(verifies(qp, y));
}

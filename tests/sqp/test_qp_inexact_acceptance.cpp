// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// qp-cert-contract: THE DRIVER'S ONE ACCEPTANCE RULE for a kInexact QP answer
// (detail/sqp/qp_inexact_acceptance.h; docs/notes/2026-12-qp-certificate-driver-contract.md
// section 4.2 as ruled). Its edges: a reading exactly at its bound is accepted and the next
// double above it is not; the bound is max(tau, 0.1 x the SQP tolerance) at the EFFECTIVE QP
// tolerances (derived so tau <= 0.1 x the SQP tolerance, review R4); a failed sign conjunct is
// never accepted, whichever condition was named first (R1) and against tau_D alone; an unverified
// second order needs x'Hx >= 0; NaN never passes; and what the driver does with each verdict.

#include <cmath>
#include <limits>

#include <gtest/gtest.h>

#include <hven/detail/qp/walk/terminal_certificate.h>
#include <hven/detail/qp/working_set.h>
#include <hven/detail/sqp/qp_inexact_acceptance.h>
#include <hven/sqp/sqp_options.h>

namespace hven {
namespace {

using detail::QpCertificateRefusal;
using detail::QpInexactBounds;
using detail::QpInexactSite;
using detail::QpInexactVerdict;
using detail::QpProblem;
using detail::QpSolution;
using detail::TerminalCertificate;
using R = QpCertificateRefusal;

const double kNaN = std::numeric_limits<double>::quiet_NaN();
constexpr double kInf() { return std::numeric_limits<double>::infinity(); }

QpInexactBounds default_bounds() {
    const SqpOptions o; // qp tolerances 1e-9, SQP tolerances 1e-6
    return detail::qp_inexact_bounds(o.qp, o.common.feasibility_tol, o.common.optimality_tol);
}

// A failed reading with every first-order reading at zero and a convex H.
TerminalCertificate failing(R reason) {
    TerminalCertificate c;
    c.read = true;
    c.holds = false;
    c.reason = reason;
    if (reason != R::kNone) {
        c.failed = 1u << static_cast<unsigned>(reason);
    }
    return c;
}

double above(double x) { return std::nextafter(x, std::numeric_limits<double>::infinity()); }

TEST(QpInexactAcceptance, BoundsAreTheLargerOfTheCertificateToleranceAndADecadeUnderTheSqps) {
    // Defaults: tau_P = tau_S = 10 x 1e-9 = 1e-8, tau_C = 100 x 1e-9 = 1e-7; 0.1 x 1e-6 = 1e-7.
    const QpInexactBounds d = default_bounds();
    EXPECT_DOUBLE_EQ(d.row, 1e-7);
    EXPECT_DOUBLE_EQ(d.stationarity, 1e-7);
    EXPECT_DOUBLE_EQ(d.complementarity, 1e-7);
    EXPECT_DOUBLE_EQ(d.sign, 1e-8); // tau_D alone: never widened toward the SQP tolerance
    // A tight SQP tolerance (review R4): the QP tolerances are derived down with it, so each
    // certificate tolerance is a tenth of the SQP tolerance it serves and the bound is that tenth.
    QpOptions qp;
    const QpInexactBounds t = detail::qp_inexact_bounds(qp, 1e-9, 1e-9);
    EXPECT_NEAR(t.row, 1e-10, 1e-24);
    EXPECT_NEAR(t.stationarity, 1e-10, 1e-24);
    EXPECT_NEAR(t.complementarity, 1e-10, 1e-24);
    EXPECT_NEAR(t.sign, 1e-10, 1e-24);
    // Past the floor the certificate's own tolerance at the floor is the bound.
    const QpInexactBounds f = detail::qp_inexact_bounds(qp, 1e-14, 1e-14);
    EXPECT_DOUBLE_EQ(f.row, detail::kCertificateRowFactor * detail::kQpToleranceFloor);
    EXPECT_DOUBLE_EQ(f.stationarity,
                     detail::kCertificateStationarityFactor * detail::kQpToleranceFloor);
    EXPECT_DOUBLE_EQ(f.complementarity,
                     detail::kCertificateComplementarityFactor * detail::kQpToleranceFloor);
    // Rows read the SQP's feasibility tolerance; stationarity, signs and complementarity its
    // optimality tolerance.
    const QpInexactBounds m = detail::qp_inexact_bounds(qp, 1e-4, 1e-2);
    EXPECT_DOUBLE_EQ(m.row, 1e-5);
    EXPECT_DOUBLE_EQ(m.stationarity, 1e-3);
    EXPECT_DOUBLE_EQ(m.complementarity, 1e-3);
}

TEST(QpInexactAcceptance, ExactlyAtTheBoundIsAcceptedAndTheNextDoubleIsNot) {
    const QpInexactBounds b = default_bounds();
    const auto verdict_with = [&](R reason, double TerminalCertificate::*field, double value) {
        TerminalCertificate c = failing(reason);
        c.*field = value;
        return detail::qp_inexact_verdict(c, b);
    };
    struct Case {
        R reason;
        double TerminalCertificate::*field;
        double bound;
    };
    for (const Case &k :
         {Case{R::kRowGray, &TerminalCertificate::row, b.row},
          Case{R::kRowGray, &TerminalCertificate::bound, b.row},
          Case{R::kStationarity, &TerminalCertificate::stationarity, b.stationarity},
          Case{R::kComplementarity, &TerminalCertificate::complementarity, b.complementarity}}) {
        EXPECT_EQ(verdict_with(k.reason, k.field, k.bound), QpInexactVerdict::kAccepted);
        EXPECT_EQ(verdict_with(k.reason, k.field, above(k.bound)),
                  QpInexactVerdict::kRefusedReading);
        EXPECT_EQ(verdict_with(k.reason, k.field, kNaN), QpInexactVerdict::kRefusedReading);
    }
    // The sign reading against tau_D (b.sign), refused as a SIGN past it.
    EXPECT_EQ(verdict_with(R::kStationarity, &TerminalCertificate::sign, b.sign),
              QpInexactVerdict::kAccepted);
    EXPECT_EQ(verdict_with(R::kStationarity, &TerminalCertificate::sign, above(b.sign)),
              QpInexactVerdict::kRefusedSign);
    EXPECT_EQ(verdict_with(R::kStationarity, &TerminalCertificate::sign, kNaN),
              QpInexactVerdict::kRefusedSign);
}

// THE BLOCKER, AT THE RULE (review R1): the reading orders P before D, so an answer whose FIRST
// failure is a gray row inside its bound may carry a sign failure behind it. It is refused, on the
// sign conjunct's own bit and on the sign reading, each alone.
TEST(QpInexactAcceptance, AGrayRowFirstWithASignFailureBehindItIsRefused) {
    const QpInexactBounds b = default_bounds();
    TerminalCertificate c = failing(R::kRowGray);
    c.row = 5e-8; // inside its bound: the gray row alone is accepted
    ASSERT_EQ(detail::qp_inexact_verdict(c, b), QpInexactVerdict::kAccepted);
    // The sign conjunct failed behind it (bit set), whatever its reading says.
    TerminalCertificate bit = c;
    bit.failed |= 1u << static_cast<unsigned>(R::kSign);
    EXPECT_TRUE(bit.fails(R::kSign));
    EXPECT_EQ(bit.reason, R::kRowGray);
    EXPECT_EQ(detail::qp_inexact_verdict(bit, b), QpInexactVerdict::kRefusedSign);
    // A sign reading past tau_D refuses on its own, even below the SQP-derived 0.1 x 1e-6 = 1e-7
    // that bounded it before the review.
    TerminalCertificate reading = c;
    reading.sign = 5e-8;
    EXPECT_EQ(detail::qp_inexact_verdict(reading, b), QpInexactVerdict::kRefusedSign);
    // Behind a stationarity or complementarity first reason, and with the second order also
    // unverified: refused all the same, counted as a sign.
    for (const R first : {R::kStationarity, R::kComplementarity, R::kSecondOrderUnverified}) {
        TerminalCertificate k = failing(first);
        k.failed |= 1u << static_cast<unsigned>(R::kSign);
        EXPECT_EQ(detail::qp_inexact_verdict(k, b), QpInexactVerdict::kRefusedSign)
            << detail::certificate_refusal_name(first);
    }
    SqpCounters counters;
    QpSolution s;
    s.status = QpStatus::kInexact;
    s.x = Vec::Zero(1);
    s.lambda_i = Vec::Constant(1, -5e4);
    s.certificate = bit;
    EXPECT_FALSE(detail::resolve_qp_inexact(s, b, QpInexactSite::kMain, counters));
    EXPECT_EQ(s.status, QpStatus::kNumericalError);
    EXPECT_EQ(s.lambda_i(0), 0.0); // the wrong-signed multiplier is never adopted
    EXPECT_EQ(counters.qp_inexact_refused_sign, 1);
    EXPECT_EQ(counters.qp_inexact_accepted_row_gray, 0);
}

// REVIEW R4: the driver's QP engines run at tolerances derived from its own, so no certificate
// tolerance exceeds a tenth of the SQP tolerance it serves.
TEST(QpInexactAcceptance, TheEffectiveQpTolerancesHoldTheInvariant) {
    const SqpOptions o; // qp 1e-9 / 1e-9 against SQP 1e-6 / 1e-6: already within, unchanged
    const QpOptions d =
        detail::effective_qp_tolerances(o.qp, o.common.feasibility_tol, o.common.optimality_tol);
    EXPECT_EQ(d.optimality_tol, o.qp.optimality_tol); // bit-for-bit (the trajectory pin)
    EXPECT_EQ(d.feasibility_tol, o.qp.feasibility_tol);
    // A loose configured QP tolerance is capped: tau_D = 10 x 1e-8 = 0.1 x 1e-6, tau_P = 10 x
    // 1e-8, tau_C = 100 x 1e-9 = 0.1 x 1e-6.
    QpOptions loose = o.qp;
    loose.optimality_tol = 1e-3;
    loose.feasibility_tol = 1e-3;
    const QpOptions l = detail::effective_qp_tolerances(loose, 1e-6, 1e-6);
    EXPECT_NEAR(l.optimality_tol, 1e-8, 1e-22);
    EXPECT_NEAR(l.feasibility_tol, 1e-9, 1e-23);
    EXPECT_LE(detail::kCertificateStationarityFactor * l.optimality_tol, 0.1e-6 * (1 + 1e-9));
    EXPECT_LE(detail::kCertificateRowFactor * l.feasibility_tol, 0.1e-6 * (1 + 1e-9));
    EXPECT_LE(detail::kCertificateComplementarityFactor * l.feasibility_tol, 0.1e-6 * (1 + 1e-9));
    // ... so the row, stationarity and complementarity bounds of a loose configuration are the
    // defaults' (each already a tenth of the SQP tolerance there).
    const QpInexactBounds lb = detail::qp_inexact_bounds(loose, 1e-6, 1e-6);
    const QpInexactBounds db = default_bounds();
    EXPECT_NEAR(lb.row, db.row, 1e-21);
    EXPECT_NEAR(lb.stationarity, db.stationarity, 1e-21);
    EXPECT_NEAR(lb.complementarity, db.complementarity, 1e-21);
    // The sign bound is tau_D at the capped tolerance: a tenth of the SQP tolerance, not wider.
    EXPECT_NEAR(lb.sign, 1e-7, 1e-21);
    // A tightened SQP tolerance derives the QP's down with it.
    const QpOptions t = detail::effective_qp_tolerances(o.qp, 1e-8, 1e-8);
    EXPECT_NEAR(t.optimality_tol, 1e-10, 1e-24);
    EXPECT_NEAR(t.feasibility_tol, 1e-11, 1e-25);
    // Never below the floor; a configured value under its cap is kept, whatever the floor.
    const QpOptions fl = detail::effective_qp_tolerances(o.qp, 1e-16, 1e-16);
    EXPECT_EQ(fl.optimality_tol, detail::kQpToleranceFloor);
    EXPECT_EQ(fl.feasibility_tol, detail::kQpToleranceFloor);
    QpOptions tight = o.qp;
    tight.optimality_tol = 1e-14;
    tight.feasibility_tol = 1e-15;
    const QpOptions k = detail::effective_qp_tolerances(tight, 1e-6, 1e-6);
    EXPECT_EQ(k.optimality_tol, 1e-14);
    EXPECT_EQ(k.feasibility_tol, 1e-15);
}

TEST(QpInexactAcceptance, EveryReadingIsReadNotOnlyTheFailingReason) {
    // A gray row inside its bound but a complementarity reading past its own: refused.
    TerminalCertificate c = failing(R::kRowGray);
    c.row = 5e-8;
    c.complementarity = 2e-7;
    EXPECT_EQ(detail::qp_inexact_verdict(c, default_bounds()), QpInexactVerdict::kRefusedReading);
    c.complementarity = 5e-8;
    EXPECT_EQ(detail::qp_inexact_verdict(c, default_bounds()), QpInexactVerdict::kAccepted);
}

TEST(QpInexactAcceptance, AWrongSignIsNeverAccepted) {
    TerminalCertificate c = failing(R::kSign);
    c.sign = 1e-300; // however small the reading
    EXPECT_EQ(detail::qp_inexact_verdict(c, default_bounds()), QpInexactVerdict::kRefusedSign);
    c.sign = 0.0;
    EXPECT_EQ(detail::qp_inexact_verdict(c, default_bounds()), QpInexactVerdict::kRefusedSign);
}

TEST(QpInexactAcceptance, NegativeCurvatureIsRefusedWhenTheSecondOrderIsUnverified) {
    const QpInexactBounds b = default_bounds();
    TerminalCertificate c = failing(R::kSecondOrderUnverified);
    c.nonconvex = true;
    c.inertia_trusted = false;
    c.curvature = -1e-12;
    EXPECT_EQ(detail::qp_inexact_verdict(c, b), QpInexactVerdict::kRefusedCurvature);
    c.curvature = kNaN;
    EXPECT_EQ(detail::qp_inexact_verdict(c, b), QpInexactVerdict::kRefusedCurvature);
    c.curvature = 0.0; // exactly at the bound
    EXPECT_EQ(detail::qp_inexact_verdict(c, b), QpInexactVerdict::kAccepted);
    c.curvature = 0.068;
    EXPECT_EQ(detail::qp_inexact_verdict(c, b), QpInexactVerdict::kAccepted);
    // A first-order failure whose second order is ALSO unverified needs the curvature too.
    TerminalCertificate g = failing(R::kRowGray);
    g.row = 5e-8;
    g.nonconvex = true;
    g.inertia_trusted = false;
    g.curvature = -1.0;
    EXPECT_EQ(detail::qp_inexact_verdict(g, b), QpInexactVerdict::kRefusedCurvature);
    // A trusted verdict, or a convex H, reads no curvature.
    g.inertia_trusted = true;
    EXPECT_EQ(detail::qp_inexact_verdict(g, b), QpInexactVerdict::kAccepted);
    g.inertia_trusted = false;
    g.nonconvex = false;
    EXPECT_EQ(detail::qp_inexact_verdict(g, b), QpInexactVerdict::kAccepted);
}

TEST(QpInexactAcceptance, TheReasonsThatAreNotInexactAreNeverAccepted) {
    for (const R r : {R::kNone, R::kRowStructural, R::kBound, R::kRowAccuracyCap}) {
        EXPECT_EQ(detail::qp_inexact_verdict(failing(r), default_bounds()),
                  QpInexactVerdict::kRefusedReading)
            << detail::certificate_refusal_name(r);
    }
}

QpSolution inexact_answer(R reason, double row) {
    QpSolution s;
    s.status = QpStatus::kInexact;
    s.x = Vec::Constant(2, 0.5);
    s.lambda_e = Vec::Constant(1, 2.0);
    s.lambda_i = Vec::Constant(1, 3.0);
    s.z = Vec::Constant(2, 4.0);
    s.certificate = failing(reason);
    s.certificate.row = row;
    return s;
}

TEST(QpInexactAcceptance, AnAcceptedAnswerIsAnOrdinaryStepAndARefusedOneAFailedSubproblem) {
    const QpInexactBounds b = default_bounds();
    SqpCounters c;
    QpSolution ok = inexact_answer(R::kRowGray, 5e-8);
    EXPECT_TRUE(detail::resolve_qp_inexact(ok, b, QpInexactSite::kElastic, c));
    EXPECT_EQ(ok.status, QpStatus::kOptimal);
    EXPECT_EQ(ok.lambda_i(0), 3.0);     // multipliers adopted
    EXPECT_FALSE(ok.certificate.holds); // the reading still says what it was
    EXPECT_EQ(c.qp_inexact_accepted_row_gray, 1);
    EXPECT_EQ(c.qp_inexact_accepted_elastic, 1);

    QpSolution bad = inexact_answer(R::kRowGray, 5e-7);
    bad.bound_state = {BoundState::kAtLower, BoundState::kAtUpper};
    bad.bound_exports = {1}; // column 1 was exported at its bound; column 0 was the walk's own pin
    EXPECT_FALSE(detail::resolve_qp_inexact(bad, b, QpInexactSite::kMain, c));
    EXPECT_EQ(bad.status, QpStatus::kNumericalError);
    EXPECT_EQ(bad.lambda_e.lpNorm<Eigen::Infinity>(), 0.0);
    EXPECT_EQ(bad.lambda_i.lpNorm<Eigen::Infinity>(), 0.0);
    EXPECT_EQ(bad.z.lpNorm<Eigen::Infinity>(), 0.0);
    EXPECT_EQ(bad.x(0), 0.5); // the point stays: the failure step may still judge it
    EXPECT_EQ(bad.bound_state[0], BoundState::kAtLower);
    EXPECT_EQ(bad.bound_state[1], BoundState::kFree); // the export is taken back
    EXPECT_EQ(c.qp_inexact_refused_reading, 1);
    EXPECT_EQ(c.qp_inexact_accepted_main, 0);

    QpSolution sign = inexact_answer(R::kSign, 0.0);
    EXPECT_FALSE(detail::resolve_qp_inexact(sign, b, QpInexactSite::kSoc, c));
    EXPECT_EQ(c.qp_inexact_refused_sign, 1);

    // Any other status passes through untouched and uncounted.
    for (const QpStatus st : {QpStatus::kOptimal, QpStatus::kNumericalError,
                              QpStatus::kIterationLimit, QpStatus::kInfeasible}) {
        QpSolution s = inexact_answer(R::kRowGray, 5e-7);
        s.status = st;
        EXPECT_FALSE(detail::resolve_qp_inexact(s, b, QpInexactSite::kMain, c));
        EXPECT_EQ(s.status, st);
        EXPECT_EQ(s.lambda_i(0), 3.0);
    }
    EXPECT_EQ(c.qp_inexact_refused_reading, 1);
    // The two partitions of the accepted count agree.
    EXPECT_EQ(c.qp_inexact_accepted_row_gray + c.qp_inexact_accepted_stationarity +
                  c.qp_inexact_accepted_complementarity + c.qp_inexact_accepted_second_order,
              c.qp_inexact_accepted_main + c.qp_inexact_accepted_soc +
                  c.qp_inexact_accepted_elastic + c.qp_inexact_accepted_face);
}

TEST(QpInexactAcceptance, AFaceRefinementIsTakenWhenOptimalOrAcceptedInexact) {
    const QpInexactBounds b = default_bounds();
    SqpCounters c;
    QpSolution r = inexact_answer(R::kComplementarity, 0.0);
    EXPECT_TRUE(detail::face_refinement_taken(QpStatus::kOptimal, r, b, c));
    EXPECT_FALSE(detail::face_refinement_taken(QpStatus::kNumericalError, r, b, c));
    EXPECT_EQ(c.qp_inexact_accepted_face, 0);
    EXPECT_TRUE(detail::face_refinement_taken(QpStatus::kInexact, r, b, c));
    EXPECT_EQ(r.status, QpStatus::kOptimal);
    EXPECT_EQ(c.qp_inexact_accepted_face, 1);
    EXPECT_EQ(c.qp_inexact_accepted_complementarity, 1);
    QpSolution far = inexact_answer(R::kRowGray, 3.9e-6); // a far-off face answer: 39x the bound
    EXPECT_FALSE(detail::face_refinement_taken(QpStatus::kInexact, far, b, c));
    EXPECT_EQ(c.qp_inexact_refused_reading, 1);
}

// =====================================================================
// THE BLOCKER, END TO END THROUGH THE CERTIFICATE AND THE RULE (review R5; R2's per-entry D).
//
// The step subproblem of `min x0 + S x1  s.t.  x0 <= 0,  x0 in [-1, 1], x1 in [0, 1]` at the
// non-KKT point x = (0, 0), with a third free column carrying an equality row the answer misses by
// 5e-8 relative (a GRAY row, inside the structural margin and inside the driver's row bound 1e-7):
//     min d0 + S d1 - 1e3 d2   s.t.  d0 <= 0,  d2 = 0,  d0 in [-1, 1], d1 in [0, 1], d2 in [-10,
//     10]
// read at d = (0, 0, 5e-8) with lambda_i = -1 (the row's price cancels g0 = 1: stationary, and
// WRONG-SIGNED -- the true answer is d0 = -1 with lambda_i = 0), lambda_e = 1e3 (prices column 2),
// and column 1 pinned at its lower bound with z1 = S >= 0. S = 1e12 is the LARGE UNRELATED COLUMN:
// it enters no row, and before R2 it was the global data scale every sign was divided by, so the
// -1 read 1e-12 -- masked -- and the gray row was named first; the old rule (refuse only on reason
// kSign; accept every first-order reading <= 1e-7) ACCEPTED the answer and adopted lambda_i = -1.
// Each mode is the same subproblem as a scaled driver poses it: rows scaled (the inequality and
// equality rows by 1e-3, their prices by 1e3), or columns scaled (column 0 by 1e-3: g0, a_00 and
// its box carry the factor, its price unchanged).
// =====================================================================
struct MaskedSignMode {
    const char *name;
    double a_i0;     // the inequality row's coefficient on column 0
    double g0;       // the objective on column 0
    double lambda_i; // the row's (wrong-signed) price
    double a_e2;     // the equality row's coefficient on column 2
    double x2;       // the gray miss
    double lambda_e; // the equality row's price
    double box0;     // column 0's box half-width
};

QpProblem masked_sign_qp(const MaskedSignMode &m, double big) {
    QpProblem qp;
    const Index n = 3;
    qp.H = SpMatRM(n, n); // the exact Hessian of a linear model: zero
    qp.g = Vec(n);
    qp.g << m.g0, big, -1e3;
    qp.Ai = SpMatRM(1, n);
    qp.Ai.insert(0, 0) = m.a_i0;
    qp.Ai.makeCompressed();
    qp.bi = Vec::Zero(1);
    qp.Ae = SpMatRM(1, n);
    qp.Ae.insert(0, 2) = m.a_e2;
    qp.Ae.makeCompressed();
    qp.be = Vec::Zero(1);
    qp.lower = Vec(n);
    qp.lower << -m.box0, 0.0, -10.0;
    qp.upper = Vec(n);
    qp.upper << m.box0, 1.0, 10.0;
    return qp;
}

TEST(QpInexactAcceptance, AMaskedWrongSignIsReadAndRefusedInEveryScalingMode) {
    constexpr double kBig = 1e12;
    const MaskedSignMode modes[] = {
        {"unscaled", 1.0, 1.0, -1.0, 1.0, 5e-8, 1e3, 1.0},
        {"row-scaled", 1e-3, 1.0, -1e3, 1e-3, 5e-5, 1e6, 1.0},
        {"column-scaled", 1e-3, 1e-3, -1.0, 1.0, 5e-8, 1e3, 1e3},
    };
    const SqpOptions sqp; // the driver's defaults: SQP tolerances 1e-6, QP 1e-9
    const QpInexactBounds b =
        detail::qp_inexact_bounds(sqp.qp, sqp.common.feasibility_tol, sqp.common.optimality_tol);
    for (const MaskedSignMode &m : modes) {
        SCOPED_TRACE(m.name);
        const QpProblem qp = masked_sign_qp(m, kBig);
        detail::WorkingSet ws(3, 1);
        ws.add_ineq(0);
        ws.bound_state()[1] = BoundState::kAtLower;
        Vec x(3);
        x << 0.0, 0.0, m.x2;
        const Vec le = Vec::Constant(1, m.lambda_e);
        const Vec li = Vec::Constant(1, m.lambda_i);
        const TerminalCertificate c =
            detail::terminal_certificate(qp, ws, x, le, li, Vec::Zero(3), sqp.qp, kInf(), -1, true);
        // The point is stationary and feasible but for the gray row: only the sign is wrong.
        EXPECT_LE(c.stationarity, 1e-15);
        EXPECT_GE(c.data_scale, kBig) << "the unrelated column is the global data scale";
        // The masking the old reading suffered, and the reading R2 gives instead.
        EXPECT_LE(std::abs(m.lambda_i) * std::max(1.0, std::abs(m.a_i0)) / c.data_scale, 1e-7)
            << "premise: divided by the global scale the sign read under the old bound";
        EXPECT_GE(c.sign, 1.0) << "per entry, the wrong sign reads at full size";
        // R1: the gray row is still named first, and the sign failure behind it is recorded.
        EXPECT_EQ(c.reason, R::kRowGray) << detail::certificate_refusal_name(c.reason);
        EXPECT_TRUE(c.fails(R::kRowGray));
        EXPECT_TRUE(c.fails(R::kSign));
        EXPECT_LE(c.row, b.row) << "premise: the gray row alone is inside the driver's bound";
        // The rule refuses it; the driver's consumer turns it into a failed subproblem and never
        // adopts the wrong-signed price.
        EXPECT_EQ(detail::qp_inexact_verdict(c, b), QpInexactVerdict::kRefusedSign);
        QpSolution s;
        s.status = QpStatus::kInexact;
        s.x = x;
        s.lambda_e = le;
        s.lambda_i = li;
        s.z = Vec::Zero(3);
        s.certificate = c;
        SqpCounters counters;
        EXPECT_FALSE(detail::resolve_qp_inexact(s, b, QpInexactSite::kMain, counters));
        EXPECT_EQ(s.status, QpStatus::kNumericalError);
        EXPECT_EQ(s.lambda_i(0), 0.0);
        EXPECT_EQ(counters.qp_inexact_refused_sign, 1);
        EXPECT_EQ(counters.qp_inexact_accepted_row_gray, 0);
        // And the walk itself could never certify this point kOptimal: the reading fails.
        EXPECT_FALSE(c.holds);
    }
}

} // namespace
} // namespace hven

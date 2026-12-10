// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// qp-cert-contract: THE DRIVER'S ONE ACCEPTANCE RULE for a kInexact QP answer
// (detail/sqp/qp_inexact_acceptance.h; docs/notes/2026-12-qp-certificate-driver-contract.md
// section 4.2 as ruled). Its edges: a reading exactly at its bound is accepted and the next
// double above it is not; the bound is max(tau, 0.1 x the SQP tolerance) in both regimes; a
// wrong-signed multiplier is never accepted; an unverified second order needs x'Hx >= 0; NaN
// never passes; and what the driver does with each verdict (status, multipliers, counters).

#include <cmath>
#include <limits>

#include <gtest/gtest.h>

#include <hven/detail/qp/walk/terminal_certificate.h>
#include <hven/detail/sqp/qp_inexact_acceptance.h>
#include <hven/sqp/sqp_options.h>

namespace hven {
namespace {

using detail::QpCertificateRefusal;
using detail::QpInexactBounds;
using detail::QpInexactSite;
using detail::QpInexactVerdict;
using detail::QpSolution;
using detail::TerminalCertificate;
using R = QpCertificateRefusal;

const double kNaN = std::numeric_limits<double>::quiet_NaN();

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
    return c;
}

double above(double x) { return std::nextafter(x, std::numeric_limits<double>::infinity()); }

TEST(QpInexactAcceptance, BoundsAreTheLargerOfTheCertificateToleranceAndADecadeUnderTheSqps) {
    // Defaults: tau_P = tau_S = 10 x 1e-9 = 1e-8, tau_C = 100 x 1e-9 = 1e-7; 0.1 x 1e-6 = 1e-7.
    const QpInexactBounds d = default_bounds();
    EXPECT_DOUBLE_EQ(d.row, 1e-7);
    EXPECT_DOUBLE_EQ(d.stationarity, 1e-7);
    EXPECT_DOUBLE_EQ(d.complementarity, 1e-7);
    // A tight SQP tolerance: the certificate's own tolerance is the floor -- the rule never asks
    // for more than the certificate does.
    QpOptions qp;
    const QpInexactBounds t = detail::qp_inexact_bounds(qp, 1e-9, 1e-9);
    EXPECT_DOUBLE_EQ(t.row, detail::kCertificateRowFactor * qp.feasibility_tol);
    EXPECT_DOUBLE_EQ(t.stationarity, detail::kCertificateStationarityFactor * qp.optimality_tol);
    EXPECT_DOUBLE_EQ(t.complementarity,
                     detail::kCertificateComplementarityFactor * qp.feasibility_tol);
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
          Case{R::kStationarity, &TerminalCertificate::sign, b.stationarity},
          Case{R::kComplementarity, &TerminalCertificate::complementarity, b.complementarity}}) {
        EXPECT_EQ(verdict_with(k.reason, k.field, k.bound), QpInexactVerdict::kAccepted);
        EXPECT_EQ(verdict_with(k.reason, k.field, above(k.bound)),
                  QpInexactVerdict::kRefusedReading);
        EXPECT_EQ(verdict_with(k.reason, k.field, kNaN), QpInexactVerdict::kRefusedReading);
    }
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

} // namespace
} // namespace hven

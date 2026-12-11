// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// The SQP driver's acceptance rule for an inexact QP answer; see qp_inexact_acceptance.h.

#include <algorithm>

#include <hven/detail/qp/walk/terminal_certificate.h>
#include <hven/detail/sqp/qp_inexact_acceptance.h>

namespace hven::detail {

QpOptions effective_qp_tolerances(QpOptions qp, double sqp_feasibility_tol,
                                  double sqp_optimality_tol) noexcept {
    // A tolerance is replaced only when it exceeds its cap by more than rounding (kCapSlack), so a
    // configuration that meets the invariant -- the defaults, whose complementarity cap
    // 0.1 x 1e-6 / 100 rounds to one ulp under 1e-9 -- is passed down bit-for-bit.
    const auto cap = [](double &v, double c) {
        const double limit = std::max(c, kQpToleranceFloor);
        if (v > limit * (1.0 + kCapSlack)) {
            v = limit;
        }
    };
    cap(qp.optimality_tol,
        kInexactAcceptanceFraction * sqp_optimality_tol / kCertificateStationarityFactor);
    cap(qp.feasibility_tol,
        std::min(kInexactAcceptanceFraction * sqp_feasibility_tol / kCertificateRowFactor,
                 kInexactAcceptanceFraction * sqp_optimality_tol /
                     kCertificateComplementarityFactor));
    return qp;
}

QpInexactBounds qp_inexact_bounds(const QpOptions &qp_configured, double sqp_feasibility_tol,
                                  double sqp_optimality_tol) noexcept {
    const QpOptions qp =
        effective_qp_tolerances(qp_configured, sqp_feasibility_tol, sqp_optimality_tol);
    QpInexactBounds b;
    b.row = std::max(kCertificateRowFactor * qp.feasibility_tol,
                     kInexactAcceptanceFraction * sqp_feasibility_tol);
    b.stationarity = std::max(kCertificateStationarityFactor * qp.optimality_tol,
                              kInexactAcceptanceFraction * sqp_optimality_tol);
    b.complementarity = std::max(kCertificateComplementarityFactor * qp.feasibility_tol,
                                 kInexactAcceptanceFraction * sqp_optimality_tol);
    b.sign = kCertificateStationarityFactor * qp.optimality_tol;
    return b;
}

QpInexactVerdict qp_inexact_verdict(const TerminalCertificate &cert,
                                    const QpInexactBounds &b) noexcept {
    // A WRONG SIGN IS NEVER ACCEPTED, whichever condition the reading names first (R1): the sign
    // conjunct's own failure bit, or a per-entry sign reading past the certificate's own tau_D
    // (NaN included) -- never widened toward the SQP tolerance.
    if (cert.fails(QpCertificateRefusal::kSign) || cert.reason == QpCertificateRefusal::kSign ||
        !(cert.sign <= b.sign)) {
        return QpInexactVerdict::kRefusedSign;
    }
    if (!certificate_reason_is_inexact(cert.reason)) {
        return QpInexactVerdict::kRefusedReading;
    }
    // Every first-order reading, whatever the first failing one was; written so a NaN fails.
    const bool first_order = cert.row <= b.row && cert.bound <= b.row &&
                             cert.stationarity <= b.stationarity &&
                             cert.complementarity <= b.complementarity;
    if (!first_order) {
        return QpInexactVerdict::kRefusedReading;
    }
    if (cert.nonconvex && !cert.inertia_trusted && !(cert.curvature >= 0.0)) {
        return QpInexactVerdict::kRefusedCurvature;
    }
    return QpInexactVerdict::kAccepted;
}

void count_qp_inexact(SqpCounters &total, const TerminalCertificate &cert, QpInexactVerdict v,
                      QpInexactSite site) noexcept {
    switch (v) {
    case QpInexactVerdict::kAccepted:
        break;
    case QpInexactVerdict::kRefusedSign:
        ++total.qp_inexact_refused_sign;
        return;
    case QpInexactVerdict::kRefusedReading:
        ++total.qp_inexact_refused_reading;
        return;
    case QpInexactVerdict::kRefusedCurvature:
        ++total.qp_inexact_refused_curvature;
        return;
    }
    switch (cert.reason) {
    case QpCertificateRefusal::kRowGray:
        ++total.qp_inexact_accepted_row_gray;
        break;
    case QpCertificateRefusal::kStationarity:
        ++total.qp_inexact_accepted_stationarity;
        break;
    case QpCertificateRefusal::kComplementarity:
        ++total.qp_inexact_accepted_complementarity;
        break;
    case QpCertificateRefusal::kSecondOrderUnverified:
        ++total.qp_inexact_accepted_second_order;
        break;
    default: // unreachable: the verdict accepts no other reason
        break;
    }
    switch (site) {
    case QpInexactSite::kMain:
        ++total.qp_inexact_accepted_main;
        break;
    case QpInexactSite::kSoc:
        ++total.qp_inexact_accepted_soc;
        break;
    case QpInexactSite::kElastic:
        ++total.qp_inexact_accepted_elastic;
        break;
    case QpInexactSite::kFace:
        ++total.qp_inexact_accepted_face;
        break;
    }
}

bool resolve_qp_inexact(QpSolution &qs, const QpInexactBounds &b, QpInexactSite site,
                        SqpCounters &total) {
    if (qs.status != QpStatus::kInexact) {
        return false;
    }
    const QpInexactVerdict v = qp_inexact_verdict(qs.certificate, b);
    count_qp_inexact(total, qs.certificate, v, site);
    if (v == QpInexactVerdict::kAccepted) {
        qs.status = QpStatus::kOptimal;
        return true;
    }
    // Refused: the failed-subproblem route, with the walk's own kNumericalError export -- no
    // multipliers, and the activity the walk's working set held (ruling 5's bound exports, which a
    // kInexact exit carries, are taken back), so the next subproblem's warm seed is the one a
    // refusal always handed it.
    qs.status = QpStatus::kNumericalError;
    for (const Index i : qs.bound_exports) {
        if (i >= 0 && static_cast<std::size_t>(i) < qs.bound_state.size()) {
            qs.bound_state[static_cast<std::size_t>(i)] = BoundState::kFree;
        }
    }
    qs.bound_exports.clear();
    qs.lambda_e.setZero();
    qs.lambda_i.setZero();
    qs.z.setZero();
    return false;
}

bool face_refinement_taken(QpStatus outcome, QpSolution &refined, const QpInexactBounds &b,
                           SqpCounters &total) {
    if (outcome == QpStatus::kOptimal) {
        return true;
    }
    if (outcome != QpStatus::kInexact) {
        return false;
    }
    const QpInexactVerdict v = qp_inexact_verdict(refined.certificate, b);
    count_qp_inexact(total, refined.certificate, v, QpInexactSite::kFace);
    if (v != QpInexactVerdict::kAccepted) {
        return false;
    }
    refined.status = QpStatus::kOptimal;
    return true;
}

void fold_qp_inexact_counters(SqpCounters &total, const SqpCounters &phase) noexcept {
    total.qp_inexact_accepted_row_gray += phase.qp_inexact_accepted_row_gray;
    total.qp_inexact_accepted_stationarity += phase.qp_inexact_accepted_stationarity;
    total.qp_inexact_accepted_complementarity += phase.qp_inexact_accepted_complementarity;
    total.qp_inexact_accepted_second_order += phase.qp_inexact_accepted_second_order;
    total.qp_inexact_accepted_main += phase.qp_inexact_accepted_main;
    total.qp_inexact_accepted_soc += phase.qp_inexact_accepted_soc;
    total.qp_inexact_accepted_elastic += phase.qp_inexact_accepted_elastic;
    total.qp_inexact_accepted_face += phase.qp_inexact_accepted_face;
    total.qp_inexact_refused_sign += phase.qp_inexact_refused_sign;
    total.qp_inexact_refused_reading += phase.qp_inexact_refused_reading;
    total.qp_inexact_refused_curvature += phase.qp_inexact_refused_curvature;
}

} // namespace hven::detail

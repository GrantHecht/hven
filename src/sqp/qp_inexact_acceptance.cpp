// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// The SQP driver's acceptance rule for an inexact QP answer; see qp_inexact_acceptance.h.

#include <algorithm>
#include <cmath>
#include <limits>

#include <hven/detail/qp/walk/terminal_certificate.h>
#include <hven/detail/sqp/qp_inexact_acceptance.h>

namespace hven::detail {

double caller_dual_sign(const DualSignUnits &u, const Vec &lambda_i, const Vec &z,
                        const std::vector<BoundState> &bound_state) noexcept {
    const auto smax = [](double a, double b) {
        return (std::isnan(a) || std::isnan(b)) ? std::numeric_limits<double>::quiet_NaN()
                                                : std::max(a, b);
    };
    double out = 0.0;
    if (u.ji == nullptr) {
        return out;
    }
    const SpMatRM &J = *u.ji;
    const auto col = [&u](Index i) { return u.cols != nullptr ? (*u.cols)(i) : 1.0; };
    // Rows: |lambda_j^-| max(1, ||grad c_j||inf) in the caller's units.
    const Index rows = std::min<Index>(lambda_i.size(), J.rows());
    for (Index j = 0; j < rows; ++j) {
        const double l = lambda_i(j);
        if (!(l < 0.0) && !std::isnan(l)) {
            continue;
        }
        const double r = u.ineq_rows != nullptr ? (*u.ineq_rows)(j) : 1.0;
        double row_inf = 0.0;
        for (SpMatRM::InnerIterator it(J, j); it; ++it) {
            row_inf = smax(row_inf, std::abs(it.value()) / (r * col(it.col())));
        }
        out = smax(out, -l * r / u.obj * std::max(1.0, row_inf));
    }
    // Bounds: the wrong-signed price, a unit row, in the caller's units.
    const Index cols =
        std::min<Index>({z.size(), J.cols(), static_cast<Index>(bound_state.size())});
    for (Index i = 0; i < cols; ++i) {
        const double zi = z(i) / (u.obj * col(i));
        const BoundState st = bound_state[static_cast<std::size_t>(i)];
        const double wrong = st == BoundState::kAtLower   ? std::max(0.0, -zi)
                             : st == BoundState::kAtUpper ? std::max(0.0, zi)
                                                          : 0.0;
        out = smax(out, std::isnan(zi) ? zi : wrong);
    }
    return out;
}

QpInexactBounds qp_inexact_bounds(const QpOptions &qp, double sqp_feasibility_tol,
                                  double sqp_optimality_tol) noexcept {
    QpInexactBounds b;
    b.row = std::max(kCertificateRowFactor * qp.feasibility_tol,
                     kInexactAcceptanceFraction * sqp_feasibility_tol);
    b.stationarity = std::max(kCertificateStationarityFactor * qp.optimality_tol,
                              kInexactAcceptanceFraction * sqp_optimality_tol);
    b.complementarity = std::max(kCertificateComplementarityFactor * qp.feasibility_tol,
                                 kInexactAcceptanceFraction * sqp_optimality_tol);
    b.sign = kCertificateStationarityFactor * qp.optimality_tol;
    b.dual_sign = sqp_optimality_tol;
    return b;
}

QpInexactVerdict qp_inexact_verdict(const TerminalCertificate &cert,
                                    const QpInexactBounds &b) noexcept {
    // A WRONG SIGN IS NEVER ACCEPTED (R1, R2'): the certificate's sign conjunct failed, whichever
    // condition the reading names first (or its reading is past tau_D), or the answer's own
    // multipliers read past the SQP's optimality_tol in the NLP's absolute stationarity units
    // (TerminalCertificate::dual_sign, the reading the termination conjunct takes) -- so an
    // accepted answer cannot by itself fail the NLP's dual-sign conjunct, and no global data scale
    // dilutes it. NaN refuses.
    if (cert.fails(QpCertificateRefusal::kSign) || cert.reason == QpCertificateRefusal::kSign ||
        !(cert.sign <= b.sign) || !(cert.dual_sign <= b.dual_sign)) {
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
        ++total.diagnostics.qp_inexact_refused_multiplier_sign;
        return;
    case QpInexactVerdict::kRefusedReading:
        ++total.diagnostics.qp_inexact_refused_residual;
        return;
    case QpInexactVerdict::kRefusedCurvature:
        ++total.diagnostics.qp_inexact_refused_curvature;
        return;
    }
    switch (cert.reason) {
    case QpCertificateRefusal::kRowGray:
        ++total.diagnostics.qp_inexact_accepted_row_feasibility;
        break;
    case QpCertificateRefusal::kStationarity:
        ++total.diagnostics.qp_inexact_accepted_stationarity;
        break;
    case QpCertificateRefusal::kComplementarity:
        ++total.diagnostics.qp_inexact_accepted_complementarity;
        break;
    case QpCertificateRefusal::kSecondOrderUnverified:
        ++total.diagnostics.qp_inexact_accepted_second_order_unverified;
        break;
    default: // unreachable: the verdict accepts no other reason
        break;
    }
    switch (site) {
    case QpInexactSite::kMain:
        ++total.diagnostics.qp_inexact_accepted_main;
        break;
    case QpInexactSite::kSoc:
        ++total.diagnostics.qp_inexact_accepted_soc;
        break;
    case QpInexactSite::kElastic:
        ++total.diagnostics.qp_inexact_accepted_elastic;
        break;
    case QpInexactSite::kFace:
        ++total.diagnostics.qp_inexact_accepted_face;
        break;
    }
}

bool resolve_qp_inexact(QpSolution &qs, const QpInexactBounds &b, QpInexactSite site,
                        SqpCounters &total) {
    if (qs.status != QpStatus::kInexact) {
        return false;
    }
    if (b.caller_units) { // a scaled solve: the reading the NLP's own conjunct will take
        qs.certificate.dual_sign = caller_dual_sign(b.units, qs.lambda_i, qs.z, qs.bound_state);
    }
    const QpInexactVerdict v = qp_inexact_verdict(qs.certificate, b);
    count_qp_inexact(total, qs.certificate, v, site);
    qs.inexact_disposition = public_inexact_disposition(v);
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
    if (b.caller_units) { // a scaled solve: the reading the NLP's own conjunct will take
        refined.certificate.dual_sign =
            caller_dual_sign(b.units, refined.lambda_i, refined.z, refined.bound_state);
    }
    const QpInexactVerdict v = qp_inexact_verdict(refined.certificate, b);
    count_qp_inexact(total, refined.certificate, v, QpInexactSite::kFace);
    refined.inexact_disposition = public_inexact_disposition(v);
    if (v != QpInexactVerdict::kAccepted) {
        return false;
    }
    refined.status = QpStatus::kOptimal;
    return true;
}

void fold_qp_inexact_counters(SqpCounters &total, const SqpCounters &phase) noexcept {
    total.diagnostics.qp_inexact_accepted_row_feasibility +=
        phase.diagnostics.qp_inexact_accepted_row_feasibility;
    total.diagnostics.qp_inexact_accepted_stationarity +=
        phase.diagnostics.qp_inexact_accepted_stationarity;
    total.diagnostics.qp_inexact_accepted_complementarity +=
        phase.diagnostics.qp_inexact_accepted_complementarity;
    total.diagnostics.qp_inexact_accepted_second_order_unverified +=
        phase.diagnostics.qp_inexact_accepted_second_order_unverified;
    total.diagnostics.qp_inexact_accepted_main += phase.diagnostics.qp_inexact_accepted_main;
    total.diagnostics.qp_inexact_accepted_soc += phase.diagnostics.qp_inexact_accepted_soc;
    total.diagnostics.qp_inexact_accepted_elastic += phase.diagnostics.qp_inexact_accepted_elastic;
    total.diagnostics.qp_inexact_accepted_face += phase.diagnostics.qp_inexact_accepted_face;
    total.diagnostics.qp_inexact_refused_multiplier_sign +=
        phase.diagnostics.qp_inexact_refused_multiplier_sign;
    total.diagnostics.qp_inexact_refused_residual += phase.diagnostics.qp_inexact_refused_residual;
    total.diagnostics.qp_inexact_refused_curvature +=
        phase.diagnostics.qp_inexact_refused_curvature;
}

} // namespace hven::detail

// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// The SQP driver's acceptance rule for an inexact QP answer; see qp_inexact_acceptance.h.

#include <algorithm>
#include <cmath>
#include <limits>

#include <hven/detail/qp/ipqp/ipqp_engine.h>
#include <hven/detail/qp/ssn/ssn_engine.h>
#include <hven/detail/qp/walk/terminal_certificate.h>
#include <hven/detail/qp/walk/walk_engine.h>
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
    // Bounds: the wrong-signed price, a unit row, in the caller's units. A price vector that does
    // not match the activity it is read against is no reading (fails closed).
    if (z.size() != 0 && z.size() != static_cast<Index>(bound_state.size())) {
        return std::numeric_limits<double>::quiet_NaN();
    }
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

namespace {

// The one condition that QpInexactBounds::step_only does not ask.
bool no_second_order(const TerminalCertificate &cert) noexcept {
    return cert.nonconvex && !cert.inertia_trusted && !(cert.curvature >= 0.0);
}

} // namespace

bool taken_without_second_order(const QpSolution &qs) noexcept {
    return qs.inexact_disposition == QpInexactDisposition::kAccepted &&
           no_second_order(qs.certificate);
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
    if (!b.step_only && no_second_order(cert)) {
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
    // multipliers, and the activity the walk's working set held (the certified bound exports,
    // which a kInexact exit carries, are taken back), so the next subproblem's warm seed is the
    // one a refusal always handed it.
    take_back_qp_answer(qs, qs.z.size(), qs.lambda_e.size(), qs.lambda_i.size());
    return false;
}

void take_refused_qp_inexact(QpSolution &qs, QpInexactSite site, SqpCounters &total) noexcept {
    // A wrong sign has no reason among the accepted ones: it is counted at neither.
    if (qs.certificate.reason != QpCertificateRefusal::kSign) {
        count_qp_inexact(total, qs.certificate, QpInexactVerdict::kAccepted, site);
    }
    qs.inexact_disposition = QpInexactDisposition::kAccepted;
    qs.status = QpStatus::kOptimal;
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

bool qp_answer_blocks_unusable(Index n, Index me, Index mi, const Vec &x, const Vec &lambda_e,
                               const Vec &lambda_i, const Vec &z,
                               const std::vector<BoundState> &bound_state,
                               const std::vector<bool> &ineq_active,
                               const std::vector<bool> &tr_active) noexcept {
    const auto sized = [](const auto &v, Index k) { return static_cast<Index>(v.size()) == k; };
    return !sized(x, n) || !sized(lambda_e, me) || !sized(lambda_i, mi) || !sized(z, n) ||
           !sized(bound_state, n) || !sized(ineq_active, mi) || !sized(tr_active, n) ||
           !x.allFinite() || !lambda_e.allFinite() || !lambda_i.allFinite() || !z.allFinite();
}

namespace {
bool walk_answer_unusable(Index n, Index me, Index mi, const QpSolution &qs) noexcept {
    return qp_answer_blocks_unusable(n, me, mi, qs.x, qs.lambda_e, qs.lambda_i, qs.z,
                                     qs.bound_state, qs.ineq_active, qs.tr_active);
}

// A failed exit's second-order report: nothing established, the formulation a caller (the
// quasi-Newton bridge) marked on the answer kept.
void clear_second_order(QpSecondOrderReport &r) {
    const QpFormulation formulation = r.diagnostics.formulation;
    r = {};
    r.diagnostics.formulation = formulation;
}
} // namespace

void take_back_qp_answer(QpSolution &qs, Index n, Index me, Index mi) {
    // EVERY FIELD OF QpSolution, and what the walk's own kNumericalError exit leaves in it
    // (walk_engine.cpp, run()'s exit block). The structured binding does not compile once a field
    // is added or removed: whoever changes QpSolution must say here what a refusal leaves in it.
    auto &[status, x, lambda_e, lambda_i, z, bound_state, ineq_active, counters, tr_active, farkas,
           certificate, bound_exports, inexact_reason, inexact_disposition, second_order,
           x_stands_in] = qs;
    // status: kNumericalError.
    status = QpStatus::kNumericalError;
    // x: the final iterate, kept (the failure route reads it: qp_failure_is_retryable refuses a
    //   missized, non-finite or off-box one, as it refuses such a native iterate).
    // lambda_e, lambda_i, z: zeroed, at the subproblem's sizes (the exit's own setZero).
    lambda_e = Vec::Zero(me);
    lambda_i = Vec::Zero(mi);
    z = Vec::Zero(n);
    // bound_state: the working set's activity -- the certified exports (written only on
    //   a kOptimal or kInexact exit) taken back to kFree. A missized one has no working set to
    //   return to and is the cold activity (every column kFree), the activity a seed without one
    //   carries.
    for (const Index i : bound_exports) {
        if (i >= 0 && static_cast<std::size_t>(i) < bound_state.size()) {
            bound_state[static_cast<std::size_t>(i)] = BoundState::kFree;
        }
    }
    if (static_cast<Index>(bound_state.size()) != n) {
        bound_state.assign(static_cast<std::size_t>(n), BoundState::kFree);
    }
    // ineq_active, tr_active: the working set's, kept; a missized one is the cold one (all false).
    if (static_cast<Index>(ineq_active.size()) != mi) {
        ineq_active.assign(static_cast<std::size_t>(mi), false);
    }
    if (static_cast<Index>(tr_active.size()) != n) {
        tr_active.assign(static_cast<std::size_t>(n), false);
    }
    // counters: the solve's own cost, kept (its work was spent; the failed exit reports it).
    (void)counters;
    // farkas: kept. A kOptimal exit carries none; a kInexact one carries the toleranced
    //   certificate a refusal (kNumericalError) carries too.
    (void)farkas;
    // certificate: the terminal certificate's reading, kept (a refusal carries what it read).
    (void)certificate;
    // bound_exports: empty (only a kOptimal or kInexact exit exports).
    bound_exports.clear();
    // inexact_reason, inexact_disposition: left to the caller. resolve_qp_inexact keeps the raw
    //   reason and writes its refusal disposition (the row identities, trace-schema-v1 section 4);
    //   the source guard drops both (refuse_broken_qp_answer).
    (void)inexact_reason;
    (void)inexact_disposition;
    // second_order: left to the caller. A refused INEXACT answer keeps its report (the
    //   row reports a raw kInexact answer's report whatever the disposition); the source
    //   guard clears it to a failed exit's default (refuse_broken_qp_answer).
    (void)second_order;
    // x_stands_in: kept, as x is.
    (void)x_stands_in;
}

void refuse_broken_qp_answer(QpSolution &qs, Index n, Index me, Index mi) {
    take_back_qp_answer(qs, n, me, mi);
    qs.inexact_reason.reset();
    qs.inexact_disposition.reset();
    clear_second_order(qs.second_order);
}

bool admit_qp_answer(const QpEngine &source, Index n, Index me, Index mi, QpSolution &qs) {
    if ((qs.status != QpStatus::kOptimal && qs.status != QpStatus::kInexact) ||
        !walk_answer_unusable(n, me, mi, qs)) {
        return false;
    }
    refuse_broken_qp_answer(qs, n, me, mi);
    // The walk committed its border cache for the exit it took (a kOptimal or kInexact one); its
    // own kNumericalError exit leaves the cache invalid and hot_state() null.
    source.invalidate_hot_state();
    return true;
}

bool demote_unusable_optimal_answer(const QpProblem &qp, QpSolution &qs) {
    if (qs.status != QpStatus::kOptimal || !walk_answer_unusable(qp.n(), qp.me(), qp.mi(), qs)) {
        return false;
    }
    refuse_broken_qp_answer(qs, qp.n(), qp.me(), qp.mi());
    return true;
}

QpStatus admit_face_answer(Index n, Index me, Index mi, QpStatus outcome, QpSolution &out) {
    if (outcome != QpStatus::kOptimal && outcome != QpStatus::kInexact) {
        return outcome;
    }
    if (!walk_answer_unusable(n, me, mi, out)) {
        return outcome;
    }
    refuse_broken_qp_answer(out, n, me, mi);
    return QpStatus::kNumericalError;
}

bool admit_ssn_answer(SsnEngine &source, Index n, Index me, Index mi, SsnResult &res) {
    if (res.status != QpStatus::kOptimal || res.escape_reason != SsnEscape::kNone ||
        !qp_answer_blocks_unusable(n, me, mi, res.x, res.lambda_e, res.lambda_i, res.z,
                                   res.bound_state, res.ineq_active, res.tr_active)) {
        return false;
    }
    // The in-loop failed factorization (SsnEngine::solve's kSingular escape), field for field: an
    // escape carries no deferral, so a certificate this exit deferred is dropped on the engine,
    // which then owes its caller nothing.
    if (res.certification_deferred && source.has_deferred_certification()) {
        source.discard_deferred_certification();
    }
    res.certification_deferred = false;
    res.status = QpStatus::kNumericalError;
    res.escape_reason = SsnEscape::kSingular;
    res.escape_detail = "the SQP driver's answer guard: a kOptimal SSN exit whose step, "
                        "multipliers or activity are missized, or whose step or multipliers are "
                        "not finite";
    ++res.counters.ssn_escapes;
    ++res.counters.ssn_escape_singular;
    clear_second_order(res.second_order);
    return true;
}

bool admit_ipqp_answer(IpqpEngine &source, Index n, Index me, Index mi, IpqpResult &res) {
    if (res.declined_pinned ||
        (res.escape_reason != IpqpEscape::kNone && res.escape_reason != IpqpEscape::kBudget)) {
        return false;
    }
    const auto sized = [](const auto &v, Index k) { return static_cast<Index>(v.size()) == k; };
    const bool interior_unusable = !sized(res.s, mi) || !sized(res.zl, n) || !sized(res.zu, n) ||
                                   !res.s.allFinite() || !res.zl.allFinite() || !res.zu.allFinite();
    if (!interior_unusable &&
        !qp_answer_blocks_unusable(n, me, mi, res.x, res.lambda_e, res.lambda_i, res.z,
                                   res.bound_state, res.ineq_active, res.tr_active)) {
        return false;
    }
    res.answer_refused = true;
    // A failed exit's report stands on the structural basis alone (ipqp_engine.cpp: the
    // indication is built only on a converged, undowngraded solve).
    if (res.second_order.value == QpSecondOrder::kIndicated) {
        res.second_order.value = QpSecondOrder::kUnverified;
    }
    res.second_order.diagnostics.indication.reset();
    // THE CARRY IS DROPPED, DELIBERATELY AND CONSERVATIVELY. The solve that produced a refused
    // answer armed the tier's warm carry from its own finite internal state; it is cleared here, so
    // a refused answer's iterate never seeds a later solve. The main route drops the carry after
    // every escape too (sqp_solver.cpp, the kEscape branch), so a refusal there only does early
    // what the routing would do; on the elastic rungs a NATIVE escape of the tier keeps its carry,
    // and a REFUSED answer does not -- the guard cannot tell a refused answer's iterate from a
    // sound one, and a carry the next solve may not trust is not kept. Test:
    // QpAnswerGuard.ARefusedInteriorPointAnswerDropsTheWarmCarry.
    source.reset_warm_carry();
    if (res.escape_reason == IpqpEscape::kBudget) {
        // Already the budget escape the census counted and the stream traced: it stays that, and
        // `answer_refused` makes it read unusable (a budget exit whose final read was not refused).
        return true;
    }
    // A clean exit: the tier's own numerical escape (ipqp_engine.cpp's five-way census and its
    // `ipqp.escape` line), counted and traced once.
    ++res.counters.ipqp_escapes;
    ++res.counters.ipqp_escape_numerical;
    res.escape_reason = IpqpEscape::kNumerical;
    res.status = QpStatus::kNumericalError;
    source.trace_refused_exit(res);
    return true;
}

} // namespace hven::detail

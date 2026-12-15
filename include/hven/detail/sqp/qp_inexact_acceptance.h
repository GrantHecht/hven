// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

#pragma once

// qp_inexact_acceptance.h -- THE SQP DRIVER'S ONE ACCEPTANCE RULE FOR AN INEXACT QP ANSWER
// (qp-cert-contract; docs/notes/2026-12-qp-certificate-driver-contract.md section 4.2, as ruled).
//
// A QP answer the walk (or QpEngine::refine_on_face) returns QpStatus::kInexact stopped at its own
// point -- finite, in the box, stationary on its final face, multipliers kept -- but failed the
// terminal certificate after the repairs. Every consumer of a subproblem answer in the driver (the
// main QP, its retry, the IPQP fallback's cold walk, the SOC re-solve, each elastic rung, and the
// tier-3 face refinement; the restoration phase runs the same code) decides with THIS function:
//
//   ACCEPT iff every first-order reading r_X <= max(tau_X, kInexactAcceptanceFraction x the
//   SQP's own tolerance for the matching NLP measure): P (rows, bounds) against
//   common.feasibility_tol, S and D (stationarity, signs) and C (complementarity) against
//   common.optimality_tol, the tolerance the NLP's own stationarity and complementarity tests
//   read; tau_X is the certificate's own tolerance (terminal_certificate.h);
//   NEVER when the sign conjunct failed at all -- whichever condition the reading names first
//   (TerminalCertificate::fails) -- nor when the answer's own multipliers read past the SQP's
//   optimality_tol in the NLP's absolute stationarity units (TerminalCertificate::dual_sign:
//   |lambda_j^-| max(1, ||a_j||inf), bounds |z_i^-|; the reading the NLP termination's dual-sign
//   conjunct takes, so an accepted answer never by itself fails it and no global data scale
//   dilutes it) (Murray-Prieto: a stationary point with a wrong-signed member is not a usable
//   direction until the sign is repaired);
//   and, when the answer's second order is unverified (an H not known convex whose inertia read
//   at the answer was not a clean agreement), only with nonnegative curvature along the answer,
//   x'Hx >= 0 (for a step subproblem x is the step d).
//
// The bound is the stage-A invariant `kCert x qp_tol <= sqp_tol / 10` carried from "certified"
// to "usable". The invariant holds at the defaults (qp 1e-9 against SQP 1e-6); a caller who
// loosens the qp.* tolerances weakens the QP's certificates and this bound with them, and the
// NLP's claims stay guarded by the NLP test, its dual-sign conjunct included (deriving the QP
// tolerances from the SQP's is queued as separate work: docs/notes/2026-12-qp-certificate-driver-
// contract.md section 7). A defect a decade under the NLP's own resolution is
// invisible to every NLP test,
// and because the NLP's optimality measure exceeds its tolerance at every non-terminal iterate,
// the rule is a subset of the inexact-SQP termination tests (Byrd-Curtis-Nocedal 2008 Test I;
// Curtis-Johnson-Robinson-Waechter 2014 (2.17)) at kappa = 0.1, the funnel supplying the model
// reduction. It names no gray-row constant and no far-field forcing term.
//
// An ACCEPTED answer is an ordinary step: the caller treats it exactly as a certified one
// (multipliers adopted, SOC and radius growth allowed); its QpSolution::certificate still reads
// the failure, and the acceptance is counted per reason and per site (SqpCounters
// qp_inexact_*). A REFUSED answer takes the route a failed subproblem took before this rule: it
// becomes kNumericalError with its multipliers cleared (the failure step, the retry ladder,
// elastic, restoration), and a refused face refinement leaves the tier's own answer standing.

#include <optional>
#include <vector>

#include <hven/core/qp_second_order.h>
#include <hven/core/solver_counters.h>
#include <hven/core/solver_status.h>
#include <hven/core/types.h>
#include <hven/detail/qp/qp_problem.h>
#include <hven/detail/qp/terminal_certificate_types.h>
#include <hven/qp/qp_types.h>

namespace hven::detail {

/// The fraction of the SQP's own tolerance an inexact reading may reach: one decade under it.
inline constexpr double kInexactAcceptanceFraction = 0.1;

/// @brief THE CALLER'S UNITS of a scaled solve, for the dual-sign reading (qp-cert-contract scoped
///        re-review). The engine solves J~ = R J D with prices lambda~ = obj lambda / r (row
///        factors r, objective factor obj, column factors d); a sign reading taken on the engine's
///        J~ and lambda~ is off by those factors (column scaling alone: |lambda| ||J D|| for the
///        caller's |lambda| ||J||). Every pointer may be null (that factor is 1). `ji` is the
///        ENGINE inequality Jacobian the subproblem's rows were linearized from.
struct DualSignUnits {
    const SpMatRM *ji = nullptr;
    const Vec *ineq_rows =
        nullptr;               ///< r (ProblemScaling::ineq_rows); null when the row layer is off
    double obj = 1.0;          ///< ProblemScaling::obj
    const Vec *cols = nullptr; ///< d (the column layer's factors); null when it is off
};

/// @brief The dual-sign reading in the CALLER's units: max over rows of |lambda_j^-| max(1,
///        ||grad c_j||inf) and over non-fixed columns of the wrong-signed bound price |z_i^-| (a
///        unit row), with lambda_j = lambda~_j r_j / obj, grad c_j = J~_j / (r_j d), z_i = z~_i /
///        (obj d_i). @p lambda_i and @p z are engine prices; a bound price's side is read off
///        @p bound_state (kAtLower wants z >= 0, kAtUpper z <= 0, kFixed unsigned); @p z empty
///        reads rows only. Rows past the Jacobian's (an elastic rung's slack rows) and columns past
///        it (its slack columns) are not the caller's and are not read. NaN propagates.
double caller_dual_sign(const DualSignUnits &u, const Vec &lambda_i, const Vec &z,
                        const std::vector<BoundState> &bound_state) noexcept;

/// The acceptance bounds, in the certificate's units (each reading is relative already).
struct QpInexactBounds {
    double row = 0.0;             ///< P: rows and bounds
    double stationarity = 0.0;    ///< S: stationarity
    double complementarity = 0.0; ///< C
    /// D: the certificate's own tau_D, never widened toward the SQP tolerance -- a sign failing
    /// the certificate is refused (R1).
    double sign = 0.0;
    /// R2': the SQP's optimality_tol, against TerminalCertificate::dual_sign (absolute).
    double dual_sign = 0.0;
    /// Set on a SCALED solve: the dual-sign reading is re-taken in the caller's units
    /// (caller_dual_sign) before the verdict, so it is the quantity the NLP's own conjunct reads.
    bool caller_units = false;
    DualSignUnits units;
};

/// @brief The bounds for a driver whose QP engine is configured with @p qp and whose own
///        tolerances are @p sqp_feasibility_tol (rows) and @p sqp_optimality_tol (stationarity,
///        complementarity): max(tau_X, kInexactAcceptanceFraction x the SQP tolerance); the sign
///        bound is tau_D alone and the dual-sign bound the SQP's optimality_tol.
QpInexactBounds qp_inexact_bounds(const QpOptions &qp, double sqp_feasibility_tol,
                                  double sqp_optimality_tol) noexcept;

/// The driver's verdict on one kInexact answer.
enum class QpInexactVerdict {
    kAccepted,       ///< an ordinary step
    kRefusedSign,    ///< the sign conjunct failed (first or not), or dual_sign past optimality_tol
    kRefusedReading, ///< a first-order reading past its bound (NaN included), or a reason
                     ///< that is not an inexact one
    kRefusedCurvature, ///< second order unverified and x'Hx < 0 (or NaN) along the answer
};

/// @brief The public name of a verdict (QpInexactDisposition), one to one.
constexpr QpInexactDisposition public_inexact_disposition(QpInexactVerdict v) noexcept {
    switch (v) {
    case QpInexactVerdict::kRefusedSign:
        return QpInexactDisposition::kRefusedMultiplierSign;
    case QpInexactVerdict::kRefusedReading:
        return QpInexactDisposition::kRefusedResidual;
    case QpInexactVerdict::kRefusedCurvature:
        return QpInexactDisposition::kRefusedCurvature;
    case QpInexactVerdict::kAccepted:
        break;
    }
    return QpInexactDisposition::kAccepted;
}

/// @brief THE RULE (see the file banner). Pure.
/// @param cert The answer's terminal certificate reading (QpSolution::certificate).
/// @param b    The driver's bounds (qp_inexact_bounds).
QpInexactVerdict qp_inexact_verdict(const TerminalCertificate &cert,
                                    const QpInexactBounds &b) noexcept;

/// Where the driver read the answer, for the per-site counts.
enum class QpInexactSite {
    kMain,    ///< the major's subproblem: the walk, its retry, the IPQP fallback's cold walk
    kSoc,     ///< the second-order correction re-solve
    kElastic, ///< an elastic-ladder rung
    kFace,    ///< a tier-3 face refinement (QpEngine::refine_on_face)
};

/// @brief Counts @p v at @p site into @p total's qp_inexact_* fields (per reason of @p cert when
///        accepted, per verdict when refused).
void count_qp_inexact(SqpCounters &total, const TerminalCertificate &cert, QpInexactVerdict v,
                      QpInexactSite site) noexcept;

/// @brief A subproblem answer as the driver consumes it: a kInexact answer is decided and counted
///        here, and leaves as kOptimal (accepted: an ordinary step, multipliers kept) or
///        kNumericalError (refused: multipliers cleared, today's failure route). Any other status
///        is left untouched.
/// @return true iff @p qs was kInexact and was accepted.
bool resolve_qp_inexact(QpSolution &qs, const QpInexactBounds &b, QpInexactSite site,
                        SqpCounters &total);

/// @brief A tier-3 face refinement's outcome as the driver consumes it: true iff the refined
///        answer replaces the tier's -- kOptimal, or kInexact accepted by the rule (counted at
///        kFace; the refined answer's status is then set kOptimal, an ordinary step). A refused
///        kInexact or a kNumericalError leaves the tier's own answer standing.
bool face_refinement_taken(QpStatus outcome, QpSolution &refined, const QpInexactBounds &b,
                           SqpCounters &total);

/// @brief The four identities an SQP row's (effective qp_status, reason, disposition) satisfy
///        (docs/trace-schema-v1.md section 4): reason and disposition both absent or both
///        present; kAccepted implies kOptimal; any refusal implies kNumericalError; a
///        kMultiplierSign reason implies kRefusedMultiplierSign. Asserted on every row the SQP
///        engine builds (a Debug build checks every row the test suite produces).
constexpr bool
qp_inexact_row_identities_hold(QpStatus qp_status, const std::optional<QpInexactReason> &reason,
                               const std::optional<QpInexactDisposition> &disposition) noexcept {
    if (reason.has_value() != disposition.has_value()) {
        return false;
    }
    if (!disposition) {
        return true;
    }
    if (*disposition == QpInexactDisposition::kAccepted) {
        if (qp_status != QpStatus::kOptimal) {
            return false;
        }
    } else if (qp_status != QpStatus::kNumericalError) {
        return false;
    }
    return *reason != QpInexactReason::kMultiplierSign ||
           *disposition == QpInexactDisposition::kRefusedMultiplierSign;
}

/// @brief Row identity 7 (the second-order report, S0 spec r6 6.7) on one SQP iteration record's
///        attempt members: (a) no label unless a subproblem was solved; (b) a
///        second_order_unverified inexact answer reads kUnverified; (c) diagnostics present iff
///        the label is, the basis iff kConvex, the indication iff kIndicated; (d) never
///        kCertified (0.2.0 has no certifying producer).
inline bool qp_second_order_row_identities_hold(
    const std::optional<bool> &qp_solved, const std::optional<QpInexactReason> &reason,
    const std::optional<QpSecondOrder> &label,
    const std::optional<QpSecondOrderDiagnostics> &diagnostics) noexcept {
    if (label.has_value() && qp_solved != std::optional<bool>(true)) {
        return false;
    }
    if (reason == std::optional<QpInexactReason>(QpInexactReason::kSecondOrderUnverified) &&
        label != std::optional<QpSecondOrder>(QpSecondOrder::kUnverified)) {
        return false;
    }
    if (diagnostics.has_value() != label.has_value()) {
        return false;
    }
    if (!label.has_value()) {
        return true;
    }
    return diagnostics->convexity_basis.has_value() == (*label == QpSecondOrder::kConvex) &&
           diagnostics->indication.has_value() == (*label == QpSecondOrder::kIndicated) &&
           *label != QpSecondOrder::kCertified;
}

/// @brief Folds a restoration sub-solve's qp_inexact_* decisions into the parent's total.
void fold_qp_inexact_counters(SqpCounters &total, const SqpCounters &phase) noexcept;

} // namespace hven::detail

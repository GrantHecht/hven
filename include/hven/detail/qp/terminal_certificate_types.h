// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

#pragma once

/**
 * @file terminal_certificate_types.h
 * @brief The walk's terminal optimality certificate: its verdict and readings
 *        (docs/notes/2026-12-qp-terminal-certificate.md, section 4).
 *
 * Kept apart from the function (detail/qp/walk/terminal_certificate.h) so QpSolution can carry a
 * reading without the walk's headers.
 */

#include <cstdint>
#include <limits>

#include <hven/core/types.h>

namespace hven::detail {

/// @brief The first condition a terminal certificate reading failed, in reading order.
///
/// A reading is taken at every would-be kOptimal exit of the walk and of
/// QpEngine::refine_on_face (detail::terminal_certificate). The values are stable: the QP dump's
/// `tcr` token and the oracle harness's replay record them as integers.
enum class QpCertificateRefusal : int {
    kNone = 0,
    kRowStructural = 1,         ///< a row past tau_P and past the walk's structural margin
    kRowGray = 2,               ///< a row past tau_P but inside the structural margin
    kBound = 3,                 ///< x off its (effective) box past tau_P
    kRowAccuracyCap = 4,        ///< the caller's row-accuracy cap exceeded (all rows)
    kSign = 5,                  ///< a wrong-signed multiplier past tau_D
    kStationarity = 6,          ///< stationarity past tau_S (data scale, every column)
    kComplementarity = 7,       ///< the complementarity gap past tau_C
    kSecondOrderUnverified = 8, ///< H not known convex; the read was not a clean agreement
};

/// @brief A short stable name for @p r ("none", "row_structural", ...).
const char *certificate_refusal_name(QpCertificateRefusal r) noexcept;

/// @brief One terminal certificate reading (detail::terminal_certificate).
///
/// Every reading is relative and in the QP's own (engine) units, read on the EFFECTIVE QP (trust
/// region folded into the box) at the exported point, with the bound multipliers re-priced at
/// that point. A NaN anywhere reads NaN and fails its test.
struct TerminalCertificate {
    bool read = false;  ///< a reading was taken (a would-be kOptimal exit was reached)
    bool holds = false; ///< every condition held (reason == kNone)
    QpCertificateRefusal reason = QpCertificateRefusal::kNone;
    /// EVERY condition that failed, not only the first (qp-cert-contract review, R1): bit
    /// `1u << static_cast<int>(r)` set iff condition r failed (a failing row sets kRowStructural
    /// or kRowGray, whichever it is). `reason` is the lowest-order set bit in reading order; a
    /// consumer that must refuse on a condition whatever came first reads `fails(r)`.
    std::uint32_t failed = 0;
    /// True iff condition @p r failed on this reading (see `failed`).
    constexpr bool fails(QpCertificateRefusal r) const noexcept {
        return (failed & (1u << static_cast<unsigned>(r))) != 0;
    }
    /// P: worst row violation beyond its rounding floor over its row scale
    /// max(1, |b_j|, ||a_j||_1 ||x||inf) (equality two-sided, inequality one-sided), every row.
    double row = 0.0;
    /// P: worst bound violation over max(1, |bound|, ||x||inf), every column.
    double bound = 0.0;
    /// H: the l1 residual of the leading row_accuracy_eq_rows equality rows plus the positive
    /// parts of EVERY inequality row, and its rounding floor; `cap` is the cap read against
    /// (+inf: none handed in, the condition not read).
    double cap = std::numeric_limits<double>::infinity();
    double cap_residual = 0.0;
    double cap_floor = 0.0;
    /// S: max_i max(0, R_i - min(fl_i, tau_S s)) / s, s = max(1, ||g||inf, ||Hx||inf), over every
    /// column, r with the re-priced z; fl_i = c_i u (m_i + |z_i|) the double evaluation's rounding
    /// floor, R_i = |r_i| computed in double where fl_i <= tau_S s and the EXACT |r_i| (rounded up)
    /// where fl_i > tau_S s. Holds at tau_S: every certified column's true residual is within
    /// 3 tau_S s.
    double stationarity = 0.0;
    /// S's largest floor over the tolerance level, max_i fl_i / (tau_S s); > 1 iff some column
    /// was read exactly (`exact_columns` of them).
    double floor_ratio = 0.0;
    Index exact_columns = 0;
    /// THE LEAST-SQUARES MULTIPLIERS (QpEngine::certificate_multiplier_repair): the
    /// factorizations spent at this exit computing them (also counted in
    /// diagnostics.terminal_certificate.resolves), and whether the exported multipliers are
    /// theirs (the walk's failed the certificate, these hold it).
    Index multiplier_repairs = 0;
    bool multipliers_repaired = false;
    /// D: the worst wrong-signed multiplier (lambda_i < 0; z against the side x sits on; a fixed
    /// column unsigned) over the same data scale.
    double sign = 0.0;
    /// qp-cert-contract review, R2': the wrong-signed multipliers in the NLP's ABSOLUTE
    /// stationarity units, the reading SqpKkt::dual_sign takes at termination: max over rows of
    /// |lambda_j^-| max(1, ||a_j||inf) and over non-fixed columns of the re-priced |z_i^-| against
    /// the side x sits on. Not a certificate condition; the SQP's acceptance rule refuses an
    /// inexact answer whose reading exceeds its optimality_tol (detail::qp_inexact_verdict).
    double dual_sign = 0.0;
    /// C: sum_j max(lambda_j, 0) max(0, b_j - a_j x) + sum_i |z_i| dist_i over max(1, |f(x)|).
    double complementarity = 0.0;
    /// H neither structurally convex nor declared convex. A legacy decision input; the report
    /// is QpSolution::second_order.
    bool nonconvex = false;
    /// The deciding inertia verdict was a clean agreeing kOk (or H convex). A legacy decision
    /// input, meaningful only when `read`; the report is QpSolution::second_order.
    bool inertia_trusted = true;
    /// Working members whose computed multiplier is at most tau_D of the data scale (reported,
    /// never refused: the working face's null space is then smaller than the critical cone). 0 does
    /// not show that the two spaces agree: rounding can put a multiplier that is exactly zero
    /// above this limit.
    Index weakly_active = 0;
    /// Active columns whose bound multiplier the re-price moved past the column's rounding floor.
    Index repriced = 0;
    /// The data scale max(1, ||g||inf, ||Hx||inf) that S and D are read over (and the negligible
    /// multiplier threshold tau_D x data_scale of the free-on-bound re-price).
    double data_scale = 1.0;
    /// x'Hx at the point read (qp-cert-contract): the curvature of the QP along its own answer,
    /// which for a step subproblem is the step. Read on every reading (one dot product: Hx is
    /// already formed for S); the SQP driver's acceptance of an inexact answer whose second order
    /// is unverified requires it >= 0 (detail::qp_inexact_verdict). NaN reads NaN.
    double curvature = 0.0;
    /// Stage B's face re-solve at this exit, when one was taken (QpEngine::
    /// enforce_terminal_certificate): `resolve_reason` is the candidate's first failed condition
    /// (kNone: it held and was adopted), with its P/S/D/C readings; `resolve_tried` false when no
    /// re-solve was taken, `resolve_solved` false when it returned no finite answer.
    bool resolve_tried = false;
    bool resolve_solved = false;
    QpCertificateRefusal resolve_reason = QpCertificateRefusal::kNone;
    double resolve_row = 0.0;
    double resolve_bound = 0.0;
    double resolve_stationarity = 0.0;
    double resolve_sign = 0.0;
    double resolve_complementarity = 0.0;
};

} // namespace hven::detail

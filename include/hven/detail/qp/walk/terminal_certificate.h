// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

#pragma once

/**
 * @file terminal_certificate.h
 * @brief THE TERMINAL CERTIFICATE (docs/notes/2026-12-qp-terminal-certificate.md, sections 4.1,
 *        4.2 and 4.4, as ruled): one pure function of the point and multipliers a would-be
 *        kOptimal exit is about to export.
 *
 * Read at every would-be kOptimal exit of QpEngine::run() and of QpEngine::refine_on_face(), and
 * ENFORCED (stage B): no kOptimal is returned on a failed certificate. In run() a failure takes
 * the bounded repairs of QpEngine::enforce_terminal_certificate (an unregularized face re-solve,
 * least-squares multipliers, the returns to the walk, one inertia re-read for second order) and
 * otherwise ends kInexact (the walk's own answer, multipliers kept: certificate_reason_is_inexact)
 * or kNumericalError (a structural row, a bound, the cap); refine_on_face returns the same outcome
 * (qp-cert-contract). The verdict and readings are recorded (QpSolution::certificate,
 * QpCounters::diagnostics.terminal_certificate fields, the QP dump's `tcr` token).
 *
 * WHAT IT READS, on the EFFECTIVE QP (trust region folded into the box), in the QP's own units.
 * With a low-rank part the Hessian is H + u diag(theta) u' - v v' on the first vars variables:
 * it is added to Hx, the curvature, the term magnitudes, the exact columns and the second-order
 * test (a diagonal H >= 0 alone says nothing of the full Hessian).
 *
 *  0. THE BOUND RE-PRICE. On every ACTIVE column -- pinned (bound_state != kFree), or sitting
 *     exactly on a finite bound of the effective box -- z_i is recomputed AT x:
 *     z_i = (Hx + g + Ae'lambda_e + Ai'lambda_i)_i; z on any other column reads 0. The walk prices
 *     z at its pass's EQP answer, which the stationary disjunct does not export; this removes
 *     that mismatch. A column on its bound that the working set leaves free may carry a KKT
 *     bound multiplier of the right sign (D reads it); reading its residual as stationarity
 *     instead would refuse a KKT point. Such a column is priced only when its residual exceeds
 *     tau_D x the data scale (else z = 0 and S reads it); a certified one is exported at its
 *     bound (certified_bound_export). The re-priced z is returned
 *     through @p z_repriced when asked for; the input is never modified.
 *  P. Every equality row (two-sided), inequality row (one-sided) and bound, with NO
 *     regularization allowance: a row's violation beyond its rounding floor
 *     (nnz_j + 1) u (|a_j||x| + |b_j|) over max(1, |b_j|, ||a_j||_1 ||x||inf); a bound's over
 *     max(1, |bound|, ||x||inf). Pass iff <= tau_P = kCertificateRowFactor * feasibility_tol.
 *     A failing row past the walk's structural margin (kInfeasibilityMarginFactor x
 *     row_tolerance, the footprint allowance included) names kRowStructural; else a failing bound
 *     names kBound; else kRowGray.
 *  H. When @p row_accuracy_cap is finite: the l1 residual of the leading @p row_accuracy_eq_rows
 *     equality rows plus the positive parts of EVERY inequality row (working or not) must be at
 *     most max(cap, floor), the floor row_accuracy_reading's rounding level.
 *  D. lambda_i >= 0 on every row; z of the right sign for the side x sits on (the nearer finite
 *     bound; a fixed column unsigned): worst wrong-signed magnitude over the DATA scale
 *     max(1, ||g||inf, ||Hx||inf). Pass iff <= tau_D = kCertificateStationarityFactor * opt_tol.
 *  S. Stationarity on EVERY column, over the DATA scale s = max(1, ||g||inf, ||Hx||inf) (the
 *     multiplier terms are left out of the scale, so a huge multiplier cannot widen the test),
 *     with a rounding excuse BOUNDED AT TOLERANCE LEVEL (v0.2.1): a column holds iff
 *     R_i <= tau_S s + min(fl_i, tau_S s). fl_i = c_i u (m_i + |z_i|) is the double evaluation's
 *     rounding floor (c_i the term count, m_i the sum of the term magnitudes). Where
 *     fl_i <= tau_S s, R_i is |r_i| computed in double, so the returned point's true residual is
 *     at most 3 tau_S s; where fl_i > tau_S s -- multiplier terms too large for the double reading
 *     to say anything at tolerance level -- R_i is the EXACT residual of the returned x, lambda
 *     and z (ExactAccumulator, rounded up), so it is at most 2 tau_S s, and an active column is
 *     re-priced on the exact value. Pass iff <= tau_S = tau_D. (A floor capped at the data scale,
 *     f31f55844, still let a residual as large as the gradient through.)
 *  C. sum_j max(lambda_j, 0) max(0, b_j - a_j x) + sum_i |z_i| dist_i (dist_i: x_i's distance to
 *     the bound on its side) over max(1, |f(x)|). Pass iff <= tau_C =
 *     kCertificateComplementarityFactor * feasibility_tol.
 *  2. For a nonconvex H (not hessian_is_nonneg_diagonal, not hessian_known_convex; with a
 *     low-rank part only hessian_known_convex counts): the deciding
 *     inertia read must be a clean agreement (@p inertia_trusted: evidence, not a proof);
 *     otherwise kSecondOrderUnverified. The evidence is that the reduced Hessian looks positive
 *     definite on the working face; weakly active working members are counted, never refused,
 *     and when there are any that agreement does not imply a local minimizer (the second-order
 *     report, QpSolution::second_order).
 *
 * Where a sum or a size that one of these readings needs overflows, it is taken in exact
 * arithmetic (ExactAccumulator): the order of the terms and an infinite size decide nothing. A
 * point with an infinite entry fails P. Two values are not covered: u'x or v'x of the low-rank
 * part past the largest double refuses the point, and dual_sign (one product per row) then reads
 * infinite.
 *
 * When S fails on a column whose floor exceeds tau_S s, the caller reads the certificate once
 * more on least-squares multipliers fitted at the same point and working set
 * (certificate_multiplier_fit, below) and exports them iff it then holds: multipliers inflated on
 * near-dependent rows are replaced, necessary ones are kept, and a point that is not stationary
 * stays refused.
 *
 * The first condition that fails, in the order P, H, D, S, C, 2, names the reason; every failing
 * condition is recorded too (TerminalCertificate::failed). Beside D, the reading also carries
 * `dual_sign`, the wrong-signed multipliers in the NLP's absolute stationarity units (the SQP's
 * acceptance rule reads it against its own optimality_tol; it is not a condition here). Cost: two
 * products with H and with each A and their absolute-value twins; no solve. A column read exactly
 * costs its terms in integer arithmetic (and a column-major copy of H and A, once per reading
 * that needs one).
 */

#include <optional>
#include <vector>

#include <hven/core/solver_counters.h>
#include <hven/core/solver_status.h>
#include <hven/core/types.h>
#include <hven/detail/qp/dual_factors.h>
#include <hven/detail/qp/qp_problem.h>
#include <hven/detail/qp/terminal_certificate_types.h>
#include <hven/detail/qp/working_set.h>
#include <hven/linear/dense_policy.h>
#include <hven/qp/qp_types.h>

namespace hven::detail {

struct LowRankHessian;

/// tau_P = kCertificateRowFactor * feasibility_tol (the classifier's structural margin factor).
inline constexpr double kCertificateRowFactor = 10.0;
// tau_S = tau_D = kCertificateStationarityFactor * optimality_tol (detail/qp/dual_factors.h).
/// tau_C = kCertificateComplementarityFactor * feasibility_tol (the polish's complementarity
/// factor).
inline constexpr double kCertificateComplementarityFactor = 100.0;

/// @brief The terminal certificate reading of an about-to-be-exported point (see the file
///        banner). Pure: reads its arguments only.
/// @param qp       the EFFECTIVE QP (trust region folded into the box).
/// @param ws       the working set; read only for which columns are pinned and which inequality
///                 rows are working (the weakly-active count).
/// @param z        bound multipliers as priced, BEFORE the trust-region clearing.
/// @param opts     the effective options: feasibility_tol, optimality_tol, dual_regularization
///                 (the structural margin), hessian_known_convex.
/// @param z_repriced  if non-null, receives the re-priced z.
/// @param low_rank the low-rank part of H on the first low_rank->vars variables, or null when
///                 qp.H is the whole Hessian.
TerminalCertificate terminal_certificate(const QpProblem &qp, const WorkingSet &ws, const Vec &x,
                                         const Vec &lambda_e, const Vec &lambda_i, const Vec &z,
                                         const QpOptions &opts, double row_accuracy_cap,
                                         Index row_accuracy_eq_rows, bool inertia_trusted,
                                         Vec *z_repriced = nullptr,
                                         const LowRankHessian *low_rank = nullptr);

// THE LEAST-SQUARES MULTIPLIERS (v0.2.1; detail::certificate_multiplier_fit). When a failed
// stationarity reading had a column whose rounding floor exceeds the tolerance (the multipliers'
// terms too large to certify anything at tolerance level), the certificate is read again on
// multipliers fitted afresh at the same point and working set: at most
// kCertificateMultiplierRepairBudget fits per solve, each one factorization of the fit's
// quasi-definite system plus at most kCertificateSignDrops more when a member comes out
// wrong-signed; kCertificateMultiplierFitRegularization is the fit's Tikhonov weight on
// unit-norm rows, and kCertificateMultiplierFitRefinements the most exact-residual refinement steps
// on the same factor. Charged to diagnostics.terminal_certificate.resolves
// (an adoption to resolve_adoptions).
constexpr Index kCertificateMultiplierRepairBudget = 2;
constexpr Index kCertificateSignDrops = 2;
constexpr double kCertificateMultiplierFitRegularization = 1e-10;
constexpr Index kCertificateMultiplierFitRefinements = 10;
/// The exact-residual refinement stops once every fitted column's exact residual is within this
/// fraction of the tolerance level tau_S s.
constexpr double kCertificateMultiplierFitTarget = 0.1;

/// @brief THE LEAST-SQUARES MULTIPLIERS (v0.2.1; S above): multipliers fitted at the FIXED point
///        @p x on the working set @p ws.
///
/// The unknowns are every equality row and every working inequality row, each scaled to unit
/// norm over the fit's columns F -- the columns neither pinned nor exactly on a bound of the
/// effective box (those carry a free z, which the certificate's step 0 prices from the answer).
/// The fit is min ||(Hx + g)_F + M y||^2 + rho ||y||^2, M = A_F' D (D the unit-norm scaling,
/// rho = kCertificateMultiplierFitRegularization), solved through the quasi-definite system
/// [I, M; M', -rho I] in a local KktFactor (hven::linear), then refined on the same factor against
/// the EXACT stationarity residual of the current multipliers (ExactAccumulator; at most
/// kCertificateMultiplierFitRefinements steps, the best vector kept): mixed-precision iterative
/// refinement, so the multipliers become as accurate as binary64 allows even where their terms
/// are far larger than the gradient (SAWPATH qp1: 137x the tolerance at the walk's multipliers,
/// 1e-2 of it refined, in an offline replay of the same refinement). The refinement starts from
/// zero (the Tikhonov solution) and, when that does not reach kCertificateMultiplierFitTarget of
/// tau_S s, again from the multipliers @p lambda_e, @p lambda_i hold on entry (Tikhonov leaves a
/// necessary component on a direction of singular value below sqrt(rho) at zero; a correction
/// from multipliers that carry it keeps it); the smaller exact residual wins. The
/// unit-norm scaling makes the fit minimize the TERMS a_j lambda_j, not the multipliers: a
/// necessary multiplier on a row of tiny norm keeps its size (ALLINITC: 2.2e9 on a row of norm
/// 1.3e-8 balances g = 28), and a direction of singular value below sqrt(rho) stays near zero (so
/// the 1e70 that near-dependent rows of norm 1e-35 allow is never produced). A wrong-signed
/// working row or active column (past tau_D of the data scale) leaves the fit -- the row at
/// lambda = 0, the column into F at z = 0 -- and it is taken again, at most kCertificateSignDrops
/// times; on a degenerate face this is a heuristic, not NNLS, so it can miss a right-signed
/// vector (a completeness loss, never a false pass). Nothing is certified here: the caller reads
/// the certificate on the result. Reads @p lambda_e and @p lambda_i on entry (sized me, mi, else
/// std::invalid_argument) and overwrites them (zero off the fit); each
/// factorization increments @p factorizations and counters.diagnostics.terminal_certificate
/// .resolves. False when a factorization fails, when the fit is not finite, or when no column of
/// the face is free (there is nothing to fit, and nothing is factorized).
bool certificate_multiplier_fit(const QpProblem &qp, const WorkingSet &ws, const Vec &x,
                                int threads, hven::linear::DensePolicy dense, const QpOptions &opts,
                                Vec &lambda_e, Vec &lambda_i, Index &factorizations,
                                QpCounters &counters);

/// @brief RULING 5's EXPORT (stage B), on a CERTIFIED point whose z is the re-priced z the
///        certificate read: a column @p bound_state leaves kFree that carries a non-zero z sits
///        exactly on a bound with a non-negligible multiplier (step 0); it is reported at that
///        bound (kFixed when both bounds equal x, kAtLower with z > 0, kAtUpper with z < 0), and
///        any other kFree column's z is zeroed, so no kFree column carries a multiplier.
/// @return the number of columns reported at a bound.
Index certified_bound_export(const QpProblem &qp, const Vec &x, Vec &z,
                             std::vector<BoundState> &bound_state);

/// @brief qp-cert-contract: true iff a certificate that failed on @p r leaves a usable answer of
///        the subproblem -- QpStatus::kInexact, multipliers kept: a gray row, a wrong sign,
///        stationarity, complementarity, an unverified second order. A structural row, a bound
///        and the row-accuracy cap are not (kNumericalError): their point is not an answer of the
///        subproblem the caller posed.
constexpr bool certificate_reason_is_inexact(QpCertificateRefusal r) noexcept {
    return r == QpCertificateRefusal::kRowGray || r == QpCertificateRefusal::kSign ||
           r == QpCertificateRefusal::kStationarity ||
           r == QpCertificateRefusal::kComplementarity ||
           r == QpCertificateRefusal::kSecondOrderUnverified;
}

/// @brief The public reason (QpInexactReason) a certificate that failed on @p r reports, or
///        nullopt for a reason that is not an inexact one (kNone, a structural row, a bound, the
///        row-accuracy cap: those exits are kOptimal or kNumericalError). Exactly the five values
///        certificate_reason_is_inexact accepts have an image, one to one.
constexpr std::optional<QpInexactReason> public_inexact_reason(QpCertificateRefusal r) noexcept {
    switch (r) {
    case QpCertificateRefusal::kRowGray:
        return QpInexactReason::kRowFeasibility;
    case QpCertificateRefusal::kSign:
        return QpInexactReason::kMultiplierSign;
    case QpCertificateRefusal::kStationarity:
        return QpInexactReason::kStationarity;
    case QpCertificateRefusal::kComplementarity:
        return QpInexactReason::kComplementarity;
    case QpCertificateRefusal::kSecondOrderUnverified:
        return QpInexactReason::kSecondOrderUnverified;
    default:
        return std::nullopt;
    }
}

/// @brief Folds one reading into QpCounters::diagnostics.terminal_certificate.
void count_terminal_certificate(QpCounters &counters, const TerminalCertificate &cert) noexcept;

} // namespace hven::detail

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
//   (TerminalCertificate::fails), and judged per entry in each column's own units
//   (terminal_certificate.h, D), never widened toward the SQP tolerance (Murray-Prieto: a
//   stationary point with a wrong-signed member is not a usable direction until the sign is
//   repaired);
//   and, when the answer's second order is unverified (a nonconvex H without a trusted inertia
//   verdict), only with nonnegative curvature along the answer, x'Hx >= 0 (for a step
//   subproblem x is the step d).
//
// The bound is the stage-A invariant `kCert x qp_tol <= sqp_tol / 10` carried from "certified"
// to "usable", and the invariant is MADE TO HOLD (qp-cert-contract review, R4): the driver hands
// its QP engines effective tolerances derived from its own (effective_qp_tolerances: the
// configured QP tolerance, capped where its certificate tolerance would exceed a tenth of the SQP
// tolerance it serves, never below kQpToleranceFloor), so a loose qp.* tolerance cannot widen
// either the certificate or this rule. A defect a decade under the NLP's own resolution is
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

#include <hven/core/solver_counters.h>
#include <hven/core/types.h>
#include <hven/detail/qp/qp_problem.h>
#include <hven/detail/qp/terminal_certificate_types.h>
#include <hven/qp/qp_types.h>

namespace hven::detail {

/// The fraction of the SQP's own tolerance an inexact reading may reach: one decade under it.
inline constexpr double kInexactAcceptanceFraction = 0.1;

/// The floor below which the derived QP tolerances are not pushed (about 4.5e3 unit roundoffs):
/// a finer SQP tolerance than the QP can resolve relative to its data holds the invariant at the
/// floor, not at a tenth of the SQP tolerance. A configured QP tolerance below it is kept.
inline constexpr double kQpToleranceFloor = 1e-12;
/// The relative slack a configured QP tolerance may exceed its cap by (rounding only).
inline constexpr double kCapSlack = 1e-9;

/// @brief THE EFFECTIVE QP TOLERANCES a driver with SQP tolerances @p sqp_feasibility_tol and
///        @p sqp_optimality_tol hands its QP engines (qp-cert-contract review, R4): @p qp with
///        optimality_tol capped at kInexactAcceptanceFraction x sqp_optimality_tol /
///        kCertificateStationarityFactor and feasibility_tol at the smaller of
///        kInexactAcceptanceFraction x sqp_feasibility_tol / kCertificateRowFactor and
///        kInexactAcceptanceFraction x sqp_optimality_tol / kCertificateComplementarityFactor --
///        so every certificate tolerance is at most a tenth of the SQP tolerance it serves -- each
///        cap no smaller than kQpToleranceFloor. A tolerance within kCapSlack of its cap, or under
///        it, is returned unchanged (the defaults are). Every other field is @p qp's.
QpOptions effective_qp_tolerances(QpOptions qp, double sqp_feasibility_tol,
                                  double sqp_optimality_tol) noexcept;

/// The acceptance bounds, in the certificate's units (each reading is relative already).
struct QpInexactBounds {
    double row = 0.0;             ///< P: rows and bounds
    double stationarity = 0.0;    ///< S: stationarity
    double complementarity = 0.0; ///< C
    /// D: the certificate's own tau_D at the effective tolerance, never widened toward the SQP
    /// tolerance -- a sign failing the certificate is refused (R1).
    double sign = 0.0;
};

/// @brief The bounds for a driver whose QP engine is configured with @p qp and whose own
///        tolerances are @p sqp_feasibility_tol (rows) and @p sqp_optimality_tol (stationarity,
///        complementarity): max(tau_X, kInexactAcceptanceFraction x the SQP tolerance), tau_X
///        read at effective_qp_tolerances; the sign bound is tau_D alone.
QpInexactBounds qp_inexact_bounds(const QpOptions &qp, double sqp_feasibility_tol,
                                  double sqp_optimality_tol) noexcept;

/// The driver's verdict on one kInexact answer.
enum class QpInexactVerdict {
    kAccepted,         ///< an ordinary step
    kRefusedSign,      ///< the sign conjunct failed (first or not): never accepted
    kRefusedReading,   ///< a first-order reading past its bound (NaN included), or a reason
                       ///< that is not an inexact one
    kRefusedCurvature, ///< second order unverified and x'Hx < 0 (or NaN) along the answer
};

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

/// @brief Folds a restoration sub-solve's qp_inexact_* decisions into the parent's total.
void fold_qp_inexact_counters(SqpCounters &total, const SqpCounters &phase) noexcept;

} // namespace hven::detail

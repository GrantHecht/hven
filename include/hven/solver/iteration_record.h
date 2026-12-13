// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

#pragma once

// iteration_record.h -- the iteration shape both engines share: the stable engine blocks
// (IpmIterationInfo, SqpIterationInfo) that the callback's IterationEvent, IterationSnapshot and
// the history/trace row IterationRecord all carry, and the row's unstable diagnostics blocks
// (docs/trace-schema-v1.md, `iter`). A row is the STATE at its point plus the STEP that REACHED
// it (IPOPT's and SNOPT's iteration-log convention); a phase's first row has no step, so its step
// members are `std::nullopt`, as is any field the emitting site did not measure.

#include <limits>
#include <optional>

#include <hven/core/solver_status.h>
#include <hven/core/types.h>
#include <hven/qp/qp_types.h>
#include <hven/solver/step_verdict.h>

namespace hven {

/// @brief Which tier produced the step leaving the row's point.
enum class QpTraceMode { kIpqp, kWalk, kSsn };

/// @brief How an elastic ladder was entered.
enum class SqpElasticEntry {
    kVerifiedInfeasible,    ///< The main QP was verified infeasible in box and trust region.
    kWorkingSetTermination, ///< The main QP's working set ended numerically at a violated iterate.
    kRefusedCertificate,    ///< The main QP's infeasibility certificate was refused.
    kIpqpFallback,          ///< The certified fallback's rung A (kIpqp escape).
};

/// @brief One elastic ladder's outcome, beside (never in place of) the main QP's status.
struct SqpElasticLadderRow {
    SqpElasticEntry entry = SqpElasticEntry::kVerifiedInfeasible;
    /// The main QP's status, before the ladder; under kIpqpFallback the interior-point tier's
    /// status at its escape.
    QpStatus main_status = QpStatus::kOptimal;
    QpStatus rung_status = QpStatus::kOptimal; ///< The final rung's status.
    double rho = 0.0;                          ///< The final rung's penalty.
    Index rungs = 0;                           ///< Rungs climbed above the first.
    bool closed = false;
    bool reduced = false;
    bool promises_f = false;
    double slack_l1 = 0.0; ///< l1 of the final rung's violations; 0 unless it is kOptimal.
    bool exhausted = false;
    /// The first rung's penalty of the surviving ladder, as the placement rule resolved it (`rho`
    /// is the final rung's); after a certified fallback's floor retry, the floor. Report-only.
    double rho_0 = 0.0;
    /// The ladder's own work -- QP minor iterations and factorizations summed over every rung it
    /// solved (a certified fallback's floor retry included). The row's `qp_minor_iterations` /
    /// `qp_factorizations` are those of the rung that supplied the step only.
    Index minor_iterations = 0;
    Index factorizations = 0;
};

enum class IterationTier { kBarrier, kIpqp, kSsn, kWalk, kElastic, kRestoration };

// ---------------------------------------------------------------------------
// THE ENGINE BLOCKS (one shape for both engines). The `Info` structs are the STABLE block: the
// same type is carried by an IterationEvent (the callback), an IterationSnapshot, and an
// IterationRecord (`history` and the trace `iter` row). The `Diagnostics` structs are UNSTABLE:
// their members may change in any minor release (never in a patch), always together with the
// trace's `iter.diagnostics` object. A member that was not measured is `std::nullopt`, never a
// sentinel.
// ---------------------------------------------------------------------------

/// @brief Interior-point facts of one iterate (IterationEvent::ipm, IterationSnapshot::ipm,
///        IterationRecord::ipm), identical on every carrier: one builder fills them all.
///
/// `phase` and `mu` are STATE at the iterate. Every other member describes the step that REACHED
/// it (the previous iteration's factorization, line search and step) and is absent on a phase's
/// first iterate, where nothing was stepped yet.
struct IpmIterationInfo {
    /// Index into IpmResult::phases.
    Index phase = 0;
    /// Barrier parameter the iterate was evaluated under, on the caller's objective scale (the
    /// engine's value divided by the objective scale; diagnostics.ipm.mu_internal is the engine's).
    double mu = std::numeric_limits<double>::quiet_NaN();
    /// Primal step length actually taken by the step that reached the iterate: the line search's
    /// scale times the fraction-to-the-boundary length (diagnostics.ipm.alpha_scale and
    /// alpha_primal_boundary). Present iff a line-searched step reached the iterate.
    std::optional<double> alpha_primal;
    /// Dual step length actually taken, with `alpha_primal`'s presence.
    std::optional<double> alpha_dual;
    /// The last primal inertia-correction delta of that step's factorization; 0 if none.
    std::optional<double> regularization_primal;
    /// The dual (constraint-row) shift of that step's factorization, on either inertia path (the
    /// proximal delta_c, or the classic ladder's shift when it engaged); 0 if none was applied.
    std::optional<double> regularization_dual;
    /// Inertia-correction attempts of that step's factorization. Absent also when no ladder ran
    /// (the Newton direction came back non-finite).
    std::optional<Index> inertia_corrections;
    /// Line-search trials of that step; with `alpha_primal`'s presence.
    std::optional<Index> line_search_trials;
};

/// @brief SQP facts of one major (IterationEvent::sqp, IterationRecord::sqp). They describe the
///        subproblem solved AT the major's point (the event fires once it is solved), as
///        `step_norm` does on this engine, so the event and the record carry identical values.
///        (The step-FROM timing is this engine's until it adopts the record's step-that-reached
///        convention; docs/trace-schema-v1.md identity 5.)
struct SqpIterationInfo {
    /// 0 in the caller's solve, 1 inside a restoration sub-solve.
    Index depth = 0;
    /// The l-infinity trust-region radius the subproblem was solved at.
    double trust_radius = std::numeric_limits<double>::quiet_NaN();
    /// h(x), the funnel's l1 constraint violation at the point.
    double violation_l1 = std::numeric_limits<double>::quiet_NaN();
    /// The subproblem's dual regularization. Present iff `qp_solved`.
    std::optional<double> regularization_dual;
    /// False on a row whose subproblem was not solved (the last row a solve stopped AT, or a
    /// rollback row); `regularization_dual`, `qp_status`, `qp_minor_iterations` and `verdict` are
    /// then absent.
    bool qp_solved = false;
    /// The subproblem's EFFECTIVE status: a QP answer that ended QpStatus::kInexact has already
    /// been decided by the SQP engine and reads kOptimal (accepted) or kNumericalError (refused);
    /// `qp_inexact_reason` and `qp_inexact_disposition` then say so. Present iff `qp_solved`.
    std::optional<QpStatus> qp_status;
    /// Why this row's QP answer ended QpStatus::kInexact; present iff it did (raw status), absent
    /// otherwise, always together with `qp_inexact_disposition`. See docs/qp-subproblems.md.
    std::optional<QpInexactReason> qp_inexact_reason;
    /// What the SQP engine did with that kInexact answer; present iff `qp_inexact_reason` is.
    /// kAccepted implies `qp_status` kOptimal; any refusal implies kNumericalError.
    std::optional<QpInexactDisposition> qp_inexact_disposition;
    /// Minor iterations of the QP solve that supplied the row's step. Present iff `qp_solved`.
    std::optional<Index> qp_minor_iterations;
    /// Active rows plus active lower and upper bound sides.
    Index active_set_size = 0;
    /// The step test's verdict on the row's step. Present iff `qp_solved`.
    std::optional<StepVerdict> verdict;
    /// An elastic solve supplied this major.
    bool elastic = false;
    /// The trust RADIUS limited the step (a variable held by the radius's own pin). A
    /// `caller_step_limit` pin is `step_limit_binding`, not this; radius OR cap is
    /// `trust_region_binding || step_limit_binding`.
    bool trust_region_binding = false;
    /// A `caller_step_limit` pin limited the step.
    bool step_limit_binding = false;
};

/// @brief The interior-point diagnostics of an iteration row. UNSTABLE (see above); carried
///        only by IterationRecord. Step members describe the step that REACHED the row's point
///        (absent on a phase's first row); the rest is state at the point.
struct IpmIterationDiagnostics {
    /// The engine's barrier parameter at the point (`ipm.mu` times the objective scale).
    double mu_internal = std::numeric_limits<double>::quiet_NaN();
    /// The line search's scale of the step (alpha_primal = alpha_scale * alpha_primal_boundary).
    std::optional<double> alpha_scale;
    /// The fraction-to-the-boundary maxima of the step's direction, before the line search.
    std::optional<double> alpha_primal_boundary;
    std::optional<double> alpha_dual_boundary;
    /// The accumulated primal inertia-correction delta (`regularization_primal` is the last).
    std::optional<double> regularization_primal_total;
    /// The proximal primal shift (IpmInertiaMode::kProximalRegularization only).
    std::optional<double> proximal_primal;
    /// Perturbed pivots of the step's factorization, where the backend reports them.
    std::optional<Index> perturbed_pivots;
    /// The barrier objective AT the point, evaluated under the barrier parameter of the step
    /// taken FROM it (the NEXT row's `ipm.mu`, not this row's): the merit reference that step's
    /// line search used. Present only on a row a line-searched step left.
    std::optional<double> barrier_objective_next_mu;
    double feasibility_eq = 0.0;
    double feasibility_ineq = 0.0;
    /// The merit value at the trial the step's line search last tested -- the point itself when
    /// the step was accepted -- under `merit_penalty_1` / `merit_penalty_2`, that test's
    /// penalties.
    std::optional<double> merit;
    std::optional<double> merit_penalty_1;
    std::optional<double> merit_penalty_2;
    /// Largest multiplier magnitudes, caller units.
    double max_multiplier_eq = 0.0;
    double max_multiplier_ineq = 0.0;
    std::optional<Index> first_rejected_trial;
    std::optional<double> theta_first_rejected;
    /// Trial evaluations that threw during the step's acceptance attempts.
    std::optional<Index> eval_exceptions;
};

/// @brief The SQP diagnostics of an iteration row. UNSTABLE (see above); carried only by
///        IterationRecord. REPORT-ONLY: no decision reads any of it.
struct SqpIterationDiagnostics {
    /// Which QP tier produced the step leaving the row's point.
    QpTraceMode mode = QpTraceMode::kWalk;
    /// Factorizations of the QP solve that supplied the row's step. Present iff `qp_solved`.
    std::optional<Index> qp_factorizations;
    bool elastic_clamped = false;
    bool restoration_seed_used = false;
    std::optional<double> ipqp_least_infeasible_primal;
    std::optional<bool> ipqp_farkas_corroborated;
    Index active_set_delta = 0;
    Index weak_active_rows = 0;
    Index near_active_rows = 0;
    Index active_rows = 0;
    Index active_lower_sides = 0;
    Index active_upper_sides = 0;
    /// GL-0: predicted_decrease / (delta * h^2) at the iterate, KLV Eq. (10); >= 1 selects an
    /// f-type trial. Present only when the row's QP status is kOptimal (the point the strategy was
    /// shown); nullopt otherwise, so a judged qp_failure_step row is null.
    std::optional<double> switching_ratio;
    /// The elastic ladder's outcome; present on a row whose major ran one.
    std::optional<SqpElasticLadderRow> ladder;
    /// The model's predicted objective decrease for the QP step, the number the switching test
    /// and the radius-growth test read (caller objective scale). Present where `switching_ratio`
    /// is (the row's QP solved to kOptimal).
    std::optional<double> predicted_decrease;
    /// Objective and l1 constraint violation at the trial point x + p (caller scale); present
    /// where `predicted_decrease` is.
    std::optional<double> f_trial;
    std::optional<double> h_trial;
    /// The same two at the second-order-correction point; present only when a SOC re-solve
    /// solved and its point was evaluated.
    std::optional<double> soc_f;
    std::optional<double> soc_h;
    /// The l1 violation of the QP's own linearized rows at the step p, in `h_trial`'s units; null
    /// when the QP's rows are not the model's rows (equality-basis reduction) or p is not finite.
    std::optional<double> h_lin;
    /// QP minor iterations and factorizations charged since the previous row, EXCLUDING a
    /// restoration phase's folded work: the main QP, any cap retry, every ladder rung and the SOC
    /// re-solve of this row.
    Index qp_minor_iterations_total = 0;
    Index qp_factorizations_total = 0;
    /// The change in the solve's running `factorizations` since the previous row of this solve
    /// (the record's `factorizations` is the running total).
    Index factorizations_delta = 0;
    /// Seconds since this solve's entry on a monotonic clock; informational, never asserted. A
    /// depth-1 row counts from the nested solve's own entry.
    double elapsed_seconds = 0.0;
};

/// @brief The unstable diagnostics member of an iteration row: exactly the engine's block is
///        engaged, the same one as the record's `ipm` / `sqp`.
struct IterationDiagnostics {
    std::optional<IpmIterationDiagnostics> ipm;
    std::optional<SqpIterationDiagnostics> sqp;
};

/// @brief One iteration row: the shared core, exactly one stable engine block, and the matching
///        unstable diagnostics block.
struct IterationRecord {
    Index iteration = 0;
    bool recovering = false;
    IterationTier tier = IterationTier::kBarrier;
    std::optional<double> f;
    std::optional<double> f_recovery;
    /// The three measures in the CALLER's units (the objective scale and, on an SQP solve,
    /// the row/column scaling mapped back; under column scaling each variable's residual
    /// is divided by its own column factor). Schema keys `stationarity_caller`,
    /// `feasibility_caller`, `complementarity_caller`.
    double stationarity_caller = 0.0;
    double feasibility_caller = 0.0;
    double complementarity_caller = 0.0;
    /// The three measures EXACTLY AS THE CONVERGENCE TEST COMPARES THEM with
    /// `optimality_tol` / `feasibility_tol` (the scaled problem's units; equal to the caller
    /// values on an unscaled solve). The console columns `stat feas comp` and the schema
    /// keys `stationarity`, `feasibility`, `complementarity` print these.
    double stationarity = 0.0;
    double feasibility = 0.0;
    double complementarity = 0.0;
    /// STEP members: the step that REACHED this point; all absent on a phase's first row.
    /// `step_norm` is the inf-norm of that step's primal displacement over x (slacks excluded),
    /// ||x_k - x_{k-1}||_inf up to rounding, present iff a line-searched step reached the point.
    /// (IPOPT's `||d||` is the unscaled direction including slacks: a declared departure.)
    std::optional<double> step_norm;
    /// The step's line search accepted a trial.
    std::optional<bool> accepted;
    /// A second-order correction supplied the step.
    std::optional<bool> soc;
    /// INTERIOR-POINT: the watchdog armed during the step. SQP: the watchdog restored its
    /// snapshot AT this point (state; never shifts).
    std::optional<bool> watchdog;
    /// STATE (never shifts): the attempt ending at this record was undone. INTERIOR-POINT: set
    /// on the row AT the restored point. SQP: set on the row at the abandoned non-finite point.
    bool rolled_back = false;
    /// The solve's running KKT factorization count when the point was reached.
    Index factorizations = 0;
    /// The stable engine block: exactly one is engaged. The same types IterationEvent carries.
    std::optional<IpmIterationInfo> ipm;
    std::optional<SqpIterationInfo> sqp;
    /// The unstable engine block (see IpmIterationDiagnostics / SqpIterationDiagnostics).
    IterationDiagnostics diagnostics;
};

} // namespace hven

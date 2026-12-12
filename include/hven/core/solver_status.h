// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

#pragma once

// The solve-outcome vocabulary: QpStatus, the verdict on ONE QP subproblem, and
// SolveStatus, the verdict on a WHOLE solve on EITHER engine -- with the stop
// reason both engines record beside it, the display-string helpers and the
// reporting order.
//
// SolveStatus lives here, at the bottom tier, and not in solver/: core/
// ledger.h reports a status, and a core header may depend on no tier above it
// (pinned by CoreLayering). resolve_ipm_phase_status(), a statement about one
// engine's exits rather than about the vocabulary, is in
// detail/ipm/ipm_phase_status.h.

#include <type_traits>

namespace hven {

/// @brief The verdict on ONE QP subproblem solve.
///
/// kOptimal: the answer passed the walk's terminal certificate (primal and dual feasibility,
/// stationarity, complementarity, and a trusted second-order verdict on a nonconvex Hessian).
/// kInexact: the solver stopped at its own answer -- finite, in the box, stationary on its final
/// face, with that face's multipliers, which are kept -- but the certificate still fails after the
/// solver's bounded repairs; the failing reason and readings are on QpSolution::certificate (a
/// detail type for now). A caller decides whether such an answer is good enough for its purpose;
/// it is never reported as kOptimal. kNumericalError: no usable answer (multipliers cleared).
enum class QpStatus {
    kOptimal = 0,
    kIterationLimit = 1,
    kInfeasible = 2,
    kNumericalError = 3,
    kInexact = 4,
};

/// @brief The verdict on a whole solve, reported by both engines.
///
/// Reachability differs per engine: the interior-point engine reports kInfeasible only,
/// uncertified, when feasibility restoration ends at a locally infeasible point
/// (StopReason::kRestorationLocallyInfeasible), and the SQP engine never reports
/// kDiverging. The SQP reaches kAcceptable only by labelling a failure exit -- a
/// subproblem or restoration exit that would otherwise be kNumericalError or
/// kStalled -- whose returned point passes SqpOptions::termination's acceptable
/// tier (stop reason kNone; the exit it came from is named in the message), and
/// kStalled only through StopReason::kSubproblemIterationLimit, kTrustRegionFloor and
/// kRestorationWorkLimit. Both report
/// kInterrupted -- what a per-iteration callback returning CallbackAction::kStop gets, at the point
/// the engine was standing on
/// -- and both report kWorkLimit and kTimeLimit.
///
/// kInfeasible has two shapes on the SQP engine, told apart by
/// SolveResult::infeasibility_certified:
/// - Certified (stop reason kNone): the restoration phase reached a stationary point of
///   the infeasibility measure h at which h is still above feasibility_tol (the
///   Byrd-Curtis-Nocedal rapid-detection conclusion), and the point was not refuted by
///   the second-order check. No first-order direction reduces the constraint violation
///   from `x`. SolveResult::infeasibility_second_order says how much more is known:
///   kPassed (the second-order necessary condition holds on the critical cone to the stated
///   tolerance: under exact second derivatives found by an exhaustive search, or -- in either
///   mode -- vacuously, because the critical cone is {0}, a first-order fact) or kLimited (the
///   check could not decide, or ran under differenced second derivatives on a cone of
///   dimension > 0 and found nothing; a first-order certificate, as other solvers report).
/// - Not certified: the sub-solve converged with h above feasibility_tol but the
///   certificate gate refused it (restoration_proximity > 0, stop reason kNone), the QP
///   subproblem was infeasible (kSubproblemFailure), or the second-order check found a
///   lower-violation point (exact second derivatives: a proved local decrease of h;
///   differenced: a strictly lower point within the local radius at three shrinking scales)
///   and no escape to it was taken (kRestorationSecondOrderRefuted). No claim is made about
///   the model.
/// An unserviceable restoration request (nested, or refused by the entry rule)
/// is kNumericalError (kAcceptable at an acceptable point), never kInfeasible.
///
/// A solve that exhausts its major-iteration cap reports kIterationLimit;
/// SolveResult::returned_best_iterate says whether the point returned is the
/// best iterate (CommonOptions::return_best) rather than the last one reached.
///
/// A non-finite evaluation the solve cannot recover from is kNumericalError. The
/// engine with CommonOptions::return_best == kOnAnyNonOptimal returns its best
/// iterate in full on that exit (returned_best_iterate set) when it recorded
/// one, and otherwise the failed point with its multipliers cleared
/// (returned_best_iterate false).
enum class SolveStatus {
    kOptimal = 0,
    kAcceptable = 1,
    kIterationLimit = 2,
    kInfeasible = 3,
    kStalled = 4,
    kDiverging = 5,
    kNumericalError = 6,
    // 7 is retired; the remaining values keep their numbers.
    kInterrupted = 8,
    /// A deterministic work ceiling was reached: `CommonOptions::max_factorizations`
    /// on either engine, or the SQP engine's `SolveBudget::max_minor_iterations`. Read at
    /// iteration boundaries; the point returned is the iterate the solve stood on.
    kWorkLimit = 9,
    /// `CommonOptions::time_limit_seconds` was reached. Wall-clock, therefore NOT
    /// reproducible: the same solve can stop at a different iteration on another
    /// run. Read at iteration boundaries, like kWorkLimit.
    kTimeLimit = 10,
};

/// @brief A restoration SUB-SOLVE's own terminal status AS A COUNTER, with an
///        explicit "never ran" zero.
///
/// SolveStatus's ten values plus kNotRun, which is the DEFAULT and the whole
/// reason this enum exists. `SqpCounters::restoration_sub_status` is a field on
/// a record that most solves never write; a bare SolveStatus defaulting to the
/// enum's zero, `kOptimal`, would PRINT `optimal` on a never-restored solve's
/// trace -- a legal success value doing duty as an absence, so a reader who
/// takes this key without `restoration_entries` would read "the feasibility
/// sub-solve converged" off a solve that never ran one. Here the zero says so
/// itself.
///
/// THE OTHER ELEVEN ARE SolveStatus's, ONE FOR ONE, under the same names and the
/// same spellings (`to_string` below is `to_string(SolveStatus)`'s alphabet
/// plus `not_run`), and `to_restoration_sub_status` is the TOTAL map from the
/// one enum to the other. It is total -- every SolveStatus has an image here --
/// rather than carrying only the five a feasibility sub-solve can actually
/// return, because a partial map would need a default arm or an invented
/// image for the ones it omitted, and both are how a silent mistranslation
/// gets in. WHICH ARE REACHABLE is stated where it belongs, on the
/// counter's own note in `core/solver_counters.h`: kOptimal, kInfeasible,
/// kIterationLimit, kInterrupted and kNumericalError, plus kWorkLimit and kTimeLimit
/// when a limit is set. The remaining four are here for
/// the map's totality and have never been observed on this field.
enum class RestorationSubStatus : std::underlying_type_t<SolveStatus> {
    /// NO restoration sub-solve was measured on this solve. The default, and
    /// the only value that is not a reading. Equivalent to
    /// `restoration_entries == 0`, which stays the record-wide absence reading
    /// for the four `double` absolutes beside it -- they have no spare value to
    /// spend on a sentinel and this enum does.
    kNotRun = 0,
    kOptimal = 1,
    kAcceptable = 2,
    kIterationLimit = 3,
    kInfeasible = 4,
    kStalled = 5,
    kDiverging = 6,
    kNumericalError = 7,
    // 8 is retired; the remaining values keep their numbers.
    kInterrupted = 9,
    kWorkLimit = 10,
    kTimeLimit = 11,
};

/// @brief Why a solve ended, beside its SolveStatus -- one vocabulary for both
///        engines, read from `SolveResult::stop_reason` (and per phase from
///        `IpmPhaseReport::stop_reason`).
///
/// kNone means the status names the cause on its own: kOptimal, kAcceptable,
/// kIterationLimit, kWorkLimit, kTimeLimit and a certified kInfeasible (and, on the SQP,
/// the uncertified kInfeasible of a refused certificate gate at restoration_proximity > 0). Every
/// other value names which of the engine's exits produced the status beside it.
/// As with SolveStatus, each engine reaches a subset; the engines column below
/// says which.
enum class StopReason {
    /// The status names the cause. Both engines.
    kNone = 0,
    /// The per-iteration callback returned CallbackAction::kStop (on the SQP, at
    /// the top level or inside a restoration sub-solve). Verdict kInterrupted. A
    /// CALLER'S DECISION, not a verdict about the problem: a converged or
    /// acceptable verdict reached at the same point outranks it. Both engines.
    kCallbackStop = 1,
    /// The `SolveBudget::stop` token's source requested the stop, and the solve
    /// honoured it at an iteration boundary. Verdict kInterrupted; a converged or
    /// acceptable verdict reached at the same point outranks it. Both engines.
    kStopRequested = 2,
    /// An exception escaped the solve (a user callback's own, or one raised
    /// inside hven). Verdict kInterrupted; the partial result is the solver's
    /// `last_result()`. Both engines.
    kException = 3,
    /// The model returned a non-finite value (objective, gradient, constraint or
    /// derivative entry) at the solve's start point. Verdict kNumericalError,
    /// reached before anything is factorized. The returned point is the start
    /// point, its multipliers cleared. Both engines.
    kNonFiniteStart = 4,
    /// The model returned a non-finite value, or threw EvaluationError, at an
    /// iterate a step had reached, and the step could not be rolled back.
    /// Verdict kNumericalError. The returned point is that iterate -- the one
    /// whose evaluation failed -- with its multipliers cleared; the residual
    /// fields report what its evaluation measured, NaN where it measured
    /// nothing. Both engines.
    kNonFiniteIterate = 5,
    /// Every trial evaluation of an iteration failed (EvaluationError or a
    /// non-finite value), the iterate was not acceptable and feasibility
    /// restoration could not take over. Verdict kNumericalError. Interior-point.
    kEvaluationFailure = 6,
    /// A stage of the interior-point iteration stopped making progress. Verdict
    /// kStalled. Interior-point.
    kStageStalled = 7,
    /// Feasibility restoration converged to a point that is still infeasible.
    /// Verdict kInfeasible, uncertified (`infeasibility_certified` false). Interior-point.
    kRestorationLocallyInfeasible = 8,
    /// The QP subproblem failed (`QpStatus::kNumericalError`) and its retry budget
    /// was spent. Verdict kNumericalError (kAcceptable at an acceptable point), or
    /// kInfeasible (uncertified) for an infeasible subproblem. A QP stopped by its
    /// minor-iteration cap is kSubproblemIterationLimit instead. SQP.
    kSubproblemFailure = 9,
    /// The equality constraints were judged inconsistent (the equality-basis
    /// exit). Verdict kInfeasible, uncertified. RETIRED: no engine produces it since
    /// the equality basis's two-iterate evidence hands every row back to the QPs
    /// instead of ending the solve (ainf-fix); kept so the value and name stay stable.
    kInconsistentEqualities = 10,
    /// Feasibility restoration was requested and could not be serviced: the
    /// request came from inside a restoration sub-solve, or the per-solve entry
    /// cap was spent. Verdict kNumericalError (kAcceptable at an acceptable point). SQP.
    kRestorationRefused = 11,
    /// Restoration ended at a point where the model is not finite. Verdict
    /// kNumericalError. SQP.
    kRestorationNonFinite = 12,
    /// The restoration sub-solve converged without a claim: the point is
    /// neither feasible enough to resume from nor infeasible enough to certify.
    /// Verdict kNumericalError (kAcceptable at an acceptable point). SQP.
    kRestorationNoClaim = 13,
    /// The restoration sub-solve itself ended kNumericalError. Verdict
    /// kNumericalError (kAcceptable at an acceptable point). SQP.
    kRestorationFailed = 14,
    /// The last QP subproblem ended at its minor-iteration cap
    /// (`QpStatus::kIterationLimit`) and its retry budget was spent: the solve could
    /// not make progress, but nothing failed arithmetically. Verdict kStalled
    /// (kAcceptable at an acceptable point). SQP.
    kSubproblemIterationLimit = 15,
    /// The trust-region radius reached its floor at a feasible point whose rejected step
    /// promised less than the objective's rounding floor: restoration there would be a no-op.
    /// Verdict kStalled (kAcceptable at an acceptable point). SQP.
    kTrustRegionFloor = 16,
    /// The restoration phase stalled: its best violation did not fall by 10% over its stall
    /// window (SqpAdvancedOptions::restoration_stall_factorizations) and it handed back a point the
    /// resume
    /// gates refused. Verdict kStalled (kAcceptable at an acceptable point). SQP.
    kRestorationWorkLimit = 17,
    /// The restoration phase converged to a first-order stationary point of the
    /// infeasibility measure, and the second-order check found a point of lower violation that
    /// no escape went to: the restoration entry's escape budget
    /// (SqpAdvancedOptions::max_restoration_escapes) or the iteration budget was spent, or the
    /// lower point could not be evaluated (the message says which). What was verified depends on
    /// the second derivatives: EXACT -- the violation's composite second directional derivative
    /// along a critical direction is negative, which proves the point is NOT a local minimizer
    /// of the violation; DIFFERENCED (quasi-Newton) -- a strictly lower-violation point exists
    /// within the local radius of the point, confirmed at three shrinking scales, and nothing
    /// more. Verdict kInfeasible, uncertified. SQP.
    kRestorationSecondOrderRefuted = 18,
    /// A column-scaled solve converged in its scaled units, the caller-unit stationarity
    /// guard refused the point (a component above `optimality_tol` both absolutely and
    /// relative to its own terms), a least-squares re-estimate of the prices did not
    /// resolve it, and kRefusalStallWindow consecutive refused majors each left x unchanged to
    /// rounding level (componentwise |dx_j| <= 10 eps max(1, |x_j|), the engine's variables)
    /// without reducing the guard's measure by 10%: the iteration has stopped and what is
    /// left is below its resolution. A moving iterate, or the entry of an elastic/restoration
    /// phase, restarts the window.
    /// Verdict kStalled (kAcceptable when every caller-unit component passes the guard at
    /// `acceptable_stationarity_tol` and the point passes the rest of the acceptable
    /// tier). SQP.
    kCallerStationarityStalled = 19,
};

/// @brief What the SQP restoration certificate's second-order check established behind a
///        kInfeasible verdict (SolveResult::infeasibility_second_order).
enum class SecondOrderCheckState {
    /// No second-order check stands behind the verdict: not kInfeasible, the interior-point
    /// engine, or a certificate gate that refused before the check could run. The default.
    kNotRun = 0,
    /// The single-multiplier second-order necessary condition holds on the critical cone TO
    /// THE STATED TOLERANCE, found by an exhaustive search under EXACT second derivatives --
    /// n <= 105: every face fully eigen-decomposed, no reduced eigenvalue below
    /// -max(64 n eps ||H||_F, ||H - H'||_F) (the eigen-solver's backward error); n > 105: a
    /// clean inertia read on the cone's span, no reduced eigenvalue below -1e-6 max|H_ij| (a
    /// shifted tolerance: negative curvature inside the shift is not seen). It implies the
    /// necessary condition taken over the whole multiplier set, to that tolerance. In EITHER
    /// mode, exact or differenced (quasi-Newton), a critical cone of dimension 0 passes: that
    /// is a first-order fact (the exact Jacobian and the multipliers; no second derivative
    /// enters) and the condition holds vacuously. Differenced mode never passes otherwise.
    kPassed = 1,
    /// The check could neither prove the condition nor find a lower point: an enumeration or
    /// evaluation bound, negative curvature without a confirmed decrease, differenced second
    /// derivatives on a cone of dimension > 0 (whose search finding nothing proves nothing),
    /// unclean numerics, or a stop (a stop token or a callback's stop, alike), deadline or
    /// exhausted factorization budget already in force when it started (it then does no
    /// work). The certificate is first-order only.
    kLimited = 2,
    /// The check found a lower-violation point no escape went to
    /// (StopReason::kRestorationSecondOrderRefuted, uncertified). Exact second derivatives: a
    /// proof that the point is not a local minimizer of the violation; differenced: a strictly
    /// lower-violation point within the local radius, confirmed at three shrinking scales.
    kRefuted = 3,
};

/// @brief The kind of a trace/console `message` (both engines).
///
/// Severity is carried beside the kind (`MessageSeverity`). Payload slots are
/// per kind and the unused ones are absences, not zeros; the table is
/// `docs/trace-schema-v1.md` section "message".
enum class MessageKind {
    /// The process-global solver initialization ran and took `a` MILLISECONDS
    /// (console only: the wire carries no `a`). At most once per process.
    kSolverInitialized = 0,
    /// The KKT factorization's inertia read does not account for the whole matrix.
    kRankDeficiency = 1,
    /// A factorization reported a HARD error; `k` is the backend's info code.
    kFactorizationHardError = 2,
    /// The inertia ladder exhausted its attempts: `k` attempts, observed `p`/`n`/`z`,
    /// expected `expected_p`/`expected_n`.
    kInertiaExhausted = 3,
    /// The feasibility phase stalled with its restoration budget exhausted: `a` is
    /// the infeasibility now, `b` at the last restoration entry.
    kFeasibilityStall = 4,
    /// A phase reached kDiverging or worse; the remaining phases are skipped.
    kPhaseDiverged = 5,
    /// A callback stop was honoured between phases; the remaining phases are skipped.
    kInterruptSkippingPhases = 6,
    /// A token stop was honoured between phases; the remaining phases are skipped.
    kStopRequestedSkippingPhases = 7,
    /// A restoration began: `a` is the violation at entry, `iter` the requesting row.
    kRestorationEntered = 8,
    /// A restoration ended: `s` resumed|locally_infeasible|failed|non_finite|interrupted,
    /// `a` the violation at exit, `b` the threshold judged against.
    kRestorationExited = 9,
    /// (SQP) A restoration was refused: `s` nested|entry_rule|budget.
    kRestorationRefused = 10,
    /// (SQP) A subproblem failed: `s` iteration_limit|numerical_error|non_finite, `k` in a row.
    kSubproblemFailure = 11,
    /// (SQP) The elastic ladder was exhausted; `k` rungs climbed.
    kElasticExhausted = 12,
    /// (SQP) Two-iterate evidence of an inconsistent redundant equality row: every row
    /// is handed back to the QPs (a notice; the solve continues).
    kInconsistentEqualities = 13,
    /// (SQP) The start point was clamped into the box; `k` clamps.
    kStartPointClamped = 14,
    /// (SQP) Convergence on the scaled residual was refused; `iter` the row.
    kScaledConvergenceRefused = 15,
    /// A stop was honoured at an iteration: `s` callback|token, `iter` the row.
    kStopAtIteration = 16,
    /// (SQP) The restoration certificate's second-order check ran at a would-be certificate of
    /// infeasibility: `s` passed|limited|stopped|escaped|refuted, `a` the violation h at the
    /// point, `b` h at the lower point found (escaped|refuted), `k` the dimension of the
    /// critical cone's span. escaped|refuted mean what the mode verified (SecondOrderCheckState::
    /// kRefuted): under differenced second derivatives only that a strictly lower-violation
    /// point exists within the local radius. A notice unless escaped|refuted.
    kRestorationSecondOrder = 17,
};

/// @brief The last non-Success factorization status the interior-point engine
///        observed during one solve (schema `ipm.phase.exit`'s `last_kkt_info`).
///
/// A NAMED VOCABULARY, NOT THE BACKEND'S RAW INTEGER: the value
/// the engine records is an `Eigen::ComputationInfo`, and writing that integer
/// onto the trace would make `ipm.phase.exit` the schema's only raw-integer
/// enum. The mapping is the identity on the four names; `kNoConvergence` has
/// never been observed from either backend and is here for completeness rather
/// than from a reading.
enum class IpmKktFactorStatus {
    kSuccess = 0,
    kNumericalIssue = 1,
    kNoConvergence = 2,
    kInvalidInput = 3,
};

/// @brief Maps a status to its lower-case display name.
/// @param status The status.
/// @return A static string, never null.
/// @throws std::invalid_argument if @p status is not one of the ten.
const char *to_string(SolveStatus status);

/// @brief Maps a restoration sub-status to its lower-case snake name.
/// @param status The sub-status.
/// @return A static string, never null. `not_run` for @c kNotRun; otherwise
///         EXACTLY what to_string(SolveStatus) spells for the same name.
/// @throws std::invalid_argument if @p status is not one of the eleven.
const char *to_string(RestorationSubStatus status);

/// @brief The TOTAL map from a sub-solve's status to the counter's vocabulary.
///
/// Every SolveStatus has an image; kNotRun is the one value this map never
/// produces, because it means "no sub-solve ran" and the caller of this
/// function is holding one that did.
///
/// @param status The status the restoration sub-solve returned.
/// @return Its counterpart, name for name.
/// @throws std::invalid_argument if @p status is not one of the ten.
RestorationSubStatus to_restoration_sub_status(SolveStatus status);

/// @brief Maps a message kind to its lower-case snake name.
/// @param kind The kind.
/// @return A static string, never null.
/// @throws std::invalid_argument if @p kind is not one of the eighteen.
const char *to_string(MessageKind kind);

/// @brief Maps a factorization status to its lower-case snake name.
/// @param status The status.
/// @return A static string, never null.
/// @throws std::invalid_argument if @p status is not one of the four.
const char *to_string(IpmKktFactorStatus status);

/// @brief Maps a stop reason to its lower-case snake name (the trace's
///        `stop_reason` spelling).
/// @param reason The stop reason.
/// @return A static string, never null.
/// @throws std::invalid_argument if @p reason is not one of the nineteen.
const char *to_string(StopReason reason);

/// @brief Maps a second-order check state to its lower-case snake name (`not_run`,
///        `passed`, `limited`, `refuted`).
/// @throws std::invalid_argument if @p state is not one of the four.
const char *to_string(SecondOrderCheckState state);

/// @brief The reporting order over all ten statuses, weakest verdict first.
///
/// kOptimal < kAcceptable < kInterrupted < kIterationLimit < kWorkLimit < kTimeLimit <
/// kStalled < kInfeasible < kDiverging < kNumericalError. A
/// reporting order only.
///
/// @param status The status.
/// @return Its rank, 0 through 9; distinct for every status.
/// @throws std::invalid_argument if @p status is not one of the ten.
int severity(SolveStatus status);

} // namespace hven

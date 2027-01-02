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

/// @brief The verdict on ONE QP subproblem solve. See docs/qp-subproblems.md.
///
/// kOptimal: what it certifies depends on the QP engine that produced the answer (see
/// docs/qp-subproblems.md). From the active-set walk, including the walk's face refinement of an
/// SSN or IPQP answer, it is a checked first-order claim (except an accepted kInexact
/// answer, below): the answer passed the walk's optimality test, the terminal
/// certificate (primal and dual feasibility, stationarity, complementarity, and, on the
/// active-set walk, an agreeing inertia read when the Hessian is not known convex; see
/// QpSecondOrder). On an answer taken from the semismooth-Newton
/// engine without that refinement it means the engine ended kOptimal on its own exit test; on an
/// elastic rung solved by the interior-point engine (SqpElasticRungEngine::kTier) it means the SQP
/// engine's usable-step test accepted the exit, which admits a downgraded IPQP certificate and an
/// iteration-budget exit whose final inertia read was refused, with a downgraded certificate and
/// residuals that meet the target. Neither runs the terminal certificate.
/// kIterationLimit: from the active-set walk, the walk stopped without an answer -- its iteration
/// cap was reached, a stop was requested, its cycle-event budget was spent (it ends at its best
/// point), or, with qp.independent_working_set on (the default), its stagnation reading ended an
/// idle run, either with its drops spent or with nothing left to drop. On an elastic rung solved
/// by the interior-point engine (SqpElasticRungEngine::kTier) it is stamped on ANY exit the SQP
/// engine's usable-step test refuses, numerical, stall, indefinite and infeasibility-suspect
/// escapes included: there it does not mean the budget was spent.
/// kInfeasible: the solver found the subproblem's constraints inconsistent. From the active-set
/// walk (QpMode::kWalk) only on crossed bounds or a Farkas certificate verified in exact
/// arithmetic; from the semismooth-Newton kernel (QpMode::kSsn) it may be a suspected, uncertified
/// infeasibility. See docs/qp-subproblems.md.
/// kNumericalError: no usable answer; the multipliers are cleared.
/// kInexact: the QP solver stopped at its own answer (finite, inside the bounds, with
/// multipliers), but the answer fails the QP's optimality test after the solver's bounded repairs.
/// QpInexactReason says which condition failed first. Inside the SQP engine such an answer is
/// decided at once by the rule in docs/qp-subproblems.md: an accepted answer is used as an
/// ordinary step and reported with status kOptimal, a refused one is reported with status
/// kNumericalError. In both cases the iteration record also carries the reason and the decision
/// (`qp_inexact_reason`, `qp_inexact_disposition`).
enum class QpStatus {
    kOptimal = 0,
    kIterationLimit = 1,
    kInfeasible = 2,
    kNumericalError = 3,
    kInexact = 4,
};

/// @brief Why a QP subproblem solve ended QpStatus::kInexact: the first condition of the QP's
///        optimality test its answer fails, in the order the test reads them. See
///        docs/qp-subproblems.md.
///
/// Produced only beside a raw QpStatus::kInexact: on SolveRecord::inexact_reason (the QP
/// engine's own ledger record) and, inside the SQP engine, on SqpIterationInfo and the trace
/// row's `qp_inexact_reason`, where the effective status has already been decided (see
/// QpInexactDisposition). The answer's multipliers are kept on a kInexact exit; what a caller
/// should do depends on the reason, as each value states.
enum class QpInexactReason {
    /// A constraint row is violated past the QP's feasibility tolerance, but by less than the
    /// solver's structural margin: the point is a near-feasible answer of the subproblem. A
    /// caller that needs exact feasibility should not take the step as it is; the SQP engine
    /// accepts it only when the violation is within its acceptance bound.
    kRowFeasibility,
    /// A multiplier has the wrong sign past the QP's tolerance: the active set the answer stands
    /// on is not optimal. Its multipliers are not usable as an estimate; the SQP engine always
    /// refuses such an answer (QpInexactDisposition::kRefusedMultiplierSign).
    kMultiplierSign,
    /// The QP's stationarity residual exceeds its tolerance: the step is feasible and correctly
    /// signed, but not quite optimal for the subproblem. Usable as a step when the residual is
    /// small against the caller's own tolerance.
    kStationarity,
    /// The complementarity gap exceeds its tolerance: a multiplier prices a constraint the point
    /// does not sit on. Usable as a step when the gap is small against the caller's tolerance.
    kComplementarity,
    /// The answer passes every first-order condition, but the QP's Hessian is not known convex and
    /// the inertia read at the answer was not a clean agreement (perturbed pivots, unavailable
    /// evidence, or a count that does not sum), so nothing is known about its second order.
    /// Usable as a step when the curvature along it is not negative. A main subproblem or a
    /// second-order correction of the active-set kernel alone is not refused for that curvature;
    /// the walk and the elastic rungs are.
    kSecondOrderUnverified,
};

/// @brief What the SQP engine did with a QP answer that ended QpStatus::kInexact. See
///        docs/qp-subproblems.md, which states the acceptance rule in full.
///
/// Produced beside QpInexactReason on SqpIterationInfo and the trace row
/// (`qp_inexact_disposition`); both are present exactly when the row's QP answer was raw
/// kInexact. The row's `qp_status` is the effective status the decision produced. Nothing is
/// required of a caller; frequent refusals suggest tightening the QP tolerances or changing the
/// QP mode (docs/qp-subproblems.md).
enum class QpInexactDisposition {
    /// Used as an ordinary step, multipliers adopted; the effective status reads kOptimal.
    kAccepted,
    /// A multiplier's sign failed (or its reach into the problem's own stationarity exceeds the
    /// SQP's optimality tolerance); the effective status reads kNumericalError and the answer's
    /// multipliers are discarded.
    kRefusedMultiplierSign,
    /// A first-order residual (row or bound violation, stationarity, complementarity) was past the
    /// acceptance bound, or not a number; the effective status reads kNumericalError.
    kRefusedResidual,
    /// The second order is unverified and the curvature along the answer is negative (or not a
    /// number); the effective status reads kNumericalError.
    kRefusedCurvature,
};

/// @brief The verdict on a whole solve, reported by both engines.
///
/// Reachability differs per engine: the interior-point engine reports kInfeasible only,
/// uncertified, when feasibility restoration ends at a locally infeasible point
/// (StopReason::kRestorationLocallyInfeasible) that passes a test of the violation: within the
/// variable bounds and the test's per-variable step lengths, no step reduces the sum of the
/// linearized constraint violations by more than 1%. Otherwise it gives kStalled with stop reason
/// kStageStalled, and kStalled with stop reason kNone where
/// the solve had evaluated a feasible point, as on the SQP below. The SQP engine never reports
/// kDiverging. The SQP reaches kAcceptable only by labelling a failure exit -- a
/// subproblem or restoration exit that would otherwise be kNumericalError or
/// kStalled -- whose returned point passes SqpOptions::termination's acceptable
/// tier (stop reason kNone; the exit it came from is named in the message), and
/// kStalled only through StopReason::kSubproblemIterationLimit, kTrustRegionFloor,
/// kRestorationStalled and kCallerStationarityStalled. It also gives kStalled with stop reason
/// kNone in two cases, and the message says which: the same QP subproblem came up again with no
/// step judged since, in the main iteration or in restoration (docs/statuses.md); or restoration
/// would have ended the solve kInfeasible, but the solve had evaluated a point where every
/// constraint and bound holds to within feasibility_tol (docs/statuses.md). One
/// further exit gives either of the two, with stop reason kNone: a converged point whose
/// stationarity exceeds optimality_tol at the multipliers returned, after small negative inequality
/// multipliers were set to zero (kAcceptable where the acceptable tier holds at them,
/// else kStalled; the message says so). Both report
/// kInterrupted -- what a per-iteration callback returning CallbackAction::kStop gets, at the point
/// the engine was standing on
/// -- and both report kWorkLimit and kTimeLimit.
///
/// Every verdict, a certified kInfeasible included, speaks of the functions as they are
/// evaluated: where cancellation dominates a constraint's computed value, the constraint can be
/// reported violated at a point that satisfies it in exact arithmetic.
///
/// kInfeasible means that the solve stopped at a point that still violates the constraints. It
/// does not prove that the problem has no feasible point; on a nonconvex problem it is a local
/// statement. SolveResult::infeasibility_certified
/// says whether the constraints linearized at that point were proved to have no solution within
/// the variable bounds.
///
/// On the SQP engine kInfeasible comes with stop reason kNone alone, certified or not: the
/// restoration phase met its own convergence test (the Byrd-Curtis-Nocedal rapid-detection
/// criterion). With the returned multipliers the slope J'lambda of the infeasibility measure h at
/// `x` is zero to common.optimality_tol in every variable, apart from what a variable bound within
/// feasibility_tol holds back; a satisfied constraint can carry a multiplier, and multiplier times
/// distance is then at most optimality_tol for each. Counting only constraints violated, or
/// satisfied by at most feasibility_tol, those violated by more than that with multiplier 1 or -1,
/// the slope is at most a thousandth of the sum of the absolute terms in that variable, plus
/// optimality_tol. It is small against the violation left (docs/statuses.md); the largest violation
/// exceeds 2 * feasibility_tol; and the second-order check did not refute the point. All of it
/// speaks of every constraint, those that the equality split dropped included.
/// SolveResult::infeasibility_second_order says what that check established: kPassed (the
/// second-order necessary condition holds on the critical cone to the stated tolerance, over those
/// counted constraints, whose slope is then zero to optimality_tol: under exact second derivatives
/// found by an exhaustive search, or -- in either mode -- vacuously, because the critical cone is
/// {0}, a first-order fact) or kLimited (the check could not decide, or ran under differenced
/// second derivatives on a cone of dimension > 0 and found nothing: whether the point is a local
/// minimizer of h is then not known, a point of lower violation can be close by, certified or not,
/// and the message opens with this). Where the slope of h, in the caller's units, is above the
/// tolerance, or is within it while the bound multipliers found do not fit it, the solve ends
/// kNumericalError with kRestorationNoClaim. So it does where the second-order check
/// finds neither a lower violation nor, over the constraints violated or active to feasibility_tol,
/// a slope within that thousandth at the multipliers found. Where the second-order check found a
/// lower-violation point (exact second derivatives: a lower violation found by evaluation along a
/// straight line or a curved path; differenced: a strictly lower point within the local radius
/// at three shrinking scales) and no escape to it was taken, the solve ends kNumericalError with
/// kRestorationSecondOrderRefuted, never kInfeasible; if the slope there is also not small against
/// the violation left, or the violation may be rounding, with kRestorationNoClaim (kAcceptable at
/// an acceptable point). An unserviceable restoration request (nested, or refused by the entry
/// rule) is kNumericalError (kAcceptable at an acceptable point), never kInfeasible.
///
/// A solve that exhausts its major-iteration cap reports kIterationLimit;
/// SolveResult::returned_best_iterate says whether the point returned is the
/// best iterate (CommonOptions::return_best) rather than the last one reached.
///
/// A non-finite evaluation the solve cannot recover from is kNumericalError. The
/// engine with CommonOptions::return_best == kOnAnyNonOptimal returns its best
/// iterate in full on that exit (returned_best_iterate set) when it recorded
/// one, and otherwise the failed point with its multipliers cleared
/// (returned_best_iterate false). Exception: when only the final measurement of
/// the returned point fails (SQP), or only its objective's value is missing after a
/// feasibility phase or a restoration (interior-point; both
/// StopReason::kNonFiniteIterate), the last accepted iterate is returned with its
/// multipliers, whatever return_best says.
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
/// reason this enum exists. `SqpCounters::diagnostics.restoration_sub_status` is a field on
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
/// kIterationLimit, kWorkLimit, kTimeLimit and the SQP's kInfeasible when its restoration phase
/// converged, certified or not; or the message does (docs/statuses.md).
/// Every other value names which of the engine's exits produced the status beside it. As with
/// SolveStatus, each engine reaches a subset; the engines column below says which.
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
    /// reached before any step is computed. The returned point is the start
    /// point, its multipliers cleared; the interior-point engine's residual fields
    /// report what its evaluation measured, NaN where it measured nothing (the
    /// SQP engine's: see SolveResult). Both engines.
    kNonFiniteStart = 4,
    /// The model returned a non-finite value, or threw EvaluationError, at an
    /// iterate a step had reached, and the step could not be rolled back; or, on the
    /// interior-point engine, at the start point evaluated again after an iteration
    /// that took no step, or in a later phase.
    /// Verdict kNumericalError. The returned point is that iterate -- the one
    /// whose evaluation failed -- with its multipliers cleared; the residual
    /// fields report what its evaluation measured, NaN where it measured
    /// nothing. Both engines.
    /// Interior-point exception: where only the objective's value is missing, the
    /// iterate keeps its multipliers and CommonOptions::return_best substitutes
    /// nothing. That is so at the end of a feasibility phase that the optimality
    /// phase would start from (that phase's multipliers; the rows are measured, the
    /// stationarity is NaN), and where restoration cannot return to the original
    /// problem (the restoration problem's multipliers, also in the warm start; g is
    /// empty and the residual fields are NaN).
    /// Also, on the SQP engine, a scaled solve that would have ended kOptimal or
    /// kInfeasible, when the final measurement of its point in the caller's units
    /// fails in a quantity this status rests on. The iterate had been evaluated
    /// with success, so it is returned with its multipliers; only the values that
    /// could not be measured read NaN, and the message names the final
    /// measurement. kInfeasible rests on the constraints and their Jacobian only:
    /// it stays when just the objective or its gradient fails. A solve that would
    /// have been labelled kAcceptable keeps the status and the reason it had
    /// before the label.
    kNonFiniteIterate = 5,
    /// Every trial evaluation of an iteration failed (EvaluationError or a
    /// non-finite value), the iterate was not acceptable and feasibility
    /// restoration could not take over. Verdict kNumericalError. Interior-point.
    /// On the SQP engine: the second-order check of a restoration, or the rounding test after it,
    /// could not evaluate the model where it needed it (derivatives, or rows at a trial point), so
    /// no statement is made about the violated constraints.
    kEvaluationFailure = 6,
    /// A stage of the interior-point iteration stopped making progress. Verdict
    /// kStalled. Interior-point.
    kStageStalled = 7,
    /// Feasibility restoration converged to a point that is still infeasible: the
    /// declared constraints or variable bounds are violated by more than
    /// feasibility_tol, and within the variable bounds and the test's per-variable step lengths
    /// no step reduces the sum of the linearized constraint violations by more than 1%
    /// (otherwise the verdict is kStalled, kStageStalled; where the solve had evaluated a
    /// feasible point, kStalled, kNone).
    /// Verdict kInfeasible, uncertified (`infeasibility_certified` false). Interior-point.
    kRestorationLocallyInfeasible = 8,
    /// The QP subproblem failed (`QpStatus::kNumericalError`) and no retry was left,
    /// or an exception ended the building of its quasi-Newton form, which
    /// is not retried. Verdict kNumericalError (kAcceptable at an acceptable point). A QP stopped
    /// by its minor-iteration cap is kSubproblemIterationLimit instead. SQP.
    kSubproblemFailure = 9,
    /// Feasibility restoration was requested and could not be serviced: the
    /// request came from inside a restoration sub-solve, the per-solve entry
    /// cap was spent, or no step had been accepted since the last restoration.
    /// Verdict kNumericalError (kAcceptable at an acceptable point). SQP.
    kRestorationRefused = 10,
    /// Restoration ended at a point where the model is not finite. Verdict
    /// kNumericalError. SQP. (An infeasible verdict stays kInfeasible when only
    /// the objective or its gradient is not finite there.)
    kRestorationNonFinite = 11,
    /// The restoration sub-solve converged without a claim: the point is
    /// neither feasible enough to resume from nor infeasible enough to certify, or it
    /// was not confirmed over every constraint as a stationary point of the
    /// infeasibility measure (the message says what was missing).
    /// Verdict kNumericalError (kAcceptable at an acceptable point). SQP.
    kRestorationNoClaim = 12,
    /// The restoration sub-solve itself ended kNumericalError. Verdict
    /// kNumericalError (kAcceptable at an acceptable point). SQP.
    kRestorationFailed = 13,
    /// The last QP subproblem ended at its minor-iteration cap
    /// (`QpStatus::kIterationLimit`) and no retry was left: the solve could
    /// not make progress, but nothing failed arithmetically. Verdict kStalled
    /// (kAcceptable at an acceptable point). SQP.
    kSubproblemIterationLimit = 14,
    /// The trust-region radius reached its floor at a feasible point whose rejected step
    /// promised less than the objective's rounding floor: restoration there would be a no-op.
    /// Verdict kStalled (kAcceptable at an acceptable point). SQP.
    kTrustRegionFloor = 15,
    /// The restoration phase stalled: its best violation did not fall by 10% over its stall
    /// window (SqpAdvancedOptions::restoration_stall_factorizations) and it handed back a point the
    /// resume
    /// gates refused. Verdict kStalled (kAcceptable at an acceptable point). SQP.
    kRestorationStalled = 16,
    /// The restoration phase converged to a first-order stationary point of the
    /// infeasibility measure, and the second-order check found a point of lower violation that
    /// no escape went to: the restoration entry's escape budget
    /// (SqpAdvancedOptions::max_restoration_escapes) or the iteration budget was spent, or the
    /// lower point could not be evaluated (the message says which). What was verified depends on
    /// the second derivatives: EXACT -- a lower violation was found by evaluation along a straight
    /// line or a curved path, which can happen at a strict local least violation whose slope
    /// is below the tolerance; DIFFERENCED (quasi-Newton) -- a strictly lower-violation point
    /// exists within the local radius of the point, confirmed at three shrinking scales, and
    /// nothing more. If the slope there is also not small against the violation left, or the
    /// violation may be rounding, the reason is kRestorationNoClaim instead. Verdict
    /// kNumericalError: the restoration failed. SQP.
    kRestorationSecondOrderRefuted = 17,
    /// A column-scaled solve converged in its scaled units, the caller-unit stationarity
    /// guard refused the point (a component above `optimality_tol`), a least-squares
    /// re-estimate of the prices did not resolve it, and kRefusalStallWindow consecutive
    /// refused majors each left x unchanged to rounding level (componentwise |dx_j| <= 10 eps
    /// max(1, |x_j|), the engine's variables)
    /// without reducing the guard's measure by 10%: the iteration has stopped and what is
    /// left is below its resolution. A moving iterate, or the entry of an elastic/restoration
    /// phase, restarts the window.
    /// Verdict kStalled (kAcceptable when every caller-unit component passes the guard at
    /// `acceptable_stationarity_tol` and the point passes the rest of the acceptable
    /// tier). SQP.
    kCallerStationarityStalled = 18,
};

/// @brief What the SQP restoration certificate's second-order check established behind a
///        kInfeasible verdict, or instead of one (SolveResult::infeasibility_second_order).
enum class SecondOrderCheckState {
    /// No second-order check stands behind the verdict: neither kInfeasible nor the end where the
    /// check refuted one, another stop reason, or the interior-point engine. The default.
    kNotRun = 0,
    /// Over the constraints violated, or satisfied by at most feasibility_tol, the slope of the
    /// violation at the multipliers found is zero to optimality_tol, apart from what a variable
    /// bound within feasibility_tol holds back, and the single-multiplier second-order necessary
    /// condition holds on the critical cone TO THE STATED TOLERANCE. It says nothing about
    /// constraints satisfied by more, also where one carries a multiplier, or about curved paths.
    /// Found by an exhaustive search under EXACT second derivatives --
    /// n <= 105: every face fully eigen-decomposed, no reduced eigenvalue below
    /// -max(64 n eps ||H||_F, ||H - H'||_F) (the eigen-solver's backward error); n > 105: a
    /// clean inertia read on the cone's span, no reduced eigenvalue below -1e-6 max|H_ij| (a
    /// shifted tolerance: negative curvature inside the shift is not seen). Smaller negative
    /// curvature passes in both, and column scaling moves these limits and what counts as at a
    /// bound (docs/known-limitations.md, 6, says when that can hide a way down). It implies the
    /// necessary condition taken over the whole multiplier set, to that tolerance. In EITHER
    /// mode, exact or differenced (quasi-Newton), a critical cone of dimension 0 passes: that
    /// is a first-order fact (the exact Jacobian and the multipliers; no second derivative
    /// enters) and the condition holds vacuously. Differenced mode never passes otherwise.
    kPassed = 1,
    /// The check could neither prove the condition nor find a lower point: an enumeration or
    /// evaluation bound, negative curvature without a confirmed decrease (with exact second
    /// derivatives: along no straight line and no curved path that was tried), differenced second
    /// derivatives on a cone of dimension > 0 (whose search finding nothing proves nothing),
    /// a slope over the constraints it counts that is above optimality_tol, or unclean numerics.
    /// Only the first-order tests stand behind the exit (SolveStatus::kInfeasible): x is stationary
    /// for the violation with the multipliers returned, and whether it is a local minimizer of it
    /// was not decided. A lower violation, or a feasible point, can be close by, also where
    /// SolveResult::infeasibility_certified is true (docs/known-limitations.md has the kinds). A
    /// limit or stop, a model the check cannot evaluate, and multipliers that it finds not
    /// stationary give no word: they end the solve with their own status.
    kLimited = 2,
    /// The check found a lower-violation point no escape went to
    /// (kNumericalError, StopReason::kRestorationSecondOrderRefuted). Exact second derivatives: a
    /// lower violation found by evaluation along a straight line or a curved path;
    /// differenced: a strictly lower-violation point within the local radius, confirmed at three
    /// shrinking scales.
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
    /// The feasibility phase stalled and may not enter restoration again: `a` is
    /// the infeasibility now, `b` at the last restoration entry.
    kFeasibilityStall = 4,
    /// A phase reached kDiverging or worse; the remaining phases are skipped.
    kPhaseDiverged = 5,
    /// A stop was honoured between phases; the remaining phases are skipped: `s`
    /// callback|token (a callback's CallbackAction::kStop, or the budget's stop token).
    kStopSkippingPhases = 6,
    /// A restoration began: `a` is the violation at entry, `iter` the requesting row.
    kRestorationEntered = 7,
    /// A restoration ended: `s` resumed|locally_infeasible|failed|non_finite|interrupted,
    /// `a` the violation at exit, `b` the threshold judged against.
    kRestorationExited = 8,
    /// (SQP) A restoration was refused: `s` nested|entry_rule|budget.
    kRestorationRefused = 9,
    /// (SQP) A subproblem failed: `s` iteration_limit|numerical_error|non_finite, `k` in a row.
    kSubproblemFailure = 10,
    /// (SQP) The elastic ladder was exhausted; `k` rungs climbed.
    kElasticExhausted = 11,
    /// (SQP) Two-iterate evidence of an inconsistent redundant equality row: every row
    /// is handed back to the QPs (a notice; the solve continues).
    kInconsistentEqualities = 12,
    /// (SQP) The start point was clamped into the box; `k` clamps.
    kStartPointClamped = 13,
    /// (SQP) Convergence on the scaled residual was refused; `iter` the row.
    kScaledConvergenceRefused = 14,
    /// A stop was honoured at an iteration: `s` callback|token, `iter` the row.
    kStopAtIteration = 15,
    /// (SQP) The restoration certificate's second-order check ran at a would-be certificate of
    /// infeasibility: `s` passed|limited|stopped|escaped|refuted, `a` the violation h at the
    /// point, `b` h at the lower point found (escaped|refuted), `k` the dimension of the
    /// critical cone's span. escaped|refuted mean what the mode verified (SecondOrderCheckState::
    /// kRefuted): under differenced second derivatives only that a strictly lower-violation
    /// point exists within the local radius. A notice unless escaped|refuted.
    kRestorationSecondOrder = 16,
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
/// @throws std::invalid_argument if @p kind is not one of the seventeen.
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

/// @brief Maps an inexact reason to its lower-case snake name (`row_feasibility`,
///        `multiplier_sign`, `stationarity`, `complementarity`, `second_order_unverified`; the
///        trace's `qp_inexact_reason` spelling).
/// @throws std::invalid_argument if @p reason is not one of the five.
const char *to_string(QpInexactReason reason);

/// @brief Maps an inexact disposition to its lower-case snake name (`accepted`,
///        `refused_multiplier_sign`, `refused_residual`, `refused_curvature`; the trace's
///        `qp_inexact_disposition` spelling).
/// @throws std::invalid_argument if @p disposition is not one of the four.
const char *to_string(QpInexactDisposition disposition);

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

// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// IMPLEMENTS the `to_string` / `severity` declarations of hven/core/solver_status.h and
// hven/core/start_level.h (the enums' headers carry no .cpp of their own).
//
// Display-string switches, and the reporting order, for the solver enums whose
// headers live in core/: SolveStatus and StopReason (core/solver_status.h)
// and StartLevel (core/start_level.h). Defined here so a core/ TU never links
// against a solver/ or sqp/ object -- core/ledger.cpp calls to_string(SolveStatus).
// FP-arithmetic-free: no double is read, written or compared in this file.

#include <stdexcept>

#include <fmt/format.h>

#include <hven/core/qp_second_order.h>
#include <hven/core/solver_status.h>
#include <hven/core/start_level.h>

namespace hven {

// to_string(SqpStatus) stood here until M6 W5 T8.4, returning the CAPITALISED
// display names Optimal / MaxIter / Infeasible / NumericalError /
// BudgetExhausted. SqpStatus is gone and to_string(SolveStatus)
// (src/ipm/ipm_phase_status.cpp) spells its values in lower snake, so the
// capitalised vocabulary has exactly one consumer left: the corpus and
// crossover CSV writers, whose committed baselines and control pin those bytes.
// It lives there now, as bench-local corpus::legacy_status_string(), and its
// rename to the lower-case vocabulary is a declared re-derivation of four
// baselines and ~10 pins in its own task.

const char *to_string(SolveStatus status) {
    switch (status) {
    case SolveStatus::kOptimal:
        return "optimal";
    case SolveStatus::kAcceptable:
        return "acceptable";
    case SolveStatus::kIterationLimit:
        return "max_iter";
    case SolveStatus::kInfeasible:
        return "infeasible";
    case SolveStatus::kStalled:
        return "stalled";
    case SolveStatus::kDiverging:
        return "diverging";
    case SolveStatus::kNumericalError:
        return "numerical_error";
    case SolveStatus::kInterrupted:
        return "interrupted";
    case SolveStatus::kWorkLimit:
        return "work_limit";
    case SolveStatus::kTimeLimit:
        return "time_limit";
    }
    throw std::invalid_argument(
        fmt::format("to_string(SolveStatus): unrecognized value ({})", static_cast<int>(status)));
}

// THE COUNTER'S OWN VOCABULARY (M7 W2 M3a fix1). Eleven spellings: the ten above,
// byte for byte -- a consumer must be able to compare this key against the end
// line's `status` without a translation table -- plus the `not_run` the enum
// exists for. The switch is exhaustive and has no default arm, so an enumerator
// added without a spelling fails to compile rather than reaching the throw.
const char *to_string(RestorationSubStatus status) {
    switch (status) {
    case RestorationSubStatus::kNotRun:
        return "not_run";
    case RestorationSubStatus::kOptimal:
        return "optimal";
    case RestorationSubStatus::kAcceptable:
        return "acceptable";
    case RestorationSubStatus::kIterationLimit:
        return "max_iter";
    case RestorationSubStatus::kInfeasible:
        return "infeasible";
    case RestorationSubStatus::kStalled:
        return "stalled";
    case RestorationSubStatus::kDiverging:
        return "diverging";
    case RestorationSubStatus::kNumericalError:
        return "numerical_error";
    case RestorationSubStatus::kInterrupted:
        return "interrupted";
    case RestorationSubStatus::kWorkLimit:
        return "work_limit";
    case RestorationSubStatus::kTimeLimit:
        return "time_limit";
    }
    throw std::invalid_argument(fmt::format(
        "to_string(RestorationSubStatus): unrecognized value ({})", static_cast<int>(status)));
}

// THE TOTAL MAP, and the reason the enum above carries all ten of SolveStatus's
// values rather than the five a feasibility sub-solve can return: an exhaustive
// switch with no default arm and no invented image. A sub-solve that returned a
// status has, by construction, RUN -- so `kNotRun` is unreachable from here.
RestorationSubStatus to_restoration_sub_status(SolveStatus status) {
    switch (status) {
    case SolveStatus::kOptimal:
        return RestorationSubStatus::kOptimal;
    case SolveStatus::kAcceptable:
        return RestorationSubStatus::kAcceptable;
    case SolveStatus::kIterationLimit:
        return RestorationSubStatus::kIterationLimit;
    case SolveStatus::kInfeasible:
        return RestorationSubStatus::kInfeasible;
    case SolveStatus::kStalled:
        return RestorationSubStatus::kStalled;
    case SolveStatus::kDiverging:
        return RestorationSubStatus::kDiverging;
    case SolveStatus::kNumericalError:
        return RestorationSubStatus::kNumericalError;
    case SolveStatus::kInterrupted:
        return RestorationSubStatus::kInterrupted;
    case SolveStatus::kWorkLimit:
        return RestorationSubStatus::kWorkLimit;
    case SolveStatus::kTimeLimit:
        return RestorationSubStatus::kTimeLimit;
    }
    throw std::invalid_argument(fmt::format(
        "to_restoration_sub_status: unrecognized SolveStatus ({})", static_cast<int>(status)));
}

// ONE STOP-REASON VOCABULARY (M8 AP-5 G1), the union of the two retired enums.
// A value both had keeps its spelling; the two stops are spelled apart
// (`callback_stop`, `stop_requested`).
const char *to_string(StopReason reason) {
    switch (reason) {
    case StopReason::kNone:
        return "none";
    case StopReason::kCallbackStop:
        return "callback_stop";
    case StopReason::kStopRequested:
        return "stop_requested";
    case StopReason::kException:
        return "exception";
    case StopReason::kNonFiniteStart:
        return "non_finite_start";
    case StopReason::kNonFiniteIterate:
        return "non_finite_iterate";
    case StopReason::kEvaluationFailure:
        return "evaluation_failure";
    case StopReason::kStageStalled:
        return "stage_stalled";
    case StopReason::kRestorationLocallyInfeasible:
        return "restoration_locally_infeasible";
    case StopReason::kSubproblemFailure:
        return "subproblem_failure";
    case StopReason::kRestorationRefused:
        return "restoration_refused";
    case StopReason::kRestorationNonFinite:
        return "restoration_non_finite";
    case StopReason::kRestorationNoClaim:
        return "restoration_no_claim";
    case StopReason::kRestorationFailed:
        return "restoration_failed";
    case StopReason::kSubproblemIterationLimit:
        return "subproblem_iteration_limit";
    case StopReason::kTrustRegionFloor:
        return "trust_region_floor";
    case StopReason::kRestorationStalled:
        return "restoration_stalled";
    case StopReason::kRestorationSecondOrderRefuted:
        return "restoration_second_order_refuted";
    case StopReason::kCallerStationarityStalled:
        return "caller_stationarity_stalled";
    }
    throw std::invalid_argument(
        fmt::format("to_string(StopReason): unrecognized value ({})", static_cast<int>(reason)));
}

// The message kinds, lower snake: the display form and the schema spelling, so
// json_lines_trace_sink.cpp forwards here rather than keeping a second copy that could drift.
const char *to_string(SecondOrderCheckState state) {
    switch (state) {
    case SecondOrderCheckState::kNotRun:
        return "not_run";
    case SecondOrderCheckState::kPassed:
        return "passed";
    case SecondOrderCheckState::kLimited:
        return "limited";
    case SecondOrderCheckState::kRefuted:
        return "refuted";
    }
    throw std::invalid_argument(fmt::format(
        "to_string(SecondOrderCheckState): unrecognized value ({})", static_cast<int>(state)));
}

const char *to_string(QpInexactReason reason) {
    switch (reason) {
    case QpInexactReason::kRowFeasibility:
        return "row_feasibility";
    case QpInexactReason::kMultiplierSign:
        return "multiplier_sign";
    case QpInexactReason::kStationarity:
        return "stationarity";
    case QpInexactReason::kComplementarity:
        return "complementarity";
    case QpInexactReason::kSecondOrderUnverified:
        return "second_order_unverified";
    }
    throw std::invalid_argument(fmt::format("to_string(QpInexactReason): unrecognized value ({})",
                                            static_cast<int>(reason)));
}

const char *to_string(QpInexactDisposition disposition) {
    switch (disposition) {
    case QpInexactDisposition::kAccepted:
        return "accepted";
    case QpInexactDisposition::kRefusedMultiplierSign:
        return "refused_multiplier_sign";
    case QpInexactDisposition::kRefusedResidual:
        return "refused_residual";
    case QpInexactDisposition::kRefusedCurvature:
        return "refused_curvature";
    }
    throw std::invalid_argument(fmt::format(
        "to_string(QpInexactDisposition): unrecognized value ({})", static_cast<int>(disposition)));
}

const char *to_string(QpSecondOrder v) {
    switch (v) {
    case QpSecondOrder::kCertified:
        return "certified";
    case QpSecondOrder::kConvex:
        return "convex";
    case QpSecondOrder::kIndicated:
        return "indicated";
    case QpSecondOrder::kUnverified:
        return "unverified";
    }
    throw std::invalid_argument(
        fmt::format("to_string(QpSecondOrder): unrecognized value ({})", static_cast<int>(v)));
}

const char *to_string(QpConvexityBasis v) {
    switch (v) {
    case QpConvexityBasis::kStructural:
        return "structural";
    }
    throw std::invalid_argument(
        fmt::format("to_string(QpConvexityBasis): unrecognized value ({})", static_cast<int>(v)));
}

const char *to_string(QpFormulation v) {
    switch (v) {
    case QpFormulation::kAsPosed:
        return "as_posed";
    case QpFormulation::kQuasiNewtonMixedLift:
        return "quasi_newton_mixed_lift";
    }
    throw std::invalid_argument(
        fmt::format("to_string(QpFormulation): unrecognized value ({})", static_cast<int>(v)));
}

const char *to_string(QpIndicationMatrix v) {
    switch (v) {
    case QpIndicationMatrix::kWorkingFaceKkt:
        return "working_face_kkt";
    case QpIndicationMatrix::kRefinedFaceKkt:
        return "refined_face_kkt";
    case QpIndicationMatrix::kSsnGeneralizedJacobian:
        return "ssn_generalized_jacobian";
    case QpIndicationMatrix::kIpqpProximalKkt:
        return "ipqp_proximal_kkt";
    }
    throw std::invalid_argument(
        fmt::format("to_string(QpIndicationMatrix): unrecognized value ({})", static_cast<int>(v)));
}

const char *to_string(QpIndicationDiagonal v) {
    switch (v) {
    case QpIndicationDiagonal::kScalarShifts:
        return "scalar_shifts";
    case QpIndicationDiagonal::kSsnActivityWeights:
        return "ssn_activity_weights";
    case QpIndicationDiagonal::kIpqpBarrierWeights:
        return "ipqp_barrier_weights";
    }
    throw std::invalid_argument(fmt::format(
        "to_string(QpIndicationDiagonal): unrecognized value ({})", static_cast<int>(v)));
}

const char *to_string(MessageKind kind) {
    switch (kind) {
    case MessageKind::kSolverInitialized:
        return "solver_initialized";
    case MessageKind::kRankDeficiency:
        return "rank_deficiency";
    case MessageKind::kFactorizationHardError:
        return "factorization_hard_error";
    case MessageKind::kInertiaExhausted:
        return "inertia_exhausted";
    case MessageKind::kFeasibilityStall:
        return "feasibility_stall";
    case MessageKind::kPhaseDiverged:
        return "phase_diverged";
    case MessageKind::kStopSkippingPhases:
        return "stop_skipping_phases";
    case MessageKind::kRestorationEntered:
        return "restoration_entered";
    case MessageKind::kRestorationExited:
        return "restoration_exited";
    case MessageKind::kRestorationRefused:
        return "restoration_refused";
    case MessageKind::kSubproblemFailure:
        return "subproblem_failure";
    case MessageKind::kElasticExhausted:
        return "elastic_exhausted";
    case MessageKind::kInconsistentEqualities:
        return "inconsistent_equalities";
    case MessageKind::kStartPointClamped:
        return "start_point_clamped";
    case MessageKind::kScaledConvergenceRefused:
        return "scaled_convergence_refused";
    case MessageKind::kStopAtIteration:
        return "stop_at_iteration";
    case MessageKind::kRestorationSecondOrder:
        return "restoration_second_order";
    }
    throw std::invalid_argument(
        fmt::format("to_string(MessageKind): unrecognized value ({})", static_cast<int>(kind)));
}

const char *to_string(IpmKktFactorStatus status) {
    switch (status) {
    case IpmKktFactorStatus::kSuccess:
        return "success";
    case IpmKktFactorStatus::kNumericalIssue:
        return "numerical_issue";
    case IpmKktFactorStatus::kNoConvergence:
        return "no_convergence";
    case IpmKktFactorStatus::kInvalidInput:
        return "invalid_input";
    }
    throw std::invalid_argument(fmt::format(
        "to_string(IpmKktFactorStatus): unrecognized value ({})", static_cast<int>(status)));
}

int severity(SolveStatus status) {
    // The documented reporting order, which is NOT the enumerator order: a
    // caller comparing two outcomes wants "how bad", not "declared where".
    switch (status) {
    case SolveStatus::kOptimal:
        return 0;
    case SolveStatus::kAcceptable:
        return 1;
    case SolveStatus::kInterrupted:
        return 2;
    case SolveStatus::kIterationLimit:
        return 3;
    case SolveStatus::kWorkLimit:
        return 4;
    case SolveStatus::kTimeLimit:
        return 5;
    case SolveStatus::kStalled:
        return 6;
    case SolveStatus::kInfeasible:
        return 7;
    case SolveStatus::kDiverging:
        return 8;
    case SolveStatus::kNumericalError:
        return 9;
    }
    throw std::invalid_argument(
        fmt::format("severity(SolveStatus): unrecognized value ({})", static_cast<int>(status)));
}

const char *to_string(StartLevel level) {
    switch (level) {
    case StartLevel::kCold:
        return "Cold";
    case StartLevel::kSeeded:
        return "Seeded";
    case StartLevel::kWarm:
        return "Warm";
    case StartLevel::kHot:
        return "Hot";
    }
    return "Unknown";
}

} // namespace hven

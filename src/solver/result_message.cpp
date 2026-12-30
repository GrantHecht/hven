// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

#include <algorithm>
#include <string>
#include <utility>

#include <fmt/format.h>

#include <hven/detail/solver/result_message.h>
#include <hven/ipm/ipm_options.h>
#include <hven/sqp/sqp_options.h>
#include <hven/sqp/sqp_solver_types.h>

namespace hven::detail {

namespace {

Index effective_iteration_cap(const CommonOptions &common, const SolveBudget &budget) {
    return budget.max_iterations ? std::min(*budget.max_iterations, common.max_iterations)
                                 : common.max_iterations;
}

std::string iteration_limit_message(Index cap) {
    return fmt::format("iteration limit reached (max_iterations = {})", cap);
}

// The best-iterate clause rides on every status the flag is set with, not only
// kIterationLimit: the interior-point return-best substitution applies to any
// non-optimal exit but an interrupt, and a kStopReturnBest interrupt sets it.
std::string with_best_clause(std::string message, bool returned_best_iterate) {
    if (returned_best_iterate) {
        message += "; returned the best iterate";
    }
    return message;
}

std::string factorization_limit_message(const CommonOptions &common) {
    if (common.max_factorizations) {
        return fmt::format("work limit reached: factorization ceiling (max_factorizations = {})",
                           *common.max_factorizations);
    }
    return "work limit reached: factorization ceiling";
}

std::string time_limit_message(const CommonOptions &common) {
    if (common.time_limit_seconds) {
        return fmt::format("time limit reached (time_limit_seconds = {})",
                           *common.time_limit_seconds);
    }
    return "time limit reached";
}

// "<lead>: <detail>", or the lead alone when the engine gave no detail.
std::string with_detail(const char *lead, const std::string &detail) {
    if (detail.empty()) {
        return lead;
    }
    return fmt::format("{}: {}", lead, detail);
}

std::string exception_message(const std::string &detail) {
    return with_detail("interrupted by an exception that escaped the solve", detail);
}

// THE THREE kInterrupted EXITS (M8 AP-5 G1): an escaped exception, the
// callback's kStop and the stop token.
std::string interrupted_message(StopReason reason, const std::string &detail) {
    if (reason == StopReason::kException) {
        return exception_message(detail);
    }
    // `detail` is empty except where the stop landed inside feasibility
    // restoration and the engine returned the point restoration was entered from
    // (M8 AP-5 G2); its words then follow the label.
    const char *label = reason == StopReason::kStopRequested
                            ? "interrupted by a stop request (SolveBudget::stop)"
                            : "interrupted by the iteration callback";
    return detail.empty() ? std::string(label) : fmt::format("{}; {}", label, detail);
}

std::string ipm_status_message(const SolveResult &result, StopReason reason,
                               const std::string &detail, const IpmOptions &options,
                               const SolveBudget &budget, bool optimality_tested) {
    const CommonOptions &common = options.common;
    // What a feasibility phase's convergence test leaves out.
    const char *const untested =
        optimality_tested ? ""
                          : " by a feasibility phase (IpmPhase::kSolve); optimality was not tested";
    switch (result.status) {
    case SolveStatus::kOptimal:
        return optimality_tested ? "converged: optimality and feasibility tolerances met"
                                 : fmt::format("converged: feasibility tolerance met{}", untested);
    case SolveStatus::kAcceptable:
        // detail: the window's consecutive-iterate count (termination.acceptable_iterations),
        // or, at a stop at an acceptable iterate, what stopped it: an iteration's KKT
        // factorization that left no numerics, or (under the experimental
        // ipm.line_search_alpha_min) a line search that found no acceptable trial step or the
        // tiny-step rule's ending. Empty at an un-evaluable step's acceptable stop.
        if (!detail.empty()) {
            return fmt::format(
                "converged to an acceptable level: the acceptable tolerances were met{}; {}",
                untested, detail);
        }
        return fmt::format("converged to an acceptable level: the acceptable tolerances were met{}",
                           untested);
    case SolveStatus::kIterationLimit:
        return iteration_limit_message(effective_iteration_cap(common, budget));
    case SolveStatus::kInfeasible:
        if (reason == StopReason::kRestorationLocallyInfeasible) {
            return "locally infeasible (uncertified: restoration reached a locally infeasible "
                   "point)";
        }
        return "locally infeasible";
    case SolveStatus::kStalled:
        // detail: empty on every exit but the two the experimental
        // ipm.line_search_alpha_min adds: the line search that found no acceptable
        // trial step, and the tiny-step rule's ending.
        return with_detail("stalled: the iteration stopped making progress", detail);
    case SolveStatus::kDiverging:
        return "diverging: the iterates grew without bound";
    case SolveStatus::kNumericalError:
        switch (reason) {
        case StopReason::kNonFiniteStart:
        case StopReason::kNonFiniteIterate:
        case StopReason::kEvaluationFailure:
        case StopReason::kNone:
            // kNone: empty on every exit but a factorization that left no
            // numerics (the initial one, an iteration's inertia-correction
            // ladder, or the dense step guard's re-run), whose words say what
            // failed.
            return with_detail("numerical error", detail);
        default:
            return "numerical error";
        }
    case SolveStatus::kInterrupted:
        return interrupted_message(reason, detail);
    case SolveStatus::kWorkLimit:
        return factorization_limit_message(common);
    case SolveStatus::kTimeLimit:
        return time_limit_message(common);
    }
    return "unrecognized status";
}

// kInfeasible with stop reason kNone: what was proved about the constraints linearized at the
// returned point, how the restoration phase ended there, and what the second-order check said.
// Where that check could not decide, the message opens with this: the proof speaks of the
// linearized constraints alone, and a point of lower violation can be close by. The solver does not
// know which constraints are affine, where the proof is one about the problem: the words must hold
// for all.
std::string linearized_infeasibility_message(const SqpResult &result, const std::string &detail,
                                             const std::string &proved_distance) {
    const bool limited = result.infeasibility_second_order == SecondOrderCheckState::kLimited;
    const std::string opening =
        limited
            ? fmt::format(
                  "locally infeasible to first order only (with the multipliers returned, the "
                  "point is stationary for the constraint violation; whether it is a local "
                  "minimizer of it was not decided, because the second-order check was "
                  "limited{}{}; ",
                  // `detail` (the engine's) says why, where the reason is one a reader must see.
                  detail.empty() ? "" : ": ", detail)
            : std::string("locally infeasible (");
    const std::string passed = result.infeasibility_second_order == SecondOrderCheckState::kPassed
                                   ? "; the point passed the second-order check"
                                   : "";
    if (result.infeasibility_certified) {
        return fmt::format("{}{} the constraints linearized at the returned point have no "
                           "solution within the variable bounds; if the constraints are "
                           "nonlinear, {}the problem may still have a feasible point, and another "
                           "start point may find it{})",
                           opening, limited ? "certified is only that" : "certified:",
                           limited ? "a point of lower violation may be close by, " : "", passed);
    }
    const std::string distance =
        proved_distance.empty()
            ? std::string()
            : fmt::format(
                  "; every solution of these linearized constraints within the bounds moves at "
                  "least one variable by more than {} from the returned point, in a "
                  "direction in which it has no bound",
                  proved_distance);
    return fmt::format(
        "{}uncertified: {}it was not proved, with a margin for rounding errors, that the "
        "constraints linearized at the returned point have no solution within the variable "
        "bounds{}{}; {}the problem may still have a feasible point)",
        opening,
        limited ? ""
                : "restoration reached a stationary point of the infeasibility measure, to first "
                  "order within the tolerance; ",
        distance, passed,
        limited ? "if the constraints are nonlinear, a point of lower violation may be close by; "
                : "");
}

std::string sqp_status_message(const SqpResult &result, StopReason reason,
                               const std::string &detail, const SqpOptions &options,
                               const SolveBudget &budget, const std::string &proved_distance) {
    const CommonOptions &common = options.common;
    switch (result.status) {
    case SolveStatus::kOptimal:
        // The detail: empty unless the returned point is one moved onto its bounds.
        return detail.empty()
                   ? std::string("converged: optimality and feasibility tolerances met")
                   : fmt::format("converged: optimality and feasibility tolerances met; {}",
                                 detail);
    case SolveStatus::kAcceptable:
        // THE SQP REACHES kAcceptable ONLY BY LABELLING A FAILURE EXIT (RF-1); `detail` names
        // the exit, and the stop reason is kNone as for any acceptable verdict.
        return with_detail("converged to an acceptable level: the solve stopped at a point "
                           "inside the acceptable tolerances",
                           detail);
    case SolveStatus::kIterationLimit: {
        // The cap counts restoration iterations too; result.iterations does not. The detail: empty
        // unless the last point was refused for a row or bound.
        const std::string limit =
            result.counters.restoration_iters > 0
                ? fmt::format("iteration limit reached (max_iterations = {}: {} main iteration{} "
                              "and {} in restoration)",
                              effective_iteration_cap(common, budget), result.counters.major_iters,
                              result.counters.major_iters == 1 ? "" : "s",
                              result.counters.restoration_iters)
                : iteration_limit_message(effective_iteration_cap(common, budget));
        return detail.empty() ? limit : fmt::format("{}: {}", limit, detail);
    }
    case SolveStatus::kInfeasible:
        return linearized_infeasibility_message(result, detail, proved_distance);
    case SolveStatus::kStalled:
        if (reason == StopReason::kSubproblemIterationLimit) {
            return "stalled: the QP subproblem reached its minor-iteration cap and no retry "
                   "was left";
        }
        if (reason == StopReason::kRestorationStalled) {
            return "stalled: the restoration phase made no progress over its stall window and "
                   "handed back a point the resume tests refused";
        }
        if (reason == StopReason::kTrustRegionFloor) {
            return "stalled: the trust region reached its floor at a feasible point whose rejected "
                   "steps promised less than the objective's rounding floor";
        }
        if (reason == StopReason::kCallerStationarityStalled) {
            // The detail names the caller-unit test that refused (stationarity, complementarity
            // or both).
            return with_detail(
                "stalled: the scaled iteration converged in its own units but not in yours",
                detail);
        }
        // The detail: a converged point that misses optimality_tol at the multipliers returned.
        return with_detail("stalled: the iteration stopped making progress", detail);
    case SolveStatus::kDiverging:
        return "diverging: the iterates grew without bound";
    case SolveStatus::kNumericalError:
        switch (reason) {
        case StopReason::kNonFiniteStart:
        case StopReason::kNonFiniteIterate:
        case StopReason::kEvaluationFailure:
            return with_detail("numerical error", detail);
        case StopReason::kSubproblemFailure:
            // The detail: a subproblem that could not be built, which has no retry.
            return detail.empty()
                       ? "numerical error: the QP subproblem failed and no retry was left"
                       : with_detail("numerical error: the QP subproblem failed", detail);
        case StopReason::kRestorationRefused:
            return "numerical error: feasibility restoration was requested and could not be "
                   "serviced (a request from inside restoration, the entry cap spent, or no step "
                   "accepted since the last restoration)";
        case StopReason::kRestorationNonFinite:
            return "numerical error: feasibility restoration ended where the model is not finite";
        case StopReason::kRestorationNoClaim:
            // The detail: what the test of the infeasible exit missed at the point.
            if (!detail.empty()) {
                return fmt::format("numerical error: feasibility restoration converged at a point "
                                   "that still violates the constraints, and without a claim ({})",
                                   detail);
            }
            return "numerical error: feasibility restoration converged without a claim (the "
                   "point is neither feasible enough to resume nor infeasible enough to certify)";
        case StopReason::kRestorationSecondOrderRefuted:
            // `detail` (the engine's) states what the check verified -- exact second derivatives:
            // a lower violation found by evaluation along a straight line or a curved path;
            // differenced: a strictly lower point within the local radius at three shrinking
            // scales -- and why the phase did not go on from there.
            return fmt::format("numerical error: feasibility restoration converged at a point that "
                               "still violates the constraints and that its second-order check "
                               "does not accept ({})",
                               detail.empty() ? "the second-order check found a lower-violation "
                                                "point and no escape to it was taken"
                                              : detail);
        case StopReason::kRestorationFailed:
            return with_detail("numerical error: the feasibility restoration sub-solve failed",
                               detail);
        default:
            return "numerical error";
        }
    case SolveStatus::kInterrupted:
        return interrupted_message(reason, detail);
    case SolveStatus::kWorkLimit:
        if (result.counters.diagnostics.probe_budget_stops > 0) {
            if (budget.max_minor_iterations) {
                return fmt::format("work limit reached: minor-iteration budget (minor_budget = {})",
                                   *budget.max_minor_iterations);
            }
            return "work limit reached: minor-iteration budget";
        }
        return factorization_limit_message(common);
    case SolveStatus::kTimeLimit:
        return time_limit_message(common);
    }
    return "unrecognized status";
}

} // namespace

std::string ipm_result_message(const SolveResult &result, StopReason reason,
                               const std::string &detail, const IpmOptions &options,
                               const SolveBudget &budget, bool optimality_tested) {
    return with_best_clause(
        ipm_status_message(result, reason, detail, options, budget, optimality_tested),
        result.returned_best_iterate);
}

std::string sqp_result_message(const SqpResult &result, StopReason reason,
                               const std::string &detail, const SqpOptions &options,
                               const SolveBudget &budget, const std::string &unmeasured,
                               const std::string &proved_distance,
                               const std::string &inner_failures, bool descent_left,
                               bool way_down_refused, const std::string &end_clause) {
    std::string message =
        sqp_status_message(result, reason, detail, options, budget, proved_distance);
    if (way_down_refused && result.status == SolveStatus::kOptimal) {
        message += "; a quadratic subproblem found a way down from here by negative curvature, and "
                   "no step along it was accepted, so the point may be no local minimizer";
    } else if (descent_left && result.status == SolveStatus::kOptimal) {
        message += "; the last quadratic subproblem ended where its objective can still fall by "
                   "negative curvature, so the point may be no local minimizer";
    }
    if (!end_clause.empty()) {
        message += "; " + end_clause;
    }
    if (!unmeasured.empty()) {
        message += "; " + unmeasured;
    }
    if (!inner_failures.empty()) {
        message += "; " + inner_failures;
    }
    return with_best_clause(std::move(message), result.returned_best_iterate);
}

std::string describe_exception(const std::exception_ptr &error) noexcept {
    try {
        if (error) {
            std::rethrow_exception(error);
        }
        return std::string();
    } catch (const std::exception &e) {
        try {
            return e.what();
        } catch (...) {
            return std::string();
        }
    } catch (...) {
        try {
            return "an exception of a type not derived from std::exception";
        } catch (...) {
            return std::string();
        }
    }
}

} // namespace hven::detail

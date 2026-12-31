// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

#pragma once

// SolveResult::message, built once per solve in the public solver handles after
// the engine returns: one line, from the status, the engine's own stop facts and
// the options that set the limits. Informational; nothing parses it.

#include <exception>
#include <string>
#include <string_view>

#include <hven/core/solver_status.h>
#include <hven/solver/solve_result.h>

namespace hven {
struct IpmOptions;
struct SqpOptions;
struct SqpResult;
} // namespace hven

namespace hven::detail {

/// What a message says of a way down, in every clause about one; each adds which subproblem it was.
/// It names the test and claims no more: that the subproblem falls there is not proved.
inline constexpr std::string_view kWayDownFound =
    "a test in double precision found a way down by negative curvature in the quadratic subproblem";

/// @brief The message of an interior-point solve.
/// @param result The engine's result (status, returned_best_iterate).
/// @param reason The public stop reason (SolveResult::stop_reason): the last
///        ran phase's, mapped by detail::to_stop_reason.
/// @param detail The engine's words for @p reason (IpmSolverImpl::
///        last_stop_detail()): the non-finite quantity, the last evaluation
///        failure, the exception's description, why an acceptable stop came
///        early. May be empty.
/// @param options The options the solve ran under.
/// @param budget The per-call budget the solve ran under.
/// @param optimality_tested False where the last phase that ran was a feasibility phase: a
///        converged status then says so.
std::string ipm_result_message(const SolveResult &result, StopReason reason,
                               const std::string &detail, const IpmOptions &options,
                               const SolveBudget &budget, bool optimality_tested = true);

/// @brief The message of an SQP solve; @p reason and @p detail as above, from
///        SqpSolverImpl::last_stop_reason() / last_stop_detail().
/// @param unmeasured Why the returned point's diagnostics are NaN although the
///        status stands: a scaled solve's final measurement failed
///        (SqpSolverImpl::last_unmeasured_reason()). A clause after the status'
///        words; empty adds nothing.
/// @param proved_distance SqpSolverImpl::last_proved_distance(); read on an uncertified
///        kInfeasible with stop reason kNone only.
/// @param inner_failures The inner solves that ended in an exception and were answered as failed
///        ones (InnerFailures::clause()), whatever the status; a clause after the status' words,
///        empty adds nothing.
/// @param descent_left The last subproblem was left at a point from which a test had found a way
///        down by negative curvature (MainKernelCounts::descent_left). Read on kOptimal only, which
///        claims the first order: the clause says what is known beyond it.
/// @param way_down_refused A subproblem at the returned point went down by negative curvature, and
///        no step along it was taken (MainKernelCounts::way_down_refused). Its clause stands in the
///        place of the one of `descent_left`, on kOptimal only.
/// @param end_clause What there is to say of the check at an optimal end (detail::end_clause());
///        empty adds nothing.
std::string sqp_result_message(const SqpResult &result, StopReason reason,
                               const std::string &detail, const SqpOptions &options,
                               const SolveBudget &budget, const std::string &unmeasured = {},
                               const std::string &proved_distance = {},
                               const std::string &inner_failures = {}, bool descent_left = false,
                               bool way_down_refused = false, const std::string &end_clause = {});

/// @brief One line describing an exception for a result message: its what() when
///        it derives from std::exception, a fixed phrase otherwise. Never throws
///        the exception it describes.
std::string describe_exception(const std::exception_ptr &error) noexcept;

} // namespace hven::detail

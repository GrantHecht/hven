// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// sqp_qp_failure.cpp -- what follows a subproblem without a usable answer: which failures are
// retried, and which retry is tried next. Not here: running the retry (sqp_major.cpp), the
// elastic form of a subproblem (sqp_elastic_ladder.cpp).

#include <algorithm>
#include <cassert>
#include <cstddef>
#include <cstring>

#include <hven/detail/sqp/sqp_solver_impl.h>

namespace hven::detail {

bool qp_failure_is_retryable(const QpProblem &qp, const QpSolution &qs, double bound_tol) {
    switch (qs.status) {
    case QpStatus::kNumericalError:
    case QpStatus::kIterationLimit:
    case QpStatus::kInexact: // resolved before any consumer reads it; a failure if not
        break;
    case QpStatus::kOptimal:
    case QpStatus::kInfeasible:
        return false;
    }
    if (qs.x.size() != qp.n() || !qs.x.allFinite()) {
        return false;
    }
    for (Index i = 0; i < qp.n(); ++i) {
        if (qs.x(i) < qp.lower(i) - bound_tol || qs.x(i) > qp.upper(i) + bound_tol) {
            return false;
        }
    }
    return true;
}

double retry_regularization(double primal_regularization) {
    return std::min(kRetryRegularizationCap, kRetryRegularizationFactor * primal_regularization);
}

detail::RetryRung choose_retry_rung(const RetryRungInputs &in) {
    const auto unused = [&](RetryRung r) { return (in.used & static_cast<std::uint8_t>(r)) == 0; };
    // R1 only when the shrink CUTS the failed walk: its window was active, or its reach exceeds
    // the shrunk radius. Otherwise the retry would replay the failure.
    if (unused(RetryRung::kShrink) && (in.window_active || in.step_inf > in.shrunk_radius)) {
        return RetryRung::kShrink;
    }
    // R2 only after a start with a side, or one made for a warm start: else the cold start IS it.
    if (unused(RetryRung::kCold) && in.warm_nonempty) {
        return RetryRung::kCold;
    }
    // R3 and R4 change the walk's engine or override, so only a walk failure takes them.
    if (!in.walk_owned) {
        return RetryRung::kNone;
    }
    if (unused(RetryRung::kAlgebra)) {
        return RetryRung::kAlgebra;
    }
    // R4 only after a dependent-blocker or zero-motion termination, and only when the raised
    // value differs from the configured one.
    if (unused(RetryRung::kRegularization) && in.dependent_or_zero_motion &&
        retry_regularization(in.primal_regularization) != in.primal_regularization) {
        return RetryRung::kRegularization;
    }
    return RetryRung::kNone;
}

bool subproblem_failure_at_feasible_point_applies(QpStatus qp_status, bool feasible) {
    return (qp_status == QpStatus::kNumericalError || qp_status == QpStatus::kIterationLimit) &&
           feasible;
}

} // namespace hven::detail

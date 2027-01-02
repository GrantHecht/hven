// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

#pragma once

// numeric_refusal.h -- a factorization refused for the NUMBERS of its matrix, told apart from a
// backend that failed.
// Internal: not in the installed set, and consumers never catch the type (it is a BackendError).
//
// The two are answered differently. A refused matrix is a fact about the subproblem at hand: the
// equality basis gives its split up, and the SQP driver's inner boundary takes the QP subproblem
// for a failed one (sqp/inner_boundary.cpp). A backend that failed leaves the solve.
//
// NumericRefusal derives from BackendError, so that every place that handles a BackendError goes on
// handling it. Whoever tells them apart names the derived type FIRST.

#include <hven/core/errors.h>
#include <hven/detail/kkt/kkt_factorization.h>
#include <hven/linear/symmetric_factor.h>

namespace hven::detail {

/// Thrown by factorize_checked() where refused_for_its_numbers() holds of the outcome.
class NumericRefusal final : public BackendError {
  public:
    using BackendError::BackendError;
};

/// Of what a factorize() of `factor` returned, and of nothing else: in a solve the same
/// backend code can mean that memory was refused. Which codes these are is computation_info_of()'s
/// to say, for every engine.
inline bool refused_for_its_numbers(const linear::SymmetricFactor &factor,
                                    const linear::FactorizeOutcome &outcome) {
    return outcome.status != linear::FactorizeOutcome::Status::kOk &&
           computation_info_of(factor, outcome.backend_code) == Eigen::NumericalIssue;
}

} // namespace hven::detail

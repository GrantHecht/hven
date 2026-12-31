// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

#pragma once

// non_finite_values.h -- the refusal of a matrix with a NaN or an infinite entry.
//
// No backend is given such a matrix: what a sparse backend does with one is not
// defined. SymmetricFactor looks at the values it would hand over, after every
// scale and shift of its own, and answers with the code below.

#include <limits>

#include <hven/core/errors.h>

namespace hven::linear::detail {

/// @brief FactorizeOutcome::backend_code of that refusal: no backend was called, no
///        numerics. INT_MIN + 3, beside kDenseSingular (symmetric_factor.h), a value
///        neither backend returns as a status. Like it a refusal of the NUMBERS,
///        not a failure of a backend.
inline constexpr int kNonFiniteValues = std::numeric_limits<int>::min() + 3;

/// @brief Thrown by SymmetricFactor::factorize() when the analysis that analyze() of a
///        non-finite matrix left owed fails: a BackendError with the text analyze() gives.
class OwedAnalysisFailure final : public BackendError {
  public:
    using BackendError::BackendError;
};

} // namespace hven::linear::detail

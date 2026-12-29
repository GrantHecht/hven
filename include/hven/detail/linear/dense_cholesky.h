// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

#pragma once

/// @file
/// @brief Dense Cholesky factorization through the platform LAPACK: the upper triangular factor
///        of a symmetric positive definite matrix, in place, column-major.
///
/// Intel MKL's LAPACKE on Linux/Windows; on Apple the LAPACKE-compatible shim over Accelerate's
/// f77 LAPACK (hven/detail/linear/lapacke_shim.h). Eigen's own decompositions are not used (by
/// project policy they are scaffolding only).
///
/// No counters and no verdicts: the function reports LAPACK's info code; what a nonzero info means
/// is the caller's policy.

#include <hven/core/types.h>

namespace hven::linear {

// THREADS: a count >= 1 is applied to the call (MKL's thread-local override, restored on
// return; on Accelerate the count is accepted and applied to nothing, as everywhere else in
// hven::linear); 0 leaves the process setting alone.

/// @brief The Cholesky factor of the symmetric matrix @p a, of which only the UPPER triangle is
/// read: in place, column-major, the upper triangle holds the factor R with a = R'R.
/// @return LAPACK's info: 0 on success, > 0 the order of the minor that is not positive definite,
///         < 0 for an illegal argument.
/// @throws std::invalid_argument when @p a is not square or @p threads is negative.
int dense_cholesky(MatRef a, int threads);

} // namespace hven::linear

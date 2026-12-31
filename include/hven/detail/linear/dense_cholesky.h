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
/// No counters. dense_cholesky() gives no verdict: it reports LAPACK's info code, and what a
/// nonzero info means is the caller's policy. scaled_definite_beyond() gives a verdict: whether
/// the scaled, shifted matrix is factorized.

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

/// @brief Whether S - t I is factorized by dense_cholesky(), where D = diag(a),
///        S = D^(-1/2) a D^(-1/2) and t = margin + n (n + 5) u, u = 2^-53.
///        Only the UPPER triangle of @p a is read and destroyed.
/// @return True if S - t I is factorized. Else false: n >= 1 and a diagonal entry is not finite
///         or not > 0, margin is not finite or < 0, t is not < 1, a scaled off-diagonal entry
///         is not < 1 in magnitude (a NaN included), LAPACK's info is not 0, or a diagonal
///         entry of the factor is not finite and > 0. True for n = 0 with a good margin.
/// A true answer shows that the smallest eigenvalue of S exceeds @p margin: by the usual error
/// bound; a library's blocked code is not proved to keep it.
/// @throws std::invalid_argument as dense_cholesky().
bool scaled_definite_beyond(MatRef a, double margin, int threads);

} // namespace hven::linear

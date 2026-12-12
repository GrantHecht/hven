// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

#pragma once

/// @file
/// @brief Dense spectral decompositions through the platform LAPACK: the full symmetric
///        eigen-decomposition and the singular value decomposition with right singular
///        vectors.
///
/// The thin LAPACK-backed helper the SQP restoration certificate's small-problem tier uses
/// (hven/detail/sqp/globalization/second_order_certificate.h): a rank-revealing decomposition of a
/// few constraint rows and the spectrum of a reduced operator, at sizes up to the engine's
/// dense threshold. Intel MKL's LAPACKE on Linux/Windows; on Apple the LAPACKE-compatible shim
/// over Accelerate's f77 LAPACK (hven/detail/linear/lapacke_shim.h). Eigen's own
/// decompositions are not used (project ruling: they are scaffolding only).
///
/// No counters and no verdicts: each function reports LAPACK's info code and fills its outputs
/// only on success; what a spectrum means is the caller's policy.
///
/// Internal: only the restoration certificate (src/sqp/globalization/second_order_certificate.cpp),
/// the walk's metric-free independence test (src/qp/walk/dense_independence.cpp) and
/// dense_spectral.cpp include it; no public header does.

#include <hven/core/types.h>

namespace hven::linear {

// THREADS: a count >= 1 is applied to the call (MKL's thread-local override, restored on
// return; on Accelerate the count is accepted and applied to nothing, as everywhere else in
// hven::linear); 0 leaves the process setting alone.

/// @brief All eigenvalues (ascending) and an orthonormal set of eigenvectors (columns of
///        @p vectors) of the symmetric matrix @p a, of which only the UPPER triangle is read.
/// @return LAPACK's info: 0 on success (outputs filled), > 0 when the QR iteration failed to
///         converge, < 0 for an illegal argument; on nonzero info the outputs are untouched.
/// @throws std::invalid_argument when @p a is not square or @p threads is negative.
int dense_symmetric_eigen(ConstMatRef a, Vec &values, Mat &vectors, int threads);

/// @brief The singular values (descending) and the full n x n matrix of right singular vectors
///        (columns of @p right, so its trailing columns past the numerical rank span the null
///        space) of the m x n matrix @p a. m == 0 gives no values and the identity.
/// @return LAPACK's info, as dense_symmetric_eigen.
/// @throws std::invalid_argument when @p threads is negative.
int dense_svd_right(ConstMatRef a, Vec &singular_values, Mat &right, int threads);

/// @brief The singular values only (descending) of the m x n matrix @p a (no vectors; LAPACK
///        reduces a tall matrix by QR first). An empty matrix gives no values.
/// @return LAPACK's info, as dense_symmetric_eigen.
/// @throws std::invalid_argument when @p threads is negative.
int dense_singular_values(ConstMatRef a, Vec &singular_values, int threads);

} // namespace hven::linear

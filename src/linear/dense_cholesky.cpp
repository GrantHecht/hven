// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// dense_cholesky.cpp -- hven/detail/linear/dense_cholesky.h: LAPACK dpotrf behind one function.
// Backend routing as dense_spectral.cpp: MKL's LAPACKE, or the Accelerate shim where
// HVEN_USE_ACCELERATE_LAPACK is defined.

#include <cmath>
#include <cstddef>
#include <stdexcept>
#include <vector>

#include <fmt/format.h>

#include <hven/detail/linear/dense_cholesky.h>
#include <hven/detail/linear/thread_scope.h>

#ifdef HVEN_TESTING
#include <hven/detail/linear/fault_injection.h>
#endif

#ifdef HVEN_USE_ACCELERATE_LAPACK
#include <hven/detail/linear/lapacke_shim.h>
using hven::linear::detail::lapack_int;
using hven::linear::detail::LAPACKE_dpotrf;
#else
#include <mkl_lapacke.h>
#endif

namespace hven::linear {

int dense_cholesky(MatRef a, int threads) {
    if (a.rows() != a.cols()) {
        throw std::invalid_argument(
            fmt::format("dense_cholesky: matrix must be square, got {}x{}", a.rows(), a.cols()));
    }
    if (threads < 0) {
        throw std::invalid_argument(
            fmt::format("dense_cholesky: threads must be >= 0, got {}", threads));
    }
    const auto n = static_cast<lapack_int>(a.rows());
    if (n == 0) {
        return 0;
    }
#ifdef HVEN_TESTING
    detail::testing::DenseCholeskyObserver::recorded = true;
    detail::testing::DenseCholeskyObserver::last_threads = threads;
#endif
    const detail::MklThreadScope scope(threads);
    const auto lda = static_cast<lapack_int>(a.outerStride());
    const lapack_int info = LAPACKE_dpotrf(LAPACK_COL_MAJOR, 'U', n, a.data(), lda);
    return static_cast<int>(info);
}

bool scaled_definite_beyond(MatRef a, double margin, int threads) {
    if (a.rows() != a.cols() || threads < 0) {
        (void)dense_cholesky(a, threads); // throws
    }
    const Index n = a.rows();
    if (!(std::isfinite(margin) && margin >= 0.0)) {
        return false;
    }
    if (n == 0) {
        return true;
    }
    const double size = static_cast<double>(n);
    const double shift = margin + size * (size + 5.0) * 0x1p-53;
    if (!(shift < 1.0)) {
        return false;
    }
    for (Index k = 0; k < n; ++k) {
        const double diagonal = a(k, k);
        if (!(std::isfinite(diagonal) && diagonal > 0.0)) {
            return false;
        }
    }
    std::vector<double> scale(static_cast<std::size_t>(n));
    for (Index k = 0; k < n; ++k) {
        scale[static_cast<std::size_t>(k)] = 1.0 / std::sqrt(a(k, k));
    }
    for (Index j = 0; j < n; ++j) {
        const double sj = scale[static_cast<std::size_t>(j)];
        bool inside = true;
        for (Index i = 0; i < j; ++i) {
            const double entry = (a(i, j) * scale[static_cast<std::size_t>(i)]) * sj;
            a(i, j) = entry;
            if (!(std::fabs(entry) < 1.0)) {
                inside = false;
            }
        }
        if (!inside) {
            return false;
        }
        a(j, j) = 1.0 - shift;
    }
    if (dense_cholesky(a, threads) != 0) {
        return false;
    }
    for (Index k = 0; k < n; ++k) {
        const double diagonal = a(k, k);
        if (!(std::isfinite(diagonal) && diagonal > 0.0)) {
            return false;
        }
    }
    return true;
}

} // namespace hven::linear

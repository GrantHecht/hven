// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// dense_cholesky.cpp -- hven/detail/linear/dense_cholesky.h: LAPACK dpotrf behind one function.
// Backend routing as dense_spectral.cpp: MKL's LAPACKE, or the Accelerate shim where
// HVEN_USE_ACCELERATE_LAPACK is defined.

#include <stdexcept>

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

} // namespace hven::linear

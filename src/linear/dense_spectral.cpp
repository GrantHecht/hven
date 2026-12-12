// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// dense_spectral.cpp -- hven/detail/linear/dense_spectral.h: LAPACK dsyev and dgesvd behind two
// functions. Backend routing as dense_symmetric_factor.cpp: MKL's LAPACKE, or the Accelerate
// shim where HVEN_USE_ACCELERATE_LAPACK is defined.

#include <algorithm>
#include <stdexcept>
#include <utility>

#include <fmt/format.h>

#include <hven/detail/linear/dense_spectral.h>
#include <hven/detail/linear/thread_scope.h>

#ifdef HVEN_USE_ACCELERATE_LAPACK
#include <hven/detail/linear/lapacke_shim.h>
using hven::linear::detail::lapack_int;
using hven::linear::detail::LAPACKE_dgesvd;
using hven::linear::detail::LAPACKE_dsyev;
#else
#include <mkl_lapacke.h>
#endif

namespace hven::linear {

int dense_symmetric_eigen(ConstMatRef a, Vec &values, Mat &vectors, int threads) {
    if (a.rows() != a.cols()) {
        throw std::invalid_argument(fmt::format(
            "dense_symmetric_eigen: matrix must be square, got {}x{}", a.rows(), a.cols()));
    }
    if (threads < 0) {
        throw std::invalid_argument(
            fmt::format("dense_symmetric_eigen: threads must be >= 0, got {}", threads));
    }
    const auto n = static_cast<lapack_int>(a.rows());
    if (n == 0) {
        values = Vec(0);
        vectors = Mat(0, 0);
        return 0;
    }
    Mat work = a; // column-major copy; dsyev overwrites it with the eigenvectors
    Vec w(n);
    const detail::MklThreadScope scope(threads);
    const lapack_int info = LAPACKE_dsyev(LAPACK_COL_MAJOR, 'V', 'U', n, work.data(), n, w.data());
    if (info != 0) {
        return static_cast<int>(info);
    }
    values = std::move(w);
    vectors = std::move(work);
    return 0;
}

int dense_svd_right(ConstMatRef a, Vec &singular_values, Mat &right, int threads) {
    if (threads < 0) {
        throw std::invalid_argument(
            fmt::format("dense_svd_right: threads must be >= 0, got {}", threads));
    }
    const auto m = static_cast<lapack_int>(a.rows());
    const auto n = static_cast<lapack_int>(a.cols());
    if (m == 0 || n == 0) {
        singular_values = Vec(0);
        right = Mat::Identity(n, n);
        return 0;
    }
    Mat work = a;
    Vec s(std::min(m, n));
    Mat vt(n, n);
    Vec superb(std::max<lapack_int>(1, std::min(m, n) - 1));
    double u_dummy = 0.0;
    const detail::MklThreadScope scope(threads);
    const lapack_int info = LAPACKE_dgesvd(LAPACK_COL_MAJOR, 'N', 'A', m, n, work.data(), m,
                                           s.data(), &u_dummy, 1, vt.data(), n, superb.data());
    if (info != 0) {
        return static_cast<int>(info);
    }
    singular_values = std::move(s);
    right = vt.transpose();
    return 0;
}

int dense_singular_values(ConstMatRef a, Vec &singular_values, int threads) {
    if (threads < 0) {
        throw std::invalid_argument(
            fmt::format("dense_singular_values: threads must be >= 0, got {}", threads));
    }
    const auto m = static_cast<lapack_int>(a.rows());
    const auto n = static_cast<lapack_int>(a.cols());
    if (m == 0 || n == 0) {
        singular_values = Vec(0);
        return 0;
    }
    Mat work = a;
    Vec s(std::min(m, n));
    Vec superb(std::max<lapack_int>(1, std::min(m, n) - 1));
    double u_dummy = 0.0;
    double vt_dummy = 0.0;
    const detail::MklThreadScope scope(threads);
    const lapack_int info = LAPACKE_dgesvd(LAPACK_COL_MAJOR, 'N', 'N', m, n, work.data(), m,
                                           s.data(), &u_dummy, 1, &vt_dummy, 1, superb.data());
    if (info != 0) {
        return static_cast<int>(info);
    }
    singular_values = std::move(s);
    return 0;
}

} // namespace hven::linear

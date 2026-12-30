// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// The dense Cholesky helper: a known factor, an indefinite matrix and an empty one.

#include <cmath>
#include <limits>
#include <stdexcept>
#include <vector>

#include <gtest/gtest.h>

#include <hven/core/types.h>
#include <hven/detail/linear/dense_cholesky.h>

// MKL's own thread state, for the call-scoped-thread-count pin at the bottom of
// this file. On Apple the dense path's LAPACK is Accelerate's, which exposes no
// restorable thread-local equivalent -- that pin is UNOBSERVED there and does
// not compile.
#ifndef HVEN_USE_ACCELERATE_LAPACK
#include <mkl_service.h>

#include "support/mkl_threading.h"
#endif

namespace {

using hven::Mat;
using namespace hven::linear;

TEST(DenseCholesky, AKnownMatrixGivesItsFactor) {
    Mat a(3, 3);
    a << 4.0, 2.0, -6.0, 2.0, 17.0, 17.0, -6.0, 17.0, 83.0;
    EXPECT_EQ(dense_cholesky(a, 0), 0);
    EXPECT_DOUBLE_EQ(a(0, 0), 2.0);
    EXPECT_DOUBLE_EQ(a(0, 1), 1.0);
    EXPECT_DOUBLE_EQ(a(0, 2), -3.0);
    EXPECT_DOUBLE_EQ(a(1, 1), 4.0);
    EXPECT_DOUBLE_EQ(a(1, 2), 5.0);
    EXPECT_DOUBLE_EQ(a(2, 2), 7.0);
}

TEST(DenseCholesky, AnIndefiniteMatrixIsRefused) {
    Mat a(3, 3);
    a << 1.0, 0.0, 0.0, 0.0, -1.0, 0.0, 0.0, 0.0, 1.0;
    EXPECT_GT(dense_cholesky(a, 0), 0);
}

TEST(DenseCholesky, NoRowsIsGood) {
    Mat a(0, 0);
    EXPECT_EQ(dense_cholesky(a, 0), 0);
}

TEST(DenseCholesky, ScaledDefiniteBeyondSeesTheSmallestEigenvalue) {
    const double c = 1.0 - 0x1p-10;
    const auto definite = [c](double first, double second, double margin) {
        Mat a(2, 2);
        a << first, c, c, second;
        return scaled_definite_beyond(a, margin, 0);
    };
    // S has eigenvalues 1 +- c, the smaller 2^-10.
    EXPECT_TRUE(definite(0x1p20, 0x1p-20, 0x1p-11));
    EXPECT_FALSE(definite(0x1p20, 0x1p-20, 0x1p-10 + 0x1p-20));
    EXPECT_TRUE(definite(1.0, 1.0, 0x1p-11));
    EXPECT_FALSE(definite(1.0, 1.0, 0x1p-10 + 0x1p-20));
}

TEST(DenseCholesky, ScaledDefiniteBeyondScalesOutOfTheRangeOfAProduct) {
    const auto definite = [](double d, double margin) {
        Mat a(2, 2);
        a << d, d / 2.0, d / 2.0, d;
        return scaled_definite_beyond(a, margin, 0);
    };
    // S has eigenvalues 3/2 and 1/2.
    EXPECT_TRUE(definite(1e-310, 0.25));
    EXPECT_FALSE(definite(1e-310, 0.75));
    EXPECT_TRUE(definite(1e308, 0.25));
    EXPECT_FALSE(definite(1e308, 0.75));

    Mat a(2, 2);
    a << 1e300, 0.0, 0.0, 1e-300;
    EXPECT_TRUE(scaled_definite_beyond(a, 0.5, 0));
}

// Every pivot of a in its own order is 1, yet S is nearly singular.
TEST(DenseCholesky, ScaledDefiniteBeyondSeesWhatThePivotsDoNot) {
    constexpr int n = 20;
    Mat r = Mat::Identity(n, n);
    for (int i = 0; i < n; ++i) {
        for (int j = i + 1; j < n; ++j) {
            r(i, j) = -1.0;
        }
    }
    const Mat a = r.transpose() * r;
    Mat chol = a;
    EXPECT_EQ(dense_cholesky(chol, 0), 0);
    for (int k = 0; k < n; ++k) {
        EXPECT_NEAR(chol(k, k) * chol(k, k), 1.0, 1e-12);
    }
    std::vector<double> x(n);
    for (int i = 0; i + 1 < n; ++i) {
        x[i] = std::ldexp(1.0, n - 1 - i);
    }
    x[n - 1] = 2.0;
    std::vector<double> rx(n, 0.0);
    for (int i = 0; i < n; ++i) {
        for (int j = 0; j < n; ++j) {
            rx[i] += r(i, j) * x[j];
        }
    }
    for (int i = 0; i + 1 < n; ++i) {
        EXPECT_EQ(rx[i], 0.0);
    }
    EXPECT_EQ(rx[n - 1], 2.0);
    double numerator = 0.0;
    double denominator = 0.0;
    for (int i = 0; i < n; ++i) {
        denominator += a(i, i) * x[i] * x[i];
        for (int j = 0; j < n; ++j) {
            numerator += x[i] * a(i, j) * x[j];
        }
    }
    // R x = 2 e_last, so x'ax = 4 and x'Dx > 2^38: 4 / 2^38 = 2^-36 < 1e-8.
    EXPECT_NEAR(numerator, 4.0, 1e-12);
    EXPECT_LT(numerator / denominator, 1e-8);
    Mat s = a;
    EXPECT_FALSE(scaled_definite_beyond(s, 1e-8, 1));
}

TEST(DenseCholesky, ScaledDefiniteBeyondRefusesWhatIsNotPositiveDefinite) {
    const double nan = std::numeric_limits<double>::quiet_NaN();
    const double inf = std::numeric_limits<double>::infinity();
    {
        Mat a(2, 2);
        a << 1.0, nan, nan, 1.0;
        EXPECT_FALSE(scaled_definite_beyond(a, 0.0, 0));
    }
    {
        Mat a(2, 2);
        a << 1.0, inf, inf, 1.0;
        EXPECT_FALSE(scaled_definite_beyond(a, 0.0, 0));
    }
    const auto diagonal = [&](double d) {
        Mat a(2, 2);
        a << d, 0.0, 0.0, 1.0;
        return scaled_definite_beyond(a, 0.0, 0);
    };
    EXPECT_FALSE(diagonal(0.0));
    EXPECT_FALSE(diagonal(-1.0));
    EXPECT_FALSE(diagonal(nan));
    const auto margin = [&](double m) {
        Mat a(2, 2);
        a.setIdentity();
        return scaled_definite_beyond(a, m, 0);
    };
    EXPECT_FALSE(margin(nan));
    EXPECT_FALSE(margin(-1.0));
    EXPECT_FALSE(margin(inf));
    EXPECT_FALSE(margin(1.0));
    Mat empty(0, 0);
    EXPECT_TRUE(scaled_definite_beyond(empty, 0.0, 0));
}

TEST(DenseCholesky, WrongArgumentsAreRefused) {
    Mat square(2, 2);
    square.setIdentity();
    Mat wide(2, 3);
    wide.setZero();
    EXPECT_THROW((void)dense_cholesky(wide, 0), std::invalid_argument);
    EXPECT_THROW((void)dense_cholesky(square, -1), std::invalid_argument);
}

#ifndef HVEN_USE_ACCELERATE_LAPACK
// The other half of the call-scoped promise: hven undoes exactly what it did, so a caller's own
// thread-local MKL override is what is in force before and after dense_cholesky. The override (3)
// is distinct from both the backend default (0) and the count asked for (2), so an implementation
// that restored a hardcoded 0 fails instead of passing.
//
// On Accelerate the count is applied to nothing -- UNOBSERVED -- so this half does not compile
// there rather than being weakened to pass.
TEST(DenseCholesky, AThreadCountIsRestoredAfterTheCall) {
    HVEN_SKIP_IF_MKL_SEQUENTIAL();
    constexpr int kCallerOverride = 3;
    const int entry = mkl_set_num_threads_local(kCallerOverride);

    Mat a(3, 3);
    a << 4.0, 2.0, -6.0, 2.0, 17.0, 17.0, -6.0, 17.0, 83.0;
    const int before = mkl_get_max_threads();
    EXPECT_EQ(before, kCallerOverride) << "the caller's own override is what is in force going in";
    EXPECT_EQ(dense_cholesky(a, 2), 0);
    EXPECT_EQ(mkl_get_max_threads(), before)
        << "hven's call-scoped thread count must restore the caller's own thread-local override";
    EXPECT_EQ(mkl_set_num_threads_local(0), kCallerOverride)
        << "read the other way MKL exposes it: the setter returns what it replaced";

    mkl_set_num_threads_local(entry);
}
#endif

} // namespace

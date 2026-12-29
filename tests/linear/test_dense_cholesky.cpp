// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// The dense Cholesky helper: a known factor, an indefinite matrix and an empty one.

#include <stdexcept>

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

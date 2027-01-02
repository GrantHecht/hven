// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// What a factorization's code means: computation_info_of() for every code the build's sparse
// solver can return, hven's own sentinels and codes nobody knows. The table is written out per
// solver, because the same number means different things to different solvers.

#include <limits>
#include <vector>

#include <gtest/gtest.h>

#include <hven/detail/kkt/kkt_factorization.h>
#include <hven/detail/linear/factor_session.h>
#include <hven/detail/linear/non_finite_values.h>

#if defined(__APPLE__)
#include <Accelerate/Accelerate.h>
#endif

namespace {

using hven::detail::computation_info_of;
using hven::linear::detail::FailureClass;

struct Row {
    int code;
    Eigen::ComputationInfo info;
};

constexpr auto kNumbers = Eigen::NumericalIssue;
constexpr auto kFailed = Eigen::InvalidInput;

// The codes of the build's sparse solver, success aside.
std::vector<Row> solver_rows() {
#if defined(__APPLE__)
    return {{SparseFactorizationFailed, kNumbers},
            {SparseMatrixIsSingular, kNumbers},
            {SparseInternalError, kFailed},
            {SparseParameterError, kFailed},
            {SparseStatusReleased, kFailed}};
#else
    // MKL Pardiso's documented error codes, -1 to -15. Zero or near-zero pivots are -4 and -7.
    return {{-1, kFailed},  {-2, kFailed},  {-3, kFailed},  {-4, kNumbers}, {-5, kFailed},
            {-6, kFailed},  {-7, kNumbers}, {-8, kFailed},  {-9, kFailed},  {-10, kFailed},
            {-11, kFailed}, {-12, kFailed}, {-13, kFailed}, {-14, kFailed}, {-15, kFailed}};
#endif
}

const std::vector<int> kUnknownCodes = {
    1, 4, 7, -1000, std::numeric_limits<int>::max(), std::numeric_limits<int>::min() + 4};

// A factor as the KKT layer holds one, on the build's solver.
const hven::linear::SymmetricFactor &build_factor() {
    static const hven::linear::SymmetricFactor factor{hven::linear::SymmetricFactor::Options{}};
    return factor;
}

TEST(FactorFailureClass, EveryCodeOfTheSolverReadsAsItAlwaysHas) {
    EXPECT_EQ(computation_info_of(build_factor(), 0), Eigen::Success);
    for (const Row &row : solver_rows()) {
        SCOPED_TRACE(row.code);
        EXPECT_EQ(computation_info_of(build_factor(), row.code), row.info);
        EXPECT_EQ(hven::linear::detail::platform_backend().failure_class(row.code),
                  row.info == kNumbers ? FailureClass::kNumericalRefusal
                                       : FailureClass::kBackendError);
    }
}

TEST(FactorFailureClass, ACodeNobodyKnowsIsAFailureOfTheSolver) {
    for (const int code : kUnknownCodes) {
        SCOPED_TRACE(code);
        EXPECT_EQ(computation_info_of(build_factor(), code), kFailed);
        EXPECT_EQ(hven::linear::detail::platform_backend().failure_class(code),
                  FailureClass::kBackendError);
    }
}

// Not the solver's codes, so the same on every platform.
TEST(FactorFailureClass, HvensOwnCodes) {
    EXPECT_EQ(computation_info_of(build_factor(), hven::linear::kDenseSingular), kNumbers);
    EXPECT_EQ(computation_info_of(build_factor(), hven::linear::detail::kNonFiniteValues),
              kNumbers);
    EXPECT_EQ(computation_info_of(build_factor(), hven::linear::kDenseFallbackAnalyzeFailed),
              kFailed);
}

} // namespace

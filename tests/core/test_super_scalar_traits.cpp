// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// super_scalar_traits.h: a Matrix whose Scalar is an Eigen::Array<double, W, 1> takes
// coefficient-wise functions, as consumers of hven use it. Without the registrations there this
// file does not compile; each lane is also checked against the <cmath> value.

#include <cmath>

#include <Eigen/Core>
#include <gtest/gtest.h>

#include <hven/detail/core/super_scalar_traits.h>

namespace {

template <int W> void check_functions() {
    using Lanes = Eigen::Array<double, W, 1>;
    constexpr int kRows = 3;
    Eigen::Matrix<Lanes, kRows, 1> x;
    for (int i = 0; i < kRows; ++i) {
        for (int k = 0; k < W; ++k) {
            // Distinct values inside (0, 1), in the domain of all four functions.
            x[i][k] = (i * W + k + 1.0) / (kRows * W + 1.0);
        }
    }

    const Eigen::Matrix<Lanes, kRows, 1> root = x.cwiseSqrt();
    const Eigen::Matrix<Lanes, kRows, 1> arcsine = x.array().asin().matrix();
    const Eigen::Matrix<Lanes, kRows, 1> arccosine = x.array().acos().matrix();
    const Eigen::Matrix<Lanes, kRows, 1> sine = x.array().sin().matrix();

    for (int i = 0; i < kRows; ++i) {
        for (int k = 0; k < W; ++k) {
            SCOPED_TRACE(::testing::Message() << "width " << W << " row " << i << " lane " << k);
            const double v = x[i][k];
            EXPECT_DOUBLE_EQ(root[i][k], std::sqrt(v));
            EXPECT_NEAR(arcsine[i][k], std::asin(v), 1e-14);
            EXPECT_NEAR(arccosine[i][k], std::acos(v), 1e-14);
            EXPECT_NEAR(sine[i][k], std::sin(v), 1e-14);
        }
    }
}

TEST(SuperScalarTraits, FunctionsOfAMatrixOfArrays) {
    check_functions<2>();
    check_functions<4>();
    check_functions<8>();
}

} // namespace

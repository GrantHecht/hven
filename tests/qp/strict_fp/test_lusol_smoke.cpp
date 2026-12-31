// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// The vendored sparse LU (dep/lusol-cpp, lusol::Factorization) is reachable from hven's build:
// a tiny sparse matrix is factorized, solved and its rank read back. The QP kernel's basis layer
// will factor its working matrix through this class; this test only proves the dependency is
// wired (headers, the static library, the strict floating-point regime it shares with the
// kernel's certificate code), not anything about the kernel.
//
// Compiled strict floating-point (tests/qp/CMakeLists.txt; cmake/hven_strict_fp.cmake), like the
// library it calls: the residual below is formed with one IEEE operation at a time.

#include <cmath>
#include <cstdint>
#include <span>
#include <vector>

#include <gtest/gtest.h>
#include <lusol/lusol.hpp>

#if defined(__clang__)
#pragma float_control(precise, on)
#pragma clang fp contract(off)
#pragma clang fp reassociate(off)
#endif

namespace {

using I = std::int32_t;

// A small matrix in compressed sparse columns, kept with its storage.
struct Csc {
    lusol::Index rows = 0;
    lusol::Index cols = 0;
    std::vector<I> start;
    std::vector<I> row;
    std::vector<double> value;

    lusol::CscView<I> view() const { return {rows, cols, start, row, value}; }

    // max_i |(A x - b)_i|.
    double residual(std::span<const double> x, std::span<const double> b) const {
        std::vector<double> r(b.begin(), b.end());
        for (lusol::Index j = 0; j < cols; ++j) {
            for (I t = start[j]; t < start[j + 1]; ++t) {
                r[row[t]] -= value[t] * x[j];
            }
        }
        double big = 0.0;
        for (const double v : r) {
            big = std::fmax(big, std::fabs(v));
        }
        return big;
    }
};

// [ 4  0  1  0 ]
// [ 1  3  0  0 ]
// [ 0  1  5  2 ]
// [ 0  0  1  6 ]  nonsingular, 9 entries.
Csc nonsingular_4x4() {
    return Csc{4,
               4,
               {0, 2, 4, 7, 9},
               {0, 1, 1, 2, 0, 2, 3, 2, 3},
               {4.0, 1.0, 3.0, 1.0, 1.0, 5.0, 1.0, 2.0, 6.0}};
}

// The same first three columns, the fourth = column 0 + column 1: rank 3.
Csc singular_4x4() {
    return Csc{4,
               4,
               {0, 2, 4, 7, 10},
               {0, 1, 1, 2, 0, 2, 3, 0, 1, 2},
               {4.0, 1.0, 3.0, 1.0, 1.0, 5.0, 1.0, 4.0, 4.0, 1.0}};
}

TEST(LusolSmoke, FactorizesSolvesAndReportsFullRank) {
    const Csc a = nonsingular_4x4();
    lusol::Options options;
    options.pivoting = lusol::Pivoting::kRook; // rank-revealing
    lusol::Factorization lu(options);

    ASSERT_EQ(lu.factorize(a.view()), lusol::FactorStatus::kOk);
    EXPECT_EQ(lu.rank(), 4);
    EXPECT_EQ(lu.statistics().rank, 4);
    EXPECT_TRUE(lu.singularities().empty());

    // b = A * (1, -2, 3, 0.5).
    const std::vector<double> b{7.0, -5.0, 14.0, 6.0};
    std::vector<double> x(4, 0.0);
    const lusol::SolveInfo info = lu.solve(b, x);
    EXPECT_EQ(info.residual, 0.0); // nothing lies beyond the rank
    EXPECT_LE(a.residual(x, b), 1e-14);
    EXPECT_NEAR(x[0], 1.0, 1e-14);
    EXPECT_NEAR(x[1], -2.0, 1e-14);
    EXPECT_NEAR(x[2], 3.0, 1e-14);
    EXPECT_NEAR(x[3], 0.5, 1e-14);
}

TEST(LusolSmoke, ReportsTheRankOfASingularMatrix) {
    const Csc a = singular_4x4();
    lusol::Options options;
    options.pivoting = lusol::Pivoting::kRook;
    lusol::Factorization lu(options);

    ASSERT_EQ(lu.factorize(a.view()), lusol::FactorStatus::kSingular);
    EXPECT_EQ(lu.rank(), 3);
    EXPECT_EQ(lu.statistics().rank, 3);
    ASSERT_EQ(lu.singularities().size(), 1U);

    // A consistent right-hand side (b = A * (1, 1, 1, 0)): the solve matches it to rounding.
    const std::vector<double> b{5.0, 4.0, 6.0, 1.0};
    std::vector<double> x(4, 0.0);
    const lusol::SolveInfo info = lu.solve(b, x);
    EXPECT_LE(info.residual, 1e-14);
    EXPECT_LE(a.residual(x, b), 1e-14);
}

} // namespace

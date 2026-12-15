// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// ExactSum (detail/qp/walk/exact_sum.h): the exactly-evaluated sum of binary64 products the Farkas
// verifier reads a coefficient's sign from. These tests are also the proof that the implementing TU
// really is compiled strict: under reassociation or contraction the error-free transformations
// collapse and the cancellation tests below fail.

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <limits>
#include <random>
#include <vector>

#include <gtest/gtest.h>

#include <hven/detail/qp/walk/exact_sum.h>

using hven::detail::ExactSign;
using hven::detail::ExactSum;

namespace {
constexpr double kInf = std::numeric_limits<double>::infinity();
} // namespace

TEST(ExactSum, EmptyAndZeroTermsAreExactlyZero) {
    ExactSum s;
    EXPECT_EQ(s.sign(), ExactSign::kZero);
    s.add_product(0.0, 5.0);
    s.add_product(3.0, 0.0);
    s.add(0.0);
    EXPECT_EQ(s.sign(), ExactSign::kZero);
    EXPECT_EQ(s.components(), 0u);
}

// Naive summation: (1e16 + 1) - 1e16 == 0 in binary64, the exact sum is 1.
TEST(ExactSum, ACancellationNaiveSummationGetsWrong) {
    volatile double big = 1e16;
    volatile double one = 1.0;
    const double naive = (big + one) - big;
    ASSERT_EQ(naive, 0.0) << "premise: the naive sum loses the 1";
    ExactSum s;
    s.add(1e16);
    s.add(1.0);
    s.add(-1e16);
    EXPECT_EQ(s.sign(), ExactSign::kPositive);
    ExactSum t;
    t.add_product(1e16, 1.0);
    t.add_product(1.0, 1.0);
    t.add_product(-1e16, 1.0);
    EXPECT_EQ(t.sign(), ExactSign::kPositive);
}

// (1 + 2^-30)(1 - 2^-30) = 1 - 2^-60 is not a double; the rounded product is 1. Minus 1, the exact
// sum is -2^-60 (relative size far below 2^-53 of the 1), which only the error term carries.
TEST(ExactSum, AProductsRoundingErrorDecidesTheSign) {
    const double a = 1.0 + 0x1p-30;
    const double y = 1.0 - 0x1p-30;
    volatile double p = a * y;
    ASSERT_EQ(p, 1.0);
    ExactSum s;
    s.add_product(a, y);
    s.add(-1.0);
    EXPECT_EQ(s.sign(), ExactSign::kNegative);
    ExactSum u;
    u.add_product(a, y);
    u.add_product(-1.0, 1.0);
    u.add_product(0x1p-60, 1.0);
    EXPECT_EQ(u.sign(), ExactSign::kZero);
}

// A nonzero result of size 2^-53 and 2^-106 relative to the terms that cancelled around it.
TEST(ExactSum, ExactNonzeroResultsAtRoundingScale) {
    for (const double tiny : {0x1p-53, 0x1p-106, 0x1p-200}) {
        ExactSum s;
        s.add(1.0);
        s.add(tiny);
        s.add(-1.0);
        EXPECT_EQ(s.sign(), ExactSign::kPositive) << tiny;
        ExactSum n;
        n.add(-1.0);
        n.add(-tiny);
        n.add(1.0);
        EXPECT_EQ(n.sign(), ExactSign::kNegative) << tiny;
    }
}

TEST(ExactSum, UnderflowRangeProductsAreRefused) {
    {
        ExactSum s;
        s.add_product(1e-200, 1e-200); // underflows to 0 although the factors are nonzero
        EXPECT_EQ(s.sign(), ExactSign::kRefused);
    }
    {
        ExactSum s;
        s.add_product(0x1p-500, 0x1p-470); // 2^-970 < 2^-960: the error term is not representable
        EXPECT_TRUE(s.refused());
    }
    {
        ExactSum s;
        s.add_product(0x1p-500, 0x1p-460); // exactly 2^-960: the boundary is admitted
        EXPECT_EQ(s.sign(), ExactSign::kPositive);
    }
}

TEST(ExactSum, NonFiniteTermsAndOverflowAreRefusedAndStayRefused) {
    ExactSum s;
    s.add(kInf);
    EXPECT_EQ(s.sign(), ExactSign::kRefused);
    s.add(1.0);
    s.add(-kInf);
    EXPECT_EQ(s.sign(), ExactSign::kRefused);
    s.clear();
    EXPECT_EQ(s.sign(), ExactSign::kZero);

    ExactSum nan;
    nan.add(std::numeric_limits<double>::quiet_NaN());
    EXPECT_TRUE(nan.refused());

    ExactSum prod;
    prod.add_product(1e200, 1e200);
    EXPECT_TRUE(prod.refused());

    ExactSum partial; // each term finite, the running sum overflows
    partial.add(1.7e308);
    partial.add(1.7e308);
    EXPECT_TRUE(partial.refused());

    ExactSum nf;
    nf.add_product(kInf, 1.0);
    EXPECT_TRUE(nf.refused());
}

// Terms that sum to exactly zero (each product has its negation somewhere in the list), summed in
// many random orders: always exactly zero; one extra 2^-300 turns every order positive.
TEST(ExactSum, TheResultIsOrderIndependent) {
    std::mt19937_64 rng(20261209);
    std::uniform_real_distribution<double> mant(1.0, 2.0);
    std::uniform_int_distribution<int> expo(-40, 40);
    std::bernoulli_distribution coin(0.5);
    for (int trial = 0; trial < 200; ++trial) {
        std::vector<std::pair<double, double>> terms;
        const int pairs = 1 + static_cast<int>(rng() % 12);
        for (int k = 0; k < pairs; ++k) {
            const double a = std::ldexp(mant(rng), expo(rng)) * (coin(rng) ? 1.0 : -1.0);
            const double y = std::ldexp(mant(rng), expo(rng));
            terms.emplace_back(a, y);
            terms.emplace_back(-a, y);
        }
        for (int order = 0; order < 8; ++order) {
            std::shuffle(terms.begin(), terms.end(), rng);
            ExactSum s;
            for (const auto &[a, y] : terms) {
                s.add_product(a, y);
            }
            ASSERT_EQ(s.sign(), ExactSign::kZero) << "trial " << trial;
            s.add(0x1p-300);
            ASSERT_EQ(s.sign(), ExactSign::kPositive) << "trial " << trial;
        }
    }
}

// An independent oracle: factors that are 53-bit integers times a common power of two have products
// that are integers times a common power of two, summed exactly in __int128 (|product| < 2^106,
// at most 8 terms). The sign must agree, with nearly cancelling sets included.
TEST(ExactSum, SignAgreesWithAnIntegerOracle) {
    std::mt19937_64 rng(7);
    const std::uint64_t lim = std::uint64_t{1} << 53;
    int zeros = 0;
    int nonzero_small = 0;
    for (int trial = 0; trial < 20000; ++trial) {
        const int nt = 2 + static_cast<int>(rng() % 7);
        std::vector<std::pair<double, double>> in;
        __int128 total = 0;
        for (int k = 0; k < nt; ++k) {
            const auto ma =
                static_cast<std::int64_t>(rng() % lim) - static_cast<std::int64_t>(lim / 2);
            const auto my =
                static_cast<std::int64_t>(rng() % lim) - static_cast<std::int64_t>(lim / 2);
            in.emplace_back(std::ldexp(static_cast<double>(ma), -52),
                            std::ldexp(static_cast<double>(my), -52));
            total += static_cast<__int128>(ma) * my;
        }
        // Half the trials: append the exact negation of every product (total 0), and a quarter of
        // all trials then add one unit of the product grid, 2^-104, so the sum is exactly 1 unit
        // against terms of magnitude up to 2^2.
        if (trial % 2 == 0) {
            const std::size_t m = in.size();
            for (std::size_t k = 0; k < m; ++k) {
                in.emplace_back(-in[k].first, in[k].second);
            }
            total = 0;
            if (trial % 4 == 0) {
                in.emplace_back(0x1p-104, 1.0);
                total = 1;
            }
        }
        std::shuffle(in.begin(), in.end(), rng);
        ExactSum s;
        for (const auto &[a, y] : in) {
            s.add_product(a, y);
        }
        const ExactSign want = total > 0 ? ExactSign::kPositive
                                         : (total < 0 ? ExactSign::kNegative : ExactSign::kZero);
        ASSERT_EQ(s.sign(), want) << "trial " << trial;
        zeros += total == 0;
        nonzero_small += (total == 1 || total == -1);
    }
    EXPECT_GT(zeros, 1000);
    EXPECT_GT(nonzero_small, 1000);
}

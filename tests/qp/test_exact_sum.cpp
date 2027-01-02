// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// ExactSum (detail/qp/walk/exact_sum.h): the exactly-evaluated sum of binary64 products the Farkas
// verifier reads a coefficient's sign from. These tests are also the proof that the implementing TU
// really is compiled strict: under reassociation or contraction the error-free transformations
// collapse and the cancellation tests below fail.

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstdint>
#include <limits>
#include <random>
#include <vector>

#include <gtest/gtest.h>

#include <hven/detail/qp/walk/exact_sum.h>

using hven::detail::ExactPartsResult;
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

namespace {
std::uint64_t bits_of(double v) { return std::bit_cast<std::uint64_t>(v); }

// The independent reference: round the integer total * 2^k once, to nearest, ties to even, with
// the subnormal quantum 2^-1074 -- all in unsigned __int128 shifts (|total| < 2^127).
double reference_round(__int128 total, int k) {
    if (total == 0) {
        return 0.0;
    }
    const bool neg = total < 0;
    const unsigned __int128 mag =
        neg ? -static_cast<unsigned __int128>(total) : static_cast<unsigned __int128>(total);
    int len = 0;
    for (unsigned __int128 t = mag; t != 0; t >>= 1) {
        ++len;
    }
    const int qe = std::max(len - 53 + k, -1074); // exponent of the result's last place
    const int sh = qe - k;
    unsigned __int128 q = 0;
    if (sh <= 0) {
        q = mag << (-sh);
    } else if (sh < 128) {
        q = mag >> sh;
        const unsigned __int128 rem = mag & ((static_cast<unsigned __int128>(1) << sh) - 1);
        const unsigned __int128 half = static_cast<unsigned __int128>(1) << (sh - 1);
        if (rem > half || (rem == half && (q & 1u) != 0)) {
            ++q;
        }
    } // sh >= 128: |value| < half a quantum, rounds to 0
    const double r = std::ldexp(static_cast<double>(static_cast<std::uint64_t>(q)), qe);
    return neg ? -r : r;
}

double sum_value(std::initializer_list<std::pair<double, double>> terms) {
    hven::detail::ExactAccumulator a;
    for (const auto &[x, y] : terms) {
        a.add_product({x, y});
    }
    return a.value();
}
} // namespace

// ExactAccumulator::value() (v0.2.1, the terminal certificate's exact stationarity reading): the
// exact sum correctly rounded (nearest, ties to even). Terms of 1e16 cancelling to 1, signs both
// ways, a refusal reading NaN, and random cancelling sums against an integer oracle, EQUAL to it.
TEST(ExactAccumulator, ValueIsTheExactSumRounded) {
    using hven::detail::ExactAccumulator;
    ExactAccumulator a;
    EXPECT_EQ(a.value(), 0.0);
    a.add_product({1e16});
    a.add_product({1.0});
    a.add_product({1e16}, /*negate=*/true);
    EXPECT_EQ(a.value(), 1.0);
    a.clear();
    a.add_product({3.0, 0.1});
    a.add_product({0.3}, /*negate=*/true);
    // 3 fl(0.1) - fl(0.3), exactly representable: fma computes it with one rounding of an exact
    // value, so it is the same double.
    EXPECT_EQ(a.value(), std::fma(3.0, 0.1, -0.3));
    a.clear();
    a.add_product({std::ldexp(1.0, 60), 7.0});
    a.add_product({std::ldexp(1.0, 60), 7.0}, true);
    a.add_product({-2.5, std::ldexp(1.0, -40)});
    EXPECT_EQ(a.value(), -2.5 * std::ldexp(1.0, -40));
    a.add_product({kInf});
    EXPECT_TRUE(std::isnan(a.value()));
    std::mt19937_64 rng(20261217);
    std::uniform_real_distribution<double> u(-1.0, 1.0);
    for (int trial = 0; trial < 2000; ++trial) {
        ExactAccumulator s;
        // Integer-valued terms (exact in __int128) at scale 2^k, cancelling but for a remainder.
        __int128 total = 0;
        const int k = static_cast<int>(trial % 40) - 20;
        for (int j = 0; j < 30; ++j) {
            const auto m = static_cast<std::int64_t>(u(rng) * 9007199254740991.0);
            s.add_product({static_cast<double>(m), std::ldexp(1.0, k)});
            s.add_product({static_cast<double>(m), std::ldexp(1.0, k)}, true);
        }
        const auto rem = static_cast<std::int64_t>(u(rng) * 1e15);
        const auto rem2 = static_cast<std::int64_t>(u(rng) * 1e15);
        s.add_product({static_cast<double>(rem), std::ldexp(1.0, k + 60)});
        s.add_product({static_cast<double>(rem2), std::ldexp(1.0, k)});
        total = static_cast<__int128>(rem) * (static_cast<__int128>(1) << 60) + rem2;
        // Rounded by the shift-only reference above, not by an __int128 -> double cast: that cast
        // is a runtime-library call (__floattidf) the MSVC-ABI toolchain does not link.
        const double want = reference_round(total, k);
        const double got = s.value();
        ASSERT_EQ(got, want) << "trial " << trial;
    }
}

// THE REVIEW'S CASES: value() is the exact sum correctly rounded, ties to even, from the digits
// with a sticky bit. 1 + 2^-53 + 2^-107 is just above the midpoint 1 + 2^-53, so it rounds UP to
// 1 + 2^-52 (the three-leading-digit rule dropped the last term and read the midpoint, which rounds
// down to 1).
TEST(ExactAccumulator, ValueRoundsTiesAndTheStickyBitCorrectly) {
    const double u1 = std::ldexp(1.0, -52);
    const auto val = [](std::initializer_list<std::pair<double, double>> t) {
        return sum_value(t);
    };
    // above the midpoint by a term 54 bits below the midpoint's weight
    EXPECT_EQ(val({{1.0, 1.0}, {0x1p-53, 1.0}, {0x1p-107, 1.0}}), 1.0 + u1);
    // the exact midpoint: ties to even (1 is even, 1 + 2^-52 is odd)
    EXPECT_EQ(val({{1.0, 1.0}, {0x1p-53, 1.0}}), 1.0);
    EXPECT_EQ(val({{1.0 + u1, 1.0}, {0x1p-53, 1.0}}), 1.0 + 2 * u1);
    // below the midpoint by a far term
    EXPECT_EQ(val({{1.0, 1.0}, {0x1p-53, 1.0}, {-0x1p-107, 1.0}}), 1.0);
    // negative variants are the mirror images
    EXPECT_EQ(val({{-1.0, 1.0}, {-0x1p-53, 1.0}, {-0x1p-107, 1.0}}), -(1.0 + u1));
    EXPECT_EQ(val({{-1.0, 1.0}, {-0x1p-53, 1.0}}), -1.0);
    EXPECT_EQ(val({{-(1.0 + u1), 1.0}, {-0x1p-53, 1.0}}), -(1.0 + 2 * u1));
    EXPECT_EQ(val({{-1.0, 1.0}, {-0x1p-53, 1.0}, {0x1p-107, 1.0}}), -1.0);
    // the sum of a positive and a negative term that straddles a binade: 2^k - tiny rounds to 2^k
    EXPECT_EQ(val({{1.0, 1.0}, {-0x1p-60, 1.0}}), 1.0);
    EXPECT_EQ(val({{1.0, 1.0}, {-0x1p-54, 1.0}}), 1.0);
    EXPECT_EQ(val({{1.0, 1.0}, {-0x1p-53, 1.0}}), 1.0 - 0x1p-53);
}

TEST(ExactAccumulator, ValueIsCorrectlyRoundedInTheSubnormalRange) {
    const double d = std::numeric_limits<double>::denorm_min();
    // half of denorm_min (a product of two ordinary doubles): tie, rounds to even = 0
    EXPECT_EQ(bits_of(sum_value({{0x1p-600, 0x1p-475}})), bits_of(0.0));
    // just above half: denorm_min
    EXPECT_EQ(sum_value({{0x1p-600, 0x1p-475}, {0x1p-700, 0x1p-400}}), d);
    // 1.5 denorm_min: tie between 1 and 2, rounds to even = 2 denorm_min; 2.5 -> 2; 3.5 -> 4; 4.5
    // -> 4
    EXPECT_EQ(sum_value({{0x1p-600, 0x1p-475}, {0x1p-600, 0x1p-474}}), 2 * d);
    EXPECT_EQ(sum_value({{0x1p-600, 0x1p-473}, {0x1p-600, 0x1p-475}}), 2 * d); // 2.5 d
    EXPECT_EQ(sum_value({{0x1p-600, 0x1p-474}, {0x1p-600, 0x1p-473}, {0x1p-600, 0x1p-475}}),
              4 * d); // 3.5 d
    EXPECT_EQ(
        sum_value({{0x1p-600, 0x1p-473}, {0x1p-600, 0x1p-474}, {0x1p-600, 0x1p-475}, {1.0, d}}),
        4 * d);
    // negative
    EXPECT_EQ(sum_value({{-0x1p-600, 0x1p-475}, {-0x1p-700, 0x1p-400}}), -d);
    EXPECT_EQ(sum_value({{-0x1p-600, 0x1p-475}, {-0x1p-600, 0x1p-474}}), -2 * d);
    // the smallest normal minus a quarter of a subnormal ulp rounds to the smallest normal
    const double dmin = std::numeric_limits<double>::min();
    EXPECT_EQ(sum_value({{dmin, 1.0}, {-0x1p-300, 0x1p-776}}), dmin);
    // a subnormal sum with several digits
    EXPECT_EQ(sum_value({{3.0, d}, {5.0, d}}), 8 * d);
}

TEST(ExactAccumulator, ValueOverflowsToInfinityOnlyPastTheRoundingBoundary) {
    const double mx = std::numeric_limits<double>::max();
    // DBL_MAX + half an ulp (2^970) is a tie whose even neighbour is 2^1024: infinity
    EXPECT_EQ(sum_value({{mx, 1.0}, {0x1p970, 1.0}}), std::numeric_limits<double>::infinity());
    EXPECT_EQ(sum_value({{-mx, 1.0}, {-0x1p970, 1.0}}), -std::numeric_limits<double>::infinity());
    // one denorm_min under the tie: DBL_MAX
    EXPECT_EQ(sum_value({{mx, 1.0}, {0x1p970, 1.0}, {-0x1p-1000, 0x1p-74}}), mx);
    EXPECT_EQ(sum_value({{-mx, 1.0}, {-0x1p970, 1.0}, {0x1p-1000, 0x1p-74}}), -mx);
    // far past: 2 * DBL_MAX, 2^1024
    EXPECT_EQ(sum_value({{mx, 1.0}, {mx, 1.0}}), std::numeric_limits<double>::infinity());
    EXPECT_EQ(sum_value({{0x1p1023, 2.0}}), std::numeric_limits<double>::infinity());
    // and the exact value under the boundary stays finite after cancellation of huge terms
    EXPECT_EQ(sum_value({{mx, 1.0}, {mx, 1.0}, {-mx, 1.0}}), mx);
}

// value(shift) is the sum times 2^shift, rounded once: what the same terms with a factor 2^shift
// add up to, also where the sum itself is past the largest double or the result is subnormal.
TEST(ExactAccumulator, AShiftedValueIsTheSumTimesThatPowerOfTwo) {
    using hven::detail::ExactAccumulator;
    ExactAccumulator big;
    for (int k = 0; k < 8; ++k) {
        big.add_product({0x1p1023, 0x1p1023, 0x1p1023}, /*negate=*/true);
    }
    EXPECT_EQ(big.value(), -kInf);
    EXPECT_EQ(big.value(-2048), -kInf);
    EXPECT_EQ(big.value(-2049), -0x1p1023);
    EXPECT_EQ(big.value(-3072), -1.0);
    EXPECT_EQ(big.value(-3072 - 1074), -0x1p-1074);
    EXPECT_EQ(big.value(-3072 - 1075), 0.0); // a tie, to even
    for (const int far : {-4402, -4403, -5000, -1000000}) {
        EXPECT_EQ(bits_of(big.value(far)), bits_of(-0.0)) << far;
    }
    ExactAccumulator none;
    EXPECT_EQ(none.value(-1000), 0.0);
    none.add_product({kInf});
    EXPECT_TRUE(std::isnan(none.value(-1000)));

    std::mt19937_64 rng(20270102);
    std::uniform_real_distribution<double> u(-1.0, 1.0);
    std::uniform_int_distribution<int> exponent(-900, 1000);
    for (int trial = 0; trial < 2000; ++trial) {
        const int shift = -(trial % 1075);
        const int ea = exponent(rng);
        const int eb = exponent(rng);
        ExactAccumulator s;
        ExactAccumulator scaled;
        for (int j = 0; j < 12; ++j) {
            const double a = std::ldexp(u(rng), ea - 3 * j);
            const double b = std::ldexp(u(rng), eb);
            s.add_product({a, b});
            scaled.add_product({a, b, std::ldexp(1.0, shift)});
        }
        ASSERT_EQ(bits_of(s.value(shift)), bits_of(scaled.value())) << trial;
    }
}

// A randomised comparison with an independent reference (the unsigned __int128 rounding above):
// integer terms m_i * 2^s_i times one power of two 2^k, k chosen across the normal range, the
// subnormal boundary and the subnormal range, mixed signs with heavy cancellation; the result must
// EQUAL the reference bit for bit.
TEST(ExactAccumulator, ValueEqualsAnIndependentCorrectlyRoundedReference) {
    std::mt19937_64 rng(20261218);
    int subnormal = 0;
    for (int trial = 0; trial < 60000; ++trial) {
        hven::detail::ExactAccumulator acc;
        __int128 total = 0;
        const int nt = 1 + static_cast<int>(rng() % 6);
        int k;
        switch (trial % 4) {
        case 0:
            k = static_cast<int>(rng() % 200) - 100;
            break;
        case 1:
            k = -1074 + static_cast<int>(rng() % 70);
            break; // straddles 2^-1022
        case 2:
            k = -1074 + static_cast<int>(rng() % 6);
            break; // deep subnormal
        default:
            k = 800 + static_cast<int>(rng() % 100);
            break; // large, short of overflow
        }
        for (int j = 0; j < nt; ++j) {
            const int sh = static_cast<int>(rng() % 70);
            std::uint64_t m = rng() >> 11; // 53 bits
            if (rng() % 3 == 0) {
                m &= 0x3FFFu; // short terms make exact ties and cancellations common
            }
            const bool neg = (rng() & 1u) != 0;
            const __int128 term = static_cast<__int128>(m) << sh;
            total += neg ? -term : term;
            acc.add_product({static_cast<double>(m), std::ldexp(1.0, sh), std::ldexp(1.0, k)}, neg);
        }
        const double want = reference_round(total, k);
        const double got = acc.value();
        ASSERT_EQ(bits_of(got), bits_of(want)) << "trial " << trial << " k " << k;
        subnormal += want != 0.0 && std::abs(want) < std::numeric_limits<double>::min();
    }
    EXPECT_GT(subnormal, 500);
}

// exact_parts writes an exact sum as doubles that add up to it exactly, even when the cancellation
// spans more than 200 bits.
TEST(ExactAccumulator, ExactPartsComeBackExactly) {
    using hven::detail::ExactAccumulator;
    ExactAccumulator a;
    a.add_product({1.0});
    a.add_product({0x1p-200, 1.0});
    a.add_product({0x1p150, 1.0});
    a.add_product({0x1p150, 1.0}, /*negate=*/true);
    std::vector<double> parts;
    ASSERT_EQ(hven::detail::exact_parts(a, parts), ExactPartsResult::kExact);
    EXPECT_EQ(a.sign(), ExactSign::kZero);
    EXPECT_EQ(parts.size(), 2u);
    ExactAccumulator check;
    check.add_product({1.0});
    check.add_product({0x1p-200, 1.0});
    check.add_product({0x1p150, 1.0});
    check.add_product({0x1p150, 1.0}, true);
    for (const double part : parts) {
        check.add_product({part}, true);
    }
    EXPECT_EQ(check.sign(), ExactSign::kZero);
}

TEST(ExactAccumulator, ExactPartsTellAShortRemainderFromARefusal) {
    using hven::detail::ExactAccumulator;
    ExactAccumulator a;
    a.add_product({1.0});
    a.add_product({0x1p-600, 0x1p-475}); // 2^-1075, half the smallest subnormal
    std::vector<double> parts;
    EXPECT_EQ(hven::detail::exact_parts(a, parts), ExactPartsResult::kShort);
    EXPECT_EQ(parts, (std::vector<double>{1.0}));
    EXPECT_EQ(a.sign(), ExactSign::kPositive); // 2^-1075 remains in a
    ExactAccumulator b;
    b.add_product({kInf});
    EXPECT_EQ(hven::detail::exact_parts(b, parts), ExactPartsResult::kRefused);
    EXPECT_TRUE(parts.empty());
    ExactAccumulator c;
    c.add_product({1e308});
    c.add_product({1e308});
    EXPECT_EQ(hven::detail::exact_parts(c, parts), ExactPartsResult::kRefused);
}

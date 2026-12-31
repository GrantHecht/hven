// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// The two margins of a certificate of infeasibility, against exact arithmetic.

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <stdexcept>
#include <vector>

#include <gtest/gtest.h>

#include <hven/detail/qp/kernel/farkas_margin.h>
#include <hven/detail/qp/kernel/fp_outward.h>

#include "qp/support/basis_test_support.h"
#include "qp/support/cert_exact_oracle.h"

namespace {

using namespace hven::detail::cert;
using namespace cert_oracle;
using hven::basis_test::Draw;

constexpr double kInf = std::numeric_limits<double>::infinity();
constexpr double kTiny = std::numeric_limits<double>::denorm_min();

// Rows by their entries, each stored times a power of two, and a box.
struct Case {
    std::vector<std::int64_t> start{0};
    std::vector<std::int64_t> column;
    std::vector<double> value;
    std::vector<int> exponent;
    std::vector<double> lower;
    std::vector<double> upper;
    double infinite_bound = 1e20;

    void row(const std::vector<double> &entries, int k = 0) {
        for (std::size_t j = 0; j < entries.size(); ++j) {
            if (entries[j] != 0.0) {
                column.push_back(static_cast<std::int64_t>(j));
                value.push_back(std::ldexp(entries[j], k));
            }
        }
        start.push_back(static_cast<std::int64_t>(column.size()));
        exponent.push_back(k);
    }
    ScaledRows rows() const { return {start, column, value, {}, {}, exponent}; }
    FarkasMargin read(const std::vector<double> &weight, const std::vector<double> &side,
                      double tolerance = 1e-9, double factor = 10.0) const {
        return farkas_margin(rows(), weight, side, lower, upper, infinite_bound, tolerance, factor);
    }
};

// Rows without entries: only the first margin has anything to add up.
double tolerance_margin(const std::vector<double> &weight, const std::vector<double> &side,
                        double tolerance, double factor) {
    Case c;
    for (std::size_t i = 0; i < weight.size(); ++i) {
        c.row({});
    }
    return c.read(weight, side, tolerance, factor).tolerance;
}

TEST(FarkasMargin, TheToleranceIsAnUpperBound) {
    Draw draw(11);
    for (int c = 0; c < 500; ++c) {
        std::vector<double> weight;
        std::vector<double> side;
        Dyadic exact = dy_zero();
        for (int i = 0; i < 9; ++i) {
            const auto w = draw.below(1 << 30);
            const auto b = draw.below(1 << 30);
            weight.push_back(static_cast<double>(w - (1 << 29)) / 3.0);
            side.push_back(static_cast<double>(b - (1 << 29)) * 0x1p-27);
            const Dyadic size = decode(std::max(1.0, std::abs(side.back())));
            exact = dy_add(exact, dy_mul(dy_abs(decode(weight.back())), size));
        }
        const double margin = tolerance_margin(weight, side, 1e-9, 10.0);
        exact = dy_mul(exact, dy_mul(decode(1e-9), decode(10.0)));
        EXPECT_GE(dy_cmp(decode(margin), exact), 0);
        EXPECT_LE(dy_cmp(decode(margin * (1.0 - 1e-13)), exact), 0);
    }
    // Eight products of 1.25 units of the smallest double: rounded to nearest they lose two units.
    const std::vector<double> small(8, 5.0 * kTiny);
    EXPECT_GE(tolerance_margin(small, std::vector<double>(8, 1.0), 0.25, 1.0), 10.0 * kTiny);
    // The tolerance alone, 1.25 units of the smallest double, is rounded up too.
    EXPECT_GE(tolerance_margin({0x1p40}, {1.25}, kTiny, 1.0), 1.25 * 0x1p-1034);
}

// An upper bound, not the nearest double: it may be above 0 also where the exact value is 0. A gap
// that is not positive passes neither.
TEST(FarkasMargin, NoWeightLeavesNoMargin) {
    for (const std::size_t rows : {std::size_t{0}, std::size_t{2}}) {
        Case c;
        c.lower = {-kInf};
        c.upper = {kInf};
        for (std::size_t i = 0; i < rows; ++i) {
            c.row({1.0});
        }
        // The side and the entries of a weight of 0 are not read.
        const FarkasMargin margin =
            c.read(std::vector<double>(rows, 0.0), std::vector<double>(rows, kInf));
        EXPECT_GE(margin.tolerance, 0.0);
        EXPECT_LE(margin.tolerance, kTiny);
        EXPECT_GE(margin.limit, 0.0);
        EXPECT_LE(margin.limit, kTiny);
    }
}

// Whatever overflows, a margin is infinite and not the largest double.
TEST(FarkasMargin, AMarginThatOverflowsIsInfinite) {
    // x <= 1e300 (1 - 5e-9) against x >= 1e300 with the weight 1e17: the gap is 5e308, a double cut
    // off at the largest one would be 1.8e308 and pass it, and the margin is 1e309.
    EXPECT_EQ(tolerance_margin({-1e17}, {1e300}, 1e-9, 10.0), kInf);
    const std::vector<double> large{-1e300};
    EXPECT_EQ(tolerance_margin({1.0}, large, 1e10, 1.0), kInf); // the tolerance
    EXPECT_EQ(tolerance_margin({1e-10}, large, 1e10, 1.0), kInf);
    EXPECT_EQ(tolerance_margin({1e20}, large, 1.0, 1.0), kInf);               // a term
    EXPECT_EQ(tolerance_margin({-1e8, 1e8}, {1e300, 1e300}, 1.0, 1.0), kInf); // the sum
    EXPECT_EQ(tolerance_margin({1e8}, large, 0.5, 10.0), kInf);               // the factor
    EXPECT_LT(tolerance_margin({1e8}, large, 0.5, 1.0), kInf);

    Case c;
    c.infinite_bound = kInf;
    c.lower = {-1e300};
    c.upper = {1e300};
    c.row({1e10});
    EXPECT_EQ(c.read({1.0}, {0.0}).limit, kInf);
    EXPECT_LT(c.read({1.0}, {0.0}).value(), kInf);
}

// Against exact arithmetic: sum |y_i| (ftol + gamma_{n+1} (sum |a_ij| X_j + |b_i|) + (n + |a_i|_1)
// eta). gamma_k = k / (2^53 - k), so row i is multiplied by 2^53 - k, one row at a time.
TEST(FarkasMargin, TheLimitIsAnUpperBound) {
    Draw draw(20261226);
    for (int c = 0; c < 3000; ++c) {
        const auto m = static_cast<std::size_t>(1 + draw.below(4));
        const auto n = static_cast<std::size_t>(1 + draw.below(5));
        const double tolerance = draw.below(2) == 0 ? 1e-9 : 1e-6;
        const auto number = [&]() {
            return std::ldexp(static_cast<double>(draw.below(2001) - 1000) / 7.0,
                              static_cast<int>(draw.below(60)) - 30);
        };
        Case e;
        for (std::size_t j = 0; j < n; ++j) {
            const double one = number();
            const double other = number();
            e.lower.push_back(std::min(one, other));
            e.upper.push_back(std::max(one, other));
        }
        for (std::size_t i = 0; i < m; ++i) {
            std::vector<double> entries(n, 0.0);
            for (double &a : entries) {
                a = draw.below(3) == 0 ? 0.0 : number();
            }
            Case one = e;
            one.row(entries, static_cast<int>(draw.below(21)) - 10);
            const double y = number();
            const double b = number();
            const double computed = one.read({y}, {b}, tolerance).limit;
            if (y == 0.0) {
                continue;
            }
            double terms = 0.0;
            Dyadic reach = dy_abs(decode(b));
            Dyadic norm1 = dy_zero();
            for (std::size_t j = 0; j < n; ++j) {
                if (entries[j] != 0.0) {
                    terms += 1.0;
                    const double x = std::max(std::abs(e.lower[j]), std::abs(e.upper[j]));
                    reach = dy_add(reach, dy_mul(dy_abs(decode(entries[j])), decode(x)));
                    norm1 = dy_add(norm1, dy_abs(decode(entries[j])));
                }
            }
            const Dyadic rest = decode(0x1p53 - (terms + 1.0));
            const Dyadic plain =
                dy_add(decode(tolerance), dy_mul(dy_add(decode(terms), norm1), decode(kTiny)));
            const Dyadic exact = dy_mul(
                dy_abs(decode(y)), dy_add(dy_mul(plain, rest), dy_mul(decode(terms + 1.0), reach)));
            ASSERT_GE(dy_cmp(dy_mul(decode(computed), rest), exact), 0) << c;
            ASSERT_LE(dy_cmp(dy_mul(decode(computed * (1.0 - 1e-14)), rest), exact), 0) << c;
        }
    }
}

// The sum over the rows, and that the stored scale of a row does not matter.
TEST(FarkasMargin, TheLimitAddsTheRowsUp) {
    Case one;
    one.lower = {-2.0, 0.0};
    one.upper = {1.0, 3.0};
    one.row({1.0, -4.0});
    Case both = one;
    both.row({0.0, 0.5}, 7);
    Case second = one;
    second.start = {0};
    second.column.clear();
    second.value.clear();
    second.exponent.clear();
    second.row({0.0, 0.5});
    const double sum = one.read({2.0}, {5.0}).limit + second.read({-3.0}, {1.0}).limit;
    EXPECT_NEAR(both.read({2.0, -3.0}, {5.0, 1.0}).limit, sum, 1e-14 * sum);
    // 2 ftol + 3 ftol and little more.
    EXPECT_NEAR(sum, 5e-9, 1e-13);
    EXPECT_GT(sum, 5e-9);
}

// Each row after the first adds 2^-54 to a sum of 1. Rounded to nearest none of them counts, and
// what the first row was rounded up by is far less than all of them together.
TEST(FarkasMargin, TheLimitLosesNoSmallRow) {
    constexpr int kSmall = 100;
    std::vector<double> weight{1.0};
    Case c;
    c.row({});
    for (int i = 0; i < kSmall; ++i) {
        c.row({});
        weight.push_back(0x1p-54);
    }
    const std::vector<double> side(weight.size(), 0.0);
    EXPECT_GE(c.read(weight, side, 1.0).limit, 1.0 + kSmall * 0x1p-54);
}

// At x = 0 with the side 0 nothing is left but what underflow can cost: (1 + 2^20) units of the
// smallest double for one entry of 2^20.
TEST(FarkasMargin, TheLimitHasTheTermOfUnderflow) {
    Case c;
    c.lower = {0.0};
    c.upper = {0.0};
    c.row({0x1p20});
    const double limit = c.read({1.0}, {0.0}, 0.0).limit;
    EXPECT_GE(limit, (1.0 + 0x1p20) * kTiny);
    EXPECT_LE(limit, (100.0 + 0x1p20) * kTiny);
}

// The operations for one row, repeated in the written order. That the products are rounded up is
// not needed for a bound, because the sums cover it: only this comparison holds it. The
// tolerance is 0: beside a larger one the last place of the rounding term would be lost.
TEST(FarkasMargin, TheLimitOfOneRowBitForBit) {
    Draw draw(20261231);
    const auto number = [&] { return 0.5 + static_cast<double>(draw.below(1 << 30)) / 0x1.8p29; };
    for (int c = 0; c < 200; ++c) {
        SCOPED_TRACE(c);
        Case e;
        e.lower = {-number(), 0.0};
        e.upper = {0.0, number()};
        const std::vector<double> a{number(), number()};
        e.row(a);
        const double y = number();
        const double side = number();
        const double reach =
            add_up(add_up(side, mul_up(a[0], -e.lower[0])), mul_up(a[1], e.upper[1]));
        const double norm1 = add_up(add_up(0.0, a[0]), a[1]);
        const double k = 3.0 * kUnitRoundoff;
        const double rounding = mul_up(div_up(k, 1.0 - k), reach);
        const double underflow = mul_up(add_up(2.0, norm1), kEtaSubnormal);
        const double one = mul_up(y, add_up(0.0, add_up(rounding, underflow)));
        EXPECT_EQ(e.read({y}, {side}, 0.0).limit, add_up(0.0, one));
    }
}

// A stored zero does not reach its column.
TEST(FarkasMargin, AStoredZeroNeedsNoSide) {
    Case c;
    c.lower = {0.0, -kInf};
    c.upper = {1.0, kInf};
    c.start = {0, 2};
    c.column = {0, 1};
    c.value = {1.0, 0.0};
    c.exponent = {0};
    const FarkasMargin margin = c.read({1.0}, {1.0});
    EXPECT_FALSE(margin.open);
    EXPECT_NEAR(margin.limit, 1e-9, 1e-14);
}

TEST(FarkasMargin, AColumnWithoutASideLeavesNoLimit) {
    Case c;
    c.lower = {0.0, -kInf, -1e20};
    c.upper = {1.0, 1.0, 1.0};
    c.row({1.0, 0.0, 0.0});
    c.row({1.0, 1.0, 0.0});
    c.row({1.0, 0.0, 1.0});
    EXPECT_LT(c.read({1.0, 0.0, 0.0}, {0.0, 0.0, 0.0}).limit, 1.1e-9);
    EXPECT_EQ(c.read({1.0, 1e-300, 0.0}, {0.0, 0.0, 0.0}).limit, kInf);
    EXPECT_EQ(c.read({1.0, 0.0, 1.0}, {0.0, 0.0, 0.0}).limit, kInf); // -1e20 is no side
    const FarkasMargin margin = c.read({1.0, 1.0, 0.0}, {0.0, 0.0, 0.0});
    EXPECT_FALSE(margin.is_limit());
    EXPECT_EQ(margin.value(), margin.tolerance);
}

TEST(FarkasMargin, RefusesInconsistentSizes) {
    Case c;
    c.lower = {0.0};
    c.upper = {1.0};
    c.row({1.0});
    EXPECT_THROW((void)c.read({1.0, 1.0}, {1.0}), std::invalid_argument);
    EXPECT_THROW((void)c.read({1.0}, {1.0, 1.0}), std::invalid_argument);
    c.upper = {1.0, 1.0};
    EXPECT_THROW((void)c.read({1.0}, {1.0}), std::invalid_argument);
}

} // namespace

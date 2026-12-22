// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// The order by amount over weight.

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <vector>

#include <gtest/gtest.h>

#include <hven/detail/qp/kernel/price_order.h>

#if defined(__x86_64__) || defined(_M_X64)
#include <immintrin.h>
#elif defined(__aarch64__)
#include "qp/support/fp_control_aarch64.h"
#endif

namespace {

using namespace hven::detail::cert;

constexpr double kInf = std::numeric_limits<double>::infinity();
constexpr double kMax = std::numeric_limits<double>::max();
constexpr double kEta = std::numeric_limits<double>::denorm_min();

// The key chosen, whatever the order in which the candidates are given; -1 if none is.
std::int64_t chosen(std::vector<WeightedAmount> candidates) {
    const auto by_key = [](const WeightedAmount &a, const WeightedAmount &b) {
        return a.key < b.key;
    };
    std::sort(candidates.begin(), candidates.end(), by_key);
    std::int64_t key = -1;
    bool first = true;
    do {
        const std::int64_t c = first_in_price_order(candidates);
        const std::int64_t found = c < 0 ? -1 : candidates[static_cast<std::size_t>(c)].key;
        EXPECT_TRUE(first || found == key);
        key = found;
        first = false;
    } while (std::next_permutation(candidates.begin(), candidates.end(), by_key));
    return key;
}

TEST(PriceOrder, TheLargestScoreThenTheSmallestKey) {
    EXPECT_EQ(first_in_price_order({}), -1);
    const std::vector<WeightedAmount> three{{1.0, 1.0, 5}, {-6.0, 2.0, 9}, {2.0, 1.0, 7}};
    EXPECT_EQ(first_in_price_order(three), 1);                            // a position, not a key
    EXPECT_EQ(chosen({{-8.0, 4.0, 0}, {3.0, 1.0, 1}, {2.0, 2.0, 2}}), 1); // scores 2, 3, 1
    EXPECT_EQ(chosen({{2.0, 1.0, 3}, {-8.0, 4.0, 0}, {4.0, 2.0, 2}}), 0); // all 2
    EXPECT_EQ(chosen({{2.0, 1.0, 3}, {-8.0, 4.0, -5}, {4.0, 2.0, 2}}), -5);
    EXPECT_EQ(chosen({{8.0, 1.0, 0}, {3.0, 1.0, 1}}), 0);
}

TEST(PriceOrder, InfiniteAndVanishingScoresAreEqual) {
    // The amount is infinite, or the quotient overflows.
    EXPECT_EQ(chosen({{kInf, 1.0, 3}, {kMax, 0x1p-10, 1}, {1.0, 1.0, 0}}), 1);
    // They underflow to 0, and there is a choice all the same.
    EXPECT_EQ(chosen({{1e-200, 1e200, 3}, {2e-200, 1e200, 1}}), 1);
    EXPECT_EQ(chosen({{1e-200, 1e200, 2}}), 2);
    // The reciprocal of a weight can overflow where the quotient does not: 2^11 against 2^12.
    EXPECT_EQ(chosen({{0x1p-1050, 0x1p-1061, 0}, {0x1p12, 1.0, 1}}), 1);
}

#if defined(__x86_64__) || defined(_M_X64) || defined(__aarch64__)
// A caller that flushes subnormals would divide by 0.
TEST(PriceOrder, DoesNotDependOnTheCallersMode) {
    const std::vector<WeightedAmount> both{{2 * kEta, kEta, 0}, {3.0, 1.0, 1}}; // scores 2 and 3
    const unsigned before = _mm_getcsr();
    _mm_setcsr(before | 0x8040U);
    const std::int64_t first = first_in_price_order(both);
    _mm_setcsr(before);
    EXPECT_EQ(first, 1);
}
#endif

} // namespace

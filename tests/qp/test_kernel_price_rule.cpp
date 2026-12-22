// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// The weights of the multipliers in the optimality phase of the QP kernel.

#include <limits>
#include <stdexcept>
#include <vector>

#include <gtest/gtest.h>

#include <hven/detail/qp/kernel/price_rule.h>

namespace {

using namespace hven::detail::kernel;
using Row = std::vector<double>;

TEST(KernelPriceRule, ANormThatIsNoWeightIsReplacedAndCounted) {
    constexpr double inf = std::numeric_limits<double>::infinity();
    constexpr double nan = std::numeric_limits<double>::quiet_NaN();
    constexpr double eta = std::numeric_limits<double>::denorm_min();
    const Row norm{inf, 2.0, 0.0, nan, eta};
    Row weight(6, 7.0);
    EXPECT_EQ(price_weights(PriceRule::kColumnNorm, norm, weight), 3);
    EXPECT_EQ(weight, (Row{1.0, 2.0, 1.0, 1.0, eta, 1.0})); // the last one is a slack
    weight.assign(6, 7.0);
    EXPECT_EQ(price_weights(PriceRule::kLargestPrice, norm, weight), 0);
    EXPECT_EQ(weight, Row(6, 1.0));
    Row fewer(4);
    EXPECT_THROW((void)price_weights(PriceRule::kColumnNorm, norm, fewer), std::invalid_argument);
}

} // namespace

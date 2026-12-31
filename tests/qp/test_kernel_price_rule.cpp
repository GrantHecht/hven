// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// The weights of the multipliers in the optimality phase of the QP kernel.

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <random>
#include <stdexcept>
#include <vector>

#include <gtest/gtest.h>

#include <hven/detail/qp/kernel/multiplier_bound.h>
#include <hven/detail/qp/kernel/price_order.h>
#include <hven/detail/qp/kernel/price_rule.h>

namespace {

using namespace hven::detail::kernel;
namespace cert = hven::detail::cert;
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

// The choice of the optimality phase from a dense stored matrix and multipliers d, among all
// labels.
std::int64_t choice(PriceRule rule, const std::vector<Row> &columns, const Row &d) {
    std::vector<cert::Index> start{0};
    std::vector<cert::Index> row;
    Row value;
    for (const Row &c : columns) {
        for (std::size_t i = 0; i < c.size(); ++i) {
            row.push_back(static_cast<cert::Index>(i));
            value.push_back(c[i]);
        }
        start.push_back(static_cast<cert::Index>(value.size()));
    }
    Row norm(columns.size());
    cert::column_norm_bounds({static_cast<cert::Index>(columns.front().size()), start, row, value},
                             norm);
    Row weight(d.size());
    EXPECT_EQ(price_weights(rule, norm, weight), 0);
    std::vector<cert::WeightedAmount> all;
    for (std::size_t l = 0; l < d.size(); ++l) {
        all.push_back({d[l], weight[l], static_cast<std::int64_t>(l)});
    }
    return cert::first_in_price_order(all);
}

// Stored rows (1/2, 1/2, -1/2) and (-1/2, -1/2, -1/4) times 2^p; x2 and the second slack are basic,
// x1 is at its upper bound and its multiplier has the right sign. Only the weights take the factor
// out of the choice between x0 and the first slack.
TEST(KernelPriceRule, ACommonFactorOfTheRowsCancels) {
    for (const int p : {0, 5, -5, 30, -30}) {
        SCOPED_TRACE(p);
        const double f = std::ldexp(1.0, p);
        const std::vector<Row> columns{
            {0.5 * f, -0.5 * f}, {0.5 * f, -0.5 * f}, {-0.5 * f, -0.25 * f}};
        const Row d{-6.0, 0.0, 0.0, 8.0 / f, 0.0};
        EXPECT_EQ(choice(PriceRule::kColumnNorm, columns, d), 0);
        EXPECT_EQ(choice(PriceRule::kLargestPrice, columns, d), p > 0 ? 0 : 3);
    }
}

// The basis is two columns of integers. Its multipliers times the determinant are integers, and a
// factor common to all of them does not change the choice.
TEST(KernelPriceRule, NeitherTheUnitOfAVariableNorACommonFactorOfTheRowsIsSeen) {
    std::mt19937_64 rng(20261222);
    const auto pick = [&](int size) {
        return static_cast<double>(static_cast<int>(rng() % static_cast<unsigned>(2 * size + 1)) -
                                   size);
    };
    // All labels' multipliers for the basis {0, 1}; the slacks have no cost.
    const auto multipliers_of = [](const std::vector<Row> &a, const Row &c, double factor) {
        // factor * B^-T c_B
        const double y0 = factor * (a[1][1] * c[0] - a[0][1] * c[1]);
        const double y1 = factor * (a[0][0] * c[1] - a[1][0] * c[0]);
        const double det = factor * (a[0][0] * a[1][1] - a[0][1] * a[1][0]);
        Row d;
        for (std::size_t j = 0; j < a.size(); ++j) {
            d.push_back(det * c[j] - a[j][0] * y0 - a[j][1] * y1);
        }
        d.push_back(y0);
        d.push_back(y1);
        return d;
    };
    int others = 0; // choices that differ without the weights
    int compared = 0;
    while (compared < 2000) {
        std::vector<Row> a(5, Row(2));
        Row c(5);
        bool empty = false;
        for (std::size_t j = 0; j < a.size(); ++j) {
            a[j] = {pick(9), pick(9)};
            c[j] = pick(9);
            empty = empty || (a[j][0] == 0.0 && a[j][1] == 0.0);
        }
        if (empty || a[0][0] * a[1][1] == a[0][1] * a[1][0]) {
            continue;
        }
        ++compared;
        const std::int64_t before = choice(PriceRule::kColumnNorm, a, multipliers_of(a, c, 1.0));
        const std::int64_t plain = choice(PriceRule::kLargestPrice, a, multipliers_of(a, c, 1.0));
        const double r = std::ldexp(1.0, static_cast<int>(pick(12)));
        std::vector<Row> rows = a;
        for (Row &column : rows) {
            column[0] *= r;
            column[1] *= r;
        }
        // The determinant grows by r^2: the same common factor again.
        const Row d = multipliers_of(rows, c, 1.0 / (r * r));
        EXPECT_EQ(choice(PriceRule::kColumnNorm, rows, d), before);
        others += choice(PriceRule::kLargestPrice, rows, d) != plain ? 1 : 0;

        const auto j = static_cast<std::size_t>(rng() % 5);
        std::vector<Row> unit = a;
        Row cost = c;
        unit[j] = {a[j][0] * r, a[j][1] * r};
        cost[j] *= r;
        EXPECT_EQ(
            choice(PriceRule::kColumnNorm, unit, multipliers_of(unit, cost, j < 2 ? 1.0 / r : 1.0)),
            before);
    }
    EXPECT_GT(others, 100);
}

} // namespace

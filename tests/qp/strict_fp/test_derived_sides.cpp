// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// Sides derived from the rows, against exact arithmetic.

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <stdexcept>
#include <utility>
#include <vector>

#include <gtest/gtest.h>

#include <hven/detail/qp/kernel/derived_sides.h>

#include "qp/support/basis_test_support.h"
#include "qp/support/derived_sides_oracle.h"

namespace {

using hven::basis_test::Draw;
using hven::detail::cert::DerivedSides;
using hven::kernel_test::StoredRows;

constexpr double kInf = std::numeric_limits<double>::infinity();

// x_k - factor x_{k-1} = 0 for k = 1..n, x_0 in [0, 1], the others free, and x_n >= last.
StoredRows chain(std::size_t n, double factor, double last,
                 const std::vector<std::size_t> &order = {}) {
    StoredRows q;
    q.lower.assign(n + 1, -kInf);
    q.upper.assign(n + 1, kInf);
    q.lower[0] = 0.0;
    q.upper[0] = 1.0;
    for (std::size_t r = 0; r <= n; ++r) {
        const std::size_t k = order.empty() ? r : order[r];
        if (k == n) {
            q.row(last, {{n, 1.0}}, kInf);
        } else {
            q.row(0.0, {{k, -factor}, {k + 1, 1.0}}, 0.0);
        }
    }
    return q;
}

TEST(DerivedSides, AChainOfRows) {
    const DerivedSides d = chain(3, 0.1, 1.0).derive();
    EXPECT_EQ(d.sides, 6);
    EXPECT_EQ(d.entries_read, 26);
    EXPECT_EQ(d.largest_reads, 2);
    const std::vector<double> lower{0.0, -1e-9, -1.1e-9, 1.0 - 1e-9};
    const std::vector<double> upper{1.0, 0.1 + 1e-9, 0.01 + 1.1e-9, 1.0 - 1e-9};
    for (std::size_t j = 0; j < 4; ++j) {
        EXPECT_NEAR(d.lower[j], lower[j], 1e-14) << j;
        EXPECT_NEAR(d.upper[j], upper[j], 1e-14) << j;
    }
}

// However the rows are ordered, each side of a row is read at most twice.
TEST(DerivedSides, TheOrderOfTheRowsCostsNoWork) {
    for (const std::vector<std::size_t> &order :
         {std::vector<std::size_t>{0, 1, 2, 3, 4, 5, 6, 7, 8}, {4, 3, 5, 2, 6, 1, 7, 0, 8}}) {
        const DerivedSides d = chain(8, 0.7, 20.0, order).derive();
        EXPECT_EQ(d.sides, 16);
        EXPECT_EQ(d.entries_read, 66);
        EXPECT_EQ(d.largest_reads, 2);
    }
}

// The first side that is found stays.
TEST(DerivedSides, TheValuesDependOnTheOrder) {
    for (const bool exchanged : {false, true}) {
        StoredRows q;
        q.lower = {-kInf, -1.0};
        q.upper = {kInf, 1.0};
        q.row(-kInf, {{0, 1.0}}, exchanged ? 1e12 : 1.0);
        q.row(-kInf, {{0, 1.0}}, exchanged ? 1.0 : 1e12);
        q.row(-kInf, {{0, 1.0}, {1, 1.0}}, 0.0);
        q.row(1e-5, {{0, 1.0}, {1, 1.0}}, kInf);
        const DerivedSides d = q.derive();
        EXPECT_EQ(d.sides, 2);
        EXPECT_NEAR(d.upper[0], exchanged ? 1e12 : 1.0, exchanged ? 1.0 : 1e-8);
        EXPECT_NEAR(d.lower[0], -1.0 + 1e-5, 1e-8);
    }
}

// One side of a random row: no derived side is inside the exact one, and none is far outside.
TEST(DerivedSides, NoAcceptedPointIsCutOff) {
    Draw draw(20261227);
    for (int c = 0; c < 8000; ++c) {
        const auto n = static_cast<std::size_t>(1 + draw.below(6));
        const int size = draw.below(2) == 0 ? 0 : 27;
        const auto number = [&] {
            return std::ldexp(static_cast<double>(draw.below(2001) - 1000) / 7.0, -7) *
                   std::ldexp(1.0, static_cast<int>(draw.below(size + 1)));
        };
        StoredRows q;
        std::vector<StoredRows::Entry> entries;
        const auto open = static_cast<std::size_t>(draw.below(static_cast<std::int64_t>(n)));
        double terms = 0.0;
        for (std::size_t j = 0; j < n; ++j) {
            double a = number();
            a = a == 0.0 ? 1.0 / 3.0 : a;
            entries.push_back({j, a});
            const double one = number();
            const double other = number();
            q.lower.push_back(j == open ? -kInf : std::min(one, other));
            q.upper.push_back(j == open ? kInf : std::max(one, other));
            terms += j == open ? 0.0 : std::abs(a) * std::max(std::abs(one), std::abs(other));
        }
        const std::int64_t zeros = draw.below(8);
        for (std::int64_t z = 0; z < zeros; ++z) {
            q.lower.push_back(-kInf);
            q.upper.push_back(kInf);
            entries.push_back({q.lower.size() - 1, 0.0});
        }
        const double b = number();
        const bool below = draw.below(2) == 0;
        q.row(below ? b : -kInf, entries, below ? kInf : b, static_cast<int>(draw.below(9)) - 4);
        const DerivedSides d = q.derive();
        ASSERT_EQ(d.sides, 1) << c;
        ASSERT_TRUE(q.follow(d.lower, d.upper)) << c;
        const double a = entries[open].value;
        const double slack = 1e-13 * (terms + std::abs(b)) / std::abs(a);
        const bool above = d.upper[open] < kInf;
        const double inside = above ? d.upper[open] - slack - 1e-13 * std::abs(d.upper[open])
                                    : d.lower[open] + slack + 1e-13 * std::abs(d.lower[open]);
        ASSERT_FALSE(q.bounds(0, open, above, inside, {q.lower, q.upper})) << c;
    }
}

TEST(DerivedSides, RowsWithStoredZerosAndLargeSides) {
    StoredRows q;
    q.lower.assign(6, -kInf);
    q.upper.assign(6, kInf);
    q.lower[1] = 1.0;
    q.upper[1] = 2.0;
    q.row(-kInf, {{0, 3.0}, {1, 1.0}, {2, 0.0}, {3, 0.0}, {4, 0.0}, {5, 0.0}}, 1e12);
    const DerivedSides d = q.derive();
    EXPECT_EQ(d.sides, 1);
    EXPECT_NEAR(d.upper[0], 1e12 / 3.0, 1.0);
    EXPECT_TRUE(q.follow(d.lower, d.upper));

    StoredRows negative; // the divisor of a negative right side is the larger one
    negative.lower = {-kInf};
    negative.upper = {kInf};
    negative.row(-kInf, {{0, 1.0}}, -1e12);
    const DerivedSides e = negative.derive();
    EXPECT_LT(e.upper[0], -1e12 + 1.0);
    EXPECT_TRUE(negative.follow(e.lower, e.upper));
}

// Several rows: every side follows in exact arithmetic, and which sides are found does not depend
// on the order of the rows.
TEST(DerivedSides, RandomRowsInTwoOrders) {
    Draw draw(20261228);
    std::int64_t found = 0;
    for (int c = 0; c < 3000; ++c) {
        const auto n = static_cast<std::size_t>(2 + draw.below(5));
        const auto m = static_cast<std::size_t>(1 + draw.below(7));
        const auto number = [&] { return static_cast<double>(draw.below(41) - 20) / 3.0; };
        StoredRows one;
        for (std::size_t j = 0; j < n; ++j) {
            const double x = number();
            one.lower.push_back(draw.below(2) == 0 ? -kInf : x);
            one.upper.push_back(draw.below(2) == 0 ? kInf : x + static_cast<double>(draw.below(9)));
        }
        StoredRows two = one;
        struct Row {
            double least;
            std::vector<StoredRows::Entry> entries;
            double most;
        };
        std::vector<Row> rows(m);
        for (Row &r : rows) {
            for (std::size_t j = 0; j < n; ++j) {
                if (draw.below(2) == 0) {
                    r.entries.push_back({j, draw.below(6) == 0 ? 0.0 : number()});
                }
            }
            const double b = number();
            r.least = draw.below(3) == 0 ? -kInf : b;
            r.most = draw.below(3) == 0 ? kInf : b + static_cast<double>(draw.below(3));
        }
        for (std::size_t i = 0; i < m; ++i) {
            one.row(rows[i].least, rows[i].entries, rows[i].most);
            const Row &r = rows[m - 1 - i];
            two.row(r.least, r.entries, r.most, 3);
        }
        const DerivedSides d = one.derive();
        const DerivedSides e = two.derive();
        found += d.sides;
        for (const auto &[q, r] : {std::pair{&one, &d}, std::pair{&two, &e}}) {
            ASSERT_TRUE(q->follow(r->lower, r->upper)) << c;
            ASSERT_LE(r->largest_reads, 2) << c;
            ASSERT_LE(r->entries_read, 4 * static_cast<std::int64_t>(q->value.size())) << c;
        }
        ASSERT_EQ(d.sides, e.sides) << c;
        for (std::size_t j = 0; j < n; ++j) {
            ASSERT_LE(d.lower[j], d.upper[j]) << c;
            ASSERT_EQ(d.lower[j] == -kInf, e.lower[j] == -kInf) << c;
            ASSERT_EQ(d.upper[j] == kInf, e.upper[j] == kInf) << c;
        }
    }
    EXPECT_GT(found, 3000);
}

// x free with a x <= 1.
TEST(DerivedSides, ValuesAtTheEndsOfTheRange) {
    const auto upper = [](double a, double most = 1.0) {
        StoredRows q;
        q.lower = {-kInf};
        q.upper = {kInf};
        q.row(-kInf, {{0, a}}, most);
        const DerivedSides d = q.derive();
        EXPECT_EQ(d.sides, d.upper[0] < kInf ? 1 : 0);
        return d.upper[0];
    };
    EXPECT_EQ(upper(0x1p-1074), kInf); // the divisor is rounded down to 0
    EXPECT_EQ(upper(1e-21), kInf);     // not below infinite_bound
    EXPECT_NEAR(upper(1e-19), 1e19, 2e10);
    EXPECT_GT(upper(1e-19), 1e19);
    EXPECT_EQ(upper(1.0, kInf), kInf);

    StoredRows q; // the product overflows
    q.lower = {1e19, -kInf};
    q.upper = {2e19, kInf};
    q.row(-kInf, {{0, 1e300}, {1, 1.0}}, 1.0);
    EXPECT_EQ(q.derive().sides, 0);

    Draw draw(20261229);
    for (int c = 0; c < 4000; ++c) {
        StoredRows r;
        std::vector<StoredRows::Entry> entries;
        for (std::size_t j = 0; j < 3; ++j) {
            const double mantissa = 1.0 + static_cast<double>(draw.below(1000)) / 1000.0;
            const double a = std::ldexp(mantissa, static_cast<int>(draw.below(2096)) - 1074);
            entries.push_back({j, draw.below(2) == 0 ? a : -a});
            r.lower.push_back(j == 0 ? -kInf : -1.0 / 3.0);
            r.upper.push_back(j == 0 ? kInf : 7.0);
        }
        r.row(-kInf, entries, static_cast<double>(draw.below(7) - 3));
        const DerivedSides d = r.derive();
        ASSERT_FALSE(std::isnan(d.lower[0]) || std::isnan(d.upper[0])) << c;
        ASSERT_TRUE(r.follow(d.lower, d.upper)) << c;
    }
}

TEST(DerivedSides, CrossedRowsAndBoxes) {
    StoredRows q; // x >= 1.5e-9 and x <= 0
    q.lower = {-kInf};
    q.upper = {kInf};
    q.row(1.5e-9, {{0, 1.0}}, 0.0);
    DerivedSides d = q.derive();
    EXPECT_NEAR(d.lower[0], 0.5e-9, 1e-20);
    EXPECT_NEAR(d.upper[0], 1e-9, 1e-20);

    q.upper = {-1.0}; // the row says x >= 0.5e-9: the box stays ordered
    d = q.derive();
    EXPECT_EQ(d.sides, 1);
    EXPECT_EQ(d.lower, q.upper);
    EXPECT_EQ(d.upper, q.upper);

    q.lower = {-3.0}; // nothing is missing
    d = q.derive();
    EXPECT_EQ(d.sides, 0);
    EXPECT_EQ(d.lower, q.lower);
    EXPECT_EQ(d.upper, q.upper);
}

TEST(DerivedSides, RefusesInconsistentSizes) {
    StoredRows q;
    q.lower = {-kInf};
    q.upper = {kInf};
    q.row(0.0, {{0, 1.0}}, 0.0);
    StoredRows wrong = q;
    wrong.upper.push_back(1.0);
    EXPECT_THROW((void)wrong.derive(), std::invalid_argument);
    wrong = q;
    wrong.row_lower.push_back(1.0);
    EXPECT_THROW((void)wrong.derive(), std::invalid_argument);
    wrong = q;
    wrong.row_upper.clear();
    EXPECT_THROW((void)wrong.derive(), std::invalid_argument);
    wrong = q;
    wrong.value.clear();
    EXPECT_THROW((void)wrong.derive(), std::invalid_argument);
}

} // namespace

// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// Sides derived from the rows, against exact arithmetic.

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <stdexcept>
#include <utility>
#include <vector>

#include <gtest/gtest.h>

#include <hven/detail/qp/kernel/block_bounds.h>
#include <hven/detail/qp/kernel/column_blocks.h>
#include <hven/detail/qp/kernel/derived_sides.h>
#include <hven/detail/qp/kernel/fp_outward.h>

#include "qp/support/basis_test_support.h"
#include "qp/support/derived_sides_oracle.h"

namespace {

using hven::basis_test::Draw;
using hven::detail::cert::bound_block;
using hven::detail::cert::DerivedSides;
using hven::detail::cert::largest_derived_term;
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
    std::int64_t blocks = 0;
    for (int c = 0; c < 8000; ++c) {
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
            ASSERT_TRUE(q->follow(r->lower, r->upper, 4)) << c;
            blocks += r->blocks_used;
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
    EXPECT_GT(found, 8000);
    EXPECT_GT(blocks, 100);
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

// ---- blocks -------------------------------------------------------------------------------------

using Entries = std::vector<StoredRows::Entry>;

void expect_nothing(const DerivedSides &d, const StoredRows &q) {
    EXPECT_EQ(d.sides, 0);
    EXPECT_EQ(d.lower, q.lower);
    EXPECT_EQ(d.upper, q.upper);
}

StoredRows free_columns(std::size_t n) {
    StoredRows q;
    q.lower.assign(n, -kInf);
    q.upper.assign(n, kInf);
    return q;
}

// z_0 in [0, 1], z_1 and z_2 free, in two rows that determine them, and z_1 + z_2 >= 4, after the
// columns that are there.
void add_implicit_step(StoredRows &q) {
    const std::size_t z = q.lower.size();
    q.lower.insert(q.lower.end(), {0.0, -kInf, -kInf});
    q.upper.insert(q.upper.end(), {1.0, kInf, kInf});
    q.row(0.0, {{z, -0.1}, {z + 1, 1.0}, {z + 2, -0.1}}, 0.0);
    q.row(0.0, {{z, -0.3}, {z + 1, 0.1}, {z + 2, 1.0}}, 0.0);
    q.row(4.0, {{z + 1, 1.0}, {z + 2, 1.0}}, kInf);
}

void expect_step_bounded(const DerivedSides &d) {
    const std::size_t z = d.lower.size() - 3;
    EXPECT_EQ(d.sides, 4);
    EXPECT_EQ(d.blocks_used, 1);
    EXPECT_NEAR(d.lower[z + 1], 0.0, 1e-7);
    EXPECT_NEAR(d.upper[z + 1], 0.1287129, 1e-7);
    EXPECT_NEAR(d.lower[z + 2], -0.0099010, 1e-7);
    EXPECT_NEAR(d.upper[z + 2], 0.2970297, 1e-7);
}

TEST(DerivedSides, AnImplicitStep) {
    StoredRows q;
    add_implicit_step(q);
    const DerivedSides d = q.derive();
    expect_step_bounded(d);
    EXPECT_TRUE(q.follow(d.lower, d.upper, 2));
    EXPECT_FALSE(q.follow(d.lower, d.upper)); // no single row says it
}

// The rounding of the rows matters where the block is near a singular one: the ends of the range
// that the row test accepts, x_0 down to -990000.0000003347 and x_1 up to 1000000.000000333.
TEST(DerivedSides, ABlockKeepsTheAcceptedPoints) {
    StoredRows q = free_columns(2);
    q.row(1e4, {{0, 1.0}, {1, 1.0}}, 1e4);
    q.row(2e4, {{0, 1.0}, {1, 1.01}}, 2e4);
    const DerivedSides d = q.derive();
    EXPECT_EQ(d.blocks_used, 1);
    EXPECT_LE(d.lower[0], -990000.0000003347);
    EXPECT_GE(d.upper[1], 1000000.000000333);
    EXPECT_NEAR(d.lower[0], -990000.0, 1e-5);
    EXPECT_NEAR(d.upper[1], 1000000.0, 1e-5);
    EXPECT_TRUE(q.follow(d.lower, d.upper, 2));
}

TEST(DerivedSides, ABlockNearASingularOne) {
    for (const double e : {0.0, 0x1p-52, 0x1p-49, 0x1p-40}) {
        StoredRows q = free_columns(2);
        q.row(1.0, {{0, 1.0}, {1, 1.0}}, 1.0);
        q.row(2.0, {{0, 1.0}, {1, 1.0 + e}}, 2.0);
        const DerivedSides d = q.derive();
        EXPECT_EQ(d.blocks_singular, e == 0x1p-40 ? 0 : 1);
        EXPECT_EQ(d.blocks_used, e == 0x1p-40 ? 1 : 0);
        if (e == 0x1p-40) {
            EXPECT_EQ(d.sides, 4);
            EXPECT_TRUE(q.follow(d.lower, d.upper, 2));
        } else {
            expect_nothing(d, q);
        }
    }
}

// A row that a successful search has read can be needed by a later one.
TEST(DerivedSides, ThreeRowsInThreeVariables) {
    StoredRows q = free_columns(3);
    q.row(1.0, {{0, 1.0}, {2, 1.0}}, 1.0);
    q.row(2.0, {{1, 1.0}, {2, 1.0}}, 2.0);
    q.row(3.0, {{0, 1.0}, {1, 1.0}}, 3.0);
    const DerivedSides d = q.derive();
    EXPECT_EQ(d.search_entries, 6);
    EXPECT_EQ(d.blocks_used, 1);
    EXPECT_EQ(d.sides, 6);
    EXPECT_NEAR(d.lower[0], 1.0, 1e-8);
    EXPECT_NEAR(d.upper[1], 2.0, 1e-8);
    EXPECT_NEAR(d.upper[2], 0.0, 1e-8);
    EXPECT_TRUE(q.follow(d.lower, d.upper, 3));
}

// A block that a second one depends on, and a chain behind both.
TEST(DerivedSides, BlocksInTurn) {
    StoredRows q = free_columns(5);
    q.row(0.0, {{0, 1.0}, {1, 1.0}, {2, -1.0}}, 0.0); // needs the second block
    q.row(1.0, {{0, 1.0}, {1, -1.0}}, 1.0);
    q.row(3.0, {{2, 1.0}, {3, 1.0}}, 3.0);
    q.row(1.0, {{2, 1.0}, {3, -1.0}}, 1.0);
    q.row(0.0, {{4, 1.0}, {0, -2.0}}, 0.0); // a single row after both
    const DerivedSides d = q.derive();
    EXPECT_EQ(d.blocks_used, 2);
    EXPECT_EQ(d.sides, 10);
    EXPECT_NEAR(d.upper[2], 2.0, 1e-8);
    EXPECT_NEAR(d.upper[0], 1.5, 1e-7);
    EXPECT_NEAR(d.lower[4], 3.0, 1e-7);
    EXPECT_LE(d.largest_reads, 2);
    EXPECT_TRUE(q.follow(d.lower, d.upper, 2));
}

// Steps with two free controls each beside an unrelated block. The rows that a search read in vain
// are not read again.
TEST(DerivedSides, SearchesInVainCostLittle) {
    for (const std::size_t steps : {std::size_t{16}, std::size_t{32}, std::size_t{256}}) {
        StoredRows q = free_columns(3 * steps + 1);
        for (std::size_t i = 0; i < steps; ++i) {
            q.row(0.0, {{3 * i, -1.0}, {3 * i + 1, 0.1}, {3 * i + 2, 0.1}, {3 * i + 3, 1.0}}, 0.0);
        }
        add_implicit_step(q);
        const DerivedSides d = q.derive();
        expect_step_bounded(d);
        EXPECT_EQ(d.search_entries, static_cast<std::int64_t>(6 * steps + 2));
    }
}

// The search has a limit, and what it costs depends on the order of the columns: a parameter of
// all steps before them or after them.
TEST(DerivedSides, TheLimitOfTheSearch) {
    constexpr std::size_t kSteps = 150;
    constexpr double kStep = 0x1p-5;
    for (const bool parameter_first : {true, false}) {
        StoredRows q = free_columns(2 * kSteps + 3);
        const std::size_t p = parameter_first ? 0 : 2 * kSteps + 2;
        const auto x = [&](std::size_t k) { return 2 * k + (parameter_first ? 1 : 0); };
        for (std::size_t k = 0; k < kSteps; ++k) {
            const auto step = [&](std::size_t to, std::size_t other, double a) {
                Entries e{{to + 2, 1.0}, {to, -1.0}, {other, a}, {p, -kStep}};
                std::sort(e.begin(), e.end(),
                          [](const auto &u, const auto &v) { return u.column < v.column; });
                q.row(0.0, e, 0.0);
            };
            step(x(k), x(k) + 1, -kStep);
            step(x(k) + 1, x(k), kStep);
        }
        add_implicit_step(q);
        const DerivedSides d = q.derive();
        EXPECT_EQ(d.search_stopped, parameter_first);
        if (parameter_first) {
            EXPECT_EQ(d.search_entries, 19425);
            EXPECT_EQ(d.entries_read, 0);
            EXPECT_EQ(d.blocks_used, 0);
            expect_nothing(d, q);
        } else {
            EXPECT_EQ(d.search_entries, 1951);
            EXPECT_EQ(d.entries_read, 28);
            expect_step_bounded(d);
        }
    }
}

TEST(DerivedSides, TheLargestTermOfADerivedSide) {
    StoredRows q = free_columns(5);
    q.upper[3] = 2.0;
    q.row(0.0, {{0, 1.0}, {1, 1.0}, {2, 0.1}, {3, 1.0}}, 0.0, 5);
    q.row(0.0, {{0, 1.0}, {1, -1.0}, {2, 0.3}, {4, 1.0}}, 0.0);
    DerivedSides d;
    d.lower = {-1.0, -10.0, -1e18, -9.0, -1e30};
    d.upper = {9.0, 7.0, 1e19, 2.0, 1e30};
    const auto label = [&](const std::vector<double> &y) {
        return largest_derived_term({q.start, q.column, q.value, {}, {}, q.exponent}, y, q.lower,
                                    q.upper, d);
    };
    EXPECT_EQ(label({1.0, 0.0}), 2);
    EXPECT_EQ(label({0.0, 0.0}), -1);
    d.lower[2] = -1.0;
    d.upper[2] = 1.0;
    EXPECT_EQ(label({1.0, 0.0}), 1);  // 10 in x_1 and 9 in x_3
    EXPECT_EQ(label({-1.0, 0.0}), 0); // 9 in x_0; the side of x_3, 2, is not a derived one
    d.upper[1] = 9.0;
    EXPECT_EQ(label({-1.0, 0.0}), 0); // the first of two
    q.upper[3] = 20.0;
    d.upper[3] = 20.0;
    EXPECT_EQ(label({-1.0, 0.0}), 0); // 20 in x_3 now, but not derived either
    // 3 * 0.1 - 0.3 is 2.8e-17 in exact arithmetic and 5.6e-17 in doubles: a side is needed.
    d.lower = {0.0, 0.0, -1e19, 0.0, 0.0};
    d.upper = {0.0, 0.0, 0.0, 2.0, 0.0};
    EXPECT_EQ(label({3.0, -1.0}), 2);
    EXPECT_THROW((void)label({1.0}), std::invalid_argument);
}

TEST(BlockBounds, WhatIsNoNumberGivesNoBox) {
    const double nan = std::numeric_limits<double>::quiet_NaN();
    const std::vector<double> eye{1.0, 0.0, 0.0, 1.0};
    const std::vector<double> least{1.0, 2.0};
    const std::vector<double> most{1.5, 2.0};
    const std::vector<double> gamma{0x1p-51, 0x1p-51};
    std::vector<double> lower(2);
    std::vector<double> upper(2);
    const auto bound = [&](const std::vector<double> &d, const std::vector<double> &c,
                           const std::vector<double> &l, const std::vector<double> &u) {
        return bound_block(d, c, l, u, gamma, lower, upper);
    };
    ASSERT_TRUE(bound(eye, eye, least, most));
    EXPECT_LE(lower[0], 1.0);
    EXPECT_GE(upper[0], 1.5);
    EXPECT_NEAR(lower[0], 1.0, 1e-14);
    EXPECT_NEAR(upper[1], 2.0, 1e-14);
    for (std::size_t t = 0; t < 4; ++t) {
        for (const double bad : {nan, kInf, -kInf}) {
            std::vector<double> c = eye;
            c[t] = bad;
            EXPECT_FALSE(bound(eye, c, least, most)) << t;
            EXPECT_FALSE(bound(c, eye, least, most)) << t;
            // The products with a middle of 0 hide it from the first sums.
            EXPECT_FALSE(bound(eye, c, {0.0, 0.0}, {0.0, 0.0})) << t;
        }
    }
    EXPECT_FALSE(bound(eye, eye, {-kInf, 2.0}, most));
    EXPECT_FALSE(bound(eye, eye, least, {1.5, kInf}));
    EXPECT_FALSE(bound(eye, {2.0, 0.0, 0.0, 1.0}, least, most)); // a row sum of 1
    EXPECT_THROW((void)bound(eye, {1.0}, least, most), std::invalid_argument);
}

// With C = 1 above a diagonal of 1 the first unknown is 1 + 7 * 2^-53. Rounded to nearest, the sum
// stays at 1 after each of the seven terms, and the error of I - C D is below 1.1 * 2^-52.
TEST(BlockBounds, TheBoxHasTheErrorOfTheMiddle) {
    constexpr std::size_t kSize = 8;
    std::vector<double> matrix(kSize * kSize, 0.0);
    std::vector<double> inverse(kSize * kSize, 0.0);
    for (std::size_t i = 0; i < kSize; ++i) {
        matrix[i * kSize + i] = 1.0;
        inverse[i * kSize + i] = 1.0;
        if (i > 0) {
            matrix[i] = -0x1p-53;
            inverse[i] = 0x1p-53;
        }
    }
    const std::vector<double> side(kSize, 1.0);
    const std::vector<double> gamma(kSize, 0.0);
    std::vector<double> lower(kSize);
    std::vector<double> upper(kSize);
    ASSERT_TRUE(bound_block(matrix, inverse, side, side, gamma, lower, upper));
    EXPECT_LE(lower[0], 1.0);
    EXPECT_GE(upper[0], 1.0 + 0x1p-50); // the first double above 1 + 3.5 * 2^-52
    EXPECT_LE(upper[0], 1.0 + 0x1p-48);
}

// x = 1 +- |x| / 4 holds between 4/5 and 4/3; a quarter of the middle alone would end at 5/4.
TEST(BlockBounds, TheErrorCountsFromTheLargestPoint) {
    std::vector<double> lower(1);
    std::vector<double> upper(1);
    const std::vector<double> one{1.0};
    ASSERT_TRUE(bound_block(one, one, one, one, std::vector<double>{0.25}, lower, upper));
    EXPECT_LE(lower[0], 0.8);
    EXPECT_GE(upper[0], 4.0 / 3.0);
    EXPECT_NEAR(upper[0], 4.0 / 3.0, 1e-14);
}

// The operations of the reading, repeated in the written order: x_1 has no upper side, and one term
// lies before it and one after it. The outward rounding of the last two sums is not needed for
// a bound, to first order in the unit roundoff, because the others cover it: it is held only here.
TEST(DerivedSides, OneRowBitForBit) {
    using namespace hven::detail::cert;
    Draw draw(20261231);
    const auto number = [&](double least) {
        return least + static_cast<double>(draw.below(1 << 30)) / 0x1.8p29;
    };
    for (int c = 0; c < 200; ++c) {
        SCOPED_TRACE(c);
        const std::array<double, 3> a{number(0.5), number(0.5), number(0.5)};
        const std::array<double, 3> x{number(1.0), 0.0, number(1.0)}; // the lower sides
        const double side = 8.0 + number(1.0);
        StoredRows q = free_columns(3);
        q.lower[0] = x[0];
        q.lower[2] = x[2];
        q.row(-kInf, {{0, a[0]}, {1, a[1]}, {2, a[2]}}, side);
        const DerivedSides d = q.derive();

        const double k = 4.0 * kUnitRoundoff;
        const double gamma = div_up(k, 1.0 - k);
        const double norm1 = add_up(add_up(add_up(0.0, a[0]), a[1]), a[2]);
        const double underflow = mul_up(add_up(3.0, norm1), kEtaSubnormal);
        const double most =
            add_up(side, add_up(q.tolerance, add_up(mul_up(gamma, side), underflow)));
        const auto term = [&](std::size_t j) {
            return sub_dn(mul_dn(a[j], x[j]), mul_up(gamma, mul_up(a[j], x[j])));
        };
        const double others = add_dn(add_dn(0.0, term(0)), add_dn(0.0, term(2)));
        const double rest = sub_up(most, others);
        ASSERT_GT(rest, 0.0);
        EXPECT_EQ(d.upper[1], div_up(rest, mul_dn(a[1], sub_dn(1.0, gamma))));
    }
}

// Two terms that nearly cancel, each with a full significand. Their products have to be rounded
// down: rounded up, they give x_2 <= -1.0e-15, and points up to -1.6e-16 pass the row test.
TEST(DerivedSides, TheTermsOfARowAreRoundedDown) {
    StoredRows q = free_columns(3);
    q.lower[0] = 0x1.dea153a8f6bfap+3;
    q.lower[1] = -0x1.092a3a96b97bcp+4;
    q.tolerance = 0x1.092063d99e744p-70;
    q.row(-kInf, {{0, 0x1.55e17d2863181p-3}, {1, 0x1.348d5ef776931p-3}, {2, 0x1.b771f45668647p-2}},
          0.0);
    const DerivedSides d = q.derive();
    EXPECT_TRUE(q.bounds(0, 2, true, d.upper[2], {q.lower, q.upper}));
    EXPECT_FALSE(q.bounds(0, 2, true, -1.0e-15, {q.lower, q.upper}));
    EXPECT_LT(d.upper[2], 1e-14);
}

// Two columns in two rows are one block. A search that reaches its limit gives no pairs either.
TEST(ColumnBlocks, AStoppedSearchGivesNoBlock) {
    const std::vector<std::int64_t> start{0, 2, 4};
    const std::vector<std::int64_t> column{0, 1, 0, 1};
    const std::vector<double> value{1.0, 1.0, 1.0, -1.0};
    const std::vector<std::uint8_t> all{1, 1};
    const auto find = [&](std::int64_t limit) {
        return hven::detail::cert::find_blocks(start, column, value, all, all, limit);
    };
    const auto whole = find(100);
    EXPECT_FALSE(whole.stopped);
    EXPECT_EQ(whole.column, (std::vector<std::size_t>{0, 1}));
    // The first search reads one entry and finds a row, the second one stops.
    const auto stopped = find(1);
    EXPECT_TRUE(stopped.stopped);
    EXPECT_GT(stopped.entries_read, 1);
    EXPECT_TRUE(stopped.column.empty());
    EXPECT_TRUE(stopped.row.empty());
}

// One of these errors makes the row sum exactly 1, where nothing bounds the points. x = 1 is always
// one of them.
TEST(BlockBounds, ARowSumNearOneGivesTheTruthOrNoBox) {
    const std::vector<double> one{1.0};
    int given = 0;
    int refused = 0;
    double gamma = 1.0;
    for (int k = 0; k < 40; ++k) {
        std::vector<double> lower(1);
        std::vector<double> upper(1);
        if (bound_block(one, one, one, one, std::vector<double>{gamma}, lower, upper)) {
            ++given;
            EXPECT_LE(lower[0], 1.0) << k;
            EXPECT_GE(upper[0], 1.0) << k;
        } else {
            ++refused;
        }
        gamma = std::nextafter(gamma, 0.0);
    }
    EXPECT_GT(given, 0);
    EXPECT_GT(refused, 0);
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

// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// The limits of the reduced gradient of one column, against exact arithmetic.

#include <cmath>
#include <limits>
#include <stdexcept>
#include <vector>

#include <gtest/gtest.h>

#include <hven/detail/qp/kernel/dual_limits.h>

#include "qp/support/basis_test_support.h"
#include "qp/support/cert_exact_oracle.h"

#if defined(__x86_64__) || defined(_M_X64)
#include <immintrin.h>
#elif defined(__aarch64__)
#include "qp/support/fp_control_aarch64.h"
#endif

namespace {

using namespace hven::detail::cert;
using namespace cert_oracle;
using Row = std::vector<double>;

constexpr double kInf = std::numeric_limits<double>::infinity();
constexpr double kNaN = std::numeric_limits<double>::quiet_NaN();
constexpr double kMax = std::numeric_limits<double>::max();
constexpr double kTol = 1e-9;

struct Columns {
    Index m = 0;
    std::vector<Index> start{0};
    std::vector<Index> row;
    std::vector<double> value;
    explicit Columns(const std::vector<Row> &columns) {
        for (const Row &c : columns) {
            m = static_cast<Index>(c.size());
            for (std::size_t i = 0; i < c.size(); ++i) {
                if (c[i] != 0.0) {
                    row.push_back(static_cast<Index>(i));
                    value.push_back(c[i]);
                }
            }
            start.push_back(static_cast<Index>(row.size()));
        }
    }
    [[nodiscard]] SparseColumns view() const { return {m, start, row, value}; }
};

struct Hessian {
    std::vector<Index> outer{0};
    std::vector<Index> inner;
    std::vector<double> values;
    explicit Hessian(const std::vector<Row> &rows) {
        for (const Row &r : rows) {
            for (std::size_t j = 0; j < r.size(); ++j) {
                if (r[j] != 0.0) {
                    inner.push_back(static_cast<Index>(j));
                    values.push_back(r[j]);
                }
            }
            outer.push_back(static_cast<Index>(inner.size()));
        }
    }
    [[nodiscard]] SymCsrView view() const {
        return {static_cast<Index>(outer.size()) - 1, outer.data(), inner.data(), values.data()};
    }
};

Dyadic larger(const Dyadic &a, const Dyadic &b) { return dy_cmp(a, b) < 0 ? b : a; }

// Whether v is at most the exact number, and at least the double `steps` below it.
void expect_just_below(double v, const Dyadic &exact, int steps) {
    EXPECT_LE(dy_cmp(decode(v), exact), 0);
    for (int k = 0; k < steps; ++k) {
        v = std::nextafter(v, kInf);
    }
    EXPECT_GE(dy_cmp(decode(v), exact), 0);
}

class DualLimits : public ::testing::Test {
  protected:
    void SetUp() override {
        if (!FpEnvGuard::supported()) {
            GTEST_SKIP() << "no guard for this environment";
        }
    }
};

TEST_F(DualLimits, TheUnitIsThatOfTheColumnsOwnGradient) {
    const Columns a({{2.0, -3.0}});
    for (const double g : {0.0, 0.5, 1.0, -1.7, -3e8, 0x1p900}) {
        SCOPED_TRACE(g);
        const Dyadic one = decode(1.0);
        const Dyadic size = dy_abs(decode(g));
        for (const Row &y : {Row{0.0, 0.0}, Row{5.0, -7.0}, Row{1e12, 1e12}}) {
            const ColumnLimit l = column_limit(a.view(), 0, g, 0.0, y, kTol);
            ASSERT_TRUE(l.formed);
            expect_just_below(l.unit, dy_mul(decode(kTol), larger(one, size)), 2);
        }
    }
}

// 10 cap <= tolerance min(1, obj col) exactly, and less than it by a few roundings only.
TEST_F(DualLimits, ThePriceCapIsATenthOfWhatTheCallerAsks) {
    const Dyadic one = decode(1.0);
    for (const double tol : {1e-6, 0x1p-20, 3e-9}) {
        for (const double obj : {1.0, 0.1, 1e-7, 3e5}) {
            for (const double col : {1.0, 0.1, 7.0, 0x1p-17}) {
                SCOPED_TRACE(::testing::Message() << tol << ' ' << obj << ' ' << col);
                const Dyadic unit = dy_mul(decode(obj), decode(col));
                const Dyadic asked = dy_mul(decode(tol), dy_cmp(unit, one) < 0 ? unit : one);
                const double cap = price_cap(tol, obj, col);
                const Dyadic ten = decode(10.0);
                EXPECT_LE(dy_cmp(dy_mul(ten, decode(cap)), asked), 0);
                EXPECT_GT(dy_cmp(dy_mul(ten, decode(cap * (1.0 + 0x1p-49))), asked), 0);
            }
        }
    }
    // The product of the units overflows: they ask for nothing more than the tolerance.
    EXPECT_EQ(price_cap(1e-6, 1e200, 1e200), price_cap(1e-6, 2.0, 1.0));
    // No normal double is small enough.
    EXPECT_EQ(price_cap(1e-6, 1e-200, 1e-200), std::numeric_limits<double>::min());
    EXPECT_EQ(price_cap(1e-6, 1e-303, 1.0), std::numeric_limits<double>::min());
    for (const double bad : {0.0, -1.0, kInf, -kInf, std::numeric_limits<double>::quiet_NaN()}) {
        SCOPED_TRACE(bad);
        EXPECT_TRUE(std::isnan(price_cap(bad, 1.0, 1.0)));
        EXPECT_TRUE(std::isnan(price_cap(1e-6, bad, 1.0)));
        EXPECT_TRUE(std::isnan(price_cap(1e-6, 1.0, bad)));
    }
}

TEST_F(DualLimits, ACapCutsTheUnit) {
    const Columns a({{2.0, -3.0}});
    const Row y{5.0, -7.0};
    const double g = 40.0;
    const double e = 0.5;
    const ColumnLimit plain = column_limit(a.view(), 0, g, 0.0, y, kTol);
    const ColumnLimit plain_end = column_limit_at_end(a.view(), 0, g, e, y, kTol);
    ASSERT_TRUE(plain.formed && plain_end.formed);
    const auto limits = [](const ColumnLimit &l) {
        return Row{l.unit, l.rounding, work_limit(l), newton_limit(l), kept_limit(l), end_limit(l)};
    };
    const double below = 0x1p-30;
    ASSERT_LT(below, plain.unit);
    ASSERT_LT(below, plain_end.unit);
    const double above = 2.0 * (plain.unit > plain_end.unit ? plain.unit : plain_end.unit);

    const Row expected = limits(plain);
    const Row expected_end = limits(plain_end);
    EXPECT_EQ(limits(capped(column_limit(a.view(), 0, g, 0.0, y, kTol), above)), expected);
    EXPECT_EQ(limits(capped(column_limit(a.view(), 0, g, 0.0, y, kTol), kInf)), expected);
    EXPECT_EQ(limits(capped(column_limit_at_end(a.view(), 0, g, e, y, kTol), above)), expected_end);
    EXPECT_EQ(limits(capped(column_limit_at_end(a.view(), 0, g, e, y, kTol), kInf)), expected_end);

    for (const bool at_end : {false, true}) {
        SCOPED_TRACE(at_end);
        const ColumnLimit &base = at_end ? plain_end : plain;
        const ColumnLimit cut = at_end
                                    ? capped(column_limit_at_end(a.view(), 0, g, e, y, kTol), below)
                                    : capped(column_limit(a.view(), 0, g, 0.0, y, kTol), below);
        EXPECT_TRUE(cut.formed);
        EXPECT_EQ(cut.unit, below);
        EXPECT_EQ(cut.rounding, base.rounding);
        EXPECT_EQ(work_limit(cut), below);
        EXPECT_LT(newton_limit(cut), newton_limit(base));
        EXPECT_LT(kept_limit(cut), kept_limit(base));
        EXPECT_LT(end_limit(cut), end_limit(base));
    }

    for (const bool at_end : {false, true}) {
        SCOPED_TRACE(at_end);
        const ColumnLimit unformed =
            at_end ? capped(column_limit_at_end(a.view(), 0, g, e, y, kTol), kNaN)
                   : capped(column_limit(a.view(), 0, g, 0.0, y, kTol), kNaN);
        EXPECT_FALSE(unformed.formed);
        EXPECT_TRUE(std::isnan(unformed.unit));
        EXPECT_EQ(unformed.rounding, kInf);
        for (const double limit : {work_limit(unformed), newton_limit(unformed),
                                   kept_limit(unformed), end_limit(unformed)}) {
            EXPECT_EQ(limit, -1.0);
        }
    }
}

TEST_F(DualLimits, TheRoundingIsThatOfTheMultiplier) {
    const Columns a({{0.7, -0.3}, {1.1, 0.0}});
    const Row y{0.3, 1e7};
    for (const Index j : {0, 1}) {
        const ColumnLimit l = column_limit(a.view(), j, 0.1, 1e-15, y, kTol);
        EXPECT_EQ(l.rounding, multiplier_rounding_bound(a.view(), j, 0.1, 1e-15, y));
        EXPECT_GT(l.rounding, 1e-15);
    }
}

TEST_F(DualLimits, EveryLimitIsRoundedDown) {
    static_assert(hven::detail::kDualWork == 1.0);
    hven::basis_test::Draw draw(20261223);
    const auto number = [&] {
        const double v = static_cast<double>(draw.below(1 << 20)) + 0.1;
        return std::ldexp(v, static_cast<int>(draw.below(60)) - 40);
    };
    for (int c = 0; c < 400; ++c) {
        const Columns a({{number(), -number()}});
        const ColumnLimit l =
            column_limit(a.view(), 0, number(), 0.0, Row{number(), number()}, kTol);
        ASSERT_TRUE(l.formed);
        const Dyadic m = decode(l.unit);
        const Dyadic f = decode(l.rounding);
        const Dyadic ten = dy_mul(decode(10.0), m);
        EXPECT_EQ(work_limit(l), l.unit);
        expect_just_below(newton_limit(l), dy_add(m, f), 2);
        expect_just_below(kept_limit(l), dy_add(ten, f), 4);
        expect_just_below(end_limit(l), ten, 2);
    }
}

// The other way: from above, with the error of the gradient added.
TEST_F(DualLimits, TheLimitOfAWeaklyHeldLabelIsRoundedUp) {
    hven::basis_test::Draw draw(20261227);
    for (int c = 0; c < 400; ++c) {
        const double g = std::ldexp(static_cast<double>(draw.below(1 << 20)) - 0x1p19 + 0.1,
                                    static_cast<int>(draw.below(60)) - 40);
        const double error = c % 2 == 0 ? 0.0 : 0x1p-40 * std::fabs(g);
        const Dyadic size = larger(decode(1.0), dy_add(dy_abs(decode(g)), decode(error)));
        const double limit = weak_limit(g, error, kTol);
        const Dyadic exact = dy_mul(dy_mul(decode(10.0), decode(kTol)), size);
        EXPECT_GE(dy_cmp(decode(limit), exact), 0);
        EXPECT_LE(dy_cmp(decode(limit * (1.0 - 0x1p-49)), exact), 0);
    }
    for (const double none : {kNaN, kInf, -kInf, kMax}) {
        EXPECT_EQ(weak_limit(none, kMax, kTol), kInf);
        EXPECT_EQ(weak_limit(1.0, none == kMax ? kInf : std::fabs(none), kTol), kInf);
    }
}

// std::max(1, NaN) is 1, and an infinite F_j would let everything pass.
TEST_F(DualLimits, WithoutItsNumbersAColumnHasNoLimit) {
    const Columns a({{2.0, -3.0}});
    const auto none = [&](double g, double e, const Row &y, double tolerance = kTol) {
        for (const ColumnLimit &l : {column_limit(a.view(), 0, g, e, y, tolerance),
                                     column_limit_at_end(a.view(), 0, g, e, y, tolerance)}) {
            EXPECT_FALSE(l.formed);
            EXPECT_TRUE(std::isnan(l.unit));
            EXPECT_EQ(l.rounding, kInf);
            for (const double limit :
                 {work_limit(l), newton_limit(l), kept_limit(l), end_limit(l)}) {
                EXPECT_EQ(limit, -1.0); // not even 0 is within it
            }
        }
    };
    none(kNaN, 0.0, {0.0, 0.0});
    none(kInf, 0.0, {0.0, 0.0});
    none(1.0, kNaN, {0.0, 0.0});
    none(1.0, kInf, {0.0, 0.0});
    none(1.0, 0.0, {kNaN, 0.0});
    none(1.0, 0.0, {0.0, -kInf});
    none(1.0, 0.0, {kMax, 0.0}); // F_j overflows
    none(1.0, 0.0, {0.0, 0.0}, kNaN);
}

// The same column with row 0 in other units, with another unit of its own, and with the objective
// times a factor; every factor is a power of two.
TEST_F(DualLimits, WhatALimitFollows) {
    const auto read = [&](double row, double column, double factor) {
        const Columns a({{2.0 * row * column, -3.0 * column}, {1.0, 1.0}});
        const Row y{5.0 * factor / row, -7.0 * factor};
        const double g = 40.0 * factor * column;
        const ColumnLimit l = column_limit(a.view(), 0, g, 0.0, y, kTol);
        const ColumnLimit end = column_limit_at_end(a.view(), 0, g, 0x1p-20 * g, y, kTol);
        return Row{l.unit, l.rounding, end_limit(l), end.unit, end.rounding, end_limit(end)};
    };
    const Row here = read(1.0, 1.0, 1.0);
    const auto times = [&](double factor) {
        Row out = here;
        for (double &v : out) {
            v *= factor;
        }
        return out;
    };
    const auto expect_near = [](const Row &found, const Row &expected) {
        for (std::size_t k = 0; k < found.size(); ++k) { // the terms for underflow are no factor
            EXPECT_DOUBLE_EQ(found[k], expected[k]);
        }
    };
    expect_near(read(0x1p30, 1.0, 1.0), here);
    expect_near(read(1.0, 8.0, 1.0), times(8.0));
    expect_near(read(1.0, 1.0, 32.0), times(32.0));
}

// At the end the unit is that of what the size of the exact entry is at least.
TEST_F(DualLimits, AtTheEndTheErrorOfTheGradientIsTakenOff) {
    const Columns a({{2.0, -3.0}});
    const Row y{5.0, -7.0};
    for (const auto &[g, e] : {std::pair{40.0, 0.0},
                               {40.0, 7.5},
                               {-40.0, 7.5},
                               {-3e8, 0x1p-3},
                               {40.0, 39.5},
                               {40.0, 41.0},
                               {1.5, 0x1p-60},
                               {0.0, 0.0}}) {
        SCOPED_TRACE(g);
        SCOPED_TRACE(e);
        const ColumnLimit l = column_limit_at_end(a.view(), 0, g, e, y, kTol);
        ASSERT_TRUE(l.formed);
        const Dyadic least = dy_sub(dy_abs(decode(g)), decode(e));
        expect_just_below(l.unit, dy_mul(decode(kTol), larger(decode(1.0), least)), 3);
        EXPECT_EQ(l.rounding, column_limit(a.view(), 0, g, e, y, kTol).rounding);
    }
}

// min (x0 + x1 - x2 - x3)^2 / 2 - x0 at a point where the sum is 0: g_0 = -1, but its double is
// -2^27, which is nothing but rounding.
TEST_F(DualLimits, AGradientThatIsRoundingGivesNoRoom) {
    const std::vector<Row> rank_one{{1.0, 1.0, -1.0, -1.0},
                                    {1.0, 1.0, -1.0, -1.0},
                                    {-1.0, -1.0, 1.0, 1.0},
                                    {-1.0, -1.0, 1.0, 1.0}};
    const Hessian h(rank_one);
    const Columns a({{}, {}, {}, {}});
    const Row x{0x1p80, 0x1p27, 0x1p80, 0x1p27};
    Row gradient(4);
    Row error(4);
    ASSERT_TRUE(gradient_with_bound(CheckedHessian(h.view()), Row{-1.0, 0.0, 0.0, 0.0}, x, gradient,
                                    error));
    EXPECT_EQ(gradient[0], -0x1p27);
    EXPECT_NEAR(end_limit(column_limit(a.view(), 0, gradient[0], error[0], {}, kTol)), 1.34, 0.01);
    EXPECT_NEAR(end_limit(column_limit_at_end(a.view(), 0, gradient[0], error[0], {}, kTol)), 1e-8,
                1e-20);
}

TEST_F(DualLimits, SizesAreChecked) {
    const Columns a({{1.0}, {2.0}});
    const Row two{0.0, 0.0};
    const Row one{0.0};
    for (const Index j : {-1, 2}) {
        EXPECT_THROW((void)column_limit(a.view(), j, 1.0, 0.0, one, kTol), std::invalid_argument);
        EXPECT_THROW((void)column_limit_at_end(a.view(), j, 1.0, 0.0, one, kTol),
                     std::invalid_argument);
    }
    EXPECT_THROW((void)column_limit(a.view(), 0, 1.0, 0.0, two, kTol), std::invalid_argument);
    EXPECT_THROW((void)column_limit_at_end(a.view(), 0, 1.0, 0.0, two, kTol),
                 std::invalid_argument);
}

TEST_F(DualLimits, TheModeOfTheCallerDoesNotMatter) {
    const Columns a({{0.3}});
    const auto run = [&] {
        const Row y{0x1.8p-1070};
        const ColumnLimit l = column_limit(a.view(), 0, 1.7, 0x1.8p-1070, y, kTol);
        const ColumnLimit end = column_limit_at_end(a.view(), 0, 1.7, 0.1, y, kTol);
        return Row{l.unit,       l.rounding, newton_limit(l), kept_limit(l),
                   end_limit(l), end.unit,   end.rounding,    end_limit(end)};
    };
    const Row expected = run();
    const unsigned before = _mm_getcsr();
    for (const unsigned mode : {0x8040U, 0x4000U}) { // flush both ways; round upward
        _mm_setcsr(before | mode);
        const Row found = run();
        _mm_setcsr(before);
        EXPECT_EQ(found, expected);
    }
}

} // namespace

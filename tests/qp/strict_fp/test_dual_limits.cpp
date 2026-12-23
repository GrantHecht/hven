// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// The limits of the reduced gradient of one column, against exact arithmetic.

#include <cmath>
#include <functional>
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
constexpr double kEta = std::numeric_limits<double>::denorm_min();
constexpr double kTol = 1e-9;
constexpr DualRule kOwn = DualRule::kOwnGradient;
constexpr DualRule kTerms = DualRule::kOwnTerms;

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
void expect_just_above(double v, const Dyadic &exact, int steps) {
    EXPECT_GE(dy_cmp(decode(v), exact), 0);
    for (int k = 0; k < steps; ++k) {
        v = std::nextafter(v, -kInf);
    }
    EXPECT_LE(dy_cmp(decode(v), exact), 0);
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
            const ColumnLimit l = column_limit(a.view(), 0, g, 0.0, y, kTol, kOwn);
            ASSERT_TRUE(l.formed);
            expect_just_below(l.unit, dy_mul(decode(kTol), larger(one, size)), 2);
        }
        const ColumnLimit l = column_limit(a.view(), 0, g, 0.0, Row{5.0, -7.0}, kTol, kTerms);
        const Dyadic terms = dy_add(size, decode(31.0)); // 2 5 + 3 7
        expect_just_below(l.unit, dy_mul(decode(kTol), larger(one, terms)), 6);
    }
}

TEST_F(DualLimits, TheRoundingIsThatOfTheMultiplier) {
    const Columns a({{0.7, -0.3}, {1.1, 0.0}});
    const Row y{0.3, 1e7};
    for (const Index j : {0, 1}) {
        const ColumnLimit l = column_limit(a.view(), j, 0.1, 1e-15, y, kTol, kOwn);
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
            column_limit(a.view(), 0, number(), 0.0, Row{number(), number()}, kTol, kOwn);
        ASSERT_TRUE(l.formed);
        const Dyadic m = decode(l.unit);
        const Dyadic f = decode(l.rounding);
        const Dyadic ten = dy_mul(decode(10.0), m);
        const double more = number();
        EXPECT_EQ(work_limit(l), l.unit);
        expect_just_below(newton_limit(l), dy_add(m, f), 2);
        expect_just_below(kept_limit(l), dy_add(ten, f), 4);
        expect_just_below(end_limit(l), ten, 2);
        expect_just_below(end_limit(l, more), dy_add(ten, decode(more)), 4);
        // The difference may cancel: its error is that of the two terms.
        const Dyadic gap = dy_sub(dy_sub(ten, dy_mul(decode(3.0), f)), decode(passing_limit(l)));
        const double size = 10.0 * l.unit + 3.0 * l.rounding;
        EXPECT_GE(dy_sign(gap), 0);
        EXPECT_LE(dy_cmp(gap, decode(0x1p-50 * size)), 0);
    }
}

// std::max(1, NaN) is 1, and an infinite F_j would let everything pass.
TEST_F(DualLimits, WithoutItsNumbersAColumnHasNoLimit) {
    const Columns a({{2.0, -3.0}});
    const auto none = [&](double g, double e, const Row &y, double tolerance = kTol) {
        for (const DualRule rule : {kOwn, kTerms}) {
            const ColumnLimit l = column_limit(a.view(), 0, g, e, y, tolerance, rule);
            EXPECT_FALSE(l.formed);
            EXPECT_TRUE(std::isnan(l.unit));
            EXPECT_EQ(l.rounding, kInf);
            for (const double limit : {work_limit(l), newton_limit(l), kept_limit(l), end_limit(l),
                                       passing_limit(l), end_limit(l, 1.0)}) {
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
    const ColumnLimit l = column_limit(a.view(), 0, 1.0, 0.0, Row{0.0, 0.0}, kTol, kOwn);
    EXPECT_EQ(end_limit(l, kInf), -1.0);
    EXPECT_EQ(end_limit(l, kNaN), -1.0);
}

// The same column with row 0 in other units, with another unit of its own, and with the objective
// times a factor; every factor is a power of two.
TEST_F(DualLimits, WhatALimitFollows) {
    const Row x{0.7, 3.0};
    const Row low{0.0, 0.0};
    const Row up{9.0, 9.0};
    const auto read = [&](double row, double column, double factor) {
        const Columns a({{2.0 * row * column, -3.0 * column}, {1.0, 1.0}});
        const Hessian h({{0.3 * factor * column, 0.0}, {0.0, 0.0}}); // x_0 as it is
        const Row y{5.0 * factor / row, -7.0 * factor};
        const ColumnLimit l = column_limit(a.view(), 0, 40.0 * factor * column, 0.0, y, kTol, kOwn);
        const ExactAllowance e = exact_allowance(h.view(), x, low, up, a.view(), y, 0);
        return Row{l.unit, l.rounding, end_limit(l), e.room, e.one_unit};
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

TEST_F(DualLimits, TheAllowanceOfTheExactSum) {
    hven::basis_test::Draw draw(7);
    const auto number = [&] {
        const double v = static_cast<double>(draw.below(2001) - 1000) / 7.0;
        return std::ldexp(v, static_cast<int>(draw.below(30)) - 15);
    };
    for (int c = 0; c < 300; ++c) {
        const Hessian h({{number(), number(), number()}, {}, {}});
        const Columns a({{number(), number()}, {0.0, 1.0}, {0.0, 0.0}});
        const Row y{number(), number()};
        const Row x{number(), number(), number()};
        Row low{-kInf, -kInf, -kInf};
        Row up{kInf, kInf, kInf};
        Dyadic sum = dy_zero();
        int terms = 0;
        for (Index t = 0; t < h.outer[1]; ++t) {
            const auto k = static_cast<std::size_t>(h.inner[static_cast<std::size_t>(t)]);
            const Index place = draw.below(4);
            low[k] = place == 1 || place == 3 ? x[k] : -kInf;
            up[k] = place == 2 || place == 3 ? x[k] : kInf;
            if (place == 0) {
                const double v = h.values[static_cast<std::size_t>(t)];
                sum = dy_add(sum, dy_abs(dy_mul(decode(v), decode(x[k]))));
                ++terms;
            }
        }
        for (Index t = 0; t < a.start[1]; ++t) {
            const auto k = static_cast<std::size_t>(t);
            const double v = y[static_cast<std::size_t>(a.row[k])];
            sum = dy_add(sum, dy_abs(dy_mul(decode(a.value[k]), decode(v))));
            ++terms;
        }
        const ExactAllowance e = exact_allowance(h.view(), x, low, up, a.view(), y, 0);
        if (terms == 0) {
            EXPECT_EQ(e.room, 0.0);
            EXPECT_EQ(e.one_unit, 0.0);
            continue;
        }
        const Dyadic eta = dy_mul(decode(terms), decode(kEta));
        expect_just_above(e.one_unit, dy_add(dy_mul(decode(0x1p-53), sum), eta), 16);
        // gamma = k u / (1 - k u): both sides times 1 - k u.
        const double k = terms + 2;
        const Dyadic rest = dy_sub(decode(1.0), decode(k * 0x1p-53));
        const Dyadic right = dy_add(dy_mul(decode(k * 0x1p-53), sum), dy_mul(eta, rest));
        double room = e.room;
        EXPECT_GE(dy_cmp(dy_mul(decode(room), rest), right), 0);
        for (int s = 0; s < 20; ++s) {
            room = std::nextafter(room, -kInf);
        }
        EXPECT_LE(dy_cmp(dy_mul(decode(room), rest), right), 0);
    }
}

// min -(1e16 + 2) x0 + x0 x1 with x1 fixed at 1e16: w_0 = -2 is no rounding, although the double
// of it can be off by 4.4. If x1 can move, a neighbour of it could make w_0 smaller.
TEST_F(DualLimits, ALargeVariableAtItsBoundAllowsNothing) {
    const Hessian h({{0.0, 1.0}, {1.0, 0.0}});
    const Columns a({{}, {}});
    const Row x{0.0, 1e16};
    const Row cost{-1e16 - 2.0, 0.0};
    Row gradient(2);
    Row error(2);
    ASSERT_TRUE(gradient_with_bound(h.view(), cost, x, gradient, error));
    const ColumnLimit l = column_limit(a.view(), 0, gradient[0], error[0], {}, kTol, kOwn);
    ASSERT_TRUE(l.formed);
    EXPECT_NEAR(l.rounding, 4.44, 0.01); // gamma_2 (|c_0| + |x_1|)
    for (const Row &box : {Row{1e16, 1e16}, Row{1e16, kInf}, Row{-kInf, 1e16}}) {
        const ExactAllowance e =
            exact_allowance(h.view(), x, Row{0.0, box[0]}, Row{1.0, box[1]}, a.view(), {}, 0);
        EXPECT_EQ(e.room, 0.0);
        EXPECT_EQ(e.one_unit, 0.0);
    }
    const ExactAllowance e =
        exact_allowance(h.view(), x, Row{0.0, 0.0}, Row{1.0, kInf}, a.view(), {}, 0);
    EXPECT_NEAR(e.one_unit, 1.11, 0.01);
    EXPECT_NEAR(e.room, 3.33, 0.01);
}

TEST_F(DualLimits, AnAllowanceThatIsNotFiniteIsInfinite) {
    const Hessian h({{1e300}});
    const Columns a({{1.0}});
    const auto read = [&](double x, double y) {
        return exact_allowance(h.view(), Row{x}, Row{0.0}, Row{kInf}, a.view(), Row{y}, 0);
    };
    for (const auto &[x, y] : {std::pair{1e300, 0.0}, {kNaN, 0.0}, {1.0, kNaN}, {1.0, kInf}}) {
        const ExactAllowance e = read(x, y);
        EXPECT_EQ(e.room, kInf);
        EXPECT_EQ(e.one_unit, kInf);
    }
    EXPECT_LT(read(1.0, 1.0).room, kInf);
}

// Products that underflow are off by up to eta each, here all of their value.
TEST_F(DualLimits, TheAllowanceHoldsWhatUnderflows) {
    const Hessian h({{1e-200, 1e-200}, {1e-200, 1e-200}});
    const Columns a({{1e-200}, {1e-200}});
    const Row x{1e-200, 1e-200};
    const ExactAllowance e =
        exact_allowance(h.view(), x, Row{0.0, 0.0}, Row{1.0, 1.0}, a.view(), Row{1e-200}, 0);
    EXPECT_GE(e.one_unit, 3.0 * std::numeric_limits<double>::denorm_min());
    EXPECT_GE(e.room, e.one_unit);
    EXPECT_LT(e.room, 1e-300);
}

TEST_F(DualLimits, SizesAreChecked) {
    const Columns a({{1.0}, {2.0}});
    const Hessian h({{1.0, 0.0}, {0.0, 1.0}});
    const Row two{0.0, 0.0};
    const Row one{0.0};
    for (const Index j : {-1, 2}) {
        EXPECT_THROW((void)column_limit(a.view(), j, 1.0, 0.0, one, kTol, kOwn),
                     std::invalid_argument);
        EXPECT_THROW((void)exact_allowance(h.view(), two, two, two, a.view(), one, j),
                     std::invalid_argument);
    }
    EXPECT_THROW((void)column_limit(a.view(), 0, 1.0, 0.0, two, kTol, kOwn), std::invalid_argument);
    const Hessian small({{1.0}});
    const Columns narrow({{1.0}});
    const std::vector<std::function<void()>> bad{
        [&] { (void)exact_allowance(h.view(), one, two, two, a.view(), one, 0); },
        [&] { (void)exact_allowance(h.view(), two, one, two, a.view(), one, 0); },
        [&] { (void)exact_allowance(h.view(), two, two, one, a.view(), one, 0); },
        [&] { (void)exact_allowance(h.view(), two, two, two, a.view(), two, 0); },
        [&] { (void)exact_allowance(small.view(), two, two, two, a.view(), one, 0); },
        [&] { (void)exact_allowance(h.view(), two, two, two, narrow.view(), one, 0); }};
    for (std::size_t k = 0; k < bad.size(); ++k) {
        EXPECT_THROW(bad[k](), std::invalid_argument) << k;
    }
}

TEST_F(DualLimits, TheModeOfTheCallerDoesNotMatter) {
    const Hessian h({{0.7}});
    const Columns a({{0.3}});
    const auto run = [&] {
        const Row y{0x1.8p-1070};
        const ColumnLimit l = column_limit(a.view(), 0, 1.7, 0x1.8p-1070, y, kTol, kTerms);
        const ExactAllowance e =
            exact_allowance(h.view(), Row{0x1p-1072}, Row{0.0}, Row{1.0}, a.view(), y, 0);
        return Row{l.unit,           l.rounding,   newton_limit(l),
                   kept_limit(l),    end_limit(l), end_limit(l, 0.1),
                   passing_limit(l), e.room,       e.one_unit};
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

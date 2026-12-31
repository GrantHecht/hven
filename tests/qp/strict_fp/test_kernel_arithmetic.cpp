// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// The exact decisions and one-sided bounds of the QP kernel's feasibility phases, against exact
// arithmetic.

#include <algorithm>
#include <cfenv>
#include <cmath>
#include <cstdint>
#include <limits>
#include <stdexcept>
#include <utility>
#include <vector>

#include <gtest/gtest.h>

#include <hven/detail/qp/kernel/kernel_arithmetic.h>

#include "qp/support/basis_test_support.h"
#include "qp/support/cert_exact_oracle.h"
#include "qp/support/kernel_test_support.h"

#if defined(__x86_64__) || defined(_M_X64)
#include <immintrin.h>
#elif defined(__aarch64__)
#include "qp/support/fp_control_aarch64.h"
#endif

namespace {

using namespace hven::detail::cert;
using namespace cert_oracle;
using hven::basis_test::Draw;
using hven::kernel_test::ExactRow;

constexpr double kInf = std::numeric_limits<double>::infinity();
constexpr double kTiny = std::numeric_limits<double>::denorm_min();

PairOrder exact_order(double l, double u, double tolerance) {
    const Dyadic gap = dy_sub(decode(l), decode(u));
    if (dy_sign(gap) <= 0) {
        return PairOrder::kOrdered;
    }
    return dy_cmp(gap, decode(tolerance)) <= 0 ? PairOrder::kNear : PairOrder::kCrossed;
}

TEST(KernelArithmetic, PairDecisionIsExactAtTheTolerance) {
    // Consecutive doubles at 1e7 are 1.86e-9 apart.
    EXPECT_EQ(read_pair(std::nextafter(1e7, kInf), 1e7, 1e-9), PairOrder::kCrossed);
    EXPECT_EQ(read_pair(std::nextafter(1e7, kInf), 1e7, 0x1p-29), PairOrder::kNear);
    EXPECT_EQ(read_pair(1.0 + 0x1p-30, 1.0, 0x1p-30), PairOrder::kNear);
    EXPECT_EQ(read_pair(1.0, 1.0, 1e-9), PairOrder::kOrdered);
    EXPECT_EQ(read_pair(-kInf, kInf, 1e-9), PairOrder::kOrdered);
    // The difference overflows.
    EXPECT_EQ(read_pair(1e308, -1e308, 1e-9), PairOrder::kCrossed);
    // The rounded difference is the tolerance, the exact one is above or below it.
    EXPECT_EQ(read_pair(1.0, -0x1p-60, 1.0), PairOrder::kCrossed);
    EXPECT_EQ(read_pair(1.0, 0x1p-60, 1.0), PairOrder::kNear);
}

// g = lower - upper is rounded to the tolerance, and g - lower overflows, so the error term of the
// difference is no number. The exact difference is a little below the tolerance, but the pair is
// not taken for near: only that lower is above upper is certain without the error term.
TEST(KernelArithmetic, APairWhoseErrorTermOverflowsIsCrossed) {
    constexpr double kUpper = -std::numeric_limits<double>::max();
    constexpr double kLower = -0x1.8p+971;
    constexpr double kTolerance = 0x1.ffffffffffffep+1023;
    ASSERT_EQ(kLower - kUpper, kTolerance);
    ASSERT_TRUE(std::isinf(kTolerance - kLower));
    ASSERT_EQ(exact_order(kLower, kUpper, kTolerance), PairOrder::kNear);
    EXPECT_EQ(read_pair(kLower, kUpper, kTolerance), PairOrder::kCrossed);
}

TEST(KernelArithmetic, PairDecisionAgreesWithExactArithmetic) {
    Draw draw(20261221);
    int near = 0;
    int crossed = 0;
    for (int c = 0; c < 20000; ++c) {
        const double tolerance = 1e-9;
        const Index scale = draw.below(40);
        const Index sign = draw.below(2);
        const Index base = draw.below(1 << 30);
        const Index gap = draw.below(41);
        const double u = (sign == 0 ? 1.0 : -1.0) *
                         std::ldexp(static_cast<double>(base), static_cast<int>(-30 - scale));
        // Around the tolerance, by units in the last place of the sum.
        double l = u + tolerance;
        for (Index s = 0; s < std::abs(gap - 20); ++s) {
            l = std::nextafter(l, gap < 20 ? -kInf : kInf);
        }
        const PairOrder expected = exact_order(l, u, tolerance);
        ASSERT_EQ(read_pair(l, u, tolerance), expected) << l << " " << u;
        near += expected == PairOrder::kNear ? 1 : 0;
        crossed += expected == PairOrder::kCrossed ? 1 : 0;
    }
    EXPECT_GT(near, 5000);
    EXPECT_GT(crossed, 5000);
}

TEST(KernelArithmetic, SnapValueLiesInsideThePair) {
    EXPECT_EQ(snap_value(3.0, 1.0), 2.0);
    EXPECT_EQ(snap_value(1.7e308, 1.6e308), 0.5 * 1.7e308 + 0.5 * 1.6e308); // the sum overflows
    // Halving a subnormal rounds; the value stays between the two.
    const double v = snap_value(2.0 * kTiny, kTiny);
    EXPECT_GE(v, kTiny);
    EXPECT_LE(v, 2.0 * kTiny);
}

TEST(KernelArithmetic, WindowIsOrderedAndInside) {
    const std::vector<double> values{-1e300, -5.0, -0.1, 0.0, 0.1, 5.0, 1e300};
    const std::vector<double> radii{0.0, kTiny, 0.3, 1e20, kInf};
    for (const double l : values) {
        for (const double u : values) {
            if (l > u) {
                continue;
            }
            for (const double r : radii) {
                const Window w = window_around_origin(l, u, r);
                EXPECT_LE(w.lower, w.upper);
                EXPECT_GE(w.lower, l);
                EXPECT_LE(w.upper, u);
            }
        }
    }
    const Window w = window_around_origin(2.0, 9.0, 3.0);
    EXPECT_EQ(w.lower, 2.0);
    EXPECT_EQ(w.upper, 5.0);
    const Window all = window_around_origin(-kInf, kInf, kInf);
    EXPECT_EQ(all.lower, -kInf);
    EXPECT_EQ(all.upper, kInf);
}

// The exact end is 1 + 1.5 2^-53; the double nearest to it is above it. An end that is a double
// stays, and a radius of 0 leaves the point alone.
TEST(KernelArithmetic, TheWindowIsRoundedInward) {
    const auto expect = [](const Window &w, double lower, double upper) {
        EXPECT_EQ(w.lower, lower);
        EXPECT_EQ(w.upper, upper);
    };
    expect(window_around_origin(1.0, 3.0, 1.5 * 0x1p-53), 1.0, 1.0);
    expect(window_around_origin(-3.0, -1.0, 1.5 * 0x1p-53), -1.0, -1.0);
    expect(window_around_origin(1.0, 3.0, 0x1p-52), 1.0, 1.0 + 0x1p-52);
    expect(window_around_origin(-3.0, -1.0, 0x1p-52), -1.0 - 0x1p-52, -1.0);
    for (const double c : {0.0, 1.0, -0.1, 1e300, kTiny}) {
        expect(window_around(c, -kInf, kInf, 0.0), c, c);
        expect(window_around(c, c, c, 0.0), c, c);
    }
    expect(window_around_origin(2.0, 3.0, 0.0), 2.0, 2.0);
    // An end that overflows is the largest double: the exact one is finite.
    constexpr double kLargest = std::numeric_limits<double>::max();
    expect(window_around_origin(1e308, kInf, 1.7e308), 1e308, kLargest);
    expect(window_around_origin(-kInf, -1e308, 1.7e308), -kLargest, -1e308);
    expect(window_around_origin(1e308, kInf, kInf), 1e308, kInf);
}

// Each end is inside the exact window, and the next double is not.
TEST(KernelArithmetic, TheWindowIsTheLargestInsideTheExactOne) {
    Draw draw(20261222);
    int moved = 0;
    for (int c = 0; c < 20000; ++c) {
        const Index a = draw.below(1 << 30);
        const Index b = draw.below(1 << 30);
        const Index shift = draw.below(80);
        const Index sign = draw.below(2);
        const double centre = (sign == 0 ? 1.0 : -1.0) * (1.0 + static_cast<double>(a) / 3.0);
        const double radius =
            std::ldexp(static_cast<double>(b) / 3.0, static_cast<int>(20 - shift));
        const Window w = window_around(centre, -kInf, kInf, radius);
        const Dyadic low = dy_sub(decode(centre), decode(radius));
        const Dyadic high = dy_add(decode(centre), decode(radius));
        ASSERT_LE(w.lower, centre);
        ASSERT_GE(w.upper, centre);
        ASSERT_GE(dy_cmp(decode(w.lower), low), 0);
        ASSERT_LE(dy_cmp(decode(w.upper), high), 0);
        ASSERT_LT(dy_cmp(decode(std::nextafter(w.lower, -kInf)), low), 0);
        ASSERT_GT(dy_cmp(decode(std::nextafter(w.upper, kInf)), high), 0);
        moved += w.upper != centre + radius ? 1 : 0;
        moved += w.lower != centre - radius ? 1 : 0;
    }
    EXPECT_GT(moved, 5000);
}

// Every entry and side multiplied exactly, and the norm at most 1 unless the row is flagged.
void check_scale(const std::vector<double> &row, double lower, double upper, const RowPower &s) {
    std::vector<double> all = row;
    all.push_back(lower);
    all.push_back(upper);
    std::vector<double> scaled(all.size());
    scale_by_power(all, s.exponent, scaled);
    for (std::size_t i = 0; i < all.size(); ++i) {
        if (!std::isfinite(all[i])) {
            EXPECT_EQ(scaled[i], all[i]);
            continue;
        }
        ASSERT_TRUE(std::isfinite(scaled[i]));
        Dyadic exact = decode(all[i]);
        exact.exp += s.exponent;
        EXPECT_EQ(dy_cmp(decode(scaled[i]), exact), 0) << all[i];
    }
    if (!s.off_scale) {
        scaled.resize(row.size());
        const Dyadic squares = sum_squares_exact(scaled);
        EXPECT_LE(dy_cmp(squares, decode(1.0)), 0);
        EXPECT_GE(dy_cmp(squares, decode(0.24)), 0);
    }
}

TEST(KernelArithmetic, RowScaleIsExact) {
    const auto scale = [](const std::vector<double> &row, double lower, double upper) {
        const RowPower s = row_scale(row, std::vector<double>{lower, upper});
        check_scale(row, lower, upper, s);
        return s;
    };
    EXPECT_EQ(scale({1.0}, -kInf, 1.0).exponent, -1);
    EXPECT_EQ(scale({3.0, 4.0}, 0.0, kInf).exponent, -3);
    EXPECT_FALSE(scale({3.0, 0.0, 4.0}, 0.0, kInf).off_scale);
    EXPECT_TRUE(scale({1e-20}, -kInf, 1e300).off_scale);  // the side would overflow
    EXPECT_TRUE(scale({1e300}, -kInf, 1e-300).off_scale); // the side would lose bits
    EXPECT_TRUE(scale({1e300, kTiny}, 0.0, 1.0).off_scale);
    EXPECT_FALSE(scale({1e300, 1e300}, 0.0, 1.0).off_scale); // the squares overflow
    EXPECT_FALSE(scale({4.0 * kTiny}, 0.0, 0.0).off_scale);
    const RowPower empty = row_scale(std::vector<double>{0.0}, std::vector<double>{1.0, 1e300});
    EXPECT_EQ(empty.exponent, 0);
    EXPECT_FALSE(empty.off_scale);
}

TEST(KernelArithmetic, RowScaleOfRandomRows) {
    Draw draw(7);
    for (int c = 0; c < 2000; ++c) {
        std::vector<double> row;
        const Index entries = 1 + draw.below(6);
        for (Index i = 0; i < entries; ++i) {
            const Index mantissa = draw.below(1 << 30);
            const Index power = draw.below(60);
            row.push_back(
                std::ldexp(static_cast<double>(mantissa + 1), static_cast<int>(power - 45)));
        }
        const RowPower s = row_scale(row, std::vector<double>{-1.0, 3.0});
        EXPECT_FALSE(s.off_scale);
        check_scale(row, -1.0, 3.0, s);
    }
}

// The rounded norm of this row is below 1 and its outward bound is not: one halving more.
TEST(KernelArithmetic, RowScaleReadsTheOutwardNorm) {
    const std::vector<double> row{1.0 - 0x1p-53};
    const RowPower s = row_scale(row, std::vector<double>{0.0, 1.0});
    EXPECT_EQ(s.exponent, -1);
    EXPECT_FALSE(s.off_scale);
}

TEST(KernelArithmetic, MarksWhatAStepClamped) {
    const std::vector<double> x{0.0, 1.0, 0.1};
    const std::vector<double> d{-1e-11, 2.0, 0.3};
    const std::vector<double> x_plus{0.0, 11.0, 0.1 + 5.0 * 0.3};
    std::vector<std::uint8_t> clamped(3);
    EXPECT_EQ(mark_clamped(x, 5.0, d, x_plus, clamped), 1);
    EXPECT_EQ(clamped, (std::vector<std::uint8_t>{1, 0, 0}));
}

TEST(KernelArithmetic, RefusesInconsistentSizes) {
    std::vector<double> two(2);
    std::vector<std::uint8_t> marks(2);
    const std::vector<double> one(1);
    EXPECT_THROW(scale_by_power(one, 0, two), std::invalid_argument);
    EXPECT_THROW((void)mark_clamped(one, 0.0, two, one, marks), std::invalid_argument);
}

#if defined(__x86_64__) || defined(_M_X64) || defined(__aarch64__)
// Flush-to-zero in the caller does not reach the decisions.
TEST(KernelArithmetic, SubnormalDifferencesCountUnderACallerThatFlushes) {
    if (!FpEnvGuard::supported()) {
        GTEST_SKIP() << "no guard for this environment";
    }
    const double l = 3.0 * kTiny;
    const double wide = 2.0 * kTiny;
    const unsigned before = _mm_getcsr();
    _mm_setcsr(before | 0x8040U);
    const PairOrder near = read_pair(l, kTiny, wide);
    const PairOrder crossed = read_pair(l, kTiny, kTiny);
    const unsigned during = _mm_getcsr();
    _mm_setcsr(before);
    EXPECT_EQ(near, PairOrder::kNear);
    EXPECT_EQ(crossed, PairOrder::kCrossed);
    EXPECT_EQ(during & 0x8040U, 0x8040U);
}
#endif

// Rounded to nearest after every term, in the order given: 1 + 2^-53 is 1, and the order counts.
TEST(KernelArithmetic, TheSlopeIsSummedInTheGivenOrder) {
    const double u = 0x1p-53;
    EXPECT_EQ(phase1_slope({}), 0.0);
    EXPECT_EQ(phase1_slope(std::vector<double>{1.0, u, u, -1.0}), 0.0);
    EXPECT_EQ(phase1_slope(std::vector<double>{u, u, 1.0, -1.0}), 2.0 * u);
}

TEST(KernelArithmetic, TheWindowStaysAroundTheGivenPoint) {
    const Window w = window_around(3.0, 1.0, 9.0, 0.5);
    EXPECT_EQ(w.lower, 2.5);
    EXPECT_EQ(w.upper, 3.5);
    const Window cut = window_around(1.25, 1.0, 9.0, 0.5);
    EXPECT_EQ(cut.lower, 1.0);
    EXPECT_EQ(cut.upper, 1.75);
}

// The rounded sum g of centre and radius is finite and above the exact one, but g - centre
// overflows, so the error term of the sum is no number. The end must not be g.
TEST(KernelArithmetic, AWindowWhoseErrorTermOverflowsIsInsideTheExactOne) {
    constexpr double kCentre = -0x1.000000000001ep+1021;
    constexpr double kRadius = std::numeric_limits<double>::max();
    constexpr double kEnd = 0x1.bfffffffffff7p+1023;
    const double sum = kCentre + kRadius;
    const Dyadic exact = dy_add(decode(kCentre), decode(kRadius));
    ASSERT_EQ(sum, std::nextafter(kEnd, kInf));
    ASSERT_GT(dy_cmp(decode(sum), exact), 0);
    ASSERT_LE(dy_cmp(decode(kEnd), exact), 0);
    ASSERT_TRUE(std::isinf(sum - kCentre));
    EXPECT_EQ(window_around(kCentre, -kInf, kInf, kRadius).upper, kEnd);
    EXPECT_EQ(window_around(-kCentre, -kInf, kInf, kRadius).lower, -kEnd);
}

// ---- the end point ---------------------------------------------------------------------------

// Rows given with scale 0, one variable per column.
struct EndCase {
    std::vector<std::int64_t> start{0};
    std::vector<std::int64_t> column;
    std::vector<double> value;
    std::vector<double> row_lower;
    std::vector<double> row_upper;
    std::vector<int> exponent;
    std::vector<double> lower;
    std::vector<double> upper;

    void row(double l, const std::vector<double> &entries, double u, int k = 0) {
        for (std::size_t j = 0; j < entries.size(); ++j) {
            if (entries[j] != 0.0) {
                column.push_back(static_cast<Index>(j));
                value.push_back(std::ldexp(entries[j], k));
            }
        }
        start.push_back(static_cast<Index>(column.size()));
        row_lower.push_back(std::ldexp(l, k));
        row_upper.push_back(std::ldexp(u, k));
        exponent.push_back(k);
    }
    EndPoint read(const std::vector<double> &x, double tolerance) {
        lower.resize(x.size(), -kInf);
        upper.resize(x.size(), kInf);
        return read_end_point(rows(), x, lower, upper, tolerance);
    }
    ScaledRows rows() const { return {start, column, value, row_lower, row_upper, exponent}; }
    std::vector<std::uint8_t> off;
    std::vector<std::uint8_t> beyond;
    std::vector<double> distance;
    void measure(const std::vector<double> &x, double tolerance, const std::vector<double> &y) {
        off.assign(exponent.size(), 7);
        beyond.assign(exponent.size(), 7);
        distance.assign(exponent.size(), 7.0);
        rows_off_side(rows(), x, tolerance, y, off, beyond, distance);
    }
    std::vector<std::uint8_t> failed;
    RowTest test(const std::vector<double> &x, double tolerance) {
        failed.assign(exponent.size(), 7);
        return read_rows(rows(), x, tolerance, failed);
    }
    // The activities as a caller has them: fused or not, from either end of the row.
    ObjectiveRange violations(const std::vector<double> &x, const std::vector<double> &l,
                              const std::vector<double> &u, int way = 0) const {
        std::vector<double> activity(exponent.size(), 0.0);
        for (std::size_t i = 0; i < activity.size(); ++i) {
            const auto first = static_cast<std::size_t>(start[i]);
            const auto count = static_cast<std::size_t>(start[i + 1]) - first;
            for (std::size_t k = 0; k < count; ++k) {
                const std::size_t t = first + (way < 2 ? k : count - 1 - k);
                const double v = x[static_cast<std::size_t>(column[t])];
                activity[i] =
                    way % 2 == 0 ? std::fma(value[t], v, activity[i]) : activity[i] + value[t] * v;
            }
        }
        std::vector<double> weight(x.size());
        activity_error_weights(rows(), weight);
        return violation_bounds(rows(), activity, x, l, u, weight);
    }
};

// The limit of the distance is the tolerance, 2.5 units here, to either side of the side. Rounding
// explains one unit more, 2^-53 (2^30 + 2^30) = 2^-22, and read_rows allows three times that and as
// much again for the side.
TEST(KernelArithmetic, ARowOffTheSideOfItsMultiplier) {
    constexpr double big = 0x1p30;
    constexpr double tolerance = 2.5 * 0x1p-22;
    int more_room = 0;
    for (const int power : {0, -7, 9}) {
        for (int k = 0; k <= 60; ++k) {
            SCOPED_TRACE(k);
            const double x = big + 0x1p-22 * k; // up to 60 units in the last place
            EndCase inside;
            inside.row(2.0 * big, {1.0, 1.0}, kInf, power);
            inside.measure({big, x}, tolerance, {3.0});
            EXPECT_EQ(inside.distance[0], x - big);
            EXPECT_EQ(inside.off[0], k <= 2 ? 0 : 1);
            EXPECT_EQ(inside.beyond[0], k <= 3 ? 0 : 1);
            EndCase same; // the side itself is violated
            same.row(-kInf, {1.0, 1.0}, 2.0 * big, power);
            same.measure({big, x}, tolerance, {-3.0});
            EXPECT_EQ(same.distance[0], x - big);
            EXPECT_EQ(same.off[0], k <= 2 ? 0 : 1);
            EXPECT_EQ(same.beyond[0], k <= 3 ? 0 : 1);
            more_room += same.off[0] != 0 && same.test({big, x}, tolerance).passed ? 1 : 0;
        }
    }
    EXPECT_GT(more_room, 3);

    EndCase e;
    e.row(1.0, {1.0}, 3.0);
    e.measure({3.0}, 1e-9, {1.0});
    EXPECT_EQ(e.distance, std::vector<double>{2.0}); // the lower side
    EXPECT_EQ(e.off[0], 1);
    EXPECT_EQ(e.beyond[0], 1);
    e.measure({3.0}, 1e-9, {-1.0});
    EXPECT_EQ(e.distance, std::vector<double>{0.0});
    EXPECT_EQ(e.off[0], 0);
    e.measure({7.0}, 1e-9, {0.0}); // no multiplier, no side
    EXPECT_EQ(e.distance, std::vector<double>{0.0});
    EXPECT_EQ(e.off[0], 0);
    EXPECT_EQ(e.beyond[0], 0);
    // Rounded up: 3 - (3 + 2^-60) is no double times a small entry.
    EndCase fine;
    fine.row(0.0, {1.0, 0x1p-60}, kInf);
    fine.measure({1.0, 1.0}, 1e-9, {1.0});
    EXPECT_EQ(fine.distance[0], std::nextafter(1.0, 2.0));
    // A side that is not there, and an activity beyond the range.
    EndCase none;
    none.row(-kInf, {1.0}, 1.0);
    none.measure({0.0}, 1e-9, {1.0});
    EXPECT_EQ(none.off[0], 1);
    EXPECT_EQ(none.beyond[0], 1);
    EXPECT_EQ(none.distance[0], kInf);
    EndCase huge;
    huge.row(0.0, {1e200}, kInf);
    huge.measure({1e200}, 1e-9, {1.0});
    EXPECT_EQ(huge.off[0], 1);
    EXPECT_EQ(huge.beyond[0], 1);
    EXPECT_EQ(huge.distance[0], kInf);

    std::vector<std::uint8_t> marks(1);
    std::vector<std::uint8_t> more(1);
    std::vector<double> far(1);
    const std::vector<double> x{0.0};
    const std::vector<double> one{1.0};
    const std::vector<double> two{1.0, 1.0};
    EXPECT_THROW(rows_off_side(e.rows(), x, 1e-9, two, marks, more, far), std::invalid_argument);
    marks.resize(2);
    EXPECT_THROW(rows_off_side(e.rows(), x, 1e-9, one, marks, more, far), std::invalid_argument);
    marks.resize(1);
    more.resize(2);
    EXPECT_THROW(rows_off_side(e.rows(), x, 1e-9, one, marks, more, far), std::invalid_argument);
    more.resize(1);
    far.resize(2);
    EXPECT_THROW(rows_off_side(e.rows(), x, 1e-9, one, marks, more, far), std::invalid_argument);
}

// 0 x misses the lower side t by t, the tolerance itself. The rounding term is below the last place
// of t, and the sum rounded down would be the double below t.
TEST(KernelArithmetic, AMissOfTheToleranceItselfIsWithinTheLimitForWork) {
    for (const double t : {0x1p-30, 1e-9, 1e-6, 0x1p-20}) {
        for (const int power : {0, -7, 9}) {
            SCOPED_TRACE(t);
            EndCase e;
            e.row(t, {0.0}, kInf, power);
            const RowTest at = e.test({1.0}, t);
            EXPECT_EQ(at.violation, t);
            EXPECT_EQ(at.limit, t);
            EXPECT_TRUE(at.passed);
            EXPECT_FALSE(e.test({1.0}, std::nextafter(t, 0.0)).passed);
        }
    }
}

// The same limits for the violation of a side, whichever of the two it is.
TEST(KernelArithmetic, NothingIsAddedToTheToleranceForAWord) {
    constexpr double big = 0x1p30;
    constexpr double tolerance = 2.5 * 0x1p-22;
    for (const int power : {0, -7, 9}) {
        for (int k = -2; k <= 8; ++k) {
            for (const bool below : {true, false}) {
                SCOPED_TRACE(k);
                SCOPED_TRACE(below);
                const double miss = 0x1p-22 * k;
                const double x = below ? big - miss : big + miss;
                EndCase e;
                e.row(-kInf, {1.0, 0.0}, kInf, 3);
                e.row(below ? 2.0 * big : -kInf, {1.0, 1.0}, below ? kInf : 2.0 * big, power);
                const RowsMet met = rows_within_tolerance(e.rows(), {{big, x}}, tolerance);
                EXPECT_EQ(met.test.passed, k <= 2);
                EXPECT_EQ(met.test.failed, k <= 2 ? 0 : 1);
                EXPECT_EQ(met.beyond_rounding, k <= 3 ? 0 : 1);
                EXPECT_EQ(met.test.row, 1);
                EXPECT_EQ(met.test.violation, miss);
                EXPECT_EQ(met.test.limit, tolerance);
                EXPECT_DOUBLE_EQ(met.test.worst, k <= 0 ? 0.0 : k / 2.5);
                EXPECT_TRUE(e.test({big, x}, tolerance).passed); // the limit for work
            }
        }
    }

    // To the last bit, and the worst of three rows is the one that is missed by most.
    EndCase e;
    e.row(-kInf, {1.0, 0.0, 0.0}, 0.0);
    e.row(-kInf, {0.0, 1.0, 0.0}, 0.0);
    e.row(0.0, {0.0, 0.0, -1.0}, kInf);
    const double above = std::nextafter(1e-9, 1.0);
    RowsMet met = rows_within_tolerance(e.rows(), {{1e-9, -1.0, 1e-9}}, 1e-9);
    EXPECT_TRUE(met.test.passed);
    EXPECT_EQ(met.test.worst, 1.0);
    met = rows_within_tolerance(e.rows(), {{above, 1e-9, 3e-9}}, 1e-9);
    EXPECT_EQ(met.test.failed, 2);
    EXPECT_EQ(met.beyond_rounding, 2);
    EXPECT_EQ(met.test.row, 2);
    EXPECT_EQ(met.test.violation, 3e-9);
    met = rows_within_tolerance(e.rows(), {{above, 1e-9, 0.0}}, 1e-9);
    EXPECT_FALSE(met.test.passed);
    EXPECT_EQ(met.test.row, 0);
    EXPECT_GT(met.test.worst, 1.0);

    // Both sides of one row missed: that is one row. Rounding explains one side and not the other.
    EndCase crossed;
    crossed.row(5.0 * 0x1p-22, {1.0, -1.0}, -0x1p-22);
    met = rows_within_tolerance(crossed.rows(), {{big, big}}, 1e-9);
    EXPECT_EQ(met.test.failed, 1);
    EXPECT_EQ(met.beyond_rounding, 1);
    EXPECT_EQ(met.test.violation, 5.0 * 0x1p-22);

    EndCase huge; // no number
    huge.row(0.0, {1e200}, kInf);
    met = rows_within_tolerance(huge.rows(), {{1e200}}, 1e-9);
    EXPECT_FALSE(met.test.passed);
    EXPECT_EQ(met.beyond_rounding, 1);
    EndCase none;
    none.row(-kInf, {1.0}, kInf);
    met = rows_within_tolerance(none.rows(), {{1e200}}, 1e-9);
    EXPECT_TRUE(met.test.passed);
    EXPECT_EQ(met.test.row, -1);
}

TEST(KernelArithmetic, TheEndToleranceGrowsWithSideAndPoint) {
    const auto near = [](double got, double exact) {
        EXPECT_LE(got, exact);
        EXPECT_GE(got, exact * (1.0 - 1e-14));
    };
    near(end_point_tolerance(1e-9, 0.25, 0.5, 1.0, 0), 1e-9);
    near(end_point_tolerance(1e-9, -4.0, 0.5, 1.0, 0), 4e-9);
    near(end_point_tolerance(1e-9, 4.0, 0.5, 1e5, 0), 5e-5);
    near(end_point_tolerance(1e-9, 0.25, 0.5, 1.0, 3), 8e-9);
    EXPECT_FALSE(end_point_tolerance(1e-9, 0.0, 0.0, kInf, 0) < 0.0);
}

// 2^1030 is not a double, 1e-9 2^1030 is: the tolerance of a row scaled by it.
TEST(KernelArithmetic, AToleranceIsScaledByAPowerThatIsNoDouble) {
    const double scaled = std::ldexp(1e-9, 1030);
    ASSERT_LT(scaled, 1.2e301);
    EXPECT_LE(end_point_tolerance(1e-9, 0.0, 0.5, 1.0, 1030), scaled);
    EXPECT_GE(end_point_tolerance(1e-9, 0.0, 0.5, 1.0, 1030), scaled * (1.0 - 1e-14));

    std::vector<double> out(2);
    scale_by_power(std::vector<double>{1e-20, -0x1p-1074}, 1030, out);
    EXPECT_EQ(out[0], std::ldexp(1e-20, 1030));
    EXPECT_EQ(out[1], -0x1p-44);

    // 2^-1030 (x0 + x1) <= 0 at x0 = 1.7e308 is violated by 0.15.
    EndCase c;
    c.row(-kInf, {0x1p-1030, 0x1p-1030}, 0.0, 1029);
    const EndPoint e = c.read({1.7e308, 0.0}, 1e-9);
    EXPECT_FALSE(e.passed);
    EXPECT_NEAR(e.residual, std::ldexp(1.7e308, -1030), 1e-14);
    EXPECT_NEAR(e.tolerance, 1e-9, 1e-22);
}

// 2^-1074 x <= 0 is violated by 2^-1074 x: acceptable for the usual tolerance, and still seen.
TEST(KernelArithmetic, ARowOfTheSmallestDoubleIsReadExactly) {
    EndCase c;
    c.row(-kInf, {kTiny}, 0.0, 1023);
    EXPECT_TRUE(c.read({1.0}, 1e-9).passed);
    EXPECT_FALSE(c.read({4.0}, kTiny).passed);
}

// Every row and every bound is read, and the worst row is named in the caller's units.
TEST(KernelArithmetic, TheEndPointIsReadAgainstEverySide) {
    for (const int k : {0, -3}) {
        EndCase c;
        c.row(-kInf, {1.0, 0.0}, 1.0, k);
        c.row(2.0, {0.0, 1.0}, 2.0, k);
        c.row(-kInf, {1.0, 1.0}, kInf, k);
        EndPoint e = c.read({1.0, 2.0}, 1e-3);
        EXPECT_TRUE(e.passed);
        e = c.read({1.0 + 0x1p-10, 2.0}, 1e-3);
        EXPECT_TRUE(e.passed);
        EXPECT_EQ(e.row, 0);
        EXPECT_NEAR(e.residual, 0x1p-10, 1e-14);
        for (const double off : {0x1p-6, -0x1p-6}) {
            e = c.read({1.0 + 0x1p-10, 2.0 + off}, 1e-3);
            EXPECT_FALSE(e.passed);
            EXPECT_EQ(e.row, 1);
            EXPECT_NEAR(e.residual, 0x1p-6, 1e-14);
            EXPECT_NEAR(e.tolerance, 2e-3 + (off > 0.0 ? 1e-3 * off : 0.0), 1e-14);
        }
    }
}

TEST(KernelArithmetic, TheEndPointIsInsideTheBoxExactly) {
    EndCase c;
    c.lower = {0.0, -1.0};
    c.upper = {1.0, kInf};
    EXPECT_TRUE(c.read({1.0, -1.0}, 1e-3).passed);
    EXPECT_EQ(c.read({1.0, -1.0}, 1e-3).row, -1);
    const EndPoint e = c.read({1.0, std::nextafter(-1.0, -2.0)}, 1e-3);
    EXPECT_FALSE(e.passed);
    EXPECT_EQ(e.outside_box, 1);
    EXPECT_EQ(c.read({-kTiny, 0.0}, 1e-3).outside_box, 0);
}

TEST(KernelArithmetic, AnEndPointThatIsNotFiniteFails) {
    const double nan = std::numeric_limits<double>::quiet_NaN();
    EndCase c;
    c.row(-1.0, {1e300, -1e300}, 1.0);
    EXPECT_FALSE(c.read({nan, 0.0}, 1e-3).passed);
    EXPECT_FALSE(c.read({kInf, 0.0}, 1e-3).passed);
    const EndPoint e = c.read({1e300, 1e300}, 1e-3); // infinity minus infinity
    EXPECT_FALSE(e.passed);
    EXPECT_EQ(e.outside_box, -1);
    EXPECT_EQ(e.row, 0);
}

// The rounding error counts against the point: the computed residual is 0, the exact one 2^-60.
TEST(KernelArithmetic, TheEndPointAccountsForRounding) {
    EndCase c;
    c.row(-kInf, {1.0, 1.0}, 1.0);
    const std::vector<double> x{1.0, 0x1p-60};
    EXPECT_FALSE(c.read(x, 0x1p-61).passed);
    EXPECT_GE(c.read(x, 0x1p-61).residual, 0x1p-60);
}

TEST(KernelArithmetic, RefusesInconsistentRows) {
    EndCase c;
    c.row(0.0, {1.0}, 1.0);
    c.row_upper.pop_back();
    EXPECT_THROW((void)c.read({0.0}, 1e-9), std::invalid_argument);
}

// ---- the caller's rows -----------------------------------------------------------------------

// A point whose entries are 5.6e7 and 3.9e7: the relative test lets the third row pass with a
// violation of 3185 tolerances. The rounding of x and of the row explains 435 of them. The numbers
// are from exact fractions. The scale of the stored rows does not matter.
TEST(KernelArithmetic, TheRowTestDoesNotGrowWithThePoint) {
    const std::vector<double> x{167772160.0 / 3.0, -117440512.0 / 3.0, 0.0, 1.0};
    double violation = 0.0;
    double limit = 0.0;
    for (const int k : {0, -4, 296, -304}) {
        EndCase c;
        c.row(0.0, {0.0, -3.0 * 0x1p-24, 0.0, -7.0}, 0.0, k);
        c.row(0.0, {-0x1p-22, -7.0 * 0x1p-24, 0.0, -3.0}, 0.0, k);
        c.row(0.0, {-7.0, -10.0, 1.0, 853.0 * 0x1p-28}, 0.0, k);
        c.row(-kInf, {0.0, 0.0, 0.0, -1.0}, -1.0, k);
        EXPECT_TRUE(c.read(x, 1e-9).passed);
        const RowTest t = c.test(x, 1e-9);
        EXPECT_FALSE(t.passed);
        EXPECT_EQ(t.failed, 1);
        EXPECT_EQ(t.row, 2);
        EXPECT_EQ(c.failed, (std::vector<std::uint8_t>{0, 0, 1, 0}));
        EXPECT_GT(t.violation, 3185e-9);
        EXPECT_LT(t.violation, 3186e-9);
        EXPECT_GT(t.limit, 435e-9);
        EXPECT_LT(t.limit, 436e-9);
        if (k == 0) {
            violation = t.violation;
            limit = t.limit;
        }
        EXPECT_EQ(t.violation, violation);
        EXPECT_EQ(t.limit, limit);
    }
}

// One unit in the last place of 2^40 is 2^-12. gamma_3 (2^40 + 2^40) is 3 of them, to which the
// tolerance is added: 3 pass and 4 do not.
TEST(KernelArithmetic, TheRowTestAllowsForTheRoundingOfTheRow) {
    EndCase c;
    c.row(0.0, {1.0, -1.0}, 0.0);
    EXPECT_TRUE(c.test({0x1p40, 0x1p40 + 3.0 * 0x1p-12}, 1e-9).passed);
    EXPECT_FALSE(c.test({0x1p40, 0x1p40 + 4.0 * 0x1p-12}, 1e-9).passed);
    // x <= 1e9: gamma_2 2e9 = 4.44e-7, and a unit is 1.19e-7. The size of the side adds nothing.
    EndCase one;
    one.row(-kInf, {1.0}, 1e9);
    const double unit = 0x1p-23;
    EXPECT_TRUE(one.test({1e9 + 3.0 * unit}, 1e-9).passed);
    EXPECT_FALSE(one.test({1e9 + 4.0 * unit}, 1e-9).passed);
    EXPECT_FALSE(one.test({1e9 + 0.9}, 1e-9).passed);
    // The units of the row are the caller's: 1e6 (x0 + 3e-11 x1) = 0 at (0, 1e5) is off by 3.
    EndCase large;
    large.row(0.0, {1e6, 3e-5}, 0.0, -20);
    const RowTest t = large.test({0.0, 1e5}, 1e-9);
    EXPECT_FALSE(t.passed);
    EXPECT_NEAR(t.violation, 3.0, 1e-9);
}

TEST(KernelArithmetic, TheRowTestReadsEachSideWithItsOwnLimit) {
    EndCase half;
    half.row(-kInf, {1.0}, 5.0);
    EXPECT_TRUE(half.test({0.0}, 1e-9).passed);
    // The limit at the side 1e9 would be 4e-7; that at -1 is the tolerance.
    EndCase both;
    both.row(-1.0, {1.0}, 1e9);
    RowTest t = both.test({-1.0 - 1e-7}, 1e-9);
    EXPECT_FALSE(t.passed);
    EXPECT_NEAR(t.violation, 1e-7, 1e-15);
    EXPECT_NEAR(t.limit, 1e-9, 1e-14);
    EXPECT_NEAR(t.worst, 100.0, 1e-3);
    // Both rows are read, and the first failing side does not hide a worse one.
    both.row(-kInf, {2.0}, -4.0);
    t = both.test({-1.0 - 1e-7}, 1e-9);
    EXPECT_EQ(t.failed, 2);
    EXPECT_EQ(t.row, 1);
    EXPECT_NEAR(t.violation, 2.0, 1e-6);
}

TEST(KernelArithmetic, ARowThatOverflowsFails) {
    const double nan = std::numeric_limits<double>::quiet_NaN();
    EndCase c;
    c.row(-1.0, {1e300, 1e300}, 1.0);
    for (const std::vector<double> &x :
         std::vector<std::vector<double>>{{1e300, 0.0}, {nan, 0.0}, {kInf, 0.0}}) {
        const RowTest t = c.test(x, 1e-9);
        EXPECT_FALSE(t.passed);
        EXPECT_EQ(t.worst, kInf);
        EXPECT_FALSE(rows_improve(t, t));
    }
    // Exactly 0, where the rounded sum is not a number: this row passes.
    const RowTest t = c.test({1e300, -1e300}, 1e-9);
    EXPECT_TRUE(t.passed);
    EXPECT_LT(t.limit, kInf);
    EXPECT_EQ(t.worst, 0.0);
    EndCase none;
    EXPECT_TRUE(none.test({}, 1e-9).passed);
    EXPECT_EQ(none.test({}, 1e-9).row, -1);
}

// The violation is the exact one rounded up and the limit is below the exact one, by less than a
// few units; the answer is that of the two. Points around the limit.
TEST(KernelArithmetic, TheRowTestIsOnTheSafeSideOfExactArithmetic) {
    Draw draw(20261222);
    int passed = 0;
    int refused = 0;
    for (int c = 0; c < 5000; ++c) {
        std::vector<double> row;
        std::vector<double> x;
        ExactRow exact;
        double activity = 0.0;
        double size = 0.0;
        const Index entries = 1 + draw.below(6);
        for (Index j = 0; j < entries; ++j) {
            const Index a = draw.below(1 << 30);
            const Index power = draw.below(40);
            const Index v = draw.below(1 << 30);
            row.push_back(std::ldexp((static_cast<double>(a - (1 << 29)) + 0.5) / 3.0,
                                     static_cast<int>(power - 50)));
            x.push_back(static_cast<double>(v - (1 << 29)) / 7.0);
            exact.add(row.back(), x.back());
            activity += row.back() * x.back();
            size += std::abs(row.back() * x.back());
        }
        // The side is 0.9 to 1.1 of what the rounding allows away from the activity.
        const Index part = draw.below(100);
        const bool below = draw.below(2) == 0;
        const double limit =
            1e-9 + static_cast<double>(entries + 1) * 0x1p-53 * (size + std::abs(activity));
        const double by = limit * (0.9 + 0.002 * static_cast<double>(part));
        const double side = below ? activity + by : activity - by;
        const Index power = draw.below(61);
        EndCase e;
        e.row(below ? side : -kInf, row, below ? kInf : side, static_cast<int>(power - 30));
        const RowTest t = e.test(x, 1e-9);
        const Dyadic v = exact.violation(side, below);
        ASSERT_GE(dy_cmp(decode(t.violation), v), 0);
        ASSERT_LT(dy_cmp(decode(std::nextafter(t.violation, -kInf)), v), 0);
        ASSERT_LE(exact.against_limit(decode(t.limit), side, 1e-9), 0);
        ASSERT_GT(exact.against_limit(decode(t.limit * (1.0 + 1e-14)), side, 1e-9), 0);
        ASSERT_EQ(t.passed, t.violation <= t.limit);
        if (t.passed) {
            ASSERT_LE(exact.against_limit(v, side, 1e-9), 0);
        }
        ++(t.passed ? passed : refused);
    }
    EXPECT_GT(passed, 1000);
    EXPECT_GT(refused, 1000);
}

// A violation of the limit itself passes, and 1e-300 more does not, though the double nearest to
// the sum is the limit.
TEST(KernelArithmetic, TheViolationIsRoundedUp) {
    EndCase c;
    c.row(-kInf, {1.0, 1.0}, 0.0);
    double at_limit = 1e-9; // the fixed point of x = limit(x)
    for (int i = 0; i < 20; ++i) {
        at_limit = c.test({at_limit, 0.0}, 1e-9).limit;
    }
    ASSERT_EQ(c.test({at_limit, 0.0}, 1e-9).limit, at_limit);
    EXPECT_TRUE(c.test({at_limit, 0.0}, 1e-9).passed);
    const RowTest t = c.test({at_limit, 1e-300}, 1e-9);
    ASSERT_EQ(t.limit, at_limit);
    EXPECT_FALSE(t.passed);
    EXPECT_GT(t.worst, 1.0);
}

TEST(KernelArithmetic, TheWorstRowDecidesWhetherAPointIsBetter) {
    EndCase c;
    c.row(-kInf, {1.0, 0.0}, 0.0);
    c.row(-kInf, {0.0, 1.0}, 0.0);
    const RowTest a = c.test({4e-9, 2e-9}, 1e-9);
    const RowTest b = c.test({3e-9, 3e-9}, 1e-9); // the second row is worse
    EXPECT_TRUE(rows_improve(a, b));
    EXPECT_FALSE(rows_improve(b, a));
    EXPECT_FALSE(rows_improve(a, a));
}

// Each finite side gets the limit the test has for it at this point, in the stored row; a tolerance
// that is lower already stays, and an absent side has none.
// The rows are multiplied by 2 and 2^-3. A move of x0 by 2^-40 changes the first row, at 1000 x0,
// by 1000 2^-40 = 9.1e-10; the tolerance at the new point is 1e-9 max(1, |side|, |a|_1 |x|_max) and
// the limit is 2^-8 of that.
TEST(KernelArithmetic, AMovedPointMayChangeARowByItsDriftOnly) {
    const auto read = [](double lower, double upper, double x, double x_new, int k = 1) {
        EndCase e;
        e.row(lower, {1000.0, 0.0}, upper, k);
        e.row(-kInf, {1.0, 1.0}, kInf, -3); // no side: never tested
        return read_change(e.rows(), std::vector<double>{x, 5.0}, std::vector<double>{x_new, 5.0},
                           1e-9);
    };
    constexpr double kMove = 0x1p-40;
    const RowChange none = read(0.0, 0.0, 1.0, 1.0);
    EXPECT_TRUE(none.allowed);
    EXPECT_EQ(none.row, -1);
    // At |x|_max = 5: 5e-6 2^-8 = 2e-8.
    EXPECT_TRUE(read(0.0, 0.0, kMove, 0.0).allowed);
    const RowChange far = read(0.0, 0.0, 32.0 * kMove, 0.0);
    EXPECT_FALSE(far.allowed);
    EXPECT_EQ(far.row, 0);
    EXPECT_NEAR(far.change, 32e3 * kMove, 1e-22);
    EXPECT_NEAR(far.limit, 5e-6 * 0x1p-8, 1e-20);
    // The size of the new point counts, not that of the old one.
    EXPECT_TRUE(read(0.0, 0.0, 1e3, 1e3 + 64.0 * kMove).allowed);
    EXPECT_FALSE(read(0.0, 0.0, 1e3, 0.0).allowed);
    // A side of 1e6 allows 3.9e-6, a side of 1 no more than the point: a row with both has the
    // smaller limit, whichever side it is.
    const double some = 2e-9;
    EXPECT_TRUE(read(1e6, 1e6, some, 0.0).allowed);
    EXPECT_TRUE(read(-kInf, 1e6, some, 0.0).allowed);
    EXPECT_TRUE(read(-1e6, kInf, some, 0.0).allowed);
    const double more = 1e-10;
    EXPECT_FALSE(read(-1.0, 1e6, more, 0.0).allowed);
    EXPECT_FALSE(read(-1e6, 1.0, more, 0.0).allowed);
    EXPECT_TRUE(read(-1e6, 1e6, more, 0.0).allowed);
    // What overflows or is no number is not allowed.
    EXPECT_FALSE(read(0.0, 0.0, 1e308, -1e308).allowed);
    EXPECT_FALSE(read(0.0, 0.0, std::numeric_limits<double>::quiet_NaN(), 0.0).allowed);
    EXPECT_THROW(
        (void)read_change(EndCase{}.rows(), std::vector<double>{1.0}, std::vector<double>{}, 1e-9),
        std::invalid_argument);
}

// The limit is 2^-28. The first move is a little below it, and 64 more bring the sum above it, each
// so small that a sum rounded to nearest does not change.
TEST(KernelArithmetic, SmallMovesAreNotLostInTheChangeOfARow) {
    std::vector<double> x(65, 0x1p-82);
    x[0] = 0x1p-28 * (1.0 - 0x1p-49);
    ASSERT_EQ(x[0] + x[1], x[0]);
    const std::vector<double> zero(65, 0.0);
    EndCase e;
    e.row(-kInf, std::vector<double>(65, 1.0), 0.0, 0);
    EXPECT_FALSE(read_change(e.rows(), x, zero, 0x1p-20).allowed);
    std::vector<double> first(65, 0.0);
    first[0] = x[0];
    EXPECT_TRUE(read_change(e.rows(), first, zero, 0x1p-20).allowed);
}

// Whenever the change is allowed, it is so in exact arithmetic; and it is not refused where it is
// smaller by more than the rounding errors.
TEST(KernelArithmetic, TheChangeOfARowIsOnTheSafeSideOfExactArithmetic) {
    Draw draw(20261223);
    int allowed = 0;
    int refused = 0;
    for (int c = 0; c < 20000; ++c) {
        const Index power = draw.below(21);
        const Index n = 1 + draw.below(3);
        std::vector<double> row;
        std::vector<double> x;
        std::vector<double> x_new;
        double norm = 0.0;
        double largest = 0.0;
        for (Index j = 0; j < n; ++j) {
            const Index a = draw.below(1 << 30);
            const Index at = draw.below(1 << 30);
            row.push_back(static_cast<double>(a + 1) / 3.0 * 0x1p-28);
            x_new.push_back(static_cast<double>(at) / 7.0 * 0x1p-20);
            norm += row.back();
            largest = std::max(largest, x_new.back());
        }
        const double ftol = 1e-9;
        const double side = 3.0;
        const double limit = 0x1p-8 * ftol * std::max(side, norm * largest);
        // About the limit, by units in its last place, in the first coordinate.
        const Index off = draw.below(41);
        x = x_new;
        x[0] += limit / row[0] * (1.0 + static_cast<double>(off - 20) * 0x1p-52);
        EndCase e;
        e.row(-kInf, row, side, static_cast<int>(power) - 10);
        const bool got = read_change(e.rows(), x, x_new, ftol).allowed;
        Dyadic change = dy_zero();
        Dyadic size = dy_zero();
        for (std::size_t j = 0; j < row.size(); ++j) {
            const Dyadic move = dy_abs(dy_sub(decode(x_new[j]), decode(x[j])));
            change = dy_add(change, dy_mul(decode(row[j]), move));
            size = dy_add(size, dy_mul(decode(row[j]), decode(largest)));
        }
        const Dyadic whole = dy_cmp(size, decode(side)) > 0 ? size : decode(side);
        const Dyadic exact = dy_mul(dy_mul(decode(ftol), whole), decode(0x1p-8));
        if (got) {
            ++allowed;
            ASSERT_LE(dy_cmp(change, exact), 0) << c;
        } else {
            ++refused;
            ASSERT_GT(dy_cmp(dy_mul(change, decode(1.0 + 0x1p-46)), exact), 0) << c;
        }
    }
    EXPECT_GT(allowed, 1000);
    EXPECT_GT(refused, 1000);
}

TEST(KernelArithmetic, TolerancesAreLoweredToTheLimits) {
    for (const int k : {0, 3, -5}) {
        EndCase c;
        c.row(-1.0, {1.0}, 1e9, k);
        c.row(-kInf, {1.0}, 1e9, k);
        c.row(1e9, {1.0}, kInf, k);
        const double unit = std::ldexp(1.0, k);
        std::vector<double> lower{5e-9 * unit, 0.0, 1e-12 * unit};
        std::vector<double> upper{unit, unit, 0.0};
        lower_tolerances(c.rows(), std::vector<double>{2.0}, 1e-9, lower, upper);
        EXPECT_NEAR(lower[0], 1e-9 * unit, 1e-14 * unit);
        // gamma_2 (2 + 1e9)
        EXPECT_NEAR(upper[0], (1e-9 + 0x1p-52 * 1e9) * unit, 1e-14 * unit);
        EXPECT_EQ(upper[1], upper[0]);
        EXPECT_EQ(lower[1], 0.0);
        EXPECT_EQ(lower[2], 1e-12 * unit);
        EXPECT_EQ(upper[2], 0.0);
    }
}

// Against exact arithmetic: a side moves by at most 15/16 of the tolerance, and the next double
// would be further away than that less a rounding error.
TEST(KernelArithmetic, ASideIsMovedByNoMoreThanItsShare) {
    Draw draw(20261224);
    int moved = 0;
    int stayed = 0;
    for (int c = 0; c < 4000; ++c) {
        const int k = static_cast<int>(draw.below(41)) - 20;
        const double tolerance = draw.below(2) == 0 ? 1e-9 : 1e-6;
        const double size = std::ldexp(1.0, static_cast<int>(draw.below(50)) - 15);
        const double b =
            c % 50 == 0 ? 0.0 : size * (static_cast<double>(draw.below(4001)) - 2000.0) / 1999.0;
        EndCase e;
        e.row(b, {1.0}, b, k);
        std::vector<double> lower = e.row_lower;
        std::vector<double> upper = e.row_upper;
        const Index changed = move_row_sides(e.rows(), tolerance, lower, upper);
        ASSERT_EQ(changed, (lower[0] != e.row_lower[0]) + (upper[0] != e.row_upper[0]));
        const Dyadic most =
            dy_mul(dy_mul(decode(0.9375), decode(tolerance)), decode(std::ldexp(1.0, k)));
        const Dyadic least = dy_mul(most, decode(1.0 - 0x1p-50));
        const auto distance = [&](double v) {
            return dy_abs(dy_sub(decode(v), decode(e.row_upper[0])));
        };
        for (const bool below : {true, false}) {
            const double v = below ? lower[0] : upper[0];
            ASSERT_TRUE(below ? v <= e.row_lower[0] : v >= e.row_upper[0]);
            ASSERT_LE(dy_cmp(distance(v), most), 0);
            ASSERT_GE(dy_cmp(distance(std::nextafter(v, below ? -kInf : kInf)), least), 0);
        }
        moved += changed > 0 ? 1 : 0;
        stayed += changed == 0 ? 1 : 0;
    }
    EXPECT_GT(moved, 1000);
    EXPECT_GT(stayed, 100);
}

TEST(KernelArithmetic, SidesThatCannotMoveStay) {
    constexpr double kLargest = std::numeric_limits<double>::max();
    EndCase e;
    e.row(-kInf, {1.0}, 1.0);          // no lower side
    e.row(-kLargest, {1.0}, kLargest); // the move is beyond the range of a double
    std::vector<double> lower = e.row_lower;
    std::vector<double> upper = e.row_upper;
    EXPECT_EQ(move_row_sides(e.rows(), 0x1p1000, lower, upper), 1);
    EXPECT_EQ(lower, e.row_lower);
    EXPECT_GT(upper[0], 0x1p999);
    EXPECT_EQ(upper[1], kLargest);
    // The sum overflows although the move is less than the distance to the largest double.
    EndCase half;
    half.row(-0x1p1023, {1.0}, 0x1p1023);
    lower = half.row_lower;
    upper = half.row_upper;
    EXPECT_EQ(move_row_sides(half.rows(), 0x1.4p1023, lower, upper), 0);
    EXPECT_EQ(lower, half.row_lower);
    EXPECT_EQ(upper, half.row_upper);
    // The move itself is infinite in the stored row.
    e.exponent = {1000, 1000};
    lower = e.row_lower;
    upper = e.row_upper;
    EXPECT_EQ(move_row_sides(e.rows(), 0x1p1000, lower, upper), 0);
    EXPECT_EQ(upper, e.row_upper);
}

// The caller's sides 3 and 1, held at 2 or opened to [1, 3]: the moved side is counted from the
// caller's, and one that lies further out stays.
TEST(KernelArithmetic, CrossedSidesAreMovedFromTheCallersOwn) {
    EndCase e;
    e.row(3.0, {1.0}, 1.0);
    std::vector<double> lower{2.0};
    std::vector<double> upper{2.0};
    EXPECT_EQ(move_row_sides(e.rows(), 0.5, lower, upper), 0);
    EXPECT_EQ(lower[0], 2.0);
    EXPECT_EQ(move_row_sides(e.rows(), 1.6, lower, upper), 2);
    EXPECT_NEAR(lower[0], 1.5, 1e-15);
    EXPECT_NEAR(upper[0], 2.5, 1e-15);
    lower[0] = 1.0;
    upper[0] = 3.0;
    EXPECT_EQ(move_row_sides(e.rows(), 1.6, lower, upper), 0);
    EXPECT_EQ(lower[0], 1.0);
}

TEST(KernelArithmetic, TolerancesAfterAMoveCountFromTheMovedSide) {
    for (const int k : {0, 3, -5}) {
        const double unit = std::ldexp(1.0, k);
        EndCase e;
        e.row(-1.0, {1.0}, 1e9, k);
        e.row(3.0, {1.0}, 1.0, k); // crossed
        e.row(-kInf, {1.0}, 1.0, k);
        const std::vector<double> x{2.0};
        const double rounding = 0x1p-52 * 1e9; // gamma_2 (2 + 1e9), nearly
        std::vector<double> lower{unit, unit, 0.0};
        std::vector<double> upper{unit, unit, 1e-12 * unit};
        lower_tolerances_at_move(e.rows(), x, 1e-9, lower, upper);
        EXPECT_NEAR(lower[0], 3.0 / 64.0 * 1e-9 * unit, 1e-14 * unit);
        EXPECT_NEAR(upper[0], (3.0 / 64.0 * 1e-9 + rounding) * unit, 1e-14 * unit);
        EXPECT_EQ(lower[2], 0.0);
        EXPECT_EQ(upper[2], 1e-12 * unit); // never raised

        lower = {unit, unit, 0.0};
        upper = {unit, unit, unit};
        const std::vector<double> at_lower{-1.0 * unit, 2.5 * unit, -kInf};
        const std::vector<double> at_upper{1e9 * unit, 3.0 * unit, 1.0 * unit};
        lower_moved_tolerances(e.rows(), at_lower, at_upper, x, 0.6, true, lower, upper);
        EXPECT_NEAR(lower[0], 0.6 / 16.0 * unit, 1e-14 * unit);
        // The crossed row: the caller's lower side 3 is 0.5 away, its upper side 1 is 2 away, which
        // leaves nothing but the least share.
        EXPECT_NEAR(lower[1], 0.1 * unit, 1e-14 * unit);
        EXPECT_NEAR(upper[1], 0.6 * 3.0 / 64.0 * unit, 1e-14 * unit);
        EXPECT_NEAR(upper[2], 0.6 / 16.0 * unit, 1e-14 * unit);
        EXPECT_EQ(lower[2], 0.0);

        // Without a move only the crossed row has other sides than the caller's.
        lower = {unit, unit, 0.0};
        upper = {unit, unit, unit};
        std::vector<double> plain_lower = lower;
        std::vector<double> plain_upper = upper;
        lower_tolerances(e.rows(), x, 0.6, plain_lower, plain_upper);
        lower_moved_tolerances(e.rows(), at_lower, at_upper, x, 0.6, false, lower, upper);
        EXPECT_EQ(lower[0], plain_lower[0]);
        EXPECT_EQ(upper[0], plain_upper[0]);
        EXPECT_EQ(upper[2], plain_upper[2]);
        EXPECT_NEAR(lower[1], 0.1 * unit, 1e-14 * unit);
        EXPECT_NEAR(upper[1], 0.6 * 3.0 / 64.0 * unit, 1e-14 * unit);
    }
}

// Whenever two sides may cross by what they do, the test of an end accepts the double next to their
// middle at both. Judged in exact arithmetic: the limit is never above the exact one either.
TEST(KernelArithmetic, TheMiddleOfACrossedRowIsAcceptedAtBothSides) {
    Draw draw(20261225);
    int near = 0;
    int far = 0;
    for (int c = 0; c < 20000; ++c) {
        const double tolerance = draw.below(2) == 0 ? 1e-9 : 1e-6;
        const double u = std::ldexp(1.0 + static_cast<double>(draw.below(1 << 20)) / 0x1p20,
                                    static_cast<int>(draw.below(71)) - 10);
        double l = u;
        for (Index step = 1 + draw.below(5); step > 0; --step) {
            l = std::nextafter(l, kInf);
        }
        l += tolerance * static_cast<double>(draw.below(9)) / 4.0;
        const double a = std::ldexp(1.0 + static_cast<double>(draw.below(1 << 20)) / 0x1p20,
                                    static_cast<int>(draw.below(21)) - 10);
        const double limit = crossed_row_tolerance(1, l, u, tolerance);
        const Dyadic rest = decode(0x1p53 - 2.0); // gamma_2 = 2 / (2^53 - 2)
        ASSERT_LE(dy_cmp(dy_mul(decode(limit), rest),
                         dy_mul(decode(2.0), dy_add(dy_mul(decode(tolerance), rest),
                                                    dy_mul(decode(2.0), decode(u))))),
                  0);
        if (read_pair(l, u, limit) != PairOrder::kNear) {
            ++far;
            continue;
        }
        ++near;
        EndCase e;
        e.row(l, {a}, u);
        const std::vector<double> x{snap_value(l, u) / a};
        std::vector<std::uint8_t> failed(1, 0);
        ASSERT_TRUE(read_rows(e.rows(), x, tolerance, failed).passed) << c;
    }
    EXPECT_GT(near, 5000);
    EXPECT_GT(far, 1000);
    EXPECT_EQ(crossed_row_tolerance(1, 0.0, -1.0, 1e308), std::numeric_limits<double>::max());
}

// Beside a side 0 there is no rounding term, and the formula alone, rounded down, is below twice
// the tolerance: the point 1e-9 is within 1e-9 of both sides 2e-9 and 0.
TEST(KernelArithmetic, TwoSidesMayCrossByTwiceTheTolerance) {
    for (const double tolerance : {1e-9, 1e-6, 0.1, 0x1p-1074}) {
        const double twice = 2.0 * tolerance;
        for (const auto &[l, u] : {std::pair{twice, 0.0}, std::pair{0.0, -twice}}) {
            const double limit = crossed_row_tolerance(1, l, u, tolerance);
            EXPECT_EQ(limit, twice);
            EXPECT_EQ(read_pair(l, u, limit), PairOrder::kNear);
        }
        EXPECT_EQ(read_pair(std::nextafter(twice, kInf), 0.0,
                            crossed_row_tolerance(1, std::nextafter(twice, kInf), 0.0, tolerance)),
                  PairOrder::kCrossed);
    }
}

TEST(KernelArithmetic, TheLargestViolationIsReadAtTheGivenSides) {
    EndCase c;
    c.row(0.0, {1.0, 1.0}, 0.0, -1);
    c.row(-kInf, {4.0, 0.0}, 8.0, -3);
    const std::vector<double> lower{0.0, -kInf};
    const std::vector<double> upper{0.0, 1.0};
    // The first row holds; the second is beyond 1 by 3, and within its stored side 8.
    RowViolation v = largest_violation(c.rows(), std::vector<double>{1.0, -1.0}, lower, upper);
    EXPECT_EQ(v.size, 3.0);
    EXPECT_EQ(v.row, 1);
    v = largest_violation(c.rows(), std::vector<double>{0.25, -0.5}, lower, upper);
    EXPECT_EQ(v.size, 0.25);
    EXPECT_EQ(v.row, 0);
    v = largest_violation(c.rows(), std::vector<double>{0.0, 0.0}, lower, upper);
    EXPECT_EQ(v.size, 0.0);
    EXPECT_EQ(v.row, -1);
    // A crossed pair is violated on one side at every point.
    const std::vector<double> above{2.0, -kInf};
    const std::vector<double> below{1.0, kInf};
    v = largest_violation(c.rows(), std::vector<double>{1.0, 0.5}, above, below);
    EXPECT_EQ(v.size, 0.5);
    EXPECT_EQ(largest_violation(c.rows(), std::vector<double>{kInf, 0.0}, lower, upper).size, kInf);
}

// Against the exact sum, in random problems with entries of very different size. Every violation
// counts, however small.
TEST(KernelArithmetic, EnclosesTheSumOfTheViolations) {
    Draw draw(20261223);
    double widest = 0.0;
    int violated = 0;
    for (int trial = 0; trial < 3000; ++trial) {
        const Index range = trial % 2 == 0 ? 0 : 40;
        const auto number = [&] {
            const double size = std::ldexp(static_cast<double>(draw.below(Index{1} << 53)), -53);
            return std::ldexp(draw.below(2) == 0 ? size : -size,
                              static_cast<int>(draw.below(2 * range + 1) - range));
        };
        const auto side = [&](double missing) { return draw.below(4) == 0 ? missing : number(); };
        const auto n = static_cast<std::size_t>(1 + draw.below(5));
        std::vector<double> x(n);
        std::vector<double> lower(n);
        std::vector<double> upper(n);
        Dyadic sum = dy_zero();
        double size = 0.0;
        const auto add = [&](const Dyadic &value, double l, double u) {
            for (const bool below : {true, false}) {
                const double b = below ? l : u;
                if (std::isinf(b)) {
                    continue;
                }
                const Dyadic v = below ? dy_sub(decode(b), value) : dy_sub(value, decode(b));
                size += std::fabs(b);
                if (dy_sign(v) > 0) {
                    sum = dy_add(sum, v);
                    ++violated;
                }
            }
        };
        for (std::size_t j = 0; j < n; ++j) {
            x[j] = number();
            lower[j] = side(-kInf);
            upper[j] = side(kInf);
            if (lower[j] > upper[j]) {
                std::swap(lower[j], upper[j]);
            }
            size += std::fabs(x[j]);
            add(decode(x[j]), lower[j], upper[j]);
        }
        EndCase c;
        for (Index i = draw.below(4); i > 0; --i) {
            std::vector<double> entries(n);
            Dyadic activity = dy_zero();
            for (std::size_t j = 0; j < n; ++j) {
                entries[j] = draw.below(4) == 0 ? 0.0 : number();
                activity = dy_add(activity, dy_mul(decode(entries[j]), decode(x[j])));
                size += std::fabs(entries[j] * x[j]);
            }
            double l = side(-kInf);
            double u = side(kInf);
            if (l > u) {
                std::swap(l, u);
            }
            c.row(l, entries, u);
            add(activity, l, u);
        }
        const ObjectiveRange r = c.violations(x, lower, upper, trial / 2 % 4);
        EXPECT_LE(dy_cmp(decode(r.lo), sum), 0) << trial;
        EXPECT_GE(dy_cmp(decode(r.hi), sum), 0) << trial;
        widest = std::max(widest, (r.hi - r.lo) / size);
    }
    EXPECT_GT(violated, 3000);
    EXPECT_GT(widest, 0.0);
    EXPECT_LT(widest, 64.0 * 0x1p-53);
}

// The sum of many equal violations is far off: 0.1 is added 20001 times.
TEST(KernelArithmetic, EnclosesASumOfManyViolations) {
    const std::vector<double> x(20001, 0.1);
    const std::vector<double> none(x.size(), -kInf);
    const std::vector<double> zero(x.size(), 0.0);
    const Dyadic sum = dy_mul(decode(0.1), decode(20001.0));
    const ObjectiveRange r = EndCase{}.violations(x, none, zero);
    EXPECT_LE(dy_cmp(decode(r.lo), sum), 0);
    EXPECT_GE(dy_cmp(decode(r.hi), sum), 0);
    EXPECT_LT(r.hi - r.lo, 1e-7);
}

// A row of many entries, whose activity is far off: again 0.1, added 20001 times. The side is one
// that the rounded sum meets and the exact one does not.
TEST(KernelArithmetic, TheErrorOfALongRowCounts) {
    const std::size_t n = 20001;
    const std::vector<double> x(n, 1.0);
    const std::vector<double> none(n, -kInf);
    const std::vector<double> all(n, kInf);
    double rounded = 0.0;
    for (std::size_t j = 0; j < n; ++j) {
        rounded += 0.1;
    }
    const Dyadic exact = dy_mul(decode(0.1), decode(static_cast<double>(n)));
    const Dyadic missed = dy_sub(decode(rounded), exact);
    ASSERT_NE(dy_sign(missed), 0);
    EndCase c;
    c.row(rounded, std::vector<double>(n, 0.1), rounded);
    c.row(-kInf, std::vector<double>(n, 1e-30), kInf); // a later row does not hide its error
    const ObjectiveRange r = c.violations(x, none, all);
    EXPECT_EQ(r.lo, 0.0);
    EXPECT_GE(r.hi, std::fabs(rounded - static_cast<double>(n) * 0.1));
    EXPECT_LT(r.hi, 1e-6);
}

// The weight of a column against exact arithmetic: Gamma of its row times each entry.
TEST(KernelArithmetic, AWeightIsNoSmallerThanItsSum) {
    Draw draw(20261224);
    for (int trial = 0; trial < 500; ++trial) {
        const auto n = static_cast<std::size_t>(1 + draw.below(4));
        std::vector<Dyadic> exact(n, dy_zero());
        std::vector<double> size(n, 0.0);
        EndCase c;
        for (Index i = 1 + draw.below(3); i > 0; --i) {
            std::vector<double> entries(n);
            Index count = 0;
            for (double &a : entries) {
                a = std::ldexp(static_cast<double>(1 + draw.below(Index{1} << 53)), -53);
                a = draw.below(4) == 0 ? 0.0 : draw.below(2) == 0 ? a : -a;
                count += static_cast<Index>(a != 0.0);
            }
            for (std::size_t j = 0; j < n; ++j) {
                const double a = std::fabs(entries[j]);
                exact[j] = dy_add(exact[j], dy_mul(decode(gamma_up(count)), decode(a)));
                size[j] += gamma_up(count) * a;
            }
            c.row(-kInf, entries, kInf);
        }
        std::vector<double> weight(n, -1.0);
        activity_error_weights(c.rows(), weight);
        for (std::size_t j = 0; j < n; ++j) {
            EXPECT_GE(dy_cmp(decode(weight[j]), exact[j]), 0) << trial;
            EXPECT_LE(weight[j], size[j] * (1.0 + 0x1p-48)) << trial;
        }
    }
}

// Without a violation the upper end is the error: no smaller than the exact sum of the products.
TEST(KernelArithmetic, TheErrorIsNoSmallerThanItsSum) {
    const std::size_t n = 20001;
    const std::vector<double> none(n, -kInf);
    const std::vector<double> all(n, kInf);
    EndCase c;
    c.row(-kInf, std::vector<double>(n, 1.0), kInf);
    std::vector<double> weight(n);
    activity_error_weights(c.rows(), weight);
    for (const double value : {0.1, 0.2, 0.3, 0.6, 0.7, 0.9, 1.1, 1.3}) {
        const std::vector<double> x(n, value);
        const Dyadic exact =
            dy_mul(dy_mul(decode(weight[0]), decode(value)), decode(static_cast<double>(n)));
        const ObjectiveRange r = c.violations(x, none, all);
        EXPECT_EQ(r.lo, 0.0);
        EXPECT_GE(dy_cmp(decode(r.hi), exact), 0) << value;
        EXPECT_LE(r.hi, weight[0] * value * static_cast<double>(n) * (1.0 + 1e-10));
    }
}

// The violations stand where one of the partial sums gets them all, in each of them once.
TEST(KernelArithmetic, EnclosesASumOfViolationsInOnePlaceOfFour) {
    const std::size_t n = 40000;
    const Dyadic sum = dy_mul(decode(0.1), decode(static_cast<double>(n / 4)));
    for (std::size_t place = 0; place < 4; ++place) {
        SCOPED_TRACE(place);
        std::vector<double> x(n, 0.0);
        for (std::size_t j = place; j < n; j += 4) {
            x[j] = 0.1;
        }
        const ObjectiveRange r =
            EndCase{}.violations(x, std::vector<double>(n, -kInf), std::vector<double>(n, 0.0));
        EXPECT_LE(dy_cmp(decode(r.lo), sum), 0);
        EXPECT_GE(dy_cmp(decode(r.hi), sum), 0);
    }
}

// Each product is a quarter of the smallest number and is lost: with many rows of one column the
// violations add up to more than one such number for each column.
TEST(KernelArithmetic, EveryLostProductCounts) {
    const int rows = 100;
    EndCase c;
    for (int i = 0; i < rows; ++i) {
        c.row(-kInf, {0x1p-540}, 0.0);
    }
    for (const int way : {0, 1}) {
        const ObjectiveRange r = c.violations({0x1p-536}, {-kInf}, {kInf}, way);
        EXPECT_EQ(r.lo, 0.0);
        EXPECT_GE(r.hi, rows / 4 * 0x1p-1074);
        EXPECT_LT(r.hi, 1e-300);
    }
}

// The products are lost, and with them the violation of the row.
TEST(KernelArithmetic, AViolationThatUnderflowsCounts) {
    EndCase c;
    c.row(-kInf, {1e-200, 1e-200}, 0.0);
    const std::vector<double> none(2, -kInf);
    const std::vector<double> all(2, kInf);
    const ObjectiveRange r = c.violations({1e-200, 1e-200}, none, all);
    EXPECT_EQ(r.lo, 0.0);
    EXPECT_GT(r.hi, 0.0);
    EXPECT_LT(r.hi, 1e-300);
}

TEST(KernelArithmetic, AViolationThatIsNotKnownHasInfiniteEnds) {
    EndCase c;
    c.row(-1.0, {1e300, -1e300}, 1.0);
    const std::vector<double> none(2, -kInf);
    const std::vector<double> all(2, kInf);
    const auto unknown = [&](const std::vector<double> &x, int way = 0) {
        const ObjectiveRange r = c.violations(x, none, all, way);
        return r.lo == -kInf && r.hi == kInf;
    };
    EXPECT_FALSE(unknown({1e-20, 1e-20}));
    EXPECT_TRUE(unknown({1e10, 1e10}));    // the products overflow
    EXPECT_TRUE(unknown({1e10, 1e10}, 1)); // the activity is inf - inf, which violates no side
    EXPECT_TRUE(unknown({1e10, 0.0}));
    for (const double bad : {kInf, -kInf, std::numeric_limits<double>::quiet_NaN()}) {
        EXPECT_TRUE(unknown({bad, 0.0}));
    }
    // Neither x nor an activity is large here, but the sum of the violations is.
    EndCase sides;
    sides.row(1.7e308, {1.0}, kInf);
    const ObjectiveRange r =
        sides.violations({0.0}, std::vector<double>{1.7e308}, std::vector<double>{kInf});
    EXPECT_EQ(r.lo, -kInf);
    EXPECT_EQ(r.hi, kInf);
}

TEST(KernelArithmetic, AViolationDoesNotDependOnTheCallersRounding) {
    if (!FpEnvGuard::supported()) {
        GTEST_SKIP() << "no guard for this environment";
    }
    EndCase c;
    c.row(5.0, {0.1, 0.7}, 6.0);
    c.row(-1.0, {0.3, -1.1}, 0.1);
    const std::vector<double> x{12.3, 0.3};
    const std::vector<double> lower{0.1, 0.7};
    const std::vector<double> upper{9.7, 1.3};
    const std::vector<double> activity{1.44, 3.36};
    std::vector<double> weight(2);
    activity_error_weights(c.rows(), weight);
    const ObjectiveRange expected = violation_bounds(c.rows(), activity, x, lower, upper, weight);
    EXPECT_GT(expected.lo, 9.0);
    const int before = std::fegetround();
    for (const int mode : {FE_UPWARD, FE_DOWNWARD, FE_TOWARDZERO}) {
        SCOPED_TRACE(mode);
        std::fesetround(mode);
        std::vector<double> again(2);
        activity_error_weights(c.rows(), again);
        const ObjectiveRange r = violation_bounds(c.rows(), activity, x, lower, upper, weight);
        std::fesetround(before);
        EXPECT_EQ(again, weight);
        EXPECT_EQ(r.lo, expected.lo);
        EXPECT_EQ(r.hi, expected.hi);
    }
}

// The sum 1 + 2^-60 rounds to 1; the distance to 1 is 2^-60 all the same. On the stored row.
TEST(KernelArithmetic, DistancesAreSummedExactly) {
    EndCase c;
    c.row(-kInf, {1.0, 1.0}, 1.0, -2);
    c.row(-kInf, {1.0, 0.0}, 3.0);
    c.row(-kInf, {1.0, 0.0}, 3.0);
    std::vector<double> out(3, 7.0);
    const std::vector<double> target{0.25, 3.0, 3.0};
    const std::vector<std::uint8_t> wanted{1, 0, 1};
    exact_distances(c.rows(), std::vector<double>{1.0, 0x1p-60}, target, wanted, out);
    EXPECT_EQ(out, (std::vector<double>{-0x1p-62, 0.0, 2.0}));
    exact_distances(c.rows(), std::vector<double>{kInf, 0.0}, target, wanted, out);
    EXPECT_FALSE(std::isfinite(out[2]));
}

TEST(KernelArithmetic, RefusesInconsistentRowTests) {
    EndCase c;
    c.row(0.0, {1.0}, 1.0);
    const std::vector<double> x{0.0};
    std::vector<double> one(1);
    std::vector<double> two(2);
    std::vector<std::uint8_t> marks(2);
    EXPECT_THROW((void)read_rows(c.rows(), x, 1e-9, marks), std::invalid_argument);
    EXPECT_THROW(lower_tolerances(c.rows(), x, 1e-9, one, two), std::invalid_argument);
    EXPECT_THROW((void)largest_violation(c.rows(), x, two, one), std::invalid_argument);
    EXPECT_THROW((void)violation_bounds(c.rows(), two, x, one, one, one), std::invalid_argument);
    EXPECT_THROW((void)violation_bounds(c.rows(), one, x, two, one, one), std::invalid_argument);
    EXPECT_THROW((void)violation_bounds(c.rows(), one, x, one, two, one), std::invalid_argument);
    EXPECT_THROW((void)violation_bounds(c.rows(), one, x, one, one, two), std::invalid_argument);
    EXPECT_THROW((void)move_row_sides(c.rows(), 1e-9, one, two), std::invalid_argument);
    EXPECT_THROW(lower_tolerances_at_move(c.rows(), x, 1e-9, two, one), std::invalid_argument);
    EXPECT_THROW(lower_moved_tolerances(c.rows(), one, two, x, 1e-9, true, one, one),
                 std::invalid_argument);
    EXPECT_THROW(exact_distances(c.rows(), x, one, marks, one), std::invalid_argument);
}

// ---- the mode of a solve ---------------------------------------------------------------------

// The guard sets nothing but what the solve needs and puts everything back.
TEST(KernelArithmetic, ASolveGuardSeesTheRoundingMode) {
    if (!FpEnvGuard::supported()) {
        GTEST_SKIP() << "no guard for this environment";
    }
    {
        SolveFpGuard guard;
        EXPECT_TRUE(guard.holds());
        EXPECT_TRUE(guard.holds());
    }
    const int before = std::fegetround();
    ASSERT_EQ(std::fesetround(FE_UPWARD), 0);
    bool holds = true;
    int during = 0;
    {
        SolveFpGuard guard;
        holds = guard.holds();
        during = std::fegetround();
    }
    std::fesetround(before);
    EXPECT_FALSE(holds);
    EXPECT_EQ(during, FE_UPWARD);
}

// A rounding mode that was wrong once is reported from then on, although it is right again.
TEST(KernelArithmetic, ASolveGuardRemembersALostMode) {
    if (!FpEnvGuard::supported()) {
        GTEST_SKIP() << "no guard for this environment";
    }
    const int before = std::fegetround();
    SolveFpGuard guard;
    EXPECT_TRUE(guard.holds());
    std::fesetround(FE_DOWNWARD);
    const bool lost = guard.holds();
    std::fesetround(before);
    const bool again = guard.holds();
    EXPECT_FALSE(lost);
    EXPECT_FALSE(again);
}

#if defined(__x86_64__) || defined(_M_X64) || defined(__aarch64__)
// Flushing switched on or an exception unmasked under the guard: reported, set right at once, and
// neither forgotten nor taken for the caller's when the caller's code runs next.
TEST(KernelArithmetic, ASolveGuardSetsALostModeAnew) {
    constexpr unsigned kFlush = 0x8040U;
    constexpr unsigned kMasks = 0x1f80U;
    const unsigned before = _mm_getcsr();
    for (const bool flush : {true, false}) {
        for (const bool asked_first : {true, false}) {
            const auto spoil = [flush] {
                const unsigned now = _mm_getcsr();
                _mm_setcsr(flush ? now | 0x8000U : now & ~0x0200U);
            };
            bool lost = true;
            unsigned anew = 0;
            unsigned callers = 0;
            unsigned resumed = 0;
            bool later = true;
            {
                SolveFpGuard guard;
                spoil();
                if (asked_first) {
                    lost = guard.holds();
                    anew = _mm_getcsr();
                }
                {
                    const SolveFpGuard::Suspended callers_mode(guard);
                    callers = _mm_getcsr();
                }
                resumed = _mm_getcsr();
                later = guard.holds();
            }
            const unsigned after = _mm_getcsr();
            _mm_setcsr(before);
            if (asked_first) {
                EXPECT_FALSE(lost);
                EXPECT_EQ(anew & (kFlush | kMasks), kMasks);
            }
            EXPECT_EQ(callers, before);
            EXPECT_EQ(resumed & (kFlush | kMasks), kMasks);
            EXPECT_FALSE(later);
            EXPECT_EQ(after, before);
        }
    }
}
#endif

} // namespace

// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// The expanding tolerance, the two-pass ratio test and the breakpoint search of the QP kernel.

#include <limits>
#include <vector>

#include <gtest/gtest.h>

#include <hven/detail/qp/kernel/expand.h>

namespace {

using namespace hven::detail::kernel;

constexpr double kInf = std::numeric_limits<double>::infinity();

HardSide bound(Index label, double residual, double rate) {
    return {label, residual, rate, 0.0, 0.0, false};
}
HardSide row(Index label, double residual, double rate, double tolerance, double growth) {
    return {label, residual, rate, tolerance, growth, true};
}

TEST(KernelExpand, ToleranceRunsFromHalfToNinetyNineHundredths) {
    for (const Index length : {kExpandLength, kExpandLength + kExpandLengthIncrement}) {
        EXPECT_EQ(expanded_tolerance(8.0, 0, length), 4.0);
        EXPECT_NEAR(expanded_tolerance(8.0, length, length), 7.92, 1e-14);
        for (Index k = 0; k < length; ++k) {
            EXPECT_NEAR(expanded_tolerance(8.0, k + 1, length) - expanded_tolerance(8.0, k, length),
                        expansion(8.0, length), 1e-14);
        }
    }
}

TEST(KernelExpand, ARateCountsFromTheAbsoluteThresholdOn) {
    for (const double norm : {1.0, 1e8}) {
        for (const double sign : {1.0, -1.0}) {
            EXPECT_TRUE(rate_counts(sign * kPivotTolerance, norm, false));
            EXPECT_FALSE(rate_counts(sign * 0.99 * kPivotTolerance, norm, false));
            EXPECT_TRUE(rate_counts(sign * 1e-300, norm, true));
        }
    }
}

TEST(KernelExpand, TheNearestSideLimitsACorrectionAtAnySpeed) {
    EXPECT_EQ(limit_correction(1.0, 3.0, 2.0, 2.0), 1.0);
    EXPECT_EQ(limit_correction(1.0, 1.0, 2.0, 2.0), 0.5);
    EXPECT_EQ(limit_correction(0.25, 1.0, 2.0, 2.0), 0.25);
    EXPECT_EQ(limit_correction(1.0, 0.0, 3.7e-27, 1e8), 0.0);
}

// In units of delta, at the tolerance 0.5.
TEST(KernelExpand, FrozenThresholdCapsTheSum) {
    constexpr double kCap = 0.99 + 0x1p-8;
    EXPECT_DOUBLE_EQ(frozen_entry_threshold(0.5, 0.0, 0.0, 1.0), 0.5);
    EXPECT_DOUBLE_EQ(frozen_entry_threshold(0.5, 0.9, 0.0, 1.0), 0.9);
    // The permitted drift counts.
    EXPECT_GT(frozen_entry_threshold(0.5, 0.9, 0x1p-8, 1.0), 0.9 + 0x1p-9);
    EXPECT_DOUBLE_EQ(frozen_entry_threshold(0.5, 0.9, 0.25, 1.0), kCap);
    // An allowance above the limit does not raise it, and neither does a large drift.
    EXPECT_DOUBLE_EQ(frozen_entry_threshold(0.5, 1.2, 0x1p-8, 1.0), kCap);
    EXPECT_DOUBLE_EQ(frozen_entry_threshold(0.5, 0.0, 0.78125, 1.0), kCap);
    EXPECT_DOUBLE_EQ(frozen_entry_threshold(5.0, 0.0, 7.8125, 10.0), 10.0 * kCap);
}

TEST(KernelExpand, NoSideNoLimit) {
    const RatioTest r = ratio_test({});
    EXPECT_EQ(r.blocker, -1);
    EXPECT_EQ(r.step, kInf);
    EXPECT_EQ(r.limit, kInf);
}

TEST(KernelExpand, StepEndsExactlyAtABound) {
    const std::vector<HardSide> sides{bound(4, -3.0, 1.0), bound(2, -1.0, 2.0)};
    const RatioTest r = ratio_test(sides);
    EXPECT_EQ(r.blocker, 1);
    EXPECT_EQ(r.limit, 0.5);
    EXPECT_EQ(r.step, 0.5);
}

TEST(KernelExpand, ABoundAlreadyReachedGivesAZeroStep) {
    const std::vector<HardSide> sides{bound(0, 0.0, 1.0)};
    const RatioTest r = ratio_test(sides);
    EXPECT_EQ(r.blocker, 0);
    EXPECT_EQ(r.step, 0.0);
}

// The row is reached first but may be passed by its tolerance; the bound has the larger rate.
TEST(KernelExpand, SecondPassPrefersTheLargestRate) {
    const std::vector<HardSide> sides{row(0, -1.0, 1.0, 1.0, 0.1), bound(1, -15.0, 10.0)};
    const RatioTest r = ratio_test(sides);
    EXPECT_EQ(r.limit, 1.5);
    EXPECT_EQ(r.blocker, 1);
    EXPECT_EQ(r.step, 1.5);
}

// A side beyond the limit is no candidate, whatever its rate.
TEST(KernelExpand, SecondPassSkipsASideBeyondTheLimit) {
    const std::vector<HardSide> sides{row(0, -1.0, 1.0, 1.0, 0.1), bound(1, -30.0, 10.0)};
    const RatioTest r = ratio_test(sides);
    EXPECT_EQ(r.limit, 2.0);
    EXPECT_EQ(r.blocker, 0);
    EXPECT_EQ(r.step, 1.0);
}

TEST(KernelExpand, TiesGoToTheSmallestLabel) {
    const std::vector<HardSide> sides{bound(7, -1.0, 1.0), bound(3, -1.0, 1.0),
                                      bound(5, -1.0, 1.0)};
    EXPECT_EQ(ratio_test(sides).blocker, 1);
}

// A row already beyond its side: the step is the minimum step, not 0 and not negative.
TEST(KernelExpand, ARowInsideItsToleranceTakesTheMinimumStep) {
    const std::vector<HardSide> sides{row(0, 0.25, 2.0, 0.5, 0.0625)};
    const RatioTest r = ratio_test(sides);
    EXPECT_EQ(r.limit, 0.125);
    EXPECT_EQ(r.step, 0.03125);
}

// The minimum step never exceeds the first pass's limit.
TEST(KernelExpand, TheMinimumStepIsLimited) {
    const std::vector<HardSide> sides{row(0, 0.5, 1.0, 0.75, 1.0)};
    EXPECT_EQ(ratio_test(sides).step, 0.25);
}

TEST(KernelExpand, SearchStopsWhereTheSlopeIsNoLongerNegative) {
    std::vector<Breakpoint> points{{5, 2.0, 2.0}, {7, 1.0, 1.0}, {1, 3.0, 4.0}};
    const BreakpointSearch s = breakpoint_search(points, -3.0);
    EXPECT_EQ(s.step, 2.0); // the slope is 0 there
    ASSERT_EQ(s.index, 1);
    EXPECT_EQ(points[1].label, 5);
}

TEST(KernelExpand, SearchEndsAtTheLastBreakpoint) {
    std::vector<Breakpoint> points{{0, 2.0, 1.0}, {1, 1.0, 1.0}};
    const BreakpointSearch s = breakpoint_search(points, -3.0);
    EXPECT_EQ(s.step, 2.0);
    EXPECT_EQ(s.index, 1);
    std::vector<Breakpoint> none;
    EXPECT_EQ(breakpoint_search(none, -1.0).index, -1);
    EXPECT_EQ(breakpoint_search(none, -1.0).step, kInf);
}

TEST(KernelExpand, EqualBreakpointsGoByLabel) {
    std::vector<Breakpoint> points{{9, 1.0, 2.0}, {4, 1.0, 2.0}};
    const BreakpointSearch s = breakpoint_search(points, -1.0);
    ASSERT_EQ(s.index, 0);
    EXPECT_EQ(points[0].label, 4);
}

} // namespace

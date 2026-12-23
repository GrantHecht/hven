// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// The expanding tolerance, the two-pass ratio test and the breakpoint search of the QP kernel.

#include <cmath>
#include <vector>

#include <gtest/gtest.h>

#include <hven/detail/qp/kernel/expand.h>

namespace {

using namespace hven::detail::kernel;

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

TEST(KernelExpand, TheNearestSideLimitsACorrection) {
    EXPECT_EQ(limit_correction(1.0, 3.0, 2.0, 1.0), 1.0);
    EXPECT_EQ(limit_correction(1.0, 1.0, 2.0, 1.0), 0.5);
    EXPECT_EQ(limit_correction(0.25, 1.0, 2.0, 1.0), 0.25);
}

// A variable at its bound blocks the correction, unless all of it moves the variable by no more
// than a harmless part of the smallest row tolerance.
TEST(KernelExpand, AHarmlessMoveDoesNotLimitACorrection) {
    for (const double delta : {1e-9, 1.0}) {
        EXPECT_EQ(limit_correction(1.0, 0.0, 0x1p-12 * delta, delta), 1.0);
        EXPECT_EQ(limit_correction(1.0, 0.0, 0x1p-11 * delta, delta), 0.0);
    }
    EXPECT_EQ(limit_correction(1.0, 0.0, 1e-300, 0.0), 0.0);   // no finite row side
    EXPECT_EQ(limit_correction(1.0, 1e300, 1e-300, 0.0), 1.0); // the quotient overflows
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
    EXPECT_EQ(r.binding, -1);
    EXPECT_EQ(r.blocker, -1);
}

// A side whose quotient overflows cannot stop the step, not even as the only one.
TEST(KernelExpand, ASideWhoseQuotientOverflowsIsLeftOut) {
    const HardSide far = bound(0, -1e300, 1e-300);
    EXPECT_EQ(ratio_test(std::vector<HardSide>{far}).binding, -1);
    const std::vector<HardSide> sides{far, bound(1, -1.0, 1.0)};
    const RatioTest r = ratio_test(sides);
    EXPECT_EQ(r.binding, 1);
    EXPECT_EQ(r.blocker, 1);
    EXPECT_EQ(r.step, 1.0);
}

// The binding side is a candidate by its index: rounding can put its own quotient above the limit.
TEST(KernelExpand, TheBindingSideIsACandidateWhateverItsQuotient) {
    const std::vector<HardSide> sides{bound(0, -1.0, 1.0)};
    const RatioTest r = second_pass(sides, std::nextafter(1.0, 0.0), 0);
    EXPECT_EQ(r.blocker, 0);
    EXPECT_EQ(r.step, 1.0); // the bound itself
}

TEST(KernelExpand, ASideStopsBeforeABreakpointAsFar) {
    RatioTest hard;
    BreakpointSearch sum;
    EXPECT_FALSE(side_stops_first(hard, sum));
    sum = {0, 2.0};
    EXPECT_FALSE(side_stops_first(hard, sum));
    hard.binding = hard.blocker = 0;
    hard.step = 2.0;
    EXPECT_TRUE(side_stops_first(hard, sum));
    hard.step = 3.0;
    EXPECT_FALSE(side_stops_first(hard, sum));
    EXPECT_TRUE(side_stops_first(hard, {}));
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

// In the other order the label alone decides, among the sides that the limit admits.
TEST(KernelExpand, TheSmallestLabelCanDecide) {
    const std::vector<HardSide> sides{bound(7, -10.0, 10.0), bound(5, -1.0, 1.0),
                                      bound(6, -3.0, 3.0), bound(2, -2.0, 1.0)};
    EXPECT_EQ(ratio_test(sides).blocker, 0);
    const RatioTest r = ratio_test(sides, SideOrder::kSmallestLabel);
    EXPECT_EQ(r.limit, 1.0);
    EXPECT_EQ(r.blocker, 1);
    EXPECT_EQ(r.step, 1.0);
}

// But not a rate that is small beside the largest one of them.
TEST(KernelExpand, TheSmallestLabelIsNoWeakPivot) {
    std::vector<HardSide> sides{bound(4, 0.0, 4.0), bound(3, 0.0, 0x1p-18), bound(2, 0.0, 0x1p-19),
                                bound(1, 0.0, std::nextafter(0x1p-18, 0.0))};
    EXPECT_EQ(ratio_test(sides, SideOrder::kSmallestLabel).blocker, 1);
    sides = {bound(3, 0.0, 1e-10), bound(4, 0.0, 1.0)};
    EXPECT_EQ(ratio_test(sides, SideOrder::kSmallestLabel).blocker, 1);
    // A larger rate that the step does not reach does not count.
    sides = {bound(3, 0.0, 1.0), bound(2, -1.0, 0x1p21), bound(4, 0.0, 2.0)};
    EXPECT_EQ(ratio_test(sides, SideOrder::kSmallestLabel).blocker, 0);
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
}

TEST(KernelExpand, EqualBreakpointsGoByLabel) {
    std::vector<Breakpoint> points{{9, 1.0, 2.0}, {4, 1.0, 2.0}};
    const BreakpointSearch s = breakpoint_search(points, -1.0);
    ASSERT_EQ(s.index, 0);
    EXPECT_EQ(points[0].label, 4);
}

} // namespace

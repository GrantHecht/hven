// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// The ratio test of the QP kernel's optimality phase.

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <limits>
#include <vector>

#include <gtest/gtest.h>

#include <hven/detail/qp/kernel/optimality_ratio.h>

namespace {

using namespace hven::detail::kernel;
using Sides = std::vector<HardSide>;
using Rates = std::vector<double>;

HardSide bound(Index label, double residual, double rate) {
    return {label, residual, rate, 0.0, 0.0, false};
}
HardSide row(Index label, double residual, double rate, double tolerance, double growth) {
    return {label, residual, rate, tolerance, growth, true};
}

// The noise limit is 2^10 u times the largest rate of all, the slacks' included. A common factor
// changes nothing: there is no lower limit of the norm.
TEST(KernelOptimalityRatio, TheNormCoversTheSlacksAndHasNoFloor) {
    for (const double f : {1.0, 0x1p-45, 0x1p45}) {
        SCOPED_TRACE(f);
        const Rates rates{f, f, f, 0x1p-42 * f};
        const DirectionNorm with = direction_norm(rates, Rates{-3 * f});
        EXPECT_TRUE(with.finite);
        EXPECT_EQ(with.value, 3 * f);
        EXPECT_FALSE(rate_beyond_noise(rates[3], with.value));
        EXPECT_TRUE(rate_beyond_noise(rates[0], with.value));
        const DirectionNorm without = direction_norm(rates, {});
        EXPECT_EQ(without.value, f);
        EXPECT_TRUE(rate_beyond_noise(rates[3], without.value));
        // The limit itself does not count, and neither does a rate away from the side.
        EXPECT_FALSE(rate_beyond_noise(0x1p-43 * f, f));
        EXPECT_TRUE(rate_beyond_noise(std::nextafter(0x1p-43 * f, 1e300), f));
        EXPECT_FALSE(rate_beyond_noise(-f, f));
    }
    EXPECT_EQ(direction_norm({}, {}).value, 0.0);
    EXPECT_FALSE(rate_beyond_noise(0.0, 0.0));
}

TEST(KernelOptimalityRatio, ARateThatIsNoNumberIsReported) {
    const double inf = std::numeric_limits<double>::infinity();
    const double nan = std::numeric_limits<double>::quiet_NaN();
    for (const double bad : {inf, -inf, nan}) {
        EXPECT_FALSE(direction_norm(Rates{bad, 1.0}, Rates{1.0}).finite);
        EXPECT_FALSE(direction_norm(Rates{1.0}, Rates{1.0, bad, 2.0}).finite);
    }
}

// A variable on its bound whose exact rate is 0 and whose computed one is rounding: it must not
// stop the step. Just above the limit of the noise it does.
TEST(KernelOptimalityRatio, NoiseGivesNoLimit) {
    const Sides noise{bound(0, 0.0, 0x1p-54), bound(1, -1.0, 1.0)};
    OptimalityRatio r = optimality_ratio(noise, 1.0);
    EXPECT_EQ(r.binding, 1);
    EXPECT_EQ(r.blocker, 1);
    EXPECT_EQ(r.step, 1.0);
    r = optimality_ratio(Sides{noise[0]}, 1.0);
    EXPECT_EQ(r.binding, -1);
    EXPECT_EQ(r.blocker, -1);
    const Sides above{bound(0, 0.0, 0x1.001p-43), bound(1, -1.0, 1.0)};
    r = optimality_ratio(above, 1.0);
    EXPECT_EQ(r.binding, 0);
    EXPECT_EQ(r.limit, 0.0);
    EXPECT_EQ(r.blocker, -1);
    EXPECT_EQ(optimality_ratio({}, 1.0).binding, -1);
}

// The first side gives the limit but its rate is too small to pivot on; it is reported, and a side
// with a sound rate that is reached by then is the blocker.
TEST(KernelOptimalityRatio, ASmallPivotLimitsButDoesNotBlock) {
    const double small = 0.5 * kPivotTolerance;
    const HardSide weak = bound(0, -small, small); // reached at 1
    OptimalityRatio r = optimality_ratio(Sides{weak, bound(1, -2.0, 1.0)}, 1.0);
    EXPECT_EQ(r.binding, 0);
    EXPECT_DOUBLE_EQ(r.limit, 1.0);
    EXPECT_EQ(r.blocker, -1);
    r = optimality_ratio(Sides{weak, row(1, -0.5, 1.0, 1.0, 0.0)}, 1.0);
    EXPECT_EQ(r.binding, 0);
    EXPECT_EQ(r.blocker, 1);
    EXPECT_EQ(r.step, 0.5);
    // Relative to the norm: the same side of a direction half as long can be pivoted on.
    r = optimality_ratio(Sides{weak}, 0.5);
    EXPECT_EQ(r.blocker, 0);
    EXPECT_DOUBLE_EQ(r.step, 1.0);
}

TEST(KernelOptimalityRatio, TheLargestRateThenTheSmallestLabel) {
    // The row may be passed by its tolerance; the bounds have the larger rate.
    const Sides sides{row(2, -1.0, 1.0, 1.0, 0.1), bound(5, -15.0, 10.0), bound(4, -14.0, 10.0),
                      bound(1, -900.0, 30.0)};
    const OptimalityRatio r = optimality_ratio(sides, 30.0);
    EXPECT_EQ(r.limit, 1.4);
    EXPECT_EQ(r.blocker, 2);
    EXPECT_EQ(r.step, 1.4); // exactly to the bound
    const Sides tie{bound(5, -14.0, 10.0), bound(4, -14.0, 10.0)};
    EXPECT_EQ(optimality_ratio(tie, 10.0).blocker, 1);
}

TEST(KernelOptimalityRatio, ARowSideIsPassedByAtLeastItsExpansion) {
    // Already beyond its side: the least step, 0.25 / 2.
    OptimalityRatio r = optimality_ratio(Sides{row(0, 0.5, 2.0, 1.0, 0.25)}, 2.0);
    EXPECT_EQ(r.limit, 0.25);
    EXPECT_EQ(r.step, 0.125);
    // Never beyond the limit.
    r = optimality_ratio(Sides{row(0, 1.0, 2.0, 1.0, 0.25)}, 2.0);
    EXPECT_EQ(r.limit, 0.0);
    EXPECT_EQ(r.step, 0.0);
    // Reached later than that: the side itself.
    r = optimality_ratio(Sides{row(0, -4.0, 2.0, 1.0, 0.25)}, 2.0);
    EXPECT_EQ(r.step, 2.0);
}

// Rounding can put the quotient of the binding side above the limit it gave.
TEST(KernelOptimalityRatio, TheBindingSideIsReachedWhateverItsQuotient) {
    const Sides sides{bound(0, -1.0, 1.0)};
    const OptimalityRatio r = optimality_second_pass(sides, 1.0, std::nextafter(1.0, 0.0), 0);
    EXPECT_EQ(r.blocker, 0);
    EXPECT_EQ(r.step, 1.0); // the bound itself
}

// It gives no limit, but it stops the direction all the same. One within the noise does not.
TEST(KernelOptimalityRatio, ASideWhoseQuotientOverflowsIsStillASide) {
    const HardSide far = bound(0, -1e300, 1e-300);
    EXPECT_EQ(optimality_ratio(Sides{far}, 1e-300).binding, -1);
    EXPECT_EQ(optimality_ratio(Sides{far}, 1e-300).blocker, -1);
    EXPECT_TRUE(optimality_ratio(Sides{far}, 1e-300).stopped);
    EXPECT_FALSE(optimality_ratio(Sides{far}, 1.0).stopped);
    EXPECT_FALSE(optimality_ratio(Sides{}, 1.0).stopped);
    const OptimalityRatio r = optimality_ratio(Sides{far, bound(1, -1.0, 1e-300)}, 1e-300);
    EXPECT_EQ(r.binding, 1);
    EXPECT_EQ(r.blocker, 1);
    EXPECT_TRUE(r.stopped);
}

// One that is known to be no noise counts at any rate; it gives the limit, and with its small pivot
// it is no blocker.
TEST(KernelOptimalityRatio, ASideCanCountWhateverItsRate) {
    const Sides sides{bound(0, -1.0, 0x1p-60), bound(1, -0x1p61, 1.0)};
    const std::vector<std::uint8_t> first{1, 0};
    OptimalityRatio r = optimality_ratio(sides, 1.0);
    EXPECT_EQ(r.binding, 1);
    r = optimality_ratio(sides, 1.0, first);
    EXPECT_EQ(r.binding, 0);
    EXPECT_EQ(r.limit, 0x1p60);
    EXPECT_EQ(r.blocker, -1);
    r = optimality_ratio(Sides{sides[0]}, 1.0, std::vector<std::uint8_t>{1});
    EXPECT_TRUE(r.stopped);
    EXPECT_FALSE(optimality_ratio(Sides{sides[0]}, 1.0, std::vector<std::uint8_t>{0}).stopped);
}

// Of the sides that the step may end at, in the other order: by the label alone. The limit of the
// step and that of the pivot are the same, so a smaller label beyond either is not taken.
TEST(KernelOptimalityRatio, TheSmallestLabelCanDecide) {
    const Sides sides{bound(7, -10.0, 10.0), bound(5, -1.0, 1.0), bound(6, -3.0, 3.0),
                      bound(2, -2.0, 1.0), bound(1, -1e-11, 1e-11)};
    EXPECT_EQ(optimality_ratio(sides, 10.0).blocker, 0);
    const OptimalityRatio r = optimality_ratio(sides, 10.0, {}, SideOrder::kSmallestLabel);
    EXPECT_EQ(r.limit, 1.0);
    EXPECT_EQ(r.blocker, 1);
    EXPECT_EQ(r.step, 1.0);
}

// But not a rate that is small beside the largest one of them.
TEST(KernelOptimalityRatio, TheSmallestLabelIsNoWeakPivot) {
    Sides sides{bound(4, 0.0, 4.0), bound(3, 0.0, 0x1p-18), bound(2, 0.0, 0x1p-19),
                bound(1, 0.0, std::nextafter(0x1p-18, 0.0))};
    EXPECT_EQ(optimality_ratio(sides, 4.0, {}, SideOrder::kSmallestLabel).blocker, 1);
    sides = {bound(3, 0.0, 1e-10), bound(4, 0.0, 1.0)};
    EXPECT_EQ(optimality_ratio(sides, 4.0, {}, SideOrder::kSmallestLabel).blocker, 1);
    // The limit that holds for every pivot stands beside that one.
    const double least = kPivotTolerance * 4.0;
    sides = {bound(3, 0.0, 0.5 * least), bound(4, 0.0, 2.0 * least)};
    EXPECT_EQ(optimality_ratio(sides, 4.0, {}, SideOrder::kSmallestLabel).blocker, 1);
    // A larger rate that the step does not reach does not count.
    sides = {bound(3, 0.0, 1.0), bound(2, -1.0, 0x1p21), bound(4, 0.0, 2.0)};
    EXPECT_EQ(optimality_ratio(sides, 0x1p21, {}, SideOrder::kSmallestLabel).blocker, 0);
}

// ---- the step to one side, and whether it may have length 0 ----

TEST(KernelOptimalityRatio, TheStepToOneSide) {
    EXPECT_EQ(optimality_step_to(bound(0, -6.0, 2.0), 1.0), 3.0); // a bound knows no limit
    EXPECT_EQ(optimality_step_to(bound(0, 0.0, 2.0), 1.0), 0.0);
    EXPECT_EQ(optimality_step_to(row(4, -6.0, 2.0, 1.0, 0.5), 9.0), 3.0);
    EXPECT_EQ(optimality_step_to(row(4, 0.0, 2.0, 1.0, 0.5), 9.0), 0.25);
    EXPECT_EQ(optimality_step_to(row(4, 0.0, 2.0, 1.0, 0.5), 0.125), 0.125);
    EXPECT_EQ(optimality_step_to(row(4, 1.0, 2.0, 1.0, 0.5), 0.0), 0.0);
}

TEST(KernelOptimalityRatio, AStepMayBeZeroOnABoundOrWithinTheExpansion) {
    EXPECT_TRUE(step_may_be_zero(bound(0, 0.0, 2.0)));
    EXPECT_FALSE(step_may_be_zero(bound(0, -0x1p-1074, 2.0))); // it is not on the bound
    EXPECT_TRUE(step_may_be_zero(row(4, -0.5, 2.0, 1.0, 0.5)));
    EXPECT_TRUE(step_may_be_zero(row(4, 0.75, 2.0, 1.0, 0.5)));
    EXPECT_FALSE(step_may_be_zero(row(4, -0.75, 2.0, 1.0, 0.5)));
}

// ---- the entering column ----

struct Entering {
    Index label;
    bool sound;
    bool passed;
    bool operator==(const Entering &) const = default;
};
Entering enter(const std::vector<EnteringColumn> &columns) {
    const EnteringChoice c = entering_column(columns);
    return {c.index < 0 ? -1 : columns[static_cast<std::size_t>(c.index)].label, c.sound, c.passed};
}

TEST(KernelEnteringColumn, TheLargestEntryOfTheAllowedColumnsEnters) {
    // Factored and carried columns are compared together. A sound factored entry is no reason to
    // prefer it to a larger carried one; only an exact tie goes to the factor.
    EXPECT_EQ(enter({{3, 1e-6, false, true}, {1, -9.0, true, true}}), (Entering{1, true, false}));
    EXPECT_EQ(enter({{1, 9.0, true, true}, {3, 1e-6, false, true}, {4, -2e-6, false, true}}),
              (Entering{1, true, false}));
    // A carried entry of 1 against 4e-11 in the factor: the determinant ratio is 2.5e10, and the
    // carried column enters.
    EXPECT_EQ(enter({{3, 4e-11, false, true}, {1, 1.0, true, true}}), (Entering{1, true, false}));
    // At the limit, and just below it.
    EXPECT_EQ(enter({{3, -kPivotTolerance, false, true}, {1, kPivotTolerance, true, true}}),
              (Entering{3, true, false}));
    EXPECT_EQ(enter({{3, std::nextafter(kPivotTolerance, 0.0), false, true},
                     {1, std::nextafter(kPivotTolerance, 0.0), true, true}}),
              (Entering{3, false, false}));
}

TEST(KernelEnteringColumn, ExactTiesGoToTheFactorThenTheSmallerLabel) {
    // A tie between a carried and a factored column goes to the factor, though its label is larger.
    EXPECT_EQ(enter({{5, 2.0, true, true}, {4, -2.0, false, true}}), (Entering{4, true, false}));
    // A tie between factored columns goes to the smaller label.
    EXPECT_EQ(enter({{5, 2.0, false, true}, {4, -2.0, false, true}, {6, 2.0, false, true}}),
              (Entering{4, true, false}));
    // A tie between carried columns goes to the smaller label.
    EXPECT_EQ(enter({{6, 2.0, true, true}, {5, -2.0, true, true}}), (Entering{5, true, false}));
}

TEST(KernelEnteringColumn, TheEntryIsThatOfTheChosenColumn) {
    const auto entry = [](const std::vector<EnteringColumn> &c) {
        return entering_column(c).entry;
    };
    EXPECT_EQ(entry({{3, -1e-6, false, true}, {1, -9.0, true, true}}), -9.0);
    EXPECT_EQ(entry({{1, 1e-12, true, true}, {3, -2e-12, false, true}}), -2e-12);
    EXPECT_EQ(entry({{1, 1.0, true, false}}), 0.0);
}

TEST(KernelEnteringColumn, WithoutASoundEntryTheLargestEnters) {
    EXPECT_EQ(enter({{1, 1e-12, true, true}}), (Entering{1, false, false}));
    EXPECT_EQ(enter({{1, 2e-12, true, true}, {3, 1e-12, false, true}}),
              (Entering{1, false, false}));
    EXPECT_EQ(enter({{1, 1e-12, true, true}, {3, -1e-12, false, true}}),
              (Entering{3, false, false})); // a tie goes to the factor
    // An allowed entry of 0 is no choice, also when it is the only allowed one.
    EXPECT_EQ(enter({{1, 0.0, true, true}}), (Entering{-1, false, false}));
}

TEST(KernelEnteringColumn, ABarredColumnDoesNotEnter) {
    EXPECT_EQ(enter({{3, 5.0, false, false}, {4, 1.0, false, true}}), (Entering{4, true, true}));
    EXPECT_EQ(enter({{3, 0.5, false, false}, {4, 1.0, false, true}}), (Entering{4, true, false}));
    // A barred column with a larger entry than the chosen one sets passed, whether the chosen one
    // is carried or factored.
    EXPECT_EQ(enter({{3, 5.0, false, false}, {1, 1.0, true, true}}), (Entering{1, true, true}));
    EXPECT_EQ(enter({{3, 5.0, false, false}, {1, 1e-12, true, true}}), (Entering{1, false, true}));
    EXPECT_EQ(enter({{1, -2.0, true, false}, {3, 1.0, false, true}}), (Entering{3, true, true}));
    EXPECT_EQ(enter({{3, 5.0, false, false}, {1, 0.0, true, true}}), (Entering{-1, false, false}));
    EXPECT_EQ(enter({{1, 1.0, true, false}}), (Entering{-1, false, false}));
    EXPECT_EQ(enter({{1, 0.0, true, false}}), (Entering{-1, false, false}));
    EXPECT_EQ(enter({}), (Entering{-1, false, false}));
}

} // namespace

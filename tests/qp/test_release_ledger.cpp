// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// Solves that would go round in a circle: a label is released, gains nothing and is released again
// in the same place. Every circle was worked out by hand and seen in the kernel without the rule
// that ends it.

#include <cstddef>
#include <limits>
#include <utility>
#include <vector>

#include <gtest/gtest.h>

#include <hven/detail/qp/kernel/optimality_phase.h>
#include <hven/detail/qp/kernel/release_ledger.h>

#include "qp/support/degenerate_circles.h"
#include "qp/support/kernel_test_support.h"

namespace {

using namespace hven::detail::kernel;
using hven::kernel_test::accepts;
using hven::kernel_test::CircleOfPhaseOne;
using hven::kernel_test::CircleWithoutAWayOn;
using hven::kernel_test::DegenerateCircle;
using hven::kernel_test::kInf;
using hven::kernel_test::Qp;
namespace hc = hven::detail::cert;
using Point = std::vector<double>;

constexpr Qp::Sides kFree{-kInf, kInf};
constexpr Qp::Sides kUnit{0.0, 1.0};
constexpr double kEps = 1e-9; // both tolerances of the caller

// x0^2 / 2 + 3 x0 x1 + 5 x1^2 over the first two of n variables: with x0 at its minimizer the
// curvature along x1 is 10 - 9.
struct CoupledPair {
    explicit CoupledPair(int n) : outer(static_cast<std::size_t>(n) + 1, 4) {
        outer[0] = 0;
        outer[1] = 2;
    }
    [[nodiscard]] hc::SymCsrView view() const {
        return {static_cast<hc::Index>(outer.size()) - 1, outer.data(), inner.data(),
                values.data()};
    }
    std::vector<hc::Index> outer;
    std::vector<hc::Index> inner{0, 1, 0, 1};
    Point values{1.0, 3.0, 3.0, 10.0};
};

// From 0. With `basic`: these labels are basic, `superbasic` are so, every other one is at its
// lower side.
KernelResult solve(const Qp &q, const hc::SymCsrView &h, const KernelOptions &options = {},
                   const std::vector<Index> &basic = {},
                   const std::vector<Index> &superbasic = {}) {
    KernelInput in = q.input();
    in.hessian = h;
    in.optimality_tolerance = kEps;
    in.feasibility_tolerance = kEps;
    KernelStart start;
    if (!basic.empty()) {
        start.kind = StartKind::kWarm;
        const std::size_t labels = q.lower.size() + q.row_lower.size();
        start.labels.state.assign(labels, LabelState::kNonbasic);
        start.labels.side.assign(labels, NonbasicSide::kLower);
        for (const Index l : basic) {
            start.labels.state[static_cast<std::size_t>(l)] = LabelState::kBasic;
        }
        for (const Index l : superbasic) {
            start.labels.state[static_cast<std::size_t>(l)] = LabelState::kSuperbasic;
        }
    }
    const KernelResult r = minimize(in, start, options);
    EXPECT_TRUE(accepts(in, r.x));
    EXPECT_EQ(r.optimality.releases_unpaid, 0);
    return r;
}

void expect_optimal(const KernelResult &r, const Point &x, double error) {
    EXPECT_EQ(r.status, KernelStatus::kOptimal) << to_string(r.reason);
    ASSERT_EQ(r.x.size(), x.size());
    for (std::size_t k = 0; k < x.size(); ++k) {
        EXPECT_NEAR(r.x[k], x[k], error) << k;
    }
}

// The limit of a multiplier is kEps. That of the free x0 is -0.9 kEps, so x0 makes no step, and
// that of x1, -1.5 kEps, is beyond the limit. But where x0 is at its minimizer, 0.9 kEps, the
// multiplier of x1 is -1.5 kEps + 3 * 0.9 kEps > 0. So the direction of x1 conjugate to x0 leads
// uphill off its bound. The turned one would end there, and x1 would be released again, for ever.
TEST(TurnedRelease, IsTakenBackAndTheNewtonStepIsMade) {
    Qp q{{}, {}, {kFree, kUnit}};
    q.cost = {-0.9 * kEps, -1.5 * kEps};
    const KernelResult r = solve(q, CoupledPair(2).view());
    expect_optimal(r, {0.9 * kEps, 0.0}, 1e-22);
    EXPECT_EQ(r.optimality.releases_turned, 1);
    EXPECT_EQ(r.optimality.turned_run_max, 1);
    EXPECT_EQ(r.optimality.releases_undone, 1);
    EXPECT_EQ(r.reduced.newton_directions, 1);
    EXPECT_EQ(r.counters.zero_steps, 0);
}

// The coupling decides: with 1.1 in place of 3 the multiplier of x1 changes its sign only if both
// are near the limit, here -1.05 kEps + 1.1 * 0.99 kEps.
TEST(TurnedRelease, IsTakenBackWhereTheSignJustChanges) {
    Qp q{{}, {}, {kFree, kUnit}};
    q.cost = {-0.99 * kEps, -1.05 * kEps};
    CoupledPair h(2);
    h.values = {1.0, 1.1, 1.1, 2.21};
    const KernelResult r = solve(q, h.view());
    expect_optimal(r, {0.99 * kEps, 0.0}, 1e-22);
    EXPECT_EQ(r.optimality.releases_turned, 1);
}

// The pair larger: x0 and x1 have entries of 1e9 in the gradient, so that the limit of both is 1.
// v = x0 and w = x1 are basic, and 1e9 (x0 - v) and 1e9 (x1 - w) change nothing.
// x1 is free with a row in the place of its bounds: a step to the row is never of length 0, because
// its tolerance expands. For that x1 ends a little outside its side, and x0 follows.
TEST(TurnedRelease, IsTakenBackAtARow) {
    Qp q{{{1.0, 0.0, -1.0, 0.0}, {0.0, 1.0, 0.0, -1.0}, {0.0, 1.0, 0.0, 0.0}},
         {{0.0, 0.0}, {0.0, 0.0}, kUnit},
         {kFree, kFree, kFree, kFree}};
    q.cost = {1e9 - 0.875, 1e9 - 1.5, -1e9, -1e9};
    const KernelResult r = solve(q, CoupledPair(4).view(), {}, {1, 2, 3}, {0});
    expect_optimal(r, {0.875, 0.0, 0.875, 0.0}, 4.0 * kEps); // x0 moves by 3 for 1 of x1
    EXPECT_EQ(r.optimality.releases_turned, 1);
}

// And with another variable to release, of a smaller multiplier.
TEST(TurnedRelease, IsTakenBackBesideAnotherLabel) {
    Qp q{{{1.0, 0.0, -1.0, 0.0, 0.0}, {0.0, 1.0, 0.0, -1.0, 0.0}},
         {{0.0, 0.0}, {0.0, 0.0}},
         {kFree, kUnit, kFree, kFree, kUnit}};
    q.cost = {1e9 - 0.875, 1e9 - 1.5, -1e9, -1e9, -0.5};
    const KernelResult r = solve(q, CoupledPair(5).view(), {}, {2, 3}, {0});
    expect_optimal(r, {0.875, 0.0, 0.875, 0.0, 1.0}, 1e-15);
    EXPECT_EQ(r.optimality.releases_turned, 1);
}

// Here x0 may go to 0.4 kEps only, and ends the Newton step there; x2 has made 4/9 of its own. The
// multipliers left are -5 of x0, -3 of x1 and -25/9 of x2 in tenths of kEps, all within the limit.
// The step was asked for once, so x2 makes no other one.
TEST(TurnedRelease, AsksForOneNewtonStepOnly) {
    Qp q{{}, {}, {{-1.0, 0.4 * kEps}, kUnit, kFree}};
    q.cost = {-0.9 * kEps, -1.5 * kEps, -0.5 * kEps};
    KernelInput in = q.input();
    const std::vector<hc::Index> outer{0, 2, 4, 5};
    const std::vector<hc::Index> inner{0, 1, 0, 1, 2};
    const Point values{1.0, 3.0, 3.0, 10.0, 1.0};
    in.hessian = {3, outer.data(), inner.data(), values.data()};
    in.optimality_tolerance = kEps;
    in.feasibility_tolerance = kEps;
    KernelStart start;
    start.kind = StartKind::kWarm;
    start.labels.state = {LabelState::kSuperbasic, LabelState::kNonbasic, LabelState::kSuperbasic};
    start.labels.side.assign(3, NonbasicSide::kLower);
    in.convex_declared = true; // the sides of x0 and x1 are weakly active, which proves nothing
    const KernelResult r = minimize(in, start, {});
    expect_optimal(r, {0.4 * kEps, 0.0, 2.0 / 9.0 * kEps}, 1e-22);
    EXPECT_EQ(r.optimality.releases_turned, 1);
    EXPECT_EQ(r.reduced.newton_directions, 1);
}

// min -x0 with x0 - x1 + x2 = 0 from 0, x2 basic: x2 is on its bound and stops x0 at once, which
// takes its place in the basis. Then x1 lets both go to 1. A step of length 0, and no direction
// turned.
TEST(TurnedRelease, AStepOfLengthZeroIsNone) {
    Qp q{{{1.0, -1.0, 1.0}}, {{0.0, 0.0}}, {kUnit, kUnit, kUnit}};
    q.cost = {-1.0, 0.0, 0.0};
    const KernelResult r = solve(q, {}, {}, {2});
    EXPECT_EQ(r.status, KernelStatus::kOptimal);
    EXPECT_EQ(r.x, (Point{1.0, 1.0, 0.0}));
    EXPECT_EQ(r.counters.zero_steps, 1);
    EXPECT_EQ(r.optimality.releases_turned, 0);
    EXPECT_EQ(r.optimality.turned_run_max, 0);
}

TEST(TurnedRun, IsOfOneLabelAndWithoutAnotherReleaseInBetween) {
    TurnedRun run;
    run.released(3);
    EXPECT_EQ(run.turned(3), 1);
    run.released(3);
    EXPECT_EQ(run.turned(3), 2);
    run.released(4); // another label
    EXPECT_EQ(run.turned(4), 1);
    run.released(4); // it leaves its side
    run.released(4);
    EXPECT_EQ(run.turned(4), 1);
    run.released(4);
    EXPECT_EQ(run.turned(4), 2);
}

// ---- the ledger alone --------------------------------------------------------------------------

using Role = PlaceKey::Role;

PlaceKey key(const std::vector<std::pair<Index, Role>> &pairs) {
    PlaceKey k;
    for (const auto &[label, role] : pairs) {
        k.add(label, role);
    }
    return k;
}

// It is formed from the labels as they stand, so the way that led there does not matter; nor does
// the order in which they are added.
TEST(ReleaseLedger, TheKeyIsThatOfTheSet) {
    const PlaceKey a = key({{0, Role::kAtLower}, {3, Role::kAtUpper}, {7, Role::kHeld}});
    EXPECT_EQ(a, key({{7, Role::kHeld}, {0, Role::kAtLower}, {3, Role::kAtUpper}}));
    EXPECT_NE(a, key({{0, Role::kAtLower}, {3, Role::kAtUpper}}));
    EXPECT_NE(a, key({{0, Role::kAtLower}, {3, Role::kAtUpper}, {7, Role::kFree}}));
    EXPECT_NE(a, key({{0, Role::kAtUpper}, {3, Role::kAtLower}, {7, Role::kHeld}}));
    EXPECT_NE(a, key({{0, Role::kAtLower}, {3, Role::kAtUpper}, {8, Role::kHeld}}));
    EXPECT_NE(key({}), key({{0, Role::kAtLower}}));
}

TEST(ReleaseLedger, RefusesTheSameLineUnlessTheValueIsLower) {
    const PlaceKey here = key({{1, Role::kAtLower}});
    const PlaceKey there = key({{1, Role::kAtUpper}});
    ReleaseLedger ledger;
    ledger.begin_stretch();
    EXPECT_FALSE(ledger.knows(here));
    EXPECT_FALSE(ledger.refuses(here, 1, {2.0, 3.0}, 1));
    EXPECT_TRUE(ledger.write(here, 1, {2.0, 3.0}, 1));
    EXPECT_TRUE(ledger.knows(here));
    EXPECT_FALSE(ledger.knows(there));
    EXPECT_TRUE(ledger.refuses(here, 1, {2.0, 3.0}, 2));
    EXPECT_FALSE(ledger.refuses(here, 0, {2.0, 3.0}, 2));
    EXPECT_FALSE(ledger.refuses(there, 1, {2.0, 3.0}, 2));
    // By the ends: only an enclosure that lies wholly below.
    EXPECT_FALSE(ledger.refuses(here, 1, {0.0, 1.9}, 2));
    EXPECT_TRUE(ledger.refuses(here, 1, {0.0, 2.0}, 2));
    EXPECT_TRUE(ledger.refuses(here, 1, {0.0, 2.5}, 2));
    EXPECT_TRUE(ledger.refuses(here, 1, {-kInf, kInf}, 2));
    const double nan = std::numeric_limits<double>::quiet_NaN();
    EXPECT_TRUE(ledger.refuses(here, 1, {nan, nan}, 2));
    // By the steps, in the same stretch alone.
    ledger.count_step();
    EXPECT_FALSE(ledger.refuses(here, 1, {2.0, 3.0}, 2));
    ledger.begin_stretch();
    EXPECT_TRUE(ledger.refuses(here, 1, {2.0, 3.0}, 2));
    ledger.count_step();
    ledger.count_step();
    EXPECT_TRUE(ledger.refuses(here, 1, {2.0, 3.0}, 2));
    EXPECT_FALSE(ledger.refuses(here, 1, {0.0, 1.0}, 2));
    EXPECT_EQ(ledger.counters().stretches, 2);
    EXPECT_EQ(ledger.counters().steps, 3);
}

// Of an end that is not known nothing is ever below.
TEST(ReleaseLedger, NothingIsLowerThanAnUnknownValue) {
    const PlaceKey here = key({{1, Role::kAtLower}});
    ReleaseLedger ledger;
    EXPECT_TRUE(ledger.write(here, 1, {-kInf, kInf}, 1));
    EXPECT_TRUE(ledger.refuses(here, 1, {-1e300, -1e300}, 2));
}

// The choice can be repeated in one iteration, at a higher value. The first line stands.
TEST(ReleaseLedger, ALineStandsWithinItsIteration) {
    const PlaceKey here = key({{1, Role::kAtLower}});
    ReleaseLedger ledger;
    EXPECT_TRUE(ledger.write(here, 1, {2.0, 2.0}, 1));
    EXPECT_FALSE(ledger.refuses(here, 1, {5.0, 5.0}, 1));
    EXPECT_TRUE(ledger.write(here, 1, {5.0, 5.0}, 1));
    EXPECT_TRUE(ledger.refuses(here, 1, {3.0, 3.0}, 2));
    EXPECT_FALSE(ledger.refuses(here, 1, {1.0, 1.0}, 2));
    // In a later one it is written anew.
    EXPECT_TRUE(ledger.write(here, 1, {1.0, 1.0}, 2));
    EXPECT_TRUE(ledger.refuses(here, 1, {1.5, 1.5}, 3));
    EXPECT_EQ(ledger.lines(), 1U);
}

// After a reset the line lets the release pass once, at whatever value, and no more after that.
TEST(ReleaseLedger, AResetGivesALineOneRepeat) {
    const PlaceKey here = key({{1, Role::kAtLower}});
    ReleaseLedger ledger;
    ledger.count_reset(); // before the line: it says nothing about it
    EXPECT_TRUE(ledger.write(here, 1, {2.0, 2.0}, 1));
    EXPECT_TRUE(ledger.refuses(here, 1, {2.0, 2.0}, 2));
    ledger.count_reset();
    EXPECT_FALSE(ledger.refuses(here, 1, {5.0, 5.0}, 3));
    EXPECT_FALSE(ledger.refuses(here, 1, {5.0, 5.0}, 3)); // to ask does not use it up
    EXPECT_EQ(ledger.counters().repeats, 0);
    EXPECT_TRUE(ledger.write(here, 1, {5.0, 5.0}, 3));
    EXPECT_EQ(ledger.counters().repeats, 1);
    EXPECT_FALSE(ledger.refuses(here, 1, {5.0, 5.0}, 3)); // chosen again in the same iteration
    EXPECT_TRUE(ledger.write(here, 1, {5.0, 5.0}, 3));
    EXPECT_EQ(ledger.counters().repeats, 1);
    // The recorded value is the old one.
    EXPECT_TRUE(ledger.refuses(here, 1, {3.0, 3.0}, 4));
    EXPECT_FALSE(ledger.refuses(here, 1, {1.0, 1.0}, 4));
    ledger.count_reset();
    EXPECT_TRUE(ledger.refuses(here, 1, {5.0, 5.0}, 5));
    EXPECT_EQ(ledger.lines(), 1U);
}

// A caller has to ask first. If it does not, the release stands, the line stays, and it is counted.
TEST(ReleaseLedger, AReleaseThatItRefusesIsCounted) {
    const PlaceKey here = key({{1, Role::kAtLower}});
    ReleaseLedger ledger;
    EXPECT_TRUE(ledger.write(here, 1, {2.0, 2.0}, 1));
    ledger.count_reset();
    EXPECT_TRUE(ledger.write(here, 1, {2.0, 2.0}, 2));
    EXPECT_TRUE(ledger.write(here, 1, {1.0, 1.0}, 3));
    EXPECT_EQ(ledger.counters().unpaid, 0);
    ASSERT_TRUE(ledger.refuses(here, 1, {4.0, 4.0}, 4));
    EXPECT_TRUE(ledger.write(here, 1, {4.0, 4.0}, 4));
    EXPECT_EQ(ledger.counters().unpaid, 1);
    EXPECT_EQ(ledger.counters().repeats, 1);
    EXPECT_TRUE(ledger.refuses(here, 1, {3.0, 3.0}, 5));
}

// Only the lines that have not been used since count.
TEST(ReleaseLedger, ARefusalAfterAReturnIsCounted) {
    const PlaceKey here = key({{1, Role::kAtLower}});
    ReleaseLedger ledger;
    EXPECT_TRUE(ledger.write(here, 1, {2.0, 2.0}, 1));
    EXPECT_TRUE(ledger.refuses(here, 1, {2.0, 2.0}, 2));
    EXPECT_EQ(ledger.counters().refused_after_return, 0);
    ledger.count_reset();
    ledger.note_return(4);
    EXPECT_FALSE(ledger.refuses(here, 1, {2.0, 2.0}, 5));
    EXPECT_TRUE(ledger.write(here, 1, {2.0, 2.0}, 5)); // the repeat
    EXPECT_TRUE(ledger.refuses(here, 1, {2.0, 2.0}, 6));
    EXPECT_EQ(ledger.counters().refused_after_return, 0);
    ledger.count_reset();
    ledger.note_return(7);
    EXPECT_TRUE(ledger.refuses(here, 1, {2.0, 2.0}, 8));
    EXPECT_EQ(ledger.counters().refused_after_return, 1);
}

// The same choice again in the iteration in which the line was written: it is no repeat.
TEST(ReleaseLedger, ALineWrittenTwiceInAnIterationKeepsItsRepeat) {
    const PlaceKey here = key({{1, Role::kAtLower}});
    ReleaseLedger ledger;
    EXPECT_TRUE(ledger.write(here, 1, {2.0, 2.0}, 1));
    ledger.count_reset();
    EXPECT_TRUE(ledger.write(here, 1, {2.0, 2.0}, 1));
    EXPECT_EQ(ledger.counters().repeats, 0);
    EXPECT_FALSE(ledger.refuses(here, 1, {2.0, 2.0}, 2));
}

TEST(ReleaseLedger, ALowerValueGivesTheLineANewRepeat) {
    const PlaceKey here = key({{1, Role::kAtLower}});
    ReleaseLedger ledger;
    EXPECT_TRUE(ledger.write(here, 1, {2.0, 2.0}, 1));
    ledger.count_reset();
    EXPECT_TRUE(ledger.write(here, 1, {2.0, 2.0}, 2));
    EXPECT_FALSE(ledger.refuses(here, 1, {1.0, 1.0}, 3));
    EXPECT_TRUE(ledger.write(here, 1, {1.0, 1.0}, 3));
    EXPECT_TRUE(ledger.refuses(here, 1, {1.5, 1.5}, 4)); // the new line is younger than the reset
    ledger.count_reset();
    EXPECT_FALSE(ledger.refuses(here, 1, {1.5, 1.5}, 5));
    EXPECT_TRUE(ledger.write(here, 1, {1.5, 1.5}, 5));
    EXPECT_TRUE(ledger.refuses(here, 1, {1.5, 1.5}, 6));
    EXPECT_EQ(ledger.counters().repeats, 2);
}

TEST(ReleaseLedger, AFullOneRefusesNothing) {
    ReleaseLedger ledger(3);
    for (Index l = 0; l < 3; ++l) {
        EXPECT_FALSE(ledger.full());
        EXPECT_TRUE(ledger.write(key({{l, Role::kAtLower}}), l, {0.0, 0.0}, l));
    }
    EXPECT_TRUE(ledger.full());
    EXPECT_TRUE(ledger.knows(key({{0, Role::kAtLower}})));
    EXPECT_FALSE(ledger.refuses(key({{0, Role::kAtLower}}), 0, {0.0, 0.0}, 9));
    EXPECT_FALSE(ledger.write(key({{5, Role::kAtLower}}), 5, {0.0, 0.0}, 9));
    EXPECT_FALSE(ledger.knows(key({{5, Role::kAtLower}})));
    EXPECT_FALSE(ledger.write(key({{0, Role::kAtLower}}), 0, {0.0, 0.0}, 9));
    EXPECT_EQ(ledger.counters().lines_max, 3);
}

TEST(ReleaseLedger, AnEmptiedOneRefusesNothing) {
    const PlaceKey here = key({{1, Role::kAtLower}});
    ReleaseLedger ledger(1);
    EXPECT_TRUE(ledger.write(here, 1, {0.0, 0.0}, 1));
    EXPECT_TRUE(ledger.full());
    ledger.clear();
    EXPECT_FALSE(ledger.full());
    EXPECT_FALSE(ledger.knows(here));
    EXPECT_TRUE(ledger.write(here, 1, {0.0, 0.0}, 2));
    EXPECT_EQ(ledger.lines(), 1U);
}

// Places share slots, and the table is doubled several times. A line of another place refuses
// nothing, and no line is lost.
TEST(ReleaseLedger, FindsEveryLineAmongThoseOfOtherPlaces) {
    constexpr Index kPlaces = 700;
    ReleaseLedger ledger;
    const auto place = [](Index k) { return key({{k, Role::kAtLower}, {2 * k + 1, Role::kHeld}}); };
    for (Index k = 0; k < kPlaces; ++k) {
        EXPECT_FALSE(ledger.knows(place(k)));
        for (Index l = 0; l < 3; ++l) {
            EXPECT_TRUE(ledger.write(place(k), l, {0.0, 0.0}, 1));
        }
    }
    for (Index k = 0; k < kPlaces; ++k) {
        for (Index l = 0; l < 3; ++l) {
            EXPECT_TRUE(ledger.refuses(place(k), l, {0.0, 0.0}, 2));
        }
        EXPECT_FALSE(ledger.refuses(place(k), 3, {0.0, 0.0}, 2));
    }
    EXPECT_EQ(ledger.lines(), static_cast<std::size_t>(3 * kPlaces));
    EXPECT_GT(ledger.counters().other_places, 0);
    EXPECT_GT(ledger.counters().comparisons, ledger.counters().other_places);
}

// ---- the key in a solve ------------------------------------------------------------------------

// x0 goes to 1, x1 goes to 1, and then x0 comes back to 1/2: it is released at its lower and at its
// upper side, in two places.
TEST(ReleaseLedger, TheSideBelongsToThePlace) {
    Qp q{{}, {}, {kUnit, kUnit}};
    q.cost = {-3.0, -2.9};
    const std::vector<hc::Index> outer{0, 2, 4};
    const std::vector<hc::Index> inner{0, 1, 0, 1};
    const Point values{1.0, 2.5, 2.5, 0.25};
    const KernelResult r = solve(q, {2, outer.data(), inner.data(), values.data()});
    expect_optimal(r, {0.5, 1.0}, 1e-15);
    EXPECT_EQ(r.optimality.released, 3);
    EXPECT_EQ(r.optimality.ledger_lines, 3);
    EXPECT_EQ(r.optimality.ledger_comparisons, 0);
    EXPECT_EQ(r.optimality.ledger_steps, 3);
    EXPECT_EQ(r.optimality.ledger_stretches, 1);
}

// There is room for x0 and x1, so x2 and x3 are held. x2 moves and takes x0 and x1 to their upper
// bounds; that makes room for it and for x3. x3 and x4 are then released with the same working
// sides, x4 with no label held any more.
TEST(ReleaseLedger, TheHeldLabelsBelongToThePlace) {
    Qp q{{}, {}, {{-1.0, 0.8}, {-1.0, 0.8}, kFree, kFree, {0.0, 0.5}}};
    q.cost = {0.0, 0.0, -12.0, -3.0, -1.0};
    const std::vector<hc::Index> outer{0, 2, 4, 7, 8, 9};
    const std::vector<hc::Index> inner{0, 2, 1, 2, 0, 1, 2, 3, 4};
    const Point values{10.0, -8.0, 10.0, -4.0, -8.0, -4.0, 9.0, 1.0, 1.0};
    KernelInput in = q.input();
    in.hessian = {5, outer.data(), inner.data(), values.data()};
    KernelStart start;
    start.kind = StartKind::kWarm;
    start.labels.state.assign(5, LabelState::kSuperbasic);
    start.labels.state[4] = LabelState::kNonbasic;
    start.labels.side.assign(5, NonbasicSide::kLower);
    KernelOptions options;
    options.superbasic_limit = 2;
    std::vector<Index> released;
    options.trace = [&](const TraceEvent &e) {
        if (e.kind == TraceKind::kEnter) {
            released.push_back(e.label);
        }
    };
    const KernelResult r = minimize(in, start, options);
    expect_optimal(r, {0.8, 0.8, 2.4, 3.0, 0.5}, 1e-14);
    EXPECT_EQ(released, (std::vector<Index>{2, 3, 4}));
    EXPECT_EQ(r.optimality.released_held, 2);
    EXPECT_EQ(r.optimality.ledger_lines, 3);
    EXPECT_EQ(r.optimality.ledger_comparisons, 0);
}

// ---- a reset in between ------------------------------------------------------------------------

// Number 6030 of the random problems near the limits (support/kernel_random_problems.h) with the
// cost of tool kernel_dump. The slack of row 2 is released and the step ends at row 0. The reset
// before the end moves x, the end point fails, and phase 1 exchanges the two slacks back. Then the
// same slack is to be released with the same working sides, at an objective that is not lower. Now
// the reset passes, and x is optimal.
TEST(ReleaseLedger, Problem6030IsReleasedOnceMoreAfterTheReset) {
    Qp q{{{0.0, -0x1.0c6f7a0b5ed8dp-21, 0.0},
          {0x1.421f5f40d8376p-22, -0x1.421f5f40d8376p-23, 0x1.3ca8cb153a753p-37},
          {0x1.cccccccccccccp-1, 0.0, 0.0},
          {0x1.3ca8cb153a753p-37, -0x1.3333333333333p-1, 0x1.a636641c4df19p-39}},
         {{-0x1.421f5f40d8375p-23, -0x1.42a575785008dp-23},
          {0x1.e38e1ecb65b3cp-23, 0x1.e38e1ecb65b3cp-23},
          {0x1.92ce7f934e5f9p-1, kInf},
          {-kInf, -0x1.713d49eb1bfc2p-3}},
         {kUnit, kUnit, {0.0, 1024.0}}};
    q.cost = {-2.0, -1.0, 2.0};
    KernelStart start;
    start.x = {0x1.bf901bf901bf9p-1, 0x1.33b3133b3133bp-2, 0x1.bc90dbc90dbc9p+9};
    start.kind = StartKind::kSeeded;
    constexpr auto kFreed = LabelState::kSuperbasic;
    constexpr auto kOff = LabelState::kNonbasic;
    constexpr auto kLow = NonbasicSide::kLower;
    constexpr auto kUp = NonbasicSide::kUpper;
    start.labels.state = {kFreed, kFreed, kOff, kFreed, kOff, kOff, kOff};
    start.labels.side = {kUp, kLow, kLow, kUp, kUp, kUp, kUp};
    const KernelResult r = minimize(q.input(), start, {});
    EXPECT_EQ(r.status, KernelStatus::kOptimal) << to_string(r.reason);
    EXPECT_EQ(r.optimality.releases_repeated, 1);
    EXPECT_EQ(r.optimality.reentries, 1);
    EXPECT_EQ(r.reduced.stops_passed_over, 0);
}

// ---- degenerate circles ------------------------------------------------------------------------

TEST(DegenerateCircle, EndsAtTheFirstLabelOfTheSecondLap) {
    const DegenerateCircle c;
    const KernelResult r = c.solve();
    expect_optimal(r, {0.5, 0.0, 0.5, 0.0, 0.5, 0.0}, 1e-14);
    EXPECT_GE(r.counters.zero_steps, 6);
    EXPECT_GE(r.optimality.releases_refused, 1);
    EXPECT_EQ(r.optimality.releases_turned, 0);
    EXPECT_EQ(r.optimality.releases_unrecorded, 0);
    // The first sequence of steps ends in the circle. That reset moves nothing and gives no repeat.
    EXPECT_GE(r.counters.resets_a, 1);
    EXPECT_EQ(r.optimality.releases_repeated, 0);
    EXPECT_EQ(r.optimality.ledger_lines, r.optimality.released);
    EXPECT_EQ(r.reduced.stops_passed_over, 0);
}

// Every label that could be released has been released in this place. With an empty ledger the
// smallest labels lead on.
TEST(DegenerateCircle, WhereEveryLabelIsPassedOverASecondLedgerIsBegun) {
    for (const std::vector<Index> &basic : CircleWithoutAWayOn::kStarts) {
        const KernelResult r = CircleWithoutAWayOn(basic).solve();
        expect_optimal(r, {0.04, 0.0, 1.0, 0.0, 0.03, 0.0, 0.0}, 1e-14);
        // Its resets move nothing: they give no repeat, and only the second ledger leads on.
        EXPECT_GE(r.counters.resets_a, 1);
        EXPECT_EQ(r.optimality.releases_repeated, 0);
        EXPECT_EQ(r.optimality.second_ledgers, 1);
        EXPECT_GE(r.optimality.releases_refused, 1);
        EXPECT_GE(r.optimality.ledger_lines, 6);
        EXPECT_EQ(r.reduced.stops_passed_over, 0);
    }
}

// ---- phase 1 -----------------------------------------------------------------------------------

TEST(CircleOfPhaseOne, EndsAtTheFirstLabelOfTheSecondLap) {
    const CircleOfPhaseOne p(-1.0);
    const KernelResult r = p.solve();
    EXPECT_EQ(r.status, KernelStatus::kFeasible) << to_string(r.reason);
    EXPECT_TRUE(accepts(p.q.input(), r.x));
    EXPECT_GE(r.phase1_ledger.refused, 1);
    EXPECT_GE(r.phase1_ledger.lines, 6);
    EXPECT_EQ(r.phase1_ledger.repeated, 0);
    EXPECT_EQ(r.phase1_ledger.unrecorded, 0);
    EXPECT_EQ(r.optimality.second_ledgers, 0);
}

// A label that is passed over proves nothing: the verdict rests on the certificate.
TEST(CircleOfPhaseOne, WithoutAPointEndsWithTheProof) {
    const KernelResult r = CircleOfPhaseOne(-4.0).solve();
    EXPECT_EQ(r.status, KernelStatus::kInfeasible);
    EXPECT_EQ(r.reason, KernelReason::kFarkasCertificate) << to_string(r.reason);
    EXPECT_GE(r.phase1_ledger.refused, 1);
}

} // namespace

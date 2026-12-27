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

// From 0. H is positive definite where there is one, and is declared so: the multipliers that are
// left at an end here are within their limits and prove nothing. With `basic`: these labels are
// basic, `superbasic` are so, every other one is at its lower side.
KernelResult solve(const Qp &q, const hc::SymCsrView &h, const KernelOptions &options = {},
                   const std::vector<Index> &basic = {},
                   const std::vector<Index> &superbasic = {}) {
    KernelInput in = q.input();
    in.hessian = h;
    in.optimality_tolerance = kEps;
    in.feasibility_tolerance = kEps;
    in.convex_declared = true;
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

// The storage of one that had many lines, all in use, or few. The next one finds no line in it, and
// its table has the same slots as that of a new one: it compares as often.
TEST(ReleaseLedger, NothingButStorageGoesToTheNextOne) {
    const auto place = [](Index k) { return key({{k, Role::kAtLower}, {2 * k + 1, Role::kHeld}}); };
    ReleaseLedger keeper;
    for (const Index places : {Index{5}, Index{900}, Index{40}, Index{3000}, Index{1}, Index{40}}) {
        SCOPED_TRACE(places);
        ReleaseLedger alone;
        ReleaseLedger next;
        next.exchange_storage(keeper);
        EXPECT_EQ(next.lines(), 0U);
        for (ReleaseLedger *l : {&alone, &next}) {
            l->begin_stretch();
            for (Index k = 0; k < places; ++k) {
                EXPECT_FALSE(l->knows(place(k)));
                EXPECT_FALSE(l->refuses(place(k), k, {0.0, 0.0}, 1));
                EXPECT_TRUE(l->write(place(k), k, {0.0, 0.0}, 1));
                EXPECT_TRUE(l->refuses(place(k), k, {0.0, 0.0}, 2));
            }
        }
        EXPECT_EQ(alone.lines(), next.lines());
        EXPECT_EQ(alone.counters().comparisons, next.counters().comparisons);
        EXPECT_EQ(alone.counters().other_places, next.counters().other_places);
        EXPECT_EQ(alone.counters().lines_max, next.counters().lines_max);
        next.exchange_storage(keeper);
        EXPECT_EQ(next.lines(), 0U);
        EXPECT_EQ(keeper.lines(), 0U);
    }
}

// ---- milestones ---------------------------------------------------------------------------------

// One release and what a phase does for it: whether it is read, and whether the ledger refuses it.
// A label that is refused is not released.
struct Reader {
    explicit Reader(std::int64_t free, std::size_t most = ReleaseLedger::kMostLines)
        : ledger(most, free) {
        ledger.begin_stretch();
    }
    // The index of the release is its iteration.
    bool release(Index label, const hc::ObjectiveRange &value) {
        ++iteration;
        if (!ledger.reads()) {
            ledger.pass();
            return true;
        }
        const PlaceKey place = key({{label, Role::kAtLower}});
        ledger.look(value);
        if (ledger.refuses(place, label, value, iteration)) {
            return false;
        }
        (void)ledger.write(place, label, value, iteration);
        return true;
    }
    void real_step() {
        ledger.count_step();
        ledger.note_real_step();
    }
    void reset() {
        ledger.begin_stretch();
        ledger.count_reset();
    }
    [[nodiscard]] const LedgerCounters &counters() const { return ledger.counters(); }
    ReleaseLedger ledger;
    Index iteration = 0;
};

// The first release is a milestone. After it N are not read, and the next one is the next milestone
// if a real step was made and the value is lower, by its ends or by the step in the same stretch.
TEST(Milestone, ComesWhereTheValueIsLowerAfterARealStep) {
    const double inf = kInf;
    struct Case {
        const char *what;
        hc::ObjectiveRange value;
        bool real;
        bool counted; // the step
        bool stretch; // a new one after it
        bool milestone;
    };
    for (const Case &c :
         {Case{"lower by the ends", {0.0, 1.9}, true, false, false, true},
          Case{"so after a new stretch", {0.0, 1.9}, true, true, true, true},
          Case{"lower by the step", {2.0, 3.0}, true, true, false, true},
          Case{"the same", {2.0, 3.0}, true, false, false, false},
          Case{"the step before a new stretch", {2.0, 3.0}, true, true, true, false},
          Case{"a tie", {0.0, 2.0}, true, false, false, false},
          Case{"they overlap", {0.0, 2.5}, true, false, false, false},
          Case{"not known", {-inf, inf}, true, false, false, false},
          Case{"without a real step", {0.0, 1.9}, false, false, false, false},
          Case{"nor by a counted one", {0.0, 1.9}, false, true, false, false}}) {
        SCOPED_TRACE(c.what);
        Reader r(3);
        EXPECT_TRUE(r.ledger.reads());
        EXPECT_TRUE(r.release(0, {2.0, 3.0}));
        EXPECT_EQ(r.counters().milestones, 1);
        for (Index k = 1; k <= 3; ++k) {
            EXPECT_FALSE(r.ledger.reads());
            EXPECT_TRUE(r.release(k, {2.0, 3.0}));
        }
        EXPECT_TRUE(r.ledger.reads());
        if (c.real) {
            r.ledger.note_real_step();
        }
        if (c.counted) {
            r.ledger.count_step();
        }
        if (c.stretch) {
            r.ledger.begin_stretch();
        }
        EXPECT_TRUE(r.release(4, c.value));
        EXPECT_EQ(r.counters().milestones, c.milestone ? 2 : 1);
        EXPECT_EQ(r.ledger.reads(), !c.milestone);
        EXPECT_EQ(r.counters().switched_on, c.milestone ? 0 : 1);
        EXPECT_EQ(r.counters().on_at, c.milestone ? 0 : 5);
        EXPECT_EQ(r.counters().unread, 3);
        EXPECT_EQ(r.counters().lines_max, 2);
        // A real step counts for one milestone only.
        if (c.milestone) {
            for (Index k = 1; k <= 3; ++k) {
                EXPECT_TRUE(r.release(k, {-9.0, -8.0}));
            }
            EXPECT_TRUE(r.release(5, {-9.0, -8.0}));
            EXPECT_EQ(r.counters().milestones, 2);
            EXPECT_EQ(r.counters().on_at, 9);
        }
    }
}

// The steps counted before it do not make a later value lower.
TEST(Milestone, KnowsTheStepsBeforeIt) {
    Reader r(0);
    r.real_step();
    r.real_step();
    EXPECT_TRUE(r.release(0, {2.0, 3.0}));
    r.ledger.note_real_step(); // not counted
    EXPECT_TRUE(r.release(1, {2.0, 3.0}));
    EXPECT_EQ(r.counters().milestones, 1);
    r.real_step();
    EXPECT_TRUE(r.release(2, {2.0, 3.0}));
    EXPECT_EQ(r.counters().milestones, 2);
}

// A release that uses up the repeat of its line can be a milestone too: the value is not lower than
// in the line, but it is lower than at the last milestone.
TEST(Milestone, CanBeAReleaseThatIsRepeated) {
    Reader r(0);
    EXPECT_TRUE(r.release(0, {5.0, 5.0}));
    EXPECT_TRUE(r.release(1, {1.0, 1.0})); // no real step
    EXPECT_EQ(r.counters().milestones, 1);
    r.ledger.note_real_step();
    r.reset();
    EXPECT_TRUE(r.release(1, {1.0, 1.0}));
    EXPECT_EQ(r.counters().repeats, 1);
    EXPECT_EQ(r.counters().milestones, 2);
}

// Read until a milestone comes, and then not again: each release that is read stands in its line.
TEST(Milestone, EndsAStretchInWhichEveryReleaseIsRead) {
    Reader r(2);
    for (Index k = 0; k < 6; ++k) {
        EXPECT_TRUE(r.release(k, {2.0, 3.0}));
    }
    EXPECT_EQ(r.counters().on_at, 4);
    EXPECT_EQ(r.counters().lines_max, 4);
    r.real_step();
    EXPECT_TRUE(r.release(6, {1.0, 1.5}));
    EXPECT_FALSE(r.ledger.reads());
    EXPECT_TRUE(r.release(7, {1.0, 1.5}));
    EXPECT_TRUE(r.release(8, {1.0, 1.5}));
    EXPECT_FALSE(r.release(6, {1.0, 1.5})); // read again, and it finds its line
    EXPECT_EQ(r.counters().switched_on, 2);
    EXPECT_EQ(r.counters().on_at, 4);
}

// A label goes round, and a reset lifts the value again after each real step that lowers it. By the
// last fall alone nothing would ever be read. It is from the second reading on, for good.
TEST(Milestone, ACircleGetsBelowOneOnlyOnce) {
    Reader r(ReleaseLedger::kFreeReleases);
    int refused = 0;
    for (int lap = 1; lap <= 150; ++lap) {
        r.ledger.begin_stretch();
        refused += r.release(0, {1.0, 1.0}) ? 0 : 1;
        r.real_step();
    }
    EXPECT_EQ(r.counters().on_at, 102);
    EXPECT_EQ(r.counters().switched_on, 1);
    EXPECT_EQ(r.counters().unread, 100);
    EXPECT_EQ(r.counters().milestones, 1);
    EXPECT_EQ(refused, 49);
}

// Six labels in a circle in which every step is one of the expanding tolerance alone: each lowers
// the value by 1, and a reset lifts it to 0 again, after 5, 15, 25, ... steps. The releases 102,
// 203 and so on are lower than each milestone before. They are none, because no step was a real
// one.
TEST(Milestone, IsNotReachedByStepsOfTheExpandingTolerance) {
    for (const bool real : {false, true}) {
        SCOPED_TRACE(real);
        Reader r(ReleaseLedger::kFreeReleases);
        int steps = 0;
        int length = 5;
        Index refused = 0;
        for (Index k = 0; k < 160 && refused == 0; ++k) {
            const double value = -static_cast<double>(steps);
            refused = r.release(k % 6, {value, value}) ? 0 : k + 1;
            if (++steps == length) {
                r.reset();
                steps = 0;
                length += 10;
            }
            if (real && k + 1 == 101) {
                r.ledger.note_real_step(); // just before release 102
            }
        }
        if (real) {
            EXPECT_EQ(r.counters().milestones, 2);
            EXPECT_EQ(r.counters().on_at, 0);
            EXPECT_EQ(refused, 0);
        } else {
            EXPECT_EQ(r.counters().milestones, 1);
            EXPECT_EQ(r.counters().on_at, 102);
            EXPECT_GT(refused, 102);
            EXPECT_LT(refused, 140);
        }
    }
}

// Steps, stretches and resets are counted while nothing is read. A line from before is not taken
// for a higher one, and has the repeat that a reset gives.
TEST(Milestone, WhatHappensBetweenIsCountedAllTheSame) {
    for (const bool moved : {false, true}) {
        SCOPED_TRACE(moved);
        Reader r(1);
        EXPECT_TRUE(r.release(0, {1.0, 2.0}));
        EXPECT_FALSE(r.ledger.reads());
        r.real_step();
        r.ledger.begin_stretch();
        if (moved) {
            r.ledger.count_reset();
        }
        EXPECT_TRUE(r.release(1, {1.0, 2.0}));
        EXPECT_EQ(r.release(0, {1.0, 2.0}), moved);
        EXPECT_EQ(r.counters().milestones, 1);
        EXPECT_EQ(r.counters().repeats, moved ? 1 : 0);
    }
    Reader r(1);
    EXPECT_TRUE(r.release(0, {1.0, 2.0}));
    r.ledger.count_step();
    EXPECT_TRUE(r.release(1, {1.0, 2.0}));
    EXPECT_TRUE(r.release(0, {1.0, 2.0})); // lower by the step
}

// After a refusal every release is read to the end, also where the ledger is emptied.
TEST(Milestone, ThereIsNoneAfterARefusal) {
    for (const bool emptied : {false, true}) {
        SCOPED_TRACE(emptied);
        Reader r(1);
        EXPECT_TRUE(r.release(0, {1.0, 2.0}));
        EXPECT_TRUE(r.release(1, {1.0, 2.0}));
        EXPECT_FALSE(r.release(0, {1.0, 2.0}));
        if (emptied) {
            r.ledger.clear();
        }
        r.real_step();
        EXPECT_TRUE(r.release(0, {-2.0, -1.0}));
        EXPECT_TRUE(r.ledger.reads());
        EXPECT_EQ(r.counters().milestones, 1);
    }
}

// An emptied ledger is read at once, and its milestone still stands.
TEST(Milestone, StandsWhereTheLedgerIsEmptied) {
    Reader r(5);
    EXPECT_TRUE(r.release(0, {1.0, 2.0}));
    EXPECT_FALSE(r.ledger.reads());
    r.ledger.clear();
    EXPECT_TRUE(r.ledger.reads());
    r.ledger.note_real_step();
    EXPECT_TRUE(r.release(1, {1.0, 2.0}));
    EXPECT_EQ(r.counters().milestones, 1);
    EXPECT_EQ(r.counters().on_at, 2);
}

// The phase lowers another function now: the next release is a milestone, whatever its value is.
TEST(Milestone, IsDroppedWithItsFunction) {
    Reader r(5);
    EXPECT_TRUE(r.release(0, {1.0, 2.0}));
    r.ledger.drop_milestone();
    EXPECT_TRUE(r.ledger.reads());
    EXPECT_TRUE(r.release(1, {7.0, 8.0}));
    EXPECT_EQ(r.counters().milestones, 2);
    EXPECT_EQ(r.counters().on_at, 0);
    EXPECT_FALSE(r.ledger.reads());
}

// A full ledger is asked at each release, as before, and refuses nothing.
TEST(Milestone, ThereIsNoneInAFullLedger) {
    Reader r(1, 2);
    EXPECT_TRUE(r.release(0, {1.0, 2.0}));
    EXPECT_TRUE(r.release(1, {1.0, 2.0}));
    EXPECT_TRUE(r.release(2, {1.0, 2.0})); // the second line
    ASSERT_TRUE(r.ledger.full());
    r.real_step();
    EXPECT_TRUE(r.release(3, {-2.0, -1.0}));
    EXPECT_TRUE(r.ledger.reads());
    EXPECT_EQ(r.counters().milestones, 1);
}

// So the ledger is on from there, also where the value is lower.
TEST(Milestone, AFullLedgerIsOn) {
    Reader r(1, 1);
    EXPECT_TRUE(r.release(0, {1.0, 2.0}));
    ASSERT_TRUE(r.ledger.full());
    EXPECT_TRUE(r.release(1, {1.0, 2.0}));
    r.real_step();
    EXPECT_TRUE(r.release(2, {-2.0, -1.0}));
    EXPECT_EQ(r.counters().milestones, 1);
    EXPECT_EQ(r.counters().on_at, 3);
}

// A label that is written twice in an iteration gives no milestone the second time.
TEST(Milestone, IsTakenOnceInAnIteration) {
    ReleaseLedger ledger(ReleaseLedger::kMostLines, 0);
    ledger.begin_stretch();
    const PlaceKey here = key({{1, Role::kAtLower}});
    EXPECT_TRUE(ledger.write(here, 1, {1.0, 2.0}, 1));
    ledger.note_real_step();
    EXPECT_TRUE(ledger.write(here, 1, {-2.0, -1.0}, 1));
    EXPECT_EQ(ledger.counters().milestones, 1);
}

// ---- degenerate circles ------------------------------------------------------------------------

// No step of a circle has a length and no reset moves x, so its value has the same bits each time:
// the first release is the only milestone, ReleaseLedger::kFreeReleases are not read, and from the
// next one on each is. With every release read: seam/test_release_ledger_seams.cpp.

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
    EXPECT_EQ(r.optimality.ledger_on_at, 102);
    EXPECT_EQ(r.optimality.releases_unread, 100);
    EXPECT_EQ(r.optimality.ledger_milestones, 1);
    EXPECT_EQ(r.optimality.ledger_lines, r.optimality.released - 100);
    EXPECT_EQ(r.reduced.stops_passed_over, 0);
}

// The ledger is read from another place of the circle on. From the first start every label that
// could be released has been released there, and with an empty ledger the smallest labels lead on.
// From the second one another label is left.
TEST(DegenerateCircle, WhereEveryLabelIsPassedOverASecondLedgerIsBegun) {
    for (const std::vector<Index> &basic : CircleWithoutAWayOn::kStarts) {
        const bool first = basic == CircleWithoutAWayOn::kStarts[0];
        SCOPED_TRACE(first);
        const KernelResult r = CircleWithoutAWayOn(basic).solve();
        expect_optimal(r, {0.04, 0.0, 1.0, 0.0, 0.03, 0.0, 0.0}, 1e-14);
        // Its resets move nothing: they give no repeat, and only the second ledger leads on.
        EXPECT_GE(r.counters.resets_a, 1);
        EXPECT_EQ(r.optimality.releases_repeated, 0);
        EXPECT_EQ(r.optimality.second_ledgers, first ? 1 : 0);
        EXPECT_GE(r.optimality.releases_refused, 1);
        EXPECT_EQ(r.optimality.ledger_on_at, 102);
        EXPECT_EQ(r.optimality.releases_unread, 100);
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
    EXPECT_EQ(r.phase1_ledger.on_at, 102);
    EXPECT_EQ(r.phase1_ledger.unread, 100);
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

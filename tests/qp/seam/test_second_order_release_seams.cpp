// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// A solve at a point that passes the four tests of an end while its second order is not verified:
// what is asked there, the release with its step, the end that is kept meanwhile, and the word.
// Where rounding or an event of the basis would have to come at a chosen place it is scripted
// through OptimalityPhaseSeam; everything else is plain input.

#include <atomic>
#include <cmath>
#include <cstddef>
#include <functional>
#include <limits>
#include <optional>
#include <span>
#include <utility>
#include <vector>

#include <gtest/gtest.h>

#include <hven/detail/qp/kernel/basis_factor_seam.h>
#include <hven/detail/qp/kernel/feasibility_kernel_seam.h>
#include <hven/detail/qp/kernel/optimality_phase.h>
#include <hven/detail/qp/kernel/optimality_phase_seam.h>

#include "qp/support/kernel_test_support.h"

namespace {

using namespace hven::detail::kernel;
using hven::detail::basis::BasisReason;
using hven::kernel_test::kInf;
using hven::kernel_test::Qp;
using Factor = hven::detail::testing::BasisFactorSeam;
using Phase = hven::detail::testing::OptimalityPhaseSeam;
using Search = DescentSearch;
using S = LabelState;
namespace hc = hven::detail::cert;
using Point = std::vector<double>;

class SecondOrderRelease : public ::testing::Test {
  protected:
    void SetUp() override { reset(); }
    void TearDown() override { reset(); }
    static void reset() {
        Phase::reset();
        Factor::reset();
    }
    // H = diag(h).
    KernelResult solve(const Qp &q, const Point &h) {
        const auto n = static_cast<hc::Index>(h.size());
        std::vector<hc::Index> outer;
        std::vector<hc::Index> inner;
        for (hc::Index j = 0; j <= n; ++j) {
            outer.push_back(j);
            if (j < n) {
                inner.push_back(j);
            }
        }
        KernelInput in = q.input();
        in.hessian = {n, outer.data(), inner.data(), h.data()};
        return minimize(in, start, options);
    }
    // H as rows, both triangles.
    KernelResult solve_with(const Qp &q, const std::vector<Point> &h) {
        std::vector<hc::Index> outer{0};
        std::vector<hc::Index> inner;
        Point values;
        for (const Point &row : h) {
            for (std::size_t j = 0; j < row.size(); ++j) {
                if (row[j] != 0.0) {
                    inner.push_back(static_cast<hc::Index>(j));
                    values.push_back(row[j]);
                }
            }
            outer.push_back(static_cast<hc::Index>(inner.size()));
        }
        KernelInput in = q.input();
        in.hessian = {static_cast<hc::Index>(h.size()), outer.data(), inner.data(), values.data()};
        return minimize(in, start, options);
    }
    // Every label at its lower side but those that are named.
    void from(Point x, std::vector<S> state) {
        start.kind = StartKind::kWarm;
        start.x = std::move(x);
        start.labels.side.assign(state.size(), NonbasicSide::kLower);
        start.labels.state = std::move(state);
    }
    static void expect_optimal(const KernelResult &r, const Point &x) {
        EXPECT_EQ(r.status, KernelStatus::kOptimal) << to_string(r.reason);
        EXPECT_EQ(r.x, x);
        EXPECT_FALSE(r.replaced.has_value());
    }
    // The answer is no "optimal", and it says what is known of a way down.
    static void expect_left(const KernelResult &r, const Point &x, Search word) {
        EXPECT_EQ(r.status, KernelStatus::kInexact);
        EXPECT_EQ(r.reason, KernelReason::kSecondOrderUnverified) << to_string(r.reason);
        EXPECT_EQ(r.multiplier_state, MultiplierState::kTested);
        EXPECT_EQ(r.x, x);
        ASSERT_TRUE(r.finished.has_value());
        EXPECT_EQ(r.finished->search, word) << static_cast<int>(r.finished->search);
        EXPECT_TRUE(r.finished->caps.passed());
    }
    KernelStart start;
    KernelOptions options;
};

// min -x^2 / 2 on [0, 1] from 0: the side holds x with the multiplier 0.
TEST_F(SecondOrderRelease, AWeakSideIsLeftDownhill) {
    Qp q{{}, {}, {{0.0, 1.0}}};
    q.cost = {0.0};
    const KernelResult r = solve(q, {-1.0});
    expect_optimal(r, {1.0});
    EXPECT_EQ(r.bound_multipliers, Point{-1.0});
    EXPECT_EQ(r.search.released_sides, 1);
    EXPECT_EQ(r.search.released_held, 0);
    EXPECT_EQ(r.search.labels, 1);
    EXPECT_EQ(r.optimality.released_sides, 1);
    // The same from the upper side.
    Qp upper{{}, {}, {{-1.0, 0.0}}};
    upper.cost = {0.0};
    expect_optimal(solve(upper, {-1.0}), {-1.0});
}

// The side is that of the row 3 x >= 0, and x is basic: the slack has the rate 3 for each 1 of x.
TEST_F(SecondOrderRelease, AWeakRowIsLeftDownhill) {
    Qp q{{{3.0}}, {{0.0, kInf}}, {{-5.0, 1.0}}};
    q.cost = {0.0};
    from({0.0}, {S::kBasic, S::kNonbasic});
    const KernelResult r = solve(q, {-1.0});
    expect_optimal(r, {1.0});
    EXPECT_EQ(r.search.released_sides, 1);
}

// min x / 2 - x^2 / 2 on [0, 2] from its maximizer 1/2, where x is held.
TEST_F(SecondOrderRelease, ATemporaryIsLeftDownhill) {
    Qp q{{}, {}, {{0.0, 2.0}}};
    q.cost = {0.5};
    from({0.5}, {S::kTemporary});
    const KernelResult r = solve(q, {-1.0});
    expect_optimal(r, {2.0});
    EXPECT_EQ(r.search.released_held, 1);
    EXPECT_EQ(r.search.released_sides, 0);
}

// The row x <= 1/2 stands in the way upwards, so the second sense is asked.
TEST_F(SecondOrderRelease, ATemporaryIsAskedInBothSenses) {
    Qp q{{{1.0}}, {{-kInf, 0.5}}, {{0.0, 2.0}}};
    q.cost = {0.5};
    from({0.5}, {S::kTemporary, S::kBasic});
    const KernelResult r = solve(q, {-1.0});
    expect_optimal(r, {0.0});
    EXPECT_EQ(r.search.released_held, 1);
    EXPECT_EQ(r.search.blocked_at_zero, 1);
}

// As above, with x >= 1/2 too: both ways down have length 0. y does not take part.
Qp blocked_twice(Qp::Sides y, double cost_y) {
    Qp q{{{1.0, 0.0}, {1.0, 0.0}}, {{-kInf, 0.5}, {0.5, kInf}}, {{0.0, 2.0}, y}};
    q.cost = {0.5, cost_y};
    return q;
}
const std::vector<S> kHeldAndSide{S::kTemporary, S::kNonbasic, S::kBasic, S::kBasic};

TEST_F(SecondOrderRelease, AWayOfLengthZeroIsNotMade) {
    from({0.5, 0.0}, kHeldAndSide);
    const KernelResult r = solve(blocked_twice({0.0, 0.0}, 0.0), {-1.0, 0.0});
    expect_left(r, {0.5, 0.0}, Search::kBlockedAtZero);
    EXPECT_EQ(r.search.labels, 1); // y has equal sides and no way at all
    EXPECT_EQ(r.search.blocked_at_zero, 2);
    EXPECT_EQ(r.search.searches_blocked, 1);
    EXPECT_EQ(r.search.searches_blocked_others, 0);
    EXPECT_EQ(r.search.released_held, 0);
}

// A blocked label says nothing about the next one: y has a way, and here its descent is refused.
TEST_F(SecondOrderRelease, ABlockedLabelDoesNotHideAnother) {
    from({0.5, 0.0}, kHeldAndSide);
    KernelResult r = solve(blocked_twice({0.0, 1.0}, 0.0), {-1.0, -1.0});
    EXPECT_EQ(r.search.released_sides, 1);
    EXPECT_EQ(r.x, (Point{0.5, 1.0}));

    Phase::on_change = [](hc::ObjectiveChange &c, hc::Index) { c.falls = false; };
    r = solve(blocked_twice({0.0, 1.0}, 0.0), {-1.0, -1.0});
    expect_left(r, {0.5, 0.0}, Search::kStopped);
    EXPECT_EQ(r.search.searches_blocked, 1);
    EXPECT_EQ(r.search.searches_blocked_others, 1);
}

// x is at a side and blocked by the row, y stands between its sides, u and v are at theirs. The
// release of y takes no side away, so it is asked first. After it u, v and x have their turn, each
// search beginning after the label that was asked last: 4 labels in 4 searches.
TEST_F(SecondOrderRelease, TheLabelsHaveTheirTurn) {
    Qp q{{{1.0, 0.0, 0.0, 0.0}}, {{-kInf, 0.0}}, {{0.0, 1.0}, {-1.0, 1.0}, {0.0, 1.0}, {0.0, 1.0}}};
    q.cost.assign(4, 0.0);
    from(Point(4, 0.0), {S::kNonbasic, S::kTemporary, S::kNonbasic, S::kNonbasic, S::kBasic});
    const KernelResult r = solve(q, Point(4, -1.0));
    EXPECT_EQ(std::abs(r.x[1]), 1.0);
    EXPECT_EQ(r.x[2], 1.0);
    EXPECT_EQ(r.x[3], 1.0);
    EXPECT_EQ(r.search.searches, 4);
    EXPECT_EQ(r.search.labels, 4);
}

// The row y >= 0 holds y with the multiplier 1, which is of the right sign and no rounding. Along y
// the objective falls all the same, by y - 2 y^2 at 1: that is no matter of the second order, and
// the point is a minimizer in y. Only x is asked.
TEST_F(SecondOrderRelease, ASideWithAClearMultiplierIsNotAsked) {
    Qp q{{{1.0, 0.0}, {1.0, 0.0}, {0.0, 1.0}},
         {{-kInf, 0.5}, {0.5, kInf}, {0.0, kInf}},
         {{0.0, 2.0}, {-1.0, 1.0}}};
    q.cost = {0.5, 1.0};
    from({0.5, 0.0}, {S::kTemporary, S::kBasic, S::kBasic, S::kBasic, S::kNonbasic});
    const KernelResult r = solve(q, {-1.0, -4.0});
    expect_left(r, {0.5, 0.0}, Search::kBlockedAtZero);
    EXPECT_EQ(r.search.labels, 1);
    EXPECT_EQ(r.row_multipliers, (Point{0.0, 0.0, 1.0}));
}

// The fall over the whole range is within the tolerance.
TEST_F(SecondOrderRelease, ACurvatureOfNoSizeIsHarmless) {
    Qp q{{}, {}, {{0.0, 1.0}}};
    q.cost = {0.0};
    const KernelResult r = solve(q, {-1e-12});
    expect_left(r, {0.0}, Search::kNoneFound);
    EXPECT_EQ(r.search.labels, 1);
}

// The same up to the row, but beyond it the side of x is far away: the word stays open.
TEST_F(SecondOrderRelease, AFallWithinTheToleranceIsNotMade) {
    Qp q{{{1.0}}, {{-kInf, 1e-5}}, {{0.0, 1e3}}};
    q.cost = {0.0};
    from({0.0}, {S::kNonbasic, S::kBasic});
    const KernelResult r = solve(q, {-1e-6});
    expect_left(r, {0.0}, Search::kStopped);
    EXPECT_EQ(r.search.too_small, 1);
    EXPECT_EQ(r.search.blocked_at_zero, 0);
}

// With a slope of the size that counts as 0, x = 0 is the one minimizer: up to the row the
// objective rises, by 9e-9 x - 5e-6 x^2 on [0, 1e-3]. It would fall only beyond the row.
TEST_F(SecondOrderRelease, NoWayDownIsSaidWhereTheObjectiveRises) {
    Qp q{{{1.0}}, {{-kInf, 1e-3}}, {{0.0, 1e3}}};
    q.cost = {9e-9};
    from({0.0}, {S::kNonbasic, S::kBasic});
    expect_left(solve(q, {-1e-5}), {0.0}, Search::kStopped);
}

// The slack of the row x = 5e-10 is basic, and x = 0 misses the row by that much, within the
// tolerance. The objective falls to either side of x. Away from the row the way has length 0,
// because x is already beyond the side that stands there. The step to the row is made if it gains
// enough, but it is no way down of the problem, whether it is made, given back or not made.
TEST_F(SecondOrderRelease, AWayOffAnEqualityRowIsNotSaidToBeOne) {
    Qp q{{{1.0}}, {{5e-10, 5e-10}}, {{-1.0, 1.0}}};
    q.cost = {0.0};
    from({0.0}, {S::kTemporary, S::kBasic});
    KernelResult r = solve(q, {-1.0});
    expect_left(r, {0.0}, Search::kStopped);
    EXPECT_EQ(r.search.too_small, 1);       // to the row
    EXPECT_EQ(r.search.blocked_at_zero, 1); // away from it
    expect_optimal(solve(q, {-1e3}), {5e-10});

    Phase::on_entering = [](EnteringColumn &c) { c.allowed = false; };
    r = solve(q, {-1e3});
    expect_left(r, {0.0}, Search::kStopped);
    EXPECT_EQ(r.search.no_column, 1);       // to the row: only the column was missing
    EXPECT_EQ(r.search.blocked_at_zero, 1); // away from it
    int asked = 0;
    Phase::on_entering = [&](EnteringColumn &c) { c.allowed = c.allowed && ++asked == 1; };
    r = solve(q, {-1e3});
    EXPECT_EQ(r.search.kept, 1);
    expect_left(r, {0.0}, Search::kStopped);
}

TEST_F(SecondOrderRelease, NoStepWithoutItsTests) {
    Qp q{{{1.0}}, {{-kInf, 0.5}}, {{0.0, 1.0}}};
    q.cost = {0.0};
    from({0.0}, {S::kNonbasic, S::kBasic});
    expect_optimal(solve(q, {-1.0}), {0.5});
    { // the descent
        Phase::on_change = [](hc::ObjectiveChange &c, hc::Index) { c.falls = false; };
        const KernelResult r = solve(q, {-1.0});
        expect_left(r, {0.0}, Search::kStopped);
        EXPECT_EQ(r.search.no_descent, 1);
        Phase::reset();
    }
    { // a column for the side that ends the step
        Phase::on_entering = [](EnteringColumn &c) { c.allowed = false; };
        const KernelResult r = solve(q, {-1.0});
        expect_left(r, {0.0}, Search::kSeenNotMade);
        EXPECT_EQ(r.search.no_column, 1);
        Phase::reset();
    }
    { // the ledger
        Phase::free_releases = 0;
        Phase::refuses = [](hc::Index) { return true; };
        const KernelResult r = solve(q, {-1.0});
        expect_left(r, {0.0}, Search::kSeenNotMade);
        EXPECT_EQ(r.search.ledger_refused, 1);
        EXPECT_EQ(r.search.released_sides, 0);
    }
}

// Without a side in the way, and with a proof of it.
TEST_F(SecondOrderRelease, AnObjectiveWithoutALowerLimitIsSaid) {
    Qp q{{}, {}, {{0.0, kInf}}};
    q.cost = {0.0};
    KernelResult r = solve(q, {-1.0});
    EXPECT_EQ(r.status, KernelStatus::kNumericalError);
    EXPECT_EQ(r.reason, KernelReason::kUnbounded) << to_string(r.reason);
    EXPECT_EQ(r.optimality.ray_exact, 1);
    EXPECT_FALSE(r.replaced.has_value());

    Phase::refuses_ray = [] { return true; };
    r = solve(q, {-1.0});
    expect_left(r, {0.0}, Search::kStopped);
    EXPECT_EQ(r.search.not_unbounded, 1);
    EXPECT_EQ(r.optimality.unbounded_withheld, 0);
}

// ---- the end that is kept -----------------------------------------------------------------------

// The column is there before the step and barred after it. The step stands and x is held there,
// with a multiplier that is no end. The release has its line in the ledger, and what is returned is
// the end before it, which has passed its tests.
TEST_F(SecondOrderRelease, ASideBarredAfterTheStepGivesTheEndBack) {
    Qp q{{{1.0}}, {{-kInf, 0.5}}, {{0.0, 1.0}}};
    q.cost = {0.0};
    from({0.0}, {S::kNonbasic, S::kBasic});
    Phase::free_releases = 0;
    int asked = 0;
    Phase::on_entering = [&](EnteringColumn &c) { c.allowed = c.allowed && ++asked == 1; };
    const KernelResult r = solve(q, {-1.0});
    EXPECT_GE(asked, 2);
    expect_left(r, {0.0}, Search::kGivenBack);
    EXPECT_EQ(r.labels.state, (std::vector<S>{S::kNonbasic, S::kBasic}));
    EXPECT_EQ(r.superbasics, 0);
    ASSERT_TRUE(r.replaced.has_value());
    EXPECT_EQ(r.replaced->status, KernelStatus::kInexact);
    EXPECT_EQ(r.replaced->reason, KernelReason::kStationarity) << to_string(r.replaced->reason);
    EXPECT_EQ(r.basis_reason, BasisReason::kNone);
    EXPECT_EQ(r.search.released_sides, 1);
    EXPECT_EQ(r.search.kept, 1);
    EXPECT_EQ(r.optimality.ledger_lines, 1);
    EXPECT_EQ(r.optimality.releases_unread, 0);
}

// x is released and goes to 1/2 with y, which its row ties to it. The new basis is found singular
// and the repair takes x out again, so that it stays between its sides without being basic. The
// solve goes on from there, and every release has its line.
TEST_F(SecondOrderRelease, ARepairedExchangeEndsUnderTheLedger) {
    Qp q{{{1.0, -1.0}}, {{0.0, 0.0}}, {{0.0, 1.0}, {-1.0, 0.5}}};
    q.cost = {0.0, 0.0};
    from({0.0, 0.0}, {S::kNonbasic, S::kBasic, S::kNonbasic});
    Phase::free_releases = 0;
    bool refused = false;
    bool answered = false;
    Factor::on_update = [&](Factor::Update &u) {
        if (!std::exchange(refused, true)) {
            u.outcome = hven::detail::basis::UpdateOutcome::kUnstable;
        }
    };
    Factor::on_factorize = [&](const Factor::Request &f) -> std::optional<Factor::FactorAnswer> {
        if (f.object != Factor::Object::kWorking || !refused || answered) {
            return std::nullopt;
        }
        answered = true;
        return Factor::FactorAnswer{Factor::Status::kSingular, {{0, 0}}};
    };
    const KernelResult r = solve(q, {-1.0, 0.0});
    EXPECT_TRUE(answered);
    expect_optimal(r, {0.5, 0.5});
    EXPECT_EQ(r.optimality.repaired_columns, 1);
    EXPECT_EQ(r.search.released_sides, 1);
    EXPECT_EQ(r.optimality.ledger_lines + r.optimality.releases_refused, r.optimality.released);
    EXPECT_EQ(r.optimality.releases_unread, 0);
}

// Two weak sides: the second release keeps the lower of the two ends.
TEST_F(SecondOrderRelease, TheKeptEndFollowsTheDescent) {
    Qp q{{{1.0, 0.0}, {0.0, 1.0}}, {{-kInf, 0.5}, {-kInf, 0.5}}, {{0.0, 1.0}, {0.0, 1.0}}};
    q.cost = {0.0, 0.0};
    from({0.0, 0.0}, {S::kNonbasic, S::kNonbasic, S::kBasic, S::kBasic});
    int steps = 0;
    options.trace = [&](const TraceEvent &e) { steps += e.kind == TraceKind::kStep ? 1 : 0; };
    Phase::on_entering = [&](EnteringColumn &c) { c.allowed = c.allowed && steps < 2; };
    const KernelResult r = solve(q, {-1.0, -1.0});
    EXPECT_GE(steps, 2); // the second one is made, and then its exchange is not
    expect_left(r, r.x, Search::kGivenBack);
    EXPECT_EQ(r.x[0] + r.x[1], 0.5); // one of the two has gone
    EXPECT_EQ(r.search.released_sides, 2);
    EXPECT_EQ(r.search.kept, 1);
    EXPECT_EQ(r.search.kept_replaced, 1);
}

// The first of two weak sides falls by 5e-13 only. At the end after it v is off its row by 1e-10,
// within the tolerance, and costs that much. This end is higher than the one before, which stays
// the kept one when y has left too.
TEST_F(SecondOrderRelease, AHigherEndDoesNotReplaceTheKeptOne) {
    Qp q{{{1.0, 0.0, 0.0}, {0.0, 1.0, 0.0}, {0.0, 0.0, 1.0}},
         {{-kInf, 1e-6}, {-kInf, 0.5}, {0.0, kInf}},
         {{0.0, 1.0}, {0.0, 1.0}, {-5.0, 5.0}}};
    q.cost = {0.0, 0.0, 1.0};
    from({0.0, 0.0, 0.0},
         {S::kNonbasic, S::kNonbasic, S::kBasic, S::kBasic, S::kBasic, S::kNonbasic});
    int steps = 0;
    options.trace = [&](const TraceEvent &e) { steps += e.kind == TraceKind::kStep ? 1 : 0; };
    Phase::on_entering = [&](EnteringColumn &c) { c.allowed = c.allowed && steps < 2; };
    Phase::on_finished_point = [n = 0](std::span<double> x) mutable {
        x[2] += ++n == 2 ? 1e-10 : 0.0;
    };
    const KernelResult r = solve(q, {-1.0, -1.0, 0.0});
    EXPECT_GE(steps, 2);
    expect_left(r, {0.0, 0.0, 0.0}, Search::kGivenBack);
    EXPECT_EQ(r.search.released_sides, 2);
    EXPECT_EQ(r.search.kept, 1);
    EXPECT_EQ(r.search.kept_replaced, 0);
}

// After the release a reset loses the end point, and phase 1 goes on from another point. There it
// finds nothing: it opens the crossed bounds of w and moves the sides of the row. The end that is
// given back has the bounds, the sides and the tolerances from before all of that. It is the end of
// a solve that has no iteration left for a search.
TEST_F(SecondOrderRelease, TheEndIsGivenBackWithItsOwnSides) {
    Qp q{{{1.0, -1.0, 1.0}}, {{-1.000000002, -1.8e-9}}, {{-2.0, 2.0}, {4e-10, 0.0}, {-1.0, 1.0}}};
    q.cost = {1.0, 0.0, 1.0};
    const Point h{0.0, 0.0, -2.0};
    KernelResult first;
    for (options.max_iterations = 1; !first.finished && options.max_iterations < 20;
         ++options.max_iterations) {
        first = solve(q, h);
    }
    ASSERT_TRUE(first.finished.has_value());
    ASSERT_EQ(first.finished->search, Search::kStopped);
    options.max_iterations = 0;

    using Kernel = hven::detail::testing::FeasibilityKernelSeam;
    bool released = false;
    bool after_reset = false;
    int ends = 0;
    options.trace = [&](const TraceEvent &e) {
        released = released || (e.kind == TraceKind::kEnter && e.iteration >= first.iterations);
        after_reset = after_reset || (released && e.kind == TraceKind::kReset);
    };
    Phase::refuses_end_point = [&] { return std::exchange(after_reset, false); };
    Kernel::on_end_point = [&](std::span<double> x) {
        if (released && ++ends <= 2) {
            x[2] -= 3e-9;
        }
    };
    Kernel::refuses = [&](hc::Index) { return released; };
    const KernelResult r = solve(q, h);
    Kernel::reset();
    expect_left(r, first.x, Search::kGivenBack);
    EXPECT_EQ(r.counters.bounds_opened, 1);
    EXPECT_EQ(r.row_sides.moved, 1);
    ASSERT_TRUE(r.replaced.has_value());
    EXPECT_EQ(r.replaced->reason, KernelReason::kInfeasibleUncertified);
    EXPECT_EQ(r.labels.state, first.labels.state);
    EXPECT_EQ(r.labels.side, first.labels.side);
    EXPECT_EQ(r.shift, first.shift);
    EXPECT_EQ(r.tolerance_lower, first.tolerance_lower);
    EXPECT_EQ(r.tolerance_upper, first.tolerance_upper);
    EXPECT_EQ(r.row_multipliers, first.row_multipliers);
    EXPECT_EQ(r.bound_multipliers, first.bound_multipliers);
    ASSERT_EQ(r.snapped.size(), 1U);
    EXPECT_FALSE(r.snapped[0].opened);
    EXPECT_EQ(r.snapped[0].value, first.snapped[0].value);
    EXPECT_EQ(r.superbasics, first.superbasics);
    EXPECT_EQ(r.endpoint_passed, first.endpoint_passed);
    EXPECT_EQ(r.held_by, first.held_by);
}

// The same with a row v = 0 that the caller starts at its upper side. The two sides are one number,
// and a solve that has moved the sides reports the lower one; in the end before the move the row
// stands as the caller had it.
TEST_F(SecondOrderRelease, TheEndIsGivenBackFromBeforeTheMove) {
    Qp q{{{1.0, -1.0, 1.0, 0.0}, {0.0, 0.0, 0.0, 1.0}},
         {{-1.000000002, -1.8e-9}, {0.0, 0.0}},
         {{-2.0, 2.0}, {4e-10, 0.0}, {-1.0, 1.0}, {-1.0, 1.0}}};
    q.cost = {1.0, 0.0, 1.0, 0.0};
    const Point h{0.0, 0.0, -2.0, 0.0};
    from({0.0, 2e-10, 0.0, 0.0},
         {S::kTemporary, S::kNonbasic, S::kTemporary, S::kBasic, S::kBasic, S::kNonbasic});
    start.labels.side[5] = NonbasicSide::kUpper;
    KernelResult first;
    for (options.max_iterations = 1; !first.finished && options.max_iterations < 20;
         ++options.max_iterations) {
        first = solve(q, h);
    }
    ASSERT_TRUE(first.finished.has_value());
    options.max_iterations = 0;
    ASSERT_EQ(first.labels.state[5], S::kNonbasic);
    ASSERT_EQ(first.labels.side[5], NonbasicSide::kUpper);

    using Kernel = hven::detail::testing::FeasibilityKernelSeam;
    bool released = false;
    bool after_reset = false;
    int ends = 0;
    options.trace = [&](const TraceEvent &e) {
        released = released || (e.kind == TraceKind::kEnter && e.iteration >= first.iterations);
        after_reset = after_reset || (released && e.kind == TraceKind::kReset);
    };
    Phase::refuses_end_point = [&] { return std::exchange(after_reset, false); };
    Kernel::on_end_point = [&](std::span<double> x) {
        if (released && ++ends <= 2) {
            x[2] -= 3e-9;
        }
    };
    Kernel::refuses = [&](hc::Index) { return released; };
    const KernelResult r = solve(q, h);
    Kernel::reset();
    expect_left(r, first.x, Search::kGivenBack);
    EXPECT_EQ(r.row_sides.moved, 1);
    EXPECT_EQ(r.labels.side[5], NonbasicSide::kUpper);
}

// The row 0 <= x <= 1/2 works at 1e-10, off its lower side by that. x goes to the upper one, where
// the point is moved off it and passes no test. The end before it has its side and its shift.
TEST_F(SecondOrderRelease, TheShiftOfAWorkingRowIsGivenBack) {
    Qp q{{{1.0}}, {{0.0, 0.5}}, {{-5.0, 1.0}}};
    q.cost = {0.0};
    from({0.0}, {S::kBasic, S::kNonbasic});
    Phase::on_finished_point = [n = 0](std::span<double> x) mutable {
        ++n;
        x[0] = n == 1 ? 1e-10 : n == 2 ? 0.25 : x[0];
    };
    const KernelResult r = solve(q, {-1.0});
    expect_left(r, {1e-10}, Search::kGivenBack);
    ASSERT_TRUE(r.replaced.has_value());
    EXPECT_EQ(r.labels.state[1], S::kNonbasic);
    EXPECT_EQ(r.labels.side[1], NonbasicSide::kLower);
    EXPECT_EQ(r.shift, Point{0.5e-10}); // the stored row is half the given one
}

// The same row without its upper side, and x <= 1/2 as another one, which cannot be added. When the
// solve ends the first row works no more, and in the end that is returned it does.
TEST_F(SecondOrderRelease, TheShiftOfARowThatWasReleasedIsGivenBack) {
    Qp q{{{1.0}, {1.0}}, {{0.0, kInf}, {-kInf, 0.5}}, {{-5.0, 1.0}}};
    q.cost = {0.0};
    from({0.0}, {S::kBasic, S::kNonbasic, S::kBasic});
    Phase::on_finished_point = [n = 0](std::span<double> x) mutable {
        x[0] = n++ == 0 ? 1e-10 : x[0];
    };
    Phase::on_entering = [asked = 0](EnteringColumn &c) mutable {
        c.allowed = c.allowed && ++asked == 1;
    };
    const KernelResult r = solve(q, {-1.0});
    expect_left(r, {1e-10}, Search::kGivenBack);
    EXPECT_EQ(r.labels.state, (std::vector<S>{S::kBasic, S::kNonbasic, S::kBasic}));
    EXPECT_EQ(r.shift, (Point{0.5e-10, 0.0}));
}

// x <= 0 and x >= 1.8e-9 are met by their tolerances alone: phase 1 moves the sides, and x stands
// at the moved one of the second row. w goes from 0 to 1. There x rises, takes that row away and
// finds no column for the other one; or the point is moved by 1e-3 and passes no test. The end
// before it is given back with the distance of the row from the caller's side.
TEST_F(SecondOrderRelease, AnEndWithMovedSidesIsGivenBack) {
    Qp q{{{1.0, 0.0}, {1.0, 0.0}}, {{-kInf, 0.0}, {1.8e-9, kInf}}, {{-1.0, 1.0}, {0.0, 1.0}}};
    q.cost = {0.0, 0.0};
    options.row_limit_margin = false; // it proves the problem infeasible before a side is moved
    for (const bool barred : {true, false}) {
        SCOPED_TRACE(barred);
        int ends = 0;
        Phase::on_finished_point = [&](std::span<double> x) {
            x[0] += ++ends == 2 && !barred ? 1e-3 : 0.0;
        };
        Phase::on_entering = [&](EnteringColumn &c) {
            c.allowed = c.allowed && !(barred && ends > 0);
        };
        const KernelResult r = solve_with(q, {{0.0, -1.0}, {-1.0, -1.0}});
        expect_left(r, {r.x[0], 0.0}, Search::kGivenBack);
        EXPECT_NEAR(r.x[0], 0.8625e-9, 1e-15);
        ASSERT_TRUE(r.replaced.has_value());
        EXPECT_EQ(r.replaced->reason,
                  barred ? KernelReason::kMultiplierSign : KernelReason::kFeasibilityUncertified);
        EXPECT_EQ(r.row_sides.moved, 1);
        EXPECT_EQ(r.labels.state[3], S::kNonbasic);
        EXPECT_EQ(r.labels.side[3], NonbasicSide::kLower);
        EXPECT_EQ(r.shift[0], 0.0);
        EXPECT_NEAR(r.shift[1], 0.5 * (0.8625e-9 - 1.8e-9), 1e-15); // the stored row is halved
    }
}

// min (-x^2 - y^2) / 2 from (0, 0) with y held by two rows. x goes to 1, and there the end is not
// verified either, with x'Hx = -1 where it was 0. It is lower, and so it is returned.
TEST_F(SecondOrderRelease, ALowerEndWithoutAProofIsNotGivenUp) {
    Qp q{{{0.0, 1.0}, {0.0, 1.0}}, {{-kInf, 0.0}, {0.0, kInf}}, {{0.0, 1.0}, {-1.0, 1.0}}};
    q.cost = {0.0, 0.0};
    from({0.0, 0.0}, {S::kNonbasic, S::kTemporary, S::kBasic, S::kBasic});
    const KernelResult r = solve(q, {-1.0, -1.0});
    expect_left(r, {1.0, 0.0}, Search::kBlockedAtZero);
    EXPECT_FALSE(r.replaced.has_value());
    ASSERT_TRUE(r.left_end.has_value());
    EXPECT_EQ(r.left_end->x, (Point{0.0, 0.0}));
    EXPECT_EQ(r.search.released_sides, 1);
    EXPECT_EQ(r.search.kept, 1);
    EXPECT_EQ(r.search.kept_replaced, 1);
}

// ---- the ends that stand although one is kept ---------------------------------------------------

// min -w^2 / 2 - w z from 0, where every multiplier is 0. w goes to its side at 1, and the point
// before it is kept. There z falls without limit, and x = z / 3 goes with it. The variables are
// w, x, z.
class ARayAfterTheRelease : public SecondOrderRelease {
  protected:
    KernelResult solve_with_rows(const std::vector<Point> &rows,
                                 const std::vector<Qp::Sides> &sides, std::vector<S> state) {
        const Qp q{rows, sides, {{0.0, 1.0}, {-kInf, kInf}, {0.0, kInf}}};
        from({0.0, 0.0, 0.0}, std::move(state));
        return solve_with(q, {{-1.0, 0.0, -1.0}, {0.0, 0.0, 0.0}, {-1.0, 0.0, 0.0}});
    }
};

// Nothing is approached: the proof is returned, with no word of another end.
TEST_F(ARayAfterTheRelease, WithAProofItIsTheAnswer) {
    const KernelResult r = solve_with_rows({{0.0, 1.0, -1.0}}, {{0.0, 0.0}},
                                           {S::kNonbasic, S::kBasic, S::kNonbasic, S::kNonbasic});
    EXPECT_EQ(r.status, KernelStatus::kNumericalError);
    EXPECT_EQ(r.reason, KernelReason::kUnbounded) << to_string(r.reason);
    EXPECT_EQ(r.optimality.ray_exact, 1);
    EXPECT_EQ(r.x, (Point{1.0, 0.0, 0.0}));
    EXPECT_EQ(r.search.kept, 1);
    EXPECT_FALSE(r.replaced.has_value());
    // What was read at the point before the release is no reading of this one.
    EXPECT_FALSE(r.finished.has_value());
}

// The row z - 3 x <= 1 is approached by the rounding of 1/3: no proof. The tested point is returned
// and nothing is said of a limit.
TEST_F(ARayAfterTheRelease, WithoutAProofTheKeptEndIsReturned) {
    const KernelResult r =
        solve_with_rows({{0.0, 3.0, -1.0}, {0.0, -3.0, 1.0}}, {{0.0, 0.0}, {-kInf, 1.0}},
                        {S::kNonbasic, S::kBasic, S::kNonbasic, S::kNonbasic, S::kBasic});
    EXPECT_EQ(r.optimality.ray_exact, 0);
    expect_left(r, {0.0, 0.0, 0.0}, Search::kGivenBack);
    ASSERT_TRUE(r.replaced.has_value());
    EXPECT_EQ(r.replaced->reason, KernelReason::kUnboundedUncertified);
}

// A defect is never hidden behind an end that was found before it. Here it is one of the exchange
// after the release.
TEST_F(SecondOrderRelease, ADefectIsNotHiddenByTheKeptEnd) {
    using hven::detail::basis::UpdateOutcome;
    Qp q{{{1.0}}, {{-kInf, 0.5}}, {{0.0, 1.0}}};
    q.cost = {0.0};
    from({0.0}, {S::kNonbasic, S::kBasic});
    for (const auto &[outcome, defect] :
         {std::pair{UpdateOutcome::kInternalError, BasisReason::kLuInternalError},
          {UpdateOutcome::kContractViolation, BasisReason::kLuContractViolation}}) {
        SCOPED_TRACE(static_cast<int>(defect));
        Factor::on_update = [outcome = outcome](Factor::Update &u) { u.outcome = outcome; };
        const KernelResult r = solve(q, {-1.0});
        EXPECT_EQ(r.status, KernelStatus::kNumericalError);
        EXPECT_EQ(r.reason, KernelReason::kBasis) << to_string(r.reason);
        EXPECT_EQ(r.basis_reason, defect);
        EXPECT_EQ(r.search.kept, 1);
        EXPECT_FALSE(r.replaced.has_value());
    }
}

// Nor are a point that is no end where one was to be judged, and arithmetic that is not supported.
TEST_F(SecondOrderRelease, WhatTheTestsOfAnEndCannotReadIsNotHidden) {
    Qp q{{}, {}, {{0.0, 1.0}}};
    q.cost = {0.0};
    for (const auto &[outcome, reason] :
         {std::pair{hc::CapsOutcome::kNotAnEnd, KernelReason::kBoxContractViolation},
          {hc::CapsOutcome::kUnsupported, KernelReason::kFpEnvironmentUnsupported}}) {
        SCOPED_TRACE(to_string(reason));
        Phase::on_caps = [n = 0, outcome = outcome](hc::TerminalCaps &c) mutable {
            c.outcome = ++n == 2 ? outcome : c.outcome;
        };
        const KernelResult r = solve(q, {-1.0});
        EXPECT_EQ(r.status, KernelStatus::kNumericalError);
        EXPECT_EQ(r.reason, reason) << to_string(r.reason);
        EXPECT_EQ(r.search.kept, 1);
        EXPECT_FALSE(r.replaced.has_value());
    }
}

// ---- the search itself --------------------------------------------------------------------------

// Both slacks hold x within the limit of its column, and that of x >= 0 has more than its half of
// it. No step along either can be made, and they are set aside. The search does not ask them
// again, and it does not say that nothing was found.
TEST_F(SecondOrderRelease, ALabelSetAsideLeavesTheSearchOpen) {
    Qp q{{{1.0, 0.0}, {1.0, 1.0}}, {{0.0, kInf}, {0.0, kInf}}, {{-kInf, 1.0}, {-kInf, 1.0}}};
    q.cost = {-7.8e-9, -0.8e-9};
    from({0.0, 0.0}, {S::kBasic, S::kBasic, S::kNonbasic, S::kNonbasic});
    Phase::refuses_step = [] { return true; };
    const KernelResult r = solve(q, {1.0, -1e-12});
    EXPECT_EQ(r.optimality.releases_put_back, 2);
    EXPECT_EQ(r.search.searches, 1);
    EXPECT_EQ(r.search.labels, 0);
    expect_left(r, {0.0, 0.0}, Search::kStopped);
}

// The slack holds 3 x + y >= 0 with a multiplier of the wrong sign, one rounding above the limit of
// the column of x over 3. Times 3 it rounds to that limit: it is tolerated, and so it is weak,
// although its size alone would say no. x is at its lower side, and what the end drops of its
// price does not count there. The step cannot be made, the label is set aside, and the search
// has to say that it did not ask it.
TEST_F(SecondOrderRelease, AToleratedMultiplierOfTheWrongSignIsWeak) {
    Qp q{{{3.0, 1.0}}, {{0.0, kInf}}, {{0.0, 1.0}, {-1.0, 1.0}}};
    const std::vector<hc::Index> column{0, 1, 2};
    const std::vector<hc::Index> row{0, 0};
    const Point entry{3.0, 1.0};
    const Point h{1.0, -1e-12};
    const std::vector<hc::Index> outer{0, 1, 2};
    const std::vector<hc::Index> inner{0, 1};
    double size = 0.0;
    bool found = false;
    for (double price = 1.0; !found && price < 1.001; price += 0x1p-20) {
        for (int k = 0; k < 4 && !found; ++k) { // the limit moves with the multiplier by a rounding
            q.cost = {price, -size};
            Point g(2), error(2);
            ASSERT_TRUE(hc::gradient_with_bound(
                hc::CheckedHessian(hc::SymCsrView{2, outer.data(), inner.data(), h.data()}), q.cost,
                Point{0.0, 0.0}, g, error));
            const double limit =
                hc::kept_limit(hc::column_limit({1, column, row, entry}, 0, g[0], error[0],
                                                Point{-size}, q.input().optimality_tolerance));
            found = 3.0 * size <= limit && size > limit / 3.0;
            size = found ? size : std::nextafter(limit / 3.0, kInf);
        }
    }
    ASSERT_TRUE(found);
    from({0.0, 0.0}, {S::kNonbasic, S::kBasic, S::kNonbasic});
    Phase::refuses_step = [] { return true; };
    const KernelResult r = solve(q, h);
    EXPECT_EQ(r.optimality.releases_put_back, 1);
    EXPECT_EQ(r.search.searches, 1);
    EXPECT_EQ(r.search.labels, 0);
    expect_left(r, {0.0, 0.0}, Search::kStopped);
}

// The row x >= 0 holds x, and w = -2^30 x is basic beside it. A solution is judged by its largest
// entry, so that x can be far off in the direction of the slack of that row, which moves by 1. The
// first solve after the end belongs to the factorization, and the second one to the search.
class AnInexactDirection : public SecondOrderRelease {
  protected:
    // x, which has the curvature -h, is told to move by `entry`; it should be 2.
    KernelResult solve_told(double entry, double h) {
        constexpr Qp::Sides kFree{-kInf, kInf};
        const Qp q{{{1.0, 0.0}, {1.0, 0x1p-30}}, {{0.0, kInf}, {0.0, 0.0}}, {{-5.0, 1.0}, kFree}};
        from({0.0, 0.0}, {S::kBasic, S::kBasic, S::kNonbasic, S::kNonbasic});
        int left = 0;
        Phase::on_finished_point = [&](std::span<double>) { left = 2; };
        Factor::on_solve = [&](Factor::Solve kind, std::span<double> out) {
            if (kind == Factor::Solve::kForward && left > 0 && --left == 0) {
                double &x = std::abs(out[0]) < std::abs(out[1]) ? out[0] : out[1];
                EXPECT_EQ(x, 2.0);
                x = entry;
            }
        };
        KernelResult r = solve(q, {-h, 0.0});
        EXPECT_EQ(r.factor.refinements, 0);
        EXPECT_EQ(r.search.labels, 1);
        return r;
    }
};

// The multiplier belongs to the slack: a direction in which it moves half as fast has twice the way
// and a quarter of the curvature. What is harmless does not depend on it. The limit is at 2e-8.
TEST_F(AnInexactDirection, TheRateOfTheSlackIsRead) {
    for (const double entry : {2.0, 1.0}) {
        SCOPED_TRACE(entry);
        expect_left(solve_told(entry, 1.5e-8), {0.0, 0.0}, Search::kNoneFound);
    }
    expect_optimal(solve_told(2.0, 3e-8), {1.0, -0x1p30});
    expect_left(solve_told(1.0, 3e-8), {0.0, 0.0}, Search::kStopped);
}

// A direction that takes the slack the wrong way says nothing of its way, and so not that the
// curvature is harmless.
TEST_F(AnInexactDirection, WithoutAWayOfTheSlackNothingIsHarmless) {
    expect_left(solve_told(-0.1, 1e-10), {0.0, 0.0}, Search::kStopped);
}

// The factors are made anew within the search, because a solution of it is wrong also after its
// refinement. The iteration goes on with them: it takes no other one than without that. The first
// solve after the end belongs to the factorization that the search follows.
TEST_F(SecondOrderRelease, FreshFactorsInTheSearchTakeNoIteration) {
    Qp q{{{3.0}}, {{0.0, kInf}}, {{-5.0, 1.0}}};
    q.cost = {0.0};
    from({0.0}, {S::kBasic, S::kNonbasic});
    const KernelResult as_it_is = solve(q, {-1.0});
    expect_optimal(as_it_is, {1.0});
    bool at_the_end = false;
    int solves = 0;
    int broken = 0;
    Phase::on_finished_point = [&](std::span<double>) { at_the_end = true; };
    Factor::on_solve = [&](Factor::Solve kind, std::span<double> out) {
        if (at_the_end && kind == Factor::Solve::kForward && ++solves > 1 && broken < 2) {
            out[0] += 1e-3;
            ++broken;
        }
    };
    const KernelResult r = solve(q, {-1.0});
    EXPECT_EQ(broken, 2);
    expect_optimal(r, {1.0});
    EXPECT_EQ(r.iterations, as_it_is.iterations);
    EXPECT_EQ(r.search.searches, as_it_is.search.searches + 1);
}

TEST_F(SecondOrderRelease, NoRoomInTheFactorStopsTheSearch) {
    Qp q{{}, {}, {{0.0, 1.0}, {-1.0, 1.0}}};
    q.cost = {0.0, 0.0};
    from({0.0, 0.5}, {S::kNonbasic, S::kSuperbasic});
    options.superbasic_limit = 1;
    const KernelResult r = solve(q, {-1.0, 1.0});
    expect_left(r, {0.0, 0.0}, Search::kStopped);
    EXPECT_EQ(r.search.labels, 0);
    options.superbasic_limit = 2;
    expect_optimal(solve(q, {-1.0, 1.0}), {1.0, 0.0});
}

// Nor is a second label released beside one that still stands between its sides.
TEST_F(SecondOrderRelease, ACarriedLabelStopsTheSearch) {
    Qp q{{}, {}, {{0.0, 1.0}, {-1.0, 1.0}}};
    q.cost = {0.0, 0.0};
    from({0.0, 0.0}, {S::kNonbasic, S::kTemporary});
    Phase::carries = [] { return hc::Index{1}; };
    Phase::stops = [](hc::Index, hc::Index) { return true; };
    const KernelResult r = solve(q, {-1.0, -1.0});
    expect_left(r, {0.0, 0.0}, Search::kStopped);
    EXPECT_EQ(r.search.searches, 1);
    EXPECT_EQ(r.search.labels, 0);
}

TEST_F(SecondOrderRelease, NoIterationLeftStopsTheSearch) {
    Qp q{{}, {}, {{0.0, 1.0}}};
    q.cost = {0.0};
    options.max_iterations = 1;
    const KernelResult r = solve(q, {-1.0});
    EXPECT_NE(r.status, KernelStatus::kOptimal);
    EXPECT_EQ(r.search.released_sides, 0);
}

// How far the objective fell from the point that was left, from 0 to -1/2, and the point. Nothing
// is said without a point that was left, or where that point is the answer.
TEST_F(SecondOrderRelease, TheFallIsHandedOver) {
    Qp q{{}, {}, {{0.0, 1.0}}};
    q.cost = {0.0};
    const KernelResult r = solve(q, {-1.0});
    expect_optimal(r, {1.0});
    ASSERT_TRUE(r.fall_since_left.has_value());
    EXPECT_EQ(*r.fall_since_left, 0.5);
    ASSERT_TRUE(r.left_end.has_value());
    EXPECT_EQ(r.left_end->x, std::vector<double>{0.0});
    EXPECT_EQ(r.left_end->labels.state, std::vector<S>{S::kNonbasic});
    EXPECT_EQ(r.left_end->labels.side, std::vector<NonbasicSide>{NonbasicSide::kLower});
    EXPECT_TRUE(r.left_end->row_multipliers.empty());
    EXPECT_EQ(r.left_end->bound_multipliers, std::vector<double>{0.0});
    for (const bool search : {true, false}) {
        options.leave_points = search;
        const KernelResult none = solve(q, {search ? 1.0 : -1.0});
        EXPECT_FALSE(none.fall_since_left.has_value());
        EXPECT_FALSE(none.left_end.has_value());
    }
}

// Nothing is asked where the end needs no search: a convex H, and a strict minimizer.
TEST_F(SecondOrderRelease, NoSearchAtAnEndThatIsVerified) {
    Qp q{{}, {}, {{0.0, 1.0}}};
    q.cost = {0.0};
    EXPECT_EQ(solve(q, {1.0}).search.searches, 0);
    q.cost = {1.0};
    const KernelResult r = solve(q, {-1.0});
    expect_optimal(r, {0.0});
    EXPECT_EQ(r.search.searches, 0);
}

// Each of 1000 variables is blocked by the row. The search is a part of the solve and not all of
// it: 200 solves and a quarter of the others, which are about 2900 for the factorization and a
// few more.
TEST_F(SecondOrderRelease, TheSearchHasABudget) {
    constexpr std::size_t kMany = 1000;
    Qp q{{Point(kMany, 1.0)}, {{-kInf, 0.0}}, std::vector<Qp::Sides>(kMany, {0.0, 1.0})};
    q.cost.assign(kMany, 0.0);
    std::vector<S> state(kMany + 1, S::kNonbasic);
    state.back() = S::kBasic;
    from(Point(kMany, 0.0), state);
    const KernelResult r = solve(q, Point(kMany, -1.0));
    expect_left(r, Point(kMany, 0.0), Search::kStopped);
    EXPECT_GT(r.search.labels, 10);
    EXPECT_LT(r.search.labels, static_cast<hc::Index>(kMany));
    EXPECT_LE(r.search.solves, 990);
    EXPECT_EQ(r.search.blocked_at_zero, r.search.labels);
}

// y stands still from the start, so nothing before the search has needed the matrix of the
// superbasics.
TEST_F(SecondOrderRelease, TheSearchFormsTheMatrixItNeeds) {
    Qp q{{}, {}, {{0.0, 1.0}, {-1.0, 1.0}}};
    q.cost = {0.0, 0.0};
    from({0.0, 0.0}, {S::kNonbasic, S::kSuperbasic});
    expect_optimal(solve(q, {-1.0, 1.0}), {1.0, 0.0});
}

// A stop before the judging factorization ends with the point, not with an answer.
TEST_F(SecondOrderRelease, AStopBeforeTheJudgingLeavesAnInexactPoint) {
    Qp q{{}, {}, {{-10.0, 10.0}, {-10.0, 10.0}}};
    q.cost = {-1.0, -1.0};
    from({0.5, 10.0}, {S::kSuperbasic, S::kNonbasic});
    start.labels.side[1] = NonbasicSide::kUpper;
    const KernelResult plain = solve(q, {2.0, -2.0});
    expect_optimal(plain, {0.5, 10.0});
    std::atomic<bool> stop{false};
    options.stop = &stop;
    Phase::on_finished_point = [&](std::span<double>) { stop.store(true); };
    const KernelResult r = solve(q, {2.0, -2.0});
    Phase::reset();
    EXPECT_EQ(r.status, KernelStatus::kInexact);
    EXPECT_EQ(r.reason, KernelReason::kStopRequested);
}

// The lower end of ALowerEndWithoutAProofIsNotGivenUp, with a third variable between its bounds, so
// that its judgement has a matrix to factorize. That end fails a test and the stop comes before the
// factorization: the kept end is given back, and the cause with it.
TEST_F(SecondOrderRelease, ACutJudgementOfAFailedEndGivesTheKeptOneBack) {
    Qp q{{{0.0, 1.0, 0.0}, {0.0, 1.0, 0.0}},
         {{-kInf, 0.0}, {0.0, kInf}},
         {{0.0, 1.0}, {-1.0, 1.0}, {-1.0, 1.0}}};
    q.cost = {0.0, 0.0, 0.0};
    from({0.0, 0.0, 0.0}, {S::kNonbasic, S::kTemporary, S::kSuperbasic, S::kBasic, S::kBasic});
    const Point h{-1.0, -1.0, 1.0};
    const KernelResult plain = solve(q, h);
    ASSERT_EQ(plain.x, (Point{1.0, 0.0, 0.0}));
    ASSERT_TRUE(plain.left_end.has_value());
    std::atomic<bool> stop{false};
    options.stop = &stop;
    int ends = 0;
    Phase::on_caps = [&](hc::TerminalCaps &c) {
        if (++ends == 2) {
            c.outcome = hc::CapsOutcome::kFailed;
            c.failed.add(hc::Cap::kStationarity);
            stop.store(true);
        }
    };
    const KernelResult r = solve(q, h);
    ASSERT_EQ(ends, 2);
    EXPECT_EQ(r.status, KernelStatus::kInexact);
    EXPECT_EQ(r.reason, KernelReason::kSecondOrderUnverified) << to_string(r.reason);
    EXPECT_EQ(r.x, (Point{0.0, 0.0, 0.0}));
    ASSERT_TRUE(r.finished.has_value());
    EXPECT_TRUE(r.finished->caps.passed());
    ASSERT_TRUE(r.replaced.has_value());
    EXPECT_EQ(r.replaced->reason, KernelReason::kStopRequested) << to_string(r.replaced->reason);
}

} // namespace

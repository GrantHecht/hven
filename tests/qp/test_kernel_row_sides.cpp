// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// The move of the row sides at the end of phase 1: what it reaches, and what it leaves alone.

#include <cfenv>
#include <cmath>
#include <cstddef>
#include <functional>
#include <vector>

#include <gtest/gtest.h>

#include <hven/detail/qp/kernel/feasibility_kernel.h>
#include <hven/detail/qp/kernel/optimality_phase.h>

#include "qp/support/kernel_random_problems.h"
#include "qp/support/kernel_test_support.h"

namespace {

using namespace hven::detail::kernel;
using hven::kernel_test::end_defect;
using hven::kernel_test::events;
using hven::kernel_test::kInf;
using hven::kernel_test::Qp;
using S = LabelState;
using Side = NonbasicSide;
using T = TraceKind;

struct Outcome {
    KernelResult r;
    std::vector<TraceEvent> trace;
    std::vector<TraceEvent> of(T kind) const { return events(trace, kind); }
};

struct Setting {
    double tolerance = 1e-9;
    double radius = kInf;
    bool move = true;
    bool return_to_saved = false;
    bool as_two = false;
};

Outcome solve(const Qp &q, const Setting &s = {}, const KernelStart &start = {}) {
    KernelInput in = q.input();
    in.feasibility_tolerance = s.tolerance;
    in.trust_radius = s.radius;
    Outcome out;
    KernelOptions o;
    o.move_row_sides = s.move;
    o.return_to_saved = s.return_to_saved;
    o.crossed_rows_as_two = s.as_two;
    o.row_limit_margin = false; // it proves some of these problems infeasible before anything moves
    o.trace = [&](const TraceEvent &e) { out.trace.push_back(e); };
    out.r = find_feasible_point(in, start, o);
    EXPECT_EQ(end_defect(in, out.r, s.as_two), "");
    EXPECT_EQ(out.of(T::kSidesMoved).size(), static_cast<std::size_t>(out.r.row_sides.moved));
    return out;
}

// x <= 0 and x >= gap, for x in [-1, 1], both rows times `unit`.
Qp gap_of(double gap, double unit = 1.0) {
    return Qp({{unit}, {unit}}, {{-kInf, 0.0}, {unit * gap, kInf}}, {{-1.0, 1.0}});
}

void expect_undecided(const Outcome &s) {
    EXPECT_EQ(s.r.status, KernelStatus::kNumericalError);
    EXPECT_EQ(s.r.reason, KernelReason::kInfeasibleUncertified);
}

// Every x from 0.8e-9 to 1e-9 is acceptable, and phase 1 ends on one of the two rows. The sides
// moved by 15/16 of the tolerance leave [0.8625e-9, 0.9375e-9].
TEST(KernelRowSides, TwoRowsThatOnlyTheirTolerancesReconcileAreMet) {
    const Qp q = gap_of(1.8e-9);
    const Outcome without = solve(q, {.move = false});
    expect_undecided(without);
    EXPECT_EQ(without.r.row_sides.moved, 0);

    const Outcome s = solve(q);
    ASSERT_EQ(s.r.status, KernelStatus::kFeasible);
    EXPECT_NEAR(s.r.x[0], 0.8625e-9, 1e-15);
    EXPECT_EQ(s.r.row_sides.moved, 1);
    EXPECT_EQ(s.r.row_sides.moved_feasible, 1);
    // What is left of the tolerance, 3/64 of it, in the stored rows, which are the caller's halved.
    EXPECT_NEAR(s.r.tolerance_upper[0], 3.0 / 128.0 * 1e-9, 1e-15);
    EXPECT_NEAR(s.r.tolerance_lower[1], 3.0 / 128.0 * 1e-9, 1e-15);
    EXPECT_EQ(s.r.counters.final_corrections, 0);
    EXPECT_EQ(s.r.counters.rows_released, 0);
    EXPECT_EQ(s.r.counters.clamped_points, 1);
    // The move itself is no iteration; the step after it belongs to the one that ran.
    EXPECT_EQ(s.r.iterations, without.r.iterations + 1);
    // The working row of the end reports its distance from the caller's side, in the stored row.
    const Index row = s.r.labels.state[1] == S::kNonbasic ? 0 : 1;
    ASSERT_EQ(s.r.labels.state[static_cast<std::size_t>(1 + row)], S::kNonbasic);
    EXPECT_NEAR(std::abs(s.r.shift[static_cast<std::size_t>(row)]), 0.9375e-9 / 2.0, 0.5e-9);
    EXPECT_NE(s.r.shift[static_cast<std::size_t>(row)], 0.0);

    // A second solve knows the labels and nothing of the move. It comes from the other row and
    // stops at the other end of the interval.
    KernelStart again;
    again.kind = StartKind::kWarm;
    again.x = s.r.x;
    again.labels = s.r.labels;
    const Outcome second = solve(q, {}, again);
    ASSERT_EQ(second.r.status, KernelStatus::kFeasible);
    EXPECT_EQ(second.r.row_sides.moved, 1);
    EXPECT_NEAR(second.r.x[0], 0.9375e-9, 1e-15);
}

// 1.99e-9 is more than the move can bridge, and no more than what a proof has to exceed.
TEST(KernelRowSides, AGapThatTheMoveDoesNotBridgeStaysUndecided) {
    const Outcome s = solve(gap_of(1.99e-9));
    expect_undecided(s);
    EXPECT_EQ(s.r.row_sides.moved, 1);
    EXPECT_EQ(s.r.row_sides.moved_undecided, 1);
    EXPECT_EQ(s.r.counters.clamped_points, 2);
}

// Which of the three counts a move goes to.
void expect_outcome(const RowSideCounters &c, Index feasible, Index certified, Index undecided) {
    EXPECT_EQ(c.moved, feasible + certified + undecided);
    EXPECT_EQ(c.moved_feasible, feasible);
    EXPECT_EQ(c.moved_certified, certified);
    EXPECT_EQ(c.moved_undecided, undecided);
}

// The gap of x is 1.8 tolerances and that of y is 30. Together, over four rows, they are less than
// ten weighted tolerances. The move closes the first, and the proof from the second alone suffices.
TEST(KernelRowSides, TheOutcomeOfAMoveIsCounted) {
    expect_outcome(solve(gap_of(1.8e-9)).r.row_sides, 1, 0, 0);
    expect_outcome(solve(gap_of(1.99e-9)).r.row_sides, 0, 0, 1);
    expect_outcome(solve(gap_of(1.99e-9), {.move = false}).r.row_sides, 0, 0, 0);
    expect_outcome(solve(gap_of(0.0)).r.row_sides, 0, 0, 0);

    const Qp q({{1.0, 0.0}, {1.0, 0.0}, {0.0, 1.0}, {0.0, 1.0}},
               {{-kInf, 0.0}, {1.8e-9, kInf}, {-kInf, 0.0}, {3e-8, kInf}},
               {{-1.0, 1.0}, {-1.0, 1.0}});
    expect_undecided(solve(q, {.move = false}));
    const Outcome s = solve(q);
    ASSERT_EQ(s.r.status, KernelStatus::kInfeasible);
    EXPECT_TRUE(q.proves_infeasible(s.r.multipliers));
    expect_outcome(s.r.row_sides, 0, 1, 0);
}

// A solve that loses its floating-point mode after the move has no verdict, whatever it had found.
TEST(KernelRowSides, AMoveBeforeALostModeIsUndecided) {
    const int before = std::fegetround();
    const Qp q = gap_of(1.8e-9);
    for (const T when : {T::kSidesMoved, T::kRowTest}) {
        bool moved = false;
        bool changed = false;
        KernelOptions o;
        o.trace = [&](const TraceEvent &e) {
            moved = moved || e.kind == T::kSidesMoved;
            if (moved && !changed && e.kind == when) {
                changed = std::fesetround(FE_UPWARD) == 0;
            }
        };
        const KernelResult r = find_feasible_point(q.input(), {}, o);
        std::fesetround(before);
        ASSERT_TRUE(changed);
        EXPECT_EQ(r.reason, KernelReason::kFpEnvironmentUnsupported);
        expect_outcome(r.row_sides, 0, 0, 1);
    }
}

// The tolerance is one of the caller's rows, so their unit decides.
TEST(KernelRowSides, AProofAndAFeasibleEndComeBeforeTheMove) {
    const Outcome large = solve(gap_of(1.8e-9, 1e3));
    EXPECT_EQ(large.r.status, KernelStatus::kInfeasible);
    EXPECT_TRUE(gap_of(1.8e-9, 1e3).proves_infeasible(large.r.multipliers));
    EXPECT_EQ(large.r.row_sides.moved, 0);
    const Outcome small = solve(gap_of(1.8e-9, 1e-3));
    ASSERT_EQ(small.r.status, KernelStatus::kFeasible);
    EXPECT_EQ(small.r.x, (std::vector<double>{0.0}));
    EXPECT_EQ(small.r.row_sides.moved, 0);
}

// The contradiction lies between two bounds, which have no tolerance and do not move.
TEST(KernelRowSides, BoundsOfVariablesDoNotMove) {
    const Qp q({{1.0, -1.0}}, {{0.0, 0.0}}, {{-1.0, 0.0}, {1.02e-9, 1.0}});
    const Outcome s = solve(q);
    expect_undecided(s);
    EXPECT_EQ(s.r.row_sides.moved, 1);
    EXPECT_LE(s.r.x[0], 0.0);
    EXPECT_GE(s.r.x[1], 1.02e-9);
}

// The same with 0.98 of the tolerance between the bounds, which is more than the sides move: phase
// 1 ends undecided at the moved sides too. The one point that is left, both variables on their
// bounds, misses the row by less than the tolerance. Before the move it is too far away to be
// asked about, and after the move nothing else is left to do.
TEST(KernelRowSides, BetweenTheMoveAndTheToleranceTheLastPointIsTestedAnyway) {
    const Qp q({{1.0, -1.0}}, {{0.0, 0.0}}, {{-1.0, 0.0}, {0.98e-9, 1.0}});
    const Outcome without = solve(q, {.move = false});
    expect_undecided(without);
    EXPECT_EQ(without.r.counters.clamped_points_too_far, 1);
    const Outcome s = solve(q);
    ASSERT_EQ(s.r.status, KernelStatus::kFeasible);
    EXPECT_EQ(s.r.x, (std::vector<double>{0.0, 0.98e-9}));
    EXPECT_EQ(s.r.row_violation_abs, 0.98e-9);
    EXPECT_EQ(s.r.row_sides.moved, 1);
    EXPECT_EQ(s.r.row_sides.moved_feasible, 1);
    EXPECT_EQ(s.r.counters.clamped_points, 2);
    EXPECT_EQ(s.r.counters.clamped_points_too_far, 1);
    EXPECT_EQ(s.r.counters.clamped_points_feasible, 1);
}

// -3 x0 - x1 = 3 + 9e-10 needs x0 = -1 - 3e-10, and x0 >= -1. The slack of an equality row has a
// price once its two sides differ.
TEST(KernelRowSides, AnEqualityRowBecomesARange) {
    const Qp q({{-3.0, -1.0}}, {{3.0000000009, 3.0000000009}}, {{-1.0, 2.0}, {0.0, 4.0}});
    const Outcome without = solve(q, {.move = false});
    expect_undecided(without);
    const Outcome s = solve(q);
    ASSERT_EQ(s.r.status, KernelStatus::kFeasible);
    EXPECT_EQ(s.r.x, (std::vector<double>{-1.0, 0.0}));
    EXPECT_NEAR(s.r.row_violation_abs, 0.9e-9, 1e-15);
    EXPECT_EQ(s.r.row_sides.moved, 1);
    EXPECT_EQ(s.r.counters.clamped_points_too_far, 1);
    EXPECT_EQ(s.r.iterations, without.r.iterations + 1);
    EXPECT_EQ(without.r.expand_step, 1);        // no reset has begun a new expanding sequence, ...
    EXPECT_EQ(s.of(T::kSidesMoved)[0].step, 0); // ... but the move does
    EXPECT_EQ(s.r.expand_step, 1);
}

// At 2^24 the next double is further away than the move: the two sides of the first row stay equal.
// Its slack is superbasic all the same, has a price, and is fixed again at the end. That is no
// release.
TEST(KernelRowSides, ASideThatRoundingKeepsIsNoRelease) {
    const Qp q({{1.0, 0.0}, {0.0, 1.0}, {0.0, 1.0}},
               {{0x1p24, 0x1p24}, {-kInf, 0.0}, {1.8e-9, kInf}}, {{0.0, 0x1p25}, {-1.0, 1.0}});
    const Outcome s = solve(q);
    ASSERT_EQ(s.r.status, KernelStatus::kFeasible);
    EXPECT_EQ(s.r.x[0], 0x1p24);
    EXPECT_NEAR(s.r.x[1], 0.8625e-9, 1e-15);
    EXPECT_EQ(s.r.row_sides.moved, 1);
    EXPECT_EQ(s.r.counters.rows_released, 0);
    EXPECT_EQ(s.r.counters.rows_unmet_kept, 0);
    EXPECT_EQ(s.r.counters.released_slacks_fixed, 1);
    EXPECT_EQ(s.r.labels.state[2], S::kNonbasic);
}

// Where no side of any row changes, phase 1 would only end in the same way again. The gap is more
// than the rounding of the rows allows, and less than the margin of a proof.
TEST(KernelRowSides, AMoveThatChangesNothingIsNotMade) {
    const Qp q({{1.0}, {1.0}}, {{-kInf, 0x1p40}, {0x1p40 + 0x1p-8, kInf}}, {{0.0, 0x1p41}});
    const Outcome s = solve(q);
    expect_undecided(s);
    EXPECT_EQ(s.r.row_sides.moved, 0);
    EXPECT_EQ(s.r.counters.clamped_points, 1);
}

// x <= 2^22 and x >= 2^22 + 2^-28: no point is within the tolerance of both, one in between passes
// the row test that decides work. The end of phase 1 at the moved sides fails that test, the
// tolerances are lowered as seen from those sides, and phase 1 finds the point. It is no feasible
// one: the second row is missed by 3 2^-30, which is more than rounding explains.
TEST(KernelRowSides, AReleaseAfterTheMoveCountsFromTheMovedSides) {
    const Qp q({{1.0}, {1.0}}, {{-kInf, 0x1p22}, {0x1p22 + 0x1p-28, kInf}}, {{0.0, 0x1p23}});
    const Outcome s = solve(q);
    ASSERT_EQ(s.r.status, KernelStatus::kNumericalError);
    EXPECT_EQ(s.r.reason, KernelReason::kFeasibilityUncertified) << to_string(s.r.reason);
    EXPECT_EQ(s.r.within_rounding_only, -1);
    EXPECT_EQ(s.r.row_violation_abs, 3.0 * 0x1p-30);
    EXPECT_EQ(s.r.x, (std::vector<double>{0x1p22 + 0x1p-30}));
    EXPECT_EQ(s.r.row_sides.moved, 1);
    EXPECT_EQ(s.r.counters.rows_released, 1);
}

// x0 is left behind by a rate that does not count, so the first row works 2.9 tolerances off its
// side. After the release phase 1 ends without a verdict, with the row sides moved in between. The
// return puts all of it back.
TEST(KernelRowSides, AReturnUndoesTheMove) {
    const Qp q({{1.0, 0x1p-35, -5e-7, -0x1p-35}, {0.0, 1.0, 0.0, -1.0}}, {{0.0, 0.0}, {1e5, kInf}},
               {{0.0, 1.0}, {0.0, kInf}, {0.0, 1.0}, {0.0, kInf}});
    const Outcome there = solve(q, {.tolerance = 1e-6});
    expect_undecided(there);
    EXPECT_EQ(there.r.row_sides.moved, 1);
    EXPECT_EQ(there.r.row_sides.undone, 0);
    const Outcome back = solve(q, {.tolerance = 1e-6, .return_to_saved = true});
    expect_undecided(back);
    EXPECT_EQ(back.r.row_sides.moved, 1);
    EXPECT_EQ(back.r.row_sides.undone, 1);
    expect_outcome(back.r.row_sides, 0, 0, 1);
    EXPECT_EQ(back.r.counters.rows_released, 1);
    EXPECT_EQ(back.r.counters.rows_unmet_kept_returned, 1);
    EXPECT_EQ(back.r.x, (std::vector<double>{0.0, 1e5, 0.0, 0.0}));
    EXPECT_NEAR(back.r.row_violation_abs, 2.91e-6, 1e-8);
    // The same end without the move is the same point, bit by bit.
    const Outcome plain = solve(q, {.tolerance = 1e-6, .move = false, .return_to_saved = true});
    EXPECT_EQ(back.r.x, plain.r.x);
    EXPECT_EQ(back.r.shift, plain.r.shift);
    EXPECT_EQ(back.r.labels.state, plain.r.labels.state);
    EXPECT_EQ(back.r.tolerance_lower, plain.r.tolerance_lower);
    EXPECT_EQ(back.r.tolerance_upper, plain.r.tolerance_upper);
    EXPECT_EQ(back.r.end_residual, plain.r.end_residual); // read at both sides
}

// The first row has the sides 0 and -0.5e-9, crossed, and is opened to the range between them. The
// move counts from the caller's upper side -0.5e-9, not from the end 0 of the range, although that
// lies further out.
TEST(KernelRowSides, ACrossedRowIsMovedFromTheCallersSides) {
    const auto crossed = [](double at_least) {
        return Qp({{1.0}, {1.0}}, {{0.0, -0.5e-9}, {at_least, kInf}}, {{-1.0, 1.0}});
    };
    for (const double at_least : {1.2e-9, 1.4e-9}) {
        const Outcome s = solve(crossed(at_least));
        ASSERT_EQ(s.r.status, KernelStatus::kFeasible) << at_least;
        EXPECT_EQ(s.r.counters.bounds_opened, 1);
        EXPECT_EQ(s.r.row_sides.moved, 1);
        EXPECT_NEAR(s.r.x[0], at_least == 1.2e-9 ? 0.2625e-9 : 0.4375e-9, 1e-15);
    }
}

// A pair of bounds crossed by 0.9e-9 and opened within a trust region. The row stays 50 tolerances
// away: the move is made and reaches nothing. With radius 0 there is nothing to open.
TEST(KernelRowSides, AMoveDoesNotReplaceAnOpening) {
    const Qp q({{1000.0}}, {{-kInf, -0.6e-6}}, {{0.0, -0.9e-9}});
    const Outcome cut = solve(q, {.radius = 0.1e-9});
    expect_undecided(cut);
    EXPECT_EQ(cut.r.counters.bounds_opened, 1);
    EXPECT_EQ(cut.r.row_sides.moved, 1);
    EXPECT_EQ(cut.of(T::kStep).size(), 1U);
    const Outcome fixed = solve(q, {.radius = 0.0});
    expect_undecided(fixed);
    EXPECT_EQ(fixed.r.counters.bounds_opened, 0);
    EXPECT_EQ(fixed.r.row_sides.moved, 1);
    EXPECT_EQ(fixed.r.iterations, solve(q, {.radius = 0.0, .move = false}).r.iterations);
}

// x2 = 1e11 x1 with x1 >= 1: the one descent is below the threshold, before the move and after it.
TEST(KernelRowSides, TheMoveIsMadeOnce) {
    const Qp q({{0.0, -1e11, 1.0}, {0.0, 1.0, 0.0}}, {{0.0, 0.0}, {1.0, kInf}},
               {{-kInf, kInf}, {-kInf, kInf}, {-kInf, kInf}});
    const Outcome s = solve(q);
    expect_undecided(s);
    EXPECT_EQ(s.r.row_sides.moved, 1);
    EXPECT_EQ(s.r.counters.phase1_optimum_subtol, 2);
}

// Every end is judged in exact arithmetic on the caller's own sides. An end that needs no move is
// the same with the rule and without it, and no verdict is lost.
TEST(KernelRowSides, RandomProblemsNearTheLimit) {
    hven::basis_test::Draw draw(hven::kernel_test::kLimitSeed);
    int moved = 0;
    int won = 0;
    for (int c = 0; c < 3000; ++c) {
        const auto p = hven::kernel_test::next_limit_problem(draw, c);
        const KernelInput in = p.input();
        KernelOptions o;
        o.return_to_saved = c % 2 == 1;
        o.move_row_sides = false;
        const KernelResult without = find_feasible_point(in, p.start, o);
        o.move_row_sides = true;
        std::vector<TraceEvent> trace;
        o.trace = [&trace](const TraceEvent &e) { trace.push_back(e); };
        const KernelResult with = find_feasible_point(in, p.start, o);
        ASSERT_EQ(end_defect(in, with), "") << c;
        if (with.status == KernelStatus::kInfeasible) {
            ASSERT_TRUE(p.q.within(p.trust_radius)
                            .proves_infeasible(with.multipliers, in.feasibility_tolerance))
                << c;
        }
        if (with.row_sides.moved == 0) {
            ASSERT_EQ(with.status, without.status) << c;
            ASSERT_EQ(with.x, without.x) << c;
            ASSERT_EQ(with.iterations, without.iterations) << c;
            continue;
        }
        ++moved;
        ASSERT_EQ(without.reason, KernelReason::kInfeasibleUncertified) << c;
        won += with.status != KernelStatus::kNumericalError ? 1 : 0;
        // Nothing is factorized anew for a move that has been made.
        bool after_the_move = false;
        for (const TraceEvent &e : trace) {
            after_the_move = after_the_move || e.kind == T::kSidesMoved;
            ASSERT_FALSE(after_the_move && e.kind == T::kFreshFactors) << c;
        }
    }
    EXPECT_GT(moved, 50);
    EXPECT_GT(won, 5);
}

// ---- the optimality phase after a move --------------------------------------------------------

// x = 0 and x >= 1.8e-9 with the cost c x, from the point 1.8e-9 on the second row. The moved sides
// leave [0.8625e-9, 0.9375e-9], and phase 1 comes down to its upper end. There the equality row is
// at the upper one of its two sides, and has the price of an upper side.
Outcome minimize_after_a_move(
    double cost, const std::function<void(const TraceEvent &)> &on = {},
    hven::detail::cert::DualRule rule = hven::detail::cert::DualRule::kOwnGradient) {
    Qp q({{1.0}, {1.0}}, {{0.0, 0.0}, {1.8e-9, kInf}}, {{-1.0, 1.0}});
    q.cost = {cost};
    KernelStart start;
    start.kind = StartKind::kWarm;
    start.x = {1.8e-9};
    start.labels.state = {S::kBasic, S::kBasic, S::kNonbasic};
    start.labels.side.assign(3, Side::kLower);
    Outcome out;
    KernelOptions o;
    o.dual_rule = rule;
    o.trace = [&](const TraceEvent &e) {
        out.trace.push_back(e);
        if (on) {
            on(e);
        }
    };
    const int before = std::fegetround(); // `on` may change it
    out.r = minimize(q.input(), start, o);
    std::fesetround(before);
    EXPECT_EQ(end_defect(q.input(), out.r), "");
    EXPECT_TRUE(hven::kernel_test::accepts(q.input(), out.r.x, out.r.snapped, true));
    return out;
}

TEST(KernelRowSides, TheOptimalityPhaseGoesOnAtTheMovedSides) {
    for (const double cost : {-1.0, 1.0}) {
        const Outcome s = minimize_after_a_move(cost);
        EXPECT_EQ(s.r.status, KernelStatus::kOptimal);
        EXPECT_EQ(s.r.reason, KernelReason::kNone) << to_string(s.r.reason);
        EXPECT_NEAR(s.r.x[0], cost < 0.0 ? 0.9375e-9 : 0.8625e-9, 1e-15);
        EXPECT_EQ(s.r.optimality.starts, 1);
        EXPECT_EQ(s.r.optimality.reentries, 0);
        EXPECT_EQ(s.r.optimality.released_sides, cost < 0.0 ? 0 : 1);
        expect_outcome(s.r.row_sides, 1, 0, 0);
        // The labels are those of the caller's rows.
        const std::size_t row = cost < 0.0 ? 0 : 1;
        ASSERT_EQ(s.r.labels.state[1 + row], S::kNonbasic);
        EXPECT_EQ(s.r.labels.side[1 + row], Side::kLower);
        EXPECT_NEAR(s.r.shift[row], (cost < 0.0 ? 0.9375e-9 : -0.9375e-9) / 2.0, 1e-15);
    }
}

// The tests of the finished point read the sides before the move. The working row misses its own by
// 15/16 of the tolerance, and that times its price is what the last test adds up. By column it has
// no limit; with one scale it is too much at a price of 1000, where 100 tolerances are allowed.
TEST(KernelRowSides, AFinishedPointIsTestedAtTheSidesBeforeTheMove) {
    using hven::detail::cert::DualRule;
    for (const auto &[cost, rule] : {std::pair{-1.0, DualRule::kOneScale},
                                     {1.0, DualRule::kOneScale},
                                     {-1000.0, DualRule::kOneScale},
                                     {1000.0, DualRule::kOneScale},
                                     {-1000.0, DualRule::kOwnGradient},
                                     {1000.0, DualRule::kOwnGradient}}) {
        SCOPED_TRACE(cost);
        const bool passes = std::abs(cost) == 1.0 || rule == DualRule::kOwnGradient;
        const Outcome s = minimize_after_a_move(cost, {}, rule);
        expect_outcome(s.r.row_sides, 1, 0, 0);
        EXPECT_EQ(s.r.status, passes ? KernelStatus::kOptimal : KernelStatus::kInexact);
        EXPECT_EQ(s.r.reason, passes ? KernelReason::kNone : KernelReason::kComplementarity)
            << to_string(s.r.reason);
        ASSERT_TRUE(s.r.finished.has_value());
        const auto &caps = s.r.finished->caps;
        EXPECT_NEAR(caps.rows.violation_absolute, 0.9375e-9, 1e-15);
        EXPECT_NEAR(caps.complementarity.size, 0.9375e-9 * std::abs(cost), 1e-15 * std::abs(cost));
        EXPECT_NEAR(s.r.row_violation_abs, 0.9375e-9, 1e-15);
        EXPECT_EQ(s.r.rows_beyond_tol, 0);
        EXPECT_EQ(s.r.within_rounding_only, 0);
    }
}

TEST(KernelRowSides, ALostModeInTheOptimalityPhaseLeavesTheMoveUndecided) {
    bool changed = false;
    const Outcome s = minimize_after_a_move(1.0, [&](const TraceEvent &e) {
        if (e.kind == T::kOptimalityPhase) {
            changed = std::fesetround(FE_UPWARD) == 0;
        }
    });
    ASSERT_TRUE(changed);
    EXPECT_EQ(s.r.reason, KernelReason::kFpEnvironmentUnsupported);
    expect_outcome(s.r.row_sides, 0, 0, 1);
}

// ---- a row whose own sides cross --------------------------------------------------------------

constexpr Setting kAsTwo{.as_two = true};

// x in [-1, 1] and one row x with the sides l > u.
Qp crossed_row(double l, double u) { return Qp({{1.0}}, {{l, u}}, {{-1.0, 1.0}}); }

TEST(KernelCrossedRows, TheSidesMayCrossByTwiceTheTolerance) {
    for (const double gap : {0.5e-9, 1e-9, 1.5e-9, 1.99e-9}) {
        const Outcome s = solve(crossed_row(gap, 0.0), kAsTwo);
        ASSERT_EQ(s.r.status, KernelStatus::kFeasible) << gap;
        EXPECT_NEAR(s.r.x[0], 0.5 * gap, 1e-15);
        EXPECT_NEAR(s.r.row_violation_abs, 0.5 * gap, 1e-15);
        EXPECT_EQ(s.r.counters.bounds_snapped, 1);
        EXPECT_EQ(s.r.counters.bounds_opened, 0);
        EXPECT_EQ(s.r.row_sides.moved, 0);
        ASSERT_EQ(s.r.snapped.size(), 1U);
        EXPECT_NEAR(s.r.snapped[0].above_upper, 0.5 * gap, 1e-15);
        EXPECT_NEAR(s.r.snapped[0].below_lower, 0.5 * gap, 1e-15);
        // Without the rule a row is read like bounds of a variable.
        const Outcome without = solve(crossed_row(gap, 0.0));
        EXPECT_EQ(without.r.status,
                  gap <= 1e-9 ? KernelStatus::kFeasible : KernelStatus::kInfeasible);
    }
    const Outcome beyond = solve(crossed_row(2.01e-9, 0.0), kAsTwo);
    EXPECT_EQ(beyond.r.status, KernelStatus::kInfeasible);
    EXPECT_EQ(beyond.r.reason, KernelReason::kCrossedBounds);
    EXPECT_EQ(beyond.r.label, 1);
}

// ... and by no more, to the last bit.
TEST(KernelCrossedRows, TwiceTheToleranceIsTheLimit) {
    const double twice = 2.0 * 1e-9;
    for (const double gap : {std::nextafter(twice, 0.0), twice}) {
        for (const double sign : {1.0, -1.0}) {
            const Outcome s =
                solve(sign > 0.0 ? crossed_row(gap, 0.0) : crossed_row(0.0, -gap), kAsTwo);
            ASSERT_EQ(s.r.status, KernelStatus::kFeasible);
            EXPECT_EQ(s.r.x, (std::vector<double>{sign * 0.5 * gap}));
            EXPECT_EQ(s.r.row_violation_abs, 0.5 * gap);
        }
    }
    const Outcome beyond = solve(crossed_row(std::nextafter(twice, kInf), 0.0), kAsTwo);
    EXPECT_EQ(beyond.r.status, KernelStatus::kInfeasible);
    EXPECT_EQ(beyond.r.reason, KernelReason::kCrossedBounds);
}

// The bounds of a variable have no tolerance.
TEST(KernelCrossedRows, BoundsOfVariablesMayNot) {
    for (const double gap : {0.5e-9, 1e-9, 1.5e-9, 1.99e-9}) {
        const Qp q({{1.0}}, {{-1.0, 1.0}}, {{gap, 0.0}});
        const Outcome s = solve(q, kAsTwo);
        EXPECT_EQ(s.r.reason, gap <= 1e-9 ? KernelReason::kNone : KernelReason::kCrossedBounds);
    }
}

// One unit in the last place is no proof of infeasibility, however large it is. But a double meets
// both sides only as long as the unit is at most the tolerance: there is none in between.
TEST(KernelCrossedRows, OneUnitInTheLastPlaceIsNoContradiction) {
    for (const double b :
         {1e3, 1e7, 0x1p24 - 1.0, 0x1p24, 0x1p24 + 2.0, 1e8, 0x1p33 + 1.0, 0x1p40, 1e15, 0x1p60}) {
        const Outcome above =
            solve(Qp({{1.0}}, {{std::nextafter(b, kInf), b}}, {{0.0, 2.0 * b}}), kAsTwo);
        const double unit = std::nextafter(b, kInf) - b;
        const auto expect_end = [&](const KernelResult &r) {
            const bool met = unit <= 1e-9;
            EXPECT_EQ(r.status, met ? KernelStatus::kFeasible : KernelStatus::kNumericalError) << b;
            EXPECT_EQ(r.reason, met ? KernelReason::kNone : KernelReason::kFeasibilityUncertified)
                << b;
            EXPECT_EQ(r.within_rounding_only, met ? 0 : unit <= 1e-9 + 0x1p-53 * b ? 1 : -1) << b;
        };
        expect_end(above.r);
        const Outcome below =
            solve(Qp({{1.0}}, {{-b, std::nextafter(-b, -kInf)}}, {{-2.0 * b, 0.0}}), kAsTwo);
        expect_end(below.r);
    }
}

// x has the sides 0 and -0.5e-9 in one row and is at least v in another. The caller's side -0.5e-9
// decides, not the end 0 of the range.
TEST(KernelCrossedRows, TheCallersSidesDecide) {
    const auto at_least = [](double v) {
        return Qp({{1.0}, {1.0}}, {{0.0, -0.5e-9}, {v, kInf}}, {{-1.0, 1.0}});
    };
    for (const double v : {1.2e-9, 1.4e-9}) {
        const Outcome s = solve(at_least(v), kAsTwo);
        ASSERT_EQ(s.r.status, KernelStatus::kFeasible) << v;
        EXPECT_NEAR(s.r.x[0], v == 1.2e-9 ? 0.2625e-9 : 0.4375e-9, 1e-15);
        EXPECT_EQ(s.r.counters.bounds_opened, 1);
        EXPECT_EQ(s.r.row_sides.moved, 1);
    }
    // No point is within the tolerance of both.
    expect_undecided(solve(at_least(1.7e-9), kAsTwo));
}

// The first row crosses by half of the tolerance and is held at the value in between. The first
// variable stands at the value of its own pair, so the first row takes up what the second one
// leaves over. The tolerance around the value in between reaches further than the one around the
// caller's side, and phase 1 reaches a point that is 1.087 limits from that side.
TEST(KernelCrossedRows, AFeasibleEndIsWithinTheLimitOfBothSides) {
    const Qp q({{-4.0, -2.0}, {0.6, -1.2}},
               {{-0x1.9249ed849e524p+10, -0x1.9249ed849ed85p+10},
                {-0x1.e2796e713080bp+9, -0x1.e2796e713080bp+9}},
               {{0x1.73a3174270839p-3, 0x1.73a3173a3173ap-3}, {0.0, 1024.0}});
    // The check itself, on the end without the rule: the rows are read as the caller gave them.
    KernelOptions o;
    o.move_row_sides = false;
    o.crossed_rows_as_two = false;
    const KernelResult without = find_feasible_point(q.input(), {}, o);
    ASSERT_EQ(without.reason, KernelReason::kFeasibilityUncertified) << to_string(without.reason);
    EXPECT_EQ(without.within_rounding_only, -1);
    EXPECT_EQ(without.rows_beyond_tol, 0); // read at the value in between
    EXPECT_FALSE(hven::kernel_test::accepts(q.input(), without.x, without.snapped, true));

    for (const bool move : {false, true}) {
        const Outcome s = solve(q, {.move = move, .as_two = true});
        if (s.r.status == KernelStatus::kFeasible) {
            EXPECT_TRUE(hven::kernel_test::accepts(q.input(), s.r.x, s.r.snapped, true));
        }
        EXPECT_EQ(s.r.status, KernelStatus::kFeasible) << move;
    }
}

// The range of a row that crosses by more than the tolerance has points too far from one side.
TEST(KernelCrossedRows, ARowThatCrossesByMoreIsNotOpened) {
    const Qp q({{1.0}, {1000.0}}, {{0.0, -1.5e-9}, {-kInf, -0.95e-6}}, {{-1.0, 1.0}});
    const Outcome s = solve(q, kAsTwo);
    expect_undecided(s);
    EXPECT_EQ(s.r.counters.bounds_opened, 0);
    EXPECT_EQ(s.r.row_sides.moved, 1);
}

// x0 + x1 is at least 11 tolerances and the caller's upper side is 0: that is more than the margin
// of a proof. Against the end 1.5e-9 of the range it would be less.
TEST(KernelCrossedRows, AProofReadsTheCallersSides) {
    const Qp q({{1.0, 1.0}}, {{1.5e-9, 0.0}}, {{11e-9, 1.0}, {0.0, 1.0}});
    const Outcome s = solve(q, kAsTwo);
    ASSERT_EQ(s.r.status, KernelStatus::kInfeasible);
    EXPECT_EQ(s.r.reason, KernelReason::kFarkasCertificate);
    EXPECT_TRUE(q.proves_infeasible(s.r.multipliers));
}

TEST(KernelCrossedRows, RandomProblemsNearTheLimit) {
    hven::basis_test::Draw draw(hven::kernel_test::kLimitSeed);
    int crossed = 0;
    for (int c = 0; c < 6000; ++c) {
        const auto p = hven::kernel_test::next_limit_problem(draw, c);
        const KernelInput in = p.input();
        KernelOptions o;
        o.return_to_saved = c % 8 >= 4;
        o.crossed_rows_as_two = false;
        const KernelResult without = find_feasible_point(in, p.start, o);
        o.crossed_rows_as_two = true;
        const KernelResult with = find_feasible_point(in, p.start, o);
        ASSERT_EQ(end_defect(in, with, true), "") << c;
        if (with.reason == KernelReason::kFarkasCertificate) {
            ASSERT_TRUE(p.q.within(p.trust_radius)
                            .proves_infeasible(with.multipliers, in.feasibility_tolerance))
                << c;
        }
        bool any = false;
        for (std::size_t i = 0; i < in.row_lower.size(); ++i) {
            any = any || in.row_lower[i] > in.row_upper[i];
        }
        if (!any) {
            ASSERT_EQ(with.status, without.status) << c;
            ASSERT_EQ(with.x, without.x) << c;
            ASSERT_EQ(with.tolerance_lower, without.tolerance_lower) << c;
        }
        crossed += any ? 1 : 0;
    }
    EXPECT_GT(crossed, 200);
}

} // namespace

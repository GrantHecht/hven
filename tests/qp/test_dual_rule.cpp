// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// How large a multiplier of the wrong sign may be: what each phase of the QP kernel works to, and
// what the tests of a finished point accept. Every number that is compared was worked out by hand.

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <utility>
#include <vector>

#include <gtest/gtest.h>

#include <hven/detail/qp/dual_factors.h>
#include <hven/detail/qp/kernel/optimality_phase.h>

#include "qp/kernel_sets/ends.h"
#include "qp/support/dual_rule_problems.h"
#include "qp/support/kernel_test_support.h"
#include "qp/support/known_answers.h"

namespace {

using namespace hven::detail::kernel;
using hven::detail::cert::DualRule;
using hven::kernel_test::kInf;
using hven::kernel_test::Qp;
using Point = std::vector<double>;

using hven::dual_rule_test::Entry;
using hven::dual_rule_test::from;
using hven::dual_rule_test::Hessian;
using hven::dual_rule_test::kTol; // the optimality tolerance of every problem here
using hven::dual_rule_test::solve;

// ---- what each phase works to ------------------------------------------------------------------

// x0 + a x1 >= 1 with x0 at most 1/2: only x1 can meet the row, and its reduced cost is a / 2, the
// entry of the scaled row. Phase 1 works to ten times the tolerance.
TEST(DualTolerance, PhaseOneWorksToTenTimesTheTolerance) {
    for (const bool enters : {false, true}) {
        SCOPED_TRACE(enters);
        const double a = enters ? 0x1p-25 : 0x1p-26; // a / 2: 1.5e-8 and 7.5e-9
        const Qp q({{1.0, a}}, {{1.0, kInf}}, {{0.0, 0.5}, {0.0, 0x1p30}});
        KernelInput in = q.input();
        in.optimality_tolerance = kTol;
        std::vector<double> left;
        KernelOptions options;
        options.trace = [&](const TraceEvent &e) {
            if (e.kind == TraceKind::kSubtolerance) {
                left.push_back(e.value);
            }
        };
        const KernelResult r = find_feasible_point(in, {}, options);
        EXPECT_EQ(r.status == KernelStatus::kFeasible, enters);
        EXPECT_EQ(left, enters ? std::vector<double>{} : std::vector<double>{-0x1p-27});
    }
}

// min c x on [-1, 1] from 1, where the multiplier is c and has the wrong sign.
TEST(DualTolerance, WithOneScaleTheSecondPhaseWorksToTenTimesTheTolerance) {
    KernelOptions options;
    options.dual_rule = DualRule::kOneScale;
    for (const auto &[cost, released] : {std::pair{0x1p-27, false}, {0x1p-26, true}}) {
        SCOPED_TRACE(cost); // 7.5e-9 and 1.5e-8
        Qp q{{}, {}, {{-1.0, 1.0}}};
        q.cost = {cost};
        KernelInput in = q.input();
        in.optimality_tolerance = kTol;
        KernelStart start;
        start.kind = StartKind::kWarm;
        start.x = {1.0};
        start.labels.state = {LabelState::kNonbasic};
        start.labels.side = {NonbasicSide::kUpper};
        const KernelResult r = minimize(in, start, options);
        EXPECT_EQ(r.status, KernelStatus::kOptimal);
        EXPECT_EQ(r.x, Point{released ? -1.0 : 1.0});
        EXPECT_EQ(r.optimality.released, released ? 1 : 0);
    }
}

// ---- the tests of the finished point -----------------------------------------------------------

// min K b - s / 1000 with both in [0, 1], from 0. With one scale K hides that s should be 1.
TEST(DualRules, ALargeCostElsewhereHidesNoRelease) {
    Qp q{{}, {}, {{0.0, 1.0}, {0.0, 1.0}}};
    q.cost = {1e12, -1e-3};
    const Hessian none(2, {});
    EXPECT_EQ(solve(q, none, {}, DualRule::kOneScale).x, (Point{0.0, 0.0}));
    const KernelResult r = solve(q, none);
    EXPECT_EQ(r.status, KernelStatus::kOptimal) << to_string(r.reason);
    EXPECT_EQ(r.x, (Point{0.0, 1.0}));
    EXPECT_EQ(r.optimality.released, 1);
}

// min c x on [-1, 1] from 1: the loop works to m = 1e-9, the tests take 10 m.
TEST(DualRules, TheLoopWorksToTheToleranceItself) {
    for (const auto &[cost, released] : {std::pair{0.9e-9, false}, {1.1e-9, true}}) {
        SCOPED_TRACE(cost);
        Qp q{{}, {}, {{-1.0, 1.0}}};
        q.cost = {cost};
        KernelStart start = from({LabelState::kNonbasic}, {1.0});
        start.labels.side = {NonbasicSide::kUpper};
        const KernelResult r = solve(q, Hessian(1, {}), start);
        EXPECT_EQ(r.status, KernelStatus::kOptimal);
        EXPECT_EQ(r.x, Point{released ? -1.0 : 1.0});
    }
}

// min 1e6 b + (1e6 - 5e-4) s - 1e-6 q + s^2 / 2 + s q + q^2 with b + s = 1 and q in [0, 1]. At b =
// 1 the superbasic s has the multiplier -5e-4, within its limit of 1e-3, and q one of -1e-6, far
// beyond its own. q is released, its direction leads uphill off its bound, and the Newton step that
// this asks for is made although s is within its limit.
TEST(DualRules, AReleaseThatTurnsAsksForAStepWithinTheLimit) {
    Qp q{{{1.0, 1.0, 0.0}}, {{1.0, 1.0}}, {{-kInf, kInf}, {-kInf, kInf}, {0.0, 1.0}}};
    q.cost = {1e6, 1e6 - 5e-4, -1e-6};
    const Hessian h(3, {{1, 1, 1.0}, {1, 2, 1.0}, {2, 2, 2.0}});
    const KernelStart start = from(
        {LabelState::kBasic, LabelState::kSuperbasic, LabelState::kNonbasic, LabelState::kNonbasic},
        {1.0, 0.0, 0.0});
    const KernelResult r = solve(q, h, start);
    EXPECT_EQ(r.status, KernelStatus::kOptimal) << to_string(r.reason);
    EXPECT_NEAR(r.x[1], 5e-4, 1e-9);
    EXPECT_EQ(r.x[2], 0.0);
    EXPECT_EQ(r.optimality.releases_turned, 1);
}

// min c'x with u >= 0 or u = 0, u + v + e f >= 0, u and v at most 1, f fixed at 0; from 0, where
// the rows hold u and v with the multipliers y0 and y1. A row is released if the ones that lose
// their multiplier have more than m in a column together, and it more than its part of m. A row
// with equal sides loses none, and the column of f has no limit.
TEST(DualRules, WhatTheRowsHaveInAColumnTogetherDecides) {
    struct Case {
        double y0, y1;
        bool equal;
        double e;
        bool released;
    };
    for (const Case &c :
         {Case{-0.1e-9, -0.7e-9, false, 0.0, false}, Case{-0.6e-9, -0.7e-9, false, 0.0, true},
          Case{-0.1e-9, -1.1e-9, false, 0.0, true}, Case{-1.0, -0.7e-9, true, 0.0, false},
          Case{0.0, -0.7e-9, true, 10.0, false}, Case{0.0, -1.1e-9, true, 10.0, true}}) {
        SCOPED_TRACE(c.y0);
        SCOPED_TRACE(c.y1);
        Qp q{{{1.0, 0.0, 0.0}, {1.0, 1.0, c.e}},
             {{0.0, c.equal ? 0.0 : kInf}, {0.0, kInf}},
             {{-kInf, 1.0}, {-kInf, 1.0}, {0.0, 0.0}}};
        q.cost = {c.y0 + c.y1, c.y1, 0.0};
        const KernelResult r =
            solve(q, Hessian(3, {}),
                  from({LabelState::kBasic, LabelState::kBasic, LabelState::kNonbasic,
                        LabelState::kNonbasic, LabelState::kNonbasic},
                       {0.0, 0.0, 0.0}));
        EXPECT_EQ(r.status, KernelStatus::kOptimal) << to_string(r.reason);
        EXPECT_EQ(r.optimality.released > 0, c.released);
        EXPECT_EQ(r.x == Point(3, 0.0), !c.released);
    }
}

// Rows b0 + q = 0 and b1 + q = 0 with the costs K and -K: the multipliers cancel in the column of
// q, whose cost is all that is left of them. K = 1e8, so F_q = 6.7e-8. min -d q on [0, 1], from 0.
// Three columns, the last one q.
struct CancellingRows {
    static Qp problem(double cost) {
        Qp q{{{1.0, 0.0, 1.0}, {0.0, 1.0, 1.0}},
             {{0.0, 0.0}, {0.0, 0.0}},
             {{-kInf, kInf}, {-kInf, kInf}, {0.0, 1.0}}};
        q.cost = {1e8, -1e8, cost};
        return q;
    }
    static KernelStart start(LabelState where, double value) {
        return from({LabelState::kBasic, LabelState::kBasic, where, LabelState::kNonbasic,
                     LabelState::kNonbasic},
                    {-value, -value, value});
    }
};

// No sign can be certified below the rounding. Within 10 m_q + F_q the label is given up, also
// above 10 m_q. The end is refused for the exact residual 4e-8, which is beyond 10 m_q = 1e-8, and
// not for the open sign.
TEST(DualRules, AnOpenSignWithinTheLimitIsNoReasonAgainstAnEnd) {
    const KernelResult r = solve(CancellingRows::problem(-4e-8), Hessian(3, {}),
                                 CancellingRows::start(LabelState::kNonbasic, 0.0));
    EXPECT_EQ(r.status, KernelStatus::kInexact);
    EXPECT_EQ(r.reason, KernelReason::kStationarity);
    EXPECT_EQ(r.x[2], 0.0);
    EXPECT_GT(r.optimality.undecided_column_solves, 0);
    EXPECT_EQ(r.reduced.stops_no_sign, 0);
    ASSERT_TRUE(r.finished.has_value());
    EXPECT_TRUE(r.finished->caps.stationarity.exact);
}

// q is superbasic, and its multiplier 4e-8 is above m_q and below m_q + F_q: no step can be told
// from rounding. Without a step the exact residual stays beyond 10 m_q = 1e-8, and the end is not
// optimal.
TEST(DualRules, ANewtonStepIsMadeBeyondTheRoundingOnly) {
    for (const auto &[d, steps] : {std::pair{4e-8, 0}, {8e-8, 1}}) {
        SCOPED_TRACE(d);
        const KernelResult r = solve(CancellingRows::problem(-0.5 + d), Hessian(3, {{2, 2, 1.0}}),
                                     CancellingRows::start(LabelState::kSuperbasic, 0.5));
        EXPECT_EQ(r.reduced.newton_directions, steps);
        EXPECT_EQ(r.x[2] == 0.5, steps == 0);
        EXPECT_EQ(r.status, steps == 0 ? KernelStatus::kInexact : KernelStatus::kOptimal);
        EXPECT_EQ(r.reason, steps == 0 ? KernelReason::kStationarity : KernelReason::kNone);
    }
}

// x1 is held at the start: its curvature 2^-60 is too small beside that of x0. In units of its own
// it is not, so with a multiplier up to 10 m it gets a place without a move first. Above that it is
// not asked, and is released.
TEST(DualRules, AHeldLabelWithinTheLargerLimitIsAskedForAPlace) {
    for (const auto &[d, joins] : {std::pair{5e-9, 1}, {5e-8, 0}}) {
        SCOPED_TRACE(d);
        Qp q{{}, {}, {{-1.0, 1.0}, {-1.0, 1.0}}};
        q.cost = {0.0, d};
        const KernelResult r =
            solve(q, Hessian(2, {{0, 0, 1.0}, {1, 1, 0x1p-60}}),
                  from({LabelState::kSuperbasic, LabelState::kSuperbasic}, {0.0, 0.0}));
        EXPECT_EQ(r.status, KernelStatus::kOptimal) << to_string(r.reason);
        EXPECT_EQ(r.x, (Point{0.0, -1.0}));
        EXPECT_EQ(r.reduced.thawed, joins);
        EXPECT_EQ(r.reduced.thaw_refused_pivot, 0);
        EXPECT_EQ(r.optimality.released_held, 1 - joins);
    }
}

// The same where the place is refused. The factor has x1, and the curvature that this leaves for x0
// is 2^-47 of its own, which no unit changes. x1 makes its step to -d, and x0 has the multiplier -d
// then. Within 10 m the point passes with it and it stays; beyond, it is released, up to its side.
TEST(DualRules, AHeldLabelWithinTheLargerLimitCanBeRefusedAPlace) {
    for (const auto &[d, stays] : {std::pair{5e-9, true}, {5e-8, false}}) {
        SCOPED_TRACE(d);
        Qp q{{}, {}, {{-2.0, 2.0}, {-1.0, 1.0}}};
        q.cost = {0.0, d};
        const KernelResult r =
            solve(q, Hessian(2, {{0, 0, 1.0}, {0, 1, 1.0}, {1, 1, 1.0 + 0x1p-47}}),
                  from({LabelState::kSuperbasic, LabelState::kSuperbasic}, {0.0, 0.0}));
        EXPECT_EQ(r.status, KernelStatus::kOptimal) << to_string(r.reason);
        EXPECT_EQ(r.x[0], stays ? 0.0 : 1.0);
        EXPECT_NEAR(r.x[1], stays ? -d : -1.0, 1e-20);
        EXPECT_EQ(r.reduced.thaw_refused_pivot, stays ? 1 : 0);
        EXPECT_EQ(r.reduced.held_by_refusal > 0, stays);
        EXPECT_EQ(r.reduced.thawed, 0);
        EXPECT_EQ(r.optimality.released_held, stays ? 0 : 1);
    }
}

// Problems with a known answer: nothing false is said under the rules by column, and few answers
// are lost against the one scale. The ends under the one scale are counted and not judged: the
// checks of support/exact_terminal.h read a limit for each column.
TEST(DualRules, OnKnownProblemsNoEndIsWrong) {
    namespace known = hven::known_answers;
    int answered = 0;
    int lost = 0;
    for (const known::Family family : known::kFamilies) {
        for (const known::Truth truth : known::kTruths) {
            for (int k = 0; k < 60; ++k) {
                SCOPED_TRACE(k);
                SCOPED_TRACE(known::name_of(truth));
                SCOPED_TRACE(known::name_of(family));
                const known::Problem p = known::make_problem(family, truth, k);
                const known::Stored stored(p);
                const auto claim = [&](DualRule rule, KernelResult &r) {
                    KernelOptions options;
                    options.dual_rule = rule;
                    r = minimize(stored.input(), KernelStart{}, options);
                    return hven::kernel_sets::claim_of(r);
                };
                KernelResult r;
                const bool before = claim(DualRule::kOneScale, r) != known::Claim::kNone;
                const known::Claim now = claim(DualRule::kOwnGradient, r);
                answered += before ? 1 : 0;
                lost += before && now == known::Claim::kNone ? 1 : 0;
                const known::Judgement what = known::judge(p, known::check_certificate(p), now, r.x,
                                                           {}, hven::kernel_sets::report_of(r))
                                                  .what;
                EXPECT_TRUE(what == known::Judgement::kRight ||
                            what == known::Judgement::kNoAnswer ||
                            what == known::Judgement::kOptimalExplained ||
                            what == known::Judgement::kOptimalLocally)
                    << known::name_of(what);
                const auto read = hven::kernel_sets::check_end(stored.input(), r);
                EXPECT_EQ(read ? read->false_word : "", "");
            }
        }
    }
    RecordProperty("answered", answered);
    RecordProperty("lost", lost);
    EXPECT_LE(lost, answered / 50);
}

// Random convex problems: wherever the kernel says optimal, each column is within its own limit.
// The allowance for the sums in double here is far more than their rounding.
TEST(DualRules, OptimalHoldsColumnByColumn) {
    hven::basis_test::Draw draw(20261227);
    int optimal = 0;
    for (int c = 0; c < 400; ++c) {
        SCOPED_TRACE(c);
        const std::size_t n = 2 + static_cast<std::size_t>(draw.below(4));
        const std::size_t m = static_cast<std::size_t>(draw.below(4));
        const auto entry = [&] { return static_cast<double>(draw.below(7)) - 3.0; };
        std::vector<Point> rows(m, Point(n));
        std::vector<Qp::Sides> sides;
        std::vector<Qp::Sides> box;
        for (Point &row : rows) {
            for (double &v : row) {
                v = entry();
            }
            const double low = -1.0 - static_cast<double>(draw.below(4));
            sides.push_back({low, draw.below(3) == 0 ? kInf : low + 4.0});
        }
        for (std::size_t j = 0; j < n; ++j) {
            box.push_back({-2.0, 3.0});
        }
        Qp q(rows, sides, box);
        std::vector<Entry> entries;
        for (std::size_t j = 0; j < n; ++j) {
            q.cost[j] = std::ldexp(entry(), static_cast<int>(draw.below(30)) - 5);
            entries.push_back(
                {static_cast<int>(j), static_cast<int>(j), static_cast<double>(draw.below(3))});
        }
        const Hessian h(static_cast<int>(n), entries);
        const KernelResult r = solve(q, h);
        if (r.status != KernelStatus::kOptimal) {
            continue;
        }
        ++optimal;
        for (std::size_t j = 0; j < n; ++j) {
            const double g = q.cost[j] + entries[j].value * r.x[j];
            double w = g;
            double size = std::abs(g);
            for (std::size_t i = 0; i < m; ++i) {
                w -= rows[i][j] * r.row_multipliers[i];
                size += std::abs(rows[i][j] * r.row_multipliers[i]);
            }
            const double wrong = r.x[j] == -2.0  ? std::max(0.0, -w)
                                 : r.x[j] == 3.0 ? std::max(0.0, w)
                                                 : std::abs(w);
            EXPECT_LE(wrong, 10.0 * kTol * std::max(1.0, std::abs(g)) + 1e-14 * size) << j;
        }
        for (std::size_t i = 0; i < m; ++i) {
            const double y = r.row_multipliers[i];
            double activity = 0.0;
            for (std::size_t j = 0; j < n; ++j) {
                activity += rows[i][j] * r.x[j];
            }
            if (y != 0.0) {
                EXPECT_NEAR(activity, y > 0.0 ? sides[i].lower : sides[i].upper, 2e-9) << i;
            }
        }
    }
    EXPECT_GT(optimal, 350);
}

} // namespace

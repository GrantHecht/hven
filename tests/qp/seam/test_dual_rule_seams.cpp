// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// The rules by column (dual_limits.h) in the optimality phase, where no known input leads to the
// place: a release that is refused, a descent without a certificate, a Newton step after others.
// Scripted through OptimalityPhaseSeam.

#include <algorithm>
#include <span>
#include <utility>
#include <vector>

#include <gtest/gtest.h>

#include <hven/detail/qp/kernel/feasibility_kernel_seam.h>
#include <hven/detail/qp/kernel/optimality_phase.h>
#include <hven/detail/qp/kernel/optimality_phase_seam.h>

#include "qp/support/dual_rule_problems.h"
#include "qp/support/kernel_test_support.h"

namespace {

using namespace hven::detail::kernel;
namespace hc = hven::detail::cert;
using hven::dual_rule_test::from;
using hven::dual_rule_test::Hessian;
using hven::dual_rule_test::solve;
using hven::kernel_test::kInf;
using hven::kernel_test::Qp;
using Phase = hven::detail::testing::OptimalityPhaseSeam;
using Point = std::vector<double>;

class DualRuleSeams : public ::testing::Test {
  protected:
    void SetUp() override { Phase::reset(); }
    void TearDown() override { Phase::reset(); }
    // No step has a certificate, whichever way it is read.
    static void refuse_descent() {
        Phase::refuses_descent = [](bool) { return true; };
        Phase::on_change = [](hc::ObjectiveChange &c, hc::Index) { c.falls = false; };
    }
};

// min -d x on [0, 1] from 0, and the release of x is refused. Between m and 10 m the end would pass
// with it, so it calls for no second chance and is no cause of the end.
TEST_F(DualRuleSeams, ARefusedLabelWithinTheLargerLimitIsNoReasonAgainstAnEnd) {
    for (const auto &[d, beyond] : {std::pair{5e-9, false}, {5e-8, true}}) {
        SCOPED_TRACE(d);
        Phase::refuses = [](hc::Index) { return true; };
        Qp q{{}, {}, {{0.0, 1.0}}};
        q.cost = {-d};
        const KernelResult r = solve(q, Hessian(1, {}), from({LabelState::kNonbasic}, {0.0}));
        EXPECT_GT(r.optimality.releases_refused, 0);
        EXPECT_EQ(r.optimality.second_ledgers, beyond ? 1 : 0);
        EXPECT_EQ(r.reduced.stops_passed_over, beyond ? 1 : 0);
        EXPECT_EQ(r.status, beyond ? KernelStatus::kInexact : KernelStatus::kOptimal);
        EXPECT_EQ(r.x, Point{0.0});
    }
}

// min c_u u + c_v v over the working row u + v >= 0 at 0, with v <= 1 basic and u in [0, 1]
// nonbasic: y = c_v < 0 and d_u = c_u - c_v. All releases are refused. The end gives the row the
// multiplier 0, and then u has d_u + y = c_u. Each of the two alone is within 10 m.
struct Together {
    double c_u, c_v;
    bool end; // what is left in the column of u is within 10 m
};
constexpr Together kTogether[] = {
    {-18e-9, -9e-9, false},
    {-9e-9, -4e-9, true},
    {0.0, -9e-9, true}, // d_u = 9e-9 has the right sign and does not count
    {-9.5e-9, -0.6e-9, true},
};
TEST_F(DualRuleSeams, ALabelAndTheRowsOfItsColumnCountTogether) {
    for (const Together &c : kTogether) {
        SCOPED_TRACE(c.c_u);
        Phase::refuses = [](hc::Index) { return true; };
        // The third column, with equal sides, has 1e6 times the entry and no test.
        Qp q{{{1.0, 1.0, 1e6}}, {{0.0, kInf}}, {{0.0, 1.0}, {-kInf, 1.0}, {0.0, 0.0}}};
        q.cost = {c.c_u, c.c_v, 0.0};
        const KernelResult r = solve(q, Hessian(3, {}),
                                     from({LabelState::kNonbasic, LabelState::kBasic,
                                           LabelState::kNonbasic, LabelState::kNonbasic},
                                          {0.0, 0.0, 0.0}));
        EXPECT_EQ(r.status, c.end ? KernelStatus::kOptimal : KernelStatus::kInexact);
        EXPECT_EQ(r.optimality.second_ledgers, c.end ? 0 : 1);
        EXPECT_EQ(r.reduced.stops_passed_over, c.end ? 0 : 1);
        EXPECT_EQ(r.x, (Point{0.0, 0.0, 0.0}));
    }
}

// Open signs count in the same way. Both multipliers are -9e-9 and off by 12e-9, which the bound of
// their error says too, and the second solve makes nothing better. No release is refused.
TEST_F(DualRuleSeams, OpenSignsCountTogetherToo) {
    Phase::on_multipliers = [](std::span<double> pi, bool) { pi[0] = -18e-9; }; // stored entry 1/2
    Phase::on_refinement = [](std::span<double> pi) { pi[0] = 1.0; };
    Qp q{{{1.0, 1.0}}, {{0.0, kInf}}, {{0.0, 1.0}, {-kInf, 1.0}}};
    q.cost = {-18e-9, -21e-9};
    const KernelResult r =
        solve(q, Hessian(2, {}),
              from({LabelState::kNonbasic, LabelState::kBasic, LabelState::kNonbasic}, {0.0, 0.0}));
    EXPECT_EQ(r.optimality.released, 0);
    EXPECT_EQ(r.reduced.stops_no_sign, 1);
    EXPECT_EQ(r.status, KernelStatus::kInexact);
}

// A row counts only in a column that it helps to fail. The basic v is off by 2e-8 either way,
// because the solve for the multipliers is, and the row u + a v >= 0 with -2e-9 has nothing to do
// with it if a is small. Its release is refused, and then no second chance is taken for it.
TEST_F(DualRuleSeams, ARowIsNotToBlameForAColumnInWhichItHasNoShare) {
    for (const double a : {1e-3, 1.0}) {
        for (const double off : {2e-8, -2e-8}) {
            SCOPED_TRACE(a);
            SCOPED_TRACE(off);
            Phase::refuses = [](hc::Index) { return true; };
            Phase::on_multipliers = [&](std::span<double> pi, bool) {
                pi[1] += 2.0 * off;
            }; // stored entry 1/2
            Phase::on_refinement = [](std::span<double> pi) { pi[1] = 100.0; };
            Qp q{
                {{1.0, a}, {0.0, 1.0}}, {{0.0, kInf}, {0.0, kInf}}, {{-kInf, kInf}, {-kInf, kInf}}};
            q.cost = {-2e-9, 1.0};
            const KernelResult r = solve(q, Hessian(2, {}),
                                         from({LabelState::kBasic, LabelState::kBasic,
                                               LabelState::kNonbasic, LabelState::kNonbasic},
                                              {0.0, 0.0}));
            EXPECT_GT(r.optimality.releases_refused, 0);
            EXPECT_EQ(r.optimality.second_ledgers, a == 1.0 ? 1 : 0);
            EXPECT_EQ(r.status, KernelStatus::kInexact);
            EXPECT_EQ(r.reason, KernelReason::kStationarity) << to_string(r.reason);
        }
    }
}

// The first of them again, the releases refused only until the second chance: it is taken, and
// leads to the optimum.
TEST_F(DualRuleSeams, WhatCountsTogetherIsWorthTheSecondChance) {
    int asked = 0;
    Phase::refuses = [&](hc::Index) { return ++asked <= 2; };
    Qp q{{{1.0, 1.0}}, {{0.0, kInf}}, {{0.0, 1.0}, {-kInf, 1.0}}};
    q.cost = {-18e-9, -9e-9};
    const KernelResult r =
        solve(q, Hessian(2, {}),
              from({LabelState::kNonbasic, LabelState::kBasic, LabelState::kNonbasic}, {0.0, 0.0}));
    EXPECT_EQ(r.optimality.second_ledgers, 1);
    EXPECT_EQ(r.x, (Point{1.0, 1.0}));
    EXPECT_EQ(r.status, KernelStatus::kOptimal) << to_string(r.reason);
}

// Rows -1 <= u <= 1 and u + v >= 0 at 0, the slack of the first one superbasic with the multiplier
// 2e-9 and the second one working with -0.9e-9. Both count in the column of u, 2.9e-9 > m. The
// Newton step on the first slack has no certificate, once. Then the second row has to be released,
// although it has less than half of the sum: it is above m / 2.
TEST_F(DualRuleSeams, ARowIsNotHiddenByALargerOne) {
    Qp q{{{1.0, 0.0}, {1.0, 1.0}}, {{-1.0, 1.0}, {0.0, kInf}}, {{-kInf, kInf}, {-kInf, 1.0}}};
    q.cost = {2e-9 - 0.9e-9, -0.9e-9};
    int asked = 0;
    Phase::refuses_descent = [&](bool) { return asked < 1; };
    Phase::on_change = [&](hc::ObjectiveChange &c, hc::Index) {
        c.falls = c.falls && asked > 0;
        ++asked;
    };
    const KernelResult r = solve(q, Hessian(2, {{0, 0, 1.0}}),
                                 from({LabelState::kBasic, LabelState::kBasic,
                                       LabelState::kSuperbasic, LabelState::kNonbasic},
                                      {0.0, 0.0}));
    EXPECT_GT(asked, 0);
    EXPECT_EQ(r.reduced.stationary_kept, 1);
    EXPECT_EQ(r.optimality.released_sides, 1);
    EXPECT_EQ(r.x[1], 1.0);
    EXPECT_EQ(r.status, KernelStatus::kOptimal) << to_string(r.reason);
}

// The slack of -1 <= u <= 1 is superbasic with the multiplier 1e-6, and two working rows have one
// of the wrong sign in the column of u as well. If the largest quotient was 2.5 times as large
// before the last step, it has been halved, whatever the number of rows that share the limit.
TEST_F(DualRuleSeams, TheNumberOfRowsHasNoPartInTheHalvingTest) {
    Qp q{{{1.0, 0.0, 0.0}, {1.0, 1.0, 0.0}, {1.0, 0.0, 1.0}},
         {{-1.0, 1.0}, {0.0, kInf}, {0.0, kInf}},
         {{-kInf, kInf}, {-kInf, 1.0}, {-kInf, 1.0}}};
    q.cost = {1e-6 - 1.8e-9, -0.9e-9, -0.9e-9};
    const KernelStart start =
        from({LabelState::kBasic, LabelState::kBasic, LabelState::kBasic, LabelState::kSuperbasic,
              LabelState::kNonbasic, LabelState::kNonbasic},
             {0.0, 0.0, 0.0});
    for (const auto &[before, halved] : {std::pair{2.5e3, true}, {1.5e3, false}, {kInf, false}}) {
        SCOPED_TRACE(before);
        Phase::is_late = [n = 0]() mutable { return ++n == 1; };
        Phase::late_size = before; // 1e-6 is 1000 m
        const KernelResult r = solve(q, Hessian(3, {{0, 0, 1.0}}), start);
        EXPECT_EQ(r.reduced.newton_not_halved, halved ? 0 : 1);
        EXPECT_EQ(r.status, KernelStatus::kOptimal) << to_string(r.reason);
    }
    // With one scale the size itself is compared, and an infinite one counts as halved.
    Phase::is_late = [n = 0]() mutable { return ++n == 1; };
    Phase::late_size = kInf;
    EXPECT_EQ(solve(q, Hessian(3, {{0, 0, 1.0}}), start, hc::DualRule::kOneScale)
                  .reduced.newton_not_halved,
              0);
}

// A released label whose descent has no certificate: up to 10 m it is one that has nothing to gain,
// and beyond that the end is an error.
TEST_F(DualRuleSeams, ASlopeWithinTheLargerLimitIsNoError) {
    for (const auto &[d, within] : {std::pair{5e-9, true}, {5e-8, false}}) {
        SCOPED_TRACE(d);
        refuse_descent();
        Qp q{{}, {}, {{0.0, 1.0}}};
        q.cost = {-d};
        const KernelResult r =
            solve(q, Hessian(1, {{0, 0, 1.0}}), from({LabelState::kNonbasic}, {0.0}));
        EXPECT_EQ(r.reason == KernelReason::kDescentUncertified, !within) << to_string(r.reason);
        EXPECT_EQ(r.reduced.joined, within ? 1 : 0);
    }
}

// The same for the slack of the row 1024 x >= 0, measured where it counts, in the column of x: d is
// what it has there, whatever the unit of the row. The second column, with ten times the entry, has
// equal sides and no limit.
TEST_F(DualRuleSeams, TheSlopeOfASlackIsMeasuredInTheColumnsOfItsRow) {
    for (const double unit : {1024.0, 1.0, 0x1p-10}) {
        for (const auto &[d, within] : {std::pair{5e-9, true}, {5e-8, false}}) {
            SCOPED_TRACE(unit);
            SCOPED_TRACE(d);
            refuse_descent();
            Qp q{{{unit, 10.0 * unit}}, {{0.0, kInf}}, {{-kInf, 1.0}, {0.0, 0.0}}};
            q.cost = {-d, 0.0};
            const KernelResult r =
                solve(q, Hessian(2, {{0, 0, 1.0}}),
                      from({LabelState::kBasic, LabelState::kNonbasic, LabelState::kNonbasic},
                           {0.0, 0.0}));
            EXPECT_EQ(r.reason == KernelReason::kDescentUncertified, !within)
                << to_string(r.reason);
        }
    }
}

// A Newton step without a certificate is given up if the multiplier of each label that it moves is
// within the limit of that label. Its slope, d^2 / M for one with the curvature M, says nothing:
// with M = 1 that of 7e-5 is below 10 m, and with M = 2^-30 that of 5e-9 is above.
TEST_F(DualRuleSeams, ANewtonStepWithinTheLargerLimitIsNoError) {
    struct Case {
        double curvature, d;
        bool within;
    };
    for (const Case &c : {Case{1.0, 5e-9, true}, Case{1.0, 7e-5, false}, Case{0x1p-30, 5e-9, true},
                          Case{0x1p-30, 5e-8, false}}) {
        SCOPED_TRACE(c.curvature);
        SCOPED_TRACE(c.d);
        refuse_descent();
        Qp q{{}, {}, {{-100.0, 100.0}}};
        q.cost = {-0.5 * c.curvature - c.d};
        const KernelResult r =
            solve(q, Hessian(1, {{0, 0, c.curvature}}), from({LabelState::kSuperbasic}, {0.5}));
        EXPECT_EQ(r.reduced.newton_directions, 1);
        EXPECT_EQ(r.reduced.stops_no_descent, c.within ? 0 : 1);
        EXPECT_EQ(r.reduced.stationary_kept, c.within ? 1 : 0);
        EXPECT_EQ(r.status, c.within ? KernelStatus::kOptimal : KernelStatus::kInexact);
        EXPECT_EQ(r.reason, c.within ? KernelReason::kNone : KernelReason::kStationarity);
    }
}

// Two labels: the step is needed if one of them is beyond its limit, whichever it is.
TEST_F(DualRuleSeams, ANewtonStepIsGivenUpOnlyIfNoLabelNeedsIt) {
    for (const auto &[first, second] : {std::pair{5e-9, 5e-9}, {5e-9, 5e-8}, {5e-8, 5e-9}}) {
        SCOPED_TRACE(first);
        SCOPED_TRACE(second);
        refuse_descent();
        Qp q{{}, {}, {{-10.0, 10.0}, {-10.0, 10.0}}};
        q.cost = {-first, -second};
        const KernelResult r =
            solve(q, Hessian(2, {{0, 0, 1.0}, {1, 1, 1.0}}),
                  from({LabelState::kSuperbasic, LabelState::kSuperbasic}, {0.0, 0.0}));
        const bool within = std::max(first, second) < 1e-8;
        EXPECT_EQ(r.reduced.stationary_kept, within ? 1 : 0);
        EXPECT_EQ(r.reduced.stops_no_descent, within ? 0 : 1);
    }
}

// min -(1000 + d) q + p^2 / 2 - p q + q^2 with p in [-1, 1000] superbasic, from 0. q is released
// with the multiplier -1000 and takes p along to 1000, where q = 1000 and its gradient is -d. The
// descent from there has no certificate. The limit is 10 m of this gradient, 1e-8, and not 1e-5 of
// the one with which q was released.
TEST_F(DualRuleSeams, TheLimitIsThatOfThePresentGradient) {
    for (const auto &[d, within] : {std::pair{5e-9, true}, {5e-8, false}}) {
        SCOPED_TRACE(d);
        int asked = 0;
        Phase::refuses_descent = [&](bool) { return ++asked > 1; };
        Phase::on_change = [&](hc::ObjectiveChange &c, hc::Index) { c.falls = false; };
        Qp q{{}, {}, {{-1.0, 1000.0}, {0.0, 1e4}}};
        q.cost = {0.0, -1000.0 - d};
        const KernelResult r =
            solve(q, Hessian(2, {{0, 0, 1.0}, {1, 0, -1.0}, {1, 1, 2.0}}),
                  from({LabelState::kSuperbasic, LabelState::kNonbasic}, {0.0, 0.0}));
        EXPECT_GT(asked, 1);
        EXPECT_EQ(r.x, (Point{1000.0, 1000.0}));
        EXPECT_EQ(r.reason == KernelReason::kDescentUncertified, !within) << to_string(r.reason);
    }
}

// Rows u >= 1e8 and u + v >= 1e8 with the multipliers 1 and -0.7e-9. The second one has less than m
// in every column and stays. But if u is one double above 1e8, within the rounding that the row
// test allows and beyond the tolerance, the first row counts among those that may lose their
// multiplier, and the second one is released.
TEST_F(DualRuleSeams, ARowBeyondTheToleranceFromItsSideCounts) {
    using Before = hven::detail::testing::FeasibilityKernelSeam;
    for (const double off : {0.0, 0x1p-26}) {
        SCOPED_TRACE(off);
        Before::after_phase0 = [&](std::span<double> x) {
            x[0] += off;
            x[1] -= off;
        };
        Qp q{{{1.0, 0.0}, {1.0, 1.0}}, {{1e8, kInf}, {1e8, kInf}}, {{-kInf, kInf}, {-kInf, 1.0}}};
        q.cost = {1.0 - 0.7e-9, -0.7e-9};
        const KernelResult r = solve(q, Hessian(2, {}),
                                     from({LabelState::kBasic, LabelState::kBasic,
                                           LabelState::kNonbasic, LabelState::kNonbasic},
                                          {1e8, 0.0}));
        Before::after_phase0 = nullptr;
        EXPECT_EQ(r.x[1], off == 0.0 ? 0.0 : 1.0);
        EXPECT_EQ(r.optimality.released_sides, off == 0.0 ? 0 : 1);
        EXPECT_EQ(r.status, KernelStatus::kOptimal) << to_string(r.reason);
    }
}

// Rows b0 + q = 0 and b1 + q = 0 with the costs 1e6 and -1e6 and min -d q on [0, 1], from 0, where
// the release of q is refused: F_q = 6.7e-10. Between 10 m and 10 m + F_q the loop gives the label
// up, and the test in double refuses the point. That is counted.
TEST_F(DualRuleSeams, AnEndRefusedBetweenTheTwoLimitsIsCounted) {
    struct Case {
        double d;
        bool passes, counts;
    };
    for (const Case &c :
         {Case{0.97e-8, true, false}, Case{1.03e-8, false, true}, Case{1.2e-8, false, false}}) {
        SCOPED_TRACE(c.d);
        Phase::refuses = [](hc::Index) { return true; };
        Qp q{{{1.0, 0.0, 1.0}, {0.0, 1.0, 1.0}},
             {{0.0, 0.0}, {0.0, 0.0}},
             {{-kInf, kInf}, {-kInf, kInf}, {0.0, 1.0}}};
        q.cost = {1e6, -1e6, -c.d};
        const KernelStart start =
            from({LabelState::kBasic, LabelState::kBasic, LabelState::kNonbasic,
                  LabelState::kNonbasic, LabelState::kNonbasic},
                 {0.0, 0.0, 0.0});
        KernelResult r = solve(q, Hessian(3, {}), start);
        EXPECT_EQ(r.status, c.passes ? KernelStatus::kOptimal : KernelStatus::kInexact);
        EXPECT_EQ(r.optimality.ends_beyond_exact_limit, c.counts ? 1 : 0);
        EXPECT_EQ(r.reduced.stops_passed_over, c.passes || c.counts ? 0 : 1);
        // Not if a row fails as well.
        Phase::on_caps = [](hc::TerminalCaps &caps) { caps.rows.holds = false; };
        r = solve(q, Hessian(3, {}), start);
        EXPECT_EQ(r.optimality.ends_beyond_exact_limit, 0);
        Phase::on_caps = nullptr;
    }
}

// min 1e6 x + z with x + z = 1 and z in [0, 1], x basic: y = 1e6. The first solve is said to be off
// by 1e-2, ten times the limit of x. The second one repairs it, but what it gives is taken only if
// it comes nearer.
TEST_F(DualRuleSeams, AMultiplierThatMissesIsRefinedOnce) {
    Qp q{{{1.0, 1.0}}, {{1.0, 1.0}}, {{-kInf, kInf}, {0.0, 1.0}}};
    q.cost = {1e6, 1.1e6};
    const Hessian none(2, {});
    const KernelStart start =
        from({LabelState::kBasic, LabelState::kNonbasic, LabelState::kNonbasic}, {1.0, 0.0});
    KernelResult r = solve(q, none, start);
    EXPECT_EQ(r.optimality.multiplier_refinements, 0);
    EXPECT_EQ(r.row_multipliers, Point{1e6});
    for (const double off : {0.0, 1e-4, 0.5}) { // of the second one
        SCOPED_TRACE(off);
        int solves = 0;
        double unit = 0.0;
        Phase::on_multipliers = [&](std::span<double> pi, bool) {
            unit = pi[0] / 1e6; // the row is scaled
            pi[0] += 1e-2 * unit;
            ++solves;
        };
        Phase::on_refinement = [&](std::span<double> pi) { pi[0] += off * unit; };
        r = solve(q, none, start);
        EXPECT_EQ(r.optimality.multiplier_refinements, solves);
        EXPECT_EQ(r.optimality.refinements_kept, off < 0.5 ? solves : 0);
        EXPECT_NEAR(r.row_multipliers.at(0), 1e6 + (off < 0.5 ? off : 1e-2), 1e-8);
        EXPECT_EQ(r.status, off < 0.5 ? KernelStatus::kOptimal : KernelStatus::kInexact);
    }
    // Within the limit of 1e-3 nothing is solved a second time.
    Phase::on_multipliers = [&](std::span<double> pi, bool) { pi[0] += 0.9e-3 * (pi[0] / 1e6); };
    EXPECT_EQ(solve(q, none, start).optimality.multiplier_refinements, 0);
    Phase::on_multipliers = [&](std::span<double> pi, bool) { pi[0] += 1e-2 * (pi[0] / 1e6); };
    EXPECT_EQ(solve(q, none, start, hc::DualRule::kOneScale).optimality.multiplier_refinements, 0);
}

// The same with a second solve that fails: the first multipliers stay, and with them the whole
// solve is the one in which the second one had made nothing better. A failure of another kind ends
// it.
TEST_F(DualRuleSeams, ASecondSolveThatFailsLeavesTheFirstMultipliers) {
    using hven::detail::basis::BasisReason;
    using hven::detail::basis::LayerEvent;
    using hven::detail::basis::LayerOutcome;
    Qp q{{{1.0, 1.0, 0.0}}, {{1.0, 1.0}}, {{-kInf, kInf}, {0.0, 1.0}, {-1.0, 1.0}}};
    q.cost = {1e6, 1.1e6, -1.0};
    const Hessian h(3, {{2, 2, 4.0}}); // the third variable is one of the factor, at 1/4 in the end
    const KernelStart start = from(
        {LabelState::kBasic, LabelState::kNonbasic, LabelState::kSuperbasic, LabelState::kNonbasic},
        {1.0, 0.0, 0.0});
    double unit = 0.0;
    Phase::on_multipliers = [&](std::span<double> pi, bool) {
        unit = pi[0] / 1e6;
        pi[0] += 1e-2 * unit;
    };
    Phase::on_refinement = [&](std::span<double> pi) { pi[0] += unit; };
    const KernelResult worse = solve(q, h, start);
    ASSERT_GT(worse.optimality.multiplier_refinements, 0);
    ASSERT_EQ(worse.optimality.refinements_kept, 0);
    Phase::on_refinement = nullptr;

    BasisReason reason = BasisReason::kSolveResidual;
    Phase::on_second_solve = [&](LayerOutcome &o) {
        o.event = LayerEvent::kStatus;
        o.reason = reason;
    };
    KernelResult r = solve(q, h, start);
    EXPECT_EQ(r.optimality.refinements_failed, r.optimality.multiplier_refinements);
    EXPECT_EQ(r.optimality.multiplier_refinements, worse.optimality.multiplier_refinements);
    EXPECT_EQ(r.status, worse.status);
    EXPECT_EQ(r.reason, worse.reason);
    EXPECT_EQ(r.basis_reason, BasisReason::kNone);
    EXPECT_EQ(r.iterations, worse.iterations);
    EXPECT_EQ(r.x, worse.x);
    EXPECT_EQ(r.x[2], 0.25);
    EXPECT_EQ(r.row_multipliers, worse.row_multipliers);
    EXPECT_EQ(r.reduced.runs, worse.reduced.runs);
    EXPECT_EQ(r.reduced.starts, worse.reduced.starts); // the factor was not cleared

    reason = BasisReason::kLuInternalError;
    r = solve(q, h, start);
    EXPECT_EQ(r.optimality.refinements_failed, 0);
    EXPECT_EQ(r.basis_reason, BasisReason::kLuInternalError);
    EXPECT_NE(r.status, KernelStatus::kInexact);
}

// min -1e-9 u + v^2 / 2 with the row u + v <= 5, whose slack is basic, and u in [0, 1] nonbasic at
// 0: u is within the tolerance. The solve is said to have left 1e-6 at the row. The end sets it to
// 0, and so does the loop: u is not released for it.
TEST_F(DualRuleSeams, TheMultiplierOfABasicSlackIsZeroInTheLoopToo) {
    Qp q{{{1.0, 1.0}}, {{-kInf, 5.0}}, {{0.0, 1.0}, {0.0, 1.0}}};
    q.cost = {-0.5e-9, 1.0};
    const KernelStart start =
        from({LabelState::kNonbasic, LabelState::kNonbasic, LabelState::kBasic}, {0.0, 0.0});
    for (const double left : {1e-6, -1e-6}) {
        SCOPED_TRACE(left);
        Phase::on_multipliers = [&](std::span<double> pi, bool) { pi[0] = left; };
        KernelResult r = solve(q, Hessian(2, {}), start);
        EXPECT_EQ(r.status, KernelStatus::kOptimal) << to_string(r.reason);
        EXPECT_EQ(r.optimality.released, 0);
        EXPECT_EQ(r.x, (Point{0.0, 0.0}));
        EXPECT_EQ(r.bound_multipliers, (Point{-0.5e-9, 1.0}));
        EXPECT_EQ(r.row_multipliers, Point{0.0});
        r = solve(q, Hessian(2, {}), start, hc::DualRule::kOneScale);
        EXPECT_EQ(r.optimality.released, left > 0.0 ? 1 : 0);
    }
}

// The same of the second solve. The first one misses the basic b by 1e-2, which asks for it, and it
// is said to have left 1e-6 at the row u <= 5, whose slack is basic.
TEST_F(DualRuleSeams, TheMultiplierOfABasicSlackIsZeroAfterTheSecondSolve) {
    Phase::on_multipliers = [](std::span<double> pi, bool) { pi[0] *= 1.0 + 1e-8; };
    Phase::on_refinement = [](std::span<double> pi) { pi[1] = 1e-6; };
    Qp q{{{1.0, 0.0}, {0.0, 1.0}}, {{1.0, 1.0}, {-kInf, 5.0}}, {{-kInf, kInf}, {0.0, 1.0}}};
    q.cost = {1e6, -0.5e-9};
    const KernelResult r = solve(
        q, Hessian(2, {}),
        from({LabelState::kBasic, LabelState::kNonbasic, LabelState::kNonbasic, LabelState::kBasic},
             {1.0, 0.0}));
    EXPECT_GT(r.optimality.refinements_kept, 0);
    EXPECT_EQ(r.optimality.released, 0);
    EXPECT_EQ(r.x, (Point{1.0, 0.0}));
    EXPECT_EQ(r.status, KernelStatus::kOptimal) << to_string(r.reason);
}

// Rows b0 + v = 0, b1 + v = 0 and v + z = 0 with the costs K = 1e8 and -K of b0 and b1: in the
// column of v, which is basic and costs nothing, K and -K cancel, and F_v = 6.7e-8. What it misses
// is asked beyond m_v + F_v only.
TEST_F(DualRuleSeams, AMissWithinTheRoundingIsNotRefined) {
    Qp q{{{1.0, 0.0, 1.0, 0.0}, {0.0, 1.0, 1.0, 0.0}, {0.0, 0.0, 1.0, 1.0}},
         {{0.0, 0.0}, {0.0, 0.0}, {0.0, 0.0}},
         {{-kInf, kInf}, {-kInf, kInf}, {-kInf, kInf}, {0.0, 1.0}}};
    q.cost = {1e8, -1e8, 0.0, 1.0};
    const KernelStart start =
        from({LabelState::kBasic, LabelState::kBasic, LabelState::kBasic, LabelState::kNonbasic,
              LabelState::kNonbasic, LabelState::kNonbasic, LabelState::kNonbasic},
             {0.0, 0.0, 0.0, 0.0});
    for (const auto &[miss, refined] : {std::pair{4e-8, false}, {2e-7, true}}) {
        SCOPED_TRACE(miss);
        Phase::on_multipliers = [&](std::span<double> pi, bool) {
            pi[2] += miss * (pi[0] / 1e8); // the three rows have one scale
        };
        const KernelResult r = solve(q, Hessian(4, {}), start);
        EXPECT_EQ(r.optimality.multiplier_refinements > 0, refined);
        EXPECT_EQ(r.status, KernelStatus::kOptimal) << to_string(r.reason);
    }
}

// min 1e6 (x + s) + s^2 / 2 with x + s = 1, s superbasic at 0. With the first multiplier, off by
// 1e-2, s is worth a step. The second one is off by 1e15, whose rounding is 0.6 in the column of s.
// It is not taken, and neither are its limits.
TEST_F(DualRuleSeams, TheLimitsAreThoseOfTheMultipliersThatStay) {
    Qp q{{{1.0, 1.0}}, {{1.0, 1.0}}, {{-kInf, kInf}, {-1.0, 1.0}}};
    q.cost = {1e6, 1e6};
    double unit = 0.0;
    Phase::on_multipliers = [&](std::span<double> pi, bool) {
        unit = pi[0] / 1e6;
        pi[0] += 1e-2 * unit;
    };
    Phase::on_refinement = [&](std::span<double> pi) { pi[0] += 1e15 * unit; };
    const KernelResult r = solve(
        q, Hessian(2, {{1, 1, 1.0}}),
        from({LabelState::kBasic, LabelState::kSuperbasic, LabelState::kNonbasic}, {1.0, 0.0}));
    EXPECT_GT(r.optimality.multiplier_refinements, 0);
    EXPECT_EQ(r.optimality.refinements_kept, 0);
    EXPECT_GT(r.reduced.newton_directions, 0);
}

} // namespace

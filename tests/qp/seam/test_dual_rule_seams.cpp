// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// The rules by column (dual_limits.h) in the optimality phase, where no known input leads to the
// place: a release that is refused, a descent without a certificate, a Newton step after others.
// Scripted through OptimalityPhaseSeam.

#include <algorithm>
#include <cmath>
#include <span>
#include <tuple>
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
    void SetUp() override {
        Phase::reset();
        Phase::free_releases = 0; // the seam that refuses a release is asked at each one
    }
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

// A released label whose descent has no certificate: up to 10 m it is one that has nothing to gain.
// Beyond that it goes back, and the end is refused for it.
TEST_F(DualRuleSeams, ASlopeWithinTheLargerLimitIsNoError) {
    for (const auto &[d, within] : {std::pair{5e-9, true}, {5e-8, false}}) {
        SCOPED_TRACE(d);
        refuse_descent();
        Qp q{{}, {}, {{0.0, 1.0}}};
        q.cost = {-d};
        const KernelResult r =
            solve(q, Hessian(1, {{0, 0, 1.0}}), from({LabelState::kNonbasic}, {0.0}));
        EXPECT_EQ(r.reason, within ? KernelReason::kNone : KernelReason::kStationarity);
        EXPECT_EQ(r.reduced.joined, within ? 1 : 0);
        EXPECT_EQ(r.reduced.stops_set_aside, within ? 0 : 1);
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
            EXPECT_EQ(r.reduced.stops_set_aside, within ? 0 : 1) << to_string(r.reason);
            EXPECT_EQ(r.optimality.releases_put_back == 0, within);
        }
    }
}

// Two rows x >= 0 and x + v >= 0 at 0, both with a multiplier of the wrong sign in the column of x:
// each has half of its limit 1e-8. The descent of the first has no certificate, and above 5e-9 it
// goes back, although it is within the whole limit. The end is within it with both.
TEST_F(DualRuleSeams, TheSlopeOfASlackSharesTheLimitOfItsColumn) {
    for (const auto &[d, within] : {std::pair{4e-9, true}, {7e-9, false}}) {
        SCOPED_TRACE(d);
        refuse_descent();
        Qp q{{{1.0, 0.0}, {1.0, 1.0}}, {{0.0, kInf}, {0.0, kInf}}, {{-kInf, 1.0}, {-kInf, 1.0}}};
        q.cost = {-d - 0.8e-9, -0.8e-9};
        const KernelResult r = solve(q, Hessian(2, {{0, 0, 1.0}}),
                                     from({LabelState::kBasic, LabelState::kBasic,
                                           LabelState::kNonbasic, LabelState::kNonbasic},
                                          {0.0, 0.0}));
        EXPECT_EQ(r.optimality.releases_put_back == 0, within);
        EXPECT_EQ(r.status, KernelStatus::kOptimal) << to_string(r.reason);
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
        EXPECT_EQ(r.reduced.stationary_kept, 1);
        EXPECT_EQ(r.status, c.within ? KernelStatus::kOptimal : KernelStatus::kInexact);
        EXPECT_EQ(r.reason, c.within ? KernelReason::kNone : KernelReason::kStationarity);
    }
}

// Two labels: the tests of the end read each of them, whichever is beyond its limit.
TEST_F(DualRuleSeams, AfterAStepGivenUpTheEndReadsEachLabel) {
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
        EXPECT_EQ(r.reduced.stationary_kept, 1);
        EXPECT_EQ(r.reduced.stops_no_descent, within ? 0 : 1);
        EXPECT_EQ(r.reason, within ? KernelReason::kNone : KernelReason::kStationarity);
    }
}

// min (u - 1/2)^2 / 2 - d u - v on [0, 1]^2 from (1/2, 0). The Newton step of u has no certificate,
// and u is beyond its limit. v can still go to 1. If the step of u has a certificate there, the end
// is a minimizer, and if not, u is what the end is refused for.
TEST_F(DualRuleSeams, ANewtonStepWithoutACertificateLeavesTheOthersTheirTurn) {
    for (const bool later : {true, false}) {
        SCOPED_TRACE(later);
        bool of_u = false;
        bool v_has_moved = false;
        Phase::on_direction = [&](std::span<double> p, bool) {
            of_u = p[0] != 0.0;
            v_has_moved = v_has_moved || p[1] != 0.0;
        };
        const auto refused = [&] { return of_u && !(later && v_has_moved); };
        Phase::refuses_descent = [&](bool) { return refused(); };
        Phase::on_change = [&](hc::ObjectiveChange &c, hc::Index) {
            c.falls = c.falls && !refused();
        };
        Qp q{{}, {}, {{0.0, 1.0}, {0.0, 1.0}}};
        q.cost = {-0.5 - 0x1p-10, -1.0};
        const KernelResult r =
            solve(q, Hessian(2, {{0, 0, 1.0}}),
                  from({LabelState::kSuperbasic, LabelState::kNonbasic}, {0.5, 0.0}));
        EXPECT_EQ(r.x, (Point{later ? 0.5 + 0x1p-10 : 0.5, 1.0}));
        EXPECT_EQ(r.reason, later ? KernelReason::kNone : KernelReason::kStationarity);
        EXPECT_EQ(r.reduced.stops_no_descent, later ? 0 : 1);
        EXPECT_EQ(r.reduced.stationary_kept, later ? 1 : 2);
    }
}

// The same with a v whose release is refused: the second chance asks for the Newton step again.
TEST_F(DualRuleSeams, TheSecondChanceAsksForTheNewtonStepAgain) {
    refuse_descent();
    Phase::refuses = [](hc::Index l) { return l == 1; };
    Qp q{{}, {}, {{0.0, 1.0}, {0.0, 1.0}}};
    q.cost = {-0.5 - 0x1p-10, -1.0};
    const KernelResult r =
        solve(q, Hessian(2, {{0, 0, 1.0}}),
              from({LabelState::kSuperbasic, LabelState::kNonbasic}, {0.5, 0.0}));
    EXPECT_EQ(r.optimality.second_ledgers, 1);
    EXPECT_EQ(r.reduced.stationary_kept, 2);
    EXPECT_EQ(r.reduced.stops_passed_over, 1);
    EXPECT_EQ(r.status, KernelStatus::kInexact);
}

// The step given up is the cause of an end only if the end needs it. The slack of the row
// 2^-10 w + u has the multiplier 5e-8, which is too much for u alone, but u stands at 0 with a cost
// of 1 and w misses by 2^-10 of it: the end passes. And with 5e-9 the end is refused for v only,
// which stands at 0 without a multiplier, and from there the objective is -v^2 / 2.
TEST_F(DualRuleSeams, AStepGivenUpThatTheEndDoesNotNeedIsNotItsCause) {
    refuse_descent();
    Qp rows{{{1.0, 0x1p-10}}, {{-10.0, 10.0}}, {{0.0, 1.0}, {-100.0, 100.0}}};
    rows.cost = {1.0, -0x1p-10 * 5e-8};
    KernelResult r = solve(
        rows, Hessian(2, {{1, 1, 0x1p-20}}),
        from({LabelState::kNonbasic, LabelState::kBasic, LabelState::kSuperbasic}, {0.0, 0.0}));
    EXPECT_EQ(r.status, KernelStatus::kOptimal) << to_string(r.reason);
    EXPECT_EQ(r.reduced.stationary_kept, 1);
    EXPECT_EQ(r.reduced.stops_no_descent, 0);

    Qp q{{}, {}, {{-1.0, 1.0}, {0.0, 1.0}}};
    q.cost = {-5e-9, 0.0};
    KernelInput in = q.input();
    const Hessian h(2, {{0, 0, 1.0}, {1, 1, -1.0}});
    in.hessian = h.view();
    in.optimality_tolerance = in.feasibility_tolerance = 1e-9;
    KernelOptions options;
    options.dual_rule = hc::DualRule::kOwnGradient;
    r = minimize(in, from({LabelState::kSuperbasic, LabelState::kNonbasic}, {0.0, 0.0}), options);
    EXPECT_EQ(r.reason, KernelReason::kSecondOrderUnverified);
    EXPECT_EQ(r.reduced.stationary_kept, 1);
    EXPECT_EQ(r.reduced.stops_no_descent, 0);
}

// Two labels that are each within the limit, and not together. u misses by 9e-9 beside the slack of
// the row u + 2^-10 w, whose multiplier is 9e-9 and is 0 at the end: then u misses by 18e-9.
TEST_F(DualRuleSeams, TheLabelsOfAStepGivenUpCountTogether) {
    refuse_descent();
    Qp q{{{1.0, 0x1p-10}}, {{-10.0, 10.0}}, {{-1.0, 1.0}, {-100.0, 100.0}}};
    q.cost = {18e-9, 0x1p-10 * 9e-9};
    const KernelResult r = solve(
        q, Hessian(2, {{0, 0, 1.0}, {1, 1, 0x1p-20}}),
        from({LabelState::kSuperbasic, LabelState::kBasic, LabelState::kSuperbasic}, {0.0, 0.0}));
    EXPECT_EQ(r.reason, KernelReason::kMultiplierSign); // the slack is off both sides
    EXPECT_EQ(r.reduced.stationary_kept, 1);
    EXPECT_EQ(r.reduced.stops_no_descent, 1);
}

// A Newton step of u along which nothing stops y, or whose sides cannot be read, because the
// direction is said to be another one. A label just released would go back. In a Newton step the
// solve ends, and that is counted.
TEST_F(DualRuleSeams, TwoPlacesEndTheSolveInANewtonStep) {
    Phase::on_direction = [](std::span<double> p, bool) {
        std::ranges::copy(Point{0.0, 1.0}, p.begin());
    };
    Phase::refuses_ray = [] { return true; };
    Qp ray{{}, {}, {{-1.0, 1.0}, {0.0, kInf}}};
    ray.cost = {-0.5, -1.0};
    KernelResult r = solve(ray, Hessian(2, {{0, 0, 1.0}}),
                           from({LabelState::kSuperbasic, LabelState::kNonbasic}, {0.0, 0.0}));
    EXPECT_EQ(r.reason, KernelReason::kDescentUncertified) << to_string(r.reason);
    EXPECT_EQ(r.optimality.released, 0);
    EXPECT_EQ(r.optimality.unbounded_withheld, 1);
    EXPECT_EQ(r.reduced.ends_in_newton_step, 1);

    Phase::reset();
    Phase::on_direction = [](std::span<double> p, bool) {
        std::ranges::copy(Point{0.0, 0.25, 1.0}, p.begin());
    };
    Qp far{{{0.0, 2.0, -1.0}}, {{0.0, 0.0}}, {{-1.0, 1.0}, {-kInf, kInf}, {0.0, kInf}}};
    far.cost = {-0.5, 0.0, -1.0};
    r = solve(far, Hessian(3, {{0, 0, 1.0}}),
              from({LabelState::kSuperbasic, LabelState::kBasic, LabelState::kNonbasic,
                    LabelState::kNonbasic},
                   {0.0, 0.0, 0.0}));
    EXPECT_EQ(r.reason, KernelReason::kSideOutOfReach) << to_string(r.reason);
    EXPECT_EQ(r.optimality.released, 0);
    EXPECT_EQ(r.reduced.ends_in_newton_step, 1);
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

    BasisReason reason = BasisReason::kNonfiniteSolve; // the one failure with usable factors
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
// is asked beyond m_v + F_v only. The end test reads the 4e-8 exactly, and that is beyond 10 m_v =
// 1e-8: rounding is no reason for kOptimal.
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
        EXPECT_EQ(r.status, refined ? KernelStatus::kOptimal : KernelStatus::kInexact);
        EXPECT_EQ(r.reason, refined ? KernelReason::kNone : KernelReason::kStationarity);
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

// ---- a label within its limit whose step cannot be made
// ------------------------------------------

// min -d u - v on [0, 1]^2 with u held at 1/2 and v at 0. The step of u has no certificate, and
// there is no curvature: u is put back, v goes to 1, and u is asked once more there. Beyond 10 m it
// is the same, but the end is refused for u, after the second chance and the reset at the end of
// the sequence have asked again. The label is not asked twice at one place, also if the ledger
// would let it.
TEST_F(DualRuleSeams, ALabelThatCannotGoOnIsPutBack) {
    for (const auto &[d, within] : {std::pair{5e-9, true}, {5e-8, false}}) {
        SCOPED_TRACE(d);
        Phase::ledger = Phase::Ledger::kNoRefusal;
        bool of_u = false;
        Phase::on_direction = [&](std::span<double> p, bool) { of_u = p[0] != 0.0; };
        Phase::refuses_descent = [&](bool) { return of_u; };
        Phase::on_change = [](hc::ObjectiveChange &c, hc::Index) { c.valid = false; };
        Qp q{{}, {}, {{0.0, 1.0}, {0.0, 1.0}}};
        q.cost = {-d, -1.0};
        const KernelStart start = from({LabelState::kTemporary, LabelState::kNonbasic}, {0.5, 0.0});
        KernelResult r = solve(q, Hessian(2, {}), start);
        EXPECT_EQ(r.status, within ? KernelStatus::kOptimal : KernelStatus::kInexact);
        EXPECT_EQ(r.reason, within ? KernelReason::kNone : KernelReason::kStationarity);
        EXPECT_EQ(r.x, (Point{0.5, 1.0}));
        EXPECT_EQ(r.optimality.releases_put_back, within ? 2 : 3);
        EXPECT_EQ(r.reduced.stops_set_aside, within ? 0 : 1);
        EXPECT_EQ(r.labels.state[0], LabelState::kTemporary);
        r = solve(q, Hessian(2, {}), start, hc::DualRule::kOneScale); // releases beyond 10 m only
        EXPECT_EQ(r.reason, within ? KernelReason::kNone : KernelReason::kDescentUncertified);
        EXPECT_EQ(r.optimality.releases_put_back, 0);
    }
}

// b = w - v stands on its lower side, and v, just released, stops there at once. w takes the place
// of b and goes along from then on, and that descent has no certificate. The basis is another one
// now, so v cannot simply go back, and the solve ends as at a label that has moved.
TEST_F(DualRuleSeams, AtALabelPastASideAnUncertifiedSlopeEndsTheSolve) {
    bool with_w = false;
    Phase::on_direction = [&](std::span<double> p, bool) { with_w = p[1] != 0.0 && p[2] != 0.0; };
    Phase::refuses_descent = [&](bool) { return with_w; };
    Phase::on_change = [&](hc::ObjectiveChange &c, hc::Index) { c.valid = c.valid && !with_w; };
    Qp q{{{1.0, -1.0, 1.0}}, {{0.0, 0.0}}, {{0.0, 10.0}, {-10.0, 10.0}, {0.0, 1.0}}};
    q.cost = {0.0, 0.0, -1.0};
    const KernelResult r = solve(q, Hessian(3, {{1, 1, 1.0}}),
                                 from({LabelState::kBasic, LabelState::kSuperbasic,
                                       LabelState::kNonbasic, LabelState::kNonbasic},
                                      {0.0, 0.0, 0.0}));
    EXPECT_TRUE(with_w);
    EXPECT_EQ(r.reason, KernelReason::kDescentUncertified);
    EXPECT_EQ(r.optimality.releases_put_back, 0);
    EXPECT_EQ(r.x, (Point{0.0, 0.0, 0.0}));
}

// The same where the end point of the step does not pass.
TEST_F(DualRuleSeams, AnEndPointThatFailsEndsOnlyALabelBeyondItsLimit) {
    for (const auto &[d, within] : {std::pair{5e-9, true}, {5e-8, false}}) {
        SCOPED_TRACE(d);
        bool of_u = false;
        Phase::on_direction = [&](std::span<double> p, bool) { of_u = p[0] != 0.0; };
        Phase::refuses_end_point = [&] { return of_u; };
        Qp q{{}, {}, {{0.0, 1.0}, {0.0, 1.0}}};
        q.cost = {-d, -1.0};
        const KernelResult r = solve(
            q, Hessian(2, {}), from({LabelState::kTemporary, LabelState::kNonbasic}, {0.5, 0.0}));
        EXPECT_EQ(r.status, within ? KernelStatus::kOptimal : KernelStatus::kNumericalError);
        EXPECT_EQ(r.reason, within ? KernelReason::kNone : KernelReason::kFeasibilityUncertified);
        EXPECT_EQ(r.x, (Point{0.5, within ? 1.0 : 0.0}));
        EXPECT_EQ(r.optimality.releases_put_back, within ? 2 : 0);
    }
}

// min -d u - v with the row b = -u, b in [-1/4, 1]. No column may replace b. u goes to 1/4 and is
// held there, v goes to 1, and u, released again, has no step at all and is put back.
TEST_F(DualRuleSeams, ALabelWhoseSideCannotEnterIsHeldOrPutBack) {
    for (const auto &[d, within] : {std::pair{5e-9, true}, {5e-8, false}}) {
        SCOPED_TRACE(d);
        Phase::on_entering = [](EnteringColumn &c) { c.allowed = false; };
        Qp q{{{1.0, 1.0, 0.0}}, {{0.0, 0.0}}, {{0.0, 1.0}, {-0.25, 1.0}, {0.0, 1.0}}};
        q.cost = {-d, 0.0, -1.0};
        const KernelResult r = solve(q, Hessian(3, {}),
                                     from({LabelState::kTemporary, LabelState::kBasic,
                                           LabelState::kNonbasic, LabelState::kNonbasic},
                                          {0.0, 0.0, 0.0}));
        EXPECT_EQ(r.status == KernelStatus::kOptimal, within) << to_string(r.reason);
        EXPECT_EQ(r.reason, within ? KernelReason::kNone : KernelReason::kBasis);
        EXPECT_EQ(r.x, (Point{0.25, -0.25, within ? 1.0 : 0.0}));
        EXPECT_EQ(r.reduced.carried_to_temporary, within ? 1 : 0);
        EXPECT_EQ(r.optimality.releases_put_back, within ? 2 : 0);
        EXPECT_EQ(r.optimality.releases_undone, within ? 1 : 0);
    }
}

// b is basic on its bound, its rate just beyond the noise, and no pivot is large enough for it.
TEST_F(DualRuleSeams, ALabelThatMeetsASideWithoutAPivotIsPutBackWithinItsLimit) {
    for (const auto &[d, within] : {std::pair{5e-9, true}, {5e-8, false}}) {
        SCOPED_TRACE(d);
        Phase::on_rates = [](std::span<double> rate) { rate[1] = -0x1.0000001p-43; };
        Qp q{{{0.0, 1.0}}, {{0.0, 0.0}}, {{-1.0, 3.0}, {0.0, 5.0}}};
        q.cost = {-d, 0.0};
        const KernelResult r = solve(
            q, Hessian(2, {}),
            from({LabelState::kSuperbasic, LabelState::kBasic, LabelState::kNonbasic}, {0.0, 0.0}));
        EXPECT_EQ(r.reason, within ? KernelReason::kNone : KernelReason::kRankUndecided);
        EXPECT_EQ(r.optimality.releases_put_back, within ? 1 : 0);
        EXPECT_EQ(r.x, (Point{0.0, 0.0}));
    }
}

// 2 u - v = 0 and v falls without limit. With another entry of u nothing is decided about the sides
// of the row. Without that fault the ray is proved, however small the multiplier is.
TEST_F(DualRuleSeams, SidesOutOfReachDoNotEndALabelWithinItsLimit) {
    for (const auto &[d, within] : {std::pair{5e-9, true}, {5e-8, false}}) {
        SCOPED_TRACE(d);
        Qp q{{{2.0, -1.0}}, {{0.0, 0.0}}, {{-kInf, kInf}, {-kInf, kInf}}};
        q.cost = {0.0, -d};
        const KernelStart start =
            from({LabelState::kBasic, LabelState::kSuperbasic, LabelState::kNonbasic}, {0.0, 0.0});
        Phase::on_direction = nullptr;
        KernelResult r = solve(q, Hessian(2, {}), start);
        EXPECT_EQ(r.reason, KernelReason::kUnbounded) << to_string(r.reason);
        EXPECT_EQ(r.optimality.ray_exact, 1);
        EXPECT_EQ(r.optimality.releases_put_back, 0);
        Phase::on_direction = [&](std::span<double> p, bool) { p[0] = 0.25; };
        r = solve(q, Hessian(2, {}), start);
        EXPECT_EQ(r.reason, within ? KernelReason::kNone : KernelReason::kSideOutOfReach);
        EXPECT_EQ(r.optimality.releases_put_back, within ? 1 : 0);
        EXPECT_EQ(r.optimality.far_undecided, within ? 0 : 2);
        EXPECT_EQ(r.reduced.ends_in_newton_step, 0);
        EXPECT_EQ(r.x, (Point{0.0, 0.0}));
    }
}

// min -d x with x >= 0. A ray that is proved is the answer, also within 10 m: the label is asked
// only if the report does not stand. The tolerance of a column is rounded down, so that 1e-9 is
// beyond it.
TEST_F(DualRuleSeams, AProvedRayIsTheAnswerHoweverSmallTheSlopeIs) {
    struct Case {
        double d;
        bool released, within;
    };
    for (const Case &c : {Case{0.9e-9, false, true}, Case{1e-9, true, true}, Case{5e-9, true, true},
                          Case{5e-8, true, false}}) {
        SCOPED_TRACE(c.d);
        Qp q{{}, {}, {{0.0, kInf}}};
        q.cost = {-c.d};
        const KernelStart start = from({LabelState::kNonbasic}, {0.0});
        Phase::refuses_ray = nullptr;
        KernelResult r = solve(q, Hessian(1, {}), start);
        EXPECT_EQ(r.reason, c.released ? KernelReason::kUnbounded : KernelReason::kNone);
        EXPECT_EQ(r.status == KernelStatus::kOptimal, !c.released);
        EXPECT_EQ(r.optimality.ray_exact, c.released ? 1 : -1);
        EXPECT_EQ(r.optimality.releases_put_back, 0);
        Phase::refuses_ray = [] { return true; };
        r = solve(q, Hessian(1, {}), start);
        EXPECT_EQ(r.reason, c.within ? KernelReason::kNone : KernelReason::kDescentUncertified);
        EXPECT_EQ(r.status == KernelStatus::kOptimal, c.within);
        EXPECT_EQ(r.optimality.unbounded_withheld, c.released ? 1 : 0);
        EXPECT_EQ(r.reduced.ends_in_newton_step, 0);
        EXPECT_EQ(r.optimality.releases_put_back, c.released && c.within ? 1 : 0);
        EXPECT_EQ(r.x, Point{0.0});
    }
}

// min -18e-9 u - 9e-9 v over u + v >= 0 at 0, as above: neither the step of u nor that of the slack
// can be made, each is put back, and together they are beyond the limit of u. That calls for the
// second chance, in which each is asked once more, and so it is after the reset at the end of the
// sequence, which comes next.
TEST_F(DualRuleSeams, LabelsPutBackCountTogether) {
    Phase::ledger = Phase::Ledger::kNoRefusal;
    Phase::refuses_descent = [](bool) { return true; };
    Phase::on_change = [](hc::ObjectiveChange &c, hc::Index) { c.valid = false; };
    Qp q{{{1.0, 1.0}}, {{0.0, kInf}}, {{0.0, 1.0}, {-kInf, 1.0}}};
    const KernelStart start =
        from({LabelState::kNonbasic, LabelState::kBasic, LabelState::kNonbasic}, {0.0, 0.0});
    for (const bool together : {true, false}) {
        SCOPED_TRACE(together);
        q.cost = {together ? -18e-9 : -9e-9, together ? -9e-9 : -4e-9};
        const KernelResult r = solve(q, Hessian(2, {}), start);
        EXPECT_EQ(r.status, together ? KernelStatus::kInexact : KernelStatus::kOptimal);
        EXPECT_EQ(r.reduced.stops_set_aside, together ? 1 : 0);
        EXPECT_EQ(r.reduced.stops_no_sign, 0);
        EXPECT_EQ(r.optimality.second_ledgers, together ? 1 : 0);
        EXPECT_EQ(r.optimality.releases_put_back, together ? 6 : 2);
        EXPECT_EQ(r.x, (Point{0.0, 0.0}));
    }
    // If the steps can be made then, it leads to the optimum.
    q.cost = {-18e-9, -9e-9};
    int put_back = 0;
    Phase::on_direction = [&](std::span<double>, bool) { ++put_back; };
    Phase::refuses_descent = [&](bool) { return put_back <= 2; };
    KernelResult found = solve(q, Hessian(2, {}), start);
    EXPECT_EQ(found.status, KernelStatus::kOptimal) << to_string(found.reason);
    EXPECT_EQ(found.optimality.second_ledgers, 1);
    EXPECT_EQ(found.x, (Point{1.0, 1.0}));
    Phase::on_direction = nullptr;
    Phase::refuses_descent = [](bool) { return true; };
    // The ledger refuses the row, and u is put back: the same end.
    Phase::ledger = Phase::Ledger::kOn;
    Phase::refuses = [](hc::Index l) { return l == 2; };
    const KernelResult r = solve(q, Hessian(2, {}), start);
    EXPECT_EQ(r.optimality.second_ledgers, 1);
    EXPECT_EQ(r.reduced.stops_passed_over, 1); // counted once, as refused
    EXPECT_EQ(r.reduced.stops_set_aside, 0);
    EXPECT_EQ(r.status, KernelStatus::kInexact);
}

// Two held labels and no room in the factor. Each has been at the minimizer along its line once,
// and the step of the second one has left the first one with half its multiplier. Released again
// that ends the solve with the size limit, and so it is left alone within its limit.
TEST_F(DualRuleSeams, ALabelWithoutRoomIsPassedOverWithinItsLimit) {
    for (const auto &[d, within] : {std::pair{8e-9, true}, {8e-8, false}}) {
        SCOPED_TRACE(d);
        Qp q{{}, {}, {{-kInf, kInf}, {-kInf, kInf}}};
        q.cost = {-1.0, -0.5 - d};
        const Hessian h(2, {{0, 0, 1.0}, {1, 0, 0.5}, {1, 1, 1.0}});
        KernelInput in = q.input();
        in.hessian = h.view();
        in.convex_declared = true;
        in.optimality_tolerance = in.feasibility_tolerance = 1e-9;
        KernelOptions options;
        options.superbasic_limit = 0;
        const KernelStart start =
            from({LabelState::kTemporary, LabelState::kTemporary}, {0.0, 0.0});
        options.dual_rule = hc::DualRule::kOwnGradient;
        const KernelResult r = minimize(in, start, options);
        EXPECT_EQ(r.status, within ? KernelStatus::kOptimal : KernelStatus::kSizeLimit);
        EXPECT_NEAR(r.x[1], d, 1e-15);
    }
}

// The mark goes with the factors. w enters the basis for b, and on the updated factors u is put
// back. "Nothing left to release" is asked on fresh ones, u is asked again, and there it can go.
TEST_F(DualRuleSeams, ALabelPutBackIsAskedAgainOnFreshFactors) {
    Phase::ledger = Phase::Ledger::kNoRefusal;
    bool refused = false;
    Phase::on_direction = [&](std::span<double> p, bool updated) {
        refused = p[0] != 0.0 && updated;
    };
    Phase::refuses_descent = [&](bool) { return refused; };
    Phase::on_change = [](hc::ObjectiveChange &c, hc::Index) { c.valid = false; };
    Qp q{{{0.0, 1.0, 1.0}}, {{1.0, 1.0}}, {{0.0, 1.0}, {0.0, 1.0}, {0.0, 10.0}}};
    q.cost = {-5e-9, 0.0, -1.0};
    const KernelResult r = solve(q, Hessian(3, {}),
                                 from({LabelState::kNonbasic, LabelState::kBasic,
                                       LabelState::kNonbasic, LabelState::kNonbasic},
                                      {0.0, 1.0, 0.0}));
    EXPECT_EQ(r.optimality.exit_refactorized, 1);
    EXPECT_EQ(r.optimality.releases_put_back, 1);
    EXPECT_EQ(r.x, (Point{1.0, 0.0, 1.0}));
    EXPECT_EQ(r.status, KernelStatus::kOptimal) << to_string(r.reason);
}

// The same with u beyond its limit and the second chance taken before. In a later iteration the
// ledger would refuse u, which has been released at this point, so it is asked again at once.
TEST_F(DualRuleSeams, WithoutACertifiedDescentALabelIsAskedAtOnceOnFreshFactors) {
    int asked = 0;
    Phase::refuses = [&](hc::Index) { return ++asked <= 3; }; // u and w, and u after the chance
    bool refused = false;
    Phase::on_direction = [&](std::span<double> p, bool updated) {
        refused = p[0] != 0.0 && updated;
    };
    Phase::refuses_descent = [&](bool) { return refused; };
    Phase::on_change = [&](hc::ObjectiveChange &c, hc::Index) { c.valid = c.valid && !refused; };
    Qp q{{{0.0, 1.0, 1.0}}, {{1.0, 1.0}}, {{0.0, 1.0}, {0.0, 1.0}, {0.0, 10.0}}};
    q.cost = {-5e-8, 0.0, -1.0};
    const KernelResult r = solve(q, Hessian(3, {}),
                                 from({LabelState::kNonbasic, LabelState::kBasic,
                                       LabelState::kNonbasic, LabelState::kNonbasic},
                                      {0.0, 1.0, 0.0}));
    EXPECT_EQ(r.optimality.second_ledgers, 1);
    EXPECT_EQ(r.optimality.exit_refactorized, 1);
    EXPECT_EQ(r.optimality.releases_put_back, 0);
    EXPECT_EQ(r.x, (Point{1.0, 0.0, 1.0}));
    EXPECT_EQ(r.status, KernelStatus::kOptimal) << to_string(r.reason);
}

// And with the labels of the factor: v joins it without a move, and u, put back before, is asked
// again.
TEST_F(DualRuleSeams, ALabelPutBackIsAskedAgainWithAnotherFactor) {
    int of_u = 0;
    bool refused = false;
    Phase::on_direction = [&](std::span<double> p, bool) {
        of_u += p[0] != 0.0 ? 1 : 0;
        refused = p[1] != 0.0 || of_u == 1;
    };
    Phase::refuses_descent = [&](bool) { return refused; };
    Phase::on_change = [](hc::ObjectiveChange &c, hc::Index) { c.valid = false; };
    Qp q{{}, {}, {{0.0, 1.0}, {0.0, 1.0}}};
    q.cost = {-6e-9, -5e-9};
    const KernelResult r = solve(q, Hessian(2, {{1, 1, 1.0}}),
                                 from({LabelState::kNonbasic, LabelState::kNonbasic}, {0.0, 0.0}));
    EXPECT_EQ(r.reduced.joined, 1);
    EXPECT_EQ(r.optimality.releases_put_back, 1);
    EXPECT_EQ(r.x, (Point{1.0, 0.0}));
    EXPECT_EQ(r.status, KernelStatus::kOptimal) << to_string(r.reason);
}

// The same u and v beside x <= 0 as a row, met by x from 0, which leaves it off its side by the
// expansion of its tolerance. u is put back, and the ledger refuses the row u + v >= 0. The reset
// at an optimum comes before the stop, and after it the steps can be made.
TEST_F(DualRuleSeams, TheResetComesBeforeTheStopAtLabelsPutBack) {
    bool put_back = false;
    bool refused = false;
    Phase::on_direction = [&](std::span<double> p, bool) { refused = p[0] == 0.0 && !put_back; };
    Phase::refuses_descent = [&](bool) { return refused; };
    Phase::refuses = [&](hc::Index l) { return l == 4 && !put_back; };
    Phase::on_change = [&](hc::ObjectiveChange &c, hc::Index) { c.valid = c.valid && !refused; };
    Qp q{{{1.0, 0.0, 0.0}, {0.0, 1.0, 1.0}},
         {{-kInf, 0.0}, {0.0, kInf}},
         {{-1.0, 1.0}, {0.0, 1.0}, {-kInf, 1.0}}};
    q.cost = {-1.0, -18e-9, -9e-9};
    const Hessian h(3, {});
    KernelInput in = q.input();
    in.hessian = h.view();
    in.convex_declared = true;
    in.optimality_tolerance = in.feasibility_tolerance = 1e-9;
    KernelOptions options;
    options.dual_rule = hc::DualRule::kOwnGradient;
    options.trace = [&](const TraceEvent &e) {
        put_back = put_back || e.kind == TraceKind::kReset;
    };
    const KernelResult r =
        minimize(in,
                 from({LabelState::kSuperbasic, LabelState::kNonbasic, LabelState::kBasic,
                       LabelState::kBasic, LabelState::kNonbasic},
                      {0.0, 0.0, 0.0}),
                 options);
    EXPECT_EQ(r.counters.resets_b, 1);
    EXPECT_EQ(r.optimality.second_ledgers, 1);
    EXPECT_EQ(r.reduced.stops_set_aside, 0);
    EXPECT_EQ(r.x, (Point{0.0, 1.0, 1.0}));
    EXPECT_EQ(r.status, KernelStatus::kOptimal) << to_string(r.reason);
}

// b = -u with b >= -1/4 again, and u in the factor. Its Newton step meets the side of b, which no
// column may replace. If it has not moved, it is given up within the limit; if it has, that ends
// the solve, as with one scale.
TEST_F(DualRuleSeams, ANewtonStepWithoutAnEnteringColumnIsGivenUpWhereItStands) {
    for (const auto &[u, d, optimal] :
         {std::tuple{0.25, 5e-9, true}, {0.25, 5e-8, false}, {0.0, 5e-9, false}}) {
        SCOPED_TRACE(u);
        SCOPED_TRACE(d);
        Phase::on_entering = [](EnteringColumn &c) { c.allowed = false; };
        Qp q{{{1.0, 1.0}}, {{0.0, 0.0}}, {{0.0, 1.0}, {-0.25, 1.0}}};
        q.cost = {-d - 0x1p-30 * u, 0.0};
        const KernelResult r = solve(
            q, Hessian(2, {{0, 0, 0x1p-30}}),
            from({LabelState::kSuperbasic, LabelState::kBasic, LabelState::kNonbasic}, {u, -u}));
        EXPECT_EQ(r.reason, optimal     ? KernelReason::kNone
                            : u == 0.25 ? KernelReason::kStationarity
                                        : KernelReason::kBasis);
        EXPECT_EQ(r.reduced.stationary_kept, u == 0.25 ? 1 : 0);
        EXPECT_EQ(r.reduced.stops_no_descent, u == 0.25 && !optimal ? 1 : 0);
        EXPECT_EQ(r.x, (Point{0.25, -0.25}));
    }
}

// The same where the end point of the Newton step does not pass, and at a side without a pivot.
TEST_F(DualRuleSeams, ANewtonStepWithinTheLimitEndsNoSolve) {
    for (const bool pivot : {false, true}) {
        for (const auto &[d, within] : {std::pair{5e-9, true}, {5e-8, false}}) {
            SCOPED_TRACE(pivot);
            SCOPED_TRACE(d);
            Phase::reset();
            if (pivot) {
                Phase::on_rates = [](std::span<double> rate) {
                    rate[1] = -0x1.0000001p-43 * std::abs(rate[0]);
                };
            } else {
                Phase::refuses_end_point = [] { return true; };
            }
            Qp q{{{0.0, 1.0}}, {{0.0, 0.0}}, {{-1.0, 3.0}, {0.0, 5.0}}};
            q.cost = {-d, 0.0};
            const KernelResult r =
                solve(q, Hessian(2, {{0, 0, 1.0}}),
                      from({LabelState::kSuperbasic, LabelState::kBasic, LabelState::kNonbasic},
                           {0.0, 0.0}));
            EXPECT_EQ(r.reason, within ? KernelReason::kNone : KernelReason::kStationarity);
            EXPECT_EQ(r.reduced.stationary_kept, 1);
            EXPECT_EQ(r.reduced.stops_no_descent, within ? 0 : 1);
            EXPECT_EQ(r.x, (Point{0.0, 0.0}));
        }
    }
}

// Without room in the factor again, and u stands in the row u + s >= 0 with the multiplier -9e-9,
// whose release is refused. Together with it u is beyond its limit: it is released, and the answer
// is that a larger factor could help.
TEST_F(DualRuleSeams, ALabelWithoutRoomThatCountsWithARowEndsWithTheSizeLimit) {
    Phase::refuses = [](hc::Index l) { return l == 3; };
    Qp q{{{1.0, 0.0, 1.0}}, {{0.0, kInf}}, {{-kInf, kInf}, {-kInf, kInf}, {-kInf, kInf}}};
    q.cost = {-1.0, -0.5 - 8e-9, -9e-9};
    const Hessian h(3, {{0, 0, 1.0}, {1, 0, 0.5}, {1, 1, 1.0}});
    KernelInput in = q.input();
    in.hessian = h.view();
    in.convex_declared = true;
    in.optimality_tolerance = in.feasibility_tolerance = 1e-9;
    KernelOptions options;
    options.superbasic_limit = 0;
    options.dual_rule = hc::DualRule::kOwnGradient;
    const KernelResult r = minimize(in,
                                    from({LabelState::kTemporary, LabelState::kTemporary,
                                          LabelState::kBasic, LabelState::kNonbasic},
                                         {0.0, 0.0, 0.0}),
                                    options);
    EXPECT_EQ(r.status, KernelStatus::kSizeLimit) << to_string(r.reason);
}

// The line of AfterTheThirdStepTheGradientIsReadAnew with H and the cost times s: the curvature is
// 0, and its sign has no certificate. After three steps u has moved, and it is held within its
// limit. That is asked with the gradient at the new point.
// With s = 5 2^-28 it is within that at the new point only, where F_j is larger. The end test reads
// the multiplier exactly, and 1.9e-8 is beyond 10 m = 1e-8: held, but not optimal.
TEST_F(DualRuleSeams, ALabelWithoutASignOfTheCurvatureIsHeldAfterThreeSteps) {
    for (const auto &[s, within] : {std::pair{0x1p-28, true}, {0x5p-28, true}, {0x1p-24, false}}) {
        SCOPED_TRACE(s);
        Qp q{{{-1.0, 1.0, 0.0}, {-0x1p-30, 0.0, 1.0}},
             {{0.0, 0.0}, {0.0, 0.0}},
             {{-kInf, kInf}, {-kInf, kInf}, {-kInf, kInf}}};
        q.cost = {-s, 0.0, 0.0};
        const double far = -7.0 * 0x1p46;
        const KernelResult r = solve(
            q,
            Hessian(3, {{0, 0, s}, {1, 0, -s}, {1, 1, s}, {2, 0, -0x1p-30 * s}, {2, 2, 2.0 * s}}),
            from({LabelState::kSuperbasic, LabelState::kBasic, LabelState::kBasic,
                  LabelState::kNonbasic, LabelState::kNonbasic},
                 {far, far, 0x1p-30 * far}));
        EXPECT_EQ(r.optimality.steps, 3);
        EXPECT_EQ(r.reduced.stops_no_curvature, within ? 0 : 1);
        EXPECT_EQ(r.optimality.releases_put_back, within ? 1 : 0);
        EXPECT_EQ(r.labels.state[0], within ? LabelState::kTemporary : LabelState::kSuperbasic);
        EXPECT_EQ(r.status == KernelStatus::kOptimal, s == 0x1p-28) << to_string(r.reason);
        if (s != 0x1p-28) {
            EXPECT_EQ(r.status, KernelStatus::kInexact);
            EXPECT_EQ(r.reason, KernelReason::kStationarity);
        }
    }
}

} // namespace

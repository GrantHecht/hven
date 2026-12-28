// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// A label is put back because its direction leads uphill off its side, and the Newton step that it
// has asked for cannot be made, or no such step is asked for. No input is known for which the first
// happens. Then the ledger of releases without its rule, or with room for a few lines only.
// Scripted through OptimalityPhaseSeam.

#include <cmath>
#include <cstddef>
#include <span>
#include <vector>

#include <gtest/gtest.h>

#include <hven/detail/qp/kernel/feasibility_kernel_seam.h>
#include <hven/detail/qp/kernel/optimality_phase.h>
#include <hven/detail/qp/kernel/optimality_phase_seam.h>

#include "qp/support/degenerate_circles.h"
#include "qp/support/kernel_test_support.h"

namespace {

using namespace hven::detail::kernel;
namespace kernel_test = hven::kernel_test;
using hven::detail::basis::BasisReason;
using hven::kernel_test::kInf;
using hven::kernel_test::Qp;
using Feasibility = hven::detail::testing::FeasibilityKernelSeam;
using Phase = hven::detail::testing::OptimalityPhaseSeam;
namespace hc = hven::detail::cert;
using Point = std::vector<double>;

constexpr double kEps = 1e-9; // both tolerances of the caller
constexpr Qp::Sides kUnitBox{0.0, 1.0};

void expect_optimal(const KernelResult &r, const Point &x, double error) {
    EXPECT_EQ(r.status, KernelStatus::kOptimal) << to_string(r.reason);
    ASSERT_EQ(r.x.size(), x.size());
    for (std::size_t k = 0; k < x.size(); ++k) {
        EXPECT_NEAR(r.x[k], x[k], error) << k;
    }
    EXPECT_EQ(r.optimality.releases_unpaid, 0);
}

// a x0^2 / 2 + b x0 x1 + c x1^2 / 2 with these bounds of x1; x0 is free. From 0.
struct Pair {
    double a;
    double b;
    double c;
    Point cost;
    Qp::Sides x1{0.0, 1.0};
};

// Both rules, each with the limit of its multipliers. By column every Newton step may be given up;
// with one scale only one that was asked for.
struct Rule {
    hc::DualRule rule;
    double limit;
    [[nodiscard]] KernelOptions options() const {
        KernelOptions o;
        o.dual_rule = rule;
        return o;
    }
};
constexpr Rule kRules[] = {{hc::DualRule::kOwnGradient, kEps},
                           {hc::DualRule::kOneScale, 10.0 * kEps}};

class AskedNewtonStep : public ::testing::Test {
  protected:
    // Where the step is not made the label that was turned is passed over, and it is asked again
    // after the second chance.
    void SetUp() override { Phase::reset(); }
    void TearDown() override { Phase::reset(); }
    static KernelResult solve(const Pair &p, const KernelOptions &options = {}) {
        const Qp q{{}, {}, {{-kInf, kInf}, p.x1}};
        KernelInput in = q.input();
        in.cost = p.cost;
        const std::vector<hc::Index> outer{0, 2, 4};
        const std::vector<hc::Index> inner{0, 1, 0, 1};
        const Point values{p.a, p.b, p.b, p.c};
        in.hessian = {2, outer.data(), inner.data(), values.data()};
        in.optimality_tolerance = kEps;
        in.feasibility_tolerance = kEps;
        return minimize(in, {}, options);
    }
    // The first asked step finds its factor or bound gone, and it cannot be formed again.
    static void take_away(bool factor) {
        if (factor) {
            Phase::loses = [n = 0](bool asked) mutable { return asked && ++n == 1; };
        } else {
            Phase::is_late = [n = 0]() mutable { return ++n == 1; };
        }
        Phase::without_matrix = [n = 0]() mutable { return ++n == 2; }; // 1 was for the release
    }
    static void expect_the_step_after_all(const KernelResult &r) {
        EXPECT_EQ(r.status, KernelStatus::kOptimal) << to_string(r.reason);
        EXPECT_NEAR(r.x[0], 0.9 * kEps, 1e-22);
        EXPECT_EQ(r.x[1], 0.0);
        EXPECT_EQ(r.reduced.stops_no_factor, 0);
        EXPECT_EQ(r.reduced.stops_newton, 0);
        EXPECT_EQ(r.reduced.stationary_kept, 0);
    }
    // The multiplier of x1 is beyond the limit of an end with both rules, so that the second chance
    // is taken for it. After the Newton step of x0 it has the right sign and holds x1: 21 kEps,
    // above the limit 10 kEps.
    static Pair coupled(double limit) { return {1.0, 40.0, 2000.0, {-0.9 * limit, kCounts}}; }
    static constexpr double kCounts = -15.0 * kEps;
    const Pair coupled_ = coupled(kEps);
};

// Only x1 could be released, and it is passed over. The second chance is taken in the same
// iteration, and the step that was asked for is made then: x1 is not turned again.
TEST_F(AskedNewtonStep, WithoutAFactorDoesNotEndTheSolve) {
    take_away(true);
    const KernelResult r = solve(coupled_);
    expect_the_step_after_all(r);
    EXPECT_EQ(r.optimality.second_ledgers, 1);
    EXPECT_EQ(r.optimality.releases_turned, 1);
    EXPECT_EQ(r.optimality.releases_again, 0);
}

// Here the multiplier of x1 is worth a step and does not count against an end: the second chance is
// not used up for it. Both multipliers pass, and the two labels are factorized together.
TEST_F(AskedNewtonStep, ForALabelThatDoesNotCountThereIsNoSecondChance) {
    take_away(true);
    const KernelResult r = solve({1.0, 3.0, 10.0, {-0.9 * kEps, -1.5 * kEps}});
    EXPECT_EQ(r.status, KernelStatus::kOptimal) << to_string(r.reason);
    ASSERT_TRUE(r.finished.has_value());
    EXPECT_EQ(r.finished->evidence.joint_pivots, 2);
    EXPECT_EQ(r.x, (Point{0.0, 0.0}));
    EXPECT_EQ(r.optimality.second_ledgers, 0);
    EXPECT_EQ(r.optimality.releases_turned, 1);
}

// The step is given up as without a factor. But the matrix was formed for its bound, and with the
// same labels and factors it has none the next time either: no label is released any more, and the
// multiplier of x1 is beyond the limit of an end.
TEST_F(AskedNewtonStep, WithoutABoundNoOtherLabelIsReleased) {
    take_away(false);
    Phase::late_size = 10.0; // in limits of its column, in which the step before is measured
    const KernelResult r = solve(coupled_);
    EXPECT_EQ(r.status, KernelStatus::kInexact);
    EXPECT_EQ(r.reason, KernelReason::kStationarity) << to_string(r.reason);
    EXPECT_EQ(r.x, (Point{0.0, 0.0}));
    EXPECT_EQ(r.optimality.releases_turned, 1);
    EXPECT_EQ(r.reduced.runs, 2);
    EXPECT_EQ(r.reduced.stops_no_bound, 1);
    EXPECT_EQ(r.reduced.stops_newton, 0);
}

// The multiplier of x0 is within its limit. If the descent has no certificate, the step is given up
// as one that gains nothing. With one scale that is because it was asked for: the curvature is so
// small that the slope along the Newton step, 8.1e-7 in units of the objective, is beyond 1e-8.
TEST_F(AskedNewtonStep, WithoutDescentDoesNotEndTheSolve) {
    for (const Rule &rule : kRules) {
        SCOPED_TRACE(rule.limit);
        bool refusing = true;
        Phase::refuses_descent = [&](bool) { return refusing; };
        Phase::on_change = [&](hc::ObjectiveChange &c, hc::Index) {
            c.falls = c.falls && !refusing;
            refusing = false;
        };
        const KernelResult r = solve({1e-10, 1.0, 0.0, {-0.9 * rule.limit, -1.0}}, rule.options());
        EXPECT_FALSE(refusing);
        EXPECT_EQ(r.reduced.stops_no_descent, 0);
        EXPECT_EQ(r.reduced.stationary_kept, 1);
        EXPECT_EQ(r.optimality.releases_turned, 2);
        EXPECT_EQ(r.status, KernelStatus::kOptimal) << to_string(r.reason);
        EXPECT_NEAR(r.x[0], 0.9 * rule.limit / 1e-10, 1e-10);
    }
}

// x0 and x1 as before, and y is basic and on its bound. No input gives y a rate in the asked step:
// the seam does.
class AskedStepAtABound : public AskedNewtonStep {
  protected:
    // In the first direction y has the rate -size, that of x0 being 1.
    static KernelResult solve_with_a_rate(double size, const Point &cost,
                                          const KernelOptions &options = {}) {
        Qp q{{{0.0, 0.0, 1.0}}, {{0.0, 0.0}}, {{-kInf, kInf}, {0.0, 1.0}, {0.0, 5.0}}};
        q.cost = cost;
        KernelInput in = q.input();
        const std::vector<hc::Index> outer{0, 2, 4, 4};
        const std::vector<hc::Index> inner{0, 1, 0, 1};
        const Point values{1.0, 40.0, 40.0, 2000.0};
        in.hessian = {3, outer.data(), inner.data(), values.data()};
        in.optimality_tolerance = kEps;
        in.feasibility_tolerance = kEps;
        KernelStart start;
        start.kind = StartKind::kWarm;
        start.labels.state = {LabelState::kSuperbasic, LabelState::kNonbasic, LabelState::kBasic,
                              LabelState::kNonbasic};
        start.labels.side.assign(4, NonbasicSide::kLower);
        Phase::on_rates = [size, calls = 0](std::span<double> rate) mutable {
            if (++calls == 1) {
                rate[2] = -size * std::abs(rate[0]);
            }
        };
        return minimize(in, start, options);
    }
    static void expect_that_a_rate_does_not_end_the_solve(double size) {
        for (const Rule &rule : kRules) {
            SCOPED_TRACE(rule.limit);
            const KernelResult r =
                solve_with_a_rate(size, {-0.9 * rule.limit, kCounts, 0.0}, rule.options());
            EXPECT_EQ(r.status, KernelStatus::kOptimal) << to_string(r.reason);
            EXPECT_NEAR(r.x[0], 0.9 * rule.limit, 1e-22);
            EXPECT_EQ(r.x[1], 0.0);
            EXPECT_EQ(r.reduced.stationary_kept, 1);
            EXPECT_EQ(r.optimality.releases_turned, 2);
        }
    }
};

// Too small for a pivot and larger than noise, and no column can replace y: the step has the length
// 0 and its side cannot be added.
TEST_F(AskedStepAtABound, ASideThatCannotBeAddedDoesNotEndTheSolve) {
    expect_that_a_rate_does_not_end_the_solve(1e-12);
}

// The step that x0 needs of itself is not a question with one scale.
TEST_F(AskedStepAtABound, ASideThatCannotBeAddedEndsAnOrdinaryStep) {
    KernelOptions options;
    options.dual_rule = hven::detail::cert::DualRule::kOneScale;
    const KernelResult r = solve_with_a_rate(1e-12, {-1.0, 0.0, 0.0}, options);
    EXPECT_EQ(r.reason, KernelReason::kRankUndecided) << to_string(r.reason);
    EXPECT_EQ(r.reduced.newton_directions, 1);
    EXPECT_EQ(r.optimality.releases_turned, 0);
}

// Large enough, but every column that could replace y is barred.
TEST_F(AskedStepAtABound, ASideWithoutAColumnThatMayEnterDoesNotEndTheSolve) {
    int asked = 0;
    Phase::on_entering = [&](EnteringColumn &c) {
        ++asked;
        c.entry = 1.0;
        c.allowed = false;
    };
    expect_that_a_rate_does_not_end_the_solve(1.0);
    EXPECT_EQ(asked, 2); // once with each rule
}

TEST_F(AskedNewtonStep, ToAnEndPointThatFailsDoesNotEndTheSolve) {
    for (const Rule &rule : kRules) {
        SCOPED_TRACE(rule.limit);
        int calls = 0;
        Phase::refuses_end_point = [&] { return ++calls == 1; };
        const KernelResult r = solve(coupled(rule.limit), rule.options());
        EXPECT_GE(calls, 2);
        EXPECT_EQ(r.status, KernelStatus::kOptimal) << to_string(r.reason);
        EXPECT_NEAR(r.x[0], 0.9 * rule.limit, 1e-22);
        EXPECT_EQ(r.x[1], 0.0);
        EXPECT_EQ(r.reduced.stationary_kept, 1);
        EXPECT_EQ(r.optimality.releases_turned, 2);
    }
}

TEST_F(AskedNewtonStep, AnEndPointThatFailsEndsAnOrdinaryStep) {
    KernelOptions options;
    options.dual_rule = hven::detail::cert::DualRule::kOneScale;
    Phase::refuses_end_point = [] { return true; };
    const KernelResult r = solve({1.0, 0.0, 1.0, {-1.0, 0.0}}, options);
    EXPECT_EQ(r.reason, KernelReason::kFeasibilityUncertified) << to_string(r.reason);
    EXPECT_EQ(r.reduced.newton_directions, 1);
    EXPECT_EQ(r.optimality.releases_turned, 0);
}

// The direction of x1 is handed on the wrong way round once. The multiplier of x0 is 0, so that
// there is no step to ask for.
TEST_F(AskedNewtonStep, IsNotMadeWhereEveryMultiplierIsZero) {
    Phase::on_direction = [n = 0](std::span<double> d, bool) mutable {
        if (++n == 1) {
            for (double &v : d) {
                v = -v;
            }
        }
    };
    const KernelResult r = solve({1.0, 0.0, 1.0, {0.0, -1.0}});
    EXPECT_EQ(r.status, KernelStatus::kOptimal) << to_string(r.reason);
    EXPECT_EQ(r.x, (Point{0.0, 1.0}));
    EXPECT_EQ(r.optimality.releases_turned, 1);
    EXPECT_EQ(r.reduced.newton_directions, 0);
}

// A held label is on no side, so that the turned direction is as good as the other one and nothing
// is put back. Here every direction is handed on the wrong way round. The factor has room for x0
// alone, and x1 moves from 0 to 1 and is held again.
TEST_F(AskedNewtonStep, IsNotAskedForByAHeldLabel) {
    Phase::on_direction = [](std::span<double> d, bool) {
        for (double &v : d) {
            v = -v;
        }
    };
    KernelOptions options;
    options.superbasic_limit = 1;
    const KernelResult r = solve({2.0, 0.0, 1.0, {0.0, -1.0}, {-kInf, kInf}}, options);
    EXPECT_EQ(r.x, (Point{0.0, 1.0}));
    EXPECT_EQ(r.status, KernelStatus::kOptimal) << to_string(r.reason);
    EXPECT_EQ(r.labels.state[1], LabelState::kTemporary);
    EXPECT_EQ(r.optimality.released_held, 1);
    EXPECT_EQ(r.optimality.steps, 1);
    EXPECT_EQ(r.optimality.releases_turned, 0);
    EXPECT_EQ(r.optimality.releases_undone, 0);
}

// x0 has the curvature 2^-60 and the multiplier -2^-60 at 0, so its minimizer is 1; there the
// multiplier of x1 is -1/2 + 1.
class StepWithinNoise : public ::testing::Test {
  protected:
    void SetUp() override {
        Phase::reset();
        Phase::free_releases = 0; // each release is read
    }
    void TearDown() override { Phase::reset(); }
    static KernelResult solve() {
        Qp q{{}, {}, {{-kInf, kInf}, {0.0, 1.0}}};
        q.cost = {-0x1p-60, -0.5};
        KernelInput in = q.input();
        const std::vector<hc::Index> outer{0, 2, 3};
        const std::vector<hc::Index> inner{0, 1, 0};
        const Point values{0x1p-60, 1.0, 1.0};
        in.hessian = {2, outer.data(), inner.data(), values.data()};
        in.optimality_tolerance = kEps;
        in.feasibility_tolerance = kEps;
        return minimize(in, {}, {});
    }
};

// Without the certificate the objective is compared at the two points themselves, and it falls.
TEST_F(StepWithinNoise, IsMadeWhereTheExactChangeShowsIt) {
    int refused = 0;
    Phase::refuses_descent = [&](bool) { return ++refused > 0; };
    const KernelResult r = solve();
    EXPECT_GE(refused, 1);
    EXPECT_EQ(r.x, (Point{1.0, 0.0}));
    EXPECT_GE(r.optimality.steps_exact_descent, 1);
    EXPECT_EQ(r.reduced.stops_passed_over, 0);
}

// Without either x stays, and x1 would be released, turned and put back for ever. It is passed over
// because it has gone back at this x, and not by the ledger, which reads no release at first. After
// the second chance the same happens once more.
TEST_F(StepWithinNoise, IfItIsNotMadeTheLabelIsPassedOver) {
    Phase::refuses_descent = [](bool) { return true; };
    Phase::on_change = [](hc::ObjectiveChange &c, hc::Index) { c.falls = false; };
    for (const std::int64_t free : {std::int64_t{0}, ReleaseLedger::kFreeReleases}) {
        SCOPED_TRACE(free);
        Phase::free_releases = free;
        const KernelResult r = solve();
        EXPECT_EQ(r.x, (Point{0.0, 0.0}));
        EXPECT_EQ(r.optimality.second_ledgers, 1);
        EXPECT_EQ(r.optimality.releases_turned, 2);
        EXPECT_EQ(r.optimality.releases_again, 1);
        EXPECT_EQ(r.reduced.stationary_kept, 2);
        EXPECT_EQ(r.optimality.releases_refused, 0);
        EXPECT_EQ(r.reduced.stops_set_aside, 1);
        EXPECT_EQ(r.reduced.stops_passed_over, 0);
        EXPECT_EQ(r.status, KernelStatus::kInexact);
        EXPECT_EQ(r.reason, KernelReason::kStationarity) << to_string(r.reason);
    }
}

class Ledger : public ::testing::Test {
  protected:
    void SetUp() override {
        Phase::reset();
        Phase::free_releases = 0; // each release is read
    }
    void TearDown() override { Phase::reset(); }
    static void expect_the_iteration_limit(const KernelResult &r) {
        EXPECT_EQ(r.status, KernelStatus::kIterationLimit) << to_string(r.reason);
        EXPECT_EQ(r.x, Point(6, 0.0));
        EXPECT_GT(r.optimality.released, 400);
    }
};

TEST_F(Ledger, TheCircleEndsAtTheFirstLabelOfTheSecondLap) {
    const kernel_test::DegenerateCircle c;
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
TEST_F(Ledger, WhereEveryLabelIsPassedOverASecondLedgerIsBegun) {
    for (const std::vector<Index> &basic : kernel_test::CircleWithoutAWayOn::kStarts) {
        const KernelResult r = kernel_test::CircleWithoutAWayOn(basic).solve();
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

// Every release is read, and each step goes to a bound: each release is a milestone.
TEST_F(Ledger, EachReleaseAfterARealStepIsAMilestone) {
    Qp q{{}, {}, {kUnitBox, kUnitBox, kUnitBox}};
    q.cost = {-1.0, -2.0, -3.0};
    const KernelResult r = minimize(q.input(), {}, {});
    EXPECT_EQ(r.status, KernelStatus::kOptimal) << to_string(r.reason);
    EXPECT_EQ(r.optimality.released, 3);
    EXPECT_EQ(r.optimality.ledger_milestones, 3);
    EXPECT_EQ(r.optimality.ledger_switched_on, 0);
}

// The row x0 <= 0 is met with equality: x0 goes as far as the expanding tolerance lets it. The
// value is lower after that step, but it is not a real one, and the release of x1 is no milestone.
// That of x2 is.
TEST_F(Ledger, AReleaseAfterAStepOfTheExpandingToleranceIsNoMilestone) {
    Qp q{{{1.0, 0.0, 0.0}}, {{-kInf, 0.0}}, {kUnitBox, kUnitBox, kUnitBox}};
    q.cost = {-3.0, -2.0, -1.0};
    KernelOptions options;
    options.price_rule = PriceRule::kLargestPrice;
    const KernelResult r = minimize(q.input(), {}, options);
    EXPECT_EQ(r.status, KernelStatus::kOptimal) << to_string(r.reason);
    EXPECT_EQ(r.optimality.released, 3);
    EXPECT_EQ(r.optimality.ledger_milestones, 2);
    EXPECT_EQ(r.optimality.ledger_on_at, 2);
    EXPECT_EQ(r.optimality.ledger_switched_on, 1);
}

// Both make the same steps; one asks the ledger and writes it, but does not obey.
TEST_F(Ledger, WithoutItsRuleTheCircleGoesOn) {
    Phase::ledger = Phase::Ledger::kNoRefusal;
    const KernelResult r = kernel_test::DegenerateCircle().solve();
    expect_the_iteration_limit(r);
    EXPECT_GT(r.optimality.releases_refused, 400);
    EXPECT_EQ(r.optimality.ledger_lines, 6);
    Phase::ledger = Phase::Ledger::kOff;
    const KernelResult off = kernel_test::DegenerateCircle().solve();
    expect_the_iteration_limit(off);
    EXPECT_EQ(off.optimality.releases_refused, 0);
    EXPECT_EQ(off.optimality.releases_unrecorded, 0);
    EXPECT_EQ(off.optimality.ledger_lines, 0);
    EXPECT_EQ(off.optimality.released, r.optimality.released);
    EXPECT_EQ(off.labels.state, r.labels.state);
}

// x0 ends beside the side of the row, by its expanding tolerance, which is no step for the ledger.
// Then x1 is refused. The working row goes back to its side first, as at every end.
TEST_F(Ledger, TheRowsGoBackToTheirSidesBeforeEveryLabelIsPassedOver) {
    Qp q{{{1.0, 1.0, 0.0}}, {{-kInf, 0.0}}, {{-1.0, 1.0}, {0.0, 0.0}, {0.0, 1.0}}};
    q.cost = {-1.0, 0.0, -0.5};
    KernelStart start;
    start.kind = StartKind::kWarm;
    start.labels.state = {LabelState::kSuperbasic, LabelState::kNonbasic, LabelState::kNonbasic,
                          LabelState::kBasic};
    start.labels.side.assign(4, NonbasicSide::kLower);
    Phase::refuses = [](Index l) { return l == 2; };
    const KernelResult r = minimize(q.input(), start, {});
    EXPECT_EQ(r.optimality.steps, 1);
    EXPECT_EQ(r.optimality.ledger_steps, 0);
    EXPECT_EQ(r.optimality.ledger_stretches, 2); // from the start, and from the reset
    EXPECT_EQ(r.counters.resets_b, 1);
    EXPECT_EQ(r.shift[0], 0.0);
    EXPECT_EQ(r.x, (Point{0.0, 0.0, 0.0}));
    EXPECT_EQ(r.reduced.stops_passed_over, 1);
    EXPECT_EQ(r.status, KernelStatus::kInexact);
    EXPECT_EQ(r.reason, KernelReason::kStationarity) << to_string(r.reason);
}

// With every label refused all the time the second chance is taken once and changes nothing: the
// point is judged, and it is no minimizer.
TEST_F(Ledger, WhereEveryLabelIsRefusedThePointIsJudged) {
    Phase::refuses = [](Index) { return true; };
    const KernelResult r =
        kernel_test::CircleWithoutAWayOn(kernel_test::CircleWithoutAWayOn::kStarts[0]).solve();
    EXPECT_EQ(r.status, KernelStatus::kInexact);
    EXPECT_EQ(r.reason, KernelReason::kStationarity) << to_string(r.reason);
    EXPECT_EQ(r.x, (Point{0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 1.0}));
    EXPECT_EQ(r.optimality.second_ledgers, 1);
    EXPECT_EQ(r.optimality.released, 0);
    EXPECT_EQ(r.reduced.stops_passed_over, 1);
}

// A linear problem without rows. x0 is at its bound; x1 and x2 are held, x2 with the largest
// multiplier. Every label is refused at first, and the second chance is taken.
class SecondChance : public Ledger {
  protected:
    static std::vector<Index> released() {
        Qp q{{}, {}, {{0.0, 1.0}, {-1.0, 1.0}, {-1.0, 1.0}}};
        q.cost = {-1.0, -1.0, -3.0};
        KernelStart start;
        start.kind = StartKind::kWarm;
        start.labels.state = {LabelState::kNonbasic, LabelState::kSuperbasic,
                              LabelState::kSuperbasic};
        start.labels.side.assign(3, NonbasicSide::kLower);
        std::vector<Index> out;
        KernelOptions options;
        options.trace = [&](const TraceEvent &e) {
            if (e.kind == TraceKind::kEnter) {
                out.push_back(e.label);
            }
        };
        const KernelResult r = minimize(q.input(), start, options);
        EXPECT_EQ(r.status, KernelStatus::kOptimal) << to_string(r.reason);
        EXPECT_EQ(r.x, Point(3, 1.0));
        EXPECT_EQ(r.optimality.second_ledgers, Phase::refuses ? 1 : 0);
        return out;
    }
    static void refuse_at_first() {
        Phase::refuses = [calls = 0](Index) mutable { return ++calls <= 3; };
    }
};

TEST_F(SecondChance, TakesTheSmallestLabelUntilTheNextRealStep) {
    EXPECT_EQ(released(), (std::vector<Index>{2, 1, 0}));
    refuse_at_first();
    EXPECT_EQ(released(), (std::vector<Index>{0, 2, 1}));
}

TEST_F(SecondChance, GoesOnAfterABookedStep) {
    refuse_at_first();
    Phase::refuses_descent = [](bool) { return true; };
    Phase::on_change = [](hc::ObjectiveChange &c, hc::Index) { c = {true, false, 0x1p-54}; };
    EXPECT_EQ(released(), (std::vector<Index>{0, 1, 2}));
}

// x3 = x0 / 2 and x4 = x0 are at their upper bounds. The rate of x4 is the larger one.
TEST_F(SecondChance, TheSmallestLabelStopsTheStepToo) {
    Qp q{{{1.0, 0.0, 0.0, -2.0, 0.0}, {1.0, 0.0, 0.0, 0.0, -1.0}},
         {{0.0, 0.0}, {0.0, 0.0}},
         {{0.0, 1.0}, {0.0, 1.0}, {0.0, 1.0}, {-1.0, 0.0}, {-1.0, 0.0}}};
    q.cost = {-1.0, -1.0, -3.0, 0.0, 0.0};
    KernelStart start;
    start.kind = StartKind::kWarm;
    start.labels.state.assign(7, LabelState::kNonbasic);
    start.labels.state[3] = start.labels.state[4] = LabelState::kBasic;
    start.labels.side.assign(7, NonbasicSide::kLower);
    refuse_at_first();
    const KernelResult r = minimize(q.input(), start, {});
    EXPECT_EQ(r.status, KernelStatus::kOptimal) << to_string(r.reason);
    EXPECT_EQ(r.x, (Point{0.0, 1.0, 1.0, 0.0, 0.0}));
    EXPECT_EQ(r.optimality.second_ledgers, 1);
    EXPECT_EQ(r.labels.state[3], LabelState::kNonbasic);
    EXPECT_EQ(r.labels.state[4], LabelState::kBasic);
}

TEST_F(Ledger, AFullOneLeavesTheEndToTheIterationLimit) {
    Phase::ledger_lines = 3;
    const KernelResult r = kernel_test::DegenerateCircle().solve();
    expect_the_iteration_limit(r);
    EXPECT_EQ(r.optimality.ledger_lines, 3);
    EXPECT_EQ(r.optimality.releases_unrecorded, r.optimality.released - 3);
    EXPECT_EQ(r.optimality.releases_refused, 0);
    EXPECT_EQ(r.optimality.second_ledgers, 0);
    EXPECT_EQ(r.reduced.stops_passed_over, 0);
}

// ---- the key in a solve ------------------------------------------------------------------------

constexpr Qp::Sides kFree{-kInf, kInf};

// x0 goes to 1, x1 goes to 1, and then x0 comes back to 1/2: it is released at its lower and at its
// upper side, in two places.
TEST_F(Ledger, TheSideBelongsToThePlace) {
    Qp q{{}, {}, {kUnitBox, kUnitBox}};
    q.cost = {-3.0, -2.9};
    const std::vector<hc::Index> outer{0, 2, 4};
    const std::vector<hc::Index> inner{0, 1, 0, 1};
    const Point values{1.0, 2.5, 2.5, 0.25};
    KernelInput in = q.input();
    in.hessian = {2, outer.data(), inner.data(), values.data()};
    in.optimality_tolerance = kEps;
    in.feasibility_tolerance = kEps;
    const KernelResult r = minimize(in, {}, {});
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
TEST_F(Ledger, TheHeldLabelsBelongToThePlace) {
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

// ---- a reset in between, each release read -----------------------------------------------------

// Number 6030 of the random problems near the limits (support/kernel_random_problems.h) with the
// cost of tool kernel_dump. The slack of row 2 is released and the step ends at row 0. The reset
// before the end moves x, the end point fails, and phase 1 exchanges the two slacks back. Then the
// same slack is to be released with the same working sides, at an objective that is not lower. Now
// the reset passes, and x is optimal.
TEST_F(Ledger, Problem6030IsReleasedOnceMoreAfterTheReset) {
    Qp q{{{0.0, -0x1.0c6f7a0b5ed8dp-21, 0.0},
          {0x1.421f5f40d8376p-22, -0x1.421f5f40d8376p-23, 0x1.3ca8cb153a753p-37},
          {0x1.cccccccccccccp-1, 0.0, 0.0},
          {0x1.3ca8cb153a753p-37, -0x1.3333333333333p-1, 0x1.a636641c4df19p-39}},
         {{-0x1.421f5f40d8375p-23, -0x1.42a575785008dp-23},
          {0x1.e38e1ecb65b3cp-23, 0x1.e38e1ecb65b3cp-23},
          {0x1.92ce7f934e5f9p-1, kInf},
          {-kInf, -0x1.713d49eb1bfc2p-3}},
         {kUnitBox, kUnitBox, {0.0, 1024.0}}};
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

// ---- phase 1 -----------------------------------------------------------------------------------

class LedgerOfPhaseOne : public Ledger {
  protected:
    void SetUp() override {
        Ledger::SetUp();
        Feasibility::reset();
    }
    void TearDown() override {
        Feasibility::reset();
        Ledger::TearDown();
    }
    static KernelResult solve(double side = -1.0) {
        return kernel_test::CircleOfPhaseOne(side).solve();
    }
    static void expect_the_limit_of_the_phase(const KernelResult &r) {
        EXPECT_EQ(r.reason, KernelReason::kPhase1Budget) << to_string(r.reason);
        EXPECT_EQ(r.x, Point(6, 0.0));
        EXPECT_GT(r.counters.zero_steps, 200);
    }
};

TEST_F(LedgerOfPhaseOne, TheCircleEndsAtTheFirstLabelOfTheSecondLap) {
    const kernel_test::CircleOfPhaseOne p(-1.0);
    const KernelResult r = p.solve();
    EXPECT_EQ(r.status, KernelStatus::kFeasible) << to_string(r.reason);
    EXPECT_TRUE(kernel_test::accepts(p.q.input(), r.x));
    EXPECT_GE(r.phase1_ledger.refused, 1);
    EXPECT_GE(r.phase1_ledger.lines, 6);
    EXPECT_EQ(r.phase1_ledger.repeated, 0);
    EXPECT_EQ(r.phase1_ledger.unrecorded, 0);
    EXPECT_EQ(r.optimality.second_ledgers, 0);
}

// A label that is passed over proves nothing: the verdict rests on the certificate.
TEST_F(LedgerOfPhaseOne, WithoutAPointItEndsWithTheProof) {
    const KernelResult r = kernel_test::CircleOfPhaseOne(-4.0).solve();
    EXPECT_EQ(r.status, KernelStatus::kInfeasible);
    EXPECT_EQ(r.reason, KernelReason::kFarkasCertificate) << to_string(r.reason);
    EXPECT_GE(r.phase1_ledger.refused, 1);
}

TEST_F(LedgerOfPhaseOne, WithoutItsRuleTheCircleGoesOn) {
    Phase::ledger = Phase::Ledger::kNoRefusal;
    const KernelResult r = solve();
    expect_the_limit_of_the_phase(r);
    EXPECT_GT(r.phase1_ledger.refused, 200);
    EXPECT_EQ(r.phase1_ledger.lines, 6);
    Phase::ledger = Phase::Ledger::kOff;
    const KernelResult off = solve();
    expect_the_limit_of_the_phase(off);
    EXPECT_EQ(off.phase1_ledger.refused, 0);
    EXPECT_EQ(off.phase1_ledger.unrecorded, 0);
    EXPECT_EQ(off.phase1_ledger.lines, 0);
    EXPECT_EQ(off.labels.state, r.labels.state);
}

// The circle beside x6, which moves first, as far as the expanding tolerance of its row x6 <= 0
// lets it. The first sequence has five steps. The reset after it puts x6 back, and each of the four
// lines that the circle has written by then gives its repeat. The later resets move nothing.
TEST_F(LedgerOfPhaseOne, AResetThatHasMovedXGivesEachLineItsRepeat) {
    kernel_test::CircleOfPhaseOne p(-1.0);
    p.q = Qp{{{-3.0, 28.0, 2.0, -28.0, 1.0, 0.0, 0.0},
              {-0.25, 2.0, 0.25, -3.0, 0.0, 1.0, 0.0},
              {1.0, 1.0, 1.0, 1.0, 0.0, 0.0, 0.0},
              {-2.0, 29.0, -3.25, 31.0, 0.0, 0.0, -100.0},
              {0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 1.0}},
             {{0.0, 0.0}, {0.0, 0.0}, {-kInf, 1.0}, {-kInf, -1.0}, {-kInf, 0.0}},
             std::vector<Qp::Sides>(7, {0.0, kInf})};
    p.basic = {4, 5, 9, 10, 11};
    Phase::ledger = Phase::Ledger::kNoRefusal;
    const KernelResult r = p.solve();
    EXPECT_GE(r.counters.resets_a, 2);
    EXPECT_EQ(r.phase1_ledger.repeated, 4);
}

// There are feasible points. With every label passed over the phase asks for a proof, takes the
// second chance and ends without a verdict. No label is released, so that the ledger never goes on.
TEST_F(LedgerOfPhaseOne, WhereEveryLabelIsRefusedThereIsNoVerdict) {
    for (const std::int64_t free : {std::int64_t{0}, ReleaseLedger::kFreeReleases}) {
        SCOPED_TRACE(free);
        Phase::free_releases = free;
        Feasibility::refuses = [](Index) { return true; };
        const KernelResult r = solve();
        EXPECT_EQ(r.status, KernelStatus::kNumericalError);
        EXPECT_EQ(r.reason, KernelReason::kInfeasibleUncertified) << to_string(r.reason);
        EXPECT_EQ(r.optimality.second_ledgers, 1);
        EXPECT_EQ(r.phase1_ledger.lines, 0);
        EXPECT_EQ(r.phase1_ledger.unread, 0);
        EXPECT_EQ(r.phase1_ledger.on_at, 0);
        EXPECT_GE(r.counters.phase1_optimum_ineligible, 1);
        EXPECT_EQ(r.x, Point(6, 0.0));
    }
}

TEST_F(LedgerOfPhaseOne, AFullOneLeavesTheEndToTheIterationLimit) {
    Phase::ledger_lines = 3;
    const KernelResult r = solve();
    expect_the_limit_of_the_phase(r);
    EXPECT_EQ(r.phase1_ledger.lines, 3);
    EXPECT_GT(r.phase1_ledger.unrecorded, 200);
    EXPECT_EQ(r.phase1_ledger.refused, 0);
    EXPECT_EQ(r.optimality.second_ledgers, 0);
}

// The first release is made, and those after it that are not read, where the seam is not asked.
// Then every label is refused at each choice, and no label is released any more: that the ledger is
// read from there on is seen without a line.
TEST_F(LedgerOfPhaseOne, WhereEveryLabelIsRefusedAfterTheFreeOnesThereIsNoVerdict) {
    for (const std::int64_t free : {std::int64_t{0}, ReleaseLedger::kFreeReleases}) {
        SCOPED_TRACE(free);
        Phase::free_releases = free;
        Feasibility::refuses = [asked = 0](Index) mutable { return ++asked > 1; };
        const KernelResult r = solve();
        EXPECT_EQ(r.status, KernelStatus::kNumericalError);
        EXPECT_EQ(r.reason, KernelReason::kInfeasibleUncertified) << to_string(r.reason);
        EXPECT_EQ(r.phase1_ledger.lines, 1);
        EXPECT_EQ(r.phase1_ledger.unread, free);
        EXPECT_EQ(r.phase1_ledger.on_at, free + 2);
        EXPECT_EQ(r.phase1_ledger.switched_on, 1);
        EXPECT_EQ(r.phase1_ledger.unrecorded, 0);
        EXPECT_EQ(r.optimality.second_ledgers, 1);
    }
}

// The kernel's own rule takes the largest price and does not go round here. The second chance takes
// the smallest label until a real step, and no step of the circle is one. So the two labels of the
// first choice are refused, and it is taken at once.
class LeastIndex : public LedgerOfPhaseOne {
  protected:
    static void from_the_start() {
        Feasibility::refuses = [asked = 0](Index) mutable { return ++asked <= 2; };
    }
    // From the second choice on nothing is refused.
    static void without_the_ledger() {
        from_the_start();
        Feasibility::on_place = [places = 0](const auto &, const auto &) mutable {
            if (++places == 2) {
                Phase::ledger = Phase::Ledger::kNoRefusal;
            }
        };
    }
    std::vector<Index>
    entered(double tolerance = kernel_test::CircleOfLeastIndex::kOptimalityTolerance) {
        kernel_test::CircleOfLeastIndex c;
        std::vector<Index> labels;
        c.options.trace = [&](const TraceEvent &e) {
            if (e.kind == TraceKind::kEnter) {
                labels.push_back(e.label);
            }
        };
        r = c.solve(tolerance);
        return labels;
    }
    KernelResult r;
};

TEST_F(LeastIndex, TheLargestPriceDoesNotGoRound) {
    (void)entered();
    EXPECT_EQ(r.status, KernelStatus::kFeasible) << to_string(r.reason);
    EXPECT_EQ(r.phase1_ledger.refused, 0);
    EXPECT_EQ(r.optimality.second_ledgers, 0);
}

TEST_F(LeastIndex, EndsUnderTheLedger) {
    for (const std::int64_t free : {std::int64_t{0}, ReleaseLedger::kFreeReleases}) {
        SCOPED_TRACE(free);
        Phase::free_releases = free;
        from_the_start();
        (void)entered();
        EXPECT_EQ(r.status, KernelStatus::kFeasible) << to_string(r.reason);
        EXPECT_EQ(r.optimality.second_ledgers, 1);
        EXPECT_GE(r.phase1_ledger.refused, 3); // two of them by the seam
        EXPECT_EQ(r.phase1_ledger.on_at, free + 2);
    }
}

TEST_F(LeastIndex, WithoutTheLedgerItGoesRound) {
    for (const std::int64_t free : {std::int64_t{0}, ReleaseLedger::kFreeReleases}) {
        SCOPED_TRACE(free);
        Phase::reset();
        Phase::free_releases = free;
        without_the_ledger();
        std::vector<Index> labels = entered();
        EXPECT_EQ(r.reason, KernelReason::kPhase1Budget) << to_string(r.reason);
        EXPECT_EQ(r.x, Point(7, 0.0));
        EXPECT_GT(r.counters.zero_steps, 200);
        ASSERT_GE(labels.size(), 12U);
        labels.resize(12);
        EXPECT_EQ(labels, (std::vector<Index>{3, 4, 5, 0, 1, 2, 3, 4, 5, 0, 1, 2}));
    }
}

// With nearly exact signs x0 enters where its price was within the tolerance.
TEST_F(LeastIndex, WithASmallToleranceItDoesNotGoRound) {
    without_the_ledger();
    (void)entered(1e-9);
    EXPECT_EQ(r.status, KernelStatus::kFeasible) << to_string(r.reason);
}

// The same working sides are another place for other superbasic labels, and after each event that
// changes the costs of the phase or the sides. Every label is refused, so that no step changes the
// labels.
class PlaceOfPhaseOne : public LedgerOfPhaseOne {
  protected:
    struct Seen {
        std::vector<PlaceKey> places;
        std::vector<hc::ObjectiveRange> sums;
        KernelResult r;
    };
    static Seen see(const Qp &q, const std::vector<LabelState> &state,
                    const std::vector<NonbasicSide> &side = {}, bool move = false) {
        Seen out;
        Feasibility::refuses = [](Index) { return true; };
        Feasibility::on_place = [&](const PlaceKey &k, const hc::ObjectiveRange &sum) {
            out.places.push_back(k);
            out.sums.push_back(sum);
        };
        KernelStart start;
        start.kind = StartKind::kWarm;
        start.labels.state = state;
        start.labels.side = side;
        start.labels.side.resize(state.size(), NonbasicSide::kLower);
        KernelOptions options;
        options.move_row_sides = move;
        out.r = find_feasible_point(q.input(), start, options);
        EXPECT_FALSE(out.places.empty());
        return out;
    }
    // The labels at the end alone. No label has two sides that are equal.
    static PlaceKey labels_of(const KernelResult &r) {
        PlaceKey key;
        for (std::size_t l = 0; l < r.labels.state.size(); ++l) {
            if (r.labels.state[l] == kFreed) {
                key.add(static_cast<Index>(l), PlaceKey::Role::kFree);
            } else if (r.labels.state[l] == kOff) {
                key.add(static_cast<Index>(l), r.labels.side[l] == NonbasicSide::kLower
                                                   ? PlaceKey::Role::kAtLower
                                                   : PlaceKey::Role::kAtUpper);
            }
        }
        return key;
    }
    static PlaceKey with_event(PlaceKey key, Index event) {
        key.add(event, PlaceKey::Role::kCount);
        return key;
    }
    static constexpr auto kIn = LabelState::kBasic;
    static constexpr auto kFreed = LabelState::kSuperbasic;
    static constexpr auto kOff = LabelState::kNonbasic;
};

TEST_F(PlaceOfPhaseOne, HasTheSuperbasicLabels) {
    const Qp q{{{1.0, 1.0}}, {{1.0, kInf}}, {{0.0, 4.0}, {0.0, 4.0}}};
    const Seen a = see(q, {kFreed, kOff, kIn});
    const Seen b = see(q, {kIn, kOff, kFreed});
    EXPECT_NE(a.places[0], b.places[0]);
    EXPECT_EQ(a.places[0], see(q, {kFreed, kOff, kIn}).places[0]);
}

// x0 = 1e6 - 1e-4 misses the row by less than a tolerance that grows with the side, but by more
// than the point may at the end. The tolerances are lowered. At 1e6 - 1 the row is missed at once.
TEST_F(PlaceOfPhaseOne, HasTheReleaseOfTheRows) {
    const auto at = [](double x) {
        const Qp q{{{1.0, 1.0}}, {{1e6, kInf}}, {{0.0, x}, {0.0, 2.0}}};
        return see(q, {kOff, kOff, kIn}, {NonbasicSide::kUpper});
    };
    const Seen after = at(1e6 - 1e-4);
    const Seen without = at(1e6 - 1.0);
    ASSERT_EQ(after.r.counters.rows_released, 1);
    ASSERT_EQ(without.r.counters.rows_released, 0);
    EXPECT_EQ(after.places.back(), with_event(labels_of(after.r), 0));
    EXPECT_EQ(without.places.back(), labels_of(without.r));
}

// x0 is basic, and its bounds cross by less than the tolerance. At the start no label can move.
TEST_F(PlaceOfPhaseOne, HasTheOpening) {
    const Qp q{{{1000.0, 0.0}, {1000.0, 1.0}},
               {{-kInf, -0.6e-6}, {-kInf, 1.0}},
               {{0.0, -0.9e-9}, {0.0, 4.0}}};
    const Seen s = see(q, {kIn, kOff, kIn, kFreed});
    ASSERT_EQ(s.r.counters.bounds_opened, 1);
    ASSERT_EQ(s.r.counters.zero_steps, 0);
    EXPECT_EQ(s.places.back(), with_event(labels_of(s.r), 1));
}

TEST_F(PlaceOfPhaseOne, HasTheMoveOfTheRowSides) {
    const kernel_test::CircleOfPhaseOne p(-1.0);
    const Seen s = see(p.q, p.start().labels.state, {}, true);
    ASSERT_EQ(s.r.row_sides.moved, 1);
    EXPECT_EQ(s.places.back(), with_event(labels_of(s.r), 2));
    EXPECT_EQ(s.places[1], s.places[0]);
    // At x = 0 the last row alone is violated, by 1. It has the scale 1/64, for its norm is between
    // 32 and 64. Its side comes nearer by 15/16 of the tolerance.
    EXPECT_NEAR(s.sums[0].lo, 0x1p-6, 1e-16);
    EXPECT_NEAR(s.sums[0].hi, 0x1p-6, 1e-16);
    const double moved = 0x1p-6 * (1.0 - 0.9375 * p.q.input().feasibility_tolerance);
    EXPECT_NEAR(s.sums.back().lo, moved, 1e-16);
    EXPECT_NEAR(s.sums.back().hi, moved, 1e-16);
}

// One label is released before the sides move and one after it; all others are refused. The second
// release is a milestone without a real step, because the phase lowers another function by then.
TEST_F(PlaceOfPhaseOne, AfterAnEventTheNextReleaseIsAMilestone) {
    const kernel_test::CircleOfPhaseOne p(-1.0);
    double first = 0.0;
    int left = 1;
    Feasibility::on_place = [&](const PlaceKey &, const hc::ObjectiveRange &sum) {
        if (first == 0.0) {
            first = sum.lo;
        } else if (sum.hi < first) {
            first = -1.0;
            left = 1;
        }
    };
    Feasibility::refuses = [&](Index) { return left-- <= 0; };
    KernelOptions options = p.options;
    options.move_row_sides = true;
    const KernelResult r = find_feasible_point(p.q.input(), p.start(), options);
    ASSERT_EQ(r.row_sides.moved, 1);
    EXPECT_EQ(first, -1.0);
    EXPECT_EQ(r.optimality.second_ledgers, 1); // before it: the first line is forgotten
    EXPECT_EQ(r.phase1_ledger.lines, 1);
    EXPECT_EQ(r.phase1_ledger.milestones, 2);
}

// The row is violated by 1, and its activity is the difference of two large numbers: what that may
// be off by is far more than the rounding of the violation.
TEST_F(PlaceOfPhaseOne, TheValueAllowsForTheErrorOfTheActivities) {
    const Qp q{{{1.0, -1.0}}, {{1.0, kInf}}, {{0x1p20, 0x1p21}, {0x1p20, 0x1p21}}};
    const Seen s = see(q, {kOff, kOff, kIn});
    const hc::ObjectiveRange &sum = s.sums[0];
    EXPECT_GT(sum.lo, 0.25);
    EXPECT_LE(sum.lo, 1.0);
    EXPECT_GT(sum.hi - sum.lo, 0x1p-33);
    EXPECT_LT(sum.hi - sum.lo, 0x1p-27);
}

// Each label is at 0 and lowers the violation, x2 the most. All are refused at first.
class SecondChanceOfPhaseOne : public LedgerOfPhaseOne {
  protected:
    static std::vector<Index> entered(const Qp &q, bool refused, std::vector<Index> *left = {},
                                      Phase1LedgerCounters *counters = {}) {
        if (refused) {
            Feasibility::refuses = [calls = 0](Index) mutable { return ++calls <= 3; };
        } else {
            Feasibility::refuses = nullptr;
        }
        std::vector<Index> out;
        KernelOptions options;
        options.trace = [&](const TraceEvent &e) {
            if (e.kind == TraceKind::kEnter) {
                out.push_back(e.label);
            } else if (e.kind == TraceKind::kExchange && left != nullptr) {
                left->push_back(e.label);
            }
        };
        const std::size_t labels = q.lower.size() + q.row_lower.size();
        KernelStart start;
        start.kind = StartKind::kWarm;
        start.labels.state.assign(labels, LabelState::kNonbasic);
        start.labels.side.assign(labels, NonbasicSide::kLower);
        for (std::size_t i = 0; i < q.row_lower.size(); ++i) {
            // The variables from x3 on are fixed by a row each, the other rows have their slack.
            const bool own = 3 + i < q.lower.size();
            start.labels.state[own ? 3 + i : q.lower.size() + i] = LabelState::kBasic;
        }
        const KernelResult r = find_feasible_point(q.input(), start, options);
        EXPECT_EQ(r.status, KernelStatus::kFeasible) << to_string(r.reason);
        EXPECT_EQ(r.optimality.second_ledgers, refused ? 1 : 0);
        if (counters != nullptr) {
            *counters = r.phase1_ledger;
        }
        return out;
    }
};

TEST_F(SecondChanceOfPhaseOne, EachReleaseAfterARealStepIsAMilestone) {
    const Qp q{{{1.0, 2.0, 3.0}}, {{5.5, kInf}}, {kUnitBox, kUnitBox, kUnitBox}};
    Phase1LedgerCounters c;
    EXPECT_EQ(entered(q, false, nullptr, &c), (std::vector<Index>{2, 1, 0}));
    EXPECT_EQ(c.milestones, 3);
    EXPECT_EQ(c.on_at, 0);
}

// The row x0 <= 64 x2 is met with equality: x0 goes as far as the expanding tolerance lets it. What
// that misses the row by weighs less than what the second row gains, so that the value is lower.
// But it is not a real step: the release of x1 is no milestone, and that of x2 is.
TEST_F(SecondChanceOfPhaseOne, AReleaseAfterAStepOfTheExpandingToleranceIsNoMilestone) {
    const Qp q{{{1.0, 0.0, -64.0}, {1.0, 2.0, 3.0}},
               {{-kInf, 0.0}, {2.5, kInf}},
               {kUnitBox, kUnitBox, kUnitBox}};
    std::vector<hc::ObjectiveRange> sums;
    Feasibility::on_place = [&](const PlaceKey &, const hc::ObjectiveRange &sum) {
        sums.push_back(sum);
    };
    Phase1LedgerCounters c;
    EXPECT_EQ(entered(q, true, nullptr, &c), (std::vector<Index>{0, 1, 2}));
    ASSERT_GE(sums.size(), 3U);
    EXPECT_LT(sums[2].hi, sums[1].lo); // after the step of x0, before that of x1
    EXPECT_EQ(c.milestones, 2);
    EXPECT_EQ(c.on_at, 2);
}

// The first step goes to a bound, and is a real one.
TEST_F(SecondChanceOfPhaseOne, TakesTheSmallestLabelUntilTheNextRealStep) {
    const Qp q{{{1.0, 2.0, 3.0}}, {{5.5, kInf}}, {kUnitBox, kUnitBox, kUnitBox}};
    EXPECT_EQ(entered(q, false), (std::vector<Index>{2, 1, 0}));
    EXPECT_EQ(entered(q, true), (std::vector<Index>{0, 2, 1}));
}

// The first step ends where the first row is met.
TEST_F(SecondChanceOfPhaseOne, EndsAtABreakpointToo) {
    const Qp q{{{1.0, 0.0, 0.0}, {0.0, 2.0, 3.0}},
               {{0.5, kInf}, {4.5, kInf}},
               {kUnitBox, kUnitBox, kUnitBox}};
    EXPECT_EQ(entered(q, true), (std::vector<Index>{0, 2, 1}));
}

// The row x0 <= 0 is met with equality: x0 goes as far as the expanding tolerance lets it.
TEST_F(SecondChanceOfPhaseOne, GoesOnAfterAStepOfTheExpandingToleranceAlone) {
    const Qp q{{{1.0, 0.0, 0.0}, {1.0, 2.0, 3.0}},
               {{-kInf, 0.0}, {4.5, kInf}},
               {kUnitBox, kUnitBox, kUnitBox}};
    EXPECT_EQ(entered(q, true), (std::vector<Index>{0, 1, 2}));
}

// x0 moves x3 half as fast as x4, and both are at their upper bounds.
TEST_F(SecondChanceOfPhaseOne, TheSmallestLabelStopsTheStepToo) {
    const Qp q{{{1.0, 0.0, 0.0, -2.0, 0.0}, {1.0, 0.0, 0.0, 0.0, -1.0}, {1.0, 2.0, 3.0, 0.0, 0.0}},
               {{0.0, 0.0}, {0.0, 0.0}, {4.5, kInf}},
               {kUnitBox, kUnitBox, kUnitBox, {-1.0, 0.0}, {-1.0, 0.0}}};
    std::vector<Index> left;
    EXPECT_EQ(entered(q, true, &left), (std::vector<Index>{0, 1, 2}));
    ASSERT_FALSE(left.empty());
    EXPECT_EQ(left[0], 3);
}

// The circle with x0 and x2 exchanged. After one lap x0 is refused by its line and x2, which leads
// on, by the test. The new ledger does not know x0.
TEST_F(SecondChanceOfPhaseOne, BeginsWithAnEmptyLedger) {
    kernel_test::CircleOfPhaseOne p(-1.0);
    p.q = Qp{{{2.0, 28.0, -3.0, -28.0, 1.0, 0.0},
              {0.25, 2.0, -0.25, -3.0, 0.0, 1.0},
              {1.0, 1.0, 1.0, 1.0, 0.0, 0.0},
              {-3.25, 29.0, -2.0, 31.0, 0.0, 0.0}},
             {{0.0, 0.0}, {0.0, 0.0}, {-kInf, 1.0}, {-kInf, -1.0}},
             std::vector<Qp::Sides>(6, {0.0, kInf})};
    std::vector<Index> in;
    Feasibility::refuses = [&, done = false](Index) mutable {
        return in.size() == 6 && !std::exchange(done, true);
    };
    p.options.trace = [&](const TraceEvent &e) {
        if (e.kind == TraceKind::kEnter) {
            in.push_back(e.label);
        }
    };
    const KernelResult r = p.solve();
    EXPECT_EQ(r.status, KernelStatus::kFeasible) << to_string(r.reason);
    EXPECT_EQ(r.optimality.second_ledgers, 1);
    ASSERT_GE(in.size(), 7U);
    EXPECT_EQ(in[0], 0);
    EXPECT_EQ(in[6], 0);
}

// x2 is refused once, x3 moves, and then x2 does. Where no label is left none is refused, and the
// bounds of x0 are opened.
TEST_F(SecondChanceOfPhaseOne, IsNotTakenForARefusalOfAnEarlierChoice) {
    const Qp q{{{1000.0, 0.0, 0.0, 0.0}, {1000.0, 1.0, 0.0, 0.0}, {0.0, 0.0, 1.0, 1.0}},
               {{-kInf, -0.6e-6}, {-kInf, 1.0}, {1.5, kInf}},
               {{0.0, -0.9e-9}, {0.0, 4.0}, kUnitBox, kUnitBox}};
    Feasibility::refuses = [calls = 0](Index) mutable { return ++calls <= 1; };
    const KernelResult r = find_feasible_point(q.input(), {}, {});
    EXPECT_EQ(r.status, KernelStatus::kFeasible) << to_string(r.reason);
    EXPECT_EQ(r.phase1_ledger.refused, 1);
    EXPECT_EQ(r.counters.bounds_opened, 1);
    EXPECT_EQ(r.optimality.second_ledgers, 0);
}

// x3 would lower the violation too, but may not enter the basis. That is not the cause as long as a
// label is refused beside it.
class SecondChanceBesideABarredLabel : public SecondChanceOfPhaseOne {
  protected:
    static KernelResult solve(double side) {
        const Qp q{{{1.0, 2.0, 3.0, 4.0}}, {{side, kInf}}, std::vector<Qp::Sides>(4, kUnitBox)};
        Feasibility::bars = [](Index l) { return l == 3; };
        KernelStart start;
        start.kind = StartKind::kWarm;
        start.labels.state.assign(5, LabelState::kNonbasic);
        start.labels.state[4] = LabelState::kBasic;
        start.labels.side.assign(5, NonbasicSide::kLower);
        return find_feasible_point(q.input(), start, {});
    }
};

TEST_F(SecondChanceBesideABarredLabel, IsTaken) {
    Feasibility::refuses = [calls = 0](Index) mutable { return ++calls <= 3; };
    const KernelResult r = solve(5.5);
    EXPECT_EQ(r.status, KernelStatus::kFeasible) << to_string(r.reason);
    EXPECT_EQ(r.optimality.second_ledgers, 1);
    EXPECT_EQ(r.x[3], 0.0);
}

// Afterwards the barred label ends the solve, and so it does where none is refused.
TEST_F(SecondChanceBesideABarredLabel, IsTakenOnce) {
    Feasibility::refuses = [](Index) { return true; };
    KernelResult r = solve(5.5);
    EXPECT_EQ(r.status, KernelStatus::kNumericalError);
    EXPECT_EQ(r.basis_reason, BasisReason::kRepairBarred);
    EXPECT_EQ(r.optimality.second_ledgers, 1);
    Feasibility::refuses = nullptr;
    r = solve(6.5);
    EXPECT_EQ(r.basis_reason, BasisReason::kRepairBarred);
    EXPECT_EQ(r.optimality.second_ledgers, 0);
    EXPECT_EQ(r.x, (Point{1.0, 1.0, 1.0, 0.0}));
}

// The proof is asked for on the way to the second chance, and it alone gives this word.
TEST_F(SecondChanceBesideABarredLabel, AProofIsStillAProof) {
    Feasibility::refuses = [](Index) { return true; };
    const KernelResult r = solve(10.5);
    EXPECT_EQ(r.status, KernelStatus::kInfeasible);
    EXPECT_EQ(r.reason, KernelReason::kFarkasCertificate) << to_string(r.reason);
    EXPECT_EQ(r.optimality.second_ledgers, 0);
}

// Before the opening of a pair, which is not needed here.
TEST_F(SecondChanceOfPhaseOne, ComesBeforeAnOpening) {
    const Qp q{{{1.0, 1.0}}, {{1.5, kInf}}, {kUnitBox, {1.0, 1.0 - 1e-10}}};
    Feasibility::refuses = [calls = 0](Index) mutable { return ++calls <= 1; };
    const KernelResult r = find_feasible_point(q.input(), {}, {});
    EXPECT_EQ(r.status, KernelStatus::kFeasible) << to_string(r.reason);
    EXPECT_EQ(r.optimality.second_ledgers, 1);
    EXPECT_EQ(r.counters.bounds_opened, 0);
}

// A proof does not depend on what was refused, and is asked for first.
TEST_F(SecondChanceOfPhaseOne, ComesAfterTheProof) {
    const Qp q{{{1.0, 1.0}}, {{3.0, kInf}}, {kUnitBox, kUnitBox}};
    Feasibility::refuses = [](Index) { return true; };
    const KernelResult r = find_feasible_point(q.input(), {}, {});
    EXPECT_EQ(r.status, KernelStatus::kInfeasible);
    EXPECT_EQ(r.reason, KernelReason::kFarkasCertificate) << to_string(r.reason);
    EXPECT_EQ(r.optimality.second_ledgers, 0);
}

// There is one in a solve. Phase 1 has taken it.
TEST_F(SecondChanceOfPhaseOne, IsTheOnlyOneOfTheSolve) {
    Qp q{{{1.0, 1.0}}, {{0.5, kInf}}, {kUnitBox, kUnitBox}};
    q.cost = {-1.0, -1.0};
    Feasibility::refuses = [calls = 0](Index) mutable { return ++calls <= 2; };
    Phase::refuses = [](Index) { return true; };
    const KernelResult r = minimize(q.input(), {}, {});
    EXPECT_EQ(r.status, KernelStatus::kInexact) << to_string(r.reason);
    EXPECT_EQ(r.optimality.second_ledgers, 1);
    EXPECT_EQ(r.reduced.stops_passed_over, 1);
}

} // namespace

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
    // The label may be released again where the step was not made, which the ledger refuses.
    void SetUp() override {
        Phase::reset();
        Phase::ledger = Phase::Ledger::kNoRefusal;
    }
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
    static Pair coupled(double limit) { // test_release_ledger.cpp
        return {1.0, 3.0, 10.0, {-0.9 * limit, -1.5 * limit}};
    }
    const Pair coupled_ = coupled(kEps);
};

TEST_F(AskedNewtonStep, WithoutAFactorDoesNotEndTheSolve) {
    take_away(true);
    const KernelResult r = solve(coupled_);
    expect_the_step_after_all(r);
    EXPECT_EQ(r.optimality.releases_turned, 2);
    EXPECT_EQ(r.optimality.turned_run_max, 2);
}

// The step is given up as without a factor. But the matrix was formed for its bound, and with the
// same labels and factors it has none the next time either: no label is released any more. Both
// multipliers are within the limit of an end, and only the second order is left open.
TEST_F(AskedNewtonStep, WithoutABoundNoOtherLabelIsReleased) {
    take_away(false);
    Phase::late_size = 10.0; // in limits of its column, in which the step before is measured
    const KernelResult r = solve(coupled_);
    EXPECT_EQ(r.status, KernelStatus::kInexact);
    EXPECT_EQ(r.reason, KernelReason::kSecondOrderUnverified) << to_string(r.reason);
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
        const Point values{1.0, 3.0, 3.0, 10.0};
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
            const KernelResult r = solve_with_a_rate(
                size, {-0.9 * rule.limit, -1.5 * rule.limit, 0.0}, rule.options());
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
    void SetUp() override { Phase::reset(); }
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

// Without either x stays, and x1 would be released, turned and put back for ever. With the second
// ledger the same happens once more.
TEST_F(StepWithinNoise, IfItIsNotMadeTheLabelIsPassedOver) {
    Phase::refuses_descent = [](bool) { return true; };
    Phase::on_change = [](hc::ObjectiveChange &c, hc::Index) { c.falls = false; };
    const KernelResult r = solve();
    EXPECT_EQ(r.x, (Point{0.0, 0.0}));
    EXPECT_EQ(r.optimality.second_ledgers, 1);
    EXPECT_EQ(r.optimality.releases_turned, 2);
    EXPECT_EQ(r.reduced.stationary_kept, 2);
    EXPECT_GE(r.optimality.releases_refused, 2);
    EXPECT_EQ(r.reduced.stops_passed_over, 1);
    EXPECT_EQ(r.status, KernelStatus::kInexact);
    EXPECT_EQ(r.reason, KernelReason::kStationarity) << to_string(r.reason);
}

class Ledger : public ::testing::Test {
  protected:
    void SetUp() override { Phase::reset(); }
    void TearDown() override { Phase::reset(); }
    static void expect_the_iteration_limit(const KernelResult &r) {
        EXPECT_EQ(r.status, KernelStatus::kIterationLimit) << to_string(r.reason);
        EXPECT_EQ(r.x, Point(6, 0.0));
        EXPECT_GT(r.optimality.released, 400);
    }
};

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
// second chance and ends without a verdict.
TEST_F(LedgerOfPhaseOne, WhereEveryLabelIsRefusedThereIsNoVerdict) {
    Feasibility::refuses = [](Index) { return true; };
    const KernelResult r = solve();
    EXPECT_EQ(r.status, KernelStatus::kNumericalError);
    EXPECT_EQ(r.reason, KernelReason::kInfeasibleUncertified) << to_string(r.reason);
    EXPECT_EQ(r.optimality.second_ledgers, 1);
    EXPECT_EQ(r.phase1_ledger.lines, 0);
    EXPECT_GE(r.counters.phase1_optimum_ineligible, 1);
    EXPECT_EQ(r.x, Point(6, 0.0));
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
    static std::vector<Index> entered(const Qp &q, bool refused, std::vector<Index> *left = {}) {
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
        return out;
    }
};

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

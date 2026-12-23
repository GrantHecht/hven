// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// The optimality phase of the QP kernel where a step is refused, a pivot is small or a call of the
// basis layer fails, scripted through OptimalityPhaseSeam and BasisFactorSeam.

#include <algorithm>
#include <cfenv>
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
using hven::detail::basis::UpdateOutcome;
using hven::detail::cert::DualRule;
using hven::detail::cert::ObjectiveChange;
using hven::kernel_test::events;
using hven::kernel_test::kInf;
using hven::kernel_test::Qp;
using S = LabelState;
using Factor = hven::detail::testing::BasisFactorSeam;
using Phase = hven::detail::testing::OptimalityPhaseSeam;
using Phase1 = hven::detail::testing::FeasibilityKernelSeam;

constexpr double kNan = std::numeric_limits<double>::quiet_NaN();
const std::vector<double> kOptimum{10.0, -6.0};

class OptimalityPhaseSeams : public ::testing::Test {
  protected:
    OptimalityPhaseSeams() { q.cost = {-2.0, -1.0}; }
    void SetUp() override { reset(); }
    void TearDown() override { reset(); }
    static void reset() {
        Factor::reset();
        Phase::reset();
        Phase1::reset();
    }
    KernelResult solve() {
        trace.clear();
        KernelOptions o = options;
        o.trace = [this](const TraceEvent &e) {
            trace.push_back(e);
            if (on_event) {
                on_event(e);
            }
        };
        return minimize(q.input(), start, o);
    }
    std::vector<double> steps() const {
        std::vector<double> out;
        for (const TraceEvent &e : events(trace, TraceKind::kStep)) {
            out.push_back(e.value);
        }
        return out;
    }
    // x0 and the slack of row 0: x0 is superbasic at 0, everything else is held at a bound.
    void one_mover(std::size_t n) {
        start.kind = StartKind::kWarm;
        start.labels.state.assign(n + 1, S::kNonbasic);
        start.labels.state.front() = S::kSuperbasic;
        start.labels.state.back() = S::kBasic;
        start.labels.side.assign(n + 1, NonbasicSide::kLower);
    }

    // No proof of a descent: neither a rounded one nor by the exact change of the objective.
    static void no_descent_is_shown() {
        Phase::refuses_descent = [](bool) { return true; };
        Phase::on_change = [](ObjectiveChange &c, Index) { c.valid = false; };
    }
    // Every step costs 2^-54.
    static void every_step_is_booked() {
        Phase::refuses_descent = [](bool) { return true; };
        Phase::on_change = [](ObjectiveChange &c, Index) { c = {true, false, 0x1p-54}; };
    }

    // x0 goes to the row at 4 and replaces its slack; x1 goes down and takes x0 to its bound.
    Qp q{{{1.0, 1.0}}, {{-kInf, 4.0}}, {{-10.0, 10.0}, {-10.0, 10.0}}};
    KernelStart start;
    KernelOptions options;
    std::vector<TraceEvent> trace;
    std::function<void(const TraceEvent &)> on_event;
};

TEST_F(OptimalityPhaseSeams, WithoutAFault) {
    const KernelResult r = solve();
    EXPECT_EQ(r.status, KernelStatus::kOptimal) << to_string(r.reason);
    EXPECT_EQ(r.x, kOptimum);
    EXPECT_EQ(steps(), (std::vector<double>{4.0, 6.0}));
}

// ---- a step that is not certified --------------------------------------------------------------

TEST_F(OptimalityPhaseSeams, ARefusedStepIsReadOnceMoreByExactSums) {
    int asked = 0;
    Phase::refuses_descent = [&](bool exact) {
        ++asked;
        return !exact;
    };
    const KernelResult r = solve();
    EXPECT_EQ(r.x, kOptimum);
    EXPECT_EQ(asked, 4);
    EXPECT_EQ(r.optimality.exact_line_models, 2);
    EXPECT_EQ(steps(), (std::vector<double>{4.0, 6.0}));
}

TEST_F(OptimalityPhaseSeams, AStepThatIsNeverCertifiedChangesNothing) {
    no_descent_is_shown();
    KernelResult r = solve();
    EXPECT_EQ(r.status, KernelStatus::kInexact);
    EXPECT_EQ(r.reason, KernelReason::kStationarity);
    EXPECT_EQ(r.x, (std::vector<double>{0.0, 0.0}));
    EXPECT_EQ(r.labels.state, (std::vector<S>{S::kTemporary, S::kTemporary, S::kBasic}));
    EXPECT_EQ(r.optimality.releases_undone, 4); // each label, and so after the second chance
    EXPECT_TRUE(steps().empty());

    Phase::reset();
    Phase::refuses_end_point = [] { return true; };
    r = solve();
    EXPECT_EQ(r.status, KernelStatus::kNumericalError);
    EXPECT_EQ(r.reason, KernelReason::kFeasibilityUncertified);
    EXPECT_EQ(r.rows_beyond_tol, 0);
    EXPECT_EQ(r.within_rounding_only, -1); // with this reason only phase 1 alone speaks of the rows
    EXPECT_EQ(r.x, (std::vector<double>{0.0, 0.0}));
    EXPECT_EQ(r.labels.state, (std::vector<S>{S::kTemporary, S::kTemporary, S::kBasic}));
    EXPECT_EQ(r.end_row, 0);
    EXPECT_TRUE(steps().empty());
}

// A side that was left for nothing is on its bound again, a row with its shift.
TEST_F(OptimalityPhaseSeams, ASideLeftForNothingIsTakenBack) {
    start.kind = StartKind::kWarm;
    start.x = {4.0, 0.0};
    start.labels.state = {S::kBasic, S::kNonbasic, S::kNonbasic};
    start.labels.side = {NonbasicSide::kLower, NonbasicSide::kLower, NonbasicSide::kUpper};
    q.lower[1] = 0.0;
    q.cost = {1.0, 1.0};
    const KernelResult free = solve();
    EXPECT_EQ(events(trace, TraceKind::kEnter).front().label, 2);
    EXPECT_EQ(free.x, (std::vector<double>{-10.0, 0.0}));
    no_descent_is_shown();
    const KernelResult r = solve();
    EXPECT_EQ(r.reason, KernelReason::kMultiplierSign);
    EXPECT_EQ(r.x, start.x);
    EXPECT_EQ(r.labels.state, start.labels.state);
    EXPECT_EQ(r.labels.side, start.labels.side);
    EXPECT_EQ(r.optimality.releases_undone, 2); // and once more after the second chance
}

// A side within reach of its expansion is added at the present x where its step is refused.
TEST_F(OptimalityPhaseSeams, ASideCloseByIsAddedWithoutAStep) {
    q = Qp{{{1.0, 1.0}}, {{-kInf, 0.0}}, {{-1.0, 1.0}, {0.0, 0.0}}};
    q.cost = {-1.0, 0.0};
    one_mover(2);
    Phase::refuses_descent = [](bool) { return true; };
    const KernelResult r = solve();
    EXPECT_EQ(r.status, KernelStatus::kOptimal) << to_string(r.reason);
    EXPECT_EQ(r.x[0], 0.0);
    EXPECT_EQ(steps(), std::vector<double>{0.0});
    EXPECT_EQ(r.counters.zero_steps, 1);
    EXPECT_EQ(r.shift[0], 0.0);
    EXPECT_EQ(r.labels.state, (std::vector<S>{S::kBasic, S::kNonbasic, S::kNonbasic}));
    EXPECT_EQ(r.optimality.exact_line_models, 0);
    EXPECT_EQ(r.optimality.steps, 0);
}

// ---- a step whose rounding costs more than it gains ---------------------------------------------

// x0 is stopped by its upper bound, then by its lower one. The second time the step is not made:
// the point and the labels are those before the label was released.
TEST_F(OptimalityPhaseSeams, ALabelIsBookedOnce) {
    q = Qp{{{2.0, 2.0}}, {{-kInf, 2.0}}, {{-2.0, 1.0}, {0.0, 3.0}}};
    q.cost = {-2.0, -3.0};
    every_step_is_booked();
    const KernelResult r = solve();
    EXPECT_EQ(r.reason, KernelReason::kStationarity);
    EXPECT_EQ(r.x, (std::vector<double>{1.0, 0.0}));
    EXPECT_EQ(r.optimality.steps, 1);
    EXPECT_EQ(r.optimality.steps_booked, 1);
    EXPECT_EQ(r.optimality.releases_undone, 3);  // with fresh factors, and after the second chance
    EXPECT_EQ(r.optimality.ledger_stretches, 2); // from the start, and from the booked step
    EXPECT_EQ(r.optimality.ledger_steps, 0);
    EXPECT_LE(r.optimality.step_ascent_hi, 0x1p-54 + 0x1p-106);
    options.max_iterations = static_cast<int>(r.iterations) - 1;
    const KernelResult before = solve();
    EXPECT_EQ(before.reason, KernelReason::kIterationCap);
    EXPECT_EQ(r.x, before.x);
    EXPECT_EQ(r.labels.state, before.labels.state);
    EXPECT_EQ(r.labels.side, before.labels.side);
    EXPECT_EQ(r.shift, before.shift);
}

// x0 is stopped twice, with a reset between.
TEST_F(OptimalityPhaseSeams, AfterAResetALabelIsBookedAgain) {
    q = Qp{{{2.0, -2.0, 2.0}}, {{-kInf, 1.0}}, {{-1.0, 2.0}, {-1.0, 3.0}, {-3.0, 1.0}}};
    q.cost = {1.0, 4.0, 2.0};
    every_step_is_booked();
    std::vector<Index> stopped;
    std::vector<std::size_t> resets;
    Phase::on_change = [&](ObjectiveChange &c, Index label) {
        c = {true, false, 0x1p-54};
        stopped.push_back(label);
    };
    on_event = [&](const TraceEvent &e) {
        if (e.kind == TraceKind::kReset) {
            resets.push_back(stopped.size());
        }
    };
    const KernelResult r = solve();
    EXPECT_EQ(r.status, KernelStatus::kOptimal) << to_string(r.reason);
    EXPECT_EQ(stopped, (std::vector<Index>{3, 1, 0, 2, 0}));
    ASSERT_FALSE(resets.empty());
    EXPECT_EQ(resets.front(), 4U);
    EXPECT_EQ(r.optimality.steps_booked, 5);
    EXPECT_GE(r.optimality.step_ascent_hi, 5.0 * 0x1p-54);
    EXPECT_LE(r.optimality.step_ascent_hi, 5.0 * 0x1p-54 * (1.0 + 0x1p-48));
}

// The reset after four steps loses the end point, and the feasibility phases go on. What was booked
// before them does not count afterwards: x0 stops a step a second time.
TEST_F(OptimalityPhaseSeams, AfterAReentryALabelIsBookedAgain) {
    q = Qp{{{2.0, -2.0, 2.0}}, {{-kInf, 1.0}}, {{-1.0, 2.0}, {-1.0, 3.0}, {-3.0, 1.0}}};
    q.cost = {1.0, 4.0, 2.0};
    every_step_is_booked();
    int resets = 0;
    bool at_reset = false;
    on_event = [&](const TraceEvent &e) {
        at_reset = at_reset || (e.kind == TraceKind::kReset && resets++ == 0);
    };
    Phase::refuses_end_point = [&] { return std::exchange(at_reset, false); };
    const KernelResult r = solve();
    EXPECT_EQ(r.status, KernelStatus::kOptimal) << to_string(r.reason);
    EXPECT_EQ(r.x, (std::vector<double>{-1.0, -1.0, -3.0}));
    EXPECT_EQ(r.optimality.reentries, 1);
    EXPECT_EQ(r.optimality.starts, 2);
    EXPECT_EQ(r.optimality.steps_booked, 5);
}

// x0 is stopped at 0 by the row, which then takes it along with x1 to its bound 1. There x1 is on
// its own bound. The expansion allows a short step where the distance is 0; it is refused, and the
// side is added without one: a step of length 0, one of length 1 that is booked, and one of length
// 0.
TEST_F(OptimalityPhaseSeams, OnlyAStepWithADescentEndsARunOfZeroSteps) {
    q = Qp{{{1.0, -1.0}}, {{-kInf, 0.0}}, {{0.0, 1.0}, {0.0, 1.0}}};
    q.cost = {-2.0, -2.0};
    every_step_is_booked();
    KernelResult r = solve();
    EXPECT_EQ(r.status, KernelStatus::kOptimal) << to_string(r.reason);
    EXPECT_EQ(r.x, (std::vector<double>{1.0, 1.0}));
    EXPECT_EQ(steps(), (std::vector<double>{0.0, 1.0, 0.0}));
    EXPECT_EQ(r.optimality.steps_booked, 1);
    EXPECT_EQ(r.counters.zero_step_run_max, 2);
    // The same with the true change of the objective, -4.
    Phase::on_change = nullptr;
    r = solve();
    EXPECT_EQ(steps(), (std::vector<double>{0.0, 1.0, 0.0}));
    EXPECT_EQ(r.optimality.steps_exact_descent, 1);
    EXPECT_EQ(r.counters.zero_step_run_max, 1);
}

// A step is counted when it is made, also one whose descent only the exact change shows.
TEST_F(OptimalityPhaseSeams, AnExactDescentIsCountedWithItsStep) {
    q = Qp{{}, {}, {{0.0, 1.0}}};
    q.cost = {-1.0};
    start.kind = StartKind::kWarm;
    start.x = {1.0 - 0x1p-53};
    start.labels.state = {S::kSuperbasic};
    start.labels.side = {NonbasicSide::kLower};
    EXPECT_EQ(solve().optimality.steps_exact_descent, 1);
    Phase::refuses_end_point = [] { return true; };
    const KernelResult r = solve();
    EXPECT_EQ(r.reason, KernelReason::kFeasibilityUncertified);
    EXPECT_EQ(r.optimality.steps, 0);
    EXPECT_EQ(r.optimality.steps_exact_descent, 0);
}

// The way of x0 to its bound is 2^-53 and the slope -1/16. x1 goes along by 5/4 of the way and is
// rounded up to 2^-52, which costs 3/4 2^-52: together the objective rises by 2^-54. The start of a
// solve puts x1 onto the row, so the point is set where the phase begins.
class OptimalityPhaseBooked : public OptimalityPhaseSeams {
  protected:
    OptimalityPhaseBooked() {
        q = Qp{{{-1.25, 1.0}}, {{-0.25, -0.25}}, {{0.0, 1.0}, {0.0, 2.0}}};
        q.cost = {-1.0, 0.75};
        start.kind = StartKind::kWarm;
        start.x = before;
        start.labels.state = {S::kSuperbasic, S::kBasic, S::kNonbasic};
        start.labels.side.assign(3, NonbasicSide::kLower);
    }
    void SetUp() override {
        reset();
        Phase1::on_end_point = [this](std::span<double> x) {
            std::copy(before.begin(), before.end(), x.begin());
        };
    }
    static void expect_cost(const KernelResult &r) { // 2^-54 and at most one double above
        EXPECT_EQ(r.optimality.steps_booked, 1);
        EXPECT_GE(r.optimality.step_ascent_hi, 0x1p-54);
        EXPECT_LE(r.optimality.step_ascent_hi, 0x1p-54 + 0x1p-106);
        EXPECT_FALSE(r.optimality.ascent_unbounded);
    }
    const std::vector<double> before{1.0 - 0x1p-53, 1.0};
    const std::vector<double> after{1.0, 1.0 + 0x1p-52};
};

TEST_F(OptimalityPhaseBooked, TheStepIsMadeAndItsCostReported) {
    const KernelResult r = solve();
    EXPECT_EQ(r.status, KernelStatus::kOptimal) << to_string(r.reason);
    EXPECT_EQ(r.x, after);
    EXPECT_EQ(r.labels.state, (std::vector<S>{S::kNonbasic, S::kBasic, S::kNonbasic}));
    EXPECT_EQ(r.labels.side[0], NonbasicSide::kUpper);
    EXPECT_EQ(r.optimality.steps, 1);
    EXPECT_EQ(r.optimality.steps_exact_descent, 0);
    expect_cost(r);
}

TEST_F(OptimalityPhaseBooked, NothingIsBookedBeforeTheEndPointHasPassed) {
    Phase::refuses_end_point = [] { return true; };
    const KernelResult r = solve();
    EXPECT_EQ(r.reason, KernelReason::kFeasibilityUncertified);
    EXPECT_EQ(r.x, before);
    EXPECT_EQ(r.optimality.steps_booked, 0);
    EXPECT_EQ(r.optimality.step_ascent_hi, 0.0);
}

TEST_F(OptimalityPhaseBooked, ARiseWithoutABoundIsSaidToHaveNone) {
    Phase::on_change = [](ObjectiveChange &c, Index label) {
        EXPECT_EQ(label, 0);
        EXPECT_TRUE(c.valid);
        EXPECT_FALSE(c.falls);
        EXPECT_EQ(c.hi, 0x1p-54);
        c.hi = std::numeric_limits<double>::max();
    };
    const KernelResult r = solve();
    EXPECT_EQ(r.status, KernelStatus::kOptimal) << to_string(r.reason);
    EXPECT_EQ(r.x, after);
    EXPECT_EQ(r.optimality.steps_booked, 1);
    EXPECT_TRUE(r.optimality.ascent_unbounded);
    EXPECT_TRUE(std::isfinite(r.optimality.step_ascent_hi));
}

// x0 is basic and is to leave for x1, which may not enter. x1 has moved: the step stays.
TEST_F(OptimalityPhaseBooked, AnExchangeThatIsGivenUpKeepsTheStepAndItsCost) {
    start.labels.state = {S::kBasic, S::kSuperbasic, S::kNonbasic};
    Phase::on_entering = [](EnteringColumn &c) { c.allowed = false; };
    const KernelResult r = solve();
    EXPECT_EQ(r.reason, KernelReason::kBasis);
    EXPECT_EQ(r.basis_reason, BasisReason::kRepairBarred);
    EXPECT_EQ(r.x, after);
    EXPECT_EQ(r.labels.state, (std::vector<S>{S::kBasic, S::kSuperbasic, S::kNonbasic}));
    expect_cost(r);
}

// ---- the direction -----------------------------------------------------------------------------

// A direction is formed downhill. One that points uphill is turned.
TEST_F(OptimalityPhaseSeams, ADirectionThatPointsUphillIsTurned) {
    for (const bool uphill : {false, true}) {
        SCOPED_TRACE(uphill);
        int formed = 0;
        Phase::on_direction = [&](std::span<double> d, bool) {
            ++formed;
            EXPECT_LT(q.cost[0] * d[0] + q.cost[1] * d[1], 0.0);
            for (double &v : d) {
                v = uphill ? -v : v;
            }
        };
        const KernelResult r = solve();
        EXPECT_EQ(formed, 2);
        EXPECT_EQ(r.status, KernelStatus::kOptimal) << to_string(r.reason);
        EXPECT_EQ(r.x, kOptimum);
        EXPECT_EQ(steps(), (std::vector<double>{4.0, 6.0}));
    }
}

// Without a slope there is nothing whose descent could be uncertified.
TEST_F(OptimalityPhaseSeams, ADirectionWithoutASlope) {
    Phase::on_direction = [](std::span<double> d, bool) {
        d[0] = 1.0;
        d[1] = -2.0;
    };
    const KernelResult r = solve();
    EXPECT_EQ(r.status, KernelStatus::kInexact);
    EXPECT_EQ(r.reason, KernelReason::kStationarity); // both labels are held again
    EXPECT_EQ(r.reduced.stops_passed_over, 1);
    EXPECT_EQ(r.x, (std::vector<double>{0.0, 0.0}));
}

// With one scale the slope along the slack of a row is read per unit of the caller's row. The
// stored row has the entry 1/2: the slope 2^-20 counts as 2^-21 if the caller's entry is 1, and as
// 2^-41 if it is 2^20.
TEST_F(OptimalityPhaseSeams, ASlopeIsReadInTheUnitsOfTheRow) {
    options.dual_rule = hven::detail::cert::DualRule::kOneScale;
    for (const bool large_row : {false, true}) {
        SCOPED_TRACE(large_row);
        q = Qp{{{large_row ? 0x1p20 : 1.0}}, {{-5.0, 0.0}}, {{-kInf, kInf}}};
        q.cost = {1.0};
        start.kind = StartKind::kWarm;
        start.labels.state = {S::kBasic, S::kNonbasic};
        start.labels.side.assign(2, NonbasicSide::kUpper);
        Phase::on_direction = [](std::span<double> d, bool) { d[0] = -0x1p-20; };
        no_descent_is_shown();
        const KernelResult r = solve();
        EXPECT_EQ(r.reason,
                  large_row ? KernelReason::kMultiplierSign : KernelReason::kDescentUncertified);
        EXPECT_EQ(r.reduced.stops_no_curvature, large_row ? 1 : 0);
        EXPECT_EQ(r.x, std::vector<double>{0.0});
    }
}

// ---- the choice --------------------------------------------------------------------------------

// Only an estimate is known of the smallest singular value of the basis, x0 to x3. The multiplier
// of row 0 is off, which changes the reduced cost of x4 by e = 2^-11, and e is also the bound
// without a factor for the norm of the estimate. The computed reduced cost, -3/2 e, is below
// sqrt(4) e: a column solve certifies it, the norms do not.
TEST_F(OptimalityPhaseSeams, AnEstimateIsOneOfAnotherNorm) {
    options.dual_rule = hven::detail::cert::DualRule::kOneScale;
    q = Qp{{{1.0, 0.0, 0.0, 0.0, 1.0},
            {0.0, 1.0, 0.0, 0.0, 0.0},
            {0.0, 0.0, 1.0, 0.0, 0.0},
            {0.0, 0.0, 0.0, 1.0, 0.0}},
           {{0.0, 0.0}, {0.0, 0.0}, {0.0, 0.0}, {0.0, 0.0}},
           {{-9.0, 9.0}, {-9.0, 9.0}, {-9.0, 9.0}, {-9.0, 9.0}, {0.0, 1.0}}};
    q.cost = {0.0, 0.0, 0.0, 0.0, -0x1p-12};
    start.kind = StartKind::kWarm;
    start.labels.state.assign(9, S::kNonbasic);
    std::fill_n(start.labels.state.begin(), 4, S::kBasic);
    start.labels.side.assign(9, NonbasicSide::kLower);
    Phase::on_multipliers = [](std::span<double> pi, bool) { pi[0] = 0x1p-10; };
    const KernelResult r = solve();
    EXPECT_EQ(r.status, KernelStatus::kInexact);
    EXPECT_EQ(r.reason, KernelReason::kStationarity) << to_string(r.reason);
    EXPECT_EQ(r.x, (std::vector<double>{-1.0, 0.0, 0.0, 0.0, 1.0}));
    EXPECT_EQ(r.optimality.undecided_column_solves, 1);
    EXPECT_EQ(r.optimality.undecided_resolved_by_solve, 1);
}

// Two columns of the basis are nearly parallel and x3 is one of them. The multiplier of row 0 is
// off by 2^-10. x4 comes first, its exact reduced cost is 0 and the solve certifies nothing; x3
// has no entry in row 0 and is certified by the next solve.
TEST_F(OptimalityPhaseSeams, AfterASolveThatCertifiesNothingTheNextIsMade) {
    options.dual_rule = hven::detail::cert::DualRule::kOneScale;
    q = Qp{
        {{1.0, 0.0, 0.0, 0.0, 1.0}, {0.0, 0.5, 0.5, 0.5, 0.5}, {0.0, 0.5, 0.5 + 0x1p-30, 0.5, 0.5}},
        {{0.0, 0.0}, {0.0, 0.0}, {0.0, 0.0}},
        {{-1.0, 1.0}, {-1.0, 1.0}, {-1.0, 1.0}, {0.0, 1.0}, {0.0, 1.0}}};
    q.cost = {1.0, 0.0, 0.0, -0x1p-20, 1.0};
    start.kind = StartKind::kWarm;
    start.labels.state.assign(8, S::kNonbasic);
    std::fill_n(start.labels.state.begin(), 3, S::kBasic);
    start.labels.side.assign(8, NonbasicSide::kLower);
    bool first = true;
    Phase::on_multipliers = [&](std::span<double> pi, bool) {
        pi[0] += std::exchange(first, false) ? 0x1p-10 : 0.0;
    };
    const KernelResult r = solve();
    const std::vector<TraceEvent> chosen = events(trace, TraceKind::kEnter);
    ASSERT_FALSE(chosen.empty());
    EXPECT_EQ(chosen[0].label, 3);
    EXPECT_GE(r.optimality.undecided_column_solves, 2);
    EXPECT_GE(r.optimality.undecided_resolved_by_solve, 1);
}

// The multipliers of a limit are those of the sides that hold a label. Here x0 is basic and x1 is
// held away from its bounds: both have none, whatever their computed reduced costs are.
TEST_F(OptimalityPhaseSeams, AVariableOffItsBoundsHasNoMultiplierAtTheLimit) {
    // By column the error is within the limit: beyond it the multipliers are solved for again.
    for (const auto &[rule, error] :
         {std::pair{DualRule::kOwnGradient, 0x1p-32}, {DualRule::kOneScale, 0x1p-20}}) {
        SCOPED_TRACE(error);
        options.dual_rule = rule;
        Phase::on_multipliers = [error](std::span<double> pi, bool) {
            pi[0] += pi[0] == 0.0 ? 0.0 : error;
        };
        options.max_iterations = 3; // one of them in phase 1
        const KernelResult r = solve();
        EXPECT_EQ(r.reason, KernelReason::kIterationCap);
        EXPECT_EQ(events(trace, TraceKind::kExchange).size(), 2U);
        EXPECT_EQ(r.row_multipliers, std::vector<double>{-2.0 + error / 2.0});
        EXPECT_EQ(r.bound_multipliers, (std::vector<double>{0.0, 0.0}));
        EXPECT_EQ(r.optimality.multiplier_refinements, 0);
    }
}

// x0 goes from 0 to the row at 4, and its gradient from -20 to -16. The exchange has to factorize
// anew; the solve that tests the new factors uses the costs at the new point.
TEST_F(OptimalityPhaseSeams, AnExchangeUsesTheCostsAtTheNewPoint) {
    q.cost = {-20.0, 0.0};
    const std::vector<hven::detail::cert::Index> outer{0, 1, 1};
    const std::vector<hven::detail::cert::Index> inner{0};
    const std::vector<double> one{1.0};
    KernelInput in = q.input();
    in.hessian = {2, outer.data(), inner.data(), one.data()};
    bool updated = false;
    std::vector<double> solved;
    Factor::on_update = [&](Factor::Update &u) {
        u.outcome = UpdateOutcome::kUnstable;
        updated = true;
    };
    Factor::on_solve = [&](Factor::Solve kind, std::span<double> out) {
        if (updated && kind == Factor::Solve::kTranspose) {
            solved.push_back(std::abs(out[0]));
        }
    };
    (void)minimize(in, start, options);
    ASSERT_FALSE(solved.empty());
    EXPECT_EQ(solved.front(), 2.0 * 16.0); // the stored row has the entries 1/2
}

// ---- small pivots ------------------------------------------------------------------------------

// x1 is fixed; its rate makes the direction so large that a rate of 1 is no pivot.
TEST_F(OptimalityPhaseSeams, ASideWithASmallPivot) {
    q = Qp{{{1.0, 1.0}}, {{-kInf, 3.0}}, {{-10.0, 10.0}, {0.0, 0.0}}};
    q.cost = {-1.0, 0.0};
    one_mover(2);
    Phase::on_rates = [](std::span<double> rate) { rate[1] = 1e12; };
    // A column can replace the slack: the row is added.
    KernelResult r = solve();
    EXPECT_EQ(r.status, KernelStatus::kOptimal) << to_string(r.reason);
    EXPECT_EQ(r.x[0], 3.0);
    EXPECT_EQ(r.labels.state[0], S::kBasic);
    EXPECT_EQ(r.optimality.capped_steps, 0);
    // The side is that of the label that moves.
    q.upper[0] = 2.0;
    r = solve();
    EXPECT_EQ(r.status, KernelStatus::kOptimal) << to_string(r.reason);
    EXPECT_EQ(r.x[0], 2.0);
    EXPECT_EQ(r.labels.state[0], S::kNonbasic);
    EXPECT_EQ(r.optimality.capped_steps, 0);
    // Neither: the step goes to the tolerance of the row, and the label keeps its direction.
    q.upper[0] = 10.0;
    Phase::on_entering = [](EnteringColumn &c) { c.entry = 1e-12; };
    r = solve();
    EXPECT_EQ(r.reason, KernelReason::kRankUndecided);
    EXPECT_EQ(r.optimality.capped_steps, 4);
    EXPECT_EQ(r.optimality.released, 1);
    ASSERT_FALSE(steps().empty());
    EXPECT_NEAR(steps()[0], 3.0 + 3.0 * 0.696e-9, 1e-14); // the tolerance grows with the side
    EXPECT_EQ(r.labels.state, (std::vector<S>{S::kSuperbasic, S::kNonbasic, S::kBasic}));
}

// x1 is basic on its bound with the rate 0. Rounding noise towards the bound does not stop x0; a
// rate just beyond the limit of the noise does.
TEST_F(OptimalityPhaseSeams, NoiseTowardsABoundDoesNotStopTheStep) {
    q = Qp{{{0.0, 1.0}}, {{0.0, 0.0}}, {{-1.0, 3.0}, {0.0, 5.0}}};
    q.cost = {-1.0, 0.0};
    start.kind = StartKind::kWarm;
    start.labels.state = {S::kSuperbasic, S::kBasic, S::kNonbasic};
    start.labels.side.assign(3, NonbasicSide::kLower);
    for (const double noise : {0.0, -0x1p-54, -0x1p-43}) {
        SCOPED_TRACE(noise);
        Phase::on_rates = [noise](std::span<double> rate) { rate[1] = noise; };
        const KernelResult r = solve();
        EXPECT_EQ(r.status, KernelStatus::kOptimal) << to_string(r.reason);
        EXPECT_EQ(r.x, (std::vector<double>{3.0, 0.0}));
        EXPECT_EQ(steps(), std::vector<double>{3.0});
    }
    Phase::on_rates = [](std::span<double> rate) { rate[1] = -0x1.0000001p-43; };
    const KernelResult r = solve();
    EXPECT_EQ(r.reason, KernelReason::kRankUndecided);
    EXPECT_EQ(r.x, (std::vector<double>{0.0, 0.0}));
}

// The slack of x + y <= 5 is released, x is basic and y held. Along (2^60, -2^60) the row's sum is
// 0, but the slack moves at the rate 1. The stored row has half the entries and the side 5/2.
TEST_F(OptimalityPhaseSeams, TheRateOfAReleasedSlackIsItsOwnEntry) {
    q = Qp{{{1.0, 1.0}}, {{-kInf, 5.0}}, {{-kInf, kInf}, {-kInf, kInf}}};
    q.cost = {-1.0, -1.0 + 0x1p-10};
    start.kind = StartKind::kWarm;
    start.labels.state = {S::kBasic, S::kSuperbasic, S::kSuperbasic};
    start.labels.side.assign(3, NonbasicSide::kLower);
    Phase::on_direction = [first = true](std::span<double> d, bool) mutable {
        if (first) {
            d[0] = 0x1p60;
            d[1] = -0x1p60;
        }
        first = false;
    };
    (void)solve();
    ASSERT_FALSE(events(trace, TraceKind::kEnter).empty());
    EXPECT_EQ(events(trace, TraceKind::kEnter)[0].label, 2);
    ASSERT_FALSE(steps().empty());
    EXPECT_EQ(steps()[0], 2.5);
}

// 2x - z = 0 and z falls without limit. With another entry of x the correction is as large as the
// direction itself: nothing is decided about the sides of the row.
TEST_F(OptimalityPhaseSeams, ADirectionThatIsFarOffDecidesNothing) {
    q = Qp{{{2.0, -1.0}}, {{0.0, 0.0}}, {{-kInf, kInf}, {-kInf, kInf}}};
    q.cost = {0.0, -1.0};
    start.kind = StartKind::kWarm;
    start.labels.state = {S::kBasic, S::kSuperbasic, S::kNonbasic};
    start.labels.side.assign(3, NonbasicSide::kLower);
    KernelResult r = solve();
    EXPECT_EQ(r.reason, KernelReason::kUnbounded) << to_string(r.reason);
    EXPECT_EQ(r.optimality.ray_exact, 1);
    double entry = 0.25;
    Phase::on_direction = [&](std::span<double> d, bool) { d[0] = entry; };
    r = solve();
    EXPECT_EQ(r.reason, KernelReason::kSideOutOfReach) << to_string(r.reason);
    EXPECT_EQ(r.optimality.far_undecided, 2);
    EXPECT_EQ(r.x, (std::vector<double>{0.0, 0.0}));
    EXPECT_EQ(r.optimality.releases_undone, 1);
    // A small error is corrected, and no side is left.
    entry = 0.5 + 0x1p-20;
    r = solve();
    EXPECT_EQ(r.reason, KernelReason::kUnbounded) << to_string(r.reason);
    EXPECT_EQ(r.optimality.ray_exact, 0);

    // No solve for the correction passes its check.
    bool broken = false;
    Phase::on_direction = [&](std::span<double> d, bool) {
        d[0] = entry;
        broken = true;
    };
    Factor::on_solve = [&](Factor::Solve kind, std::span<double> out) {
        if (broken && kind == Factor::Solve::kForward) {
            out[0] += 1e-3;
        }
    };
    r = solve();
    EXPECT_EQ(r.status, KernelStatus::kNumericalError);
    EXPECT_EQ(r.reason, KernelReason::kSideOutOfReach) << to_string(r.reason);
    EXPECT_EQ(r.optimality.far_undecided, 3);
    EXPECT_EQ(r.basis_reason, BasisReason::kSolveResidual);
    EXPECT_EQ(r.x, (std::vector<double>{0.0, 0.0}));
}

// 3x - z = 0: the entry of x is 1/3, no double, and it is off by 2^-12. The corrections add up to
// more digits than one double has. Then z - 3x <= 0 is seen to be approached by noise alone.
TEST_F(OptimalityPhaseSeams, ALargeErrorOfADirectionIsCorrected) {
    q = Qp{{{3.0, -1.0}, {-3.0, 1.0}}, {{0.0, 0.0}, {-kInf, 0.0}}, {{-kInf, kInf}, {-kInf, kInf}}};
    q.cost = {0.0, -1.0};
    start.kind = StartKind::kWarm;
    start.labels.state = {S::kBasic, S::kSuperbasic, S::kNonbasic, S::kBasic};
    start.labels.side.assign(4, NonbasicSide::kLower);
    Phase::on_direction = [](std::span<double> d, bool) { d[0] = 1.0 / 3.0 + 0x1p-12; };
    const KernelResult r = solve();
    EXPECT_EQ(r.reason, KernelReason::kUnbounded) << to_string(r.reason);
    EXPECT_EQ(r.optimality.far_corrections, 3);
    EXPECT_EQ(r.optimality.far_sides, 0);
    EXPECT_EQ(r.optimality.far_undecided, 0);
    EXPECT_EQ(r.optimality.ray_exact, 0);
}

// The same with a label r in the factor, 3x - z + r = 0, and curvature in all three. A correction
// has a part in the multipliers too. The first one is all of it, and it is added: what is left for
// the next ones is small.
TEST_F(OptimalityPhaseSeams, ACorrectionBesideAFactorAddsItsMultipliers) {
    q = Qp{{{3.0, -1.0, 1.0}, {-3.0, 1.0, -1.0}},
           {{0.0, 0.0}, {-kInf, 0.0}},
           {{-kInf, kInf}, {0.0, kInf}, {-kInf, kInf}}};
    q.cost = {0.0, -1.0, 0.0};
    const std::vector<Index> outer{0, 1, 3, 5};
    const std::vector<Index> inner{0, 1, 2, 1, 2};
    const std::vector<double> values{0.25, -4.0, 0.5, 0.5, 1.0};
    start.kind = StartKind::kWarm;
    start.labels.state = {S::kBasic, S::kNonbasic, S::kSuperbasic, S::kNonbasic, S::kBasic};
    start.labels.side.assign(5, NonbasicSide::kLower);
    std::vector<double> parts;
    bool in_pass = false;
    Phase::on_direction = [&](std::span<double> d, bool) {
        d[0] += 0x1p-12;
        in_pass = true;
    };
    Factor::on_solve = [&](Factor::Solve kind, std::span<double> out) {
        if (in_pass && kind == Factor::Solve::kTranspose) {
            parts.push_back(std::max(std::abs(out[0]), std::abs(out[1])));
        }
    };
    KernelInput in = q.input();
    in.hessian = {3, outer.data(), inner.data(), values.data()};
    const KernelResult r = minimize(in, start, options);
    EXPECT_EQ(r.reason, KernelReason::kUnbounded) << to_string(r.reason);
    EXPECT_EQ(r.reduced.start_taken, 1);
    EXPECT_EQ(r.optimality.far_corrections, 3);
    EXPECT_EQ(r.optimality.far_sides, 0);
    ASSERT_GE(parts.size(), 2U);
    EXPECT_GT(parts.front(), 1e-3);
    EXPECT_LT(parts.back(), 0x1p-30 * parts.front());
}

// 2x - z = 0 again; the solve for the first correction finds something about the factors.
class OptimalityPhaseCorrection : public OptimalityPhaseSeams {
  protected:
    OptimalityPhaseCorrection() {
        q = Qp{{{2.0, -1.0}}, {{0.0, 0.0}}, {{-kInf, kInf}, {-kInf, kInf}}};
        q.cost = {0.0, -1.0};
        start.kind = StartKind::kWarm;
        start.labels.state = {S::kBasic, S::kSuperbasic, S::kNonbasic};
        start.labels.side.assign(3, NonbasicSide::kLower);
    }
    // After the first direction every solve is wrong until the basis is factorized anew. That
    // factorization gets the answer, if there is one; `every`: all later ones too.
    void fail(std::optional<Factor::Status> status, bool every) {
        in_pass = spoiled = factorized = false;
        Phase::on_direction = [this, first = true](std::span<double> d, bool) mutable {
            if (first) {
                d[0] = 0.5 + 0x1p-20;
                in_pass = true;
            }
            first = false;
        };
        Factor::on_solve = [this](Factor::Solve kind, std::span<double> out) {
            if (in_pass && !factorized && kind == Factor::Solve::kForward) {
                out[0] += 1e-3; // some 1000 times the answer
                spoiled = true;
            }
        };
        Factor::on_factorize =
            [this, status, every, done = false](
                const Factor::Request &f) mutable -> std::optional<Factor::FactorAnswer> {
            if (!spoiled || f.object != Factor::Object::kWorking) {
                return std::nullopt;
            }
            factorized = true;
            if (!status || done) {
                return std::nullopt;
            }
            done = !every;
            Factor::FactorAnswer a{*status, {}};
            if (*status == Factor::Status::kSingular) {
                a.flags = {{0, 0}}; // x0 goes out for the slack
            }
            return a;
        };
    }
    bool in_pass = false;
    bool spoiled = false;
    bool factorized = false;
};

TEST_F(OptimalityPhaseCorrection, FactorsMadeAnewRepeatTheChoice) {
    fail(std::nullopt, false);
    const KernelResult r = solve();
    ASSERT_TRUE(spoiled);
    EXPECT_EQ(r.reason, KernelReason::kUnbounded) << to_string(r.reason);
    EXPECT_EQ(r.optimality.directions_renewed, 1);
    EXPECT_EQ(r.optimality.ray_exact, 1); // the renewed direction is the exact one
    EXPECT_EQ(r.optimality.iterations, 1);
}

TEST_F(OptimalityPhaseCorrection, ARepairStartsANewIteration) {
    fail(Factor::Status::kSingular, false);
    KernelResult r = solve();
    ASSERT_TRUE(spoiled);
    EXPECT_EQ(r.reason, KernelReason::kUnbounded) << to_string(r.reason);
    EXPECT_EQ(r.optimality.repaired_columns, 1);
    EXPECT_EQ(r.optimality.ledger_stretches, 2); // from the start, and from the repair
    EXPECT_EQ(r.counters.exit_answer_discarded, 1);
    EXPECT_GT(r.optimality.iterations, 1);
    // One superbasic too many is a limit, not an open question.
    options.superbasic_limit = 1;
    fail(Factor::Status::kSingular, false);
    r = solve();
    EXPECT_EQ(r.status, KernelStatus::kSizeLimit);
    EXPECT_EQ(r.reason, KernelReason::kBasis);
    EXPECT_EQ(r.basis_reason, BasisReason::kRepairNsCap);
    EXPECT_EQ(r.optimality.far_undecided, 0);
}

TEST_F(OptimalityPhaseCorrection, OnlyAFailedCheckLeavesTheSidesOpen) {
    fail(Factor::Status::kOutOfStorage, true);
    KernelResult r = solve();
    ASSERT_TRUE(spoiled);
    EXPECT_EQ(r.reason, KernelReason::kBasis) << to_string(r.reason);
    EXPECT_EQ(r.basis_reason, BasisReason::kLuOutOfStorage);
    EXPECT_EQ(r.optimality.far_undecided, 0);
    fail(Factor::Status::kNonFinite, true);
    r = solve();
    EXPECT_EQ(r.reason, KernelReason::kSideOutOfReach) << to_string(r.reason);
    EXPECT_EQ(r.basis_reason, BasisReason::kSolveResidual); // what the pass was made for
    EXPECT_EQ(r.optimality.far_undecided, 3);
    EXPECT_EQ(r.optimality.far_corrections, 0); // none was formed
    // On fresh factors a solve that is not finite is not repeated.
    fail(std::nullopt, false);
    Factor::on_solve = [this](Factor::Solve kind, std::span<double> out) {
        if (in_pass && kind == Factor::Solve::kForward) {
            out[0] = kNan;
        }
    };
    r = solve();
    EXPECT_EQ(r.reason, KernelReason::kSideOutOfReach) << to_string(r.reason);
    EXPECT_EQ(r.basis_reason, BasisReason::kNonfiniteSolve);
    EXPECT_EQ(r.optimality.far_undecided, 3);
}

TEST_F(OptimalityPhaseSeams, AnExchangeOnASmallEntryIsReadAndCounted) {
    int readings = 0;
    Factor::on_factorize = [&](const Factor::Request &f) -> std::optional<Factor::FactorAnswer> {
        readings += f.object == Factor::Object::kRank ? 1 : 0;
        return std::nullopt;
    };
    EXPECT_EQ(solve().x, kOptimum);
    EXPECT_EQ(readings, 0);
    Phase::on_entering = [](EnteringColumn &c) { c.entry = 1e-12; };
    const KernelResult r = solve();
    EXPECT_EQ(r.x, kOptimum);
    EXPECT_EQ(r.optimality.unsound_exchanges, 2);
    EXPECT_EQ(readings, 2);
}

// The step stands, and so do the old basic labels.
TEST_F(OptimalityPhaseSeams, ABarredColumnEndsTheSolveAtTheNewPoint) {
    Phase::on_entering = [](EnteringColumn &c) { c.allowed = false; };
    const KernelResult r = solve();
    EXPECT_EQ(r.status, KernelStatus::kNumericalError);
    EXPECT_EQ(r.reason, KernelReason::kBasis);
    EXPECT_EQ(r.basis_reason, BasisReason::kRepairBarred);
    EXPECT_EQ(r.x, (std::vector<double>{4.0, 0.0}));
    EXPECT_EQ(r.labels.state, (std::vector<S>{S::kSuperbasic, S::kTemporary, S::kBasic}));
}

// x1 has the larger entry in the row, but it is held: it keeps value and state.
TEST_F(OptimalityPhaseSeams, AHeldLabelIsNoCandidate) {
    q = Qp{{{1.0, 8.0}}, {{-kInf, 4.0}}, {{-10.0, 10.0}, {-10.0, 10.0}}};
    q.cost = {-2.0, -1.0};
    std::vector<Index> offered;
    Phase::on_entering = [&](EnteringColumn &c) { offered.push_back(c.label); };
    options.max_iterations = 2;
    const KernelResult r = solve();
    EXPECT_EQ(offered, std::vector<Index>{0});
    EXPECT_EQ(r.x, (std::vector<double>{4.0, 0.0}));
    EXPECT_EQ(r.labels.state, (std::vector<S>{S::kBasic, S::kTemporary, S::kNonbasic}));
}

// ---- what an update can answer -----------------------------------------------------------------

TEST_F(OptimalityPhaseSeams, AnUpdateThatCostsTheFactorsCostsNoMore) {
    for (const UpdateOutcome o :
         {UpdateOutcome::kUnstable, UpdateOutcome::kSingular, UpdateOutcome::kNonfiniteDiagonal,
          UpdateOutcome::kNoFactors, UpdateOutcome::kOutOfStorage}) {
        SCOPED_TRACE(static_cast<int>(o));
        int updates = 0;
        Factor::on_update = [&](Factor::Update &u) {
            ++updates;
            u.outcome = o;
        };
        const KernelResult r = solve();
        EXPECT_EQ(updates, 2);
        EXPECT_EQ(r.status, KernelStatus::kOptimal) << to_string(r.reason);
        EXPECT_EQ(r.x, kOptimum);
        EXPECT_EQ(r.labels.state, (std::vector<S>{S::kNonbasic, S::kBasic, S::kNonbasic}));
        EXPECT_EQ(r.optimality.repaired_columns, 0);
    }
}

TEST_F(OptimalityPhaseSeams, ASpikeThatStaysNonfiniteEndsTheSolveAtTheNewPoint) {
    Factor::on_solve = [&](Factor::Solve kind, std::span<double> out) {
        if (kind == Factor::Solve::kSpike) {
            out[0] = kNan;
        }
    };
    const KernelResult r = solve();
    EXPECT_EQ(r.status, KernelStatus::kNumericalError);
    EXPECT_EQ(r.basis_reason, BasisReason::kNonfiniteSolve);
    EXPECT_EQ(r.x, (std::vector<double>{4.0, 0.0}));
    EXPECT_EQ(r.labels.state, (std::vector<S>{S::kSuperbasic, S::kTemporary, S::kBasic}));
}

// The second exchange, x1 for x0, finds the old basis singular. The repair takes x0 out for the
// slack: x0 and x1 are superbasic then, are held, and are released again.
TEST_F(OptimalityPhaseSeams, ARepairInsideAnExchange) {
    const auto script = [] {
        int updates = 0;
        bool spoiled = false;
        bool answered = false;
        Factor::on_update = [updates](Factor::Update &) mutable { ++updates; };
        Factor::on_solve = [spoiled, spikes = 0](Factor::Solve kind,
                                                 std::span<double> out) mutable {
            if (kind == Factor::Solve::kSpike && ++spikes >= 2 && !spoiled) {
                spoiled = true;
                out[0] = kNan;
            }
        };
        Factor::on_factorize =
            [answered,
             working = 0](const Factor::Request &f) mutable -> std::optional<Factor::FactorAnswer> {
            // The first working factorization is that of the start, the second that of the old
            // basis after the spike.
            if (f.object != Factor::Object::kWorking || ++working != 2 || answered) {
                return std::nullopt;
            }
            answered = true;
            return Factor::FactorAnswer{Factor::Status::kSingular, {{0, 0}}};
        };
    };
    script();
    KernelResult r = solve();
    EXPECT_EQ(r.status, KernelStatus::kOptimal) << to_string(r.reason);
    EXPECT_EQ(r.x, kOptimum);
    EXPECT_EQ(r.optimality.repaired_columns, 1);
    EXPECT_EQ(r.counters.repair_in_phase1, 0);
    EXPECT_EQ(r.optimality.held, 4);
    EXPECT_EQ(r.optimality.released, 4);

    // The same repair where two superbasics are too many.
    options.superbasic_limit = 1;
    script();
    r = solve();
    EXPECT_EQ(r.status, KernelStatus::kSizeLimit);
    EXPECT_EQ(r.reason, KernelReason::kBasis);
    EXPECT_EQ(r.basis_reason, BasisReason::kRepairNsCap);
    EXPECT_EQ(r.x, kOptimum);
    EXPECT_EQ(r.labels.state, (std::vector<S>{S::kSuperbasic, S::kSuperbasic, S::kBasic}));
}

// ---- solves, resets, the mode ------------------------------------------------------------------

// Multipliers and direction come from one set of factors: the choice is made again.
TEST_F(OptimalityPhaseSeams, ARefactorizationRepeatsTheChoice) {
    bool updated = false;
    bool spoiled = false;
    int duals = 0;
    Factor::on_update = [&](Factor::Update &) { updated = true; };
    Factor::on_solve = [&](Factor::Solve kind, std::span<double> out) {
        duals += spoiled && kind == Factor::Solve::kTranspose ? 1 : 0;
        if (kind == Factor::Solve::kForward && updated && !spoiled) {
            spoiled = true;
            out[0] = kNan;
        }
    };
    const KernelResult r = solve();
    ASSERT_TRUE(spoiled);
    EXPECT_EQ(r.x, kOptimum);
    EXPECT_EQ(r.iterations, 4);
    EXPECT_EQ(r.optimality.released, 2);
    // The evaluation of the new factors, the choice again, the column that enters, the last
    // multipliers; and before the end new factors and these multipliers once more.
    EXPECT_EQ(duals, 6);
}

// The point after a reset stands also if it fails its test; then phase 1 goes on from it.
TEST_F(OptimalityPhaseSeams, AResetThatLosesTheEndPointLeadsBackToPhase1) {
    q = Qp{{{1.0, 1.0}}, {{-kInf, 0.0}}, {{-1.0, 1.0}, {-1.0, 1.0}}};
    q.cost = {-1.0, -1.0};
    start.kind = StartKind::kWarm;
    start.labels.state = {S::kSuperbasic, S::kSuperbasic, S::kBasic};
    start.labels.side.assign(3, NonbasicSide::kLower);
    int asked = 0;
    Phase::refuses_end_point = [&] { return ++asked == 2; }; // the first is that of the step
    const KernelResult r = solve();
    EXPECT_EQ(r.status, KernelStatus::kOptimal) << to_string(r.reason);
    EXPECT_EQ(r.x, (std::vector<double>{0.0, 0.0}));
    EXPECT_EQ(r.optimality.reentries, 1);
    EXPECT_EQ(r.optimality.starts, 2);
    EXPECT_EQ(r.optimality.ledger_stretches, 3); // two starts, and the reset has moved x
    EXPECT_EQ(r.optimality.held, 3);             // x0 and x1, then x1 once more
    EXPECT_EQ(r.counters.resets_b, 1);
    EXPECT_EQ(r.iterations, 5);
    EXPECT_EQ(r.optimality.iterations, 3);
    EXPECT_EQ(r.labels.state, (std::vector<S>{S::kBasic, S::kTemporary, S::kNonbasic}));
}

// Two repairs take x0 out of the basis, so that it may not enter again. It goes to its bound 3, x1
// enters, and x0 is released from the bound and moves: only the exchange that would bring it in is
// refused.
TEST_F(OptimalityPhaseSeams, ABarredLabelIsReleasedFromItsBound) {
    q = Qp{{{1.0, 1.0, 1.0, 2.0}}, {{2.0, 4.0}}, {{0.0, 3.0}, {0.0, 3.0}, {0.0, 2.0}, {0.0, 3.0}}};
    q.cost = {-4.0, -6.0, 5.0, 5.0};
    start.x = {0.5, 0.0, 0.5, 0.0};
    int repairs = 0;
    bool in_basis = false;
    Index entered = -1;
    on_event = [&](const TraceEvent &e) {
        if (e.kind == TraceKind::kEnter) {
            entered = e.label;
        } else if (e.kind == TraceKind::kExchange) {
            in_basis = entered == 0;
        } else if (e.kind == TraceKind::kRepair && e.label == 0) {
            ++repairs;
        }
    };
    // Each time x0 has entered, the refactorization finds it dependent.
    Factor::on_update = [&](Factor::Update &u) {
        if (repairs < 2) {
            u.outcome = UpdateOutcome::kUnstable;
        }
    };
    Factor::on_factorize = [&](const Factor::Request &f) -> std::optional<Factor::FactorAnswer> {
        if (f.object != Factor::Object::kWorking || !in_basis || repairs == 2) {
            return std::nullopt;
        }
        in_basis = false;
        return Factor::FactorAnswer{Factor::Status::kSingular, {{0, 0}}};
    };
    const KernelResult r = solve();
    EXPECT_EQ(repairs, 2);
    EXPECT_EQ(r.layer.repair_recurrence, 1);
    std::vector<TraceEvent> of_x0;
    for (const TraceEvent &e : trace) {
        if (e.label == 0 && (e.kind == TraceKind::kRelabel || e.kind == TraceKind::kEnter)) {
            of_x0.push_back(e);
        }
    }
    ASSERT_GE(of_x0.size(), 3U);
    const TraceEvent *last = &of_x0[of_x0.size() - 3];
    EXPECT_EQ(last[0].value, static_cast<double>(S::kNonbasic));
    EXPECT_EQ(last[1].kind, TraceKind::kEnter);
    EXPECT_GT(last[1].value, 0.0); // wrong at an upper bound
    EXPECT_EQ(last[2].value, static_cast<double>(S::kSuperbasic));
    EXPECT_EQ(r.x, (std::vector<double>{1.0, 3.0, 0.0, 0.0}));
    EXPECT_EQ(r.basis_reason, BasisReason::kRepairBarred);
}

// Labels that each take their row's slack out of the basis, one iteration each.
class OptimalityPhaseSequence : public OptimalityPhaseSeams {
  protected:
    static constexpr std::size_t kRows = 28;
    OptimalityPhaseSequence() {
        std::vector<std::vector<double>> rows(kRows, std::vector<double>(kRows, 0.0));
        for (std::size_t i = 0; i < kRows; ++i) {
            rows[i][i] = 1.0;
        }
        q = Qp(rows, std::vector<Qp::Sides>(kRows, {-kInf, 1.0}),
               std::vector<Qp::Sides>(kRows, {-10.0, 10.0}));
        q.cost.assign(kRows, -1.0);
    }
};

// A repair that a due refactorization finds where a sequence ends: neither the iteration nor k
// moves, then comes the reset, and then one iteration is counted.
TEST_F(OptimalityPhaseSequence, ARepairWhereTheSequenceEnds) {
    int updates = 0; // the first iteration is that of phase 1, so the fourth update ends k = 5
    bool answered = false;
    options.basis.max_updates = 4;
    Factor::on_update = [&](Factor::Update &) { ++updates; };
    Factor::on_factorize = [&](const Factor::Request &f) -> std::optional<Factor::FactorAnswer> {
        if (updates != 4 || answered || f.object != Factor::Object::kWorking) {
            return std::nullopt;
        }
        answered = true;
        return Factor::FactorAnswer{Factor::Status::kSingular, {{0, 0}}};
    };
    const KernelResult r = solve();
    ASSERT_TRUE(answered);
    for (const double v : r.x) {
        EXPECT_NEAR(v, 1.0, 1e-9);
    }
    EXPECT_EQ(r.status, KernelStatus::kOptimal) << to_string(r.reason);
    EXPECT_EQ(r.optimality.repaired_columns, 1);
    std::vector<TraceEvent> there;
    for (const TraceEvent &e : trace) {
        if (e.kind == TraceKind::kRepair || (e.kind == TraceKind::kReset && there.size() == 1) ||
            (e.kind == TraceKind::kIteration && e.iteration == 6)) {
            there.push_back(e);
        }
    }
    ASSERT_EQ(there.size(), 3U);
    EXPECT_EQ(there[0].kind, TraceKind::kRepair);
    EXPECT_EQ(there[0].iteration, 5);
    EXPECT_EQ(there[0].step, 5);
    EXPECT_EQ(there[1].kind, TraceKind::kReset);
    EXPECT_EQ(there[1].iteration, 5);
    EXPECT_EQ(there[1].step, 5);
    EXPECT_EQ(there[2].kind, TraceKind::kIteration);
    EXPECT_EQ(there[2].step, 1);
}

// Every reset loses the end point. Each makes the next sequence longer, so few fit into a limit.
TEST_F(OptimalityPhaseSequence, ReentriesAreFew) {
    bool after_reset = false;
    on_event = [&](const TraceEvent &e) {
        after_reset = after_reset || e.kind == TraceKind::kReset;
    };
    Phase::refuses_end_point = [&] { return std::exchange(after_reset, false); };
    options.max_iterations = 25;
    const KernelResult r = solve();
    EXPECT_EQ(r.reason, KernelReason::kIterationCap);
    EXPECT_EQ(r.counters.resets_a, 2);
    EXPECT_EQ(r.counters.resets_b, 0);
    EXPECT_EQ(r.optimality.reentries, 2);
    EXPECT_EQ(r.expand_length, 25);
}

// Phase 1 has nothing to do without rows: a point that is refused after a reset ends the solve, as
// it does where phase 1 hands over. Seven variables that go from one bound to the other, one in
// each iteration; the first sequence ends after five.
TEST_F(OptimalityPhaseSeams, WithoutRowsThereIsNoReentry) {
    constexpr std::size_t kVariables = 7;
    q = Qp{{}, {}, std::vector<Qp::Sides>(kVariables, {0.0, 1.0})};
    q.cost.assign(kVariables, -1.0);
    KernelResult r = solve();
    EXPECT_EQ(r.status, KernelStatus::kOptimal) << to_string(r.reason);
    EXPECT_EQ(r.counters.resets_a, 1);
    EXPECT_EQ(r.optimality.ledger_stretches, 1); // the reset moves nothing
    EXPECT_EQ(r.optimality.ledger_steps, static_cast<Index>(kVariables));
    const std::vector<double> there = [&] {
        std::vector<double> x(kVariables, 0.0);
        for (const TraceEvent &e : trace) {
            if (e.kind == TraceKind::kReset) {
                break;
            }
            if (e.kind == TraceKind::kStep) {
                x.at(static_cast<std::size_t>(e.label)) = 1.0;
            }
        }
        return x;
    }();
    bool after_reset = false;
    on_event = [&](const TraceEvent &e) {
        after_reset = after_reset || e.kind == TraceKind::kReset;
    };
    Phase::refuses_end_point = [&] { return std::exchange(after_reset, false); };
    r = solve();
    EXPECT_EQ(r.status, KernelStatus::kNumericalError);
    EXPECT_EQ(r.reason, KernelReason::kFeasibilityUncertified) << to_string(r.reason);
    EXPECT_EQ(r.counters.resets_a, 1);
    EXPECT_EQ(r.optimality.reentries, 0);
    EXPECT_EQ(r.optimality.starts, 1);
    EXPECT_EQ(r.x, there);
}

// Phase 1 goes on after the reset, and the limit ends it: the multipliers of the phase before are
// not those of this point.
TEST_F(OptimalityPhaseSequence, TheLimitAfterAReentryReturnsNoMultipliers) {
    bool after_reset = false;
    on_event = [&](const TraceEvent &e) {
        after_reset = after_reset || e.kind == TraceKind::kReset;
    };
    options.max_iterations = 5;
    const KernelResult without = solve();
    EXPECT_EQ(without.reason, KernelReason::kIterationCap);
    EXPECT_EQ(without.optimality.reentries, 0);
    EXPECT_NE(without.row_multipliers, std::vector<double>(kRows, 0.0));
    after_reset = false;
    Phase::refuses_end_point = [&] { return std::exchange(after_reset, false); };
    const KernelResult r = solve();
    EXPECT_EQ(r.reason, KernelReason::kIterationCap);
    EXPECT_EQ(r.iterations, 5);
    EXPECT_EQ(r.optimality.reentries, 1);
    EXPECT_EQ(r.optimality.starts, 1);
    EXPECT_EQ(r.row_multipliers, std::vector<double>(kRows, 0.0));
    EXPECT_EQ(r.bound_multipliers, std::vector<double>(kRows, 0.0));
}

// A row that the release left unseen fails the caller's tolerance again. The point is an end point
// all the same, and the optimality phase starts from it. From then on nothing returns to the point
// of the release, however the solve ends.
TEST_F(OptimalityPhaseSeams, AnEndPointIsEnoughOnceTheReleaseIsUsed) {
    q = Qp({{1.0, 3e-11}, {0.0, 1.0}}, {{0.0, 0.0}, {1e5, kInf}}, {{0.0, 1.0}, {0.0, 1e6}});
    q.cost = {1.0, 1.0};
    Phase1::hides_after_release = [](Index l) { return l == 2; };
    options.return_to_saved = true;
    for (const DualRule rule : {DualRule::kOneScale, DualRule::kOwnGradient}) {
        const bool by_column = rule == DualRule::kOwnGradient;
        SCOPED_TRACE(by_column);
        options.dual_rule = rule;
        const KernelResult r = solve();
        EXPECT_EQ(r.status, KernelStatus::kInexact);
        EXPECT_EQ(r.reason, KernelReason::kRowFeasibility) << to_string(r.reason);
        // By column a row off its side has no multiplier.
        EXPECT_NEAR(r.row_multipliers[0] + r.bound_multipliers[0], by_column ? 0.0 : 1.0, 1e-9);
        EXPECT_NEAR(r.row_multipliers[1], 1.0, 1e-9);
        EXPECT_EQ(r.bound_multipliers[1], 0.0);
        EXPECT_EQ(r.counters.rows_released, 1);
        EXPECT_EQ(r.optimality.starts, 1);
        EXPECT_EQ(r.x, (std::vector<double>{0.0, 1e5}));
        EXPECT_EQ(r.rows_beyond_tol, 1);
    }

    bool started = false;
    on_event = [&](const TraceEvent &e) {
        started = started || e.kind == TraceKind::kOptimalityPhase;
    };
    Factor::on_solve = [&](Factor::Solve, std::span<double> out) {
        if (started) {
            out[0] = kNan;
        }
    };
    const KernelResult failed = solve();
    ASSERT_TRUE(started);
    EXPECT_EQ(failed.reason, KernelReason::kBasis);
    EXPECT_EQ(failed.counters.rows_unmet_kept, 0);
    EXPECT_TRUE(events(trace, TraceKind::kReturn).empty());

    // The end point is refused as well: nothing starts.
    on_event = nullptr;
    Factor::reset();
    int tests = 0;
    Phase1::on_end_point = [&](std::span<double> x) { x[0] = ++tests == 1 ? 0.0 : 1.0; };
    options.return_to_saved = false;
    const KernelResult far = solve();
    EXPECT_EQ(far.reason, KernelReason::kFeasibilityUncertified) << to_string(far.reason);
    EXPECT_EQ(far.optimality.starts, 0);
}

// A repair inside the move of a reset at an answer: the move is not made again, the answer is not
// taken, and the use of the reset is spent.
TEST_F(OptimalityPhaseSeams, ARepairInsideAResetAtTheAnswer) {
    q = Qp{{{1.0, 1.0}}, {{-kInf, 0.0}}, {{-1.0, 1.0}, {0.0, 0.0}}};
    q.cost = {-1.0, 0.0};
    start.kind = StartKind::kWarm;
    start.labels.state = {S::kSuperbasic, S::kNonbasic, S::kBasic};
    start.labels.side.assign(3, NonbasicSide::kLower);
    const KernelResult undisturbed = solve();
    ASSERT_EQ(undisturbed.counters.resets_b, 1);
    bool resetting = false;
    bool answered = false;
    on_event = [&](const TraceEvent &e) { resetting = resetting || e.kind == TraceKind::kReset; };
    Factor::on_solve = [&](Factor::Solve kind, std::span<double> out) {
        if (resetting && !answered && kind == Factor::Solve::kForward) {
            out[0] = kNan;
        }
    };
    Factor::on_factorize = [&](const Factor::Request &f) -> std::optional<Factor::FactorAnswer> {
        if (!resetting || answered || f.object != Factor::Object::kRank) {
            return std::nullopt;
        }
        answered = true;
        return Factor::FactorAnswer{Factor::Status::kSingular, {{0, 0}}};
    };
    const KernelResult r = solve();
    ASSERT_TRUE(answered);
    EXPECT_EQ(r.status, KernelStatus::kOptimal) << to_string(r.reason);
    EXPECT_EQ(r.optimality.repaired_columns, 1);
    EXPECT_EQ(r.counters.exit_answer_discarded, 1);
    const std::vector<TraceEvent> resets = events(trace, TraceKind::kReset);
    ASSERT_FALSE(resets.empty());
    EXPECT_EQ(
        std::count_if(resets.begin(), resets.end(),
                      [&](const TraceEvent &e) { return e.iteration == resets[0].iteration; }),
        1);
    EXPECT_GT(r.iterations, undisturbed.iterations);
}

TEST_F(OptimalityPhaseSeams, ACallerThatChangesTheRoundingEndsTheSolve) {
    on_event = [](const TraceEvent &e) {
        if (e.kind == TraceKind::kExchange) {
            std::fesetround(FE_UPWARD);
        }
    };
    const KernelResult r = solve();
    std::fesetround(FE_TONEAREST);
    EXPECT_EQ(r.status, KernelStatus::kNumericalError);
    EXPECT_EQ(r.reason, KernelReason::kFpEnvironmentUnsupported);
    EXPECT_EQ(r.x, (std::vector<double>{4.0, 0.0}));
    EXPECT_EQ(r.labels.state, (std::vector<S>{S::kSuperbasic, S::kTemporary, S::kBasic}));
}

// At the last step x0 is basic and on its bound with the exact rate 0. A solver may compute
// rounding noise there, and toward the bound that would be a step of length 0 with no pivot.
TEST_F(OptimalityPhaseSeams, NoiseInARateThatIsZeroStopsNothing) {
    q = Qp{{{0.0, -1.0, -2.0, 2.0},
            {-3.0, -2.0, 0.0, -1.0},
            {-3.0, 0.0, 0.0, -2.0},
            {2.0, 1.0, 1.0, 0.0},
            {1.0, -1.0, -1.0, 0.0},
            {-1.0, -1.0, 0.0, 0.0},
            {2.0, 1.0, 3.0, 2.0},
            {1.0, -2.0, 2.0, -2.0}},
           {{-kInf, -0.5},
            {-kInf, -1.5},
            {-kInf, -1.0},
            {-kInf, 1.5},
            {-kInf, -1.5},
            {-kInf, -0.5},
            {-kInf, 5.5},
            {-kInf, 0.0}},
           {{0.0, 2.0}, {0.0, 2.0}, {0.0, 2.0}, {0.0, 2.0}}};
    q.cost = {-3.0, 3.0, 2.0, -2.0};
    int replaced = 0;
    for (const bool noise : {false, true}) {
        SCOPED_TRACE(noise);
        if (noise) {
            Phase::on_rates = [&](std::span<double> rate) {
                if (std::abs(rate[0]) < 0x1p-40) {
                    rate[0] = -0x1p-54;
                    ++replaced;
                }
            };
        }
        const KernelResult r = solve();
        EXPECT_EQ(r.status, KernelStatus::kOptimal) << to_string(r.reason);
        EXPECT_NEAR(-3.0 * r.x[0] + 3.0 * r.x[1] + 2.0 * r.x[2] - 2.0 * r.x[3], 1.5, 1e-12);
    }
    EXPECT_GT(replaced, 0);
}

// ---- ends on fresh factors ---------------------------------------------------------------------

class OptimalityPhaseEnds : public OptimalityPhaseSeams {
  protected:
    // x0 goes to the row and replaces its slack. The multiplier of the row is -8 then and x1 goes
    // on to 2; with 4 less, on updated factors, nothing seems to be left.
    OptimalityPhaseEnds() {
        q = Qp{{{1.0, 0.25}}, {{-kInf, 0.5}}, {{0.0, 2.0}, {0.0, 2.0}}};
        q.cost = {-2.0, -1.0};
        options.price_rule = PriceRule::kLargestPrice;
    }
    void spoil_updated_multipliers() {
        Phase::on_multipliers = [this](std::span<double> pi, bool updated) {
            pi[0] += updated ? -4.0 : 0.0;
            seen_updated = seen_updated || updated;
        };
    }
    // The point and iteration at which the factors were made anew.
    void watch() {
        on_event = [this](const TraceEvent &e) {
            if (e.kind == TraceKind::kFreshFactors) {
                asked.push_back(e);
            }
        };
    }
    bool seen_updated = false;
    std::vector<TraceEvent> asked;
};
const std::vector<double> kBest{0.0, 2.0};
const std::vector<double> kHalfway{0.5, 0.0};

TEST_F(OptimalityPhaseEnds, NoAnswerOnUpdatedFactors) {
    options.dual_rule = hven::detail::cert::DualRule::kOneScale;
    spoil_updated_multipliers();
    KernelResult r = solve();
    ASSERT_TRUE(seen_updated);
    EXPECT_EQ(r.status, KernelStatus::kOptimal) << to_string(r.reason);
    EXPECT_EQ(r.x, kBest);
    EXPECT_EQ(r.optimality.exit_refactorized, 1);
    EXPECT_EQ(r.optimality.exit_refactorized_withdrawn, 1);
    EXPECT_EQ(r.optimality.exit_refactorized_status, 0);
    options.refactor_before_end = false;
    r = solve();
    EXPECT_EQ(r.status, KernelStatus::kInexact);
    EXPECT_EQ(r.reason, KernelReason::kStationarity) << to_string(r.reason);
    EXPECT_EQ(r.row_multipliers, std::vector<double>{-4.0});
    EXPECT_EQ(r.bound_multipliers, (std::vector<double>{0.0, 0.0}));
    EXPECT_EQ(r.x, kHalfway);
    EXPECT_EQ(r.optimality.exit_refactorized, 0);
}

// By column a second solve corrects such multipliers. Here it has the same error, so the first ones
// stay, and only the fresh factors show that x1 is left to release.
TEST_F(OptimalityPhaseEnds, NoAnswerOnUpdatedFactorsAlsoAfterASecondSolve) {
    spoil_updated_multipliers();
    Phase::on_refinement = [](std::span<double> pi) { pi[0] -= 4.0; };
    KernelResult r = solve();
    ASSERT_TRUE(seen_updated);
    EXPECT_EQ(r.status, KernelStatus::kOptimal) << to_string(r.reason);
    EXPECT_EQ(r.x, kBest);
    EXPECT_EQ(r.optimality.multiplier_refinements, 1);
    EXPECT_EQ(r.optimality.refinements_kept, 0);
    EXPECT_EQ(r.optimality.exit_refactorized, 1);
    EXPECT_EQ(r.optimality.exit_refactorized_withdrawn, 1);
    EXPECT_EQ(r.optimality.exit_refactorized_status, 0);
    options.refactor_before_end = false;
    r = solve();
    EXPECT_EQ(r.status, KernelStatus::kInexact);
    EXPECT_EQ(r.x, kHalfway);
    EXPECT_EQ(r.optimality.exit_refactorized, 0);
    EXPECT_EQ(r.optimality.exit_refactorized_withdrawn, 0);
}

TEST_F(OptimalityPhaseEnds, FreshFactorsAreLeftAlone) {
    q = Qp{{{1.0}}, {{-kInf, 5.0}}, {{0.0, 1.0}}};
    q.cost = {-1.0};
    watch();
    const KernelResult r = solve();
    EXPECT_EQ(r.x, std::vector<double>{1.0});
    EXPECT_EQ(r.optimality.exit_refactorized, 0);
    EXPECT_TRUE(asked.empty());
}

// The answers a factorization on request can give, at the first end on updated factors: that is
// the second working factorization. The point is that of before.
TEST_F(OptimalityPhaseEnds, WhatTheFactorizationCanAnswer) {
    using Status = Factor::Status;
    q.cost = {-2.0, -0.25}; // at (1/2, 0) nothing is left
    const auto answer = [this](std::optional<Status> status, bool every) {
        seen_updated = false;
        Factor::on_update = [this](Factor::Update &) { seen_updated = true; };
        Factor::on_factorize =
            [this, status, every, done = false](
                const Factor::Request &f) mutable -> std::optional<Factor::FactorAnswer> {
            if (!status || !seen_updated || f.object != Factor::Object::kWorking || done) {
                return std::nullopt;
            }
            done = !every;
            Factor::FactorAnswer a{*status, {}};
            if (*status == Status::kSingular) {
                a.flags = {{0, 0}}; // x0 goes out for the slack
            }
            return a;
        };
    };
    answer(std::nullopt, false);
    KernelResult r = solve();
    ASSERT_TRUE(seen_updated);
    EXPECT_EQ(r.x, kHalfway);
    EXPECT_EQ(r.status, KernelStatus::kOptimal) << to_string(r.reason);
    EXPECT_EQ(r.optimality.exit_refactorized, 1);
    EXPECT_EQ(r.optimality.exit_refactorized_withdrawn, 0);
    const Index iterations = r.iterations;

    answer(Status::kSingular, false); // a repair: the answer is not taken, a new iteration
    r = solve();
    EXPECT_EQ(r.counters.exit_answer_discarded, 1);
    EXPECT_EQ(r.optimality.repaired_columns, 1);
    EXPECT_GT(r.iterations, iterations);
    EXPECT_EQ(r.x, kHalfway);
    EXPECT_EQ(r.status, KernelStatus::kOptimal) << to_string(r.reason);

    options.superbasic_limit = 0; // the same, and one superbasic is too many
    answer(Status::kSingular, false);
    r = solve();
    EXPECT_EQ(r.status, KernelStatus::kSizeLimit);
    EXPECT_EQ(r.basis_reason, BasisReason::kRepairNsCap);
    EXPECT_EQ(r.x, kHalfway);
    EXPECT_EQ(r.labels.state[0], S::kSuperbasic);
    EXPECT_EQ(r.optimality.exit_refactorized_status, 1);
    EXPECT_EQ(r.optimality.exit_refactorized_end, KernelReason::kTerminalUntested);
    options.superbasic_limit = 1000;

    for (const auto &[status, reason] :
         {std::pair{Status::kOutOfStorage, BasisReason::kLuOutOfStorage},
          std::pair{Status::kNonFinite, BasisReason::kLuNonfiniteFactors}}) {
        SCOPED_TRACE(static_cast<int>(status));
        for (const bool on : {true, false}) {
            options.refactor_before_end = on;
            answer(status, true);
            r = solve();
            EXPECT_EQ(r.x, kHalfway);
            EXPECT_EQ(r.status, on ? KernelStatus::kNumericalError : KernelStatus::kOptimal);
            EXPECT_EQ(r.reason, on ? KernelReason::kBasis : KernelReason::kNone);
            EXPECT_EQ(r.basis_reason, on ? reason : BasisReason::kNone);
            EXPECT_EQ(r.optimality.exit_refactorized_status, on ? 1 : 0);
            EXPECT_EQ(r.row_multipliers, std::vector<double>{on ? 0.0 : -2.0});
            EXPECT_EQ(r.bound_multipliers, (std::vector<double>{0.0, on ? 0.0 : 0.25}));
        }
        options.refactor_before_end = true;
    }
}

// No ladder entry solves accurately.
TEST_F(OptimalityPhaseEnds, TheFactorizationCanExhaustItsLadder) {
    q.cost = {-2.0, -0.25};
    for (const bool on : {true, false}) {
        SCOPED_TRACE(on);
        options.refactor_before_end = on;
        seen_updated = false;
        Factor::on_update = [this](Factor::Update &) { seen_updated = true; };
        Factor::on_solve = [this](Factor::Solve kind, std::span<double> out) {
            if (seen_updated && kind == Factor::Solve::kForward) {
                out[0] += 1e-3;
            }
        };
        const KernelResult r = solve();
        ASSERT_TRUE(seen_updated);
        EXPECT_EQ(r.x, kHalfway);
        EXPECT_EQ(r.status, on ? KernelStatus::kNumericalError : KernelStatus::kOptimal);
        EXPECT_EQ(r.reason, on ? KernelReason::kBasis : KernelReason::kNone);
        EXPECT_EQ(r.basis_reason, on ? BasisReason::kLuLadderExhausted : BasisReason::kNone);
        EXPECT_EQ(r.optimality.exit_refactorized_status, on ? 1 : 0);
    }
}

// The multiplier of the row is off by more than the reduced cost of x1, and both bounds say so,
// with updated factors and with fresh ones.
TEST_F(OptimalityPhaseEnds, ASignThatNeitherBoundShows) {
    options.dual_rule = hven::detail::cert::DualRule::kOneScale;
    q.cost = {-2.0, -0.5 + 0x1p-20}; // the exact reduced cost at (1/2, 0) is 2^-20
    Phase::on_multipliers = [](std::span<double> pi, bool) {
        pi[0] += pi[0] == 0.0 ? 0.0 : 0x1p-10;
    };
    const KernelResult r = solve();
    EXPECT_EQ(r.status, KernelStatus::kInexact);
    EXPECT_EQ(r.reason, KernelReason::kMultiplierSign) << to_string(r.reason);
    EXPECT_EQ(r.reduced.stops_no_sign, 1);
    EXPECT_EQ(r.x, kHalfway);
    EXPECT_EQ(r.optimality.undecided_column_solves, 2);
    EXPECT_EQ(r.optimality.undecided_resolved_by_solve, 0);
    EXPECT_EQ(r.optimality.exit_refactorized, 1);
    EXPECT_EQ(r.optimality.released, 1);
}

// The same beside a third variable, whose sign is certain and which the ledger refuses. The open
// sign is what ends the solve, after the second ledger.
TEST_F(OptimalityPhaseEnds, ASignThatIsOpenCountsBeforeARefusal) {
    q = Qp{{{1.0, 0.25, 0.0}}, {{-kInf, 0.5}}, {{0.0, 2.0}, {0.0, 2.0}, {0.0, 1.0}}};
    q.cost = {-2.0, -0.5 + 0x1p-20, -1.0};
    for (const DualRule rule : {DualRule::kOwnGradient, DualRule::kOneScale}) {
        SCOPED_TRACE(rule == DualRule::kOneScale);
        options.dual_rule = rule;
        Phase::on_multipliers = [](std::span<double> pi, bool) {
            pi[0] += pi[0] == 0.0 ? 0.0 : 0x1p-10;
        };
        Phase::on_refinement = [](std::span<double> pi) { pi[0] += 1.0; }; // it is not kept
        Phase::refuses = [](Index l) { return l == 2; };
        Phase::free_releases = 0; // the ledger is asked at each release
        KernelResult r = solve();
        EXPECT_EQ(r.status, KernelStatus::kInexact);
        EXPECT_EQ(r.reduced.stops_no_sign, 1);
        EXPECT_EQ(r.reduced.stops_passed_over, 0);
        EXPECT_EQ(r.optimality.second_ledgers, 1);
        EXPECT_EQ(r.x, (std::vector<double>{0.5, 0.0, 0.0}));
        // A refused label costs no column solve, also if its own sign is the open one.
        Phase::refuses = [](Index l) { return l != 0; };
        r = solve();
        EXPECT_EQ(r.reduced.stops_no_sign, 0);
        EXPECT_EQ(r.reduced.stops_passed_over, 1);
        EXPECT_EQ(r.optimality.undecided_column_solves, 0);
    }
}

// An end without a step: the label goes back first, then the same iteration chooses again.
TEST_F(OptimalityPhaseEnds, ATrialIsRepeatedInTheSameIteration) {
    watch();
    bool fresh_too = false;
    bool updated = false;
    Phase::on_direction = [&](std::span<double>, bool u) { updated = u; };
    const auto refused = [&] { return updated || (fresh_too && !asked.empty()); };
    Phase::refuses_descent = [&](bool) { return refused(); };
    Phase::on_change = [&](ObjectiveChange &c, Index) { c.valid = c.valid && !refused(); };
    KernelResult r = solve();
    EXPECT_EQ(r.x, kBest);
    ASSERT_EQ(asked.size(), 1u);
    EXPECT_EQ(asked[0].value, static_cast<double>(KernelReason::kDescentUncertified));
    const Index iteration = asked[0].iteration;
    const std::vector<TraceEvent> chosen = events(trace, TraceKind::kEnter);
    ASSERT_EQ(chosen.size(), 3u); // x0, then x1 twice
    EXPECT_EQ(chosen[1].label, 1);
    EXPECT_EQ(chosen[2].label, 1);
    EXPECT_EQ(chosen[1].iteration, iteration);
    EXPECT_EQ(chosen[2].iteration, iteration);
    EXPECT_EQ(r.optimality.releases_undone, 1);

    // Refused with the fresh factors as well. That is an end of its own with one scale only.
    options.dual_rule = DualRule::kOneScale;
    fresh_too = true;
    asked.clear();
    r = solve();
    EXPECT_EQ(r.reason, KernelReason::kDescentUncertified);
    EXPECT_EQ(r.x, kHalfway);
    EXPECT_EQ(asked.size(), 1u);
    EXPECT_EQ(r.optimality.exit_refactorized, 1);
    EXPECT_EQ(r.iterations, iteration);
    EXPECT_EQ(r.labels.state, (std::vector<S>{S::kBasic, S::kNonbasic, S::kNonbasic}));

    // The other ends without a step.
    fresh_too = false;
    Phase::refuses_descent = nullptr;
    Phase::refuses_end_point = [&] { return updated; };
    asked.clear();
    r = solve();
    EXPECT_EQ(r.x, kBest);
    ASSERT_FALSE(asked.empty());
    EXPECT_EQ(asked[0].value, static_cast<double>(KernelReason::kFeasibilityUncertified));
    EXPECT_EQ(r.end_row, 0); // the last test passed
}

// The step before a barred exchange stands. The iteration is over, and the next one meets the same
// side again.
TEST_F(OptimalityPhaseEnds, AStepIsNotTakenBack) {
    q.upper[1] = 3.0; // x0 stops x1 at 2
    watch();
    int asked_to_enter = 0;
    bool always = false;
    Phase::on_entering = [&](EnteringColumn &c) {
        ++asked_to_enter;
        c.allowed = asked_to_enter == 1 || (!always && asked_to_enter > 2);
    };
    KernelResult r = solve();
    EXPECT_EQ(r.x, kBest);
    ASSERT_EQ(asked.size(), 2u); // and at the answer
    EXPECT_EQ(asked[0].value, static_cast<double>(KernelReason::kBasis));
    const Index iteration = asked[0].iteration;
    std::vector<TraceEvent> exchanged = events(trace, TraceKind::kExchange);
    ASSERT_EQ(exchanged.size(), 2u);
    EXPECT_EQ(exchanged[1].iteration, iteration + 1);
    EXPECT_EQ(r.optimality.directions_renewed, 1);
    EXPECT_EQ(r.optimality.released, 2);

    always = true;
    asked_to_enter = 0;
    asked.clear();
    r = solve();
    EXPECT_EQ(r.basis_reason, BasisReason::kRepairBarred);
    EXPECT_EQ(r.x, kBest);
    EXPECT_EQ(asked.size(), 1u);
    EXPECT_EQ(r.iterations, iteration + 1);
    EXPECT_EQ(r.labels.state, (std::vector<S>{S::kBasic, S::kSuperbasic, S::kNonbasic}));
}

// A direction of an earlier iteration is formed anew with the fresh factors, not tried again; also
// if the factors were made anew since, and then only the direction is.
TEST_F(OptimalityPhaseEnds, ADirectionOfOldFactorsIsFormedAnew) {
    q.upper[1] = 3.0; // x0 stops x1 at 2
    watch();
    // The first exchange, on fresh factors, stands. In the second x0 may not leave: the step is
    // made, and x1 keeps its direction.
    for (const bool refactorized_before : {false, true}) {
        SCOPED_TRACE(refactorized_before);
        asked.clear();
        int entering = 0;
        bool solving = false;
        bool updated = false;
        Factor::on_update = [&](Factor::Update &) { updated = true; };
        Phase::on_entering = [&](EnteringColumn &c) {
            c.allowed = ++entering != 2;
            solving = false;
        };
        Phase::on_multipliers = [&](std::span<double>, bool) { solving = updated; };
        Factor::on_solve = [&, spoiled = false](Factor::Solve kind, std::span<double> out) mutable {
            if (refactorized_before && solving && !spoiled && kind == Factor::Solve::kTranspose) {
                spoiled = true; // the solve for the entering column makes the factors anew
                out[0] = kNan;
            }
        };
        std::vector<std::vector<double>> rates;
        Phase::on_rates = [&](std::span<double> rate) {
            rates.emplace_back(rate.begin(), rate.end());
        };
        Phase::on_direction = [&, calls = 0](std::span<double> d, bool) mutable {
            if (++calls == 3) {
                d[0] = 7.0;
            }
        };
        const KernelResult r = solve();
        EXPECT_EQ(r.x, kBest);
        EXPECT_EQ(r.optimality.directions_renewed, 1);
        ASSERT_EQ(rates.size(), 3u);
        EXPECT_EQ(rates[1], (std::vector<double>{-0.25, 1.0, 0.0}));
        EXPECT_EQ(rates[2], rates[1]);
        ASSERT_EQ(asked.size(), refactorized_before ? 1u : 2u);
        EXPECT_EQ(asked.back().value, static_cast<double>(KernelReason::kTerminalUntested));
    }
}

} // namespace

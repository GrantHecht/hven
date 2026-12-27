// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// The end of a solve where a test of the finished point, or the last reading of the basis, gives an
// answer that no known input leads to. Scripted through OptimalityPhaseSeam.

#include <cfenv>
#include <cstddef>
#include <span>
#include <utility>
#include <vector>

#include <gtest/gtest.h>

#include <hven/detail/qp/kernel/optimality_phase.h>
#include <hven/detail/qp/kernel/optimality_phase_seam.h>

#include "qp/support/kernel_test_support.h"

namespace {

using namespace hven::detail::kernel;
using hven::detail::basis::BasisReason;
using hven::detail::basis::LayerEvent;
using hven::detail::basis::LayerOutcome;
using hven::detail::cert::Cap;
using hven::detail::cert::CapsOutcome;
using hven::detail::cert::SecondOrder;
using hven::detail::cert::TerminalCaps;
using hven::kernel_test::kInf;
using hven::kernel_test::Qp;
using Phase = hven::detail::testing::OptimalityPhaseSeam;
using Point = std::vector<double>;

// min x - x^2 / 2 on [0, 1] from 0, with a row that is far away. H is not convex, so the basis, the
// slack of the row, is read before 0 is called a strict minimizer.
class FinishedPointSeams : public ::testing::Test {
  protected:
    FinishedPointSeams() { q.cost = {1.0}; }
    void SetUp() override { Phase::reset(); }
    void TearDown() override { Phase::reset(); }
    KernelResult solve(bool declared = false) {
        KernelInput in = q.input();
        in.hessian = {1, outer.data(), inner.data(), value.data()};
        in.convex_declared = declared;
        return minimize(in, {});
    }
    static void expect_error(const KernelResult &r, KernelReason reason) {
        EXPECT_EQ(r.status, KernelStatus::kNumericalError);
        EXPECT_EQ(r.reason, reason) << to_string(r.reason);
        EXPECT_EQ(r.multiplier_state, MultiplierState::kZeroed);
        EXPECT_EQ(r.bound_multipliers, Point{0.0});
        EXPECT_EQ(r.row_multipliers, Point{0.0});
        EXPECT_EQ(r.within_rounding_only, -1);
        ASSERT_TRUE(r.finished.has_value());
        EXPECT_EQ(r.finished->report, SecondOrder::kUnverified);
    }
    Qp q{{{1.0}}, {{-kInf, 5.0}}, {{0.0, 1.0}}};
    const std::vector<hven::detail::cert::Index> outer{0, 1};
    const std::vector<hven::detail::cert::Index> inner{0};
    const Point value{-1.0};
};

TEST_F(FinishedPointSeams, TheFirstTestThatFailsIsTheReason) {
    const std::vector<std::pair<Cap, KernelReason>> order{
        {Cap::kRows, KernelReason::kRowFeasibility},
        {Cap::kSign, KernelReason::kMultiplierSign},
        {Cap::kStationarity, KernelReason::kStationarity},
        {Cap::kComplementarity, KernelReason::kComplementarity}};
    for (std::size_t first = 0; first < order.size(); ++first) {
        SCOPED_TRACE(first);
        Phase::on_caps = [&](TerminalCaps &c) {
            c.outcome = CapsOutcome::kFailed;
            for (std::size_t k = order.size(); k-- > first;) {
                c.failed.add(order[k].first);
            }
        };
        const KernelResult r = solve();
        EXPECT_EQ(r.status, KernelStatus::kInexact);
        EXPECT_EQ(r.reason, order[first].second) << to_string(r.reason);
        EXPECT_EQ(r.multiplier_state, MultiplierState::kTested);
        EXPECT_EQ(r.bound_multipliers, Point{1.0});
        ASSERT_TRUE(r.finished.has_value());
        EXPECT_EQ(r.finished->report, SecondOrder::kCertifiedStrict); // of H and the sides
        EXPECT_EQ(r.within_rounding_only, 0);                         // the rows themselves are met
    }
}

// x = 0 and x >= 1.8e-9 with the cost -x: the solve moves the sides and ends at 0.9375e-9, the
// upper one of the first row. From there x is taken to 1.5375e-9, which is within the tolerance of
// the moved side and not of the caller's.
TEST_F(FinishedPointSeams, APointBeyondTheToleranceIsNotOptimalAfterAMove) {
    Qp row{{{1.0}, {1.0}}, {{0.0, 0.0}, {1.8e-9, kInf}}, {{-1.0, 1.0}}};
    row.cost = {-1.0};
    EXPECT_EQ(minimize(row.input(), {}).status, KernelStatus::kOptimal);
    Phase::on_finished_point = [](std::span<double> x) { x[0] += 0.6e-9; };
    const KernelResult r = minimize(row.input(), {});
    EXPECT_EQ(r.row_sides.moved, 1);
    EXPECT_NEAR(r.x[0], 1.5375e-9, 1e-15);
    EXPECT_EQ(r.status, KernelStatus::kNumericalError);
    EXPECT_EQ(r.reason, KernelReason::kFeasibilityUncertified) << to_string(r.reason);
    EXPECT_EQ(r.rows_beyond_tol, 1);
    ASSERT_TRUE(r.finished.has_value());
    EXPECT_NEAR(r.finished->caps.rows.violation_absolute, 1.5375e-9, 1e-15);
}

// min 1.2e-8 x - x^2 / 2 with the row 0 <= x <= 1, ended at 0 and then taken to 4e-9: that is off
// the side of the row, which holds nothing there. The gradient is within the tolerance without it.
// But the objective curves downwards, and there is no strict minimizer to certify. The step to 1 is
// refused, so that this point is the end.
TEST_F(FinishedPointSeams, ARowOffItsSideCertifiesNoStrictMinimizer) {
    Qp row{{{1.0}}, {{0.0, 1.0}}, {{-kInf, kInf}}};
    row.cost = {1.2e-8};
    KernelInput in = row.input();
    in.hessian = {1, outer.data(), inner.data(), value.data()};
    in.optimality_tolerance = 1e-9;
    in.feasibility_tolerance = 1e-9;
    KernelOptions options;
    options.dual_rule = hven::detail::cert::DualRule::kOwnGradient;
    KernelStart start; // the row holds x
    start.kind = StartKind::kWarm;
    start.labels.state = {LabelState::kBasic, LabelState::kNonbasic};
    start.labels.side.assign(2, NonbasicSide::kLower);
    double move = 0.0;
    Phase::on_finished_point = [&](std::span<double> x) { x[0] += move; };
    KernelResult r = minimize(in, start, options);
    EXPECT_EQ(r.status, KernelStatus::kOptimal) << to_string(r.reason);
    EXPECT_EQ(r.x, Point{0.0});
    ASSERT_TRUE(r.finished.has_value());
    EXPECT_EQ(r.finished->report, SecondOrder::kCertifiedStrict);

    move = 4e-9;
    Phase::refuses_descent = [](bool) { return true; };
    r = minimize(in, start, options);
    EXPECT_EQ(r.x, Point{4e-9});
    ASSERT_TRUE(r.finished.has_value());
    EXPECT_TRUE(r.finished->caps.passed());
    EXPECT_EQ(r.finished->caps.by_column.rows_off_side, 1);
    EXPECT_EQ(r.row_multipliers, Point{0.0});
    EXPECT_NE(r.finished->report, SecondOrder::kCertifiedStrict);
    EXPECT_EQ(r.status, KernelStatus::kInexact);
    EXPECT_EQ(r.reason, KernelReason::kSecondOrderUnverified) << to_string(r.reason);
}

// The rows are looked at once more at the point that is returned. If the tests passed and that look
// does not, the answer is not optimal: here the tests are made to say so.
TEST_F(FinishedPointSeams, TheLastLookAtTheRowsDecides) {
    Qp row{{{3.0}}, {{0x1p25, 0x1p25}}, {{-kInf, kInf}}};
    for (const double side : {0x1p25, 3.0}) {
        SCOPED_TRACE(side);
        row.row_lower = row.row_upper = {side};
        Phase::on_caps = [](TerminalCaps &c) {
            c.outcome = CapsOutcome::kPassed;
            c.failed = {};
        };
        const KernelResult r = minimize(row.input(), {});
        ASSERT_TRUE(r.finished.has_value());
        EXPECT_TRUE(r.finished->caps.passed());
        EXPECT_EQ(r.status, side == 3.0 ? KernelStatus::kOptimal : KernelStatus::kInexact);
        EXPECT_EQ(r.reason, side == 3.0 ? KernelReason::kNone : KernelReason::kRowFeasibility);
        EXPECT_EQ(r.within_rounding_only, side == 3.0 ? 0 : 1);
    }
}

TEST_F(FinishedPointSeams, AnAnswerThatIsNoReadingEndsInAnError) {
    CapsOutcome outcome = CapsOutcome::kUnsupported;
    Phase::on_caps = [&](TerminalCaps &c) { c.outcome = outcome; };
    expect_error(solve(), KernelReason::kFpEnvironmentUnsupported);
    outcome = CapsOutcome::kNotAnEnd;
    expect_error(solve(), KernelReason::kBoxContractViolation);
    outcome = CapsOutcome::kNonfiniteMultiplier;
    const KernelResult r = solve();
    expect_error(r, KernelReason::kBasis);
    EXPECT_EQ(r.basis_reason, BasisReason::kNonfiniteSolve);
}

// A status that leaves the labels as they are costs the statement about the second order only.
TEST_F(FinishedPointSeams, AStatusOfTheReadingDoesNotEndTheSolve) {
    int readings = 0;
    BasisReason reason = BasisReason::kNone;
    Phase::on_reading = [&](LayerOutcome &o) {
        ++readings;
        o.event = LayerEvent::kStatus;
        o.reason = reason;
    };
    for (const BasisReason of : {BasisReason::kLuLadderExhausted, BasisReason::kSolveResidual}) {
        reason = of;
        const KernelResult r = solve();
        EXPECT_EQ(r.status, KernelStatus::kInexact);
        EXPECT_EQ(r.reason, KernelReason::kSecondOrderUnverified) << to_string(r.reason);
        EXPECT_EQ(r.basis_reason, of);
        ASSERT_TRUE(r.finished.has_value());
        EXPECT_EQ(r.finished->report, SecondOrder::kUnverified);
        EXPECT_TRUE(r.finished->caps.failed.empty());
        EXPECT_EQ(r.bound_multipliers, Point{1.0});
        EXPECT_EQ(r.x, Point{0.0});
    }
    EXPECT_EQ(readings, 2);
    // These end a solve wherever they come up.
    for (const BasisReason of : {BasisReason::kLuContractViolation, BasisReason::kLuOutOfStorage,
                                 BasisReason::kLuInternalError}) {
        reason = of;
        const KernelResult r = solve();
        EXPECT_EQ(r.status, KernelStatus::kNumericalError);
        EXPECT_EQ(r.reason, KernelReason::kBasis);
        EXPECT_EQ(r.basis_reason, of);
        EXPECT_FALSE(r.finished.has_value());
    }
}

// Where the answer is known without it, the basis is not read.
TEST_F(FinishedPointSeams, NothingIsReadThatCannotChangeTheStatement) {
    int readings = 0;
    Phase::on_reading = [&](LayerOutcome &) { ++readings; };
    (void)solve();
    EXPECT_EQ(readings, 1);
    const KernelResult declared = solve(true);
    EXPECT_EQ(declared.status, KernelStatus::kOptimal);
    EXPECT_EQ(declared.finished->report, SecondOrder::kDeclared);
    EXPECT_EQ(readings, 1);
    // -x0 x1 on [0, 1]^2: both sides are weakly active at 0, and neither alone leads down.
    const Qp both{{{1.0, 1.0}}, {{-kInf, 5.0}}, {{0.0, 1.0}, {0.0, 1.0}}};
    const std::vector<hven::detail::cert::Index> both_outer{0, 1, 2};
    const std::vector<hven::detail::cert::Index> both_inner{1, 0};
    const Point both_values{-1.0, -1.0};
    KernelInput in = both.input();
    in.hessian = {2, both_outer.data(), both_inner.data(), both_values.data()};
    EXPECT_EQ(minimize(in, {}).finished->report, SecondOrder::kIndicated);
    EXPECT_EQ(readings, 1);
    (void)minimize(q.input(), {}); // H = 0
    EXPECT_EQ(readings, 1);
    // -x1 x2 with x0 + x1 = 0, x0 basic and x1 at 0: here only an estimate is known.
    const std::vector<hven::detail::cert::Index> last_outer{0, 0, 1, 2};
    const std::vector<hven::detail::cert::Index> last_inner{2, 1};
    const Qp basic{{{1.0, 1.0, 0.0}}, {{0.0, 0.0}}, {{-kInf, kInf}, {0.0, 1.0}, {0.0, 1.0}}};
    in = basic.input();
    in.hessian = {3, last_outer.data(), last_inner.data(), both_values.data()};
    KernelStart start;
    start.kind = StartKind::kWarm;
    start.labels.state = {LabelState::kBasic, LabelState::kNonbasic, LabelState::kNonbasic,
                          LabelState::kNonbasic};
    start.labels.side.assign(4, NonbasicSide::kLower);
    const KernelResult weak = minimize(in, start);
    EXPECT_EQ(weak.finished->report, SecondOrder::kIndicated);
    EXPECT_EQ(weak.finished->evidence.sigma_certified, 0.0); // the estimate is no proof
    EXPECT_GT(weak.finished->evidence.sigma_indicated, 0.0);
    EXPECT_EQ(readings, 1);
    // x0 stays at 1/2, between its bounds.
    const std::vector<hven::detail::cert::Index> two_outer{0, 0, 1};
    const std::vector<hven::detail::cert::Index> two_inner{1};
    Qp left{{{1.0, 0.0}}, {{-kInf, 5.0}}, {{0.0, 1.0}, {0.0, 1.0}}};
    left.cost = {0.0, 1.0};
    in = left.input();
    in.hessian = {2, two_outer.data(), two_inner.data(), value.data()};
    start = {};
    start.x = {0.5, 0.0};
    EXPECT_TRUE(minimize(in, start).finished->evidence.temporary_left);
    EXPECT_EQ(readings, 1);
    Qp alone{{}, {}, {{0.0, 1.0}}};
    alone.cost = {1.0};
    in = alone.input();
    in.hessian = {1, outer.data(), inner.data(), value.data()};
    EXPECT_EQ(minimize(in, {}).finished->report, SecondOrder::kCertifiedStrict);
    EXPECT_EQ(readings, 1);
}

// Whatever a repair has done to the labels, the tests before it do not count.
TEST_F(FinishedPointSeams, AfterARepairThePointIsTestedAgain) {
    int readings = 0;
    int tests = 0;
    Phase::on_caps = [&](TerminalCaps &) { ++tests; };
    Phase::on_reading = [&](LayerOutcome &o) {
        if (++readings == 1) {
            o.event = LayerEvent::kRepaired;
        }
    };
    const KernelResult r = solve();
    EXPECT_EQ(r.status, KernelStatus::kOptimal) << to_string(r.reason);
    EXPECT_EQ(r.counters.exit_answer_discarded, 1);
    EXPECT_EQ(readings, 2);
    EXPECT_EQ(tests, 2);
}

// The rows are tested in two ways. Where both fail the point itself is the reason.
TEST_F(FinishedPointSeams, APointThatMissesARowByBothTestsHasNoAnswer) {
    bool tested = false;
    Phase::on_caps = [&](TerminalCaps &c) {
        tested = true;
        c.outcome = CapsOutcome::kFailed;
        c.failed.add(Cap::kRows);
    };
    EXPECT_EQ(solve().reason, KernelReason::kRowFeasibility);
    tested = false;
    Phase::refuses_end_point = [&] { return tested; };
    const KernelResult r = solve();
    EXPECT_EQ(r.status, KernelStatus::kNumericalError);
    EXPECT_EQ(r.reason, KernelReason::kFeasibilityUncertified) << to_string(r.reason);
}

// The mode is tested once more after everything else: what was found goes with it.
TEST_F(FinishedPointSeams, ALostModeTakesTheAnswerAway) {
    Phase::on_reading = [](LayerOutcome &) { std::fesetround(FE_UPWARD); };
    const KernelResult r = solve();
    std::fesetround(FE_TONEAREST);
    EXPECT_EQ(r.status, KernelStatus::kNumericalError);
    EXPECT_EQ(r.reason, KernelReason::kFpEnvironmentUnsupported);
    EXPECT_FALSE(r.finished.has_value());
    EXPECT_EQ(r.multiplier_state, MultiplierState::kZeroed);
    EXPECT_EQ(r.bound_multipliers, Point{0.0});
    EXPECT_EQ(r.rows_beyond_tol, -1);
    EXPECT_EQ(r.endpoint_passed, -1);
}

} // namespace

// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// The end of a solve where a test of the finished point, or the last reading of the basis, gives an
// answer that no known input leads to. Scripted through OptimalityPhaseSeam.

#include <cfenv>
#include <cstddef>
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
        EXPECT_EQ(r.finished->second_order, SecondOrder::kUnverified);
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
        EXPECT_EQ(r.finished->second_order, SecondOrder::kCertifiedStrict); // of H and the sides
        EXPECT_EQ(r.within_rounding_only, first == 0 ? -1 : 0);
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
        EXPECT_EQ(r.finished->second_order, SecondOrder::kUnverified);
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
    EXPECT_EQ(declared.finished->second_order, SecondOrder::kDeclared);
    EXPECT_EQ(readings, 1);
    q.cost = {0.0}; // the side is weakly active
    EXPECT_EQ(solve().finished->second_order, SecondOrder::kIndicated);
    EXPECT_EQ(readings, 1);
    (void)minimize(q.input(), {}); // H = 0
    EXPECT_EQ(readings, 1);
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

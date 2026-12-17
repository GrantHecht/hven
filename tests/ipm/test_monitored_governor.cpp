// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

///////////////////////////////////////////////////////////////////////////////
// Unit tests for MonitoredBarrierGovernor — the free<->monotone monitored
// barrier governor.
//
// The monitor / handoff / Fiacco–McCormick / re-entry / mu-event / reset logic
// is driven directly through the testable state-machine seam (decide() and the
// pure/reference-window members) WITHOUT a real KKT solve: every IpmIterate is
// hand-built with the residual scalars the monitor reads (kkt_inf_ / econ_inf_ /
// icon_inf_ / barr_inf_). Free-mode delegation is exercised separately through
// update_barrier with a recording fake governor injected as the delegate.
//
// Every scenario's arithmetic is computed BY HAND in the comments from the
// rules and constants documented in monitored_governor.h:
//   kAdaptiveMuKktErrorRedIters   = 4
//   kAdaptiveMuKktErrorRedFact    = 0.9999
//   kAdaptiveMuMonotoneInitFactor = 0.8
//   kBarrierKappaMu               = 0.2
//   kBarrierThetaMu               = 1.5
//   kBarrierTolFactor             = 10.0
//
// UNITY RULE: the unity build defeats anonymous namespaces for ODR, so every
// file-local helper here is prefixed MonGov* to stay globally unique across
// tests/cpp/ (grep-confirmed no other "MonGov" symbol exists).
///////////////////////////////////////////////////////////////////////////////

#include <cmath>
#include <memory>
#include <vector>

#include <gtest/gtest.h>

#include <hven/detail/ipm/classic_adaptive_governor.h>
#include <hven/detail/ipm/globalization/globalization_mechanism.h>
#include <hven/detail/ipm/globalization/l1_restoration.h>
#include <hven/detail/ipm/monitored_governor.h>

#include "ipm/support/solver_test_utils.h"

namespace {

using hven::IpmIterate;
using hven::IpmSolver;
using hven::detail::AcceptanceStrategy;
using hven::detail::BarrierGovernor;
using hven::detail::GlobalizationMechanism;
using hven::detail::kAdaptiveMuKktErrorRedFact;
using hven::detail::kBarrierTolFactor;
using hven::detail::MonitoredBarrierGovernor;
using hven::detail::SolverContext;
using HvenTest::InertSolverContext;

// Build an IpmIterate carrying only the residual scalars the monitor reads.
IpmIterate MonGovIterate(double kkt_inf, double econ_inf, double icon_inf, double barr_inf) {
    IpmIterate it;
    it.kkt_inf = kkt_inf;
    it.econ_inf = econ_inf;
    it.icon_inf = icon_inf;
    it.barr_inf = barr_inf;
    return it;
}

// An IpmIterate (the `current` argument decide()/update_barrier() now take
// directly) with every residual equal to `v`, so monitor_error = 4 v² and
// barrier_subproblem_error = v.
IpmIterate MonGovUniform(double v) { return MonGovIterate(v, v, v, v); }

// Recording fake free-mode delegate: never consulted unless the governor is in
// free mode. Records the call and echoes a sentinel mu + barr_obj so the test
// can prove the pass-through is verbatim.
class MonGovFakeDelegate : public BarrierGovernor {
  public:
    int calls = 0;
    double seen_mu_in = 0.0;
    double seen_avgcomp = 0.0;
    double seen_mincomp = 0.0;
    double return_mu = 12345.0;
    double set_barr_obj = 678.0;

    double update_barrier(hven::IpmBarrierMode, double mu_in, double avgcomp, double mincomp,
                          Eigen::VectorXd &, Eigen::VectorXd &, Eigen::VectorXd &,
                          Eigen::VectorXd &, GlobalizationMechanism &, SolverContext &,
                          double &barr_obj, const IpmIterate &, bool &mu_event) override {
        ++calls;
        seen_mu_in = mu_in;
        seen_avgcomp = avgcomp;
        seen_mincomp = mincomp;
        barr_obj = set_barr_obj;
        mu_event = true; // deliberately set: must NOT leak past the free path.
        return return_mu;
    }
    void reset() override {}
};

// Inert mechanism — the fake delegate ignores it, so its body must never run.
class MonGovUnusedMechanism : public GlobalizationMechanism {
  public:
    double compute_step(hven::IpmLineSearchMode, double, double, double, double, Eigen::VectorXd &,
                        Eigen::VectorXd &, Eigen::VectorXd &, Eigen::VectorXd &, Eigen::VectorXd &,
                        AcceptanceStrategy &, double &, double &, IpmIterate &,
                        const std::vector<IpmIterate> &, SolverContext &) override {
        ADD_FAILURE() << "mechanism must not be reached";
        return 1.0;
    }
    void max_primal_dual_step(Eigen::VectorXd &, Eigen::VectorXd &, double, double &, double &,
                              const SolverContext &) override {
        ADD_FAILURE() << "mechanism must not be reached";
    }
    void reset() override {}
};

// -----------------------------------------------------------------------------
// (1) monitor_error / barrier_subproblem_error composition.
// -----------------------------------------------------------------------------

TEST(MonGovErrorNorm, MonitorErrorIsSumOfSquaredResiduals) {
    // kkt=1, econ=2, icon=3, barr=4 -> 1 + 4 + 9 + 16 = 30.
    const IpmIterate it = MonGovIterate(1.0, 2.0, 3.0, 4.0);
    EXPECT_DOUBLE_EQ(MonitoredBarrierGovernor::monitor_error(it), 30.0);
    // subproblem error is the max part = 4.
    EXPECT_DOUBLE_EQ(MonitoredBarrierGovernor::barrier_subproblem_error(it), 4.0);
}

// -----------------------------------------------------------------------------
// (2) Monitor window truth table.
// -----------------------------------------------------------------------------

TEST(MonGovMonitorWindow, FewerThanFourRefsAlwaysSufficient) {
    MonitoredBarrierGovernor g;
    // 0..3 references: sufficient regardless of a huge current error.
    for (int n = 0; n < 4; ++n) {
        EXPECT_TRUE(g.check_sufficient_progress(1e30)) << "n=" << n;
        g.remember_accepted(1.0);
    }
    // Now 4 references, all == 1.0: 1e30 <= 0.9999*1.0 is false -> not sufficient.
    EXPECT_EQ(g.reference_values().size(), 4u);
    EXPECT_FALSE(g.check_sufficient_progress(1e30));
}

TEST(MonGovMonitorWindow, SufficientDecreaseBoundary) {
    MonitoredBarrierGovernor g;
    for (int n = 0; n < 4; ++n) {
        g.remember_accepted(1.0); // window = {1,1,1,1}
    }
    // factor * ref = 0.9999 * 1.0 = 0.9999.
    //   curr just below (0.9998) -> sufficient.
    //   curr exactly at the boundary (0.9999) -> sufficient (<=).
    //   curr just above (1.0) -> NOT sufficient.
    EXPECT_TRUE(g.check_sufficient_progress(0.9998));
    EXPECT_TRUE(g.check_sufficient_progress(kAdaptiveMuKktErrorRedFact * 1.0));
    EXPECT_FALSE(g.check_sufficient_progress(1.0));
}

TEST(MonGovMonitorWindow, NonmonotoneAnyReferenceSatisfies) {
    MonitoredBarrierGovernor g;
    // window = {0.5, 0.5, 0.5, 10.0}. curr = 5.0.
    //   against 0.5: 5.0 <= 0.49995? no.
    //   against 10.0: 5.0 <= 9.999?  yes -> sufficient (any reference suffices).
    g.remember_accepted(0.5);
    g.remember_accepted(0.5);
    g.remember_accepted(0.5);
    g.remember_accepted(10.0);
    EXPECT_TRUE(g.check_sufficient_progress(5.0));
    // curr = 9.9999 > 0.9999*10 = 9.999 and > all others -> not sufficient.
    EXPECT_FALSE(g.check_sufficient_progress(9.9999));
}

TEST(MonGovMonitorWindow, ReferenceListFifoCapAtFour) {
    MonitoredBarrierGovernor g;
    g.remember_accepted(1.0);
    g.remember_accepted(2.0);
    g.remember_accepted(3.0);
    g.remember_accepted(4.0); // window = {1,2,3,4}
    g.remember_accepted(5.0); // pop 1 -> window = {2,3,4,5}
    ASSERT_EQ(g.reference_values().size(), 4u);
    EXPECT_DOUBLE_EQ(g.reference_values().front(), 2.0);
    EXPECT_DOUBLE_EQ(g.reference_values().back(), 5.0);
}

// -----------------------------------------------------------------------------
// (4) Handoff arithmetic.
// -----------------------------------------------------------------------------

TEST(MonGovHandoff, MuIsPointEightTimesAvgComp) {
    // 0.8 * 1e-3 = 8e-4, inside [1e-12, 100].
    EXPECT_DOUBLE_EQ(MonitoredBarrierGovernor::handoff_mu(1e-3, 1e-12, 100.0), 8e-4);
    // clamp to max: 0.8 * 1000 = 800 -> clamped to 100.
    EXPECT_DOUBLE_EQ(MonitoredBarrierGovernor::handoff_mu(1000.0, 1e-12, 100.0), 100.0);
    // clamp to min: 0.8 * 1e-15 = 8e-16 -> clamped to 1e-12.
    EXPECT_DOUBLE_EQ(MonitoredBarrierGovernor::handoff_mu(1e-15, 1e-12, 100.0), 1e-12);
}

TEST(MonGovHandoff, DecideSwitchesToMonotoneOnMonitorFailure) {
    MonitoredBarrierGovernor g;
    // Prime a full, tight reference window so the monitor fails on a large error.
    for (int n = 0; n < 4; ++n) {
        g.remember_accepted(1.0);
    }
    // current monitor_error = 4 * 100^2 = 40000 >> 0.9999 -> monitor fails.
    const auto current = MonGovUniform(100.0);
    const auto d = g.decide(current, /*mu_in=*/0.01, /*avgcomp=*/1e-3, /*bar_tol=*/1e-6,
                            /*kkt_tol=*/1e-6, /*min_mu=*/1e-12, /*max_mu=*/100.0);
    EXPECT_TRUE(d.monotone);
    EXPECT_TRUE(d.mu_event);      // handoff begins a new barrier subproblem.
    EXPECT_DOUBLE_EQ(d.mu, 8e-4); // 0.8 * 1e-3.
    EXPECT_TRUE(g.in_monotone_mode());
    EXPECT_DOUBLE_EQ(g.monotone_mu(), 8e-4);
    EXPECT_EQ(g.last_monotone_switches(), 1);
}

// -----------------------------------------------------------------------------
// (6) Fiacco–McCormick sequence, floor, and subproblem-convergence gate.
// -----------------------------------------------------------------------------

TEST(MonGovFiaccoMcCormick, SequenceHandComputed) {
    // bar_tol = kkt_tol = 1e-6 -> floor = min(1e-6,1e-6)/(10+1) = 1e-6/11 ≈ 9.09e-8.
    // min_mu = 1e-12, max_mu = 100 (both inert here).
    const double bt = 1e-6, kt = 1e-6, lo = 1e-12, hi = 100.0;
    // mu0 = 0.1: min(0.2*0.1=0.02, 0.1^1.5=0.0316227766) = 0.02.
    const double mu1 = MonitoredBarrierGovernor::fiacco_mccormick_mu(0.1, bt, kt, lo, hi);
    EXPECT_DOUBLE_EQ(mu1, 0.02);
    // mu1 = 0.02: min(0.2*0.02=0.004, 0.02^1.5) ; 0.02^1.5 = 0.02*sqrt(0.02).
    const double expect2 = std::min(0.2 * 0.02, std::pow(0.02, 1.5));
    const double mu2 = MonitoredBarrierGovernor::fiacco_mccormick_mu(0.02, bt, kt, lo, hi);
    EXPECT_DOUBLE_EQ(mu2, expect2); // 0.02^1.5 ≈ 0.0028284 < 0.004 -> superlinear wins.
    EXPECT_LT(mu2, 0.004);
}

TEST(MonGovFiaccoMcCormick, FloorClampsTinyMu) {
    // mu = 1e-7: linear 0.2e-7 = 2e-8, superlinear (1e-7)^1.5 ≈ 3.162e-11.
    // min = 3.162e-11 < floor (1e-6/11 ≈ 9.09e-8) -> clamped up to the floor.
    const double floor = 1e-6 / (kBarrierTolFactor + 1.0);
    const double mu = MonitoredBarrierGovernor::fiacco_mccormick_mu(1e-7, 1e-6, 1e-6, 1e-12, 100.0);
    EXPECT_DOUBLE_EQ(mu, floor);
}

TEST(MonGovFiaccoMcCormick, GateBlocksAdvanceUntilSubproblemConverged) {
    MonitoredBarrierGovernor g;
    // Force into monotone mode at monotone_mu_ = 0.8 * 0.0125 = 0.01.
    for (int n = 0; n < 4; ++n) {
        g.remember_accepted(1e-30); // tight refs -> any real error fails the monitor
    }
    const auto trigger = MonGovUniform(1.0); // monitor_error = 4 >> refs
    g.decide(trigger, 0.01, /*avgcomp=*/0.0125, 1e-6, 1e-6, 1e-12, 100.0);
    ASSERT_TRUE(g.in_monotone_mode());
    ASSERT_DOUBLE_EQ(g.monotone_mu(), 0.01);
    const double mu_before = g.monotone_mu();

    // Gate threshold = kBarrierTolFactor * mu = 10 * 0.01 = 0.1.
    // (a) sub_problem_error = 0.2 (barr_inf_) > 0.1 -> NO advance, NO mu_event.
    //     Keep the monitor "failing" (monitor_error large) so we stay monotone:
    //     residuals {0.05,0.05,0.05,0.2}: monitor_error = 3*0.0025 + 0.04 large vs 1e-30.
    const IpmIterate not_converged = MonGovIterate(0.05, 0.05, 0.05, 0.2);
    auto d_hold = g.decide(not_converged, mu_before, 0.0125, 1e-6, 1e-6, 1e-12, 100.0);
    EXPECT_TRUE(d_hold.monotone);
    EXPECT_FALSE(d_hold.mu_event);
    EXPECT_DOUBLE_EQ(g.monotone_mu(), mu_before); // held.

    // (b) sub_problem_error = 0.05 (all parts) <= 0.1 -> advance, mu_event.
    //     monitor_error = 4*0.05^2 = 0.01 still >> 1e-30 refs -> stays monotone.
    const IpmIterate converged = MonGovIterate(0.05, 0.05, 0.05, 0.05);
    auto d_adv = g.decide(converged, g.monotone_mu(), 0.0125, 1e-6, 1e-6, 1e-12, 100.0);
    EXPECT_TRUE(d_adv.monotone);
    EXPECT_TRUE(d_adv.mu_event);
    // advanced: 0.01 -> min(0.2*0.01=0.002, 0.01^1.5=0.001) = 0.001.
    EXPECT_DOUBLE_EQ(g.monotone_mu(), 0.001);
    EXPECT_DOUBLE_EQ(d_adv.mu, 0.001);
    EXPECT_EQ(g.last_monotone_iters(), 2); // two monotone-mode decide() calls.
}

// -----------------------------------------------------------------------------
// (5) Re-entry to free mode when the KKT error re-enters the reference band.
// -----------------------------------------------------------------------------

TEST(MonGovReentry, ReturnsToFreeWhenErrorReentersBand) {
    MonitoredBarrierGovernor g;
    // Reference band frozen at monitor_error = 4*1^2 = 4 (residuals all 1.0)
    // captured four times, then a handoff to monotone.
    for (int n = 0; n < 4; ++n) {
        g.remember_accepted(4.0);
    }
    const auto fail = MonGovUniform(100.0); // monitor_error 40000 -> fails
    g.decide(fail, 0.01, 1e-3, 1e-6, 1e-6, 1e-12, 100.0);
    ASSERT_TRUE(g.in_monotone_mode());

    // Now the error re-enters the band: residuals all 0.5 -> monitor_error = 1.0.
    // 1.0 <= 0.9999 * 4.0 = 3.9996 -> sufficient -> re-enter free.
    const auto recover = MonGovUniform(0.5);
    const auto d = g.decide(recover, 0.01, 1e-3, 1e-6, 1e-6, 1e-12, 100.0);
    EXPECT_FALSE(d.monotone);
    EXPECT_FALSE(d.mu_event); // re-entry does not fire a mu_event.
    EXPECT_FALSE(g.in_monotone_mode());
    // The recovering error was pushed onto the reference window (FIFO): back = 1.0.
    EXPECT_DOUBLE_EQ(g.reference_values().back(), 1.0);
}

// -----------------------------------------------------------------------------
// mu_event exactness — fires ONLY on handoff and on strict monotone advances.
// -----------------------------------------------------------------------------

TEST(MonGovMuEvent, StayingFreeDoesNotFire) {
    MonitoredBarrierGovernor g;
    // Empty window (<4 refs) -> monitor sufficient -> stay free.
    const auto current = MonGovUniform(1.0);
    const auto d = g.decide(current, 0.01, 1e-3, 1e-6, 1e-6, 1e-12, 100.0);
    EXPECT_FALSE(d.monotone);
    EXPECT_FALSE(d.mu_event);
    EXPECT_EQ(g.last_monotone_switches(), 0);
}

TEST(MonGovMuEvent, HoldingMonotoneDoesNotFire) {
    MonitoredBarrierGovernor g;
    for (int n = 0; n < 4; ++n) {
        g.remember_accepted(1e-30);
    }
    g.decide(MonGovUniform(1.0), 0.01, 0.0125, 1e-6, 1e-6, 1e-12, 100.0); // handoff
    ASSERT_TRUE(g.in_monotone_mode());
    // sub_problem_error = 100 (barr_inf_) > 10*0.01 = 0.1 -> gate blocks -> hold.
    const IpmIterate big = MonGovIterate(1.0, 1.0, 1.0, 100.0);
    const auto d = g.decide(big, g.monotone_mu(), 0.0125, 1e-6, 1e-6, 1e-12, 100.0);
    EXPECT_TRUE(d.monotone);
    EXPECT_FALSE(d.mu_event);
}

// -----------------------------------------------------------------------------
// reset() truth table.
// -----------------------------------------------------------------------------

TEST(MonGovReset, ClearsAllState) {
    MonitoredBarrierGovernor g;
    for (int n = 0; n < 4; ++n) {
        g.remember_accepted(1e-30);
    }
    g.decide(MonGovUniform(1.0), 0.01, 0.0125, 1e-6, 1e-6, 1e-12, 100.0); // -> monotone
    ASSERT_TRUE(g.in_monotone_mode());
    ASSERT_GT(g.reference_values().size(), 0u);
    ASSERT_EQ(g.last_monotone_switches(), 1);

    g.reset();
    EXPECT_FALSE(g.in_monotone_mode());
    EXPECT_EQ(g.reference_values().size(), 0u);
    EXPECT_DOUBLE_EQ(g.monotone_mu(), 0.0);
    EXPECT_EQ(g.last_monotone_switches(), 0);
    EXPECT_EQ(g.last_monotone_iters(), 0);
}

// -----------------------------------------------------------------------------
// Free-mode delegation pass-through (through the full update_barrier plumbing).
// -----------------------------------------------------------------------------

TEST(MonGovDelegation, FreeModeForwardsToDelegateVerbatim) {
    auto fake_owned = std::make_unique<MonGovFakeDelegate>();
    MonGovFakeDelegate *fake = fake_owned.get();
    MonitoredBarrierGovernor g(std::move(fake_owned));

    // Minimal all-zero-dimension context: the fake delegate ignores it.
    InertSolverContext inert;
    SolverContext ctx = inert.ctx();
    MonGovUnusedMechanism mechanism;
    Eigen::VectorXd XSL, RHS, DXSL, Temp; // empty (dims all zero).

    // Fresh governor, empty window -> monitor sufficient -> stays free -> delegates.
    const auto current = MonGovUniform(1.0);
    double barr_obj = -1.0;
    bool mu_event = false;
    const double mu = g.update_barrier(hven::IpmBarrierMode::kLoqo, /*mu_in=*/0.007,
                                       /*avgcomp=*/0.55, /*mincomp=*/0.11, XSL, RHS, DXSL, Temp,
                                       mechanism, ctx, barr_obj, current, mu_event);
    EXPECT_EQ(fake->calls, 1);
    EXPECT_DOUBLE_EQ(fake->seen_mu_in, 0.007);      // mu_in forwarded verbatim.
    EXPECT_DOUBLE_EQ(fake->seen_avgcomp, 0.55);     // avgcomp forwarded verbatim.
    EXPECT_DOUBLE_EQ(fake->seen_mincomp, 0.11);     // mincomp forwarded verbatim.
    EXPECT_DOUBLE_EQ(mu, fake->return_mu);          // delegate's mu returned.
    EXPECT_DOUBLE_EQ(barr_obj, fake->set_barr_obj); // delegate's barr_obj propagated.
    EXPECT_FALSE(mu_event); // delegate's inner event must NOT leak past the free path.
    EXPECT_FALSE(g.in_monotone_mode());
}

// -----------------------------------------------------------------------------
// Multi-call sequences driven THROUGH update_barrier (not decide() directly),
// each call passing a DIFFERENT `current`. This exercises the fix for the
// governor reading the wrong iterate: with the old `iters` (history) parameter,
// a caller that popped the current iterate before calling update_barrier (as
// alg_impl does) would make every one of these calls see the PREVIOUS current
// instead of the one just passed. `current` is now the argument itself, so
// each call below must react to exactly the value passed to it.
// -----------------------------------------------------------------------------

TEST(MonGovSequence, SufficientProgressVerdictFlipsWithPassedCurrent) {
    auto fake_owned = std::make_unique<MonGovFakeDelegate>();
    MonGovFakeDelegate *fake = fake_owned.get();
    MonitoredBarrierGovernor g(std::move(fake_owned));

    // Minimal all-zero-dimension context (as MonGovDelegation above): the fake
    // delegate ignores it, and with inequal_cons_ == 0 the monotone-mode
    // barrier tail (unused here in the free-mode call, but exercised by the
    // next test) is also a no-op over empty XSL/RHS.
    InertSolverContext inert;
    SolverContext ctx = inert.ctx();
    MonGovUnusedMechanism mechanism;
    Eigen::VectorXd XSL, RHS, DXSL, Temp;

    // Prime a full reference window of four 1.0's.
    for (int n = 0; n < 4; ++n) {
        g.remember_accepted(1.0);
    }

    // Call 1: current has icon_inf_ = 0.9, everything else 0 -> monitor_error =
    // 0.9^2 = 0.81. 0.81 <= 0.9999 * 1.0 -> sufficient -> stays free -> delegates.
    const IpmIterate current1 = MonGovIterate(0.0, 0.0, 0.9, 0.0);
    double barr_obj1 = 0.0;
    bool event1 = false;
    g.update_barrier(hven::IpmBarrierMode::kLoqo, 0.01, 0.0125, 0.0, XSL, RHS, DXSL, Temp,
                     mechanism, ctx, barr_obj1, current1, event1);
    EXPECT_FALSE(event1);
    EXPECT_FALSE(g.in_monotone_mode());
    EXPECT_EQ(fake->calls, 1);
    // remember_accepted(0.81) pops the oldest 1.0 -> window = {1,1,1,0.81}.
    ASSERT_EQ(g.reference_values().size(), 4u);
    EXPECT_DOUBLE_EQ(g.reference_values().back(), 0.81);

    // Call 2: current has icon_inf_ = 1.0, everything else 0 -> monitor_error =
    // 1.0^2 = 1.0. Checked against window {1,1,1,0.81}: 1.0 <= 0.9999*1.0 =
    // 0.9999? no. 1.0 <= 0.9999*0.81 = 0.809919? no. Fails every reference ->
    // handoff to monotone. This is the SAME kind of residual shape as call 1
    // (only icon_inf_ differs, 0.9 -> 1.0): the verdict flip is driven purely
    // by the `current` passed to THIS call, not by any stale value.
    const IpmIterate current2 = MonGovIterate(0.0, 0.0, 1.0, 0.0);
    double barr_obj2 = 0.0;
    bool event2 = false;
    g.update_barrier(hven::IpmBarrierMode::kLoqo, 0.01, 0.0125, 0.0, XSL, RHS, DXSL, Temp,
                     mechanism, ctx, barr_obj2, current2, event2);
    EXPECT_TRUE(event2);
    EXPECT_TRUE(g.in_monotone_mode());
    EXPECT_DOUBLE_EQ(g.monotone_mu(), 0.01); // handoff_mu(0.0125, ...) = 0.8*0.0125.
    // The free delegate is never consulted again once monotone mode is entered.
    EXPECT_EQ(fake->calls, 1);
}

TEST(MonGovSequence, FiaccoMcCormickGateAdvancesOnSatisfyingCall) {
    // Default governor (real ClassicAdaptiveGovernor free delegate) -- never
    // reached, since every call below forces/keeps monotone mode.
    MonitoredBarrierGovernor g;

    InertSolverContext inert;
    SolverContext ctx = inert.ctx();
    MonGovUnusedMechanism mechanism;
    Eigen::VectorXd XSL, RHS, DXSL, Temp;

    // Prime a tight reference window so the monitor fails for the rest of this
    // test regardless of the (small) currents passed below -- isolates the FM
    // gate behavior from the monitor's free<->monotone re-entry decision.
    for (int n = 0; n < 4; ++n) {
        g.remember_accepted(1e-30);
    }

    // Call 1 (handoff): current = uniform 1.0 -> monitor_error = 4 >> refs.
    // monotone_mu_ = handoff_mu(0.0125, ...) = 0.8*0.0125 = 0.01.
    double barr_obj = 0.0;
    bool event = false;
    g.update_barrier(hven::IpmBarrierMode::kLoqo, 0.01, /*avgcomp=*/0.0125, 0.0, XSL, RHS, DXSL,
                     Temp, mechanism, ctx, barr_obj, MonGovUniform(1.0), event);
    ASSERT_TRUE(g.in_monotone_mode());
    ASSERT_DOUBLE_EQ(g.monotone_mu(), 0.01);
    ASSERT_TRUE(event);

    // Call 2 (hold): current = {0.05,0.05,0.05,0.2}. Gate threshold =
    // kBarrierTolFactor*mu = 10*0.01 = 0.1; sub_problem_error = max(...) = 0.2
    // > 0.1 -> gate blocks -> NO advance, NO mu_event.
    event = false;
    const double mu_after_hold = g.update_barrier(
        hven::IpmBarrierMode::kLoqo, g.monotone_mu(), 0.0125, 0.0, XSL, RHS, DXSL, Temp, mechanism,
        ctx, barr_obj, MonGovIterate(0.05, 0.05, 0.05, 0.2), event);
    EXPECT_FALSE(event);
    EXPECT_DOUBLE_EQ(g.monotone_mu(), 0.01);
    EXPECT_DOUBLE_EQ(mu_after_hold, 0.01);

    // Call 3 (advance): current = {0.05,0.05,0.05,0.05} -> sub_problem_error =
    // 0.05 <= 0.1 -> gate passes -> advance. IpmSolver::Settings defaults
    // bar_tol_ = kkt_tol_ = 1e-6, so floor = min(1e-6,1e-6)/(10+1) ≈ 9.09e-8,
    // well below the candidate, so
    // fiacco_mccormick_mu(0.01, 1e-6, 1e-6, min_mu_, max_mu_) =
    // max(9.09e-8, min(0.2*0.01=0.002, 0.01^1.5=0.001)) = 0.001 (superlinear
    // wins, matching MonGovFiaccoMcCormick.SequenceHandComputed's mu1->mu2 step),
    // then clamped to [1e-12, 100] (inert).
    event = false;
    const double mu_after_advance = g.update_barrier(
        hven::IpmBarrierMode::kLoqo, g.monotone_mu(), 0.0125, 0.0, XSL, RHS, DXSL, Temp, mechanism,
        ctx, barr_obj, MonGovIterate(0.05, 0.05, 0.05, 0.05), event);
    EXPECT_TRUE(event); // advance on exactly this call, not the previous hold.
    EXPECT_DOUBLE_EQ(g.monotone_mu(), 0.001);
    EXPECT_DOUBLE_EQ(mu_after_advance, 0.001);
    EXPECT_EQ(g.last_monotone_iters(), 2); // two "remain monotone" calls (hold + advance).
}

// -----------------------------------------------------------------------------
// (8) BarrierGovernor::update_barrier_monotone -- the forced monotone schedule
//     (M6 W6 T2).
// -----------------------------------------------------------------------------
//
// This is the NON-VIRTUAL base-class member alg_impl calls INSTEAD of the
// configured free-mode oracle while a nested l1 feasibility-restoration phase is
// active (Ipopt's default restoration mu_strategy). It is a different function
// from the monotone mode MonitoredBarrierGovernor runs inside its own
// update_barrier, which sections (6) and (7) above drive -- and it was cold on
// the W6 T0 coverage read, the fifth-largest uncovered region in
// src/ipm/ipm_solver_globalization.cpp.
//
// Driven directly, at a real KKT layout: 2 primals, 2 slacks, 1 equality and 2
// inequality rows, so the objective/dual-gradient tail writes into real
// segments and can be checked by hand.

/// The KKT layout the tail arithmetic below is hand-computed against, with the
/// slacks and inequality multipliers the barrier terms are taken over.
struct MonGovMonotoneDrive {
    InertSolverContext inert_;
    Eigen::VectorXd xsl_;
    Eigen::VectorXd rhs_;
    double barr_obj_ = -12345.0; // a sentinel the call must overwrite
    bool mu_event_ = true;       // ditto: set false on entry by the callee

    MonGovMonotoneDrive() {
        inert_.primal_vars_ = 2;
        inert_.slack_vars_ = 2;
        inert_.equal_cons_ = 1;
        inert_.inequal_cons_ = 2;
        inert_.kkt_dim_ = 7;
        inert_.opts_.termination.complementarity_tol = 1e-6;
        inert_.opts_.common.optimality_tol = 1e-6;
        inert_.opts_.barrier_min = 1e-12;
        inert_.opts_.barrier_max = 100.0;

        xsl_.resize(7);
        //   primals    slacks     eq lmult  iq lmults
        xsl_ << 1.0, 2.0, 0.5, 4.0, 7.0, 0.75, 1.5;
        rhs_ = Eigen::VectorXd::Zero(7);
    }

    /// The barrier objective the tail must write: -mu * sum log(s).
    double expected_barr_obj(double mu) const { return -mu * (std::log(0.5) + std::log(4.0)); }
};

/// The gate's own threshold, from the rule in barrier_governor.h: advance only
/// once the barrier subproblem error has fallen to kBarrierTolFactor * mu.
constexpr double kMonGovGateFactor = kBarrierTolFactor;

// The gate PASSES and the Fiacco-McCormick rule proposes a smaller mu: the
// schedule advances and flags the mu event that resets the acceptance strategy
// for a new barrier subproblem.
TEST(MonGovMonotoneSchedule, AdvancesAndFlagsTheEventWhenTheSubproblemIsSolved) {
    MonGovMonotoneDrive d;
    SolverContext ctx = d.inert_.ctx();
    MonitoredBarrierGovernor g;

    const double mu_in = 0.1;
    // barrier_subproblem_error == 0.5 <= 10 * 0.1 == 1.0, so the gate passes.
    const IpmIterate current = MonGovUniform(0.5);
    ASSERT_LE(MonitoredBarrierGovernor::barrier_subproblem_error(current),
              kMonGovGateFactor * mu_in);

    const double mu =
        g.update_barrier_monotone(mu_in, d.xsl_, d.rhs_, ctx, d.barr_obj_, current, d.mu_event_);

    // The advance is the shared Fiacco-McCormick step, not a private rule:
    // min(0.2*0.1, 0.1^1.5) = 0.02, above the 1e-6/11 floor.
    EXPECT_DOUBLE_EQ(mu, 0.02);
    EXPECT_DOUBLE_EQ(
        mu, MonitoredBarrierGovernor::fiacco_mccormick_mu(mu_in, 1e-6, 1e-6, 1e-12, 100.0));
    EXPECT_LT(mu, mu_in);
    EXPECT_TRUE(d.mu_event_);

    // The tail runs at the RESULTING mu, not the incoming one.
    EXPECT_DOUBLE_EQ(d.barr_obj_, d.expected_barr_obj(mu));
    EXPECT_DOUBLE_EQ(d.rhs_(2), 0.75 - mu / 0.5);
    EXPECT_DOUBLE_EQ(d.rhs_(3), 1.5 - mu / 4.0);
    // Nothing outside the dual-gradient segment is touched.
    EXPECT_DOUBLE_EQ(d.rhs_(0), 0.0);
    EXPECT_DOUBLE_EQ(d.rhs_(1), 0.0);
    EXPECT_DOUBLE_EQ(d.rhs_(4), 0.0);
}

// The gate BLOCKS: the restoration subproblem is not solved to
// kBarrierTolFactor * mu yet, so mu is anchored where it was and no mu event is
// raised -- but the barrier objective / dual-gradient tail still runs, at the
// unchanged mu.
TEST(MonGovMonotoneSchedule, HoldsMuWhileTheSubproblemIsUnsolved) {
    MonGovMonotoneDrive d;
    SolverContext ctx = d.inert_.ctx();
    MonitoredBarrierGovernor g;

    const double mu_in = 0.1;
    const IpmIterate current = MonGovUniform(2.0); // 2.0 > 10 * 0.1
    ASSERT_GT(MonitoredBarrierGovernor::barrier_subproblem_error(current),
              kMonGovGateFactor * mu_in);

    const double mu =
        g.update_barrier_monotone(mu_in, d.xsl_, d.rhs_, ctx, d.barr_obj_, current, d.mu_event_);

    EXPECT_DOUBLE_EQ(mu, mu_in);
    EXPECT_FALSE(d.mu_event_);
    EXPECT_DOUBLE_EQ(d.barr_obj_, d.expected_barr_obj(mu_in));
    EXPECT_DOUBLE_EQ(d.rhs_(2), 0.75 - mu_in / 0.5);
    EXPECT_DOUBLE_EQ(d.rhs_(3), 1.5 - mu_in / 4.0);
}

// The gate passes but the rule proposes NOTHING SMALLER -- mu is already at the
// tolerance floor -- so the "never decrease unconditionally" guard holds mu and
// raises no event. This is the branch between the two above.
TEST(MonGovMonotoneSchedule, AFlooredMuIsHeldRatherThanReAdvanced) {
    MonGovMonotoneDrive d;
    SolverContext ctx = d.inert_.ctx();
    MonitoredBarrierGovernor g;

    // The floor: min(bar_tol, kkt_tol) / (kBarrierTolFactor + 1).
    const double floor_mu = 1e-6 / (kBarrierTolFactor + 1.0);
    ASSERT_DOUBLE_EQ(
        MonitoredBarrierGovernor::fiacco_mccormick_mu(floor_mu, 1e-6, 1e-6, 1e-12, 100.0),
        floor_mu);

    const IpmIterate current = MonGovUniform(1e-30); // the gate passes
    const double mu =
        g.update_barrier_monotone(floor_mu, d.xsl_, d.rhs_, ctx, d.barr_obj_, current, d.mu_event_);

    EXPECT_DOUBLE_EQ(mu, floor_mu);
    EXPECT_FALSE(d.mu_event_);
    EXPECT_DOUBLE_EQ(d.barr_obj_, d.expected_barr_obj(floor_mu));
}

// "Non-virtual and shared by every governor" (barrier_governor.h): the classic
// free-mode governor, which has no monotone mode of its own, runs the SAME
// schedule through the same member -- which is what makes the in-phase
// behaviour independent of the configured free-mode oracle.
TEST(MonGovMonotoneSchedule, EveryGovernorRunsTheSameSharedSchedule) {
    MonGovMonotoneDrive monitored_drive;
    MonGovMonotoneDrive classic_drive;
    SolverContext monitored_ctx = monitored_drive.inert_.ctx();
    SolverContext classic_ctx = classic_drive.inert_.ctx();

    MonitoredBarrierGovernor monitored;
    hven::detail::ClassicAdaptiveGovernor classic;
    const IpmIterate current = MonGovUniform(0.5);

    const double mu_monitored = monitored.update_barrier_monotone(
        0.1, monitored_drive.xsl_, monitored_drive.rhs_, monitored_ctx, monitored_drive.barr_obj_,
        current, monitored_drive.mu_event_);
    const double mu_classic =
        classic.update_barrier_monotone(0.1, classic_drive.xsl_, classic_drive.rhs_, classic_ctx,
                                        classic_drive.barr_obj_, current, classic_drive.mu_event_);

    EXPECT_DOUBLE_EQ(mu_monitored, mu_classic);
    EXPECT_EQ(monitored_drive.mu_event_, classic_drive.mu_event_);
    EXPECT_DOUBLE_EQ(monitored_drive.barr_obj_, classic_drive.barr_obj_);
    EXPECT_TRUE(monitored_drive.rhs_.isApprox(classic_drive.rhs_));
}

// ---------------------------------------------------------------------------
// MonotoneBarrierGovernor (experimental `ipm.monotone_barrier`): WB06's monotone schedule from
// the first iteration. Constants: kBarrierTolFactor 10, kappa_mu 0.2, theta_mu 1.5; floor
// min(bar_tol, kkt_tol) / 11.
// ---------------------------------------------------------------------------

using hven::detail::MonotoneBarrierGovernor;

double MonoBarSchedule(const IpmIterate &it, double mincomp, double mu, bool no_decrease, bool tiny,
                       bool &event, bool &floor) {
    return MonotoneBarrierGovernor::schedule(
        it, mincomp, 1.0, 1.0, mu, /*bar_tol=*/1e-8, /*kkt_tol=*/1e-8,
        /*min_mu=*/1e-12, /*max_mu=*/100.0, no_decrease, tiny, event, floor);
}

// WB06 (5): the complementarity part is centred at mu, max(maxcomp - mu, mu - mincomp).
TEST(MonoBarError, ComplementarityIsCentredAtMu) {
    // Every product equal to mu: no complementarity error (the uncentred max would read mu).
    EXPECT_EQ(
        MonotoneBarrierGovernor::barrier_error(MonGovIterate(0, 0, 0, 0.1), 0.1, 0.1, 1.0, 1.0),
        0.0);
    // Products in [0, 0.1] at mu = 0.05: 0.05 either side.
    EXPECT_DOUBLE_EQ(
        MonotoneBarrierGovernor::barrier_error(MonGovIterate(0, 0, 0, 0.1), 0.0, 0.05, 1.0, 1.0),
        0.05);
    // The other parts enter as they are.
    EXPECT_EQ(
        MonotoneBarrierGovernor::barrier_error(MonGovIterate(3, 2, 1, 0.1), 0.1, 0.1, 1.0, 1.0),
        3.0);
}

// WB06 (5): stationarity divided by s_d, complementarity by s_c; s_d, s_c from the multipliers'
// 1-norm averages, floored at s_max = 100 (then 1).
TEST(MonoBarError, StationarityAndComplementarityAreScaled) {
    double s_d = 0, s_c = 0;
    MonotoneBarrierGovernor::error_scaling(/*y_l1=*/50.0, 1, /*z_l1=*/10.0, 1, s_d, s_c);
    EXPECT_EQ(s_d, 1.0);
    EXPECT_EQ(s_c, 1.0);
    // ||(y, z)||_1 / (m + n) = (1000 + 3000) / 4 = 1000 -> s_d 10; ||z||_1 / n = 3000 / 2 -> 15.
    MonotoneBarrierGovernor::error_scaling(1000.0, 2, 3000.0, 2, s_d, s_c);
    EXPECT_EQ(s_d, 10.0);
    EXPECT_EQ(s_c, 15.0);
    EXPECT_EQ(
        MonotoneBarrierGovernor::barrier_error(MonGovIterate(30, 2, 1, 0.1), 0.1, 0.1, 10.0, 15.0),
        3.0);
    EXPECT_DOUBLE_EQ(
        MonotoneBarrierGovernor::barrier_error(MonGovIterate(0, 0, 0, 3.1), 0.1, 0.1, 10.0, 15.0),
        0.2);
    MonotoneBarrierGovernor::error_scaling(0, 0, 0, 0, s_d, s_c);
    EXPECT_EQ(s_d, 1.0);
    EXPECT_EQ(s_c, 1.0);
}

// A-3: mu is held while E_mu > 10 mu.
TEST(MonoBarSchedule, HoldsMuUntilTheBarrierProblemIsSolved) {
    bool event = true, floor = true;
    // Stationarity 1.01 > 10 * 0.1.
    EXPECT_EQ(MonoBarSchedule(MonGovIterate(1.01, 0, 0, 0.1), 0.1, 0.1, false, false, event, floor),
              0.1);
    EXPECT_FALSE(event);
    EXPECT_FALSE(floor);
}

// A-3.3 / Ipopt's fast monotone decrease: products all 0.1, mu 0.1. E = 0 <= 1 -> 0.02
// (min(0.02, 0.0316)); E = 0.08 <= 0.2 -> 0.02^1.5 = 0.0028284; E = 0.0971716 > 0.028284: stop.
TEST(MonoBarSchedule, DecreasesAgainWhileTheTestHoldsAtTheNewMu) {
    bool event = false, floor = true;
    const double mu =
        MonoBarSchedule(MonGovIterate(0, 0, 0, 0.1), 0.1, 0.1, false, false, event, floor);
    EXPECT_DOUBLE_EQ(mu, std::pow(0.02, 1.5));
    EXPECT_TRUE(event);
    EXPECT_FALSE(floor);
}

// At the floor min(tol) / 11 the loop ends (no decrease possible) without a tiny-step floor flag.
TEST(MonoBarSchedule, StopsAtTheFloor) {
    bool event = false, floor = true;
    const double fl = 1e-8 / 11.0;
    EXPECT_EQ(MonoBarSchedule(MonGovIterate(0, 0, 0, 0.0), 0.0, fl, false, false, event, floor),
              fl);
    EXPECT_FALSE(event);
    EXPECT_FALSE(floor);
    // From above, a converged point lands exactly on the floor.
    EXPECT_EQ(MonoBarSchedule(MonGovIterate(0, 0, 0, 0.0), 0.0, 1e-3, false, false, event, floor),
              fl);
    EXPECT_TRUE(event);
}

// The nested phase's first iteration (Ipopt first_iter_resto_): no decrease even when the test
// holds, and no tiny-step forcing.
TEST(MonoBarSchedule, NoDecreaseAtTheNestedPhasesFirstIteration) {
    bool event = true, floor = true;
    EXPECT_EQ(MonoBarSchedule(MonGovIterate(0, 0, 0, 0.1), 0.1, 0.1, true, true, event, floor),
              0.1);
    EXPECT_FALSE(event);
    EXPECT_FALSE(floor);
}

// The wiring of the two no-decrease rules into MonotoneBarrierGovernor::update_barrier (the
// schedule's own no_decrease argument is pinned above). At an iterate where the barrier test holds
// (error 0 <= 10 mu) the governor decreases mu = 0.1 (A-3.3, repeatedly), except while the solver
// reports an open watchdog window (ctx.in_watchdog_: the window's barrier problem is kept) and at
// the first update inside a nested phase (Ipopt MonotoneMuUpdate first_iter_resto_: the elastic
// pairs were just centred at the entry mu-bar). Neither rule had a failing test.
double MonoBarUpdate(MonotoneBarrierGovernor &g, SolverContext &ctx, MonGovMonotoneDrive &d,
                     bool &event) {
    Eigen::VectorXd dxsl = Eigen::VectorXd::Zero(7), temp = Eigen::VectorXd::Zero(7);
    MonGovUnusedMechanism mech;
    return g.update_barrier(hven::IpmBarrierMode::kLoqo, 0.1, 0.1, 0.1, d.xsl_, d.rhs_, dxsl, temp,
                            mech, ctx, d.barr_obj_, MonGovIterate(0, 0, 0, 0.1), event);
}

TEST(MonoBarWiring, NoDecreaseWhileAWatchdogWindowIsOpen) {
    for (const bool window : {true, false}) {
        SCOPED_TRACE(window ? "window open" : "no window");
        MonGovMonotoneDrive d;
        SolverContext ctx = d.inert_.ctx();
        ctx.in_watchdog_ = window;
        MonotoneBarrierGovernor g;
        bool event = !window;
        const double mu = MonoBarUpdate(g, ctx, d, event);
        if (window)
            EXPECT_DOUBLE_EQ(mu, 0.1);
        else
            EXPECT_LT(mu, 0.1);
        EXPECT_EQ(event, !window);
    }
}

TEST(MonoBarWiring, NoDecreaseAtTheFirstUpdateOfANestedPhaseOnly) {
    MonGovMonotoneDrive d;
    hven::detail::NestedL1Restoration resto;
    resto.enter_nested(hven::detail::ProgressMeasures{}, d.xsl_.head(2), Eigen::VectorXd::Zero(1),
                       Eigen::VectorXd::Zero(2), 0.1);
    ASSERT_TRUE(resto.is_active() && resto.is_nested());
    d.inert_.restoration_ = &resto;
    SolverContext ctx = d.inert_.ctx();
    MonotoneBarrierGovernor g;
    bool event = true;
    EXPECT_DOUBLE_EQ(MonoBarUpdate(g, ctx, d, event), 0.1);
    EXPECT_FALSE(event);
    EXPECT_LT(MonoBarUpdate(g, ctx, d, event), 0.1);
    EXPECT_TRUE(event);
    // Outside a phase the first update decreases.
    MonGovMonotoneDrive d2;
    SolverContext ctx2 = d2.inert_.ctx();
    MonotoneBarrierGovernor g2;
    EXPECT_LT(MonoBarUpdate(g2, ctx2, d2, event), 0.1);
}

// WB06 (5)-(6) on the restoration problem as a whole: inside a nested phase the elastic pairs'
// bound multipliers z_n, z_p are multipliers of the phase's problem (31), so they enter s_d and s_c
// with their count (two per row). Entered at mu 0.1 with zero residuals every pair has
// z_n = z_p = rho = 1e3 (z_n + z_p = 2 rho): over the drive's 1 equality and 2 inequality rows
// s_d = ((7 + 2.25) + (2.25 + 6000)) / (3 + 2 + 6) / 100 = 5.465 and s_c = 6002.25 / 8 / 100 =
// 7.503. Stationarity 3 then passes the test 3 / 5.465 <= 10 mu = 1 and mu decreases; without
// the elastic multipliers (s_d = 1) 3 > 1 holds it. The first update in the phase never
// decreases (Ipopt first_iter_resto_), so the second one is read.
TEST(MonoBarWiring, TheNestedPhasesElasticMultipliersScaleItsBarrierError) {
    MonGovMonotoneDrive d;
    hven::detail::NestedL1Restoration resto;
    resto.enter_nested(hven::detail::ProgressMeasures{}, d.xsl_.head(2), Eigen::VectorXd::Zero(1),
                       Eigen::VectorXd::Zero(2), 0.1);
    double l1 = 0.0;
    int count = 0;
    resto.nested_multiplier_l1(l1, count);
    EXPECT_EQ(count, 6);
    EXPECT_NEAR(l1, 6000.0, 1e-9);
    d.inert_.restoration_ = &resto;
    SolverContext ctx = d.inert_.ctx();
    MonotoneBarrierGovernor g;
    Eigen::VectorXd dxsl = Eigen::VectorXd::Zero(7), temp = Eigen::VectorXd::Zero(7);
    MonGovUnusedMechanism mech;
    bool event = false;
    const IpmIterate stationarity3 = MonGovIterate(3.0, 0, 0, 0.1);
    EXPECT_DOUBLE_EQ(g.update_barrier(hven::IpmBarrierMode::kLoqo, 0.1, 0.1, 0.1, d.xsl_, d.rhs_,
                                      dxsl, temp, mech, ctx, d.barr_obj_, stationarity3, event),
                     0.1);
    EXPECT_FALSE(event);
    const double mu = g.update_barrier(hven::IpmBarrierMode::kLoqo, 0.1, 0.1, 0.1, d.xsl_, d.rhs_,
                                       dxsl, temp, mech, ctx, d.barr_obj_, stationarity3, event);
    EXPECT_LT(mu, 0.1);
    EXPECT_TRUE(event);
    // Outside a phase the same iterate holds mu (s_d = 1 over the original multipliers).
    MonGovMonotoneDrive d2;
    SolverContext ctx2 = d2.inert_.ctx();
    MonotoneBarrierGovernor g2;
    EXPECT_DOUBLE_EQ(g2.update_barrier(hven::IpmBarrierMode::kLoqo, 0.1, 0.1, 0.1, d2.xsl_, d2.rhs_,
                                       dxsl, temp, mech, ctx2, d2.barr_obj_, stationarity3, event),
                     0.1);
    EXPECT_FALSE(event);
}

// W&B 2006 Sec. 3.9: the tiny-step flag forces one decrease although the test fails; at the floor
// it reports the floor (TINY_STEP_DETECTED).
TEST(MonoBarSchedule, TheTinyStepFlagForcesOneDecreaseAndFlagsTheFloor) {
    bool event = false, floor = true;
    EXPECT_DOUBLE_EQ(
        MonoBarSchedule(MonGovIterate(5, 0, 0, 0.1), 0.1, 0.1, false, true, event, floor), 0.02);
    EXPECT_TRUE(event);
    EXPECT_FALSE(floor);
    const double fl = 1e-8 / 11.0;
    EXPECT_EQ(MonoBarSchedule(MonGovIterate(5, 0, 0, 0.1), 0.1, fl, false, true, event, floor), fl);
    EXPECT_FALSE(event);
    EXPECT_TRUE(floor);
}

} // namespace

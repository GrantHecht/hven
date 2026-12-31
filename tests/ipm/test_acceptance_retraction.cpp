// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

///////////////////////////////////////////////////////////////////////////////
// AcceptanceStrategy::retract_last_acceptance() (M8 B5 riders, R1).
//
// The interior-point engine's non-finite step rollback rejects a step AFTER the
// strategy accepted it. Whatever that accept registered must be given back, or
// the restored iterate is judged against state its own rejected successor
// wrote -- for the funnel, a width tightened for a step that was never kept,
// which can leave the current iterate outside its own funnel.
//
// Pinned per strategy: the retraction restores exactly the pre-accept state;
// it is armed only by an accept and disarmed by the next acceptance test, a
// reset() and a phase switch; and a disarmed retraction is a no-op.
///////////////////////////////////////////////////////////////////////////////

#include <algorithm>
#include <limits>
#include <memory>
#include <string>

#include <Eigen/Core>
#include <gtest/gtest.h>

#include <hven/detail/ipm/globalization/filter_acceptance.h>
#include <hven/detail/ipm/globalization/funnel_acceptance.h>
#include <hven/detail/ipm/globalization/modern_merit.h>
#include <hven/detail/model/nlp_adapter.h>
#include <hven/detail/model/problem_access.h>
#include <hven/ipm/ipm_solver.h>
#include <hven/model/nlp.h>

#include "ipm/support/progress_measures_test_utils.h"

namespace {

using hven::IpmMeritPenaltyRule;
using hven::detail::FilterAcceptance;
using hven::detail::FunnelAcceptance;
using hven::detail::ModernMeritAcceptance;
using HvenTest::pm;

// An H-type test (m_f = 0: the switching condition never holds).
bool RetractHType(hven::detail::AcceptanceStrategy &a, double theta_current, double theta_trial) {
    return a.is_iterate_acceptable(pm(theta_current), pm(theta_trial), pm(0.0), 1.0, 1.0);
}

TEST(AcceptanceRetraction, FunnelRetractRestoresTheWidthAnHTypeAcceptTightened) {
    FunnelAcceptance a;
    ASSERT_FALSE(RetractHType(a, 4.0, 10.0)); // primes tau = 6.0, rejects
    ASSERT_DOUBLE_EQ(a.funnel_width(), 6.0);
    ASSERT_TRUE(RetractHType(a, 4.0, 2.0));
    ASSERT_LT(a.funnel_width(), 6.0) << "the accept tightened the width";
    a.retract_last_acceptance();
    EXPECT_DOUBLE_EQ(a.funnel_width(), 6.0);
    // The current iterate (theta 4.0) is inside its own funnel again.
    EXPECT_LE(4.0, a.funnel_width());
    // Spent: a second retraction is a no-op.
    a.retract_last_acceptance();
    EXPECT_DOUBLE_EQ(a.funnel_width(), 6.0);
}

TEST(AcceptanceRetraction, FunnelRetractIsDisarmedByTheNextTestAndByReset) {
    FunnelAcceptance a;
    ASSERT_FALSE(RetractHType(a, 4.0, 10.0)); // tau = 6.0
    ASSERT_TRUE(RetractHType(a, 4.0, 2.0));
    const double after_accept = a.funnel_width();
    // A rejected test after the accept: the accept is no longer the last thing
    // the strategy saw, so there is nothing to retract.
    ASSERT_FALSE(RetractHType(a, 2.0, 100.0));
    a.retract_last_acceptance();
    EXPECT_DOUBLE_EQ(a.funnel_width(), after_accept);

    ASSERT_TRUE(RetractHType(a, 2.0, 1.0));
    a.reset();
    a.retract_last_acceptance();
    EXPECT_EQ(a.funnel_width(), std::numeric_limits<double>::infinity())
        << "reset() disarms: the retraction must not write a pre-reset width back";
}

TEST(AcceptanceRetraction, FunnelRetractIsDisarmedByAPhaseSwitch) {
    FunnelAcceptance a;
    ASSERT_FALSE(RetractHType(a, 4.0, 10.0)); // tau = 6.0
    a.notify_switch_to_feasibility(pm(4.0));
    ASSERT_FALSE(RetractHType(a, 4.0, 10.0)); // the feasibility width, tau = 6.0
    ASSERT_TRUE(RetractHType(a, 4.0, 2.0));
    a.notify_switch_to_optimality(pm(2.0));
    const double restored = a.funnel_width();
    a.retract_last_acceptance();
    EXPECT_DOUBLE_EQ(a.funnel_width(), restored)
        << "a feasibility-phase accept must not be retracted into the optimality width";
}

TEST(AcceptanceRetraction, FilterRetractRemovesTheEntryAnHTypeAcceptAugmented) {
    FilterAcceptance a;
    ASSERT_TRUE(RetractHType(a, 2.0, 1.0));
    ASSERT_EQ(a.filter_size(), 1u) << "an H-type accept augments with the current pair";
    a.retract_last_acceptance();
    EXPECT_EQ(a.filter_size(), 0u);
    a.retract_last_acceptance();
    EXPECT_EQ(a.filter_size(), 0u);

    // Kept entries survive a retraction of a LATER accept.
    ASSERT_TRUE(RetractHType(a, 2.0, 1.0));
    ASSERT_TRUE(RetractHType(a, 1.0, 0.5));
    ASSERT_EQ(a.filter_size(), 2u);
    const auto first = a.filter_entry(0);
    a.retract_last_acceptance();
    ASSERT_EQ(a.filter_size(), 1u);
    EXPECT_EQ(a.filter_entry(0), first);
}

TEST(AcceptanceRetraction, FilterRetractIsDisarmedByTheNextTest) {
    FilterAcceptance a;
    ASSERT_TRUE(RetractHType(a, 2.0, 1.0));
    ASSERT_FALSE(RetractHType(a, 2.0, 1.0e6)) << "above theta_max: a ceiling rejection";
    a.retract_last_acceptance();
    EXPECT_EQ(a.filter_size(), 1u);
}

// The engine side: an iteration whose inertia correction is exhausted discards the step the line
// search has just accepted. The accept's registration goes with it.
struct ConcaveOnAHalfPlane final : hven::Nlp {
    // min -50 (x0^2 + x1^2)  s.t.  x0 + x1 >= 1,  -10 <= x <= 10. The reduced Hessian is negative.
    hven::NlpDimensions dimensions() const override { return {2, 1, 2, 2}; }
    void bounds(hven::VecRef xl, hven::VecRef xu, hven::VecRef gl, hven::VecRef gu) const override {
        xl.setConstant(-10.0);
        xu.setConstant(10.0);
        gl << 1.0;
        gu << std::numeric_limits<double>::infinity();
    }
    double eval_f(hven::ConstVecRef x) const override { return -50.0 * x.squaredNorm(); }
    void eval_grad_f(hven::ConstVecRef x, hven::VecRef g) const override { g = -100.0 * x; }
    void eval_g(hven::ConstVecRef x, hven::VecRef g) const override { g << x.sum(); }
    void jacobian_structure(hven::IndexVecRef r, hven::IndexVecRef c) const override {
        r << 0, 0;
        c << 0, 1;
    }
    void hessian_structure(hven::IndexVecRef r, hven::IndexVecRef c) const override {
        r << 0, 1;
        c << 0, 1;
    }
    void eval_jacobian(hven::ConstVecRef, hven::VecRef v) const override { v.setOnes(); }
    void eval_hessian(hven::ConstVecRef, double s, hven::ConstVecRef,
                      hven::VecRef v) const override {
        v.setConstant(-100.0 * s);
    }
    std::string name() const override { return "ConcaveOnAHalfPlane"; }
};

TEST(AcceptanceRetraction, AStepDiscardedForExhaustedInertiaLeavesNoFilterEntry) {
    hven::IpmOptions o;
    o.common.verbosity = hven::Verbosity::kSilent;
    o.common.threads = 1;
    o.phases = {hven::IpmPhase::kOptimize};
    // An empty inertia ladder (Algorithm IC does not read the cap) and nothing to recover with:
    // the first iteration's step is discarded and the phase ends there.
    o.experimental.set("ipm.published_inertia_correction", "false");
    o.advanced.max_inertia_correction_attempts = 0;
    o.advanced.restoration_mode = hven::IpmRestorationMode::kOff;
    const auto program = hven::detail::make_nlp_program(std::make_shared<ConcaveOnAHalfPlane>());
    hven::IpmSolver solver(o);
    const Eigen::VectorXd x0 = Eigen::VectorXd::Constant(2, -0.5);
    const hven::IpmResult r = solver.solve(hven::detail::problem_ref(*program), x0);
    ASSERT_EQ(r.status, hven::SolveStatus::kNumericalError) << r.message;
    ASSERT_EQ(r.x, x0) << "premise: no step was taken";
    ASSERT_GE(r.work.objective_evals, 2) << "premise: the line search evaluated a trial";
    const auto phase = std::find_if(r.phases.begin(), r.phases.end(),
                                    [](const hven::IpmPhaseReport &p) { return p.ran; });
    ASSERT_NE(phase, r.phases.end());
    ASSERT_TRUE(phase->filter_size.has_value());
    EXPECT_EQ(*phase->filter_size, 0) << "the filter holds an entry of a step never taken";
}

TEST(AcceptanceRetraction, MeritRetractRestoresTheSmallestKnownInfeasibility) {
    ModernMeritAcceptance a(IpmMeritPenaltyRule::kSinglePenalty);
    // Armijo on the l1 merit with nu = 1: 2.0 - 1.0 >= eta * pred.
    ASSERT_TRUE(a.is_iterate_acceptable(pm(2.0), pm(1.0), pm(0.0, 0.0), 1.0, 1.0));
    ASSERT_DOUBLE_EQ(a.smallest_known_infeasibility(), 1.0);
    a.retract_last_acceptance();
    EXPECT_EQ(a.smallest_known_infeasibility(), std::numeric_limits<double>::infinity());

    ASSERT_TRUE(a.is_iterate_acceptable(pm(2.0), pm(1.0), pm(0.0, 0.0), 1.0, 1.0));
    a.reset();
    a.retract_last_acceptance();
    EXPECT_EQ(a.smallest_known_infeasibility(), std::numeric_limits<double>::infinity());
    ASSERT_TRUE(a.is_iterate_acceptable(pm(2.0), pm(1.0), pm(0.0, 0.0), 1.0, 1.0));
    ASSERT_FALSE(a.is_iterate_acceptable(pm(1.0), pm(5.0), pm(0.0, 0.0), 1.0, 1.0));
    a.retract_last_acceptance();
    EXPECT_DOUBLE_EQ(a.smallest_known_infeasibility(), 1.0)
        << "disarmed by the rejected test after the accept";
}

} // namespace

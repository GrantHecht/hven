// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// v0.2.1 (globalization soundness): the experimental key `ipm.line_search_alpha_min` -- the
// interior-point line search never commits a step its acceptance test did not accept, outside the
// published exceptions (Waechter & Biegler 2006: the tiny step of Sec. 3.9, the watchdog's relaxed
// step of Sec. 3.2, the soft feasibility pre-stage of Sec. 3.3.2).
//
//   - The ladder itself (BacktrackingLineSearch on a real program, a scripted acceptance test):
//     off, the v0.2.0 two-trial ladder that returns the untested third rung; on, the ladder runs
//     to the strategy's minimum step, max_line_search_backtracks is not read, the trials are
//     bounded at 100 whatever the divisor, and a tiny step is taken untested once it evaluates.
//   - The strategies' minimum steps (the filter's W&B 2006 Eq. (23), the funnel's constant) and
//     the round-off relaxation of (18)/(20) (W&B 2006 Sec. 3.10).
//   - The monitored governor's tiny-step flag (Ipopt's AdaptiveMuUpdate).
//   - The recovery links: extended backtracking is inert under the key.
//   - End to end, filter AND funnel: the HS cells the v0.2.0 path commits untested steps on; small
//     programs whose reported derivatives and values disagree, so a ladder fails for certain, and
//     the defined outcomes follow (kStalled; kAcceptable; restoration; the soft pre-stage; a stall
//     inside restoration); a non-finite rollback below the old floor; a solve that round-off alone
//     would stall; a second-order correction under the key.
//   - Off is v0.2.0: the key false reproduces the v0.2.0 trajectory (pinned from the v0.2.0 build).

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <memory>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include <Eigen/Core>
#include <fmt/format.h>
#include <gtest/gtest.h>

#include <hven/detail/ipm/eval_error_log.h>
#include <hven/detail/ipm/globalization/acceptance_mode.h>
#include <hven/detail/ipm/globalization/backtracking_line_search.h>
#include <hven/detail/ipm/globalization/filter_acceptance.h>
#include <hven/detail/ipm/globalization/funnel_acceptance.h>
#include <hven/detail/ipm/globalization/modern_merit.h>
#include <hven/detail/ipm/globalization/noop_recovery.h>
#include <hven/detail/ipm/globalization/recovery_chain.h>
#include <hven/detail/ipm/globalization/switching_acceptance.h>
#include <hven/detail/ipm/globalization/watchdog.h>
#include <hven/detail/ipm/monitored_governor.h>
#include <hven/detail/model/nlp_adapter.h>
#include <hven/detail/model/problem_access.h>
#include <hven/ipm/ipm_solver.h>
#include <hven/model/nlp.h>
#include <hven/trace/trace.h>

#include "ipm/support/solver_test_utils.h"
#include "model/support/hs_problems.h"
#include "support/ipm_v020_search.h"

namespace {

using hven::Index;
using hven::IpmAcceptanceMode;
using hven::IpmIterate;
using hven::IpmOptions;
using hven::IpmResult;
using hven::SolveStatus;
using hven::SpMatRM;
using hven::StopReason;
using hven::detail::AcceptanceStrategy;
using hven::detail::BacktrackingLineSearch;
using hven::detail::FilterAcceptance;
using hven::detail::FunnelAcceptance;
using hven::detail::kFilterAlphaMinFrac;
using hven::detail::kFilterGammaPhi;
using hven::detail::kFilterGammaTheta;
using hven::detail::kLineSearchAlphaMinFloor;
using hven::detail::kLineSearchMaxTrials;
using hven::detail::kRecoveryDepthUnresolved;
using hven::detail::kRecoveryDepthWatchdog;
using hven::detail::kSwitchingDelta;
using hven::detail::kSwitchingSPhi;
using hven::detail::kSwitchingSTheta;
using hven::detail::kThetaMinFact;
using hven::detail::LineSearchLadderReport;
using hven::detail::NonLinearProgram;
using hven::detail::ProgressMeasures;
using hven::detail::RecoveryChain;
using hven::detail::SolverContext;
using HvenTest::InertSolverContext;

constexpr const char *kKey = "ipm.line_search_alpha_min";

///////////////////////////////////////////////////////////////////////////////
// The ladder on a real program with a scripted acceptance test.
///////////////////////////////////////////////////////////////////////////////

// min 1/2 |x|^2 s.t. x0 + x1 = 1: an equality-only program, so the trial evaluation runs without a
// slack block. Its values are irrelevant to the scripted verdicts; it is here because the ladder
// evaluates every trial it tests.
struct LadderProblem final : hven::Nlp {
    hven::NlpDimensions dimensions() const override { return {2, 1, 2, 2}; }
    void bounds(hven::VecRef xl, hven::VecRef xu, hven::VecRef gl, hven::VecRef gu) const override {
        const double inf = std::numeric_limits<double>::infinity();
        xl.setConstant(-inf);
        xu.setConstant(inf);
        gl << 1.0;
        gu << 1.0;
    }
    double eval_f(hven::ConstVecRef x) const override { return 0.5 * x.squaredNorm(); }
    void eval_grad_f(hven::ConstVecRef x, hven::VecRef g) const override { g = x; }
    void eval_g(hven::ConstVecRef x, hven::VecRef g) const override { g << x[0] + x[1]; }
    void jacobian_structure(hven::IndexVecRef r, hven::IndexVecRef c) const override {
        r << 0, 0;
        c << 0, 1;
    }
    void eval_jacobian(hven::ConstVecRef, hven::VecRef v) const override { v << 1.0, 1.0; }
    void hessian_structure(hven::IndexVecRef r, hven::IndexVecRef c) const override {
        r << 0, 1;
        c << 0, 1;
    }
    void eval_hessian(hven::ConstVecRef, double obj_factor, hven::ConstVecRef,
                      hven::VecRef v) const override {
        v << obj_factor, obj_factor;
    }
    std::string name() const override { return "LadderProblem"; }
};

// A generic-path test that accepts a trial exactly when its step is at most accept_at_or_below_
// (never, when that is 0), records every step it is asked about, and reports a fixed minimum
// step.
class ScriptedAcceptance final : public AcceptanceStrategy {
  public:
    ScriptedAcceptance(double accept_at_or_below, double alpha_min)
        : accept_at_or_below_(accept_at_or_below), alpha_min_(alpha_min) {}

    bool drives_classic_path() const override { return false; }
    bool is_iterate_acceptable(const ProgressMeasures &current, const ProgressMeasures &,
                               const ProgressMeasures &pred, double, double step_length) override {
        tested_.push_back(step_length);
        currents_.push_back(current);
        preds_.push_back(pred);
        return step_length <= accept_at_or_below_;
    }
    bool is_infeasibility_sufficiently_reduced(const ProgressMeasures &,
                                               const ProgressMeasures &) const override {
        return false;
    }
    void reset() override {}
    double minimum_step_length(const ProgressMeasures &, double slope) const override {
        ++alpha_min_reads_;
        slopes_.push_back(slope);
        return alpha_min_;
    }

    std::vector<double> tested_;
    std::vector<ProgressMeasures> currents_, preds_;
    mutable int alpha_min_reads_ = 0;
    mutable std::vector<double> slopes_;

  private:
    double accept_at_or_below_;
    double alpha_min_;
};

// Everything one ladder needs, owned so the SolverContext's references stay valid.
struct LadderDrive {
    std::shared_ptr<NonLinearProgram> program_ =
        hven::detail::make_nlp_program(std::make_shared<LadderProblem>());
    SpMatRM pattern_;
    InertSolverContext inert_;
    hven::detail::EvalErrorLog errors_;
    LineSearchLadderReport report_;
    Eigen::VectorXd xsl_, dxsl_, xsl2_, rhs_, rhs2_;
    IpmIterate citer_;
    std::vector<IpmIterate> iters_;

    bool single_trial_ = false;
    // a_max, the fraction-to-boundary factor compute_step would have scaled dxsl_ by.
    double primal_fraction_ = 1.0;
    double prim_obj_ = 0.0;
    // A second-order correction's reference: its original direction's alpha_{k,0} and slope.
    double soc_step_ = 0.0;
    double soc_slope_ = 0.0;

    explicit LadderDrive(bool alpha_min_ladder, Index max_backtracks = 2)
        : alpha_min_ladder_(alpha_min_ladder) {
        pattern_.resize(program_->kkt_dim_, program_->kkt_dim_);
        program_->analyze_sparsity(pattern_);
        inert_.nlp_ = program_.get();
        inert_.primal_vars_ = program_->primal_vars_;
        inert_.slack_vars_ = program_->slack_vars_;
        inert_.equal_cons_ = program_->equal_cons_;
        inert_.inequal_cons_ = program_->inequal_cons_;
        inert_.kkt_dim_ = program_->kkt_dim_;
        inert_.eval_errors_ = &errors_;
        inert_.opts_.advanced.max_line_search_backtracks = max_backtracks;
        const int n = program_->kkt_dim_;
        xsl_ = Eigen::VectorXd::Constant(n, 0.5);
        dxsl_ = Eigen::VectorXd::Constant(n, -0.1);
        xsl2_ = Eigen::VectorXd::Zero(n);
        rhs_ = Eigen::VectorXd::Constant(n, 0.2);
        rhs2_ = Eigen::VectorXd::Zero(n);
    }

    double run(AcceptanceStrategy &acceptance) {
        SolverContext ctx = inert_.ctx();
        ctx.alpha_min_ladder_ = alpha_min_ladder_;
        ctx.single_trial_ = single_trial_;
        ctx.ladder_report_ = &report_;
        ctx.ladder_primal_fraction_ = primal_fraction_;
        ctx.soc_reference_step_ = soc_step_;
        ctx.soc_reference_slope_ = soc_slope_;
        BacktrackingLineSearch ls;
        return ls.run_acceptance_backtrack(hven::IpmLineSearchMode::kAugmentedLagrangian, 1.0, 1e-3,
                                           prim_obj_, 0.0, xsl_, dxsl_, xsl2_, rhs_, rhs2_,
                                           acceptance, citer_, iters_, ctx);
    }

  private:
    bool alpha_min_ladder_;
};

// Off: the v0.2.0 ladder -- two trials (1 and 1/2), both rejected, and the value handed back is
// the third rung, 1/4, which no test saw. This is the step the v0.2.0 solver commits.
TEST(LineSearchAlphaMin, OffTheLadderStopsAfterTwoTrialsAndReturnsTheUntestedRung) {
    LadderDrive d(/*alpha_min_ladder=*/false);
    ScriptedAcceptance acceptance(/*accept_at_or_below=*/0.125, /*alpha_min=*/1e-3);
    const double alpha = d.run(acceptance);
    EXPECT_EQ(acceptance.tested_, (std::vector<double>{1.0, 0.5}));
    EXPECT_FALSE(d.citer_.accepted);
    EXPECT_EQ(alpha, 0.25) << "the returned step was never tested";
    EXPECT_EQ(d.report_.rungs_tested, 2);
    EXPECT_FALSE(d.report_.alpha_min_exit);
    EXPECT_EQ(acceptance.alpha_min_reads_, 0) << "off never asks for a minimum step";
}

// On: trials 1 and 1/2 (and 1/4) are rejected and the ladder goes on to the accepted 1/8 -- the
// case the v0.2.0 ladder answers with the untested 1/4.
TEST(LineSearchAlphaMin, OnALaterRungIsTestedAndAccepted) {
    LadderDrive d(/*alpha_min_ladder=*/true);
    ScriptedAcceptance acceptance(/*accept_at_or_below=*/0.125, /*alpha_min=*/1e-3);
    const double alpha = d.run(acceptance);
    EXPECT_EQ(acceptance.tested_, (std::vector<double>{1.0, 0.5, 0.25, 0.125}));
    EXPECT_TRUE(d.citer_.accepted);
    EXPECT_EQ(alpha, 0.125) << "the accepted step is the one the test accepted";
    EXPECT_EQ(d.citer_.ls_iters, 3);
    EXPECT_EQ(d.report_.rungs_tested, 4);
    EXPECT_FALSE(d.report_.alpha_min_exit);
    EXPECT_EQ(acceptance.alpha_min_reads_, 1) << "read once, after the first trial";
}

// On, every trial rejected: the ladder tests every rung down to alpha_min = 1e-3 (2^-9 = 1.95e-3
// is the last; 2^-10 = 9.8e-4 is below) and ends there, unaccepted.
TEST(LineSearchAlphaMin, OnEveryRungRejectedEndsAtAlphaMin) {
    LadderDrive d(/*alpha_min_ladder=*/true);
    ScriptedAcceptance acceptance(/*accept_at_or_below=*/0.0, /*alpha_min=*/1e-3);
    (void)d.run(acceptance);
    ASSERT_EQ(acceptance.tested_.size(), 10U);
    EXPECT_EQ(acceptance.tested_.back(), std::ldexp(1.0, -9));
    EXPECT_FALSE(d.citer_.accepted);
    EXPECT_EQ(d.report_.rungs_tested, 10);
    EXPECT_TRUE(d.report_.alpha_min_exit);
    EXPECT_EQ(d.report_.alpha_min, 1e-3);
    EXPECT_EQ(d.citer_.first_rejection_iter, 0);
}

// On, a second-order correction's test (single_trial_, W&B 2006 A-5.6 to A-5.8): the corrected
// point is tested once, at alpha = 1 on its fraction-to-boundary scaled direction, and nothing
// else -- accepted or not, no ladder runs and no minimum step is asked for.
TEST(LineSearchAlphaMin, ASecondOrderCorrectionTrialIsTestedOnce) {
    for (const double accept_at_or_below : {0.0, 1.0}) {
        SCOPED_TRACE(accept_at_or_below);
        LadderDrive d(/*alpha_min_ladder=*/true);
        d.single_trial_ = true;
        ScriptedAcceptance acceptance(accept_at_or_below, /*alpha_min=*/1e-3);
        const double alpha = d.run(acceptance);
        EXPECT_EQ(acceptance.tested_, (std::vector<double>{1.0}));
        EXPECT_EQ(d.citer_.accepted, accept_at_or_below == 1.0);
        if (d.citer_.accepted)
            EXPECT_EQ(alpha, 1.0);
        EXPECT_EQ(d.report_.rungs_tested, 1);
        EXPECT_FALSE(d.report_.alpha_min_exit);
        EXPECT_EQ(acceptance.alpha_min_reads_, 0);
    }
}

// On, an alpha_min above 1/2: the first trial is still tested (it always is), then the ladder ends.
TEST(LineSearchAlphaMin, OnTheFirstTrialIsAlwaysTested) {
    LadderDrive d(/*alpha_min_ladder=*/true);
    ScriptedAcceptance acceptance(/*accept_at_or_below=*/0.0, /*alpha_min=*/0.75);
    (void)d.run(acceptance);
    EXPECT_EQ(acceptance.tested_, (std::vector<double>{1.0}));
    EXPECT_TRUE(d.report_.alpha_min_exit);
}

// On, max_line_search_backtracks is not read (a fixed trial count is not part of the published
// ladder): a cap of 1, 0 or 3 still runs the ladder to the accepted 1/8.
TEST(LineSearchAlphaMin, OnTheBacktrackCapIsNotRead) {
    for (const Index cap : {Index{0}, Index{1}, Index{3}}) {
        SCOPED_TRACE(cap);
        LadderDrive d(/*alpha_min_ladder=*/true, /*max_backtracks=*/cap);
        ScriptedAcceptance acceptance(/*accept_at_or_below=*/0.125, /*alpha_min=*/1e-3);
        const double alpha = d.run(acceptance);
        EXPECT_EQ(acceptance.tested_, (std::vector<double>{1.0, 0.5, 0.25, 0.125}));
        EXPECT_TRUE(d.citer_.accepted);
        EXPECT_EQ(alpha, 0.125);
    }
}

// On, the trials are bounded at kLineSearchMaxTrials whatever the divisor: at 1.001 the minimum
// step alone would allow about 27,600 trials.
TEST(LineSearchAlphaMin, OnTheLadderIsBoundedAtOneHundredTrials) {
    LadderDrive d(/*alpha_min_ladder=*/true);
    d.inert_.opts_.advanced.backtrack_divisor = 1.001;
    ScriptedAcceptance acceptance(/*accept_at_or_below=*/0.0, /*alpha_min=*/1e-12);
    (void)d.run(acceptance);
    EXPECT_EQ(acceptance.tested_.size(), static_cast<std::size_t>(kLineSearchMaxTrials));
    EXPECT_EQ(d.report_.rungs_tested, kLineSearchMaxTrials);
    EXPECT_TRUE(d.report_.trial_bound_exit);
    EXPECT_FALSE(d.report_.alpha_min_exit);
    EXPECT_FALSE(d.citer_.accepted);
    // At the default divisor 2 the minimum step ends the ladder first (40 trials).
    LadderDrive two(/*alpha_min_ladder=*/true);
    ScriptedAcceptance all(/*accept_at_or_below=*/0.0, /*alpha_min=*/1e-12);
    (void)two.run(all);
    EXPECT_EQ(all.tested_.size(), 40U);
    EXPECT_TRUE(two.report_.alpha_min_exit);
}

// On, a direction the fraction-to-boundary rule scaled by a_max = 0.1: the ladder's trials are
// the absolute steps a_max * 2^-l along the unscaled Newton direction (the units of W&B 2006
// Eq. (19) and of Ipopt's alpha_primal), the minimum step is computed on the unscaled slope
// (dirderiv / a_max = -0.04 / 0.1) and compared with the absolute step: 0.1 * 2^-6 = 1.6e-3 is the
// last trial at or above alpha_min = 1e-3. In rungs, the ladder would test ten trials (down to
// 2^-9) and hand the strategy the rung.
TEST(LineSearchAlphaMin, OnTheLadderTestsAbsoluteStepsAgainstTheMinimumStep) {
    LadderDrive d(/*alpha_min_ladder=*/true);
    d.primal_fraction_ = 0.1;
    ScriptedAcceptance acceptance(/*accept_at_or_below=*/0.0, /*alpha_min=*/1e-3);
    (void)d.run(acceptance);
    ASSERT_EQ(acceptance.tested_.size(), 7U);
    for (std::size_t l = 0; l < acceptance.tested_.size(); ++l)
        EXPECT_EQ(acceptance.tested_[l], 0.1 * std::ldexp(1.0, -static_cast<int>(l)));
    ASSERT_EQ(acceptance.slopes_.size(), 1U);
    EXPECT_DOUBLE_EQ(acceptance.slopes_[0], -0.4);
    EXPECT_TRUE(d.report_.alpha_min_exit);
    EXPECT_EQ(d.report_.primal_fraction, 0.1);
    EXPECT_EQ(d.report_.rungs_tested, 7);
}

// On, a fraction-to-boundary step a_max = 1e-4 below the minimum step 1e-3: the first trial (the
// absolute step a_max) is still tested, as Ipopt's `n_steps == 0` trial is, and the ladder ends.
TEST(LineSearchAlphaMin, OnTheFirstTrialIsTestedWhenTheFractionToBoundaryStepIsBelowAlphaMin) {
    LadderDrive d(/*alpha_min_ladder=*/true);
    d.primal_fraction_ = 1e-4;
    ScriptedAcceptance acceptance(/*accept_at_or_below=*/0.0, /*alpha_min=*/1e-3);
    (void)d.run(acceptance);
    EXPECT_EQ(acceptance.tested_, (std::vector<double>{1e-4}));
    EXPECT_EQ(d.report_.rungs_tested, 1);
    EXPECT_TRUE(d.report_.alpha_min_exit);
}

// The merit predictions on the absolute step (modern merit reads both; the filter and funnel
// read neither). Under the key, with a_max = 0.1, trial l is the absolute step 0.1 * 2^-l along
// the unscaled Newton direction: the linearized violation falls by that step times theta
// (m_theta), as the objective model falls by it times the unscaled slope (m_f), so their ratio --
// the merit penalty's tau -- is the unscaled one, whatever a_max. In rung units m_theta was
// 2^-l * theta, ten times too large here. Off, every prediction is the v0.2.0 rung one.
TEST(LineSearchAlphaMin, TheMeritPredictionsAreOfTheAbsoluteStep) {
    for (const bool key : {true, false}) {
        SCOPED_TRACE(key ? "key on" : "key off");
        std::vector<double> ratios;
        for (const double a_max : {1.0, 0.1}) {
            SCOPED_TRACE(a_max);
            LadderDrive d(/*alpha_min_ladder=*/key);
            d.primal_fraction_ = a_max;
            ScriptedAcceptance acceptance(/*accept_at_or_below=*/0.0, /*alpha_min=*/1e-3);
            (void)d.run(acceptance);
            ASSERT_GE(acceptance.tested_.size(), 2U);
            for (std::size_t l = 0; l < acceptance.tested_.size(); ++l) {
                const double rung = std::ldexp(1.0, -static_cast<int>(l));
                const double step = key ? a_max * rung : rung;
                ASSERT_GT(acceptance.currents_[l].infeasibility, 0.0);
                EXPECT_DOUBLE_EQ(acceptance.preds_[l].infeasibility,
                                 step * acceptance.currents_[l].infeasibility);
            }
            ratios.push_back(acceptance.preds_[0].objective / acceptance.preds_[0].infeasibility);
        }
        // dxsl_ is the same scaled direction in both drives; the unscaled one is dxsl_ / a_max.
        if (key)
            EXPECT_DOUBLE_EQ(ratios[1], ratios[0] / 0.1);
        else
            EXPECT_DOUBLE_EQ(ratios[1], ratios[0]);
    }
}

// The switching condition (19) on the absolute step. a_max = 0.01, the scaled direction's slope
// -1/300 (dirderiv = 0.2 * (dx0 + dx1)), theta = 1e-4 = theta_min: in absolute units
// 0.01 * (1/3)^2.3 = 8.0e-4 > theta^1.1 = 4.0e-5 holds and the trial is an f-type step (Armijo
// holds: phi falls from 0.25 to 0.2417), accepted with no filter augmentation; in rungs
// 1 * (1/300)^2.3 = 2.0e-6 fails, the step is h-type and the filter is augmented.
TEST(LineSearchAlphaMin, OnTheSwitchingConditionReadsTheAbsoluteStep) {
    for (const bool key : {true, false}) {
        SCOPED_TRACE(key ? "key on" : "key off");
        LadderDrive d(/*alpha_min_ladder=*/key);
        d.primal_fraction_ = 0.01;
        d.prim_obj_ = 0.25;
        const double h = 1.0 / 120.0; // 0.2 * (-2h) = -1/300
        d.dxsl_.head(2).setConstant(-h);
        d.rhs_.tail(1).setConstant(1e-4);
        FilterAcceptance filter;
        (void)d.run(filter);
        EXPECT_TRUE(d.citer_.accepted);
        EXPECT_EQ(d.report_.rungs_tested, 1);
        EXPECT_EQ(filter.filter_size(), key ? 0U : 1U)
            << (key ? "f-type: no augmentation" : "the v0.2.0 rung units: h-type");
    }
}

// A corrected point is tested with its ORIGINAL direction's first trial step alpha_{k,0} and slope
// (W&B 2006 Sec. 2.4 after Eq. (28); Ipopt TrySecondOrderCorrection): here alpha_{k,0} = 0.5 and
// grad phi^T d_k = -10, so the switching condition holds (0.5 * 10^2.3 > theta^1.1) and the Armijo
// test asks phi to fall by 1e-8 * 0.5 * 10 = 5e-8; it falls by 1e-9 and the point is rejected.
// The corrected direction's own slope (-0.4e-3 / 0.01 = -0.04 at its own a_max 0.01) fails the
// switching condition, and the same point passes the h-type test (phi falls by more than
// gamma_phi * theta = 1e-12): the verdict the corrected slope would give.
TEST(LineSearchAlphaMin, ASecondOrderCorrectionIsTestedWithTheOriginalDirectionsSlope) {
    for (const bool reference : {true, false}) {
        SCOPED_TRACE(reference ? "original direction's alpha_{k,0} and slope" : "its own");
        LadderDrive d(/*alpha_min_ladder=*/true);
        d.single_trial_ = true;
        d.primal_fraction_ = 0.01;
        const double h = 1e-3;
        d.dxsl_.head(2).setConstant(-h);
        d.rhs_.tail(1).setConstant(1e-4);
        d.prim_obj_ = (0.5 - h) * (0.5 - h) + 1e-9;
        if (reference) {
            d.soc_step_ = 0.5;
            d.soc_slope_ = -10.0;
        }
        FilterAcceptance filter;
        (void)d.run(filter);
        EXPECT_EQ(d.report_.rungs_tested, 1);
        EXPECT_EQ(d.citer_.accepted, !reference);
        EXPECT_EQ(d.report_.primal_fraction, reference ? 0.5 : 0.01);
        EXPECT_DOUBLE_EQ(d.report_.slope, reference ? -10.0 : -0.04);
    }
}

// The tiny step (W&B 2006 Sec. 3.9), flagged by the solver for the main ladder: the first trial's
// point is evaluated, the acceptance test is not consulted, and the full step is taken. Without
// the flag the same test rejects every trial.
TEST(LineSearchAlphaMin, ATinyStepIsTakenWithoutTheAcceptanceTest) {
    LadderDrive d(/*alpha_min_ladder=*/true);
    ScriptedAcceptance acceptance(/*accept_at_or_below=*/0.0, /*alpha_min=*/1e-3);
    SolverContext ctx = d.inert_.ctx();
    ctx.alpha_min_ladder_ = true;
    ctx.ladder_report_ = &d.report_;
    ctx.tiny_step_ = true;
    BacktrackingLineSearch ls;
    const double alpha = ls.run_acceptance_backtrack(
        hven::IpmLineSearchMode::kAugmentedLagrangian, 1.0, 1e-3, 0.0, 0.0, d.xsl_, d.dxsl_,
        d.xsl2_, d.rhs_, d.rhs2_, acceptance, d.citer_, d.iters_, ctx);
    EXPECT_EQ(alpha, 1.0);
    EXPECT_TRUE(d.citer_.accepted);
    EXPECT_TRUE(acceptance.tested_.empty()) << "the acceptance test is not consulted";
    EXPECT_TRUE(d.report_.tiny_step);
    EXPECT_EQ(d.report_.rungs_tested, 1) << "its point was evaluated";
}

///////////////////////////////////////////////////////////////////////////////
// The strategies' minimum steps.
///////////////////////////////////////////////////////////////////////////////

ProgressMeasures at_theta(double theta) { return ProgressMeasures{theta, 0.0, 0.0}; }

// The filter's minimum step is W&B 2006 Eq. (23) with gamma_alpha 0.05, on the switching test's
// own slope and theta_min (theta_min = 1e-4 max(1, theta_0) before the phase's first test).
TEST(LineSearchAlphaMin, TheFilterMinimumStepIsWaechterBieglerEq23) {
    const FilterAcceptance f;
    // Not a descent step: gamma_alpha * gamma_theta.
    EXPECT_DOUBLE_EQ(f.minimum_step_length(at_theta(1.0), 0.0),
                     kFilterAlphaMinFrac * kFilterGammaTheta);
    EXPECT_DOUBLE_EQ(f.minimum_step_length(at_theta(1.0), 3.0),
                     kFilterAlphaMinFrac * kFilterGammaTheta);
    // Descent, theta > theta_min (theta_min = 1e-4 here): the gamma_phi term binds,
    // gamma_alpha * gamma_phi * theta / (-g) = 0.05 * 1e-8 * 1e-2 / 1e-4 = 5e-8.
    EXPECT_DOUBLE_EQ(f.minimum_step_length(at_theta(1e-2), -1e-4),
                     kFilterAlphaMinFrac * kFilterGammaPhi * 1e-2 / 1e-4);
    // Descent, theta <= theta_min: the switching term joins the minimum (with gamma_phi = 1e-8
    // it binds only where the result is below the floor, which then holds).
    for (const double g : {2.0, 1e6}) {
        const double theta_near = 1e-6;
        ASSERT_LE(theta_near, kThetaMinFact);
        const double raw = kFilterAlphaMinFrac *
                           std::min({kFilterGammaTheta, kFilterGammaPhi * theta_near / g,
                                     kSwitchingDelta * std::pow(theta_near, kSwitchingSTheta) /
                                         std::pow(g, kSwitchingSPhi)});
        EXPECT_DOUBLE_EQ(f.minimum_step_length(at_theta(theta_near), -g),
                         std::max(raw, kLineSearchAlphaMinFloor))
            << g;
    }
    // Feasible with descent: (23) is 0; the floor holds.
    EXPECT_EQ(f.minimum_step_length(at_theta(0.0), -1.0), kLineSearchAlphaMinFloor);
}

// The funnel's (KLV states no rule) and the merit test's (none published) are the floor.
TEST(LineSearchAlphaMin, TheFunnelAndMeritMinimumStepIsTheConstantFloor) {
    const FunnelAcceptance funnel;
    EXPECT_EQ(funnel.minimum_step_length(at_theta(1.0), -1.0), kLineSearchAlphaMinFloor);
    EXPECT_EQ(funnel.minimum_step_length(at_theta(0.0), 2.0), kLineSearchAlphaMinFloor);
    const hven::detail::ModernMeritAcceptance merit(hven::IpmMeritPenaltyRule::kSinglePenalty);
    EXPECT_EQ(merit.minimum_step_length(at_theta(1.0), -1.0), kLineSearchAlphaMinFloor);
    EXPECT_EQ(kLineSearchAlphaMinFloor, 1e-12);
}

// The round-off relaxation (W&B 2006 Sec. 3.10: "(20) is replaced in the code by
// phi(x_{k,l}) - phi(x_k) - 10 eps_mach |phi(x_k)| <= eta_phi alpha grad phi^T d"): a trial a few
// ulps above the current barrier objective with a vanishing predicted decrease fails the plain
// Armijo test and passes the relaxed one, for the filter and the funnel alike (they share (20));
// the filter's (18) is relaxed the same way.
TEST(LineSearchAlphaMin, TheRoundOffRelaxationAdmitsAFewUlpsAboveTheCurrentValue) {
    const double phi = 1.0e6;
    const double above = phi + 3.0 * (std::nextafter(phi, 2.0 * phi) - phi);
    // Feasible, descent: the switching condition holds, so (20) decides.
    const ProgressMeasures current{0.0, phi, 0.0};
    const ProgressMeasures trial{0.0, above, 0.0};
    const ProgressMeasures pred{0.0, 1e-20, 0.0};
    FilterAcceptance plain_filter, relaxed_filter;
    relaxed_filter.set_roundoff_relaxation(true);
    FunnelAcceptance plain_funnel, relaxed_funnel;
    relaxed_funnel.set_roundoff_relaxation(true);
    EXPECT_FALSE(plain_filter.is_iterate_acceptable(current, trial, pred, 1.0, 1.0));
    EXPECT_TRUE(relaxed_filter.is_iterate_acceptable(current, trial, pred, 1.0, 1.0));
    EXPECT_FALSE(plain_funnel.is_iterate_acceptable(current, trial, pred, 1.0, 1.0));
    EXPECT_TRUE(relaxed_funnel.is_iterate_acceptable(current, trial, pred, 1.0, 1.0));
    // 20 ulps is beyond 10 eps |phi|: rejected either way.
    const double distant = phi + 20.0 * (std::nextafter(phi, 2.0 * phi) - phi);
    FilterAcceptance relaxed_far;
    relaxed_far.set_roundoff_relaxation(true);
    EXPECT_FALSE(relaxed_far.is_iterate_acceptable(current, ProgressMeasures{0.0, distant, 0.0},
                                                   pred, 1.0, 1.0));
    // (18b) at an infeasible point where switching fails (an ascent step): the margin
    // -gamma_phi theta = -1e-9 is below an ulp of phi, so only the relaxed test (10 eps |phi| =
    // 2.2e-9) can pass a trial with the same phi and the same theta.
    const ProgressMeasures cur_h{0.1, phi, 0.0};
    const ProgressMeasures same{0.1, phi, 0.0};
    const ProgressMeasures ascent{0.0, -1.0, 0.0};
    FilterAcceptance plain_h, relaxed_h;
    relaxed_h.set_roundoff_relaxation(true);
    EXPECT_FALSE(plain_h.is_iterate_acceptable(cur_h, same, ascent, 1.0, 1.0));
    EXPECT_TRUE(relaxed_h.is_iterate_acceptable(cur_h, same, ascent, 1.0, 1.0));
}

// The monitored governor's tiny-step flag (formulation item (7); Ipopt AdaptiveMuUpdate): in
// monotone mode the advance is forced although the barrier subproblem is far from solved, and
// at the floor the flag reports it; in free mode the flag hands off to the monotone mode.
TEST(LineSearchAlphaMin, TheTinyStepFlagForcesTheMonotoneDecrease) {
    auto at = [](double e) {
        IpmIterate it;
        it.kkt_inf = e;
        it.econ_inf = e;
        it.icon_inf = e;
        it.barr_inf = e;
        return it;
    };
    hven::detail::MonitoredBarrierGovernor plain, flagged;
    // Fill both reference windows with a decreasing error: free mode throughout.
    for (int k = 0; k < hven::detail::kAdaptiveMuKktErrorRedIters; ++k) {
        (void)plain.decide(at(std::ldexp(1e-3, -k)), 0.1, 0.1, 1e-8, 1e-8, 1e-11, 1e5);
        (void)flagged.decide(at(std::ldexp(1e-3, -k)), 0.1, 0.1, 1e-8, 1e-8, 1e-11, 1e5);
    }
    // Sufficient progress: the plain governor stays free; the flag hands off to monotone.
    const IpmIterate better = at(1e-5);
    auto d = plain.decide(better, 0.1, 0.1, 1e-8, 1e-8, 1e-11, 1e5);
    EXPECT_FALSE(d.monotone);
    flagged.set_tiny_step_flag();
    d = flagged.decide(better, 0.1, 0.1, 1e-8, 1e-8, 1e-11, 1e5);
    EXPECT_TRUE(d.monotone);
    EXPECT_TRUE(d.mu_event);
    const double mu0 = d.mu;
    // Monotone, unflagged, sub-problem error 1 > 10 mu: mu is held.
    const IpmIterate far_off = at(1.0);
    d = flagged.decide(far_off, mu0, 0.1, 1e-8, 1e-8, 1e-11, 1e5);
    ASSERT_TRUE(d.monotone);
    EXPECT_EQ(d.mu, mu0);
    EXPECT_FALSE(d.mu_event);
    // Flagged: the advance is forced.
    flagged.set_tiny_step_flag();
    d = flagged.decide(far_off, mu0, 0.1, 1e-8, 1e-8, 1e-11, 1e5);
    ASSERT_TRUE(d.monotone);
    EXPECT_LT(d.mu, mu0);
    EXPECT_TRUE(d.mu_event);
    EXPECT_FALSE(flagged.tiny_step_floor());
    // Down to the floor: a flagged advance that cannot lower mu reports it.
    for (int k = 0; k < 40 && !flagged.tiny_step_floor(); ++k) {
        flagged.set_tiny_step_flag();
        d = flagged.decide(far_off, d.mu, 0.1, 1e-8, 1e-8, 1e-11, 1e5);
    }
    EXPECT_TRUE(flagged.tiny_step_floor());
}

///////////////////////////////////////////////////////////////////////////////
// The recovery links under the key.
///////////////////////////////////////////////////////////////////////////////

// Extended backtracking would continue the ladder below alpha_min: under the key it declines
// without testing anything.
TEST(LineSearchAlphaMin, ExtendedBacktrackingIsInertUnderTheKey) {
    LadderDrive d(/*alpha_min_ladder=*/true);
    d.inert_.opts_.advanced.max_extended_backtracks = 3;
    ScriptedAcceptance acceptance(/*accept_at_or_below=*/1.0, /*alpha_min=*/1e-3);
    SolverContext ctx = d.inert_.ctx();
    ctx.alpha_min_ladder_ = true;
    BacktrackingLineSearch ls;
    hven::detail::ExtendedBacktrackRecovery ext;
    double alpha = 0.25, alphap = 1.0, alphad = 1.0;
    Index soc_steps = 0, watchdog_activations = 0;
    int depth = kRecoveryDepthUnresolved;
    const RecoveryChain::Action action = ext.on_step_rejected(
        d.citer_, d.iters_, ctx, acceptance, ls, hven::IpmLineSearchMode::kAugmentedLagrangian, 1.0,
        1e-3, 0.0, 0.0, d.xsl_, d.dxsl_, d.xsl2_, d.rhs_, d.rhs2_, alpha, alphap, alphad, soc_steps,
        depth, watchdog_activations);
    EXPECT_EQ(action, RecoveryChain::Action::kAcceptAsIs);
    EXPECT_TRUE(acceptance.tested_.empty()) << "nothing tested below alpha_min";
    EXPECT_EQ(alpha, 0.25);
    // Off, the same link does test (the v0.2.0 extension).
    ctx.alpha_min_ladder_ = false;
    (void)ext.on_step_rejected(d.citer_, d.iters_, ctx, acceptance, ls,
                               hven::IpmLineSearchMode::kAugmentedLagrangian, 1.0, 1e-3, 0.0, 0.0,
                               d.xsl_, d.dxsl_, d.xsl2_, d.rhs_, d.rhs2_, alpha, alphap, alphad,
                               soc_steps, depth, watchdog_activations);
    EXPECT_FALSE(acceptance.tested_.empty());
}

// The watchdog LINK under the key: it reads nothing of the key, so this pins only that a ladder
// the key ran to alpha_min still arms it and its relaxed accept still resolves the rejection
// (accepted, watchdog depth). What the solver then commits -- the first, evaluated trial,
// alpha = 1 -- is alg_impl's and is not reached by this test (see the hand-off note in the
// end-to-end section: no in-repo program reaches ten consecutive unresolved rejections under
// the key).
TEST(LineSearchAlphaMin, TheWatchdogLinkStillArmsAfterAlphaMinLadders) {
    LadderDrive d(/*alpha_min_ladder=*/true);
    SolverContext ctx = d.inert_.ctx();
    ctx.alpha_min_ladder_ = true;
    ScriptedAcceptance acceptance(/*accept_at_or_below=*/0.0, /*alpha_min=*/1e-3);
    BacktrackingLineSearch ls;
    hven::detail::WatchdogRecovery watchdog(std::make_unique<hven::detail::NoopRecovery>());
    double alpha = 0.0, alphap = 1.0, alphad = 1.0;
    Index soc_steps = 0, watchdog_activations = 0;
    RecoveryChain::Action action = RecoveryChain::Action::kAcceptAsIs;
    int depth = kRecoveryDepthUnresolved;
    for (int k = 0; k < hven::detail::kWatchdogShortenedIterTrigger; ++k) {
        depth = kRecoveryDepthUnresolved;
        d.citer_.accepted = false;
        action = watchdog.on_step_rejected(
            d.citer_, d.iters_, ctx, acceptance, ls, hven::IpmLineSearchMode::kAugmentedLagrangian,
            1.0, 1e-3, 0.0, 0.0, d.xsl_, d.dxsl_, d.xsl2_, d.rhs_, d.rhs2_, alpha, alphap, alphad,
            soc_steps, depth, watchdog_activations);
    }
    EXPECT_EQ(action, RecoveryChain::Action::kAcceptAsIs);
    EXPECT_EQ(depth, kRecoveryDepthWatchdog);
    EXPECT_TRUE(d.citer_.accepted);
    EXPECT_EQ(watchdog_activations, 1);
}

///////////////////////////////////////////////////////////////////////////////
// End to end.
///////////////////////////////////////////////////////////////////////////////

Index exp_counter(const IpmResult &r, const char *name) {
    return r.counters.diagnostics.experimental.get(name);
}

IpmResult solve_hs(int number, IpmOptions o) {
    o.common.verbosity = hven::Verbosity::kSilent;
    o.common.threads = 1;
    const hven::test_support::HsProblem p = hven::test_support::make_hs(number);
    hven::IpmSolver solver(o);
    return solver.solve(hven::detail::problem_ref(*p.model), p.model->start_point());
}

// The key on or off on the v0.2.0 search (since 0.2.1 the key is on by default together with
// restoration, second-order corrections and the monotone barrier; these cases isolate the key).
IpmOptions with_mode(IpmAcceptanceMode mode, bool key) {
    IpmOptions o = hven::test_support::ipm_v020_search();
    o.advanced.acceptance_mode = mode;
    if (key)
        o.experimental.set(kKey, "true");
    return o;
}

struct EndToEndCase {
    IpmAcceptanceMode mode;
    int hs;
};

// The v0.2.0 path commits untested steps on these cells (ipm-probe battery 2026-12-12, reproduced
// on this platform); under the key there are none, every ladder finds an accepted trial, and the
// solve still ends kOptimal at the cited optimum.
TEST(LineSearchAlphaMin, OffCommitsUntestedStepsOnTheProbeCellsAndOnCommitsNone) {
    for (const EndToEndCase c :
         {EndToEndCase{IpmAcceptanceMode::kFilter, 1}, EndToEndCase{IpmAcceptanceMode::kFilter, 38},
          EndToEndCase{IpmAcceptanceMode::kFunnel, 1},
          EndToEndCase{IpmAcceptanceMode::kFunnel, 12}}) {
        SCOPED_TRACE(::testing::Message() << "mode " << static_cast<int>(c.mode) << " hs" << c.hs);
        const IpmResult off = solve_hs(c.hs, with_mode(c.mode, false));
        ASSERT_EQ(off.status, SolveStatus::kOptimal);
        EXPECT_GT(exp_counter(off, "ipm.untested_step_commits"), 0) << "non-vacuous";
        EXPECT_EQ(exp_counter(off, "ipm.untested_step_commits"),
                  exp_counter(off, "ipm.line_search_exhausted_ladders"));
        EXPECT_FALSE(
            off.counters.diagnostics.experimental.written("ipm.line_search_failure_exits"));

        const IpmResult on = solve_hs(c.hs, with_mode(c.mode, true));
        EXPECT_EQ(on.status, SolveStatus::kOptimal);
        const double f_star = hven::test_support::make_hs(c.hs).f_star;
        EXPECT_NEAR(on.f, f_star, 1e-6 * std::max(1.0, std::abs(f_star)));
        EXPECT_EQ(exp_counter(on, "ipm.untested_step_commits"), 0);
        EXPECT_EQ(exp_counter(on, "ipm.line_search_exhausted_ladders"), 0);
        EXPECT_TRUE(on.counters.diagnostics.experimental.written("ipm.line_search_failure_exits"));
        EXPECT_EQ(exp_counter(on, "ipm.line_search_failure_exits"), 0);
    }
}

// The counters every solve under the key writes (owned by the key: written, 0 or not).
void expect_key_counters_written(const IpmResult &r) {
    for (const char *name : {"ipm.line_search_alpha_min_exits", "ipm.line_search_failure_exits",
                             "ipm.line_search_tiny_steps", "ipm.line_search_watchdog_steps",
                             "ipm.line_search_soft_steps", "ipm.second_order_corrections_accepted"})
        EXPECT_TRUE(r.counters.diagnostics.experimental.written(name)) << name;
}

IpmResult solve_nlp(const std::shared_ptr<hven::Nlp> &nlp, const Eigen::VectorXd &x0,
                    IpmOptions o) {
    o.common.verbosity = hven::Verbosity::kSilent;
    o.common.threads = 1;
    auto program = hven::detail::make_nlp_program(nlp);
    hven::IpmSolver solver(o);
    return solver.solve(hven::detail::problem_ref(*program), x0);
}

// min 1/2 |x|^2 s.t. x0 + x1 = 1, whose REPORTED derivatives are that program's while its reported
// values may disagree with them: value_sign -1 reports -f, so a Newton step on the derivatives
// raises the reported objective along every trial; jacobian_sign -1 reports -J, so the step raises
// the constraint violation. Either way no trial of a ladder is acceptable, for certain -- the
// stand-in for a ladder that genuinely fails, which the key's outcomes are about.
struct LyingProblem final : hven::Nlp {
    LyingProblem(double value_sign, double jacobian_sign)
        : value_sign_(value_sign), jacobian_sign_(jacobian_sign) {}
    hven::NlpDimensions dimensions() const override { return {2, 1, 2, 2}; }
    void bounds(hven::VecRef xl, hven::VecRef xu, hven::VecRef gl, hven::VecRef gu) const override {
        const double inf = std::numeric_limits<double>::infinity();
        xl.setConstant(-inf);
        xu.setConstant(inf);
        gl << 1.0;
        gu << 1.0;
    }
    double eval_f(hven::ConstVecRef x) const override {
        ++f_evals_;
        return value_sign_ * 0.5 * x.squaredNorm();
    }
    void eval_grad_f(hven::ConstVecRef x, hven::VecRef g) const override { g = x; }
    void eval_g(hven::ConstVecRef x, hven::VecRef g) const override { g << x[0] + x[1]; }
    void jacobian_structure(hven::IndexVecRef r, hven::IndexVecRef c) const override {
        r << 0, 0;
        c << 0, 1;
    }
    void eval_jacobian(hven::ConstVecRef, hven::VecRef v) const override {
        v << jacobian_sign_, jacobian_sign_;
    }
    void hessian_structure(hven::IndexVecRef r, hven::IndexVecRef c) const override {
        r << 0, 1;
        c << 0, 1;
    }
    void eval_hessian(hven::ConstVecRef, double obj_factor, hven::ConstVecRef,
                      hven::VecRef v) const override {
        v << obj_factor, obj_factor;
    }
    std::string name() const override { return "LyingProblem"; }

    mutable Index f_evals_ = 0; ///< Objective evaluations, every caller.

  private:
    double value_sign_;
    double jacobian_sign_;
};

std::shared_ptr<hven::Nlp> value_liar() { return std::make_shared<LyingProblem>(-1.0, 1.0); }
const Eigen::VectorXd kFeasibleStart = (Eigen::VectorXd(2) << 1.0, 0.0).finished();
// theta_0 = 1e-6: below theta_min (switching is tested) and below the ~6.5e-6 above which the
// filter's (18a) would accept a rung between 1e-5 and the switching threshold.
const Eigen::VectorXd kNearlyFeasibleStart = (Eigen::VectorXd(2) << 1.0, 1e-6).finished();

// A failed ladder with nothing to resolve it: no step is taken and the phase stops kStalled, the
// message naming the failure (feasible start: (23) is 0, the floor 1e-12 ends the ladder after 40
// trials). Off, the v0.2.0 path commits the untested rung instead.
TEST(LineSearchAlphaMin, AFailedLadderStopsStalledAndCommitsNothing) {
    for (const IpmAcceptanceMode mode : {IpmAcceptanceMode::kFilter, IpmAcceptanceMode::kFunnel}) {
        SCOPED_TRACE(static_cast<int>(mode));
        const IpmResult on = solve_nlp(value_liar(), kFeasibleStart, with_mode(mode, true));
        EXPECT_EQ(on.status, SolveStatus::kStalled);
        EXPECT_EQ(on.stop_reason, StopReason::kStageStalled);
        EXPECT_NE(on.message.find("the line search found no acceptable trial step"),
                  std::string::npos)
            << on.message;
        EXPECT_NE(on.message.find("40 trial(s) rejected"), std::string::npos) << on.message;
        EXPECT_NE(on.message.find("below the minimum step 1.000e-12"), std::string::npos)
            << on.message;
        EXPECT_EQ(on.iterations, 1);
        EXPECT_EQ(on.x, kFeasibleStart) << "nothing moved";
        EXPECT_EQ(exp_counter(on, "ipm.untested_step_commits"), 0);
        EXPECT_EQ(exp_counter(on, "ipm.line_search_failure_exits"), 1);
        EXPECT_EQ(exp_counter(on, "ipm.line_search_exhausted_ladders"), 1);
        EXPECT_EQ(exp_counter(on, "ipm.line_search_alpha_min_exits"), 1);
        EXPECT_EQ(exp_counter(on, "ipm.line_search_rungs_tested"), 40);
        expect_key_counters_written(on);
        const IpmResult off = solve_nlp(value_liar(), kFeasibleStart, with_mode(mode, false));
        EXPECT_GT(exp_counter(off, "ipm.untested_step_commits"), 0);
    }
}

// The same failure at an iterate inside the acceptable tolerances stops there as kAcceptable
// (Ipopt's "restoration phase called at acceptable point").
TEST(LineSearchAlphaMin, AFailedLadderAtAnAcceptableIterateStopsAcceptable) {
    for (const IpmAcceptanceMode mode : {IpmAcceptanceMode::kFilter, IpmAcceptanceMode::kFunnel}) {
        SCOPED_TRACE(static_cast<int>(mode));
        IpmOptions o = with_mode(mode, true);
        o.termination.acceptable_stationarity_tol = 1e6;
        o.termination.acceptable_equality_tol = 1e6;
        o.termination.acceptable_inequality_tol = 1e6;
        o.termination.acceptable_complementarity_tol = 1e6;
        const IpmResult r = solve_nlp(value_liar(), kFeasibleStart, o);
        EXPECT_EQ(r.status, SolveStatus::kAcceptable);
        EXPECT_EQ(r.x, kFeasibleStart);
        EXPECT_EQ(exp_counter(r, "ipm.line_search_failure_exits"), 1);
        EXPECT_EQ(exp_counter(r, "ipm.untested_step_commits"), 0);
    }
}

// With restoration configured (the proximal switch: no pre-stage), a failed ladder enters it --
// the chain's own answer -- and no untested step is committed anywhere.
TEST(LineSearchAlphaMin, AFailedLadderEntersRestorationWhenConfigured) {
    IpmOptions o = with_mode(IpmAcceptanceMode::kFilter, true);
    o.advanced.restoration_mode = hven::IpmRestorationMode::kProximalSwitch;
    const IpmResult r = solve_nlp(value_liar(), kNearlyFeasibleStart, o);
    EXPECT_GE(r.counters.restoration_entries, 1);
    EXPECT_GE(exp_counter(r, "ipm.line_search_exhausted_ladders"), 1);
    EXPECT_EQ(exp_counter(r, "ipm.line_search_soft_steps"), 0);
    EXPECT_EQ(exp_counter(r, "ipm.untested_step_commits"), 0);
}

// The soft feasibility pre-stage (kL1Nested; W&B 2006 Sec. 3.3.2) under the key: the failed
// ladder's first trial reduces the primal-dual error (the derivatives are consistent, so the
// full Newton step lands on their KKT point) and is taken, counted -- and the pre-stage's start
// augmented the filter with the iterate, as A-9 does (one entry; v0.2.0 augments nothing there).
TEST(LineSearchAlphaMin, TheSoftPreStageAugmentsTheFilterAndIsCounted) {
    IpmOptions o = with_mode(IpmAcceptanceMode::kFilter, true);
    o.advanced.restoration_mode = hven::IpmRestorationMode::kL1Nested;
    const IpmResult r = solve_nlp(value_liar(), kNearlyFeasibleStart, o);
    EXPECT_EQ(r.status, SolveStatus::kOptimal);
    EXPECT_EQ(exp_counter(r, "ipm.line_search_soft_steps"), 1);
    EXPECT_EQ(r.counters.restoration_entries, 0);
    EXPECT_EQ(exp_counter(r, "ipm.untested_step_commits"), 0);
    ASSERT_FALSE(r.phases.empty());
    ASSERT_TRUE(r.phases[0].filter_size.has_value());
    EXPECT_EQ(*r.phases[0].filter_size, 1) << "the pre-stage's A-9 augmentation";
}

// v0.2.1: at a FEASIBLE iterate the near-feasible guard refuses restoration; Ipopt still tries
// its soft restoration step first (FindAcceptableTrialPoint: soft step, then the almost-feasible
// test). Under the key a nested strategy now does the same: the failed ladder's first trial
// reduces the primal-dual error and is taken, and the solve ends optimal without an entry.
// Before: the guard came first, no soft step ran, and the solve stopped kStalled at the start.
TEST(LineSearchAlphaMin, AtAFeasibleIterateTheNestedSoftStepPrecedesTheEntryGuard) {
    for (const IpmAcceptanceMode mode : {IpmAcceptanceMode::kFilter, IpmAcceptanceMode::kFunnel}) {
        SCOPED_TRACE(static_cast<int>(mode));
        IpmOptions o = with_mode(mode, true);
        o.advanced.restoration_mode = hven::IpmRestorationMode::kL1Nested;
        const IpmResult r = solve_nlp(value_liar(), kFeasibleStart, o);
        EXPECT_EQ(r.status, SolveStatus::kOptimal) << r.message;
        EXPECT_GE(exp_counter(r, "ipm.line_search_soft_steps"), 1);
        EXPECT_EQ(r.counters.restoration_entries, 0);
        EXPECT_EQ(exp_counter(r, "ipm.untested_step_commits"), 0);
    }
}

// value_liar whose objective gradient also lies away from the start (x + 10 there): from a feasible
// start every ladder fails (the reported objective rises) and so does the soft step (its trial's
// stationarity reads 10 high, so the primal-dual error rises).
struct SoftStepLiar final : hven::Nlp {
    explicit SoftStepLiar(const Eigen::VectorXd &start) : start_(start) {}
    hven::NlpDimensions dimensions() const override { return {2, 1, 2, 2}; }
    void bounds(hven::VecRef xl, hven::VecRef xu, hven::VecRef gl, hven::VecRef gu) const override {
        const double inf = std::numeric_limits<double>::infinity();
        xl.setConstant(-inf);
        xu.setConstant(inf);
        gl << 1.0;
        gu << 1.0;
    }
    double eval_f(hven::ConstVecRef x) const override { return -0.5 * x.squaredNorm(); }
    void eval_grad_f(hven::ConstVecRef x, hven::VecRef g) const override {
        g = x;
        if (x[0] != start_[0] || x[1] != start_[1])
            g.array() += 10.0;
    }
    void eval_g(hven::ConstVecRef x, hven::VecRef g) const override { g << x[0] + x[1]; }
    void jacobian_structure(hven::IndexVecRef r, hven::IndexVecRef c) const override {
        r << 0, 0;
        c << 0, 1;
    }
    void eval_jacobian(hven::ConstVecRef, hven::VecRef v) const override { v << 1.0, 1.0; }
    void hessian_structure(hven::IndexVecRef r, hven::IndexVecRef c) const override {
        r << 0, 1;
        c << 0, 1;
    }
    void eval_hessian(hven::ConstVecRef, double obj_factor, hven::ConstVecRef,
                      hven::VecRef v) const override {
        v << obj_factor, obj_factor;
    }
    std::string name() const override { return "SoftStepLiar"; }

  private:
    Eigen::VectorXd start_;
};

// Rows h_i = x_i - x_0, i = 1..4, objective 0, started at x = (0, 1, 0, 0, 0): one row violated by
// 1. Away from the start every row REPORTS 0.5 and the objective 100 (true derivatives), so every
// ladder trial raises the l1 violation (1 -> 2) and the objective: the ladder fails. The soft
// step's trial has the primal-dual error 1 -> 0.5 in the max-norm but 1 -> 2 in WB06 R-3's 1-norm.
struct SoftStepNormLiar final : hven::Nlp {
    explicit SoftStepNormLiar(const Eigen::VectorXd &start) : start_(start) {}
    hven::NlpDimensions dimensions() const override { return {5, 4, 8, 0}; }
    void bounds(hven::VecRef xl, hven::VecRef xu, hven::VecRef gl, hven::VecRef gu) const override {
        const double inf = std::numeric_limits<double>::infinity();
        xl.setConstant(-inf);
        xu.setConstant(inf);
        gl.setZero();
        gu.setZero();
    }
    bool at_start(hven::ConstVecRef x) const { return x == start_; }
    double eval_f(hven::ConstVecRef x) const override { return at_start(x) ? 0.0 : 100.0; }
    void eval_grad_f(hven::ConstVecRef, hven::VecRef g) const override { g.setZero(); }
    void eval_g(hven::ConstVecRef x, hven::VecRef g) const override {
        for (int i = 0; i < 4; i++)
            g[i] = at_start(x) ? x[i + 1] - x[0] : 0.5;
    }
    void jacobian_structure(hven::IndexVecRef r, hven::IndexVecRef c) const override {
        for (int i = 0; i < 4; i++) {
            r[2 * i] = i;
            c[2 * i] = 0;
            r[2 * i + 1] = i;
            c[2 * i + 1] = i + 1;
        }
    }
    void eval_jacobian(hven::ConstVecRef, hven::VecRef v) const override {
        for (int i = 0; i < 4; i++) {
            v[2 * i] = -1.0;
            v[2 * i + 1] = 1.0;
        }
    }
    void hessian_structure(hven::IndexVecRef, hven::IndexVecRef) const override {}
    void eval_hessian(hven::ConstVecRef, double, hven::ConstVecRef, hven::VecRef) const override {}
    std::string name() const override { return "SoftStepNormLiar"; }

  private:
    Eigen::VectorXd start_;
};

// WB06 Sec. 3.3.2 R-3 under the key: the soft step is taken only if ||F_mu||_1 falls by kappa_F.
// Here the max-norm falls by half while the 1-norm doubles: the step is refused and restoration is
// entered. Before: the max-norm test took it.
TEST(LineSearchAlphaMin, TheSoftStepTestsTheOneNormOfThePrimalDualEquations) {
    const Eigen::VectorXd start = (Eigen::VectorXd(5) << 0.0, 1.0, 0.0, 0.0, 0.0).finished();
    IpmOptions o = with_mode(IpmAcceptanceMode::kFilter, true);
    o.advanced.restoration_mode = hven::IpmRestorationMode::kL1Nested;
    o.common.max_iterations = 3;
    const IpmResult r = solve_nlp(std::make_shared<SoftStepNormLiar>(start), start, o);
    EXPECT_GE(exp_counter(r, "ipm.line_search_exhausted_ladders"), 1) << "non-vacuous";
    EXPECT_EQ(exp_counter(r, "ipm.line_search_soft_steps"), 0);
    EXPECT_GE(r.counters.restoration_entries, 1);
}

// v0.2.1: a failed soft step at a feasible iterate meets the refused entry (the near-feasible
// guard): Ipopt's order then stops (STEP_COMPUTATION_FAILED; here kStalled) -- never a restoration
// entry at a feasible point.
TEST(LineSearchAlphaMin, AFailedSoftStepAtAFeasibleIterateStopsStalledWithoutAnEntry) {
    IpmOptions o = with_mode(IpmAcceptanceMode::kFilter, true);
    o.advanced.restoration_mode = hven::IpmRestorationMode::kL1Nested;
    const IpmResult r =
        solve_nlp(std::make_shared<SoftStepLiar>(kFeasibleStart), kFeasibleStart, o);
    EXPECT_EQ(r.status, SolveStatus::kStalled) << r.message;
    EXPECT_EQ(r.counters.restoration_entries, 0);
    EXPECT_NE(r.message.find("soft restoration step did not reduce"), std::string::npos)
        << r.message;
    EXPECT_EQ(r.x, kFeasibleStart);
}

// min 1/2 (x - a)^2 s.t. x <= 0, whose objective REPORTS -f (as value_liar): from x0 = -mu0,
// a = x0 + 1, the start is the barrier problem's solution at mu0 = barrier_initial for the unit
// multiplier start (s = mu0, lambda = 1, x - a + lambda = 0), so the monotone schedule decreases
// mu at the first iteration, and every trial of the ladder (theta stays 0, the reported phi
// rises) fails.
struct CentredLiar final : hven::Nlp {
    explicit CentredLiar(double mu0) : x0_(-mu0), a_(-mu0 + 1.0) {}
    hven::NlpDimensions dimensions() const override { return {1, 1, 1, 1}; }
    void bounds(hven::VecRef xl, hven::VecRef xu, hven::VecRef gl, hven::VecRef gu) const override {
        const double inf = std::numeric_limits<double>::infinity();
        xl << -inf;
        xu << inf;
        gl << -inf;
        gu << 0.0;
    }
    double eval_f(hven::ConstVecRef x) const override { return -0.5 * (x[0] - a_) * (x[0] - a_); }
    void eval_grad_f(hven::ConstVecRef x, hven::VecRef g) const override { g << x[0] - a_; }
    void eval_g(hven::ConstVecRef x, hven::VecRef g) const override { g << x[0]; }
    void jacobian_structure(hven::IndexVecRef r, hven::IndexVecRef c) const override {
        r << 0;
        c << 0;
    }
    void eval_jacobian(hven::ConstVecRef, hven::VecRef v) const override { v << 1.0; }
    void hessian_structure(hven::IndexVecRef r, hven::IndexVecRef c) const override {
        r << 0;
        c << 0;
    }
    void eval_hessian(hven::ConstVecRef, double obj_factor, hven::ConstVecRef,
                      hven::VecRef v) const override {
        v << obj_factor;
    }
    std::string name() const override { return "CentredLiar"; }
    Eigen::VectorXd start() const { return Eigen::VectorXd::Constant(1, x0_); }

  private:
    double x0_;
    double a_;
};

// WB06 Sec. 3.3.2 R-3 measures F_mu at the barrier problem the regular step was computed for:
// in an iteration whose barrier update (A-3) moved mu, the updated mu. Here the ladder of the
// first iteration fails after the update has moved mu off mu0; the start is that iteration's
// mu0 solution, so ||F_mu0|| = 0 there and nothing can reduce it, while the step reduces
// ||F_mu1||. Before: both errors were taken at mu0, the soft step was refused, and the solve
// stopped kStalled at the start.
TEST(LineSearchAlphaMin, TheSoftStepIsMeasuredAtTheBarrierParameterOfItsStep) {
    IpmOptions o; // the 0.2.1 default: the key, the monotone schedule, nested restoration
    o.common.max_iterations = 5;
    const auto nlp = std::make_shared<CentredLiar>(o.barrier_initial);
    const IpmResult r = solve_nlp(nlp, nlp->start(), o);
    EXPECT_NE(r.status, SolveStatus::kStalled) << r.message;
    ASSERT_GE(r.history.size(), 2u) << r.message;
    ASSERT_TRUE(r.history[0].ipm && r.history[1].ipm);
    EXPECT_LT(r.history[1].ipm->mu, r.history[0].ipm->mu)
        << "non-vacuous: the first iteration's barrier update moved mu";
    EXPECT_GE(exp_counter(r, "ipm.line_search_exhausted_ladders"), 1) << "non-vacuous";
    EXPECT_GE(exp_counter(r, "ipm.line_search_soft_steps"), 1);
    EXPECT_NE(r.history[1].f, r.history[0].f) << "the soft step moved x";
    EXPECT_EQ(r.counters.restoration_entries, 0);
}

// The same in a free barrier mode (the monitored governor, which starts free): the errors are
// the original problem's KKT error, mu = 0 (Nocedal, Waechter & Waltz 2009 Sec. 5; Ipopt
// TrySoftRestoStep), which the step reduces too. Before: taken at the parameter before the
// oracle's update, under which the start's error is 0, and the solve stopped kStalled.
TEST(LineSearchAlphaMin, InAFreeBarrierModeTheSoftStepIsMeasuredAtMuZero) {
    IpmOptions o;
    o.experimental.set("ipm.monotone_barrier", "false");
    ASSERT_EQ(o.advanced.barrier_governor_mode, hven::IpmBarrierGovernorMode::kMonitored);
    o.common.max_iterations = 5;
    const auto nlp = std::make_shared<CentredLiar>(o.barrier_initial);
    const IpmResult r = solve_nlp(nlp, nlp->start(), o);
    EXPECT_NE(r.status, SolveStatus::kStalled) << r.message;
    EXPECT_GE(exp_counter(r, "ipm.line_search_exhausted_ladders"), 1) << "non-vacuous";
    EXPECT_GE(exp_counter(r, "ipm.line_search_soft_steps"), 1);
    EXPECT_EQ(r.counters.restoration_entries, 0);
}

// min 1/2 |x|^2 s.t. x0 + x1 = 1 whose objective reports -f (as value_liar) and whose constraint
// value reads 1 high at the first evaluation of each point but the start (a re-evaluation is
// exact): every
// trial point, of the ordinary phase and of the restoration phase alike, reads a larger
// violation than the iterate it is tried from, so no ladder can succeed anywhere.
struct ViolationLiar final : hven::Nlp {
    explicit ViolationLiar(const Eigen::VectorXd &start) { seen_.insert({start[0], start[1]}); }
    hven::NlpDimensions dimensions() const override { return {2, 1, 2, 2}; }
    void bounds(hven::VecRef xl, hven::VecRef xu, hven::VecRef gl, hven::VecRef gu) const override {
        const double inf = std::numeric_limits<double>::infinity();
        xl.setConstant(-inf);
        xu.setConstant(inf);
        gl << 1.0;
        gu << 1.0;
    }
    double eval_f(hven::ConstVecRef x) const override { return -0.5 * x.squaredNorm(); }
    void eval_grad_f(hven::ConstVecRef x, hven::VecRef g) const override { g = x; }
    void eval_g(hven::ConstVecRef x, hven::VecRef g) const override {
        g << x[0] + x[1];
        if (seen_.insert({x[0], x[1]}).second)
            g[0] += 1.0;
    }
    void jacobian_structure(hven::IndexVecRef r, hven::IndexVecRef c) const override {
        r << 0, 0;
        c << 0, 1;
    }
    void eval_jacobian(hven::ConstVecRef, hven::VecRef v) const override { v << 1.0, 1.0; }
    void hessian_structure(hven::IndexVecRef r, hven::IndexVecRef c) const override {
        r << 0, 1;
        c << 0, 1;
    }
    void eval_hessian(hven::ConstVecRef, double obj_factor, hven::ConstVecRef,
                      hven::VecRef v) const override {
        v << obj_factor, obj_factor;
    }
    std::string name() const override { return "ViolationLiar"; }

  private:
    mutable std::set<std::pair<double, double>> seen_;
};

// A ladder that fails INSIDE an active restoration phase (the proximal switch, entered directly:
// under kL1Nested the soft pre-stage's re-evaluated trial reads exact and solves the problem):
// the phase stops kStalled -- no
// acceptable exit inside restoration, no second entry, nothing untested committed.
TEST(LineSearchAlphaMin, AFailedLadderInsideRestorationStopsStalled) {
    IpmOptions o = with_mode(IpmAcceptanceMode::kFilter, true);
    o.advanced.restoration_mode = hven::IpmRestorationMode::kProximalSwitch;
    const Eigen::VectorXd start = (Eigen::VectorXd(2) << 2.0, 0.0).finished();
    const IpmResult r = solve_nlp(std::make_shared<ViolationLiar>(start), start, o);
    EXPECT_EQ(r.status, SolveStatus::kStalled) << r.message;
    EXPECT_EQ(r.counters.restoration_entries, 1);
    EXPECT_EQ(exp_counter(r, "ipm.line_search_failure_exits"), 1);
    EXPECT_NE(r.message.find("already active"), std::string::npos) << r.message;
    EXPECT_EQ(exp_counter(r, "ipm.untested_step_commits"), 0);
}

// min 1/2 |x|^2 s.t. x0^2 + x1^2 = 4 whose objective reads 1e3 high and constraint value 1e2 high
// at every evaluation, while `lying` is set, of a point first evaluated while it was set (the start
// and every point a phase evaluated read exact), so no trial passes the filter's tests (18) or the
// soft pre-stage, and every iterate the ordinary phase holds reads exact. PhaseToggle (a trace
// sink)
// clears it at every restoration entry and sets it again at every exit until `returns_to_lie`
// phases have returned: every ordinary ladder until then fails, and every phase is truthful.
struct ToggledViolationLiar final : hven::Nlp {
    explicit ToggledViolationLiar(const Eigen::VectorXd &start) {
        seen_.insert({start[0], start[1]});
        exact_.insert({start[0], start[1]});
    }
    bool lying = true;
    hven::NlpDimensions dimensions() const override { return {2, 1, 2, 2}; }
    void bounds(hven::VecRef xl, hven::VecRef xu, hven::VecRef gl, hven::VecRef gu) const override {
        const double inf = std::numeric_limits<double>::infinity();
        xl.setConstant(-inf);
        xu.setConstant(inf);
        gl << 4.0;
        gu << 4.0;
    }
    double eval_f(hven::ConstVecRef x) const override {
        return 0.5 * x.squaredNorm() + (lies_at(x) ? 1e3 : 0.0);
    }
    void eval_grad_f(hven::ConstVecRef x, hven::VecRef g) const override { g = x; }
    void eval_g(hven::ConstVecRef x, hven::VecRef g) const override {
        g << x[0] * x[0] + x[1] * x[1];
        if (lies_at(x))
            g[0] += 1e2;
    }
    void jacobian_structure(hven::IndexVecRef r, hven::IndexVecRef c) const override {
        r << 0, 0;
        c << 0, 1;
    }
    void eval_jacobian(hven::ConstVecRef x, hven::VecRef v) const override {
        v << 2.0 * x[0], 2.0 * x[1];
    }
    void hessian_structure(hven::IndexVecRef r, hven::IndexVecRef c) const override {
        r << 0, 1;
        c << 0, 1;
    }
    void eval_hessian(hven::ConstVecRef, double obj_factor, hven::ConstVecRef lambda,
                      hven::VecRef v) const override {
        v << obj_factor + 2.0 * lambda[0], obj_factor + 2.0 * lambda[0];
    }
    std::string name() const override { return "ToggledViolationLiar"; }

  private:
    bool lies_at(hven::ConstVecRef x) const {
        const std::pair<double, double> key{x[0], x[1]};
        if (seen_.insert(key).second && !lying)
            exact_.insert(key);
        return lying && !exact_.contains(key);
    }
    mutable std::set<std::pair<double, double>> seen_;
    mutable std::set<std::pair<double, double>> exact_;
};

struct PhaseToggle final : hven::TraceSink {
    ToggledViolationLiar *nlp = nullptr;
    int returns_to_lie = 0;
    int entered = 0;
    int resumed = 0;
    void on_message(const hven::MessageTraceEvent &e) override {
        if (e.kind == hven::MessageKind::kRestorationEntered) {
            ++entered;
            nlp->lying = false;
        } else if (e.kind == hven::MessageKind::kRestorationExited) {
            if (e.s == "resumed")
                ++resumed;
            nlp->lying = resumed < returns_to_lie;
        }
    }
};

// Under the key with kL1Nested a phase that returned does not use up
// advanced.max_restoration_entries (neither W&B 2006 nor Ipopt caps the number of phases): three
// ordinary ladders fail in turn, three phases run and return, and the solve ends kOptimal -- with
// the default budget of 2, which refused the third phase (kStalled) when every entry counted.
TEST(LineSearchAlphaMin, APhaseThatReturnedDoesNotUseUpTheEntryBudget) {
    IpmOptions o = with_mode(IpmAcceptanceMode::kFilter, true);
    o.advanced.restoration_mode = hven::IpmRestorationMode::kL1Nested;
    ASSERT_EQ(o.advanced.max_restoration_entries, 2);
    o.common.verbosity = hven::Verbosity::kSilent;
    o.common.threads = 1;
    const Eigen::VectorXd start = (Eigen::VectorXd(2) << 3.0, 1.0).finished();
    auto nlp = std::make_shared<ToggledViolationLiar>(start);
    PhaseToggle toggle;
    toggle.nlp = nlp.get();
    toggle.returns_to_lie = 3;
    auto program = hven::detail::make_nlp_program(nlp);
    hven::IpmSolver solver(o);
    solver.attach_trace(&toggle);
    const IpmResult r = solver.solve(hven::detail::problem_ref(*program), start);
    EXPECT_EQ(toggle.entered, 3) << r.message;
    EXPECT_EQ(toggle.resumed, 3) << r.message;
    EXPECT_EQ(r.counters.restoration_entries, 3);
    EXPECT_EQ(r.status, SolveStatus::kOptimal) << r.message;
    EXPECT_NEAR(r.x.norm(), 2.0, 1e-6);
    EXPECT_EQ(exp_counter(r, "ipm.untested_step_commits"), 0);

    // 0 still refuses restoration: the first failed ladder stops the phase.
    o.advanced.max_restoration_entries = 0;
    auto nlp0 = std::make_shared<ToggledViolationLiar>(start);
    PhaseToggle toggle0;
    toggle0.nlp = nlp0.get();
    toggle0.returns_to_lie = 3;
    auto program0 = hven::detail::make_nlp_program(nlp0);
    hven::IpmSolver solver0(o);
    solver0.attach_trace(&toggle0);
    const IpmResult r0 = solver0.solve(hven::detail::problem_ref(*program0), start);
    EXPECT_EQ(toggle0.entered, 0);
    EXPECT_EQ(r0.counters.restoration_entries, 0);
    EXPECT_NE(r0.status, SolveStatus::kOptimal) << r0.message;
}

// min f s.t. e = 0, i <= 0 in two variables, each a cubic with the coefficients of
// x, y, x^2, xy, y^2, x^3, x^2 y, x y^2, y^3, 1.
class CubicNlp final : public hven::Nlp {
  public:
    using Cubic = std::array<double, 10>;
    CubicNlp(const Cubic &f, const Cubic &e, const Cubic &i) : f_(f), e_(e), i_(i) {}
    hven::NlpDimensions dimensions() const override {
        return {.n = 2, .m = 2, .jacobian_nonzeros = 4, .hessian_nonzeros = 3};
    }
    void bounds(hven::VecRef xl, hven::VecRef xu, hven::VecRef gl, hven::VecRef gu) const override {
        xl.setConstant(-hven::kInfinity);
        xu.setConstant(hven::kInfinity);
        gl << 0.0, -hven::kInfinity;
        gu.setZero();
    }
    double eval_f(hven::ConstVecRef x) const override { return value(f_, x[0], x[1]); }
    void eval_grad_f(hven::ConstVecRef x, hven::VecRef g) const override {
        g = gradient(f_, x[0], x[1]);
    }
    void eval_g(hven::ConstVecRef x, hven::VecRef g) const override {
        g << value(e_, x[0], x[1]), value(i_, x[0], x[1]);
    }
    void jacobian_structure(hven::IndexVecRef rows, hven::IndexVecRef cols) const override {
        hven::dense_jacobian_structure(2, 2, rows, cols);
    }
    void eval_jacobian(hven::ConstVecRef x, hven::VecRef v) const override {
        v << gradient(e_, x[0], x[1]), gradient(i_, x[0], x[1]);
    }
    void hessian_structure(hven::IndexVecRef rows, hven::IndexVecRef cols) const override {
        rows << 0, 1, 1;
        cols << 0, 0, 1;
    }
    void eval_hessian(hven::ConstVecRef x, double sigma, hven::ConstVecRef lambda,
                      hven::VecRef v) const override {
        v = sigma * hessian(f_, x[0], x[1]) + lambda[0] * hessian(e_, x[0], x[1]) +
            lambda[1] * hessian(i_, x[0], x[1]);
    }

  private:
    static double value(const Cubic &a, double x, double y) {
        return a[0] * x + a[1] * y + a[2] * x * x + a[3] * x * y + a[4] * y * y + a[5] * x * x * x +
               a[6] * x * x * y + a[7] * x * y * y + a[8] * y * y * y + a[9];
    }
    static Eigen::Vector2d gradient(const Cubic &a, double x, double y) {
        return {a[0] + 2.0 * a[2] * x + a[3] * y + 3.0 * a[5] * x * x + 2.0 * a[6] * x * y +
                    a[7] * y * y,
                a[1] + a[3] * x + 2.0 * a[4] * y + a[6] * x * x + 2.0 * a[7] * x * y +
                    3.0 * a[8] * y * y};
    }
    static Eigen::Vector3d hessian(const Cubic &a, double x, double y) {
        return {2.0 * a[2] + 6.0 * a[5] * x + 2.0 * a[6] * y,
                a[3] + 2.0 * a[6] * x + 2.0 * a[7] * y,
                2.0 * a[4] + 2.0 * a[7] * x + 6.0 * a[8] * y};
    }
    Cubic f_, e_, i_;
};

IpmResult solve_with_entry_cap(const std::shared_ptr<CubicNlp> &nlp, const Eigen::Vector2d &start,
                               hven::IpmRestorationMode mode, Index cap) {
    IpmOptions o;
    o.common.verbosity = hven::Verbosity::kSilent;
    o.common.threads = 1;
    o.advanced.restoration_mode = mode;
    o.advanced.max_restoration_entries = cap;
    hven::Problem problem(nlp);
    hven::IpmSolver solver(o);
    return solver.solve(problem, start);
}

// Under the default search no entry counts, so advanced.max_restoration_entries caps nothing: a
// solve with three restorations is the same for every value >= 1, and 0 refuses them all.
TEST(LineSearchAlphaMin, TheEntryBudgetIsOnlyASwitchUnderTheDefaultSearch) {
    ASSERT_EQ(IpmOptions{}.advanced.restoration_mode, hven::IpmRestorationMode::kL1Nested);
    ASSERT_EQ(IpmOptions{}.advanced.max_restoration_entries, 2);
    const auto nlp = std::make_shared<CubicNlp>(
        CubicNlp::Cubic{-1.6237486585911483, -0.56182200838645491, 3.2562737742266625,
                        0.67559166862292797, 7.4081413810339738, 0, 0, 0, 0, -2.7547591312305069},
        CubicNlp::Cubic{-2.03495650446418, -1.9840082267917085, -1.3196590224310256,
                        2.9209630724154643, 1.9509998832565394, -2.2349291378214229,
                        -2.2834987268161351, -1.729566760513167, -0.33032626322958381,
                        -2.0565254085772708},
        CubicNlp::Cubic{1.6545391343370603, 2.0766549347099588, 2.1390898665897176,
                        -1.5694662691612942, -2.2351318769553865, 2.2295354847396318,
                        -1.8659998300896183, -0.883109731878299, 2.3831823822629028,
                        1.99338608682997});
    const Eigen::Vector2d start(2.1337471090244078, 2.1018727169561071);
    const auto solve = [&](Index cap) {
        return solve_with_entry_cap(nlp, start, hven::IpmRestorationMode::kL1Nested, cap);
    };
    const IpmResult two = solve(2);
    EXPECT_EQ(two.status, SolveStatus::kOptimal) << two.message;
    EXPECT_EQ(two.counters.restoration_entries, 3);
    for (const Index cap : {1, 1000}) {
        const IpmResult r = solve(cap);
        EXPECT_EQ(r.counters.restoration_entries, 3) << cap;
        EXPECT_EQ(r.iterations, two.iterations) << cap;
        EXPECT_EQ(r.x, two.x) << cap;
    }
    const IpmResult none = solve(0);
    EXPECT_EQ(none.counters.restoration_entries, 0);
    EXPECT_EQ(none.status, SolveStatus::kStalled) << none.message;
    EXPECT_NE(none.message.find("max_restoration_entries is 0"), std::string::npos) << none.message;
}

// The proximal restoration counts every entry: the option is a cap there.
TEST(LineSearchAlphaMin, TheEntryBudgetCapsTheProximalRestoration) {
    const auto nlp = std::make_shared<CubicNlp>(
        CubicNlp::Cubic{1.9221662170147873, 1.6038945880623858, 8.46940075343141,
                        -0.3702949768560071, 3.1718492849048125, 0, 0, 0, 0, -0.78392902106410656},
        CubicNlp::Cubic{-0.27098721886834376, 1.2288867559672045, 2.9926823593403746,
                        0.66242233140010409, 0.1656027963963167, 0.67465070342247202,
                        -2.7643229768785882, -1.5225771089634625, -2.4953036760647138,
                        -2.4877385894360642},
        CubicNlp::Cubic{0.39207052829564137, -2.1919498904455597, -0.50509852834995872,
                        -2.9846168839931013, 1.4256913957998849, -0.67392851061319048,
                        -1.523497552743728, 0.96738213891506497, 1.8903522245584927,
                        1.6700799584616517});
    const Eigen::Vector2d start(0.47363012111900948, 2.5667198907328661);
    for (const auto &[cap, entries] : {std::pair<Index, Index>{0, 0}, {1, 1}, {1000, 2}}) {
        const IpmResult r =
            solve_with_entry_cap(nlp, start, hven::IpmRestorationMode::kProximalSwitch, cap);
        EXPECT_EQ(r.counters.restoration_entries, entries) << cap << ": " << r.message;
    }
}

// A second-order correction under the key (W&B 2006 A-5.5 to A-5.9). The main ladder fails (40
// trials, down to the floor 1e-12); the first trial does not reduce the violation (the constraint
// is linear: 0 >= 0), so the correction triggers, and every corrected point fails too while its
// violation keeps meeting the kappa_soc test (0 <= 0.99 * 0), so all four corrections run. Each
// corrected point is tested ONCE: per correction one trial evaluation and one accumulation
// evaluation (c_soc <- alpha_soc c_soc + c(x_soc)), plus the seed's -- 2 * 4 + 1 objective
// evaluations more than the same solve without corrections (a ladder per correction would add
// 40 each). The dispatch then reads the MAIN ladder's report (the 3d9e7d0da fix): the last
// correction's report reads 1 trial and no minimum-step exit, so a dispatch reading it would say
// "1 trial(s) rejected" and name the cap.
TEST(LineSearchAlphaMin, ASecondOrderCorrectionUnderTheKeyTestsEachCorrectedPointOnce) {
    for (const IpmAcceptanceMode mode : {IpmAcceptanceMode::kFilter, IpmAcceptanceMode::kFunnel}) {
        SCOPED_TRACE(static_cast<int>(mode));
        const auto with_soc = std::make_shared<LyingProblem>(-1.0, 1.0);
        IpmOptions o = with_mode(mode, true);
        o.advanced.max_second_order_corrections = 4;
        const IpmResult r = solve_nlp(with_soc, kFeasibleStart, o);
        EXPECT_EQ(r.status, SolveStatus::kStalled);
        EXPECT_EQ(r.counters.soc_steps, 4);
        EXPECT_EQ(exp_counter(r, "ipm.untested_step_commits"), 0);
        EXPECT_EQ(exp_counter(r, "ipm.line_search_rungs_tested"), 40);
        EXPECT_NE(r.message.find("40 trial(s) rejected"), std::string::npos) << r.message;
        EXPECT_NE(r.message.find("below the minimum step 1.000e-12"), std::string::npos)
            << r.message;
        EXPECT_EQ(r.x, kFeasibleStart) << "nothing moved";

        const auto without_soc = std::make_shared<LyingProblem>(-1.0, 1.0);
        const IpmResult r0 = solve_nlp(without_soc, kFeasibleStart, with_mode(mode, true));
        EXPECT_EQ(r0.status, SolveStatus::kStalled);
        EXPECT_EQ(r0.counters.soc_steps, 0);
        EXPECT_EQ(with_soc->f_evals_ - without_soc->f_evals_, 2 * 4 + 1);
    }
}

// min (x - 3)^2 from x = 0, with two scripted faults: the first two objective values reported at
// points beyond x = 1 are raised by 1e3 (so the ladder rejects 1 and 1/2 and accepts 1/4, x =
// 0.75), and the first gradient asked for in (0.5, 1) is NaN. The committed point x = 0.75 then
// fails its screen and the step is rolled back and capped at 1/8. v0.2.0's floor for that cap is
// the two-trial ladder's 1/4, so the rollback ended the phase kNumericalError; under the key the
// floor is the minimum-step floor and the solve goes on to the optimum.
struct RollbackProblem final : hven::Nlp {
    hven::NlpDimensions dimensions() const override { return {1, 0, 0, 1}; }
    void bounds(hven::VecRef xl, hven::VecRef xu, hven::VecRef, hven::VecRef) const override {
        xl.setConstant(-std::numeric_limits<double>::infinity());
        xu.setConstant(std::numeric_limits<double>::infinity());
    }
    double eval_f(hven::ConstVecRef x) const override {
        double v = (x[0] - 3.0) * (x[0] - 3.0);
        if (x[0] > 1.0 && raised_left_ > 0) {
            --raised_left_;
            v += 1e3;
        }
        return v;
    }
    void eval_grad_f(hven::ConstVecRef x, hven::VecRef g) const override {
        g << 2.0 * (x[0] - 3.0);
        if (nan_left_ > 0 && x[0] > 0.5 && x[0] < 1.0) {
            --nan_left_;
            g << std::numeric_limits<double>::quiet_NaN();
        }
    }
    void eval_g(hven::ConstVecRef, hven::VecRef) const override {}
    void jacobian_structure(hven::IndexVecRef, hven::IndexVecRef) const override {}
    void eval_jacobian(hven::ConstVecRef, hven::VecRef) const override {}
    void hessian_structure(hven::IndexVecRef r, hven::IndexVecRef c) const override {
        r << 0;
        c << 0;
    }
    void eval_hessian(hven::ConstVecRef, double obj_factor, hven::ConstVecRef,
                      hven::VecRef v) const override {
        v << 2.0 * obj_factor;
    }
    std::string name() const override { return "RollbackProblem"; }

  private:
    mutable int raised_left_ = 2;
    mutable int nan_left_ = 1;
};

TEST(LineSearchAlphaMin, ARollbackBelowTheTwoTrialFloorRollsBackUnderTheKey) {
    const Eigen::VectorXd x0 = Eigen::VectorXd::Zero(1);
    for (const IpmAcceptanceMode mode : {IpmAcceptanceMode::kFilter, IpmAcceptanceMode::kFunnel}) {
        SCOPED_TRACE(static_cast<int>(mode));
        const IpmResult on =
            solve_nlp(std::make_shared<RollbackProblem>(), x0, with_mode(mode, true));
        EXPECT_EQ(on.status, SolveStatus::kOptimal) << on.message;
        EXPECT_EQ(on.counters.nonfinite_step_rollbacks, 1);
        EXPECT_NEAR(on.x[0], 3.0, 1e-6);
        const IpmResult off =
            solve_nlp(std::make_shared<RollbackProblem>(), x0, with_mode(mode, false));
        EXPECT_EQ(off.status, SolveStatus::kNumericalError) << "v0.2.0: the floor ends the phase";
    }
}

// min C + (x0 - 1)^2 + (x1 + 1)^2 s.t. x1 >= 0 with C = 1e12, whose objective carries a round-off
// error: the first evaluation at each point reads 3 ulps of C high (a re-evaluation is exact), so
// every trial point reads higher than the current iterate did. Once the true decrease along the
// step falls below those 3 ulps, every rung fails the plain Armijo test -- by round-off alone, far
// from an acceptable point. The relaxation of W&B 2006 Sec. 3.10 (10 eps |phi| > 3 ulps of C)
// takes such trials and the solve converges.
struct RoundoffProblem final : hven::Nlp {
    static constexpr double kC = 1e12;
    hven::NlpDimensions dimensions() const override { return {2, 1, 1, 2}; }
    void bounds(hven::VecRef xl, hven::VecRef xu, hven::VecRef gl, hven::VecRef gu) const override {
        xl.setConstant(-std::numeric_limits<double>::infinity());
        xu.setConstant(std::numeric_limits<double>::infinity());
        gl << 0.0;
        gu << std::numeric_limits<double>::infinity();
    }
    double eval_f(hven::ConstVecRef x) const override {
        double v = kC + ((x[0] - 1.0) * (x[0] - 1.0) + (x[1] + 1.0) * (x[1] + 1.0));
        if (seen_.insert({x[0], x[1]}).second)
            v += 3.0 * (std::nextafter(kC, 2.0 * kC) - kC);
        return v;
    }
    void eval_grad_f(hven::ConstVecRef x, hven::VecRef g) const override {
        g << 2.0 * (x[0] - 1.0), 2.0 * (x[1] + 1.0);
    }
    void eval_g(hven::ConstVecRef x, hven::VecRef g) const override { g << x[1]; }
    void jacobian_structure(hven::IndexVecRef r, hven::IndexVecRef c) const override {
        r << 0;
        c << 1;
    }
    void eval_jacobian(hven::ConstVecRef, hven::VecRef v) const override { v << 1.0; }
    void hessian_structure(hven::IndexVecRef r, hven::IndexVecRef c) const override {
        r << 0, 1;
        c << 0, 1;
    }
    void eval_hessian(hven::ConstVecRef, double obj_factor, hven::ConstVecRef,
                      hven::VecRef v) const override {
        v << 2.0 * obj_factor, 2.0 * obj_factor;
    }
    std::string name() const override { return "RoundoffProblem"; }

  private:
    mutable std::set<std::pair<double, double>> seen_;
};

TEST(LineSearchAlphaMin, ASolveRoundOffAloneWouldStallConverges) {
    const Eigen::VectorXd x0 = (Eigen::VectorXd(2) << 3.0, 2.0).finished();
    for (const IpmAcceptanceMode mode : {IpmAcceptanceMode::kFilter, IpmAcceptanceMode::kFunnel}) {
        SCOPED_TRACE(static_cast<int>(mode));
        const IpmResult r =
            solve_nlp(std::make_shared<RoundoffProblem>(), x0, with_mode(mode, true));
        EXPECT_EQ(r.status, SolveStatus::kOptimal) << r.message;
        EXPECT_NEAR(r.x[0], 1.0, 1e-6);
        EXPECT_NEAR(r.x[1], 0.0, 1e-6);
        EXPECT_EQ(exp_counter(r, "ipm.line_search_failure_exits"), 0);
        EXPECT_EQ(exp_counter(r, "ipm.untested_step_commits"), 0);
    }
}

// kClassicMerit runs its own ladder, which the key does not change: refused.
TEST(LineSearchAlphaMin, TheClassicMeritPathRefusesTheKey) {
    IpmOptions o = with_mode(IpmAcceptanceMode::kClassicMerit, true);
    o.advanced.barrier_governor_mode = hven::IpmBarrierGovernorMode::kClassicAdaptive;
    try {
        hven::validate(o);
        ADD_FAILURE() << "kClassicMerit with the key was accepted";
    } catch (const std::invalid_argument &e) {
        EXPECT_NE(std::string(e.what()).find("'ipm.line_search_alpha_min'"), std::string::npos)
            << e.what();
    }
    o.experimental.set(kKey, "false");
    EXPECT_NO_THROW(hven::validate(o)) << "false is the default, refused nowhere";
}

// Off is v0.2.0: the key false reproduces the v0.2.0 trajectory on cells where v0.2.0 commits
// untested steps -- status, iterations, factorizations and objective pinned from the v0.2.0 build
// (tag v0.2.0, ef0cc6796; the out-of-tree probe battery, 2026-12-15, this platform) -- and it is
// the default solve, value for value.
TEST(LineSearchAlphaMin, TheKeyFalseIsTheV020Solve) {
    struct Pin {
        IpmAcceptanceMode mode;
        int hs;
        Index iterations;
        Index factorizations;
        double f;
    };
    for (const Pin p : {Pin{IpmAcceptanceMode::kFilter, 1, 24, 24, 4.428648516e-13},
                        Pin{IpmAcceptanceMode::kFilter, 12, 13, 13, -3.000000000e+01},
                        Pin{IpmAcceptanceMode::kFilter, 38, 37, 44, 3.046840614e-23},
                        Pin{IpmAcceptanceMode::kFunnel, 1, 24, 24, 4.428648516e-13},
                        Pin{IpmAcceptanceMode::kFunnel, 12, 27, 27, -3.000000001e+01},
                        Pin{IpmAcceptanceMode::kFunnel, 38, 37, 44, 3.046840614e-23}}) {
        SCOPED_TRACE(::testing::Message() << "mode " << static_cast<int>(p.mode) << " hs" << p.hs);
        // Since 0.2.1 the v0.2.0 search is spelled out (the key is on by default); the pins are
        // the v0.2.0 solve's.
        IpmOptions def = hven::test_support::ipm_v020_search();
        def.advanced.acceptance_mode = p.mode;
        IpmOptions off = def;
        off.experimental.set(kKey, "false");
        const IpmResult a = solve_hs(p.hs, def);
        const IpmResult b = solve_hs(p.hs, off);
        EXPECT_EQ(b.status, SolveStatus::kOptimal);
        EXPECT_EQ(b.iterations, p.iterations);
        EXPECT_EQ(b.counters.factorizations, p.factorizations);
        EXPECT_NEAR(b.f, p.f, 1e-9 * std::max(1.0, std::abs(p.f)));
        EXPECT_EQ(a.status, b.status);
        EXPECT_EQ(a.iterations, b.iterations);
        EXPECT_EQ(a.x, b.x);
        EXPECT_EQ(a.lambda, b.lambda);
        EXPECT_EQ(a.z, b.z);
        EXPECT_EQ(a.f, b.f);
        EXPECT_EQ(a.counters.factorizations, b.counters.factorizations);
        EXPECT_EQ(a.counters.diagnostics.experimental, b.counters.diagnostics.experimental);
    }
}

} // namespace

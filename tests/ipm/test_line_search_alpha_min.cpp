// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// v0.2.1 (globalization soundness): the experimental key `ipm.line_search_alpha_min` -- the
// interior-point line search never commits a step its acceptance test did not accept.
//
//   - The ladder itself (BacktrackingLineSearch on a real program, a scripted acceptance test):
//     off, the v0.2.0 two-trial ladder that returns the untested third rung; on, the ladder runs
//     to the strategy's minimum step, an explicit max_line_search_backtracks caps it, and an
//     all-rejecting test ends it at alpha_min.
//   - The strategies' minimum steps: the filter's W&B 2006 Eq. (23), the funnel's constant.
//   - The recovery links: extended backtracking is inert under the key; the watchdog's relaxed
//     accept is unchanged (the published exception the solver then commits at the first trial).
//   - End to end, filter AND funnel, on the HS problems the v0.2.0 path commits untested steps on
//     (the ipm-probe battery's cells): off counts them, on there are none and the solve still
//     converges; an explicit cap of one trial makes the ladder fail, and the three defined outcomes
//     follow (kStalled; kAcceptable at an acceptable iterate; restoration when configured).
//   - Off is the default: setting the key to false is the default solve, value for value.

#include <algorithm>
#include <cmath>
#include <limits>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include <Eigen/Core>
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
#include <hven/detail/model/nlp_adapter.h>
#include <hven/detail/model/problem_access.h>
#include <hven/ipm/ipm_solver.h>
#include <hven/model/nlp.h>

#include "ipm/support/solver_test_utils.h"
#include "model/support/hs_problems.h"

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
    bool is_iterate_acceptable(const ProgressMeasures &, const ProgressMeasures &,
                               const ProgressMeasures &, double, double step_length) override {
        tested_.push_back(step_length);
        return step_length <= accept_at_or_below_;
    }
    bool is_infeasibility_sufficiently_reduced(const ProgressMeasures &,
                                               const ProgressMeasures &) const override {
        return false;
    }
    void reset() override {}
    double minimum_step_length(const ProgressMeasures &, double) const override {
        ++alpha_min_reads_;
        return alpha_min_;
    }

    std::vector<double> tested_;
    mutable int alpha_min_reads_ = 0;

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
        ctx.ladder_report_ = &report_;
        BacktrackingLineSearch ls;
        return ls.run_acceptance_backtrack(hven::IpmLineSearchMode::kAugmentedLagrangian, 1.0, 1e-3,
                                           0.0, 0.0, xsl_, dxsl_, xsl2_, rhs_, rhs2_, acceptance,
                                           citer_, iters_, ctx);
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

// On, an alpha_min above 1/2: the first trial is still tested (it always is), then the ladder ends.
TEST(LineSearchAlphaMin, OnTheFirstTrialIsAlwaysTested) {
    LadderDrive d(/*alpha_min_ladder=*/true);
    ScriptedAcceptance acceptance(/*accept_at_or_below=*/0.0, /*alpha_min=*/0.75);
    (void)d.run(acceptance);
    EXPECT_EQ(acceptance.tested_, (std::vector<double>{1.0}));
    EXPECT_TRUE(d.report_.alpha_min_exit);
}

// On, an explicit max_line_search_backtracks (anything but the default 2) stays a cap: three
// trials, then the ladder ends unaccepted with no alpha_min exit -- even though 1/8 would pass.
TEST(LineSearchAlphaMin, OnAnExplicitCapIsRespected) {
    LadderDrive d(/*alpha_min_ladder=*/true, /*max_backtracks=*/3);
    ScriptedAcceptance acceptance(/*accept_at_or_below=*/0.125, /*alpha_min=*/1e-3);
    (void)d.run(acceptance);
    EXPECT_EQ(acceptance.tested_, (std::vector<double>{1.0, 0.5, 0.25}));
    EXPECT_FALSE(d.citer_.accepted);
    EXPECT_EQ(d.report_.rungs_tested, 3);
    EXPECT_FALSE(d.report_.alpha_min_exit) << "a cap exit, not an alpha_min exit";
    // An explicit 0 tests nothing.
    LadderDrive zero(/*alpha_min_ladder=*/true, /*max_backtracks=*/0);
    ScriptedAcceptance none(/*accept_at_or_below=*/1.0, /*alpha_min=*/1e-3);
    (void)zero.run(none);
    EXPECT_TRUE(none.tested_.empty());
    EXPECT_FALSE(zero.citer_.accepted);
    EXPECT_EQ(zero.report_.rungs_tested, 0);
}

// The documented limit of "explicit": IpmOptions records no is-set bit, so an explicit 2 is the
// default 2 and does not cap the ladder under the key.
TEST(LineSearchAlphaMin, OnAnExplicitTwoReadsAsTheDefault) {
    LadderDrive d(/*alpha_min_ladder=*/true, /*max_backtracks=*/2);
    ScriptedAcceptance acceptance(/*accept_at_or_below=*/0.125, /*alpha_min=*/1e-3);
    (void)d.run(acceptance);
    EXPECT_TRUE(d.citer_.accepted);
    EXPECT_EQ(d.report_.rungs_tested, 4);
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

// The watchdog's relaxed accept -- the published exception -- is untouched by the key: once armed
// it resolves the rejection (accepted, watchdog depth), and the solver then commits the ladder's
// first, evaluated trial (alpha = 1) rather than an untested rung.
TEST(LineSearchAlphaMin, TheWatchdogRelaxedAcceptStillResolvesUnderTheKey) {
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

IpmOptions with_mode(IpmAcceptanceMode mode, bool key) {
    IpmOptions o;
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

// An explicit cap of one trial makes the ladder fail on these cells, and the key's defined
// outcome follows: no step is taken and the phase stops kStalled with the failure named.
TEST(LineSearchAlphaMin, AFailedLadderStopsStalledAndCommitsNothing) {
    for (const IpmAcceptanceMode mode : {IpmAcceptanceMode::kFilter, IpmAcceptanceMode::kFunnel}) {
        SCOPED_TRACE(static_cast<int>(mode));
        IpmOptions o = with_mode(mode, true);
        o.advanced.max_line_search_backtracks = 1;
        const IpmResult on = solve_hs(1, o);
        EXPECT_EQ(on.status, SolveStatus::kStalled);
        EXPECT_EQ(on.stop_reason, StopReason::kStageStalled);
        EXPECT_NE(on.message.find("the line search found no acceptable trial step"),
                  std::string::npos)
            << on.message;
        EXPECT_NE(on.message.find("max_line_search_backtracks cap"), std::string::npos)
            << on.message;
        EXPECT_NE(on.message.find("1 trial(s) rejected"), std::string::npos) << on.message;
        EXPECT_EQ(exp_counter(on, "ipm.untested_step_commits"), 0);
        EXPECT_EQ(exp_counter(on, "ipm.line_search_failure_exits"), 1);
        EXPECT_EQ(exp_counter(on, "ipm.line_search_exhausted_ladders"), 1);
        EXPECT_EQ(exp_counter(on, "ipm.line_search_alpha_min_exits"), 0) << "a cap exit";
        // Off, the same cap commits the untested second rung and carries on.
        o.experimental.reset(kKey);
        const IpmResult off = solve_hs(1, o);
        EXPECT_GT(exp_counter(off, "ipm.untested_step_commits"), 0);
    }
}

// The same failure at an iterate inside the acceptable tolerances stops there as kAcceptable
// (Ipopt's "restoration phase called at acceptable point").
TEST(LineSearchAlphaMin, AFailedLadderAtAnAcceptableIterateStopsAcceptable) {
    IpmOptions o = with_mode(IpmAcceptanceMode::kFilter, true);
    o.advanced.max_line_search_backtracks = 1;
    o.termination.acceptable_stationarity_tol = 1e6;
    o.termination.acceptable_equality_tol = 1e6;
    o.termination.acceptable_inequality_tol = 1e6;
    o.termination.acceptable_complementarity_tol = 1e6;
    const IpmResult r = solve_hs(1, o);
    EXPECT_EQ(r.status, SolveStatus::kAcceptable);
    EXPECT_EQ(exp_counter(r, "ipm.line_search_failure_exits"), 1);
    EXPECT_EQ(exp_counter(r, "ipm.untested_step_commits"), 0);
}

// With restoration configured, a failed ladder enters it (the chain's own answer) while the entry
// is permitted, and the solve commits no untested step.
TEST(LineSearchAlphaMin, AFailedLadderEntersRestorationWhenConfigured) {
    IpmOptions o = with_mode(IpmAcceptanceMode::kFilter, true);
    o.advanced.max_line_search_backtracks = 1;
    o.advanced.restoration_mode = hven::IpmRestorationMode::kL1Nested;
    // hs015: the one failed ladder enters restoration, which brings the solve home.
    const IpmResult r = solve_hs(15, o);
    EXPECT_EQ(r.status, SolveStatus::kOptimal);
    EXPECT_EQ(r.counters.restoration_entries, 1);
    EXPECT_EQ(exp_counter(r, "ipm.line_search_exhausted_ladders"), 1);
    EXPECT_EQ(exp_counter(r, "ipm.line_search_failure_exits"), 0);
    EXPECT_EQ(exp_counter(r, "ipm.untested_step_commits"), 0);
    // hs027: two failed ladders spend the per-phase entry budget (2); the third, refused entry,
    // ends the phase kStalled -- still nothing untested committed.
    const IpmResult spent = solve_hs(27, o);
    EXPECT_EQ(spent.status, SolveStatus::kStalled);
    EXPECT_EQ(spent.counters.restoration_entries, 2);
    EXPECT_EQ(exp_counter(spent, "ipm.line_search_exhausted_ladders"), 3);
    EXPECT_EQ(exp_counter(spent, "ipm.line_search_failure_exits"), 1);
    EXPECT_EQ(exp_counter(spent, "ipm.untested_step_commits"), 0);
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

// Off is the default: the key set to false is the default solve, value for value.
TEST(LineSearchAlphaMin, TheKeyFalseIsTheDefaultSolve) {
    for (const IpmAcceptanceMode mode : {IpmAcceptanceMode::kFilter, IpmAcceptanceMode::kFunnel}) {
        IpmOptions def;
        def.advanced.acceptance_mode = mode;
        IpmOptions off = def;
        off.experimental.set(kKey, "false");
        const IpmResult a = solve_hs(12, def);
        const IpmResult b = solve_hs(12, off);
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

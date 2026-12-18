// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// 0.2.1: the interior-point default search -- nested l1 restoration, 4 second-order corrections,
// barrier_initial 0.1 and the experimental keys ipm.line_search_alpha_min, barrier_model_slope,
// perturbed_pivot_curvature_test, primal_divergence_test, undamped_bound_multiplier_step,
// slack_multiplier_clamp, monotone_barrier, published_inertia_correction, step_residual_test,
// unit_multiplier_start (on) and slack_reset_rule (2) -- and how it meets the options and paths the
// evidence round did not run: the classic merit strategy, the free-mode barrier strategies, a
// caller's barrier_initial, a caller's divergence thresholds, the dense and sparse arms, the
// funnel, restoration off, a warm start and the polish extension.

#include <cmath>
#include <memory>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#include <Eigen/Core>
#include <gtest/gtest.h>

#include <hven/detail/ipm/ipm_experimental_resolved.h>
#include <hven/detail/model/nlp_adapter.h>
#include <hven/detail/model/problem_access.h>
#include <hven/ipm/ipm_solver.h>
#include <hven/linear/dense_policy.h>
#include <hven/warmstart/ipm_polish_extension.h>

#include "model/support/hs071_problem.h"
#include "support/ipm_v020_search.h"

namespace {

using hven::IpmOptions;
using hven::IpmResult;
using hven::detail::IpmExperimental;

IpmExperimental resolved(const IpmOptions &o) { return hven::detail::resolve_ipm_experimental(o); }

// Every key the 0.2.1 default turned on, at its 0.2.1 value (`on`) or its v0.2.0 value.
void expect_new_keys(const IpmExperimental &r, bool on) {
    EXPECT_EQ(r.line_search_alpha_min, on);
    EXPECT_EQ(r.barrier_model_slope, on);
    EXPECT_EQ(r.perturbed_pivot_curvature_test, on);
    EXPECT_EQ(r.slack_multiplier_clamp, on);
    EXPECT_EQ(r.primal_divergence_test, on);
    EXPECT_EQ(r.undamped_bound_multiplier_step, on);
    EXPECT_EQ(r.slack_reset_rule, on ? 2 : 0);
    EXPECT_EQ(r.monotone_barrier, on);
    EXPECT_EQ(r.published_inertia_correction, on);
    EXPECT_EQ(r.step_residual_test, on);
    EXPECT_EQ(r.unit_multiplier_start, on);
}

IpmResult solve_hs071(IpmOptions o) {
    o.common.verbosity = hven::Verbosity::kSilent;
    o.common.threads = 1;
    hven::IpmSolver solver(o);
    const auto model =
        hven::detail::make_nlp_program(std::make_shared<hven_model_tests::Hs071Problem>());
    return solver.solve(hven::detail::problem_ref(*model), hven_model_tests::hs071_start());
}

// HS071's minimizer (Hock and Schittkowski 1981, problem 71).
const Eigen::Vector4d kHs071Solution(1.0, 4.74299963, 3.82114998, 1.37940829);

TEST(IpmDefaultSearch, TheDefaultOptionsAreTheNewSearch) {
    const IpmOptions o;
    EXPECT_EQ(o.barrier_initial, 0.1);
    EXPECT_EQ(o.advanced.restoration_mode, hven::IpmRestorationMode::kL1Nested);
    EXPECT_EQ(o.advanced.max_second_order_corrections, 4);
    EXPECT_EQ(o.advanced.acceptance_mode, hven::IpmAcceptanceMode::kFilter);
    const IpmExperimental r = resolved(o);
    expect_new_keys(r, true);
    // The keys the evidence did not adopt stay off.
    EXPECT_FALSE(r.relax_inequality_rows);
    EXPECT_FALSE(r.gradient_scaling);
    EXPECT_FALSE(r.published_multiplier_estimate);
    EXPECT_FALSE(r.acceptance_reset_on_free_mu);
    EXPECT_NO_THROW(hven::validate(o));
}

// Setting the keys back is the v0.2.0 search.
TEST(IpmDefaultSearch, TheV020SettingsResolveEveryKeyOff) {
    const IpmOptions o = hven::test_support::ipm_v020_search();
    expect_new_keys(resolved(o), false);
    EXPECT_EQ(o.barrier_initial, 1e-3);
    EXPECT_EQ(o.advanced.restoration_mode, hven::IpmRestorationMode::kOff);
    EXPECT_EQ(o.advanced.max_second_order_corrections, 0);
    EXPECT_NO_THROW(hven::validate(o));
}

// kClassicMerit keeps the v0.2.0 search when a key is unset: the presets that select it validate
// and run it; a key the caller sets is honoured, and the two keys that cannot run there are still
// refused when set.
TEST(IpmDefaultSearch, ClassicMeritKeepsTheV020SearchUnlessAKeyIsSet) {
    for (const char *preset : {"classic", "soc_recovery_l1", "soc_proximal"}) {
        SCOPED_TRACE(preset);
        IpmOptions o = hven::ipm_preset(preset);
        ASSERT_EQ(o.advanced.acceptance_mode, hven::IpmAcceptanceMode::kClassicMerit);
        expect_new_keys(resolved(o), false);
        EXPECT_NO_THROW(hven::validate(o));
        o.experimental.set("ipm.slack_reset_rule", "2");
        o.experimental.set("ipm.published_inertia_correction", "true");
        EXPECT_EQ(resolved(o).slack_reset_rule, 2);
        EXPECT_TRUE(resolved(o).published_inertia_correction);
        EXPECT_FALSE(resolved(o).monotone_barrier);
        IpmOptions refused = o;
        refused.experimental.set("ipm.line_search_alpha_min", "true");
        EXPECT_THROW(hven::validate(refused), std::invalid_argument);
        refused = o;
        refused.experimental.set("ipm.barrier_model_slope", "true");
        EXPECT_THROW(hven::validate(refused), std::invalid_argument);
    }
    // The other two presets keep the new keys.
    expect_new_keys(resolved(hven::ipm_preset("filter_l1")), true);
}

// The classic adaptive governor and the probe oracle are free-mode barrier strategies; the
// monotone key would replace them, so an unset key is off there and the strategy runs. Set, it is
// honoured. The unit multiplier start belongs to the monotone schedule: an unset
// ipm.unit_multiplier_start reads the resolved ipm.monotone_barrier, so it is off wherever the
// schedule does not run (these strategies, an explicit monotone_barrier = false, kClassicMerit)
// and on wherever it does (an explicit monotone_barrier = true included). Set, it is honoured
// everywhere.
TEST(IpmDefaultSearch, AFreeBarrierStrategyKeepsTheMonotoneKeyOffUnlessSet) {
    IpmOptions adaptive;
    adaptive.advanced.barrier_governor_mode = hven::IpmBarrierGovernorMode::kClassicAdaptive;
    EXPECT_FALSE(resolved(adaptive).monotone_barrier);
    EXPECT_TRUE(resolved(adaptive).line_search_alpha_min);
    EXPECT_FALSE(resolved(adaptive).unit_multiplier_start);
    EXPECT_FALSE(resolved(hven::ipm_preset("merit_l1")).unit_multiplier_start);
    EXPECT_FALSE(resolved(hven::ipm_preset("merit_l1")).monotone_barrier);
    adaptive.experimental.set("ipm.monotone_barrier", "true");
    EXPECT_TRUE(resolved(adaptive).monotone_barrier);
    EXPECT_TRUE(resolved(adaptive).unit_multiplier_start);

    IpmOptions probe;
    probe.advanced.optimize_barrier_mode = hven::IpmBarrierMode::kProbe;
    EXPECT_FALSE(resolved(probe).monotone_barrier);
    EXPECT_FALSE(resolved(probe).unit_multiplier_start);
    // A probe mode in a phase the solve does not run changes nothing.
    IpmOptions unused;
    unused.advanced.solve_barrier_mode = hven::IpmBarrierMode::kProbe;
    EXPECT_TRUE(resolved(unused).monotone_barrier);
    EXPECT_TRUE(resolved(unused).unit_multiplier_start);
    unused.phases = {hven::IpmPhase::kOptimize, hven::IpmPhase::kSolve};
    EXPECT_FALSE(resolved(unused).monotone_barrier);
    EXPECT_FALSE(resolved(unused).unit_multiplier_start);
}

// The unit start follows the monotone schedule when unset, and an explicit value is honoured
// under every strategy.
TEST(IpmDefaultSearch, TheUnitStartFollowsTheMonotoneScheduleUnlessSet) {
    IpmOptions off;
    off.experimental.set("ipm.monotone_barrier", "false");
    EXPECT_FALSE(resolved(off).unit_multiplier_start);
    off.experimental.set("ipm.unit_multiplier_start", "true");
    EXPECT_TRUE(resolved(off).unit_multiplier_start);

    IpmOptions adaptive;
    adaptive.advanced.barrier_governor_mode = hven::IpmBarrierGovernorMode::kClassicAdaptive;
    adaptive.advanced.never_monotone = true; // the filter's validation asks for it here
    IpmOptions probe;
    probe.advanced.optimize_barrier_mode = hven::IpmBarrierMode::kProbe;
    for (IpmOptions o :
         {adaptive, probe, hven::ipm_preset("merit_l1"), hven::ipm_preset("classic")}) {
        o.experimental.set("ipm.unit_multiplier_start", "true");
        EXPECT_TRUE(resolved(o).unit_multiplier_start);
        EXPECT_NO_THROW(hven::validate(o));
    }
    IpmOptions on;
    on.experimental.set("ipm.unit_multiplier_start", "false");
    EXPECT_FALSE(resolved(on).unit_multiplier_start);
    EXPECT_TRUE(resolved(on).monotone_barrier);
}

// The experimental ipm.filter_augment_above_theta_min (off by default) is off under every preset
// and every strategy the resolution treats specially, and read as set wherever the caller sets
// it. It selects between the two augmentation rules of the filter under
// ipm.line_search_alpha_min, so it is refused set wherever that key reads false: the classic merit
// presets (alpha_min unset reads false there), an explicit false, and the v0.2.0 search. Under
// the funnel and the merit test it validates (documented inert: no filter).
TEST(IpmDefaultSearch, TheFilterAugmentationKeyIsOffByDefaultAndRefusedWithoutAlphaMin) {
    constexpr const char *kKey = "ipm.filter_augment_above_theta_min";
    IpmOptions adaptive;
    adaptive.advanced.barrier_governor_mode = hven::IpmBarrierGovernorMode::kClassicAdaptive;
    adaptive.advanced.never_monotone = true;
    IpmOptions probe;
    probe.advanced.optimize_barrier_mode = hven::IpmBarrierMode::kProbe;
    IpmOptions funnel;
    funnel.advanced.acceptance_mode = hven::IpmAcceptanceMode::kFunnel;
    std::vector<std::pair<std::string, IpmOptions>> runs = {
        {"default", IpmOptions{}}, {"adaptive", adaptive}, {"probe", probe}, {"funnel", funnel}};
    for (const char *preset : {"filter_l1", "merit_l1"})
        runs.emplace_back(preset, hven::ipm_preset(preset));
    for (auto &[name, o] : runs) {
        SCOPED_TRACE(name);
        EXPECT_FALSE(resolved(o).filter_augment_above_theta_min);
        ASSERT_TRUE(resolved(o).line_search_alpha_min);
        EXPECT_NO_THROW(hven::validate(o));
        o.experimental.set(kKey, "true");
        EXPECT_TRUE(resolved(o).filter_augment_above_theta_min);
        EXPECT_NO_THROW(hven::validate(o));
        o.experimental.set("ipm.line_search_alpha_min", "false");
        EXPECT_THROW(hven::validate(o), std::invalid_argument);
    }
    for (const char *preset : {"classic", "soc_recovery_l1", "soc_proximal"}) {
        SCOPED_TRACE(preset);
        IpmOptions o = hven::ipm_preset(preset);
        EXPECT_FALSE(resolved(o).filter_augment_above_theta_min);
        EXPECT_NO_THROW(hven::validate(o));
        o.experimental.set(kKey, "true");
        try {
            hven::validate(o);
            ADD_FAILURE() << "validate() accepted the key without ipm.line_search_alpha_min";
        } catch (const std::invalid_argument &e) {
            EXPECT_NE(std::string(e.what()).find(kKey), std::string::npos) << e.what();
        }
        o.experimental.set(kKey, "false"); // Set to its default: nothing to refuse.
        EXPECT_NO_THROW(hven::validate(o));
    }
    IpmOptions v020 = hven::test_support::ipm_v020_search();
    v020.experimental.set(kKey, "true");
    EXPECT_THROW(hven::validate(v020), std::invalid_argument);
}

// A caller's barrier_initial is the start mu, and the monotone schedule decreases from it
// (W&B 2006 A-3: mu never increases).
TEST(IpmDefaultSearch, ACallersBarrierInitialStartsTheMonotoneSchedule) {
    for (const double mu0 : {0.1, 1e-3, 1.0}) {
        SCOPED_TRACE(mu0);
        IpmOptions o;
        o.barrier_initial = mu0;
        const IpmResult r = solve_hs071(o);
        ASSERT_EQ(r.status, hven::SolveStatus::kOptimal) << r.message;
        ASSERT_FALSE(r.history.empty());
        ASSERT_TRUE(r.history.front().diagnostics.ipm.has_value());
        EXPECT_EQ(r.history.front().diagnostics.ipm->mu_internal, mu0);
        for (std::size_t k = 1; k < r.history.size(); ++k)
            EXPECT_LE(r.history[k].diagnostics.ipm->mu_internal,
                      r.history[k - 1].diagnostics.ipm->mu_internal)
                << "row " << k;
        EXPECT_LT((r.x - kHs071Solution).lpNorm<Eigen::Infinity>(), 1e-6);
    }
}

// Under ipm.primal_divergence_test the stationarity and complementarity divergence thresholds take
// no part at their defaults (1e15); a smaller value the caller sets still ends the solve.
TEST(IpmDefaultSearch, ACallersDivergenceThresholdIsHonoured) {
    IpmOptions o;
    o.termination.divergence_stationarity_tol = o.termination.acceptable_stationarity_tol;
    const IpmResult r = solve_hs071(o);
    EXPECT_EQ(r.status, hven::SolveStatus::kDiverging) << r.message;
    const IpmResult plain = solve_hs071(IpmOptions{});
    EXPECT_EQ(plain.status, hven::SolveStatus::kOptimal) << plain.message;
}

// The dense and the sparse arm take the same search to the same point.
TEST(IpmDefaultSearch, TheDenseAndSparseArmsReachTheSameMinimizer) {
    IpmOptions dense;
    dense.linear.dense_policy = hven::linear::DensePolicy::kAlways;
    IpmOptions sparse;
    sparse.linear.dense_policy = hven::linear::DensePolicy::kNever;
    const IpmResult d = solve_hs071(dense);
    const IpmResult s = solve_hs071(sparse);
    ASSERT_EQ(d.status, hven::SolveStatus::kOptimal) << d.message;
    ASSERT_EQ(s.status, hven::SolveStatus::kOptimal) << s.message;
    EXPECT_GT(d.counters.dense_factorizations, 0);
    EXPECT_EQ(s.counters.dense_factorizations, 0);
    EXPECT_LT((d.x - s.x).lpNorm<Eigen::Infinity>(), 1e-7);
    EXPECT_LT((d.x - kHs071Solution).lpNorm<Eigen::Infinity>(), 1e-6);
}

// The funnel, the merit test and restoration off run with the default keys.
TEST(IpmDefaultSearch, TheOtherAcceptanceModesAndRestorationOffSolve) {
    struct Arm {
        const char *name;
        IpmOptions o;
    };
    std::vector<Arm> arms;
    arms.push_back({"funnel", {}});
    arms.back().o.advanced.acceptance_mode = hven::IpmAcceptanceMode::kFunnel;
    arms.push_back({"merit", {}});
    arms.back().o.advanced.acceptance_mode = hven::IpmAcceptanceMode::kMerit;
    arms.push_back({"restoration off", {}});
    arms.back().o.advanced.restoration_mode = hven::IpmRestorationMode::kOff;
    arms.push_back({"proximal restoration", {}});
    arms.back().o.advanced.restoration_mode = hven::IpmRestorationMode::kProximalSwitch;
    for (const Arm &arm : arms) {
        SCOPED_TRACE(arm.name);
        ASSERT_NO_THROW(hven::validate(arm.o));
        expect_new_keys(resolved(arm.o), true);
        const IpmResult r = solve_hs071(arm.o);
        EXPECT_EQ(r.status, hven::SolveStatus::kOptimal) << r.message;
        EXPECT_LT((r.x - kHs071Solution).lpNorm<Eigen::Infinity>(), 1e-6);
    }
}

// A warm start from the solution starts at barrier_initial like a cold one (0.1 by default) and
// still takes fewer iterations; a small barrier_initial is the caller's lever (the option's
// documentation says so). The polish extension carries the exit barrier level.
TEST(IpmDefaultSearch, AWarmStartFromTheSolutionConvergesFasterThanCold) {
    IpmOptions o;
    o.common.verbosity = hven::Verbosity::kSilent;
    o.common.threads = 1;
    const auto model =
        hven::detail::make_nlp_program(std::make_shared<hven_model_tests::Hs071Problem>());
    hven::IpmSolver cold_solver(o);
    const IpmResult cold =
        cold_solver.solve(hven::detail::problem_ref(*model), hven_model_tests::hs071_start());
    ASSERT_EQ(cold.status, hven::SolveStatus::kOptimal) << cold.message;
    ASSERT_FALSE(cold.warm_start.empty());
    const hven::WarmExtension *polish = hven::find_ipm_polish(cold.warm_start);
    ASSERT_NE(polish, nullptr);
    const hven::IpmPolishData data = hven::deserialize_ipm_polish(polish->payload);
    EXPECT_GT(data.mu, 0.0);
    EXPECT_TRUE(std::isfinite(data.mu));

    for (const double mu0 : {0.1, 1e-6}) {
        SCOPED_TRACE(mu0);
        IpmOptions w = o;
        w.barrier_initial = mu0;
        hven::IpmSolver warm_solver(w);
        const IpmResult warm =
            warm_solver.solve(hven::detail::problem_ref(*model), cold.x, cold.warm_start);
        ASSERT_EQ(warm.status, hven::SolveStatus::kOptimal) << warm.message;
        EXPECT_LT(warm.iterations, cold.iterations);
        EXPECT_LT((warm.x - cold.x).lpNorm<Eigen::Infinity>(), 1e-6);
    }
}

} // namespace

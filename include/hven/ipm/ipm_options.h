// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

#pragma once

/// @file
/// @brief The interior-point engine's options, as one value.
///
/// `IpmOptions` is an aggregate: write the fields you care about and hand the
/// whole value to the `IpmSolver` constructor or to `set_options()`, which
/// validate it. Either the whole value is accepted or the previous one stays in
/// force.
///
///     IpmOptions o = ipm_preset("filter_l1");
///     o.common.max_iterations = 200;
///     o.common.verbosity = Verbosity::kIterations;
///     IpmSolver solver(o);
///
/// Tiers (docs/stability.md). hven follows semantic versioning. While the version is 0.x, a minor
/// release (0.x -> 0.(x+1)) may contain breaking changes and a patch release may not. From 1.0.0, a
/// breaking change requires a new major version. A BREAKING release is a minor release while hven
/// is 0.x, a major release from 1.0.0. The top-level fields, `common`, `termination` and `linear`
/// are the stable tier: they change only at a breaking release (a patch release may change a
/// default value, declared in the CHANGELOG), and every change is listed in that release's
/// migration guide. `advanced` is the advanced tier (the globalization dispatch,
/// line-search and inertia-correction internals): its fields may change at any breaking release
/// without a deprecation period, and never change in a patch release except a default value
/// declared in the CHANGELOG (the layout is fixed within a patch series).

#include <iosfwd>
#include <limits>
#include <optional>
#include <string_view>
#include <vector>

#include <hven/core/types.h>
#include <hven/ipm/ipm_enums.h>
#include <hven/linear/dense_policy.h>
#include <hven/solver/common_options.h>
#include <hven/solver/experimental_options.h>

/// The interior-point engine's default factorization thread count (`IpmOptions::common.threads`).
/// The CMake target sets it (8) as a usage requirement; this fallback serves a consumer that
/// includes the header without the target.
#ifndef HVEN_DEFAULT_IPM_THREADS
#define HVEN_DEFAULT_IPM_THREADS 8
#endif

namespace hven {

/// @brief The KKT factorization's settings.
///
/// Member comments are generated from `HVEN_IPM_LINEAR_OPTIONS_FIELDS`; edit the table.
struct IpmLinearOptions {
    /// Fill-reducing ordering of the KKT factorization.
    ///
    /// Default `kNestedDissection`.
    IpmOrdering ordering = IpmOrdering::kNestedDissection;
    /// WORK IN PROGRESS — kOneByOne (kTwoByTwo, the default, is not), at this engine's level: never
    /// run in an interior-point solve test, and no interior-point role is established (pending the
    /// IPARM-SURFACE sweep); exercised only at the linear layer.
    /// Pivoting strategy. Pardiso only.
    ///
    /// Default `kTwoByTwo`. Pardiso only.
    IpmPivotStrategy pivot_strategy = IpmPivotStrategy::kTwoByTwo;
    /// Weighted matching. Pardiso only.
    ///
    /// Weighted matching. Default true. Pardiso only.
    bool weighted_matching = true;
    /// Symmetric scaling: helps on some problem classes, degrades convergence on others. Pardiso
    /// only.
    ///
    /// Symmetric scaling. Default false: it helps on some problem classes and
    /// degrades convergence on others. Pardiso only.
    bool matrix_scaling = false;
    /// Pivot perturbation exponent: a pivot below 10^-k times the matrix norm is
    /// perturbed. Default 8. Must be >= 0.
    int pivot_perturbation_exponent = 8;
    /// Iterative refinement steps per solve. Must be 0 on Accelerate, which performs none.
    ///
    /// Iterative refinement steps per solve. Default 0. Must be >= 0, and 0 on
    /// Accelerate, which performs no refinement.
    int max_refinement_steps = 0;
    /// Parallelism of the solve phase. Pardiso only.
    ///
    /// Default `kSequential`. Pardiso only. With weighted matching, a parallel solve with a single
    /// right-hand side was observed to return wrong solutions from 4 threads up on a few matrices,
    /// although the factorization was right; so the default is the serial solve, for several
    /// right-hand sides too. On large systems it
    /// costs time, and `kAdaptivePartitioning` chooses the parallel solve.
    IpmSolveParallelism solve_parallelism = IpmSolveParallelism::kSequential;
    /// Conditional numerical reproducibility: MKL's mode for reproducible factorizations at a fixed
    /// `common.threads`. Pardiso only; requires dense_policy = kNever and ordering =
    /// kNestedDissection.
    ///
    /// Conditional numerical reproducibility: hands MKL the count the factorization runs on
    /// (`common.threads`, at most 6) as its CNR thread count, so it holds at a fixed
    /// thread count and not across thread counts; results repeat across machines only with the
    /// same count. Read when the factorization is configured. Default false. Pardiso
    /// only. Requires `dense_policy = kNever` (the dense arm's LAPACK has no reproducibility
    /// mode) and `ordering = kNestedDissection` (the default).
    bool conditional_reproducibility = false;
    /// Force a fresh symbolic analysis on every solve instead of once per
    /// solver. Numeric refactorizations are unaffected. Default false.
    bool force_analysis = false;
    /// When the dense factorization arm is used: kAuto takes it for a KKT pattern of order n_kkt <=
    /// 167, the sparse backend above.
    ///
    /// When the dense factorization arm is used: `kAuto` (the default):
    /// the dense arm for a KKT pattern of order n_kkt <= 167, the library's
    /// threshold for this engine, the sparse backend above it; `kNever`: the
    /// sparse backend always; or `kAlways`, which allocates 8*n_kkt^2 bytes per
    /// analyzed KKT pattern (see `SymmetricFactor::Options::dense_policy`). The dense arm
    /// runs single-threaded on MKL (Accelerate: its default threading). On the dense arm a singular
    /// KKT factorization is answered by the inertia-correction ladder (delta_c, then a larger
    /// delta_w) and refactored on the dense arm, never handed to the sparse backend
    /// (`DenseSingularPolicy::kReport`).
    hven::linear::DensePolicy dense_policy = hven::linear::DensePolicy::kAuto;
    /// Accelerate's zero (drop) tolerance. Ignored on MKL, validated on every backend.
    ///
    /// Accelerate's zero (drop) tolerance. Default 1e-4 * epsilon. Must be
    /// finite and > 0 on every backend; ignored on MKL.
    double accelerate_zero_tol = 1e-4 * std::numeric_limits<double>::epsilon();
};

/// @brief The termination tests beyond the shared tolerances.
///
/// The convergence tier reads `common.optimality_tol` (KKT and, unless
/// `complementarity_tol` is set, barrier) and `common.feasibility_tol` (equality
/// and inequality). Neither a convergence nor an acceptable tolerance may exceed its divergence
/// tolerance; an acceptable tolerance below its convergence tolerance is legal, and the tier reads
/// the larger of the two. The acceptable
/// tier reports `kAcceptable` after `acceptable_iterations` consecutive iterates inside its four
/// tolerances (or at one such iterate where the solve cannot continue); on a scaled solve
/// (`ipm.gradient_scaling`, or an `objective_scale` other than 1) each of those iterates meets them
/// in the caller's units too.
///
/// Member comments are generated from `HVEN_IPM_TERMINATION_OPTIONS_FIELDS`; edit the table.
struct IpmTerminationOptions {
    /// The barrier (complementarity) convergence tolerance. Unset uses common.optimality_tol.
    ///
    /// The barrier (complementarity) convergence tolerance. Empty (the default)
    /// uses `common.optimality_tol`. An engaged value must be finite and > 0.
    std::optional<double> complementarity_tol;

    /// Consecutive iterates that must sit inside the acceptable tolerances before kAcceptable.
    ///
    /// Consecutive iterates that must all sit inside the acceptable tolerances
    /// before a solve reports `kAcceptable`. Default 15 (Ipopt's acceptable_iter).
    /// Must be >= 1.
    Index acceptable_iterations = 15;
    /// Acceptable-level stationarity (dual infeasibility) tolerance. Default 1e-4.
    ///
    /// Acceptable-level stationarity (dual infeasibility) tolerance. Default 1e-4
    /// (100 times the default optimality_tol, Ipopt's ratio of acceptable_tol to
    /// tol). The options dump and the trace print the value as set; the tier reads
    /// the larger of it and the convergence tolerance `common.optimality_tol`. On a
    /// scaled solve (`ipm.gradient_scaling`, or an `objective_scale` other than 1) an
    /// acceptable iterate meets it in the scaled measure and in the caller's units.
    double acceptable_stationarity_tol = 1.0e-4;
    /// Acceptable-level equality tolerance. Default 1e-4.
    ///
    /// Acceptable-level equality tolerance. Default 1e-4. The options dump and the
    /// trace print the value as set; the tier reads the larger of it and the
    /// convergence tolerance `common.feasibility_tol`. On a scaled solve
    /// (`ipm.gradient_scaling`, or an `objective_scale` other than 1) an acceptable
    /// iterate meets it in the scaled measure and in the caller's units (the equality
    /// rows' violation).
    double acceptable_equality_tol = 1.0e-4;
    /// Acceptable-level inequality tolerance (declared variable bounds included). Default 1e-4.
    ///
    /// Acceptable-level tolerance on the inequality rows and on the violation of the
    /// variable bounds as declared. Default 1e-4. The options dump and the
    /// trace print the value as set; the tier reads the larger of it and the
    /// convergence tolerance `common.feasibility_tol`. On a scaled solve
    /// (`ipm.gradient_scaling`, or an `objective_scale` other than 1) an acceptable
    /// iterate meets it in the scaled measure and in the caller's units (the
    /// inequality rows' violation). An acceptable point may violate each row and
    /// each declared bound by up to that much (1e-4 by default), so a problem whose
    /// constraints conflict by no more can end `acceptable`.
    double acceptable_inequality_tol = 1.0e-4;
    /// Acceptable-level complementarity tolerance. Default 1e-4.
    ///
    /// Acceptable-level complementarity tolerance. Default 1e-4. The options dump and
    /// the trace print the value as set; the tier reads the larger of it and the
    /// convergence tolerance (`complementarity_tol`, else `common.optimality_tol`).
    /// On a scaled solve (`ipm.gradient_scaling`, or an `objective_scale` other than
    /// 1) an acceptable iterate meets it in the scaled measure and in the caller's
    /// units.
    double acceptable_complementarity_tol = 1.0e-4;

    /// Divergence threshold on stationarity.
    ///
    /// Divergence thresholds, one per measure. Default 1e15 each.
    /// Under the experimental `ipm.primal_divergence_test` (on by default since 0.2.1) it
    /// ends a solve only when set below its default. It does not act in a feasibility
    /// phase (`IpmPhase::kSolve`) outside restoration, where no stationarity is measured.
    double divergence_stationarity_tol = 1.0e15;
    /// Divergence threshold on the equality residual.
    ///
    /// Divergence thresholds, one per measure. Default 1e15 each.
    double divergence_equality_tol = 1.0e15;
    /// Divergence threshold on the inequality residual.
    ///
    /// Divergence thresholds, one per measure. Default 1e15 each.
    double divergence_inequality_tol = 1.0e15;
    /// Divergence threshold on complementarity.
    ///
    /// Divergence thresholds, one per measure. Default 1e15 each.
    /// Under the experimental `ipm.primal_divergence_test` (on by default since 0.2.1) it
    /// ends a solve only when set below its default.
    double divergence_complementarity_tol = 1.0e15;
};

/// @brief The interior-point engine's advanced tier.
///
/// THE ADVANCED TIER: these fields may change at any breaking release without a deprecation
/// period, and never change in a patch release except a default value declared in the CHANGELOG
/// (the layout is fixed within a patch series; docs/stability.md). Use `ipm_preset()` for the
/// supported combinations of the first nine.
///
/// Member comments are generated from `HVEN_IPM_ADVANCED_OPTIONS_FIELDS`; edit the table.
struct IpmAdvancedOptions {
    /// EXPERIMENTAL — kFunnel, kMerit and kClassicMerit (kFilter, the default, is not). kFunnel:
    /// corpus parity with the committed-rejected-step hole closed is not established (its per-label
    /// corpus rows are provisional), nor is the funnel-width update form decided (the max form vs
    /// KLV Eq. (13)). kMerit: WORK IN PROGRESS: no solve test in this repository and no corpus
    /// label; its only end-to-end record is the solve counts recorded beside
    /// ipm_preset("merit_l1"), which selects it. kClassicMerit: lost the pre-registered D1
    /// selection; kept because three presets select it -- ipm_preset("classic"), which reproduces
    /// the pre-D1 default a consumer pins, and soc_recovery_l1 and soc_proximal -- as does a bench
    /// corpus leg's pre-D1 pin; retiring it retires or re-bases all three.
    /// Step-acceptance test. kFunnel and kFilter require the monitored barrier governor unless
    /// never_monotone is set.
    ///
    /// Default `kFilter`, which `validate()` requires to run above
    /// `IpmBarrierGovernorMode::kMonitored` unless `never_monotone` is set.
    IpmAcceptanceMode acceptance_mode = IpmAcceptanceMode::kFilter;
    /// WORK IN PROGRESS — both rules ride kMerit, which has no solve test in this repository and no
    /// corpus label. kSinglePenalty's only end-to-end record is the solve counts recorded beside
    /// ipm_preset("merit_l1"), which selects it; kFlexible has no end-to-end record and no
    /// solve-level A/B against kSinglePenalty.
    /// Penalty rule; read only under kMerit.
    ///
    /// Read only under `IpmAcceptanceMode::kMerit`. Default `kSinglePenalty`.
    IpmMeritPenaltyRule merit_penalty_rule = IpmMeritPenaltyRule::kSinglePenalty;
    /// EXPERIMENTAL — kClassicAdaptive (kMonitored, the default, is not): no promotion is sought;
    /// it is kept as the governor of the classic and merit_l1 presets and retires with them.
    /// Barrier-parameter governor.
    ///
    /// Default `kMonitored`.
    /// The default search (the experimental `ipm.monotone_barrier`, on since 0.2.1) runs the
    /// monotone schedule in place of either governor; kClassicAdaptive turns an unset key
    /// off, so that governor runs.
    IpmBarrierGovernorMode barrier_governor_mode = IpmBarrierGovernorMode::kMonitored;
    /// Validation-only: no solve reads it. The consent validate() requires to accept a funnel or
    /// filter test over kClassicAdaptive; refused with kMonitored.
    ///
    /// Validation-only: no solve reads it (beyond `validate()`, only the options
    /// dump prints it and `ipm_preset()` writes it), and setting it changes no
    /// computation of any solve. It is the consent `validate()` requires before it
    /// accepts `acceptance_mode` `kFunnel` or `kFilter` over `kClassicAdaptive`,
    /// a pairing whose barrier update runs free-mode, without the monotone
    /// safeguard -- except inside a nested-l1 restoration episode, where the
    /// solver imposes the monotone update on any governor that lacks its own;
    /// without it that pairing is refused. Under `kMerit` or `kClassicMerit` it
    /// unlocks nothing (the refusal that follows still applies). Set together with
    /// `kMonitored`, which provides the safeguard it opts out of, it is refused,
    /// whatever `acceptance_mode` is. Default false.
    bool never_monotone = false;
    /// EXPERIMENTAL — kProximalSwitch (kL1Nested, the default since 0.2.1, and kOff are not): not
    /// shown to beat or complement kL1Nested.
    /// Restoration strategy.
    ///
    /// Default `kL1Nested` (`kOff` before 0.2.1).
    IpmRestorationMode restoration_mode = IpmRestorationMode::kL1Nested;
    /// EXPERIMENTAL — kProximalRegularization (kClassic, the default, is not): no battery win on a
    /// named problem class, and negative evidence is on record.
    /// Inertia-correction strategy; kClassic assumes the exact Hessian.
    ///
    /// Default `kClassic`. Assumes the exact model Hessian.
    IpmInertiaMode inertia_mode = IpmInertiaMode::kClassic;
    /// Second-order corrections after a first-trial rejection. 0 is off.
    ///
    /// Second-order corrections after a first-trial rejection. Default 4 (Ipopt's
    /// max_soc; 0 before 0.2.1).
    /// Must be >= 0.
    Index max_second_order_corrections = 4;
    /// EXPERIMENTAL — retire candidate of the selectable-strategies audit, kept: its fate is
    /// decided with the v0.2.1 line-search fallback work (the untested-step-after-rejected-trials
    /// defect candidate), not in this pass.
    /// Further backtracking trials once the ladder rejects and SOC is exhausted. 0 is off.
    ///
    /// Further backtracking trials on the same direction once the classic
    /// ladder rejects and SOC is exhausted. Default 0 (off). Must be >= 0. Inert under the
    /// experimental `ipm.line_search_alpha_min` (on by default since 0.2.1).
    Index max_extended_backtracks = 0;
    /// EXPERIMENTAL — no isolated battery win for turning it on.
    /// The watchdog (Chamberlain, Powell, Lemarechal and Pedersen 1982).
    /// Default false.
    bool watchdog = false;

    /// 0 refuses restoration; other values cap its entries per phase only off the default search.
    ///
    /// Default 2. Must be >= 0. Under the default search (`restoration_mode`
    /// kL1Nested with the experimental `ipm.line_search_alpha_min` on) a
    /// restoration that returned to the original problem does not count, and one
    /// that did not return ends the phase: the count is always 0 and every value
    /// >= 1 gives the same solve, which the iteration limit bounds (neither W&B
    /// 2006 nor Ipopt caps the number of restorations). Otherwise (`restoration_mode`
    /// kProximalSwitch, or the key off, as under `acceptance_mode` kClassicMerit)
    /// the restoration entries allowed per PHASE (each `IpmOptions::phases` entry
    /// counts afresh; the SQP's `max_restoration_entries` counts per solve).
    Index max_restoration_entries = 2;
    /// Classic backtracking trials per rejected step. Default 2. Must be >= 0.
    /// Not read under the experimental `ipm.line_search_alpha_min` (on by default since
    /// 0.2.1), which bounds a ladder by its minimum step; read under acceptance_mode
    /// kClassicMerit.
    Index max_line_search_backtracks = 2;
    /// The divisor applied to the step on each backtrack. Default 2. Must be
    /// finite and > 1.
    double backtrack_divisor = 2.0;

    /// WORK IN PROGRESS — kOptimize (kSolveEquations, the default, is not): never run in any solve
    /// test or shipped configuration.
    /// What a kSolve phase iterates on.
    ///
    /// What an `IpmPhase::kSolve` phase iterates on. Default `kSolveEquations`.
    IpmSolvePhaseMode solve_phase_mode = IpmSolvePhaseMode::kSolveEquations;
    /// EXPERIMENTAL — kProbe (kLoqo, the default, is not): its disclosed bound-pair defect (the
    /// predictor's x paired with the current z) is unfixed, and it has no corpus label.
    /// Barrier update in the optimality phase. Default `kLoqo`.
    /// Read by a free-mode governor only: the default search (the experimental
    /// `ipm.monotone_barrier`, on since 0.2.1) has no free mode. kProbe turns an unset
    /// `ipm.monotone_barrier` off, so the probe oracle runs.
    IpmBarrierMode optimize_barrier_mode = IpmBarrierMode::kLoqo;
    /// EXPERIMENTAL — kProbe (kLoqo, the default, is not): its disclosed bound-pair defect (the
    /// predictor's x paired with the current z) is unfixed, and it has no corpus label.
    /// Barrier update in the feasibility phase. Default `kLoqo`.
    /// Read by a free-mode governor only: the default search (the experimental
    /// `ipm.monotone_barrier`, on since 0.2.1) has no free mode. kProbe turns an unset
    /// `ipm.monotone_barrier` off, so the probe oracle runs.
    IpmBarrierMode solve_barrier_mode = IpmBarrierMode::kLoqo;
    /// EXPERIMENTAL — the choice among kAugmentedLagrangian, kLagrangian and kL1 (kNone is not
    /// experimental): it is kClassicMerit's merit selector, kept only with kClassicMerit and
    /// retired with it.
    /// ON THE DEFAULT CONFIGURATION (acceptance_mode kFilter) THE MERIT FUNCTION THIS NAMES IS NOT
    /// READ: only whether it is kNone (no line search) is.
    /// Line search in the optimality phase. kNone takes the full fraction-to-boundary step; which
    /// of the other three is set is read only under acceptance_mode kClassicMerit.
    ///
    /// `kNone` runs no line search and no recovery link, under every acceptance
    /// mode: the step taken is alpha = 1 on the fraction-to-boundary-scaled
    /// direction (also capped after a rollback), marked accepted -- except that a
    /// step solved on a factorization that exhausted inertia correction is still
    /// rejected. `kAugmentedLagrangian`,
    /// `kLagrangian` and `kL1` name the merit function of the classic line search,
    /// which only `IpmAcceptanceMode::kClassicMerit` runs. Under `kFilter` (the
    /// default), `kFunnel` and `kMerit` each of the three runs the same backtracking
    /// line search, judged by the acceptance strategy: choosing among them there
    /// changes nothing. Default `kAugmentedLagrangian`.
    IpmLineSearchMode optimize_line_search_mode = IpmLineSearchMode::kAugmentedLagrangian;
    /// EXPERIMENTAL — the choice among kAugmentedLagrangian, kLagrangian and kL1 (kNone is not
    /// experimental): it is kClassicMerit's merit selector, kept only with kClassicMerit and
    /// retired with it.
    /// ON THE DEFAULT CONFIGURATION THIS OPTION IS NOT READ: the default phases is {kOptimize},
    /// which runs no kSolve phase.
    /// Line search in the feasibility phase. kNone takes the full fraction-to-boundary step; which
    /// of the other three is set is read only under acceptance_mode kClassicMerit.
    ///
    /// `kNone` runs no line search and no recovery link, under every acceptance
    /// mode: the step taken is alpha = 1 on the fraction-to-boundary-scaled
    /// direction (also capped after a rollback), marked accepted -- except that a
    /// step solved on a factorization that exhausted inertia correction is still
    /// rejected. `kAugmentedLagrangian`,
    /// `kLagrangian` and `kL1` name the merit function of the classic line search,
    /// which only `IpmAcceptanceMode::kClassicMerit` runs. Under `kFilter` (the
    /// default), `kFunnel` and `kMerit` each of the three runs the same backtracking
    /// line search, judged by the acceptance strategy: choosing among them there
    /// changes nothing. Default `kNone`.
    IpmLineSearchMode solve_line_search_mode = IpmLineSearchMode::kNone;
    /// WORK IN PROGRESS — kAllMinimum (kEqualityMultipliersPrimal, the default, is not): never run
    /// in any solve test or shipped configuration; no corpus label.
    /// How the step length is shared between primal and multipliers.
    ///
    /// Default `kEqualityMultipliersPrimal`.
    IpmStepLengthRule step_length_rule = IpmStepLengthRule::kEqualityMultipliersPrimal;

    /// The inertia correction's first Hessian shift. Default 1e-5. Must be
    /// finite and > 0.
    /// Not read under the experimental `ipm.published_inertia_correction` (on by default
    /// since 0.2.1) outside inertia_mode kProximalRegularization.
    double inertia_correction_initial = 1.0e-5;
    /// The inertia correction's growth factor.
    ///
    /// Its growth factor. Default 8. Must be finite and > 1.
    /// Not read under the experimental `ipm.published_inertia_correction` (on by default
    /// since 0.2.1) outside inertia_mode kProximalRegularization.
    double inertia_correction_increase = 8.0;
    /// The inertia correction's decay factor between iterations.
    ///
    /// Its decay factor between iterations. Default 0.333333. Must be in (0, 1).
    /// Not read under the experimental `ipm.published_inertia_correction` (on by default
    /// since 0.2.1) outside inertia_mode kProximalRegularization.
    double inertia_correction_decrease = 0.333333;
    /// Correction attempts per factorization. 0 disables the ladder.
    ///
    /// Correction attempts per factorization. Default 15. Must be >= 0; 0
    /// disables the ladder.
    /// Not read under the experimental `ipm.published_inertia_correction` (on by default
    /// since 0.2.1) outside inertia_mode kProximalRegularization.
    Index max_inertia_correction_attempts = 15;
    /// Skip the unperturbed factorization attempt while the last four iterations all needed Hessian
    /// perturbation.
    ///
    /// Skip the unperturbed factorization attempt, past iteration 6 and on 3 of
    /// every 4 iterations, while the last four iterations all needed Hessian
    /// perturbation. Saves a factorization known to fail on a persistently
    /// near-singular problem. Default true.
    /// Not read under the experimental `ipm.published_inertia_correction` (on by default
    /// since 0.2.1) outside inertia_mode kProximalRegularization.
    bool skip_unperturbed_attempts = true;
    /// Reset value for a negative slack. Default 1e-12. Must be finite and > 0.
    /// Read only under the experimental `ipm.slack_reset_rule` 0 or 1 (the default since
    /// 0.2.1 is 2).
    double negative_slack_reset = 1.0e-12;
};

/// @brief Every user-configurable interior-point parameter, as one value.
///
/// Member comments are generated from `HVEN_IPM_OPTIONS_FIELDS`; edit the table.
struct IpmOptions {
    /// The shared options, at this engine's defaults: `max_iterations` 1000 (per
    /// phase) and `threads` HVEN_DEFAULT_IPM_THREADS (must be >= 1).
    CommonOptions common{.max_iterations = 1000, .threads = HVEN_DEFAULT_IPM_THREADS};

    /// The phase sequence, in order. A kSolve after a kOptimize runs only if that phase was not
    /// kOptimal.
    ///
    /// The phase sequence, in order. Default `{kOptimize}`.
    ///
    /// Phases run in order; a `kSolve` that follows a `kOptimize` runs only if
    /// that phase did not report `kOptimal`; a `kOptimize` always runs; every
    /// phase re-initializes from the previous phase's point; a verdict of
    /// `kDiverging` or worse, an interrupt, or a work or time limit ends the
    /// sequence. Must not be empty.
    ///
    /// A `kSolve` phase tests feasibility and not optimality: where it is the last
    /// phase that ran, a `kOptimal` solve is a feasible point, and its multipliers
    /// are not the problem's. It also runs after a `kOptimize` that ended `kAcceptable`: the solve
    /// then ends with its status, which can become `kOptimal`, and at its point, which can be
    /// further from optimal than the one the `kOptimize` had reached.
    /// A `kSolve` phase promises a feasible point to the tolerance and no distance from
    /// the variable bounds: `bound_push` moves the start at solve entry only.
    std::vector<IpmPhase> phases{IpmPhase::kOptimize};

    /// The acceptable and divergence tiers and the complementarity override.
    IpmTerminationOptions termination;

    /// Initial barrier parameter. Must lie in [barrier_min, barrier_max].
    ///
    /// Initial barrier parameter. Default 0.1 (1e-3 before 0.2.1). Must lie in
    /// [`barrier_min`, `barrier_max`]. A warm-started solve starts at it too: a smaller value
    /// suits a warm start near a solution.
    double barrier_initial = 0.1;
    /// Largest barrier parameter.
    ///
    /// Default 100. Must be finite and > 0.
    double barrier_max = 100.0;
    /// Smallest barrier parameter. Must be <= barrier_max.
    ///
    /// Default 1e-12. Must be finite, > 0 and <= `barrier_max`.
    ///
    /// With an objective factor below 1 (`objective_scale` times the factor of
    /// `ipm.gradient_scaling`) the barrier parameter may go below this value, to
    /// 0.5 * min(`common.optimality_tol`, 1e-4 * factor): `kOptimal` needs the
    /// complementarity in the caller's units <= 1e-4 there, which a larger one can
    /// put out of reach. A `kSolve` phase that solves the equations goes below it
    /// only under `ipm.gradient_scaling`. With a factor of 1 or more it holds as set.
    double barrier_min = 1.0e-12;

    /// Fraction-to-boundary factor. Default 0.99. Must be in (0, 1).
    /// Under the experimental `ipm.monotone_barrier` (on by default since 0.2.1) the factor
    /// is max(fraction_to_boundary, 1 - mu) (Waechter-Biegler 2006 Eq. (8)).
    double fraction_to_boundary = 0.99;
    /// Absolute interior push of a bounded variable at solve entry, bound_push * max(1, |bound|);
    /// also the floor on an inequality row's initial slack.
    ///
    /// Absolute interior push of a bounded variable at solve entry:
    /// `bound_push * max(1, |bound|)`; also the floor on an inequality row's
    /// initial slack. Default 1e-3. Must be finite and > 0.
    ///
    /// Near zero the push is absolute: a variable of size 1e-4 with its bound at 0 starts 1e-3
    /// from it (with two bounds, at most `bound_interval_push * (upper - lower)`). Give very
    /// small variables a unit that fits them.
    double bound_push = 1.0e-3;
    /// Relative push of a two-sided variable, capped at bound_interval_push * (upper - lower).
    ///
    /// Relative push of a two-sided variable, capped at
    /// `bound_interval_push * (upper - lower)`. Default 1e-2. Must be in
    /// (0, 0.5).
    double bound_interval_push = 1.0e-2;

    /// How a variable with equal bounds is treated.
    ///
    /// Default `kMakeParameter`. Read once per solve.
    IpmFixedVariableTreatment fixed_variable_treatment = IpmFixedVariableTreatment::kMakeParameter;
    /// Every finite variable bound moves outward by this factor times max(1, |bound|), at most by
    /// min(1e-4, common.feasibility_tol), before the solve. 0 records bounds verbatim; kRelaxBounds
    /// requires > 0.
    ///
    /// Every finite variable bound is moved outward by this factor times
    /// max(1, |bound|) before the solve (Ipopt's bound_relax_factor), but by at
    /// most min(1e-4, common.feasibility_tol) whatever the factor; 0 records bounds
    /// verbatim. The result's status, feasibility and bound multipliers refer to
    /// the declared bounds. Read once per solve. Default 1e-8. Must be in
    /// [0, 1e-2].
    double bound_relax_factor = 1.0e-8;

    /// Objective scale factor applied at evaluation. Default 1. Must be finite and
    /// > 0.
    ///
    /// Objective scale factor applied at evaluation. Default 1. Must be finite and
    /// > 0. The tolerances are compared with the scaled problem's measures, whose
    /// stationarity and complementarity carry this factor.
    ///
    /// When it is not 1, `kOptimal` also needs, in the caller's units, stationarity
    /// <= 1, constraint violation <= 1e-4 and complementarity <= 1e-4 (Ipopt's
    /// unscaled termination bounds). These bounds are fixed; they are not your
    /// tolerances. With a factor below 1 an optimal point's stationarity and
    /// complementarity in the caller's units can be as large as
    /// `common.optimality_tol` divided by the factor, up to those bounds. With a
    /// small factor most optimal points pass the bounds and miss your tolerance in
    /// your own units: at factors of 1e-7 and below, 191 of 200 random convex test
    /// problems missed it by more than 10 times. To hold it in your units, multiply
    /// `common.optimality_tol` by the factor, and `termination.complementarity_tol`
    /// too where you set it. `kAcceptable` needs the `termination.acceptable_*_tol`
    /// tolerances in the caller's units too.
    ///
    /// A `kSolve` phase that solves the equations does not carry the objective: its
    /// tests do not read the factor, except under the experimental
    /// `ipm.gradient_scaling`. There the tests in the caller's units run in every
    /// phase, with the phase's stationarity and complementarity divided by the
    /// factor.
    double objective_scale = 1.0;

    /// The KKT factorization.
    IpmLinearOptions linear;

    /// The advanced tier: may change at any breaking release without a deprecation period; never
    /// changes in a patch release.
    IpmAdvancedOptions advanced;

    /// Experimental keys (experimental.): may be added, changed or removed in any release.
    ///
    /// Experimental keys (`experimental.`): options that may be added, changed, given a new
    /// default or removed in any release. Set through `<hven/experimental/options.h>`'s typed
    /// keys or by name; only explicitly set keys are stored. A key of the other engine's scope is
    /// refused by `validate()`. Must stay the last member.
    ExperimentalOptions experimental;
};

/// @brief The barrier (complementarity) tolerance @p o's termination test reads:
///        `termination.complementarity_tol` when set, else `common.optimality_tol`.
inline double effective_complementarity_tol(const IpmOptions &o) noexcept {
    return o.termination.complementarity_tol.value_or(o.common.optimality_tol);
}

/// @brief Validates a whole IpmOptions value.
///
/// Every per-field condition stated on the fields above, the cross-field
/// orderings (`barrier_min <= barrier_initial <= barrier_max`; each convergence
/// tolerance and each acceptable tolerance <= its divergence tolerance), the two
/// governor guards (`kFunnel`/`kFilter` over `kClassicAdaptive` without
/// `never_monotone`; `never_monotone` with `kMonitored`), every enum in range,
/// and the reserved dense-arm values.
///
/// @throws std::invalid_argument naming the first violated setting.
void validate(const IpmOptions &o);

/// @brief Returns a default IpmOptions with a named globalization preset applied.
///
/// Assigns exactly the first nine `advanced` fields (acceptance_mode through
/// watchdog) and leaves every other field at its default.
///
/// @throws std::invalid_argument, listing every valid name, if `name` is unknown.
IpmOptions ipm_preset(std::string_view name);

/// @brief Writes every field of @p o to @p os, one `name = value` line each, in
///        declaration order.
///
/// The format, fixed so that a diff of two dumps is a diff of two configurations:
///  * one `name = value` line per field, `\n`-terminated, no header or footer;
///  * declaration order; a nested struct is flattened with its member name as
///    the prefix (`common.threads`, `linear.ordering`, `advanced.watchdog`);
///  * an enum prints its enumerator name (`kLoqo`);
///  * a double prints at its shortest round-trip form (`1e-06`);
///  * a bool prints `true` / `false`;
///  * an optional prints its value, or `unset` when empty;
///  * `phases` prints as `[kOptimize, kSolve]` on one line.
///
/// Deterministic and side-effect-free: the caller's stream state (flags,
/// precision, width, locale) reaches no byte of the output and is not modified.
/// It does not validate.
void dump_options(const IpmOptions &o, std::ostream &os);

/// @brief Returns @p base prepared for a worker context: one backend thread and
///        silent output. Every other field is carried through untouched.
IpmOptions worker_options(IpmOptions base);

} // namespace hven

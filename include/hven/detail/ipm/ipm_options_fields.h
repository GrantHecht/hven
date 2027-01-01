// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

#pragma once

/// @file
/// @brief The options tables of `IpmOptions` and its nested structs, and `for_each_option`.
///
/// One table per struct, one row per field, in declaration order; see
/// `detail/core/options_registry.h` for the row grammar and the checks. The `doc` strings are each
/// option's complete contract: the generated options reference prints them, and
/// `scripts/sync_header_docs.py` writes them as the member comments in the struct headers.

#include <string>

#include <hven/detail/core/options_registry.h>
#include <hven/detail/ipm/ipm_option_enum_names.h>
#include <hven/detail/solver/common_options_fields.h>
#include <hven/ipm/ipm_options.h>

// clang-format off
#define HVEN_IPM_LINEAR_OPTIONS_FIELDS(X)                                                          \
    X(ordering, r_any(),                                                                           \
      "Fill-reducing ordering of the KKT factorization.\n"                                         \
      "\n"                                                                                         \
      "Default `kNestedDissection`.")                                                              \
    X(pivot_strategy, r_any(),                                                                     \
      "WORK IN PROGRESS — kOneByOne (kTwoByTwo, the default, is not), at this engine's level:"     \
      " never run in an interior-point solve test, and no interior-point role is established "     \
      "(pending the IPARM-SURFACE sweep); exercised only at the linear layer.\n"                   \
      "Pivoting strategy. Pardiso only.\n"                                                         \
      "\n"                                                                                         \
      "Default `kTwoByTwo`. Pardiso only.")                                                        \
    X(weighted_matching, r_any(),                                                                  \
      "Weighted matching. Pardiso only.\n"                                                         \
      "\n"                                                                                         \
      "Weighted matching. Default true. Pardiso only.")                                            \
    X(matrix_scaling, r_any(),                                                                     \
      "Symmetric scaling: helps on some problem classes, degrades convergence on others. "         \
      "Pardiso only.\n"                                                                            \
      "\n"                                                                                         \
      "Symmetric scaling. Default false: it helps on some problem classes and\n"                   \
      "degrades convergence on others. Pardiso only.")                                             \
    X(pivot_perturbation_exponent, r_ge(0.0),                                                      \
      "Pivot perturbation exponent: a pivot below 10^-k times the matrix norm is\n"                \
      "perturbed. Default 8. Must be >= 0.")                                                       \
    X(max_refinement_steps, r_ge(0.0),                                                             \
      "Iterative refinement steps per solve. Must be 0 on Accelerate, which performs none.\n"      \
      "\n"                                                                                         \
      "Iterative refinement steps per solve. Default 0. Must be >= 0, and 0 on\n"                  \
      "Accelerate, which performs no refinement.")                                                 \
    X(solve_parallelism, r_any(),                                                                  \
      "Parallelism of the solve phase. Pardiso only.\n"                                            \
      "\n"                                                                                         \
      "Default `kSequential`. Pardiso only. With weighted matching, a parallel solve with a single\n"\
      "right-hand side was observed to return wrong solutions from 4 threads up on a few matrices,\n"\
      "although the factorization was right; so the default is the serial solve, for several\n"        \
      "right-hand sides too. On large systems it\n"                                                \
      "costs time, and `kAdaptivePartitioning` chooses the parallel solve.")                       \
    X(conditional_reproducibility, r_any(),                                                        \
      "Conditional numerical reproducibility: MKL's mode for reproducible factorizations at a "    \
      "fixed\n"                                                                                    \
      "`common.threads`. Pardiso only; requires dense_policy = kNever and ordering = "             \
      "kNestedDissection.\n"                                                                       \
      "\n"                                                                                         \
      "Conditional numerical reproducibility: hands MKL the count the factorization runs on\n"     \
      "(`common.threads`, at most 6) as its CNR thread count, so it holds at a fixed\n"            \
      "thread count and not across thread counts; results repeat across machines only with the\n"  \
      "same count. Read when the factorization is configured. Default false. Pardiso\n"            \
      "only. Requires `dense_policy = kNever` (the dense arm's LAPACK has no reproducibility\n"    \
      "mode) and `ordering = kNestedDissection` (the default).")                                   \
    X(force_analysis, r_any(),                                                                     \
      "Force a fresh symbolic analysis on every solve instead of once per\n"                       \
      "solver. Numeric refactorizations are unaffected. Default false.")                           \
    X(dense_policy, r_any(),                                                                       \
      "When the dense factorization arm is used: kAuto takes it for a KKT pattern of order "       \
      "n_kkt <= 167, the sparse backend above.\n"                                                  \
      "\n"                                                                                         \
      "When the dense factorization arm is used: `kAuto` (the default):\n"                         \
      "the dense arm for a KKT pattern of order n_kkt <= 167, the library's\n"                     \
      "threshold for this engine, the sparse backend above it; `kNever`: the\n"                    \
      "sparse backend always; or `kAlways`, which allocates 8*n_kkt^2 bytes per\n"                 \
      "analyzed KKT pattern (see `SymmetricFactor::Options::dense_policy`). The dense arm\n"       \
      "runs single-threaded on MKL (Accelerate: its default threading). On the dense arm a "       \
      "singular\n"                                                                                 \
      "KKT factorization is answered by the inertia-correction ladder (delta_c, then a larger\n"   \
      "delta_w) and refactored on the dense arm, never handed to the sparse backend\n"             \
      "(`DenseSingularPolicy::kReport`).")                                                         \
    X(accelerate_zero_tol, r_gt(0.0),                                                              \
      "Accelerate's zero (drop) tolerance. Ignored on MKL, validated on every backend.\n"          \
      "\n"                                                                                         \
      "Accelerate's zero (drop) tolerance. Default 1e-4 * epsilon. Must be\n"                      \
      "finite and > 0 on every backend; ignored on MKL.")

#define HVEN_IPM_TERMINATION_OPTIONS_FIELDS(X)                                                     \
    X(complementarity_tol, r_gt(0.0),                                                              \
      "The barrier (complementarity) convergence tolerance. Unset uses common.optimality_tol.\n"   \
      "\n"                                                                                         \
      "The barrier (complementarity) convergence tolerance. Empty (the default)\n"                 \
      "uses `common.optimality_tol`. An engaged value must be finite and > 0.")                    \
    X(acceptable_iterations, r_ge(1.0),                                                            \
      "Consecutive iterates that must sit inside the acceptable tolerances before "                \
      "kAcceptable.\n"                                                                             \
      "\n"                                                                                         \
      "Consecutive iterates that must all sit inside the acceptable tolerances\n"                  \
      "before a solve reports `kAcceptable`. Default 15 (Ipopt's acceptable_iter).\n"              \
      "Must be >= 1.")                                                                             \
    X(acceptable_stationarity_tol, r_gt(0.0),                                                      \
      "Acceptable-level stationarity (dual infeasibility) tolerance. Default 1e-4.\n"              \
      "\n"                                                                                         \
      "Acceptable-level stationarity (dual infeasibility) tolerance. Default 1e-4\n"               \
      "(100 times the default optimality_tol, Ipopt's ratio of acceptable_tol to\n"               \
      "tol). The options dump and the trace print the value as set; the tier reads\n"              \
      "the larger of it and the convergence tolerance `common.optimality_tol`. On a\n"             \
      "scaled solve (`ipm.gradient_scaling`, or an `objective_scale` other than 1) an\n"           \
      "acceptable iterate meets it in the scaled measure and in the caller's units.")              \
    X(acceptable_equality_tol, r_gt(0.0),                                                          \
      "Acceptable-level equality tolerance. Default 1e-4.\n"                                      \
      "\n"                                                                                         \
      "Acceptable-level equality tolerance. Default 1e-4. The options dump and the\n"              \
      "trace print the value as set; the tier reads the larger of it and the\n"                    \
      "convergence tolerance `common.feasibility_tol`. On a scaled solve\n"                        \
      "(`ipm.gradient_scaling`, or an `objective_scale` other than 1) an acceptable\n"             \
      "iterate meets it in the scaled measure and in the caller's units (the equality\n"           \
      "rows' violation).")                                                                         \
    X(acceptable_inequality_tol, r_gt(0.0),                                                        \
      "Acceptable-level inequality tolerance (declared variable bounds included). Default 1e-4.\n" \
      "\n"                                                                                         \
      "Acceptable-level tolerance on the inequality rows and on the violation of the\n"            \
      "variable bounds as declared. Default 1e-4. The options dump and the\n"                      \
      "trace print the value as set; the tier reads the larger of it and the\n"                    \
      "convergence tolerance `common.feasibility_tol`. On a scaled solve\n"                        \
      "(`ipm.gradient_scaling`, or an `objective_scale` other than 1) an acceptable\n"             \
      "iterate meets it in the scaled measure and in the caller's units (the\n"                    \
      "inequality rows' violation). An acceptable point may violate each row and\n"                \
      "each declared bound by up to that much (1e-4 by default), so a problem whose\n"             \
      "constraints conflict by no more can end `acceptable`.")                                     \
    X(acceptable_complementarity_tol, r_gt(0.0),                                                   \
      "Acceptable-level complementarity tolerance. Default 1e-4.\n"                               \
      "\n"                                                                                         \
      "Acceptable-level complementarity tolerance. Default 1e-4. The options dump and\n"           \
      "the trace print the value as set; the tier reads the larger of it and the\n"                \
      "convergence tolerance (`complementarity_tol`, else `common.optimality_tol`).\n"             \
      "On a scaled solve (`ipm.gradient_scaling`, or an `objective_scale` other than\n"            \
      "1) an acceptable iterate meets it in the scaled measure and in the caller's\n"              \
      "units.")                                                                                    \
    X(divergence_stationarity_tol, r_gt(0.0),                                                      \
      "Divergence threshold on stationarity.\n"                                                    \
      "\n"                                                                                         \
      "Divergence thresholds, one per measure. Default 1e15 each."                                 \
      "\nUnder the experimental `ipm.primal_divergence_test` (on by default since 0.2.1) it\n"     \
      "ends a solve only when set below its default. It does not act in a feasibility\n"           \
      "phase (`IpmPhase::kSolve`) outside restoration, where no stationarity is measured.")        \
    X(divergence_equality_tol, r_gt(0.0),                                                          \
      "Divergence threshold on the equality residual.\n"                                           \
      "\n"                                                                                         \
      "Divergence thresholds, one per measure. Default 1e15 each.")                                \
    X(divergence_inequality_tol, r_gt(0.0),                                                        \
      "Divergence threshold on the inequality residual.\n"                                         \
      "\n"                                                                                         \
      "Divergence thresholds, one per measure. Default 1e15 each.")                                \
    X(divergence_complementarity_tol, r_gt(0.0),                                                   \
      "Divergence threshold on complementarity.\n"                                                 \
      "\n"                                                                                         \
      "Divergence thresholds, one per measure. Default 1e15 each."                                 \
      "\nUnder the experimental `ipm.primal_divergence_test` (on by default since 0.2.1) it\n"     \
      "ends a solve only when set below its default.")

#define HVEN_IPM_ADVANCED_OPTIONS_FIELDS(X)                                                        \
    X(acceptance_mode, r_any(),                                                                    \
      "EXPERIMENTAL — kFunnel, kMerit and kClassicMerit (kFilter, the default, is not). "          \
      "kFunnel: corpus parity with the committed-rejected-step hole closed is not established"     \
      " (its per-label corpus rows are provisional), nor is the funnel-width update form "         \
      "decided (the max form vs KLV Eq. (13)). kMerit: WORK IN PROGRESS: no solve test in this "   \
      "repository and no corpus label; its only end-to-end record is the solve counts recorded "   \
      "beside ipm_preset(\"merit_l1\"), which selects it. kClassicMerit: lost the "                \
      "pre-registered D1 selection; kept because three presets select it -- "                      \
      "ipm_preset(\"classic\"), which reproduces the pre-D1 default a consumer pins, and "         \
      "soc_recovery_l1 and soc_proximal -- as does a bench corpus leg's pre-D1 pin; retiring it "  \
      "retires or re-bases all three.\n"                                                           \
      "Step-acceptance test. kFunnel and kFilter require the monitored barrier governor unless "   \
      "never_monotone is set.\n"                                                                   \
      "\n"                                                                                         \
      "Default `kFilter`, which `validate()` requires to run above\n"                              \
      "`IpmBarrierGovernorMode::kMonitored` unless `never_monotone` is set.")                      \
    X(merit_penalty_rule, r_any(),                                                                 \
      "WORK IN PROGRESS — both rules ride kMerit, which has no solve test in this repository "     \
      "and no corpus label. kSinglePenalty's only end-to-end record is the solve counts recorded " \
      "beside ipm_preset(\"merit_l1\"), which selects it; kFlexible has no end-to-end record and " \
      "no solve-level A/B against kSinglePenalty.\n"                                               \
      "Penalty rule; read only under kMerit.\n"                                                    \
      "\n"                                                                                         \
      "Read only under `IpmAcceptanceMode::kMerit`. Default `kSinglePenalty`.")                    \
    X(barrier_governor_mode, r_any(),                                                              \
      "EXPERIMENTAL — kClassicAdaptive (kMonitored, the default, is not): no promotion is "        \
      "sought; it is kept as the governor of the classic and merit_l1 presets and retires "        \
      "with them.\n"                                                                               \
      "Barrier-parameter governor.\n"                                                              \
      "\n"                                                                                         \
      "Default `kMonitored`."                                                                      \
      "\nThe default search (the experimental `ipm.monotone_barrier`, on since 0.2.1) runs the\n"  \
      "monotone schedule in place of either governor; kClassicAdaptive turns an unset key\n"       \
      "off, so that governor runs.")                                                               \
    X(never_monotone, r_any(),                                                                     \
      "Validation-only: no solve reads it. The consent validate() requires to accept a funnel or " \
      "filter test over kClassicAdaptive; refused with kMonitored.\n"                              \
      "\n"                                                                                         \
      "Validation-only: no solve reads it (beyond `validate()`, only the options\n"                \
      "dump prints it and `ipm_preset()` writes it), and setting it changes no\n"                  \
      "computation of any solve. It is the consent `validate()` requires before it\n"              \
      "accepts `acceptance_mode` `kFunnel` or `kFilter` over `kClassicAdaptive`,\n"                \
      "a pairing whose barrier update runs free-mode, without the monotone\n"                      \
      "safeguard -- except inside a nested-l1 restoration episode, where the\n"                    \
      "solver imposes the monotone update on any governor that lacks its own;\n"                   \
      "without it that pairing is refused. Under `kMerit` or `kClassicMerit` it\n"                 \
      "unlocks nothing (the refusal that follows still applies). Set together with\n"             \
      "`kMonitored`, which provides the safeguard it opts out of, it is refused,\n"               \
      "whatever `acceptance_mode` is. Default false.")                                             \
    X(restoration_mode, r_any(),                                                                   \
      "EXPERIMENTAL — kProximalSwitch (kL1Nested, the default since 0.2.1, and kOff are not): "    \
      "not shown to beat or complement kL1Nested.\n"                                               \
      "Restoration strategy.\n"                                                                    \
      "\n"                                                                                         \
      "Default `kL1Nested` (`kOff` before 0.2.1).")                                                \
    X(inertia_mode, r_any(),                                                                       \
      "EXPERIMENTAL — kProximalRegularization (kClassic, the default, is not): no battery win"     \
      " on a named problem class, and negative evidence is on record.\n"                           \
      "Inertia-correction strategy; kClassic assumes the exact Hessian.\n"                         \
      "\n"                                                                                         \
      "Default `kClassic`. Assumes the exact model Hessian.")                                      \
    X(max_second_order_corrections, r_ge(0.0),                                                     \
      "Second-order corrections after a first-trial rejection. 0 is off.\n"                        \
      "\n"                                                                                         \
      "Second-order corrections after a first-trial rejection. Default 4 (Ipopt's\n"               \
      "max_soc; 0 before 0.2.1).\n"                                                                \
      "Must be >= 0.")                                                                             \
    X(max_extended_backtracks, r_ge(0.0),                                                          \
      "EXPERIMENTAL — retire candidate of the selectable-strategies audit, kept: its fate is "     \
      "decided with the v0.2.1 line-search fallback work (the untested-step-after-rejected-"       \
      "trials defect candidate), not in this pass.\n"                                              \
      "Further backtracking trials once the ladder rejects and SOC is exhausted. 0 is off.\n"      \
      "\n"                                                                                         \
      "Further backtracking trials on the same direction once the classic\n"                       \
      "ladder rejects and SOC is exhausted. Default 0 (off). Must be >= 0."                        \
      " Inert under the experimental `ipm.line_search_alpha_min` (on by default since 0.2.1).")    \
    X(watchdog, r_any(),                                                                           \
      "EXPERIMENTAL — no isolated battery win for turning it on.\n"                                \
      "The watchdog (Chamberlain, Powell, Lemarechal and Pedersen 1982).\n"                        \
      "Default false.")                                                                            \
    X(max_restoration_entries, r_ge(0.0),                                                          \
      "0 refuses restoration; other values cap its entries per phase only off the default search.\n"\
      "\n"                                                                                         \
      "Default 2. Must be >= 0. Under the default search (`restoration_mode`\n"                    \
      "kL1Nested with the experimental `ipm.line_search_alpha_min` on) a\n"                        \
      "restoration that returned to the original problem does not count, and one\n"                \
      "that did not return ends the phase: the count is always 0 and every value\n"                \
      ">= 1 gives the same solve, which the iteration limit bounds (neither W&B\n"                 \
      "2006 nor Ipopt caps the number of restorations). Otherwise (`restoration_mode`\n"           \
      "kProximalSwitch, or the key off, as under `acceptance_mode` kClassicMerit)\n"               \
      "the restoration entries allowed per PHASE (each `IpmOptions::phases` entry\n"               \
      "counts afresh; the SQP's `max_restoration_entries` counts per solve).")                     \
    X(max_line_search_backtracks, r_ge(0.0),                                                       \
      "Classic backtracking trials per rejected step. Default 2. Must be >= 0."                    \
      "\nNot read under the experimental `ipm.line_search_alpha_min` (on by default since\n"       \
      "0.2.1), which bounds a ladder by its minimum step; read under acceptance_mode\n"            \
      "kClassicMerit.")                                                                            \
    X(backtrack_divisor, r_gt(1.0),                                                                \
      "The divisor applied to the step on each backtrack. Default 2. Must be\n"                    \
      "finite and > 1.")                                                                           \
    X(solve_phase_mode, r_any(),                                                                   \
      "WORK IN PROGRESS — kOptimize (kSolveEquations, the default, is not): never run in any "     \
      "solve test or shipped configuration.\n"                                                     \
      "What a kSolve phase iterates on.\n"                                                         \
      "\n"                                                                                         \
      "What an `IpmPhase::kSolve` phase iterates on. Default `kSolveEquations`.")                  \
    X(optimize_barrier_mode, r_any(),                                                              \
      "EXPERIMENTAL — kProbe (kLoqo, the default, is not): its disclosed bound-pair defect "       \
      "(the predictor's x paired with the current z) is unfixed, and it has no corpus label.\n"    \
      "Barrier update in the optimality phase. Default `kLoqo`."                                   \
      "\nRead by a free-mode governor only: the default search (the experimental\n"                \
      "`ipm.monotone_barrier`, on since 0.2.1) has no free mode. kProbe turns an unset\n"          \
      "`ipm.monotone_barrier` off, so the probe oracle runs.")                                     \
    X(solve_barrier_mode, r_any(),                                                                 \
      "EXPERIMENTAL — kProbe (kLoqo, the default, is not): its disclosed bound-pair defect "       \
      "(the predictor's x paired with the current z) is unfixed, and it has no corpus label.\n"    \
      "Barrier update in the feasibility phase. Default `kLoqo`."                                  \
      "\nRead by a free-mode governor only: the default search (the experimental\n"                \
      "`ipm.monotone_barrier`, on since 0.2.1) has no free mode. kProbe turns an unset\n"          \
      "`ipm.monotone_barrier` off, so the probe oracle runs.")                                     \
    X(optimize_line_search_mode, r_any(),                                                          \
      "EXPERIMENTAL — the choice among kAugmentedLagrangian, kLagrangian and kL1 (kNone is "       \
      "not experimental): it is kClassicMerit's merit selector, kept only with kClassicMerit "     \
      "and retired with it.\n"                                                                     \
      "ON THE DEFAULT CONFIGURATION (acceptance_mode kFilter) THE MERIT FUNCTION THIS NAMES IS NOT "\
      "READ: only whether it is kNone (no line search) is.\n"                                      \
      "Line search in the optimality phase. kNone takes the full fraction-to-boundary step; "      \
      "which of the other three is set is read only under acceptance_mode kClassicMerit.\n"        \
      "\n"                                                                                         \
      "`kNone` runs no line search and no recovery link, under every acceptance\n"                 \
      "mode: the step taken is alpha = 1 on the fraction-to-boundary-scaled\n"                     \
      "direction (also capped after a rollback), marked accepted -- except that a\n"               \
      "step solved on a factorization that exhausted inertia correction is still\n"                \
      "rejected. `kAugmentedLagrangian`,\n"                                                        \
      "`kLagrangian` and `kL1` name the merit function of the classic line search,\n"              \
      "which only `IpmAcceptanceMode::kClassicMerit` runs. Under `kFilter` (the\n"                 \
      "default), `kFunnel` and `kMerit` each of the three runs the same backtracking\n"            \
      "line search, judged by the acceptance strategy: choosing among them there\n"                \
      "changes nothing. Default `kAugmentedLagrangian`.")                                          \
    X(solve_line_search_mode, r_any(),                                                             \
      "EXPERIMENTAL — the choice among kAugmentedLagrangian, kLagrangian and kL1 (kNone is "       \
      "not experimental): it is kClassicMerit's merit selector, kept only with kClassicMerit "     \
      "and retired with it.\n"                                                                     \
      "ON THE DEFAULT CONFIGURATION THIS OPTION IS NOT READ: the default phases is {kOptimize}, "   \
      "which runs no kSolve phase.\n"                                                              \
      "Line search in the feasibility phase. kNone takes the full fraction-to-boundary step; "     \
      "which of the other three is set is read only under acceptance_mode kClassicMerit.\n"        \
      "\n"                                                                                         \
      "`kNone` runs no line search and no recovery link, under every acceptance\n"                 \
      "mode: the step taken is alpha = 1 on the fraction-to-boundary-scaled\n"                     \
      "direction (also capped after a rollback), marked accepted -- except that a\n"               \
      "step solved on a factorization that exhausted inertia correction is still\n"                \
      "rejected. `kAugmentedLagrangian`,\n"                                                        \
      "`kLagrangian` and `kL1` name the merit function of the classic line search,\n"              \
      "which only `IpmAcceptanceMode::kClassicMerit` runs. Under `kFilter` (the\n"                 \
      "default), `kFunnel` and `kMerit` each of the three runs the same backtracking\n"            \
      "line search, judged by the acceptance strategy: choosing among them there\n"                \
      "changes nothing. Default `kNone`.")                                                         \
    X(step_length_rule, r_any(),                                                                   \
      "WORK IN PROGRESS — kAllMinimum (kEqualityMultipliersPrimal, the default, is not): "         \
      "never run in any solve test or shipped configuration; no corpus label.\n"                   \
      "How the step length is shared between primal and multipliers.\n"                            \
      "\n"                                                                                         \
      "Default `kEqualityMultipliersPrimal`.")                                                     \
    X(inertia_correction_initial, r_gt(0.0),                                                       \
      "The inertia correction's first Hessian shift. Default 1e-5. Must be\n"                      \
      "finite and > 0."                                                                            \
      "\nNot read under the experimental `ipm.published_inertia_correction` (on by default\n"      \
      "since 0.2.1) outside inertia_mode kProximalRegularization.")                                \
    X(inertia_correction_increase, r_gt(1.0),                                                      \
      "The inertia correction's growth factor.\n"                                                  \
      "\n"                                                                                         \
      "Its growth factor. Default 8. Must be finite and > 1."                                      \
      "\nNot read under the experimental `ipm.published_inertia_correction` (on by default\n"      \
      "since 0.2.1) outside inertia_mode kProximalRegularization.")                                \
    X(inertia_correction_decrease, r_open(0.0, 1.0),                                               \
      "The inertia correction's decay factor between iterations.\n"                                \
      "\n"                                                                                         \
      "Its decay factor between iterations. Default 0.333333. Must be in (0, 1)."                  \
      "\nNot read under the experimental `ipm.published_inertia_correction` (on by default\n"      \
      "since 0.2.1) outside inertia_mode kProximalRegularization.")                                \
    X(max_inertia_correction_attempts, r_ge(0.0),                                                  \
      "Correction attempts per factorization. 0 disables the ladder.\n"                            \
      "\n"                                                                                         \
      "Correction attempts per factorization. Default 15. Must be >= 0; 0\n"                       \
      "disables the ladder."                                                                       \
      "\nNot read under the experimental `ipm.published_inertia_correction` (on by default\n"      \
      "since 0.2.1) outside inertia_mode kProximalRegularization.")                                \
    X(skip_unperturbed_attempts, r_any(),                                                          \
      "Skip the unperturbed factorization attempt while the last four iterations all needed "      \
      "Hessian perturbation.\n"                                                                    \
      "\n"                                                                                         \
      "Skip the unperturbed factorization attempt, past iteration 6 and on 3 of\n"                 \
      "every 4 iterations, while the last four iterations all needed Hessian\n"                    \
      "perturbation. Saves a factorization known to fail on a persistently\n"                      \
      "near-singular problem. Default true."                                                       \
      "\nNot read under the experimental `ipm.published_inertia_correction` (on by default\n"      \
      "since 0.2.1) outside inertia_mode kProximalRegularization.")                                \
    X(negative_slack_reset, r_gt(0.0),                                                             \
      "Reset value for a negative slack. Default 1e-12. Must be finite and > 0."                   \
      "\nRead only under the experimental `ipm.slack_reset_rule` 0 or 1 (the default since\n"      \
      "0.2.1 is 2).")

#define HVEN_IPM_OPTIONS_FIELDS(X, G)                                                              \
    G(common, common, false)                                                                       \
    X(phases, r_text("non-empty; each of kOptimize, kSolve"),                                      \
      "The phase sequence, in order. A kSolve after a kOptimize runs only if that phase was "      \
      "not kOptimal.\n"                                                                            \
      "\n"                                                                                         \
      "The phase sequence, in order. Default `{kOptimize}`.\n"                                     \
      "\n"                                                                                         \
      "Phases run in order; a `kSolve` that follows a `kOptimize` runs only if\n"                  \
      "that phase did not report `kOptimal`; a `kOptimize` always runs; every\n"                   \
      "phase re-initializes from the previous phase's point; a verdict of\n"                       \
      "`kDiverging` or worse, an interrupt, or a work or time limit ends the\n"                    \
      "sequence. Must not be empty.\n"                                                             \
      "\n"                                                                                         \
      "A `kSolve` phase tests feasibility and not optimality: where it is the last\n"              \
      "phase that ran, a `kOptimal` solve is a feasible point, and its multipliers\n"              \
      "are not the problem's. It also runs after a `kOptimize` that ended `kAcceptable`: the solve\n"\
      "then ends with its status, which can become `kOptimal`, and at its point, which can be\n"   \
      "further from optimal than the one the `kOptimize` had reached.\n"                           \
      "A `kSolve` phase promises a feasible point to the tolerance and no distance from\n"         \
      "the variable bounds: `bound_push` moves the start at solve entry only.")                    \
    G(termination, ipm_termination, false)                                                         \
    X(barrier_initial, r_gt(0.0),                                                                  \
      "Initial barrier parameter. Must lie in [barrier_min, barrier_max].\n"                       \
      "\n"                                                                                         \
      "Initial barrier parameter. Default 0.1 (1e-3 before 0.2.1). Must lie in\n"                  \
      "[`barrier_min`, `barrier_max`]. A warm-started solve starts at it too: a smaller value\n"   \
      "suits a warm start near a solution.")                                                       \
    X(barrier_max, r_gt(0.0),                                                                      \
      "Largest barrier parameter.\n"                                                               \
      "\n"                                                                                         \
      "Default 100. Must be finite and > 0.")                                                      \
    X(barrier_min, r_gt(0.0),                                                                      \
      "Smallest barrier parameter. Must be <= barrier_max.\n"                                      \
      "\n"                                                                                         \
      "Default 1e-12. Must be finite, > 0 and <= `barrier_max`.\n"                                 \
      "\n"                                                                                         \
      "With an objective factor below 1 (`objective_scale` times the factor of\n"                  \
      "`ipm.gradient_scaling`) the barrier parameter may go below this value, to\n"                \
      "0.5 * min(`common.optimality_tol`, 1e-4 * factor): `kOptimal` needs the\n"                  \
      "complementarity in the caller's units <= 1e-4 there, which a larger one can\n"              \
      "put out of reach. A `kSolve` phase that solves the equations goes below it\n"               \
      "only under `ipm.gradient_scaling`. With a factor of 1 or more it holds as set.")            \
    X(fraction_to_boundary, r_open(0.0, 1.0),                                                      \
      "Fraction-to-boundary factor. Default 0.99. Must be in (0, 1)."                              \
      "\nUnder the experimental `ipm.monotone_barrier` (on by default since 0.2.1) the factor\n"   \
      "is max(fraction_to_boundary, 1 - mu) (Waechter-Biegler 2006 Eq. (8)).")                     \
    X(bound_push, r_gt(0.0),                                                                       \
      "Absolute interior push of a bounded variable at solve entry, bound_push * max(1, "          \
      "|bound|); also the floor on an inequality row's initial slack.\n"                           \
      "\n"                                                                                         \
      "Absolute interior push of a bounded variable at solve entry:\n"                             \
      "`bound_push * max(1, |bound|)`; also the floor on an inequality row's\n"                    \
      "initial slack. Default 1e-3. Must be finite and > 0.\n"                                     \
      "\n"                                                                                         \
      "Near zero the push is absolute: a variable of size 1e-4 with its bound at 0 starts 1e-3\n" \
      "from it (with two bounds, at most `bound_interval_push * (upper - lower)`). Give very\n"   \
      "small variables a unit that fits them.")                                                    \
    X(bound_interval_push, r_open(0.0, 0.5),                                                       \
      "Relative push of a two-sided variable, capped at bound_interval_push * (upper - "           \
      "lower).\n"                                                                                  \
      "\n"                                                                                         \
      "Relative push of a two-sided variable, capped at\n"                                         \
      "`bound_interval_push * (upper - lower)`. Default 1e-2. Must be in\n"                        \
      "(0, 0.5).")                                                                                 \
    X(fixed_variable_treatment, r_any(),                                                           \
      "How a variable with equal bounds is treated.\n"                                             \
      "\n"                                                                                         \
      "Default `kMakeParameter`. Read once per solve.")                                            \
    X(bound_relax_factor, r_closed(0.0, 0.01),                                                     \
      "Every finite variable bound moves outward by this factor times max(1, |bound|), at most by "\
      "min(1e-4, common.feasibility_tol), before the solve. 0 records bounds verbatim; "           \
      "kRelaxBounds requires > 0.\n"                                                               \
      "\n"                                                                                         \
      "Every finite variable bound is moved outward by this factor times\n"                        \
      "max(1, |bound|) before the solve (Ipopt's bound_relax_factor), but by at\n"                 \
      "most min(1e-4, common.feasibility_tol) whatever the factor; 0 records bounds\n"             \
      "verbatim. The result's status, feasibility and bound multipliers refer to\n"                \
      "the declared bounds. Read once per solve. Default 1e-8. Must be in\n"                       \
      "[0, 1e-2].")                                                                                \
    X(objective_scale, r_gt(0.0),                                                                  \
      "Objective scale factor applied at evaluation. Default 1. Must be finite and\n"              \
      "> 0.\n"                                                                                     \
      "\n"                                                                                         \
      "Objective scale factor applied at evaluation. Default 1. Must be finite and\n"              \
      "> 0. The tolerances are compared with the scaled problem's measures, whose\n"               \
      "stationarity and complementarity carry this factor.\n"                                      \
      "\n"                                                                                         \
      "When it is not 1, `kOptimal` also needs, in the caller's units, stationarity\n"             \
      "<= 1, constraint violation <= 1e-4 and complementarity <= 1e-4 (Ipopt's\n"                  \
      "unscaled termination bounds). These bounds are fixed; they are not your\n"                  \
      "tolerances. With a factor below 1 an optimal point's stationarity and\n"                    \
      "complementarity in the caller's units can be as large as\n"                                 \
      "`common.optimality_tol` divided by the factor, up to those bounds. With a\n"                \
      "small factor most optimal points pass the bounds and miss your tolerance in\n"              \
      "your own units: at factors of 1e-7 and below, 191 of 200 random convex test\n"              \
      "problems missed it by more than 10 times. To hold it in your units, multiply\n"             \
      "`common.optimality_tol` by the factor, and `termination.complementarity_tol`\n"             \
      "too where you set it. `kAcceptable` needs the `termination.acceptable_*_tol`\n"             \
      "tolerances in the caller's units too.\n"                                                    \
      "\n"                                                                                         \
      "A `kSolve` phase that solves the equations does not carry the objective: its\n"             \
      "tests do not read the factor, except under the experimental\n"                              \
      "`ipm.gradient_scaling`. There the tests in the caller's units run in every\n"               \
      "phase, with the phase's stationarity and complementarity divided by the\n"                  \
      "factor.")                                                                                   \
    G(linear, ipm_linear, false)                                                                   \
    G(advanced, ipm_advanced, true)                                                                \
    X(experimental, r_any(),                                                                       \
      "Experimental keys (experimental.): may be added, changed or removed in any release.\n"      \
      "\n"                                                                                         \
      "Experimental keys (`experimental.`): options that may be added, changed, given a new\n"     \
      "default or removed in any release. Set through `<hven/experimental/options.h>`'s typed\n"   \
      "keys or by name; only explicitly set keys are stored. A key of the other engine's scope "   \
      "is\n"                                                                                       \
      "refused by `validate()`. Must stay the last member.")
// clang-format on

namespace hven::detail {

template <class S, class F> void visit_ipm_linear(S &o, const OptionCtx &c, F &f) {
    constexpr std::string_view owner = "IpmLinearOptions";
#define X(m, r, d) f(OptionMeta{c.prefix, #m, d, (r), c.advanced, owner}, o.m);
    HVEN_IPM_LINEAR_OPTIONS_FIELDS(X)
#undef X
}

template <class S, class F> void visit_ipm_termination(S &o, const OptionCtx &c, F &f) {
    constexpr std::string_view owner = "IpmTerminationOptions";
#define X(m, r, d) f(OptionMeta{c.prefix, #m, d, (r), c.advanced, owner}, o.m);
    HVEN_IPM_TERMINATION_OPTIONS_FIELDS(X)
#undef X
}

template <class S, class F> void visit_ipm_advanced(S &o, const OptionCtx &c, F &f) {
    constexpr std::string_view owner = "IpmAdvancedOptions";
#define X(m, r, d) f(OptionMeta{c.prefix, #m, d, (r), c.advanced, owner}, o.m);
    HVEN_IPM_ADVANCED_OPTIONS_FIELDS(X)
#undef X
}

/// @brief Calls `f(const OptionMeta &, T &value)` for every field of @p o, in declaration order, a
///        nested struct flattened under its member name (`common.`, `linear.`, `advanced.`).
///
/// Typed access, for the dump, the metadata and the bindings; there is no string-to-field setter.
/// @p o may be const.
template <class S, class F>
    requires std::is_same_v<std::remove_const_t<S>, hven::IpmOptions>
void for_each_option(S &o, F &&f) {
    constexpr std::string_view owner = "IpmOptions";
    const OptionCtx root{"", OptionEngine::kIpm, false};
#define X(m, r, d) f(OptionMeta{root.prefix, #m, d, (r), root.advanced, owner}, o.m);
#define G(m, t, adv)                                                                               \
    {                                                                                              \
        const std::string p = std::string(root.prefix) + #m + ".";                                 \
        visit_##t(o.m, OptionCtx{p, root.engine, root.advanced || (adv)}, f);                      \
    }
    HVEN_IPM_OPTIONS_FIELDS(X, G)
#undef G
#undef X
}

} // namespace hven::detail

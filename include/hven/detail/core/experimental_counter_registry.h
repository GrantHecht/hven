// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

#pragma once

/// @file
/// @brief The experimental counters' registry (library-internal): the storage slot, owner, layers
///        and contract of every live counter, the tombstones of removed and graduated ones, the
///        library's slot accessor and the activation pass.
///
/// Identity (id, name) lives in <hven/experimental/counter_list.h> and nowhere else; everything
/// else about a counter lives here and nowhere else. Slot numbers never leave the library: no
/// public header, dump, trace or docs page carries one, so a breaking release (docs/stability.md)
/// may re-lay them.
///
/// Row: `X(id, slot, owner, layers, "since", "doc")`
///   - slot: the counter's index in `ExperimentalCounters`' store; never reused before 1.0;
///   - owner: the id of the `bool` experimental option whose EFFECTIVE value switches the
///     counter on, or 0 for "no owner" (switched on by every solve of its layers);
///   - layers: the solver layers whose stores carry it (`kCounterLayerQp` for the per-QP-solve
///     `QpCounters`, `kCounterLayerSqp` for `SqpCounters`, which a QP counter also carries through
///     the folds, `kCounterLayerIpm` for `IpmCounters`);
///   - doc: the complete user contract; the counters reference prints it.
///
/// Tombstone row: `X(id, Tag, "name", kind, "in", "replacement or remaining behaviour")`, kind one
/// of kRemoved, kGraduated (a counter cannot be retyped). Never deleted before 1.0.

#include <array>
#include <cstddef>
#include <cstdint>
#include <string_view>
#include <type_traits>

#include <hven/core/experimental_counters.h>
#include <hven/core/types.h>
#include <hven/detail/core/experimental_registry.h>
#include <hven/experimental/counter_list.h>
#include <hven/experimental/option_list.h>

namespace hven::detail {

/// The solver layers a counter's store belongs to (the registry's `layers` column).
inline constexpr std::uint8_t kCounterLayerQp = 1;
inline constexpr std::uint8_t kCounterLayerSqp = 2;
inline constexpr std::uint8_t kCounterLayerIpm = 4;
/// A layer no engine activates: only a test's explicit activation call writes its counters.
inline constexpr std::uint8_t kCounterLayerTest = 8;
/// Added to a layer: no activation writes the counter; its owner code marks it written when it has
/// something to write, so a solve on which that never happens reports what it reported before.
inline constexpr std::uint8_t kCounterLayerOnUse = 16;

} // namespace hven::detail

// clang-format off
// The 26 stationarity-witness counters (M8 QPC-S), owned by qp.stationarity_witness_reading
// (id 1), on the QP layer and, through the folds, the SQP layer. Slots 0-25. Then the six
// exact-face-step counters (walk-degen, row-accuracy), owned by qp.converged_refinement (id 2),
// on the same layers. Slots 26-31.
#define HVEN_EXPERIMENTAL_COUNTERS(X)                                                              \
    X(1u, 0, 1u, ::hven::detail::kCounterLayerQp | ::hven::detail::kCounterLayerSqp, "0.2.0", \
      "--- the tier partition ---\n" \
      "\n" \
      "Column-local stationarity test passed at the exported multipliers; no search.") \
    X(2u, 1, 1u, ::hven::detail::kCounterLayerQp | ::hven::detail::kCounterLayerSqp, "0.2.0", \
      "--- the tier partition ---\n" \
      "\n" \
      "A multiplier vector found whose from-scratch residual meets every free column's\n" \
      "threshold, with no floor.") \
    X(3u, 2, 1u, ::hven::detail::kCounterLayerQp | ::hven::detail::kCounterLayerSqp, "0.2.0", \
      "--- the tier partition ---\n" \
      "\n" \
      "A vector found that passes only under the column-local witness rounding floor.") \
    X(4u, 3, 1u, ::hven::detail::kCounterLayerQp | ::hven::detail::kCounterLayerSqp, "0.2.0", \
      "--- the tier partition ---\n" \
      "\n" \
      "Passes only under the diagnostic component floor, bucketed by the rounding multiple\n" \
      "required: (1e2, 1e4], (1e4, 1e8], (1e8, 1e16], and above 1e16 or unbounded. Never a " \
      "pass.") \
    X(5u, 4, 1u, ::hven::detail::kCounterLayerQp | ::hven::detail::kCounterLayerSqp, "0.2.0", \
      "--- the tier partition ---\n" \
      "\n" \
      "Passes only under the diagnostic component floor, bucketed by the rounding multiple\n" \
      "required: (1e2, 1e4], (1e4, 1e8], (1e8, 1e16], and above 1e16 or unbounded. Never a " \
      "pass.") \
    X(6u, 5, 1u, ::hven::detail::kCounterLayerQp | ::hven::detail::kCounterLayerSqp, "0.2.0", \
      "--- the tier partition ---\n" \
      "\n" \
      "Passes only under the diagnostic component floor, bucketed by the rounding multiple\n" \
      "required: (1e2, 1e4], (1e4, 1e8], (1e8, 1e16], and above 1e16 or unbounded. Never a " \
      "pass.") \
    X(7u, 6, 1u, ::hven::detail::kCounterLayerQp | ::hven::detail::kCounterLayerSqp, "0.2.0", \
      "--- the tier partition ---\n" \
      "\n" \
      "Passes only under the diagnostic component floor, bucketed by the rounding multiple\n" \
      "required: (1e2, 1e4], (1e4, 1e8], (1e8, 1e16], and above 1e16 or unbounded. Never a " \
      "pass.") \
    X(8u, 7, 1u, ::hven::detail::kCounterLayerQp | ::hven::detail::kCounterLayerSqp, "0.2.0", \
      "--- the tier partition ---\n" \
      "\n" \
      "Refusals with no working row in the failing component (no multiplier can help).") \
    X(9u, 8, 1u, ::hven::detail::kCounterLayerQp | ::hven::detail::kCounterLayerSqp, "0.2.0", \
      "--- the tier partition ---\n" \
      "\n" \
      "Every other refusal.") \
    X(10u, 9, 1u, ::hven::detail::kCounterLayerQp | ::hven::detail::kCounterLayerSqp, "0.2.0", \
      "--- the tier partition ---\n" \
      "\n" \
      "Component too large for the dense search (N > 1500); never a pass.") \
    X(11u, 10, 1u, ::hven::detail::kCounterLayerQp | ::hven::detail::kCounterLayerSqp, "0.2.0", \
      "--- the tier partition ---\n" \
      "\n" \
      "A non-finite input or iterate, or a failed factorization or solve; never a pass.") \
    X(12u, 11, 1u, ::hven::detail::kCounterLayerQp | ::hven::detail::kCounterLayerSqp, "0.2.0", \
      "--- witness readings (exact and floor tiers only) ---") \
    X(13u, 12, 1u, ::hven::detail::kCounterLayerQp | ::hven::detail::kCounterLayerSqp, "0.2.0", \
      "--- witness readings (exact and floor tiers only) ---") \
    X(14u, 13, 1u, ::hven::detail::kCounterLayerQp | ::hven::detail::kCounterLayerSqp, "0.2.0", \
      "--- witness readings (exact and floor tiers only) ---") \
    X(15u, 14, 1u, ::hven::detail::kCounterLayerQp | ::hven::detail::kCounterLayerSqp, "0.2.0", \
      "--- scale-floor readings (every certified exit) ---") \
    X(16u, 15, 1u, ::hven::detail::kCounterLayerQp | ::hven::detail::kCounterLayerSqp, "0.2.0", \
      "--- scale-floor readings (every certified exit) ---") \
    X(17u, 16, 1u, ::hven::detail::kCounterLayerQp | ::hven::detail::kCounterLayerSqp, "0.2.0", \
      "--- scale-floor readings (every certified exit) ---") \
    X(18u, 17, 1u, ::hven::detail::kCounterLayerQp | ::hven::detail::kCounterLayerSqp, "0.2.0", \
      "--- scale-floor readings (every certified exit) ---") \
    X(19u, 18, 1u, ::hven::detail::kCounterLayerQp | ::hven::detail::kCounterLayerSqp, "0.2.0", \
      "--- cost ---\n" \
      "\n" \
      "Dense factorizations the search spent.") \
    X(20u, 19, 1u, ::hven::detail::kCounterLayerQp | ::hven::detail::kCounterLayerSqp, "0.2.0", \
      "--- cost ---\n" \
      "\n" \
      "Sum of ceil(N^3 / 3) over those factorizations.") \
    X(21u, 20, 1u, ::hven::detail::kCounterLayerQp | ::hven::detail::kCounterLayerSqp, "0.2.0", \
      "--- amendments (semantics defined by the reading that writes them) ---\n" \
      "\n" \
      "Read verdicts, incremented at the call site independently of the tiers, so the tier\n" \
      "partition can be audited against it.") \
    X(22u, 21, 1u, ::hven::detail::kCounterLayerQp | ::hven::detail::kCounterLayerSqp, "0.2.0", \
      "--- amendments (semantics defined by the reading that writes them) ---\n" \
      "\n" \
      "Read verdicts, incremented at the call site independently of the tiers, so the tier\n" \
      "partition can be audited against it.") \
    X(23u, 22, 1u, ::hven::detail::kCounterLayerQp | ::hven::detail::kCounterLayerSqp, "0.2.0", \
      "--- amendments (semantics defined by the reading that writes them) ---\n" \
      "\n" \
      "Read verdicts, incremented at the call site independently of the tiers, so the tier\n" \
      "partition can be audited against it.") \
    X(24u, 23, 1u, ::hven::detail::kCounterLayerQp | ::hven::detail::kCounterLayerSqp, "0.2.0", \
      "--- amendments (semantics defined by the reading that writes them) ---\n" \
      "\n" \
      "Read verdicts, incremented at the call site independently of the tiers, so the tier\n" \
      "partition can be audited against it.") \
    X(25u, 24, 1u, ::hven::detail::kCounterLayerQp | ::hven::detail::kCounterLayerSqp, "0.2.0", \
      "--- amendments (semantics defined by the reading that writes them) ---\n" \
      "\n" \
      "Reading-internal contract violations (never a pass).") \
    X(26u, 25, 1u, ::hven::detail::kCounterLayerQp | ::hven::detail::kCounterLayerSqp, "0.2.0", \
      "--- the exit data-half reading (AMENDMENT-QPCS-M8 section 3; appended last) ---\n" \
      "\n" \
      "Readings whose EXPORTED point and multipliers fail the certificate's data half\n" \
      "(non-enforcing: m8 enforces no data half). Not a tier and not a term of `clean`;\n" \
      "<= witness_reads - witness_contract_errors.") \
    X(27u, 26, 2u, ::hven::detail::kCounterLayerQp | ::hven::detail::kCounterLayerSqp, "0.2.0", \
      "walk-degen: add-site dead ends (no admissible member, no verified blocker certificate) " \
      "at an iterate with a structural row violation that the ROW HALF'S CERTIFICATE " \
      "(QpEngine::verify_terminal_farkas, the terminal classification's own) proves infeasible: " \
      "each exits kInfeasible instead of kNumericalError. Under exact face steps an infeasible " \
      "working face is met at the add site, not at the terminal classification. Owned by " \
      "qp.converged_refinement: written only when it is set.") \
    X(28u, 27, 2u, ::hven::detail::kCounterLayerQp | ::hven::detail::kCounterLayerSqp, "0.2.0", \
      "walk-degen: such dead ends whose certificate did NOT verify (they end kNumericalError). " \
      "(The one-step fallback's two counters, `one_step_fallbacks` and " \
      "`one_step_fallback_verdicts`, were removed with it.) Owned by qp.converged_refinement: " \
      "written only when it is set.") \
    X(29u, 28, 2u, ::hven::detail::kCounterLayerQp | ::hven::detail::kCounterLayerSqp, "0.2.0", \
      "walk-degen: THE VERIFIED PROBE (walk_engine.h, section 4b) -- zero-multiplier probe " \
      "drops whose reduced face read a trusted kWrong but carried no VERIFIED direction of " \
      "negative curvature (the saddle exit's search found none): restored as a kOk probe is. " \
      "Owned by qp.converged_refinement: written only when it is set.") \
    X(30u, 29, 2u, ::hven::detail::kCounterLayerQp | ::hven::detail::kCounterLayerSqp, "0.2.0", \
      "walk-degen: THE ASCENT SADDLE RIDE (walk_engine.h, section 4c) -- passes whose ordinary " \
      "step was a verified ascent on a kWrong face the ascent guard's footprint branch " \
      "declined, where the face's verified negative-curvature direction was ridden instead. " \
      "Owned by qp.converged_refinement: written only when it is set.") \
    X(31u, 30, 2u, ::hven::detail::kCounterLayerQp | ::hven::detail::kCounterLayerSqp, "0.2.0", \
      "walk-degen: THE ASCENT REFUSAL (walk_engine.h, section 4c) -- the same pass with no " \
      "verified direction to ride: the ascent is not taken and the solve ends kNumericalError. " \
      "Owned by qp.converged_refinement: written only when it is set.") \
    X(32u, 31, 2u, ::hven::detail::kCounterLayerQp | ::hven::detail::kCounterLayerSqp, "0.2.0", \
      "row-accuracy: THE ROW-ACCURACY CAP (walk_engine.h, Degeneracy) -- would-be kOptimal " \
      "exits at which the mandatory rows' l1 residual exceeded " \
      "QpSolveOverrides::row_accuracy_cap and opened the terminal polish as a row-triggered " \
      "entry (whether or not the polish then adopted). Counted only with a finite cap " \
      "(QpSolveOverrides::row_accuracy_cap). Owned by qp.converged_refinement: written only " \
      "when it is set.") \
    X(33u, 32, 0u, ::hven::detail::kCounterLayerIpm, "0.2.1", \
      "Interior-point line search: steps committed although no trial of the iteration's ladder " \
      "was accepted and no recovery link resolved the rejection -- the step one division below " \
      "the last rejected trial, never evaluated by the acceptance test (the v0.2.0 default " \
      "fallback). Unowned: written by every interior-point solve. Always 0 with " \
      "ipm.line_search_alpha_min set.") \
    X(34u, 33, 0u, ::hven::detail::kCounterLayerIpm, "0.2.1", \
      "Interior-point line search: main-step ladders that ended with no accepted trial " \
      "(whatever followed: a recovery link, restoration, the untested commit, or a stop). " \
      "Second-order-correction and extended-backtracking ladders are not counted. Unowned: " \
      "written by every interior-point solve.") \
    X(35u, 34, 0u, ::hven::detail::kCounterLayerIpm, "0.2.1", \
      "Interior-point line search: trials of the main-step ladder whose point was evaluated or " \
      "whose evaluation was attempted (an un-evaluable trial counts), summed over the solve. " \
      "Second-order-correction and extended-backtracking trials are not counted. Unowned: " \
      "written by every interior-point solve.") \
    X(36u, 35, 7u, ::hven::detail::kCounterLayerIpm, "0.2.1", \
      "Interior-point line search: main-step ladders that ended because the next trial step " \
      "fell below alpha_min (as opposed to the ladder's bound of 100 trials, which binds only " \
      "for a backtrack divisor below about 1.32). Owned by ipm.line_search_alpha_min: written " \
      "only when it is set.") \
    X(37u, 36, 7u, ::hven::detail::kCounterLayerIpm, "0.2.1", \
      "Interior-point line search: exhausted ladders nothing could resolve, so the step was " \
      "not committed and the phase stopped (as kAcceptable at an acceptable iterate, else as " \
      "kStalled). Owned by ipm.line_search_alpha_min: written only when it is set.") \
    X(38u, 37, 7u, ::hven::detail::kCounterLayerIpm, "0.2.1", \
      "Interior-point line search: tiny steps taken (Waechter-Biegler 2006 Sec. 3.9): the search " \
      "direction was below 10 machine epsilon relative to the iterate in every primal " \
      "component, so the full step was taken once its point evaluated, without the acceptance " \
      "test. A published exception to never committing an untested step. Owned by " \
      "ipm.line_search_alpha_min: written only when it is set.") \
    X(39u, 38, 7u, ::hven::detail::kCounterLayerIpm, "0.2.1", \
      "Interior-point line search: watchdog relaxed steps taken (Waechter-Biegler 2006 Sec. 3.2, " \
      "Case II): the first, evaluated trial committed although the acceptance test rejected " \
      "it. A published exception to never committing a rejected step. Owned by " \
      "ipm.line_search_alpha_min: written only when it is set.") \
    X(40u, 39, 7u, ::hven::detail::kCounterLayerIpm, "0.2.1", \
      "Interior-point line search: soft feasibility pre-stage steps taken (Waechter-Biegler 2006 " \
      "Sec. 3.3.2, Algorithm KKT Error Reduction): the first, evaluated trial committed on the " \
      "primal-dual error test although the acceptance test rejected it. A published exception " \
      "to never committing a rejected step. Owned by ipm.line_search_alpha_min: written only " \
      "when it is set.") \
    X(41u, 40, 8u, ::hven::detail::kCounterLayerIpm, "0.2.1", \
      "Interior-point filter: free-mode iterations at which the filter held stored (phi, theta) " \
      "pairs and discarded them before the line search, because their barrier objectives belong " \
      "to earlier barrier parameters (Nocedal-Waechter-Waltz 2009 Sec. 5). Owned by " \
      "ipm.acceptance_reset_on_free_mu: written only when it is set.") \
    X(42u, 41, 9u, ::hven::detail::kCounterLayerIpm, "0.2.1", \
      "Interior-point KKT: curvature tests run (Chiang & Zavala 2016 Eq. (28)) on a direction " \
      "solved on a factorization the inertia test accepted while it reported perturbed pivots, " \
      "or no perturbed-pivot count at all; a re-solved direction is tested again. Owned by " \
      "ipm.perturbed_pivot_curvature_test: written only when it is set.") \
    X(43u, 42, 9u, ::hven::detail::kCounterLayerIpm, "0.2.1", \
      "Interior-point KKT: curvature tests failed (each raised delta_w through the inertia " \
      "ladder and re-solved until delta_w passes 1e20; with ipm.published_inertia_correction " \
      "false: at most advanced.max_inertia_correction_attempts times; past that refused the " \
      "step). Owned by ipm.perturbed_pivot_curvature_test: written only when it is set.") \
    X(44u, 43, 9u, ::hven::detail::kCounterLayerIpm, "0.2.1", \
      "Interior-point KKT: the curvature tests of ipm.curvature_tests that ran because the " \
      "backend reported no perturbed-pivot count (Apple Accelerate), not a positive one. Owned " \
      "by ipm.perturbed_pivot_curvature_test: written only when it is set.") \
    X(45u, 44, 7u, ::hven::detail::kCounterLayerIpm, "0.2.1", \
      "Interior-point line search: second-order corrections accepted (Waechter-Biegler 2006 " \
      "A-5.5 to A-5.9), run right after the main ladder's first trial is rejected; each " \
      "replaced that iteration's step and no shorter trial ran. Attempts are counted by " \
      "soc_steps. Owned by ipm.line_search_alpha_min: written only when it is set.") \
    X(46u, 45, 25u, ::hven::detail::kCounterLayerIpm, "0.2.1", \
      "Interior-point KKT: iterative-refinement solves run on step solves of the sparse KKT " \
      "factorization (Waechter-Biegler 2006 Sec. 3.10). Owned by ipm.step_residual_test: " \
      "written only when it is set.") \
    X(47u, 46, 25u, ::hven::detail::kCounterLayerIpm, "0.2.1", \
      "Interior-point KKT: step solves whose residual ratio stayed above 1e-5 after refinement, " \
      "each answered by a fresh analysis of the KKT matrix, the inertia correction on it and a " \
      "re-solve. Owned by ipm.step_residual_test: written only when it is set.") \
    X(48u, 47, 0u, ::hven::detail::kCounterLayerSqp, "0.2.2", \
      "SQP trial points that are not the bitwise sum x + p of the iterate and the subproblem's " \
      "step: the step was projected onto the variable box around x (each coordinate clamped to " \
      "[l - x, u - x]), or a coordinate of x + p rounded outside its bound and was set to the " \
      "bound. Every trial the driver evaluates and commits (the main step, the second-order " \
      "correction, a failed subproblem's step, zero steps, restoration's own trials) lies " \
      "inside the bounds exactly; 0 means every trial was x + p unchanged. Also counts a " \
      "restoration hand-back point that had to be moved onto the bounds (none is expected). " \
      "Summed over restoration's sub-solves. Unowned: written by every SQP solve.") \
    X(49u, 48, 0u, ::hven::detail::kCounterLayerSqp, "0.2.2", \
      "The largest relative change the projection of sqp.box_projected_steps made to a step, " \
      "||p - p'||_inf / ||p||_inf, in units of machine epsilon (2^-52), rounded up: 0 when no " \
      "step was clamped (a rounding-only move onto a bound changes no step), at most 2^52 " \
      "(about 4.5e15, the whole step) from an iterate inside its bounds. The maximum over the " \
      "solve and its restoration sub-solves. Unowned: written by every SQP solve.") \
    X(50u, 49, 0u, ::hven::detail::kCounterLayerSqp, "0.2.2", \
      "SQP subproblem answers refused because the projection onto the variable box turned a " \
      "step above the no-motion tolerance into a zero step (its outward components sat at " \
      "coordinates already on their bounds) and the convergence test failed at the iterate " \
      "with the answer's multipliers: a main subproblem's answer is taken as a failed " \
      "subproblem with its projected step and routed as one; an elastic answer at a violation " \
      "within the feasibility tolerance as an exhausted elastic ladder. An answer whose " \
      "multipliers pass that test is not refused and not counted: it is committed as a zero " \
      "step (the iterate itself), and the next iteration ordinarily ends the solve converged (exceptions: an " \
      "equality-basis hand-off, a warm-start watchdog restore, an interrupt). Summed over " \
      "restoration's sub-solves. Unowned: written by every SQP solve.") \
    X(51u, 50, 0u, ::hven::detail::kCounterLayerSqp, "0.2.2", \
      "Steps the box projection reduced to a zero step whose multipliers passed the " \
      "convergence test at the iterate; committed as a zero step at the iterate itself. Summed " \
      "over restoration's sub-solves. Unowned: written by every SQP solve.") \
    X(52u, 51, 0u, ::hven::detail::kCounterLayerSqp | ::hven::detail::kCounterLayerOnUse, "0.2.3", \
      "SQP solves ended stalled because a main QP subproblem came up again, every input equal " \
      "bit for bit, with no step judged since it was first asked, also after one was solved " \
      "once more with nothing kept from earlier ones. " \
      "Summed over restoration's sub-solves. Unowned: written only where it is not 0.") \
    X(53u, 52, 0u, ::hven::detail::kCounterLayerSqp | ::hven::detail::kCounterLayerOnUse, "0.2.3", \
      "The longest list of main QP subproblems held since a judged step, which the driver " \
      "compares the next one with; 2 or more, a list of one is not counted. The maximum over " \
      "the solve and its restoration sub-solves. Unowned: written only where it is not 0.") \
    X(54u, 53, 0u, ::hven::detail::kCounterLayerSqp | ::hven::detail::kCounterLayerOnUse, "0.2.3", \
      "Least-squares estimates of the multipliers made because x stood (an unjudged step left it " \
      "unchanged, or a QP subproblem came up again) and only the stationarity failed; at most " \
      "one per point. Summed over restoration's sub-solves. Unowned: written only where not 0.") \
    X(55u, 54, 0u, ::hven::detail::kCounterLayerSqp | ::hven::detail::kCounterLayerOnUse, "0.2.3", \
      "Those estimates that were adopted because the whole convergence test passes at them: the " \
      "solve ends optimal there. Summed over restoration's sub-solves. Unowned: written only " \
      "where not 0.")
#define HVEN_EXPERIMENTAL_REMOVED_COUNTERS(X) /* empty at v0.2.0 */

#if defined(HVEN_TESTING)
// TEST-ONLY ROWS (docs/testing.md, "the registry probe"): compiled only into the HVEN_TESTING
// recompile of the library, never into a production object. They take the TOP slots, so no
// production slot is ever shadowed. `test.probe_counter_live` is written only by a test's
// explicit activation; `test.probe_counter_owned` is owned by `test.probe` (default false);
// `qp.test_probe_counter` by `qp.test_probe_counting` (default false), on the QP and SQP layers.
#define HVEN_DETAIL_EXPERIMENTAL_TEST_COUNTER_KEYS(X)                                              \
    X(ProbeCounterLive,  4294967270u, "test.probe_counter_live")                                   \
    X(ProbeCounterOwned, 4294967271u, "test.probe_counter_owned")                                  \
    X(QpProbeCounter,    4294967272u, "qp.test_probe_counter")
#define HVEN_DETAIL_EXPERIMENTAL_TEST_COUNTERS(X)                                                  \
    X(4294967270u, 127, 0u, ::hven::detail::kCounterLayerTest, "0.2.0",                            \
      "An unowned counter no engine writes (tests only).")                                         \
    X(4294967271u, 126, 4294967295u, ::hven::detail::kCounterLayerSqp, "0.2.0",                    \
      "A counter owned by test.probe (tests only).")                                               \
    X(4294967272u, 125, 4294967288u,                                                               \
      ::hven::detail::kCounterLayerQp | ::hven::detail::kCounterLayerSqp, "0.2.1",                 \
      "A QP-layer counter owned by qp.test_probe_counting (tests only).")
#define HVEN_DETAIL_EXPERIMENTAL_TEST_REMOVED_COUNTERS(X)                                          \
    X(4294967273u, ProbeCounterRemoved, "test.probe_counter_removed", kRemoved, "0.2.1",           \
      "removed; nothing counts it")
#else
#define HVEN_DETAIL_EXPERIMENTAL_TEST_COUNTER_KEYS(X)
#define HVEN_DETAIL_EXPERIMENTAL_TEST_COUNTERS(X)
#define HVEN_DETAIL_EXPERIMENTAL_TEST_REMOVED_COUNTERS(X)
#endif
// clang-format on

namespace hven::detail {

/// One live counter: its identity joined with its registry row.
struct ExperimentalCounterRow {
    std::uint32_t id;
    std::string_view tag;
    std::string_view name;
    std::size_t slot;
    std::uint32_t owner;
    std::uint8_t layers;
    std::string_view since;
    std::string_view doc;
};

/// One removed or graduated counter.
struct ExperimentalCounterTombstone {
    std::uint32_t id;
    std::string_view tag;
    std::string_view name;
    ExperimentalTombstoneKind kind;
    std::string_view removed_in;
    std::string_view replacement;
};

namespace counter_registry {

struct Identity {
    std::uint32_t id;
    std::string_view tag;
    std::string_view name;
};
#define HVEN_DETAIL_COUNTER_IDENTITY_ROW(T, i, n) Identity{i, #T, n},
inline constexpr Identity kIdentity[] = {
    Identity{0, "", ""}, // sentinel: keeps the array non-empty
    HVEN_EXPERIMENTAL_COUNTER_KEYS(HVEN_DETAIL_COUNTER_IDENTITY_ROW)
        HVEN_DETAIL_EXPERIMENTAL_TEST_COUNTER_KEYS(HVEN_DETAIL_COUNTER_IDENTITY_ROW)};
#undef HVEN_DETAIL_COUNTER_IDENTITY_ROW

struct Meta {
    std::uint32_t id;
    std::size_t slot;
    std::uint32_t owner;
    std::uint8_t layers;
    std::string_view since;
    std::string_view doc;
};
#define HVEN_DETAIL_COUNTER_META_ROW(i, s, o, l, since, doc)                                       \
    Meta{i, s, o, static_cast<std::uint8_t>(l), since, doc},
inline constexpr Meta kMeta[] = {
    Meta{0, 0, 0, 0, "", ""}, // sentinel
    HVEN_EXPERIMENTAL_COUNTERS(HVEN_DETAIL_COUNTER_META_ROW)
        HVEN_DETAIL_EXPERIMENTAL_TEST_COUNTERS(HVEN_DETAIL_COUNTER_META_ROW)};
#undef HVEN_DETAIL_COUNTER_META_ROW

// The option identities an owner id is checked against.
struct OptionIdentity {
    std::uint32_t id;
    std::string_view name;
    bool is_bool;
};
#define HVEN_DETAIL_COUNTER_OPTION_ROW(T, i, n, Ty) OptionIdentity{i, n, std::is_same_v<Ty, bool>},
inline constexpr OptionIdentity kOptions[] = {
    OptionIdentity{0, "", false}, // sentinel
    HVEN_EXPERIMENTAL_OPTION_KEYS(HVEN_DETAIL_COUNTER_OPTION_ROW)
        HVEN_DETAIL_EXPERIMENTAL_TEST_KEYS(HVEN_DETAIL_COUNTER_OPTION_ROW)};
#undef HVEN_DETAIL_COUNTER_OPTION_ROW

constexpr const Meta *find_meta(std::uint32_t id) {
    for (std::size_t k = 1; k < std::size(kMeta); ++k)
        if (kMeta[k].id == id)
            return &kMeta[k];
    return nullptr;
}

constexpr std::string_view layer_word(std::string_view name) {
    const std::size_t dot = name.find('.');
    return dot == std::string_view::npos ? std::string_view{} : name.substr(0, dot + 1);
}

} // namespace counter_registry

#define HVEN_DETAIL_COUNTER_TOMBSTONE_ROW(i, T, n, k, in, repl)                                    \
    ExperimentalCounterTombstone{i, #T, n, ExperimentalTombstoneKind::k, in, repl},
/// Every tombstone, after a sentinel at [0].
inline constexpr ExperimentalCounterTombstone kExperimentalCounterTombstones[] = {
    ExperimentalCounterTombstone{0, "", "", ExperimentalTombstoneKind::kRemoved, "", ""},
    HVEN_EXPERIMENTAL_REMOVED_COUNTERS(HVEN_DETAIL_COUNTER_TOMBSTONE_ROW)
        HVEN_DETAIL_EXPERIMENTAL_TEST_REMOVED_COUNTERS(HVEN_DETAIL_COUNTER_TOMBSTONE_ROW)};
#undef HVEN_DETAIL_COUNTER_TOMBSTONE_ROW
inline constexpr std::size_t kExperimentalCounterTombstoneCount =
    std::size(kExperimentalCounterTombstones) - 1;

/// The joined live table, ascending by id, after a sentinel at [0].
inline constexpr auto kExperimentalCounterRows = [] {
    constexpr std::size_t n = std::size(counter_registry::kIdentity);
    std::array<ExperimentalCounterRow, n> rows{};
    for (std::size_t k = 1; k < n; ++k) {
        const counter_registry::Identity &c = counter_registry::kIdentity[k];
        const counter_registry::Meta *m = counter_registry::find_meta(c.id);
        rows[k] = m == nullptr
                      ? ExperimentalCounterRow{c.id, c.tag, c.name, kExperimentalCounterSlots,
                                               0,    0,     "",     ""}
                      : ExperimentalCounterRow{c.id,     c.tag,     c.name,   m->slot,
                                               m->owner, m->layers, m->since, m->doc};
    }
    for (std::size_t a = 1; a < n; ++a) // ascending by id (insertion sort: constexpr, tiny)
        for (std::size_t b = a; b > 1 && rows[b - 1].id > rows[b].id; --b) {
            const ExperimentalCounterRow t = rows[b];
            rows[b] = rows[b - 1];
            rows[b - 1] = t;
        }
    return rows;
}();
inline constexpr std::size_t kExperimentalCounterCount = std::size(kExperimentalCounterRows) - 1;

/// The registry's consistency rules; a violation fails the build with the rule's message.
constexpr bool experimental_counter_registry_consistent() {
    using namespace counter_registry;
    // Identity and metadata are one-to-one.
    if (std::size(kMeta) != std::size(kIdentity))
        return false;
    for (std::size_t k = 1; k < std::size(kExperimentalCounterRows); ++k) {
        const ExperimentalCounterRow &r = kExperimentalCounterRows[k];
        if (r.slot >= kExperimentalCounterSlots || r.layers == 0 || r.id == 0)
            return false;
        for (std::size_t j = 1; j < k; ++j)
            if (kExperimentalCounterRows[j].id == r.id ||
                kExperimentalCounterRows[j].slot == r.slot ||
                kExperimentalCounterRows[j].name == r.name)
                return false;
        for (std::size_t t = 1; t <= kExperimentalCounterTombstoneCount; ++t)
            if (kExperimentalCounterTombstones[t].id == r.id)
                return false;
        if (r.owner != 0) {
            const OptionIdentity *o = nullptr;
            for (std::size_t j = 1; j < std::size(kOptions); ++j)
                if (kOptions[j].id == r.owner)
                    o = &kOptions[j];
            // The owner is a live bool key, and its layer prefix is the counter's.
            if (o == nullptr || !o->is_bool || layer_word(o->name) != layer_word(r.name))
                return false;
        }
    }
    for (std::size_t t = 1; t <= kExperimentalCounterTombstoneCount; ++t) {
        if (kExperimentalCounterTombstones[t].kind == ExperimentalTombstoneKind::kRetyped)
            return false;
        for (std::size_t u = 1; u < t; ++u)
            if (kExperimentalCounterTombstones[u].id == kExperimentalCounterTombstones[t].id)
                return false;
    }
    return true;
}
static_assert(experimental_counter_registry_consistent(),
              "the experimental counter registry is inconsistent: every counter needs exactly one "
              "metadata row, a distinct id, name and slot below kExperimentalCounterSlots, a "
              "non-empty layer set, an owner that is 0 or a live bool option key of the "
              "counter's own layer prefix, and no tombstoned id; a counter tombstone is never "
              "kRetyped");

/// The live counter with id @p id, or nullptr.
constexpr const ExperimentalCounterRow *find_experimental_counter(std::uint32_t id) {
    for (std::size_t k = 1; k < std::size(kExperimentalCounterRows); ++k)
        if (kExperimentalCounterRows[k].id == id)
            return &kExperimentalCounterRows[k];
    return nullptr;
}

/// The slot of the live counter @p id (a constant expression at every hot-path use).
consteval std::size_t experimental_counter_slot(std::uint32_t id) {
    const ExperimentalCounterRow *r = find_experimental_counter(id);
    if (r == nullptr)
        throw "experimental_counter_slot: no live counter has this id";
    return r->slot;
}

/// The library's access to the store's storage.
/// `kExpSlot<Tag>`: the slot of every live counter, for the hot path's `exp_slot(store, k)`.
#define HVEN_DETAIL_COUNTER_SLOT_CONSTANT(T, i, n)                                                 \
    inline constexpr std::size_t kExpSlot##T = experimental_counter_slot(i);
HVEN_EXPERIMENTAL_COUNTER_KEYS(HVEN_DETAIL_COUNTER_SLOT_CONSTANT)
#undef HVEN_DETAIL_COUNTER_SLOT_CONSTANT

struct ExperimentalCounterAccess {
    static Index &slot(ExperimentalCounters &s, std::size_t k) { return s.slots_[k]; }
    static Index slot(const ExperimentalCounters &s, std::size_t k) { return s.slots_[k]; }
    static bool is_written(const ExperimentalCounters &s, std::size_t k) {
        return ((s.written_bits_[k / 64] >> (k % 64)) & 1u) != 0;
    }
    static void mark_written(ExperimentalCounters &s, std::size_t k) {
        s.written_bits_[k / 64] |= std::uint64_t{1} << (k % 64);
    }
};

/// The hot-path increment target: `exp_slot(c.diagnostics.experimental, kSlot)++`.
inline Index &exp_slot(ExperimentalCounters &s, std::size_t k) {
    return ExperimentalCounterAccess::slot(s, k);
}

/// True when every slot whose written bit is clear holds 0 (the emission invariant: a counter is
/// incremented only under its owner's guard, so a clear bit means nothing counted).
inline bool experimental_clear_slots_are_zero(const ExperimentalCounters &s) {
    for (std::size_t k = 0; k < kExperimentalCounterSlots; ++k)
        if (!ExperimentalCounterAccess::is_written(s, k) &&
            ExperimentalCounterAccess::slot(s, k) != 0)
            return false;
    return true;
}

/// The activation pass at the start of a solve: sets the written bit of every counter of @p layer
/// that is unowned or whose owner option is effectively true (`owner_on(owner_id)`). The engines
/// call the per-resolved-struct overloads (`activate_experimental_counters`) instead.
template <class OwnerOn>
void activate_experimental_counter_layer(ExperimentalCounters &s, std::uint8_t layer,
                                         const OwnerOn &owner_on) {
    for (std::size_t k = 1; k < std::size(kExperimentalCounterRows); ++k) {
        const ExperimentalCounterRow &r = kExperimentalCounterRows[k];
        if ((r.layers & layer) != 0 && (r.layers & kCounterLayerOnUse) == 0 &&
            (r.owner == 0 || owner_on(r.owner)))
            ExperimentalCounterAccess::mark_written(s, r.slot);
    }
}

/// The effective `bool` value of the option @p id in a resolved struct whose members a metadata
/// table generated (`ROWS(HVEN_DETAIL_EXPERIMENTAL_OWNER_CASE)`); false for any other id.
#define HVEN_DETAIL_EXPERIMENTAL_OWNER_CASE(i, m, def, ab, rg, s, d)                               \
    if (id == (i))                                                                                 \
        return static_cast<bool>(r.m);

} // namespace hven::detail

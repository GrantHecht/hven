// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

#pragma once

/// @file
/// @brief The options tables of `QpOptions` and `IpqpOptions` and their walkers.
///
/// Both structs sit under `SqpOptions` (`qp.` and `advanced.ipqp.`); see
/// `detail/core/options_registry.h` for the row grammar and the checks. The `doc` strings are each
/// option's complete contract: the generated options reference prints them, and
/// `scripts/sync_header_docs.py` writes them as the member comments in the struct headers.

#include <string>

#include <hven/detail/core/options_registry.h>
#include <hven/qp/qp_options.h>
#include <hven/qp/qp_types.h>

// clang-format off
#define HVEN_QP_OPTIONS_FIELDS(X)                                                                  \
    X(primal_regularization, r_ge(0.0),                                                            \
      "Primal regularization magnitude on the (1,1) block of the walk's KKT matrix, centred at "   \
      "the iterate. 0 is a real setting (no regularization).\n"                                    \
      "\n"                                                                                         \
      "Primal regularization magnitude, baked onto the regularized diagonal of\n"                  \
      "K0 by assemble_kkt_core: thickens the (1,1) block so the solved system\n"                   \
      "is formally strictly convex. >= 0 and never NaN; 0 is a REAL SETTING\n"                     \
      "(\"no regularization on this block\"), not a sentinel.\n"                                   \
      "\n"                                                                                         \
      "Not free: its price is a footprint on what the solve can claim\n"                           \
      "(~|g|/primal_regularization bounds how far a free variable can run in ONE STEP\n"           \
      "before it reads as an unbounded artifact — see walk_engine.h's\n"                           \
      "unbounded_artifact_threshold, written in terms of this field).\n"                           \
      "\n"                                                                                         \
      "THE TERM IS CENTRED AT THE ITERATE, not at the origin: the EQP\n"                           \
      "minimises (primal_regularization/2)||x_F - x_k,F||^2 rather than\n"                         \
      "(primal_regularization/2)||x_F||^2 (eqp_solve.h states the system and\n"                    \
      "why). So the bound above is on the STEP, and the engine's runaway guard\n"                  \
      "is asked on the ITERATE and on the ridge scale, not on the step, on every\n"                \
      "moving pass (walk_engine.h section 5). Centring at 0 would bound the\n"                     \
      "absolute size of a free variable on a flat face, but would make the\n"                      \
      "ordinary step ASCEND the objective there.\n"                                                \
      "\n"                                                                                         \
      "Validated at solve start (QpEngine::solve throws std::invalid_argument\n"                   \
      "otherwise): a NaN burned the entire minor budget returning a NaN\n"                         \
      "iterate; a negative produced spurious failures up to a confident\n"                         \
      "kInfeasible on a feasible subproblem.")                                                     \
    X(dual_regularization, r_ge(0.0),                                                              \
      "Dual regularization magnitude on the (2,2) block, so an over-determined working set "       \
      "stays solvable. 0 is a real setting.\n"                                                     \
      "\n"                                                                                         \
      "Dual regularization magnitude, baked onto the regularized (2,2) block so\n"                 \
      "an over-determined working set stays solvable. Same domain, same\n"                         \
      "validation, same 0-is-real caveat as primal_regularization; its footprint is\n"             \
      "dual_regularization*|lambda| on a row residual (walk_engine.h's row_tolerance).")           \
    X(feasibility_tol, r_gt(0.0),                                                                  \
      "The QP's own feasibility tolerance. Its terminal certificate reads rows at 10x and "        \
      "complementarity at 100x it; at the defaults each is at most a tenth of the SQP "            \
      "tolerance it serves. Loosening it weakens the QP's certificates (and the SQP's "            \
      "acceptance bound for an inexact answer, max(certificate tolerance, 0.1 x the SQP "          \
      "tolerance)); the NLP's claims stay guarded by the NLP test, its dual-sign conjunct "        \
      "included. Not validated against the SQP tolerances and not derived from them.")             \
    X(optimality_tol, r_gt(0.0),                                                                   \
      "The QP's own optimality tolerance. The certificate reads stationarity and multiplier "      \
      "signs at 10x it; the same note as `qp.feasibility_tol` applies.")                           \
    X(max_iterations, r_ge(1.0),                                                                   \
      "Minor-iteration cap for one QP solve. Unset derives the cap from the subproblem's size; "   \
      "an engaged value is an absolute cap.\n"                                                     \
      "\n"                                                                                         \
      "Minor-iteration cap for ONE QP solve. Empty (the default) derives the cap\n"                \
      "from the subproblem's own size,\n"                                                          \
      "    max(kQpMaxIterFloor, kQpMaxIterCoeff * (n + mi + #bounded)),\n"                         \
      "see walk_engine.h's detail::effective_qp_max_iter; an engaged value is an\n"                \
      "explicit, absolute cap that wins at any size and must be >= 1.\n"                           \
      "\n"                                                                                         \
      "The derived default exists because the minors one subproblem needs grow\n"                  \
      "with its constraint count, so any fixed constant is eventually below\n"                     \
      "demand. A capped subproblem is an honest failure (QpStatus::kIterationLimit with\n"         \
      "minor_iters == the effective cap); raising the cap only stops refusing\n"                   \
      "subproblems that were going to finish.")                                                    \
    X(max_schur_border_dimension, r_ge(0.0),                                                       \
      "Largest Schur-complement border the walk admits before it refactorizes. 0 refactorizes "    \
      "on every working-set change.")                                                              \
    X(schur_condition_max, r_ge(1.0),                                                              \
      "Ceiling on the Schur border's condition estimate; beyond it the walk refactorizes.")        \
    X(working_set_algebra, r_any(),                                                                \
      "How the walk updates its factorization when the working set changes.")                      \
    X(trust_region_radius, r_ge(0.0, false),                                                       \
      "l-infinity trust-region radius about the solve's start point, fixed for the engine's "      \
      "lifetime. +inf disables it exactly.\n"                                                      \
      "\n"                                                                                         \
      "l-infinity trust-region radius Delta, applied about the SOLVE'S OWN\n"                      \
      "start point x0 (there is no separate configurable center — see\n"                           \
      "walk_engine.h's \"Section 6\"): effective bounds lo_eff = max(lower, x0 -\n"                \
      "Delta), up_eff = min(upper, x0 + Delta) are computed once at the top of\n"                  \
      "solve() and used in place of lower/upper for the rest of that solve.\n"                     \
      "Default +inf disables the feature exactly (lo_eff == lower, up_eff ==\n"                    \
      "upper; the engine takes a path materializing nothing new — see\n"                           \
      "walk_engine.h for the bit-identical claim this default is load-bearing\n"                   \
      "for).\n"                                                                                    \
      "\n"                                                                                         \
      "PER-INSTANCE, CONST: fixed for the lifetime of the owning QpEngine and\n"                   \
      "cannot vary across solve() calls THROUGH THIS FIELD. A caller needing a\n"                  \
      "different radius per call (a shrink-retry loop) uses\n"                                     \
      "detail::QpSolveOverrides::trust_region_radius instead, which never touches this field — "   \
      "so\n"                                                                                       \
      "one QpEngine serves a whole retry loop keeping its hot-start K0/border\n"                   \
      "reuse across it. Unlike primal_regularization/dual_regularization, trust_region_radius "    \
      "never\n"                                                                                    \
      "joins the reuse key: bounds never enter K0.\n"                                              \
      "\n"                                                                                         \
      "Validated at solve start on the same domain as the override: >= 0 or\n"                     \
      "+inf — never negative (it would silently cross lo_eff/up_eff behind an\n"                   \
      "assert a Release build compiles out), never NaN (read as \"disabled\", a\n"                 \
      "meaning only +inf has).")                                                                   \
    X(independent_working_set, r_any(),                                                            \
      "Keep the walk's working set linearly independent. False disables the check.\n"              \
      "\n"                                                                                         \
      "Keep the walk's working set linearly independent (detail/qp/walk/ws_independence.h).\n"     \
      "false disables the independence check.")                                                    \
    X(hessian_known_convex, r_any(),                                                               \
      "Caller assertion that H is positive semidefinite, accepted by the walk's convexity "        \
      "certificate in place of its structural test. Never verified.\n"                             \
      "\n"                                                                                         \
      "CALLER-ASSERTED CONVEXITY. True says \"H is positive semidefinite on all\n"                 \
      "of R^n\", asserted by a caller that built H that way (the quasi-Newton mixed lift, "        \
      "whose\n"                                                                                    \
      "Hessian is PD by construction but not diagonal). The walk's convex certificate\n"           \
      "(walk_engine.h section 4c) accepts it in place of its own structural test\n"                \
      "(detail::hessian_is_nonneg_diagonal); that is the ONE read of this field, and only "        \
      "with\n"                                                                                     \
      "independent_working_set on. Never verified: a false assertion on an indefinite H lets "     \
      "a\n"                                                                                        \
      "first-order point stand where the saddle exit would have searched. The default keeps "      \
      "the\n"                                                                                      \
      "structural test alone, so default-constructed options behave exactly as before.")           \
    X(degeneracy_repair_key, r_any(),                                                              \
      "Order the start repair's candidate pins by a fixed key: snap a Hessian diagonal that is "   \
      "rounding noise next to the Hessian's scale to zero, then index. False orders by the raw "   \
      "diagonal (QPD R1d).\n"                                                                      \
      "\n"                                                                                         \
      "QPD R1d. The temporary-vertex start repair orders its candidate pins by a FIXED key: "      \
      "the\n"                                                                                      \
      "Hessian diagonal with entries within kBandTauD of the Hessian's largest entry snapped "     \
      "to\n"                                                                                       \
      "zero, then the variable index. False keeps the raw most-negative-diagonal order "           \
      "(stable_sort\n"                                                                             \
      "on the diagonal).")                                                                         \
    X(degeneracy_drop_band, r_any(),                                                               \
      "Drop rule: among tied-violation candidates take the first in fixed key order whose "        \
      "angle is within a small band of the largest angle, instead of the first of the largest "    \
      "angle (QPD R1b). False keeps the exact largest-angle rule.\n"                               \
      "\n"                                                                                         \
      "QPD R1b. The drop rule's pick among the in-window candidates (violations within\n"          \
      "kEngineDropTieTol of the worst) is the first, in the fixed key order (rows before "         \
      "bounds,\n"                                                                                  \
      "ascending), whose angle is within kBandEtaD of the largest angle, instead of the first "    \
      "of\n"                                                                                       \
      "the largest angle.")                                                                        \
    X(degeneracy_ratio_band, r_any(),                                                              \
      "Ratio test: two-pass largest-pivot choice among near-tied blockers, the step still the "    \
      "unrelaxed minimum, with an event-cleared closing flag and a lifetime budget (QPD R1a). "    \
      "False is production's single-pass ratio test.\n"                                            \
      "\n"                                                                                         \
      "QPD R1a. The ratio test is two-pass: the first pass is production's scan (the "             \
      "unrelaxed\n"                                                                                \
      "minimum alpha_min and its blocker); the second re-decides WHICH near-tied blocker joins "   \
      "(the\n"                                                                                     \
      "minimum fixed key among those within kBandEta of the largest pivot, near-ties judged by "   \
      "a\n"                                                                                        \
      "column-aware bound band of kBandKappaH * feasibility_tol), the step staying alpha_min. "    \
      "A\n"                                                                                        \
      "re-pick that leaves a residual sets an event-cleared closing flag charged against a "       \
      "lifetime\n"                                                                                 \
      "budget of 2(n + mi) units. Mutually exclusive with degeneracy_perturbation (not a "         \
      "supported\n"                                                                                \
      "combination: QPD-P re-runs the production ratio test on perturbed data).")                  \
    X(degeneracy_exchange_band, r_any(),                                                           \
      "Exchange: keep the minimum-ratio step but choose the leaving member by the fixed key "      \
      "among those whose residual multiplier is within a small band, by pivot (QPD R1c). False "   \
      "is production's rule (most negative multiplier ties).\n"                                    \
      "\n"                                                                                         \
      "QPD R1c. The exchange keeps sigma = sigma_min of the production ratio but changes "         \
      "WHICH\n"                                                                                    \
      "member leaves: among the members whose residual multiplier m - sigma_min v stays "          \
      "within\n"                                                                                   \
      "kBandDeltaM * optimality_tol of zero, the first in the fixed key order whose scaled\n"      \
      "coefficient is within kBandEta of the largest. A leaver that is dropped with a larger\n"    \
      "residual sets the closing flag, tracking the entering member (budgeted as R1a's).")         \
    X(degeneracy_perturbation, r_any(),                                                            \
      "Experimental: lazily relax near-tied blockers by index-keyed shifts and rerun the "         \
      "production ratio test; restore the exact data before any terminal verdict (QPD-P). "        \
      "False is the production walk.\n"                                                            \
      "\n"                                                                                         \
      "QPD-P (experimental). Lazy, index-keyed relaxation of the data: when a ratio test has "     \
      "more\n"                                                                                     \
      "than one near-tied blocker, every tied member not yet activated is relaxed outward by "     \
      "a\n"                                                                                        \
      "Weyl-sequence keyed shift (a few thousandths of feasibility_tol times its scale; "          \
      "bounds\n"                                                                                   \
      "capped by their column), and the ratio test is rerun on the perturbed data with the\n"      \
      "production rule. A KKT point or an infeasibility certificate reached with a shift "         \
      "active\n"                                                                                   \
      "restores the data, pins exactly and resumes with activation off. The arm is R1d plus "      \
      "this\n"                                                                                     \
      "option; it is not combined with degeneracy_ratio_band (R1a's closing flag reads notes "     \
      "of\n"                                                                                       \
      "the ratio test QPD-P re-runs), and the engine resets R1a's note after that re-run.")        \
    X(converged_refinement, r_any(),                                                               \
      "Experimental: every walk EQP solve converges its dual-regularization-free refinement, "     \
      "so the step meets its working rows to the refinement floor. False takes one refinement "    \
      "step (converged only after a release re-admission) and is the production walk.\n"           \
      "\n"                                                                                         \
      "EXPERIMENTAL: exact face steps (walk-degen; walk_engine.h, Degeneracy). Default false: "    \
      "the\n"                                                                                      \
      "walk is then exactly the walk before walk-degen. Every EQP solve of the walk\n"             \
      "converges its mu-free refinement (eqp_solve.h, THE CONVERGED REFINEMENT: the proximal\n"    \
      "target with dual_regularization backed out, primal_regularization kept, no extra\n"         \
      "factorization) instead of taking one step, so the step meets its own working rows to "      \
      "the\n"                                                                                      \
      "refinement floor rather than to dual_regularization * |lambda|. That footprint is what "    \
      "made\n"                                                                                     \
      "constraints IMPLIED by the working set (dependent blockers) block with a nonzero rate "     \
      "and\n"                                                                                      \
      "what let the iterate drift off rows it had met. False is the one-step refinement, "         \
      "converged\n"                                                                                \
      "only from a release re-admission on (the shipped walk before walk-degen). Inert when\n"     \
      "dual_regularization is 0. With it on, the walk also arms THE DEAD-END ROW CERTIFICATE,\n"   \
      "THE VERIFIED PROBE, THE ASCENT SADDLE RIDE / REFUSAL and THE RATE RULE "                    \
      "(walk_engine.h);\n"                                                                         \
      "all are inert with it off. (The one-step fallback walk it used to arm was removed: "        \
      "every\n"                                                                                    \
      "solve is one walk under one minor cap.) MEASURED (docs/notes/\n"                            \
      "2026-12-walk-degenerate-faces.md): together with strict_row_certificate, more correct "     \
      "QP\n"                                                                                       \
      "optima and fewer false ones against independent oracles, but three TRAIN NLP cells the\n"   \
      "default solves are lost (outer-iteration defects, under diagnosis) and large QPs cost\n"    \
      "~1.5-2x; hence off.")                                                                       \
    X(strict_row_certificate, r_any(),                                                             \
      "Experimental: kOptimal's row contract reads a priced working inequality row on both "       \
      "sides, and a contract still past 1x after the gray returns is returned kInexact (reason "   \
      "row_gray) for the caller's acceptance rule instead of certified. False is the one-sided "   \
      "reading and the gray certificate (the production walk).\n"                                  \
      "\n"                                                                                         \
      "EXPERIMENTAL: the strict row certificate (walk-degen; walk_engine.h, Degeneracy). "         \
      "Default\n"                                                                                  \
      "false (the one-sided reading and the gray certificate, as before walk-degen). "             \
      "kOptimal's row\n"                                                                           \
      "contract reads a working inequality row on BOTH sides when its multiplier carries\n"        \
      "stationarity -- lambda_j * max|a_j| above optimality_tol times the stationarity scale, "    \
      "so\n"                                                                                       \
      "that zeroing it would break the KKT-point test -- because a priced row the point is not "   \
      "on\n"                                                                                       \
      "is a complementarity error the one-sided reading cannot see. And a contract still past "    \
      "1x\n"                                                                                       \
      "once the gray returns are spent is NOT certified: the terminal certificate is still "       \
      "read\n"                                                                                     \
      "and the answer returns kInexact with reason row_gray, so the caller's acceptance rule\n"    \
      "decides; optimal_row_gray_exits counts that exit either way (kInexact under this "          \
      "option,\n"                                                                                  \
      "certified without it). False is the one-sided reading and the gray certificate.")           \
    X(stationarity_witness_reading, r_any(),                                                       \
      "Read the stationarity witness at the walk's kOptimal exit and count the outcome in the "    \
      "witness counters. Non-enforcing: status, point and every other counter are unchanged. "     \
      "Off reads nothing.\n"                                                                       \
      "\n"                                                                                         \
      "M8 QPC-S: read the stationarity witness at the walk's kOptimal exit and COUNT the "         \
      "outcome\n"                                                                                  \
      "in QpCounters::diagnostics.witness (core/solver_counters.h). A non-enforcing reading: with this on "    \
      "the\n"                                                                                      \
      "walk reads the exported point once more at every kOptimal exit, writes\n"                   \
      "only `counters.witness`, and returns exactly the status, point, multipliers and every "     \
      "other\n"                                                                                    \
      "counter it returns with this off. The default (false) reads nothing and costs nothing. "    \
      "The\n"                                                                                      \
      "reading is `detail::stationarity_witness_reading` "                                         \
      "(detail/qp/walk/stationarity_witness.h).")

#define HVEN_IPQP_OPTIONS_FIELDS(X)                                                                \
    X(max_iterations, r_ge(1.0),                                                                   \
      "Iteration budget for the tier's Mehrotra loop. Unset derives it from the subproblem's "     \
      "size.\n"                                                                                    \
      "\n"                                                                                         \
      "Iteration budget for the tier's own Mehrotra loop. Empty (the default)\n"                   \
      "derives it from the subproblem's size, as `QpOptions::max_iterations` does. An\n"           \
      "engaged value must be >= 1.")                                                               \
    X(hard_max_iterations, r_ge(1.0),                                                              \
      "The hard cap of last resort, never derived. Per attempt, not per subproblem.\n"             \
      "\n"                                                                                         \
      "The hard cap of LAST RESORT (`IpqpEscape::kBudget`): it fires only when\n"                  \
      "the early-stall detector should have fired first and did not. Unlike\n"                     \
      "`max_iterations` it is never derived, so it must be a genuine, positive\n"                  \
      "iteration count. Default 60. Must be > 0. PER ATTEMPT, not per\n"                           \
      "subproblem: the warm-kill re-bases both caps at the cold restart, so an\n"                  \
      "abandoned attempt may total up to twice this value.")                                       \
    X(max_factorizations, r_ge(1.0),                                                               \
      "Factorization budget for the tier, enforced before every factorization. Unset is 3 "        \
      "times the effective iteration budget.\n"                                                    \
      "\n"                                                                                         \
      "Factorization budget for the tier, enforced BEFORE EVERY factorization --\n"                \
      "ladder rungs and the final inertia read included, not merely once per\n"                    \
      "iteration. Empty (the default) is 3 x the tier's EFFECTIVE ITERATION\n"                     \
      "BUDGET, `min(effective max_iterations, hard_max_iterations)`, so 180 at the\n"              \
      "shipped defaults. An engaged value must be >= 1. PER ATTEMPT, for the\n"                    \
      "reason `hard_max_iterations` is, and every factorization is charged to the\n"               \
      "driver's probe budget either way.")                                                         \
    X(barrier_initial, r_gt(0.0),                                                                  \
      "The cold starting barrier parameter and the ceiling of the warm-restart mu_0 clamp. "       \
      "Must be >= barrier_min.\n"                                                                  \
      "\n"                                                                                         \
      "The cold starting barrier parameter, and the ceiling of the warm-restart\n"                 \
      "clamp `mu_0 = clamp(max(mu_meas, kappa_mu * mu_payload), barrier_min,\n"                    \
      "barrier_initial)` -- a setting in both readings, never overwritten by payload\n"            \
      "evidence, only clamped against it. Default 1e-2, Ruiz-scaled. Must be\n"                    \
      "finite, > 0, and >= `barrier_min`, since the clamp band is otherwise\n"                     \
      "inverted.")                                                                                 \
    X(barrier_min, r_gt(0.0),                                                                      \
      "The floor of the mu_0 clamp and the tier's barrier-decay floor. Must be <= "                \
      "barrier_initial.\n"                                                                         \
      "\n"                                                                                         \
      "The FLOOR of the `mu_0` clamp above, and the tier's own barrier-decay\n"                    \
      "floor thereafter. Default 1e-12, the interior-point engine's own\n"                         \
      "`barrier_min`. Must be finite, > 0, and <= `barrier_initial`.")                             \
    X(primal_regularization_initial,                                                               \
      r_text("finite, in [regularization_min, regularization_max]"),                               \
      "Initial primal regularization rho_0 of the proximal (rho, delta) schedule.\n"               \
      "\n"                                                                                         \
      "The (rho, delta) proximal regularization schedule's INITIAL values:\n"                      \
      "`rho_0 = primal_regularization_initial`, `delta_0 = dual_regularization_initial`.\n"        \
      "`rho`/`delta` themselves enter the regularized KKT matrix's diagonal blocks (`H + rho "     \
      "I` on\n"                                                                                    \
      "the primal block, `-delta I` on each dual block); it is the PROXIMAL CENTERING terms "      \
      "that\n"                                                                                     \
      "enter the right-hand side. Default 8.0 each.\n"                                             \
      "\n"                                                                                         \
      "`primal_regularization_initial` must be finite and lie in `[regularization_min,\n"          \
      "regularization_max]`: the starting value of a quantity the ladder only ever\n"              \
      "moves within that band must itself start inside it.")                                       \
    X(dual_regularization_initial, r_text("finite, in (0, regularization_max]"),                   \
      "Initial dual regularization delta_0 of the (rho, delta) schedule.\n"                        \
      "\n"                                                                                         \
      "The dual-block counterpart of `primal_regularization_initial`, same schedule, on a\n"       \
      "RELAXED band: it need only be finite and in `(0, regularization_max]` --\n"                 \
      "positive, since a non-positive delta would not regularize the dual block\n"                 \
      "at all, and no larger than the ceiling every regularized quantity in this\n"                \
      "schedule shares. Default 8.0.")                                                             \
    X(regularization_min, r_gt(0.0),                                                               \
      "The floor the (rho, delta) ladder's gated decrease may never cross.\n"                      \
      "\n"                                                                                         \
      "The absolute floor the (rho, delta) ladder's GATED decrease may never\n"                    \
      "cross (Cipolla-Gondzio eq. 19). Default 1e-10. Must be finite and > 0.")                    \
    X(regularization_max, r_text("finite, >= regularization_min"),                                 \
      "The ceiling the ladder's inertia-demanded growth may never cross.\n"                        \
      "\n"                                                                                         \
      "The ceiling the (rho, delta) ladder's inertia-demanded growth may\n"                        \
      "never cross; the tier inherits SSN's relative cap-slack exhaustion guard\n"                 \
      "with it. Default 1e6. Must be finite and >= `regularization_min`.")                         \
    X(regularization_decrease, r_open(0.0, 1.0),                                                   \
      "The ladder's gated multiplicative decrease factor.\n"                                       \
      "\n"                                                                                         \
      "The (rho, delta) ladder's GATED decrease factor: applied only after\n"                      \
      "the regularized residuals have contracted by the required amount\n"                         \
      "never unconditionally the way `prox_reg_decay`'s geometric\n"                               \
      "decay is -- this is a fraction the schedule multiplies the current\n"                       \
      "value by, so it must lie strictly inside (0, 1): 0 would collapse the\n"                    \
      "regularization in one gated step and >= 1 would never decrease it.\n"                       \
      "Default 0.1.")                                                                              \
    X(fraction_to_boundary, r_open(0.0, 1.0),                                                      \
      "Fraction-to-boundary parameter both the affine and corrector steps are clipped by.\n"       \
      "\n"                                                                                         \
      "The fraction-to-boundary parameter (`tau`/`bfrac`) both the affine\n"                       \
      "and corrector steps are clipped by. A standard IPM\n"                                       \
      "literature constant, meaningful only strictly inside (0, 1): 0 would\n"                     \
      "permit no step at all and >= 1 would permit stepping onto or past a\n"                      \
      "bound. Default 0.995.")                                                                     \
    X(face_ratio_threshold, r_open(0.0, 1.0),                                                      \
      "The ratio threshold kappa of the face-classification rule (active iff s < kappa z).\n"      \
      "\n"                                                                                         \
      "The RATIO threshold `kappa` of the face-classification rule: row `j` is\n"                  \
      "active iff `s_j < kappa * z_j` and INACTIVE iff `z_j < kappa * s_j` --\n"                   \
      "scale-free by construction, which is the point of a ratio rule over an\n"                   \
      "absolute one. Default 1e-2. Must be finite and STRICTLY inside (0, 1): a\n"                 \
      "non-positive kappa can never classify anything active, and at kappa >= 1\n"                 \
      "the two tests stop being mutually exclusive, leaving no room for the\n"                     \
      "routing chain's UNCERTAIN class.")                                                          \
    X(convergence_slack, r_ge(1.0),                                                                \
      "The barrier phase converges to this multiple of the QP layer's relative tolerances; the "   \
      "exact refinement owns the last decades.\n"                                                  \
      "\n"                                                                                         \
      "The barrier-phase convergence target's SLACK factor: the tier converges to\n"               \
      "`convergence_slack x` the QP layer's own relative tolerances, deliberately LOOSER than "    \
      "the\n"                                                                                      \
      "1e-10 tier-3 exact refinement owns the last two decades of. Default 100. Must be finite "   \
      "and\n"                                                                                      \
      ">= 1 -- a slack below 1 would ask the barrier phase for MORE accuracy than tier 3's "       \
      "own\n"                                                                                      \
      "finish, inverting the division of labor the two-tier design rests on.")                     \
    X(ruiz_equilibration, r_any(),                                                                 \
      "Ruiz equilibration inside the tier, unscaled on export.\n"                                  \
      "Default true. A plain A/B lever; every asserted pin is on unscaled\n"                       \
      "quantities either way.")                                                                    \
    X(warm_repair, r_any(),                                                                        \
      "The warm-seed repair (positivity clamps plus a two-scalar shift) before a warm restart "    \
      "is trusted.\n"                                                                              \
      "\n"                                                                                         \
      "The warm-seed repair: strict-positivity clamps plus the\n"                                  \
      "two-scalar `(delta_p, delta_d)` shift, applied before a warm restart\n"                     \
      "is trusted. Default true. Off disables the repair, never the validation:\n"                 \
      "a seed the repair would have had to fix degrades cold instead,\n"                           \
      "mode-local and visible in the grade.")                                                      \
    X(max_warm_iterations, r_ge(0.0),                                                              \
      "The warm-kill rule's iteration budget: a warm start overrunning it restarts cold once.\n"   \
      "\n"                                                                                         \
      "The warm-kill rule's iteration budget: a warm-started solve overrunning\n"                  \
      "this many iterations is restarted COLD exactly once. The effective budget\n"                \
      "IS CLAMPED at `min(max_warm_iterations, effective max_iterations)`, so a\n"                 \
      "caller-chosen value larger than the solve's own iteration budget can never\n"               \
      "become the binding limit. Default 15. Must be >= 0 (0 is legal: every warm\n"               \
      "restart is killed on its first iteration).")                                                \
    X(barrier_adoption_factor, r_ge(0.0),                                                          \
      "kappa_mu in the mu_0 clamp. 0 disables adoption of the payload's barrier value.\n"          \
      "\n"                                                                                         \
      "`kappa_mu` in the `mu_0` clamp rule: `mu_0 =\n"                                             \
      "clamp(max(mu_meas, barrier_adoption_factor * mu_payload), barrier_min,\n"                   \
      "barrier_initial)`. 0 DISABLES ADOPTION (the clamp then reads only\n"                        \
      "`mu_meas`), which is a deliberate, documented reading of this field\n"                      \
      "rather than a degenerate one, so it stays legal. Default 1.0. Must be\n"                    \
      "finite and >= 0.")                                                                          \
    X(stall_window, r_ge(1.0),                                                                     \
      "The early-stall detector's window width, in accepted iterations.\n"                         \
      "\n"                                                                                         \
      "The early-stall detector's window width in ACCEPTED\n"                                      \
      "iterations, an order of magnitude above the local regime so that no\n"                      \
      "healthy trajectory reaches it. Default 5. Must be\n"                                        \
      "> 0 -- a zero-width window can never accumulate the whole-window\n"                         \
      "evidence the test is built on.")                                                            \
    X(max_consecutive_escapes, r_ge(1.0),                                                          \
      "Consecutive escapes within one SQP solve after which the tier is retired for the "          \
      "remainder of that solve.\n"                                                                 \
      "\n"                                                                                         \
      "The escape ladder's retirement threshold: after this many\n"                                \
      "CONSECUTIVE escapes within one SQP solve the tier is retired for the\n"                     \
      "remainder of that solve; any success resets the count. Default 3.\n"                        \
      "Must be > 0 -- retiring \"after zero consecutive escapes\" is not a\n"                      \
      "count, it is disabling the tier outright, which this field does not\n"                      \
      "exist to express.")                                                                         \
    X(farkas_gate, r_any(),                                                                        \
      "Farkas corroboration of an infeasible-suspect escape. May arm the evidence block; never "   \
      "certifies.\n"                                                                               \
      "\n"                                                                                         \
      "Optional Farkas corroboration of an infeasible-suspect\n"                                   \
      "escape: one matvec plus O(m), no factorization. It may ARM the\n"                           \
      "evidence block; it never certifies. Default true.")                                         \
    X(hoist_symbolic_analysis, r_any(),                                                            \
      "Cross-major symbolic reuse. False forces a fresh symbolic pass every major.\n"              \
      "\n"                                                                                         \
      "Cross-major symbolic reuse kill switch: while true, the\n"                                  \
      "tier hoists its analysis/verify work across majors whose\n"                                 \
      "`AssemblyEvalSeam::epoch()` is unchanged.\n"                                                \
      "Default true; false forces a fresh symbolic pass every major.")                             \
    X(require_final_inertia, r_any(),                                                              \
      "Require the final unregularized inertia read; false downgrades every certificate.\n"        \
      "\n"                                                                                         \
      "The required final unregularized inertia read: when\n"                                      \
      "true, a certifying exit pays one extra\n"                                                   \
      "unregularized factorization to confirm the inertia the regularized\n"                       \
      "solve reported; a WRONG read downgrades the certificate rather than\n"                      \
      "reporting `kOptimal`. Default true. FALSE means every certificate is\n"                     \
      "downgraded unconditionally -- an explicit, documented weakening for a\n"                    \
      "caller who wants to skip the extra factorization, never a silent one.\n"                    \
      "CURVATURE SOURCE: the subproblem Hessian -- the exact model Hessian under kExact; "         \
      "under\n"                                                                                    \
      "SqpHessianMode::kLbfgsDamped the PD quasi-Newton B, so this certifies B, not the NLP.")     \
    X(barrier_initial_rule, r_any(),                                                               \
      "How the solve-entry cold start sets mu_0.\n"                                                \
      "\n"                                                                                         \
      "How the solve-entry cold start sets `mu_0`. kFixed (default): every pair at\n"              \
      "`barrier_initial`. kComplementarity: `mu_0` is derived from one affine-scaling solve; "     \
      "it\n"                                                                                       \
      "fires only when the derived value lies in `[barrier_min, barrier_initial]`, on a cold\n"    \
      "solve-entry only, otherwise kFixed. The estimate is charged to the factorization "          \
      "budget.\n"                                                                                  \
      "Counters: `ipqp_mu0_derived`, `ipqp_mu0_fallbacks`.")                                       \
    X(barrier_residual_floor, r_any(),                                                             \
      "Raise the corrector target to a residual-proportional floor.\n"                             \
      "\n"                                                                                         \
      "The residual-proportional `mu` floor. Default false: the corrector\n"                       \
      "target is `clamp(sigma * mu, barrier_min, barrier_initial)`. True: `sigma * mu` is "        \
      "first\n"                                                                                    \
      "raised to `mu_s * r / max(1, r_s)`, `r` the unregularized relative residual and\n"          \
      "`(mu_s, r_s)` the attempt's first iterate. Counter: `ipqp_mu_floor_binds`.")                \
    X(ladder_skip_after, r_ge(0.0),                                                                \
      "The inertia ladder's zero trial is skipped once this many consecutive iterations needed "   \
      "a modification.\n"                                                                          \
      "\n"                                                                                         \
      "The inertia ladder's zero trial is skipped once this many CONSECUTIVE iterations have\n"    \
      "needed a modification (after Wachter-Biegler 2006). Once skipped it is not re-offered\n"    \
      "within the attempt. Default 3. 0 skips whenever the ladder has a memory; a value above\n"   \
      "the attempt's iteration count never skips. Must be >= 0.\n"                                 \
      "Counter: `ipqp_ladder_zero_trial_skips`. CURVATURE SOURCE: the subproblem Hessian\n"        \
      "-- the exact model Hessian under kExact; under SqpHessianMode::kLbfgsDamped the PD\n"       \
      "quasi-Newton B, so this reads B, not the NLP.")
// clang-format on

namespace hven::detail {

/// @brief Calls `f(const OptionMeta &, T &value)` for every field of a (const) `QpOptions`.
template <class S, class F> void visit_qp(S &o, const OptionCtx &c, F &f) {
    constexpr std::string_view owner = "QpOptions";
#define X(m, r, d) f(OptionMeta{c.prefix, #m, d, (r), c.advanced, owner}, o.m);
    HVEN_QP_OPTIONS_FIELDS(X)
#undef X
}

/// @brief The same for `IpqpOptions`.
template <class S, class F> void visit_ipqp(S &o, const OptionCtx &c, F &f) {
    constexpr std::string_view owner = "IpqpOptions";
#define X(m, r, d) f(OptionMeta{c.prefix, #m, d, (r), c.advanced, owner}, o.m);
    HVEN_IPQP_OPTIONS_FIELDS(X)
#undef X
}

} // namespace hven::detail

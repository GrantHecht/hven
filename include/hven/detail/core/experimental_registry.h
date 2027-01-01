// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

#pragma once

/// @file
/// @brief The experimental options' registry (library-internal): one metadata table per layer,
///        keyed by id, plus the tombstones of removed, graduated and retyped keys.
///
/// Identity (id, name, type) lives in <hven/experimental/option_list.h> and nowhere else;
/// everything else about a key lives here and nowhere else. The library expands both into
/// constexpr arrays in src/solver/experimental_options.cpp, which also holds the consistency
/// checks. No file under src/ or include/hven/ outside include/hven/experimental/ includes the
/// tag-generating <hven/experimental/options.h>: the library defines no tag type.
///
/// Metadata row: `X(id, member, default, absent, range, "since", "doc")`
///   - default: the value an unset key takes in THIS library (may change in any release);
///   - absent: the value that reproduces the solver's behaviour from before the key existed
///     (immutable; read only by a QP dump that predates the key), or `kNoAbsent` when no value
///     does, and such a dump then refuses;
///   - doc: the complete user contract; the reference and nothing else prints it.
/// Scope follows from the table: QP, IPQP, SSN and SQP keys apply to `SqpOptions`, IPM keys to
/// `IpmOptions`. The QP-layer keys (`qp.`, `ipqp.`, `ssn.`) are the ones the QP dump records.
///
/// Tombstone row: `X(id, Tag, "name", kind, "in", "replacement or remaining behaviour")`, kind one
/// of kRemoved, kGraduated, kRetyped; Tag is the retired C++ tag name. Never deleted before 1.0.

#include <cstdint>

#include <hven/core/types.h>
#include <hven/detail/core/options_registry.h>
#include <hven/experimental/option_list.h>

// clang-format off
#define HVEN_EXPERIMENTAL_QP_OPTIONS(X)                                                            \
    X(1, stationarity_witness_reading, false, false, r_any(), "0.2.0",                            \
      "Read the stationarity witness at the walk's kOptimal exit and count the outcome in the "   \
      "26 qp.witness_* experimental counters, which this key owns. Non-enforcing: status, "       \
      "point, multipliers and every other counter are unchanged. Off (the default) reads "        \
      "nothing, costs nothing and writes no witness counter. Only the walk reads; the SSN and "   \
      "IPQP tiers take no reading. The reading is detail::stationarity_witness_reading "          \
      "(detail/qp/walk/stationarity_witness.h).")                                             \
    X(2, converged_refinement, false, false, r_any(), "0.2.0",                                    \
      "Exact face steps (walk-degen): every walk EQP solve converges its mu-free refinement "     \
      "(the proximal target with dual_regularization backed out, primal_regularization kept, "    \
      "no extra factorization) instead of taking one step, so the step meets its own working "    \
      "rows to the refinement floor rather than to dual_regularization * |lambda|. Off (the "     \
      "default) is the one-step refinement, converged only from a release re-admission on: the "  \
      "production walk. Inert when dual_regularization is 0. Set, the walk also arms the "        \
      "dead-end row certificate, the verified probe, the ascent saddle ride / refusal, the rate " \
      "rule and the row-accuracy cap (walk_engine.h, Degeneracy), and writes the six counters "   \
      "it owns (qp.dead_end_farkas_certificates, qp.dead_end_uncertified_violations, "            \
      "qp.probe_unverified_restores, qp.ascent_saddle_rides, qp.ascent_refusals, "                \
      "qp.row_accuracy_polish_opens). MEASURED (docs/notes/2026-12-walk-degenerate-faces.md): "   \
      "together with qp.strict_row_certificate, more correct QP optima and fewer false ones "     \
      "against independent oracles, but three TRAIN NLP cells the default solves are lost and "   \
      "large QPs cost about 1.5-2x; hence off.")                                                   \
    X(3, strict_row_certificate, false, false, r_any(), "0.2.0",                                  \
      "The strict row certificate (walk-degen): kOptimal's row contract reads a working "         \
      "inequality row on BOTH sides when its multiplier carries stationarity (lambda_j * "        \
      "max|a_j| above optimality_tol times the stationarity scale, so that zeroing it would "     \
      "break the KKT-point test), because a priced row the point is not on is a "                 \
      "complementarity error the one-sided reading cannot see; and a contract still past 1x "     \
      "once the gray returns are spent is not certified: the terminal certificate is still "      \
      "read and the answer returns kInexact with reason row_gray, so the caller's acceptance "    \
      "rule decides. The diagnostics counter optimal_row_gray_exits counts that exit either "     \
      "way. Off (the default) is the one-sided reading and the gray certificate: the "           \
      "production walk. Owns no counter.")                                                         \
    X(26, restore_face_before_pricing, false, false, r_any(), "0.2.1",                             \
      "The face restored before pricing (v0.2.1): at a KKT point of the working set whose "       \
      "working rows miss feasibility_tol x their row scale (the dual-regularization bias "        \
      "mu*lambda), the walk re-solves the face mu-free (adopted only if every row and bound "     \
      "holds) before it prices a release, so a release is never decided off the face and the "    \
      "next direction is not dominated by the correction of that residual. Off (the default): "   \
      "the walk prices at the regularized point. Owns no counter (the re-solves count in "        \
      "terminal_mu_refines / terminal_mu_refine_rescues).")
#define HVEN_EXPERIMENTAL_SQP_OPTIONS(X)                                                           \
    X(22, trust_region_shrink_to_step, false, false, r_any(), "0.2.1",                             \
      "EXPERIMENTAL -- the default is pending a decision on the evidence. True: a rejected trial " \
      "shrinks the trust-region radius to half of min(Delta, ||d||inf), d the subproblem step "    \
      "the trial was built from (the original step when a second-order correction was tried), "    \
      "and the non-finite step rollback shrinks the radius of the step it undoes the same way; "   \
      "the radius floor is tested on that value. This is the rejection rule of "                   \
      "Kiessling-Leyffer-Vanaret (Sec. 2.3.1, 'a value smaller than min(Delta, ||d||)'): a "       \
      "radius that did not bind the rejected step is cut below the step, so the next subproblem "  \
      "differs from the rejected one. The QP-failure retry's shrink rung is unchanged (a failed "  \
      "answer is no step). False (the default): a rejection halves Delta whether or not the step " \
      "was bound by it.")                                                                          \
    X(28, certify_second_order, false, false, r_any(), "0.2.3",                                    \
      "EXPERIMENTAL -- read by the active-set QP kernel alone (sqp.active_set_kernel): where "     \
      "another engine solves the subproblems it changes nothing. True: a subproblem answer whose " \
      "second order rests on a Cholesky factorization in double precision is read once more with " \
      "an error bound for every number, on a basis factorization of its own, and counts as "       \
      "proved where that shows a strict local minimizer: the message of an optimal end then does " \
      "not say that nothing is proved, and the second-order label of the answer stays "             \
      "unverified. The step, the multipliers, the working set and every later subproblem are "      \
      "the same; the time is not, and the proof can "                                               \
      "cost more than the solve. With a quasi-Newton Hessian the key does nothing where the "      \
      "model reads positive definite (the Hessian is then declared convex, so no proof is asked " \
      "for), and acts as usual where it does not. False (the default): no such proof is tried.")  \
    X(29, relative_optimality_test, false, false, r_any(), "0.2.3",                                \
      "EXPERIMENTAL -- no default is planned. True: a point is called optimal when its "           \
      "stationarity and complementarity are within common.optimality_tol times "                   \
      "max(1, the largest multiplier of a row or a bound), in your units, and never above 1 and "  \
      "1e-4, and never less than optimality_tol. Feasibility is tested as before, the result "    \
      "reports the same residuals, and the "                                                     \
      "message says so where stationarity or convergence.complementarity is above "               \
      "optimality_tol, or where, after negative multipliers were set to zero, the test at the "  \
      "returned multipliers passes only relatively. It is a weaker statement: an "               \
      "equality given twice lets the multipliers grow without limit, and with them what the "      \
      "test allows; and with a multiplier of 100 a slope of 1e-4 in a variable passes. False "     \
      "(the default): optimality_tol is an absolute tolerance.")                                   \
    X(30, active_set_kernel, false, false, r_any(), "0.2.3",                                       \
      "EXPERIMENTAL. Which engine solves the QP subproblems under qp_mode kWalk. Unset: the "       \
      "active-set kernel, with exact and quasi-Newton Hessians; a solve whose options true would " \
      "refuse runs as in 0.2.2 instead (the walk, or the engine that qp_mode names). The stored "  \
      "default, which an unset key reports, is false. False: the walk. True: the kernel, or a "    \
      "refusal. True requires qp_mode kWalk and "                                                  \
      "advanced.elastic_rung_engine kWalk. It refuses enabled experimental qp. keys and "          \
      "nondefault values of qp.primal_regularization, qp.dual_regularization, "                    \
      "qp.max_schur_border_dimension, qp.schur_condition_max, qp.working_set_algebra, "             \
      "qp.independent_working_set, advanced.adaptive_dual_regularization, "                        \
      "advanced.adaptive_dual_regularization_max or advanced.qp_iteration_limit_retry. "           \
      "The kernel solves the main QPs, corrections, elastic rungs and restoration QPs. With "      \
      "exact second derivatives it checks an optimal end for a way down. Coupled subproblems "     \
      "that need more than 3000 variables and rows to move together can fail. See entries 42 "     \
      "and 43 of docs/known-limitations.md for limits, budgets and diagnostics.")                  \
    X(32, first_violation_limit, 100.0, 100.0, r_gt(0.0), "0.2.4",                                \
      "EXPERIMENTAL -- the first funnel width is max(value, 1.25 h0). h0 is the sum of the "       \
      "constraint violations at the start of the solve: |residual| for an equality, only the "     \
      "violated part for an inequality, variable bounds excluded, in the solver's units (the "     \
      "scaled model's on a scaled solve). The value is an absolute floor, so a start whose "       \
      "violation is larger than value / 1.25 still uses 1.25 h0. A smaller value keeps the "       \
      "iterates of a good start closer to the constraints. A warm start of an unscaled solve "     \
      "that carries its own width re-bases from that width after the first width is formed. "      \
      "Where a funnel judges a restoration solve's steps (the walk), that solve forms its own "    \
      "first width at its own start; with the default QP engine (the active-set kernel) the "      \
      "restoration has no such width. With advanced.make_strategy set, the main solve does not "   \
      "read the key; a restoration solved by the walk still does.")                                \
    X(33, estimate_initial_multipliers, false, false, r_any(), "0.2.4",                           \
      "EXPERIMENTAL -- on a cold start with exact Hessians and no multipliers from you, the "      \
      "multipliers are estimated by least squares from the objective and constraint gradients "    \
      "before the first step. All equalities take part, and the inequalities that are active "      \
      "within feasibility_tol or violated; variables at a bound are left out. The estimate is "     \
      "refused as a whole, leaving zero multipliers, when its largest entry in IPOPT's scaling "    \
      "(in your units: the objective and each row scaled to a largest gradient entry of at most "   \
      "100) is above 1000 (IPOPT's constr_mult_init_max), when it is not finite, or when the "      \
      "stationarity is not smaller than with zero multipliers. The estimate costs one "            \
      "factorization, and one more each time inequalities with a negative multiplier are "         \
      "dropped, at most nine. From a good starting point the first steps stay nearer the "        \
      "solution. Multipliers you supply are used when the start is a warm start that is "         \
      "accepted; then there is no estimate.")
#define HVEN_EXPERIMENTAL_IPM_OPTIONS(X)                                                           \
    X(7, line_search_alpha_min, true, false, r_any(), "0.2.1",                                     \
      "EXPERIMENTAL -- on by default since 0.2.1 (an unset key is off under acceptance_mode "      \
      "kClassicMerit); false is the v0.2.0 search. Set true under kClassicMerit it is refused "    \
      "(that path keeps its own ladder). The line search never commits a step its acceptance "     \
      "test did not accept, outside three published exceptions. True: the backtracking ladder "    \
      "of the filter, funnel and merit tests runs down to a minimum step alpha_min "               \
      "(advanced.max_line_search_backtracks is not read; at most 100 trials) -- the filter's "     \
      "alpha_min is Waechter-Biegler 2006 Eq. (23) on the slope the switching condition uses "     \
      "(gamma_alpha 0.05), floored at 1e-12; the funnel's is the constant 1e-12 (KLV's "           \
      "Algorithm 4 leaves alpha_min a parameter; 1e-12 is Uno's default); the merit test's is "    \
      "that floor -- and a ladder that finds no acceptable trial moves nothing. The filter's "     \
      "and funnel's acceptance comparisons (18) and (20) are relaxed by 10 machine epsilon "       \
      "times the current value (W&B 2006 Sec. 3.10), and the funnel's width update on an "         \
      "h-type step is KLV's Eq. (13), (1 - kappa) theta_trial + kappa tau, in place of Uno's "     \
      "update strategy 1, and its switching condition is KLV's Eq. (10), m(d) >= 0.999 theta^2 "   \
      "on the full direction's model reduction (no theta_min gate), in place of W&B 2006 (19), "   \
      "and its width is kept across barrier-parameter events (KLV's width never grows; it is "     \
      "derived anew only at a phase boundary or a restoration entry), and a nested restoration "   \
      "phase returns when h <= beta min(tau, h at the entry) (KLV Algorithm 2); the filter's "     \
      "reset heuristic may clear the filter 5 times per phase, not per barrier subproblem, "       \
      "and after an accepted step the filter is augmented unless the switching condition (19), "   \
      "read without the theta_min gate, and the Armijo condition (20) both hold at it (W&B 2006 "  \
      "step A-7; Ipopt; ipm.filter_augment_above_theta_min selects a stricter rule), where "       \
      "false augments it after every step the sufficient-reduction test (18) accepted. "           \
      "Then, in order: feasibility restoration when advanced.restoration_mode configures it "      \
      "and the entry is permitted (under kL1Nested a phase that returned to the original "         \
      "problem does not count against advanced.max_restoration_entries; only phases that did "     \
      "not return do, and 0 still refuses restoration, and its almost-feasible guard is "          \
      "Ipopt's, theta_l1 <= 1e-2 feasibility_tol, in place of 1e-1); else, outside "               \
      "restoration, the phase stops at the current iterate, as kAcceptable when it meets the "     \
      "acceptable tolerances, else as kStalled (StopReason kStageStalled), the message naming "    \
      "the failed line search. The published exceptions, each counted: the tiny step (W&B 2006 "   \
      "Sec. 3.9: a direction below 10 machine epsilon relative to the iterate takes the full, "    \
      "evaluated step untested; after two in a row the barrier parameter is reduced, and at "      \
      "its floor the phase stops the same way), the watchdog's relaxed step (Sec. 3.2, the "       \
      "first, evaluated trial), and the soft feasibility pre-stage of kL1Nested restoration "      \
      "(Sec. 3.3.2, the first trial on the primal-dual error test, after the filter is "           \
      "augmented with the iterate; both errors are measured at the barrier parameter the step "    \
      "was computed for, at 0 in a free barrier mode). Extended backtracking is inert. False: "    \
      "after max_line_search_backtracks rejected trials the step one division below the last "     \
      "trial is committed untested (counted by ipm.untested_step_commits).")                       \
    X(8, acceptance_reset_on_free_mu, false, false, r_any(), "0.2.1",                             \
      "EXPERIMENTAL -- the default is pending a decision on the evidence. True: at every "        \
      "iteration the monitored barrier governor spends in its free mode (and every iteration of " \
      "the classic adaptive governor, which has no other mode), outside an active nested "        \
      "restoration phase, the filter acceptance test discards its stored (phi, theta) pairs "     \
      "before the line search: their barrier objectives phi belong to earlier barrier "            \
      "parameters (Nocedal-Waechter-Waltz 2009 Sec. 5, a filter without history in the free "      \
      "mode; Ipopt's adaptive update resets its line search every free-mode iteration). The "      \
      "filter's clear budget, its theta bounds and a restoration stash are kept. Global "          \
      "convergence in the free mode is the governor's own progress test (NWW 2009 Algorithm A); " \
      "the classic adaptive governor has none, with or without the key. The funnel and merit "     \
      "tests store no barrier-objective value and are unchanged. Counted by "                      \
      "ipm.acceptance_free_mu_resets. False (the default): the filter is emptied only when a "     \
      "monotone barrier subproblem begins.")                                                       \
    X(9, perturbed_pivot_curvature_test, true, false, r_any(), "0.2.1",                            \
      "EXPERIMENTAL -- on by default since 0.2.1 (an unset key is off under acceptance_mode "      \
      "kClassicMerit); false is the v0.2.0 behaviour. True: when the KKT factorization the "       \
      "inertia test accepted reports perturbed pivots (MKL Pardiso's count > 0), or reports no "   \
      "count at all (Apple Accelerate: unknown is not zero), the inertia is that of a "            \
      "perturbed matrix and the solved direction is tested with the inertia-free curvature "       \
      "condition of Chiang & Zavala 2016, Eq. (28): d'(W + Sigma + delta_w I) d + "                \
      "max((lambda+)'(J d), 0) >= 1e-12 d'd over the primal and slack step (J d read from the "    \
      "KKT rows: the paper's -c equals J d only without the dual shift delta_c). On failure "      \
      "the inertia-correction ladder raises delta_w and the step is re-solved, until "             \
      "delta_w passes 1e20 (with ipm.published_inertia_correction false: at most "                  \
      "advanced.max_inertia_correction_attempts times); past that the step is refused as after "    \
      "an exhausted ladder. A factorization reporting no perturbed pivot is not touched. "         \
      "Counted by ipm.curvature_tests, ipm.curvature_test_failures and "                           \
      "ipm.curvature_tests_unknown_pivots. False: the inertia count alone decides.")               \
    X(10, barrier_model_slope, true, false, r_any(), "0.2.1",                                      \
      "EXPERIMENTAL -- on by default since 0.2.1 (an unset key is off under acceptance_mode "      \
      "kClassicMerit); false is the v0.2.0 behaviour. Set true under kClassicMerit it is "         \
      "refused. The model slope of the filter, funnel and merit line searches is the "             \
      "directional derivative of the barrier objective the line search tests. True: the "          \
      "switching condition, the Armijo test and the filter's minimum step (Waechter-Biegler "      \
      "2006 Eqs. (19), (20), (23)) read grad phi_mu(x)'d: the objective term's gradient "          \
      "(objective scaling included; inside restoration the restoration objective's, the nested "   \
      "phase's elastic term included), -mu/s on the slacks and the variable bounds' barrier "      \
      "gradient (one-sided damping included) on the fraction-to-boundary scaled step. The "        \
      "trial evaluation's slack reset is not part of the slope. The classic merit path keeps "     \
      "its own merit functions' slopes. False: the slope is the Lagrangian's, (grad f + "          \
      "J'lambda + bound terms)'dx + (lambda_I - mu/s)'ds, which differs from the tested "          \
      "function's by lambda'(J dx + ds) and can have the opposite sign.")                          \
    X(11, unit_multiplier_start, true, false, r_any(), "0.2.1",                                    \
      "EXPERIMENTAL -- on by default since 0.2.1 where the monotone barrier schedule runs: an "    \
      "unset key reads the resolved ipm.monotone_barrier, so it is off under acceptance_mode "     \
      "kClassicMerit, barrier_governor_mode kClassicAdaptive and a kProbe barrier mode (with "     \
      "ipm.monotone_barrier unset) and under an explicit ipm.monotone_barrier = false; set, it "   \
      "is honoured everywhere. False is the v0.2.0 start. True: the multipliers of the "           \
      "inequality slacks and of the variable bounds start at 1 (Waechter-Biegler 2006 Sec. 3.6, "  \
      "Ipopt's default constant bound-multiplier start). At a re-initialization between phases "   \
      "the inequality-slack multipliers start again (at 1, or at the v0.2.0 value) and the "       \
      "bound multipliers carry over from the phase before. A warm start's inequality-row "         \
      "multipliers (WarmStart::seed's included) replace the slack multipliers' starting values; "  \
      "the bound multipliers' starting values are replaced only by an interior-point warm "        \
      "start's bound-multiplier extension (with a point, at start_level kWarm or above), not by "  \
      "the z of WarmStart::seed. False: each starts at barrier_initial divided by its slack or "   \
      "bound distance (capped at 1e3 for a bound), which makes every starting complementarity "    \
      "product equal to barrier_initial.")                                                         \
    X(12, free_mu_sigma_min, 0.0, 0.0, r_closed(0.0, 0.8), "0.2.1",                              \
      "EXPERIMENTAL -- the default is pending a decision on the evidence. A lower bound sigma_min "\
      "on the centring parameter of the free-mode LOQO barrier oracle (advanced.barrier_mode "    \
      "kLoqo, in the classic adaptive governor and in the monitored governor's free mode): "      \
      "mu = max(sigma, sigma_min) * (average complementarity), sigma = min(0.8, 0.1 (0.05 "       \
      "(1 - xi) / xi)^3) with xi = (smallest complementarity product) / (average), then clamped " \
      "to [barrier_min, barrier_max] as before. The safeguard of Nocedal-Waechter-Waltz 2009 "    \
      "Sec. 4 (sigma_min = max(gamma, mu_min n / x'z): the clamp is the mu_min term, this key "   \
      "the constant one) and of Ipopt's quality-function oracle (sigma_min 1e-6). 0 (the "        \
      "default): no lower bound -- at xi = 1, when every product is equal, sigma is 0 and mu "    \
      "falls to barrier_min. Inert under advanced.barrier_mode kProbe and in the monotone mode.") \
    X(13, slack_multiplier_clamp, true, false, r_any(), "0.2.1",                                   \
      "EXPERIMENTAL -- on by default since 0.2.1 (an unset key is off under acceptance_mode "      \
      "kClassicMerit); false is the v0.2.0 behaviour. True: the kappa_sigma safeguard "            \
      "(Waechter-Biegler 2006 Eq. (16), kappa_sigma 1e10) that already holds every "               \
      "variable-bound multiplier within [mu/(kappa_sigma d), kappa_sigma mu/d] of its bound "      \
      "distance d after each step also holds every inequality-slack multiplier within "            \
      "[mu/(kappa_sigma s), kappa_sigma mu/s] of its slack s, at the same mu (the barrier "        \
      "parameter in the monotone mode, else the average complementarity at the new point, "        \
      "capped at 1e3), as Ipopt corrects its slack-bound multipliers v_L and v_U with z_L and "    \
      "z_U; inside a nested l1 restoration phase the elastic multipliers (of n and p) as well. "   \
      "False: the slack multipliers are not clamped and their products with the slacks may "       \
      "leave the central neighbourhood without bound.")                                            \
    X(14, primal_divergence_test, true, false, r_any(), "0.2.1",                                   \
      "EXPERIMENTAL -- on by default since 0.2.1 (an unset key is off under acceptance_mode "      \
      "kClassicMerit); false is the v0.2.0 behaviour. True: the solve is diverging when an "       \
      "iterate's largest primal component exceeds 1e20 in magnitude (Ipopt's "                     \
      "diverging_iterates_tol, checked on the iterate the convergence test reads), and "           \
      "termination.divergence_stationarity_tol and termination.divergence_complementarity_tol "    \
      "end a solve only when set below their default 1e15: neither Waechter-Biegler 2006 nor "     \
      "Ipopt stops on the size of the dual residuals, and a dual-driven stop pre-empts the "       \
      "restoration phase that would report local infeasibility. A non-finite residual still "      \
      "ends the solve at once, and termination.divergence_equality_tol and "                       \
      "termination.divergence_inequality_tol still end it as before. False: the four residual "    \
      "thresholds decide, no primal test.")                                                        \
    X(15, undamped_bound_multiplier_step, true, false, r_any(), "0.2.1",                           \
      "EXPERIMENTAL -- on by default since 0.2.1 (an unset key is off under acceptance_mode "      \
      "kClassicMerit); false is the v0.2.0 behaviour. True: on an accepted step every "            \
      "multiplier of a bound -- of a variable bound, of an inequality slack (hven's one "          \
      "inequality-row multiplier, which is the slack's bound multiplier) and, inside a nested "    \
      "l1 restoration phase, of the elastic variables -- moves by its full "                       \
      "fraction-to-the-boundary step alpha^z, not damped by the line search's backtracking "       \
      "factor (Waechter-Biegler 2006 Eq. (14c); Ipopt's PerformDualStep). The primal variables "   \
      "and the equality multipliers keep the backtracked step. A step of length 0 (a rejected "    \
      "step, a restoration dispatch, a watchdog revert) moves no multiplier. False: every "        \
      "multiplier step is damped by the backtracking factor.")                                     \
    X(16, slack_reset_rule, 2, 0, r_closed(0.0, 2.0), "0.2.1",                                     \
      "EXPERIMENTAL -- 2 by default since 0.2.1 (an unset key is 0 under acceptance_mode "         \
      "kClassicMerit); 0 is the v0.2.0 rule. How an inequality row's slack s is completed "        \
      "after the constraint value g(x) <= 0 is evaluated, at every trial point, at the top of "    \
      "every iteration and in the restoration phase alike, so the point a line search tests is "   \
      "the point it commits. 0 (the v0.2.0 rule): a row with g < 0 takes s = max(-g, "             \
      "advanced.negative_slack_reset) and residual 0, whether that raises or lowers s; any "       \
      "other row keeps s and has residual g + max(s, advanced.negative_slack_reset). Lowering "    \
      "s raises the barrier term -mu ln s at any step length. 1 (grow-only, "                      \
      "Waltz-Morales-Nocedal-Orban 2006 Sec. 3.3): a row with s < -g takes s = -g, every other "   \
      "slack keeps its value, and the residual is g + s; the reset only raises s, so it lowers "   \
      "the barrier term and the row's violation together. Inside a nested l1 restoration phase "   \
      "-g is replaced by -(g + n - p), the rest of the phase's row. 2 (the default; none, "        \
      "Waechter-Biegler 2006): s is s + alpha ds and the residual is g + s. Under 1 and 2 the "    \
      "fraction-to-the-boundary rule alone keeps s positive; under 2 a committed slack below "     \
      "eps_mach min(1, mu) outside a nested restoration phase has its bound relaxed "              \
      "(Waechter-Biegler 2006 Sec. 3.5: s rises by at most eps_mach^(3/4), the row's residual "    \
      "g + s - (the row's accumulated relaxation) is unchanged).")                                 \
    X(17, monotone_barrier, true, false, r_any(), "0.2.1",                                         \
      "EXPERIMENTAL -- on by default since 0.2.1 (an unset key is off under acceptance_mode "      \
      "kClassicMerit); false is the v0.2.0 behaviour. Under advanced.barrier_governor_mode "       \
      "kClassicAdaptive, or a kProbe barrier mode in a phase that runs it, an unset key is "       \
      "off, so that strategy runs; a key set true replaces it. True: the barrier parameter "       \
      "follows the monotone Fiacco-McCormick scheme of Waechter-Biegler 2006 from the first "      \
      "iteration and never a free mode, whatever advanced.barrier_governor_mode says: mu "         \
      "starts at barrier_initial and is held until the barrier problem counts as solved, E_mu "    \
      "<= 10 mu (Eqs. (5), (6): the stationarity error divided by s_d, the constraint errors, "    \
      "and the centred complementarity max |s lambda - mu| over every slack, bound and elastic "   \
      "pair divided by s_c, with s_d and s_c the multipliers' 1-norm averages over s_max = "       \
      "100, floored at 1), then lowered to max(floor, min(0.2 mu, mu^1.5)) (Eq. (7); floor = "     \
      "the smallest of the complementarity, optimality and feasibility tolerances divided by "     \
      "11, as in Ipopt, then clamped to [barrier_min, barrier_max]), again while the test "        \
      "still holds at the new mu; each decrease re-initializes the filter or funnel (A-3.2). "     \
      "No decrease while a watchdog window is open. The fraction to the boundary is tau = "        \
      "max(fraction_to_boundary, 1 - mu) (Eq. (8)) at every step, the second-order "               \
      "correction's included. Inside a nested l1 restoration phase the same schedule runs on "     \
      "the phase's problem from its entry mu (Sec. 3.3.1), with no decrease at the phase's "       \
      "first iteration (Ipopt); the return restores the outer mu. Two tiny steps in a row "        \
      "force a decrease (Sec. 3.9). Refused with advanced.never_monotone. False: "                 \
      "advanced.barrier_governor_mode decides, and tau is fraction_to_boundary.")                  \
    X(18, published_inertia_correction, true, false, r_any(), "0.2.1",                             \
      "EXPERIMENTAL -- on by default since 0.2.1 (an unset key is off under acceptance_mode "      \
      "kClassicMerit); false is the v0.2.0 behaviour. True: the classic inertia correction is "    \
      "Algorithm IC of Waechter-Biegler 2006 (Sec. 3.1) with Ipopt's constants. Every "            \
      "iteration first factorizes the matrix without delta_w; the first delta_w tried is 1e-4 "    \
      "while no step has used one, else max(1e-20, delta_w^last / 3) with delta_w^last the "       \
      "total shift the last shifted step used; a failed trial grows by 100 while no step has "     \
      "used a shift or once the trial exceeds 1e5 delta_w^last, else by 8; the correction "        \
      "fails past 1e20. The perturbed-pivot curvature test and the dense-arm residual guard "      \
      "raise delta_w by the same rule. advanced.inertia_correction_initial, _increase, "           \
      "_decrease, max_inertia_correction_attempts and skip_unperturbed_attempts are not read. "    \
      "The dual shift delta_c is unchanged. Inert in the proximal_regularization inertia mode. "   \
      "False: the first shift is at least advanced.inertia_correction_initial (1e-5) in every "    \
      "correction, it grows by 8 then 64, at most advanced.max_inertia_correction_attempts "       \
      "times, and advanced.skip_unperturbed_attempts skips the unshifted factorization in 3 of "   \
      "4 iterations after four shifted ones.")                                                     \
    X(20, relax_inequality_rows, false, false, r_any(), "0.2.1",                                  \
      "EXPERIMENTAL -- the default is pending a decision on the evidence. True: every inequality "\
      "row is relaxed as the variable bounds are (Waechter-Biegler 2006 (35); Ipopt relaxes d_L " \
      "and d_U with x_L and x_U): the row g(x) <= b (or b <= g(x)) is relaxed by "                \
      "min(1e-4, common.feasibility_tol, bound_relax_factor * max(1, |b|)) with b the declared "   \
      "bound (0 for rows stated as c_I(x) <= 0), in the caller's units before any row scaling, "   \
      "which gives rows that hold with equality in opposed pairs a strict interior. The "          \
      "tolerances are compared with the relaxed rows and the violation of the declared rows with " \
      "common.feasibility_tol (the acceptable tier with its own inequality tolerance); the "       \
      "result's constraint values, feasibility and the iteration events' feasibility are measured "\
      "against the original rows. A refused point's message names the declared row violation and "\
      "the tolerance; an infeasible end says the relaxed rows were used. The SQP hand-off's "      \
      "activity estimate reads the relaxed row values. Inert at bound_relax_factor 0. False (the " \
      "default): only the variable bounds are relaxed.")                                           \
    X(21, gradient_scaling, false, false, r_any(), "0.2.1",                                       \
      "EXPERIMENTAL -- the default is pending a decision on the evidence. True: the problem is "  \
      "scaled by the gradient-based rule of Waechter-Biegler 2006 Sec. 3.8 (Ipopt's "             \
      "nlp_scaling_method gradient-based, nlp_scaling_max_gradient 100, nlp_scaling_min_value "    \
      "1e-8), computed once per solve from the derivatives at the caller's start point before it " \
      "is moved into the bounds: the objective is multiplied by min(1, 100 / ||grad f||_inf) "     \
      "times objective_scale, and each constraint row j by min(1, 100 / ||grad c_j||_inf), both " \
      "floored at 1e-8; variables and bounds are not scaled. optimality_tol and feasibility_tol "  \
      "are compared with the scaled problem's measures (the trace's stationarity, feasibility "    \
      "and complementarity) and, as in Ipopt, an optimal exit also needs the caller-unit "         \
      "stationarity <= 1, constraint violation <= 1e-4 and complementarity <= 1e-4 (an "          \
      "acceptable one the four termination.acceptable_*_tol tolerances in the caller's units, "   \
      "each in effect the larger of it and its convergence tolerance), so the caller-unit "       \
      "feasibility of an optimal point "                                                          \
      "can exceed feasibility_tol, by at most 1e-4 (the barrier parameter's floor carries 1e-4 "    \
      "times the objective factor, and with a total factor below 1 its smallest value is at "      \
      "most half that, as Ipopt's); the "                                                          \
      "result's objective, multipliers, constraint values and its "                               \
      "stationarity, feasibility and complementarity are the caller's, re-measured at the "       \
      "returned point. A warm start's multipliers are read and written in the caller's units. "    \
      "The nested restoration phase works on the scaled problem. False (the default): no "         \
      "scaling but objective_scale.")                                                             \
    X(23, published_multiplier_estimate, false, false, r_any(), "0.2.1",                          \
      "EXPERIMENTAL -- the default is pending a decision on the evidence. True: the starting "     \
      "equality multipliers are Waechter-Biegler 2006 Sec. 3.6 / Ipopt's least-squares estimate: " \
      "the right-hand side of (36) carries the bound multipliers, grad f - z_L + z_U on the "      \
      "variables and the slacks' bound multipliers (the starting inequality multipliers) on the "  \
      "slacks, and the estimate is discarded (the equality multipliers start at 0) when the "      \
      "max-norm of its equality and inequality multipliers exceeds 1e3 (Ipopt's "                 \
      "constr_mult_init_max) or the problem is square. False (the default): the right-hand side "  \
      "is grad f alone and the estimate is kept at any size.")                                    \
    /* Id 24 was never assigned. */                                                            \
    X(25, step_residual_test, true, false, r_any(), "0.2.1",                                       \
      "EXPERIMENTAL -- on by default since 0.2.1 (an unset key is off under acceptance_mode "      \
      "kClassicMerit); false is the v0.2.0 behaviour. True: every step solve on the sparse KKT "   \
      "factorization is checked by its residual (Waechter-Biegler 2006 Sec. 3.10; Ipopt's "        \
      "PDFullSpaceSolver): with r = K d - b over the system factorized (delta_w and delta_c "      \
      "included), the ratio |r|_inf / (|d|_inf + |b|_inf) is reduced by iterative refinement "     \
      "(at least one step, at most 10, while the ratio exceeds 1e-10 and falls); if it still "     \
      "exceeds 1e-5 the KKT matrix is analyzed afresh (a new fill-reducing ordering, weighted "    \
      "matching and pivot order from the current values, which with MKL Pardiso is what Ipopt "    \
      "does on perturbed pivots), the inertia correction re-runs on it, and the step is "          \
      "re-solved and refined, once per iteration. hven refines the condensed system it "           \
      "factorizes, not the unreduced one of the paper. Counted by ipm.step_refinement_solves "     \
      "and ipm.step_reanalyses. The dense arm keeps its own residual guard. False: the "           \
      "backend's solve is used as it comes.")                                                      \
    X(27, filter_augment_above_theta_min, false, false, r_any(), "0.2.1",                          \
      "EXPERIMENTAL -- off by default; the default is the published rule. Which accepted steps "   \
      "add to the filter of the filter line search (acceptance_mode kFilter) under "               \
      "ipm.line_search_alpha_min. False (the default): Waechter-Biegler 2006 Algorithm A step "    \
      "A-7, Ipopt's rule: after an accepted step the filter is augmented unless the switching "    \
      "condition (19), read without the theta_min gate, and the Armijo condition (20) both hold "  \
      "at it. True: the stricter rule 0.2.1 was developed with before step A-7 was adopted: "      \
      "every step the acceptance test accepts from a point whose violation exceeds theta_min "     \
      "augments the filter, so a step accepted above theta_min at which (19) and (20) hold also "  \
      "adds the current iterate; at or below theta_min the two rules agree. Which trial steps "    \
      "the acceptance test accepts from a given iterate and filter is the same under both; only "  \
      "the filter that later trials meet differs. Both rules are covered by the same convergence " \
      "theory (the machine-checked results in proofs/lean/GlobalizationProofs/ are conditional "   \
      "on their stated assumptions, not an unconditional guarantee). "                             \
      "Measured on 140 problems, 1274 starts per rule: solved 1154 (published) and 1156 "          \
      "(stricter), typical iterations 1.3 % fewer with the stricter rule (0.7 % without the "      \
      "problem that gains most): not a significant difference. No effect under acceptance_mode "   \
      "kFunnel or kMerit (no filter). Set true while ipm.line_search_alpha_min is false as the "   \
      "solve reads it (an unset key under kClassicMerit included) it is refused: without that "    \
      "key every step accepted above theta_min already augments the filter.")                      \
    X(31, violation_limit_factor, 1.0e4, 1.0e4, r_ge(1.0), "0.2.3",                                \
      "EXPERIMENTAL -- the default is the published factor. The filter line search rejects a "     \
      "trial point whose constraint violation exceeds this factor times the larger of 1 and "      \
      "the violation at the start of the phase; a restoration phase has a start of its own. "      \
      "The violation is the sum of the absolute constraint residuals in the solver's units. A "    \
      "smaller factor keeps the iterates closer to the constraints and can help where "            \
      "violating them lets the objective improve without limit. A step taken without the "         \
      "filter's test (a very small step, or a watchdog trial) is not held to it. A value near "    \
      "1 can slow a solve or leave it stuck near a point where the model cannot be evaluated. "    \
      "acceptance_mode kFunnel and kMerit do not read the key; kClassicMerit, and so the "         \
      "classic preset, refuses it.")
#define HVEN_EXPERIMENTAL_REMOVED_OPTIONS(X)                                                       \
    X(4, SqpRestorationSlackReset, "sqp.restoration_slack_reset", kRemoved, "0.2.3",               \
      "a trial that the phase funnel refuses for its ceiling is not judged again")                 \
    X(5, SqpRestorationProximity, "sqp.restoration_proximity", kRemoved, "0.2.3",                  \
      "the restoration phase minimizes the violation alone")                                       \
    X(6, SqpRowScalingPowerOfTwo, "sqp.row_scaling_power_of_two", kRemoved, "0.2.3",               \
      "a row factor is used as computed, not rounded")                                             \
    X(19, SqpTrustRegionReset, "sqp.trust_region_reset", kRemoved, "0.2.3",                        \
      "an accepted step carries its radius on, and a warm-started radius is not raised")

#if defined(HVEN_TESTING)
// TEST-ONLY ROWS (docs/testing.md, "the registry probe"): compiled only into the HVEN_TESTING
// recompile of the library, never into a production object. `test.probe` proves an addition
// moves nothing stable; the other rows describe a LATER release (a flipped default, a retype, a
// removal) so the refusal paths and the old-object rule are reachable before any key exists.
#define HVEN_DETAIL_EXPERIMENTAL_TEST_KEYS(X)                                                      \
    X(TestProbe,      4294967295u, "test.probe",          bool)                                    \
    X(ProbeDefault,   4294967280u, "test.probe_default",  bool)                                    \
    X(ProbeRetypedV2, 4294967282u, "test.probe_retyped",  double)                                  \
    X(ProbeInteger,   4294967284u, "test.probe_integer",  Index)                                   \
    X(ProbeDouble,    4294967285u, "test.probe_double",   double)                                  \
    X(QpProbe,        4294967286u, "qp.test_probe",       bool)                                    \
    X(QpProbeCounting, 4294967288u, "qp.test_probe_counting", bool)
// The QP-layer probe: a QP-dump-recorded key whose default (true) differs from its absent value
// (false), so a dump that predates it is seen to read `absent`, not the default.
// `qp.test_probe_counting` (default false) owns the QP-layer probe counter, so no default solve
// of the testing build writes a test-only counter row.
#define HVEN_DETAIL_EXPERIMENTAL_TEST_QP_OPTIONS(X)                                                \
    X(4294967286u, test_probe, true, false, r_any(), "0.2.1",                                      \
      "A QP-layer key whose default a later release flipped to true (tests only).")                \
    X(4294967288u, test_probe_counting, false, false, r_any(), "0.2.1",                            \
      "A QP-layer key that switches the QP probe counter on (tests only).")
#define HVEN_DETAIL_EXPERIMENTAL_TEST_OPTIONS(X)                                                   \
    X(4294967295u, probe, false, false, r_any(), "0.2.0", "The registry probe (tests only).")      \
    X(4294967280u, probe_default, true, false, r_any(), "0.2.1",                                   \
      "A key whose default a later release flipped to true (tests only).")                         \
    X(4294967282u, probe_retyped, 0.0, kNoAbsent, r_ge(0.0), "0.2.1",                              \
      "The double successor of a retyped bool key (tests only).")                                  \
    X(4294967284u, probe_integer, 1, 1, r_ge(1.0), "0.2.1", "An integer key (tests only).")        \
    X(4294967285u, probe_double, 0.0, kNoAbsent, r_any(), "0.2.1",                                 \
      "An unbounded double key (tests only).")
#define HVEN_DETAIL_EXPERIMENTAL_TEST_REMOVED(X)                                                   \
    X(4294967281u, ProbeRetyped, "test.probe_retyped", kRetyped, "0.2.1", "double (id 4294967282)") \
    X(4294967283u, ProbeRemoved, "test.probe_removed", kRemoved, "0.2.1",                          \
      "removed; the solver always does this")                                                      \
    X(4294967287u, QpProbeRemoved, "qp.test_probe_removed", kRemoved, "0.2.1",                     \
      "removed; the walk always does this")
#else
#define HVEN_DETAIL_EXPERIMENTAL_TEST_KEYS(X)
#define HVEN_DETAIL_EXPERIMENTAL_TEST_OPTIONS(X)
#define HVEN_DETAIL_EXPERIMENTAL_TEST_QP_OPTIONS(X)
#define HVEN_DETAIL_EXPERIMENTAL_TEST_REMOVED(X)
#endif
// clang-format on

namespace hven::detail {

/// The `absent` column's "no value reproduces the old behaviour" token.
struct NoAbsent {};
inline constexpr NoAbsent kNoAbsent{};

/// A tombstone's kind.
enum class ExperimentalTombstoneKind : std::uint8_t { kRemoved, kGraduated, kRetyped };

/// The C++ value type of the live key with id `Id`, read off the key list.
template <std::uint32_t Id> struct ExperimentalKeyValueType;
#define HVEN_DETAIL_EXPERIMENTAL_VALUE_TYPE(T, i, n, Ty)                                           \
    template <> struct ExperimentalKeyValueType<i> {                                               \
        using type = Ty;                                                                           \
    };
HVEN_EXPERIMENTAL_OPTION_KEYS(HVEN_DETAIL_EXPERIMENTAL_VALUE_TYPE)
HVEN_DETAIL_EXPERIMENTAL_TEST_KEYS(HVEN_DETAIL_EXPERIMENTAL_VALUE_TYPE)
#undef HVEN_DETAIL_EXPERIMENTAL_VALUE_TYPE

/// One resolved member per metadata row, default-initialized to the row's default.
#define HVEN_DETAIL_EXPERIMENTAL_MEMBER(i, m, def, absent, range, since, doc)                      \
    typename ExperimentalKeyValueType<i>::type m = def;

} // namespace hven::detail

// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

#pragma once

/// @file
/// @brief The options tables of `SqpOptions` and its nested structs, and `for_each_option`.
///
/// One table per struct, one row per field, in declaration order; see
/// `detail/core/options_registry.h` for the row grammar and the checks. The `doc` strings are each
/// option's complete contract: the generated options reference prints them, and
/// `scripts/sync_header_docs.py` writes them as the member comments in the struct headers.
/// `QpOptions` and `IpqpOptions` are listed in
/// `detail/qp/qp_options_fields.h`.

#include <string>

#include <hven/detail/core/options_registry.h>
#include <hven/detail/qp/qp_options_fields.h>
#include <hven/detail/solver/common_options_fields.h>
#include <hven/detail/sqp/sqp_option_enum_names.h>
#include <hven/sqp/sqp_options.h>

// clang-format off
#define HVEN_SQP_LINEAR_OPTIONS_FIELDS(X)                                                          \
    X(dense_policy, r_any(),                                                                       \
      "When the dense factorization arm is used: kAuto takes it for each analyzed pattern of "     \
      "order n <= 105, the sparse backend above, so one solve can use both.\n"                     \
      "\n"                                                                                         \
      "When the dense factorization arm is used: `kAuto` (the default):\n"                         \
      "the dense arm for each analyzed pattern of order n <= 105, the library's\n"                 \
      "threshold for this engine, the sparse backend above it, so one solve can\n"                 \
      "use both; `kNever`: the sparse backend always; or `kAlways`, which\n"                       \
      "allocates 8*n^2 bytes per analyzed KKT pattern (see\n"                                      \
      "`SymmetricFactor::Options::dense_policy`). The\n"                                           \
      "dense arm runs single-threaded on MKL (Accelerate: its default threading).\n"               \
      "`SqpCounters::dense_factorizations` counts what it took. It reaches the\n"                  \
      "QP walk's, the SSN tier's and the IPQP subproblem's KKT factors and the\n"                  \
      "rank repair's Gram factor; the\n"                                                           \
      "warm-start predictor's factor and the equality-basis Gram and\n"                            \
      "certificate factors stay on the platform session at every value. The active-set QP kernel\n"\
      "(`experimental.sqp.active_set_kernel`) has no such factor and does not read this option.")

#define HVEN_SQP_TERMINATION_OPTIONS_FIELDS(X)                                                     \
    X(acceptable_stationarity_tol, r_gt(0.0),                                                      \
      "Acceptable-level stationarity tolerance a failure exit's point is labelled against.\n"      \
      "\n"                                                                                         \
      "Acceptable-level stationarity tolerance. Default 1e-4 (100 times the default\n"            \
      "optimality_tol). The options dump prints the value as set; the tier reads the\n"            \
      "larger of it and the convergence tolerance `common.optimality_tol`. On a scaled\n"          \
      "solve the labelled point also passes it in the caller's units, componentwise\n"             \
      "as the convergence test's caller-unit guard reads optimality_tol.")                         \
    X(acceptable_equality_tol, r_gt(0.0),                                                          \
      "Acceptable-level equality tolerance (caller units). Default 1e-4.\n"                        \
      "\n"                                                                                         \
      "Acceptable-level equality tolerance (caller units). Default 1e-4. The options\n"            \
      "dump prints the value as set; the tier reads the larger of it and the\n"                    \
      "convergence tolerance `common.feasibility_tol`.")                                           \
    X(acceptable_inequality_tol, r_gt(0.0),                                                        \
      "Acceptable-level inequality tolerance (bounds included; caller units). Default 1e-4.\n"     \
      "\n"                                                                                         \
      "Acceptable-level inequality tolerance (bounds included; caller units). Default\n"           \
      "1e-4. The options dump prints the value as set; the tier reads the larger of it\n"          \
      "and the convergence tolerance `common.feasibility_tol`.")                                   \
    X(acceptable_complementarity_tol, r_gt(0.0),                                                   \
      "Acceptable-level complementarity tolerance. Default 1e-4.\n"                               \
      "\n"                                                                                         \
      "Acceptable-level complementarity tolerance. Default 1e-4. The options dump\n"               \
      "prints the value as set; the tier reads the larger of it and the convergence\n"             \
      "tolerance `common.optimality_tol`. On a scaled solve the labelled point also\n"             \
      "passes it in the caller's units.")

#define HVEN_SQP_ADVANCED_OPTIONS_FIELDS(X, G)                                                     \
    X(second_order_correction, r_any(),                                                            \
      "Second-order correction: a rejected trial whose violation increased gets one "              \
      "hot-started re-solve before the radius shrinks (the Maratos-effect defense).\n"             \
      "\n"                                                                                         \
      "Second-order correction A/B lever: when ON, a kReject trial whose\n"                        \
      "constraint violation INCREASED gets one hot-started re-solve rescue\n"                      \
      "attempt before the radius shrinks (the Maratos-effect defense; this\n"                      \
      "project's cheap edge over Uno, which omits SOC entirely). Default\n"                        \
      "true. Set false to recover exact non-SOC behaviour. The mechanism is\n"                     \
      "described at sqp_solver.h's SECOND-ORDER CORRECTION note.")                                 \
    X(adaptive_dual_regularization, r_any(),                                                       \
      "Schedule the walk's dual regularization down with the KKT residual instead of "             \
      "leaving it at the engine's fixed value.\n"                                                  \
      "\n"                                                                                         \
      "Adaptive dual regularization A/B lever: when on, schedules\n"                               \
      "QpSolveOverrides::dual_regularization down with the KKT residual instead of leaving\n"      \
      "every walk subproblem at the fixed QpOptions::dual_regularization, which closes\n"          \
      "the fixed-mu accuracy ceiling on a badly scaled active set. Default true;\n"                \
      "false leaves QpSolveOverrides::dual_regularization at its sentinel every major.\n"          \
      "primal_regularization is NOT scheduled by this lever or by anything else. Off under\n"      \
      "`qp_mode` kSsn. The active-set kernel does not read it, and false turns off the\n"          \
      "kernel's automatic selection.")                                                             \
    X(make_strategy, r_text("empty (the funnel) or a factory returning non-null"),                 \
      "EXPERIMENTAL — a non-empty factory (empty, the funnel, is not): no second supported "       \
      "strategy exists, and the seam is not strategy-agnostic: the driver's "                      \
      "dynamic_cast<FunnelStrategy*> sites reserve to the shipped funnel the width retraction "    \
      "when a judged step is not taken, the warm-start width resume and export, the "              \
      "full-step mode and the elastic-step restoration trigger, and the base class's resume "      \
      "default re-initializes.\n"                                                                  \
      "Factory for the globalization strategy, called once per solve. Empty means the funnel.\n"   \
      "\n"                                                                                         \
      "Factory for the globalization strategy, called ONCE PER solve() call;\n"                    \
      "must return a non-null, freshly resettable GlobalizationStrategy\n"                         \
      "(funnel.h) -- returning nullptr is a caller error and solve()\n"                            \
      "throws std::invalid_argument. Default (empty std::function) means\n"                        \
      "FunnelStrategy, KLV's funnel and this project's default\n"                                  \
      "globalization. Two solves never share strategy state.")                                     \
    X(warm_full_step, r_any(),                                                                     \
      "EXPERIMENTAL — on by default, yet no measured warm-chain savings without robustness "       \
      "regressions: never A/B-tested against globalized warm starts, and while armed no "          \
      "funnel inequality constrains the committed iterates.\n"                                     \
      "The full-step-first warm rule: a warm solve begins in the funnel's full-step mode with "    \
      "a watchdog.\n"                                                                              \
      "\n"                                                                                         \
      "The full-step-first warm rule: when on, a solve whose warm-start level\n"                   \
      "resolved to kWarm or above -- never a cold one, and never the 2-argument\n"                 \
      "overload -- begins in funnel.h's full-step mode, with a WATCHDOG\n"                         \
      "that restores the best iterate by max(stationarity, feasibility, complementarity) and "     \
      "hands\n"                                                                                    \
      "the solve back to ordinary funnel globalization the moment the residual grows\n"            \
      "kWarmResidualGrowthMax majors in a row, or kWarmFullStepWindow majors pass\n"               \
      "without a new best. Default true.\n"                                                        \
      "\n"                                                                                         \
      "An A/B lever exactly like second_order_correction and adaptive_dual_regularization: "       \
      "set\n"                                                                                      \
      "false and every warm solve behaves precisely as with the mode off.\n"                       \
      "\n"                                                                                         \
      "IT CANNOT AFFECT a cold solve, a solve whose `warm` failed to resolve, or\n"                \
      "a solve running a caller-supplied strategy that is not a FunnelStrategy --\n"               \
      "the mode is that class's own state. Nor does it ever CERTIFY anything: it\n"                \
      "changes which trials are accepted, never the KKT test that decides\n"                       \
      "kOptimal.")                                                                                 \
    X(elastic_ladder_early_exit, r_any(),                                                          \
      "EXPERIMENTAL — no corpus win established.\n"                                                \
      "Stop the elastic penalty ladder once an escalation leaves the solution where the "          \
      "previous rung left it.\n"                                                                   \
      "\n"                                                                                         \
      "The elastic ladder's stall early-exit, opt-in: when on, the rho escalation\n"               \
      "ladder stops the moment one escalation leaves the augmented solution within\n"              \
      "kElasticStallScale -- a numerical-zero tolerance, not a bit-for-bit test --\n"              \
      "of where the previous rung left it, instead of always spending every rung.\n"               \
      "Default false, and off reproduces the driver's behaviour without the lever\n"               \
      "exactly, everywhere.\n"                                                                     \
      "\n"                                                                                         \
      "Safe to turn on for a problem whose elastic relaxation's relevant slacks\n"                 \
      "are pinned at a real bound over the rho range in play. On a relaxation\n"                   \
      "with a flat augmented objective the ladder ends at an arbitrary point of\n"                 \
      "many equally optimal ones, so turning it on there is a deliberate\n"                        \
      "trajectory choice rather than a free cost cut. No cheap runtime test\n"                     \
      "separates the two cases.\n"                                                                 \
      "\n"                                                                                         \
      "This stop is no proof that a higher weight cannot help: a later rung can still have "       \
      "less\n"                                                                                     \
      "violation, so `elastic_funnel_restoration` does not read it as an exhausted penalty.")      \
    X(crash_basis, r_any(),                                                                        \
      "EXPERIMENTAL — no corpus win established.\n"                                                \
      "Seed the first QP working set from the activity geometry at the start point.\n"             \
      "\n"                                                                                         \
      "The crash basis, OPT-IN: when on, a solve with no working set to start from\n"              \
      "(cold, or seeded without an activity hint) seeds its FIRST QP\n"                            \
      "subproblem's working set from the activity geometry at x0 -- every\n"                       \
      "inequality row geometrically active there, and every variable sitting on a\n"               \
      "finite bound there -- instead of making the engine rediscover them one\n"                   \
      "ratio test at a time. Default FALSE. Read by the walk and the active-set kernel,\n"         \
      "not by the SSN and interior-point tiers.\n"                                                 \
      "\n"                                                                                         \
      "The predicates are not new. Both are the tests this driver already applies\n"               \
      "at every convergence check, at the SAME tolerance (common.feasibility_tol), reused\n"       \
      "verbatim:\n"                                                                                \
      "\n"                                                                                         \
      "    row j seeded    :=  cI_j(x0) >= -common.feasibility_tol\n"                              \
      "    var i at lower  :=  x0(i) - l(i) <= common.feasibility_tol,  l(i) finite\n"             \
      "    var i at upper  :=  u(i) - x0(i) <= common.feasibility_tol,  u(i) finite\n"             \
      "\n"                                                                                         \
      "So there is no new constant to calibrate and no second notion of \"active\"\n"              \
      "in the driver. A variable satisfying both bound tests without being fixed\n"                \
      "is seeded kAtLower -- an arbitrary choice, not a derivation.\n"                             \
      "\n"                                                                                         \
      "The seed is built at the first subproblem only, from that subproblem, with no extra\n"      \
      "model evaluation. With the option off too, the active-set kernel builds the same kind "     \
      "of\n"                                                                                       \
      "start (at qp.feasibility_tol) where it has no working set: in a restoration solve, and\n"   \
      "at the first subproblem of a solve that is not cold.")                                      \
    X(elastic_rung_engine, r_any(),                                                                \
      "EXPERIMENTAL — kTier (kWalk, the default, is not): has not shown the measured win "         \
      "required to ship it on, under which it ships off.\n"                                        \
      "Which engine solves the elastic ladder's rungs. Default `kWalk`: the\n"                     \
      "active-set walk hot-chains rung to rung, which a tier-solved rung cannot\n"                 \
      "(it costs a second symbolic analysis). `kTier` hands each rung to the\n"                    \
      "interior-point kernel on a dedicated `IpqpEngine`, leaving the primary\n"                   \
      "tier's one-analysis-per-solve hoist untouched. Independent of `qp_mode`:\n"                 \
      "the ladder is reachable in every mode.")                                                    \
    X(ipqp_reseed_after_disproval, r_any(),                                                        \
      "After a disproval, offer the fallback's certified dual blocks to the tier's next "          \
      "entry.\n"                                                                                   \
      "\n"                                                                                         \
      "On a disproval, the fallback's certified solution seeds the tier's next\n"                  \
      "entry. The escape drops the tier's cross-major carry; when the elastic\n"                   \
      "ladder then disproves the suspicion (the relaxation shut, so its answer is\n"               \
      "the unrelaxed subproblem's), true offers that solution's dual blocks\n"                     \
      "(`lambda_e`, `lambda_i` and the bound price split into `zl`/`zu`) to the\n"                 \
      "next entry, graded kBaseWarm; the primal block is not carried, because a\n"                 \
      "new major is a new linearization. False restarts cold. Only a disproval\n"                  \
      "seeds: a confirmed infeasibility and a relaxed answer keep the cold path.\n"                \
      "Default false.")                                                                            \
    G(ipqp, ipqp, true)                                                                            \
    X(qp_dump_directory,                                                                           \
      r_text("empty (off) or a directory path; required when qp_dump_policy is on"),               \
      "Directory the QP dump files are written to. Empty is off.\n"                                \
      "\n"                                                                                         \
      "Directory the QP dump files are written to; empty is off, and so is\n"                      \
      "`qp_dump_policy == kOff`. Each qualifying solve of the active-set kernel or of\n"           \
      "the walk -- the major's QP, its SOC re-solve,\n"                                            \
      "the walk's cap retry and certified fallback, each elastic-ladder rung and the kernel's\n"   \
      "check of an optimal end, restoration's included -- writes one new file; format and file\n"  \
      "names in docs/qp-dump-format.md. kSsn and kIpqp solves are not written, nor is a\n"         \
      "subproblem of the kernel with a low-rank quasi-Newton part. The directory is created;\n"    \
      "a path that cannot be created or written, or a file name that already exists, throws\n"     \
      "std::runtime_error out of solve().")                                                        \
    X(qp_dump_policy, r_any(),                                                                     \
      "Which QP solves are dumped.\n"                                                              \
      "\n"                                                                                         \
      "Which QP solves are dumped; default `kOff`.")                                               \
    X(ssn_proximal_carry, r_any(),                                                                 \
      "EXPERIMENTAL — not validated: no benchmark comparison has confirmed it yet.\n"              \
      "Read the proximal carry off an ingested SqpWarmStart for the first SSN subproblem.\n"       \
      "\n"                                                                                         \
      "Read the proximal carry off an ingested SqpWarmStart.\n"                                    \
      "\n"                                                                                         \
      "It gates one thing: whether the first SSN subproblem of a solve starts its\n"               \
      "proximal ladder at `SqpWarmStart::prox_sigma` instead of at 0. The emission\n"              \
      "side is unconditional and this flag does not touch it, so a caller can\n"                   \
      "read the carry without first turning it on. Inert in both directions under\n"               \
      "`qp_mode == QpMode::kWalk`. Default false.")                                                \
    X(ssn_certify_from_face, r_any(),                                                              \
      "EXPERIMENTAL — no bench-label win, and under kLbfgsDamped it certifies B, not the NLP.\n"   \
      "Read the certifying exit's second-order evidence off the face-EQP factorization, saving "   \
      "one factorization.\n"                                                                       \
      "\n"                                                                                         \
      "Read the certifying exit's second-order evidence off the face-EQP\n"                        \
      "factorization the tier-3 refinement already pays for.\n"                                    \
      "\n"                                                                                         \
      "At false (the default) a certifying SSN subproblem pays TWO factorizations\n"               \
      "beyond its Newton steps: ssn_engine.h's own second-order verification and\n"                \
      "QpEngine::refine_on_face's exact face solve. Those two factorize different\n"               \
      "matrices but answer the same question, and refine_on_face already refuses\n"                \
      "on a face whose KKT system fails the inertia gate -- so on every ACCEPTED\n"                \
      "refinement the first is redundant.\n"                                                       \
      "\n"                                                                                         \
      "At true the kernel runs with SsnOptions::defer_certification: the\n"                        \
      "verification attempt is built but not factorized, the face solve runs, and\n"               \
      "an accepted refinement IS the certificate, saving exactly one\n"                            \
      "factorization; a REFUSED refinement falls back to the deferred\n"                           \
      "verification at exactly the shipped cost and on exactly the shipped matrix.\n"              \
      "\n"                                                                                         \
      "The saving is predictable to the unit: total factorizations drop by\n"                      \
      "`SqpCounters::diagnostics.ssn.ssn_refinements` plus the driver's own trust-region gate\n"               \
      "refusals, and nothing else moves. Inert in both directions at kWalk.\n"                     \
      "CURVATURE SOURCE: the subproblem Hessian -- the exact model Hessian under kExact; "         \
      "under\n"                                                                                    \
      "SqpHessianMode::kLbfgsDamped the PD quasi-Newton B, so this certifies B, not the NLP.")     \
    X(ssn_sigma_rule, r_any(),                                                                     \
      "EXPERIMENTAL — kResidualArmed (kLadder, the default, is not): adopted after a benchmark "   \
      "comparison as a bounded-downside option; the terms for promoting it to the default are "    \
      "not yet met.\n"                                                                             \
      "The SSN regularization (sigma) rule.\n"                                                     \
      "\n"                                                                                         \
      "The two SSN rule levers. Forwarded verbatim onto the SsnOptions every\n"                    \
      "subproblem is solved with (sqp_solver.h's `ssn_options`), where each\n"                     \
      "one's mechanism is derived. Both are inert at\n"                                            \
      "`qp_mode == QpMode::kWalk`, and each defaults to the shipped\n"                             \
      "iteration's own setting.")                                                                  \
    X(ssn_infeasibility_rule, r_any(),                                                             \
      "EXPERIMENTAL — kFarkasGated (kSymptoms, the default, is not): the re-derivation of its "    \
      "1e-4 threshold, required before it can be promoted, has not been run.\n"                    \
      "What turns an SSN infeasibility suspicion into an exit.\n"                                  \
      "\n"                                                                                         \
      "What turns an SSN infeasibility suspicion into an exit; see\n"                              \
      "SsnInfeasibilityRule. Same forwarding and same kWalk inertness.")                           \
    X(max_consecutive_qp_failures, r_ge(1.0),                                                      \
      "Subproblem failures in a row the driver routes at one iterate before the next one ends "    \
      "the solve.\n"                                                                               \
      "\n"                                                                                         \
      "How many subproblem failures IN A ROW the driver may route at one iterate\n"                \
      "(shrink the radius, reseed from the failed solve's working set, continue)\n"                \
      "before the next one ends the solve. 1 routes the first failure and ends\n"                  \
      "on the second. Default 3. Must be >= 1.\n"                                                  \
      "\n"                                                                                         \
      "The count is cleared by a `kOptimal` subproblem, so the budget is per run\n"                \
      "of consecutive failures, not per solve; the run reached is\n"                               \
      "`SqpCounters::diagnostics.qp_failures_in_a_row_peak` and the total routed\n"                            \
      "`SqpCounters::qp_failures_routed`. The radius floor still applies to a\n"                   \
      "routed failure as to a rejection: a shrink below `trust_region_min` raises a\n"             \
      "restoration request at any budget. A failed solve that returned an unusable\n"              \
      "iterate ends the solve at any budget. Not a curvature source\n"                             \
      "(docs/counters.md). A caller who must bound the work per solve bounds it\n"                 \
      "with `common.max_iterations` and the QP's own cap.")                                        \
    X(qp_iteration_limit_retry, r_any(),                                                           \
      "EXPERIMENTAL — no corpus win established.\n"                                                \
      "Re-solve a subproblem that spent its whole minor budget, once, at twice the\n"              \
      "cap. Default false: the retry is never attempted and no second engine is\n"                 \
      "built.\n"                                                                                   \
      "\n"                                                                                         \
      "`QpStatus::kIterationLimit` means the subproblem ran out of minors, not that its\n"         \
      "arithmetic failed. At true, a subproblem the walk answered with `kIterationLimit`\n"        \
      "and whose returned iterate is usable is re-solved before it counts as a\n"                  \
      "failure: the same subproblem and radius, warm from the capped solve's\n"                    \
      "working set (never its point), with an explicit `QpOptions::max_iterations` of\n"           \
      "twice the cap that solve resolved. If the retry converges the major\n"                      \
      "proceeds; if it hits the doubled cap too, the ordinary failure routing\n"                   \
      "runs. Scoped to the walk: a tier exit under `kSsn`/`kIpqp` is left alone,\n"                \
      "those tiers carry their own budgets. A retry that does not help costs one\n"                \
      "more walk of at most the doubled cap plus its engine's first\n"                             \
      "factorization, folded into `qp_minor_iters` and `factorizations`;\n"                        \
      "`SqpCounters::diagnostics.qp_cap_retries` and `qp_maxiter_exits` report it. Not a\n"                    \
      "curvature source (docs/counters.md).")                                                      \
    X(qp_failure_step, r_any(),                                                                    \
      "Judge a failed walk or kernel subproblem's usable iterate as a trial step.\n"               \
      "\n"                                                                                         \
      "At true, a failed walk or active-set kernel subproblem's usable iterate p != 0 "            \
      "is judged by the\n"                                                                         \
      "unchanged strategy as a trial step when it predicts a decrease or halves a\n"               \
      "violation above `common.feasibility_tol`. Accepted: taken with the\n"                       \
      "multipliers kept (the failed solve's are not trusted), no radius growth, no\n"              \
      "SOC. Rejected: routed, not charged to `max_consecutive_qp_failures`. Certifies\n"           \
      "nothing: the KKT test runs on every major as usual. Not consulted in the\n"                 \
      "full-step mode. False routes every failure without taking its step.\n"                      \
      "Default true.\n"                                                                            \
      "@see docs/counters.md (the failed-subproblem step group)")                                  \
    X(equality_basis, r_any(),                                                                     \
      "Split the equality rows into an independent set and a dependent set; every QP carries "     \
      "only the independent set.\n"                                                                \
      "\n"                                                                                         \
      "Split the equality rows into an independent set B and a set D dependent on\n"               \
      "it on the non-fixed columns (`detail/sqp/equality_basis.h`); every QP\n"                    \
      "then carries only B with a projected rhs, and multipliers stay full-size.\n"                \
      "A split that drops nothing leaves every QP byte-identical to off.\n"                        \
      "On a solve with row factors the gap of the rows in D is shared out, and\n"                   \
      "their multipliers are lifted, by least squares weighted with min(1, factor),\n"             \
      "so in your units.\n"                                                                        \
      "`SqpResult::equality_basis` reports what happened. Default true; the split's\n"             \
      "linear algebra is the hven::linear backend's.")                                             \
    X(elastic_witness_start, r_any(),                                                              \
      "EXPERIMENTAL — no corpus cell shown to need it.\n"                                          \
      "Start each elastic walk rung at the feasible witness point.\n"                              \
      "\n"                                                                                         \
      "The elastic walk's feasible start. True starts each elastic walk\n"                         \
      "ladder at the witness point (p_ref, |r| / sigma), feasible by construction\n"               \
      "(`place_elastic_seed_at_witness`, elastic.h), and keeps rung k's x as rung k+1's\n"         \
      "start (only g moves, so it stays feasible). False starts every rung at (0, 0),\n"           \
      "off its own relaxed rows. The tier rung keeps its own chain; the active-set QP kernel\n"    \
      "takes this start for its first rung alone.\n"                                               \
      "@see docs/counters.md (elastic tier)")                                                      \
    X(elastic_last_optimal_rung, r_any(),                                                          \
      "EXPERIMENTAL — no corpus cell shown to need it.\n"                                          \
      "A ladder rung that fails above a solved rung reports the solved rung instead.\n"            \
      "\n"                                                                                         \
      "The last optimal rung. True: a ladder rung that fails above a\n"                            \
      "solved rung reports the solved rung (an optimal l1-penalty step at the lower\n"             \
      "rho) instead of the failure; `SqpCounters::diagnostics.elastic_last_rung_fallbacks`.\n"                 \
      "Under the fallback the report's qp_minor_iters / qp_factorizations are the solved\n"        \
      "rung's while the counters also fold the failing rung's cost; the fallback counter\n"        \
      "reconciles them. The active-set QP kernel does this at either value.")                      \
    X(elastic_funnel_restoration, r_any(),                                                         \
      "Request restoration when an elastic step that is the linearized-violation minimizer "       \
      "(the ladder's penalty exhausted) at an infeasible iterate cannot pass the funnel's "        \
      "sufficient decrease.\n"                                                                     \
      "\n"                                                                                         \
      "The elastic step's funnel restoration (2026-12 restoration speed). True: an "               \
      "elastic-tier\n"                                                                             \
      "step rejected by the funnel's h-type sufficient decrease (Eq. (12)) requests "              \
      "restoration at\n"                                                                           \
      "once, instead of shrinking the radius, when all of: the iterate is infeasible\n"            \
      "(h > feasibility_tol, or a row is off in the caller's units); the elastic ladder is "       \
      "exhausted (`ElasticLadderReport::\n"                                                        \
      "weight_exhausted`: it ended at its maximum penalty with the last increase moving the\n"     \
      "violation bound by under 0.1%, in either direction), which reads the step as the "          \
      "linearized-violation minimizer inside the\n"                                                \
      "radius; the restoration entry rule would admit the request right now (else the shrink\n"    \
      "route runs, as with the lever off); and the step's own linearized violation exceeds\n"      \
      "`kFunnelBeta` times the funnel width. The least linearized violation attainable inside "    \
      "the\n"                                                                                      \
      "radius does not fall as the radius shrinks, so no smaller radius can satisfy the test "     \
      "(the\n"                                                                                     \
      "funnel and filter methods enter restoration on an incompatible subproblem; KLV, "           \
      "Fletcher &\n"                                                                               \
      "Leyffer). Evidence, not proof, that the step is the minimizer. False: the rejection "       \
      "shrinks\n"                                                                                  \
      "the radius toward the floor as any other.")                                                 \
    X(restoration_resume_reduction, r_closed_open(0.0, 1.0),                                       \
      "Sufficient-reduction resume fraction of the entry violation. 0 is off.\n"                   \
      "\n"                                                                                         \
      "The sufficient-reduction resume, a fraction in [0, 1); 0 = off. Default 0.1.\n"             \
      "At k > 0 the restoration phase also resumes at a point with\n"                              \
      "`h_r <= k * restoration_h_in` and its box held, when the sub-solve certified\n"             \
      "nothing (kNumericalError, kStalled, the phase's own work limit, or a kOptimal inside\n"     \
      "the no-claim margin); the point read is the phase's best-h point.\n"                        \
      "The funnel restoration exit (KLV Sec. 3) rather than feasibility; such an\n"                \
      "entry is counted in `SqpCounters::diagnostics.restoration_reduction_resumes`. `validate()`\n"           \
      "refuses a value outside [0, 1) and a NaN.")                                                 \
    X(restoration_stall_factorizations, r_ge(0.0),                                                 \
      "The restoration phase's stall window: the phase ends when its best violation has not "      \
      "fallen by 10% over this many units of work and at least five passes; a window of 0 "        \
      "means after five passes.\n"                                                                 \
      "\n"                                                                                         \
      "The restoration phase's stall window, in units of work; >= 0, default 5000. A unit is a\n"  \
      "factorization; on the active-set kernel, the default QP engine, it is a minor\n"            \
      "iteration, for a subproblem there can need no factorization at all.\n"                      \
      "The phase ends when its best parent violation (over every phase iterate) has not "          \
      "fallen\n"                                                                                   \
      "by at least 10% over the last this-many units, measured against a reference "      \
      "at\n"                                                                                       \
      "least five passes back: a stall verdict rests on at least six passes of the\n"              \
      "current run, so a window of 0 means \"after five passes\". A regularized restart starts "   \
      "a\n"                                                                                        \
      "fresh window but keeps the best. A stalled phase ends at its best-h point; one the\n"       \
      "resume tests refuse ends the solve kStalled beside StopReason::kRestorationStalled.\n"      \
      "The caller's `common.max_factorizations` stays the hard cap on the whole solve.")           \
    X(lbfgs_update_on_reject, r_any(),                                                             \
      "EXPERIMENTAL — not yet swept inside the quasi-Newton program.\n"                            \
      "Under kLbfgsDamped, also offer the pair of a rejected trial.\n"                             \
      "\n"                                                                                         \
      "Under kLbfgsDamped, also offer the pair of a REJECTED trial (one extra\n"                   \
      "gradient/Jacobian evaluation per rejection). False (default) offers accepted\n"             \
      "pairs only.")                                                                               \
    X(lbfgs_nonlinear_only, r_any(),                                                               \
      "EXPERIMENTAL — not yet swept inside the quasi-Newton program.\n"                            \
      "Under kLbfgsDamped, let B act on the nonlinear variables only.\n"                           \
      "\n"                                                                                         \
      "Under kLbfgsDamped, let B act on the NONLINEAR variables only -- those the model's\n"       \
      "declared Lagrangian-Hessian pattern touches -- with zero curvature on the rest, as\n"       \
      "every Lagrangian Hessian has there (Gill, Murray & Saunders, SIAM Review 47 (2005),\n"      \
      "section 2). Falls back to every variable when the pattern touches all of them or\n"         \
      "none. Read in no other mode.")                                                              \
    X(max_lbfgs_full_memory_dimension, r_ge(0.0),                                                  \
      "EXPERIMENTAL — not yet swept inside the quasi-Newton program.\n"                            \
      "Under kLbfgsDamped, a full-memory damped BFGS replaces the L-BFGS window at or below "      \
      "this dimension. 0 is never.\n"                                                              \
      "\n"                                                                                         \
      "Under kLbfgsDamped, a FULL-MEMORY damped BFGS B (dense, every pair kept) replaces\n"        \
      "the L-BFGS window whenever the quasi-Newton dimension -- the nonlinear variables\n"         \
      "under `lbfgs_nonlinear_only`, else every structural variable -- is at most this; it\n"      \
      "enters the QP as a dense block of H, with no lift, and is Oren-Luenberger\n"                \
      "self-scaled (qn_models.h). 0 = never. Default 400. Read in no other mode. `validate()`\n"   \
      "refuses a negative value.")                                                                 \
    X(restoration_curvature, r_any(),                                                              \
      "The curvature the restoration phase's QPs carry.\n"                                         \
      "\n"                                                                                         \
      "The curvature the restoration phase's QPs carry; see SqpRestorationCurvature.\n"            \
      "\n"                                                                                         \
      "The feasibility wrapper minimizes the l1 violation, so its multipliers are\n"               \
      "subgradient selectors that do not shrink with the violation and the\n"                      \
      "curvature sum lambda_i hess c_i stays full-sized and indefinite: a\n"                       \
      "restoration QP may be nonconvex at every major of the phase.\n"                             \
      "\n"                                                                                         \
      "The regularized curvature is B = mu D^2 on the x-block, mu(x) = min(1, h(x)) (a\n"          \
      "Levenberg-Marquardt parameter proportional to the residual norm; Yamashita\n"               \
      "& Fukushima 2001; Fan & Yuan 2005), with D = diag(min(1, 1/|x_i|)) at the\n"                    \
      "phase's start point (inside the bounds). Every restoration QP is then convex. Only the\n"  \
      "model changes: the wrapper's objective, constraints, gradients and the\n"                   \
      "infeasibility certificate are the same, and the sub-solve runs the\n"                       \
      "exact-Hessian path whatever `hessian_mode` is. Alone it converges only\n"                   \
      "linearly, and slowly from far away, so it is reached only through the switch below\n"      \
      "(the whole-phase `kRegularized` was removed in 0.2.0).\n"                                   \
      "\n"                                                                                         \
      "kModelThenRegularized (the default) runs the phase on the exact model and\n"                \
      "switches to the regularized curvature, from the point it stands at, on the first of two\n" \
      "triggers inside its sub-solve (`SqpCounters::diagnostics.restoration_curvature_switches`):\n"           \
      "  1. a walk subproblem's answer (the elastic tier's, where that tier took\n"                \
      "     the subproblem) is kIterationLimit or kNumericalError;\n"                              \
      "  2. the elastic tier is exhausted and raises the nested restoration\n"                     \
      "     request, which is never serviced inside a phase.\n"                                    \
      "The switch restarts the phase only when budget remains and the model is\n"                  \
      "finite at that point; otherwise the stopped sub-solve's exit stands. A phase\n"             \
      "that meets neither trigger is identical to kModel. Under kLbfgsDamped it is\n"              \
      "kModel: that phase's quasi-Newton model is convex by construction.")                        \
    X(max_restoration_entries, r_ge(0.0),                                                          \
      "Restoration entries allowed per solve. 0 refuses restoration.\n"                            \
      "\n"                                                                                         \
      "Restoration entries allowed per SOLVE (the interior-point engine's\n"                       \
      "`max_restoration_entries` counts per phase). Default 10; must be >= 0; 0\n"                 \
      "refuses restoration: the first request ends the solve kNumericalError, as\n"                \
      "a refused later request does.\n"                                                            \
      "\n"                                                                                         \
      "1 is the once-per-solve rule: a second restoration request is refused and\n"                \
      "the solve ends kNumericalError. Above 1 a later request is serviced, as in\n"               \
      "the filter and funnel methods (Fletcher & Leyffer, Math. Program. 91 (2002);\n"             \
      "[KLV], funnel.h), but only when the main loop has accepted at least one\n"                  \
      "step since the previous resume. Every phase draws on the same\n"                            \
      "`common.max_iterations` budget, and each resume re-bases the funnel (KLV\n"                 \
      "Algorithm 2).")                                                                             \
    X(max_restoration_escapes, r_ge(0.0),                                                          \
      "Second-order escapes from a refuted restoration certificate allowed per entry.\n"           \
      "\n"                                                                                         \
      "Second-order ESCAPES allowed per restoration entry. Default 3;\n"                           \
      "must be >= 0.\n"                                                                            \
      "\n"                                                                                         \
      "A kOptimal restoration sub-solve at a point that still violates the constraints is\n"       \
      "first-order evidence of local infeasibility only. Before the solve ends there, the\n"       \
      "point is checked against the second-order necessary condition of the feasibility\n"         \
      "problem on its critical cone\n"                                                             \
      "(detail/sqp/globalization/second_order_certificate.h). A check that cannot decide\n"        \
      "lets the solve end (SecondOrderCheckState::kLimited). Where it finds a point of lower\n"    \
      "violation, the point is refused and the phase restarts from the lower one -- an ESCAPE.\n"  \
      "It looks along a straight line on which the composite second derivative of the\n"           \
      "violation is negative, and asks that the violation decreases at three shrinking scales.\n"  \
      "With exact second derivatives, where that gives no answer, it also looks along curved\n"    \
      "paths that keep constraints at their kink, and asks for one value lower by more than an\n"  \
      "allowance for rounding. With quasi-Newton second derivatives the curvature is a\n"          \
      "differenced reading and only straight lines are tried. An escape is taken because the\n"    \
      "new point is lower; that does not prove that the refused one is no local minimizer of\n"    \
      "the violation. The check runs only at such a point, so a solve that\n"                      \
      "never reaches one is untouched. Once an entry has escaped this many times a further\n"      \
      "refuted point ends the solve kNumericalError (a failed restoration); 0 therefore\n"         \
      "keeps the check and never escapes. Together with `max_restoration_entries` this\n"          \
      "bounds the escapes of one solve by their product.")                                         \
    X(trust_region_growth, r_any(),                                                                \
      "When an accepted step earns the trust-region radius a larger value.\n"                      \
      "\n"                                                                                         \
      "The trust-region growth rule. Default kRatio.")                                             \
    X(ssn_farkas_residual_tol, r_open(0.0, 1.0),                                                   \
      "SSN Farkas certificate's relative-residual threshold (kFarkasGated only). In (0, 1).")      \
    X(ssn_uncertain_tol, r_closed_open(0.0, 1.0),                                                  \
      "SSN uncertain-set entering threshold on |alpha - beta|. 0 disables the set.\n"              \
      "\n"                                                                                         \
      "SSN uncertain-set entering threshold on |alpha - beta|; 0 disables the set. In [0, 1).")    \
    X(ssn_levenberg_marquardt_scale, r_gt(0.0),                                                    \
      "SSN Levenberg-Marquardt sizing coefficient c (residual sigma rules only). Finite, > 0.")    \
    X(ssn_levenberg_marquardt_exponent, r_closed(1.0, 2.0),                                        \
      "SSN Levenberg-Marquardt sizing exponent p in c * min(r, r^p). In [1, 2].")                  \
    X(restoration_elastic_seed, r_any(),                                                           \
      "Offer the elastic ladder's step as a restoration candidate at the ladder-unusable site.")   \
    X(elastic_rho_initial_headroom_rungs, r_closed(1.0, 6.0),                                      \
      "Rungs of the penalty ladder the evidence-placed first rung leaves below the ceiling.\n"     \
      "\n"                                                                                         \
      "Escalation headroom, in rungs of the penalty ladder, the evidence-placed first rung "       \
      "leaves\n"                                                                                   \
      "below the ladder ceiling. Integer in [1, 6].")                                              \
    X(adaptive_dual_regularization_max, r_closed(1e-12, 1.0),                                      \
      "Ceiling of the adaptive dual-regularization schedule.\n"                                    \
      "\n"                                                                                         \
      "Ceiling of the adaptive dual-regularization schedule (read when\n"                          \
      "`adaptive_dual_regularization` is on). Finite, in [1e-12, 1].")

#define HVEN_SQP_OPTIONS_FIELDS(X, G)                                                              \
    G(common, common, false)                                                                       \
    G(termination, sqp_termination, false)                                                         \
    X(trust_region_initial, r_gt(0.0, false),                                                      \
      "The l-infinity trust-region radius the first subproblem is given. +inf means no trust "     \
      "region.\n"                                                                                  \
      "\n"                                                                                         \
      "The l-infinity trust-region radius the FIRST subproblem of a solve is\n"                    \
      "given. Default 1.0. Must be > 0; +inf is legal and means \"no trust\n"                      \
      "region\" (QpSolveOverrides' own sentinel), though an indefinite\n"                          \
      "subproblem is then generally unbounded and the engine reports\n"                            \
      "kNumericalError rather than a step. See the TRUST REGION note above.")                      \
    X(trust_region_max, r_text("> 0; >= trust_region_initial unless that is +inf"),                \
      "Ceiling the growth rule expands the radius toward; the value a +inf initial radius's "      \
      "first shrink lands on.\n"                                                                   \
      "\n"                                                                                         \
      "Ceiling the growth rule expands the radius toward, and the value a\n"                       \
      "+inf trust_region_initial's FIRST shrink resolves to (inf/2 is inf, so the shrink\n"        \
      "rule needs a finite landing value the first time it fires). Default\n"                      \
      "1e10. Must be >= trust_region_initial, unless trust_region_initial is +inf (then "          \
      "exempt).")                                                                                  \
    X(trust_region_min, r_gt(0.0),                                                                 \
      "The radius floor: a shrink below it raises a restoration request. Must be <= "              \
      "trust_region_initial and trust_region_max.\n"                                               \
      "\n"                                                                                         \
      "The radius FLOOR. A shrink that would take the radius below this\n"                         \
      "value does not clamp and re-solve -- it raises a restoration request\n"                     \
      "instead (KLV Algorithm 4's \"alpha < alpha_min\" trigger, in its\n"                         \
      "trust-region form). Default 1e-10, chosen four orders below the\n"                          \
      "default common.optimality_tol/common.feasibility_tol resolution and far below\n"            \
      "trust_region_initial so reaching it is evidence rather than noise -- see the TRUST "        \
      "REGION\n"                                                                                   \
      "note above for the derivation. Must be > 0 and <= both trust_region_initial and\n"          \
      "trust_region_max.")                                                                         \
    X(caller_step_limit, r_ge(0.0),                                                                \
      "Caller-unit step limit r: every QP's variable box is narrowed to |dx_j| <= r * (1 + "       \
      "|x_j|). 0 is off.\n"                                                                        \
      "\n"                                                                                         \
      "The caller-unit step limit r, default 0 = off; SQP-only (the interior-point solver has "    \
      "no\n"                                                                                       \
      "trust region, column layer or walk QP). When > 0, every QP's variable box is narrowed "     \
      "to\n"                                                                                       \
      "|dx_j| <= r * (1 + |x_j|), x_j the iterate in caller units, divided by the column "         \
      "factor\n"                                                                                   \
      "d_j under column scaling. It binds the active-set kernel, kWalk, kSsn and kIpqp, the "      \
      "SOC re-solve, the "                                                                         \
      "elastic\n"                                                                                  \
      "ladder and the restoration phase's x-block (its slacks are not limited). Where the "        \
      "limit\n"                                                                                    \
      "and the declared box do not intersect, that variable keeps its declared box. A "            \
      "variable\n"                                                                                 \
      "pinned at a limit side is reported free with z = 0 and counts as trust-region-binding. "    \
      "The\n"                                                                                      \
      "trust region stays in engine units (|dx_j| <= d_j * radius). Must be finite and >= 0.")     \
    G(qp, qp, false)                                                                               \
    X(qp_mode, r_any(),                                                                            \
      "EXPERIMENTAL — kSsn and kIpqp (kWalk, the default, is not): neither has a corpus cost "     \
      "win (both lost on cost at A4-0), and kSsn has no named robustness niche.\n"                 \
      "Which QP engine the driver's subproblems go through. kWalk, the default, is the\n"          \
      "active-set method: the active-set kernel, or the walk (walk_engine.h) where\n"              \
      "experimental.sqp.active_set_kernel says so (docs/qp-subproblems.md); kSsn selects the\n"    \
      "semismooth-Newton kernel (ssn_engine.h); kIpqp selects the interior-point\n"                \
      "tier (detail/qp/ipqp/ipqp_engine.h) -- see QpMode::kIpqp's own doc comment above.")         \
    X(row_scaling, r_any(),                                                                        \
      "EXPERIMENTAL — true: no win shown for row-alone scaling.\n"                                 \
      "The problem-scaling layer: solve a diagonally rescaled problem, results mapped back to "    \
      "caller units.\n"                                                                            \
      "\n"                                                                                         \
      "The problem-scaling layer, OPT-IN. When on, the engine solves a diagonally\n"               \
      "rescaled problem -- the objective and each constraint row put into units\n"                 \
      "taken from the derivatives at the start point -- and maps every exported\n"                 \
      "quantity back to the caller's units at the export boundary. The declared\n"                 \
      "problem is never modified.\n"                                                               \
      "\n"                                                                                         \
      "Default false.\n"                                                                           \
      "\n"                                                                                         \
      "When on, the contract differs, not only the performance: the convergence test gates on\n"   \
      "the SCALED residuals, while `SqpResult`'s four terminal KKT fields, its\n"                  \
      "`f`, its multiplier blocks and every history row report CALLER-scale\n"                     \
      "values. A kOptimal also needs the tolerances met in the caller's units (v0.2.2): each\n"    \
      "row residual over its row factor <= common.feasibility_tol; each caller-unit\n"             \
      "stationarity component within common.optimality_tol; and the complementarity\n"             \
      "over the objective factor <= common.optimality_tol (refusals counted in\n"                  \
      "SqpCounters::scaled_convergence_refusals; the refusal route is column_scaling's). The test\n" \
      "reads the scaled numbers and the result is measured from the returned multipliers, and the\n"\
      "two can differ by rounding. So the finished answer is compared with the returned measures:\n"\
      "where they miss the tolerances of kOptimal the solve ends kAcceptable or kStalled, and the\n"\
      "message says so (see common.optimality_tol).\n"                                             \
      "`SqpScalingReport` carries both the\n"                                                      \
      "factors and the scaled residual the scaled test read.")                                     \
    X(scaling_max_gradient, r_gt(0.0),                                                             \
      "The inf-norm the scaled objective gradient and each scaled Jacobian row\n"                  \
      "are aimed at. Default 100.0, following IPOPT's\n"                                           \
      "`nlp_scaling_max_gradient` in name and value. Must be finite and > 0.\n"                    \
      "Read only when the row layer runs: `row_scaling`, or column_scaling kAuto's\n"              \
      "engagement of it.")                                                                         \
    X(scaling_factor_max, r_ge(1.0),                                                               \
      "Symmetric clamp on every row-layer factor, to [1/limit, limit].\n"                          \
      "\n"                                                                                         \
      "Symmetric clamp on every factor the rule produces: each is confined to\n"                   \
      "[1/scaling_factor_max, scaling_factor_max]. Default 1e12 -- twelve\n"                       \
      "orders each way. Must be finite and >= 1. Read when the row layer runs\n"                   \
      "(`row_scaling`, or column_scaling kAuto's engagement) and by kAuto's column rule;\n"        \
      "kAlways's column factors are clamped by `column_scaling_factor_max` instead.\n"             \
      "\n"                                                                                         \
      "It is what bounds the damage from the rule being TWO-SIDED\n"                               \
      "(problem_scaling.h): a start point that is genuinely near-stationary has\n"                 \
      "its objective gradient AMPLIFIED, and without a ceiling that amplification\n"               \
      "is unbounded.")                                                                             \
    X(column_scaling, r_any(),                                                                     \
      "EXPERIMENTAL — kAlways (kAuto, the default, and kOff are not): no problem class shown "     \
      "where unconditional scaling beats the gated kAuto rule.\n"                                  \
      "The column (variable) layer of problem scaling. When it fires the\n"                        \
      "engine solves the problem in the variables x~ = x / d, d the power-of-two column\n"         \
      "half of a Ruiz equilibration of [Je; Ji] at the start point\n"                              \
      "(detail/sqp/column_scaling.h); restoration, the trust region and the funnel\n"              \
      "all run in x~, and every exported quantity is mapped back.\n"                               \
      "\n"                                                                                         \
      "What changes when it fires: the trust region is an l-infinity box in x~, i.e.\n"            \
      "|dx_j| <= d_j * radius; the convergence test gates on the scaled stationarity\n"            \
      "and, beside it, on the CALLER-unit feasibility (rows and box) <= "                          \
      "common.feasibility_tol, so\n"                                                               \
      "a kOptimal point is feasible for the problem the caller posed; `SqpResult::x`, `z`, "       \
      "the\n"                                                                                      \
      "multipliers and the terminal residuals are in caller units, re-measured on the "            \
      "caller's\n"                                                                                 \
      "model. History rows (the trace's `iter` `_caller` keys) carry stationarity and\n"           \
      "feasibility in the caller's units -- each variable's residual divided by its obj * "        \
      "d_j,\n"                                                                                     \
      "rows and box unscaled -- and step_norm and tr_radius in the engine's; the trace's "         \
      "tested\n"                                                                                   \
      "keys are the engine's. Iteration events' scalar diagnostics stay in the engine's units "    \
      "for\n"                                                                                      \
      "the x-dependent columns (stationarity, step_norm; and feasibility when the row layer "      \
      "is\n"                                                                                       \
      "off); an event's x and z are mapped, at depth 1 in their first n entries. A warm start\n"   \
      "crosses as x / d, z * d; its radius, regularization, hot factorization and prox centre "    \
      "are\n"                                                                                      \
      "not carried (they are scaled-space state).\n"                                               \
      "\n"                                                                                         \
      "A kOptimal on a scaled solve (column factors, the row/objective layer, or both) also\n"     \
      "needs every caller-unit stationarity component to be <= common.optimality_tol, whatever the\n" \
      "size of the terms it sums (a guard against a factor that hides an O(1) gradient), and the\n" \
      "complementarity over the\n"                                                                 \
      "objective factor to be <= common.optimality_tol. A point whose stationarity they refuse has\n" \
      "its row prices re-estimated at the same x (SqpCounters::diagnostics.stationarity_polishes,\n" \
      "adopted only when every test passes; a point refused by complementarity alone is not\n"    \
      "polished, the estimate being a stationarity fit); otherwise the\n"                                                  \
      "refusal is counted in SqpCounters::scaled_convergence_refusals, and a window of\n"          \
      "kRefusalStallWindow (10) refused majors that each left x unchanged to rounding level\n"     \
      "(componentwise |dx_j| <= 10 eps max(1, |x_j|)) while the refusing measure did not fall by "  \
      "10% ends\n"                                                                                 \
      "the solve kStalled (StopReason::kCallerStationarityStalled; the message names the measure "   \
      "that refused); a moving iterate, or the "                                                   \
      "entry\n"                                                                                    \
      "of an elastic/restoration phase, restarts the window. The polish is polled against\n"       \
      "common.max_factorizations before it factorizes and each factorization is charged to\n"      \
      "SqpCounters::factorizations. A rule that\n"                                                 \
      "would fire is confirmed by a second Jacobian read at x + 0.1 max(1, |x|); if the "          \
      "entrywise\n"                                                                                \
      "max of the two reads does not fire, nothing is installed. A confirmation that cannot be "   \
      "made\n"                                                                                     \
      "(no finite probe point, a read that throws EvaluationError, a non-finite Jacobian entry "   \
      "in\n"                                                                                       \
      "it) also installs nothing.\n"                                                               \
      "\n"                                                                                         \
      "THE DECISION TRAVELS WITH THE WARM START (SqpWarmStart::column_factors): a\n"               \
      "warm start the ingest gate admits and that carries a decision is solved under\n"            \
      "it, without the rule; so is a decision of \"unscaled\". Only the native\n"                  \
      "SqpWarmStart carries it: the WarmStart payload route and interior-point\n"                  \
      "crossover warm starts re-read the rule.\n"                                                  \
      "A carried decision is taken only under the policy that made it (mode, gate, factor "        \
      "limit):\n"                                                                                  \
      "under any other the rule and its confirmation read run again at the warm point.\n"          \
      "\n"                                                                                         \
      "COST: whenever the rule runs, one Jacobian evaluation at the start point,\n"                \
      "counted in `evals_values` as the warm-start probe's is (none on a carried\n"                \
      "decision), and a second one (the confirmation read) when that one fires; a solve that "     \
      "fires\n"                                                                                    \
      "also pays one full evaluation at the end (the caller-unit re-measurement, "                 \
      "`evals_full`), two\n"                                                                       \
      "under kAuto, whose row layer re-measures too.\n"                                            \
      "\n"                                                                                         \
      "Default kAuto. kAuto's engagement of the row\n"                                             \
      "layer uses the one-sided objective rule (problem_scaling.h,\n"                              \
      "`amplify_objective`) unless `row_scaling` is on.")                                          \
    X(column_scaling_threshold, r_ge(1.0),                                                         \
      "kAuto's gate: the column factors' max/min spread at which a problem counts as badly "       \
      "scaled.\n"                                                                                  \
      "\n"                                                                                         \
      "kAuto's gate: the column factors' spread (max d / min d over columns with\n"                \
      "Jacobian data) at or above which a problem counts as badly scaled. Default\n"               \
      "2^26 = 1/sqrt(machine epsilon), the spread past which the smaller columns'\n"               \
      "contributions keep fewer than half of a double's digits. A mesh transcription's\n"          \
      "spread grows like its node count (control columns enter every defect row as\n"              \
      "O(h)), and 2^26 leaves that growth unscaled to about 4e7 nodes. Must be finite\n"           \
      "and >= 1. Read only under kAuto.")                                                          \
    X(column_scaling_factor_max, r_ge(1.0),                                                        \
      "Symmetric clamp on the column factors under kAlways.\n"                                     \
      "\n"                                                                                         \
      "Symmetric clamp on the column factors under `kAlways`: each is confined to\n"               \
      "[1/column_scaling_factor_max, column_scaling_factor_max]. Default 1024 (2^10), so the\n"    \
      "kAlways spread is at most 2^20, below kAuto's default gate 2^26. A column factor also\n"    \
      "scales the trust region in caller units (|dx_j| <= d_j * radius). Not read under "          \
      "kAuto,\n"                                                                                   \
      "whose column factors `scaling_factor_max` clamps (up to 2^39 at its default). Must be\n"    \
      "finite and >= 1.")                                                                          \
    X(project_start_point, r_any(),                                                                \
      "Project the start point onto the declared box, or take it verbatim.\n"                      \
      "Default true.\n"                                                                            \
      "\n"                                                                                         \
      "`solve()` checks `x0`'s size and finiteness, never its box. At true, after\n"               \
      "those refusals and before the first evaluation, `x0` is clamped onto the\n"                 \
      "box (`min(max(x, l), u)`, componentwise), and the number of components that\n"              \
      "lay strictly outside it is reported as `SqpCounters::diagnostics.start_point_clamps`. A\n"              \
      "point already inside its box is untouched. At false an out-of-box `x0` is\n"                \
      "evaluated where it stands, which on a model undefined outside the box\n"                    \
      "returns `kNumericalError` in zero majors.\n"                                                \
      "\n"                                                                                         \
      "It does not weaken the finiteness refusal (a NaN has no projection) or the\n"               \
      "non-finite-iterate exit. A warm solve starts at `warm.x` (including the\n"                  \
      "multipliers-only seed), which since 0.2.2 is projected the same way at true\n"              \
      "and taken verbatim at false; `start_point_clamps` counts the `x0` argument\n"               \
      "only. Not a curvature source (docs/counters.md).")                                                                       \
    X(hessian_mode, r_any(),                                                                       \
      "The curvature source of the subproblems.\n"                                                 \
      "\n"                                                                                         \
      "The curvature source; see SqpHessianMode. Under\n"                                          \
      "kLbfgsDamped the model's eval_hess is never called\n"                                       \
      "(`SqpCounters::diagnostics.eval_hess_calls == 0`), `predicted_decrease` reads B, and every\n"           \
      "second-order reading an engine takes certifies the model B, not the NLP.")               \
    X(lbfgs_memory, r_ge(1.0),                                                                     \
      "EXPERIMENTAL — not yet swept inside the quasi-Newton program.\n"                            \
      "The L-BFGS window length m under kLbfgsDamped.\n"                                           \
      "\n"                                                                                         \
      "The L-BFGS window length m (pairs kept) under kLbfgsDamped; read in no other\n"             \
      "mode. Not read either where the model acts on at most\n"                                    \
      "`advanced.max_lbfgs_full_memory_dimension` variables (400 by default): it is a\n"              \
      "full-memory BFGS there. `validate()` refuses a value below 1.")                             \
    G(linear, sqp_linear, false)                                                                   \
    G(advanced, sqp_advanced, true)                                                                \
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

template <class S, class F> void visit_sqp_linear(S &o, const OptionCtx &c, F &f) {
    constexpr std::string_view owner = "SqpLinearOptions";
#define X(m, r, d) f(OptionMeta{c.prefix, #m, d, (r), c.advanced, owner}, o.m);
    HVEN_SQP_LINEAR_OPTIONS_FIELDS(X)
#undef X
}

template <class S, class F> void visit_sqp_termination(S &o, const OptionCtx &c, F &f) {
    constexpr std::string_view owner = "SqpTerminationOptions";
#define X(m, r, d) f(OptionMeta{c.prefix, #m, d, (r), c.advanced, owner}, o.m);
    HVEN_SQP_TERMINATION_OPTIONS_FIELDS(X)
#undef X
}

template <class S, class F> void visit_sqp_advanced(S &o, const OptionCtx &c, F &f) {
    constexpr std::string_view owner = "SqpAdvancedOptions";
#define X(m, r, d) f(OptionMeta{c.prefix, #m, d, (r), c.advanced, owner}, o.m);
#define G(m, t, adv)                                                                               \
    {                                                                                              \
        const std::string p = std::string(c.prefix) + #m + ".";                                    \
        visit_##t(o.m, OptionCtx{p, c.engine, c.advanced || (adv)}, f);                            \
    }
    HVEN_SQP_ADVANCED_OPTIONS_FIELDS(X, G)
#undef G
#undef X
}

/// @brief Calls `f(const OptionMeta &, T &value)` for every field of @p o, in declaration order, a
///        nested struct flattened under its member name (`common.`, `qp.`, `linear.`,
///        `advanced.`, `advanced.ipqp.`).
///
/// Typed access, for the dump, the metadata and the bindings; there is no string-to-field setter.
/// @p o may be const.
template <class S, class F>
    requires std::is_same_v<std::remove_const_t<S>, hven::SqpOptions>
void for_each_option(S &o, F &&f) {
    constexpr std::string_view owner = "SqpOptions";
    const OptionCtx root{"", OptionEngine::kSqp, false};
#define X(m, r, d) f(OptionMeta{root.prefix, #m, d, (r), root.advanced, owner}, o.m);
#define G(m, t, adv)                                                                               \
    {                                                                                              \
        const std::string p = std::string(root.prefix) + #m + ".";                                 \
        visit_##t(o.m, OptionCtx{p, root.engine, root.advanced || (adv)}, f);                      \
    }
    HVEN_SQP_OPTIONS_FIELDS(X, G)
#undef G
#undef X
}

} // namespace hven::detail

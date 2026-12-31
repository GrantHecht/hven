// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

#pragma once

/// @file
/// @brief The SQP engine's options, as one value.
///
/// `SqpOptions` is an aggregate: write the fields you care about and hand the
/// whole value to the `SqpSolver` constructor or to `set_options()`, which
/// validate it.
///
///     SqpOptions o;
///     o.common.optimality_tol = 1e-8;
///     o.common.verbosity = Verbosity::kIterations;
///     SqpSolver solver(o);
///
/// Tiers (docs/stability.md). hven follows semantic versioning. While the version is 0.x, a minor
/// release (0.x -> 0.(x+1)) may contain breaking changes and a patch release may not. From 1.0.0, a
/// breaking change requires a new major version. A BREAKING release is a minor release while hven
/// is 0.x, a major release from 1.0.0. The top-level fields, `common` and `linear` are the stable
/// tier: they change only at a breaking release (a patch release may change a default value,
/// declared in the CHANGELOG), and every change is listed in that release's migration guide.
/// `advanced` is the advanced tier: its fields may change at any breaking release without a
/// deprecation period, and never change in a patch release except a default value declared in the
/// CHANGELOG (the layout is fixed within a patch series).

#include <functional>
#include <iosfwd>
#include <limits>
#include <memory>
#include <optional>
#include <string_view>

#include <hven/core/types.h>
#include <hven/linear/dense_policy.h>
#include <hven/qp/qp_options.h>
#include <hven/qp/qp_types.h>
#include <hven/solver/common_options.h>
#include <hven/solver/experimental_options.h>

namespace hven {

/// The globalization strategy interface `SqpAdvancedOptions::make_strategy`
/// returns. Its definition is internal; a caller that implements one includes
/// the internal header that declares it.
namespace detail {
class GlobalizationStrategy;
} // namespace detail

/// @brief Which QP kernel solves the elastic ladder's rungs.
///
/// `kWalk` is the shipped active-set ladder, hot-chained rung to rung; `kTier`
/// solves each rung with the interior-point kernel on a DEDICATED engine
/// instance.
enum class SqpElasticRungEngine { kWalk, kTier };

/// @brief The curvature source of the SQP subproblems.
///
/// `kExact` evaluates the model's Lagrangian Hessian at every subproblem build.
/// `kLbfgsDamped` never calls eval_hess: the subproblem curvature is a damped
/// compact L-BFGS approximation B (detail/sqp/quasi_newton/lbfgs_damped.h),
/// positive definite by construction, carried into every QP engine call through
/// the mixed lift (mixed_lift.h).
enum class SqpHessianMode { kExact, kLbfgsDamped };

/// @brief The VARIABLE (column) half of problem scaling; see
///        SqpOptions::column_scaling and detail/sqp/column_scaling.h.
///
/// `kOff` never scales a variable. `kAlways` installs the rule's column factors
/// whenever they are not all 1 (a decision carried by a warm start replaces the
/// rule, SqpWarmStart::column_factors); the row/objective layer stays as
/// `SqpOptions::row_scaling` says. `kAuto` installs them only on a BADLY scaled
/// problem -- factor spread >= `SqpOptions::column_scaling_threshold` -- and then
/// engages the row/objective layer for that solve too, whatever `row_scaling`
/// says (with the one-sided objective rule when `row_scaling` is off); below the
/// threshold the solve is the `kOff` solve plus the rule's one Jacobian probe.
enum class SqpColumnScaling { kOff, kAlways, kAuto };

/// @brief The CURVATURE the restoration phase's QPs carry; see
///        SqpOptions::restoration_curvature.
///
/// `kModel` gives the restoration sub-solve the solve's own curvature source: the
/// exact Hessian of the feasibility problem's Lagrangian under kExact (the wrapped
/// model's sum lambda_i * hess c_i, with lambda the l1 subgradient selectors), the
/// quasi-Newton B under kLbfgsDamped. `kModelThenRegularized` runs the phase as kModel
/// and restarts it, from the point it stands at, on the REGULARIZED curvature -- the
/// Levenberg-Marquardt model B = mu(x) D^2 on the original variables and no constraint
/// curvature, with mu(x) = min(1, h(x)) (detail/sqp/globalization/restoration.h) -- at
/// the first failed subproblem or exhausted elastic tier inside the phase (the two
/// triggers SqpOptions::restoration_curvature states); under kLbfgsDamped (whose phase
/// QPs are convex by construction) it is kModel.
///
/// `kRegularized` (the regularized curvature for the whole phase) was removed in 0.2.0. The
/// integers are fixed: its 1 is a hole that `validate()` refuses by that name, never reused.
enum class SqpRestorationCurvature {
    kModel = 0,
    kModelThenRegularized = 2,
};

/// @brief When an accepted step earns the trust-region radius a larger value; see
///        SqpAdvancedOptions::trust_region_growth.
///
/// Every arm grows only when the radius was active at the step and finite, and never after a
/// failed subproblem's own step.
enum class SqpTrustRegionGrowth {
    /// The accepted step's actual/predicted objective decrease ratio is at least 0.75.
    kRatio = 0,
    /// `kRatio`, or the accepted step was a feasibility (h-type) step.
    kRatioOrFeasibilityStep,
    /// Any accepted step, with no ratio test.
    kAnyAccepted
};

/// @brief The SQP engine's advanced tier.
///
/// THE ADVANCED TIER: these fields may change at any breaking release without a deprecation
/// period, and never change in a patch release except a default value declared in the CHANGELOG
/// (the layout is fixed within a patch series; docs/stability.md): the QP-tier ladders (IPQP, SSN,
/// elastic), the restoration internals, the quasi-Newton internals and the globalization hook.
///
/// Member comments are generated from `HVEN_SQP_ADVANCED_OPTIONS_FIELDS`; edit the table.
struct SqpAdvancedOptions {
    /// Second-order correction: a rejected trial whose violation increased gets one hot-started
    /// re-solve before the radius shrinks (the Maratos-effect defense).
    ///
    /// Second-order correction A/B lever: when ON, a kReject trial whose
    /// constraint violation INCREASED gets one hot-started re-solve rescue
    /// attempt before the radius shrinks (the Maratos-effect defense; this
    /// project's cheap edge over Uno, which omits SOC entirely). Default
    /// true. Set false to recover exact non-SOC behaviour. The mechanism is
    /// described at sqp_solver.h's SECOND-ORDER CORRECTION note.
    bool second_order_correction = true;

    /// Schedule the walk's dual regularization down with the KKT residual instead of leaving it at
    /// the engine's fixed value.
    ///
    /// Adaptive dual regularization A/B lever: when on, schedules
    /// QpSolveOverrides::dual_regularization down with the KKT residual instead of leaving
    /// every walk subproblem at the fixed QpOptions::dual_regularization, which closes
    /// the fixed-mu accuracy ceiling on a badly scaled active set. Default true;
    /// false leaves QpSolveOverrides::dual_regularization at its sentinel every major.
    /// primal_regularization is NOT scheduled by this lever or by anything else. Off under
    /// `qp_mode` kSsn. The active-set kernel does not read it, and false turns off the
    /// kernel's automatic selection.
    bool adaptive_dual_regularization = true;

    /// EXPERIMENTAL — a non-empty factory (empty, the funnel, is not): no second supported strategy
    /// exists, and the seam is not strategy-agnostic: the driver's dynamic_cast<FunnelStrategy*>
    /// sites reserve to the shipped funnel the width retraction when a judged step is not taken,
    /// the warm-start width resume and export, the full-step mode and the elastic-step restoration
    /// trigger, and the base class's resume default re-initializes.
    /// Factory for the globalization strategy, called once per solve. Empty means the funnel.
    ///
    /// Factory for the globalization strategy, called ONCE PER solve() call;
    /// must return a non-null, freshly resettable GlobalizationStrategy
    /// (funnel.h) -- returning nullptr is a caller error and solve()
    /// throws std::invalid_argument. Default (empty std::function) means
    /// FunnelStrategy, KLV's funnel and this project's default
    /// globalization. Two solves never share strategy state.
    std::function<std::unique_ptr<detail::GlobalizationStrategy>()> make_strategy;

    /// EXPERIMENTAL — on by default, yet no measured warm-chain savings without robustness
    /// regressions: never A/B-tested against globalized warm starts, and while armed no funnel
    /// inequality constrains the committed iterates.
    /// The full-step-first warm rule: a warm solve begins in the funnel's full-step mode with a
    /// watchdog.
    ///
    /// The full-step-first warm rule: when on, a solve whose warm-start level
    /// resolved to kWarm or above -- never a cold one, and never the 2-argument
    /// overload -- begins in funnel.h's full-step mode, with a WATCHDOG
    /// that restores the best iterate by max(stationarity, feasibility, complementarity) and hands
    /// the solve back to ordinary funnel globalization the moment the residual grows
    /// kWarmResidualGrowthMax majors in a row, or kWarmFullStepWindow majors pass
    /// without a new best. Default true.
    ///
    /// An A/B lever exactly like second_order_correction and adaptive_dual_regularization: set
    /// false and every warm solve behaves precisely as with the mode off.
    ///
    /// IT CANNOT AFFECT a cold solve, a solve whose `warm` failed to resolve, or
    /// a solve running a caller-supplied strategy that is not a FunnelStrategy --
    /// the mode is that class's own state. Nor does it ever CERTIFY anything: it
    /// changes which trials are accepted, never the KKT test that decides
    /// kOptimal.
    bool warm_full_step = true;

    /// EXPERIMENTAL — no corpus win established.
    /// Stop the elastic penalty ladder once an escalation leaves the solution where the previous
    /// rung left it.
    ///
    /// The elastic ladder's stall early-exit, opt-in: when on, the rho escalation
    /// ladder stops the moment one escalation leaves the augmented solution within
    /// kElasticStallScale -- a numerical-zero tolerance, not a bit-for-bit test --
    /// of where the previous rung left it, instead of always spending every rung.
    /// Default false, and off reproduces the driver's behaviour without the lever
    /// exactly, everywhere.
    ///
    /// Safe to turn on for a problem whose elastic relaxation's relevant slacks
    /// are pinned at a real bound over the rho range in play. On a relaxation
    /// with a flat augmented objective the ladder ends at an arbitrary point of
    /// many equally optimal ones, so turning it on there is a deliberate
    /// trajectory choice rather than a free cost cut. No cheap runtime test
    /// separates the two cases.
    ///
    /// This stop is no proof that a higher weight cannot help: a later rung can still have less
    /// violation, so `elastic_funnel_restoration` does not read it as an exhausted penalty.
    bool elastic_ladder_early_exit = false;

    /// EXPERIMENTAL — no corpus win established.
    /// Seed the first QP working set from the activity geometry at the start point.
    ///
    /// The crash basis, OPT-IN: when on, a solve with no working set to start from
    /// (cold, or seeded without an activity hint) seeds its FIRST QP
    /// subproblem's working set from the activity geometry at x0 -- every
    /// inequality row geometrically active there, and every variable sitting on a
    /// finite bound there -- instead of making the engine rediscover them one
    /// ratio test at a time. Default FALSE. Read by the walk and the active-set kernel,
    /// not by the SSN and interior-point tiers.
    ///
    /// The predicates are not new. Both are the tests this driver already applies
    /// at every convergence check, at the SAME tolerance (common.feasibility_tol), reused
    /// verbatim:
    ///
    ///     row j seeded    :=  cI_j(x0) >= -common.feasibility_tol
    ///     var i at lower  :=  x0(i) - l(i) <= common.feasibility_tol,  l(i) finite
    ///     var i at upper  :=  u(i) - x0(i) <= common.feasibility_tol,  u(i) finite
    ///
    /// So there is no new constant to calibrate and no second notion of "active"
    /// in the driver. A variable satisfying both bound tests without being fixed
    /// is seeded kAtLower -- an arbitrary choice, not a derivation.
    ///
    /// The seed is built at the first subproblem only, from that subproblem, with no extra
    /// model evaluation. With the option off too, the active-set kernel builds the same kind of
    /// start (at qp.feasibility_tol) where it has no working set: in a restoration solve, and
    /// at the first subproblem of a solve that is not cold.
    bool crash_basis = false;

    /// EXPERIMENTAL — kTier (kWalk, the default, is not): has not shown the measured win required
    /// to ship it on, under which it ships off.
    /// Which engine solves the elastic ladder's rungs. Default `kWalk`: the
    /// active-set walk hot-chains rung to rung, which a tier-solved rung cannot
    /// (it costs a second symbolic analysis). `kTier` hands each rung to the
    /// interior-point kernel on a dedicated `IpqpEngine`, leaving the primary
    /// tier's one-analysis-per-solve hoist untouched. Independent of `qp_mode`:
    /// the ladder is reachable in every mode.
    SqpElasticRungEngine elastic_rung_engine = SqpElasticRungEngine::kWalk;

    /// After a disproval, offer the fallback's certified dual blocks to the tier's next entry.
    ///
    /// On a disproval, the fallback's certified solution seeds the tier's next
    /// entry. The escape drops the tier's cross-major carry; when the elastic
    /// ladder then disproves the suspicion (the relaxation shut, so its answer is
    /// the unrelaxed subproblem's), true offers that solution's dual blocks
    /// (`lambda_e`, `lambda_i` and the bound price split into `zl`/`zu`) to the
    /// next entry, graded kBaseWarm; the primal block is not carried, because a
    /// new major is a new linearization. False restarts cold. Only a disproval
    /// seeds: a confirmed infeasibility and a relaxed answer keep the cold path.
    /// Default false.
    bool ipqp_reseed_after_disproval = false;

    /// The kIpqp tier's own settings, forwarded verbatim onto the tier exactly
    /// as the SSN levers below are forwarded onto SsnOptions. Inert at
    /// `qp_mode != QpMode::kIpqp` and read on every subproblem at kIpqp -- see
    /// QpMode::kIpqp and IpqpOptions' own doc comments. The one field the
    /// driver narrows rather than forwards is `hoist_symbolic_analysis`; see
    /// `SqpSolver::ipqp_options`.
    IpqpOptions ipqp;

    /// Directory the QP dump files are written to. Empty is off.
    ///
    /// Directory the QP dump files are written to; empty is off, and so is
    /// `qp_dump_policy == kOff`. Each qualifying solve of the active-set kernel or of
    /// the walk -- the major's QP, its SOC re-solve,
    /// the walk's cap retry and certified fallback, each elastic-ladder rung and the kernel's
    /// check of an optimal end, restoration's included -- writes one new file; format and file
    /// names in docs/qp-dump-format.md. kSsn and kIpqp solves are not written, nor is a
    /// subproblem of the kernel with a low-rank quasi-Newton part. The directory is created;
    /// a path that cannot be created or written, or a file name that already exists, throws
    /// std::runtime_error out of solve().
    std::string qp_dump_directory;

    /// Which QP solves are dumped.
    ///
    /// Which QP solves are dumped; default `kOff`.
    QpDumpPolicy qp_dump_policy = QpDumpPolicy::kOff;

    /// EXPERIMENTAL — not validated: no benchmark comparison has confirmed it yet.
    /// Read the proximal carry off an ingested SqpWarmStart for the first SSN subproblem.
    ///
    /// Read the proximal carry off an ingested SqpWarmStart.
    ///
    /// It gates one thing: whether the first SSN subproblem of a solve starts its
    /// proximal ladder at `SqpWarmStart::prox_sigma` instead of at 0. The emission
    /// side is unconditional and this flag does not touch it, so a caller can
    /// read the carry without first turning it on. Inert in both directions under
    /// `qp_mode == QpMode::kWalk`. Default false.
    bool ssn_proximal_carry = false;

    /// EXPERIMENTAL — no bench-label win, and under kLbfgsDamped it certifies B, not the NLP.
    /// Read the certifying exit's second-order evidence off the face-EQP factorization, saving one
    /// factorization.
    ///
    /// Read the certifying exit's second-order evidence off the face-EQP
    /// factorization the tier-3 refinement already pays for.
    ///
    /// At false (the default) a certifying SSN subproblem pays TWO factorizations
    /// beyond its Newton steps: ssn_engine.h's own second-order verification and
    /// QpEngine::refine_on_face's exact face solve. Those two factorize different
    /// matrices but answer the same question, and refine_on_face already refuses
    /// on a face whose KKT system fails the inertia gate -- so on every ACCEPTED
    /// refinement the first is redundant.
    ///
    /// At true the kernel runs with SsnOptions::defer_certification: the
    /// verification attempt is built but not factorized, the face solve runs, and
    /// an accepted refinement IS the certificate, saving exactly one
    /// factorization; a REFUSED refinement falls back to the deferred
    /// verification at exactly the shipped cost and on exactly the shipped matrix.
    ///
    /// The saving is predictable to the unit: total factorizations drop by
    /// `SqpCounters::diagnostics.ssn.ssn_refinements` plus the driver's own trust-region gate
    /// refusals, and nothing else moves. Inert in both directions at kWalk.
    /// CURVATURE SOURCE: the subproblem Hessian -- the exact model Hessian under kExact; under
    /// SqpHessianMode::kLbfgsDamped the PD quasi-Newton B, so this certifies B, not the NLP.
    bool ssn_certify_from_face = false;

    /// EXPERIMENTAL — kResidualArmed (kLadder, the default, is not): adopted after a benchmark
    /// comparison as a bounded-downside option; the terms for promoting it to the default are not
    /// yet met.
    /// The SSN regularization (sigma) rule.
    ///
    /// The two SSN rule levers. Forwarded verbatim onto the SsnOptions every
    /// subproblem is solved with (sqp_solver.h's `ssn_options`), where each
    /// one's mechanism is derived. Both are inert at
    /// `qp_mode == QpMode::kWalk`, and each defaults to the shipped
    /// iteration's own setting.
    SsnSigmaRule ssn_sigma_rule = SsnSigmaRule::kLadder;

    /// EXPERIMENTAL — kFarkasGated (kSymptoms, the default, is not): the re-derivation of its 1e-4
    /// threshold, required before it can be promoted, has not been run.
    /// What turns an SSN infeasibility suspicion into an exit.
    ///
    /// What turns an SSN infeasibility suspicion into an exit; see
    /// SsnInfeasibilityRule. Same forwarding and same kWalk inertness.
    SsnInfeasibilityRule ssn_infeasibility_rule = SsnInfeasibilityRule::kSymptoms;

    /// Subproblem failures in a row the driver routes at one iterate before the next one ends the
    /// solve.
    ///
    /// How many subproblem failures IN A ROW the driver may route at one iterate
    /// (shrink the radius, reseed from the failed solve's working set, continue)
    /// before the next one ends the solve. 1 routes the first failure and ends
    /// on the second. Default 3. Must be >= 1.
    ///
    /// The count is cleared by a `kOptimal` subproblem, so the budget is per run
    /// of consecutive failures, not per solve; the run reached is
    /// `SqpCounters::diagnostics.qp_failures_in_a_row_peak` and the total routed
    /// `SqpCounters::qp_failures_routed`. The radius floor still applies to a
    /// routed failure as to a rejection: a shrink below `trust_region_min` raises a
    /// restoration request at any budget. A failed solve that returned an unusable
    /// iterate ends the solve at any budget. Not a curvature source
    /// (docs/counters.md). A caller who must bound the work per solve bounds it
    /// with `common.max_iterations` and the QP's own cap.
    Index max_consecutive_qp_failures = 3;

    /// EXPERIMENTAL — no corpus win established.
    /// Re-solve a subproblem that spent its whole minor budget, once, at twice the
    /// cap. Default false: the retry is never attempted and no second engine is
    /// built.
    ///
    /// `QpStatus::kIterationLimit` means the subproblem ran out of minors, not that its
    /// arithmetic failed. At true, a subproblem the walk answered with `kIterationLimit`
    /// and whose returned iterate is usable is re-solved before it counts as a
    /// failure: the same subproblem and radius, warm from the capped solve's
    /// working set (never its point), with an explicit `QpOptions::max_iterations` of
    /// twice the cap that solve resolved. If the retry converges the major
    /// proceeds; if it hits the doubled cap too, the ordinary failure routing
    /// runs. Scoped to the walk: a tier exit under `kSsn`/`kIpqp` is left alone,
    /// those tiers carry their own budgets. A retry that does not help costs one
    /// more walk of at most the doubled cap plus its engine's first
    /// factorization, folded into `qp_minor_iters` and `factorizations`;
    /// `SqpCounters::diagnostics.qp_cap_retries` and `qp_maxiter_exits` report it. Not a
    /// curvature source (docs/counters.md).
    bool qp_iteration_limit_retry = false;

    /// Judge a failed walk or kernel subproblem's usable iterate as a trial step.
    ///
    /// At true, a failed walk or active-set kernel subproblem's usable iterate p != 0 is judged by
    /// the
    /// unchanged strategy as a trial step when it predicts a decrease or halves a
    /// violation above `common.feasibility_tol`. Accepted: taken with the
    /// multipliers kept (the failed solve's are not trusted), no radius growth, no
    /// SOC. Rejected: routed, not charged to `max_consecutive_qp_failures`. Certifies
    /// nothing: the KKT test runs on every major as usual. Not consulted in the
    /// full-step mode. False routes every failure without taking its step.
    /// Default true.
    /// @see docs/counters.md (the failed-subproblem step group)
    bool qp_failure_step = true;

    /// Split the equality rows into an independent set and a dependent set; every QP carries only
    /// the independent set.
    ///
    /// Split the equality rows into an independent set B and a set D dependent on
    /// it on the non-fixed columns (`detail/sqp/equality_basis.h`); every QP
    /// then carries only B with a projected rhs, and multipliers stay full-size.
    /// A split that drops nothing leaves every QP byte-identical to off.
    /// On a solve with row factors the gap of the rows in D is shared out, and
    /// their multipliers are lifted, by least squares weighted with min(1, factor),
    /// so in your units.
    /// `SqpResult::equality_basis` reports what happened. Default true; the split's
    /// linear algebra is the hven::linear backend's.
    bool equality_basis = true;

    /// EXPERIMENTAL — no corpus cell shown to need it.
    /// Start each elastic walk rung at the feasible witness point.
    ///
    /// The elastic walk's feasible start. True starts each elastic walk
    /// ladder at the witness point (p_ref, |r| / sigma), feasible by construction
    /// (`place_elastic_seed_at_witness`, elastic.h), and keeps rung k's x as rung k+1's
    /// start (only g moves, so it stays feasible). False starts every rung at (0, 0),
    /// off its own relaxed rows. The tier rung keeps its own chain; the active-set QP kernel
    /// takes this start for its first rung alone.
    /// @see docs/counters.md (elastic tier)
    bool elastic_witness_start = false;

    /// EXPERIMENTAL — no corpus cell shown to need it.
    /// A ladder rung that fails above a solved rung reports the solved rung instead.
    ///
    /// The last optimal rung. True: a ladder rung that fails above a
    /// solved rung reports the solved rung (an optimal l1-penalty step at the lower
    /// rho) instead of the failure; `SqpCounters::diagnostics.elastic_last_rung_fallbacks`.
    /// Under the fallback the report's qp_minor_iters / qp_factorizations are the solved
    /// rung's while the counters also fold the failing rung's cost; the fallback counter
    /// reconciles them. The active-set QP kernel does this at either value.
    bool elastic_last_optimal_rung = false;

    /// Request restoration when an elastic step that is the linearized-violation minimizer (the
    /// ladder's penalty exhausted) at an infeasible iterate cannot pass the funnel's sufficient
    /// decrease.
    ///
    /// The elastic step's funnel restoration (2026-12 restoration speed). True: an elastic-tier
    /// step rejected by the funnel's h-type sufficient decrease (Eq. (12)) requests restoration at
    /// once, instead of shrinking the radius, when all of: the iterate is infeasible
    /// (h > feasibility_tol, or a row is off in the caller's units); the elastic ladder is
    /// exhausted (`ElasticLadderReport::
    /// weight_exhausted`: it ended at its maximum penalty with the last increase moving the
    /// violation bound by under 0.1%, in either direction), which reads the step as the
    /// linearized-violation minimizer inside the
    /// radius; the restoration entry rule would admit the request right now (else the shrink
    /// route runs, as with the lever off); and the step's own linearized violation exceeds
    /// `kFunnelBeta` times the funnel width. The least linearized violation attainable inside the
    /// radius does not fall as the radius shrinks, so no smaller radius can satisfy the test (the
    /// funnel and filter methods enter restoration on an incompatible subproblem; KLV, Fletcher &
    /// Leyffer). Evidence, not proof, that the step is the minimizer. False: the rejection shrinks
    /// the radius toward the floor as any other.
    bool elastic_funnel_restoration = true;

    /// Sufficient-reduction resume fraction of the entry violation. 0 is off.
    ///
    /// The sufficient-reduction resume, a fraction in [0, 1); 0 = off. Default 0.1.
    /// At k > 0 the restoration phase also resumes at a point with
    /// `h_r <= k * restoration_h_in` and its box held, when the sub-solve certified
    /// nothing (kNumericalError, kStalled, the phase's own work limit, or a kOptimal inside
    /// the no-claim margin); the point read is the phase's best-h point.
    /// The funnel restoration exit (KLV Sec. 3) rather than feasibility; such an
    /// entry is counted in `SqpCounters::diagnostics.restoration_reduction_resumes`. `validate()`
    /// refuses a value outside [0, 1) and a NaN.
    double restoration_resume_reduction = 0.1;

    /// The restoration phase's stall window: the phase ends when its best violation has not fallen
    /// by 10% over this many units of work and at least five passes; a window of 0 means after five
    /// passes.
    ///
    /// The restoration phase's stall window, in units of work; >= 0, default 5000. A unit is a
    /// factorization; on the active-set kernel, the default QP engine, it is a minor
    /// iteration, for a subproblem there can need no factorization at all.
    /// The phase ends when its best parent violation (over every phase iterate) has not fallen
    /// by at least 10% over the last this-many units, measured against a reference at
    /// least five passes back: a stall verdict rests on at least six passes of the
    /// current run, so a window of 0 means "after five passes". A regularized restart starts a
    /// fresh window but keeps the best. A stalled phase ends at its best-h point; one the
    /// resume tests refuse ends the solve kStalled beside StopReason::kRestorationStalled.
    /// The caller's `common.max_factorizations` stays the hard cap on the whole solve.
    Index restoration_stall_factorizations = 5000;

    /// EXPERIMENTAL — not yet swept inside the quasi-Newton program.
    /// Under kLbfgsDamped, also offer the pair of a rejected trial.
    ///
    /// Under kLbfgsDamped, also offer the pair of a REJECTED trial (one extra
    /// gradient/Jacobian evaluation per rejection). False (default) offers accepted
    /// pairs only.
    bool lbfgs_update_on_reject = false;

    /// EXPERIMENTAL — not yet swept inside the quasi-Newton program.
    /// Under kLbfgsDamped, let B act on the nonlinear variables only.
    ///
    /// Under kLbfgsDamped, let B act on the NONLINEAR variables only -- those the model's
    /// declared Lagrangian-Hessian pattern touches -- with zero curvature on the rest, as
    /// every Lagrangian Hessian has there (Gill, Murray & Saunders, SIAM Review 47 (2005),
    /// section 2). Falls back to every variable when the pattern touches all of them or
    /// none. Read in no other mode.
    bool lbfgs_nonlinear_only = false;

    /// EXPERIMENTAL — not yet swept inside the quasi-Newton program.
    /// Under kLbfgsDamped, a full-memory damped BFGS replaces the L-BFGS window at or below this
    /// dimension. 0 is never.
    ///
    /// Under kLbfgsDamped, a FULL-MEMORY damped BFGS B (dense, every pair kept) replaces
    /// the L-BFGS window whenever the quasi-Newton dimension -- the nonlinear variables
    /// under `lbfgs_nonlinear_only`, else every structural variable -- is at most this; it
    /// enters the QP as a dense block of H, with no lift, and is Oren-Luenberger
    /// self-scaled (qn_models.h). 0 = never. Default 400. Read in no other mode. `validate()`
    /// refuses a negative value.
    Index max_lbfgs_full_memory_dimension = 400;

    /// The curvature the restoration phase's QPs carry.
    ///
    /// The curvature the restoration phase's QPs carry; see SqpRestorationCurvature.
    ///
    /// The feasibility wrapper minimizes the l1 violation, so its multipliers are
    /// subgradient selectors that do not shrink with the violation and the
    /// curvature sum lambda_i hess c_i stays full-sized and indefinite: a
    /// restoration QP may be nonconvex at every major of the phase.
    ///
    /// The regularized curvature is B = mu D^2 on the x-block, mu(x) = min(1, h(x)) (a
    /// Levenberg-Marquardt parameter proportional to the residual norm; Yamashita
    /// & Fukushima 2001; Fan & Yuan 2005), with D = diag(min(1, 1/|x_i|)) at the
    /// phase's start point (inside the bounds). Every restoration QP is then convex. Only the
    /// model changes: the wrapper's objective, constraints, gradients and the
    /// infeasibility certificate are the same, and the sub-solve runs the
    /// exact-Hessian path whatever `hessian_mode` is. Alone it converges only
    /// linearly, and slowly from far away, so it is reached only through the switch below
    /// (the whole-phase `kRegularized` was removed in 0.2.0).
    ///
    /// kModelThenRegularized (the default) runs the phase on the exact model and
    /// switches to the regularized curvature, from the point it stands at, on the first of two
    /// triggers inside its sub-solve (`SqpCounters::diagnostics.restoration_curvature_switches`):
    ///   1. a walk subproblem's answer (the elastic tier's, where that tier took
    ///      the subproblem) is kIterationLimit or kNumericalError;
    ///   2. the elastic tier is exhausted and raises the nested restoration
    ///      request, which is never serviced inside a phase.
    /// The switch restarts the phase only when budget remains and the model is
    /// finite at that point; otherwise the stopped sub-solve's exit stands. A phase
    /// that meets neither trigger is identical to kModel. Under kLbfgsDamped it is
    /// kModel: that phase's quasi-Newton model is convex by construction.
    SqpRestorationCurvature restoration_curvature = SqpRestorationCurvature::kModelThenRegularized;

    /// Restoration entries allowed per solve. 0 refuses restoration.
    ///
    /// Restoration entries allowed per SOLVE (the interior-point engine's
    /// `max_restoration_entries` counts per phase). Default 10; must be >= 0; 0
    /// refuses restoration: the first request ends the solve kNumericalError, as
    /// a refused later request does.
    ///
    /// 1 is the once-per-solve rule: a second restoration request is refused and
    /// the solve ends kNumericalError. Above 1 a later request is serviced, as in
    /// the filter and funnel methods (Fletcher & Leyffer, Math. Program. 91 (2002);
    /// [KLV], funnel.h), but only when the main loop has accepted at least one
    /// step since the previous resume. Every phase draws on the same
    /// `common.max_iterations` budget, and each resume re-bases the funnel (KLV
    /// Algorithm 2).
    Index max_restoration_entries = 10;

    /// Second-order escapes from a refuted restoration certificate allowed per entry.
    ///
    /// Second-order ESCAPES allowed per restoration entry. Default 3;
    /// must be >= 0.
    ///
    /// A kOptimal restoration sub-solve at a point that still violates the constraints is
    /// first-order evidence of local infeasibility only. Before the solve ends there, the
    /// point is checked against the second-order necessary condition of the feasibility
    /// problem on its critical cone
    /// (detail/sqp/globalization/second_order_certificate.h). A check that cannot decide
    /// lets the solve end (SecondOrderCheckState::kLimited). Where it finds a point of lower
    /// violation, the point is refused and the phase restarts from the lower one -- an ESCAPE.
    /// It looks along a straight line on which the composite second derivative of the
    /// violation is negative, and asks that the violation decreases at three shrinking scales.
    /// With exact second derivatives, where that gives no answer, it also looks along curved
    /// paths that keep constraints at their kink, and asks for one value lower by more than an
    /// allowance for rounding. With quasi-Newton second derivatives the curvature is a
    /// differenced reading and only straight lines are tried. An escape is taken because the
    /// new point is lower; that does not prove that the refused one is no local minimizer of
    /// the violation. The check runs only at such a point, so a solve that
    /// never reaches one is untouched. Once an entry has escaped this many times a further
    /// refuted point ends the solve kNumericalError (a failed restoration); 0 therefore
    /// keeps the check and never escapes. Together with `max_restoration_entries` this
    /// bounds the escapes of one solve by their product.
    Index max_restoration_escapes = 3;

    /// When an accepted step earns the trust-region radius a larger value.
    ///
    /// The trust-region growth rule. Default kRatio.
    SqpTrustRegionGrowth trust_region_growth = SqpTrustRegionGrowth::kRatio;

    /// SSN Farkas certificate's relative-residual threshold (kFarkasGated only). In (0, 1).
    double ssn_farkas_residual_tol = 1e-6;

    /// SSN uncertain-set entering threshold on |alpha - beta|. 0 disables the set.
    ///
    /// SSN uncertain-set entering threshold on |alpha - beta|; 0 disables the set. In [0, 1).
    double ssn_uncertain_tol = 0.1;

    /// SSN Levenberg-Marquardt sizing coefficient c (residual sigma rules only). Finite, > 0.
    double ssn_levenberg_marquardt_scale = 1.0;

    /// SSN Levenberg-Marquardt sizing exponent p in c * min(r, r^p). In [1, 2].
    double ssn_levenberg_marquardt_exponent = 2.0;

    /// Offer the elastic ladder's step as a restoration candidate at the ladder-unusable site.
    bool restoration_elastic_seed = true;

    /// Rungs of the penalty ladder the evidence-placed first rung leaves below the ceiling.
    ///
    /// Escalation headroom, in rungs of the penalty ladder, the evidence-placed first rung leaves
    /// below the ladder ceiling. Integer in [1, 6].
    Index elastic_rho_initial_headroom_rungs = 1;

    /// Ceiling of the adaptive dual-regularization schedule.
    ///
    /// Ceiling of the adaptive dual-regularization schedule (read when
    /// `adaptive_dual_regularization` is on). Finite, in [1e-12, 1].
    double adaptive_dual_regularization_max = 1e-8;
};

/// @brief The acceptable tier of the SQP engine: the same four tolerances, under the same names and
///        defaults, as `IpmTerminationOptions`'s acceptable tier.
///
/// The SQP never stops EARLY at an acceptable point (it has no consecutive-iterate rule). A solve
/// that ends through a failure exit -- a subproblem the retry ladder could not rescue, or a
/// restoration request that was refused or failed -- reports `kAcceptable` instead of
/// `kNumericalError` or `kStalled` when the point it returns passes all four: stationarity and
/// complementarity as the convergence test measures them, the equality and inequality (box
/// included) residuals in caller units. On an unscaled solve stationarity and the bounds'
/// products are read again at the returned x, multipliers and z. On a scaled solve (row or column
/// scaling) the point must also pass the stationarity and complementarity tolerances in the
/// caller's units: stationarity componentwise, as the convergence test's caller-unit guard reads
/// `optimality_tol`. Each tier tolerance in effect is the larger of the acceptable tolerance and
/// its convergence tolerance (stationarity and complementarity: `optimality_tol`; equality and
/// inequality: `feasibility_tol`), so the tier is never tighter than convergence, in the solver's
/// units or in the caller's.
///
/// Member comments are generated from `HVEN_SQP_TERMINATION_OPTIONS_FIELDS`; edit the table.
struct SqpTerminationOptions {
    /// Acceptable-level stationarity tolerance a failure exit's point is labelled against.
    ///
    /// Acceptable-level stationarity tolerance. Default 1e-4 (100 times the default
    /// optimality_tol). The options dump prints the value as set; the tier reads the
    /// larger of it and the convergence tolerance `common.optimality_tol`. On a scaled
    /// solve the labelled point also passes it in the caller's units, componentwise
    /// as the convergence test's caller-unit guard reads optimality_tol.
    double acceptable_stationarity_tol = 1.0e-4;
    /// Acceptable-level equality tolerance (caller units). Default 1e-4.
    ///
    /// Acceptable-level equality tolerance (caller units). Default 1e-4. The options
    /// dump prints the value as set; the tier reads the larger of it and the
    /// convergence tolerance `common.feasibility_tol`.
    double acceptable_equality_tol = 1.0e-4;
    /// Acceptable-level inequality tolerance (bounds included; caller units). Default 1e-4.
    ///
    /// Acceptable-level inequality tolerance (bounds included; caller units). Default
    /// 1e-4. The options dump prints the value as set; the tier reads the larger of it
    /// and the convergence tolerance `common.feasibility_tol`.
    double acceptable_inequality_tol = 1.0e-4;
    /// Acceptable-level complementarity tolerance. Default 1e-4.
    ///
    /// Acceptable-level complementarity tolerance. Default 1e-4. The options dump
    /// prints the value as set; the tier reads the larger of it and the convergence
    /// tolerance `common.optimality_tol`. On a scaled solve the labelled point also
    /// passes it in the caller's units.
    double acceptable_complementarity_tol = 1.0e-4;
};

/// @brief The SQP engine's factorization settings.
///
/// Member comments are generated from `HVEN_SQP_LINEAR_OPTIONS_FIELDS`; edit the table.
struct SqpLinearOptions {
    /// When the dense factorization arm is used: kAuto takes it for each analyzed pattern of order
    /// n <= 105, the sparse backend above, so one solve can use both.
    ///
    /// When the dense factorization arm is used: `kAuto` (the default):
    /// the dense arm for each analyzed pattern of order n <= 105, the library's
    /// threshold for this engine, the sparse backend above it, so one solve can
    /// use both; `kNever`: the sparse backend always; or `kAlways`, which
    /// allocates 8*n^2 bytes per analyzed KKT pattern (see
    /// `SymmetricFactor::Options::dense_policy`). The
    /// dense arm runs single-threaded on MKL (Accelerate: its default threading).
    /// `SqpCounters::dense_factorizations` counts what it took. It reaches the
    /// QP walk's, the SSN tier's and the IPQP subproblem's KKT factors and the
    /// rank repair's Gram factor; the
    /// warm-start predictor's factor and the equality-basis Gram and
    /// certificate factors stay on the platform session at every value. The active-set QP kernel
    /// (`experimental.sqp.active_set_kernel`) has no such factor and does not read this option.
    hven::linear::DensePolicy dense_policy = hven::linear::DensePolicy::kAuto;
};

/// @brief Driver options for the whole SQP solve.
///
/// TOLERANCES. `common.optimality_tol` gates the stationarity measure and the NLP
/// complementarity, `common.feasibility_tol` the feasibility measure; both
/// measures are defined at `SqpKkt` (sqp_solver.h). `common.feasibility_tol` is
/// also the bound-activity tolerance of the stationarity measure.
///
/// TRUST REGION. `trust_region_initial` is the l-infinity radius the first subproblem is
/// given; the radius then doubles on a strong accepted step up to `trust_region_max` and
/// halves on a rejected one. A +inf `trust_region_initial` means no trust region, and its
/// first shrink resolves to `trust_region_max`. `trust_region_min` is the radius floor, and
/// reaching it is an event rather than a clamp: a shrink that would go below it enters the
/// restoration phase instead.
///
/// ITERATIONS. `common.max_iterations` bounds subproblems solved, not accepted
/// steps, and is shared with the restoration phase: the bounded quantity is
/// major_iters + restoration_iters.
///
/// `qp` is copied into the driver's QP engine at construction, so per-solve
/// variation goes through the solve's own overrides, never through this struct.
///
/// Member comments are generated from `HVEN_SQP_OPTIONS_FIELDS`; edit the table.
struct SqpOptions {
    /// The shared options, at this engine's defaults: `max_iterations` 1000,
    /// `threads` 0 (leave the backend alone).
    CommonOptions common;

    /// The acceptable tier a failure exit is labelled against; see SqpTerminationOptions.
    SqpTerminationOptions termination;

    /// The l-infinity trust-region radius the first subproblem is given. +inf means no trust
    /// region.
    ///
    /// The l-infinity trust-region radius the FIRST subproblem of a solve is
    /// given. Default 1.0. Must be > 0; +inf is legal and means "no trust
    /// region" (QpSolveOverrides' own sentinel), though an indefinite
    /// subproblem is then generally unbounded and the engine reports
    /// kNumericalError rather than a step. See the TRUST REGION note above.
    double trust_region_initial = 1.0;

    /// Ceiling the growth rule expands the radius toward; the value a +inf initial radius's first
    /// shrink lands on.
    ///
    /// Ceiling the growth rule expands the radius toward, and the value a
    /// +inf trust_region_initial's FIRST shrink resolves to (inf/2 is inf, so the shrink
    /// rule needs a finite landing value the first time it fires). Default
    /// 1e10. Must be >= trust_region_initial, unless trust_region_initial is +inf (then exempt).
    double trust_region_max = 1e10;

    /// The radius floor: a shrink below it raises a restoration request. Must be <=
    /// trust_region_initial and trust_region_max.
    ///
    /// The radius FLOOR. A shrink that would take the radius below this
    /// value does not clamp and re-solve -- it raises a restoration request
    /// instead (KLV Algorithm 4's "alpha < alpha_min" trigger, in its
    /// trust-region form). Default 1e-10, chosen four orders below the
    /// default common.optimality_tol/common.feasibility_tol resolution and far below
    /// trust_region_initial so reaching it is evidence rather than noise -- see the TRUST REGION
    /// note above for the derivation. Must be > 0 and <= both trust_region_initial and
    /// trust_region_max.
    double trust_region_min = 1e-10;

    /// Caller-unit step limit r: every QP's variable box is narrowed to |dx_j| <= r * (1 + |x_j|).
    /// 0 is off.
    ///
    /// The caller-unit step limit r, default 0 = off; SQP-only (the interior-point solver has no
    /// trust region, column layer or walk QP). When > 0, every QP's variable box is narrowed to
    /// |dx_j| <= r * (1 + |x_j|), x_j the iterate in caller units, divided by the column factor
    /// d_j under column scaling. It binds the active-set kernel, kWalk, kSsn and kIpqp, the SOC
    /// re-solve, the elastic
    /// ladder and the restoration phase's x-block (its slacks are not limited). Where the limit
    /// and the declared box do not intersect, that variable keeps its declared box. A variable
    /// pinned at a limit side is reported free with z = 0 and counts as trust-region-binding. The
    /// trust region stays in engine units (|dx_j| <= d_j * radius). Must be finite and >= 0.
    double caller_step_limit = 0.0;

    /// Copied into the driver's single QpEngine at construction, so
    /// per-solve variation must go through QpSolveOverrides (sqp_solver.h),
    /// never through this struct -- see qp_types.h's PER-INSTANCE, CONST
    /// note on QpOptions::trust_region_radius for why. No default beyond QpOptions'
    /// own.
    QpOptions qp;

    /// EXPERIMENTAL — kSsn and kIpqp (kWalk, the default, is not): neither has a corpus cost win
    /// (both lost on cost at A4-0), and kSsn has no named robustness niche.
    /// Which QP engine the driver's subproblems go through. kWalk, the default, is the
    /// active-set method: the active-set kernel, or the walk (walk_engine.h) where
    /// experimental.sqp.active_set_kernel says so (docs/qp-subproblems.md); kSsn selects the
    /// semismooth-Newton kernel (ssn_engine.h); kIpqp selects the interior-point
    /// tier (detail/qp/ipqp/ipqp_engine.h) -- see QpMode::kIpqp's own doc comment above.
    QpMode qp_mode = QpMode::kWalk;

    // --- Problem scaling ---

    /// EXPERIMENTAL — true: no win shown for row-alone scaling.
    /// The problem-scaling layer: solve a diagonally rescaled problem, results mapped back to
    /// caller units.
    ///
    /// The problem-scaling layer, OPT-IN. When on, the engine solves a diagonally
    /// rescaled problem -- the objective and each constraint row put into units
    /// taken from the derivatives at the start point -- and maps every exported
    /// quantity back to the caller's units at the export boundary. The declared
    /// problem is never modified.
    ///
    /// Default false.
    ///
    /// When on, the contract differs, not only the performance: the convergence test gates on
    /// the SCALED residuals, while `SqpResult`'s four terminal KKT fields, its
    /// `f`, its multiplier blocks and every history row report CALLER-scale
    /// values. A kOptimal also needs the tolerances met in the caller's units (v0.2.2): each
    /// row residual over its row factor <= common.feasibility_tol; each caller-unit
    /// stationarity component within common.optimality_tol; and the complementarity
    /// over the objective factor <= common.optimality_tol (refusals counted in
    /// SqpCounters::scaled_convergence_refusals; the refusal route is column_scaling's). The test
    /// reads the scaled numbers and the result is measured from the returned multipliers, and the
    /// two can differ by rounding. So the finished answer is compared with the returned measures:
    /// where they miss the tolerances of kOptimal the solve ends kAcceptable or kStalled, and the
    /// message says so (see common.optimality_tol).
    /// `SqpScalingReport` carries both the
    /// factors and the scaled residual the scaled test read.
    bool row_scaling = false;

    /// The inf-norm the scaled objective gradient and each scaled Jacobian row
    /// are aimed at. Default 100.0, following IPOPT's
    /// `nlp_scaling_max_gradient` in name and value. Must be finite and > 0.
    /// Read only when the row layer runs: `row_scaling`, or column_scaling kAuto's
    /// engagement of it.
    double scaling_max_gradient = 100.0;

    /// Symmetric clamp on every row-layer factor, to [1/limit, limit].
    ///
    /// Symmetric clamp on every factor the rule produces: each is confined to
    /// [1/scaling_factor_max, scaling_factor_max]. Default 1e12 -- twelve
    /// orders each way. Must be finite and >= 1. Read when the row layer runs
    /// (`row_scaling`, or column_scaling kAuto's engagement) and by kAuto's column rule;
    /// kAlways's column factors are clamped by `column_scaling_factor_max` instead.
    ///
    /// It is what bounds the damage from the rule being TWO-SIDED
    /// (problem_scaling.h): a start point that is genuinely near-stationary has
    /// its objective gradient AMPLIFIED, and without a ceiling that amplification
    /// is unbounded.
    double scaling_factor_max = 1e12;

    /// EXPERIMENTAL — kAlways (kAuto, the default, and kOff are not): no problem class shown where
    /// unconditional scaling beats the gated kAuto rule.
    /// The column (variable) layer of problem scaling. When it fires the
    /// engine solves the problem in the variables x~ = x / d, d the power-of-two column
    /// half of a Ruiz equilibration of [Je; Ji] at the start point
    /// (detail/sqp/column_scaling.h); restoration, the trust region and the funnel
    /// all run in x~, and every exported quantity is mapped back.
    ///
    /// What changes when it fires: the trust region is an l-infinity box in x~, i.e.
    /// |dx_j| <= d_j * radius; the convergence test gates on the scaled stationarity
    /// and, beside it, on the CALLER-unit feasibility (rows and box) <= common.feasibility_tol, so
    /// a kOptimal point is feasible for the problem the caller posed; `SqpResult::x`, `z`, the
    /// multipliers and the terminal residuals are in caller units, re-measured on the caller's
    /// model. History rows (the trace's `iter` `_caller` keys) carry stationarity and
    /// feasibility in the caller's units -- each variable's residual divided by its obj * d_j,
    /// rows and box unscaled -- and step_norm and tr_radius in the engine's; the trace's tested
    /// keys are the engine's. Iteration events' scalar diagnostics stay in the engine's units for
    /// the x-dependent columns (stationarity, step_norm; and feasibility when the row layer is
    /// off); an event's x and z are mapped, at depth 1 in their first n entries. A warm start
    /// crosses as x / d, z * d; its radius, regularization, hot factorization and prox centre are
    /// not carried (they are scaled-space state).
    ///
    /// A kOptimal on a scaled solve (column factors, the row/objective layer, or both) also
    /// needs every caller-unit stationarity component to be <= common.optimality_tol, whatever the
    /// size of the terms it sums (a guard against a factor that hides an O(1) gradient), and the
    /// complementarity over the
    /// objective factor to be <= common.optimality_tol. A point whose stationarity they refuse has
    /// its row prices re-estimated at the same x (SqpCounters::diagnostics.stationarity_polishes,
    /// adopted only when every test passes; a point refused by complementarity alone is not
    /// polished, the estimate being a stationarity fit); otherwise the
    /// refusal is counted in SqpCounters::scaled_convergence_refusals, and a window of
    /// kRefusalStallWindow (10) refused majors that each left x unchanged to rounding level
    /// (componentwise |dx_j| <= 10 eps max(1, |x_j|)) while the refusing measure did not fall by
    /// 10% ends
    /// the solve kStalled (StopReason::kCallerStationarityStalled; the message names the measure
    /// that refused); a moving iterate, or the entry
    /// of an elastic/restoration phase, restarts the window. The polish is polled against
    /// common.max_factorizations before it factorizes and each factorization is charged to
    /// SqpCounters::factorizations. A rule that
    /// would fire is confirmed by a second Jacobian read at x + 0.1 max(1, |x|); if the entrywise
    /// max of the two reads does not fire, nothing is installed. A confirmation that cannot be made
    /// (no finite probe point, a read that throws EvaluationError, a non-finite Jacobian entry in
    /// it) also installs nothing.
    ///
    /// THE DECISION TRAVELS WITH THE WARM START (SqpWarmStart::column_factors): a
    /// warm start the ingest gate admits and that carries a decision is solved under
    /// it, without the rule; so is a decision of "unscaled". Only the native
    /// SqpWarmStart carries it: the WarmStart payload route and interior-point
    /// crossover warm starts re-read the rule.
    /// A carried decision is taken only under the policy that made it (mode, gate, factor limit):
    /// under any other the rule and its confirmation read run again at the warm point.
    ///
    /// COST: whenever the rule runs, one Jacobian evaluation at the start point,
    /// counted in `evals_values` as the warm-start probe's is (none on a carried
    /// decision), and a second one (the confirmation read) when that one fires; a solve that fires
    /// also pays one full evaluation at the end (the caller-unit re-measurement, `evals_full`), two
    /// under kAuto, whose row layer re-measures too.
    ///
    /// Default kAuto. kAuto's engagement of the row
    /// layer uses the one-sided objective rule (problem_scaling.h,
    /// `amplify_objective`) unless `row_scaling` is on.
    SqpColumnScaling column_scaling = SqpColumnScaling::kAuto;

    /// kAuto's gate: the column factors' max/min spread at which a problem counts as badly scaled.
    ///
    /// kAuto's gate: the column factors' spread (max d / min d over columns with
    /// Jacobian data) at or above which a problem counts as badly scaled. Default
    /// 2^26 = 1/sqrt(machine epsilon), the spread past which the smaller columns'
    /// contributions keep fewer than half of a double's digits. A mesh transcription's
    /// spread grows like its node count (control columns enter every defect row as
    /// O(h)), and 2^26 leaves that growth unscaled to about 4e7 nodes. Must be finite
    /// and >= 1. Read only under kAuto.
    double column_scaling_threshold = 67108864.0;

    /// Symmetric clamp on the column factors under kAlways.
    ///
    /// Symmetric clamp on the column factors under `kAlways`: each is confined to
    /// [1/column_scaling_factor_max, column_scaling_factor_max]. Default 1024 (2^10), so the
    /// kAlways spread is at most 2^20, below kAuto's default gate 2^26. A column factor also
    /// scales the trust region in caller units (|dx_j| <= d_j * radius). Not read under kAuto,
    /// whose column factors `scaling_factor_max` clamps (up to 2^39 at its default). Must be
    /// finite and >= 1.
    double column_scaling_factor_max = 1024.0;

    /// Project the start point onto the declared box, or take it verbatim.
    /// Default true.
    ///
    /// `solve()` checks `x0`'s size and finiteness, never its box. At true, after
    /// those refusals and before the first evaluation, `x0` is clamped onto the
    /// box (`min(max(x, l), u)`, componentwise), and the number of components that
    /// lay strictly outside it is reported as `SqpCounters::diagnostics.start_point_clamps`. A
    /// point already inside its box is untouched. At false an out-of-box `x0` is
    /// evaluated where it stands, which on a model undefined outside the box
    /// returns `kNumericalError` in zero majors.
    ///
    /// It does not weaken the finiteness refusal (a NaN has no projection) or the
    /// non-finite-iterate exit. A warm solve starts at `warm.x` (including the
    /// multipliers-only seed), which since 0.2.2 is projected the same way at true
    /// and taken verbatim at false; `start_point_clamps` counts the `x0` argument
    /// only. Not a curvature source (docs/counters.md).
    bool project_start_point = true;

    /// The curvature source of the subproblems.
    ///
    /// The curvature source; see SqpHessianMode. Under
    /// kLbfgsDamped the model's eval_hess is never called
    /// (`SqpCounters::diagnostics.eval_hess_calls == 0`), `predicted_decrease` reads B, and every
    /// second-order reading an engine takes certifies the model B, not the NLP.
    SqpHessianMode hessian_mode = SqpHessianMode::kExact;

    /// EXPERIMENTAL — not yet swept inside the quasi-Newton program.
    /// The L-BFGS window length m under kLbfgsDamped.
    ///
    /// The L-BFGS window length m (pairs kept) under kLbfgsDamped; read in no other
    /// mode. Not read either where the model acts on at most
    /// `advanced.max_lbfgs_full_memory_dimension` variables (400 by default): it is a
    /// full-memory BFGS there. `validate()` refuses a value below 1.
    Index lbfgs_memory = 10;

    /// The dense-arm settings.
    SqpLinearOptions linear;

    /// The advanced tier: may change at any breaking release without a deprecation period; never
    /// changes in a patch release.
    SqpAdvancedOptions advanced;

    /// Experimental keys (experimental.): may be added, changed or removed in any release.
    ///
    /// Experimental keys (`experimental.`): options that may be added, changed, given a new
    /// default or removed in any release. Set through `<hven/experimental/options.h>`'s typed
    /// keys or by name; only explicitly set keys are stored. A key of the other engine's scope is
    /// refused by `validate()`. Must stay the last member.
    ExperimentalOptions experimental;
};

/// @brief The boundary validation SqpSolver's constructor runs over a whole
///        SqpOptions value.
///
/// Callers other than the driver may use it -- it is the cheapest way for a front
/// end to reject an options object before building a solver around it -- but the
/// driver validates unconditionally, so calling it first is an optimization,
/// never a prerequisite.
///
/// Every predicate is written as the NEGATION of the acceptance condition so that
/// NaN is rejected rather than admitted, which rests on the build's
/// `-fno-finite-math-only`.
///
/// @param opts The options object to validate.
/// @throws std::invalid_argument, naming the option and the value it had, on any
///         option the driver cannot honour: a non-positive or NaN tolerance, a
///         `common.max_iterations` outside [0, INT_MAX], an engaged
///         `max_factorizations` below 0, an engaged `time_limit_seconds` that is
///         not finite and positive, an `infinite_bound` <= 0 or NaN, a negative
///         `common.threads`, an engaged `qp.max_iterations` below 1,
///         an out-of-range enum (every enum field is checked), a non-positive or
///         NaN `trust_region_initial`, a `trust_region_max` below `trust_region_initial` (a +inf
///         `trust_region_initial` is exempt), a `trust_region_min` that is non-positive or above
///         either end of the range it floors, an ill-formed scaling or IPQP field (validated at
///         every `qp_mode`), a `restoration_resume_reduction` outside [0, 1) or NaN, a
///         `lbfgs_memory` below 1, a negative `max_lbfgs_full_memory_dimension`, a
///         `max_restoration_entries` below 0, a `max_consecutive_qp_failures` below 1, an invalid
///         `linear.dense_policy`, a `qp` regularization or tolerance that is NaN, infinite or out
///         of its range, a `qp.max_schur_border_dimension` below 0, a `qp.trust_region_radius` that
///         is negative or NaN, or an out-of-range `advanced` lever (`trust_region_growth`,
///         `ssn_farkas_residual_tol`, `ssn_uncertain_tol`, `ssn_levenberg_marquardt_scale`,
///         `ssn_levenberg_marquardt_exponent`, `elastic_rho_initial_headroom_rungs`,
///         `adaptive_dual_regularization_max`).
void validate(const SqpOptions &opts);

/// @brief Returns a full SqpOptions value for a named preset.
///
/// "default" is the only name, and it returns a default-constructed value.
///
/// @param name A preset name.
/// @throws std::invalid_argument, listing every valid name, if `name` is not one.
SqpOptions sqp_preset(std::string_view name);

/// @brief Writes EVERY field of @p o to @p os, one `name = value` line each, in
///        DECLARATION order.
///
/// The format is the one stated at `dump_options(const IpmOptions &,
/// std::ostream &)` (ipm/ipm_options.h). Nested blocks print under their
/// member names (`common.`, `qp.`, `linear.`, `advanced.`, `advanced.ipqp.`).
/// `advanced.make_strategy` prints `set` or `unset`.
///
/// @param o The options to write.
/// @param os The stream, borrowed: this call neither flushes nor closes it.
void dump_options(const SqpOptions &o, std::ostream &os);

/// @brief Returns @p base prepared for a worker context: one backend thread and
///        silent output (`worker_options(IpmOptions)`'s counterpart). Every other
///        field is carried through untouched.
SqpOptions worker_options(SqpOptions base);

} // namespace hven

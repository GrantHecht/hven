// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// sqp_elastic_ladder.cpp -- solves the elastic form of a subproblem, which puts a price on violated
// rows and so has a solution where the subproblem has none. A rung is one solve at one price; the
// ladder raises the price rung by rung. Here: whether a failed subproblem goes to the ladder
// (`elastic_entry_reason`) and how the ladder's answer is read (`read_elastic_answer`);
// sqp_major.cpp can still refuse it. The interior-point engine and the walk are called here.
// Not here: building the elastic QP (sqp/globalization/soc_elastic_restoration.cpp), the
// restoration phase (sqp_restoration.cpp). The interior-point path of sqp_qp_engines.cpp can call
// this file.

#include "sqp_elastic_ladder.h"

#include <algorithm>
#include <cassert>
#include <cmath>
#include <cstddef>
#include <cstring>
#include <limits>
#include <optional>
#include <stdexcept>
#include <string>
#include <utility>

#include <Eigen/SparseCore>
#include <fmt/format.h>

#include <hven/detail/solver/result_message.h>
#include <hven/detail/sqp/inner_boundary.h>
#include <hven/detail/sqp/kernel_qp_adapter.h>
#include <hven/detail/sqp/ladder_testing.h>
#include <hven/detail/sqp/qp_inexact_acceptance.h>
#include <hven/detail/sqp/qp_row_limit.h>
#include <hven/detail/sqp/sqp_engine_selection.h>
#include <hven/detail/sqp/sqp_solver_impl.h>

#include "sqp_evaluation.h"
#include "sqp_qp_engines.h"
#include "sqp_record.h"
#include "sqp_solver_internal.h"

namespace hven::detail {

// THE EVIDENCE-PLACED FIRST RUNG, WITH TWO CAPS: the FIRED block's multiplier norm places the
// first rung, FLOORED at today's start and capped by the escalation headroom and the
// dual-regularization safety margin -- sqp_solver.h's THE PLACEMENT BOUND has the rule.
static double elastic_initial_rho(const ElasticSeedSource &seed, double dual_mu,
                                  Index headroom_rungs, bool &ceiling_hit) {
    ceiling_hit = false;
    if (seed.evidence == nullptr || !seed.evidence->fired ||
        !std::isfinite(seed.evidence->dual_norm_start)) {
        return kElasticRhoInit;
    }
    const double priced = std::max(kElasticRhoInit, seed.evidence->dual_norm_start);
    double cap = kElasticRhoMax;
    for (Index k = 0; k < headroom_rungs; ++k) {
        cap /= kElasticRhoFactor;
    }
    // A dual_mu of zero or worse prices nothing -- the walk's misfire is proportional to the
    // product, so no product means no cap, and the headroom one still stands.
    if (std::isfinite(dual_mu) && dual_mu > 0.0) {
        cap = std::min(cap, kElasticRhoDualMuSafety / dual_mu);
    }
    // THE FLOOR OUTRANKS BOTH CAPS: a cap below kElasticRhoInit would enter the ladder cheaper
    // than the unseeded ladder's own start, which the floor exists to forbid.
    const double rho_0 = std::max(kElasticRhoInit, std::min(priced, cap));
    // CLAMPED IS READ OFF THE RESULT, NOT OFF THE CAP: at dual_mu >= 1e-4 the
    // margin's cap sits BELOW the floor, the floor wins, and `priced > cap` would report a clamp
    // on a placement that is exactly the unseeded ladder's own.
    ceiling_hit = rho_0 < priced;
    return rho_0;
}

// THE EVIDENCE ARM'S SEED: a WORKING SET, not a point. Which rows and bounds are TIGHT at the
// least-infeasible iterate by the RATIO rule on that iterate's own duals, and
// which slack columns start CLOSED because their row is no longer violated there.
static QpSolution elastic_evidence_seed(const ElasticQp &e, const QpProblem &qp,
                                        const IpqpInfeasibilityEvidence &ev,
                                        const SqpOptions &opts) {
    const Index n = e.n_orig;
    const Index me = qp.me();
    const Index mi = qp.mi();
    QpSolution s;
    s.status = QpStatus::kOptimal;
    // THE PRIMAL IS ZEROED, exactly as in elastic_seed: it is the engine's window CENTRE, and in
    // step variables that centre is p = 0. Everything this function carries is the WORKING SET.
    s.x = Vec::Zero(e.qp.n());
    s.bound_state.assign(static_cast<std::size_t>(e.qp.n()), BoundState::kFree);
    s.ineq_active.assign(static_cast<std::size_t>(mi), false);
    // A BLOCK THAT NEVER FIRED IS NOT EVIDENCE, however its fields are sized: no hint at all,
    // which with elastic_initial_rho's own floor makes a non-fired arm the unseeded ladder exactly.
    if (!ev.fired || ev.least_infeasible_x.size() != n) {
        return s;
    }
    const Vec &x = ev.least_infeasible_x;
    // THE STATED FALLBACK, not a gap: without the duals the ratio rule cannot be applied, so
    // activity is GEOMETRIC -- distance against feas_tol. On a row that distance is the TRUE
    // residual, negative and so always active, where the ratio arm reads the barrier slack.
    const bool have_duals = ev.least_infeasible_s.size() == mi &&
                            ev.least_infeasible_lambda_i.size() == mi &&
                            ev.least_infeasible_zl.size() == n &&
                            ev.least_infeasible_zu.size() == n && ev.least_infeasible_mu > 0.0;
    const double kappa = opts.advanced.ipqp.face_ratio_threshold;
    const double mu = std::max(ev.least_infeasible_mu, 0.0);
    // Spec 2.3 item 2, three-way and never forced: a pair whose members are both tiny is
    // UNCERTAIN, and an uncertain index is simply left OUT of the seed's working set.
    auto tight = [&](double distance, double dual) {
        return have_duals ? (distance < kappa * dual && dual > mu)
                          : distance <= opts.common.feasibility_tol;
    };

    const Vec eq_resid = me > 0 ? Vec(qp.be - qp.Ae * x) : Vec(0);
    const Vec iq_slack = mi > 0 ? Vec(qp.bi - qp.Ai * x) : Vec(0);
    for (Index j = 0; j < mi; ++j) {
        const double distance = have_duals ? ev.least_infeasible_s(j) : iq_slack(j);
        const double dual = have_duals ? ev.least_infeasible_lambda_i(j) : 0.0;
        s.ineq_active[static_cast<std::size_t>(j)] = tight(distance, dual);
    }
    // THE EFFECTIVE BOX, never the original bounds: zl/zu are the multipliers of the
    // WINDOW-CLAMPED bounds the escaped solve actually carried, and `e.qp`'s own original block
    // IS that same clamp -- so a variable pressed on a trust-region face is seen, not skipped.
    for (Index i = 0; i < n; ++i) {
        const double lo_eff = e.qp.lower(i);
        const double up_eff = e.qp.upper(i);
        const bool at_lo = std::isfinite(lo_eff) &&
                           tight(x(i) - lo_eff, have_duals ? ev.least_infeasible_zl(i) : 0.0);
        const bool at_up = std::isfinite(up_eff) &&
                           tight(up_eff - x(i), have_duals ? ev.least_infeasible_zu(i) : 0.0);
        const auto u = static_cast<std::size_t>(i);
        if (at_lo && at_up) {
            s.bound_state[u] = BoundState::kFixed;
        } else if (at_lo) {
            s.bound_state[u] = BoundState::kAtLower;
        } else if (at_up) {
            s.bound_state[u] = BoundState::kAtUpper;
        }
    }

    // THE SLACK COLUMNS, the one thing no failed-solve seed can say: a row RELAXED at p_ref
    // (build_elastic_subproblem's own point) may be satisfied at THIS one, and its slack then
    // starts CLOSED at its lower bound instead of free. Geometric by nature -- there is no dual.
    for (Index k = 0; k < me; ++k) {
        if (e.eq_slack[static_cast<std::size_t>(k)] != kNoSlack &&
            std::abs(eq_resid(k)) <= opts.common.feasibility_tol) {
            s.bound_state[static_cast<std::size_t>(e.eq_slack[static_cast<std::size_t>(k)])] =
                BoundState::kAtLower;
        }
    }
    for (Index j = 0; j < mi; ++j) {
        if (e.ineq_slack[static_cast<std::size_t>(j)] != kNoSlack &&
            iq_slack(j) >= -opts.common.feasibility_tol) {
            s.bound_state[static_cast<std::size_t>(e.ineq_slack[static_cast<std::size_t>(j)])] =
                BoundState::kAtLower;
        }
    }
    return s;
}

// One climb of the ladder: where it stands and what it has cost.
struct ElasticClimb {
    QpSolution qs_e;      ///< the answer of the rung that the climb stands on
    QpSolution qs_e_prev; ///< the rung before, where has_prev_rung: the stall test compares the two
    bool has_prev_rung = false;
    /// `qs_e` is a step that the rule refuses, taken as one (KernelQpAnswer::taken_refused). It is
    /// no minimizer, so the evidence at the cap reads neither this rung nor the one before.
    bool taken = false;
    bool prev_taken = false; ///< the same of `qs_e_prev`
    /// The climb ended on the proof of the multiplier stop, or at the cap on the evidence that
    /// raising the weight no longer lowers the violation. The stall test sets nothing here.
    bool exhausted_exit = false;
    double rho = 0.0;       ///< the penalty of the last rung
    double row_limit = 0.0; ///< the miss of a row that the kernel's rungs relax from
    Index rungs_climbed = 0;
    Index ladder_minor_total = 0; // report-only, as the next
    Index ladder_fact_total = 0;
};

// One rung. One that is called infeasible, which it cannot be, is a failed one
// (ElasticKernelCounts). The value of the model at 0 is no reference here: 0 misses the relaxed
// rows. A rung does not look for a way down where its second order is not verified: measured, that
// wins nothing.
static QpSolution solve_elastic_rung_on_kernel(const QpEngine &engine, const QpProblem &qp,
                                               const QpSolution &seed, const SqpOptions &opts,
                                               const ElasticLadderServices &services,
                                               bool &taken_refused,
                                               const detail::kernel::KernelStart *start) {
    detail::ElasticRungKernel &kernel = *services.kernel;
    const detail::DualSignUnits *const units = services.dual_sign_units;
    detail::InnerFailures *const failures = services.failures;
    detail::QnLiftBridge *const qn = services.qn;
    const detail::QpInexactBounds bounds = scaled_solve_bounds(opts, units);
    SideAnswer a = solve_side_on_kernel(
        detail::InnerPlace::kElasticKernel, kernel.adapter, engine, qp, kernel.counts,
        /*infeasible_is_failure=*/true, failures, qn, [&] {
            return detail::KernelQpRequest{.qp = with_hessian(qp, qn),
                                           .seed = &seed,
                                           .stop = kernel.stop,
                                           .deadline = kernel.deadline,
                                           .inexact = &bounds,
                                           .compare_with_zero = false,
                                           .nlp_feasibility_tol = opts.common.feasibility_tol,
                                           .take_lower_step = true,
                                           .leave_points = false,
                                           .use_declaration =
                                               qn == nullptr || qn->declares_convex_hessian(),
                                           .row_limit = kernel.row_limit,
                                           .start = start,
                                           .low_rank = low_rank_of(qn)};
        });
    if (start != nullptr) {
        ++(a.start_refused ? kernel.counts.failed_end_refused : kernel.counts.started_from_failed);
    }
    taken_refused = a.taken_refused;
    kernel.counts.taken_refused += taken_refused ? 1 : 0;
    return std::move(a.solution);
}

// THE TIER-SOLVED RUNG. One elastic rung, solved by the interior-point kernel
// instead of the walk, and mapped back into the `QpSolution` shape the ladder reads.
//
// THE STATUS IS DERIVED, NEVER FORCED. `ipqp_result_to_qp_solution` sets kOptimal
// unconditionally -- correct at its own two call sites, which have already judged the exit
// usable, and a SILENT FALSE CERTIFICATE here: the ladder breaks on `status != kOptimal`
// and its exhaustion verdict reads the same field, so a forced kOptimal would turn every
// tier escape into "this rung solved". The judgement is `ipqp_exit_is_a_usable_step`, the
// same predicate the kIpqp dispatch uses, and an unusable exit reports kIterationLimit -- NOT
// kInfeasible, which this kernel may never produce (spec section 6.3: the barrier tier
// yields a signature, never a certificate).
//
// THE COUNTERS ARE CHARGED WHERE A WALK RUNG'S ARE, and that is what preserves A9. The
// `IpqpCounters` group (`SqpCounters::diagnostics.ipqp`) is the PRIMARY tier's census -- the escape
// classification, the retirement tally, the routing partition, and A9's own
// `analyses + verifies == major_iters`. Folding a second engine's work into it would
// corrupt every one of those readings. So the rung's cost travels in the returned
// `QpCounters` instead, which `run_elastic_ladder` folds into the ENGINE-AGNOSTIC totals
// `SqpCounters::{qp_minor_iters, factorizations, symbolic_analyses}` exactly as it folds a
// walk rung's. A9 is preserved rather than re-stated: `ipqp_symbolic_analyses` still counts
// only primary-tier entries, and the elastic analysis is counted in
// `SqpCounters::symbolic_analyses`, where every kernel's analyses are counted.
//
// `minor_iters` CARRIES `ipqp_iters`, so the probe budget -- which trips on
// `qp_minor_iters` -- still reads something honest: one unit per subproblem-solver
// iteration, the same scale the walk's minors are on. It is a DIFFERENT iteration (an
// interior-point step, not an active-set exchange), and the budget's question is "is this
// probe spending iterations without converging?", which both answer.
static QpSolution solve_elastic_rung_on_tier(IpqpEngine &tier, const ElasticQp &elastic,
                                             const SqpOptions &opts, bool chain_from_carry,
                                             detail::QnLiftBridge *qn,
                                             detail::InnerFailures *failures) {
    // THE OVERRIDE IS LEFT AT ITS SENTINEL AND THE ENGINE CARRIES `tr_radius = +inf`
    // (see SqpSolver::elastic_ipqp_engine): together those make the tier's window INERT
    // for this rung, which is the walk rung's own contract at this call site.
    const QpSolveOverrides elastic_overrides;
    // THE RUNG-TO-RUNG CHAIN, the tier's analogue of the walk's working-set chain: only
    // `g` moves between rungs, so the engine's own carry is exactly the right restart.
    // The FIRST rung is cold -- `nullptr` IS cold unconditionally (ipqp_engine.h).
    const IpqpSeed *seed = chain_from_carry ? tier.warm_carry() : nullptr;
    // `run_elastic_ladder` emits the rung's own line at site `elastic_rung` immediately after
    // this returns, naming `kIpqp` when this function ran the rung and `kWalk` when the walk
    // did -- so the stream carries exactly one line per rung either way, and a second emit here
    // would double-count a tier-solved ladder's rungs against the counters that price it
    // (`elastic_activations + elastic_escalations`).
    // trace: qp.mode silent -- the ladder emits this rung's line itself, naming this kernel
    IpqpResult ires =
        detail::inner_ipqp(detail::InnerPlace::kElasticInterior, failures, tier, qn, [&] {
            return qn != nullptr
                       ? qn->solve(tier, elastic.qp, seed, opts.advanced.ipqp, elastic_overrides)
                       : tier.solve(elastic.qp, seed, opts.advanced.ipqp, elastic_overrides);
        });
    HVEN_SQP_SEAM_SOURCE(ires);
    // THE ANSWER GUARD AT THE SOURCE (qp_inexact_acceptance.h): a broken exit is an escape.
    (void)admit_ipqp_answer(tier, elastic.qp.n(), elastic.qp.me(), elastic.qp.mi(), ires);

    QpSolution qs;
    qs.status = ipqp_exit_is_a_usable_step(ires, opts.qp, opts.advanced.ipqp)
                    ? QpStatus::kOptimal
                    : QpStatus::kIterationLimit;
    copy_kernel_answer(ires, qs);
    qs.counters.minor_iters = ires.counters.ipqp_iters;
    qs.counters.factorizations = ires.counters.ipqp_factorizations;
    qs.counters.symbolic_analyses = ires.counters.ipqp_symbolic_analyses;
    qs.second_order = ires.second_order; // the engine's report, verbatim
    return qs;
}

// The rung's own row residual: the l1 gap between the augmented point and the rung's rows
// (the sum of its equality gaps and positive inequality gaps). 0 when the rung meets its rows.
static double elastic_rung_row_residual_l1(const ElasticQp &elastic, const Vec &x_aug) {
    const QpProblem &eq = elastic.qp;
    double r = 0.0;
    if (eq.me() > 0) {
        r += (eq.Ae * x_aug - eq.be).lpNorm<1>();
    }
    if (eq.mi() > 0) {
        r += (eq.Ai * x_aug - eq.bi).cwiseMax(0.0).sum();
    }
    return r;
}

// Solves rung after rung at rising weights until one of the ladder's reasons to end holds.
static void climb_elastic_ladder(QpEngine &engine, const QpProblem &qp, ElasticQp &elastic,
                                 QpSolution &seed_elastic, const SqpOptions &opts, SqpCounters &out,
                                 const ElasticLadderServices &services, ElasticClimb &climb) {
    IpqpEngine *const tier = services.tier;
    detail::QnLiftBridge *const qn = services.qn;
    detail::ElasticRungKernel *const kernel = services.kernel;

    QpSolution &qs_e = climb.qs_e;
    double prev_rung_bound = std::numeric_limits<double>::infinity();
    double prev_rho = 0.0;
    std::optional<detail::LeastViolationTest> least; // the multiplier stop, built at its first use
    for (;;) {
        // WHICH ENGINE SOLVES THIS RUNG. `tier` is non-null iff the
        // caller resolved `SqpOptions::elastic_rung_engine` to kTier; a caller
        // that passes nothing gets the walk, which is this function's whole
        // history and every existing test's expectation, byte for byte.
        //
        // DEFAULT OVERRIDES on the walk arm: the +inf tr_radius sentinel, because
        // the radius is already in the box above -- passing it
        // here would cap the SLACKS at Delta too. (The tier arm needs the same
        // thing and cannot get it from the sentinel, which it resolves to its own
        // radius; its engine is constructed with `tr_radius = +inf` instead.)
        // THE ROW-ACCURACY CAP (sqp_solver_impl.h) is the one lever a walk rung takes: the
        // caller's, or no cap.
        QpSolveOverrides elastic_overrides;
        elastic_overrides.row_accuracy_cap = services.row_accuracy_cap;
        elastic_overrides.row_accuracy_eq_rows = services.row_accuracy_eq_rows;
        if (engine.dump_enabled()) [[unlikely]] {
            engine.set_dump_site(fmt::format("rung{}", climb.rungs_climbed));
        }
        // THE RUNG'S OWN SCREEN: the rung is built from the screened subproblem, but its slack
        // columns, its slack ceilings and its penalty gradient rho * max(1, |residual|) are new
        // data, and they overflow on a residual near the top of the double range. A rung the
        // screen refuses is not solved: it fails as a kernel's kNumericalError rung does, which
        // ends the ladder below.
        climb.taken = false;
        if (!subproblem_admissible(elastic.qp, qn, detail::InnerPlace::kQuasiNewtonElastic,
                                   services.failures, kernel != nullptr)) {
            qs_e = screened_subproblem_failure(elastic.qp);
        } else if (kernel != nullptr) {
            std::optional<detail::kernel::KernelStart> start;
            if (!climb.has_prev_rung && kernel->failed_end != nullptr) {
                start = detail::widen_start(elastic, qp, *kernel->failed_end, climb.row_limit);
            }
            qs_e = solve_elastic_rung_on_kernel(engine, elastic.qp, seed_elastic, opts, services,
                                                climb.taken, start ? &*start : nullptr);
            (void)admit_qp_answer(engine, elastic.qp, qs_e);
            if (climb.taken && qs_e.status == QpStatus::kInexact) {
                detail::take_refused_qp_inexact(qs_e, detail::QpInexactSite::kElastic, out);
            }
        } else {
            HVEN_SQP_SEAM_ROUTE(kElastic);
            const auto walk = [&] {
                return qn != nullptr
                           ? qn->solve(engine, elastic.qp, seed_elastic, elastic_overrides)
                           : engine.solve(elastic.qp, seed_elastic, elastic_overrides);
            };
            qs_e = tier != nullptr
                       ? solve_elastic_rung_on_tier(*tier, elastic, opts, climb.has_prev_rung, qn,
                                                    services.failures)
                       : detail::inner_walk(detail::InnerPlace::kElasticWalk, services.failures,
                                            engine, qn, elastic.qp, walk);
            if (tier == nullptr) {
                HVEN_SQP_SEAM_SOURCE(qs_e);
            }
            // THE ANSWER GUARD AT THE SOURCE (qp_inexact_acceptance.h), before the inexact rule
            // reads the answer's multipliers.
            // A tier-solved rung was guarded at its source (admit_ipqp_answer, on the tier); its
            // conversion is re-read with no kernel state behind it.
            if (tier != nullptr) {
                (void)demote_unusable_optimal_answer(elastic.qp, qs_e);
            } else {
                (void)admit_qp_answer(engine, elastic.qp, qs_e);
            }
        }
        // A rung's inexact answer is decided by the driver's one rule; refused,
        // it ends the ladder as a non-optimal rung does.
        detail::resolve_qp_inexact(qs_e, scaled_solve_bounds(opts, services.dual_sign_units),
                                   detail::QpInexactSite::kElastic, out);
#ifdef HVEN_TESTING
        if (detail::testing::SqpLadderSeam::corrupt_elastic_rungs > 0 &&
            qs_e.status == QpStatus::kOptimal) {
            --detail::testing::SqpLadderSeam::corrupt_elastic_rungs;
            corrupt_optimal_answer(qs_e);
        }
#endif
        // THE OPTIMAL-ANSWER GUARD (v0.2.1): a rung whose answer is missized or not finite ends
        // the ladder as a non-optimal rung does (its step and slacks are read below, and a
        // missized step would project to a silent zero step).
        demote_unusable_optimal_answer(elastic.qp, qs_e);
        accumulate_qp_counters(out, qs_e.counters);
        climb.ladder_minor_total += qs_e.counters.minor_iters;
        climb.ladder_fact_total += qs_e.counters.factorizations;
        // ONE LINE PER RUNG, written where the rung has run and
        // BEFORE the four breaks below, so a climb stopping here still reports.
        //
        // The count over a solve is `elastic_activations + elastic_escalations`.
        // The kernel's rungs have none, as its main subproblems: QpTraceMode has no value for it.
        if (kernel == nullptr) {
            emit_qp_mode_line(services.trace,
                              tier != nullptr ? QpTraceMode::kIpqp : QpTraceMode::kWalk,
                              trace_outcome_of(qs_e.status), QpTraceModeSite::kElasticRung,
                              qs_e.counters.minor_iters);
        }
        if (qs_e.status != QpStatus::kOptimal) {
            // THE LAST OPTIMAL RUNG (SqpOptions::elastic_last_optimal_rung): a rung failing
            // above a solved one hands back the solved rung -- an optimal l1-penalty step at
            // the lower rho -- instead of the failure. Its cost is already folded above.
            // Always so for the kernel, which refuses for a missing proof where the walk ends.
            if ((opts.advanced.elastic_last_optimal_rung || kernel != nullptr) &&
                climb.has_prev_rung) {
                qs_e = std::move(climb.qs_e_prev);
                climb.taken = climb.prev_taken;
                ++out.diagnostics.elastic_last_rung_fallbacks;
            }
            if (kernel != nullptr) {
                ++(climb.has_prev_rung ? kernel->counts.ended_by_last_answer
                                       : kernel->counts.ended_without_answer);
            }
            break;
        }
        // MATERIALLY NONZERO IS MEASURED ON THE VIOLATION, not on
        // the scaled variable: feas_tol is a tolerance on
        // constraint violation, and sigma_j is a change of units.
#ifdef HVEN_TESTING
        // THE WALK-CAP SEAM, mid-ladder (ladder_testing.h): this rung off its rows.
        if (detail::testing::SqpLadderSeam::off_rows_inloop_rungs > 0) {
            --detail::testing::SqpLadderSeam::off_rows_inloop_rungs;
            ++detail::testing::SqpLadderSeam::off_rows_forced;
            qs_e.x.head(elastic.n_orig) = elastic.p_ref;
            qs_e.x.segment(elastic.n_orig, elastic.ns).setZero();
        }
#endif
        const Vec v = elastic.slack_violations(qs_e.x);
        const double v_max = v.size() > 0 ? v.maxCoeff() : 0.0;
        // SHUT means the step's violation bound is within tolerance: the slacks AND the rung's
        // own rows, the bound `closed` reads below. A rung off its rows is not shut.
        const double rung_row_residual = elastic_rung_row_residual_l1(elastic, qs_e.x);
        const double rung_bound = v.size() > 0 ? v.lpNorm<1>() + rung_row_residual : 0.0;
        // THE MULTIPLIER STOP (LeastViolationTest): no higher weight can lower this open rung's
        // violation, and that is proved, so the next rungs would only trade model value for
        // nothing. Before the test of the cap, whose evidence proves nothing, and before the early
        // exit below, which does not either.
        const detail::ElasticQp::CallerViolation miss =
            elastic.caller_violation(qs_e.x).value_or(detail::ElasticQp::CallerViolation{
                v_max, v.size() > 0 ? v.lpNorm<1>() : 0.0, rung_row_residual});
        const bool open = !(miss.slack_max + miss.residual_sum <= opts.common.feasibility_tol);
        // The stop's proof speaks of the QP's rows. Where the model has more
        // (ElasticSeedSource::all_rows) it proves nothing about them: THE LIMIT, below.
        if (services.stop != nullptr && open) {
            if (!least) {
                least.emplace(elastic,
                              kernel != nullptr ? climb.row_limit : opts.qp.feasibility_tol);
            }
            if (least->proves_least(qs_e.x, qs_e.lambda_e, qs_e.lambda_i, climb.rho,
                                    climb.qs_e_prev.lambda_e, climb.qs_e_prev.lambda_i, prev_rho,
                                    opts.common.feasibility_tol * elastic.largest_slack_unit(),
                                    *services.stop)) {
                climb.exhausted_exit = true;
                break;
            }
        }
        if (!(climb.rho < kElasticRhoMax)) {
            // At the cap: exhausted when the last increase left the bound flat -- |gain| <=
            // kElasticWeightGainRel of max(1, own bound), either sign (the two bounds agree to
            // rounding, and the sign of rounding is a property of the build) -- or when there was
            // no earlier rung to compare (a first rung placed at the cap). A real worsening or a
            // real gain is not exhaustion.
            climb.exhausted_exit =
                !climb.taken && !(climb.has_prev_rung && climb.prev_taken) &&
                elastic_weight_gain_exhausted(climb.has_prev_rung, prev_rung_bound, rung_bound);
            break;
        }
        if (!open) {
            break;
        }
        // THE STALL EARLY-EXIT. This rung left the augmented
        // solution where the PREVIOUS one left it -- so, per THE
        // STALL EARLY-EXIT note above, escalating further only
        // re-solves the same reduced system at a larger rho it
        // never reads. Stop here instead of paying for rungs
        // whose answer is already in hand. Compared on the FULL
        // augmented x (original block AND slacks), not just the
        // slack violations `v` above: a stall is "this rung
        // changed nothing", and the slacks alone cannot rule out
        // a p that moved while s happened not to.
        if (opts.advanced.elastic_ladder_early_exit && climb.has_prev_rung &&
            (qs_e.x - climb.qs_e_prev.x).lpNorm<Eigen::Infinity>() <=
                kElasticStallScale * std::max(1.0, climb.qs_e_prev.x.lpNorm<Eigen::Infinity>())) {
            break;
        }
        prev_rho = climb.rho;
        climb.rho = std::min(climb.rho * kElasticRhoFactor, kElasticRhoMax);
        set_elastic_penalty(elastic, climb.rho);
        ++out.diagnostics.elastic_escalations;
        ++climb.rungs_climbed;
        climb.qs_e_prev = qs_e;
        climb.prev_taken = climb.taken;
        prev_rung_bound = rung_bound;
        climb.has_prev_rung = true;
        // CHAIN THE SEED. Only g changes between rungs, so
        // H/Ae/Ai's hashes and the effective (primal_delta,
        // dual_mu) pair are already unchanged -- but walk_engine.h's
        // HOT-START REUSE condition (b) needs the seed working set
        // to equal the IMMEDIATELY PRECEDING solve's exit working
        // set, and re-seeding every rung from the original
        // kInfeasible solve fails it on rung 2 and after.
        // Measured: one K0 rebuild per rung (7 factorizations for
        // the ladder) against 1 with the chain. seed.x is zeroed
        // for the standing reason (see WARM SEEDING): it is the
        // engine's window CENTER -- except under the witness start,
        // which keeps it: only g moves, so rung k's solution is
        // feasible for rung k+1, and the elastic solve has no window.
        // THE WALK'S CHAIN. The tier's own chain is its `warm_carry()`, taken
        // inside `solve_elastic_rung_on_tier` from the second rung on, so these
        // lines are the walk arm's and are simply inert on the tier arm --
        // `seed_elastic` is not read there.
        // The kernel goes on from the rung's own point, which stays feasible.
        seed_elastic = qs_e;
        if (!opts.advanced.elastic_witness_start && kernel == nullptr) {
            seed_elastic.x.setZero();
        }
    }
}

// Keeps the step of a taken rung only where it closes the rows or approaches them.
static void keep_step_if_violation_falls(const ElasticQp &elastic, const SqpOptions &opts,
                                         ElasticClimb &climb) {
    QpSolution &qs_e = climb.qs_e;

    // THE STEP OF A TAKEN RUNG is handed back only if it closes the rows or misses them by less
    // than p_ref does (beyond rounding, kElasticStallScale). One that lowers the model's value
    // alone is good for climbing on, but as a step it would keep a problem without a feasible point
    // from the restoration that finds this out.
    if (climb.taken) {
        const Vec v = elastic.slack_violations(qs_e.x);
        const double bound =
            (v.size() > 0 ? v.lpNorm<1>() : 0.0) + elastic_rung_row_residual_l1(elastic, qs_e.x);
        const auto miss = elastic.caller_violation(qs_e.x);
        const double user_bound = miss ? miss->slack_sum + miss->residual_sum : bound;
        if (!(user_bound <= opts.common.feasibility_tol ||
              bound < elastic.violation_l1 * (1.0 - kElasticStallScale))) {
            // This also drops a proof by the multiplier stop: with an ordinary earlier rung its
            // step is handed back, as after a rung without an answer, and the driver judges that
            // step as any other.
            climb.exhausted_exit = false;
            if (climb.has_prev_rung && !climb.prev_taken) {
                qs_e = std::move(climb.qs_e_prev);
                climb.taken = climb.prev_taken;
            } else {
                qs_e.status = QpStatus::kNumericalError;
                climb.taken = false;
            }
        }
    }
}

// What the rung that the climb stands on says of the subproblem: the slacks, the rows, whether the
// step can be used. The rungs' costs and the penalties are the caller's to fill. `must_approach`
// says which rule a step that leaves rows open is read by, as read before the climb.
static ElasticLadderReport read_elastic_answer(const ElasticQp &elastic, const QpProblem &qp,
                                               const ElasticSeedSource &seed, bool must_approach,
                                               double window, const SqpOptions &opts,
                                               detail::QnLiftBridge *qn,
                                               const ElasticClimb &climb) {
    const QpSolution &qs_e = climb.qs_e;

    // THE EXHAUSTION SIGNATURE (see the note): the ladder is
    // spent and the tier has nothing to offer -- the relaxation
    // is still materially open, no admissible step reduces the
    // LINEARIZED violation, and the model promises no objective
    // decrease either.
    const Vec s_final =
        qs_e.status == QpStatus::kOptimal ? elastic.slack_violations(qs_e.x) : Vec::Zero(0);
    const double slack_l1 = s_final.size() > 0 ? s_final.lpNorm<1>() : 0.0;
    const Vec p_elastic =
        qs_e.status == QpStatus::kOptimal ? Vec(qs_e.x.head(qp.n())) : Vec::Zero(qp.n());
    // THE RUNG'S OWN ROWS. The slacks measure the step's linearized
    // violation only if the rung meets its own rows: a^T p + sigma*s = b is what
    // makes sigma*s the residual of a^T p = b. A rung returned kOptimal OFF its rows
    // (the engine's footprint excuse, now capped, did exactly that at s = 0) would
    // read closed on a step that closes nothing. So the step's violation is bounded
    // above -- |a^T p - b| <= sigma*s + |a^T p + sigma*s - b| -- and both tests read
    // the bound; on a rung that meets its rows it is slack_l1 to within the rows'
    // rounding.
    const double rung_residual_l1 =
        qs_e.status == QpStatus::kOptimal ? elastic_rung_row_residual_l1(elastic, qs_e.x) : 0.0;
    double step_violation_bound = slack_l1 + rung_residual_l1;
#ifdef HVEN_TESTING
    if (detail::testing::SqpLadderSeam::report_reads_slacks_only) {
        step_violation_bound = slack_l1;
    }
#endif
    // GUARDED LIKE promises_f/usable: on a non-kOptimal rung s_final
    // is Zero(0), so an unguarded `closed` would read TRUE off a VACUOUS zero --
    // inert at today's call site, a landmine for any later consumer of the report.
    double user_violation_bound = step_violation_bound;
    if (const auto miss =
            qs_e.status == QpStatus::kOptimal ? elastic.caller_violation(qs_e.x) : std::nullopt) {
        user_violation_bound = miss->slack_sum + miss->residual_sum;
#ifdef HVEN_TESTING
        if (detail::testing::SqpLadderSeam::report_reads_slacks_only) {
            user_violation_bound = miss->slack_sum;
        }
#endif
    }
    const bool closed =
        qs_e.status == QpStatus::kOptimal && user_violation_bound <= opts.common.feasibility_tol;
    // WHERE THE QP CARRIES FEWER ROWS THAN THE MODEL (ElasticSeedSource::all_rows), an approach is
    // a fall over all of them: a step can lower the rows it carries and raise the sum of all.
    // THE LIMIT. The rung is least for the rows of the QP, not for those of the model. So where
    // rows are set aside, a refusal does not prove that no step in the region gains more than
    // kElasticUsefulShare * min(1, r) of h: another step may approach all rows. All that follows
    // from the refusal is what follows from any exhausted ladder: restoration is asked.
    bool reduced = false;
    if (qs_e.status == QpStatus::kOptimal) {
        if (must_approach && seed.all_rows != nullptr) {
            const std::optional<double> h0 =
                linearized_violation_all_rows(*seed.all_rows, elastic.p_ref);
            const std::optional<double> h =
                linearized_violation_all_rows(*seed.all_rows, p_elastic);
            reduced = h0 && h && *h0 - *h > kElasticUsefulShare * std::min(1.0, window) * *h0;
        } else {
            reduced =
                must_approach
                    ? elastic.violation_l1 - step_violation_bound > elastic.useful_fall
                    : step_violation_bound <= elastic.violation_l1 - opts.common.feasibility_tol;
        }
    }
    // EXACT ZERO, DELIBERATELY: see THE KNIFE-EDGE RULING above
    // for why a tolerance was considered and not added here.
    const bool promises_f = qs_e.status == QpStatus::kOptimal &&
                            (qn != nullptr ? qn->predicted_decrease(qp, p_elastic)
                                           : predicted_decrease(qp, p_elastic)) > 0.0;
    // WHERE A STEP MUST APPROACH, A PROMISE OF f COUNTS ONLY IF THE ROWS ARE MET, in the solver's
    // units: that is a merit, not a claim. The ladder ends on the LARGEST miss and `closed` reads
    // the SUM, so a rung at a feasible iterate can be open: restoration would have nothing to
    // restore there.
    const bool promise_counts =
        !must_approach || *seed.approach_from <= opts.common.feasibility_tol;
    const bool usable = closed || reduced || (promises_f && promise_counts);

    // ONE STRUCT-FILL, NO RE-DERIVATION: each field is the expression the driver
    // read in place. `elastic` and `qs_e` move out LAST, after p_elastic, the
    // flags and the three row fields have read them.
    ElasticLadderReport report;
    report.slack_l1 = slack_l1;
    report.rung_residual_l1 = rung_residual_l1;
    report.p_elastic = p_elastic;
    report.closed = closed;
    report.prices_verified = closed && !climb.taken;
    report.taken_for_step = climb.taken && qs_e.status == QpStatus::kOptimal;
    report.closed_in_solver_units =
        qs_e.status == QpStatus::kOptimal && step_violation_bound <= opts.common.feasibility_tol;
    report.reduced = reduced;
    report.promises_f = promises_f;
    report.usable = usable;
    report.weight_exhausted = qs_e.status == QpStatus::kOptimal && climb.exhausted_exit;
    report.qp_status = qs_e.status;
    report.qp_minor_iters = qs_e.counters.minor_iters;
    report.qp_factorizations = qs_e.counters.factorizations;
    report.step_norm = p_elastic.size() > 0 ? p_elastic.lpNorm<Eigen::Infinity>() : 0.0;
    return report;
}

ElasticLadderReport run_elastic_ladder(QpEngine &engine, const QpProblem &qp,
                                       const ElasticSeedSource &seed, double window,
                                       const SqpOptions &opts, SqpCounters &out,
                                       std::optional<double> rho_0_override,
                                       const ElasticLadderServices &services) {
    IpqpEngine *const tier = services.tier;
    detail::QnLiftBridge *const qn = services.qn;
    detail::ElasticRungKernel *const kernel = services.kernel;
    const detail::CallerRowUnits *const row_units = services.row_units;
    // VALIDATED AT THE BOUNDARY (CLAUDE.md section 4): a negative or NaN window crosses the
    // elastic box silently -- `build_elastic_subproblem` clamps lo/up against it with no check.
    if (!(window >= 0.0)) {
        throw std::invalid_argument(
            fmt::format("run_elastic_ladder: window is {}, expected >= 0 (+inf legal)", window));
    }
    // AND THE OVERRIDE ON THE SAME TERMS: it is CLAMPED rather than read, so a NaN
    // would resolve silently to the floor and a caller's mistake would look like a placement.
    if (rho_0_override.has_value() && !(*rho_0_override > 0.0)) {
        throw std::invalid_argument(
            fmt::format("run_elastic_ladder: rho_0_override is {}, expected > 0 (+inf legal, "
                        "clamped to kElasticRhoMax)",
                        *rho_0_override));
    }
    ++out.elastic_activations;

    // BOTH HARD-WIRED SITES MOVE TOGETHER -- the construction's penalty and the ladder's own
    // `rho` -- or the ladder would start at one penalty and escalate from another.
    bool rho0_ceiling_hit = false;
    // AN OVERRIDDEN PLACEMENT IS THE CALLER'S OWN, not a reading of the evidence: it is clamped
    // into the ladder's own range and reported as UNCLAMPED, because no cap refused anything.
    const double rho_0 = rho_0_override.has_value()
                             ? std::min(kElasticRhoMax, std::max(kElasticRhoInit, *rho_0_override))
                             : elastic_initial_rho(seed, opts.qp.dual_regularization,
                                                   opts.advanced.elastic_rho_initial_headroom_rungs,
                                                   rho0_ceiling_hit);
    if (rho0_ceiling_hit) {
        ++out.diagnostics.elastic_rho0_ceiling_hits;
    }
    // A row that misses p_ref by no more than this tolerance gets no slack. The kernel holds its
    // rows to the QP's own tolerance and proves a rung infeasible that has neither the slack nor a
    // point, so for it the rows are relaxed from that tolerance on. The walk's rung is as it was.
    // On a scaled solve each row is read in the caller's units, and the kernel's tolerance is the
    // limit of this entry's rungs.
    const double kernel_limit = kernel == nullptr         ? std::numeric_limits<double>::infinity()
                                : kernel->row_limit > 0.0 ? kernel->row_limit
                                                          : opts.qp.feasibility_tol;
    ElasticQp elastic = build_elastic_subproblem(qp, window, rho_0, opts.common.feasibility_tol,
                                                 row_units, kernel_limit);
    // WHICH RULE A STEP THAT LEAVES ROWS OPEN IS READ BY (ElasticLadderReport::usable). Without the
    // stricter one no fall is asked for, and the multiplier stop has nothing to hide.
    const bool must_approach = seed.approach_from.has_value();
    if (!must_approach) {
        elastic.useful_fall = -std::numeric_limits<double>::infinity();
    }
    QpSolution seed_elastic =
        seed.evidence != nullptr
            ? elastic_evidence_seed(elastic, qp, *seed.evidence, opts)
            : elastic_seed(elastic, seed.failed != nullptr ? *seed.failed : QpSolution{});
    // THE WITNESS START (elastic.h): the walk rung starts feasible instead of at (0, 0). The
    // window is in the box and the solve's own radius is +inf, so x is no window centre here.
    if (opts.advanced.elastic_witness_start && tier == nullptr) {
        place_elastic_seed_at_witness(elastic, qp, seed_elastic);
    }

    ElasticClimb climb;
    climb.rho = rho_0;
    climb.row_limit = kernel_limit;
    climb_elastic_ladder(engine, qp, elastic, seed_elastic, opts, out, services, climb);
    keep_step_if_violation_falls(elastic, opts, climb);

#ifdef HVEN_TESTING
    // THE WALK-CAP SEAM (ladder_testing.h): the rung the uncapped footprint excuse returned.
    if (detail::testing::SqpLadderSeam::off_rows_rungs > 0 &&
        climb.qs_e.status == QpStatus::kOptimal) {
        --detail::testing::SqpLadderSeam::off_rows_rungs;
        ++detail::testing::SqpLadderSeam::off_rows_forced;
        climb.qs_e.x.head(elastic.n_orig) = elastic.p_ref;
        climb.qs_e.x.segment(elastic.n_orig, elastic.ns).setZero();
    }
#endif
    ElasticLadderReport report =
        read_elastic_answer(elastic, qp, seed, must_approach, window, opts, qn, climb);
    report.rho_0 = rho_0;
    report.rho0_ceiling_hit = rho0_ceiling_hit;
    report.total_minor_iters = climb.ladder_minor_total;
    report.total_factorizations = climb.ladder_fact_total;
    report.rungs_climbed = climb.rungs_climbed;
    report.rho_final = climb.rho;
    report.elastic = std::move(elastic);
    report.qs_e = std::move(climb.qs_e);
    return report;
}

#ifdef HVEN_TESTING
// THE OPTIMAL-ANSWER GUARD'S INJECTOR (SqpLadderSeam::corrupt_kind): a kOptimal answer broken the
// way the guard exists for, after the kernel returned it and before the guard reads it.
void corrupt_optimal_answer(QpSolution &qs) {
    using detail::testing::SqpLadderSeam;
    ++SqpLadderSeam::corrupted;
    switch (SqpLadderSeam::corrupt_kind) {
    case 1: // one NaN in the step, the rest as solved
        qs.x(0) = std::numeric_limits<double>::quiet_NaN();
        break;
    case 2: // the step one entry too long
        qs.x.conservativeResize(qs.x.size() + 1);
        qs.x(qs.x.size() - 1) = 0.0;
        break;
    case 3: // one NaN equality multiplier
        qs.lambda_e(0) = std::numeric_limits<double>::quiet_NaN();
        break;
    case 4: // the inequality multipliers one entry too long
        qs.lambda_i.conservativeResize(qs.lambda_i.size() + 1);
        qs.lambda_i(qs.lambda_i.size() - 1) = 0.0;
        break;
    case 5: // one NaN in the LAST entry of the step (an elastic rung's last slack)
        qs.x(qs.x.size() - 1) = std::numeric_limits<double>::quiet_NaN();
        break;
    default:
        break;
    }
}
#endif

SqpElasticLadderRow make_elastic_ladder_row(const ElasticLadderReport &report,
                                            SqpElasticEntry entry, QpStatus main_status,
                                            bool usable) {
    SqpElasticLadderRow lr;
    lr.entry = entry;
    lr.main_status = main_status;
    lr.rung_status = report.taken_for_step ? QpStatus::kInexact : report.qp_status;
    lr.rho = report.rho_final;
    lr.rungs = report.rungs_climbed;
    lr.closed = report.closed;
    lr.reduced = report.reduced;
    lr.promises_f = report.promises_f;
    lr.slack_l1 = report.slack_l1;
    lr.exhausted = !usable;
    lr.rho_0 = report.rho_0;
    lr.minor_iterations = report.total_minor_iters;
    lr.factorizations = report.total_factorizations;
    return lr;
}

QpSolution certified_feasibility_fallback(QpEngine &engine, const QpProblem &qp, const NlpEval &ev,
                                          const QpSolution *seed,
                                          const IpqpInfeasibilityEvidence &evidence,
                                          const QpSolveOverrides &overrides, const SqpOptions &opts,
                                          double window, SqpCounters &out, SqpMajorRow &row,
                                          std::optional<ElasticLadderReport> &fallback_report,
                                          SqpFallbackVerdictTraceEvent &verdict,
                                          const ElasticLadderServices &services) {
    TraceSink *const sink = services.trace;
    detail::QnLiftBridge *const qn = services.qn;
    const detail::DualSignUnits *const dual_sign_units = services.dual_sign_units;
    detail::InnerFailures *const failures = services.failures;
    // VALIDATED AT THE BOUNDARY, on the same terms as the ladder's own (CLAUDE.md section 4).
    // P6's "no evidence CONTENT throws" is untouched: this is the window, not the block.
    if (!(window >= 0.0)) {
        throw std::invalid_argument(fmt::format(
            "certified_feasibility_fallback: window is {}, expected >= 0 (+inf legal)", window));
    }
    // THE EVIDENCE IS RECORDED FROM THE PARAMETER, before anything runs and whichever rung
    // answers: these two are telemetry on this row, never an input to the verdict (pin P7).
    row.ipqp_least_infeasible_primal = evidence.least_infeasible_primal;
    row.ipqp_farkas_corroborated = evidence.farkas_corroborated;
    fallback_report.reset();
    // ONE EVENT PER ENTRY, RESET FIRST: an entry that returns early still describes itself, and
    // a stale event from the previous major would describe the wrong one.
    verdict = SqpFallbackVerdictTraceEvent{};
    (void)ev;
    (void)seed;
    // RUNG B, the one cold walk of an entry.
    const auto cold_walk = [&](detail::InnerPlace place) {
        if (engine.dump_enabled()) [[unlikely]] {
            engine.set_dump_site("fallback");
        }
        HVEN_SQP_SEAM_ROUTE(kFallback);
        QpSolution cold = detail::inner_walk(place, failures, engine, qn, qp, [&] {
            return qn != nullptr ? qn->solve(engine, qp, overrides) : engine.solve(qp, overrides);
        });
        HVEN_SQP_SEAM_SOURCE(cold);
        (void)admit_qp_answer(engine, qp, cold); // THE ANSWER GUARD AT THE SOURCE
        detail::resolve_qp_inexact(cold, scaled_solve_bounds(opts, dual_sign_units),
                                   detail::QpInexactSite::kMain, out);
        emit_qp_mode_line(sink, QpTraceMode::kWalk, trace_outcome_of(cold.status),
                          QpTraceModeSite::kFallbackRungB, cold.counters.minor_iters);
        return cold;
    };
    // RUNG B DIRECTLY, WITHOUT ENTERING RUNG A AT ALL: a block that never FIRED is not
    // evidence, so a caller carrying none gets the unseeded ladder's body exactly -- one
    // cold walk, no activation charged and NO counter in the partition.
    if (!evidence.fired) {
        return cold_walk(detail::InnerPlace::kFallbackWithoutLadder);
    }

    // RUNG A -- THE ELASTIC QP, ALWAYS. Feasible by construction, so the suspicion is answered
    // by SOLVING something rather than by accumulating symptoms (this header's ELASTIC TIER
    // note). The EVIDENCE arm: the tier escaped with no QpSolution to map a seed from.
    const ElasticSeedSource elastic_seed_source{nullptr, &evidence};
    // EVERY ACTIVATION THIS ROUTE RAISED, whatever the engine then did with it:
    // the counter is named for activations, so the first attempt is charged here and the retry
    // below charges its own -- `elastic_activations == walk-route + elastic_from_ipqp_escape`.
    ++out.diagnostics.elastic_from_ipqp_escape;
    // Rung A takes the caller's services with two changes: its rows are held to the cap of this
    // subproblem's overrides, and it gets no kernel, since this branch asks the tier or the walk.
    ElasticLadderServices rung_services = services;
    rung_services.row_accuracy_cap = overrides.row_accuracy_cap;
    rung_services.row_accuracy_eq_rows = overrides.row_accuracy_eq_rows;
    rung_services.kernel = nullptr;
    ElasticLadderReport report = run_elastic_ladder(engine, qp, elastic_seed_source, window, opts,
                                                    out, std::nullopt, rung_services);
    // THE ENTRY'S CLAMP, kept across the retry below: an OVERRIDE placement reads UNCLAMPED, and
    // a clamp the engine then declined is the most interesting row this telemetry has.
    const bool entry_ceiling_hit = report.rho0_ceiling_hit;
    // THE RETRY AT THE FLOOR: a price the engine declined is a failed hint, not a
    // verdict on the reformulation, so the unseeded ladder's own penalty gets one attempt
    // before rung B. It is
    // charged as the second activation it is, and the partition reads THIS ladder's outcome.
    // A STOP ended the ladder: the caller abandons the subproblem.
    if (detail::stop_flag_set(engine.stop_flag())) [[unlikely]] {
        return QpSolution{};
    }
    if (report.qp_status != QpStatus::kOptimal && report.rho_0 > kElasticRhoInit) {
        ++out.diagnostics.elastic_floor_retries;
        ++out.diagnostics.elastic_from_ipqp_escape;
        verdict.floor_retry = true;
        const Index first_minor = report.total_minor_iters; // I19-1, report-only
        const Index first_fact = report.total_factorizations;
        report = run_elastic_ladder(engine, qp, elastic_seed_source, window, opts, out,
                                    kElasticRhoInit, rung_services);
        report.total_minor_iters += first_minor;
        report.total_factorizations += first_fact;
    }
    // ONE BOOL ACROSS THE RETRY, so the row, the event and `elastic_rho0_ceiling_hits` all read
    // THIS ENTRY's placement rather than the surviving ladder's.
    report.rho0_ceiling_hit = entry_ceiling_hit || report.rho0_ceiling_hit;
    verdict.entered_rung_a = true;
    verdict.rho_0 = report.rho_0;
    verdict.rho0_ceiling_hit = report.rho0_ceiling_hit;
    verdict.qp_minor_iters = report.qp_minor_iters;
    verdict.qp_factorizations = report.qp_factorizations;
    // RUNG B -- THE COLD WALK, ON A RUNG A THE ENGINE DECLINED. The engine can still refuse a
    // feasible problem, and the unseeded ladder's body is what carries that refusal: the
    // walk's solution goes back UNCHANGED, with no report, so the routing chain behaves
    // exactly as it did.
    if (report.qp_status != QpStatus::kOptimal) {
        ++out.diagnostics.ipqp_fallback_rung_b;
        verdict.verdict = SqpTraceFallbackVerdict::kRungB;
        return cold_walk(detail::InnerPlace::kFallbackAfterLadder);
    }
    // RUNG A OWNS THE ANSWER, whichever verdict it carries: the three arms below are the
    // rung-A-owned side of the ENTRY partition, whose fourth arm is the rung-B return above.
    QpSolution qs = elastic_project(report.elastic, qp, report.qs_e,
                                    /*carry_multipliers=*/report.prices_verified);
    if (!report.usable) {
        // THE EXHAUSTION CERTIFICATE, and the only kInfeasible this function SYNTHESIZES (rung
        // B's own passes through verbatim): the relaxation is still open at the ladder's
        // ceiling. The projected block travels for SHAPE only -- the status forbids taking it.
        qs.status = QpStatus::kInfeasible;
        verdict.verdict = SqpTraceFallbackVerdict::kExhausted;
    } else if (report.closed) {
        // A FALSE SUSPICION, and the counter that grades section 6.3's detector: the relaxation
        // shut, so this answer IS the unrelaxed subproblem's.
        ++out.diagnostics.ipqp_suspicion_disproved;
        verdict.verdict = SqpTraceFallbackVerdict::kDisproved;
    } else {
        verdict.verdict = SqpTraceFallbackVerdict::kRelaxed;
    }
    // THE RUNGS' COUNTERS ARE ALREADY IN `out` -- run_elastic_ladder folds every one of them
    // there -- so the returned solution carries NONE: the driver accumulates whatever it is
    // handed, and a second copy would double-charge this major's minor iters and factorizations.
    qs.counters = QpCounters{};
    fallback_report = std::move(report);
    return qs;
}

// Why a failure of the walk enters the elastic ladder although the linearization is not proved
// infeasible, or that it does not. Only reads. rung_left: the retry ladder has a rung for it.
SqpSolverImpl::ElasticReasonsWithoutProof
SqpSolverImpl::elastic_reasons_without_proof(const SolveState &st, const MajorState &mj,
                                             const AssemblyEvalSeam &seam, bool retryable,
                                             bool rung_left) const {
    ElasticReasonsWithoutProof reasons;
    // THE WORKING-SET TERMINATION ROUTE, WITH THE GUARD. A walk subproblem that ends
    // kNumericalError THROUGH a dependency-blocker termination is a QP the working set could not
    // finish, which at an infeasible linearization the shrink ladder cannot fix (a
    // smaller box is a subset). It opens the elastic tier -- but only where there
    // is violation for the slacks to carry: at h <= feas_tol the elastic QP has no
    // slacks and IS the failed QP (DALLASM major 1), so the shrink ladder
    // stays. h reads the box.
    const bool linearization_violated =
        mj.off_rows(constraint_violation_l1(st.iterate.ev) +
                        box_violation_l1(st.iterate.x, seam.lower(), seam.upper()),
                    opts_.common.feasibility_tol);
    reasons.e2_termination_to_elastic =
        mj.walk_owns_this_qp && mj.qs.status == QpStatus::kNumericalError &&
        (mj.qs.counters.diagnostics.dep_blocker_terminations > 0 ||
         mj.qs.counters.diagnostics.zero_motion_cap_hits > 0 ||
         mj.qs.counters.diagnostics.dep_certificate_rejections > 0) &&
        linearization_violated;
    // A certificate BOUND-HALF refusal (formerly kInfeasible) is a QP the working set could not
    // finish, routed as a dependency-blocker termination -- and at any h when its iterate stands
    // too far off its box for the shrink ladder (qp_failure_is_retryable), which would otherwise
    // end the solve.
    // A retryable bound refusal is a trust-region-window-only leak (the model box met within
    // feas_tol): the certificate's box includes the window, the ladder's does not. A ROW-HALF
    // refusal (formerly kInfeasible without a verified certificate) goes to elastic AT ANY
    // h: at h <= feas_tol the shrink ladder replayed it (MSS2 sqp-qn).
    // NOT ON THE PHASE'S CURVATURE-SWITCH RUN, as the other failure routes are
    // not: there a failed subproblem is the switch's trigger, and a row refusal keeps the
    // bound refusal's rule. Routed to elastic at the phase's feasible start, it bypassed the
    // regularized restart (CRESC50: the phase went on, on the exact model, to another resume
    // point, and the solve later certified a local infeasibility of a feasible problem).
    const bool any_h_row_refusal =
        mj.qs.counters.diagnostics.certificate_row_refusals > 0 && !phase_.stop_on_qp_failure;
    reasons.bound_refusal_to_elastic =
        mj.walk_owns_this_qp && mj.qs.status == QpStatus::kNumericalError &&
        (any_h_row_refusal || ((mj.qs.counters.diagnostics.certificate_bound_refusals > 0 ||
                                mj.qs.counters.diagnostics.certificate_row_refusals > 0) &&
                               (linearization_violated || !retryable)));
    // AFTER THE RUNGS, AN INFEASIBLE LINEARIZATION GOES TO THE ELASTIC LADDER,
    // entered as a working-set termination: a walk failure the routing gate (sqp_qp_failure.cpp)
    // would refuse (budget spent, no rung left) at h > feas_tol. Decided ahead of the failure-step
    // trial, because the elastic tier runs before it.
    reasons.rungs_exhausted_to_elastic =
        mj.walk_owns_this_qp && !phase_.stop_on_qp_failure && linearization_violated &&
        (mj.qs.status == QpStatus::kNumericalError || mj.qs.status == QpStatus::kIterationLimit) &&
        !reasons.e2_termination_to_elastic && !reasons.bound_refusal_to_elastic && !rung_left;
    return reasons;
}

// Why the elastic ladder is entered for the answer of this iteration, or that it is not. Only
// reads.
std::optional<SqpElasticEntry> SqpSolverImpl::elastic_entry_reason(const MajorState &mj,
                                                                   const QpAnswerRoute &route) {
    if (!(mj.qs.status == QpStatus::kInfeasible || route.without_proof.e2_termination_to_elastic ||
          route.without_proof.bound_refusal_to_elastic ||
          route.without_proof.rungs_exhausted_to_elastic)) {
        return std::nullopt;
    }
    return mj.fallback_report                             ? SqpElasticEntry::kIpqpFallback
           : mj.qs.status == QpStatus::kInfeasible        ? SqpElasticEntry::kVerifiedInfeasible
           : route.without_proof.bound_refusal_to_elastic ? SqpElasticEntry::kRefusedCertificate
                                                          : SqpElasticEntry::kWorkingSetTermination;
}

} // namespace hven::detail

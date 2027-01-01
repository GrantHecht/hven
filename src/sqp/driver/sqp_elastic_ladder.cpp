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

// The weight of the first rung, from the norm of the multipliers in the evidence
// (`dual_norm_start`), with two caps (run_elastic_ladder, `rho_0_override`).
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
    // Without a positive dual_mu there is no second cap.
    if (std::isfinite(dual_mu) && dual_mu > 0.0) {
        cap = std::min(cap, kElasticRhoDualMuSafety / dual_mu);
    }
    // The lower limit goes over both caps, so that no ladder starts below the weight it starts with
    // when nothing is known.
    const double rho_0 = std::max(kElasticRhoInit, std::min(priced, cap));
    // Not `priced > cap`: where the second cap is below the lower limit, a start that asked for no
    // more than that limit would be reported as capped.
    ceiling_hit = rho_0 < priced;
    return rho_0;
}

// The seed of the first rung after a failure of the interior-point engine: which rows and bounds
// are active at its point of least violation, and which slacks start at 0 because their row is not
// violated there. No point.
static QpSolution elastic_evidence_seed(const ElasticQp &e, const QpProblem &qp,
                                        const IpqpInfeasibilityEvidence &ev,
                                        const SqpOptions &opts) {
    const Index n = e.n_orig;
    const Index me = qp.me();
    const Index mi = qp.mi();
    QpSolution s;
    s.status = QpStatus::kOptimal;
    // x is the centre of the trust region, which is the step 0.
    s.x = Vec::Zero(e.qp.n());
    s.bound_state.assign(static_cast<std::size_t>(e.qp.n()), BoundState::kFree);
    s.ineq_active.assign(static_cast<std::size_t>(mi), false);
    // Without usable evidence of a point: no row and no bound active.
    if (!ev.fired || ev.least_infeasible_x.size() != n) {
        return s;
    }
    const Vec &x = ev.least_infeasible_x;
    // Without the multipliers a side counts as active by its distance alone. For a row that is the
    // residual at x, which is negative for a violated row; with them it is the slack of the
    // interior-point method.
    const bool have_duals = ev.least_infeasible_s.size() == mi &&
                            ev.least_infeasible_lambda_i.size() == mi &&
                            ev.least_infeasible_zl.size() == n &&
                            ev.least_infeasible_zu.size() == n && ev.least_infeasible_mu > 0.0;
    const double kappa = opts.advanced.ipqp.face_ratio_threshold;
    const double mu = std::max(ev.least_infeasible_mu, 0.0);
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
    // The bounds with the trust region in them, as in the box that the failed solve had: its zl and
    // zu belong to them.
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

    // A row that gets a slack because it is violated at p_ref can be met at x: its slack then
    // starts at its lower bound 0.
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
    QpSolution qs_e_prev; ///< the rung before, if has_prev_rung
    bool has_prev_rung = false;
    /// `qs_e` is a step whose answer the rule for inexact answers refuses, taken all the same
    /// (KernelQpAnswer::taken_refused). It is no verified minimizer, so the test at the largest
    /// weight reads neither it nor a rung that follows one.
    bool taken = false;
    bool prev_taken = false; ///< the same of `qs_e_prev`
    /// The climb ended at the multiplier stop, or at the largest weight with
    /// `elastic_weight_gain_exhausted`. The end by a stall does not set it.
    bool exhausted_exit = false;
    double rho = 0.0;       ///< the penalty of the last rung
    double row_limit = 0.0; ///< kernel engine: a row missed by more gets a slack
    Index rungs_climbed = 0;
    Index ladder_minor_total = 0; // reported only, as the next
    Index ladder_fact_total = 0;
};

// One rung on the kernel engine. An answer "infeasible" is taken for a failure of the rung.
// `compare_with_zero` is off because p = 0 can miss the relaxed rows; `leave_points` is off
// because, as measured, looking for a way down in a rung won nothing.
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

// One rung on the interior-point engine.
//
// The status is decided here, by the test that the main subproblem uses too. Not by
// ipqp_result_to_qp_solution, which says kOptimal whatever the engine reports: the ladder ends at
// the first rung that is not optimal, and would take a failed one for solved. Nor is it
// kInfeasible: this engine gives a suspicion of that, no proof.
//
// Its work goes into the QpCounters of the answer, as that of a rung on the active-set engine, and
// so into the totals `qp_minor_iters`, `factorizations` and `symbolic_analyses`. Not into
// `diagnostics.ipqp`: that group speaks of the main subproblems only.
//
// `minor_iters` is the number of interior-point iterations. Against a limit on `qp_minor_iters`
// each counts like one active-set iteration, though it is another kind of work.
static QpSolution solve_elastic_rung_on_tier(IpqpEngine &tier, const ElasticQp &elastic,
                                             const SqpOptions &opts, bool chain_from_carry,
                                             detail::QnLiftBridge *qn,
                                             detail::InnerFailures *failures) {
    // No radius: the trust region is in the box of the elastic QP. The engine replaces the infinite
    // radius by that of its own options, so those have an infinite one too (elastic_ipqp_engine).
    const QpSolveOverrides elastic_overrides;
    // Each rung after the first starts from what the engine has kept of the one before, if it has
    // kept anything; only the gradient has changed. The first starts cold.
    const IpqpSeed *seed = chain_from_carry ? tier.warm_carry() : nullptr;
    // trace: qp.mode silent -- the ladder emits this rung's line itself, naming this kernel
    IpqpResult ires =
        detail::inner_ipqp(detail::InnerPlace::kElasticInterior, failures, tier, qn, [&] {
            return qn != nullptr
                       ? qn->solve(tier, elastic.qp, seed, opts.advanced.ipqp, elastic_overrides)
                       : tier.solve(elastic.qp, seed, opts.advanced.ipqp, elastic_overrides);
        });
    HVEN_SQP_SEAM_SOURCE(ires);
    // An answer with unusable blocks counts as an escape.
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

// The l1 norm of what the point misses the rows of the rung by; 0 if it meets them.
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

// Solves rung after rung at rising weights until one of the ends below is reached. The answer of
// the last one is in `climb`; it can also be that of the rung before.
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
        // No radius in the overrides, as it is in the box of the elastic QP: one given here would
        // limit the slacks too.
        QpSolveOverrides elastic_overrides;
        elastic_overrides.row_accuracy_cap = services.row_accuracy_cap;
        elastic_overrides.row_accuracy_eq_rows = services.row_accuracy_eq_rows;
        if (engine.dump_enabled()) [[unlikely]] {
            engine.set_dump_site(fmt::format("rung{}", climb.rungs_climbed));
        }
        // The subproblem was screened, but the slack columns, the upper bounds of the slacks and
        // the gradient rho * max(1, |residual|) are new, and can overflow where a residual is near
        // the largest double. A rung that is refused here is not solved and ends the ladder as a
        // failed one.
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
            // Before the rule for inexact answers reads the multipliers. An answer of the
            // interior-point engine was tested in solve_elastic_rung_on_tier; its translation is
            // tested here.
            if (tier != nullptr) {
                (void)demote_unusable_optimal_answer(elastic.qp, qs_e);
            } else {
                (void)admit_qp_answer(engine, elastic.qp, qs_e);
            }
        }
        // An inexact answer that the rule refuses is no longer optimal and ends the ladder.
        detail::resolve_qp_inexact(qs_e, scaled_solve_bounds(opts, services.dual_sign_units),
                                   detail::QpInexactSite::kElastic, out);
#ifdef HVEN_TESTING
        if (detail::testing::SqpLadderSeam::corrupt_elastic_rungs > 0 &&
            qs_e.status == QpStatus::kOptimal) {
            --detail::testing::SqpLadderSeam::corrupt_elastic_rungs;
            corrupt_optimal_answer(qs_e);
        }
#endif
        // Again after the rule above: the step and the slacks are read below, and a step of the
        // wrong length would be projected to a zero step without a word.
        demote_unusable_optimal_answer(elastic.qp, qs_e);
        accumulate_qp_counters(out, qs_e.counters);
        climb.ladder_minor_total += qs_e.counters.minor_iters;
        climb.ladder_fact_total += qs_e.counters.factorizations;
        // One line for each rung of the active-set and the interior-point engine, written here
        // only: with a sink they add up to `elastic_activations` + `elastic_escalations`. Those two
        // also count the rungs of the kernel engine, which write none, as QpTraceMode has no value
        // for it.
        if (kernel == nullptr) {
            emit_qp_mode_line(services.trace,
                              tier != nullptr ? QpTraceMode::kIpqp : QpTraceMode::kWalk,
                              trace_outcome_of(qs_e.status), QpTraceModeSite::kElasticRung,
                              qs_e.counters.minor_iters);
        }
        if (qs_e.status != QpStatus::kOptimal) {
            // With `elastic_last_optimal_rung`, and for the kernel engine, the answer of the rung
            // before is handed back if there is one.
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
#ifdef HVEN_TESTING
        if (detail::testing::SqpLadderSeam::off_rows_inloop_rungs > 0) {
            --detail::testing::SqpLadderSeam::off_rows_inloop_rungs;
            ++detail::testing::SqpLadderSeam::off_rows_forced;
            qs_e.x.head(elastic.n_orig) = elastic.p_ref;
            qs_e.x.segment(elastic.n_orig, elastic.ns).setZero();
        }
#endif
        const Vec v = elastic.slack_violations(qs_e.x);
        const double v_max = v.size() > 0 ? v.maxCoeff() : 0.0;
        // What the step violates the relaxed rows by is at most the slacks plus what the rung
        // misses its own rows by.
        const double rung_row_residual = elastic_rung_row_residual_l1(elastic, qs_e.x);
        const double rung_bound = v.size() > 0 ? v.lpNorm<1>() + rung_row_residual : 0.0;
        // The multiplier stop (LeastViolationTest): it is proved that no larger weight lowers the
        // violation by more than its tolerance, so more rungs would give up model value for little.
        // Before the two tests below, which prove nothing.
        const detail::ElasticQp::CallerViolation miss =
            elastic.caller_violation(qs_e.x).value_or(detail::ElasticQp::CallerViolation{
                v_max, v.size() > 0 ? v.lpNorm<1>() : 0.0, rung_row_residual});
        const bool open = !(miss.slack_max + miss.residual_sum <= opts.common.feasibility_tol);
        // The proof speaks of the rows of the QP. Where the model has more
        // (ElasticSeedSource::all_rows) it says nothing about those.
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
            // At the largest weight. Whether it is exhausted: elastic_weight_gain_exhausted. Not
            // decided from a rung that was taken although its answer was refused.
            climb.exhausted_exit =
                !climb.taken && !(climb.has_prev_rung && climb.prev_taken) &&
                elastic_weight_gain_exhausted(climb.has_prev_rung, prev_rung_bound, rung_bound);
            break;
        }
        if (!open) {
            break;
        }
        // This rung gave nearly the same point as the one before, so the next is not expected to
        // give another. The whole vector is compared, as the step can move while the slacks stand
        // still.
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
        // The next rung starts from the working set of this one; the interior-point engine has its
        // own (`warm_carry`). The active-set engine keeps its factorization only if the seed is the
        // working set its last solve ended with (walk_engine.h): with the first seed for every
        // rung, one factorization for each rung was measured (7 for a ladder, against 1). seed.x is
        // the centre of its trust region, so it is set to 0. Kept as it is for the witness start
        // and for the kernel engine: only the gradient changes, so the point meets the rows as
        // before, and the elastic QP has no trust region beside its box.
        seed_elastic = qs_e;
        if (!opts.advanced.elastic_witness_start && kernel == nullptr) {
            seed_elastic.x.setZero();
        }
    }
}

// A step that was taken although its answer was refused is kept only where it closes the rows or
// approaches them.
static void keep_step_if_violation_falls(const ElasticQp &elastic, const SqpOptions &opts,
                                         ElasticClimb &climb) {
    QpSolution &qs_e = climb.qs_e;

    // It must close the rows or miss them by less than p_ref does, beyond rounding
    // (kElasticStallScale). A step that only lowers the model is good for climbing on. As a step of
    // the solve it could keep a problem without a feasible point from the restoration that finds
    // this out.
    if (climb.taken) {
        const Vec v = elastic.slack_violations(qs_e.x);
        const double bound =
            (v.size() > 0 ? v.lpNorm<1>() : 0.0) + elastic_rung_row_residual_l1(elastic, qs_e.x);
        const auto miss = elastic.caller_violation(qs_e.x);
        const double user_bound = miss ? miss->slack_sum + miss->residual_sum : bound;
        if (!(user_bound <= opts.common.feasibility_tol ||
              bound < elastic.violation_l1 * (1.0 - kElasticStallScale))) {
            // A proof by the multiplier stop belongs to the step that is dropped. The step of the
            // rung before, if that one was accepted, is judged by the caller as any other.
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

// Judges the rung that the climb stands on: the slacks, the rows, whether the step can be used. The
// costs of the rungs and the weights in the report are for the caller to fill.
static ElasticLadderReport read_elastic_answer(const ElasticQp &elastic, const QpProblem &qp,
                                               const ElasticSeedSource &seed, bool must_approach,
                                               double window, const SqpOptions &opts,
                                               detail::QnLiftBridge *qn,
                                               const ElasticClimb &climb) {
    const QpSolution &qs_e = climb.qs_e;

    // Usable, and what "closed", "reduced" and "promises f" mean: ElasticLadderReport.
    const Vec s_final =
        qs_e.status == QpStatus::kOptimal ? elastic.slack_violations(qs_e.x) : Vec::Zero(0);
    const double slack_l1 = s_final.size() > 0 ? s_final.lpNorm<1>() : 0.0;
    const Vec p_elastic =
        qs_e.status == QpStatus::kOptimal ? Vec(qs_e.x.head(qp.n())) : Vec::Zero(qp.n());
    // An answer off its rows with s = 0 would read as closed though the step closes nothing. So the
    // bound on the violation includes what the rung misses its own rows by.
    const double rung_residual_l1 =
        qs_e.status == QpStatus::kOptimal ? elastic_rung_row_residual_l1(elastic, qs_e.x) : 0.0;
    double step_violation_bound = slack_l1 + rung_residual_l1;
#ifdef HVEN_TESTING
    if (detail::testing::SqpLadderSeam::report_reads_slacks_only) {
        step_violation_bound = slack_l1;
    }
#endif
    // The status is asked too, since the sum is 0 for a rung that was not solved.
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
    // Where a step must approach the rows and the QP has fewer of them than the model
    // (ElasticSeedSource::all_rows), the fall is read over all rows of the model: a step can lower
    // the violation of the rows it knows and raise that of all. The reverse is possible too: if
    // this step is refused, another step in the region may still approach all rows. A refusal is no
    // proof.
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
    // Without a tolerance: any fall of the model counts.
    const bool promises_f = qs_e.status == QpStatus::kOptimal &&
                            (qn != nullptr ? qn->predicted_decrease(qp, p_elastic)
                                           : predicted_decrease(qp, p_elastic)) > 0.0;
    // Where a step must approach the rows, a fall of f counts only if the rows are met at the
    // iterate, in the solver's units.
    const bool promise_counts =
        !must_approach || *seed.approach_from <= opts.common.feasibility_tol;
    const bool usable = closed || reduced || (promises_f && promise_counts);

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
    // build_elastic_subproblem does not check it: a negative or NaN one would give a wrong box
    // without a word.
    if (!(window >= 0.0)) {
        throw std::invalid_argument(
            fmt::format("run_elastic_ladder: window is {}, expected >= 0 (+inf legal)", window));
    }
    // It is moved into the range of the ladder below, which would turn a NaN into the lower limit.
    if (rho_0_override.has_value() && !(*rho_0_override > 0.0)) {
        throw std::invalid_argument(
            fmt::format("run_elastic_ladder: rho_0_override is {}, expected > 0 (+inf legal, "
                        "clamped to kElasticRhoMax)",
                        *rho_0_override));
    }
    ++out.elastic_activations;

    bool rho0_ceiling_hit = false;
    // A given weight is moved into the range of the ladder, and that is not reported as capped.
    const double rho_0 = rho_0_override.has_value()
                             ? std::min(kElasticRhoMax, std::max(kElasticRhoInit, *rho_0_override))
                             : elastic_initial_rho(seed, opts.qp.dual_regularization,
                                                   opts.advanced.elastic_rho_initial_headroom_rungs,
                                                   rho0_ceiling_hit);
    if (rho0_ceiling_hit) {
        ++out.diagnostics.elastic_rho0_ceiling_hits;
    }
    // A row gets a slack if it misses p_ref by more than a tolerance. The kernel engine holds rows
    // to the tolerance of the QP, and could prove a rung infeasible that has a row without a slack
    // beyond it; so for that engine the smaller of the two tolerances counts. On a scaled solve
    // each row is read in the caller's units.
    const double kernel_limit = kernel == nullptr         ? std::numeric_limits<double>::infinity()
                                : kernel->row_limit > 0.0 ? kernel->row_limit
                                                          : opts.qp.feasibility_tol;
    ElasticQp elastic = build_elastic_subproblem(qp, window, rho_0, opts.common.feasibility_tol,
                                                 row_units, kernel_limit);
    // Without `approach_from` a step need not approach the rows; the multiplier stop then reads
    // this value too.
    const bool must_approach = seed.approach_from.has_value();
    if (!must_approach) {
        elastic.useful_fall = -std::numeric_limits<double>::infinity();
    }
    QpSolution seed_elastic =
        seed.evidence != nullptr
            ? elastic_evidence_seed(elastic, qp, *seed.evidence, opts)
            : elastic_seed(elastic, seed.failed != nullptr ? *seed.failed : QpSolution{});
    // The seed's x need not be 0 here: the trust region is in the box of the elastic QP.
    if (opts.advanced.elastic_witness_start && tier == nullptr) {
        place_elastic_seed_at_witness(elastic, qp, seed_elastic);
    }

    ElasticClimb climb;
    climb.rho = rho_0;
    climb.row_limit = kernel_limit;
    climb_elastic_ladder(engine, qp, elastic, seed_elastic, opts, out, services, climb);
    keep_step_if_violation_falls(elastic, opts, climb);

#ifdef HVEN_TESTING
    // Test hook (ladder_testing.h): an answer that is called optimal and misses its rows.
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
// Test hook (SqpLadderSeam::corrupt_kind): breaks an optimal answer after the engine gave it and
// before the guard reads it.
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
    // As in run_elastic_ladder. The evidence is not checked here.
    if (!(window >= 0.0)) {
        throw std::invalid_argument(fmt::format(
            "certified_feasibility_fallback: window is {}, expected >= 0 (+inf legal)", window));
    }
    // For the report only, whichever way the answer comes.
    row.ipqp_least_infeasible_primal = evidence.least_infeasible_primal;
    row.ipqp_farkas_corroborated = evidence.farkas_corroborated;
    fallback_report.reset();
    verdict = SqpFallbackVerdictTraceEvent{};
    (void)ev;
    (void)seed;
    // Rung B: the active-set engine, from a cold start.
    const auto cold_walk = [&](detail::InnerPlace place) {
        if (engine.dump_enabled()) [[unlikely]] {
            engine.set_dump_site("fallback");
        }
        HVEN_SQP_SEAM_ROUTE(kFallback);
        QpSolution cold = detail::inner_walk(place, failures, engine, qn, qp, [&] {
            return qn != nullptr ? qn->solve(engine, qp, overrides) : engine.solve(qp, overrides);
        });
        HVEN_SQP_SEAM_SOURCE(cold);
        (void)admit_qp_answer(engine, qp, cold);
        detail::resolve_qp_inexact(cold, scaled_solve_bounds(opts, dual_sign_units),
                                   detail::QpInexactSite::kMain, out);
        emit_qp_mode_line(sink, QpTraceMode::kWalk, trace_outcome_of(cold.status),
                          QpTraceModeSite::kFallbackRungB, cold.counters.minor_iters);
        return cold;
    };
    // Without evidence the ladder is left out.
    if (!evidence.fired) {
        return cold_walk(detail::InnerPlace::kFallbackWithoutLadder);
    }

    // Rung A: the elastic ladder, whose QP can have a solution where the subproblem has none.
    const ElasticSeedSource elastic_seed_source{nullptr, &evidence};
    // One for each ladder started here; the second attempt below counts its own.
    ++out.diagnostics.elastic_from_ipqp_escape;
    // The caller's services, but with the row accuracy of this subproblem and without the kernel
    // engine: here the interior-point or the active-set engine solves the rungs.
    ElasticLadderServices rung_services = services;
    rung_services.row_accuracy_cap = overrides.row_accuracy_cap;
    rung_services.row_accuracy_eq_rows = overrides.row_accuracy_eq_rows;
    rung_services.kernel = nullptr;
    ElasticLadderReport report = run_elastic_ladder(engine, qp, elastic_seed_source, window, opts,
                                                    out, std::nullopt, rung_services);
    // Kept over the second attempt, which has a given weight and is never reported as capped.
    const bool entry_ceiling_hit = report.rho0_ceiling_hit;
    // The ladder gave no answer and had started above the lowest weight: one more attempt at the
    // lowest, as the weight was only an estimate.
    // First, whether the solve was asked to stop: the caller then drops the subproblem.
    if (detail::stop_flag_set(engine.stop_flag())) [[unlikely]] {
        return QpSolution{};
    }
    if (report.qp_status != QpStatus::kOptimal && report.rho_0 > kElasticRhoInit) {
        ++out.diagnostics.elastic_floor_retries;
        ++out.diagnostics.elastic_from_ipqp_escape;
        verdict.floor_retry = true;
        const Index first_minor = report.total_minor_iters; // for the report only
        const Index first_fact = report.total_factorizations;
        report = run_elastic_ladder(engine, qp, elastic_seed_source, window, opts, out,
                                    kElasticRhoInit, rung_services);
        report.total_minor_iters += first_minor;
        report.total_factorizations += first_fact;
    }
    report.rho0_ceiling_hit = entry_ceiling_hit || report.rho0_ceiling_hit;
    verdict.entered_rung_a = true;
    verdict.rho_0 = report.rho_0;
    verdict.rho0_ceiling_hit = report.rho0_ceiling_hit;
    verdict.qp_minor_iters = report.qp_minor_iters;
    verdict.qp_factorizations = report.qp_factorizations;
    // No answer from rung A. That of rung B goes back unchanged and without a report.
    if (report.qp_status != QpStatus::kOptimal) {
        ++out.diagnostics.ipqp_fallback_rung_b;
        verdict.verdict = SqpTraceFallbackVerdict::kRungB;
        return cold_walk(detail::InnerPlace::kFallbackAfterLadder);
    }
    QpSolution qs = elastic_project(report.elastic, qp, report.qs_e,
                                    /*carry_multipliers=*/report.prices_verified);
    if (!report.usable) {
        // The answer cannot be taken as a step of the solve. This status is no proof that the
        // subproblem is infeasible: it makes the caller take the report to its elastic branch.
        qs.status = QpStatus::kInfeasible;
        verdict.verdict = SqpTraceFallbackVerdict::kExhausted;
    } else if (report.closed) {
        // All rows are met to the tolerance, so the suspicion counts as disproved.
        ++out.diagnostics.ipqp_suspicion_disproved;
        verdict.verdict = SqpTraceFallbackVerdict::kDisproved;
    } else {
        verdict.verdict = SqpTraceFallbackVerdict::kRelaxed;
    }
    // run_elastic_ladder has added the work of the rungs to `out`, and the caller adds the counters
    // of the answer.
    qs.counters = QpCounters{};
    fallback_report = std::move(report);
    return qs;
}

// Why a failure of the active-set engine enters the elastic ladder although the linearization is
// not proved infeasible, or that it does not. Only reads. `rung_left`: a retry could be offered;
// whether the smaller radius is allowed is not checked yet.
SqpSolverImpl::ElasticReasonsWithoutProof
SqpSolverImpl::elastic_reasons_without_proof(const SolveState &st, const MajorState &mj,
                                             const AssemblyEvalSeam &seam, bool retryable,
                                             bool rung_left) const {
    ElasticReasonsWithoutProof reasons;
    // A numerical failure from a working set that could not be completed. If the linearized
    // constraints have no point in the region, a smaller region does not help, and the elastic QP
    // is asked. Only where the iterate violates rows or bounds: elsewhere usually no row gets a
    // slack, and the elastic QP is the failed QP again.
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
    // An answer was refused because its point violates bounds or rows of the subproblem. One that
    // misses rows goes to the elastic ladder at every violation of the iterate: where the iterate
    // is feasible, a retry with a smaller region was seen to fail in the same way. One that misses
    // bounds goes there where the iterate violates constraints, and elsewhere only if a retry is
    // not allowed for it. In a run of the restoration phase that ends at its first failed
    // subproblem (`stop_on_qp_failure`), a missed row counts as a missed bound: the failure is what
    // makes the phase go on with a regularized Hessian, and the elastic step would pass that by.
    const bool any_h_row_refusal =
        mj.qs.counters.diagnostics.certificate_row_refusals > 0 && !phase_.stop_on_qp_failure;
    reasons.bound_refusal_to_elastic =
        mj.walk_owns_this_qp && mj.qs.status == QpStatus::kNumericalError &&
        (any_h_row_refusal || ((mj.qs.counters.diagnostics.certificate_bound_refusals > 0 ||
                                mj.qs.counters.diagnostics.certificate_row_refusals > 0) &&
                               (linearization_violated || !retryable)));
    // Any other numerical failure, or an iteration limit, of the active-set engine for which no
    // retry is left, where the iterate violates constraints. Not in a run that ends at its first
    // failed subproblem.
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

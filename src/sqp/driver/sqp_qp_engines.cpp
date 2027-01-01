// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// sqp_qp_engines.cpp -- solves a QP. Decided here: which engine gets the subproblem
// (`dispatch_subproblem`) and which one goes on where an engine has no usable answer, as in
// `route_through_ipqp_tier`. Also the options and the start of each engine, its counters, and the
// second try after an iteration limit, which sqp_major.cpp asks for.
// Not here: the choice between active-set kernel and walk (`select_active_set_kernel` in
// sqp/sqp_options.cpp), what follows when no engine has an answer (sqp_major.cpp,
// sqp_qp_failure.cpp), the elastic ladder (sqp_elastic_ladder.cpp). The ladder uses this file, and
// the interior-point path here can call the ladder.

#include "sqp_qp_engines.h"

#include <algorithm>
#include <cassert>
#include <cmath>
#include <cstddef>
#include <cstring>
#include <limits>
#include <optional>
#include <stdexcept>
#include <utility>

#include <fmt/format.h>

#include <hven/detail/solver/result_message.h>
#include <hven/detail/sqp/equality_basis.h>
#include <hven/detail/sqp/equality_basis_testing.h>
#include <hven/detail/sqp/inner_boundary.h>
#include <hven/detail/sqp/kernel_qp_adapter.h>
#include <hven/detail/sqp/ladder_testing.h>
#include <hven/detail/sqp/qp_inexact_acceptance.h>
#include <hven/detail/sqp/qp_row_limit.h>
#include <hven/detail/sqp/sqp_engine_selection.h>
#include <hven/detail/sqp/sqp_solver_impl.h>
#include <hven/detail/warmstart/sqp_warm_state.h>
#include <hven/detail/warmstart/warm_start_access.h>

#include "sqp_elastic_ladder.h"
#include "sqp_evaluation.h"
#include "sqp_record.h"
#include "sqp_solver_internal.h"

namespace hven::detail {

void SqpSolverImpl::dispatch_subproblem(SolveState &st, MajorState &mj, AssemblyEvalSeam &seam,
                                        const detail::SqpWarmState &warm, Index iter,
                                        bool tr_shrink_retry, const QpSolveOverrides &overrides,
                                        bool adaptive_mu_active) {
    mj.row.mu = adaptive_mu_active ? overrides.dual_regularization : opts_.qp.dual_regularization;
    st.record.last_dual_mu = mj.row.mu; // the value that an exported warm start names
    // It is the active-set engine's value, and is not corrected where another engine solves the
    // subproblem.

    // The hot handle is for the first subproblem. Later ones find what the engine itself has kept.
    // Whether it is used is the engine's decision.
    const bool offer_hot = iter == 0 && st.resolved_level == StartLevel::kHot;
    // The start that SqpOptions::crash_basis asks for is made for the first subproblem. It is tried
    // once, whether or not it finds something.
    bool use_crash = false;
    if (st.subproblem.crash_pending && !mj.is_end_check) {
        st.subproblem.crash_pending = false;
        // Added, because the counts of a restoration phase go into the same two fields
        // (fold_phase).
        Index seeded_rows = 0;
        Index seeded_bounds = 0;
        use_crash = !st.subproblem.have_seed &&
                    crash_basis_seed(st.subproblem.qp, opts_.common.feasibility_tol,
                                     st.subproblem.crash_seed, seeded_rows, seeded_bounds);
        st.record.out.counters.diagnostics.crash_seeded_rows += seeded_rows;
        st.record.out.counters.diagnostics.crash_seeded_bounds += seeded_bounds;
    }

    // No `default`: the compiler then names a mode without a case. Such a mode would go to the
    // active-set engine (MajorState::walk_owns_this_qp).
    tag_qp_dump(*engine_, is_restoration_sub_driver_, iter, "main");
    switch (opts_.qp_mode) {
    case QpMode::kWalk:
        break;
    case QpMode::kSsn:
        route_through_ssn_tier(st, mj);
        break;
    case QpMode::kIpqp:
        route_through_ipqp_tier(st, mj, seam, iter, tr_shrink_retry, overrides);
        break;
    }
    // The schedule of set_qp_overrides is for the active-set engine, so this row reports the
    // configured value.
    if (mj.ipqp_chain_owns_the_step) {
        mj.row.mu = opts_.qp.dual_regularization;
    }
    st.subproblem.last_solve_warm_nonempty = false;
    if (mj.is_end_check) {
        mj.row.mu = 0.0; // the kernel engine has solved it (ask_at_end)
    } else if (mj.walk_owns_this_qp) {
        solve_with_walk(st, mj, warm, overrides, offer_hot, use_crash);
    }
    // The rung is spent.
    st.subproblem.pending_rung = RetryRung::kNone;
    if (offer_hot) {
        // What was observed, not what was offered: the engine can refuse the handle, and another
        // engine never sees it. Zero factorizations would not show a reuse, because some problems
        // have nothing to factorize.
        st.record.out.counters.start_level_used =
            mj.qs.counters.diagnostics.k0_reused ? StartLevel::kHot : StartLevel::kWarm;
    }
}

void SqpSolverImpl::solve_with_walk(SolveState &st, MajorState &mj,
                                    const detail::SqpWarmState &warm,
                                    const QpSolveOverrides &overrides, bool offer_hot,
                                    bool use_crash) {
    QpProblem &qp = st.subproblem.qp;
    QpSolution &seed = st.subproblem.seed;
    bool &have_seed = st.subproblem.have_seed;
    QpSolution &crash_seed = st.subproblem.crash_seed;
    QpSolution &qs = mj.qs;
    mj.row_qp_mode = QpTraceMode::kWalk;
    detail::QnLiftBridge *const qn =
        st.subproblem.quasi_newton.bridge ? &*st.subproblem.quasi_newton.bridge : nullptr;
    // For RetryRung::kCold: a cold solve is something new only after a start that names active
    // sides.
    const QpSolution *start = (offer_hot || have_seed) ? &seed : use_crash ? &crash_seed : nullptr;
    st.subproblem.last_solve_warm_nonempty =
        start != nullptr && (std::any_of(start->bound_state.begin(), start->bound_state.end(),
                                         [](BoundState b) { return b != BoundState::kFree; }) ||
                             std::any_of(start->ineq_active.begin(), start->ineq_active.end(),
                                         [](bool b) { return b; }));
    // A phase on the kernel engine always has a start: without a seed, the activity at the iterate
    // within the tolerance of the subproblem's rows, so that a held side hardly moves the start off
    // them. A cold rung after it would make such a start again. The first subproblem from a warm
    // start without activity gets one too, also where no side is found: the equality rows are then
    // held from the start, which the kernel would else add one at a time.
    const bool unhinted = mj.row.trial == 0 && st.resolved_level != StartLevel::kCold;
    if ((is_restoration_sub_driver_ || unhinted) && kernel_alone() && !offer_hot && !have_seed) {
        if (start == nullptr) {
            Index rows = 0;
            Index bounds = 0;
            (void)detail::crash_basis_seed(qp, opts_.qp.feasibility_tol, crash_seed, rows, bounds);
            start = &crash_seed;
        }
        st.subproblem.last_solve_warm_nonempty = !is_restoration_sub_driver_;
    }
    // The kernel engine does not use a hot handle, and the rungs of the active-set engine are not
    // offered for it (next_rung).
    if (kernel_alone()) {
        solve_with_kernel(st, mj, start);
        return;
    }
    // The algebra rung solves with the other linear algebra.
    QpEngine &eng =
        st.subproblem.pending_rung == RetryRung::kAlgebra ? algebra_retry_engine() : *engine_;
    if (&eng != engine_.get()) {
        tag_qp_dump(eng, is_restoration_sub_driver_, mj.row.trial, "rung_algebra");
    }
#ifdef HVEN_TESTING
    mj.walk_engine = &eng;
#endif
    HVEN_SQP_SEAM_ROUTE(kWalk);
    qs = detail::inner_walk(detail::InnerPlace::kWalk, &inner_failures_, eng, qn, qp, [&] {
        return qn != nullptr ? (offer_hot   ? qn->solve(eng, qp, seed, overrides, warm.hot)
                                : have_seed ? qn->solve(eng, qp, seed, overrides)
                                : use_crash ? qn->solve(eng, qp, crash_seed, overrides)
                                            : qn->solve(eng, qp, overrides))
               : offer_hot   ? eng.solve(qp, seed, overrides, warm.hot)
               : have_seed   ? eng.solve(qp, seed, overrides)
               : use_crash   ? eng.solve(qp, crash_seed, overrides)
                             : eng.solve(qp, overrides);
    });
    HVEN_SQP_SEAM_SOURCE(qs);
    // The guard against broken answers (qp_inexact_acceptance.h), before anything reads the answer.
    (void)admit_qp_answer(eng, qp, qs);
    // An inexact answer is accepted or refused before anything reads the status. A refused one is a
    // failed subproblem.
    detail::resolve_qp_inexact(qs, inexact_bounds(), detail::QpInexactSite::kMain,
                               st.record.out.counters);
    emit_qp_mode_line(ipqp_trace_, QpTraceMode::kWalk, trace_outcome_of(qs.status),
                      QpTraceModeSite::kDispatch, qs.counters.minor_iters);
}

bool crash_basis_seed(const QpProblem &qp, double feas_tol, QpSolution &seed, Index &rows,
                      Index &bounds) {
    const Index n = qp.n();
    const Index mi = qp.mi();
    rows = 0;
    bounds = 0;

    seed.x = Vec::Zero(n);
    seed.bound_state.assign(static_cast<std::size_t>(n), BoundState::kFree);
    seed.ineq_active.assign(static_cast<std::size_t>(mi), false);

    for (Index j = 0; j < mi; ++j) {
        if (qp.bi(j) <= feas_tol) { // cI_j(x0) >= -feas_tol
            seed.ineq_active[static_cast<std::size_t>(j)] = true;
            ++rows;
        }
    }
    for (Index i = 0; i < n; ++i) {
        // Where both tests hold, kAtLower: an arbitrary choice (SqpOptions::crash_basis).
        if (qp.lower(i) >= -feas_tol) { // x0(i) - l(i) <= feas_tol
            seed.bound_state[static_cast<std::size_t>(i)] = BoundState::kAtLower;
            ++bounds;
        } else if (qp.upper(i) <= feas_tol) { // u(i) - x0(i) <= feas_tol
            seed.bound_state[static_cast<std::size_t>(i)] = BoundState::kAtUpper;
            ++bounds;
        }
    }
    return rows > 0 || bounds > 0;
}

void SqpSolverImpl::solve_with_kernel(SolveState &st, MajorState &mj, const QpSolution *start) {
    detail::KernelQpAdapter &kernel = main_kernel();
    const detail::QpInexactBounds bounds = main_kernel_bounds();
    detail::QnLiftBridge *const qn =
        st.subproblem.quasi_newton.bridge ? &*st.subproblem.quasi_newton.bridge : nullptr;
    mj.kernel_asked = true;
    const bool search = st.iterate.looks_for_descent();
    kernel_counts_.descents_withheld += search ? 0 : 1;
    detail::KernelQpAnswer a =
        detail::inner_kernel(detail::InnerPlace::kKernel, &inner_failures_, kernel, [&] {
            return solve_and_dump(
                kernel, *engine_,
                {.qp = with_hessian(st.subproblem.qp, qn),
                 .seed = start,
                 .radius = std::min(st.iterate.delta, opts_.qp.trust_region_radius),
                 .stop = qp_stop_,
                 .deadline = st.limits.kernel_deadline,
                 .inexact = &bounds,
                 .nlp_feasibility_tol = opts_.common.feasibility_tol,
                 .give_last_point = true,
                 .leave_points = search,
                 .use_declaration = qn == nullptr || qn->declares_convex_hessian(),
                 .row_limit = mj.asked_feasibility_limit,
                 .cap_prices = true,
                 .low_rank = low_rank_of(qn)});
        });
    count_kernel_call(kernel_counts_, a);
    if (qn != nullptr) {
        a.solution.second_order.diagnostics.formulation = QpFormulation::kQuasiNewtonMixedLift;
    }
    mj.fall_since_left = a.fall_since_left;
    mj.left_end = mj.fall_since_left ? std::move(a.left_end) : std::nullopt;
    mj.infeasible_end = std::move(a.infeasible_end);
    if (!a.usable()) {
        // A failed subproblem. Without a last point (an exception, a call that did not begin) the
        // zero step stands in.
        if (a.last_point) {
            mj.qs = std::move(*a.last_point);
        } else {
            detail::refuse_broken_qp_answer(mj.qs, st.subproblem.qp.n(), st.subproblem.qp.me(),
                                            st.subproblem.qp.mi());
            mj.qs.x = Vec::Zero(st.subproblem.qp.n());
            mj.qs.x_stands_in = true;
        }
        mj.qs.status = a.solution.status; // kIterationLimit or kNumericalError
        kernel_counts_.last_points += mj.qs.x_stands_in ? 0 : 1;
        mj.qs.counters.minor_iters = a.iterations; // the caller adds them to the solve's
        mj.qs.counters.factorizations = a.factorizations;
        mj.kernel_failed = true;
        mj.row.kernel_step = true;
        mj.row.mu = 0.0;
        engine_->invalidate_hot_state();
        return;
    }
    mj.qs = std::move(a.solution);
    mj.row.kernel_step = true;
    mj.row.mu = 0.0; // no regularization; last_dual_mu stays the active-set engine's
    // What the active-set engine has kept is of an earlier subproblem.
    engine_->invalidate_hot_state();
    (void)admit_qp_answer(*engine_, st.subproblem.qp, mj.qs);
    // The adapter has asked the same rule; here it is counted and the answer marked as accepted.
    detail::resolve_qp_inexact(mj.qs, bounds, detail::QpInexactSite::kMain, st.record.out.counters);
}

detail::KernelQpAdapter &SqpSolverImpl::main_kernel() {
    if (kernel_engine_ == nullptr) {
        kernel_engine_ = make_kernel_adapter();
    }
    return *kernel_engine_;
}

// The outcome of a face refinement as it enters the driver, after the guard against broken answers
// (qp_inexact_acceptance.h). The injector of the test seam comes before the guard.
static QpStatus admitted_face(const QpProblem &qp, QpStatus outcome, QpSolution &out) {
    if (outcome == QpStatus::kOptimal || outcome == QpStatus::kInexact) { // out.status == outcome
        HVEN_SQP_SEAM_SOURCE(out);
    }
    return admit_face_answer(qp, outcome, out);
}

// The semismooth-Newton engine is asked first. Where its answer is no usable step, the active-set
// engine solves the same subproblem. The trace line of this call is written before that solve.
void SqpSolverImpl::route_through_ssn_tier(SolveState &st, MajorState &mj) {
    SqpResult &out = st.record.out;
    QpProblem &qp = st.subproblem.qp;
    QpSolution &seed = st.subproblem.seed;
    bool &have_seed = st.subproblem.have_seed;
    double &delta = st.iterate.delta;
    Index &ssn_budget_charge = st.limits.ssn_budget_charge;
    double &ssn_prox_ingested = st.subproblem.ssn_prox_ingested;
    QpSolution &qs = mj.qs;
    bool &walk_owns_this_qp = mj.walk_owns_this_qp;
    walk_owns_this_qp = false;
    // The proximal weight of a warm start is for the first subproblem. It is spent there, used or
    // not.
    const SsnOptions sopts = ssn_options(ssn_prox_ingested);
    ssn_prox_ingested = 0.0;
    QpSolveOverrides ssn_overrides;
    ssn_overrides.trust_region_radius = delta;
    // The regularization keeps the configured values, which are the active-set engine's too: the
    // schedule of set_qp_overrides is off in this mode.
    SsnResult sres;
    detail::QnLiftBridge *const qn =
        st.subproblem.quasi_newton.bridge ? &*st.subproblem.quasi_newton.bridge : nullptr;
    const SsnStart ssn_start = ssn_start_from_qp_seed(have_seed ? &seed : nullptr, qp);
    HVEN_SQP_SEAM_ROUTE(kSsn);
    detail::inner_ssn(
        detail::InnerPlace::kSemismooth, &inner_failures_, ssn_engine(), qn, sres, [&] {
            qn != nullptr ? qn->solve(ssn_engine(), qp, ssn_start, sopts, ssn_overrides, &sres)
                          : ssn_engine().solve(qp, ssn_start, sopts, ssn_overrides, &sres);
        });
    HVEN_SQP_SEAM_SOURCE(sres);
    // The guard against broken answers (qp_inexact_acceptance.h), before anything reads the answer.
    // A broken answer becomes an escape.
    (void)admit_ssn_answer(ssn_engine(), qp.n(), qp.me(), qp.mi(), sres);
    // With `ssn_certify_from_face` the engine's second-order check is still open here. The exact
    // solve on the found face is then made first: if it is accepted, its matrix has passed the
    // inertia test, and that is the evidence. If it is refused, the open check is made and can
    // withdraw the answer. An answer that is no usable step needs neither.
    QpSolution r5_refined;
    bool r5_have = false;
    bool r5_took = false;
    if (sres.certification_deferred) {
        if (ssn_exit_is_a_usable_step(sres, sopts.fb_tol)) {
            const QpSolution r5_face = ssn_result_to_qp_solution(sres, experimental_.qp);
            // An inexact face answer is taken only where the driver's rule accepts it.
            HVEN_SQP_SEAM_ROUTE(kFace);
            // trace: qp.mode silent -- the tier-3 face EQP on a face the SSN
            // already produced, not a kernel the dispatch chooses between.
            const auto refine = [&] {
                return qn != nullptr
                           ? qn->refine_on_face(*engine_, qp, r5_face, ssn_overrides, r5_refined)
                           : engine_->refine_on_face(qp, r5_face, ssn_overrides, r5_refined);
            };
            const QpStatus r5_outcome =
                detail::inner_face(detail::InnerPlace::kFaceForCertificate, &inner_failures_,
                                   *engine_, qn, qp, r5_refined, refine);
            r5_took = detail::face_refinement_taken(admitted_face(qp, r5_outcome, r5_refined),
                                                    r5_refined, inexact_bounds(), out.counters);
            r5_have = true;
            if (r5_took) {
                ssn_engine().discard_deferred_certification();
            } else {
                detail::inner_deferred_certificate(&inner_failures_, ssn_engine(), sres);
            }
        } else {
            ssn_engine().discard_deferred_certification();
        }
    }
    accumulate_ssn_counters(out.counters.diagnostics.ssn, sres.counters);
    // Factorizations of an attempt that is given up count towards the limit on the QP work too.
    ssn_budget_charge += sres.factorizations;
    // The largest proximal weight of the solve, for the exported warm start. Attempts that were
    // given up count too: that the weight had to grow is what the next solve can use. The centre is
    // taken only from a usable answer.
    ssn_prox_sigma_out_ = std::max(ssn_prox_sigma_out_, sres.prox_sigma);
    // A stop: run_major gives the subproblem up. Its factorizations are counted here, because `qs`
    // will not carry them.
    if (detail::stop_flag_set(qp_stop_)) [[unlikely]] {
        if (r5_have) {
            charge_refused_face_refinement(out.counters, r5_refined, ssn_budget_charge);
        }
        charge_ssn_subproblem_cost(out.counters, sres);
        return;
    }
    if (ssn_exit_is_a_usable_step(sres, sopts.fb_tol)) {
        // Only from a usable answer: the point of one that was given up can lie far away. So the
        // centre has a largest weight of its own.
        if (sres.prox_sigma > ssn_prox_center_sigma_out_) {
            ssn_prox_center_sigma_out_ = sres.prox_sigma;
            ssn_prox_center_x_out_ = sres.x;
            bool lift_ok = true;
            ssn_prox_center_lambda_out_ = prox_center_lambda(
                &st.subproblem.eqb.basis, sres.lambda_e, sres.lambda_i, lift_ok, &inner_failures_);
            if (!lift_ok) {
                ++eq_prox_lift_failures_;
            }
        }
        qs = ssn_result_to_qp_solution(sres, experimental_.qp);
        // One exact solve on the found face: the engine's own test bounds complementarity only by
        // its tolerance. If the certificate has asked for it, it is here already.
        QpSolution refined;
        bool took;
        if (r5_have) {
            took = r5_took;
            refined = std::move(r5_refined);
        } else {
            HVEN_SQP_SEAM_ROUTE(kFace);
            // trace: qp.mode silent -- the tier-3 face EQP on the certifying
            // SSN exit's face; excluded by kind (QpModeTraceEvent).
            const auto refine = [&] {
                return qn != nullptr ? qn->refine_on_face(*engine_, qp, qs, ssn_overrides, refined)
                                     : engine_->refine_on_face(qp, qs, ssn_overrides, refined);
            };
            const QpStatus refined_outcome =
                detail::inner_face(detail::InnerPlace::kFaceSemismooth, &inner_failures_, *engine_,
                                   qn, qp, refined, refine);
            took = detail::face_refinement_taken(admitted_face(qp, refined_outcome, refined),
                                                 refined, inexact_bounds(), out.counters);
        }
        const Index refine_facts = refined.counters.factorizations;
        // Into the engine's own counts: they stay with the answer, whichever of the two is kept.
        fold_face_refinement(qs.counters, refined.counters);
        if (took) {
            for (Index j = 0; j < refined.lambda_i.size(); ++j) {
                if (refined.lambda_i(j) < 0.0) {
                    ++out.counters.diagnostics.ssn.ssn_refine_neg_duals;
                }
            }
            refined.counters = qs.counters;
            qs = std::move(refined);
            ++out.counters.diagnostics.ssn.ssn_refinements;
        } else {
            ++out.counters.diagnostics.ssn.ssn_refine_refused;
        }
        out.counters.diagnostics.ssn.ssn_refine_factorizations += refine_facts;
        ssn_budget_charge += refine_facts;
    } else {
        // The active-set engine solves the subproblem from the start it would have had in kWalk. Of
        // `sres` only the reason and the counts are used.
        walk_owns_this_qp = true;
        // A refinement made for the certificate was refused here: an accepted one leaves `sres`,
        // and so its usability, as it was.
        if (r5_have) {
            charge_refused_face_refinement(out.counters, r5_refined, ssn_budget_charge);
        }
        // The engine has counted its own escapes. An answer that only the driver refuses is counted
        // here.
        if (sres.escape_reason == SsnEscape::kNone) {
            ++out.counters.diagnostics.ssn.ssn_escapes;
            ++out.counters.diagnostics.ssn.ssn_escape_gate_refused;
        }
        // `qs` will be the active-set engine's answer, so the factorizations of this attempt are
        // counted here.
        charge_ssn_subproblem_cost(out.counters, sres);
    }
    emit_qp_mode_line(ipqp_trace_, QpTraceMode::kSsn,
                      walk_owns_this_qp ? QpTraceOutcome::kRouted : QpTraceOutcome::kOptimal,
                      QpTraceModeSite::kDispatch, sres.counters.ssn_iters);
}

SsnOptions SqpSolverImpl::ssn_options(double prox_sigma_init) const {
    SsnOptions sopts;
    sopts.fb_tol = ssn_fb_tol_for(opts_.common.optimality_tol, opts_.common.feasibility_tol);
    sopts.prox_sigma_init = prox_sigma_init;
    sopts.defer_certification = opts_.advanced.ssn_certify_from_face;
    sopts.sigma_rule = opts_.advanced.ssn_sigma_rule;
    sopts.infeasibility_rule = opts_.advanced.ssn_infeasibility_rule;
    sopts.farkas_residual_tol = opts_.advanced.ssn_farkas_residual_tol;
    sopts.uncertain_tol = opts_.advanced.ssn_uncertain_tol;
    sopts.lm_sigma_c = opts_.advanced.ssn_levenberg_marquardt_scale;
    sopts.lm_sigma_exponent = opts_.advanced.ssn_levenberg_marquardt_exponent;
    return sopts;
}

double ssn_fb_tol_for(double kkt_tol, double feas_tol) {
    return ssn_fb_tol_from_kkt_tol(std::min(kkt_tol, feas_tol));
}

SsnStart ssn_start_from_qp_seed(const QpSolution *seed, const QpProblem &qp) {
    SsnStart start;
    if (seed == nullptr) {
        return start;
    }
    // A block with an entry that is not finite is left empty, which starts it cold: the seed can be
    // a failed answer, and the engine refuses such a block.
    const auto finite_or_cold = [](const Vec &v) { return v.allFinite() ? v : Vec(); };
    start.lambda_e = finite_or_cold(seed->lambda_e);
    start.lambda_i = finite_or_cold(seed->lambda_i);
    start.activity_hint.ineq = seed->ineq_active;
    start.activity_hint.bounds = seed->bound_state;
    // The sign of a price is read with the side that the seed names active.
    start.z = finite_or_cold(project_seeded_bound_prices(seed->z, seed->bound_state, qp));
    return start;
}

Vec project_seeded_bound_prices(const Vec &z, const std::vector<BoundState> &bound_state,
                                const QpProblem &qp) {
    // A price that a start cannot carry becomes 0: one with the wrong sign for the side that the
    // seed names, or on a side that this QP does not have.
    const Index n = qp.n();
    Vec out = z;
    if (out.size() != n) {
        return out; // the consumer's own size check refuses or cold-starts it
    }
    const bool hinted = static_cast<Index>(bound_state.size()) == n;
    for (Index j = 0; j < n; ++j) {
        const double zj = out(j);
        if (zj == 0.0) {
            continue;
        }
        const bool prices_lower = zj > 0.0;
        bool keep = prices_lower ? qp.has_lower(j) : qp.has_upper(j);
        if (hinted) {
            const BoundState bs = bound_state[static_cast<std::size_t>(j)];
            if ((bs == BoundState::kAtLower && !prices_lower) ||
                (bs == BoundState::kAtUpper && prices_lower)) {
                keep = false;
            }
        }
        if (!keep) {
            out(j) = 0.0;
        }
    }
    return out;
}

SsnEngine &SqpSolverImpl::ssn_engine() {
    if (ssn_engine_ == nullptr) {
        // An engine keeps the thread count it is built with. set_options drops it, and the next use
        // builds a new one.
        ssn_engine_ = std::make_unique<SsnEngine>(engine_qp_options(opts_), opts_.common.threads,
                                                  opts_.linear.dense_policy);
        ssn_engine_->set_stop_flag(qp_stop_);
    }
    return *ssn_engine_;
}

// The options of a solve's engines other than the kernel engine: the caller's, and under
// kLbfgsDamped the Hessian is declared convex.
QpOptions engine_qp_options(const SqpOptions &o) {
    QpOptions q = o.qp;
    if (o.hessian_mode == SqpHessianMode::kLbfgsDamped) {
        q.hessian_known_convex = true;
    }
    return q;
}

bool ssn_exit_is_a_usable_step(const SsnResult &res, double fb_tol) {
    if (res.escape_reason != SsnEscape::kNone || res.status != QpStatus::kOptimal) {
        return false;
    }
    if (res.x.size() == 0 || !res.x.allFinite()) {
        return false;
    }
    return res.tr_violation <= kSsnTrViolationFactor * fb_tol;
}

QpSolution ssn_result_to_qp_solution(const SsnResult &res, const QpExperimental &experimental) {
    QpSolution qs;
    // The store for experimental counters is opened as for every QP solve. This engine writes none
    // of them.
    activate_experimental_counters(qs.counters.diagnostics.experimental, experimental);
    qs.status = QpStatus::kOptimal;
    copy_kernel_answer(res, qs);
    qs.counters.factorizations = res.factorizations;
    qs.counters.symbolic_analyses = res.symbolic_analyses;
    qs.counters.diagnostics.symbolic_analysis_reuses = res.symbolic_analysis_reuses;
    qs.counters.diagnostics.dense_shifted_solve_refusals = res.dense_shifted_solve_refusals;
    qs.second_order = res.second_order;
    return qs;
}

void accumulate_ssn_counters(SsnCounters &total, const SsnCounters &one) {
    total.ssn_iters += one.ssn_iters;
    total.ssn_bulk_flips += one.ssn_bulk_flips;
    total.ssn_backtracks += one.ssn_backtracks;
    total.ssn_prox_updates += one.ssn_prox_updates;
    total.ssn_escapes += one.ssn_escapes;
    total.ssn_refinements += one.ssn_refinements;
    total.ssn_refine_refused += one.ssn_refine_refused;
    // Written only by the driver, so 0 in an engine's answer. They matter where the counts of a
    // restoration phase are added.
    total.ssn_refine_factorizations += one.ssn_refine_factorizations;
    total.ssn_refine_neg_duals += one.ssn_refine_neg_duals;
    // The reasons of the escapes. `ssn_escape_gate_refused` is the driver's own.
    total.ssn_escape_budget += one.ssn_escape_budget;
    total.ssn_escape_singular += one.ssn_escape_singular;
    total.ssn_escape_no_contraction += one.ssn_escape_no_contraction;
    total.ssn_escape_infeasible_suspect += one.ssn_escape_infeasible_suspect;
    total.ssn_escape_indefinite += one.ssn_escape_indefinite;
    total.ssn_escape_gate_refused += one.ssn_escape_gate_refused;
    total.ssn_uncertain_peak = std::max(total.ssn_uncertain_peak, one.ssn_uncertain_peak);
    total.ssn_sign_swept += one.ssn_sign_swept;
    total.ssn_sign_sweep_max = std::max(total.ssn_sign_sweep_max, one.ssn_sign_sweep_max);
}

void charge_refused_face_refinement(SqpCounters &total, const QpSolution &refined,
                                    Index &ssn_budget_charge) {
    fold_face_refinement(total, refined.counters);
    total.diagnostics.ssn.ssn_refine_factorizations += refined.counters.factorizations;
    ++total.diagnostics.ssn.ssn_refine_refused;
    ssn_budget_charge += refined.counters.factorizations;
}

void charge_ssn_subproblem_cost(SqpCounters &total, const SsnResult &res) {
    total.factorizations += res.factorizations;
    total.symbolic_analyses += res.symbolic_analyses;
    total.diagnostics.dense_platform_retakes += res.dense_platform_retakes;
    total.diagnostics.dense_flagged_factorizations += res.dense_flagged_factorizations;
    total.dense_factorizations += res.dense_factorizations;
    total.diagnostics.dense_singular_refactors += res.dense_singular_refactors;
    total.diagnostics.dense_shifted_solve_refusals += res.dense_shifted_solve_refusals;
    total.dense_solve_residual_refusals += res.dense_solve_residual_refusals;
}

// The multipliers of the equality rows, lifted to all rows if the split leaves some out, and then
// those of the inequality rows. `lift_ok` is false if the error estimate of the lift failed its
// test: the multipliers of the rows left out are then 0.
Vec prox_center_lambda(const detail::EqualityBasis *basis, const Vec &lambda_e, const Vec &lambda_i,
                       bool &lift_ok, detail::InnerFailures *failures) {
    const bool lift = basis != nullptr && basis->reduces() &&
                      lambda_e.size() == static_cast<Index>(basis->retained().size());
    Vec le = lambda_e;
    lift_ok = true;
    if (lift) {
        double bound = 0.0;
        lift_ok = detail::inner_lift(detail::InnerPlace::kLiftProxCenter, failures, *basis,
                                     lambda_e, le, &bound);
#ifdef HVEN_TESTING
        const double seam_tol = detail::testing::EqualityBasisSeam::prox_lift_forward_tol;
        if (lift_ok && seam_tol > 0.0 && !(bound <= seam_tol * lambda_e.norm())) {
            lift_ok = false;
            le = Vec::Zero(basis->me());
            for (std::size_t k = 0; k < basis->retained().size(); ++k) {
                le(basis->retained()[k]) = lambda_e(static_cast<Index>(k));
            }
        }
#endif
    }
    Vec out(le.size() + lambda_i.size());
    out << le, lambda_i;
    return out;
}

// The interior-point engine is asked first. An answer that can be used (ipqp_exit_is_a_usable_step)
// goes to a refinement on its face; where that is refused, or where the engine ended on a wrong
// inertia, the semismooth-Newton engine starts from it. Other answers go to the certified fallback.
// That one solves inside this function, and `walk_owns_this_qp` stays false. The trace lines of a
// fallback or of a second engine are written before the line of the route.
void SqpSolverImpl::route_through_ipqp_tier(SolveState &st, MajorState &mj, AssemblyEvalSeam &seam,
                                            Index iter, bool tr_shrink_retry,
                                            const QpSolveOverrides &overrides) {
    SqpResult &out = st.record.out;
    QpProblem &qp = st.subproblem.qp;
    NlpEval &ev = st.iterate.ev;
    QpSolution &seed = st.subproblem.seed;
    bool &have_seed = st.subproblem.have_seed;
    double &delta = st.iterate.delta;
    Index &ssn_budget_charge = st.limits.ssn_budget_charge;
    Index &ipqp_budget_charge = st.limits.ipqp_budget_charge;
    double &ssn_prox_ingested = st.subproblem.ssn_prox_ingested;
    IpqpEscapeLadder &ipqp_ladder = st.subproblem.ipqp_ladder;
    std::optional<StructureEpoch> &ipqp_analysis_epoch = st.subproblem.ipqp_analysis_epoch;
    QpSolution &qs = mj.qs;
    std::optional<ElasticLadderReport> &fallback_report = mj.fallback_report;
    bool &walk_owns_this_qp = mj.walk_owns_this_qp;
    bool &ipqp_chain_owns_the_step = mj.ipqp_chain_owns_the_step;
    walk_owns_this_qp = false;
    QpSolveOverrides ipqp_overrides;
    ipqp_overrides.trust_region_radius = delta;
    // The regularization of `overrides` is left out: this engine does not read it, it has its own.

    // First, before the test of the bounds: an engine that is retired is not asked, so nothing is
    // counted as declined.
    if (ipqp_ladder.retired()) {
        walk_owns_this_qp = true;
        return;
    }

    // The engine does not take a variable whose box has no width. To decline is not to escape: it
    // does not count towards the retirement, and the active-set engine has its usual start.
    const IpqpBox ipqp_box = make_ipqp_box(qp, ipqp_effective_tr_radius(opts_.qp, ipqp_overrides));
    if (!make_ipqp_bounds(ipqp_box).in_domain()) {
        ++out.counters.diagnostics.ipqp.ipqp_declined_pinned;
        ++out.counters.diagnostics.ipqp.ipqp_to_walk;
        walk_owns_this_qp = true;
        return;
    }

    // The symbolic analysis of an earlier iteration is used again only while the structure is the
    // same. The engine knows whether it has one.
    const bool structure_epoch_moved =
        !ipqp_analysis_epoch.has_value() || *ipqp_analysis_epoch != seam.epoch();
    const IpqpOptions iopts = ipqp_options(structure_epoch_moved);
    // The staged start is used once: that of an interior-point warm start, or the one made below
    // from a fallback's answer. Otherwise the engine's own last state. A start whose sizes do not
    // fit is dropped.
    const IpqpSeed *ipqp_seed = nullptr;
    IpqpSeed ipqp_carry_across_majors;
    if (ipqp_staged_seed_.has_value()) {
        ipqp_seed = &*ipqp_staged_seed_;
    } else if (const IpqpSeed *carry = ipqp_engine().warm_carry(); carry != nullptr) {
        // For a retry at the same iterate all of the state carries. For a new subproblem x, s and
        // zeta are 0: they belong to the step space of an earlier one.
        ipqp_seed = carry;
        if (!tr_shrink_retry) {
            ipqp_carry_across_majors = *carry;
            ipqp_carry_across_majors.x.setZero();
            ipqp_carry_across_majors.s.setZero();
            ipqp_carry_across_majors.zeta.setZero();
            ipqp_seed = &ipqp_carry_across_majors;
        }
    }
    detail::QnLiftBridge *const qn =
        st.subproblem.quasi_newton.bridge ? &*st.subproblem.quasi_newton.bridge : nullptr;
    // With a quasi-Newton lift the engine's state has the sizes of an earlier lift; the bridge
    // lifts it again.
    if (ipqp_seed != nullptr &&
        (qn != nullptr ? !qn->ipqp_seed_usable(*ipqp_seed, qp)
                       : (ipqp_seed->x.size() != qp.n() || ipqp_seed->lambda_e.size() != qp.me() ||
                          ipqp_seed->lambda_i.size() != qp.mi()))) {
        ipqp_seed = nullptr;
    }
    ipqp_engine().set_trace_major(iter + 1);
    HVEN_SQP_SEAM_ROUTE(kIpqp);
    IpqpResult ires =
        detail::inner_ipqp(detail::InnerPlace::kInterior, &inner_failures_, ipqp_engine(), qn, [&] {
            return qn != nullptr ? qn->solve(ipqp_engine(), qp, ipqp_seed, iopts, ipqp_overrides)
                                 : ipqp_engine().solve(qp, ipqp_seed, iopts, ipqp_overrides);
        });
    HVEN_SQP_SEAM_SOURCE(ires);
    // The guard against broken answers (qp_inexact_acceptance.h), before anything reads the answer.
    (void)admit_ipqp_answer(ipqp_engine(), qp.n(), qp.me(), qp.mi(), ires);
    ipqp_staged_seed_.reset();
    ipqp_analysis_epoch = seam.epoch();
    accumulate_ipqp_counters(out.counters.diagnostics.ipqp, ires.counters);
    // As for the semismooth-Newton engine: the factorizations of an attempt that is given up count
    // too.
    ipqp_budget_charge += ires.counters.ipqp_factorizations;
    // A stop: run_major gives the subproblem up, and no fallback runs.
    if (detail::stop_flag_set(qp_stop_)) [[unlikely]] {
        charge_ipqp_subproblem_cost(out.counters, ires);
        return;
    }
    const bool usable = ipqp_exit_is_a_usable_step(ires, opts_.qp, iopts);
    // Without an escape the point is converged and finite. Anything else is a fault in the engine.
    if (!usable && ires.escape_reason == IpqpEscape::kNone && !ires.declined_pinned) {
        throw std::logic_error(fmt::format(
            "SqpSolver: the IPQP tier returned IpqpEscape::kNone with a point the routing "
            "chain cannot use (x size {}, all-finite {}) at major {} -- kNone means a "
            "converged FINITE point, and every non-finite iterate, residual or step "
            "escapes kNumerical inside the tier (spec 2.2, plan section 7 note h). This is "
            "an engine invariant violation, not a routing outcome",
            ires.x.size(), ires.x.size() > 0 && ires.x.allFinite(), iter + 1));
    }
    // For the retirement a usable answer is a success, also where the engine reports a budget
    // escape.
    const IpqpLadderOutcome ladder_outcome = ires.declined_pinned ? IpqpLadderOutcome::kDeclined
                                             : usable             ? IpqpLadderOutcome::kSuccess
                                                                  : IpqpLadderOutcome::kEscape;
    if (!tr_shrink_retry && ipqp_ladder.record(ladder_outcome, iter + 1)) {
        out.counters.diagnostics.ipqp.ipqp_tier_retired_after = ipqp_ladder.retired_after();
    }
    // So that the state behind an answer that cannot be used does not start the next solve.
    if (ladder_outcome == IpqpLadderOutcome::kEscape) {
        ipqp_engine().reset_warm_carry();
    }

    // For the trace; filled after an escape too.
    Index ipqp_trace_face_rows = 0;
    Index ipqp_trace_face_bounds = 0;
    if (ipqp_trace_ != nullptr) {
        for (bool active : ires.ineq_active) {
            ipqp_trace_face_rows += active ? 1 : 0;
        }
        for (BoundState bs : ires.bound_state) {
            ipqp_trace_face_bounds += (bs != BoundState::kFree) ? 1 : 0;
        }
    }
    const auto emit_ipqp_route_and_mode = [&](IpqpTraceRouteTarget to, QpTraceOutcome outcome) {
        if (ipqp_trace_ == nullptr) {
            return;
        }
        IpqpRouteTraceEvent rev;
        rev.to = to;
        rev.uncertain = ires.counters.ipqp_face_uncertain;
        rev.face_rows = ipqp_trace_face_rows;
        rev.face_bounds = ipqp_trace_face_bounds;
        emit_trace_route(rev);
        emit_qp_mode_line(ipqp_trace_, QpTraceMode::kIpqp, outcome, QpTraceModeSite::kDispatch,
                          ires.counters.ipqp_iters);
    };

    // A stop before or during this solve gives the subproblem up: no route is written, and the
    // active-set engine is not asked.
    const auto route_to_warm_grade = [&]() {
        if (detail::stop_flag_set(qp_stop_)) [[unlikely]] {
            return;
        }
        walk_owns_this_qp =
            route_through_ssn_warm_grade(qp, ires, delta, ssn_prox_ingested, ssn_budget_charge,
                                         out.counters, qs, &st.subproblem.eqb.basis, qn);
        if (detail::stop_flag_set(qp_stop_)) [[unlikely]] {
            walk_owns_this_qp = false;
            return;
        }
        ipqp_chain_owns_the_step = !walk_owns_this_qp;
        mj.row_qp_mode = QpTraceMode::kSsn;
        emit_ipqp_route_and_mode(IpqpTraceRouteTarget::kSsn, QpTraceOutcome::kRouted);
    };

    if (usable) {
        // An accepted refinement has passed an inertia test of its own, so an answer without a
        // certificate can go there too.
        QpSolution face = ipqp_result_to_qp_solution(ires, experimental_.qp);
        ++out.counters.diagnostics.ipqp.ipqp_to_refine;
        QpSolution refined;
        HVEN_SQP_SEAM_ROUTE(kFace);
        // trace: qp.mode silent -- the tier-3 face EQP on the IPQP tier's own
        // face; excluded by kind, and it reports no minor count for `iters`.
        const auto refine = [&] {
            return qn != nullptr ? qn->refine_on_face(*engine_, qp, face, ipqp_overrides, refined)
                                 : engine_->refine_on_face(qp, face, ipqp_overrides, refined);
        };
        const QpStatus refined_outcome = detail::inner_face(
            detail::InnerPlace::kFaceInterior, &inner_failures_, *engine_, qn, qp, refined, refine);
        const bool took = detail::face_refinement_taken(admitted_face(qp, refined_outcome, refined),
                                                        refined, inexact_bounds(), out.counters);
        const Index refine_facts = refined.counters.factorizations;
        if (took) {
            ++out.counters.diagnostics.ipqp.ipqp_refine_accepted;
            ipqp_chain_owns_the_step = true;
            fold_face_refinement(face.counters, refined.counters);
            refined.counters = face.counters;
            qs = std::move(refined);
            ipqp_budget_charge += refine_facts;
            emit_ipqp_route_and_mode(IpqpTraceRouteTarget::kRefine, QpTraceOutcome::kOptimal);
        } else {
            ++out.counters.diagnostics.ipqp.ipqp_refine_refused;
            // Neither answer is in `qs`, so the work of both is counted here.
            fold_face_refinement(out.counters, refined.counters);
            ipqp_budget_charge += refine_facts;
            charge_ipqp_subproblem_cost(out.counters, ires);
            route_to_warm_grade();
        }
    } else if (ires.escape_reason == IpqpEscape::kIndefinite) {
        // An inertia was read, and it was wrong. The semismooth-Newton engine starts from this
        // point: it can change many activities in one iteration.
        charge_ipqp_subproblem_cost(out.counters, ires);
        route_to_warm_grade();
    } else {
        // Any other escape: the active-set engine, or the elastic ladder if the engine has evidence
        // of infeasibility. The iterate is not used. The caller's overrides are, with the schedule
        // of the regularization.
        ++out.counters.diagnostics.ipqp.ipqp_to_walk;
        charge_ipqp_subproblem_cost(out.counters, ires);
        SqpFallbackVerdictTraceEvent fallback_verdict;
        const detail::CallerRowUnits row_units = detail::caller_row_units(
            st.solve_scaling,
            st.subproblem.eqb.basis.reduces() ? &st.subproblem.eqb.basis.retained() : nullptr);
        qs = certified_feasibility_fallback(*engine_, qp, ev, have_seed ? &seed : nullptr,
                                            ires.infeasibility_evidence, overrides, opts_,
                                            std::min(delta, opts_.qp.trust_region_radius),
                                            out.counters, mj.row, fallback_report, fallback_verdict,
                                            {.trace = ipqp_trace_,
                                             .tier = elastic_rung_tier(),
                                             .qn = qn,
                                             .dual_sign_units = dual_sign_units(),
                                             .failures = &inner_failures_,
                                             .stop = elastic_stop(),
                                             .row_units = &row_units});
        mj.fallback_main_status = ires.status;
        emit_trace_fallback_verdict(fallback_verdict);
        // A ladder that ended without violation has solved this subproblem, to the tolerance, and
        // its multipliers can start the next solve of the interior-point engine. A relaxed or
        // exhausted one has solved another problem.
        if (opts_.advanced.ipqp_reseed_after_disproval &&
            fallback_verdict.verdict == SqpTraceFallbackVerdict::kDisproved) {
            ipqp_staged_seed_ = detail::build_ipqp_disproval_seed(qs, qp);
        }
        emit_ipqp_route_and_mode(IpqpTraceRouteTarget::kWalk, QpTraceOutcome::kEscaped);
    }
}

IpqpOptions SqpSolverImpl::ipqp_options(bool structure_epoch_moved) const {
    IpqpOptions iopts = opts_.advanced.ipqp;
    // Only ever switched off here, never on.
    iopts.hoist_symbolic_analysis = iopts.hoist_symbolic_analysis && !structure_epoch_moved;
    return iopts;
}

IpqpEngine &SqpSolverImpl::ipqp_engine() {
    if (ipqp_engine_ == nullptr) {
        // The thread count is fixed here; see ssn_engine().
        ipqp_engine_ = std::make_unique<IpqpEngine>(engine_qp_options(opts_), opts_.common.threads,
                                                    opts_.linear.dense_policy);
        // attach_trace may have been called before this engine existed.
        ipqp_engine_->attach_trace(ipqp_trace_);
        ipqp_engine_->set_stop_flag(qp_stop_);
    }
    return *ipqp_engine_;
}

void accumulate_ipqp_counters(IpqpCounters &total, const IpqpCounters &one) {
    total.ipqp_iters += one.ipqp_iters;
    total.ipqp_factorizations += one.ipqp_factorizations;
    total.ipqp_symbolic_analyses += one.ipqp_symbolic_analyses;
    total.ipqp_solves += one.ipqp_solves;
    total.ipqp_pattern_verifies += one.ipqp_pattern_verifies;
    // `ipqp_rho_demanded_last` is the last value, not a sum.
    total.ipqp_rho_demanded_max = std::max(total.ipqp_rho_demanded_max, one.ipqp_rho_demanded_max);
    total.ipqp_rho_demanded_last = one.ipqp_rho_demanded_last;
    total.ipqp_inertia_retries += one.ipqp_inertia_retries;
    total.ipqp_iters_at_elevated_rho += one.ipqp_iters_at_elevated_rho;
    total.ipqp_ladder_reclimbs += one.ipqp_ladder_reclimbs;
    total.ipqp_iters_ladder_armed_no_advance += one.ipqp_iters_ladder_armed_no_advance;
    total.ipqp_pivot_reroute_primal += one.ipqp_pivot_reroute_primal;
    total.ipqp_pivot_reroute_dual_fallback += one.ipqp_pivot_reroute_dual_fallback;
    // A status: the last one, not a sum.
    total.ipqp_final_inertia_read = one.ipqp_final_inertia_read;
    total.ipqp_reg_decreases += one.ipqp_reg_decreases;
    total.ipqp_reg_increases += one.ipqp_reg_increases;
    total.ipqp_prox_center_updates += one.ipqp_prox_center_updates;
    total.ipqp_restart_repairs += one.ipqp_restart_repairs;
    total.ipqp_restart_shift_max =
        std::max(total.ipqp_restart_shift_max, one.ipqp_restart_shift_max);
    total.ipqp_mu_adopted += one.ipqp_mu_adopted;
    total.ipqp_warm_restart_abandoned += one.ipqp_warm_restart_abandoned;
    total.ipqp_declined_pinned += one.ipqp_declined_pinned;
    // The iteration of the retirement, 0 for never: the larger one, not a sum.
    total.ipqp_tier_retired_after =
        std::max(total.ipqp_tier_retired_after, one.ipqp_tier_retired_after);
    total.ipqp_face_uncertain += one.ipqp_face_uncertain;
    total.ipqp_refine_accepted += one.ipqp_refine_accepted;
    total.ipqp_refine_refused += one.ipqp_refine_refused;
    total.ipqp_to_refine += one.ipqp_to_refine;
    total.ipqp_to_ssn += one.ipqp_to_ssn;
    total.ipqp_to_walk += one.ipqp_to_walk;
    total.ipqp_escapes += one.ipqp_escapes;
    // The reasons of the escapes; they add up to `ipqp_escapes`, which is not checked here.
    total.ipqp_escape_budget += one.ipqp_escape_budget;
    total.ipqp_escape_stall += one.ipqp_escape_stall;
    total.ipqp_escape_indefinite += one.ipqp_escape_indefinite;
    total.ipqp_escape_numerical += one.ipqp_escape_numerical;
    total.ipqp_escape_infeasible_suspect += one.ipqp_escape_infeasible_suspect;
    total.ipqp_alpha_p_min = std::min(total.ipqp_alpha_p_min, one.ipqp_alpha_p_min);
    total.ipqp_alpha_d_min = std::min(total.ipqp_alpha_d_min, one.ipqp_alpha_d_min);
    total.ipqp_read_kept_tight_sides += one.ipqp_read_kept_tight_sides;
    total.ipqp_read_barrier_noise_sides += one.ipqp_read_barrier_noise_sides;
    total.ipqp_mu0_derived += one.ipqp_mu0_derived;
    total.ipqp_mu0_fallbacks += one.ipqp_mu0_fallbacks;
    total.ipqp_mu_floor_binds += one.ipqp_mu_floor_binds;
    total.ipqp_ladder_zero_trial_skips += one.ipqp_ladder_zero_trial_skips;
}

// For an answer that is given up. The counts of one that is used travel in it
// (ipqp_result_to_qp_solution).
void charge_ipqp_subproblem_cost(SqpCounters &total, const IpqpResult &res) {
    total.factorizations += res.counters.ipqp_factorizations;
    total.symbolic_analyses += res.counters.ipqp_symbolic_analyses;
    total.diagnostics.dense_platform_retakes += res.dense_platform_retakes;
    total.diagnostics.dense_flagged_factorizations += res.dense_flagged_factorizations;
    total.dense_factorizations += res.dense_factorizations;
    total.diagnostics.dense_singular_refactors += res.dense_singular_refactors;
    total.dense_solve_residual_refusals += res.dense_solve_residual_refusals;
}

// The trust region is not tested, because no iterate leaves the engine's box. `status` is not read:
// an answer whose certificate was withdrawn reports kNumericalError without an escape and can be
// used.
bool ipqp_exit_is_a_usable_step(const IpqpResult &res, const QpOptions &opts,
                                const IpqpOptions &iopts) {
    // Refused by the guard (admit_ipqp_answer): no step, whatever the reason of the escape.
    if (res.declined_pinned || res.answer_refused) {
        return false;
    }
    // One kind of escape leaves a converged iterate as well: the budget refused the last reading of
    // the inertia (3). The residuals are tested as well.
    const bool budget_refused_the_final_read =
        res.escape_reason == IpqpEscape::kBudget && res.counters.ipqp_final_inertia_read == 3 &&
        res.certificate_downgraded && ipqp_residuals_meet_target(res.residuals, opts, iopts);
    if (res.escape_reason != IpqpEscape::kNone && !budget_refused_the_final_read) {
        return false;
    }
    if (res.x.size() == 0 || !res.x.allFinite()) {
        return false;
    }
    return res.lambda_e.allFinite() && res.lambda_i.allFinite() && res.z.allFinite();
}

bool SqpSolverImpl::route_through_ssn_warm_grade(const QpProblem &qp, const IpqpResult &ires,
                                                 double delta, double &ssn_prox_ingested,
                                                 Index &ssn_budget_charge, SqpCounters &counters,
                                                 QpSolution &qs,
                                                 const detail::EqualityBasis *eq_basis,
                                                 detail::QnLiftBridge *qn) {
    // As in route_through_ssn_tier: spent on the first solve of this engine.
    SsnOptions sopts = ssn_options(ssn_prox_ingested);
    ssn_prox_ingested = 0.0;
    // Off here: an open check has to be made or dropped by the caller, and this path does neither.
    sopts.defer_certification = false;
    QpSolveOverrides ssn_overrides;
    ssn_overrides.trust_region_radius = delta;
    const QpSolution grade = ipqp_result_to_qp_solution(ires, experimental_.qp);
    SsnStart start = ssn_start_from_qp_seed(&grade, qp);
    // The interior-point engine gives a price only on a side that `qp` has, with the sign of that
    // side, so the start must hold the same prices. A change would hide a fault in that engine. A
    // block that is not finite is left empty.
    assert(((start.z.size() == 0 && !grade.z.allFinite()) ||
            (start.z.size() == grade.z.size() && (start.z.array() == grade.z.array()).all())) &&
           "the SSN start projection fired on an IPQP export");
    // The point goes along, because it belongs to this subproblem. The centre of the region must
    // then be given too: without one the engine would centre it at the start. A point that is not
    // finite is left out, as the engine would refuse it.
    start.x = ires.x.allFinite() ? ires.x : Vec();
    start.box_center = ires.box.centre;
    SsnResult sres;
    HVEN_SQP_SEAM_ROUTE(kSsn);
    detail::inner_ssn(
        detail::InnerPlace::kSemismoothWarmGrade, &inner_failures_, ssn_engine(), qn, sres, [&] {
            qn != nullptr ? qn->solve(ssn_engine(), qp, start, sopts, ssn_overrides, &sres)
                          : ssn_engine().solve(qp, start, sopts, ssn_overrides, &sres);
        });
    HVEN_SQP_SEAM_SOURCE(sres);
    (void)admit_ssn_answer(ssn_engine(), qp.n(), qp.me(), qp.mi(),
                           sres); // the guard against broken answers
    accumulate_ssn_counters(counters.diagnostics.ssn, sres.counters);
    ssn_budget_charge += sres.factorizations;
    // As in route_through_ssn_tier: the largest weight of all attempts, the centre only from a
    // usable answer.
    ssn_prox_sigma_out_ = std::max(ssn_prox_sigma_out_, sres.prox_sigma);
    // A stop gives the subproblem up: the work is counted, but no route and no trace line.
    if (detail::stop_flag_set(qp_stop_)) [[unlikely]] {
        charge_ssn_subproblem_cost(counters, sres);
        return false;
    }
    ++counters.diagnostics.ipqp.ipqp_to_ssn;
    const bool grade_is_usable = ssn_exit_is_a_usable_step(sres, sopts.fb_tol);
    // The trace has a site of its own for this solve. The line of the interior-point engine says
    // that it was handed on.
    emit_qp_mode_line(ipqp_trace_, QpTraceMode::kSsn,
                      grade_is_usable ? QpTraceOutcome::kOptimal : QpTraceOutcome::kRouted,
                      QpTraceModeSite::kSsnWarmGrade, sres.counters.ssn_iters);
    if (!grade_is_usable) {
        // An escape of this engine, as in route_through_ssn_tier. `ipqp_to_ssn` only says where the
        // subproblem was sent.
        if (sres.escape_reason == SsnEscape::kNone) {
            ++counters.diagnostics.ssn.ssn_escapes;
            ++counters.diagnostics.ssn.ssn_escape_gate_refused;
        }
        charge_ssn_subproblem_cost(counters, sres);
        return true;
    }
    if (sres.prox_sigma > ssn_prox_center_sigma_out_) {
        ssn_prox_center_sigma_out_ = sres.prox_sigma;
        ssn_prox_center_x_out_ = sres.x;
        bool lift_ok = true;
        ssn_prox_center_lambda_out_ =
            prox_center_lambda(eq_basis, sres.lambda_e, sres.lambda_i, lift_ok, &inner_failures_);
        if (!lift_ok) {
            ++eq_prox_lift_failures_;
        }
    }
    qs = ssn_result_to_qp_solution(sres, experimental_.qp);
    // Refined as in route_through_ssn_tier, and counted in the same fields.
    QpSolution refined;
    HVEN_SQP_SEAM_ROUTE(kFace);
    // trace: qp.mode silent -- the tier-3 face EQP on the warm grade's face; excluded
    // by kind (QpModeTraceEvent), on the same terms as the kSsn arm's own.
    const auto refine = [&] {
        return qn != nullptr ? qn->refine_on_face(*engine_, qp, qs, ssn_overrides, refined)
                             : engine_->refine_on_face(qp, qs, ssn_overrides, refined);
    };
    const QpStatus refined_outcome = detail::inner_face(
        detail::InnerPlace::kFaceWarmGrade, &inner_failures_, *engine_, qn, qp, refined, refine);
    const bool took = detail::face_refinement_taken(admitted_face(qp, refined_outcome, refined),
                                                    refined, inexact_bounds(), counters);
    const Index refine_facts = refined.counters.factorizations;
    fold_face_refinement(qs.counters, refined.counters);
    if (took) {
        for (Index j = 0; j < refined.lambda_i.size(); ++j) {
            if (refined.lambda_i(j) < 0.0) {
                ++counters.diagnostics.ssn.ssn_refine_neg_duals;
            }
        }
        refined.counters = qs.counters;
        qs = std::move(refined);
        ++counters.diagnostics.ssn.ssn_refinements;
    } else {
        ++counters.diagnostics.ssn.ssn_refine_refused;
    }
    counters.diagnostics.ssn.ssn_refine_factorizations += refine_facts;
    ssn_budget_charge += refine_facts;
    return false;
}

// `status` is kOptimal whatever the engine reports, so it is no judgement of the answer
// (ipqp_exit_is_a_usable_step is).
QpSolution ipqp_result_to_qp_solution(const IpqpResult &res, const QpExperimental &experimental) {
    QpSolution qs;
    // As in ssn_result_to_qp_solution.
    activate_experimental_counters(qs.counters.diagnostics.experimental, experimental);
    qs.status = QpStatus::kOptimal;
    copy_kernel_answer(res, qs);
    qs.counters.factorizations = res.counters.ipqp_factorizations;
    qs.counters.symbolic_analyses = res.counters.ipqp_symbolic_analyses;
    qs.second_order = res.second_order;
    return qs;
}

IpqpEngine *SqpSolverImpl::elastic_rung_tier() {
    switch (opts_.advanced.elastic_rung_engine) {
    case SqpElasticRungEngine::kWalk:
        return nullptr;
    case SqpElasticRungEngine::kTier:
        return &elastic_ipqp_engine();
    }
    // validate() refuses any other value, so this is not reached.
    throw std::invalid_argument(
        "SqpSolver: elastic_rung_engine is not an ElasticRungEngine enumerator at the elastic "
        "rung's "
        "dispatch -- SqpOptions validation should have refused it at construction");
}

IpqpEngine &SqpSolverImpl::elastic_ipqp_engine() {
    if (elastic_ipqp_engine_ == nullptr) {
        // No region here: the ladder has folded the radius into the elastic box already. A second
        // one would limit the slacks too and could cut off the point that makes the elastic QP
        // feasible.
        QpOptions elastic_qp = engine_qp_options(opts_);
        elastic_qp.trust_region_radius = std::numeric_limits<double>::infinity();
        elastic_ipqp_engine_ = std::make_unique<IpqpEngine>(elastic_qp, opts_.common.threads,
                                                            opts_.linear.dense_policy);
        elastic_ipqp_engine_->set_stop_flag(qp_stop_);
        // No trace sink: this engine numbers its solves itself, so its numbers would collide with
        // those of the other instance. The ladder writes a line for each rung.
    }
    return *elastic_ipqp_engine_;
}

// The multipliers of a certified fallback as a start of the interior-point engine. x, s and zeta
// are 0. So is mu, for "not known": the fallback has no barrier parameter.
IpqpSeed build_ipqp_disproval_seed(const QpSolution &certified, const QpProblem &qp) {
    const Index n = qp.n();
    const Index me = qp.me();
    const Index mi = qp.mi();
    IpqpSeed seed;
    seed.x = Vec::Zero(n);
    seed.s = Vec::Zero(mi);
    seed.zeta = Vec::Zero(n);
    seed.lambda_e = certified.lambda_e;
    seed.lambda_i = certified.lambda_i;
    // elastic_project has set the price of a variable at the trust region to 0. The projection
    // takes out prices of the wrong sign, which the active-set engine can report: the split would
    // make them multipliers of the other bound, which the variable may not have.
    if (certified.z.size() == n) {
        const Vec z = project_seeded_bound_prices(certified.z, certified.bound_state, qp);
        seed.zl = z.cwiseMax(0.0);
        seed.zu = (-z).cwiseMax(0.0);
    } else {
        seed.zl = Vec::Zero(n);
        seed.zu = Vec::Zero(n);
    }
    seed.lambda_est_e = Vec::Zero(me);
    seed.lambda_est_i = Vec::Zero(mi);
    seed.mu = 0.0;
    seed.grade = IpqpRestartGrade::kBaseWarm;
    return seed;
}

bool started_warm(const detail::KernelQpAnswer &a) {
    return a.solves > 0 && a.start == detail::kernel::StartKind::kWarm;
}

// The count that a refusal goes into. For one engine: asked = optimal + inexact + infeasible +
// these.
static Index &kernel_refusal(detail::MainKernelCounts &count, detail::KernelQpRefusal why) {
    using Why = detail::KernelQpRefusal;
    switch (why) {
    case Why::kStopped:
    case Why::kTimeLimit:
        return count.refused_stopped;
    case Why::kIterationLimit:
    case Why::kSuperbasicLimit:
        return count.refused_limit;
    case Why::kInfeasibleUnproved:
    case Why::kProofRejected:
        return count.refused_unproved;
    case Why::kFeasibilityUncertified:
        return count.refused_uncertified;
    case Why::kBasis:
        return count.refused_basis;
    case Why::kReading:
    case Why::kInexactRefused:
        return count.refused_inexact;
    case Why::kWorseThanZero:
        return count.refused_worse_than_zero;
    case Why::kWindowElsewhere:
    case Why::kCrossedBounds:
    case Why::kInvalidInput:
    case Why::kUnbounded:
    case Why::kKernelDefect:
    case Why::kNotFinite:
    case Why::kRepeatInfeasible:
    case Why::kNone:
    case Why::kCount:
        break;
    }
    return count.refused_other;
}

void count_kernel_call(detail::MainKernelCounts &count, const detail::KernelQpAnswer &a) {
    ++count.asked;
    count.warm += started_warm(a) ? 1 : 0;
    count.iterations += a.iterations;
    count.factorizations += a.factorizations;
    using detail::kernel::DescentSearch;
    count.descents_released += a.searched.released_held + a.searched.released_sides;
    // Before the test of usability: an inexact answer that is taken can have left one too.
    count.descent_left =
        a.search == DescentSearch::kSeenNotMade || a.search == DescentSearch::kGivenBack;
    count.descent_blocked = a.search == DescentSearch::kBlockedAtZero;
    count.descents_left += count.descent_left ? 1 : 0;
    count.descents_blocked += count.descent_blocked ? 1 : 0;
    if (!a.usable()) {
        ++kernel_refusal(count, a.refusal);
        return;
    }
    switch (a.solution.status) {
    case QpStatus::kOptimal:
        ++count.optimal;
        break;
    case QpStatus::kInfeasible:
        ++count.infeasible;
        if (a.window_cuts) {
            ++count.infeasible_in_window;
        }
        break;
    default:
        ++count.inexact;
        break;
    }
    if (a.against_zero == detail::ZeroComparison::kUnproved) {
        ++count.zero_unproved;
    }
}

void count_box_projection(ExperimentalCounters &xc, const detail::BoxProjectedStep &b) {
    if (!b.point_changed) {
        return;
    }
    ++detail::exp_slot(xc, detail::kExpSlotSqpBoxProjectedSteps);
    // In machine epsilons, rounded up; capped so that the conversion cannot overflow.
    const double units =
        std::ceil(std::min(b.relative_change, 1024.0) / std::numeric_limits<double>::epsilon());
    Index &peak = detail::exp_slot(xc, detail::kExpSlotSqpBoxProjectionPeakChangeEps);
    peak = std::max(peak, static_cast<Index>(units));
}

// The six fields share their names on both sides of the fold, so a rename on either side fails
// to compile here.
#define HVEN_CYCLE_PROOF_FOLD(X)                                                                   \
    X(perturb_activations)                                                                         \
    X(perturb_resets)                                                                              \
    X(perturb_resumes)                                                                             \
    X(cycle_events)                                                                                \
    X(cycle_stops)                                                                                 \
    X(point_memory_holds)

void accumulate_qp_counters(SqpCounters &total, const QpCounters &one) {
    total.qp_minor_iters += one.minor_iters;
    total.dense_solve_residual_refusals += one.diagnostics.dense_solve_residual_refusals;
    fold_walk_work(total, one);
    total.diagnostics.experimental += one.diagnostics.experimental;
    accumulate_cycle_proof_counters(total.diagnostics, one);
}

void accumulate_cycle_proof_counters(SqpDiagnosticCounters &total, const QpCounters &one) {
#define HVEN_CYCLE_PROOF_SUM(f) total.f += one.diagnostics.f;
    HVEN_CYCLE_PROOF_FOLD(HVEN_CYCLE_PROOF_SUM)
#undef HVEN_CYCLE_PROOF_SUM
}

void accumulate_cycle_proof_counters(SqpDiagnosticCounters &total,
                                     const SqpDiagnosticCounters &one) {
#define HVEN_CYCLE_PROOF_SUM(f) total.f += one.f;
    HVEN_CYCLE_PROOF_FOLD(HVEN_CYCLE_PROOF_SUM)
#undef HVEN_CYCLE_PROOF_SUM
}
#undef HVEN_CYCLE_PROOF_FOLD

void accumulate_terminal_certificate_counters(TerminalCertificateCounters &total,
                                              const QpCounters &one) {
#define HVEN_TERMINAL_CERTIFICATE_SUM(f, absent, doc)                                              \
    total.f += one.diagnostics.terminal_certificate.f;
    HVEN_TERMINAL_CERTIFICATE_COUNTERS_FIELDS(HVEN_TERMINAL_CERTIFICATE_SUM)
#undef HVEN_TERMINAL_CERTIFICATE_SUM
}

void accumulate_terminal_certificate_counters(TerminalCertificateCounters &total,
                                              const TerminalCertificateCounters &one) {
#define HVEN_TERMINAL_CERTIFICATE_SUM(f, absent, doc) total.f += one.f;
    HVEN_TERMINAL_CERTIFICATE_COUNTERS_FIELDS(HVEN_TERMINAL_CERTIFICATE_SUM)
#undef HVEN_TERMINAL_CERTIFICATE_SUM
}

void fold_terminal_certificate_counters(QpCounters &dst, const QpCounters &one) {
#define HVEN_TERMINAL_CERTIFICATE_SUM(f, absent, doc)                                              \
    dst.diagnostics.terminal_certificate.f += one.diagnostics.terminal_certificate.f;
    HVEN_TERMINAL_CERTIFICATE_COUNTERS_FIELDS(HVEN_TERMINAL_CERTIFICATE_SUM)
#undef HVEN_TERMINAL_CERTIFICATE_SUM
}

// The bounds by which the functions of the elastic ladder accept an inexact answer. `units` is null
// on a solve without scaling.
detail::QpInexactBounds scaled_solve_bounds(const SqpOptions &opts,
                                            const detail::DualSignUnits *units) {
    detail::QpInexactBounds b =
        detail::qp_inexact_bounds(opts.qp, opts.common.feasibility_tol, opts.common.optimality_tol);
    if (units != nullptr) {
        b.caller_units = true;
        b.units = *units;
    }
    return b;
}

// The kernel engine's answer to `r`, and the dump of the subproblem if one is asked for, in the
// format of the active-set engine. `engine` knows where it goes and under which name. The format
// has no place for a low-rank part: a subproblem with one is not written.
detail::KernelQpAnswer solve_and_dump(detail::KernelQpAdapter &kernel, const QpEngine &engine,
                                      const detail::KernelQpRequest &r) {
    // trace: qp.mode silent -- QpTraceMode has no value for the kernel; kernel_counts(),
    // elastic_kernel_counts() and correction_kernel_counts() have its calls and ends.
    detail::KernelQpAnswer a = kernel.solve(r);
    if (engine.dump_enabled() && r.low_rank == nullptr) [[unlikely]] {
        QpSolveOverrides overrides;
        overrides.trust_region_radius = r.radius;
        QpCounters counters;
        counters.minor_iters = a.iterations;
        counters.factorizations = a.factorizations;
        // Without an answer the point is the kernel's last one, or 0.
        const Vec x = a.usable()     ? a.solution.x
                      : a.last_point ? a.last_point->x
                                     : Vec(Vec::Zero(r.qp.n()));
        engine.dump_foreign_solve({.qp = &r.qp,
                                   .overrides = &overrides,
                                   .seed = r.seed,
                                   .status = a.solution.status,
                                   .counters = &counters,
                                   .x_final = &x,
                                   .certificate = &a.solution.certificate},
                                  kernel.declares_convex(r));
    }
    return a;
}

// The subproblem as the kernel is given it: with the scalar part S of a quasi-Newton Hessian (the
// whole Hessian when it has no low-rank part), which the subproblem itself does not carry. The
// bridge builds H = S here, into storage it keeps, and can throw on inconsistent Hessian data.
const QpProblem &with_hessian(const QpProblem &qp, detail::QnLiftBridge *qn) {
    if (qn == nullptr) {
        return qp;
    }
    return qn->with_scalar_hessian(qp);
}

// The low-rank part of the quasi-Newton Hessian the kernel solves with, where the Hessian has
// auxiliary columns.
const detail::LowRankHessian *low_rank_of(detail::QnLiftBridge *qn) {
    return qn != nullptr ? qn->low_rank() : nullptr;
}

bool SqpSolverImpl::solve_correction(SolveState &st, MajorState &mj, const QpProblem &soc_qp,
                                     const QpSolution &seed_soc,
                                     const QpSolveOverrides &soc_overrides, Index iter) {
    // The sides of a correction are new numbers, which can overflow although what they are made of
    // is finite. A correction refused for that is not solved and counts as failed.
    detail::QnLiftBridge *const soc_qn =
        st.subproblem.quasi_newton.bridge ? &*st.subproblem.quasi_newton.bridge : nullptr;
    bool soc_on_kernel = false;
    if (!subproblem_admissible(soc_qp, soc_qn, detail::InnerPlace::kQuasiNewtonCorrection,
                               &inner_failures_, kernel_alone())) {
        mj.qs_soc = screened_subproblem_failure(soc_qp);
    } else if (kernel_alone()) {
        soc_on_kernel = true;
        // The next subproblem, at the same iterate with a smaller radius, starts from the labels of
        // the rejected step's subproblem and not from the correction's, unless the correction is
        // taken.
        main_kernel().set_labels_aside();
        mj.qs_soc = solve_correction_on_kernel(st, soc_qp, seed_soc, mj.qs.x);
    } else {
        // A stop request does not interrupt a correction. The flag is set again on every way out.
        struct StopFlagRestore {
            QpEngine &engine;
            const std::atomic<bool> *flag;
            ~StopFlagRestore() { engine.set_stop_flag(flag); }
        };
        engine_->set_stop_flag(nullptr);
        const StopFlagRestore restore{*engine_, qp_stop_};
        tag_qp_dump(*engine_, is_restoration_sub_driver_, iter, "soc");
        HVEN_SQP_SEAM_ROUTE(kSoc);
        mj.qs_soc = detail::inner_walk(
            detail::InnerPlace::kCorrection, &inner_failures_, *engine_,
            st.subproblem.quasi_newton.bridge ? &*st.subproblem.quasi_newton.bridge : nullptr,
            soc_qp, [&] {
                auto &qn = st.subproblem.quasi_newton;
                return qn.bridge ? qn.bridge->solve(*engine_, soc_qp, seed_soc, soc_overrides)
                                 : engine_->solve(soc_qp, seed_soc, soc_overrides);
            });
        HVEN_SQP_SEAM_SOURCE(mj.qs_soc);
        (void)admit_qp_answer(*engine_, soc_qp, mj.qs_soc); // the guard against broken answers
    }
    // An accepted inexact correction is an ordinary one.
    detail::resolve_qp_inexact(mj.qs_soc, inexact_bounds(), detail::QpInexactSite::kSoc,
                               st.record.out.counters);
#ifdef HVEN_TESTING
    if (detail::testing::SqpLadderSeam::corrupt_soc_qps > 0 && !is_restoration_sub_driver_ &&
        mj.qs_soc.status == QpStatus::kOptimal) {
        --detail::testing::SqpLadderSeam::corrupt_soc_qps;
        corrupt_optimal_answer(mj.qs_soc);
    }
#endif
    // An optimal answer of the wrong size or with a value that is not finite becomes a failed
    // correction (counted in soc_qp_infeasible).
    (void)demote_unusable_optimal_answer(soc_qp, mj.qs_soc);
    release_step_limit_pins(mj.qs_soc, st.subproblem.step_limit_sides);
    // The trace has no mode for the kernel engine.
    if (!soc_on_kernel) {
        emit_qp_mode_line(ipqp_trace_, QpTraceMode::kWalk, trace_outcome_of(mj.qs_soc.status),
                          QpTraceModeSite::kSocResolve, mj.qs_soc.counters.minor_iters);
    }
    return soc_on_kernel;
}

QpSolution SqpSolverImpl::solve_correction_on_kernel(SolveState &st, const QpProblem &qp,
                                                     const QpSolution &seed, const Vec &start_x) {
    const detail::QpInexactBounds bounds = main_kernel_bounds();
    detail::QnLiftBridge *const qn =
        st.subproblem.quasi_newton.bridge ? &*st.subproblem.quasi_newton.bridge : nullptr;
    // The value of the model at 0 is no reference: the correction has other sides than the
    // subproblem whose step it corrects, and 0 misses them. No stop flag, as for the active-set
    // engine. Only the main subproblem looks for a way down where its second order is not verified
    // (IterateState::looks_for_descent), so a correction does not.
    if (engine_->dump_enabled()) [[unlikely]] {
        engine_->set_dump_site("soc"); // beside the main subproblem of this iteration
    }
    SideAnswer a = solve_side_on_kernel(
        detail::InnerPlace::kCorrectionKernel, main_kernel(), *engine_, qp,
        correction_kernel_counts_,
        /*infeasible_is_failure=*/false, &inner_failures_, qn, [&] {
            return detail::KernelQpRequest{
                .qp = with_hessian(qp, qn),
                .seed = &seed,
                .start_x = &start_x,
                .radius = std::min(st.iterate.delta, opts_.qp.trust_region_radius),
                .deadline = st.limits.kernel_deadline,
                .inexact = &bounds,
                .compare_with_zero = false,
                .nlp_feasibility_tol = opts_.common.feasibility_tol,
                .leave_points = false,
                .use_declaration = qn == nullptr || qn->declares_convex_hessian(),
                .row_limit = detail::qp_row_limit(
                    {qp, st.iterate.x, std::min(st.iterate.delta, opts_.qp.trust_region_radius),
                     st.solve_scaling, opts_.common.feasibility_tol, opts_.qp.feasibility_tol}),
                .low_rank = low_rank_of(qn)};
        });
    (void)admit_qp_answer(*engine_, qp, a.solution);
    // Decided here, by the bounds that the adapter has asked, as for a main subproblem.
    detail::resolve_qp_inexact(a.solution, bounds, detail::QpInexactSite::kSoc,
                               st.record.out.counters);
    return std::move(a.solution);
}

std::optional<IpqpSeed> build_ipqp_staged_seed(const WarmStart &data, Index n, Index me, Index mi) {
    // The other sizes are tested before. The number of equality rows can still differ, because
    // fixed variables can count as rows.
    if (detail::WarmStartAccess::eq(data).size() != me) {
        return std::nullopt;
    }
    IpqpSeed seed;
    seed.x = Vec::Zero(n);
    seed.s = Vec::Zero(mi);
    seed.lambda_e = detail::WarmStartAccess::eq(data);
    seed.lambda_i = detail::WarmStartAccess::iq(data);
    seed.zeta = Vec::Zero(n);
    seed.lambda_est_e = Vec::Zero(me);
    seed.lambda_est_i = Vec::Zero(mi);

    const WarmExtension *extension = find_ipm_polish(data);
    if (extension == nullptr) {
        seed.grade = IpqpRestartGrade::kBaseWarm;
        seed.zl = detail::WarmStartAccess::bound(data).cwiseMax(0.0);
        seed.zu = (-detail::WarmStartAccess::bound(data)).cwiseMax(0.0);
        seed.mu = 0.0; // none is known
        return seed;
    }
    // Neither call can fail here: validate_staged_polish has tried both.
    const IpmPolishData polish = deserialize_ipm_polish(extension->payload);
    // validate_staged_polish does not test mu. Without a finite one there is no start for this
    // engine, and the solve goes on.
    if (!std::isfinite(polish.mu)) {
        return std::nullopt;
    }
    seed.grade = IpqpRestartGrade::kFullWarm;
    seed.zl = polish.z_lower;
    seed.zu = polish.z_upper;
    seed.mu = polish.mu;
    return seed;
}

std::shared_ptr<detail::KernelQpAdapter> SqpSolverImpl::make_kernel_adapter() const {
    QpOptions qp = opts_.qp;
    const bool damped = opts_.hessian_mode == SqpHessianMode::kLbfgsDamped;
    qp.hessian_known_convex = damped || (opts_.hessian_mode == SqpHessianMode::kExact &&
                                         qp.hessian_known_convex && !is_restoration_sub_driver_);
    const detail::KernelQpAdapterOptions adapter{.certify = experimental_.certify_second_order,
                                                 .threads = opts_.common.threads};
    return std::make_shared<detail::KernelQpAdapter>(qp, adapter);
}

void SqpSolverImpl::arm_qp_stop(const std::atomic<bool> *flag) noexcept {
    qp_stop_ = flag;
    engine_->set_stop_flag(flag);
    if (ssn_engine_ != nullptr) {
        ssn_engine_->set_stop_flag(flag);
    }
    if (ipqp_engine_ != nullptr) {
        ipqp_engine_->set_stop_flag(flag);
    }
    if (elastic_ipqp_engine_ != nullptr) {
        elastic_ipqp_engine_->set_stop_flag(flag);
    }
    if (algebra_retry_engine_ != nullptr) {
        algebra_retry_engine_->set_stop_flag(flag);
    }
}

QpEngine &SqpSolverImpl::cap_retry_engine(Index cap) {
    // The cap comes from the sizes of the problem that is solved, and those can change.
    if (cap_retry_engine_ == nullptr || cap_retry_engine_cap_ != cap) {
        // Otherwise the configured options.
        QpOptions retry_qp = engine_qp_options(opts_);
        retry_qp.max_iterations = cap;
        cap_retry_engine_ = std::make_unique<QpEngine>(retry_qp, opts_.common.threads,
                                                       opts_.linear.dense_policy, experimental_.qp);
        cap_retry_engine_cap_ = cap;
        cap_retry_engine_->set_dump(qp_dump_config(opts_, dump_solver_id_));
        // No ledger: its records are numbered by the solves of `engine_`, and those of a second
        // engine would mix with them. The work is counted in `qp_cap_retries` and in the sums.
    }
    return *cap_retry_engine_;
}

QpEngine &SqpSolverImpl::algebra_retry_engine() {
    if (algebra_retry_engine_ == nullptr) {
        // Otherwise the configured options, as in cap_retry_engine().
        QpOptions retry_qp = engine_qp_options(opts_);
        retry_qp.working_set_algebra =
            retry_qp.working_set_algebra == QpWorkingSetAlgebra::kSchurBorder
                ? QpWorkingSetAlgebra::kRefactorize
                : QpWorkingSetAlgebra::kSchurBorder;
        algebra_retry_engine_ = std::make_unique<QpEngine>(
            retry_qp, opts_.common.threads, opts_.linear.dense_policy, experimental_.qp);
        algebra_retry_engine_->set_dump(qp_dump_config(opts_, dump_solver_id_));
        algebra_retry_engine_->set_stop_flag(qp_stop_);
    }
    return *algebra_retry_engine_;
}

std::optional<detail::ElasticRungKernel>
SqpSolverImpl::elastic_rung_kernel([[maybe_unused]] const LimitState &limits) {
    if (kernel_alone()) {
        if (kernel_rung_engine_ == nullptr) {
            kernel_rung_engine_ = make_kernel_adapter();
        }
        return detail::ElasticRungKernel{*kernel_rung_engine_, qp_stop_, elastic_kernel_counts_,
                                         limits.kernel_deadline};
    }
    return std::nullopt;
}

void SqpSolverImpl::retry_at_iteration_limit(SolveState &st, MajorState &mj, Index iter,
                                             const QpSolveOverrides &overrides) {
    // Twice the limit that the first solve had, whether derived or set by the caller. With a
    // quasi-Newton lift that is the limit of the lifted problem.
    // If the lift throws here, the size of the subproblem stands in. The solve lifts again, and its
    // result counts.
    const QpProblem *const capped =
        st.subproblem.quasi_newton.bridge
            ? detail::inner_lift_of(detail::InnerPlace::kQuasiNewtonCapRetry, &inner_failures_,
                                    *st.subproblem.quasi_newton.bridge, st.subproblem.qp)
            : &st.subproblem.qp;
    const Index cap = detail::effective_qp_max_iter(capped != nullptr ? *capped : st.subproblem.qp,
                                                    opts_.qp.max_iterations);
    QpSolution retry_seed = mj.qs;
    retry_seed.x.setZero(); // the region is not centred anew
    QpEngine &retry_engine = cap_retry_engine(2 * cap);
    tag_qp_dump(retry_engine, is_restoration_sub_driver_, iter, "retry");
    HVEN_SQP_SEAM_ROUTE(kCapRetry);
    QpSolution retried = detail::inner_walk(
        detail::InnerPlace::kCapRetry, &inner_failures_, retry_engine,
        st.subproblem.quasi_newton.bridge ? &*st.subproblem.quasi_newton.bridge : nullptr,
        st.subproblem.qp, [&] {
            auto &sp = st.subproblem;
            return sp.quasi_newton.bridge
                       ? sp.quasi_newton.bridge->solve(retry_engine, sp.qp, retry_seed, overrides)
                       : retry_engine.solve(sp.qp, retry_seed, overrides);
        });
    HVEN_SQP_SEAM_SOURCE(retried);
    (void)admit_qp_answer(retry_engine, st.subproblem.qp,
                          retried); // the guard against broken answers
    // The second solve is the main subproblem too.
    detail::resolve_qp_inexact(retried, inexact_bounds(), detail::QpInexactSite::kMain,
                               st.record.out.counters);
    emit_qp_mode_line(ipqp_trace_, QpTraceMode::kWalk, trace_outcome_of(retried.status),
                      QpTraceModeSite::kCapRetry, retried.counters.minor_iters);
    ++st.record.out.counters.diagnostics.qp_cap_retries;
    // `k0_reused` is not read again: start_level_used is about the first solve, on the engine that
    // the hot handle was offered to.
    detail::accumulate_qp_counters(st.record.out.counters, retried.counters);
    // From here on this is the answer of the iteration, whatever its status.
    mj.qs = std::move(retried);
}

} // namespace hven::detail

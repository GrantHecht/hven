// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// sqp_termination.cpp -- the ends of a solve, in three parts.
// May it end at this point: the tests of convergence, and the search for a lower point that can
// follow them (`ask_at_end`). What ends it without an answer: limits, stop requests, no progress
// (`exit_at_test_or_limit` and the functions after it). What is handed back: the last or the best
// point (`returns_best_point`), the result, the warm start, the result of an interrupted solve.
// Not here: judging a step (sqp_major.cpp), measuring a point (sqp_evaluation.cpp), the decision to
// end as infeasible (sqp_restoration.cpp). README.md names the other files that decide an end.

#include <algorithm>
#include <cassert>
#include <cmath>
#include <cstddef>
#include <cstring>
#include <limits>
#include <optional>
#include <string>
#include <utility>

#include <Eigen/SparseCore>
#include <fmt/format.h>

#include <hven/detail/model/problem_access.h>
#include <hven/detail/solver/callback_rows.h>
#include <hven/detail/solver/result_message.h>
#include <hven/detail/solver/return_best.h>
#include <hven/detail/sqp/asked_subproblems.h>
#include <hven/detail/sqp/curvature_excess.h>
#include <hven/detail/sqp/inner_boundary.h>
#include <hven/detail/sqp/kernel_qp_adapter.h>
#include <hven/detail/sqp/qp_inexact_acceptance.h>
#include <hven/detail/sqp/qp_row_limit.h>
#include <hven/detail/sqp/sqp_engine_selection.h>
#include <hven/detail/sqp/sqp_solver_impl.h>
#include <hven/detail/warmstart/sqp_warm_access.h>
#include <hven/detail/warmstart/sqp_warm_state.h>

#include "sqp_evaluation.h"
#include "sqp_qp_engines.h"
#include "sqp_record.h"
#include "sqp_solver_state.h"

namespace hven::detail {

// May the solve end at this point?

void SqpSolverImpl::test_convergence(SolveState &st, MajorState &mj, AssemblyEvalSeam &seam,
                                     Index iter) {
    const detail::FeasibilityGates feasibility_gates = mj.feasibility_gates();
    mj.converged = convergence_conjuncts(mj.kkt, feasibility_gates);
    const bool stood_still = std::exchange(st.as_restoration.stepped_zero, false) &&
                             st.iterate.lambda_e == st.as_restoration.zero_step_lambda_e &&
                             st.iterate.lambda_i == st.as_restoration.zero_step_lambda_i;
    if (mj.converged && phase_.wrapper != nullptr && !stood_still &&
        !phase_may_end_here(st, seam)) {
        mj.converged = false;
    }
    // A phase judged by the violation counts as converged here without the KKT conditions: with the
    // violation within the tolerance there is nothing left to restore.
    if (phase_.by_violation &&
        detail::restoration_phase_restored(
            phase_.wrapper->original_violation_l1(st.iterate.x, st.iterate.ev.ce, st.iterate.ev.ci),
            opts_.common.feasibility_tol)) {
        mj.converged = true;
    }
    mark_lower_feasible_point(st, mj);
    if (st.end_check.kept && !st.end_check.open) {
        EndCheck::Since &since = st.end_check.since;
        since.falling = st.iterate.ev.f < since.least_f;
        since.least_f = std::min(since.least_f, st.iterate.ev.f);
    }
    // On a scaled solve the test above is in the solver's units, where a row with a factor s < 1
    // passes at |c| <= feasibility_tol / s. `kOptimal` needs the tolerance in the caller's units
    // too.
    if (mj.converged && !feasibility_gates.caller_within(opts_.common.feasibility_tol)) {
        mj.converged = false;
        mj.refused_by_row = true;
        ++st.record.out.counters.scaled_convergence_refusals;
        emit_note(MessageKind::kScaledConvergenceRefused, iter);
    }
    // Stationarity and complementarity must pass in the caller's units as well
    // (caller_optimal_verdict): with a small objective factor, or for stationarity a small column
    // factor, the scaled test passes at a point where the caller's residual is large. After a
    // refusal the multipliers are estimated anew at the same x; the estimate is taken over only if
    // all these tests pass with it.
    if (mj.converged && caller_units_differ(st)) {
        const double objf = st.solve_scaling.active ? st.solve_scaling.obj : 1.0;
        Vec ones;
        const Vec &d = column_factors_or_ones(column_units_, st.n, ones);
        const detail::CallerOptimalVerdict verdict =
            caller_optimal_verdict(st, seam, st.iterate.ev, st.iterate.x, mj.kkt,
                                   st.iterate.lambda_e, st.iterate.lambda_i, mj.kkt.limits);
        if (!verdict.accepted()) {
            bool adopted = false;
            // The estimate fits the stationarity. It is of no use for a refusal by complementarity
            // alone.
            const bool polish_allowed =
                !verdict.stationarity.accepted &&
                (!opts_.common.max_factorizations ||
                 st.record.out.counters.factorizations < *opts_.common.max_factorizations) &&
                !(detail::same_bits(st.iterate.x, st.repairs_tried.polish_x) &&
                  detail::same_bits(st.iterate.lambda_e, st.repairs_tried.polish_lambda_e) &&
                  detail::same_bits(st.iterate.lambda_i, st.repairs_tried.polish_lambda_i));
            std::optional<std::pair<Vec, Vec>> polished;
            if (polish_allowed) {
                st.repairs_tried.polish_x = st.iterate.x;
                st.repairs_tried.polish_lambda_e = st.iterate.lambda_e;
                st.repairs_tried.polish_lambda_i = st.iterate.lambda_i;
                ++st.record.out.counters.diagnostics.stationarity_polishes;
                polished = estimate_prices(st, mj.kkt, seam);
            }
            if (polished) {
                const SqpKkt k = measure_kkt(seam, st.iterate.ev, st.iterate.x, polished->first,
                                             polished->second);
                // The violation in the caller's units does not depend on the multipliers: that of
                // the iterate is used.
                const detail::FeasibilityGates polished_gates{
                    k.feasibility, mj.caller_row.feasibility, mj.caller_guard};
                if (convergence_conjuncts(k, polished_gates) &&
                    caller_optimal_verdict(st, seam, st.iterate.ev, st.iterate.x, k,
                                           polished->first, polished->second, k.limits)
                        .accepted()) {
                    st.iterate.lambda_e = polished->first;
                    st.iterate.lambda_i = polished->second;
                    mj.kkt = k;
                    measure_iterate(st, mj, seam);
                    ++st.record.out.counters.diagnostics.stationarity_polish_adoptions;
                    adopted = true;
                }
            }
            if (!adopted) {
                mj.converged = false;
                mj.caller_refused = true;
                ++st.record.out.counters.scaled_convergence_refusals;
                emit_note(MessageKind::kScaledConvergenceRefused, iter);
                if (st.limits.guard_window.refuse(verdict.refusal_measure(), st.iterate.x)) {
                    mj.guard_stalled = true;
                    mj.guard_stall_stationarity = !verdict.stationarity.accepted;
                    mj.guard_stall_complementarity = !verdict.complementarity_accepted;
                    st.record.caller_guard_acceptable =
                        detail::caller_stationarity_guard(
                            {st.iterate.x, st.iterate.lambda_e, st.iterate.lambda_i, st.iterate.ev,
                             mj.kkt},
                            seam.lower(), seam.upper(), opts_.common.feasibility_tol,
                            phase_.bound_tol, objf, d,
                            detail::effective_acceptable_tolerances(opts_)
                                .acceptable_stationarity_tol)
                            .accepted;
                }
            }
        }
    }
}

bool SqpSolverImpl::convergence_conjuncts(const SqpKkt &k,
                                          const detail::FeasibilityGates &gates) const {
    // All four are needed for a KKT point. Stationarity and feasibility can also hold where a row
    // with slack has a multiplier (refused by the complementarity) or where a multiplier of the
    // wrong sign cancels the gradient of the objective (refused by the dual sign: lambda_i enters
    // grad L as it is, while the sign of a bound multiplier is part of the stationarity). A NaN
    // must fail, so each comparison asks for <=.
    return detail::stationarity_within(k, k.limits.stationarity) &&
           gates.engine_within(opts_.common.feasibility_tol) &&
           k.complementarity <= k.limits.complementarity &&
           detail::dual_sign_within(k, k.limits.stationarity);
}

bool SqpSolverImpl::phase_may_end_here(SolveState &st, const AssemblyEvalSeam &seam) const {
    const RestorationModel &phase = *phase_.wrapper;
    const Vec x = phase.original_x(st.iterate.x);
    const Index nx = x.size();
    Vec ce, ci;
    restoration_wrapper_original_rows(st.iterate, ce, ci);
    if (!(largest_miss(ce, ci) > opts_.common.feasibility_tol)) {
        return true; // restored
    }
    // The wrapper's Jacobians have the slack columns behind the variables'.
    if (detail::relative_end_test(
            SpMatRM(st.iterate.ev.Je.leftCols(nx)), SpMatRM(st.iterate.ev.Ji.leftCols(nx)), ce, ci,
            x, seam.lower().head(nx), seam.upper().head(nx), st.iterate.lambda_e,
            st.iterate.lambda_i, opts_.common.feasibility_tol, phase_.column_units)
            .passes()) {
        return true;
    }
    const double h = phase.original_violation_l1(st.iterate.x, st.iterate.ev.ce, st.iterate.ev.ci);
    if (h < (1.0 - 1e-6) * st.as_restoration.end_refusal_h) {
        st.as_restoration.end_refusal_h = h;
        st.as_restoration.end_refusals = 0;
    }
    return ++st.as_restoration.end_refusals > detail::kRelativeEndTestRefusals;
}

// The slacks are taken out as in RestorationModel::original_violation_l1.
void SqpSolverImpl::restoration_wrapper_original_rows(const IterateState &iterate, Vec &ce,
                                                      Vec &ci) const {
    const RestorationModel &phase = *phase_.wrapper;
    const Index me = iterate.ev.ce.size();
    const Index mi = iterate.ev.ci.size();
    const Index nx = iterate.x.size() - 2 * me - mi;
    ce = iterate.ev.ce - phase.slack_scale_e().cwiseProduct(
                             Vec(iterate.x.segment(nx, me) - iterate.x.segment(nx + me, me)));
    ci = iterate.ev.ci + phase.slack_scale_i().cwiseProduct(iterate.x.segment(nx + 2 * me, mi));
}

bool SqpSolverImpl::caller_units_differ(const SolveState &st) const {
    return st.solve_scaling.active || column_units_ != nullptr;
}

detail::CallerOptimalVerdict
SqpSolverImpl::caller_optimal_verdict(const SolveState &st, const AssemblyEvalSeam &seam,
                                      const NlpEval &ev, const Vec &x, const SqpKkt &k,
                                      const Vec &lambda_e, const Vec &lambda_i,
                                      const detail::OptimalityLimits &tol) const {
    const double objf = st.solve_scaling.active ? st.solve_scaling.obj : 1.0;
    Vec ones;
    const Vec &d = column_factors_or_ones(column_units_, x.size(), ones);
    detail::CallerOptimalVerdict v;
    v.stationarity = detail::caller_stationarity_guard({x, lambda_e, lambda_i, ev, k}, seam.lower(),
                                                       seam.upper(), opts_.common.feasibility_tol,
                                                       phase_.bound_tol, objf, d, tol.stationarity);
    // A bound can be active in one of the two units and not in the other, so both products are
    // read. Where the guard could not read the point it has refused it, and its product does not
    // matter.
    v.complementarity = k.finite ? std::max(k.complementarity, v.stationarity.bound_product) / objf
                                 : std::numeric_limits<double>::quiet_NaN();
    v.complementarity_accepted = v.complementarity <= tol.complementarity;
    return v;
}

detail::TestReading SqpSolverImpl::read_test(const SolveState &st, const AssemblyEvalSeam &seam,
                                             const NlpEval &ev, const Vec &x, const SqpKkt &k,
                                             const Vec &lambda_e, const Vec &lambda_i) const {
    detail::FeasibilityGates gates{k.feasibility, 0.0, false};
    if (caller_units_differ(st)) {
        gates.caller = caller_scale_row_measures(seam.lower(), seam.upper(), ev, x,
                                                 st.solve_scaling, column_units_)
                           .feasibility;
        gates.caller_guard = true;
    }
    SqpKkt rows_only = k;
    rows_only.complementarity = k.row_complementarity;
    if (!k.finite || !convergence_conjuncts(rows_only, gates)) {
        return detail::TestReading::kFails;
    }
    bool bounds_pass = k.bound_complementarity <= k.limits.complementarity;
    if (gates.caller_guard) {
        if (!gates.caller_within(opts_.common.feasibility_tol)) {
            return detail::TestReading::kFails;
        }
        const detail::CallerOptimalVerdict verdict =
            caller_optimal_verdict(st, seam, ev, x, k, lambda_e, lambda_i, k.limits);
        const double objf = st.solve_scaling.active ? st.solve_scaling.obj : 1.0;
        if (!verdict.stationarity.accepted ||
            !(k.row_complementarity / objf <= k.limits.complementarity)) {
            return detail::TestReading::kFails;
        }
        bounds_pass = bounds_pass && verdict.complementarity_accepted;
    }
    return bounds_pass ? detail::TestReading::kPasses : detail::TestReading::kBoundProductsOnly;
}

detail::TestReading SqpSolverImpl::test_answer(const SolveState &st, const AssemblyEvalSeam &seam,
                                               const QpSolution &qs) const {
    // The multipliers that commit_step would take over. A refused lift is no error here: it is used
    // there as well.
    Vec lambda_e;
    (void)detail::inner_lift(detail::InnerPlace::kLiftConvergence, st.subproblem.eqb.failures,
                             st.subproblem.eqb.basis, qs.lambda_e, lambda_e);
    if (lambda_e.size() != seam.me() || qs.lambda_i.size() != seam.mi()) {
        return detail::TestReading::kFails;
    }
    return read_test(st, seam, st.iterate.ev, st.iterate.x,
                     measure_kkt(seam, st.iterate.ev, st.iterate.x, lambda_e, qs.lambda_i),
                     lambda_e, qs.lambda_i);
}

bool SqpSolverImpl::projected_step_passes(SolveState &st, AssemblyEvalSeam &seam,
                                          const QpSolution &qs) {
    Vec p = qs.x;
    Vec x_new;
    (void)detail::project_step_onto_box(st.iterate.x, seam.lower(), seam.upper(), p, x_new);
    if (!(p.lpNorm<Eigen::Infinity>() > 0.0)) {
        return false;
    }
    Vec lambda_e;
    (void)detail::inner_lift(detail::InnerPlace::kLiftConvergence, st.subproblem.eqb.failures,
                             st.subproblem.eqb.basis, qs.lambda_e, lambda_e);
    if (lambda_e.size() != seam.me() || qs.lambda_i.size() != seam.mi()) {
        return false;
    }
    const NlpEval ev =
        trial_full(seam, x_new, lambda_e, qs.lambda_i, st.record.out.evaluation_errors,
                   "at the end of a step onto a bound");
    ++st.record.out.counters.evals_full;
    return ev.all_finite &&
           read_test(st, seam, ev, x_new, measure_kkt(seam, ev, x_new, lambda_e, qs.lambda_i),
                     lambda_e, qs.lambda_i) == detail::TestReading::kPasses;
}

bool SqpSolverImpl::try_move_onto_bounds(SolveState &st, MajorState &mj, AssemblyEvalSeam &seam) {
    if (!mj.kkt.finite ||
        read_test(st, seam, st.iterate.ev, st.iterate.x, mj.kkt, st.iterate.lambda_e,
                  st.iterate.lambda_i) != detail::TestReading::kBoundProductsOnly) {
        return false;
    }
    const auto same = [](const Vec &a, const Vec &b) {
        return a.size() == b.size() && (a.array() == b.array()).all();
    };
    if (st.repairs_tried.bound_move_x.size() > 0 &&
        same(st.repairs_tried.bound_move_x, st.iterate.x) &&
        same(st.repairs_tried.bound_move_lambda_e, st.iterate.lambda_e) &&
        same(st.repairs_tried.bound_move_lambda_i, st.iterate.lambda_i)) {
        return false;
    }
    st.repairs_tried.bound_move_x = st.iterate.x;
    st.repairs_tried.bound_move_lambda_e = st.iterate.lambda_e;
    st.repairs_tried.bound_move_lambda_i = st.iterate.lambda_i;

    const bool differ = caller_units_differ(st);
    const double objf = st.solve_scaling.active ? st.solve_scaling.obj : 1.0;
    const double tol = mj.kkt.limits.complementarity;
    Vec caller_products;
    if (differ) {
        caller_products =
            caller_optimal_verdict(st, seam, st.iterate.ev, st.iterate.x, mj.kkt,
                                   st.iterate.lambda_e, st.iterate.lambda_i, mj.kkt.limits)
                .stationarity.bound_products;
    }
    Vec x_moved = st.iterate.x;
    for (Index j = 0; j < st.iterate.x.size(); ++j) {
        const double own = mj.kkt.bound_products(j);
        const bool in_caller_units = caller_products.size() == st.iterate.x.size() &&
                                     std::max(own, caller_products(j)) / objf > tol;
        if (own > tol || in_caller_units) {
            x_moved(j) = mj.kkt.grad_lag(j) > 0.0 ? seam.lower()(j) : seam.upper()(j);
        }
    }
    NlpEval ev = trial_full(seam, x_moved, st.iterate.lambda_e, st.iterate.lambda_i,
                            st.record.out.evaluation_errors, "at the point moved onto its bounds");
    ++st.record.out.counters.evals_full;
    if (!ev.all_finite) {
        return false;
    }
    SqpKkt kkt = measure_kkt(seam, ev, x_moved, st.iterate.lambda_e, st.iterate.lambda_i);
    // A point that passes can still be worse: a move within the feasibility tolerance at a large
    // row multiplier can raise both f and the violation.
    const auto violation = [&](const NlpEval &e, const Vec &x, const SqpKkt &k) {
        return differ ? caller_scale_row_measures(seam.lower(), seam.upper(), e, x,
                                                  st.solve_scaling, column_units_)
                            .feasibility
                      : k.feasibility;
    };
    if (read_test(st, seam, ev, x_moved, kkt, st.iterate.lambda_e, st.iterate.lambda_i) !=
            detail::TestReading::kPasses ||
        (ev.f > st.iterate.ev.f &&
         violation(ev, x_moved, kkt) > violation(st.iterate.ev, st.iterate.x, mj.kkt))) {
        return false;
    }
    st.iterate.x = std::move(x_moved);
    st.iterate.ev = std::move(ev);
    st.iterate.derivative_failure.clear();
    st.iterate.rollback.valid = false; // the iterate moved by other means than a commit
    st.subproblem.subproblem_is_stale = true;
    st.iterate.moved_onto_bounds = true;
    st.iterate.at_start = false;
    mj.kkt = std::move(kkt);
    return true;
}

bool SqpSolverImpl::fit_standing_prices(SolveState &st, MajorState &mj, AssemblyEvalSeam &seam) {
    const detail::OptimalityLimits &tol = mj.kkt.limits;
    const double feas_tol = opts_.common.feasibility_tol;
    detail::FeasibilityGates gates{mj.kkt.feasibility, 0.0, false};
    if (caller_units_differ(st)) {
        gates.caller = caller_scale_row_measures(seam.lower(), seam.upper(), st.iterate.ev,
                                                 st.iterate.x, st.solve_scaling, column_units_)
                           .feasibility;
        gates.caller_guard = true;
    }
    if (!mj.kkt.finite || detail::stationarity_within(mj.kkt, tol.stationarity) ||
        !gates.within(feas_tol) || !(mj.kkt.complementarity <= tol.complementarity) ||
        !detail::dual_sign_within(mj.kkt, tol.stationarity) ||
        (opts_.common.max_factorizations &&
         st.record.out.counters.factorizations >= *opts_.common.max_factorizations)) {
        return false;
    }
    for (const Vec &x : st.repairs_tried.prices_fitted_at) {
        if (detail::same_bits(x, st.iterate.x)) {
            return false;
        }
    }
    st.repairs_tried.prices_fitted_at.push_back(st.iterate.x);
    ExperimentalCounters &xc = st.record.out.counters.diagnostics.experimental;
    ++counter_on_use(xc, detail::kExpSlotSqpStandingPriceFits);

    std::optional<std::pair<Vec, Vec>> prices = estimate_prices(st, mj.kkt, seam);
    if (!prices) {
        return false;
    }
    SqpKkt kkt = measure_kkt(seam, st.iterate.ev, st.iterate.x, prices->first, prices->second);
    if (read_test(st, seam, st.iterate.ev, st.iterate.x, kkt, prices->first, prices->second) !=
        detail::TestReading::kPasses) {
        return false;
    }
    st.iterate.lambda_e = std::move(prices->first);
    st.iterate.lambda_i = std::move(prices->second);
    st.subproblem.subproblem_is_stale = true;
    mj.kkt = std::move(kkt);
    ++counter_on_use(xc, detail::kExpSlotSqpStandingPriceFitAdoptions);
    return true;
}

std::optional<std::pair<Vec, Vec>> SqpSolverImpl::estimate_prices(SolveState &st, const SqpKkt &kkt,
                                                                  const AssemblyEvalSeam &seam) {
    const double objf = st.solve_scaling.active ? st.solve_scaling.obj : 1.0;
    Vec ones;
    const Vec &d = column_factors_or_ones(column_units_, st.n, ones);
    Index factorizations = 0;
    std::optional<std::pair<Vec, Vec>> prices = detail::polish_stationarity_multipliers(
        {st.iterate.x, st.iterate.lambda_e, st.iterate.lambda_i, st.iterate.ev, kkt}, seam.lower(),
        seam.upper(), opts_.common.feasibility_tol, phase_.bound_tol, objf, d, opts_.common.threads,
        opts_.linear.dense_policy, &factorizations);
    st.record.out.counters.factorizations += factorizations;
    return prices;
}

bool SqpSolverImpl::hessian_free_certificate(SolveState &st, const MajorState &mj,
                                             AssemblyEvalSeam &seam, Vec &lambda_e, Vec &lambda_i,
                                             SqpKkt &kkt) {
    // Asked where H alone is not finite: the first-order test needs no second derivative.
    if (is_restoration_sub_driver_ || !mj.kkt.finite || !st.iterate.ev.all_finite ||
        !jacobian_values_finite(st.iterate.ev) || !st.subproblem.qp_built ||
        stored_values_finite(st.subproblem.qp.H) || !st.subproblem.qp.g.allFinite() ||
        !st.subproblem.qp.be.allFinite() || !st.subproblem.qp.bi.allFinite() ||
        !stored_values_finite(st.subproblem.qp.Ae) || !stored_values_finite(st.subproblem.qp.Ai)) {
        return false;
    }
    // No multiplier changes the feasibility, so it is asked before the work.
    const detail::FeasibilityGates gates = mj.feasibility_gates();
    if (!gates.within(opts_.common.feasibility_tol)) {
        return false;
    }
    if (opts_.common.max_factorizations &&
        st.record.out.counters.factorizations >= *opts_.common.max_factorizations) {
        return false;
    }
    ++st.record.out.counters.diagnostics.hessian_free_kkt_tests;
    const double objf = st.solve_scaling.active ? st.solve_scaling.obj : 1.0;
    Vec ones;
    const Vec &d = column_factors_or_ones(column_units_, st.n, ones);
    Index factorizations = 0;
    const auto measure = [&](const Vec &le, const Vec &li) {
        return measure_kkt(seam, st.iterate.ev, st.iterate.x, le, li);
    };
    auto cand = detail::hessian_free_multipliers(
        st.iterate.ev, st.iterate.x, seam.lower(), seam.upper(), opts_.common.feasibility_tol,
        phase_.bound_tol, objf, d, opts_.common.feasibility_tol, opts_.common.threads,
        opts_.linear.dense_policy, measure, &factorizations);
    st.record.out.counters.factorizations += factorizations;
    if (!cand) {
        return false;
    }
    SqpKkt k = measure(cand->first, cand->second);
    // The candidate has to pass the same tests as an iterate in test_convergence. Its feasibility
    // was read above, in both units.
    if (!k.finite || !convergence_conjuncts(k, gates)) {
        return false;
    }
    if (caller_units_differ(st) && !caller_optimal_verdict(st, seam, st.iterate.ev, st.iterate.x, k,
                                                           cand->first, cand->second, k.limits)
                                        .accepted()) {
        return false;
    }
    ++st.record.out.counters.diagnostics.hessian_free_certifications;
    lambda_e = std::move(cand->first);
    lambda_i = std::move(cand->second);
    kkt = std::move(k);
    return true;
}

// For the stationarity: the variable with the largest residual in the solver's units. Written in
// the caller's: its residual s_j, the size S_j of the terms summed there, and rho_j = gamma_k S_j +
// 2u sum_k |H_jk x_k|, what double precision resolves of them (the second term with an exact
// Hessian only).
std::string describe_failing_test(const FailingTest &in) {
    const SqpKkt &k = in.kkt;
    const ProblemScaling &sc = in.scaling;
    const double objf = sc.active ? sc.obj : 1.0;
    const Index n = in.x.size();
    const auto limit_words = [&](double limit) {
        if (!in.option_optimality_tol || *in.option_optimality_tol == limit) {
            return fmt::format("optimality_tol {:.3g}", limit);
        }
        return fmt::format("limit {:.3g} by the relative test, optimality_tol {:.3g}", limit,
                           *in.option_optimality_tol);
    };
    double tol = in.optimality_tol.stationarity;

    if (!stationarity_within(k, tol)) {
        Index worst = -1;
        double s_worst = -1.0;
        for (Index j = 0; j < n; ++j) {
            const double bound_tol =
                in.bound_tol.size() == 0 ? in.feasibility_tol : in.bound_tol(j);
            const bool at_lower = in.x(j) - in.lower(j) <= bound_tol;
            const bool at_upper = in.upper(j) - in.x(j) <= bound_tol;
            const double s = bound_stationarity(k.grad_lag(j), at_lower, at_upper);
            if (std::isfinite(s) && s > s_worst) {
                s_worst = s;
                worst = j;
            }
        }
        if (worst < 0) {
            return {};
        }
        double size = std::abs(in.ev.grad(worst));
        Index terms = 1;
        const auto add = [&](const SpMatRM &jac, const Vec &lambda) {
            for (Index i = 0; i < jac.outerSize(); ++i) {
                for (SpMatRM::InnerIterator it(jac, i); it; ++it) {
                    if (it.col() == worst && lambda(i) != 0.0) {
                        size += std::abs(it.value() * lambda(i));
                        ++terms;
                    }
                }
            }
        };
        add(in.ev.Je, in.lambda_e);
        add(in.ev.Ji, in.lambda_i);
        constexpr double u = 0x1p-53;
        const double ku = static_cast<double>(terms) * u;
        double rho = ku / (1.0 - ku) * size;
        if (in.hessian != nullptr) {
            double hx = 0.0; // the upper triangle
            for (Index i = 0; i < in.hessian->outerSize(); ++i) {
                for (SpMatRM::InnerIterator it(*in.hessian, i); it; ++it) {
                    if (it.row() == worst) {
                        hx += std::abs(it.value() * in.x(it.col()));
                    } else if (it.col() == worst) {
                        hx += std::abs(it.value() * in.x(it.row()));
                    }
                }
            }
            rho += 2.0 * u * hx;
        }
        const double unit = objf * in.d(worst);
        const double s = s_worst / unit;
        std::string out = fmt::format("the stationarity of variable {} is {:.3g} ({})", worst, s,
                                      limit_words(tol));
        if (std::isfinite(size / unit)) {
            out += fmt::format(", a sum of terms of size {:.3g}", size / unit);
        }
        rho /= unit;
        if (std::isfinite(rho)) {
            out += fmt::format("; double precision resolves about {:.3g} there", rho);
            if (rho >= s) {
                out += ", so it cannot be decided at this scale: rescale the objective or raise "
                       "optimality_tol";
            }
        }
        return out;
    }

    // The rows and bounds, each violation in the caller's units.
    const auto row_factor = [&](const Vec &factors, Index i) {
        return sc.active ? factors(i) : 1.0;
    };
    double worst = 0.0;
    std::string what;
    // Of the named row, how much the rounding of the variables can change its value (row_rounding),
    // in the caller's units. Terms that the Jacobian does not show are not in it.
    double rho = 0.0;
    const auto offer = [&](double value, const char *kind, Index i) {
        if (std::isfinite(value) && value > worst) {
            worst = value;
            what = fmt::format("{} {}", kind, i);
            rho = 0.0;
            return true;
        }
        return false;
    };
    const Vec size = in.x.cwiseAbs();
    for (Index i = 0; i < in.ev.ce.size(); ++i) {
        const double r = row_factor(sc.eq_rows, i);
        if (offer(std::abs(in.ev.ce(i)) / r, "equality row", i)) {
            rho = detail::row_rounding(in.ev.Je, i, size) / r;
        }
    }
    for (Index i = 0; i < in.ev.ci.size(); ++i) {
        const double r = row_factor(sc.ineq_rows, i);
        if (offer(in.ev.ci(i) / r, "inequality row", i)) {
            rho = detail::row_rounding(in.ev.Ji, i, size) / r;
        }
    }
    for (Index j = 0; j < n; ++j) {
        offer(std::max(in.lower(j) - in.x(j), in.x(j) - in.upper(j)) * in.d(j),
              "the bounds of variable", j);
    }
    if (worst > in.feasibility_tol) {
        std::string out = fmt::format("{} is violated by {:.3g} (feasibility_tol {:.3g})", what,
                                      worst, in.feasibility_tol);
        if (rho > 0.0 && std::isfinite(rho)) {
            out += fmt::format(
                "; the rounding of the variables alone can change it by about {:.3g}", rho);
            if (rho >= worst) {
                out += ", so it cannot be decided at this scale: rescale the row or raise "
                       "feasibility_tol";
            }
        }
        return out;
    }
    worst = 0.0;
    what.clear();
    for (Index i = 0; i < in.ev.ci.size(); ++i) {
        offer(std::abs(in.lambda_i(i)) * std::max(0.0, -in.ev.ci(i)) / objf, "inequality row", i);
    }
    for (Index j = 0; j < k.bound_products.size(); ++j) {
        offer(k.bound_products(j) / objf, "a bound of variable", j);
    }
    tol = in.optimality_tol.complementarity;
    if (!(k.complementarity <= tol)) {
        return what.empty() ? std::string()
                            : fmt::format("the price times the slack of {} is {:.3g} ({})", what,
                                          worst, limit_words(tol));
    }
    worst = 0.0;
    what.clear();
    for (Index i = 0; i < in.ev.ci.size(); ++i) {
        offer(-in.lambda_i(i) * row_factor(sc.ineq_rows, i) / objf, "inequality row", i);
    }
    return what.empty()
               ? std::string()
               : fmt::format("the multiplier of {} has the wrong sign, {:.3g}", what, -worst);
}

std::string SqpSolverImpl::describe_failing_test(const SolveState &st, const MajorState &mj,
                                                 const AssemblyEvalSeam &seam) const {
    Vec ones;
    return detail::describe_failing_test(
        {.kkt = mj.kkt,
         .ev = st.iterate.ev,
         .x = st.iterate.x,
         .lambda_e = st.iterate.lambda_e,
         .lambda_i = st.iterate.lambda_i,
         .lower = seam.lower(),
         .upper = seam.upper(),
         .d = column_factors_or_ones(column_units_, st.n, ones),
         .bound_tol = phase_.bound_tol,
         .scaling = st.solve_scaling,
         .hessian = st.subproblem.quasi_newton.model ? nullptr : &st.subproblem.qp.H,
         .optimality_tol = mj.kkt.limits,
         .option_optimality_tol = opts_.common.optimality_tol,
         .feasibility_tol = opts_.common.feasibility_tol});
}

SqpSolverImpl::MajorOutcome SqpSolverImpl::end_major_at_optimal_end(SolveState &st, MajorState &mj,
                                                                    detail::EndWord word) {
    if (!st.end_check.open) {
        kernel_counts_.end.word = word;
        put_back_end(st, mj, std::move(*st.end_check.here));
        st.end_check.here.reset();
    }
    push_history(st, mj, mj.row);
    return MajorOutcome::kFinishCurrent;
}

bool SqpSolverImpl::end_is_checked() const noexcept {
    return kernel_alone() && !is_restoration_sub_driver_ &&
           opts_.hessian_mode == SqpHessianMode::kExact;
}

detail::EndWord SqpSolverImpl::ask_at_end(SolveState &st, MajorState &mj,
                                          const AssemblyEvalSeam &seam) {
    using detail::EndWord;
    using detail::kernel::DescentSearch;
    detail::EndCheckCounts &count = kernel_counts_.end;
    // A diagonal H without a negative entry has no negative curvature, so there is nothing to ask.
    // The caller's declaration that H is convex does not count. With a negative inequality
    // multiplier it is asked all the same: `finish` sets that one to 0, and the Hessian with the
    // returned multipliers is another one.
    if ((st.iterate.lambda_i.array() >= 0.0).all() &&
        detail::hessian_is_nonneg_diagonal(st.subproblem.qp.H)) {
        ++count.convex;
        return EndWord::kDiagonalNotAsked;
    }
    detail::KernelQpAdapter &kernel = main_kernel();
    const detail::QpInexactBounds bounds = main_kernel_bounds();
    const double radius = st.end_check.open ? st.iterate.delta : opts_.trust_region_initial;
    // The active set of the last answer can hide the way down, so no inequality row is named. The
    // list of bounds stays empty: with one the start could be taken for that answer's own
    // (KernelQpAdapter). A start is given at all because the kernel then holds the equality rows
    // from the beginning. Further below, `use_declaration` is off: a declared convexity would
    // answer the question unasked.
    QpSolution no_side;
    no_side.x = Vec::Zero(st.n);
    no_side.ineq_active.assign(static_cast<std::size_t>(st.subproblem.qp.mi()), false);
    tag_qp_dump(*engine_, is_restoration_sub_driver_, mj.row.trial, "end");
    detail::KernelQpAnswer a =
        detail::inner_kernel(detail::InnerPlace::kKernel, &inner_failures_, kernel, [&] {
            return solve_and_dump(
                kernel, *engine_,
                {.qp = st.subproblem.qp,
                 .seed = &no_side,
                 .radius = std::min(radius, opts_.qp.trust_region_radius),
                 .stop = qp_stop_,
                 .deadline = st.limits.kernel_deadline,
                 .inexact = &bounds,
                 .nlp_feasibility_tol = opts_.common.feasibility_tol,
                 .use_declaration = false,
                 .row_limit = detail::qp_row_limit({st.subproblem.qp, st.iterate.x,
                                                    std::min(radius, opts_.qp.trust_region_radius),
                                                    st.solve_scaling, opts_.common.feasibility_tol,
                                                    opts_.qp.feasibility_tol}),
                 .cap_prices = true});
        });
    ++count.asked;
    count.iterations += a.iterations;
    count.factorizations += a.factorizations;
    const auto ends = [&](EndWord word) { // the step is not used, and its work is counted here
        st.record.out.counters.qp_minor_iters += a.iterations;
        st.record.out.counters.factorizations += a.factorizations;
        return word;
    };
    const EndWord unverified =
        a.search == DescentSearch::kSeenNotMade || a.search == DescentSearch::kGivenBack
            ? EndWord::kWayDownLeft
            : EndWord::kNotVerified;
    QpSolution &qs = a.solution;
    if (!a.usable() || admit_qp_answer(*engine_, st.subproblem.qp, qs) ||
        (qs.status != QpStatus::kOptimal && qs.status != QpStatus::kInexact)) {
        return ends(unverified);
    }
    Vec d = qs.x;
    Vec x_trial;
    (void)detail::project_step_onto_box(st.iterate.x, seam.lower(), seam.upper(), d, x_trial);
    const double length = d.size() > 0 ? d.lpNorm<Eigen::Infinity>() : 0.0;
    const bool zero = !region_limited_after_pins(qs, st.subproblem.step_limit_sides) &&
                      length <= qp_no_motion_tol(opts_.qp.feasibility_tol, length);
    // In the units of the solve; H is stored as its upper triangle.
    const double excess =
        zero ? 0.0
             : detail::curvature_excess({st.iterate.ev, st.subproblem.qp.H, st.iterate.x,
                                         st.iterate.lambda_e, st.iterate.lambda_i, mj.kkt.z,
                                         seam.lower(), seam.upper(), d});
    if (!detail::falls_by_curvature(excess, st.iterate.ev.f)) {
        // Along a variable that the subproblem does not see, nothing is known: -x^4 is in no term
        // of it at its maximum.
        if (qs.status != QpStatus::kOptimal || std::isnan(excess) || a.columns_aside > 0) {
            return ends(unverified);
        }
        ++count.passed;
        count.passed_with_step += length > 0.0 ? 1 : 0;
        count.unproved =
            a.report == detail::cert::SecondOrder::kIndicated && !opts_.qp.hessian_known_convex;
        return ends(EndWord::kQpPassed);
    }
    if (!st.end_check.open && st.end_check.left &&
        !detail::may_leave_again(st.iterate.ev.f, *st.end_check.left)) {
        ++count.withheld;
        return ends(EndWord::kWayDownLeft);
    }
    // From here on the answer is an ordinary one, and its work is counted with it.
    detail::resolve_qp_inexact(qs, bounds, detail::QpInexactSite::kMain, st.record.out.counters);
    ++count.trials;
    mj.qs = std::move(qs);
    mj.fall_since_left = a.fall_since_left;
    mj.row.kernel_step = true;
    mj.converged = false;
    engine_->invalidate_hot_state();
    if (!st.end_check.open) {
        st.end_check.kept = std::move(st.end_check.here);
        st.end_check.open = true;
        st.end_check.at_floor = false;
        st.end_check.since = {};
    }
    st.end_check.here.reset();
    st.iterate.delta = radius;
    mj.row.tr_radius = radius;
    if (st.globalization.full_step_funnel != nullptr) {
        // The full-step mode takes steps unjudged, and this one is to be judged.
        st.globalization.strategy->resume_from_restoration(
            std::min(mj.row.violation_l1, st.globalization.full_step_funnel->width()));
        st.globalization.full_step_funnel = nullptr;
    }
    return EndWord::kGoesOn;
}

void SqpSolverImpl::keep_end(SolveState &st, const MajorState &mj) const {
    KeptEnd &end = st.end_check.here.emplace();
    end.x = st.iterate.x;
    end.lambda_e = st.iterate.lambda_e;
    end.lambda_i = st.iterate.lambda_i;
    end.ev = st.iterate.ev;
    end.kkt = mj.kkt;
    end.row = mj.row;
    end.seed = st.subproblem.seed;
    end.have_seed = st.subproblem.have_seed;
    end.qp = std::move(st.subproblem.qp);
    st.subproblem.subproblem_is_stale = true; // taken away, so it is built anew
    end.qp_built = st.subproblem.qp_built;
    end.delta = st.iterate.delta;
    end.last_dual_mu = st.record.last_dual_mu;
    if (const auto *funnel =
            dynamic_cast<const FunnelStrategy *>(st.globalization.strategy.get())) {
        end.funnel = *funnel;
    }
    end.infeasibility_second_order = st.record.out.infeasibility_second_order;
    end.moved_onto_bounds = st.iterate.moved_onto_bounds;
}

void SqpSolverImpl::put_back_end(SolveState &st, MajorState &mj, KeptEnd &&end) {
    st.iterate.x = std::move(end.x);
    st.iterate.lambda_e = std::move(end.lambda_e);
    st.iterate.lambda_i = std::move(end.lambda_i);
    st.iterate.ev = std::move(end.ev);
    mj.kkt = std::move(end.kkt);
    mj.row = std::move(end.row);
    mj.converged = true;
    mj.interrupted_exit = false;
    mj.token_exit = false;
    st.subproblem.seed = std::move(end.seed);
    st.subproblem.have_seed = end.have_seed;
    st.subproblem.qp = std::move(end.qp);
    st.subproblem.qp_built = end.qp_built;
    st.iterate.delta = end.delta;
    st.record.last_dual_mu = end.last_dual_mu;
    if (auto *funnel = dynamic_cast<FunnelStrategy *>(st.globalization.strategy.get());
        funnel && end.funnel) {
        *funnel = *end.funnel;
    }
    st.record.out.infeasibility_second_order = end.infeasibility_second_order;
    st.iterate.moved_onto_bounds = end.moved_onto_bounds;
    put_back_row_values(st.iterate);
}

void SqpSolverImpl::put_back_row_values(const IterateState &iterate) const {
    if (callback_rows_ != nullptr && iterate.ev.rows.size() > 0) {
        detail::ProblemAccess::put_back_row_values(*callback_rows_, iterate.x, iterate.ev.rows);
    }
}

void SqpSolverImpl::mark_lower_feasible_point(SolveState &st, MajorState &mj) {
    if (st.end_check.kept && !st.end_check.open) {
        st.end_check.since.lower_point =
            st.end_check.since.lower_point ||
            (mj.feasibility_gates().within(opts_.common.feasibility_tol) &&
             detail::may_leave_again(st.iterate.ev.f, *st.end_check.left));
    }
}

bool new_end_is_returned(double f, bool found_nothing, double moves, double kept_f,
                         double kept_moves) {
    const double allowed = std::min(moves, kept_moves); // nothing is allowed if this is not finite
    return f < kept_f || (found_nothing && std::isfinite(allowed) && f - kept_f <= allowed);
}

double SqpSolverImpl::feasibility_moves_f(const SolveState &st, const Vec &lambda_e,
                                          const Vec &lambda_i, const Vec &z) const {
    const detail::ProblemScaling &sc = st.solve_scaling;
    const auto sum = [](const Vec &v, const Vec *factors) {
        return factors != nullptr ? v.cwiseAbs().dot(*factors) : v.lpNorm<1>();
    };
    const double rows = sum(lambda_e, sc.active ? &sc.eq_rows : nullptr) +
                        sum(lambda_i, sc.active ? &sc.ineq_rows : nullptr);
    const double bounds =
        column_units_ != nullptr ? z.cwiseAbs().cwiseQuotient(*column_units_).sum() : z.lpNorm<1>();
    return opts_.common.feasibility_tol * (rows + bounds);
}

// What ends the solve without an answer.

std::optional<SqpSolverImpl::MajorOutcome>
SqpSolverImpl::exit_at_test_or_limit(SolveState &st, MajorState &mj, AssemblyEvalSeam &seam,
                                     Index iter, const SolveBudget &budget) {
    // The limits and stops, read before the next subproblem is built. None of them takes the answer
    // from a point that has passed the test.
    const auto minors_spent = [&] {
        return budget.max_minor_iterations && st.record.out.counters.qp_minor_iters +
                                                      st.limits.ssn_budget_charge +
                                                      st.limits.ipqp_budget_charge >=
                                                  *budget.max_minor_iterations;
    };
    const bool probe_exhausted = !mj.converged && minors_spent();
    const auto work_spent = [&] {
        return opts_.common.max_factorizations &&
               st.record.out.counters.factorizations >= *opts_.common.max_factorizations;
    };
    const bool work_exhausted = !mj.converged && work_spent();
    // Of a restoration phase only (PhaseInputs::stall).
    const bool stall_exhausted = !mj.converged && !work_exhausted && mj.resto_stalled;
    const auto time_spent = [&] {
        return opts_.common.time_limit_seconds &&
               seconds_since(st.limits.limit_clock_start) >= *opts_.common.time_limit_seconds;
    };
    const bool time_exhausted = !mj.converged && time_spent();
    const bool token_stop = !mj.converged && !st.limits.interrupted && budget.stop.stop_requested();
    const bool guard_stall_exhausted = !mj.converged && mj.guard_stalled;
    const bool no_limit_hit =
        !st.limits.interrupted && !token_stop && !probe_exhausted && !work_exhausted &&
        !stall_exhausted && !time_exhausted && !guard_stall_exhausted &&
        iter + st.record.out.counters.restoration_iters < st.limits.eff_max_iter;
    // Costs an evaluation, so it comes after the limits.
    if (!mj.converged && no_limit_hit && try_move_onto_bounds(st, mj, seam)) {
        measure_iterate(st, mj, seam);
        mark_lower_feasible_point(st, mj); // x is another one
        mj.converged = true;
    }
    if (!mj.converged && no_limit_hit && st.iterate.x_stood && fit_standing_prices(st, mj, seam)) {
        measure_iterate(st, mj, seam);
        mj.converged = true;
    }
    // The check of an optimal end (ask_at_end) solves a subproblem. So the limits and stops count
    // here although the test has passed: with one reached the end stands unchecked. Where ends are
    // not checked (end_is_checked), a way down that is already known is still followed up with a
    // subproblem (IterateState::way_down_here).
    const auto may_ask = [&] {
        return !st.limits.interrupted && !budget.stop.stop_requested() && !minors_spent() &&
               !work_spent() && !time_spent() &&
               iter + st.record.out.counters.restoration_iters < st.limits.eff_max_iter;
    };
    if (mj.converged && end_is_checked()) {
        kernel_counts_.end.word =
            st.end_check.open ? detail::EndWord::kWayDownLeft : detail::EndWord::kNotVerified;
        mj.is_end_check = !(st.end_check.open && st.end_check.at_floor) && may_ask();
    } else if (mj.converged && st.iterate.way_down_here && !shrink_hits_floor(st.iterate.delta) &&
               may_ask()) {
        mj.converged = false;
        mj.passed_before_asking = true;
    }
    if ((mj.converged && !mj.is_end_check) || st.limits.interrupted || token_stop ||
        probe_exhausted || work_exhausted || stall_exhausted || time_exhausted ||
        guard_stall_exhausted ||
        iter + st.record.out.counters.restoration_iters >= st.limits.eff_max_iter) {
        if ((st.limits.interrupted || token_stop) && !mj.converged) {
            return end_major_on_stop(st, mj, token_stop);
        }
        mj.interrupted_exit = false;
        mj.token_exit = false;
        push_history(st, mj, mj.row);
        if (probe_exhausted) {
            // Both this limit and that of factorizations end as `kWorkLimit`; the counter tells
            // them apart.
            st.record.out.counters.diagnostics.probe_budget_stops = 1;
        }
        if (!mj.converged) {
            if (probe_exhausted || work_exhausted) {
                st.limits.limit_exit = SolveStatus::kWorkLimit;
            } else if (stall_exhausted) {
                st.limits.limit_exit = SolveStatus::kWorkLimit;
                phase_.stall_fired = true;
            } else if (time_exhausted) {
                st.limits.limit_exit = SolveStatus::kTimeLimit;
            } else if (guard_stall_exhausted) {
                st.limits.limit_exit = SolveStatus::kStalled;
            }
        }
        // Not after SolveBudget::max_minor_iterations (see ReturnBest::kOnLimit), and not after the
        // stall in the caller's units, whose message speaks of the current point.
        if (!mj.converged && !probe_exhausted && !guard_stall_exhausted &&
            returns_best_point(st, mj,
                               st.limits.limit_exit != SolveStatus::kOptimal
                                   ? st.limits.limit_exit
                                   : SolveStatus::kIterationLimit)) {
            return MajorOutcome::kFinishBudgetBest;
        }
        return MajorOutcome::kFinishCurrent;
    }
    return std::nullopt;
}

std::optional<SqpSolverImpl::MajorOutcome>
SqpSolverImpl::end_major_if_stopped_in_qp(SolveState &st, MajorState &mj, Index iter,
                                          const std::optional<SqpMajorRow> &row_at_xk) {
    if (detail::stop_flag_set(qp_stop_)) [[unlikely]] {
        return end_major_on_stopped_qp(st, mj, iter, row_at_xk, true);
    }
    if (deadline_passed(st.limits.kernel_deadline))
        return end_major_on_stopped_qp(st, mj, iter, row_at_xk, true, true);
    return std::nullopt;
}

SqpSolverImpl::MajorOutcome
SqpSolverImpl::end_major_on_stopped_qp(SolveState &st, MajorState &mj, Index iter,
                                       const std::optional<SqpMajorRow> &row_at_xk, bool counted,
                                       bool time) {
    st.record.out.counters.major_iters = iter;
    if (counted && st.globalization.full_step_funnel != nullptr) {
        --st.record.out.counters.diagnostics.full_step_majors;
    }
    mj.row = *row_at_xk;
    mj.row_qp_mode = trace_mode_of(opts_.qp_mode);
    if (!time)
        return end_major_on_stop(st, mj, !st.limits.interrupted);
    st.limits.limit_exit = SolveStatus::kTimeLimit;
    push_history(st, mj, mj.row);
    return returns_best_point(st, mj, st.limits.limit_exit) ? MajorOutcome::kFinishBudgetBest
                                                            : MajorOutcome::kFinishCurrent;
}

// Set before the row is pushed: the callback of that row can ask for a stop too.
SqpSolverImpl::MajorOutcome SqpSolverImpl::end_major_on_stop(SolveState &st, MajorState &mj,
                                                             bool token) {
    mj.interrupted_exit = true;
    mj.token_exit = token;
    push_history(st, mj, mj.row);
    return MajorOutcome::kFinishCurrent;
}

SqpSolverImpl::MajorOutcome
SqpSolverImpl::end_major_on_repeated_subproblem(SolveState &st, MajorState &mj,
                                                const AssemblyEvalSeam &seam) {
    // A restoration phase that passes the convergence test here, and that the relative end test has
    // refused to end (phase_may_end_here), gets no further: it ends as converged. The solve around
    // it asks that test again.
    if (phase_.wrapper != nullptr && st.as_restoration.end_refusals > 0 &&
        convergence_conjuncts(mj.kkt, mj.feasibility_gates())) {
        mj.converged = true;
        push_history(st, mj, mj.row);
        return MajorOutcome::kFinishCurrent;
    }
    mj.repeated_qp = true;
    st.limits.exit_detail = "the same QP subproblem came up again with no step judged since, also "
                            "after one was solved with nothing kept from earlier subproblems";
    // The restoration's own problem has other variables, rows and units than the caller's.
    const std::string fails =
        is_restoration_sub_driver_ ? std::string() : describe_failing_test(st, mj, seam);
    if (!fails.empty()) {
        st.limits.exit_detail += ": " + fails;
    }
    st.limits.limit_exit = SolveStatus::kStalled;
    ++counter_on_use(st.record.out.counters.diagnostics.experimental,
                     detail::kExpSlotSqpRepeatedQpEnds);
    push_history(st, mj, mj.row);
    return returns_best_point(st, mj, st.limits.limit_exit) ? MajorOutcome::kFinishBudgetBest
                                                            : MajorOutcome::kFinishCurrent;
}

bool SqpSolverImpl::trust_region_floor_exit(const MajorState &mj, double f, double pred) const {
    return detail::trust_region_floor_exit_applies(
        mj.feasibility_gates().within(opts_.common.feasibility_tol), f, pred);
}

bool trust_region_floor_exit_applies(bool feasible, double f, double pred) {
    // A NaN in `pred` must refuse this end.
    return feasible && pred <= kNoiseFloorFactor * std::numeric_limits<double>::epsilon() *
                                   std::max(1.0, std::abs(f));
}

SqpSolverImpl::MajorOutcome SqpSolverImpl::end_major_at_nonfinite_point(SolveState &st,
                                                                        MajorState &mj,
                                                                        AssemblyEvalSeam &seam,
                                                                        Index iter) {
    st.limits.exit_reason =
        at_start_point(st) ? StopReason::kNonFiniteStart : StopReason::kNonFiniteIterate;
    st.limits.exit_detail = describe_nonfinite_point(st, iter);
    st.iterate.derivative_failure.clear();
    push_history(st, mj, mj.row);
    // An objective that was read at this point is reported, on a scaled solve too. If the best
    // point is returned instead, finish_best resets this.
    missing_at_return_ = MissingValues{true, !std::isfinite(st.iterate.ev.f), true};
    st.record.out.status = SolveStatus::kNumericalError;
    st.record.out.x = st.iterate.x;
    detail::engine_rows(st.record.out).lambda_e = Vec::Zero(seam.me());
    detail::engine_rows(st.record.out).lambda_i = Vec::Zero(seam.mi());
    st.record.out.z = Vec::Zero(st.n);
    // This end does not go through `finish`, so the objective is brought into the caller's units
    // here and the scaling report is written here. The multipliers are 0 in any units. An infinite
    // objective counts as not evaluated.
    st.record.out.f = missing_at_return_.f      ? std::numeric_limits<double>::quiet_NaN()
                      : st.solve_scaling.active ? st.iterate.ev.f / st.solve_scaling.obj
                                                : st.iterate.ev.f;
    record_scaling_report(st.record.out, st.solve_scaling, mj.kkt);
    // The residuals are NaN (`mj.kkt` is not finite here). A 0 would read as converged.
    record_terminal_kkt(st.record.out, mj.kkt);
    // Without `probe_ev` `sqp_warm_start` is not valid: a later solve that is given it does not
    // start from this point (warm_ingest_allowed). The values are filled in for a caller who wants
    // to look at them.
    st.record.out.sqp_warm_start = detail::SqpWarmAccess::wrap(make_warm_start(
        seam, /*activity=*/nullptr, st.subproblem.qp,
        /*qp_built=*/st.subproblem.qp_built, /*probe_ev=*/nullptr,
        /*probe_x=*/nullptr, st.iterate.delta, st.record.last_dual_mu,
        opts_.qp.primal_regularization, st.globalization.strategy.get(), engine_->hot_state()));
    detail::SqpWarmState &native =
        detail::SqpWarmAccess::mutable_state(st.record.out.sqp_warm_start);
    native.x = st.record.out.x;
    native.lambda_e = detail::engine_rows(st.record.out).lambda_e;
    native.lambda_i = detail::engine_rows(st.record.out).lambda_i;
    native.z = st.record.out.z;
    if (st.solve_scaling.active) {
        // As in `finish`, though this warm start is not valid.
        drop_scaled_space_state(native);
    }
    return MajorOutcome::kFinishManual;
}

// A row of the history tells of the attempt that led to its point (PushedRow), so an attempt that
// ends the solve would stand in none. It gets a row of its own, at the same point. The end is
// decided already: a stop that the callback asks for at this second row is dropped.
SqpSolverImpl::MajorOutcome SqpSolverImpl::record_final_attempt(SolveState &st, MajorState &mj,
                                                                MajorOutcome outcome) {
    push_history(st, mj, mj.row);
    const bool interrupted = st.limits.interrupted;
    push_history(st, mj, mj.row);
    ++st.record.terminal_rows;
    st.limits.interrupted = interrupted;
    return outcome;
}

std::string SqpSolverImpl::point_name(const SolveState &st, Index iter, bool moved) const {
    if (!at_start_point(st)) {
        return fmt::format(" at major {}", iter);
    }
    return moved ? " at the start point, moved onto its bounds" : " at the start point";
}

std::string SqpSolverImpl::describe_nonfinite_point(const SolveState &st, Index iter,
                                                    bool moved) const {
    const std::string where = point_name(st, iter, moved);
    if (!st.iterate.derivative_failure.empty()) {
        return st.iterate.derivative_failure + where;
    }
    if (!st.iterate.ev.all_finite || !jacobian_values_finite(st.iterate.ev)) {
        return std::string("non-finite ") + nonfinite_value_name(st.iterate.ev) + where;
    }
    if (st.subproblem.qp_built && !subproblem_data_finite(st.subproblem.qp)) {
        return std::string("non-finite ") + nonfinite_subproblem_name(st.subproblem.qp) + where;
    }
    if (st.subproblem.qp_built && !subproblem_box_legal(st.subproblem.qp)) {
        return std::string("a variable bound shifted by the iterate overflows") + where;
    }
    return std::string("non-finite Lagrangian gradient") + where;
}

bool SqpSolverImpl::at_start_point(const SolveState &st) const { return st.iterate.at_start; }

// What is returned.

std::optional<SqpResult> SqpSolverImpl::end_at_kept_point(SolveState &st, MajorState &mj,
                                                          AssemblyEvalSeam &seam, Index iter,
                                                          MajorOutcome outcome) {
    if (st.end_check.kept && outcome != MajorOutcome::kContinue &&
        outcome != MajorOutcome::kCommitAccepted) {
        const bool ended = outcome == MajorOutcome::kFinishCurrent && mj.converged;
        const KeptEnd &kept = *st.end_check.kept;
        const bool stands =
            ended
                ? !detail::new_end_is_returned(
                      mj.row.f, detail::nothing_found(kernel_counts_.end.word),
                      feasibility_moves_f(st, st.iterate.lambda_e, st.iterate.lambda_i, mj.kkt.z),
                      kept.row.f, feasibility_moves_f(st, kept.lambda_e, kept.lambda_i, kept.kkt.z))
                : !st.end_check.since.lower_point;
        if (stands) {
            return finish_kept(st, mj, seam, iter);
        }
        record_optimum_not_returned(st);
    }
    return std::nullopt;
}

std::optional<SqpResult> SqpSolverImpl::end_after_commit_stop(SolveState &st, MajorState &mj,
                                                              AssemblyEvalSeam &seam,
                                                              const SolveBudget &budget,
                                                              Index iter) {
    // The row of the accepted step is pushed and its event was sent, but x has not moved. A stop is
    // honoured here: the solve ends at the point of that row, without the step.
    if (st.limits.interrupted || budget.stop.stop_requested()) {
        mj.interrupted_exit = true;
        mj.token_exit = !st.limits.interrupted;
        check_major_pushed_once(st.record, iter);
        // The step is not taken, so the funnel width and the counters of its acceptance go back.
        if (auto *funnel = dynamic_cast<FunnelStrategy *>(st.globalization.strategy.get())) {
            funnel->retract_last_judgement();
        }
        if (mj.failure_step) {
            --st.record.out.counters.diagnostics.qp_failure_steps_accepted;
            kernel_counts_.last_points_accepted -= mj.kernel_failed ? 1 : 0;
        }
        if (mj.soc_applied) {
            --st.record.out.counters.diagnostics.soc_applied;
        }
        if (st.end_check.kept) {
            if (!st.end_check.since.lower_point) {
                return finish_kept(st, mj, seam, iter);
            }
            record_optimum_not_returned(st);
        }
        // x has passed the convergence test if this iteration was only to follow a way down from it
        // (MajorState::passed_before_asking): the stop does not take that answer away.
        const bool passed = mj.passed_before_asking;
        kernel_counts_.way_down_refused = passed && st.iterate.way_down_here;
        publish_stop_at(iter, passed ? StopReason::kNone : interrupt_reason(mj),
                        passed && st.iterate.moved_onto_bounds ? kMovedOntoBoundsNote
                                                               : std::string());
        if (!passed && returns_best_point(st, mj, SolveStatus::kInterrupted)) {
            return finish_best(st, mj, seam, SolveStatus::kInterrupted);
        }
        if (passed) {
            put_back_row_values(st.iterate);
        }
        return finish_here(st, mj, seam,
                           passed ? SolveStatus::kOptimal : SolveStatus::kInterrupted);
    }
    return std::nullopt;
}

SqpResult SqpSolverImpl::end_at_current_point(SolveState &st, MajorState &mj,
                                              AssemblyEvalSeam &seam, Index iter) {
    check_major_pushed_once(st.record, iter);
    // If the check at the end has given an answer, that one is reported.
    kernel_counts_.way_down_refused = mj.converged && st.iterate.way_down_here &&
                                      !detail::nothing_found(kernel_counts_.end.word) &&
                                      kernel_counts_.end.word != detail::EndWord::kWayDownLeft;
    if (mj.converged) {
        put_back_row_values(st.iterate);
    }
    {
        const bool guard_stall = !mj.converged && !mj.interrupted_exit && !mj.repeated_qp &&
                                 st.limits.limit_exit == SolveStatus::kStalled;
        std::string guard_detail;
        if (mj.converged && st.iterate.moved_onto_bounds) {
            guard_detail = kMovedOntoBoundsNote;
        }
        if (mj.repeated_qp && !mj.converged) {
            guard_detail = st.limits.exit_detail;
        }
        if (guard_stall) {
            const char *stationarity = "a stationarity component stayed above "
                                       "optimality_tol";
            const char *complementarity = "the complementarity stayed above optimality_tol";
            guard_detail = mj.guard_stall_stationarity && mj.guard_stall_complementarity
                               ? fmt::format("{}, and {}", stationarity, complementarity)
                           : mj.guard_stall_complementarity ? std::string(complementarity)
                                                            : std::string(stationarity);
        }
        // At the iteration limit after a refusal by a row or bound: what fails.
        if (!mj.converged && !mj.interrupted_exit && !mj.repeated_qp && mj.refused_by_row &&
            st.limits.limit_exit == SolveStatus::kOptimal && !is_restoration_sub_driver_) {
            guard_detail = describe_failing_test(st, mj, seam);
        }
        publish_stop_at(iter,
                        !mj.converged && mj.interrupted_exit ? interrupt_reason(mj)
                        : guard_stall ? StopReason::kCallerStationarityStalled
                                      : StopReason::kNone,
                        std::move(guard_detail));
    }
    if (!mj.converged && mj.interrupted_exit &&
        returns_best_point(st, mj, SolveStatus::kInterrupted)) {
        return finish_best(st, mj, seam, SolveStatus::kInterrupted);
    }
    return finish_here(st, mj, seam,
                       mj.converged          ? SolveStatus::kOptimal
                       : mj.interrupted_exit ? SolveStatus::kInterrupted
                       : st.limits.limit_exit != SolveStatus::kOptimal
                           ? st.limits.limit_exit
                           : SolveStatus::kIterationLimit);
}

SqpResult SqpSolverImpl::end_at_best_point(SolveState &st, MajorState &mj, AssemblyEvalSeam &seam,
                                           Index iter) {
    check_major_pushed_once(st.record, iter);
    if (mj.repeated_qp) {
        publish_stop_at(iter, StopReason::kNone, st.limits.exit_detail);
    }
    return finish_best(st, mj, seam,
                       st.limits.limit_exit != SolveStatus::kOptimal
                           ? st.limits.limit_exit
                           : SolveStatus::kIterationLimit);
}

SqpResult SqpSolverImpl::end_at_nonfinite_point(SolveState &st, MajorState &mj,
                                                AssemblyEvalSeam &seam, Index iter) {
    publish_stop_at(iter, st.limits.exit_reason, st.limits.exit_detail);
    check_major_pushed_once(st.record, iter);
    if (returns_best_point(st, mj, st.record.out.status)) {
        return finish_best(st, mj, seam, st.record.out.status, false);
    }
    attach_best_iterate(st.record, st.record.out.status, st.record.out);
    // Not a local variable: without std::move this would be a copy.
    return std::move(st.record.out);
}

SqpResult SqpSolverImpl::end_on_qp_failure(SolveState &st, MajorState &mj, AssemblyEvalSeam &seam,
                                           Index iter) {
    // A last subproblem that ran into its iteration limit is no arithmetic failure. Not in a
    // restoration phase: the solve around it reads the status.
    const bool minor_cap_exit = !is_restoration_sub_driver_ &&
                                st.limits.exit_reason == StopReason::kNone &&
                                mj.qs.status == QpStatus::kIterationLimit;
    const bool floor_exit = st.limits.exit_reason == StopReason::kTrustRegionFloor;
    const SolveStatus qp_exit_status =
        (minor_cap_exit || floor_exit) ? SolveStatus::kStalled : map_status(mj.qs.status);
    publish_stop_at(iter,
                    st.limits.exit_reason != StopReason::kNone ? st.limits.exit_reason
                    : minor_cap_exit ? StopReason::kSubproblemIterationLimit
                                     : StopReason::kSubproblemFailure,
                    st.limits.exit_detail);
    check_major_pushed_once(st.record, iter);
    if (returns_best_point(st, mj, qp_exit_status)) {
        return finish_best(st, mj, seam, qp_exit_status, false);
    }
    const bool nonfinite_exit = st.limits.exit_reason == StopReason::kNonFiniteStart ||
                                st.limits.exit_reason == StopReason::kNonFiniteIterate;
    // The Hessian alone may have failed: the point is then still measurable.
    if (!mj.kkt.finite || !jacobian_values_finite(st.iterate.ev)) {
        missing_at_return_ = MissingValues{true, !std::isfinite(st.iterate.ev.f), true};
    }
    // Where the derivatives or the subproblem are not finite, the multipliers are no evidence.
    if (nonfinite_exit) {
        st.iterate.lambda_e.setZero();
        st.iterate.lambda_i.setZero();
    }
    SqpResult finished =
        finish(st, seam, std::move(st.record.out), qp_exit_status, st.iterate.x,
               st.iterate.lambda_e, st.iterate.lambda_i, mj.kkt, mj.row.f,
               make_warm_start(seam, &mj.qs, st.subproblem.qp, st.subproblem.qp_built,
                               &st.iterate.ev, &st.iterate.x, st.iterate.delta,
                               st.record.last_dual_mu, opts_.qp.primal_regularization,
                               st.globalization.strategy.get(), engine_->hot_state()),
               // Where the multipliers were cleared, `mj.kkt` belongs to the old ones: stationarity
               // and complementarity are then left out.
               stash_declared_diagnostics(st.iterate.ev, mj.kkt, st.iterate.x, st.iterate.lambda_i,
                                          seam.lower(), seam.upper(), !nonfinite_exit,
                                          opts_.common.feasibility_tol));
    if (nonfinite_exit) {
        // After `finish`, which writes z.
        clear_bound_prices(finished);
    }
    return finished;
}

SolveStatus SqpSolverImpl::map_status(QpStatus) {
    // Not `kInfeasible`: that status belongs to a point that has passed the tests of a restoration
    // (enter_restoration), and nothing here has asked them.
    return SolveStatus::kNumericalError;
}

SqpResult SqpSolverImpl::end_after_restoration(SolveState &st, MajorState &mj,
                                               AssemblyEvalSeam &seam, Index iter,
                                               MajorOutcome outcome) {
    const auto finish_restoration = [&](SqpResult finished) {
        if (st.restoration.duals_cleared) {
            clear_bound_prices(finished);
        }
        return finished;
    };
    // The active set to export. The answer of an elastic QP has slack variables too and does not
    // fit, so there the seed is taken (kFinishRestorationSeed). If the restoration has moved x,
    // neither describes the point.
    const QpSolution *const activity = st.restoration.moved_x                          ? nullptr
                                       : outcome == MajorOutcome::kFinishRestorationQp ? &mj.qs
                                       : st.subproblem.have_seed ? &st.subproblem.seed
                                                                 : nullptr;
    if (mj.interrupted_exit && returns_best_point(st, mj, SolveStatus::kInterrupted)) {
        publish_stop_at(iter, StopReason::kCallbackStop, std::string());
        check_major_pushed_once(st.record, iter);
        return finish_best(st, mj, seam, SolveStatus::kInterrupted);
    }
    publish_stop_at(iter, mj.interrupted_exit ? interrupt_reason(mj) : st.restoration.reason,
                    mj.interrupted_exit ? interrupt_detail(st.restoration) : st.restoration.detail);
    check_major_pushed_once(st.record, iter);
    if (!mj.interrupted_exit && returns_best_point(st, mj, st.restoration.status)) {
        return finish_best(st, mj, seam, st.restoration.status, false);
    }
    return finish_restoration(finish(
        st, seam, std::move(st.record.out),
        // The stop comes before the status that the restoration has set.
        mj.interrupted_exit ? SolveStatus::kInterrupted : st.restoration.status, st.iterate.x,
        st.iterate.lambda_e, st.iterate.lambda_i, st.restoration.kkt, st.restoration.f,
        make_warm_start(seam, activity, st.subproblem.qp, st.subproblem.qp_built, &st.iterate.ev,
                        &st.iterate.x, st.iterate.delta, st.record.last_dual_mu,
                        opts_.qp.primal_regularization, st.globalization.strategy.get(),
                        engine_->hot_state()),
        st.restoration.moved_x
            ? st.restoration.diag
            : stash_declared_diagnostics(st.iterate.ev, mj.kkt, st.iterate.x, st.iterate.lambda_i,
                                         seam.lower(), seam.upper(), !st.restoration.duals_cleared,
                                         opts_.common.feasibility_tol),
        st.restoration.multipliers_are_caller_scale));
}

SqpResult SqpSolverImpl::finish_kept(SolveState &st, MajorState &mj, AssemblyEvalSeam &seam,
                                     Index iter) {
    kernel_counts_.end.word = detail::EndWord::kWayDownLeft;
    kernel_counts_.way_down_refused = false; // the check has said it
    kernel_counts_.end.kept_end_returned = st.iterate.x != st.end_check.kept->x;
    put_back_end(st, mj, std::move(*st.end_check.kept));
    engine_->invalidate_hot_state(); // of a later subproblem
    missing_at_return_ = MissingValues{};
    unmeasured_reason_.clear();
    st.record.out.returned_pre_restoration_point = false;
    publish_stop_at(iter, StopReason::kNone,
                    st.iterate.moved_onto_bounds ? kMovedOntoBoundsNote : std::string());
    check_major_pushed_once(st.record, iter);
    return finish_here(st, mj, seam, SolveStatus::kOptimal);
}

void SqpSolverImpl::record_optimum_not_returned(SolveState &st) {
    const double f = st.end_check.kept->row.f;
    kernel_counts_.end.f_left_behind = st.solve_scaling.active ? f / st.solve_scaling.obj : f;
    kernel_counts_.end.still_falling = st.end_check.since.falling;
}

SqpResult SqpSolverImpl::finish_best(SolveState &st, const MajorState &mj, AssemblyEvalSeam &seam,
                                     SolveStatus status, bool may_seed) {
    // Those were the current iterate's, not the best one's.
    missing_at_return_ = MissingValues{};
    // Equal violation and objective are taken to mean that the best point is the current one. Only
    // then can the seed describe it.
    const bool best_is_current =
        may_seed && mj.caller_violation() == st.record.best.h && mj.row.f == st.record.best.f;
    st.record.out.returned_best_iterate = true;
    st.record.out.returned_pre_restoration_point = false;
    return finish(
        st, seam, std::move(st.record.out), status, st.record.best.x, st.record.best.lambda_e,
        st.record.best.lambda_i, st.record.best.kkt, st.record.best.f,
        make_warm_start(
            seam, (best_is_current && st.subproblem.have_seed) ? &st.subproblem.seed : nullptr,
            st.subproblem.qp, st.subproblem.qp_built, &st.iterate.ev, &st.iterate.x,
            st.iterate.delta, st.record.last_dual_mu, opts_.qp.primal_regularization,
            st.globalization.strategy.get(), engine_->hot_state()),
        st.record.best.diag);
}

bool SqpSolverImpl::returns_best_point(const SolveState &st, const MajorState &mj,
                                       SolveStatus status) const {
    if (!st.record.best.snap_valid) {
        return false;
    }
    if (status == SolveStatus::kInterrupted) {
        return st.limits.interrupted && st.limits.stop_return_best && !mj.token_exit;
    }
    // This run of a restoration phase has ended for the curvature switch
    // (PhaseInputs::stop_on_qp_failure). The phase can start again from the point at which it
    // ended, not from the best one.
    if (phase_.stop_on_qp_failure &&
        st.record.out.counters.diagnostics.restoration_curvature_switches > 0) {
        return false;
    }
    return detail::return_best_applies(opts_.common.return_best, status);
}

// For the current iterate: `st.iterate.ev` and `mj.kkt` must be those of `st.iterate.x`.
SqpResult SqpSolverImpl::finish_here(SolveState &st, MajorState &mj, AssemblyEvalSeam &seam,
                                     SolveStatus status) {
    return finish(
        st, seam, std::move(st.record.out), status, st.iterate.x, st.iterate.lambda_e,
        st.iterate.lambda_i, mj.kkt, mj.row.f,
        make_warm_start(seam, st.subproblem.have_seed ? &st.subproblem.seed : nullptr,
                        st.subproblem.qp, st.subproblem.qp_built, &st.iterate.ev, &st.iterate.x,
                        st.iterate.delta, st.record.last_dual_mu, opts_.qp.primal_regularization,
                        st.globalization.strategy.get(), engine_->hot_state()),
        stash_declared_diagnostics(st.iterate.ev, mj.kkt, st.iterate.x, st.iterate.lambda_i,
                                   seam.lower(), seam.upper(), true, opts_.common.feasibility_tol));
}

// z is the bound part of grad L with the row multipliers, so it is cleared with them.
void SqpSolverImpl::clear_bound_prices(SqpResult &finished) {
    finished.z.setZero();
    detail::SqpWarmAccess::mutable_state(finished.sqp_warm_start).z.setZero();
    finish_record_.cleared_prices = true;
}

// The check at the top of the loop (solve_impl_body) does not see the iteration at which the solve
// ends: this one is for the ends.
void SqpSolverImpl::check_major_pushed_once(const RecordState &record, Index at_major) {
    if (record.rows_pushed != record.rows_at_major_entry + 1 + record.terminal_rows) {
        throw std::logic_error(fmt::format(
            "SqpSolver::solve: major {} pushed {} history rows before the solve returned, "
            "expected exactly 1 -- every path through a major records its iterate exactly "
            "once, and the exit taken here did not",
            at_major, record.rows_pushed - record.rows_at_major_entry));
    }
}

SqpResult SqpSolverImpl::finish(const SolveState &st, AssemblyEvalSeam &seam, SqpResult out,
                                SolveStatus status, const Vec &x, const Vec &lambda_e,
                                const Vec &lambda_i, const SqpKkt &kkt, double f,
                                detail::SqpWarmState warm, const DeclaredDiagnosticsStash &stash,
                                bool multipliers_are_caller_scale) {
    // A copy: the scaling of the seam is set to the identity below, and put back from this.
    const detail::ProblemScaling sc = seam.scaling();
    finish_record_.exported_feasibility_price = multipliers_are_caller_scale;
    finish_record_.absolute_at_cut = true;
    finished_radius_ = warm.tr_radius;
    out.status = status;
    attach_best_iterate(st.record, status, out);
    if (status == SolveStatus::kOptimal && (sc.active || column_units_ != nullptr)) {
        // Set aside for a final measurement that fails (settle_verdict).
        attach_best_iterate(st.record, SolveStatus::kNumericalError, out);
        finish_record_.withheld_best = std::move(out.best_iterate);
        out.best_iterate.reset();
    }
    out.x = x;
    detail::engine_rows(out).lambda_e = lambda_e;
    detail::engine_rows(out).lambda_i = lambda_i;
    // What follows works in the caller's units. The cut of negative multipliers too: it records the
    // size of the largest one. But on a column-scaled solve x, z, the stationarity and the bounds'
    // part of the feasibility stay those of the scaled variables: map_column_scaled_answer comes
    // after this function.
    if (sc.active && !multipliers_are_caller_scale) {
        sc.to_caller_multipliers(detail::engine_rows(out).lambda_e,
                                 detail::engine_rows(out).lambda_i);
    }
    // Negative inequality multipliers are set to 0 in the result. The residuals in
    // `SqpResult::convergence` stay those with the multipliers before that (SqpConvergence names
    // the exception); these are kept here for the measurement of a scaled solve. The status is
    // tested again with the returned ones, at the end of this function.
    const Vec pre_sweep_lambda_e = sc.active ? detail::engine_rows(out).lambda_e : Vec();
    const Vec pre_sweep_lambda_i = sc.active ? detail::engine_rows(out).lambda_i : Vec();
    DeclaredDiagnosticsStash caller_scale_declared;
    const Index cut_before = out.counters.diagnostics.ssn.ssn_sign_swept;
    sweep_negative_face_prices(detail::engine_rows(out).lambda_i, out.counters.diagnostics.ssn);
    const bool prices_cut = out.counters.diagnostics.ssn.ssn_sign_swept > cut_before;
    out.f = sc.active ? f / sc.obj : f;
    record_scaling_report(out, sc, kkt);
    bool bound_prices_reformed = false;
    if (sc.active && !missing_at_return_.measurable(rests_on_rows(status))) {
        // The model could not be evaluated at this point. It is not asked again, and no measures
        // are reported.
        out.z = multipliers_are_caller_scale ? kkt.z : Vec(kkt.z / sc.obj);
        clear_diagnostics(out);
    } else if (sc.active && kkt.finite && x.allFinite()) {
        // Measured without the factors of rows and objective, and not mapped back: times a factor
        // and divided by it is not the same number in floating point. The scaling is put back
        // below; acceptable_in_caller_units reads it.
        seam.install_scaling(detail::ProblemScaling{});
        const FinalMeasurement measured = final_measurement(
            seam, rests_on_rows(status), x, pre_sweep_lambda_e, pre_sweep_lambda_i,
            opts_.common.feasibility_tol, missing_at_return_.f, missing_at_return_.gradient,
            out.evaluation_errors);
        ++out.counters.evals_full;
        const NlpEval &caller_ev = measured.ev;
        const SqpKkt &caller_kkt = measured.kkt;
        out.f = caller_ev.f;
        if (multipliers_are_caller_scale && status == SolveStatus::kInfeasible &&
            column_caller_seam_ == nullptr) {
            finish_record_.returned_rows = detail::linearized_rows(x, caller_ev);
        }
        record_terminal_kkt(out, caller_kkt);
        // z from the same measurement, with two exceptions. The multipliers of a restoration come
        // with their own z, without the objective factor: grad L of this problem would give another
        // one. And where the measurement is not finite or has no gradient, the solver's own is
        // mapped back.
        if (multipliers_are_caller_scale) {
            out.z = kkt.z;
        } else if (caller_kkt.finite && measured.gradient_measured) {
            // With the returned multipliers where some were cut. The same evaluation.
            out.z = prices_cut ? evaluate_kkt_without_objective(seam, caller_ev, x,
                                                                detail::engine_rows(out).lambda_e,
                                                                detail::engine_rows(out).lambda_i,
                                                                opts_.common.feasibility_tol)
                                     .z
                               : caller_kkt.z;
        } else {
            out.z = kkt.z / sc.obj;
        }
        // The shared measures (SolveResult) belong to the multipliers and the z that are returned.
        // `caller_kkt` was formed before the cut, so they are formed anew from its evaluation.
        if (caller_kkt.finite) {
            caller_scale_declared.d = declared_diagnostics_of(
                measured, seam, x, detail::engine_rows(out).lambda_e,
                detail::engine_rows(out).lambda_i, out.z, opts_.common.feasibility_tol);
            caller_scale_declared.ce = caller_ev.ce;
            caller_scale_declared.ci = caller_ev.ci;
            caller_scale_declared.measured = true;
            // An exit that cleared its multipliers has no dual measurement, scaled or not.
            caller_scale_declared.duals_measured = !(stash.measured && !stash.duals_measured);
            caller_scale_declared.lambda_i_at = detail::engine_rows(out).lambda_i;
            caller_scale_declared.z_at = out.z;
        } else {
            report_measured_parts(out, seam, caller_ev.ce, caller_ev.ci,
                                  opts_.common.feasibility_tol);
        }
        missing_at_return_ = MissingValues{!caller_kkt.finite, !std::isfinite(caller_ev.f),
                                           !measured.gradient_measured};
        if (!measured.failure.empty()) {
            settle_verdict(out, measured.verdict_measured, measured.failure);
        }
        seam.install_scaling(sc);
    } else {
        out.z = (sc.active && !multipliers_are_caller_scale) ? Vec(kkt.z / sc.obj) : kkt.z;
        record_terminal_kkt(out, kkt);
        // Where a multiplier was cut, z is formed anew with the returned ones; the stash has it.
        // Not with the multipliers of a restoration.
        const auto &rows = detail::engine_rows(out);
        if (prices_cut && !sc.active && !multipliers_are_caller_scale && stash.swept_measured &&
            stash.lambda_i_swept_at.size() == rows.lambda_i.size() &&
            (stash.lambda_i_swept_at.array() == rows.lambda_i.array()).all() &&
            stash.z_at.size() == out.z.size() && (stash.z_at.array() == out.z.array()).all()) {
            out.z = stash.z_reformed;
            bound_prices_reformed = true;
        }
    }
    warm.x = x;
    // Not the parameters: those can be in the solver's units and negative. An interior-point solve
    // can start from this.
    warm.lambda_e = detail::engine_rows(out).lambda_e;
    warm.lambda_i = detail::engine_rows(out).lambda_i;
    warm.z = detail::warm_start_prices(out.z);
    if (sc.active) {
        drop_scaled_space_state(warm);
    }
    out.sqp_warm_start = detail::SqpWarmAccess::wrap(std::move(warm));

    const DeclaredDiagnosticsStash &declared =
        caller_scale_declared.measured ? caller_scale_declared : stash;
    // Not the stash where rows and objective are scaled: it is not in the caller's units.
    if (declared.measured && (!sc.active || caller_scale_declared.measured)) {
        set_result_residuals(out, declared, bound_prices_reformed);
    }

    // A success must also hold with the multipliers that are returned. The cut changes grad L by
    // Ji^T (cut - lambda_i): each multiplier was within the tolerance for its sign, their sum in
    // one column need not be. So stationarity and the products of the bounds, which read grad L,
    // are tested again below. The rows' complementarity can only fall, and no wrong sign is left.
    //
    // The same cut on the parameter: a factor is positive, so it changes no sign.
    const Vec cut_lambda_i = prices_cut ? Vec(lambda_i.cwiseMax(0.0)) : lambda_i;
    const bool caller_units = sc.active || column_units_ != nullptr;
    // `kAcceptable`: a failed end (sqp_exit_is_labelable) whose returned point passes the wider
    // tolerances.
    // - `kkt` is from before the cut and need not be in the caller's units. So an unscaled solve
    //   asks stationarity and the products of the bounds once more, with the returned multipliers
    //   and z (after a failed restoration z can be that of its problem), and a scaled solve asks in
    //   the caller's units (acceptable_in_caller_units, one evaluation).
    // - The two feasibilities are in the caller's units (caller_feasibility_i). NaN, where not
    //   measured, fails. confirm_status_in_caller_units tests the label again after the variables
    //   are mapped, and catches slopes that cancel in the solver's units.
    // - After a stall in the caller's units the scaled test had passed, which says nothing here:
    //   `caller_guard_acceptable` was read there.
    // - Not in a restoration phase, whose status the solve around it reads.
    const SqpTerminationOptions tier = detail::effective_acceptable_tolerances(opts_);
    // The result's `feasibility_i`, on a column-scaled solve with the bounds' misses in the
    // caller's units: x is still the scaled variables here. A NaN is kept.
    const auto caller_feasibility_i = [&] {
        const auto &rows = detail::engine_rows(out);
        if (column_units_ == nullptr || std::isnan(rows.feasibility_i)) {
            return rows.feasibility_i;
        }
        NlpEval at;
        at.ci = rows.ci;
        return caller_scale_row_measures(seam.lower(), seam.upper(), at, x, {}, column_units_)
            .feasibility;
    };
    // The bounds' price times distance at the returned x and z: evaluate_kkt's rule, z for grad L.
    NlpEval at_z;
    at_z.grad = out.z;
    at_z.all_finite = true;
    if (!is_restoration_sub_driver_ && !missing_at_return_.any() &&
        detail::sqp_exit_is_labelable(out.status, last_stop_reason_) &&
        (last_stop_reason_ != StopReason::kCallerStationarityStalled ||
         st.record.caller_guard_acceptable) &&
        detail::sqp_point_acceptable(kkt, detail::engine_rows(out).feasibility_e,
                                     caller_feasibility_i(), tier) &&
        (caller_units || (out.stationarity <= tier.acceptable_stationarity_tol &&
                          detail::evaluate_kkt_over(seam.n(), 0, 0, seam.lower(), seam.upper(),
                                                    at_z, x, {}, {}, opts_.common.feasibility_tol)
                                  .bound_complementarity <= tier.acceptable_complementarity_tol)) &&
        acceptable_in_caller_units(seam, out, x, lambda_e, cut_lambda_i,
                                   multipliers_are_caller_scale)) {
        std::string origin = fmt::format("exit {}", to_string(last_stop_reason_));
        if (!stop_detail_.empty()) {
            origin += fmt::format(" ({})", stop_detail_);
        }
        // A copy: the result keeps its own where the best iterate is the returned point.
        if (caller_units) {
            finish_record_.before_label =
                ExitBeforeLabel{out.status, last_stop_reason_, stop_detail_, out.best_iterate};
        }
        publish_stop(StopReason::kNone, std::move(origin));
        out.status = SolveStatus::kAcceptable;
        if (!out.returned_best_iterate) {
            out.best_iterate.reset();
        }
    } else if (!is_restoration_sub_driver_ && out.status == SolveStatus::kOptimal && prices_cut) {
        // `kOptimal` was decided before the cut. Where the returned multipliers miss its
        // tolerances, the point is `kAcceptable` if it passes the wider ones with them, otherwise
        // `kStalled`. Read from the evaluation in hand, which for an optimal end is that of x. The
        // point stays, whatever `return_best` says.
        const SqpKkt at_cut = measure_kkt(seam, st.iterate.ev, x, lambda_e, cut_lambda_i);
        const auto verdict_at = [&](double tol) {
            return caller_optimal_verdict(st, seam, st.iterate.ev, st.iterate.x, at_cut, lambda_e,
                                          cut_lambda_i, tol);
        };
        const auto stationary_within = [&](double tol) {
            return caller_units ? verdict_at(tol).stationarity.accepted : out.stationarity <= tol;
        };
        const auto complementary_within = [&](double tol) {
            return caller_units ? verdict_at(tol).complementarity_accepted
                                : at_cut.complementarity <= tol;
        };
        finish_record_.absolute_at_cut = stationary_within(opts_.common.optimality_tol) &&
                                         complementary_within(opts_.common.optimality_tol);
        const bool stationary = stationary_within(at_cut.limits.stationarity);
        if (!stationary || !complementary_within(at_cut.limits.complementarity)) {
            const bool acceptable =
                detail::sqp_point_acceptable(at_cut, detail::engine_rows(out).feasibility_e,
                                             caller_feasibility_i(), tier) &&
                stationary_within(tier.acceptable_stationarity_tol) &&
                (!caller_units || complementary_within(tier.acceptable_complementarity_tol));
            publish_stop(StopReason::kNone,
                         keeping_the_move_note(
                             fmt::format("the {} exceeds optimality_tol at the returned inequality "
                                         "multipliers, whose negative entries were set to zero",
                                         stationary ? "complementarity" : "stationarity"),
                             stop_detail_));
            out.status = acceptable ? SolveStatus::kAcceptable : SolveStatus::kStalled;
            attach_best_iterate(st.record, out.status, out);
        }
    }
    return out;
}

void SqpSolverImpl::set_result_residuals(SqpResult &out, const DeclaredDiagnosticsStash &declared,
                                         bool bound_prices_reformed) {
    // No multiplier enters these.
    detail::engine_rows(out).feasibility_e = declared.d.feasibility_e;
    detail::engine_rows(out).feasibility_i = declared.d.feasibility_i;
    out.feasibility =
        detail::combine_feasibility(declared.d.feasibility_e, declared.d.feasibility_i);
    detail::engine_rows(out).ce = declared.ce;
    detail::engine_rows(out).ci = declared.ci;
    // Stationarity and complementarity only where they were measured with the multipliers that are
    // returned. Otherwise they stay NaN.
    const bool duals_are_the_returned_ones =
        declared.duals_measured &&
        declared.lambda_i_at.size() == detail::engine_rows(out).lambda_i.size() &&
        declared.z_at.size() == out.z.size() &&
        (declared.lambda_i_at.array() == detail::engine_rows(out).lambda_i.array()).all() &&
        (declared.z_at.array() == out.z.array()).all();
    // Or with those after the cut, which the stash has measured too.
    const bool duals_are_the_swept_ones =
        !duals_are_the_returned_ones && declared.swept_measured &&
        declared.z_at.size() == out.z.size() &&
        declared.lambda_i_swept_at.size() == detail::engine_rows(out).lambda_i.size() &&
        (declared.lambda_i_swept_at.array() == detail::engine_rows(out).lambda_i.array()).all() &&
        (declared.z_at.array() == out.z.array()).all();
    if (bound_prices_reformed) {
        out.stationarity = declared.stationarity_reformed;
        out.complementarity = declared.complementarity_reformed;
    } else if (duals_are_the_returned_ones) {
        out.stationarity = declared.d.stationarity;
        out.complementarity = declared.d.complementarity;
    } else if (duals_are_the_swept_ones) {
        out.stationarity = declared.stationarity_swept;
        out.complementarity = declared.complementarity_swept;
    }
}

void SqpSolverImpl::attach_best_iterate(const RecordState &record, SolveStatus status,
                                        SqpResult &out) const {
    out.best_iterate.reset();
    if (!record.best.snap_valid || status == SolveStatus::kOptimal ||
        status == SolveStatus::kAcceptable) {
        return;
    }
    out.best_iterate = record.best.snap;
    IterationSnapshot &best = *out.best_iterate;
    // Cut like the multipliers of the result. The counters for the cut are those of the result, so
    // these are dropped.
    Vec lambda_i = record.best.rows_lambda_i;
    SsnCounters discarded;
    sweep_negative_face_prices(lambda_i, discarded);
    detail::compose_event_lambda(callback_rows_, record.best.rows_lambda_e, lambda_i, best.lambda);
    detail::compose_event_rows(callback_rows_, best.x, record.best.rows_ce, record.best.rows_ci,
                               best.g, best.row_violation);
    detail::split_bound_multipliers(best.z, best.z_lower, best.z_upper);
}

void SqpSolverImpl::settle_verdict(SqpResult &out, bool verdict_measured, const std::string &why) {
    if (out.status == SolveStatus::kAcceptable && finish_record_.before_label) {
        out.status = finish_record_.before_label->status;
        publish_stop(finish_record_.before_label->reason,
                     std::move(finish_record_.before_label->detail));
        out.best_iterate = std::move(finish_record_.before_label->best_iterate);
        finish_record_.before_label.reset();
    } else if (!verdict_measured &&
               (out.status == SolveStatus::kOptimal || out.status == SolveStatus::kAcceptable ||
                rests_on_rows(out.status))) {
        out.status = SolveStatus::kNumericalError;
        publish_stop(StopReason::kNonFiniteIterate, keeping_the_move_note(why, stop_detail_));
        out.infeasibility_certified = false;
        out.infeasibility_second_order = SecondOrderCheckState::kNotRun;
        if (!out.best_iterate) {
            out.best_iterate = std::move(finish_record_.withheld_best);
        }
        finish_record_.withheld_best.reset();
        unmeasured_reason_.clear(); // the stop detail says it
        return;
    }
    unmeasured_reason_ = why;
}

bool sqp_exit_is_labelable(SolveStatus status, StopReason reason) {
    if (status == SolveStatus::kNumericalError) {
        return reason == StopReason::kSubproblemFailure ||
               reason == StopReason::kRestorationRefused ||
               reason == StopReason::kRestorationFailed ||
               reason == StopReason::kRestorationNoClaim;
    }
    return status == SolveStatus::kStalled &&
           (reason == StopReason::kSubproblemIterationLimit ||
            reason == StopReason::kTrustRegionFloor || reason == StopReason::kRestorationStalled ||
            reason == StopReason::kCallerStationarityStalled);
}

bool sqp_point_acceptable(const SqpKkt &kkt, double feasibility_e, double feasibility_i,
                          const SqpTerminationOptions &t) {
    // A NaN must fail, so each comparison asks for <=.
    return kkt.finite && kkt.stationarity <= t.acceptable_stationarity_tol &&
           kkt.complementarity <= t.acceptable_complementarity_tol &&
           dual_sign_within(kkt, t.acceptable_stationarity_tol) &&
           feasibility_e <= t.acceptable_equality_tol &&
           feasibility_i <= t.acceptable_inequality_tol;
}

bool SqpSolverImpl::acceptable_in_caller_units(AssemblyEvalSeam &seam, SqpResult &out, const Vec &x,
                                               const Vec &lambda_e, const Vec &lambda_i,
                                               bool multipliers_are_caller_scale) {
    const detail::ProblemScaling &sc = seam.scaling();
    // Unscaled: sqp_point_acceptable has already read the caller's units.
    if (!sc.active && column_units_ == nullptr) {
        return true;
    }
    // The multipliers of a restoration's own problem are in the caller's units, and the test below
    // reads the solver's: refused.
    if (multipliers_are_caller_scale || x.size() != seam.n() || lambda_e.size() != seam.me() ||
        lambda_i.size() != seam.mi() || !x.allFinite()) {
        return false;
    }
    // An evaluation that fails is counted, and the point is then not acceptable.
    const NlpEval ev =
        trial_full(seam, x, lambda_e, lambda_i, out.evaluation_errors, "at the returned point");
    ++out.counters.evals_full;
    if (column_units_ != nullptr && !model_values_finite(ev)) {
        // map_column_scaled_answer reads this and does not evaluate the point again.
        missing_at_return_ =
            MissingValues{!rows_finite(ev), !std::isfinite(ev.f), !ev.grad.allFinite()};
        unmeasured_reason_ = fmt::format("the final measurement of the returned point failed: {}",
                                         out.evaluation_errors.last_message);
    }
    if (!ev.all_finite) {
        return false;
    }
    const SqpKkt k = measure_kkt(seam, ev, x, lambda_e, lambda_i);
    if (!k.finite) {
        return false;
    }
    const double objf = sc.active ? sc.obj : 1.0;
    Vec ones;
    const Vec &d = column_factors_or_ones(column_units_, seam.n(), ones);
    const SqpTerminationOptions t = detail::effective_acceptable_tolerances(opts_);
    // The row factors cancel in lambda_j cI_j, and the column factors in a bound's multiplier times
    // its distance: the objective factor is left. Both sets of active bounds, as in
    // caller_optimal_verdict.
    const detail::CallerStationarityVerdict guard = detail::caller_stationarity_guard(
        {x, lambda_e, lambda_i, ev, k}, seam.lower(), seam.upper(), opts_.common.feasibility_tol,
        phase_.bound_tol, objf, d, t.acceptable_stationarity_tol);
    return guard.accepted && std::max(k.complementarity, guard.bound_product) / objf <=
                                 t.acceptable_complementarity_tol;
}

SqpTerminationOptions effective_acceptable_tolerances(const SqpOptions &opts) {
    SqpTerminationOptions t = opts.termination;
    t.acceptable_stationarity_tol =
        std::max(t.acceptable_stationarity_tol, opts.common.optimality_tol);
    t.acceptable_equality_tol = std::max(t.acceptable_equality_tol, opts.common.feasibility_tol);
    t.acceptable_inequality_tol =
        std::max(t.acceptable_inequality_tol, opts.common.feasibility_tol);
    t.acceptable_complementarity_tol =
        std::max(t.acceptable_complementarity_tol, opts.common.optimality_tol);
    return t;
}

// The tests before this one divide a grad L that was summed in the solver's units by the factors.
// Where its terms cancel, that is not what the caller's functions give. So the status of a scaled
// solve must also hold for the measures that are returned. `convergence.complementarity` is the
// one-sided one that the tolerances mean; `complementarity` is two-sided. A NaN fails.
void SqpSolverImpl::confirm_status_in_caller_units(SqpResult &out) {
    const bool optimal = out.status == SolveStatus::kOptimal;
    if (is_restoration_sub_driver_ || (!optimal && out.status != SolveStatus::kAcceptable) ||
        (column_units_ == nullptr && !out.scaling.active)) {
        return;
    }
    const SqpTerminationOptions t = detail::effective_acceptable_tolerances(opts_);
    const auto &rows = detail::engine_rows(out);
    const auto within = [&](double stat, double eq, double ineq, double compl_) {
        return out.stationarity <= stat && rows.feasibility_e <= eq && rows.feasibility_i <= ineq &&
               out.convergence.complementarity <= compl_;
    };
    const detail::OptimalityLimits ot = optimality_limits(largest_price(out));
    const double ft = opts_.common.feasibility_tol;
    const bool acceptable = within(t.acceptable_stationarity_tol, t.acceptable_equality_tol,
                                   t.acceptable_inequality_tol, t.acceptable_complementarity_tol);
    if (optimal ? within(ot.stationarity, ft, ft, ot.complementarity) : acceptable) {
        return;
    }
    const std::string why =
        fmt::format("the returned point does not pass the {} tolerances in your units",
                    optimal ? "convergence" : "acceptable");
    if (!optimal && finish_record_.before_label) {
        settle_verdict(out, true, why); // back to the ending beneath the label
        return;
    }
    publish_stop(StopReason::kNone, keeping_the_move_note(why, stop_detail_));
    out.status = optimal && acceptable ? SolveStatus::kAcceptable : SolveStatus::kStalled;
    if (out.status == SolveStatus::kStalled && !out.best_iterate) {
        out.best_iterate = std::move(finish_record_.withheld_best);
    }
}

void SqpSolverImpl::prove_returned_infeasibility(const AssemblyEvalSeam &caller_seam,
                                                 SqpResult &out) {
    const std::optional<detail::LinearizedRows> rows =
        std::exchange(finish_record_.returned_rows, std::nullopt);
    if (out.status != SolveStatus::kInfeasible || !rows) {
        return;
    }
    // The weights are the multipliers of the feasibility problem. Rows taken at a point other than
    // the returned one prove nothing (prove_linearized_infeasible compares the two).
    detail::LinearizedInfeasibility reading = detail::prove_linearized_infeasible(
        out.x, *rows, caller_seam.lower(), caller_seam.upper(), detail::engine_rows(out).lambda_e,
        detail::engine_rows(out).lambda_i, opts_.common.infinite_bound);
    out.infeasibility_certified = reading.proved;
    proved_distance_ = std::move(reading.distance);
}

detail::SqpWarmState SqpSolverImpl::make_warm_start(AssemblyEvalSeam &seam,
                                                    const QpSolution *activity, const QpProblem &qp,
                                                    bool qp_built, const NlpEval *probe_ev,
                                                    const Vec *probe_x, double delta,
                                                    double dual_mu_eff, double primal_delta_eff,
                                                    const GlobalizationStrategy *strategy,
                                                    std::shared_ptr<const HotState> hot) {
    detail::SqpWarmState w;
    // Without an evaluation the point is no start (end_major_at_nonfinite_point).
    w.valid = probe_ev != nullptr;
    w.hot = std::move(hot);

    const Index n = seam.n();
    const Index mi = seam.mi();
    w.qp_working_set = WorkingSet(n, mi);
    w.ineq_active.assign(static_cast<std::size_t>(mi), 0);
    w.bound_active.assign(static_cast<std::size_t>(n), 0);
    if (activity != nullptr) {
        w.qp_working_set.bound_state() = activity->bound_state;
        for (std::size_t j = 0; j < activity->ineq_active.size(); ++j) {
            if (activity->ineq_active[j]) {
                w.qp_working_set.add_ineq(static_cast<Index>(j));
                w.ineq_active[j] = 1;
            }
        }
        for (std::size_t i = 0; i < activity->bound_state.size(); ++i) {
            switch (activity->bound_state[i]) {
            case BoundState::kAtLower:
                w.bound_active[i] = -1;
                break;
            case BoundState::kAtUpper:
            case BoundState::kFixed: // see sqp_warm_state.h's bound_active note
                w.bound_active[i] = 1;
                break;
            case BoundState::kFree:
                w.bound_active[i] = 0;
                break;
            }
        }
    }

    // Another strategy, or a funnel that was not started, has no width to export.
    if (const auto *funnel = dynamic_cast<const FunnelStrategy *>(strategy)) {
        if (funnel->initialized()) {
            w.funnel_width = funnel->width();
        }
    }
    w.tr_radius = delta;
    w.primal_delta = primal_delta_eff;
    w.dual_mu = dual_mu_eff;
    if (qp_built) {
        w.structure_hash = detail::structural_hash(qp);
    } else if (probe_ev != nullptr) {
        if (opts_.hessian_mode == SqpHessianMode::kLbfgsDamped) {
            w.structure_hash = detail::structural_hash(seam.build_subproblem_without_hessian(
                *probe_ev, *probe_x, 1.0, qn_probe_struct(n), 1.0));
        } else {
            w.structure_hash = seam.subproblem_structure_hash(*probe_ev);
        }
    }
    return w;
}

static void mark_interrupted(SqpResult &out) {
    out.status = SolveStatus::kInterrupted;
    out.returned_best_iterate = false;
    out.returned_pre_restoration_point = false;
    out.infeasibility_certified = false;
    out.infeasibility_second_order = SecondOrderCheckState::kNotRun;
}

void SqpSolverImpl::record_interrupted_solve(SolveState &st,
                                             const AssemblyEvalSeam &seam) noexcept {
    if (interrupted_ready_) {
        return; // keep_interrupted_answer has it, whole
    }
    try {
        const double nan = std::numeric_limits<double>::quiet_NaN();
        SqpResult out = std::move(st.record.out);
        mark_interrupted(out);
        out.iterations = out.counters.major_iters;
        out.x = st.iterate.x.size() == seam.n() ? st.iterate.x : Vec();
        auto &rows = detail::engine_rows(out);
        rows.lambda_e = st.iterate.lambda_e.size() == seam.me() ? st.iterate.lambda_e : Vec();
        rows.lambda_i = st.iterate.lambda_i.size() == seam.mi() ? st.iterate.lambda_i : Vec();
        // The exception can have come in the middle of an evaluation, so no measure is reported.
        rows.ce.resize(0);
        rows.ci.resize(0);
        rows.feasibility_e = nan;
        rows.feasibility_i = nan;
        out.z.resize(0);
        // Only z, where the iterate's evaluation is complete, finite and that of x. The model is
        // not called.
        const Index n = seam.n();
        const NlpEval &ev = st.iterate.ev;
        if (!st.iterate.ev_lags_x && out.x.size() == n && rows.lambda_e.size() == seam.me() &&
            rows.lambda_i.size() == seam.mi() && ev.all_finite && ev.grad.size() == n &&
            ev.Je.rows() == seam.me() && ev.Je.cols() == n && ev.Ji.rows() == seam.mi() &&
            ev.Ji.cols() == n) {
            try {
                const SqpKkt k =
                    measure_kkt(seam, ev, st.iterate.x, st.iterate.lambda_e, st.iterate.lambda_i);
                if (k.finite) {
                    out.z = k.z;
                }
            } catch (...) {
                out.z.resize(0); // the partial result stands without it
            }
        }
        out.f = nan;
        out.stationarity = nan;
        out.feasibility = nan;
        out.complementarity = nan;
        // Into the caller's units and variables; not measured again.
        const detail::ProblemScaling &sc = st.solve_scaling;
        if (sc.active) {
            sc.to_caller_multipliers(rows.lambda_e, rows.lambda_i);
        }
        if (sc.active && out.z.size() > 0) {
            out.z /= sc.obj;
        }
        if (column_units_ != nullptr && out.x.size() == column_units_->size()) {
            out.x.array() *= column_units_->array();
            if (out.z.size() == column_units_->size()) {
                out.z.array() /= column_units_->array();
            }
        }
        // solve_impl adds these after a solve that ends in the ordinary way.
        out.counters.diagnostics.evals_values += column_probe_evals_;
        interrupted_result_ = std::move(out);
        interrupted_ready_ = true;
        last_stop_reason_ = StopReason::kException;
    } catch (...) {
        interrupted_ready_ = false;
    }
}

void SqpSolverImpl::keep_interrupted_answer(SqpResult out) noexcept {
    try {
        mark_interrupted(out);
        out.best_iterate.reset();
        out.iterations = out.counters.major_iters;
        // Not measured, as in record_interrupted_solve.
        auto &rows = detail::engine_rows(out);
        rows.ce.resize(0);
        rows.ci.resize(0);
        clear_diagnostics(out);
        out.f = std::numeric_limits<double>::quiet_NaN();
        // Still in the scaled variables, so not handed over.
        out.sqp_warm_start = detail::SqpWarmAccess::cold();
        interrupted_result_ = std::move(out);
        interrupted_ready_ = true;
        last_stop_reason_ = StopReason::kException;
    } catch (...) {
        interrupted_ready_ = false;
    }
}

SqpResult SqpSolverImpl::take_interrupted_result() {
    if (!interrupted_ready_) {
        return SqpResult{};
    }
    interrupted_ready_ = false;
    return std::move(interrupted_result_);
}

} // namespace hven::detail

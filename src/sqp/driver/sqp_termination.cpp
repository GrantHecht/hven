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
    // THE BUDGET IS SHARED WITH THE RESTORATION PHASE (sqp_solver_types.h's
    // SqpOptions note): max_iter bounds subproblems solved across
    // BOTH, so majors already spent restoring are not available here.
    //
    // THE THIRD CONJUNCT, NLP COMPLEMENTARITY max_j |lambda_i(j)| max(0, -cI_j(x)) (one-sided
    // since v0.2.2: a violated row's price is not charged; the violation is feasibility's), IS
    // ARMED ON EVERY MAJOR. It used to be armed only while the
    // multipliers were the ingested ones or carried across a failed
    // subproblem's own step, on the argument that a QP-priced lambda_i makes
    // |lambda_i(j) cI_j| = O(||lambda_i|| ||p||). That argument presumes the
    // subproblem's own complementarity is exact, and the walk does not certify
    // it: its KKT-point test reads only the violated side of a working
    // inequality row, so a row STRICTLY SLACK at the iterate can carry a
    // positive price and a zero step (reproducer and measurements:
    // docs/notes/data/2026-10-m7-wx-r1/). Stationarity and feasibility are then
    // both met at a point that is
    // not a KKT point. The tolerance is kkt_tol, absolute, as for stationarity.
    const detail::FeasibilityGates feasibility_gates = mj.feasibility_gates();
    //
    // THE FOURTH CONJUNCT, DUAL FEASIBILITY (always on). Bound prices
    // are model-implied and their sign is already inside `stationarity`; an INEQUALITY price enters
    // grad L unsigned, so a wrong-signed lambda_i can cancel the objective gradient at an active
    // row and pass the three conjuncts above at a point that is not a KKT point. It is read in the
    // stationarity measure's units (SqpKkt::dual_sign) against the same optimality_tol.
    // (convergence_conjuncts: the four, shared with read_test.)
    mj.converged = convergence_conjuncts(mj.kkt, feasibility_gates);
    const bool stood_still = std::exchange(st.as_restoration.stepped_zero, false) &&
                             st.iterate.lambda_e == st.as_restoration.zero_step_lambda_e &&
                             st.iterate.lambda_i == st.as_restoration.zero_step_lambda_i;
    if (mj.converged && phase_.wrapper != nullptr && !stood_still &&
        !phase_may_end_here(st, seam)) {
        mj.converged = false;
    }
    // A PHASE JUDGED BY THE VIOLATION ENDS AT A FEASIBLE POINT (restoration.h): there is nothing
    // left to restore, whatever the multipliers in hand say.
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
    // THE CALLER-UNIT FEASIBILITY GUARD. On a scaled solve the test
    // above reads the ENGINE's residuals: a row shrunk by its factor s_j < 1 passes
    // at |c_j| <= feas_tol / s_j, and a box violation is read in units of d_j. A
    // kOptimal must be feasible for the problem the CALLER posed, so the same
    // tolerance is required of the caller-unit measure too, and a refusal keeps the
    // solve iterating (it ends kOptimal at a point that passes both, or at the cap).
    // Stationarity and complementarity are held to it below.
    // Unscaled solves never enter: the identity is untouched.
    if (mj.converged && !feasibility_gates.caller_within(opts_.common.feasibility_tol)) {
        mj.converged = false;
        mj.refused_by_row = true;
        ++st.record.out.counters.scaled_convergence_refusals;
        emit_note(MessageKind::kScaledConvergenceRefused, iter);
    }
    // THE CALLER-UNIT STATIONARITY GUARD
    // (docs/notes/2026-12-caller-stationarity-guard.md) AND COMPLEMENTARITY (v0.2.2), on every
    // scaled solve. The objective factor multiplies every stationarity and complementarity
    // reading and a column factor each stationarity component, so a small objective factor, or
    // a factor read where its column nearly vanishes, can pass the scaled test at a point whose
    // caller-unit grad L or complementarity is O(1). Each stationarity component must be
    // <= optimality_tol in the caller's units, as on an unscaled solve
    // (detail::caller_stationarity_guard, unit column factors when no column is scaled), and so
    // must the one-sided complementarity over the objective factor (caller_optimal_verdict).
    // Unscaled solves never enter.
    //
    // A REFUSAL MAKES PROGRESS OR ENDS. First the multiplier polish: the prices
    // re-estimated by least squares at the same x in the guard's own weights
    // (detail::polish_stationarity_multipliers), re-measured from scratch and adopted only
    // when the convergence test and both caller-unit tests pass at them -- the scaled iteration
    // resolves each engine component only to an absolute floor, so a price whose component
    // the scaling made small is left inaccurate by exactly what the guard reads. Otherwise
    // the major is refused and the solve iterates on; a window of refusals in which x has
    // stopped (to rounding level) and the refusing measure stops falling ends the solve
    // kStalled (kCallerStationarityStalled, its detail naming the measure; detail::RefusalWindow).
    // The polish factorizes, so it is polled against max_factorizations first and charged to
    // `factorizations`.
    if (mj.converged && caller_units_differ(st)) {
        const double objf = st.solve_scaling.active ? st.solve_scaling.obj : 1.0;
        Vec ones;
        const Vec &d = column_factors_or_ones(column_units_, st.n, ones);
        const detail::CallerOptimalVerdict verdict =
            caller_optimal_verdict(st, seam, st.iterate.ev, st.iterate.x, mj.kkt,
                                   st.iterate.lambda_e, st.iterate.lambda_i, mj.kkt.limits);
        if (!verdict.accepted()) {
            bool adopted = false;
            // At or over CommonOptions::max_factorizations no polish is attempted and the refusal
            // stands (the exit below then ends the solve kWorkLimit).
            // A refusal by complementarity alone is not polished: the polish is a least-squares
            // fit on stationarity and cannot cure it, so it would only spend a factorization.
            // Nor is it taken again at the same x and prices, bit for bit: it would give the same.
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
                // The shared convergence test at the polished prices; the gates object is built
                // from the re-measured engine feasibility and the major's own caller-unit gate,
                // so engine_within is the comparison k.feasibility <= feasibility_tol.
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
                // THE STASIS RULE (RefusalWindow): the stall exit fires only on a window of
                // refused majors that left x unchanged to rounding level AND whose refusing
                // measure has not fallen by kRefusalStallFactor. An iterate still moving is
                // making progress the measure may not show yet; it restarts the window.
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

// The original rows at a restoration sub-driver's iterate: the wrapper's without their slacks
// (RestorationModel::original_violation_l1's identities).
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
    // Unit column factors when only the row/objective layer ran: the guard then reads grad L over
    // the objective factor.
    Vec ones;
    const Vec &d = column_factors_or_ones(column_units_, x.size(), ones);
    detail::CallerOptimalVerdict v;
    v.stationarity = detail::caller_stationarity_guard({x, lambda_e, lambda_i, ev, k}, seam.lower(),
                                                       seam.upper(), opts_.common.feasibility_tol,
                                                       phase_.bound_tol, objf, d, tol.stationarity);
    // The bounds' products over the engine's active set (in `k`) and over the caller's (the
    // guard's). Where the guard could not read the point it has already refused it.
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
    // Every conjunct but the bounds' products first, then those.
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
    // The prices a commit of this answer would carry: lambda_e lifted as the commit lifts it (a
    // refused lift is the zero-scatter one, which the commit carries too), lambda_i as given.
    Vec lambda_e;
    (void)detail::inner_lift(detail::InnerPlace::kLiftConvergence, st.subproblem.eqb.failures,
                             st.subproblem.eqb.basis, qs.lambda_e, lambda_e);
    if (lambda_e.size() != seam.me() || qs.lambda_i.size() != seam.mi()) {
        return detail::TestReading::kFails;
    }
    // Measured as the next major would measure it: the same x and evaluation (a zero-step commit
    // re-evaluates x itself), these prices.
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
    // AT MOST ONE ATTEMPT PER POINT AND MULTIPLIERS: a dropped move is not tried again.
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

    // The variables whose own product exceeds the tolerance, over the solve's active set and, on
    // a scaled solve, over the caller's, in the caller's units too.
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
    // A POINT THAT PASSES CAN STILL BE WORSE: a move within the feasibility tolerance at a large
    // row multiplier can raise both f and the violation. Such a point is dropped.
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
    // Not the caller's start point any more.
    st.iterate.at_start = false;
    mj.kkt = std::move(kkt);
    return true;
}

// Where only the stationarity fails, estimates the multipliers once per x by least squares: those
// of the equality rows and of the inequality rows that have one. They replace the solve's only if
// the whole test passes at them.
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
    // THE SCOPE: the main driver (the restoration sub-driver's convergence is the phase's own),
    // a measured iterate, and a subproblem whose only non-finite block is H.
    if (is_restoration_sub_driver_ || !mj.kkt.finite || !st.iterate.ev.all_finite ||
        !jacobian_values_finite(st.iterate.ev) || !st.subproblem.qp_built ||
        stored_values_finite(st.subproblem.qp.H) || !st.subproblem.qp.g.allFinite() ||
        !st.subproblem.qp.be.allFinite() || !st.subproblem.qp.bi.allFinite() ||
        !stored_values_finite(st.subproblem.qp.Ae) || !stored_values_finite(st.subproblem.qp.Ai)) {
        return false;
    }
    // THE FEASIBILITY HALF does not depend on the prices: the major's own gates decide it.
    const detail::FeasibilityGates gates = mj.feasibility_gates();
    if (!gates.within(opts_.common.feasibility_tol)) {
        return false;
    }
    // THE WORK CEILING polls before the estimate factorizes, as for the multiplier polish.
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
    // THE CONVERGENCE TEST ITSELF at the candidate (convergence_conjuncts, the one function every
    // reader of the four conjuncts calls), with the major's own feasibility gates (already within
    // feas_tol above; the candidate moves no primal quantity). Its dual-sign conjunct reads 0 by
    // construction (hessian_free_multipliers returns only sign-feasible prices). On a scaled
    // solve, the optimal tier's caller-unit half as well (caller_optimal_verdict).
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

// Under the stationarity: the variable, its residual s_j, the size S_j of the terms summed there,
// and rho_j = gamma_k S_j + 2u sum_k |H_jk x_k|, what double precision resolves of them (the second
// term with an exact Hessian only).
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

// The end stands: the solve ends there, with what the check knows.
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
    // Without a negative d'Hd the excess below is never positive, and there is nothing to ask. This
    // is read from the entries of H, by the test that the walk decides with; the caller's
    // declaration does not count. H is finite: the major has refused any other subproblem. With a
    // negative inequality multiplier this is not taken for an answer: finish() sets it to zero, and
    // the Hessian for the multipliers that are returned would be another one.
    if ((st.iterate.lambda_i.array() >= 0.0).all() &&
        detail::hessian_is_nonneg_diagonal(st.subproblem.qp.H)) {
        ++count.convex;
        return EndWord::kDiagonalNotAsked;
    }
    detail::KernelQpAdapter &kernel = main_kernel();
    const detail::QpInexactBounds bounds = main_kernel_bounds(); // the kernel alone, here
    const double radius = st.end_check.open ? st.iterate.delta : opts_.trust_region_initial;
    // The activity of the last answer can hide the way down, so the start names no inequality row,
    // and it has no list of bounds, with which it could be taken for that answer's own. The kernel
    // holds the equality rows from any seed; without one it adds them one at a time. And without
    // the caller's declaration that H is convex, which would answer the question unasked.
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
    // The step that would be tried: inside the bounds. A zero step by the driver's test is none.
    Vec d = qs.x;
    Vec x_trial;
    (void)detail::project_step_onto_box(st.iterate.x, seam.lower(), seam.upper(), d, x_trial);
    const double length = d.size() > 0 ? d.lpNorm<Eigen::Infinity>() : 0.0;
    const bool zero = !region_limited_after_pins(qs, st.subproblem.step_limit_sides) &&
                      length <= qp_no_motion_tol(opts_.qp.feasibility_tol, length);
    // All in the units of the solve; the model's Hessian was refused if it had an entry below the
    // diagonal.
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
        // That mode takes every step unseen. It ends here as the watchdog ends it.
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
    const double allowed = std::min(moves, kept_moves); // one that is not finite allows nothing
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
    // THE CALLER'S PROBE BUDGET (the 4-argument solve()'s own note
    // has the contract). Evaluated HERE, beside the max_iter test and
    // after `converged` is already known, which is what gives the
    // budget its two defining properties: it never costs an answer
    // already found (converged wins in the disjunction below), and it
    // never buys another major (this pass has not built a subproblem
    // yet).
    const auto minors_spent = [&] {
        return budget.max_minor_iterations && st.record.out.counters.qp_minor_iters +
                                                      st.limits.ssn_budget_charge +
                                                      st.limits.ipqp_budget_charge >=
                                                  *budget.max_minor_iterations;
    };
    const bool probe_exhausted = !mj.converged && minors_spent();
    // THE WORK AND TIME CEILINGS (CommonOptions), on the probe budget's terms:
    // never costing an answer already found, never buying another major. Both
    // are empty by default, and an empty limit reads nothing.
    const auto work_spent = [&] {
        return opts_.common.max_factorizations &&
               st.record.out.counters.factorizations >= *opts_.common.max_factorizations;
    };
    const bool work_exhausted = !mj.converged && work_spent();
    // THE RESTORATION PHASE'S STALL, on the sub-driver only: a work limit of
    // the phase's own, labelled for the parent by `phase_.stall_fired`. The caller's
    // ceiling wins the label when both hold.
    const bool stall_exhausted = !mj.converged && !work_exhausted && mj.resto_stalled;
    const auto time_spent = [&] {
        return opts_.common.time_limit_seconds &&
               seconds_since(st.limits.limit_clock_start) >= *opts_.common.time_limit_seconds;
    };
    const bool time_exhausted = !mj.converged && time_spent();
    // THE EFFECTIVE MAJOR CAP, not opts_.max_iter. The
    // restoration phase reads it too (check_restoration_allowed, set_phase_options,
    // check_restored_point): a test that missed it there would let a capped solve enter
    // restoration it has no budget for.
    // THE LATCH JOINS THE CONJUNCTION, and this is the whole of
    // "the stop is honoured before the next build_subproblem": this test
    // is asked before run_major builds a subproblem, so an interrupt reaches the
    // ORDINARY terminal exit at the CURRENT iterate without a subproblem being
    // solved for it. `history.size() == major_iters + 1` therefore holds on an
    // interrupted solve exactly as it does on a capped one.
    // THE STOP TOKEN (SolveBudget::stop) joins it on the latch's
    // terms: never costing an answer already found, never buying another major.
    // A default token is a null test; a callback stop already latched wins the
    // label.
    const bool token_stop = !mj.converged && !st.limits.interrupted && budget.stop.stop_requested();
    // THE GUARD'S STALL ends the solve on the limits' terms: never costing an answer
    // already found, never buying another major.
    const bool guard_stall_exhausted = !mj.converged && mj.guard_stalled;
    // NO LIMIT WAS HIT: the stop, the probe/work/time ceilings, the phase's stall, the guard's
    // stall and the effective cap.
    const bool no_limit_hit =
        !st.limits.interrupted && !token_stop && !probe_exhausted && !work_exhausted &&
        !stall_exhausted && !time_exhausted && !guard_stall_exhausted &&
        iter + st.record.out.counters.restoration_iters < st.limits.eff_max_iter;
    // THE MOVE ONTO THE BOUNDS, after the work limits are polled: where only the bounds' price
    // times distance keeps x from passing, the variables it charges are moved onto their sides
    // and the whole test decides there. It costs one evaluation and no major.
    if (!mj.converged && no_limit_hit && try_move_onto_bounds(st, mj, seam)) {
        measure_iterate(st, mj, seam);
        mark_lower_feasible_point(st, mj); // x is another one
        mj.converged = true;
    }
    // x stands after an unjudged step: the prices are estimated again, once.
    if (!mj.converged && no_limit_hit && st.iterate.x_stood && fit_standing_prices(st, mj, seam)) {
        measure_iterate(st, mj, seam);
        mj.converged = true;
    }
    // THE CHECK AT THE END (ask_at_end) comes before the exit. It buys a subproblem, so a limit
    // that is reached and a stop that is pending are read although the test has passed, and the end
    // stands without it. As long as no step was accepted from the end the test passes here again.
    // Where no end is checked, a way down that is known is asked for all the same, in a smaller
    // region (IterateState::way_down_here); without that the solve ends here.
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
            // The one field that tells this exit apart from an
            // ordinary max_iter one. Set BEFORE finish() so it
            // reaches the returned counters and the ledger record.
            st.record.out.counters.diagnostics.probe_budget_stops = 1;
        }
        // THE LIMIT LABEL. A probe-budget or factorization stop is a WORK limit,
        // a deadline stop a TIME limit; precedence converged > interrupted >
        // work > time > cap. The point returned is the current iterate either way.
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
        // `!probe_exhausted`: a probe-budget stop takes the ORDINARY
        // kIterationLimit exit below even under budgeted mode, because the
        // two budgets promise opposite things -- see the 4-argument
        // solve()'s note, part 4.
        // `!mj.interrupted_exit` joins the guard for the reason the probe
        // budget's `!probe_exhausted` is there: an interrupt is a stop at the
        // CURRENT point, and common.return_best's best-by-(h, f) substitution would
        // hand back a different iterate than the one the caller stopped on.
        // Design section 2.5's precedence, in one expression:
        // converged > interrupted > probe-exhausted > cap.
        // WIDENED from the iteration cap to the work and time limits: the limit
        // status decides, by the shared rule. A probe-budget stop is not one (above).
        // `st.record.best.snap_valid`: the restoration order may have captured nothing,
        // and the phase then hands back its last point. The shared order captures the first
        // measured pass, so on every other driver the conjunct is true here.
        // `!guard_stall_exhausted`: the guard's stall reports the point the scaled test
        // passed at, the one its caller-unit verdict is about.
        if (!mj.converged && !probe_exhausted && !guard_stall_exhausted &&
            returns_best_point(st, mj,
                               st.limits.limit_exit != SolveStatus::kOptimal
                                   ? st.limits.limit_exit
                                   : SolveStatus::kIterationLimit)) {
            // BUDGETED MODE: the caller reports the best-by-(h, f) iterate
            // rather than the last one, and computes `best_is_current` from
            // `mj.row` and `st.record.best` -- both of which this major has finished
            // writing -- before it runs the terminal check.
            return MajorOutcome::kFinishBudgetBest;
        }
        // The ORDINARY terminal exit; `mj.converged` is what tells the caller
        // whether it is kOptimal or kIterationLimit, and it is preserved on the
        // bundle for exactly that read.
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

// THE STOP EXIT: the one exit of a major a stop ended, in exit_at_test_or_limit or on an abandoned
// subproblem. `token` selects kStopRequested over
// kCallbackStop. READ BEFORE THIS ROW'S OWN EVENT FIRES: a kStop returned on the
// terminal row is a no-op, the exit and the verdict were already decided.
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
    // A phase that has converged here and only the relative end test kept going can get no
    // further: it ends as converged, and the parent asks its checks.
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
    // Negation-safe: a NaN pred refuses the exit (the gates' own comparisons are negation-safe).
    return feasible && pred <= kNoiseFloorFactor * std::numeric_limits<double>::epsilon() *
                                   std::max(1.0, std::abs(f));
}

SqpSolverImpl::MajorOutcome SqpSolverImpl::end_major_at_nonfinite_point(SolveState &st,
                                                                        MajorState &mj,
                                                                        AssemblyEvalSeam &seam,
                                                                        Index iter) {
    // THE STOP REASON: the start point, or an iterate no rollback
    // could turn back, with the quantity named.
    st.limits.exit_reason =
        at_start_point(st) ? StopReason::kNonFiniteStart : StopReason::kNonFiniteIterate;
    st.limits.exit_detail = describe_nonfinite_point(st, iter);
    st.iterate.derivative_failure.clear();
    push_history(st, mj, mj.row);
    // Unless the caller's switch returns the best iterate. The objective held here was read at
    // this very point: where it exists it is reported, whatever scaling is on.
    missing_at_return_ = MissingValues{true, !std::isfinite(st.iterate.ev.f), true};
    st.record.out.status = SolveStatus::kNumericalError;
    st.record.out.x = st.iterate.x;
    detail::engine_rows(st.record.out).lambda_e = Vec::Zero(seam.me());
    detail::engine_rows(st.record.out).lambda_i = Vec::Zero(seam.mi());
    st.record.out.z = Vec::Zero(st.n);
    // THE ONE EXIT THAT DOES NOT ROUTE THROUGH `finish`, so the two
    // things that boundary does for a scaled solve are done here:
    // the objective is mapped back to the caller's units, and
    // the scaling report is written -- without which a scaled solve
    // would report `active == false` on this exit alone. The
    // multipliers need no map: they are cleared above, and the map of
    // zero is zero. `out.z` likewise.
    // An infinite objective is as unevaluated as a NaN one.
    st.record.out.f = missing_at_return_.f      ? std::numeric_limits<double>::quiet_NaN()
                      : st.solve_scaling.active ? st.iterate.ev.f / st.solve_scaling.obj
                                                : st.iterate.ev.f;
    record_scaling_report(st.record.out, st.solve_scaling, mj.kkt);
    // NaN, every one of them: this exit is reached exactly because
    // kkt.finite is false, and evaluate_kkt sets every residual to
    // NaN there rather than to the 0.0 a running maximum over NaN
    // entries would leave. The multipliers above are cleared for the
    // same reason this is not: a cleared multiplier is "no evidence",
    // and a zeroed residual would read as a converged one.
    record_terminal_kkt(st.record.out, mj.kkt);
    // No subproblem has ever been built here (this is a
    // start-point condition -- see the note in run_major),
    // so there is no activity to attribute -- AND NO USABLE
    // HAND-OFF AT ALL. The null `probe_ev`/`probe_x` is this
    // exit's own signal to make_warm_start (its THE UNEVALUABLE
    // EXIT note): no structure probe is attempted at a point the
    // model has just reported it cannot evaluate, and the object
    // comes back COLD (valid = false, hash 0) so that a caller
    // retrying from a CORRECTED x0 gets its own point honoured
    // instead of being pinned back onto this one. The fields
    // overwritten below are still populated, for a caller that
    // wants to inspect what the failed solve stood on.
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
        // THE SAME DROP `finish` APPLIES, so this exit's object is
        // symmetric with every other one a scaled solve emits.
        // Nothing downstream reads these fields off a
        // COLD object today -- `valid` is false here by construction --
        // but "benign because a consumer happens not to look" is not a
        // reason to leave scaled-space state sitting in a field whose
        // contract says caller-scale, and a future consumer that
        // inspects a failed solve's object would find it.
        drop_scaled_space_state(native);
    }
    // ASSEMBLED, AND THE CALLER TAKES IT FROM HERE: the terminal
    // exactly-once check and the move of `st.record.out` are the caller's, which
    // is what keeps this the one exit that bypasses `finish`.
    return MajorOutcome::kFinishManual;
}

// THE TERMINAL RECORD: an attempt that ENDS the solve -- a subproblem failure,
// the trust-region floor, a restoration phase that ended the solve or a refused one -- would
// otherwise sit on no record, since a record carries the attempt that reached its point and
// no point follows. One more record is pushed at the SAME point, exactly like a rejected
// attempt's: state unchanged, step members = the terminating attempt (step_norm 0). Reporting
// only: no counter moves, and the latch a callback could set on this record's event is put
// back -- the exit and its status were decided before the record existed.
SqpSolverImpl::MajorOutcome SqpSolverImpl::record_final_attempt(SolveState &st, MajorState &mj,
                                                                MajorOutcome outcome) {
    push_history(st, mj, mj.row);
    const bool interrupted = st.limits.interrupted;
    const bool stop_return_best = st.limits.stop_return_best;
    push_history(st, mj, mj.row);
    ++st.record.terminal_rows;
    st.limits.interrupted = interrupted;
    st.limits.stop_return_best = stop_return_best;
    return outcome;
}

std::string SqpSolverImpl::describe_nonfinite_point(const SolveState &st, Index iter) const {
    const std::string where =
        at_start_point(st) ? std::string(" at the start point") : fmt::format(" at major {}", iter);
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
    // THE POST-PUSH STOP POLL. The accepted row is
    // already in `history` and its event has fired; commit_step would
    // move the iterate. A stop latched by that event's callback, or a
    // requested stop token, is honoured HERE instead, so it spends no
    // further step: the solve returns the point the row describes -- the
    // iterate this major started from, whose evaluation and prices are
    // still `st.iterate.ev`, `st.iterate.lambda_*` and `mj.kkt` -- with the arguments the
    // ordinary terminal exit uses at that point. The history ends on this
    // row (qp_solved true, history.size() == major_iters). Stop path only:
    // without a latched stop and with a default token this is one bool
    // read and one null test.
    if (st.limits.interrupted || budget.stop.stop_requested()) {
        mj.interrupted_exit = true;
        mj.token_exit = !st.limits.interrupted;
        check_major_pushed_once(st.record, iter);
        // THE STEP IS NOT TAKEN, so nothing of its acceptance stands: the
        // funnel width an h-type acceptance tightened goes back (the
        // warm start below must describe x_k, not the untaken step), and the
        // acceptance counters bumped on the way here are undone, consistent
        // with steps_accepted, which commit_step owns and never reaches.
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
        // Unless x had passed the test before this major asked: no stop costs an answer.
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
    // No FRESH subproblem was solved at this exact iterate this
    // pass (the check runs before build_subproblem); `seed` (if
    // any) is the most recent QP solved AT this same x -- see
    // the WARM SEEDING note for why it always still describes
    // this x rather than some earlier one.
    check_major_pushed_once(st.record, iter);
    // A check that has found an answer has the later word on it.
    kernel_counts_.way_down_refused = mj.converged && st.iterate.way_down_here &&
                                      !detail::nothing_found(kernel_counts_.end.word) &&
                                      kernel_counts_.end.word != detail::EndWord::kWayDownLeft;
    if (mj.converged) {
        put_back_row_values(st.iterate);
    }
    {
        const bool guard_stall = !mj.converged && !mj.interrupted_exit && !mj.repeated_qp &&
                                 st.limits.limit_exit == SolveStatus::kStalled;
        // THE GUARD'S STALL NAMES THE MEASURE THAT REFUSED (v0.2.2): stationarity,
        // complementarity, or both, at the major that completed the window.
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
    // THE EVALUATION IS LIVE HERE: `st.iterate.ev` is at `st.iterate.x`, which is the
    // point being returned, and `mj.kkt` was measured from it this
    // pass. No stash had to be carried.
    return finish_here(st, mj, seam,
                       mj.converged          ? SolveStatus::kOptimal
                       : mj.interrupted_exit ? SolveStatus::kInterrupted
                       : st.limits.limit_exit != SolveStatus::kOptimal
                           ? st.limits.limit_exit
                           : SolveStatus::kIterationLimit);
}

SqpResult SqpSolverImpl::end_at_best_point(SolveState &st, MajorState &mj, AssemblyEvalSeam &seam,
                                           Index iter) {
    // BUDGETED MODE: report the best-by-(h, f) iterate rather than the
    // last one. `seed` is only this best point's own activity when the
    // best iterate IS the current one -- otherwise it describes a point the
    // returned x has moved away from (as with st.restoration.moved_x in
    // end_after_restoration).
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
    // `out` is a member of the solve state, not a local, so this is a
    // MOVE and not the copy the alias would otherwise make. Every other
    // exit already moves it into `finish`.
    return std::move(st.record.out);
}

SqpResult SqpSolverImpl::end_on_qp_failure(SolveState &st, MajorState &mj, AssemblyEvalSeam &seam,
                                           Index iter) {
    // No restoration was consulted on this path -- x is still
    // the pre-trial iterate `mj.qs` was solved at, so its own
    // activity (bound_state/ineq_active) is exactly the region
    // around the point being returned.
    // THE MINOR-CAP EXIT IS NOT AN ARITHMETIC FAILURE: a last QP stopped by its
    // minor-iteration cap ends the solve kStalled beside kSubproblemIterationLimit. Read
    // AFTER the cap retry and the elastic routing had their say (`mj.qs` is the answer
    // they left). Top level only: a restoration sub-solve's status is read by the
    // parent's status switch, which this relabel must not move. Same return-best
    // applicability as kNumericalError (return_best.h), so the point is unchanged.
    const bool minor_cap_exit = !is_restoration_sub_driver_ &&
                                st.limits.exit_reason == StopReason::kNone &&
                                mj.qs.status == QpStatus::kIterationLimit;
    // THE TRUST-REGION FLOOR EXIT is kStalled on every driver: the
    // parent's status switch reads a sub-solve's kStalled (the sufficient-reduction
    // resume).
    const bool floor_exit = st.limits.exit_reason == StopReason::kTrustRegionFloor;
    const SolveStatus qp_exit_status =
        (minor_cap_exit || floor_exit) ? SolveStatus::kStalled : map_status(mj.qs.status);
    publish_stop_at(iter,
                    st.limits.exit_reason != StopReason::kNone ? st.limits.exit_reason
                    : minor_cap_exit ? StopReason::kSubproblemIterationLimit
                                     : StopReason::kSubproblemFailure,
                    st.limits.exit_detail);
    check_major_pushed_once(st.record, iter);
    // THE NON-FINITE SUBPROBLEM EXIT CLEARS THE MULTIPLIERS,
    // as the non-finite evaluation exit does and as the interior-point
    // engine's non-finite exits do: the point's derivatives are not
    // finite, so no price at it is evidence. The residuals stay what was
    // measured at the point.
    if (returns_best_point(st, mj, qp_exit_status)) {
        return finish_best(st, mj, seam, qp_exit_status, false);
    }
    const bool nonfinite_exit = st.limits.exit_reason == StopReason::kNonFiniteStart ||
                                st.limits.exit_reason == StopReason::kNonFiniteIterate;
    // The Hessian alone may have failed: the point is then still measurable.
    if (!mj.kkt.finite || !jacobian_values_finite(st.iterate.ev)) {
        missing_at_return_ = MissingValues{true, !std::isfinite(st.iterate.ev.f), true};
    }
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
               // Live, like the current-iterate exit: no trial was
               // taken, so `st.iterate.ev` is still at `st.iterate.x`.
               // THE DUAL HALF IS UNMEASURED WHEN THE PRICES WERE CLEARED: `mj.kkt` was
               // measured at the prices the lines above discarded, and the exported z is
               // zeroed below, so a stationarity or complementarity read off it would
               // describe prices the caller is not handed. The primal half stands.
               stash_declared_diagnostics(st.iterate.ev, mj.kkt, st.iterate.x, st.iterate.lambda_i,
                                          seam.lower(), seam.upper(), !nonfinite_exit,
                                          opts_.common.feasibility_tol));
    if (nonfinite_exit) {
        // After the diagnostics, which no longer describe z on this exit (above).
        clear_bound_prices(finished);
    }
    return finished;
}

SolveStatus SqpSolverImpl::map_status(QpStatus) {
    // Not the word "infeasible": that is said of a point which passed the tests of the infeasible
    // exit (enter_restoration), and a subproblem's answer is not asked them. No solve gets here
    // with it: the elastic tier takes every infeasible subproblem.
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
    // THE ELASTIC REQUESTER'S ACTIVITY SOURCE IS `seed`, NOT `qs`: qs_e
    // (the elastic re-solve) is in the AUGMENTED (original + slack)
    // variable space, so it is never a valid activity source there.
    // This is the one restoration exit that falls back to the prior
    // seed, which is why it has a tag of its own (unless restoration
    // moved x away from what the seed describes; see
    // st.restoration.moved_x's own note).
    // THE OTHER THREE REQUESTERS HAND BACK A QP IN THE ORIGINAL
    // VARIABLES -- a failed solve's activity at the floor, or the
    // rejected trial's own kOptimal solution -- and it still describes
    // the region around x unless restoration itself moved x.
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
        // THE PARENT'S LATCH OUTRANKS THE PHASE'S VERDICT.
        // A stop taken inside restoration makes this
        // an INTERRUPTED exit of the caller's solve, at the point the
        // parent holds now that restoration has returned; what the
        // sub-solve itself reached is a fact about the SUB-SOLVE.
        // `infeasibility_certified` stays false: it is tried on a
        // kInfeasible result only. (A latch raised on a converged
        // phase's own terminal row never reaches here.)
        mj.interrupted_exit ? SolveStatus::kInterrupted : st.restoration.status, st.iterate.x,
        st.iterate.lambda_e, st.iterate.lambda_i, st.restoration.kkt, st.restoration.f,
        make_warm_start(seam, activity, st.subproblem.qp, st.subproblem.qp_built, &st.iterate.ev,
                        &st.iterate.x, st.iterate.delta, st.record.last_dual_mu,
                        opts_.qp.primal_regularization, st.globalization.strategy.get(),
                        engine_->hot_state()),
        // THE STASH FOLLOWS THE POINT, exactly as `moved_x` decides
        // everything else on this arm: restoration's own, taken at the
        // restored point inside enter_restoration, when it moved x;
        // the live one at the unchanged `st.iterate.x` when it did not.
        st.restoration.moved_x
            ? st.restoration.diag
            : stash_declared_diagnostics(st.iterate.ev, mj.kkt, st.iterate.x, st.iterate.lambda_i,
                                         seam.lower(), seam.upper(), !st.restoration.duals_cleared,
                                         opts_.common.feasibility_tol),
        st.restoration.multipliers_are_caller_scale));
}

// THE KEPT END, where the solve went on from an optimal end (ask_at_end) and has not
// reached a lower point, or has converged to an end that is no better.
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

// Otherwise the status says how the rest ended, and the point is that status's own.
void SqpSolverImpl::record_optimum_not_returned(SolveState &st) {
    const double f = st.end_check.kept->row.f;
    kernel_counts_.end.f_left_behind = st.solve_scaling.active ? f / st.solve_scaling.obj : f;
    kernel_counts_.end.still_falling = st.end_check.since.falling;
}

SqpResult SqpSolverImpl::finish_best(SolveState &st, const MajorState &mj, AssemblyEvalSeam &seam,
                                     SolveStatus status, bool may_seed) {
    // Those were the current iterate's, not the best one's.
    missing_at_return_ = MissingValues{};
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
        // THE BEST POINT'S OWN STASH, taken when it was captured.
        st.record.best.diag);
}

// LAST POINT OR BEST POINT: the one place that decides it, for every end without an answer.
//
// A stop returns the best point only where the callback asked for it (kStopReturnBest); a stop
// token never does. Any other status asks the option `return_best` (detail::return_best_applies);
// kInfeasible never substitutes. Where no point was recorded, the last one is returned.
//
// THE CURVATURE-SWITCH RUN'S SWITCH EXIT HANDS BACK NO BEST POINT: a run
// told to switch that took the switch ends at its switch point -- the iterate
// the parent restarts the phase from on the regularized model. The best-h
// hand-back is for the run whose result the resume gates read. Handed back from
// the switch run, the best captured point (YORKNET 055-057: h 23136, the switch point
// being a later, phase-infeasible iterate) started a restart that cost ~690 factorizations
// a major, hit the stall window and ended the solve at major 1. A switch run that ends
// otherwise (a limit, a stall) is the phase's only run and keeps the hand-back.
bool SqpSolverImpl::returns_best_point(const SolveState &st, const MajorState &mj,
                                       SolveStatus status) const {
    if (!st.record.best.snap_valid) {
        return false;
    }
    if (status == SolveStatus::kInterrupted) {
        return st.limits.interrupted && st.limits.stop_return_best && !mj.token_exit;
    }
    if (phase_.stop_on_qp_failure &&
        st.record.out.counters.diagnostics.restoration_curvature_switches > 0) {
        return false;
    }
    return detail::return_best_applies(opts_.common.return_best, status);
}

// The point at hand, whose evaluation, prices and measurement are still `st.iterate.ev`,
// `st.iterate.lambda_*` and `mj.kkt`.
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

// THE EXITS THAT CLEAR THE ROW MULTIPLIERS clear the bound prices with them, in the
// warm start too: z is grad L's at the discarded ones.
void SqpSolverImpl::clear_bound_prices(SqpResult &finished) {
    finished.z.setZero();
    detail::SqpWarmAccess::mutable_state(finished.sqp_warm_start).z.setZero();
    finish_record_.cleared_prices = true;
}

// THE LAST MAJOR'S OWN EXACTLY-ONCE CHECK. The check at the top of the loop (sqp_solver.cpp)
// never sees the major the solve LEAVES from -- there is no next entry,
// so every end of the solve must call this one first.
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
    // A VALUE, NOT A REFERENCE INTO THE SEAM, and the distinction is
    // load-bearing rather than stylistic. The caller-scale re-measurement below
    // puts the seam back to the identity for the length of one evaluation; a
    // reference here would ALIAS the member being overwritten, so every later
    // read of `sc` would see the identity and the restore would hand the
    // identity back instead of the factors. Free when inactive -- both factor
    // blocks are then empty.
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
    // ===================================================================
    // THE PROBLEM-SCALING UNSCALE, FIRST AT THIS BOUNDARY. Everything below
    // this block -- the sign sweep, the terminal-KKT record, the warm-start
    // capture -- then operates on CALLER-scale values, which is what makes
    // their contracts hold unchanged whether the solve was scaled or not.
    //
    // BEFORE THE SIGN SWEEP, DELIBERATELY, and it matters for the
    // disclosure rather than for the repair. A positive diagonal scaling cannot
    // change a multiplier's SIGN, so which entries the sweep clamps is the same
    // either way; but `ssn_sign_sweep_max` records a MAGNITUDE, and the sweep's
    // disclosure bounds the reported stationarity gap by that magnitude times
    // the largest column sum of |Ji| over the cut rows. Both halves of that product must be in one
    // space for the bound to mean anything, and the space the stationarity is reported in is the
    // caller's.
    // ===================================================================
    // NOT `multipliers_are_caller_scale`: at the restoration exit that adopts
    // the sub-solve's own selectors, these blocks never entered the scaled
    // space -- that sub-solve ran unscaled over the raw model -- so mapping
    // them would divide a caller-scale price by `sf` a second time. See the
    // parameter's own contract (sqp_solver.h).
    if (sc.active && !multipliers_are_caller_scale) {
        // lambda_j = s_j * lambda~_j / sf, z = z~ / sf -- the ENGINE->CALLER
        // direction of problem_scaling.h's multiplier map. The bound duals
        // carry only sf because no bound was scaled.
        sc.to_caller_multipliers(detail::engine_rows(out).lambda_e,
                                 detail::engine_rows(out).lambda_i);
    }
    // THE SIGN SWEEP, AT THE ONE EXPORT BOUNDARY THIS DRIVER
    // HAS. See sweep_negative_face_prices' own contract (sqp_solver.h) for
    // the repair, for the measurement that ruled OUT sweeping at the adoption
    // site instead, and for what this placement leaves behind; only the
    // mechanics are here.
    //
    // THREE PRODUCERS, and
    // the registration is this line plus the placement it describes:
    //   1. `ssn_result_to_qp_solution` -- a certifying SSN exit's own prices;
    //   2. `QpEngine::refine_on_face`  -- the tier-3 face pricing, which is
    //      where the historic negative prices actually came from;
    //   3. the INTERIOR-POINT TIER -- a producer of the FACE, not of prices: it never
    //      exports its own barrier duals (every route replaces them), so the third-producer
    //      pin measures the refine-ACCEPTED path where its classification decides pricing.
    // ALL THREE PASS THROUGH THIS ONE CALL, and that is the whole of what
    // makes the disclosed caveat below ("terminal KKT is measured at PRE-sweep
    // multipliers") true with three producers rather than two: there is no
    // second export boundary for a third producer to have missed. The
    // executable guard is tests/sqp/test_sqp_solver.cpp's
    // SqpSolverSignSweep.ACorrectlySignedSolveSweepsNothingUnderEveryKernel,
    // which now runs all three modes, and the kIpqp arm of
    // test_ipqp_dispatch.cpp's export pins.
    //
    // BEFORE `record_terminal_kkt` in program order but NOT before the
    // measurement it records: `kkt` was computed by the caller, at the
    // multipliers the solve actually reached. That is deliberate and it is
    // the whole of the cost -- a solve with `ssn_sign_swept > 0` reports a
    // stationarity taken at prices its own `lambda_i` no longer holds, off by
    // at most `ssn_sign_sweep_max` times the largest column sum of |Ji| over the
    // cut rows. THE STATUS IS HELD AGAINST THE RETURNED PRICES at the end of this
    // function.
    // THE PRE-SWEEP CALLER-SCALE MULTIPLIERS, held for the re-measurement below
    // so that the four terminal columns mean the SAME thing whether the solve
    // was scaled or not. sqp_solver_types.h's sign-sweep qualification says they describe the
    // PRE-sweep multipliers; measuring the scaled path at the POST-sweep ones
    // would quietly make that text false for exactly the solves this layer
    // touches. Empty, and free, when the solve is unscaled.
    const Vec pre_sweep_lambda_e = sc.active ? detail::engine_rows(out).lambda_e : Vec();
    const Vec pre_sweep_lambda_i = sc.active ? detail::engine_rows(out).lambda_i : Vec();
    // Filled only on the scaled re-measurement arm below; the unscaled path --
    // the shipped default, and every path the U0 replay covers -- reports the
    // caller's stash unchanged, because the space the solve ran in IS the
    // caller's.
    DeclaredDiagnosticsStash caller_scale_declared;
    const Index cut_before = out.counters.diagnostics.ssn.ssn_sign_swept;
    sweep_negative_face_prices(detail::engine_rows(out).lambda_i, out.counters.diagnostics.ssn);
    const bool prices_cut = out.counters.diagnostics.ssn.ssn_sign_swept > cut_before;
    out.f = sc.active ? f / sc.obj : f;
    // THE REPORT, and the two residuals it reconciles. `kkt` was measured in
    // the space the solve ran in, so on a scaled solve it is the SCALED
    // residual -- the number the convergence test actually gated on, which is
    // recorded as such -- and the four terminal fields are then RE-MEASURED at
    // the caller's scale, because SqpOptions::row_scaling promises they
    // describe the problem the caller posed. One extra evaluation, on the
    // scaled path only.
    record_scaling_report(out, sc, kkt);
    bool bound_prices_reformed = false;
    if (sc.active && !missing_at_return_.measurable(rests_on_rows(status))) {
        // The solve ended because the model could not be evaluated here: not asked again, and
        // reported as a measurement that failed. What is held is in the engine's units.
        // DEFENSIVE: today such a point has no finite KKT measurement either, and the arms below
        // would not evaluate it; this guards against asking again should one be finite.
        // A missing objective is NaN in `f` already (trial_values, read_rows_then_objective).
        out.z = multipliers_are_caller_scale ? kkt.z : Vec(kkt.z / sc.obj);
        clear_diagnostics(out);
    } else if (sc.active && kkt.finite && x.allFinite()) {
        // THE EVALUATION IS TAKEN UNSCALED RATHER THAN SCALED-THEN-INVERTED.
        // Multiplying by a factor and dividing it back out is NOT the identity
        // in floating point, and these four columns are compared against
        // independent measurements of the caller's own model -- so the seam is
        // put back to the identity for the length of one evaluation and
        // restored, which makes the result bit-for-bit what an unscaled solve
        // would have measured. Restored unconditionally: `capture_completed_
        // warm_start` reads this seam after solve_impl returns.
        seam.install_scaling(detail::ProblemScaling{});
        const FinalMeasurement measured = final_measurement(
            seam, rests_on_rows(status), x, pre_sweep_lambda_e, pre_sweep_lambda_i,
            opts_.common.feasibility_tol, missing_at_return_.f, missing_at_return_.gradient,
            out.evaluation_errors);
        ++out.counters.evals_full;
        const NlpEval &caller_ev = measured.ev;
        const SqpKkt &caller_kkt = measured.kkt;
        // THE OBJECTIVE READ HERE, or NaN, for the reason just given: the held one is
        // (f * sc.obj) / sc.obj, which need not be the caller's in the last digit.
        out.f = caller_ev.f;
        if (multipliers_are_caller_scale && status == SolveStatus::kInfeasible &&
            column_caller_seam_ == nullptr) {
            finish_record_.returned_rows = detail::linearized_rows(x, caller_ev);
        }
        record_terminal_kkt(out, caller_kkt);
        // THE BOUND PRICES COME FROM THAT SAME MEASUREMENT, not from a
        // divide-back of the engine's. `z` is a coordinate of `grad_lag`, which
        // is precisely what was just re-measured on the caller's own model and
        // for exactly the reason stated above -- multiplying by a factor and
        // dividing it back is not the identity in floating point. Taking it
        // here puts `out.z` on the same footing as the four residuals beside
        // it, so the round trip holds to the same standard rather than to a
        // looser one.
        //
        // EXCEPT AT THE ADOPTING RESTORATION EXIT, where `kkt.z` is not a
        // measurement of this model at all: it is the feasibility problem's own
        // bound price, deliberately substituted for the subgradient certificate
        // (see that exit's note on why grad L's bound price would be wrong
        // there), and it is already in the caller's units.
        //
        // ASSIGNED BEFORE THE SHARED DIAGNOSTICS BELOW,
        // which read it: an earlier version computed them from `caller_kkt.z` and then
        // returned a DIFFERENT bound price on this one exit.
        //
        // AND A MEASUREMENT WITHOUT THE GRADIENT HAS NO PRICE TO GIVE: the engine's own,
        // formed with the gradient of the iterate's evaluation at this point, is mapped back
        // instead, as on the arm below. Never one formed without the gradient, which would be
        // finite and wrong.
        if (multipliers_are_caller_scale) {
            out.z = kkt.z;
        } else if (caller_kkt.finite && measured.gradient_measured) {
            // FORMED AT THE RETURNED PRICES where one was set to 0: the measurement was taken at
            // the prices before. The same evaluation; no model call.
            out.z = prices_cut ? evaluate_kkt_without_objective(seam, caller_ev, x,
                                                                detail::engine_rows(out).lambda_e,
                                                                detail::engine_rows(out).lambda_i,
                                                                opts_.common.feasibility_tol)
                                     .z
                               : caller_kkt.z;
        } else {
            out.z = kkt.z / sc.obj;
        }
        // AND THE SHARED DECLARED DIAGNOSTICS FROM THE SAME MEASUREMENT, not
        // from the stash. The stash was taken in the space the solve RAN in;
        // these four are contractually in the CALLER's units, and this arm is
        // the one place a caller-scale evaluation of the returned point exists.
        // The seam is at the identity here, so `lower()`/`upper()` are the
        // declared box either way -- the box is not scaled.
        //
        // AT THE RETURNED DUALS, which is where these four
        // part company with the terminal columns above. Those describe the
        // PRE-SWEEP multipliers by disclosure; the SHARED four are
        // contractually a statement about the values this call RETURNS, so
        // they are taken at `out.lambda_e`, `out.lambda_i` (POST-sweep) and
        // `out.z` (the price that leaves, certificate or measurement).
        //
        // Through the FULL-ARGUMENT door rather than through `grad_lag`: the
        // gradient inside `caller_kkt` was folded at the pre-sweep prices, so
        // it is the one part of this measurement that cannot be reused at the
        // exported ones. `caller_ev` carries grad, Je and Ji at `x`, none of
        // which depends on a multiplier, so the re-fold is exact and costs no
        // model call.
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
        // A NON-FINITE measurement is not re-measured: nothing was measured at
        // that point in either space, and the NaN row `record_terminal_kkt`
        // writes says exactly that. An unscaled solve takes this arm always,
        // and takes it having done no extra work at all.
        record_terminal_kkt(out, kkt);
        // THE BOUND PRICES BELONG TO THE RETURNED ROW PRICES: where the sweep set one to 0 they
        // are formed again, from the grad L the stash formed there. Not where the prices are
        // restoration's own, adopted as they stand.
        const auto &rows = detail::engine_rows(out);
        if (prices_cut && !sc.active && !multipliers_are_caller_scale && stash.swept_measured &&
            stash.lambda_i_swept_at.size() == rows.lambda_i.size() &&
            (stash.lambda_i_swept_at.array() == rows.lambda_i.array()).all() &&
            stash.z_at.size() == out.z.size() && (stash.z_at.array() == out.z.array()).all()) {
            out.z = stash.z_reformed;
            bound_prices_reformed = true;
        }
    }
    // The point/multipliers make_warm_start's caller reports are exactly
    // the ones being finished here -- see SqpWarmState's own note on why a
    // failed solve's point is still safe to carry.
    warm.x = x;
    // THE EXPORTED VECTORS, not the parameters. `out.lambda_e` is the parameter
    // mapped back to the caller's units and `out.lambda_i` is that AND
    // the sign sweep; on an unscaled solve both are the parameters unchanged,
    // which is why this reads identically at the shipped default.
    //
    // THE SWEPT VECTOR for the inequality block specifically: the warm start is
    // the half of this export that reaches the crossover currency
    // (`WarmStart::iq_lmults_`) and, through it, an interior-point
    // inequality seed. Reading the `lambda_i` PARAMETER here would leave exactly
    // the leak the sign sweep exists to close -- and, on a scaled solve, would additionally hand a
    // consumer engine-scale prices labelled as caller-scale ones.
    warm.lambda_e = detail::engine_rows(out).lambda_e;
    warm.lambda_i = detail::engine_rows(out).lambda_i;
    warm.z = detail::warm_start_prices(out.z);
    if (sc.active) {
        // THE EXPORTED CURRENCY IS CALLER-SCALE, values and hints only; the
        // scaled-space algorithmic state goes to its sentinels. See
        // drop_scaled_space_state, which the non-finite-iterate exit shares.
        drop_scaled_space_state(warm);
    }
    out.sqp_warm_start = detail::SqpWarmAccess::wrap(std::move(warm));

    // ===================================================================
    // THE SHARED BASE. Everything above filled this engine's own
    // fields; these are the ones a caller reads without knowing which engine
    // produced them.
    //
    // NO EVALUATION IS TAKEN HERE. The four diagnostics and the two constraint
    // blocks come from a stash taken where the returned point's evaluation was
    // live -- or, on a scaled solve, from the caller-scale re-measurement this
    // function was already taking. An exit that could not measure its point
    // leaves the defaults: NaN and empty, never zeros.
    // ===================================================================
    const DeclaredDiagnosticsStash &declared =
        caller_scale_declared.measured ? caller_scale_declared : stash;
    // NEVER THE STASH on a scaled solve: it is in the engine's units.
    if (declared.measured && (!sc.active || caller_scale_declared.measured)) {
        set_result_residuals(out, declared, bound_prices_reformed);
    }

    // A SUCCESS STATUS HOLDS AT THE MULTIPLIERS THAT ARE RETURNED. The cut moves grad L by
    // Ji^T (cut - lambda_i): each price was inside the dual-sign tolerance, their sum over a shared
    // column need not be. The cut can break two conjuncts, stationarity and a bound's price times
    // its distance (both read grad L); it lowers the rows' |lambda_j| max(0, -cI_j) and leaves no
    // wrong sign.
    // The engine's multipliers with the same cut (the row and objective factors are positive).
    const Vec cut_lambda_i = prices_cut ? Vec(lambda_i.cwiseMax(0.0)) : lambda_i;
    const bool caller_units = sc.active || column_units_ != nullptr;
    // THE ACCEPTABLE LABEL (SqpOptions::termination). A failure exit whose RETURNED point
    // passes the acceptable tier is reported kAcceptable, stop reason kNone, the exit it came
    // from named in the detail -- the IPM's shape (resolve_ipm_phase_status: a stall at an
    // acceptable iterate is kAcceptable). A label only: read here, after every field above is
    // final, it moves no iterate; on a scaled solve its caller-unit half (below) takes one
    // evaluation, counted in evals_full. Stationarity and complementarity are the
    // convergence test's own (engine) measure, and on an unscaled solve stationarity and the
    // bounds' products again at the returned x, multipliers and z (a failed restoration can hand
    // back the feasibility problem's z with no price cut; the cut only lowers the rows' products);
    // the two feasibility halves are the declared,
    // caller-unit ones just written (NaN when unmeasured, which fails the test). Top level only:
    // a restoration sub-solve's status is read by the parent's switch. The best iterate is
    // dropped as attach_best_iterate drops it for any kAcceptable, unless it is the returned point
    // (returned_best_iterate implies best_iterate).
    // THE GUARD'S STALL EXIT is labelled on the caller-unit stationarity it stopped on
    // (caller_guard_acceptable): the engine's passed the scaled test there and says nothing.
    // THE CALLER'S UNITS ON A SCALED SOLVE (v0.2.2): the engine's stationarity and
    // complementarity are the caller's times the objective factor (and, for stationarity, the
    // column factor), so a scaled solve's labelled point must also pass both tolerances in the
    // caller's units -- stationarity by the guard the convergence test applies at
    // optimality_tol on a scaled solve, here at acceptable_stationarity_tol.
    const SqpTerminationOptions tier = detail::effective_acceptable_tolerances(opts_);
    // The bounds' price times distance at the returned x and z: evaluate_kkt's rule, z for grad L.
    NlpEval at_z;
    at_z.grad = out.z;
    at_z.all_finite = true;
    if (!is_restoration_sub_driver_ && !missing_at_return_.any() &&
        detail::sqp_exit_is_labelable(out.status, last_stop_reason_) &&
        (last_stop_reason_ != StopReason::kCallerStationarityStalled ||
         st.record.caller_guard_acceptable) &&
        detail::sqp_point_acceptable(kkt, detail::engine_rows(out).feasibility_e,
                                     detail::engine_rows(out).feasibility_i, tier) &&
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
        // AND kOptimal, which was decided at the prices before the cut: where the returned ones
        // miss optimality_tol the point is kAcceptable if that tier holds at them, else kStalled.
        // On an unscaled solve that is `stationarity`, already measured at the returned
        // multipliers; on a scaled one the guard that decided kOptimal, read at the cut prices
        // from the evaluation in hand (a converged solve's is at the returned point). Nothing is
        // evaluated, and the point stays the converged one, whatever return_best says.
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
                                             detail::engine_rows(out).feasibility_i, tier) &&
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
    // THE PRIMAL HALF, unconditionally: `feasibility`
    // and the two blocks read ce, ci, x and the declared box, not one
    // price between them, so nothing that happens to a multiplier after
    // the stash was taken can make them describe a different point.
    detail::engine_rows(out).feasibility_e = declared.d.feasibility_e;
    detail::engine_rows(out).feasibility_i = declared.d.feasibility_i;
    out.feasibility =
        detail::combine_feasibility(declared.d.feasibility_e, declared.d.feasibility_i);
    detail::engine_rows(out).ce = declared.ce;
    detail::engine_rows(out).ci = declared.ci;
    // THE DUAL HALF ONLY WHEN IT DESCRIBES THE PRICES THIS CALL RETURNS.
    // Two things move a price between a stash and this
    // line -- the scaling layer's engine->caller map and the sign sweep -- and a
    // third clears the multipliers outright (the failed-restoration-
    // evaluation arm, which marks its stash `duals_measured == false`).
    // Where the prices moved and no measurement at the moved ones exists,
    // `stationarity` and `complementarity` are UNMEASURED at the returned duals
    // and say so; they are never reported at prices the caller is not being
    // handed. The sign sweep's move is measured in the stash (below). On the scaled arm the
    // re-measurement above was taken at the exported prices outright, so
    // this holds there by construction rather than by comparison.
    //
    // This is what retires an earlier caveat in sqp_solver_types.h. The old
    // ENGINE measurements (`sqp_stationarity` and friends) keep their own
    // pre-sweep disclosure, which is theirs to make; the shared contract
    // does not inherit it.
    const bool duals_are_the_returned_ones =
        declared.duals_measured &&
        declared.lambda_i_at.size() == detail::engine_rows(out).lambda_i.size() &&
        declared.z_at.size() == out.z.size() &&
        (declared.lambda_i_at.array() == detail::engine_rows(out).lambda_i.array()).all() &&
        (declared.z_at.array() == out.z.array()).all();
    // OR AT THE SWEPT PRICES the stash measured for exactly this case: the
    // sign sweep is the one thing that moves a price on the unscaled arm, and the stash
    // already holds the dual half at the vector it exports.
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
    // The same export-boundary sign repair the primary point's inequality prices
    // get, so a best iterate returned as the primary carries what it would
    // carry on any other exit. Its disclosure counters are the primary's, not
    // the snapshot's, so the sweep's own are discarded.
    Vec lambda_i = record.best.rows_lambda_i;
    SsnCounters discarded;
    sweep_negative_face_prices(lambda_i, discarded);
    // Into the row space by the event's own maps.
    detail::compose_event_lambda(callback_rows_, record.best.rows_lambda_e, lambda_i, best.lambda);
    detail::compose_event_rows(callback_rows_, best.x, record.best.rows_ce, record.best.rows_ci,
                               best.g, best.row_violation);
    detail::split_bound_multipliers(best.z, best.z_lower, best.z_upper);
}

void SqpSolverImpl::settle_verdict(SqpResult &out, bool verdict_measured, const std::string &why) {
    if (out.status == SolveStatus::kAcceptable && finish_record_.before_label) {
        // THE LABEL IS TAKEN BACK: the exit it was put on said why the iteration ended, and that
        // stays true.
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
    // Each comparison in the negation-safe form: a NaN reading fails it.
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
    // An unscaled solve's engine units are the caller's: sqp_point_acceptable has read them.
    if (!sc.active && column_units_ == nullptr) {
        return true;
    }
    // The restoration exit that adopts the feasibility problem's own prices hands back caller-
    // scale multipliers of another problem: no engine-unit measurement of this one exists to map,
    // so the label fails closed there.
    if (multipliers_are_caller_scale || x.size() != seam.n() || lambda_e.size() != seam.me() ||
        lambda_i.size() != seam.mi() || !x.allFinite()) {
        return false;
    }
    // An EvaluationError here is a failed trial evaluation (trial_full: counted in
    // evaluation_errors, the read charged to evals_full either way): the label fails closed and
    // the exit keeps its failure status.
    const NlpEval ev =
        trial_full(seam, x, lambda_e, lambda_i, out.evaluation_errors, "at the returned point");
    ++out.counters.evals_full;
    if (column_units_ != nullptr && !model_values_finite(ev)) {
        // THIS WAS THE COLUMN LAYER'S MEASUREMENT of the point, then: it asks for nothing again.
        missing_at_return_ =
            MissingValues{!rows_finite(ev), !std::isfinite(ev.f), !ev.grad.allFinite()};
        // map_column_scaled_answer reads the mark and sets a missing `f` to NaN.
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
    // The complementarity |lambda_j| max(0, -cI_j) is the caller's times the objective factor
    // (the row factors cancel; no column factor enters a row's value), and so is a bound's price
    // times its distance, over the engine's active set (`k`) and the caller's (the guard).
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

// THE LAST WORD ON A SCALED SOLVE. The success tests divide an already summed, scaled grad L by the
// factors, which where its terms cancel is not what the caller's functions give. So the word is
// held against the measures this result returns: stationarity, the two feasibility halves and
// `convergence.complementarity`, the one-sided reading the tolerances speak of (`complementarity`
// is two-sided, at any distance). A NaN fails.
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

// THE ONE PLACE `infeasibility_certified` IS SET (sqp_solver_impl.h has the conditions).
void SqpSolverImpl::prove_returned_infeasibility(const AssemblyEvalSeam &caller_seam,
                                                 SqpResult &out) {
    const std::optional<detail::LinearizedRows> rows =
        std::exchange(finish_record_.returned_rows, std::nullopt);
    if (out.status != SolveStatus::kInfeasible || !rows) {
        return;
    }
    // The weights are the feasibility problem's prices. Any other source of weights can be tried in
    // the same way after this one: the check judges each by itself. It refuses rows of a point
    // other than the returned one: those of a restored point that was given up say nothing here.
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
    // TRUE ON EVERY EXIT BUT ONE -- see THE UNEVALUABLE EXIT below, and
    // sqp_warm_state.h's `valid` note, which documents that exception as the
    // boundary of its "a failed solve's point is still safe evidence"
    // contract. A null `probe_ev` IS that exit.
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

    // Only a FunnelStrategy exposes a width to read (funnel.h's
    // GlobalizationStrategy has no such virtual); a caller-supplied
    // strategy of another type, or one not yet reset(), leaves the
    // "unset" sentinel.
    if (const auto *funnel = dynamic_cast<const FunnelStrategy *>(strategy)) {
        if (funnel->initialized()) {
            w.funnel_width = funnel->width();
        }
    }
    w.tr_radius = delta;
    w.primal_delta = primal_delta_eff;
    w.dual_mu = dual_mu_eff;
    // THE ZERO-MAJOR EXIT: no subproblem was built, and the middle branch hashes the
    // structure one would have (subproblem_structure_hash). It makes no model call.
    // The last branch is THE UNEVALUABLE EXIT: no probe, and the hash
    // stays at sqp_warm_state.h's sentinel on an object already marked cold.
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

// Marks @p out the interrupted partial both recorders keep.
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
        // UNMEASURED: the exception may have arrived mid-evaluation, so no
        // evaluation at this point is trusted.
        rows.ce.resize(0);
        rows.ci.resize(0);
        rows.feasibility_e = nan;
        rows.feasibility_i = nan;
        out.z.resize(0);
        // EXCEPT `z` (as the interior-point engine hands its bound duals back):
        // the bound part of grad L at the returned x and multipliers, read off the
        // iterate's own evaluation when that evaluation is the iterate's, complete
        // and finite. A model call is never made here.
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
        // INTO THE CALLER'S UNITS AND VARIABLES, as `finish` and the column
        // layer map an ordinary exit -- without its re-measurement.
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
        // UNMEASURED, as in record_interrupted_solve.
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

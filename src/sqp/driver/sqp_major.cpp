// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// sqp_major.cpp -- one iteration, from the measured point to the accepted or rejected step.
// `run_major` lists the steps. Decided here: in which order a failed subproblem's step, the elastic
// ladder, a retry and a restoration are tried (`route_failed_qp_answer`), whether a trial step is
// taken or corrected (`judge_step`), the radius, the best point so far (`track_best`), and whether
// a step to a point without finite derivatives is taken back. `commit_step` takes an accepted step.
// Not here: the subproblem (sqp_subproblem.cpp) and its engine (sqp_qp_engines.cpp), the retry of a
// failed one (sqp_qp_failure.cpp), most ends of the solve (sqp_termination.cpp).

#include <algorithm>
#include <cassert>
#include <chrono>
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

#include <hven/detail/model/problem_access.h>
#include <hven/detail/solver/result_message.h>
#include <hven/detail/solver/return_best.h>
#include <hven/detail/sqp/asked_subproblems.h>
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

#include "sqp_elastic_ladder.h"
#include "sqp_evaluation.h"
#include "sqp_qp_engines.h"
#include "sqp_record.h"
#include "sqp_solver_internal.h"
#include "sqp_subproblem.h"

namespace hven::detail {

// One iteration, from the measurement at x to the decision that the caller acts on. Its row is
// pushed before this returns, here or in the function that ends the iteration. The row of an
// accepted step is pushed before the step is committed, so that a stop its callback asks for can
// still prevent it (end_after_commit_stop).
SqpSolverImpl::MajorOutcome SqpSolverImpl::run_major(SolveState &st, MajorState &mj,
                                                     AssemblyEvalSeam &seam,
                                                     NlpModelAssembly &nlp_assembly,
                                                     const detail::SqpWarmState &warm,
                                                     const SolveBudget &budget, Index iter) {
    // No model call.
    mj.kkt =
        measure_kkt(seam, st.iterate.ev, st.iterate.x, st.iterate.lambda_e, st.iterate.lambda_i);

    mj.row.trial = iter;
    // The configured engine; the dispatch of the subproblem puts in the one that was used.
    mj.row_qp_mode = trace_mode_of(opts_.qp_mode);
    measure_iterate(st, mj, seam);

    // A value or a derivative is not finite at x: it can be neither tested nor left by a step. So
    // at the start point, or after a step: a trial is judged by its values, before its derivatives
    // are known. That step is taken back if possible.
    if (!mj.kkt.finite) {
        return roll_back_nonfinite_step(st, mj, iter)
                   ? MajorOutcome::kContinue
                   : end_major_at_nonfinite_point(st, mj, seam, iter);
    }

    // Here and not before the loop: reset() refuses a violation that is not finite.
    if (!st.globalization.funnel_started) {
        start_globalization(st, mj, warm);
    }

    // Before the test, so that a restored iterate is the one that is recorded and tested. Also in
    // the iteration that switches the mode on: its start point is the first best iterate.
    if (st.globalization.full_step_funnel != nullptr) {
        leave_full_step_mode_if_stalled(st, mj, seam);
    }

    track_best(st, mj, seam);
    test_convergence(st, mj, seam, iter);
    if (const auto end = exit_at_test_or_limit(st, mj, seam, iter, budget)) {
        return *end;
    }
    // The row before the subproblem writes into it, for a stop while that is built or solved
    // (end_major_on_stopped_qp). Only where such a stop can come.
    std::optional<SqpMajorRow> row_at_xk;
    if (qp_stop_ != nullptr || st.limits.kernel_deadline) [[unlikely]] {
        row_at_xk = mj.row;
    }
    if (mj.is_end_check && !st.end_check.open) {
        keep_end(st, mj);
    }
    // The QP of the last iteration again, usually with a smaller radius: the interior-point engine
    // then goes on from its last state.
    const bool tr_shrink_retry = !st.subproblem.subproblem_is_stale;
    if (const auto end = build_and_check_subproblem(st, mj, seam, iter, row_at_xk)) {
        return *end;
    }
    QpSolveOverrides overrides;
    const bool adaptive_mu_active = set_qp_overrides(st, mj, iter, overrides);
    if (!mj.is_end_check && repeats_asked_subproblem(st, mj, !mj.caller_refused)) {
        if (const auto end = handle_repeated_subproblem(st, mj, seam)) {
            return *end;
        }
    }

    dispatch_subproblem(st, mj, seam, warm, iter, tr_shrink_retry, overrides, adaptive_mu_active);
    if (const auto end = count_qp_work_and_check_stop(st, mj, iter, overrides, row_at_xk)) {
        return *end;
    }
    QpAnswerRoute route = screen_qp_answer(st, mj, seam);
    if (const auto end =
            route_failed_qp_answer(st, mj, seam, nlp_assembly, iter, row_at_xk, route)) {
        return *end;
    }
    st.subproblem.qp_failures_in_a_row = 0;
    st.subproblem.retry_rungs_used = 0;
    st.subproblem.pending_rung = RetryRung::kNone;
    st.subproblem.retry_fp_valid = false;

    const bool elastic_zero_passes = place_trial_point(st, mj, seam, route);
    measure_trial(st, mj, seam);
    // KLV Algorithm 2, ||d|| = 0, with the engines' own measure of no motion. A step that the
    // region limits does not count: at a collapsed radius it is short whatever x is.
    const bool zero_step =
        !mj.row.region_limited &&
        mj.row.step_norm <= qp_no_motion_tol(opts_.qp.feasibility_tol, mj.row.step_norm);

    if (const auto end =
            end_major_if_zero_step_is_final(st, mj, seam, route, zero_step, elastic_zero_passes)) {
        return *end;
    }
    auto [verdict, reject_cause, zero_elastic_exhaustion] =
        judge_step(st, mj, seam, iter, route, zero_step, elastic_zero_passes);
    mj.row.verdict = verdict;
    mj.row.soc_applied = mj.soc_applied;
    // Pushed in each branch: enter_restoration sets `row.restoration_seed_used`, so there the row
    // comes after the call.
    if (verdict == StepVerdict::kReject) {
        return shrink_or_restore_after_rejection(st, mj, seam, nlp_assembly, iter, verdict,
                                                 reject_cause);
    }

    if (verdict == StepVerdict::kRestore) {
        // A zero step has no trial to offer: it is x.
        const RestorationCandidate offer = zero_elastic_exhaustion
                                               ? RestorationCandidate{}
                                               : RestorationCandidate{&mj.x_trial, &mj.ev_trial};
        const RestorationOutcome outcome =
            enter_restoration(st, mj, seam, nlp_assembly, iter, offer);
        // Counted as in answer_by_elastic_ladder.
        if (zero_elastic_exhaustion && outcome == RestorationOutcome::kRefused &&
            phase_.stop_on_qp_failure && !allow_restoration_) {
            ++st.record.out.counters.diagnostics.restoration_curvature_switches;
        }
        return end_major_after_restoration(st, mj, outcome, MajorOutcome::kFinishRestorationQp);
    }

    push_history(st, mj, mj.row);
    return MajorOutcome::kCommitAccepted;
}

// Takes back a committed step to a point with a derivative that is not finite: a trial is judged by
// its values, so such a point can be accepted. Called where that is first seen: in run_major for
// the gradient and the Jacobians, in check_subproblem_data for the Hessian and the other data of
// the subproblem. The iterate, its multipliers, the funnel width and the best point go back, and
// the radius the step was taken under is shrunk. The data of the subproblem there was finite: it
// was solved. False without a valid snapshot, in the full-step mode, and where the shrunk radius
// would be below the floor: the caller then ends the solve. So each rollback shrinks the radius,
// and none goes below the floor.
bool SqpSolverImpl::roll_back_nonfinite_step(SolveState &st, MajorState &mj, Index iter,
                                             const std::string *cause, bool model_failed) {
    if (!st.iterate.rollback.valid || st.globalization.full_step_funnel != nullptr ||
        rejection_hits_floor(st.iterate.rollback.delta, st.iterate.rollback.step_inf)) {
        st.iterate.rollback.valid = false;
        return false;
    }
    ++st.record.out.counters.nonfinite_step_rollbacks;
    // Unless it was counted when the trial was evaluated.
    if (model_failed && !st.iterate.rollback.counted) {
        note_evaluation_error(st.record.out.evaluation_errors,
                              (cause != nullptr ? *cause : describe_nonfinite_point(st, iter)) +
                                  "; the step to it was rolled back");
    }
    st.iterate.derivative_failure.clear();
    mj.row.qp_solved = false;
    mj.row.rolled_back = true;
    push_history(st, mj, mj.row);
    st.iterate.x.swap(st.iterate.rollback.x);
    std::swap(st.iterate.ev, st.iterate.rollback.ev);
    st.iterate.lambda_e = st.iterate.rollback.lambda_e;
    st.iterate.lambda_i = st.iterate.rollback.lambda_i;
    st.iterate.delta = rejected_radius(st.iterate.rollback.delta, st.iterate.rollback.step_inf);
    st.iterate.rejections_at_iterate = st.iterate.rollback.rejections_at_iterate + 1;
    st.iterate.counted_run_at_iterate = st.iterate.rollback.counted_run_at_iterate;
    st.iterate.left_downhill = st.iterate.rollback.left_downhill;
    st.iterate.way_down_here = st.iterate.rollback.way_down_here;
    st.iterate.moved_onto_bounds = st.iterate.rollback.moved_onto_bounds;
    st.end_check.since = st.iterate.rollback.since_end;
    st.subproblem.subproblem_is_stale = true;
    st.iterate.rollback.valid = false;
    // The best point that this iteration recorded is the abandoned one, so the one before it is put
    // back.
    if (mj.best_improved) {
        std::swap(st.record.best, st.record.previous_best);
        mj.best_improved = false;
    }
    // Only this strategy can be asked for it: another one keeps what its acceptance changed.
    if (auto *funnel = dynamic_cast<FunnelStrategy *>(st.globalization.strategy.get())) {
        funnel->retract_last_judgement();
    }
    // The seed is left as it is: the commit stored in it the active set of the QP asked at this
    // iterate.
    return true;
}

bool SqpSolverImpl::rejection_hits_floor(double delta, double step_inf) const {
    return std::isfinite(delta) && rejected_radius(delta, step_inf) < opts_.trust_region_min;
}

double SqpSolverImpl::rejected_radius(double delta, double step_inf) const {
    // KLV Sec. 2.3.1: after a rejection the radius is made smaller than min(Delta, ||d||inf). With
    // Delta alone halved, a radius that did not hold the step back may still not do so, and the QP
    // then returns the same step.
    if (!experimental_.trust_region_shrink_to_step || !std::isfinite(delta)) {
        return shrunk_radius(delta);
    }
    return radius_below_step(delta, step_inf);
}

double SqpSolverImpl::radius_below_step(double delta, double step_inf) const {
    return std::isfinite(step_inf) ? std::min(delta, step_inf) * kTrShrinkFactor
                                   : shrunk_radius(delta);
}

void SqpSolverImpl::start_globalization(SolveState &st, MajorState &mj,
                                        const detail::SqpWarmState &warm) {
    st.globalization.strategy->reset(mj.row.violation_l1);
    // A warm start of the same problem brings the funnel width its solve ended with. The new width
    // is the weighted mean that a resume after a restoration takes (Eq. (13), funnel.h), with the
    // warm width in the place of the violation there and the width that reset() has just set as the
    // old one. The warm width is raised to kFunnelKappaBar * h0 first (h0: the violation at this
    // start), so the result is not below that part of Eq. (9). A negative width means: none was
    // stored. A seeded start is left out (`warm_state_ingest`): a width has the units of the
    // violation of the problem it is from.
    if (st.warm_state_ingest && warm.funnel_width >= 0.0) {
        if (auto *funnel = dynamic_cast<FunnelStrategy *>(st.globalization.strategy.get())) {
            const double floor = kFunnelKappaBar * mj.row.violation_l1;
            funnel->resume_from_restoration(std::max(warm.funnel_width, floor));
        }
    }
    // After the width is set: the mode keeps it, and the way out of the mode starts from it. Not
    // from a seeded start: full steps rest on the local convergence of a warm start on the same
    // problem (Kungurtsev and Diehl 2014, see funnel.h).
    if (st.warm_state_ingest && opts_.advanced.warm_full_step) {
        if (auto *funnel = dynamic_cast<FunnelStrategy *>(st.globalization.strategy.get())) {
            funnel->begin_full_step();
            st.globalization.full_step_funnel = funnel;
        }
    }
    st.globalization.funnel_started = true;
}

void SqpSolverImpl::leave_full_step_mode_if_stalled(SolveState &st, MajorState &mj,
                                                    AssemblyEvalSeam &seam) {
    // The three residuals of the convergence test in the solver's units. With one left out, the
    // point restored could be worse in the test than the one it replaces. The sign of the
    // inequality multipliers, which the test reads too, is not in it.
    const double residual = std::max(mj.kkt.residual(), mj.kkt.complementarity);
    if (residual < st.globalization.full_step_watchdog.best_residual) {
        st.globalization.full_step_watchdog.best_residual = residual;
        st.globalization.full_step_watchdog.best_x = st.iterate.x;
        st.globalization.full_step_watchdog.best_lambda_e = st.iterate.lambda_e;
        st.globalization.full_step_watchdog.best_lambda_i = st.iterate.lambda_i;
        st.globalization.full_step_watchdog.best_ev = st.iterate.ev;
        st.globalization.full_step_watchdog.majors_since_best = 0;
        st.globalization.full_step_watchdog.growth_in_a_row = 0;
    } else {
        ++st.globalization.full_step_watchdog.majors_since_best;
        // The same residual again is no growth; the window counts it.
        st.globalization.full_step_watchdog.growth_in_a_row =
            residual > st.globalization.full_step_watchdog.prev_residual
                ? st.globalization.full_step_watchdog.growth_in_a_row + 1
                : 0;
    }
    st.globalization.full_step_watchdog.prev_residual = residual;

    if (st.globalization.full_step_watchdog.growth_in_a_row >= kWarmResidualGrowthMax ||
        st.globalization.full_step_watchdog.majors_since_best >= kWarmFullStepWindow) {
        st.iterate.x = std::move(st.globalization.full_step_watchdog.best_x);
        st.iterate.lambda_e = std::move(st.globalization.full_step_watchdog.best_lambda_e);
        st.iterate.lambda_i = std::move(st.globalization.full_step_watchdog.best_lambda_i);
        st.iterate.ev = std::move(st.globalization.full_step_watchdog.best_ev);
        st.iterate.derivative_failure.clear(); // this evaluation was the iterate's before
        st.iterate.rollback.valid = false;     // the iterate moved by other means than a commit
        st.iterate.way_down_here = false;
        mj.kkt = measure_kkt(seam, st.iterate.ev, st.iterate.x, st.iterate.lambda_e,
                             st.iterate.lambda_i);
        measure_iterate(st, mj, seam);
        // Eq. (13) gives (1 - kappa) h + kappa tau, which is above the width tau where h is. So h
        // is capped by the width: it must not grow here (KLV Theorem 1, case 1, sums over it), and
        // no restoration has ended that would be a reason for it. The point itself can lie outside
        // the funnel: it was chosen by its residuals, which are largest entries, and h is the l1
        // violation.
        st.globalization.strategy->resume_from_restoration(
            std::min(mj.row.violation_l1, st.globalization.full_step_funnel->width()));
        st.globalization.full_step_funnel = nullptr;
        st.subproblem.asked.clear();
        st.iterate.x_stood = false;
        st.iterate.rejections_at_iterate = 0;
        st.iterate.counted_run_at_iterate = 0;
        st.subproblem.subproblem_is_stale = true;
        // The seed stays: it is a guess of the active set, and its x is 0. So does the radius,
        // which a restoration sets anew (restoration_restart_radius).
        ++st.record.out.counters.watchdog_restores;
        mj.row.watchdog_restored = true;
    }
}

void SqpSolverImpl::track_best(SolveState &st, MajorState &mj, AssemblyEvalSeam &seam) {
    // After leave_full_step_mode_if_stalled, so that a restored point is the one considered. In a
    // restoration phase the best point is that of the least violation of the caller's rows among
    // the iterates feasible for the phase. The first iterate only sets the mark: a phase that does
    // not get below it returns its last point.
    bool resto_better = false;
    if (phase_.wrapper != nullptr) {
        const double parent_h =
            phase_.wrapper->original_violation_l1(st.iterate.x, st.iterate.ev.ce, st.iterate.ev.ci);
        Vec ce, ci;
        restoration_wrapper_original_rows(st.iterate, ce, ci);
        const Vec x = phase_.wrapper->original_x(st.iterate.x);
        // An iterate is read where it is new; rows that are no longer held were read then.
        std::optional<Vec> every_ce =
            phase_.rows ? phase_.rows->take_every_row_at(x) : std::optional<Vec>(ce);
        const double miss =
            every_ce ? largest_miss(*every_ce, ci) : std::numeric_limits<double>::infinity();
        if (miss < phase_.least_point->miss && st.iterate.x.allFinite()) { // NaN is never the least
            *phase_.least_point = {miss, x,
                                   phase_.rows ? phase_.rows->over_every_row(st.iterate.lambda_e)
                                               : st.iterate.lambda_e,
                                   st.iterate.lambda_i,
                                   Vec(mj.kkt.z.head(std::min(x.size(), mj.kkt.z.size())))};
        }
        if (std::isnan(st.as_restoration.resto_best_parent_h)) {
            st.as_restoration.resto_best_parent_h = parent_h;
        } else if (detail::restoration_best_improves(mj.kkt.feasibility, parent_h,
                                                     st.as_restoration.resto_best_parent_h,
                                                     opts_.common.feasibility_tol)) {
            resto_better = true;
#ifdef HVEN_TESTING
            // The capture limit: past it a later and lower iterate is not taken as the best.
            using detail::testing::SqpLadderSeam;
            if (SqpLadderSeam::restoration_capture_limit > 0 &&
                SqpLadderSeam::restoration_captures >= SqpLadderSeam::restoration_capture_limit) {
                resto_better = false;
            } else {
                ++SqpLadderSeam::restoration_captures;
            }
#endif
            if (resto_better) {
                st.as_restoration.resto_best_parent_h = parent_h;
            }
        }
        // The violation of the caller's rows at x, whatever the slacks carry: so progress shows
        // also in iterates that are not feasible for the phase.
        if (phase_.stall != nullptr) {
            mj.resto_stalled = phase_.stall->observe(
                phase_.stall_offset +
                    detail::restoration_work(st.record.out.counters, kernel_alone()),
                parent_h);
        }
    }
    if (st.record.best_armed) {
        bool better = false;
        if (phase_.wrapper != nullptr) {
            better = resto_better;
        } else {
            better = detail::best_improves(mj.caller_violation(), mj.row.f, st.record.best.h,
                                           st.record.best.f, opts_.common.feasibility_tol);
        }
        if (better) {
            // Kept for roll_back_nonfinite_step. Every field of `best` is written below.
            std::swap(st.record.best, st.record.previous_best);
            mj.best_improved = true;
            st.record.best.h = mj.caller_violation();
            st.record.best.f = mj.row.f;
            st.record.best.x = st.iterate.x;
            st.record.best.lambda_e = st.iterate.lambda_e;
            st.record.best.lambda_i = st.iterate.lambda_i;
            st.record.best.kkt = mj.kkt;
            // Now, from this evaluation: when the point is returned, the solve can hold that of
            // another one.
            st.record.best.diag = stash_declared_diagnostics(
                st.iterate.ev, mj.kkt, st.iterate.x, st.iterate.lambda_i, seam.lower(),
                seam.upper(), true, opts_.common.feasibility_tol);
            // The point for `best_iterate`, in the caller's units and with the negative inequality
            // multipliers cut, as in attach_best_iterate. The step is known only when the row is
            // pushed: push_history adds it (`snap_row`).
            PointInCallerUnits cp = caller_point(st, mj, seam, true, false, true,
                                                 mj.event_diag_taken ? &mj.event_diag : nullptr);
            IterationSnapshot &snap = st.record.best.snap;
            snap = IterationSnapshot{};
            snap.iteration = static_cast<Index>(st.record.out.history.size());
            snap.f = st.solve_scaling.active ? mj.row.f / st.solve_scaling.obj : mj.row.f;
            snap.stationarity = cp.diag.stationarity;
            snap.feasibility =
                detail::combine_feasibility(cp.diag.feasibility_e, cp.diag.feasibility_i);
            snap.complementarity = cp.diag.complementarity;
            // Completed when the row is pushed.
            snap.sqp = SqpIterationInfo{};
            snap.sqp->trust_radius = mj.row.tr_radius;
            snap.x = std::move(cp.x);
            snap.z = std::move(cp.z);
            snap.elapsed_seconds =
                std::chrono::duration<double>(std::chrono::steady_clock::now() - entry_time_)
                    .count();
            st.record.best.rows_lambda_e = std::move(cp.lambda_e);
            st.record.best.rows_lambda_i = std::move(cp.lambda_i);
            st.record.best.rows_ce = std::move(cp.ce);
            st.record.best.rows_ci = std::move(cp.ci);
            st.record.best.snap_row = snap.iteration;
            st.record.best.snap_valid = true;
        }
    }
}

std::optional<SqpSolverImpl::MajorOutcome>
SqpSolverImpl::build_and_check_subproblem(SolveState &st, MajorState &mj, AssemblyEvalSeam &seam,
                                          Index iter, std::optional<SqpMajorRow> &row_at_xk) {
    if (const auto end = refresh_subproblem(st, mj, seam, iter)) {
        return *end;
    }
    if (const auto end = check_subproblem_data(st, mj, seam, iter, row_at_xk)) {
        return *end;
    }
    // The step to this point is not taken back any more.
    st.iterate.rollback.valid = false;
    // A stop that came during the build: no engine is set up for it.
    if (detail::stop_flag_set(qp_stop_)) [[unlikely]] {
        // The end that was to be checked stands. It is put back as it was kept: the build may have
        // changed the rows that its seed is for.
        return mj.is_end_check ? end_major_at_optimal_end(st, mj, detail::EndWord::kNotVerified)
                               : end_major_on_stopped_qp(st, mj, iter, row_at_xk, false);
    }
    if (mj.is_end_check) {
        const detail::EndWord word = ask_at_end(st, mj, seam);
        if (word != detail::EndWord::kGoesOn) {
            return end_major_at_optimal_end(st, mj, word);
        }
    }
    return std::nullopt;
}

// Whether x is outside [lo, up], and in no component by more than rounding, kBoxRoundingUlps * eps
// * max(1, |bound|, ||x||inf): x + (lo - x) can come out just below lo.
constexpr double kBoxRoundingUlps = 16.0;

static bool outside_box_by_rounding(const Vec &x, const Vec &lo, const Vec &up) {
    const double xmag = std::max(1.0, x.lpNorm<Eigen::Infinity>());
    bool outside = false;
    for (Index i = 0; i < x.size(); ++i) {
        const double below = lo(i) - x(i);
        const double above = x(i) - up(i);
        const double v = std::max(below, above);
        if (!(v > 0.0)) {
            continue;
        }
        const double bound = below > above ? lo(i) : up(i);
        if (v > kBoxRoundingUlps * std::numeric_limits<double>::epsilon() *
                    std::max(xmag, std::abs(bound))) {
            return false;
        }
        outside = true;
    }
    return outside;
}

std::optional<SqpSolverImpl::MajorOutcome>
SqpSolverImpl::check_subproblem_data(SolveState &st, MajorState &mj, AssemblyEvalSeam &seam,
                                     Index iter, std::optional<SqpMajorRow> &row_at_xk) {
    // A Hessian can be undefined just past a bound, where rounding has put x. So x is moved onto
    // the bound, and the subproblem is built there. This does not help a gradient or a Jacobian:
    // run_major has then ended the iteration before.
    if (!subproblem_data_finite(st.subproblem.qp) &&
        outside_box_by_rounding(st.iterate.x, seam.lower(), seam.upper())) {
        ++st.record.out.counters.diagnostics.nonfinite_box_projections;
        const Vec xc = st.iterate.x.cwiseMax(seam.lower()).cwiseMin(seam.upper());
        NlpEval evc = trial_values(seam, xc, st.record.out.evaluation_errors);
        std::string evc_failure;
        if (evc.all_finite) {
            refresh_derivatives_at(seam, evc, xc, evc_failure);
            note_derivative_failure(st.record.out.evaluation_errors, evc, evc_failure,
                                    "at the point moved onto its bounds");
        }
        ++st.record.out.counters.evals_full;
        st.iterate.x = xc;
        st.iterate.ev = std::move(evc);
        st.iterate.derivative_failure = std::move(evc_failure);
        // What follows reads the residuals and the row of the moved point. The move is small, the
        // change of the model's values need not be.
        mj.kkt = measure_kkt(seam, st.iterate.ev, st.iterate.x, st.iterate.lambda_e,
                             st.iterate.lambda_i);
        measure_iterate(st, mj, seam);
        if (row_at_xk) {
            row_at_xk = mj.row;
        }
        build_major_subproblem(st, mj, seam, detail::InnerPlace::kProjectionMovedPoint);
    }

    // Data that is not finite is not given to an engine: one can throw on it, and a smaller radius
    // does not change it. The same for the bounds of the subproblem and the data of the
    // quasi-Newton model (subproblem_admissible), and for a point just moved onto its bounds whose
    // residuals are not finite.
    const Index failures_before_screen = inner_failures_.count;
    if (!mj.kkt.finite ||
        !subproblem_admissible(
            st.subproblem.qp,
            st.subproblem.quasi_newton.bridge ? &*st.subproblem.quasi_newton.bridge : nullptr,
            detail::InnerPlace::kQuasiNewton, &inner_failures_, kernel_alone())) {
        // Where the Hessian alone is not finite, x can still be a KKT point, which needs no second
        // derivative. The multipliers are estimated, and the tests of convergence decide
        // (hessian_free_certificate).
        {
            Vec le;
            Vec li;
            SqpKkt k;
            if (hessian_free_certificate(st, mj, seam, le, li, k)) {
                st.iterate.lambda_e = std::move(le);
                st.iterate.lambda_i = std::move(li);
                mj.kkt = std::move(k);
                measure_iterate(st, mj, seam);
                mj.converged = true;
                if (end_is_checked()) {
                    kernel_counts_.end.word = detail::EndWord::kNotEvaluated;
                }
                push_history(st, mj, mj.row);
                return MajorOutcome::kFinishCurrent;
            }
        }
        // The note names the quasi-Newton model where the subproblem itself passes. An exception in
        // its lift says nothing against the caller's model: where the step cannot be taken back,
        // the solve ends as after a failed subproblem, and the multipliers are not cleared.
        const bool lift_threw = inner_failures_.count > failures_before_screen;
        const std::string cause =
            mj.kkt.finite && subproblem_data_finite(st.subproblem.qp) &&
                    subproblem_box_legal(st.subproblem.qp)
                ? std::string(lift_threw ? "quasi-Newton model refused"
                                         : "non-finite quasi-Newton model entry") +
                      (at_start_point(st) ? std::string(" at the start point")
                                          : fmt::format(" at major {}", iter))
                : describe_nonfinite_point(st, iter);
        if (roll_back_nonfinite_step(st, mj, iter, &cause, !lift_threw)) {
            return MajorOutcome::kContinue;
        }
        st.limits.exit_reason = lift_threw           ? StopReason::kSubproblemFailure
                                : at_start_point(st) ? StopReason::kNonFiniteStart
                                                     : StopReason::kNonFiniteIterate;
        st.limits.exit_detail = cause;
        st.iterate.derivative_failure.clear();
        ++(lift_threw ? st.record.out.counters.diagnostics.qp_numerical_exits
                      : st.record.out.counters.diagnostics.nonfinite_subproblems);
        emit_message([&] {
            MessageTraceEvent m = make_sqp_message(MessageKind::kSubproblemFailure, iter);
            m.s = lift_threw ? "numerical_error" : "non_finite";
            m.k = st.subproblem.qp_failures_in_a_row;
            m.severity = MessageSeverity::kWarning;
            return m;
        });
        // Not a copy of the seed, whose counters are added already: only its active set.
        QpSolution failed;
        failed.status = QpStatus::kNumericalError;
        failed.x = Vec::Zero(st.n);
        failed.lambda_e = Vec::Zero(st.subproblem.qp.me());
        failed.lambda_i = Vec::Zero(st.subproblem.qp.mi());
        failed.z = Vec::Zero(st.n);
        const auto un = static_cast<std::size_t>(st.n);
        const auto umi = static_cast<std::size_t>(st.subproblem.qp.mi());
        failed.bound_state = st.subproblem.have_seed && st.subproblem.seed.bound_state.size() == un
                                 ? st.subproblem.seed.bound_state
                                 : std::vector<BoundState>(un, BoundState::kFree);
        failed.ineq_active = st.subproblem.have_seed && st.subproblem.seed.ineq_active.size() == umi
                                 ? st.subproblem.seed.ineq_active
                                 : std::vector<bool>(umi, false);
        failed.tr_active.assign(un, false);
        mj.qs = std::move(failed);
        mj.row.qp_solved = false;
        return record_final_attempt(st, mj, MajorOutcome::kFinishQpFailure);
    }
    return std::nullopt;
}

std::optional<SqpSolverImpl::MajorOutcome>
SqpSolverImpl::count_qp_work_and_check_stop(SolveState &st, MajorState &mj, Index iter,
                                            const QpSolveOverrides &overrides,
                                            const std::optional<SqpMajorRow> &row_at_xk) {
    st.record.out.counters.major_iters = iter + 1;
    // Counted like major_iters, so also where the subproblem fails.
    if (st.globalization.full_step_funnel != nullptr) {
        ++st.record.out.counters.diagnostics.full_step_majors;
    }
    detail::accumulate_qp_counters(st.record.out.counters, mj.qs.counters);
    if (const auto end = end_major_if_stopped_in_qp(st, mj, iter, row_at_xk)) {
        return *end;
    }

    // An engine at its iteration limit has not failed in its arithmetic: the same subproblem is
    // solved once more at the same radius with twice the limit
    // (SqpOptions::qp_iteration_limit_retry, off by default). Here, before the row, the counts and
    // the seed describe the answer. Only for the active-set engine's own answer, and only from a
    // point that can be used. Not after a stop for stagnation: it is not the limit that ended that
    // solve.
    if (opts_.advanced.qp_iteration_limit_retry && mj.walk_owns_this_qp && !mj.kernel_failed &&
        mj.qs.status == QpStatus::kIterationLimit &&
        qp_failure_is_retryable(st.subproblem.qp, mj.qs, opts_.common.feasibility_tol) &&
        mj.qs.counters.diagnostics.stagnation_stops == 0) {
        retry_at_iteration_limit(st, mj, iter, overrides);
    }
    return std::nullopt;
}

SqpSolverImpl::QpAnswerRoute SqpSolverImpl::screen_qp_answer(SolveState &st, MajorState &mj,
                                                             AssemblyEvalSeam &seam) {
    // An answer of the certified fallback comes from an elastic ladder too.
    QpAnswerRoute route;
    route.elastic_applied = mj.fallback_report.has_value();
    route.rho0_ceiling_hit = mj.fallback_report && mj.fallback_report->rho0_ceiling_hit;
    mj.relaxed_step_open = mj.fallback_report && !mj.fallback_report->closed_in_solver_units;
#ifdef HVEN_TESTING
    forge_qp_answer_for_tests(st, mj, route);
#endif
    // From here on a `kOptimal` answer is used: its step and its multipliers can be committed. One
    // with a wrong size or an entry that is not finite is made a failed subproblem here, whichever
    // engine gave it.
    (void)demote_unusable_optimal_answer(st.subproblem.qp, mj.qs);
    // A step that is zero only after the projection onto the bounds would be committed without a
    // judgement. So x is tested first, with the multipliers of this answer. Not for an answer of
    // the certified fallback off the rows: place_trial_point asks there.
    if (mj.qs.status == QpStatus::kOptimal &&
        !(mj.fallback_report && mj.off_rows(mj.row.violation_l1, opts_.common.feasibility_tol)) &&
        projection_zeroes_step(st.iterate.x, seam.lower(), seam.upper(), mj.qs,
                               region_limited_after_pins(mj.qs, st.subproblem.step_limit_sides),
                               opts_.qp.feasibility_tol)) {
        read_projected_zero_step(st, mj, seam, route);
    }
    return route;
}

#ifdef HVEN_TESTING
void SqpSolverImpl::forge_qp_answer_for_tests(SolveState &st, MajorState &mj,
                                              QpAnswerRoute &route) {
    if (detail::testing::SqpLadderSeam::corrupt_optimal_qps > 0 && !is_restoration_sub_driver_ &&
        mj.qs.status == QpStatus::kOptimal && !mj.fallback_report) {
        --detail::testing::SqpLadderSeam::corrupt_optimal_qps;
        corrupt_optimal_answer(mj.qs);
    }
    {
        using detail::testing::SqpLadderSeam;
        const bool eligible = SqpLadderSeam::fail_walk_qps > 0 && !is_restoration_sub_driver_ &&
                              mj.walk_owns_this_qp && mj.qs.status == QpStatus::kOptimal &&
                              (!SqpLadderSeam::only_after_resume || st.restoration.used);
        if (eligible && SqpLadderSeam::pass_walk_qps > 0) {
            --SqpLadderSeam::pass_walk_qps;
        } else if (eligible) {
            --SqpLadderSeam::fail_walk_qps;
            ++SqpLadderSeam::forced;
            const std::vector<double> &target = SqpLadderSeam::forced_point;
            if (!target.empty()) {
                mj.qs.x = Eigen::Map<const Vec>(target.data(), static_cast<Index>(target.size())) -
                          st.iterate.x;
            }
            mj.qs.status = SqpLadderSeam::as_iteration_limit ? QpStatus::kIterationLimit
                                                             : QpStatus::kNumericalError;
            // As after a failed solve of this engine, whose factorizations are not to be trusted.
            if (mj.walk_engine != nullptr) {
                mj.walk_engine->invalidate_hot_state();
            }
            mj.qs.inexact_reason.reset();
            mj.qs.inexact_disposition.reset();
            mj.qs.lambda_e.setZero();
            mj.qs.lambda_i.setZero();
            mj.qs.z.setZero();
            if (SqpLadderSeam::as_e2_termination) {
                mj.qs.counters.diagnostics.dep_blocker_terminations = 1;
            }
            if (SqpLadderSeam::as_bound_refusal) {
                mj.qs.counters.diagnostics.certificate_bound_refusals = 1;
            }
            if (SqpLadderSeam::as_row_refusal) {
                mj.qs.counters.diagnostics.certificate_row_refusals = 1;
            }
            if (SqpLadderSeam::as_stagnation_stop) {
                mj.qs.counters.diagnostics.stagnation_stops = 1;
            }
            if (SqpLadderSeam::as_replay) {
                mj.qs.counters.minor_iters = 0;
                mj.qs.counters.factorizations = 0;
            }
        }
        // A chosen step in place of the solved one.
        if (SqpLadderSeam::replace_optimal_walk_steps > 0 && !is_restoration_sub_driver_ &&
            mj.walk_owns_this_qp && mj.qs.status == QpStatus::kOptimal &&
            static_cast<Index>(SqpLadderSeam::replacement_step.size()) == mj.qs.x.size()) {
            --SqpLadderSeam::replace_optimal_walk_steps;
            ++SqpLadderSeam::replaced_optimal_walk_steps;
            mj.qs.x =
                Eigen::Map<const Vec>(SqpLadderSeam::replacement_step.data(),
                                      static_cast<Index>(SqpLadderSeam::replacement_step.size()));
        }
        // Rounding noise on a zero step of a restoration phase (see SqpLadderSeam).
        if (SqpLadderSeam::perturb_restoration_walk_step > 0.0 && is_restoration_sub_driver_ &&
            mj.walk_owns_this_qp && mj.qs.status == QpStatus::kOptimal && mj.qs.x.size() > 0 &&
            mj.qs.x.lpNorm<Eigen::Infinity>() <=
                qp_no_motion_tol(opts_.qp.feasibility_tol, mj.qs.x.lpNorm<Eigen::Infinity>())) {
            const double v = SqpLadderSeam::perturb_restoration_walk_step;
            mj.qs.x(mj.qs.x.size() > 4 ? 2 : 0) += v;
            if (mj.qs.x.size() > 4) {
                mj.qs.x(4) -= v;
            }
            ++SqpLadderSeam::perturbed_restoration_steps;
        }
        // A subproblem of a restoration phase that fails on the exact Hessian.
        if (SqpLadderSeam::fail_restoration_walk_qps > 0 && is_restoration_sub_driver_ &&
            mj.walk_owns_this_qp && mj.qs.status == QpStatus::kOptimal &&
            SqpLadderSeam::pass_restoration_walk_qps > 0) {
            --SqpLadderSeam::pass_restoration_walk_qps;
        } else if (SqpLadderSeam::fail_restoration_walk_qps > 0 && is_restoration_sub_driver_ &&
                   mj.walk_owns_this_qp && mj.qs.status == QpStatus::kOptimal) {
            --SqpLadderSeam::fail_restoration_walk_qps;
            ++SqpLadderSeam::forced_restoration;
            mj.qs.status = QpStatus::kNumericalError;
            mj.qs.inexact_reason.reset();
            mj.qs.inexact_disposition.reset();
            mj.qs.lambda_e.setZero();
            mj.qs.lambda_i.setZero();
            mj.qs.z.setZero();
            if (SqpLadderSeam::restoration_as_row_refusal) {
                mj.qs.counters.diagnostics.certificate_row_refusals = 1;
            }
            // Or an infeasible one whose elastic ladder is exhausted.
            if (SqpLadderSeam::exhaust_restoration_elastic > 0) {
                --SqpLadderSeam::exhaust_restoration_elastic;
                mj.qs.status = QpStatus::kInfeasible;
                route.seam_exhaust_elastic = true;
            }
        }
    }
}
#endif

// Three cases. x passes the test with the multipliers of this answer: the step is committed as
// zero. Only the bounds' products keep x from passing, and the end of the projected step passes:
// that step is committed. Otherwise x is not shown to be stationary, and the answer is refused like
// an unusable one. Its step is then the projected one, so that what reads it later reads a point
// inside the bounds.
void SqpSolverImpl::read_projected_zero_step(SolveState &st, MajorState &mj, AssemblyEvalSeam &seam,
                                             QpAnswerRoute &route) {
    const detail::TestReading reading = test_answer(st, seam, mj.qs);
    if (reading == detail::TestReading::kPasses) {
        route.projected_zero_commit = true;
        ++detail::exp_slot(st.record.out.counters.diagnostics.experimental,
                           detail::kExpSlotSqpBoxProjectionConvergedSteps);
    } else if (reading == detail::TestReading::kBoundProductsOnly &&
               projected_step_passes(st, seam, mj.qs)) {
        route.keep_projected_step = true;
    } else {
        Vec p_box = mj.qs.x;
        Vec x_box;
        (void)detail::project_step_onto_box(st.iterate.x, seam.lower(), seam.upper(), p_box, x_box);
        refuse_broken_qp_answer(mj.qs, st.subproblem.qp.n(), st.subproblem.qp.me(),
                                st.subproblem.qp.mi());
        mj.qs.x = std::move(p_box);
        route.projected_zero_refused = true;
        ++detail::exp_slot(st.record.out.counters.diagnostics.experimental,
                           detail::kExpSlotSqpBoxProjectionRefusedSteps);
    }
}

std::optional<SqpSolverImpl::MajorOutcome> SqpSolverImpl::route_failed_qp_answer(
    SolveState &st, MajorState &mj, AssemblyEvalSeam &seam, NlpModelAssembly &nlp_assembly,
    Index iter, const std::optional<SqpMajorRow> &row_at_xk, QpAnswerRoute &route) {
    choose_failure_route(st, mj, seam, route);
    // The row of the ladder, beside the status of the main QP. On the certified fallback's route
    // that is `fallback_main_status`: a `kInfeasible` in `mj.qs` is the fallback's own.
    if (mj.fallback_report && mj.qs.status != QpStatus::kInfeasible) {
        route.ladder_row =
            detail::make_elastic_ladder_row(*mj.fallback_report, SqpElasticEntry::kIpqpFallback,
                                            mj.fallback_main_status, !route.projected_zero_refused);
    }
    // The kernel engine has refused, and no way to ask it again is left. Its last point is offered
    // as a trial ahead of the elastic ladder, because it stands on rows that the ladder would
    // relax. If it is not taken, the iteration goes on to the ladder.
    if (mj.kernel_failed && route.without_proof.rungs_exhausted_to_elastic) {
        const SqpMajorRow untold = mj.row;
        write_qp_answer_to_row(st, mj, route);
        if (offer_failure_step(st, mj, seam, route)) {
            count_active_set_changes(st, mj);
            emit_qp_failure(st, iter, count_qp_failure(st.record, mj), false);
            push_history(st, mj, mj.row);
            return MajorOutcome::kCommitAccepted;
        }
        mj.row = untold;
    }
    if (const auto entry = elastic_entry_reason(mj, route)) {
        if (const auto end = answer_by_elastic_ladder(st, mj, seam, nlp_assembly, iter, row_at_xk,
                                                      route, *entry)) {
            return *end;
        }
    }

    write_qp_answer_to_row(st, mj, route);
    count_active_set_changes(st, mj);

    if (mj.qs.status != QpStatus::kOptimal) {
        return retry_or_end_after_qp_failure(st, mj, seam, nlp_assembly, iter, route);
    }
    return std::nullopt;
}

void SqpSolverImpl::write_qp_answer_to_row(SolveState &st, MajorState &mj,
                                           const QpAnswerRoute &route) {
    mj.row.qp_solved = true;
    mj.row.elastic_applied = route.elastic_applied;
    mj.row.elastic_rho0_ceiling_hit = route.rho0_ceiling_hit;
    mj.row.ladder = route.ladder_row;
    mj.row.qp_status = mj.qs.status;
    mj.row.qp_inexact_reason = mj.qs.inexact_reason;
    mj.row.qp_inexact_disposition = mj.qs.inexact_disposition;
    mj.row.qp_second_order = report_of(mj.qs);
    // The fallback clears `qs.counters`, whose work is in the totals already: its own counts are in
    // the report.
    mj.row.qp_minor_iters =
        mj.fallback_report ? mj.fallback_report->qp_minor_iters : mj.qs.counters.minor_iters;
    mj.row.qp_factorizations =
        mj.fallback_report ? mj.fallback_report->qp_factorizations : mj.qs.counters.factorizations;
    mj.row.step_norm = mj.qs.x.size() > 0 ? mj.qs.x.lpNorm<Eigen::Infinity>() : 0.0;
    // Before the pins of the caller's step limit are added to those of the radius.
    mj.row.radius_binding =
        std::any_of(mj.qs.tr_active.begin(), mj.qs.tr_active.end(), [](bool b) { return b; });
    mj.row.cap_binding = release_step_limit_pins(mj.qs, st.subproblem.step_limit_sides);
    // Both flags are of the subproblem's step, also where place_trial_point shortens it: a step
    // that the region held does not become a zero step by that.
    mj.row.region_limited =
        std::any_of(mj.qs.tr_active.begin(), mj.qs.tr_active.end(), [](bool b) { return b; });
}

// An engine that failed can still stand at a point of the subproblem's box, and the step to it can
// be a good one. It is offered to the strategy as a trial.
// - Offered: a step that is not 0, outside the full-step mode, where the model predicts a decrease
//   or the trial at least halves a violation above the tolerance. Not after a refusal for its
//   bounds or rows, and not a refused zero step (read_projected_zero_step).
// - Accepted: committed with the old multipliers, without a correction and without a larger radius.
// - Rejected: it does not count against max_consecutive_qp_failures, which is for iterations
//   without a step to judge. `kRestore` is a rejection here: the step of a failed subproblem is no
//   evidence that the linearization is inconsistent.
// Nothing is claimed of the point: the next iteration tests it.
bool SqpSolverImpl::offer_failure_step(SolveState &st, MajorState &mj, AssemblyEvalSeam &seam,
                                       QpAnswerRoute &route) {
    route.failure_step_offered = true;
    if (opts_.advanced.qp_failure_step && mj.walk_owns_this_qp && !route.projected_zero_refused &&
        st.globalization.full_step_funnel == nullptr &&
        mj.qs.counters.diagnostics.certificate_bound_refusals == 0 &&
        mj.qs.counters.diagnostics.certificate_row_refusals == 0 &&
        qp_failure_is_retryable(st.subproblem.qp, mj.qs, opts_.common.feasibility_tol) &&
        mj.qs.x.lpNorm<Eigen::Infinity>() > 0.0) {
        // The projected step is offered and priced. It replaces `qs.x` only if it is taken:
        // otherwise the failure is handled with the answer as it was.
        Vec p_failure = mj.qs.x;
        const detail::BoxProjectedStep b = detail::project_step_onto_box(
            st.iterate.x, seam.lower(), seam.upper(), p_failure, mj.x_trial);
        count_box_projection(st.record.out.counters.diagnostics.experimental, b);
        const double pred =
            st.subproblem.quasi_newton.bridge
                ? st.subproblem.quasi_newton.bridge->predicted_decrease(st.subproblem.qp, p_failure)
                : predicted_decrease(st.subproblem.qp, p_failure);
        mj.ev_trial = trial_values(seam, mj.x_trial, st.record.out.evaluation_errors);
        const double h_trial = constraint_violation_l1(mj.ev_trial);
        // Only from a violation above the tolerance: within it this could admit a step that does
        // nothing but raise f.
        if (pred > 0.0 || (mj.off_rows(mj.row.violation_l1, opts_.common.feasibility_tol) &&
                           h_trial <= kFailureStepViolationFactor * mj.row.violation_l1)) {
            mj.ctx.f_old = st.iterate.ev.f;
            mj.ctx.f_new = mj.ev_trial.f;
            mj.ctx.h_old = mj.row.violation_l1;
            mj.ctx.h_new = h_trial;
            mj.ctx.pred_df = pred;
            mj.ctx.tr_active = mj.row.region_limited;
            mj.ctx.rejections_at_iterate = st.iterate.rejections_at_iterate;
            ++st.record.out.counters.diagnostics.qp_failure_steps_judged;
            kernel_counts_.last_points_judged += mj.kernel_failed ? 1 : 0;
            const StepVerdict verdict = judge_trial(st, seam, mj.ctx, mj.x_trial, mj.ev_trial);
            mj.judged = true;
            st.subproblem.asked.clear();
            if (verdict == StepVerdict::kAcceptObjectiveStep ||
                verdict == StepVerdict::kAcceptFeasibilityStep) {
                ++st.record.out.counters.diagnostics.qp_failure_steps_accepted;
                kernel_counts_.last_points_accepted += mj.kernel_failed ? 1 : 0;
                if (b.step_changed) {
                    mj.qs.x = std::move(p_failure);
                    mj.row.step_norm = mj.qs.x.lpNorm<Eigen::Infinity>();
                }
                mj.row.verdict = verdict;
                mj.failure_step = true;
                st.subproblem.qp_failures_in_a_row = 0;
                st.subproblem.retry_rungs_used = 0;
                st.subproblem.pending_rung = RetryRung::kNone;
                st.subproblem.retry_fp_valid = false;
                return true;
            }
            route.failure_step_rejected = true;
        }
        ++st.record.out.counters.diagnostics.evals_values; // the trial was evaluated and not taken
    }
    return false;
}

StepVerdict SqpSolverImpl::judge_trial(SolveState &st, AssemblyEvalSeam &seam, StepContext &ctx,
                                       Vec &x, NlpEval &ev) {
    if (!phase_.by_violation) {
        return st.globalization.strategy->judge(ctx);
    }
    // A trial whose values are not finite has no slacks: it is rejected.
    ctx.f_new = std::numeric_limits<double>::quiet_NaN();
    if (!ev.all_finite) {
        return st.globalization.strategy->judge(ctx);
    }
    Vec x_closed = x;
    phase_.wrapper->reset_slacks(x_closed, ev.ce, ev.ci);
    // Evaluated, not computed from the change of the slacks.
    NlpEval ev_closed = trial_values(seam, x_closed, st.record.out.evaluation_errors);
    ++st.record.out.counters.diagnostics.evals_values;
    if (ev_closed.all_finite) {
        ctx.f_new = ev_closed.f;
    }
    const StepVerdict verdict = st.globalization.strategy->judge(ctx);
    if (verdict == StepVerdict::kAcceptObjectiveStep) {
        x = std::move(x_closed);
        ev = std::move(ev_closed);
    }
    return verdict;
}

std::optional<SqpSolverImpl::MajorOutcome>
SqpSolverImpl::answer_by_elastic_ladder(SolveState &st, MajorState &mj, AssemblyEvalSeam &seam,
                                        NlpModelAssembly &nlp_assembly, Index iter,
                                        const std::optional<SqpMajorRow> &row_at_xk,
                                        QpAnswerRoute &route, SqpElasticEntry entry) {
    const QpStatus main_qp_status = mj.fallback_report ? mj.fallback_main_status : mj.qs.status;
    mj.row.kernel_step = false; // from here on the step is the ladder's, if there is one
    // The trust region of the elastic QP: the radius of the main one, or the engine's own if that
    // is smaller.
    const double window = std::min(st.iterate.delta, opts_.qp.trust_region_radius);
    const ElasticSeedSource elastic_seed_source{
        &mj.qs, nullptr, kernel_alone() ? std::optional<double>(mj.kkt.feasibility) : std::nullopt,
        st.subproblem.eqb.basis.reduces() ? &st.iterate.ev : nullptr};
    QpSolveOverrides rung_accuracy; // see kRowAccuracyKappa
    set_row_accuracy(st, rung_accuracy);
    // The ladder of the fallback is not run again: it has counted itself (elastic_activations).
    std::optional<detail::ElasticRungKernel> rung_kernel = elastic_rung_kernel(st.limits);
    if (rung_kernel) {
        rung_kernel->row_limit =
            detail::qp_row_limit({st.subproblem.qp, st.iterate.x, window, st.solve_scaling,
                                  opts_.common.feasibility_tol, opts_.qp.feasibility_tol,
                                  /*rung=*/true});
        if (mj.qs.status == QpStatus::kInfeasible && mj.infeasible_end) {
            rung_kernel->failed_end = &*mj.infeasible_end;
        }
    }
    const detail::CallerRowUnits row_units = detail::caller_row_units(
        st.solve_scaling,
        st.subproblem.eqb.basis.reduces() ? &st.subproblem.eqb.basis.retained() : nullptr);
    const ElasticLadderReport report =
        mj.fallback_report
            ? std::move(*mj.fallback_report)
            : run_elastic_ladder(*engine_, st.subproblem.qp, elastic_seed_source, window, opts_,
                                 st.record.out.counters, std::nullopt,
                                 {.trace = ipqp_trace_,
                                  .tier = elastic_rung_tier(),
                                  .qn = st.subproblem.quasi_newton.bridge
                                            ? &*st.subproblem.quasi_newton.bridge
                                            : nullptr,
                                  .row_accuracy_cap = rung_accuracy.row_accuracy_cap,
                                  .row_accuracy_eq_rows = rung_accuracy.row_accuracy_eq_rows,
                                  .dual_sign_units = dual_sign_units(),
                                  .failures = &inner_failures_,
                                  .stop = elastic_stop(),
                                  .kernel = rung_kernel ? &*rung_kernel : nullptr,
                                  .row_units = &row_units});
    if (const auto end = end_major_if_stopped_in_qp(st, mj, iter, row_at_xk)) {
        return *end;
    }
    route.rho0_ceiling_hit = report.rho0_ceiling_hit;
    bool ladder_usable = report.usable;
#ifdef HVEN_TESTING
    if (route.seam_exhaust_elastic) {
        ladder_usable = false;
    }
    if (!is_restoration_sub_driver_ && detail::testing::SqpLadderSeam::exhaust_main_elastic > 0) {
        --detail::testing::SqpLadderSeam::exhaust_main_elastic;
        ladder_usable = false;
    }
#endif
    // With the rows met, a zero elastic step is committed without a judgement like any other. So
    // one that is zero only after the projection is treated as in read_projected_zero_step, but
    // refused as an exhausted ladder. Off the rows place_trial_point asks.
    std::optional<QpSolution> elastic_answer;
    bool elastic_projected_zero_refused = false;
    double elastic_projected_norm = 0.0;
#ifdef HVEN_TESTING
    // A chosen step in place of the elastic answer's.
    const auto replace_elastic_step = [&](QpSolution &answer) {
        if (detail::testing::SqpLadderSeam::replace_elastic_answers > 0 &&
            !is_restoration_sub_driver_ &&
            static_cast<Index>(detail::testing::SqpLadderSeam::replacement_step.size()) ==
                answer.x.size()) {
            --detail::testing::SqpLadderSeam::replace_elastic_answers;
            ++detail::testing::SqpLadderSeam::replaced_elastic_answers;
            answer.x = Eigen::Map<const Vec>(
                detail::testing::SqpLadderSeam::replacement_step.data(),
                static_cast<Index>(detail::testing::SqpLadderSeam::replacement_step.size()));
        }
    };
#endif
    if (ladder_usable && !mj.off_rows(mj.row.violation_l1, opts_.common.feasibility_tol)) {
        elastic_answer = elastic_project(report.elastic, st.subproblem.qp, report.qs_e,
                                         /*carry_multipliers=*/report.prices_verified);
#ifdef HVEN_TESTING
        replace_elastic_step(*elastic_answer);
#endif
        if (projection_zeroes_step(
                st.iterate.x, seam.lower(), seam.upper(), *elastic_answer,
                region_limited_after_pins(*elastic_answer, st.subproblem.step_limit_sides),
                opts_.qp.feasibility_tol)) {
            const detail::TestReading reading = test_answer(st, seam, *elastic_answer);
            if (reading == detail::TestReading::kPasses) {
                route.projected_zero_commit = true;
                ++detail::exp_slot(st.record.out.counters.diagnostics.experimental,
                                   detail::kExpSlotSqpBoxProjectionConvergedSteps);
            } else if (reading == detail::TestReading::kBoundProductsOnly &&
                       projected_step_passes(st, seam, *elastic_answer)) {
                route.keep_projected_step = true;
            } else {
                Vec x_box;
                (void)detail::project_step_onto_box(st.iterate.x, seam.lower(), seam.upper(),
                                                    elastic_answer->x, x_box);
                elastic_projected_norm = elastic_answer->x.lpNorm<Eigen::Infinity>();
                ladder_usable = false;
                elastic_projected_zero_refused = true;
                ++detail::exp_slot(st.record.out.counters.diagnostics.experimental,
                                   detail::kExpSlotSqpBoxProjectionRefusedSteps);
            }
        }
    }

    const SqpElasticLadderRow lr =
        detail::make_elastic_ladder_row(report, entry, main_qp_status, ladder_usable);
    route.ladder_row = lr;

    if (!ladder_usable) {
        emit_message([&] {
            MessageTraceEvent m = make_sqp_message(MessageKind::kElasticExhausted, iter);
            m.k = report.rungs_climbed;
            m.ladder = lr;
            return m;
        });
        mj.row.qp_solved = true;
        mj.row.elastic_applied = true;
        mj.row.elastic_rho0_ceiling_hit = route.rho0_ceiling_hit;
        mj.row.ladder = route.ladder_row;
        // The main QP's status; that of the last rung is in `ladder`. On the fallback's route
        // `mj.qs` is not the main QP's answer, so what is read from it is left out.
        mj.row.qp_status = main_qp_status;
        mj.row.qp_inexact_reason = mj.fallback_report ? std::nullopt : mj.qs.inexact_reason;
        mj.row.qp_inexact_disposition =
            mj.fallback_report ? std::nullopt : mj.qs.inexact_disposition;
        mj.row.qp_second_order = mj.fallback_report ? std::nullopt : report_of(mj.qs);
        mj.row.qp_minor_iters = report.qp_minor_iters;
        mj.row.qp_factorizations = report.qp_factorizations;
        // For the record: no step is taken from here.
        mj.row.step_norm =
            elastic_projected_zero_refused ? elastic_projected_norm : report.step_norm;
        mj.row.verdict = StepVerdict::kRestore;
        // x + p inside the bounds is offered to the restoration. Not a zero step, which is x
        // itself.
        const bool have_p = !elastic_projected_zero_refused && report.p_elastic.size() == st.n &&
                            report.p_elastic.lpNorm<Eigen::Infinity>() > 0.0;
        const Vec x_elastic = have_p ? Vec((st.iterate.x + report.p_elastic)
                                               .cwiseMax(seam.lower())
                                               .cwiseMin(seam.upper()))
                                     : Vec();
        RestorationCandidate elastic_cand;
        if (have_p && opts_.advanced.restoration_elastic_seed) {
            elastic_cand.x = &x_elastic;
        }
        switch (retry_or_end_after_elastic_ladder(st, mj, seam, iter)) {
        case AfterFailure::kRetry:
            return MajorOutcome::kContinue;
        case AfterFailure::kEnd:
            return record_final_attempt(st, mj, MajorOutcome::kFinishQpFailure);
        case AfterFailure::kRestore:
            break;
        }
        // The row is pushed after this call, which sets `row.restoration_seed_used`.
        const RestorationOutcome elastic_outcome =
            enter_restoration(st, mj, seam, nlp_assembly, iter, elastic_cand);
        // A restoration phase that may switch its curvature model (PhaseInputs::stop_on_qp_failure)
        // cannot enter another restoration. The refusal is counted as a switch: the solve around it
        // can then start the phase again from this iterate with the regularized model.
        if (elastic_outcome == RestorationOutcome::kRefused && phase_.stop_on_qp_failure &&
            !allow_restoration_) {
            ++st.record.out.counters.diagnostics.restoration_curvature_switches;
        }
        // The elastic answer has slack variables too, so it is no active set for the warm start:
        // the seed stands in for it (kFinishRestorationSeed).
        return end_major_after_restoration(st, mj, elastic_outcome,
                                           MajorOutcome::kFinishRestorationSeed);
    }

    mj.qs = elastic_answer ? std::move(*elastic_answer)
                           : elastic_project(report.elastic, st.subproblem.qp, report.qs_e,
                                             /*carry_multipliers=*/report.prices_verified);
#ifdef HVEN_TESTING
    if (mj.row.violation_l1 > opts_.common.feasibility_tol) {
        replace_elastic_step(mj.qs);
    }
#endif
    route.elastic_applied = true;
    route.elastic_weight_exhausted = report.weight_exhausted;
    mj.relaxed_step_open = !report.closed_in_solver_units;
    return std::nullopt;
}

// Ends an iteration that asked for a restoration; `refused` is the end where the solve does not go
// on. The row is pushed after enter_restoration, so that it says whether the phase was entered. A
// stop inside the phase is read before the push: one that the callback of this row asks for is not
// that stop.
SqpSolverImpl::MajorOutcome SqpSolverImpl::end_major_after_restoration(SolveState &st,
                                                                       MajorState &mj,
                                                                       RestorationOutcome outcome,
                                                                       MajorOutcome refused) {
    mj.interrupted_exit = st.limits.interrupted;
    mj.token_exit = st.limits.token_interrupt;
    mj.row.restoration_entered = outcome != RestorationOutcome::kRefused;
    if (outcome == RestorationOutcome::kResumed) {
        push_history(st, mj, mj.row);
        return MajorOutcome::kContinue;
    }
    return record_final_attempt(st, mj, refused);
}

SqpSolverImpl::MajorOutcome
SqpSolverImpl::retry_or_end_after_qp_failure(SolveState &st, MajorState &mj, AssemblyEvalSeam &seam,
                                             NlpModelAssembly &nlp_assembly, Index iter,
                                             QpAnswerRoute &route) {
    // Counted by kind: `rejected_steps` does not tell an iteration limit from a failed computation.
    // An attempt that the retry at the iteration limit has replaced is not counted: it is in
    // `qp_cap_retries`.
    const char *const failure_s = count_qp_failure(st.record, mj);
    const auto note_failure = [&](bool ends_solve) {
        emit_qp_failure(st, iter, failure_s, ends_solve);
    };
    // In a restoration phase that may switch its curvature model, a failed subproblem that gets
    // here (the elastic ladder can have answered it before) ends this run at its iterate, which has
    // not moved. The solve around it can start the phase again there with the regularized model.
    if (phase_.stop_on_qp_failure && mj.walk_owns_this_qp) {
        ++st.record.out.counters.diagnostics.restoration_curvature_switches;
        ++st.record.out.counters.rejected_steps;
        count_rejection(st.record.out.counters, detail::RejectCause::kNone,
                        st.iterate.counted_run_at_iterate + 1);
        note_failure(false);
        return record_final_attempt(st, mj, MajorOutcome::kFinishQpFailure);
    }
    // Unless it was offered ahead of the ladder.
    if (!route.failure_step_offered && offer_failure_step(st, mj, seam, route)) {
        note_failure(false);
        push_history(st, mj, mj.row);
        return MajorOutcome::kCommitAccepted;
    }
    switch (retry_failed_subproblem(st, mj, seam, iter, failure_s, route)) {
    case AfterFailure::kRetry:
        return MajorOutcome::kContinue;
    case AfterFailure::kEnd:
        return record_final_attempt(st, mj, MajorOutcome::kFinishQpFailure);
    case AfterFailure::kRestore:
        break;
    }
    const RestorationOutcome outcome = enter_restoration(st, mj, seam, nlp_assembly, iter);
    // `mj.qs` is in the variables of this problem and was asked at x, so its active set can go into
    // the warm start although the solve failed. Not where the restoration has moved x
    // (end_after_restoration).
    return end_major_after_restoration(st, mj, outcome, MajorOutcome::kFinishRestorationQp);
}

bool SqpSolverImpl::place_trial_point(SolveState &st, MajorState &mj, AssemblyEvalSeam &seam,
                                      QpAnswerRoute &route) {
    // The engine meets the bounds only to its tolerance, and a model can be undefined outside them
    // (a square root, a logarithm). So the step is projected onto the bounds around x and the trial
    // is formed from it. From here on `qs.x` is the projected step; the multipliers stay the
    // subproblem's.
    {
        const double raw_norm = mj.row.step_norm;
        const detail::BoxProjectedStep b = detail::project_step_onto_box(
            st.iterate.x, seam.lower(), seam.upper(), mj.qs.x, mj.x_trial);
        count_box_projection(st.record.out.counters.diagnostics.experimental, b);
        if (b.step_changed) {
            mj.row.step_norm = mj.qs.x.size() > 0 ? mj.qs.x.lpNorm<Eigen::Infinity>() : 0.0;
            const bool raw_zero = raw_norm <= qp_no_motion_tol(opts_.qp.feasibility_tol, raw_norm);
            // What the projection leaves of a zero step is rounding, not a step that the subproblem
            // chose: the trial is x, as for d = 0 in KLV. The same where x has passed the test with
            // these multipliers.
            if (!mj.row.region_limited &&
                (route.projected_zero_commit || route.keep_projected_step || raw_zero) &&
                mj.row.step_norm <= qp_no_motion_tol(opts_.qp.feasibility_tol, mj.row.step_norm)) {
                // Except where only the bounds' products keep x from passing with these multipliers
                // and the end of the step passes: with a zero step x would be refused again.
                if (!route.projected_zero_commit && !route.keep_projected_step &&
                    mj.row.step_norm > 0.0) {
                    route.keep_projected_step =
                        test_answer(st, seam, mj.qs) == detail::TestReading::kBoundProductsOnly &&
                        projected_step_passes(st, seam, mj.qs);
                }
                if (!route.keep_projected_step) {
                    mj.qs.x.setZero();
                    mj.x_trial = st.iterate.x;
                    mj.row.step_norm = 0.0;
                }
            }
        }
    }
    // Off the rows a zero elastic step means an exhausted ladder (judge_step). It is asked first: h
    // is the sum over the rows and the test reads each of them, so x can pass it here. Then the
    // zero step is committed, and x is not sent to a restoration.
    bool elastic_zero_passes = false;
    if (route.elastic_applied && !route.keep_projected_step && !route.projected_zero_commit &&
        !mj.row.region_limited && mj.off_rows(mj.row.violation_l1, opts_.common.feasibility_tol) &&
        mj.row.step_norm <= qp_no_motion_tol(opts_.qp.feasibility_tol, mj.row.step_norm)) {
        const detail::TestReading reading = test_answer(st, seam, mj.qs);
        if (reading == detail::TestReading::kBoundProductsOnly) {
            route.keep_projected_step = projected_step_passes(st, seam, mj.qs);
        } else if (reading == detail::TestReading::kPasses) {
            mj.qs.x.setZero();
            mj.x_trial = st.iterate.x;
            mj.row.step_norm = 0.0;
            elastic_zero_passes = true;
        }
    }
    return elastic_zero_passes;
}

void SqpSolverImpl::measure_trial(SolveState &st, MajorState &mj, AssemblyEvalSeam &seam) {
    // Values only: the judgement reads no derivative. They are added where the trial is accepted.
    mj.ev_trial = trial_values(seam, mj.x_trial, st.record.out.evaluation_errors);

    mj.ctx.f_old = st.iterate.ev.f;
    mj.ctx.f_new = mj.ev_trial.f;
    mj.ctx.h_old = mj.row.violation_l1;
    mj.ctx.h_new = constraint_violation_l1(mj.ev_trial);
    mj.ctx.pred_df =
        st.subproblem.quasi_newton.bridge
            ? st.subproblem.quasi_newton.bridge->predicted_decrease(st.subproblem.qp, mj.qs.x)
            : predicted_decrease(st.subproblem.qp, mj.qs.x);
    mj.ctx.tr_active = mj.row.region_limited;
    mj.ctx.rejections_at_iterate = st.iterate.rejections_at_iterate;
    mj.row.switching_ratio = detail::switching_ratio_value(
        mj.ctx.pred_df, detail::kFunnelDelta * mj.ctx.h_old * mj.ctx.h_old);
    // For the record, in the caller's units. The judgement reads `mj.ctx`.
    {
        const detail::ProblemScaling &sc = st.solve_scaling;
        mj.row.pred_df = sc.active ? mj.ctx.pred_df / sc.obj : mj.ctx.pred_df;
        mj.row.f_trial = sc.active ? mj.ev_trial.f / sc.obj : mj.ev_trial.f;
        mj.row.h_trial = violation_l1_caller_units(mj.ev_trial.ce, mj.ev_trial.ci, sc);
        mj.row.h_lin = linearized_violation_l1(st.subproblem.qp, mj.qs.x, seam.me(), seam.mi(), sc);
        if (!mj.row.h_lin) { // the subproblem carries fewer rows than the model
            mj.row.h_lin = detail::linearized_violation_all_rows(st.iterate.ev, mj.qs.x, sc);
        }
    }
}

std::optional<SqpSolverImpl::MajorOutcome>
SqpSolverImpl::end_major_if_zero_step_is_final(SolveState &st, MajorState &mj,
                                               AssemblyEvalSeam &seam, const QpAnswerRoute &route,
                                               bool zero_step, bool elastic_zero_passes) {
    // x has passed the test, and its subproblem has no step: x stands, with the multipliers that
    // passed. An answer of the kernel engine itself says that it has found no way down.
    if (zero_step && mj.passed_before_asking) {
        st.iterate.way_down_here = !mj.row.kernel_step || mj.row.elastic_applied;
        ++st.record.out.counters.diagnostics
              .evals_values; // the trial was evaluated, and x is the end
        push_history(st, mj, mj.row);
        return MajorOutcome::kFinishCurrent;
    }

    // Equality rows were left out of the QP, and there is a suspicion that they contradict the
    // others. It is settled at a second iterate, to which a zero step does not lead. So the rows go
    // back into the QP.
    bool hand_off_enabled = true;
#ifdef HVEN_TESTING
    hand_off_enabled = !detail::testing::EqualityBasisSeam::disable_hand_off;
#endif
    if (zero_step && !route.keep_projected_step && !elastic_zero_passes && st.subproblem.eqb.on &&
        st.subproblem.eqb.suspect && hand_off_enabled) {
        remember_unjudged_subproblem(st, mj);
        hand_off_equality_basis(st.subproblem.eqb, st.record.out.equality_basis, seam.me());
        drop_row_coordinate_carries(st);
        st.subproblem.subproblem_is_stale = true;
        push_history(st, mj, mj.row);
        return MajorOutcome::kContinue;
    }
    return std::nullopt;
}

SqpSolverImpl::TrialJudgement SqpSolverImpl::judge_step(SolveState &st, MajorState &mj,
                                                        AssemblyEvalSeam &seam, Index iter,
                                                        const QpAnswerRoute &route, bool zero_step,
                                                        bool elastic_zero_passes) {
    // Off the rows a zero step of the elastic QP leaves the linearized violation as it is. That is
    // not ||d|| = 0 of KLV but an exhausted ladder: a restoration without a candidate. Not where
    // place_trial_point has kept the step or found that x passes the test.
    const bool zero_elastic_exhaustion = zero_step && route.elastic_applied &&
                                         !route.keep_projected_step && !elastic_zero_passes &&
                                         mj.off_rows(mj.ctx.h_old, opts_.common.feasibility_tol);
    StepVerdict verdict = zero_elastic_exhaustion ? StepVerdict::kRestore
                          : zero_step ? StepVerdict::kAcceptObjectiveStep
                                      : judge_trial(st, seam, mj.ctx, mj.x_trial, mj.ev_trial);
    mj.unjudged = zero_step;
    if (!zero_step) {
        mj.judged = true;
        st.subproblem.asked.clear(); // this step was judged
        st.iterate.x_stood = false;
    }
    // From an end that is being checked only an accepted step leads away.
    if (mj.is_end_check && verdict == StepVerdict::kRestore) {
        verdict = StepVerdict::kReject;
    }
    // Read before a correction is judged.
    const detail::RejectCause reject_cause = verdict == StepVerdict::kReject
                                                 ? st.globalization.strategy->last_reject_cause()
                                                 : detail::RejectCause::kNone;
    // A step of the elastic QP, refused by Eq. (12). The least linearized violation within the
    // radius cannot fall when the radius shrinks. So if this step has that least value, and it is
    // above kFunnelBeta times the funnel width, a smaller radius does not bring the linearized
    // violation below that, and the restoration is asked for now and not at the floor of the
    // radius. Two premises can fail. That the step has the least value is taken from the ladder
    // (ElasticLadderReport::weight_exhausted), which can be evidence and no proof. And Eq. (12)
    // reads the true violation, which a smaller radius can still lower. So the request can come too
    // early; it is made only where the rule of entry admits a restoration now.
    //
    // On a reduced equality basis the QP has fewer rows than the funnel measures. The violation is
    // then read over all rows, and a proof of the ladder, which is about its own rows, is evidence
    // only.
    if (verdict == StepVerdict::kReject && reject_cause == detail::RejectCause::kFunnelDecrease &&
        opts_.advanced.elastic_funnel_restoration) {
        if (const auto *funnel =
                dynamic_cast<const FunnelStrategy *>(st.globalization.strategy.get())) {
            std::optional<double> h_lin = linearized_violation_l1(
                st.subproblem.qp, mj.qs.x, seam.me(), seam.mi(), detail::ProblemScaling{});
            if (!h_lin) {
                h_lin = detail::linearized_violation_all_rows(st.iterate.ev, mj.qs.x);
            }
            const bool entry_ok = detail::restoration_entry_admissible(
                st.restoration.entries, opts_.advanced.max_restoration_entries,
                st.record.out.counters.steps_accepted, st.restoration.accepted_at_resume);
            if (detail::elastic_step_requests_restoration(
                    true, allow_restoration_, entry_ok, route.elastic_applied,
                    route.elastic_weight_exhausted, true,
                    mj.off_rows(mj.ctx.h_old, opts_.common.feasibility_tol), h_lin,
                    funnel->width())) {
                verdict = StepVerdict::kRestore;
            }
        }
    }
    if (phase_.wrapper != nullptr && zero_step && !zero_elastic_exhaustion &&
        mj.x_trial == st.iterate.x) {
        st.as_restoration.stepped_zero = true;
        st.as_restoration.zero_step_lambda_e = st.iterate.lambda_e;
        st.as_restoration.zero_step_lambda_i = st.iterate.lambda_i;
    }
    // Without a judgement of its own: taking this commit back must not take back the width that an
    // earlier step changed.
    if (zero_step && !zero_elastic_exhaustion) {
        if (auto *funnel = dynamic_cast<FunnelStrategy *>(st.globalization.strategy.get())) {
            funnel->note_unjudged_commit();
        }
    }

    // Not for a trial that could not be evaluated: the right-hand side of the correction is made of
    // its constraint values.
    if (verdict == StepVerdict::kReject && opts_.advanced.second_order_correction &&
        !route.elastic_applied && mj.ctx.h_new > mj.ctx.h_old && mj.ev_trial.all_finite) {
        try_second_order_correction(st, mj, seam, iter, route, verdict);
    }

    // Counted as an evaluation of values. An accepted trial is counted with its derivatives
    // (commit_step).
    if (mj.soc_applied || !(verdict == StepVerdict::kAcceptObjectiveStep ||
                            verdict == StepVerdict::kAcceptFeasibilityStep)) {
        ++st.record.out.counters.diagnostics.evals_values;
    }
    return TrialJudgement{verdict, reject_cause, zero_elastic_exhaustion};
}

void SqpSolverImpl::try_second_order_correction(SolveState &st, MajorState &mj,
                                                AssemblyEvalSeam &seam, Index iter,
                                                const QpAnswerRoute &route, StepVerdict &verdict) {
    ++st.record.out.counters.soc_steps;

    bool soc_projection_ok = true;
    const QpProblem soc_qp =
        st.subproblem.eqb.basis.reduces()
            ? build_reduced_soc_subproblem(st.subproblem.eqb.basis, st.subproblem.qp, st.iterate.ev,
                                           mj.ev_trial, mj.qs.x, mj.qs.ineq_active,
                                           soc_projection_ok, &inner_failures_)
            : build_soc_subproblem(st.subproblem.qp, st.iterate.ev, mj.ev_trial, mj.qs.x,
                                   mj.qs.ineq_active);
    if (!soc_projection_ok) {
        ++st.record.out.equality_basis.lift_refusals;
        ++st.record.out.equality_basis.lift_refusal_sites.soc_projection;
        st.subproblem.eqb.refuse_pending = true;
    }

    QpSolution seed_soc = mj.qs; // a copy: `qs` is still read
    seed_soc.x.setZero();
    QpSolveOverrides soc_overrides;
    soc_overrides.trust_region_radius = st.iterate.delta;
    set_row_accuracy(st, soc_overrides); // see kRowAccuracyKappa
    const bool soc_on_kernel = solve_correction(st, mj, soc_qp, seed_soc, soc_overrides, iter);

    if (mj.qs_soc.status == QpStatus::kIterationLimit) {
        ++st.record.out.counters.diagnostics.soc_qp_iteration_limits;
    }
    detail::accumulate_qp_counters(st.record.out.counters, mj.qs_soc.counters);

    if (mj.qs_soc.status == QpStatus::kOptimal) {
        // The answer is a whole step from x, not one from the trial point.
        count_box_projection(st.record.out.counters.diagnostics.experimental,
                             detail::project_step_onto_box(st.iterate.x, seam.lower(), seam.upper(),
                                                           mj.qs_soc.x, mj.x_soc));
        mj.ev_soc = trial_values(seam, mj.x_soc, st.record.out.evaluation_errors);
        // For the record, in the caller's units.
        mj.row.soc_f = st.solve_scaling.active ? mj.ev_soc.f / st.solve_scaling.obj : mj.ev_soc.f;
        mj.row.soc_h = violation_l1_caller_units(mj.ev_soc.ce, mj.ev_soc.ci, st.solve_scaling);

        StepContext soc_ctx;
        soc_ctx.f_old = st.iterate.ev.f;
        soc_ctx.f_new = mj.ev_soc.f;
        soc_ctx.h_old = mj.row.violation_l1;
        soc_ctx.h_new = constraint_violation_l1(mj.ev_soc);
        soc_ctx.pred_df = mj.ctx.pred_df; // that of the first step
        soc_ctx.tr_active = mj.row.region_limited;
        soc_ctx.rejections_at_iterate = st.iterate.rejections_at_iterate;

        const StepVerdict soc_verdict = judge_trial(st, seam, soc_ctx, mj.x_soc, mj.ev_soc);
        if (soc_verdict == StepVerdict::kAcceptObjectiveStep ||
            soc_verdict == StepVerdict::kAcceptFeasibilityStep) {
            mj.soc_applied = true;
            mj.row.kernel_step = soc_on_kernel; // the correction's step
            verdict = soc_verdict;
            mj.ctx = soc_ctx;
            ++st.record.out.counters.diagnostics.soc_applied;
            // It becomes the evaluation of the next iterate.
            refresh_derivatives_at(seam, mj.ev_soc, mj.x_soc, mj.soc_derivative_failure);
            ++st.record.out.counters.evals_full;
        } else {
            ++st.record.out.counters.diagnostics.soc_rejected;
            ++st.record.out.counters.diagnostics.evals_values;
        }
    } else {
        ++st.record.out.counters.diagnostics.soc_qp_infeasible;
    }
    if (soc_on_kernel && !mj.soc_applied) {
        main_kernel().put_back_labels();
    }
}

SqpSolverImpl::MajorOutcome SqpSolverImpl::shrink_or_restore_after_rejection(
    SolveState &st, MajorState &mj, AssemblyEvalSeam &seam, NlpModelAssembly &nlp_assembly,
    Index iter, StepVerdict verdict, detail::RejectCause reject_cause) {
    // The multipliers of this answer are not taken over: they belong to a step that was not taken,
    // and would change the Hessian. Those of a point that the kernel engine left on its way are not
    // that step's: take_left_end, below, can put them in the place of the iterate's. One rejection
    // is counted, also where a correction was tried.
    count_rejected_step(st, reject_cause == detail::RejectCause::kNone
                                ? detail::RejectCause::kUnclassified
                                : reject_cause);
    // The pair of the rejected trial, with the multipliers of this QP
    // (SqpOptions::lbfgs_update_on_reject, off by default). It takes one more evaluation of the
    // derivatives. A failure there is not the iterate's, so it is counted here.
    if (st.subproblem.quasi_newton.model && opts_.advanced.lbfgs_update_on_reject &&
        mj.ev_trial.all_finite) {
        NlpEval ev_t = mj.ev_trial;
        std::string ev_t_failure;
        refresh_derivatives_at(seam, ev_t, mj.x_trial, ev_t_failure);
        const Index counted = st.record.out.evaluation_errors.count;
        note_derivative_failure(st.record.out.evaluation_errors, ev_t, ev_t_failure,
                                "at a rejected trial point");
        mj.trial_derivatives_counted = st.record.out.evaluation_errors.count > counted;
        ++st.record.out.counters.evals_full;
        Vec le_qp;
        (void)detail::inner_lift(detail::InnerPlace::kLiftRejectedPair, &inner_failures_,
                                 st.subproblem.eqb.basis, mj.qs.lambda_e, le_qp);
        const Index ns = st.subproblem.quasi_newton.bridge->n_struct();
        qn_offer_pair(st.subproblem.quasi_newton, mj.x_trial - st.iterate.x,
                      lagrangian_gradient(ev_t, le_qp, mj.qs.lambda_i) -
                          lagrangian_gradient(st.iterate.ev, le_qp, mj.qs.lambda_i),
                      st.iterate.x.head(ns).lpNorm<Eigen::Infinity>(), st.record.out.counters);
    }
    // The least radius stands for alpha_min of KLV Algorithm 4. A radius below it is neither taken
    // nor raised to it: the cases below decide. rejection_hits_floor reads the radius that the
    // shrink would leave.
    if (rejection_hits_floor(st.iterate.delta, mj.row.step_norm)) {
        if (mj.passed_before_asking) { // no smaller region: x is the answer
            st.iterate.way_down_here = true;
            push_history(st, mj, mj.row);
            return MajorOutcome::kFinishCurrent;
        }
        if (mj.is_end_check) { // the end stands; the next major finds that and leaves
            st.end_check.at_floor = true;
            push_history(st, mj, mj.row);
            return MajorOutcome::kContinue;
        }
        if (trust_region_floor_exit(mj, st.iterate.ev.f, mj.ctx.pred_df)) {
            ++st.record.out.counters.diagnostics.trust_region_floor_exits;
            st.limits.exit_reason = StopReason::kTrustRegionFloor;
            return record_final_attempt(st, mj, MajorOutcome::kFinishQpFailure);
        }
        if (st.subproblem.quasi_newton.model) {
            qn_reset(st.subproblem.quasi_newton, detail::ResetReason::kRadiusFloor,
                     st.record.out.counters);
        }
        const RestorationOutcome outcome =
            enter_restoration(st, mj, seam, nlp_assembly, iter, {&mj.x_trial, &mj.ev_trial});
        return end_major_after_restoration(st, mj, outcome, MajorOutcome::kFinishRestorationQp);
    }
    push_history(st, mj, mj.row);
    // `row.step_norm` is that of the first step, also where a correction was tried.
    st.iterate.delta = rejected_radius(st.iterate.delta, mj.row.step_norm);
    if (!take_left_end(st, mj)) {
        st.subproblem.seed = std::move(mj.qs);
        st.subproblem.seed.x.setZero(); // the centre of the trust region: the step 0
        st.subproblem.have_seed = true;
    }
    return MajorOutcome::kContinue;
}

void SqpSolverImpl::commit_step(SolveState &st, MajorState &mj, AssemblyEvalSeam &seam) {
    // First: the subproblem is remembered as it was asked, before x, the multipliers, the seed and
    // the model change.
    remember_unjudged_subproblem(st, mj);
    // For roll_back_nonfinite_step, before the radius and the iterate change. x and its evaluation
    // are swapped in further below.
    st.iterate.rollback.delta = st.iterate.delta;
    st.iterate.rollback.step_inf = mj.row.step_norm;
    st.iterate.rollback.rejections_at_iterate = st.iterate.rejections_at_iterate;
    st.iterate.rollback.counted_run_at_iterate = st.iterate.counted_run_at_iterate;
    st.iterate.rollback.lambda_e = st.iterate.lambda_e;
    st.iterate.rollback.lambda_i = st.iterate.lambda_i;
    st.iterate.rollback.left_downhill = st.iterate.left_downhill;
    st.iterate.rollback.way_down_here = std::exchange(st.iterate.way_down_here, false);
    st.iterate.rollback.moved_onto_bounds = std::exchange(st.iterate.moved_onto_bounds, false);
    st.iterate.rollback.since_end = st.end_check.since;

    // The radius is settled before the iterate moves. pred_df and region_limited are those of the
    // first step, also where a corrected one is committed. An infinite radius (no trust region)
    // must stay: the minimum with trust_region_max below would make it finite. The step of a failed
    // subproblem earns no larger radius.
    const double actual_df = st.iterate.ev.f - mj.ctx.f_new;
    if (mj.is_end_check) {
        st.end_check.left = detail::LeftIterate{st.iterate.ev.f, mj.ctx.pred_df};
        st.end_check.open = false;
        ++kernel_counts_.end.left;
    }
    if (mj.fall_since_left && !mj.row.elastic_applied) { // the ladder's step is its own
        st.iterate.left_downhill = detail::LeftIterate{st.iterate.ev.f, *mj.fall_since_left};
    }
    // Said of the subproblem at x. A corrected step is not its step, also where the
    // correction was the kernel's.
    if (!mj.row.kernel_step || mj.soc_applied) {
        kernel_counts_.forget_way_down();
    }
    // Solves on the kernel engine alone widen after a feasibility step without the ratio of actual
    // to predicted decrease (feasibility_step_widens). Not after a corrected step, which is not the
    // one the prediction was for.
    const bool widens_for_feasibility =
        kernel_alone() && mj.row.verdict == StepVerdict::kAcceptFeasibilityStep &&
        !mj.soc_applied && !mj.failure_step && mj.row.region_limited &&
        std::isfinite(st.iterate.delta) &&
        detail::feasibility_step_widens(
            mj.relaxed_step_open, mj.ctx.h_old,
            mj.relaxed_step_open ? detail::linearized_violation_all_rows(st.iterate.ev, mj.qs.x)
                                       .value_or(std::numeric_limits<double>::infinity())
                                 : 0.0,
            mj.ctx.h_new);
    if (widens_for_feasibility ||
        trust_region_grows(opts_.advanced.trust_region_growth, mj.failure_step,
                           mj.row.region_limited, std::isfinite(st.iterate.delta), mj.ctx.pred_df,
                           actual_df, mj.row.verdict == StepVerdict::kAcceptFeasibilityStep)) {
        st.iterate.delta = std::min(st.iterate.delta * kTrGrowFactor, opts_.trust_region_max);
    }
    // The old half of the quasi-Newton pair.
    Vec qn_x_old;
    NlpEval qn_ev_old;
    if (st.subproblem.quasi_newton.model) {
        qn_x_old = st.iterate.x;
        qn_ev_old = st.iterate.ev;
    }
    // Both branches below write x and its evaluation whole.
    st.iterate.rollback.x.swap(st.iterate.x);
    std::swap(st.iterate.rollback.ev, st.iterate.ev);
    st.iterate.rollback.valid = true;
    st.iterate.rollback.counted = !mj.soc_applied && !mj.ev_trial.all_finite;
    st.iterate.at_start = false;

    if (mj.soc_applied) {
        st.iterate.x = mj.x_soc;
        st.iterate.ev = std::move(mj.ev_soc); // with derivatives since it was accepted
        st.iterate.derivative_failure = std::move(mj.soc_derivative_failure);
        if (!detail::inner_lift(detail::InnerPlace::kLiftCorrectionStep, &inner_failures_,
                                st.subproblem.eqb.basis, mj.qs_soc.lambda_e, st.iterate.lambda_e)) {
            ++st.record.out.equality_basis.lift_refusals;
            ++st.record.out.equality_basis.lift_refusal_sites.commit_lift;
            st.subproblem.eqb.refuse_pending = true; // with 0 for the rows left out
        }
        st.iterate.lambda_i = mj.qs_soc.lambda_i;
        st.subproblem.seed = std::move(mj.qs_soc);
    } else {
        // The trial was judged on its values; the iterate needs the derivatives.
        st.iterate.x = mj.x_trial;
        st.iterate.ev_lags_x = true;
        st.iterate.derivative_failure.clear();
        refresh_derivatives_at(seam, mj.ev_trial, mj.x_trial, st.iterate.derivative_failure);
        ++st.record.out.counters.evals_full;
        st.iterate.ev = std::move(mj.ev_trial);
        st.iterate.ev_lags_x = false;
        // The multipliers of a failed solve are not taken over. The old ones stay; they were found
        // at the old x and are no evidence at the new one, where the convergence test reads them
        // with all its conditions.
        if (!mj.failure_step) {
            if (!detail::inner_lift(detail::InnerPlace::kLiftStep, &inner_failures_,
                                    st.subproblem.eqb.basis, mj.qs.lambda_e, st.iterate.lambda_e)) {
                ++st.record.out.equality_basis.lift_refusals;
                ++st.record.out.equality_basis.lift_refusal_sites.commit_lift;
                st.subproblem.eqb.refuse_pending =
                    true; // the lift with 0 in the entries of the rows that were left out
            }
            st.iterate.lambda_i = mj.qs.lambda_i;
        }
        st.subproblem.seed = std::move(mj.qs);
    }
    ++st.record.out.counters.steps_accepted;
    if (mj.row.verdict == StepVerdict::kAcceptObjectiveStep) {
        ++st.record.out.counters.diagnostics.accepted_f_type;
    } else {
        ++st.record.out.counters.diagnostics.accepted_h_type;
    }
    // The step that was taken, corrected or not, with the multipliers of the new iterate.
    if (st.subproblem.quasi_newton.model) {
        qn_offer_committed_pair(st, qn_x_old, qn_ev_old);
    }
    st.iterate.rejections_at_iterate = 0;
    st.iterate.counted_run_at_iterate = 0;
    st.subproblem.subproblem_is_stale = true;
    // The seed is a guess of the active set. Its x is the centre of the trust region: the step 0.
    st.subproblem.seed.x.setZero();
    st.subproblem.have_seed = true;
    st.iterate.x_stood = mj.unjudged && detail::same_bits(st.iterate.x, st.iterate.rollback.x);
}

} // namespace hven::detail

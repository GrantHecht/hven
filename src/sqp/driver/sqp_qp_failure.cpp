// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// sqp_qp_failure.cpp -- what follows a subproblem without a usable answer. Decided here: which
// retry comes next, and whether the solve ends or asks for a restoration when none is left. Also
// the message that reports the failure.
// Not here: the order in which step, ladder and retry are tried (`route_failed_qp_answer` in
// sqp_major.cpp), whether the ladder is entered (sqp_elastic_ladder.cpp).

#include <algorithm>
#include <cassert>
#include <cstddef>
#include <cstring>
#include <limits>
#include <utility>

#include <hven/detail/sqp/globalization/restoration.h>
#include <hven/detail/sqp/quasi_newton/lbfgs_damped.h>
#include <hven/detail/sqp/sqp_solver_impl.h>
#include <hven/solver/step_verdict.h>

#include "sqp_record.h"
#include "sqp_solver_internal.h"
#include "sqp_solver_state.h"
#include "sqp_subproblem.h"

namespace hven::detail {

void SqpSolverImpl::choose_failure_route(SolveState &st, MajorState &mj,
                                         const AssemblyEvalSeam &seam, QpAnswerRoute &route) {
    // A solve of the active-set engine that ended because it stagnated can stop outside the bounds
    // of the subproblem, by more than qp_failure_is_retryable allows. So the point is projected
    // onto the bounds and the trust region before the route is chosen. Only for this end and a
    // finite point: elsewhere a point outside the bounds says that the solve went wrong, which is
    // what qp_failure_is_retryable is there to refuse.
    if (mj.walk_owns_this_qp && mj.qs.counters.diagnostics.stagnation_stops > 0 &&
        (mj.qs.status == QpStatus::kNumericalError || mj.qs.status == QpStatus::kIterationLimit) &&
        mj.qs.x.size() == st.subproblem.qp.n() && mj.qs.x.allFinite()) {
        if (project_onto_subproblem_box(st.subproblem.qp,
                                        std::min(st.iterate.delta, opts_.qp.trust_region_radius),
                                        mj.qs.x)) {
            ++st.record.out.counters.diagnostics.qp_failure_box_projections;
        }
    }

    const bool retryable =
        qp_failure_is_retryable(st.subproblem.qp, mj.qs, opts_.common.feasibility_tol);
    const bool rung_left =
        st.subproblem.qp_failures_in_a_row < opts_.advanced.max_consecutive_qp_failures &&
        retryable && next_rung(st, mj) != RetryRung::kNone;
    route.without_proof = elastic_reasons_without_proof(st, mj, seam, retryable, rung_left);
}

bool qp_failure_is_retryable(const QpProblem &qp, const QpSolution &qs, double bound_tol) {
    switch (qs.status) {
    case QpStatus::kNumericalError:
    case QpStatus::kIterationLimit:
    case QpStatus::kInexact: // decided before (resolve_qp_inexact); a failure if it is still here
        break;
    case QpStatus::kOptimal:
    case QpStatus::kInfeasible:
        return false;
    }
    if (qs.x.size() != qp.n() || !qs.x.allFinite()) {
        return false;
    }
    for (Index i = 0; i < qp.n(); ++i) {
        if (qs.x(i) < qp.lower(i) - bound_tol || qs.x(i) > qp.upper(i) + bound_tol) {
            return false;
        }
    }
    return true;
}

// Each rung is offered once until `retry_rungs_used` is reset (choose_retry_rung).
RetryRung SqpSolverImpl::next_rung(SolveState &st, MajorState &mj) {
    const QpSolution &q = mj.qs;
    detail::RetryRungInputs in;
    in.used = st.subproblem.retry_rungs_used;
    in.window_active =
        std::any_of(q.tr_active.begin(), q.tr_active.end(), [](bool b) { return b; });
    // If the step only stands in for one that the engine did not give, its length is not known: a
    // smaller region is then tried.
    in.step_inf = q.x_stands_in                       ? std::numeric_limits<double>::infinity()
                  : q.x.size() > 0 && q.x.allFinite() ? q.x.lpNorm<Eigen::Infinity>()
                                                      : 0.0;
    in.shrunk_radius = shrunk_radius(st.iterate.delta);
    in.warm_nonempty = st.subproblem.last_solve_warm_nonempty;
    // kAlgebra and kRegularization change the active-set engine and are nothing new to the kernel
    // engine.
    in.walk_owned = mj.walk_owns_this_qp && !kernel_alone();
    in.dependent_or_zero_motion = q.counters.diagnostics.dep_blocker_terminations > 0 ||
                                  q.counters.diagnostics.zero_motion_cap_hits > 0;
    in.primal_regularization = opts_.qp.primal_regularization;
    return detail::choose_retry_rung(in);
}

detail::RetryRung choose_retry_rung(const RetryRungInputs &in) {
    const auto unused = [&](RetryRung r) { return (in.used & static_cast<std::uint8_t>(r)) == 0; };
    // A smaller region only if it cuts off the failed solve: the region limited it, or its step is
    // longer than the new radius. Otherwise the same failure is to be expected.
    if (unused(RetryRung::kShrink) && (in.window_active || in.step_inf > in.shrunk_radius)) {
        return RetryRung::kShrink;
    }
    // A cold start only if the failed solve had another one.
    if (unused(RetryRung::kCold) && in.warm_nonempty) {
        return RetryRung::kCold;
    }
    // These two change the active-set engine.
    if (!in.walk_owned) {
        return RetryRung::kNone;
    }
    if (unused(RetryRung::kAlgebra)) {
        return RetryRung::kAlgebra;
    }
    if (unused(RetryRung::kRegularization) && in.dependent_or_zero_motion &&
        retry_regularization(in.primal_regularization) != in.primal_regularization) {
        return RetryRung::kRegularization;
    }
    return RetryRung::kNone;
}

SqpSolverImpl::AfterFailure SqpSolverImpl::retry_failed_subproblem(SolveState &st, MajorState &mj,
                                                                   const AssemblyEvalSeam &seam,
                                                                   Index iter,
                                                                   const char *failure_s,
                                                                   const QpAnswerRoute &route) {
    // The step of the failed solve is not judged here, as nothing vouches for it, so `row.verdict`
    // keeps its initial kReject. What can change the answer without a move of the iterate is
    // another way to solve the subproblem (RetryRung).
    //
    // The default of `max_consecutive_qp_failures` was measured: docs/notes/2026-09-m7-ledger.md,
    // entry "W2 M1".
    if (st.subproblem.qp_failures_in_a_row < opts_.advanced.max_consecutive_qp_failures &&
        qp_failure_is_retryable(st.subproblem.qp, mj.qs, opts_.common.feasibility_tol)) {
        // An attempt with the same outcome as the last one (RetryFingerprint) does not count
        // towards the limit. One that ended in an exception has no outcome to compare.
        RetryFingerprint fp = RetryFingerprint::of(mj.qs);
        const bool replay =
            st.subproblem.retry_fp_valid && !mj.qs.x_stands_in && fp == st.subproblem.retry_fp;
        st.subproblem.retry_fp = std::move(fp);
        st.subproblem.retry_fp_valid = !mj.qs.x_stands_in;
        if (replay) {
            ++st.record.out.counters.diagnostics.qp_retry_replays;
        }
        if (!route.failure_step_rejected && !replay) {
            ++st.subproblem.qp_failures_in_a_row;
        }
        // The longest run counts the failures that the limit above admits, not the one it refuses.
        ++st.record.out.counters.qp_failures_routed;
        st.record.out.counters.diagnostics.qp_failures_in_a_row_peak =
            std::max(st.record.out.counters.diagnostics.qp_failures_in_a_row_peak,
                     st.subproblem.qp_failures_in_a_row);
        emit_qp_failure(st, iter, failure_s, false);
        count_rejected_step(st, detail::RejectCause::kNone);
        const RetryRung rung = next_rung(st, mj);
        // No way is left, or the smaller radius would be below `trust_region_min`.
        if (rung == RetryRung::kNone ||
            (rung == RetryRung::kShrink && shrink_hits_floor(st.iterate.delta))) {
            // At a feasible point whose subproblem promised no fall above rounding, a restoration
            // would only set the radius anew, and it could collapse again: the solve ends. The fall
            // is that of the step projected onto the bounds, as in offer_failure_step
            // (sqp_major.cpp). It stays NaN, which refuses this end, for a step that stands in for
            // one the engine did not give, and for the point at which the kernel engine gave up,
            // since that does not bound what the model promises.
            const bool usable_x = mj.qs.x.size() == st.subproblem.qp.n() && mj.qs.x.allFinite() &&
                                  !mj.qs.x_stands_in && !mj.kernel_failed;
            double pred = std::numeric_limits<double>::quiet_NaN();
            if (usable_x) {
                Vec p_floor = mj.qs.x;
                Vec x_floor;
                (void)detail::project_step_onto_box(st.iterate.x, seam.lower(), seam.upper(),
                                                    p_floor, x_floor);
                pred = st.subproblem.quasi_newton.bridge
                           ? st.subproblem.quasi_newton.bridge->predicted_decrease(st.subproblem.qp,
                                                                                   p_floor)
                           : predicted_decrease(st.subproblem.qp, p_floor);
            }
            if (trust_region_floor_exit(mj, st.iterate.ev.f, pred)) {
                ++st.record.out.counters.diagnostics.trust_region_floor_exits;
                st.limits.exit_reason = StopReason::kTrustRegionFloor;
                return AfterFailure::kEnd;
            }
            // At a feasible point there is nothing to restore
            // (`subproblem_failure_at_feasible_point`): the solve ends with this failure.
            if (subproblem_failure_at_feasible_point(mj)) {
                emit_qp_failure(st, iter, failure_s, true);
                return AfterFailure::kEnd;
            }
            if (st.subproblem.quasi_newton.model) {
                qn_reset(st.subproblem.quasi_newton, detail::ResetReason::kRadiusFloor,
                         st.record.out.counters);
            }
            return AfterFailure::kRestore;
        }
        push_history(st, mj, mj.row);
        take_rung(st, mj, seam, iter, rung);
        return AfterFailure::kRetry;
    }
    emit_qp_failure(st, iter, failure_s, true);
    // x was not moved since `mj.qs` was solved, so the export can take its active set.
    return AfterFailure::kEnd;
}

void SqpSolverImpl::emit_qp_failure(SolveState &st, Index iter, const char *failure_s,
                                    bool ends_solve) {
    if (failure_s == nullptr) {
        return;
    }
    emit_message([&] {
        MessageTraceEvent m = make_sqp_message(MessageKind::kSubproblemFailure, iter);
        m.s = failure_s;
        m.k = st.subproblem.qp_failures_in_a_row;
        m.severity = ends_solve ? MessageSeverity::kWarning : MessageSeverity::kNotice;
        return m;
    });
}

bool SqpSolverImpl::subproblem_failure_at_feasible_point(const MajorState &mj) const {
    return !is_restoration_sub_driver_ &&
           detail::subproblem_failure_at_feasible_point_applies(
               mj.qs.status, mj.feasibility_gates().within(opts_.common.feasibility_tol));
}

bool subproblem_failure_at_feasible_point_applies(QpStatus qp_status, bool feasible) {
    return (qp_status == QpStatus::kNumericalError || qp_status == QpStatus::kIterationLimit) &&
           feasible;
}

void SqpSolverImpl::take_rung(SolveState &st, MajorState &mj, const AssemblyEvalSeam &seam,
                              Index iter, RetryRung rung) {
    remember_unjudged_subproblem(st, mj);
    st.subproblem.retry_rungs_used |= static_cast<std::uint8_t>(rung);
    switch (rung) {
    case RetryRung::kShrink:
        ++st.record.out.counters.diagnostics.qp_retry_rung_shrink;
        st.iterate.delta = shrunk_radius(st.iterate.delta);
        break;
    case RetryRung::kCold:
        ++st.record.out.counters.diagnostics.qp_retry_rung_cold;
        break;
    case RetryRung::kAlgebra:
        ++st.record.out.counters.diagnostics.qp_retry_rung_algebra;
        st.subproblem.pending_rung = rung;
        break;
    case RetryRung::kRegularization:
        ++st.record.out.counters.diagnostics.qp_retry_rung_regularization;
        st.subproblem.pending_rung = rung;
        break;
    case RetryRung::kNone:
        break;
    }
    // If the kernel engine left an optimal point on its way to the failure, that is the better
    // start (take_left_end). It is taken with a smaller region only, so the cold start then shrinks
    // the region too.
    const bool shrinks = rung == RetryRung::kShrink;
    if ((shrinks || !shrink_hits_floor(st.iterate.delta)) && take_left_end(st, mj)) {
        if (!shrinks) {
            st.iterate.delta = shrunk_radius(st.iterate.delta);
        }
    } else if (rung == RetryRung::kCold) {
        st.subproblem.have_seed = false;
    } else {
        st.subproblem.seed = std::move(mj.qs);
        st.subproblem.seed.x.setZero(); // x is the centre of the trust region: the step 0
        st.subproblem.have_seed = true;
    }
    if (recompute_after_qp_failure(st.subproblem.eqb, st.record.out.equality_basis, st.iterate.ev,
                                   seam.lower(), seam.upper(), iter)) {
        st.subproblem.subproblem_is_stale = true; // the retry rebuilds over the new split
        drop_row_coordinate_carries(st);
    }
}

SqpSolverImpl::AfterFailure
SqpSolverImpl::retry_or_end_after_elastic_ladder(SolveState &st, MajorState &mj,
                                                 const AssemblyEvalSeam &seam, Index iter) {
    // Where a restoration would be refused or has nothing to restore, a way left to solve the
    // subproblem is tried first: in the solver of a restoration phase, which gets no restoration of
    // its own, at a feasible point (`subproblem_failure_at_feasible_point`), and where no further
    // restoration is allowed. Not in the run of a phase that is to end at its first failed
    // subproblem. See docs/notes/2026-12-restoration-invariant.md, section 4.
    const bool ladder_exit_is_terminal =
        is_restoration_sub_driver_ || !allow_restoration_ ||
        (subproblem_failure_at_feasible_point(mj) && !mj.fallback_report) ||
        !detail::restoration_entry_admissible(
            st.restoration.entries, opts_.advanced.max_restoration_entries,
            st.record.out.counters.steps_accepted, st.restoration.accepted_at_resume);
    if (ladder_exit_is_terminal && !phase_.stop_on_qp_failure && mj.walk_owns_this_qp &&
        st.subproblem.qp_failures_in_a_row < opts_.advanced.max_consecutive_qp_failures &&
        mj.qs.x.size() == st.subproblem.qp.n() && mj.qs.x.allFinite()) {
        const RetryRung rung = next_rung(st, mj);
        if (rung != RetryRung::kNone &&
            !(rung == RetryRung::kShrink && shrink_hits_floor(st.iterate.delta))) {
            ++st.subproblem.qp_failures_in_a_row;
            ++st.record.out.counters.qp_failures_routed;
            st.record.out.counters.diagnostics.qp_failures_in_a_row_peak =
                std::max(st.record.out.counters.diagnostics.qp_failures_in_a_row_peak,
                         st.subproblem.qp_failures_in_a_row);
            // Reported as a notice, since the solve goes on.
            emit_qp_failure(st, iter, count_qp_failure(st.record, mj), false);
            count_rejected_step(st, detail::RejectCause::kNone);
            mj.row.verdict = StepVerdict::kReject;
            push_history(st, mj, mj.row);
            take_rung(st, mj, seam, iter, rung);
            return AfterFailure::kRetry;
        }
    }
    // No restoration where the solver failed at a point that the convergence test calls feasible:
    // it would have nothing to restore and could hand the same QP back. Nor is the linearization
    // proved infeasible there. (IPOPT refuses a restoration at an almost feasible point; Uno enters
    // it only on an infeasible subproblem.) Not after a fallback from the interior-point engine.
    if (subproblem_failure_at_feasible_point(mj) && !mj.fallback_report) {
        mj.row.verdict = StepVerdict::kReject;
        emit_qp_failure(st, iter, count_qp_failure(st.record, mj), true);
        return AfterFailure::kEnd;
    }
    return AfterFailure::kRestore;
}

} // namespace hven::detail

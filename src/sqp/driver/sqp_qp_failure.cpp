// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// sqp_qp_failure.cpp -- what follows a subproblem without a usable answer: whether it goes to the
// elastic ladder or is solved again, which retry comes next, and whether the solve ends or asks for
// a restoration when no retry is left. Also the message that reports the failure.
// Not here: the order in which step, ladder and retry are tried (`route_failed_qp_answer` in
// sqp_major.cpp), the elastic ladder (sqp_elastic_ladder.cpp).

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
    // THE STAGNATION ITERATE, PROJECTED ONTO ITS BOX. A walk the stagnation
    // reading ended can stop mid-step off its box, and qp_failure_is_retryable would then end
    // the solve on its first failure (YORKNET). Such an iterate is projected onto the
    // subproblem's box, trust-region window included, before any consumer reads it Only this
    // termination kind and only a finite iterate: elsewhere an off-box iterate is evidence of a
    // broken solve, which is what the retryable test exists to refuse.
    if (mj.walk_owns_this_qp && mj.qs.counters.diagnostics.stagnation_stops > 0 &&
        (mj.qs.status == QpStatus::kNumericalError || mj.qs.status == QpStatus::kIterationLimit) &&
        mj.qs.x.size() == st.subproblem.qp.n() && mj.qs.x.allFinite()) {
        if (project_onto_subproblem_box(st.subproblem.qp,
                                        std::min(st.iterate.delta, opts_.qp.trust_region_radius),
                                        mj.qs.x)) {
            ++st.record.out.counters.diagnostics.qp_failure_box_projections;
        }
    }

    // Whether a rung of the retry ladder is still to be taken for this failure.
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
    case QpStatus::kInexact: // resolved before any consumer reads it; a failure if not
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

// THE RETRY LADDER'S NEXT RUNG, read and not taken: each rung is used at most once until a
// subproblem is answered, and is skipped when it would not change the QP or its start.
RetryRung SqpSolverImpl::next_rung(SolveState &st, MajorState &mj) {
    const QpSolution &q = mj.qs;
    detail::RetryRungInputs in;
    in.used = st.subproblem.retry_rungs_used;
    in.window_active =
        std::any_of(q.tr_active.begin(), q.tr_active.end(), [](bool b) { return b; });
    // The length of a step that stands in for one the engine did not give is not known: a
    // smaller region is tried.
    in.step_inf = q.x_stands_in                       ? std::numeric_limits<double>::infinity()
                  : q.x.size() > 0 && q.x.allFinite() ? q.x.lpNorm<Eigen::Infinity>()
                                                      : 0.0;
    in.shrunk_radius = shrunk_radius(st.iterate.delta);
    in.warm_nonempty = st.subproblem.last_solve_warm_nonempty;
    // R3 and R4 change the walk: they are no other question to the kernel.
    in.walk_owned = mj.walk_owns_this_qp && !kernel_alone();
    in.dependent_or_zero_motion = q.counters.diagnostics.dep_blocker_terminations > 0 ||
                                  q.counters.diagnostics.zero_motion_cap_hits > 0;
    in.primal_regularization = opts_.qp.primal_regularization;
    return detail::choose_retry_rung(in);
}

detail::RetryRung choose_retry_rung(const RetryRungInputs &in) {
    const auto unused = [&](RetryRung r) { return (in.used & static_cast<std::uint8_t>(r)) == 0; };
    // R1 only when the shrink CUTS the failed walk: its window was active, or its reach exceeds
    // the shrunk radius. Otherwise the retry would replay the failure.
    if (unused(RetryRung::kShrink) && (in.window_active || in.step_inf > in.shrunk_radius)) {
        return RetryRung::kShrink;
    }
    // R2 only after a start with a side, or one made for a warm start: else the cold start IS it.
    if (unused(RetryRung::kCold) && in.warm_nonempty) {
        return RetryRung::kCold;
    }
    // R3 and R4 change the walk's engine or override, so only a walk failure takes them.
    if (!in.walk_owned) {
        return RetryRung::kNone;
    }
    if (unused(RetryRung::kAlgebra)) {
        return RetryRung::kAlgebra;
    }
    // R4 only after a dependent-blocker or zero-motion termination, and only when the raised
    // value differs from the configured one.
    if (unused(RetryRung::kRegularization) && in.dependent_or_zero_motion &&
        retry_regularization(in.primal_regularization) != in.primal_regularization) {
        return RetryRung::kRegularization;
    }
    return RetryRung::kNone;
}

// A failed subproblem with no step to judge: the next rung of the retry ladder, and where none is
// left whether the solve ends or asks for a restoration.
SqpSolverImpl::AfterFailure SqpSolverImpl::retry_failed_subproblem(SolveState &st, MajorState &mj,
                                                                   const AssemblyEvalSeam &seam,
                                                                   Index iter,
                                                                   const char *failure_s,
                                                                   const QpAnswerRoute &route) {
    // SUBPROBLEM FAILURE ROUTING (see this header's note). A
    // failure that still handed back a usable iterate is a
    // property of THIS SUBPROBLEM AT THIS RADIUS, and the loop
    // already owns the instrument that changes it without moving
    // the iterate. Note what is NOT done: the returned step is
    // never taken and never judged -- the strategy is not
    // consulted at all, because there is no certified step to
    // judge -- so `row.verdict` keeps its kReject default, which
    // is the accurate description of what happened to this trial.
    //
    // THE BUDGET. `qp_failures_in_a_row <
    // opts_.max_consecutive_qp_failures` is the gate `== 0` used to be, and at a
    // budget of 1 it is that expression exactly: the first failure at an
    // iterate is routed, the second ends the solve. The SHIPPED budget is 3,
    // measured on the CUTEst TRAIN 23
    // (docs/notes/data/2026-09-m7-w2-m1-qp-cap/). A higher budget buys more
    // shrink-and-retry passes at ONE iterate and nothing else --
    // the radius floor below still converts a shrink that would cross
    // `trust_region_min` into a restoration request, at every budget.
    if (st.subproblem.qp_failures_in_a_row < opts_.advanced.max_consecutive_qp_failures &&
        qp_failure_is_retryable(st.subproblem.qp, mj.qs, opts_.common.feasibility_tol)) {
        // THE REPLAY GUARD: an attempt whose outcome equals the one before
        // it at this iterate is the same failure. Counted, not charged; the ladder moves on.
        // An attempt that ended in an exception has no outcome to compare.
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
        // The two halves: the routed failures summed, and the longest
        // run of them this solve reached. The peak is folded with max like
        // active_set_delta_peak, and counts ADMITTED failures only -- the
        // one the gate refuses is the exit, not a run.
        ++st.record.out.counters.qp_failures_routed;
        st.record.out.counters.diagnostics.qp_failures_in_a_row_peak =
            std::max(st.record.out.counters.diagnostics.qp_failures_in_a_row_peak,
                     st.subproblem.qp_failures_in_a_row);
        emit_qp_failure(st, iter, failure_s, false);
        count_rejected_step(st, detail::RejectCause::kNone);
        // THE RUNG, or none left at this iterate.
        const RetryRung rung = next_rung(st, mj);
        // THE RADIUS FLOOR applies to a ROUTED failure
        // exactly as to a judged rejection: both are "the radius
        // was shrunk here and the iterate did not move", and the
        // floor is a statement about the radius, not about which
        // mechanism last lowered it. A failure with no rung left is
        // decided by the same rule: nothing below it
        // changes this QP.
        if (rung == RetryRung::kNone ||
            (rung == RetryRung::kShrink && shrink_hits_floor(st.iterate.delta))) {
            // THE TRUST-REGION FLOOR EXIT: at a feasible point
            // whose failed QP promised nothing above the rounding floor, restoration
            // is a no-op that resets the radius only to collapse it again.
            // Priced on the step projected onto the box around x (THE TRIAL'S BOX), as
            // offer_failure_step (sqp_major.cpp) prices it.
            // A step that stands in for one the engine did not give predicts nothing: `pred`
            // stays NaN, which refuses the exit. Nor does the point at which the kernel gave up
            // bound what the model promises.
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
            // NO RESTORATION FOR A SOLVER FAILURE AT A FEASIBLE POINT (the
            // retry_or_end_after_elastic_ladder states the rule): the retry ladder is spent, and
            // the exit is this failed subproblem's own.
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
        // THE SHRINK AND THE SEED ARE THIS MAJOR'S OWN WORK and are done
        // BEFORE the outcome leaves: the caller only advances the loop.
        return AfterFailure::kRetry;
    }
    emit_qp_failure(st, iter, failure_s, true);
    // No restoration was consulted on this path -- x is still
    // the pre-trial iterate `mj.qs` was solved at, so its own
    // activity (bound_state/ineq_active) is exactly the region
    // around the point being returned. The caller finalizes this exit
    // from `mj.qs.status` and from that activity.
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

// THE RUNG, TAKEN: the change it makes to the next solve and the seed it
// leaves. Shared by the routing gate and, inside a restoration sub-solve, by an exhausted
// elastic ladder.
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
    // Seeded from the FAILED solve's ACTIVE SET (but R2, which is the cold start). On
    // kNumericalError the engine clears the multipliers
    // (walk_engine.h's exit semantics), so the seed carries
    // activity only -- which is all warm seeding uses, and
    // which on this path is the point: the engine's own
    // start-of-solve inertia repair sees a working set the
    // failed solve had to walk to, and can act on it at
    // iter == 0 where it could not mid-solve.
    //
    // A point the kernel left on its way to the failure is the better start, also than none. It
    // is taken with a smaller region only (take_left_end), so R2 then shrinks it too.
    const bool shrinks = rung == RetryRung::kShrink;
    if ((shrinks || !shrink_hits_floor(st.iterate.delta)) && take_left_end(st, mj)) {
        if (!shrinks) {
            st.iterate.delta = shrunk_radius(st.iterate.delta);
        }
    } else if (rung == RetryRung::kCold) {
        st.subproblem.have_seed = false;
    } else {
        st.subproblem.seed = std::move(mj.qs);
        st.subproblem.seed.x.setZero(); // never re-center the radius; see WARM SEEDING
        st.subproblem.have_seed = true;
    }
    if (recompute_after_qp_failure(st.subproblem.eqb, st.record.out.equality_basis, st.iterate.ev,
                                   seam.lower(), seam.upper(), iter)) {
        st.subproblem.subproblem_is_stale = true; // the retry rebuilds over the new split
        drop_row_coordinate_carries(st);
    }
}

// The same decision where the elastic ladder gave no answer either.
SqpSolverImpl::AfterFailure
SqpSolverImpl::retry_or_end_after_elastic_ladder(SolveState &st, MajorState &mj,
                                                 const AssemblyEvalSeam &seam, Index iter) {
    // AN EXHAUSTED LADDER INSIDE THE PHASE IS A ROUTED FAILURE FIRST:
    // its nested restoration request is always refused, so a rung left at this
    // iterate is tried before it. The curvature switch still reads the refusal.
    //
    // THE SAME IN THE MAIN DRIVER WHEN NOTHING ELSE IS LEFT (qp-degen D3): the two exits
    // below that end the solve at once -- the no-restoration-at-a-feasible-point rule
    // (G2), and a restoration request the entry rule refuses (no step accepted since the
    // last resume, or the entry cap spent; or restoration not allowed) -- are taken only
    // after the rungs left at this iterate. Prior art: at a QP failure at a feasible point,
    // shrink, then a terminal exit (docs/notes/2026-12-restoration-invariant.md section 4).
    // A request restoration would service keeps its place (KLV's trigger).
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
            // THE FAILED-SUBPROBLEM ACCOUNTING, as at every exit on a failed main
            // subproblem: counted by what it was, traced once, a notice (the solve goes
            // on).
            emit_qp_failure(st, iter, count_qp_failure(st.record, mj), false);
            count_rejected_step(st, detail::RejectCause::kNone);
            mj.row.verdict = StepVerdict::kReject;
            push_history(st, mj, mj.row);
            take_rung(st, mj, seam, iter, rung);
            return AfterFailure::kRetry;
        }
    }
    // NO RESTORATION FOR A SOLVER FAILURE AT A FEASIBLE POINT. The main QP
    // failed (a solver failure, not a verified-infeasible linearization) at a point the
    // convergence test already calls feasible, and the elastic tier could not finish it
    // either: restoration has nothing to restore there -- it resumes at once, resets the
    // radius and hands the same QP back, up to `max_restoration_entries` times. Ends as
    // the subproblem failure it is (IPOPT refuses restoration at an almost-feasible point;
    // Uno enters it only on an infeasible subproblem).
    if (subproblem_failure_at_feasible_point(mj) && !mj.fallback_report) {
        mj.row.verdict = StepVerdict::kReject;
        emit_qp_failure(st, iter, count_qp_failure(st.record, mj), true);
        return AfterFailure::kEnd;
    }
    return AfterFailure::kRestore;
}

} // namespace hven::detail

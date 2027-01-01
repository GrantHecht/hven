// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// sqp_qp_engines.cpp -- solves a QP on the semismooth-Newton or the interior-point engine: the
// options, the start, reading the answer, adding up its counters. Also side problems on the kernel
// engine, and the second try of the active-set engine after an iteration limit.
// Not here: the choice of the engine (`dispatch_subproblem` in sqp_major.cpp), what follows an
// answer that cannot be used (sqp_qp_failure.cpp). The elastic ladder is solved on these engines
// and the interior-point way falls back on the ladder, so this file and sqp_elastic_ladder.cpp call
// each other.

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
    st.record.last_dual_mu = mj.row.mu; // this trial's EFFECTIVE dual_mu; see the declaration note
    // ... and under kIpqp it is CORRECTED after the dispatch, once the kernel that solved
    // this row is known. `last_dual_mu` is deliberately NOT corrected -- it names the WALK
    // configuration the exported warm start was produced under, the hot-state reuse key.

    // The hot handle is offered ONLY on this solve's very FIRST
    // subproblem (iter == 0) -- every later major on this same
    // engine_ already benefits from its OWN instance-level border_
    // persistence (walk_engine.h's HOT-START REUSE note), so
    // re-offering `warm.hot` there would be a no-op at best. Whether
    // the engine actually reuses anything is entirely its own call
    // (conditions (a)-(e)); this driver never inspects the handle's
    // contents, only whether it is present.
    const bool offer_hot = iter == 0 && st.resolved_level == StartLevel::kHot;
    // THE CRASH BASIS, CONSUMED. One-shot, at the FIRST subproblem
    // this solve builds and nowhere else: from the second subproblem
    // on, `have_seed` is true and the seed is the previous QP's own
    // answer, which is strictly better information than any estimate
    // read off the geometry. `crash_pending` is cleared whether or not
    // the seed found anything, so a solve whose first subproblem is
    // retried at a shrunken radius does not re-derive it.
    bool use_crash = false;
    if (st.subproblem.crash_pending && !mj.is_end_check) {
        st.subproblem.crash_pending = false;
        // ACCUMULATED, not assigned: a restoration sub-solve's own
        // seed counts fold into these same two fields (see fold_phase, sqp_restoration.cpp), so
        // writing them would make this site's
        // ordering relative to that fold load-bearing. It is not,
        // today -- every enter_restoration() call site sits after this
        // solve -- and this keeps it from becoming so.
        Index seeded_rows = 0;
        Index seeded_bounds = 0;
        use_crash = !st.subproblem.have_seed &&
                    crash_basis_seed(st.subproblem.qp, opts_.common.feasibility_tol,
                                     st.subproblem.crash_seed, seeded_rows, seeded_bounds);
        st.record.out.counters.diagnostics.crash_seeded_rows += seeded_rows;
        st.record.out.counters.diagnostics.crash_seeded_bounds += seeded_bounds;
    }

    // THE QP KERNEL DISPATCH -- THE SECTION 2.3 ROUTING CHAIN, whose contract is
    // docs/notes/2026-08-m6-w1-ipqp-spec.md section 2.3 as amended. A `switch` with NO
    // `default:` label, so `-Wswitch` still sees a missing arm.
    //
    // THE WALK IS THE LAST BRANCH, NEVER THE ORDINARY SUCCESSOR, and
    // `mj.walk_owns_this_qp` is what says so. Its initializer, on `MajorState`, is
    // SAFE rather than convenient: an unhandled mode falls to the walk, not to a
    // default kOptimal `qs`.
    // A value outside the enumerators is refused by validate() at construction and
    // at set_options, and qp_mode cannot change during a solve.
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
    // `SqpMajorRow::mu` REPORTS WHAT THE KERNEL THAT SOLVED THIS ROW USED. Under kIpqp the
    // schedule stays on for the walk subproblems and off for the tier's own, so the value
    // is a per-row fact; corrected here because the dispatch is where it becomes known.
    if (mj.ipqp_chain_owns_the_step) {
        mj.row.mu = opts_.qp.dual_regularization;
    }
    st.subproblem.last_solve_warm_nonempty = false;
    if (mj.is_end_check) {
        mj.row.mu = 0.0; // the kernel has answered above
    } else if (mj.walk_owns_this_qp) {
        solve_with_walk(st, mj, warm, overrides, offer_hot, use_crash);
    }
    // A pending R3/R4 rung is one re-solve's change, consumed by this dispatch.
    st.subproblem.pending_rung = RetryRung::kNone;
    if (offer_hot) {
        // start_level_used RECORDS WHAT WAS OBSERVED, not merely what was
        // offered (see the WARM-START INGEST note in sqp_start.cpp). This reads
        // qs.counters.k0_reused -- walk_engine.h's OWN report of whether its
        // reuse gate (conditions (a)-(e)) actually judged the cache
        // trustworthy -- rather than inferring reuse from
        // `qp_factorizations == 0`, which can be zero for reasons that
        // have nothing to do with hot-start reuse at all (an empty reduced
        // system with nothing to factorize, or a crossed-bounds box
        // reported kInfeasible before the loop ever runs). Any OTHER
        // outcome -- a values-hash mismatch, a different effective
        // (primal_delta, dual_mu) pair, a seed working set the engine's
        // own border stack did not already match, or a stale generation --
        // silently degrades to kWarm here, never throws and never
        // mis-reports.
        //
        // A subproblem the SSN tier certified was never offered the
        // hot handle at all (SsnEngine has no hot-state seam), and
        // ssn_result_to_qp_solution leaves `k0_reused` at its default
        // false -- so such a solve degrades to kWarm right here, which
        // is precisely what was OBSERVED: no cached factorization was
        // reused, because none was consulted.
        st.record.out.counters.start_level_used =
            mj.qs.counters.diagnostics.k0_reused ? StartLevel::kHot : StartLevel::kWarm;
    }
}

void SqpSolverImpl::solve_with_walk(SolveState &st, MajorState &mj,
                                    const detail::SqpWarmState &warm,
                                    const QpSolveOverrides &overrides, bool offer_hot,
                                    bool use_crash) {
    // The names this successor knows the state by. ALIASES, not copies.
    QpProblem &qp = st.subproblem.qp;
    QpSolution &seed = st.subproblem.seed;
    bool &have_seed = st.subproblem.have_seed;
    QpSolution &crash_seed = st.subproblem.crash_seed;
    QpSolution &qs = mj.qs;
    mj.row_qp_mode = QpTraceMode::kWalk;
    detail::QnLiftBridge *const qn =
        st.subproblem.quasi_newton.bridge ? &*st.subproblem.quasi_newton.bridge : nullptr;
    // R2's condition: did this solve start from a non-empty working set?
    const QpSolution *start = (offer_hot || have_seed) ? &seed : use_crash ? &crash_seed : nullptr;
    st.subproblem.last_solve_warm_nonempty =
        start != nullptr && (std::any_of(start->bound_state.begin(), start->bound_state.end(),
                                         [](BoundState b) { return b != BoundState::kFree; }) ||
                             std::any_of(start->ineq_active.begin(), start->ineq_active.end(),
                                         [](bool b) { return b; }));
    // A phase on the kernel always has a start (use_active_set_kernel): without a seed the activity
    // of the iterate, within the tolerance of the subproblem's rows, so that a held side hardly
    // moves the start off them. There the cold rung after it would be the same solve again. So has
    // the first subproblem from a warm start that names no activity: also where none is found, the
    // equality rows are held from the start, which the kernel would else add one at a time.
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
    // A hot handle is not used, and the retry rungs of the walk are never taken (next_rung).
    if (kernel_alone()) {
        solve_with_kernel(st, mj, start);
        return;
    }
    // R3: a retry that takes the algebra rung runs on the other algebra.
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
    // THE ANSWER GUARD AT THE SOURCE (qp_inexact_acceptance.h): before the inexact rule, the trace
    // line and every consumer below read it.
    (void)admit_qp_answer(eng, qp, qs);
    // An inexact answer is decided HERE, before any consumer reads the status
    // (qp_inexact_acceptance.h): accepted, it is the major's ordinary step; refused, it is the
    // failed subproblem it was before the contract.
    detail::resolve_qp_inexact(qs, inexact_bounds(), detail::QpInexactSite::kMain,
                               st.record.out.counters);
    // THE WALK'S OWN LINE, at the invocation and not at the `kWalk`
    // dispatch arm: this is where the kernel has actually run, so the
    // status and the minor count are the ones it produced.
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
        // kAtLower wins a variable that satisfies both tests -- see
        // SqpOptions::crash_basis for why that choice is arbitrary and
        // recorded rather than derived.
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
                 // as the walk resolves it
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
        // zero step stands in, as for a walk that threw.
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
    mj.row.mu = 0.0; // the kernel regularizes nothing; st.record.last_dual_mu stays the walk's
    // The state kept in the walk's engine is of an earlier subproblem.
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

// A face refinement's outcome as it enters the driver: THE ANSWER GUARD AT THE SOURCE
// (qp_inexact_acceptance.h), after the seam's injector.
static QpStatus admitted_face(const QpProblem &qp, QpStatus outcome, QpSolution &out) {
    if (outcome == QpStatus::kOptimal || outcome == QpStatus::kInexact) { // out.status == outcome
        HVEN_SQP_SEAM_SOURCE(out);
    }
    return admit_face_answer(qp, outcome, out);
}

// ---------------------------------------------------------------------------
// THE kSsn DISPATCH ARM, lifted OUT of `solve_impl_body`
// whole. Every read and write crosses as a `SolveState` or `MajorState` member;
// this arm needs nothing else, which is why it takes no further parameter.
//
// IT EMITS BEFORE IT RETURNS. The arm's one `qp.mode` line reports the ARM's
// outcome and is written at the end of the body, exactly where it was, so the
// arm-emit -> successor-emit order is preserved by construction rather than by
// the caller's discipline (ownership doc section 7).
//
// THE DEFERRED FACE REFINEMENT (Gould's lemma, R5) has ONE producer and TWO
// MUTUALLY EXCLUSIVE consumers, and all three are inside this function: the
// hoisted `refine_on_face` below, the usable-result move, and the
// withdrawal/hand-off charge. They sit on opposite sides of the usability gate,
// so there is exactly one consumption per execution -- the property this cut may
// not break, and the property extracting the arm WHOLE is what preserves.
// ---------------------------------------------------------------------------
void SqpSolverImpl::route_through_ssn_tier(SolveState &st, MajorState &mj) {
    // The names this arm knows the state by. ALIASES, not copies.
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
    // THE PROXIMAL CARRY, spent HERE and only here -- first
    // subproblem of the solve, once. `ssn_prox_ingested` is
    // consumed (set to 0) whether or not the ladder used it, so a
    // first subproblem retried at a shrunken radius does not
    // re-apply it. Same one-shot discipline as the crash basis, and for the same reason.
    const SsnOptions sopts = ssn_options(ssn_prox_ingested);
    ssn_prox_ingested = 0.0;
    QpSolveOverrides ssn_overrides;
    ssn_overrides.trust_region_radius = delta;
    // primal_delta/dual_mu are LEFT AT THEIR SENTINELS, which
    // ssn_engine.h resolves to the engine's own opts_ pair -- i.e.
    // to exactly `opts_.qp`, the same pair the walk is constructed
    // with. The adaptive schedule is already off for this solve
    // (see `adaptive_mu_active` above), so `overrides.dual_mu` is
    // its sentinel too and the two kernels would agree even if this
    // line forwarded it.
    SsnResult sres;
    detail::QnLiftBridge *const qn =
        st.subproblem.quasi_newton.bridge ? &*st.subproblem.quasi_newton.bridge : nullptr;
    const SsnStart ssn_start = ssn_start_from_qp_seed(have_seed ? &seed : nullptr, qp);
    // THIS ARM'S `qp.mode` line is written at the END of the arm, not
    // here: it reports the ARM's outcome, which the branches below decide.
    HVEN_SQP_SEAM_ROUTE(kSsn);
    detail::inner_ssn(
        detail::InnerPlace::kSemismooth, &inner_failures_, ssn_engine(), qn, sres, [&] {
            qn != nullptr ? qn->solve(ssn_engine(), qp, ssn_start, sopts, ssn_overrides, &sres)
                          : ssn_engine().solve(qp, ssn_start, sopts, ssn_overrides, &sres);
        });
    HVEN_SQP_SEAM_SOURCE(sres);
    // THE ANSWER GUARD AT THE SOURCE (qp_inexact_acceptance.h): before the usability gate, the
    // proximal centre, the refinement and the counters read it. A broken exit is an escape.
    (void)admit_ssn_answer(ssn_engine(), qp.n(), qp.me(), qp.mi(), sres);
    // GOULD'S LEMMA (R5).
    //
    // INERT AND STRUCTURALLY SO at the shipped default:
    // `SqpOptions::ssn_certify_from_face` is false, so
    // `sopts.defer_certification` is false, so no SsnResult can
    // ever carry `certification_deferred` and this whole block is
    // one predictable false branch on a path that has already paid
    // a sparse factorization.
    //
    // WITH THE LEVER ON the tier-3 face solve is hoisted to HERE --
    // ahead of the usability gate's own consumers -- because it is
    // now the thing that decides whether the certificate stands:
    //   * accepted -> the face KKT's inertia gate inside
    //     refine_on_face IS the second-order evidence, and the
    //     deferred verification is never paid;
    //   * refused -> the deferred verification is paid, on the
    //     matrix ssn_engine.h left in place, at the shipped cost
    //     and for the shipped verdict. It may WITHDRAW the
    //     certificate (kIndefinite / kSingular), which rewrites
    //     `sres` into an escape that the gate below then routes to
    //     the walk exactly as an in-loop escape is routed;
    //   * the exit was not usable anyway (the trust-region gate) ->
    //     nothing is being certified, so the pending evidence is
    //     discarded unread and the subproblem hands off. This is
    //     the one path on which the lever saves a factorization
    //     WITHOUT a refinement behind it; it is structurally
    //     unreachable on the certifying path (see this header's
    //     kSsnTrViolationFactor note) and therefore contributes
    //     nothing on the shipped corpora.
    //
    // The face solve must be hoisted rather than duplicated: a
    // second refine_on_face call would pay a second factorization
    // and destroy the very saving being measured.
    QpSolution r5_refined;
    bool r5_have = false;
    bool r5_took = false;
    if (sres.certification_deferred) {
        if (ssn_exit_is_a_usable_step(sres, sopts.fb_tol)) {
            const QpSolution r5_face = ssn_result_to_qp_solution(sres, experimental_.qp);
            // An inexact face answer is taken iff the driver's rule accepts it.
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
                // GOULD'S LEMMA, SPENT. The face EQP's own KKT
                // system was factorized inside refine_on_face and
                // passed its inertia gate -- (n_f, m_f, 0), i.e.
                // the reduced Hessian on the identified face is
                // positive definite -- which IS the second-order
                // condition a certifying exit on that face wants.
                // The pending evidence is therefore SUPERSEDED,
                // not skipped, and dropping it unread is the whole
                // of the saving.
                ssn_engine().discard_deferred_certification();
            } else {
                detail::inner_deferred_certificate(&inner_failures_, ssn_engine(), sres);
            }
        } else {
            ssn_engine().discard_deferred_certification();
        }
    }
    accumulate_ssn_counters(out.counters.diagnostics.ssn, sres.counters);
    // THE PROBE BUDGET'S SSN CHARGE (see `ssn_budget_charge`'s own
    // declaration note for the rule). Paid whether this subproblem
    // certifies or hands off -- an escape's factorizations were
    // spent either way, and they are precisely the work the budget
    // could not previously see.
    ssn_budget_charge += sres.factorizations;
    // THE EXPORT SIDE OF THE PROXIMAL CARRY: the MAX over this
    // solve's SSN subproblems. sqp_warm_state.h's `prox_sigma` note
    // says why the max rather than the last. THE LEVEL IS
    // PROVENANCE-FREE and is taken over EVERY subproblem, escaped
    // ones included -- an exhausted ladder is exactly the evidence
    // "this solve needed damping" that the carry exists to
    // transmit. THE CENTRE IS NOT, and is stamped below, AFTER the
    // usability gate; see its own note there.
    ssn_prox_sigma_out_ = std::max(ssn_prox_sigma_out_, sres.prox_sigma);
    // A STOP: run_major abandons this subproblem; no walk is started. Its
    // factorizations are charged here, as a hand-off's are, since `qs` will not carry them.
    if (detail::stop_flag_set(qp_stop_)) [[unlikely]] {
        if (r5_have) {
            charge_refused_face_refinement(out.counters, r5_refined, ssn_budget_charge);
        }
        charge_ssn_subproblem_cost(out.counters, sres);
        return;
    }
    if (ssn_exit_is_a_usable_step(sres, sopts.fb_tol)) {
        // THE CENTRE IS STAMPED ONLY FROM A USABLE EXIT, not beside
        // the sigma above: the subproblem that sets the max sigma is
        // typically an EXHAUSTED LADDER, i.e. an ESCAPED solve, whose
        // x ssn_engine.h measures at 133x-160x the trust region and
        // whose export certifies nothing. The carried centre would
        // therefore, by construction, usually be a DIVERGED POINT --
        // shipped on the SqpWarmState interface under a field documented
        // as "the point it was reached at". No live defect (the
        // centres are unread today), but this gate keeps them
        // trustworthy for when a reader does. The centre carries its
        // OWN high-water mark, so it is the largest sigma among
        // CERTIFYING subproblems; when none certified, the sigma
        // carries alone and both vectors stay empty.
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
        // --- TIER 3: THE STABLE-FACE REFINEMENT ----------------
        // See this header's THE SEMISMOOTH-NEWTON TIER note and
        // QpEngine::refine_on_face's own contract for the design;
        // only the mechanics are here. ONE exact solve on the face
        // the SSN just identified, which is what restores the
        // walk-exact SUBPROBLEM complementarity identity (an FB kernel
        // stopping at |phi| <= fb_tol cannot supply that identity on its
        // own). The identity makes the NLP complementarity the convergence
        // test now gates small at a step's end; it is no longer the
        // reason the term goes ungated.
        //
        // ITS COST -- one factorization, paid whether or not the
        // result is used -- is folded into `qs.counters` BEFORE the
        // common accumulation below, so it lands in
        // SqpCounters::factorizations with every other
        // factorization and needs no accumulation site of its own.
        // `qs.counters` (the SSN's own cost) is preserved across
        // the swap: refine_on_face reports only what ITS call paid.
        // R5: `r5_have` says the face solve already ran, above, as
        // the certificate itself -- so it is CONSUMED here rather
        // than re-run. At the shipped default r5_have is false and
        // this is the same call in the same place it has always
        // been.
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
        // Into the SSN's own bill, which stays with the answer whichever of the two is kept.
        fold_face_refinement(qs.counters, refined.counters);
        if (took) {
            // TASK-6 INSTRUMENT (re-review NF-1), and it is counted
            // HERE, before the move, because `refined` is the only
            // object that holds the ADOPTED face prices at this
            // point and it is about to be moved from. Strictly
            // negative only -- see the counter's own note in
            // sqp_solver_types.h for why no tolerance appears here.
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
        // TASK-6 INSTRUMENT. The refinement's OWN cost, charged
        // from the count that the fold into qs.counters above added,
        // so the two can never disagree: this field is the numerator
        // of the "what does tier 3 cost at corpus scale" ratio, and
        // it is read against SqpCounters::factorizations, which that
        // fold feeds through the answer.
        out.counters.diagnostics.ssn.ssn_refine_factorizations += refine_facts;
        ssn_budget_charge += refine_facts;
    } else {
        // THE HAND-OFF. Every escape, and the driver's own
        // trust-region refusal, land here identically: the SSN
        // iterates are DISCARDED (nothing below reads `sres` again)
        // and the walk re-solves this same subproblem from the same
        // seed it would have had at kWalk. One hand-off per QP --
        // there is no second SSN attempt on this subproblem, and
        // from here the walk owns it, elastic tier and all.
        walk_owns_this_qp = true;
        // THE HOISTED FACE SOLVE, CHARGED HERE WHEN THE EXIT IT
        // WAS PAID FOR IS ABANDONED. See
        // charge_refused_face_refinement's own note for the path
        // and for why the fields are these four.
        //
        // `r5_have` HERE IMPLIES `r5_took == false`, and that is a
        // structural fact rather than an observation: an ACCEPTED
        // refinement discards the deferral unread and leaves `sres`
        // untouched, and the usability gate is a pure function of
        // `sres` -- so it still reads the true it read at the
        // hoist, and control is in the certifying branch above, not
        // here. The only way to reach this line with a hoisted
        // solve behind it is refusal followed by WITHDRAWAL, which
        // is exactly the refusal this charges.
        if (r5_have) {
            charge_refused_face_refinement(out.counters, r5_refined, ssn_budget_charge);
        }
        // `ssn_escapes` at the driver scale counts SUBPROBLEMS
        // HANDED OFF (accumulate_ssn_counters' own note). The engine
        // already reported 1 for a genuine escape; this adds the one
        // case it cannot know about -- a certifying exit the
        // trust-region gate refused, where its own count was 0.
        if (sres.escape_reason == SsnEscape::kNone) {
            ++out.counters.diagnostics.ssn.ssn_escapes;
            // And it is the ONE census bucket with no SsnEscape
            // value behind it, written at the same site and under
            // the same condition as the total it partitions. See
            // SqpCounters::diagnostics.ssn's census note (sqp_solver_types.h) for why
            // the sixth bucket exists.
            ++out.counters.diagnostics.ssn.ssn_escape_gate_refused;
        }
        // AND ITS COST IS STILL PAID. `qs` below is the WALK's
        // solution, so the escaped attempt's own factorizations reach
        // no other accumulation site -- they were simply LOST, which
        // is the same "vanishing work" class as the restoration
        // fold's, and it breaks sqp_solver_types.h's documented `ssn_iters <=
        // factorizations` invariant outright. Charged HERE and only
        // here: on the CERTIFYING path the same two fields travel
        // across inside ssn_result_to_qp_solution, so this branch is
        // the one place they would otherwise disappear, and there is
        // no double count.
        charge_ssn_subproblem_cost(out.counters, sres);
    }
    // ONE LINE FOR THIS ARM'S INVOCATION, whichever branch above ran:
    // a hand-off is `kRouted` (the walk re-solves it and writes its own
    // line below), a usable certified exit is `kOptimal`.
    emit_qp_mode_line(ipqp_trace_, QpTraceMode::kSsn,
                      walk_owns_this_qp ? QpTraceOutcome::kRouted : QpTraceOutcome::kOptimal,
                      QpTraceModeSite::kDispatch, sres.counters.ssn_iters);
}

SsnOptions SqpSolverImpl::ssn_options(double prox_sigma_init) const {
    SsnOptions sopts;
    sopts.fb_tol = ssn_fb_tol_for(opts_.common.optimality_tol, opts_.common.feasibility_tol);
    sopts.prox_sigma_init = prox_sigma_init;
    // The three research levers, each carried from its own SqpOptions
    // field and each at the value that reproduces the shipped kernel bit
    // for bit when the field is at its default.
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
    // A BLOCK WITH A NON-FINITE ENTRY IS LEFT EMPTY -- a cold block, as a missized one is
    // cold at the engine (SsnEngine::solve refuses a non-finite start block): the seed can be a
    // failed answer, and a failure route may carry whatever its kernel left.
    const auto finite_or_cold = [](const Vec &v) { return v.allFinite() ? v : Vec(); };
    start.lambda_e = finite_or_cold(seed->lambda_e);
    start.lambda_i = finite_or_cold(seed->lambda_i);
    start.activity_hint.ineq = seed->ineq_active;
    start.activity_hint.bounds = seed->bound_state;
    // THE SIGN OF A SEEDED PRICE IS READ UNDER THE SEED'S OWN WORKING SET (see the
    // declaration's note); the rule is the one shared bound-price projection.
    start.z = finite_or_cold(project_seeded_bound_prices(seed->z, seed->bound_state, qp));
    return start;
}

Vec project_seeded_bound_prices(const Vec &z, const std::vector<BoundState> &bound_state,
                                const QpProblem &qp) {
    // A price the downstream contract cannot carry -- wrong-signed for the side the
    // seed reports active, or pricing a side this QP has no row for -- is projected to
    // 0, the dual-feasible value nearest it.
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
        // THE THREAD COUNT REACHES THE LAZY TIER: the tier holds
        // one persistent factor, configured once at construction, and
        // set_options() drops both tiers so a changed count is picked up by the
        // next first use.
        ssn_engine_ = std::make_unique<SsnEngine>(engine_qp_options(opts_), opts_.common.threads,
                                                  opts_.linear.dense_policy);
        ssn_engine_->set_stop_flag(qp_stop_);
    }
    return *ssn_engine_;
}

// The QpOptions every engine of a solve is built with: the caller's, with the quasi-Newton
// Hessian's convexity asserted under kLbfgsDamped. A copy of `o.qp` under kExact.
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
    // The answer's experimental counters, activated as every QP solve's store is (the SSN tier
    // writes none of them: a written counter reads 0).
    activate_experimental_counters(qs.counters.diagnostics.experimental, experimental);
    qs.status = QpStatus::kOptimal;
    copy_kernel_answer(res, qs);
    qs.counters.factorizations = res.factorizations;
    qs.counters.symbolic_analyses = res.symbolic_analyses;
    qs.counters.diagnostics.symbolic_analysis_reuses = res.symbolic_analysis_reuses;
    qs.counters.diagnostics.dense_shifted_solve_refusals = res.dense_shifted_solve_refusals;
    qs.second_order = res.second_order; // the engine's report, verbatim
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
    // The two instrument-counter pairs are driver-scale for exactly the
    // reason the refinement pair is, and are folded here for the same reason:
    // no SsnResult ever carries a nonzero one, so these lines are inert on
    // the per-subproblem call and correct on the restoration fold.
    total.ssn_refine_factorizations += one.ssn_refine_factorizations;
    total.ssn_refine_neg_duals += one.ssn_refine_neg_duals;
    // The escape-reason census. Five of the six sum from the engine's own
    // writes; `ssn_escape_gate_refused` is driver-scale and is summed here for
    // the same reason the refinement pair above is.
    total.ssn_escape_budget += one.ssn_escape_budget;
    total.ssn_escape_singular += one.ssn_escape_singular;
    total.ssn_escape_no_contraction += one.ssn_escape_no_contraction;
    total.ssn_escape_infeasible_suspect += one.ssn_escape_infeasible_suspect;
    total.ssn_escape_indefinite += one.ssn_escape_indefinite;
    total.ssn_escape_gate_refused += one.ssn_escape_gate_refused;
    total.ssn_uncertain_peak = std::max(total.ssn_uncertain_peak, one.ssn_uncertain_peak);
    // THE SIGN SWEEP. The count SUMS like the instruments above it; the magnitude is a
    // PEAK and folds like `ssn_uncertain_peak` beside it.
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

// [lambda_e lifted to me when the split reduces, lambda_i]. `lift_ok` is false when
// the lift's inflated a-posteriori estimate failed its check (the centre then
// carries the zero-scatter lift, an exact representative); the caller counts it and
// the driver refuses the basis.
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

// ---------------------------------------------------------------------------
// THE kIpqp DISPATCH ARM -- the routing chain --
// lifted OUT of `solve_impl_body` whole.
//
// WHAT CROSSES, AND WHY EXPLICITLY. Beyond the two state bundles this arm reads
// `seam.epoch()` (the symbolic hoist's key), the major index (the trace's
// `major` field and the escape ladder's own record), `tr_shrink_retry` (a
// shrink-retry neither re-centres the cross-major carry nor charges the ladder),
// the caller's own `overrides` (the walk levers the certified fallback runs
// with); this major's `row` and `row_qp_mode` are on the bundle
// (corrected to kSsn on the two warm-grade routes). Each is a parameter rather
// than a captured name, and each is the ownership table's section 6 crossing
// list, item for item.
//
// IT EMITS BEFORE IT RETURNS, and the order inside the arm is the contract: the
// fallback verdict precedes the route/mode pair, and `route_through_ssn_warm_grade`
// emits its own `ssn_warm_grade` line from inside itself, therefore ahead of the
// route/mode pair on the two routes that call it (ownership doc section 7).
//
// THE SECOND WALK SITE IS DELIBERATE AND STAYS HERE: the certified feasibility
// fallback runs the elastic ladder ON THE WALK ENGINE inside this arm and leaves
// `walk_owns_this_qp` false. It is not one of the four routes the shared
// successor serves and it is not folded into it (ownership doc section 6.2).
// ---------------------------------------------------------------------------
void SqpSolverImpl::route_through_ipqp_tier(SolveState &st, MajorState &mj, AssemblyEvalSeam &seam,
                                            Index iter, bool tr_shrink_retry,
                                            const QpSolveOverrides &overrides) {
    // The names this arm knows the state by. ALIASES, not copies.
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
    // === THE INTERIOR-POINT TIER, SECTION 2.3 AS AMENDED ==========
    // The chain in order IS the contract, and the numbered banners below mark its
    // steps (spec section 2.3). THE DRIVER BRANCHES ON `escape_reason`, NEVER ON
    // `status`, which would let the routing promote a suspicion to a certificate.
    QpSolveOverrides ipqp_overrides;
    ipqp_overrides.trust_region_radius = delta;
    // primal_delta/dual_mu are LEFT AT THEIR SENTINELS as the SSN arm leaves them:
    // this tier validates and then does not read them (ipqp_engine.h's solve()
    // contract) -- it carries its own (rho, delta).

    // --- 0. RETIREMENT (section 6.1) -------------------------------
    // Checked FIRST, ahead of even the domain gate: "retired for the remainder of
    // that solve" means the rest go to the default engine unconsulted, and a decline
    // counted here would be a consultation.
    if (ipqp_ladder.retired()) {
        walk_owns_this_qp = true;
        return;
    }

    // --- 1. THE DOMAIN GATE, PRE-SOLVE -----------------------------
    // Re-derived HERE from the tier's own two free functions, so the decline happens
    // before the engine is entered at all. A DECLINE IS NOT AN ESCAPE: nothing is
    // charged to the K = 3 tally and the walk runs from its ORDINARY seed, not cold.
    const IpqpBox ipqp_box = make_ipqp_box(qp, ipqp_effective_tr_radius(opts_.qp, ipqp_overrides));
    if (!make_ipqp_bounds(ipqp_box).in_domain()) {
        ++out.counters.diagnostics.ipqp.ipqp_declined_pinned;
        ++out.counters.diagnostics.ipqp.ipqp_to_walk;
        walk_owns_this_qp = true;
        return;
    }

    // --- THE SOLVE -------------------------------------------------
    // THE SYMBOLIC HOIST'S EPOCH GATE: the
    // analysis is reused across majors OF THIS SOLVE only while the structure epoch
    // holds. Recorded unconditionally -- the engine's `analyzed_` is the authority.
    const bool structure_epoch_moved =
        !ipqp_analysis_epoch.has_value() || *ipqp_analysis_epoch != seam.epoch();
    const IpqpOptions iopts = ipqp_options(structure_epoch_moved);
    // THE SEED: the staged payload seeds the FIRST tier entry and
    // is spent there; every later entry restarts from the engine's own carry, dropped
    // rather than refused when a block's size does not match (degrade cold).
    // The staging slot has a SECOND writer -- a disproved entry's certified
    // solution, staged at route 5b below under `ipqp_reseed_after_disproval`. It
    // arrives here by the same path and is gated by the same size check.
    const IpqpSeed *ipqp_seed = nullptr;
    IpqpSeed ipqp_carry_across_majors;
    if (ipqp_staged_seed_.has_value()) {
        ipqp_seed = &*ipqp_staged_seed_;
    } else if (const IpqpSeed *carry = ipqp_engine().warm_carry(); carry != nullptr) {
        // ACROSS A MAJOR THE DUALS CARRY, THE PRIMAL BLOCK DOES NOT: a
        // shrink-retry re-solves the SAME subproblem, so the whole state carries there.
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
    // Under the lift the tier's own carry is in an earlier lift's coordinates; the bridge
    // re-lifts it (qn_lift_bridge.h).
    if (ipqp_seed != nullptr &&
        (qn != nullptr ? !qn->ipqp_seed_usable(*ipqp_seed, qp)
                       : (ipqp_seed->x.size() != qp.n() || ipqp_seed->lambda_e.size() != qp.me() ||
                          ipqp_seed->lambda_i.size() != qp.mi()))) {
        ipqp_seed = nullptr;
    }
    // task 8: the trace `major` field -- the one fact the engine
    // cannot know on its own (no `major` parameter on solve()).
    ipqp_engine().set_trace_major(iter + 1);
    // THIS CHAIN'S `qp.mode` line comes from emit_ipqp_route_and_mode
    // below -- one per routing destination, which is what it decides.
    HVEN_SQP_SEAM_ROUTE(kIpqp);
    IpqpResult ires =
        detail::inner_ipqp(detail::InnerPlace::kInterior, &inner_failures_, ipqp_engine(), qn, [&] {
            return qn != nullptr ? qn->solve(ipqp_engine(), qp, ipqp_seed, iopts, ipqp_overrides)
                                 : ipqp_engine().solve(qp, ipqp_seed, iopts, ipqp_overrides);
        });
    HVEN_SQP_SEAM_SOURCE(ires);
    // THE ANSWER GUARD AT THE SOURCE (qp_inexact_acceptance.h): before the census, the ladder,
    // the trace and the routing read it. A broken exit is the tier's numerical escape.
    (void)admit_ipqp_answer(ipqp_engine(), qp.n(), qp.me(), qp.mi(), ires);
    ipqp_staged_seed_.reset();
    ipqp_analysis_epoch = seam.epoch();
    accumulate_ipqp_counters(out.counters.diagnostics.ipqp, ires.counters);
    // THE PROBE BUDGET'S TIER CHARGE, the `ssn_budget_charge` rule verbatim (spec
    // 3.4). Paid whether this subproblem is adopted or abandoned -- an escape's
    // factorizations were spent either way.
    ipqp_budget_charge += ires.counters.ipqp_factorizations;
    // A STOP: run_major abandons this subproblem; no fallback runs. Its
    // factorizations are charged here, as an escape's are.
    if (detail::stop_flag_set(qp_stop_)) [[unlikely]] {
        charge_ipqp_subproblem_cost(out.counters, ires);
        return;
    }
    const bool usable = ipqp_exit_is_a_usable_step(ires, opts_.qp, iopts);
    // THE ENGINE INVARIANT, CHECKED WHERE IT IS FIRST RELIED ON: `escape_reason ==
    // kNone` MEANS a converged, FINITE point, so a kNone
    // result carrying a non-finite export is an engine regression, not a routing row.
    if (!usable && ires.escape_reason == IpqpEscape::kNone && !ires.declined_pinned) {
        throw std::logic_error(fmt::format(
            "SqpSolver: the IPQP tier returned IpqpEscape::kNone with a point the routing "
            "chain cannot use (x size {}, all-finite {}) at major {} -- kNone means a "
            "converged FINITE point, and every non-finite iterate, residual or step "
            "escapes kNumerical inside the tier (spec 2.2, plan section 7 note h). This is "
            "an engine invariant violation, not a routing outcome",
            ires.x.size(), ires.x.size() > 0 && ires.x.allFinite(), iter + 1));
    }
    // THE SECTION 6.1 TALLY, FED THE ROUTING CHAIN'S CLASSIFICATION AND NOT THE
    // CENSUS'S: a converged `kBudget` exit is
    // `ipqp_escape_budget` to the census but a SUCCESS here -- and it RESETS the tally.
    const IpqpLadderOutcome ladder_outcome = ires.declined_pinned ? IpqpLadderOutcome::kDeclined
                                             : usable             ? IpqpLadderOutcome::kSuccess
                                                                  : IpqpLadderOutcome::kEscape;
    if (!tr_shrink_retry && ipqp_ladder.record(ladder_outcome, iter + 1)) {
        out.counters.diagnostics.ipqp.ipqp_tier_retired_after = ipqp_ladder.retired_after();
    }
    // THE CARRY DROPS ON EVERY GENUINE ESCAPE: a
    // point the tier could not certify does not seed the next major.
    if (ladder_outcome == IpqpLadderOutcome::kEscape) {
        ipqp_engine().reset_warm_carry();
    }

    // task 8: `ipqp.route`/`qp.mode`'s shared face facts, valid on
    // all three branches below (populated even on an escape).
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
        // The mode is explicit: this arm's only one.
        emit_qp_mode_line(ipqp_trace_, QpTraceMode::kIpqp, outcome, QpTraceModeSite::kDispatch,
                          ires.counters.ipqp_iters);
    };

    // THE SSN WARM GRADE (items 3 and 4), unless a stop abandons the subproblem first or
    // during the grade: then nothing is routed, traced or handed to the walk.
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
        // --- 2. THE TIER-3 REFINEMENT (section 2.3 item 3) ---------
        // THE SAME SHARED POLISH STEP THE SSN ARM RUNS, not a fourth engine.
        // Its accepted-path inertia gate (n_f, m_f, 0) is ALSO a
        // certificate, which is why a downgraded tier certificate routes here.
        QpSolution face = ipqp_result_to_qp_solution(ires, experimental_.qp);
        // THE REFINEMENT IS A ROUTING DESTINATION, and counting it is what closes the
        // partition -- see `ipqp_to_refine`'s own doc comment.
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
            // `face.counters` (the TIER's own cost) is preserved across
            // the swap for the reason the SSN arm preserves it:
            // refine_on_face reports only what ITS call paid.
            fold_face_refinement(face.counters, refined.counters);
            refined.counters = face.counters;
            qs = std::move(refined);
            ipqp_budget_charge += refine_facts;
            emit_ipqp_route_and_mode(IpqpTraceRouteTarget::kRefine, QpTraceOutcome::kOptimal);
        } else {
            // --- 3. REFUSED -> THE SSN WARM GRADE (item 4) --------
            ++out.counters.diagnostics.ipqp.ipqp_refine_refused;
            // The refusal's own cost, which no other site can see: on
            // the accepted path the same two fields travel across
            // inside `qs`, so this is charged exactly once.
            fold_face_refinement(out.counters, refined.counters);
            ipqp_budget_charge += refine_facts;
            charge_ipqp_subproblem_cost(out.counters, ires);
            route_to_warm_grade();
        }
    } else if (ires.escape_reason == IpqpEscape::kIndefinite) {
        // --- 4. SADDLE-SUSPECT -> THE SSN WARM GRADE (item 4) -----
        // A reading WAS taken and disagreed. SSN's uncertain
        // band absorbs the tie rows the ratio rule left UNCERTAIN and flips the whole
        // implied active set at once; the walk would only re-derive the same face.
        charge_ipqp_subproblem_cost(out.counters, ires);
        route_to_warm_grade();
    } else {
        // --- 5. A GENUINE ESCAPE -> THE WALK, COLD (item 5) -------
        // Numerical, infeasible-suspect, early stall, and iteration-cap budget. THE
        // ITERATE IS DISCARDED: nothing below reads `ires` again, and the walk starts
        // from zero rather than from a point the tier could not certify.
        //
        // THE WALK RUNS WITH THE CALLER'S OWN LEVERS (`overrides`, carrying the
        // adaptive-mu schedule when the caller left it on): only the subproblems the
        // TIER solves have the schedule suppressed.
        ++out.counters.diagnostics.ipqp.ipqp_to_walk;
        charge_ipqp_subproblem_cost(out.counters, ires);
        // The window is the elastic branch's own (see its note below): the radius THIS
        // solve was given, which is what rung A folds into its box.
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
        // --- 5b. THE DISPROVED ENTRY'S RECOVERABLE STATE ---
        // The escape above dropped the carry; a DISPROVAL then says the relaxation
        // shut, so `qs` is a solution of THIS subproblem with its verified prices.
        // Offered to the next entry through the SAME staged-seed slot
        // the warm currency uses -- no second entry point -- and subject to the same
        // size gate there ("degrade cold" when a block does not match).
        // The two other verdicts keep today's cold path: neither exhaustion nor a
        // relaxed answer is a solution of the subproblem the tier was asked about.
        if (opts_.advanced.ipqp_reseed_after_disproval &&
            fallback_verdict.verdict == SqpTraceFallbackVerdict::kDisproved) {
            ipqp_staged_seed_ = detail::build_ipqp_disproval_seed(qs, qp);
        }
        emit_ipqp_route_and_mode(IpqpTraceRouteTarget::kWalk, QpTraceOutcome::kEscaped);
    }
}

IpqpOptions SqpSolverImpl::ipqp_options(bool structure_epoch_moved) const {
    IpqpOptions iopts = opts_.advanced.ipqp;
    // A NARROWING ONLY (see the declaration's own note): the caller's kill switch, ANDed with
    // "the analysis this engine holds was taken at the epoch we are still in". `&&` rather
    // than assignment -- a caller who turned hoisting off never gets it back on.
    iopts.hoist_symbolic_analysis = iopts.hoist_symbolic_analysis && !structure_epoch_moved;
    return iopts;
}

IpqpEngine &SqpSolverImpl::ipqp_engine() {
    if (ipqp_engine_ == nullptr) {
        // The thread count reaches this tier too; see ssn_engine() above.
        ipqp_engine_ = std::make_unique<IpqpEngine>(engine_qp_options(opts_), opts_.common.threads,
                                                    opts_.linear.dense_policy);
        // task 8: apply the standing trace attachment (a no-op when unset)
        // now that the engine exists -- `attach_trace` cannot reach an engine
        // that has not been constructed yet.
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
    // Peak/last: rho_demanded_max folds by max, rho_demanded_last is a
    // per-subproblem status overwritten by the most recently folded value --
    // see IpqpCounters' own doc comment for why summing "last" is wrong.
    total.ipqp_rho_demanded_max = std::max(total.ipqp_rho_demanded_max, one.ipqp_rho_demanded_max);
    total.ipqp_rho_demanded_last = one.ipqp_rho_demanded_last;
    total.ipqp_inertia_retries += one.ipqp_inertia_retries;
    total.ipqp_iters_at_elevated_rho += one.ipqp_iters_at_elevated_rho;
    total.ipqp_ladder_reclimbs += one.ipqp_ladder_reclimbs;
    total.ipqp_iters_ladder_armed_no_advance += one.ipqp_iters_ladder_armed_no_advance;
    total.ipqp_pivot_reroute_primal += one.ipqp_pivot_reroute_primal;
    total.ipqp_pivot_reroute_dual_fallback += one.ipqp_pivot_reroute_dual_fallback;
    // Status, overwritten, not summed -- see IpqpCounters' own doc comment.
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
    // MARKER, NOT A COUNT: max-folded, not summed -- a once-per-solve major index whose fold
    // identity is 0 (never retired). Summing two nonzero readings would report an impossible
    // major; see IpqpCounters' doc comment (docs/notes/2026-08-m6-w1-ipqp-spec.md:615-617).
    total.ipqp_tier_retired_after =
        std::max(total.ipqp_tier_retired_after, one.ipqp_tier_retired_after);
    total.ipqp_face_uncertain += one.ipqp_face_uncertain;
    total.ipqp_refine_accepted += one.ipqp_refine_accepted;
    total.ipqp_refine_refused += one.ipqp_refine_refused;
    total.ipqp_to_refine += one.ipqp_to_refine;
    total.ipqp_to_ssn += one.ipqp_to_ssn;
    total.ipqp_to_walk += one.ipqp_to_walk;
    total.ipqp_escapes += one.ipqp_escapes;
    // The five-way escape census. Each sums; the sum-to-ipqp_escapes
    // invariant is asserted by callers (see the reusable test helper), not
    // enforced here.
    total.ipqp_escape_budget += one.ipqp_escape_budget;
    total.ipqp_escape_stall += one.ipqp_escape_stall;
    total.ipqp_escape_indefinite += one.ipqp_escape_indefinite;
    total.ipqp_escape_numerical += one.ipqp_escape_numerical;
    total.ipqp_escape_infeasible_suspect += one.ipqp_escape_infeasible_suspect;
    total.ipqp_alpha_p_min = std::min(total.ipqp_alpha_p_min, one.ipqp_alpha_p_min);
    total.ipqp_alpha_d_min = std::min(total.ipqp_alpha_d_min, one.ipqp_alpha_d_min);
    // The read-disclosure instrument: SUMMED, the ordinary fold.
    total.ipqp_read_kept_tight_sides += one.ipqp_read_kept_tight_sides;
    total.ipqp_read_barrier_noise_sides += one.ipqp_read_barrier_noise_sides;
    // The mu0/mu-floor fire counters: SUMMED, the ordinary fold.
    total.ipqp_mu0_derived += one.ipqp_mu0_derived;
    total.ipqp_mu0_fallbacks += one.ipqp_mu0_fallbacks;
    total.ipqp_mu_floor_binds += one.ipqp_mu_floor_binds;
    // A3's fire counter: SUMMED, the ordinary fold.
    total.ipqp_ladder_zero_trial_skips += one.ipqp_ladder_zero_trial_skips;
}

// `charge_ssn_subproblem_cost`'s counterpart, for the path where the tier's own answer is
// ABANDONED and its costs would reach no accumulation site. On the adopted path the same two
// fields travel inside `ipqp_result_to_qp_solution`, so this charges once and never doubles.
void charge_ipqp_subproblem_cost(SqpCounters &total, const IpqpResult &res) {
    total.factorizations += res.counters.ipqp_factorizations;
    total.symbolic_analyses += res.counters.ipqp_symbolic_analyses;
    total.diagnostics.dense_platform_retakes += res.dense_platform_retakes;
    total.diagnostics.dense_flagged_factorizations += res.dense_flagged_factorizations;
    total.dense_factorizations += res.dense_factorizations;
    total.diagnostics.dense_singular_refactors += res.dense_singular_refactors;
    total.dense_solve_residual_refusals += res.dense_solve_residual_refusals;
}

// ---------------------------------------------------------------------------
// THE INTERIOR-POINT TIER'S SEAM FUNCTIONS -- counterparts of the SSN ones, one for one (spec
// section 9).
// ---------------------------------------------------------------------------

// `ssn_exit_is_a_usable_step`'s counterpart. NO TRUST-REGION RE-CHECK: `IpqpBox` is a HARD
// box no iterate leaves. NEVER READS `status` -- a downgraded certificate reports
// kNumericalError at `escape_reason == kNone` and is usable (spec section 2.3 item 1).
bool ipqp_exit_is_a_usable_step(const IpqpResult &res, const QpOptions &opts,
                                const IpqpOptions &iopts) {
    // A refused exit (the answer guard, admit_ipqp_answer) is no step, whatever it escaped by.
    if (res.declined_pinned || res.answer_refused) {
        return false;
    }
    // TWO EXITS LEAVE A CONVERGED ITERATE: no escape (a DOWNGRADED certificate is not one),
    // and kBudget where the final inertia read was refused -- that one by `read == 3` AND
    // the residuals, never by the escape alone.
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
    // THE PROXIMAL CARRY PARTICIPATES: `sqp_warm_state.h`'s
    // `prox_sigma` is the maximum over ANY SSN subproblem of the solve, and one reached
    // through the kIpqp chain is one. Spent ONE-SHOT, exactly as the kSsn arm spends it.
    SsnOptions sopts = ssn_options(ssn_prox_ingested);
    ssn_prox_ingested = 0.0;
    // THE R5 LEVER, FORCED OFF ON THIS PATH: a deferred certification leaves pending evidence
    // some call site must then finish or discard, and the kSsn arm's hoisted face solve --
    // the thing that owns it -- is not on this route.
    sopts.defer_certification = false;
    QpSolveOverrides ssn_overrides;
    ssn_overrides.trust_region_radius = delta;
    // The warm grade, through the SAME seeding function the kSsn arm uses on a
    // previous major's QpSolution: duals, bound prices and the binary activity
    // both halves.
    const QpSolution grade = ipqp_result_to_qp_solution(ires, experimental_.qp);
    SsnStart start = ssn_start_from_qp_seed(&grade, qp);
    // THE IPQP TIER EXPORTS SIGN-CONSISTENT PRICES (ipqp_engine.cpp: zl at kAtLower, zu at
    // kAtUpper, each only on a side `qp` has), so the projection must leave them untouched
    // here. One that fires on this route would be masking an IPQP export regression.
    // The one exemption: a non-finite price block is left empty (cold) by ssn_start_from_qp_seed,
    // which is not the projection firing. lambda_e / lambda_i are not compared here.
    assert(((start.z.size() == 0 && !grade.z.allFinite()) ||
            (start.z.size() == grade.z.size() && (start.z.array() == grade.z.array()).all())) &&
           "the SSN start projection fired on an IPQP export");
    // ... AND THE PRIMAL, which section 2.3 item 4 asks for ("SSN from (x, lambda)") and
    // which the kSsn arm deliberately does NOT carry: its seed is the PREVIOUS major's answer
    // in a p = 0 window, while here it is THIS subproblem's own iterate.
    //
    // THE WINDOW IS THE TIER'S, NOT THE ITERATE'S: `SsnEngine` centres on `box_center` when
    // one is supplied and on `start.x` otherwise, so passing the iterate WITHOUT the centre
    // would silently recentre the window -- what refine_on_face's precondition warns about.
    // A non-finite iterate (an escaped tier can stop anywhere) is left empty, a cold primal, as
    // ssn_start_from_qp_seed leaves a non-finite dual block: the engine refuses non-finite data.
    start.x = ires.x.allFinite() ? ires.x : Vec();
    start.box_center = ires.box.centre;
    SsnResult sres;
    // THE GRADE'S `qp.mode` line is written below, once its usability verdict is in.
    HVEN_SQP_SEAM_ROUTE(kSsn);
    detail::inner_ssn(
        detail::InnerPlace::kSemismoothWarmGrade, &inner_failures_, ssn_engine(), qn, sres, [&] {
            qn != nullptr ? qn->solve(ssn_engine(), qp, start, sopts, ssn_overrides, &sres)
                          : ssn_engine().solve(qp, start, sopts, ssn_overrides, &sres);
        });
    HVEN_SQP_SEAM_SOURCE(sres);
    (void)admit_ssn_answer(ssn_engine(), qp.n(), qp.me(), qp.mi(),
                           sres); // THE ANSWER GUARD AT THE SOURCE
    accumulate_ssn_counters(counters.diagnostics.ssn, sres.counters);
    ssn_budget_charge += sres.factorizations;
    // THE EXPORT SIDE OF THE CARRY, over EVERY subproblem including escaped ones, and the
    // CENTRE only from a usable exit. Both rules are the kSsn arm's own, and its notes there
    // carry the reasoning.
    ssn_prox_sigma_out_ = std::max(ssn_prox_sigma_out_, sres.prox_sigma);
    // A STOP abandons the subproblem: the grade's work is charged, and it is
    // neither counted as a route nor traced. The caller hands nothing to the walk.
    if (detail::stop_flag_set(qp_stop_)) [[unlikely]] {
        charge_ssn_subproblem_cost(counters, sres);
        return false;
    }
    ++counters.diagnostics.ipqp.ipqp_to_ssn;
    // HOISTED so the trace line below can read it once: the verdict
    // is what tells the grade's own `qp.mode` outcome apart, and computing it
    // twice would let the two readings drift.
    const bool grade_is_usable = ssn_exit_is_a_usable_step(sres, sopts.fb_tol);
    // ONE LINE FOR THE GRADE'S OWN SSN INVOCATION, at `site` `ssn_warm_grade`:
    // it runs INSIDE the kIpqp arm, whose `dispatch` line already reads `routed`,
    // so this is the second half of that hand-off, not a second dispatch.
    //
    // A grade the walk then re-solves is itself `routed`.
    emit_qp_mode_line(ipqp_trace_, QpTraceMode::kSsn,
                      grade_is_usable ? QpTraceOutcome::kOptimal : QpTraceOutcome::kRouted,
                      QpTraceModeSite::kSsnWarmGrade, sres.counters.ssn_iters);
    if (!grade_is_usable) {
        // THE SSN TIER'S OWN HAND-OFF, counted in the SSN tier's own census and not in the
        // IPQP routing pair: `ipqp_to_ssn` records where the routing chain SENT this
        // subproblem; what the SSN tier then did is `ssn_escapes`' business, as under kSsn.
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
    // --- TIER 3, ON THE SSN's OWN FACE -------------------------------------
    // PARITY WITH THE kSsn ARM IS THE RULE: that arm refines
    // EVERY certifying SSN exit, and reaching SSN through the IPQP chain does not stop
    // section 2.3 item 1 applying. THE COUNTERS ARE THE SSN TIER'S, not the IPQP pair's.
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

// `ssn_result_to_qp_solution`'s counterpart, field for field. `status` IS FORCED TO kOptimal
// as the SSN mapping forces it: the caller has already judged the exit usable, and the
// routing reads `IpqpResult::certificate_downgraded`, never the tier's own `status`.
QpSolution ipqp_result_to_qp_solution(const IpqpResult &res, const QpExperimental &experimental) {
    QpSolution qs;
    // As ssn_result_to_qp_solution: activated, never written by the IPQP tier.
    activate_experimental_counters(qs.counters.diagnostics.experimental, experimental);
    qs.status = QpStatus::kOptimal;
    copy_kernel_answer(res, qs);
    qs.counters.factorizations = res.counters.ipqp_factorizations;
    qs.counters.symbolic_analyses = res.counters.ipqp_symbolic_analyses;
    qs.second_order = res.second_order; // the engine's report, verbatim
    return qs;
}

IpqpEngine *SqpSolverImpl::elastic_rung_tier() {
    // THE ONE PLACE THE TOGGLE IS READ, so both ladder call sites -- the kIpqp arm's certified
    // fallback and the walk route's own kInfeasible consumer -- resolve it identically. At the
    // shipped default this returns nullptr WITHOUT constructing anything, which is what makes
    // `kWalk` byte-for-byte the driver without this option: no second backend session, no
    // second engine.
    switch (opts_.advanced.elastic_rung_engine) {
    case SqpElasticRungEngine::kWalk:
        return nullptr;
    case SqpElasticRungEngine::kTier:
        return &elastic_ipqp_engine();
    }
    // UNREACHABLE: `validate()` refuses an out-of-range value at construction and at
    // `set_options`, so this is the dispatch's own defence-in-depth, not a routing outcome.
    throw std::invalid_argument(
        "SqpSolver: elastic_rung_engine is not an ElasticRungEngine enumerator at the elastic "
        "rung's "
        "dispatch -- SqpOptions validation should have refused it at construction");
}

IpqpEngine &SqpSolverImpl::elastic_ipqp_engine() {
    if (elastic_ipqp_engine_ == nullptr) {
        // HAZARD 2's FIX, AND THE ONLY PLACE IT CAN LIVE. The
        // tier reads a trust-region radius where the walk ignores one: `ipqp_effective_tr_radius`
        // resolves the `+inf` QpSolveOverrides sentinel to THIS field, and `make_ipqp_box` then
        // windows every column around `clamp(0, l, u)` -- slack columns included. The driver has
        // already folded this major's radius into the elastic box (the ladder's caller), so a
        // second window would cap the slacks a second time and can cut off the relaxation's
        // feasible-by-construction witness, whose scaled slack is at most 1. `+inf` disables the
        // window EXACTLY (IpqpBox's own contract: `lo_eff == lower` bit for bit, no arithmetic),
        // which is precisely the walk rung's default-override behaviour.
        //
        // Every OTHER field is `opts_.qp` verbatim, so this tier reads the same tolerance pair
        // and the same regularization pair as the walk, the SSN tier and the primary IPQP tier.
        QpOptions elastic_qp = engine_qp_options(opts_);
        elastic_qp.trust_region_radius = std::numeric_limits<double>::infinity();
        elastic_ipqp_engine_ = std::make_unique<IpqpEngine>(elastic_qp, opts_.common.threads,
                                                            opts_.linear.dense_policy);
        elastic_ipqp_engine_->set_stop_flag(qp_stop_);
        // NO TRACE ATTACHMENT, deliberately. The elastic rungs announce themselves through the
        // ladder's own `qp.mode` line (site `elastic_rung`, mode `ipqp` under this toggle);
        // attaching the sink here would additionally interleave this engine's per-iteration
        // `ipqp.*` events with the PRIMARY tier's under the same schema, and the schema's
        // `solve` id is per-instance -- two engines would emit colliding ids into one stream.
    }
    return *elastic_ipqp_engine_;
}

// THE DISPROVED ENTRY'S SEED -- rung A's solution, in the
// tier's own currency. `certified` is `certified_feasibility_fallback`'s return on
// the DISPROVED arm, i.e. `elastic_project(..., carry_multipliers=report.prices_verified)`:
// already projected out of the elastic space (the `ns` slack columns dropped), and
// carrying the original subproblem's multipliers where the rung's prices were verified.
//
// THE DUAL BLOCKS ONLY (the same rule the engine's
// cross-major carry obeys at the seed selection in route_through_ipqp_tier): a new major is a new
// linearization in a new step space and `IpqpBox` re-centres the window at every
// entry, so `x`, `s` and `zeta` are zeroed rather than carried.
//
// kBaseWarm is the grade a signed bound price alone buys -- `build_ipqp_staged_seed`
// assigns the same grade on the same evidence -- and `mu` is ABSENT (0.0): the walk
// has no barrier parameter to hand over, so the 5.3 clamp reads the measured floor.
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
    // The signed price split the base-warm grade is named for. `elastic_project`
    // has already forced a TR-pinned index's price to 0, which is what the next
    // major wants: that price belonged to THIS major's window.
    //
    // THE SPLIT READS THE SAME PROJECTION THE SSN START DOES: the walk keeps a
    // wrong-signed price on a bound still in its working set (within optimality_tol, or
    // of any size at a capped exit), and `elastic_project` carries z and bound_state
    // through, so a bare sign split would turn a kAtLower variable's z < 0 into an
    // upper-bound multiplier -- on a variable that may have no upper bound at all.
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

// One call of the active-set kernel: asked = optimal + inexact + infeasible + the refusals.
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
    // Also where the answer is taken: the test of an inexact answer does not ask for this.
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

// THE TRIAL'S BOX, COUNTED (sqp.box_projected_steps, sqp.box_projection_peak_change_eps).
void count_box_projection(ExperimentalCounters &xc, const detail::BoxProjectedStep &b) {
    if (!b.point_changed) {
        return;
    }
    ++detail::exp_slot(xc, detail::kExpSlotSqpBoxProjectedSteps);
    // In machine epsilons, rounded up; capped so the conversion cannot overflow (the change is
    // at most 1 from an iterate inside its box).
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

// The acceptance bounds of a subproblem solved inside the two free ladder functions: the
// driver's, with the caller's dual-sign units on a scaled solve (null on an unscaled one).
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

// THE OPTIMAL-ANSWER GUARD'S LAST DEFENCE (v0.2.1): detail::demote_unusable_optimal_answer
// (qp_inexact_acceptance.h). Every kernel's answer is checked where it enters the driver (THE
// ANSWER GUARD); that function re-reads a kOptimal answer once every producer of it has run
// (tiers, refinements, fallbacks, projections), where it is consumed as the major's, the
// correction's or the rung's answer.

// The kernel's answer to `r`, and the QP dump of the subproblem if one is asked for, in the walk's
// format; `engine` holds where it goes and under which name. The format has no place for a low-rank
// part: a subproblem with one is not written.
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
    // THE CORRECTION'S OWN SCREEN: its right-hand side -ce - (ce_trial - ce - Ae p) is new
    // data, formed from finite values that can overflow (a trial whose constraint values sit
    // near the top of the double range). A correction the screen refuses is not solved: it
    // is a failed re-solve, as a kernel's kNumericalError exit is (soc_qp_infeasible below).
    detail::QnLiftBridge *const soc_qn =
        st.subproblem.quasi_newton.bridge ? &*st.subproblem.quasi_newton.bridge : nullptr;
    bool soc_on_kernel = false;
    if (!subproblem_admissible(soc_qp, soc_qn, detail::InnerPlace::kQuasiNewtonCorrection,
                               &inner_failures_, kernel_alone())) {
        mj.qs_soc = screened_subproblem_failure(soc_qp);
    } else if (kernel_alone()) {
        soc_on_kernel = true;
        // The labels of the rejected step's subproblem: the next one, at the same iterate with
        // a smaller radius, starts from them unless the correction is taken. A correction
        // differs from that subproblem in its sides alone, and its labels say nothing about
        // the next one.
        main_kernel().set_labels_aside();
        mj.qs_soc = solve_correction_on_kernel(st, soc_qp, seed_soc, mj.qs.x);
    } else {
        // The SOC re-solve is not a safe point (G4); the flag is restored on every exit.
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
        (void)admit_qp_answer(*engine_, soc_qp, mj.qs_soc); // THE ANSWER GUARD AT THE SOURCE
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
    // THE OPTIMAL-ANSWER GUARD (v0.2.1): a missized or non-finite correction is a failed
    // re-solve (counted soc_qp_infeasible), never a point to evaluate or commit.
    (void)demote_unusable_optimal_answer(soc_qp, mj.qs_soc);
    release_step_limit_pins(mj.qs_soc, st.subproblem.step_limit_sides);
    // ONE LINE FOR THE CORRECTION'S OWN WALK, at `site`
    // `soc_resolve`: it runs INSIDE a major whose dispatch line is
    // already written, so it is priced by `soc_steps`, not by majors.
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
    // subproblem whose step it corrects, and 0 misses them. No stop flag, as for the walk's.
    // Only the main subproblem looks for a way down where its second order is not verified
    // (IterateState::looks_for_descent), so a correction does not.
    if (engine_->dump_enabled()) [[unlikely]] {
        engine_->set_dump_site("soc"); // beside the main subproblem of this major
    }
    SideAnswer a = solve_side_on_kernel(
        detail::InnerPlace::kCorrectionKernel, main_kernel(), *engine_, qp,
        correction_kernel_counts_,
        /*infeasible_is_failure=*/false, &inner_failures_, qn, [&] {
            return detail::KernelQpRequest{
                .qp = with_hessian(qp, qn),
                .seed = &seed,
                .start_x = &start_x,
                // as the walk resolves it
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
    // Sizes: `primal_`, `iq_lmults_` and `bound_lmults_` were checked against
    // this problem by the caller's degrade gate, and the polish widths against
    // the core at staging; only the fixing-adjusted equality count is left.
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
        seed.mu = 0.0; // absent: the 5.3 clamp then reads the measured floor only.
        return seed;
    }
    // The find and the decode cannot fail here -- a duplicated tag and an
    // unreadable payload were refused at staging.
    const IpmPolishData polish = deserialize_ipm_polish(extension->payload);
    // PLAN SECTION 7 NOTE (f): a non-finite `mu_` marks the extension MALFORMED and the tier
    // degrades cold, mode-local -- staging finiteness-checks the polish VECTORS but not `mu_`
    // and the decode round-trips NaN/inf bit-exactly. The core staging throw is unchanged.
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

SolveStatus SqpSolverImpl::map_status(QpStatus) {
    // Not the word "infeasible": that is said of a point which passed the tests of the infeasible
    // exit (enter_restoration), and a subproblem's answer is not asked them. No solve gets here
    // with it: the elastic tier takes every infeasible subproblem.
    return SolveStatus::kNumericalError;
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
    // REBUILT WHEN THE CAP MOVES, which within one solve it does not: the
    // derivation reads n, mi and the count of really-bounded columns, and none
    // of the three changes between the majors of a solve. Across solves on one
    // driver, or between a solve and its restoration sub-solve's own driver, it
    // can -- so the cap the instance was built at is remembered and compared
    // rather than assumed.
    if (cap_retry_engine_ == nullptr || cap_retry_engine_cap_ != cap) {
        // Every field is `opts_.qp` verbatim but `max_iter`, so the retry reads
        // the same tolerance pair and the same regularization pair as the solve
        // it is retrying -- the elastic rung tier's own construction, with one
        // field changed instead of that one's `tr_radius`. An ENGAGED value is
        // an explicit absolute cap by QpOptions::max_iterations's own rule, so it wins
        // outright over the size-derived default.
        QpOptions retry_qp = engine_qp_options(opts_);
        retry_qp.max_iterations = cap;
        cap_retry_engine_ = std::make_unique<QpEngine>(retry_qp, opts_.common.threads,
                                                       opts_.linear.dense_policy, experimental_.qp);
        cap_retry_engine_cap_ = cap;
        cap_retry_engine_->set_dump(qp_dump_config(opts_, dump_solver_id_));
        // NO LEDGER, deliberately, and on the lazy tiers' own precedent: the
        // record labels are a per-DRIVER sequence keyed off the PRIMARY
        // engine's solve counter, so a second QpEngine writing into the same
        // prefix would interleave a second `<prefix>_qp_N` series with it. The
        // retry's work is published where the rest of this task's evidence is
        // -- SqpCounters::diagnostics.qp_cap_retries, and the minors and factorizations it
        // folds into the aggregates.
    }
    return *cap_retry_engine_;
}

QpEngine &SqpSolverImpl::algebra_retry_engine() {
    if (algebra_retry_engine_ == nullptr) {
        // `opts_.qp` verbatim but the working-set algebra, as cap_retry_engine() changes only
        // the cap: the same tolerances, regularization and cap as the solve it retries.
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
    // The cap THIS subproblem was solved under, from the engine's own
    // derivation rather than a second copy of it: the sentinel resolves to
    // max(kQpMaxIterFloor, kQpMaxIterCoeff * (n + mi + #bounded)) and a
    // caller's engaged value wins outright, so doubling the resolved value
    // means "twice what this solve was actually given" under either.
    // Under the lift the cap is the LIFTED problem's, which is what the walk was given.
    // A lift that throws here is the retry's failure: without the lifted problem's size the
    // subproblem's own stands in, and the retry's solve, which lifts again, is what counts.
    const QpProblem *const capped =
        st.subproblem.quasi_newton.bridge
            ? detail::inner_lift_of(detail::InnerPlace::kQuasiNewtonCapRetry, &inner_failures_,
                                    *st.subproblem.quasi_newton.bridge, st.subproblem.qp)
            : &st.subproblem.qp;
    const Index cap = detail::effective_qp_max_iter(capped != nullptr ? *capped : st.subproblem.qp,
                                                    opts_.qp.max_iterations);
    QpSolution retry_seed = mj.qs;
    retry_seed.x.setZero(); // never re-center the radius; see WARM SEEDING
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
                          retried); // THE ANSWER GUARD AT THE SOURCE
    // The retry is the major's subproblem too.
    detail::resolve_qp_inexact(retried, inexact_bounds(), detail::QpInexactSite::kMain,
                               st.record.out.counters);
    // THE RETRY ANNOUNCES ITSELF, like every other kernel invocation in
    // this driver (a contract held in place by the source scan in
    // tests/sqp/test_qp_mode_sites.cpp). Its own site, on `kSocResolve`'s
    // precedent -- that is also a walk RE-SOLVE with a site of its own --
    // so a reader can tell a retry's minors from the attempt's.
    emit_qp_mode_line(ipqp_trace_, QpTraceMode::kWalk, trace_outcome_of(retried.status),
                      QpTraceModeSite::kCapRetry, retried.counters.minor_iters);
    ++st.record.out.counters.diagnostics.qp_cap_retries;
    // The retry's work folds in exactly like the first attempt's (count_qp_work_and_check_stop).
    // `k0_reused` is deliberately NOT re-read: start_level_used describes what the FIRST subproblem
    // of this solve observed on the engine the caller's hot handle was offered to, and this is a
    // different engine.
    detail::accumulate_qp_counters(st.record.out.counters, retried.counters);
    // THE RETRY IS THIS MAJOR'S ANSWER from here down, whatever it says:
    // the row, the census, the routing and map_status all read `mj.qs`.
    mj.qs = std::move(retried);
}

} // namespace hven::detail

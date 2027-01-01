// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// sqp_restoration.cpp -- the restoration phase: a solve that works on the constraint violation in
// place of the objective. Decided here: whether a restoration is allowed, where it starts, whether
// the solve goes on from the restored point, and whether it ends, as infeasible where the tests for
// that pass. `enter_restoration` lists the steps.
// Not here: the model of that problem (sqp/globalization/soc_elastic_restoration.cpp), the elastic
// form of one subproblem (sqp_elastic_ladder.cpp). The phase runs a whole solve (sqp_solver.cpp)
// inside an iteration.

#include <algorithm>
#include <cassert>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstring>
#include <exception>
#include <limits>
#include <optional>
#include <string>
#include <utility>

#include <Eigen/SparseCore>
#include <fmt/format.h>

#include <hven/core/errors.h>
#include <hven/detail/core/inf_norm.h>
#include <hven/detail/model/problem_access.h>
#include <hven/detail/solver/result_message.h>
#include <hven/detail/sqp/asked_subproblems.h>
#include <hven/detail/sqp/equality_basis.h>
#include <hven/detail/sqp/globalization/second_order_certificate.h>
#include <hven/detail/sqp/inner_boundary.h>
#include <hven/detail/sqp/ladder_testing.h>
#include <hven/detail/sqp/qp_inexact_acceptance.h>
#include <hven/detail/sqp/sqp_engine_selection.h>
#include <hven/detail/sqp/sqp_solver_impl.h>

#include "sqp_evaluation.h"
#include "sqp_qp_engines.h"
#include "sqp_record.h"
#include "sqp_solver_internal.h"
#include "sqp_subproblem.h"

namespace hven::detail {

// ---------------------------------------------------------------------------
// THE RESTORATION PHASE. Called from four places in sqp_major.cpp, for three
// reasons: the globalization asks for it (`run_major`), the elastic ladder ends
// without a usable step (`answer_by_elastic_ladder`), or the radius is at its floor,
// after a rejected step (`shrink_or_restore_after_rejection`) or a failed subproblem
// (`retry_or_end_after_qp_failure`).
//
// THE OUTCOME IS A TAG AND CARRIES NO PAYLOAD (ownership doc section 5
// constraint 5). `kResumed` means the main loop is to RESUME, and every piece
// of solve state it touches (x, ev, the multipliers, the radius, the counts and
// the seed) has already been updated -- the caller's only job is to continue.
// `kRefused` is the two pre-run gates, which ran no sub-solve; `kExited` is
// every post-run terminal path, including the numerical-error one that adopts
// no point. On both of those it has written `st.restoration.{status,kkt,f}` and,
// where the phase actually ran, x/lambda_e/lambda_i, for the caller's own
// `finish`. Certification, the caller-scale multiplier flag and
// `st.restoration.moved_x` are carried EXPLICITLY on the bundle and are never
// inferred from the tag.
//
// THE REQUESTING ROW IS PUSHED BY THE CALLER, AFTER THIS RETURNS, at all four
// call sites: `row.restoration_seed_used` is set INSIDE and must be in the row
// that is emitted.
// ---------------------------------------------------------------------------

namespace {

// RUNS `f` WHEN THE SCOPE IS LEFT BY AN EXCEPTION, and only then (the count of in-flight exceptions
// at construction is compared at destruction, as the solve's InterruptedSolveRecorder does). `f`
// must not let an exception out: one that tries is swallowed, so the exception in flight
// propagates unchanged. Unarmed, it does nothing.
template <class F> class OnUnwind {
  public:
    OnUnwind(F f, bool armed)
        : f_(std::move(f)), armed_(armed), uncaught_(std::uncaught_exceptions()) {}
    OnUnwind(const OnUnwind &) = delete;
    OnUnwind &operator=(const OnUnwind &) = delete;
    ~OnUnwind() {
        if (armed_ && std::uncaught_exceptions() > uncaught_) {
            try {
                f_();
            } catch (...) {
            }
        }
    }

  private:
    F f_;
    bool armed_;
    int uncaught_;
};

// A restoration sub-solve's own reason, for the parent's message.
std::string describe_sub_solve_failure(StopReason reason, const std::string &detail) {
    if (!detail.empty()) {
        return detail;
    }
    switch (reason) {
    case StopReason::kRestorationRefused:
        return "a restoration request inside it could not be serviced";
    case StopReason::kSubproblemFailure:
        return "its QP subproblem failed";
    default:
        return to_string(reason);
    }
}

} // namespace

// The phase's reading at the point it handed back (read_phase).
struct SqpSolverImpl::RestoredPointReading {
    Vec lambda_e;
    Vec x;
    NlpEval ev;
    SqpKkt kkt;
    std::string failure; // what failed, in words; empty when nothing did
};

// What the steps of one call of enter_restoration share. It points into itself: not copied.
struct SqpSolverImpl::RestorationPhase {
    explicit RestorationPhase(const detail::RestorationStallWindow &window) : phase_stall(window) {}
    RestorationPhase(const RestorationPhase &) = delete;
    RestorationPhase &operator=(const RestorationPhase &) = delete;

    // The entry.
    struct EntryStash {
        bool valid = false;
        Vec x, lambda_e, lambda_i;
        bool at_start = false;
    } entry_stash;
    double excursion_h_in = 0.0;
    double excursion_f_in = 0.0;
    detail::FeasibilityGates entry_gates;

    // The feasibility problem and the sub-solve's options.
    std::optional<detail::EqualityRowSubsetModel> resto_rows; // the rows carried, where not all are
    const NlpModel *resto_base = nullptr;                     // the model over the rows carried
    bool regularize_on_failure = false;
    SqpOptions ropts;
    double phase_radius = 0.0;
    std::optional<RestorationModel> feasibility;
    std::optional<RestorationModel> regularized_restart;
    std::optional<RestorationModel> escape_restart;
    const RestorationModel *phase_wrapper = nullptr; // the one the last sub-solve ran on

    // The sub-solves.
    Index phase_run = 0;
    Index phase_work_entry = 0;
    detail::RestorationStallWindow phase_stall;
    SqpResult rs; // the last one's result
    StopReason sub_reason = StopReason::kNone;
    std::string sub_detail;
    bool phase_stalled = false;
    double phase_end_radius = 0.0; // the radius the last sub-solve of the phase ended with
    RestoredPointReading reading;

    // The second-order check.
    bool model_unevaluated = false; // a test of the word could not evaluate the model
    bool not_stationary = false;    // the last check: the multipliers are not
    Index escapes_this_entry = 0;
    bool second_order_refuted = false;
    SecondOrderCheckState second_order_state = SecondOrderCheckState::kNotRun;
    std::string second_order_detail; // the last check's message detail (limited / refuted exits)
    bool go_on_over_every_row = false;
    std::optional<Vec> lower_x; // over every row, with its evaluation in engine units
    NlpEval lower_ev;
    double lower_radius = std::numeric_limits<double>::infinity();

    // The end.
    bool stopped_in_recovery = false;
    bool latch_is_phase_terminal_stop = false;
    Vec rs_lambda_e;
    Vec x_r;
    NlpEval ev_r;
    SqpKkt kkt_r;
    detail::FeasibilityGates gates_r;
    double h_r = 0.0;
    bool iterations_left = false;
    bool dropped_row_violated = false; // in the caller's units; false where every row was carried
    bool optimal_claims = false;

    // The least point, read.
    struct LeastReading {
        Vec x;
        NlpEval ev;
        SqpKkt kkt;
        detail::FeasibilityGates gates;
    };
    std::optional<LeastReading> least;
    bool least_unread = false;
    double least_h = 0.0;
};

SqpSolverImpl::RestorationOutcome
SqpSolverImpl::enter_restoration(SolveState &st, MajorState &mj, AssemblyEvalSeam &seam,
                                 NlpModelAssembly &nlp_assembly, Index iter,
                                 RestorationCandidate cand, bool all_rows) {
    // Reset every call: a solve may enter restoration more than
    // once (a resumed restoration followed by a second request),
    // and this flag must describe only THIS call's outcome. See
    // its declaration above for what it is for.
    st.restoration.moved_x = false;
    st.restoration.duals_cleared = false;
    st.restoration.stopped_in_recovery = false;
    if (mj.passed_before_asking) { // the solve ends at x, which has nothing to restore
        return RestorationOutcome::kRefused;
    }

    // Majors already spent, on both phases, at this point.
    const Index spent = iter + 1 + st.record.out.counters.restoration_iters;

    const bool continuation = all_rows;
    if (const auto refused = check_restoration_allowed(st, mj, iter, spent, all_rows)) {
        return *refused;
    }
    st.restoration.used = true;
    if (!continuation) {
        ++st.restoration.entries;
        // A phase entry restarts the guard's stasis window (the phase moves x and the prices).
        // Once per ADMITTED entry, here beside the count: a refused request creates no entry and
        // moves nothing, and the all-rows retry is the same entry and has not
        // moved x. (A refusal ends the solve, so the window is never read after one; the reset
        // sits here because this is where the entry is created, not because a test could see it.)
        st.limits.guard_window.reset();
        emit_message([&] {
            MessageTraceEvent m = make_sqp_message(MessageKind::kRestorationEntered, iter);
            m.a = constraint_violation_l1(st.iterate.ev);
            return m;
        });
        st.restoration.entry_open = true;
    }
    // THE ENTRY'S OWNER ON AN EXCEPTION (resto-followup). An exception out of the phase -- a
    // callback's at a depth-1 event, a model's, an allocation's -- bypasses every
    // `emit_restoration_exit` below, and would leave the trace with a `restoration_entered` that
    // has no `restoration_exited`. This frame owns the entry (the all-rows continuation is the same
    // entry, a deeper call, and does not arm its own): on an exception it closes the entry with
    // the declared exit value `interrupted`, `a` absent -- no restored point was measured, as on
    // the non-finite exit -- and the in-flight exception propagates unchanged. The excursion
    // counter is NOT moved: `restoration_entries` counts MEASURED excursions, and this one has no
    // outcome to record (docs/counters.md). The sub-solve's work is folded where it is caught
    // (`run_phase`).
    const OnUnwind close_entry_on_exception{
        [&] {
            if (st.restoration.entry_open) {
                emit_restoration_exit(st.restoration, iter, "interrupted", std::nullopt);
            }
        },
        !continuation};

    RestorationPhase ph(
        detail::RestorationStallWindow(opts_.advanced.restoration_stall_factorizations));
    // THE RESTORATION-ENTRY STASH: the point restoration was entered
    // from -- x, the multipliers and `at_start` -- copied only when something can
    // cut the phase short (a token that can fire, or a forwarder installing a
    // callback's stop into the sub-solve). Everything below this
    // function moves before it returns (`st.iterate.x`, the multipliers, and on a resume
    // `st.iterate.ev`), and a stop that landed inside the phase returns THIS point, whatever
    // the phase went on to do. Pure observation: an armed solve that never stops
    // never reads it.
    if (st.limits.stop_token.stop_possible() ||
        (iteration_callback_ && iteration_scope_ == CallbackScope::kIncludeRestoration)) {
        ph.entry_stash.x = st.iterate.x;
        ph.entry_stash.lambda_e = st.iterate.lambda_e;
        ph.entry_stash.lambda_i = st.iterate.lambda_i;
        ph.entry_stash.at_start = st.iterate.at_start;
        ph.entry_stash.valid = true;
    }

    // THE ONE MODEL IDENTITY READ ON THIS PATH, and it is not an
    // evaluation. RestorationModel is a Level 1 WRAPPER in the
    // variables (x, sp, sm, si) built AROUND the problem being solved
    // -- a different NlpModel, with no aggregate form of its own -- so
    // it is constructed from the model behind the assembly, taken from
    // the caller's own handle rather than back out of the seam -- the
    // seam binds the claim-stream interface, which carries no model.
    // The nested sub-solve below then goes through the model-taking
    // solve() overload, which builds the wrapper its OWN assembly and
    // seam for the duration of that call, exactly as this solve's entry
    // point did. `feasibility` outlives that call: it is this scope's
    // local and the sub-solve returns before the scope ends.
    // THE SCALING LAYER'S UNIT BOUNDARY, and it is a real one rather than a
    // precaution. RestorationModel wraps the RAW model behind the
    // assembly while reading THIS bundle for its slack sigmas and its
    // start point -- so on a scaled solve the bundle must be mapped
    // back to the model's own units first, or the wrapper would size
    // its slacks in one space and evaluate its constraints in another.
    // A no-op, and a copy elided, when the solve is unscaled.
    NlpEval resto_ev = st.iterate.ev;
    seam.to_caller_scale(resto_ev);
    // THE EXCURSION RECORD'S ENTRY HALF, taken HERE --
    // before the seed guard below can replace `resto_ev`, and off `st.iterate.ev`
    // rather than off the mapped copy.
    //
    // OFF `st.iterate.ev`, i.e. in the ENGINE's units, because the record's other half
    // is `h_r`/`ev_r.f` at the restored point, which are engine-unit too, and a
    // record whose two halves were in different spaces would report an
    // excursion that is partly a scale factor. The two coincide unless
    // `row_scaling` is on, and SqpCounters says which units the record is in.
    //
    // AT THE REQUESTING ITERATE, not at the seed the phase may start from: the
    // excursion this record measures is the one the CALLER's iterate made. It
    // costs one O(me + mi) pass and no model query.
    ph.excursion_h_in = constraint_violation_l1(st.iterate.ev);
    ph.excursion_f_in = st.iterate.ev.f;
    const Vec *x_start = pick_phase_start(st, mj, seam, cand, resto_ev);
    // UNDER A REDUCED EQUALITY BASIS the phase restores the retained rows only, so its pinned
    // end-game cannot re-create the dependence the split removed.
    const NlpModel &phase_model = nlp_assembly.model();
    if (st.subproblem.eqb.basis.reduces() && !all_rows) {
        ph.resto_rows.emplace(phase_model, st.subproblem.eqb.basis.retained());
        resto_ev.ce = ph.resto_rows->restrict(resto_ev.ce);
        resto_ev.Je = ph.resto_rows->restrict(resto_ev.Je);
    }
    ph.resto_base = ph.resto_rows ? static_cast<const NlpModel *>(&*ph.resto_rows) : &phase_model;
    // THE PHASE'S CURVATURE (SqpOptions::restoration_curvature): the phase's
    // first sub-solve always runs on the solve's own curvature; the regularized wrapper
    // is built only for the restart below (whole-phase kRegularized was removed in 0.2.0).
    // kModelThenRegularized: the phase runs on the solve's own curvature and,
    // at its first failed subproblem, is restarted from that point on the
    // regularized model (below). Under kLbfgsDamped the phase's QN model is convex by
    // construction, so the mode is kModel there.
    ph.regularize_on_failure =
        opts_.advanced.restoration_curvature == SqpRestorationCurvature::kModelThenRegularized &&
        opts_.hessian_mode == SqpHessianMode::kExact;
    // The wrapper reads the model's box under the assembly's threshold: its
    // start clamp sees what the engine sees.
    ph.feasibility.emplace(*ph.resto_base, *x_start, resto_ev, false,
                           nlp_assembly.infinite_bound());
    set_phase_options(st, nlp_assembly, cand, spent, ph);
    // THE REGULARIZED CURVATURE IS SUPPLIED THROUGH eval_hess, so a restarted sub-solve
    // reads it on the exact-Hessian path, which is this solve's own: the restart is reached
    // only under kExact (`regularize_on_failure`).
    // ONE SUB-SOLVE OF THE PHASE, on `wrapper`, with `max_iter` majors of the budget. A
    // phase is one call, or two under kModelThenRegularized when the first one stops at a
    // failed subproblem (`stop_on_qp_failure`).
    // WHY THE LAST SUB-SOLVE ENDED, in its own words, for the message of
    // a parent exit that a failed sub-solve decides.
    // THE PHASE'S STALL WINDOW (in place of a fixed budget): the
    // phase is cut only when its best parent h has not fallen by at least 10% over the last
    // `advanced.restoration_stall_factorizations` factorizations (on the active-set kernel its
    // minor iterations, restoration_work) and at least five passes,
    // counted within the current run (a regularized restart starts a fresh window; the running
    // best is kept across runs).
    // The caller's `common.max_factorizations` stays the hard cap.
    ph.phase_work_entry = detail::restoration_work(st.record.out.counters, kernel_alone());
    // The radius the last sub-solve of the phase ended with.
    // Over every run of this entry (a restart, an escape, the all-rows attempt).
    if (!continuation) {
        st.restoration.least_point = {};
    }
    ph.rs = run_phase(st, nlp_assembly, ph, *ph.feasibility, ph.ropts.common.max_iterations,
                      ph.regularize_on_failure);

    fold_phase(st.record, ph.rs, *ph.feasibility);

    // THE REGULARIZED RESTART (kModelThenRegularized). The first sub-solve
    // stopped at its first failed subproblem: the phase continues FROM THAT POINT on
    // the regularized model -- a fresh wrapper built there (its sigmas and slacks read at
    // that point, so its start is again feasible with objective h), with what is left of
    // the phase's budget. One full evaluation, counted. A point the model cannot be
    // measured at keeps the first sub-solve's own exit, which the arms below read as they
    // read any numerical_error sub-solve. A consumer stop taken inside the first sub-solve
    // (its switch row included) is honoured here: no restart, the latch's exit below.
    ph.phase_wrapper = &*ph.feasibility;
    restart_regularized(st, nlp_assembly, ph);
    // THE SECOND-ORDER CERTIFICATE
    // (detail/sqp/globalization/second_order_certificate.h, whose note and the design note
    // docs/notes/2026-12-ainf-second-order-certificate.md are the argument). kInfeasible
    // with StopReason::kNone says that the point is STATIONARY for the violation h, to the
    // tolerance, and that this check did not refute it; never that h has a local minimum there. The
    // first-order gate alone also passes saddles and maxima of h (FLETCHER, LOOTSMA, HS88, HS92
    // ended at such points). ORDER: the certificate-claim test runs FIRST, and the check runs only
    // at a point that passes it.
    // Its outcomes: PASSED (exact second derivatives, exhaustive, to the stated tolerance; or a
    // critical cone {0} in either mode, a first-order fact) keeps the verdict; REFUTED (exact: a
    // lower h found by evaluation along a straight line or a curved path; differenced: a
    // strictly lower point verified within the local radius at three shrinking scales) restarts the
    // phase from the lower point, at most `advanced.max_restoration_escapes` times per entry, past
    // which (or when the lower point cannot be evaluated) the exit is that of a failed restoration,
    // kNumericalError, with StopReason::kRestorationSecondOrderRefuted; LIMITED keeps it as a
    // first-order one and says so (SolveResult::infeasibility_second_order, and the message's
    // detail), unless it is limited because the multipliers are not stationary over the rows
    // violated or active at the point: "infeasible" says that the point is stationary, so there is
    // no word (StopReason::kRestorationNoClaim). NO WORD WITHOUT THE CHECK: a work, time or stop
    // limit, in force when the check is due or arriving inside it, is that limit's exit; a check,
    // or the rounding test after it, that cannot evaluate the model ends the solve kNumericalError
    // with StopReason::kEvaluationFailure. Every factorization it performs is in `factorizations`
    // and counts against max_factorizations. A solve that never reaches the event moves not one
    // counter or evaluation. Asked before the verdict's other tests, the slope against the
    // violation left among them: at a point which those refuse, a lower one found here still leads
    // on.
    ph.reading = read_phase(st, seam, ph);
    ph.escapes_this_entry = continuation ? st.restoration.escapes_carry : 0;
    check_restored_point(st, mj, seam, nlp_assembly, iter, ph);
    // A STOP CUT THE PHASE SHORT: the sub-solve itself ended
    // kInterrupted, from a callback's kStop forwarded into it or from the forwarded
    // token (an interrupt with no callback latch is the token's). This solve then
    // ends at the point restoration was entered from, never resumes, and the phase
    // earned no verdict. A stop that did NOT end the sub-solve -- one returned on its
    // converged terminal row -- leaves the phase's own convergence standing
    // (converged beats stop), but no verdict of infeasibility is given under it: the
    // second-order check is due, and ends the solve with the stop. On the other
    // exits below it is a no-op, and on a resume the latch ends the solve at the
    // restored point at the next boundary.
    //
    // THE SUB-SOLVE'S OWN LABEL DECIDES (G7, the depth-0 rule): when the token
    // ended it, an answer the callback gave on its token-stopped terminal row
    // (which latched this driver through the forwarder) relabels nothing, so no
    // best is returned either (the exits read `token_exit` first), exactly as
    // the same answer on this driver's own token-stopped row is a no-op.
    if (ph.rs.status == SolveStatus::kInterrupted &&
        (!st.limits.interrupted || ph.sub_reason == StopReason::kStopRequested)) {
        st.limits.interrupted = true;
        st.limits.token_interrupt = true;
    }
    ph.stopped_in_recovery = ph.rs.status == SolveStatus::kInterrupted && ph.entry_stash.valid;
    // The latch a converged phase's own terminal row raised belongs to the phase.
    ph.latch_is_phase_terminal_stop =
        st.limits.interrupted && ph.rs.status == SolveStatus::kOptimal;
    ph.rs_lambda_e = std::move(ph.reading.lambda_e);
    ph.x_r = std::move(ph.reading.x);
    ph.ev_r = std::move(ph.reading.ev);
    ph.kkt_r = std::move(ph.reading.kkt);
    ph.entry_gates = mj.feasibility_gates();

    // THE LEAST POINT, READ. The phase can end at a point worse than one of its iterates. That one
    // is resumed from where it is feasible, and else reported by an exit that claims nothing.
    // "Least" is in the feasibility that the solve reports and the convergence test reads: the
    // largest violation over every row, in the caller's units. The sum of the violations is the
    // phase's direction of search only. Empty where it is the phase's end or the entry point, which
    // have their own exits, and where a value is missing there.
    const auto same = [](const Vec &a, const Vec &b) {
        return a.size() == b.size() && (a.array() == b.array()).all();
    };
    ph.least_unread = st.restoration.least_point.x.size() == seam.n() &&
                      !same(st.restoration.least_point.x, ph.x_r) &&
                      !same(st.restoration.least_point.x, st.iterate.x);
    // FEASIBLE: it takes the end's place here, before the resume test, so that the solve goes on
    // from it, whatever the phase would have said about its end. Where it cannot (the objective,
    // its gradient or the Jacobian missing there, or the scaled measure), no infeasible verdict
    // follows either: a feasible point has then been held (judge_, on every solve that has one).
    if (!ph.stopped_in_recovery &&
        st.restoration.least_point.miss <= opts_.common.feasibility_tol &&
        !(ph.x_r.allFinite() && ph.kkt_r.finite &&
          feasibility_at(st, mj, seam, ph.x_r, ph.ev_r, ph.kkt_r)
              .within(opts_.common.feasibility_tol))) {
        measure_least_point(st, mj, seam, ph);
        if (ph.least && ph.least->gates.within(opts_.common.feasibility_tol)) {
            ph.x_r = std::move(ph.least->x);
            ph.ev_r = std::move(ph.least->ev);
            ph.kkt_r = std::move(ph.least->kkt);
            ph.least.reset();
        }
    }
    if (!ph.x_r.allFinite() || !ph.kkt_r.finite) {
        return leave_unusable_point(st, mj, seam, ph, iter);
    }
    ph.h_r = constraint_violation_l1(ph.ev_r);
    // THE CONVERGENCE TEST'S FEASIBILITY GATES at the restored point and at the entry point:
    // the engine inf-norm and, on a scaled solve, the caller-unit one. The retained-rows
    // retry and the no-worse exit compare them gate by gate, in every active unit system.
    ph.gates_r = feasibility_at(st, mj, seam, ph.x_r, ph.ev_r, ph.kkt_r);

    // THE RETAINED ROWS ARE NOT THE PROBLEM. A reduced-basis phase restores the retained rows
    // only, and the dropped rows are dependent on them only to first order at the split point:
    // a phase that drives the retained rows to zero can leave the dropped ones worse than at
    // entry (LEWISPOL: 9 rows in 6 variables, the retained 6 restored exactly, the full l1
    // violation 27 -> 35, a no-claim exit at the worse point). Measured on every row -- the
    // convergence test's own inf-norm, `kkt_r` -- a restored point no better than the entry is
    // no restoration. Nor is one that leaves a DROPPED row off, however much the rest gained: the
    // phase never priced that row, so it has nothing to say about it, and the exits below would
    // end the solve there, or resume it on a reduced violation, with that row still violated
    // (LEWISPOL from a moved start: the retained rows met, dropped rows off by 2). In both cases
    // the phase is run once more over EVERY row, with what is left of the budget; the retry is the
    // same entry (not counted twice). Not after a stop or a limit, which end the phase on their
    // own terms.
    // ONCE, FROM ONE OF TWO POINTS: from the point the phase reached where it would have claimed
    // there (go_on_over_every_row) or where that point is better than the entry; else from the
    // entry.
    ph.iterations_left =
        iter + 1 + st.record.out.counters.restoration_iters < st.limits.eff_max_iter;
    const bool better_than_entry =
        ph.gates_r.improves_on(ph.entry_gates, opts_.common.feasibility_tol);
    // In the caller's units; 0 where the phase carried every row.
    ph.dropped_row_violated = largest_violation_of_dropped_rows(st, seam, ph.resto_rows, ph.ev_r) >
                              opts_.common.feasibility_tol;
    if (ph.resto_rows && !ph.stopped_in_recovery && !ph.latch_is_phase_terminal_stop &&
        ph.rs.status != SolveStatus::kInterrupted && ph.rs.status != SolveStatus::kTimeLimit &&
        !(ph.rs.status == SolveStatus::kWorkLimit && !ph.phase_stalled) &&
        !ph.gates_r.within(opts_.common.feasibility_tol) &&
        (ph.go_on_over_every_row || ph.dropped_row_violated || !better_than_entry) &&
        ph.iterations_left) {
        return run_over_every_row(st, mj, seam, nlp_assembly, iter, ph, better_than_entry);
    }

    // THE RESUME TEST READS THE CONVERGENCE TEST'S FEASIBILITY MEASURE:
    // `gates_r`, the inf-norm over rows AND box that `mj.converged` gates on,
    // at the same `feas_tol`, on a scaled solve in both unit systems. The phase resumes exactly
    // when the solve's own convergence test would call the restored point feasible. Earlier it read
    // the l1 sum `h_r + box`, which with many rows refused points that test calls feasible. `h_r`
    // stays the rows' l1 measure for the funnel and the excursion record; the box is read too, by
    // the inf-norm (SAWPATH at h = 0, 3.56 outside its box).
    //
    // THE SUFFICIENT-REDUCTION RESUME (SqpOptions::
    // restoration_resume_reduction): the phase also hands back a point whose
    // violation it cut to that fraction of the entry's -- the funnel/filter
    // restoration exit (KLV Sec. 3; Waechter-Biegler 2006 Sec. 3.3), not
    // feasibility. Only from a sub-solve that certifies nothing: a certifying
    // kOptimal keeps its certificate, and a stopped or budget-spent sub-solve
    // its own exit. The box must hold as it does for the feasible resume.
    const double box_r = box_violation_l1(ph.x_r, seam.lower(), seam.upper());
    const bool feasible_resume = ph.gates_r.within(opts_.common.feasibility_tol);
    // The claim's measure (feasibility_over_retained_rows, below). Read here too, so "certifies
    // nothing" means one thing in both places.
    const double priced_feasibility =
        feasibility_over_retained_rows(st, mj, seam, ph, ph.rs_lambda_e, ph.x_r, ph.ev_r, ph.kkt_r);
    ph.optimal_claims =
        priced_feasibility > kCertificateViolationMargin * opts_.common.feasibility_tol;
    const bool reduction_resume =
        opts_.advanced.restoration_resume_reduction > 0.0 && !feasible_resume &&
        box_r <= opts_.common.feasibility_tol &&
        ph.h_r <= opts_.advanced.restoration_resume_reduction * ph.excursion_h_in &&
        (ph.rs.status == SolveStatus::kNumericalError || ph.rs.status == SolveStatus::kStalled ||
         (ph.rs.status == SolveStatus::kWorkLimit && ph.phase_stalled) ||
         (ph.rs.status == SolveStatus::kOptimal && !ph.optimal_claims));
    // WITHOUT THE OBJECTIVE only an infeasible verdict, or the second-order check's refutation of
    // one, can use this point: both are statements about the constraints, which were measured.
    // (Where the infeasible word is withheld, the exit below reports the entry point.)
    // Every other outcome goes on from the point or reports it as an iterate, and takes the exit of
    // a point that cannot be measured.
    if (!objective_finite(ph.ev_r) &&
        !(ph.rs.status == SolveStatus::kOptimal && ph.optimal_claims && !feasible_resume)) {
        return leave_unusable_point(st, mj, seam, ph, iter);
    }
    // A STOPPED PHASE NEVER RESUMES: the solve ends at the entry point
    // through the not-feasible-enough exit below, with the phase's verdict computed
    // as usual and the entry point put back before it returns.
    if ((feasible_resume || reduction_resume) && !ph.stopped_in_recovery) {
        return resume_at_restored_point(st, iter, ph, reduction_resume);
    }

    return leave_phase_without_resume(st, mj, seam, nlp_assembly, iter, ph);
}

std::optional<SqpSolverImpl::RestorationOutcome>
SqpSolverImpl::check_restoration_allowed(SolveState &st, const MajorState &mj, Index iter,
                                         Index spent, bool all_rows) {
    // THE ENTRY RULE (SqpOptions::max_restoration_entries). A first
    // request is serviced. A later one is serviced only below the cap AND only when
    // the main loop has accepted a step since the previous resume: a request from
    // the very point the last phase handed back, with nothing done there, would
    // restore a point the phase has just restored, so it is refused as the
    // once-per-solve rule refused every second request.
    const bool entry_admissible = detail::restoration_entry_admissible(
        st.restoration.entries, opts_.advanced.max_restoration_entries,
        st.record.out.counters.steps_accepted, st.restoration.accepted_at_resume);
    // THE ALL-ROWS ATTEMPT IS THE SAME ENTRY, NOT A SECOND ONE: it was
    // already admitted, counted and announced by the retained-rows attempt that called for it.
    const bool continuation = all_rows;
    if (!continuation && (!allow_restoration_ || !entry_admissible)) {
        emit_message([&] {
            MessageTraceEvent m = make_sqp_message(MessageKind::kRestorationRefused, iter);
            m.s = !allow_restoration_ ? "nested" : "entry_rule";
            return m;
        });
        // The nested case (a restoration solve raising its own
        // request) and the entry cap take the SAME exit,
        // for the same reason: there is a restoration request and
        // no admissible way to service it. counters.
        // restoration_iters tells the two apart (0 for the nested
        // case, nonzero for the cap).
        //
        // SPELLED kNumericalError, NEVER kInfeasible:
        // nothing was measured about the model, and the point may well be
        // feasible (DALLASM at h = 3.6e-13, SAWPATH at h = 0).
        // kInfeasible is the certified arm's alone. kStalled is not used: a refusal is a
        // failed restoration (kRestorationRefused), not a stall.
        set_restoration_exit(st.restoration, SolveStatus::kNumericalError,
                             StopReason::kRestorationRefused);
        st.restoration.kkt = mj.kkt;
        st.restoration.f = st.iterate.ev.f;
        return RestorationOutcome::kRefused;
    }
    if (spent >= st.limits.eff_max_iter) {
        emit_message([&] {
            MessageTraceEvent m = make_sqp_message(MessageKind::kRestorationRefused, iter);
            m.s = "budget";
            return m;
        });
        // No budget left to restore with. This is a BUDGET
        // outcome, not an infeasibility one, and is reported as
        // such rather than borrowing the verdict the phase never
        // got to render.
        set_restoration_exit(st.restoration, SolveStatus::kIterationLimit, StopReason::kNone);
        st.restoration.kkt = mj.kkt;
        st.restoration.f = st.iterate.ev.f;
        return RestorationOutcome::kRefused;
    }
    return std::nullopt;
}

// The restoration exit's verdict, reason and detail, set together.
void SqpSolverImpl::set_restoration_exit(RestorationState &restoration, SolveStatus status,
                                         StopReason reason, std::string detail) {
    restoration.status = status;
    restoration.reason = reason;
    restoration.detail = std::move(detail);
}

void SqpSolverImpl::emit_restoration_exit(RestorationState &restoration, Index iter,
                                          const char *exit_s, std::optional<double> violation) {
    restoration.entry_open = false;
    emit_message([&] {
        MessageTraceEvent m = make_sqp_message(MessageKind::kRestorationExited, iter);
        m.s = exit_s;
        m.a = violation;
        m.b = opts_.common.feasibility_tol;
        m.severity = std::string_view(exit_s) == "resumed" ? MessageSeverity::kNotice
                                                           : MessageSeverity::kWarning;
        return m;
    });
}

const Vec *SqpSolverImpl::pick_phase_start(SolveState &st, MajorState &mj, AssemblyEvalSeam &seam,
                                           const RestorationCandidate &cand, NlpEval &resto_ev) {
    // THE START, ADOPTED ONLY ON MEASURED EVIDENCE: the phase starts
    // at an offered candidate iff h THERE is below h at the entry, both read
    // off the CALLER-scale bundles the wrapper is built from (header note).
    const Vec *x_start = &st.iterate.x;
    if (cand.continue_from != nullptr) {
        x_start = cand.x;
        resto_ev = *cand.continue_from;
        seam.to_caller_scale(resto_ev);
    } else if (cand.x != nullptr && cand.x->size() == st.iterate.x.size() && cand.x->allFinite()) {
        const double h_entry = constraint_violation_l1(resto_ev);
        NlpEval ev_cand;
        bool take = false;
        if (cand.values_ev == nullptr) {
            // UNMEASURED (the elastic route): the evaluation that
            // supplies h is the one the wrapper needs anyway, so the
            // guard costs one full eval whether or not it passes.
            ev_cand =
                trial_full(seam, *cand.x, st.iterate.lambda_e, st.iterate.lambda_i,
                           st.record.out.evaluation_errors, "at a restoration start candidate");
            ++st.record.out.counters.evals_full;
            seam.to_caller_scale(ev_cand);
            take = ev_cand.all_finite && jacobian_values_finite(ev_cand) &&
                   constraint_violation_l1(ev_cand) < h_entry;
        } else if (cand.values_ev->all_finite) {
            // MEASURED (a rejected trial): the guard reads a MAPPED COPY of
            // the trial's own values bundle -- no model query, so a refusal
            // HERE costs nothing at all.
            // THE FINITENESS SCREENS ARE TAKEN AT ENGINE SCALE HERE and after the map on
            // the arm above: `to_caller_scale` multiplies by POSITIVE FINITE factors, and
            // finiteness is invariant under those, so the two arms screen one predicate.
            NlpEval probe = *cand.values_ev;
            seam.to_caller_scale(probe);
            // AND THE MAP CANNOT MANUFACTURE A TAKE: the row factors are positive, so an
            // overflow there can only RAISE this probe's h, which the comparison refuses.
            if (constraint_violation_l1(probe) < h_entry) {
                // The values-only query already charged is UPGRADED in
                // place -- one query RECLASSIFIED, never a second one
                // charged (solver_counters.h's EVAL ECONOMICS exception).
                // A failure here leaves the bundle non-finite, which the screen
                // below refuses: counted here, for no rollback follows it -- once
                // per rejected trial, so not where the read for the quasi-Newton
                // pair has just failed at the same trial and was counted.
                std::string cand_failure;
                refresh_derivatives_at(seam, *cand.values_ev, *cand.x, cand_failure);
                if (!mj.trial_derivatives_counted) {
                    note_derivative_failure(st.record.out.evaluation_errors, *cand.values_ev,
                                            cand_failure, "at a restoration start candidate");
                }
                ++st.record.out.counters.evals_full;
                --st.record.out.counters.diagnostics.evals_values;
                // Charged even if the finiteness screen below then refuses:
                // the query really did fetch the derivatives.
                if (cand.values_ev->all_finite && jacobian_values_finite(*cand.values_ev)) {
                    ev_cand = std::move(*cand.values_ev);
                    seam.to_caller_scale(ev_cand);
                    take = true;
                }
            }
        }
        if (take) {
            x_start = cand.x;
            resto_ev = std::move(ev_cand);
            // THE FLAG IS WRITTEN ON THE ROW, NOT ON `history.back()`:
            // every request site now pushes AFTER
            // this call, so the row carries its final value.
            //
            // Writing it to the ALREADY-PUSHED row left the emitted
            // `sqp.major` line stale by one field.
            mj.row.restoration_seed_used = true;
        }
    }
    return x_start;
}

void SqpSolverImpl::set_phase_options(SolveState &st, NlpModelAssembly &nlp_assembly,
                                      const RestorationCandidate &cand, Index spent,
                                      RestorationPhase &ph) {
    ph.ropts = opts_;
    // Carry the parent's choice across the phase's overrides of the QP options.
    ph.ropts.experimental.set("sqp.active_set_kernel", kernel_alone());
    // THE PHASE READS ITS WRAPPER'S BOX UNDER THIS SOLVE'S ASSEMBLY THRESHOLD:
    // the wrapper repeats `nlp_assembly.model()`'s box, which the assembly read under its own
    // threshold -- the solve's common.infinite_bound, or +inf on a column-scaled
    // solve, whose model is already read -- so the sub-solve's assembly reads it the
    // same way.
    ph.ropts.common.infinite_bound = nlp_assembly.infinite_bound();
    // AND THE SUB-SOLVE RUNS UNSCALED, alongside the return_best and
    // qp_mode forcings just below and for the same kind of reason: the
    // restoration problem is a DIFFERENT problem (a feasibility one, in
    // augmented variables), the factors computed for this solve do not
    // describe it, and re-deriving factors for it would put a second,
    // independently-scaled space inside one solve for no measured gain.
    ph.ropts.row_scaling = false;
    // NOR DOES IT RE-SCALE ITS COLUMNS: on a column-scaled solve the
    // assembly it builds its feasibility model around is ALREADY the column-scaled
    // model, so its variables are the engine's; a second rule would scale them twice.
    ph.ropts.column_scaling = SqpColumnScaling::kOff;
    // The caller's strategy factory is NOT carried; the radius is.
    // See the header note's WHAT IS CARRIED IN.
    ph.ropts.advanced.make_strategy = {};
    // RETURN-BEST NEVER PROPAGATES TO THE RESTORATION SUB-SOLVE, even when the caller's own
    // solve has it on: the best point is the parent's, and the sub-solve exhausting its OWN
    // slice of the shared budget is deliberately still reported as kIterationLimit just below
    // (the "no budget left to restore with" exit, when spent >= opts_.max_iter, is the same
    // answer). Forcing this off keeps the sub-solve from returning its best iterate.
    //
    // THE PHASE REVERSES THIS: the phase hands back its best-h point on every non-optimal
    // exit (the shared order reads the wrapper's objective, the penalty h, the wrapper's own
    // feasibility being satisfied throughout), so the resume gates below read the best point
    // instead of wherever the phase stopped. The parent's best is still its own.
    ph.ropts.common.return_best = ReturnBest::kOnAnyNonOptimal;
    ph.ropts.advanced.equality_basis = false;
    // THE RESTORATION SUB-SOLVE RUNS THE WALK, WHATEVER THE CALLER'S
    // MODE IS, or the active-set kernel in the walk's place (use_active_set_kernel). Without this
    // line the copy above would carry `qp_mode`
    // in with everything else, so a kSsn caller would silently run
    // the semismooth kernel through the whole restoration phase --
    // flatly contradicting this header's own WHAT IS NOT ROUTED
    // THROUGH SSN note, which says the restoration sub-solve stays on
    // the walk UNCONDITIONALLY, and doing it on a wrapper model
    // (original plus slack variables, a subgradient-selector
    // objective) that no fixture in this repository has ever run that
    // kernel against. The note is the design; this is the
    // enforcement.
    //
    // MEASURED, not merely asserted: `rs.counters.ssn` is folded
    // below, so deleting this line MOVES a pinned number
    // (tests/sqp/test_sqp_solver.cpp's
    // RestorationStaysOnTheWalkUnderKSsn -- 131 SSN iterations and
    // 234 factorizations with the reset, 140 and 247 without it;
    // post-escaped-factorization-accumulation figures, matching the
    // test's pins).
    ph.ropts.qp_mode = QpMode::kWalk;
    // AND THE ELASTIC RUNG'S ENGINE WITH IT. The line above keeps the
    // SUBPROBLEM kernel off the sub-solve; this one keeps the RUNG's off it, by the same
    // argument and on the same wrapper model. `ropts = opts_` above copies the whole options
    // value, and the sub-driver's own walk route reaches the elastic ladder through its
    // kInfeasible consumer -- so without this line a parent at kTier would put the
    // interior-point kernel on restoration's elastic rungs, which is exactly the "simple
    // machinery only, unconditionally" rule the note above enforces for the kernel.
    //
    // NO PINNED NUMBER MOVES: at the shipped default both sides are kWalk, so this line is
    // inert there. `SqpSolverSsnMode.RestorationStaysOnTheWalkUnderKSsn` pins the line ABOVE
    // and is untouched by this one.
    ph.ropts.advanced.elastic_rung_engine = SqpElasticRungEngine::kWalk;
    // `ipqp_reseed_after_disproval` needs no such line: `ropts.qp_mode = kWalk`
    // above already makes its one site -- route 5b of the kIpqp arm -- unreachable here.
    // THE RADIUS IS CARRIED, BUT NOT BELOW THE RESTART VALUE.
    // Carrying it is the right default -- it is what the driver
    // currently trusts the model over. But when the request came
    // FROM the floor, the radius that arrives here is by
    // definition collapsed, and it is collapsed as evidence about
    // the OPTIMALITY model, which is not the model about to be
    // solved. Starting the feasibility problem there costs one
    // doubling per order of magnitude before it can move at all:
    // MEASURED on this file's own circle/line fixture in
    // refactorize mode, restoration entered at Delta = 1.16e-10
    // spent 35 majors where the same phase entered at Delta = 1
    // spends 4. The floor is the same one the resumed loop
    // restarts at, so the two rules agree.
    ph.ropts.trust_region_initial = std::isfinite(st.iterate.delta)
                                        ? std::max(st.iterate.delta, restoration_restart_radius())
                                        : opts_.trust_region_max;
    ph.ropts.trust_region_max = std::max(opts_.trust_region_max, ph.ropts.trust_region_initial);
    ph.phase_radius = ph.ropts.trust_region_initial;
    ph.ropts.trust_region_initial = std::min(ph.phase_radius, cand.radius_limit);
    // FROM THE EFFECTIVE CAP: a caller's
    // max_iterations bounds the whole solve, restoration included, so the
    // sub-driver gets what is left of the CALLER's ceiling and not what is left
    // of this engine's own option.
    ph.ropts.common.max_iterations = static_cast<int>(st.limits.eff_max_iter - spent);
}

double SqpSolverImpl::restoration_restart_radius() const {
    const double base = std::isfinite(opts_.trust_region_initial) ? opts_.trust_region_initial
                                                                  : opts_.trust_region_max;
    return std::max(opts_.trust_region_min, kRestoreRadiusFactor * base);
}

SqpResult SqpSolverImpl::run_phase(SolveState &st, NlpModelAssembly &nlp_assembly,
                                   RestorationPhase &ph, const RestorationModel &wrapper,
                                   int max_iter, bool stop_on_qp_failure) {
    SqpOptions phase_opts = ph.ropts;
    phase_opts.common.max_iterations = max_iter;
    // THE WORK AND TIME LIMITS BOUND THE WHOLE SOLVE, restoration included, on
    // the iteration cap's terms: the sub-solve gets what is left of each.
    if (opts_.common.max_factorizations) {
        phase_opts.common.max_factorizations = std::max<Index>(
            0, *opts_.common.max_factorizations - st.record.out.counters.factorizations);
    }
    if (opts_.common.time_limit_seconds) {
        const double spent_s = seconds_since(st.limits.limit_clock_start);
        phase_opts.common.time_limit_seconds = std::max(*opts_.common.time_limit_seconds - spent_s,
                                                        std::numeric_limits<double>::min());
    }
    // WHICH JUDGE THE PHASE HAS (restoration.h). On the kernel alone the violation itself
    // judges, in place of the funnel, its width and its feasibility steps.
    const bool by_violation = kernel_alone();
    if (by_violation) {
        phase_opts.advanced.make_strategy = [] {
            return std::make_unique<detail::RestorationViolationStrategy>();
        };
    }
    SqpSolverImpl sub(phase_opts, SqpSolverImpl::RestorationSubDriverTag{});
    sub.phase_.by_violation = by_violation;
    sub.phase_.stop_on_qp_failure = stop_on_qp_failure;
    sub.phase_.wrapper = &wrapper;
    sub.phase_.rows = ph.resto_rows ? &*ph.resto_rows : nullptr;
    sub.phase_.least_point = &st.restoration.least_point;
    sub.phase_.stall = &ph.phase_stall;
    sub.phase_.stall_offset =
        detail::restoration_work(st.record.out.counters, kernel_alone()) - ph.phase_work_entry;
    // THE PHASE'S QPs ARE LEDGERED: the prefix carries this solve's entry, the phase run within
    // it (a regularized restart is a second run) and this driver's lifetime run count, so
    // labels stay unique across runs, entries and solves.
    if (ph.phase_run > 0) {
        ph.phase_stall.new_run(); // a restart starts a fresh window; the best stays
    }
    ++ph.phase_run;
    ++restoration_phase_runs_;
    if (ledger_ != nullptr) {
        sub.attach_ledger(ledger_, fmt::format("{}_resto{}_{}_{}", label_prefix_,
                                               st.record.out.counters.restoration_entries,
                                               ph.phase_run, restoration_phase_runs_));
    }
    // THE PHASE'S QP DUMPS carry this driver's id.
    sub.dump_solver_id_ = dump_solver_id_;
    sub.engine_->set_dump(qp_dump_config(phase_opts, dump_solver_id_));
    // THE CALLER STEP LIMIT holds on the phase's x-block, in the parent's column units.
    sub.phase_.step_limit_block = ph.resto_base->n();
    sub.phase_.step_limit_factors = column_units_;
    sub.phase_.column_units = column_units_;
    // THE SUB-SOLVE'S OWN QN INSTANCE acts on the wrapper's x-block only:
    // its slack columns carry no curvature.
    if (ph.ropts.hessian_mode == SqpHessianMode::kLbfgsDamped) {
        sub.phase_.qn_vars = ph.resto_base->n();
    }
    // A SLACK IS AT ITS BOUND ONLY WHILE ITS ROW IS INSIDE feas_tol. The sub-driver's
    // convergence test reads bound activity per variable: feas_tol on the x-block, feas_tol /
    // sigma on each slack column, whose units are violation / sigma. With the bare feas_tol a
    // row missing by up to sigma * feas_tol read as bound-active, `z` absorbed the slack's
    // objective coefficient, and the sub-solve converged at its major 0 with zero multipliers
    // -- a "stationary point of h" at which h's own descent direction was untouched (ACOPR57
    // under a QN arm, h_inf 7.3e-6, certified kInfeasible on a feasible problem). Now a row
    // violated beyond feas_tol keeps its slack free, so a converged sub-solve prices it with
    // the full subgradient selector (|lambda| = 1 to within kkt_tol / sigma). The x-block's
    // tolerance is unchanged, so a sub-solve whose slacks never sit in (feas_tol / sigma,
    // feas_tol] measures exactly what it measured before.
    sub.phase_.bound_tol = wrapper.bound_activity_tolerance(opts_.common.feasibility_tol);
    // THE ONE SINK, SHARED SEQUENTIALLY: the
    // sub-solve's own `sqp.solve` pair, rows and tier events land in the
    // same stream, told apart by the sink-owned `depth`.
    sub.trace_statistics_ = trace_statistics_;
    sub.attach_trace(ipqp_trace_);
    // THE CALLBACK IS FORWARDED, NOT COPIED. The sub-driver runs
    // its own history and its own `push_history`, so its rows reach the
    // caller's callback through this lambda, which does the two things a
    // nested solve's events need and the sub-driver cannot do for itself:
    //
    //   * it stamps the NESTING DEPTH -- one deeper than whatever arrived, so
    //     the rule composes if a nested solve ever nests again;
    //   * it re-reads the clock against THIS driver's public entry, so
    //     `elapsed_seconds` is one measurement across the whole solve rather
    //     than restarting at the sub-solve's own entry;
    //   * and it LATCHES a kStop on the PARENT as well as returning it, so a
    //     stop taken inside restoration ends the outer solve too -- whether
    //     that phase comes back kResumed (the loop's next major reads the
    //     latch at its exit conjunction) or kExited (the sub-solve's own
    //     kInterrupted arrives in decide_restoration_status).
    //
    // AND THE PAYLOAD MASK TRAVELS WITH IT, as the second argument
    // below: the sub-driver prepares a depth-1 event's payload for the SAME
    // consumer this driver has, so it must prepare exactly what that consumer
    // declared. Forwarding the callable alone would make a scalars-only
    // consumer pay the full payload on every restoration major.
    //
    // AND IT KEEPS TRAVELLING.
    // The argument below is ONE COPY, taken at entry, and a mask the consumer
    // CHANGES from inside a depth-1 callback would otherwise never reach the
    // sub-driver: the sub would go on preparing the old payload and handing it
    // to the new callable, which contradicts the next-event rule both setters
    // advertise. `restoration_sub_` below makes the parent's apply point push
    // the new mask down, so a widening or a narrowing made at depth 1 takes
    // effect at the NEXT depth-1 event, exactly as it does at depth 0.
    //
    // THE CALLABLE NEEDS NO SUCH PUSH, and that is why only the mask is
    // pushed: the forwarder dispatches through THIS driver's
    // `invoke_iteration_callback`, which reads `iteration_callback_` at the
    // moment of the call, so a replacement callable is already live at the
    // next depth-1 event.
    // UNDER CallbackScope::kTopLevel NO FORWARDER IS INSTALLED: the sub-driver
    // then has no callback at all and prepares no event snapshot, and since a
    // callback that only returns kContinue cannot move the trajectory, the
    // sub-solve is bitwise the one a forwarded run performs. (A kStop
    // returned at depth 0 latches on this driver, not through the sub-solve.)
    if (iteration_callback_ && iteration_scope_ == CallbackScope::kIncludeRestoration) {
        sub.set_iteration_callback(
            [this, &st](const IterationEvent &e) {
                // THE COLUMN LAYER'S MAP: on a column-scaled solve the
                // feasibility problem's first n variables are the engine's x~, so
                // the sub-solve's own rows (its depth 0) go out with x = d x~ and
                // z = z~ / d there -- caller units, as at depth 0. The slack
                // entries and the multipliers carry no column factor.
                const Vec *d = this->column_units_;
                const Index sub_depth = e.sqp ? e.sqp->depth : 0;
                const bool map = d != nullptr && sub_depth == 0;
                const Index nd = map ? d->size() : 0;
                // x = d x~ and the three bound-price views / d, first n entries.
                auto mapped = [&](const Eigen::Ref<const Vec> &v, bool times, Vec &out) {
                    if (!map || v.size() < nd) {
                        return false;
                    }
                    out = v;
                    if (times) {
                        out.head(nd).array() *= d->array();
                    } else {
                        out.head(nd).array() /= d->array();
                    }
                    return true;
                };
                Vec x_caller, z_caller, zl_caller, zu_caller;
                const bool map_x = mapped(e.x, true, x_caller);
                const bool map_z = mapped(e.z, false, z_caller);
                const bool map_zl = mapped(e.z_lower, false, zl_caller);
                const bool map_zu = mapped(e.z_upper, false, zu_caller);
                std::optional<SqpIterationInfo> info = e.sqp;
                if (info) {
                    info->depth = sub_depth + 1;
                }
                const IterationEvent nested{
                    .iteration = e.iteration,
                    .event_index = this->event_count_++,
                    .recovering = true,
                    .f = e.f,
                    .stationarity = e.stationarity,
                    .feasibility = e.feasibility,
                    .complementarity = e.complementarity,
                    .step_norm = e.step_norm,
                    .elapsed_seconds = std::chrono::duration<double>(
                                           std::chrono::steady_clock::now() - this->entry_time_)
                                           .count(),
                    .x = map_x ? Eigen::Ref<const Vec>(x_caller) : e.x,
                    .lambda = e.lambda,
                    .z = map_z ? Eigen::Ref<const Vec>(z_caller) : e.z,
                    .g = e.g,
                    .row_violation = e.row_violation,
                    .z_lower = map_zl ? Eigen::Ref<const Vec>(zl_caller) : e.z_lower,
                    .z_upper = map_zu ? Eigen::Ref<const Vec>(zu_caller) : e.z_upper,
                    .ipm = e.ipm,
                    .sqp = info,
                };
                // THROUGH THE GUARDED ENTRY, so that a
                // callback clearing itself from inside a DEPTH-1 event is deferred
                // exactly as it is at depth 0.
                const CallbackAction action = this->invoke_iteration_callback(nested);
                if (action != CallbackAction::kContinue) {
                    st.limits.interrupted = true;
                    st.limits.stop_return_best = action == CallbackAction::kStopReturnBest;
                }
                return action;
            },
            iteration_payload_);
    }
    // THE ACTIVE SUB-DRIVER, PUBLISHED FOR EXACTLY THE DURATION OF ITS SOLVE.
    // Non-owning, and cleared by the guard's destructor on
    // every exit including a throw out of the sub-solve -- a callback that
    // throws out of a depth-1 event unwinds through here, and a dangling
    // pointer to a destroyed sub-driver would be read by the next apply point.
    restoration_sub_ = &sub;
    const OnExit active_sub_guard{[this] { restoration_sub_ = nullptr; }};
    // THE TOKEN TRAVELS INTO THE SUB-SOLVE: it polls it at its own
    // boundaries and returns kInterrupted, which the stop-in-recovery handling in enter_restoration
    // turns into this solve's stop at the restoration-entry point.
    SolveBudget sub_budget;
    sub_budget.stop = st.limits.stop_token;
    SqpResult phase_result;
#ifdef HVEN_TESTING
    // The answer guard's source seam tells the sub-driver's answers apart (ladder_testing.h).
    struct SubDriverDepth {
        SubDriverDepth() { ++detail::testing::SqpLadderSeam::sub_driver_depth; }
        ~SubDriverDepth() { --detail::testing::SqpLadderSeam::sub_driver_depth; }
    } const seam_sub_driver_depth;
#endif
    // THE PHASE'S ASSEMBLY takes the patterns the wrapper declares. Over a model that declares
    // none it evaluates the wrapper at its own start point, a point this solve reached. A model
    // that throws there is no worse than one that returns NaN there: the patterns are the
    // parent's, extended, and the sub-solve's own evaluations meet the failure where it
    // matters.
    const auto phase_patterns = [&](SpMatRM &hess, SpMatRM &jac_e, SpMatRM &jac_i) {
        const Index nx = nlp_assembly.model().n();
        SpMatRM parent_jac_e = laid_pattern(nlp_assembly, nlp_assembly.equality_jacobian_claims(),
                                            nx, nlp_assembly.model().me());
        if (ph.resto_rows) {
            parent_jac_e = ph.resto_rows->restrict(parent_jac_e);
        }
        wrapper.augment_patterns(
            laid_pattern(nlp_assembly, nlp_assembly.hessian_claims(), 0, nx), parent_jac_e,
            laid_pattern(nlp_assembly, nlp_assembly.inequality_jacobian_claims(),
                         nx + nlp_assembly.model().me(), nlp_assembly.model().mi()),
            hess, jac_e, jac_i);
        if (!wrapper.has_hessian()) {
            hess.setZero();
        }
    };
    try {
        require_declared_box(wrapper);
        // The model-taking solve()'s clock: the lay is the phase's work.
        const auto phase_entry = std::chrono::steady_clock::now();
        NlpModelAssembly phase_assembly{borrow_model(wrapper), phase_opts.common.infinite_bound,
                                        phase_patterns};
        phase_result =
            sub.solve_from_entry(phase_assembly, wrapper.start_point(), sub_budget, phase_entry);
    } catch (...) {
        // THE WORK THE SUB-SOLVE HAD DONE WHEN IT THREW is this solve's, folded exactly as a
        // returned phase's is: the sub-solve's own unwinding kept its partial result
        // (record_interrupted_solve), and the entry's exception then closes the entry's
        // trace. Nothing here may throw over the exception in flight.
        try {
            inner_failures_.fold(sub.inner_failures());
            fold_elastic_stop_counts(sub);
            keep_kernel_counts(sub);
            fold_phase(st.record, sub.take_interrupted_result(), wrapper);
        } catch (...) {
        }
        throw;
    }
    ph.sub_reason = sub.last_stop_reason();
    ph.sub_detail = sub.last_stop_detail();
    ph.phase_end_radius = sub.finished_radius_;
    inner_failures_.fold(sub.inner_failures());
    fold_elastic_stop_counts(sub);
    keep_kernel_counts(sub);
    ph.phase_stalled = phase_result.status == SolveStatus::kWorkLimit && sub.phase_.stall_fired;
    return phase_result;
}

void SqpSolverImpl::fold_phase(RecordState &record, const SqpResult &phase,
                               const RestorationModel &wrapper) {
    // EVERY WORK counter the sub-solve moved is folded in: the
    // work was spent (the SOC/elastic convention, ported). Its
    // majors are the ONE work quantity that gets its own field
    // rather than joining major_iters -- see SqpCounters.
    //
    // steps_accepted AND rejected_steps ARE DELIBERATELY NOT
    // FOLDED, and that is not an omission: they do not measure
    // work, they describe WHAT HAPPENED TO THE CALLER'S ITERATE
    // (how many times it moved, how many times the radius shrank
    // under it). The sub-solve's acceptances move a point in the
    // WRAPPER's variables, on a different objective; adding them
    // would make steps_accepted stop being "the number of times
    // x moved" -- which is exactly what SqpCounters promises and
    // what the major_iters identity there is written against.
    record.out.counters.restoration_iters += phase.counters.major_iters;
    record.out.counters.qp_minor_iters += phase.counters.qp_minor_iters;
    fold_walk_work(record.out.counters, phase.counters);
    record.row_work_base_minor += phase.counters.qp_minor_iters; // I19-1: not this row's work
    record.row_work_base_fact += phase.counters.factorizations;
    detail::fold_qp_inexact_counters(record.out.counters, phase.counters);
    detail::fold_qp_second_order_counters(record.out.counters, phase.counters);
    detail::accumulate_cycle_proof_counters(record.out.counters.diagnostics,
                                            phase.counters.diagnostics);
    {
        // The peak is a maximum, not a sum: the store's fold adds slots.
        const Index list_peak = std::max(
            detail::exp_slot(record.out.counters.diagnostics.experimental,
                             detail::kExpSlotSqpUnjudgedQpListPeak),
            detail::ExperimentalCounterAccess::slot(phase.counters.diagnostics.experimental,
                                                    detail::kExpSlotSqpUnjudgedQpListPeak));
        const Index peak = std::max(
            detail::exp_slot(record.out.counters.diagnostics.experimental,
                             detail::kExpSlotSqpBoxProjectionPeakChangeEps),
            detail::ExperimentalCounterAccess::slot(phase.counters.diagnostics.experimental,
                                                    detail::kExpSlotSqpBoxProjectionPeakChangeEps));
        record.out.counters.diagnostics.experimental += phase.counters.diagnostics.experimental;
        detail::exp_slot(record.out.counters.diagnostics.experimental,
                         detail::kExpSlotSqpBoxProjectionPeakChangeEps) = peak;
        detail::exp_slot(record.out.counters.diagnostics.experimental,
                         detail::kExpSlotSqpUnjudgedQpListPeak) = list_peak;
    }
    record.out.counters.dense_solve_residual_refusals +=
        phase.counters.dense_solve_residual_refusals;
    // THE SUBPROBLEM-EXIT GROUP'S WORK HALF FOLDS, on the
    // qp_minor_iters argument: all three count QP SOLVES, and the sub-solve's
    // subproblems are QP solves this solve caused. Its ROUTING half --
    // qp_failures_routed and qp_failures_in_a_row_peak -- does NOT fold, on
    // rejected_steps' argument two paragraphs above: those two describe what
    // happened to the CALLER's iterate, and a radius shrunk under the
    // feasibility wrapper's own point is not that.
    for (const auto field :
         {&SqpDiagnosticCounters::qp_maxiter_exits, &SqpDiagnosticCounters::qp_numerical_exits,
          &SqpDiagnosticCounters::qp_cap_retries, &SqpDiagnosticCounters::qp_retry_rung_shrink,
          &SqpDiagnosticCounters::qp_retry_rung_cold, &SqpDiagnosticCounters::qp_retry_rung_algebra,
          &SqpDiagnosticCounters::qp_retry_rung_regularization,
          &SqpDiagnosticCounters::qp_retry_replays,
          &SqpDiagnosticCounters::qp_failure_box_projections,
          &SqpDiagnosticCounters::trust_region_floor_exits,
          &SqpDiagnosticCounters::soc_qp_iteration_limits,
          &SqpDiagnosticCounters::qp_failure_steps_judged,
          &SqpDiagnosticCounters::qp_failure_steps_accepted,
          &SqpDiagnosticCounters::nonfinite_subproblems,
          &SqpDiagnosticCounters::nonfinite_box_projections}) {
        record.out.counters.diagnostics.*field += phase.counters.diagnostics.*field;
    }
    record.out.counters.nonfinite_step_rollbacks += phase.counters.nonfinite_step_rollbacks;
    record.out.counters.diagnostics.elastic_last_rung_fallbacks +=
        phase.counters.diagnostics.elastic_last_rung_fallbacks;
    // THE EXCURSION RECORD DOES NOT FOLD AND CANNOT: this sub-solve
    // runs with `allow_restoration_` false, so its own `restoration_entries` is
    // structurally 0 and its four absolutes are untouched defaults. Folding a
    // guaranteed zero would only suggest it might not be one -- the
    // full-step-mode counters' argument, a few lines below.
    record.out.counters.soc_steps += phase.counters.soc_steps;
    record.out.counters.diagnostics.soc_applied += phase.counters.diagnostics.soc_applied;
    record.out.counters.diagnostics.soc_qp_infeasible +=
        phase.counters.diagnostics.soc_qp_infeasible;
    record.out.counters.diagnostics.soc_rejected += phase.counters.diagnostics.soc_rejected;
    record.out.counters.elastic_activations += phase.counters.elastic_activations;
    record.out.counters.diagnostics.elastic_escalations +=
        phase.counters.diagnostics.elastic_escalations;
    // The fallback partition folds exactly as the two above do, so the identities stay
    // stated over a WHOLE solve. Today the five are identically zero here: restoration
    // runs at kWalk (`ropts.qp_mode`), which never reaches the certified fallback.
    for (const auto field : {&SqpDiagnosticCounters::elastic_from_ipqp_escape,
                             &SqpDiagnosticCounters::ipqp_suspicion_disproved,
                             &SqpDiagnosticCounters::ipqp_fallback_rung_b,
                             &SqpDiagnosticCounters::elastic_rho0_ceiling_hits,
                             &SqpDiagnosticCounters::elastic_floor_retries}) {
        record.out.counters.diagnostics.*field += phase.counters.diagnostics.*field;
    }
    // The VALUES-only counters ARE folded, exactly like every other
    // WORK counter above (qp_minor_iters, factorizations, ...):
    // the sub-solve's own solve_impl runs through the SAME three
    // call sites the values/full split exists for, so its
    // split is real work spent evaluating `feasibility`, not a
    // property of the WRAPPER's variables the way steps_accepted/
    // rejected_steps are (see the note just below for that
    // distinction).
    record.out.counters.evals_full += phase.counters.evals_full;
    record.out.counters.diagnostics.evals_values += phase.counters.diagnostics.evals_values;
    // AND THE REGULARIZED CURVATURE'S OWN READS OF h: values-only model
    // queries the wrapper made for mu at a point whose rows it did not have in hand.
    record.out.counters.diagnostics.evals_values += wrapper.curvature_residual_evals();
    // The crash-basis counters ARE folded, for the same reason
    // the values counters are and NOT for the reason the
    // full-step pair below is omitted. The sub-solve inherits
    // `crash_basis` from `opts_` like every other lever in ropts,
    // it is COLD by construction (a fresh 2-arg solve()), and its
    // own first subproblem therefore gets a crash basis of its
    // own -- real seeding work, on the feasibility wrapper's
    // geometry, that this solve caused. It is NOT identically
    // zero and folding a live quantity is the only honest option:
    // the restoration wrapper's slack columns start AT their own
    // lower bound of 0, so a restoration entered with the lever
    // on seeds every one of them.
    record.out.counters.diagnostics.crash_seeded_rows +=
        phase.counters.diagnostics.crash_seeded_rows;
    record.out.counters.diagnostics.crash_seeded_bounds +=
        phase.counters.diagnostics.crash_seeded_bounds;
    // The SSN counters ARE folded, and for the exact OPPOSITE of the
    // "identically zero, so folding it would only suggest it might not
    // be" argument the next paragraph makes about the warm-start
    // pair's counters. They are identically zero too --
    // `ropts.qp_mode` is reset to kWalk above, so the sub-solve has no
    // SSN kernel to run -- and folding them is what makes that reset
    // OBSERVABLE FROM OUTSIDE. THE SIGN-SWEEP PAIR IS ZERO FOR A DIFFERENT
    // REASON, because the sign sweep is NOT conditioned on qp_mode and
    // does run on this sub-solve: it is zero because the sub-solve is a
    // WALK solve, and an active-set price is non-negative by the walk's
    // own drop rule, so there is nothing to clamp. With the fold in place a kSsn solve
    // that entered restoration reports its main loop's SSN work and
    // nothing else, and any future change that let the mode leak back
    // in shows up here as a number instead of as silence. The fold
    // also keeps the aggregate honest against the factorization fold
    // above, which does NOT discriminate by kernel: without it,
    // restoration-nested SSN work would contribute factorizations that
    // `ssn_iters` denied, breaking sqp_solver_types.h's `ssn_iters <=
    // factorizations` in the direction that hides work.
    //
    // DELETING THIS LINE IS AN EQUIVALENT MUTANT, AND SAYING SO IS
    // NOT A HOLE IN THE TESTING -- it is the same statement as
    // "the reset above works", read from the other side. Because
    // `ropts.qp_mode` is kWalk, `phase.counters.ssn` is all-zero, so
    // removing this fold changes no observable of the SHIPPED
    // code. What it removes is a MEASUREMENT: it is only with this
    // fold present that letting the mode leak back in moves
    // `ssn_iters` (131 -> 140). The two mutations are therefore
    // not independent, and the one that matters -- deleting the
    // reset -- dies on this fixture with or without this line,
    // since the folded FACTORIZATIONS move too (234 -> 247).
    accumulate_ssn_counters(record.out.counters.diagnostics.ssn, phase.counters.diagnostics.ssn);
    // AND THE IPQP TIER'S, folded for exactly the same reason and
    // subject to exactly the same argument: `ropts.qp_mode` is kWalk,
    // so `phase.counters.ipqp` is all-zero (bar the two min-folded alpha
    // fields, which fold their +inf identity), and this line changes
    // no observable of the shipped code. What it preserves is the
    // MEASUREMENT: it is only with the fold present that letting the
    // mode leak back in would move the tier's counters.
    accumulate_ipqp_counters(record.out.counters.diagnostics.ipqp, phase.counters.diagnostics.ipqp);
    // THE CURVATURE-SOURCE GROUP folds: eval_hess calls are work this solve
    // caused, and the QN events are the sub-solve's own instance's.
    fold_restoration_qn_counters(record.out.counters, phase.counters);
    // The full-step-mode counters are deliberately absent from this
    // fold, and they are absent because they are IDENTICALLY ZERO
    // on the sub-solve: it runs the 2-arg solve() on a fresh
    // driver, which is cold by construction, and the full-step
    // mode never engages on a cold solve. Folding a guaranteed
    // zero would only suggest it might not be one.
    // THE PHASE'S CURVATURE SWITCHES fold as work: each is a sub-solve
    // stopped at its first failed subproblem to be restarted on the regularized model.
    record.out.counters.diagnostics.restoration_curvature_switches +=
        phase.counters.diagnostics.restoration_curvature_switches;
    // THE SUB-SOLVE'S REJECTED EVALUATIONS are this solve's: the
    // feasibility wrapper evaluated the caller's model at them.
    record.out.evaluation_errors.count += phase.evaluation_errors.count;
    if (!phase.evaluation_errors.last_message.empty()) {
        record.out.evaluation_errors.last_message = phase.evaluation_errors.last_message;
    }
}

void SqpSolverImpl::restart_regularized(SolveState &st, NlpModelAssembly &nlp_assembly,
                                        RestorationPhase &ph) {
    if (ph.regularize_on_failure && !st.limits.interrupted &&
        ph.rs.status != SolveStatus::kInterrupted && ph.rs.status != SolveStatus::kWorkLimit &&
        ph.rs.status != SolveStatus::kTimeLimit &&
        ph.rs.counters.diagnostics.restoration_curvature_switches > 0) {
        const Vec x_switch = ph.feasibility->original_x(ph.rs.x);
        const int left =
            ph.ropts.common.max_iterations - static_cast<int>(ph.rs.counters.major_iters);
        if (x_switch.allFinite() && left > 0) {
            NlpEval ev_switch;
            try {
                ev_switch = eval_nlp(*ph.resto_base, x_switch);
                note_nonfinite_values(st.record.out.evaluation_errors, ev_switch,
                                      "where the restoration phase was to restart");
            } catch (const EvaluationError &e) {
                // Un-evaluable: the first sub-solve's own exit stands.
                note_evaluation_error(st.record.out.evaluation_errors, e.what());
                ev_switch.all_finite = false;
            }
            ++st.record.out.counters.evals_full;
            if (ev_switch.all_finite && jacobian_values_finite(ev_switch)) {
                ph.regularized_restart.emplace(*ph.resto_base, x_switch, ev_switch, true,
                                               nlp_assembly.infinite_bound());
                ph.rs = run_phase(st, nlp_assembly, ph, *ph.regularized_restart, left, false);
                fold_phase(st.record, ph.rs, *ph.regularized_restart);
                ph.phase_wrapper = &*ph.regularized_restart;
            }
        }
    }
}

// THE PHASE'S READING: its prices over every model row (zero on the rows it did not
// carry, so J^T lambda and the certificate below are the phase's own), the restored point,
// its evaluation and its KKT measurement. Taken once per phase run.
//
// IN TWO PARTS. The phase never evaluates the objective, so the point it hands back can be one
// where the objective does not exist, and what it found out about the constraints is true
// there all the same: `kkt.finite` is the constraints' flag, and `ev` tells whether the
// objective was measured (objective_finite).
SqpSolverImpl::RestoredPointReading
SqpSolverImpl::read_phase(SolveState &st, AssemblyEvalSeam &seam, const RestorationPhase &ph) {
    RestoredPointReading r;
    r.lambda_e = detail::engine_rows(ph.rs).lambda_e;
    if (ph.resto_rows && detail::engine_rows(ph.rs).lambda_e.size() == ph.resto_rows->me()) {
        r.lambda_e = Vec::Zero(seam.me());
        for (std::size_t k = 0; k < st.subproblem.eqb.basis.retained().size(); ++k) {
            r.lambda_e(st.subproblem.eqb.basis.retained()[k]) =
                detail::engine_rows(ph.rs).lambda_e(static_cast<Index>(k));
        }
    }
    r.x = ph.phase_wrapper->original_x(ph.rs.x);
    // THE HAND-BACK'S BOX (v0.2.2): the phase's x-block box is this solve's box, and every
    // point the sub-solve commits is inside it exactly (THE TRIAL'S BOX in run_major), so
    // this moves nothing; it is the guarantee at the point the solve resumes from, counted
    // in sqp.box_projected_steps if it ever does move a coordinate.
    if (r.x.size() == seam.n() && r.x.allFinite() &&
        box_violation_l1(r.x, seam.lower(), seam.upper()) > 0.0) {
        r.x = r.x.cwiseMax(seam.lower()).cwiseMin(seam.upper());
        ++detail::exp_slot(st.record.out.counters.diagnostics.experimental,
                           detail::kExpSlotSqpBoxProjectedSteps);
    }
    if (!r.x.allFinite()) {
        return r;
    }
    PointReading point = read_rows_then_objective(seam, r.x, false, false);
    ++st.record.out.counters.evals_full;
    r.ev = std::move(point.ev);
    if (!point.failure.empty()) {
        r.failure = point.thrown
                        ? fmt::format("EvaluationError at the restored point: {}", point.failure)
                        : fmt::format("non-finite {} at the restored point", point.failure);
        note_evaluation_error(st.record.out.evaluation_errors,
                              point.thrown ? point.failure : r.failure);
    }
    r.kkt = evaluate_kkt_without_objective(seam, r.ev, r.x, r.lambda_e,
                                           detail::engine_rows(ph.rs).lambda_i,
                                           opts_.common.feasibility_tol);
    return r;
}

void SqpSolverImpl::check_restored_point(SolveState &st, MajorState &mj, AssemblyEvalSeam &seam,
                                         NlpModelAssembly &nlp_assembly, Index iter,
                                         RestorationPhase &ph) {
    // AFTER AN ESCAPE the phase starts again with half the distance, in the largest component, from
    // the refuted point to the lower one, so that its first step cannot reach the refuted point.
    // With the phase's own radius it can walk back up to that point and be refuted there until the
    // escapes are spent. This is a rule of experience and not a proof: the radius may grow, and
    // nothing keeps a later step from going back.
    const auto escape_radius = [&](const Vec &lower) {
        return std::max(0.5 * (lower - ph.reading.x).lpNorm<Eigen::Infinity>(),
                        opts_.trust_region_min);
    };
    while (ph.rs.status == SolveStatus::kOptimal && ph.reading.x.allFinite() &&
           ph.reading.kkt.finite &&
           feasibility_over_retained_rows(st, mj, seam, ph, ph.reading.lambda_e, ph.reading.x,
                                          ph.reading.ev, ph.reading.kkt) >
               kCertificateViolationMargin * opts_.common.feasibility_tol) {
        SqpCounters &c = st.record.out.counters;
        const double dropped =
            largest_violation_of_dropped_rows(st, seam, ph.resto_rows, ph.reading.ev);
        if (dropped > kCertificateViolationMargin * opts_.common.feasibility_tol) {
            ph.go_on_over_every_row = true;
            break;
        }
        const bool exact_hessian =
            opts_.hessian_mode == SqpHessianMode::kExact && ph.resto_base->has_hessian();
        // THE OUTCOME SPEAKS OF EVERY ROW. A pass over the retained rows does where every dropped
        // row holds to feasibility_tol: a satisfied row only narrows the critical cone and adds a
        // term >= 0 along it. A refutation does not carry over, for a dropped row can rise along
        // the direction. One check is counted, whatever it took.
        const bool every_row = !ph.resto_rows || dropped > opts_.common.feasibility_tol;
        detail::SecondOrderCheckResult so =
            run_second_order_check(st, seam, nlp_assembly, ph, c, exact_hessian, every_row);
        const int left =
            static_cast<int>(st.limits.eff_max_iter - (iter + 1 + c.restoration_iters));
        const bool escape_left =
            ph.escapes_this_entry < opts_.advanced.max_restoration_escapes && left > 0;
        if (!every_row && so.outcome == detail::SecondOrderOutcome::kRefuted &&
            !(escape_left && violation_is_lower_over_every_row(seam, nlp_assembly, ph, c, so))) {
            so = run_second_order_check(st, seam, nlp_assembly, ph, c, exact_hessian, true);
        }
        ++c.diagnostics.restoration_second_order_checks;
        const bool refuted = so.outcome == detail::SecondOrderOutcome::kRefuted;
        const bool can_escape = refuted && escape_left;
        NlpEval ev_escape;
        bool escape_evaluated = false;
        if (can_escape) {
            ++c.evals_full; // attempted
            const char *const where = "at the lower-violation point of the second-order check";
            if (ph.resto_rows) {
                ev_escape = trial_full(seam, so.x_escape, st.iterate.lambda_e, st.iterate.lambda_i,
                                       st.record.out.evaluation_errors, where);
                escape_evaluated = ev_escape.all_finite && jacobian_values_finite(ev_escape);
            } else {
                try {
                    ev_escape = eval_nlp(*ph.resto_base, so.x_escape);
                    note_nonfinite_values(st.record.out.evaluation_errors, ev_escape, where);
                    escape_evaluated = ev_escape.all_finite && jacobian_values_finite(ev_escape);
                } catch (const EvaluationError &e) {
                    note_evaluation_error(st.record.out.evaluation_errors, e.what());
                }
            }
        }
        // THE MESSAGE'S DETAIL says exactly what was verified.
        ph.second_order_detail.clear();
        if (so.outcome == detail::SecondOrderOutcome::kLimited) {
            if (so.limited_reason == detail::SecondOrderLimitedReason::kDifferencedNoProof) {
                ph.second_order_detail =
                    "no negative curvature was found at the differencing resolution, which under "
                    "differenced second derivatives proves nothing";
            } else if (so.limited_reason ==
                       detail::SecondOrderLimitedReason::kSlopeAboveTolerance) {
                ph.second_order_detail =
                    "the slope of the violation is above optimality_tol when only "
                    "the constraints that are violated or active there to "
                    "feasibility_tol are counted";
            }
        } else if (refuted && !escape_evaluated) {
            const char *claim =
                exact_hessian
                    ? "second-order evidence refuted the point -- a lower violation was found by "
                      "evaluation along a straight line or a curved path (exact second "
                      "derivatives)"
                    : "a strictly lower-violation point exists within the local radius of the "
                      "point, confirmed at three shrinking scales (differenced second derivatives)";
            const char *cause = can_escape
                                    ? "the lower-violation point could not be evaluated (a model "
                                      "evaluation threw or was not finite)"
                                : ph.escapes_this_entry >= opts_.advanced.max_restoration_escapes
                                    ? "the restoration escape budget was spent"
                                    : "no iterations were left to restart restoration from it";
            ph.second_order_detail = fmt::format("{} -- and {}", claim, cause);
        }
        const char *verdict_s = "passed";
        switch (so.outcome) {
        case detail::SecondOrderOutcome::kPassed:
            ++c.diagnostics.restoration_second_order_passed;
            ph.second_order_state = SecondOrderCheckState::kPassed;
            break;
        case detail::SecondOrderOutcome::kLimited:
            ++c.diagnostics.restoration_second_order_limited;
            ph.second_order_state = SecondOrderCheckState::kLimited;
            verdict_s = "limited";
            break;
        case detail::SecondOrderOutcome::kStopped:
            ++c.diagnostics.restoration_second_order_limit_stops;
            verdict_s = "stopped";
            break;
        case detail::SecondOrderOutcome::kRefuted:
            if (escape_evaluated) {
                ++c.diagnostics.restoration_second_order_escapes;
                verdict_s = "escaped";
            } else {
                ++c.diagnostics.restoration_second_order_refuted_stops;
                ph.second_order_state = SecondOrderCheckState::kRefuted;
                verdict_s = "refuted";
            }
            break;
        }
        emit_message([&] {
            MessageTraceEvent m = make_sqp_message(MessageKind::kRestorationSecondOrder, iter);
            m.s = verdict_s;
            m.a = so.h0;
            if (refuted) {
                m.b = so.h_escape;
            }
            m.k = so.cone_dim;
            m.severity = refuted ? MessageSeverity::kWarning : MessageSeverity::kNotice;
            return m;
        });
        if (so.outcome == detail::SecondOrderOutcome::kStopped) {
            // A LIMIT INSIDE THE CHECK is that limit's exit, through the paths a sub-solve
            // stopped by the same limit takes (the restored point for work and time; the
            // restoration-entry point for a stop): no verdict was reached.
            ph.phase_stalled = false;
            if (so.stopped_by == detail::SecondOrderLimit::kStop) {
                ph.rs.status = SolveStatus::kInterrupted;
                ph.sub_reason =
                    st.limits.interrupted ? StopReason::kCallbackStop : StopReason::kStopRequested;
            } else {
                ph.rs.status = so.stopped_by == detail::SecondOrderLimit::kWork
                                   ? SolveStatus::kWorkLimit
                                   : SolveStatus::kTimeLimit;
            }
            break;
        }
        ph.model_unevaluated =
            so.limited_reason == detail::SecondOrderLimitedReason::kEvaluationFailed;
        ph.not_stationary =
            so.limited_reason == detail::SecondOrderLimitedReason::kMultiplierInconsistent;
        if (!refuted) {
            break;
        }
        if (!escape_evaluated) {
            ph.second_order_refuted = true;
            break;
        }
        ++ph.escapes_this_entry;
        if (ph.resto_rows) {
            ph.go_on_over_every_row = true;
            ph.lower_x = so.x_escape;
            ph.lower_radius = escape_radius(so.x_escape);
            ph.lower_ev = std::move(ev_escape);
            break;
        }
        // Read first: phase_wrapper may point to the object that reset() ends.
        const bool regularized = ph.phase_wrapper->regularized_curvature();
        ph.escape_restart.reset();
        ph.escape_restart.emplace(*ph.resto_base, so.x_escape, ev_escape, regularized,
                                  nlp_assembly.infinite_bound());
        ph.phase_wrapper = &*ph.escape_restart;
        ph.ropts.trust_region_initial = std::min(ph.phase_radius, escape_radius(so.x_escape));
        ph.rs = run_phase(st, nlp_assembly, ph, *ph.escape_restart, left, false);
        fold_phase(st.record, ph.rs, *ph.escape_restart);
        ph.reading = read_phase(st, seam, ph);
    }
}

double SqpSolverImpl::feasibility_over_retained_rows(SolveState &st, MajorState &mj,
                                                     AssemblyEvalSeam &seam,
                                                     const RestorationPhase &ph,
                                                     const Vec &lambda_e, const Vec &x,
                                                     const NlpEval &ev, const SqpKkt &kkt) {
    // A kOptimal SUB-SOLVE CLAIMS INFEASIBILITY ONLY BEYOND 2 * feas_tol (the
    // certificate-claim arm of decide_restoration_status has the argument), and ON THE ROWS THE
    // PHASE PRICED: on a solve whose equality basis reduced the rows the phase restores the
    // retained rows only, so a violation left on a DROPPED row is one its multipliers never priced
    // -- the phase converges once the retained rows are feasible, wherever the dropped rows stand.
    // YORKNET 054: kkt_r.feasibility 8.7e-6 on two dropped rows whose gradients had left the
    // retained rows' span (the split was stale), the retained rows at 1.8e-10, and the
    // linearized h fell by 100% within a 1e-2 step: certified on a feasible problem. The
    // claim's measure is the convergence test's with the dropped rows left out; without a
    // reduced basis it is `kkt.feasibility` itself, and on a scaled solve the larger of that
    // and the same rows read in the caller's units.
    const auto larger_reading = [&](const Vec &x, const NlpEval &ev, const SqpKkt &kkt) {
        const detail::FeasibilityGates g = feasibility_at(st, mj, seam, x, ev, kkt);
        return g.caller_guard ? std::max(g.caller, g.engine) : g.engine;
    };
    if (!ph.resto_rows) {
        return larger_reading(x, ev, kkt);
    }
    NlpEval ev_priced = ev;
    Vec retained_ce = Vec::Zero(ev_priced.ce.size());
    for (const Index i : st.subproblem.eqb.basis.retained()) {
        retained_ce(i) = ev_priced.ce(i);
    }
    ev_priced.ce = std::move(retained_ce);
    return larger_reading(x, ev_priced,
                          evaluate_kkt_without_objective(seam, ev_priced, x, lambda_e,
                                                         detail::engine_rows(ph.rs).lambda_i,
                                                         opts_.common.feasibility_tol));
}

detail::FeasibilityGates SqpSolverImpl::feasibility_at(SolveState &st, MajorState &mj,
                                                       AssemblyEvalSeam &seam, const Vec &x,
                                                       const NlpEval &ev, const SqpKkt &kkt) {
    detail::FeasibilityGates g{kkt.feasibility, std::numeric_limits<double>::quiet_NaN(),
                               mj.caller_guard};
    if (mj.caller_guard) {
        g.caller = caller_scale_row_measures(seam.lower(), seam.upper(), ev, x, st.solve_scaling,
                                             column_units_)
                       .feasibility;
    }
    return g;
}

// THE CLAIM IS ABOUT EVERY ROW. On a split solve the phase carried the retained rows only.
// Where it would claim, a dropped row violated beyond the claim's margin (in the caller's
// units) was never priced: there is no claim, and the phase goes on over every row from that
// point. So it does from a lower point that the second-order check found over every row. One
// that misses by one to two tolerances is counted by that check, after which the phase goes on over
// every row too (enter_restoration).
double SqpSolverImpl::largest_violation_of_dropped_rows(
    SolveState &st, AssemblyEvalSeam &seam,
    const std::optional<detail::EqualityRowSubsetModel> &resto_rows, const NlpEval &ev) {
    double worst = 0.0;
    if (resto_rows) {
        NlpEval rows = ev;
        seam.to_caller_scale(rows);
        for (const Index i : st.subproblem.eqb.basis.dropped()) {
            worst = std::max(worst, std::abs(rows.ce(i)));
        }
    }
    return worst;
}

detail::SecondOrderCheckResult
SqpSolverImpl::run_second_order_check(SolveState &st, AssemblyEvalSeam &seam,
                                      NlpModelAssembly &nlp_assembly, const RestorationPhase &ph,
                                      SqpCounters &c, bool exact_hessian, bool every_row) {
    detail::SecondOrderCheckInput check;
    check.model = every_row ? &nlp_assembly.model() : ph.resto_base;
    check.x = ph.reading.x;
    check.lambda_e = every_row ? ph.reading.lambda_e : detail::engine_rows(ph.rs).lambda_e;
    check.lambda_i = detail::engine_rows(ph.rs).lambda_i;
    check.feas_tol = opts_.common.feasibility_tol;
    check.stationarity_tol = opts_.common.optimality_tol;
    check.column_units = column_units_;
    check.exact_hessian = exact_hessian;
    check.threads = opts_.common.threads;
    if (opts_.common.max_factorizations) {
        check.factorizations_left =
            std::max<Index>(0, *opts_.common.max_factorizations - c.factorizations);
    }
    // LIMITS (no entry exemption): a stop, a deadline or an exhausted factorization budget
    // in force when the check is due ends the solve with it, as one arriving later does.
    // ONE RULE FOR EVERY STOP SOURCE: a token requested on the phase's converged terminal
    // row and a callback's kStop / kStopReturnBest returned on it (the latch
    // `st.limits.interrupted`) are the same stop in force.
    check.poll = [&st, this] {
        if (st.limits.interrupted || st.limits.stop_token.stop_requested()) {
            return detail::SecondOrderLimit::kStop;
        }
        if (opts_.common.time_limit_seconds &&
            seconds_since(st.limits.limit_clock_start) >= *opts_.common.time_limit_seconds) {
            return detail::SecondOrderLimit::kTime;
        }
        return detail::SecondOrderLimit::kNone;
    };
    // The rows and Jacobians the reading already holds, on the checked rows and in
    // the caller's row units the phase ran in: no evaluation is spent on them.
    NlpEval at_x = ph.reading.ev;
    seam.to_caller_scale(at_x);
    if (!every_row) {
        at_x.ce = ph.resto_rows->restrict(at_x.ce);
        at_x.Je = ph.resto_rows->restrict(at_x.Je);
    }
    check.at_x = &at_x;
    const auto check_start = std::chrono::steady_clock::now();
    detail::SecondOrderCheckResult so;
    const auto fold_check_work = [&] {
        st.record.out.timing.restoration_second_order_seconds +=
            std::chrono::duration<double>(std::chrono::steady_clock::now() - check_start).count();
        c.factorizations += so.factorizations;
        c.diagnostics.restoration_second_order_factorizations += so.factorizations;
        c.diagnostics.restoration_second_order_jacobian_evals += so.jacobian_evals;
        c.evals_full += so.full_evals;
        c.diagnostics.evals_values += so.value_evals;
        c.diagnostics.eval_hess_calls += so.hessian_evals;
    };
    {
        // The work of a check an exception leaves is this solve's too; the check itself is
        // not counted, for it had no outcome.
        const OnUnwind fold_on_exception{fold_check_work, true};
        detail::check_restoration_second_order(check, so);
    }
    fold_check_work();
    return so;
}

// BUT A LOWER POINT IS KEPT: the point that refuted the retained rows can lie lower over
// every row too, beyond a rise, where this one is a local minimum over every row. It is
// kept if and only if the violation over every row, in the caller's units, is strictly
// below the one here; a tie, or a value there that is not finite, is not. The phase then
// goes on from it over every row, and what that ends with is tested like any other end. THE
// END OF THE LOOP rests on the limits, not on the descent: a kept point is an escape, and
// the run over every row has no retained rows, so an entry keeps one at most.
bool SqpSolverImpl::violation_is_lower_over_every_row(AssemblyEvalSeam &seam,
                                                      NlpModelAssembly &nlp_assembly,
                                                      const RestorationPhase &ph, SqpCounters &c,
                                                      detail::SecondOrderCheckResult &so) {
    NlpEval rows = ph.reading.ev;
    seam.to_caller_scale(rows);
    const double h_here = constraint_violation_l1(rows);
    ++c.diagnostics.evals_values; // attempted
    const double h_there = detail::restoration_violation_l1(nlp_assembly.model(), so.x_escape);
    if (!(h_there < h_here)) {
        return false;
    }
    so.h0 = h_here;
    so.h_escape = h_there;
    return true;
}

void SqpSolverImpl::measure_least_point(SolveState &st, MajorState &mj, AssemblyEvalSeam &seam,
                                        RestorationPhase &ph) {
    if (!std::exchange(ph.least_unread, false)) {
        return;
    }
    // The phase's box is this solve's; this is read_phase's guarantee.
    Vec x = st.restoration.least_point.x.cwiseMax(seam.lower()).cwiseMin(seam.upper());
    PointReading point = read_rows_then_objective(seam, x, false, false);
    ++st.record.out.counters.evals_full;
    if (!point.failure.empty()) {
        note_evaluation_error(
            st.record.out.evaluation_errors,
            point.thrown
                ? point.failure
                : fmt::format("non-finite {} at the best point of restoration", point.failure));
        return;
    }
    SqpKkt kkt = evaluate_kkt_without_objective(
        seam, point.ev, x, st.restoration.least_point.lambda_e, st.restoration.least_point.lambda_i,
        opts_.common.feasibility_tol);
    if (kkt.finite) {
        const detail::FeasibilityGates gates = feasibility_at(st, mj, seam, x, point.ev, kkt);
        ph.least.emplace(RestorationPhase::LeastReading{std::move(x), std::move(point.ev),
                                                        std::move(kkt), gates});
    }
}

// THE EXIT AT A POINT THAT CANNOT BE USED, called at both places above.
SqpSolverImpl::RestorationOutcome
SqpSolverImpl::leave_unusable_point(SolveState &st, MajorState &mj, AssemblyEvalSeam &seam,
                                    RestorationPhase &ph, Index iter) {
    // The restoration walked somewhere the main model cannot
    // be measured. The iterate is NOT moved there -- the
    // requesting point is returned instead, with the
    // multipliers cleared, exactly as the non-finite-iterate
    // exit above does and for the same reason: nothing was
    // measured, so nothing may be reported as evidence.
    st.iterate.lambda_e.setZero();
    st.iterate.lambda_i.setZero();
    set_restoration_exit(st.restoration, SolveStatus::kNumericalError,
                         StopReason::kRestorationNonFinite);
    st.restoration.kkt = mj.kkt;
    st.restoration.f = st.iterate.ev.f;
    // AND THE EXIT'S SHARED DIAGNOSTICS LOSE THEIR DUAL HALF WITH THEM.
    // `st.restoration.kkt` above is the major's measurement
    // at the multipliers the two lines before this one just discarded, so
    // a declared stationarity read off it would be a residual at prices
    // this call does not return. See the flag's own note.
    st.restoration.duals_cleared = true;
    emit_restoration_exit(st.restoration, iter, "non_finite", std::nullopt);
    if (ph.stopped_in_recovery) {
        go_back_to_entry_point(st, mj, ph);
        return RestorationOutcome::kExited;
    }
    // The entry point, unless the phase holds a measured one below it.
    adopt_least_point(st, mj, seam, ph, std::numeric_limits<double>::infinity());
    if (ph.latch_is_phase_terminal_stop) {
        st.limits.interrupted = false;
        st.limits.stop_return_best = false;
    }
    return RestorationOutcome::kExited;
}

// Puts the entry point back and marks the exit; called by leave_unusable_point and
// leave_phase_without_resume.
void SqpSolverImpl::go_back_to_entry_point(SolveState &st, MajorState &mj,
                                           const RestorationPhase &ph) {
    st.iterate.x = ph.entry_stash.x;
    st.iterate.ev_lags_x = false;
    st.iterate.lambda_e = ph.entry_stash.lambda_e;
    st.iterate.lambda_i = ph.entry_stash.lambda_i;
    st.iterate.at_start = ph.entry_stash.at_start;
    st.restoration.moved_x = false;
    st.restoration.duals_cleared = false;
    st.restoration.multipliers_are_caller_scale = false;
    st.restoration.kkt = mj.kkt;
    st.restoration.f = st.iterate.ev.f;
    st.restoration.stopped_in_recovery = true;
    st.record.out.returned_pre_restoration_point = true;
}

// NOT FEASIBLE: it is what an exit without a verdict reports, with the phase's multipliers
// there, if it is below the entry point and below @p miss, the point it would replace. False,
// and nothing changed, if not; a NaN refuses it.
bool SqpSolverImpl::adopt_least_point(SolveState &st, MajorState &mj, AssemblyEvalSeam &seam,
                                      RestorationPhase &ph, double miss) {
    measure_least_point(st, mj, seam, ph);
    if (!ph.least || !(ph.least->gates.reported() < ph.entry_gates.reported()) ||
        !(ph.least->gates.reported() < miss)) {
        return false;
    }
    st.iterate.x = ph.least->x;
    st.iterate.ev_lags_x = true;
    st.iterate.at_start = false;
    st.iterate.lambda_e = st.restoration.least_point.lambda_e;
    st.iterate.lambda_i = st.restoration.least_point.lambda_i;
    st.restoration.moved_x = true;
    st.restoration.duals_cleared = false;
    st.restoration.multipliers_are_caller_scale = true;
    st.restoration.kkt = ph.least->kkt;
    st.restoration.kkt.z = st.restoration.least_point.z;
    st.restoration.f = ph.least->ev.f;
    st.restoration.diag = stash_declared_diagnostics(
        ph.least->ev, st.restoration.kkt, st.iterate.x, st.iterate.lambda_i, seam.lower(),
        seam.upper(), true, opts_.common.feasibility_tol);
    ph.least_h = constraint_violation_l1(ph.least->ev);
    return true;
}

SqpSolverImpl::RestorationOutcome
SqpSolverImpl::run_over_every_row(SolveState &st, MajorState &mj, AssemblyEvalSeam &seam,
                                  NlpModelAssembly &nlp_assembly, Index iter, RestorationPhase &ph,
                                  bool better_than_entry) {
    // The entry stays open: no exit event, no entry count; the escapes spent so far carry.
    st.restoration.escapes_carry = ph.escapes_this_entry;
    if (ph.go_on_over_every_row) {
        return enter_restoration(
            st, mj, seam, nlp_assembly, iter,
            ph.lower_x ? RestorationCandidate{&*ph.lower_x, nullptr, &ph.lower_ev, ph.lower_radius}
                       : RestorationCandidate{&ph.x_r, nullptr, &ph.ev_r},
            /*all_rows=*/true);
    }
    if (better_than_entry) {
        return enter_restoration(st, mj, seam, nlp_assembly, iter,
                                 RestorationCandidate{&ph.x_r, nullptr, &ph.ev_r},
                                 /*all_rows=*/true);
    }
    // From the requesting iterate: a measured candidate's bundle was consumed above.
    return enter_restoration(st, mj, seam, nlp_assembly, iter, RestorationCandidate{},
                             /*all_rows=*/true);
}

namespace {

// THE EXCURSION RECORD. Counters only: it is read by
// nothing in the engine and changes no trajectory.
//
// ONE CALL PER MEASURED ENTRY, at each of the two arms that measured the
// restored point on the caller's own model. The four absolutes are OVERWRITTEN
// and the count is incremented, on `ipqp_rho_demanded_last`'s precedent -- see
// SqpCounters for why the record is absolutes rather than ratios, which arm
// each field describes, and why the refusals and the non-finite exit write
// nothing here.
//
// THE SUB-SOLVE'S OWN STATUS RIDES WITH THEM. It is taken from the
// sub-driver's result at the SAME point the absolutes are -- before the parent
// decides how its own exit is spelled -- so the record describes what the
// phase DID rather than what the caller was told about it. See the field for
// why: the parent spells two different sub-solve outcomes `kInfeasible`
// identically, and M2b had to infer which arm each of its rows took.
//
// IT ARRIVES AS A `SolveStatus` AND IS STORED AS A `RestorationSubStatus`:
// the counter's enum is the sub-solve's vocabulary plus the `kNotRun`
// that is its default, and `to_restoration_sub_status` is the total map
// between them. The conversion is HERE, at the one write site, so that the
// counter cannot be set from anywhere that has not measured an entry -- the
// only way to spell a value other than `kNotRun` onto this field is to have a
// sub-solve's status in hand.
void record_restoration_excursion(SqpCounters &c, double h_in, double h_out, double f_in,
                                  double f_out, SolveStatus sub_status, double feas_out) {
    ++c.restoration_entries;
    c.diagnostics.restoration_feas_out = feas_out;
    c.diagnostics.restoration_h_in = h_in;
    c.diagnostics.restoration_h_out = h_out;
    c.diagnostics.restoration_f_in = f_in;
    c.diagnostics.restoration_f_out = f_out;
    c.diagnostics.restoration_sub_status = to_restoration_sub_status(sub_status);
}

} // namespace

SqpSolverImpl::RestorationOutcome SqpSolverImpl::resume_at_restored_point(SolveState &st,
                                                                          Index iter,
                                                                          RestorationPhase &ph,
                                                                          bool reduction_resume) {
    if (reduction_resume) {
        ++st.record.out.counters.diagnostics.restoration_reduction_resumes;
    }
    emit_restoration_exit(st.restoration, iter, "resumed", ph.h_r);
    // THE EXCURSION RECORD, WRITTEN BEFORE THE MOVE BELOW takes `ev_r`
    // apart. This is the RESUME arm, so `feas_out` is
    // inside `feas_tol` by the test above -- or the entry is counted in
    // `restoration_reduction_resumes` -- and `f_out` is the objective the
    // solve now carries forward.
    record_restoration_excursion(st.record.out.counters, ph.excursion_h_in, ph.h_r,
                                 ph.excursion_f_in, ph.ev_r.f, ph.rs.status, ph.kkt_r.feasibility);
    // RESUME. The order here is the header note's order.
    st.iterate.x = ph.x_r;
    st.iterate.ev = std::move(ph.ev_r);
    st.iterate.at_start = false;
    st.iterate.derivative_failure.clear();
    // The multipliers in hand price the WRAPPER's constraints
    // (they are subgradient selectors in [-1,1], not NLP
    // prices); the first main-loop QP re-estimates them.
    st.iterate.lambda_e.setZero();
    st.iterate.lambda_i.setZero();
    // KLV Algorithm 2's re-basing, NOT reset() -- see
    // funnel.h::resume_from_restoration. It also CLEARS
    // the full-step mode on the strategy, so the driver's own
    // mirror of that flag is cleared with it: a restoration is
    // definitive evidence against the mode's premise, and the
    // solve comes back out fully globalized.
    st.globalization.strategy->resume_from_restoration(ph.h_r);
    st.subproblem.asked.clear();
    st.iterate.x_stood = false;
    st.iterate.way_down_here = false;
    kernel_counts_.forget_way_down();
    // THE RESUME'S FLOOR (v0.2.2; FunnelStrategy::admit_restored_point): the resumed point
    // lies inside its funnel. Binds only when h_r is above the re-based width (a sufficient-
    // reduction resume can hand back h_r above feas_tol); here only, not at the warm ingest or
    // the watchdog's re-base, which keep the plain update.
    if (auto *funnel = dynamic_cast<FunnelStrategy *>(st.globalization.strategy.get())) {
        funnel->admit_restored_point(ph.h_r);
    }
    // THE ENTRY RULE'S MARK: a later request needs a step accepted
    // after this point.
    st.restoration.accepted_at_resume = st.record.out.counters.steps_accepted;
    st.globalization.full_step_funnel = nullptr;
    st.iterate.delta = restoration_restart_radius();
    // ON THE KERNEL ALONE the main loop goes on with the radius the phase ended with.
    if (kernel_alone() && ph.phase_end_radius > 0.0) {
        st.iterate.delta = detail::resumed_radius(ph.phase_end_radius, opts_.trust_region_min,
                                                  opts_.trust_region_max);
    }
    st.iterate.rejections_at_iterate = 0;
    st.iterate.counted_run_at_iterate = 0;
    st.subproblem.qp_failures_in_a_row = 0;
    st.subproblem.retry_rungs_used = 0;
    st.subproblem.pending_rung = RetryRung::kNone;
    st.subproblem.retry_fp_valid = false;
    st.subproblem.subproblem_is_stale = true;
    // The outer engine's seed describes an active set at the
    // ABANDONED iterate; the sub-solve ran on its own engine
    // and its working set is a different problem's.
    st.subproblem.have_seed = false;
    // THE MAIN QN WINDOW RESTARTS: its pairs describe the curvature
    // around the abandoned iterate.
    if (st.subproblem.quasi_newton.model) {
        qn_reset(st.subproblem.quasi_newton, detail::ResetReason::kRestorationResume,
                 st.record.out.counters);
    }
    return RestorationOutcome::kResumed;
}

SqpSolverImpl::RestorationOutcome
SqpSolverImpl::leave_phase_without_resume(SolveState &st, MajorState &mj, AssemblyEvalSeam &seam,
                                          NlpModelAssembly &nlp_assembly, Index iter,
                                          RestorationPhase &ph) {
    // NOT FEASIBLE ENOUGH: the phase's other outcome. The restored
    // point and the restoration's own multipliers are what is
    // returned -- on the kOptimal arm they are the SUBGRADIENT
    // CERTIFICATE (sqp_solver_types.h's SqpResult note); on the others
    // they are the best evidence available at that point and not a
    // certificate. The status does not encode which, deliberately:
    // a caller that needs the distinction checks the certificate
    // (four lines -- tests/sqp/test_sqp_restoration.cpp does exactly
    // that) rather than reading it off a bool bolted on
    // here.
    //
    // AND THE EXCURSION RECORD IS WRITTEN HERE TOO, on
    // the same terms as the resume arm's: this is the phase's other MEASURED
    // outcome, `feas_out` is above `feas_tol` by the test above, and `f_out` is
    // the objective of the phase's last point, whichever point this exit reports. Written before
    // decide_restoration_status, which decides only how the exit is SPELLED and not what was
    // measured.
    record_restoration_excursion(st.record.out.counters, ph.excursion_h_in, ph.h_r,
                                 ph.excursion_f_in, ph.ev_r.f, ph.rs.status, ph.kkt_r.feasibility);
    // The entry point's own multipliers and start flag, for the no-worse exit below.
    Vec entry_x = st.iterate.x;
    Vec entry_lambda_e = st.iterate.lambda_e;
    Vec entry_lambda_i = st.iterate.lambda_i;
    const bool entry_at_start = st.iterate.at_start;
    st.iterate.x = ph.x_r;
    st.iterate.ev_lags_x = true;
    st.iterate.at_start = false;
    // The point being reported is now the RESTORED point, which
    // no in-loop QpSolution (qs/seed) was ever solved at -- see
    // this flag's own declaration note.
    st.restoration.moved_x = true;
    st.iterate.lambda_e = ph.rs_lambda_e;
    st.iterate.lambda_i = detail::engine_rows(ph.rs).lambda_i;
    // AND THEY ARRIVE ALREADY IN THE CALLER'S UNITS. The
    // sub-solve above ran with `ropts.row_scaling = false` over the
    // RAW model, so these selectors -- and `rs.z` below -- carry no
    // factor of this solve's. The export boundary is told so, and skips
    // the ENGINE->CALLER map for exactly these blocks; applying it
    // would divide a caller-scale price by `sf` a second time.
    st.restoration.multipliers_are_caller_scale = true;
    st.restoration.kkt = ph.kkt_r;
    // THE BOUND PRICE MUST COME FROM THE RESTORATION PROBLEM, not
    // from kkt_r. evaluate_kkt reports z = grad L at an active
    // bound, and grad L carries grad f -- which is exactly the
    // term a subgradient certificate of h must NOT contain. The
    // sub-solve's own z is the price of the SAME box in the
    // feasibility problem, whose objective has no x-block, so its
    // x-part is precisely the normal-cone component of
    // Je^T lambda_e + Ji^T lambda_i. Without this the certificate
    // fails on every problem whose infeasible stationary point
    // sits on a bound -- MEASURED: the box-blocked equality
    // fixture reports z = 0 and a residual of 1 where the
    // certificate calls for z = -1 and 0.
    st.restoration.kkt.z = ph.phase_wrapper->original_x(ph.rs.z);
    st.restoration.f = ph.ev_r.f;
    // THE SHARED DECLARED DIAGNOSTICS AT THE RESTORED POINT, taken HERE because
    // `ph.ev_r` is a local of enter_restoration and dies at its end: nothing of it
    // reaches `finish` except `f` and the engine-unit `kkt_r`, and `st.iterate.ev` is
    // NOT replaced on this path -- it is still the PRE-restoration evaluation,
    // at a point this solve is no longer returning. Measured against
    // `st.restoration.kkt`, whose `z` is the restoration problem's own bound price
    // (substituted just above, for the reason stated there), so the
    // stationarity read here is the one the certificate is stated in.
    st.restoration.diag = stash_declared_diagnostics(
        ph.ev_r, st.restoration.kkt, ph.x_r, detail::engine_rows(ph.rs).lambda_i, seam.lower(),
        seam.upper(), true, opts_.common.feasibility_tol);
    decide_restoration_status(st, seam, nlp_assembly, ph);
    // The least point in place of the last. Not on an infeasible verdict: it speaks of the point
    // the phase ended at.
    // Nor in a stopped phase, which returns the point it was entered from.
    const bool reports_least = st.restoration.status != SolveStatus::kInfeasible &&
                               !ph.stopped_in_recovery &&
                               adopt_least_point(st, mj, seam, ph, ph.gates_r.reported());
    // THE NO-WORSE EXIT. A restoration that ends here has failed to restore, and
    // the point it reports must be no worse, in the feasibility that the solve reports (the
    // inf-norm over rows and box, in the caller's units), than the point it was entered from: the
    // phase minimizes an l1 measure under its own globalization, and may leave the inf-norm (or,
    // on a reduced equality basis, the dropped rows) worse than at entry. When it does, the entry
    // point is reported with its own multipliers and measurement, and the verdict stands. The
    // verdict kInfeasible with kNone keeps the restored point, whether or not its linearized
    // constraints are proved infeasible later: it is a statement about that point. A point that the
    // second-order check refuted is a failed restoration like any other and is held to the rule,
    // its verdict standing. IPOPT and Uno leave restoration only at a point that reduces the
    // violation (required_infeasibility_reduction; funnel/filter sufficient decrease).
    // A STALLED END HAS NO USE FOR A POINT WITHOUT AN OBJECTIVE: only a statement about the
    // constraints can rest on one. The entry point, whose objective was measured, is reported.
    const bool stalled_without_objective =
        st.restoration.status == SolveStatus::kStalled && !objective_finite(ph.ev_r);
    if (!(st.restoration.status == SolveStatus::kInfeasible &&
          st.restoration.reason == StopReason::kNone) &&
        !ph.stopped_in_recovery && !reports_least &&
        (stalled_without_objective || !ph.gates_r.no_worse_than(ph.entry_gates))) {
        st.iterate.x = std::move(entry_x);
        st.restoration.moved_x = false;
        st.restoration.multipliers_are_caller_scale = false;
        st.restoration.kkt = mj.kkt;
        st.restoration.f = st.iterate.ev.f;
        st.iterate.lambda_e = std::move(entry_lambda_e);
        st.iterate.lambda_i = std::move(entry_lambda_i);
        st.iterate.at_start = entry_at_start;
        st.iterate.ev_lags_x = false;
    }
    if (st.restoration.moved_x && !reports_least && !objective_finite(ph.ev_r)) {
        // Not asked for again by a scaled solve's final measurement.
        missing_at_return_.f = !std::isfinite(ph.ev_r.f);
        missing_at_return_.gradient = !ph.ev_r.grad.allFinite();
        unmeasured_reason_ = ph.reading.failure;
    }
    emit_restoration_exit(st.restoration, iter,
                          st.restoration.status == SolveStatus::kInfeasible ? "locally_infeasible"
                          : st.restoration.status == SolveStatus::kInterrupted ? "interrupted"
                                                                               : "failed",
                          st.restoration.moved_x
                              ? std::optional<double>(reports_least ? ph.least_h : ph.h_r)
                              : std::optional<double>(constraint_violation_l1(st.iterate.ev)));
    if (ph.stopped_in_recovery) {
        go_back_to_entry_point(st, mj, ph);
    } else if (ph.latch_is_phase_terminal_stop) {
        // The stop landed on the converged phase's own terminal row and no second-order check
        // was due (a due one ends with the stop, which leaves rs.status kInterrupted and the
        // branch above): no-op, so the verdict above, which claims no infeasibility, is the exit.
        st.limits.interrupted = false;
        st.limits.stop_return_best = false;
    }
    return RestorationOutcome::kExited;
}

void SqpSolverImpl::decide_restoration_status(SolveState &st, AssemblyEvalSeam &seam,
                                              NlpModelAssembly &nlp_assembly,
                                              RestorationPhase &ph) {
    switch (ph.rs.status) {
    case SolveStatus::kOptimal:
        // THE LOCALLY INFEASIBLE EXIT: the feasibility
        // problem's own KKT test passed (residual <= kkt_tol)
        // while h > feas_tol. Byrd-Curtis-Nocedal rapid
        // detection. A FIRST-ORDER TEST TO A TOLERANCE, not a proof. The public flag
        // `infeasibility_certified` is not set here; prove_returned_infeasibility
        // decides it from the result, once, at the end of solve_impl.
        //
        // AND THE CLAIM IS STATED IN THE CONVERGENCE TEST'S OWN FEASIBILITY
        // MEASURE: a point that test calls feasible is no
        // certificate of infeasibility. The claim test once met it here, when the resume test
        // read the l1 sum and refused points every row of which was inside
        // `feas_tol` (BRITGAS under the earlier guard, certified on a feasible
        // problem); now the resume test reads the convergence test's own gates, so this arm
        // sees only points off a row in the solver's units or in the caller's.
        //
        // AND NOT NEAR IT EITHER: the claim needs the larger of the two readings
        // above 2 * feas_tol. A converged sub-solve leaves each wrapper row within feas_tol and
        // reads a slack as bound-active while the violation it carries is within feas_tol
        // (`phase_.bound_tol`), so a row whose slacks are both read active -- and whose
        // multiplier is therefore unconstrained, zero at a major-0 exit -- misses by at
        // most 2 * feas_tol. Beyond that margin at least one row's slack is free, and the
        // sub-solve's stationarity prices it with the full subgradient selector
        // (|lambda| = 1 to within kkt_tol / sigma): the certificate then rests on a
        // violation the phase actually priced. Inside it the exit is the claim test's no-claim
        // spelling. Exact in the raw frame the sub-solve ran in; on a scaled solve the
        // measure is the convergence test's own, as the claim test's is.
        if (!ph.optimal_claims) {
            set_restoration_exit(st.restoration, SolveStatus::kNumericalError,
                                 StopReason::kRestorationNoClaim);
            break;
        }
        // A point the second-order check refuted, past the entry's escape budget (or whose
        // escape point could not be evaluated), is a failed restoration with its own reason, and
        // the point may be exchanged for the entry point below.
        if (!ph.second_order_refuted) {
            // THE STATEMENT OF kInfeasible WITH kNone, TESTED ON EVERY ROW at the point and the
            // multipliers that are returned, whatever run produced them.
            detail::InfeasibleExitFault fault =
                fault_of_infeasible_claim(st, seam, ph.x_r, ph.ev_r, st.iterate.lambda_e,
                                          st.iterate.lambda_i, st.restoration.kkt.z);
            // NO WORD WITHOUT THE CHECK, whatever kept it from running; the linearized proof, made
            // later, is no substitute. Where a feasible point was evaluated, the exit below says
            // more.
            const bool unchecked = ph.second_order_state == SecondOrderCheckState::kNotRun;
            if (fault == detail::InfeasibleExitFault::kNone && (ph.not_stationary || unchecked) &&
                !feasible_point_held()) {
                fault = unchecked ? detail::InfeasibleExitFault::kNotChecked
                                  : detail::InfeasibleExitFault::kSlopeOfActive;
            }
            if (fault == detail::InfeasibleExitFault::kNone &&
                may_be_rounding(st.record, seam, nlp_assembly, ph.model_unevaluated, ph.x_r,
                                ph.ev_r, st.iterate.lambda_e, st.iterate.lambda_i)) {
                fault = detail::InfeasibleExitFault::kRounding;
            }
            if (fault != detail::InfeasibleExitFault::kNone) {
                set_restoration_exit(
                    st.restoration, SolveStatus::kNumericalError, StopReason::kRestorationNoClaim,
                    ph.dropped_row_violated && !ph.iterations_left
                        ? "a constraint that was set aside as dependent is violated, and no "
                          "iterations were left to go on over all constraints"
                        : detail::infeasible_exit_fault_words(fault));
                break;
            }
        } else if (!test_violation_stationarity(seam, ph.x_r, ph.ev_r, st.iterate.lambda_e,
                                                st.iterate.lambda_i)
                        .passes()) {
            set_restoration_exit(
                st.restoration, SolveStatus::kNumericalError, StopReason::kRestorationNoClaim,
                detail::infeasible_exit_fault_words(detail::InfeasibleExitFault::kSlopeOfRest));
            break;
        } else if (may_be_rounding(st.record, seam, nlp_assembly, ph.model_unevaluated, ph.x_r,
                                   ph.ev_r, st.iterate.lambda_e, st.iterate.lambda_i)) {
            set_restoration_exit(
                st.restoration, SolveStatus::kNumericalError, StopReason::kRestorationNoClaim,
                detail::infeasible_exit_fault_words(detail::InfeasibleExitFault::kRounding));
            break;
        }
        // NO "INFEASIBLE" ONCE A FEASIBLE POINT WAS EVALUATED (judge_). THE ONE PLACE the word is
        // given: map_status answers a subproblem's kInfeasible with kNumericalError. With the word
        // withheld there is no verdict for the second-order field to be about, and nothing for the
        // proof to certify.
        st.restoration.status = ph.second_order_refuted ? SolveStatus::kNumericalError
                                : feasible_point_held() ? SolveStatus::kStalled
                                : ph.model_unevaluated  ? SolveStatus::kNumericalError
                                                        : SolveStatus::kInfeasible;
        st.restoration.detail.clear();
        st.restoration.reason = st.restoration.status == SolveStatus::kStalled ? StopReason::kNone
                                : ph.second_order_refuted
                                    ? StopReason::kRestorationSecondOrderRefuted
                                : ph.model_unevaluated ? StopReason::kEvaluationFailure
                                                       : StopReason::kNone;
        st.record.out.infeasibility_second_order =
            st.restoration.status == SolveStatus::kStalled ||
                    st.restoration.reason == StopReason::kEvaluationFailure
                ? SecondOrderCheckState::kNotRun
                : ph.second_order_state;
        // The second-order check's own words, read by the result message (limited / refuted).
        if (st.record.out.infeasibility_second_order == SecondOrderCheckState::kLimited ||
            st.record.out.infeasibility_second_order == SecondOrderCheckState::kRefuted) {
            st.restoration.detail = ph.second_order_detail;
        }
        if (st.restoration.reason == StopReason::kEvaluationFailure) {
            st.restoration.detail =
                "the model could not be evaluated where a test of infeasibility at "
                "the end of feasibility restoration needed it (second derivatives, "
                "or the constraints at a trial point); the point violates the "
                "constraints, and no statement is made about them";
        }
        if (st.restoration.status == SolveStatus::kStalled) {
            st.restoration.detail =
                "feasibility restoration ended where the constraints are still "
                "violated, but this solve had evaluated feasible points (constraint "
                "violation within feasibility_tol), so no infeasibility is claimed; "
                "the returned point need not be one of them";
        }
        // The rows at the restored point, for the proof. On a scaled solve they are taken from
        // the caller-unit evaluation that finish or the column layer makes.
        if (!ph.second_order_refuted && !seam.scaling().active && column_caller_seam_ == nullptr) {
            finish_record_.returned_rows = detail::linearized_rows(ph.x_r, ph.ev_r);
        }
        break;
    case SolveStatus::kIterationLimit:
        set_restoration_exit(st.restoration, SolveStatus::kIterationLimit, StopReason::kNone);
        break;
    case SolveStatus::kWorkLimit:
        // THE PHASE'S STALL WINDOW is not the caller's limit: the phase
        // stalled, and the point it handed back did not pass the resume gates above.
        if (ph.phase_stalled) {
            set_restoration_exit(st.restoration, SolveStatus::kStalled,
                                 StopReason::kRestorationStalled);
            break;
        }
        [[fallthrough]];
    case SolveStatus::kTimeLimit:
        // A WORK OR TIME LIMIT STOPPED THE SUB-SOLVE. The sub-solve ran on what was
        // left of this solve's limits, so the limit is this solve's own: reported
        // with the restored point, as every non-certified restoration exit is.
        set_restoration_exit(st.restoration, ph.rs.status, StopReason::kNone);
        break;
    case SolveStatus::kInterrupted:
        // THE CALLER STOPPED THE SUB-SOLVE. The restored point is
        // reported exactly as every other non-certified restoration exit
        // reports one -- `x_r`, the sub-solve's own selectors, `moved_x` -- and
        // the verdict says which decision ended it. Without this arm the
        // sub-solve's kInterrupted would fall through a switch that has no
        // `default`, leaving `st.restoration.status` at whatever the previous
        // restoration of this solve left there.
        set_restoration_exit(st.restoration, SolveStatus::kInterrupted, StopReason::kCallbackStop);
        break;
    case SolveStatus::kStalled:
        // THE INNER SOLVE REACHED ONE OF ITS QPs AGAIN (no stop reason): this solve stalled.
        if (ph.sub_reason == StopReason::kNone) {
            set_restoration_exit(st.restoration, SolveStatus::kStalled, StopReason::kNone,
                                 fmt::format("in restoration: {}", ph.sub_detail));
            break;
        }
        [[fallthrough]];
    case SolveStatus::kInfeasible:
    case SolveStatus::kNumericalError:
    // A SUB-SOLVE THAT STALLED (its trust-region floor exit) failed to restore as one that
    // ended kNumericalError does; the sub-driver never labels kAcceptable, never diverges, and
    // never returns kInfeasible.
    case SolveStatus::kAcceptable:
    case SolveStatus::kDiverging:
        set_restoration_exit(st.restoration, SolveStatus::kNumericalError,
                             StopReason::kRestorationFailed,
                             describe_sub_solve_failure(ph.sub_reason, ph.sub_detail));
        break;
    }
}

// The infeasible exit's own test at a restored point (detail::infeasible_exit_fault). The phase
// ran on the caller's rows, so the prices are in their units; its x-block is the solve's.
// It is the only test between a sub-solve that ran in scaled columns and the word.
detail::InfeasibleExitFault
SqpSolverImpl::fault_of_infeasible_claim(SolveState &st, AssemblyEvalSeam &seam, const Vec &x,
                                         const NlpEval &ev, const Vec &lambda_e,
                                         const Vec &lambda_i, const Vec &z) {
#ifdef HVEN_TESTING
    if (detail::testing::SqpLadderSeam::refuse_restored_point) {
        return detail::InfeasibleExitFault::kSlope;
    }
#endif
    NlpEval rows = ev;
    seam.to_caller_scale(rows);
    Vec ones;
    const Vec *factors =
        caller_units_differ(st) ? &column_factors_or_ones(column_units_, st.n, ones) : nullptr;
    return detail::infeasible_exit_fault(std::move(rows), x, seam.lower(), seam.upper(), lambda_e,
                                         lambda_i, z, opts_.common.feasibility_tol,
                                         opts_.common.optimality_tol, factors, column_units_);
}

InfeasibleExitFault infeasible_exit_fault(NlpEval rows, const Vec &x, const Vec &lo, const Vec &up,
                                          const Vec &lambda_e, const Vec &lambda_i, const Vec &z,
                                          double feasibility_tol, double optimality_tol,
                                          const Vec *column_factors, const Vec *column_units) {
    const Index n = x.size();
    const Index me = rows.ce.size();
    const Index mi = rows.ci.size();
    if (lo.size() != n || up.size() != n || z.size() != n || lambda_e.size() != me ||
        lambda_i.size() != mi || rows.Je.rows() != me || rows.Ji.rows() != mi ||
        (me > 0 && rows.Je.cols() != n) || (mi > 0 && rows.Ji.cols() != n) || !z.allFinite() ||
        !rows.ce.allFinite() || !rows.ci.allFinite()) {
        return InfeasibleExitFault::kNotMeasured;
    }
    // The violation has no objective term.
    rows.f = 0.0;
    rows.grad = Vec::Zero(n);
    rows.all_finite = true;
    SqpKkt slope = evaluate_kkt_over(n, me, mi, lo, up, rows, x, lambda_e, lambda_i,
                                     Vec(Vec::Constant(n, feasibility_tol)));
    if (!slope.finite) {
        return InfeasibleExitFault::kNotMeasured;
    }
    const double counts_as_zero = kCertificateViolationMargin * feasibility_tol;
    bool violated = false;
    for (Index i = 0; i < me; ++i) {
        const double c = rows.ce(i);
        const double price = lambda_e(i);
        if (!(std::abs(price) <= 1.0 + optimality_tol)) {
            return InfeasibleExitFault::kRowMultipliers;
        }
        if (std::abs(c) > counts_as_zero) {
            violated = true;
            if (!(std::abs(price - std::copysign(1.0, c)) <= optimality_tol)) {
                return InfeasibleExitFault::kRowMultipliers;
            }
        }
    }
    for (Index j = 0; j < mi; ++j) {
        const double price = lambda_i(j);
        if (!(price >= 0.0) || !(price <= 1.0 + optimality_tol)) {
            return InfeasibleExitFault::kRowMultipliers;
        }
        if (rows.ci(j) > counts_as_zero) {
            violated = true;
            if (!(std::abs(price - 1.0) <= optimality_tol)) {
                return InfeasibleExitFault::kRowMultipliers;
            }
        }
    }
    if (!(slope.row_complementarity <= optimality_tol)) { // max_j price * slack
        return InfeasibleExitFault::kRowMultipliers;
    }
    if (!violated) {
        return InfeasibleExitFault::kNoViolation;
    }
    const auto slope_passes = [&](const SqpKkt &k, const Vec &lower, const Vec &upper) {
        return column_factors == nullptr
                   ? stationarity_within(k, optimality_tol)
                   : caller_stationarity_guard({x, lambda_e, lambda_i, rows, k}, lower, upper,
                                               feasibility_tol, Vec(), 1.0, *column_factors,
                                               optimality_tol)
                         .accepted;
    };
    if (!slope_passes(slope, lo, up)) {
        return InfeasibleExitFault::kSlope;
    }
    // A slope that a side absorbs is a price: times the distance from that side it is zero too,
    // over the engine's active set and, on a column-scaled solve, over the caller's.
    double bound_product = slope.bound_complementarity;
    if (column_factors != nullptr) {
        bound_product =
            std::max(bound_product, caller_stationarity_guard({x, lambda_e, lambda_i, rows, slope},
                                                              lo, up, feasibility_tol, Vec(), 1.0,
                                                              *column_factors, optimality_tol)
                                        .bound_product);
    }
    if (!(bound_product <= optimality_tol)) {
        return InfeasibleExitFault::kBoundPrices;
    }
    // What the bound prices leave of the slope, in every component: no side is open to it.
    SqpKkt left = slope;
    left.grad_lag -= z;
    left.stationarity = nan_sticky_inf_norm(left.grad_lag);
    if (!slope_passes(left, Vec::Constant(n, -std::numeric_limits<double>::infinity()),
                      Vec::Constant(n, std::numeric_limits<double>::infinity()))) {
        return InfeasibleExitFault::kBoundPrices;
    }
    if (!relative_end_test(rows.Je, rows.Ji, rows.ce, rows.ci, x, lo, up, lambda_e, lambda_i,
                           feasibility_tol, column_units)
             .passes()) {
        return InfeasibleExitFault::kSlopeOfRest;
    }
    return InfeasibleExitFault::kNone;
}

// The same with the priced rows' curvature, which only makes the test stricter: asked last, at
// a point that passed everything else, since it costs one Hessian of the rows. Only the
// caller's exact one is read; a quasi-Newton matrix says nothing about the rounding of a row's
// value. One that throws or is not finite is counted as an evaluation error; the test has then
// not run, and no verdict of infeasibility is given (model_unevaluated).
bool SqpSolverImpl::may_be_rounding(RecordState &record, AssemblyEvalSeam &seam,
                                    NlpModelAssembly &nlp_assembly, bool &model_unevaluated,
                                    const Vec &x, const NlpEval &ev, const Vec &lambda_e,
                                    const Vec &lambda_i) {
    if (opts_.hessian_mode != SqpHessianMode::kExact || !nlp_assembly.model().has_hessian()) {
        return false;
    }
    SpMatRM W;
    ++record.out.counters.diagnostics.eval_hess_calls;
    try {
        nlp_assembly.model().eval_hess_in_place(x, 0.0, lambda_e, Vec(lambda_i.cwiseMax(0.0)), W);
    } catch (const EvaluationError &e) {
        note_evaluation_error(record.out.evaluation_errors, e.what());
        model_unevaluated = true;
        return false;
    }
    if (!stored_values_finite(W)) {
        note_evaluation_error(record.out.evaluation_errors,
                              "non-finite Hessian at the restored point");
        model_unevaluated = true;
        return false;
    }
    return !test_violation_stationarity(seam, x, ev, lambda_e, lambda_i, &W).passes();
}

// relative_end_test.h at a restored point, in the caller's row units.
detail::RelativeEndTest SqpSolverImpl::test_violation_stationarity(AssemblyEvalSeam &seam,
                                                                   const Vec &x, const NlpEval &ev,
                                                                   const Vec &lambda_e,
                                                                   const Vec &lambda_i,
                                                                   const SpMatRM *W) {
    NlpEval rows = ev;
    seam.to_caller_scale(rows);
    return detail::relative_end_test(rows.Je, rows.Ji, rows.ce, rows.ci, x, seam.lower(),
                                     seam.upper(), lambda_e, lambda_i, opts_.common.feasibility_tol,
                                     column_units_, W);
}

const char *infeasible_exit_fault_words(InfeasibleExitFault fault) {
    switch (fault) {
    case InfeasibleExitFault::kNone:
        return "";
    case InfeasibleExitFault::kNotMeasured:
        return "a constraint, a derivative or a multiplier is not finite there";
    case InfeasibleExitFault::kNoViolation:
        return "no constraint is violated by more than 2 * feasibility_tol in your units";
    case InfeasibleExitFault::kRowMultipliers:
        return "the multipliers found do not fit the violations of all constraints";
    case InfeasibleExitFault::kSlope:
        return "the slope of the total violation is not zero to optimality_tol";
    case InfeasibleExitFault::kSlopeOfRest:
        return "the slope of the total violation is small, but not against the violation left "
               "beyond feasibility_tol: a point that satisfies the constraints may lie farther "
               "away";
    case InfeasibleExitFault::kSlopeOfActive:
        return "with the multipliers found, the slope of the total violation is not zero to "
               "optimality_tol when only the constraints that are violated or active there to "
               "feasibility_tol are counted: these multipliers also rest on another constraint, or "
               "leave one out that is violated by one to two times feasibility_tol";
    case InfeasibleExitFault::kBoundPrices:
        return "the bound multipliers found do not fit the slope of the total violation";
    case InfeasibleExitFault::kNotChecked:
        return "the second-order check of the point was due and did not run";
    case InfeasibleExitFault::kRounding:
        return "the slope of the total violation is small, but too little violation is left beyond "
               "feasibility_tol and beyond what rounding in the values of the constraints can "
               "account for: the point may satisfy them";
    }
    return "";
}

} // namespace hven::detail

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

namespace {

// Runs `f` where the scope is left by an exception, and not otherwise. What `f` itself throws is
// swallowed, because the first exception is still in flight.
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

// Why the solver of a restoration phase ended, for the message of the solve around it.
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
    SqpResult rs; // of the last one; a limit inside the second-order check replaces its status
    StopReason sub_reason = StopReason::kNone;
    std::string sub_detail;
    bool phase_stalled = false;
    double phase_end_radius = 0.0; // the radius the last sub-solve of the phase ended with
    RestoredPointReading reading;

    // The second-order check.
    bool model_unevaluated = false; // a test of the claim "infeasible" could not evaluate the model
    bool not_stationary = false;    // the last check: the multipliers are not stationary
    Index escapes_this_entry = 0;
    bool second_order_refuted = false;
    SecondOrderCheckState second_order_state = SecondOrderCheckState::kNotRun;
    std::string second_order_detail; // the last check's message detail (limited / refuted exits)
    bool go_on_over_every_row = false;
    std::optional<Vec> lower_x; // over every row; its evaluation is in the solver's units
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

    // The iterate of least violation, measured (measure_least_point).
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
    // Per call: a solve can ask for a restoration more than once.
    st.restoration.moved_x = false;
    st.restoration.duals_cleared = false;
    st.restoration.stopped_in_recovery = false;
    if (mj.passed_before_asking) { // the solve ends at x, which has nothing to restore
        return RestorationOutcome::kRefused;
    }

    // Iterations used so far, those of restorations included.
    const Index spent = iter + 1 + st.record.out.counters.restoration_iters;

    const bool continuation = all_rows;
    if (const auto refused = check_restoration_allowed(st, mj, iter, spent, all_rows)) {
        return *refused;
    }
    st.restoration.used = true;
    if (!continuation) {
        ++st.restoration.entries;
        // The phase can move x and the multipliers, so the refusals in the caller's units are
        // counted anew. A second pass over every row belongs to the same entry.
        st.limits.guard_window.reset();
        emit_message([&] {
            MessageTraceEvent m = make_sqp_message(MessageKind::kRestorationEntered, iter);
            m.a = constraint_violation_l1(st.iterate.ev);
            return m;
        });
        st.restoration.entry_open = true;
    }
    // An exception that leaves the phase closes the entry in the trace, without a violation. A
    // second pass over every row leaves this to the first call, whose entry it is.
    const OnUnwind close_entry_on_exception{
        [&] {
            if (st.restoration.entry_open) {
                emit_restoration_exit(st.restoration, iter, "interrupted", std::nullopt);
            }
        },
        !continuation};

    RestorationPhase ph(
        detail::RestorationStallWindow(opts_.advanced.restoration_stall_factorizations));
    // The point before the phase, for a stop inside it (go_back_to_entry_point). Copied only where
    // such a stop can come.
    if (st.limits.stop_token.stop_possible() ||
        (iteration_callback_ && iteration_scope_ == CallbackScope::kIncludeRestoration)) {
        ph.entry_stash.x = st.iterate.x;
        ph.entry_stash.lambda_e = st.iterate.lambda_e;
        ph.entry_stash.lambda_i = st.iterate.lambda_i;
        ph.entry_stash.at_start = st.iterate.at_start;
        ph.entry_stash.valid = true;
    }

    // RestorationModel calls the wrapped model and takes its slack factors and its start from this
    // evaluation, so the evaluation has to be in the units of that model.
    NlpEval resto_ev = st.iterate.ev;
    seam.to_caller_scale(resto_ev);
    // For the counters. In the solver's units, as `h_r` and `ev_r.f` are, with which they are
    // reported, and at the iterate that asked, which need not be the start of the phase.
    ph.excursion_h_in = constraint_violation_l1(st.iterate.ev);
    ph.excursion_f_in = st.iterate.ev.f;
    const Vec *x_start = pick_phase_start(st, mj, seam, cand, resto_ev);
    // With a reduced equality basis the first pass carries the retained rows only: all rows could
    // bring back the dependence that the basis has removed.
    const NlpModel &phase_model = nlp_assembly.model();
    if (st.subproblem.eqb.basis.reduces() && !all_rows) {
        ph.resto_rows.emplace(phase_model, st.subproblem.eqb.basis.retained());
        resto_ev.ce = ph.resto_rows->restrict(resto_ev.ce);
        resto_ev.Je = ph.resto_rows->restrict(resto_ev.Je);
    }
    ph.resto_base = ph.resto_rows ? static_cast<const NlpModel *>(&*ph.resto_rows) : &phase_model;
    // kModelThenRegularized: the first sub-solve uses the Hessian of the model. If a failed
    // subproblem ends it, the phase can start again with the regularized one (restart_regularized).
    // Not with a quasi-Newton matrix.
    ph.regularize_on_failure =
        opts_.advanced.restoration_curvature == SqpRestorationCurvature::kModelThenRegularized &&
        opts_.hessian_mode == SqpHessianMode::kExact;
    // With the assembly's threshold for absent bounds, so that the start is moved into the box that
    // the solver reads.
    ph.feasibility.emplace(*ph.resto_base, *x_start, resto_ev, false,
                           nlp_assembly.infinite_bound());
    set_phase_options(st, nlp_assembly, cand, spent, ph);
    // For the phase's stall test (RestorationStallWindow).
    ph.phase_work_entry = detail::restoration_work(st.record.out.counters, kernel_alone());
    // Kept over every run of this entry: a restart, an escape, the second pass.
    if (!continuation) {
        st.restoration.least_point = {};
    }
    ph.rs = run_phase(st, nlp_assembly, ph, *ph.feasibility, ph.ropts.common.max_iterations,
                      ph.regularize_on_failure);

    fold_phase(st.record, ph.rs, *ph.feasibility);

    ph.phase_wrapper = &*ph.feasibility;
    restart_regularized(st, nlp_assembly, ph);
    // The second-order check, where the phase would claim infeasibility
    // (second_order_certificate.h). It comes before the other tests of that claim
    // (decide_restoration_status): where those refuse it, a lower point that is found here still
    // leads on.
    ph.reading = read_phase(st, seam, ph);
    ph.escapes_this_entry = continuation ? st.restoration.escapes_carry : 0;
    check_restored_point(st, mj, seam, nlp_assembly, iter, ph);
    // The stop token has ended the phase. An answer that the callback gave on its last row then
    // means nothing (LimitState::stop_return_best).
    if (ph.rs.status == SolveStatus::kInterrupted &&
        (!st.limits.interrupted || ph.sub_reason == StopReason::kStopRequested)) {
        st.limits.interrupted = true;
        st.limits.token_interrupt = true;
    }
    ph.stopped_in_recovery = ph.rs.status == SolveStatus::kInterrupted && ph.entry_stash.valid;
    // A callback asked to stop on the last row of a phase that had already converged.
    ph.latch_is_phase_terminal_stop =
        st.limits.interrupted && ph.rs.status == SolveStatus::kOptimal;
    ph.rs_lambda_e = std::move(ph.reading.lambda_e);
    ph.x_r = std::move(ph.reading.x);
    ph.ev_r = std::move(ph.reading.ev);
    ph.kkt_r = std::move(ph.reading.kkt);
    ph.entry_gates = mj.feasibility_gates();

    // The phase can end at a worse point than one of its iterates. The one of least violation can
    // take its place if it is feasible; if not, an end that claims nothing can report it
    // (adopt_least_point). Least in the largest violation over every row, not in the sum that the
    // phase minimizes. Not read where it is the end of the phase or the point before it.
    const auto same = [](const Vec &a, const Vec &b) {
        return a.size() == b.size() && (a.array() == b.array()).all();
    };
    ph.least_unread = st.restoration.least_point.x.size() == seam.n() &&
                      !same(st.restoration.least_point.x, ph.x_r) &&
                      !same(st.restoration.least_point.x, st.iterate.x);
    // Before the resume test, so that the solve can go on from it.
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
    ph.gates_r = feasibility_at(st, mj, seam, ph.x_r, ph.ev_r, ph.kkt_r);

    // The dropped rows depend on the retained ones only to first order, and at the point of the
    // split. So a pass over the retained rows can end with a dropped row violated, or at a point no
    // better than the one before the phase. Then a pass over every row can follow.
    ph.iterations_left =
        iter + 1 + st.record.out.counters.restoration_iters < st.limits.eff_max_iter;
    const bool better_than_entry =
        ph.gates_r.improves_on(ph.entry_gates, opts_.common.feasibility_tol);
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

    // Feasible as the convergence test measures it, in the norm and the tolerances of that test,
    // and on a scaled solve in both units.
    //
    // A phase can also resume at a point that is not feasible, if its violation fell to a fraction
    // of that before the phase (restoration_resume_reduction), as a filter method leaves its
    // restoration (Waechter and Biegler 2006, Sec. 3.3). The bounds must hold to the tolerance.
    const double box_r = box_violation_l1(ph.x_r, seam.lower(), seam.upper());
    const bool feasible_resume = ph.gates_r.within(opts_.common.feasibility_tol);
    // The measure of the claim: decide_restoration_status reads `optimal_claims` too.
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
    // A claim about the constraints does not need the objective, a resume does.
    if (!objective_finite(ph.ev_r) &&
        !(ph.rs.status == SolveStatus::kOptimal && ph.optimal_claims && !feasible_resume)) {
        return leave_unusable_point(st, mj, seam, ph, iter);
    }
    // Not after a stop inside the phase: leave_phase_without_resume then puts back the point before
    // it.
    if ((feasible_resume || reduction_resume) && !ph.stopped_in_recovery) {
        return resume_at_restored_point(st, iter, ph, reduction_resume);
    }

    return leave_phase_without_resume(st, mj, seam, nlp_assembly, iter, ph);
}

std::optional<SqpSolverImpl::RestorationOutcome>
SqpSolverImpl::check_restoration_allowed(SolveState &st, const MajorState &mj, Index iter,
                                         Index spent, bool all_rows) {
    const bool entry_admissible = detail::restoration_entry_admissible(
        st.restoration.entries, opts_.advanced.max_restoration_entries,
        st.record.out.counters.steps_accepted, st.restoration.accepted_at_resume);
    // The second pass over every row belongs to an entry that was admitted already.
    const bool continuation = all_rows;
    if (!continuation && (!allow_restoration_ || !entry_admissible)) {
        emit_message([&] {
            MessageTraceEvent m = make_sqp_message(MessageKind::kRestorationRefused, iter);
            m.s = !allow_restoration_ ? "nested" : "entry_rule";
            return m;
        });
        // Not kInfeasible: no phase has run, and the point can even be feasible.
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
        set_restoration_exit(st.restoration, SolveStatus::kIterationLimit, StopReason::kNone);
        st.restoration.kkt = mj.kkt;
        st.restoration.f = st.iterate.ev.f;
        return RestorationOutcome::kRefused;
    }
    return std::nullopt;
}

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
    // An offered point is taken only if its violation is below that of the iterate, both in the
    // units of the wrapped model. `continue_from` is taken without that.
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
            // Not measured yet. The wrapper needs the derivatives too, so they are asked for at
            // once.
            ev_cand =
                trial_full(seam, *cand.x, st.iterate.lambda_e, st.iterate.lambda_i,
                           st.record.out.evaluation_errors, "at a restoration start candidate");
            ++st.record.out.counters.evals_full;
            seam.to_caller_scale(ev_cand);
            take = ev_cand.all_finite && jacobian_values_finite(ev_cand) &&
                   constraint_violation_l1(ev_cand) < h_entry;
        } else if (cand.values_ev->all_finite) {
            NlpEval probe = *cand.values_ev;
            seam.to_caller_scale(probe);
            if (constraint_violation_l1(probe) < h_entry) {
                // The evaluation that was counted as one of values becomes a full one. A failure of
                // the derivatives is counted here, unless it was already, at the same trial point.
                std::string cand_failure;
                refresh_derivatives_at(seam, *cand.values_ev, *cand.x, cand_failure);
                if (!mj.trial_derivatives_counted) {
                    note_derivative_failure(st.record.out.evaluation_errors, *cand.values_ev,
                                            cand_failure, "at a restoration start candidate");
                }
                ++st.record.out.counters.evals_full;
                --st.record.out.counters.diagnostics.evals_values;
                // Also where the test below refuses the point: the model was asked.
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
            // This row is pushed after enter_restoration returns.
            mj.row.restoration_seed_used = true;
        }
    }
    return x_start;
}

void SqpSolverImpl::set_phase_options(SolveState &st, NlpModelAssembly &nlp_assembly,
                                      const RestorationCandidate &cand, Index spent,
                                      RestorationPhase &ph) {
    ph.ropts = opts_;
    // The choice of this solve, which the options of the phase could make differently.
    ph.ropts.experimental.set("sqp.active_set_kernel", kernel_alone());
    // The threshold with which this solve's assembly has read the bounds, and not the option.
    ph.ropts.common.infinite_bound = nlp_assembly.infinite_bound();
    // The factors of this solve are not made for the phase's problem. Without scaling its row
    // multipliers are in the caller's units: `multipliers_are_caller_scale` and
    // fault_of_infeasible_claim rest on this.
    ph.ropts.row_scaling = false;
    // On a column-scaled solve the model that the phase wraps is the scaled one already.
    ph.ropts.column_scaling = SqpColumnScaling::kOff;
    ph.ropts.advanced.make_strategy = {};
    // So that a phase which does not converge can hand back its best point, by its own order
    // (restoration_best_improves), and not the last one.
    ph.ropts.common.return_best = ReturnBest::kOnAnyNonOptimal;
    ph.ropts.advanced.equality_basis = false;
    // A phase is solved by the active-set engine or by the kernel, whatever mode the solve has.
    ph.ropts.qp_mode = QpMode::kWalk;
    // Without this the elastic QPs of the phase could still go to the interior-point engine.
    ph.ropts.advanced.elastic_rung_engine = SqpElasticRungEngine::kWalk;
    // A radius that has collapsed says something about the model of the solve, not about that of
    // the phase.
    ph.ropts.trust_region_initial = std::isfinite(st.iterate.delta)
                                        ? std::max(st.iterate.delta, restoration_restart_radius())
                                        : opts_.trust_region_max;
    ph.ropts.trust_region_max = std::max(opts_.trust_region_max, ph.ropts.trust_region_initial);
    ph.phase_radius = ph.ropts.trust_region_initial;
    ph.ropts.trust_region_initial = std::min(ph.phase_radius, cand.radius_limit);
    // What is left of the limit of the whole solve, which a budget of the call can have made
    // tighter than the option.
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
    // Work and time too: what is left of the limits of the whole solve.
    if (opts_.common.max_factorizations) {
        phase_opts.common.max_factorizations = std::max<Index>(
            0, *opts_.common.max_factorizations - st.record.out.counters.factorizations);
    }
    if (opts_.common.time_limit_seconds) {
        const double spent_s = seconds_since(st.limits.limit_clock_start);
        phase_opts.common.time_limit_seconds = std::max(*opts_.common.time_limit_seconds - spent_s,
                                                        std::numeric_limits<double>::min());
    }
    // With the kernel the violation itself judges the steps (RestorationViolationStrategy).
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
    // The labels must differ between the runs of a phase, its entries and the solves of this
    // object.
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
    sub.dump_solver_id_ = dump_solver_id_;
    sub.engine_->set_dump(qp_dump_config(phase_opts, dump_solver_id_));
    sub.phase_.step_limit_block = ph.resto_base->n();
    sub.phase_.step_limit_factors = column_units_;
    sub.phase_.column_units = column_units_;
    if (ph.ropts.hessian_mode == SqpHessianMode::kLbfgsDamped) {
        sub.phase_.qn_vars = ph.resto_base->n();
    }
    // With feasibility_tol alone for the slacks, a violated row could pass as one that is met, and
    // the phase converge without a multiplier for it.
    sub.phase_.bound_tol = wrapper.bound_activity_tolerance(opts_.common.feasibility_tol);
    sub.trace_statistics_ = trace_statistics_;
    sub.attach_trace(ipqp_trace_);
    // The rows of the phase reach the callback through this function: one level deeper, with the
    // event count and the clock of this solve. A stop is recorded on this solve too. Since
    // invoke_iteration_callback reads the callback at each call, one that was replaced meanwhile is
    // the new one; a change of the payload is pushed down (push_payload_to_restoration_sub).
    if (iteration_callback_ && iteration_scope_ == CallbackScope::kIncludeRestoration) {
        sub.set_iteration_callback(
            [this, &st](const IterationEvent &e) {
                // On a column-scaled solve the first variables of the phase are the scaled ones, so
                // x and the multipliers of the bounds are mapped there. The slacks and the
                // multipliers of the rows have no column factor.
                const Vec *d = this->column_units_;
                const Index sub_depth = e.sqp ? e.sqp->depth : 0;
                const bool map = d != nullptr && sub_depth == 0;
                const Index nd = map ? d->size() : 0;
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
                // Not called directly: a callback may replace or remove itself while it runs.
                const CallbackAction action = this->invoke_iteration_callback(nested);
                if (action != CallbackAction::kContinue) {
                    st.limits.interrupted = true;
                    st.limits.stop_return_best = action == CallbackAction::kStopReturnBest;
                }
                return action;
            },
            iteration_payload_);
    }
    // Cleared also where the sub-solve throws, because `sub` does not outlive this function.
    restoration_sub_ = &sub;
    const OnExit active_sub_guard{[this] { restoration_sub_ = nullptr; }};
    SolveBudget sub_budget;
    sub_budget.stop = st.limits.stop_token;
    SqpResult phase_result;
#ifdef HVEN_TESTING
    // So that the test hooks can tell the answers of a phase from those of the solve
    // (ladder_testing.h).
    struct SubDriverDepth {
        SubDriverDepth() { ++detail::testing::SqpLadderSeam::sub_driver_depth; }
        ~SubDriverDepth() { --detail::testing::SqpLadderSeam::sub_driver_depth; }
    } const seam_sub_driver_depth;
#endif
    // The patterns of this solve's own assembly, extended by the slacks.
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
        // Before the assembly is built: that is part of the phase.
        const auto phase_entry = std::chrono::steady_clock::now();
        NlpModelAssembly phase_assembly{borrow_model(wrapper), phase_opts.common.infinite_bound,
                                        phase_patterns};
        phase_result =
            sub.solve_from_entry(phase_assembly, wrapper.start_point(), sub_budget, phase_entry);
    } catch (...) {
        // The work that was done before the exception is counted too. Nothing here may throw over
        // the exception in flight.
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
    // The work of the phase is added. `steps_accepted` and `rejected_steps` are not: they tell what
    // happened to the iterate of this solve, and the phase moved a point of its own problem. Its
    // iterations have a counter of their own.
    record.out.counters.restoration_iters += phase.counters.major_iters;
    record.out.counters.qp_minor_iters += phase.counters.qp_minor_iters;
    fold_walk_work(record.out.counters, phase.counters);
    record.row_work_base_minor += phase.counters.qp_minor_iters; // not the work of this solve's row
    record.row_work_base_fact += phase.counters.factorizations;
    detail::fold_qp_inexact_counters(record.out.counters, phase.counters);
    detail::fold_qp_second_order_counters(record.out.counters, phase.counters);
    detail::accumulate_cycle_proof_counters(record.out.counters.diagnostics,
                                            phase.counters.diagnostics);
    {
        // These two slots hold a maximum, and += would add them.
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
    // Not `qp_failures_routed` and `qp_failures_in_a_row_peak`: like the rejected steps they tell
    // of the iterate of this solve.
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
    // `restoration_entries` and its record are left out: no phase enters a restoration of its own.
    record.out.counters.soc_steps += phase.counters.soc_steps;
    record.out.counters.diagnostics.soc_applied += phase.counters.diagnostics.soc_applied;
    record.out.counters.diagnostics.soc_qp_infeasible +=
        phase.counters.diagnostics.soc_qp_infeasible;
    record.out.counters.diagnostics.soc_rejected += phase.counters.diagnostics.soc_rejected;
    record.out.counters.elastic_activations += phase.counters.elastic_activations;
    record.out.counters.diagnostics.elastic_escalations +=
        phase.counters.diagnostics.elastic_escalations;
    for (const auto field : {&SqpDiagnosticCounters::elastic_from_ipqp_escape,
                             &SqpDiagnosticCounters::ipqp_suspicion_disproved,
                             &SqpDiagnosticCounters::ipqp_fallback_rung_b,
                             &SqpDiagnosticCounters::elastic_rho0_ceiling_hits,
                             &SqpDiagnosticCounters::elastic_floor_retries}) {
        record.out.counters.diagnostics.*field += phase.counters.diagnostics.*field;
    }
    record.out.counters.evals_full += phase.counters.evals_full;
    record.out.counters.diagnostics.evals_values += phase.counters.diagnostics.evals_values;
    // The evaluations that the wrapper made itself for the regularized curvature.
    record.out.counters.diagnostics.evals_values += wrapper.curvature_residual_evals();
    record.out.counters.diagnostics.crash_seeded_rows +=
        phase.counters.diagnostics.crash_seeded_rows;
    record.out.counters.diagnostics.crash_seeded_bounds +=
        phase.counters.diagnostics.crash_seeded_bounds;
    // But for the cuts of negative multipliers (sweep_negative_face_prices) these two groups are
    // the work of engines that a phase does not use (set_phase_options).
    accumulate_ssn_counters(record.out.counters.diagnostics.ssn, phase.counters.diagnostics.ssn);
    accumulate_ipqp_counters(record.out.counters.diagnostics.ipqp, phase.counters.diagnostics.ipqp);
    fold_restoration_qn_counters(record.out.counters, phase.counters);
    // The counters of the full steps after a warm start are left out: a phase starts cold.
    record.out.counters.diagnostics.restoration_curvature_switches +=
        phase.counters.diagnostics.restoration_curvature_switches;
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

// The multipliers are 0 on the rows that the phase did not carry. The objective can be missing at
// the point handed back: `kkt.finite` does not tell (evaluate_kkt_without_objective),
// objective_finite does.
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
    // Not expected to move anything: the bounds of the phase are these. The counter shows if it
    // does.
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
    // After an escape the radius is taken from half the way to the lower point, in the largest
    // component: with its old radius the phase could step back to the refuted point and be refuted
    // there until no escape is left. A rule of experience; the radius can grow again.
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
            // The phase has no multiplier for a dropped row, so nothing is claimed here.
            ph.go_on_over_every_row = true;
            break;
        }
        const bool exact_hessian =
            opts_.hessian_mode == SqpHessianMode::kExact && ph.resto_base->has_hessian();
        // If each dropped row is met to feasibility_tol, the check runs over the retained rows. A
        // refutation over them does not carry over to all rows, because a dropped row can rise
        // along the direction. A pass speaks of the retained rows only: the violation over all rows
        // can still fall by what the dropped rows are violated by.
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
            ++c.evals_full; // also where it fails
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
            // A limit inside the check ends the solve as if it had stopped the sub-solve: there is
            // no verdict.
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
    // The phase has found no multiplier for a dropped row and can converge with such a row
    // violated, so a claim of infeasibility is measured on the rows that it carried.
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
    // Asked before the check has done any work, too. A callback's stop on the last row of the
    // converged phase counts like a request of the token.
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
    // In the caller's units, in which the phase ran.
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
        // Also if the check throws. It is then not counted as a check, because it had no outcome.
        const OnUnwind fold_on_exception{fold_check_work, true};
        detail::check_restoration_second_order(check, so);
    }
    fold_check_work();
    return so;
}

// A lower point over the retained rows can lie lower over every row too. Then it can be an escape,
// from which the phase goes on over every row. In the caller's units; a value that is not finite is
// not lower. The pass over every row does not ask this, so an entry keeps one such point at most.
bool SqpSolverImpl::violation_is_lower_over_every_row(AssemblyEvalSeam &seam,
                                                      NlpModelAssembly &nlp_assembly,
                                                      const RestorationPhase &ph, SqpCounters &c,
                                                      detail::SecondOrderCheckResult &so) {
    NlpEval rows = ph.reading.ev;
    seam.to_caller_scale(rows);
    const double h_here = constraint_violation_l1(rows);
    ++c.diagnostics.evals_values; // also where it fails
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
    // Inside the bounds, as in read_phase.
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

SqpSolverImpl::RestorationOutcome
SqpSolverImpl::leave_unusable_point(SolveState &st, MajorState &mj, AssemblyEvalSeam &seam,
                                    RestorationPhase &ph, Index iter) {
    // A value that is needed at the point handed back is missing. The solve ends at the point
    // before the phase, with multipliers 0; after a stop go_back_to_entry_point puts them back.
    st.iterate.lambda_e.setZero();
    st.iterate.lambda_i.setZero();
    set_restoration_exit(st.restoration, SolveStatus::kNumericalError,
                         StopReason::kRestorationNonFinite);
    st.restoration.kkt = mj.kkt;
    st.restoration.f = st.iterate.ev.f;
    st.restoration.duals_cleared = true;
    emit_restoration_exit(st.restoration, iter, "non_finite", std::nullopt);
    if (ph.stopped_in_recovery) {
        go_back_to_entry_point(st, mj, ph);
        return RestorationOutcome::kExited;
    }
    // Or at the iterate of least violation, if that is lower.
    adopt_least_point(st, mj, seam, ph, std::numeric_limits<double>::infinity());
    if (ph.latch_is_phase_terminal_stop) {
        st.limits.interrupted = false;
        st.limits.stop_return_best = false;
    }
    return RestorationOutcome::kExited;
}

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

// With the phase's multipliers at that point. A comparison with a NaN refuses it.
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
    // The same entry: no end is reported, and the escapes used so far count on.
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
    // From the iterate. An offered point is not offered again: its evaluation may have been moved
    // from (pick_phase_start).
    return enter_restoration(st, mj, seam, nlp_assembly, iter, RestorationCandidate{},
                             /*all_rows=*/true);
}

namespace {

// For the report. Each call overwrites the values of the one before. The status is that of the
// sub-solve, before this solve decides how it ends itself.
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
    // Before `ev_r` is moved from.
    record_restoration_excursion(st.record.out.counters, ph.excursion_h_in, ph.h_r,
                                 ph.excursion_f_in, ph.ev_r.f, ph.rs.status, ph.kkt_r.feasibility);
    st.iterate.x = ph.x_r;
    st.iterate.ev = std::move(ph.ev_r);
    st.iterate.at_start = false;
    st.iterate.derivative_failure.clear();
    // Those of the phase belong to a problem without this objective.
    st.iterate.lambda_e.setZero();
    st.iterate.lambda_i.setZero();
    // Not reset(): the funnel computes its new width from the old one. This also ends the full
    // steps after a warm start, hence `full_step_funnel` below.
    st.globalization.strategy->resume_from_restoration(ph.h_r);
    st.subproblem.asked.clear();
    st.iterate.x_stood = false;
    st.iterate.way_down_here = false;
    kernel_counts_.forget_way_down();
    // After a resume on a sufficient fall of the violation the point can lie above that width.
    if (auto *funnel = dynamic_cast<FunnelStrategy *>(st.globalization.strategy.get())) {
        funnel->admit_restored_point(ph.h_r);
    }
    // A later restoration needs a step accepted after this (restoration_entry_admissible).
    st.restoration.accepted_at_resume = st.record.out.counters.steps_accepted;
    st.globalization.full_step_funnel = nullptr;
    st.iterate.delta = restoration_restart_radius();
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
    // The seed describes the active set at the point that is left.
    st.subproblem.have_seed = false;
    // The pairs describe the curvature around the point that is left.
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
    // The record is of the point at which the phase ended, whichever this exit reports.
    record_restoration_excursion(st.record.out.counters, ph.excursion_h_in, ph.h_r,
                                 ph.excursion_f_in, ph.ev_r.f, ph.rs.status, ph.kkt_r.feasibility);
    // For the exit below that goes back to it.
    Vec entry_x = st.iterate.x;
    Vec entry_lambda_e = st.iterate.lambda_e;
    Vec entry_lambda_i = st.iterate.lambda_i;
    const bool entry_at_start = st.iterate.at_start;
    st.iterate.x = ph.x_r;
    st.iterate.ev_lags_x = true;
    st.iterate.at_start = false;
    st.restoration.moved_x = true;
    st.iterate.lambda_e = ph.rs_lambda_e;
    st.iterate.lambda_i = detail::engine_rows(ph.rs).lambda_i;
    st.restoration.multipliers_are_caller_scale = true;
    st.restoration.kkt = ph.kkt_r;
    // The bound multipliers of the phase's problem. Those in `kkt_r` come from the gradient of this
    // solve's Lagrangian, which contains the objective, and a statement about the violation must
    // not.
    st.restoration.kkt.z = ph.phase_wrapper->original_x(ph.rs.z);
    st.restoration.f = ph.ev_r.f;
    st.restoration.diag = stash_declared_diagnostics(
        ph.ev_r, st.restoration.kkt, ph.x_r, detail::engine_rows(ph.rs).lambda_i, seam.lower(),
        seam.upper(), true, opts_.common.feasibility_tol);
    decide_restoration_status(st, seam, nlp_assembly, ph);
    // An infeasible verdict speaks of the point at which the phase ended, so that one stays.
    const bool reports_least = st.restoration.status != SolveStatus::kInfeasible &&
                               !ph.stopped_in_recovery &&
                               adopt_least_point(st, mj, seam, ph, ph.gates_r.reported());
    // A phase minimizes the sum of the violations, and the largest one can rise meanwhile. An end
    // that has failed to restore does not report a point with a larger one than before the phase.
    // An infeasible verdict keeps its point; one that the second-order check has refuted does not.
    // A stalled end says nothing about the constraints, so it does not report a point without an
    // objective either.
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
        // So that the final measurement of a scaled solve does not ask for them again.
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
        // The stop came on the last row of a phase that had already converged, and no second-order
        // check was due. It does not change how the solve ends.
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
        // The phase has passed its own first-order test, which is a test to a tolerance and no
        // proof. Within twice feasibility_tol it can leave a violated row without a multiplier, so
        // nothing is claimed there. `infeasibility_certified` is decided later
        // (prove_returned_infeasibility).
        if (!ph.optimal_claims) {
            set_restoration_exit(st.restoration, SolveStatus::kNumericalError,
                                 StopReason::kRestorationNoClaim);
            break;
        }
        if (!ph.second_order_refuted) {
            // Tested over every row, with the multipliers that are returned.
            detail::InfeasibleExitFault fault =
                fault_of_infeasible_claim(st, seam, ph.x_r, ph.ev_r, st.iterate.lambda_e,
                                          st.iterate.lambda_i, st.restoration.kkt.z);
            // No claim without the second-order check, whatever kept it from running: a later proof
            // about the linearized constraints does not replace it. Where a feasible point is held,
            // the status below tells more.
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
        // No infeasibility is claimed once a feasible point is held (feasible_point_held).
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
        // For prove_returned_infeasibility. A scaled solve takes them from its final measurement.
        if (!ph.second_order_refuted && !seam.scaling().active && column_caller_seam_ == nullptr) {
            finish_record_.returned_rows = detail::linearized_rows(ph.x_r, ph.ev_r);
        }
        break;
    case SolveStatus::kIterationLimit:
        set_restoration_exit(st.restoration, SolveStatus::kIterationLimit, StopReason::kNone);
        break;
    case SolveStatus::kWorkLimit:
        // The phase's own stall test has ended it, not a limit of the caller.
        if (ph.phase_stalled) {
            set_restoration_exit(st.restoration, SolveStatus::kStalled,
                                 StopReason::kRestorationStalled);
            break;
        }
        [[fallthrough]];
    case SolveStatus::kTimeLimit:
        // The sub-solve had what was left of this solve's limit, so this solve has reached it.
        set_restoration_exit(st.restoration, ph.rs.status, StopReason::kNone);
        break;
    case SolveStatus::kInterrupted:
        set_restoration_exit(st.restoration, SolveStatus::kInterrupted, StopReason::kCallbackStop);
        break;
    case SolveStatus::kStalled:
        // Without a reason: one of its own subproblems came up again.
        if (ph.sub_reason == StopReason::kNone) {
            set_restoration_exit(st.restoration, SolveStatus::kStalled, StopReason::kNone,
                                 fmt::format("in restoration: {}", ph.sub_detail));
            break;
        }
        [[fallthrough]];
    case SolveStatus::kInfeasible:
    case SolveStatus::kNumericalError:
    // With a reason, such as the least radius, it has failed to restore, as with a numerical error.
    // kInfeasible, kAcceptable and kDiverging are not expected from a phase.
    case SolveStatus::kAcceptable:
    case SolveStatus::kDiverging:
        set_restoration_exit(st.restoration, SolveStatus::kNumericalError,
                             StopReason::kRestorationFailed,
                             describe_sub_solve_failure(ph.sub_reason, ph.sub_detail));
        break;
    }
}

// The rows and their multipliers are in the caller's units, in which the phase ran; x and the
// bounds in those of the solve.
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
    // A slope that a bound takes up is the multiplier of that bound, so its product with the
    // distance from the bound must be zero too: over the bounds active in the solve's variables
    // and, if these are scaled, over those active in the caller's.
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
    // What the bound multipliers leave of the slope, in every component. Infinite bounds, so that
    // none can take it up.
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

// The relative end test once more, with the second derivatives of the rows, which can only make it
// stricter. Last, because it costs a Hessian. Only with the model's own: a quasi-Newton matrix says
// nothing about the rounding of a row. Where that fails, `model_unevaluated` is set and no
// infeasibility is claimed.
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

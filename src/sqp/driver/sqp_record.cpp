// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// sqp_record.cpp -- most of what a solve reports while it runs: history rows, trace lines, events
// for the callback, many of the counters, the report of the scaling.
// Not here: adding up the counters of an engine (sqp_qp_engines.cpp), the message of a failed
// subproblem (sqp_qp_failure.cpp), the result (sqp_termination.cpp).

#include "sqp_record.h"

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

#include <hven/detail/solver/callback_rows.h>
#include <hven/detail/solver/result_message.h>
#include <hven/detail/sqp/ladder_testing.h>
#include <hven/detail/sqp/qp_inexact_acceptance.h>
#include <hven/detail/sqp/sqp_engine_selection.h>
#include <hven/detail/sqp/sqp_solver_impl.h>

#include "sqp_evaluation.h"
#include "sqp_solver_internal.h"

namespace hven::detail {

// The scaling as the result reports it, for an end in `finish` and for one at a point that cannot
// be evaluated (end_major_at_nonfinite_point). `kkt` is the measurement at the returned point in
// the space of the solve: `scaled_kkt_residual` is defined there.
void record_scaling_report(SqpResult &out, const detail::ProblemScaling &sc, const SqpKkt &kkt) {
    out.scaling.active = sc.active;
    out.scaling.objective = sc.obj;
    out.scaling.row_max = sc.row_max();
    out.scaling.row_min = sc.row_min();
    out.scaling.scaled_kkt_residual = kkt.finite && !std::isnan(kkt.stationarity)
                                          ? kkt.residual()
                                          : std::numeric_limits<double>::quiet_NaN();
}

// Access to a counter that is written only where there is something to count.
Index &counter_on_use(ExperimentalCounters &xc, std::size_t slot) {
    detail::ExperimentalCounterAccess::mark_written(xc, slot);
    return detail::exp_slot(xc, slot);
}

QpTraceOutcome trace_outcome_of(QpStatus status) {
    return status == QpStatus::kOptimal ? QpTraceOutcome::kOptimal : QpTraceOutcome::kEscaped;
}

void emit_qp_mode_line(TraceSink *sink, QpTraceMode mode, QpTraceOutcome outcome,
                       QpTraceModeSite site, Index iters) {
    if (sink == nullptr) {
        return;
    }
    QpModeTraceEvent mev;
    mev.mode = mode;
    mev.outcome = outcome;
    mev.iters = iters;
    mev.site = site;
    sink->on_qp_mode(mev);
}

std::string keeping_the_move_note(std::string why, const std::string &held) {
    if (held.find(kMovedOntoBoundsNote) != std::string::npos) {
        why += std::string("; ") + kMovedOntoBoundsNote;
    }
    return why;
}

// The settings for the dump of QPs. `solver_id` names the solver; that of a restoration phase has
// the id of the solver around it.
QpDumpConfig qp_dump_config(const SqpOptions &o, std::uint64_t solver_id) {
    QpDumpConfig cfg;
    cfg.dir = o.advanced.qp_dump_directory;
    cfg.policy = o.advanced.qp_dump_policy;
    cfg.solver_id = solver_id;
    return cfg;
}

// The file name of the next QP that `engine` writes.
void tag_qp_dump(const QpEngine &engine, bool sub_driver, Index major, const char *site) {
    if (!engine.dump_enabled()) {
        return;
    }
    QpDumpTag t;
    t.depth = sub_driver ? 1 : 0;
    t.major = major;
    t.site = site;
    engine.set_dump_tag(std::move(t));
}

/// The configured mode. A value without a name counts as kWalk, as dispatch_subproblem treats it.
QpTraceMode trace_mode_of(QpMode mode) {
    switch (mode) {
    case QpMode::kWalk:
        return QpTraceMode::kWalk;
    case QpMode::kSsn:
        return QpTraceMode::kSsn;
    case QpMode::kIpqp:
        return QpTraceMode::kIpqp;
    }
    return QpTraceMode::kWalk;
}

/// The opening trace line of a solve.
SolveBeginTraceEvent make_solve_begin_event(const SqpOptions &opts, const AssemblyEvalSeam &seam,
                                            const ProblemStatistics &statistics) {
    SolveBeginTraceEvent ev;
    ev.engine = TraceEngine::kSqp;
    ev.statistics = statistics;
    ev.optimality_tol = opts.common.optimality_tol;
    ev.feasibility_tol = opts.common.feasibility_tol;
    ev.max_iterations = opts.common.max_iterations;
    SqpSolveBeginInfo info;
    info.equality_rows = seam.me();
    info.inequality_rows = seam.mi();
    info.qp_mode = trace_mode_of(opts.qp_mode);
    info.working_set_algebra = opts.qp.working_set_algebra;
    info.hessian_mode = opts.hessian_mode;
    info.row_scaling = opts.row_scaling;
    info.column_scaling = opts.column_scaling;
    ev.sqp = info;
    return ev;
}

/// The statistics for a solve that did not come through a Problem.
ProblemStatistics census_from_seam(const AssemblyEvalSeam &seam, Index absent_bounds) {
    ProblemStatistics st;
    const VariableBoundCensus box = census_variable_bounds(seam.lower(), seam.upper(), seam.n());
    st.variables = seam.n();
    st.free_variables = box.vars_free;
    st.lower_bounded_variables = box.vars_lower_only;
    st.upper_bounded_variables = box.vars_upper_only;
    st.boxed_variables = box.vars_ranged;
    st.fixed_variables = box.vars_fixed;
    st.constraints = seam.me() + seam.mi();
    st.equality_rows = seam.me();
    st.upper_bounded_rows = seam.mi(); // the split form's rows are c_I(x) <= 0
    st.absent_bounds = absent_bounds;
    return st;
}

// Counts a rejected step by its cause and by its place in the row of rejections at this iterate,
// from 1. `rejected_steps` is counted by the caller.
void count_rejection(SqpCounters &c, detail::RejectCause cause, Index run_position) {
    switch (cause) {
    case detail::RejectCause::kFunnelCeiling:
        ++c.diagnostics.reject_funnel_ceiling;
        break;
    case detail::RejectCause::kArmijo:
        ++c.diagnostics.reject_f_armijo;
        break;
    case detail::RejectCause::kFunnelDecrease:
        ++c.diagnostics.reject_h_funnel;
        break;
    case detail::RejectCause::kNone: // a failed subproblem
        ++c.diagnostics.reject_qp_failed;
        break;
    case detail::RejectCause::kNonFinite:
    case detail::RejectCause::kUnclassified:
        ++c.diagnostics.reject_other;
        break;
    }
    const std::size_t last = c.diagnostics.rejection_run_histogram.size() - 1;
    ++c.diagnostics.rejection_run_histogram[std::min(
        static_cast<std::size_t>(std::max<Index>(run_position, 1)) - 1, last)];
}

void SqpSolverImpl::count_rejected_step(SolveState &st, detail::RejectCause cause) {
    ++st.iterate.rejections_at_iterate;
    ++st.iterate.counted_run_at_iterate;
    ++st.record.out.counters.rejected_steps;
    count_rejection(st.record.out.counters, cause, st.iterate.counted_run_at_iterate);
}

static IterationTier tier_of(QpTraceMode mode) {
    return mode == QpTraceMode::kIpqp  ? IterationTier::kIpqp
           : mode == QpTraceMode::kSsn ? IterationTier::kSsn
                                       : IterationTier::kWalk;
}

// The second-order report for the row: that of an optimal answer, and that of an inexact one, also
// where it was refused. For reporting only.
std::optional<detail::QpSecondOrderReport> report_of(const QpSolution &qs) {
    if (qs.status == QpStatus::kOptimal || qs.inexact_reason.has_value()) {
        return qs.second_order;
    }
    return std::nullopt;
}

static SqpIterationInfo sqp_iteration_info(const SqpMajorRow &r, const SqpMajorRow *prev,
                                           Index depth) {
    SqpIterationInfo info;
    info.depth = depth;
    info.trust_radius = r.tr_radius;
    info.violation_l1 = r.violation_l1;
    if (prev == nullptr) {
        return info;
    }
    const SqpMajorRow &p = *prev;
    info.qp_solved = p.qp_solved;
    if (p.qp_solved) {
        info.verdict = p.verdict;
        info.regularization_dual = p.mu;
        info.qp_status = p.qp_status;
        info.qp_inexact_reason = p.qp_inexact_reason;
        info.qp_inexact_disposition = p.qp_inexact_disposition;
        info.qp_minor_iterations = p.qp_minor_iters;
        info.qp_second_order =
            p.qp_second_order ? std::optional(p.qp_second_order->value) : std::nullopt;
        assert(detail::qp_inexact_row_identities_hold(p.qp_status, p.qp_inexact_reason,
                                                      p.qp_inexact_disposition));
    }
    assert(detail::qp_second_order_row_identities_hold(
        info.qp_solved, info.qp_inexact_reason, info.qp_second_order,
        p.qp_solved && p.qp_second_order ? std::optional(p.qp_second_order->diagnostics)
                                         : std::nullopt));
    info.active_set_size = p.active_rows + p.active_lower_sides + p.active_upper_sides;
    info.elastic = p.elastic_applied;
    info.trust_region_binding = p.radius_binding;
    info.step_limit_binding = p.cap_binding;
    return info;
}

// The one place where a record is made: the history, the callback, the trace and the best iterate
// take theirs from here.
//
// A record is the point of its row and the attempt that led there. That attempt is in the row
// before, `prev`, which is null for the first record; `reached_norm` is the distance between the
// two points. `r`'s own attempt is for the next record. After a restoration phase the record has
// the tier kRestoration and shows the attempt that had asked for the phase.
IterationRecord make_sqp_iteration_record(const SqpMajorRow &r, const SqpMajorRow *prev,
                                          QpTraceMode prev_mode, std::optional<double> reached_norm,
                                          Index major, QpTraceMode configured_mode, Index depth) {
    IterationRecord rec;
    rec.iteration = major;
    rec.recovering = depth >= 1;
    const bool through_restoration = prev != nullptr && prev->restoration_entered;
    if (depth >= 1 || through_restoration) {
        rec.tier = IterationTier::kRestoration;
    } else if (prev == nullptr) {
        rec.tier = tier_of(configured_mode);
    } else if (prev->elastic_applied) {
        rec.tier = IterationTier::kElastic;
    } else {
        rec.tier = tier_of(prev_mode);
    }
    if (depth >= 1) {
        rec.f_recovery = r.f;
    } else {
        rec.f = r.f;
    }
    rec.stationarity_caller = r.stationarity;
    rec.feasibility_caller = r.feasibility;
    rec.complementarity_caller = r.complementarity;
    rec.stationarity = r.tested_stationarity;
    rec.feasibility = r.tested_feasibility;
    rec.complementarity = r.tested_complementarity;
    // Facts of the point, not of the attempt.
    rec.watchdog = r.watchdog_restored;
    rec.rolled_back = prev != nullptr && prev->rolled_back;
    rec.factorizations = r.factorizations_at_point;
    rec.sqp = sqp_iteration_info(r, prev, depth);
    SqpIterationDiagnostics row;
    row.mode = prev != nullptr ? prev_mode : configured_mode;
    row.elapsed_seconds = r.t_s;
    if (prev == nullptr) {
        rec.diagnostics.sqp = row;
        return rec;
    }
    const SqpMajorRow &p = *prev;
    rec.step_norm = reached_norm;
    if (p.qp_solved && p.qp_status == QpStatus::kOptimal && !through_restoration) {
        rec.accepted = p.verdict == StepVerdict::kAcceptObjectiveStep ||
                       p.verdict == StepVerdict::kAcceptFeasibilityStep;
    }
    rec.soc = p.soc_applied;
    if (p.qp_solved) {
        row.qp_factorizations = p.qp_factorizations;
        row.qp_second_order_diagnostics =
            p.qp_second_order ? std::optional(p.qp_second_order->diagnostics) : std::nullopt;
    }
    assert(detail::qp_second_order_row_identities_hold(
        rec.sqp->qp_solved, rec.sqp->qp_inexact_reason, rec.sqp->qp_second_order,
        row.qp_second_order_diagnostics));
    row.elastic_clamped = p.elastic_rho0_ceiling_hit;
    row.restoration_seed_used = p.restoration_seed_used;
    if (p.ipqp_least_infeasible_primal != 0.0 || p.ipqp_farkas_corroborated) {
        row.ipqp_least_infeasible_primal = p.ipqp_least_infeasible_primal;
        row.ipqp_farkas_corroborated = p.ipqp_farkas_corroborated;
    }
    row.active_set_delta = p.active_set_delta;
    row.weak_active_rows = p.weak_active_rows;
    row.near_active_rows = p.near_active_rows;
    row.active_rows = p.active_rows;
    row.active_lower_sides = p.active_lower_sides;
    row.active_upper_sides = p.active_upper_sides;
    row.switching_ratio = p.switching_ratio;
    row.ladder = p.ladder;
    row.predicted_decrease = p.pred_df;
    row.f_trial = p.f_trial;
    row.h_trial = p.h_trial;
    row.soc_f = p.soc_f;
    row.soc_h = p.soc_h;
    row.h_lin = p.h_lin;
    row.qp_minor_iterations_total = p.qp_minor_iterations_total;
    row.qp_factorizations_total = p.qp_factorizations_total;
    row.factorizations_delta = p.factorizations_delta;
    rec.diagnostics.sqp = row;
    return rec;
}

SolveEndTraceEvent make_sqp_solve_end_event(const SqpResult &r, bool declared) {
    SolveEndTraceEvent e;
    e.engine = TraceEngine::kSqp;
    e.status = r.status;
    e.iterations = r.counters.major_iters;
    e.returned_best_iterate = r.returned_best_iterate;
    e.infeasibility_certified = r.infeasibility_certified;
    e.f = r.f;
    e.wall_seconds = r.wall_seconds;
    if (declared) {
        e.stop_reason = r.stop_reason;
        e.message = std::string_view(r.message);
        e.iterations = r.iterations;
        e.diagnostics = DeclaredDiagnosticsTrace{r.stationarity, r.feasibility, r.complementarity};
        e.work = r.work;
    }
    SqpSolveEndInfo i;
    i.convergence = r.convergence;
    i.counters = &r.counters;
    i.scaling_active = r.scaling.active;
    i.objective_scale = r.scaling.objective;
    i.row_scale_min = r.scaling.row_min;
    i.row_scale_max = r.scaling.row_max;
    i.scaled_kkt_residual = r.scaling.scaled_kkt_residual;
    i.columns_active = r.scaling.columns_active;
    i.column_spread = r.scaling.column_spread;
    i.start_level_used = r.counters.start_level_used;
    e.sqp = i;
    return e;
}

// An activity vector of another size than the problem adds nothing to its half of the counts.
void census_major_activity(const QpProblem &qp, const QpSolution &qs,
                           const std::vector<bool> &prev_ineq_active,
                           const std::vector<BoundState> &prev_bound_state, Vec &slack,
                           SqpMajorRow &row) {
    const Index n = qp.n();
    const Index mi = qp.mi();
    // Tested here, because Eigen's own tests are not compiled into a release build.
    if (qp.bi.size() != mi) {
        throw std::invalid_argument(fmt::format(
            "census_major_activity: qp.bi has size {}, expected {} (= qp.mi())", qp.bi.size(), mi));
    }
    if (qp.Ai.cols() != n) {
        throw std::invalid_argument(
            fmt::format("census_major_activity: qp.Ai has {} columns, expected {} (= qp.n())",
                        qp.Ai.cols(), n));
    }
    const bool have_rows = static_cast<Index>(qs.ineq_active.size()) == mi;
    const bool have_bounds = static_cast<Index>(qs.bound_state.size()) == n;
    Index delta = 0;

    if (have_rows) {
        for (Index k = 0; k < mi; ++k) {
            const auto kk = static_cast<std::size_t>(k);
            const bool now = qs.ineq_active[kk];
            // Before the first answer the vector is empty: then nothing was active.
            const bool before = kk < prev_ineq_active.size() && prev_ineq_active[kk];
            delta += (now != before) ? 1 : 0;
            row.active_rows += now ? 1 : 0;
        }
    }
    if (have_bounds) {
        for (Index j = 0; j < n; ++j) {
            const auto jj = static_cast<std::size_t>(j);
            const BoundState now = qs.bound_state[jj];
            const BoundState before =
                jj < prev_bound_state.size() ? prev_bound_state[jj] : BoundState::kFree;
            delta += (now != before) ? 1 : 0;
            row.active_lower_sides +=
                (now == BoundState::kAtLower || now == BoundState::kFixed) ? 1 : 0;
            row.active_upper_sides +=
                (now == BoundState::kAtUpper || now == BoundState::kFixed) ? 1 : 0;
        }
    }
    row.active_set_delta = delta;

    if (have_rows && mi > 0 && qs.lambda_i.size() == mi) {
        const double gate =
            kWeakActivityMargin * std::max(1.0, qs.lambda_i.lpNorm<Eigen::Infinity>());
        for (Index k = 0; k < mi; ++k) {
            if (qs.ineq_active[static_cast<std::size_t>(k)] && std::abs(qs.lambda_i(k)) <= gate) {
                ++row.weak_active_rows;
            }
        }
    }
    if (have_rows && mi > 0 && qs.x.size() == n && !qs.x_stands_in) {
        slack.noalias() = qp.Ai * qs.x;
        slack = qp.bi - slack;
        const double gate = kWeakActivityMargin * std::max(1.0, slack.lpNorm<Eigen::Infinity>());
        for (Index k = 0; k < mi; ++k) {
            if (!qs.ineq_active[static_cast<std::size_t>(k)] && slack(k) <= gate) {
                ++row.near_active_rows;
            }
        }
    }
}

void SqpSolverImpl::attach_trace(TraceSink *sink) {
    // The sink of a solve is put together at its start. One that is set during the solve would have
    // no effect in it.
    if (solve_in_flight_ || public_solve_in_flight_) {
        throw std::logic_error(
            "SqpSolver::attach_trace: a solve is in flight on this driver; the trace sink may "
            "only be replaced between calls");
    }
    user_trace_ = sink;
    // Until the next solve puts its sink together anew.
    ipqp_trace_ = sink;
    if (ipqp_engine_ != nullptr) {
        ipqp_engine_->attach_trace(sink);
    }
}

void SqpSolverImpl::emit_trace_route(const IpqpRouteTraceEvent &event) const {
    if (ipqp_trace_ != nullptr) {
        ipqp_trace_->on_ipqp_route(event);
    }
}

void SqpSolverImpl::emit_trace_fallback_verdict(const SqpFallbackVerdictTraceEvent &event) const {
    if (ipqp_trace_ != nullptr) {
        ipqp_trace_->on_fallback_verdict(event);
    }
}

void SqpSolverImpl::emit_trace_iter(const IterationRecord &record) const {
    if (ipqp_trace_ != nullptr) {
        ipqp_trace_->on_iter(IterTraceEvent{record});
    }
}

// The iterate in the caller's units and variables. A multiplier of a row is multiplied by the row's
// factor and divided by the objective's, one of a bound is divided by the objective's, a value of a
// row by the row's. Then the column factors: x = d x~, z = z~ / d. The measures are taken after
// that, against the caller's bounds, so that no column factor gets into them. The model is not
// evaluated.
//
// With `swept` the wrong signs among the inequality multipliers are set to 0 first, as for the
// exported point. `carried` is a measurement of this point with the multipliers as they are. It is
// used if no sign was changed.
SqpSolverImpl::PointInCallerUnits
SqpSolverImpl::caller_point(SolveState &st, MajorState &mj, AssemblyEvalSeam &seam,
                            bool want_diagnostics, bool want_rows, bool swept,
                            const detail::DeclaredDiagnostics *carried) {
    PointInCallerUnits cp;
    const detail::ProblemScaling &sc = st.solve_scaling;
    const bool scaled = sc.active;
    cp.x = st.iterate.x;
    cp.lambda_e = st.iterate.lambda_e;
    cp.lambda_i = st.iterate.lambda_i;
    cp.z = mj.kkt.z;
    if (scaled) {
        sc.to_caller_multipliers(cp.lambda_e, cp.lambda_i);
        cp.z /= sc.obj;
    }
    // In the caller's units; attach_best_iterate exports these.
    Vec unswept_i;
    bool moved = false;
    if (swept) {
        unswept_i = cp.lambda_i;
        SsnCounters discarded;
        sweep_negative_face_prices(cp.lambda_i, discarded);
        moved = discarded.ssn_sign_swept > 0;
    }
    if ((want_diagnostics || want_rows) && mj.kkt.finite) {
        cp.ce = st.iterate.ev.ce;
        cp.ci = st.iterate.ev.ci;
        if (scaled) {
            if (cp.ce.size() == sc.eq_rows.size()) {
                cp.ce.array() /= sc.eq_rows.array();
            }
            if (cp.ci.size() == sc.ineq_rows.size()) {
                cp.ci.array() /= sc.ineq_rows.array();
            }
        }
    }
    const bool columns = column_units_ != nullptr && column_units_->size() == st.iterate.x.size();
    if (columns) {
        cp.x.array() *= column_units_->array();
        if (cp.z.size() == column_units_->size()) {
            cp.z.array() /= column_units_->array();
        }
    }
    const bool fold_diag = want_diagnostics && mj.kkt.finite && (carried == nullptr || moved);
    if (want_diagnostics && mj.kkt.finite && !fold_diag) {
        cp.diag = *carried;
    }
    if (mj.kkt.finite && (columns || fold_diag)) {
        // In the caller's units: divided by the objective's factor, then by the column's.
        Vec grad_lag_c = mj.kkt.grad_lag;
        if (scaled) {
            grad_lag_c /= sc.obj;
        }
        if (columns && grad_lag_c.size() == column_units_->size()) {
            grad_lag_c.array() /= column_units_->array();
        }
        bool refolded = true;
        if (moved) {
            // The change is J^T (swept - before), with J = R^-1 J~ D^-1 in the caller's units.
            if (st.iterate.ev.Ji.rows() == cp.lambda_i.size() &&
                st.iterate.ev.Ji.cols() == grad_lag_c.size()) {
                Vec w = cp.lambda_i - unswept_i;
                if (scaled && w.size() == sc.ineq_rows.size()) {
                    w.array() /= sc.ineq_rows.array();
                }
                Vec dg = st.iterate.ev.Ji.transpose() * w;
                if (columns) {
                    dg.array() /= column_units_->array();
                }
                grad_lag_c += dg;
            } else {
                refolded = false;
            }
        }
        const AssemblyEvalSeam &box =
            columns && column_caller_seam_ != nullptr ? *column_caller_seam_ : seam;
        const double tol = opts_.common.feasibility_tol;
        const bool formable = refolded && st.iterate.ev.grad.allFinite();
        if (columns && cp.z.size() == cp.x.size()) {
            // With column factors the caller's activity decides, as for the result. In the solve's
            // units the tolerance is another one for each variable, and a variable that the caller
            // sees off its bound could get a multiplier.
            for (Index i = 0; i < cp.z.size(); ++i) {
                if (cp.x(i) - box.lower()(i) <= tol || box.upper()(i) - cp.x(i) <= tol) {
                    if (formable) {
                        cp.z(i) = grad_lag_c(i);
                    }
                } else {
                    cp.z(i) = 0.0;
                }
            }
        } else if (moved && formable) {
            // Where a sign was changed, the bounds' multipliers are formed again from the gradient,
            // as in `finish`.
            cp.z = reform_bound_prices(cp.z, grad_lag_c, cp.x, box.lower(), box.upper(), tol);
        }
        if (fold_diag) {
            cp.diag = detail::compute_declared_diagnostics_from_grad_lag(
                cp.x, cp.lambda_i, cp.z, grad_lag_c, cp.ce, cp.ci, box.lower(), box.upper(), {},
                tol);
            if (!refolded) {
                // Without the Jacobian the gradient does not fit the changed multipliers.
                cp.diag.stationarity = std::numeric_limits<double>::quiet_NaN();
            }
        }
    }
    return cp;
}

void SqpSolverImpl::measure_iterate(SolveState &st, MajorState &mj, AssemblyEvalSeam &seam) {
    // Only what the callback asks for. The measures need the point in the caller's units too, so it
    // is made for them even where it is not shown.
    const bool want_vectors =
        iteration_callback_ && payload_requests(iteration_payload_, IterationPayload::kVectors);
    const bool want_diagnostics =
        iteration_callback_ && payload_requests(iteration_payload_, IterationPayload::kDiagnostics);
    const bool want_constraints =
        iteration_callback_ && payload_requests(iteration_payload_, IterationPayload::kConstraints);
    const bool want_sides =
        iteration_callback_ &&
        payload_requests(iteration_payload_, IterationPayload::kBoundMultipliers);
    auto snapshot_populated = [&mj] {
        return mj.event_x.size() != 0 || mj.event_lambda_e.size() != 0 ||
               mj.event_lambda_i.size() != 0 || mj.event_z.size() != 0 || mj.event_ce.size() != 0 ||
               mj.event_ci.size() != 0;
    };
    // Nothing that an earlier measurement took for the callback may stay.
    auto drop_snapshot = [&mj, &snapshot_populated] {
        if (snapshot_populated()) {
            mj.event_x.resize(0);
            mj.event_lambda_e.resize(0);
            mj.event_lambda_i.resize(0);
            mj.event_z.resize(0);
            mj.event_ce.resize(0);
            mj.event_ci.resize(0);
        }
    };
    if (iteration_callback_) {
        // NaN means "not asked for" or "not measured". A 0 would look converged.
        mj.event_diag = detail::DeclaredDiagnostics{};
        mj.event_rows_measured = false;
    }
    mj.event_diag_taken = false;
    if (want_vectors || want_diagnostics || want_constraints || want_sides) {
        PointInCallerUnits cp = caller_point(st, mj, seam, want_diagnostics, want_constraints);
        drop_snapshot();
        if (want_vectors) {
            mj.event_x = std::move(cp.x);
            mj.event_lambda_e = std::move(cp.lambda_e);
            mj.event_lambda_i = std::move(cp.lambda_i);
        }
        if (want_vectors || want_sides) {
            mj.event_z = std::move(cp.z);
        }
        if (want_constraints) {
            mj.event_ce = std::move(cp.ce);
            mj.event_ci = std::move(cp.ci);
            mj.event_rows_measured = mj.kkt.finite;
        }
        if (want_diagnostics) {
            mj.event_diag = cp.diag;
            mj.event_diag_taken = mj.kkt.finite;
        }
    } else if (iteration_callback_) {
        drop_snapshot();
    } else if (snapshot_populated()) {
        // Without a callback nothing is copied; this tests it.
        throw std::logic_error(
            "SqpSolver::solve: the iteration event's measurement snapshot is populated on "
            "a solve with no callback installed");
    }
    // The row is in the units of the solve, because the iteration compares with it. push_history
    // writes it to the history in the caller's units.
    mj.row.f = st.iterate.ev.f;
    mj.row.stationarity = mj.kkt.stationarity;
    mj.row.feasibility = mj.kkt.feasibility;
    mj.row.complementarity = mj.kkt.complementarity;
    mj.row.tested_stationarity = mj.kkt.stationarity;
    mj.row.tested_feasibility = mj.kkt.feasibility;
    mj.row.tested_complementarity = mj.kkt.complementarity;
    mj.row.kkt_residual = mj.kkt.residual();
    mj.row.violation_l1 = constraint_violation_l1(st.iterate.ev);
    mj.row.tr_radius = st.iterate.delta;
    mj.row.factorizations_at_point = st.record.out.counters.factorizations;
    mj.row_point = st.iterate.x;
    // Read by push_history, and by the convergence test for the violation in the caller's units.
    if (st.solve_scaling.active || column_units_ != nullptr) {
        mj.caller_row = caller_scale_row_measures(seam.lower(), seam.upper(), st.iterate.ev,
                                                  st.iterate.x, st.solve_scaling, column_units_);
        mj.caller_guard = true;
        if (column_units_ != nullptr) {
            mj.caller_row.stationarity = caller_unit_stationarity(
                mj.kkt, st.iterate.x, seam.lower(), seam.upper(), opts_.common.feasibility_tol,
                phase_.bound_tol, st.solve_scaling.active ? st.solve_scaling.obj : 1.0,
                *column_units_);
        }
        if (!mj.kkt.finite) {
            // Nothing was measured here, in no units.
            const double nan = std::numeric_limits<double>::quiet_NaN();
            mj.caller_row.feasibility = nan;
        }
    }
}

// Writes a row to the history. f, the violation and the residuals go out in the caller's units, the
// `tested_` ones in those of the solve. kkt_residual is taken anew from the two values it is the
// larger of.
void SqpSolverImpl::push_history(SolveState &st, MajorState &mj, SqpMajorRow exported) {
#ifdef HVEN_TESTING
    if (!is_restoration_sub_driver_) {
        detail::testing::SqpLadderSeam::kernel_steps.push_back(exported.kernel_step);
    }
#endif
    if (st.solve_scaling.active) {
        exported.f /= st.solve_scaling.obj;
        exported.stationarity /= st.solve_scaling.obj;
        exported.complementarity /= st.solve_scaling.obj;
        exported.feasibility = mj.caller_row.feasibility;
        exported.violation_l1 = mj.caller_row.violation_l1;
        exported.kkt_residual = std::max(exported.stationarity, exported.feasibility);
    }
    // With column factors every component of the gradient has a factor of its own, so the largest
    // one cannot be converted: it is measured in the caller's units. The complementarity has no
    // column factor, because that of a bound's multiplier and that of the distance to the bound
    // cancel. Which bounds count in it is decided at their distances in the units of the solve.
    if (column_units_ != nullptr) {
        exported.stationarity = mj.caller_row.stationarity;
        exported.feasibility = mj.caller_row.feasibility;
        exported.violation_l1 = mj.caller_row.violation_l1;
        exported.kkt_residual = std::max(exported.stationarity, exported.feasibility);
    }
    // For the report only: the work since the last row, and the time.
    exported.qp_minor_iterations_total =
        st.record.out.counters.qp_minor_iters - st.record.row_work_base_minor;
    exported.qp_factorizations_total =
        st.record.out.counters.factorizations - st.record.row_work_base_fact;
    exported.factorizations_delta =
        st.record.out.counters.factorizations - st.record.row_delta_base_fact;
    st.record.row_work_base_minor = st.record.out.counters.qp_minor_iters;
    st.record.row_work_base_fact = st.record.out.counters.factorizations;
    st.record.row_delta_base_fact = st.record.out.counters.factorizations;
    exported.t_s =
        std::chrono::duration<double>(std::chrono::steady_clock::now() - entry_time_).count();
    // The trace line, the callback and the history get the same record, in this order. The length
    // is that between the points of the two rows, in the caller's units; in a restoration phase it
    // is that of the x-block.
    const PushedRow *prev = st.record.prev_pushed ? &*st.record.prev_pushed : nullptr;
    std::optional<double> reached_norm;
    if (prev != nullptr && prev->point.size() == mj.row_point.size()) {
        const Vec *units = is_restoration_sub_driver_ ? phase_.step_limit_factors : column_units_;
        const Index block = is_restoration_sub_driver_ && phase_.step_limit_block >= 0
                                ? std::min<Index>(phase_.step_limit_block, mj.row_point.size())
                                : mj.row_point.size();
        double moved = 0.0;
        for (Index j = 0; j < block; ++j) {
            double d = mj.row_point[j] - prev->point[j];
            if (units != nullptr && j < units->size()) {
                d *= (*units)[j];
            }
            moved = std::max(moved, std::abs(d));
        }
        reached_norm = moved;
    }
    IterationRecord record =
        make_sqp_iteration_record(exported, prev != nullptr ? &prev->row : nullptr,
                                  prev != nullptr ? prev->mode : mj.row_qp_mode, reached_norm,
                                  static_cast<Index>(st.record.out.history.size()),
                                  trace_mode_of(opts_.qp_mode), is_restoration_sub_driver_ ? 1 : 0);
    if (ipqp_trace_ != nullptr) {
        emit_trace_iter(record);
    }
    if (iteration_callback_) {
        fire_iteration_event(st, exported, mj, record);
    }
    if (st.record.best.snap_row == static_cast<Index>(st.record.out.history.size())) {
        st.record.best.snap.step_norm = record.step_norm;
        st.record.best.snap.sqp = record.sqp;
        st.record.best.snap.sqp->depth = 0;
    }
    // Counted here, where the record is shown, and not where the QP is solved.
    if (record.sqp && record.sqp->qp_second_order) {
        switch (*record.sqp->qp_second_order) {
        case QpSecondOrder::kCertified:
            ++st.record.out.counters.diagnostics.qp_second_order_certified;
            break;
        case QpSecondOrder::kConvex:
            ++st.record.out.counters.diagnostics.qp_second_order_convex;
            break;
        case QpSecondOrder::kIndicated:
            ++st.record.out.counters.diagnostics.qp_second_order_indicated;
            break;
        case QpSecondOrder::kUnverified:
            ++st.record.out.counters.diagnostics.qp_second_order_unverified;
            break;
        }
    }
    st.record.out.history.push_back(std::move(record));
    st.record.prev_pushed = PushedRow{std::move(exported), mj.row_qp_mode, mj.row_point};
    ++st.record.rows_pushed;
    // Nothing else may write to the history: the trace would then have other rows.
    if (st.record.rows_pushed != static_cast<Index>(st.record.out.history.size())) {
        throw std::logic_error(
            fmt::format("SqpSolver::solve: the history holds {} rows after {} pushes -- something "
                        "other than push_history wrote to it, so the trace stream and the history "
                        "no longer describe the same rows",
                        st.record.out.history.size(), st.record.rows_pushed));
    }
    // And nothing else may call the callback.
    if (iteration_callback_ && st.record.events_fired != st.record.rows_pushed) {
        throw std::logic_error(
            fmt::format("SqpSolver::solve: {} iteration events fired against {} history rows -- "
                        "something other than push_history called the iteration callback",
                        st.record.events_fired, st.record.rows_pushed));
    }
}

MessageTraceEvent make_sqp_message(MessageKind kind, std::optional<Index> iter) {
    MessageTraceEvent m;
    m.engine = TraceEngine::kSqp;
    m.kind = kind;
    m.severity = default_message_severity(kind);
    m.iteration = iter;
    return m;
}

void SqpSolverImpl::emit_note(MessageKind kind, Index iter) const {
    emit_message([&] { return make_sqp_message(kind, iter); });
}

void SqpSolverImpl::publish_stop_at(Index iter, StopReason reason, std::string detail) {
    publish_stop(reason, std::move(detail));
    if (is_restoration_sub_driver_ ||
        (reason != StopReason::kCallbackStop && reason != StopReason::kStopRequested)) {
        return;
    }
    emit_message([&] {
        MessageTraceEvent m = make_sqp_message(MessageKind::kStopAtIteration, iter);
        m.s = reason == StopReason::kStopRequested ? "token" : "callback";
        return m;
    });
}

void SqpSolverImpl::emit_solve_end(const SqpResult &result) {
    if (ipqp_trace_ != nullptr) {
        ipqp_trace_->on_solve_end(make_sqp_solve_end_event(result, true));
    }
    trace_solve_open_ = false;
}

void SqpSolverImpl::abort_trace_solve() noexcept {
    if (trace_solve_open_) {
        trace_solve_open_ = false;
        if (ipqp_trace_ != nullptr) {
            ipqp_trace_->on_solve_abort();
        }
    }
}

StopReason SqpSolverImpl::interrupt_reason(const MajorState &mj) noexcept {
    return mj.token_exit ? StopReason::kStopRequested : StopReason::kCallbackStop;
}

std::string SqpSolverImpl::interrupt_detail(const RestorationState &restoration) {
    return restoration.stopped_in_recovery ? std::string("returned the point before feasibility "
                                                         "restoration")
                                           : std::string();
}

// Shows the callback what measure_iterate has taken. Nothing is measured here, because the iterate
// may have moved since.
void SqpSolverImpl::fire_iteration_event(SolveState &st, const SqpMajorRow &exported,
                                         const MajorState &mj, const IterationRecord &record) {
    if (!iteration_callback_) {
        return;
    }
    // A callback in a restoration phase can ask for more after this row was measured. What was not
    // taken stays empty; the next row has it.
    const bool want_vectors =
        payload_requests(iteration_payload_, IterationPayload::kVectors) && mj.event_x.size() != 0;
    if (want_vectors) {
        detail::compose_event_lambda(callback_rows_, mj.event_lambda_e, mj.event_lambda_i,
                                     event_lambda_scratch_);
    } else {
        event_lambda_scratch_.resize(0);
    }
    const bool want_rows = payload_requests(iteration_payload_, IterationPayload::kConstraints) &&
                           mj.event_rows_measured;
    if (want_rows) {
        detail::compose_event_rows(callback_rows_, mj.event_x, mj.event_ce, mj.event_ci,
                                   event_g_scratch_, event_violation_scratch_);
    } else {
        event_g_scratch_.resize(0);
        event_violation_scratch_.resize(0);
    }
    const bool want_sides =
        payload_requests(iteration_payload_, IterationPayload::kBoundMultipliers) &&
        mj.event_z.size() != 0;
    Vec z_lower, z_upper;
    if (want_sides) {
        detail::split_bound_multipliers(mj.event_z, z_lower, z_upper);
    }
    const Vec no_vector;
    IterationEvent event{
        .iteration = static_cast<Index>(st.record.out.history.size()),
        .event_index = event_count_++,
        .recovering = false,
        .f = exported.f,
        .stationarity = mj.event_diag.stationarity,
        .feasibility =
            detail::combine_feasibility(mj.event_diag.feasibility_e, mj.event_diag.feasibility_i),
        .complementarity = mj.event_diag.complementarity,
        .step_norm = record.step_norm,
        .elapsed_seconds =
            std::chrono::duration<double>(std::chrono::steady_clock::now() - entry_time_).count(),
        .x = mj.event_x,
        .lambda = event_lambda_scratch_,
        .z = want_vectors ? mj.event_z : no_vector,
        .g = event_g_scratch_,
        .row_violation = event_violation_scratch_,
        .z_lower = z_lower,
        .z_upper = z_upper,
        .ipm = std::nullopt,
        .sqp = record.sqp,
    };
    event.sqp->depth = 0; // run_phase sets the depth of a phase's events
    ++st.record.events_fired;
    if (const CallbackAction action = invoke_iteration_callback(event);
        action != CallbackAction::kContinue) {
        st.limits.interrupted = true;
        st.limits.stop_return_best = action == CallbackAction::kStopReturnBest;
    }
}

// The only call of the callback. A callback that replaces or removes itself would destroy the
// function that is running, so the change waits until the call has returned. After an exception it
// waits for the next solve, because to make it can throw.
CallbackAction SqpSolverImpl::invoke_iteration_callback(const IterationEvent &event) {
    callback_in_flight_ = true;
    CallbackAction action = CallbackAction::kContinue;
    try {
        action = iteration_callback_(event);
    } catch (...) {
        callback_in_flight_ = false;
        throw;
    }
    callback_in_flight_ = false;
    apply_pending_iteration_callback();
    return action;
}

void SqpSolverImpl::apply_pending_iteration_callback(bool at_solve_entry) {
    if (!pending_callback_.has_value()) {
        return;
    }
    // A change made by a trace sink waits for the next solve, also if a callback returns before
    // that.
    if (pending_callback_at_entry_ && !at_solve_entry) {
        return;
    }
    iteration_callback_ = std::move(*pending_callback_);
    // What a callback asks for belongs to that callback.
    iteration_payload_ = pending_payload_;
    iteration_scope_ = pending_scope_;
    pending_callback_.reset();
    pending_payload_ = kDefaultIterationPayload;
    pending_scope_ = CallbackScope::kTopLevel;
    pending_callback_at_entry_ = false;
    // If the callback was called for a phase, the phase's solver must know it for its next row.
    push_payload_to_restoration_sub();
}

// Set at once and not kept waiting: it is a plain value, and the phase reads it when it measures
// its next row.
void SqpSolverImpl::push_payload_to_restoration_sub() {
    for (SqpSolverImpl *sub = restoration_sub_; sub != nullptr; sub = sub->restoration_sub_) {
        sub->iteration_payload_ = iteration_payload_;
    }
}

// Counts a failed subproblem by what it was, because map_status makes one status of the two. Gives
// the word for the trace, or null if the subproblem has not failed.
const char *SqpSolverImpl::count_qp_failure(RecordState &record, const MajorState &mj) {
    switch (mj.qs.status) {
    case QpStatus::kIterationLimit:
        ++record.out.counters.diagnostics.qp_maxiter_exits;
        return "iteration_limit";
    case QpStatus::kNumericalError:
    case QpStatus::kInexact: // decided by resolve_qp_inexact before; a failure if it is still here
        ++record.out.counters.diagnostics.qp_numerical_exits;
        return "numerical_error";
    case QpStatus::kOptimal:
    case QpStatus::kInfeasible:
        break;
    }
    return nullptr;
}

void SqpSolverImpl::count_active_set_changes(SolveState &st, MajorState &mj) {
    // Called where `mj.qs` is the answer of this iteration.
    census_major_activity(st.subproblem.qp, mj.qs, st.record.prev_ineq_active,
                          st.record.prev_bound_state, st.record.activity_slack, mj.row);
    st.record.prev_ineq_active = mj.qs.ineq_active;
    st.record.prev_bound_state = mj.qs.bound_state;
    st.record.out.counters.diagnostics.active_set_delta_total += mj.row.active_set_delta;
    st.record.out.counters.diagnostics.active_set_delta_peak =
        std::max(st.record.out.counters.diagnostics.active_set_delta_peak, mj.row.active_set_delta);
    st.record.out.counters.diagnostics.weak_active_peak =
        std::max(st.record.out.counters.diagnostics.weak_active_peak, mj.row.weak_active_rows);
    st.record.out.counters.diagnostics.near_active_peak =
        std::max(st.record.out.counters.diagnostics.near_active_peak, mj.row.near_active_rows);
}

} // namespace hven::detail

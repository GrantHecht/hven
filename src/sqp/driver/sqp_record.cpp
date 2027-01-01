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

// THE ROW/OBJECTIVE SCALING REPORT, copied onto the solution from the factors the solve
// ran under. One body for the same reason record_terminal_kkt has one: there
// are two assembly sites -- finish() and the non-finite-iterate exit, which
// does not route through it -- and a report written at one and missed at the
// other would say `active == false` about a solve that ran scaled.
//
// @param kkt the measurement at the returned point, IN THE SPACE THE SOLVE RAN
//        IN, which is what `scaled_kkt_residual` is defined to carry.
void record_scaling_report(SqpResult &out, const detail::ProblemScaling &sc, const SqpKkt &kkt) {
    out.scaling.active = sc.active;
    out.scaling.objective = sc.obj;
    out.scaling.row_max = sc.row_max();
    out.scaling.row_min = sc.row_min();
    out.scaling.scaled_kkt_residual = kkt.finite && !std::isnan(kkt.stationarity)
                                          ? kkt.residual()
                                          : std::numeric_limits<double>::quiet_NaN();
}

// A counter of kCounterLayerOnUse: it is written only once there is something to write.
Index &counter_on_use(ExperimentalCounters &xc, std::size_t slot) {
    detail::ExperimentalCounterAccess::mark_written(xc, slot);
    return detail::exp_slot(xc, slot);
}

/// @brief The WALK's own exit, in the trace's alphabet (the map is stated at
/// `QpModeTraceEvent`): the walk has no successor kernel, so every non-optimal
/// exit is an escape rather than a route.
QpTraceOutcome trace_outcome_of(QpStatus status) {
    return status == QpStatus::kOptimal ? QpTraceOutcome::kOptimal : QpTraceOutcome::kEscaped;
}

/// @brief THE ONE EMIT of a kernel call's line, for the driver's members and the free functions.
///
/// The null check is HERE, once, so a caller with no sink pays one predictable
/// branch and no event construction.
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

// The QP dump configuration the walk engines of a solve are given; `solver_id` names the driver
// (a restoration sub-driver carries its parent's).
QpDumpConfig qp_dump_config(const SqpOptions &o, std::uint64_t solver_id) {
    QpDumpConfig cfg;
    cfg.dir = o.advanced.qp_dump_directory;
    cfg.policy = o.advanced.qp_dump_policy;
    cfg.solver_id = solver_id;
    return cfg;
}

// The file-name tag of the next QP solve dumped through `engine`; free when dumping is off.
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

/// @brief The CONFIGURED mode, in the trace's own alphabet.
///
/// The sentinel maps to the walk, which is where the dispatch's own initializer
/// sends an unhandled mode.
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

/// @brief The `sqp.solve.begin` payload for this solve.
///
/// Built ONLY when a sink is attached -- the O(n) census is nobody's cost
/// otherwise. The `end` payload is three fields and is built at its own site.
///
/// NOT AN RAII SCOPE: the pair is written by two
/// explicit statements in `solve_impl`, so the last write of a solve is not
/// inside a `noexcept` destructor.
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

/// The census used when no Problem supplied one (a direct engine call).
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

// GL-0: one rejected step, by cause and by its position in the run at its iterate. The caller
// increments rejected_steps itself; `run_position` is the 1-based count of consecutive
// rejections at the iterate including this one.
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
    case detail::RejectCause::kNone: // the QP-failure routes pass kNone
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

// One rejected step, counted by cause at its position in the run at the iterate.
void SqpSolverImpl::count_rejected_step(SolveState &st, detail::RejectCause cause) {
    ++st.iterate.rejections_at_iterate;
    ++st.iterate.counted_run_at_iterate;
    ++st.record.out.counters.rejected_steps;
    count_rejection(st.record.out.counters, cause, st.iterate.counted_run_at_iterate);
}

// THE ONE RECORD BUILDER, including the step that reached the row. Every carrier -- the
// callback event, `history`, the trace `iter` line, the best-iterate snapshot and the console
// line -- takes its step members and its `sqp` block from this function's output, so they
// cannot disagree.
//
// A record is the STATE at its row's point plus the ATTEMPT that ended there: `r` is the row
// being pushed (its point is measured; its own attempt is the NEXT record's), `prev` is the row
// pushed before it at this depth (nullptr on a first record, whose step members are all absent)
// together with the tier that solved its QP, and `reached_norm` is ||x_r - x_prev||_inf measured
// by push_history between the two rows' points. `prev->restoration_entered` marks a record
// reached through a restoration phase (tier kRestoration), entered because the attempt whose QP
// facts and verdict are shown failed (kRestore: the funnel's request or an exhausted elastic
// ladder; kReject: the radius floor): the hand-back record (the phase resumed; step_norm spans the
// whole phase) or the terminal record of a phase that ended the solve (same point; step_norm 0).
static IterationTier tier_of(QpTraceMode mode) {
    return mode == QpTraceMode::kIpqp  ? IterationTier::kIpqp
           : mode == QpTraceMode::kSsn ? IterationTier::kSsn
                                       : IterationTier::kWalk;
}

// The second-order report a row carries: the solution's own when its effective
// status is optimal or its raw status was kInexact (a refused inexact answer keeps its report),
// else none. Reporting only: read by nothing but the record builders.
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
    // STATE at the point: the watchdog's rebase, the rollback's restore, the count.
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

// SIZE-GUARDED RATHER THAN ASSERTED, one predicate per half: an export whose
// activity vector does not match the problem contributes 0 to that half instead
// of indexing past its end. Cost O(n + mi + nnz(Ai)), no factorization.
void census_major_activity(const QpProblem &qp, const QpSolution &qs,
                           const std::vector<bool> &prev_ineq_active,
                           const std::vector<BoundState> &prev_bound_state, Vec &slack,
                           SqpMajorRow &row) {
    const Index n = qp.n();
    const Index mi = qp.mi();
    // TWO O(1) SIZE COMPARISONS, NOT qp.validate() -- kkt_assembly.h's rule and
    // its reason: Eigen's asserts are gone under NDEBUG, so `bi - Ai x` on an
    // inconsistent problem is an unguarded Release read.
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
            // A SHORT (or empty) previous vector IS the empty set, which is
            // exactly what the first reporting major must compare against.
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
    // BETWEEN SOLVES ONLY, on `set_options`' rule: the effective
    // sink is composed at solve entry and fixed for the solve, so a change made
    // mid-solve -- from inside a callback -- could not take effect in it. This
    // says so rather than silently deferring.
    if (solve_in_flight_ || public_solve_in_flight_) {
        throw std::logic_error(
            "SqpSolver::attach_trace: a solve is in flight on this driver; the trace sink may "
            "only be replaced between calls");
    }
    user_trace_ = sink;
    // Kept coherent between solves as well, so a caller reading the effect of
    // this call before the next solve sees what it attached. Solve entry
    // recomposes.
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

// THE ROW IS MEASURED IN THE SPACE THE SOLVE RUNS IN, and stays there
// for as long as this function reads it -- `mj.row.violation_l1` seeds and
// floors the funnel, `mj.row.f` and `mj.row.violation_l1` drive the
// budgeted-mode best-iterate tracking, and every one of those
// comparisons must be against the residuals the iteration itself is
// gating on. It is `push_history` below that maps a COPY into the
// caller's units on its way onto the solution, using the two
// `mj.caller_row` measurements the export boundary cannot recompute from a
// scalar -- see caller_scale_row_measures. Both are untouched, and unread,
// on an unscaled solve.
//
// The fields describing THE ITERATE (as opposed to the subproblem
// solved from it), factored out so the watchdog can re-take them
// after a restore. Reads ev/kkt/delta, all by reference.
// THE CURRENT POINT IN THE CALLER'S UNITS AND VARIABLES:
// the point, its prices, its bound prices and the declared
// constraint residuals, with the four shared diagnostics when asked and the
// measurement is finite. The engine->caller map of `finish`: a row price picks
// up its row factor and loses the objective factor, a bound price loses the
// objective factor alone, a residual loses its row factor; then the column
// layer's x = d x~, z = z~ / d. Evaluates nothing.
//
// THE DIAGNOSTICS ARE TAKEN AFTER BOTH MAPS, in the caller's variables and
// against the caller's box: the Lagrangian gradient is the
// engine's divided by obj * d_j (grad L~ = obj D grad L), so a column factor
// never reaches a reported residual. Before this round they were taken
// before the column map, so a column-scaled solve's events and best iterate
// reported stationarity (and the box terms of feasibility and
// complementarity) in the engine's variables.
//
// `swept` measures -- and returns -- the inequality prices AFTER the export's
// sign repair (sweep_negative_face_prices), the prices a best iterate exports;
// the Lagrangian gradient is re-folded by Ji^T (swept - lambda_i), no model
// call. `carried`, when the sweep moved no price, is this point's measurement
// at exactly these prices already in hand (the event's): it is carried, not
// re-taken.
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
    // The swept prices, in the caller's units: the very vector attach_best_iterate
    // exports (the repair is idempotent there).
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
    // THE COLUMN LAYER'S MAP: the point and its bound prices go out
    // in the caller's units, x = d x~, z = z~ / d.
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
        // grad L in the caller's variables and units: / obj, then / d_j.
        Vec grad_lag_c = mj.kkt.grad_lag;
        if (scaled) {
            grad_lag_c /= sc.obj;
        }
        if (columns && grad_lag_c.size() == column_units_->size()) {
            grad_lag_c.array() /= column_units_->array();
        }
        bool refolded = true;
        if (moved) {
            // grad L moves by Ji_c^T (swept_c - lambda_c), and Ji_c^T w =
            // D^-1 Ji~^T (w / r) since Ji~ = R Ji_c D.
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
            // UNDER COLUMN FACTORS THE BOUND PRICES FOLLOW THE CALLER'S ACTIVITY ALONE, as
            // the result's do. The engine's (its tolerance times the factor, in the caller's
            // units) can price a variable the caller holds to be off its bound.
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
            // THE BOUND PRICES BELONG TO THE EXPORTED ROW PRICES, as in `finish`: where one
            // was set to 0 they are formed again from grad L there.
            cp.z = reform_bound_prices(cp.z, grad_lag_c, cp.x, box.lower(), box.upper(), tol);
        }
        if (fold_diag) {
            cp.diag = detail::compute_declared_diagnostics_from_grad_lag(
                cp.x, cp.lambda_i, cp.z, grad_lag_c, cp.ce, cp.ci, box.lower(), box.upper(), {},
                tol);
            if (!refolded) {
                // No Jacobian to re-fold with: the price-reading measure is unmeasured.
                cp.diag.stationarity = std::numeric_limits<double>::quiet_NaN();
            }
        }
    }
    return cp;
}

void SqpSolverImpl::measure_iterate(SolveState &st, MajorState &mj, AssemblyEvalSeam &seam) {
    // THE WHOLE OF WHAT THIS ROW'S EVENT WILL REPORT (widened
    // from the two price blocks to the complete measurement),
    // snapshotted HERE rather than read live at the push. `mj.kkt` and
    // `st.iterate.ev` above describe THIS point and `mj.kkt.grad_lag` was folded at
    // exactly these prices; some rows are pushed AFTER an
    // `enter_restoration` that has already replaced `st.iterate.x` and, on the
    // resumed route, `st.iterate.ev`, so a live read there mixed two points inside
    // one event. See MajorState::event_x for the measurement.
    //
    // THE ENGINE->CALLER MAP IS APPLIED HERE TOO, so the push maps nothing:
    // a row price picks up its own row factor and loses the objective
    // factor, a bound price loses the objective factor alone (no bound is
    // scaled), a constraint residual loses its row factor, and the
    // Lagrangian gradient -- homogeneous of degree one in the objective
    // factor once the row prices are mapped with it -- loses the objective
    // factor too. That is `finish`'s own map (problem_scaling.h); a no-op,
    // and a copy elided, on an unscaled solve.
    //
    // Copied only when a callback is installed, so a solve without one pays
    // nothing at all. Re-taken with the rest of the row when the watchdog
    // restores an earlier iterate, which is why it is in this function.
    //
    // AND ONLY WHAT THE CONSUMER DECLARED. Each payload bit
    // selects its members of this snapshot; the diagnostics are computed
    // FROM the mapped point, so a mask without kVectors still takes it and
    // then EMPTIES what it did not ask for; a kScalars mask takes none of it.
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
    // The snapshot members, emptied. A mask NARROWED from inside a
    // callback takes effect at the next event, so a stale snapshot taken
    // under a wider mask must not survive into one taken under this.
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
        // Left at DeclaredDiagnostics' NaN default unless the mask asks for
        // them AND something was measured here -- the non-finite-start row
        // is the second case, and a zero would read as a converged
        // residual. Under a mask that omits them the same NaN means NOT
        // REQUESTED (solver/solve_result.h's IterationPayload).
        mj.event_diag = detail::DeclaredDiagnostics{};
        mj.event_rows_measured = false;
    }
    mj.event_diag_taken = false;
    if (want_vectors || want_diagnostics || want_constraints || want_sides) {
        // THE MAP, ONE DEFINITION (caller_point above): shared with the best
        // tracker, so an event and best_iterate describe a point in one arithmetic.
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
        // A SCALARS-ONLY CONSUMER. Nothing is snapshotted; the only work
        // here is the size check that keeps a wider mask's snapshot from
        // surviving a narrowing.
        drop_snapshot();
    } else if (snapshot_populated()) {
        // AND A SOLVE WITH NO CALLBACK COPIES NOTHING,
        // checked rather than asserted in prose. The snapshot members are
        // written at this one statement and nowhere else, so on a major
        // whose driver has no callback they must still be the empty vectors
        // MajorState default-constructed them as. Every no-callback push in
        // the whole suite runs this branch, which is what makes "a solve
        // without a callback pays nothing" a fact rather than a claim about
        // where an `if` happens to sit.
        throw std::logic_error(
            "SqpSolver::solve: the iteration event's measurement snapshot is populated on "
            "a solve with no callback installed");
    }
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
    // ALSO ON A COLUMN-SCALED SOLVE: the convergence test's
    // caller-unit feasibility guard reads it, and push_history maps a history
    // row's caller-unit stationarity and feasibility from it under the column
    // layer (with or without the row layer).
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
            // The engine-scale columns are NaN here by construction
            // (evaluate_kkt's non-finite arm), and the caller-scale
            // ones say the same thing: nothing was measured at this
            // point, in either space.
            const double nan = std::numeric_limits<double>::quiet_NaN();
            mj.caller_row.feasibility = nan;
        }
    }
}

// THE EXPORT OF ONE HISTORY ROW, and the only way a row reaches
// `out.history`. On a scaled solve the six scale-carrying columns are
// mapped to the caller's units here, so that the iteration table
// (sqp_print.cpp) and the terminal fields it sits under are ONE scale:
// f, stationarity and complementarity divide by `sf` (each is
// homogeneous of degree one in it -- problem_scaling.h's multiplier
// map), the two row-aggregate columns come from the measurement, and
// kkt_residual is re-folded from the mapped halves exactly as
// SqpKkt::residual() folds the unmapped ones. A no-op when unscaled,
// where it is a move onto the vector and nothing else.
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
    // THE COLUMN LAYER TOO (2026-12, false-opt (c)): stationarity is a per-variable
    // measure, so dividing the scaled maximum by the objective factor alone left a
    // column factor in it -- `stationarity_caller` on hs033's fired start read 0.5
    // (= d_3) where the caller's residual was 1. Each component is divided by its
    // own obj * d_j, the ceiling's measure; feasibility (rows and box) is the
    // caller-unit measure the guard reads. Complementarity stays as it is: no column
    // factor enters a row's value or a bound's price times its distance, and this export
    // reads the solve's own active set.
    if (column_units_ != nullptr) {
        exported.stationarity = mj.caller_row.stationarity;
        exported.feasibility = mj.caller_row.feasibility;
        exported.violation_l1 = mj.caller_row.violation_l1;
        exported.kkt_residual = std::max(exported.stationarity, exported.feasibility);
    }
    // I19-1, REPORT-ONLY: this row's work since the previous row, and the clock. Nothing
    // reads these back.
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
    // THE STREAM EQUALS `history`, IN CALLER UNITS: emitted here, after
    // the map and before the push, so `major` is this row's index in
    // the vector and every row is emitted at this one place.
    // The record is built unconditionally: it IS `history`'s row (always on), and the
    // trace emits the same object.
    // THE RECORD IS THE POINT PLUS THE ATTEMPT THAT ENDED THERE: the attempt is the
    // previous pushed row's, and step_norm is the displacement between the two rows' points
    // over x in the caller's units (a restoration sub-solve: its x-block, in the parent's
    // column units) -- 0 after a rejected attempt, the whole phase after a hand-back.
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
    // THE ITERATION EVENT, AT THE SAME SITE AND IN THE SAME UNITS:
    // after the trace emit and before the push, so the callback,
    // the `sqp.major` stream and `history` are one row, in one order, in
    // the caller's units -- and so the `rows_pushed` identity below covers
    // the callback too. `exported` is already mapped; everything else the
    // event carries was mapped at MEASURE TIME, from the point and the
    // prices this row was measured at.
    if (iteration_callback_) {
        fire_iteration_event(st, exported, mj, record);
    }
    if (st.record.best.snap_row == static_cast<Index>(st.record.out.history.size())) {
        st.record.best.snap.step_norm = record.step_norm;
        st.record.best.snap.sqp = record.sqp;
        st.record.best.snap.sqp->depth = 0;
    }
    // THE SECOND-ORDER COUNTERS: counted when the public record is pushed,
    // never when the row is built, so an attempt no record exposes is not counted.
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
    // AND NOTHING ELSE MAY PUSH: the identity is what makes
    // `rows_pushed` a reading of `history` rather than of this function.
    if (st.record.rows_pushed != static_cast<Index>(st.record.out.history.size())) {
        throw std::logic_error(
            fmt::format("SqpSolver::solve: the history holds {} rows after {} pushes -- something "
                        "other than push_history wrote to it, so the trace stream and the history "
                        "no longer describe the same rows",
                        st.record.out.history.size(), st.record.rows_pushed));
    }
    // AND NOTHING ELSE MAY FIRE THE CALLBACK, the same identity read from
    // the other side. Together with the one above it is what
    // makes "one event per history row" a checked fact rather than a claim
    // about where the call happens to sit.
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

// THE kInterrupted EXIT'S REASON: the stop token's when it, and
// not a latched callback stop, ended the major.
StopReason SqpSolverImpl::interrupt_reason(const MajorState &mj) noexcept {
    return mj.token_exit ? StopReason::kStopRequested : StopReason::kCallbackStop;
}

// THE kInterrupted EXIT'S WORDS: empty, except when the stop landed
// inside the restoration phase and the exit returned the point it was entered from.
std::string SqpSolverImpl::interrupt_detail(const RestorationState &restoration) {
    return restoration.stopped_in_recovery ? std::string("returned the point before feasibility "
                                                         "restoration")
                                           : std::string();
}

// ---------------------------------------------------------------------------
// ONE ITERATION EVENT, IN CALLER UNITS. Declared in
// sqp/sqp_solver.h, where the contract is.
//
// THIS FUNCTION COMPUTES NOTHING. Every vector and every diagnostic
// it hands out was snapshotted by `measure_iterate`, at the statement that
// measured the row, already mapped into the caller's units -- so the event
// cannot mix the row's measurement with a point `enter_restoration` moved the
// driver to afterwards. See MajorState::event_x.
// ---------------------------------------------------------------------------
void SqpSolverImpl::fire_iteration_event(SolveState &st, const SqpMajorRow &exported,
                                         const MajorState &mj, const IterationRecord &record) {
    if (!iteration_callback_) {
        return;
    }
    // The multipliers in the problem's row space, composed only for a consumer
    // that asked for vectors. A mask widened from inside a restoration event
    // reaches this row after its snapshot was taken under the narrower mask: the
    // snapshot is then empty and the event keeps the empty views (the new mask
    // takes effect at the next measured row).
    const bool want_vectors =
        payload_requests(iteration_payload_, IterationPayload::kVectors) && mj.event_x.size() != 0;
    if (want_vectors) {
        detail::compose_event_lambda(callback_rows_, mj.event_lambda_e, mj.event_lambda_i,
                                     event_lambda_scratch_);
    } else {
        event_lambda_scratch_.resize(0);
    }
    // The same rule for the G5 views: a snapshot taken under a narrower mask
    // leaves them empty.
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
    event.sqp->depth = 0; // the restoration forwarder stamps the nesting depth
    ++st.record.events_fired;
    if (const CallbackAction action = invoke_iteration_callback(event);
        action != CallbackAction::kContinue) {
        st.limits.interrupted = true;
        st.limits.stop_return_best = action == CallbackAction::kStopReturnBest;
    }
}

// ---------------------------------------------------------------------------
// THE ONE PLACE THE CALLABLE IS CALLED.
//
// `clear_iteration_callback()` used to assign nullptr to the std::function
// while that very function was on the stack, which destroys the callable's
// storage -- and every capture in it -- during its own invocation. Benign only
// for a callable whose captures are trivially destructible and unread after the
// call; a use-after-free for any other. The guard below makes the setters DEFER
// instead, and this function applies the deferral at the one safe point: the
// statement after the invocation returns.
//
// ON A THROW the guard is dropped and the deferral is LEFT STANDING rather than
// applied -- the applying assignment can allocate, and this is an unwind path.
// Every public solve entry applies it before it reads the callable, which is
// where a throwing callback's deferral lands.
// ---------------------------------------------------------------------------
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
    // NOT MINE TO APPLY: a value parked by a SINK method belongs
    // to the next solve's entry, not to the statement after a callback
    // invocation that happens to run first. The entry calls apply both kinds.
    if (pending_callback_at_entry_ && !at_solve_entry) {
        return;
    }
    iteration_callback_ = std::move(*pending_callback_);
    // THE MASK LANDS WITH THE CALLABLE. The two are parked at the
    // same statement in every setter, so applying one without the other would
    // hand the new consumer the previous one's payload.
    iteration_payload_ = pending_payload_;
    iteration_scope_ = pending_scope_;
    pending_callback_.reset();
    pending_payload_ = kDefaultIterationPayload;
    pending_scope_ = CallbackScope::kTopLevel;
    pending_callback_at_entry_ = false;
    // AND IT LANDS ON AN ACTIVE RESTORATION SUB-DRIVER TOO.
    // This is the apply point a depth-1 setter call reaches: the forwarder
    // runs inside the sub-driver's own invocation, the parent parks, and the
    // park is applied here, one statement after the parent's invocation
    // returns. Without this push the sub-driver would keep the mask it was
    // handed at `enter_restoration` for the rest of the phase.
    push_payload_to_restoration_sub();
}

// ---------------------------------------------------------------------------
// THE MASK, DOWN THE RESTORATION CHAIN.
//
// A DIRECT ASSIGNMENT AND NOT A PARK, deliberately. What is written is a plain
// enum, not the std::function the in-flight guard exists to protect, so there
// is nothing to destroy underneath a running callable -- and the sub-driver
// reads it at its NEXT `measure_iterate`, which is the next depth-1 event. The
// row being pushed when this runs was measured before the event fired, so this
// cannot retroactively change an event the consumer has already seen.
//
// RECURSIVE, so a nested restoration composes: each driver hands the mask to
// whatever sub-driver it currently has active, and a chain of any depth ends
// at the first null.
// ---------------------------------------------------------------------------
void SqpSolverImpl::push_payload_to_restoration_sub() {
    for (SqpSolverImpl *sub = restoration_sub_; sub != nullptr; sub = sub->restoration_sub_) {
        sub->iteration_payload_ = iteration_payload_;
    }
}

// THE FAILED-SUBPROBLEM ACCOUNTING, ONE SPELLING: `map_status` folds
// kIterationLimit and kNumericalError into one SolveStatus, so each failed subproblem that
// ends an attempt is counted by what it was (`qp_maxiter_exits` / `qp_numerical_exits`) and
// traced as one `subproblem_failure`. Every exit that returns on a failed main subproblem
// goes through these two: the shared block below and the exhausted-elastic no-restoration
// exit above it. `k` is the driver's run of failures after the exit was handled; a notice
// while the solve goes on, a warning when it ends the solve.
const char *SqpSolverImpl::count_qp_failure(RecordState &record, const MajorState &mj) {
    switch (mj.qs.status) {
    case QpStatus::kIterationLimit:
        ++record.out.counters.diagnostics.qp_maxiter_exits;
        return "iteration_limit";
    case QpStatus::kNumericalError:
    case QpStatus::kInexact: // resolved at the solve site; a failure if not
        ++record.out.counters.diagnostics.qp_numerical_exits;
        return "numerical_error";
    case QpStatus::kOptimal:
    case QpStatus::kInfeasible:
        break;
    }
    return nullptr;
}

void SqpSolverImpl::count_active_set_changes(SolveState &st, MajorState &mj) {
    // THE MODE-SELECTION TELEMETRY, here because THIS is where
    // `qs` is this major's answer -- the same statement block that gives
    // `region_limited` its meaning, which is the rule the six fields carry.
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

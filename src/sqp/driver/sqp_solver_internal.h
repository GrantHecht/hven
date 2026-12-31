// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

#pragma once

// sqp_solver_internal.h -- private to src/sqp/. What the files of SqpSolverImpl share besides its
// state: the helper functions that more than one of them calls. Each is described at its
// definition, in the file named above the group.

#include <chrono>
#include <cstddef>
#include <optional>
#include <string>
#include <utility>

#include <hven/detail/sqp/column_scaling.h>
#include <hven/detail/sqp/curvature_excess.h>
#include <hven/detail/sqp/kernel_qp_adapter.h>
#include <hven/detail/sqp/ladder_testing.h>
#include <hven/detail/sqp/qp_inexact_acceptance.h>

#include "sqp_solver_state.h"

// THE ANSWER GUARD'S SOURCE SEAM (v0.2.1; detail/sqp/ladder_testing.h, docs/testing.md): each
// kernel call site names its route before the call, and the injector may break the answer between
// the kernel's return and the source guard. Nothing in a production build.
#ifdef HVEN_TESTING
#define HVEN_SQP_SEAM_ROUTE(r)                                                                     \
    (::hven::detail::testing::SqpLadderSeam::current_route =                                       \
         ::hven::detail::testing::SqpLadderSeam::Route::r)
#define HVEN_SQP_SEAM_SOURCE(answer)                                                               \
    ((void)::hven::detail::testing::SqpLadderSeam::corrupt_at_source(answer, false, -1))
#else
#define HVEN_SQP_SEAM_ROUTE(r) ((void)0)
#define HVEN_SQP_SEAM_SOURCE(answer) ((void)0)
#endif

namespace hven::detail {

// ---- sqp_evaluation.cpp ----------------------------------------------------------------------

// THE READING OF ONE POINT, IN TWO PARTS: the constraint values with their Jacobians, and the
// objective with its gradient. A statement about the constraints alone -- a restoration's verdict,
// a violation -- needs the first part only, so the two failures are told apart.
struct PointReading {
    NlpEval ev;          // NaN where a quantity was not measured
    std::string failure; // the first quantity that failed here, in words; empty when none did
    bool thrown = false; // `failure` is the model's own words
};

// The measurement of the RETURNED point in the caller's units, which a scaled solve
// takes after it has ended. `failure` is left empty when nothing failed in it, and otherwise
// says why; the failure is counted here, once.
struct FinalMeasurement {
    NlpEval ev;
    SqpKkt kkt; // `finite`: the constraints' flag (evaluate_kkt_without_objective)
    std::string failure;
    // No quantity the verdict rests on failed: everything, or, where it rests on the constraints
    // alone (SqpSolverImpl::rests_on_rows), these and their Jacobians.
    bool verdict_measured = false;
    bool gradient_measured = false;
};

std::optional<std::chrono::steady_clock::time_point>
deadline_from(std::chrono::steady_clock::time_point start, double seconds);
bool deadline_passed(const std::optional<std::chrono::steady_clock::time_point> &deadline);
const Vec &column_factors_or_ones(const Vec *installed, Index n, Vec &storage);
QpStatus admitted_face(const QpProblem &qp, QpStatus outcome, QpSolution &out);
std::shared_ptr<const NlpModel> borrow_model(const NlpModel &model);
SpMatRM laid_pattern(const NlpModelAssembly &bridge, ClaimBlock block, Index row_offset,
                     Index rows);
void require_declared_box(const NlpModel &model);
Index variable_fixed_at_infinity(const Vec &lower, const Vec &upper);
void record_terminal_kkt(SqpResult &out, const SqpKkt &kkt);
void drop_scaled_space_state(detail::SqpWarmState &warm);
CallerScaleRowMeasures caller_scale_row_measures(const Vec &lo, const Vec &up, const NlpEval &ev,
                                                 const Vec &x, const detail::ProblemScaling &sc,
                                                 const Vec *column_units = nullptr);
double violation_l1_caller_units(const Vec &ce, const Vec &ci, const detail::ProblemScaling &sc);
std::optional<double> linearized_violation_l1(const QpProblem &qp, const Vec &p, Index model_me,
                                              Index model_mi, const detail::ProblemScaling &sc);
Vec reform_bound_prices(const Vec &z, const Vec &grad_lag, const Vec &x, const Vec &lo,
                        const Vec &up, std::optional<double> activity_tol);
double bound_stationarity(double gradient, bool at_lower, bool at_upper);
double largest_miss(const Vec &ce, const Vec &ci);
void require_infinite_bound(double infinite_bound, const char *who);
double largest_price(const SqpResult &r);
bool stored_values_finite(const SpMatRM &m);
bool jacobian_values_finite(const NlpEval &ev);
void note_evaluation_error(EvaluationErrors &log, std::string what);
NlpEval unevaluable_bundle(const AssemblyEvalSeam &seam);
const char *nonfinite_value_name(const NlpEval &ev);
bool model_values_finite(const NlpEval &ev);
void note_nonfinite_values(EvaluationErrors &log, const NlpEval &ev, const char *where);
NlpEval trial_values(AssemblyEvalSeam &seam, const Vec &x, EvaluationErrors &log);
NlpEval trial_full(AssemblyEvalSeam &seam, const Vec &x, const Vec &lambda_e, const Vec &lambda_i,
                   EvaluationErrors &log, const char *where);
void clear_diagnostics(SqpResult &out);
bool rows_finite(const NlpEval &ev);
bool objective_finite(const NlpEval &ev);
PointReading read_rows_then_objective(AssemblyEvalSeam &seam, const Vec &x, bool skip_f,
                                      bool skip_gradient);
SqpKkt evaluate_kkt_without_objective(const AssemblyEvalSeam &seam, const NlpEval &ev, const Vec &x,
                                      const Vec &lambda_e, const Vec &lambda_i, double bound_tol);
FinalMeasurement final_measurement(AssemblyEvalSeam &seam, bool rests_on_rows, const Vec &x,
                                   const Vec &lambda_e, const Vec &lambda_i, double bound_tol,
                                   bool skip_f, bool skip_gradient, EvaluationErrors &log);
detail::DeclaredDiagnostics declared_diagnostics_of(const FinalMeasurement &m,
                                                    const AssemblyEvalSeam &seam, const Vec &x,
                                                    const Vec &lambda_e, const Vec &lambda_i,
                                                    const Vec &z, double bound_tol);
void report_measured_parts(SqpResult &out, const AssemblyEvalSeam &seam, const Vec &ce,
                           const Vec &ci, double bound_tol);
void refresh_derivatives_at(AssemblyEvalSeam &seam, NlpEval &ev, const Vec &x,
                            std::string &failure);
void note_derivative_failure(EvaluationErrors &log, const NlpEval &ev, const std::string &failure,
                             const char *where);
std::string describe_sub_solve_failure(StopReason reason, const std::string &detail);
const char *nonfinite_subproblem_name(const QpProblem &qp);
bool subproblem_data_finite(const QpProblem &qp);
bool subproblem_box_legal(const QpProblem &qp);

// THE SUBPROBLEM SCREEN (defined beside subproblem_data_finite below): what a QP engine refuses
// at its entry, checked on the problem the kernel is actually handed, and the failed answer a
// refused problem takes instead of a kernel call.
bool subproblem_admissible(const QpProblem &qp, detail::QnLiftBridge *qn,
                           detail::InnerPlace lift_place, detail::InnerFailures *failures,
                           bool kernel_solves);
QpSolution screened_subproblem_failure(const QpProblem &qp);

// ---- sqp_record.cpp --------------------------------------------------------------------------

// The stop detail of a converged solve whose returned point was moved. It is kept where that
// verdict is then withdrawn. The distance is the activity test's: feasibility_tol in the solve's
// units or in the caller's, so in the caller's up to the column factor times it.
inline constexpr const char *kMovedOntoBoundsNote =
    "variables at a bound within the activity tolerance (feasibility_tol, in the solve's units or "
    "in yours) were moved onto it";

void record_scaling_report(SqpResult &out, const detail::ProblemScaling &sc, const SqpKkt &kkt);
Index &counter_on_use(ExperimentalCounters &xc, std::size_t slot);
QpTraceOutcome trace_outcome_of(QpStatus status);
void emit_qp_mode_line(TraceSink *sink, QpTraceMode mode, QpTraceOutcome outcome,
                       QpTraceModeSite site, Index iters);
std::string keeping_the_move_note(std::string why, const std::string &held);
QpDumpConfig qp_dump_config(const SqpOptions &o, std::uint64_t solver_id);
void tag_qp_dump(const QpEngine &engine, bool sub_driver, Index major, const char *site);
QpTraceMode trace_mode_of(QpMode mode);
SolveBeginTraceEvent make_solve_begin_event(const SqpOptions &opts, const AssemblyEvalSeam &seam,
                                            const ProblemStatistics &statistics);
ProblemStatistics census_from_seam(const AssemblyEvalSeam &seam, Index absent_bounds);
void count_rejection(SqpCounters &c, detail::RejectCause cause, Index run_position);
std::optional<detail::QpSecondOrderReport> report_of(const QpSolution &qs);
IterationRecord make_sqp_iteration_record(const SqpMajorRow &r, const SqpMajorRow *prev,
                                          QpTraceMode prev_mode, std::optional<double> reached_norm,
                                          Index major, QpTraceMode configured_mode, Index depth);
SolveEndTraceEvent make_sqp_solve_end_event(const SqpResult &r, bool declared);
MessageTraceEvent make_sqp_message(MessageKind kind, std::optional<Index> iter);

// ---- sqp_start.cpp ---------------------------------------------------------------------------

void require_consistent_core(const WarmStart &data);
void require_finite_core(const WarmStart &data);
void validate_staged_polish(const WarmStart &data);

// ---- sqp_qp_engines.cpp ----------------------------------------------------------------------

struct SideAnswer {
    QpSolution solution;
    detail::KernelQpRefusal refusal = detail::KernelQpRefusal::kNone;
    bool taken_refused = false; // KernelQpAnswer::taken_refused
    bool start_refused = false; // KernelQpAnswer::start_refused
};

bool started_warm(const detail::KernelQpAnswer &a);
void count_kernel_call(detail::MainKernelCounts &count, const detail::KernelQpAnswer &a);
void count_box_projection(ExperimentalCounters &xc, const detail::BoxProjectedStep &b);
detail::QpInexactBounds scaled_solve_bounds(const SqpOptions &opts,
                                            const detail::DualSignUnits *units);
detail::KernelQpAnswer solve_and_dump(detail::KernelQpAdapter &kernel, const QpEngine &engine,
                                      const detail::KernelQpRequest &r);
const QpProblem &with_hessian(const QpProblem &qp, detail::QnLiftBridge *qn);
const detail::LowRankHessian *low_rank_of(detail::QnLiftBridge *qn);
QpOptions engine_qp_options(const SqpOptions &o);
std::optional<IpqpSeed> build_ipqp_staged_seed(const WarmStart &data, Index n, Index me, Index mi);
Vec prox_center_lambda(const detail::EqualityBasis *basis, const Vec &lambda_e, const Vec &lambda_i,
                       bool &lift_ok, detail::InnerFailures *failures);

// ---- sqp_elastic_ladder.cpp ------------------------------------------------------------------

void corrupt_optimal_answer(QpSolution &qs);

// ---- sqp_subproblem.cpp ----------------------------------------------------------------------

struct EqualityRefresh {
    bool split_changed = false;   // the QP's equality block differs from the previous split's
    bool hand_off = false;        // two-iterate trigger fired: every row returns to the QPs
    bool affine_evidence = false; // ... on a row the report names (not a negligible one)
};

void record_computation(SqpEqualityBasisReport &rep, const detail::EqualityBasis &b);
void recompute_equality_basis(EqualityBasisState &eb, SqpEqualityBasisReport &rep,
                              const SpMatRM &Je, const Vec &lower, const Vec &upper, Index major);
void hand_off_equality_basis(EqualityBasisState &eb, SqpEqualityBasisReport &rep, Index me);
void refuse_equality_basis(EqualityBasisState &eb, SqpEqualityBasisReport &rep, Index me);
EqualityRefresh refresh_equality_basis(EqualityBasisState &eb, SqpEqualityBasisReport &rep,
                                       const NlpEval &ev, const Vec &x, const Vec &lower,
                                       const Vec &upper, double feas_tol, Index major);
bool recompute_after_qp_failure(EqualityBasisState &eb, SqpEqualityBasisReport &rep,
                                const NlpEval &ev, const Vec &lower, const Vec &upper, Index major);
QpProblem build_reduced_soc_subproblem(const detail::EqualityBasis &basis, const QpProblem &qp,
                                       const NlpEval &ev, const NlpEval &ev_trial, const Vec &p,
                                       const std::vector<bool> &ineq_active, bool &ok,
                                       detail::InnerFailures *failures);
void qn_reset(detail::QnModel &qn, detail::QnLiftBridge &bridge, Index &skip_streak,
              detail::ResetReason reason, SqpCounters &c);
Vec lagrangian_gradient(const NlpEval &ev, const Vec &lambda_e, const Vec &lambda_i);
void qn_offer_pair(detail::QnModel &qn, detail::QnLiftBridge &bridge, Index &skip_streak,
                   const Vec &s, const Vec &y, double x_inf, SqpCounters &c);
void fold_qn_tally(detail::QnLiftBridge &bridge, SqpCounters &c);
void fold_restoration_qn_counters(SqpCounters &into, const SqpCounters &from);
bool release_step_limit_pins(QpSolution &qs, const std::vector<std::uint8_t> &sides);
bool region_limited_after_pins(const QpSolution &qs, const std::vector<std::uint8_t> &sides);
bool projection_zeroes_step(const Vec &x, const Vec &lo, const Vec &up, const QpSolution &qs,
                            bool region_limited, double qp_feasibility_tol);

// ---- templates -------------------------------------------------------------------------------

// What the SSN and the interior engine report under the same names: the point, its activity, the
// dense factor's counts. The status and the second-order report are the caller's to set.
template <class Result> void copy_kernel_answer(const Result &res, QpSolution &qs) {
    qs.x = res.x;
    qs.lambda_e = res.lambda_e;
    qs.lambda_i = res.lambda_i;
    qs.z = res.z;
    qs.bound_state = res.bound_state;
    qs.ineq_active = res.ineq_active;
    qs.tr_active = res.tr_active;
    qs.counters.diagnostics.dense_platform_retakes = res.dense_platform_retakes;
    qs.counters.diagnostics.dense_flagged_factorizations = res.dense_flagged_factorizations;
    qs.counters.dense_factorizations = res.dense_factorizations;
    qs.counters.diagnostics.dense_singular_refactors = res.dense_singular_refactors;
    qs.counters.diagnostics.dense_solve_residual_refusals = res.dense_solve_residual_refusals;
}

// THE COST OF ONE refine_on_face CALL, added to the bill of the answer that it refined (QpCounters)
// or to the solve's (SqpCounters). THE EQP-REFINEMENT COUNTER GROUP (solver_counters.h) is what
// such a call can spend: the EQP-site residual check's cost and verdict, the unregularized polish's
// steps. The terminal-polish fields are structurally 0 there -- no walk runs. The face's
// certificate reading travels with it.
template <class Total, class Paid> void fold_face_refinement(Total &total, const Paid &paid) {
    total.factorizations += paid.factorizations;
    total.dense_factorizations += paid.dense_factorizations;
    auto &sum = total.diagnostics;
    const auto &d = paid.diagnostics;
    sum.eqp_refine_steps += d.eqp_refine_steps;
    sum.eqp_refine_iters += d.eqp_refine_iters;
    sum.eqp_residual_refusals += d.eqp_residual_refusals;
    sum.eqp_row_drift_refusals += d.eqp_row_drift_refusals;
    sum.optimal_row_gray_exits += d.optimal_row_gray_exits;
    sum.sparse_scaled_retakes += d.sparse_scaled_retakes;
    sum.sparse_matched_retakes += d.sparse_matched_retakes;
    sum.sparse_retake_refusals += d.sparse_retake_refusals;
    sum.eqp_polish_steps += d.eqp_polish_steps;
    sum.dense_platform_retakes += d.dense_platform_retakes;
    sum.dense_flagged_factorizations += d.dense_flagged_factorizations;
    sum.dense_singular_refactors += d.dense_singular_refactors;
    sum.dense_shifted_solve_refusals += d.dense_shifted_solve_refusals;
    detail::accumulate_terminal_certificate_counters(sum.terminal_certificate,
                                                     d.terminal_certificate);
}

// The work that every walk solve can spend, under the names that a QP answer (QpCounters) and a
// restoration sub-solve (SqpCounters) share: a refinement's, and what only a whole solve has.
template <class Paid> void fold_walk_work(SqpCounters &total, const Paid &paid) {
    fold_face_refinement(total, paid);
    total.symbolic_analyses += paid.symbolic_analyses;
    SqpDiagnosticCounters &sum = total.diagnostics;
    const auto &d = paid.diagnostics;
    sum.border_refine_steps += d.border_refine_steps;
    sum.converged_refinement_arms += d.converged_refinement_arms;
    sum.dense_shifted_k0_fallbacks += d.dense_shifted_k0_fallbacks;
    sum.dense_shifted_terminations += d.dense_shifted_terminations;
    sum.terminal_polish_solves += d.terminal_polish_solves;
    sum.terminal_polish_rejected += d.terminal_polish_rejected;
    sum.terminal_polish_adopted += d.terminal_polish_adopted;
    sum.verdict_refine_steps += d.verdict_refine_steps;
    sum.suspect_escalations += d.suspect_escalations;
    sum.inertia_suspect_verdicts += d.inertia_suspect_verdicts;
    sum.inertia_wrong_verdicts += d.inertia_wrong_verdicts;
}

// A subproblem beside the main one -- a rung, a correction -- on the active-set kernel. Without an
// answer it is a failed one, whatever the reason, and x is the zero step. The request is built
// inside the boundary, so an exception out of the bridge is a failed answer too.
template <class MakeRequest>
SideAnswer solve_side_on_kernel(detail::InnerPlace place, detail::KernelQpAdapter &adapter,
                                const QpEngine &engine, const QpProblem &qp,
                                detail::SideKernelCounts &count, bool infeasible_is_failure,
                                detail::InnerFailures *failures, detail::QnLiftBridge *qn,
                                MakeRequest &&make_request) {
    detail::KernelQpAnswer a = detail::inner_kernel(
        place, failures, adapter, [&] { return solve_and_dump(adapter, engine, make_request()); });
    ++count.asked;
    count.warm += started_warm(a) ? 1 : 0;
    count.iterations += a.iterations;
    count.factorizations += a.factorizations;
    const QpStatus status = a.solution.status;
    const bool taken_refused = a.usable() && a.taken_refused;
    ++(!a.usable()                       ? count.refused[static_cast<std::size_t>(a.refusal)]
       : status == QpStatus::kOptimal    ? count.optimal
       : status == QpStatus::kInfeasible ? count.infeasible
                                         : count.inexact);
    if (!a.usable() || (infeasible_is_failure && status == QpStatus::kInfeasible)) {
        a.solution = {};
        detail::refuse_broken_qp_answer(a.solution, qp.n(), qp.me(), qp.mi());
        a.solution.x = Vec::Zero(qp.n());
        // soc_qp_iteration_limits and the row's rung status read it.
        a.solution.status = a.usable() ? QpStatus::kNumericalError : status;
        a.solution.counters.minor_iters = a.iterations;
        a.solution.counters.factorizations = a.factorizations;
    }
    if (qn != nullptr) {
        a.solution.second_order.diagnostics.formulation = QpFormulation::kQuasiNewtonMixedLift;
    }
    return {std::move(a.solution), a.refusal, taken_refused, a.start_refused};
}

template <class Build> void SqpSolverImpl::emit_message(Build &&build) const {
    if (ipqp_trace_ != nullptr) {
        ipqp_trace_->on_message(build());
    }
}

} // namespace hven::detail

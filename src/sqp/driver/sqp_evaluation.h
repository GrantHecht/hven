// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

#pragma once

// sqp_evaluation.h -- private: what sqp_evaluation.cpp offers to the other files of this folder.
// Declarations and two small types; what is used outside this folder is in sqp_solver_impl.h.

#include <cassert>
#include <chrono>
#include <cstddef>
#include <cstring>
#include <optional>
#include <string>

#include <hven/detail/model/problem_access.h>
#include <hven/detail/solver/result_message.h>
#include <hven/detail/sqp/inner_boundary.h>
#include <hven/detail/sqp/sqp_solver_impl.h>
#include <hven/detail/warmstart/sqp_warm_state.h>

#include "sqp_solver_state.h"

namespace hven::detail {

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
double seconds_since(std::chrono::steady_clock::time_point start);
const Vec &column_factors_or_ones(const Vec *installed, Index n, Vec &storage);
std::shared_ptr<const NlpModel> borrow_model(const NlpModel &model);
SpMatRM laid_pattern(const NlpModelAssembly &nlp_assembly, ClaimBlock block, Index row_offset,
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

// THE SUBPROBLEM SCREEN (defined beside subproblem_data_finite in sqp_evaluation.cpp): what a QP
// engine refuses at its entry, checked on the problem the kernel is actually handed, and the failed
// answer a refused problem takes instead of a kernel call.
bool subproblem_admissible(const QpProblem &qp, detail::QnLiftBridge *qn,
                           detail::InnerPlace lift_place, detail::InnerFailures *failures,
                           bool kernel_solves);
QpSolution screened_subproblem_failure(const QpProblem &qp);
bool release_step_limit_pins(QpSolution &qs, const std::vector<std::uint8_t> &sides);
bool region_limited_after_pins(const QpSolution &qs, const std::vector<std::uint8_t> &sides);
bool projection_zeroes_step(const Vec &x, const Vec &lo, const Vec &up, const QpSolution &qs,
                            bool region_limited, double qp_feasibility_tol);

} // namespace hven::detail

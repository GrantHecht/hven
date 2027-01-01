// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

#pragma once

// sqp_qp_engines.h -- private: what sqp_qp_engines.cpp offers to the other files of this folder,
// and templates: the side problem on the kernel engine, the copy of an engine's answer, the sums of
// counters.
// Member functions are declared in sqp_solver_impl.h.

#include <cassert>
#include <cstddef>
#include <cstring>
#include <optional>
#include <utility>

#include <hven/detail/solver/result_message.h>
#include <hven/detail/sqp/equality_basis.h>
#include <hven/detail/sqp/inner_boundary.h>
#include <hven/detail/sqp/kernel_qp_adapter.h>
#include <hven/detail/sqp/qp_inexact_acceptance.h>
#include <hven/detail/sqp/sqp_engine_selection.h>
#include <hven/detail/sqp/sqp_solver_impl.h>

namespace hven::detail {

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

} // namespace hven::detail

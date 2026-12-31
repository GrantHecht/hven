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

template <class Build> void SqpSolverImpl::emit_message(Build &&build) const {
    if (ipqp_trace_ != nullptr) {
        ipqp_trace_->on_message(build());
    }
}

} // namespace hven::detail

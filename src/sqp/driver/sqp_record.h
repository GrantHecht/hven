// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

#pragma once

// sqp_record.h -- private: what sqp_record.cpp offers to the other files of this folder.
// Declarations and one constant; member functions are declared in sqp_solver_impl.h.

#include <cassert>
#include <cstddef>
#include <cstring>
#include <optional>
#include <string>

#include <hven/detail/solver/result_message.h>
#include <hven/detail/sqp/qp_inexact_acceptance.h>
#include <hven/detail/sqp/sqp_engine_selection.h>
#include <hven/detail/sqp/sqp_solver_impl.h>

namespace hven::detail {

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

} // namespace hven::detail

// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// sqp_solver.cpp -- the `solve` functions of `SqpSolverImpl` and the loop over the iterations.
// Where an iteration says that the solve is over, the loop calls the function for that end; it also
// compares a new end with a kept one after the last measurement.
// Not here: the public class (sqp/sqp_solver_handle.cpp), the start (sqp_start.cpp), one iteration
// (sqp_major.cpp), the result (sqp_termination.cpp). Restoration (sqp_restoration.cpp) and the
// solve in scaled variables (sqp_scaled_solve.cpp) run a whole solve inside a solve, so they call
// this file. README.md says what st, mj, seam, bridge and a major iteration are.

#include <algorithm>
#include <cassert>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstring>
#include <exception>
#include <limits>
#include <optional>
#include <stdexcept>

#include <fmt/format.h>

#include <hven/detail/linear/analysis_tally.h>
#include <hven/detail/sqp/sqp_solver_impl.h>

// The trace sinks of the solver are held by unique_ptr and built, replaced and destroyed in this
// file, which therefore needs their types complete (console_trace_sink.h).
#include <hven/detail/kkt/kkt_factor.h>
#include <hven/detail/model/problem_access.h>
#include <hven/detail/solver/callback_rows.h>
#include <hven/detail/solver/kernel_solve_scope.h>
#include <hven/detail/solver/result_message.h>
#include <hven/detail/sqp/qp_inexact_acceptance.h>
#include <hven/detail/sqp/sqp_engine_selection.h>
#include <hven/detail/warmstart/sqp_warm_access.h>
#include <hven/detail/warmstart/sqp_warm_state.h>
#include <hven/detail/warmstart/warm_start_access.h>
#include <hven/trace/console_trace_sink.h>

#include "sqp_evaluation.h"
#include "sqp_qp_engines.h"
#include "sqp_record.h"
#include "sqp_solver_internal.h"
#include "sqp_start.h"
#include "sqp_subproblem.h"

namespace hven::detail {

SqpSolverImpl::SqpSolverImpl(const SqpOptions &opts)
    : opts_(validated(opts)), experimental_(resolve_sqp_experimental(opts_.experimental)),
      engine_(std::make_unique<QpEngine>(engine_qp_options(opts), opts.common.threads,
                                         opts.linear.dense_policy, experimental_.qp)) {
    engine_->set_dump(qp_dump_config(opts_, dump_solver_id_));
}

SqpSolverImpl::SqpSolverImpl(const SqpOptions &opts, RestorationSubDriverTag)
    : SqpSolverImpl(opts) {
    allow_restoration_ = false;
    is_restoration_sub_driver_ = true;
}

// Here and not in the header, because the types of the two trace sinks are complete here only.
SqpSolverImpl::~SqpSolverImpl() = default;

void SqpSolverImpl::set_options(SqpOptions o) {
    if (solve_in_flight_ || public_solve_in_flight_) {
        throw std::logic_error(
            "SqpSolver::set_options: a solve is in flight on this driver; options may only be "
            "replaced between calls");
    }
    // First everything that can throw, so that a refusal leaves the solver as it was: the test of
    // the options, then the new engine.
    validate(o);

    SqpExperimental fresh_experimental = resolve_sqp_experimental(o.experimental);
    auto fresh = std::make_unique<QpEngine>(engine_qp_options(o), o.common.threads,
                                            o.linear.dense_policy, fresh_experimental.qp);
    fresh->set_dump(qp_dump_config(o, dump_solver_id_));
    if (ledger_ != nullptr) {
        fresh->attach_ledger(ledger_, label_prefix_ + "_qp");
        // The records are numbered by the engine's solves; the new engine goes on counting.
        fresh->adopt_solve_counter(engine_->solve_counter());
    }

    // From here on nothing throws.
    engine_ = std::move(fresh);
    experimental_ = fresh_experimental;
    // Each engine has its own copy of the options, so all that were built for the old ones go. They
    // are built again at their next use.
    ssn_engine_.reset();
    ipqp_engine_.reset();
    elastic_ipqp_engine_.reset();
    cap_retry_engine_.reset();
    cap_retry_engine_cap_ = 0;
    algebra_retry_engine_.reset();
    kernel_engine_.reset();
    kernel_rung_engine_.reset();
    // SqpOptions is moved without an exception; a static_assert in tests/solver/test_options.cpp
    // holds that. If it could throw, this line would have to come before the engine is replaced.
    opts_ = std::move(o);
}

void SqpSolverImpl::attach_ledger(Ledger *ledger, std::string label_prefix) {
    ledger_ = ledger;
    label_prefix_ = std::move(label_prefix);
    solve_counter_ = 0;
    engine_->attach_ledger(ledger, label_prefix_ + "_qp");
}

void SqpSolverImpl::use_active_set_kernel(bool on) {
    SqpOptions o = opts_;
    o.experimental.set("sqp.active_set_kernel", on ? "true" : "false");
    set_options(std::move(o));
}

SqpResult SqpSolverImpl::solve(const NlpModel &model) {
    // Here the clock includes the call of start_point().
    const auto entry = std::chrono::steady_clock::now();
    SqpResult out = solve(model, model.start_point());
    out.wall_seconds =
        std::chrono::duration<double>(std::chrono::steady_clock::now() - entry).count();
    return out;
}

// The overloads with a model build an assembly for each call, which reads the patterns of the
// model's three derivatives. A caller who solves one model many times can keep an assembly and use
// the other overloads.
SqpResult SqpSolverImpl::solve(const NlpModel &model, const Vec &x0) {
    return solve(model, x0, SolveBudget{});
}

SqpResult SqpSolverImpl::solve(const NlpModel &model, const Vec &x0, SolveBudget budget) {
    return solve_on_model(model, x0, budget);
}

SqpResult SqpSolverImpl::solve(const NlpModel &model, const Vec &x0,
                               const detail::SqpWarmState &warm, SolveBudget budget) {
    return solve_on_model(model, x0, warm, budget);
}

SqpResult SqpSolverImpl::solve(NlpModelAssembly &nlp_assembly, const Vec &x0) {
    return solve(nlp_assembly, x0, SolveBudget{});
}

SqpResult SqpSolverImpl::solve(NlpModelAssembly &nlp_assembly, const Vec &x0, SolveBudget budget) {
    return solve_from_entry(nlp_assembly, x0, budget, std::nullopt);
}

SqpResult SqpSolverImpl::solve(NlpModelAssembly &nlp_assembly, const Vec &x0,
                               const detail::SqpWarmState &warm, SolveBudget budget) {
    return solve_from_entry(nlp_assembly, x0, warm, budget, std::nullopt);
}

// A caller's warm start is tested in two places. What can be said without a problem is tested
// first, in solve_from_entry; sizes and declaration are tested in consume_payload, when the seam
// exists.

SqpResult SqpSolverImpl::solve(const NlpModel &model, const Vec &x0, const WarmStart &warm,
                               SolveBudget budget) {
    return solve_on_model(model, x0, warm, budget);
}

SqpResult SqpSolverImpl::solve(NlpModelAssembly &nlp_assembly, const Vec &x0, const WarmStart &warm,
                               SolveBudget budget) {
    return solve_from_entry(nlp_assembly, x0, warm, budget, std::nullopt);
}

// Called while `opts_` is initialized, before the first engine exists: a bad option is refused
// here, and not by an engine with a message about its own argument.
const SqpOptions &SqpSolverImpl::validated(const SqpOptions &opts) {
    validate(opts);
    return opts;
}

template <class... Rest>
SqpResult SqpSolverImpl::solve_on_model(const NlpModel &model, Rest &&...rest) {
    require_declared_box(model);
    // The clock starts before the assembly is built, which is work of this call. It replaces the
    // shorter time that the inner call has measured.
    const auto entry = std::chrono::steady_clock::now();
    NlpModelAssembly nlp_assembly{borrow_model(model), opts_.common.infinite_bound};
    // The start goes along for IterationEvent::elapsed_seconds.
    SqpResult out = solve_from_entry(nlp_assembly, std::forward<Rest>(rest)..., entry);
    out.wall_seconds =
        std::chrono::duration<double>(std::chrono::steady_clock::now() - entry).count();
    return out;
}

SqpResult
SqpSolverImpl::solve_from_entry(NlpModelAssembly &nlp_assembly, const Vec &x0, SolveBudget budget,
                                std::optional<std::chrono::steady_clock::time_point> outer_entry) {
    // Without a warm start. What an earlier solve has staged for the interior-point engine is
    // dropped.
    return solve_at_entry(nlp_assembly, x0, budget, outer_entry, [&](const AssemblyEvalSeam &) {
        ipqp_staged_seed_.reset();
        payload_polish_ignored_ = 0;
        return detail::SqpWarmState{};
    });
}

SqpResult
SqpSolverImpl::solve_from_entry(NlpModelAssembly &nlp_assembly, const Vec &x0,
                                const detail::SqpWarmState &warm, SolveBudget budget,
                                std::optional<std::chrono::steady_clock::time_point> outer_entry) {
    // No start for the interior-point engine is made from a SqpWarmState. One that an earlier solve
    // has staged and not used is dropped.
    ipqp_staged_seed_.reset();
    payload_polish_ignored_ = 0;
    return solve_at_entry(
        nlp_assembly, x0, budget, outer_entry,
        [&](const AssemblyEvalSeam &) -> const detail::SqpWarmState & { return warm; });
}

SqpResult
SqpSolverImpl::solve_from_entry(NlpModelAssembly &nlp_assembly, const Vec &x0,
                                const WarmStart &warm, SolveBudget budget,
                                std::optional<std::chrono::steady_clock::time_point> outer_entry) {
    // Here and not in the public overload, so that a defect of the model is reported before one of
    // the warm start.
    require_consistent_core(warm);
    require_finite_core(warm);
    validate_staged_polish(warm);

    // consume_payload also drops what an earlier solve has staged and sets the count of unused
    // polish blocks.
    return solve_at_entry(nlp_assembly, x0, budget, outer_entry, [&](const AssemblyEvalSeam &seam) {
        return consume_payload(seam, nlp_assembly, x0, warm);
    });
}

template <class MakeWarm>
SqpResult
SqpSolverImpl::solve_at_entry(NlpModelAssembly &nlp_assembly, const Vec &x0, SolveBudget budget,
                              std::optional<std::chrono::steady_clock::time_point> outer_entry,
                              const MakeWarm &make_warm) {
    // From the seam to the exported warm start. With a model the clock has started earlier, before
    // the assembly was built. timing.engine_seconds is a shorter time.
    const auto entry = outer_entry.value_or(std::chrono::steady_clock::now());
    // For IterationEvent::elapsed_seconds.
    entry_time_ = entry;
    event_count_ = 0;
    // An iteration callback that was set during the last solve and is not in effect yet takes
    // effect here, before anything reads it.
    own_callback_.begin_solve();
    // The seam evaluates the assembly. The assembly itself goes along too, because a restoration
    // phase builds its model from it.
    adopt_assembly_threshold(nlp_assembly);
    AssemblyEvalSeam seam{nlp_assembly};
    const detail::SqpWarmState &warm = make_warm(seam);
    // Without the seam, the reading of the warm start and the ledger
    // (SqpSolveRecord::wall_seconds).
    const auto t0 = std::chrono::steady_clock::now();
    SqpResult out = solve_column_scaled(seam, nlp_assembly, x0, warm, budget);
    const auto t1 = std::chrono::steady_clock::now();
    SqpResult done = record_solve(std::move(out), std::chrono::duration<double>(t1 - t0).count());
    // After record_solve, which can throw: the solve then does not count as completed.
    capture_completed_warm_start(done, seam, nlp_assembly);
    done.wall_seconds =
        std::chrono::duration<double>(std::chrono::steady_clock::now() - entry).count();
    return done;
}

void SqpSolverImpl::adopt_assembly_threshold(const NlpModelAssembly &nlp_assembly) {
    if (nlp_assembly.infinite_bound() != opts_.common.infinite_bound) {
        throw std::invalid_argument(fmt::format(
            "SqpSolver::solve: the bridge was laid under infinite_bound = {}, and this solve's "
            "common.infinite_bound is {}. A bridge reads its box once, under its own threshold; "
            "lay it under {} (NlpModelAssembly(model, {})) or solve it under {}",
            nlp_assembly.infinite_bound(), opts_.common.infinite_bound, opts_.common.infinite_bound,
            opts_.common.infinite_bound, nlp_assembly.infinite_bound()));
    }
    solve_absent_bounds_ = nlp_assembly.absent_bounds() + nlp_assembly.model().absent_bounds();
}

SqpResult SqpSolverImpl::record_solve(SqpResult out, double wall_seconds) {
    // Written here, because every solve that returns an answer comes through here, also one whose
    // start could not be evaluated.
    out.timing.engine_seconds = wall_seconds;
    // Without the iterations of restoration phases, which are in `counters.restoration_iters`.
    out.iterations = out.counters.major_iters;
    // Counted in consume_payload, before the solve.
    out.counters.polish_ignored = payload_polish_ignored_;
    // Here, because make_warm_start is static and the proximal weight is kept in the solver. At
    // weight 0 nothing is exported. If the weight grew only in attempts that were given up, the
    // centre stays empty.
    if (ssn_prox_sigma_out_ > 0.0) {
        detail::SqpWarmState &native = detail::SqpWarmAccess::mutable_state(out.sqp_warm_start);
        native.has_prox_center = true;
        native.prox_sigma = ssn_prox_sigma_out_;
        native.prox_center_x = ssn_prox_center_x_out_;
        native.prox_center_lambda = ssn_prox_center_lambda_out_;
    }
    if (ledger_ != nullptr) {
        SqpSolveRecord rec;
        rec.label = fmt::format("{}_{}", label_prefix_, solve_counter_);
        rec.status = out.status;
        rec.counters = out.counters;
        // Copies of fields of `counters` (SqpSolveRecord).
        rec.start_level_used = out.counters.start_level_used;
        rec.full_step_majors = out.counters.diagnostics.full_step_majors;
        rec.watchdog_restores = out.counters.watchdog_restores;
        rec.soc_steps = out.counters.soc_steps;
        rec.soc_applied = out.counters.diagnostics.soc_applied;
        rec.border_refine_steps = out.counters.diagnostics.border_refine_steps;
        rec.eqp_refine_steps = out.counters.diagnostics.eqp_refine_steps;
        rec.factorizations_saved = out.counters.start_level_used == StartLevel::kHot ? 1 : 0;
        rec.ssn_iters = out.counters.diagnostics.ssn.ssn_iters;
        rec.ssn_bulk_flips = out.counters.diagnostics.ssn.ssn_bulk_flips;
        rec.ssn_escapes = out.counters.diagnostics.ssn.ssn_escapes;
        rec.wall_seconds = wall_seconds;
        ledger_->record(rec);
        ++solve_counter_;
    }
    return out;
}

void SqpSolverImpl::capture_completed_warm_start(SqpResult &out, const AssemblyEvalSeam &seam,
                                                 const NlpModelAssembly &nlp_assembly) {
    // A failed test leaves the capture out. To throw would lose a finished result for the sake of a
    // by-product.
    const auto skip_capture = [this] {
        completed_warm_ = WarmStart{};
        solve_completed_ = false;
    };

    // The result is in the declared space already, so its vectors are taken as they are, after a
    // test of their sizes. An empty row block becomes zeros of the declared size. An empty point
    // does not: that would be a point where no solve has been.
    const auto row_block = [](const Vec &reported, Index declared, Vec &dst) {
        if (reported.size() == 0) {
            dst = Vec::Zero(declared);
            return true;
        }
        if (reported.size() != declared) {
            return false;
        }
        dst = reported;
        return true;
    };

    if (out.x.size() != seam.n() || out.z.size() != seam.n()) {
        skip_capture();
        return;
    }
    WarmStart captured;
    detail::WarmStartAccess::primal(captured) = out.x;
    detail::WarmStartAccess::bound(captured) = detail::warm_start_prices(out.z);
    if (!row_block(detail::engine_rows(out).lambda_e, seam.me(),
                   detail::WarmStartAccess::eq(captured)) ||
        !row_block(detail::engine_rows(out).lambda_i, seam.mi(),
                   detail::WarmStartAccess::iq(captured))) {
        skip_capture();
        return;
    }

    // The key belongs to this solve, so it is read now: later the assembly can have another one. It
    // is the key of the declaration, not of the layout (consume_payload). The call can throw, and
    // then the capture is left out as well.
    try {
        detail::WarmStartAccess::key(captured) = declaration_key(nlp_assembly.declaration());
    } catch (const std::exception &) {
        skip_capture();
        return;
    }

    // This engine writes no extensions.
    completed_warm_ = std::move(captured);
    solve_completed_ = true;
    // A copy for the result, which stays as it is when this object solves again.
    out.warm_start = completed_warm_;
}

// A second solve on this driver would run through the running one's QP engines,
// counters, clock and callback state.
PublicSolveScope SqpSolverImpl::enter_public_solve() {
    refuse_public_solve_in_flight();
    return PublicSolveScope(public_solve_in_flight_);
}

void SqpSolverImpl::refuse_public_solve_in_flight() const {
    if (public_solve_in_flight_) {
        throw std::logic_error("SqpSolver::solve: a solve is in flight on this driver; another may "
                               "only be started between calls");
    }
}

void SqpSolverImpl::clear_call_records() {
    last_stop_reason_ = StopReason::kNone;
    stop_detail_.clear();
    unmeasured_reason_.clear();
    inner_failures_ = {};
    interrupted_ready_ = false;
    interrupted_result_ = SqpResult{};
    finish_record_.absolute_at_cut = true;
    proved_distance_.clear();
    kernel_counts_ = {};
    elastic_kernel_counts_ = {};
    correction_kernel_counts_ = {};
    restoration_kernel_counts_.clear();
    elastic_stop_counts_ = {};
}

SqpResult SqpSolverImpl::solve_impl(AssemblyEvalSeam &seam, NlpModelAssembly &nlp_assembly,
                                    const Vec &x0, const detail::SqpWarmState &warm,
                                    SolveBudget budget) {
    // Set at this one place, which each public solve reaches once, and cleared by an exception too.
    // A restoration phase is solved by an object of its own, so a flag is enough. If a solve could
    // start inside a solve on the same object, this would have to be a count.
    solve_in_flight_ = true;
    const OnExit solve_guard{[this] { solve_in_flight_ = false; }};
    clear_call_records();
    validate(budget);

    // The arguments are tested before the first trace line: a refused call writes none.
    const Index n = seam.n();
    // The restoration builds its problem from the assembly, the iteration evaluates through the
    // seam. With two providers they would work on different problems without an error.
    if (&seam.aggregate() != &nlp_assembly) {
        throw std::invalid_argument(
            "SqpSolver::solve: the evaluation seam and the bridge name different providers; "
            "restoration reads the bridge while every evaluation goes through the seam, so the "
            "two must be laid over one aggregate");
    }
    if (x0.size() != n) {
        throw std::invalid_argument(fmt::format(
            "SqpSolver::solve: x0 has size {}, expected {} (= model.n())", x0.size(), n));
    }
    // An error of the caller, and so an exception. A point that is not finite and comes from the
    // iteration is reported as a status.
    if (!x0.allFinite()) {
        throw std::invalid_argument(
            "SqpSolver::solve: x0 contains a NaN or infinite entry; the start point must be "
            "finite in every coordinate");
    }
    if (const Index fixed = variable_fixed_at_infinity(seam.lower(), seam.upper()); fixed >= 0) {
        throw std::invalid_argument(fmt::format(
            "SqpSolver::solve: variable {0} has equal but non-finite bounds (lower={1}, "
            "upper={2}); a fixed variable needs a finite value",
            fixed, seam.lower()(fixed), seam.upper()(fixed)));
    }
    kernel_selected_ = select_active_set_kernel(opts_, experimental_.qp);
    const detail::KernelSolveScope names_the_engine(kernel_alone()); // for the console

    // From here on `x0_used` is the start.
    Vec x0_projected;
    const Index start_point_clamps =
        opts_.project_start_point ? move_start_into_bounds(seam, x0, x0_projected) : 0;
    const Vec &x0_used = start_point_clamps > 0 ? x0_projected : x0;

    // A new one for each solve, so that nothing of an earlier solve is left in it.
    std::unique_ptr<GlobalizationStrategy> strategy = opts_.advanced.make_strategy
                                                          ? opts_.advanced.make_strategy()
                                                          : std::make_unique<FunnelStrategy>();
    if (strategy == nullptr) {
        throw std::invalid_argument(
            "SqpSolver::solve: SqpOptions::make_strategy returned a null strategy; leave it "
            "empty for the default funnel rather than returning nullptr");
    }

    // The sink of this solve: the caller's, the console or both. A restoration phase is given the
    // joined sink and builds no console of its own. The question is whether this object solves a
    // phase, not whether it may restore.
    console_.reset();
    fanout_.reset();
    ipqp_trace_ = user_trace_;
    if (!is_restoration_sub_driver_ && opts_.common.verbosity != Verbosity::kSilent) {
        console_ = std::make_unique<ConsoleTraceSink>(
            ConsoleTraceSink::Format{.verbosity = opts_.common.verbosity});
        if (user_trace_ != nullptr) {
            fanout_ = std::make_unique<FanOutTraceSink>(user_trace_, console_.get());
            ipqp_trace_ = fanout_.get();
        } else {
            ipqp_trace_ = console_.get();
        }
    }
    if (ipqp_engine_ != nullptr) {
        ipqp_engine_->attach_trace(ipqp_trace_);
    }

    // The closing line is not written by a destructor: a sink that throws there would end the
    // program.
    if (ipqp_trace_ != nullptr) {
        if (!is_restoration_sub_driver_) {
            trace_statistics_ = callback_rows_ != nullptr
                                    ? callback_rows_->statistics()
                                    : census_from_seam(seam, solve_absent_bounds_);
        }
        // Set before the call, because a sink that throws out of on_solve_begin has opened its
        // level already.
        if (!is_restoration_sub_driver_) {
            trace_solve_open_ = true;
        }
        ipqp_trace_->on_solve_begin(make_solve_begin_event(opts_, seam, trace_statistics_));
    }
    if (start_point_clamps > 0 && !is_restoration_sub_driver_) {
        emit_message([&] {
            MessageTraceEvent m = make_sqp_message(MessageKind::kStartPointClamped, std::nullopt);
            m.k = start_point_clamps;
            return m;
        });
    }
    finish_record_ = {};
    columns_finished_ = false;
    missing_at_return_ = MissingValues{};
    struct SubDriverAbortGuard {
        TraceSink *sink;
        ~SubDriverAbortGuard() {
            if (sink != nullptr) {
                sink->on_solve_abort();
            }
        }
    } sub_guard{(ipqp_trace_ != nullptr && is_restoration_sub_driver_) ? ipqp_trace_ : nullptr};
    // Symbolic analyses by the platform's library, on every factor, with those of a restoration
    // phase.
    hven::linear::detail::AnalysisTally analysis_tally;
    hven::linear::detail::SolveTally solve_tally; // solves by the backend, by the part that asked
    // Analyses that a kept session has saved. They are not among those counted above.
    const detail::AnalysisReuseTally reuse_tally;
    SqpResult out = solve_impl_body(seam, nlp_assembly, x0_used, warm, budget, std::move(strategy));
    out.counters.diagnostics.backend_symbolic_analyses = analysis_tally.analyses();
    out.counters.diagnostics.backend_symbolic_repeats = analysis_tally.repeats();
    {
        using hven::linear::detail::SolveContext;
        const auto &t = solve_tally;
        auto &c = out.counters;
        c.diagnostics.backend_solves_ordinary = t.solves(SolveContext::kOrdinary);
        c.diagnostics.backend_solves_detector = t.solves(SolveContext::kDetector);
        c.diagnostics.backend_solves_polish = t.solves(SolveContext::kPolish);
        c.diagnostics.backend_solves_border_refine = t.solves(SolveContext::kBorderRefine);
        c.diagnostics.backend_solve_rhs_ordinary = t.rhs_columns(SolveContext::kOrdinary);
        c.diagnostics.backend_solve_rhs_detector = t.rhs_columns(SolveContext::kDetector);
        c.diagnostics.backend_solve_rhs_polish = t.rhs_columns(SolveContext::kPolish);
        c.diagnostics.backend_solve_rhs_border_refine = t.rhs_columns(SolveContext::kBorderRefine);
        c.diagnostics.backend_solve_refine_ordinary = t.refinement_steps(SolveContext::kOrdinary);
        c.diagnostics.backend_solve_refine_detector = t.refinement_steps(SolveContext::kDetector);
        c.diagnostics.backend_solve_refine_polish = t.refinement_steps(SolveContext::kPolish);
        c.diagnostics.backend_solve_refine_border_refine =
            t.refinement_steps(SolveContext::kBorderRefine);
    }
    out.counters.diagnostics.symbolic_analysis_reuses = reuse_tally.reuses();
    // Here as well as in record_solve, because the trace line of a phase is written in this
    // function.
    out.counters.polish_ignored = payload_polish_ignored_;
    // Counted in this function, so it is set here for every end.
    out.counters.diagnostics.start_point_clamps = start_point_clamps;
    // What solve_column_scaled has done for this solve: the evaluations for its factors, and the
    // report on them. finish_columns turns a scaled answer into the caller's units.
    out.counters.diagnostics.evals_values += column_probe_evals_;
    if (column_report_set_) {
        out.scaling.column_spread = column_report_spread_;
        if (column_units_ != nullptr) {
            out.scaling.columns_active = true;
            out.scaling.column_min = column_report_min_;
            out.scaling.column_max = column_report_max_;
        }
    }
    finish_columns(out);
    if (!is_restoration_sub_driver_) {
        prove_returned_infeasibility(column_caller_seam_ != nullptr ? *column_caller_seam_ : seam,
                                     out);
    }
    if (ipqp_trace_ != nullptr) {
        // The trace line of a phase. The handle writes that of a public solve (emit_solve_end).
        if (is_restoration_sub_driver_) {
            ipqp_trace_->on_solve_end(make_sqp_solve_end_event(out, false));
            sub_guard.sink = nullptr; // the level is closed
        }
    }
    return out;
}

SqpResult SqpSolverImpl::solve_impl_body(AssemblyEvalSeam &seam, NlpModelAssembly &nlp_assembly,
                                         const Vec &x0, const detail::SqpWarmState &warm,
                                         SolveBudget budget,
                                         std::unique_ptr<GlobalizationStrategy> strategy_in) {
    // solve_impl has tested the arguments.

    SolveState st(opts_.advanced.ipqp);
    // For dual_sign_units(), as long as this solve runs.
    dual_sign_seam_ = &seam;
    seam.read_row_values_of(callback_rows_);
    dual_sign_ev_ = &st.iterate.ev;
    const OnExit dual_sign_sources_reset{[this] {
        dual_sign_seam_ = nullptr;
        dual_sign_ev_ = nullptr;
    }};
    st.record.best_armed =
        opts_.common.return_best != ReturnBest::kNever ||
        (!is_restoration_sub_driver_ &&
         (callback_->shows(/*in_restoration=*/false) || budget.stop.stop_possible()));

    // An exception that leaves this function, such as one out of a callback: the recorder keeps
    // what the solve has reached while `st` and the seam still exist, and the public handle makes a
    // result of it.
    struct InterruptedSolveRecorder {
        SqpSolverImpl &self;
        SolveState &state;
        const AssemblyEvalSeam &seam;
        int exceptions_at_entry = std::uncaught_exceptions();
        ~InterruptedSolveRecorder() {
            if (std::uncaught_exceptions() > exceptions_at_entry) {
                self.record_interrupted_solve(state, seam);
            }
        }
    } interrupted_solve_recorder{*this, st, seam};

    st.limits.eff_max_iter =
        budget.max_iterations ? std::min<Index>(*budget.max_iterations, opts_.common.max_iterations)
                              : opts_.common.max_iterations;
    st.limits.stop_token = budget.stop;
    arm_qp_stop(detail::stop_flag(budget.stop));
    struct QpStopGuard {
        SqpSolverImpl *self;
        ~QpStopGuard() { self->arm_qp_stop(nullptr); }
    } const qp_stop_guard{this};
    st.limits.limit_clock_start = std::chrono::steady_clock::now();
    if (opts_.common.time_limit_seconds && kernel_alone())
        st.limits.kernel_deadline =
            deadline_from(st.limits.limit_clock_start, *opts_.common.time_limit_seconds);
    prepare_solve(st, seam, x0, warm, std::move(strategy_in));
    eq_prox_lift_failures_ = 0;

    for (Index iter = 0;; ++iter) {
        if (iter > 0 && st.record.rows_pushed != st.record.rows_at_major_entry + 1) {
            throw std::logic_error(fmt::format(
                "SqpSolver::solve: major {} pushed {} history rows, expected exactly 1 -- every "
                "path through a major records its iterate exactly once, and the branch that "
                "returned or continued here did not",
                iter - 1, st.record.rows_pushed - st.record.rows_at_major_entry));
        }
        st.record.rows_at_major_entry = st.record.rows_pushed;

        MajorState mj;

        MajorOutcome outcome = run_major(st, mj, seam, nlp_assembly, warm, budget, iter);
        // x had passed the first-order test before this iteration asked for a step, and none came
        // of it: x is the answer, whatever ended the iteration.
        if (mj.passed_before_asking && outcome != MajorOutcome::kContinue &&
            outcome != MajorOutcome::kCommitAccepted) {
            mj.converged = true;
            outcome = MajorOutcome::kFinishCurrent;
        }
        // Once in each iteration, before an end reads the counters.
        if (st.subproblem.quasi_newton.bridge) {
            fold_qn_tally(*st.subproblem.quasi_newton.bridge, st.record.out.counters);
        }
        // A lift for the proximal centre has failed its test. Treated like a failed lift of a
        // step's multipliers (commit_step).
        if (eq_prox_lift_failures_ > 0) {
            st.record.out.equality_basis.lift_refusals += eq_prox_lift_failures_;
            st.record.out.equality_basis.lift_refusal_sites.prox_centre += eq_prox_lift_failures_;
            eq_prox_lift_failures_ = 0;
            if (st.subproblem.eqb.on) {
                st.subproblem.eqb.refuse_pending = true;
            }
        }
        if (auto end = end_at_kept_point(st, mj, seam, iter, outcome)) {
            return std::move(*end);
        }
        // No `default`: the compiler then names an outcome without a case.
        switch (outcome) {
        case MajorOutcome::kContinue:
            continue;
        case MajorOutcome::kCommitAccepted: {
            if (auto end = end_after_commit_stop(st, mj, seam, budget, iter)) {
                return std::move(*end);
            }
            commit_step(st, mj, seam);
            continue;
        }
        case MajorOutcome::kFinishManual:
            return end_at_nonfinite_point(st, mj, seam, iter);
        case MajorOutcome::kFinishCurrent: {
            SqpResult ended = end_at_current_point(st, mj, seam, iter);
            // An end no lower than the kept one is returned only if it stays optimal. The last
            // measurement can take that away, so it is made here; if it does, the kept end is the
            // answer.
            if (mj.converged && st.end_check.kept && !st.end_check.since.lower_point) {
                finish_columns(ended);
                if (ended.status == SolveStatus::kOptimal) {
                    return ended;
                }
                columns_finished_ = false;
                st.record.out = std::move(ended);
                kernel_counts_.end.f_left_behind.reset();
                return finish_kept(st, mj, seam, iter);
            }
            return ended;
        }
        case MajorOutcome::kFinishBudgetBest:
            return end_at_best_point(st, mj, seam, iter);
        case MajorOutcome::kFinishQpFailure: {
            return end_on_qp_failure(st, mj, seam, iter);
        }
        case MajorOutcome::kFinishRestorationSeed:
        case MajorOutcome::kFinishRestorationQp: {
            return end_after_restoration(st, mj, seam, iter, outcome);
        }
        }
    }
}

} // namespace hven::detail

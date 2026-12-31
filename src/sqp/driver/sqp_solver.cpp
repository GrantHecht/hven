// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// sqp_solver.cpp — SqpSolver's major loop, and everything the loop
// orchestrates.
//
// This TU holds the DEFINITIONS of every SqpSolver member function except the
// two constructors, AND of the free functions sqp/sqp_solver.h declares
// alongside the class -- the evaluation, measurement, subproblem-construction
// and counter-folding helpers. The class, its data members, all of that
// documentation and the constructors stay in the header. The members the
// trust-region UPDATE logic consumes -- map_status, shrink_hits_floor,
// shrunk_radius, restoration_restart_radius, ssn_engine() -- are defined here
// too, so the inliner sees across those sites exactly the input it saw when
// solve_impl lived in the header; the free functions are here for the same
// reason, since solve_impl and its neighbours in this TU are the only
// in-library callers any of them have. FP
// arithmetic crosses this TU boundary under ONE uniform flag regime on both
// sides; every asserted counter must be bit-identical across the boundary, so
// a counter delta here is a FAILED CARVE, to be reverted or redrawn, never a
// re-derivation.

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

// THE ONE TRANSLATION UNIT THAT COMPLETES THE SINK TYPES.
// `sqp_solver.h` forward-declares `ConsoleTraceSink` and
// `FanOutTraceSink` and holds them through `unique_ptr`s; this file builds
// them, resets them and defines `~SqpSolver`, so it is the file that needs them
// complete.
#include <hven/detail/kkt/kkt_factor.h>
#include <hven/detail/model/problem_access.h>
#include <hven/detail/solver/callback_rows.h>
#include <hven/detail/solver/kernel_solve_scope.h>
#include <hven/detail/solver/result_message.h>
#include <hven/detail/solver/return_best.h>
#include <hven/detail/sqp/asked_subproblems.h>
#include <hven/detail/sqp/inner_boundary.h>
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

SqpResult SqpSolverImpl::solve(const NlpModel &model) {
    // The shared clock on THIS overload too (the boundary is
    // stated per public entry). It has no argument refusal of its own, so the
    // clock starts first and the start_point() read it delegates through is
    // inside it.
    const auto entry = std::chrono::steady_clock::now();
    SqpResult out = solve(model, model.start_point());
    out.wall_seconds =
        std::chrono::duration<double>(std::chrono::steady_clock::now() - entry).count();
    return out;
}

void SqpSolverImpl::attach_ledger(Ledger *ledger, std::string label_prefix) {
    ledger_ = ledger;
    label_prefix_ = std::move(label_prefix);
    solve_counter_ = 0;
    engine_->attach_ledger(ledger, label_prefix_ + "_qp");
}

void SqpSolverImpl::set_options(SqpOptions o) {
    if (solve_in_flight_ || public_solve_in_flight_) {
        throw std::logic_error(
            "SqpSolver::set_options: a solve is in flight on this driver; options may only be "
            "replaced between calls");
    }
    // (1) VALIDATE FIRST. A throw here has touched nothing.
    validate(o);

    // (2) BUILD THE REPLACEMENT INTO A TEMPORARY. A throw here -- QpEngine's
    // constructor allocates a BorderState -- leaves the live engine and the live
    // options exactly as they were. The experimental configuration is resolved here.
    SqpExperimental fresh_experimental = resolve_sqp_experimental(o.experimental);
    auto fresh = std::make_unique<QpEngine>(engine_qp_options(o), o.common.threads,
                                            o.linear.dense_policy, fresh_experimental.qp);
    fresh->set_dump(qp_dump_config(o, dump_solver_id_));
    if (ledger_ != nullptr) {
        fresh->attach_ledger(ledger_, label_prefix_ + "_qp");
        // The record labels are a per-DRIVER sequence. Carrying the counter is
        // what keeps them counting across the rebuild instead of restarting at
        // `<prefix>_qp_0` beside the one already in the ledger.
        fresh->adopt_solve_counter(engine_->solve_counter());
    }

    // (3) COMMIT. Nothing below can throw.
    engine_ = std::move(fresh);
    experimental_ = fresh_experimental; // a plain struct of scalars: cannot throw
    // All FOUR lazy engines below hold their own COPY of the QpOptions taken at
    // first use, so dropping them is both necessary (a stale copy would outlive
    // the replacement) and sufficient (there is no other cached option state on
    // them). The four are the two tier engines, the elastic ladder's own tier
    // instance and the cap retry's walk engine. `ipqp_trace_` stays on the driver and
    // re-applies at the next first-use construction.
    ssn_engine_.reset();
    ipqp_engine_.reset();
    elastic_ipqp_engine_.reset();
    // AND THE CAP-RETRY'S OWN WALK ENGINE, on exactly the same
    // terms: it holds a COPY of the QpOptions taken at first use, with one
    // field -- max_iter -- deliberately different, so a stale copy would
    // outlive the replacement and would retry at the OLD tolerances. The cap it
    // was built at is reset with it so the next first use re-derives one.
    cap_retry_engine_.reset();
    cap_retry_engine_cap_ = 0;
    algebra_retry_engine_.reset();
    kernel_engine_.reset();
    kernel_rung_engine_.reset();
    // NOEXCEPT BY CONSTRUCTION, which is why it is safe here AFTER the engine
    // swap rather than fused with it: SqpOptions is an
    // aggregate of scalars, enums, QpOptions and std::function/std::vector
    // members, every one of whose move assignments is itself noexcept, so this
    // cannot throw and leave the new engine standing beside the old options.
    // That is not a hope -- tests/solver/test_options.cpp static_asserts
    // std::is_nothrow_move_assignable_v<SqpOptions>, so a future field whose
    // move assignment CAN throw is a compile error there rather than a silent
    // hole here; when that day comes, move this assignment above the swap and
    // commit both together.
    opts_ = std::move(o);
}

void SqpSolverImpl::use_active_set_kernel(bool on) {
    SqpOptions o = opts_;
    o.experimental.set("sqp.active_set_kernel", on ? "true" : "false");
    set_options(std::move(o));
}

// THE TWO CONSTRUCTORS AND THE DESTRUCTOR, ALL THREE OUT OF LINE.
// Each of them instantiates the two console `unique_ptr` members'
// deleters -- a constructor for its own unwind path, the destructor for the
// obvious reason -- and this is the translation unit where those types are
// complete.
// VALIDATION BEFORE CONSTRUCTION.
// Both constructors below take their options THROUGH this function, in the
// `opts_` mem-initializer, and `opts_` is declared before `engine_` -- so the
// whole SqpOptions value is accepted before the first engine exists. Before
// this round the call sat in the constructor BODY, which ran after
// `make_unique<QpEngine>(opts.qp, opts.common.threads)`; since that applies
// that count to a `SymmetricFactor`, a negative `common.threads` was refused by
// the FACTOR's validator ("SymmetricFactor: num_threads must be >= 0 ...")
// rather than by `validate` ("SqpSolver: common.threads (-1) must
// be >= 0 ..."). Same refusal, wrong message, and A10 asks for this one.
const SqpOptions &SqpSolverImpl::validated(const SqpOptions &opts) {
    validate(opts);
    return opts;
}

SqpSolverImpl::SqpSolverImpl(const SqpOptions &opts)
    : opts_(validated(opts)), experimental_(resolve_sqp_experimental(opts_.experimental)),
      engine_(std::make_unique<QpEngine>(engine_qp_options(opts), opts.common.threads,
                                         opts.linear.dense_policy, experimental_.qp)) {
    engine_->set_dump(qp_dump_config(opts_, dump_solver_id_));
}

SqpSolverImpl::SqpSolverImpl(const SqpOptions &opts, RestorationSubDriverTag)
    : opts_(validated(opts)), experimental_(resolve_sqp_experimental(opts_.experimental)),
      engine_(std::make_unique<QpEngine>(engine_qp_options(opts), opts.common.threads,
                                         opts.linear.dense_policy, experimental_.qp)),
      allow_restoration_(false), is_restoration_sub_driver_(true) {
    engine_->set_dump(qp_dump_config(opts_, dump_solver_id_));
}

// OUT OF LINE FOR THE FORWARD-DECLARED SINKS. Defaulted, and
// deliberately here rather than in the header: the two `unique_ptr` members'
// deleters are instantiated at this point, where both types are complete, so no
// consumer of `sqp/sqp_solver.h` has to see `trace/console_trace_sink.h`
// (or the `fmt/color.h` it pulls) to destroy a driver.
SqpSolverImpl::~SqpSolverImpl() = default;

// A second solve on this driver would run through the running one's QP engines,
// counters, clock and callback state.
PublicSolveScope SqpSolverImpl::enter_public_solve() {
    refuse_public_solve_in_flight();
    return PublicSolveScope(public_solve_in_flight_);
}

void SqpSolverImpl::clear_call_records() {
    last_stop_reason_ = StopReason::kNone;
    stop_detail_.clear();
    unmeasured_reason_.clear();
    inner_failures_ = {};
    interrupted_ready_ = false;
    interrupted_result_ = SqpResult{};
    finish_absolute_at_cut_ = true;
    proved_distance_.clear();
    kernel_counts_ = {};
    elastic_kernel_counts_ = {};
    correction_kernel_counts_ = {};
    restoration_kernel_counts_.clear();
    elastic_stop_counts_ = {};
}

void SqpSolverImpl::refuse_public_solve_in_flight() const {
    if (public_solve_in_flight_) {
        throw std::logic_error("SqpSolver::solve: a solve is in flight on this driver; another may "
                               "only be started between calls");
    }
}

// The two model-taking overloads are wrappers. Each validates the model's box,
// borrows it into a bridge that lives exactly as long as the call, and delegates
// to its bridge-taking twin: the same argument checks fire in the same order
// with the same messages, and the solve they run is the same solve.
//
// The bridge is built per call, deliberately. Laying it walks the model's three
// derivative patterns once (model/nlp_model_assembly.h) -- real work, outside
// the timed region below because it is setup, and paid per solve rather than
// per major. A caller who solves the same model repeatedly and does not want
// to pay it can hold its own NlpModelAssembly and call the bridge-taking
// overload directly, which is the whole reason that overload is public.
SqpResult SqpSolverImpl::solve(const NlpModel &model, const Vec &x0) {
    return solve(model, x0, SolveBudget{});
}

SqpResult SqpSolverImpl::solve(const NlpModel &model, const Vec &x0, SolveBudget budget) {
    require_declared_box(model);
    // THE SHARED CLOCK, at THIS public entry and immediately after the
    // argument check above. The bridge lay below is real
    // work -- it walks the model's three derivative patterns -- and it is work
    // this call takes on, so it belongs inside the boundary the shared
    // `wall_seconds` states. The bridge-taking overload sets the field too;
    // this assignment overwrites it with the wider, truer measurement, which
    // is the whole reason the boundary is stated per overload.
    const auto entry = std::chrono::steady_clock::now();
    NlpModelAssembly bridge{borrow_model(model), opts_.common.infinite_bound};
    // THE OUTER STAMP IS CARRIED DOWN: the
    // delegate used to take a stamp of its OWN, below the bridge lay, and
    // IterationEvent::elapsed_seconds then omitted the lay while
    // SqpResult::wall_seconds included it -- two boundaries for one call.
    SqpResult out = solve_from_entry(bridge, x0, budget, entry);
    out.wall_seconds =
        std::chrono::duration<double>(std::chrono::steady_clock::now() - entry).count();
    return out;
}

SqpResult SqpSolverImpl::solve(const NlpModel &model, const Vec &x0,
                               const detail::SqpWarmState &warm, SolveBudget budget) {
    require_declared_box(model);
    // The shared clock, on the same boundary as the cold model overload above
    // and for the same reason: the bridge lay is this call's work.
    const auto entry = std::chrono::steady_clock::now();
    NlpModelAssembly bridge{borrow_model(model), opts_.common.infinite_bound};
    // The outer stamp, carried down; see the cold model overload above.
    SqpResult out = solve_from_entry(bridge, x0, warm, budget, entry);
    out.wall_seconds =
        std::chrono::duration<double>(std::chrono::steady_clock::now() - entry).count();
    return out;
}

SqpResult SqpSolverImpl::solve(NlpModelAssembly &bridge, const Vec &x0) {
    return solve(bridge, x0, SolveBudget{});
}

SqpResult SqpSolverImpl::solve(NlpModelAssembly &bridge, const Vec &x0, SolveBudget budget) {
    return solve_from_entry(bridge, x0, budget, std::nullopt);
}

void SqpSolverImpl::adopt_bridge_threshold(const NlpModelAssembly &bridge) {
    if (bridge.infinite_bound() != opts_.common.infinite_bound) {
        throw std::invalid_argument(fmt::format(
            "SqpSolver::solve: the bridge was laid under infinite_bound = {}, and this solve's "
            "common.infinite_bound is {}. A bridge reads its box once, under its own threshold; "
            "lay it under {} (NlpModelAssembly(model, {})) or solve it under {}",
            bridge.infinite_bound(), opts_.common.infinite_bound, opts_.common.infinite_bound,
            opts_.common.infinite_bound, bridge.infinite_bound()));
    }
    solve_absent_bounds_ = bridge.absent_bounds() + bridge.model().absent_bounds();
}

template <class MakeWarm>
SqpResult
SqpSolverImpl::solve_at_entry(NlpModelAssembly &bridge, const Vec &x0, SolveBudget budget,
                              std::optional<std::chrono::steady_clock::time_point> outer_entry,
                              const MakeWarm &make_warm) {
    // THE SHARED CLOCK'S START: after the entry's own argument refusals, and before the seam lay,
    // so that everything this call takes on is inside -- the seam lay, the warm ingest, solve_impl,
    // the ledger record and the export snapshot. It is a DIFFERENT boundary from `t0` below, which
    // is this engine's older measurement and survives as timing.engine_seconds.
    //
    // OR THE OUTER ENTRY'S OWN STAMP, when a model-taking overload delegated here: that call's
    // boundary opened before its bridge lay, and one public call has one boundary.
    const auto entry = outer_entry.value_or(std::chrono::steady_clock::now());
    // THE SAME INSTANT, for IterationEvent::elapsed_seconds: one stamp serves the shared wall
    // clock and the per-iteration clock alike.
    entry_time_ = entry;
    event_count_ = 0;
    // A DEFERRAL LEFT STANDING BY A CALLBACK THAT THREW is applied here, before anything reads the
    // callable -- and so is one parked by a SINK method during the previous solve.
    apply_pending_iteration_callback(/*at_solve_entry=*/true);
    // The seam is laid ONCE per solve, for the same reason the bridge is: it is setup, not
    // iteration. The seam binds the claim-stream interface the bridge derives from; the bridge
    // itself stays in the caller's frame and rides into solve_impl for the restoration phase's one
    // Level 1 read.
    adopt_bridge_threshold(bridge);
    AssemblyEvalSeam seam{bridge};
    const detail::SqpWarmState &warm = make_warm(seam);
    // Timed around solve_impl ALONE -- never around model construction, x0/warm setup above, or
    // record_solve's own ledger bookkeeping below -- per ledger.h's SqpSolveRecord::wall_seconds
    // note (informational, never asserted).
    const auto t0 = std::chrono::steady_clock::now();
    SqpResult out = solve_column_scaled(seam, bridge, x0, warm, budget);
    const auto t1 = std::chrono::steady_clock::now();
    SqpResult done = record_solve(std::move(out), std::chrono::duration<double>(t1 - t0).count());
    // THE EXPORT'S ONE CAPTURE, last: "completed" is a public solve() that returned, and everything
    // that could still throw has run.
    capture_completed_warm_start(done, seam, bridge);
    done.wall_seconds =
        std::chrono::duration<double>(std::chrono::steady_clock::now() - entry).count();
    return done;
}

SqpResult
SqpSolverImpl::solve_from_entry(NlpModelAssembly &bridge, const Vec &x0, SolveBudget budget,
                                std::optional<std::chrono::steady_clock::time_point> outer_entry) {
    // A COLD SOLVE: this entry has no warm-start source to consult. The tier seed is still cleared,
    // for the reason the native overload below states.
    return solve_at_entry(bridge, x0, budget, outer_entry, [&](const AssemblyEvalSeam &) {
        ipqp_staged_seed_.reset();
        payload_polish_ignored_ = 0;
        return detail::SqpWarmState{};
    });
}

SqpResult SqpSolverImpl::solve(NlpModelAssembly &bridge, const Vec &x0,
                               const detail::SqpWarmState &warm, SolveBudget budget) {
    return solve_from_entry(bridge, x0, warm, budget, std::nullopt);
}

SqpResult
SqpSolverImpl::solve_from_entry(NlpModelAssembly &bridge, const Vec &x0,
                                const detail::SqpWarmState &warm, SolveBudget budget,
                                std::optional<std::chrono::steady_clock::time_point> outer_entry) {
    // THE NATIVE ROUTE BUILDS NO TIER SEED, so it must still CLEAR one: a previous solve that armed
    // one and never entered the tier would otherwise seed this solve's first subproblem. Same
    // reason the payload route's own consume clears it first.
    ipqp_staged_seed_.reset();
    payload_polish_ignored_ = 0;
    return solve_at_entry(
        bridge, x0, budget, outer_entry,
        [&](const AssemblyEvalSeam &) -> const detail::SqpWarmState & { return warm; });
}

// --- THE PAYLOAD OVERLOADS: the shared protocol ---------------
//
// The hand-over checks run HERE, in the caller's frame, for the reason the
// staging call ran them: they are the refusals a caller can act on without
// knowing which problem the value will meet, and a caller standing at this
// entry is the last frame that still holds the value it built. Everything that
// needs a PROBLEM -- the block lengths and the declaration stamp -- waits for
// consume_payload, below the seam lay.

SqpResult SqpSolverImpl::solve(const NlpModel &model, const Vec &x0, const WarmStart &warm,
                               SolveBudget budget) {
    // THE MODEL'S OWN DEFECT FIRST, before the payload is looked at and before
    // the bridge lay: a model that cannot describe a problem is not worth a
    // derivative-pattern walk, and its diagnostic is the more actionable one.
    require_declared_box(model);
    // The shared clock, on the same boundary as every other model-taking
    // overload: the bridge lay is this call's work.
    const auto entry = std::chrono::steady_clock::now();
    NlpModelAssembly bridge{borrow_model(model), opts_.common.infinite_bound};
    // The outer stamp, carried down; see the cold model overload above.
    SqpResult out = solve_from_entry(bridge, x0, warm, budget, entry);
    out.wall_seconds =
        std::chrono::duration<double>(std::chrono::steady_clock::now() - entry).count();
    return out;
}

SqpResult SqpSolverImpl::solve(NlpModelAssembly &bridge, const Vec &x0, const WarmStart &warm,
                               SolveBudget budget) {
    return solve_from_entry(bridge, x0, warm, budget, std::nullopt);
}

SqpResult
SqpSolverImpl::solve_from_entry(NlpModelAssembly &bridge, const Vec &x0, const WarmStart &warm,
                                SolveBudget budget,
                                std::optional<std::chrono::steady_clock::time_point> outer_entry) {
    // THE HAND-OVER CHECKS, in the order the staging call ran them and with
    // the same messages, less the entry name: the core's own consistency (with
    // the multipliers-only seed named), finiteness on every core block, and the
    // known extension decoded and checked against the core beside it. They run
    // HERE rather than in the public wrapper so that a model-taking caller
    // meets them in the order it always did -- after its own box refusal and
    // after the bridge lay.
    require_consistent_core(warm);
    require_finite_core(warm);
    validate_staged_polish(warm);

    // THE PAYLOAD'S ONE INGEST, after the lay so the dimensions and the key are this solve's. It
    // also owns the tier-seed reset and the polish-ignored count for this call.
    return solve_at_entry(bridge, x0, budget, outer_entry, [&](const AssemblyEvalSeam &seam) {
        return consume_payload(seam, bridge, x0, warm);
    });
}

SqpResult SqpSolverImpl::record_solve(SqpResult out, double wall_seconds) {
    // THE WALL TIME, REPORTED. Written here rather than at each of
    // solve_impl's exits for the same reason the proximal carry below is:
    // this function is the ONE point every public solve() overload funnels
    // through, and it is also the only frame that HOLDS the measurement --
    // the clock brackets solve_impl from outside, so no exit inside it can
    // see its own duration.
    out.timing.engine_seconds = wall_seconds;
    // THE SHARED ITERATION COUNT: the TOP-LEVEL major count.
    // Nested restoration majors are NOT added -- they are in `counters`, and
    // this field answers "how many majors did the solve I asked for take".
    // Written here rather than in finish() for the reason the wall time above
    // is: this is the ONE point every public overload funnels through, and it
    // is the only one the non-finite-start exit reaches too, which bypasses
    // finish() entirely.
    out.iterations = out.counters.major_iters;
    // THE POLISH-IGNORED COUNT, REPORTED. Written here for the
    // reason the two above are: consume_payload runs one frame ABOVE
    // solve_impl, so no exit inside the solve can see the number, and this is
    // the ONE point every public overload -- including the non-finite-start
    // exit that bypasses finish() -- funnels through.
    //
    // AND ALSO WRITTEN IN solve_impl, BEFORE THE TRACE EMISSION:
    // the `sqp.solve.end` event carries the whole counters object and is
    // emitted one frame BELOW this one, so this assignment alone left the
    // trace reporting 0 where the result and the ledger reported 1. Both
    // assignments read the same member, with nothing between them that can
    // move it, so the trace, the returned result and the ledger record agree
    // by construction. See solve_impl's note.
    out.counters.polish_ignored = payload_polish_ignored_;
    // THE PROXIMAL CARRY, EXPORTED. Stamped here rather than in
    // make_warm_start because make_warm_start is static (it is called from
    // a context with no `SqpSolver&`) while the accumulator is per-driver
    // state, and because this function is the ONE point every public
    // solve() overload funnels through -- solve_impl has a dozen exits and
    // stamping at each would be a dozen chances to miss one.
    //
    // GATED ON A NONZERO SIGMA, which is what makes the whole block free at
    // the shipped default: at `qp_mode == QpMode::kWalk` no SSN subproblem
    // runs, `ssn_prox_sigma_out_` is still 0.0, and the emitted SqpWarmState
    // is byte-for-byte the one this driver has always emitted -- the two
    // centre vectors stay empty and `has_prox_center` stays false. See
    // sqp_warm_state.h's THE COST GATE.
    //
    // THE GATE IS THE SIGMA, NOT THE CENTRE, and those are two different
    // high-water marks (see the members): a solve whose ladder armed only
    // on subproblems that ESCAPED exports a real sigma with BOTH centre
    // vectors empty. That is the honest reading, and sqp_warm_state.h's own
    // field note already admits the shape ("n, or empty").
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
        // Flat copies of a subset of `counters` above, for direct field
        // access -- see ledger.h's SqpSolveRecord note for why these
        // duplicate rather than replace `counters` (which remains the
        // complete, authoritative source every one of these is copied
        // from, here, in the same statement list, so the two can never
        // disagree).
        rec.start_level_used = out.counters.start_level_used;
        rec.full_step_majors = out.counters.diagnostics.full_step_majors;
        rec.watchdog_restores = out.counters.watchdog_restores;
        rec.soc_steps = out.counters.soc_steps;
        rec.soc_applied = out.counters.diagnostics.soc_applied;
        rec.border_refine_steps = out.counters.diagnostics.border_refine_steps;
        rec.eqp_refine_steps = out.counters.diagnostics.eqp_refine_steps;
        // FACTORIZATIONS_SAVED -- see ledger.h for the full definition and
        // why it is derived exactly this way rather than from
        // qp_factorizations directly.
        rec.factorizations_saved = out.counters.start_level_used == StartLevel::kHot ? 1 : 0;
        // The three SSN columns, copied from the same `out.counters` in
        // the same statement list as the seven above -- see ledger.h's
        // SqpSolveRecord for why they duplicate rather than replace
        // `counters.ssn`, which stays the authoritative source and carries
        // all six fields.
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
                                                 const NlpModelAssembly &bridge) {
    // A FAILED CHECK SKIPS THE CAPTURE rather than throwing: a throw here would
    // destroy a solved result the caller was about to receive, after
    // record_solve had already run, to report a defect in a side product.
    const auto skip_capture = [this] {
        completed_warm_ = WarmStart{};
        solve_completed_ = false;
    };

    // MODEL SPACE IS DECLARED SPACE HERE, so the blocks are the solution's own
    // vectors with no mapping in between. What is enforced is only that they are
    // at the widths the currency promises -- every exit of the loop writes all
    // four at those widths, so these are guards, not expectations, and CLAUDE.md
    // section 4 forbids leaning on Eigen's asserts, which Release compiles out.
    //
    // A ROW BLOCK REPORTED EMPTY exports as the declared-width zero vector: a
    // solve that priced no rows has no prices to carry, and the currency's
    // lengths are the declared ones unconditionally. `primal_` gets no such
    // rule -- a zero POINT is a real point, and inventing one would put a value
    // in the payload no solve ever stood at.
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

    // AS OF THIS SOLVE. Read here rather than at export so a re-lay between the
    // two cannot stamp these blocks with a key they were never taken under.
    // THE DECLARATION KEY -- see the consume side above for why it is that one
    // and not the bridge's layout key.
    //
    // UNDER THE SAME SKIP DISCIPLINE, because it is the one statement here that
    // CALLS OUT of this function: declaration_key can refuse (its fixing-row
    // split) and declaration() is a provider entry that may validate. Neither
    // is reachable through NlpModelAssembly today, but a promise with one
    // unguarded call at its head is not one.
    try {
        detail::WarmStartAccess::key(captured) = declaration_key(bridge.declaration());
    } catch (const std::exception &) {
        skip_capture();
        return;
    }

    // NO EXTENSIONS: this engine produces none.
    completed_warm_ = std::move(captured);
    solve_completed_ = true;
    // AND ONTO THE RESULT. The shared base carries the currency as
    // a SNAPSHOT taken here, at solve exit, while the seam and the bridge are
    // still valid -- so a caller reads it off the value it was returned rather
    // than off a driver that has gone on solving. This engine's export is NEVER
    // nullopt: every exit, the non-finite start included, returns a finite
    // point with zero multipliers and a valid stamp.
    out.warm_start = completed_warm_;
}

SqpResult SqpSolverImpl::solve_impl(AssemblyEvalSeam &seam, NlpModelAssembly &bridge, const Vec &x0,
                                    const detail::SqpWarmState &warm, SolveBudget budget) {
    // THE IN-FLIGHT GUARD, AND THE ONE SITE IT IS SET FROM. The four public
    // solve() overloads NEST -- solve(model) -> solve(model, x0) -> solve(bridge,
    // x0) -> here -- so a flag set at each of them would double-set on the
    // outer chain and the inner set would throw against the outer. This
    // function is where every public path arrives exactly once. Cleared on
    // every exit, a throw included; read by set_options().
    //
    // IT IS A BOOL, NOT A DEPTH COUNT, and that rests on two invariants:
    // (1) solve_impl is the SINGLE site the flag is set from, and
    // (2) the restoration phase runs on a DISTINCT nested SqpSolver object
    // (see allow_restoration_), so it never re-enters this object's guard. A
    // bool is exact under both, and the public handle refuses a second solve on
    // the SAME driver (enter_public_solve). Should a path that does not come
    // through the handle ever re-enter solve_impl on it, the inner scope's exit
    // would clear the flag while the outer solve is still running -- at which
    // point this must become a depth counter, not a flag.
    struct SolveInFlightGuard {
        bool &flag_;
        explicit SolveInFlightGuard(bool &f) : flag_(f) { flag_ = true; }
        ~SolveInFlightGuard() { flag_ = false; }
    } solve_guard(solve_in_flight_);
    // THE RECORDS A FINISHED SOLVE READS ARE THIS CALL'S.
    clear_call_records();
    caller_guard_acceptable_ = false;
    validate(budget);

    // THE ARGUMENT REFUSALS RUN FIRST, ahead of the `begin` line, and the
    // ordering is the contract rather than a preference.
    //
    // They are recoverable API refusals, so a refused call must write NOTHING.
    // Emitting first and throwing second left the sink's open-solve count
    // raised, and every later solve on it then reported `"depth":1`.
    //
    // `begin` now means "the arguments were accepted and the solve was
    // entered". The block below is the body's own validation, moved VERBATIM.
    const Index n = seam.n();
    // The seam and the bridge must name ONE provider. Restoration builds its
    // feasibility model from the bridge while every evaluation goes through the
    // seam, so two different providers here would solve one problem and
    // linearize another -- silently, with no crash and no bad status, surfacing
    // only as convergence that makes no sense. One pointer compare per solve.
    if (&seam.aggregate() != &bridge) {
        throw std::invalid_argument(
            "SqpSolver::solve: the evaluation seam and the bridge name different providers; "
            "restoration reads the bridge while every evaluation goes through the seam, so the "
            "two must be laid over one aggregate");
    }
    if (x0.size() != n) {
        throw std::invalid_argument(fmt::format(
            "SqpSolver::solve: x0 has size {}, expected {} (= model.n())", x0.size(), n));
    }
    // A NON-FINITE x0 IS CALLER INPUT, so it is rejected rather than
    // reported as a status -- the same treatment as a NaN trust_region_initial, and
    // for the same reason. Left unchecked it would be certified
    // kOptimal in zero majors: every model quantity at such a point is
    // NaN and the running-maximum residuals swallow NaN whole (see
    // evaluate_kkt's NON-FINITE ITERATES note). A NaN reached by the
    // ITERATION rather than supplied by the caller is a different thing
    // and is reported as kNumericalError below.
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
    // The box is checked at the model boundary, not here. See
    // require_declared_box at the top of this file for why the check sits there:
    // the box this loop reads is `seam.lower()`/`seam.upper()`, materialized from
    // the bridge's declaration and n-sized by construction, so there is nothing
    // left to compare at this point. The model-taking solve() overloads validate
    // the model's own two returns before a bridge is built over them, and a
    // caller who supplies a bridge directly had its box validated when the
    // bridge laid.

    // THE OUT-OF-BOX START POINT, under
    // `SqpOptions::project_start_point` and nowhere else.
    //
    // WHY HERE. It is after the two argument refusals -- so a NaN `x0` is still
    // refused rather than projected, which it could not be anyway -- and above
    // the `begin` line, so the whole solve, its trace and its counters describe
    // ONE point: the one the loop below actually stands on. Below this block
    // `*x0_used` is that point and the caller's own vector is not read again.
    //
    // THE RULE is `min(max(x, l), u)` componentwise, which is the rule
    // `NlpProblemModel::start_point()` already applies to the origin
    // (src/model/nlp_problem_model.cpp) -- the same operation on a different
    // input, not a second notion of "inside the box". It is spelled here rather
    // than called there because that member projects a FIXED value (the origin),
    // takes no point and belongs to one model class, while the box this needs is
    // the seam's materialized `lower()`/`upper()` pair. A fixed variable
    // (l == u) lands exactly on its value by construction; an infinite bound is
    // a no-op, because max(x, -inf) and min(x, +inf) are x.
    //
    // OFF IS BYTE-IDENTICAL BY CONSTRUCTION: at false nothing below runs. At
    // true with every component already inside its box the count is 0 and the
    // ORIGINAL vector is what the body receives -- no copy is substituted -- so
    // an in-box solve cannot differ from the same solve with the toggle off,
    // not even by an allocation.
    Index start_point_clamps = 0;
    Vec x0_projected;
    const Vec *x0_used = &x0;
    if (opts_.project_start_point) {
        const Vec &lo = seam.lower();
        const Vec &up = seam.upper();
        if (lo.size() != n || up.size() != n) {
            throw std::logic_error(fmt::format(
                "SqpSolver::solve: the seam's materialized box is {} / {} rows against n = {}; the "
                "start-point projection reads the box the seam laid, and it is n-sized by "
                "construction",
                lo.size(), up.size(), n));
        }
        // THE COUNT IS A PROPERTY OF THE POINT, spelled as its own definition
        // rather than read off the repair: `SqpCounters::diagnostics.start_point_clamps` is
        // "components STRICTLY OUTSIDE the declared box", so that the IPM's
        // interior push -- which moves in-box coordinates too -- can carry a
        // twin that means the same thing. On THIS engine's clamp the two
        // readings coincide, because min(max(x, l), u) moves exactly the
        // outside components; `x0` is finite here, so neither comparison can be
        // a NaN ordering.
        for (Index i = 0; i < n; ++i) {
            if (x0[i] < lo[i] || x0[i] > up[i]) {
                ++start_point_clamps;
            }
        }
        if (start_point_clamps > 0) {
            x0_projected = x0.cwiseMax(lo).cwiseMin(up);
            x0_used = &x0_projected;
        }
    }

    // ONE strategy per solve() call, so funnel state never leaks between
    // solves and solve() stays repeatable. See SqpOptions::make_strategy.
    std::unique_ptr<GlobalizationStrategy> strategy = opts_.advanced.make_strategy
                                                          ? opts_.advanced.make_strategy()
                                                          : std::make_unique<FunnelStrategy>();
    if (strategy == nullptr) {
        throw std::invalid_argument(
            "SqpSolver::solve: SqpOptions::make_strategy returned a null strategy; leave it "
            "empty for the default funnel rather than returning nullptr");
    }

    // THE EFFECTIVE SINK FOR THIS CALL, composed HERE -- once per
    // call, after the argument refusals so a refused call builds nothing, and
    // above the `begin` line so the console's own table opens with it.
    //
    // WHAT READS `ipqp_trace_` AFTERWARDS: the fifteen emit sites in this file,
    // the LAZY IPQP engine's construction (which is why `set_options` may drop
    // that engine without losing the sink), and the restoration sub-driver.
    // Handing the sub-driver the FAN-OUT rather than the caller's half is what
    // keeps a caller's stream byte-identical with the console on: the sub-solve
    // is where the depth-1 lines come from.
    //
    // THE SUB-DRIVER BUILDS NO CONSOLE OF ITS OWN, so the parent's console sees
    // the nested pair, counts it as depth 1 and renders none of its rows --
    // which is the depth rule `format_iteration_table` is pinned against.
    //
    // KEYED ON THE SUB-DRIVER'S IDENTITY, NOT ON `allow_restoration_`.
    // Those are two different facts and this test
    // wants the second one: "am I the restoration phase's own driver", not "may
    // I restore". On the shipped surface they coincide -- the two-argument
    // constructor is private and the restoration phase is its only caller -- so
    // no caller could reach the wrong branch; keying on the predicate that
    // actually means it is what keeps that true if the surface ever widens, and
    // it says in the code which fact the console depends on.
    console_.reset();
    fanout_.reset();
    ipqp_trace_ = user_trace_;
    if (!is_restoration_sub_driver_ && opts_.common.verbosity != Verbosity::kSilent) {
        // `wide` is an interior-point layout option and is IGNORED by the SQP
        // renderings; the field is passed as it stands rather than invented.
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

    // THE SEQUENCING, EXPLICIT AND NOT RAII: `begin`, the
    // body, then `end` read off the RETURNED object while it is unambiguously
    // alive -- no destructor reads a local the return has begun to move from.
    //
    // An exception from the body skips `end` for free, with no
    // `std::uncaught_exceptions()` bookkeeping.
    //
    // Decisively, the write is no longer inside a destructor: a destructor is
    // implicitly `noexcept`, so under the armed mask, which must PROPAGATE, a
    // failure on this last line called `std::terminate` instead.
    if (ipqp_trace_ != nullptr) {
        if (!is_restoration_sub_driver_) {
            trace_statistics_ = callback_rows_ != nullptr
                                    ? callback_rows_->statistics()
                                    : census_from_seam(seam, solve_absent_bounds_);
        }
        // Opened BEFORE the call (a sink that throws out of `solve.begin` has opened its
        // level). The top-level solve's flag is the handle's to read; the restoration
        // sub-driver's `solve.end` is emitted in this frame, so its level is unwound by the
        // guard below.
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
    finish_exported_feasibility_price_ = false;
    finish_cleared_prices_ = false;
    columns_finished_ = false;
    missing_at_return_ = MissingValues{};
    before_label_.reset();
    withheld_best_.reset();
    returned_rows_.reset();
    struct SubDriverAbortGuard {
        TraceSink *sink;
        ~SubDriverAbortGuard() {
            if (sink != nullptr) {
                sink->on_solve_abort();
            }
        }
    } sub_guard{(ipqp_trace_ != nullptr && is_restoration_sub_driver_) ? ipqp_trace_ : nullptr};
    // THE ANALYSIS TALLY (PF-4): every platform symbolic analysis the body pays,
    // on any factor, the restoration sub-solve's included (its own tally nests
    // inside this one and both see its analyses; nothing is folded up).
    hven::linear::detail::AnalysisTally analysis_tally;
    hven::linear::detail::SolveTally solve_tally; // PF-2b: the backend solves, by issuing component
    // THE REUSE TALLY (PF-5), over the same scope: the analyses retained sessions
    // replaced, which the analysis tally above therefore no longer sees.
    const detail::AnalysisReuseTally reuse_tally;
    SqpResult out = solve_impl_body(seam, bridge, *x0_used, warm, budget, std::move(strategy));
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
    // THE POLISH-IGNORED COUNT, BEFORE THE TRACE READS IT.
    //
    // The count is `consume_payload`'s, taken one frame ABOVE this one, so no
    // exit inside `solve_impl_body` can write it -- and `record_solve`, which
    // is the funnel that reports it, runs one frame ABOVE the emission below.
    // The `sqp.solve.end` event carries the WHOLE counters object, so left to
    // record_solve alone the trace said `polish_ignored: 0` on exactly the
    // solves the returned result and the ledger both said 1: a
    // multipliers-only payload carrying a polish extension. Three consumers of
    // one number disagreeing is the defect; assigning here, before the read,
    // is the fix.
    //
    // record_solve STILL ASSIGNS IT, from the same member and with nothing in
    // between that can move it, so the two agree by construction and the
    // funnel's guarantee -- every public overload, the non-finite-start exit
    // included -- is unweakened.
    out.counters.polish_ignored = payload_polish_ignored_;
    // THE CLAMP COUNT, on this frame and above the emission, for the reason the
    // line above is. The number is this frame's local, so no exit
    // inside `solve_impl_body` can write it, and the `sqp.solve.end` event
    // below carries the WHOLE counters object -- assigning here is what makes
    // the returned result and the stream agree on it. Every exit of the body is
    // covered, the NON-FINITE ITERATE exit included, which is the one exit a
    // projected start point is most likely to have avoided.
    //
    // `record_solve`, one frame above, does not touch this field: unlike
    // `polish_ignored` it has no driver member to read, because the count is
    // made here and consumed here.
    out.counters.diagnostics.start_point_clamps = start_point_clamps;
    // THE COLUMN LAYER, above the emission for the same reason: the
    // rule's Jacobian probe (one `evals_values`, 0 unless the rule ran) and, on a
    // solve it scaled, the caller-unit answer with its re-measurement's
    // `evals_full`. Both are made one frame above; the hand-off carries them here.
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
        // THE SCALING BLOCK rides the closing line, read off the
        // solution the caller is about to receive. It is the console trailer's
        // only source -- `format_iteration_table`'s `Scaling:` line reads
        // `sol.scaling`, and no event carried it before this task.
        if (is_restoration_sub_driver_) {
            ipqp_trace_->on_solve_end(make_sqp_solve_end_event(out, false));
            sub_guard.sink = nullptr; // the level closed normally
        }
    }
    return out;
}

SqpResult SqpSolverImpl::solve_impl_body(AssemblyEvalSeam &seam, NlpModelAssembly &bridge,
                                         const Vec &x0, const detail::SqpWarmState &warm,
                                         SolveBudget budget,
                                         std::unique_ptr<GlobalizationStrategy> strategy_in) {
    // THE ARGUMENTS WERE VALIDATED BY `solve_impl`, the only caller, which
    // refuses before anything is written; `strategy_in` is the one it built.

    // THE SOLVE-SCOPE STATE, owned here and initialised IN PLACE. One instance,
    // for the length of this solve; `SolveState` says what is in it and what is
    // deliberately not.
    SolveState st(opts_.advanced.ipqp);
    // The dual-sign units' sources for this solve (dual_sign_units()), cleared on every exit.
    dual_sign_seam_ = &seam;
    seam.read_row_values_of(callback_rows_);
    dual_sign_ev_ = &st.ev;
    struct DualSignSourcesReset {
        SqpSolverImpl &self;
        ~DualSignSourcesReset() {
            self.dual_sign_seam_ = nullptr;
            self.dual_sign_ev_ = nullptr;
        }
    } dual_sign_sources_reset{*this};
    st.best_armed =
        opts_.common.return_best != ReturnBest::kNever ||
        (!is_restoration_sub_driver_ && (iteration_callback_ || budget.stop.stop_possible()));

    // THE SOLVE AN EXCEPTION INTERRUPTS. An exception that escapes this
    // body -- a user callback's own; an EvaluationError only from the start
    // point -- unwinds through here, and the recorder's destructor sees it in
    // flight while `st` and the seam are still alive: it keeps what the solve
    // reached (record_interrupted_solve) for the public handle to finish. No
    // work on the normal path: two exception counts are compared.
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

    st.eff_max_iter = budget.max_iterations
                          ? std::min<Index>(*budget.max_iterations, opts_.common.max_iterations)
                          : opts_.common.max_iterations;
    st.stop_token = budget.stop;
    arm_qp_stop(detail::stop_flag(budget.stop));
    struct QpStopGuard {
        SqpSolverImpl *self;
        ~QpStopGuard() { self->arm_qp_stop(nullptr); }
    } const qp_stop_guard{this};
    st.limit_clock_start = std::chrono::steady_clock::now();
    if (opts_.common.time_limit_seconds && kernel_alone())
        st.kernel_deadline = deadline_from(st.limit_clock_start, *opts_.common.time_limit_seconds);
    prepare_solve(st, seam, x0, warm, std::move(strategy_in));
    struct BasisViewGuard {
        SqpSolverImpl *self;
        ~BasisViewGuard() { self->eq_basis_view_ = nullptr; }
    };
    eq_basis_view_ = &st.eqb.basis;
    eq_prox_lift_failures_ = 0;
    const BasisViewGuard basis_view_guard{this};
    struct FinishStateGuard {
        SqpSolverImpl *self;
        ~FinishStateGuard() { self->finish_state_ = nullptr; }
    };
    finish_state_ = &st;
    const FinishStateGuard finish_state_guard{this};

    for (Index iter = 0;; ++iter) {
        if (iter > 0 && st.rows_pushed != st.rows_at_major_entry + 1) {
            throw std::logic_error(fmt::format(
                "SqpSolver::solve: major {} pushed {} history rows, expected exactly 1 -- every "
                "path through a major records its iterate exactly once, and the branch that "
                "returned or continued here did not",
                iter - 1, st.rows_pushed - st.rows_at_major_entry));
        }
        st.rows_at_major_entry = st.rows_pushed;

        // THE PER-MAJOR BUNDLE, built HERE -- see `MajorState`'s
        // own note for why the loop top is now the right place and for why
        // constructing it costs no evaluation.
        MajorState mj;

        // THE LAST MAJOR'S OWN EXACTLY-ONCE CHECK. The entry check above
        // never sees the major the solve LEAVES from -- there is no next entry,
        // so every `return` out of this loop must call this one first.
        auto check_major_pushed_once = [&](Index at_major) {
            if (st.rows_pushed != st.rows_at_major_entry + 1 + st.terminal_rows) {
                throw std::logic_error(fmt::format(
                    "SqpSolver::solve: major {} pushed {} history rows before the solve returned, "
                    "expected exactly 1 -- every path through a major records its iterate exactly "
                    "once, and the exit taken here did not",
                    at_major, st.rows_pushed - st.rows_at_major_entry));
            }
        };

        // ONE MAJOR, AND THE CONTROL DECISION IT REACHED. The row is already in
        // `history` and in the stream by the time any tag below is acted on --
        // that is what `run_major` guarantees at each of its ten push sites.
        MajorOutcome outcome = run_major(st, mj, seam, bridge, warm, budget, iter);
        // x HAD PASSED THE TEST before this major asked, and no step came of it: x is the answer,
        // whatever ended the major.
        if (mj.passed_before_asking && outcome != MajorOutcome::kContinue &&
            outcome != MajorOutcome::kCommitAccepted) {
            mj.converged = true;
            outcome = MajorOutcome::kFinishCurrent;
        }
        // THE LIFTED SOLVES' TALLY, folded once per major, before any exit reads the counters.
        if (st.qn_bridge) {
            fold_qn_tally(*st.qn_bridge, st.out.counters);
        }
        // A PROX-CENTRE LIFT WHOSE INFLATED A-POSTERIORI ESTIMATE FAILED ITS CHECK during
        // this major's subproblem is counted here and takes the same pending-refusal
        // transition as a failed commit lift: the next subproblem build carries every row.
        if (eq_prox_lift_failures_ > 0) {
            st.out.equality_basis.lift_refusals += eq_prox_lift_failures_;
            st.out.equality_basis.lift_refusal_sites.prox_centre += eq_prox_lift_failures_;
            eq_prox_lift_failures_ = 0;
            if (st.eqb.on) {
                st.eqb.refuse_pending = true;
            }
        }
        // A CALLBACK'S kStopReturnBest: the exit returns the best
        // iterate the tracker holds, by the budgeted exit's own arguments. Without a
        // recorded best (the tracker is empty) the stop is kStop's. A token stop
        // never takes it.
        const bool stop_returns_best =
            st.interrupted && st.stop_return_best && !mj.token_exit && st.mb.snap_valid;
        const auto finish_best = [&](SolveStatus status, bool may_seed = true) {
            // Those were the current iterate's, not the best one's.
            missing_at_return_ = MissingValues{};
            const bool best_is_current =
                may_seed && mj.caller_violation() == st.mb.h && mj.row.f == st.mb.f;
            st.out.returned_best_iterate = true;
            st.out.returned_pre_restoration_point = false;
            return finish(seam, std::move(st.out), status, st.mb.x, st.mb.lambda_e, st.mb.lambda_i,
                          st.mb.kkt, st.mb.f,
                          make_warm_start(seam,
                                          (best_is_current && st.have_seed) ? &st.seed : nullptr,
                                          st.qp, st.qp_built, &st.ev, &st.x, st.delta,
                                          st.last_dual_mu, opts_.qp.primal_regularization,
                                          st.strategy.get(), engine_->hot_state()),
                          // THE BEST POINT'S OWN STASH, taken when it was captured.
                          st.mb.diag);
        };
        // THE EXITS THAT CLEAR THE ROW MULTIPLIERS clear the bound prices with them, in the
        // warm start too: z is grad L's at the discarded ones.
        const auto clear_prices = [&](SqpResult &finished) {
            finished.z.setZero();
            detail::SqpWarmAccess::mutable_state(finished.sqp_warm_start).z.setZero();
            finish_cleared_prices_ = true;
        };
        const auto finish_restoration = [&](SqpResult finished) {
            if (st.resto.duals_cleared) {
                clear_prices(finished);
            }
            return finished;
        };
        // THE NON-LIMIT NON-OPTIMAL EXITS (kOnAnyNonOptimal): the shared rule
        // decides, by the status the exit would report. kInfeasible and kInterrupted never
        // substitute; no recorded best falls back to the ordinary exit.
        //
        // THE CURVATURE-SWITCH RUN'S SWITCH EXIT HANDS BACK NO BEST POINT: a run
        // told to switch that took the switch ends at its switch point -- the iterate
        // the parent restarts the phase from on the regularized model. The best-h
        // hand-back is for the run whose result the resume gates read. Handed back from
        // the switch run, the best captured point (YORKNET 055-057: h 23136, the switch point
        // being a later, phase-infeasible iterate) started a restart that cost ~690 factorizations
        // a major, hit the stall window and ended the solve at major 1. A switch run that ends
        // otherwise (a limit, a stall) is the phase's only run and keeps the hand-back.
        const auto best_applies = [&](SolveStatus status) {
            if (stop_phase_on_qp_failure_ &&
                st.out.counters.diagnostics.restoration_curvature_switches > 0) {
                return false;
            }
            return st.mb.snap_valid &&
                   detail::return_best_applies(opts_.common.return_best, status);
        };
        // The point at hand, whose evaluation, prices and measurement are still `st.ev`,
        // `st.lambda_*` and `mj.kkt`.
        const auto finish_here = [&](SolveStatus status) {
            return finish(
                seam, std::move(st.out), status, st.x, st.lambda_e, st.lambda_i, mj.kkt, mj.row.f,
                make_warm_start(seam, st.have_seed ? &st.seed : nullptr, st.qp, st.qp_built, &st.ev,
                                &st.x, st.delta, st.last_dual_mu, opts_.qp.primal_regularization,
                                st.strategy.get(), engine_->hot_state()),
                stash_declared_diagnostics(st.ev, mj.kkt, st.x, st.lambda_i, seam.lower(),
                                           seam.upper(), true, opts_.common.feasibility_tol));
        };
        // THE KEPT END, where the solve went on from an optimal end (ask_at_end) and has not
        // reached a lower point, or has converged to an end that is no better.
        const auto finish_kept = [&] {
            kernel_counts_.end.word = detail::EndWord::kWayDownLeft;
            kernel_counts_.way_down_refused = false; // the check has said it
            kernel_counts_.end.kept_end_returned = st.x != st.end.kept->x;
            put_back_end(st, mj, std::move(*st.end.kept));
            engine_->invalidate_hot_state(); // of a later subproblem
            missing_at_return_ = MissingValues{};
            unmeasured_reason_.clear();
            st.out.returned_pre_restoration_point = false;
            publish_stop_at(iter, StopReason::kNone,
                            st.moved_onto_bounds ? kMovedOntoBoundsNote : std::string());
            check_major_pushed_once(iter);
            return finish_here(SolveStatus::kOptimal);
        };
        // Otherwise the status says how the rest ended, and the point is that status's own.
        const auto leave_kept_end_behind = [&] {
            const double f = st.end.kept->row.f;
            kernel_counts_.end.f_left_behind =
                st.solve_scaling.active ? f / st.solve_scaling.obj : f;
            kernel_counts_.end.still_falling = st.end.since.falling;
        };
        if (st.end.kept && outcome != MajorOutcome::kContinue &&
            outcome != MajorOutcome::kCommitAccepted) {
            const bool ended = outcome == MajorOutcome::kFinishCurrent && mj.converged;
            const KeptEnd &kept = *st.end.kept;
            const bool stands =
                ended ? !detail::new_end_is_returned(
                            mj.row.f, detail::nothing_found(kernel_counts_.end.word),
                            feasibility_moves_f(st, st.lambda_e, st.lambda_i, mj.kkt.z), kept.row.f,
                            feasibility_moves_f(st, kept.lambda_e, kept.lambda_i, kept.kkt.z))
                      : !st.end.since.lower_point;
            if (stands) {
                return finish_kept();
            }
            leave_kept_end_behind();
        }
        // NO `default:` LABEL, so `-Wswitch` sees a tag added without an arm;
        // every arm either continues the loop or returns the solution.
        switch (outcome) {
        case MajorOutcome::kContinue:
            continue;
        case MajorOutcome::kCommitAccepted: {
            // THE POST-PUSH STOP POLL. The accepted row is
            // already in `history` and its event has fired; the commit below would
            // move the iterate. A stop latched by that event's callback, or a
            // requested stop token, is honoured HERE instead, so it spends no
            // further step: the solve returns the point the row describes -- the
            // iterate this major started from, whose evaluation and prices are
            // still `st.ev`, `st.lambda_*` and `mj.kkt` -- with the arguments the
            // ordinary terminal exit uses at that point. The history ends on this
            // row (qp_solved true, history.size() == major_iters). Stop path only:
            // without a latched stop and with a default token this is one bool
            // read and one null test.
            if (st.interrupted || budget.stop.stop_requested()) {
                mj.interrupted_exit = true;
                mj.token_exit = !st.interrupted;
                check_major_pushed_once(iter);
                // THE STEP IS NOT TAKEN, so nothing of its acceptance stands: the
                // funnel width an h-type acceptance tightened goes back (the
                // warm start below must describe x_k, not the untaken step), and the
                // acceptance counters bumped on the way here are undone, consistent
                // with steps_accepted, which the commit below owns and never reaches.
                if (auto *funnel = dynamic_cast<FunnelStrategy *>(st.strategy.get())) {
                    funnel->retract_last_judgement();
                }
                if (mj.failure_step) {
                    --st.out.counters.diagnostics.qp_failure_steps_accepted;
                    kernel_counts_.last_points_accepted -= mj.kernel_failed ? 1 : 0;
                }
                if (mj.soc_applied) {
                    --st.out.counters.diagnostics.soc_applied;
                }
                if (st.end.kept) {
                    if (!st.end.since.lower_point) {
                        return finish_kept();
                    }
                    leave_kept_end_behind();
                }
                // Unless x had passed the test before this major asked: no stop costs an answer.
                const bool passed = mj.passed_before_asking;
                kernel_counts_.way_down_refused = passed && st.way_down_here;
                publish_stop_at(iter, passed ? StopReason::kNone : interrupt_reason(mj),
                                passed && st.moved_onto_bounds ? kMovedOntoBoundsNote
                                                               : std::string());
                if (!passed && st.interrupted && st.stop_return_best && !mj.token_exit &&
                    st.mb.snap_valid) {
                    return finish_best(SolveStatus::kInterrupted);
                }
                if (passed) {
                    put_back_row_values(st);
                }
                return finish_here(passed ? SolveStatus::kOptimal : SolveStatus::kInterrupted);
            }
            // A STEP COMMITTED UNJUDGED leaves its QP to be remembered, before x, the
            // multipliers, the seed and the model change.
            remember_unjudged_subproblem(st, mj);
            // THE NON-FINITE STEP ROLLBACK'S SNAPSHOT, taken before the
            // radius grows and before the commit below moves the iterate: the point,
            // its evaluation and prices, the radius the step was taken under and the
            // rejection count at it. The point and its evaluation are SWAPPED into the
            // snapshot further below rather than copied (the commit overwrites both).
            st.rollback.delta = st.delta;
            st.rollback.step_inf = mj.row.step_norm;
            st.rollback.rejections_at_iterate = st.rejections_at_iterate;
            st.rollback.counted_run_at_iterate = st.counted_run_at_iterate;
            st.rollback.lambda_e = st.lambda_e;
            st.rollback.lambda_i = st.lambda_i;
            st.rollback.left_downhill = st.left_downhill;
            st.rollback.way_down_here = std::exchange(st.way_down_here, false);
            st.rollback.moved_onto_bounds = std::exchange(st.moved_onto_bounds, false);
            st.rollback.since_end = st.end.since;

            // ACCEPTED (kAcceptObjectiveStep or kAcceptFeasibilityStep), possibly via SOC. The
            // radius grows only on the evidence described in RADIUS MANAGEMENT, and it is computed
            // BEFORE the move so `ev` is still the old iterate's. ctx.pred_df/row.region_limited
            // are ALWAYS the ORIGINAL QP's -- see the SECOND-ORDER CORRECTION note on why pred_df
            // is not recomputed from p_soc -- so this growth test is unaffected by whether SOC
            // fired; only ctx.f_new (hence actual_df) differs.
            //
            // std::isfinite(delta) is not decoration: at the +inf "no trust
            // region" setting min(+inf * 2, trust_region_max) is trust_region_max, so an unguarded
            // growth rule would SHRINK the radius the one time it is not
            // supposed to touch it (see the constructor's trust_region_max note).
            //
            // A FAILED SUBPROBLEM'S OWN STEP earns no growth: the
            // radius it was taken under is the one its subproblem failed at.
            const double actual_df = st.ev.f - mj.ctx.f_new;
            if (mj.end_check) {
                st.end.left = detail::LeftIterate{st.ev.f, mj.ctx.pred_df};
                st.end.open = false;
                ++kernel_counts_.end.left;
            }
            if (mj.fall_since_left && !mj.row.elastic_applied) { // the ladder's step is its own
                st.left_downhill = detail::LeftIterate{st.ev.f, *mj.fall_since_left};
            }
            // Said of the subproblem at x. A corrected step is not its step, also where the
            // correction was the kernel's.
            if (!mj.row.kernel_step || mj.soc_applied) {
                kernel_counts_.forget_way_down();
            }
            // ON THE KERNEL ALONE (kernel_alone) a feasibility step can earn the larger radius
            // without the ratio; see feasibility_step_widens. Not a corrected step, whose first
            // promise is not the step taken, and not a failed subproblem's own.
            const bool widens_for_feasibility =
                kernel_alone() && mj.row.verdict == StepVerdict::kAcceptFeasibilityStep &&
                !mj.soc_applied && !mj.failure_step && mj.row.region_limited &&
                std::isfinite(st.delta) &&
                detail::feasibility_step_widens(
                    mj.relaxed_step_open, mj.ctx.h_old,
                    mj.relaxed_step_open ? detail::linearized_violation_all_rows(st.ev, mj.qs.x)
                                               .value_or(std::numeric_limits<double>::infinity())
                                         : 0.0,
                    mj.ctx.h_new);
            if (widens_for_feasibility ||
                trust_region_grows(opts_.advanced.trust_region_growth, mj.failure_step,
                                   mj.row.region_limited, std::isfinite(st.delta), mj.ctx.pred_df,
                                   actual_df,
                                   mj.row.verdict == StepVerdict::kAcceptFeasibilityStep)) {
                st.delta = std::min(st.delta * kTrGrowFactor, opts_.trust_region_max);
            }
            // THE QN PAIR'S OLD HALF, taken before the commit moves the iterate.
            Vec qn_x_old;
            NlpEval qn_ev_old;
            if (st.qn) {
                qn_x_old = st.x;
                qn_ev_old = st.ev;
            }
            // Both branches below overwrite `st.x` and `st.ev` whole.
            st.rollback.x.swap(st.x);
            std::swap(st.rollback.ev, st.ev);
            st.rollback.valid = true;
            st.rollback.counted = !mj.soc_applied && !mj.ev_trial.all_finite;
            st.at_start = false;

            if (mj.soc_applied) {
                st.x = mj.x_soc;
                st.ev = std::move(mj.ev_soc); // already upgraded to full -- see the promotion above
                st.derivative_failure = std::move(mj.soc_derivative_failure);
                if (!detail::inner_lift(detail::InnerPlace::kLiftCorrectionStep, &inner_failures_,
                                        st.eqb.basis, mj.qs_soc.lambda_e, st.lambda_e)) {
                    ++st.out.equality_basis.lift_refusals;
                    ++st.out.equality_basis.lift_refusal_sites.commit_lift;
                    st.eqb.refuse_pending = true; // st.lambda_e is the zero-scatter lift
                }
                st.lambda_i = mj.qs_soc.lambda_i;
                st.seed = std::move(mj.qs_soc);
            } else {
                // UPGRADE TO FULL: a DIRECT acceptance (no SOC, or
                // SOC ran and was not promoted -- either way `verdict` is
                // kAcceptObjectiveStep/kAcceptFeasibilityStep and `ev_trial` is what becomes `ev`
                // below), so the values-only evaluation above is not enough
                // -- fill in its derivatives in place (upgrade_to_full;
                // f/cE/cI are NOT recomputed). This is the one place this
                // task's saving is given back: one eval_grad/eval_jac_e/
                // eval_jac_i on every ACCEPTED trial (never a rejected one,
                // which is the overwhelming majority on a rejection-heavy
                // fixture), because nlp_model.h deliberately adds no third
                // "derivatives only, values already known" entry point.
                st.x = mj.x_trial;
                st.ev_lags_x = true;
                st.derivative_failure.clear();
                refresh_derivatives_at(seam, mj.ev_trial, mj.x_trial, st.derivative_failure);
                ++st.out.counters.evals_full;
                st.ev = std::move(mj.ev_trial);
                st.ev_lags_x = false;
                // A FAILED SUBPROBLEM'S OWN STEP KEEPS the multipliers:
                // the failed solve's are not trusted, so there is no new price. The
                // kept ones were priced at the OLD x, so they are no certificate at
                // the new one -- which the convergence test's complementarity
                // conjunct, armed on every major, refuses to read as one.
                if (!mj.failure_step) {
                    if (!detail::inner_lift(detail::InnerPlace::kLiftStep, &inner_failures_,
                                            st.eqb.basis, mj.qs.lambda_e, st.lambda_e)) {
                        ++st.out.equality_basis.lift_refusals;
                        ++st.out.equality_basis.lift_refusal_sites.commit_lift;
                        st.eqb.refuse_pending = true; // st.lambda_e is the zero-scatter lift
                    }
                    st.lambda_i = mj.qs.lambda_i;
                }
                st.seed = std::move(mj.qs);
            }
            ++st.out.counters.steps_accepted;
            if (mj.row.verdict == StepVerdict::kAcceptObjectiveStep) {
                ++st.out.counters.diagnostics.accepted_f_type;
            } else {
                ++st.out.counters.diagnostics.accepted_h_type;
            }
            // THE ACCEPTED-ONLY UPDATE: the step just taken -- the SOC
            // correction when it was promoted -- priced at the committed multipliers.
            if (st.qn) {
                qn_offer_committed_pair(st, qn_x_old, qn_ev_old);
            }
            st.rejections_at_iterate = 0;
            st.counted_run_at_iterate = 0;
            st.subproblem_is_stale = true;
            // Active set only -- never the previous step. See this header's
            // WARM SEEDING note: seed.x is the engine's trust-region CENTER,
            // and in step variables that center must be p = 0.
            st.seed.x.setZero();
            st.have_seed = true;
            st.x_stood = mj.unjudged && detail::same_bits(st.x, st.rollback.x);
            continue;
        }
        case MajorOutcome::kFinishManual:
            publish_stop_at(iter, st.exit_reason, st.exit_detail);
            check_major_pushed_once(iter);
            if (best_applies(st.out.status)) {
                return finish_best(st.out.status, false);
            }
            attach_best_iterate(st, st.out.status, st.out);
            // `out` is a member of the solve state, not a local, so this is a
            // MOVE and not the copy the alias would otherwise make. Every other
            // exit already moves it into `finish`.
            return std::move(st.out);
        case MajorOutcome::kFinishCurrent:
            // No FRESH subproblem was solved at this exact iterate this
            // pass (the check runs before build_subproblem); `seed` (if
            // any) is the most recent QP solved AT this same x -- see
            // the WARM SEEDING note for why it always still describes
            // this x rather than some earlier one.
            check_major_pushed_once(iter);
            // A check that has found an answer has the later word on it.
            kernel_counts_.way_down_refused =
                mj.converged && st.way_down_here &&
                !detail::nothing_found(kernel_counts_.end.word) &&
                kernel_counts_.end.word != detail::EndWord::kWayDownLeft;
            if (mj.converged) {
                put_back_row_values(st);
            }
            {
                const bool guard_stall = !mj.converged && !mj.interrupted_exit && !st.repeated_qp &&
                                         st.limit_exit == SolveStatus::kStalled;
                // THE GUARD'S STALL NAMES THE MEASURE THAT REFUSED (v0.2.2): stationarity,
                // complementarity, or both, at the major that completed the window.
                std::string guard_detail;
                if (mj.converged && st.moved_onto_bounds) {
                    guard_detail = kMovedOntoBoundsNote;
                }
                if (st.repeated_qp && !mj.converged) {
                    guard_detail = st.exit_detail;
                }
                if (guard_stall) {
                    const char *stationarity = "a stationarity component stayed above "
                                               "optimality_tol";
                    const char *complementarity = "the complementarity stayed above optimality_tol";
                    guard_detail = st.guard_stall_stationarity && st.guard_stall_complementarity
                                       ? fmt::format("{}, and {}", stationarity, complementarity)
                                   : st.guard_stall_complementarity ? std::string(complementarity)
                                                                    : std::string(stationarity);
                }
                // At the iteration limit after a refusal by a row or bound: what fails.
                if (!mj.converged && !mj.interrupted_exit && !st.repeated_qp && mj.refused_by_row &&
                    st.limit_exit == SolveStatus::kOptimal && !is_restoration_sub_driver_) {
                    guard_detail = describe_failing_test(st, mj, seam);
                }
                publish_stop_at(iter,
                                !mj.converged && mj.interrupted_exit ? interrupt_reason(mj)
                                : guard_stall ? StopReason::kCallerStationarityStalled
                                              : StopReason::kNone,
                                std::move(guard_detail));
            }
            if (!mj.converged && mj.interrupted_exit && stop_returns_best) {
                return finish_best(SolveStatus::kInterrupted);
            }
            // AN END THAT IS NO LOWER POINT THAN THE KEPT ONE is returned only with its word.
            // finish and the last measurement can take that away, so both are done here, and the
            // kept end is then the answer as after any other rest that has reached nothing.
            if (mj.converged && st.end.kept && !st.end.since.lower_point) {
                SqpResult ended = finish_here(SolveStatus::kOptimal);
                finish_columns(ended);
                if (ended.status == SolveStatus::kOptimal) {
                    return ended;
                }
                columns_finished_ = false;
                st.out = std::move(ended);
                kernel_counts_.end.f_left_behind.reset();
                return finish_kept();
            }
            // THE EVALUATION IS LIVE HERE: `st.ev` is at `st.x`, which is the
            // point being returned, and `mj.kkt` was measured from it this
            // pass. No stash had to be carried.
            return finish_here(mj.converged          ? SolveStatus::kOptimal
                               : mj.interrupted_exit ? SolveStatus::kInterrupted
                               : st.limit_exit != SolveStatus::kOptimal
                                   ? st.limit_exit
                                   : SolveStatus::kIterationLimit);
        case MajorOutcome::kFinishBudgetBest: {
            // BUDGETED MODE: report the best-by-(h, f) iterate rather than the
            // last one. `seed` is only this best point's own activity when the
            // best iterate IS the current one -- otherwise it describes a point the
            // returned x has moved away from, exactly the st.resto.moved_x
            // reasoning elsewhere in this loop.
            check_major_pushed_once(iter);
            if (st.repeated_qp) {
                publish_stop_at(iter, StopReason::kNone, st.exit_detail);
            }
            return finish_best(st.limit_exit != SolveStatus::kOptimal
                                   ? st.limit_exit
                                   : SolveStatus::kIterationLimit);
        }
        case MajorOutcome::kFinishQpFailure: {
            // No restoration was consulted on this path -- x is still
            // the pre-trial iterate `mj.qs` was solved at, so its own
            // activity (bound_state/ineq_active) is exactly the region
            // around the point being returned.
            // THE MINOR-CAP EXIT IS NOT AN ARITHMETIC FAILURE: a last QP stopped by its
            // minor-iteration cap ends the solve kStalled beside kSubproblemIterationLimit. Read
            // AFTER the cap retry and the elastic routing had their say (`mj.qs` is the answer
            // they left). Top level only: a restoration sub-solve's status is read by the
            // parent's status switch, which this relabel must not move. Same return-best
            // applicability as kNumericalError (return_best.h), so the point is unchanged.
            const bool minor_cap_exit = !is_restoration_sub_driver_ &&
                                        st.exit_reason == StopReason::kNone &&
                                        mj.qs.status == QpStatus::kIterationLimit;
            // THE TRUST-REGION FLOOR EXIT is kStalled on every driver: the
            // parent's status switch reads a sub-solve's kStalled (the sufficient-reduction
            // resume).
            const bool floor_exit = st.exit_reason == StopReason::kTrustRegionFloor;
            const SolveStatus qp_exit_status =
                (minor_cap_exit || floor_exit) ? SolveStatus::kStalled : map_status(mj.qs.status);
            publish_stop_at(iter,
                            st.exit_reason != StopReason::kNone ? st.exit_reason
                            : minor_cap_exit ? StopReason::kSubproblemIterationLimit
                                             : StopReason::kSubproblemFailure,
                            st.exit_detail);
            check_major_pushed_once(iter);
            // THE NON-FINITE SUBPROBLEM EXIT CLEARS THE MULTIPLIERS,
            // as the non-finite evaluation exit does and as the interior-point
            // engine's non-finite exits do: the point's derivatives are not
            // finite, so no price at it is evidence. The residuals stay what was
            // measured at the point.
            if (best_applies(qp_exit_status)) {
                return finish_best(qp_exit_status, false);
            }
            const bool nonfinite_exit = st.exit_reason == StopReason::kNonFiniteStart ||
                                        st.exit_reason == StopReason::kNonFiniteIterate;
            // The Hessian alone may have failed: the point is then still measurable.
            if (!mj.kkt.finite || !jacobian_values_finite(st.ev)) {
                missing_at_return_ = MissingValues{true, !std::isfinite(st.ev.f), true};
            }
            if (nonfinite_exit) {
                st.lambda_e.setZero();
                st.lambda_i.setZero();
            }
            SqpResult finished =
                finish(seam, std::move(st.out), qp_exit_status, st.x, st.lambda_e, st.lambda_i,
                       mj.kkt, mj.row.f,
                       make_warm_start(seam, &mj.qs, st.qp, st.qp_built, &st.ev, &st.x, st.delta,
                                       st.last_dual_mu, opts_.qp.primal_regularization,
                                       st.strategy.get(), engine_->hot_state()),
                       // Live, like the current-iterate exit: no trial was
                       // taken, so `st.ev` is still at `st.x`.
                       // THE DUAL HALF IS UNMEASURED WHEN THE PRICES WERE CLEARED: `mj.kkt` was
                       // measured at the prices the lines above discarded, and the exported z is
                       // zeroed below, so a stationarity or complementarity read off it would
                       // describe prices the caller is not handed. The primal half stands.
                       stash_declared_diagnostics(st.ev, mj.kkt, st.x, st.lambda_i, seam.lower(),
                                                  seam.upper(), !nonfinite_exit,
                                                  opts_.common.feasibility_tol));
            if (nonfinite_exit) {
                // After the diagnostics, which no longer describe z on this exit (above).
                clear_prices(finished);
            }
            return finished;
        }
        case MajorOutcome::kFinishRestorationSeed:
        case MajorOutcome::kFinishRestorationQp: {
            // THE ELASTIC REQUESTER'S ACTIVITY SOURCE IS `seed`, NOT `qs`: qs_e
            // (the elastic re-solve) is in the AUGMENTED (original + slack)
            // variable space, so it is never a valid activity source there.
            // This is the one restoration exit that falls back to the prior
            // seed, which is why it has a tag of its own (unless restoration
            // moved x away from what the seed describes; see
            // st.resto.moved_x's own note).
            // THE OTHER THREE REQUESTERS HAND BACK A QP IN THE ORIGINAL
            // VARIABLES -- a failed solve's activity at the floor, or the
            // rejected trial's own kOptimal solution -- and it still describes
            // the region around x unless restoration itself moved x.
            const QpSolution *const activity = st.resto.moved_x ? nullptr
                                               : outcome == MajorOutcome::kFinishRestorationQp
                                                   ? &mj.qs
                                               : st.have_seed ? &st.seed
                                                              : nullptr;
            if (mj.interrupted_exit && stop_returns_best) {
                publish_stop_at(iter, StopReason::kCallbackStop, std::string());
                check_major_pushed_once(iter);
                return finish_best(SolveStatus::kInterrupted);
            }
            publish_stop_at(iter, mj.interrupted_exit ? interrupt_reason(mj) : st.resto.reason,
                            mj.interrupted_exit ? interrupt_detail(st) : st.resto.detail);
            check_major_pushed_once(iter);
            if (!mj.interrupted_exit && best_applies(st.resto.status)) {
                return finish_best(st.resto.status, false);
            }
            return finish_restoration(finish(
                seam, std::move(st.out),
                // THE PARENT'S LATCH OUTRANKS THE PHASE'S VERDICT.
                // A stop taken inside restoration makes this
                // an INTERRUPTED exit of the caller's solve, at the point the
                // parent holds now that restoration has returned; what the
                // sub-solve itself reached is a fact about the SUB-SOLVE.
                // `infeasibility_certified` stays false: it is tried on a
                // kInfeasible result only. (A latch raised on a converged
                // phase's own terminal row never reaches here.)
                mj.interrupted_exit ? SolveStatus::kInterrupted : st.resto.status, st.x,
                st.lambda_e, st.lambda_i, st.resto.kkt, st.resto.f,
                make_warm_start(seam, activity, st.qp, st.qp_built, &st.ev, &st.x, st.delta,
                                st.last_dual_mu, opts_.qp.primal_regularization, st.strategy.get(),
                                engine_->hot_state()),
                // THE STASH FOLLOWS THE POINT, exactly as `moved_x` decides
                // everything else on this arm: restoration's own, taken at the
                // restored point inside enter_restoration, when it moved x;
                // this loop's live one at the unchanged `st.x` when it did not.
                st.resto.moved_x ? st.resto.diag
                                 : stash_declared_diagnostics(
                                       st.ev, mj.kkt, st.x, st.lambda_i, seam.lower(), seam.upper(),
                                       !st.resto.duals_cleared, opts_.common.feasibility_tol),
                st.resto.multipliers_are_caller_scale));
        }
        }
    }
}

} // namespace hven::detail

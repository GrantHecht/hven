// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

#pragma once

/// @file
/// @brief The sequential-quadratic-programming solver.
///
/// `SqpSolver` is a thin handle over a private implementation: the engine's
/// state and machinery live behind a `std::unique_ptr` and are not part of this
/// header. A solver is movable but not copyable. Moving transfers the whole
/// engine, including its QP engines, attached callback, trace sink and ledger.
/// A moved-from solver may only be destroyed or assigned to.

#include <concepts>
#include <memory>
#include <string>

#include <hven/core/solver_status.h>
#include <hven/core/start_level.h>
#include <hven/core/types.h>
#include <hven/model/problem.h>
#include <hven/solver/solve_result.h>
#include <hven/sqp/sqp_solver_types.h>
#include <hven/warmstart/sqp_warm_start.h>
#include <hven/warmstart/warm_start.h>

namespace hven {

class TraceSink;
class Ledger;

namespace detail {
class SqpSolverImpl;
struct SqpSolverAccess;
} // namespace detail

/// Sequential-quadratic-programming solver for smooth NLPs.
///
/// A trust-region major loop over an NLP: each major solves a QP subproblem
/// with the engine named by `SqpOptions::qp_mode`, with an elastic
/// reformulation for infeasible subproblems, one second-order correction per
/// rejected trial, and a restoration phase when the loop cannot make progress.
///
/// Thread safety: one solver is not safe for concurrent use. Distinct solvers
/// may run concurrently. See docs/concurrency.md.
///
/// Any other member call on a moved-from solver throws std::logic_error.
class SqpSolver {
  public:
    /// Constructs a solver over `opts` (default: every option at its default).
    /// @throws std::invalid_argument if `opts` fails validation.
    explicit SqpSolver(SqpOptions opts = {});
    ~SqpSolver();

    SqpSolver(const SqpSolver &) = delete;
    SqpSolver &operator=(const SqpSolver &) = delete;

    /// Transfers the engine. The source may afterwards only be destroyed or
    /// assigned to.
    SqpSolver(SqpSolver &&) noexcept;
    /// Transfers the engine, releasing the one this solver held. The source may
    /// afterwards only be destroyed or assigned to.
    SqpSolver &operator=(SqpSolver &&) noexcept;

    /// The options this solver runs under. Read-only: copy, edit the copy, and
    /// hand it back through `set_options()`.
    const SqpOptions &options() const;

    /// Replaces the whole options value and rebuilds the QP engines.
    /// Transactional: validation and the engine construction both happen
    /// before anything is swapped in, so a throw leaves the previous options
    /// and engines in force. There is no fast path: a replacement with
    /// identical options rebuilds too. Legal between solves only.
    /// @throws std::invalid_argument if `o` fails validation.
    /// @throws std::logic_error if a solve is in flight on this solver (a call
    ///         from inside a callback, a trace sink or the model).
    ///
    /// A solver object belongs to one thread at a time: calling this while
    /// another thread solves on it is a data race, which the refusal does not
    /// detect.
    void set_options(SqpOptions o);

    /// Solves `problem` from `x0`, optionally starting from a warm start.
    ///
    /// The problem is borrowed for the call. Its per-solve re-read runs first
    /// (model/problem.h). `lambda` and `g` on the result are in the problem's row
    /// space.
    ///
    /// Re-entrant use is refused: a solve started on this solver from inside its
    /// own running solve (a callback, a trace sink or the model) throws and
    /// leaves that solve as it was. A refusal the user code does not catch ends the
    /// running solve like any other exception of user code; inside a model function it
    /// is not taken for a rejected trial point. Concurrent use stays unsupported.
    ///
    /// `problem` serves one running solve at a time. While this solve runs, no other
    /// solver may solve the same `Problem`, from inside this solve's callbacks or model
    /// either: that is not refused, and this solve can then fail or report a wrong
    /// answer, `kOptimal` at a point that is not optimal included. For a solve inside a
    /// solve use a second solver with a second `Problem`.
    ///
    /// The warm start is the shared currency: the declared-space value both
    /// engines accept, that `SolveResult::warm_start` hands back and that travels
    /// between engines and across a serialization boundary. A default-built
    /// (empty) value means no warm start: the solve is the cold one, counter for
    /// counter. Otherwise identity mismatch refuses; pattern and value defects
    /// degrade. Identity is the block lengths and the declaration stamp, checked
    /// at solve entry in every `SqpOptions::qp_mode`. A payload never saw a model,
    /// so the level it resolves to is capped at `kSeeded`. An inequality
    /// multiplier a shade negative is clamped and counted; a badly negative one
    /// degrades the object to `kCold`. A non-finite entry in a payload's core
    /// blocks is refused, not degraded.
    ///
    /// A multipliers-only value (`WarmStart::seed` with an empty `x`) is a seed:
    /// `x0` is the start, the object resolves `kSeeded`. A polish extension on a
    /// seed is ignored and counted in `SqpCounters::polish_ignored`. `z` is never
    /// ingested from any seed on this engine.
    ///
    /// @param problem The problem; borrowed.
    /// @param x0      The start point, used whenever `warm` does not supply one.
    /// @param warm    The warm start; read, never retained.
    /// @param budget  `max_minor_iterations` is the probe budget: empty is no budget, and
    ///                an engaged value stops the solve at the top of the first
    ///                major that finds `qp_minor_iters >= max_minor_iterations` without
    ///                having converged, reporting `kWorkLimit` and counting the
    ///                stop in `counters.probe_budget_stops`. Convergence always
    ///                wins, and under `kSsn` the budget also charges the SSN and
    ///                refinement factorizations. An engaged `max_iterations`
    ///                gives an effective major cap of
    ///                `min(max_iterations, common.max_iterations)` that governs
    ///                the exit conjunction, the restoration refusal and the
    ///                restoration sub-driver alike: a caller may tighten the
    ///                engine's limit, never loosen it.
    /// @throws std::invalid_argument if the problem refuses the solve: a pieces
    ///         problem, which this engine does not solve; a dimension, structure
    ///         or row-kind change; an Nlp with has_hessian() == false under
    ///         SqpHessianMode::kExact. Also on a declaration this engine
    ///         cannot lay: a crossed or NaN box, a Jacobian or Hessian whose dimensions
    ///         contradict the row and variable counts, and, per evaluation, a
    ///         stored element count or coordinate set that moves with `x`. And,
    ///         for a non-empty `warm`: any core block holds a non-finite value;
    ///         the primal and bound blocks are neither both empty nor one length;
    ///         the `"hven.ipm.polish.v1"` extension is duplicated, unreadable,
    ///         mis-sized or holds a non-finite or negative bound dual; any block
    ///         is not at the problem's declared dimensions; or the declaration
    ///         stamp is not this problem's.
    /// @throws std::logic_error if a solve is in flight on this solver, before
    ///         any state is touched.
    /// @throws hven::EvaluationError if the model throws one at the
    ///         start point. At a trial point it is a rejected trial, never
    ///         thrown; a non-finite value is treated exactly the same, and at
    ///         the start point ends the solve `kNumericalError` (core/errors.h
    ///         states the whole contract).
    /// @throws hven::BackendError if the linear-algebra backend fails
    ///         in a way no status can report.
    /// @throws std::runtime_error if a file of the QP dump you switched on
    ///         cannot be written.
    /// @throws std::bad_alloc if memory runs out.
    /// @throws Any other exception a user callback throws, unchanged. The
    ///         interrupted solve's result is then `last_result()`.
    SqpResult solve(Problem &problem, ConstVecRef x0, const WarmStart &warm = {},
                    SolveBudget budget = {});

    /// A cold solve under a budget: `solve(problem, x0, budget)` is
    /// `solve(problem, x0, WarmStart{}, budget)`.
    ///
    /// Constrained to `SolveBudget` itself, so a bare `{}` as the third argument keeps
    /// selecting the `WarmStart` overload; spell the type to reach this one:
    /// `solve(problem, x0, SolveBudget{.stop = token})`, or pass a `SolveBudget`
    /// lvalue. (Designated initializers need the type name: `{.stop = t}` alone is a
    /// `WarmStart` initializer and does not compile.)
    template <class B>
        requires std::same_as<B, SolveBudget>
    SqpResult solve(Problem &problem, ConstVecRef x0, const B &budget) {
        return solve(problem, x0, WarmStart{}, budget);
    }

    /// Warm-start ingest of this engine's native object. SQP-only, labelled.
    ///
    /// The native route is the only route to `kWarm` and `kHot`. It never throws
    /// on a stale or foreign value: an unusable hash resolves `kSeeded` and still
    /// contributes its values, and a failed ingest gate degrades to `kCold`.
    /// `SqpSolver::solve(problem, x0, {})` selects the `WarmStart` overload above:
    /// `SqpWarmStart` declares no default constructor.
    /// @param x0 The start point; ignored whenever `warm` resolves above
    ///           `kCold`, where the solve starts from the object's point.
    /// @throws std::logic_error if a solve is in flight on this solver, before
    ///         any state is touched.
    /// @throws std::invalid_argument as the overload above, checked before `warm`
    ///         is looked at; and everything else the overload above throws, under
    ///         the same contract.
    SqpResult solve(Problem &problem, ConstVecRef x0, const SqpWarmStart &warm,
                    SolveBudget budget = {});

    /// The partial result of the most recent `solve()` that an exception
    /// escaped -- an argument refusal included: what the interrupted solve
    /// reached, finished into the problem's row space: status `kInterrupted`,
    /// the majors taken, the current iterate and its multipliers (`x`,
    /// `lambda`, `z`), the work spent and a `message` naming the exception; the
    /// start point with no majors when nothing was reached. `z` is read off the
    /// iterate's last evaluation, and is empty when there is none for it. The
    /// other evaluation-derived fields are unmeasured (`g` empty, `f` and the
    /// shared diagnostics NaN): the exception may have arrived mid-evaluation.
    /// Neither warm-start value is filled (`warm_start` is empty and
    /// `sqp_warm_start.valid()` is false): start the next solve from `x`. A
    /// `solve()` that
    /// returns leaves it empty (default-constructed): the returned value is the
    /// result. Cleared at the start of every `solve()` (a refused re-entrant call
    /// leaves it alone); default-constructed before the first solve.
    /// @throws std::logic_error on a moved-from solver.
    const SqpResult &last_result() const;

    /// Installs the per-iteration callback that both engines accept. An empty
    /// function clears it.
    ///
    /// The callback fires once per history row: after the `sqp.major` trace
    /// line and before the row is pushed, so the trace stream,
    /// `SqpResult::history` and the callback are the same rows in the same
    /// order and caller units, and the event count equals `history.size()`.
    /// The event describes the row being pushed. `IterationEvent::sqp->depth` is the
    /// restoration nesting: 0 in this solve, 1 inside a restoration sub-solve,
    /// whose events reach the callback only under
    /// `CallbackScope::kIncludeRestoration`.
    ///
    /// Returning `CallbackAction::kStop` stops the solve with `kInterrupted`
    /// and `StopReason::kCallbackStop`, returning the point the stopping row
    /// describes, and no further step is taken. On a row that
    /// records an ACCEPTED step the stop is honoured right after the row is
    /// recorded: the step is not committed, the history ends on that row
    /// (`qp_solved == true`, `history.size() == counters.major_iters`) and the
    /// result is that row's point. On any other row it is honoured at the next
    /// exit test, before a subproblem is built: the solve takes its ordinary
    /// terminal exit at the current iterate, whose own terminal row is
    /// recorded. Precedence at that exit is converged, then interrupted, then
    /// probe-exhausted, then the iteration cap: convergence takes precedence
    /// over a stop on that row, and the final checks can still revise a converged verdict. A stop
    /// returned inside a restoration sub-solve (under `kIncludeRestoration`) latches on this solver
    /// too; when it cuts the sub-solve short the solve ends `kInterrupted` at the point restoration
    /// was entered from (SolveResult::returned_pre_restoration_point). A stop on the sub-solve's
    /// converged row does not cut it short; if the restoration would then report infeasibility, the
    /// second-order check is due and the solve ends `kInterrupted` without that verdict. A stop on
    /// a row the token already stopped it at changes nothing (the token's label stands).
    /// `kStopReturnBest` stops the same way and returns SolveResult::best_iterate instead (also
    /// from a restoration row); see docs/migration-0.2.md. A stop on the public call's own terminal
    /// row is a no-op. Once a stop has taken effect, what the callback returns on later rows of the
    /// solve changes nothing. `SolveBudget::stop` is honoured at the same two points of the main
    /// loop and inside the sub-solve.
    ///
    /// The callback may throw. The exception propagates out of `solve()`, no
    /// `sqp.solve.end` event and no ledger record are emitted for the abandoned
    /// solve, and the solver stays usable.
    ///
    /// Setting or clearing from inside the callback is safe: the change is
    /// deferred until the invocation returns, or failing that to the next
    /// solve entry. One slot serves each setter and the last write wins. A change
    /// made from a trace sink, or from the model while the iterations run, takes
    /// effect at the next solve.
    ///
    /// @param payload Which parts of `IterationEvent` the consumer reads; the
    ///        solver prepares nothing else (see `IterationPayload`); the default
    ///        is `kVectors | kDiagnostics`. The mask is stored with the
    ///        callable, parked through the same in-flight guard, reset to that
    ///        default by
    ///        `clear_iteration_callback()` and by passing an empty callable,
    ///        and in force with it at every depth. A mask changed from inside a
    ///        callback takes effect at the next event, at any depth: parts no
    ///        longer asked for are left out at once, while rows of the caller
    ///        measured before the change can lack parts that are new in the mask.
    /// @param scope `kTopLevel` (the default) shows the callback only the
    ///        caller's own rows (`sqp->depth` 0); the restoration sub-solves run
    ///        without it. `kIncludeRestoration` also delivers their rows,
    ///        stamped with their depth, in the sub-problem's own space.
    ///
    /// Row 0 of the stream is the start point, so on a plain exit the default
    /// stream holds `iterations + 1` events (`SolveResult::iterations` counts
    /// the steps taken). `IterationEvent::lambda` is in the problem's row
    /// space at depth 0, as `SolveResult::lambda` is, and costs a compose per
    /// event only under a payload that includes `kVectors` (likewise
    /// `g`/`row_violation` under `kConstraints`). `SqpResult::best_iterate.lambda`
    /// carries the export boundary's sign repair of the inequality prices and
    /// may therefore differ from the lambda of its own event.
    void set_iteration_callback(IterationCallback cb,
                                IterationPayload payload = kDefaultIterationPayload,
                                CallbackScope scope = CallbackScope::kTopLevel);

    /// The payload mask in force, or `kDefaultIterationPayload` when no callback
    /// is installed. A value parked from inside a callback is not visible until
    /// the safe point applies it.
    IterationPayload iteration_payload() const;

    /// The callback scope in force (`kTopLevel` when none is installed).
    CallbackScope iteration_scope() const;

    /// Removes the callback and resets the payload mask to
    /// `kDefaultIterationPayload` and the scope to `kTopLevel`. Deferred like
    /// `set_iteration_callback()` when called from inside a callback.
    void clear_iteration_callback();

    /// Attaches a trace sink; `nullptr` detaches. The sink is borrowed and must
    /// outlive every solve made while it is attached.
    ///
    /// When `common.verbosity` enables printing, the solver composes its own
    /// console sink behind the caller's, so attaching a console never displaces
    /// a caller's sink and the caller's stream is the same with printing on and
    /// off. A console sink the caller attaches itself prints in addition to that
    /// one: a hand-built `ConsoleTraceSink` together with a non-silent
    /// `common.verbosity` prints twice. The restoration phase's internal sub-solver never prints.
    /// The sink is also forwarded to the internal IPQP engine.
    /// @throws std::logic_error if a solve is in flight. The composition is
    ///         fixed for the solve, so a call from inside a callback, a sink or
    ///         the model could not take effect in it.
    void attach_trace(TraceSink *sink);

    /// Attaches a ledger; `nullptr` detaches. One `SqpSolveRecord` is written
    /// per public `solve()` call, labelled `"{label_prefix}_{n}"`, and the same
    /// ledger is forwarded to the solver's own QP engine under
    /// `"{label_prefix}_qp"`. The restoration phase's nested solver is never
    /// given it, so a solve that restores still writes one record. The ledger
    /// is borrowed and must outlive every solve made while it is attached.
    void attach_ledger(Ledger *ledger, std::string label_prefix);

  private:
    friend struct detail::SqpSolverAccess;

    detail::SqpSolverImpl &impl();
    const detail::SqpSolverImpl &impl() const;

    std::unique_ptr<detail::SqpSolverImpl> impl_;
};

// Defined in src/sqp/sqp_print.cpp.
/// @brief Human-readable name of a step verdict, for the iteration printer.
/// @param v The verdict.
/// @return A static string; nothing in the driver branches on it.
const char *to_string(StepVerdict v);

} // namespace hven

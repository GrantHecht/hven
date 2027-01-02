// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

#pragma once

/// @file
/// @brief The options both engines share, spelled once.
///
/// Each engine's options struct embeds exactly one `CommonOptions` as `common`.
/// A setting that means the same thing on both engines is spelled the same way on
/// both. Where the two engines' defaults differ (the iteration cap), each engine's
/// options struct initializes its own `common`.

#include <optional>

#include <hven/core/start_level.h>
#include <hven/core/types.h>

namespace hven {

/// @brief How much a solve writes to the console (stdout).
///
/// Each rung prints everything the rung below it prints.
enum class Verbosity {
    /// Nothing. The default on both engines.
    kSilent,
    /// Warning messages and the footer's `exit` line.
    kWarnings,
    /// Adds the header, the interior-point phase lines and the full footer. No
    /// iteration rows.
    kSummary,
    /// Adds the column headers, every iteration row (restoration rows
    /// included) and notice messages.
    kIterations,
    /// Adds one condensed line per QP-tier event, and the interior-point
    /// KKT-analysis and phase-exit lines.
    kDetail,
};

/// @brief Which non-optimal exits hand back the best iterate instead of the last one.
///
/// Substitution never happens on a kOptimal, kInterrupted or kInfeasible exit (a best point is
/// not evidence about infeasibility, certified or not); an interrupt returns the point its stop
/// rule names. Nor when only the final measurement of the returned point fails (SQP, a scaled
/// solve; StopReason::kNonFiniteIterate), or only its objective's value is missing after a
/// feasibility phase or a restoration (interior-point): the last accepted iterate is returned.
/// Nor when a converged SQP point ends kStalled, or kAcceptable, only because its stationarity
/// exceeds `CommonOptions::optimality_tol` at the returned multipliers (stop reason kNone): that
/// point is returned, and a kStalled one has the best iterate in `SolveResult::best_iterate`.
/// Reading `SolveResult::returned_best_iterate` says whether it applied. "Best" is one
/// ordering on both engines: smaller
/// feasibility measure first, with every point within `CommonOptions::feasibility_tol` tied, then
/// the smaller objective; a later point replaces the best only if strictly better. On a scaled
/// SQP solve the measure is the violation of the rows and bounds in your units. On the
/// interior-point engine, a point that feasibility restoration has just handed back is not
/// compared if a limit ends the solve before the next iteration from it is completed, even if its
/// violation is smaller; whether it should be is a question for a measured comparison.
enum class ReturnBest {
    /// Return the last iterate. The default.
    kNever,
    /// Substitute on kIterationLimit, kWorkLimit and kTimeLimit exits only. (A SQP
    /// `SolveBudget::max_minor_iterations` probe-budget stop is not one: it keeps its ordinary
    /// exit.)
    kOnLimit,
    /// Substitute on every other non-optimal exit too (kStalled, kDiverging, kNumericalError,
    /// kAcceptable), except as above. A kAcceptable exit's returned point meets the acceptable
    /// tolerances: where the best iterate does not, the last iterate is returned instead.
    kOnAnyNonOptimal,
};

/// @brief The options both engines share, embedded once in each engine's own
///        options struct as `common`.
///
/// "No limit" is an empty `std::optional` on every limit; no numeric sentinel
/// means "unlimited".
///
/// Member comments are generated from `HVEN_COMMON_OPTIONS_FIELDS`; edit the table.
struct CommonOptions {
    /// Optimality tolerance: the IPM reads it against its KKT (and, unless
    /// termination.complementarity_tol is set, barrier) measure, the SQP against its stationarity
    /// measure and NLP complementarity.
    ///
    /// Optimality tolerance. The interior-point engine reads it against its KKT
    /// (dual infeasibility) measure and, unless
    /// `IpmOptions::termination.complementarity_tol` is set, its barrier
    /// (complementarity) measure. The SQP engine reads it against its
    /// stationarity measure and its NLP complementarity. Each engine compares it
    /// with its own measure, reported under its result's `convergence` fields.
    /// On a scaled SQP solve the stationarity is held to it in your units too.
    /// The test is made in double precision: the true stationarity can exceed this
    /// value by the rounding of the terms it sums, and the reported one carries the
    /// same rounding (docs/options-reference.md, "What `optimality_tol` and
    /// `feasibility_tol` test").
    /// Default 1e-6. Must be finite and > 0.
    double optimality_tol = 1e-6;

    /// Feasibility tolerance on the equality and inequality residuals and on the violation of the
    /// variable bounds as declared; the SQP also uses it as the bound-activity tolerance of its
    /// stationarity measure.
    ///
    /// Feasibility tolerance: the equality and inequality residuals and the
    /// violation of the variable bounds as declared. The SQP
    /// engine also uses it as the bound-activity tolerance of its stationarity
    /// measure. Default 1e-6. Must be finite and > 0.
    double feasibility_tol = 1e-6;

    /// Iteration cap: per phase of `phases` on the IPM, subproblems solved (restoration included)
    /// on the SQP. A SolveBudget can only tighten it.
    ///
    /// Iteration cap. Default 1000 on both engines. The interior-point engine
    /// applies it PER PHASE of `IpmOptions::phases`; the SQP engine counts
    /// subproblems solved, restoration majors included. A
    /// `SolveBudget::max_iterations` can only tighten it. Must be >= 1 on the
    /// interior-point engine and >= 0 on the SQP engine.
    Index max_iterations = 1000;

    /// Deterministic work ceiling: KKT factorizations over the whole solve. Reaching it ends the
    /// solve with kWorkLimit. Unset is no ceiling.
    ///
    /// Deterministic work ceiling: the number of KKT factorizations one solve may
    /// perform, counted over the whole solve (every phase, every restoration).
    /// Read at iteration boundaries, so a solve can exceed it by the
    /// factorizations of the one iteration in flight. Reaching it ends the solve
    /// with `SolveStatus::kWorkLimit` at the current iterate. Empty (the default)
    /// is no ceiling. An engaged value must be >= 0.
    std::optional<Index> max_factorizations;

    /// Wall-clock limit in seconds from solve entry, read at iteration boundaries (kTimeLimit). Not
    /// reproducible. Unset is no limit.
    ///
    /// Wall-clock limit in seconds, measured from solve entry. Read at iteration
    /// boundaries; reaching it ends the solve with `SolveStatus::kTimeLimit` at
    /// the current iterate. The SQP's active-set kernel, its default QP engine, reads
    /// it inside a subproblem as well. NOT REPRODUCIBLE: the iteration a timed-out
    /// solve stops at depends on the machine and its load, so a run that must be
    /// repeatable (a benchmark, a regression baseline) leaves this empty and bounds
    /// work with `max_factorizations` or `max_iterations`. Empty (the default) is no
    /// limit. An engaged value must be finite and > 0.
    std::optional<double> time_limit_seconds;

    /// Console output; each rung prints what the one below it prints.
    ///
    /// Console output. Default `kSilent` on both engines; one line turns output
    /// on: `options.common.verbosity = Verbosity::kIterations;`.
    Verbosity verbosity = Verbosity::kSilent;

    /// Backend thread count for this solver's factorizations. Default 0 on both engines.
    ///
    /// 0 on the interior-point engine chooses the smaller of `HVEN_DEFAULT_IPM_THREADS`
    /// (8) and the physical cores this process may use (CPU affinity is counted;
    /// hyperthreads and a container's CPU quota are not), at least 1. 0 on the SQP engine
    /// leaves the backend's own default alone (`MKL_NUM_THREADS` then governs, or a count the
    /// calling thread set with `mkl_set_num_threads_local`). Any count of 0 or more is accepted,
    /// with no warning. With MKL, Pardiso
    /// (the sparse factorization and its solves) uses at most 6 of them, whatever the count;
    /// the limit is Pardiso's alone, and the other parts of hven that take the count are
    /// given it as set (docs/concurrency.md, "How many threads a factorization uses"). On
    /// small problems fewer threads can be faster. With MKL a count above the CPUs the process
    /// may use makes solves far slower. Under a container's CPU quota set the count yourself.
    ///
    /// On macOS set the environment variable `VECLIB_MAXIMUM_THREADS` before the program
    /// starts: Accelerate reads the thread count of its sparse factorization from it,
    /// once for the whole process. If it is unset, the interior-point engine sets it to 8
    /// (`HVEN_DEFAULT_IPM_THREADS`) at its first solve. On macOS 15 and later
    /// `common.threads` does not change that count; what it does reach is in
    /// docs/concurrency.md.
    ///
    /// The SQP engine refuses a hot handle produced at another count. The interior-point
    /// engine's evaluation pool has its own, process-wide count
    /// (`detail::set_num_threads`).
    int threads = 0;

    /// The ceiling on how much of an offered warm start a solve will trust; never a floor.
    ///
    /// The ceiling on how much of an offered warm start a solve will trust. A
    /// ceiling, never a floor, on both engines.
    ///
    /// SQP engine:
    ///  - `kSeeded`: takes a value's point and multipliers but never a
    ///    factorization or globalization state.
    ///  - `kCold`: every warm-taking solve behaves exactly as the cold one does.
    ///  - A solve given no warm start is always cold.
    ///
    /// Interior-point engine, on its payload route:
    ///  - `kCold`: the payload is ignored and counted
    ///    (`IpmResult::counters.payload_ignored`). Its block lengths and declaration
    ///    stamp are still checked.
    ///  - `kSeeded`: the multipliers only; `x0` is the start and the polish
    ///    extension is ignored and counted (`IpmResult::counters.polish_ignored`).
    ///  - `kWarm`, `kHot`: the whole payload -- point, multipliers, polish.
    StartLevel start_level = StartLevel::kWarm;

    /// The magnitude at or beyond which a declared bound is absent. kInfinity means every finite
    /// value is a real bound.
    ///
    /// The magnitude at or beyond which a declared bound is ABSENT. Default 1e20
    /// (the Knitro and SNOPT convention; Ipopt's is 1e19). Must be > 0 and not
    /// NaN; `kInfinity` means "every finite value is a real bound".
    ///
    /// The rule, on both engines, on every variable bound and every constraint-row
    /// bound, lower and upper: a bound `b >= infinite_bound` is +infinity and a
    /// bound `b <= -infinite_bound` is -infinity. An absent side has no barrier
    /// term, no active-set entry, no residual and no multiplier. So:
    ///  - both sides absent: the variable is free, the row is free (not passed to
    ///    either engine; its `g` entry is NaN, as for a free row today);
    ///  - exactly at the threshold is absent; the largest double below it is a
    ///    real bound;
    ///  - equal finite bounds below the threshold fix the variable (or make the row
    ///    an equality) exactly as before;
    ///  - a pair the rule makes empty is refused by name with std::invalid_argument
    ///    (the message names the declared values and the threshold): a lower bound
    ///    at or beyond +infinite_bound, an upper bound at or beyond -infinite_bound,
    ///    or both sides one infinity (a variable fixed at infinity, an equality row
    ///    at infinity) -- the same refusals as for the infinities themselves;
    ///  - a NaN bound and a lower bound above its upper are refused by name, as
    ///    before.
    ///  - under `kInfinity`, a one-sided finite bound near the largest double makes the
    ///    interior-point engine's bound-damping term dominate its merit, so its line
    ///    search cannot reject a step.
    ///
    /// Applied once, where the declaration enters each engine's transcription: an
    /// Nlp problem's variable and row bounds, a pieces problem's variable bounds,
    /// and the SQP's QP subproblems, which inherit the decision (every QP mode
    /// reads an absent side as an infinity). A Problem is laid out under the
    /// default; a solve under another threshold re-lays it (the interior-point
    /// engine re-analyses, counted; a WarmStart whose bound structure differs no
    /// longer matches). The census Problem::statistics() reports, and the
    /// `absent_bounds` key of the `sqp.solve.begin` and `ipm.solve.begin` trace
    /// lines, count the finite values the threshold made absent.
    double infinite_bound = 1e20;

    /// Which non-optimal exits hand back the best iterate instead of the last one.
    ///
    /// Best-iterate substitution; see ReturnBest. Anything but kNever arms
    /// `SolveResult::best_iterate`. Default kNever.
    ReturnBest return_best = ReturnBest::kNever;
};

} // namespace hven

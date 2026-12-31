// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

#pragma once

/// @file
/// @brief The options table of `CommonOptions` and its walker.
///
/// One row per field, in declaration order (`detail/core/options_registry.h` states the row
/// grammar and the checks). The `doc` strings are each option's complete contract: the generated
/// options reference prints them, and `scripts/sync_header_docs.py` writes them as the member
/// comments in the struct header. A range that differs per engine reads `c.engine`.

#include <string>

#include <hven/detail/core/options_registry.h>
#include <hven/detail/solver/common_option_enum_names.h>
#include <hven/solver/common_options.h>

// clang-format off
#define HVEN_COMMON_OPTIONS_FIELDS(X)                                                              \
    X(optimality_tol, r_gt(0.0),                                                                   \
      "Optimality tolerance: the IPM reads it against its KKT (and, unless "                       \
      "termination.complementarity_tol is set, barrier) measure, the SQP against its "             \
      "stationarity measure and NLP complementarity.\n"                                            \
      "\n"                                                                                         \
      "Optimality tolerance. The interior-point engine reads it against its KKT\n"                 \
      "(dual infeasibility) measure and, unless\n"                                                 \
      "`IpmOptions::termination.complementarity_tol` is set, its barrier\n"                        \
      "(complementarity) measure. The SQP engine reads it against its\n"                           \
      "stationarity measure and its NLP complementarity. Each engine compares it\n"                \
      "with its own measure, reported under its result's `convergence` fields.\n"                  \
      "On a scaled SQP solve the stationarity is held to it in your units too.\n"                  \
      "The test is made in double precision: the true stationarity can exceed this\n"              \
      "value by the rounding of the terms it sums, and the reported one carries the\n"             \
      "same rounding (docs/options-reference.md, \"What `optimality_tol` and\n"                     \
      "`feasibility_tol` test\").\n"                                                                \
      "Default 1e-6. Must be finite and > 0.")                                                     \
    X(feasibility_tol, r_gt(0.0),                                                                  \
      "Feasibility tolerance on the equality and inequality residuals and on the violation of "    \
      "the variable bounds as declared; the SQP also uses it as "                                  \
      "the bound-activity tolerance of its stationarity measure.\n"                                \
      "\n"                                                                                         \
      "Feasibility tolerance: the equality and inequality residuals and the\n"                     \
      "violation of the variable bounds as declared. The SQP\n"                                    \
      "engine also uses it as the bound-activity tolerance of its stationarity\n"                  \
      "measure. Default 1e-6. Must be finite and > 0.")                                            \
    X(max_iterations, r_closed(c.engine == OptionEngine::kIpm ? 1.0 : 0.0, 2147483647.0),          \
      "Iteration cap: per phase of `phases` on the IPM, subproblems solved (restoration "          \
      "included) on the SQP. A SolveBudget can only tighten it.\n"                                 \
      "\n"                                                                                         \
      "Iteration cap. Default 1000 on both engines. The interior-point engine\n"                   \
      "applies it PER PHASE of `IpmOptions::phases`; the SQP engine counts\n"                      \
      "subproblems solved, restoration majors included. A\n"                                       \
      "`SolveBudget::max_iterations` can only tighten it. Must be >= 1 on the\n"                   \
      "interior-point engine and >= 0 on the SQP engine.")                                         \
    X(max_factorizations, r_ge(0.0),                                                               \
      "Deterministic work ceiling: KKT factorizations over the whole solve. Reaching it ends "     \
      "the solve with kWorkLimit. Unset is no ceiling.\n"                                          \
      "\n"                                                                                         \
      "Deterministic work ceiling: the number of KKT factorizations one solve may\n"               \
      "perform, counted over the whole solve (every phase, every restoration).\n"                  \
      "Read at iteration boundaries, so a solve can exceed it by the\n"                            \
      "factorizations of the one iteration in flight. Reaching it ends the solve\n"                \
      "with `SolveStatus::kWorkLimit` at the current iterate. Empty (the default)\n"               \
      "is no ceiling. An engaged value must be >= 0.")                                             \
    X(time_limit_seconds, r_gt(0.0),                                                               \
      "Wall-clock limit in seconds from solve entry, read at iteration boundaries "                \
      "(kTimeLimit). Not reproducible. Unset is no limit.\n"                                       \
      "\n"                                                                                         \
      "Wall-clock limit in seconds, measured from solve entry. Read at iteration\n"                \
      "boundaries; reaching it ends the solve with `SolveStatus::kTimeLimit` at\n"                 \
      "the current iterate. The SQP's active-set kernel, its default QP engine, reads\n"      \
      "it inside a subproblem as well. NOT REPRODUCIBLE: the iteration a timed-out\n"             \
      "solve stops at depends on the machine and its load, so a run that must be\n"               \
      "repeatable (a benchmark, a regression baseline) leaves this empty and bounds\n"            \
      "work with `max_factorizations` or `max_iterations`. Empty (the default) is no\n"           \
      "limit. An engaged value must be finite and > 0.")                                           \
    X(verbosity, r_any(),                                                                          \
      "Console output; each rung prints what the one below it prints.\n"                           \
      "\n"                                                                                         \
      "Console output. Default `kSilent` on both engines; one line turns output\n"                 \
      "on: `options.common.verbosity = Verbosity::kIterations;`.")                                 \
    X(threads, r_ge(0.0),                                                                          \
      "Backend thread count for this solver's factorizations. Default 0 on both engines.\n"        \
      "\n"                                                                                         \
      "Backend thread count for this solver's factorizations. Default 0 on both\n"                 \
      "engines: 0 on the interior-point engine chooses the smaller of\n"                           \
      "`HVEN_DEFAULT_IPM_THREADS` (8) and the physical cores this process may\n"                   \
      "use (CPU affinity is counted; hyperthreads and a container's CPU quota are "                 \
      "not), at least 1; 0 on the\n"                                                               \
      "SQP engine leaves the backend's own default alone (the process-wide\n"                      \
      "`MKL_NUM_THREADS` then governs). A positive count is used as it is on both\n"               \
      "engines. On small problems fewer threads can be faster.\n"                                  \
      "\n"                                                                                         \
      "The SQP engine applies it at call scope to every factorization path,\n"                     \
      "nested restoration solves included, and undoes it on every exit; nothing\n"                 \
      "writes a process-global or an environment setting. It is folded into the\n"                 \
      "options fingerprint a hot handle is keyed on, so changing it refuses a\n"                   \
      "handle produced at another count.\n"                                                        \
      "\n"                                                                                         \
      "On Apple the interior-point engine hands the count to Accelerate\n"                      \
      "(BLASSetThreading on macOS 15 and later: one thread for 1, Accelerate's\n"              \
      "own choice above 1; earlier, VECLIB_MAXIMUM_THREADS, effective only\n"                  \
      "before the first BLAS call); the SQP engine applies it to nothing.\n"                     \
      "\n"                                                                                         \
      "This is not the interior-point engine's evaluation-pool thread count (a\n"                  \
      "separate process-global setting, `detail::set_num_threads`).")                              \
    X(start_level, r_any(),                                                                        \
      "The ceiling on how much of an offered warm start a solve will trust; never a floor.\n"      \
      "\n"                                                                                         \
      "The ceiling on how much of an offered warm start a solve will trust. A\n"                   \
      "ceiling, never a floor, on both engines.\n"                                                 \
      "\n"                                                                                         \
      "SQP engine:\n"                                                                              \
      " - `kSeeded`: takes a value's point and multipliers but never a\n"                          \
      "   factorization or globalization state.\n"                                                 \
      " - `kCold`: every warm-taking solve behaves exactly as the cold one does.\n"                \
      " - A solve given no warm start is always cold.\n"                                           \
      "\n"                                                                                         \
      "Interior-point engine, on its payload route:\n"                                             \
      " - `kCold`: the payload is ignored and counted\n"                                           \
      "   (`IpmResult::counters.payload_ignored`). Its block lengths and declaration\n"            \
      "   stamp are still checked.\n"                                                              \
      " - `kSeeded`: the multipliers only; `x0` is the start and the polish\n"                     \
      "   extension is ignored and counted (`IpmResult::counters.polish_ignored`).\n"              \
      " - `kWarm`, `kHot`: the whole payload -- point, multipliers, polish.")                      \
    X(infinite_bound, r_gt(0.0, false),                                                            \
      "The magnitude at or beyond which a declared bound is absent. kInfinity means every "        \
      "finite value is a real bound.\n"                                                            \
      "\n"                                                                                         \
      "The magnitude at or beyond which a declared bound is ABSENT. Default 1e20\n"                \
      "(the Knitro and SNOPT convention; Ipopt's is 1e19). Must be > 0 and not\n"                  \
      "NaN; `kInfinity` means \"every finite value is a real bound\".\n"                           \
      "\n"                                                                                         \
      "The rule, on both engines, on every variable bound and every constraint-row\n"              \
      "bound, lower and upper: a bound `b >= infinite_bound` is +infinity and a\n"                 \
      "bound `b <= -infinite_bound` is -infinity. An absent side has no barrier\n"                 \
      "term, no active-set entry, no residual and no multiplier. So:\n"                            \
      " - both sides absent: the variable is free, the row is free (not passed to\n"               \
      "   either engine; its `g` entry is NaN, as for a free row today);\n"                        \
      " - exactly at the threshold is absent; the largest double below it is a\n"                  \
      "   real bound;\n"                                                                           \
      " - equal finite bounds below the threshold fix the variable (or make the row\n"             \
      "   an equality) exactly as before;\n"                                                       \
      " - a pair the rule makes empty is refused by name with std::invalid_argument\n"             \
      "   (the message names the declared values and the threshold): a lower bound\n"              \
      "   at or beyond +infinite_bound, an upper bound at or beyond -infinite_bound,\n"            \
      "   or both sides one infinity (a variable fixed at infinity, an equality row\n"             \
      "   at infinity) -- the same refusals as for the infinities themselves;\n"                   \
      " - a NaN bound and a lower bound above its upper are refused by name, as\n"                 \
      "   before.\n"                                                                               \
      " - under `kInfinity`, a one-sided finite bound near the largest double makes the\n"         \
      "   interior-point engine's bound-damping term dominate its merit, so its line\n"            \
      "   search cannot reject a step.\n"                                                          \
      "\n"                                                                                         \
      "Applied once, where the declaration enters each engine's transcription: an\n"               \
      "Nlp problem's variable and row bounds, a pieces problem's variable bounds,\n"               \
      "and the SQP's QP subproblems, which inherit the decision (every QP mode\n"                  \
      "reads an absent side as an infinity). A Problem is laid out under the\n"                    \
      "default; a solve under another threshold re-lays it (the interior-point\n"                  \
      "engine re-analyses, counted; a WarmStart whose bound structure differs no\n"                \
      "longer matches). The census Problem::statistics() reports, and the\n"                       \
      "`absent_bounds` key of the `sqp.solve.begin` and `ipm.solve.begin` trace\n"                 \
      "lines, count the finite values the threshold made absent.")                                 \
    X(return_best, r_any(),                                                                        \
      "Which non-optimal exits hand back the best iterate instead of the last one.\n"              \
      "\n"                                                                                         \
      "Best-iterate substitution; see ReturnBest. Anything but kNever arms\n"                      \
      "`SolveResult::best_iterate`. Default kNever.")
// clang-format on

namespace hven::detail {

/// @brief Calls `f(const OptionMeta &, T &value)` for every field of a (const) `CommonOptions`.
template <class S, class F> void visit_common(S &o, const OptionCtx &c, F &f) {
    constexpr std::string_view owner = "CommonOptions";
#define X(m, r, d) f(OptionMeta{c.prefix, #m, d, (r), c.advanced, owner}, o.m);
    HVEN_COMMON_OPTIONS_FIELDS(X)
#undef X
}

} // namespace hven::detail

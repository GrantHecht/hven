// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

#pragma once

// The engines' own row blocks on a result (SolveResult::EngineRows): equality and
// inequality multipliers and residuals in the engine's internal split, beside the
// public lambda and g in the problem's row space. For library internals and tests.

#include <hven/solver/solve_result.h>

namespace hven::detail {

struct ResultAccess {
    static auto &rows(SolveResult &result) noexcept { return result.engine_rows_; }
    static const auto &rows(const SolveResult &result) noexcept { return result.engine_rows_; }
};

/// @brief The engine's own row blocks: lambda_e, lambda_i, ce, ci.
inline auto &engine_rows(SolveResult &result) noexcept { return ResultAccess::rows(result); }
inline const auto &engine_rows(const SolveResult &result) noexcept {
    return ResultAccess::rows(result);
}

/// @brief THE RETURNED POINT'S DIAGNOSTICS, ONE STORED VALUE. When `result.best_iterate` is at
///        the primary's `x`, its `g` becomes the primary's (a row the primary has NaN for keeps
///        its own). When it describes exactly the primary point -- `x`, `lambda`, `z` and `g`
///        equal bit for bit, as on every unscaled returned best (`returned_best_iterate`; a
///        scaled SQP solve re-measures the primary's bound prices on the caller's model, which
///        can move a last digit and then fails the test) -- its `stationarity`, `feasibility` and
///        `complementarity` become the primary's, so the two never disagree about one (x,
///        multipliers). Otherwise nothing changes: the snapshot keeps its own measurement, of a
///        different point or of different multipliers. Called once per public solve, after the
///        result is in the problem's row space (Problem's report).
void carry_returned_point_diagnostics(SolveResult &result);

} // namespace hven::detail

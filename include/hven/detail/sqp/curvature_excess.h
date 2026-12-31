// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

#pragma once

/// @file
/// @brief How much of a subproblem's predicted fall must come from negative curvature.

#include <hven/core/types.h>
#include <hven/detail/sqp/nlp_eval.h>

namespace hven::detail {

/// A point that passed the first-order test, as the subproblem at it is built: the evaluation, the
/// upper triangle of the Lagrangian's Hessian, the multipliers and the bounds, all in the units of
/// the solve, and the step d that is asked about. ev.ce and ev.ci are to be 0 and <= 0, and z is
/// >= 0 at a lower and <= 0 at an upper bound. An entry of h below the diagonal is not looked for;
/// it would count twice.
struct EndStep {
    const NlpEval &ev;
    const SpMatRM &h;
    const Vec &x, &lambda_e, &lambda_i, &z, &lower, &upper;
    const Vec &d;
};

/// @brief A lower bound of -q(d) - A(d), with q(d) = g'd + d'H d / 2 and A(d) the most that the
///        first-order residuals of the point can give to a fall over d.
///
/// With G = g + Je' lambda_e + Ji' lambda_i, for every d and every z,
///   -g'd <= A(d) = S |d|_1 + W + E + C + N |d|_1 + M
///   S = max_j |G_j - p_j|, p_j the price of a bound that is taken into account, else 0
///   W = sum_j |p_j| max(0, distance of x_j to the side of its price, step of x_j toward it)
///   E = sum |lambda_e| |ce|,   C = sum max(0, lambda_i) max(0, -ci)
///   N = sum max(0, -lambda_i) max |row of Ji|
///   M = sum |lambda_e| |ce + Je d| + sum max(0, lambda_i) max(0, ci + Ji d).
/// So a positive value proves d'H d < 0, and curvature gives at least that much of the fall.
/// p_j is z_j where x_j is at least as near to the side of that sign as to the other one, or no
/// farther from it than |d|_1. Any choice keeps the inequality. This one takes a multiplier of the
/// wrong sign into S. Between two bounds that are close together either sign is right.
///
/// THE ARITHMETIC. Every product and sum of the inequality is exact (ExactAccumulator), for the
/// numbers as they are stored, |ce + Je d| included: its sign is read exactly, and the terms are
/// added with it. Rounded are two numbers only: S, upwards, and the result, downwards.
///
/// @return The bound, which may be negative. NaN if a number that enters is not finite, or if the
///         result is beyond the largest double, or if a number that is doubled here is (an entry
///         of g from 2^1023 on). A NaN proves nothing.
/// @throws std::invalid_argument if the sizes do not fit together.
[[nodiscard]] double curvature_excess(const EndStep &s);

/// @brief Whether the fall that curvature must give is more than the rounding of the objective f
///        at the point, by the test of trust_region_floor_exit_applies(). False for a NaN.
[[nodiscard]] bool falls_by_curvature(double excess, double f);

} // namespace hven::detail

// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

#pragma once

/// @file
/// @brief Is the slope of the constraint violation small against the violation that is left?
///
/// A restoration phase ends where the slope of the total violation is at most the optimality
/// tolerance. A row in a small unit has such a slope everywhere: 5e-7 x = 3e-6 at x = 0, which
/// x = 6 satisfies. This test is asked beside that one before the solve says "infeasible".
///
/// With the row prices y (an inequality's cut at 0), all rows in the caller's units, t the
/// feasibility tolerance and u = 2^-53:
///
///     e_i = 2^-43 (|c_i| + sum_j |J_ij x_j|)                 rounding of a row's value
///     M   = sum_i ( y_i c_i - (t + e_i) |y_i| )              the priced violation
///     g   = J' y
///     d_j = (k_j + 2) u sum_i |y_i J_ij|                     rounding of a slope, k_j its terms
///     r_j = max(1, |x_j|), cut at the bound towards which the violation falls
///     F   = sum_j (|g_j| + d_j) r_j
///
/// and the test holds if M > 0 and F <= theta M. Where the caller gives the rows' second
/// derivatives, W = sum_i y_i H_i, M is less by
///
///     2^-43 sum_j p_j |W_jj| x_j^2                           p_j the entries of W's column j
///
/// for a row whose value is a small difference of large terms while its slope is zero too, such as
/// a square written out. Both terms together cover the rounding of the rows' values if every priced
/// row, times the sign of its price, is convex and at most quadratic, and each row is evaluated to
/// within 341 u of the sum of its terms' sizes: |x|'|W||x| <= sum_j p_j W_jj x_j^2, since
/// |H_jk| <= sqrt(H_jj H_kk). For other rows the second term is a heuristic.
///
/// WHAT IT MEANS. If every inequality row with a price is convex and every equality row with a
/// price affine (met rows can have one), no point of the box that
/// meets every row to t lies nearer to x than max(1, |x_j|) / theta in every component. This needs
/// y_i >= 0 on the inequalities and nothing else about y; bound prices do not enter, since a price
/// on a bound that x is merely near, or of the wrong sign, would hide a slope. For other rows it
/// speaks of the linearized rows only.
///
/// WHAT IT DOES NOT DO. max(1, |x_j|) takes 1 for a natural length: a variable counted in a unit
/// so small that 10^6 of them are an ordinary distance can still pass on a feasible problem.
/// Without second derivatives a cancellation inside a nonlinear row is not seen where its gradient
/// vanishes too: a square written out can be evaluated above 0 at a point that satisfies it, and
/// pass. With them it is not seen where the terms are not of the size of W_jj x_j^2: constants that
/// cancel inside a function. And where |x| is large, the slope that the grid of doubles allows may
/// exceed theta M / |x|; then the test fails at a true least violation.

#include <cmath>

#include <hven/core/types.h>

namespace hven::detail {

/// theta. Empirical: from experiments on rows in small units, where 1e-4 was too large.
inline constexpr double kRelativeEndTestShare = 1e-6;

/// The majors in a row, without a fall of the violation, that a phase goes on after this test
/// refused its end. A step that keeps the point and the multipliers ends it at once. Not tuned.
inline constexpr int kRelativeEndTestRefusals = 10;

/// @brief M and F of the header.
struct RelativeEndTest {
    double miss = 0.0; ///< M
    double fall = 0.0; ///< F
    /// False for a NaN on either side, and for an M that overflowed: it would allow every F.
    bool passes() const noexcept {
        return miss > 0.0 && std::isfinite(miss) && fall <= kRelativeEndTestShare * miss;
    }
};

/// @param je, ji        Jacobians at @p x: rows in the caller's units, columns in the solve's.
/// @param ce, ci        Row values in the caller's units.
/// @param x, lo, up     The point and its box in the solve's units; absent sides are infinite.
/// @param column_units  The factors d of x_caller = d x; null where the units are the caller's.
///                      The lengths are taken in the caller's units.
/// @param priced_curvature  W = sum_i y_i H_i at @p x, upper triangle, its structural pattern kept;
///                      null: M reads no curvature.
/// @throws std::invalid_argument if two sizes do not match.
RelativeEndTest relative_end_test(const SpMatRM &je, const SpMatRM &ji, const Vec &ce,
                                  const Vec &ci, const Vec &x, const Vec &lo, const Vec &up,
                                  const Vec &lambda_e, const Vec &lambda_i, double feasibility_tol,
                                  const Vec *column_units,
                                  const SpMatRM *priced_curvature = nullptr);

} // namespace hven::detail

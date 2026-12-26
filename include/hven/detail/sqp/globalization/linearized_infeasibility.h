// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

#pragma once

/// @file
/// @brief An exact check: do the constraints linearized at a point x have no solution within the
/// variable bounds?
///
/// THE STATEMENT. With c_E, c_I, J_E, J_I the values and Jacobians at x, no z satisfies
///
///     c_E + J_E (z - x) = 0,   c_I + J_I (z - x) <= 0,   l <= z <= u.
///
/// It is proved from weights y (any weights: a wrong y gives no proof, never a wrong one) with
/// the exact verifier (detail/qp/kernel/farkas_verifier.h), which decides in integer arithmetic.
/// Its input is formed without a rounding. Each variable j gets three columns,
///
///     J z  -  J w  +  J p,    z in [l, u] (an absent side replaced by x),   w = x,
///                             p in [-M or 0, M or 0], M where that side is absent,
///
/// so that z - w + p runs over the box, cut off at the distance M from x on its absent sides;
/// M = +inf is the statement itself. No l - x, u - x or J x is ever formed. One rounding is
/// older than this code: the solver forms c as a value minus a bound. Where |c| >= 2^-969 the exact
/// difference lies between the two neighbours of c, in every rounding mode and also where the
/// environment flushes subnormal numbers to zero (which moves a difference by almost 2^-1022, or
/// 2^-1021 if both numbers were flushed), and the right-hand side is the neighbour of -c on the
/// side that weakens the proof. Where |c| is smaller, it is 2^-968 on that side.
///
/// THE MARGIN. The verifier's gap must exceed
///
///     T = 2^-43 sum_i |y_i| ( |c_i| + sum_j |J_ij| (2 |x_j| + B_j) ),
///
/// B_j the larger magnitude of the finite bounds of variable j (0 without one). The constant is
/// derived, not tuned: 2^-43 = 1024 u, u = 2^-53. A row a'x + a_0 of m terms whose coefficients
/// and products are rounded once each, added up in any order, carries at most m + 2 rounding
/// errors per term, and its derivative one: together at most (m + 3) u times the sum above, to
/// first order, which covers m up to about 1000. OUTSIDE that model, and not covered: terms that
/// cancel inside a function (or a constant that cancels against the constraint's bound) and are
/// much larger than those of the row, values from an iteration or a table, wrong derivatives, and,
/// in a variable without a bound on one side or on both, a weighted slope that is 0 or points to
/// the bound only by less than the rounding of its terms: the slope of the unrounded rows can then
/// point to the open side. The statement above does not depend on T: a margin only makes the test
/// harder.

#include <string>

#include <hven/core/types.h>
#include <hven/detail/sqp/nlp_eval.h>

namespace hven::detail {

/// The constraints linearized at `x`, in the caller's units: what the statement is about.
struct LinearizedRows {
    Vec x;
    Vec ce, ci;
    Eigen::SparseMatrix<double, Eigen::RowMajor> Je, Ji;
};

/// The rows of @p ev, taken at @p x.
[[nodiscard]] LinearizedRows linearized_rows(const Vec &x, const NlpEval &ev);

/// The margin T above for the weights (@p y_e, @p y_i); a negative @p y_i counts as 0.
[[nodiscard]] double linearized_rounding_margin(const LinearizedRows &rows, const Vec &lower,
                                                const Vec &upper, const Vec &y_e, const Vec &y_i);

/// True iff the weights prove, with a gap above @p margin, that no solution of the linearized
/// constraints within [@p lower, @p upper] moves every variable by at most @p distance in the
/// directions in which it has no bound. @p distance = +inf is the statement of this file.
/// Non-finite data is no proof.
/// @throws std::invalid_argument when the sizes disagree.
[[nodiscard]] bool linearized_rows_excluded(const LinearizedRows &rows, const Vec &lower,
                                            const Vec &upper, const Vec &y_e, const Vec &y_i,
                                            double distance, double margin);

/// The distance is not tried for Jacobians with more nonzeros than this, both blocks together.
inline constexpr Eigen::Index kDistanceNonzeros = 100'000;

/// What was proved about the linearized constraints.
struct LinearizedInfeasibility {
    /// They have no solution within the variable bounds.
    bool proved = false;
    /// Set only when `proved` is false, empty when nothing was proved or tried: a decimal M such
    /// that every solution within the bounds moves at least one variable by more than M in a
    /// direction in which it has no bound. Three digits, rounded down.
    std::string distance;
};

/// @brief Tries to prove the statement, then a distance.
///
/// The weights tried, in this order: (@p y_e, @p y_i) as they are, then rounded to multiples of
/// 2^-20 and of 2^-10. In a variable without a bound the weighted column sum must be exactly 0,
/// which the rounded ones give for rows with small integer entries. The distance is the largest
/// of the three. It is at most half of @p infinite_bound.
///
/// Cost: at most three exact products with the Jacobian for the proof (weights that rounded sums
/// already show to leave a slope towards an absent side are not tried) and at most nine for the
/// distance, which is tried only up to kDistanceNonzeros; no factorization, no evaluation. The
/// exact products are the expensive part, and nothing interrupts them.
/// Sizes that disagree, or an exception of the verifier, are no proof; nothing is thrown.
///
/// @param returned_x  The point that the answer returns. Rows taken at any other point prove
///                    nothing about it: then there is neither a proof nor a distance. The two
///                    points are the same when they have the same size and every entry is the same
///                    number (-0 and 0 are: the linearization is the same); a NaN is no number.
[[nodiscard]] LinearizedInfeasibility
prove_linearized_infeasible(const Vec &returned_x, const LinearizedRows &rows, const Vec &lower,
                            const Vec &upper, const Vec &y_e, const Vec &y_i,
                            double infinite_bound);

} // namespace hven::detail

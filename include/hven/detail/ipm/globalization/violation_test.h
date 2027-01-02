// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

#pragma once

#include <hven/core/types.h>

namespace hven::detail {

/// @file
/// @brief Does the point at which restoration converged support "infeasible"?
///
/// A converged restoration phase is no evidence by itself: its tolerances are absolute, and its
/// proximal term can balance the gradient of the violation. This test reads the violation alone.
/// With the rows c (equalities c_i = 0, inequalities c_i <= 0), their Jacobian J, multipliers y
/// (|y_i| <= 1, and y_i >= 0 on an inequality) and the violation
///
///     theta = sum over equalities |c_i| + sum over inequalities max(c_i, 0)
///
/// duality bounds the violation of the linearized rows from below: after a step d inside the
/// variable bounds with |d_j| <= D_j it is at least
///
///     L = y'c - sum_j |t_j| min(D_j, room_j),        t = J'y,
///
/// room_j the distance to the bound that the step meets. The test holds if theta - L <= 0.01 theta.
/// The lengths are
///
///     D_j = max(X_j, theta / kappa_j),               kappa_j = sum_i |y_i| B_ij,
///
/// X_j the largest of 1, |x_j| here and |x_j| at the recorded points, B_ij the largest |J_ij| here
/// and at those points, each entry by itself. The recorded points are the first iterate of the
/// solve phase and the first point of each nested restoration in it. theta / kappa_j is the step at
/// which slopes of the sizes seen would remove the violation: without it a row in a small unit
/// passes anywhere. The recorded points are needed because J vanishes at a least violation such as
/// that of x^2 + 1 = 0; they count in X_j too, because a derivative seen at a point says nothing
/// about shorter steps than the way there.
///
/// WHAT IT MEANS. No step inside the bounds with |d_j| <= D_j takes more than 1% off the linearized
/// violation, none with |d_j| <= s D_j more than s% (s >= 1). Where the equalities with a
/// multiplier are affine and the inequalities with one convex, every feasible point is at least 100
/// D_j away in some variable. Proofs, in exact arithmetic and for any lengths D_j:
/// proofs/lean/QpKernelProofs/RestoRadius.lean, linViol_ge_lowerC and lowerC_dilated. The code adds
/// a bound on its own rounding errors to what a step may take off.
///
/// WHAT IT DOES NOT MEAN. This is not first-order stationarity at the size of the tolerances: the
/// share is of the violation, over lengths measured against each variable's own unit, so a step may
/// still lower the violation by far more than feasibility_tol. A feasible point can lie farther
/// away (two rows that contradict each other but for 1% of their coefficients), or nearer along a
/// curved row. A refusal proves nothing: the multipliers given can be too inaccurate to confirm a
/// least violation.

/// The share of the violation that a step may still take off.
inline constexpr double kViolationTestShare = 1e-2;

/// @brief The points of a solve that the test knows besides the one it is asked at.
struct ViolationReference {
    Vec entries; ///< per stored entry of the KKT matrix, the largest finite size
    Vec lengths; ///< per variable, the largest |x_j|

    /// Adds the point `x`, at which `kkt` was evaluated; `restart` forgets the others first. One
    /// pass over the stored entries; with a restoration strategy, every solve phase pays for one.
    void record(const SpMatRM &kkt, ConstVecRef x, bool restart);
};

/// @brief The point that the test reads, in the units in which the solver holds rows and variables.
struct ViolationTestPoint {
    const SpMatRM &kkt;   ///< upper triangle; entry (j, first_row + i) is dc_i/dx_j
    Index first_row = 0;  ///< the column of row 0
    Index equalities = 0; ///< rows 0 to equalities - 1 are equalities, the others c_i <= 0
    const Vec &rows;      ///< c
    const Vec &x;
    const Vec &below; ///< distance to the lower bound, infinite without one
    const Vec &above; ///< distance to the upper bound, infinite without one
    const ViolationReference &reference;
};

/// @brief upper - lower for the room between a point and a bound: 0 where the two are equal, else
/// the difference plus four times the smallest normal double, so that reading small numbers as zero
/// leaves the room not smaller than the exact one by more than one rounding, which the test's
/// allowance covers.
double bound_room(double lower, double upper);

/// @brief 1 for a row that is violated from above, -1 for an equality violated from below, else 0:
/// multipliers of the sum of the violations for a phase that has none of its own.
Vec violated_row_signs(const Vec &rows, Index equalities);

/// @brief Whether the test holds with `y`, cut to its limits, or with `y` less its entries of size
/// up to 1e-8, 1e-6, 1e-4 or 1e-2. An interior-point method leaves a satisfied row a small
/// multiplier, and a variable that no other row holds would then count with its full length.
/// Setting entries to zero keeps a multiplier valid. False where a row, a multiplier, an entry of J
/// or `x` is not finite, where a sum over the rows or of the steps' gains overflows, where no row
/// is violated, and where the reference has another size than the point. A kappa_j that overflows
/// makes the length of x_j infinite: the whole room to its bound counts.
bool violation_cannot_be_reduced(const ViolationTestPoint &p, const Vec &y);

} // namespace hven::detail

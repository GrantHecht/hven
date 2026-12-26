// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

#pragma once

// qp_row_limit.h -- THE ONE PLACE THAT SAYS HOW CLOSE THE KERNEL HOLDS THE ROWS OF A QP.
//
// A scaled solve multiplies row i by a factor r_i. A step that leaves a row
// qp.feasibility_tol off in the solver's units leaves it that much divided by r_i off in the
// caller's units, which the caller-unit feasibility test can refuse for ever. So on a scaled
// solve the kernel is given a row limit made from the smallest of the caller-unit tolerances,
// but never below what double arithmetic can resolve on the row itself.

#include <vector>

#include <hven/core/types.h>
#include <hven/detail/model/problem_scaling.h>
#include <hven/detail/qp/qp_problem.h>

namespace hven::detail {

/// @brief What the row limit of one QP is made from.
struct QpRowLimitInputs {
    const QpProblem &qp;           ///< the QP as asked; of a rung, the one the ladder relaxes
    const Vec &x;                  ///< the point of the QP, in the solver's units; qp.n() long
    double radius;                 ///< of this call; of a rung, its window
    const ProblemScaling &scaling; ///< not active: the limit is qp_feasibility_tol
    double feasibility_tol;        ///< SqpOptions::common.feasibility_tol
    double qp_feasibility_tol;     ///< SqpOptions::qp.feasibility_tol
    bool rung = false;             ///< a rung of the elastic ladder: |b_i| is added
};

/// @brief min(qp_feasibility_tol, max(delta_min / 10, floor)), where delta_min is
///        feasibility_tol * min(1, smallest row factor) and floor is the largest row_rounding
///        over the rows with sizes |x_j| + min(radius, max(|lower_j|, |upper_j|)).
/// @throws std::invalid_argument if x is not qp.n() long.
double qp_row_limit(const QpRowLimitInputs &in);

/// @brief (n_i + 2) u (sum_j |J_ij| size_j + |rhs|), u the unit roundoff; entries that are 0 are
///        neither counted nor read, so an infinite size at a zero entry costs nothing.
double row_rounding(const SpMatRM &J, Index i, const Vec &size, double rhs = 0.0);

/// @brief min(1, r_i) of the rows a QP carries; both empty without scaling.
struct CallerRowUnits {
    Vec eq, ineq;
};

/// @brief The units of the rows of a QP: row k of the equalities is row (*retained)[k] of the
///        model, or row k if retained is null.
CallerRowUnits caller_row_units(const ProblemScaling &scaling, const std::vector<Index> *retained);

} // namespace hven::detail

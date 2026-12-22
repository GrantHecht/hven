// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

#pragma once

#include <string>

#include <hven/core/types.h>

namespace hven {

/// @brief The sizes an Nlp declares.
struct NlpDimensions {
    Index n = 0;                 ///< variables; at least 1
    Index m = 0;                 ///< constraint rows; 0 is legal
    Index jacobian_nonzeros = 0; ///< entries of jacobian_structure(); 0 when m == 0
    Index hessian_nonzeros = 0;  ///< entries of hessian_structure(), lower triangle
};

/// @brief Entries of a dense m x n Jacobian: m * n.
/// @throws std::invalid_argument if m < 0 or n < 1, or the product overflows Index.
Index dense_jacobian_nonzeros(Index m, Index n);

/// @brief Entries of the lower triangle (diagonal included) of a dense n x n
///        Hessian: n * (n + 1) / 2.
/// @throws std::invalid_argument if n < 1, or the count overflows Index.
Index dense_lower_hessian_nonzeros(Index n);

/// @brief Fills a Nlp::jacobian_structure() output with the dense m x n pattern,
///        row-major: (0,0), (0,1), ..., (0,n-1), (1,0), ...
///        Pair it with dense_jacobian_nonzeros(m, n) in NlpDimensions, and write
///        eval_jacobian() values in the same order.
/// @throws std::invalid_argument if m < 0 or n < 1, or rows or cols does not have
///         exactly dense_jacobian_nonzeros(m, n) entries.
void dense_jacobian_structure(Index m, Index n, IndexVecRef rows, IndexVecRef cols);

/// @brief Fills a Nlp::hessian_structure() output with the dense lower triangle of
///        an n x n Hessian, row by row: (0,0), (1,0), (1,1), (2,0), (2,1), (2,2), ...
///        Pair it with dense_lower_hessian_nonzeros(n) in NlpDimensions.
/// @throws std::invalid_argument if n < 1, or rows or cols does not have exactly
///         dense_lower_hessian_nonzeros(n) entries.
void dense_lower_hessian_structure(Index n, IndexVecRef rows, IndexVecRef cols);

/// @brief The callback NLP, in the shape of Ipopt's TNLP:
///
///        min f(x)   s.t.   g_lower <= g(x) <= g_upper,   x_lower <= x <= x_upper
///
/// The one public problem contract. Wrap an instance in a Problem
/// (model/problem.h) and hand the Problem to IpmSolver or SqpSolver.
///
/// Conventions.
/// - The Lagrangian is L = obj_factor * f(x) + lambda^T g(x), with one multiplier
///   per row, in this problem's row order (Ipopt's sign convention).
/// - eval_hessian fills the LOWER triangle (row >= col) of the Lagrangian Hessian.
/// - Structures are (row, col) pairs, 0-based. Duplicate pairs are legal; their
///   values are summed.
/// - A bound of -kInfinity / +kInfinity is absent. Every finite value is a real bound.
/// - A row with g_lower == g_upper is an equality; a row with two infinite bounds is
///   free and is not passed to an engine.
///
/// What may change between solves. Every solve re-reads dimensions(), both
/// structures and bounds(), and clears the engines' per-iterate caches, so values and
/// bounds may change between solves (a parameter is a member of the subclass). Within
/// one solve the callbacks must be pure: the same x gives the same values. The
/// dimensions, the structures and the kind of each row (equality, upper-bounded,
/// lower-bounded, range, free) may not change; a solve that finds them changed is
/// refused by name.
///
/// Where the callbacks are first called. To read the sparsity pattern, both engines
/// evaluate eval_jacobian, and eval_hessian if has_hessian() is true, at the origin
/// projected onto the variable bounds, wherever the solve starts. Both must be
/// defined there: an EvaluationError there propagates out of solve.
///
/// Evaluation failure. A callback that cannot evaluate at a point throws
/// hven::EvaluationError. On both engines a throw at a trial point is a rejected
/// trial, counted in evaluation_errors; a throw at the start point propagates out
/// of solve. A non-finite value (NaN or +-Inf) in the objective, a constraint value
/// or a derivative entry counts as an EvaluationError. Any other exception type
/// propagates out of solve unchanged, with its type. See core/errors.h for the
/// full contract.
///
/// Thread safety. Problems that share one Nlp may solve concurrently on separate
/// threads only if the Nlp's const members are safe to call concurrently.
class Nlp {
  public:
    virtual ~Nlp() = default;

    /// @brief The problem's sizes. Re-queried at every solve.
    virtual NlpDimensions dimensions() const = 0;

    /// @brief The variable and row bounds. Read at every solve.
    /// @param x_lower n entries.
    /// @param x_upper n entries.
    /// @param g_lower m entries.
    /// @param g_upper m entries.
    virtual void bounds(VecRef x_lower, VecRef x_upper, VecRef g_lower, VecRef g_upper) const = 0;

    /// @brief The objective at @p x.
    virtual double eval_f(ConstVecRef x) const = 0;

    /// @brief The objective gradient at @p x, n entries.
    virtual void eval_grad_f(ConstVecRef x, VecRef grad) const = 0;

    /// @brief The row values at @p x, m entries. The default serves m == 0 and
    ///        throws std::logic_error when m > 0.
    virtual void eval_g(ConstVecRef x, VecRef g) const;

    /// @brief The Jacobian structure, jacobian_nonzeros entries each. The default
    ///        serves m == 0 and throws std::logic_error otherwise.
    virtual void jacobian_structure(IndexVecRef rows, IndexVecRef cols) const;

    /// @brief The Jacobian values at @p x, in jacobian_structure() order. The
    ///        default serves m == 0 and throws std::logic_error otherwise.
    virtual void eval_jacobian(ConstVecRef x, VecRef values) const;

    /// @brief Whether eval_hessian is provided. A problem without one may be solved
    ///        by a quasi-Newton SQP; the interior-point engine and an exact-Hessian
    ///        SQP refuse it by name. Quasi-Newton never reads the Hessian, restoration
    ///        included: eval_hessian() is not called.
    virtual bool has_hessian() const { return true; }

    /// @brief The Lagrangian-Hessian structure, lower triangle, hessian_nonzeros
    ///        entries each. The default serves hessian_nonzeros == 0 and throws
    ///        std::logic_error otherwise.
    virtual void hessian_structure(IndexVecRef rows, IndexVecRef cols) const;

    /// @brief The Lagrangian-Hessian values at @p x, in hessian_structure() order.
    /// @param obj_factor The objective's weight in the Lagrangian.
    /// @param lambda One multiplier per row.
    /// The default serves hessian_nonzeros == 0 and throws std::logic_error
    /// otherwise.
    virtual void eval_hessian(ConstVecRef x, double obj_factor, ConstVecRef lambda,
                              VecRef values) const;

    /// @brief The problem's name, used in diagnostics.
    virtual std::string name() const { return "nlp"; }
};

} // namespace hven

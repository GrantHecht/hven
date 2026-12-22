// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

#pragma once

#include <cstdint>
#include <limits>
#include <span>
#include <vector>

#include <hven/detail/qp/kernel/basis_certificate.h>
#include <hven/detail/qp/kernel/descent_certificate.h>
#include <hven/detail/qp/kernel/fp_outward.h>

/// @file
/// @brief A lower bound lambda_lo of the smallest eigenvalue of the reduced Hessian M = Z'HZ, and
/// how it is carried along when a column joins.
///
/// The labels are those of the basis layer: j < n is column j of A, n + i the slack of row i, whose
/// column is -e_i. For the basis B and the superbasic labels R, column j of Z is the exact solution
/// of B z_B = -unit_j a_j with unit_j at label j itself and 0 at the other superbasics. Everything
/// is stated for the STORED A, B and H. The two solves a column needs are made elsewhere; their
/// answers z and y are given and may be wrong by any amount: their residuals are part of the bound.
///
/// Order of work for the column of label j, the last of `reduced`:
///   z from B z_B ~ -unit_j a_j;  h_z = H z with its error (hessian_product_with_bound);
///   y from B'y ~ (h_z)_B;  direction_residuals();  reduced_column_bound().
/// Then reduced_error_bound() over all columns and bound_smallest_eigenvalue(). A direction that
/// is appended takes the same pass, then append_bounds() and tracked_curvature().
///
/// THE CALLER ENSURES what is not tested here, because a bound is false without it:
/// - sigma is a lower bound of sigma_min(B); with an estimate in its place the results are
///   indications;
/// - `moving` names every superbasic label at which the direction is not 0;
/// - the sums, the norms, lambda and u_q that are handed over belong to the same basis, the same
///   superbasic labels and the same direction;
/// - no column stores a row twice, no label is basic twice, and H stores both triangles.
/// Tested, with an exception: the marks of the basic columns fit the basis, and the direction of a
/// column has exactly its unit at its own label.
///
/// Free functions of a strict-FP translation unit under FpEnvGuard; no solver state. Work arrays
/// are sized before the guard. A result that is undefined says so, by `defined` or as +inf (an
/// upper bound) or NaN; it never is 0.

namespace hven::detail::cert {

/// The basis and the superbasic labels a matrix is reduced to.
struct ReducedBasis {
    SparseColumns a;
    std::span<const Index> basic;           ///< labels by position, one for each row
    std::span<const std::uint8_t> is_basic; ///< by structural, not 0 for a basic one
    std::span<const Index> reduced;         ///< the superbasic labels, in the order of the factor
    /// By reduced label, a power of two: the unit of its coordinate. 1 for a slack. Empty: all 1.
    std::span<const double> unit;
};

/// A direction with the answers of its solve and its Hessian product.
struct ReducedDirection {
    std::span<const double> z;         ///< by label; 0 at every label not basic and not in `moving`
    std::span<const Index> moving;     ///< the superbasic labels where z can differ from 0
    std::span<const double> h_z;       ///< H z as computed, by structural
    std::span<const double> h_z_error; ///< and its error bound
    std::span<const double> y;         ///< by row, B'y ~ (h_z)_B
};

/// What one pass over the columns finds. All but `entry` are upper bounds of magnitudes, the
/// rounding of the pass included; +inf or NaN where one is not finite.
struct DirectionResiduals {
    std::vector<double> entry; ///< unit_i (h_z_i - a_i'y) by reduced label; y_k for the slack of k
    std::vector<double> entry_error; ///< of that, the error of h_z included
    std::vector<double> rho;         ///< |B z_B + sum of a_s z_s over `moving`|, by row
    std::vector<double> w;           ///< |B'y - (H z)_B| for the exact H z, by position
    std::vector<double> size;        // work, by row
    std::vector<Index> products;     // work, by row
};
/// @throws std::invalid_argument if sizes do not fit, a label does not exist, or the marks of the
/// basic columns do not fit the basis.
void direction_residuals(const ReducedBasis &basis, const ReducedDirection &d,
                         DirectionResiduals &out);

/// Norms of the basis' part of H and of the superbasic columns, each an upper bound; +inf if it is
/// not finite.
struct ReducedNorms {
    double basic_hessian = 0.0;   ///< h >= |H_BB|: the largest row sum of magnitudes
    double reduced_columns = 0.0; ///< Frobenius norm of the columns unit_i a_i of `reduced`
    double cross_hessian = 0.0;   ///< Frobenius norm of H_BR with its columns times unit_i
};
/// @throws as direction_residuals, and if the view of H does not fit.
[[nodiscard]] ReducedNorms reduced_norms(const ReducedBasis &basis, SymCsrView h);

/// Norms over the columns so far: Y of y by row, Q of z by basic position, T of |rho| / sigma and W
/// of |w|. Each keeps the exponent of its largest number beside the sum of the squares.
struct ReducedColumnSums {
    struct Sum {
        double squares = 0.0;
        int exponent = 0;
    };
    std::vector<Sum> y;
    std::vector<Sum> z;
    Sum t;
    Sum w;
    void reset(Index rows);
};
/// e_j, an upper bound of the 2-norm of the errors of the entries i <= j of column j, after this
/// column has joined the sums:
///   sum_k Y_k rho_k + sum_b Q_b w_b + |entry_error| + T |w| + W t + h T t,   t = |rho| / sigma.
/// Without rows it is |entry_error|, and sigma is not read. +inf: undefined, also if sigma is not
/// finite or not > 0. The columns must come in order, each once, after reset().
/// @throws as direction_residuals, and if the direction does not have its unit at the last label
/// of `reduced`.
[[nodiscard]] double reduced_column_bound(const ReducedBasis &basis, const ReducedDirection &d,
                                          const DirectionResiduals &r, double sigma,
                                          double basic_hessian, ReducedColumnSums &sums);
/// sqrt(2) |e|, an upper bound of |M - M_hat| for the matrix mirrored from the entries i <= j.
[[nodiscard]] double reduced_error_bound(std::span<const double> column_bounds);

/// A lower bound of the smallest eigenvalue. Not defined is not the same as 0.
struct CurvatureBound {
    bool defined = false;
    double value = 0.0; ///< finite and > 0 if defined; to be read only then
};
struct EigenvalueBound {
    CurvatureBound bound;
    double estimate = 0.0;  ///< of the smallest eigenvalue, no bound; 0 if there is none
    int factorizations = 0; ///< at most 4
};
/// For the symmetric matrix whose entries i <= j are matrix[i + j n], known up to `error` in the
/// 2-norm. A Cholesky factorization of the matrix gives an estimate; for 1/2, 1/8 and 1/64 of it as
/// shift, one of the shifted matrix, whose diagonal is lowered further by the bound of the rounding
/// errors of a factorization (Rump, "Verification of positive definiteness", BIT 46 (2006), Theorem
/// 2.3), proves the shift if it completes: every pivot finite and > 0. The bound is the first
/// proven shift less the error. Not defined for n = 0.
///
/// The estimate is that of three steps of inverse iteration with the factor R, after one solve with
/// R'R whose right side has the entries 1 and -1, each chosen while R' is solved so that the
/// solution grows (a fixed vector can be orthogonal to the one that is sought: for the matrix
/// (1 + a, 1; 1, 1 + a) that of ones is). The rule is fixed and all of it is strict arithmetic, so
/// it is the same on every platform. If the estimate is not finite or not > 0, nothing is tried and
/// the bound is not defined. A bad estimate can cost the bound; it cannot make it false.
/// @throws std::invalid_argument if n < 0, or unless matrix has n^2 and work n (n + 1) entries.
[[nodiscard]] EigenvalueBound bound_smallest_eigenvalue(std::span<const double> matrix, Index n,
                                                        double error, std::span<double> work);

/// For a direction d with d_q != 0 that joins `reduced`: bounds for the exact null vector that has
/// the superbasic part of the stored d.
struct AppendBounds {
    double curvature_lo = std::numeric_limits<double>::quiet_NaN(); ///< of its curvature
    double coupling_hi = std::numeric_limits<double>::infinity();   ///< of the norm of Z'H times it
    double size_hi = std::numeric_limits<double>::infinity(); ///< of |u|, u_i = d_i / unit_i in R
};
/// curvature_lo starts from kappa_lo, the lower bound of d'Hd for the stored d.
/// @throws as direction_residuals.
[[nodiscard]] AppendBounds append_bounds(const ReducedBasis &basis, const ReducedDirection &d,
                                         const DirectionResiduals &r, double kappa_lo, double sigma,
                                         const ReducedNorms &norms);
/// The bound for the enlarged R, u_q = d_q / unit_q being the direction's own coordinate:
///   C = lambda k - c^2,  N = lambda (u_q^2 + b^2) + k + 2 c b,
///   2 C / (N + sqrt(N^2 - 4 u_q^2 C)),   k, c, b the three bounds above,
/// each rounded to its safe side, after powers of two have been taken out so that no square leaves
/// the range before the result does. For an empty R, k / u_q^2. Not defined if lambda is not, if
/// C <= 0, or if something is not finite; the enlarged matrix can then still be positive definite.
/// The result is no better than what went in: from a lambda that is an indication it is one, also
/// if sigma is a proven bound by now. CurvatureBound does not say which it is; the caller keeps it.
[[nodiscard]] CurvatureBound tracked_curvature(const CurvatureBound &lambda, bool reduced_is_empty,
                                               const AppendBounds &append, double u_q);

} // namespace hven::detail::cert

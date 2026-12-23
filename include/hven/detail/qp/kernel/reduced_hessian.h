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
/// @brief A lower bound lambda_lo of the smallest eigenvalue of the reduced Hessian M = Z'HZ.
///
/// The labels are those of the basis layer: j < n is column j of A, n + i the slack of row i, whose
/// column is -e_i. For the basis B and the superbasic labels R, column j of Z is the exact solution
/// of B z_B = -unit_j a_j with unit_j at label j itself and 0 at the other superbasics. Everything
/// is stated for the STORED A, B and H. The two solves a column needs are made elsewhere; their
/// answers z and y are given and may be wrong by any amount: their residuals are part of the bound.
///
/// Order of work for the column of label j, the last of `reduced`:
///   z from B z_B ~ -unit_j a_j;  h_z = H z with its error (hessian_product_with_bound);
///   y from B'y ~ (h_z)_B;  direction_residuals();  reduced_column_error().
/// Then reduced_error_bound() over all columns and bound_smallest_eigenvalue().
///
/// The entries, the bound and the sums of a column depend on the columns up to it alone. While the
/// basis, its sigma, A, H and the units stay as they are, a label that joins at the end of
/// `reduced` needs its own column only, and then the last two steps for the whole matrix.
///
/// THE CALLER ENSURES what is not tested here, because a bound is false without it:
/// - sigma is a lower bound of sigma_min(B); with an estimate in its place the results are
///   indications;
/// - the solutions, the product H z, the residuals, the sums and the norm that are handed over
///   belong to the same basis, the same superbasic labels and the same column;
/// - no column stores a row twice, no label is basic twice, and H stores both triangles.
/// Tested, with an exception: the marks of the basic columns fit the basis, and the direction of a
/// column has exactly its unit at its own label and 0 at every other label that is not basic.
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
    /// By reduced label, a power of two: the unit of its coordinate, a slack's too. Empty: all 1.
    std::span<const double> unit;
};

/// The direction of the last label of `reduced`, with the answers of its solve and its Hessian
/// product.
struct ReducedDirection {
    std::span<const double> z;         ///< by label
    std::span<const double> h_z;       ///< H z as computed, by structural
    std::span<const double> h_z_error; ///< and its error bound
    std::span<const double> y;         ///< by row, B'y ~ (h_z)_B
};

/// The unit in which a label with the diagonal entry `diagonal` of M, formed with the unit 1, is
/// read: the power of two whose square brings the entry into [1/2, 2), so 1 exactly if it is there.
/// From the exponent alone. The exponent of the unit is held within 256, so that the unit, its
/// reciprocal and the product of two are normal numbers. 1 if the entry is not finite or not > 0:
/// no factorization completes then, with or without units.
[[nodiscard]] double reduced_unit(double diagonal);

struct ColumnUnit {
    double unit = 1.0;
    /// The rule gave another unit, and the column does not allow it. `unit` is 1 then.
    bool refused = false;
};
/// Chooses the unit of the label `label` and multiplies its column by it: `z` by label, 1 at the
/// label itself; `h_z` and `h_z_error`, H z and its error bound, by structural; `y` by row. The
/// diagonal entry is formed as in direction_residuals(). With the unit 1 nothing is touched.
///
/// `z` and `h_z` have to be multiplied exactly, because the error bound speaks of the z that H was
/// multiplied with: a unit is refused if an entry of either that is not 0 becomes smaller than the
/// smallest normal number or is not finite, and if one of `y` is not finite. y need not be exact,
/// its residuals are formed from what is stored. The error bound is rounded up and takes no part in
/// the test.
/// @throws std::invalid_argument if sizes do not fit or the label does not exist.
ColumnUnit put_in_units(const SparseColumns &a, Index label, std::span<double> z,
                        std::span<double> h_z, std::span<double> h_z_error, std::span<double> y);

/// What one pass over the columns finds. All but `entry` are upper bounds of magnitudes, the
/// rounding of the pass included; +inf or NaN where one is not finite.
struct DirectionResiduals {
    std::vector<double> entry; ///< unit_i (h_z_i - a_i'y) by reduced label; y_k for the slack of k
    std::vector<double> entry_error; ///< of that, the error of h_z included
    std::vector<double> rho;         ///< |B z_B + unit_j a_j|, by row
    std::vector<double> w;           ///< |B'y - (H z)_B| for the exact H z, by position
    std::vector<double> size;        // work, by row
    std::vector<Index> products;     // work, by row
};
/// @throws std::invalid_argument if sizes do not fit, a label does not exist, the marks of the
/// basic columns do not fit the basis, or the direction is not that of the last label of `reduced`.
void direction_residuals(const ReducedBasis &basis, const ReducedDirection &d,
                         DirectionResiduals &out);

/// g >= 0 with H_BB + g I positive semidefinite: over the rows of the basis' part of H, the largest
/// sum of the magnitudes beside the diagonal less the diagonal entry, rounded up, or 0. So it is 0
/// where the diagonal outweighs its rows by more than the rounding. +inf if an entry or a
/// sum is not finite.
/// @throws std::invalid_argument if sizes do not fit, a label does not exist, the marks of the
/// basic columns do not fit the basis, or the view of H does not fit.
[[nodiscard]] double basic_negative_curvature(const ReducedBasis &basis, SymCsrView h);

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
/// The error of one column and what it is made of. +inf: undefined.
struct ColumnError {
    double bound = std::numeric_limits<double>::infinity(); ///< e_j
    double first = std::numeric_limits<double>::infinity(); ///< its terms without a t
    double w = 0.0;                                         ///< |w_j|
    double t = 0.0; ///< t_j, a bound of the error of z_j at the basic labels
};
/// e_j for column j, after this column has joined the sums:
///   sum_k Y_k rho_k + sum_b Q_b w_b + |entry_error| + T |w| + W t + g T t,   t = |rho| / sigma.
/// The first five terms bound the 2-norm of the errors of the entries i <= j but for one part of
/// them, D'H_BB D for the errors D of the columns of Z at the basic labels. Of that the last one
/// is a bound from below alone: D'H_BB D >= -g |D u|^2 along every u. (With a bound of |H_BB| in
/// the place of g, e_j bounds the 2-norm of all of them.) Without rows it is |entry_error|, and
/// sigma is not read. +inf: undefined, also if sigma is not finite or not > 0. The columns must
/// come in order, each once, after reset().
/// @throws as direction_residuals.
[[nodiscard]] ColumnError reduced_column_error(const ReducedBasis &basis, const ReducedDirection &d,
                                               const DirectionResiduals &r, double sigma,
                                               double negative_curvature, ReducedColumnSums &sums);
/// sqrt(2) |e| for the matrix M_hat mirrored from the entries i <= j: M - M_hat + error I is
/// positive semidefinite. So M is not further BELOW M_hat than this; it can be further above.
[[nodiscard]] double reduced_error_bound(std::span<const ColumnError> columns);
/// The same with other bounds t_j of the errors of the z_j: every e_j is formed anew, in the same
/// order. With those of the columns themselves it is the same number, and it never grows with a
/// smaller one. So with 0 for each it is the least that any bounds can give. Only with rows and a
/// usable sigma.
/// @throws std::invalid_argument unless there is one t for each column.
[[nodiscard]] double reduced_error_bound(std::span<const ColumnError> columns,
                                         std::span<const double> t, double negative_curvature);

/// B by rows: entry p of row k, from start[k] to start[k + 1], is value[p] in the basic column
/// position[p]. -1 for a slack.
struct BasisRows {
    std::vector<Index> start;
    std::vector<Index> position;
    std::vector<double> value;
};
/// @throws as direction_residuals, for the basis.
[[nodiscard]] BasisRows basis_rows(const ReducedBasis &basis);
/// A bound of the error of z at the basic labels that rests on the exact residual of its solve:
/// |rho| / sigma, rounded up, rho = B z + unit a with each entry summed exactly and rounded once.
/// The bound t_j of a column has the rounding of the sums in its rho, and that can be much larger
/// than what is left. `z` is by position, `a` the column of the label by row. `residual` receives
/// rho rounded to nearest, the right side of one more solve. +inf if anything is not finite or
/// sigma is not usable.
/// @throws std::invalid_argument if sizes do not fit.
[[nodiscard]] double solution_error_bound(const BasisRows &rows, std::span<const double> z,
                                          std::span<const double> a, double unit, double sigma,
                                          std::span<double> residual);

/// A lower bound of the smallest eigenvalue. Not defined is not the same as 0.
struct CurvatureBound {
    bool defined = false;
    double value = 0.0; ///< finite and > 0 if defined; to be read only then
};
/// A bound with the units it was formed in, by label, powers of two. Without a bound `unit` is
/// empty. Of a number of another matrix, or in other units, it says nothing.
struct KeptBound {
    CurvatureBound lambda;
    std::vector<double> unit;
};
struct EigenvalueBound {
    CurvatureBound bound;
    /// Proved for the matrix as it is given, before the error is taken off; 0 if none was.
    double shift = 0.0;
    double estimate = 0.0;  ///< of the smallest eigenvalue, no bound; 0 if there is none
    int factorizations = 0; ///< at most 4
};
/// For a symmetric matrix that is nowhere more than `error` below the one whose entries i <= j are
/// matrix[i + j n]: the difference plus error I is positive semidefinite. A Cholesky factorization
/// of the matrix gives an estimate; for 1/2, 1/8 and 1/64 of it as shift, one of the shifted
/// matrix, whose diagonal is lowered further by the bound of the rounding errors of a factorization
/// (Rump, "Verification of positive definiteness", BIT 46 (2006), Theorem 2.3), proves the shift if
/// it completes: every pivot finite and > 0. The bound is the first proven shift less the error.
/// Not defined for n = 0.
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
/// `shift` less another error, rounded down: the bound that the same factorization gives with it.
[[nodiscard]] CurvatureBound shift_less_error(double shift, double error);

} // namespace hven::detail::cert

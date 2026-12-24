// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

#pragma once

#include <limits>
#include <span>
#include <vector>

#include <hven/detail/qp/kernel/fp_outward.h>

/// @file
/// @brief Certified bounds on the inverse of a sparse basis matrix: read from approximate rows of
/// the inverse of its nucleus, followed over the replacement of one column, and carried over to
/// changed data.
///
/// The basis is, up to the order of rows and columns, [[B11, 0], [B21, -I]]: the nucleus B11 holds
/// the structural columns in the rows no basic slack covers, B21 the same columns in the others.
///
/// Every bound is a THEOREM about the stored doubles for ANY finite approximate vectors: how they
/// were computed affects only how tight a bound is. Proofs, in proofs/lean/QpKernelProofs:
///   - the reading: po_l2a_guarded_concrete and band_sigma_up_sound (BandFp) for the two bounds of
///     sigma_min, po_l2a_phi_ordered (PhiConvert) for phi_hi, with the products of a column added
///     in the order in which it stores its entries. The conversion needs
///     sigma_lo <= 1 / ||inverse||_F: a lower bound of sigma_min alone would need the factor k;
///   - the basis from its nucleus: slack_red_neg and nucleusConv_sound (LuCert);
///     slack_red_needs_unit there shows that the slack entries have to be +1 or -1;
///   - one column replaced: stepFix_sound (FrobTrackFpFix), its residuals by rhoHi_ge
///     (MultiplierBound), which also covers the residual by rows as that of the transpose;
///   - changed data: weylBound_sound (WeylFp).
/// They cover executions without an overflow, so every intermediate is tested finite. Every
/// arithmetic step runs in a strict-FP TU under FpEnvGuard. A function may always refuse; it never
/// reports a wrong bound. More than 2^26 - 1 columns are always refused.

namespace hven::detail::cert {

/// A matrix compressed by columns; the storage is the caller's. THE CALLER ENSURES that no column
/// holds two entries for the same row: this is not checked here, and with a repeated entry a bound
/// can be wrong. BasisFactor::reset refuses such a matrix.
struct SparseColumns {
    Index rows = 0;
    std::span<const Index> start; ///< one more entry than there are columns
    std::span<const Index> row;
    std::span<const double> value;
    [[nodiscard]] Index cols() const { return static_cast<Index>(start.size()) - 1; }
};

/// defined => the matrix is nonsingular, 0 < sigma_lo <= sigma_min, and phi_hi >= ||inverse||_F^2.
/// The two are separate results: 1 / sigma_lo^2 is in general no bound of ||inverse||_F^2 (for -I
/// of order m, sigma_lo = 1 and phi_hi = m), so phi_hi is passed on and never computed from
/// sigma_lo.
struct InverseBound {
    bool defined = false;
    double sigma_lo = 0.0;
    double phi_hi = std::numeric_limits<double>::infinity();
};

/// The streamed reading of a square matrix B. Row j of the approximate inverse is passed to the
/// j-th call of add_row and not kept.
class InverseRows {
  public:
    /// Of no matrix: nothing but restart() may be called.
    InverseRows() = default;
    /// @throws std::invalid_argument if the view is inconsistent or not square.
    explicit InverseRows(const SparseColumns &b);
    /// Makes this a new reading, as the constructor does, and keeps the storage. If it throws, only
    /// another restart() may follow.
    void restart(const SparseColumns &b);

    /// False: refused, now and for every later call (an entry or a bound is not finite, or B has a
    /// non-finite entry or too many columns). @throws std::invalid_argument on a wrong size.
    bool add_row(std::span<const double> z);

    /// An upper bound on sigma_min(B) from the rows accepted so far; +inf before the first. It also
    /// bounds sigma_min of the basis B is the nucleus of.
    [[nodiscard]] double sigma_up() const { return sigma_up_; }

    /// The bound after exactly one accepted row per column; undefined otherwise, and for an empty
    /// B. phi_hi is one divided twice by sigma_lo, each time rounded up (po_l2a_phi_ordered in
    /// proofs/lean/QpKernelProofs/PhiConvert.lean).
    [[nodiscard]] InverseBound finish() const;

  private:
    SparseColumns b_;
    Index rows_done_ = 0;
    bool refused_ = false;
    double residual_ = 0.0; // >= the sum of ||B' z_j - e_j||^2
    double inverse_ = 0.0;  // >= the sum of ||z_j||^2
    double sigma_up_ = std::numeric_limits<double>::infinity();
    std::vector<double> r_;
    std::vector<double> e_;
};

/// The bound for the basis from the nucleus's: `coupling` holds the entries of B21 (one value for
/// each place, as in SparseColumns), `slacks` is the number of slack columns. An empty nucleus is
/// written as nucleus_columns = 0 (its bound is then not read); the basis is -I.
[[nodiscard]] InverseBound basis_bound(const InverseBound &nucleus, Index nucleus_columns,
                                       std::span<const double> coupling, Index slacks);

/// The replacement of column `position` of a square B by the sparse column `a`, with approximate
/// solutions formed from B before the replacement.
struct ColumnExchange {
    Index position = 0;
    std::span<const Index> a_row; ///< distinct rows
    std::span<const double> a_value;
    std::span<const double> column; ///< x with B x = a
    std::span<const double> row;    ///< z with B' z = e_position
    std::span<const double> second; ///< u with B u = z
};
/// The bound for the new matrix from `phi_hi` >= ||B^-1||_F^2. Undefined if it cannot be shown that
/// the new matrix is nonsingular. `estimate` is the same recurrence without its error terms,
/// started from the estimate given: an estimate of the squared Frobenius norm of the new inverse,
/// not a bound, and possibly not finite or not positive.
struct ExchangedBound {
    InverseBound bound;
    double estimate = std::numeric_limits<double>::infinity();
};
/// @throws std::invalid_argument on an inconsistent view, size, position or row.
[[nodiscard]] ExchangedBound exchanged_bound(const SparseColumns &b, double phi_hi, double estimate,
                                             const ColumnExchange &e);

/// The bound for `to` from the bound for `from`, a matrix of the same order whose entries, scaled
/// by 2^(row_exponent[i] + column_exponent[k]), are close to those of `to`. Any exponents give a
/// true bound; the right ones give a tight one. The bound itself if the matrices are equal and all
/// exponents zero. Undefined if the difference is too large for the bound, if a scaled entry is not
/// exact, or if an exponent exceeds 400 in size.
/// @throws std::invalid_argument on inconsistent views or sizes.
[[nodiscard]] InverseBound carried_bound(const InverseBound &bound, const SparseColumns &from,
                                         const SparseColumns &to, std::span<const int> row_exponent,
                                         std::span<const int> column_exponent);

} // namespace hven::detail::cert

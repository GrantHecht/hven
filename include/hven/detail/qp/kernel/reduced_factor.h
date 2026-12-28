// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

#pragma once

#include <cstdint>
#include <span>
#include <vector>

#include <hven/detail/qp/kernel/fp_outward.h>
#include <hven/detail/qp/kernel/reduced_hessian.h>

/// @file
/// @brief The Cholesky factor of the reduced Hessian M = Z'HZ over the superbasic labels that the
/// optimality phase moves, kept through the changes of the working set.
///
/// M = R'R with R upper triangular, in the order in which the labels were taken in. The entries of
/// M are those of reduced_hessian.h: column j of Z is the solution of B z_B = -unit_j a_j with
/// unit_j at label j itself and 0 at every other superbasic label. So everything here is in the
/// coordinates of these columns: a solution u of M u = b moves label j by unit_j u_j.
///
/// THE FACTOR SOLVES; IT PROVES NOTHING. That M is positive definite is shown by
/// bound_smallest_eigenvalue() alone, on a matrix with an error bound. What the solves here return
/// carries the rounding of every change since the factor was last made anew, and that of the
/// entries. No bound is given for it, so a caller tests what it uses. Each exchange of the basis
/// adds the error of the rates it was made with; updated() tells whether there was one.
///
/// A PIVOT is a diagonal entry of the matrix that is left when the labels before it have been
/// eliminated: R_jj^2, not R_jj. Every pivot test is written so that a NaN fails it.
///
/// Compiled strict and run under FpEnvGuard, so the factor is the same bit by bit on every
/// platform; no hypot() of a library is called. Work arrays are sized before the guard. Without
/// support for the guard no factor ever stands.

namespace hven::detail::cert {

/// Which superbasic labels a factor can take in, from the entries of M: a partial Cholesky
/// factorization with diagonal interchanges.
///
/// The matrix is never asked for as a whole. The diagonal is needed at once, and then one column
/// for each candidate that next() names. In terms of solves with the basis: one with B for each
/// candidate, and one more with B' for each one taken.
///
///   PartialCholesky p(diagonal, limit);
///   while ((k = p.next()) >= 0) p.take(column k of M);
///
/// Of the candidates left the one with the largest pivot is named, of equal ones the
/// first: give them in increasing order of their labels. It stops when that pivot is not > 0 or not
/// > max(100, n + 1) u tr, at `limit` candidates, and when none is left. u = 2^-53, tr is the sum
/// of the diagonal entries of M over the candidates taken and this one, and n is their number:
/// below that no bound of the smallest eigenvalue can be expected (ReducedFactor::accepts()).
///
/// Given the rounding error of each diagonal entry, the pivot is measured with the candidate's own
/// entry in the place of tr, and has to exceed that error too: the larger of the two is its limit.
/// The one is named whose pivot is the largest part of its entry, and it stops where that fails. So
/// the units of the labels change nothing but by rounding.
///
/// A candidate whose pivot is not finite is refused, and the others go on without it, however it
/// came about: as a diagonal entry, as the entry that replaces it in take(), or by the elimination
/// of another candidate, whose column then has an entry that is too large. No comparison for the
/// largest pivot reads such a value. A column with an entry that is not finite for a candidate
/// still open is refused itself, before anything is formed with it: one such column costs no other
/// candidate.
/// Storage: candidates times candidates taken.
class PartialCholesky {
  public:
    /// `diagonal`: M_kk by candidate.
    /// `error`: of each of them, or empty for the trace. With one that is not finite the candidate
    /// is not taken. @throws std::invalid_argument if limit < 0 or the sizes differ.
    PartialCholesky(std::span<const double> diagonal, Index limit,
                    std::span<const double> error = {});
    /// The candidate with the largest pivot left, or -1: stop() says why. Without a take() in
    /// between the answer is the same.
    [[nodiscard]] Index next() const { return next_; }
    /// The column of M for the candidate that next() has named, by candidate. Its own entry
    /// replaces the one given as diagonal. False: with that entry its pivot fails the test above,
    /// or an entry for a candidate that is neither taken nor refused is not finite.
    /// Then it is not taken and not named again, and the others go on.
    /// @throws std::invalid_argument if the size differs or next() is -1.
    bool take(std::span<const double> column);

    enum class Stop : std::uint8_t {
        kNotYet,
        kNoCandidate, ///< each one is taken or was refused
        kPivot,       ///< the largest pivot left fails the test
        kLimit,       ///< `limit` are taken, and one is left whose pivot would pass
        kUnsupported, ///< no guard for this environment
    };
    [[nodiscard]] Stop stop() const { return stop_; }
    /// The candidates taken, in the order of the factor.
    [[nodiscard]] std::span<const Index> taken() const { return taken_; }

  private:
    friend class ReducedFactor;
    void choose();
    // What the pivot of candidate k, with this diagonal entry, has to exceed.
    [[nodiscard]] double least_pivot(std::size_t k, double diagonal) const;
    std::vector<double> diagonal_;    // as given, by candidate
    std::vector<double> error_;       // of these; empty: measured with the trace
    std::vector<double> pivot_;       // by candidate: what is left of its diagonal entry
    std::vector<double> row_;         // R by rows, each by candidate
    std::vector<std::uint8_t> state_; // by candidate: open, taken, refused
    std::vector<Index> taken_;
    double trace_ = 0.0; // the diagonal entries of those taken
    Index limit_ = 0;
    Index next_ = -1;
    Stop stop_ = Stop::kNotYet;
};

/// The factor with its labels.
///
/// The labels are always those that the calls have left, in order. The factor can be lost: then
/// stands() is false, solve() throws, the changes below go on with the labels alone, and make() is
/// the way back. Whether that is allowed to happen, and what the caller then does, is not decided
/// here.
class ReducedFactor {
  public:
    /// Without a label it stands. @throws std::invalid_argument if capacity < 0.
    explicit ReducedFactor(Index capacity);
    /// Makes this a new one, as the constructor does, and keeps the storage.
    /// @throws std::invalid_argument if capacity < 0; then nothing has changed.
    void restart(Index capacity);

    [[nodiscard]] Index size() const { return static_cast<Index>(labels_.size()); }
    [[nodiscard]] Index capacity() const { return capacity_; }
    [[nodiscard]] bool full() const { return size() == capacity_; }
    [[nodiscard]] bool stands() const { return stands_; }
    /// In the order of the factor, which is that of ReducedBasis::reduced.
    [[nodiscard]] std::span<const Index> labels() const { return labels_; }
    /// -1 if the label is not here.
    [[nodiscard]] Index position(Index label) const;

    /// No label.
    void clear();
    /// What `p` has taken; `label` gives the label of each candidate. The factor stands.
    /// @throws std::invalid_argument if a candidate has no label, two that are taken have the same,
    /// or more are taken than fit.
    void start(const PartialCholesky &p, std::span<const Index> label);
    /// The factor of the matrix whose entries i <= j are matrix[i + j n], n = size(), for the
    /// labels as they are and in their order: the layout and the matrix of
    /// bound_smallest_eigenvalue(). Returns stands(): false if a pivot is not finite or not > 0.
    /// @throws std::invalid_argument if the size differs.
    bool make(std::span<const double> matrix);

    /// A label joins at the end. `column` has its entries of M: with the labels here in order, and
    /// last with itself, as DirectionResiduals::entry has them. Returns stands(): false if the new
    /// pivot is not finite or not > 0; the label has joined all the same. No other pivot test.
    /// @throws std::invalid_argument if the size differs, the label is here, or the factor is full.
    bool append(Index label, std::span<const double> column);

    /// Whether a label may join the labels here without a move: only if a bound of the smallest
    /// eigenvalue can be expected for the enlarged M, which will be formed in units: for the labels
    /// here in those of `kept`, for the new one in reduced_unit(diagonal). `curvature` and
    /// `diagonal` are given without a unit and are multiplied here. With tr the sum of the diagonal
    /// entries, those of the labels here (as the factor has them) and `diagonal`, the label's own,
    /// and n their number, both of these must be > max(100, n + 1) u tr, all in units:
    /// - `curvature`, the label's pivot, i.e. what is left of `diagonal` along the direction
    ///   conjugate to the labels here; it can be a lower bound;
    /// - `kept.lambda`, a lower bound of the smallest eigenvalue of the present M, which is in the
    ///   units of `kept` already; `kept` is not read if there is no label here. False without a
    ///   bound.
    /// The smallest eigenvalue of the enlarged M is at most either of the true numbers, and
    /// bound_smallest_eigenvalue() can show nothing below its own shift, about (n + 1) u tr. That
    /// the test is met does not make the bound certain. Not every label here has passed it: one
    /// that joins where its step has ended is not asked. False if a number that is read is not
    /// finite or there is no guard for this environment.
    /// @throws std::invalid_argument if the factor does not stand, or there is a bound without one
    /// unit for each label here.
    [[nodiscard]] bool accepts(double curvature, const KeptBound &kept, double diagonal) const;

    /// A label joins at the end without its column, and the factor is lost: for a caller that forms
    /// the whole matrix anew before it solves again. @throws std::invalid_argument if the label is
    /// here or the factor is full.
    void join(Index label);

    /// The label at `k` leaves, the basis stays: the row and the column k of M go. Returns
    /// stands(); without a label left it stands, also if it was lost before. @throws
    /// std::invalid_argument if there is no position k.
    bool remove(Index k);

    /// The label at `k` enters the basis and leaves here. `entry`: by label here, that of its
    /// column (B^-1 a_j) at the position of the label that leaves the basis. Then column j of Z
    /// becomes z_j - (entry_j / entry_k) z_k, and the factor becomes that of the new M, to
    /// rounding. Returns stands(): false also if a pivot is not finite or not > 0, or an entry
    /// is not finite; without a label left it stands. @throws std::invalid_argument if there is no
    /// position k or the size differs.
    bool enter_basis(Index k, std::span<const double> entry);
    /// A label that is not here has entered the basis, and no column of Z has changed: the factor
    /// stays, as an updated one.
    void keep_over_exchange() { updated_ = true; }
    /// The factor stands, and the basis was changed since it was made from a matrix.
    [[nodiscard]] bool updated() const { return updated_ && stands_ && !labels_.empty(); }

    /// The labels stay, the factor does not stand any more. To be called when M changes in another
    /// way than above.
    void lose();

    /// b := M^-1 b, by two triangular solves; not tested for overflow. For the Newton direction,
    /// for making a direction conjugate to the labels here, and for the change of a carried one.
    /// @throws std::invalid_argument if the size differs or the factor does not stand.
    void solve(std::span<double> b) const;

    /// R_ij for i <= j, for tests and reports. Only if the factor stands.
    [[nodiscard]] double entry(Index i, Index j) const;

  private:
    void add(Index label);
    std::vector<double> r_; // by columns, packed: R_ij at i + j (j + 1) / 2
    std::vector<double> work_;
    std::vector<Index> labels_;
    Index capacity_ = 0;
    bool stands_ = true;
    bool updated_ = false; // an exchange since the labels were last given a matrix, or none left
};

/// The label at `k` leaves the factor. A bound of the smallest eigenvalue stands, because fewer
/// directions are left, and loses the unit of the label; without a bound nothing is taken from it.
/// Returns as ReducedFactor::remove(). @throws std::invalid_argument, with nothing changed, if
/// there is no position k or the bound has not one unit for each label.
bool remove_label(ReducedFactor &factor, KeptBound &kept, Index k);

/// A label enters the basis: the one at `k`, or for k = -1 one that is not in the factor; `entry`
/// as in ReducedFactor::enter_basis(). The directions that are left when a label of the factor has
/// entered are among the old ones, each with the entry of its own label as before, so a bound
/// stands and loses the unit of the label. If the label comes from elsewhere, M stays only where
/// every entry is exactly 0. These entries are computed: one that is 0 only by rounding keeps a
/// bound that the new matrix may not have. Else it has the curvature along the new label in it,
/// which is not known here: factor and bound are lost. Returns stands(). @throws
/// std::invalid_argument, with nothing changed, if there is no position k, `entry` has another
/// size, or the bound has not one unit for each label.
bool exchange_label(ReducedFactor &factor, KeptBound &kept, Index k, std::span<const double> entry);

} // namespace hven::detail::cert

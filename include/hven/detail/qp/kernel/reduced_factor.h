// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

#pragma once

#include <cstddef>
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
/// carries the rounding of every change since the factor was last started, and that of the
/// entries. No bound is given for it, so a caller tests what it uses. Each exchange of the basis
/// adds the error of the rates it was made with; updated() tells whether there was one.
///
/// A PIVOT is a diagonal entry of the matrix that is left when the labels before it have been
/// eliminated: R_jj^2, not R_jj. THE TEST OF A PIVOT, wherever a label comes in: with it as the
/// k-th label it has to be > max(100, k + 1) u M_jj, M_jj the label's own diagonal entry and
/// u = 2^-53. Below that it can be the rounding of the elimination. The units of the labels change
/// nothing in it but by rounding. It is written so that a NaN fails it.
///
/// Compiled strict and run under FpEnvGuard, so what is computed here is the same bit by bit on
/// every platform; the factor that start_whole() takes over comes from a library and need not be.
/// No hypot() of a library is called. Work arrays are sized before the guard. Without
/// support for the guard no factor ever stands.

namespace hven::detail::cert {

/// The part max(100, order + 1) u of the limit of a pivot, u = 2^-53.
[[nodiscard]] double least_pivot_part(Index order);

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
/// Of the candidates left the one is named whose pivot is the largest part of its diagonal entry,
/// so that rounding grows least; of equal parts, as all are at the start, the one that EqualParts
/// says, and the first of those: give them in increasing order of their labels. It stops when that
/// pivot fails its test, at `limit` candidates, and when none is left. Given the rounding error of
/// each diagonal entry, the pivot has to exceed that too: the larger of the two is its limit.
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
    /// Which one comes first of candidates whose pivots are equal parts of their diagonal entries.
    enum class EqualParts : std::uint8_t {
        kLargestPivot,
        kFirst, ///< in the order given
    };
    /// `diagonal`: M_kk by candidate.
    /// `error`: of each of them, or empty. Where the turn comes to a candidate whose error is
    /// NaN or +infinity, it is not taken and the choice stops; -infinity counts as no error.
    /// @throws std::invalid_argument if limit < 0 or the sizes differ.
    PartialCholesky(std::span<const double> diagonal, Index limit,
                    std::span<const double> error = {},
                    EqualParts equal = EqualParts::kLargestPivot);
    /// The candidate that comes next, or -1: stop() says why. Without a take() in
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
        kPivot,       ///< the pivot that is the largest part of its entry fails the test
        kLimit,       ///< `limit` are taken, and one is left whose pivot would pass
        kUnsupported, ///< no guard for this environment
    };
    [[nodiscard]] Stop stop() const { return stop_; }
    /// The candidates taken, in the order of the factor.
    [[nodiscard]] std::span<const Index> taken() const { return taken_; }

  private:
    friend class ReducedFactor;
    void choose();
    std::vector<double> diagonal_;    // as given, by candidate
    std::vector<double> error_;       // of these, or empty
    std::vector<double> pivot_;       // by candidate: what is left of its diagonal entry
    std::vector<double> row_;         // R by rows, each by candidate
    std::vector<std::uint8_t> state_; // by candidate: open, taken, refused
    std::vector<Index> taken_;
    Index limit_ = 0;
    EqualParts equal_ = EqualParts::kLargestPivot;
    Index next_ = -1;
    Stop stop_ = Stop::kNotYet;
};

/// The factor with its labels.
///
/// The labels are always those that the calls have left, in order. The factor can be lost: then
/// stands() is false, solve() throws, no label joins, the other changes below go on with the labels
/// alone, and start() is the way back. Whether that is allowed to happen, and what the caller then
/// does, is not decided here.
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
    /// The factor whole, as a Cholesky factorization left it. `r` is the upper factor, n x n,
    /// column-major, of which the upper triangle is read; `diagonal` is M_jj by label. Every pivot
    /// r_jj^2 is tested as append() tests one and every entry of the upper triangle has to be
    /// finite. The labels come in increasing order, each once. False: nothing has changed.
    /// @throws std::invalid_argument if a size or the room does not fit, or the labels are not
    /// strictly increasing.
    [[nodiscard]] bool start_whole(std::span<const double> r, std::span<const double> diagonal,
                                   std::span<const Index> label);
    /// A label joins at the end if its pivot passes the test above. `column` has its entries of M:
    /// with the labels here in order, and last with itself, as DirectionResiduals::entry has them.
    /// The pivot is formed and tested before anything changes. False: it failed, or the factor does
    /// not stand; labels and factor are what they were.
    /// @throws std::invalid_argument if the size differs, the label is here, or the factor is full.
    [[nodiscard]] bool append(Index label, std::span<const double> column);

    /// The label at `k` leaves, the basis stays: the row and the column k of M go. Returns
    /// stands(); without a label left it stands, also if it was lost before. @throws
    /// std::invalid_argument if there is no position k.
    bool remove(Index k);

    /// The label at `k` enters the basis and leaves here. `entry`: by label here, that of its
    /// column (B^-1 a_j) at the position of the label that leaves the basis. Then column j of Z
    /// becomes z_j - (entry_j / entry_k) z_k, and the factor becomes that of the new M, to
    /// rounding as long as nothing overflows or underflows on the way. Returns stands(): false also
    /// if a pivot is not finite or not > 0, or an entry is not finite; without a label left it
    /// stands. The test of a pivot is not made. A label that is not here can be appended before
    /// the exchange and taken out here the same way. @throws std::invalid_argument if there is no
    /// position k or the size differs.
    bool enter_basis(Index k, std::span<const double> entry);
    /// A label that is not here has entered the basis; `entry` as above, for the labels here. This
    /// is the way when the factor cannot be extended for it before the exchange. If every one is 0,
    /// no column of Z has changed and the factor stays, as an updated one. These entries are
    /// computed, and one can be 0 by rounding alone. Otherwise the curvature along the new label is
    /// in M, which is not known here, and the factor is lost. Returns stands().
    /// @throws std::invalid_argument if the size differs.
    bool enter_from_outside(std::span<const double> entry);
    /// The factor stands, and the basis was changed since it was started.
    [[nodiscard]] bool updated() const { return updated_ && stands_ && !labels_.empty(); }
    /// The factor stands, and an exchange has changed entries since it was started.
    [[nodiscard]] bool turned() const { return turned_ && stands_ && !labels_.empty(); }

    /// The labels stay, the factor does not stand any more. To be called when M changes in another
    /// way than above.
    void lose();

    /// b := M^-1 b, by two triangular solves; not tested for overflow. For the Newton direction,
    /// for making a direction conjugate to the labels here, and for the change of a carried one.
    /// @throws std::invalid_argument if the size differs or the factor does not stand.
    void solve(std::span<double> b) const;

    /// R_ij for i <= j, for tests and reports. Only if the factor stands.
    [[nodiscard]] double entry(Index i, Index j) const;

    /// The doubles that r_ has room for, for tests and reports.
    [[nodiscard]] std::size_t room() const { return r_.capacity(); }

  private:
    /// r_ with `entries` for new numbers: it grows to just that, without the old ones beside it.
    void make_room(std::size_t entries);

    std::vector<double> r_; // by columns, packed: R_ij at i + j (j + 1) / 2
    std::vector<double> work_;
    std::vector<Index> labels_;
    Index capacity_ = 0;
    bool stands_ = true;
    bool updated_ = false; // an exchange since the factor was last started, or none left
    bool turned_ = false;  // an exchange of entries since the factor was last started, or none left
};

} // namespace hven::detail::cert

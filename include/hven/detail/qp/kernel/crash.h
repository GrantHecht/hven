// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

#pragma once

#include <span>
#include <vector>

#include <hven/detail/qp/kernel/basis_layer.h>

/// @file
/// @brief The first basis of the QP kernel: which labels are basic, nonbasic or superbasic when no
/// complete set of labels is inherited.
///
/// Both choices are functions of the data and the label order alone. Neither prevents cycling, and
/// neither is a statement about conditioning. Labels as in basis_layer.h; the matrix is the scaled
/// one the kernel works with.

namespace hven::detail::kernel {

using basis::Index;
using basis::LabelState;
using basis::NonbasicSide;

/// A start column must have an entry in its row of at least this fraction of its largest one.
inline constexpr double kCrashTolerance = 0.1;

/// A state and a side for each of the n + m labels; `side` has a meaning where the state is
/// kNonbasic.
struct StartingLabels {
    std::vector<LabelState> state;
    std::vector<NonbasicSide> side;
};

/// The storage of both choices below, for a caller that makes more than one. Each writes anew what
/// it reads, so that nothing is left of the one before.
struct CrashWork {
    basis::BasisFactor factor;
    StartingLabels labels; ///< seeded_crash() returns this storage: give it back after use
    std::vector<char> uncovered;
    std::vector<std::vector<Index>> columns_of; ///< perhaps of more rows than the matrix has
    std::vector<Index> open;
    std::vector<double> largest;
    std::vector<Index> singles;
    std::vector<Index> restricted_row;
    std::vector<Index> rows;
    std::vector<Index> offered;
    std::vector<Index> start;
    std::vector<Index> index;
    std::vector<double> value;
    std::vector<char> chosen;
};

/// The triangular crash, written to `out`. The slacks of inequality rows are basic. For the
/// equality rows: a structural that is not fixed is a candidate while it has exactly one nonzero in
/// the equality rows not yet covered, of at least kCrashTolerance times the largest magnitude in
/// its column. The candidate of smallest label becomes basic in place of that row's slack, and the
/// candidates are determined anew, until there is none. Every other structural is nonbasic if x
/// puts it exactly on a finite bound, superbasic otherwise.
/// @throws std::invalid_argument on inconsistent sizes.
void cold_crash(const basis::MatrixView &a, const basis::LabelBox &box, std::span<const double> x,
                CrashWork &work, StartingLabels &out);

/// The crash from a guess of the active constraints. A nonbasic label of `seed` is a structural to
/// hold at a bound or a row to work with; every other state in it is ignored. One rank-revealing
/// factorization of the structurals that are neither held nor fixed, restricted to these rows,
/// chooses the basic ones; a row it finds no pivot for keeps its slack basic. Slacks of all other
/// rows are basic. Structurals that are neither held nor chosen are placed as in cold_crash.
///
/// Without a factorization no structural is chosen: every row starts with a basic slack, and the
/// held structurals stay held.
///
/// The factorization is made on `work.factor`, which is started anew with `options` first: only its
/// storage is used. `seed` is not `work.labels`.
struct SeededCrash {
    StartingLabels labels;
    /// The factorization overflowed or ran out of storage.
    bool failed = false;
    /// The status of a factorization that ended in any other way, kNone otherwise.
    basis::BasisReason reason = basis::BasisReason::kNone;
    Index rows_released = 0; ///< rows of the guess that do not work at the start
};
/// @throws std::invalid_argument on inconsistent sizes.
[[nodiscard]] SeededCrash seeded_crash(const basis::MatrixView &a, const basis::LabelBox &box,
                                       std::span<const double> x, const StartingLabels &seed,
                                       const basis::BasisOptions &options, CrashWork &work);

} // namespace hven::detail::kernel

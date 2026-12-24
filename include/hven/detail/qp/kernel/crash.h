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

/// The triangular crash. The slacks of inequality rows are basic. For the equality rows: a
/// structural that is not fixed is a candidate while it has exactly one nonzero in the equality
/// rows not yet covered, of at least kCrashTolerance times the largest magnitude in its column. The
/// candidate of smallest label becomes basic in place of that row's slack, and the candidates are
/// determined anew, until there is none. Every other structural is nonbasic if x puts it exactly on
/// a finite bound, superbasic otherwise.
/// @throws std::invalid_argument on inconsistent sizes.
[[nodiscard]] StartingLabels cold_crash(const basis::MatrixView &a, const basis::LabelBox &box,
                                        std::span<const double> x);

/// The crash from a guess of the active constraints. A nonbasic label of `seed` is a structural to
/// hold at a bound or a row to work with; every other state in it is ignored. One rank-revealing
/// factorization of the structurals that are neither held nor fixed, restricted to these rows,
/// chooses the basic ones; a row it finds no pivot for keeps its slack basic. Slacks of all other
/// rows are basic. Structurals that are neither held nor chosen are placed as in cold_crash.
///
/// Without a factorization no structural is chosen: every row starts with a basic slack, and the
/// held structurals stay held.
///
/// The factorization is made on `factor`, which is started anew with `options` first: only its
/// storage is used.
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
                                       const basis::BasisOptions &options,
                                       basis::BasisFactor &factor);

} // namespace hven::detail::kernel

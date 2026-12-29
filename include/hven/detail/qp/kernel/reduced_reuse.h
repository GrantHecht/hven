// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <vector>

#include <hven/detail/qp/kernel/reduced_hessian_run.h>

/// @file
/// @brief The solutions for the columns of the reduced Hessian, kept while the factors of the basis
/// stay as they are.
///
/// Equal factors give equal solutions, bit for bit, so a column that has been solved for once need
/// not be solved for again. What a run returns is the same with this object and without it.
///
/// One object belongs to one solve of the kernel, to one A and one H, and must not outlive it: the
/// numbers it compares do not tell two problems apart.

namespace hven::detail::kernel {

class ReducedReuse {
  public:
    /// Kept solutions together: 2 MB. A column that finds no room is solved for each time.
    static constexpr std::size_t kMostNumbers = std::size_t{1} << 18;

    /// Before the solves of a column or a run: with what factors they begin. Without an answer the
    /// solver does not tell its factors apart, and nothing is kept. Without rows there are none,
    /// and all are equal.
    using Mark = std::optional<FactorState>;
    [[nodiscard]] static Mark mark(Index rows, const BasisSolver &solver) {
        return rows == 0 ? Mark(FactorState{}) : solver.factors();
    }

    /// Writes z, H z and its error of `label` as start_reduced_column() leaves them, and credits
    /// the solves, whose number it returns. Nothing: they are not here, and `column` is as it was.
    std::optional<Index> start(const cert::SparseColumns &a, Index label, BasisSolver &solver,
                               ReducedColumn &column);
    /// The same for y, as solve_reduced_column() leaves it after the start of the same label.
    std::optional<Index> finish(const cert::SparseColumns &a, Index label, BasisSolver &solver,
                                ReducedColumn &column);
    /// Take these over after `solves` solves: the first unless the factors have changed since
    /// `before`, y if the first is here, which a change has dropped.
    void keep_start(const cert::SparseColumns &a, Index label, const BasisSolver &solver,
                    const Mark &before, Index solves, const ReducedColumn &column);
    void keep_finish(const cert::SparseColumns &a, Index label, const BasisSolver &solver,
                     Index solves, const ReducedColumn &column);
    /// Room for a whole reduced Hessian formed at once: n x n, column-major. Nothing else uses it.
    std::span<double> whole(Index n) {
        whole_.resize(static_cast<std::size_t>(n) * static_cast<std::size_t>(n));
        return {whole_.data(), whole_.size()};
    }

  private:
    struct Kept {
        Index label;
        Index solves;   // for z
        Index solves_y; // for y, or -1 without it
    };
    // Drops everything if the factors are not those it was formed with. False: they cannot be told
    // apart.
    bool current(Index rows, const BasisSolver &solver);
    // Its position, or the number of those kept.
    [[nodiscard]] std::size_t find(Index label) const;

    FactorState at_;
    std::vector<Kept> kept_;
    std::vector<double> numbers_; // of each: z, H z by structural, its error, y
    std::vector<double> whole_;   // a whole Hessian formed at once (whole())
};

/// What the solutions of a column have cost.
struct ColumnCost {
    bool made = false; ///< a solve or a product with H
    Index solves = 0;  ///< made or credited
};
/// start_reduced_column() and solve_reduced_column(), or what `kept` has of them; it takes over
/// what it has not. Without it they are these two.
[[nodiscard]] ReducedReason start_kept_column(const cert::ReducedBasis &basis,
                                              const cert::CheckedHessian &h,
                                              const BasicLabels &began, BasisSolver &solver,
                                              ReducedReuse *kept, ReducedColumn &column,
                                              ColumnCost &cost);
[[nodiscard]] ReducedReason solve_kept_column(const cert::ReducedBasis &basis,
                                              const BasicLabels &began, BasisSolver &solver,
                                              ReducedReuse *kept, ReducedColumn &column,
                                              ColumnCost &cost);

} // namespace hven::detail::kernel

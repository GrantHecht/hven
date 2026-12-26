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
/// @brief What the runs over the reduced Hessian keep for each other while the factors of the basis
/// stay as they are.
///
/// Equal factors give equal solutions, bit for bit, so a column that has been solved for once need
/// not be solved for again, and a run over the labels of an earlier one and one more has only the
/// last column to form. What a run returns is the same with this object and without it.
///
/// One object belongs to one solve of the kernel, to one A and one H, and must not outlive it: the
/// numbers it compares do not tell two problems apart.

namespace hven::detail::kernel {

class ReducedReuse {
  public:
    /// Kept solutions together: 2 MB. A column that finds no room is solved for each time.
    static constexpr std::size_t kMostNumbers = std::size_t{1} << 18;
    /// A run over fewer labels is not kept: that would cost more than its residuals do.
    static constexpr std::size_t kLeastLabels = 4;

    /// Before the solves of a column or a run: with what factors they begin. Without an answer the
    /// solver does not tell its factors apart, and nothing is kept. Without rows there are none,
    /// and all are equal.
    using Mark = std::optional<FactorState>;
    [[nodiscard]] static Mark mark(Index rows, const BasisSolver &solver) {
        return rows == 0 ? Mark(FactorState{}) : solver.factors();
    }

    // ---- solutions, by label -----------------------------------------------------------------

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

    // ---- the last run ------------------------------------------------------------------------

    /// The columns of a run, in the units of their labels.
    struct Run {
        std::vector<Index> labels;
        std::vector<double> unit;
        std::vector<std::uint8_t> refused; ///< cert::ColumnUnit::refused
        std::vector<Index> solves;         ///< that each column took
        std::vector<double> bound;         ///< reduced_column_bound()
        std::vector<double> matrix;        ///< entry i + j stride
        std::size_t stride = 0;
        cert::ReducedColumnSums sums;   ///< over all of them
        cert::ReducedColumnSums before; ///< without the last one, if `has_before`
        bool has_before = false;
        BasisSigma sigma; ///< of the bounds

        void clear();
    };
    /// Takes the run out of here, cut to the columns that a run over `reduced` begins with: all of
    /// them, all but the last, or none, and at most `most`. Until it is put back nothing is kept,
    /// so that a run that ends early, or by an exception, leaves nothing half done.
    [[nodiscard]] Run take_run(Index rows, std::span<const Index> reduced, std::size_t most,
                               const BasisSigma &sigma, const BasisSolver &solver);
    /// Unless the factors have changed since `before`.
    void put_back(Index rows, Run &&run, const Mark &before, const BasisSolver &solver);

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
    Run run_;
};

/// What the solutions of a column have cost.
struct ColumnCost {
    bool made = false; ///< a solve or a product with H
    Index solves = 0;  ///< made or credited
};
/// start_reduced_column() and solve_reduced_column(), or what `kept` has of them; it takes over
/// what it has not. Without it they are these two.
[[nodiscard]] ReducedReason start_kept_column(const cert::ReducedBasis &basis, cert::SymCsrView h,
                                              const BasicLabels &began, BasisSolver &solver,
                                              ReducedReuse *kept, ReducedColumn &column,
                                              ColumnCost &cost);
[[nodiscard]] ReducedReason solve_kept_column(const cert::ReducedBasis &basis,
                                              const BasicLabels &began, BasisSolver &solver,
                                              ReducedReuse *kept, ReducedColumn &column,
                                              ColumnCost &cost);

} // namespace hven::detail::kernel

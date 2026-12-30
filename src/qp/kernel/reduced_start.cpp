// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// reduced_start.cpp -- detail/qp/kernel/reduced_start.h. Ordinary flags: the choice of the labels
// and their columns come from the strict library, and no bound depends on what is formed here.

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <stdexcept>
#include <utility>
#include <vector>

#include <hven/detail/linear/dense_cholesky.h>
#include <hven/detail/qp/kernel/basis_factor_seam.h>
#include <hven/detail/qp/kernel/fp_outward.h>
#include <hven/detail/qp/kernel/low_rank.h>
#include <hven/detail/qp/kernel/reduced_reuse.h>
#include <hven/detail/qp/kernel/reduced_reuse_seam.h>
#include <hven/detail/qp/kernel/reduced_start.h>

#include "build_mode.h"

namespace hven::detail::kernel {

namespace {

constexpr double kNaN = std::numeric_limits<double>::quiet_NaN();
constexpr double kEntryRounding = 10.0 * 0x1p-53;     // reduced_start.h
constexpr std::size_t kMostStartEntries = 13'500'000; // 108 MB: 3 k^2 / 2 doubles for k = 3000

std::size_t at(Index i) { return static_cast<std::size_t>(i); }

#ifdef HVEN_TESTING
// As the runs are compared (reduced_reuse_seam.h).
void compare_with_solved(const cert::ReducedBasis &basis, const cert::CheckedHessian &h,
                         const BasicLabels &began, BasisSolver &solver,
                         const ReducedColumn &column) {
    using Seam = testing::ReducedReuseSeam;
    if (!Seam::compares || testing::BasisFactorSeam::on_solve) {
        return;
    }
    const Index rows = basis.a.rows;
    const Index made = rows > 0 ? solver.solves_made() : 0;
    ReducedColumn again;
    const ReducedReason why = start_reduced_column(basis, h, began, solver, again);
    if (rows > 0) {
        solver.credit(made - solver.solves_made());
    }
    const auto same = [](const std::vector<double> &a, const std::vector<double> &b) {
        return std::equal(a.begin(), a.end(), b.begin(), b.end(), [](double x, double y) {
            return std::bit_cast<std::uint64_t>(x) == std::bit_cast<std::uint64_t>(y);
        });
    };
    ++Seam::compared;
    if (why != ReducedReason::kNone || !same(column.z, again.z) || !same(column.h_z, again.h_z) ||
        !same(column.h_z_error, again.h_z_error)) {
        throw std::logic_error("first reduced factor: a column that was kept is another one");
    }
}
#endif

// After start_kept_column() for the last label of `basis`, as it.
ReducedReason finish_kept_column(const cert::ReducedBasis &basis, const BasicLabels &began,
                                 BasisSolver &solver, ReducedReuse *kept, ReducedColumn &column,
                                 ColumnCost &cost, bool bounds) {
    const ReducedReason why = solve_kept_column(basis, began, solver, kept, column, cost);
    return why == ReducedReason::kNone ? finish_reduced_column(basis, column, bounds) : why;
}

} // namespace

ReducedEntries reduced_entries(const cert::SparseColumns &a, const cert::CheckedHessian &h,
                               std::span<const Index> labels, BasisSolver &solver,
                               ReducedReuse *kept) {
#ifdef HVEN_TESTING
    if (testing::ReducedReuseSeam::off) {
        kept = nullptr;
    }
#endif
    check_reduced_input(a, h, labels);
    const BasicLabels began = basic_labels(a, labels, solver);
    const cert::ReducedBasis basis{
        a, began.labels, std::span(began.marks).first(at(a.cols())), labels, {}};
    ReducedColumn column;
    ColumnCost cost;
    ReducedReason why = start_kept_column(basis, h, began, solver, kept, column, cost);
    if (why == ReducedReason::kNone) {
        why = finish_kept_column(basis, began, solver, kept, column, cost, false);
    }
    return {why, cost.made, std::move(column.residuals.entry)};
}

Index start_limit(Index capacity, std::size_t candidates) {
    if (candidates == 0 || capacity <= 0) {
        return capacity;
    }
    const std::size_t entries =
#ifdef HVEN_TESTING
        testing::ReducedReuseSeam::start_entries != 0 ? testing::ReducedReuseSeam::start_entries
                                                      : kMostStartEntries;
#else
        kMostStartEntries;
#endif
    const std::size_t room = entries / candidates;
    return room < at(capacity) ? static_cast<Index>(room) : capacity;
}

ReducedStart start_reduced_factor(const cert::SparseColumns &a, const cert::CheckedHessian &h,
                                  std::span<const Index> candidates, BasisSolver &solver,
                                  cert::ReducedFactor &factor, ReducedReuse *kept,
                                  std::optional<double> condition, bool at_once, int threads) {
#ifdef HVEN_TESTING
    if (testing::ReducedReuseSeam::off) {
        kept = nullptr;
    }
#endif
    check_reduced_input(a, h, candidates);
    if (!std::is_sorted(candidates.begin(), candidates.end())) {
        throw std::invalid_argument("reduced factor: the candidates are not in order");
    }
    ReducedStart out;
    if (!cert::FpEnvGuard::supported()) {
        out.reason = ReducedReason::kUnsupported;
        return out;
    }
    const std::size_t count = candidates.size();
    const BasicLabels began = basic_labels(a, candidates, solver);
    const auto basis = [&](std::span<const Index> labels) {
        return cert::ReducedBasis{
            a, began.labels, std::span(began.marks).first(at(a.cols())), labels, {}};
    };
    ReducedColumn column;
    // z and H z of candidate k. True: go on, `finite` says whether they can be used.
    const auto form = [&](std::size_t k, bool &finite) {
        ++out.columns;
        ColumnCost cost;
        const ReducedReason why = start_kept_column(basis(candidates.subspan(k, 1)), h, began,
                                                    solver, kept, column, cost);
        out.formed += cost.made ? 1 : 0;
#ifdef HVEN_TESTING
        if (!cost.made) {
            compare_with_solved(basis(candidates.subspan(k, 1)), h, began, solver, column);
        }
#endif
        finite = why == ReducedReason::kNone;
        if (finite || why == ReducedReason::kNotFinite) {
            return true;
        }
        out.reason = why;
        out.label = candidates[k];
        return false;
    };

    const cert::SymCsrView view = h.view();
    const bool has_entry =
        (view.n > 0 && view.outer[view.n] > 0) || view.low_rank.p + view.low_rank.q > 0;
    std::vector<double> diagonal(count, 0.0);
    std::vector<double> error(condition ? count : 0, 0.0); // of these
    // Tried when the caller wants the factor at once and every candidate fits: the whole
    // matrix is formed and factored at once. True: `out` is the answer, also where a solve with
    // the basis failed. False: it was refused, and the way below begins with the first candidate.
    const auto try_whole_factor = [&]() -> bool {
        std::vector<double> matrix(count * count);
        std::vector<double> whole_diagonal(count);
        bool usable = true;
        for (std::size_t k = 0; k < count; ++k) {
            bool finite = false;
            if (!form(k, finite)) {
                return true;
            }
            if (!finite) {
                usable = false;
                break;
            }
            ColumnCost cost;
            const ReducedReason why = finish_kept_column(basis(candidates.first(k + 1)), began,
                                                         solver, kept, column, cost, false);
            if (why != ReducedReason::kNone) {
                if (why == ReducedReason::kNotFinite) {
                    usable = false;
                    break;
                }
                out.reason = why;
                out.label = candidates[k];
                return true;
            }
            const std::vector<double> &found = column.residuals.entry;
            for (std::size_t i = 0; i <= k; ++i) {
                matrix[i + k * count] = found[i];
            }
            whole_diagonal[k] = found[k];
        }
#ifdef HVEN_TESTING
        if (testing::ReducedReuseSeam::refuse_whole) {
            usable = false;
        }
#endif
        if (usable) {
            Eigen::Map<hven::Mat> dense(matrix.data(), static_cast<Index>(count),
                                        static_cast<Index>(count));
            const int info = hven::linear::dense_cholesky(dense, threads);
            if (info == 0 && factor.start_whole(matrix, whole_diagonal, candidates)) {
                out.stop = cert::PartialCholesky::Stop::kNoCandidate;
                out.whole = true;
                return true;
            }
        }
        out.whole_refused = true;
        return false;
    };
    if (at_once && !condition && has_entry && count >= 1 && at(count) <= at(factor.capacity()) &&
        try_whole_factor()) {
        return out;
    }
    if (has_entry) {
        double sparse_unit = 0.0;
        if (condition) {
            for (Index t = 0; t < view.outer[view.n]; ++t) {
                sparse_unit += std::fabs(view.values[t]);
            }
        }
        for (std::size_t k = 0; k < count; ++k) {
            bool finite = false;
            if (!form(k, finite)) {
                return out;
            }
            for (std::size_t j = 0; finite && j < column.z.size(); ++j) {
                diagonal[k] = std::fma(column.z[j], column.h_z[j], diagonal[k]);
            }
            diagonal[k] = finite ? diagonal[k] : kNaN;
            if (condition) {
                double largest = 0.0;
                for (const double v : column.z) {
                    largest = std::max(largest, std::fabs(v));
                }
                double unit = sparse_unit; // of `error`, for a z with the largest entry 1
                if (!cert::low_rank_empty(view.low_rank)) {
                    unit += cert::low_rank_active_entries(view.low_rank, column.z);
                }
                unit *= kEntryRounding * *condition;
                error[k] = unit * largest * largest;
            }
        }
    }
    // `error` does not shrink with the diagonal entry: the largest first would always leave the
    // small one of two nearly dependent labels to fail it. The first can be either.
    using Equal = cert::PartialCholesky::EqualParts;
    // Labels the limit leaves out are held as if there were no room and can join one by one later,
    // where only the triangle grows. With a condition a point is judged, and a part of the labels
    // would say nothing about it. start_limit() is for the first choice of labels; a factor formed
    // anew still has its labels, and keeps them all: the limit is at least size().
    const Index most = condition ? factor.capacity()
                                 : std::max(start_limit(factor.capacity(), count), factor.size());
    cert::PartialCholesky choice(diagonal, most, error,
                                 condition ? Equal::kFirst : Equal::kLargestPivot);
    std::vector<Index> labels; // the candidates, the one of the column last
    std::vector<double> entries(count);
    while (choice.next() >= 0) {
        const std::size_t k = at(choice.next());
        bool finite = false;
        if (!form(k, finite)) {
            return out;
        }
        std::fill(entries.begin(), entries.end(), kNaN); // refused, if it is not finite
        if (finite) {
            labels.assign(candidates.begin(), candidates.end());
            std::rotate(labels.begin() + static_cast<std::ptrdiff_t>(k),
                        labels.begin() + static_cast<std::ptrdiff_t>(k) + 1, labels.end());
            ColumnCost cost;
            const ReducedReason why = finish_kept_column(basis(labels), began, solver, kept, column,
                                                         cost, condition.has_value());
            if (why != ReducedReason::kNone && why != ReducedReason::kNotFinite) {
                out.reason = why;
                out.label = candidates[k];
                return out;
            }
            const std::vector<double> &found = column.residuals.entry;
            std::copy(found.begin(), found.end(), entries.begin());
            std::rotate(entries.begin() + static_cast<std::ptrdiff_t>(k), entries.end() - 1,
                        entries.end());
        }
        (void)choice.take(entries); // an entry that is not finite counts only where it matters
    }
    out.stop = choice.stop();
    factor.start(choice, candidates);
    return out;
}

} // namespace hven::detail::kernel

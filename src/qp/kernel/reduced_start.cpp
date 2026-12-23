// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// reduced_start.cpp -- detail/qp/kernel/reduced_start.h. Ordinary flags: the choice of the labels
// and their columns come from the strict library, and no bound depends on what is formed here.

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <limits>
#include <stdexcept>
#include <vector>

#include <hven/detail/qp/kernel/fp_outward.h>
#include <hven/detail/qp/kernel/reduced_start.h>

#include "build_mode.h"

namespace hven::detail::kernel {

namespace {

constexpr double kNaN = std::numeric_limits<double>::quiet_NaN();

std::size_t at(Index i) { return static_cast<std::size_t>(i); }

} // namespace

ReducedStart start_reduced_factor(const cert::SparseColumns &a, cert::SymCsrView h,
                                  std::span<const Index> candidates, BasisSolver &solver,
                                  cert::ReducedFactor &factor) {
    check_reduced_input(a, h, candidates);
    if (!std::is_sorted(candidates.begin(), candidates.end())) {
        throw std::invalid_argument("first reduced factor: the candidates are not in order");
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
        const ReducedReason why =
            start_reduced_column(basis(candidates.subspan(k, 1)), h, began, solver, column);
        finite = why == ReducedReason::kNone;
        if (finite || why == ReducedReason::kNotFinite) {
            return true;
        }
        out.reason = why;
        out.label = candidates[k];
        return false;
    };

    std::vector<double> diagonal(count, 0.0);
    if (h.n > 0 && h.outer[h.n] > 0) {
        for (std::size_t k = 0; k < count; ++k) {
            bool finite = false;
            if (!form(k, finite)) {
                return out;
            }
            for (std::size_t j = 0; finite && j < column.z.size(); ++j) {
                diagonal[k] = std::fma(column.z[j], column.h_z[j], diagonal[k]);
            }
            diagonal[k] = finite ? diagonal[k] : kNaN;
        }
    }
    cert::PartialCholesky choice(diagonal, factor.capacity());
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
            ReducedReason why = solve_reduced_column(basis(labels), began, solver, column);
            if (why == ReducedReason::kNone) {
                why = finish_reduced_column(basis(labels), column);
            }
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

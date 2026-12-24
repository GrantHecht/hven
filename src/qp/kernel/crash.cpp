// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// crash.cpp -- the QP kernel's first basis (detail/qp/kernel/crash.h). Compiled under the target's
// ordinary flags: comparisons of stored numbers and one rank-revealing factorization.

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <functional>
#include <stdexcept>
#include <utility>

#include <fmt/format.h>

#include <hven/detail/qp/kernel/crash.h>

#include "build_mode.h"

namespace hven::detail::kernel {

namespace {

std::size_t at(Index i) { return static_cast<std::size_t>(i); }

void check(const basis::MatrixView &a, const basis::LabelBox &box, std::span<const double> x,
           const char *where) {
    const Index total = a.rows + a.cols;
    if (a.rows < 0 || a.cols < 0 || static_cast<Index>(a.col_start.size()) != a.cols + 1 ||
        static_cast<Index>(box.lower.size()) != total ||
        static_cast<Index>(box.upper.size()) != total || static_cast<Index>(x.size()) != a.cols) {
        throw std::invalid_argument(
            fmt::format("{}: {} column starts, {} lower and {} upper bounds and {} values for a "
                        "{} x {} matrix",
                        where, a.col_start.size(), box.lower.size(), box.upper.size(), x.size(),
                        a.rows, a.cols));
    }
}

bool fixed(const basis::LabelBox &box, Index l) { return box.lower[at(l)] == box.upper[at(l)]; }

// A structural that is not basic. x is finite, so equality with a bound means a finite bound.
void place(StartingLabels &s, const basis::LabelBox &box, Index j, double x) {
    if (x == box.lower[at(j)]) {
        s.state[at(j)] = LabelState::kNonbasic;
        s.side[at(j)] = NonbasicSide::kLower;
    } else if (x == box.upper[at(j)]) {
        s.state[at(j)] = LabelState::kNonbasic;
        s.side[at(j)] = NonbasicSide::kUpper;
    } else {
        s.state[at(j)] = LabelState::kSuperbasic;
    }
}

void slack_labels(Index total, StartingLabels &out) {
    out.state.assign(at(total), LabelState::kBasic);
    out.side.assign(at(total), NonbasicSide::kLower);
}

} // namespace

void cold_crash(const basis::MatrixView &a, const basis::LabelBox &box, std::span<const double> x,
                CrashWork &work, StartingLabels &out) {
    check(a, box, x, "cold_crash");
    slack_labels(a.rows + a.cols, out);

    // The rows' entries, for the uncovered equality rows only.
    std::vector<char> &uncovered = work.uncovered;
    uncovered.assign(at(a.rows), 0);
    for (Index i = 0; i < a.rows; ++i) {
        uncovered[at(i)] = fixed(box, a.cols + i) ? 1 : 0;
    }
    std::vector<std::vector<Index>> &columns_of = work.columns_of;
    for (std::vector<Index> &columns : columns_of) {
        columns.clear();
    }
    if (columns_of.size() < at(a.rows)) {
        columns_of.resize(at(a.rows));
    }
    std::vector<Index> &open = work.open; // nonzeros in uncovered rows
    open.assign(at(a.cols), 0);
    std::vector<double> &largest = work.largest;
    largest.assign(at(a.cols), 0.0);
    for (Index j = 0; j < a.cols; ++j) {
        if (fixed(box, j)) {
            continue; // never a candidate: open stays 0
        }
        for (Index t = a.col_start[at(j)]; t < a.col_start[at(j) + 1]; ++t) {
            const double v = std::abs(a.values[at(t)]);
            const Index i = a.row_index[at(t)];
            largest[at(j)] = std::max(largest[at(j)], v);
            if (v != 0.0 && uncovered[at(i)] != 0) {
                ++open[at(j)];
                columns_of[at(i)].push_back(j);
            }
        }
    }
    // The row of the only open entry, -1 if the entry is too small.
    const auto pivot_row = [&](Index j) -> Index {
        for (Index t = a.col_start[at(j)]; t < a.col_start[at(j) + 1]; ++t) {
            const double v = std::abs(a.values[at(t)]);
            const Index i = a.row_index[at(t)];
            if (v != 0.0 && uncovered[at(i)] != 0) {
                return v >= kCrashTolerance * largest[at(j)] ? i : -1;
            }
        }
        return -1;
    };

    // Columns with one open entry, smallest label first. A column is in the queue at most once: its
    // count reaches 1 once. A count that has fallen to 0 since is seen when the column is taken.
    std::vector<Index> &singles = work.singles; // a heap, the smallest first
    singles.clear();
    const auto push = [&singles](Index j) {
        singles.push_back(j);
        std::push_heap(singles.begin(), singles.end(), std::greater<>{});
    };
    for (Index j = 0; j < a.cols; ++j) {
        if (open[at(j)] == 1) {
            push(j);
        }
    }
    while (!singles.empty()) {
        std::pop_heap(singles.begin(), singles.end(), std::greater<>{});
        const Index j = singles.back();
        singles.pop_back();
        const Index i = open[at(j)] == 1 ? pivot_row(j) : -1;
        if (i < 0) {
            continue;
        }
        out.state[at(a.cols + i)] = LabelState::kNonbasic;
        uncovered[at(i)] = 0;
        for (const Index other : columns_of[at(i)]) {
            if (--open[at(other)] == 1) {
                push(other);
            }
        }
        // j has no open entry left; the mark tells it from the columns still to be placed.
        open[at(j)] = -1;
    }
    for (Index j = 0; j < a.cols; ++j) {
        if (open[at(j)] != -1) {
            place(out, box, j, x[at(j)]);
        }
    }
}

SeededCrash seeded_crash(const basis::MatrixView &a, const basis::LabelBox &box,
                         std::span<const double> x, const StartingLabels &seed,
                         const basis::BasisOptions &options, CrashWork &work) {
    check(a, box, x, "seeded_crash");
    const Index total = a.rows + a.cols;
    if (static_cast<Index>(seed.state.size()) != total ||
        static_cast<Index>(seed.side.size()) != total) {
        throw std::invalid_argument(
            fmt::format("seeded_crash: {} states and {} sides for {} labels", seed.state.size(),
                        seed.side.size(), total));
    }
    SeededCrash out;
    slack_labels(total, work.labels);
    out.labels = std::move(work.labels);
    const auto held = [&](Index l) { return seed.state[at(l)] == LabelState::kNonbasic; };

    std::vector<Index> &restricted_row = work.restricted_row; // row -> row of the restricted matrix
    restricted_row.assign(at(a.rows), -1);
    std::vector<Index> &rows = work.rows;
    rows.clear();
    for (Index i = 0; i < a.rows; ++i) {
        if (held(a.cols + i)) {
            restricted_row[at(i)] = static_cast<Index>(rows.size());
            rows.push_back(i);
        }
    }
    std::vector<Index> &offered = work.offered;
    offered.clear();
    std::vector<Index> &start = work.start;
    start.assign(1, 0);
    std::vector<Index> &index = work.index;
    index.clear();
    std::vector<double> &value = work.value;
    value.clear();
    for (Index j = 0; j < a.cols; ++j) {
        if (held(j) || fixed(box, j)) {
            continue;
        }
        const std::size_t before = index.size();
        for (Index t = a.col_start[at(j)]; t < a.col_start[at(j) + 1]; ++t) {
            const Index r = restricted_row[at(a.row_index[at(t)])];
            if (r >= 0 && a.values[at(t)] != 0.0) {
                index.push_back(r);
                value.push_back(a.values[at(t)]);
            }
        }
        if (index.size() != before) {
            offered.push_back(j);
            start.push_back(static_cast<Index>(index.size()));
        }
    }

    std::vector<char> &chosen = work.chosen;
    chosen.assign(at(a.cols), 0);
    if (!offered.empty()) {
        work.factor.restart(options);
        const basis::PivotSelection s = work.factor.select_pivots(
            basis::MatrixView{static_cast<Index>(rows.size()), static_cast<Index>(offered.size()),
                              start, index, value});
        out.failed = s.inconclusive || s.reason == basis::BasisReason::kLuOutOfStorage;
        out.reason = out.failed ? basis::BasisReason::kNone : s.reason;
        // Nothing is pivoted if the factorization overflowed or ended with a reason.
        for (const basis::PivotSelection::Pivot &p : s.pivoted) {
            chosen[at(offered[at(p.column)])] = 1;
            const Index slack = a.cols + rows[at(p.row)];
            out.labels.state[at(slack)] = LabelState::kNonbasic;
            out.labels.side[at(slack)] = seed.side[at(slack)];
        }
    }
    for (Index j = 0; j < a.cols; ++j) {
        if (chosen[at(j)] != 0) {
            continue;
        }
        if (held(j)) {
            out.labels.state[at(j)] = LabelState::kNonbasic;
            out.labels.side[at(j)] = seed.side[at(j)];
        } else {
            place(out.labels, box, j, x[at(j)]);
        }
    }
    for (const Index i : rows) {
        out.rows_released += out.labels.state[at(a.cols + i)] == LabelState::kBasic ? 1 : 0;
    }
    return out;
}

} // namespace hven::detail::kernel

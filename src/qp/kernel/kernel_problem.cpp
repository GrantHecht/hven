// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// kernel_problem.cpp -- validation and scaling of the QP kernel's data
// (detail/qp/kernel/kernel_problem.h). Compiled under the target's ordinary flags; the exact
// decisions are functions of kernel_arithmetic.h. Finiteness is read from the bit pattern, so that
// no fast-math mode can fold a check away.

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstddef>
#include <stdexcept>
#include <string>

#include <fmt/format.h>

#include <hven/detail/qp/kernel/kernel_arithmetic.h>
#include <hven/detail/qp/kernel/kernel_problem.h>

namespace hven::detail::kernel {

namespace {

constexpr double kInf = std::numeric_limits<double>::infinity();

std::size_t at(Index i) { return static_cast<std::size_t>(i); }

std::uint64_t magnitude_bits(double v) {
    return std::bit_cast<std::uint64_t>(v) & 0x7fffffffffffffffU;
}
bool finite(double v) { return magnitude_bits(v) < 0x7ff0000000000000U; }
bool nan(double v) { return magnitude_bits(v) > 0x7ff0000000000000U; }
bool same(double a, double b) {
    return std::bit_cast<std::uint64_t>(a) == std::bit_cast<std::uint64_t>(b) ||
           (magnitude_bits(a) == 0 && magnitude_bits(b) == 0);
}

template <class... Args> [[noreturn]] void refuse(fmt::format_string<Args...> f, Args &&...args) {
    throw std::invalid_argument("QP kernel: " + fmt::format(f, std::forward<Args>(args)...));
}

void check_length(std::size_t size, Index expected, const char *what) {
    if (static_cast<Index>(size) != expected) {
        refuse("{} has {} entries, expected {}", what, size, expected);
    }
}

void check_matrix(const basis::MatrixView &a) {
    if (a.rows < 0 || a.cols < 0) {
        refuse("A is {} x {}", a.rows, a.cols);
    }
    check_length(a.col_start.size(), a.cols + 1, "the column starts of A");
    if (a.col_start[0] != 0) {
        refuse("the first column of A starts at {}", a.col_start[0]);
    }
    for (Index j = 0; j < a.cols; ++j) {
        if (a.col_start[at(j) + 1] < a.col_start[at(j)]) {
            refuse("column {} of A ends before it starts", j);
        }
    }
    check_length(a.row_index.size(), a.col_start.back(), "the row indices of A");
    check_length(a.values.size(), a.col_start.back(), "the values of A");
    std::vector<Index> last(at(a.rows), -1);
    for (Index j = 0; j < a.cols; ++j) {
        for (Index t = a.col_start[at(j)]; t < a.col_start[at(j) + 1]; ++t) {
            const Index i = a.row_index[at(t)];
            if (i < 0 || i >= a.rows) {
                refuse("column {} of A has an entry in row {} of {}", j, i, a.rows);
            }
            if (last[at(i)] == j) {
                refuse("A has two entries in row {}, column {}", i, j);
            }
            last[at(i)] = j;
            if (!finite(a.values[at(t)])) {
                refuse("A is {} in row {}, column {}", a.values[at(t)], i, j);
            }
        }
    }
}

void check_hessian(const cert::SymCsrView &h, Index n) {
    if (h.outer == nullptr) {
        return;
    }
    if (h.n != n) {
        refuse("H is of order {}, expected {}", h.n, n);
    }
    if (h.outer[0] != 0) {
        refuse("the first row of H starts at {}", h.outer[0]);
    }
    for (Index j = 0; j < n; ++j) {
        if (h.outer[j + 1] < h.outer[j]) {
            refuse("row {} of H ends before it starts", j);
        }
    }
    if (h.outer[n] > 0 && (h.inner == nullptr || h.values == nullptr)) {
        refuse("H has {} entries but no index or value array", h.outer[n]);
    }
    for (Index j = 0; j < n; ++j) {
        for (Index t = h.outer[j]; t < h.outer[j + 1]; ++t) {
            if (h.inner[t] < 0 || h.inner[t] >= n) {
                refuse("row {} of H has an entry in column {} of {}", j, h.inner[t], n);
            }
            if (t > h.outer[j] && h.inner[t] <= h.inner[t - 1]) {
                refuse("row {} of H is not sorted, or has two entries, at column {}", j,
                       h.inner[t]);
            }
            if (!finite(h.values[t])) {
                refuse("H is {} in row {}, column {}", h.values[t], j, h.inner[t]);
            }
        }
    }
    for (Index j = 0; j < n; ++j) {
        for (Index t = h.outer[j]; t < h.outer[j + 1]; ++t) {
            const auto *first = h.inner + h.outer[h.inner[t]];
            const auto *last = h.inner + h.outer[h.inner[t] + 1];
            const auto *mirror = std::lower_bound(first, last, j);
            if (mirror == last || *mirror != j || !same(h.values[mirror - h.inner], h.values[t])) {
                refuse("H is not symmetric in row {}, column {}", j, h.inner[t]);
            }
        }
    }
}

void check_scalars(const KernelInput &in) {
    const auto positive = [](double v, const char *what, bool may_be_infinite) {
        if (nan(v) || !(v > 0.0) || (!may_be_infinite && !finite(v))) {
            refuse("{} is {}", what, v);
        }
    };
    positive(in.feasibility_tolerance, "the feasibility tolerance", false);
    positive(in.optimality_tolerance, "the optimality tolerance", false);
    positive(in.infinite_bound, "the size of an infinite bound", true);
    if (nan(in.trust_radius) || !(in.trust_radius >= 0.0)) {
        refuse("the trust radius is {}", in.trust_radius);
    }
}

struct Pair {
    double lower;
    double upper;
};
// The sides as the kernel and the verifier read them.
Pair read_sides(double lower, double upper, double infinite_bound, const char *what, Index index) {
    if (nan(lower) || nan(upper)) {
        refuse("{} {} has sides {} and {}", what, index, lower, upper);
    }
    const Pair p{lower <= -infinite_bound ? -kInf : lower, upper >= infinite_bound ? kInf : upper};
    if (p.lower == kInf || p.upper == -kInf) {
        refuse("{} {} has sides {} and {}", what, index, lower, upper);
    }
    return p;
}

// The rows from the columns.
void store_by_rows(KernelProblem &p) {
    p.row_start.assign(at(p.rows) + 1, 0);
    for (const Index i : p.row_index) {
        ++p.row_start[at(i) + 1];
    }
    for (std::size_t i = 0; i < at(p.rows); ++i) {
        p.row_start[i + 1] += p.row_start[i];
    }
    p.col_index.resize(p.values.size());
    p.row_values.resize(p.values.size());
    std::vector<Index> next(p.row_start.begin(), p.row_start.end() - 1);
    for (Index j = 0; j < p.cols; ++j) {
        for (Index t = p.col_start[at(j)]; t < p.col_start[at(j) + 1]; ++t) {
            const Index to = next[at(p.row_index[at(t)])]++;
            p.col_index[at(to)] = j;
            p.row_values[at(to)] = p.values[at(t)];
        }
    }
}

// The columns from the scaled rows; their starts stand. Row indices increase within a column.
void store_by_columns(KernelProblem &p) {
    std::vector<Index> next(p.col_start.begin(), p.col_start.end() - 1);
    for (Index i = 0; i < p.rows; ++i) {
        for (Index t = p.row_start[at(i)]; t < p.row_start[at(i) + 1]; ++t) {
            const Index to = next[at(p.col_index[at(t)])]++;
            p.row_index[at(to)] = i;
            p.values[at(to)] = p.row_values[at(t)];
        }
    }
}

// The pair's order, with a near pair snapped. False: crossed.
bool settle_pair(Pair &p, Index label, double tolerance, std::vector<SnappedPair> &snapped) {
    switch (cert::read_pair(p.lower, p.upper, tolerance)) {
    case cert::PairOrder::kOrdered:
        return true;
    case cert::PairOrder::kNear: {
        const double v = cert::snap_value(p.lower, p.upper);
        snapped.push_back({label, v, v - p.upper, p.lower - v});
        p = {v, v};
        return true;
    }
    case cert::PairOrder::kCrossed:
        break;
    }
    return false;
}

} // namespace

ProblemReading read_problem(const KernelInput &in) {
    // Bounds can differ by a subnormal amount.
    const cert::FpEnvGuard guard;
    check_matrix(in.a);
    const Index m = in.a.rows;
    const Index n = in.a.cols;
    check_length(in.row_lower.size(), m, "the lower row sides");
    check_length(in.row_upper.size(), m, "the upper row sides");
    check_length(in.lower.size(), n, "the lower bounds");
    check_length(in.upper.size(), n, "the upper bounds");
    check_length(in.cost.size(), n, "the cost");
    check_scalars(in);
    for (Index j = 0; j < n; ++j) {
        if (!finite(in.cost[at(j)])) {
            refuse("the cost of variable {} is {}", j, in.cost[at(j)]);
        }
    }
    check_hessian(in.hessian, n);

    std::vector<Pair> pairs;
    pairs.reserve(at(n + m));
    ProblemReading out;
    KernelProblem &p = out.problem;
    for (Index j = 0; j < n; ++j) {
        pairs.push_back(
            read_sides(in.lower[at(j)], in.upper[at(j)], in.infinite_bound, "variable", j));
        p.bounds += finite(pairs.back().lower) || finite(pairs.back().upper) ? 1 : 0;
    }
    for (Index i = 0; i < m; ++i) {
        pairs.push_back(
            read_sides(in.row_lower[at(i)], in.row_upper[at(i)], in.infinite_bound, "row", i));
        if (in.row_lower[at(i)] == in.row_upper[at(i)] &&
            !(finite(pairs.back().lower) && finite(pairs.back().upper))) {
            refuse("row {} is an equality with the infinite side {}", i, in.row_lower[at(i)]);
        }
    }

    p.rows = m;
    p.cols = n;
    p.feasibility_tolerance = in.feasibility_tolerance;
    p.optimality_tolerance = in.optimality_tolerance;
    const std::vector<Pair> given = pairs;
    for (Index l = 0; l < n + m; ++l) {
        if (!settle_pair(pairs[at(l)], l, in.feasibility_tolerance, p.snapped)) {
            out.crossed = l;
            return out;
        }
    }

    std::vector<char> was_crossed(pairs.size(), 0);
    for (const SnappedPair &s : p.snapped) {
        was_crossed[at(s.label)] = 1;
    }

    // The box.
    for (Index j = 0; j < n; ++j) {
        const Pair &b = pairs[at(j)];
        const bool snapped = was_crossed[at(j)] != 0;
        const cert::Window w = cert::window_around_origin(b.lower, b.upper, in.trust_radius);
        p.bound_lower.push_back(b.lower);
        p.bound_upper.push_back(b.upper);
        p.lower.push_back(w.lower);
        p.upper.push_back(w.upper);
        p.verifier_lower.push_back(snapped ? given[at(j)].upper : w.lower);
        p.verifier_upper.push_back(snapped ? given[at(j)].lower : w.upper);
        out.box_ordered = out.box_ordered && w.lower <= w.upper;
        if (b.lower < b.upper && w.lower == w.upper) {
            p.trust_region_pins.push_back(j);
        }
    }

    // The columns without zeros, still unscaled, then by rows.
    p.col_start.push_back(0);
    for (Index j = 0; j < n; ++j) {
        for (Index t = in.a.col_start[at(j)]; t < in.a.col_start[at(j) + 1]; ++t) {
            if (magnitude_bits(in.a.values[at(t)]) != 0) {
                p.row_index.push_back(in.a.row_index[at(t)]);
                p.values.push_back(in.a.values[at(t)]);
            }
        }
        p.col_start.push_back(static_cast<Index>(p.values.size()));
    }
    store_by_rows(p);

    // The scale of each row, applied to both copies and to the sides.
    for (Index i = 0; i < m; ++i) {
        const Pair &b = pairs[at(n + i)];
        const bool snapped = was_crossed[at(n + i)] != 0;
        p.verifier_row_lower.push_back(snapped ? given[at(n + i)].upper : b.lower);
        p.verifier_row_upper.push_back(snapped ? given[at(n + i)].lower : b.upper);

        const auto first = at(p.row_start[at(i)]);
        const std::span<double> row(p.row_values.data() + first,
                                    at(p.row_start[at(i) + 1]) - first);
        const cert::RowScale s = cert::row_scale(row, b.lower, b.upper);
        p.exponent.push_back(s.exponent);
        p.off_scale.push_back(s.off_scale ? 1 : 0);
        p.rows_off_scale += s.off_scale ? 1 : 0;
        cert::scale_by_power(row, s.exponent, row);

        // The sides, then their tolerances.
        const double unscaled[4] = {b.lower, b.upper,
                                    in.feasibility_tolerance * std::max(1.0, std::abs(b.lower)),
                                    in.feasibility_tolerance * std::max(1.0, std::abs(b.upper))};
        double scaled[4];
        cert::scale_by_power(unscaled, s.exponent, scaled);
        p.lower.push_back(scaled[0]);
        p.upper.push_back(scaled[1]);
        p.delta_lower.push_back(finite(b.lower) ? scaled[2] : 0.0);
        p.delta_upper.push_back(finite(b.upper) ? scaled[3] : 0.0);
        for (int side = 0; side < 2; ++side) {
            out.scaling_exact =
                out.scaling_exact && finite(unscaled[side]) == finite(scaled[side]) &&
                (magnitude_bits(unscaled[side]) == 0) == (magnitude_bits(scaled[side]) == 0);
        }
    }
    store_by_columns(p);
    return out;
}

} // namespace hven::detail::kernel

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
#include <utility>

#include <fmt/format.h>

#include <hven/detail/core/finite_screen.h>
#include <hven/detail/qp/kernel/kernel_arithmetic.h>
#include <hven/detail/qp/kernel/kernel_problem.h>
#include <hven/detail/qp/kernel/kernel_workspace.h>
#include <hven/detail/qp/kernel/low_rank.h>

#include "build_mode.h"

namespace hven::detail::kernel {

namespace {

constexpr double kInf = std::numeric_limits<double>::infinity();

std::size_t at(Index i) { return static_cast<std::size_t>(i); }

std::uint64_t magnitude_bits(double v) {
    return std::bit_cast<std::uint64_t>(v) & 0x7fffffffffffffffU;
}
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

void check_matrix(const basis::MatrixView &a, std::vector<Index> &last) {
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
    last.assign(at(a.rows), -1);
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
            if (!is_finite(a.values[at(t)])) {
                refuse("A is {} in row {}, column {}", a.values[at(t)], i, j);
            }
        }
    }
}

void check_hessian(const cert::SymCsrView &h, Index n) {
    const cert::LowRankView &lr = h.low_rank;
    if (lr.vars < 0 || lr.p < 0 || lr.q < 0) {
        refuse("H low-rank sizes are vars {}, p {}, q {}", lr.vars, lr.p, lr.q);
    }
    if (lr.vars > n) {
        refuse("H low-rank part acts on {} variables, more than the {} columns", lr.vars, n);
    }
    if (!cert::low_rank_empty(lr) && n >= cert::kMaxCertTerms) {
        refuse("H is of order {} (the limit is {})", n, cert::kMaxCertTerms);
    }
    if (lr.vars >= cert::kMaxCertTerms || lr.p >= cert::kMaxCertTerms ||
        lr.q >= cert::kMaxCertTerms || lr.p + lr.q >= cert::kMaxCertTerms) {
        refuse("H low-rank part is too large (vars {}, p {}, q {})", lr.vars, lr.p, lr.q);
    }
    if (lr.p > 0 && (lr.theta == nullptr || (lr.vars > 0 && lr.u == nullptr))) {
        refuse("H low-rank part has {} columns but no u or theta array", lr.p);
    }
    if (lr.q > 0 && lr.vars > 0 && lr.v == nullptr) {
        refuse("H low-rank part has {} columns but no v array", lr.q);
    }
    for (Index k = 0; k < lr.p; ++k) {
        if (!is_finite(lr.theta[k]) || !(lr.theta[k] > 0.0)) {
            refuse("H low-rank theta {} is {}, expected finite and > 0", k, lr.theta[k]);
        }
        for (Index i = 0; i < lr.vars; ++i) {
            const double v = lr.u[at(i + k * lr.vars)];
            if (!is_finite(v)) {
                refuse("H low-rank u is {} in row {}, column {}", v, i, k);
            }
        }
    }
    for (Index j = 0; j < lr.q; ++j) {
        for (Index i = 0; i < lr.vars; ++i) {
            const double v = lr.v[at(i + j * lr.vars)];
            if (!is_finite(v)) {
                refuse("H low-rank v is {} in row {}, column {}", v, i, j);
            }
        }
    }
    if (h.n < 0) {
        refuse("H is of order {}", h.n);
    }
    if (h.outer == nullptr) {
        return;
    }
    if (h.n != n) {
        refuse("H is of order {}, expected {}", h.n, n);
    }
    if (h.outer[0] != 0) {
        refuse("the first row of H starts at {}", h.outer[0]);
    }
    const Index extra = lr.p + lr.q;
    for (Index j = 0; j < n; ++j) {
        if (h.outer[j + 1] < h.outer[j]) {
            refuse("row {} of H ends before it starts", j);
        }
        if (h.outer[j + 1] - h.outer[j] >= cert::kMaxCertTerms - extra) {
            refuse("row {} of H is too long", j);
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
            if (!is_finite(h.values[t])) {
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
        if (nan(v) || !(v > 0.0) || (!may_be_infinite && !is_finite(v))) {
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

using Pair = ProblemBuffers::Pair;
// The sides as the kernel and the verifier read them.
Pair read_sides(double lower, double upper, double infinite_bound, const char *what, Index index) {
    // Tested as given: once replaced, two equal sides beyond the bound would be a half-line.
    if (nan(lower) || nan(upper) || lower >= infinite_bound || upper <= -infinite_bound) {
        refuse("{} {} has sides {} and {}", what, index, lower, upper);
    }
    return {lower <= -infinite_bound ? -kInf : lower, upper >= infinite_bound ? kInf : upper};
}

// The rows from the columns.
void store_by_rows(KernelProblem &p, std::vector<Index> &next) {
    p.row_start.assign(at(p.rows) + 1, 0);
    for (const Index i : p.row_index) {
        ++p.row_start[at(i) + 1];
    }
    for (std::size_t i = 0; i < at(p.rows); ++i) {
        p.row_start[i + 1] += p.row_start[i];
    }
    p.col_index.resize(p.values.size());
    p.row_values.resize(p.values.size());
    next.assign(p.row_start.begin(), p.row_start.end() - 1);
    for (Index j = 0; j < p.cols; ++j) {
        for (Index t = p.col_start[at(j)]; t < p.col_start[at(j) + 1]; ++t) {
            const Index to = next[at(p.row_index[at(t)])]++;
            p.col_index[at(to)] = j;
            p.row_values[at(to)] = p.values[at(t)];
        }
    }
}

// The columns from the scaled rows; their starts stand. Row indices increase within a column.
void store_by_columns(KernelProblem &p, std::vector<Index> &next) {
    next.assign(p.col_start.begin(), p.col_start.end() - 1);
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

// The sides of a row and their feasibility tolerances, multiplied by the row's power of two.
struct RowSides {
    Pair side;
    Pair delta;
    bool exact; // every finite side stayed finite, and nonzero if it was
};
RowSides scale_sides(const Pair &b, double feasibility_tolerance, int exponent) {
    // A tolerance that overflows is the largest double, before and after the scaling: the expanding
    // one is computed from it, and too small a tolerance makes no false answer here.
    constexpr double kLargest = std::numeric_limits<double>::max();
    const auto tolerance = [&](double side) {
        return std::min(feasibility_tolerance * std::max(1.0, std::abs(side)), kLargest);
    };
    const double given[4] = {b.lower, b.upper, tolerance(b.lower), tolerance(b.upper)};
    double scaled[4];
    cert::scale_by_power(given, exponent, scaled);
    RowSides out{{scaled[0], scaled[1]},
                 {is_finite(b.lower) ? std::min(scaled[2], kLargest) : 0.0,
                  is_finite(b.upper) ? std::min(scaled[3], kLargest) : 0.0},
                 true};
    for (int side = 0; side < 2; ++side) {
        out.exact = out.exact && is_finite(given[side]) == is_finite(scaled[side]) &&
                    (magnitude_bits(given[side]) == 0) == (magnitude_bits(scaled[side]) == 0);
    }
    return out;
}

// A new reading with the storage of an old one: a member that is not named here loses its storage
// and nothing else.
ProblemReading emptied(ProblemReading &&old) {
    ProblemReading out;
    KernelProblem &to = out.problem;
    KernelProblem &from = old.problem;
    const auto keep = [&](auto... member) { (recycle(to.*member, from.*member), ...); };
    using P = KernelProblem;
    keep(&P::col_start, &P::row_index, &P::values, &P::row_start, &P::col_index, &P::row_values,
         &P::lower, &P::upper, &P::bound_lower, &P::bound_upper, &P::delta_lower, &P::delta_upper,
         &P::exponent, &P::off_scale, &P::caller_lower, &P::caller_upper, &P::verifier_lower,
         &P::verifier_upper, &P::verifier_row_lower, &P::verifier_row_upper, &P::cost,
         &P::hessian_start, &P::hessian_index, &P::hessian_values, &P::hessian_u, &P::hessian_theta,
         &P::hessian_v, &P::snapped, &P::trust_region_pins, &P::price_cap);
    return out;
}

} // namespace

double KernelProblem::smallest_tolerance() const {
    double out = 0.0;
    bool found = false;
    for (Index i = 0; i < rows; ++i) {
        for (const bool below : {true, false}) {
            if (is_finite((below ? lower : upper)[at(cols + i)])) {
                const double d = (below ? delta_lower : delta_upper)[at(i)];
                out = found ? std::min(out, d) : d;
                found = true;
            }
        }
    }
    return out;
}

std::vector<Index> open_snapped(KernelProblem &p) {
    std::vector<Index> opened;
    for (SnappedPair &s : p.snapped) {
        const Index l = s.label;
        if (l < p.cols) {
            const cert::Window w = cert::window_around(s.value, p.verifier_lower[at(l)],
                                                       p.verifier_upper[at(l)], p.trust_radius);
            if (!(w.lower < w.upper)) {
                continue;
            }
            p.lower[at(l)] = w.lower;
            p.upper[at(l)] = w.upper;
        } else {
            const Index i = l - p.cols;
            const double a = p.verifier_row_lower[at(i)];
            const double b = p.verifier_row_upper[at(i)];
            if (p.crossed_rows_as_two &&
                cert::read_pair(a, b, p.feasibility_tolerance) == cert::PairOrder::kCrossed) {
                continue;
            }
            const RowSides r = scale_sides({std::min(a, b), std::max(a, b)},
                                           p.feasibility_tolerance, p.exponent[at(i)]);
            p.lower[at(l)] = r.side.lower;
            p.upper[at(l)] = r.side.upper;
            p.delta_lower[at(i)] = r.delta.lower;
            p.delta_upper[at(i)] = r.delta.upper;
        }
        s.opened = true;
        opened.push_back(l);
    }
    return opened;
}

ProblemReading read_problem(const KernelInput &in, bool crossed_rows_as_two) {
    ProblemReading out;
    ProblemBuffers work;
    read_problem(in, crossed_rows_as_two, out, work);
    return out;
}

void read_problem(const KernelInput &in, bool crossed_rows_as_two, ProblemReading &out,
                  ProblemBuffers &work) {
    out = emptied(std::move(out));
    check_matrix(in.a, work.next);
    const Index m = in.a.rows;
    const Index n = in.a.cols;
    check_length(in.row_lower.size(), m, "the lower row sides");
    check_length(in.row_upper.size(), m, "the upper row sides");
    check_length(in.lower.size(), n, "the lower bounds");
    check_length(in.upper.size(), n, "the upper bounds");
    check_length(in.cost.size(), n, "the cost");
    if (!in.price_cap.empty()) {
        check_length(in.price_cap.size(), n, "the price caps");
        for (Index j = 0; j < n; ++j) {
            const double cap = in.price_cap[at(j)];
            if (nan(cap) || !(cap > 0.0)) {
                refuse("the price cap of column {} is {}", j, cap);
            }
        }
    }
    check_scalars(in);
    for (Index j = 0; j < n; ++j) {
        if (!is_finite(in.cost[at(j)])) {
            refuse("the cost of variable {} is {}", j, in.cost[at(j)]);
        }
    }
    check_hessian(in.hessian, n);

    std::vector<Pair> &pairs = work.pairs;
    pairs.clear();
    pairs.reserve(at(n + m));
    KernelProblem &p = out.problem;
    for (Index j = 0; j < n; ++j) {
        pairs.push_back(
            read_sides(in.lower[at(j)], in.upper[at(j)], in.infinite_bound, "variable", j));
        p.bounds += is_finite(pairs.back().lower) || is_finite(pairs.back().upper) ? 1 : 0;
    }
    for (Index i = 0; i < m; ++i) {
        pairs.push_back(
            read_sides(in.row_lower[at(i)], in.row_upper[at(i)], in.infinite_bound, "row", i));
    }

    p.rows = m;
    p.cols = n;
    p.feasibility_tolerance = in.feasibility_tolerance;
    p.optimality_tolerance = in.optimality_tolerance;
    p.infinite_bound = in.infinite_bound;
    p.trust_radius = in.trust_radius;
    p.convex_declared = in.convex_declared;
    p.crossed_rows_as_two = crossed_rows_as_two;
    p.cost.assign(in.cost.begin(), in.cost.end());
    p.price_cap.assign(in.price_cap.begin(), in.price_cap.end());
    if (in.hessian.outer == nullptr) {
        p.hessian_start.assign(at(n + 1), 0);
    } else {
        const cert::SymCsrView &h = in.hessian;
        const Index entries = h.outer[n];
        p.hessian_start.assign(h.outer, h.outer + n + 1);
        p.hessian_index.assign(h.inner, h.inner + entries);
        p.hessian_values.assign(h.values, h.values + entries);
    }
    {
        const cert::LowRankView &lr = in.hessian.low_rank;
        p.hessian_vars = lr.vars;
        p.hessian_p = lr.p;
        p.hessian_q = lr.q;
        const Index u_count = lr.vars * lr.p;
        const Index v_count = lr.vars * lr.q;
        if (u_count > 0) {
            p.hessian_u.assign(lr.u, lr.u + u_count);
        } else {
            p.hessian_u.clear();
        }
        if (lr.p > 0) {
            p.hessian_theta.assign(lr.theta, lr.theta + lr.p);
        } else {
            p.hessian_theta.clear();
        }
        if (v_count > 0) {
            p.hessian_v.assign(lr.v, lr.v + v_count);
        } else {
            p.hessian_v.clear();
        }
    }
    std::vector<Pair> &given = work.given;
    given = pairs;
    std::vector<Index> &entries = work.entries; // of the rows, without zeros
    entries.assign(at(m), 0);
    for (std::size_t t = 0; crossed_rows_as_two && t < at(in.a.col_start[at(n)]); ++t) {
        entries[at(in.a.row_index[t])] += magnitude_bits(in.a.values[t]) != 0 ? 1 : 0;
    }
    for (Index l = 0; l < n + m; ++l) {
        Pair &b = pairs[at(l)];
        // Both sides are finite if they cross.
        const double tolerance =
            crossed_rows_as_two && l >= n && b.lower > b.upper
                ? cert::crossed_row_tolerance(entries[at(l - n)], b.lower, b.upper,
                                              in.feasibility_tolerance)
                : in.feasibility_tolerance;
        if (!settle_pair(b, l, tolerance, p.snapped)) {
            out.crossed = l;
            return;
        }
    }

    std::vector<char> &was_crossed = work.was_crossed;
    was_crossed.assign(pairs.size(), 0);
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
    store_by_rows(p, work.next);

    // The scale of each row, applied to both copies and to the sides.
    for (Index i = 0; i < m; ++i) {
        const Pair &b = pairs[at(n + i)];
        const bool snapped = was_crossed[at(n + i)] != 0;
        const Pair &own = given[at(n + i)];
        const bool hull = snapped && !crossed_rows_as_two;
        p.verifier_row_lower.push_back(hull ? own.upper : own.lower);
        p.verifier_row_upper.push_back(hull ? own.lower : own.upper);

        const auto first = at(p.row_start[at(i)]);
        const std::span<double> row(p.row_values.data() + first,
                                    at(p.row_start[at(i) + 1]) - first);
        // The sides of a snapped pair are multiplied too, should it be opened.
        const double sides[4] = {b.lower, b.upper, own.lower, own.upper};
        const cert::RowPower s = cert::row_scale(row, sides);
        p.exponent.push_back(s.exponent);
        p.off_scale.push_back(s.off_scale ? 1 : 0);
        p.rows_off_scale += s.off_scale ? 1 : 0;
        cert::scale_by_power(row, s.exponent, row);

        // The sides, then their tolerances.
        const RowSides r = scale_sides(b, in.feasibility_tolerance, s.exponent);
        p.lower.push_back(r.side.lower);
        p.upper.push_back(r.side.upper);
        p.delta_lower.push_back(r.delta.lower);
        p.delta_upper.push_back(r.delta.upper);
        out.scaling_exact = out.scaling_exact && r.exact;
        const double caller[2] = {own.lower, own.upper};
        double stored[2];
        cert::scale_by_power(caller, s.exponent, stored);
        p.caller_lower.push_back(stored[0]);
        p.caller_upper.push_back(stored[1]);
    }
    store_by_columns(p, work.next);
}

} // namespace hven::detail::kernel

// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

#pragma once

// What must be true of every end that is called optimal, read from the caller's data and from what
// is returned, in integer arithmetic and without a function of the kernel.

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <string>
#include <utility>
#include <vector>

#include <hven/detail/qp/kernel/feasibility_kernel.h>

#include "qp/support/cert_exact_oracle.h"
#include "qp/support/kernel_test_support.h"

namespace hven::kernel_test {

namespace exact_terminal {

using cert_oracle::Dyadic;

inline bool is_finite(double v) { return v > -kInf && v < kInf; }

/// The two sides of a label as the kernel holds them.
struct Held {
    double lower;
    double upper;
};

/// A pair that crosses is held at its midpoint, or has the range between its two values once it was
/// opened.
inline Held held_sides(const detail::kernel::KernelInput &in, double lower, double upper,
                       Index label, const std::vector<detail::kernel::SnappedPair> &snapped) {
    if (lower <= upper) {
        return {lower <= -in.infinite_bound ? -kInf : lower,
                upper >= in.infinite_bound ? kInf : upper};
    }
    for (const detail::kernel::SnappedPair &s : snapped) {
        if (s.label == label && s.opened) {
            return {upper, lower};
        }
    }
    const double middle = std::min(std::max(0.5 * lower + 0.5 * upper, upper), lower);
    return {middle, middle};
}

/// The same for a variable, cut to the doubles within the trust radius of its value next to 0, or
/// of the midpoint of a pair that crosses.
inline Held held_box(const detail::kernel::KernelInput &in, std::size_t j,
                     const std::vector<detail::kernel::SnappedPair> &snapped) {
    using namespace cert_oracle;
    const double lower = in.lower[j];
    const double upper = in.upper[j];
    Held b = held_sides(in, lower, upper, static_cast<Index>(j), snapped);
    if (!is_finite(in.trust_radius)) {
        return b;
    }
    const double centre = lower > upper
                              ? std::min(std::max(0.5 * lower + 0.5 * upper, upper), lower)
                              : std::min(std::max(0.0, b.lower), b.upper);
    const auto outside = [&](double end) {
        return !is_finite(end) ||
               dy_cmp(dy_abs(dy_sub(decode(end), decode(centre))), decode(in.trust_radius)) > 0;
    };
    double lo = centre - in.trust_radius;
    double up = centre + in.trust_radius;
    lo = outside(lo) ? std::nextafter(lo, kInf) : lo;
    up = outside(up) ? std::nextafter(up, -kInf) : up;
    return {std::max(b.lower, lo), std::min(b.upper, up)};
}

/// Whether z is w rounded to nearest, or closer to it than `allowed`.
inline bool rounds_to(double z, const Dyadic &w, const Dyadic &allowed) {
    using namespace cert_oracle;
    const Dyadic error = dy_abs(dy_sub(decode(z), w));
    if (dy_cmp(error, allowed) <= 0) {
        return true;
    }
    for (const double toward : {-kInf, kInf}) {
        const double other = std::nextafter(z, toward);
        if (is_finite(other) && dy_cmp(error, dy_abs(dy_sub(decode(other), w))) > 0) {
            return false;
        }
    }
    return true;
}

using cert_oracle::BigInt;
using cert_oracle::IntMatrix;

/// [B C] with B the first columns, as many as there are rows, is changed to [D I, D B^-1 C], where
/// D = det B or -det B. False if B is singular. Elimination in integers after Bareiss: every
/// division is exact, and no entry gets larger than a minor of [B C].
inline bool eliminate_basis(IntMatrix &a) {
    BigInt last(1);
    for (std::size_t k = 0; k < a.size(); ++k) {
        std::size_t pivot = k;
        while (pivot < a.size() && a[pivot][k].is_zero()) {
            ++pivot;
        }
        if (pivot == a.size()) {
            return false;
        }
        std::swap(a[k], a[pivot]);
        const BigInt by = a[k][k];
        for (std::size_t i = 0; i < a.size(); ++i) {
            if (i == k) {
                continue;
            }
            const BigInt entry = a[i][k];
            for (std::size_t j = 0; j < a[i].size(); ++j) {
                a[i][j] = BigInt::div_exact(by * a[i][j] - entry * a[k][j], last);
            }
        }
        last = by;
    }
    return true;
}

/// Whether a symmetric matrix is positive definite: every leading minor is above 0.
inline bool positive_definite(IntMatrix m) {
    BigInt last(1);
    for (std::size_t k = 0; k < m.size(); ++k) {
        if (m[k][k].sign() <= 0) {
            return false;
        }
        for (std::size_t i = k + 1; i < m.size(); ++i) {
            for (std::size_t j = k + 1; j < m.size(); ++j) {
                m[i][j] = BigInt::div_exact(m[k][k] * m[i][j] - m[i][k] * m[k][j], last);
            }
        }
        last = m[k][k];
    }
    return true;
}

/// D^2 Z'HZ but for a power of 2, where the columns of Z solve A x = s: one for each of the labels
/// `reduced`, with 1 there, 0 at the others of them and at the working labels, and the rest at the
/// labels `basic`. `a` is what eliminate_basis() leaves of the columns of [A -I] at both.
inline IntMatrix reduced_hessian(const detail::cert::SymCsrView &h, std::size_t n,
                                 const IntMatrix &a, const std::vector<std::size_t> &basic,
                                 const std::vector<std::size_t> &reduced) {
    const BigInt d = basic.empty() ? BigInt(1) : a[0][0];
    IntMatrix z(reduced.size(), std::vector<BigInt>(n)); // D times each column
    for (std::size_t c = 0; c < reduced.size(); ++c) {
        for (std::size_t k = 0; k < basic.size(); ++k) {
            if (basic[k] < n) {
                z[c][basic[k]] = -a[k][basic.size() + c];
            }
        }
        if (reduced[c] < n) {
            z[c][reduced[c]] = d;
        }
    }
    IntMatrix out(reduced.size(), std::vector<BigInt>(reduced.size()));
    if (h.outer == nullptr) {
        return out;
    }
    const auto count = static_cast<std::size_t>(h.outer[n]);
    const std::vector<BigInt> values =
        cert_oracle::to_common_scale(std::vector<double>(h.values, h.values + count)).ints;
    for (std::size_t c = 0; c < out.size(); ++c) {
        std::vector<BigInt> product(n);
        for (std::size_t j = 0; j < n; ++j) {
            for (auto t = static_cast<std::size_t>(h.outer[j]);
                 t < static_cast<std::size_t>(h.outer[j + 1]); ++t) {
                product[j] = product[j] + values[t] * z[c][static_cast<std::size_t>(h.inner[t])];
            }
        }
        for (std::size_t i = 0; i < out.size(); ++i) {
            for (std::size_t j = 0; j < n; ++j) {
                out[i][c] = out[i][c] + z[i][j] * product[j];
            }
        }
    }
    return out;
}

} // namespace exact_terminal

/// The first thing that is wrong with r as an optimal end, whatever its status says; empty if
/// nothing is. With tau = 10 optimality_tolerance, s = max(1, |c|_inf, |H x|_inf) and
/// w = c + H x - A'y, the sums exact:
///
/// - x is in the kernel's box, a nonbasic variable exactly on its side, and no finite side of a row
///   of the caller is exceeded by more than feasibility_tolerance;
/// - y_i is 0 for a row that is not working and has no wrong sign for one that is, unless its two
///   sides are equal;
/// - z_j is 0 for a variable that is not nonbasic; for one that is, it is w_j rounded to nearest or
///   within tau s, and its wrong sign is at most tau s, unless the two sides are equal;
/// - what is left of w_j beside a multiplier of the right sign is at most 2 tau s. The kernel's own
///   limit is tau s and a bound of its rounding, which is not known here but counts to tau s only;
/// - the sum of |y_i| times the distance of row i from its working side is at most
///   100 feasibility_tolerance max(1, |c'x + x'Hx / 2|).
///
/// It says nothing about curvature: strict_defect() does.
inline std::string terminal_defect(const detail::kernel::KernelInput &in,
                                   const detail::kernel::KernelResult &r) {
    using namespace cert_oracle;
    using namespace exact_terminal;
    using detail::basis::LabelState;
    using detail::basis::NonbasicSide;
    const auto n = static_cast<std::size_t>(in.a.cols);
    const auto m = static_cast<std::size_t>(in.a.rows);
    if (r.x.size() != n || r.bound_multipliers.size() != n || r.row_multipliers.size() != m ||
        r.labels.state.size() != n + m || r.labels.side.size() != n + m) {
        return "a size that does not fit the problem";
    }
    for (const std::vector<double> *v : {&r.x, &r.bound_multipliers, &r.row_multipliers}) {
        if (!std::all_of(v->begin(), v->end(), is_finite)) {
            return "a value that is not finite";
        }
    }
    const auto named = [](const char *what, std::size_t k) {
        return std::string(what) + " " + std::to_string(k);
    };
    const std::vector<double> &y = r.row_multipliers;
    const std::vector<double> &z = r.bound_multipliers;

    std::vector<Held> box(n);
    for (std::size_t j = 0; j < n; ++j) {
        box[j] = held_box(in, j, r.snapped);
        if (!(box[j].lower <= r.x[j] && r.x[j] <= box[j].upper)) {
            return named("outside its box: variable", j);
        }
        if (r.labels.state[j] == LabelState::kNonbasic &&
            r.x[j] != (r.labels.side[j] == NonbasicSide::kLower ? box[j].lower : box[j].upper)) {
            return named("nonbasic and not on its side: variable", j);
        }
    }

    const std::vector<ExactRow> rows = exact_rows(in, r.x);
    Dyadic products = dy_zero(); // sum of |y_i| |a_i'x - side|
    for (std::size_t i = 0; i < m; ++i) {
        for (const bool below : {true, false}) {
            const double side = below ? in.row_lower[i] : in.row_upper[i];
            const bool exists = below ? side > -in.infinite_bound : side < in.infinite_bound;
            if (exists &&
                dy_cmp(rows[i].violation(side, below), decode(in.feasibility_tolerance)) > 0) {
                return named("beyond the tolerance: row", i);
            }
        }
        if (r.labels.state[n + i] != LabelState::kNonbasic) {
            if (y[i] != 0.0) {
                return named("a multiplier without a working side: row", i);
            }
            continue;
        }
        const Held sides =
            held_sides(in, in.row_lower[i], in.row_upper[i], static_cast<Index>(n + i), r.snapped);
        const bool at_lower = r.labels.side[n + i] == NonbasicSide::kLower;
        const double side = at_lower ? sides.lower : sides.upper;
        if (!is_finite(side)) {
            return named("working at a side that does not exist: row", i);
        }
        if (sides.lower != sides.upper && (at_lower ? y[i] < 0.0 : y[i] > 0.0)) {
            return named("a multiplier of the wrong sign: row", i);
        }
        products =
            dy_add(products, dy_abs(dy_mul(decode(y[i]), dy_sub(rows[i].activity, decode(side)))));
    }

    std::vector<Dyadic> w(n, dy_zero());
    Dyadic scale = decode(1.0);
    Dyadic objective = dy_zero(); // twice
    const auto grow = [&scale](const Dyadic &v) {
        const Dyadic size = dy_abs(v);
        scale = dy_cmp(scale, size) < 0 ? size : scale;
    };
    for (std::size_t j = 0; j < n; ++j) {
        const Dyadic x = decode(r.x[j]);
        const Dyadic c = decode(in.cost[j]);
        Dyadic hx = dy_zero();
        if (in.hessian.outer != nullptr) {
            for (auto t = in.hessian.outer[j]; t < in.hessian.outer[j + 1]; ++t) {
                hx = dy_add(hx, dy_mul(decode(in.hessian.values[t]),
                                       decode(r.x[static_cast<std::size_t>(in.hessian.inner[t])])));
            }
        }
        grow(c);
        grow(hx);
        w[j] = dy_add(c, hx);
        objective = dy_add(objective, dy_mul(x, dy_add(dy_add(c, c), hx)));
        for (Index t = in.a.col_start[j]; t < in.a.col_start[j + 1]; ++t) {
            const auto k = static_cast<std::size_t>(t);
            const auto i = static_cast<std::size_t>(in.a.row_index[k]);
            w[j] = dy_sub(w[j], dy_mul(decode(in.a.values[k]), decode(y[i])));
        }
    }
    const Dyadic limit =
        dy_mul(dy_mul(decode(10.0), decode(in.optimality_tolerance)), scale); // tau s
    const Dyadic twice = dy_add(limit, limit);
    for (std::size_t j = 0; j < n; ++j) {
        if (r.labels.state[j] != LabelState::kNonbasic) {
            if (z[j] != 0.0) {
                return named("a multiplier without a bound: variable", j);
            }
            if (dy_cmp(dy_abs(w[j]), twice) > 0) {
                return named("a reduced gradient that is not 0: variable", j);
            }
            continue;
        }
        if (!rounds_to(z[j], w[j], limit)) {
            return named("a multiplier that is not the reduced gradient: variable", j);
        }
        if (box[j].lower == box[j].upper) {
            continue;
        }
        const bool at_lower = r.labels.side[j] == NonbasicSide::kLower;
        const auto wrong = [at_lower](const Dyadic &v) { return at_lower ? dy_neg(v) : v; };
        if (dy_cmp(wrong(decode(z[j])), limit) > 0) {
            return named("a multiplier of the wrong sign: variable", j);
        }
        if (dy_cmp(wrong(w[j]), twice) > 0) {
            return named("a reduced gradient of the wrong sign: variable", j);
        }
    }

    const Dyadic two = decode(2.0); // both sides twice, as the objective is
    const Dyadic size = dy_abs(objective);
    const Dyadic most = dy_mul(dy_mul(decode(100.0), decode(in.feasibility_tolerance)),
                               dy_cmp(size, two) < 0 ? two : size);
    if (dy_cmp(dy_mul(two, products), most) > 0) {
        return "a working row too far from its side for its multiplier";
    }
    return {};
}

/// Whether variable j has no cost and no nonzero entry of H or of the rows. Along it the objective
/// and the rows are constant, and "certified strict" says nothing of it.
inline bool constant_along(const detail::kernel::KernelInput &in, std::size_t j) {
    if (in.cost[j] != 0.0) {
        return false;
    }
    for (auto t = in.hessian.outer[j]; t < in.hessian.outer[j + 1]; ++t) {
        if (in.hessian.values[t] != 0.0) {
            return false;
        }
    }
    for (auto t = in.a.col_start[j]; t < in.a.col_start[j + 1]; ++t) {
        if (in.a.values[static_cast<std::size_t>(t)] != 0.0) {
            return false;
        }
    }
    return true;
}

/// The first thing that contradicts the report "certified strict" of an end; empty if nothing does.
/// There is one basic label for each row, their columns are nonsingular, and no temporary label is
/// left. Every working label with two different sides has a multiplier that is not 0 and of its
/// right sign. The Hessian reduced to the superbasic labels is positive definite. Then x is a
/// strict local minimizer for the multipliers returned. A variable along which everything is
/// constant (constant_along()) is left aside, temporary or at a side: x is strict in the others.
/// Everything is decided exactly, on dense copies.
inline std::string strict_defect(const detail::kernel::KernelInput &in,
                                 const detail::kernel::KernelResult &r) {
    using namespace exact_terminal;
    using detail::basis::LabelState;
    using detail::basis::NonbasicSide;
    const auto n = static_cast<std::size_t>(in.a.cols);
    const auto m = static_cast<std::size_t>(in.a.rows);
    const auto named = [](const char *what, std::size_t l) {
        return std::string(what) + " " + std::to_string(l);
    };
    std::vector<std::size_t> basic;
    std::vector<std::size_t> reduced;
    for (std::size_t l = 0; l < n + m; ++l) {
        const LabelState state = r.labels.state[l];
        if (l < n && (state == LabelState::kTemporary || state == LabelState::kNonbasic) &&
            constant_along(in, l)) {
            continue;
        }
        if (state == LabelState::kTemporary) {
            return named("a temporary label is left: label", l);
        }
        if (state == LabelState::kBasic || state == LabelState::kSuperbasic) {
            (state == LabelState::kBasic ? basic : reduced).push_back(l);
            continue;
        }
        const Held sides = l < n ? held_box(in, l, r.snapped)
                                 : held_sides(in, in.row_lower[l - n], in.row_upper[l - n],
                                              static_cast<Index>(l), r.snapped);
        const double v = l < n ? r.bound_multipliers[l] : r.row_multipliers[l - n];
        const bool at_lower = r.labels.side[l] == NonbasicSide::kLower;
        if (sides.lower != sides.upper && !(at_lower ? v > 0.0 : v < 0.0)) {
            return named("no multiplier of the right sign: label", l);
        }
    }
    if (basic.size() != m) {
        return "not one basic label for each row";
    }
    const std::size_t width = m + reduced.size();
    std::vector<double> entries(m * width, 0.0); // by rows
    for (std::size_t c = 0; c < width; ++c) {
        const std::size_t l = c < m ? basic[c] : reduced[c - m];
        if (l >= n) {
            entries[(l - n) * width + c] = -1.0;
            continue;
        }
        for (Index t = in.a.col_start[l]; t < in.a.col_start[l + 1]; ++t) {
            const auto k = static_cast<std::size_t>(t);
            entries[static_cast<std::size_t>(in.a.row_index[k]) * width + c] = in.a.values[k];
        }
    }
    const std::vector<BigInt> ints = cert_oracle::to_common_scale(entries).ints;
    IntMatrix columns(m);
    for (std::size_t i = 0; i < m; ++i) {
        const auto row = ints.begin() + static_cast<std::ptrdiff_t>(i * width);
        columns[i].assign(row, row + static_cast<std::ptrdiff_t>(width));
    }
    if (!eliminate_basis(columns)) {
        return "a singular basis";
    }
    return positive_definite(reduced_hessian(in.hessian, n, columns, basic, reduced))
               ? ""
               : "a reduced Hessian that is not positive definite";
}

} // namespace hven::kernel_test

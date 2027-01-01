// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

#pragma once

// What must be true of every end that is called optimal, read from the caller's data and from what
// is returned, in integer arithmetic and without a function of the kernel.

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include <hven/detail/qp/kernel/feasibility_kernel.h>

#include "qp/support/cert_exact_oracle.h"
#include "qp/support/kernel_test_support.h"

namespace hven::kernel_test {

namespace exact_terminal {

using cert_oracle::Dyadic;

/// The entries of the sparse part plus the low-rank part, exactly. Without a low-rank part the
/// stored entries are kept as they are. With one, exact zeros are left out.
using ExactHessian = std::vector<std::vector<std::pair<std::size_t, cert_oracle::Dyadic>>>;
inline ExactHessian exact_hessian(const detail::cert::SymCsrView &h, std::size_t n) {
    using namespace cert_oracle;
    ExactHessian out(n);
    const detail::cert::LowRankView &low = h.low_rank;
    if (low.p == 0 && low.q == 0) {
        for (std::size_t i = 0; i < n; ++i) {
            if (h.outer != nullptr) {
                for (Index t = h.outer[i]; t < h.outer[i + 1]; ++t) {
                    out[i].emplace_back(static_cast<std::size_t>(h.inner[t]), decode(h.values[t]));
                }
            }
        }
        return out;
    }
    const auto vars = static_cast<std::size_t>(low.vars);
    for (std::size_t i = 0; i < n; ++i) {
        std::size_t t = h.outer == nullptr ? 0 : static_cast<std::size_t>(h.outer[i]);
        const std::size_t end = h.outer == nullptr ? 0 : static_cast<std::size_t>(h.outer[i + 1]);
        for (std::size_t j = 0; j < n; ++j) {
            Dyadic value = dy_zero();
            const bool stored = t < end && static_cast<std::size_t>(h.inner[t]) == j;
            if (stored) {
                value = decode(h.values[t]);
                ++t;
            }
            if (i >= vars || j >= vars) {
                if (stored) {
                    out[i].emplace_back(j, std::move(value));
                }
                continue;
            }
            for (std::size_t k = 0; k < static_cast<std::size_t>(low.p); ++k) {
                const std::size_t column = k * vars;
                const Dyadic weighted = dy_mul(decode(low.u[column + i]), decode(low.theta[k]));
                value = dy_add(value, dy_mul(weighted, decode(low.u[column + j])));
            }
            for (std::size_t k = 0; k < static_cast<std::size_t>(low.q); ++k) {
                const std::size_t column = k * vars;
                value = dy_sub(value, dy_mul(decode(low.v[column + i]), decode(low.v[column + j])));
            }
            if (dy_sign(value) != 0) {
                out[i].emplace_back(j, std::move(value));
            }
        }
    }
    return out;
}

inline bool is_finite(double v) { return v > -kInf && v < kInf; }

/// The two sides of a label as the kernel holds them.
struct Held {
    double lower;
    double upper;
};

/// The kernel's midpoint: each half is rounded on its own before the addition.
inline double separately_halved_midpoint(double lower, double upper) {
    const volatile double half_lower = 0.5 * lower;
    const volatile double half_upper = 0.5 * upper;
    return std::min(
        std::max(static_cast<double>(half_lower) + static_cast<double>(half_upper), upper), lower);
}

/// A pair that crosses is held at its midpoint, or has the range between its two values once it was
/// opened. The midpoint is the kernel's (cert::snap_value()): each half is rounded, so among the
/// smallest numbers it can be one unit beside the nearest double.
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
    const double middle = separately_halved_midpoint(lower, upper);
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
    const double centre = lower > upper ? separately_halved_midpoint(lower, upper)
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

/// Whether z is w rounded to nearest, or no farther from it than `allowed`. Beside the largest
/// double stands 2^1024 here: a w that rounds to it has no nearest double.
inline bool rounds_to(double z, const Dyadic &w, const Dyadic &allowed) {
    using namespace cert_oracle;
    const Dyadic error = dy_abs(dy_sub(decode(z), w));
    if (dy_cmp(error, allowed) <= 0) {
        return true;
    }
    for (const double toward : {-kInf, kInf}) {
        const double other = std::nextafter(z, toward);
        const bool none = !is_finite(other);
        const Dyadic next =
            none ? dy_mul(decode(z > 0.0 ? 2.0 : -2.0), decode(0x1p1023)) : decode(other);
        if (dy_cmp(error, dy_abs(dy_sub(next, w))) > (none ? -1 : 0)) { // a tie goes to 2^1024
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

/// A, dense and row by row.
inline std::vector<double> dense_rows(const detail::kernel::KernelInput &in) {
    const auto n = static_cast<std::size_t>(in.a.cols);
    std::vector<double> a(static_cast<std::size_t>(in.a.rows) * n, 0.0);
    for (std::size_t j = 0; j < n; ++j) {
        for (Index t = in.a.col_start[j]; t < in.a.col_start[j + 1]; ++t) {
            const auto k = static_cast<std::size_t>(t);
            a[static_cast<std::size_t>(in.a.row_index[k]) * n + j] = in.a.values[k];
        }
    }
    return a;
}

/// D [I, B^-1 C], B and C the columns of [A -I] at the labels `basic`, one for each row, and
/// `others` (eliminate_basis()). No value if B is singular.
inline std::optional<IntMatrix> solve_with_basis(const detail::kernel::KernelInput &in,
                                                 const std::vector<std::size_t> &basic,
                                                 const std::vector<std::size_t> &others) {
    const auto n = static_cast<std::size_t>(in.a.cols);
    const auto m = static_cast<std::size_t>(in.a.rows);
    const std::vector<double> a = dense_rows(in);
    std::vector<double> entries;
    for (std::size_t i = 0; i < m; ++i) {
        for (std::size_t c = 0; c < m + others.size(); ++c) {
            const std::size_t l = c < m ? basic[c] : others[c - m];
            entries.push_back(l < n ? a[i * n + l] : l == n + i ? -1.0 : 0.0);
        }
    }
    const std::vector<BigInt> ints = cert_oracle::to_common_scale(entries).ints;
    IntMatrix solved(m);
    for (std::size_t i = 0; i < m; ++i) {
        const auto row = ints.begin() + static_cast<std::ptrdiff_t>(i * (m + others.size()));
        solved[i].assign(row, row + static_cast<std::ptrdiff_t>(m + others.size()));
    }
    return eliminate_basis(solved) ? std::optional(std::move(solved)) : std::nullopt;
}

/// c + H x.
inline std::vector<Dyadic> gradient(const detail::kernel::KernelInput &in,
                                    const std::vector<double> &x, const ExactHessian &rows) {
    using namespace cert_oracle;
    std::vector<Dyadic> g(x.size());
    for (std::size_t j = 0; j < x.size(); ++j) {
        g[j] = decode(in.cost[j]);
        for (const auto &[k, value] : rows[j]) {
            g[j] = dy_add(g[j], dy_mul(value, decode(x[k])));
        }
    }
    return g;
}
inline std::vector<Dyadic> gradient(const detail::kernel::KernelInput &in,
                                    const std::vector<double> &x) {
    return gradient(in, x, exact_hessian(in.hessian, x.size()));
}

/// `factor` min(optimality_tolerance max(1, |g_j|), price_cap), by column; with 10 it is the
/// limit of a slope. Without a cap where `capped` is false, as for weakly held labels. A cap of
/// +inf is no cap.
inline std::vector<Dyadic> column_limits(const detail::kernel::KernelInput &in,
                                         const std::vector<Dyadic> &g, double factor = 10.0,
                                         bool capped = true) {
    using namespace cert_oracle;
    const Dyadic one = decode(1.0);
    const Dyadic tolerance = decode(in.optimality_tolerance);
    const Dyadic multiple = decode(factor);
    std::vector<Dyadic> limit;
    for (std::size_t j = 0; j < g.size(); ++j) {
        const Dyadic size = dy_abs(g[j]);
        Dyadic unit = dy_mul(tolerance, dy_cmp(size, one) > 0 ? size : one);
        if (capped && !in.price_cap.empty() && in.price_cap[j] != kInf) {
            const Dyadic cap = decode(in.price_cap[j]);
            unit = dy_cmp(unit, cap) <= 0 ? unit : cap;
        }
        limit.push_back(dy_mul(multiple, unit));
    }
    return limit;
}

/// D times the variables of each column of Z. The columns of Z solve A x = s: one for each of the
/// labels `reduced`, with 1 there, 0 at the others of them and at the working labels, and the rest
/// at the labels `basic`. `a` is what eliminate_basis() leaves of the columns of [A -I] at both.
inline IntMatrix free_directions(std::size_t n, const IntMatrix &a,
                                 const std::vector<std::size_t> &basic,
                                 const std::vector<std::size_t> &reduced) {
    const BigInt d = basic.empty() ? BigInt(1) : a[0][0];
    IntMatrix z(reduced.size(), std::vector<BigInt>(n));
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
    return z;
}

/// D^2 Z'HZ but for a power of 2, z from free_directions().
inline IntMatrix reduced_hessian(const ExactHessian &rows, std::size_t n, const IntMatrix &z) {
    IntMatrix out(z.size(), std::vector<BigInt>(z.size()));
    if (z.empty()) {
        return out;
    }
    std::int64_t e0 = 0;
    bool any = false;
    for (const auto &row : rows) {
        for (const auto &entry : row) {
            const Dyadic &value = entry.second;
            if (value.mant.sign() != 0) {
                e0 = any ? std::min(e0, value.exp) : value.exp;
                any = true;
            }
        }
    }
    using ScaledRows = std::vector<std::vector<std::pair<std::size_t, BigInt>>>;
    ScaledRows scaled(n);
    for (std::size_t j = 0; j < n; ++j) {
        for (const auto &[k, value] : rows[j]) {
            const BigInt integer = value.mant.is_zero() ? BigInt() : value.mant.shl(value.exp - e0);
            scaled[j].emplace_back(k, integer);
        }
    }
    for (std::size_t c = 0; c < out.size(); ++c) {
        std::vector<BigInt> product(n);
        for (std::size_t j = 0; j < n; ++j) {
            for (const auto &[k, value] : scaled[j]) {
                product[j] = product[j] + value * z[c][k];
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
inline IntMatrix reduced_hessian(const detail::cert::SymCsrView &h, std::size_t n,
                                 const IntMatrix &z) {
    return reduced_hessian(exact_hessian(h, n), n, z);
}

/// Whether a variable has a multiplier z: a nonbasic one, and a basic one with two equal sides
/// (cert::read_terminal_caps()). The kernel keeps none of the second kind.
inline bool has_multiplier(detail::basis::LabelState state, const Held &side) {
    return state == detail::basis::LabelState::kNonbasic ||
           (state == detail::basis::LabelState::kBasic && side.lower == side.upper);
}

/// The first thing that is wrong with x, the labels and y, the slopes apart; empty if nothing is:
///
/// - every value is finite and every label has a state and a side;
/// - bounds of a variable cross by no more than feasibility_tolerance, and so do the sides of a row
///   if they are opened. (Those of another row may cross by twice as much: x has to meet both);
/// - x is in the kernel's box, a nonbasic variable exactly on its side, and no finite side of a row
///   of the caller is exceeded by more than feasibility_tolerance;
/// - a variable with two equal sides is neither superbasic nor temporary;
/// - y_i is 0 for a row with a basic slack. If the two sides of the row differ, it is also 0 where
///   the slack is not nonbasic, and has no wrong sign where it is;
/// - a row with y_i != 0 is within feasibility_tolerance of the side that it stands at, on both
///   sides of it: moved by no more than that, the side passes through x. Neither the size of y_i
///   nor a sum over the rows is asked: the kernel states that sum and has no limit for it
///   (KernelStatus::kOptimal).
inline std::string point_defect(const detail::kernel::KernelInput &in,
                                const detail::kernel::KernelResult &r) {
    using namespace cert_oracle;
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
    for (std::size_t l = 0; l < n + m; ++l) {
        if (r.labels.state[l] > LabelState::kTemporary || r.labels.side[l] > NonbasicSide::kUpper) {
            return named("no such state or side: label", l);
        }
        const double lower = l < n ? in.lower[l] : in.row_lower[l - n];
        const double upper = l < n ? in.upper[l] : in.row_upper[l - n];
        const auto opened = [l](const detail::kernel::SnappedPair &s) {
            return s.opened && s.label == static_cast<Index>(l);
        };
        if (lower > upper && (l < n || std::any_of(r.snapped.begin(), r.snapped.end(), opened)) &&
            dy_cmp(dy_sub(decode(lower), decode(upper)), decode(in.feasibility_tolerance)) > 0) {
            return named("sides that cross by more than the tolerance: label", l);
        }
    }

    for (std::size_t j = 0; j < n; ++j) {
        const Held box = held_box(in, j, r.snapped);
        const LabelState state = r.labels.state[j];
        if (!(box.lower <= r.x[j] && r.x[j] <= box.upper)) {
            return named("outside its box: variable", j);
        }
        if (state == LabelState::kNonbasic &&
            r.x[j] != (r.labels.side[j] == NonbasicSide::kLower ? box.lower : box.upper)) {
            return named("nonbasic and not on its side: variable", j);
        }
        if (box.lower == box.upper &&
            (state == LabelState::kSuperbasic || state == LabelState::kTemporary)) {
            return named("fixed and free: variable", j);
        }
    }

    const std::vector<ExactRow> rows = exact_rows(in, r.x);
    for (std::size_t i = 0; i < m; ++i) {
        for (const bool below : {true, false}) {
            const double side = below ? in.row_lower[i] : in.row_upper[i];
            const bool exists = below ? side > -in.infinite_bound : side < in.infinite_bound;
            if (exists &&
                dy_cmp(rows[i].violation(side, below), decode(in.feasibility_tolerance)) > 0) {
                return named("beyond the tolerance: row", i);
            }
        }
        const LabelState state = r.labels.state[n + i];
        const Held sides =
            held_sides(in, in.row_lower[i], in.row_upper[i], static_cast<Index>(n + i), r.snapped);
        if (state == LabelState::kBasic ||
            (state != LabelState::kNonbasic && sides.lower != sides.upper)) {
            if (y[i] != 0.0) {
                return named("a multiplier without a working side: row", i);
            }
            continue;
        }
        const bool at_lower = r.labels.side[n + i] == NonbasicSide::kLower;
        const double side = at_lower ? sides.lower : sides.upper;
        if (!is_finite(side)) {
            return named("working at a side that does not exist: row", i);
        }
        if (sides.lower != sides.upper && (at_lower ? y[i] < 0.0 : y[i] > 0.0)) {
            return named("a multiplier of the wrong sign: row", i);
        }
        if (y[i] != 0.0 && dy_cmp(dy_abs(dy_sub(rows[i].activity, decode(side))),
                                  decode(in.feasibility_tolerance)) > 0) {
            return named("a multiplier and too far from its side: row", i);
        }
    }
    return {};
}

} // namespace exact_terminal

/// The first thing that is wrong with r as an optimal end, whatever its status says; empty if
/// nothing is: point_defect(), and with g = c + H x, w = g - A'y and
/// m_j = min(optimality_tolerance max(1, |g_j|), price_cap_j), every column by itself and the sums
/// exact:
///
/// - z_j is 0 for a variable without a multiplier (has_multiplier()); for one with, it is w_j
///   rounded to nearest or within m_j;
/// - what is left of w_j beside a multiplier of the right sign is at most 10 m_j, unless the two
///   sides are equal. The rounding of the kernel is no excuse: it has to count that against itself.
///
/// It says nothing about curvature: strict_defect() does.
inline std::string terminal_defect(const detail::kernel::KernelInput &in,
                                   const detail::kernel::KernelResult &r,
                                   const exact_terminal::ExactHessian &rows) {
    using namespace cert_oracle;
    using namespace exact_terminal;
    using detail::basis::NonbasicSide;
    if (std::string defect = point_defect(in, r); !defect.empty()) {
        return defect;
    }
    const auto n = static_cast<std::size_t>(in.a.cols);
    const auto named = [](const char *what, std::size_t k) {
        return std::string(what) + " " + std::to_string(k);
    };
    const std::vector<double> &y = r.row_multipliers;
    const std::vector<double> &z = r.bound_multipliers;
    std::vector<Dyadic> w = gradient(in, r.x, rows);
    const std::vector<Dyadic> limit = column_limits(in, w);
    const std::vector<Dyadic> unit = column_limits(in, w, 1.0);
    for (std::size_t j = 0; j < n; ++j) {
        for (Index t = in.a.col_start[j]; t < in.a.col_start[j + 1]; ++t) {
            const auto k = static_cast<std::size_t>(t);
            const auto i = static_cast<std::size_t>(in.a.row_index[k]);
            w[j] = dy_sub(w[j], dy_mul(decode(in.a.values[k]), decode(y[i])));
        }
    }
    for (std::size_t j = 0; j < n; ++j) {
        const Held box = held_box(in, j, r.snapped);
        if (!has_multiplier(r.labels.state[j], box)) {
            if (z[j] != 0.0) {
                return named("a multiplier without a bound: variable", j);
            }
            if (dy_cmp(dy_abs(w[j]), limit[j]) > 0) {
                return named("a reduced gradient that is not 0: variable", j);
            }
            continue;
        }
        if (!rounds_to(z[j], w[j], unit[j])) {
            return named("a multiplier that is not the reduced gradient: variable", j);
        }
        if (box.lower == box.upper) {
            continue;
        }
        const bool at_lower = r.labels.side[j] == NonbasicSide::kLower;
        if (dy_cmp(at_lower ? dy_neg(w[j]) : w[j], limit[j]) > 0) {
            return named("a reduced gradient of the wrong sign: variable", j);
        }
    }
    return {};
}
inline std::string terminal_defect(const detail::kernel::KernelInput &in,
                                   const detail::kernel::KernelResult &r) {
    return terminal_defect(in, r, exact_terminal::exact_hessian(in.hessian, in.a.cols));
}

/// Whether variable j is in no term of the problem: no cost and no nonzero entry of H or of the
/// rows. A stored 0 is no entry. Along it the objective and the rows are constant.
inline bool in_no_term(const detail::kernel::KernelInput &in, std::size_t j) {
    const auto zero = [](double v) { return v == 0.0; };
    const double *h = in.hessian.values;
    const auto in_low_rank = [&] {
        const detail::cert::LowRankView &low = in.hessian.low_rank;
        const auto vars = static_cast<std::size_t>(low.vars);
        if (j >= vars) {
            return false;
        }
        for (std::size_t k = 0; k < static_cast<std::size_t>(low.p); ++k) {
            if (low.u[k * vars + j] != 0.0) {
                return true;
            }
        }
        for (std::size_t k = 0; k < static_cast<std::size_t>(low.q); ++k) {
            if (low.v[k * vars + j] != 0.0) {
                return true;
            }
        }
        return false;
    };
    return in.cost[j] == 0.0 && !in_low_rank() &&
           (in.hessian.outer == nullptr ||
            std::all_of(h + in.hessian.outer[j], h + in.hessian.outer[j + 1], zero)) &&
           std::all_of(in.a.values.begin() + in.a.col_start[j],
                       in.a.values.begin() + in.a.col_start[j + 1], zero);
}

/// The first thing that keeps x from being what "certified strict" says; empty if it is that:
///
///   For every variable that no side holds, take from its cost its slope: its entry of c + Hx less
///   its column times the returned multipliers. Move onto x every held side that x misses, every
///   other side that x oversteps, and both sides of a pair that crosses (lower above upper, within
///   the tolerance). Each cost then changes by at most 10 times the optimality tolerance times
///   max(1, |its entry of c + Hx|), each side by at most the feasibility tolerance times max(1,
///   |side|), and nothing else is changed. Then x is a strict local minimizer of this QP, among the
///   variables that occur in it. A price cap cuts the change allowed in a cost.
///
/// The solver screens the prices of selected inequalities. Converting a very small row price back
/// to the subproblem's units can put it below the screening threshold. So the size of these prices
/// is no part of the word, and a held side with a small one is not refused for it here.
///
/// This speaks of the variables that occur in the problem: one in no term (in_no_term()) is left
/// aside, wherever it is within its bounds. Their number has to be the one that the result states.
/// The kernel does not count a superbasic one, and gives no word there.
///
/// Of the result only x, the labels and the row multipliers y are read. All of it is exact, and the
/// limits are formed here. A label is fixed if its two sides are both at x after the moves; equal
/// sides that x misses are one side and move together, and so do sides that cross. A variable can
/// move if it is not fixed. For a row that is not fixed y_i counts as 0 unless the row is nonbasic
/// and y_i above the limit, that is |a_ij y_i| above that of some variable j that can move. With
/// these y, a variable j has the slope w_j = g_j - sum_i a_ij y_i, g = c + H x. Asked is:
///   1. x misses no side by more than the feasibility tolerance itself, whatever the size of the
///      side, nor is it farther from the side of a nonbasic label;
///   2. a slope above the limit, w_j or y_i, is that of a nonbasic label and has the sign of its
///      side. That label is held if the slope is above the limit without a price cap too. A fixed
///      one is held, and every other one is free;
///   3. H is positive definite on the steps that keep every held label. The basis serves for these
///      steps only.
///
/// That is enough for ANY labels and ANY y: wrong ones can lose a true word and cannot save a false
/// one. A step v with the row activities A v that the moved sides allow changes the objective, once
/// the slopes within the limit are out of the costs, by
///   sum over the held labels of |slope| |step of the label| + v'Hv / 2,
/// because g'v = sum_j w_j v_j + sum_i y_i (A v)_i for every y, and a fixed label has no step. By 3
/// v'Hv is at least a |v|^2 less b |v| |held part of v|, a > 0. For a small v != 0 the sum is
/// larger than what is lost by b. Sides that were not named only take points away. A slope that
/// only a price cap puts above the limit has the sign of its side, so its label adds nothing below
/// 0.
///
/// WHAT IT DOES NOT PROMISE: the word is about the changed problem. With a small coefficient the
/// objective of the given one can still fall from x: for 2^-30 x0 + x1 = 0 with x1 >= 0 and the
/// costs 2^-28 and 1, x = 0 is strict once the first cost is 0, and as given the objective falls by
/// 3 for every unit of x1.
///
inline std::string strict_defect(const detail::kernel::KernelInput &in,
                                 const detail::kernel::KernelResult &r,
                                 const exact_terminal::ExactHessian &hessian) {
    using namespace exact_terminal;
    using namespace cert_oracle;
    using detail::basis::LabelState;
    const auto n = static_cast<std::size_t>(in.a.cols);
    const auto m = static_cast<std::size_t>(in.a.rows);
    if (r.x.size() != n) {
        return point_defect(in, r);
    }
    const auto named = [](const char *what, std::size_t l) {
        return std::string(what) + ": label " + std::to_string(l);
    };
    const auto at_lower = [&](std::size_t l) {
        return r.labels.side[l] == detail::basis::NonbasicSide::kLower;
    };

    // 1.
    const std::vector<ExactRow> rows = exact_rows(in, r.x);
    const Dyadic tolerance = decode(in.feasibility_tolerance);
    std::vector<std::uint8_t> fixed(n + m);
    std::vector<std::size_t> basic;
    std::vector<std::size_t> others;
    for (std::size_t l = 0; l < n + m; ++l) {
        (r.labels.state[l] == LabelState::kBasic ? basic : others).push_back(l);
        const double lower = l < n ? in.lower[l] : in.row_lower[l - n];
        const double upper = l < n ? in.upper[l] : in.row_upper[l - n];
        const Held side = lower > upper ? Held{lower, upper}
                          : l < n       ? held_box(in, l, {})
                                        : held_sides(in, lower, upper, static_cast<Index>(l), {});
        const Dyadic at = l < n ? decode(r.x[l]) : rows[l - n].activity;
        // How far x is outside; a side that does not exist is never met.
        const Dyadic far = decode(-1.0);
        const Dyadic below = is_finite(side.lower) ? dy_sub(decode(side.lower), at) : far;
        const Dyadic above = is_finite(side.upper) ? dy_sub(at, decode(side.upper)) : far;
        if (dy_cmp(below, tolerance) > 0 || dy_cmp(above, tolerance) > 0) {
            return named("beyond the tolerance of a side", l);
        }
        const bool nonbasic = r.labels.state[l] == LabelState::kNonbasic;
        if (nonbasic && (!is_finite(at_lower(l) ? side.lower : side.upper) ||
                         dy_cmp(dy_abs(at_lower(l) ? below : above), tolerance) > 0)) {
            return named("not at its side", l);
        }
        // The side of a nonbasic label is moved onto x also if x is inside.
        fixed[l] =
            side.lower >= side.upper || ((dy_sign(below) >= 0 || (nonbasic && at_lower(l))) &&
                                         (dy_sign(above) >= 0 || (nonbasic && !at_lower(l))));
    }

    // The columns of [A -I], first those of the basis: D [I, B^-1 (the others)].
    if (basic.size() != m) {
        return "not one basic label for each row";
    }
    const std::vector<double> a = dense_rows(in);
    std::optional<IntMatrix> all = solve_with_basis(in, basic, others);
    if (!all) {
        return "a singular basis";
    }
    IntMatrix &solved = *all;

    // 2. The slopes, with y counted as said above.
    std::vector<Dyadic> slope = gradient(in, r.x, hessian);
    const std::vector<Dyadic> limit = column_limits(in, slope);
    const std::vector<Dyadic> side_limit = column_limits(in, slope, 10.0, false);
    slope.resize(n + m, dy_zero());
    std::vector<std::uint8_t> above(n + m);
    std::vector<std::uint8_t> capped_above(n + m);
    for (std::size_t i = 0; i < m; ++i) {
        const std::size_t l = n + i;
        const Dyadic y = decode(r.row_multipliers[i]);
        for (std::size_t j = 0; j < n; ++j) {
            if (a[i * n + j] != 0.0 && fixed[j] == 0) {
                const Dyadic part = dy_abs(dy_mul(decode(a[i * n + j]), y));
                above[l] |= dy_cmp(part, side_limit[j]) > 0 ? 1 : 0;
                capped_above[l] |= dy_cmp(part, limit[j]) > 0 ? 1 : 0;
            }
        }
        above[l] &= r.labels.state[l] == LabelState::kNonbasic ? 1 : 0;
        capped_above[l] &= r.labels.state[l] == LabelState::kNonbasic ? 1 : 0;
        if (fixed[l] == 0 && capped_above[l] == 0) {
            continue;
        }
        slope[l] = y;
        for (std::size_t j = 0; j < n; ++j) {
            slope[j] = dy_sub(slope[j], dy_mul(decode(a[i * n + j]), y));
        }
    }
    for (std::size_t l = 0; l < n + m; ++l) {
        if (l < n) {
            above[l] = dy_cmp(dy_abs(slope[l]), side_limit[l]) > 0 ? 1 : 0;
            capped_above[l] = dy_cmp(dy_abs(slope[l]), limit[l]) > 0 ? 1 : 0;
        }
        if (fixed[l] != 0 || capped_above[l] == 0) {
            continue;
        }
        if (r.labels.state[l] != LabelState::kNonbasic) {
            return named("a free slope above the tolerance", l);
        }
        if ((dy_sign(slope[l]) > 0) != at_lower(l)) {
            return named("a slope of the wrong sign", l);
        }
    }

    // 3. The free labels beside the basis, and their columns moved together.
    std::vector<std::size_t> free;
    detail::cert::Index aside = 0;
    for (std::size_t c = 0; c < others.size(); ++c) {
        const std::size_t l = others[c];
        if (fixed[l] == 0 && l < n && in_no_term(in, l)) {
            ++aside;
        } else if (fixed[l] == 0 && above[l] == 0) {
            for (std::size_t k = 0; k < m; ++k) {
                solved[k][m + free.size()] = solved[k][m + c]; // free.size() <= c
            }
            free.push_back(l);
        }
    }
    if (r.finished && r.finished->evidence.columns_aside != aside) {
        return "another number of variables in no term";
    }
    return positive_definite(reduced_hessian(hessian, n, free_directions(n, solved, basic, free)))
               ? ""
               : "a reduced Hessian that is not positive definite";
}
inline std::string strict_defect(const detail::kernel::KernelInput &in,
                                 const detail::kernel::KernelResult &r) {
    return strict_defect(in, r, exact_terminal::exact_hessian(in.hessian, in.a.cols));
}

} // namespace hven::kernel_test

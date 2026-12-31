// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

#pragma once

// What "optimal" says without a proof of the second order, judged from the caller's data and from
// what is returned, in integer arithmetic and without a function of the kernel.

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "qp/support/exact_terminal.h"

namespace hven::kernel_test {

/// The sentence that is judged:
///
///   The returned x, y and z pass the first-order tests of a finished point, column by column, and
///   H is diagonal without a negative entry, or the caller declared it convex and its whole H, or
///   above kMostDeclaredVariables nonempty rows only its diagonal, is semidefinite apart from a
///   violation of at most 2^-46 times the largest diagonal entry of S, or a Cholesky factorization
///   in double precision of the reduced Hessian over all free labels
///   and over the list J together gave every pivot above its rounding. The first-order part and
///   the declared curvature are exact; the factorization is no proof.
///
/// With g = c + H x, the limit of a slope is 10 min(optimality_tolerance max(1, |g_j|),
/// price_cap_j), and the limit of a weak side is the same without the cap. J holds
///   every temporary label,
///   every nonbasic variable, unless z_j has the sign of its side and |z_j| is above the limit, and
///   every nonbasic row i with a column j that is not fixed and has an entry in it, unless y_i has
///   the sign of its side and |a_ij y_i| is above the limit of EVERY such j. Where it is not, x_j
///   can leave the row at a slope that is within its limit.
/// At the limit it is not above.
/// A label with two equal sides is fixed and not in J, nor is a variable in no term (in_no_term()).
///
/// A FALSE WORD is a failure:
///   - point_defect() finds something, or a column fails. With w = g - A'y, exact: the part of w_j
///     that no multiplier can take, all of it without a side and the wrong sign at one, is above
///     the limit of j; z_j is not 0 without a side; or at one it is neither the nearest double to
///     w_j nor within a tenth of that limit of it. J is read from z, so a z that is too large would
///     hide a weak side. The sign of z is no test of its own: the nearest double of a slope at the
///     limit can be above it;
///   - what the word rests on is not there: H has another entry, or nothing was declared;
///   - the list of the kernel has a label twice, or one that cannot be in J, or lacks one of J. The
///     kernel may name more than J, because it rounds its limit up: that only asks for more;
///   - "certified", if strict_defect() refuses it;
///   - declared convex where the exact H has a violation above that bound; above the size only a
///     diagonal violation is seen.
///
/// A MISS is not one, and is counted apart: the reduced Hessian over the superbasic labels and the
/// list is not positive definite. A factorization in double can pass all the same.
///
/// WHAT THIS CANNOT SEE: whether the factorization was made, over which labels, and what its pivots
/// were. A kernel that never factorizes gives misses here and no false word. `lost_bits` tells the
/// two apart as far as that is possible: how many leading bits of the terms cancel along a
/// direction d != 0 with d'Hd <= 0. Sparse and low-rank magnitudes are summed before they cancel.
/// Where few do, rounding of d'Hd alone does not explain the word. That is no proof of a fault: the
/// kernel rounds the entries of Z'HZ before the labels are combined, which this size does not see,
/// and a nearly singular basis gives a wrong direction. Such a case is to be read. Nor is it seen
/// that the pivots of a positive definite matrix can be too small for the test of the kernel.
///
/// NOT BUILT OUT, because the kernel makes no such end: a basic variable with two equal sides has
/// its multiplier read, but the reduced Hessian still moves it.
struct OptimalReading {
    enum class Reduced : std::uint8_t {
        kNotAsked, ///< a false word, or no factorization is behind the word
        kPositiveDefinite,
        kMiss,
        kNoBasis,   ///< the basis is singular: there is no reduced Hessian to look at
        kNotLooked, ///< larger than kMostWork
    };
    enum class Declared : std::uint8_t {
        kNotAsked, ///< no accepted declaration is behind the word
        kSemidefinite,
        kIndefinite,
        kNotLooked, ///< above kMostDeclaredVariables with an entry; no diagonal violation found
    };
    std::string false_word; ///< empty: none
    Reduced reduced = Reduced::kNotAsked;
    /// Of a miss; no value if d'Hd = 0. The least over the directions that were tried.
    std::optional<std::int64_t> lost_bits;
    Declared declared = Declared::kNotAsked;
    /// Of an indefinite declaration: the largest k in [20, 60] with H + 2^-k s I PSD, s the
    /// largest diagonal entry of S; none if no such k exists.
    std::optional<int> declared_k;
    std::vector<Index> weak; ///< J, ascending
};

/// The rows squared times the rows and free labels, and the cube of the free labels: the products
/// of the two eliminations. A double: no product of sizes wraps. strict_defect() has no limit.
inline constexpr double kMostWork = 0x1p18;
/// Above this many nonempty rows only the diagonal is read; other indefiniteness is not seen.
inline constexpr std::size_t kMostDeclaredVariables = 64;
inline bool too_large(double rows, double free) {
    return rows * rows * (rows + free) > kMostWork || free * free * free > kMostWork;
}

namespace exact_optimal {

using namespace exact_terminal;
using detail::basis::LabelState;
using detail::basis::NonbasicSide;

/// J, and the first column that fails.
struct Weak {
    std::vector<Index> labels;
    std::string defect;
};
inline Weak weakly_held(const detail::kernel::KernelInput &in,
                        const detail::kernel::KernelResult &r, const ExactHessian &rows) {
    using namespace cert_oracle;
    const auto n = static_cast<std::size_t>(in.a.cols);
    const auto m = static_cast<std::size_t>(in.a.rows);
    const std::vector<Dyadic> g = gradient(in, r.x, rows);
    const std::vector<Dyadic> limit = column_limits(in, g);
    const std::vector<Dyadic> side_limit = column_limits(in, g, 10.0, false);
    const std::vector<Dyadic> rounding = column_limits(in, g, 1.0);
    std::vector<std::uint8_t> fixed(n + m);
    std::vector<std::uint8_t> priced(n + m); // of variables: has_multiplier()
    for (std::size_t l = 0; l < n + m; ++l) {
        const Held side = l < n ? held_box(in, l, r.snapped)
                                : held_sides(in, in.row_lower[l - n], in.row_upper[l - n],
                                             static_cast<Index>(l), r.snapped);
        fixed[l] = side.lower == side.upper ? 1 : 0;
        priced[l] = has_multiplier(r.labels.state[l], side) ? 1 : 0;
    }
    const auto wrong = [&](const Dyadic &v, std::size_t l) { // the part of the wrong sign
        return r.labels.side[l] == NonbasicSide::kLower ? dy_neg(v) : v;
    };
    std::vector<std::uint8_t> weak(n + m);
    std::vector<Dyadic> w = g;
    for (std::size_t j = 0; j < n; ++j) {
        weak[j] =
            dy_cmp(dy_neg(wrong(decode(r.bound_multipliers[j]), j)), side_limit[j]) > 0 ? 0 : 1;
        for (Index t = in.a.col_start[j]; t < in.a.col_start[j + 1]; ++t) {
            const auto k = static_cast<std::size_t>(t);
            const auto i = static_cast<std::size_t>(in.a.row_index[k]);
            const Dyadic y = decode(r.row_multipliers[i]);
            const Dyadic part = dy_mul(decode(in.a.values[k]), y);
            w[j] = dy_sub(w[j], part);
            const bool holds =
                dy_sign(wrong(y, n + i)) < 0 && dy_cmp(dy_abs(part), side_limit[j]) > 0;
            if (fixed[j] == 0 && in.a.values[k] != 0.0 && !holds) {
                weak[n + i] = 1;
            }
        }
    }
    Weak out;
    for (std::size_t l = 0; l < n + m; ++l) {
        const LabelState state = r.labels.state[l];
        const std::string label = ": variable " + std::to_string(l);
        if (l < n && out.defect.empty()) {
            const double z = r.bound_multipliers[l];
            if (fixed[l] == 0 &&
                dy_cmp(priced[l] != 0 ? wrong(w[l], l) : dy_abs(w[l]), limit[l]) > 0) {
                out.defect = "beyond the limit of its column" + label;
            } else if (priced[l] == 0 && z != 0.0) {
                out.defect = "a multiplier without a bound" + label;
            } else if (priced[l] != 0 && !rounds_to(z, w[l], rounding[l])) {
                out.defect = "a multiplier too far from the slope of its column" + label;
            }
        }
        const bool asked =
            state == LabelState::kTemporary || (state == LabelState::kNonbasic && weak[l] != 0);
        if (asked && fixed[l] == 0 && !(l < n && in_no_term(in, l))) {
            out.labels.push_back(static_cast<Index>(l));
        }
    }
    return out;
}

/// What is wrong with the list that the kernel gives for J.
inline std::string list_defect(const detail::kernel::KernelResult &r,
                               const std::vector<Index> &weak, const std::vector<Index> &reported) {
    std::vector<std::uint8_t> named(r.labels.state.size());
    for (const Index l : reported) {
        const std::string label = ": label " + std::to_string(l);
        if (l < 0 || static_cast<std::size_t>(l) >= named.size()) {
            return "in the list and none" + label;
        }
        const auto at = static_cast<std::size_t>(l);
        if (named[at] != 0) {
            return "twice in the list" + label;
        }
        named[at] = 1;
        if (r.labels.state[at] == LabelState::kBasic ||
            r.labels.state[at] == LabelState::kSuperbasic) {
            return "in the list and at no side" + label;
        }
    }
    for (const Index l : weak) {
        if (named[static_cast<std::size_t>(l)] == 0) {
            return "weakly held and not in the list: label " + std::to_string(l);
        }
    }
    return {};
}

/// Whether no entry off the diagonal is other than 0 and none on it is below 0.
inline bool is_diagonal_and_convex(const ExactHessian &rows) {
    for (std::size_t i = 0; i < rows.size(); ++i) {
        for (const auto &[j, value] : rows[i]) {
            if (j == i ? cert_oracle::dy_sign(value) < 0 : cert_oracle::dy_sign(value) != 0) {
                return false;
            }
        }
    }
    return true;
}
inline bool is_diagonal_and_convex(const detail::cert::SymCsrView &h, std::size_t n) {
    return is_diagonal_and_convex(exact_hessian(h, n));
}

/// The leading bits that cancel between the sparse and low-rank terms of d'Hd; none if it is 0.
/// A factor term has magnitude theta_k |u_k'd| (|u_k|'|d|), or |v_k'd| (|v_k|'|d|).
inline std::optional<std::int64_t> lost_bits(const detail::cert::SymCsrView &h,
                                             const ExactHessian &rows,
                                             const std::vector<BigInt> &d) {
    using namespace cert_oracle;
    Dyadic sum = dy_zero();
    Dyadic size = dy_zero();
    for (std::size_t i = 0; i < rows.size(); ++i) {
        for (const auto &[j, value] : rows[i]) {
            sum = dy_add(sum, dy_mul(value, Dyadic{d[i] * d[j], 0}));
        }
    }
    if (h.outer != nullptr) {
        for (std::size_t i = 0; i < d.size(); ++i) {
            for (Index t = h.outer[i]; t < h.outer[i + 1]; ++t) {
                const auto j = static_cast<std::size_t>(h.inner[t]);
                const Dyadic term = dy_mul(decode(h.values[t]), Dyadic{d[i] * d[j], 0});
                size = dy_add(size, dy_abs(term));
            }
        }
    }
    const detail::cert::LowRankView &low = h.low_rank;
    const auto vars = static_cast<std::size_t>(low.vars);
    for (std::size_t k = 0; k < static_cast<std::size_t>(low.p); ++k) {
        Dyadic projection = dy_zero();
        Dyadic absolute = dy_zero();
        for (std::size_t i = 0; i < vars; ++i) {
            const Dyadic u = decode(low.u[k * vars + i]);
            projection = dy_add(projection, dy_mul(u, Dyadic{d[i], 0}));
            absolute = dy_add(absolute, dy_mul(dy_abs(u), Dyadic{d[i].abs(), 0}));
        }
        const Dyadic term = dy_mul(dy_abs(projection), absolute);
        size = dy_add(size, dy_mul(decode(low.theta[k]), term));
    }
    for (std::size_t k = 0; k < static_cast<std::size_t>(low.q); ++k) {
        Dyadic projection = dy_zero();
        Dyadic absolute = dy_zero();
        for (std::size_t i = 0; i < vars; ++i) {
            const Dyadic v = decode(low.v[k * vars + i]);
            projection = dy_add(projection, dy_mul(v, Dyadic{d[i], 0}));
            absolute = dy_add(absolute, dy_mul(dy_abs(v), Dyadic{d[i].abs(), 0}));
        }
        size = dy_add(size, dy_mul(dy_abs(projection), absolute));
    }
    if (dy_sign(sum) == 0) {
        return std::nullopt;
    }
    return dy_log2_floor(size) - dy_log2_floor(dy_abs(sum));
}
inline std::optional<std::int64_t> lost_bits(const detail::cert::SymCsrView &h,
                                             const std::vector<BigInt> &d) {
    return lost_bits(h, exact_hessian(h, d.size()), d);
}

/// H on its nonempty rows, at one integer scale, with 2^-k s on the diagonal if k is given.
inline IntMatrix integer_hessian(const ExactHessian &rows, const std::vector<std::size_t> &active,
                                 const Dyadic &s, std::optional<int> k) {
    using namespace cert_oracle;
    const std::size_t n = active.size();
    std::vector<std::size_t> at(rows.size(), n);
    for (std::size_t i = 0; i < n; ++i) {
        at[active[i]] = i;
    }
    Dyadic shift = s;
    if (k) {
        shift.exp -= *k;
    }
    std::int64_t e0 = 0;
    bool any = false;
    const auto include = [&](const Dyadic &v) {
        if (!v.mant.is_zero()) {
            e0 = any ? std::min(e0, v.exp) : v.exp;
            any = true;
        }
    };
    for (const std::size_t i : active) {
        for (const auto &[j, value] : rows[i]) {
            (void)j;
            include(value);
        }
    }
    if (k) {
        include(shift);
    }
    IntMatrix out(n, std::vector<BigInt>(n));
    const auto integer = [&](const Dyadic &v) {
        return v.mant.is_zero() ? BigInt() : v.mant.shl(v.exp - e0);
    };
    for (std::size_t i = 0; i < n; ++i) {
        for (const auto &[j, value] : rows[active[i]]) {
            if (at[j] < n) {
                out[i][at[j]] = out[i][at[j]] + integer(value);
            }
        }
        if (k) {
            out[i][i] = out[i][i] + integer(shift);
        }
    }
    return out;
}

/// The exact curvature behind a declaration, and a violation small enough to be only counted.
inline void read_declared(const detail::cert::SymCsrView &h, const ExactHessian &rows,
                          OptimalReading &out) {
    using namespace cert_oracle;
    using Declared = OptimalReading::Declared;
    std::vector<std::size_t> active;
    for (std::size_t i = 0; i < rows.size(); ++i) {
        const auto nonzero = [](const auto &entry) { return dy_sign(entry.second) != 0; };
        if (std::any_of(rows[i].begin(), rows[i].end(), nonzero)) {
            active.push_back(i);
        }
    }
    Dyadic s = dy_zero();
    if (h.outer != nullptr) {
        for (std::size_t i = 0; i < rows.size(); ++i) {
            for (Index t = h.outer[i]; t < h.outer[i + 1]; ++t) {
                if (static_cast<std::size_t>(h.inner[t]) == i) {
                    const Dyadic diagonal = decode(h.values[t]);
                    if (dy_cmp(diagonal, s) > 0) {
                        s = diagonal;
                    }
                }
            }
        }
    }
    if (active.size() > kMostDeclaredVariables) {
        Dyadic shift = s;
        shift.exp -= 46;
        for (std::size_t i = 0; i < rows.size(); ++i) {
            Dyadic diagonal = dy_zero();
            for (const auto &[j, value] : rows[i]) {
                if (j == i) {
                    diagonal = dy_add(diagonal, value);
                }
            }
            if (dy_sign(dy_add(diagonal, shift)) < 0) {
                out.declared = Declared::kIndefinite;
                out.false_word = "declared convex and is not";
                return;
            }
        }
        out.declared = Declared::kNotLooked;
        return;
    }
    if (is_psd(integer_hessian(rows, active, s, std::nullopt))) {
        out.declared = Declared::kSemidefinite;
        return;
    }
    out.declared = Declared::kIndefinite;
    for (int k = 60; k >= 20; --k) {
        if (is_psd(integer_hessian(rows, active, s, k))) {
            out.declared_k = k;
            break;
        }
    }
    if (!out.declared_k || *out.declared_k < 46) {
        out.false_word = "declared convex and is not";
    }
}

/// Reads M = D^2 Z'HZ. If it is not positive definite: the directions tried are each free label
/// alone, each pair of them with a negative minor, and the one of the first leading minor that is
/// not above 0.
inline void read_reduced(const detail::cert::SymCsrView &h, const ExactHessian &rows,
                         const IntMatrix &z, const IntMatrix &reduced, OptimalReading &out) {
    using Reduced = OptimalReading::Reduced;
    if (positive_definite(reduced)) {
        out.reduced = Reduced::kPositiveDefinite;
        return;
    }
    out.reduced = Reduced::kMiss;
    const auto ask = [&](const std::vector<BigInt> &v) {
        std::vector<BigInt> d(z.front().size());
        for (std::size_t c = 0; c < v.size(); ++c) {
            for (std::size_t j = 0; j < d.size(); ++j) {
                d[j] = d[j] + v[c] * z[c][j];
            }
        }
        const std::optional<std::int64_t> lost = lost_bits(h, rows, d);
        if (lost && (!out.lost_bits || *lost < *out.lost_bits)) {
            out.lost_bits = lost;
        }
    };
    bool found = false;
    for (std::size_t k = 0; k < reduced.size(); ++k) {
        if (reduced[k][k].sign() <= 0) {
            std::vector<BigInt> alone(k + 1);
            alone[k] = BigInt(1);
            ask(alone);
        }
        for (std::size_t i = 0; i < k; ++i) { // with (p, q; q, s) (-q, p) or (s, -q), or (1, +-1)
            const BigInt &p = reduced[i][i];
            const BigInt &q = reduced[i][k];
            const BigInt &s = reduced[k][k];
            if (p.sign() >= 0 && s.sign() >= 0 && (p * s - q * q).sign() < 0) {
                std::vector<BigInt> pair(k + 1);
                pair[i] = p.sign() > 0 ? -q : s.sign() > 0 ? s : BigInt(1);
                pair[k] = p.sign() > 0 ? p : s.sign() > 0 ? -q : BigInt(-q.sign());
                ask(pair);
            }
        }
        IntMatrix leading(k + 1);
        for (std::size_t i = 0; i <= k; ++i) {
            leading[i].assign(reduced[i].begin(),
                              reduced[i].begin() + static_cast<std::ptrdiff_t>(k + 1));
        }
        if (found || positive_definite(leading)) {
            continue;
        }
        // The rows before k are positive definite: (-D M^-1 m, D), m the rest of column k.
        found = true;
        leading.pop_back();
        std::vector<BigInt> v(k + 1);
        if (eliminate_basis(leading)) {
            v[k] = k == 0 ? BigInt(1) : leading[0][0];
            for (std::size_t i = 0; i < k; ++i) {
                v[i] = -leading[i][k];
            }
            ask(v);
        }
    }
}

} // namespace exact_optimal

/// Judges an end that is called optimal under the rules by column. From r it reads x, the two
/// multipliers, the labels and the snapped pairs; `report` and `list` are what the kernel says that
/// the word rests on, and its J. Without a list (nullptr) only a word that rests on the entries of
/// H or on the declaration can be right.
inline OptimalReading judge_optimal(const detail::kernel::KernelInput &in,
                                    const detail::kernel::KernelResult &r,
                                    detail::cert::SecondOrder report,
                                    const std::vector<Index> *list) {
    using namespace exact_optimal;
    using detail::cert::SecondOrder;
    using Reduced = OptimalReading::Reduced;
    const auto n = static_cast<std::size_t>(in.a.cols);
    const auto m = static_cast<std::size_t>(in.a.rows);
    OptimalReading out;
    out.false_word = point_defect(in, r);
    if (!out.false_word.empty()) {
        return out;
    }
    const ExactHessian rows = exact_hessian(in.hessian, n);
    Weak weak = weakly_held(in, r, rows);
    out.weak = std::move(weak.labels);
    out.false_word = std::move(weak.defect);
    if (out.false_word.empty() && list != nullptr) {
        out.false_word = list_defect(r, out.weak, *list);
    }
    if (!out.false_word.empty()) {
        return out;
    }
    switch (report) {
    case SecondOrder::kConvex:
        out.false_word =
            is_diagonal_and_convex(rows) ? "" : "H is not diagonal without a negative entry";
        return out;
    case SecondOrder::kDeclared:
        if (!in.convex_declared) {
            out.false_word = "nothing was declared";
        } else {
            read_declared(in.hessian, rows, out);
        }
        return out;
    case SecondOrder::kCertified:
        out.false_word = list == nullptr ? "no list" : strict_defect(in, r, rows);
        return out;
    case SecondOrder::kIndicated:
        out.false_word = list == nullptr ? "no list" : "";
        break;
    default:
        out.false_word = "optimal without a statement of the second order";
    }
    if (!out.false_word.empty()) {
        return out;
    }

    std::vector<std::size_t> basic;
    std::vector<std::size_t> free;
    for (std::size_t l = 0; l < n + m; ++l) {
        if (r.labels.state[l] == LabelState::kBasic) {
            basic.push_back(l);
        } else if (r.labels.state[l] == LabelState::kSuperbasic ||
                   std::find(list->begin(), list->end(), static_cast<Index>(l)) != list->end()) {
            free.push_back(l);
        }
    }
    if (basic.size() != m) {
        out.false_word = "not one basic label for each row";
        return out;
    }
    if (too_large(static_cast<double>(m), static_cast<double>(free.size()))) {
        out.reduced = Reduced::kNotLooked;
        return out;
    }
    const std::optional<IntMatrix> solved = solve_with_basis(in, basic, free);
    if (!solved) {
        out.reduced = Reduced::kNoBasis;
        return out;
    }
    const IntMatrix z = free_directions(n, *solved, basic, free);
    read_reduced(in.hessian, rows, z, reduced_hessian(rows, n, z), out);
    return out;
}

} // namespace hven::kernel_test

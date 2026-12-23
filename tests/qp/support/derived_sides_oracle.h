// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// Rows by their stored entries, and an exact check of sides that are said to follow from them.

#pragma once

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <vector>

#include <hven/detail/qp/kernel/derived_sides.h>

#include "qp/support/cert_exact_oracle.h"

namespace hven::kernel_test {

struct StoredRows {
    struct Entry {
        std::size_t column;
        double value; // 0 is stored too
    };
    std::vector<std::int64_t> start{0};
    std::vector<std::int64_t> column;
    std::vector<double> value;
    std::vector<int> exponent;
    std::vector<double> row_lower;
    std::vector<double> row_upper;
    std::vector<double> lower; // the box
    std::vector<double> upper;
    double tolerance = 1e-9;
    double infinite_bound = 1e20;

    void row(double least, const std::vector<Entry> &entries, double most, int k = 0) {
        for (const Entry &e : entries) {
            column.push_back(static_cast<std::int64_t>(e.column));
            value.push_back(std::ldexp(e.value, k));
        }
        start.push_back(static_cast<std::int64_t>(column.size()));
        exponent.push_back(k);
        row_lower.push_back(least);
        row_upper.push_back(most);
    }
    [[nodiscard]] detail::cert::DerivedSides derive() const {
        return detail::cert::derive_sides({start, column, value, {}, {}, exponent}, row_lower,
                                          row_upper, lower, upper, infinite_bound, tolerance);
    }

    // Whether no point that the row test accepts in the row i and that lies in `box` is beyond v:
    // above it in the column k, or below it. With t = the terms at the ends where each is
    // smallest, that is t_k - gamma |t_k| >= b + ftol + gamma |b| + w - sum (t_j - gamma |t_j|),
    // times 2^53 - n - 1, where gamma = (n + 1) / (2^53 - n - 1).
    struct Box {
        const std::vector<double> &lower;
        const std::vector<double> &upper;
    };
    [[nodiscard]] bool bounds(std::size_t i, std::size_t k, bool above, double v, Box box) const {
        using namespace cert_oracle;
        const auto first = static_cast<std::size_t>(start[i]);
        const auto last = static_cast<std::size_t>(start[i + 1]);
        const double count = static_cast<double>(last - first);
        const Dyadic up = decode(count + 1.0);
        const Dyadic rest = decode(0x1p53 - (count + 1.0));
        const auto reduced = [&](const Dyadic &t) {
            return dy_sub(dy_mul(rest, t), dy_mul(up, dy_abs(t)));
        };
        double sign = 0.0;
        for (std::size_t t = first; t < last; ++t) {
            if (static_cast<std::size_t>(column[t]) == k && value[t] != 0.0) {
                sign = (value[t] > 0.0) == above ? 1.0 : -1.0;
            }
        }
        const double side = sign > 0.0 ? row_upper[i] : row_lower[i];
        if (sign == 0.0 || !(std::abs(side) < infinite_bound)) {
            return false;
        }
        const Dyadic b = decode(sign * side);
        Dyadic norm1 = decode(count);
        Dyadic left = dy_zero();
        for (std::size_t t = first; t < last; ++t) {
            const double a = sign * std::ldexp(value[t], -exponent[i]);
            const auto j = static_cast<std::size_t>(column[t]);
            const double x = j == k ? v : (a > 0.0 ? box.lower[j] : box.upper[j]);
            norm1 = dy_add(norm1, dy_abs(decode(a)));
            if (a == 0.0) {
                continue;
            }
            if (!(std::abs(x) < infinite_bound)) {
                return false;
            }
            left = dy_add(left, reduced(dy_mul(decode(a), decode(x))));
        }
        const Dyadic underflow = dy_mul(norm1, decode(std::numeric_limits<double>::denorm_min()));
        const Dyadic right = dy_add(dy_mul(rest, dy_add(dy_add(b, decode(tolerance)), underflow)),
                                    dy_mul(up, dy_abs(b)));
        return dy_cmp(left, right) >= 0;
    }

    // The same for a square block: rows with two sides, and columns such that every other column in
    // these rows has two sides in the box. With the exact inverse C of the block, |x - C m| <= |C|
    // rho + E |x| and E = |C| diag(gamma) |D|, which bounds |x| twice: first every coordinate by
    // the same number, then each by its own. Everything is multiplied by its denominators.
    [[nodiscard]] bool block_bounds(const std::vector<std::size_t> &rows,
                                    const std::vector<std::size_t> &columns, std::size_t k,
                                    bool above, double v, Box box) const {
        using namespace cert_oracle;
        const std::size_t s = rows.size();
        const auto two = [](const Dyadic &x) { return dy_mul(decode(2.0), x); };
        std::vector<std::vector<Dyadic>> d(s, std::vector<Dyadic>(s, dy_zero()));
        std::vector<Dyadic> count(s, dy_zero());
        std::vector<Dyadic> rest(s, dy_zero()); // gamma_i = count_i / rest_i
        std::vector<Dyadic> most(s, dy_zero()); // times rest_i
        std::vector<Dyadic> least(s, dy_zero());
        for (std::size_t p = 0; p < s; ++p) {
            const std::size_t i = rows[p];
            const auto first = static_cast<std::size_t>(start[i]);
            const auto last = static_cast<std::size_t>(start[i + 1]);
            if (!(std::abs(row_lower[i]) < infinite_bound) ||
                !(std::abs(row_upper[i]) < infinite_bound)) {
                return false;
            }
            count[p] = decode(static_cast<double>(last - first) + 1.0);
            rest[p] = decode(0x1p53 - (static_cast<double>(last - first) + 1.0));
            Dyadic norm1 = decode(static_cast<double>(last - first));
            Dyadic high = dy_zero(); // of the other terms, reduced by their rounding
            Dyadic low = dy_zero();
            for (std::size_t t = first; t < last; ++t) {
                const double a = std::ldexp(value[t], -exponent[i]);
                const auto j = static_cast<std::size_t>(column[t]);
                norm1 = dy_add(norm1, dy_abs(decode(a)));
                const auto at = std::find(columns.begin(), columns.end(), j);
                if (at != columns.end()) {
                    d[p][static_cast<std::size_t>(at - columns.begin())] = decode(a);
                } else if (a != 0.0) {
                    if (!(std::abs(box.lower[j]) < infinite_bound) ||
                        !(std::abs(box.upper[j]) < infinite_bound)) {
                        return false;
                    }
                    const Dyadic small =
                        dy_mul(decode(a), decode(a > 0.0 ? box.lower[j] : box.upper[j]));
                    const Dyadic large =
                        dy_mul(decode(a), decode(a > 0.0 ? box.upper[j] : box.lower[j]));
                    low = dy_add(low,
                                 dy_sub(dy_mul(rest[p], small), dy_mul(count[p], dy_abs(small))));
                    high = dy_add(high,
                                  dy_add(dy_mul(rest[p], large), dy_mul(count[p], dy_abs(large))));
                }
            }
            const auto wide = [&](double side) {
                const Dyadic underflow =
                    dy_mul(norm1, decode(std::numeric_limits<double>::denorm_min()));
                return dy_add(dy_mul(rest[p], dy_add(decode(tolerance), underflow)),
                              dy_mul(count[p], dy_abs(decode(side))));
            };
            most[p] =
                dy_sub(dy_add(dy_mul(rest[p], decode(row_upper[i])), wide(row_upper[i])), low);
            least[p] =
                dy_sub(dy_sub(dy_mul(rest[p], decode(row_lower[i])), wide(row_lower[i])), high);
        }
        // C = adjugate / determinant.
        std::vector<std::size_t> all(s);
        for (std::size_t p = 0; p < s; ++p) {
            all[p] = p;
        }
        const Dyadic det = determinant(d, all, all);
        if (dy_sign(det) == 0) {
            return false;
        }
        std::vector<std::vector<Dyadic>> c(s, std::vector<Dyadic>(s, dy_zero()));
        for (std::size_t a = 0; a < s; ++a) {
            for (std::size_t p = 0; p < s; ++p) {
                std::vector<std::size_t> r = all;
                std::vector<std::size_t> q = all;
                r.erase(r.begin() + static_cast<std::ptrdiff_t>(p));
                q.erase(q.begin() + static_cast<std::ptrdiff_t>(a));
                const Dyadic minor = determinant(d, r, q);
                c[a][p] = (a + p) % 2 == (dy_sign(det) > 0 ? 0U : 1U) ? minor : dy_neg(minor);
            }
        }
        Dyadic one = dy_abs(det);                   // the common denominator of z, r and E
        std::vector<Dyadic> others(s, decode(1.0)); // the product of the other rest_i
        for (std::size_t p = 0; p < s; ++p) {
            one = dy_mul(one, rest[p]);
            for (std::size_t q = 0; q < s; ++q) {
                others[p] = q == p ? others[p] : dy_mul(others[p], rest[q]);
            }
        }
        std::vector<Dyadic> z(s, dy_zero()); // twice C m
        std::vector<Dyadic> r(s, dy_zero()); // twice |C| rho
        std::vector<std::vector<Dyadic>> e(s, std::vector<Dyadic>(s, dy_zero()));
        const auto larger = [](const Dyadic &x, const Dyadic &y) {
            return dy_cmp(x, y) >= 0 ? x : y;
        };
        Dyadic size = dy_zero();
        Dyadic sum = dy_zero();
        for (std::size_t a = 0; a < s; ++a) {
            Dyadic total = dy_zero();
            for (std::size_t p = 0; p < s; ++p) {
                const Dyadic factor = dy_mul(c[a][p], others[p]);
                z[a] = dy_add(z[a], dy_mul(factor, dy_add(most[p], least[p])));
                r[a] = dy_add(r[a],
                              dy_mul(dy_abs(factor), larger(dy_sub(most[p], least[p]), dy_zero())));
                for (std::size_t b = 0; b < s; ++b) {
                    e[a][b] =
                        dy_add(e[a][b], dy_mul(dy_mul(dy_abs(factor), count[p]), dy_abs(d[p][b])));
                }
            }
            for (std::size_t b = 0; b < s; ++b) {
                total = dy_add(total, e[a][b]);
            }
            size = larger(size, dy_add(dy_abs(z[a]), r[a]));
            sum = larger(sum, total);
        }
        const Dyadic left = dy_sub(one, sum);
        if (dy_sign(left) <= 0) {
            return false;
        }
        const auto k_at = static_cast<std::size_t>(std::find(columns.begin(), columns.end(), k) -
                                                   columns.begin());
        // |x_b| <= own / (2 one left) for each b, and then x_k.
        Dyadic error = dy_mul(dy_mul(r[k_at], one), left);
        for (std::size_t b = 0; b < s; ++b) {
            Dyadic own = dy_mul(dy_add(dy_abs(z[b]), r[b]), left);
            for (std::size_t q = 0; q < s; ++q) {
                own = dy_add(own, dy_mul(e[b][q], size));
            }
            error = dy_add(error, dy_mul(e[k_at][b], own));
        }
        const Dyadic middle = dy_mul(dy_mul(z[k_at], one), left);
        const Dyadic want = dy_mul(two(decode(v)), dy_mul(dy_mul(one, one), left));
        return above ? dy_cmp(want, dy_add(middle, error)) >= 0
                     : dy_cmp(want, dy_sub(middle, error)) <= 0;
    }

    // Whether every side of `to` that differs from the box follows from one row, or from one block
    // of at most `largest` rows, and the sides that follow already.
    [[nodiscard]] bool follow(const std::vector<double> &to_lower,
                              const std::vector<double> &to_upper, std::size_t largest = 1) const {
        std::vector<double> lo = lower;
        std::vector<double> up = upper;
        const std::size_t m = exponent.size();
        const std::size_t n = lower.size();
        const auto open = [&](std::size_t j, bool above) {
            const double have = above ? up[j] : lo[j];
            const double want = above ? to_upper[j] : to_lower[j];
            return have != want && !std::isnan(want);
        };
        for (std::size_t size = 1; size <= largest && size <= m && size <= n;) {
            bool more = false;
            for (const std::vector<std::size_t> &rows : subsets(m, size)) {
                for (const std::vector<std::size_t> &columns : subsets(n, size)) {
                    for (const std::size_t j : columns) {
                        for (const bool above : {false, true}) {
                            const double want = above ? to_upper[j] : to_lower[j];
                            if (!open(j, above)) {
                                continue;
                            }
                            if (size == 1 ? bounds(rows[0], j, above, want, {lo, up})
                                          : block_bounds(rows, columns, j, above, want, {lo, up})) {
                                (above ? up[j] : lo[j]) = want;
                                more = true;
                            }
                        }
                    }
                }
            }
            size = more ? 1 : size + 1;
        }
        return lo == to_lower && up == to_upper;
    }

    [[nodiscard]] static std::vector<std::vector<std::size_t>> subsets(std::size_t n,
                                                                       std::size_t size) {
        std::vector<std::vector<std::size_t>> out;
        std::vector<std::size_t> now(size);
        for (std::size_t i = 0; i < size; ++i) {
            now[i] = i;
        }
        for (;;) {
            out.push_back(now);
            std::size_t i = size;
            while (i > 0 && now[i - 1] == n - size + i - 1) {
                --i;
            }
            if (i == 0) {
                return out;
            }
            ++now[i - 1];
            for (std::size_t j = i; j < size; ++j) {
                now[j] = now[j - 1] + 1;
            }
        }
    }

    // Of the rows and columns named, by expansion.
    using Matrix = std::vector<std::vector<cert_oracle::Dyadic>>;
    [[nodiscard]] static cert_oracle::Dyadic determinant(const Matrix &d,
                                                         const std::vector<std::size_t> &rows,
                                                         const std::vector<std::size_t> &columns) {
        using namespace cert_oracle;
        if (rows.empty()) {
            return decode(1.0);
        }
        Dyadic out = dy_zero();
        const std::vector<std::size_t> below(rows.begin() + 1, rows.end());
        for (std::size_t q = 0; q < columns.size(); ++q) {
            const Dyadic &a = d[rows[0]][columns[q]];
            if (dy_sign(a) == 0) {
                continue;
            }
            std::vector<std::size_t> others = columns;
            others.erase(others.begin() + static_cast<std::ptrdiff_t>(q));
            const Dyadic term = dy_mul(a, determinant(d, below, others));
            out = q % 2 == 0 ? dy_add(out, term) : dy_sub(out, term);
        }
        return out;
    }
};

} // namespace hven::kernel_test

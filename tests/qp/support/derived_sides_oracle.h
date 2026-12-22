// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// Rows by their stored entries, and an exact check of sides that are said to follow from them.

#pragma once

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

    // Whether every side of `to` that differs from the box follows from one row and the sides that
    // follow already.
    [[nodiscard]] bool follow(const std::vector<double> &to_lower,
                              const std::vector<double> &to_upper) const {
        std::vector<double> lo = lower;
        std::vector<double> up = upper;
        for (bool more = true; more;) {
            more = false;
            for (std::size_t j = 0; j < lo.size(); ++j) {
                for (const bool above : {false, true}) {
                    double &have = above ? up[j] : lo[j];
                    const double want = above ? to_upper[j] : to_lower[j];
                    if (have == want || std::isnan(want)) {
                        continue;
                    }
                    for (std::size_t i = 0; i < exponent.size() && have != want; ++i) {
                        if (bounds(i, j, above, want, {lo, up})) {
                            have = want;
                            more = true;
                        }
                    }
                }
            }
        }
        return lo == to_lower && up == to_upper;
    }
};

} // namespace hven::kernel_test

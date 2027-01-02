// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// relative_end_test.cpp -- detail/sqp/globalization/relative_end_test.h.

#include <algorithm>
#include <cmath>
#include <stdexcept>
#include <vector>

#include <fmt/format.h>

#include <hven/detail/sqp/globalization/relative_end_test.h>

namespace hven::detail {

RelativeEndTest relative_end_test(const SpMatRM &je, const SpMatRM &ji, const Vec &ce,
                                  const Vec &ci, const Vec &x, const Vec &lo, const Vec &up,
                                  const Vec &lambda_e, const Vec &lambda_i, double feasibility_tol,
                                  const Vec *column_units, const SpMatRM *priced_curvature) {
    const Index n = x.size();
    if (lo.size() != n || up.size() != n || je.rows() != ce.size() || ji.rows() != ci.size() ||
        lambda_e.size() != ce.size() || lambda_i.size() != ci.size() ||
        (ce.size() > 0 && je.cols() != n) || (ci.size() > 0 && ji.cols() != n) ||
        (column_units != nullptr && column_units->size() != n) ||
        (priced_curvature != nullptr &&
         (priced_curvature->rows() != n || priced_curvature->cols() != n))) {
        throw std::invalid_argument(fmt::format(
            "relative_end_test: sizes do not match (n {}, bounds {} and {}, Jacobians {}x{} and "
            "{}x{}, rows {} and {}, multipliers {} and {}, column units {}, curvature {}x{})",
            n, lo.size(), up.size(), je.rows(), je.cols(), ji.rows(), ji.cols(), ce.size(),
            ci.size(), lambda_e.size(), lambda_i.size(),
            column_units != nullptr ? column_units->size() : n,
            priced_curvature != nullptr ? priced_curvature->rows() : n,
            priced_curvature != nullptr ? priced_curvature->cols() : n));
    }
    RelativeEndTest out;
    Vec slope = Vec::Zero(n);
    Vec size = Vec::Zero(n);
    std::vector<Index> terms(static_cast<std::size_t>(n), 0);
    const auto add_rows = [&](const SpMatRM &jac, const Vec &c, const Vec &price, bool one_sided) {
        for (Index i = 0; i < c.size(); ++i) {
            const double y = one_sided && price(i) < 0.0 ? 0.0 : price(i);
            if (y == 0.0) {
                continue;
            }
            double row_terms = std::abs(c(i));
            for (SpMatRM::InnerIterator it(jac, i); it; ++it) {
                const double v = y * it.value();
                row_terms += std::abs(it.value() * x(it.col()));
                slope(it.col()) += v;
                size(it.col()) += std::abs(v);
                ++terms[static_cast<std::size_t>(it.col())];
            }
            out.miss += y * c(i) - (feasibility_tol + 0x1p-43 * row_terms) * std::abs(y);
        }
    };
    add_rows(je, ce, lambda_e, false);
    add_rows(ji, ci, lambda_i, true);
    if (priced_curvature != nullptr) {
        Vec diagonal = Vec::Zero(n);
        std::vector<Index> entries(static_cast<std::size_t>(n), 0);
        for (Index i = 0; i < n; ++i) {
            for (SpMatRM::InnerIterator it(*priced_curvature, i); it; ++it) {
                if (it.col() < i) {
                    continue;
                }
                ++entries[static_cast<std::size_t>(i)];
                if (it.col() == i) {
                    diagonal(i) = std::abs(it.value());
                } else {
                    ++entries[static_cast<std::size_t>(it.col())];
                }
            }
        }
        for (Index j = 0; j < n; ++j) { // a NaN reaches M, and the test fails
            // Where the compiler may reorder this product (HVEN_FP_MODE=SAFER_FAST), x(j) * x(j)
            // can overflow beyond about 1e154. That can only withhold `infeasible`, never give it.
            out.miss -= 0x1p-43 * static_cast<double>(entries[static_cast<std::size_t>(j)]) *
                        diagonal(j) * x(j) * x(j);
        }
    }
    for (Index j = 0; j < n; ++j) {
        const double k = static_cast<double>(terms[static_cast<std::size_t>(j)] + 2);
        const double error = k * 0x1p-53 * size(j);
        const double g = std::abs(slope(j)) + error;
        if (g == 0.0) {
            continue; // no priced row has this variable; its length may be infinite
        }
        // A slope within its own rounding may fall to either side.
        const double down = slope(j) >= -error ? x(j) - lo(j) : 0.0;
        const double rise = slope(j) <= error ? up(j) - x(j) : 0.0;
        // |g_j| / d_j times max(1, |d_j x_j|): the length in the solve's units.
        const double one = column_units != nullptr ? 1.0 / (*column_units)(j) : 1.0;
        out.fall += g * std::min(std::max(one, std::abs(x(j))), std::max({0.0, down, rise}));
    }
    return out;
}

} // namespace hven::detail

// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

#pragma once

/// Two problems with a minimizer at x = 0 beside which a solve of the active-set kernel ends: at a
/// step of rounding size, where the value of the model is above 0. A solve from 0 does so again.
/// Where exactly it ends is a matter of the rounding, so a change of the kernel can take the point
/// out of a test with them.

#include <vector>

#include <hven/core/types.h>
#include <hven/detail/qp/qp_problem.h>

namespace hven::test_support {

/// min g'x + x'Hx/2 on A x = 0, lower <= x <= upper with g = -A'y, so that 0 satisfies the
/// conditions of the first order with the multipliers y and no price of a bound. All numbers are
/// multiples of 1/64, and g is exact. `h` is the upper triangle of 64 H by rows.
inline hven::detail::QpProblem solved_at_zero(const std::vector<std::vector<double>> &h,
                                              const std::vector<std::vector<double>> &a,
                                              const std::vector<double> &y,
                                              const std::vector<double> &lower,
                                              const std::vector<double> &upper) {
    const auto n = static_cast<Index>(lower.size());
    const auto m = static_cast<Index>(a.size());
    hven::detail::QpProblem qp;
    qp.g = Vec::Zero(n);
    qp.H = SpMatRM(n, n);
    qp.Ae = SpMatRM(m, n);
    qp.be = Vec::Zero(m);
    qp.Ai = SpMatRM(0, n);
    qp.bi = Vec(0);
    qp.lower = Vec(n);
    qp.upper = Vec(n);
    for (Index j = 0; j < n; ++j) {
        const auto c = static_cast<std::size_t>(j);
        qp.lower(j) = lower[c] / 64.0;
        qp.upper(j) = upper[c] / 64.0;
        for (Index k = j; k < n; ++k) {
            if (const double v = h[c][static_cast<std::size_t>(k - j)]; v != 0.0) {
                qp.H.insert(j, k) = v / 64.0;
            }
        }
        for (Index i = 0; i < m; ++i) {
            const auto r = static_cast<std::size_t>(i);
            if (a[r][c] != 0.0) {
                qp.Ae.insert(i, j) = a[r][c] / 64.0;
                qp.g(j) -= a[r][c] / 64.0 * (y[r] / 64.0);
            }
        }
    }
    qp.H.makeCompressed();
    qp.Ae.makeCompressed();
    return qp;
}

/// H is indefinite, and definite on the rows.
inline hven::detail::QpProblem indefinite_solved_at_zero() {
    return solved_at_zero({{26, 0, -59, 0, 0, 0, 0},
                           {60, -38, 5, 0, 0, 61},
                           {51, 0, -8, 0, 18},
                           {110, 0, 0, 0},
                           {147, 0, -40},
                           {72, 0},
                           {-12}},
                          {{-40, 0, 0, -9, 0, 0, 0},
                           {-36, 0, 0, 5, -49, 0, 0},
                           {0, 0, 0, -64, 0, 0, 34},
                           {0, 0, 0, -28, -42, 0, -9}},
                          {20, 11, 26, -1}, {-142, -186, -176, -146, 0, 0, -184},
                          {163, 147, 113, 145, 68, 139, 123});
}

/// H is definite. The third row is the sum of the first two.
inline hven::detail::QpProblem convex_solved_at_zero() {
    return solved_at_zero({{148, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0},
                           {132, 0, 0, 44, 0, 0, 0, 0, 0, 0},
                           {178, 0, -5, 31, 0, 0, 25, 0, 0},
                           {190, 0, 0, 0, 0, 0, 0, 0},
                           {101, 45, 0, 0, 0, 0, -61},
                           {110, 19, 0, 0, 38, 0},
                           {35, 0, 11, 39, 0},
                           {140, 54, 0, 0},
                           {131, 0, 0},
                           {134, 0},
                           {75}},
                          {{0, 13, 0, 0, 0, 0, 0, 0, 0, 0, 0},
                           {0, 0, 0, 30, -59, -42, 0, 0, 25, 16, 0},
                           {0, 13, 0, 30, -59, -42, 0, 0, 25, 16, 0},
                           {0, 0, 0, -35, 0, 0, 0, 0, 0, 0, -7},
                           {45, -37, 0, -33, -59, 0, 0, -45, -4, 3, 0},
                           {0, 0, 0, 4, 0, 0, -42, -44, 0, 0, -57},
                           {0, 0, 56, 0, -25, -22, 30, 0, 0, 7, 0},
                           {-53, 0, 0, 0, 0, 11, 21, 0, 0, 0, -13},
                           {0, 49, 0, 0, 0, 0, 0, 0, 0, 41, 0}},
                          {20, -18, -37, 1, 18, 44, -50, -2, -4},
                          {-172, -164, -75, -86, -127, -124, 0, -107, 0, 0, -151},
                          {83, 83, 122, 184, 107, 108, 72, 64, 114, 71, 124});
}

} // namespace hven::test_support

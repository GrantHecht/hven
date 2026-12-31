// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

/// @file farkas_margin.h
/// @brief What the gap of a certificate of infeasibility has to exceed.
///
/// A certificate weights rows and shows that over the box their weighted sum misses the weighted
/// sides by a gap. There are two margins, and the smaller one counts:
///
///  - tolerance: `factor` times the sum of |y_i| ftol max(1, |b_i|).
///  - limit: the sum of |y_i| L_i, where L_i is the largest limit that the row test of a feasible
///    end (cert::read_rows) has for row i anywhere in the box:
///      L_i = ftol + gamma_{n_i+1} (sum_j |a_ij| X_j + |b_i|) + (n_i + sum_j |a_ij|) eta,
///    X_j the largest |x_j| in the box. It is infinite if a weighted row has an entry in a column
///    without a finite side.
///
/// Both are at least the sum of |y_i| ftol: a gap beyond the smaller one proves that no point of
/// the box satisfies every row within ftol. A gap beyond `limit` proves more: no point of the box
/// passes the row test, because one that passes misses each weighted side by at most L_i, and the
/// weighted sum by at most `limit`.
///
/// Every operation is rounded up, so neither margin is below its exact value, and one that
/// overflows is infinite: this is the one place where a tolerance that is too small makes a false
/// answer easier. The verifier refuses an infinite margin.

#pragma once

#include <span>

#include <hven/detail/qp/kernel/kernel_arithmetic.h>

namespace hven::detail::cert {

struct FarkasMargin {
    double tolerance = 0.0; ///< infinite if it overflows
    double limit = 0.0;     ///< infinite if it overflows or does not exist
    double least = 0.0;     ///< the weighted sum of the tolerances alone: neither is below it
    bool open = false;      ///< a weighted row has an entry in a column without a side
    /// Of the smaller one; that the gap has to exceed it is the caller's test. Infinite: no gap
    /// does.
    [[nodiscard]] double value() const { return limit < tolerance ? limit : tolerance; }
    [[nodiscard]] bool is_limit() const { return limit < tolerance; }
};

/// weight[i] is y_i for the caller's row, side[i] the side that it weights; a row of weight 0 is
/// not read. Of `rows` only the entries and exponents are used. [lower, upper] is the box that the
/// certificate is read against; a side of a magnitude of infinite_bound or more does not exist.
/// @throws std::invalid_argument if the sizes differ.
[[nodiscard]] FarkasMargin farkas_margin(const ScaledRows &rows, std::span<const double> weight,
                                         std::span<const double> side,
                                         std::span<const double> lower,
                                         std::span<const double> upper, double infinite_bound,
                                         double feasibility_tolerance, double factor);

} // namespace hven::detail::cert

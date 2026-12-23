// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

#pragma once

#include <cstdint>
#include <span>

#include <hven/detail/qp/dual_factors.h>
#include <hven/detail/qp/kernel/descent_certificate.h>
#include <hven/detail/qp/kernel/multiplier_bound.h>

/// @file
/// @brief How far the reduced gradient of one column may be from what its place allows.
///
/// With g = c + H x and the row multipliers y, the reduced gradient of column j is
/// w_j = g_j - a_j'y. Under the rules by column it is measured with
///   m_j = tolerance max(1, |g_j|),
/// against the gradient entry of the column itself: no other column and no multiplier has a part in
/// it. F_j bounds the rounding of w_j as cert::multipliers forms it. So a limit follows a factor of
/// the objective and the unit of the column, as far as the 1 does not decide, and does not depend
/// on the unit of a row.
///
/// Limits are rounded down, sizes and allowances up. Free functions of a strict-FP translation unit
/// under FpEnvGuard; no solver state.

namespace hven::detail::cert {

/// What a multiplier is measured with.
enum class DualRule : std::uint8_t {
    kOneScale,    ///< one limit for all columns, from the largest entry of c and of H x
    kOwnGradient, ///< m_j as above
    kOwnTerms,    ///< for comparisons: m_j = tolerance max(1, |g_j| + |a_j|'|y|)
};

/// The two numbers of a column. If g_j, F_j or m_j is not finite, `formed` is false, `unit` a NaN
/// and `rounding` +inf: then no size is within a limit, and every function below returns -1.
struct ColumnLimit {
    double unit;     ///< m_j
    double rounding; ///< F_j: multiplier_rounding_bound()
    bool formed;
};
/// `gradient` is g_j as computed, `gradient_error` its error bound, and a, y may both be in the
/// units of the caller's rows or both in those of the scaled ones. Not for kOneScale.
/// @throws std::invalid_argument if the sizes differ or the column does not exist.
[[nodiscard]] ColumnLimit column_limit(const SparseColumns &a, Index column, double gradient,
                                       double gradient_error, std::span<const double> y,
                                       double tolerance, DualRule rule);

/// kDualWork m_j: a larger multiplier of the wrong sign is worth a step.
[[nodiscard]] double work_limit(const ColumnLimit &l);
/// kDualWork m_j + F_j: what the Newton steps on the superbasic labels work to.
[[nodiscard]] double newton_limit(const ColumnLimit &l);
/// 10 m_j + F_j, 10 being kCertificateStationarityFactor: beyond it the optimality phase does not
/// give a label up.
[[nodiscard]] double kept_limit(const ColumnLimit &l);
/// 10 m_j: the limit of the finished point for a w_j in double.
[[nodiscard]] double end_limit(const ColumnLimit &l);
/// 10 m_j - 3 F_j, rounded down; it can be below 0. A sum of |d_j|, d_j in double, and of rows that
/// is within it passes the finished point at the same x and y: F_j covers the rounding of d_j, that
/// of the sum and that of w_j, once each.
[[nodiscard]] double passing_limit(const ColumnLimit &l);
/// 10 m_j + allowance: that for the exact w_j. -1 too if the allowance is not finite.
[[nodiscard]] double end_limit(const ColumnLimit &l, double allowance);

/// What the exact w_j is allowed beside 10 m_j. Nothing is rounded in it, but x and y are doubles,
/// and with these no smaller one may be possible. An x_k on one of its bounds is what it should be,
/// so only the others count, S_j = sum |h_jk x_k| over them + |a_j|'|y|.
///
/// THIS IS NO ERROR BOUND. The reason just given supports `one_unit`, u S_j. `room` has
/// gamma_{p+2} S_j instead, p being the number of terms of the sum: the rest is room for a y that a
/// solve has given.
struct ExactAllowance {
    double room;     ///< gamma_{p+2} S_j + p eta, +inf if it is not finite
    double one_unit; ///< u S_j + p eta, likewise
};
/// "On a bound" is read from the values: x_k = lower_k or x_k = upper_k.
/// @throws std::invalid_argument if the sizes differ or the column does not exist.
[[nodiscard]] ExactAllowance exact_allowance(SymCsrView hessian, std::span<const double> x,
                                             std::span<const double> lower,
                                             std::span<const double> upper, const SparseColumns &a,
                                             std::span<const double> y, Index column);

} // namespace hven::detail::cert

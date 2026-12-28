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
/// w_j = g_j - a_j'y. By column it is measured with
///   m_j = tolerance max(1, |g_j|),
/// against the gradient entry of the column itself: no other column and no multiplier has a part in
/// it. F_j bounds the rounding of w_j as cert::multipliers forms it. So a limit follows a factor of
/// the objective and the unit of the column, as far as the 1 does not decide, and does not depend
/// on the unit of a row.
///
/// Limits are rounded down, sizes up, but for weak_limit(). Free functions of a strict-FP
/// translation unit under FpEnvGuard; no solver state.

namespace hven::detail::cert {

/// What a multiplier is measured with.
enum class DualRule : std::uint8_t {
    kOneScale,    ///< for comparisons: one limit, from the largest entry of c and of H x
    kOwnGradient, ///< m_j as above
};

/// The two numbers of a column. If g_j, F_j or m_j is not finite, `formed` is false, `unit` a NaN
/// and `rounding` +inf: then no size is within a limit, and every function below returns -1.
struct ColumnLimit {
    double unit;     ///< m_j
    double rounding; ///< F_j: multiplier_rounding_bound()
    bool formed;
};
/// `gradient` is g_j as computed, `gradient_error` its error bound, and a, y may both be in the
/// units of the caller's rows or both in those of the scaled ones.
/// @throws std::invalid_argument if the sizes differ or the column does not exist.
[[nodiscard]] ColumnLimit column_limit(const SparseColumns &a, Index column, double gradient,
                                       double gradient_error, std::span<const double> y,
                                       double tolerance);

/// The same for the test of a finished point, with |g_j| - gradient_error in the place of |g_j|.
/// That is at most the size of the exact gradient entry, so a g_j that is nothing but rounding
/// gives no room.
[[nodiscard]] ColumnLimit column_limit_at_end(const SparseColumns &a, Index column, double gradient,
                                              double gradient_error, std::span<const double> y,
                                              double tolerance);

/// kDualWork m_j: a larger multiplier of the wrong sign is worth a step.
[[nodiscard]] double work_limit(const ColumnLimit &l);
/// kDualWork m_j + F_j: what the Newton steps on the superbasic labels work to.
[[nodiscard]] double newton_limit(const ColumnLimit &l);
/// 10 m_j + F_j, 10 being kCertificateStationarityFactor: beyond it the optimality phase does not
/// give a label up.
[[nodiscard]] double kept_limit(const ColumnLimit &l);
/// 10 m_j: the limit of the finished point. Nothing is added to it: a rounding bound counts against
/// the point there.
[[nodiscard]] double end_limit(const ColumnLimit &l);
/// 10 m_j - 3 F_j, rounded down; it can be below 0. It decides work only: the finished point is
/// tested by itself. For a tolerance of at most 1/20 it is shown by hand, to first order in the
/// rounding, that a sum of |d_j|, d_j in double, and of the rows that lose their multiplier passes
/// that test if it is within this limit, at the same x and y and if the test drops the same rows:
/// 3 F_j covers the rounding of d_j, that of the sum, and what the limit there is below 10 m_j.
/// Nothing is said for a larger tolerance.
[[nodiscard]] double passing_limit(const ColumnLimit &l);

/// 10 m_j from ABOVE: 10 tolerance max(1, |g_j| + gradient_error), every operation rounded up. So
/// it is at least what the exact gradient entry gives, and a multiplier beyond it is beyond that
/// too. +inf if the sum is not finite: then no multiplier is.
[[nodiscard]] double weak_limit(double gradient, double gradient_error, double tolerance);

} // namespace hven::detail::cert

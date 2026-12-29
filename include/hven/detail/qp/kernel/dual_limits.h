// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

#pragma once

#include <span>

#include <hven/detail/qp/dual_factors.h>
#include <hven/detail/qp/kernel/descent_certificate.h>
#include <hven/detail/qp/kernel/multiplier_bound.h>

/// @file
/// @brief How far the reduced gradient of one column may be from what its place allows.
///
/// With g = c + H x and the row multipliers y, the reduced gradient of column j is
/// w_j = g_j - a_j'y. By column it is measured with
///   m_j = min(tolerance max(1, |g_j|), cap),
/// where cap is the caller's limit for the column (+inf without one), against the gradient entry of
/// the column itself: no other column and no multiplier has a part in it. F_j bounds the rounding
/// of w_j as cert::multipliers forms it. So a limit follows a factor of the objective and the unit
/// of the column, as far as the 1 and the cap do not decide, and does not depend on the unit of a
/// row.
///
/// Limits are rounded down, sizes up, but for weak_limit(). Free functions of a strict-FP
/// translation unit under FpEnvGuard; no solver state.

namespace hven::detail::cert {

/// The two numbers of a column. If g_j, F_j or m_j is not finite, `formed` is false, `unit` a NaN
/// and `rounding` +inf: then no size is within a limit, and every function below returns -1.
struct ColumnLimit {
    double unit;     ///< m_j
    double rounding; ///< F_j: multiplier_rounding_bound()
    bool formed;
};
/// `gradient` is g_j as computed, `gradient_error` its error bound, and a, y may both be in the
/// units of the caller's rows or both in those of the scaled ones. Without a cap.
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

/// `l` with m_j at most `cap`; F_j stays. A cap that is not above 0, or NaN, leaves no limit.
[[nodiscard]] ColumnLimit capped(const ColumnLimit &l, double cap);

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
/// 10 m_j from ABOVE, without a cap: 10 tolerance max(1, |g_j| + gradient_error), every operation
/// rounded up. So it is at least what the exact gradient entry gives, and a multiplier beyond it is
/// beyond that too. +inf if the sum is not finite: then no multiplier is.
[[nodiscard]] double weak_limit(double gradient, double gradient_error, double tolerance);

/// The cap of m_j for a caller that asks |multiplier| <= `tolerance` in its own units and in the
/// scaled ones: tolerance min(1, objective_unit column_unit) / 10, every operation rounded down.
/// Since a finished point may miss by 10 m_j, its end_limit() is then at most what the caller asks.
/// At least the smallest normal double, which where it applies can be more than the caller asks:
/// the caller's own test decides there. NaN if an argument is not finite or not above 0.
[[nodiscard]] double price_cap(double tolerance, double objective_unit, double column_unit);

} // namespace hven::detail::cert

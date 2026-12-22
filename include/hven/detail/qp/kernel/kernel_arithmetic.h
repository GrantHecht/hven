// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

#pragma once

#include <cstdint>
#include <span>

#include <hven/detail/qp/kernel/fp_outward.h>

/// @file
/// @brief The exact decisions and one-sided bounds of the QP kernel's feasibility phases that
/// depend on IEEE evaluation: crossed bounds, the box, the scaling of a row, which coordinates a
/// step clamped, and the margin of an infeasibility certificate.
///
/// Free functions over plain arrays; no solver state. They run in a strict-FP translation unit
/// under FpEnvGuard, so a result does not depend on the caller's floating-point environment. The
/// decisions for a pair of bounds and for the window are proved in proofs/lean/QpKernelProofs:
/// TwoSum.twosum_decision, TwoSum.window_rounds_inward, SnapBox.snap_box_consistent,
/// SnapBox.window_ordered. None of these functions reports an unsupported environment: the caller
/// tests FpEnvGuard::supported() once.

namespace hven::detail::cert {

enum class PairOrder : std::uint8_t {
    kOrdered, ///< lower <= upper
    kNear,    ///< lower > upper, and lower - upper <= tolerance in exact arithmetic
    kCrossed, ///< lower - upper > tolerance
};
/// Decides exactly, without a rounded difference. No argument may be NaN; tolerance is finite and
/// positive.
[[nodiscard]] PairOrder read_pair(double lower, double upper, double tolerance);

/// The value both sides of a near pair take: the rounded midpoint, held inside [upper, lower].
[[nodiscard]] double snap_value(double lower, double upper);

/// [lower, upper] cut to `radius` around the point of the box nearest 0. lower <= upper, radius in
/// [0, inf]. The result is ordered; rounding can only make it smaller than the exact window.
struct Window {
    double lower;
    double upper;
};
[[nodiscard]] Window window_around_origin(double lower, double upper, double radius);

/// The power of two that scales a row and its two sides. The exponent brings the row's 2-norm into
/// [1/2, 1), and one lower where the outward-rounded norm still exceeds 1; it is limited to the
/// range in which every entry and every finite side is multiplied exactly. off_scale: the limit
/// was felt, or the outward-rounded norm of the scaled row exceeds 1. Zero entries are ignored; a
/// row without a nonzero has exponent 0 and is not flagged. Entries must be finite.
struct RowScale {
    int exponent = 0;
    bool off_scale = false;
};
[[nodiscard]] RowScale row_scale(std::span<const double> entries, double lower, double upper);

/// out_i = in_i 2^exponent, exact for an exponent from row_scale. The spans may be the same.
/// @throws std::invalid_argument if their sizes differ.
void scale_by_power(std::span<const double> in, int exponent, std::span<double> out);

/// Marks the coordinates whose stored value after a step is not fl(x_j + fl(alpha d_j)), i.e. those
/// certified_axpy clamped or snapped, and returns their number.
/// @throws std::invalid_argument if the sizes differ.
Index mark_clamped(std::span<const double> x, double alpha, std::span<const double> d,
                   std::span<const double> x_plus, std::span<std::uint8_t> clamped);

/// An upper bound of factor * sum_i |weight_i| tolerance_i; +inf if it overflows, NaN if an
/// argument is. Tolerances and factor are not negative.
/// @throws std::invalid_argument if the sizes differ.
[[nodiscard]] double weighted_margin(std::span<const double> weight,
                                     std::span<const double> tolerance, double factor);

} // namespace hven::detail::cert

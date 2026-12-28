// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

#pragma once

#include <cstdint>
#include <span>

#include <hven/detail/qp/kernel/expand.h>

/// @file
/// @brief The ratio test of the QP kernel's optimality phase: how far a direction can be followed,
/// and the side its step ends at.
///
/// Two passes as in expand.h. The differences: a side takes part if its rate is beyond the rounding
/// noise of the direction, or if the caller knows that the rate is no noise; and a small pivot does
/// not exclude it from the limit, only from being the blocker.

namespace hven::detail::kernel {

/// A rate counts from this many unit roundoffs of the direction's norm on.
inline constexpr double kRateNoise = 0x1p10;

/// The norm of a direction: the largest magnitude among the rates of all structurals and of all
/// slacks, whatever the state of their labels. There is no lower limit such as 1: a direction of
/// this phase has no entry that is 1 by construction, and a Newton step can be as small as 1e-13.
/// So a common factor of all rates changes no answer below, as long as nothing underflows.
struct DirectionNorm {
    double value = 0.0;
    bool finite = true; ///< false: a rate is not finite, and value means nothing
};
[[nodiscard]] DirectionNorm direction_norm(std::span<const double> structurals,
                                           std::span<const double> slacks);

/// Whether a rate towards a side can be told from zero: rate > kRateNoise u norm.
[[nodiscard]] bool rate_beyond_noise(double rate, double norm);

/// As RatioTest, but the limit can stand without a blocker.
struct OptimalityRatio {
    bool stopped = false; ///< a side counts, however far away it is. If this is false, no side was
                          ///< met. That is no proof that there is none: the sides whose rate is not
                          ///< beyond the noise were passed over (ray_certificate.h reads them)
    Index binding = -1;   ///< index of the side that gave the limit; -1: there is none, or the
                          ///< distance over the rate overflows for every one
    double limit = 0.0;   ///< read only if binding >= 0
    Index blocker = -1;   ///< index of the side the step ends at. -1 with binding >= 0: no side
                          ///< reached by then has a rate of kPivotTolerance times the norm
    double step = 0.0;    ///< read only if blocker >= 0
};
/// Pass 1: the largest step at which every side that counts stays within its tolerance. A side
/// counts with rate_beyond_noise, and also, however small its rate, where `counts` is not 0; that
/// has one entry for each side or none at all.
/// Pass 2: among the sides reached by then whose rate is at least kPivotTolerance `norm`, the first
/// in `order`. The step goes exactly to a bound; to a row side it is at least its expansion / rate
/// and at most the limit. A side whose distance over rate overflows is only counted
/// (OptimalityRatio::stopped). `norm` is the finite value of direction_norm.
[[nodiscard]] OptimalityRatio optimality_ratio(std::span<const HardSide> sides, double norm,
                                               std::span<const std::uint8_t> counts = {},
                                               SideOrder order = SideOrder::kLargestRate);
/// Pass 2 alone, for the limit that side `binding` >= 0 gave. That side is reached whatever the
/// comparison of the two quotients says.
[[nodiscard]] OptimalityRatio optimality_second_pass(std::span<const HardSide> sides, double norm,
                                                     double limit, Index binding,
                                                     SideOrder order = SideOrder::kLargestRate);

/// The step that ends at `side`, for a limit >= 0: exactly to a bound; to a row side at least its
/// expansion / rate, at most the limit.
[[nodiscard]] double optimality_step_to(const HardSide &side, double limit);
/// Whether a step that ends at `side` can be due to the expanding tolerance alone, so that it is no
/// real one: x is on the bound, or the row side is no further away than its expansion.
[[nodiscard]] bool step_may_be_zero(const HardSide &side);

/// A column that can take the place of a basic label that ended a step. `entry` is the product of
/// the column with the solution of B'z = e at that label's position.
struct EnteringColumn {
    Index label;
    double entry;
    bool carried; ///< the one that moved; every other one is in the factor of the reduced Hessian
    bool allowed; ///< BasisLayer::entry_allowed
};
struct EnteringChoice {
    Index index = -1;    ///< -1: every column that could enter is barred
    bool sound = false;  ///< its entry has at least the size kPivotTolerance
    bool passed = false; ///< a barred column of the factor has a larger entry
    double entry = 0.0;  ///< its entry; 0 without one
};
/// Of the allowed columns, first the one of the factor with the largest entry if that is sound,
/// then the carried one if its entry is, then whichever has the largest entry, ties to the factor
/// and to the smallest label. If only barred columns have an entry other than 0, none enters; if no
/// column has one, an allowed one does.
[[nodiscard]] EnteringChoice entering_column(std::span<const EnteringColumn> columns);

} // namespace hven::detail::kernel

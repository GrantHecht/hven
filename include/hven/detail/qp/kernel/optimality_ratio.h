// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

#pragma once

#include <span>

#include <hven/detail/qp/kernel/expand.h>

/// @file
/// @brief The ratio test of the QP kernel's optimality phase: how far a direction can be followed,
/// and the side its step ends at.
///
/// Two passes as in expand.h. The differences: a side takes part if its rate is beyond the rounding
/// noise of the direction, and a small pivot does not exclude it from the limit, only from being
/// the blocker.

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
    Index binding = -1; ///< index of the side that gave the limit; -1: no side stops the step
    double limit = 0.0; ///< read only if binding >= 0
    Index blocker = -1; ///< index of the side the step ends at. -1 with binding >= 0: no side
                        ///< reached by then has a rate of kPivotTolerance times the norm
    double step = 0.0;  ///< read only if blocker >= 0
};
/// Pass 1: the largest step at which every side with rate_beyond_noise stays within its tolerance.
/// Pass 2: among the sides reached by then whose rate is at least kPivotTolerance `norm`, the one
/// with the largest rate, ties to the smallest label. The step goes exactly to a bound; to a row
/// side it is at least its expansion / rate and at most the limit. A side whose distance over rate
/// overflows takes part in neither pass. `norm` is the finite value of direction_norm.
[[nodiscard]] OptimalityRatio optimality_ratio(std::span<const HardSide> sides, double norm);
/// Pass 2 alone, for the limit that side `binding` >= 0 gave. That side is reached whatever the
/// comparison of the two quotients says.
[[nodiscard]] OptimalityRatio optimality_second_pass(std::span<const HardSide> sides, double norm,
                                                     double limit, Index binding);

} // namespace hven::detail::kernel

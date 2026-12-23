// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

#pragma once

/// @file
/// @brief The multiples of the optimality tolerance that a QP answer is worked to and accepted at.

namespace hven::detail {

/// The multiple of optimality_tol at which an answer passes its tests of stationarity and of the
/// signs of its multipliers. The terminal certificate of the walk and the finished point of the
/// active-set kernel read this one number.
inline constexpr double kCertificateStationarityFactor = 10.0;

/// The multiple of optimality_tol that the optimality phase of the active-set kernel works to where
/// every column has a limit of its own. It is below the one at which an answer passes, so that what
/// the phase leaves behind is accepted. With one scale for all columns the phase works to
/// kCertificateStationarityFactor itself.
inline constexpr double kDualWork = 1.0;
static_assert(kDualWork <= kCertificateStationarityFactor);

} // namespace hven::detail

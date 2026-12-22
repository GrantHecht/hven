// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

#pragma once

#include <limits>
#include <span>
#include <vector>

#include <hven/detail/qp/kernel/basis_factor.h>

/// @file
/// @brief The expanding feasibility tolerance of the QP kernel and its phase-1 step length: the
/// two-pass ratio test over the sides that must hold, and the breakpoint search over the sides that
/// are violated.
///
/// Method: P. E. Gill, W. Murray, M. A. Saunders and M. H. Wright, "A practical anti-cycling
/// procedure for linearly constrained optimization", Mathematical Programming 45 (1989). In-house
/// difference: only rows have an expanding tolerance. The bounds of the variables have tolerance 0
/// and are never relaxed.
///
/// Properties of the step, for exact arithmetic and for rounded quotients: search_ends_passing,
/// pivot_passes, pass2_nonempty in proofs/lean/QpKernelProofs/Phase1RT.lean.

namespace hven::detail::kernel {

using basis::Index;

/// eps^(2/3), absolute in the stored scaling: the smallest rate a side is considered at, the
/// smallest pivot of an exchange, and the size above which a shift counts as nontrivial.
inline constexpr double kPivotTolerance = 3.7e-11;
inline constexpr double kNontrivialShift = 3.7e-11;

/// The length K of the first expanding sequence, and what each completed sequence adds to it.
inline constexpr Index kExpandLength = 5;
inline constexpr Index kExpandLengthIncrement = 10;

/// The tolerance of a row at step k of a sequence of K steps: from 0.5 delta (k = 0) to 0.99 delta
/// (k = K). `delta` is the feasibility tolerance of the row's side.
[[nodiscard]] double expanded_tolerance(double delta, Index k, Index length);
/// What the tolerance grows by at each step; a step that ends at a row side is at least long enough
/// to move the row by this much.
[[nodiscard]] double expansion(double delta, Index length);

/// Whether a side takes part in a step: in both passes of the ratio test, as a breakpoint and in
/// the slope. False: its rate is too small to be told from zero, and the side is ignored. The side
/// the entering label moves towards always takes part. `direction_norm` is the largest rate of the
/// direction, at least 1; the present test is absolute and does not read it.
[[nodiscard]] bool rate_counts(double rate, double direction_norm, bool entering);

/// The part of a correction that can be made: `fraction`, or less if a variable `distance` away
/// from a side that holds reaches it sooner at `speed` > 0 per whole correction. `direction_norm`
/// is the largest speed of the correction; the present rule has no test for a speed that is
/// rounding noise and does not read it.
[[nodiscard]] double limit_correction(double fraction, double distance, double speed,
                                      double direction_norm);

/// The largest residual at which a row side that is neither working nor violated stays out of the
/// violated set while the expansion is frozen:
///   min(max(tolerance, allowance) + drift, (0.99 + 2^-8) delta).
/// `allowance` is the side's fixed allowance, `drift` the permitted drift. The limit holds for the
/// sum, so that a row that starts to work at this residual can still pass the exit test at any
/// later point. Without the allowance a side that is satisfied within it could become violated and
/// raise the sum of infeasibilities (TermQpPhaseOne.P1.no_entry, entry_from_allowance in
/// proofs/lean/QpKernelProofs).
[[nodiscard]] double frozen_entry_threshold(double tolerance, double allowance, double drift,
                                            double delta);

/// A side that must not be passed. Residuals are positive beyond the side; `rate` > 0 is the speed
/// towards it.
struct HardSide {
    Index label;
    double residual;
    double rate;
    double tolerance; ///< a row: max(expanded tolerance, residual); a bound: 0
    double expansion; ///< a row: expansion(); a bound: 0
    bool row;
};
struct RatioTest {
    double limit =
        std::numeric_limits<double>::infinity(); ///< pass 1: no side passes its tolerance
    double step = std::numeric_limits<double>::infinity();
    Index blocker = -1; ///< index into the sides, -1 if there is none
};
/// Pass 1 finds the longest step at which every side stays within its tolerance. Pass 2 takes,
/// among the sides reached by then, the one with the largest rate, ties to the smallest label. The
/// step goes exactly to a bound; to a row side it is at least the minimum step and at most the
/// limit.
[[nodiscard]] RatioTest ratio_test(std::span<const HardSide> sides);

/// A violated side, reached after `step`; its contribution to the slope, -rate, ends there.
struct Breakpoint {
    Index label;
    double step;
    double rate;
};
struct BreakpointSearch {
    double step = std::numeric_limits<double>::infinity();
    Index index = -1; ///< into the sorted breakpoints, -1 if there is none
};
/// The first breakpoint at which the slope of the sum of infeasibilities is no longer negative, or
/// the last one. Sorts the breakpoints by step, then label.
[[nodiscard]] BreakpointSearch breakpoint_search(std::vector<Breakpoint> &points, double slope);

} // namespace hven::detail::kernel

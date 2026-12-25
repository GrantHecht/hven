// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

#pragma once

#include <cstdint>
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
/// Where the feasibility tolerance t of a call is below this, the default of qp.feasibility_tol, a
/// shift of row i counts as nontrivial above min(kNontrivialShift, t 2^exponent_i) already: a shift
/// that stays may miss the row by more than t.
inline constexpr double kTightTolerance = 1e-9;
/// A rate below this part of a larger one makes a weak pivot beside it.
inline constexpr double kWeakRate = 0x1p-20;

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
/// from a side that holds reaches it sooner at `speed` > 0 per whole correction. A speed of at most
/// 2^-12 delta_min sets no limit, and neither does a quotient that overflows: a clamp then stops
/// the variable. `delta_min` is the smallest feasibility tolerance of a finite row side, scaled as
/// the rows are, 0 if there is none; so all these clamps together change the activity of a row of n
/// entries and norm 1 by at most sqrt(n) 2^-12 of its tolerance.
[[nodiscard]] double limit_correction(double fraction, double distance, double speed,
                                      double delta_min);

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
    Index binding = -1; ///< index of the side that gave the limit; -1: no side stops the step
    Index blocker = -1; ///< index of the side the step ends at; -1 exactly if binding is
    double limit = 0.0; ///< pass 1: no side passes its tolerance. Read only if binding >= 0
    double step = 0.0;  ///< read only if blocker >= 0
};
/// Which of the sides that a step may end at it ends at. Ties of the rate go to the smallest label.
/// kSmallestLabel leaves out the sides whose rate is below kWeakRate times the largest of them: the
/// smallest label can have the smallest pivot. No proof rests on this order. What bounds the
/// releases is the ledger, whatever side a step ends at (release_ledger.h).
enum class SideOrder : std::uint8_t { kLargestRate, kSmallestLabel };
/// Pass 1 finds the longest step at which every side stays within its tolerance. Pass 2 takes,
/// among the sides reached by then, the one with the largest rate, ties to the smallest label. The
/// step goes exactly to a bound; to a row side it is at least the minimum step and at most the
/// limit. A side whose distance over rate overflows takes part in neither pass. In the other order
/// pass 2 takes the smallest label (SideOrder).
[[nodiscard]] RatioTest ratio_test(std::span<const HardSide> sides,
                                   SideOrder order = SideOrder::kLargestRate);
/// Pass 2 alone, for the limit that side `binding` >= 0 gave. That side takes part whatever the
/// comparison of the two quotients says, so there always is a blocker.
[[nodiscard]] RatioTest second_pass(std::span<const HardSide> sides, double limit, Index binding,
                                    SideOrder order = SideOrder::kLargestRate);

/// A violated side, reached after `step`; its contribution to the slope, -rate, ends there.
struct Breakpoint {
    Index label;
    double step;
    double rate;
};
struct BreakpointSearch {
    Index index = -1;  ///< into the sorted breakpoints, -1 if there is none
    double step = 0.0; ///< read only if index >= 0
};
/// The first breakpoint at which the slope of the sum of infeasibilities is no longer negative, or
/// the last one. Sorts the breakpoints by step, then label.
[[nodiscard]] BreakpointSearch breakpoint_search(std::vector<Breakpoint> &points, double slope);

/// Whether the ratio test decides the step: it has a side, and no breakpoint comes before it.
[[nodiscard]] bool side_stops_first(const RatioTest &hard, const BreakpointSearch &sum);

} // namespace hven::detail::kernel

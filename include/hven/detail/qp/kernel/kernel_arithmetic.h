// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

#pragma once

#include <cstdint>
#include <span>

#include <hven/detail/qp/kernel/descent_certificate.h>
#include <hven/detail/qp/kernel/fp_outward.h>

/// @file
/// @brief The exact decisions and one-sided bounds of the QP kernel's feasibility phases that
/// depend on IEEE evaluation: crossed bounds, the box, the scaling of a row, the slope of the sum
/// of infeasibilities, which coordinates a step clamped, the two tests of the point the phases end
/// at with the limits they use, how far that point may be moved, and the margin of an infeasibility
/// certificate.
///
/// Free functions over plain arrays; no solver state. They run in a strict-FP translation unit
/// under FpEnvGuard, so a result does not depend on the caller's floating-point environment. The
/// decisions for a pair of bounds and for the window are proved in proofs/lean/QpKernelProofs:
/// TwoSum.twosum_decision, SnapBox.snap_box_consistent, SnapBox.window_ordered; that no end of the
/// window lies outside the exact one is tested, not proved there. None of these functions reports
/// an unsupported environment: the caller tests FpEnvGuard::supported() once.

namespace hven::detail::cert {

enum class PairOrder : std::uint8_t {
    kOrdered, ///< lower <= upper
    kNear,    ///< lower > upper, and lower - upper <= tolerance in exact arithmetic
    kCrossed, ///< lower - upper > tolerance
};
/// Decides exactly, without a rounded difference. No argument may be NaN; tolerance is finite and
/// positive.
[[nodiscard]] PairOrder read_pair(double lower, double upper, double tolerance);

/// The largest crossing of the two sides of a row that is accepted: 2 (feasibility_tolerance +
/// gamma_{terms+1} min(|lower|, |upper|)), every operation rounded down, with the number of stored
/// entries of the row, but at least 2 feasibility_tolerance. Finite. Where the first is the larger
/// one, an activity in the middle passes read_rows at both sides, whatever x is. A crossing beyond
/// the result has no point within the tolerance of both sides. It is not the most with which any
/// point passes: the limits of read_rows grow with |x|, and this bound does not know x. All this is
/// about work: beyond 2 feasibility_tolerance no point passes rows_within_tolerance() at both
/// sides.
[[nodiscard]] double crossed_row_tolerance(std::int64_t terms, double lower, double upper,
                                           double feasibility_tolerance);

/// The value both sides of a near pair take: the rounded midpoint, held inside [upper, lower].
[[nodiscard]] double snap_value(double lower, double upper);

/// [lower, upper] cut to `radius` around the point of the box nearest 0. lower <= upper, radius in
/// [0, inf]. The result is ordered. Each end is the exact one or, if that is no double, the next
/// double towards the centre: the window is never larger than the exact one, and it can be smaller.
/// An end at a finite radius is finite.
struct Window {
    double lower;
    double upper;
};
[[nodiscard]] Window window_around_origin(double lower, double upper, double radius);
/// The same around a given point of [lower, upper], which stays inside.
[[nodiscard]] Window window_around(double centre, double lower, double upper, double radius);

/// The power of two that scales a row and its sides. The exponent brings the row's 2-norm into
/// [1/2, 1), and one lower where the outward-rounded norm still exceeds 1; it is limited to the
/// range in which every entry and every finite side is multiplied exactly. off_scale: the limit
/// was felt, or the outward-rounded norm of the scaled row exceeds 1. Zero entries are ignored; a
/// row without a nonzero has exponent 0 and is not flagged. Entries must be finite.
struct RowPower {
    int exponent = 0;
    bool off_scale = false;
};
[[nodiscard]] RowPower row_scale(std::span<const double> entries, std::span<const double> sides);

/// out_i = in_i 2^exponent, exact for an exponent from row_scale. The spans may be the same.
/// @throws std::invalid_argument if their sizes differ.
void scale_by_power(std::span<const double> in, int exponent, std::span<double> out);

/// The slope of the sum of infeasibilities along a direction: 0 plus each term in turn, in the
/// order given, rounded to nearest. `change` holds, for each violated side that counts, the rate at
/// which its residual changes, by increasing label. The error bound of the sum (SlopeBound in
/// proofs/lean/QpKernelProofs) is proved for this order.
[[nodiscard]] double phase1_slope(std::span<const double> change);

/// Marks the coordinates whose stored value after a step is not fl(x_j + fl(alpha d_j)), i.e. those
/// certified_axpy clamped or snapped, and returns their number.
/// @throws std::invalid_argument if the sizes differ.
Index mark_clamped(std::span<const double> x, double alpha, std::span<const double> d,
                   std::span<const double> x_plus, std::span<std::uint8_t> clamped);

/// Rows with their sides, scaled: row i is the caller's times 2^exponent[i].
struct ScaledRows {
    std::span<const std::int64_t> start; ///< one more than there are rows
    std::span<const std::int64_t> column;
    std::span<const double> value;
    std::span<const double> lower;
    std::span<const double> upper;
    std::span<const int> exponent;
};

/// The largest residual, in the scaled row, at which the point the phases end at is accepted:
///   feasibility_tolerance max(2^exponent, |side|, norm1 x_max), rounded down, where the power is
///   applied as a change of the exponent, never as a factor of its own, which can be infinite.
/// Finite: a product that overflows counts as the largest double, which is below it.
/// `norm1` is the 1-norm of the scaled row, `x_max` the largest |x_j|.
[[nodiscard]] double end_point_tolerance(double feasibility_tolerance, double side, double norm1,
                                         double x_max, int exponent);

/// What read_end_point found. A point that passes need not be feasible: the tolerance grows with x.
/// read_rows decides that. The row is the one whose residual is the largest part of its
/// tolerance; residual and tolerance are in the caller's units.
struct EndPoint {
    bool passed = false;
    std::int64_t outside_box = -1; ///< the first variable not inside its bounds, -1 if none
    std::int64_t row = -1;         ///< -1 if no row has a finite side
    double residual = 0.0;         ///< an upper bound of the exact one, positive beyond the side
    double tolerance = 0.0;
};
/// Tests every bound and every finite row side at x, once: passed iff each x_j is inside its bounds
/// exactly and no row side is exceeded by more than end_point_tolerance, with the rounding error of
/// the residual counted against the point. Anything that is not finite fails.
/// @throws std::invalid_argument if the sizes differ.
[[nodiscard]] EndPoint read_end_point(const ScaledRows &rows, std::span<const double> x,
                                      std::span<const double> lower, std::span<const double> upper,
                                      double feasibility_tolerance);

/// Of every row with y_i != 0: how far x is from the side that y_i weights, the lower one if
/// y_i > 0, to either side of it. `distance` is the exact |a_i'x - side| in the caller's units,
/// rounded up, and `off` is 1 if it is more than feasibility_tolerance. `beyond_rounding` is 1 if
/// it is also more than feasibility_tolerance + N_i, N_i as for rows_within_tolerance(). A side
/// that is not there is infinitely far. All three are 0 for the other rows.
/// @throws std::invalid_argument if the sizes differ.
void rows_off_side(const ScaledRows &rows, std::span<const double> x, double feasibility_tolerance,
                   std::span<const double> y, std::span<std::uint8_t> off,
                   std::span<std::uint8_t> beyond_rounding, std::span<double> distance);

/// What a test of the rows found, in the caller's units. The row is the one with the largest
/// quotient of violation and limit.
struct RowTest {
    bool passed = false;
    std::int64_t failed = 0; ///< rows with a side that fails
    std::int64_t row = -1;   ///< -1 if no row has a finite side
    double violation = 0.0;  ///< of its worse side; an upper bound, negative inside
    double limit = 0.0;      ///< of that side
    double worst = 0.0;      ///< the quotient, 0 where no side is violated
};
/// The test that decides WORK, never a word: whether phase 1 has reached the caller's rows
/// a_i = (stored row) 2^-exponent[i], is to correct x or goes on. Its limit grows with x, and rows
/// that contradict each other can pass it; what a word needs is rows_within_tolerance().
/// A finite side b is met if its violation, summed exactly and rounded up, is at most
///   feasibility_tolerance + gamma_{n+1} (|a_i|'|x| + |b|) + (n + |a_i|_1) eta,
/// every operation of it rounded down, but never less than feasibility_tolerance, n being the
/// number of stored entries, gamma_k = k u / (1 - k u) and eta the smallest subnormal double. The
/// tolerance is absolute; the other terms cover the rounding of x and of the row as a reader in
/// double forms it, so that a row that he finds within the tolerance is within the limit, but for
/// the last place of the limit itself. The sum here is exact: for that alone one unit of |a_i|'|x|
/// would do. The limit is finite; a violation that is not finite fails. failed[i] is set to 1 for a
/// row that fails, else to 0.
/// @throws std::invalid_argument if the sizes differ.
[[nodiscard]] RowTest read_rows(const ScaledRows &rows, std::span<const double> x,
                                double feasibility_tolerance, std::span<std::uint8_t> failed);

/// The test behind the words "feasible" and "optimal": as read_rows, but a finite side is met only
/// if its violation, summed exactly and rounded up, is at most feasibility_tolerance. Nothing is
/// added to that, so rows that pass are met within it in exact arithmetic.
struct RowsMet {
    RowTest test; ///< `limit` is feasibility_tolerance for every side
    /// Rows with a side that is missed by more than feasibility_tolerance + N_i, where N_i =
    /// 2^-53 sum_j |a_ij x_j|, rounded down. Within that some real point that differs from x by at
    /// most 2^-53 |x_j| in each x_j meets this side, beyond it none does. Not said: that a double
    /// point does, or that one point serves two rows.
    std::int64_t beyond_rounding = 0;
};
/// @throws std::invalid_argument if the sizes differ.
[[nodiscard]] RowsMet rows_within_tolerance(const ScaledRows &rows, std::span<const double> x,
                                            double feasibility_tolerance);
/// What moving a point to x_new does to the rows, in the caller's units. The row is the one whose
/// change is the largest multiple of its limit, -1 if none is beyond its limit.
struct RowChange {
    bool allowed = true;
    std::int64_t row = -1;
    double change = 0.0;
    double limit = 0.0;
};
/// Whether x_new is x but for the drift that a working row may have: for every row with a finite
/// side, sum_j |a_ij| |x_new_j - x_j|, rounded up, is at most 2^-8 end_point_tolerance at x_new,
/// rounded down. For a row with two finite sides that is the smaller of its two tolerances.
/// Anything that is not finite is not allowed.
/// @throws std::invalid_argument if the sizes differ.
[[nodiscard]] RowChange read_change(const ScaledRows &rows, std::span<const double> x,
                                    std::span<const double> x_new, double feasibility_tolerance);
/// Whether the largest quotient of violation and limit is smaller at `after`.
[[nodiscard]] bool rows_improve(const RowTest &before, const RowTest &after);
/// Lowers the tolerance of every finite side, given for the stored rows, to the limit read_rows has
/// for it at x, times 2^exponent[i]. The result is a number and does not follow x.
/// @throws std::invalid_argument if the sizes differ.
void lower_tolerances(const ScaledRows &rows, std::span<const double> x,
                      double feasibility_tolerance, std::span<double> tolerance_lower,
                      std::span<double> tolerance_upper);

/// How far a move of the row sides goes, and the tolerance that is left of a row afterwards, both
/// in units of the feasibility tolerance. That a point phase 1 accepts at the moved sides mostly
/// passes read_rows at the original ones rests on
///   kRowSideMove + 0.99 kRowSideRest + (a share for drift and rounding) <= 1.
inline constexpr double kRowSideMove = 15.0 / 16.0;
inline constexpr double kRowSideRest = 3.0 / 64.0;
/// Moves every finite side of the stored rows outwards by kRowSideMove feasibility_tolerance
/// 2^exponent[i], rounded towards the side: never further. `rows` has the caller's sides, times the
/// power of two; where they cross, lower > upper. lower and upper are the present sides on entry,
/// and a present side that lies further out than the moved one stays. So does a side that the move
/// would make infinite. Returns the number of sides that changed.
/// @throws std::invalid_argument if the sizes differ.
[[nodiscard]] Index move_row_sides(const ScaledRows &rows, double feasibility_tolerance,
                                   std::span<double> lower, std::span<double> upper);
/// Lowers the tolerance of every finite side to what a move of the sides leaves of it: kRowSideRest
/// feasibility_tolerance and the rounding terms that read_rows allows for at x, times
/// 2^exponent[i]. `rows` as for move_row_sides. The result does not follow x.
/// @throws std::invalid_argument if the sizes differ.
void lower_tolerances_at_move(const ScaledRows &rows, std::span<const double> x,
                              double feasibility_tolerance, std::span<double> tolerance_lower,
                              std::span<double> tolerance_upper);
/// lower_tolerances where phase 1 has other sides than the caller, so that a tolerance counts from
/// the present side `lower` or `upper`: the limit of read_rows less the distance of that side from
/// the caller's, but not less than kRowSideRest feasibility_tolerance. For a row whose sides cross
/// the distance is computed; for any other it is taken as kRowSideMove feasibility_tolerance if the
/// sides were moved, and is 0 if not. `rows` as for move_row_sides.
/// @throws std::invalid_argument if the sizes differ.
void lower_moved_tolerances(const ScaledRows &rows, std::span<const double> lower,
                            std::span<const double> upper, std::span<const double> x,
                            double feasibility_tolerance, bool moved,
                            std::span<double> tolerance_lower, std::span<double> tolerance_upper);

/// The largest violation of a row side, summed exactly and rounded up, in the caller's units; 0 at
/// row -1 if no side is violated. A violation that is not finite counts as infinite. `lower` and
/// `upper` are sides of the caller's rows and stand in place of those in `rows`.
/// @throws std::invalid_argument if the sizes differ.
struct RowViolation {
    double size = 0.0;
    std::int64_t row = -1;
};
[[nodiscard]] RowViolation largest_violation(const ScaledRows &rows, std::span<const double> x,
                                             std::span<const double> lower,
                                             std::span<const double> upper);

/// weight_j >= the sum over the rows i of Gamma(k_i) |a_ij|, k_i entries in row i, for the bound of
/// violation_bounds. It depends on the matrix alone. `weight` has one entry for each column.
/// @throws std::invalid_argument if the sizes of the rows differ.
void activity_error_weights(const ScaledRows &rows, std::span<double> weight);

/// Encloses the sum of all violations at x, of the sides of `rows`, as stored, and of the bounds
/// lower <= x <= upper. No tolerance is taken off, so it is one fixed function of x as long as the
/// sides stay. Both ends are infinite if one is not known.
///
/// It costs one pass over the rows and one over x, not over the entries: activity_i is the caller's
/// a_i'x, added up from the k_i products of the row in any order, rounded to nearest, with fused
/// operations or without. Then it is off by at most Gamma(k_i) sum_j |a_ij x_j|, but for underflow,
/// and with the columns outside the sum over all rows is sum_j weight_j |x_j|.
/// @throws std::invalid_argument if the sizes differ.
[[nodiscard]] ObjectiveRange
violation_bounds(const ScaledRows &rows, std::span<const double> activity,
                 std::span<const double> x, std::span<const double> lower,
                 std::span<const double> upper, std::span<const double> weight);

/// distance_i = target_i - a_i'x on the stored rows where wanted[i] is not 0, summed exactly and
/// rounded once, to nearest; 0 elsewhere. Not finite if it overflows or x is not finite.
/// @throws std::invalid_argument if the sizes differ.
void exact_distances(const ScaledRows &rows, std::span<const double> x,
                     std::span<const double> target, std::span<const std::uint8_t> wanted,
                     std::span<double> distance);

} // namespace hven::detail::cert

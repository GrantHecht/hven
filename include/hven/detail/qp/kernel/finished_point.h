// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

#pragma once

#include <cstdint>
#include <vector>

#include <hven/detail/qp/kernel/terminal_caps.h>

/// @file
/// @brief What the kernel's result says about the point it ends at, beside status and reason: the
/// tests of a finished point, how the multipliers are to be read, and what holds each variable.
///
/// Signs: c + H x = A'y + z, so a multiplier of a lower side is >= 0.

namespace hven::detail::kernel {

/// How KernelResult::row_multipliers and bound_multipliers are to be read. Not derived from their
/// values: a tested vector can be 0.
enum class MultiplierState : std::uint8_t {
    kZeroed,   ///< both are 0 and say nothing; also at the iteration limit if none were returned,
               ///< and for kCrossedBounds
    kUntested, ///< of the last evaluation in the optimality phase: no test has read them, a sign
               ///< can be wrong, and they can belong to the point before the last step
    kTested,   ///< the pair that KernelResult::finished has read
    kProof,    ///< both are 0; KernelResult::multipliers is a proof of infeasibility, with signs
               ///< of its own
};

/// What holds a variable at the returned point. The side is that of its label. Where the bound of
/// the caller and that of the window |x_j - p_j| <= trust_radius coincide, it is the caller's.
///
/// A variable whose two sides are equal can be held by either: the sign of its multiplier names the
/// side, the lower one if z_j > 0. If z_j is 0, or the multipliers are neither tested nor untested,
/// it is a side of the caller if there is one at this value, the lower one first, and otherwise
/// the window's lower side.
///
/// A variable that was placed between two crossed bounds of the caller is held by one of them,
/// although its value is neither. A basic variable is held by nothing, also if its sides are equal.
enum class HeldBy : std::uint8_t {
    kNothing, ///< basic, superbasic or temporary, or there is no box: the solve never began
    kLowerBound,
    kUpperBound,
    kWindowLower,
    kWindowUpper,
};

/// What is known of a way down from a point that passes the four tests of an end, but whose second
/// order is not verified. Asked is every label of FinishedPoint::weakly_held, alone, along the
/// direction in which it moves while the other sides stay and the free labels follow. Only
/// kNoneFound comes from a complete search without a finding, and it is no proof of a minimizer:
/// directions that move two of these labels are not looked at.
enum class DescentSearch : std::uint8_t {
    kNotAsked,      ///< there is no such label, or the end does not need it
    kNoneFound,     ///< the curvature of each label takes away less than the tolerance allows
    kBlockedAtZero, ///< at least one label has a way down, and each such way has length 0
    kStopped,       ///< the search is not complete
    kSeenNotMade,   ///< a label has a way down, and the step along it was not made
    kGivenBack,     ///< a step was made, the solve ended worse, and the point before it is returned
};

/// The reading of a point at which nothing was left to release, or at which the optimality phase
/// could not decide how to go on.
struct FinishedPoint {
    /// The tests: every reading, the set of those that fail, the objective and x'Hx enclosed at the
    /// returned x for the caller's c and H, and the wrong-signed parts of the returned multipliers.
    /// `outcome` says whether they were read. By column `by_column` says how near the point is to
    /// the limits of its columns, those in the readings of the tests 2 to 4 are NaN, and no test
    /// reads the scale s; with kOneScale each reading has its limit.
    cert::TerminalCaps caps;
    /// The labels at a side whose multiplier is within its limit, and the temporary ones, in
    /// increasing order, read from the returned x and multipliers (cert::weakly_held()). A row that
    /// is beyond the limit of one column is not among them, also if it is within that of another.
    /// Nor is a label whose multiplier is a little above its limit, though a small movement off its
    /// side has a slope that counts as 0 too.
    std::vector<cert::Index> weakly_held;
    /// The statement that cert::second_order() makes of `evidence`, or kCertified in place of its
    /// kIndicated: see below. It is formed also where a test fails; then it speaks about H and the
    /// working sides only. At an error it was not formed: kUnverified, and `evidence` says nothing.
    ///
    /// Unless H is convex by its entries or declared so, the reduced Hessian is factorized for it
    /// over the superbasic labels and `weakly_held` together, for this statement alone: that the
    /// objective curves upwards along each of them alone does not make it convex over all. If a
    /// solve fails and the labels are as before, the statement is kUnverified and
    /// KernelResult::basis_reason names the status; the end is that of the tests all the same. It
    /// is kUnverified too if there are more labels than KernelOptions::superbasic_limit, or if the
    /// factors of the basis are updated ones, which they are only without
    /// KernelOptions::refactor_before_end.
    ///
    /// kCertified is found by no solve itself: with KernelOptions::certify_second_order the
    /// returned answer is read once more by itself, and this word is all that it changes:
    /// `evidence` stays that of the solve.
    cert::SecondOrder report = cert::SecondOrder::kUnverified;
    cert::SecondOrderEvidence evidence;
    /// Whether the objective can still fall from here.
    DescentSearch search = DescentSearch::kNotAsked;
};

} // namespace hven::detail::kernel

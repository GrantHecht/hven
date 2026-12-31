// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

#pragma once

#include <cstdint>
#include <vector>

#include <hven/detail/qp/kernel/terminal_caps.h>

/// @file
/// @brief What the kernel's result says about the point it ends at, beside status and reason: the
/// tests of a finished point, how the multipliers are to be read, and what holds each variable. And
/// the point 0 in place of an end that is next to it.
///
/// Signs: c + H x = A'y + z, so a multiplier of a lower side is >= 0.

namespace hven::detail::kernel {

struct KernelInput;
struct KernelResult;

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
    kStopped,       ///< the search is not complete, or no step has shown the fall of a way down
    kSeenNotMade,   ///< a step that holds every row and side lowers the objective; it was not made
    kGivenBack,     ///< it was made, the solve ended worse, and the point before it is returned
};

/// The reading of a point at which nothing was left to release, or at which the optimality phase
/// could not decide how to go on.
struct FinishedPoint {
    /// The tests: every reading, the set of those that fail, and with
    /// KernelOptions::certify_second_order the objective and x'Hx enclosed at the returned x for
    /// the caller's c and H (otherwise both at their defaults, infinite), and the wrong-signed
    /// parts of the returned multipliers.
    /// `outcome` says whether they were read. By column `by_column` says how near the point is to
    /// the limits of its columns; the limits in the readings of the tests 2 to 4 are NaN.
    cert::TerminalCaps caps;
    /// The labels that first order does not hold, in increasing order, read from the returned x and
    /// multipliers (cert::weakly_held()). A label whose multiplier is a little above its limit is
    /// not among them, though a small movement off its side has a slope that counts as 0 too.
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
    /// `evidence` stays that of the solve. A point is certified only if no price is too small to
    /// count: only if `weakly_held` is empty.
    cert::SecondOrder report = cert::SecondOrder::kUnverified;
    cert::SecondOrderEvidence evidence;
    /// What the search for a way down from here has found.
    DescentSearch search = DescentSearch::kNotAsked;
};

/// Moves a kOptimal end of minimize() for `in` to x = 0 with its labels, if everything that makes a
/// point kOptimal has been found to hold there. For a caller to whom 0 is a point of its own, as
/// the present iterate is to one that solves for a step: a solve that starts at a minimizer can
/// end beside it by a rounding, with an objective above that at 0.
///
/// True: every side that a label is held at is 0, exactly; 0 passes the tests of a finished point
/// (cert::read_terminal_caps()) with the multipliers of the rows of `r`; and the word on the second
/// order holds at 0. kConvex and kDeclared speak of H alone. kIndicated and kCertified speak of
/// the labels too, and hold only if every label that is weakly held at 0 was so at the end of the
/// solve; the word is then kIndicated. Everything in `r` that speaks of the point is that of 0
/// then. The labels and the evidence for the second order stay as they are, and so do the counters
/// and what they say of the way of the solve.
///
/// False: `r` is as it was. Also with pairs of sides that cross, and for an end with
/// KernelResult::fall_since_left, which is measured to the end of the solve.
///
/// It reads `in` anew and nothing that a solve has kept. For a thread that does not flush subnormal
/// numbers, as read_problem().
/// @throws std::invalid_argument as read_problem(), for an `in` that minimize() refuses
[[nodiscard]] bool move_end_to_zero(const KernelInput &in, KernelResult &r);

} // namespace hven::detail::kernel

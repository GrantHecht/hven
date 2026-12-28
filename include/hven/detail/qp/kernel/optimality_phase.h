// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

#pragma once

#include <hven/detail/qp/kernel/feasibility_kernel.h>
#include <hven/detail/qp/kernel/kernel_workspace.h>

/// @file
/// @brief The optimality phase of the classical active-set QP kernel: from the feasible end of the
/// feasibility phases along directions of descent.
///
/// The steps are those of an ordinary code and none of them is proved to lower the objective. The
/// slope and the curvature along a direction are formed in plain arithmetic (line_rates), and the
/// direction is turned downhill. A curvature no larger than what rounding is estimated to make of
/// none counts as 0 (LineRates), also where it is right. The step then goes to the first side, past
/// the minimizer and even uphill, and the direction ends where no side is in the way, because the
/// exact reading before "unbounded" (below) finds the curvature. So a solve can end without an
/// answer where the objective curves along a direction only slightly against the size of the terms.
/// The step goes to the minimizer along the line or to the first side in the way, whichever is
/// nearer, and to the side where they are equal; the new point is rounded into the box and onto
/// that side (cert::rounded_step). If the side cannot be added, or a number is not finite, the
/// direction is dropped after whatever part of the step could be made. The labels can change
/// without a step: a side that x is on is added at once. What the result says rests on the tests of
/// the last point alone.
///
/// Neither "terminal" nor "unbounded" nor an error that this phase finds itself rests on
/// multipliers or on a direction formed with updated factors: the basis is factorized anew first
/// (KernelOptions::refactor_before_end). That is not so for the iteration limit with its
/// multipliers, for kSuperbasicLimit, for what the basis layer reports, and where an overflow of
/// the rates of a direction ends the solve. The factor of the reduced Hessian, which follows the
/// exchanges, is formed anew and the question asked again before such an end, before "stationary",
/// before Newton steps are given up, before a label is refused a place in it, and where a direction
/// cannot be formed with it. An updated one can still decide: that overflow, which ends the solve
/// with a numerical error; that a released label whose slope comes out positive is put back; that a
/// step with a released direction is dropped; and that such a direction is lost after a side. The
/// last three can cost a step or an iteration; none of the four gives "terminal" or "unbounded". If
/// that factorization fails, its status ends the solve, not the end it was made for;
/// OptimalityCounters::exit_refactorized_status tells.
///
/// When nothing is left to release, the point is tested on the caller's data (finished_point.h):
/// KernelStatus::kOptimal or kInexact.
///
/// The superbasic labels that move together are those of a factor of the reduced Hessian
/// (reduced_factor.h), at most KernelOptions::superbasic_limit; the others are held at their values
/// (LabelState::kTemporary). In each iteration the first of these applies:
///   - the label that was released before moves on, in a direction conjugate to those of the
///   factor;
///   - if a multiplier of a label of the factor is beyond the tolerance, all of them take the
///   Newton
///     step;
///   - a held label whose multiplier is within the tolerance joins the factor without a move, if
///     the objective curves upwards along its direction and enough so that a bound of the
///     curvature can be expected with it;
///   - one label is released, first the held one with the largest multiplier in the caller's units,
///     then, if none is left, the working row or the variable on a bound that price_rule.h puts
///     first. By column (below) a held label that may not join the factor is left as it is if the
///     point can pass with it, and else is released only when there is no other. The label moves
///     until a side stops it or until the minimizer along its line. There it joins the factor if a
///     bound of the curvature is found with it, and is held if not. Held so, it is released again,
///     by both rules, only when there is no other. If its direction leads uphill off its side, it
///     is put back, and the next iteration makes the Newton step, however small the multipliers of
///     the labels of the factor are. If that step is not made, the label is passed over at this x;
///   - labels that were held so and have a term with each other come nearer to the minimizer over
///     all of them only in alternating steps. When each one with work has had a turn, or is
///     refused or put back after the second chance (below), and nothing else has happened in
///     between, they join the factor together, if there is one, also without a bound. The second
///     chance comes first if a label is refused or put back.
/// To join without a move and to be released a label needs a bound that shows the present reduced
/// Hessian to be positive definite. Where none is found, on fresh factors of the basis, the point
/// is judged as it stands. What the result then says rests on the tests of the point, with a
/// reduced Hessian that is formed for them alone, and on nothing that the loop has kept: such an
/// end can be kOptimal. ReducedCounters tells.
///
/// So it is judged where a multiplier beyond the tolerance has no certified sign and no other label
/// can be released.
///
/// "The tolerance" of a multiplier here is that of dual_limits.h for its column: m_j to release a
/// label, m_j + F_j for the labels of the factor, and 10 m_j + F_j where a label is given up: a
/// held one that joins without a move, a sign that stays open. A slack has none of its own. It
/// counts as beyond where the rows that the tests would give the multiplier 0 are beyond the limit
/// of a column together, and it is beyond its share of that. Where the question is whether an end
/// is possible, the multiplier of a column and the rows that would lose theirs are taken together
/// against 10 m_j + F_j: two labels that are each within it can be beyond it in one column. A label
/// whose step cannot be made is put back, or held if it has moved or has passed a side, and the
/// others have their turn. So they have after a Newton step that cannot be made, whatever the
/// multipliers of its labels are: these stay as they are, and where no other label is left the
/// tests of the end read them. With KernelOptions::dual_rule = kOneScale the tolerance is one
/// number for all labels.
///
/// THIS VERSION IS INCOMPLETE: the list below. A label is released only if its multiplier is
/// beyond the optimality tolerance and beyond a bound of its own rounding error. That bound needs
/// one for the inverse of the basis. Where the basis layer has proved none, which is the rule, its
/// estimate stands in, and the sign is likely, not proved.
///
/// Cycling. Where the objective has not fallen for some releases, a release writes the working
/// sides, the held labels and its own label into a ledger, with the objective. The same line is not
/// used again unless the objective is lower, but for one time after a reset that moved x; the label
/// is passed over then. What a milestone is stands in release_ledger.h. So the releases of a solve
/// are bounded in number, through resets and repairs too. How often the sequence can be reset is
/// bounded by the iteration limit alone. A label whose direction goes uphill off its side is put
/// back before any step, and the labels of the factor take a Newton step first. If every label is
/// passed over, once in a solve an empty ledger is begun and the smallest labels are taken, in and
/// out, until the next real step; out only with a rate that is not small against the largest one.
/// If they are all passed over after that too, the point is judged as it stands: a solve can still
/// end so without an answer (ReducedCounters::stops_passed_over). So it can where a label that was
/// put back without a step is not tried again in the same place (ReducedCounters::stops_set_aside).
/// The ledger has room for 2^20 lines. When it is full, nothing is passed over any more, and only
/// the iteration limit ends a cycle: with the default limit that needs about 210000 variables,
/// inequality rows and bounded variables in all. OptimalityCounters::releases_unrecorded tells.
///
/// The ratio test passes over a side whose rate is within the rounding noise of the direction, but
/// for those of the label that moves. Before "unbounded" these sides are read once with exact sums
/// and corrected directions (ray_certificate.h). If one of them is real and the direction leads to
/// it, it counts for the rest of the iteration and the step goes there; if its label cannot leave
/// the basis, the direction ends at that side. The direction also ends if it does not lead to such
/// a side, if nothing is decided, or if none is real but the ray does not stand
/// (OptimalityCounters::unbounded_withheld): the other labels have their turn then. Else the solve
/// ends with kUnbounded, and OptimalityCounters::ray_exact, ray_length and ray_fall say what is
/// proved.
///
/// Missing:
///   - a proof of the rank of the basis where the bound of the curvature or the sign of a
///     multiplier fails for want of one,
///   - the correction of a last point that misses a row by more than the tolerance, and another
///     start of the feasibility phases from it,
///   - before "unbounded", a correction of a point that misses a row, on which the direction can
///     rest,
///   - the correction of the drift of the working rows between resets,
///   - a report of how much the resets have raised the objective,
///   - the point that a release has saved (KernelOptions::return_to_saved): it is dropped when
///     this phase begins, so no end of this phase returns to it,
///   - this phase after such a return: the solve ends at the point that was put back.

namespace hven::detail::kernel {

/// find_feasible_point, and from a feasible end on the optimality phase.
/// @throws as find_feasible_point
[[nodiscard]] KernelResult minimize(const KernelInput &in, const KernelStart &start,
                                    const KernelOptions &options = {});
/// With a basis layer that is kept from solve to solve, as find_feasible_point says.
[[nodiscard]] KernelResult minimize(const KernelInput &in, const KernelStart &start,
                                    const KernelOptions &options, basis::BasisLayer &layer);
/// The same with the memory of earlier solves, which changes no result. After an exception the
/// workspace is as good as before.
[[nodiscard]] KernelResult minimize(const KernelInput &in, const KernelStart &start,
                                    const KernelOptions &options, basis::BasisLayer &layer,
                                    KernelWorkspace &workspace);

} // namespace hven::detail::kernel

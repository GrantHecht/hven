// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

#pragma once

#include <hven/detail/qp/kernel/feasibility_kernel.h>

/// @file
/// @brief The optimality phase of the classical active-set QP kernel: from the feasible end of the
/// feasibility phases along directions of certified descent.
///
/// Every step of positive length is made by certified_axpy and is kept only if the new point passes
/// cert::read_end_point and the objective c'x + x'Hx / 2 is shown to fall between the two stored
/// points, by certify_descent or by cert::exact_change. One exception: a step to a side whose gain
/// is lost in the rounding of the new point is made once for each side's label between two resets;
/// OptimalityCounters::step_ascent_hi bounds what such steps have cost. Otherwise the point stays.
/// The labels can change without a step: a side that x is on is added at once.
///
/// Neither "terminal" nor "unbounded" nor an error that this phase finds itself rests on
/// multipliers or on a direction formed with updated factors: the basis is factorized anew first
/// (KernelOptions::refactor_before_end). That is not so for kReducedHessianNotAvailable, for the
/// iteration limit with its multipliers, and for what the basis layer reports. If that
/// factorization fails, its status ends the solve, not the end it was made for;
/// OptimalityCounters::exit_refactorized_status tells.
///
/// When nothing is left to release, the point is tested on the caller's data (finished_point.h):
/// KernelStatus::kOptimal or kInexact.
///
/// THIS VERSION IS INCOMPLETE. Where a rule is missing it ends with KernelStatus::kNoVerdict and
/// the name of that rule. It holds every superbasic label at its value (LabelState::kTemporary) and
/// releases one label at a time, which then moves until a side stops it: first the held label with
/// the largest multiplier in the caller's units, then, if none is left, the working row or the
/// variable on a bound that price_rule.h puts first. A label is released only if its multiplier is
/// beyond the optimality tolerance and beyond a bound of its own rounding error. That bound needs
/// one for the inverse of the basis. Where the basis layer has proved none, which is the rule, its
/// estimate stands in, and the sign is likely, not proved. Nothing prevents cycling but the
/// iteration limit.
///
/// The ratio test passes over a side whose rate is within the rounding noise of the direction, but
/// for those of the label that moves. Before "unbounded" these sides are read once with exact sums
/// and corrected directions (ray_certificate.h). If one of them is real and the
/// direction leads to it, it counts for the rest of the iteration and the step goes there; the
/// label of such a side can as a rule not leave the basis, so that the solve ends with
/// kRankUndecided at that side. If the direction does not lead to it, or nothing is decided, the
/// solve ends with kSideOutOfReach. If none is real, it ends with kUnbounded, and
/// OptimalityCounters::ray_exact, ray_length and ray_fall say what is proved.
///
/// Missing:
///   - the factor of the reduced Hessian, which a minimizer along a line needs
///     (kReducedHessianNotAvailable),
///   - the same factor at a last point with a superbasic label. No such point is reached here; one
///     with a held label is optimal only if the objective is convex or declared so,
///   - the correction of a last point that misses a row by more than the tolerance, and another
///     start of the feasibility phases from it,
///   - before "unbounded", a correction of a point that misses a row, on which the direction can
///     rest,
///   - the correction of the drift of the working rows between resets,
///   - a report of how much the resets have raised the objective.

namespace hven::detail::kernel {

/// find_feasible_point, and from a feasible end on the optimality phase.
/// @throws as find_feasible_point
[[nodiscard]] KernelResult minimize(const KernelInput &in, const KernelStart &start,
                                    const KernelOptions &options = {});
/// With a basis layer that is kept from solve to solve, as find_feasible_point says.
[[nodiscard]] KernelResult minimize(const KernelInput &in, const KernelStart &start,
                                    const KernelOptions &options, basis::BasisLayer &layer);

} // namespace hven::detail::kernel

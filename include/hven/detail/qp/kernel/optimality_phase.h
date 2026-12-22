// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

#pragma once

#include <hven/detail/qp/kernel/feasibility_kernel.h>

/// @file
/// @brief The optimality phase of the classical active-set QP kernel: from the feasible end of the
/// feasibility phases along directions of certified descent.
///
/// Every step of positive length is made by certified_axpy and is kept only if certify_descent
/// proves, for the stored points, that the objective c'x + x'Hx / 2 falls, and if the new point
/// passes cert::read_end_point. Otherwise the point stays. The labels can change without a step: a
/// side that x is on is added at once.
///
/// Neither "terminal" nor "unbounded" nor an error that this phase finds itself rests on
/// multipliers or on a direction formed with updated factors: the basis is factorized anew first
/// (KernelOptions::refactor_before_end). That is not so for kReducedHessianNotAvailable, for the
/// iteration limit with its multipliers, and for what the basis layer reports. If that
/// factorization fails, its status ends the solve, not the end it was made for;
/// OptimalityCounters::exit_refactorized_status tells.
///
/// THIS VERSION IS INCOMPLETE, and it never says that a point is optimal. It ends with
/// KernelStatus::kNoVerdict and the rule that is missing. It holds every superbasic label at its
/// value (LabelState::kTemporary) and releases one label at a time, which then moves until a side
/// stops it: first the held label with the largest multiplier in the caller's units, then, if none
/// is left, the working row or the variable on a bound that price_rule.h puts first. A label is
/// released only if its multiplier is beyond the optimality tolerance and beyond a bound of its own
/// rounding error. That bound needs one for the inverse of the basis. Where the basis layer has
/// proved none, which is the rule, its estimate stands in, and the sign is likely, not proved.
/// Nothing prevents cycling but the iteration limit. Missing:
///   - the factor of the reduced Hessian, which a minimizer along a line needs
///     (kReducedHessianNotAvailable),
///   - the tests of a last point (kTerminalUntested),
///   - a second look, before "unbounded", at the sides that the ratio test has passed over
///     (kUnbounded is no proof),
///   - the correction of the drift of the working rows between resets,
///   - a report of how much the resets have raised the objective,
///   - the point that the release of the feasibility phases has saved: it is dropped when this
///   phase
///     begins, so an end here never returns to it (KernelOptions::return_to_saved),
///   - this phase after such a return: the solve ends at the point that was put back.

namespace hven::detail::kernel {

/// find_feasible_point, and from a feasible end on the optimality phase.
/// @throws as find_feasible_point
[[nodiscard]] KernelResult minimize(const KernelInput &in, const KernelStart &start,
                                    const KernelOptions &options = {});
[[nodiscard]] KernelResult minimize(const KernelInput &in, const KernelStart &start,
                                    const KernelOptions &options, basis::BasisLayer &layer);

} // namespace hven::detail::kernel

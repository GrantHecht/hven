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
/// passes cert::read_end_point. Otherwise point and labels stay what they were.
///
/// THIS VERSION IS INCOMPLETE, and it never says that a point is optimal. It ends with
/// KernelStatus::kNoVerdict and the rule that is missing. It holds every superbasic label at its
/// value (LabelState::kTemporary) and releases one label at a time, which then moves until a side
/// stops it: first the held label with the largest multiplier in the caller's units, then, if none
/// is left, the working row or the variable on a bound that price_rule.h puts first. A label is
/// released only if its multiplier is beyond the optimality tolerance and beyond a bound of its own
/// rounding error. Nothing prevents cycling but the iteration limit. Missing:
///   - the factor of the reduced Hessian, which a minimizer along a line needs
///     (kReducedHessianNotAvailable),
///   - the tests of a last point (kTerminalUntested),
///   - the correction of the drift of the working rows between resets.

namespace hven::detail::kernel {

/// find_feasible_point, and from a feasible end on the optimality phase.
/// @throws as find_feasible_point
[[nodiscard]] KernelResult minimize(const KernelInput &in, const KernelStart &start,
                                    const KernelOptions &options = {});
[[nodiscard]] KernelResult minimize(const KernelInput &in, const KernelStart &start,
                                    const KernelOptions &options, basis::BasisLayer &layer);

} // namespace hven::detail::kernel

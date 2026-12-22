// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

#pragma once

// ends.h -- the four places at which kernel_sets.cpp depends on what the kernel's result carries.
// A change of the result type is followed here and nowhere else in the program.

#include <optional>
#include <string>

#include <hven/detail/qp/kernel/feasibility_kernel.h>

#include "qp/support/known_answers.h"

namespace hven::kernel_sets {

/// What the end says about the problem.
///
/// This version of the kernel has no status "optimal". Its end kTerminalUntested, nothing is left
/// to release, is judged as if it said "optimal": it is the end that the tests of a finished point
/// will be asked at. A right one shows less than it seems to, and a wrong one is no wrong statement
/// of this version. When the status exists, it takes the place of this end here.
///
/// kUnbounded is no proof in this version (KernelReason::kUnbounded) and is judged all the same: a
/// wrong one makes the program fail unless its option --list-unbounded is given.
inline known_answers::Claim claim_of(const detail::kernel::KernelResult &r) {
    using detail::kernel::KernelReason;
    using detail::kernel::KernelStatus;
    using known_answers::Claim;
    if (r.status == KernelStatus::kInfeasible) {
        return Claim::kInfeasible;
    }
    if (r.status == KernelStatus::kNoVerdict && r.reason == KernelReason::kTerminalUntested) {
        return Claim::kOptimal;
    }
    if (r.reason == KernelReason::kUnbounded) {
        return Claim::kUnbounded;
    }
    return Claim::kNone;
}

/// What the end reports about the second order, whatever its status is. This version reports
/// nothing. "Convex by the caller's word" is judged like "convex by a proof": the program must not
/// give that word for a problem whose H is indefinite, and today it gives it for none.
inline known_answers::SecondOrderReport report_of(const detail::kernel::KernelResult & /*r*/) {
    return known_answers::SecondOrderReport::kNone;
}

/// Whether the end is not called optimal ONLY because the second order is an indication and no
/// proof: every test of a finished point holds, and the report is "indicated". No value: the result
/// type does not say, as in this version, which has neither the tests nor the report.
inline std::optional<bool> only_indicated(const detail::kernel::KernelResult & /*r*/) {
    return std::nullopt;
}

/// THE PLACE OF THE EXACT CHECKER of an end. It is called once for every solve that returned, with
/// the dense copy of the caller's data (made before the solve and never seen by the kernel), the
/// input the kernel was given, and its result. An empty text: nothing is wrong; any other text is
/// printed and counted, and the program fails. No value: there is no checker, as now, and the table
/// says so.
inline std::optional<std::string> check_end(const known_answers::Problem & /*problem*/,
                                            const detail::kernel::KernelInput & /*input*/,
                                            const detail::kernel::KernelResult & /*result*/) {
    return std::nullopt;
}

} // namespace hven::kernel_sets

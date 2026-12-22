// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

#pragma once

// ends.h -- the five places at which kernel_sets.cpp depends on what the kernel's result carries.
// A change of the result type is followed here and nowhere else in the program.

#include <algorithm>
#include <optional>
#include <string>

#include <hven/detail/qp/kernel/feasibility_kernel.h>

#include "qp/support/exact_terminal.h"
#include "qp/support/known_answers.h"

namespace hven::kernel_sets {

/// What the end says about the problem. kUnbounded is no proof (KernelReason::kUnbounded) and is
/// judged all the same: a wrong one makes the program fail unless its option --list-unbounded is
/// given.
inline known_answers::Claim claim_of(const detail::kernel::KernelResult &r) {
    using detail::kernel::KernelReason;
    using detail::kernel::KernelStatus;
    using known_answers::Claim;
    if (r.status == KernelStatus::kInfeasible) {
        return Claim::kInfeasible;
    }
    if (r.status == KernelStatus::kOptimal) {
        return Claim::kOptimal;
    }
    if (r.reason == KernelReason::kUnbounded) {
        return Claim::kUnbounded;
    }
    return Claim::kNone;
}

/// What the end reports about the second order, also where it is not called optimal. "Convex by the
/// caller's word" is judged like "convex by a proof": the program must not give that word for a
/// problem whose H is indefinite, and today it gives it for none.
inline known_answers::SecondOrderReport report_of(const detail::kernel::KernelResult &r) {
    using detail::cert::SecondOrder;
    using known_answers::SecondOrderReport;
    if (!r.finished) {
        return SecondOrderReport::kNone;
    }
    switch (r.finished->report) {
    case SecondOrder::kConvex:
    case SecondOrder::kDeclared:
        return SecondOrderReport::kConvex;
    case SecondOrder::kCertifiedStrict:
        return SecondOrderReport::kStrict;
    default:
        return SecondOrderReport::kUncertified;
    }
}

/// Whether the end is not called optimal ONLY because the second order is an indication and no
/// proof: every test of a finished point holds, and the report is "indicated".
inline std::optional<bool> only_indicated(const detail::kernel::KernelResult &r) {
    return r.finished && r.finished->only_indicated();
}

/// Whether an end is reported as a certified strict minimizer, and whether it has a superbasic
/// label: then the report rests on the reduced Hessian and not on a corner alone. `slack`: one of
/// these labels is a slack.
struct Strict {
    bool reported = false;
    bool superbasic = false;
    bool slack = false;
};
inline Strict strict_of(const detail::kernel::KernelResult &r) {
    Strict out;
    out.reported = r.finished && r.finished->report == detail::cert::SecondOrder::kCertifiedStrict;
    out.superbasic = out.reported && std::count(r.labels.state.begin(), r.labels.state.end(),
                                                detail::basis::LabelState::kSuperbasic) > 0;
    const auto slacks =
        r.labels.state.end() - static_cast<std::ptrdiff_t>(r.row_multipliers.size());
    out.slack = out.superbasic && std::count(slacks, r.labels.state.end(),
                                             detail::basis::LabelState::kSuperbasic) > 0;
    return out;
}

/// The exact check of an end that is called optimal, on the caller's data and what was returned.
/// Empty: nothing is wrong. Any other text is printed and counted, and the program fails. No value:
/// the end was not called optimal, and nothing was checked.
inline std::optional<std::string> check_end(const known_answers::Problem & /*problem*/,
                                            const detail::kernel::KernelInput &input,
                                            const detail::kernel::KernelResult &result) {
    if (result.status != detail::kernel::KernelStatus::kOptimal) {
        return std::nullopt;
    }
    const std::string defect = kernel_test::terminal_defect(input, result);
    const bool strict =
        result.finished && result.finished->report == detail::cert::SecondOrder::kCertifiedStrict;
    return defect.empty() && strict ? kernel_test::strict_defect(input, result) : defect;
}

} // namespace hven::kernel_sets

// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

#pragma once

// ends.h -- the five places at which kernel_sets.cpp depends on what the kernel's result carries.
// A change of the result type is followed here and nowhere else in the program.

#include <algorithm>
#include <array>
#include <optional>
#include <string>
#include <vector>

#include <hven/detail/qp/kernel/feasibility_kernel.h>

#include "qp/support/exact_optimal.h"
#include "qp/support/known_answers.h"

namespace hven::kernel_sets {

/// What the end says about the problem. kUnbounded is a proof (KernelReason::kUnbounded;
/// kUnboundedUncertified is no proof and claims nothing) and is judged all the same: a wrong one
/// makes the program fail unless its option --list-unbounded is given.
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
    case SecondOrder::kCertified:
    case SecondOrder::kIndicated:
        return SecondOrderReport::kStrict;
    default:
        return SecondOrderReport::kUncertified;
    }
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
    out.reported = r.finished && r.finished->report == detail::cert::SecondOrder::kCertified;
    out.superbasic = out.reported && std::count(r.labels.state.begin(), r.labels.state.end(),
                                                detail::basis::LabelState::kSuperbasic) > 0;
    const auto slacks =
        r.labels.state.end() - static_cast<std::ptrdiff_t>(r.row_multipliers.size());
    out.slack = out.superbasic && std::count(slacks, r.labels.state.end(),
                                             detail::basis::LabelState::kSuperbasic) > 0;
    return out;
}

/// A miss in which fewer than 40 of the 53 bits of a number cancel along a direction without upward
/// curvature: no rounding of the curvature explains it, only a wrong direction does, from a basis
/// that is nearly singular. A flat direction, where all cancel, is not one.
inline bool unexplained_miss(const kernel_test::OptimalReading &read) {
    return read.reduced == kernel_test::OptimalReading::Reduced::kMiss && read.lost_bits &&
           *read.lost_bits < 40;
}

/// Counts of the four exact readings of a declaration, and the least violation size found.
struct DeclaredCounts {
    std::array<int, 4> readings{};
    std::optional<int> smallest_k;
    int no_k = 0;
    void add(const kernel_test::OptimalReading &read, detail::cert::SecondOrder report) {
        if (report != detail::cert::SecondOrder::kDeclared) {
            return;
        }
        ++readings[static_cast<std::size_t>(read.declared)];
        if (read.declared_k && (!smallest_k || *read.declared_k < *smallest_k)) {
            smallest_k = read.declared_k;
        }
        if (read.declared == kernel_test::OptimalReading::Declared::kIndefinite &&
            !read.declared_k) {
            ++no_k;
        }
    }
};

/// The exact check of an end that is called optimal, on the caller's data and what was returned
/// (support/exact_optimal.h), and one thing that it cannot see: that every label that is free or
/// weakly held had a pivot. A `false_word` is printed and counted, and the program fails. A miss is
/// counted, and a failure only if it is an unexplained_miss(). No value: the end was not called
/// optimal, and nothing was checked.
inline std::optional<kernel_test::OptimalReading>
check_end(const detail::kernel::KernelInput &input, const detail::kernel::KernelResult &result) {
    using detail::cert::SecondOrder;
    if (result.status != detail::kernel::KernelStatus::kOptimal) {
        return std::nullopt;
    }
    if (!result.finished) {
        return kernel_test::OptimalReading{.false_word = "optimal without a finished point"};
    }
    const detail::kernel::FinishedPoint &f = *result.finished;
    kernel_test::OptimalReading out =
        kernel_test::judge_optimal(input, result, f.report, &f.weakly_held);
    if (out.false_word.empty() &&
        (f.report == SecondOrder::kIndicated || f.report == SecondOrder::kCertified)) {
        const auto free = std::count(result.labels.state.begin(), result.labels.state.end(),
                                     detail::basis::LabelState::kSuperbasic) +
                          static_cast<std::ptrdiff_t>(f.weakly_held.size());
        if (f.evidence.joint_labels != free || f.evidence.joint_pivots != free) {
            out.false_word = "pivots " + std::to_string(f.evidence.joint_pivots) + " and labels " +
                             std::to_string(f.evidence.joint_labels) + " of " +
                             std::to_string(free);
        }
    }
    return out;
}

} // namespace hven::kernel_sets

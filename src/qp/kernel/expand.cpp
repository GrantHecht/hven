// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// expand.cpp -- the QP kernel's expanding tolerance and phase-1 step length
// (detail/qp/kernel/expand.h). Compiled under the target's ordinary flags: nothing here is a
// certificate, and no decision rests on two different roundings of the same quotient.

#include <algorithm>
#include <cmath>
#include <cstddef>

#include <hven/detail/core/finite_screen.h>
#include <hven/detail/qp/kernel/expand.h>

#include "build_mode.h"

namespace hven::detail::kernel {

namespace {
constexpr double kHarmlessSpeed = 0x1p-12; // of the smallest row tolerance
} // namespace

double expansion(double delta, Index length) { return 0.49 * delta / static_cast<double>(length); }

double expanded_tolerance(double delta, Index k, Index length) {
    // Nothing is added at k = 0: 0 times an overflowed tolerance is not a number.
    return k == 0 ? 0.5 * delta
                  : std::fma(0.5, delta, static_cast<double>(k) * expansion(delta, length));
}

bool rate_counts(double rate, [[maybe_unused]] double direction_norm, bool entering) {
    return entering || !(std::abs(rate) < kPivotTolerance);
}

double limit_correction(double fraction, double distance, double speed, double delta_min) {
    if (speed <= kHarmlessSpeed * delta_min) {
        return fraction;
    }
    const double reached = distance / speed;
    return is_finite(reached) ? std::min(fraction, reached) : fraction;
}

double frozen_entry_threshold(double tolerance, double allowance, double drift, double delta) {
    return std::min(std::max(tolerance, allowance) + drift, (0.99 + 0x1p-8) * delta);
}

namespace {
double tolerance_reached(const HardSide &s) { return (s.tolerance - s.residual) / s.rate; }
double side_reached(const HardSide &s) { return -s.residual / s.rate; }
} // namespace

RatioTest ratio_test(std::span<const HardSide> sides, SideOrder order) {
    Index binding = -1;
    double limit = 0.0;
    for (std::size_t c = 0; c < sides.size(); ++c) {
        const double step = tolerance_reached(sides[c]);
        if (is_finite(step) && (binding < 0 || step < limit)) {
            limit = step;
            binding = static_cast<Index>(c);
        }
    }
    return binding < 0 ? RatioTest{} : second_pass(sides, limit, binding, order);
}

RatioTest second_pass(std::span<const HardSide> sides, double limit, Index binding,
                      SideOrder order) {
    const bool by_rate = order == SideOrder::kLargestRate;
    RatioTest out;
    out.binding = binding;
    out.limit = limit;
    double least = 0.0;
    if (!by_rate) {
        const Index largest = second_pass(sides, limit, binding).blocker;
        least = kWeakRate * sides[static_cast<std::size_t>(largest)].rate;
    }
    double reach = 0.0;
    for (std::size_t c = 0; c < sides.size(); ++c) {
        const double step = side_reached(sides[c]);
        // The binding side qualifies by its index. With IEEE quotients the comparison would say so
        // too; the ordinary flags may round the two quotients differently.
        if (static_cast<Index>(c) != binding &&
            !(is_finite(step) && is_finite(tolerance_reached(sides[c])) && step <= limit)) {
            continue;
        }
        if (sides[c].rate < least) {
            continue;
        }
        const bool better =
            out.blocker < 0 ||
            (by_rate && sides[c].rate > sides[static_cast<std::size_t>(out.blocker)].rate) ||
            ((!by_rate || sides[c].rate == sides[static_cast<std::size_t>(out.blocker)].rate) &&
             sides[c].label < sides[static_cast<std::size_t>(out.blocker)].label);
        if (better) {
            out.blocker = static_cast<Index>(c);
            reach = step;
        }
    }
    const HardSide &r = sides[static_cast<std::size_t>(out.blocker)];
    out.step =
        r.row ? std::min(limit, std::max(reach, r.expansion / r.rate)) : std::max(reach, 0.0);
    return out;
}

BreakpointSearch breakpoint_search(std::vector<Breakpoint> &points, double slope) {
    std::sort(points.begin(), points.end(), [](const Breakpoint &a, const Breakpoint &b) {
        return a.step < b.step || (a.step == b.step && a.label < b.label);
    });
    BreakpointSearch out;
    for (std::size_t k = 0; k < points.size(); ++k) {
        slope += points[k].rate;
        out = {static_cast<Index>(k), points[k].step};
        if (slope >= 0.0) {
            break;
        }
    }
    return out;
}

bool side_stops_first(const RatioTest &hard, const BreakpointSearch &sum) {
    return hard.blocker >= 0 && (sum.index < 0 || hard.step <= sum.step);
}

} // namespace hven::detail::kernel

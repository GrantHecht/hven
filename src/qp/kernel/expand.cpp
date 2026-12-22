// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// expand.cpp -- the QP kernel's expanding tolerance and phase-1 step length
// (detail/qp/kernel/expand.h). Compiled under the target's ordinary flags: nothing here is a
// certificate, and no decision rests on two different roundings of the same quotient.

#include <algorithm>
#include <cmath>
#include <cstddef>

#include <hven/detail/qp/kernel/expand.h>

namespace hven::detail::kernel {

double expansion(double delta, Index length) { return 0.49 * delta / static_cast<double>(length); }

double expanded_tolerance(double delta, Index k, Index length) {
    return 0.5 * delta + static_cast<double>(k) * expansion(delta, length);
}

bool rate_counts(double rate, [[maybe_unused]] double direction_norm, bool entering) {
    return entering || !(std::abs(rate) < kPivotTolerance);
}

double limit_correction(double fraction, double distance, double speed,
                        [[maybe_unused]] double direction_norm) {
    return std::min(fraction, distance / speed);
}

double frozen_entry_threshold(double tolerance, double allowance, double drift, double delta) {
    return std::min(std::max(tolerance, allowance) + drift, (0.99 + 0x1p-8) * delta);
}

RatioTest ratio_test(std::span<const HardSide> sides) {
    RatioTest out;
    std::size_t binding = sides.size();
    for (std::size_t c = 0; c < sides.size(); ++c) {
        const double step = (sides[c].tolerance - sides[c].residual) / sides[c].rate;
        if (step < out.limit) {
            out.limit = step;
            binding = c;
        }
    }
    if (binding == sides.size()) {
        return out;
    }
    double reach = 0.0;
    for (std::size_t c = 0; c < sides.size(); ++c) {
        const double step = -sides[c].residual / sides[c].rate;
        // The binding side always qualifies. With IEEE quotients the comparison says so by itself;
        // it is stated because the ordinary flags may form the two quotients differently.
        if (!(step <= out.limit) && c != binding) {
            continue;
        }
        const bool better = out.blocker < 0 ||
                            sides[c].rate > sides[static_cast<std::size_t>(out.blocker)].rate ||
                            (sides[c].rate == sides[static_cast<std::size_t>(out.blocker)].rate &&
                             sides[c].label < sides[static_cast<std::size_t>(out.blocker)].label);
        if (better) {
            out.blocker = static_cast<Index>(c);
            reach = step;
        }
    }
    const HardSide &r = sides[static_cast<std::size_t>(out.blocker)];
    out.step =
        r.row ? std::min(out.limit, std::max(reach, r.expansion / r.rate)) : std::max(reach, 0.0);
    return out;
}

BreakpointSearch breakpoint_search(std::vector<Breakpoint> &points, double slope) {
    std::sort(points.begin(), points.end(), [](const Breakpoint &a, const Breakpoint &b) {
        return a.step < b.step || (a.step == b.step && a.label < b.label);
    });
    BreakpointSearch out;
    for (std::size_t k = 0; k < points.size(); ++k) {
        slope += points[k].rate;
        out = {points[k].step, static_cast<Index>(k)};
        if (slope >= 0.0) {
            break;
        }
    }
    return out;
}

} // namespace hven::detail::kernel

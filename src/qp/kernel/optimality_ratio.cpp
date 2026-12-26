// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// optimality_ratio.cpp -- the ratio test of the QP kernel's optimality phase
// (detail/qp/kernel/optimality_ratio.h). Compiled under the target's ordinary flags: nothing here
// is a certificate, and no decision rests on two different roundings of the same quotient.

#include <algorithm>
#include <cmath>
#include <cstddef>

#include <hven/detail/core/finite_screen.h>
#include <hven/detail/qp/kernel/optimality_ratio.h>

#include "build_mode.h"

namespace hven::detail::kernel {

namespace {

constexpr double kNoise = kRateNoise * 0x1p-53;
// So a side with a sound pivot is one whose rate counts.
static_assert(kPivotTolerance > kNoise);

void take_largest(std::span<const double> rates, DirectionNorm &norm) {
    for (const double rate : rates) {
        const double size = std::abs(rate);
        norm.finite = norm.finite && is_finite(size);
        norm.value = size > norm.value ? size : norm.value;
    }
}

double tolerance_reached(const HardSide &s) { return (s.tolerance - s.residual) / s.rate; }

} // namespace

DirectionNorm direction_norm(std::span<const double> structurals, std::span<const double> slacks) {
    DirectionNorm norm;
    take_largest(structurals, norm);
    take_largest(slacks, norm);
    return norm;
}

bool rate_beyond_noise(double rate, double norm) { return rate > kNoise * norm; }

OptimalityRatio optimality_ratio(std::span<const HardSide> sides, double norm,
                                 std::span<const std::uint8_t> counts, SideOrder order) {
    OptimalityRatio out;
    for (std::size_t c = 0; c < sides.size(); ++c) {
        if (!(c < counts.size() && counts[c] != 0) && !rate_beyond_noise(sides[c].rate, norm)) {
            continue;
        }
        out.stopped = true;
        const double step = tolerance_reached(sides[c]);
        if (is_finite(step) && (out.binding < 0 || step < out.limit)) {
            out.limit = step;
            out.binding = static_cast<Index>(c);
        }
    }
    return out.binding < 0 ? out
                           : optimality_second_pass(sides, norm, out.limit, out.binding, order);
}

OptimalityRatio optimality_second_pass(std::span<const HardSide> sides, double norm, double limit,
                                       Index binding, SideOrder order) {
    OptimalityRatio out;
    out.stopped = true;
    out.binding = binding;
    out.limit = limit;
    const bool by_rate = order == SideOrder::kLargestRate;
    double least = kPivotTolerance * norm;
    if (!by_rate) {
        const Index largest = optimality_second_pass(sides, norm, limit, binding).blocker;
        least = largest < 0
                    ? least
                    : std::max(least, kWeakRate * sides[static_cast<std::size_t>(largest)].rate);
    }
    for (std::size_t c = 0; c < sides.size(); ++c) {
        const HardSide &s = sides[c];
        if (!(s.rate >= least)) {
            continue;
        }
        const double step = -s.residual / s.rate;
        // The binding side is reached by its index. With IEEE quotients the comparison would say so
        // too; the ordinary flags may round the two quotients differently.
        if (static_cast<Index>(c) != binding &&
            !(is_finite(step) && is_finite(tolerance_reached(s)) && step <= limit)) {
            continue;
        }
        const HardSide *best =
            out.blocker < 0 ? nullptr : &sides[static_cast<std::size_t>(out.blocker)];
        if (best == nullptr || (by_rate && s.rate > best->rate) ||
            ((!by_rate || s.rate == best->rate) && s.label < best->label)) {
            out.blocker = static_cast<Index>(c);
        }
    }
    if (out.blocker >= 0) {
        out.step = optimality_step_to(sides[static_cast<std::size_t>(out.blocker)], limit);
    }
    return out;
}

double optimality_step_to(const HardSide &side, double limit) {
    const double reach = -side.residual / side.rate;
    return side.row ? std::min(limit, std::max(reach, side.expansion / side.rate))
                    : std::max(reach, 0.0);
}

bool step_may_be_zero(const HardSide &side) {
    return side.row ? -side.residual <= side.expansion : side.residual == 0.0;
}

EnteringChoice entering_column(std::span<const EnteringColumn> columns) {
    // The largest entry, ties to the factor and then to the smallest label.
    const auto best = [&](auto &&among) {
        Index out = -1;
        for (std::size_t c = 0; c < columns.size(); ++c) {
            const EnteringColumn &q = columns[c];
            if (!among(q)) {
                continue;
            }
            if (out >= 0) {
                const EnteringColumn &p = columns[static_cast<std::size_t>(out)];
                const double size = std::abs(q.entry);
                const double size_p = std::abs(p.entry);
                if (size < size_p ||
                    (size == size_p && (q.carried != p.carried ? q.carried : q.label > p.label))) {
                    continue;
                }
            }
            out = static_cast<Index>(c);
        }
        return out;
    };
    const auto size_of = [&](Index c) {
        return c < 0 ? 0.0 : std::abs(columns[static_cast<std::size_t>(c)].entry);
    };
    EnteringChoice out;
    const Index factored = best([](const auto &q) { return q.allowed && !q.carried; });
    const Index barred = best([](const auto &q) { return !q.allowed && !q.carried; });
    const Index carried = best([](const auto &q) { return q.allowed && q.carried; });
    for (const Index c : {factored, carried}) {
        if (size_of(c) >= kPivotTolerance) {
            out.index = c;
            out.sound = true;
            out.passed = c == factored && size_of(barred) > size_of(c);
            out.entry = columns[static_cast<std::size_t>(c)].entry;
            return out;
        }
    }
    const Index any = best([](const auto &q) { return q.allowed; });
    const Index any_barred = best([](const auto &q) { return !q.allowed; });
    if (size_of(any) == 0.0 && size_of(any_barred) > 0.0) {
        return out;
    }
    out.index = any;
    out.entry = any < 0 ? 0.0 : columns[static_cast<std::size_t>(any)].entry;
    return out;
}

} // namespace hven::detail::kernel

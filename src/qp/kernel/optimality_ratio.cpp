// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// optimality_ratio.cpp -- the ratio test of the QP kernel's optimality phase
// (detail/qp/kernel/optimality_ratio.h). Compiled under the target's ordinary flags: nothing here
// is a certificate, and no decision rests on two different roundings of the same quotient.

#include <algorithm>
#include <cmath>
#include <cstddef>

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
        norm.finite = norm.finite && std::isfinite(size);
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

OptimalityRatio optimality_ratio(std::span<const HardSide> sides, double norm) {
    OptimalityRatio out;
    for (std::size_t c = 0; c < sides.size(); ++c) {
        if (!rate_beyond_noise(sides[c].rate, norm)) {
            continue;
        }
        const double step = tolerance_reached(sides[c]);
        if (std::isfinite(step) && (out.binding < 0 || step < out.limit)) {
            out.limit = step;
            out.binding = static_cast<Index>(c);
        }
    }
    return out.binding < 0 ? out : optimality_second_pass(sides, norm, out.limit, out.binding);
}

OptimalityRatio optimality_second_pass(std::span<const HardSide> sides, double norm, double limit,
                                       Index binding) {
    OptimalityRatio out;
    out.binding = binding;
    out.limit = limit;
    double reach = 0.0;
    for (std::size_t c = 0; c < sides.size(); ++c) {
        const HardSide &s = sides[c];
        if (!(s.rate >= kPivotTolerance * norm)) {
            continue;
        }
        const double step = -s.residual / s.rate;
        // The binding side is reached by its index. With IEEE quotients the comparison would say so
        // too; the ordinary flags may round the two quotients differently.
        if (static_cast<Index>(c) != binding &&
            !(std::isfinite(step) && std::isfinite(tolerance_reached(s)) && step <= limit)) {
            continue;
        }
        const HardSide *best =
            out.blocker < 0 ? nullptr : &sides[static_cast<std::size_t>(out.blocker)];
        if (best == nullptr || s.rate > best->rate ||
            (s.rate == best->rate && s.label < best->label)) {
            out.blocker = static_cast<Index>(c);
            reach = step;
        }
    }
    if (out.blocker >= 0) {
        const HardSide &r = sides[static_cast<std::size_t>(out.blocker)];
        out.step =
            r.row ? std::min(limit, std::max(reach, r.expansion / r.rate)) : std::max(reach, 0.0);
    }
    return out;
}

} // namespace hven::detail::kernel

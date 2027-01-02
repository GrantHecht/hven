// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstdint>
#include <limits>

#include <hven/detail/core/finite_screen.h>
#include <hven/detail/ipm/globalization/violation_test.h>

namespace hven::detail {

namespace {

// Bounds the rounding error of a sum of `terms` products whose sizes add up to `size`. With
// u = 2^-53 that error is at most n u / (1 - n u) times the sum of the sizes, in any order and with
// or without fused operations (Higham 2002, section 3.1), and below 2 DBL_MIN more for each product
// and addition that underflows or is flushed to zero. Twice u and eight more terms cover the
// denominator, the rounding of the sizes, and the few operations that put the sums together. The
// test adds every error on the side that speaks against a pass.
double rounding_error(Index terms, double size) {
    using Limits = std::numeric_limits<double>;
    return static_cast<double>(terms + 8) * (Limits::epsilon() * size + 2.0 * Limits::min());
}

} // namespace

void ViolationReference::record(const SpMatRM &kkt, ConstVecRef x, bool restart) {
    if (restart || entries.size() != kkt.nonZeros() || lengths.size() != x.size()) {
        entries = Vec::Zero(kkt.nonZeros());
        lengths = Vec::Zero(x.size());
    }
    lengths = lengths.cwiseMax(x.cwiseAbs());
    for (Index k = 0; k < kkt.nonZeros(); ++k)
        if (const double size = std::abs(kkt.valuePtr()[k]); is_finite(size))
            entries[k] = std::max(entries[k], size);
}

double bound_room(double lower, double upper) {
    // By their bits: where small numbers are read as zero, a comparison reads one so too.
    if (std::bit_cast<std::uint64_t>(lower) == std::bit_cast<std::uint64_t>(upper))
        return 0.0;
    // A subnormal operand may read as zero and the result may flush: up to three times the
    // smallest normal too low. Four times it keeps the room at least the true one.
    return std::max(upper - lower, 0.0) + 4.0 * std::numeric_limits<double>::min();
}

Vec violated_row_signs(const Vec &rows, Index equalities) {
    Vec y(rows.size());
    for (Index i = 0; i < rows.size(); ++i)
        y[i] = rows[i] > 0.0 ? 1.0 : (i < equalities && rows[i] < 0.0 ? -1.0 : 0.0);
    return y;
}

bool violation_cannot_be_reduced(const ViolationTestPoint &p, const Vec &y) {
    const Index n = p.x.size(), m = p.rows.size();
    if (p.reference.entries.size() != p.kkt.nonZeros() || p.reference.lengths.size() != n ||
        !all_finite(p.rows) || !all_finite(y) || !all_finite(p.x) ||
        !all_finite(p.reference.lengths))
        return false;
    double theta = 0.0;
    for (Index i = 0; i < m; ++i)
        theta += i < p.equalities ? std::abs(p.rows[i]) : std::max(p.rows[i], 0.0);
    if (!(theta > 0.0))
        return false;
    const double theta_above = theta + rounding_error(m, theta);
    Vec kept(m);
    for (const double tau : {0.0, 1e-8, 1e-6, 1e-4, 1e-2}) {
        double value = 0.0, value_size = 0.0; // y'c
        for (Index i = 0; i < m; ++i) {
            const double v = std::clamp(y[i], i < p.equalities ? -1.0 : 0.0, 1.0);
            kept[i] = std::abs(v) > tau ? v : 0.0;
            value += kept[i] * p.rows[i];
            value_size += std::abs(kept[i] * p.rows[i]);
        }
        double gain = 0.0; // what the steps can take off
        for (Index j = 0; j < n; ++j) {
            double slope = 0.0, slope_size = 0.0, kappa = 0.0;
            Index terms = 0;
            bool flat = true;
            for (Index k = p.kkt.outerIndexPtr()[j]; k < p.kkt.outerIndexPtr()[j + 1]; ++k) {
                const Index i = p.kkt.innerIndexPtr()[k] - p.first_row;
                if (i < 0)
                    continue;
                const double entry = p.kkt.valuePtr()[k], weight = std::abs(kept[i]);
                if (!is_finite(entry))
                    return false;
                if (weight == 0.0)
                    continue;
                slope += kept[i] * entry;
                slope_size += weight * std::abs(entry);
                kappa += weight * std::max(std::abs(entry), p.reference.entries[k]);
                ++terms;
                // By its bits: where small numbers are read as zero, a comparison reads one so too.
                flat = flat && std::bit_cast<std::uint64_t>(entry) << 1 == 0;
            }
            if (flat)
                continue;
            // The slope's error counts as a slope, in both directions where it decides the sign.
            const double error = rounding_error(terms, slope_size);
            const double room = std::max(
                {0.0, slope >= -error ? p.below[j] : 0.0, slope <= error ? p.above[j] : 0.0});
            const double kappa_below = kappa - rounding_error(terms, kappa);
            const double own_unit = kappa_below > 0.0 ? theta_above / kappa_below
                                                      : std::numeric_limits<double>::infinity();
            const double length = std::max({1.0, std::abs(p.x[j]), p.reference.lengths[j]});
            gain += (std::abs(slope) + error) * std::min(std::max(length, own_unit), room);
        }
        // Not finite where a sum over the rows or the gain overflowed. Where kappa_j overflows,
        // own_unit is infinite and the variable counts with its whole room, which asks more.
        const double gap = theta - value + gain + rounding_error(m + n, theta + value_size + gain);
        if (is_finite(gap) && gap <= kViolationTestShare * theta)
            return true;
    }
    return false;
}

} // namespace hven::detail

// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// block_bounds.cpp -- detail/qp/kernel/block_bounds.h. A strict floating-point translation unit:
// each operation is one IEEE operation, in the written order.

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <limits>
#include <stdexcept>

#include <hven/detail/qp/kernel/block_bounds.h>
#include <hven/detail/qp/kernel/fp_outward.h>

#if defined(__clang__)
#pragma float_control(precise, on)
#pragma clang fp contract(off)
#pragma clang fp reassociate(off)
#endif

// Not inlined, so that no arithmetic can move across the guard's writes of the control register.
#if defined(__GNUC__) || defined(__clang__)
#define HVEN_CERT_NOINLINE __attribute__((noinline))
#elif defined(_MSC_VER)
#define HVEN_CERT_NOINLINE __declspec(noinline)
#else
#define HVEN_CERT_NOINLINE
#endif

namespace hven::detail::cert {

namespace {

constexpr double kInfinity = std::numeric_limits<double>::infinity();

// The tests are written so that a NaN fails them, one number at a time: a maximum formed by
// comparisons can lose a NaN.
HVEN_CERT_NOINLINE bool bound_body(std::span<const double> d, std::span<const double> c,
                                   std::span<const double> least, std::span<const double> most,
                                   std::span<const double> gamma, std::span<double> lower,
                                   std::span<double> upper) {
    const std::size_t s = gamma.size();
    // Until the end, `lower` has the vector z and `upper` the bound of |x - z| without E |x|.
    double size = 0.0; // of |z| + |x - z| without E |x|
    double sum = 0.0;  // the largest row sum of E
    for (std::size_t a = 0; a < s; ++a) {
        double z = 0.0;
        for (std::size_t i = 0; i < s; ++i) {
            z += c[a * s + i] * (0.5 * least[i] + 0.5 * most[i]);
        }
        double below = -z; // C m - z
        double above = -z;
        double spread = 0.0;
        for (std::size_t i = 0; i < s; ++i) {
            const double middle = 0.5 * least[i] + 0.5 * most[i];
            below = add_dn(below, mul_dn(c[a * s + i], middle));
            above = add_up(above, mul_up(c[a * s + i], middle));
            const double half = std::max(sub_up(most[i], middle), sub_up(middle, least[i]));
            spread = add_up(spread, mul_up(std::fabs(c[a * s + i]), std::max(half, 0.0)));
        }
        const double error = add_up(std::max(std::fabs(below), std::fabs(above)), spread);
        const double largest = add_up(std::fabs(z), error);
        if (!(largest < kInfinity) || !(spread < kInfinity)) {
            return false;
        }
        size = std::max(size, largest);
        lower[a] = z;
        upper[a] = error;
    }
    const auto row_sum = [&](std::size_t a) {
        double total = 0.0;
        for (std::size_t b = 0; b < s; ++b) {
            double below = a == b ? 1.0 : 0.0; // I - C D
            double above = below;
            double rounding = 0.0;
            for (std::size_t i = 0; i < s; ++i) {
                const double x = c[a * s + i];
                const double y = d[i * s + b];
                below = sub_dn(below, mul_up(x, y));
                above = sub_up(above, mul_dn(x, y));
                rounding = add_up(rounding, mul_up(mul_up(std::fabs(x), gamma[i]), std::fabs(y)));
            }
            total = add_up(total, add_up(std::max(std::fabs(below), std::fabs(above)), rounding));
        }
        return total;
    };
    for (std::size_t a = 0; a < s; ++a) {
        const double total = row_sum(a);
        if (!(total < 1.0)) {
            return false;
        }
        sum = std::max(sum, total);
    }
    const double x_max = div_up(size, sub_dn(1.0, sum));
    if (!(x_max < kInfinity)) {
        return false;
    }
    for (std::size_t a = 0; a < s; ++a) {
        const double z = lower[a];
        const double error = add_up(upper[a], mul_up(row_sum(a), x_max));
        lower[a] = sub_dn(z, error);
        upper[a] = add_up(z, error);
    }
    return true;
}

} // namespace

bool bound_block(std::span<const double> matrix, std::span<const double> inverse,
                 std::span<const double> least, std::span<const double> most,
                 std::span<const double> gamma, std::span<double> lower, std::span<double> upper) {
    const std::size_t s = gamma.size();
    if (matrix.size() != s * s || inverse.size() != s * s || least.size() != s ||
        most.size() != s || lower.size() != s || upper.size() != s) {
        throw std::invalid_argument("block bounds: the sizes of the arguments differ");
    }
    const FpEnvGuard guard;
    return bound_body(matrix, inverse, least, most, gamma, lower, upper);
}

} // namespace hven::detail::cert

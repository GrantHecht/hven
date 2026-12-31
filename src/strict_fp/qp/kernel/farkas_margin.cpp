// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// farkas_margin.cpp -- detail/qp/kernel/farkas_margin.h. A strict floating-point translation unit:
// each operation is one IEEE operation, in the written order.

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <limits>
#include <stdexcept>

#include <fmt/format.h>

#include <hven/detail/qp/kernel/farkas_margin.h>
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

void check_size(std::size_t size, std::size_t expected, const char *what) {
    if (size != expected) {
        throw std::invalid_argument(
            fmt::format("farkas margin: {} has {} entries, expected {}", what, size, expected));
    }
}

// All terms are nonnegative, so nothing cancels, and a rounded-up operation of an infinite term
// stays infinite.
HVEN_CERT_NOINLINE FarkasMargin margin_body(const ScaledRows &rows, std::span<const double> weight,
                                            std::span<const double> side,
                                            std::span<const double> lower,
                                            std::span<const double> upper, double infinite_bound,
                                            double ftol, double factor) {
    FarkasMargin out;
    double sum = 0.0;
    for (std::size_t i = 0; i < weight.size(); ++i) {
        const double y = std::fabs(weight[i]);
        if (y == 0.0) {
            continue;
        }
        const double b = std::fabs(side[i]);
        sum = add_up(sum, mul_up(y, mul_up(ftol, std::max(1.0, b))));

        out.least = add_up(out.least, mul_up(y, ftol));

        const auto first = static_cast<std::size_t>(rows.start[i]);
        const auto last = static_cast<std::size_t>(rows.start[i + 1]);
        double reach = b; // |b_i| + sum |a_ij| X_j
        double norm1 = 0.0;
        for (std::size_t t = first; t < last; ++t) {
            const double a = std::fabs(std::scalbn(rows.value[t], -rows.exponent[i])); // exact
            if (a == 0.0) {
                continue;
            }
            const auto j = static_cast<std::size_t>(rows.column[t]);
            const double largest = std::max(std::fabs(lower[j]), std::fabs(upper[j]));
            const bool open = largest >= infinite_bound;
            out.open = out.open || open;
            reach = add_up(reach, open ? kInfinity : mul_up(a, largest));
            norm1 = add_up(norm1, a);
        }
        const auto terms = static_cast<double>(last - first);
        const double k = (terms + 1.0) * kUnitRoundoff; // exact, like 1 - k
        const double rounding = mul_up(div_up(k, 1.0 - k), reach);
        const double underflow = mul_up(add_up(terms, norm1), kEtaSubnormal);
        out.limit = add_up(out.limit, mul_up(y, add_up(ftol, add_up(rounding, underflow))));
    }
    out.tolerance = mul_up(factor, sum);
    return out;
}

} // namespace

FarkasMargin farkas_margin(const ScaledRows &rows, std::span<const double> weight,
                           std::span<const double> side, std::span<const double> lower,
                           std::span<const double> upper, double infinite_bound,
                           double feasibility_tolerance, double factor) {
    const std::size_t m = rows.exponent.size();
    check_size(rows.start.size(), m + 1, "start");
    check_size(rows.column.size(), static_cast<std::size_t>(rows.start[m]), "column");
    check_size(rows.value.size(), rows.column.size(), "value");
    check_size(weight.size(), m, "the weights");
    check_size(side.size(), m, "the weighted sides");
    check_size(upper.size(), lower.size(), "the upper bounds");
    const FpEnvGuard guard;
    return margin_body(rows, weight, side, lower, upper, infinite_bound, feasibility_tolerance,
                       factor);
}

} // namespace hven::detail::cert

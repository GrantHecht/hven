// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// dual_limits.cpp -- detail/qp/kernel/dual_limits.h. A strict floating-point translation unit: each
// operation is one IEEE operation, in the written order.

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <limits>
#include <stdexcept>

#include <fmt/format.h>

#include <hven/detail/qp/kernel/dual_limits.h>
#include <hven/detail/qp/kernel/fp_outward.h>

#if defined(__clang__)
#pragma float_control(precise, on)
#pragma clang fp contract(off)
#pragma clang fp reassociate(off)
#endif

// The arithmetic stands in functions of its own that are not inlined, so that none of it can move
// across the guard's writes of the control register.
#if defined(__GNUC__) || defined(__clang__)
#define HVEN_CERT_NOINLINE __attribute__((noinline))
#elif defined(_MSC_VER)
#define HVEN_CERT_NOINLINE __declspec(noinline)
#else
#define HVEN_CERT_NOINLINE
#endif

namespace hven::detail::cert {

namespace {

constexpr double kInf = std::numeric_limits<double>::infinity();
constexpr double kNaN = std::numeric_limits<double>::quiet_NaN();
constexpr double kNoLimit = -1.0; // below every size

// `size` is that of the gradient entry.
HVEN_CERT_NOINLINE ColumnLimit limit_body(double size, double rounding, double tolerance) {
    // Before the maximum, which is 1 for a NaN; and an infinite F_j would let everything pass.
    // It is infinite also if g_j or a y_i of the column is not finite.
    if (!std::isfinite(rounding)) {
        return {kNaN, kInf, false};
    }
    const double unit = mul_dn(tolerance, std::max(1.0, size));
    if (!std::isfinite(unit)) {
        return {kNaN, kInf, false};
    }
    return {unit, rounding, true};
}

HVEN_CERT_NOINLINE double least_size_body(double gradient, double error) {
    return sub_dn(std::fabs(gradient), error);
}

double times_unit(const ColumnLimit &l, double factor) {
    return factor == 1.0 ? l.unit : mul_dn(factor, l.unit);
}

HVEN_CERT_NOINLINE double sum_body(const ColumnLimit &l, double factor, double more) {
    if (!l.formed || !std::isfinite(more)) {
        return kNoLimit;
    }
    // Finite, also where the exact sum is not: rounded down it is at most the largest double.
    return add_dn(times_unit(l, factor), more);
}
HVEN_CERT_NOINLINE double unit_body(const ColumnLimit &l, double factor) {
    return l.formed ? times_unit(l, factor) : kNoLimit;
}

HVEN_CERT_NOINLINE double weak_body(double gradient, double error, double tolerance) {
    const double size = add_up(std::fabs(gradient), error);
    if (!std::isfinite(size)) { // before the maximum, which is 1 for a NaN
        return kInf;
    }
    return mul_up(kCertificateStationarityFactor, mul_up(tolerance, std::max(1.0, size)));
}

HVEN_CERT_NOINLINE double cap_body(double tolerance, double objective_unit, double column_unit) {
    for (const double v : {tolerance, objective_unit, column_unit}) {
        if (!(v > 0.0 && std::isfinite(v))) {
            return kNaN;
        }
    }
    const double unit = std::min(1.0, mul_dn(objective_unit, column_unit));
    const double cap = div_dn(mul_dn(tolerance, unit), kCertificateStationarityFactor);
    return std::max(cap, std::numeric_limits<double>::min());
}

// F_j. It is +inf without a guard for this environment.
double rounding_of(const SparseColumns &a, Index column, double gradient, double gradient_error,
                   std::span<const double> y) {
    if (column < 0 || column >= a.cols()) {
        throw std::invalid_argument(fmt::format("dual limits: column {} of {}", column, a.cols()));
    }
    return multiplier_rounding_bound(a, column, gradient, gradient_error, y);
}

} // namespace

ColumnLimit column_limit(const SparseColumns &a, Index column, double gradient,
                         double gradient_error, std::span<const double> y, double tolerance) {
    const double rounding = rounding_of(a, column, gradient, gradient_error, y);
    const FpEnvGuard guard;
    return limit_body(std::fabs(gradient), rounding, tolerance);
}

ColumnLimit column_limit_at_end(const SparseColumns &a, Index column, double gradient,
                                double gradient_error, std::span<const double> y,
                                double tolerance) {
    const double rounding = rounding_of(a, column, gradient, gradient_error, y);
    const FpEnvGuard guard;
    return limit_body(least_size_body(gradient, gradient_error), rounding, tolerance);
}

ColumnLimit capped(const ColumnLimit &l, double cap) {
    if (!l.formed || !(cap > 0.0)) {
        return {kNaN, kInf, false};
    }
    return {std::min(l.unit, cap), l.rounding, true};
}

double work_limit(const ColumnLimit &l) {
    const FpEnvGuard guard;
    return unit_body(l, kDualWork);
}
double newton_limit(const ColumnLimit &l) {
    const FpEnvGuard guard;
    return sum_body(l, kDualWork, l.rounding);
}
double kept_limit(const ColumnLimit &l) {
    const FpEnvGuard guard;
    return sum_body(l, kCertificateStationarityFactor, l.rounding);
}
double end_limit(const ColumnLimit &l) {
    const FpEnvGuard guard;
    return unit_body(l, kCertificateStationarityFactor);
}
double weak_limit(double gradient, double gradient_error, double tolerance) {
    const FpEnvGuard guard;
    return weak_body(gradient, gradient_error, tolerance);
}
double price_cap(double tolerance, double objective_unit, double column_unit) {
    const FpEnvGuard guard;
    return cap_body(tolerance, objective_unit, column_unit);
}

} // namespace hven::detail::cert

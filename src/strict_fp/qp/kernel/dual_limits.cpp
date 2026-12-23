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

std::size_t at(Index i) { return static_cast<std::size_t>(i); }

HVEN_CERT_NOINLINE ColumnLimit limit_body(const SparseColumns &a, Index column, double gradient,
                                          double rounding, std::span<const double> y,
                                          double tolerance, bool own_terms) {
    double size = std::fabs(gradient);
    if (own_terms) {
        for (Index t = a.start[at(column)]; t < a.start[at(column) + 1]; ++t) {
            const double term = mul_dn(std::fabs(a.value[at(t)]), std::fabs(y[at(a.row[at(t)])]));
            size = add_dn(size, std::max(0.0, term));
        }
    }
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

HVEN_CERT_NOINLINE double passing_body(const ColumnLimit &l) {
    if (!l.formed) {
        return kNoLimit;
    }
    return sub_dn(times_unit(l, kCertificateStationarityFactor), mul_up(3.0, l.rounding));
}

HVEN_CERT_NOINLINE ExactAllowance allowance_body(const SymCsrView &h, std::span<const double> x,
                                                 std::span<const double> lower,
                                                 std::span<const double> upper,
                                                 const SparseColumns &a, std::span<const double> y,
                                                 Index column) {
    double size = 0.0;
    Index terms = 0;
    const auto add = [&](double factor, double value) {
        size = add_up(size, mul_up(std::fabs(factor), std::fabs(value)));
        ++terms;
    };
    for (Index t = h.outer[column]; t < h.outer[column + 1]; ++t) {
        const std::size_t k = at(h.inner[t]);
        if (x[k] != lower[k] && x[k] != upper[k]) {
            add(h.values[t], x[k]);
        }
    }
    for (Index t = a.start[at(column)]; t < a.start[at(column) + 1]; ++t) {
        add(a.value[at(t)], y[at(a.row[at(t)])]);
    }
    if (terms == 0) {
        return {0.0, 0.0};
    }
    const auto part = [&](double share) {
        const double v = add_up(mul_up(share, size), eta_times(terms));
        return std::isfinite(v) ? v : kInf;
    };
    return {part(gamma_up(terms + 2)), part(kUnitRoundoff)};
}

} // namespace

ColumnLimit column_limit(const SparseColumns &a, Index column, double gradient,
                         double gradient_error, std::span<const double> y, double tolerance,
                         DualRule rule) {
    if (column < 0 || column >= a.cols()) {
        throw std::invalid_argument(fmt::format("dual limits: column {} of {}", column, a.cols()));
    }
    // It checks the sizes, and is +inf without a guard for this environment.
    const double rounding = multiplier_rounding_bound(a, column, gradient, gradient_error, y);
    const FpEnvGuard guard;
    return limit_body(a, column, gradient, rounding, y, tolerance, rule == DualRule::kOwnTerms);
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
double passing_limit(const ColumnLimit &l) {
    const FpEnvGuard guard;
    return passing_body(l);
}
double end_limit(const ColumnLimit &l, double allowance) {
    const FpEnvGuard guard;
    return sum_body(l, kCertificateStationarityFactor, allowance);
}

ExactAllowance exact_allowance(SymCsrView hessian, std::span<const double> x,
                               std::span<const double> lower, std::span<const double> upper,
                               const SparseColumns &a, std::span<const double> y, Index column) {
    const std::size_t n = x.size();
    if (lower.size() != n || upper.size() != n || at(a.cols()) != n || at(hessian.n) != n ||
        y.size() != at(a.rows) || column < 0 || at(column) >= n) {
        throw std::invalid_argument(
            fmt::format("dual limits: column {} with sizes {}, {}, {}, {}, {}, {} of {}", column, n,
                        lower.size(), upper.size(), a.cols(), hessian.n, y.size(), a.rows));
    }
    const FpEnvGuard guard;
    return allowance_body(hessian, x, lower, upper, a, y, column);
}

} // namespace hven::detail::cert

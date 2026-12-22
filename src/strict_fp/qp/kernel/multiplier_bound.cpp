// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// multiplier_bound.cpp -- detail/qp/kernel/multiplier_bound.h. A strict floating-point translation
// unit: each operation is one IEEE operation, in the written order.

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <limits>
#include <stdexcept>

#include <fmt/format.h>

#include <hven/detail/qp/kernel/multiplier_bound.h>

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

std::size_t at(Index i) { return static_cast<std::size_t>(i); }

void check_size(std::size_t size, std::size_t expected, const char *what) {
    if (size != expected) {
        throw std::invalid_argument(
            fmt::format("multiplier bound: {} has {} entries, expected {}", what, size, expected));
    }
}

void check_view(const SparseColumns &a, std::span<const double> pi) {
    if (a.start.empty() || a.start.front() != 0 || a.start.back() < 0 ||
        at(a.start.back()) > a.row.size() || at(a.start.back()) > a.value.size()) {
        throw std::invalid_argument("multiplier bound: inconsistent matrix view");
    }
    check_size(pi.size(), at(a.rows), "pi");
}

// NaN fails.
bool is_bound(double v) { return v >= 0.0 && std::isfinite(v); }

double defined_or_inf(double e) { return std::isfinite(e) ? e : kInf; }

// g - a_l'pi. The slack's entry -1 at row i leaves g + pi_i.
double multiplier(const SparseColumns &a, Index label, double g, std::span<const double> pi) {
    const Index n = a.cols();
    if (label >= n) {
        return g + pi[at(label - n)];
    }
    double d = g;
    for (Index t = a.start[at(label)]; t < a.start[at(label) + 1]; ++t) {
        const double p = a.value[at(t)] * pi[at(a.row[at(t)])];
        d = d - p;
    }
    return d;
}

HVEN_CERT_NOINLINE void multipliers_body(const SparseColumns &a, std::span<const double> gradient,
                                         std::span<const double> pi, std::span<double> value) {
    for (std::size_t l = 0; l < value.size(); ++l) {
        value[l] = multiplier(a, static_cast<Index>(l), gradient[l], pi);
    }
}

HVEN_CERT_NOINLINE double residual_body(const SparseColumns &a, std::span<const Index> basic,
                                        std::span<const double> gradient,
                                        std::span<const double> gradient_error,
                                        std::span<const double> pi) {
    const Index n = a.cols();
    double r2 = 0.0; // sums of squares, rounded to nearest: nrm2_hi_from_sumsq bounds their error
    double e2 = 0.0;
    double g2 = 0.0;
    for (const Index label : basic) {
        const double g = gradient[at(label)];
        const double r = multiplier(a, label, g, pi);
        double size = std::fabs(g); // >= |g| + |b_k|'|pi|
        Index entries = 1;
        if (label >= n) {
            size = add_up(size, std::fabs(pi[at(label - n)]));
        } else {
            entries = a.start[at(label) + 1] - a.start[at(label)];
            double sum = 0.0;
            for (Index t = a.start[at(label)]; t < a.start[at(label) + 1]; ++t) {
                sum =
                    add_up(sum, mul_up(std::fabs(a.value[at(t)]), std::fabs(pi[at(a.row[at(t)])])));
            }
            size = add_up(size, sum);
        }
        const double e = add_up(mul_up(gamma_up(entries + 1), size), eta_times(entries));
        r2 += r * r;
        e2 += e * e;
        if (!gradient_error.empty()) {
            const double ge = gradient_error[at(label)];
            if (!is_bound(ge)) {
                return kInf;
            }
            g2 += ge * ge;
        }
    }
    const auto m = static_cast<Index>(basic.size());
    double rho = add_up(nrm2_hi_from_sumsq(r2, m), nrm2_hi_from_sumsq(e2, m));
    if (!gradient_error.empty()) {
        rho = add_up(rho, nrm2_hi_from_sumsq(g2, m));
    }
    return defined_or_inf(rho);
}

HVEN_CERT_NOINLINE double norm_body(std::span<const double> v) {
    return defined_or_inf(nrm2_hi(v.data(), static_cast<Index>(v.size()), 1));
}

// v 2^k rounded up. The power is never a number of its own: it can be infinite.
double ldexp_up(double v, int k) { return succ(std::ldexp(v, k)); }

double column_norm(std::span<const double> entries) {
    double largest = 0.0;
    for (const double v : entries) {
        if (!std::isfinite(v)) {
            return kInf;
        }
        largest = std::max(largest, std::fabs(v));
    }
    if (largest == 0.0) {
        return 0.0; // seen by the entries: a sum that is rounded up does not stay 0
    }
    const int exponent = std::ilogb(largest);
    double sum = 0.0;
    for (const double v : entries) {
        if (v != 0.0) {
            const double w = ldexp_up(std::fabs(v), -exponent);
            sum = add_up(sum, mul_up(w, w));
        }
    }
    return ldexp_up(sqrt_up(sum), exponent);
}

HVEN_CERT_NOINLINE void norms_body(const SparseColumns &a, std::span<double> norm) {
    for (Index j = 0; j < a.cols(); ++j) {
        const Index first = a.start[at(j)];
        norm[at(j)] = column_norm(a.value.subspan(at(first), at(a.start[at(j) + 1] - first)));
    }
}

HVEN_CERT_NOINLINE MultiplierErrorPass pass_body(double rho_hi, double pi_hi, double sigma,
                                                 EvidenceClass cls, Index r_max) {
    if (!is_bound(rho_hi) || !is_bound(pi_hi) || !std::isfinite(sigma) || !(sigma > 0.0)) {
        return {};
    }
    MultiplierErrorPass p;
    p.rho_over_sigma = div_up(rho_hi, sigma);
    p.gamma = gamma_up(r_max + 1);
    p.c = add_up(p.rho_over_sigma, mul_up(p.gamma, pi_hi));
    p.r_max = r_max;
    p.cls = cls;
    p.valid = std::isfinite(p.c);
    return p.valid ? p : MultiplierErrorPass{};
}

HVEN_CERT_NOINLINE double bound_body(const MultiplierErrorPass &pass, double nu, double gradient,
                                     double gradient_error) {
    if (!is_bound(nu) || !is_bound(gradient_error)) {
        return kInf;
    }
    const double rounding = add_up(mul_up(pass.gamma, std::fabs(gradient)), eta_times(pass.r_max));
    return defined_or_inf(add_up(add_up(mul_up(nu, pass.c), rounding), gradient_error));
}

HVEN_CERT_NOINLINE bool beyond_body(double amount, double e) {
    return std::isfinite(amount) && std::isfinite(e) && amount > e;
}

} // namespace

void multipliers(const SparseColumns &a, std::span<const double> gradient,
                 std::span<const double> pi, std::span<double> value) {
    check_view(a, pi);
    check_size(gradient.size(), at(a.cols() + a.rows), "the gradient");
    check_size(value.size(), gradient.size(), "the result");
    const FpEnvGuard guard;
    multipliers_body(a, gradient, pi, value);
}

double basis_residual_bound(const SparseColumns &a, std::span<const Index> basic,
                            std::span<const double> gradient,
                            std::span<const double> gradient_error, std::span<const double> pi) {
    check_view(a, pi);
    check_size(basic.size(), at(a.rows), "the basis");
    check_size(gradient.size(), at(a.cols() + a.rows), "the gradient");
    if (!gradient_error.empty()) {
        check_size(gradient_error.size(), gradient.size(), "the error of the gradient");
    }
    for (const Index label : basic) {
        if (label < 0 || label >= a.cols() + a.rows) {
            throw std::invalid_argument(
                fmt::format("multiplier bound: label {} of {}", label, a.cols() + a.rows));
        }
    }
    if (basic.empty()) {
        return 0.0;
    }
    if (!FpEnvGuard::supported()) {
        return kInf;
    }
    const FpEnvGuard guard;
    return residual_body(a, basic, gradient, gradient_error, pi);
}

double norm_bound(std::span<const double> v) {
    if (v.empty()) {
        return 0.0;
    }
    if (!FpEnvGuard::supported()) {
        return kInf;
    }
    const FpEnvGuard guard;
    return norm_body(v);
}

void column_norm_bounds(const SparseColumns &a, std::span<double> norm) {
    if (a.start.empty() || a.start.front() != 0 ||
        !std::is_sorted(a.start.begin(), a.start.end()) || at(a.start.back()) > a.value.size() ||
        norm.size() != at(a.cols())) {
        throw std::invalid_argument(fmt::format(
            "multiplier bound: {} norms for an inconsistent view or another number of columns ({})",
            norm.size(), a.start.empty() ? 0 : a.cols()));
    }
    const FpEnvGuard guard;
    norms_body(a, norm);
}

MultiplierErrorPass multiplier_error_pass(double rho_hi, double pi_hi, double sigma,
                                          EvidenceClass cls, Index r_max) {
    if (!FpEnvGuard::supported() || r_max < 0 || r_max > kMaxCertTerms - 1) {
        return {};
    }
    const FpEnvGuard guard;
    return pass_body(rho_hi, pi_hi, sigma, cls, r_max);
}

MultiplierErrorPass multiplier_error_pass_without_rows() {
    if (!FpEnvGuard::supported()) {
        return {};
    }
    // No column has an entry: the computed multiplier is the stored gradient.
    return {0.0, 0.0, 0.0, 0, true, EvidenceClass::kCertified};
}

double multiplier_error_bound(const MultiplierErrorPass &pass, Index entries, double nu,
                              double gradient, double gradient_error) {
    if (!pass.valid || entries < 0 || entries > pass.r_max) {
        return kInf;
    }
    const FpEnvGuard guard;
    return bound_body(pass, nu, gradient, gradient_error);
}

double multiplier_error_bound_slack(const MultiplierErrorPass &pass) {
    return pass.valid ? pass.rho_over_sigma : kInf;
}

bool multiplier_bound_defined(double e) { return std::isfinite(e); }

bool wrong_signed_beyond(double amount, double e) {
    if (!FpEnvGuard::supported()) {
        return false;
    }
    const FpEnvGuard guard;
    return beyond_body(amount, e);
}

} // namespace hven::detail::cert

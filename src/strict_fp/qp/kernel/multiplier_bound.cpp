// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// multiplier_bound.cpp -- detail/qp/kernel/multiplier_bound.h. A strict floating-point translation
// unit: each operation is one IEEE operation, in the written order.

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <limits>
#include <stdexcept>
#include <vector>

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

// Gamma(n_l + 1) (|g| + |a_l|'|pi|) + n_l eta: the rounding of multiplier().
double multiplier_rounding(const SparseColumns &a, Index label, double g,
                           std::span<const double> pi) {
    const Index n = a.cols();
    double size = std::fabs(g); // >= |g| + |a_l|'|pi|
    Index entries = 1;
    if (label >= n) {
        size = add_up(size, std::fabs(pi[at(label - n)]));
    } else {
        entries = a.start[at(label) + 1] - a.start[at(label)];
        double sum = 0.0;
        for (Index t = a.start[at(label)]; t < a.start[at(label) + 1]; ++t) {
            sum = add_up(sum, mul_up(std::fabs(a.value[at(t)]), std::fabs(pi[at(a.row[at(t)])])));
        }
        size = add_up(size, sum);
    }
    return add_up(mul_up(gamma_up(entries + 1), size), eta_times(entries));
}

// v 2^k rounded up. The power is never a number of its own: it can be infinite.
double ldexp_up(double v, int k) { return succ(std::ldexp(v, k)); }

// An upper bound of the 2-norm of numbers that come one by one, given as magnitudes. Every
// operation is rounded up, and the exponent of the largest one so far is kept beside the sum, so
// that neither a square nor the sum leaves the range before the norm does.
class RunningNorm {
  public:
    void add(double v) {
        if (!(v >= 0.0) || !std::isfinite(v)) {
            sum_ = kInf;
            return;
        }
        if (v == 0.0) { // seen here: a sum that is rounded up does not stay 0
            return;
        }
        const int e = std::ilogb(v);
        if (sum_ == 0.0) {
            exponent_ = e;
        } else if (e > exponent_) {
            sum_ = ldexp_up(sum_, 2 * (exponent_ - e));
            exponent_ = e;
        }
        const double w = ldexp_up(v, -exponent_);
        sum_ = add_up(sum_, mul_up(w, w));
    }
    [[nodiscard]] double value() const {
        return sum_ == 0.0 ? 0.0 : ldexp_up(sqrt_up(sum_), exponent_);
    }

  private:
    double sum_ = 0.0; // of the squares, times 2^(-2 exponent_)
    int exponent_ = 0;
};

HVEN_CERT_NOINLINE double residual_body(const SparseColumns &a, std::span<const Index> basic,
                                        std::span<const double> gradient,
                                        std::span<const double> gradient_error,
                                        std::span<const double> pi) {
    RunningNorm residual;
    RunningNorm rounding;
    RunningNorm stored; // the errors of the gradient
    for (const Index label : basic) {
        const double g = gradient[at(label)];
        residual.add(std::fabs(multiplier(a, label, g, pi)));
        rounding.add(multiplier_rounding(a, label, g, pi));
        if (!gradient_error.empty()) {
            stored.add(gradient_error[at(label)]);
        }
    }
    double rho = add_up(residual.value(), rounding.value());
    if (!gradient_error.empty()) {
        rho = add_up(rho, stored.value());
    }
    return defined_or_inf(rho);
}

HVEN_CERT_NOINLINE void residuals_body(const SparseColumns &a, std::span<const Index> basic,
                                       std::span<const double> gradient,
                                       std::span<const double> gradient_error,
                                       std::span<const double> pi, std::span<double> rho) {
    for (std::size_t k = 0; k < basic.size(); ++k) {
        const Index label = basic[k];
        const double g = gradient[at(label)];
        const double r = std::fabs(multiplier(a, label, g, pi));
        rho[k] = add_up(r, multiplier_rounding(a, label, g, pi));
        if (!gradient_error.empty()) {
            const double ge = gradient_error[at(label)];
            rho[k] = is_bound(ge) ? add_up(rho[k], ge) : kInf;
        }
    }
}

HVEN_CERT_NOINLINE double weighted_body(std::span<const double> rho, std::span<const double> w) {
    double sum = 0.0;
    for (std::size_t k = 0; k < rho.size(); ++k) {
        sum = add_up(sum, mul_up(rho[k], std::fabs(w[k])));
    }
    return defined_or_inf(sum);
}

// By row: the residual, the magnitudes it was formed from, and the number of products.
struct RowSum {
    double residual = 0.0;
    double size = 0.0;
    Index products = 0;
};

HVEN_CERT_NOINLINE double column_residual_body(const SparseColumns &a, std::span<const Index> basic,
                                               Index label, std::span<const double> w,
                                               std::span<RowSum> rows) {
    const Index n = a.cols();
    const auto entries = [&](Index l, auto &&f) {
        if (l >= n) {
            f(rows[at(l - n)], -1.0);
            return;
        }
        for (Index t = a.start[at(l)]; t < a.start[at(l) + 1]; ++t) {
            f(rows[at(a.row[at(t)])], a.value[at(t)]);
        }
    };
    entries(label, [](RowSum &row, double v) {
        row.residual = v;
        row.size = std::fabs(v);
    });
    for (std::size_t k = 0; k < basic.size(); ++k) {
        const double by = w[k];
        entries(basic[k], [by](RowSum &row, double v) {
            const double p = v * by;
            row.residual = row.residual - p;
            row.size = add_up(row.size, mul_up(std::fabs(v), std::fabs(by)));
            ++row.products;
        });
    }
    RunningNorm residual;
    RunningNorm rounding;
    for (const RowSum &row : rows) {
        residual.add(std::fabs(row.residual));
        rounding.add(add_up(mul_up(gamma_up(row.products + 1), row.size), eta_times(row.products)));
    }
    return defined_or_inf(add_up(residual.value(), rounding.value()));
}

HVEN_CERT_NOINLINE double rounding_body(const SparseColumns &a, Index label, double gradient,
                                        double gradient_error, std::span<const double> pi) {
    if (!is_bound(gradient_error)) {
        return kInf;
    }
    if (label >= a.cols() && gradient == 0.0) {
        return std::isfinite(pi[at(label - a.cols())]) ? gradient_error : kInf;
    }
    return defined_or_inf(add_up(multiplier_rounding(a, label, gradient, pi), gradient_error));
}

HVEN_CERT_NOINLINE double solved_body(const MultiplierErrorPass &pass, double rho_w, double r_w,
                                      double rounding) {
    if (!is_bound(rho_w) || !is_bound(r_w) || !is_bound(rounding)) {
        return kInf;
    }
    return defined_or_inf(add_up(add_up(rho_w, mul_up(pass.rho_over_sigma, r_w)), rounding));
}

HVEN_CERT_NOINLINE double norm_body(std::span<const double> v) {
    RunningNorm norm;
    for (const double t : v) {
        norm.add(std::fabs(t));
    }
    return defined_or_inf(norm.value());
}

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

void check_label(const SparseColumns &a, Index label) {
    if (label < 0 || label >= a.cols() + a.rows) {
        throw std::invalid_argument(
            fmt::format("multiplier bound: label {} of {}", label, a.cols() + a.rows));
    }
}

void check_basis(const SparseColumns &a, std::span<const Index> basic,
                 std::span<const double> gradient, std::span<const double> gradient_error,
                 std::span<const double> pi) {
    check_view(a, pi);
    check_size(basic.size(), at(a.rows), "the basis");
    check_size(gradient.size(), at(a.cols() + a.rows), "the gradient");
    if (!gradient_error.empty()) {
        check_size(gradient_error.size(), gradient.size(), "the error of the gradient");
    }
    for (const Index label : basic) {
        check_label(a, label);
    }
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
    check_basis(a, basic, gradient, gradient_error, pi);
    if (basic.empty()) {
        return 0.0;
    }
    if (!FpEnvGuard::supported()) {
        return kInf;
    }
    const FpEnvGuard guard;
    return residual_body(a, basic, gradient, gradient_error, pi);
}

void basis_residual_bounds(const SparseColumns &a, std::span<const Index> basic,
                           std::span<const double> gradient, std::span<const double> gradient_error,
                           std::span<const double> pi, std::span<double> rho) {
    check_basis(a, basic, gradient, gradient_error, pi);
    check_size(rho.size(), basic.size(), "the residual");
    if (!FpEnvGuard::supported()) {
        std::fill(rho.begin(), rho.end(), kInf);
        return;
    }
    const FpEnvGuard guard;
    residuals_body(a, basic, gradient, gradient_error, pi, rho);
}

double weighted_size_bound(std::span<const double> rho, std::span<const double> w) {
    check_size(w.size(), rho.size(), "the solution");
    if (!FpEnvGuard::supported()) {
        return kInf;
    }
    const FpEnvGuard guard;
    return weighted_body(rho, w);
}

double column_solve_residual_bound(const SparseColumns &a, std::span<const Index> basic,
                                   Index label, std::span<const double> w) {
    check_view(a, w); // as many entries as rows
    check_size(basic.size(), at(a.rows), "the basis");
    check_label(a, label);
    for (const Index l : basic) {
        check_label(a, l);
    }
    if (basic.empty()) {
        return 0.0;
    }
    if (!FpEnvGuard::supported()) {
        return kInf;
    }
    std::vector<RowSum> rows(at(a.rows)); // before the guard
    const FpEnvGuard guard;
    return column_residual_body(a, basic, label, w, rows);
}

double multiplier_rounding_bound(const SparseColumns &a, Index label, double gradient,
                                 double gradient_error, std::span<const double> pi) {
    check_view(a, pi);
    check_label(a, label);
    if (!FpEnvGuard::supported()) {
        return kInf;
    }
    const FpEnvGuard guard;
    return rounding_body(a, label, gradient, gradient_error, pi);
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

double multiplier_error_bound_solved(const MultiplierErrorPass &pass, double rho_w, double r_w,
                                     double rounding) {
    if (!pass.valid) {
        return kInf;
    }
    const FpEnvGuard guard;
    return solved_body(pass, rho_w, r_w, rounding);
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

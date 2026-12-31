// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <initializer_list>
#include <limits>
#include <span>
#include <stdexcept>
#include <vector>

#include <fmt/format.h>

#include <hven/detail/qp/kernel/basis_certificate.h>

// As rank_certificate.cpp: each bound is a chain of single IEEE operations whose direction the
// formula fixes. The build compiles this TU strict and the pragmas hold it strict in every target
// that carries it; the arithmetic runs in noinline bodies called inside an FpEnvGuard scope.
#if defined(__clang__)
#pragma float_control(precise, on)
#pragma clang fp contract(off)
#pragma clang fp reassociate(off)
#endif

#if defined(__GNUC__) || defined(__clang__)
#define HVEN_CERT_NOINLINE __attribute__((noinline))
#elif defined(_MSC_VER)
#define HVEN_CERT_NOINLINE __declspec(noinline)
#else
#define HVEN_CERT_NOINLINE
#endif

namespace hven::detail::cert {

namespace {

std::size_t at(Index i) { return static_cast<std::size_t>(i); }

bool all_finite(std::span<const double> v) {
    return std::all_of(v.begin(), v.end(), [](double x) { return std::isfinite(x); });
}

InverseBound checked(double sigma_lo, double phi_hi) {
    if (!(std::isfinite(sigma_lo) && sigma_lo > 0.0) || !(std::isfinite(phi_hi) && phi_hi > 0.0)) {
        return {};
    }
    return {true, sigma_lo, phi_hi};
}

struct RowSums {
    double residual;
    double inverse;
    double sigma_up;
};

// One row: r = fl(B' z - e_j), its entrywise error bounds e, and the three accumulators. False if
// anything is not finite.
HVEN_CERT_NOINLINE bool row_body(const SparseColumns &b, Index j, std::span<const double> z,
                                 std::span<double> r, std::span<double> e, RowSums &acc) {
    const Index k = b.cols();
    if (!all_finite(z)) {
        return false;
    }
    for (Index i = 0; i < k; ++i) {
        double s = 0.0;
        double p = 0.0; // plain sum of |B_li z_l|
        for (Index t = b.start[at(i)]; t < b.start[at(i) + 1]; ++t) {
            const double v = b.value[at(t)];
            const double w = z[at(b.row[at(t)])];
            s += v * w;
            p += std::fabs(v) * std::fabs(w);
        }
        p = sum_hi(p, b.start[at(i) + 1] - b.start[at(i)]);
        if (i == j) { // one more term: the subtraction
            s = s - 1.0;
            p = add_up(p, 1.0);
        }
        r[at(i)] = s;
        e[at(i)] = e_dot(i == j ? k + 1 : k, p);
    }
    if (!all_finite(r) || !all_finite(e)) {
        return false;
    }
    const double a = nrm2_hi(r.data(), k, 1);
    const double c = nrm2_hi(e.data(), k, 1);
    const double x = nrm2_hi(z.data(), k, 1);
    const double rho = add_up(a, c);
    const double residual = add_up(acc.residual, mul_up(rho, rho));
    const double inverse = add_up(acc.inverse, mul_up(x, x));
    for (const double v : {a, c, x, rho, residual, inverse}) {
        if (!std::isfinite(v)) {
            return false;
        }
    }
    acc.residual = residual;
    acc.inverse = inverse;
    const double z_lo = nrm2_lo(z.data(), k, 1);
    if (z_lo > 0.0) {
        acc.sigma_up = std::min(acc.sigma_up, div_up(add_up(1.0, rho), z_lo));
    }
    return true;
}

// The bound of the inverse's squared norm, with 1 / ||inverse||_F <= sigma_min.
InverseBound from_phi(double phi) { return checked(div_dn(1.0, sqrt_up(phi)), phi); }

HVEN_CERT_NOINLINE InverseBound finish_body(double residual, double inverse) {
    if (!(inverse > 0.0)) {
        return {};
    }
    const double numerator = sub_dn(1.0, sqrt_up(residual));
    if (!(numerator > 0.0)) {
        return {};
    }
    const double divisor = sqrt_up(inverse);
    if (!(std::isfinite(divisor) && divisor > 0.0)) {
        return {};
    }
    // sigma <= (1 - |X B - I|) / |X| <= 1 / ||B^-1||_F, norms of Frobenius, so no factor k is
    // needed. Two divisions, never one by sigma * sigma, which can underflow.
    const double sigma = div_dn(numerator, divisor);
    return checked(sigma, div_up(div_up(1.0, sigma), sigma));
}

HVEN_CERT_NOINLINE InverseBound basis_body(double phi, std::span<const double> coupling,
                                           Index slacks) {
    // An upper bound of the Frobenius norm is one of the 2-norm.
    const double nu = nrm2_hi(coupling.data(), static_cast<Index>(coupling.size()), 1);
    return from_phi(add_up(mul_up(add_up(1.0, mul_up(nu, nu)), phi), static_cast<double>(slacks)));
}

// Throws on a view that is not square or not consistent.
void check_view(const SparseColumns &b, const char *where) {
    const Index k = b.start.empty() ? 0 : b.cols();
    if (b.start.empty() || b.rows != k || b.start.front() != 0 ||
        !std::is_sorted(b.start.begin(), b.start.end()) ||
        b.start.back() > static_cast<Index>(b.row.size()) ||
        b.start.back() > static_cast<Index>(b.value.size())) {
        throw std::invalid_argument(
            fmt::format("{}: inconsistent view of {} columns in {} rows", where, k, b.rows));
    }
    for (const Index l : b.row.first(at(b.start.back()))) {
        if (l < 0 || l >= k) {
            throw std::invalid_argument(fmt::format("{}: row {} of {}", where, l, k));
        }
    }
}

// Every function refuses what the proofs do not cover.
bool covered(const SparseColumns &b) {
    return FpEnvGuard::supported() && b.cols() < kMaxCertTerms &&
           all_finite(b.value.first(at(b.start.back())));
}

} // namespace

InverseRows::InverseRows(const SparseColumns &b) { restart(b); }

void InverseRows::restart(const SparseColumns &b) {
    check_view(b, "InverseRows");
    b_ = b;
    rows_done_ = 0;
    refused_ = !covered(b);
    residual_ = 0.0;
    inverse_ = 0.0;
    sigma_up_ = std::numeric_limits<double>::infinity();
    r_.assign(at(b.cols()), 0.0);
    e_.assign(at(b.cols()), 0.0);
}

bool InverseRows::add_row(std::span<const double> z) {
    if (static_cast<Index>(z.size()) != b_.cols()) {
        throw std::invalid_argument(
            fmt::format("InverseRows::add_row: {} entries for {} columns", z.size(), b_.cols()));
    }
    if (rows_done_ >= b_.cols()) {
        throw std::invalid_argument("InverseRows::add_row: more rows than columns");
    }
    if (refused_) {
        return false;
    }
    RowSums acc{residual_, inverse_, sigma_up_};
    {
        const FpEnvGuard guard;
        refused_ = !row_body(b_, rows_done_, z, r_, e_, acc);
    }
    if (refused_) {
        return false;
    }
    residual_ = acc.residual;
    inverse_ = acc.inverse;
    sigma_up_ = acc.sigma_up;
    ++rows_done_;
    return true;
}

InverseBound InverseRows::finish() const {
    if (refused_ || rows_done_ != b_.cols() || rows_done_ == 0) {
        return {};
    }
    const FpEnvGuard guard;
    return finish_body(residual_, inverse_);
}

InverseBound basis_bound(const InverseBound &nucleus, Index nucleus_columns,
                         std::span<const double> coupling, Index slacks) {
    if (nucleus_columns < 0 || slacks < 0 || nucleus_columns + slacks < 1 ||
        ((nucleus_columns == 0 || slacks == 0) && !coupling.empty())) {
        throw std::invalid_argument(
            fmt::format("basis_bound: {} nucleus columns, {} slacks and {} coupling entries",
                        nucleus_columns, slacks, coupling.size()));
    }
    if (!FpEnvGuard::supported() || slacks > kMaxCertTerms) {
        return {};
    }
    if (nucleus_columns == 0) { // -I
        return {true, 1.0, static_cast<double>(slacks)};
    }
    if (!nucleus.defined || !all_finite(coupling)) {
        return {};
    }
    if (slacks == 0) {
        return nucleus;
    }
    const FpEnvGuard guard;
    return basis_body(nucleus.phi_hi, coupling, slacks);
}

} // namespace hven::detail::cert

// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <initializer_list>
#include <limits>
#include <span>
#include <stdexcept>
#include <utility>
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
        double p = 0.0; // >= the sum of |B_li z_l|
        for (Index t = b.start[at(i)]; t < b.start[at(i) + 1]; ++t) {
            const double v = b.value[at(t)];
            const double w = z[at(b.row[at(t)])];
            s += v * w;
            p = add_up(p, mul_up(std::fabs(v), std::fabs(w)));
        }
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

// >= ||B x - g||, or ||B' x - g||; infinite if anything is not finite. Component i is computed as
// g_i minus the products of its stored entries, in the order of storage; e_i bounds its rounding
// errors.
HVEN_CERT_NOINLINE double residual_body(const SparseColumns &b, bool transposed,
                                        std::span<const double> x, std::vector<double> r) {
    const Index k = b.cols();
    std::vector<double> e(at(k));
    std::vector<Index> terms(at(k), 1);
    for (Index i = 0; i < k; ++i) {
        e[at(i)] = std::fabs(r[at(i)]);
    }
    for (Index c = 0; c < k; ++c) {
        for (Index t = b.start[at(c)]; t < b.start[at(c) + 1]; ++t) {
            const std::size_t i = at(transposed ? c : b.row[at(t)]);
            const double w = x[at(transposed ? b.row[at(t)] : c)];
            const double v = b.value[at(t)];
            r[i] -= v * w;
            e[i] = add_up(e[i], mul_up(std::fabs(v), std::fabs(w)));
            ++terms[i];
        }
    }
    for (Index i = 0; i < k; ++i) {
        e[at(i)] = e_dot(terms[at(i)], e[at(i)]);
    }
    if (!all_finite(r) || !all_finite(e)) {
        return std::numeric_limits<double>::infinity();
    }
    return add_up(nrm2_hi(r.data(), k, 1), nrm2_hi(e.data(), k, 1));
}

struct ExchangeResiduals {
    double column;
    double row;
    double second;
};

// With x = B^-1 a, z = B^-T e_j, u = B^-1 z, and x-, u- without component j, the inverse of the new
// matrix has the squared norm phi - |z|^2 + ((1 + |x-|^2) |z|^2 - 2 x_j (x-'u-)) / x_j^2. Each term
// is bounded from the approximate vectors and the errors their residuals allow.
HVEN_CERT_NOINLINE ExchangedBound exchange_body(double phi, double estimate,
                                                const ColumnExchange &c,
                                                const ExchangeResiduals &res) {
    const auto k = static_cast<Index>(c.column.size());
    const double beta = sqrt_up(phi);
    const double err_x = mul_up(beta, res.column);
    const double err_z = mul_up(beta, res.row);
    const double err_u = mul_up(beta, add_up(res.second, err_z));
    const double z_lo = std::max(0.0, sub_dn(nrm2_lo(c.row.data(), k, 1), err_z));
    const double z_hi = add_up(nrm2_hi(c.row.data(), k, 1), err_z);
    const double pivot = std::fabs(c.column[at(c.position)]);
    const double pivot_lo = sub_dn(pivot, err_x);
    const double pivot_hi = add_up(pivot, err_x);
    if (!(pivot_lo > 0.0)) {
        return {};
    }
    double xx = 0.0;
    double uu = 0.0;
    double xu = 0.0;
    for (Index i = 0; i < k; ++i) {
        if (i == c.position) {
            continue;
        }
        const double x = c.column[at(i)];
        const double u = c.second[at(i)];
        xx += x * x;
        uu += u * u;
        xu += x * u;
    }
    const double norm_x = nrm2_hi_from_sumsq(xx, k - 1);
    const double norm_u = nrm2_hi_from_sumsq(uu, k - 1);
    const double x_hi = add_up(norm_x, err_x);
    const double cross =
        add_up(add_up(mul_up(norm_x, err_u), mul_up(norm_u, err_x)), mul_up(err_x, err_u));
    const double signed_xu = c.column[at(c.position)] >= 0.0 ? xu : -xu;
    const double xu_lo = sub_dn(sub_dn(signed_xu, e_dot(k - 1, mul_up(norm_x, norm_u))), cross);
    const double t1 = sub_up(phi, mul_dn(z_lo, z_lo));
    // Divided twice: the square of pivot_lo can underflow.
    const double t2 = div_up(
        div_up(mul_up(add_up(1.0, mul_up(x_hi, x_hi)), mul_up(z_hi, z_hi)), pivot_lo), pivot_lo);
    const double twice = 2.0 * xu_lo;
    const double t3 = xu_lo >= 0.0 ? -div_dn(twice, pivot_hi) : div_up(-twice, pivot_lo);
    for (const double v : {err_x, err_u, z_hi, pivot_hi, norm_x, norm_u, xu, twice, t1, t2, t3}) {
        if (!std::isfinite(v)) {
            return {};
        }
    }
    const double zz = sum_squares(c.row.data(), k, 1);
    return {from_phi(add_up(add_up(t1, t2), t3)),
            estimate - zz + (1.0 + xx) * zz / pivot / pivot - 2.0 * signed_xu / pivot};
}

// Let S be `from` with its rows and columns scaled, and E = `to` - S. |S^-1| <= |from^-1| / least,
// `least` being the smallest row factor times the smallest column factor, and
// |to^-1| <= |S^-1| / (1 - |S^-1| |E|) if the denominator is positive.
HVEN_CERT_NOINLINE InverseBound carried_body(const InverseBound &bound, const SparseColumns &from,
                                             const SparseColumns &to,
                                             std::span<const int> row_exponent,
                                             std::span<const int> column_exponent) {
    const Index k = from.cols();
    std::vector<double> scaled(at(k), 0.0);
    std::vector<double> e;
    const auto differ = [&](double x, double y) {
        if (x != y) {
            e.push_back(succ(std::fabs(x - y)));
        }
    };
    for (Index c = 0; c < k; ++c) {
        for (Index t = from.start[at(c)]; t < from.start[at(c) + 1]; ++t) {
            const Index i = from.row[at(t)];
            const double v = from.value[at(t)];
            const double w = v * std::ldexp(1.0, row_exponent[at(i)] + column_exponent[at(c)]);
            if (v != 0.0 &&
                !(std::isfinite(w) && std::fabs(w) > std::numeric_limits<double>::min())) {
                return {}; // rounded, or at the smallest normal number perhaps rounded up to it
            }
            scaled[at(i)] = w;
        }
        for (Index t = to.start[at(c)]; t < to.start[at(c) + 1]; ++t) {
            differ(to.value[at(t)], std::exchange(scaled[at(to.row[at(t)])], 0.0));
        }
        for (Index t = from.start[at(c)]; t < from.start[at(c) + 1]; ++t) {
            differ(0.0, std::exchange(scaled[at(from.row[at(t)])], 0.0));
        }
    }
    const int row_least = *std::min_element(row_exponent.begin(), row_exponent.end());
    const int column_least = *std::min_element(column_exponent.begin(), column_exponent.end());
    const auto zero = [](int x) { return x == 0; };
    if (e.empty() && std::all_of(row_exponent.begin(), row_exponent.end(), zero) &&
        std::all_of(column_exponent.begin(), column_exponent.end(), zero)) {
        return bound;
    }
    const double least = std::ldexp(1.0, row_least + column_least);
    const double phi = div_up(div_up(bound.phi_hi, least), least);
    const double t = mul_up(sqrt_up(phi), nrm2_hi(e.data(), static_cast<Index>(e.size()), 1));
    if (!(t < 1.0)) {
        return {};
    }
    const double d = sub_dn(1.0, t);
    if (!(d > 0.0)) {
        return {};
    }
    return from_phi(div_up(div_up(phi, d), d));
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

ExchangedBound exchanged_bound(const SparseColumns &b, double phi_hi, double estimate,
                               const ColumnExchange &e) {
    check_view(b, "exchanged_bound");
    const auto k = at(b.cols());
    if (e.column.size() != k || e.row.size() != k || e.second.size() != k || e.position < 0 ||
        e.position >= b.cols() || e.a_row.size() != e.a_value.size()) {
        throw std::invalid_argument(fmt::format(
            "exchanged_bound: vectors of {}, {} and {} entries, {} rows and {} values for column "
            "{} of {}",
            e.column.size(), e.row.size(), e.second.size(), e.a_row.size(), e.a_value.size(),
            e.position, k));
    }
    std::vector<double> a(k, 0.0);
    for (std::size_t t = 0; t < e.a_row.size(); ++t) {
        if (e.a_row[t] < 0 || e.a_row[t] >= b.cols()) {
            throw std::invalid_argument(
                fmt::format("exchanged_bound: row {} of {}", e.a_row[t], k));
        }
        a[at(e.a_row[t])] = e.a_value[t];
    }
    if (!covered(b) || !all_finite(a) || !all_finite(e.column) || !all_finite(e.row) ||
        !all_finite(e.second) || !(std::isfinite(phi_hi) && phi_hi > 0.0)) {
        return {};
    }
    std::vector<double> unit(k, 0.0);
    unit[at(e.position)] = 1.0;
    const FpEnvGuard guard;
    const ExchangeResiduals residuals{
        residual_body(b, false, e.column, std::move(a)),
        residual_body(b, true, e.row, std::move(unit)),
        residual_body(b, false, e.second, std::vector<double>(e.row.begin(), e.row.end()))};
    return exchange_body(phi_hi, estimate, e, residuals);
}

InverseBound carried_bound(const InverseBound &bound, const SparseColumns &from,
                           const SparseColumns &to, std::span<const int> row_exponent,
                           std::span<const int> column_exponent) {
    check_view(from, "carried_bound");
    check_view(to, "carried_bound");
    const auto k = at(from.cols());
    if (from.cols() != to.cols() || k == 0 || row_exponent.size() != k ||
        column_exponent.size() != k) {
        throw std::invalid_argument(
            fmt::format("carried_bound: {} and {} columns, {} row and {} column exponents",
                        from.cols(), to.cols(), row_exponent.size(), column_exponent.size()));
    }
    const auto in_range = [](int x) { return x >= -400 && x <= 400; };
    if (!bound.defined || !covered(from) || !covered(to) ||
        !std::all_of(row_exponent.begin(), row_exponent.end(), in_range) ||
        !std::all_of(column_exponent.begin(), column_exponent.end(), in_range)) {
        return {};
    }
    const FpEnvGuard guard;
    return carried_body(bound, from, to, row_exponent, column_exponent);
}

} // namespace hven::detail::cert

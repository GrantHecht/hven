// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// reduced_hessian.cpp -- detail/qp/kernel/reduced_hessian.h. A strict floating-point translation
// unit: each operation is one IEEE operation, in the written order.

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <stdexcept>

#include <fmt/format.h>

#include <hven/detail/qp/kernel/reduced_hessian.h>

#include "running_norm.h"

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

constexpr double kInf = std::numeric_limits<double>::infinity();

std::size_t at(Index i) { return static_cast<std::size_t>(i); }

void check_size(std::size_t size, std::size_t expected, const char *what) {
    if (size != expected) {
        throw std::invalid_argument(
            fmt::format("reduced Hessian: {} has {} entries, expected {}", what, size, expected));
    }
}

void check_labels(std::span<const Index> labels, Index count) {
    for (const Index l : labels) {
        if (l < 0 || l >= count) {
            throw std::invalid_argument(fmt::format("reduced Hessian: label {} of {}", l, count));
        }
    }
}

void check_basis(const ReducedBasis &b) {
    const SparseColumns &a = b.a;
    if (a.start.empty() || a.start.front() != 0 ||
        !std::is_sorted(a.start.begin(), a.start.end()) || at(a.start.back()) > a.row.size() ||
        at(a.start.back()) > a.value.size()) {
        throw std::invalid_argument("reduced Hessian: inconsistent matrix view");
    }
    check_size(b.basic.size(), at(a.rows), "the basis");
    check_size(b.is_basic.size(), at(a.cols()), "the marks of the basic columns");
    if (!b.unit.empty()) {
        check_size(b.unit.size(), b.reduced.size(), "the units");
    }
    check_labels(b.basic, a.cols() + a.rows);
    check_labels(b.reduced, a.cols() + a.rows);
    std::ptrdiff_t structurals = 0;
    for (const Index l : b.basic) {
        if (l < a.cols()) {
            ++structurals;
            if (b.is_basic[at(l)] == 0) {
                throw std::invalid_argument(
                    fmt::format("reduced Hessian: basic column {} is not marked", l));
            }
        }
    }
    const std::ptrdiff_t marked =
        std::count_if(b.is_basic.begin(), b.is_basic.end(), [](std::uint8_t v) { return v != 0; });
    if (marked != structurals) {
        throw std::invalid_argument(
            fmt::format("reduced Hessian: {} columns marked, {} are basic", marked, structurals));
    }
}

void check_direction(const ReducedBasis &b, const ReducedDirection &d) {
    const Index n = b.a.cols();
    check_size(d.z.size(), at(n + b.a.rows), "the direction");
    check_size(d.h_z.size(), at(n), "the Hessian product");
    check_size(d.h_z_error.size(), at(n), "the error of the Hessian product");
    check_size(d.y.size(), at(b.a.rows), "the second solution");
    check_labels(d.moving, n + b.a.rows);
}

void check_residuals(const ReducedBasis &b, const DirectionResiduals &r) {
    check_size(r.entry.size(), b.reduced.size(), "the column");
    check_size(r.entry_error.size(), b.reduced.size(), "the error of the column");
    check_size(r.rho.size(), at(b.a.rows), "the residual by row");
    check_size(r.w.size(), at(b.a.rows), "the residual by basic column");
}

double unit(const ReducedBasis &b, std::size_t i) { return b.unit.empty() ? 1.0 : b.unit[i]; }

// The direction of a column has exactly its unit at its own label.
void check_own_entry(const ReducedBasis &b, const ReducedDirection &d) {
    if (b.reduced.empty()) {
        throw std::invalid_argument("reduced Hessian: no column");
    }
    const std::size_t last = b.reduced.size() - 1;
    if (d.z[at(b.reduced[last])] != unit(b, last)) {
        throw std::invalid_argument(fmt::format("reduced Hessian: the direction of label {} has {} "
                                                "there and not its unit {}",
                                                b.reduced[last], d.z[at(b.reduced[last])],
                                                unit(b, last)));
    }
}

double defined_or_inf(double e) { return std::isfinite(e) ? e : kInf; }

// The error of a sum of `terms` products, formed one after the other, whose magnitudes add up to
// `size`.
double sum_error(Index terms, double size) {
    return add_up(mul_up(gamma_up(terms), size), eta_times(terms));
}

// start - a_l'y for a structural label.
struct Priced {
    double value;
    double error; // of the sum
};
Priced price(const SparseColumns &a, Index label, double start, std::span<const double> y) {
    double value = start;
    double size = std::fabs(start);
    const Index first = a.start[at(label)];
    const Index last = a.start[at(label) + 1];
    for (Index t = first; t < last; ++t) {
        const double by = y[at(a.row[at(t)])];
        const double p = a.value[at(t)] * by;
        value = value - p;
        size = add_up(size, mul_up(std::fabs(a.value[at(t)]), std::fabs(by)));
    }
    return {value, sum_error(last - first + 1, size)};
}

HVEN_CERT_NOINLINE void residuals_body(const ReducedBasis &b, const ReducedDirection &d,
                                       DirectionResiduals &out) {
    const SparseColumns &a = b.a;
    const Index n = a.cols();
    const auto add = [&](Index label) {
        const double by = d.z[at(label)];
        const auto entry = [&](std::size_t row, double v) {
            const double p = v * by;
            out.rho[row] = out.rho[row] + p;
            out.size[row] = add_up(out.size[row], mul_up(std::fabs(v), std::fabs(by)));
            ++out.products[row];
        };
        if (label >= n) {
            entry(at(label - n), -1.0);
            return;
        }
        for (Index t = a.start[at(label)]; t < a.start[at(label) + 1]; ++t) {
            entry(at(a.row[at(t)]), a.value[at(t)]);
        }
    };
    for (const Index label : b.basic) {
        add(label);
    }
    for (const Index label : d.moving) {
        add(label);
    }
    for (std::size_t k = 0; k < out.rho.size(); ++k) {
        out.rho[k] = add_up(std::fabs(out.rho[k]), sum_error(out.products[k], out.size[k]));
    }
    for (std::size_t k = 0; k < b.basic.size(); ++k) {
        const Index label = b.basic[k];
        if (label >= n) { // -y at its row, exactly, and H has no entry there
            out.w[k] = std::fabs(d.y[at(label - n)]);
            continue;
        }
        const Priced p = price(a, label, d.h_z[at(label)], d.y);
        out.w[k] = add_up(add_up(std::fabs(p.value), p.error), d.h_z_error[at(label)]);
    }
    for (std::size_t i = 0; i < b.reduced.size(); ++i) {
        const Index label = b.reduced[i];
        const double phi = unit(b, i);
        const double underflow = phi == 1.0 ? 0.0 : kEtaSubnormal;
        if (label >= n) {
            out.entry[i] = phi * d.y[at(label - n)];
            out.entry_error[i] = underflow;
            continue;
        }
        const Priced p = price(a, label, d.h_z[at(label)], d.y);
        out.entry[i] = phi * p.value;
        out.entry_error[i] =
            add_up(mul_up(phi, add_up(d.h_z_error[at(label)], p.error)), underflow);
    }
}

double norm(std::span<const double> v) {
    RunningNorm sum;
    for (const double t : v) {
        sum.add(std::fabs(t));
    }
    return sum.value();
}

HVEN_CERT_NOINLINE ReducedNorms norms_body(const ReducedBasis &b, const SymCsrView &h) {
    const SparseColumns &a = b.a;
    // Calls f(|H_lk|) for the basic k.
    const auto basic_entries = [&](Index label, auto &&f) {
        if (label >= h.n) {
            return;
        }
        for (Index p = h.outer[label]; p < h.outer[label + 1]; ++p) {
            if (b.is_basic[at(h.inner[p])] != 0) {
                f(std::fabs(h.values[p]));
            }
        }
    };
    ReducedNorms out;
    for (const Index label : b.basic) {
        double sum = 0.0;
        basic_entries(label, [&](double v) { sum = add_up(sum, v); });
        out.basic_hessian = std::fmax(out.basic_hessian, defined_or_inf(sum));
    }
    RunningNorm columns;
    RunningNorm cross;
    for (std::size_t i = 0; i < b.reduced.size(); ++i) {
        const Index label = b.reduced[i];
        const double phi = unit(b, i);
        if (label >= a.cols()) {
            columns.add(phi);
            continue;
        }
        for (Index t = a.start[at(label)]; t < a.start[at(label) + 1]; ++t) {
            columns.add(mul_up(phi, std::fabs(a.value[at(t)])));
        }
        basic_entries(label, [&](double v) { cross.add(mul_up(phi, v)); });
    }
    out.reduced_columns = defined_or_inf(columns.value());
    out.cross_hessian = defined_or_inf(cross.value());
    return out;
}

// Adds the magnitude to the sum and returns the norm.
double grow(ReducedColumnSums::Sum &sum, double v) {
    RunningNorm r(sum.squares, sum.exponent);
    r.add(std::fabs(v));
    sum = {r.sum(), r.exponent()};
    return r.value();
}

bool usable_sigma(double sigma) { return std::isfinite(sigma) && sigma > 0.0; }

HVEN_CERT_NOINLINE double column_body(const ReducedBasis &b, const ReducedDirection &d,
                                      const DirectionResiduals &r, double sigma, double h,
                                      ReducedColumnSums &sums) {
    const double s = norm(r.entry_error);
    if (b.basic.empty()) {
        return defined_or_inf(s);
    }
    if (!usable_sigma(sigma)) {
        return kInf;
    }
    double e = s;
    for (std::size_t k = 0; k < r.rho.size(); ++k) {
        e = add_up(e, mul_up(grow(sums.y[k], d.y[k]), r.rho[k]));
    }
    for (std::size_t k = 0; k < r.w.size(); ++k) {
        e = add_up(e, mul_up(grow(sums.z[k], d.z[at(b.basic[k])]), r.w[k]));
    }
    const double t = div_up(norm(r.rho), sigma);
    const double w = norm(r.w);
    const double all_t = grow(sums.t, t);
    const double all_w = grow(sums.w, w);
    e = add_up(e, mul_up(all_t, w));
    e = add_up(e, mul_up(all_w, t));
    e = add_up(e, mul_up(mul_up(h, all_t), t));
    return defined_or_inf(e);
}

HVEN_CERT_NOINLINE double error_body(std::span<const double> e) {
    const double size = norm(e);
    return size == 0.0 ? 0.0 : defined_or_inf(mul_up(sqrt_up(2.0), size)); // rounding up leaves 0
}

// R'R = the matrix with entries i <= j, `diagonal(j)` in place of its diagonal. False: a pivot is
// not finite or not > 0. A bad number above the diagonal reaches the pivot of its column.
template <class Diagonal>
bool factorize(std::span<const double> matrix, std::size_t n, std::span<double> r,
               Diagonal &&diagonal) {
    for (std::size_t j = 0; j < n; ++j) {
        double pivot = diagonal(j);
        for (std::size_t i = 0; i < j; ++i) {
            double v = matrix[i + j * n];
            for (std::size_t k = 0; k < i; ++k) {
                const double p = r[k + i * n] * r[k + j * n];
                v = v - p;
            }
            v = v / r[i + i * n];
            r[i + j * n] = v;
            const double q = v * v;
            pivot = pivot - q;
        }
        if (!(pivot > 0.0) || !std::isfinite(pivot)) {
            return false;
        }
        r[j + j * n] = std::sqrt(pivot);
    }
    return true;
}

// Divides v by its largest magnitude, which it returns; `length` is the 2-norm of what is left.
double normalize(std::span<double> v, double &length) {
    double largest = 0.0;
    for (const double t : v) {
        largest = std::fmax(largest, std::fabs(t));
    }
    double sum = 0.0;
    for (double &t : v) {
        t = t / largest;
        const double q = t * t;
        sum = sum + q;
    }
    length = std::sqrt(sum);
    return largest;
}

// Inverse iteration as the header describes it. Only the size of the result matters.
double estimate_smallest(std::span<const double> r, std::size_t n, std::span<double> v) {
    const auto forward = [&](bool choose) { // R'
        for (std::size_t j = 0; j < n; ++j) {
            double t = choose ? 0.0 : v[j];
            for (std::size_t i = 0; i < j; ++i) {
                const double p = r[i + j * n] * v[i];
                t = t - p;
            }
            if (choose) {
                t = t < 0.0 ? t - 1.0 : t + 1.0;
            }
            v[j] = t / r[j + j * n];
        }
    };
    const auto back = [&] { // R
        for (std::size_t i = n; i-- > 0;) {
            double t = v[i];
            for (std::size_t j = i + 1; j < n; ++j) {
                const double p = r[i + j * n] * v[j];
                t = t - p;
            }
            v[i] = t / r[i + i * n];
        }
    };
    double before = 0.0;
    forward(true);
    normalize(v, before);
    back();
    normalize(v, before);
    double estimate = 0.0;
    for (int step = 0; step < 3; ++step) {
        double after = 0.0;
        forward(false);
        const double first = normalize(v, after); // apart: their product can leave the range
        back();
        const double second = normalize(v, after);
        estimate = before / after / second / first;
        before = after;
    }
    return estimate;
}

HVEN_CERT_NOINLINE EigenvalueBound eigenvalue_body(std::span<const double> matrix, std::size_t n,
                                                   double error, std::span<double> work) {
    EigenvalueBound out;
    const double gamma = gamma_up(static_cast<Index>(n) + 1);
    if (!(error >= 0.0) || !std::isfinite(error) || !(gamma < 1.0)) {
        return out;
    }
    double trace = 0.0;
    double largest = 0.0;
    for (std::size_t j = 0; j < n; ++j) {
        const double v = matrix[j + j * n];
        if (!(v > 0.0)) {
            return out;
        }
        trace = add_up(trace, v);
        largest = std::fmax(largest, v);
    }
    // The theorem's M, which is not the largest entry alone.
    const double size = mul_up(1.5, add_up(2.0 * static_cast<double>(n), largest));
    const double lowered = add_up(mul_up(div_up(gamma, sub_dn(1.0, gamma)), trace),
                                  mul_up(eta_times(static_cast<Index>(n)), size));
    if (!std::isfinite(trace) || !std::isfinite(lowered)) {
        return out;
    }
    const std::span<double> r = work.first(n * n);
    ++out.factorizations;
    if (!factorize(matrix, n, r, [&](std::size_t j) { return matrix[j + j * n]; })) {
        return out;
    }
    const double estimate = estimate_smallest(r, n, work.subspan(n * n, n));
    if (!(estimate > 0.0) || !std::isfinite(estimate)) {
        return out;
    }
    out.estimate = estimate;
    for (const double part : {0x1p-1, 0x1p-3, 0x1p-6}) {
        const double shift = estimate * part;
        if (!(shift > 0.0)) {
            return out;
        }
        const auto diagonal = [&](std::size_t j) {
            return sub_dn(sub_dn(matrix[j + j * n], shift), lowered);
        };
        bool usable = true;
        for (std::size_t j = 0; usable && j < n; ++j) {
            const double v = diagonal(j);
            usable = v >= 0.0 && std::isfinite(v);
        }
        if (!usable) {
            continue;
        }
        ++out.factorizations;
        if (factorize(matrix, n, r, diagonal)) {
            const double value = sub_dn(shift, error);
            out.bound.defined = std::isfinite(value) && value > 0.0;
            out.bound.value = out.bound.defined ? value : 0.0;
            return out;
        }
    }
    return out;
}

HVEN_CERT_NOINLINE AppendBounds append_body(const ReducedBasis &b, const ReducedDirection &d,
                                            const DirectionResiduals &r, double kappa_lo,
                                            double sigma, const ReducedNorms &norms) {
    AppendBounds out;
    double curvature = kappa_lo;
    double coupling = add_up(norm(r.entry), norm(r.entry_error));
    if (!b.basic.empty()) {
        if (!usable_sigma(sigma)) {
            return out;
        }
        const double h = norms.basic_hessian;
        const double t = div_up(norm(r.rho), sigma);
        const double w = norm(r.w);
        double lost = mul_up(t, w);
        for (std::size_t k = 0; k < r.rho.size(); ++k) {
            lost = add_up(lost, mul_up(std::fabs(d.y[k]), r.rho[k]));
        }
        curvature = sub_dn(curvature, 2.0 * lost);
        curvature = sub_dn(curvature, mul_up(mul_up(h, t), t));
        const double reach = div_up(norms.reduced_columns, sigma);
        coupling = add_up(coupling, mul_up(reach, w));
        coupling = add_up(coupling, mul_up(add_up(mul_up(h, reach), norms.cross_hessian), t));
    }
    RunningNorm size;
    for (std::size_t i = 0; i < b.reduced.size(); ++i) {
        const double v = std::fabs(d.z[at(b.reduced[i])]);
        size.add(unit(b, i) == 1.0 ? v : div_up(v, unit(b, i)));
    }
    if (std::isfinite(curvature)) {
        out.curvature_lo = curvature;
    }
    out.coupling_hi = b.reduced.empty() ? 0.0 : defined_or_inf(coupling);
    out.size_hi = defined_or_inf(size.value());
    return out;
}

// v 2^k for v >= 0: exact, or rounded up or down to the next double.
double scaled_up(double v, int k) {
    const double s = std::ldexp(v, k);
    return std::ldexp(s, -k) == v ? s : succ(s);
}
double scaled_dn(double v, int k) {
    const double s = std::ldexp(v, k);
    return std::ldexp(s, -k) == v ? s : std::fmax(0.0, pred(s));
}

HVEN_CERT_NOINLINE CurvatureBound tracked_body(double lambda, bool empty,
                                               const AppendBounds &append, double u_q) {
    const double k = append.curvature_lo;
    const double c = append.coupling_hi;
    const double b = append.size_hi;
    const double q = std::fabs(u_q);
    if (!std::isfinite(k) || !(k > 0.0) || !std::isfinite(q) || !(q > 0.0)) {
        return {};
    }
    double value = 0.0;
    if (empty) {
        value = div_dn(div_dn(k, q), q);
    } else {
        if (!std::isfinite(lambda) || !(lambda > 0.0) || !std::isfinite(c) || !(c >= 0.0) ||
            !std::isfinite(b) || !(b >= 0.0)) {
            return {};
        }
        const int s = std::ilogb(lambda);
        // k / (lambda t^2) must not be large either, or the square of `size` leaves the range.
        const int t =
            std::max(std::ilogb(std::fmax(q, b)), (std::ilogb(k) - std::ilogb(lambda) + 1) / 2);
        const double c_hi = scaled_up(c, -s - t);
        const double b_hi = scaled_up(b, -t);
        const double q_hi = scaled_up(q, -t);
        const double q_lo = scaled_dn(q, -t);
        const double determinant =
            sub_dn(mul_dn(scaled_dn(lambda, -s), scaled_dn(k, -s - 2 * t)), mul_up(c_hi, c_hi));
        if (!(determinant > 0.0)) {
            return {};
        }
        const double squares = add_up(mul_up(q_hi, q_hi), mul_up(b_hi, b_hi));
        const double size = add_up(mul_up(scaled_up(lambda, -s), squares),
                                   add_up(scaled_up(k, -s - 2 * t), mul_up(2.0 * c_hi, b_hi)));
        const double under =
            sub_up(mul_up(size, size), 4.0 * mul_dn(mul_dn(q_lo, q_lo), determinant));
        if (!std::isfinite(size) || !std::isfinite(under)) {
            return {};
        }
        const double root = under > 0.0 ? sqrt_up(under) : 0.0;
        value = scaled_dn(div_dn(2.0 * determinant, add_up(size, root)), s);
    }
    if (!std::isfinite(value) || !(value > 0.0)) {
        return {};
    }
    return {true, value};
}

} // namespace

void direction_residuals(const ReducedBasis &basis, const ReducedDirection &d,
                         DirectionResiduals &out) {
    check_basis(basis);
    check_direction(basis, d);
    const std::size_t m = at(basis.a.rows);
    const double start = FpEnvGuard::supported() ? 0.0 : kInf;
    out.entry.assign(basis.reduced.size(), start);
    out.entry_error.assign(basis.reduced.size(), start);
    out.rho.assign(m, start);
    out.w.assign(m, start);
    out.size.assign(m, 0.0);
    out.products.assign(m, 0);
    if (!FpEnvGuard::supported()) {
        return;
    }
    const FpEnvGuard guard;
    residuals_body(basis, d, out);
}

ReducedNorms reduced_norms(const ReducedBasis &basis, SymCsrView h) {
    check_basis(basis);
    if (h.n != basis.a.cols() && h.n != 0) {
        throw std::invalid_argument(fmt::format(
            "reduced Hessian: a Hessian of order {} for {} columns", h.n, basis.a.cols()));
    }
    for (Index p = 0; h.n > 0 && p < h.outer[h.n]; ++p) {
        if (h.inner[p] < 0 || h.inner[p] >= h.n) {
            throw std::invalid_argument(
                fmt::format("reduced Hessian: column {} of {}", h.inner[p], h.n));
        }
    }
    if (!FpEnvGuard::supported()) {
        return {kInf, kInf, kInf};
    }
    const FpEnvGuard guard;
    return norms_body(basis, h);
}

void ReducedColumnSums::reset(Index rows) {
    y.assign(at(rows), {});
    z.assign(at(rows), {});
    t = {};
    w = {};
}

double reduced_column_bound(const ReducedBasis &basis, const ReducedDirection &d,
                            const DirectionResiduals &r, double sigma, double basic_hessian,
                            ReducedColumnSums &sums) {
    check_basis(basis);
    check_direction(basis, d);
    check_residuals(basis, r);
    check_own_entry(basis, d);
    check_size(sums.y.size(), at(basis.a.rows), "the sums by row");
    check_size(sums.z.size(), at(basis.a.rows), "the sums by basic column");
    if (!FpEnvGuard::supported()) {
        return kInf;
    }
    const FpEnvGuard guard;
    return column_body(basis, d, r, sigma, basic_hessian, sums);
}

double reduced_error_bound(std::span<const double> column_bounds) {
    if (!FpEnvGuard::supported()) {
        return kInf;
    }
    const FpEnvGuard guard;
    return error_body(column_bounds);
}

EigenvalueBound bound_smallest_eigenvalue(std::span<const double> matrix, Index n, double error,
                                          std::span<double> work) {
    if (n < 0) {
        throw std::invalid_argument(fmt::format("reduced Hessian: order {}", n));
    }
    check_size(matrix.size(), at(n) * at(n), "the matrix");
    check_size(work.size(), at(n) * (at(n) + 1), "the work array");
    if (n == 0 || n >= kMaxCertTerms || !FpEnvGuard::supported()) {
        return {};
    }
    const FpEnvGuard guard;
    return eigenvalue_body(matrix, at(n), error, work);
}

AppendBounds append_bounds(const ReducedBasis &basis, const ReducedDirection &d,
                           const DirectionResiduals &r, double kappa_lo, double sigma,
                           const ReducedNorms &norms) {
    check_basis(basis);
    check_direction(basis, d);
    check_residuals(basis, r);
    if (!FpEnvGuard::supported()) {
        return {};
    }
    const FpEnvGuard guard;
    return append_body(basis, d, r, kappa_lo, sigma, norms);
}

CurvatureBound tracked_curvature(const CurvatureBound &lambda, bool reduced_is_empty,
                                 const AppendBounds &append, double u_q) {
    if ((!lambda.defined && !reduced_is_empty) || !FpEnvGuard::supported()) {
        return {};
    }
    const FpEnvGuard guard;
    return tracked_body(lambda.value, reduced_is_empty, append, u_q);
}

} // namespace hven::detail::cert

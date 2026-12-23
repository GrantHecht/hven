// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// reduced_hessian.cpp -- detail/qp/kernel/reduced_hessian.h. A strict floating-point translation
// unit: each operation is one IEEE operation, in the written order.

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <numeric>
#include <stdexcept>

#include <fmt/format.h>

#include <hven/detail/qp/kernel/reduced_hessian.h>
#include <hven/detail/qp/walk/exact_sum.h>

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
constexpr int kMostUnitExponent = 256;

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

void check_residuals(const ReducedBasis &b, const DirectionResiduals &r) {
    check_size(r.entry.size(), b.reduced.size(), "the column");
    check_size(r.entry_error.size(), b.reduced.size(), "the error of the column");
    check_size(r.rho.size(), at(b.a.rows), "the residual by row");
    check_size(r.w.size(), at(b.a.rows), "the residual by basic column");
}

double unit(const ReducedBasis &b, std::size_t i) { return b.unit.empty() ? 1.0 : b.unit[i]; }

// The direction of the last label of `reduced`: its unit there, and 0 at every other label that is
// not basic.
void check_direction(const ReducedBasis &b, const ReducedDirection &d) {
    const Index n = b.a.cols();
    check_size(d.z.size(), at(n + b.a.rows), "the direction");
    check_size(d.h_z.size(), at(n), "the Hessian product");
    check_size(d.h_z_error.size(), at(n), "the error of the Hessian product");
    check_size(d.y.size(), at(b.a.rows), "the second solution");
    if (b.reduced.empty()) {
        throw std::invalid_argument("reduced Hessian: no column");
    }
    const std::size_t last = b.reduced.size() - 1;
    const double own = d.z[at(b.reduced[last])];
    if (own != unit(b, last)) {
        throw std::invalid_argument(fmt::format("reduced Hessian: the direction of label {} has {} "
                                                "there and not its unit {}",
                                                b.reduced[last], own, unit(b, last)));
    }
    const auto moves = [](double v) { return v != 0.0; };
    const std::ptrdiff_t all = std::count_if(d.z.begin(), d.z.end(), moves);
    const std::ptrdiff_t basic =
        std::count_if(b.basic.begin(), b.basic.end(), [&](Index l) { return moves(d.z[at(l)]); });
    if (all != basic + 1) {
        throw std::invalid_argument(
            fmt::format("reduced Hessian: the direction of label {} moves {} labels that are not "
                        "basic",
                        b.reduced[last], all - basic));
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
    add(b.reduced.back());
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

HVEN_CERT_NOINLINE double unit_body(double diagonal) {
    if (!(diagonal > 0.0) || !std::isfinite(diagonal)) {
        return 1.0;
    }
    int exponent = 0;
    (void)std::frexp(diagonal, &exponent);
    const int half = exponent >= 0 ? exponent / 2 : -((1 - exponent) / 2); // rounded down
    return std::scalbn(1.0, std::clamp(-half, -kMostUnitExponent, kMostUnitExponent));
}

HVEN_CERT_NOINLINE ColumnUnit in_units_body(const SparseColumns &a, Index label,
                                            std::span<double> z, std::span<double> h_z,
                                            std::span<double> h_z_error, std::span<double> y) {
    const Index n = a.cols();
    const double unit =
        unit_body(label >= n ? y[at(label - n)] : price(a, label, h_z[at(label)], y).value);
    if (unit == 1.0) {
        return {};
    }
    const auto exact = [&](double v) { // false for a NaN
        const double by = std::fabs(unit * v);
        return v == 0.0 || (by >= std::numeric_limits<double>::min() && by < kInf);
    };
    if (!std::all_of(z.begin(), z.end(), exact) || !std::all_of(h_z.begin(), h_z.end(), exact) ||
        !std::all_of(y.begin(), y.end(), [&](double v) { return std::isfinite(unit * v); })) {
        return {1.0, true};
    }
    for (const std::span<double> v : {z, h_z, y}) {
        for (double &t : v) {
            t = unit * t;
        }
    }
    for (double &e : h_z_error) {
        e = e == 0.0 ? 0.0 : mul_up(unit, e);
    }
    return {unit, false};
}

double norm(std::span<const double> v) {
    RunningNorm sum;
    for (const double t : v) {
        sum.add(std::fabs(t));
    }
    return sum.value();
}

// Gershgorin's discs: -H_BB has no eigenvalue above the largest sum. The diagonal is read exactly,
// and every addition is rounded up.
HVEN_CERT_NOINLINE double curvature_body(const ReducedBasis &b, const SymCsrView &h) {
    double largest = 0.0; // the bound is one of a magnitude
    for (const Index label : b.basic) {
        if (label >= h.n) {
            continue;
        }
        double sum = 0.0;
        for (Index p = h.outer[label]; p < h.outer[label + 1]; ++p) {
            if (b.is_basic[at(h.inner[p])] != 0) {
                const double v = h.values[p];
                if (!std::isfinite(v)) {
                    return kInf; // on the diagonal it could pass for curvature
                }
                sum = add_up(sum, h.inner[p] == label ? -v : std::fabs(v));
            }
        }
        largest = std::fmax(largest, defined_or_inf(sum));
    }
    return largest;
}

// Adds the magnitude to the sum and returns the norm.
double grow(ReducedColumnSums::Sum &sum, double v) {
    RunningNorm r(sum.squares, sum.exponent);
    r.add(std::fabs(v));
    sum = {r.sum(), r.exponent()};
    return r.value();
}

bool usable_sigma(double sigma) { return std::isfinite(sigma) && sigma > 0.0; }

// e_j from its terms: T and W are the norms of the t and w of the columns up to it.
double with_solution_errors(double first, double all_t, double all_w, double w, double t,
                            double g) {
    double e = add_up(first, mul_up(all_t, w));
    e = add_up(e, mul_up(all_w, t));
    return defined_or_inf(add_up(e, mul_up(mul_up(g, all_t), t)));
}

HVEN_CERT_NOINLINE ColumnError column_body(const ReducedBasis &b, const ReducedDirection &d,
                                           const DirectionResiduals &r, double sigma, double g,
                                           ReducedColumnSums &sums) {
    const double s = norm(r.entry_error);
    if (b.basic.empty()) {
        const double e = defined_or_inf(s);
        return {e, e, 0.0, 0.0};
    }
    if (!usable_sigma(sigma)) {
        return {};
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
    return {with_solution_errors(e, all_t, all_w, w, t, g), e, w, t};
}

double both_triangles(double size) { // rounding up would not leave 0
    return size == 0.0 ? 0.0 : defined_or_inf(mul_up(sqrt_up(2.0), size));
}

HVEN_CERT_NOINLINE double error_body(std::span<const ColumnError> columns) {
    RunningNorm size;
    for (const ColumnError &e : columns) {
        size.add(e.bound);
    }
    return both_triangles(size.value());
}

HVEN_CERT_NOINLINE double error_with_body(std::span<const ColumnError> columns,
                                          std::span<const double> t, double g) {
    RunningNorm size;
    RunningNorm all_t;
    RunningNorm all_w;
    for (std::size_t j = 0; j < columns.size(); ++j) {
        all_t.add(t[j]);
        all_w.add(columns[j].w);
        size.add(with_solution_errors(columns[j].first, all_t.value(), all_w.value(), columns[j].w,
                                      t[j], g));
    }
    return both_triangles(size.value());
}

HVEN_CERT_NOINLINE double solution_error_body(const BasisRows &b, std::span<const double> z,
                                              std::span<const double> a, double unit, double sigma,
                                              std::span<double> residual) {
    RunningNorm rho;
    ExactAccumulator sum;
    for (std::size_t k = 0; k < residual.size(); ++k) {
        sum.clear();
        sum.add_product({unit, a[k]});
        for (Index p = b.start[k]; p < b.start[k + 1]; ++p) {
            sum.add_product({b.value[at(p)], z[at(b.position[at(p)])]});
        }
        residual[k] = sum.value(); // to nearest; NaN if a factor is not finite
        // What is left can be too small for a double, and is not nothing then.
        rho.add(sum.sign() == ExactSign::kZero ? 0.0 : add_up(std::fabs(residual[k]), 0.0));
    }
    return usable_sigma(sigma) ? defined_or_inf(div_up(rho.value(), sigma)) : kInf;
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

CurvatureBound less_error(double shift, double error) {
    const double value = sub_dn(shift, error);
    const bool defined = std::isfinite(value) && value > 0.0;
    return {defined, defined ? value : 0.0};
}
HVEN_CERT_NOINLINE CurvatureBound less_error_body(double shift, double error) {
    return less_error(shift, error);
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
            out.shift = shift;
            out.bound = less_error(shift, error);
            return out;
        }
    }
    return out;
}

} // namespace

double reduced_unit(double diagonal) {
    if (!FpEnvGuard::supported()) {
        return 1.0;
    }
    const FpEnvGuard guard;
    return unit_body(diagonal);
}

ColumnUnit put_in_units(const SparseColumns &a, Index label, std::span<double> z,
                        std::span<double> h_z, std::span<double> h_z_error, std::span<double> y) {
    const Index n = a.cols();
    check_labels({&label, 1}, n + a.rows);
    check_size(z.size(), at(n + a.rows), "the direction");
    check_size(h_z.size(), at(n), "the Hessian product");
    check_size(h_z_error.size(), at(n), "the error of the Hessian product");
    check_size(y.size(), at(a.rows), "the second solution");
    if (!FpEnvGuard::supported()) {
        return {};
    }
    const FpEnvGuard guard;
    return in_units_body(a, label, z, h_z, h_z_error, y);
}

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

double basic_negative_curvature(const ReducedBasis &basis, SymCsrView h) {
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
        return kInf;
    }
    const FpEnvGuard guard;
    return curvature_body(basis, h);
}

void ReducedColumnSums::reset(Index rows) {
    y.assign(at(rows), {});
    z.assign(at(rows), {});
    t = {};
    w = {};
}

ColumnError reduced_column_error(const ReducedBasis &basis, const ReducedDirection &d,
                                 const DirectionResiduals &r, double sigma,
                                 double negative_curvature, ReducedColumnSums &sums) {
    check_basis(basis);
    check_direction(basis, d);
    check_residuals(basis, r);
    check_size(sums.y.size(), at(basis.a.rows), "the sums by row");
    check_size(sums.z.size(), at(basis.a.rows), "the sums by basic column");
    if (!FpEnvGuard::supported()) {
        return {};
    }
    const FpEnvGuard guard;
    return column_body(basis, d, r, sigma, negative_curvature, sums);
}

double reduced_error_bound(std::span<const ColumnError> columns) {
    if (!FpEnvGuard::supported()) {
        return kInf;
    }
    const FpEnvGuard guard;
    return error_body(columns);
}

double reduced_error_bound(std::span<const ColumnError> columns, std::span<const double> t,
                           double negative_curvature) {
    check_size(t.size(), columns.size(), "the bounds of the errors of the columns");
    if (!FpEnvGuard::supported()) {
        return kInf;
    }
    const FpEnvGuard guard;
    return error_with_body(columns, t, negative_curvature);
}

BasisRows basis_rows(const ReducedBasis &basis) {
    check_basis(basis);
    const SparseColumns &a = basis.a;
    const Index n = a.cols();
    BasisRows out;
    out.start.assign(at(a.rows) + 1, 0);
    const auto each = [&](const auto &entry) { // of B, column by column
        for (std::size_t k = 0; k < basis.basic.size(); ++k) {
            const Index label = basis.basic[k];
            if (label >= n) {
                entry(at(label - n), k, -1.0);
                continue;
            }
            for (Index t = a.start[at(label)]; t < a.start[at(label) + 1]; ++t) {
                entry(at(a.row[at(t)]), k, a.value[at(t)]);
            }
        }
    };
    each([&](std::size_t row, std::size_t, double) { ++out.start[row + 1]; });
    std::partial_sum(out.start.begin(), out.start.end(), out.start.begin());
    out.position.resize(at(out.start.back()));
    out.value.resize(at(out.start.back()));
    std::vector<Index> next(out.start.begin(), out.start.end() - 1);
    each([&](std::size_t row, std::size_t k, double v) {
        const std::size_t p = at(next[row]++);
        out.position[p] = static_cast<Index>(k);
        out.value[p] = v;
    });
    return out;
}

double solution_error_bound(const BasisRows &rows, std::span<const double> z,
                            std::span<const double> a, double unit, double sigma,
                            std::span<double> residual) {
    const std::size_t m = rows.start.empty() ? 0 : rows.start.size() - 1;
    check_size(z.size(), m, "the solution");
    check_size(a.size(), m, "the column by row");
    check_size(residual.size(), m, "the exact residual");
    if (!FpEnvGuard::supported()) {
        return kInf;
    }
    const FpEnvGuard guard;
    return solution_error_body(rows, z, a, unit, sigma, residual);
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

CurvatureBound shift_less_error(double shift, double error) {
    if (!FpEnvGuard::supported()) {
        return {};
    }
    const FpEnvGuard guard;
    return less_error_body(shift, error);
}

} // namespace hven::detail::cert

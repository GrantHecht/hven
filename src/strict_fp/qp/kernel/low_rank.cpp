// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// low_rank.cpp -- detail/qp/kernel/low_rank.h. A strict floating-point translation unit: each
// operation is one IEEE operation, in the written order.

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <limits>
#include <span>
#include <stdexcept>
#include <vector>

#include <fmt/format.h>

#include <hven/detail/qp/kernel/fp_outward.h>
#include <hven/detail/qp/kernel/low_rank.h>
#include <hven/detail/qp/walk/exact_sum.h>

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

constexpr double kNaN = std::numeric_limits<double>::quiet_NaN();

std::size_t at(Index i) { return static_cast<std::size_t>(i); }

void check_size(std::size_t size, Index expected, const char *what) {
    if (static_cast<Index>(size) != expected) {
        throw std::invalid_argument(
            fmt::format("low rank: {} has {} entries, expected {}", what, size, expected));
    }
}

bool valid_view(const LowRankView &view) {
    if (view.vars < 0 || view.p < 0 || view.q < 0) {
        throw std::invalid_argument(fmt::format("low rank: malformed view (vars {}, p {}, q {})",
                                                view.vars, view.p, view.q));
    }
    if (view.p > 0 && (view.theta == nullptr || (view.vars > 0 && view.u == nullptr))) {
        return false;
    }
    if (view.q > 0 && view.vars > 0 && view.v == nullptr) {
        return false;
    }
    return true;
}

HVEN_CERT_NOINLINE bool column_inner_product(const double *column, Index vars,
                                             std::span<const double> d,
                                             std::span<const Index> nonzero, bool every, double &s,
                                             double &e) {
    s = 0.0;
    const Index terms = every ? vars : static_cast<Index>(nonzero.size());
    if (terms == 0) {
        e = 0.0;
        return true;
    }
    double a = 0.0;
    if (every) {
        for (Index i = 0; i < vars; ++i) {
            const double prod = column[i] * d[at(i)];
            s = s + prod;
            a += std::fabs(column[i]) * std::fabs(d[at(i)]);
        }
    } else {
        for (const Index i : nonzero) {
            const double prod = column[i] * d[at(i)];
            s = s + prod;
            a += std::fabs(column[i]) * std::fabs(d[at(i)]);
        }
    }
    a = sum_hi(a, terms);
    e = add_up(mul_up(gamma_up(terms), a), eta_times(terms));
    return std::isfinite(s) && std::isfinite(e);
}

HVEN_CERT_NOINLINE bool column_largest(const double *column, Index vars, double &largest) {
    largest = 0.0;
    for (Index i = 0; i < vars; ++i) {
        const double a = std::fabs(column[i]);
        if (!std::isfinite(a)) {
            return false;
        }
        if (a > largest) {
            largest = a;
        }
    }
    return true;
}

HVEN_CERT_NOINLINE bool product_body(const LowRankView &view, std::span<const double> d,
                                     LowRankWork &work) {
    const Index vars = view.vars;
    Index count = 0;
    for (Index i = 0; i < vars; ++i) {
        if (d[at(i)] != 0.0) {
            work.nonzero[at(count)] = i;
            ++count;
        }
    }
    work.nonzero_count = count;
    const bool every = count == vars;
    const std::span<const Index> nonzero =
        every ? std::span<const Index>() : std::span<const Index>(work.nonzero.data(), at(count));
    for (Index k = 0; k < view.p; ++k) {
        const double *const column = vars > 0 ? view.u + k * vars : nullptr;
        double s = 0.0;
        double e = 0.0;
        if (!column_inner_product(column, vars, d, nonzero, every, s, e)) {
            return false;
        }
        const double theta = view.theta[k];
        const double t = theta * s;
        const double weighted = add_up(
            mul_up(theta, e),
            add_up(mul_up(mul_up(gamma_up(1), theta), add_up(std::fabs(s), e)), eta_times(1)));
        if (!std::isfinite(t) || !std::isfinite(weighted)) {
            return false;
        }
        work.t_u[at(k)] = t;
        work.f_u[at(k)] = weighted;
    }
    for (Index j = 0; j < view.q; ++j) {
        const double *const column = vars > 0 ? view.v + j * vars : nullptr;
        double s = 0.0;
        double e = 0.0;
        if (!column_inner_product(column, vars, d, nonzero, every, s, e)) {
            return false;
        }
        work.t_v[at(j)] = s;
        work.e_v[at(j)] = e;
    }
    low_rank_rows(view, work);
    return true;
}

HVEN_CERT_NOINLINE bool entry_bound_body(const LowRankView &view, double &bound) {
    const Index vars = view.vars;
    double total = 0.0;
    for (Index k = 0; k < view.p; ++k) {
        const double theta = view.theta[k];
        if (!std::isfinite(theta) || !(theta > 0.0)) {
            bound = kNaN;
            return false;
        }
        const double *const column = vars > 0 ? view.u + k * vars : nullptr;
        double largest = 0.0;
        if (!column_largest(column, vars, largest)) {
            bound = kNaN;
            return false;
        }
        total = add_up(total, mul_up(theta, mul_up(largest, largest)));
    }
    for (Index j = 0; j < view.q; ++j) {
        const double *const column = vars > 0 ? view.v + j * vars : nullptr;
        double largest = 0.0;
        if (!column_largest(column, vars, largest)) {
            bound = kNaN;
            return false;
        }
        total = add_up(total, mul_up(largest, largest));
    }
    bound = total;
    return true;
}

} // namespace

void LowRankParts::prepare(const LowRankView &view) {
    if (low_rank_empty(view)) {
        return;
    }
    u.resize(at(view.p));
    v.resize(at(view.q));
    for (std::vector<double> &column : u) {
        if (column.capacity() < kLowRankPartCapacity) {
            column.reserve(kLowRankPartCapacity);
        }
    }
    for (std::vector<double> &column : v) {
        if (column.capacity() < kLowRankPartCapacity) {
            column.reserve(kLowRankPartCapacity);
        }
    }
}

void LowRankWork::prepare(const LowRankView &view) {
    if (low_rank_empty(view)) {
        return;
    }
    t_u.resize(at(view.p));
    f_u.resize(at(view.p));
    t_v.resize(at(view.q));
    e_v.resize(at(view.q));
    row_sum.resize(at(view.vars));
    row_magnitude.resize(at(view.vars));
    row_error.resize(at(view.vars));
    nonzero.resize(at(view.vars));
    nonzero_count = 0;
}

bool low_rank_product(const LowRankView &view, std::span<const double> d, LowRankWork &work) {
    if (!valid_view(view)) {
        return false;
    }
    if (static_cast<Index>(d.size()) < view.vars) {
        throw std::invalid_argument(
            fmt::format("low rank: a product with {} entries for vars = {}", d.size(), view.vars));
    }
    if (low_rank_empty(view)) {
        return FpEnvGuard::supported();
    }
    check_size(work.t_u.size(), view.p, "t_u");
    check_size(work.f_u.size(), view.p, "f_u");
    check_size(work.t_v.size(), view.q, "t_v");
    check_size(work.e_v.size(), view.q, "e_v");
    check_size(work.row_sum.size(), view.vars, "row_sum");
    check_size(work.row_magnitude.size(), view.vars, "row_magnitude");
    check_size(work.row_error.size(), view.vars, "row_error");
    check_size(work.nonzero.size(), view.vars, "nonzero");
    if (!FpEnvGuard::supported()) {
        return false;
    }
    const FpEnvGuard guard;
    return product_body(view, d, work);
}

bool low_rank_exact_parts(const LowRankView &view, std::span<const double> x, LowRankParts &parts) {
    parts.short_of_zero = false;
    if (!valid_view(view)) {
        return false;
    }
    if (static_cast<Index>(x.size()) < view.vars) {
        throw std::invalid_argument(fmt::format(
            "low rank: {} entries for an inner product of vars = {}", x.size(), view.vars));
    }
    if (parts.u.size() != at(view.p) || parts.v.size() != at(view.q)) {
        parts.prepare(view);
    }
    const Index vars = view.vars;
    bool any_short = false;
    for (Index k = 0; k < view.p; ++k) {
        ExactAccumulator sum;
        set_inner_product(sum, vars > 0 ? view.u + k * vars : nullptr, x.data(), vars);
        const ExactPartsResult result = exact_parts(sum, parts.u[at(k)]);
        if (result == ExactPartsResult::kRefused) {
            return false;
        }
        any_short = any_short || result == ExactPartsResult::kShort;
    }
    for (Index j = 0; j < view.q; ++j) {
        ExactAccumulator sum;
        set_inner_product(sum, vars > 0 ? view.v + j * vars : nullptr, x.data(), vars);
        const ExactPartsResult result = exact_parts(sum, parts.v[at(j)]);
        if (result == ExactPartsResult::kRefused) {
            return false;
        }
        any_short = any_short || result == ExactPartsResult::kShort;
    }
    if (any_short) {
        parts.short_of_zero = true;
        return false;
    }
    return true;
}

void low_rank_add_quadratic(ExactAccumulator &sum, const LowRankView &view, const LowRankParts &x,
                            const LowRankParts &y, bool negate, int factor) {
    for (Index k = 0; k < view.p; ++k) {
        const double theta = view.theta[k];
        for (const double a : x.u[at(k)]) {
            for (const double b : y.u[at(k)]) {
                for (int f = 0; f < factor; ++f) {
                    sum.add_product({theta, a, b}, negate);
                }
            }
        }
    }
    for (Index j = 0; j < view.q; ++j) {
        for (const double a : x.v[at(j)]) {
            for (const double b : y.v[at(j)]) {
                for (int f = 0; f < factor; ++f) {
                    sum.add_product({a, b}, !negate);
                }
            }
        }
    }
}

void low_rank_add_entry(ExactAccumulator &sum, const LowRankView &view, Index j,
                        const LowRankParts &x, bool negate, int factor) {
    if (j < 0) {
        throw std::invalid_argument(fmt::format("low rank: entry {}", j));
    }
    if (j >= view.vars) {
        return;
    }
    const Index vars = view.vars;
    for (Index k = 0; k < view.p; ++k) {
        const double entry = view.u[at(j + k * vars)];
        if (entry == 0.0) {
            continue;
        }
        const double theta = view.theta[k];
        for (const double a : x.u[at(k)]) {
            for (int f = 0; f < factor; ++f) {
                sum.add_product({entry, theta, a}, negate);
            }
        }
    }
    for (Index l = 0; l < view.q; ++l) {
        const double entry = view.v[at(j + l * vars)];
        if (entry == 0.0) {
            continue;
        }
        for (const double a : x.v[at(l)]) {
            for (int f = 0; f < factor; ++f) {
                sum.add_product({entry, a}, !negate);
            }
        }
    }
}

void low_rank_rows(const LowRankView &view, LowRankWork &work) {
    const Index vars = view.vars;
    for (Index i = 0; i < vars; ++i) {
        work.row_sum[at(i)] = 0.0;
        work.row_magnitude[at(i)] = 0.0;
        work.row_error[at(i)] = 0.0;
    }
    // Each row_sum entry is a plain sum of at most p + q terms and each row_error entry a plain
    // sum of as many rounded products |u_ik| f_u[k] or |v_ik| e_v[k]. sum_hi bounds a sum of n
    // numbers >= 0, each perhaps one rounded product, added in rounding to nearest in any order
    // in which a term passes at most n - 1 sums. In s no term passes more roundings than the row
    // has terms, so gamma_up(r) and gamma_up(r + 1) hold.
    for (Index k = 0; k < view.p; ++k) {
        const double *const column = vars > 0 ? view.u + k * vars : nullptr;
        const double t = work.t_u[at(k)];
        const double magnitude = std::fabs(t);
        const double f = work.f_u[at(k)];
        for (Index i = 0; i < vars; ++i) {
            const double entry = column[i];
            const double abs = std::fabs(entry);
            work.row_sum[at(i)] = work.row_sum[at(i)] + entry * t;
            work.row_magnitude[at(i)] = work.row_magnitude[at(i)] + abs * magnitude;
            work.row_error[at(i)] = work.row_error[at(i)] + abs * f;
        }
    }
    for (Index k = 0; k < view.q; ++k) {
        const double *const column = vars > 0 ? view.v + k * vars : nullptr;
        const double t = work.t_v[at(k)];
        const double magnitude = std::fabs(t);
        const double e = work.e_v[at(k)];
        for (Index i = 0; i < vars; ++i) {
            const double entry = column[i];
            const double abs = std::fabs(entry);
            work.row_sum[at(i)] = work.row_sum[at(i)] - entry * t;
            work.row_magnitude[at(i)] = work.row_magnitude[at(i)] + abs * magnitude;
            work.row_error[at(i)] = work.row_error[at(i)] + abs * e;
        }
    }
}

double low_rank_active_entries(const LowRankView &view, std::span<const double> x) {
    if (static_cast<Index>(x.size()) < view.vars) {
        throw std::invalid_argument(fmt::format(
            "low rank: {} entries for active entries of vars = {}", x.size(), view.vars));
    }
    double total = 0.0;
    const Index vars = view.vars;
    for (Index k = 0; k < view.p; ++k) {
        const double *const column = vars > 0 ? view.u + k * vars : nullptr;
        double sum = 0.0;
        for (Index i = 0; i < vars; ++i) {
            if (x[at(i)] != 0.0) {
                sum += std::fabs(column[i]);
            }
        }
        total += view.theta[k] * (sum * sum);
    }
    for (Index j = 0; j < view.q; ++j) {
        const double *const column = vars > 0 ? view.v + j * vars : nullptr;
        double sum = 0.0;
        for (Index i = 0; i < vars; ++i) {
            if (x[at(i)] != 0.0) {
                sum += std::fabs(column[i]);
            }
        }
        total += sum * sum;
    }
    return total;
}

bool low_rank_entry_bound(const LowRankView &view, double &bound) {
    bound = kNaN;
    if (!valid_view(view)) {
        return false;
    }
    if (!FpEnvGuard::supported()) {
        return false;
    }
    const FpEnvGuard guard;
    return entry_bound_body(view, bound);
}

} // namespace hven::detail::cert

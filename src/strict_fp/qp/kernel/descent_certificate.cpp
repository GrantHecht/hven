// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

#include <cmath>
#include <cstddef>
#include <limits>
#include <span>
#include <stdexcept>
#include <vector>

#include <fmt/format.h>

#include <hven/detail/qp/kernel/descent_certificate.h>
#include <hven/detail/qp/kernel/fp_outward.h>
#include <hven/detail/qp/kernel/low_rank.h>
#include <hven/detail/qp/walk/exact_sum.h>

// Every bound below is a chain of single IEEE operations whose direction the formula fixes, and
// the step x + alpha d is a product followed by a sum; a reassociation, contraction (fused
// multiply-add) or reciprocal rewrite would void them. The build compiles this TU strict
// (src/CMakeLists.txt, as rank_certificate.cpp) and the pragmas hold it strict in every target
// that carries it. Each public entry point runs its arithmetic in a noinline body called inside an
// FpEnvGuard scope, so no floating-point operation can be scheduled outside the guard.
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

constexpr double kInf = std::numeric_limits<double>::infinity();
constexpr double kNaN = std::numeric_limits<double>::quiet_NaN();

void check_size(std::size_t got, Index want, const char *what) {
    if (static_cast<Index>(got) != want) {
        throw std::invalid_argument(
            fmt::format("descent certificate: {} has {} entries, expected {}", what, got, want));
    }
}

Index nnz_of(const SymCsrView &h) { return (h.n == 0 || h.outer == nullptr) ? 0 : h.outer[h.n]; }

bool finite_span(std::span<const double> v) {
    for (double x : v) {
        if (!std::isfinite(x)) {
            return false;
        }
    }
    return true;
}

bool finite_values(const SymCsrView &h) {
    const Index nnz = nnz_of(h);
    for (Index p = 0; p < nnz; ++p) {
        if (!std::isfinite(h.values[p])) {
            return false;
        }
    }
    const LowRankView &lr = h.low_rank;
    for (Index k = 0; k < lr.p; ++k) {
        if (!std::isfinite(lr.theta[k]) || !(lr.theta[k] > 0.0)) {
            return false;
        }
        for (Index i = 0; i < lr.vars; ++i) {
            if (!std::isfinite(lr.u[i + k * lr.vars])) {
                return false;
            }
        }
    }
    for (Index j = 0; j < lr.q; ++j) {
        for (Index i = 0; i < lr.vars; ++i) {
            if (!std::isfinite(lr.v[i + j * lr.vars])) {
                return false;
            }
        }
    }
    return true;
}

// ---- H: entry bound and symmetry ------------------------------------------------------------

HVEN_CERT_NOINLINE bool entry_bound_body(const SymCsrView &h, double &h_max) {
    h_max = kNaN;
    double hm = 0.0;
    for (Index j = 0; j < h.n; ++j) {
        for (Index p = h.outer[j]; p < h.outer[j + 1]; ++p) {
            const double v = h.values[p];
            if (p > h.outer[j] && !(h.inner[p - 1] < h.inner[p])) {
                return false; // unsorted or duplicate column index
            }
            const double a = std::fabs(v);
            if (a > hm) {
                hm = a;
            }
        }
    }
    // Symmetry: every stored (j, k) has a stored (k, j) of the same value (binary search in the
    // sorted row k). Equal entry counts in both directions follow from the one-to-one matching.
    for (Index j = 0; j < h.n; ++j) {
        for (Index p = h.outer[j]; p < h.outer[j + 1]; ++p) {
            const Index k = h.inner[p];
            Index lo = h.outer[k];
            Index hi = h.outer[k + 1];
            while (lo < hi) {
                const Index mid = lo + (hi - lo) / 2;
                if (h.inner[mid] < j) {
                    lo = mid + 1;
                } else {
                    hi = mid;
                }
            }
            if (lo == h.outer[k + 1] || h.inner[lo] != j || !(h.values[lo] == h.values[p])) {
                return false;
            }
        }
    }
    if (!low_rank_empty(h.low_rank)) {
        double low = 0.0;
        if (!low_rank_entry_bound(h.low_rank, low)) {
            return false;
        }
        hm = add_up(hm, low);
    }
    h_max = hm;
    return true;
}

// ---- the rounded step ----------------------------------------------------------------------

HVEN_CERT_NOINLINE bool step_body(std::span<const double> x, double alpha,
                                  std::span<const double> d, std::span<const double> lower,
                                  std::span<const double> upper, std::span<const Snap> snaps,
                                  const std::vector<Index> &snap_of, std::span<double> x_plus) {
    if (!std::isfinite(alpha) || !(alpha >= 0.0)) {
        return false;
    }
    const auto n = static_cast<Index>(x.size());
    for (Index j = 0; j < n; ++j) {
        const double l = lower[j];
        const double u = upper[j];
        if (std::isnan(l) || std::isnan(u) || l > u || l == kInf || u == -kInf) {
            return false;
        }
        if (!std::isfinite(x[j]) || !std::isfinite(d[j])) {
            return false;
        }
    }
    for (const Snap &sn : snaps) {
        const double b = sn.bound;
        if (!std::isfinite(b) || !(b == lower[sn.j] || b == upper[sn.j])) {
            return false;
        }
    }
    for (Index j = 0; j < n; ++j) {
        const Index si = snap_of[static_cast<std::size_t>(j)];
        if (si < 0 && d[j] == 0.0) {
            x_plus[j] = x[j];
            continue;
        }
        // Two separate round-to-nearest operations (never one fused multiply-add).
        const double t = alpha * d[j];
        const double s = x[j] + t;
        if (!std::isfinite(t) || !std::isfinite(s)) {
            return false;
        }
        double xp = s;
        if (si >= 0) {
            xp = snaps[static_cast<std::size_t>(si)].bound;
        } else {
            if (xp < lower[j]) {
                xp = lower[j];
            }
            if (xp > upper[j]) {
                xp = upper[j];
            }
        }
        x_plus[j] = xp;
    }
    return true;
}

// ---- the gradient and the curvature product ------------------------------------------------

HVEN_CERT_NOINLINE bool gradient_body(const SymCsrView &h, std::span<const double> g,
                                      std::span<const double> x, std::span<double> g_hat,
                                      std::span<double> eps_g, LowRankWork &work) {
    if (!finite_span(g) || !finite_span(x)) {
        return false;
    }
    const LowRankView &lr = h.low_rank;
    const bool has_low = !low_rank_empty(lr);
    if (has_low && !low_rank_product(lr, x, work)) {
        return false;
    }
    for (Index j = 0; j < h.n; ++j) {
        Index r = h.outer[j + 1] - h.outer[j];
        double s = 0.0;
        s = s + g[j];
        double a = 0.0; // plain sum of |H_j.| |x|
        for (Index p = h.outer[j]; p < h.outer[j + 1]; ++p) {
            const double hv = h.values[p];
            const double xv = x[h.inner[p]];
            const double prod = hv * xv;
            s = s + prod;
            a += std::fabs(hv) * std::fabs(xv);
        }
        // The low-rank terms form a sum of their own (low_rank_rows), added last to the plain sum;
        // its rounding and the inner-product errors are added to the row bound upward (triangle
        // inequality).
        double low_error = 0.0;
        if (has_low && j < lr.vars) {
            const auto row = static_cast<std::size_t>(j);
            s = s + work.row_sum[row];
            a += work.row_magnitude[row];
            low_error = sum_hi(work.row_error[row], lr.p + lr.q);
            r += lr.p + lr.q;
        }
        a = sum_hi(a, r);
        double e = add_up(mul_up(gamma_up(r + 1), add_up(std::fabs(g[j]), a)), eta_times(r));
        if (has_low && j < lr.vars) {
            e = add_up(e, low_error);
        }
        if (!std::isfinite(s) || !std::isfinite(e)) {
            return false;
        }
        g_hat[j] = s;
        eps_g[j] = e;
    }
    return true;
}

HVEN_CERT_NOINLINE bool product_body(const SymCsrView &h, std::span<const double> d,
                                     std::span<double> h_d, std::span<double> eps_h,
                                     LowRankWork &work) {
    if (!finite_span(d)) {
        return false;
    }
    const LowRankView &lr = h.low_rank;
    const bool has_low = !low_rank_empty(lr);
    if (has_low && !low_rank_product(lr, d, work)) {
        return false;
    }
    for (Index j = 0; j < h.n; ++j) {
        Index r = h.outer[j + 1] - h.outer[j];
        double s = 0.0;
        double a = 0.0; // plain sum of |H_j.| |d|
        for (Index p = h.outer[j]; p < h.outer[j + 1]; ++p) {
            const double hv = h.values[p];
            const double dv = d[h.inner[p]];
            const double prod = hv * dv;
            s = s + prod;
            a += std::fabs(hv) * std::fabs(dv);
        }
        double low_error = 0.0;
        if (has_low && j < lr.vars) {
            const auto row = static_cast<std::size_t>(j);
            s = s + work.row_sum[row];
            a += work.row_magnitude[row];
            low_error = sum_hi(work.row_error[row], lr.p + lr.q);
            r += lr.p + lr.q;
        }
        a = sum_hi(a, r);
        double e = add_up(mul_up(gamma_up(r), a), eta_times(r));
        if (has_low && j < lr.vars) {
            e = add_up(e, low_error);
        }
        if (!std::isfinite(s) || !std::isfinite(e)) {
            return false;
        }
        h_d[j] = s;
        eps_h[j] = e;
    }
    return true;
}

HVEN_CERT_NOINLINE ObjectiveRange objective_body(std::span<const double> c,
                                                 std::span<const double> g_hat,
                                                 std::span<const double> eps_g,
                                                 std::span<const double> x) {
    constexpr ObjectiveRange kUnknown{-std::numeric_limits<double>::infinity(),
                                      std::numeric_limits<double>::infinity()};
    if (!finite_span(c) || !finite_span(g_hat) || !finite_span(eps_g) || !finite_span(x)) {
        return kUnknown;
    }
    double lo = 0.0;
    double hi = 0.0;
    for (std::size_t j = 0; j < x.size(); ++j) {
        if (eps_g[j] < 0.0) {
            return kUnknown;
        }
        if (x[j] == 0.0) {
            continue;
        }
        const double low = add_dn(c[j], sub_dn(g_hat[j], eps_g[j]));
        const double high = add_up(c[j], add_up(g_hat[j], eps_g[j]));
        lo = add_dn(lo, mul_dn(x[j], x[j] > 0.0 ? low : high));
        hi = add_up(hi, mul_up(x[j], x[j] > 0.0 ? high : low));
    }
    lo = mul_dn(0.5, lo);
    hi = mul_up(0.5, hi);
    return {lo, hi}; // an end can only be infinite away from the other one
}

// ---- the line model ------------------------------------------------------------------------

LineModel invalid_model() { return {kNaN, kNaN, kNaN, kNaN, kNaN, false}; }

// ---- exact sums ----------------------------------------------------------------------------

/// The sum rounded to nearest, and the smallest interval with double ends that holds it.
struct Enclosure {
    double lo;
    double value;
    double hi;
};
Enclosure enclose(ExactAccumulator &sum) {
    const double v = sum.value();
    if (!std::isfinite(v)) {
        return {kNaN, kNaN, kNaN};
    }
    sum.add_product({v}, true); // what the rounding left out
    const ExactSign rest = sum.sign();
    return {rest == ExactSign::kNegative ? pred(v) : v, v,
            rest == ExactSign::kPositive ? succ(v) : v};
}

HVEN_CERT_NOINLINE LineModel exact_line_body(const SymCsrView &h, std::span<const double> c,
                                             std::span<const double> x, std::span<const double> d,
                                             LowRankParts &parts_x, LowRankParts &parts_d) {
    if (!finite_span(c) || !finite_span(x) || !finite_span(d)) {
        return invalid_model();
    }
    const LowRankView &lr = h.low_rank;
    if (!low_rank_empty(lr)) {
        if (!low_rank_exact_parts(lr, x, parts_x) || !low_rank_exact_parts(lr, d, parts_d)) {
            return invalid_model();
        }
    }
    ExactAccumulator gamma;
    ExactAccumulator kappa;
    for (Index j = 0; j < h.n; ++j) {
        gamma.add_product({c[j], d[j]});
        for (Index p = h.outer[j]; p < h.outer[j + 1]; ++p) {
            const double v = h.values[p];
            gamma.add_product({x[j], v, d[h.inner[p]]});
            kappa.add_product({d[j], v, d[h.inner[p]]});
        }
    }
    if (!low_rank_empty(lr)) {
        low_rank_add_quadratic(gamma, lr, parts_x, parts_d);
        low_rank_add_quadratic(kappa, lr, parts_d, parts_d);
    }
    const Enclosure g = enclose(gamma);
    const Enclosure k = enclose(kappa);
    if (!std::isfinite(g.hi) || !std::isfinite(k.lo) || !std::isfinite(k.hi)) {
        return invalid_model();
    }
    return {g.value, g.hi, k.value, k.lo, k.hi, true};
}

HVEN_CERT_NOINLINE ObjectiveChange change_body(const SymCsrView &h, std::span<const double> c,
                                               std::span<const double> x,
                                               std::span<const double> x_plus,
                                               LowRankParts &parts_x, LowRankParts &parts_plus) {
    constexpr ObjectiveChange kNoAnswer{false, false, kNaN};
    if (!finite_span(c) || !finite_span(x) || !finite_span(x_plus)) {
        return kNoAnswer;
    }
    const LowRankView &lr = h.low_rank;
    if (!low_rank_empty(lr)) {
        if (!low_rank_exact_parts(lr, x, parts_x) ||
            !low_rank_exact_parts(lr, x_plus, parts_plus)) {
            return kNoAnswer;
        }
    }
    ExactAccumulator twice; // H is finite (CheckedHessian)
    for (Index j = 0; j < h.n; ++j) {
        twice.add_product({2.0, c[j], x_plus[j]});
        twice.add_product({2.0, c[j], x[j]}, true);
        for (Index p = h.outer[j]; p < h.outer[j + 1]; ++p) {
            const Index k = h.inner[p];
            twice.add_product({x_plus[j], h.values[p], x_plus[k]});
            twice.add_product({x[j], h.values[p], x[k]}, true);
        }
    }
    if (!low_rank_empty(lr)) {
        low_rank_add_quadratic(twice, lr, parts_plus, parts_plus);
        low_rank_add_quadratic(twice, lr, parts_x, parts_x, true);
    }
    const bool falls = twice.sign() == ExactSign::kNegative;
    const Enclosure e = enclose(twice);
    if (!std::isfinite(e.value) || !std::isfinite(e.hi)) {
        return kNoAnswer;
    }
    // Half of a double is one, unless it is subnormal: then the next one up.
    const double half = 0.5 * e.hi;
    return {true, falls, 2.0 * half < e.hi ? succ(half) : half};
}

} // namespace

CheckedHessian::CheckedHessian(SymCsrView h) : h_(h) {
    check_csr(h_);
    if (FpEnvGuard::supported()) {
        const FpEnvGuard guard;
        values_finite_ = finite_values(h_);
    }
    const LowRankView &lr = h_.low_rank;
    terms_fit_ = h_.n < kMaxCertTerms && lr.vars < kMaxCertTerms && lr.p < kMaxCertTerms &&
                 lr.q < kMaxCertTerms && lr.p + lr.q < kMaxCertTerms;
    const Index extra = lr.p + lr.q;
    for (Index j = 0; terms_fit_ && j < h_.n; ++j) {
        terms_fit_ = h_.outer[j + 1] - h_.outer[j] < kMaxCertTerms - extra;
    }
}

const SymCsrView &CheckedHessian::view() const noexcept { return h_; }
bool CheckedHessian::values_finite() const noexcept { return values_finite_; }
bool CheckedHessian::terms_fit() const noexcept { return terms_fit_; }

void check_csr(const SymCsrView &h) {
    if (h.n < 0 || (h.outer == nullptr && h.n > 0)) {
        throw std::invalid_argument(
            fmt::format("descent certificate: malformed H view (n {})", h.n));
    }
    const LowRankView &lr = h.low_rank;
    if (lr.vars < 0 || lr.p < 0 || lr.q < 0) {
        throw std::invalid_argument(
            fmt::format("descent certificate: malformed H low-rank view (vars {}, p {}, q {})",
                        lr.vars, lr.p, lr.q));
    }
    if (lr.vars > h.n) {
        throw std::invalid_argument(fmt::format(
            "descent certificate: H low-rank part acts on {} variables, more than its order {}",
            lr.vars, h.n));
    }
    if (lr.p > 0 && (lr.theta == nullptr || (lr.vars > 0 && lr.u == nullptr))) {
        throw std::invalid_argument(fmt::format(
            "descent certificate: H low-rank part has {} columns but no u or theta array", lr.p));
    }
    if (lr.q > 0 && lr.vars > 0 && lr.v == nullptr) {
        throw std::invalid_argument(fmt::format(
            "descent certificate: H low-rank part has {} columns but no v array", lr.q));
    }
    if (h.n == 0 && h.outer == nullptr) {
        return;
    }
    if (h.outer[0] != 0) {
        throw std::invalid_argument(
            fmt::format("descent certificate: H outer[0] is {}, expected 0", h.outer[0]));
    }
    for (Index j = 0; j < h.n; ++j) {
        if (h.outer[j + 1] < h.outer[j]) {
            throw std::invalid_argument(
                fmt::format("descent certificate: H outer is decreasing at row {} ({} then {})", j,
                            h.outer[j], h.outer[j + 1]));
        }
    }
    const Index nnz = h.outer[h.n];
    if (nnz > 0 && (h.inner == nullptr || h.values == nullptr)) {
        throw std::invalid_argument(
            fmt::format("descent certificate: H has {} entries but no index or value array", nnz));
    }
    for (Index p = 0; p < nnz; ++p) {
        if (h.inner[p] < 0 || h.inner[p] >= h.n) {
            throw std::invalid_argument(
                fmt::format("descent certificate: H entry {} has column {}, outside [0, {})", p,
                            h.inner[p], h.n));
        }
    }
}

bool hessian_entry_bound(const CheckedHessian &h, double &h_max) {
    h_max = kNaN;
    if (!h.values_finite() || !FpEnvGuard::supported()) {
        return false;
    }
    const FpEnvGuard guard;
    return entry_bound_body(h.view(), h_max);
}

bool rounded_step(std::span<const double> x, double alpha, std::span<const double> d,
                  std::span<const double> lower, std::span<const double> upper,
                  std::span<const Snap> snaps, std::span<double> x_plus) {
    const auto n = static_cast<Index>(x.size());
    check_size(d.size(), n, "d");
    check_size(lower.size(), n, "lower");
    check_size(upper.size(), n, "upper");
    check_size(x_plus.size(), n, "x_plus");
    std::vector<Index> snap_of(static_cast<std::size_t>(n), -1);
    for (std::size_t i = 0; i < snaps.size(); ++i) {
        const Index j = snaps[i].j;
        if (j < 0 || j >= n) {
            throw std::invalid_argument(fmt::format(
                "descent certificate: snap {} names coordinate {}, outside [0, {})", i, j, n));
        }
        if (snap_of[static_cast<std::size_t>(j)] >= 0) {
            throw std::invalid_argument(
                fmt::format("descent certificate: coordinate {} is snapped twice", j));
        }
        snap_of[static_cast<std::size_t>(j)] = static_cast<Index>(i);
    }
    if (!FpEnvGuard::supported()) {
        return false;
    }
    const FpEnvGuard guard;
    return step_body(x, alpha, d, lower, upper, snaps, snap_of, x_plus);
}

bool gradient_with_bound(const CheckedHessian &h, std::span<const double> g,
                         std::span<const double> x, std::span<double> g_hat,
                         std::span<double> eps_g) {
    const SymCsrView &view = h.view();
    check_size(g.size(), view.n, "g");
    check_size(x.size(), view.n, "x");
    check_size(g_hat.size(), view.n, "g_hat");
    check_size(eps_g.size(), view.n, "eps_g");
    if (!h.values_finite() || !h.terms_fit() || !FpEnvGuard::supported()) {
        return false;
    }
    LowRankWork work;
    if (!low_rank_empty(view.low_rank)) {
        work.prepare(view.low_rank);
    }
    const FpEnvGuard guard;
    return gradient_body(view, g, x, g_hat, eps_g, work);
}

ObjectiveRange objective_bounds(std::span<const double> c, std::span<const double> g_hat,
                                std::span<const double> eps_g, std::span<const double> x) {
    const auto n = static_cast<Index>(x.size());
    check_size(c.size(), n, "c");
    check_size(g_hat.size(), n, "g_hat");
    check_size(eps_g.size(), n, "eps_g");
    if (!FpEnvGuard::supported()) {
        return {-std::numeric_limits<double>::infinity(), std::numeric_limits<double>::infinity()};
    }
    const FpEnvGuard guard;
    return objective_body(c, g_hat, eps_g, x);
}

bool hessian_product_with_bound(const CheckedHessian &h, std::span<const double> d,
                                std::span<double> h_d, std::span<double> eps_h) {
    const SymCsrView &view = h.view();
    check_size(d.size(), view.n, "d");
    check_size(h_d.size(), view.n, "h_d");
    check_size(eps_h.size(), view.n, "eps_h");
    if (!h.values_finite() || !h.terms_fit() || !FpEnvGuard::supported()) {
        return false;
    }
    LowRankWork work;
    if (!low_rank_empty(view.low_rank)) {
        work.prepare(view.low_rank);
    }
    const FpEnvGuard guard;
    return product_body(view, d, h_d, eps_h, work);
}

LineModel exact_line_model(const CheckedHessian &h, std::span<const double> c,
                           std::span<const double> x, std::span<const double> d) {
    const SymCsrView &view = h.view();
    check_size(c.size(), view.n, "c");
    check_size(x.size(), view.n, "x");
    check_size(d.size(), view.n, "d");
    if (!h.values_finite() || !FpEnvGuard::supported()) {
        return invalid_model();
    }
    LowRankParts parts_x;
    LowRankParts parts_d;
    if (!low_rank_empty(view.low_rank)) {
        parts_x.prepare(view.low_rank);
        parts_d.prepare(view.low_rank);
    }
    const FpEnvGuard guard;
    return exact_line_body(view, c, x, d, parts_x, parts_d);
}

ObjectiveChange exact_change(const CheckedHessian &h, std::span<const double> c,
                             std::span<const double> x, std::span<const double> x_plus) {
    const SymCsrView &view = h.view();
    check_size(c.size(), view.n, "c");
    check_size(x.size(), view.n, "x");
    check_size(x_plus.size(), view.n, "x_plus");
    if (!h.values_finite() || !FpEnvGuard::supported()) {
        return {false, false, kNaN};
    }
    LowRankParts parts_x;
    LowRankParts parts_plus;
    if (!low_rank_empty(view.low_rank)) {
        parts_x.prepare(view.low_rank);
        parts_plus.prepare(view.low_rank);
    }
    const FpEnvGuard guard;
    return change_body(view, c, x, x_plus, parts_x, parts_plus);
}

} // namespace hven::detail::cert

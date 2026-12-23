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

void check_csr(const SymCsrView &h) {
    if (h.n < 0 || (h.outer == nullptr && h.n > 0)) {
        throw std::invalid_argument(
            fmt::format("descent certificate: malformed H view (n {})", h.n));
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

Index nnz_of(const SymCsrView &h) { return (h.n == 0 || h.outer == nullptr) ? 0 : h.outer[h.n]; }

bool finite_span(std::span<const double> v) {
    for (double x : v) {
        if (!std::isfinite(x)) {
            return false;
        }
    }
    return true;
}

bool finite_nonneg_span(std::span<const double> v) {
    for (double x : v) {
        if (!(std::isfinite(x) && x >= 0.0)) {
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
    return true;
}

// ---- H: entry bound and symmetry ------------------------------------------------------------

HVEN_CERT_NOINLINE bool entry_bound_body(const SymCsrView &h, double &h_max) {
    h_max = kNaN;
    double hm = 0.0;
    for (Index j = 0; j < h.n; ++j) {
        for (Index p = h.outer[j]; p < h.outer[j + 1]; ++p) {
            const double v = h.values[p];
            if (!std::isfinite(v)) {
                return false;
            }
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
    h_max = hm;
    return true;
}

// ---- the rounded step ----------------------------------------------------------------------

/// The deviation bound of one coordinate: ((u *up (|s| +up |t|)) +up eta) +up c.
double axpy_delta(double xp, double s, double t) {
    const double c = (xp == s) ? 0.0 : succ(std::fabs(xp - s));
    return add_up(add_up(mul_up(kUnitRoundoff, add_up(std::fabs(s), std::fabs(t))), kEtaSubnormal),
                  c);
}

HVEN_CERT_NOINLINE bool axpy_body(std::span<const double> x, double alpha,
                                  std::span<const double> d, std::span<const double> lower,
                                  std::span<const double> upper, std::span<const Snap> snaps,
                                  const std::vector<Index> &snap_of, std::span<double> x_plus,
                                  std::span<double> delta_hi) {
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
            delta_hi[j] = 0.0;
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
        const double dh = axpy_delta(xp, s, t);
        if (!std::isfinite(dh)) {
            return false;
        }
        x_plus[j] = xp;
        delta_hi[j] = dh;
    }
    return true;
}

// ---- the gradient and the curvature product ------------------------------------------------

HVEN_CERT_NOINLINE bool gradient_body(const SymCsrView &h, std::span<const double> g,
                                      std::span<const double> x, std::span<double> g_hat,
                                      std::span<double> eps_g) {
    if (h.n >= kMaxCertTerms || !finite_values(h) || !finite_span(g) || !finite_span(x)) {
        return false;
    }
    for (Index j = 0; j < h.n; ++j) {
        const Index r = h.outer[j + 1] - h.outer[j];
        if (r >= kMaxCertTerms) {
            return false;
        }
        double s = 0.0;
        s = s + g[j];
        double a = 0.0; // dot_hi(|H_j.|, |x|)
        for (Index p = h.outer[j]; p < h.outer[j + 1]; ++p) {
            const double hv = h.values[p];
            const double xv = x[h.inner[p]];
            const double prod = hv * xv;
            s = s + prod;
            a = add_up(a, mul_up(std::fabs(hv), std::fabs(xv)));
        }
        const double e = add_up(mul_up(gamma_up(r + 1), add_up(std::fabs(g[j]), a)), eta_times(r));
        if (!std::isfinite(s) || !std::isfinite(e)) {
            return false;
        }
        g_hat[j] = s;
        eps_g[j] = e;
    }
    return true;
}

HVEN_CERT_NOINLINE bool product_body(const SymCsrView &h, std::span<const double> d,
                                     std::span<double> h_d, std::span<double> eps_h) {
    if (h.n >= kMaxCertTerms || !finite_values(h) || !finite_span(d)) {
        return false;
    }
    for (Index j = 0; j < h.n; ++j) {
        const Index r = h.outer[j + 1] - h.outer[j];
        if (r >= kMaxCertTerms) {
            return false;
        }
        double s = 0.0;
        double a = 0.0; // dot_hi(|H_j.|, |d|)
        for (Index p = h.outer[j]; p < h.outer[j + 1]; ++p) {
            const double hv = h.values[p];
            const double dv = d[h.inner[p]];
            const double prod = hv * dv;
            s = s + prod;
            a = add_up(a, mul_up(std::fabs(hv), std::fabs(dv)));
        }
        const double e = add_up(mul_up(gamma_up(r), a), eta_times(r));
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
    return {std::isfinite(lo) ? lo : kUnknown.lo, std::isfinite(hi) ? hi : kUnknown.hi};
}

HVEN_CERT_NOINLINE bool scaled_tolerance_body(const SymCsrView &h, std::span<const double> c,
                                              std::span<const double> x, double tau,
                                              double &tolerance) {
    if (h.n >= kMaxCertTerms || !finite_values(h) || !finite_span(c) || !finite_span(x)) {
        return false;
    }
    double scale = 1.0;
    for (const double v : c) {
        scale = std::fmax(scale, std::fabs(v));
    }
    for (Index j = 0; j < h.n; ++j) {
        const Index r = h.outer[j + 1] - h.outer[j];
        if (r >= kMaxCertTerms) {
            return false;
        }
        double s = 0.0;
        double a = 0.0; // dot_hi(|H_j.|, |x|)
        for (Index p = h.outer[j]; p < h.outer[j + 1]; ++p) {
            const double prod = h.values[p] * x[h.inner[p]];
            s = s + prod;
            a = add_up(a, mul_up(std::fabs(h.values[p]), std::fabs(x[h.inner[p]])));
        }
        const double e = add_up(mul_up(gamma_up(r), a), eta_times(r));
        if (!std::isfinite(s) || !std::isfinite(e)) {
            return false;
        }
        scale = std::fmax(scale, sub_dn(std::fabs(s), e));
    }
    tolerance = mul_dn(tau, scale);
    return std::isfinite(tolerance);
}

// ---- the line model ------------------------------------------------------------------------

LineModel invalid_model() { return {kNaN, kNaN, kNaN, kNaN, kNaN, false}; }

/// fl(a^T b) by the plain loop from 0.
double dot_fl(std::span<const double> a, std::span<const double> b) {
    double s = 0.0;
    for (std::size_t k = 0; k < a.size(); ++k) {
        const double prod = a[k] * b[k];
        s = s + prod;
    }
    return s;
}

/// dot_hi(|a|, |b|): s = 0; s = s +up (|a_k| *up |b_k|).
double dot_hi(std::span<const double> a, std::span<const double> b) {
    double s = 0.0;
    for (std::size_t k = 0; k < a.size(); ++k) {
        s = add_up(s, mul_up(std::fabs(a[k]), std::fabs(b[k])));
    }
    return s;
}

/// Whether a term d_j H_jk d_k of the curvature has three nonzero factors.
bool has_curvature_term(const SymCsrView &h, std::span<const double> d) {
    for (Index j = 0; j < h.n; ++j) {
        if (d[j] == 0.0) {
            continue;
        }
        for (Index p = h.outer[j]; p < h.outer[j + 1]; ++p) {
            if (h.values[p] != 0.0 && d[h.inner[p]] != 0.0) {
                return true;
            }
        }
    }
    return false;
}

HVEN_CERT_NOINLINE LineModel line_body(const SymCsrView &h, std::span<const double> g_hat,
                                       std::span<const double> eps_g, std::span<const double> d,
                                       std::span<const double> h_d, std::span<const double> eps_h) {
    const auto n = static_cast<Index>(d.size());
    if (n >= kMaxCertTerms || !finite_span(g_hat) || !finite_span(d) || !finite_span(h_d) ||
        !finite_nonneg_span(eps_g) || !finite_nonneg_span(eps_h)) {
        return invalid_model();
    }
    LineModel m{};
    m.gamma_hat = dot_fl(g_hat, d);
    const double p_gamma = dot_hi(g_hat, d);
    const double d_g = dot_hi(eps_g, d);
    m.gamma_hi = add_up(add_up(m.gamma_hat, e_dot(n, p_gamma)), d_g);

    m.kappa_hat = dot_fl(d, h_d);
    const double p_kappa = dot_hi(d, h_d);
    const double d_h = dot_hi(d, eps_h);
    const double e_kappa = e_dot(n, p_kappa);
    m.kappa_hi = add_up(add_up(m.kappa_hat, e_kappa), d_h);
    m.kappa_lo = sub_dn(sub_dn(m.kappa_hat, e_kappa), d_h);
    if (!has_curvature_term(h, d)) {
        m.kappa_hat = m.kappa_lo = m.kappa_hi = 0.0;
    }

    m.valid = std::isfinite(m.gamma_hat) && std::isfinite(p_gamma) && std::isfinite(d_g) &&
              std::isfinite(m.gamma_hi) && std::isfinite(m.kappa_hat) && std::isfinite(p_kappa) &&
              std::isfinite(d_h) && std::isfinite(e_kappa) && std::isfinite(m.kappa_hi) &&
              std::isfinite(m.kappa_lo);
    if (!m.valid) {
        return invalid_model();
    }
    return m;
}

// ---- the step rule -------------------------------------------------------------------------

constexpr StepChoice kNoStep{StepKind::kNoCertifiedStep, 0.0};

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
                                             std::span<const double> x, std::span<const double> d) {
    if (!finite_span(c) || !finite_span(x) || !finite_span(d)) {
        return invalid_model();
    }
    ExactAccumulator gamma;
    ExactAccumulator kappa;
    for (Index j = 0; j < h.n; ++j) {
        gamma.add_product({c[j], d[j]});
        for (Index p = h.outer[j]; p < h.outer[j + 1]; ++p) {
            const double v = h.values[p];
            if (!std::isfinite(v)) {
                return invalid_model();
            }
            gamma.add_product({x[j], v, d[h.inner[p]]});
            kappa.add_product({d[j], v, d[h.inner[p]]});
        }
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
                                               std::span<const double> x_plus) {
    constexpr ObjectiveChange kNoAnswer{false, false, kNaN};
    if (!finite_span(c) || !finite_span(x) || !finite_span(x_plus)) {
        return kNoAnswer;
    }
    ExactAccumulator twice; // refuses an entry of H that is not finite, also beside a 0
    for (Index j = 0; j < h.n; ++j) {
        twice.add_product({2.0, c[j], x_plus[j]});
        twice.add_product({2.0, c[j], x[j]}, true);
        for (Index p = h.outer[j]; p < h.outer[j + 1]; ++p) {
            const Index k = h.inner[p];
            twice.add_product({x_plus[j], h.values[p], x_plus[k]});
            twice.add_product({x[j], h.values[p], x[k]}, true);
        }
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

HVEN_CERT_NOINLINE bool slope_body(double slope, double tolerance, double entry, int exponent) {
    const double size = std::ldexp(std::fabs(slope), exponent);
    return std::isfinite(size) && size <= mul_dn(tolerance, std::fabs(entry));
}

HVEN_CERT_NOINLINE StepChoice step_body(const LineModel &m, double alpha_max) {
    if (!m.valid || std::isnan(alpha_max) || alpha_max < 0.0 || !std::isfinite(m.gamma_hi) ||
        !std::isfinite(m.kappa_hi) || !std::isfinite(m.kappa_lo) || !std::isfinite(m.gamma_hat) ||
        !std::isfinite(m.kappa_hat)) {
        return kNoStep;
    }
    const bool unbounded_ray = alpha_max == kInf;
    if (m.gamma_hi < 0.0) {
        if (m.kappa_hi <= 0.0) { // (a)
            if (unbounded_ray) {
                return {StepKind::kUnbounded, 0.0};
            }
            return {StepKind::kToBlocker, alpha_max};
        }
        // (b): gamma_hi < 0 < kappa_hi.
        const double neg_g = -m.gamma_hi; // exact
        const double two_neg_g = 2.0 * neg_g;
        const double quot_d = mul_dn(2.0, neg_g) / m.kappa_hi;
        if (!std::isfinite(two_neg_g) || !std::isfinite(quot_d)) {
            return kNoStep;
        }
        const double alpha_d = pred(quot_d); // (2 *dn (-gamma_hi)) /dn kappa_hi
        double alpha_s = div_dn(neg_g, m.kappa_hi);
        if (!(alpha_s > 0.0)) {
            alpha_s = 0.0; // a positive quotient that underflows rounds down to -eta
        }
        double alpha_n = alpha_s;
        StepKind kind = StepKind::kSafeUndecided;
        if (m.kappa_lo > 0.0) {
            // Positive curvature certified. The orientation gamma_hat <= 0 and kappa_hat >=
            // kappa_lo > 0 make alpha_c a correctly rounded non-negative quotient; checked anyway.
            if (m.gamma_hat > 0.0 || !(m.kappa_hat > 0.0)) {
                return kNoStep;
            }
            const double alpha_c = (-m.gamma_hat) / m.kappa_hat;
            if (std::isnan(alpha_c) || alpha_c < 0.0) {
                return kNoStep;
            }
            kind = StepKind::kLineMinimizer;
            alpha_n = alpha_c < alpha_d ? alpha_c : alpha_s;
        }
        if (alpha_max <= alpha_n) {
            return {StepKind::kToBlocker, alpha_max};
        }
        if (alpha_n == 0.0) {
            return kNoStep;
        }
        return {kind, alpha_n};
    }
    if (m.kappa_hi < 0.0) { // (c): gamma_hi >= 0 > kappa_hi.
        if (unbounded_ray) {
            return {StepKind::kUnbounded, 0.0};
        }
        const double tau_c = div_up(mul_up(2.0, m.gamma_hi), -m.kappa_hi);
        if (std::isfinite(tau_c) && alpha_max > tau_c) {
            return {StepKind::kToBlocker, alpha_max};
        }
        return kNoStep;
    }
    return kNoStep; // (d)
}

// ---- the descent test ----------------------------------------------------------------------

HVEN_CERT_NOINLINE DescentReading descent_body(double alpha, const LineModel &m,
                                               std::span<const double> g_hat,
                                               std::span<const double> eps_g,
                                               std::span<const double> h_d,
                                               std::span<const double> eps_h,
                                               std::span<const double> delta_hi, double h_max) {
    const DescentReading refused{false, kNaN};
    if (!std::isfinite(alpha) || !(alpha > 0.0) || !m.valid || !std::isfinite(m.gamma_hi) ||
        !std::isfinite(m.kappa_hi) || !std::isfinite(h_max) || !(h_max >= 0.0) ||
        !finite_span(g_hat) || !finite_span(h_d) || !finite_nonneg_span(eps_g) ||
        !finite_nonneg_span(eps_h) || !finite_nonneg_span(delta_hi)) {
        return refused;
    }
    // P: the upper end of alpha^2 kappa_hi over alpha^2 in [alpha *dn alpha, alpha *up alpha]; 0
    // for kappa_hi = 0, also where alpha *up alpha is not finite.
    double p = 0.0;
    if (m.kappa_hi > 0.0) {
        p = mul_up(mul_up(alpha, alpha), m.kappa_hi);
    } else if (m.kappa_hi < 0.0) {
        p = mul_up(mul_dn(alpha, alpha), m.kappa_hi);
    }
    const double line = add_up(mul_up(alpha, m.gamma_hi), mul_up(0.5, p));
    double first_order = 0.0; // sum_up_j BIG_j *up delta_hi_j
    double s = 0.0;           // sum_up_j delta_hi_j
    for (std::size_t j = 0; j < delta_hi.size(); ++j) {
        const double big = add_up(add_up(std::fabs(g_hat[j]), eps_g[j]),
                                  mul_up(alpha, add_up(std::fabs(h_d[j]), eps_h[j])));
        first_order = add_up(first_order, mul_up(big, delta_hi[j]));
        s = add_up(s, delta_hi[j]);
    }
    const double second_order = mul_up(mul_up(mul_up(0.5, h_max), s), s);
    const double t_hi = add_up(add_up(line, first_order), second_order);
    const bool finite = std::isfinite(p) && std::isfinite(line) && std::isfinite(first_order) &&
                        std::isfinite(s) && std::isfinite(second_order) && std::isfinite(t_hi);
    return {finite && t_hi < 0.0, t_hi};
}

} // namespace

bool hessian_entry_bound(SymCsrView h, double &h_max) {
    check_csr(h);
    if (!FpEnvGuard::supported()) {
        h_max = kNaN;
        return false;
    }
    const FpEnvGuard guard;
    return entry_bound_body(h, h_max);
}

bool certified_axpy(std::span<const double> x, double alpha, std::span<const double> d,
                    std::span<const double> lower, std::span<const double> upper,
                    std::span<const Snap> snaps, std::span<double> x_plus,
                    std::span<double> delta_hi) {
    const auto n = static_cast<Index>(x.size());
    check_size(d.size(), n, "d");
    check_size(lower.size(), n, "lower");
    check_size(upper.size(), n, "upper");
    check_size(x_plus.size(), n, "x_plus");
    check_size(delta_hi.size(), n, "delta_hi");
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
    return axpy_body(x, alpha, d, lower, upper, snaps, snap_of, x_plus, delta_hi);
}

bool gradient_with_bound(SymCsrView h, std::span<const double> g, std::span<const double> x,
                         std::span<double> g_hat, std::span<double> eps_g) {
    check_csr(h);
    check_size(g.size(), h.n, "g");
    check_size(x.size(), h.n, "x");
    check_size(g_hat.size(), h.n, "g_hat");
    check_size(eps_g.size(), h.n, "eps_g");
    if (!FpEnvGuard::supported()) {
        return false;
    }
    const FpEnvGuard guard;
    return gradient_body(h, g, x, g_hat, eps_g);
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

bool hessian_product_with_bound(SymCsrView h, std::span<const double> d, std::span<double> h_d,
                                std::span<double> eps_h) {
    check_csr(h);
    check_size(d.size(), h.n, "d");
    check_size(h_d.size(), h.n, "h_d");
    check_size(eps_h.size(), h.n, "eps_h");
    if (!FpEnvGuard::supported()) {
        return false;
    }
    const FpEnvGuard guard;
    return product_body(h, d, h_d, eps_h);
}

LineModel bound_line_model(SymCsrView h, std::span<const double> g_hat,
                           std::span<const double> eps_g, std::span<const double> d,
                           std::span<const double> h_d, std::span<const double> eps_h) {
    check_csr(h);
    check_size(d.size(), h.n, "d");
    check_size(g_hat.size(), h.n, "g_hat");
    check_size(eps_g.size(), h.n, "eps_g");
    check_size(h_d.size(), h.n, "h_d");
    check_size(eps_h.size(), h.n, "eps_h");
    if (!FpEnvGuard::supported()) {
        return invalid_model();
    }
    const FpEnvGuard guard;
    return line_body(h, g_hat, eps_g, d, h_d, eps_h);
}

LineModel exact_line_model(SymCsrView h, std::span<const double> c, std::span<const double> x,
                           std::span<const double> d) {
    check_csr(h);
    check_size(c.size(), h.n, "c");
    check_size(x.size(), h.n, "x");
    check_size(d.size(), h.n, "d");
    if (!FpEnvGuard::supported()) {
        return invalid_model();
    }
    const FpEnvGuard guard;
    return exact_line_body(h, c, x, d);
}

ObjectiveChange exact_change(SymCsrView h, std::span<const double> c, std::span<const double> x,
                             std::span<const double> x_plus) {
    check_csr(h);
    check_size(c.size(), h.n, "c");
    check_size(x.size(), h.n, "x");
    check_size(x_plus.size(), h.n, "x_plus");
    if (!FpEnvGuard::supported()) {
        return {false, false, kNaN};
    }
    const FpEnvGuard guard;
    return change_body(h, c, x, x_plus);
}

bool slope_within(double slope, double tolerance, double entry, int exponent) {
    if (!FpEnvGuard::supported()) {
        return false;
    }
    const FpEnvGuard guard;
    return slope_body(slope, tolerance, entry, exponent);
}

bool scaled_tolerance(SymCsrView h, std::span<const double> c, std::span<const double> x,
                      double tau, double &tolerance) {
    check_csr(h);
    check_size(c.size(), h.n, "c");
    check_size(x.size(), h.n, "x");
    if (!FpEnvGuard::supported()) {
        return false;
    }
    const FpEnvGuard guard;
    return scaled_tolerance_body(h, c, x, tau, tolerance);
}

StepChoice choose_step(const LineModel &m, double alpha_max) {
    if (!FpEnvGuard::supported()) {
        return kNoStep;
    }
    const FpEnvGuard guard;
    return step_body(m, alpha_max);
}

DescentReading certify_descent(double alpha, const LineModel &m, std::span<const double> g_hat,
                               std::span<const double> eps_g, std::span<const double> h_d,
                               std::span<const double> eps_h, std::span<const double> delta_hi,
                               double h_max) {
    const auto n = static_cast<Index>(delta_hi.size());
    check_size(g_hat.size(), n, "g_hat");
    check_size(eps_g.size(), n, "eps_g");
    check_size(h_d.size(), n, "h_d");
    check_size(eps_h.size(), n, "eps_h");
    if (!FpEnvGuard::supported()) {
        return {false, kNaN};
    }
    const FpEnvGuard guard;
    return descent_body(alpha, m, g_hat, eps_g, h_d, eps_h, delta_hi, h_max);
}

} // namespace hven::detail::cert

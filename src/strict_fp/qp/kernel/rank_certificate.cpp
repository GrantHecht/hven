// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstdint>
#include <limits>
#include <span>
#include <stdexcept>
#include <vector>

#include <fmt/format.h>

#include <hven/detail/qp/kernel/fp_outward.h>
#include <hven/detail/qp/kernel/rank_certificate.h>

// Every bound below is a chain of single IEEE operations whose direction the formula fixes; a
// reassociation, contraction or reciprocal rewrite would void it. The build compiles this TU strict
// (src/CMakeLists.txt, as exact_sum.cpp) and the pragmas hold it strict in every target that
// carries it. Each public entry point runs its arithmetic in a [[gnu::noinline]] body called
// inside an FpEnvGuard scope, so no floating-point operation can be scheduled outside the guard.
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

double at(const ColsView &a, Index i, Index k) { return a.data[k * a.stride + i]; }

void check_view(const ColsView &a, const char *what) {
    if (a.rows < 0 || a.cols < 0 || (a.cols > 0 && a.stride < a.rows) ||
        (a.rows > 0 && a.cols > 0 && a.data == nullptr)) {
        throw std::invalid_argument(
            fmt::format("rank certificate: malformed {} view (rows {}, cols {}, stride {})", what,
                        a.rows, a.cols, a.stride));
    }
}

void check_size(std::size_t got, Index want, const char *what) {
    if (static_cast<Index>(got) != want) {
        throw std::invalid_argument(
            fmt::format("rank certificate: {} has {} entries, expected {}", what, got, want));
    }
}

bool dims_ok(Index n, Index m) {
    // n + 1 and m + 1 terms enter Gamma; n m entries enter a Frobenius norm.
    return n < kMaxCertTerms && m < kMaxCertTerms;
}

bool finite_view(const ColsView &a) {
    for (Index k = 0; k < a.cols; ++k) {
        for (Index i = 0; i < a.rows; ++i) {
            if (!std::isfinite(at(a, i, k))) {
                return false;
            }
        }
    }
    return true;
}

bool finite_span(std::span<const double> v) {
    return std::all_of(v.begin(), v.end(), [](double x) { return std::isfinite(x); });
}

bool finite_all(std::initializer_list<double> v) {
    return std::all_of(v.begin(), v.end(), [](double x) { return std::isfinite(x); });
}

// Every UPPER bound a reading reports, and every up-rounded term it is built from, must be finite
// and strictly positive: each is a sum, product or quotient of non-negative quantities whose last
// operation is an up-rounding (succ), so with the formulas as written each is >= eta and this check
// never fires -- it is DEFENCE IN DEPTH (the earlier c_hi = c2 +up G_hi /up (sigma_lo *dn sigma_lo)
// went negative when sigma_lo^2 underflowed; this check refuses any such value). Lower bounds are
// not sign-checked: a non-positive lower bound is trivially true.
bool positive_finite_all(std::initializer_list<double> v) {
    return std::all_of(v.begin(), v.end(), [](double x) { return std::isfinite(x) && x > 0.0; });
}

bool norms_ok(const ColumnNorms &na) {
    return std::isfinite(na.kappa_a) && na.kappa_a >= 0.0 && std::isfinite(na.alpha_f) &&
           na.alpha_f >= 0.0;
}

// ---- SCALE ---------------------------------------------------------------------------------

struct Decoded {
    int top; // floor(log2 |v|)
    int low; // exponent of the lowest set bit
};

Decoded decode(double v) {
    const auto bits = std::bit_cast<std::uint64_t>(v);
    const int biased = static_cast<int>((bits >> 52) & 0x7FF);
    std::uint64_t mant = bits & ((std::uint64_t{1} << 52) - 1);
    int e = 0;
    if (biased == 0) {
        e = -1074; // subnormal: v = mant * 2^-1074
    } else {
        mant |= std::uint64_t{1} << 52;
        e = biased - 1075; // v = mant * 2^(biased - 1075)
    }
    const int bitlen = 64 - std::countl_zero(mant);
    return {e + bitlen - 1, e + std::countr_zero(mant)};
}

HVEN_CERT_NOINLINE RowScale row_scale_body(std::span<const double> values, double rhs) {
    if (!std::isfinite(rhs) || !finite_span(values)) {
        return {0, false};
    }
    bool any = false;
    int h = std::numeric_limits<int>::min();
    int low_min = std::numeric_limits<int>::max();
    for (double v : values) {
        if (v != 0.0) {
            const Decoded d = decode(v);
            any = true;
            h = std::max(h, d.top);
            low_min = std::min(low_min, d.low);
        }
    }
    if (!any) {
        return {0, true};
    }
    // The temporary v 2^(-h-1) has max |entry| in [1/2, 1); its rounding only chooses k.
    double s = 0.0;
    for (double v : values) {
        if (v != 0.0) {
            const double t = std::ldexp(v, -h - 1);
            s += t * t;
        }
    }
    int q = 0;
    (void)std::frexp(std::sqrt(s), &q); // nu_hat = f 2^q, f in [1/2, 1)
    const int k = -h - 1 - q;
    bool exact = low_min + k >= -1074;
    if (rhs != 0.0) {
        const Decoded db = decode(rhs);
        exact = exact && db.low + k >= -1074 && db.top + k <= 1023;
    }
    return {k, exact};
}

// ---- column norms ----------------------------------------------------------------------------

HVEN_CERT_NOINLINE bool column_norms_body(ColsView a, std::span<double> nu, double &kappa_a,
                                          double &alpha_f) {
    kappa_a = kNaN;
    alpha_f = kNaN;
    if (!dims_ok(a.rows, a.cols) || !finite_view(a)) {
        std::fill(nu.begin(), nu.end(), kNaN);
        return false;
    }
    double kap = 0.0;
    double acc = 0.0;
    for (Index k = 0; k < a.cols; ++k) {
        const double v = nrm2_hi(a.data + k * a.stride, a.rows, 1);
        nu[static_cast<std::size_t>(k)] = v;
        kap = std::max(kap, v);
        acc = add_up(acc, mul_up(v, v));
    }
    const double af = sqrt_up(acc);
    if (!finite_all({kap, af})) {
        return false;
    }
    kappa_a = kap;
    alpha_f = af;
    return true;
}

// ---- S-FP ----------------------------------------------------------------------------------

SigmaCertificate undefined_sigma() { return {false, kNaN, kNaN, kNaN}; }

HVEN_CERT_NOINLINE SigmaCertificate sigma_body(ColsView a, const ColumnNorms &na, ColsView x,
                                               std::span<double> b) {
    const Index n = a.rows;
    const Index m = a.cols;
    if (m == 0) {
        return {true, kInf, 0.0, 0.0};
    }
    if (!dims_ok(n, m) || !norms_ok(na) || !finite_view(a) || !finite_view(x)) {
        return undefined_sigma();
    }
    // b := B_hat = fl(A X_hat) (n x m), by plain dot products.
    for (Index l = 0; l < m; ++l) {
        for (Index i = 0; i < n; ++i) {
            double s = 0.0;
            for (Index k = 0; k < m; ++k) {
                s += at(a, i, k) * at(x, k, l);
            }
            b[static_cast<std::size_t>(l * n + i)] = s;
        }
    }
    // G_hat = fl(B_hat^T B_hat - I): the dot product, then one subtraction on the diagonal.
    double g_sumsq = 0.0;
    for (Index l = 0; l < m; ++l) {
        for (Index k = 0; k < m; ++k) {
            double s = 0.0;
            for (Index i = 0; i < n; ++i) {
                s +=
                    b[static_cast<std::size_t>(k * n + i)] * b[static_cast<std::size_t>(l * n + i)];
            }
            if (k == l) {
                s = s - 1.0;
            }
            g_sumsq += s * s;
        }
    }
    double x_sumsq = 0.0;
    double x_col1 = 0.0; // max column abs sum (||X||_1 bound)
    for (Index l = 0; l < m; ++l) {
        x_sumsq += sum_squares(x.data + l * x.stride, m, 1);
        x_col1 = std::max(x_col1, sum_abs_hi(x.data + l * x.stride, m, 1));
    }
    double x_rowinf = 0.0; // max row abs sum (||X||_inf bound)
    for (Index k = 0; k < m; ++k) {
        x_rowinf = std::max(x_rowinf, sum_abs_hi(x.data + k, m, x.stride));
    }
    const Index nm = n * m;
    const Index mm = m * m;
    const double xi_f = nrm2_hi_from_sumsq(x_sumsq, mm);
    const double beta_f = nrm2_hi_from_sumsq(sum_squares(b.data(), nm, 1), nm);
    const double g_f = nrm2_hi_from_sumsq(g_sumsq, mm);
    const double dm = static_cast<double>(m);
    const double dnm = static_cast<double>(nm);

    // e_B := (Gamma(m) *up alpha_F *up xi_F) +up ((m eta) *up sqrt_up(n m))
    const double e_b =
        add_up(mul_up(mul_up(gamma_up(m), na.alpha_f), xi_f), mul_up(eta_times(m), sqrt_up(dnm)));
    // e_G := (Gamma(n+1) *up ((beta_F *up beta_F) +up sqrt_up(m))) +up (2 n m eta)
    const double e_g = add_up(mul_up(gamma_up(n + 1), add_up(mul_up(beta_f, beta_f), sqrt_up(dm))),
                              eta_times(2 * nm));
    // eta_hi := nrmF_hi(G_hat) +up e_G +up ((2 *up beta_F) *up e_B) +up (e_B *up e_B)
    const double eta_hi =
        add_up(add_up(add_up(g_f, e_g), mul_up(mul_up(2.0, beta_f), e_b)), mul_up(e_b, e_b));
    // xi_hi := min(xi_F, sqrt_up(||X||_1 bound *up ||X||_inf bound))
    // Either arm may overflow to +inf (the ||X||_1 ||X||_inf product overflows while xi_F stays
    // finite): the min of two upper bounds of ||X_hat||_2 is one, +inf included, so xi_hi stays a
    // valid upper bound; it is refused below only if it is not finite.
    const double xi_hi = std::min(xi_f, sqrt_up(mul_up(x_col1, x_rowinf)));
    if (!positive_finite_all({e_b, e_g, beta_f, g_f, eta_hi, xi_hi}) || !(eta_hi < 1.0)) {
        return {false, kNaN, eta_hi, xi_hi};
    }
    // A quotient above DBL_MAX would come back as pred(+inf) = DBL_MAX, still <= the exact
    // quotient, so sound by monotonicity; it cannot arise anyway, since xi_hi >= sqrt_up(eta) ~
    // 2^-537.
    const double sigma_lo = div_dn(sqrt_dn(sub_dn(1.0, eta_hi)), xi_hi);
    if (!(std::isfinite(sigma_lo) && sigma_lo > 0.0)) {
        return {false, kNaN, eta_hi, xi_hi};
    }
    return {true, sigma_lo, eta_hi, xi_hi};
}

// ---- R-FP ----------------------------------------------------------------------------------

RankReading invalid_reading() { return {RankVerdict::kBand, false, kNaN, kNaN, kNaN, kNaN, kNaN}; }

bool sigma_usable(double sigma_lo, Index m) {
    return sigma_lo > 0.0 && (std::isfinite(sigma_lo) || (m == 0 && sigma_lo == kInf));
}

HVEN_CERT_NOINLINE RankReading rank_body(ColsView a, const ColumnNorms &na,
                                         std::span<const double> cand,
                                         std::span<const double> c_hat, double sigma_lo,
                                         double tau_r, std::span<double> r) {
    const Index n = a.rows;
    const Index m = a.cols;
    if (!dims_ok(n, m) || !norms_ok(na) || !sigma_usable(sigma_lo, m) ||
        !(std::isfinite(tau_r) && tau_r > 0.0) || !finite_view(a) || !finite_span(cand) ||
        !finite_span(c_hat)) {
        return invalid_reading();
    }
    // r := r_hat = fl(a - A c_hat), g_hat = fl(A^T r_hat), by plain loops.
    for (Index i = 0; i < n; ++i) {
        double s = cand[static_cast<std::size_t>(i)];
        for (Index k = 0; k < m; ++k) {
            s -= at(a, i, k) * c_hat[static_cast<std::size_t>(k)];
        }
        r[static_cast<std::size_t>(i)] = s;
    }
    double g_sumsq = 0.0;
    for (Index k = 0; k < m; ++k) {
        double s = 0.0;
        for (Index i = 0; i < n; ++i) {
            s += at(a, i, k) * r[static_cast<std::size_t>(i)];
        }
        g_sumsq += s * s;
    }
    const double nu_a = nrm2_hi(cand.data(), n, 1);
    const double c1 = sum_abs_hi(c_hat.data(), m, 1);
    const double c2 = nrm2_hi(c_hat.data(), m, 1);
    const double r_sumsq = sum_squares(r.data(), n, 1);
    const double rho_hi = nrm2_hi_from_sumsq(r_sumsq, n);
    const double rho_lo = nrm2_lo_from_sumsq(r_sumsq, n);
    const double dn_ = static_cast<double>(n);
    const double dm = static_cast<double>(m);

    // e_r := (Gamma(m+1) *up (nu_a +up (kappa_A *up c1))) +up ((m eta) *up sqrt_up(n))
    const double e_r = add_up(mul_up(gamma_up(m + 1), add_up(nu_a, mul_up(na.kappa_a, c1))),
                              mul_up(eta_times(m), sqrt_up(dn_)));
    // G_hi := nrm2_hi(g_hat) +up (Gamma(n) *up alpha_F *up rho_hi) +up ((n eta) *up sqrt_up(m))
    const double g_hi = add_up(
        add_up(nrm2_hi_from_sumsq(g_sumsq, m), mul_up(mul_up(gamma_up(n), na.alpha_f), rho_hi)),
        mul_up(eta_times(n), sqrt_up(dm)));
    // d_lo := (rho_lo -dn e_r) -dn (G_hi /up sigma_lo);  d_hi := rho_hi +up e_r
    const double d_lo = sub_dn(sub_dn(rho_lo, e_r), div_up(g_hi, sigma_lo));
    const double d_hi = add_up(rho_hi, e_r);
    // c_hi := c2 +up ((G_hi /up sigma_lo) /up sigma_lo) +up (e_r /up sigma_lo). The literal form is
    // G_hi /up (sigma_lo *dn sigma_lo); once sigma_lo < 2^-537.5 that square underflows, the
    // down-rounded product is pred(0) = -eta, and the term -- meant as an upper bound on
    // G_hi / sigma_lo^2 -- is NEGATIVE (a valid reading with c_hi < 0 <= ||c*||; S-FP with eta_hi
    // near 1 and G-FP both reach such a sigma_lo). Two up-rounded quotients by the positive
    // sigma_lo never square a small number and each is >= its exact value, so the term is >= G_hi /
    // sigma_lo^2 whatever sigma_lo is.
    const double g_over_sigma2 = div_up(div_up(g_hi, sigma_lo), sigma_lo);
    const double er_over_sigma = div_up(e_r, sigma_lo);
    const double c_hi = add_up(add_up(c2, g_over_sigma2), er_over_sigma);
    if (!finite_all({rho_lo, d_lo}) || !positive_finite_all({nu_a, c1, c2, rho_hi, e_r, g_hi, d_hi,
                                                             g_over_sigma2, er_over_sigma, c_hi})) {
        return invalid_reading();
    }
    RankVerdict v = RankVerdict::kBand;
    if (d_lo >= tau_r) {
        v = RankVerdict::kIndependent;
    } else if (d_hi < tau_r) {
        v = RankVerdict::kNear;
    }
    return {v, true, d_lo, d_hi, c_hi, g_hi, e_r};
}

// ---- G-FP ----------------------------------------------------------------------------------

// G-FP's checks (d_lo > 0, c_hi finite and >= 0, sigma_new finite and > 0) are, given a correct
// c_hi, LIVENESS filters and defence in depth: a non-positive d_lo or sigma_new is a trivially true
// lower bound. Before the c_hi fix in certify_rank the c_hi >= 0 check was load-bearing (it stopped
// every negative c_hi from growing a certificate); they are kept deliberately.
HVEN_CERT_NOINLINE SigmaCertificate grow_body(const SigmaCertificate &s, double d_lo, double c_hi) {
    if (!s.defined || !(s.sigma_lo > 0.0) || !(std::isfinite(d_lo) && d_lo > 0.0) ||
        !(std::isfinite(c_hi) && c_hi >= 0.0)) {
        return {false, kNaN, s.eta_hi, s.xi_hi};
    }
    // s_lo := d_lo /dn sqrt_up(1 +up (c_hi *up c_hi))
    const double s_lo = div_dn(d_lo, sqrt_up(add_up(1.0, mul_up(c_hi, c_hi))));
    double sigma = kNaN;
    if (s.sigma_lo == kInf) {
        // The empty set (m = 0): sigma_min([a]) = ||a|| = d* >= s_lo, the limit of Theorem G.
        sigma = s_lo;
    } else {
        // sigma_lo <- (sigma_lo *dn s_lo) /dn sqrt_up((sigma_lo *up sigma_lo) +up (s_lo *up s_lo))
        sigma = div_dn(mul_dn(s.sigma_lo, s_lo),
                       sqrt_up(add_up(mul_up(s.sigma_lo, s.sigma_lo), mul_up(s_lo, s_lo))));
    }
    if (!(std::isfinite(sigma) && sigma > 0.0)) {
        return {false, kNaN, s.eta_hi, s.xi_hi};
    }
    return {true, sigma, s.eta_hi, s.xi_hi};
}

// ---- B-FP ----------------------------------------------------------------------------------

HVEN_CERT_NOINLINE PivotReading pivot_body(ColsView a, const ColumnNorms &na,
                                           std::span<const double> cand, std::span<const double> p,
                                           double sigma_lo) {
    const Index n = a.rows;
    const Index m = a.cols;
    const PivotReading bad{false, kNaN, kNaN};
    if (!dims_ok(n, m) || !norms_ok(na) || !sigma_usable(sigma_lo, m) || !finite_view(a) ||
        !finite_span(cand) || !finite_span(p)) {
        return bad;
    }
    double pi = 0.0;
    for (Index i = 0; i < n; ++i) {
        pi += cand[static_cast<std::size_t>(i)] * p[static_cast<std::size_t>(i)];
    }
    double h_sumsq = 0.0;
    for (Index k = 0; k < m; ++k) {
        double s = 0.0;
        for (Index i = 0; i < n; ++i) {
            s += at(a, i, k) * p[static_cast<std::size_t>(i)];
        }
        h_sumsq += s * s;
    }
    const double nu_a = nrm2_hi(cand.data(), n, 1);
    const double nu_p = nrm2_hi(p.data(), n, 1);
    // piv_lo := max(0, |pi_hat| -dn E_dot(n, nu_a *up nu_p))
    const double piv_lo = std::max(0.0, sub_dn(std::fabs(pi), e_dot(n, mul_up(nu_a, nu_p))));
    // H_hi := nrm2_hi(h_hat) +up (Gamma(n) *up alpha_F *up nu_p) +up ((n eta) *up sqrt_up(m))
    const double h_hi = add_up(
        add_up(nrm2_hi_from_sumsq(h_sumsq, m), mul_up(mul_up(gamma_up(n), na.alpha_f), nu_p)),
        mul_up(eta_times(n), sqrt_up(static_cast<double>(m))));
    // c_hi_B := nu_a /up sigma_lo;  d_lo_B := (piv_lo -dn (c_hi_B *up H_hi)) /dn nu_p
    const double c_hi_b = div_up(nu_a, sigma_lo);
    const double d_lo_b = div_dn(sub_dn(piv_lo, mul_up(c_hi_b, h_hi)), nu_p);
    if (!finite_all({pi, piv_lo, d_lo_b}) || !positive_finite_all({nu_a, nu_p, h_hi, c_hi_b})) {
        return bad;
    }
    return {true, d_lo_b, c_hi_b};
}

} // namespace

RowScale exact_row_scale(std::span<const double> values, double rhs) {
    const FpEnvGuard guard;
    return row_scale_body(values, rhs);
}

bool column_norms(ColsView a, std::span<double> nu, double &kappa_a, double &alpha_f) {
    check_view(a, "A");
    check_size(nu.size(), a.cols, "nu");
    if (!FpEnvGuard::supported()) {
        return false;
    }
    const FpEnvGuard guard;
    return column_norms_body(a, nu, kappa_a, alpha_f);
}

SigmaCertificate certify_sigma_min(ColsView a, const ColumnNorms &na, ColsView x_hat) {
    check_view(a, "A");
    check_view(x_hat, "X_hat");
    if (x_hat.rows != a.cols || x_hat.cols != a.cols) {
        throw std::invalid_argument(
            fmt::format("rank certificate: X_hat is {} x {}, expected {} x {}", x_hat.rows,
                        x_hat.cols, a.cols, a.cols));
    }
    if (!FpEnvGuard::supported()) {
        return undefined_sigma();
    }
    // Before the guard, so that memory is neither obtained nor released while it stands: a
    // replaced operator new is foreign code. Dimensions the body refuses get no work array.
    std::vector<double> work(dims_ok(a.rows, a.cols) ? static_cast<std::size_t>(a.rows * a.cols)
                                                     : std::size_t{0});
    const FpEnvGuard guard;
    return sigma_body(a, na, x_hat, work);
}

RankReading certify_rank(ColsView a, const ColumnNorms &na, std::span<const double> cand,
                         std::span<const double> c_hat, double sigma_lo, double tau_r) {
    check_view(a, "A");
    check_size(cand.size(), a.rows, "candidate");
    check_size(c_hat.size(), a.cols, "c_hat");
    if (!FpEnvGuard::supported()) {
        return invalid_reading();
    }
    std::vector<double> work(cand.size()); // before the guard, as in certify_sigma_min
    const FpEnvGuard guard;
    return rank_body(a, na, cand, c_hat, sigma_lo, tau_r, work);
}

SigmaCertificate grow_sigma(const SigmaCertificate &s, double d_lo, double c_hi) {
    if (!FpEnvGuard::supported()) {
        return undefined_sigma();
    }
    const FpEnvGuard guard;
    return grow_body(s, d_lo, c_hi);
}

PivotReading certify_pivot_distance(ColsView a, const ColumnNorms &na, std::span<const double> cand,
                                    std::span<const double> p, double sigma_lo) {
    check_view(a, "A");
    check_size(cand.size(), a.rows, "candidate");
    check_size(p.size(), a.rows, "direction");
    if (!FpEnvGuard::supported()) {
        return {false, kNaN, kNaN};
    }
    const FpEnvGuard guard;
    return pivot_body(a, na, cand, p, sigma_lo);
}

} // namespace hven::detail::cert

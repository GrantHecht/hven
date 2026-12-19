// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// The rank certificate of the certified active-set kernel (detail/qp/kernel/rank_certificate.h),
// tested against an EXACT oracle (qp/support/cert_exact_oracle.h: big-integer arithmetic on the
// decoded bit patterns, no floating-point operation in any decision, no tolerance in any
// comparison).
//
// Statements: (R-a) defined => A^T A - sigma_lo^2 I PSD, for any X_hat; (R-b) valid =>
// d_lo <= d* <= d_hi and ||c*|| <= c_hi, kIndependent => d* >= tau_R, kNear => d* < tau_R, for any
// c_hat; (R-c) grow_sigma defined => [A a]^T [A a] - sigma_new^2 I PSD; (R-d) B-FP valid => d_lo_b
// <= d*, ||c*|| <= c_hi_b; (R-e) SCALE exact iff representable, norm in [0.49, 1.01]; (R-f) nu_k
// >= ||a_k||, alpha_F >= ||A||_F; plus the outward primitives and the environment runs (every
// output bit-identical under FTZ/DAZ and each rounding mode). Undecided outcomes (BAND, UNDEFINED
// sigma_lo, invalid) are counted and reported per family, never asserted.
//
// Case count per family: HVEN_RANKCERT_N (default kDefaultCases); seeds are fixed (the family
// index and the case index). HVEN_RANKCERT_SEED offsets every seed (for a soak). A failing case
// is printed in hexadecimal floats.
//
// Reproducibility: the case generators (Householder, R^-1, least squares, the family builders)
// shape the inputs, so they must produce the same doubles from the same seed in every build and on
// every platform. This TU is compiled strict-FP (tests/qp/CMakeLists.txt: -fno-fast-math
// -ffp-contract=off, /fp:strict on MSVC; the pragmas below hold it under clang whatever the flags),
// every generator operation is a correctly rounded IEEE operation (+ - * / sqrt, products with
// exact powers of two, and nextafter), integers come from the raw std::mt19937_64 output (fully
// specified by the standard) through this file's own exact mapping -- no
// std::uniform_int_distribution or std::shuffle, whose algorithms are implementation-defined -- and
// no libm transcendental (sin, cos, pow) is called: constants are literals.
// RankCertDeterminism.GeneratorHashPins pins a hash of every family's generated inputs.

#include <algorithm>
#include <array>
#include <bit>
#include <cfenv>
#include <cfloat>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <functional>
#include <limits>
#include <optional>
#include <random>
#include <string>
#include <vector>

#include <gtest/gtest.h>

#include <hven/detail/qp/kernel/fp_outward.h>
#include <hven/detail/qp/kernel/rank_certificate.h>

#include "qp/support/cert_exact_oracle.h"

#if defined(__x86_64__) || defined(_M_X64)
#include <xmmintrin.h>
#define RANKCERT_TEST_X86 1
#elif defined(__aarch64__) && (defined(__GNUC__) || defined(__clang__))
// WRITTEN BY INSPECTION (not compiled on the x86-64 box): the macOS lane must run this file.
#define RANKCERT_TEST_AARCH64 1
#endif

#if defined(__clang__)
#pragma float_control(precise, on)
#pragma clang fp contract(off)
#pragma clang fp reassociate(off)
#endif

namespace hc = hven::detail::cert;
namespace orc = cert_oracle;

namespace {

constexpr double kTauR = 1.85e-11; // tau_R = tau_piv / 2, tau_piv = eps^(2/3)
constexpr int kDefaultCases = 300;

int cases_per_family() {
    if (const char *s = std::getenv("HVEN_RANKCERT_N")) {
        return std::max(1, std::atoi(s));
    }
    return kDefaultCases;
}
std::uint64_t seed_offset() {
    if (const char *s = std::getenv("HVEN_RANKCERT_SEED")) {
        return std::strtoull(s, nullptr, 10);
    }
    return 0;
}

// ---- the floating-point environment the test imposes before a call -------------------------

struct EnvState {
    int round;
    std::uint64_t ctrl;
};
EnvState save_env() {
#if defined(RANKCERT_TEST_X86)
    return {std::fegetround(), _mm_getcsr()};
#elif defined(RANKCERT_TEST_AARCH64)
    std::uint64_t v = 0;
    __asm__ __volatile__("mrs %0, fpcr" : "=r"(v));
    return {std::fegetround(), v};
#else
    return {std::fegetround(), 0};
#endif
}
void restore_env(const EnvState &e) {
#if defined(RANKCERT_TEST_X86)
    _mm_setcsr(static_cast<unsigned>(e.ctrl));
#elif defined(RANKCERT_TEST_AARCH64)
    __asm__ __volatile__("msr fpcr, %0" : : "r"(e.ctrl));
#endif
    std::fesetround(e.round);
}
constexpr std::array<int, 4> kRoundModes = {FE_TONEAREST, FE_UPWARD, FE_DOWNWARD, FE_TOWARDZERO};
/// Imposes rounding mode kRoundModes[rm] and, if ftz, flush-to-zero + denormals-are-zero.
void impose_env(int rm, bool ftz) {
    std::fesetround(kRoundModes[static_cast<std::size_t>(rm)]);
    if (ftz) {
#if defined(RANKCERT_TEST_X86)
        _mm_setcsr(_mm_getcsr() | 0x8040u);
#elif defined(RANKCERT_TEST_AARCH64)
        std::uint64_t v = 0;
        __asm__ __volatile__("mrs %0, fpcr" : "=r"(v));
        v |= std::uint64_t{1} << 24;
        __asm__ __volatile__("msr fpcr, %0" : : "r"(v));
#endif
    }
}

// ---- deterministic generators -----------------------------------------------------------------

// ---- DIAGNOSTIC (temporary CI-only branch ci/win-hash-diag; never merged) ------------------------
// A labelled trace of every generator scalar, enabled for the first cases of F05/F06/F13/F17 by
// RankCertDeterminism.DiagnosticDump. Pure observation: no value the generators compute is changed.
namespace dg {
bool on = false;
int seq = 0;
void f64(const char *label, double x) {
    if (on) {
        std::printf("D %04d %s bits=0x%016llx hex=%a dec=%.17g\n", seq++, label,
                    static_cast<unsigned long long>(std::bit_cast<std::uint64_t>(x)), x, x);
    }
}
void i64(const char *label, long long v) {
    if (on) {
        std::printf("D %04d %s int=%lld\n", seq++, label, v);
    }
}
void u64(const char *label, std::uint64_t v) {
    if (on) {
        std::printf("D %04d %s u64=0x%016llx\n", seq++, label, static_cast<unsigned long long>(v));
    }
}
} // namespace dg

/// x 2^e from the bit pattern of a power of two (exact for every e in [-1074, 1023]).
double pow2(int e) {
    if (e >= -1022) {
        return std::bit_cast<double>(static_cast<std::uint64_t>(e + 1023) << 52);
    }
    return std::bit_cast<double>(std::uint64_t{1} << (e + 1074));
}

struct Gen {
    std::mt19937_64 rng;
    explicit Gen(std::uint64_t s) : rng(s) {}
    std::uint64_t bits() { return rng(); }
    /// Integer in [lo, hi] from the raw engine output (an exact, portable mapping; the modulo bias
    /// is below 2^-40 for every range used here and only shapes the inputs).
    int irange(int lo, int hi) {
        const auto span = static_cast<std::uint64_t>(static_cast<std::int64_t>(hi) - lo + 1);
        const std::uint64_t raw = rng();
        const int res = static_cast<int>(lo + static_cast<std::int64_t>(raw % span));
        dg::u64("irange.raw", raw);
        dg::i64("irange.lo", lo);
        dg::i64("irange.hi", hi);
        dg::i64("irange.result", res);
        return res;
    }
    /// Uniform in (-1, 1) with a full 53-bit significand (an exact power-of-two scaling).
    double unit() {
        const std::uint64_t raw = rng();
        const auto m = static_cast<std::int64_t>(raw >> 11) - (std::int64_t{1} << 52);
        const double md = static_cast<double>(m);
        const double res = md * 0x1p-52;
        dg::u64("unit.raw", raw);
        dg::i64("unit.m", m);
        dg::f64("unit.m_as_double", md);
        dg::f64("unit.result", res);
        return res;
    }
    /// x * 2^e as a product with an exact power of two: one correctly rounded multiplication on
    /// every platform. std::ldexp is not used because its result in the subnormal range is not
    /// required to be correctly rounded, so the C libraries differ there.
    double scaled(double x, int e) {
        const double p = pow2(e);
        const double res = x * p;
        dg::f64("scaled.x", x);
        dg::i64("scaled.e", e);
        dg::f64("scaled.pow2", p);
        dg::f64("scaled.product", res);
        return res;
    }
};

/// 10^-k for 0 <= k <= 21, as decimal literals (correctly rounded by the compiler; no libm pow).
double pow10_neg(int k) {
    static constexpr std::array<double, 22> kTable = {
        1e0,   1e-1,  1e-2,  1e-3,  1e-4,  1e-5,  1e-6,  1e-7,  1e-8,  1e-9,  1e-10,
        1e-11, 1e-12, 1e-13, 1e-14, 1e-15, 1e-16, 1e-17, 1e-18, 1e-19, 1e-20, 1e-21};
    return kTable[static_cast<std::size_t>(k)];
}

// ---- dense helpers for the inputs (rounding here only shapes the inputs, never a verdict) -----

struct Mat {
    std::size_t n = 0, m = 0;
    std::vector<double> v; // column-major
    double &operator()(std::size_t i, std::size_t k) { return v[k * n + i]; }
    double operator()(std::size_t i, std::size_t k) const { return v[k * n + i]; }
};

/// Householder QR of A (n >= m): R (m x m) and the reflectors, for X_hat = R^-1 and the
/// least-squares c_hat. Returns false when n < m or R has a zero diagonal.
struct Qr {
    std::size_t n = 0, m = 0;
    std::vector<std::vector<double>> h; // reflector vectors (length n)
    std::vector<double> beta;
    Mat r;
    bool ok = false;
    void apply_qt(std::vector<double> &x) const {
        for (std::size_t k = 0; k < h.size(); ++k) {
            double s = 0.0;
            for (std::size_t i = k; i < n; ++i) {
                s += h[k][i] * x[i];
            }
            s *= beta[k];
            for (std::size_t i = k; i < n; ++i) {
                x[i] -= s * h[k][i];
            }
        }
    }
};
Qr householder(const Mat &a) {
    Qr q;
    q.n = a.n;
    q.m = a.m;
    if (a.n < a.m) {
        return q;
    }
    Mat w = a;
    for (std::size_t k = 0; k < a.m; ++k) {
        double nrm = 0.0;
        double big = 0.0;
        for (std::size_t i = k; i < a.n; ++i) {
            big = std::max(big, std::fabs(w(i, k)));
        }
        std::vector<double> hv(a.n, 0.0);
        if (big == 0.0) {
            q.h.push_back(hv);
            q.beta.push_back(0.0);
            continue;
        }
        for (std::size_t i = k; i < a.n; ++i) {
            const double t = w(i, k) / big;
            nrm += t * t;
        }
        dg::f64("hh.big", big);
        dg::f64("hh.sumsq", nrm);
        nrm = std::sqrt(nrm) * big;
        dg::f64("hh.nrm", nrm);
        const double alpha = w(k, k) >= 0 ? -nrm : nrm;
        dg::f64("hh.alpha", alpha);
        for (std::size_t i = k; i < a.n; ++i) {
            hv[i] = w(i, k);
        }
        hv[k] -= alpha;
        double hh = 0.0;
        for (std::size_t i = k; i < a.n; ++i) {
            hh += (hv[i] / big) * (hv[i] / big);
        }
        const double bt = (hh == 0.0) ? 0.0 : 2.0 / (hh * big * big); // H = I - 2 v v^T / v^T v
        dg::f64("hh.hh", hh);
        dg::f64("hh.beta", bt);
        for (std::size_t j = k; j < a.m; ++j) {
            double s = 0.0;
            for (std::size_t i = k; i < a.n; ++i) {
                s += hv[i] * w(i, j);
            }
            s *= bt;
            for (std::size_t i = k; i < a.n; ++i) {
                w(i, j) -= s * hv[i];
            }
        }
        q.h.push_back(hv);
        q.beta.push_back(bt);
    }
    q.r.n = a.m;
    q.r.m = a.m;
    q.r.v.assign(a.m * a.m, 0.0);
    bool ok = true;
    for (std::size_t j = 0; j < a.m; ++j) {
        for (std::size_t i = 0; i <= j; ++i) {
            q.r(i, j) = w(i, j);
        }
        if (!(std::isfinite(w(j, j)) && w(j, j) != 0.0)) {
            ok = false;
        }
    }
    q.ok = ok;
    return q;
}
Mat r_inverse(const Qr &q) {
    const std::size_t m = q.m;
    Mat x;
    x.n = m;
    x.m = m;
    x.v.assign(m * m, 0.0);
    for (std::size_t j = 0; j < m; ++j) {
        for (std::size_t ii = j + 1; ii-- > 0;) {
            double s = ii == j ? 1.0 : 0.0;
            for (std::size_t k = ii + 1; k <= j; ++k) {
                s -= q.r(ii, k) * x(k, j);
            }
            x(ii, j) = s / q.r(ii, ii);
            dg::f64("rinv.entry", x(ii, j));
        }
    }
    return x;
}
Mat identity(std::size_t m) {
    Mat x;
    x.n = m;
    x.m = m;
    x.v.assign(m * m, 0.0);
    for (std::size_t i = 0; i < m; ++i) {
        x(i, i) = 1.0;
    }
    return x;
}
bool all_finite(const std::vector<double> &v) {
    return std::all_of(v.begin(), v.end(), [](double x) { return std::isfinite(x); });
}
std::vector<double> residual(const Mat &a, const std::vector<double> &b,
                             const std::vector<double> &c) {
    std::vector<double> r = b;
    for (std::size_t k = 0; k < a.m; ++k) {
        for (std::size_t i = 0; i < a.n; ++i) {
            r[i] -= a(i, k) * c[k];
        }
    }
    return r;
}
/// Least squares through the QR with one correction step (finite or all zero).
std::vector<double> least_squares(const Mat &a, const Qr &q, const std::vector<double> &b) {
    std::vector<double> c(a.m, 0.0);
    if (!q.ok) {
        return c;
    }
    const Mat x = r_inverse(q);
    auto solve = [&](std::vector<double> rhs) {
        q.apply_qt(rhs);
        std::vector<double> out(a.m, 0.0);
        for (std::size_t i = 0; i < a.m; ++i) {
            for (std::size_t k = 0; k < a.m; ++k) {
                out[i] += x(i, k) * rhs[k];
            }
        }
        return out;
    };
    c = solve(b);
    const auto dc = solve(residual(a, b, c));
    for (std::size_t i = 0; i < a.m; ++i) {
        c[i] += dc[i];
    }
    if (!all_finite(c)) {
        std::fill(c.begin(), c.end(), 0.0);
    }
    return c;
}

// ---- one case, its module readings, and the oracle's verdict on them ---------------------------

struct Case {
    Mat a;
    std::vector<double> cand, chat, p;
    Mat xhat;
    double tau = kTauR;
    /// A certificate for A obtained through G-FP while the case was built (family 17); when set,
    /// the readings use it in place of S-FP on (A, X_hat), and (R-a) checks it like any other.
    std::optional<hc::SigmaCertificate> sig_given;
};

/// Every module output of a case, as bit patterns (for the environment runs).
struct Readings {
    bool norms_ok = false;
    std::vector<double> nu;
    double kappa = 0, alpha = 0;
    hc::SigmaCertificate sig{};
    hc::RankReading rank{};
    bool have_rank = false;
    hc::PivotReading piv{};
    bool have_piv = false;
    hc::SigmaCertificate grown{};
    bool have_grown = false;
    hc::SigmaCertificate grown_r{};
    bool have_grown_r = false;

    std::vector<std::uint64_t> bits() const {
        std::vector<std::uint64_t> b;
        auto put = [&](double x) { b.push_back(std::bit_cast<std::uint64_t>(x)); };
        b.push_back(norms_ok);
        for (double x : nu) {
            put(x);
        }
        put(kappa);
        put(alpha);
        auto put_sig = [&](const hc::SigmaCertificate &s) {
            b.push_back(s.defined);
            put(s.sigma_lo);
            put(s.eta_hi);
            put(s.xi_hi);
        };
        put_sig(sig);
        b.push_back(have_rank);
        b.push_back(static_cast<std::uint64_t>(rank.verdict));
        b.push_back(rank.valid);
        for (double x : {rank.d_lo, rank.d_hi, rank.c_hi, rank.g_hi, rank.e_r}) {
            put(x);
        }
        b.push_back(have_piv);
        b.push_back(piv.valid);
        put(piv.d_lo_b);
        put(piv.c_hi_b);
        b.push_back(have_grown);
        put_sig(grown);
        b.push_back(have_grown_r);
        put_sig(grown_r);
        return b;
    }
};

hc::ColsView view(const Mat &a) {
    return {a.v.data(), static_cast<hc::Index>(a.n), static_cast<hc::Index>(a.m),
            static_cast<hc::Index>(std::max<std::size_t>(a.n, 1))};
}

Readings run_module(const Case &c) {
    Readings r;
    r.nu.assign(c.a.m, 0.0);
    r.norms_ok = hc::column_norms(view(c.a), r.nu, r.kappa, r.alpha);
    if (!r.norms_ok) {
        return r;
    }
    const hc::ColumnNorms na{r.nu, r.kappa, r.alpha};
    r.sig = c.sig_given ? *c.sig_given : hc::certify_sigma_min(view(c.a), na, view(c.xhat));
    if (!r.sig.defined) {
        return r;
    }
    r.rank = hc::certify_rank(view(c.a), na, c.cand, c.chat, r.sig.sigma_lo, c.tau);
    r.have_rank = true;
    r.piv = hc::certify_pivot_distance(view(c.a), na, c.cand, c.p, r.sig.sigma_lo);
    r.have_piv = true;
    // The kernel's combination: d_lo = max(R-FP, B-FP), c_hi = min(R-FP, B-FP).
    double d_lo = r.rank.valid ? r.rank.d_lo : -std::numeric_limits<double>::infinity();
    double c_hi = r.rank.valid ? r.rank.c_hi : std::numeric_limits<double>::infinity();
    if (r.piv.valid) {
        d_lo = std::max(d_lo, r.piv.d_lo_b);
        c_hi = std::min(c_hi, r.piv.c_hi_b);
    }
    if (d_lo > 0.0 && std::isfinite(c_hi)) {
        r.grown = hc::grow_sigma(r.sig, d_lo, c_hi);
        r.have_grown = true;
    }
    if (r.rank.valid && r.rank.d_lo > 0.0) {
        r.grown_r = hc::grow_sigma(r.sig, r.rank.d_lo, r.rank.c_hi);
        r.have_grown_r = true;
    }
    return r;
}

// ---- the per-family tally ----------------------------------------------------------------------

struct Tally {
    long cases = 0;
    long oracle_full_rank = 0;
    long sigma_defined = 0;
    long indep = 0, near = 0, band = 0, invalid = 0; // over readings taken (sigma defined)
    long true_ge_tau = 0;                            // exact d* >= tau among readings taken
    long indep_of_true_ge = 0;                       // INDEPENDENT among those
    long piv_valid = 0, piv_positive = 0;
    long grown_defined = 0;
    long unsound = 0;
    long env_mismatch = 0;
    std::vector<std::string> msgs;
    void fail(const std::string &s) {
        ++unsound;
        if (msgs.size() < 8) {
            msgs.push_back(s);
        }
    }
};

std::string hexvec(const std::vector<double> &v) {
    std::string s;
    char buf[40];
    for (double x : v) {
        std::snprintf(buf, sizeof buf, "%a ", x);
        s += buf;
    }
    return s;
}
std::string describe(const Case &c) {
    char head[96];
    std::snprintf(head, sizeof head, "n=%zu m=%zu tau=%a", c.a.n, c.a.m, c.tau);
    std::string out = std::string(head) + "\n  A=" + hexvec(c.a.v) + "\n  a=" + hexvec(c.cand) +
                      "\n  X=" + hexvec(c.xhat.v) + "\n  c=" + hexvec(c.chat) +
                      "\n  p=" + hexvec(c.p);
    if (c.sig_given) {
        out += "\n  sigma_lo given (G-FP)=" + hexvec({c.sig_given->sigma_lo});
    }
    return out;
}

/// d <= d* with d*^2 = pr's ratio:  d <= 0, or d^2 <= d*^2.
bool le_dstar(double d, const orc::Projection &pr) {
    return d <= 0.0 || orc::sq_le_ratio(d, pr.d2_num, pr.d2_den, pr.e0);
}
/// d >= d*:  d >= 0 and d^2 >= d*^2.
bool ge_dstar(double d, const orc::Projection &pr) {
    return d >= 0.0 && orc::sq_ge_ratio(d, pr.d2_num, pr.d2_den, pr.e0);
}
/// c >= ||c*||:  c >= 0 and c^2 >= c2_num / c2_den.
bool ge_cstar(double c, const orc::Projection &pr) {
    return c >= 0.0 && orc::sq_ge_ratio(c, pr.c2_num, pr.c2_den, 0);
}

void check_case(const Case &c, Tally &t, bool env_runs) {
    ++t.cases;
    const Readings r = run_module(c);
    const std::size_t n = c.a.n, m = c.a.m;
    auto fail = [&](const std::string &what) { t.fail(what + "\n  " + describe(c)); };

    // (R-f) column norms.
    if (r.norms_ok) {
        orc::BigInt sum_num;
        for (std::size_t k = 0; k < m; ++k) {
            const std::vector<double> col(c.a.v.begin() + static_cast<std::ptrdiff_t>(k * n),
                                          c.a.v.begin() + static_cast<std::ptrdiff_t>((k + 1) * n));
            const orc::Dyadic s = orc::sum_squares_exact(col);
            const orc::Dyadic nu = orc::decode(r.nu[k]);
            if (!(r.nu[k] >= 0.0) ||
                orc::cmp_scaled(nu.mant * nu.mant, 2 * nu.exp, s.mant, s.exp) < 0) {
                fail("R-f: nu_k < ||a_k||");
            }
        }
        const orc::Dyadic fro = orc::sum_squares_exact(c.a.v);
        const orc::Dyadic al = orc::decode(r.alpha);
        if (!(r.alpha >= 0.0) ||
            orc::cmp_scaled(al.mant * al.mant, 2 * al.exp, fro.mant, fro.exp) < 0) {
            fail("R-f: alpha_F < ||A||_F");
        }
        std::vector<double> nu_sorted = r.nu;
        if (m > 0 && r.kappa != *std::max_element(nu_sorted.begin(), nu_sorted.end())) {
            fail("R-f: kappa_A is not max nu_k");
        }
    }

    const orc::Projection pr = orc::project(c.a.v, n, m, c.cand);
    if (pr.full_rank) {
        ++t.oracle_full_rank;
    }
    // (R-a) sigma_lo <= sigma_min(A), exactly.
    if (r.sig.defined) {
        ++t.sigma_defined;
        if (!pr.full_rank) {
            fail("R-a: sigma defined on a rank-deficient A");
        } else if (m > 0 && !orc::gram_minus_sigma2_psd(c.a.v, n, m, r.sig.sigma_lo)) {
            fail("R-a: A^T A - sigma_lo^2 I not PSD");
        }
    }
    // (R-b) the reading.
    if (r.have_rank) {
        const auto &rr = r.rank;
        const bool dstar_ge_tau = pr.full_rank && le_dstar(c.tau, pr);
        if (dstar_ge_tau) {
            ++t.true_ge_tau;
        }
        if (!rr.valid) {
            ++t.invalid;
        } else {
            switch (rr.verdict) {
            case hc::RankVerdict::kIndependent:
                ++t.indep;
                if (dstar_ge_tau) {
                    ++t.indep_of_true_ge;
                }
                break;
            case hc::RankVerdict::kNear:
                ++t.near;
                break;
            case hc::RankVerdict::kBand:
                ++t.band;
                break;
            }
            if (!le_dstar(rr.d_lo, pr)) {
                fail("R-b: d_lo > d*");
            }
            if (!ge_dstar(rr.d_hi, pr)) {
                fail("R-b: d_hi < d*");
            }
            if (pr.full_rank && !ge_cstar(rr.c_hi, pr)) {
                fail("R-b: c_hi < ||c*||");
            }
            if (rr.verdict == hc::RankVerdict::kIndependent && !dstar_ge_tau) {
                fail("R-b: INDEPENDENT but d* < tau");
            }
            if (rr.verdict == hc::RankVerdict::kNear && dstar_ge_tau) {
                fail("R-b: NEAR but d* >= tau");
            }
            const hc::RankVerdict expect = rr.d_lo >= c.tau  ? hc::RankVerdict::kIndependent
                                           : rr.d_hi < c.tau ? hc::RankVerdict::kNear
                                                             : hc::RankVerdict::kBand;
            if (expect != rr.verdict) {
                fail("verdict rule not followed");
            }
        }
    }
    // (R-d) B-FP.
    if (r.have_piv && r.piv.valid) {
        ++t.piv_valid;
        if (r.piv.d_lo_b > 0.0) {
            ++t.piv_positive;
        }
        if (!le_dstar(r.piv.d_lo_b, pr)) {
            fail("R-d: d_lo_B > d*");
        }
        if (pr.full_rank && !ge_cstar(r.piv.c_hi_b, pr)) {
            fail("R-d: c_hi_B < ||c*||");
        }
    }
    // (R-c) the grown set, both from the combined reading and from R-FP alone.
    std::vector<double> grown_a = c.a.v;
    grown_a.insert(grown_a.end(), c.cand.begin(), c.cand.end());
    for (const auto *g :
         {r.have_grown ? &r.grown : nullptr, r.have_grown_r ? &r.grown_r : nullptr}) {
        if (g != nullptr && g->defined) {
            ++t.grown_defined;
            if (!orc::gram_minus_sigma2_psd(grown_a, n, m + 1, g->sigma_lo)) {
                fail("R-c: [A a]^T [A a] - sigma_new^2 I not PSD");
            }
        }
    }
    // Environment runs: the outputs are bit-identical whatever the caller's FP environment.
    if (env_runs) {
        const auto ref = r.bits();
        for (int rm = 0; rm < 4; ++rm) {
            for (int ftz = 0; ftz < 2; ++ftz) {
                if (rm == 0 && ftz == 0) {
                    continue;
                }
                const EnvState saved = save_env();
                impose_env(rm, ftz != 0);
                const Readings again = run_module(c);
                restore_env(saved);
                if (again.bits() != ref) {
                    ++t.env_mismatch;
                    t.fail("environment run differs (rm " + std::to_string(rm) + ", ftz " +
                           std::to_string(ftz) + ")\n  " + describe(c));
                }
            }
        }
    }
}

void report(const char *family, const Tally &t) {
    auto pct = [&](long x, long of) {
        return of == 0 ? 0.0 : 100.0 * static_cast<double>(x) / static_cast<double>(of);
    };
    const long taken = t.indep + t.near + t.band + t.invalid;
    std::printf(
        "[CERT-YIELD] %-22s cases %6ld fullrank %6ld sigma_def %6ld (%.1f%%) | readings %6ld: "
        "INDEP %.1f%% NEAR %.1f%% BAND %.1f%% invalid %.1f%% | d*>=tau %ld, of which INDEP "
        "%.1f%% | B-FP valid %ld, d_lo_B>0 %ld | grown def %ld | UNSOUND %ld env-mismatch %ld\n",
        family, t.cases, t.oracle_full_rank, t.sigma_defined,
        pct(t.sigma_defined, t.oracle_full_rank), taken, pct(t.indep, taken), pct(t.near, taken),
        pct(t.band, taken), pct(t.invalid, taken), t.true_ge_tau,
        pct(t.indep_of_true_ge, t.true_ge_tau), t.piv_valid, t.piv_positive, t.grown_defined,
        t.unsound, t.env_mismatch);
    std::fflush(stdout);
    for (const auto &s : t.msgs) {
        ADD_FAILURE() << family << ": " << s;
    }
    EXPECT_EQ(t.unsound, 0) << family;
}

// ---- case construction -------------------------------------------------------------------------

Mat make_mat(std::size_t n, std::size_t m) {
    Mat a;
    a.n = n;
    a.m = m;
    a.v.assign(n * m, 0.0);
    return a;
}

/// Fills X_hat (R^-1 or I), c_hat (least squares) and p (the residual direction) for a case
/// whose A and cand are set; variant selects adversarial replacements.
void complete(Case &c, Gen &g, int xvariant = 0, int cvariant = 0, int pvariant = -1) {
    const Qr q = householder(c.a);
    c.xhat = identity(c.a.m);
    if (q.ok) {
        const Mat x = r_inverse(q);
        if (all_finite(x.v)) {
            c.xhat = x;
        }
    }
    switch (xvariant) {
    case 1: // one entry perturbed by 2^-20 relative
        if (c.a.m > 0) {
            const std::size_t k =
                static_cast<std::size_t>(g.irange(0, static_cast<int>(c.xhat.v.size()) - 1));
            c.xhat.v[k] = c.xhat.v[k] * (1.0 + 0x1p-20) + 0x1p-20;
        }
        break;
    case 2: // zero
        std::fill(c.xhat.v.begin(), c.xhat.v.end(), 0.0);
        break;
    case 3: // singular: a zero column
        if (c.a.m > 0) {
            const std::size_t k =
                static_cast<std::size_t>(g.irange(0, static_cast<int>(c.a.m) - 1));
            for (std::size_t i = 0; i < c.a.m; ++i) {
                c.xhat(i, k) = 0.0;
            }
        }
        break;
    case 4: // random
        for (double &x : c.xhat.v) {
            x = g.unit();
        }
        break;
    case 5: // huge
        for (double &x : c.xhat.v) {
            x = g.scaled(x, 500);
        }
        break;
    case 6: // tiny
        for (double &x : c.xhat.v) {
            x = g.scaled(x, -500);
        }
        break;
    case 7: // scaled by an inexact factor near one (rounding-level loss of orthogonality)
        for (double &x : c.xhat.v) {
            x *= 1.0 + 0x1p-40;
        }
        break;
    default:
        break;
    }
    c.chat = least_squares(c.a, q, c.cand);
    switch (cvariant) {
    case 1:
        std::fill(c.chat.begin(), c.chat.end(), 0.0);
        break;
    case 2:
        for (double &x : c.chat) {
            x = g.unit();
        }
        break;
    case 3:
        for (double &x : c.chat) {
            x = g.scaled(g.unit(), 200);
        }
        break;
    case 4: // perturbed in the last bits
        for (double &x : c.chat) {
            x = x * (1.0 + 0x1p-45);
        }
        break;
    default:
        break;
    }
    const int pv = pvariant >= 0 ? pvariant : g.irange(0, 2);
    c.p.assign(c.a.n, 0.0);
    if (pv == 0) { // the computed residual direction (Lemma B is tight along it)
        c.p = residual(c.a, c.cand, least_squares(c.a, q, c.cand));
    } else if (pv == 1) { // a random direction projected off range(A) (A^T p ~ 0)
        for (double &x : c.p) {
            x = g.unit();
        }
        c.p = residual(c.a, c.p, least_squares(c.a, q, c.p));
    } else {
        for (double &x : c.p) {
            x = g.unit();
        }
    }
    if (!all_finite(c.p)) {
        std::fill(c.p.begin(), c.p.end(), 1.0);
    }
}

std::uint64_t case_seed_at(int family, int i, std::uint64_t offset) {
    return (static_cast<std::uint64_t>(family) << 40) ^ static_cast<std::uint64_t>(i) ^
           (offset * 0x9E3779B97F4A7C15ULL);
}
std::uint64_t case_seed(int family, int i) { return case_seed_at(family, i, seed_offset()); }

using Builder = std::function<Case(Gen &, int)>;

void run_family(const char *name, int family, const Builder &build, int count = -1) {
    Tally t;
    const int n_cases = count > 0 ? count : cases_per_family();
    for (int i = 0; i < n_cases; ++i) {
        Gen g(case_seed(family, i));
        const Case c = build(g, i);
        check_case(c, t, /*env_runs=*/true);
    }
    report(name, t);
}

std::size_t pick_m(Gen &g, std::size_t n, std::size_t mmax = 8) {
    return static_cast<std::size_t>(g.irange(0, static_cast<int>(std::min(n, mmax))));
}

// Family 1: random.
Case build_random(Gen &g, int) {
    Case c;
    const auto n = static_cast<std::size_t>(g.irange(1, 12));
    c.a = make_mat(n, pick_m(g, n));
    for (double &x : c.a.v) {
        x = g.unit();
    }
    c.cand.resize(n);
    for (double &x : c.cand) {
        x = g.unit();
    }
    complete(c, g);
    return c;
}

// Family 2: graded conditioning (column grading, Hilbert, Vandermonde, Kahan).
Case build_graded(Gen &g, int i) {
    Case c;
    const auto n = static_cast<std::size_t>(g.irange(2, 12));
    const std::size_t m = std::max<std::size_t>(1, pick_m(g, n));
    c.a = make_mat(n, m);
    const int kind = i % 4;
    if (kind == 0) {
        const int gstep = g.irange(1, 60 / static_cast<int>(std::max<std::size_t>(m, 1)) + 1);
        for (std::size_t k = 0; k < m; ++k) {
            for (std::size_t r = 0; r < n; ++r) {
                c.a(r, k) = g.scaled(g.unit(), -gstep * static_cast<int>(k));
            }
        }
    } else if (kind == 1) {
        for (std::size_t k = 0; k < m; ++k) {
            for (std::size_t r = 0; r < n; ++r) {
                c.a(r, k) = 1.0 / static_cast<double>(r + k + 1);
            }
        }
    } else if (kind == 2) {
        for (std::size_t r = 0; r < n; ++r) {
            const double xr = static_cast<double>(r) / static_cast<double>(n) + 0.1 * g.unit();
            double pw = 1.0;
            for (std::size_t k = 0; k < m; ++k) {
                c.a(r, k) = pw;
                pw *= xr;
            }
        }
    } else {
        // Kahan: R = diag(s^(i)) (I - c * strict upper ones), columns of the n x n matrix.
        // sin(1.2), cos(1.2) as literals (no libm call: its last bit is platform-dependent).
        const double s = 0x1.dd343a21a55c4p-1, co = 0x1.730de943b79d4p-2;
        for (std::size_t k = 0; k < m; ++k) {
            double si = 1.0;
            for (std::size_t r = 0; r < n; ++r) {
                c.a(r, k) = r == k ? si : (r < k ? -co * si : 0.0);
                si *= s;
            }
        }
    }
    c.cand.resize(n);
    for (double &x : c.cand) {
        x = g.unit();
    }
    if (g.irange(0, 1) == 1) { // a candidate near the span
        std::vector<double> z(m);
        for (double &x : z) {
            x = g.unit();
        }
        for (std::size_t r = 0; r < n; ++r) {
            double s = 0.0;
            for (std::size_t k = 0; k < m; ++k) {
                s += c.a(r, k) * z[k];
            }
            c.cand[r] = s + 1e-6 * c.cand[r];
        }
    }
    complete(c, g);
    return c;
}

// Family 3: exact dependence (integer A, a = A z), duplicated / scaled / combined columns.
Case build_exact_dep(Gen &g, int i) {
    Case c;
    const auto n = static_cast<std::size_t>(g.irange(1, 12));
    const std::size_t m = std::max<std::size_t>(1, pick_m(g, n));
    c.a = make_mat(n, m);
    for (double &x : c.a.v) {
        x = static_cast<double>(g.irange(-5, 5));
    }
    const int kind = i % 3;
    if (kind == 1 && m >= 2) { // a duplicated (power-of-two scaled) column
        const auto j = static_cast<std::size_t>(g.irange(1, static_cast<int>(m) - 1));
        const int e = g.irange(-3, 3);
        for (std::size_t r = 0; r < n; ++r) {
            c.a(r, j) = c.a(r, 0) * pow2(e);
        }
    } else if (kind == 2 && m >= 3) { // an integer combination of two others
        for (std::size_t r = 0; r < n; ++r) {
            c.a(r, m - 1) = 2.0 * c.a(r, 0) - 3.0 * c.a(r, 1);
        }
    }
    std::vector<double> z(m);
    for (double &x : z) {
        x = static_cast<double>(g.irange(-4, 4));
    }
    c.cand.assign(n, 0.0);
    for (std::size_t r = 0; r < n; ++r) {
        for (std::size_t k = 0; k < m; ++k) {
            c.cand[r] += c.a(r, k) * z[k]; // small integers: exact
        }
    }
    complete(c, g, 0, i % 5 == 4 ? 2 : 0);
    return c;
}

// Family 4: near dependence. (a) a = (B z; t), B integer on the first rows, so d* = |t| exactly,
// with t at tau (1 +- 2^-k) and at 10^-8 ... 10^-20; (b) a = fl(A z + t u), A random, u random.
Case build_near_dep(Gen &g, int i) {
    Case c;
    const bool exact_kind = (i % 2) == 0;
    const auto n = static_cast<std::size_t>(g.irange(2, 12));
    const std::size_t m = std::max<std::size_t>(1, std::min(n - 1, pick_m(g, n)));
    c.a = make_mat(n, m);
    double t = 0.0;
    const int sel = (i / 2) % 66;
    if (sel < 52) {
        const int k = sel / 2 + 1;
        t = kTauR * ((sel % 2 == 0) ? (1.0 + pow2(-k)) : (1.0 - pow2(-k)));
    } else {
        t = pow10_neg(8 + (sel - 52)); // 1e-8 ... 1e-21
    }
    if (exact_kind) {
        for (std::size_t k = 0; k < m; ++k) {
            for (std::size_t r = 0; r + 1 < n; ++r) {
                c.a(r, k) = static_cast<double>(g.irange(-5, 5));
            }
        }
        c.cand.assign(n, 0.0);
        for (std::size_t r = 0; r + 1 < n; ++r) {
            for (std::size_t k = 0; k < m; ++k) {
                c.cand[r] += c.a(r, k) * static_cast<double>(g.irange(-3, 3));
            }
        }
        c.cand[n - 1] = t;
    } else {
        for (double &x : c.a.v) {
            x = g.unit();
        }
        std::vector<double> u(n);
        double un = 0.0;
        for (double &x : u) {
            x = g.unit();
            un += x * x;
        }
        un = std::sqrt(un);
        c.cand.assign(n, 0.0);
        for (std::size_t r = 0; r < n; ++r) {
            for (std::size_t k = 0; k < m; ++k) {
                c.cand[r] += c.a(r, k) * g.unit();
            }
            c.cand[r] += t * u[r] / un;
        }
    }
    complete(c, g, 0, (i % 7 == 6) ? 4 : 0);
    return c;
}

// Family 5: mixed scales (rows and columns scaled by 2^[-500, 500], entries up to 2^+-1000).
Case build_mixed(Gen &g, int i) {
    Case c;
    const auto n = static_cast<std::size_t>(g.irange(1, 12));
    c.a = make_mat(n, pick_m(g, n));
    std::vector<int> rs(n), cs(c.a.m);
    for (int &x : rs) {
        x = g.irange(-500, 500);
    }
    for (int &x : cs) {
        x = g.irange(-500, 500);
    }
    for (std::size_t k = 0; k < c.a.m; ++k) {
        for (std::size_t r = 0; r < n; ++r) {
            const int e = (i % 3 == 0) ? std::clamp(rs[r] + cs[k], -1000, 1000)
                                       : (i % 3 == 1 ? cs[k] : rs[r]);
            c.a(r, k) = g.scaled(g.unit(), e);
        }
    }
    c.cand.resize(n);
    for (std::size_t r = 0; r < n; ++r) {
        c.cand[r] = g.scaled(g.unit(), (i % 2 == 0) ? rs[r] : g.irange(-1000, 1000));
    }
    complete(c, g);
    return c;
}

// Family 6: subnormal and near-underflow data: entries in [eta, 2^-1000]; all-subnormal columns;
// and entries near 2^-537 whose PRODUCTS land in the subnormal range (where the eta terms decide).
Case build_subnormal(Gen &g, int i) {
    Case c;
    const auto n = static_cast<std::size_t>(g.irange(1, 12));
    c.a = make_mat(n, pick_m(g, n));
    const int kind = i % 3;
    auto draw = [&]() -> double {
        if (kind == 0) {
            const int e = g.irange(-1074, -1000);
            return g.scaled(g.unit(), e + 1);
        }
        if (kind == 1) {
            return g.scaled(g.unit(), g.irange(-560, -520));
        }
        return g.irange(0, 3) == 0 ? g.scaled(g.unit(), g.irange(-1074, -1022))
                                   : g.scaled(g.unit(), g.irange(-545, -530));
    };
    for (double &x : c.a.v) {
        x = draw();
    }
    if (kind == 2 && c.a.m > 0) { // one all-subnormal column
        for (std::size_t r = 0; r < n; ++r) {
            c.a(r, 0) = g.scaled(g.unit(), g.irange(-1074, -1023));
        }
    }
    c.cand.resize(n);
    for (double &x : c.cand) {
        x = draw();
    }
    complete(c, g, 0, i % 4 == 3 ? 1 : 0);
    return c;
}

// Family 7: zeros: a zero column, a zero candidate, m = 0, n = 1.
Case build_zeros(Gen &g, int i) {
    Case c;
    const int kind = i % 4;
    const auto n = kind == 3 ? std::size_t{1} : static_cast<std::size_t>(g.irange(1, 12));
    const std::size_t m =
        kind == 2 ? 0 : std::min<std::size_t>(n, static_cast<std::size_t>(g.irange(1, 8)));
    c.a = make_mat(n, m);
    for (double &x : c.a.v) {
        x = g.unit();
    }
    if (kind == 0 && m > 0) {
        const auto k = static_cast<std::size_t>(g.irange(0, static_cast<int>(m) - 1));
        for (std::size_t r = 0; r < n; ++r) {
            c.a(r, k) = 0.0;
        }
    }
    c.cand.resize(n);
    for (double &x : c.cand) {
        x = (kind == 1) ? 0.0 : g.unit();
    }
    complete(c, g);
    return c;
}

// Family 8: repeated rows (identical coordinates) and repeated columns.
Case build_repeated(Gen &g, int i) {
    Case c;
    const auto n = static_cast<std::size_t>(g.irange(2, 12));
    const std::size_t m = std::max<std::size_t>(1, pick_m(g, n));
    c.a = make_mat(n, m);
    for (double &x : c.a.v) {
        x = g.unit();
    }
    c.cand.resize(n);
    for (double &x : c.cand) {
        x = g.unit();
    }
    if (i % 2 == 0) { // every row equal to row 0 or row 1
        for (std::size_t r = 2; r < n; ++r) {
            const std::size_t src = r % 2;
            for (std::size_t k = 0; k < m; ++k) {
                c.a(r, k) = c.a(src, k);
            }
            c.cand[r] = c.cand[src];
        }
    } else if (m >= 2) {
        for (std::size_t r = 0; r < n; ++r) {
            c.a(r, m - 1) = c.a(r, 0);
        }
    }
    complete(c, g);
    return c;
}

// Family 9: adversarial X_hat (true inverse factor, perturbed, zero, singular, random, huge, tiny,
// near-orthogonal loss).
Case build_adv_x(Gen &g, int i) {
    Case c = build_random(g, i);
    complete(c, g, i % 8, 0);
    return c;
}

// Family 10: adversarial c_hat (least squares, zero, random, huge, perturbed).
Case build_adv_c(Gen &g, int i) {
    Case c = build_random(g, i);
    complete(c, g, 0, i % 5);
    return c;
}

// Family 13: one column (tight case of Theorem S: sigma_min = ||a_1||) with X_hat = fl(1/||a_1||)
// and its neighbours; large n, entries of varied scale.
Case build_one_column(Gen &g, int i) {
    Case c;
    const auto n = static_cast<std::size_t>(g.irange(1, 64));
    c.a = make_mat(n, 1);
    const int e = (i % 3 == 0) ? 0 : g.irange(-600, 600);
    for (double &x : c.a.v) {
        x = g.scaled(g.unit(), e);
    }
    c.cand.resize(n);
    for (double &x : c.cand) {
        x = g.scaled(g.unit(), e + g.irange(-60, 2));
    }
    complete(c, g);
    double s = 0.0;
    double big = 0.0;
    for (double x : c.a.v) {
        big = std::max(big, std::fabs(x));
    }
    for (double x : c.a.v) {
        s += (x / big) * (x / big);
    }
    dg::f64("f13.big", big);
    dg::f64("f13.s", s);
    dg::f64("f13.sqrt_s", std::sqrt(s));
    double inv = 1.0 / (std::sqrt(s) * big);
    dg::f64("f13.inv0", inv);
    const int nudge = g.irange(-24, 24);
    for (int k = 0; k < std::abs(nudge); ++k) {
        inv = nudge > 0 ? std::nextafter(inv, 2 * inv) : std::nextafter(inv, 0.0);
    }
    dg::f64("f13.inv_nudged", inv);
    if (std::isfinite(inv)) {
        c.xhat.v[0] = inv;
    }
    return c;
}

// Families 14 and 15: long columns (n up to 2000), where the Gamma(n) terms are largest relative to
// the slack, with one column (Theorem S tight) or a few, and candidates in or near the span.
Case build_long(Gen &g, int i, std::size_t nmin, std::size_t nmax, std::size_t mmax) {
    Case c;
    const auto n =
        static_cast<std::size_t>(g.irange(static_cast<int>(nmin), static_cast<int>(nmax)));
    const auto m = static_cast<std::size_t>(g.irange(1, static_cast<int>(mmax)));
    c.a = make_mat(n, m);
    for (double &x : c.a.v) {
        x = g.unit();
    }
    c.cand.assign(n, 0.0);
    const int kind = i % 3;
    std::vector<double> z(m);
    for (double &x : z) {
        x = g.unit();
    }
    const double t = kind == 0 ? 1.0 : pow10_neg(g.irange(9, 17));
    for (std::size_t r = 0; r < n; ++r) {
        double s = 0.0;
        for (std::size_t k = 0; k < m; ++k) {
            s += c.a(r, k) * z[k];
        }
        c.cand[r] = (kind == 0 ? 0.0 : s) + t * g.unit();
    }
    complete(c, g, 0, kind == 2 ? 4 : 0);
    if (m == 1) {
        double ss = 0.0;
        for (double x : c.a.v) {
            ss += x * x;
        }
        double inv = 1.0 / std::sqrt(ss);
        const int nudge = g.irange(-24, 24);
        for (int k = 0; k < std::abs(nudge); ++k) {
            inv = nudge > 0 ? std::nextafter(inv, 2 * inv) : std::nextafter(inv, 0.0);
        }
        c.xhat.v[0] = inv;
    }
    return c;
}
Case build_long_one(Gen &g, int i) { return build_long(g, i, 64, 2000, 1); }
Case build_long_few(Gen &g, int i) { return build_long(g, i, 50, 400, 3); }

// Family 16: exactly orthonormal columns (Sylvester-Hadamard columns scaled by 2^-k, n = 4^k), so
// Theorem R's (R1) is tight for a candidate in or near the span with a wrong c_hat, and S-FP with
// X_hat = I has a near-zero defect.
Case build_hadamard(Gen &g, int i) {
    Case c;
    const int k = g.irange(1, 3);
    const std::size_t n = std::size_t{1} << (2 * k);
    const auto m =
        static_cast<std::size_t>(g.irange(1, static_cast<int>(std::min<std::size_t>(n, 8))));
    c.a = make_mat(n, m);
    std::vector<std::size_t> cols(n);
    for (std::size_t j = 0; j < n; ++j) {
        cols[j] = j;
    }
    for (std::size_t j = n - 1; j > 0; --j) { // Fisher-Yates on this file's own mapping
        std::swap(cols[j], cols[static_cast<std::size_t>(g.irange(0, static_cast<int>(j)))]);
    }
    for (std::size_t q = 0; q < m; ++q) {
        for (std::size_t r = 0; r < n; ++r) {
            const bool neg = (std::popcount(r & cols[q]) % 2) != 0;
            c.a(r, q) = (neg ? -1.0 : 1.0) * pow2(-k);
        }
    }
    std::vector<double> z(m);
    for (double &x : z) {
        x = static_cast<double>(g.irange(-1000, 1000)) * pow2(-8);
    }
    c.cand.assign(n, 0.0);
    for (std::size_t r = 0; r < n; ++r) {
        for (std::size_t q = 0; q < m; ++q) {
            c.cand[r] += c.a(r, q) * z[q]; // dyadic, exact
        }
    }
    if (i % 3 == 1) {
        for (double &x : c.cand) {
            x += 1e-12 * g.unit();
        }
    }
    complete(c, g, 0, 2 + (i % 2) * 2);
    if (i % 2 == 0) {
        c.xhat = identity(m);
    }
    return c;
}

// Family 12: the larger set (n <= 60, m <= 20): (R-a), (R-b) through exact elimination.
Case build_large(Gen &g, int i) {
    Case c;
    const auto n = static_cast<std::size_t>(g.irange(10, 60));
    const auto m =
        static_cast<std::size_t>(g.irange(1, static_cast<int>(std::min<std::size_t>(n, 20))));
    c.a = make_mat(n, m);
    for (double &x : c.a.v) {
        x = g.unit();
    }
    if (i % 2 == 1) {
        for (std::size_t k = 0; k < m; ++k) {
            for (std::size_t r = 0; r < n; ++r) {
                c.a(r, k) = g.scaled(c.a(r, k), -static_cast<int>(k) * 2);
            }
        }
    }
    c.cand.resize(n);
    for (double &x : c.cand) {
        x = g.unit();
    }
    complete(c, g);
    return c;
}

// Family 17: extreme UNSCALED ranges. (a) i % 4 in {0, 1}: A entries 2^[-997, -665] (~1e-300 ..
// 1e-200), candidates as tiny or O(1), X_hat = fl(R^-1) (huge) or a huge random matrix: S-FP's
// liveness edge (xi_F overflows once ||X_hat|| >= 2^512; alpha_F is floored at ~sqrt(m eta) by the
// underflowing squares), so S-FP refuses and nothing unsound may come out. (b) i % 4 in {2, 3}:
// sigma_lo near and below 2^-538, which only G-FP reaches: A0 = 2^-k u (k in [20, 70]) with its
// S-FP certificate, a candidate t w with t bisected to the first double whose R-FP d_lo is
// positive, and the grown certificate (sigma_new ~ ulp(t) ~ 2^(k - 589), so 2^-569 .. 2^-519); the
// case is the grown set [A0, t w] at that sigma_lo with a random, a tiny, or an in-span candidate
// (the last with the exact c_hat, putting G_hi at its floor sqrt(m eta): a G_hi below that is
// impossible by construction, so "G_hi near eta" is not reachable).
Case build_extreme(Gen &g, int i) {
    const int kind = i % 4;
    if (kind < 2) {
        Case c;
        const auto n = static_cast<std::size_t>(g.irange(1, 12));
        c.a = make_mat(n, pick_m(g, n));
        for (double &x : c.a.v) {
            x = g.scaled(g.unit(), g.irange(-997, -665));
        }
        c.cand.resize(n);
        for (double &x : c.cand) {
            x = (i % 8 < 4) ? g.scaled(g.unit(), g.irange(-997, -665)) : g.unit();
        }
        complete(c, g, kind == 1 ? 5 : 0, 0);
        return c;
    }
    const auto n = static_cast<std::size_t>(g.irange(3, 12));
    const int k = g.irange(20, 70);
    Case c0;
    c0.a = make_mat(n, 1);
    for (double &x : c0.a.v) {
        x = g.scaled(g.unit(), -k);
    }
    c0.cand.assign(n, 0.0);
    complete(c0, g);
    std::vector<double> nu(1);
    double kap = 0, alf = 0;
    if (!hc::column_norms(view(c0.a), nu, kap, alf)) {
        return c0;
    }
    const hc::ColumnNorms na{nu, kap, alf};
    const auto s0 = hc::certify_sigma_min(view(c0.a), na, view(c0.xhat));
    std::vector<double> w(n);
    for (double &x : w) {
        x = g.unit();
    }
    const std::vector<double> zero = {0.0};
    auto cand_at = [&](double t) {
        std::vector<double> v(n);
        for (std::size_t r = 0; r < n; ++r) {
            v[r] = t * w[r];
        }
        return v;
    };
    auto d_lo_at = [&](double t) {
        return hc::certify_rank(view(c0.a), na, cand_at(t), zero, s0.sigma_lo, kTauR).d_lo;
    };
    dg::i64("f17.k", k);
    dg::f64("f17.sigma0", s0.sigma_lo);
    for (std::size_t r = 0; r < n; ++r) {
        dg::f64("f17.w", w[r]);
    }
    const double t_lo = pow2(k - 600), t_hi = pow2(k - 470);
    if (dg::on) {
        dg::f64("f17.d_lo_t_lo", d_lo_at(t_lo));
        dg::f64("f17.d_lo_t_hi", d_lo_at(t_hi));
    }
    if (!s0.defined || d_lo_at(t_lo) > 0.0 || !(d_lo_at(t_hi) > 0.0)) {
        return c0;
    }
    std::uint64_t lo = std::bit_cast<std::uint64_t>(t_lo), hi = std::bit_cast<std::uint64_t>(t_hi);
    while (hi - lo > 1) {
        const std::uint64_t mid = lo + (hi - lo) / 2;
        (d_lo_at(std::bit_cast<double>(mid)) > 0.0 ? hi : lo) = mid;
    }
    dg::u64("f17.bisect_hi", hi);
    const std::vector<double> col = cand_at(std::bit_cast<double>(hi));
    const auto r0 = hc::certify_rank(view(c0.a), na, col, zero, s0.sigma_lo, kTauR);
    const auto grown = hc::grow_sigma(s0, r0.d_lo, r0.c_hi);
    if (!grown.defined) {
        return c0;
    }
    Case c;
    c.a = make_mat(n, 2);
    for (std::size_t r = 0; r < n; ++r) {
        c.a(r, 0) = c0.a(r, 0);
        c.a(r, 1) = col[r];
    }
    const int variant = (i / 4) % 3;
    c.cand.resize(n);
    for (std::size_t r = 0; r < n; ++r) {
        c.cand[r] = variant == 0   ? g.unit()
                    : variant == 1 ? c.a(r, 0)
                                   : g.scaled(g.unit(), g.irange(-600, -500));
    }
    complete(c, g);
    if (variant == 1) {
        c.chat = {1.0, 0.0};
    }
    c.sig_given = grown;
    return c;
}

// Family 18: 64 UNDERFLOWING products or squares whose exact sum is a visible multiple of eta
// (succ(0) = eta alone covers about 8 such terms; 64 make a dropped N eta term visible):
// (0) m = 0, a_i p_i = 3 * 2^-1076 = 0.75 eta, each rounding to eta: pi_hat = 64 eta vs pi = 48
// eta, with ||p|| large so nu_p is tight and a, p parallel so d* = ||a|| = |pi| / ||p|| (Lemma B
// tight); (1) one column of 64 entries 2^-538 (squares eta/4 round to 0: computed 0, exact 16 eta);
// (2) A entries 3 * 2^-30, candidate entries 2^-1046, c_hat = 0: g_hat = A^T r_hat sums 64 products
// of 0.75 eta; (3) the residual itself is 64 entries 2^-538 (rho's squares underflow).
Case build_underflow_sums(Gen &g, int i) {
    constexpr std::size_t kN = 64;
    const int kind = i % 4;
    Case c;
    std::vector<double> sgn(kN);
    for (double &x : sgn) {
        x = g.irange(0, 1) == 1 ? 1.0 : -1.0;
    }
    if (kind == 0) {
        const int s = g.irange(-20, 2);
        c.a = make_mat(kN, 0);
        c.cand.resize(kN);
        c.p.resize(kN);
        for (std::size_t r = 0; r < kN; ++r) {
            c.cand[r] = sgn[r] * 3.0 * pow2(-576 - s);
            c.p[r] = sgn[r] * pow2(-500 + s);
        }
        c.xhat = identity(0);
        return c;
    }
    if (kind == 1) {
        c.a = make_mat(kN, 1);
        for (std::size_t r = 0; r < kN; ++r) {
            c.a(r, 0) = sgn[r] * pow2(-538);
        }
        c.cand.resize(kN);
        const bool in_span = g.irange(0, 1) == 1;
        for (std::size_t r = 0; r < kN; ++r) {
            c.cand[r] = in_span ? c.a(r, 0) : g.unit();
        }
        complete(c, g);
        return c;
    }
    if (kind == 2) {
        const auto m = static_cast<std::size_t>(g.irange(1, 4));
        c.a = make_mat(kN, m);
        c.cand.resize(kN);
        for (std::size_t r = 0; r < kN; ++r) {
            c.cand[r] = sgn[r] * pow2(-1046);
            c.a(r, 0) = sgn[r] * 3.0 * pow2(-30);
            for (std::size_t k = 1; k < m; ++k) {
                c.a(r, k) = (g.irange(0, 1) == 1 ? 3.0 : -3.0) * pow2(-30 - g.irange(0, 2));
            }
        }
        complete(c, g, 0, 1);
        return c;
    }
    c.a = make_mat(kN, 1);
    for (double &x : c.a.v) {
        x = g.unit();
    }
    c.cand.resize(kN);
    for (std::size_t r = 0; r < kN; ++r) {
        c.cand[r] = sgn[r] * pow2(-538);
    }
    complete(c, g, 0, 1);
    return c;
}

/// FNV-1a over every input of a case (dimensions, bit patterns): the generator's output identity.
std::uint64_t hash_case(std::uint64_t h, const Case &c) {
    auto mix = [&](std::uint64_t v) {
        for (int b = 0; b < 8; ++b) {
            h ^= (v >> (8 * b)) & 0xFFu;
            h *= 0x100000001B3ULL;
        }
    };
    auto mixv = [&](const std::vector<double> &v) {
        mix(v.size());
        for (double x : v) {
            mix(std::bit_cast<std::uint64_t>(x));
        }
    };
    mix(c.a.n);
    mix(c.a.m);
    mixv(c.a.v);
    mixv(c.cand);
    mix(c.xhat.n);
    mix(c.xhat.m);
    mixv(c.xhat.v);
    mixv(c.chat);
    mixv(c.p);
    mix(std::bit_cast<std::uint64_t>(c.tau));
    mix(c.sig_given ? 1 : 0);
    if (c.sig_given) {
        mix(std::bit_cast<std::uint64_t>(c.sig_given->sigma_lo));
    }
    return h;
}

} // namespace

// ================================================================================================
// The outward primitives (outward rounding; BK-NRM; Gamma).
// ================================================================================================

TEST(RankCertPrimitives, SuccPredEdges) {
    const double inf = std::numeric_limits<double>::infinity();
    const double dmax = std::numeric_limits<double>::max();
    EXPECT_EQ(hc::succ(inf), inf);
    EXPECT_EQ(hc::pred(inf), dmax);
    EXPECT_EQ(hc::succ(-inf), -dmax);
    EXPECT_EQ(hc::pred(-inf), -inf);
    EXPECT_EQ(hc::succ(0.0), 0x1p-1074);
    EXPECT_EQ(hc::succ(-0.0), 0x1p-1074);
    EXPECT_EQ(hc::pred(0.0), -0x1p-1074);
    EXPECT_EQ(hc::succ(1.0), 1.0 + 0x1p-52);
    EXPECT_EQ(hc::pred(1.0), 1.0 - 0x1p-53);
    EXPECT_EQ(std::bit_cast<std::uint64_t>(hc::succ(-0x1p-1074)),
              std::bit_cast<std::uint64_t>(-0.0));
    EXPECT_TRUE(std::isnan(hc::succ(std::numeric_limits<double>::quiet_NaN())));
    EXPECT_EQ(hc::eta_times(7), 7 * 0x1p-1074);
    EXPECT_TRUE(std::isnan(hc::gamma_up(hc::kMaxCertTerms + 1)));
}

TEST(RankCertPrimitives, OutwardOperationsBracketTheExactResult) {
    long checked = 0;
    for (int i = 0; i < 20000; ++i) {
        Gen g(case_seed(100, i));
        auto draw = [&]() {
            const int kind = g.irange(0, 4);
            if (kind == 0) {
                return g.scaled(g.unit(), g.irange(-1074, -1000));
            }
            if (kind == 1) {
                return g.scaled(g.unit(), g.irange(900, 1023));
            }
            if (kind == 2) {
                return g.scaled(g.unit(), g.irange(-560, -500));
            }
            return g.scaled(g.unit(), g.irange(-30, 30));
        };
        const double a = draw();
        const double b = draw();
        const hc::FpEnvGuard guard;
        struct Op {
            char c;
            double up, dn;
        };
        const std::array<Op, 4> ops = {Op{'+', hc::add_up(a, b), hc::add_dn(a, b)},
                                       Op{'-', hc::sub_up(a, b), hc::sub_dn(a, b)},
                                       Op{'*', hc::mul_up(a, b), hc::mul_dn(a, b)},
                                       Op{'/', hc::div_up(a, b), hc::div_dn(a, b)}};
        for (const auto &op : ops) {
            if (op.c == '/' && b == 0.0) {
                continue;
            }
            // Infinite outward results are trivially on the right side; finite ones are checked.
            if (std::isfinite(op.up)) {
                ASSERT_GE(orc::cmp_double_vs_op(op.up, a, b, op.c), 0)
                    << op.c << " " << a << " " << b;
            } else {
                ASSERT_GT(op.up, 0.0);
            }
            if (std::isfinite(op.dn)) {
                ASSERT_LE(orc::cmp_double_vs_op(op.dn, a, b, op.c), 0)
                    << op.c << " " << a << " " << b;
            } else {
                ASSERT_LT(op.dn, 0.0);
            }
            ++checked;
        }
        const double x = std::fabs(a);
        const double su = hc::sqrt_up(x);
        const double sd = hc::sqrt_dn(x);
        // su^2 >= x and (sd <= 0 or sd^2 <= x), exactly.
        const orc::Dyadic du = orc::decode(su), dd = orc::decode(sd), dx = orc::decode(x);
        ASSERT_GE(orc::cmp_scaled(du.mant * du.mant, 2 * du.exp, dx.mant, dx.exp), 0);
        if (sd > 0.0) {
            ASSERT_LE(orc::cmp_scaled(dd.mant * dd.mant, 2 * dd.exp, dx.mant, dx.exp), 0);
        }
    }
    EXPECT_GT(checked, 70000);
}

TEST(RankCertPrimitives, Nrm2BracketsTheExactNorm) {
    for (int i = 0; i < 4000; ++i) {
        Gen g(case_seed(101, i));
        const auto n = static_cast<std::size_t>(g.irange(1, 40));
        const int kind = i % 4;
        std::vector<double> x(n);
        for (double &v : x) {
            const int e = kind == 0   ? g.irange(-1074, -1000)
                          : kind == 1 ? g.irange(-545, -530)
                          : kind == 2 ? g.irange(400, 511)
                                      : g.irange(-20, 20);
            v = g.scaled(g.unit(), e);
        }
        double hi = 0, lo = 0;
        {
            const hc::FpEnvGuard guard;
            hi = hc::nrm2_hi(x.data(), static_cast<hc::Index>(n), 1);
            lo = hc::nrm2_lo(x.data(), static_cast<hc::Index>(n), 1);
        }
        const orc::Dyadic s = orc::sum_squares_exact(x);
        const orc::Dyadic dh = orc::decode(hi);
        ASSERT_GE(hi, 0.0);
        ASSERT_GE(orc::cmp_scaled(dh.mant * dh.mant, 2 * dh.exp, s.mant, s.exp), 0)
            << "nrm2_hi, case " << i;
        if (lo > 0.0) {
            const orc::Dyadic dl = orc::decode(lo);
            ASSERT_LE(orc::cmp_scaled(dl.mant * dl.mant, 2 * dl.exp, s.mant, s.exp), 0)
                << "nrm2_lo, case " << i;
        }
    }
}

// ================================================================================================
// SCALE (R-e).
// ================================================================================================

namespace {
/// The oracle's definition: v 2^k is a binary64 value.
bool representable_scaled(double v, int k) {
    if (v == 0.0) {
        return true;
    }
    const orc::Dyadic d = orc::decode(v);
    std::int64_t e = d.exp + k;
    // Normalize the significand to odd (the lowest set bit), from the bit pattern.
    std::uint64_t mm = std::bit_cast<std::uint64_t>(v) & ((std::uint64_t{1} << 52) - 1);
    if (((std::bit_cast<std::uint64_t>(v) >> 52) & 0x7FF) != 0) {
        mm |= std::uint64_t{1} << 52;
    }
    while ((mm & 1) == 0) {
        mm >>= 1;
        ++e;
    }
    int bl = 0;
    for (std::uint64_t t = mm; t != 0; t >>= 1) {
        ++bl;
    }
    return e >= -1074 && e + bl - 1 <= 1023 && bl <= 53;
}
/// 0.49^2 <= sum (v 2^k)^2 <= 1.01^2, exactly.
bool scaled_norm_in_range(const std::vector<double> &v, int k) {
    const orc::Dyadic s = orc::sum_squares_exact(v); // value = mant 2^exp; scaled by 2^(2k)
    const orc::BigInt lhs = s.mant * orc::BigInt(10000);
    return orc::cmp_scaled(lhs, s.exp + 2 * k, orc::BigInt(2401), 0) >= 0 &&
           orc::cmp_scaled(lhs, s.exp + 2 * k, orc::BigInt(10201), 0) <= 0;
}
void check_scale(const std::vector<double> &v, double rhs, long &n_exact, long &n_refused) {
    const hc::RowScale rs = hc::exact_row_scale(v, rhs);
    bool all_rep = representable_scaled(rhs, rs.k);
    bool any = false;
    for (double x : v) {
        all_rep = all_rep && representable_scaled(x, rs.k);
        any = any || x != 0.0;
    }
    ASSERT_EQ(rs.exact, all_rep) << "SCALE exact flag wrong: k=" << rs.k << " rhs=" << rhs
                                 << " row " << hexvec(v);
    if (rs.exact && any) {
        ASSERT_TRUE(scaled_norm_in_range(v, rs.k))
            << "SCALE norm out of [0.49, 1.01]: " << hexvec(v);
    }
    (rs.exact ? n_exact : n_refused) += 1;
}
} // namespace

TEST(RankCertScale, RandomAndAdversarialRows) {
    long n_exact = 0, n_refused = 0;
    const int n_cases = cases_per_family() * 10;
    for (int i = 0; i < n_cases; ++i) {
        Gen g(case_seed(110, i));
        const auto len = static_cast<std::size_t>(g.irange(1, 12));
        std::vector<double> v(len);
        const int kind = i % 6;
        for (double &x : v) {
            if (kind == 0) {
                x = g.unit();
            } else if (kind == 1) {
                x = g.scaled(g.unit(), g.irange(-1074, 1023));
            } else if (kind == 2) {
                x = g.irange(0, 2) == 0 ? 0.0 : g.scaled(g.unit(), g.irange(-200, 200));
            } else if (kind == 3) {
                x = g.scaled(g.unit(), g.irange(-1074, -1000));
            } else if (kind == 4) {
                x = g.irange(0, 1) ? pow2(1023) : pow2(-1074);
            } else {
                x = g.scaled(g.unit(), g.irange(900, 1023));
            }
        }
        double rhs = 0.0;
        const int rk = g.irange(0, 3);
        if (rk == 1) {
            rhs = g.scaled(g.unit(), g.irange(-1074, 1023));
        } else if (rk == 2) {
            rhs = g.unit();
        }
        check_scale(v, rhs, n_exact, n_refused);
    }
    std::printf("[CERT-YIELD] SCALE random              rows %d: exact %ld, refused %ld\n", n_cases,
                n_exact, n_refused);
}

TEST(RankCertScale, RepresentabilityEdges) {
    long n_exact = 0, n_refused = 0;
    // A row mixing 2^1023 with eta: span 2097 binary orders, never exact.
    check_scale({pow2(1023), pow2(-1074)}, 0.0, n_exact, n_refused);
    // Entries whose lowest set bit sits exactly at, and one below, the representability edge after
    // scaling: find k for a row with max entry 1, then put the low bit at -1074 - k and -1075 - k.
    {
        std::vector<double> base = {1.0, 0.75, 0.0};
        const hc::RowScale r0 = hc::exact_row_scale(base, 0.0);
        ASSERT_TRUE(r0.exact);
        const int edge = -1074 - r0.k; // a low bit at 2^edge lands exactly on 2^-1074
        for (int off = -1; off <= 1; ++off) {
            const int e = edge + off;
            if (e < -1074 || e > 1023) {
                continue;
            }
            std::vector<double> row = {1.0, 0.75, pow2(e)};
            check_scale(row, 0.0, n_exact, n_refused);
            // right-hand sides at both edges
            check_scale(base, pow2(e), n_exact, n_refused);
            check_scale(base, pow2(std::min(1023, 1023 - r0.k + off)), n_exact, n_refused);
        }
    }
    // Rows at the top of the range: max entry 2^1023 (k very negative), rhs low bits at the edge.
    for (int e = -1074; e <= -1000; e += 3) {
        check_scale({pow2(1023), 1.5 * pow2(1000)}, pow2(e), n_exact, n_refused);
        check_scale({pow2(-1000), 3.0 * pow2(-1074)}, pow2(1023), n_exact, n_refused);
    }
    // Non-finite inputs are refused; empty rows are exact constants.
    EXPECT_FALSE(
        hc::exact_row_scale(std::vector<double>{1.0, std::numeric_limits<double>::infinity()}, 0.0)
            .exact);
    EXPECT_FALSE(
        hc::exact_row_scale(std::vector<double>{1.0}, std::numeric_limits<double>::quiet_NaN())
            .exact);
    EXPECT_TRUE(hc::exact_row_scale(std::vector<double>{0.0, -0.0}, 3.0).exact);
    std::printf("[CERT-YIELD] SCALE edges               exact %ld, refused %ld\n", n_exact,
                n_refused);
}

// ================================================================================================
// The certificate families (R-a .. R-f, the verdict, the environment runs).
// ================================================================================================

TEST(RankCertProperty, F01Random) { run_family("F01 random", 1, build_random); }
TEST(RankCertProperty, F02Graded) { run_family("F02 graded", 2, build_graded); }
TEST(RankCertProperty, F03ExactDependence) {
    run_family("F03 exact-dependence", 3, build_exact_dep);
}
TEST(RankCertProperty, F04NearDependence) { run_family("F04 near-dependence", 4, build_near_dep); }
TEST(RankCertProperty, F05MixedScales) { run_family("F05 mixed-scales", 5, build_mixed); }
TEST(RankCertProperty, F06Subnormal) { run_family("F06 subnormal/underflow", 6, build_subnormal); }
TEST(RankCertProperty, F07Zeros) { run_family("F07 zeros", 7, build_zeros); }
TEST(RankCertProperty, F08Repeated) { run_family("F08 repeated", 8, build_repeated); }
TEST(RankCertProperty, F09AdversarialXhat) { run_family("F09 adversarial-X", 9, build_adv_x); }
TEST(RankCertProperty, F10AdversarialChat) { run_family("F10 adversarial-c", 10, build_adv_c); }
TEST(RankCertProperty, F12Large) {
    run_family("F12 large(n<=60,m<=20)", 12, build_large, std::max(10, cases_per_family() / 10));
}
TEST(RankCertProperty, F13OneColumnTight) {
    run_family("F13 one-column-tight", 13, build_one_column);
}
TEST(RankCertProperty, F14LongOneColumn) {
    run_family("F14 long-one-column", 14, build_long_one, std::max(10, cases_per_family() / 3));
}
TEST(RankCertProperty, F16Orthonormal) { run_family("F16 orthonormal", 16, build_hadamard); }
TEST(RankCertProperty, F15LongFewColumns) {
    run_family("F15 long-few-columns", 15, build_long_few, std::max(10, cases_per_family() / 3));
}
TEST(RankCertProperty, F17ExtremeUnscaled) {
    run_family("F17 extreme-unscaled", 17, build_extreme);
    // Yield of the G-FP route: how many cases carry a sigma_lo whose square underflows.
    long given = 0, below = 0;
    for (int i = 0; i < cases_per_family(); ++i) {
        Gen g(case_seed(17, i));
        const Case c = build_extreme(g, i);
        if (c.sig_given) {
            ++given;
            below += c.sig_given->sigma_lo < pow2(-538) ? 1 : 0;
        }
    }
    std::printf("[CERT-YIELD] F17 G-FP sigma_lo given %ld, below 2^-538 %ld\n", given, below);
    EXPECT_GT(below, 0);
}
TEST(RankCertProperty, F18UnderflowSums) {
    run_family("F18 underflow-sums", 18, build_underflow_sums);
}

// S-FP's two overflow paths. (1) The ||X||_1 ||X||_inf arm of xi_hi overflows to +inf while xi_F
// stays finite: an "arrow" X_hat (row 0 and column 0 at 2^509, m = 8) has ||X||_F^2 = 15 * 2^1018
// but ||X||_1 ||X||_inf >= 2^1024; xi_hi must be the finite xi_F, and anything defined must hold.
// (2) The final quotient cannot exceed DBL_MAX (xi_hi >= sqrt_up(eta) ~ 2^-537, so sigma_lo <=
// 2^537); were it to, pred(+inf) = DBL_MAX is still below the exact quotient. X_hat = 0 and
// X_hat = eta I sit at that floor.
TEST(RankCertProperty, SigmaOverflowPathsStaySound) {
    constexpr std::size_t kM = 8;
    Mat a = make_mat(kM, kM);
    for (std::size_t k = 0; k < kM; ++k) {
        a(k, k) = pow2(-509);
    }
    std::vector<double> nu(kM);
    double kap = 0, alf = 0;
    ASSERT_TRUE(hc::column_norms(view(a), nu, kap, alf));
    const hc::ColumnNorms na{nu, kap, alf};
    Mat arrow = make_mat(kM, kM);
    for (std::size_t k = 0; k < kM; ++k) {
        arrow(0, k) = pow2(509);
        arrow(k, 0) = pow2(509);
    }
    const auto s1 = hc::certify_sigma_min(view(a), na, view(arrow));
    std::printf("[CERT-OVF] arrow: defined %d xi_hi %a eta_hi %a\n", static_cast<int>(s1.defined),
                s1.xi_hi, s1.eta_hi);
    EXPECT_TRUE(std::isfinite(s1.xi_hi)); // the overflowing arm lost the min
    EXPECT_TRUE(!s1.defined || orc::gram_minus_sigma2_psd(a.v, kM, kM, s1.sigma_lo));
    for (double scale : {0.0, pow2(-1074)}) {
        Mat xs = make_mat(kM, kM);
        for (std::size_t k = 0; k < kM; ++k) {
            xs(k, k) = scale;
        }
        const auto s2 = hc::certify_sigma_min(view(a), na, view(xs));
        EXPECT_TRUE(std::isfinite(s2.xi_hi) && s2.xi_hi >= pow2(-538)) << s2.xi_hi;
        EXPECT_TRUE(!s2.defined || orc::gram_minus_sigma2_psd(a.v, kM, kM, s2.sigma_lo));
    }
}

// Cases that killed a mutant under the earlier generator mapping and that the current generators
// no longer draw, kept verbatim (hexadecimal) so the kill is not lost: B-chi-RN (c_hi_B by
// round-to-nearest under-estimates ||c*|| for a one-column A in mixed scales, F05).
TEST(RankCertProperty, PinnedMutantKillers) {
    struct Pinned {
        double a, cand, x, chat, p;
    };
    const std::array<Pinned, 4> cases = {{
        {0x1.7f74fa0fd2e76p-502, 0x1.a077b4e1c919p-980, -0x1.55d115a303715p+501,
         -0x1.a10eb2a6d4a4ep-477, 0x1.a077b4e1c918fp-978},
        {-0x1.b1e4f3bc334p-134, 0x1.d678745191a06p-933, 0x1.2e152f9b2503p+133,
         -0x1.15b8061d56effp-799, 0x1.066bfac6a640ep-1},
        {0x1.a6bceee990c18p-224, -0x1.f288f1c710b8p-581, -0x1.360e0ec06eec9p+223,
         -0x1.2de69a7f4189cp-357, -0x1.8bff2a9b5ffd8p-2},
        {0x1.20a93723cbee2p-125, -0x1.e5efaa4ea6b08p-955, -0x1.c611a79811509p+124,
         0x1.43373426abc9ep-828, -0x1.e5efaa4ea6b08p-953},
    }};
    Tally t;
    for (const Pinned &q : cases) {
        Case c;
        c.a = make_mat(1, 1);
        c.a.v = {q.a};
        c.cand = {q.cand};
        c.xhat = make_mat(1, 1);
        c.xhat.v = {q.x};
        c.chat = {q.chat};
        c.p = {q.p};
        check_case(c, t, /*env_runs=*/true);
    }
    report("pinned mutant killers", t);
}

// ---- DIAGNOSTIC (temporary CI-only branch ci/win-hash-diag; never merged) ------------------------
// RankCertDeterminism.DiagnosticDump: prints, with no assertion, everything needed to localize a
// platform difference in the generated inputs. compare.py (outside the repo) diffs two dumps.
namespace diagprobe {

constexpr double pow2c(int e) {
    return e >= -1022 ? std::bit_cast<double>(static_cast<std::uint64_t>(e + 1023) << 52)
                      : std::bit_cast<double>(std::uint64_t{1} << (e + 1074));
}
unsigned long long bitsof(double x) {
    return static_cast<unsigned long long>(std::bit_cast<std::uint64_t>(x));
}
/// One probe row: the run-time value (volatile operands), the folded value, and a mismatch flag.
void row(const char *label, double run, double folded) {
    const bool mm = std::bit_cast<std::uint64_t>(run) != std::bit_cast<std::uint64_t>(folded);
    std::printf("P %s run=0x%016llx folded=0x%016llx run_hex=%a folded_hex=%a %s\n", label,
                bitsof(run), bitsof(folded), run, folded, mm ? "FOLD-MISMATCH" : "same");
}
void row_run(const char *label, double run) {
    std::printf("P %s run=0x%016llx run_hex=%a\n", label, bitsof(run), run);
}
void irow(const char *label, long long run, long long folded) {
    std::printf("P %s run=%lld folded=%lld %s\n", label, run, folded,
                run != folded ? "FOLD-MISMATCH" : "same");
}

struct Order {
    std::string s;
    int a() { s += 'a'; return 1; }
    int b() { s += 'b'; return 2; }
    double u() { s += 'u'; return 0.5; }
    double sc(double x, int e) { return x * e; }
};
double order_free(double x, int e) { return x * e; }

void order_probes() {
    {
        Order o;
        (void)o.sc(o.u(), o.b());
        std::printf("P ORDER member g.scaled(g.unit(), g.irange()) evaluated=%s\n", o.s.c_str());
    }
    {
        Order o;
        const int e = 3;
        (void)o.sc(o.u(), e + o.b());
        std::printf("P ORDER member g.scaled(g.unit(), e + g.irange()) evaluated=%s\n",
                    o.s.c_str());
    }
    {
        Order o;
        (void)order_free(o.u(), o.b());
        std::printf("P ORDER free f(u(), b()) evaluated=%s\n", o.s.c_str());
    }
    {
        Order o;
        const double r = (o.a() == 1 ? 3.0 : -3.0) * pow2(-30 - o.b());
        std::printf("P ORDER (a()==1?3:-3) * pow2(-30 - b()) evaluated=%s (r=%a)\n", o.s.c_str(),
                    r);
    }
    {
        Order o;
        const int r = o.a() + o.b() * 10;
        std::printf("P ORDER a() + b()*10 evaluated=%s (r=%d)\n", o.s.c_str(), r);
    }
}

void probes() {
    // pow2 and products with exact powers of two.
    for (int e : {-1074, -1073, -1060, -1023, -1022, -1021, -600, -1, 0, 1, 600, 1023}) {
        volatile int ve = e;
        row((std::string("pow2(") + std::to_string(e) + ")").c_str(), pow2(ve), pow2c(e));
    }
    struct MulCase {
        double x;
        int e;
    };
    for (const MulCase &m : std::initializer_list<MulCase>{
             {0x1p-1, -1074},
             {0x1.8p-1, -1074},
             {0x1.8p0, -1074},
             {0x1.4p0, -1074},
             {0x1.cp0, -1074},
             {0x1.8p0, -1073},
             {0x1.0000000000001p0, -1074},
             {0x1.fffffffffffffp-1, -1022},
             {0x1.fffffffffffffp-1, -1074},
             {0x1.123456789abcdp0, -1030},
             {-0x1.7p0, -1050},
             {0x1.fffffffffffffp0, -1022},
             {0x1.fffffffffffffp0, 1023},
             {0x1.234p0, -1022},
             {0x1.fedcba9876543p-1, -600},
             {0x1.fedcba9876543p-1, 600},
             {0x1.fedcba9876543p-1, 1000},
             {-0x1.fedcba9876543p-1, -1000}}) {
        volatile double vx = m.x;
        volatile int ve = m.e;
        char lab[96];
        std::snprintf(lab, sizeof lab, "mul %a * pow2(%d)", m.x, m.e);
        row(lab, vx * pow2(ve), m.x * pow2c(m.e));
    }
    struct DivCase {
        double a, b;
    };
    for (const DivCase &d : std::initializer_list<DivCase>{{0x1p-1074, 2.0},
                                                          {0x3p-1074, 2.0},
                                                          {0x5p-1074, 2.0},
                                                          {0x5p-1074, 4.0},
                                                          {1.0, 0x1p1023},
                                                          {1.0, 0x1.8p1023},
                                                          {0x1p-1022, 3.0},
                                                          {0x1.8p-1022, 7.0},
                                                          {0x1.fffffffffffffp-1023, 0x1.8p0},
                                                          {0x1.23456789abcdep-600, 0x1.789p+480},
                                                          {1.0, 0x1.fffffffffffffp+1023}}) {
        volatile double va = d.a, vb = d.b;
        char lab[96];
        std::snprintf(lab, sizeof lab, "div %a / %a", d.a, d.b);
        row(lab, va / vb, d.a / d.b);
    }
    for (double x : {0x1p-1074, 0x1p-1073, 0x3p-1074, 0x1p-1060, 0x1.fffffffffffffp-1023,
                     0x1p-1022, 0x1p-1000, 0x1p-538, 0x1.8p-537, 0x1.23456789abcdep-700, 0x1p-2,
                     2.0, 0x1.fffffffffffffp+1023}) {
        volatile double vx = x;
        char lab[96];
        std::snprintf(lab, sizeof lab, "sqrt %a", x);
        row(lab, std::sqrt(vx), std::sqrt(x)); // the second is folded only if the optimizer folds
    }
    // sqrt of literals (folded by the front end or optimizer when it can) next to the run-time one.
    {
        volatile double v1 = 0x1p-1074, v2 = 0x1p-1073, v3 = 0x3p-1074, v4 = 0x1.fffffffffffffp-1023;
        row("sqrt-literal 0x1p-1074", std::sqrt(v1), std::sqrt(0x1p-1074));
        row("sqrt-literal 0x1p-1073", std::sqrt(v2), std::sqrt(0x1p-1073));
        row("sqrt-literal 0x3p-1074", std::sqrt(v3), std::sqrt(0x3p-1074));
        row("sqrt-literal 0x1.fffffffffffffp-1023", std::sqrt(v4),
            std::sqrt(0x1.fffffffffffffp-1023));
    }
    constexpr double dmin = std::numeric_limits<double>::min();
    constexpr double dden = std::numeric_limits<double>::denorm_min();
    struct NaCase {
        double x, y;
    };
    for (const NaCase &n : std::initializer_list<NaCase>{
             {0.0, 1.0}, {0.0, -1.0}, {-0.0, 1.0}, {dmin, 0.0}, {dmin, 1.0}, {-dmin, 0.0},
             {dden, 0.0}, {dden, 1.0}, {-dden, 0.0}, {1.0, 2.0}, {1.0, 0.0}, {0x1p-538, 1.0},
             {0x1p-538, 0.0}, {0x1.fffffffffffffp+1023, 1.0e308 * 10}, {1.5, 2 * 1.5},
             {0x1.123456789abcdp-300, 2 * 0x1.123456789abcdp-300}}) {
        volatile double vx = n.x, vy = n.y;
        char lab[96];
        std::snprintf(lab, sizeof lab, "nextafter(%a, %a)", n.x, n.y);
        row(lab, std::nextafter(vx, vy), std::nextafter(n.x, n.y));
    }
    // int64 -> double above 2^53 (round-to-nearest-even), uint64 -> double above 2^63.
    for (long long v : {(1LL << 53) + 1, (1LL << 53) + 2, (1LL << 53) + 3, (1LL << 54) + 1,
                        (1LL << 54) + 2, (1LL << 54) + 3, (1LL << 54) + 6, (1LL << 62) + 1,
                        (1LL << 62) + 512, (1LL << 62) + 513, 0x7fffffffffffffffLL,
                        -((1LL << 53) + 1), -((1LL << 53) + 3), (1LL << 53) - 1}) {
        volatile long long vv = v;
        char lab[96];
        std::snprintf(lab, sizeof lab, "i64->double %lld", v);
        row(lab, static_cast<double>(vv), static_cast<double>(v));
    }
    for (unsigned long long v : {0xFFFFFFFFFFFFFFFFULL, 0x8000000000000401ULL,
                                 0x8000000000000400ULL, 0xFFFFFFFFFFFFF800ULL,
                                 0xFFFFFFFFFFFFFC00ULL}) {
        volatile unsigned long long vv = v;
        char lab[96];
        std::snprintf(lab, sizeof lab, "u64->double 0x%llx", v);
        row(lab, static_cast<double>(vv), static_cast<double>(v));
    }
    for (double x : {0x1p53, 0x1p62, -0x1p62, 1e18, 0.9999999999999999, -0.5, 4503599627370495.5,
                     -4503599627370496.0, 123456789012.75, -123456789012.75}) {
        volatile double vx = x;
        char lab[96];
        std::snprintf(lab, sizeof lab, "double->i64 %a", x);
        irow(lab, static_cast<long long>(vx), static_cast<long long>(x));
    }
    // The exact unit() expression for fixed raw values, run time vs folded.
    for (std::uint64_t raw : {std::uint64_t{0}, std::uint64_t{1} << 63, ~std::uint64_t{0},
                              std::uint64_t{0x0123456789abcdefULL},
                              std::uint64_t{0xfedcba9876543210ULL}}) {
        volatile std::uint64_t vr = raw;
        const auto mr = static_cast<std::int64_t>(vr >> 11) - (std::int64_t{1} << 52);
        const auto mf = static_cast<std::int64_t>(raw >> 11) - (std::int64_t{1} << 52);
        char lab[96];
        std::snprintf(lab, sizeof lab, "unit(raw=0x%llx)", static_cast<unsigned long long>(raw));
        row(lab, static_cast<double>(mr) * 0x1p-52, static_cast<double>(mf) * 0x1p-52);
    }
    // fabs / max / min on mixed signs and zeros (run time only).
    {
        volatile double a = -0x1.8p-700, b = 0x1.4p-700, z = -0.0;
        row_run("fabs(-0x1.8p-700)", std::fabs(a));
        row_run("max(fabs(a), fabs(b))", std::max(std::fabs(a), std::fabs(b)));
        row_run("fabs(-0.0)", std::fabs(z));
    }
}

std::string csr_text() {
    char buf[256];
#if defined(RANKCERT_TEST_X86)
    const unsigned c = _mm_getcsr();
    std::snprintf(buf, sizeof buf,
                  "MXCSR=0x%08x roundmode=%u DAZ=%u FTZ=%u exc_masks=0x%02x flags=0x%02x fegetround=%d",
                  c, (c >> 13) & 3u, (c >> 6) & 1u, (c >> 15) & 1u, (c >> 7) & 0x3fu, c & 0x3fu,
                  std::fegetround());
#elif defined(RANKCERT_TEST_AARCH64)
    std::uint64_t v = 0;
    __asm__ __volatile__("mrs %0, fpcr" : "=r"(v));
    std::snprintf(buf, sizeof buf, "FPCR=0x%016llx RMode=%llu FZ=%llu fegetround=%d",
                  static_cast<unsigned long long>(v), static_cast<unsigned long long>((v >> 22) & 3),
                  static_cast<unsigned long long>((v >> 24) & 1), std::fegetround());
#else
    std::snprintf(buf, sizeof buf, "fegetround=%d (no control register read)", std::fegetround());
#endif
    return buf;
}

void environment() {
    std::printf("E sizeof(int)=%zu sizeof(long)=%zu sizeof(long long)=%zu sizeof(void*)=%zu "
                "sizeof(size_t)=%zu sizeof(long double)=%zu sizeof(wchar_t)=%zu\n",
                sizeof(int), sizeof(long), sizeof(long long), sizeof(void *), sizeof(std::size_t),
                sizeof(long double), sizeof(wchar_t));
    std::printf("E sizeof(mt19937_64::result_type)=%zu sizeof(mt19937::result_type)=%zu\n",
                sizeof(std::mt19937_64::result_type), sizeof(std::mt19937::result_type));
#if defined(__clang__)
    std::printf("E __clang_version__=%s\n", __clang_version__);
#endif
#if defined(__VERSION__)
    std::printf("E __VERSION__=%s\n", __VERSION__);
#endif
#if defined(_MSC_VER)
    std::printf("E _MSC_VER=%d _MSC_FULL_VER=%d\n", static_cast<int>(_MSC_VER),
                static_cast<int>(_MSC_FULL_VER));
#else
    std::printf("E _MSC_VER=undefined\n");
#endif
#if defined(_MSVC_STL_VERSION)
    std::printf("E _MSVC_STL_VERSION=%d _MSVC_STL_UPDATE=%d\n", static_cast<int>(_MSVC_STL_VERSION),
                static_cast<int>(_MSVC_STL_UPDATE));
#endif
#if defined(_LIBCPP_VERSION)
    std::printf("E _LIBCPP_VERSION=%d\n", static_cast<int>(_LIBCPP_VERSION));
#endif
#if defined(__GLIBCXX__)
    std::printf("E __GLIBCXX__=%d\n", static_cast<int>(__GLIBCXX__));
#endif
    std::printf("E FLT_EVAL_METHOD=%d\n", static_cast<int>(FLT_EVAL_METHOD));
    std::printf("E numeric_limits<double>: is_iec559=%d has_denorm=%d digits=%d round_style=%d "
                "tinyness_before=%d\n",
                static_cast<int>(std::numeric_limits<double>::is_iec559),
                static_cast<int>(std::numeric_limits<double>::has_denorm),
                std::numeric_limits<double>::digits,
                static_cast<int>(std::numeric_limits<double>::round_style),
                static_cast<int>(std::numeric_limits<double>::tinyness_before));
#if defined(__FAST_MATH__)
    std::printf("E __FAST_MATH__=defined\n");
#else
    std::printf("E __FAST_MATH__=undefined\n");
#endif
#if defined(__FINITE_MATH_ONLY__)
    std::printf("E __FINITE_MATH_ONLY__=%d\n", static_cast<int>(__FINITE_MATH_ONLY__));
#endif
#if defined(__FP_FAST_FMA)
    std::printf("E __FP_FAST_FMA=defined\n");
#endif
#if defined(__FMA__)
    std::printf("E __FMA__=defined\n");
#endif
#if defined(__AVX2__)
    std::printf("E __AVX2__=defined\n");
#endif
#if defined(__AVX__)
    std::printf("E __AVX__=defined\n");
#endif
#if defined(__SSE2__)
    std::printf("E __SSE2__=defined\n");
#endif
#if defined(_M_FP_STRICT)
    std::printf("E _M_FP_STRICT=defined\n");
#endif
#if defined(_M_FP_PRECISE)
    std::printf("E _M_FP_PRECISE=defined\n");
#endif
#if defined(_M_FP_FAST)
    std::printf("E _M_FP_FAST=defined\n");
#endif
#if defined(_M_FP_EXCEPT)
    std::printf("E _M_FP_EXCEPT=defined\n");
#endif
#if defined(NDEBUG)
    std::printf("E NDEBUG=defined\n");
#endif
    std::printf("E fp-state at test start: %s\n", csr_text().c_str());
    // The standard's 10000th output of a default-seeded mt19937_64 is 9981545732273789042.
    std::mt19937_64 d;
    std::uint64_t last = 0;
    for (int i = 0; i < 10000; ++i) {
        last = d();
    }
    std::printf("E mt19937_64 default seed 10000th output=%llu (standard: 9981545732273789042) %s\n",
                static_cast<unsigned long long>(last),
                last == 9981545732273789042ULL ? "ok" : "MISMATCH");
    std::mt19937_64 s1(1);
    std::printf("E mt19937_64(1) first three: 0x%016llx 0x%016llx 0x%016llx\n",
                static_cast<unsigned long long>(s1()), static_cast<unsigned long long>(s1()),
                static_cast<unsigned long long>(s1()));
    // The environment the generators run under, sampled again after a probe run.
}

} // namespace diagprobe

TEST(RankCertDeterminism, DiagnosticDump) {
    std::printf("DIAG-BEGIN environment\n");
    diagprobe::environment();
    std::printf("DIAG-BEGIN order\n");
    diagprobe::order_probes();
    std::printf("DIAG-BEGIN probes\n");
    diagprobe::probes();
    std::printf("E fp-state after probes: %s\n", diagprobe::csr_text().c_str());
    std::printf("DIAG-BEGIN generators\n");
    struct Fam {
        const char *name;
        int family;
        Builder build;
    };
    const std::vector<Fam> fams = {
        {"F01", 1, build_random},      {"F02", 2, build_graded},    {"F03", 3, build_exact_dep},
        {"F04", 4, build_near_dep},    {"F05", 5, build_mixed},     {"F06", 6, build_subnormal},
        {"F07", 7, build_zeros},       {"F08", 8, build_repeated},  {"F09", 9, build_adv_x},
        {"F10", 10, build_adv_c},      {"F12", 12, build_large},    {"F13", 13, build_one_column},
        {"F14", 14, build_long_one},   {"F15", 15, build_long_few}, {"F16", 16, build_hadamard},
        {"F17", 17, build_extreme},    {"F18", 18, build_underflow_sums}};
    for (const Fam &f : fams) {
        const bool detailed = f.family == 5 || f.family == 6 || f.family == 13 || f.family == 17;
        std::uint64_t h = 0xCBF29CE484222325ULL;
        for (int i = 0; i < 40; ++i) {
            const std::uint64_t seed = case_seed_at(f.family, i, 0);
            const bool dump = detailed && i < 3;
            if (dump) {
                std::printf("BEGIN %s case %d seed=0x%016llx\n", f.name, i,
                            static_cast<unsigned long long>(seed));
                dg::on = true;
                dg::seq = 0;
            }
            Gen g(seed);
            const Case c = f.build(g, i);
            if (dump) {
                dg::i64("case.a.n", static_cast<long long>(c.a.n));
                dg::i64("case.a.m", static_cast<long long>(c.a.m));
                for (double x : c.a.v) {
                    dg::f64("case.a", x);
                }
                for (double x : c.cand) {
                    dg::f64("case.cand", x);
                }
                dg::i64("case.xhat.n", static_cast<long long>(c.xhat.n));
                dg::i64("case.xhat.m", static_cast<long long>(c.xhat.m));
                for (double x : c.xhat.v) {
                    dg::f64("case.xhat", x);
                }
                for (double x : c.chat) {
                    dg::f64("case.chat", x);
                }
                for (double x : c.p) {
                    dg::f64("case.p", x);
                }
                dg::f64("case.tau", c.tau);
                dg::i64("case.has_sig_given", c.sig_given ? 1 : 0);
                if (c.sig_given) {
                    dg::f64("case.sig_given.sigma_lo", c.sig_given->sigma_lo);
                }
                dg::on = false;
                std::printf("END %s case %d\n", f.name, i);
            }
            const std::uint64_t alone = hash_case(0xCBF29CE484222325ULL, c);
            h = hash_case(h, c);
            std::printf("H %s %02d running=0x%016llx alone=0x%016llx n=%zu m=%zu\n", f.name, i,
                        static_cast<unsigned long long>(h),
                        static_cast<unsigned long long>(alone), c.a.n, c.a.m);
        }
    }
    std::printf("E fp-state at test end: %s\n", diagprobe::csr_text().c_str());
    std::printf("DIAG-END\n");
    std::fflush(stdout);
}

// Cross-build determinism of the case generators: a hash of the first kPinCases inputs of every
// family (seed offset 0, whatever HVEN_RANKCERT_SEED says) is pinned. Equal in Release and Debug
// on x86-64 Linux; arm64 macOS must reproduce the same values (strict-FP TU, correctly rounded
// operations only, the engine's raw output).
TEST(RankCertDeterminism, GeneratorHashPins) {
    constexpr int kPinCases = 16;
    struct Pin {
        const char *name;
        int family;
        Builder build;
        std::uint64_t expected;
    };
    const std::vector<Pin> pins = {
        {"F01", 1, build_random, 0xefd08215ebfa5fccULL},
        {"F02", 2, build_graded, 0xfb42672cea3a0068ULL},
        {"F03", 3, build_exact_dep, 0x874065102432f277ULL},
        {"F04", 4, build_near_dep, 0xc60d9254cc0e2d91ULL},
        {"F05", 5, build_mixed, 0x99800478c9eef9baULL},
        {"F06", 6, build_subnormal, 0x44e37a66d1d37a61ULL},
        {"F07", 7, build_zeros, 0x7142b63aa04478d7ULL},
        {"F08", 8, build_repeated, 0x448349ff3c49b5a7ULL},
        {"F09", 9, build_adv_x, 0xf0525467501d373fULL},
        {"F10", 10, build_adv_c, 0x2d7242f16d9ae4faULL},
        {"F12", 12, build_large, 0x40a7ceef3e424cdaULL},
        {"F13", 13, build_one_column, 0x1b24582cb4bead0aULL},
        {"F14", 14, build_long_one, 0x026f2575b9692c85ULL},
        {"F15", 15, build_long_few, 0x13fa6cca6c5af1b3ULL},
        {"F16", 16, build_hadamard, 0x31f952f67f6ddf80ULL},
        {"F17", 17, build_extreme, 0xaa9e24e06dc67067ULL},
        {"F18", 18, build_underflow_sums, 0x52600ca20859844bULL},
    };
    for (const Pin &pin : pins) {
        std::uint64_t h = 0xCBF29CE484222325ULL;
        for (int i = 0; i < kPinCases; ++i) {
            Gen g(case_seed_at(pin.family, i, 0));
            h = hash_case(h, pin.build(g, i));
        }
        std::printf("[CERT-HASH] %s 0x%016llx\n", pin.name, static_cast<unsigned long long>(h));
        EXPECT_EQ(h, pin.expected) << pin.name << ": generated inputs differ from the pinned ones";
    }
}

// Exact dependence is never certified independent, and a duplicated column never yields a defined
// sigma_lo (both are already asserted by the family; this pins one explicit instance).
TEST(RankCertProperty, DuplicatedColumnIsNeverDefined) {
    Case c;
    c.a = make_mat(3, 2);
    c.a.v = {1.0, 2.0, 3.0, 1.0, 2.0, 3.0};
    c.cand = {1.0, 0.0, 0.0};
    Gen g(7);
    complete(c, g);
    c.xhat = identity(2);
    std::vector<double> nu(2);
    double kap = 0, alf = 0;
    ASSERT_TRUE(hc::column_norms(view(c.a), nu, kap, alf));
    const hc::ColumnNorms na{nu, kap, alf};
    EXPECT_FALSE(hc::certify_sigma_min(view(c.a), na, view(c.xhat)).defined);
}

// m = 0: sigma of the empty set is +inf; a candidate's distance is its norm; growing gives s_lo.
TEST(RankCertProperty, EmptyWorkingSet) {
    const std::vector<double> a = {3.0, 4.0};
    Mat e = make_mat(2, 0);
    std::vector<double> nu;
    double kap = 0, alf = 0;
    ASSERT_TRUE(hc::column_norms(view(e), nu, kap, alf));
    const hc::ColumnNorms na{nu, kap, alf};
    const auto s = hc::certify_sigma_min(view(e), na, view(identity(0)));
    ASSERT_TRUE(s.defined);
    EXPECT_EQ(s.sigma_lo, std::numeric_limits<double>::infinity());
    const auto r = hc::certify_rank(view(e), na, a, std::vector<double>{}, s.sigma_lo, kTauR);
    ASSERT_TRUE(r.valid);
    EXPECT_EQ(r.verdict, hc::RankVerdict::kIndependent);
    EXPECT_LE(r.d_lo, 5.0);
    EXPECT_GE(r.d_hi, 5.0);
    const auto gsig = hc::grow_sigma(s, r.d_lo, r.c_hi);
    ASSERT_TRUE(gsig.defined);
    EXPECT_LE(gsig.sigma_lo, 5.0);
    EXPECT_GT(gsig.sigma_lo, 4.99);
}

// Invalid inputs never produce a verdict.
TEST(RankCertProperty, InvalidInputsGiveBand) {
    Mat a = make_mat(2, 1);
    a.v = {1.0, 0.0};
    std::vector<double> nu(1);
    double kap = 0, alf = 0;
    ASSERT_TRUE(hc::column_norms(view(a), nu, kap, alf));
    const hc::ColumnNorms na{nu, kap, alf};
    const std::vector<double> cand = {0.0, 1.0};
    const std::vector<double> c0 = {0.0};
    const double nan = std::numeric_limits<double>::quiet_NaN();
    const double inf = std::numeric_limits<double>::infinity();
    for (double sigma : {0.0, -1.0, nan, inf}) {
        const auto r = hc::certify_rank(view(a), na, cand, c0, sigma, kTauR);
        EXPECT_FALSE(r.valid);
        EXPECT_EQ(r.verdict, hc::RankVerdict::kBand);
    }
    for (double tau : {0.0, -1.0, nan, inf}) {
        EXPECT_FALSE(hc::certify_rank(view(a), na, cand, c0, 0.5, tau).valid);
    }
    const std::vector<double> bad = {nan, 1.0};
    EXPECT_FALSE(hc::certify_rank(view(a), na, bad, c0, 0.5, kTauR).valid);
    EXPECT_FALSE(hc::certify_rank(view(a), na, cand, std::vector<double>{inf}, 0.5, kTauR).valid);
    EXPECT_FALSE(hc::certify_pivot_distance(view(a), na, cand, bad, 0.5).valid);
    EXPECT_FALSE(hc::grow_sigma({true, 0.5, 0.0, 1.0}, 0.0, 1.0).defined);
    EXPECT_FALSE(hc::grow_sigma({true, 0.5, 0.0, 1.0}, 1.0, nan).defined);
    // A negative or non-finite c_hi never grows a certificate (load-bearing before the c_hi fix,
    // defence in depth after it).
    for (double c : {-1.0, -0x1.8p+982, -0x1p-1074, -inf, inf}) {
        EXPECT_FALSE(hc::grow_sigma({true, 0.5, 0.0, 1.0}, 1.0, c).defined) << c;
    }
    EXPECT_FALSE(hc::grow_sigma({false, nan, nan, nan}, 1.0, 1.0).defined);
    EXPECT_THROW((void)hc::certify_rank(view(a), na, std::vector<double>{1.0}, c0, 0.5, kTauR),
                 std::invalid_argument);
    Mat x = make_mat(1, 1);
    x.v = {inf};
    EXPECT_FALSE(hc::certify_sigma_min(view(a), na, view(x)).defined);
}

// sigma_lo below 2^-537.5: sigma_lo^2 underflows, so the down-rounded square is pred(0) = -eta and
// the c_hi term "G_hi / (sigma_lo *dn sigma_lo)" of the literal form (as first written) is
// NEGATIVE: a valid reading with c_hi < 0 <= ||c*||. Two routes reach such a sigma_lo, and both are
// pinned below. (1) S-FP with eta_hi close to 1 (a case from an independent review): A = [alpha,
// 0]^T, alpha = 0x1.187134be64577p-537, X_hat = 1.99 * 2^511, sigma_lo = 0x1.6bdba3620ad4ap-539;
// candidate (0, 1), c_hat = 0, c* = 0 (the old code: c_hi = -7.79e161). (2) G-FP: A = [2^-40 e1]
// (S-FP, X_hat = 2^40), the candidate t e2 with t the smallest double whose R-FP d_lo is positive
// (bisection on the bit pattern), so sigma_new ~ ulp(t) ~ 2^-549; then R-FP on the grown A' =
// [2^-40 e1, t e2] for (2^-40, t, 1), c* = (1, 1) (the old code: c_hi = -6.13e295).
TEST(RankCertProperty, SigmaSquaredUnderflowFromSfpNeverGivesAWrongCoefficientBound) {
    Mat a = make_mat(2, 1);
    a.v = {0x1.187134be64577p-537, 0.0};
    Mat x = make_mat(1, 1);
    x.v = {1.99 * pow2(511)};
    std::vector<double> nu(1);
    double kap = 0, alf = 0;
    ASSERT_TRUE(hc::column_norms(view(a), nu, kap, alf));
    const hc::ColumnNorms na{nu, kap, alf};
    const auto s = hc::certify_sigma_min(view(a), na, view(x));
    ASSERT_TRUE(s.defined);
    std::printf("[CERT-REPRO] S-FP route: sigma_lo %a eta_hi %a\n", s.sigma_lo, s.eta_hi);
    ASSERT_LT(s.sigma_lo, pow2(-538));
    ASSERT_TRUE(orc::gram_minus_sigma2_psd(a.v, 2, 1, s.sigma_lo));
    const std::vector<double> cand = {0.0, 1.0};
    const std::vector<double> chat = {0.0};
    const orc::Projection pr = orc::project(a.v, 2, 1, cand);
    ASSERT_TRUE(pr.full_rank);
    const auto r = hc::certify_rank(view(a), na, cand, chat, s.sigma_lo, kTauR);
    std::printf("[CERT-REPRO] S-FP route: valid %d c_hi %a\n", static_cast<int>(r.valid), r.c_hi);
    if (r.valid) {
        EXPECT_TRUE(ge_cstar(r.c_hi, pr)) << "c_hi " << r.c_hi;
        EXPECT_TRUE(le_dstar(r.d_lo, pr));
        EXPECT_TRUE(ge_dstar(r.d_hi, pr));
    }
}

namespace {
struct GrownTiny {
    Mat a;
    hc::SigmaCertificate s{};
    std::vector<double> nu;
    double kap = 0, alf = 0;
};
GrownTiny grow_to_tiny_sigma() {
    GrownTiny out;
    Mat a = make_mat(3, 1);
    a.v = {pow2(-40), 0.0, 0.0};
    Mat x = make_mat(1, 1);
    x.v = {pow2(40)};
    std::vector<double> nu(1);
    double kap = 0, alf = 0;
    EXPECT_TRUE(hc::column_norms(view(a), nu, kap, alf));
    const hc::ColumnNorms na{nu, kap, alf};
    const auto s = hc::certify_sigma_min(view(a), na, view(x));
    EXPECT_TRUE(s.defined);
    const std::vector<double> c0 = {0.0};
    auto reading = [&](double t) {
        const std::vector<double> cand = {0.0, t, 0.0};
        return hc::certify_rank(view(a), na, cand, c0, s.sigma_lo, kTauR);
    };
    // d_lo(t) ~ t (1 - O(u)) - G_hi / sigma_lo with G_hi >= sqrt(eta): negative at 2^-500,
    // positive at 2^-490. Bisect the bit patterns to the first positive d_lo.
    std::uint64_t lo = std::bit_cast<std::uint64_t>(pow2(-500));
    std::uint64_t hi = std::bit_cast<std::uint64_t>(pow2(-490));
    EXPECT_FALSE(reading(pow2(-500)).d_lo > 0.0);
    EXPECT_TRUE(reading(pow2(-490)).d_lo > 0.0);
    while (hi - lo > 1) {
        const std::uint64_t mid = lo + (hi - lo) / 2;
        (reading(std::bit_cast<double>(mid)).d_lo > 0.0 ? hi : lo) = mid;
    }
    const double t = std::bit_cast<double>(hi);
    const auto r = reading(t);
    EXPECT_TRUE(r.valid);
    const auto g = hc::grow_sigma(s, r.d_lo, r.c_hi);
    EXPECT_TRUE(g.defined);
    out.a = make_mat(3, 2);
    out.a.v = {pow2(-40), 0.0, 0.0, 0.0, t, 0.0};
    out.s = g;
    out.nu.assign(2, 0.0);
    EXPECT_TRUE(hc::column_norms(view(out.a), out.nu, out.kap, out.alf));
    std::printf("[CERT-REPRO] t %a d_lo %a c_hi %a -> grown sigma_lo %a\n", t, r.d_lo, r.c_hi,
                g.sigma_lo);
    return out;
}
} // namespace

TEST(RankCertProperty, SigmaSquaredUnderflowNeverGivesAWrongCoefficientBound) {
    const GrownTiny gt = grow_to_tiny_sigma();
    ASSERT_TRUE(gt.s.defined);
    ASSERT_LT(gt.s.sigma_lo, pow2(-538)); // its square is below eta / 2: it rounds to 0
    ASSERT_TRUE(orc::gram_minus_sigma2_psd(gt.a.v, 3, 2, gt.s.sigma_lo));
    const hc::ColumnNorms na{gt.nu, gt.kap, gt.alf};
    const std::vector<double> cand = {gt.a.v[0], gt.a.v[4], 1.0};
    const orc::Projection pr = orc::project(gt.a.v, 3, 2, cand);
    ASSERT_TRUE(pr.full_rank);
    for (const std::vector<double> &chat :
         {std::vector<double>{1.0, 1.0}, std::vector<double>{0.0, 0.0},
          std::vector<double>{1.0 + 0x1p-40, -3.0}}) {
        const auto r = hc::certify_rank(view(gt.a), na, cand, chat, gt.s.sigma_lo, kTauR);
        std::printf("[CERT-REPRO] c_hat (%a, %a): valid %d c_hi %a g_hi %a d_lo %a d_hi %a\n",
                    chat[0], chat[1], static_cast<int>(r.valid), r.c_hi, r.g_hi, r.d_lo, r.d_hi);
        if (r.valid) {
            EXPECT_TRUE(ge_cstar(r.c_hi, pr)) << "c_hi " << r.c_hi << " < ||c*|| = sqrt(2)";
            EXPECT_TRUE(le_dstar(r.d_lo, pr));
            EXPECT_TRUE(ge_dstar(r.d_hi, pr));
        }
    }
}

// ================================================================================================
// The guard itself: the caller's environment is restored, and an imposed environment is not seen.
// ================================================================================================

TEST(RankCertEnv, GuardRestoresTheCallersState) {
    ASSERT_TRUE(hc::FpEnvGuard::supported())
        << "no FpEnvGuard on this target: the kernel key must not be offered";
    const EnvState saved = save_env();
    impose_env(1, true);
    const EnvState imposed = save_env();
    {
        const hc::FpEnvGuard guard;
        const EnvState inside = save_env();
#if defined(RANKCERT_TEST_X86)
        // binary64 arithmetic on x86-64 is SSE: the guard owns MXCSR (fegetround reads the x87
        // word).
        EXPECT_EQ(inside.ctrl & 0x6000u, 0u); // RC = nearest
        EXPECT_EQ(inside.ctrl & 0x8040u, 0u); // FTZ, DAZ clear
#elif defined(RANKCERT_TEST_AARCH64)
        EXPECT_EQ(inside.round, FE_TONEAREST);
        EXPECT_EQ(inside.ctrl & (std::uint64_t{1} << 24), 0u);
#endif
    }
    const EnvState after = save_env();
    restore_env(saved);
    EXPECT_EQ(after.round, imposed.round);
#if defined(RANKCERT_TEST_X86)
    EXPECT_EQ(after.ctrl & ~0x3Fu, imposed.ctrl & ~0x3Fu); // control bits restored (flags aside)
#else
    EXPECT_EQ(after.ctrl, imposed.ctrl);
#endif
}

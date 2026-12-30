// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// The arithmetic on the quadratic model that the active-set kernel uses
// (detail/qp/kernel/descent_certificate.h), tested against an EXACT oracle
// (qp/support/cert_exact_oracle.h: big-integer arithmetic on the decoded bit patterns; every
// quantity compared here -- the model q(x) = g^T x + 1/2 x^T H x at stored doubles, slopes,
// curvatures -- is a dyadic rational, decided with no floating-point operation and no tolerance).
//
// Statements, per case:
//   (a) the rounded step: x+_j is fl(x_j + fl(alpha d_j)), clamped to the box; a snapped
//       coordinate equals its bound; a copied one (d_j = 0) is x_j bitwise;
//   (b) |g_hat - (g + H x)| <= eps_g and |h_d - H d| <= eps_h componentwise;
//   (c) gamma = (g + H x)^T d <= gamma_hi and kappa_lo <= kappa = d^T H d <= kappa_hi, with
//       kappa_lo = kappa_hi = 0 exactly where kappa is 0. Where H is not symmetric gamma is
//       g^T d + x^T (H d), the sum that the module names;
// plus the environment runs: every output bit-identical when the caller has flush-to-zero +
// denormals-are-zero or any of the four rounding modes set.
//
// Case count per family: HVEN_DESCENTCERT_N (default kDefaultCases); seeds are fixed (the family
// index and the case index). HVEN_DESCENTCERT_SEED offsets every seed (for a soak). A failing case
// is printed in hexadecimal floats.
//
// Reproducibility: the case generators must give the same doubles from the same seed in every
// build and on every platform (Linux, macOS, Windows). This TU is compiled strict-FP (the closed
// list in cmake/hven_strict_fp.cmake; the pragmas below hold it under clang whatever the flags);
// every generator operation is a correctly rounded IEEE operation (+ - * /), powers of two are
// built from their bit patterns and applied by multiplication (no ldexp/scalbn, whose subnormal
// results are not correctly rounded in every C library; no pow/exp/log); integers come from the
// raw std::mt19937_64 output (fully specified by the standard) through this file's own mapping --
// no std::*_distribution or std::shuffle, whose algorithms are implementation-defined.
// DescentCertDeterminism.GeneratorHashPins pins a hash of every family's generated inputs.

#include <algorithm>
#include <array>
#include <bit>
#include <cfenv>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <functional>
#include <limits>
#include <random>
#include <stdexcept>
#include <string>
#include <vector>

#include <gtest/gtest.h>

#include <hven/detail/qp/kernel/descent_certificate.h>
#include <hven/detail/qp/kernel/fp_outward.h>
#include <hven/detail/qp/kernel/low_rank.h>

#include "qp/support/cert_exact_oracle.h"

#if defined(__x86_64__) || defined(_M_X64)
#include <xmmintrin.h>
#define DESCENTCERT_TEST_X86 1
#elif defined(__aarch64__) && (defined(__GNUC__) || defined(__clang__))
#define DESCENTCERT_TEST_AARCH64 1
#endif

#if defined(__clang__)
#pragma float_control(precise, on)
#pragma clang fp contract(off)
#pragma clang fp reassociate(off)
#endif

namespace hc = hven::detail::cert;
namespace orc = cert_oracle;
using hc::Index;

namespace {

constexpr int kDefaultCases = 10000;
constexpr double kInf = std::numeric_limits<double>::infinity();
constexpr double kNaN = std::numeric_limits<double>::quiet_NaN();
constexpr double kMax = std::numeric_limits<double>::max();

int cases_per_family() {
    if (const char *s = std::getenv("HVEN_DESCENTCERT_N")) {
        return std::max(1, std::atoi(s));
    }
    return kDefaultCases;
}
std::uint64_t seed_offset() {
    if (const char *s = std::getenv("HVEN_DESCENTCERT_SEED")) {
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
#if defined(DESCENTCERT_TEST_X86)
    return {std::fegetround(), _mm_getcsr()};
#elif defined(DESCENTCERT_TEST_AARCH64)
    std::uint64_t v = 0;
    __asm__ __volatile__("mrs %0, fpcr" : "=r"(v));
    return {std::fegetround(), v};
#else
    return {std::fegetround(), 0};
#endif
}
void restore_env(const EnvState &e) {
#if defined(DESCENTCERT_TEST_X86)
    _mm_setcsr(static_cast<unsigned>(e.ctrl));
#elif defined(DESCENTCERT_TEST_AARCH64)
    __asm__ __volatile__("msr fpcr, %0" : : "r"(e.ctrl));
#endif
    std::fesetround(e.round);
}
constexpr std::array<int, 4> kRoundModes = {FE_TONEAREST, FE_UPWARD, FE_DOWNWARD, FE_TOWARDZERO};
void impose_env(int rm, bool ftz) {
    std::fesetround(kRoundModes[static_cast<std::size_t>(rm)]);
    if (ftz) {
#if defined(DESCENTCERT_TEST_X86)
        _mm_setcsr(_mm_getcsr() | 0x8040u);
#elif defined(DESCENTCERT_TEST_AARCH64)
        std::uint64_t v = 0;
        __asm__ __volatile__("mrs %0, fpcr" : "=r"(v));
        v |= std::uint64_t{1} << 24;
        __asm__ __volatile__("msr fpcr, %0" : : "r"(v));
#endif
    }
}

// ---- deterministic generators -----------------------------------------------------------------

/// 2^e from the bit pattern of a power of two (exact for every e in [-1074, 1023]).
double pow2(int e) {
    if (e >= -1022) {
        return std::bit_cast<double>(static_cast<std::uint64_t>(e + 1023) << 52);
    }
    return std::bit_cast<double>(std::uint64_t{1} << (e + 1074));
}

/// x 2^e by multiplications with exact powers of two, each factor within [2^-1000, 2^1000]
/// (correctly rounded, so the same bits everywhere; a subnormal result is rounded once, in the
/// last multiplication).
double scale2(double x, int e) {
    while (e > 1000) {
        x = x * pow2(1000);
        e -= 1000;
    }
    while (e < -1000) {
        x = x * pow2(-1000);
        e += 1000;
    }
    return x * pow2(e);
}

// One random draw per full expression: C++ does not specify the order in which the arguments of a
// call, or the two operands of most operators, are evaluated, so an expression with two draws would
// generate different inputs on different compilers. Every draw below is its own statement.
struct Gen {
    std::mt19937_64 rng;
    explicit Gen(std::uint64_t s) : rng(s) {}
    /// Integer in [lo, hi] from the raw engine output (exact and portable; the modulo bias is
    /// below 2^-40 for every range used here and only shapes the inputs).
    int irange(int lo, int hi) {
        const auto span = static_cast<std::uint64_t>(static_cast<std::int64_t>(hi) - lo + 1);
        return static_cast<int>(lo + static_cast<std::int64_t>(rng() % span));
    }
    bool chance(int num, int den) { return irange(0, den - 1) < num; }
    /// Uniform in (-1, 1) on the grid 2^-52 (an exact scaling of an integer).
    double unit() {
        const auto m = static_cast<std::int64_t>(rng() >> 11) - (std::int64_t{1} << 52);
        return static_cast<double>(m) * 0x1p-52;
    }
    /// unit() 2^e with e uniform in [emin, emax].
    double val(int emin, int emax) {
        const double u = unit();
        const int e = irange(emin, emax);
        return scale2(u, e);
    }
};

// ---- the matrix ---------------------------------------------------------------------------------

struct Csr {
    Index n = 0;
    std::vector<Index> outer{0};
    std::vector<Index> inner;
    std::vector<double> values;
    [[nodiscard]] hc::SymCsrView view() const {
        return {n, outer.data(), inner.data(), values.data()};
    }
};

/// Row-compressed form of a dense row-major n x n matrix (zeros dropped; -0.0 kept as stored).
Csr from_dense(const std::vector<double> &a, Index n, const std::vector<char> &keep) {
    Csr h;
    h.n = n;
    h.outer.assign(1, 0);
    for (Index j = 0; j < n; ++j) {
        for (Index k = 0; k < n; ++k) {
            const auto at = static_cast<std::size_t>(j * n + k);
            if (keep[at] != 0) {
                h.inner.push_back(k);
                h.values.push_back(a[at]);
            }
        }
        h.outer.push_back(static_cast<Index>(h.inner.size()));
    }
    return h;
}

/// Kinds of H a generator draws.
enum HKind { kIndefinite = 0, kSemidefinite, kZero, kNegSemidefinite, kDiagonal, kNumHKinds };

/// A symmetric H: entries val(emin, emax), a symmetric sparsity pattern of density num/den.
Csr random_sym(Gen &g, Index n, int kind, int emin, int emax, int num = 1, int den = 1) {
    const auto nn = static_cast<std::size_t>(n * n);
    std::vector<double> a(nn, 0.0);
    std::vector<char> keep(nn, 0);
    auto put = [&](Index j, Index k, double v) {
        a[static_cast<std::size_t>(j * n + k)] = v;
        a[static_cast<std::size_t>(k * n + j)] = v;
        keep[static_cast<std::size_t>(j * n + k)] = 1;
        keep[static_cast<std::size_t>(k * n + j)] = 1;
    };
    if (kind == kZero) {
        return from_dense(a, n, keep);
    }
    if (kind == kSemidefinite || kind == kNegSemidefinite) {
        // B B^T (or its negative) with B n x r, rounded: only shapes the input.
        const int r = g.irange(1, static_cast<int>(n));
        std::vector<double> b(static_cast<std::size_t>(n * r));
        for (double &v : b) {
            v = g.chance(num, den) ? g.val(emin / 2, emax / 2) : 0.0;
        }
        for (Index j = 0; j < n; ++j) {
            for (Index k = 0; k <= j; ++k) {
                double s = 0.0;
                for (int t = 0; t < r; ++t) {
                    s = s + b[static_cast<std::size_t>(j * r + t)] *
                                b[static_cast<std::size_t>(k * r + t)];
                }
                if (s != 0.0) {
                    put(j, k, kind == kNegSemidefinite ? -s : s);
                }
            }
        }
        return from_dense(a, n, keep);
    }
    for (Index j = 0; j < n; ++j) {
        for (Index k = 0; k <= j; ++k) {
            if (kind == kDiagonal && k != j) {
                continue;
            }
            if (k == j || g.chance(num, den)) {
                put(j, k, g.val(emin, emax));
            }
        }
    }
    return from_dense(a, n, keep);
}

// ---- a case -------------------------------------------------------------------------------------

struct Case {
    Csr h;
    std::vector<double> g, x, d, lower, upper;
    double alpha = 0.0;          // the step, unless it goes to the blocker
    double alpha_max = kInf;     // the ratio test's step to the nearest blocker
    bool use_rule = true;        // go to the blocker if there is one, and place it on its bound
    bool force_snaps = false;    // apply the snaps whatever the step
    std::vector<hc::Snap> snaps; // of the blocker
};

/// The ratio test in rounded arithmetic (only shapes the input): alpha_max and the blocking bound.
void ratio_test(Case &c) {
    c.alpha_max = kInf;
    c.snaps.clear();
    Index arg = -1;
    double bound = 0.0;
    for (std::size_t j = 0; j < c.x.size(); ++j) {
        double r = kInf;
        double b = 0.0;
        if (c.d[j] > 0.0 && std::isfinite(c.upper[j])) {
            b = c.upper[j];
            r = (b - c.x[j]) / c.d[j];
        } else if (c.d[j] < 0.0 && std::isfinite(c.lower[j])) {
            b = c.lower[j];
            r = (b - c.x[j]) / c.d[j];
        }
        if (!(r >= 0.0)) {
            r = std::isnan(r) ? kInf : 0.0;
        }
        if (r < c.alpha_max) {
            c.alpha_max = r;
            arg = static_cast<Index>(j);
            bound = b;
        }
    }
    if (arg >= 0) {
        c.snaps.push_back({arg, bound});
    }
}

/// A box containing x: each side absent (infinite) or at a random distance of scale 2^[elo, ehi].
void random_box(Gen &g, Case &c, int elo, int ehi, int finite_num = 1, int finite_den = 2) {
    const std::size_t n = c.x.size();
    c.lower.assign(n, -kInf);
    c.upper.assign(n, kInf);
    for (std::size_t j = 0; j < n; ++j) {
        if (g.chance(finite_num, finite_den)) {
            c.lower[j] = c.x[j] - std::fabs(g.val(elo, ehi));
        }
        if (g.chance(finite_num, finite_den)) {
            c.upper[j] = c.x[j] + std::fabs(g.val(elo, ehi));
        }
        if (g.chance(1, 16)) {
            c.lower[j] = c.x[j]; // x on its bound
        }
    }
}

/// Orients d downhill in rounded arithmetic (only shapes the input), except one case in eight.
void orient(Gen &g, Case &c) {
    double s = 0.0;
    for (Index j = 0; j < c.h.n; ++j) {
        double gj = c.g[static_cast<std::size_t>(j)];
        for (Index p = c.h.outer[static_cast<std::size_t>(j)];
             p < c.h.outer[static_cast<std::size_t>(j) + 1]; ++p) {
            gj = gj + c.h.values[static_cast<std::size_t>(p)] *
                          c.x[static_cast<std::size_t>(c.h.inner[static_cast<std::size_t>(p)])];
        }
        s = s + gj * c.d[static_cast<std::size_t>(j)];
    }
    if (s > 0.0 && !g.chance(1, 8)) {
        for (double &v : c.d) {
            v = -v;
        }
    }
}

std::vector<double> rvec(Gen &g, std::size_t n, int emin, int emax, int zero_num = 1,
                         int zero_den = 8) {
    std::vector<double> v(n);
    for (double &x : v) {
        x = g.chance(zero_num, zero_den) ? 0.0 : g.val(emin, emax);
    }
    return v;
}

// ---- running the module
// ---------------------------------------------------------------------------

struct Readings {
    bool ok_h = false;
    double h_max = kNaN;
    bool ok_g = false, ok_p = false;
    std::vector<double> g_hat, eps_g, h_d, eps_h;
    bool have_lm = false;
    hc::LineModel lm{};
    double alpha = 0.0;
    std::vector<hc::Snap> snaps_used;
    bool ok_step = false;
    std::vector<double> xp;

    [[nodiscard]] std::vector<std::uint64_t> bits() const {
        std::vector<std::uint64_t> b;
        auto put = [&](double v) { b.push_back(std::bit_cast<std::uint64_t>(v)); };
        auto putv = [&](const std::vector<double> &v) {
            for (double x : v) {
                put(x);
            }
        };
        b.push_back((ok_h ? 1u : 0u) | (ok_g ? 2u : 0u) | (ok_p ? 4u : 0u) | (have_lm ? 8u : 0u) |
                    (lm.valid ? 16u : 0u) | (ok_step ? 32u : 0u));
        put(h_max);
        if (ok_g) {
            putv(g_hat);
            putv(eps_g);
        }
        if (ok_p) {
            putv(h_d);
            putv(eps_h);
        }
        if (have_lm) {
            put(lm.gamma_hat);
            put(lm.gamma_hi);
            put(lm.kappa_hat);
            put(lm.kappa_lo);
            put(lm.kappa_hi);
        }
        put(alpha);
        if (ok_step) {
            putv(xp);
        }
        return b;
    }
};

Readings run_module(const Case &c) {
    Readings r;
    const auto n = static_cast<std::size_t>(c.h.n);
    const hc::SymCsrView hv = c.h.view();
    const hc::CheckedHessian checked(hv);
    r.ok_h = hc::hessian_entry_bound(checked, r.h_max);
    r.g_hat.assign(n, 0.0);
    r.eps_g.assign(n, 0.0);
    r.h_d.assign(n, 0.0);
    r.eps_h.assign(n, 0.0);
    r.ok_g = hc::gradient_with_bound(checked, c.g, c.x, r.g_hat, r.eps_g);
    r.ok_p = hc::hessian_product_with_bound(checked, c.d, r.h_d, r.eps_h);
    if (r.ok_g && r.ok_p) {
        r.lm = hc::exact_line_model(checked, c.g, c.x, c.d);
        r.have_lm = true;
    }
    r.alpha = c.alpha;
    if (c.use_rule && std::isfinite(c.alpha_max)) {
        r.alpha = c.alpha_max;
        r.snaps_used = c.snaps;
    }
    if (c.force_snaps) {
        r.snaps_used = c.snaps;
    }
    r.xp.assign(n, 0.0);
    r.ok_step = hc::rounded_step(c.x, r.alpha, c.d, c.lower, c.upper, r.snaps_used, r.xp);
    return r;
}

// ---- the exact oracle's view of a case ----------------------------------------------------------

using orc::Dyadic;

Dyadic dy(double v) { return orc::decode(v); }

/// H v exactly (the stored entries of each row).
std::vector<Dyadic> h_times(const Csr &h, const std::vector<double> &v) {
    std::vector<Dyadic> out(static_cast<std::size_t>(h.n), orc::dy_zero());
    for (Index j = 0; j < h.n; ++j) {
        Dyadic s = orc::dy_zero();
        for (Index p = h.outer[static_cast<std::size_t>(j)];
             p < h.outer[static_cast<std::size_t>(j) + 1]; ++p) {
            s = orc::dy_add(
                s,
                orc::dy_mul(dy(h.values[static_cast<std::size_t>(p)]),
                            dy(v[static_cast<std::size_t>(h.inner[static_cast<std::size_t>(p)])])));
        }
        out[static_cast<std::size_t>(j)] = s;
    }
    return out;
}

/// |a - b| <= c, exactly (c a double).
bool within(const Dyadic &a, const Dyadic &b, double c) {
    return orc::dy_cmp(orc::dy_abs(orc::dy_sub(a, b)), dy(c)) <= 0;
}

bool all_finite(const std::vector<double> &v) {
    return std::all_of(v.begin(), v.end(), [](double x) { return std::isfinite(x); });
}
bool case_finite(const Case &c) {
    return all_finite(c.g) && all_finite(c.x) && all_finite(c.d) && all_finite(c.h.values);
}

// ---- the per-family tally
// ------------------------------------------------------------------------

struct Tally {
    long cases = 0;
    long ok_h = 0, ok_g = 0, ok_p = 0, lm_valid = 0, ok_step = 0, snapped = 0;
    long zero_curvature = 0; // valid line models whose curvature is 0
    long not_symmetric = 0;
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
std::string describe(const Case &c, const Readings &r) {
    char head[200];
    std::snprintf(head, sizeof head, "n=%lld alpha_used=%a alpha=%a alpha_max=%a rule=%d snaps=%zu",
                  static_cast<long long>(c.h.n), r.alpha, c.alpha, c.alpha_max,
                  static_cast<int>(c.use_rule), r.snaps_used.size());
    std::string out = std::string(head);
    out += "\n  H outer=";
    for (Index o : c.h.outer) {
        out += std::to_string(o) + " ";
    }
    out += "\n  H inner=";
    for (Index o : c.h.inner) {
        out += std::to_string(o) + " ";
    }
    out += "\n  H values=" + hexvec(c.h.values) + "\n  g=" + hexvec(c.g) + "\n  x=" + hexvec(c.x) +
           "\n  d=" + hexvec(c.d) + "\n  l=" + hexvec(c.lower) + "\n  u=" + hexvec(c.upper);
    for (const auto &s : r.snaps_used) {
        char b[80];
        std::snprintf(b, sizeof b, "\n  snap j=%lld bound=%a", static_cast<long long>(s.j),
                      s.bound);
        out += b;
    }
    return out;
}

// Each entry has its mirror image with the same value; the entries of a row are not sorted.
bool is_symmetric(const hc::SymCsrView &h) {
    for (Index j = 0; j < h.n; ++j) {
        for (Index p = h.outer[j]; p < h.outer[j + 1]; ++p) {
            const Index i = h.inner[p];
            bool found = false;
            for (Index q = h.outer[i]; q < h.outer[i + 1]; ++q) {
                found = found || (h.inner[q] == j && h.values[q] == h.values[p]);
            }
            if (!found) {
                return false;
            }
        }
    }
    return true;
}

void check_case(const Case &c, Tally &t, bool env_runs = true) {
    ++t.cases;
    const Readings r = run_module(c);
    const auto n = static_cast<std::size_t>(c.h.n);
    auto fail = [&](const std::string &what) { t.fail(what + "\n  " + describe(c, r)); };
    t.ok_h += r.ok_h ? 1 : 0;
    t.ok_g += r.ok_g ? 1 : 0;
    t.ok_p += r.ok_p ? 1 : 0;
    t.lm_valid += (r.have_lm && r.lm.valid) ? 1 : 0;
    t.ok_step += r.ok_step ? 1 : 0;
    t.snapped += r.ok_step && !r.snaps_used.empty() ? 1 : 0;

    const bool finite = case_finite(c);
    // (b) the gradient and the curvature product.
    std::vector<Dyadic> grad, hd;
    if (finite) {
        grad = h_times(c.h, c.x);
        for (std::size_t j = 0; j < n; ++j) {
            grad[j] = orc::dy_add(grad[j], dy(c.g[j]));
        }
        hd = h_times(c.h, c.d);
    }
    if (r.ok_g) {
        if (!finite) {
            fail("(b) gradient accepted a non-finite input");
        } else {
            for (std::size_t j = 0; j < n; ++j) {
                if (!(r.eps_g[j] >= 0.0) || !within(dy(r.g_hat[j]), grad[j], r.eps_g[j])) {
                    fail("(b) |g_hat - (g + H x)| > eps_g at " + std::to_string(j));
                    break;
                }
            }
        }
    }
    if (r.ok_p) {
        if (!finite) {
            fail("(b) product accepted a non-finite input");
        } else {
            for (std::size_t j = 0; j < n; ++j) {
                if (!(r.eps_h[j] >= 0.0) || !within(dy(r.h_d[j]), hd[j], r.eps_h[j])) {
                    fail("(b) |h_d - H d| > eps_h at " + std::to_string(j));
                    break;
                }
            }
        }
    }
    // (c) the enclosures.
    Dyadic gamma = orc::dy_zero(), kappa = orc::dy_zero();
    if (finite) {
        for (std::size_t j = 0; j < n; ++j) {
            gamma = orc::dy_add(gamma, orc::dy_mul(dy(c.g[j]), dy(c.d[j])));
            gamma = orc::dy_add(gamma, orc::dy_mul(dy(c.x[j]), hd[j]));
            kappa = orc::dy_add(kappa, orc::dy_mul(dy(c.d[j]), hd[j]));
        }
    }
    if (finite && is_symmetric(c.h.view())) { // then it is (g + H x)^T d, to the last bit
        Dyadic by_gradient = orc::dy_zero();
        for (std::size_t j = 0; j < n; ++j) {
            by_gradient = orc::dy_add(by_gradient, orc::dy_mul(grad[j], dy(c.d[j])));
        }
        if (orc::dy_cmp(by_gradient, gamma) != 0) {
            fail("(c) gamma is not the slope of a symmetric H");
        }
    } else if (finite) {
        ++t.not_symmetric;
    }
    if (r.have_lm && r.lm.valid) {
        if (orc::dy_cmp(gamma, dy(r.lm.gamma_hi)) > 0) {
            fail("(c) gamma > gamma_hi");
        }
        if (orc::dy_cmp(kappa, dy(r.lm.kappa_hi)) > 0) {
            fail("(c) kappa > kappa_hi");
        }
        if (orc::dy_cmp(dy(r.lm.kappa_lo), kappa) > 0) {
            fail("(c) kappa_lo > kappa");
        }
        const bool zero = orc::dy_sign(kappa) == 0;
        t.zero_curvature += zero ? 1 : 0;
        if (zero != (r.lm.kappa_lo == 0.0 && r.lm.kappa_hi == 0.0)) {
            fail("(c) the enclosure [0, 0] in the wrong case");
        }
    }
    // (a) the rounded step.
    if (r.ok_step) {
        if (!(finite && std::isfinite(r.alpha) && r.alpha >= 0.0)) {
            fail("(a) step accepted a non-finite input or a negative step");
        } else {
            std::vector<double> expected(n);
            for (std::size_t j = 0; j < n; ++j) {
                const double t_j = r.alpha * c.d[j]; // two roundings: this file is strict-FP
                const double s_j = c.x[j] + t_j;
                expected[j] =
                    c.d[j] == 0.0 ? c.x[j] : std::min(std::max(s_j, c.lower[j]), c.upper[j]);
            }
            for (const auto &snap : r.snaps_used) {
                expected[static_cast<std::size_t>(snap.j)] = snap.bound;
            }
            for (std::size_t j = 0; j < n; ++j) {
                if (std::bit_cast<std::uint64_t>(r.xp[j]) !=
                    std::bit_cast<std::uint64_t>(expected[j])) {
                    fail("(a) not the rounded step at " + std::to_string(j));
                    break;
                }
            }
        }
    }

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
                           std::to_string(ftz) + ")\n  " + describe(c, r));
                }
            }
        }
    }
}

void report(const char *family, const Tally &t) {
    std::printf("[CERT-YIELD] %-22s cases %6ld | H ok %ld grad ok %ld prod ok %ld line ok %ld step "
                "ok %ld, to a bound %ld | zero curvature %ld, H not symmetric %ld | UNSOUND %ld "
                "env-mismatch %ld\n",
                family, t.cases, t.ok_h, t.ok_g, t.ok_p, t.lm_valid, t.ok_step, t.snapped,
                t.zero_curvature, t.not_symmetric, t.unsound, t.env_mismatch);
    std::fflush(stdout);
    for (const auto &s : t.msgs) {
        ADD_FAILURE() << family << ": " << s;
    }
    EXPECT_EQ(t.unsound, 0) << family;
}

// ---- the families
// --------------------------------------------------------------------------------

/// Fills d's orientation, the box, the ratio test and a fallback step for a case with H, g, x, d.
void finish(Gen &g, Case &c, int box_elo, int box_ehi) {
    orient(g, c);
    random_box(g, c, box_elo, box_ehi);
    ratio_test(c);
    c.alpha = std::fabs(g.val(-4, 2));
    if (g.chance(1, 8)) {
        c.alpha_max = kInf; // a ray with no blocker in the rule
    }
}

/// D01: random H (indefinite, semidefinite, zero, negative semidefinite, diagonal), n <= 10.
Case build_random(Gen &g, int) {
    Case c;
    const auto n = static_cast<Index>(g.irange(1, 10));
    const int h_kind = g.irange(0, kNumHKinds - 1);
    const int h_num = g.irange(1, 4);
    c.h = random_sym(g, n, h_kind, -4, 4, h_num, 4);
    c.g = rvec(g, static_cast<std::size_t>(n), -4, 4);
    c.x = rvec(g, static_cast<std::size_t>(n), -4, 4);
    c.d = rvec(g, static_cast<std::size_t>(n), -4, 4);
    finish(g, c, -6, 2);
    return c;
}

/// D03: snaps and clamps -- tight boxes, so x + alpha_max d lands on, before or beyond the bound by
/// rounding; sometimes the step is pushed one ulp past the ratio, sometimes every snap is forced.
Case build_snaps(Gen &g, int) {
    Case c;
    const auto n = static_cast<Index>(g.irange(1, 6));
    c.h = random_sym(g, n, g.irange(0, kNumHKinds - 1), -2, 2);
    c.g = rvec(g, static_cast<std::size_t>(n), -2, 2, 0, 1);
    c.x = rvec(g, static_cast<std::size_t>(n), -2, 30, 0, 1);
    c.d = rvec(g, static_cast<std::size_t>(n), -2, 2, 0, 1);
    orient(g, c);
    const auto nn = static_cast<std::size_t>(n);
    c.lower.assign(nn, -kInf);
    c.upper.assign(nn, kInf);
    for (std::size_t j = 0; j < nn; ++j) {
        const double gap = std::fabs(g.val(-40, 0)) * std::fabs(c.x[j]);
        if (c.d[j] > 0.0) {
            c.upper[j] = c.x[j] + gap;
        } else {
            c.lower[j] = c.x[j] - gap;
        }
    }
    ratio_test(c);
    c.use_rule = !g.chance(1, 3);
    c.alpha = c.alpha_max;
    if (std::isfinite(c.alpha) && g.chance(1, 2)) {
        c.alpha = hc::succ(c.alpha); // one ulp past the ratio: the clamp must fire
    }
    c.force_snaps = !c.use_rule && g.chance(1, 2);
    if (!std::isfinite(c.alpha)) {
        c.alpha = 1.0;
    }
    return c;
}

/// D04: underflow -- alpha and d in 2^[-600, -500], some x subnormal.
Case build_underflow(Gen &g, int) {
    Case c;
    const auto n = static_cast<Index>(g.irange(1, 6));
    const auto nn = static_cast<std::size_t>(n);
    c.h = random_sym(g, n, g.irange(0, kNumHKinds - 1), -10, 10);
    c.g = rvec(g, nn, -600, -400);
    c.x.resize(nn);
    for (double &v : c.x) {
        const int kind = g.irange(0, 2);
        v = kind == 0   ? static_cast<double>(g.irange(-50, 50)) * pow2(-1074)
            : kind == 1 ? g.val(-1074, -1000)
                        : g.val(-600, -500);
    }
    c.d = rvec(g, nn, -600, -500);
    finish(g, c, -1074, -500);
    c.alpha = std::fabs(g.val(-600, -500));
    c.use_rule = g.chance(1, 2);
    return c;
}

/// D05: no movement -- |alpha d_j| < u |x_j| for every j.
Case build_no_motion(Gen &g, int) {
    Case c;
    const auto n = static_cast<Index>(g.irange(1, 6));
    const auto nn = static_cast<std::size_t>(n);
    c.h = random_sym(g, n, g.irange(0, kNumHKinds - 1), -4, 4);
    c.g = rvec(g, nn, -4, 4, 0, 1);
    c.x.resize(nn);
    c.d.resize(nn);
    for (std::size_t j = 0; j < nn; ++j) {
        const int e = g.irange(0, 30);
        c.x[j] = scale2(1.0 + std::fabs(g.unit()), e); // in [2^e, 2^(e+1))
        c.d[j] = scale2(g.unit(), e - 56);             // |d_j| < 2^(e-56)
    }
    c.lower.assign(nn, -kInf);
    c.upper.assign(nn, kInf);
    c.alpha = 1.0;
    c.use_rule = false;
    c.alpha_max = kInf;
    return c;
}

/// D06: cancellation of x + alpha d to zero or to a subnormal.
Case build_cancel(Gen &g, int) {
    Case c;
    const auto n = static_cast<Index>(g.irange(1, 5));
    const auto nn = static_cast<std::size_t>(n);
    c.h = random_sym(g, n, g.irange(0, kNumHKinds - 1), -2, 2);
    c.g = rvec(g, nn, -2, 2);
    const int k = g.irange(-20, 20);
    c.alpha = pow2(k);
    c.x.resize(nn);
    c.d.resize(nn);
    for (std::size_t j = 0; j < nn; ++j) {
        if (g.chance(1, 2)) {
            c.x[j] = g.val(-10, 10);
            c.d[j] = -c.x[j] * pow2(-k); // exact: x + alpha d = 0
        } else {
            // x = m 2^-1060, alpha d = -(m - s) 2^-1060: the sum is s 2^-1060, subnormal, exact.
            const int m = g.irange(1, 1 << 20);
            const int s = g.irange(-3, 3);
            c.x[j] = static_cast<double>(m) * pow2(-1060);
            c.d[j] = -static_cast<double>(m - s) * pow2(-1060) * pow2(-k);
        }
    }
    c.lower.assign(nn, -kInf);
    c.upper.assign(nn, kInf);
    c.use_rule = false;
    c.alpha_max = kInf;
    return c;
}

/// D07: mixed scales -- H entries 2^[-400, 400], g 2^[-300, 300] (overflow must refuse).
Case build_mixed(Gen &g, int) {
    Case c;
    const auto n = static_cast<Index>(g.irange(1, 8));
    const auto nn = static_cast<std::size_t>(n);
    const int h_kind = g.irange(0, kNumHKinds - 1);
    const int h_num = g.irange(1, 4);
    c.h = random_sym(g, n, h_kind, -400, 400, h_num, 4);
    c.g = rvec(g, nn, -300, 300);
    c.x = rvec(g, nn, -300, 300);
    c.d = rvec(g, nn, -300, 300);
    finish(g, c, -300, 300);
    c.alpha = std::fabs(g.val(-300, 300));
    return c;
}

/// D08: near-stationary -- d nearly orthogonal to the gradient, so gamma is of the order of its
/// own rounding bound (both signs), with kappa positive, zero or negative: every branch of the
/// rule, (d) included.
Case build_near_stationary(Gen &g, int) {
    Case c;
    const auto n = static_cast<Index>(g.irange(2, 6));
    const auto nn = static_cast<std::size_t>(n);
    const int kinds[3] = {kSemidefinite, kZero, kNegSemidefinite};
    c.h = random_sym(g, n, kinds[g.irange(0, 2)], -2, 2);
    c.g = rvec(g, nn, -2, 2, 0, 1);
    c.x = rvec(g, nn, -2, 2);
    // The rounded gradient, then d = (grad_1, -grad_0, 0, ...) + a perturbation of 2^[-70, -45].
    std::vector<double> gr(nn);
    for (std::size_t j = 0; j < nn; ++j) {
        double s = c.g[j];
        for (Index p = c.h.outer[j]; p < c.h.outer[j + 1]; ++p) {
            s = s + c.h.values[static_cast<std::size_t>(p)] *
                        c.x[static_cast<std::size_t>(c.h.inner[static_cast<std::size_t>(p)])];
        }
        gr[j] = s;
    }
    c.d.assign(nn, 0.0);
    c.d[0] = gr[1];
    c.d[1] = -gr[0];
    for (std::size_t j = 0; j < nn; ++j) {
        if (g.chance(1, 2)) {
            c.d[j] = c.d[j] + g.val(-70, -45);
        }
    }
    random_box(g, c, -4, 2);
    ratio_test(c);
    if (g.chance(1, 3)) {
        c.alpha_max = kInf;
    }
    c.alpha = std::fabs(g.val(-30, 0));
    return c;
}

/// D09: alpha_max in {0, eta, tiny, 1, huge, DBL_MAX, +inf}.
Case build_alpha_max(Gen &g, int i) {
    Case c = build_random(g, i);
    constexpr std::array<double, 7> kAm = {0.0, 0x1p-1074, 0x1p-900, 1.0, 0x1p900, kMax, kInf};
    c.alpha_max = kAm[static_cast<std::size_t>(i % 7)];
    c.snaps.clear();
    return c;
}

/// D10: degenerate shapes -- d = 0, n = 1, H with repeated identical rows (c 1 1^T).
Case build_degenerate(Gen &g, int i) {
    Case c;
    const int shape = i % 3;
    const auto n = static_cast<Index>(shape == 1 ? 1 : g.irange(2, 6));
    const auto nn = static_cast<std::size_t>(n);
    if (shape == 2) {
        const double v = g.val(-4, 4);
        std::vector<double> a(nn * nn, v);
        c.h = from_dense(a, n, std::vector<char>(nn * nn, 1));
    } else {
        c.h = random_sym(g, n, g.irange(0, kNumHKinds - 1), -4, 4);
    }
    c.g = rvec(g, nn, -4, 4);
    c.x = rvec(g, nn, -4, 4);
    c.d = shape == 0 ? std::vector<double>(nn, 0.0) : rvec(g, nn, -4, 4);
    finish(g, c, -6, 2);
    return c;
}

/// D11: larger sparse H (n in [10, 40]), and one case in eight with H made non-symmetric by one
/// entry (the certificate must then refuse: q's gradient is not g + H x).
Case build_sparse(Gen &g, int) {
    Case c;
    const auto n = static_cast<Index>(g.irange(10, 40));
    const auto nn = static_cast<std::size_t>(n);
    c.h = random_sym(g, n, g.irange(0, kNumHKinds - 1), -4, 4, 1, 8);
    if (g.chance(1, 8) && !c.h.values.empty()) {
        const auto p =
            static_cast<std::size_t>(g.irange(0, static_cast<int>(c.h.values.size()) - 1));
        c.h.values[p] = c.h.values[p] * 1.5;
    }
    c.g = rvec(g, nn, -4, 4);
    c.x = rvec(g, nn, -4, 4);
    c.d = rvec(g, nn, -4, 4, 1, 2);
    finish(g, c, -6, 2);
    return c;
}

/// D12: tiny steps of an ordinary model -- alpha in 2^[-60, -20] from a random point, where the
/// true decrease is near the rounding of q itself (the conservativeness frontier).
Case build_tiny_step(Gen &g, int i) {
    Case c = build_random(g, i);
    c.use_rule = false;
    c.alpha = std::fabs(g.val(-60, -20));
    c.lower.assign(c.x.size(), -kInf);
    c.upper.assign(c.x.size(), kInf);
    c.alpha_max = kInf;
    c.snaps.clear();
    return c;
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
        check_case(c, t);
    }
    report(name, t);
}

/// FNV-1a over every input of a case: the generator's output identity.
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
    mix(static_cast<std::uint64_t>(c.h.n));
    for (Index o : c.h.outer) {
        mix(static_cast<std::uint64_t>(o));
    }
    for (Index o : c.h.inner) {
        mix(static_cast<std::uint64_t>(o));
    }
    mixv(c.h.values);
    mixv(c.g);
    mixv(c.x);
    mixv(c.d);
    mixv(c.lower);
    mixv(c.upper);
    mix(std::bit_cast<std::uint64_t>(c.alpha));
    mix(std::bit_cast<std::uint64_t>(c.alpha_max));
    mix((c.use_rule ? 1u : 0u) | (c.force_snaps ? 2u : 0u));
    for (const auto &s : c.snaps) {
        mix(static_cast<std::uint64_t>(s.j));
        mix(std::bit_cast<std::uint64_t>(s.bound));
    }
    return h;
}

/// A one-variable case: q(x) = g x + 1/2 h x^2.
Case one_var(double h, double g, double x, double d, double alpha) {
    Case c;
    c.h.n = 1;
    c.h.outer = {0, h == 0.0 ? 0 : 1};
    if (h != 0.0) {
        c.h.inner = {0};
        c.h.values = {h};
    }
    c.g = {g};
    c.x = {x};
    c.d = {d};
    c.lower = {-kInf};
    c.upper = {kInf};
    c.alpha = alpha;
    c.use_rule = false;
    return c;
}

} // namespace

// ================================================================================================
// The exact-oracle families.
// ================================================================================================

TEST(DescentCertProperty, D01Random) { run_family("D01 random", 1, build_random); }
TEST(DescentCertProperty, D03SnapsAndClamps) { run_family("D03 snaps/clamps", 3, build_snaps); }
TEST(DescentCertProperty, D04Underflow) { run_family("D04 underflow", 4, build_underflow); }
TEST(DescentCertProperty, D05NoMotion) { run_family("D05 no motion", 5, build_no_motion); }
TEST(DescentCertProperty, D06Cancellation) { run_family("D06 cancellation", 6, build_cancel); }
TEST(DescentCertProperty, D07MixedScales) { run_family("D07 mixed scales", 7, build_mixed); }
TEST(DescentCertProperty, D08NearStationary) {
    run_family("D08 near-stationary", 8, build_near_stationary);
}
TEST(DescentCertProperty, D09AlphaMax) { run_family("D09 alpha_max", 9, build_alpha_max); }
TEST(DescentCertProperty, D10Degenerate) { run_family("D10 degenerate", 10, build_degenerate); }
TEST(DescentCertProperty, D11Sparse) { run_family("D11 sparse", 11, build_sparse); }
TEST(DescentCertProperty, D12TinyStep) { run_family("D12 tiny step", 12, build_tiny_step); }

// Cross-build determinism of the case generators: a hash of the first kPinCases inputs of every
// family (seed offset 0, whatever HVEN_DESCENTCERT_SEED says) is pinned.
TEST(DescentCertDeterminism, GeneratorHashPins) {
    constexpr int kPinCases = 16;
    struct Pin {
        const char *name;
        int family;
        Builder build;
        std::uint64_t expected;
    };
    const std::vector<Pin> pins = {
        {"D01", 1, build_random, 0x3f0908920ea562f9ULL},
        {"D03", 3, build_snaps, 0x002caa4d2a5c899dULL},
        {"D04", 4, build_underflow, 0x493e021787a3ca5eULL},
        {"D05", 5, build_no_motion, 0x96b1ac7045e2bea3ULL},
        {"D06", 6, build_cancel, 0xf338b3f5cdecdce8ULL},
        {"D07", 7, build_mixed, 0x4e7287a4dcdfefdbULL},
        {"D08", 8, build_near_stationary, 0x2a2f9f47237dac4cULL},
        {"D09", 9, build_alpha_max, 0xa0cc56c7bea0b6c1ULL},
        {"D10", 10, build_degenerate, 0xa3b3a8f4febe435dULL},
        {"D11", 11, build_sparse, 0x0f243cbc30cc034bULL},
        {"D12", 12, build_tiny_step, 0x95d53a5f541d9b4eULL},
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

// ================================================================================================
// Fixtures.
// ================================================================================================

// x = 1, alpha = fl(1/3), d = -3: t = fl(-3 fl(1/3)) = -1 and s = 0, while the true point is
// 1 - 3 fl(1/3) = 2^-54 > 0, which one rounding would give.
TEST(DescentCertFixture, TheStepIsTwoRoundings) {
    const Case c = one_var(2.0, -1.0, 1.0, -3.0, 1.0 / 3.0);
    const Readings r = run_module(c);
    ASSERT_TRUE(r.ok_step);
    EXPECT_EQ(r.xp[0], 0.0);
    Tally t;
    check_case(c, t);
    report("fixture one-third", t);
}

// Curvature that is exactly 0: no stored entry H_jk has d_j, H_jk and d_k all nonzero. Without the
// rule the enclosure would be a few eta to either side of 0.
TEST(DescentCertFixture, CurvatureWithoutATermIsZero) {
    const auto two = [](std::vector<Index> outer, std::vector<Index> inner,
                        std::vector<double> values, std::vector<double> d) {
        Case c = one_var(0.0, -1.0, 0.0, 1.0, 0.5);
        c.h.n = 2;
        c.h.outer = std::move(outer);
        c.h.inner = std::move(inner);
        c.h.values = std::move(values);
        c.g = {-1.0, 0.0};
        c.x = {0.0, 0.0};
        c.d = std::move(d);
        c.lower = {-kInf, -kInf};
        c.upper = {kInf, kInf};
        return c;
    };
    const std::vector<Case> zero = {
        two({0, 0, 0}, {}, {}, {1.0, 0.0}),             // no Hessian at all
        two({0, 0, 1}, {1}, {1.0}, {1.0, 0.0}),         // d does not reach its only entry
        two({0, 0, 1}, {1}, {1.0}, {1.0, -0.0}),        //
        two({0, 1, 1}, {0}, {0.0}, {1.0, 0.0}),         // a stored 0
        two({0, 1, 2}, {1, 0}, {3.0, 3.0}, {1.0, 0.0}), // H d is not 0, d'H d is
    };
    for (std::size_t k = 0; k < zero.size(); ++k) {
        for (const double alpha_max : {0.5, 1e9, kInf}) {
            Case c = zero[k];
            c.alpha_max = alpha_max;
            c.use_rule = true;
            const Readings r = run_module(c);
            ASSERT_TRUE(r.have_lm && r.lm.valid) << k;
            EXPECT_EQ(r.lm.kappa_hat, 0.0) << k;
            EXPECT_EQ(r.lm.kappa_lo, 0.0) << k;
            EXPECT_EQ(r.lm.kappa_hi, 0.0) << k;
            Tally t;
            check_case(c, t); // against exact arithmetic, and under other modes
            report("fixture zero curvature", t);
        }
    }
}

// Its neighbour: the exact curvature is 2^-1200, 2^-2148 or 2^-1800, positive, and the products
// underflow to 0, in the last case H d already. That is not an exact 0: the upper end is above it.
// So also for a caller under "denormals are zero", for whom a subnormal d_2 compares equal to 0.
TEST(DescentCertFixture, CurvatureThatUnderflowsIsNotZero) {
    const std::array<std::array<double, 2>, 3> pairs = {
        {{1.0, 0x1p-600}, {1.0, 0x1p-1074}, {0x1p-600, 0x1p-600}}};
    for (const auto &[h22, d2] : pairs) {
        for (const double alpha_max : {0.5, kInf}) {
            Case c = one_var(0.0, -1.0, 0.0, 1.0, 0.5);
            c.h.n = 2;
            c.h.outer = {0, 0, 1};
            c.h.inner = {1};
            c.h.values = {h22};
            c.g = {-1.0, 0.0};
            c.x = {0.0, 0.0};
            c.d = {1.0, d2};
            c.lower = {-kInf, -kInf};
            c.upper = {kInf, kInf};
            c.alpha_max = alpha_max;
            c.use_rule = true;
            const EnvState before = save_env();
            for (const bool ftz : {false, true}) {
                impose_env(0, ftz);
                const Readings r = run_module(c);
                restore_env(before);
                ASSERT_TRUE(r.have_lm && r.lm.valid);
                EXPECT_LE(r.lm.kappa_lo, 0.0);
                EXPECT_GT(r.lm.kappa_hi, 0.0);
            }
            Tally t;
            check_case(c, t);
            report("fixture underflowing curvature", t);
        }
    }
}

// ================================================================================================
// The enclosure by exact sums.
// ================================================================================================

namespace {
struct Line {
    Csr h;
    std::vector<double> c, x, d;
    [[nodiscard]] hc::LineModel exact() const {
        return hc::exact_line_model(hc::CheckedHessian(h.view()), c, x, d);
    }
};
Csr linear(Index n) {
    Csr h;
    h.n = n;
    h.outer.assign(static_cast<std::size_t>(n) + 1, 0);
    return h;
}
Csr matrix(Index n, std::vector<Index> outer, std::vector<Index> inner,
           std::vector<double> values) {
    Csr h;
    h.n = n;
    h.outer = std::move(outer);
    h.inner = std::move(inner);
    h.values = std::move(values);
    return h;
}
} // namespace

TEST(DescentCertExactLine, TheSlopeSeesWhatRoundingCancels) {
    const double tiny = 0x1p-60;
    hc::LineModel m = Line{linear(3), {1.0, tiny, -1.0}, {0, 0, 0}, {1, 1, 1}}.exact();
    ASSERT_TRUE(m.valid);
    EXPECT_EQ(m.gamma_hat, tiny);
    EXPECT_EQ(m.gamma_hi, tiny); // an exact sum that is a double has no width
    EXPECT_EQ(m.kappa_hat, 0.0);
    EXPECT_EQ(m.kappa_lo, 0.0);
    EXPECT_EQ(m.kappa_hi, 0.0);
    m = Line{linear(2), {1.0, tiny}, {0, 0}, {1, 1}}.exact();
    EXPECT_EQ(m.gamma_hat, 1.0);
    EXPECT_EQ(m.gamma_hi, hc::succ(1.0));
    m = Line{linear(2), {1.0, -tiny}, {0, 0}, {1, 1}}.exact();
    EXPECT_EQ(m.gamma_hat, 1.0);
    EXPECT_EQ(m.gamma_hi, 1.0);
}

TEST(DescentCertExactLine, ACurvatureThatUnderflowsIsNotZero) {
    const Csr h = matrix(2, {0, 0, 1}, {1}, {1.0}); // diag(0, 1)
    hc::LineModel m = Line{h, {-1, 0}, {0, 0}, {1.0, 0x1p-600}}.exact();
    ASSERT_TRUE(m.valid);
    EXPECT_EQ(m.kappa_hat, 0.0);
    EXPECT_EQ(m.kappa_lo, 0.0);
    EXPECT_EQ(m.kappa_hi, pow2(-1074));
    m = Line{h, {-1, 0}, {0, 0}, {1.0, 0.0}}.exact();
    EXPECT_EQ(m.kappa_hi, 0.0);
}

TEST(DescentCertExactLine, BothTrianglesCount) {
    const Csr h = matrix(2, {0, 1, 2}, {1, 0}, {1.0, 1.0}); // (0, 1; 1, 0)
    EXPECT_EQ((Line{h, {0, 0}, {1, 0}, {0, -1}}.exact().gamma_hat), -1.0);
    EXPECT_EQ((Line{h, {0, 0}, {0, 1}, {-1, 0}}.exact().gamma_hat), -1.0);
    const hc::LineModel m = Line{h, {0, 0}, {0, 0}, {1, 1}}.exact();
    EXPECT_EQ(m.kappa_hat, 2.0);
    EXPECT_EQ(m.kappa_lo, 2.0);
}

TEST(DescentCertExactLine, RefusesWhatIsNoNumber) {
    const auto refused = [](const Line &line) { EXPECT_FALSE(line.exact().valid); };
    refused({linear(2), {-1e200, -1e200}, {0, 0}, {1e200, 1e200}}); // past the range
    // The rounded sum is the largest double and the exact one is above it: no finite upper end.
    refused({linear(2), {std::numeric_limits<double>::max(), 1.0}, {0, 0}, {1, 1}});
    refused({matrix(1, {0, 1}, {0}, {1e200}), {-1}, {0}, {1e100}});
    for (const double bad : {kInf, -kInf, std::numeric_limits<double>::quiet_NaN()}) {
        refused({linear(1), {bad}, {0}, {1}});
        refused({linear(1), {bad}, {0}, {0}});
        refused({linear(1), {-1}, {bad}, {1}});
        refused({linear(1), {-1}, {0}, {bad}});
        refused({matrix(1, {0, 1}, {0}, {bad}), {-1}, {0}, {0}});
    }
    EXPECT_THROW((void)hc::exact_line_model(hc::CheckedHessian(linear(2).view()),
                                            std::vector<double>(1), std::vector<double>(2),
                                            std::vector<double>(2)),
                 std::invalid_argument);
}

TEST(DescentCertExactLine, IsTheTightestEnclosure) {
    int rounded = 0;
    int exact = 0;
    for (int trial = 0; trial < 3000; ++trial) {
        SCOPED_TRACE(trial);
        Gen g(case_seed(90, trial));
        // Small integers at a few scales: many sums cancel in part.
        const int spread = trial % 3 == 0 ? 150 : 20;
        const auto number = [&] {
            const auto v = static_cast<double>(g.irange(-8, 8));
            const int e = g.irange(0, 4);
            return scale2(v, e * spread - 300);
        };
        const auto n = static_cast<std::size_t>(1 + trial % 4);
        std::vector<std::vector<double>> full(n, std::vector<double>(n, 0.0));
        for (std::size_t i = 0; i < n; ++i) {
            for (std::size_t j = i; j < n; ++j) {
                full[i][j] = full[j][i] = number();
            }
        }
        Line line{linear(static_cast<Index>(n)), {}, {}, {}};
        for (std::size_t i = 0; i < n; ++i) {
            for (std::size_t j = 0; j < n; ++j) {
                if (full[i][j] != 0.0) {
                    line.h.inner.push_back(static_cast<Index>(j));
                    line.h.values.push_back(full[i][j]);
                }
            }
            line.h.outer[i + 1] = static_cast<Index>(line.h.inner.size());
            line.c.push_back(number());
            line.x.push_back(number());
            line.d.push_back(number());
        }
        const hc::LineModel m = line.exact();
        ASSERT_TRUE(m.valid);
        Dyadic gamma = orc::dy_zero();
        Dyadic kappa = orc::dy_zero();
        for (std::size_t i = 0; i < n; ++i) {
            gamma = orc::dy_add(gamma, orc::dy_mul(dy(line.c[i]), dy(line.d[i])));
            for (std::size_t j = 0; j < n; ++j) {
                const Dyadic hd = orc::dy_mul(dy(full[i][j]), dy(line.d[j]));
                gamma = orc::dy_add(gamma, orc::dy_mul(dy(line.x[i]), hd));
                kappa = orc::dy_add(kappa, orc::dy_mul(dy(line.d[i]), hd));
            }
        }
        EXPECT_LE(orc::dy_cmp(dy(m.kappa_lo), kappa), 0);
        EXPECT_GE(orc::dy_cmp(dy(m.kappa_hi), kappa), 0);
        EXPECT_GE(orc::dy_cmp(dy(m.gamma_hi), gamma), 0);
        // The next double below an upper end is no upper end, and likewise below.
        EXPECT_LT(orc::dy_cmp(dy(hc::pred(m.kappa_hi)), kappa), 0);
        EXPECT_GT(orc::dy_cmp(dy(hc::succ(m.kappa_lo)), kappa), 0);
        EXPECT_LT(orc::dy_cmp(dy(hc::pred(m.gamma_hi)), gamma), 0);
        EXPECT_TRUE(m.kappa_hat == m.kappa_lo || m.kappa_hat == m.kappa_hi);
        EXPECT_TRUE(m.gamma_hat == m.gamma_hi || hc::succ(m.gamma_hat) == m.gamma_hi);
        ++(m.kappa_lo == m.kappa_hi ? exact : rounded);

        const EnvState before = save_env();
        impose_env(1, true);
        const hc::LineModel again = line.exact();
        restore_env(before);
        EXPECT_EQ(again.gamma_hi, m.gamma_hi);
        EXPECT_EQ(again.kappa_lo, m.kappa_lo);
        EXPECT_EQ(again.kappa_hi, m.kappa_hi);
    }
    EXPECT_GE(rounded, 300);
    EXPECT_GE(exact, 300);
}

// ---- the exact change of the objective between two stored points ----

// The second step ends at the bound 1 of x0; x1 rounds up and takes the gain away.
TEST(DescentCertExactChange, SeesAStepOfAUnitInTheLastPlace) {
    const std::vector<double> one{0x1.fffffffffffffp-1};
    hc::ObjectiveChange r = hc::exact_change(hc::CheckedHessian(linear(1).view()),
                                             std::vector{-1.0}, one, std::vector{1.0});
    EXPECT_TRUE(r.valid);
    EXPECT_TRUE(r.falls);
    EXPECT_EQ(r.hi, -0x1p-53);
    const std::vector<double> x{0x1.fffffffffffffp-1, 1.0};
    r = hc::exact_change(hc::CheckedHessian(linear(2).view()), std::vector{-1.0, 0.75}, x,
                         std::vector{1.0, 0x1.0000000000001p0});
    EXPECT_TRUE(r.valid);
    EXPECT_FALSE(r.falls);
    EXPECT_EQ(r.hi, 0x1p-54);
}

TEST(DescentCertExactChange, IsZeroWithoutAStep) {
    const Csr h = matrix(2, {0, 2, 4}, {0, 1, 0, 1}, {0.1, 0.3, 0.3, -0.7});
    const std::vector<double> x{1.0 / 3.0, -1e200};
    for (const Csr &m : {h, linear(2)}) {
        const hc::ObjectiveChange r =
            hc::exact_change(hc::CheckedHessian(m.view()), std::vector{0.1, 1e100}, x, x);
        EXPECT_TRUE(r.valid);
        EXPECT_FALSE(r.falls);
        EXPECT_EQ(r.hi, 0.0);
    }
}

// Beyond the doubles there is no answer, whichever sign the sum has. Terms may be there and cancel.
TEST(DescentCertExactChange, AnOverflowIsNoAnswer) {
    constexpr double kMax = std::numeric_limits<double>::max();
    const std::vector<double> x{-1.0, 0.0};
    for (const double c : {kMax, -kMax}) {
        const hc::ObjectiveChange r = hc::exact_change(
            hc::CheckedHessian(linear(2).view()), std::vector{c, 0.0}, x, std::vector{1.0, 0.0});
        EXPECT_FALSE(r.valid);
        EXPECT_FALSE(r.falls);
        EXPECT_TRUE(std::isnan(r.hi));
    }
    const hc::ObjectiveChange r = hc::exact_change(
        hc::CheckedHessian(linear(2).view()), std::vector{kMax, -kMax}, x, std::vector{kMax, kMax});
    EXPECT_FALSE(r.valid); // kMax is left over
    const hc::ObjectiveChange s =
        hc::exact_change(hc::CheckedHessian(linear(2).view()), std::vector{kMax, -kMax},
                         std::vector{1.0, 1.0}, std::vector{kMax, kMax});
    EXPECT_TRUE(s.valid);
    EXPECT_FALSE(s.falls);
    EXPECT_EQ(s.hi, 0.0);
}

// The change is half the smallest double: the sign is that of the sum, not of the rounded end.
TEST(DescentCertExactChange, IsRoundedUpWhereItUnderflows) {
    constexpr double kEta = std::numeric_limits<double>::denorm_min();
    const std::vector<double> x{0.0};
    hc::ObjectiveChange r = hc::exact_change(hc::CheckedHessian(linear(1).view()),
                                             std::vector{kEta}, x, std::vector{-0.5});
    EXPECT_TRUE(r.valid);
    EXPECT_TRUE(r.falls);
    EXPECT_EQ(r.hi, 0.0);
    r = hc::exact_change(hc::CheckedHessian(linear(1).view()), std::vector{kEta}, x,
                         std::vector{0.5});
    EXPECT_TRUE(r.valid);
    EXPECT_FALSE(r.falls);
    EXPECT_EQ(r.hi, kEta);
}

TEST(DescentCertExactChange, RefusesWhatIsNoNumber) {
    const Csr h = matrix(1, {0, 1}, {0}, {1.0});
    const hc::CheckedHessian checked(h.view());
    const std::vector<double> one{1.0};
    for (const double bad : {kInf, -kInf, std::numeric_limits<double>::quiet_NaN()}) {
        const std::vector<double> v{bad};
        EXPECT_FALSE(hc::exact_change(checked, v, one, one).valid);
        EXPECT_FALSE(hc::exact_change(checked, one, v, one).valid);
        EXPECT_FALSE(hc::exact_change(checked, one, one, v).valid);
        const Csr bad_m = matrix(1, {0, 1}, {0}, v);
        const hc::CheckedHessian bad_h(bad_m.view());
        EXPECT_FALSE(hc::exact_change(bad_h, one, one, one).valid);
        // ... also where it meets only zeros
        const std::vector<double> zero{0.0};
        EXPECT_FALSE(hc::exact_change(bad_h, one, zero, zero).valid);
    }
    const std::vector<double> two(2);
    EXPECT_THROW((void)hc::exact_change(checked, two, one, one), std::invalid_argument);
    EXPECT_THROW((void)hc::exact_change(checked, one, two, one), std::invalid_argument);
    EXPECT_THROW((void)hc::exact_change(checked, one, one, two), std::invalid_argument);
}

// Against exact fractions: the sign, and the smallest double that is not below the change.
TEST(DescentCertExactChange, IsExactAndRoundedUpOnce) {
    int falls = 0;
    int rises = 0;
    int stays = 0;
    for (int trial = 0; trial < 3000; ++trial) {
        SCOPED_TRACE(trial);
        Gen g(case_seed(91, trial));
        const int spread = trial % 3 == 0 ? 150 : 1;
        const int shift = trial % 3 == 1 ? -355 : trial % 3 == 0 ? -300 : 0; // some underflow
        const auto number = [&] {
            const auto v = static_cast<double>(g.irange(-2, 2));
            const int e = g.irange(0, 4);
            return scale2(v, e * spread + shift);
        };
        const auto n = static_cast<std::size_t>(1 + trial % 4);
        const bool linear_only = trial % 5 == 0;
        std::vector<std::vector<double>> full(n, std::vector<double>(n, 0.0));
        for (std::size_t i = 0; i < n && !linear_only; ++i) {
            for (std::size_t j = i; j < n; ++j) {
                full[i][j] = full[j][i] = number();
            }
        }
        Csr h = linear(static_cast<Index>(n));
        std::vector<double> c;
        std::vector<double> x;
        std::vector<double> x_plus;
        for (std::size_t i = 0; i < n; ++i) {
            for (std::size_t j = 0; j < n; ++j) {
                if (full[i][j] != 0.0) {
                    h.inner.push_back(static_cast<Index>(j));
                    h.values.push_back(full[i][j]);
                }
            }
            h.outer[i + 1] = static_cast<Index>(h.inner.size());
            c.push_back(number());
            x.push_back(number());
            x_plus.push_back(g.irange(0, 2) == 0 ? x.back() : number());
        }
        const hc::ObjectiveChange r = hc::exact_change(hc::CheckedHessian(h.view()), c, x, x_plus);
        ASSERT_TRUE(r.valid);
        Dyadic twice = orc::dy_zero();
        for (std::size_t i = 0; i < n; ++i) {
            for (const auto &[at, sign] : {std::pair{&x_plus, 1.0}, std::pair{&x, -1.0}}) {
                const Dyadic xi = orc::dy_mul(dy(sign), dy((*at)[i]));
                twice = orc::dy_add(twice, orc::dy_mul(dy(2.0), orc::dy_mul(dy(c[i]), xi)));
                for (std::size_t j = 0; j < n; ++j) {
                    twice = orc::dy_add(twice,
                                        orc::dy_mul(xi, orc::dy_mul(dy(full[i][j]), dy((*at)[j]))));
                }
            }
        }
        const int sign = orc::dy_sign(twice);
        EXPECT_EQ(r.falls, sign < 0);
        ++(sign < 0 ? falls : sign > 0 ? rises : stays);
        EXPECT_GE(orc::dy_cmp(orc::dy_mul(dy(2.0), dy(r.hi)), twice), 0);
        EXPECT_LT(orc::dy_cmp(orc::dy_mul(dy(2.0), dy(hc::pred(r.hi))), twice), 0);

        const EnvState before = save_env();
        impose_env(1, true);
        const hc::ObjectiveChange again =
            hc::exact_change(hc::CheckedHessian(h.view()), c, x, x_plus);
        restore_env(before);
        EXPECT_EQ(again.falls, r.falls);
        EXPECT_EQ(again.hi, r.hi);
    }
    EXPECT_GT(falls, 500);
    EXPECT_GT(rises, 500);
    EXPECT_GT(stays, 100);
}

TEST(DescentCertObjective, IsEnclosedClosely) {
    double widest = 0.0;
    for (int trial = 0; trial < 3000; ++trial) {
        SCOPED_TRACE(trial);
        Gen g(case_seed(92, trial));
        const int shift = trial % 3 == 1 ? -355 : trial % 3 == 0 ? -300 : 0; // some underflow
        const auto number = [&] {
            return scale2(static_cast<double>(g.irange(-9, 9)) / 7.0, g.irange(0, 4) + shift);
        };
        const auto n = static_cast<std::size_t>(1 + trial % 4);
        std::vector<std::vector<double>> full(n, std::vector<double>(n, 0.0));
        for (std::size_t i = 0; i < n && trial % 5 != 0; ++i) {
            for (std::size_t j = i; j < n; ++j) {
                full[i][j] = full[j][i] = number();
            }
        }
        Csr h = linear(static_cast<Index>(n));
        std::vector<double> c;
        std::vector<double> x;
        for (std::size_t i = 0; i < n; ++i) {
            for (std::size_t j = 0; j < n; ++j) {
                if (full[i][j] != 0.0) {
                    h.inner.push_back(static_cast<Index>(j));
                    h.values.push_back(full[i][j]);
                }
            }
            h.outer[i + 1] = static_cast<Index>(h.inner.size());
            c.push_back(number());
            x.push_back(number());
        }
        std::vector<double> gradient(n);
        std::vector<double> error(n);
        ASSERT_TRUE(hc::gradient_with_bound(hc::CheckedHessian(h.view()), c, x, gradient, error));
        const hc::ObjectiveRange r = hc::objective_bounds(c, gradient, error, x);
        Dyadic twice = orc::dy_zero();
        double size = 0.0;
        for (std::size_t i = 0; i < n; ++i) {
            twice = orc::dy_add(twice, orc::dy_mul(dy(2.0), orc::dy_mul(dy(c[i]), dy(x[i]))));
            size += 2.0 * std::fabs(c[i] * x[i]);
            for (std::size_t j = 0; j < n; ++j) {
                twice = orc::dy_add(twice,
                                    orc::dy_mul(dy(x[i]), orc::dy_mul(dy(full[i][j]), dy(x[j]))));
                size += std::fabs(x[i] * full[i][j] * x[j]);
            }
        }
        EXPECT_LE(orc::dy_cmp(orc::dy_mul(dy(2.0), dy(r.lo)), twice), 0);
        EXPECT_GE(orc::dy_cmp(orc::dy_mul(dy(2.0), dy(r.hi)), twice), 0);
        if (shift == 0 && size > 0.0) {
            widest = std::max(widest, (r.hi - r.lo) / size);
        }

        const EnvState before = save_env();
        impose_env(1, true);
        const hc::ObjectiveRange again = hc::objective_bounds(c, gradient, error, x);
        restore_env(before);
        EXPECT_EQ(again.lo, r.lo);
        EXPECT_EQ(again.hi, r.hi);
    }
    EXPECT_GT(widest, 0.0);
    EXPECT_LT(widest, 64.0 * 0x1p-53);
}

// 2 q = x1 (c1 + g1) with g1 between 1 and 3: each end takes the error with the sign of x1.
TEST(DescentCertObjective, TakesTheErrorOfTheGradientOnBothSides) {
    for (const double x : {2.0, -2.0}) {
        const hc::ObjectiveRange r =
            hc::objective_bounds(std::vector{1.0, 5.0}, std::vector{2.0, 7.0},
                                 std::vector{1.0, 9.0}, std::vector{x, 0.0});
        EXPECT_NEAR(r.lo, x > 0.0 ? 2.0 : -4.0, 1e-14);
        EXPECT_NEAR(r.hi, x > 0.0 ? 4.0 : -2.0, 1e-14);
        EXPECT_LE(r.lo, x > 0.0 ? 2.0 : -4.0);
        EXPECT_GE(r.hi, x > 0.0 ? 4.0 : -2.0);
    }
}

// 2 q = 1 +- 64 * 2^-55. Each small term is less than half the distance to the next double, so that
// a sum rounded to nearest stays at 1.
TEST(DescentCertObjective, RoundsEverySumOutwards) {
    std::vector<double> x(65, 0x1p-55);
    x[0] = 1.0;
    const std::vector<double> zero(65, 0.0);
    std::vector<double> c(65, -1.0);
    c[0] = 1.0;
    EXPECT_LE(hc::objective_bounds(c, zero, zero, x).lo, 0.5 - 0x1p-50);
    EXPECT_GE(hc::objective_bounds(std::vector<double>(65, 1.0), zero, zero, x).hi, 0.5 + 0x1p-50);
}

TEST(DescentCertObjective, AnEndThatIsNotKnownIsInfinite) {
    const auto range = [](double c, double g, double e, double x) {
        return hc::objective_bounds(std::vector{c}, std::vector{g}, std::vector{e}, std::vector{x});
    };
    const auto nothing_known = [](const hc::ObjectiveRange &r) {
        EXPECT_EQ(r.lo, -kInf);
        EXPECT_EQ(r.hi, kInf);
    };
    for (const double bad : {kInf, -kInf, std::numeric_limits<double>::quiet_NaN()}) {
        nothing_known(range(bad, 0.0, 0.0, 0.0));
        nothing_known(range(0.0, bad, 0.0, 0.0));
        nothing_known(range(0.0, 0.0, bad, 0.0));
        nothing_known(range(0.0, 0.0, 0.0, bad));
    }
    nothing_known(range(1.0, 1.0, -1.0, 1.0));
    // Past the range above: the lower end is still a number.
    const hc::ObjectiveRange high = range(1e200, 1e200, 0.0, 1e200);
    EXPECT_EQ(high.hi, kInf);
    EXPECT_GT(high.lo, 1e307);
    const hc::ObjectiveRange low = range(1e200, 1e200, 0.0, -1e200);
    EXPECT_EQ(low.lo, -kInf);
    EXPECT_LT(low.hi, -1e307);
    // One term past the range each way: nothing is known of the sum.
    nothing_known(hc::objective_bounds(std::vector{1e200, 1e200}, std::vector{1e200, 1e200},
                                       std::vector{0.0, 0.0}, std::vector{1e200, -1e200}));
    EXPECT_THROW((void)hc::objective_bounds(std::vector<double>(2), std::vector<double>(1),
                                            std::vector<double>(1), std::vector<double>(1)),
                 std::invalid_argument);
}

// Zero and near-zero directions.
TEST(DescentCertFixture, ZeroAndNearZeroDirections) {
    for (const double d : {0.0, 0x1p-1074}) { // x + eta rounds back to x
        const Case c = one_var(1.0, -1.0, 0.5, d, 1.0);
        const Readings r = run_module(c);
        ASSERT_TRUE(r.ok_step);
        EXPECT_EQ(r.xp[0], 0.5);
        Tally t;
        check_case(c, t);
        report("fixture d near 0", t);
    }
}

// Overflow that leaves a needed value non-finite is reported.
TEST(DescentCertFixture, OverflowIsRefused) {
    EXPECT_FALSE(run_module(one_var(0x1p1000, 1.0, 0x1p100, 1.0, 1.0)).ok_g);     // H x
    EXPECT_FALSE(run_module(one_var(1.0, -1.0, 0.0, 0x1p1000, 0x1p100)).ok_step); // alpha d
    EXPECT_FALSE(run_module(one_var(1.0, -1.0, kMax, kMax, 1.0)).ok_step);        // x + alpha d
    Readings r = run_module(one_var(0x1p600, -0x1p-600, 0.0, 0x1p300, 1.0));      // d^T H d
    EXPECT_TRUE(!r.ok_p || !r.lm.valid);
    r = run_module(one_var(0.0, -0x1p600, 0.0, 0x1p500, 0x1p100)); // g^T d
    ASSERT_TRUE(r.have_lm);
    EXPECT_FALSE(r.lm.valid);
}

// A partial sum of H x overflows, though starting at g keeps the signed sum finite; the
// magnitude sum overflows too, so the gradient is refused.
TEST(DescentCertFixture, PartialSumOverflowIsRefused) {
    const double big = pow2(1023);
    const Csr h = matrix(3, {0, 3, 3, 3}, {0, 1, 2}, {big, big, big});
    const std::vector<double> g{-big, 0.0, 0.0};
    const std::vector<double> x{1.0, 1.0, -1.0};
    std::vector<double> g_hat(3), eps_g(3);
    EXPECT_FALSE(hc::gradient_with_bound(hc::CheckedHessian(h.view()), g, x, g_hat, eps_g));
}

// Near the largest double: products M - 15 U and seven copies of U/2, with M = DBL_MAX and
// U = 2^971. The plain sums stay finite and the error bounds hold against the exact sum. A row
// whose plain sum of magnitudes overflows is refused by both readers.
TEST(DescentCertFixture, NearLargestProductBoundsHold) {
    const double U = pow2(971);
    const double near_max = kMax - 15.0 * U;
    const double half_u = 0.5 * U;
    const std::vector<double> values = {near_max, half_u, half_u, half_u,
                                        half_u,   half_u, half_u, half_u};
    const Csr h = matrix(8, {0, 8, 8, 8, 8, 8, 8, 8, 8}, {0, 1, 2, 3, 4, 5, 6, 7}, values);
    const std::vector<double> g(8, 0.0), x(8, 1.0);
    std::vector<double> g_hat(8), eps_g(8), h_d(8), eps_h(8);
    const hc::CheckedHessian checked(h.view());
    ASSERT_TRUE(hc::gradient_with_bound(checked, g, x, g_hat, eps_g));
    ASSERT_TRUE(hc::hessian_product_with_bound(checked, x, h_d, eps_h));
    ASSERT_TRUE(std::isfinite(eps_g[0]));
    ASSERT_TRUE(std::isfinite(eps_h[0]));
    const Dyadic exact = h_times(h, x)[0];
    EXPECT_TRUE(within(dy(g_hat[0]), exact, eps_g[0]));
    EXPECT_TRUE(within(dy(h_d[0]), exact, eps_h[0]));

    const Csr big = matrix(2, {0, 2, 2}, {0, 1}, {kMax, -kMax});
    const std::vector<double> ones(2, 1.0), zeros(2, 0.0);
    std::vector<double> g_hat2(2), eps_g2(2), h_d2(2), eps_h2(2);
    const hc::CheckedHessian big_checked(big.view());
    EXPECT_FALSE(hc::gradient_with_bound(big_checked, zeros, ones, g_hat2, eps_g2));
    EXPECT_FALSE(hc::hessian_product_with_bound(big_checked, ones, h_d2, eps_h2));
}

// Underflow: steps of a few eta from a subnormal x.
TEST(DescentCertFixture, SubnormalSteps) {
    Tally t;
    for (int k = 1; k <= 8; ++k) {
        check_case(one_var(0.0, -1.0, static_cast<double>(k) * pow2(-1074), 1.0, pow2(-1074)), t);
        check_case(one_var(1.0, -0x1p-1000, 0.0, pow2(-1074), static_cast<double>(k)), t);
    }
    report("fixture subnormal steps", t);
    const Readings r = run_module(one_var(0.0, -1.0, pow2(-1074), 1.0, pow2(-1074)));
    ASSERT_TRUE(r.ok_step);
    EXPECT_EQ(r.xp[0], 2.0 * pow2(-1074));
}

// Non-finite inputs are reported (false / invalid), never thrown; malformed sizes and views throw
// std::invalid_argument.
TEST(DescentCertFixture, NonFiniteInputsAreReported) {
    const std::array<double, 3> bad = {kNaN, kInf, -kInf};
    for (double b : bad) {
        for (int where = 0; where < 4; ++where) {
            Case c = one_var(1.0, -1.0, 0.0, 1.0, 0.5);
            (where == 0 ? c.h.values[0] : where == 1 ? c.g[0] : where == 2 ? c.x[0] : c.d[0]) = b;
            const Readings r = run_module(c);
            if (where == 0) {
                EXPECT_FALSE(r.ok_h);
                EXPECT_FALSE(r.ok_g);
                EXPECT_FALSE(r.ok_p);
            } else if (where == 1) {
                EXPECT_FALSE(r.ok_g);
            } else if (where == 2) {
                EXPECT_FALSE(r.ok_g);
                EXPECT_FALSE(r.ok_step);
            } else {
                EXPECT_FALSE(r.ok_p);
                EXPECT_FALSE(r.ok_step);
            }
        }
    }
    // The step: NaN, negative, infinite alpha.
    std::vector<double> x = {1.0}, d = {1.0}, lo = {-kInf}, up = {kInf}, xp(1);
    for (double a : {kNaN, -1.0, kInf, -0x1p-1074}) {
        EXPECT_FALSE(hc::rounded_step(x, a, d, lo, up, {}, xp)) << a;
    }
    // Unordered or NaN boxes, a snap value that is not a bound.
    for (const auto &box : std::vector<std::array<double, 2>>{
             {2.0, 1.0}, {kNaN, 1.0}, {0.0, kNaN}, {kInf, kInf}, {-kInf, -kInf}}) {
        std::vector<double> l = {box[0]}, u = {box[1]};
        EXPECT_FALSE(hc::rounded_step(x, 1.0, d, l, u, {}, xp));
    }
    std::vector<double> l = {0.0}, u = {4.0};
    const std::array<hc::Snap, 1> off = {hc::Snap{0, 3.0}};
    EXPECT_FALSE(hc::rounded_step(x, 1.0, d, l, u, off, xp));
    const std::array<hc::Snap, 1> on = {hc::Snap{0, 4.0}};
    EXPECT_TRUE(hc::rounded_step(x, 1.0, d, l, u, on, xp));
    EXPECT_EQ(xp[0], 4.0);
    // Programming errors throw.
    EXPECT_THROW((void)hc::rounded_step(x, 1.0, std::vector<double>{1.0, 2.0}, lo, up, {}, xp),
                 std::invalid_argument);
    const std::array<hc::Snap, 1> out_of_range = {hc::Snap{3, 0.0}};
    EXPECT_THROW((void)hc::rounded_step(x, 1.0, d, lo, up, out_of_range, xp),
                 std::invalid_argument);
    const std::array<hc::Snap, 2> twice = {hc::Snap{0, 4.0}, hc::Snap{0, 0.0}};
    EXPECT_THROW((void)hc::rounded_step(x, 1.0, d, l, u, twice, xp), std::invalid_argument);
    const std::vector<Index> outer = {0, 1}, inner_bad = {5};
    const std::vector<double> vals = {1.0};
    double hm = 0.0;
    EXPECT_THROW(
        (void)hc::hessian_entry_bound(
            hc::CheckedHessian(hc::SymCsrView{1, outer.data(), inner_bad.data(), vals.data()}), hm),
        std::invalid_argument);
    const std::vector<Index> outer_bad = {1, 1};
    EXPECT_THROW(
        (void)hc::hessian_entry_bound(
            hc::CheckedHessian(hc::SymCsrView{1, outer_bad.data(), inner_bad.data(), vals.data()}),
            hm),
        std::invalid_argument);
    EXPECT_THROW((void)hc::CheckedHessian(hc::SymCsrView{-1, nullptr, nullptr, nullptr}),
                 std::invalid_argument);
    EXPECT_THROW((void)hc::CheckedHessian(hc::SymCsrView{1, nullptr, nullptr, nullptr}),
                 std::invalid_argument);
    const std::vector<Index> outer_decreasing = {0, 1, 0};
    const std::vector<Index> inner_zero = {0};
    EXPECT_THROW((void)hc::CheckedHessian(
                     hc::SymCsrView{2, outer_decreasing.data(), inner_zero.data(), vals.data()}),
                 std::invalid_argument);
    EXPECT_THROW((void)hc::CheckedHessian(hc::SymCsrView{1, outer.data(), nullptr, vals.data()}),
                 std::invalid_argument);
}

// H must be the matrix of a quadratic model: symmetric, finite, no duplicate entries.
TEST(DescentCertFixture, HessianEntryBound) {
    double hm = 0.0;
    const std::vector<Index> outer = {0, 2, 4};
    const std::vector<Index> inner = {0, 1, 0, 1};
    std::vector<double> v = {1.0, -3.0, -3.0, 2.0};
    EXPECT_TRUE(hc::hessian_entry_bound(
        hc::CheckedHessian(hc::SymCsrView{2, outer.data(), inner.data(), v.data()}), hm));
    EXPECT_EQ(hm, 3.0);
    v[1] = -3.5;
    EXPECT_FALSE(hc::hessian_entry_bound(
        hc::CheckedHessian(hc::SymCsrView{2, outer.data(), inner.data(), v.data()}), hm));
    const std::vector<Index> outer2 = {0, 2, 2};
    const std::vector<Index> dup = {0, 0};
    const std::vector<double> v2 = {1.0, 1.0};
    EXPECT_FALSE(hc::hessian_entry_bound(
        hc::CheckedHessian(hc::SymCsrView{2, outer2.data(), dup.data(), v2.data()}), hm));
    const std::vector<Index> outer3 = {0, 1, 1};
    const std::vector<Index> off = {1};
    const std::vector<double> v3 = {1.0};
    EXPECT_FALSE(hc::hessian_entry_bound(
        hc::CheckedHessian(hc::SymCsrView{2, outer3.data(), off.data(), v3.data()}), hm));
    EXPECT_TRUE(hc::hessian_entry_bound(
        hc::CheckedHessian(hc::SymCsrView{0, nullptr, nullptr, nullptr}), hm));
    EXPECT_EQ(hm, 0.0);
}

namespace {

struct LowRank {
    Index vars = 0;
    Index p = 0;
    Index q = 0;
    std::vector<double> u;
    std::vector<double> theta;
    std::vector<double> v;
    [[nodiscard]] hc::LowRankView view() const {
        return {vars, p, q, u.data(), theta.data(), v.data()};
    }
};
hc::SymCsrView with_low_rank(const Csr &h, const LowRank &lr) {
    hc::SymCsrView out = h.view();
    out.low_rank = lr.view();
    return out;
}
std::vector<double> full_dense(const Csr &s, const LowRank &lr) {
    const Index n = s.n;
    std::vector<double> a(static_cast<std::size_t>(n * n), 0.0);
    for (Index j = 0; j < n; ++j) {
        for (Index t = s.outer[j]; t < s.outer[j + 1]; ++t) {
            a[static_cast<std::size_t>(j * n + s.inner[t])] += s.values[t];
        }
    }
    for (Index j = 0; j < lr.vars; ++j) {
        for (Index i = 0; i < lr.vars; ++i) {
            double sum = 0.0;
            for (Index k = 0; k < lr.p; ++k) {
                sum += lr.theta[k] * lr.u[static_cast<std::size_t>(j + k * lr.vars)] *
                       lr.u[static_cast<std::size_t>(i + k * lr.vars)];
            }
            for (Index k = 0; k < lr.q; ++k) {
                sum -= lr.v[static_cast<std::size_t>(j + k * lr.vars)] *
                       lr.v[static_cast<std::size_t>(i + k * lr.vars)];
            }
            a[static_cast<std::size_t>(j * n + i)] += sum;
        }
    }
    return a;
}
Csr dense_csr(const std::vector<double> &a, Index n) {
    std::vector<char> keep(a.size(), 1);
    return from_dense(a, n, keep);
}

} // namespace

TEST(DescentCertLowRank, SmallMultiplesOfAQuarterMatchTheFullMatrix) {
    const Index n = 3;
    const Csr s = matrix(n, {0, 2, 4, 5}, {0, 1, 0, 2, 1}, {2.0, 0.5, 0.5, 0.25, 0.25});
    LowRank lr;
    lr.vars = 2;
    lr.p = 1;
    lr.q = 1;
    lr.u = {0.5, -0.25};
    lr.theta = {1.0};
    lr.v = {0.25, 0.75};
    const Csr full = dense_csr(full_dense(s, lr), n);
    const std::vector<double> c{1.0, -0.5, 0.25};
    const std::vector<double> x{1.0, 0.5, -0.75};
    const std::vector<double> d{0.25, -1.0, 0.5};
    const std::vector<double> xp{0.5, 1.0, -0.25};
    const hc::CheckedHessian low(with_low_rank(s, lr));
    const hc::CheckedHessian dense(full.view());
    std::vector<double> g_low(n), e_low(n), g_full(n), e_full(n);
    ASSERT_TRUE(hc::gradient_with_bound(low, c, x, g_low, e_low));
    ASSERT_TRUE(hc::gradient_with_bound(dense, c, x, g_full, e_full));
    EXPECT_EQ(g_low, g_full);
    std::vector<orc::Dyadic> exact = h_times(full, x);
    for (std::size_t j = 0; j < static_cast<std::size_t>(n); ++j) {
        exact[j] = orc::dy_add(exact[j], dy(c[j]));
        EXPECT_TRUE(within(dy(g_low[j]), exact[j], e_low[j]));
        EXPECT_TRUE(within(dy(g_full[j]), exact[j], e_full[j]));
    }
    ASSERT_TRUE(hc::hessian_product_with_bound(low, d, g_low, e_low));
    ASSERT_TRUE(hc::hessian_product_with_bound(dense, d, g_full, e_full));
    EXPECT_EQ(g_low, g_full);
    exact = h_times(full, d);
    for (std::size_t j = 0; j < static_cast<std::size_t>(n); ++j) {
        EXPECT_TRUE(within(dy(g_low[j]), exact[j], e_low[j]));
        EXPECT_TRUE(within(dy(g_full[j]), exact[j], e_full[j]));
    }
    const hc::LineModel lm_low = hc::exact_line_model(low, c, x, d);
    const hc::LineModel lm_full = hc::exact_line_model(dense, c, x, d);
    ASSERT_TRUE(lm_low.valid);
    ASSERT_TRUE(lm_full.valid);
    EXPECT_EQ(lm_low.gamma_hat, lm_full.gamma_hat);
    EXPECT_EQ(lm_low.gamma_hi, lm_full.gamma_hi);
    EXPECT_EQ(lm_low.kappa_hat, lm_full.kappa_hat);
    EXPECT_EQ(lm_low.kappa_lo, lm_full.kappa_lo);
    EXPECT_EQ(lm_low.kappa_hi, lm_full.kappa_hi);
    const hc::ObjectiveChange ch_low = hc::exact_change(low, c, x, xp);
    const hc::ObjectiveChange ch_full = hc::exact_change(dense, c, x, xp);
    ASSERT_TRUE(ch_low.valid);
    ASSERT_TRUE(ch_full.valid);
    EXPECT_EQ(ch_low.falls, ch_full.falls);
    EXPECT_EQ(ch_low.hi, ch_full.hi);
    double h_low = 0.0;
    double h_full = 0.0;
    ASSERT_TRUE(hc::hessian_entry_bound(low, h_low));
    ASSERT_TRUE(hc::hessian_entry_bound(dense, h_full));
    const std::vector<double> dense_values = full_dense(s, lr);
    double exact_max = 0.0;
    for (const double v : dense_values) {
        exact_max = std::max(exact_max, std::fabs(v));
    }
    EXPECT_GE(h_low, exact_max);
    EXPECT_EQ(h_full, exact_max);
}

// A column of v with two terms of d: the bound counts two terms. With v all 0 and d with two
// nonzero entries, s = 0 and e = 4 eta; with d = 0, s = 0 and e = 0.
TEST(DescentCertLowRank, TheInnerProductBoundCountsTheTermsAdded) {
    LowRank lr;
    lr.vars = 1000;
    lr.q = 1;
    lr.v = std::vector<double>(1000, 0.0);
    hc::LowRankWork work;
    work.prepare(lr.view());
    std::vector<double> d(1000, 0.0);
    ASSERT_TRUE(hc::low_rank_product(lr.view(), d, work));
    EXPECT_EQ(work.t_v[0], 0.0);
    EXPECT_EQ(work.e_v[0], 0.0);
    d[0] = 1.0;
    d[1] = 1.0;
    ASSERT_TRUE(hc::low_rank_product(lr.view(), d, work));
    EXPECT_EQ(work.t_v[0], 0.0);
    EXPECT_EQ(work.e_v[0], 4.0 * std::numeric_limits<double>::denorm_min());
}

// Every low-rank array is scanned: non-finite entries and non-positive theta are refused.
TEST(DescentCertLowRank, NonFiniteEntriesAndNonPositiveWeightsAreRefused) {
    const Csr s = matrix(2, {0, 1, 2}, {0, 1}, {1.0, 1.0});
    LowRank lr;
    lr.vars = 2;
    lr.p = 1;
    lr.q = 1;
    lr.u = {0.5, -0.25};
    lr.theta = {1.0};
    lr.v = {0.25, 0.75};
    const auto accepted = [&s](const LowRank &part) {
        return hc::CheckedHessian(with_low_rank(s, part)).values_finite();
    };
    ASSERT_TRUE(accepted(lr));
    for (const double bad : {kNaN, kInf, -kInf}) {
        for (std::size_t i = 0; i < 2; ++i) {
            LowRank changed = lr;
            changed.v[i] = bad;
            EXPECT_FALSE(accepted(changed)) << "v[" << i << "] = " << bad;
            changed = lr;
            changed.u[i] = bad;
            EXPECT_FALSE(accepted(changed)) << "u[" << i << "] = " << bad;
        }
        LowRank changed = lr;
        changed.theta[0] = bad;
        EXPECT_FALSE(accepted(changed)) << "theta = " << bad;
    }
    for (const double bad : {0.0, -1.0}) {
        LowRank changed = lr;
        changed.theta[0] = bad;
        EXPECT_FALSE(accepted(changed)) << "theta = " << bad;
    }
}

TEST(DescentCertLowRank, ZerosInTheDirectionMatchTheFullMatrix) {
    const Index n = 4;
    const Csr s = matrix(n, {0, 2, 4, 6, 8}, {0, 1, 0, 2, 1, 3, 2, 3},
                         {2.0, 0.5, 0.5, 0.25, 0.25, 0.5, 0.5, 0.25});
    LowRank lr;
    lr.vars = 3;
    lr.p = 1;
    lr.q = 1;
    lr.u = {0.5, -0.25, 0.25};
    lr.theta = {1.0};
    lr.v = {0.25, 0.75, -0.5};
    const Csr full = dense_csr(full_dense(s, lr), n);
    const std::vector<double> c{1.0, -0.5, 0.25, -0.25};
    const std::vector<double> x{1.0, 0.5, -0.75, 0.25};
    const std::vector<std::vector<double>> directions{
        {0.25, 0.0, -1.0, 0.0},
        {0.0, 0.0, 0.0, 0.0},
    };
    const hc::CheckedHessian low(with_low_rank(s, lr));
    const hc::CheckedHessian dense(full.view());
    for (std::size_t t = 0; t < directions.size(); ++t) {
        SCOPED_TRACE(t);
        const std::vector<double> &d = directions[t];
        std::vector<double> h_low(n), e_low(n), h_full(n), e_full(n);
        ASSERT_TRUE(hc::hessian_product_with_bound(low, d, h_low, e_low));
        ASSERT_TRUE(hc::hessian_product_with_bound(dense, d, h_full, e_full));
        EXPECT_EQ(h_low, h_full);
        const std::vector<orc::Dyadic> exact = h_times(full, d);
        for (std::size_t j = 0; j < static_cast<std::size_t>(n); ++j) {
            EXPECT_TRUE(within(dy(h_low[j]), exact[j], e_low[j]));
            EXPECT_TRUE(within(dy(h_full[j]), exact[j], e_full[j]));
        }
        const hc::LineModel lm_low = hc::exact_line_model(low, c, x, d);
        const hc::LineModel lm_full = hc::exact_line_model(dense, c, x, d);
        ASSERT_TRUE(lm_low.valid);
        ASSERT_TRUE(lm_full.valid);
        EXPECT_EQ(lm_low.gamma_hat, lm_full.gamma_hat);
        EXPECT_EQ(lm_low.gamma_hi, lm_full.gamma_hi);
        EXPECT_EQ(lm_low.kappa_hat, lm_full.kappa_hat);
        EXPECT_EQ(lm_low.kappa_lo, lm_full.kappa_lo);
        EXPECT_EQ(lm_low.kappa_hi, lm_full.kappa_hi);
    }
}

TEST(DescentCertLowRank, GeneralDataErrorIsWithinTheBoundAndUseful) {
    int compared = 0;
    for (int trial = 0; trial < 200; ++trial) {
        SCOPED_TRACE(trial);
        Gen g(0x9E3779B97F4A7C15ULL ^ static_cast<std::uint64_t>(trial));
        const Index n = 4 + trial % 3;
        const Index vars = n;
        LowRank lr;
        lr.vars = vars;
        lr.p = 2;
        lr.q = 2;
        lr.theta.resize(2);
        lr.u.resize(static_cast<std::size_t>(vars * lr.p));
        lr.v.resize(static_cast<std::size_t>(vars * lr.q));
        for (double &v : lr.theta) {
            v = 1.0 + std::fabs(g.val(-27, 26));
        }
        for (double &v : lr.u) {
            v = g.val(-27, 26);
        }
        for (Index k = 0; k < lr.q; ++k) {
            for (Index i = 0; i < vars; ++i) {
                lr.v[static_cast<std::size_t>(i + k * vars)] =
                    0.5 * lr.u[static_cast<std::size_t>(i + k * vars)];
            }
        }
        std::vector<double> dense_s(static_cast<std::size_t>(n * n), 0.0);
        for (Index j = 0; j < n; ++j) {
            for (Index i = 0; i <= j; ++i) {
                if (i == j || g.chance(1, 3)) {
                    double v = g.val(-27, 26);
                    if (i == j) {
                        v = std::fabs(v);
                    }
                    dense_s[static_cast<std::size_t>(j * n + i)] = v;
                    dense_s[static_cast<std::size_t>(i * n + j)] = v;
                }
            }
        }
        std::vector<char> keep(dense_s.size(), 0);
        for (std::size_t k = 0; k < dense_s.size(); ++k) {
            keep[k] = dense_s[k] != 0.0 ? 1 : 0;
        }
        const Csr s = from_dense(dense_s, n, keep);
        std::vector<double> gvec(static_cast<std::size_t>(n));
        std::vector<double> x(static_cast<std::size_t>(n));
        std::vector<double> d(static_cast<std::size_t>(n));
        for (std::size_t j = 0; j < static_cast<std::size_t>(n); ++j) {
            gvec[j] = g.val(-27, 26);
            x[j] = g.val(-27, 26);
            d[j] = g.val(-27, 26);
        }
        std::vector<orc::Dyadic> exact_h(static_cast<std::size_t>(n * n), orc::dy_zero());
        for (Index j = 0; j < n; ++j) {
            for (Index t = s.outer[j]; t < s.outer[j + 1]; ++t) {
                const auto at = static_cast<std::size_t>(j * n + s.inner[t]);
                exact_h[at] = orc::dy_add(exact_h[at], dy(s.values[t]));
            }
        }
        for (Index j = 0; j < vars; ++j) {
            for (Index i = 0; i < vars; ++i) {
                orc::Dyadic sum = orc::dy_zero();
                for (Index k = 0; k < lr.p; ++k) {
                    const auto uj = static_cast<std::size_t>(j + k * lr.vars);
                    const auto ui = static_cast<std::size_t>(i + k * lr.vars);
                    sum = orc::dy_add(
                        sum, orc::dy_mul(dy(lr.theta[k]), orc::dy_mul(dy(lr.u[uj]), dy(lr.u[ui]))));
                }
                for (Index k = 0; k < lr.q; ++k) {
                    const auto vj = static_cast<std::size_t>(j + k * lr.vars);
                    const auto vi = static_cast<std::size_t>(i + k * lr.vars);
                    sum = orc::dy_sub(sum, orc::dy_mul(dy(lr.v[vj]), dy(lr.v[vi])));
                }
                const auto at = static_cast<std::size_t>(j * n + i);
                exact_h[at] = orc::dy_add(exact_h[at], sum);
            }
        }
        std::vector<orc::Dyadic> hx(static_cast<std::size_t>(n), orc::dy_zero());
        std::vector<orc::Dyadic> hd(static_cast<std::size_t>(n), orc::dy_zero());
        for (Index j = 0; j < n; ++j) {
            for (Index i = 0; i < n; ++i) {
                const auto h = exact_h[static_cast<std::size_t>(j * n + i)];
                hx[static_cast<std::size_t>(j)] =
                    orc::dy_add(hx[static_cast<std::size_t>(j)],
                                orc::dy_mul(h, dy(x[static_cast<std::size_t>(i)])));
                hd[static_cast<std::size_t>(j)] =
                    orc::dy_add(hd[static_cast<std::size_t>(j)],
                                orc::dy_mul(h, dy(d[static_cast<std::size_t>(i)])));
            }
        }
        const hc::CheckedHessian low(with_low_rank(s, lr));
        std::vector<double> g_low(static_cast<std::size_t>(n));
        std::vector<double> e_low(static_cast<std::size_t>(n));
        std::vector<double> p_low(static_cast<std::size_t>(n));
        std::vector<double> pe_low(static_cast<std::size_t>(n));
        ASSERT_TRUE(hc::gradient_with_bound(low, gvec, x, g_low, e_low));
        ASSERT_TRUE(hc::hessian_product_with_bound(low, d, p_low, pe_low));
        const std::vector<double> dense_h = full_dense(s, lr);
        const Csr full = dense_csr(dense_h, n);
        const hc::CheckedHessian dense(full.view());
        std::vector<double> g_full(static_cast<std::size_t>(n));
        std::vector<double> e_full(static_cast<std::size_t>(n));
        std::vector<double> p_full(static_cast<std::size_t>(n));
        std::vector<double> pe_full(static_cast<std::size_t>(n));
        ASSERT_TRUE(hc::gradient_with_bound(dense, gvec, x, g_full, e_full));
        ASSERT_TRUE(hc::hessian_product_with_bound(dense, d, p_full, pe_full));
        for (std::size_t j = 0; j < static_cast<std::size_t>(n); ++j) {
            const orc::Dyadic exact_g = orc::dy_add(hx[j], dy(gvec[j]));
            EXPECT_TRUE(within(dy(g_low[j]), exact_g, e_low[j]));
            EXPECT_TRUE(within(dy(p_low[j]), hd[j], pe_low[j]));
            if (e_full[j] > 0.0) {
                EXPECT_LE(e_low[j], 1e3 * e_full[j]);
                ++compared;
            }
            if (pe_full[j] > 0.0) {
                EXPECT_LE(pe_low[j], 1e3 * pe_full[j]);
            }
        }
    }
    EXPECT_GT(compared, 900);
}

// The error of a weighted inner product is added to the row bound upward. Without it the base
// bound is a few eta and the exact error is 1.
TEST(DescentCertLowRank, TheWeightedInnerProductErrorIsInTheGradientBound) {
    LowRank lr;
    lr.vars = 3;
    lr.p = 1;
    lr.u = {1.0, 1.0, 1.0};
    lr.theta = {1.0};
    const Csr s = linear(3);
    const hc::CheckedHessian low(with_low_rank(s, lr));
    const std::vector<double> g(3, 0.0);
    const std::vector<double> x{0x1p60, 1.0, -0x1p60};
    std::vector<double> g_hat(3);
    std::vector<double> eps(3);
    ASSERT_TRUE(hc::gradient_with_bound(low, g, x, g_hat, eps));
    for (std::size_t j = 0; j < 3; ++j) {
        EXPECT_TRUE(within(dy(g_hat[j]), dy(1.0), eps[j]));
    }
    EXPECT_EQ(g_hat[0], 0.0);
    EXPECT_GE(eps[0], 0.5);
}

// The error of a v inner product is added to the row bound upward. Without it the base bound is
// a few eta and the exact error is 1.
TEST(DescentCertLowRank, TheVInnerProductErrorIsInTheProductBound) {
    LowRank lr;
    lr.vars = 3;
    lr.q = 1;
    lr.v = {1.0, 1.0, 1.0};
    const Csr s = linear(3);
    const hc::CheckedHessian low(with_low_rank(s, lr));
    const std::vector<double> d{0x1p60, 1.0, -0x1p60};
    std::vector<double> h_d(3);
    std::vector<double> eps(3);
    ASSERT_TRUE(hc::hessian_product_with_bound(low, d, h_d, eps));
    for (std::size_t j = 0; j < 3; ++j) {
        EXPECT_TRUE(within(dy(h_d[j]), dy(-1.0), eps[j]));
    }
    EXPECT_EQ(h_d[0], 0.0);
    EXPECT_GE(eps[0], 0.5);
}

// u = 2^-600, theta = 1, x = d = 2^-600: the exact product is 2^-1800, below the range of
// a double, and the enclosure still holds it.
TEST(DescentCertLowRank, ProductsBelowTheRangeStayEnclosed) {
    LowRank lr;
    lr.vars = 1;
    lr.p = 1;
    lr.u = {0x1p-600};
    lr.theta = {1.0};
    const Csr sparse = linear(1);
    const hc::CheckedHessian low(with_low_rank(sparse, lr));
    const std::vector<double> g{0.0};
    const std::vector<double> x{0x1p-600};
    std::vector<double> g_hat(1), eps_g(1), h_d(1), eps_h(1);
    ASSERT_TRUE(hc::gradient_with_bound(low, g, x, g_hat, eps_g));
    ASSERT_TRUE(hc::hessian_product_with_bound(low, x, h_d, eps_h));
    const orc::Dyadic u = dy(0x1p-600);
    const orc::Dyadic exact = orc::dy_mul(u, orc::dy_mul(dy(1.0), orc::dy_mul(u, dy(0x1p-600))));
    ASSERT_NE(orc::dy_sign(exact), 0);
    EXPECT_TRUE(within(dy(g_hat[0]), exact, eps_g[0]));
    EXPECT_TRUE(within(dy(h_d[0]), exact, eps_h[0]));
}

// u = 2^1000, theta = 1, d = 2^20: u'd = 2^1020 and H d = 2^2020, no double: both are refused.
TEST(DescentCertLowRank, AnOverflowingProductIsRefused) {
    LowRank lr;
    lr.vars = 1;
    lr.p = 1;
    lr.u = {0x1p1000};
    lr.theta = {1.0};
    const Csr sparse = linear(1);
    const hc::CheckedHessian low(with_low_rank(sparse, lr));
    const std::vector<double> d{0x1p20};
    const std::vector<double> g{0.0};
    std::vector<double> h_d(1), eps_h(1), g_hat(1), eps_g(1);
    EXPECT_FALSE(hc::hessian_product_with_bound(low, d, h_d, eps_h));
    EXPECT_FALSE(hc::gradient_with_bound(low, g, d, g_hat, eps_g));
}

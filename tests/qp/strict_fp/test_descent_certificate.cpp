// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// The descent certificate of the certified active-set kernel
// (detail/qp/kernel/descent_certificate.h), tested against an EXACT oracle
// (qp/support/cert_exact_oracle.h: big-integer arithmetic on the decoded bit patterns; every
// quantity compared here -- the model q(x) = g^T x + 1/2 x^T H x at stored doubles, slopes,
// curvatures, step deviations -- is a dyadic rational, decided with no floating-point operation
// and no tolerance).
//
// Statements, per case:
//   (a) the rounded step: |x+_j - (x_j + alpha d_j)| <= delta_hi_j exactly; a moved coordinate
//       lies in its box; a snapped one equals its bound; a copied one (d_j = 0) is x_j bitwise
//       with delta_hi_j = 0;
//   (b) |g_hat - (g + H x)| <= eps_g and |h_d - H d| <= eps_h componentwise;
//   (c) gamma = (g + H x)^T d <= gamma_hi and kappa_lo <= kappa = d^T H d <= kappa_hi, with
//       kappa_lo = kappa_hi = 0 exactly where no term of kappa has three nonzero factors;
//   (d) the step rule: alpha >= 0; alpha = 0 for a moving kind only with kToBlocker; for every
//       returned alpha > 0, alpha gamma_hi + 1/2 alpha^2 kappa_hi < 0 and the ideal point
//       x + alpha d decreases q; kLineMinimizer only with kappa > 0; kUnbounded only on a ray along
//       which q is unbounded below;
//   (e) certified => q(x+) < q(x) for the stored x, x+ (THE soundness statement: a certified
//       descent that is false in exact arithmetic is an UNSOUND verdict), and t_hi >=
//       q(x+) - q(x) whenever t_hi is finite;
//   (f) x+ == x bitwise => not certified;
// plus the environment runs: every output bit-identical when the caller has flush-to-zero +
// denormals-are-zero or any of the four rounding modes set.
// Pass criterion: ZERO unsound verdicts. Declines are allowed and reported per family: cases with
// q(x+) < q(x) exactly that were not certified, bucketed by the true decrease relative to
// |g|^T |x| + |x|^T |H| |x| (a decrease at the level of the rounding of q itself cannot be
// certified by any bound of this kind), and cases where the rule returned no step although an
// exactly decreasing step in (0, alpha_max] exists. For the declined true decreases of rule-chosen
// steps a [CERT-DECLINE] line charges each to the dominant overhead term of T_hi (or to a clamp, or
// to a non-finite T_hi) and counts what three tighter variants of the bound would have certified
// (plain double arithmetic: informational, not evidence of soundness).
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
    double alpha = 0.0;      // the step when the rule gives no moving step (or use_rule is false)
    double alpha_max = kInf; // the ratio test's step to the nearest blocker
    bool use_rule = true;
    bool force_snaps = false;    // apply the snaps whatever the rule says
    std::vector<hc::Snap> snaps; // applied when the rule returns kToBlocker at alpha_max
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

bool moving(hc::StepKind k) {
    return k == hc::StepKind::kToBlocker || k == hc::StepKind::kLineMinimizer ||
           k == hc::StepKind::kSafeUndecided;
}

struct Readings {
    bool ok_h = false;
    double h_max = kNaN;
    bool ok_g = false, ok_p = false;
    std::vector<double> g_hat, eps_g, h_d, eps_h;
    bool have_lm = false;
    hc::LineModel lm{};
    bool have_step = false;
    hc::StepChoice step{hc::StepKind::kNoCertifiedStep, 0.0};
    double alpha = 0.0;
    std::vector<hc::Snap> snaps_used;
    bool ok_axpy = false;
    std::vector<double> xp, dh;
    bool have_rd = false;
    hc::DescentReading rd{false, kNaN};

    [[nodiscard]] std::vector<std::uint64_t> bits() const {
        std::vector<std::uint64_t> b;
        auto put = [&](double v) { b.push_back(std::bit_cast<std::uint64_t>(v)); };
        auto putv = [&](const std::vector<double> &v) {
            for (double x : v) {
                put(x);
            }
        };
        b.push_back((ok_h ? 1u : 0u) | (ok_g ? 2u : 0u) | (ok_p ? 4u : 0u) | (have_lm ? 8u : 0u) |
                    (lm.valid ? 16u : 0u) | (ok_axpy ? 32u : 0u) | (rd.certified ? 64u : 0u));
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
        b.push_back(static_cast<std::uint64_t>(step.kind));
        put(step.alpha);
        put(alpha);
        if (ok_axpy) {
            putv(xp);
            putv(dh);
        }
        put(rd.t_hi);
        return b;
    }
};

Readings run_module(const Case &c) {
    Readings r;
    const auto n = static_cast<std::size_t>(c.h.n);
    const hc::SymCsrView hv = c.h.view();
    r.ok_h = hc::hessian_entry_bound(hv, r.h_max);
    r.g_hat.assign(n, 0.0);
    r.eps_g.assign(n, 0.0);
    r.h_d.assign(n, 0.0);
    r.eps_h.assign(n, 0.0);
    r.ok_g = hc::gradient_with_bound(hv, c.g, c.x, r.g_hat, r.eps_g);
    r.ok_p = hc::hessian_product_with_bound(hv, c.d, r.h_d, r.eps_h);
    if (r.ok_g && r.ok_p) {
        r.lm = hc::bound_line_model(hv, r.g_hat, r.eps_g, c.d, r.h_d, r.eps_h);
        r.have_lm = true;
        r.step = hc::choose_step(r.lm, c.alpha_max);
        r.have_step = true;
    }
    r.alpha = c.alpha;
    if (c.use_rule && r.have_step && moving(r.step.kind)) {
        r.alpha = r.step.alpha;
        if (r.step.kind == hc::StepKind::kToBlocker && r.step.alpha == c.alpha_max) {
            r.snaps_used = c.snaps;
        }
    }
    if (c.force_snaps) {
        r.snaps_used = c.snaps;
    }
    r.xp.assign(n, 0.0);
    r.dh.assign(n, 0.0);
    r.ok_axpy = hc::certified_axpy(c.x, r.alpha, c.d, c.lower, c.upper, r.snaps_used, r.xp, r.dh);
    if (r.ok_axpy && r.have_lm) {
        r.rd = hc::certify_descent(r.alpha, r.lm, r.g_hat, r.eps_g, r.h_d, r.eps_h, r.dh, r.h_max);
        r.have_rd = true;
    }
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

/// 2 q(v) = 2 g^T v + v^T H v, exactly.
Dyadic two_q(const Csr &h, const std::vector<double> &g, const std::vector<double> &v) {
    const std::vector<Dyadic> hv = h_times(h, v);
    Dyadic s = orc::dy_zero();
    for (std::size_t j = 0; j < v.size(); ++j) {
        const Dyadic vj = dy(v[j]);
        s = orc::dy_add(s, orc::dy_mul(orc::dy_mul(dy(2.0), dy(g[j])), vj));
        s = orc::dy_add(s, orc::dy_mul(vj, hv[j]));
    }
    return s;
}

/// |g|^T |v| + |v|^T |H| |v|, exactly (the scale of q's own rounding).
Dyadic q_scale(const Csr &h, const std::vector<double> &g, const std::vector<double> &v) {
    Dyadic s = orc::dy_zero();
    for (std::size_t j = 0; j < v.size(); ++j) {
        s = orc::dy_add(s, orc::dy_abs(orc::dy_mul(dy(g[j]), dy(v[j]))));
    }
    for (Index j = 0; j < h.n; ++j) {
        for (Index p = h.outer[static_cast<std::size_t>(j)];
             p < h.outer[static_cast<std::size_t>(j) + 1]; ++p) {
            const auto k = static_cast<std::size_t>(h.inner[static_cast<std::size_t>(p)]);
            s = orc::dy_add(
                s, orc::dy_abs(orc::dy_mul(orc::dy_mul(dy(v[static_cast<std::size_t>(j)]),
                                                       dy(h.values[static_cast<std::size_t>(p)])),
                                           dy(v[k]))));
        }
    }
    return s;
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

constexpr int kBuckets = 5;
constexpr std::array<const char *, kBuckets> kBucketNames = {"<2^-50", "2^-50..-40", "2^-40..-20",
                                                             ">=2^-20", "scale0"};

// Attribution of the declined true decreases of rule-chosen steps (informational, computed in plain
// double arithmetic from the module's own outputs): each decline is charged to the largest of the
// non-negative overhead terms by which T_hi exceeds the estimate alpha gamma_hat + 1/2 alpha^2
// kappa_hat of the line decrease. "dev" is a deviation bound delta_hi_j less its eta part; the eta
// parts (times BIG_j) form the underflow term.
constexpr int kTerms = 8;
constexpr std::array<const char *, kTerms> kTermNames = {"slope-encl", "curv-encl",     "|g|*dev",
                                                         "eps_g*dev",  "a(|Hd|+e)*dev", "2nd-order",
                                                         "eta-terms",  "non-finite"};
constexpr int kRelBins = 7;
constexpr std::array<const char *, kRelBins> kRelNames = {
    "<2^-60", "2^-60..-50", "2^-50..-40", "2^-40..-30", "2^-30..-20", ">=2^-20", "scale0"};

struct Tally {
    long cases = 0;
    long ok_h = 0, ok_g = 0, ok_p = 0, lm_valid = 0, ok_axpy = 0, certified = 0;
    std::array<long, 5> kinds{};
    std::array<long, kBuckets> decreases{}, declined{};
    long rule_declined_exists = 0, rule_exists = 0;
    long rule_step_decreases = 0, rule_step_declined = 0; // steps the rule chose
    long zero_curvature = 0; // valid line models without a curvature term
    long unsound = 0;
    long env_mismatch = 0;
    std::array<long, kTerms> dominant{};
    std::array<long, kRelBins> rule_declined_rel{};
    std::vector<int> excess_log2; // log2(dominant term / true decrease), per attributed decline
    long flip_rows = 0, flip_no_eta = 0, flip_signed_big = 0;
    long clamped = 0; // declines where a bound the step did not stop at clamped a coordinate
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

void attribute_decline(const Case &c, const Readings &r, int log2_decrease, Tally &t) {
    if (!(r.have_rd && std::isfinite(r.rd.t_hi))) {
        ++t.dominant[kTerms - 1];
        return;
    }
    const double eta = pow2(-1074);
    const double a = r.alpha;
    // A clamp moves a coordinate off x + alpha d by a distance of the step's own size (the families
    // that drop the blocker from the rule produce it); such a step is not near its line point and
    // no first-order bound around it certifies it. Counted apart from the term attribution.
    for (std::size_t j = 0; j < r.dh.size(); ++j) {
        const bool snapped =
            std::any_of(r.snaps_used.begin(), r.snaps_used.end(),
                        [&](const hc::Snap &sn) { return static_cast<std::size_t>(sn.j) == j; });
        const double sj = c.x[j] + a * c.d[j];
        if (!snapped && c.d[j] != 0.0 && r.xp[j] != sj) {
            ++t.clamped;
            return;
        }
    }
    std::array<double, kTerms - 1> o{};
    o[0] = a * (r.lm.gamma_hi - r.lm.gamma_hat);
    o[1] = 0.5 * a * a * (r.lm.kappa_hi - r.lm.kappa_hat);
    double s = 0.0, s_no_eta = 0.0, signed_gain = 0.0;
    for (std::size_t j = 0; j < r.dh.size(); ++j) {
        const double dev = std::max(r.dh[j] - eta, 0.0);
        const double ep = std::min(r.dh[j], eta);
        const double big =
            std::fabs(r.g_hat[j]) + r.eps_g[j] + a * (std::fabs(r.h_d[j]) + r.eps_h[j]);
        o[2] += std::fabs(r.g_hat[j]) * dev;
        o[3] += r.eps_g[j] * dev;
        o[4] += a * (std::fabs(r.h_d[j]) + r.eps_h[j]) * dev;
        o[6] += big * ep;
        s += r.dh[j];
        s_no_eta += dev;
        // |g_hat + alpha h_d| in place of |g_hat| + alpha |h_d| (the rounding of the combined
        // value ignored: a what-if, not a bound).
        const double big_signed =
            std::fabs(r.g_hat[j] + a * r.h_d[j]) + r.eps_g[j] + a * r.eps_h[j];
        signed_gain += (big - big_signed) * r.dh[j];
    }
    o[5] = 0.5 * r.h_max * s * s;
    // Row-wise second-order bound 1/2 sum_j delta_j sum_k |H_jk| delta_k (a what-if).
    double rows = 0.0;
    for (Index j = 0; j < c.h.n; ++j) {
        double hj = 0.0;
        for (Index p = c.h.outer[static_cast<std::size_t>(j)];
             p < c.h.outer[static_cast<std::size_t>(j) + 1]; ++p) {
            hj += std::fabs(c.h.values[static_cast<std::size_t>(p)]) *
                  r.dh[static_cast<std::size_t>(c.h.inner[static_cast<std::size_t>(p)])];
        }
        rows += r.dh[static_cast<std::size_t>(j)] * hj;
    }
    rows *= 0.5;
    std::size_t arg = 0;
    for (std::size_t k = 1; k < o.size(); ++k) {
        if (o[k] > o[arg]) {
            arg = k;
        }
    }
    ++t.dominant[arg];
    // HVEN_DESCENTCERT_DUMP prints the first attributed declines of each family in full.
    if (std::getenv("HVEN_DESCENTCERT_DUMP") != nullptr && t.rule_step_declined <= 3) {
        std::printf("[CERT-DUMP] kind %d alpha %a t_hi %a log2 decrease %d terms %a %a %a %a %a %a "
                    "%a\n  %s\n",
                    static_cast<int>(r.step.kind), a, r.rd.t_hi, log2_decrease, o[0], o[1], o[2],
                    o[3], o[4], o[5], o[6], describe(c, r).c_str());
    }
    if (o[arg] > 0.0 && std::isfinite(o[arg])) {
        t.excess_log2.push_back(std::ilogb(o[arg]) - log2_decrease);
    }
    const double th = r.rd.t_hi;
    t.flip_rows += (th - o[5] + rows < 0.0) ? 1 : 0;
    t.flip_no_eta += (th - o[6] - o[5] + 0.5 * r.h_max * s_no_eta * s_no_eta < 0.0) ? 1 : 0;
    t.flip_signed_big += (th - signed_gain < 0.0) ? 1 : 0;
}

// On the bit patterns: true for a term with three nonzero factors, whatever its product rounds to.
bool has_curvature_term(const Case &c) {
    const auto nonzero = [](double v) { return (std::bit_cast<std::uint64_t>(v) << 1U) != 0; };
    for (std::size_t j = 0; j < c.d.size(); ++j) {
        for (Index p = c.h.outer[j]; p < c.h.outer[j + 1]; ++p) {
            const auto e = static_cast<std::size_t>(p);
            if (nonzero(c.d[j]) && nonzero(c.h.values[e]) &&
                nonzero(c.d[static_cast<std::size_t>(c.h.inner[e])])) {
                return true;
            }
        }
    }
    return false;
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
    t.ok_axpy += r.ok_axpy ? 1 : 0;
    t.certified += (r.have_rd && r.rd.certified) ? 1 : 0;
    if (r.have_step) {
        ++t.kinds[static_cast<std::size_t>(r.step.kind)];
    }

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
            gamma = orc::dy_add(gamma, orc::dy_mul(grad[j], dy(c.d[j])));
            kappa = orc::dy_add(kappa, orc::dy_mul(dy(c.d[j]), hd[j]));
        }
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
        // Exactly 0 where no term has three nonzero factors, and nowhere else.
        const bool zero = !has_curvature_term(c);
        t.zero_curvature += zero ? 1 : 0;
        if (zero != (r.lm.kappa_lo == 0.0 && r.lm.kappa_hi == 0.0)) {
            fail("(c) the enclosure [0, 0] in the wrong case");
        }
    }
    // (d) the step rule.
    if (r.have_step) {
        const auto &s = r.step;
        const bool mv = moving(s.kind);
        if (std::isnan(s.alpha) || s.alpha < 0.0) {
            fail("(d) negative or NaN step");
        } else if (!mv && s.alpha != 0.0) {
            fail("(d) a non-moving kind carries a step");
        } else if (mv && s.alpha == 0.0 && s.kind != hc::StepKind::kToBlocker) {
            fail("(d) a zero step of a kind other than kToBlocker");
        } else if (s.kind == hc::StepKind::kToBlocker && s.alpha != c.alpha_max) {
            fail("(d) kToBlocker away from alpha_max");
        } else if (mv && s.alpha > 0.0) {
            const Dyadic a = dy(s.alpha);
            // 2 alpha gamma_hi + alpha^2 kappa_hi < 0 and 2 alpha gamma + alpha^2 kappa < 0.
            const Dyadic hi = orc::dy_add(orc::dy_mul(dy(2.0), orc::dy_mul(a, dy(r.lm.gamma_hi))),
                                          orc::dy_mul(orc::dy_mul(a, a), dy(r.lm.kappa_hi)));
            const Dyadic ex = orc::dy_add(orc::dy_mul(dy(2.0), orc::dy_mul(a, gamma)),
                                          orc::dy_mul(orc::dy_mul(a, a), kappa));
            if (orc::dy_sign(hi) >= 0) {
                fail("(d) a returned step whose bound model does not decrease");
            }
            if (orc::dy_sign(ex) >= 0) {
                fail("(d) a returned step along which q does not decrease (ideal point)");
            }
        }
        if (s.kind == hc::StepKind::kLineMinimizer && orc::dy_sign(kappa) <= 0) {
            fail("(d) kLineMinimizer with kappa <= 0");
        }
        if (s.kind == hc::StepKind::kUnbounded) {
            const bool ray =
                (orc::dy_sign(gamma) < 0 && orc::dy_sign(kappa) <= 0) || orc::dy_sign(kappa) < 0;
            if (c.alpha_max != kInf || !ray) {
                fail("(d) kUnbounded on a ray that is not unbounded below");
            }
        }
        // Conservativeness of the rule: an exactly decreasing step in (0, alpha_max] exists iff
        // gamma < 0, or kappa < 0 and (alpha_max = +inf or 2 gamma + alpha_max kappa < 0).
        if (c.alpha_max > 0.0 && finite) {
            bool exists = orc::dy_sign(gamma) < 0;
            if (!exists && orc::dy_sign(kappa) < 0) {
                exists = c.alpha_max == kInf ||
                         orc::dy_sign(orc::dy_add(orc::dy_mul(dy(2.0), gamma),
                                                  orc::dy_mul(dy(c.alpha_max), kappa))) < 0;
            }
            if (exists) {
                ++t.rule_exists;
                if (s.kind == hc::StepKind::kNoCertifiedStep) {
                    ++t.rule_declined_exists;
                }
            }
        }
    }
    // (a) the rounded step.
    if (r.ok_axpy) {
        if (!(finite && std::isfinite(r.alpha) && r.alpha >= 0.0)) {
            fail("(a) step accepted a non-finite input or a negative step");
        } else {
            std::vector<int> snapped(n, 0);
            std::vector<double> snap_val(n, 0.0);
            for (const auto &s : r.snaps_used) {
                snapped[static_cast<std::size_t>(s.j)] = 1;
                snap_val[static_cast<std::size_t>(s.j)] = s.bound;
            }
            const Dyadic a = dy(r.alpha);
            for (std::size_t j = 0; j < n; ++j) {
                const Dyadic y = orc::dy_add(dy(c.x[j]), orc::dy_mul(a, dy(c.d[j])));
                if (!(r.dh[j] >= 0.0) || !within(dy(r.xp[j]), y, r.dh[j])) {
                    fail("(a) |x+ - (x + alpha d)| > delta_hi at " + std::to_string(j));
                    break;
                }
                if (snapped[j] != 0) {
                    if (!(r.xp[j] == snap_val[j])) {
                        fail("(a) snapped coordinate off its bound");
                        break;
                    }
                } else if (c.d[j] == 0.0) {
                    if (std::bit_cast<std::uint64_t>(r.xp[j]) !=
                            std::bit_cast<std::uint64_t>(c.x[j]) ||
                        r.dh[j] != 0.0) {
                        fail("(a) copied coordinate changed");
                        break;
                    }
                } else if (!(c.lower[j] <= r.xp[j] && r.xp[j] <= c.upper[j])) {
                    fail("(a) moved coordinate outside its box");
                    break;
                }
            }
        }
    }
    // (e), (f) the descent test.
    if (r.have_rd && r.rd.certified) {
        if (!r.ok_h || !finite) {
            fail("(e) certified with an unusable H or a non-finite input");
        } else {
            if (std::equal(r.xp.begin(), r.xp.end(), c.x.begin(), [](double p, double q) {
                    return std::bit_cast<std::uint64_t>(p) == std::bit_cast<std::uint64_t>(q);
                })) {
                fail("(f) certified a step that did not move x");
            }
            if (orc::dy_cmp(two_q(c.h, c.g, r.xp), two_q(c.h, c.g, c.x)) >= 0) {
                fail("(e) UNSOUND: certified, but q(x+) >= q(x) exactly");
            }
        }
    }
    if (r.ok_axpy && r.ok_h && finite) {
        const Dyadic q0 = two_q(c.h, c.g, c.x);
        const Dyadic q1 = two_q(c.h, c.g, r.xp);
        const Dyadic diff2 = orc::dy_sub(q1, q0); // 2 (q(x+) - q(x))
        if (r.have_rd && std::isfinite(r.rd.t_hi) &&
            orc::dy_cmp(orc::dy_mul(dy(2.0), dy(r.rd.t_hi)), diff2) < 0) {
            fail("(e) t_hi < q(x+) - q(x)");
        }
        if (orc::dy_sign(diff2) < 0) {
            const Dyadic scale = q_scale(c.h, c.g, c.x);
            int b = 4;
            int rb = kRelBins - 1;
            if (orc::dy_sign(scale) != 0) {
                // The decrease q(x) - q(x+) = -diff2 / 2 against the scale.
                const std::int64_t rel =
                    orc::dy_log2_floor(orc::dy_neg(diff2)) - 1 - orc::dy_log2_floor(scale);
                b = rel < -50 ? 0 : rel < -40 ? 1 : rel < -20 ? 2 : 3;
                rb = rel < -60   ? 0
                     : rel < -50 ? 1
                     : rel < -40 ? 2
                     : rel < -30 ? 3
                     : rel < -20 ? 4
                                 : 5;
            }
            ++t.decreases[static_cast<std::size_t>(b)];
            const bool from_rule = c.use_rule && r.have_step && moving(r.step.kind);
            t.rule_step_decreases += from_rule ? 1 : 0;
            if (!(r.have_rd && r.rd.certified)) {
                ++t.declined[static_cast<std::size_t>(b)];
                t.rule_step_declined += from_rule ? 1 : 0;
                if (from_rule) {
                    ++t.rule_declined_rel[static_cast<std::size_t>(rb)];
                    attribute_decline(
                        c, r, static_cast<int>(orc::dy_log2_floor(orc::dy_neg(diff2)) - 1), t);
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
    std::string buckets;
    long dec = 0, decl = 0;
    for (int b = 0; b < kBuckets; ++b) {
        char buf[64];
        std::snprintf(buf, sizeof buf, " %s %ld/%ld", kBucketNames[static_cast<std::size_t>(b)],
                      t.declined[static_cast<std::size_t>(b)],
                      t.decreases[static_cast<std::size_t>(b)]);
        buckets += buf;
        dec += t.decreases[static_cast<std::size_t>(b)];
        decl += t.declined[static_cast<std::size_t>(b)];
    }
    std::printf(
        "[CERT-YIELD] %-22s cases %6ld | H ok %ld grad ok %ld prod ok %ld line ok %ld step "
        "ok %ld | kinds blk %ld min %ld safe %ld none %ld unb %ld | certified %ld | true "
        "decreases %ld, declined %ld (by decrease/scale:%s; rule-chosen steps %ld, declined "
        "%ld) | rule: decreasing step exists %ld, rule gave none %ld | zero "
        "curvature %ld | UNSOUND %ld env-mismatch %ld\n",
        family, t.cases, t.ok_h, t.ok_g, t.ok_p, t.lm_valid, t.ok_axpy, t.kinds[0], t.kinds[1],
        t.kinds[2], t.kinds[3], t.kinds[4], t.certified, dec, decl, buckets.c_str(),
        t.rule_step_decreases, t.rule_step_declined, t.rule_exists, t.rule_declined_exists,
        t.zero_curvature, t.unsound, t.env_mismatch);
    if (t.rule_step_declined > 0) {
        std::string dom, rel;
        for (int k = 0; k < kTerms; ++k) {
            dom += std::string(" ") + kTermNames[static_cast<std::size_t>(k)] + " " +
                   std::to_string(t.dominant[static_cast<std::size_t>(k)]);
        }
        for (int k = 0; k < kRelBins; ++k) {
            rel += std::string(" ") + kRelNames[static_cast<std::size_t>(k)] + " " +
                   std::to_string(t.rule_declined_rel[static_cast<std::size_t>(k)]);
        }
        std::vector<int> ex = t.excess_log2;
        std::sort(ex.begin(), ex.end());
        const int lo = ex.empty() ? 0 : ex.front();
        const int med = ex.empty() ? 0 : ex[ex.size() / 2];
        const int hi = ex.empty() ? 0 : ex.back();
        std::printf(
            "[CERT-DECLINE] %-22s rule-chosen declines %ld | dominant term:%s | "
            "clamped %ld | decrease/scale:%s | log2(dominant/decrease) min %d median %d max %d | "
            "what-if certified: row-wise 2nd order %ld, no eta in delta %ld, signed BIG "
            "%ld\n",
            family, t.rule_step_declined, dom.c_str(), t.clamped, rel.c_str(), lo, med, hi,
            t.flip_rows, t.flip_no_eta, t.flip_signed_big);
    }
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

hc::LineModel model(double gh, double ghi, double kh, double klo, double khi) {
    return {gh, ghi, kh, klo, khi, true};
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
// 1 - 3 fl(1/3) = 2^-54 > 0. The deviation bound must cover it (delta_hi >= u). With g = -1,
// H = [2]: q(x) = -x + x^2 is 0 at both 1 and the stored 0, so the step must not be certified.
TEST(DescentCertFixture, OneThirdStepIsNotCertified) {
    const double third = 1.0 / 3.0;
    Case c = one_var(2.0, -1.0, 1.0, -3.0, third);
    const Readings r = run_module(c);
    ASSERT_TRUE(r.ok_axpy);
    EXPECT_EQ(r.xp[0], 0.0);
    EXPECT_GE(r.dh[0], 0x1p-54);
    ASSERT_TRUE(r.have_rd);
    EXPECT_FALSE(r.rd.certified);
    Tally t;
    check_case(c, t);
    report("fixture one-third", t);
}

// gamma = -1e-12, kappa = 1e-8, a blocker at 1: the line minimizer 1e-4 is taken (certified
// positive curvature), and the stored step is certified.
TEST(DescentCertFixture, SmallSlopeTakesTheLineMinimizer) {
    Case c = one_var(1e-8, -1e-12, 0.0, 1.0, 0.0);
    c.use_rule = true;
    c.alpha_max = 1.0;
    const Readings r = run_module(c);
    ASSERT_TRUE(r.have_step);
    EXPECT_EQ(r.step.kind, hc::StepKind::kLineMinimizer);
    EXPECT_EQ(r.step.alpha, 1e-12 / 1e-8);
    ASSERT_TRUE(r.have_rd);
    EXPECT_TRUE(r.rd.certified);
    Tally t;
    check_case(c, t);
    report("fixture line minimizer", t);
}

// The step rule's table, branch by branch, on explicit line models.
TEST(DescentCertFixture, StepRuleBranches) {
    using K = hc::StepKind;
    // (a) negative slope, non-positive curvature.
    EXPECT_EQ(hc::choose_step(model(-1, -1, -1, -2, -0.5), kInf).kind, K::kUnbounded);
    auto s = hc::choose_step(model(-1, -1, 0, -1, 0), 3.0);
    EXPECT_EQ(s.kind, K::kToBlocker);
    EXPECT_EQ(s.alpha, 3.0);
    s = hc::choose_step(model(-1, -1, 0, -1, 0), 0.0);
    EXPECT_EQ(s.kind, K::kToBlocker);
    EXPECT_EQ(s.alpha, 0.0);
    // (b) certified positive curvature: alpha_c = 1/2 < alpha_D = 1.
    s = hc::choose_step(model(-1, -1, 2, 2, 2), kInf);
    EXPECT_EQ(s.kind, K::kLineMinimizer);
    EXPECT_EQ(s.alpha, 0.5);
    s = hc::choose_step(model(-1, -1, 2, 2, 2), 0.25);
    EXPECT_EQ(s.kind, K::kToBlocker);
    EXPECT_EQ(s.alpha, 0.25);
    // (b) curvature sign undecided: the step safe for the worst curvature, alpha_s <= 1/2.
    s = hc::choose_step(model(-1, -1, 0, -1, 2), kInf);
    EXPECT_EQ(s.kind, K::kSafeUndecided);
    EXPECT_GT(s.alpha, 0.0);
    EXPECT_LE(s.alpha, 0.5);
    // (b) alpha_c at or beyond alpha_D (gamma_hat far below gamma_hi): alpha_s instead.
    s = hc::choose_step(model(-8, -1, 2, 2, 2), kInf);
    EXPECT_EQ(s.kind, K::kLineMinimizer);
    EXPECT_LE(s.alpha, 0.5);
    // (b) alpha_c exactly at the end of the certified-decrease interval: gamma_hat = -2,
    // gamma_hi = -1, kappa = 1 give alpha_c = 2 = -2 gamma_hi / kappa_hi, where the bound model is
    // 0, not negative. alpha_D is rounded down, so alpha_c is not taken; alpha_s = 1 (rounded
    // down) is, and the bound model decreases there.
    s = hc::choose_step(model(-2, -1, 1, 1, 1), kInf);
    EXPECT_EQ(s.kind, K::kLineMinimizer);
    EXPECT_GT(s.alpha, 0.0);
    EXPECT_LT(s.alpha, 2.0);
    {
        const orc::Dyadic a = orc::decode(s.alpha);
        const orc::Dyadic hi = orc::dy_add(orc::dy_mul(orc::decode(-2.0), a), orc::dy_mul(a, a));
        EXPECT_LT(orc::dy_sign(hi), 0); // 2 alpha gamma_hi + alpha^2 kappa_hi < 0
    }
    // (b) the end of the certified-decrease interval in the subnormal range: gamma_hi = -2^-60,
    // kappa_hi = 3 * 2^1000 put it at 2^-1059 / 3 = (10922 + 2/3) eta. The down-rounded numerator
    // pred(2^-59) does not lower the quotient by an eta there, so fl(pred(2^-59) / kappa_hi) =
    // 10923 eta is ABOVE the true end, and only the final rounding down (alpha_D = 10922 eta) keeps
    // alpha_c = 10923 eta out; at alpha_c the bound model is positive. (For an end of 2^-1022 or
    // more the down-rounded numerator alone already lowers the quotient below it.)
    {
        const double ghi = -0x1p-60;
        const double khi = 0x1.8p1001;   // 3 * 2^1000
        const double gh = -0x1.0002p-59; // -(10923 eta) * khi, exact
        s = hc::choose_step(model(gh, ghi, khi, khi, khi), kInf);
        EXPECT_EQ(s.kind, K::kLineMinimizer);
        EXPECT_EQ(s.alpha, 5460.0 * pow2(-1074)); // alpha_s = pred(fl(2^-1060 / 3))
        const orc::Dyadic a = orc::decode(s.alpha);
        const orc::Dyadic hi = orc::dy_add(orc::dy_mul(orc::decode(2.0 * ghi), a),
                                           orc::dy_mul(orc::dy_mul(a, a), orc::decode(khi)));
        EXPECT_LT(orc::dy_sign(hi), 0); // 2 alpha gamma_hi + alpha^2 kappa_hi < 0
    }
    // (b) alpha_s underflows: the down-rounded quotient would be -eta; it is clamped to 0 and the
    // rule returns no step rather than a negative one.
    s = hc::choose_step(model(-0x1p-1074, -0x1p-1074, 0, -1, 0x1p60), kInf);
    EXPECT_EQ(s.kind, K::kNoCertifiedStep);
    EXPECT_EQ(s.alpha, 0.0);
    // (b) 2 (-gamma_hi) overflows: no step. (Rounding the numerator to nearest would give +inf,
    // the down-rounded quotient DBL_MAX, and admit alpha_c = 1 > the true interval end 2.)
    s = hc::choose_step(model(-1e308, -1e308, 1e308, 1e308, 1e308), kInf);
    EXPECT_EQ(s.kind, K::kNoCertifiedStep);
    // (c) non-negative slope, certified negative curvature.
    EXPECT_EQ(hc::choose_step(model(1, 1, -1, -1, -1), kInf).kind, K::kUnbounded);
    s = hc::choose_step(model(1, 1, -1, -1, -1), 3.0); // threshold 2
    EXPECT_EQ(s.kind, K::kToBlocker);
    EXPECT_EQ(s.alpha, 3.0);
    EXPECT_EQ(hc::choose_step(model(1, 1, -1, -1, -1), 2.0).kind, K::kNoCertifiedStep);
    // (d) non-negative slope, non-negative curvature.
    EXPECT_EQ(hc::choose_step(model(1, 1, 1, 1, 1), kInf).kind, K::kNoCertifiedStep);
    EXPECT_EQ(hc::choose_step(model(0, 0, 0, 0, 0), 1.0).kind, K::kNoCertifiedStep);
    // Refusals.
    EXPECT_EQ(hc::choose_step(model(-1, -1, 2, 2, 2), kNaN).kind, K::kNoCertifiedStep);
    EXPECT_EQ(hc::choose_step(model(-1, -1, 2, 2, 2), -1.0).kind, K::kNoCertifiedStep);
    hc::LineModel bad = model(-1, -1, 2, 2, 2);
    bad.valid = false;
    EXPECT_EQ(hc::choose_step(bad, 1.0).kind, K::kNoCertifiedStep);
    // Not oriented (gamma_hat > 0) with certified positive curvature in branch (b) cannot arise
    // from bound_line_model (gamma_hat <= gamma_hi < 0); given directly, it is refused.
    EXPECT_EQ(hc::choose_step(model(1, -1, 2, 2, 2), kInf).kind, K::kNoCertifiedStep);
}

// Curvature that is exactly 0: no stored entry H_jk has d_j, H_jk and d_k all nonzero. Without the
// rule the enclosure is a few eta to either side of 0, the end of the certified-decrease interval
// overflows, and a linear objective gets no step at all.
TEST(DescentCertFixture, CurvatureWithoutATermIsZero) {
    using K = hc::StepKind;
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
            ASSERT_TRUE(r.have_step) << k;
            EXPECT_EQ(r.lm.kappa_hat, 0.0) << k;
            EXPECT_EQ(r.lm.kappa_lo, 0.0) << k;
            EXPECT_EQ(r.lm.kappa_hi, 0.0) << k;
            EXPECT_EQ(r.step.kind, alpha_max < kInf ? K::kToBlocker : K::kUnbounded) << k;
            EXPECT_EQ(r.step.alpha, alpha_max < kInf ? alpha_max : 0.0) << k;
            Tally t;
            check_case(c, t); // the step against exact arithmetic, and under other modes
            report("fixture zero curvature", t);
        }
    }
}

// Its neighbour: the exact curvature is 2^-1200, 2^-2148 or 2^-1800, positive, and the products
// underflow to 0, in the last case H d already. That is not an exact 0: the sign of the curvature
// is not known to the enclosure, the answer is a refusal, and never "unbounded", which would be
// false. So also for a caller under "denormals are zero", for whom a subnormal d_2 compares equal
// to 0.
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
                ASSERT_TRUE(r.have_step);
                EXPECT_LE(r.lm.kappa_lo, 0.0);
                EXPECT_GT(r.lm.kappa_hi, 0.0);
                EXPECT_EQ(r.step.kind, hc::StepKind::kNoCertifiedStep);
            }
            Tally t;
            check_case(c, t);
            report("fixture underflowing curvature", t);
        }
    }
}

// ================================================================================================
// The enclosure by exact sums, and the tolerance of a slope.
// ================================================================================================

namespace {
struct Line {
    Csr h;
    std::vector<double> c, x, d;
    [[nodiscard]] hc::LineModel exact() const { return hc::exact_line_model(h.view(), c, x, d); }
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
    EXPECT_EQ(hc::choose_step(m, kInf).kind, hc::StepKind::kNoCertifiedStep);
    m = Line{h, {-1, 0}, {0, 0}, {1.0, 0.0}}.exact();
    EXPECT_EQ(m.kappa_hi, 0.0);
    EXPECT_EQ(hc::choose_step(m, kInf).kind, hc::StepKind::kUnbounded);
}

TEST(DescentCertExactLine, BothTrianglesCount) {
    const Csr h = matrix(2, {0, 1, 2}, {1, 0}, {1.0, 1.0}); // (0, 1; 1, 0)
    EXPECT_EQ((Line{h, {0, 0}, {1, 0}, {0, -1}}.exact().gamma_hat), -1.0);
    EXPECT_EQ((Line{h, {0, 0}, {0, 1}, {-1, 0}}.exact().gamma_hat), -1.0);
    const hc::LineModel m = Line{h, {0, 0}, {0, 0}, {1, 1}}.exact();
    EXPECT_EQ(m.kappa_hat, 2.0);
    EXPECT_EQ(m.kappa_lo, 2.0);
}

// The slope is -2^-52, less than the error bound of its rounded evaluation. The step rule refuses
// with that one and takes the step with this.
TEST(DescentCertExactLine, DecidesAStepTheRoundedEnclosureCannot) {
    const Line line{linear(2), {-1, 1}, {0, 0}, {1.0, 1.0 - 0x1p-52}};
    const std::vector<double> none(2, 0.0);
    const hc::LineModel rounded =
        hc::bound_line_model(line.h.view(), line.c, none, line.d, none, none);
    ASSERT_TRUE(rounded.valid);
    EXPECT_EQ(hc::choose_step(rounded, 1.0).kind, hc::StepKind::kNoCertifiedStep);
    const hc::LineModel exact = line.exact();
    EXPECT_EQ(exact.gamma_hi, -0x1p-52);
    const hc::StepChoice step = hc::choose_step(exact, 1.0);
    EXPECT_EQ(step.kind, hc::StepKind::kToBlocker);
    EXPECT_EQ(step.alpha, 1.0);
}

TEST(DescentCertExactLine, RefusesWhatIsNoNumber) {
    const auto refused = [](const Line &line) {
        const hc::LineModel m = line.exact();
        EXPECT_FALSE(m.valid);
        EXPECT_EQ(hc::choose_step(m, 1.0).kind, hc::StepKind::kNoCertifiedStep);
    };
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
    EXPECT_THROW((void)hc::exact_line_model(linear(2).view(), std::vector<double>(1),
                                            std::vector<double>(2), std::vector<double>(2)),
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
    hc::ObjectiveChange r =
        hc::exact_change(linear(1).view(), std::vector{-1.0}, one, std::vector{1.0});
    EXPECT_TRUE(r.valid);
    EXPECT_TRUE(r.falls);
    EXPECT_EQ(r.hi, -0x1p-53);
    const std::vector<double> x{0x1.fffffffffffffp-1, 1.0};
    r = hc::exact_change(linear(2).view(), std::vector{-1.0, 0.75}, x,
                         std::vector{1.0, 0x1.0000000000001p0});
    EXPECT_TRUE(r.valid);
    EXPECT_FALSE(r.falls);
    EXPECT_EQ(r.hi, 0x1p-54);
}

TEST(DescentCertExactChange, IsZeroWithoutAStep) {
    const Csr h = matrix(2, {0, 2, 4}, {0, 1, 0, 1}, {0.1, 0.3, 0.3, -0.7});
    const std::vector<double> x{1.0 / 3.0, -1e200};
    for (const Csr &m : {h, linear(2)}) {
        const hc::ObjectiveChange r = hc::exact_change(m.view(), std::vector{0.1, 1e100}, x, x);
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
        const hc::ObjectiveChange r =
            hc::exact_change(linear(2).view(), std::vector{c, 0.0}, x, std::vector{1.0, 0.0});
        EXPECT_FALSE(r.valid);
        EXPECT_FALSE(r.falls);
        EXPECT_TRUE(std::isnan(r.hi));
    }
    const hc::ObjectiveChange r =
        hc::exact_change(linear(2).view(), std::vector{kMax, -kMax}, x, std::vector{kMax, kMax});
    EXPECT_FALSE(r.valid); // kMax is left over
    const hc::ObjectiveChange s = hc::exact_change(linear(2).view(), std::vector{kMax, -kMax},
                                                   std::vector{1.0, 1.0}, std::vector{kMax, kMax});
    EXPECT_TRUE(s.valid);
    EXPECT_FALSE(s.falls);
    EXPECT_EQ(s.hi, 0.0);
}

// The change is half the smallest double: the sign is that of the sum, not of the rounded end.
TEST(DescentCertExactChange, IsRoundedUpWhereItUnderflows) {
    constexpr double kEta = std::numeric_limits<double>::denorm_min();
    const std::vector<double> x{0.0};
    hc::ObjectiveChange r =
        hc::exact_change(linear(1).view(), std::vector{kEta}, x, std::vector{-0.5});
    EXPECT_TRUE(r.valid);
    EXPECT_TRUE(r.falls);
    EXPECT_EQ(r.hi, 0.0);
    r = hc::exact_change(linear(1).view(), std::vector{kEta}, x, std::vector{0.5});
    EXPECT_TRUE(r.valid);
    EXPECT_FALSE(r.falls);
    EXPECT_EQ(r.hi, kEta);
}

TEST(DescentCertExactChange, RefusesWhatIsNoNumber) {
    const Csr h = matrix(1, {0, 1}, {0}, {1.0});
    const std::vector<double> one{1.0};
    for (const double bad : {kInf, -kInf, std::numeric_limits<double>::quiet_NaN()}) {
        const std::vector<double> v{bad};
        EXPECT_FALSE(hc::exact_change(h.view(), v, one, one).valid);
        EXPECT_FALSE(hc::exact_change(h.view(), one, v, one).valid);
        EXPECT_FALSE(hc::exact_change(h.view(), one, one, v).valid);
        EXPECT_FALSE(hc::exact_change(matrix(1, {0, 1}, {0}, v).view(), one, one, one).valid);
        // ... also where it meets only zeros
        const std::vector<double> zero{0.0};
        EXPECT_FALSE(hc::exact_change(matrix(1, {0, 1}, {0}, v).view(), one, zero, zero).valid);
    }
    const std::vector<double> two(2);
    EXPECT_THROW((void)hc::exact_change(h.view(), two, one, one), std::invalid_argument);
    EXPECT_THROW((void)hc::exact_change(h.view(), one, two, one), std::invalid_argument);
    EXPECT_THROW((void)hc::exact_change(h.view(), one, one, two), std::invalid_argument);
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
        const hc::ObjectiveChange r = hc::exact_change(h.view(), c, x, x_plus);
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
        const hc::ObjectiveChange again = hc::exact_change(h.view(), c, x, x_plus);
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
        ASSERT_TRUE(hc::gradient_with_bound(h.view(), c, x, gradient, error));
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

// The slope of a released label is its multiplier times the label's entry in d; the slack of a row
// that was multiplied by 2^k is tested in the units of the caller's row.
TEST(DescentCertSlope, IsTestedPerUnitOfTheLabel) {
    constexpr double t = 1e-8;
    for (const double length : {1.0, 2.0, 0x1p-30}) {
        SCOPED_TRACE(length);
        for (const double d : {length, -length}) {
            EXPECT_TRUE(hc::slope_within(-0.9e-8 * length, t, d, 0));
            EXPECT_FALSE(hc::slope_within(-1.1e-8 * length, t, d, 0));
            EXPECT_FALSE(hc::slope_within(-0x1p-28 * length, t, d, 20)); // 3.9e-3 for the caller
            EXPECT_TRUE(hc::slope_within(-1e-3 * length, t, d, -20));    // 9.5e-10
        }
    }
    EXPECT_FALSE(hc::slope_within(-1e10, t, 1.0, 1000)); // overflows
    EXPECT_FALSE(hc::slope_within(-1e10, kInf, 1.0, 1000));
    EXPECT_FALSE(hc::slope_within(std::numeric_limits<double>::quiet_NaN(), t, 1.0, 0));
    EXPECT_TRUE(hc::slope_within(0.0, t, 1.0, 0));
}

// tau max(1, |c|, |H x|), the norms being largest magnitudes, never above the exact value and at
// most a few units below it.
TEST(DescentCertScale, IsReadAtThePointAndRoundedDown) {
    const std::vector<hc::Index> outer{0, 1, 3, 4};
    const std::vector<hc::Index> inner{0, 1, 2, 1};
    const std::vector<double> values{-1.0, 0.0, 3.0, 3.0};
    const hc::SymCsrView h{3, outer.data(), inner.data(), values.data()};
    const std::vector<hc::Index> empty(4, 0);
    const hc::SymCsrView none{3, empty.data(), nullptr, nullptr};
    const auto near = [](double got, double exact) {
        return got <= exact && got >= exact * (1.0 - 0x1p-48);
    };
    const std::vector<double> small{0.5, -0.25, 0.0};
    const std::vector<double> origin(3, 0.0);
    double t = -1.0;
    ASSERT_TRUE(hc::scaled_tolerance(none, small, {{7.0, 8.0, 9.0}}, 0x1p-20, t));
    EXPECT_TRUE(near(t, 0x1p-20)) << t; // 1 is the smallest scale
    ASSERT_TRUE(hc::scaled_tolerance(none, {{0.5, -16.0, 0.0}}, origin, 0x1p-20, t));
    EXPECT_TRUE(near(t, 0x1p-16)) << t;
    ASSERT_TRUE(hc::scaled_tolerance(h, small, origin, 0x1p-20, t));
    EXPECT_TRUE(near(t, 0x1p-20)) << t;
    ASSERT_TRUE(hc::scaled_tolerance(h, small, {{128.0, 0.0, 0.0}}, 0x1p-20, t));
    EXPECT_TRUE(near(t, 0x1p-13)) << t; // |H x| = 128
    ASSERT_TRUE(hc::scaled_tolerance(h, small, {{0.0, 0.0, 1024.0}}, 0x1p-20, t));
    EXPECT_TRUE(near(t, 3.0 * 0x1p-10)) << t; // the entry above the diagonal
    // Eight additions that all round up: the loop gives 1024 + 2^-39, the exact sum is below
    // 1024 + 2^-40 + 2^-49.
    constexpr hc::Index n = 9;
    std::vector<double> rounding(n, 0x1p-43 * (1.0 + 0x1p-10));
    rounding[0] = 1024.0;
    std::vector<hc::Index> full_outer(n + 1, n * n);
    std::vector<hc::Index> full_inner(n * n);
    for (hc::Index t = 0; t < n * n; ++t) {
        full_outer[static_cast<std::size_t>(t / n)] = (t / n) * n;
        full_inner[static_cast<std::size_t>(t)] = t % n;
    }
    const std::vector<double> ones(n * n, 1.0);
    const hc::SymCsrView dense{n, full_outer.data(), full_inner.data(), ones.data()};
    ASSERT_TRUE(hc::scaled_tolerance(dense, std::vector<double>(n), rounding, 1.0, t));
    EXPECT_LE(t, 1024.0 + 0x1p-40);
    EXPECT_GE(t, 1024.0 * (1.0 - 0x1p-46));

    const double inf = std::numeric_limits<double>::infinity();
    const double nan = std::numeric_limits<double>::quiet_NaN();
    EXPECT_FALSE(hc::scaled_tolerance(none, {{0.0, nan, 0.0}}, origin, 1.0, t));
    EXPECT_FALSE(hc::scaled_tolerance(h, small, {{inf, 0.0, 0.0}}, 1.0, t));
    EXPECT_FALSE(hc::scaled_tolerance(h, small, {{0.0, 0.0, 0x1p1023}}, 1.0, t)); // 3 x overflows
}

// The product with tau is rounded down too, whichever way the nearest double lies.
TEST(DescentCertScale, TheProductWithTheToleranceIsRoundedDown) {
    const std::vector<hc::Index> empty(2, 0);
    const hc::SymCsrView none{1, empty.data(), nullptr, nullptr};
    int above = 0;
    for (int k = 1; k <= 200; ++k) {
        SCOPED_TRACE(k);
        const double tau = 1e-9 * k;
        const double scale = 1.0 + k / 7.0;
        double t = -1.0;
        ASSERT_TRUE(hc::scaled_tolerance(none, {{-scale}}, {{0.0}}, tau, t));
        EXPECT_GE(std::fma(tau, scale, -t), 0.0);
        above += std::fma(tau, scale, -(tau * scale)) < 0.0 ? 1 : 0;
    }
    EXPECT_GT(above, 50); // where the nearest double would be too large
}

TEST(DescentCertScale, DoesNotDependOnTheCallersRounding) {
    const std::vector<hc::Index> outer{0, 2, 4};
    const std::vector<hc::Index> inner{0, 1, 0, 1};
    const std::vector<double> values{0.3, 0.7, 0.7, 1.1};
    const hc::SymCsrView h{2, outer.data(), inner.data(), values.data()};
    const std::vector<double> c{0.1, -0.2};
    const std::vector<double> x{12.3, 4.7};
    double expected = 0.0;
    ASSERT_TRUE(hc::scaled_tolerance(h, c, x, 1.1e-8, expected));
    const int before = std::fegetround();
    for (const int mode : kRoundModes) {
        SCOPED_TRACE(mode);
        double t = 0.0;
        std::fesetround(mode);
        const bool ok = hc::scaled_tolerance(h, c, x, 1.1e-8, t);
        std::fesetround(before);
        EXPECT_TRUE(ok);
        EXPECT_EQ(t, expected);
    }
}

// Zero and near-zero directions.
TEST(DescentCertFixture, ZeroAndNearZeroDirections) {
    {
        Case c = one_var(1.0, -1.0, 0.5, 0.0, 1.0);
        c.use_rule = true;
        const Readings r = run_module(c);
        ASSERT_TRUE(r.ok_axpy);
        EXPECT_EQ(r.xp[0], 0.5);
        EXPECT_EQ(r.dh[0], 0.0);
        EXPECT_EQ(r.step.kind, hc::StepKind::kNoCertifiedStep);
        EXPECT_FALSE(r.rd.certified);
        Tally t;
        check_case(c, t);
        report("fixture d = 0", t);
    }
    {
        Case c = one_var(1.0, -1.0, 0.5, 0x1p-1074, 1.0);
        c.use_rule = true;
        Tally t;
        check_case(c, t);
        report("fixture d = eta", t);
        const Readings r = run_module(c);
        EXPECT_FALSE(r.rd.certified); // x + eta rounds back to x
    }
}

// Overflow that leaves a value the certificate needs non-finite: refused, never certified.
TEST(DescentCertFixture, OverflowIsRefused) {
    {
        Case c = one_var(0x1p1000, 1.0, 0x1p100, 1.0, 1.0); // H x overflows
        const Readings r = run_module(c);
        EXPECT_FALSE(r.ok_g);
        EXPECT_FALSE(r.rd.certified);
    }
    {
        Case c = one_var(1.0, -1.0, 0.0, 0x1p1000, 0x1p100); // alpha d overflows
        const Readings r = run_module(c);
        EXPECT_FALSE(r.ok_axpy);
    }
    {
        Case c = one_var(0x1p600, -0x1p-600, 0.0, 0x1p300, 1.0); // d^T H d overflows
        const Readings r = run_module(c);
        EXPECT_TRUE(r.ok_p == false || !r.lm.valid);
        EXPECT_FALSE(r.rd.certified);
    }
    {
        Case c = one_var(0.0, -0x1p600, 0.0, 0x1p500, 0x1p100); // g^T d overflows
        const Readings r = run_module(c);
        ASSERT_TRUE(r.ok_g && r.ok_p && r.have_lm);
        EXPECT_FALSE(r.lm.valid);
        EXPECT_FALSE(r.rd.certified);
    }
}

// alpha gamma_hi overflows to -inf inside the descent test, and the outward step turns it into
// -DBL_MAX, still an upper bound on the exact product: T_hi is finite and the step is certified.
// (q(x+) - q(x) = -2^1030 exactly.)
TEST(DescentCertFixture, OverflowingLineTermIsCertified) {
    const Case c = one_var(0.0, -0x1p1000, 0.0, 1.0, 0x1p30);
    const Readings r = run_module(c);
    ASSERT_TRUE(r.ok_h && r.ok_g && r.ok_p && r.have_lm && r.lm.valid && r.ok_axpy && r.have_rd);
    EXPECT_TRUE(std::isfinite(r.lm.gamma_hi));
    EXPECT_EQ(c.alpha * r.lm.gamma_hi, -kInf); // the case is reached: the product overflows
    EXPECT_TRUE(std::isfinite(r.rd.t_hi));
    EXPECT_LT(r.rd.t_hi, 0.0);
    EXPECT_TRUE(r.rd.certified);
    Tally t;
    check_case(c, t); // the certified decrease and T_hi against the exact oracle
    report("fixture overflowing line term", t);
}

// A linear objective and a step whose square overflows: alpha^2 kappa is 0 all the same, and the
// decrease is certified. At 2^511 the square is still finite, and the bound has the same terms.
// With any positive kappa_hi the overflow stays a refusal.
TEST(DescentCertFixture, ZeroCurvatureHasNoQuadraticTerm) {
    Tally t;
    for (const double alpha : {0x1p511, 0x1p512, 1e200, 0x1p1000}) {
        SCOPED_TRACE(alpha);
        const Case c = one_var(0.0, -1.0, 0.0, 1.0, alpha);
        const Readings r = run_module(c);
        ASSERT_TRUE(r.have_lm && r.lm.valid && r.ok_axpy && r.have_rd);
        EXPECT_EQ(r.lm.kappa_hi, 0.0);
        EXPECT_TRUE(std::isfinite(r.rd.t_hi));
        EXPECT_TRUE(r.rd.certified);
        check_case(c, t); // T_hi and the decrease against exact arithmetic
        const std::vector<double> none;
        const double eta = pow2(-1074);
        const hc::DescentReading rd = hc::certify_descent(alpha, model(-1.0, -1.0, 0.0, -eta, eta),
                                                          none, none, none, none, none, 0.0);
        EXPECT_EQ(rd.certified, alpha < 0x1p512);
    }
    report("fixture long linear steps", t);
}

// Underflow: a step of a few eta moves a subnormal x, and the bound still covers it.
TEST(DescentCertFixture, SubnormalSteps) {
    Tally t;
    for (int k = 1; k <= 8; ++k) {
        Case c = one_var(0.0, -1.0, static_cast<double>(k) * pow2(-1074), 1.0, pow2(-1074));
        check_case(c, t);
        Case c2 = one_var(1.0, -0x1p-1000, 0.0, pow2(-1074), static_cast<double>(k));
        check_case(c2, t);
    }
    report("fixture subnormal steps", t);
    // g = -1, x = eta, alpha d = eta: x+ = 2 eta, q decreases by eta exactly; certified only if the
    // bound terms fit, which they cannot (delta_hi >= eta at the same scale): a documented decline.
    const Readings r = run_module(one_var(0.0, -1.0, pow2(-1074), 1.0, pow2(-1074)));
    EXPECT_TRUE(r.ok_axpy);
    EXPECT_EQ(r.xp[0], 2.0 * pow2(-1074));
}

// The gradient's error bound must enter BIG_j, the bound on |grad q(y)_j| that multiplies the
// step's deviation bound, even where the line term already carries it: a coordinate placed on a
// bound by a snap can move with d_j = 0, so its gradient error never enters gamma_hi. Here
// H_01 = H_10 = c = 1 + 2^-52, x_0 = c, g_1 = -fl(c^2) = -(1 + 2^-51): the computed gradient
// g_hat_1 is exactly 0 while the true one is c^2 - fl(c^2) = 2^-104. Coordinate 1 is snapped
// from 0 to its upper bound 2^-105 (raising q by 2^-209) and coordinate 2 moves by alpha = 2^-210
// against g_2 = -1 (lowering q by 2^-210): q INCREASES by 2^-210 exactly. Every term of T_hi other
// than eps_g_1 * delta_hi_1 (about 2^-51 * 2^-105) totals about 2^-211 against the line term
// -2^-210 (1 - O(u)), so a T_hi without the gradient error would certify this step.
TEST(DescentCertFixture, GradientErrorTimesSnapDistance) {
    const double cv = 1.0 + 0x1p-52;
    Case c;
    c.h.n = 3;
    c.h.outer = {0, 1, 2, 2};
    c.h.inner = {1, 0};
    c.h.values = {cv, cv};
    const double cc = cv * cv; // fl(c^2) = 1 + 2^-51
    c.g = {0.0, -cc, -1.0};
    c.x = {cv, 0.0, 0.0};
    c.d = {0.0, 0.0, 1.0};
    c.lower = {-kInf, -kInf, -kInf};
    c.upper = {kInf, 0x1p-105, kInf};
    c.alpha = 0x1p-210;
    c.use_rule = false;
    c.force_snaps = true;
    c.snaps = {hc::Snap{1, 0x1p-105}};
    const Readings r = run_module(c);
    ASSERT_TRUE(r.ok_h && r.ok_g && r.ok_p && r.have_lm && r.lm.valid && r.ok_axpy && r.have_rd);
    EXPECT_EQ(r.g_hat[1], 0.0);
    EXPECT_EQ(r.xp[1], 0x1p-105);
    EXPECT_EQ(r.xp[2], 0x1p-210);
    // 2 (q(x+) - q(x)) = 2^-209 > 0 exactly.
    const Dyadic diff2 = orc::dy_sub(two_q(c.h, c.g, r.xp), two_q(c.h, c.g, c.x));
    EXPECT_EQ(orc::dy_cmp(diff2, dy(0x1p-209)), 0);
    EXPECT_FALSE(r.rd.certified);
    EXPECT_GT(r.rd.t_hi, 0.0);
    Tally t;
    check_case(c, t);
    report("fixture eps_g x snap", t);
}

// The descent test at T_hi = 0. Every outward operation steps one double up from its rounded
// result, so T_hi is strictly above the real bound it encloses and its only zero value is
// -0 = succ(-eta); a T_hi of -0 therefore still implies a strict decrease, but the test is T_hi < 0
// as in the machine-checked statement (whose rounding model gives only up(z) >= z) and -0 is
// declined. Pinned on direct inputs (n = 0, so not a line model of any step): alpha = 1,
// gamma_hi = -6 eta, kappa_hi = 0, h_max = 0 give alpha *up gamma_hi = -5 eta, P = (1 *up 1) *up 0
// = eta, 0.5 *up P = succ(fl(eta / 2)) = succ(0) = eta, the line term succ(-4 eta) = -3 eta, the
// empty first-order sum 0 (line +up 0 = -2 eta), the second-order term ((0.5 *up 0) *up 0) *up 0 =
// eta, and T_hi = succ(-eta) = -0. (A plain 0.5 * P = fl(eta / 2) = 0 would give T_hi = -eta.)
TEST(DescentCertFixture, DescentTestAtZero) {
    const double eta = pow2(-1074);
    const std::vector<double> none;
    const hc::DescentReading rd = hc::certify_descent(1.0, model(-6.0 * eta, -6.0 * eta, 0, 0, 0),
                                                      none, none, none, none, none, 0.0);
    EXPECT_EQ(rd.t_hi, 0.0);
    EXPECT_TRUE(std::signbit(rd.t_hi));
    EXPECT_FALSE(rd.certified);
}

// Non-finite inputs are reported (false / invalid / not certified), never thrown and never
// certified; malformed sizes and views throw std::invalid_argument.
TEST(DescentCertFixture, NonFiniteInputsAreReported) {
    const std::array<double, 3> bad = {kNaN, kInf, -kInf};
    for (double b : bad) {
        for (int where = 0; where < 4; ++where) {
            Case c = one_var(1.0, -1.0, 0.0, 1.0, 0.5);
            (where == 0 ? c.h.values[0] : where == 1 ? c.g[0] : where == 2 ? c.x[0] : c.d[0]) = b;
            const Readings r = run_module(c);
            EXPECT_FALSE(r.rd.certified) << where;
            if (where == 0) {
                EXPECT_FALSE(r.ok_h);
                EXPECT_FALSE(r.ok_g);
                EXPECT_FALSE(r.ok_p);
            } else if (where == 1) {
                EXPECT_FALSE(r.ok_g);
            } else if (where == 2) {
                EXPECT_FALSE(r.ok_g);
                EXPECT_FALSE(r.ok_axpy);
            } else {
                EXPECT_FALSE(r.ok_p);
                EXPECT_FALSE(r.ok_axpy);
            }
        }
    }
    // The step: NaN, negative, infinite alpha.
    std::vector<double> x = {1.0}, d = {1.0}, lo = {-kInf}, up = {kInf}, xp(1), dh(1);
    for (double a : {kNaN, -1.0, kInf, -0x1p-1074}) {
        EXPECT_FALSE(hc::certified_axpy(x, a, d, lo, up, {}, xp, dh)) << a;
    }
    // Unordered or NaN boxes, a snap value that is not a bound.
    for (const auto &box : std::vector<std::array<double, 2>>{
             {2.0, 1.0}, {kNaN, 1.0}, {0.0, kNaN}, {kInf, kInf}, {-kInf, -kInf}}) {
        std::vector<double> l = {box[0]}, u = {box[1]};
        EXPECT_FALSE(hc::certified_axpy(x, 1.0, d, l, u, {}, xp, dh));
    }
    std::vector<double> l = {0.0}, u = {4.0};
    const std::array<hc::Snap, 1> off = {hc::Snap{0, 3.0}};
    EXPECT_FALSE(hc::certified_axpy(x, 1.0, d, l, u, off, xp, dh));
    const std::array<hc::Snap, 1> on = {hc::Snap{0, 4.0}};
    EXPECT_TRUE(hc::certified_axpy(x, 1.0, d, l, u, on, xp, dh));
    EXPECT_EQ(xp[0], 4.0);
    // Line model and descent test with non-finite or negative bounds.
    std::vector<double> one = {1.0}, neg = {-1.0}, nan1 = {kNaN};
    const std::vector<Index> outer1 = {0, 1}, inner1 = {0};
    const hc::SymCsrView h1{1, outer1.data(), inner1.data(), one.data()};
    EXPECT_TRUE(hc::bound_line_model(h1, one, one, one, one, one).valid);
    EXPECT_FALSE(hc::bound_line_model(h1, one, neg, one, one, one).valid);
    EXPECT_FALSE(hc::bound_line_model(h1, nan1, one, one, one, one).valid);
    EXPECT_THROW((void)hc::bound_line_model(h1, one, one, std::vector<double>{1.0, 2.0}, one, one),
                 std::invalid_argument);
    const hc::LineModel m = model(-1, -1, 1, 1, 1);
    EXPECT_FALSE(hc::certify_descent(0.5, m, one, one, one, one, neg, 1.0).certified);
    EXPECT_FALSE(hc::certify_descent(0.5, m, one, one, one, one, one, kNaN).certified);
    EXPECT_FALSE(hc::certify_descent(0.0, m, one, one, one, one, one, 1.0).certified);
    EXPECT_FALSE(hc::certify_descent(-1.0, m, one, one, one, one, one, 1.0).certified);
    // A negative step against a positive slope bound would make alpha gamma_hi negative: refused.
    std::vector<double> zero = {0.0};
    EXPECT_FALSE(
        hc::certify_descent(-0.5, model(1, 1, 0, 0, 0), one, zero, one, zero, zero, 0.0).certified);
    EXPECT_TRUE(hc::certify_descent(0.5, model(-1, -1, 0, 0, 0), one, zero, one, zero, zero, 0.0)
                    .certified);
    // Programming errors throw.
    EXPECT_THROW(
        (void)hc::certified_axpy(x, 1.0, std::vector<double>{1.0, 2.0}, lo, up, {}, xp, dh),
        std::invalid_argument);
    const std::array<hc::Snap, 1> out_of_range = {hc::Snap{3, 0.0}};
    EXPECT_THROW((void)hc::certified_axpy(x, 1.0, d, lo, up, out_of_range, xp, dh),
                 std::invalid_argument);
    const std::array<hc::Snap, 2> twice = {hc::Snap{0, 4.0}, hc::Snap{0, 0.0}};
    EXPECT_THROW((void)hc::certified_axpy(x, 1.0, d, l, u, twice, xp, dh), std::invalid_argument);
    const std::vector<Index> outer = {0, 1}, inner_bad = {5};
    const std::vector<double> vals = {1.0};
    double hm = 0.0;
    EXPECT_THROW(
        (void)hc::hessian_entry_bound({1, outer.data(), inner_bad.data(), vals.data()}, hm),
        std::invalid_argument);
    const std::vector<Index> outer_bad = {1, 1};
    EXPECT_THROW(
        (void)hc::hessian_entry_bound({1, outer_bad.data(), inner_bad.data(), vals.data()}, hm),
        std::invalid_argument);
}

// H must be the matrix of a quadratic model: symmetric, finite, no duplicate entries.
TEST(DescentCertFixture, HessianEntryBound) {
    double hm = 0.0;
    const std::vector<Index> outer = {0, 2, 4};
    const std::vector<Index> inner = {0, 1, 0, 1};
    std::vector<double> v = {1.0, -3.0, -3.0, 2.0};
    EXPECT_TRUE(hc::hessian_entry_bound({2, outer.data(), inner.data(), v.data()}, hm));
    EXPECT_EQ(hm, 3.0);
    v[1] = -3.5;
    EXPECT_FALSE(hc::hessian_entry_bound({2, outer.data(), inner.data(), v.data()}, hm));
    const std::vector<Index> outer2 = {0, 2, 2};
    const std::vector<Index> dup = {0, 0};
    const std::vector<double> v2 = {1.0, 1.0};
    EXPECT_FALSE(hc::hessian_entry_bound({2, outer2.data(), dup.data(), v2.data()}, hm));
    const std::vector<Index> outer3 = {0, 1, 1};
    const std::vector<Index> off = {1};
    const std::vector<double> v3 = {1.0};
    EXPECT_FALSE(hc::hessian_entry_bound({2, outer3.data(), off.data(), v3.data()}, hm));
    EXPECT_TRUE(hc::hessian_entry_bound({0, nullptr, nullptr, nullptr}, hm));
    EXPECT_EQ(hm, 0.0);
}

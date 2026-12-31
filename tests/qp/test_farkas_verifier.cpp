// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// The exact Farkas verifier (detail/qp/kernel/farkas_verifier.h) against an EXACT rational oracle
// (big-integer arithmetic on the decoded bit patterns, qp/support/cert_exact_oracle.h; no
// floating-point operation in any decision, no tolerance in any comparison). The oracle shares no
// code with the module: it decodes doubles with its own decoder, classifies them from their bits,
// forms w_j = sum_i a_ij y_i first and multiplies by the selected side afterwards (the module sums
// the triple products a_ij y_i c_j), and implements the validity rules independently.
//
// Both directions, per family:
//   SOUND     a kCertified verdict is a true proof: the oracle finds the input valid and
//             min over the box of y'(Ax - b) > T >= 0 exactly (zero failures asserted);
//   EXACT     the verdict equals the oracle's on every input, kInvalidInput included (so on valid
//             input no candidate whose exact gap is positive is declined), and the reported gap is
//             the exact gap correctly rounded;
//   DECLINED  the rate at which TRUE proofs of infeasibility (exact min over the box of
//             y'(Ax - b) > 0 with every needed side finite, or an empty box) are declined, split by
//             cause: the margin T, or invalid input (crossed sides). Reported, not asserted;
//   ENGINE    the walk's previous exact reading, reproduced below verbatim (`legacy_exceeds`, the
//             function the engine called before the verifier existed), agrees with the verifier on
//             every input in the engine's domain (valid input); disagreements on crossed sides,
//             which the verifier refuses, are counted;
//   ENV       on a subset, the verdict and the gap are identical under every rounding mode, with
//             and without flush-to-zero / denormals-are-zero.
//
// Cases per family: HVEN_FARKAS_N (default kDefaultCases); HVEN_FARKAS_SEED offsets every seed
// (for a soak). A failing case prints its family, seed and index and the input as hexadecimal
// floats. The generators use integer arithmetic, exact scalings by powers of two (a product with a
// power of two built from its bit pattern, never std::ldexp, whose result in the subnormal range
// the C libraries do not agree on) and nextafter only, so a seed reproduces the same inputs in
// every build.

#include <algorithm>
#include <array>
#include <bit>
#include <cfenv>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <functional>
#include <limits>
#include <optional>
#include <random>
#include <span>
#include <stdexcept>
#include <string>
#include <vector>

#include <gtest/gtest.h>

#include <hven/detail/qp/kernel/farkas_verifier.h>
#include <hven/detail/qp/kernel/fp_outward.h>
#include <hven/detail/qp/qp_problem.h>
#include <hven/detail/qp/walk/exact_sum.h>
#include <hven/detail/qp/walk/walk_engine.h>

#include "qp/support/cert_exact_oracle.h"

#if defined(__x86_64__) || defined(_M_X64)
#include <xmmintrin.h>
#define FARKAS_TEST_X86 1
#elif defined(__aarch64__) && (defined(__GNUC__) || defined(__clang__))
#define FARKAS_TEST_AARCH64 1
#endif

namespace hc = hven::detail::cert;
namespace orc = cert_oracle;
using hven::Index;
using hven::SpMatRM;
using hven::Vec;

namespace {

constexpr double kInf = std::numeric_limits<double>::infinity();
constexpr double kNaN = std::numeric_limits<double>::quiet_NaN();
constexpr int kDefaultCases = 4000;

int cases_per_family() {
    if (const char *s = std::getenv("HVEN_FARKAS_N")) {
        return std::max(1, std::atoi(s));
    }
    return kDefaultCases;
}
std::uint64_t seed_offset() {
    if (const char *s = std::getenv("HVEN_FARKAS_SEED")) {
        return std::strtoull(s, nullptr, 10);
    }
    return 0;
}

// ---- the floating-point environment imposed before a call ---------------------------------

struct EnvState {
    int round;
    std::uint64_t ctrl;
};
EnvState save_env() {
#if defined(FARKAS_TEST_X86)
    return {std::fegetround(), _mm_getcsr()};
#elif defined(FARKAS_TEST_AARCH64)
    std::uint64_t v = 0;
    __asm__ __volatile__("mrs %0, fpcr" : "=r"(v));
    return {std::fegetround(), v};
#else
    return {std::fegetround(), 0};
#endif
}
void restore_env(const EnvState &e) {
#if defined(FARKAS_TEST_X86)
    _mm_setcsr(static_cast<unsigned>(e.ctrl));
#elif defined(FARKAS_TEST_AARCH64)
    __asm__ __volatile__("msr fpcr, %0" : : "r"(e.ctrl));
#endif
    std::fesetround(e.round);
}
constexpr std::array<int, 4> kRoundModes = {FE_TONEAREST, FE_UPWARD, FE_DOWNWARD, FE_TOWARDZERO};
void impose_env(int rm, bool ftz) {
    std::fesetround(kRoundModes[static_cast<std::size_t>(rm)]);
    if (ftz) {
#if defined(FARKAS_TEST_X86)
        _mm_setcsr(_mm_getcsr() | 0x8040u);
#elif defined(FARKAS_TEST_AARCH64)
        std::uint64_t v = 0;
        __asm__ __volatile__("mrs %0, fpcr" : "=r"(v));
        v |= std::uint64_t{1} << 24;
        __asm__ __volatile__("msr fpcr, %0" : : "r"(v));
#endif
    }
}

// ---- the problem (dense storage; zero = not stored unless listed as an explicit zero) -------

struct Problem {
    Index n = 0;
    Index me = 0;
    Index mi = 0;
    std::vector<double> ae, ai; // row-major me x n, mi x n
    std::vector<double> be, bi, lower, upper, ye, yi;
    double big = 1e20; // infinite_bound
    double margin = 0.0;
    bool explicit_zeros = false; // store every zero entry of the dense blocks
    bool uncompressed = false;   // build the sparse blocks in Eigen's uncompressed mode
};

SpMatRM to_sparse(const std::vector<double> &d, Index rows, Index cols, bool explicit_zeros,
                  bool uncompressed) {
    SpMatRM m(rows, cols);
    if (uncompressed) {
        m.reserve(Eigen::VectorXi::Constant(rows, static_cast<int>(cols) + 2));
        for (Index r = 0; r < rows; ++r) {
            for (Index c = 0; c < cols; ++c) {
                const double v = d[static_cast<std::size_t>(r * cols + c)];
                if (v != 0.0 || std::signbit(v) || explicit_zeros) {
                    m.insert(r, c) = v;
                }
            }
        }
        return m; // not compressed: rows keep their reserved gaps
    }
    std::vector<Eigen::Triplet<double>> t;
    for (Index r = 0; r < rows; ++r) {
        for (Index c = 0; c < cols; ++c) {
            const double v = d[static_cast<std::size_t>(r * cols + c)];
            const bool nan = std::bit_cast<std::uint64_t>(v) << 1 > (std::uint64_t{0x7FF} << 53);
            if (nan || v != 0.0 || explicit_zeros) {
                t.emplace_back(static_cast<int>(r), static_cast<int>(c), v);
            }
        }
    }
    m.setFromTriplets(t.begin(), t.end());
    m.makeCompressed();
    return m;
}

struct Built {
    SpMatRM ae, ai;
    hc::FarkasInput in;
};
void build(const Problem &p, Built &b) {
    b.ae = to_sparse(p.ae, p.me, p.n, p.explicit_zeros, p.uncompressed);
    b.ai = to_sparse(p.ai, p.mi, p.n, p.explicit_zeros, p.uncompressed);
    b.in = hc::FarkasInput{};
    b.in.ae = hc::csr_view(b.ae);
    b.in.ai = hc::csr_view(b.ai);
    b.in.be = p.be;
    b.in.bi = p.bi;
    b.in.lower = p.lower;
    b.in.upper = p.upper;
    b.in.infinite_bound = p.big;
    b.in.y_e = p.ye;
    b.in.y_i = p.yi;
    b.in.margin = p.margin;
}

std::string hex(double v) {
    char buf[64];
    std::snprintf(buf, sizeof buf, "%a", v);
    return buf;
}
std::string dump(const Problem &p) {
    std::string s = "n=" + std::to_string(p.n) + " me=" + std::to_string(p.me) +
                    " mi=" + std::to_string(p.mi) + " big=" + hex(p.big) + " T=" + hex(p.margin) +
                    (p.explicit_zeros ? " explicit-zeros" : "") +
                    (p.uncompressed ? " uncompressed" : "") + "\n";
    const auto vecs = [&](const char *name, const std::vector<double> &v) {
        s += std::string(name) + ":";
        for (const double x : v) {
            s += " " + hex(x);
        }
        s += "\n";
    };
    vecs("Ae", p.ae);
    vecs("be", p.be);
    vecs("Ai", p.ai);
    vecs("bi", p.bi);
    vecs("l", p.lower);
    vecs("u", p.upper);
    vecs("ye", p.ye);
    vecs("yi", p.yi);
    return s;
}

// ---- the exact oracle -------------------------------------------------------------------

enum class Cls { kFinite, kNaN, kPosInf, kNegInf };
Cls classify(double v) {
    const auto b = std::bit_cast<std::uint64_t>(v);
    const std::uint64_t e = (b >> 52) & 0x7FF;
    const std::uint64_t f = b & ((std::uint64_t{1} << 52) - 1);
    if (e != 0x7FF) {
        return Cls::kFinite;
    }
    if (f != 0) {
        return Cls::kNaN;
    }
    return (b >> 63) != 0 ? Cls::kNegInf : Cls::kPosInf;
}

using orc::dy_abs;
using orc::dy_add;
using orc::dy_cmp;
using orc::dy_mul;
using orc::dy_neg;
using orc::dy_zero;

struct Oracle {
    hc::FarkasVerdict verdict = hc::FarkasVerdict::kNotCertified;
    hc::FarkasRefusal refusal = hc::FarkasRefusal::kNone;
    Index column = -1;
    bool gap_formed = false;
    orc::Dyadic gap;         // S = min_box (A'y)'x - y'b - T
    bool true_proof = false; // exact min over the box of y'(Ax - b) > 0 (needed sides finite),
                             // or an empty (crossed) processed box
    bool empty_box = false;
};

Oracle oracle(const Problem &p) {
    Oracle o;
    const auto invalid = [&](hc::FarkasRefusal r, Index col = -1) {
        o.verdict = hc::FarkasVerdict::kInvalidInput;
        o.refusal = r;
        o.column = col;
        return o;
    };
    // The validity rules, in the module's documented precedence.
    if (classify(p.big) == Cls::kNaN || classify(p.big) == Cls::kNegInf ||
        (classify(p.big) == Cls::kFinite && orc::decode(p.big).mant.sign() <= 0)) {
        return invalid(hc::FarkasRefusal::kInvalidInfiniteBound);
    }
    if (classify(p.margin) != Cls::kFinite || orc::decode(p.margin).mant.sign() < 0) {
        return invalid(hc::FarkasRefusal::kInvalidMargin);
    }
    const auto stored = [&](const std::vector<double> &d, std::size_t k) {
        const double v = d[k];
        return p.explicit_zeros || classify(v) != Cls::kFinite || !orc::decode(v).mant.is_zero() ||
               (p.uncompressed && std::signbit(v));
    };
    bool data_ok = true;
    for (std::size_t k = 0; k < p.ae.size(); ++k) {
        data_ok = data_ok && !(stored(p.ae, k) && classify(p.ae[k]) != Cls::kFinite);
    }
    for (std::size_t k = 0; k < p.ai.size(); ++k) {
        data_ok = data_ok && !(stored(p.ai, k) && classify(p.ai[k]) != Cls::kFinite);
    }
    for (const auto *v : {&p.be, &p.bi, &p.ye, &p.yi}) {
        for (const double x : *v) {
            data_ok = data_ok && classify(x) == Cls::kFinite;
        }
    }
    if (!data_ok) {
        return invalid(hc::FarkasRefusal::kNonFiniteData);
    }
    const bool big_inf = classify(p.big) == Cls::kPosInf;
    const auto side_finite = [&](double v) {
        if (classify(v) != Cls::kFinite) {
            return false;
        }
        return big_inf || dy_cmp(dy_abs(orc::decode(v)), orc::decode(p.big)) < 0;
    };
    for (Index j = 0; j < p.n; ++j) {
        const double l = p.lower[static_cast<std::size_t>(j)];
        const double u = p.upper[static_cast<std::size_t>(j)];
        if (classify(l) == Cls::kNaN || classify(u) == Cls::kNaN || classify(l) == Cls::kPosInf ||
            classify(u) == Cls::kNegInf) {
            return invalid(hc::FarkasRefusal::kNonFiniteBox, j);
        }
        if (side_finite(l) && side_finite(u) && dy_cmp(orc::decode(l), orc::decode(u)) > 0) {
            o.empty_box = true;
            o.true_proof = true; // every y proves an empty box infeasible
            return invalid(hc::FarkasRefusal::kCrossedSides, j);
        }
    }
    // w_j, then the side, then the box minimum; y_I clipped at zero.
    std::vector<double> yi(p.yi);
    for (double &v : yi) {
        if (orc::decode(v).mant.sign() <= 0) {
            v = 0.0;
        }
    }
    orc::Dyadic box_min = dy_zero();
    bool absent = false;
    for (Index j = 0; j < p.n; ++j) {
        orc::Dyadic w = dy_zero();
        for (Index r = 0; r < p.me; ++r) {
            w = dy_add(w, dy_mul(orc::decode(p.ae[static_cast<std::size_t>(r * p.n + j)]),
                                 orc::decode(p.ye[static_cast<std::size_t>(r)])));
        }
        for (Index r = 0; r < p.mi; ++r) {
            w = dy_add(w, dy_mul(orc::decode(p.ai[static_cast<std::size_t>(r * p.n + j)]),
                                 orc::decode(yi[static_cast<std::size_t>(r)])));
        }
        const int s = w.mant.sign();
        if (s == 0) {
            continue;
        }
        const double c =
            s > 0 ? p.lower[static_cast<std::size_t>(j)] : p.upper[static_cast<std::size_t>(j)];
        if (!side_finite(c)) {
            absent = true;
            o.column = j;
            break;
        }
        box_min = dy_add(box_min, dy_mul(w, orc::decode(c)));
    }
    if (absent) {
        o.verdict = hc::FarkasVerdict::kNotCertified;
        o.refusal = hc::FarkasRefusal::kAbsentSide;
        return o;
    }
    orc::Dyadic yb = dy_zero();
    for (Index r = 0; r < p.me; ++r) {
        yb = dy_add(yb, dy_mul(orc::decode(p.ye[static_cast<std::size_t>(r)]),
                               orc::decode(p.be[static_cast<std::size_t>(r)])));
    }
    for (Index r = 0; r < p.mi; ++r) {
        yb = dy_add(yb, dy_mul(orc::decode(yi[static_cast<std::size_t>(r)]),
                               orc::decode(p.bi[static_cast<std::size_t>(r)])));
    }
    const orc::Dyadic gap0 = dy_add(box_min, dy_neg(yb));
    o.true_proof = gap0.mant.sign() > 0;
    o.gap = dy_add(gap0, dy_neg(orc::decode(p.margin)));
    o.gap_formed = true;
    o.verdict =
        o.gap.mant.sign() > 0 ? hc::FarkasVerdict::kCertified : hc::FarkasVerdict::kNotCertified;
    return o;
}

/// The reported gap is the exact gap rounded to nearest (ties to even): it lies within half an
/// ulp, checked exactly against the midpoints to its neighbours.
bool gap_is_correctly_rounded(double gap, const orc::Dyadic &exact) {
    if (classify(gap) == Cls::kNaN) {
        return false;
    }
    if (classify(gap) != Cls::kFinite) {
        const orc::Dyadic max = orc::decode(std::numeric_limits<double>::max());
        const orc::Dyadic half_ulp = {orc::BigInt(1), 970}; // ulp(max) / 2 = 2^970
        const orc::Dyadic edge = dy_add(max, half_ulp);
        return gap > 0 ? dy_cmp(exact, edge) >= 0 : dy_cmp(dy_neg(exact), edge) >= 0;
    }
    const double lo = std::nextafter(gap, -kInf);
    const double hi = std::nextafter(gap, kInf);
    const orc::Dyadic g = orc::decode(gap);
    // 2 exact vs (g + neighbour): within the rounding interval of g; on an exact tie with a
    // neighbour, round-to-nearest-even requires g itself to have the even mantissa.
    const orc::Dyadic two_exact = dy_add(exact, exact);
    const bool g_even = (std::bit_cast<std::uint64_t>(gap) & 1U) == 0U;
    const auto within = [&](double nb, bool lower_side) {
        if (classify(nb) != Cls::kFinite) {
            return true;
        }
        const int c = dy_cmp(two_exact, dy_add(g, orc::decode(nb)));
        return c == 0 ? g_even : (lower_side ? c > 0 : c < 0);
    };
    const bool above_lo = within(lo, true);
    const bool below_hi = within(hi, false);
    return above_lo && below_hi;
}

// ---- the walk's previous exact reading, verbatim (the function the engine called) --------

bool legacy_exceeds(const hven::detail::QpProblem &qp, const Vec &y_e, const Vec &y_i,
                    double threshold) {
    const Index n = qp.n();
    const Eigen::SparseMatrix<double> ae = qp.Ae; // column access
    const Eigen::SparseMatrix<double> ai = qp.Ai;
    hven::detail::ExactAccumulator col;
    hven::detail::ExactAccumulator total;
    for (Index i = 0; i < n; ++i) {
        col.clear();
        const auto each = [&](const auto &f) {
            if (qp.me() > 0) {
                for (Eigen::SparseMatrix<double>::InnerIterator it(ae, i); it; ++it) {
                    f(it.value(), y_e(it.row()));
                }
            }
            if (qp.mi() > 0) {
                for (Eigen::SparseMatrix<double>::InnerIterator it(ai, i); it; ++it) {
                    f(it.value(), y_i(it.row()));
                }
            }
        };
        each([&](double a, double y) { col.add_product({a, y}); });
        const hven::detail::ExactSign s = col.sign();
        if (s == hven::detail::ExactSign::kRefused) {
            return false;
        }
        if (s == hven::detail::ExactSign::kZero) {
            continue;
        }
        const bool use_lower = s == hven::detail::ExactSign::kPositive;
        const double c = use_lower ? qp.lower(i) : qp.upper(i);
        if (!(std::abs(c) < qp.infinite_bound)) {
            return false; // the minimum is -inf: no certificate
        }
        each([&](double a, double y) { total.add_product({a, y, c}); });
    }
    for (Index j = 0; j < qp.me(); ++j) {
        total.add_product({y_e(j), qp.be(j)}, /*negate=*/true);
    }
    for (Index j = 0; j < qp.mi(); ++j) {
        total.add_product({y_i(j), qp.bi(j)}, /*negate=*/true);
    }
    total.add_product({threshold}, /*negate=*/true);
    return total.sign() == hven::detail::ExactSign::kPositive;
}

/// The engine's call: the walk clips y_I before the exact reading (farkas_certifies).
bool legacy_on(const Problem &p, const Built &b) {
    hven::detail::QpProblem qp;
    qp.H = SpMatRM(p.n, p.n);
    qp.g = Vec::Zero(p.n);
    qp.Ae = b.ae;
    qp.Ai = b.ai;
    qp.be = Eigen::Map<const Vec>(p.be.data(), p.me);
    qp.bi = Eigen::Map<const Vec>(p.bi.data(), p.mi);
    qp.lower = Eigen::Map<const Vec>(p.lower.data(), p.n);
    qp.upper = Eigen::Map<const Vec>(p.upper.data(), p.n);
    qp.infinite_bound = p.big;
    const Vec ye = Eigen::Map<const Vec>(p.ye.data(), p.me);
    const Vec yi = Eigen::Map<const Vec>(p.yi.data(), p.mi).cwiseMax(0.0);
    return legacy_exceeds(qp, ye, yi, p.margin);
}

// ---- deterministic generators -------------------------------------------------------------

/// 2^e from the bit pattern, exact for every e in [-1074, 1023]; any other e is a bug in a
/// generator.
double pow2(int e) {
    if (e < -1074 || e > 1023) {
        throw std::out_of_range("pow2: exponent outside the exact range");
    }
    if (e >= -1022) {
        return std::bit_cast<double>(static_cast<std::uint64_t>(e + 1023) << 52);
    }
    return std::bit_cast<double>(std::uint64_t{1} << (e + 1074));
}

/// x * 2^e as one correctly rounded multiplication with an exact power of two (std::ldexp is not
/// used: its result in the subnormal range is not required to be correctly rounded).
double scaled(double x, int e) {
    if (e >= -1074) {
        return x * pow2(e);
    }
    // Below the smallest power of two: step down by 2^-1000 first (exact for the generators'
    // values, checked), so that the one rounding is the final multiplication, as std::ldexp rounds
    // once.
    const double t = x * pow2(-1000);
    if (t / pow2(-1000) != x) {
        throw std::out_of_range("scaled: the first step is not exact");
    }
    return t * pow2(e + 1000);
}

// One random draw per full expression: C++ does not specify the order in which the arguments of a
// call, or the two operands of most operators, are evaluated, so an expression with two draws would
// generate different inputs on different compilers. Every draw below is its own statement.
struct Gen {
    std::mt19937_64 rng;
    explicit Gen(std::uint64_t seed) : rng(seed) {}
    std::uint64_t raw() { return rng(); }
    /// Uniform-ish integer in [lo, hi] (modulo mapping; the bias is irrelevant here).
    std::int64_t in(std::int64_t lo, std::int64_t hi) {
        return lo + static_cast<std::int64_t>(raw() % static_cast<std::uint64_t>(hi - lo + 1));
    }
    bool coin(int one_in) { return in(0, one_in - 1) == 0; }
    /// m 2^e for a random odd-ish mantissa of `bits` bits (exact unless subnormal rounding).
    double dyadic(int bits, int e) {
        std::int64_t m = static_cast<std::int64_t>(raw() >> (64 - bits)) | 1;
        if (coin(2)) {
            m = -m;
        }
        return scaled(static_cast<double>(m), e);
    }
    /// dyadic() with a mantissa of 1..53 bits (drawn first) and an exponent in [lo, hi] (drawn
    /// second).
    double dyadic_any(int lo, int hi) {
        const int bits = static_cast<int>(in(1, 53));
        const int e = static_cast<int>(in(lo, hi));
        return dyadic(bits, e);
    }
    double small_int(int range) { return static_cast<double>(in(-range, range)); }
};

Problem shape(Gen &g, Index n_max, Index me_max, Index mi_max) {
    Problem p;
    p.n = g.in(1, n_max);
    p.me = g.in(0, me_max);
    p.mi = g.in(0, mi_max);
    p.ae.assign(static_cast<std::size_t>(p.me * p.n), 0.0);
    p.ai.assign(static_cast<std::size_t>(p.mi * p.n), 0.0);
    p.be.assign(static_cast<std::size_t>(p.me), 0.0);
    p.bi.assign(static_cast<std::size_t>(p.mi), 0.0);
    p.ye.assign(static_cast<std::size_t>(p.me), 0.0);
    p.yi.assign(static_cast<std::size_t>(p.mi), 0.0);
    p.lower.assign(static_cast<std::size_t>(p.n), -kInf);
    p.upper.assign(static_cast<std::size_t>(p.n), kInf);
    return p;
}

/// Nudges b so the exact gap lands near zero: one row with a power-of-two multiplier absorbs the
/// exact remainder, rounded toward zero to a double, then moved by up to two ulps either way.
/// Integer arithmetic on the oracle's dyadics; the only floating-point steps are a product
/// with a power of two and nextafter.
double dyadic_to_double_trunc(const orc::Dyadic &d) {
    if (d.mant.is_zero()) {
        return 0.0;
    }
    // The top 53 bits of |mant|, found bit by bit with exact comparisons (m 2^drop <= |mant|).
    const orc::BigInt a = d.mant.abs();
    const std::int64_t drop = std::max<std::int64_t>(0, a.bit_length() - 53);
    std::uint64_t m = 0;
    for (int k = 52; k >= 0; --k) {
        const std::uint64_t cand = m | (std::uint64_t{1} << k);
        if (cmp(orc::BigInt::from_u64(cand, false).shl(drop), a) <= 0) {
            m = cand;
        }
    }
    const auto e = static_cast<int>(std::clamp<std::int64_t>(d.exp + drop, -100000, 100000));
    // Outside the range scaled() can reach, the result is what a single rounding gives: infinity
    // above (m >= 1), zero below (m < 2^53).
    double v = 0.0;
    if (e > 1023) {
        v = kInf;
    } else if (e >= -2074) {
        v = scaled(static_cast<double>(m), e);
    }
    return d.mant.sign() < 0 ? -v : v;
}

void near_tie(Gen &g, Problem &p) {
    // Pick a row with a nonzero, positive (for I) power-of-two multiplier.
    std::vector<std::pair<bool, Index>> rows;
    for (Index r = 0; r < p.me; ++r) {
        rows.emplace_back(true, r);
    }
    for (Index r = 0; r < p.mi; ++r) {
        rows.emplace_back(false, r);
    }
    if (rows.empty()) {
        return;
    }
    const auto [is_e, r] =
        rows[static_cast<std::size_t>(g.in(0, static_cast<std::int64_t>(rows.size()) - 1))];
    double &y = is_e ? p.ye[static_cast<std::size_t>(r)] : p.yi[static_cast<std::size_t>(r)];
    const int ey = static_cast<int>(g.in(-40, 40));
    y = scaled(is_e && g.coin(2) ? -1.0 : 1.0, ey);
    double &b = is_e ? p.be[static_cast<std::size_t>(r)] : p.bi[static_cast<std::size_t>(r)];
    b = 0.0;
    const Oracle o = oracle(p);
    if (!o.gap_formed) {
        return;
    }
    // gap = rest - y b  =>  y b ~ rest, b ~ rest / y (an exact power-of-two scaling).
    const orc::Dyadic rest = dy_add(o.gap, orc::decode(p.margin));
    double bb = scaled(dyadic_to_double_trunc(rest), -ey);
    if (y < 0.0) {
        bb = -bb;
    }
    if (classify(bb) != Cls::kFinite) {
        return;
    }
    for (std::int64_t k = g.in(-2, 2); k != 0; k += k > 0 ? -1 : 1) {
        bb = std::nextafter(bb, k > 0 ? kInf : -kInf);
    }
    b = bb;
}

using Builder = std::function<Problem(Gen &, int)>;

// F1: random sparse data at moderate scales, some absent sides, B = 1e20 or +inf, near ties.
Problem build_random(Gen &g, int) {
    Problem p = shape(g, 6, 4, 4);
    for (double &v : p.ae) {
        v = g.coin(2) ? g.dyadic(20, static_cast<int>(g.in(-30, 10))) : 0.0;
    }
    for (double &v : p.ai) {
        v = g.coin(2) ? g.dyadic(20, static_cast<int>(g.in(-30, 10))) : 0.0;
    }
    for (double &v : p.be) {
        v = g.dyadic(30, static_cast<int>(g.in(-40, 10)));
    }
    for (double &v : p.bi) {
        v = g.dyadic(30, static_cast<int>(g.in(-40, 10)));
    }
    for (double &v : p.ye) {
        v = g.coin(5) ? 0.0 : g.dyadic(25, static_cast<int>(g.in(-30, 10)));
    }
    for (double &v : p.yi) {
        v = g.coin(5) ? 0.0 : g.dyadic(25, static_cast<int>(g.in(-30, 10)));
    }
    for (Index j = 0; j < p.n; ++j) {
        const double a = g.dyadic(20, static_cast<int>(g.in(-20, 20)));
        const double b = g.dyadic(20, static_cast<int>(g.in(-20, 20)));
        p.lower[static_cast<std::size_t>(j)] = g.coin(6) ? -kInf : std::min(a, b);
        p.upper[static_cast<std::size_t>(j)] = g.coin(6) ? kInf : std::max(a, b);
    }
    p.big = g.coin(2) ? 1e20 : kInf;
    p.margin = g.coin(3) ? 0.0 : g.dyadic(10, static_cast<int>(g.in(-60, -20)));
    p.margin = std::abs(p.margin);
    if (g.coin(2)) {
        near_tie(g, p);
    }
    return p;
}

// F2: small integers: exact ties S = 0 are frequent.
Problem build_ties(Gen &g, int) {
    Problem p = shape(g, 4, 3, 3);
    for (double &v : p.ae) {
        v = g.coin(3) ? 0.0 : g.small_int(2);
    }
    for (double &v : p.ai) {
        v = g.coin(3) ? 0.0 : g.small_int(2);
    }
    for (double &v : p.be) {
        v = g.small_int(3);
    }
    for (double &v : p.bi) {
        v = g.small_int(3);
    }
    for (double &v : p.ye) {
        v = g.small_int(2);
    }
    for (double &v : p.yi) {
        v = g.small_int(2);
    }
    for (Index j = 0; j < p.n; ++j) {
        const double a = g.small_int(2);
        const double b = a + static_cast<double>(g.in(0, 2));
        p.lower[static_cast<std::size_t>(j)] = g.coin(8) ? -kInf : a;
        p.upper[static_cast<std::size_t>(j)] = g.coin(8) ? kInf : b;
    }
    p.big = g.coin(2) ? 1e20 : kInf;
    p.margin = g.coin(2) ? 0.0 : static_cast<double>(g.in(0, 2));
    return p;
}

// F3: adversarial scaling: entries, multipliers and bounds across the whole exponent range;
// triple products far beyond the double range in both directions.
Problem build_scaling(Gen &g, int) {
    Problem p = shape(g, 4, 3, 3);
    const auto wild = [&](int lo, int hi) { return g.dyadic_any(lo, hi); };
    for (double &v : p.ae) {
        v = g.coin(3) ? 0.0 : wild(-1074, 971);
    }
    for (double &v : p.ai) {
        v = g.coin(3) ? 0.0 : wild(-1074, 971);
    }
    for (double &v : p.be) {
        v = wild(-1074, 971);
    }
    for (double &v : p.bi) {
        v = wild(-1074, 971);
    }
    for (double &v : p.ye) {
        v = wild(-1074, 971);
    }
    for (double &v : p.yi) {
        v = wild(-1074, 971);
    }
    for (Index j = 0; j < p.n; ++j) {
        const double a = wild(-1074, 971);
        const double b = wild(-1074, 971);
        p.lower[static_cast<std::size_t>(j)] = std::min(a, b);
        p.upper[static_cast<std::size_t>(j)] = std::max(a, b);
    }
    p.big = g.coin(2) ? kInf : std::abs(wild(900, 971));
    p.margin = g.coin(2) ? 0.0 : std::abs(wild(-1074, 971));
    if (g.coin(2)) {
        near_tie(g, p);
    }
    return p;
}

// F4: underflow and overflow: products a y in 2^[-2148, -1000] against bounds in 2^[900, 1023];
// subnormal coefficients, multipliers and margins; plus the verbatim counterexample of the walk's
// rounded test (a = 1e-26, b = -5e-8, box +-1e19, y = 1e-298) at index 0.
Problem build_underflow(Gen &g, int index) {
    if (index == 0) {
        Problem p = shape(g, 1, 0, 0);
        p.n = 1;
        p.me = 1;
        p.mi = 0;
        p.ae = {1e-26};
        p.be = {-5e-8};
        p.ye = {1e-298};
        p.ai.clear();
        p.bi.clear();
        p.yi.clear();
        p.lower = {-1e19};
        p.upper = {1e19};
        p.big = 1e20;
        return p;
    }
    Problem p = shape(g, 3, 2, 2);
    const auto tiny = [&]() { return g.dyadic_any(-1126, -1000); };
    for (double &v : p.ae) {
        v = g.coin(3) ? 0.0 : tiny();
    }
    for (double &v : p.ai) {
        v = g.coin(3) ? 0.0 : tiny();
    }
    for (double &v : p.ye) {
        v = g.coin(4) ? 0.0 : tiny();
    }
    for (double &v : p.yi) {
        v = g.coin(4) ? 0.0 : tiny();
    }
    for (double &v : p.be) {
        v = g.coin(2) ? 0.0 : g.dyadic(30, static_cast<int>(g.in(-1074, -900)));
    }
    for (double &v : p.bi) {
        v = g.coin(2) ? 0.0 : g.dyadic(30, static_cast<int>(g.in(-1074, -900)));
    }
    for (Index j = 0; j < p.n; ++j) {
        const double a = g.dyadic(30, static_cast<int>(g.in(870, 993)));
        const double b = g.dyadic(30, static_cast<int>(g.in(870, 993)));
        p.lower[static_cast<std::size_t>(j)] = std::min(a, b);
        p.upper[static_cast<std::size_t>(j)] = std::max(a, b);
    }
    p.big = kInf;
    p.margin = g.coin(2) ? 0.0 : scaled(static_cast<double>(g.in(1, 7)), -1074);
    if (g.coin(2)) {
        near_tie(g, p);
    }
    return p;
}

// F5: cancellation: column terms of 2^1000 that cancel to a residual 2^-1000 (or exactly to
// zero, on a column with an absent side, where only the exact zero avoids an absent needed side).
Problem build_cancellation(Gen &g, int) {
    Problem p = shape(g, 3, 3, 2);
    // Column 0: a_00 y_0 + a_10 y_1 = 2^1000 - 2^1000 (+ residual).
    for (double &v : p.ye) {
        v = 1.0;
    }
    for (double &v : p.yi) {
        v = g.coin(2) ? 1.0 : 0.0;
    }
    if (p.me >= 2) {
        const double big = 0x1p1000;
        const int col = static_cast<int>(g.in(0, p.n - 1));
        p.ae[static_cast<std::size_t>(0 * p.n + col)] = big;
        p.ae[static_cast<std::size_t>(1 * p.n + col)] = -big;
        if (p.me >= 3 && g.coin(2)) {
            p.ae[static_cast<std::size_t>(2 * p.n + col)] = g.coin(2) ? 0x1p-1000 : -0x1p-1000;
        }
        p.lower[static_cast<std::size_t>(col)] = g.coin(2) ? -kInf : -1.0;
        p.upper[static_cast<std::size_t>(col)] = g.coin(2) ? kInf : 1.0;
    }
    for (Index j = 0; j < p.n; ++j) {
        for (Index r = 0; r < p.mi; ++r) {
            if (g.coin(2)) {
                p.ai[static_cast<std::size_t>(r * p.n + j)] = g.small_int(3);
            }
        }
        if (classify(p.lower[static_cast<std::size_t>(j)]) != Cls::kFinite && g.coin(2)) {
            p.lower[static_cast<std::size_t>(j)] = -static_cast<double>(g.in(0, 3));
        }
        if (classify(p.upper[static_cast<std::size_t>(j)]) != Cls::kFinite && g.coin(2)) {
            p.upper[static_cast<std::size_t>(j)] = static_cast<double>(g.in(0, 3));
        }
    }
    for (double &v : p.be) {
        v = g.coin(2) ? 0.0 : scaled(g.small_int(4), -1001);
    }
    for (double &v : p.bi) {
        v = g.small_int(3);
    }
    p.big = g.coin(2) ? 1e20 : kInf;
    p.margin = g.coin(3) ? 0x1p-1002 : 0.0;
    return p;
}

// F6: crossed sides: l > u on a column with w_j > 0, < 0 or = 0 (invalid); crossed only before
// the sides are processed (one side beyond infinite_bound: a half-line, valid); l = succ(u).
Problem build_crossed(Gen &g, int index) {
    Problem p = build_ties(g, index);
    p.big = 1e20;
    const auto j = static_cast<std::size_t>(g.in(0, p.n - 1));
    switch (index % 4) {
    case 0: { // crossed, both finite
        const double u = g.small_int(3);
        p.upper[j] = u;
        p.lower[j] = u + static_cast<double>(g.in(1, 3));
        break;
    }
    case 1: // l = succ(u)
        p.upper[j] = g.small_int(3);
        p.lower[j] = std::nextafter(p.upper[j], kInf);
        break;
    case 2: // crossed only before processing: the lower side is beyond infinite_bound
        p.upper[j] = g.small_int(3);
        p.lower[j] = g.coin(2) ? 1e20 : 1e25; // |l| >= B: absent (enlarges the box)
        break;
    default: // crossed only before processing: the upper side is beyond -infinite_bound
        p.lower[j] = g.small_int(3);
        p.upper[j] = -1e20;
        break;
    }
    return p;
}

// F7: degenerate rows: empty rows, duplicated rows, empty columns, explicit zeros (+0.0, -0.0),
// zero / negative / -0.0 multipliers, uncompressed storage.
Problem build_degenerate(Gen &g, int index) {
    Problem p = build_ties(g, index);
    if (p.me > 0 && g.coin(2)) { // an empty row
        const Index r = g.in(0, p.me - 1);
        for (Index j = 0; j < p.n; ++j) {
            p.ae[static_cast<std::size_t>(r * p.n + j)] = 0.0;
        }
    }
    if (p.mi > 1 && g.coin(2)) { // a duplicated row
        for (Index j = 0; j < p.n; ++j) {
            p.ai[static_cast<std::size_t>(p.n + j)] = p.ai[static_cast<std::size_t>(j)];
        }
        p.bi[1] = p.bi[0];
    }
    if (g.coin(2)) { // an empty column
        const Index j = g.in(0, p.n - 1);
        for (Index r = 0; r < p.me; ++r) {
            p.ae[static_cast<std::size_t>(r * p.n + j)] = 0.0;
        }
        for (Index r = 0; r < p.mi; ++r) {
            p.ai[static_cast<std::size_t>(r * p.n + j)] = 0.0;
        }
        p.lower[static_cast<std::size_t>(j)] = -kInf;
        p.upper[static_cast<std::size_t>(j)] = kInf;
    }
    for (double &v : p.yi) {
        if (g.coin(3)) {
            v = g.coin(2) ? -0.0 : -static_cast<double>(g.in(1, 3));
        }
    }
    for (double &v : p.ye) {
        if (g.coin(4)) {
            v = -0.0;
        }
    }
    for (double &v : p.ae) {
        if (v == 0.0 && g.coin(4)) {
            v = -0.0;
        }
    }
    p.explicit_zeros = g.coin(2);
    p.uncompressed = g.coin(2);
    return p;
}

// F8: empty problems: n = 0, no rows, both.
Problem build_empty(Gen &g, int index) {
    Problem p;
    p.n = index % 3 == 0 ? 0 : g.in(1, 3);
    p.me = index % 3 == 1 ? 0 : g.in(0, 2);
    p.mi = index % 3 == 2 ? 0 : g.in(0, 2);
    if (index % 5 == 0) {
        p.me = 0;
        p.mi = 0;
    }
    p.ae.assign(static_cast<std::size_t>(p.me * p.n), 0.0);
    p.ai.assign(static_cast<std::size_t>(p.mi * p.n), 0.0);
    p.be.resize(static_cast<std::size_t>(p.me));
    p.bi.resize(static_cast<std::size_t>(p.mi));
    p.ye.resize(static_cast<std::size_t>(p.me));
    p.yi.resize(static_cast<std::size_t>(p.mi));
    for (double &v : p.be) {
        v = g.small_int(2);
    }
    for (double &v : p.bi) {
        v = g.small_int(2);
    }
    for (double &v : p.ye) {
        v = g.small_int(2);
    }
    for (double &v : p.yi) {
        v = g.small_int(2);
    }
    for (Index j = 0; j < p.n; ++j) {
        p.lower.push_back(g.coin(2) ? -kInf : -1.0);
        p.upper.push_back(g.coin(2) ? kInf : 1.0);
    }
    p.big = g.coin(2) ? 1e20 : kInf;
    p.margin = g.coin(2) ? 0.0 : 0.5;
    return p;
}

// F9: feasible by construction: a point x0 in the box with A_E x0 = b_E and A_I x0 <= b_I
// exactly (small integers); any y. Never certified.
Problem build_feasible(Gen &g, int) {
    Problem p = shape(g, 5, 3, 3);
    std::vector<double> x0(static_cast<std::size_t>(p.n));
    for (Index j = 0; j < p.n; ++j) {
        x0[static_cast<std::size_t>(j)] = g.small_int(4);
        p.lower[static_cast<std::size_t>(j)] =
            g.coin(4) ? -kInf : x0[static_cast<std::size_t>(j)] - static_cast<double>(g.in(0, 3));
        p.upper[static_cast<std::size_t>(j)] =
            g.coin(4) ? kInf : x0[static_cast<std::size_t>(j)] + static_cast<double>(g.in(0, 3));
    }
    const int sc = static_cast<int>(g.in(-600, 600)); // an exact common scaling of rows and b
    for (Index r = 0; r < p.me; ++r) {
        std::int64_t ax = 0;
        for (Index j = 0; j < p.n; ++j) {
            const std::int64_t a = g.coin(3) ? 0 : g.in(-5, 5);
            p.ae[static_cast<std::size_t>(r * p.n + j)] = scaled(static_cast<double>(a), sc);
            ax += a * static_cast<std::int64_t>(x0[static_cast<std::size_t>(j)]);
        }
        p.be[static_cast<std::size_t>(r)] = scaled(static_cast<double>(ax), sc);
    }
    for (Index r = 0; r < p.mi; ++r) {
        std::int64_t ax = 0;
        for (Index j = 0; j < p.n; ++j) {
            const std::int64_t a = g.coin(3) ? 0 : g.in(-5, 5);
            p.ai[static_cast<std::size_t>(r * p.n + j)] = scaled(static_cast<double>(a), sc);
            ax += a * static_cast<std::int64_t>(x0[static_cast<std::size_t>(j)]);
        }
        p.bi[static_cast<std::size_t>(r)] = scaled(static_cast<double>(ax + g.in(0, 2)), sc);
    }
    for (double &v : p.ye) {
        v = g.dyadic_any(-700, 600);
    }
    for (double &v : p.yi) {
        v = g.dyadic_any(-700, 600);
    }
    p.big = g.coin(2) ? 1e20 : kInf;
    p.margin = g.coin(2) ? 0.0 : pow2(static_cast<int>(g.in(-1074, -900)));
    return p;
}

// F10: infeasible by construction: an integer Farkas vector y with an integer gap, then y scaled
// by a rational that is not a power of two and rounded (so the stored y is a rounded rational
// Farkas vector whose exact gap may have moved by a few units of its last place).
Problem build_infeasible(Gen &g, int) {
    Problem p = shape(g, 4, 3, 3);
    if (p.me + p.mi == 0) {
        p.me = 1;
        p.ae.assign(static_cast<std::size_t>(p.n), 0.0);
        p.be.assign(1, 0.0);
        p.ye.assign(1, 0.0);
    }
    for (double &v : p.ae) {
        v = g.coin(3) ? 0.0 : g.small_int(4);
    }
    for (double &v : p.ai) {
        v = g.coin(3) ? 0.0 : g.small_int(4);
    }
    std::vector<std::int64_t> ye(static_cast<std::size_t>(p.me));
    std::vector<std::int64_t> yi(static_cast<std::size_t>(p.mi));
    for (auto &v : ye) {
        v = g.in(-3, 3);
    }
    for (auto &v : yi) {
        v = g.in(0, 3);
    }
    for (Index j = 0; j < p.n; ++j) {
        p.lower[static_cast<std::size_t>(j)] = static_cast<double>(g.in(-4, 0));
        p.upper[static_cast<std::size_t>(j)] = static_cast<double>(g.in(0, 4));
    }
    // b with y'b = min_box w'x - gap (gap in 1..3), exactly in integers: random b, then the
    // first row, its multiplier forced to 1, absorbs the difference.
    for (double &v : p.be) {
        v = g.small_int(5);
    }
    for (double &v : p.bi) {
        v = g.small_int(5);
    }
    bool adjusted = false;
    const std::int64_t gap = g.in(1, 3);
    for (Index r = 0; r < p.me + p.mi && !adjusted; ++r) {
        const bool is_e = r < p.me;
        const Index k = is_e ? r : r - p.me;
        std::int64_t &y = is_e ? ye[static_cast<std::size_t>(k)] : yi[static_cast<std::size_t>(k)];
        y = 1;
        // the minimum over the box with the forced multiplier
        std::int64_t bm = 0;
        for (Index j = 0; j < p.n; ++j) {
            std::int64_t w = 0;
            for (Index q = 0; q < p.me; ++q) {
                w += static_cast<std::int64_t>(p.ae[static_cast<std::size_t>(q * p.n + j)]) *
                     ye[static_cast<std::size_t>(q)];
            }
            for (Index q = 0; q < p.mi; ++q) {
                w += static_cast<std::int64_t>(p.ai[static_cast<std::size_t>(q * p.n + j)]) *
                     yi[static_cast<std::size_t>(q)];
            }
            bm += w > 0 ? w * static_cast<std::int64_t>(p.lower[static_cast<std::size_t>(j)])
                        : w * static_cast<std::int64_t>(p.upper[static_cast<std::size_t>(j)]);
        }
        std::int64_t rest = 0;
        for (Index q = 0; q < p.me; ++q) {
            if (!(is_e && q == k)) {
                rest += ye[static_cast<std::size_t>(q)] *
                        static_cast<std::int64_t>(p.be[static_cast<std::size_t>(q)]);
            }
        }
        for (Index q = 0; q < p.mi; ++q) {
            if (!(!is_e && q == k)) {
                rest += yi[static_cast<std::size_t>(q)] *
                        static_cast<std::int64_t>(p.bi[static_cast<std::size_t>(q)]);
            }
        }
        const double bk = static_cast<double>(bm - gap - rest);
        (is_e ? p.be[static_cast<std::size_t>(k)] : p.bi[static_cast<std::size_t>(k)]) = bk;
        adjusted = true;
    }
    // A rounded rational multiple of y: y * (num / den) with den odd (not a power of two).
    const double num = static_cast<double>(g.in(1, 9));
    const double den = static_cast<double>(2 * g.in(1, 7) + 1);
    const int e = static_cast<int>(g.in(-30, 30));
    const auto scale_y = [&](std::int64_t v) {
        // v num / den truncated to about 50 bits in integers (|v num| <= 27, so v num 2^50 fits),
        // then an exact power-of-two scaling.
        const std::int64_t q = (v * static_cast<std::int64_t>(num) * (std::int64_t{1} << 50)) /
                               static_cast<std::int64_t>(den);
        return scaled(static_cast<double>(q), e - 50);
    };
    for (std::size_t k = 0; k < ye.size(); ++k) {
        p.ye[k] = scale_y(ye[k]);
    }
    for (std::size_t k = 0; k < yi.size(); ++k) {
        p.yi[k] = scale_y(yi[k]);
    }
    p.big = g.coin(2) ? 1e20 : kInf;
    p.margin = g.coin(2) ? 0.0 : pow2(static_cast<int>(g.in(-60, -1)));
    return p;
}

// F11: invalid values: NaN or infinity in each position, a negative / NaN / infinite margin,
// a non-positive / NaN infinite_bound, l = +inf, u = -inf.
Problem build_invalid(Gen &g, int index) {
    Problem p = build_ties(g, index);
    const double bad = g.coin(2) ? kNaN : (g.coin(2) ? kInf : -kInf);
    switch (index % 10) {
    case 0:
        if (!p.ae.empty()) {
            p.ae[static_cast<std::size_t>(g.in(0, static_cast<std::int64_t>(p.ae.size()) - 1))] =
                bad;
        }
        break;
    case 1:
        if (!p.ai.empty()) {
            p.ai[static_cast<std::size_t>(g.in(0, static_cast<std::int64_t>(p.ai.size()) - 1))] =
                bad;
        }
        break;
    case 2:
        if (!p.be.empty()) {
            p.be[0] = bad;
        }
        if (!p.bi.empty()) {
            p.bi.back() = bad;
        }
        break;
    case 3:
        if (!p.ye.empty()) {
            p.ye.back() = bad;
        }
        if (!p.yi.empty()) {
            p.yi[0] = bad;
        }
        break;
    case 4:
        p.margin = g.coin(3) ? kNaN : (g.coin(2) ? kInf : -0x1p-1074);
        break;
    case 5:
        p.big = g.coin(3) ? kNaN : (g.coin(2) ? 0.0 : (g.coin(2) ? -0.0 : -1e20));
        break;
    case 6:
        p.lower[static_cast<std::size_t>(g.in(0, p.n - 1))] = g.coin(2) ? kInf : kNaN;
        break;
    case 7:
        p.upper[static_cast<std::size_t>(g.in(0, p.n - 1))] = g.coin(2) ? -kInf : kNaN;
        break;
    case 8: // a non-finite multiplier on an otherwise empty row still refuses
        if (!p.ye.empty()) {
            for (Index j = 0; j < p.n; ++j) {
                p.ae[static_cast<std::size_t>(j)] = 0.0;
            }
            p.ye[0] = bad;
        }
        break;
    default: // -0.0 margin and +-0.0 entries: valid
        p.margin = -0.0;
        break;
    }
    return p;
}

// F12: sides at the infinite_bound threshold: +-B, their neighbours, l = u, B finite.
Problem build_threshold(Gen &g, int index) {
    Problem p = build_ties(g, index);
    p.big = g.coin(2) ? 1e20 : pow2(static_cast<int>(g.in(1, 60)));
    for (Index j = 0; j < p.n; ++j) {
        const double b = p.big;
        const std::array<double, 6> cand = {b,  std::nextafter(b, 0.0),  std::nextafter(b, kInf),
                                            -b, -std::nextafter(b, 0.0), -std::nextafter(b, kInf)};
        if (g.coin(2)) {
            p.lower[static_cast<std::size_t>(j)] = -cand[static_cast<std::size_t>(g.in(0, 2))];
        }
        if (g.coin(2)) {
            p.upper[static_cast<std::size_t>(j)] = cand[static_cast<std::size_t>(g.in(0, 2))];
        }
        if (g.coin(5)) {
            p.upper[static_cast<std::size_t>(j)] = p.lower[static_cast<std::size_t>(j)]; // l = u
        }
    }
    return p;
}

// ---- the property run ---------------------------------------------------------------------

struct Stats {
    long cases = 0, valid = 0, certified = 0, not_certified = 0, invalid = 0;
    long true_proofs = 0, declined_margin = 0, declined_invalid = 0, declined_other = 0;
    long legacy_disagree_valid = 0, legacy_disagree_crossed = 0;
    long unsound = 0, mismatch = 0, gap_wrong = 0, env_runs = 0, env_diff = 0;
};

bool same_reading(const hc::FarkasReading &a, const hc::FarkasReading &b) {
    return a.verdict == b.verdict && a.refusal == b.refusal && a.column == b.column &&
           std::bit_cast<std::uint64_t>(a.gap) == std::bit_cast<std::uint64_t>(b.gap);
}

Stats run_family(const char *name, int family, const Builder &builder) {
    Stats st;
    const int n_cases = cases_per_family();
    const std::uint64_t off = seed_offset();
    for (int i = 0; i < n_cases; ++i) {
        const std::uint64_t seed = (static_cast<std::uint64_t>(family) << 40) +
                                   static_cast<std::uint64_t>(i) + off * 0x9E3779B97F4A7C15ull;
        Gen g(seed);
        const Problem p = builder(g, i);
        Built b;
        build(p, b);
        const hc::FarkasReading r = hc::verify_farkas_exact(b.in);
        const Oracle o = oracle(p);
        ++st.cases;
        const auto where = [&]() {
            return std::string(name) + " seed=" + std::to_string(seed) +
                   " index=" + std::to_string(i) + "\n" + dump(p);
        };
        switch (r.verdict) {
        case hc::FarkasVerdict::kCertified:
            ++st.certified;
            break;
        case hc::FarkasVerdict::kNotCertified:
            ++st.not_certified;
            break;
        case hc::FarkasVerdict::kInvalidInput:
            ++st.invalid;
            break;
        }
        if (o.verdict != hc::FarkasVerdict::kInvalidInput) {
            ++st.valid;
        }
        // SOUND: certified => a true proof with the margin (exact gap > 0 on valid input).
        if (r.verdict == hc::FarkasVerdict::kCertified &&
            !(o.verdict != hc::FarkasVerdict::kInvalidInput && o.gap_formed &&
              o.gap.mant.sign() > 0)) {
            ++st.unsound;
            ADD_FAILURE() << "UNSOUND certificate: " << where();
        }
        // EXACT: the verdict, the refusal, the column agree; the gap is correctly rounded.
        if (r.verdict != o.verdict || r.refusal != o.refusal || r.column != o.column) {
            ++st.mismatch;
            ADD_FAILURE() << "verdict mismatch: module " << static_cast<int>(r.verdict) << "/"
                          << static_cast<int>(r.refusal) << "/" << r.column << " oracle "
                          << static_cast<int>(o.verdict) << "/" << static_cast<int>(o.refusal)
                          << "/" << o.column << ": " << where();
        } else if (o.gap_formed != (classify(r.gap) != Cls::kNaN) ||
                   (o.gap_formed && !gap_is_correctly_rounded(r.gap, o.gap))) {
            ++st.gap_wrong;
            ADD_FAILURE() << "gap " << hex(r.gap) << " is not the exact gap rounded: " << where();
        }
        // DECLINED: true proofs (at T = 0, or an empty box) that are not certified.
        if (o.true_proof) {
            ++st.true_proofs;
            if (r.verdict != hc::FarkasVerdict::kCertified) {
                if (r.verdict == hc::FarkasVerdict::kInvalidInput) {
                    ++st.declined_invalid;
                } else if (o.gap_formed && o.gap.mant.sign() <= 0) {
                    ++st.declined_margin;
                } else {
                    ++st.declined_other;
                }
            }
        }
        // ENGINE: the walk's previous reading on the engine's domain (finite data, a sane
        // infinite_bound and margin, no NaN or wrong-side infinite bound).
        const bool engine_domain = o.verdict != hc::FarkasVerdict::kInvalidInput ||
                                   o.refusal == hc::FarkasRefusal::kCrossedSides;
        if (engine_domain) {
            const bool legacy = legacy_on(p, b);
            const bool now = r.verdict == hc::FarkasVerdict::kCertified;
            if (legacy != now) {
                if (o.refusal == hc::FarkasRefusal::kCrossedSides) {
                    ++st.legacy_disagree_crossed;
                } else {
                    ++st.legacy_disagree_valid;
                    ADD_FAILURE() << "the walk's previous reading says " << legacy
                                  << ", the verifier " << now << ": " << where();
                }
            }
        }
        // ENV: every 16th case under each rounding mode, with and without FTZ/DAZ.
        if (i % 16 == 0) {
            for (int rm = 0; rm < 4; ++rm) {
                for (const bool ftz : {false, true}) {
                    const EnvState saved = save_env();
                    impose_env(rm, ftz);
                    const hc::FarkasReading e = hc::verify_farkas_exact(b.in);
                    restore_env(saved);
                    ++st.env_runs;
                    // The gap is rounded under the verifier's environment guard; where the guard
                    // is not implemented only the gap may follow the environment.
                    hc::FarkasReading cmp = e;
                    if (!hc::FpEnvGuard::supported()) {
                        cmp.gap = r.gap;
                    }
                    if (!same_reading(cmp, r)) {
                        ++st.env_diff;
                        ADD_FAILURE()
                            << "environment rm=" << rm << " ftz=" << ftz
                            << " changed the reading (verdict/refusal/column/gap "
                            << static_cast<int>(e.verdict) << "/" << static_cast<int>(e.refusal)
                            << "/" << e.column << "/" << hex(e.gap) << " vs "
                            << static_cast<int>(r.verdict) << "/" << static_cast<int>(r.refusal)
                            << "/" << r.column << "/" << hex(r.gap) << "): " << where();
                    }
                }
            }
        }
    }
    std::printf("[farkas] %-22s cases=%ld valid=%ld certified=%ld not_certified=%ld invalid=%ld | "
                "true_proofs=%ld declined: margin=%ld invalid(crossed)=%ld other=%ld | "
                "legacy_disagree: valid=%ld crossed=%ld | env_runs=%ld\n",
                name, st.cases, st.valid, st.certified, st.not_certified, st.invalid,
                st.true_proofs, st.declined_margin, st.declined_invalid, st.declined_other,
                st.legacy_disagree_valid, st.legacy_disagree_crossed, st.env_runs);
    EXPECT_EQ(st.unsound, 0);
    EXPECT_EQ(st.mismatch, 0);
    EXPECT_EQ(st.gap_wrong, 0);
    EXPECT_EQ(st.declined_other, 0);
    EXPECT_EQ(st.legacy_disagree_valid, 0);
    EXPECT_EQ(st.env_diff, 0);
    return st;
}

} // namespace

TEST(FarkasVerifierProperty, F01Random) {
    const Stats s = run_family("F01 random", 1, build_random);
    EXPECT_GT(s.certified, 0);
    EXPECT_GT(s.not_certified, 0);
}
TEST(FarkasVerifierProperty, F02SmallIntegerTies) {
    const Stats s = run_family("F02 small-integer ties", 2, build_ties);
    EXPECT_GT(s.certified, 0);
}
TEST(FarkasVerifierProperty, F03AdversarialScaling) {
    const Stats s = run_family("F03 adversarial scaling", 3, build_scaling);
    EXPECT_GT(s.certified, 0);
}
TEST(FarkasVerifierProperty, F04UnderflowOverflow) {
    const Stats s = run_family("F04 underflow/overflow", 4, build_underflow);
    EXPECT_GT(s.certified, 0);
}
TEST(FarkasVerifierProperty, F05Cancellation) {
    run_family("F05 cancellation", 5, build_cancellation);
}
TEST(FarkasVerifierProperty, F06CrossedBounds) {
    const Stats s = run_family("F06 crossed bounds", 6, build_crossed);
    EXPECT_GT(s.declined_invalid, 0);
    EXPECT_GT(s.valid, 0); // the half-line cases
}
TEST(FarkasVerifierProperty, F07DegenerateRows) {
    const Stats s = run_family("F07 degenerate rows", 7, build_degenerate);
    EXPECT_GT(s.certified, 0);
}
TEST(FarkasVerifierProperty, F08EmptyProblems) {
    const Stats s = run_family("F08 empty problems", 8, build_empty);
    EXPECT_GT(s.certified, 0);
}
TEST(FarkasVerifierProperty, F09FeasibleByConstruction) {
    const Stats s = run_family("F09 feasible", 9, build_feasible);
    EXPECT_EQ(s.certified, 0);
}
TEST(FarkasVerifierProperty, F10InfeasibleByConstruction) {
    const Stats s = run_family("F10 infeasible", 10, build_infeasible);
    EXPECT_GT(s.certified, 0);
}
TEST(FarkasVerifierProperty, F11InvalidValues) {
    const Stats s = run_family("F11 invalid values", 11, build_invalid);
    EXPECT_GT(s.invalid, 0);
}
TEST(FarkasVerifierProperty, F12InfiniteBoundThreshold) {
    run_family("F12 threshold sides", 12, build_threshold);
}

// ---- fixed cases ----------------------------------------------------------------------------

namespace {
Problem one_column(double a, double b, double l, double u, double y, double big = 1e20) {
    Problem p;
    p.n = 1;
    p.me = 1;
    p.ae = {a};
    p.be = {b};
    p.ye = {y};
    p.lower = {l};
    p.upper = {u};
    p.big = big;
    return p;
}
hc::FarkasReading verify(const Problem &p) {
    Built b;
    build(p, b);
    return hc::verify_farkas_exact(b.in);
}
} // namespace

// The walk's rounded test certified this feasible problem (x = -5e18 solves 1e-26 x = -5e-8);
// the exact reading declines it.
TEST(FarkasVerifierFixed, UnderflowCounterexampleIsDeclined) {
    const hc::FarkasReading r = verify(one_column(1e-26, -5e-8, -1e19, 1e19, 1e-298));
    EXPECT_EQ(r.verdict, hc::FarkasVerdict::kNotCertified);
    EXPECT_LE(r.gap, 0.0);
}

// The crossed-sides counterexample to the converse without the validity rule: one column, x = b,
// box [1, 0], y = 1. At b = 0 the side reading gives S = 1 > 0 although the minimum over the
// (empty) interval is not that; the verifier refuses the input instead of reading it.
TEST(FarkasVerifierFixed, CrossedSidesAreRefused) {
    for (const double b : {0.0, 1.0}) {
        const hc::FarkasReading r = verify(one_column(1.0, b, 1.0, 0.0, 1.0));
        EXPECT_EQ(r.verdict, hc::FarkasVerdict::kInvalidInput);
        EXPECT_EQ(r.refusal, hc::FarkasRefusal::kCrossedSides);
        EXPECT_EQ(r.column, 0);
    }
    // l = succ(u) is crossed too.
    const hc::FarkasReading r = verify(one_column(1.0, 0.0, std::nextafter(0.0, 1.0), 0.0, 1.0));
    EXPECT_EQ(r.refusal, hc::FarkasRefusal::kCrossedSides);
    // Crossed only before the sides are processed: [1e25, 0] with B = 1e20 is (-inf, 0]: valid.
    const hc::FarkasReading h = verify(one_column(1.0, 1.0, 1e25, 0.0, -1.0));
    EXPECT_EQ(h.verdict, hc::FarkasVerdict::kCertified); // x = 1 is outside (-inf, 0]
}

// infinite_bound = +inf (the SQP subproblems' stamp): only infinities are absent sides.
TEST(FarkasVerifierFixed, InfiniteThresholdKeepsHugeFiniteSides) {
    // x = -1 with x in [0, 1e300]: y = 1 gives w = 1 > 0, side l = 0, S = 0 - (-1) = 1 > 0.
    const hc::FarkasReading r = verify(one_column(1.0, -1.0, 0.0, 1e300, 1.0, kInf));
    EXPECT_EQ(r.verdict, hc::FarkasVerdict::kCertified);
    EXPECT_EQ(r.gap, 1.0);
    // The same with a lower side of -1e300 under B = +inf: finite, S = -1e300 + 1 < 0.
    const hc::FarkasReading s = verify(one_column(1.0, -1.0, -1e300, 1e300, 1.0, kInf));
    EXPECT_EQ(s.verdict, hc::FarkasVerdict::kNotCertified);
    // Under B = 1e20 that side is absent: the minimum is -inf, column 0 reported.
    const hc::FarkasReading t = verify(one_column(1.0, -1.0, -1e300, 1e300, 1.0, 1e20));
    EXPECT_EQ(t.verdict, hc::FarkasVerdict::kNotCertified);
    EXPECT_EQ(t.refusal, hc::FarkasRefusal::kAbsentSide);
    EXPECT_EQ(t.column, 0);
    EXPECT_EQ(classify(t.gap), Cls::kNaN);
}

// The margin: certified iff S > T exactly; S = T is not certified.
TEST(FarkasVerifierFixed, MarginIsStrict) {
    Problem p = one_column(1.0, -1.0, 0.0, 1.0, 1.0); // S0 = 1
    p.margin = 1.0;
    EXPECT_EQ(verify(p).verdict, hc::FarkasVerdict::kNotCertified);
    EXPECT_EQ(verify(p).gap, 0.0);
    p.margin = std::nextafter(1.0, 0.0);
    EXPECT_EQ(verify(p).verdict, hc::FarkasVerdict::kCertified);
}

// A gap far below the smallest subnormal is still read exactly: certified, reported as +0.
TEST(FarkasVerifierFixed, TinyPositiveGapIsCertifiedExactly) {
    // a y c = 2^-600 * 2^-600 * 2^-600 = 2^-1800 > 0 with b = 0: S = 2^-1800.
    const double t = 0x1p-600;
    Problem p = one_column(t, 0.0, t, 1.0, t);
    const hc::FarkasReading r = verify(p);
    EXPECT_EQ(r.verdict, hc::FarkasVerdict::kCertified);
    EXPECT_EQ(r.gap, 0.0);
    EXPECT_FALSE(std::signbit(r.gap));
}

// Structural errors throw; value conditions never do.
TEST(FarkasVerifierFixed, StructuralErrorsThrow) {
    Problem p = one_column(1.0, 0.0, 0.0, 1.0, 1.0);
    Built b;
    build(p, b);
    hc::FarkasInput in = b.in;
    const std::vector<double> two = {0.0, 0.0};
    in.y_e = two;
    EXPECT_THROW((void)hc::verify_farkas_exact(in), std::invalid_argument);
    in = b.in;
    in.be = two;
    EXPECT_THROW((void)hc::verify_farkas_exact(in), std::invalid_argument);
    in = b.in;
    in.upper = two;
    EXPECT_THROW((void)hc::verify_farkas_exact(in), std::invalid_argument);
    in = b.in;
    in.lower = two;
    in.upper = two;
    EXPECT_THROW((void)hc::verify_farkas_exact(in), std::invalid_argument); // cols != n
    in = b.in;
    const int bad_inner[] = {3};
    in.ae.inner = bad_inner;
    EXPECT_THROW((void)hc::verify_farkas_exact(in), std::invalid_argument);
    in = b.in;
    const int bad_outer[] = {0, -1};
    in.ae.outer = bad_outer;
    EXPECT_THROW((void)hc::verify_farkas_exact(in), std::invalid_argument);
    in = b.in;
    in.ae.outer = nullptr;
    EXPECT_THROW((void)hc::verify_farkas_exact(in), std::invalid_argument);
    in = b.in;
    in.ae.values = nullptr;
    EXPECT_THROW((void)hc::verify_farkas_exact(in), std::invalid_argument);
    in = b.in;
    in.ae.rows = -1;
    EXPECT_THROW((void)hc::verify_farkas_exact(in), std::invalid_argument);
    // A NaN anywhere is a verdict.
    in = b.in;
    in.margin = kNaN;
    EXPECT_EQ(hc::verify_farkas_exact(in).verdict, hc::FarkasVerdict::kInvalidInput);
}

// A subnormal multiplier is a multiplier: its products count exactly, under every rounding mode
// and with flush-to-zero / denormals-are-zero set. Kills a zero test made as a floating-point
// comparison (y == 0.0 is true for a subnormal y under denormals-are-zero, which would drop it).
//   equality:   x = 0 over [1, 2], y_E = 2^-1074: w = 2^-1074 > 0, side l = 1, S = 2^-1074 > 0;
//   inequality: x <= -1 over [0, 1], y_I = 2^-1074: w > 0, side l = 0, S = 0 + 2^-1074 > 0.
TEST(FarkasVerifierFixed, SubnormalMultipliersCountUnderFlushToZero) {
    constexpr double kTiny = 0x1p-1074;
    Problem eq = one_column(1.0, 0.0, 1.0, 2.0, kTiny);
    Problem in;
    in.n = 1;
    in.mi = 1;
    in.ai = {1.0};
    in.bi = {-1.0};
    in.yi = {kTiny};
    in.lower = {0.0};
    in.upper = {1.0};
    for (const Problem *p : {&eq, &in}) {
        Built b;
        build(*p, b);
        for (int rm = 0; rm < 4; ++rm) {
            for (const bool ftz : {false, true}) {
                const EnvState saved = save_env();
                impose_env(rm, ftz);
                const hc::FarkasReading r = hc::verify_farkas_exact(b.in);
                restore_env(saved);
                EXPECT_EQ(r.verdict, hc::FarkasVerdict::kCertified)
                    << "rm=" << rm << " ftz=" << ftz << " mi=" << p->mi;
                if (hc::FpEnvGuard::supported()) {
                    EXPECT_EQ(r.gap, kTiny) << "rm=" << rm << " ftz=" << ftz << " mi=" << p->mi;
                }
            }
        }
    }
}

// Uncompressed storage with gaps between rows reads the same as the compressed form.
TEST(FarkasVerifierFixed, UncompressedViewMatchesCompressed) {
    Gen g(77);
    for (int i = 0; i < 200; ++i) {
        Problem p = build_ties(g, i);
        p.uncompressed = false;
        const hc::FarkasReading a = verify(p);
        p.uncompressed = true;
        Built built;
        build(p, built);
        if (p.me > 0) {
            ASSERT_FALSE(built.ae.isCompressed());
            ASSERT_NE(built.in.ae.inner_nnz, nullptr);
        }
        const hc::FarkasReading b = hc::verify_farkas_exact(built.in);
        EXPECT_TRUE(same_reading(a, b)) << dump(p);
    }
}

// ---- the engine on a box crossed within feasibility_tol -------------------------------------
//
// QpEngine::solve admits a box whose finite sides cross by at most feasibility_tol (its entry
// screen reports a larger crossing kInfeasible at once) and runs the walk on it, trust-region
// window included (start_center puts x on u_j, so the window keeps l_j > u_j). Its Farkas
// candidates on such a box reach the exact reading, which the verifier refuses (kCrossedSides);
// the engine then keeps its previous reading. Pinned: the outcome and the counters the engine
// produced before the verifier existed (default and independent working set); the count of
// dependency-test solves is left out, as it differs between Release and Debug builds (8 vs 9
// on the independent walk, before and after alike).

namespace {
hven::detail::QpProblem crossed_one_column(double lo, double up, double a, double b) {
    hven::detail::QpProblem qp;
    qp.H = Eigen::MatrixXd::Identity(1, 1).sparseView();
    qp.g = Vec::Zero(1);
    Eigen::MatrixXd ai(1, 1);
    ai << a;
    qp.Ai = ai.sparseView();
    qp.bi = Vec::Constant(1, b);
    qp.Ae.resize(0, 1);
    qp.be = Vec(0);
    qp.lower = Vec::Constant(1, lo);
    qp.upper = Vec::Constant(1, up);
    return qp;
}
hven::detail::QpSolution solve_walk(const hven::detail::QpProblem &qp, bool independent) {
    hven::QpOptions o; // feasibility_tol 1e-9
    o.independent_working_set = independent;
    return hven::detail::QpEngine(o, 0, hven::linear::DensePolicy::kNever,
                                  hven::detail::QpExperimental{})
        .solve(qp);
}
} // namespace

// x <= 0 with x in [1, 1 - 1e-10]: infeasible by about 1 (not within tolerance), the box crossed
// by 1e-10 < feasibility_tol. The certificate y = 1 reads S = 1 on the crossed sides.
TEST(FarkasVerifierEngine, ACrossedBoxWithinToleranceKeepsThePreviousOutcome) {
    const hven::detail::QpProblem qp = crossed_one_column(1.0, 1.0 - 1e-10, 1.0, 0.0);
    {
        const hven::detail::QpSolution s = solve_walk(qp, false);
        EXPECT_EQ(s.status, hven::QpStatus::kInfeasible);
        EXPECT_EQ(s.counters.minor_iters, 2);
        EXPECT_EQ(s.counters.factorizations, 1);
        EXPECT_EQ(s.counters.diagnostics.terminal_farkas_certificates, 1);
        EXPECT_EQ(s.counters.diagnostics.certificate_row_refusals, 0);
        EXPECT_EQ(s.counters.diagnostics.farkas_rounding_refusals, 0);
    }
    {
        const hven::detail::QpSolution s = solve_walk(qp, true);
        EXPECT_EQ(s.status, hven::QpStatus::kInfeasible);
        EXPECT_EQ(s.counters.minor_iters, 1);
        EXPECT_EQ(s.counters.factorizations, 1);
        EXPECT_EQ(s.counters.diagnostics.dep_infeasible_certificates, 1);
        EXPECT_EQ(s.counters.diagnostics.dep_certificate_toleranced, 0);
        EXPECT_EQ(s.counters.diagnostics.farkas_rounding_refusals, 0);
    }
}

// 1000 x <= -9e-7 with x in [0, -9e-10]: feasible within tolerance at x = -9e-10 (the lower side
// missed by 9e-10, the row met). The side reading on the crossed box gives S = 9e-7, far above
// the engine's margin; the engine must not, and does not, call this problem infeasible.
TEST(FarkasVerifierEngine, ACrossedBoxFeasibleWithinToleranceIsNotInfeasible) {
    const hven::detail::QpProblem qp = crossed_one_column(0.0, -0.9e-9, 1000.0, -0.9e-6);
    for (const bool independent : {false, true}) {
        const hven::detail::QpSolution s = solve_walk(qp, independent);
        EXPECT_NE(s.status, hven::QpStatus::kInfeasible) << independent;
    }
}

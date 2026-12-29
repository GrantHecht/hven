// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

#include <array>
#include <bit>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>

#include <hven/detail/qp/kernel/fp_outward.h>

#if defined(__x86_64__) || defined(_M_X64)
#include <xmmintrin.h>
#define HVEN_CERT_FPENV_X86_64 1
#elif (defined(__aarch64__) || defined(_M_ARM64)) && (defined(__GNUC__) || defined(__clang__))
// AArch64 (arm64 macOS, arm64 Linux) with a GNU-style inline assembler. WRITTEN BY INSPECTION: not
// compiled on the Linux x86-64 box this landed from; the macOS lane must build and run the
// FpEnvGuard tests (tests/qp/test_rank_certificate.cpp, "RankCertEnv.*") before this branch is
// trusted.
#define HVEN_CERT_FPENV_AARCH64 1
#endif

// Outward rounding rests on every operation below being ONE IEEE operation in round-to-nearest:
// no reassociation, no contraction, no reciprocal rewrite. The build compiles this TU strict
// (src/CMakeLists.txt, as exact_sum.cpp) and the pragmas hold it strict in every target that
// carries it (the HVEN_TESTING object library included).
#if defined(__clang__)
#pragma float_control(precise, on)
#pragma clang fp contract(off)
#pragma clang fp reassociate(off)
#endif

namespace hven::detail::cert {

namespace {

#if defined(HVEN_CERT_FPENV_X86_64)
// MXCSR: bits 0-5 sticky flags, 6 DAZ, 7-12 exception masks, 13-14 rounding control, 15 FTZ.
constexpr unsigned kMxcsrDaz = 1u << 6;
constexpr unsigned kMxcsrMasks = 0x3Fu << 7;
constexpr unsigned kMxcsrRc = 3u << 13;
constexpr unsigned kMxcsrFtz = 1u << 15;
#elif defined(HVEN_CERT_FPENV_AARCH64)
// FPCR: bit 0 FIZ and bit 1 AH (FEAT_AFP; RES0 without it, so writing 0 is always legal), bits
// 8-12 and 15 trap enables, bit 19 FZ16, bits 22-23 RMode (00 = nearest), bit 24 FZ.
constexpr std::uint64_t kFpcrClear = (std::uint64_t{1} << 0) | (std::uint64_t{1} << 1) |
                                     (std::uint64_t{0x1F} << 8) | (std::uint64_t{1} << 15) |
                                     (std::uint64_t{3} << 22) | (std::uint64_t{1} << 24);
std::uint64_t read_fpcr() noexcept {
    std::uint64_t v = 0;
    __asm__ __volatile__("mrs %0, fpcr" : "=r"(v));
    return v;
}
void write_fpcr(std::uint64_t v) noexcept { __asm__ __volatile__("msr fpcr, %0" : : "r"(v)); }
std::uint64_t read_fpsr() noexcept {
    std::uint64_t v = 0;
    __asm__ __volatile__("mrs %0, fpsr" : "=r"(v));
    return v;
}
void write_fpsr(std::uint64_t v) noexcept { __asm__ __volatile__("msr fpsr, %0" : : "r"(v)); }
// What the mode of a solve sets to 0 (flushing of either kind, the trap enables) and what it only
// tests (the rounding mode and AH).
constexpr std::uint64_t kFpcrTraps = (std::uint64_t{0x1F} << 8) | (std::uint64_t{1} << 15);
constexpr std::uint64_t kFpcrFlush = (std::uint64_t{1} << 0) | (std::uint64_t{1} << 24);
constexpr std::uint64_t kFpcrTested = (std::uint64_t{1} << 1) | (std::uint64_t{3} << 22);
#endif

} // namespace

FpEnvGuard::FpEnvGuard() noexcept {
#if defined(HVEN_CERT_FPENV_X86_64)
    const unsigned cur = _mm_getcsr();
    saved_ = cur;
    // Round to nearest (RC = 00), FTZ and DAZ off, every exception masked (the certificate's own
    // inexact/underflow/overflow must not trap); the sticky flags it raises are discarded on
    // restore because the saved word carries the caller's flags.
    _mm_setcsr((cur & ~(kMxcsrDaz | kMxcsrRc | kMxcsrFtz)) | kMxcsrMasks);
#elif defined(HVEN_CERT_FPENV_AARCH64)
    const std::uint64_t cur = read_fpcr();
    saved_ = cur;
    write_fpcr(cur & ~kFpcrClear);
#endif
}

FpEnvGuard::~FpEnvGuard() {
#if defined(HVEN_CERT_FPENV_X86_64)
    _mm_setcsr(static_cast<unsigned>(saved_));
#elif defined(HVEN_CERT_FPENV_AARCH64)
    write_fpcr(saved_);
#endif
}

bool FpEnvGuard::supported() noexcept {
#if defined(HVEN_CERT_FPENV_X86_64) || defined(HVEN_CERT_FPENV_AARCH64)
    return true;
#else
    return false;
#endif
}

// Flushing off, exceptions masked; the rounding mode stays.
void SolveFpGuard::set_mode() noexcept {
#if defined(HVEN_CERT_FPENV_X86_64)
    _mm_setcsr((_mm_getcsr() & ~(kMxcsrDaz | kMxcsrFtz)) | kMxcsrMasks);
#elif defined(HVEN_CERT_FPENV_AARCH64)
    write_fpcr(read_fpcr() & ~(kFpcrFlush | kFpcrTraps));
#endif
}

void SolveFpGuard::enter() noexcept {
#if defined(HVEN_CERT_FPENV_X86_64)
    control_ = _mm_getcsr();
#elif defined(HVEN_CERT_FPENV_AARCH64)
    status_ = read_fpsr();
    control_ = read_fpcr();
#endif
    set_mode();
}

void SolveFpGuard::leave() const noexcept {
#if defined(HVEN_CERT_FPENV_X86_64)
    _mm_setcsr(static_cast<unsigned>(control_));
#elif defined(HVEN_CERT_FPENV_AARCH64)
    write_fpcr(control_);
    write_fpsr(status_);
#endif
}

SolveFpGuard::SolveFpGuard() noexcept { enter(); }
SolveFpGuard::~SolveFpGuard() { leave(); }
SolveFpGuard::Suspended::Suspended(SolveFpGuard &guard) noexcept : guard_(guard) {
    (void)guard_.holds();
    guard_.leave();
}
SolveFpGuard::Suspended::~Suspended() { guard_.enter(); }

bool SolveFpGuard::holds() noexcept {
#if defined(HVEN_CERT_FPENV_X86_64)
    const unsigned cur = _mm_getcsr();
    const bool now =
        (cur & (kMxcsrDaz | kMxcsrFtz | kMxcsrRc)) == 0 && (cur & kMxcsrMasks) == kMxcsrMasks;
#elif defined(HVEN_CERT_FPENV_AARCH64)
    const bool now = (read_fpcr() & (kFpcrFlush | kFpcrTraps | kFpcrTested)) == 0;
#else
    const bool now = false;
#endif
    if (!now) {
        lost_ = true;
        set_mode();
    }
    return !lost_;
}

namespace {

constexpr double succ_impl(double v) noexcept {
    if (v != v || v == std::numeric_limits<double>::infinity()) {
        return v;
    }
    if (v == 0.0) {
        return kEtaSubnormal;
    }
    const auto bits = std::bit_cast<std::uint64_t>(v);
    // Positive: the next pattern up. Negative: the magnitude steps down (-DBL_MAX for -inf, -0 for
    // -eta).
    return std::bit_cast<double>(v > 0.0 ? bits + 1 : bits - 1);
}

constexpr double pred_impl(double v) noexcept { return -succ_impl(-v); }
constexpr double sub_dn_impl(double a, double b) noexcept { return pred_impl(a - b); }
constexpr double div_up_impl(double a, double b) noexcept { return succ_impl(a / b); }

constexpr double gamma_up_formula(Index k) noexcept {
    const double ku = static_cast<double>(k) * kUnitRoundoff; // exact: k < 2^53, power-of-two u
    return div_up_impl(ku, sub_dn_impl(1.0, ku));
}

// 1 / (1 - Gamma(k)), rounded up.
constexpr double sum_factor_formula(double gamma) noexcept {
    return div_up_impl(1.0, sub_dn_impl(1.0, gamma));
}

constexpr Index kTableLimit = 64;
struct TermTables {
    std::array<double, static_cast<std::size_t>(kTableLimit) + 1> gamma{};
    std::array<double, static_cast<std::size_t>(kTableLimit) + 1> sum_factor{};
};
constexpr TermTables term_tables() noexcept {
    TermTables t;
    for (std::size_t k = 0; k < t.gamma.size(); ++k) {
        t.gamma[k] = gamma_up_formula(static_cast<Index>(k));
        t.sum_factor[k] = sum_factor_formula(t.gamma[k]);
    }
    return t;
}
constexpr TermTables kTermTables = term_tables();
constexpr bool in_tables(Index k) noexcept { return k >= 0 && k <= kTableLimit; }

} // namespace

double succ(double v) noexcept { return succ_impl(v); }
double pred(double v) noexcept { return pred_impl(v); }

double add_up(double a, double b) noexcept { return succ_impl(a + b); }
double add_dn(double a, double b) noexcept { return pred_impl(a + b); }
double sub_up(double a, double b) noexcept { return succ_impl(a - b); }
double sub_dn(double a, double b) noexcept { return pred_impl(a - b); }
double mul_up(double a, double b) noexcept { return succ_impl(a * b); }
double mul_dn(double a, double b) noexcept { return pred_impl(a * b); }
double div_up(double a, double b) noexcept { return succ_impl(a / b); }
double div_dn(double a, double b) noexcept { return pred_impl(a / b); }
double sqrt_up(double a) noexcept { return succ_impl(std::sqrt(a)); }
double sqrt_dn(double a) noexcept { return pred_impl(std::sqrt(a)); }

double gamma_up(Index k) noexcept {
    if (k < 0 || k > kMaxCertTerms) {
        return std::numeric_limits<double>::quiet_NaN();
    }
    if (in_tables(k)) {
        return kTermTables.gamma[static_cast<std::size_t>(k)];
    }
    return gamma_up_formula(k);
}

double eta_times(Index k) noexcept {
    // Exact for 0 <= k < 2^53: a multiple of eta below 2^-1021 is a representable subnormal or a
    // normal with at most 53 significant bits.
    return static_cast<double>(k) * kEtaSubnormal;
}

double sum_hi(double s_hat, Index n_terms) noexcept {
    if (s_hat == std::numeric_limits<double>::infinity()) {
        return s_hat;
    }
    const double factor = in_tables(n_terms)
                              ? kTermTables.sum_factor[static_cast<std::size_t>(n_terms)]
                              : sum_factor_formula(gamma_up(n_terms));
    return mul_up(add_up(s_hat, eta_times(n_terms)), factor);
}

double e_dot(Index n_terms, double p_hi) noexcept {
    return add_up(mul_up(gamma_up(n_terms), p_hi), eta_times(n_terms));
}

double nrm2_hi_from_sumsq(double s_hat, Index n_terms) noexcept {
    if (s_hat == std::numeric_limits<double>::infinity()) {
        return s_hat;
    }
    return sqrt_up(div_up(add_up(s_hat, eta_times(n_terms)), sub_dn(1.0, gamma_up(n_terms))));
}

double nrm2_lo_from_sumsq(double s_hat, Index n_terms) noexcept {
    if (std::isnan(s_hat)) {
        return s_hat;
    }
    if (s_hat == std::numeric_limits<double>::infinity()) {
        return 0.0;
    }
    double t = sub_dn(s_hat, eta_times(n_terms));
    if (t < 0.0) {
        t = 0.0;
    }
    // The literal form is sqrt_dn(max(0, s -dn N eta) /dn (1 +up Gamma(N))). When the max is 0 the
    // down-rounded quotient is pred(0) = -eta and the square root would be NaN (an invalid reading
    // for every residual with s_hat <= N eta); the quotient is clamped at 0 as well. A strict
    // strengthening of nothing: 0 <= ||x||^2 / (1 + gamma_N) holds, so the bound stays valid.
    double q = div_dn(t, add_up(1.0, gamma_up(n_terms)));
    if (q < 0.0) {
        q = 0.0;
    }
    return sqrt_dn(q);
}

double sum_squares(const double *x, Index n, Index stride) noexcept {
    double s = 0.0;
    for (Index i = 0; i < n; ++i) {
        const double v = x[i * stride];
        s += v * v;
    }
    return s;
}

double nrm2_hi(const double *x, Index n, Index stride) noexcept {
    return nrm2_hi_from_sumsq(sum_squares(x, n, stride), n);
}

double nrm2_lo(const double *x, Index n, Index stride) noexcept {
    return nrm2_lo_from_sumsq(sum_squares(x, n, stride), n);
}

double sum_abs_hi(const double *x, Index n, Index stride) noexcept {
    double s = 0.0;
    for (Index i = 0; i < n; ++i) {
        s += std::fabs(x[i * stride]);
    }
    return mul_up(s, add_up(1.0, gamma_up(n)));
}

} // namespace hven::detail::cert

// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

#pragma once

#include <cstddef>
#include <cstdint>

/// @file
/// @brief The shared floating-point layer of the certified active-set kernel's certificate modules
/// (design rev8, section 5.0): the run-time FP-environment guard, outward-rounded scalar
/// operations, the constant Gamma(k), and the bulk-kernel error bounds BK-DOT / BK-ABS / BK-NRM.
///
/// Every function here is defined in a strict-FP translation unit (src/qp/kernel/fp_outward.cpp,
/// compiled -fno-fast-math -ffp-contract=off like exact_sum.cpp) and is correct only under
/// round-to-nearest-even with gradual underflow: call it inside an FpEnvGuard scope. The
/// certificate modules' public entry points construct the guard themselves.
///
/// Notation (design 5.0): u = 2^-53 (unit roundoff), eta = 2^-1074 (the smallest subnormal).
/// succ/pred move one double up/down on the bit pattern; up(x) = succ(fl(x)), dn(x) = pred(fl(x)).
/// Claim OUT: under round-to-nearest, for one operation whose rounded result is not NaN,
/// dn(a o b) <= a o b <= up(a o b) in the reals, subnormal and overflowing results included.

namespace hven::detail::cert {

using Index = std::ptrdiff_t;

/// Unit roundoff of binary64, u = 2^-53.
inline constexpr double kUnitRoundoff = 0x1p-53;
/// The smallest positive subnormal, eta = 2^-1074 (the absolute underflow unit of the bounds).
inline constexpr double kEtaSubnormal = 0x1p-1074;
/// Largest dimension or term count a certificate accepts (design 5.0: Gamma(k) for k <= 2^26).
inline constexpr Index kMaxCertTerms = Index{1} << 26;

/// RAII guard for the floating-point control state a certificate needs (design 5.0 FP-ENV 2):
/// saves the control register, sets round-to-nearest-even, clears flush-to-zero and
/// denormals-are-zero (x86-64: MXCSR bits 15 and 6; AArch64: FPCR bit 24, plus the FEAT_AFP bits
/// FIZ and AH), and restores the saved state on destruction. Where no implementation exists
/// (supported() == false) the guard does nothing and every certificate reports invalid.
class FpEnvGuard {
  public:
    FpEnvGuard() noexcept;
    ~FpEnvGuard();
    FpEnvGuard(const FpEnvGuard &) = delete;
    FpEnvGuard &operator=(const FpEnvGuard &) = delete;
    FpEnvGuard(FpEnvGuard &&) = delete;
    FpEnvGuard &operator=(FpEnvGuard &&) = delete;

    /// True iff this build carries a guard implementation for its target.
    [[nodiscard]] static bool supported() noexcept;

  private:
    std::uint64_t saved_ = 0;
};

/// Next double above v on the bit pattern: succ(+inf) = +inf, succ(-0) = succ(+0) = eta,
/// succ(-DBL_MAX) ... succ(-eta) = -0. NaN stays NaN.
[[nodiscard]] double succ(double v) noexcept;
/// Next double below v: pred(+inf) = DBL_MAX, pred(+0) = pred(-0) = -eta, pred(-inf) = -inf.
[[nodiscard]] double pred(double v) noexcept;

/// Outward-rounded operations: the `_up` form is >= the exact result, the `_dn` form <= it.
[[nodiscard]] double add_up(double a, double b) noexcept;
[[nodiscard]] double add_dn(double a, double b) noexcept;
[[nodiscard]] double sub_up(double a, double b) noexcept;
[[nodiscard]] double sub_dn(double a, double b) noexcept;
[[nodiscard]] double mul_up(double a, double b) noexcept;
[[nodiscard]] double mul_dn(double a, double b) noexcept;
[[nodiscard]] double div_up(double a, double b) noexcept;
[[nodiscard]] double div_dn(double a, double b) noexcept;
[[nodiscard]] double sqrt_up(double a) noexcept;
[[nodiscard]] double sqrt_dn(double a) noexcept;

/// Gamma(k) = (k u) /up (1 -dn k u) >= gamma_k = k u / (1 - k u), for 0 <= k <= kMaxCertTerms;
/// NaN outside that range (so every bound built on it becomes invalid).
[[nodiscard]] double gamma_up(Index k) noexcept;

/// k * eta, exact for 0 <= k < 2^53.
[[nodiscard]] double eta_times(Index k) noexcept;

/// BK-DOT: with P_hi >= |x|^T |y| over N terms, |fl(x^T y) - x^T y| <= E_dot(N, P_hi)
/// = (Gamma(N) *up P_hi) +up N eta.
[[nodiscard]] double e_dot(Index n_terms, double p_hi) noexcept;

/// BK-NRM from a computed sum of squares s_hat = fl(sum x_i^2) over N terms:
/// nrm2_hi = sqrt_up((s_hat +up N eta) /up (1 -dn Gamma(N))) >= ||x||_2;
/// nrm2_lo = sqrt_dn(max(0, s_hat -dn N eta) /dn (1 +up Gamma(N))) <= ||x||_2.
/// s_hat = +inf gives nrm2_hi = +inf, nrm2_lo = 0. The quotient under nrm2_lo's root is clamped at
/// 0 (the design's literal form takes sqrt_dn(pred(0)) = NaN whenever s_hat <= N eta).
[[nodiscard]] double nrm2_hi_from_sumsq(double s_hat, Index n_terms) noexcept;
[[nodiscard]] double nrm2_lo_from_sumsq(double s_hat, Index n_terms) noexcept;

/// Plain (round-to-nearest) sum of squares of n strided entries (the s_hat of BK-NRM).
[[nodiscard]] double sum_squares(const double *x, Index n, Index stride) noexcept;
/// nrm2_hi / nrm2_lo of n strided entries (BK-NRM).
[[nodiscard]] double nrm2_hi(const double *x, Index n, Index stride) noexcept;
[[nodiscard]] double nrm2_lo(const double *x, Index n, Index stride) noexcept;
/// BK-ABS: sum_hi(|x|) = fl(sum |x_i|) *up (1 +up Gamma(N)) >= sum |x_i|.
[[nodiscard]] double sum_abs_hi(const double *x, Index n, Index stride) noexcept;

} // namespace hven::detail::cert

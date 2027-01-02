// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

#pragma once

#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <vector>

/// @file
/// @brief Exactly-evaluated sums of binary64 products: ExactSum (a nonoverlapping expansion) and
/// ExactAccumulator (an integer long accumulator, below).
///
/// Used where a certificate needs the SIGN of a coefficient that rounding may have cancelled to
/// zero (the Farkas verifier's w_j = sum_i a_ij y_i on a column with an unbounded side). Each
/// product a*y enters as two terms by an error-free transformation (p = fl(a y), err = fma(a, y,
/// -p)); every term enters the expansion by Shewchuk's grow-expansion with TwoSum (Knuth). The
/// expansion is the exact real sum: it is zero iff every kept component is zero, and its sign is
/// the sign of the last (largest-magnitude) component.
///
/// The transformations are error-free only under strict IEEE arithmetic -- no reassociation, no
/// contraction -- so the implementing TU is compiled `-fno-fast-math -ffp-contract=off` (see
/// src/CMakeLists.txt) and carries `float_control(precise, on)` pragmas of its own.
///
/// Exactness is REFUSED (sign() == kRefused, and stays refused) when any input or partial sum is
/// non-finite, or when a nonzero product is smaller in magnitude than 2^-960 (the error term of a
/// TwoProduct is not representable near underflow). A refusal means "not decided"; callers fall
/// back to their conservative rule.

namespace hven::detail {

enum class ExactSign { kNegative, kZero, kPositive, kRefused };

class ExactSum {
  public:
    /// Smallest product magnitude for which TwoProduct is error-free (2^-960).
    static constexpr double kMinProduct = 0x1p-960;

    /// Adds the exact product a*y. A zero factor adds nothing.
    void add_product(double a, double y);
    /// Adds the double v exactly.
    void add(double v);
    /// Clears the sum and any refusal.
    void clear();

    [[nodiscard]] bool refused() const noexcept { return refused_; }
    [[nodiscard]] ExactSign sign() const noexcept;
    /// Number of kept components (diagnostic; 0 for an exactly-zero sum).
    [[nodiscard]] std::size_t components() const noexcept { return comp_.size(); }

  private:
    std::vector<double> comp_; ///< nonoverlapping, increasing magnitude, no zeros
    bool refused_ = false;
};

/// @brief An exact sum of signed products of one to three binary64 values, in INTEGER arithmetic.
///
/// A fixed-point long accumulator (Kulisch): every finite double is m * 2^e with an integer
/// m < 2^53 and e >= -1074, read from its bits, so a product of up to three of them is an integer
/// below 2^159 times 2^e with e >= -3222, placed exactly into base-2^32 digits spanning
/// [2^-3232, 2^3296). No floating-point operation touches a value, so neither underflow (subnormal
/// or flushed products), cancellation, nor the FP mode (fast-math, contraction, flush-to-zero,
/// denormals-are-zero) changes the result, and there is no refusal range near underflow (ExactSum's
/// 2^-960). Exactness is refused only for a non-finite factor (or a
/// factor count outside 1..3). Up to 2^30 products between
/// normalizations (done automatically), any number in total below 2^60.
///
/// Used by the exact Farkas verifier (detail::cert::verify_farkas_exact, called by
/// QpEngine::farkas_certifies), where the certificate value min_box (A'y)'x - y'b is a sum of
/// triple products a_ij y_j c_i and pairs y_j b_j.
class ExactAccumulator {
  public:
    /// Adds (or with @p negate subtracts) the exact product of 1..3 @p factors. A zero factor adds
    /// nothing; a non-finite one, or a factor count outside 1..3, refuses the sum (sign() ==
    /// kRefused until clear()).
    void add_product(std::initializer_list<double> factors, bool negate = false);
    /// Clears the sum and any refusal (O(digits touched)).
    void clear();
    /// The exact sign of the sum; kRefused after a non-finite factor.
    [[nodiscard]] ExactSign sign();
    /// The exact sum correctly rounded to binary64: to nearest, ties to even, rounded ONCE from the
    /// integer digits with a sticky bit, subnormal results included (the quantum is then 2^-1074);
    /// a sum past the largest double reads +-inf; NaN after a refusal. Used where a certificate
    /// needs the SIZE of a residual whose terms cancel past double precision (the terminal
    /// certificate's exact stationarity reading). With @p shift <= 0 the same of the sum times
    /// 2^shift: two sums past the largest double are compared at the same shift (-3000 brings any
    /// sum below it).
    [[nodiscard]] double value(int shift = 0);

  private:
    static constexpr int kMinExp = -3232; ///< weight of digit 0 (a multiple of 32, <= -3222)
    static constexpr int kDigits = 204;   ///< 2^-3232 .. 2^3296: 2^3072 per term, 2^60 terms
    static constexpr int kNormalizeEvery = 1 << 30;
    void normalize();
    std::array<std::int64_t, kDigits> d_{}; ///< value = sum d_[k] 2^(32 k + kMinExp)
    int lo_ = kDigits;                      ///< lowest digit touched
    int hi_ = -1;                           ///< highest digit touched
    int pending_ = 0;                       ///< products since the last normalize()
    bool refused_ = false;
};

/// Makes @p sum the exact inner product of the first @p n entries of @p a and @p b.
inline void set_inner_product(ExactAccumulator &sum, const double *a, const double *b,
                              std::ptrdiff_t n) {
    sum.clear();
    for (std::ptrdiff_t i = 0; i < n; ++i) {
        sum.add_product({a[i], b[i]});
    }
}

/// The outcome of exact_parts().
enum class ExactPartsResult {
    kExact,   ///< the parts add up to the sum exactly
    kShort,   ///< a nonzero remainder is at most 2^-1075 and rounds to 0
    kRefused, ///< a value is not finite
};

/// Writes the exact sum of @p sum as doubles whose exact sum is that value: value(), subtracted
/// from @p sum, again, until the sum is zero. @p parts is cleared first. Returns kRefused when a
/// value is not finite, kShort when a nonzero remainder rounds to 0 (it is at most 2^-1075, and
/// @p parts holds the rest), and kExact otherwise.
[[nodiscard]] ExactPartsResult exact_parts(ExactAccumulator &sum, std::vector<double> &parts);

} // namespace hven::detail

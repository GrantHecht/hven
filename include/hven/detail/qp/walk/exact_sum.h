// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

#pragma once

#include <cstddef>
#include <vector>

/// @file
/// @brief An exactly-evaluated sum of binary64 products, kept as a nonoverlapping expansion.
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

} // namespace hven::detail

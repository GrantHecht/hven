// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

#pragma once

#include <cmath>
#include <limits>

#include <hven/detail/qp/kernel/fp_outward.h>

/// @file
/// @brief A 2-norm rounded up while its numbers are still coming. For strict-FP translation units
/// only, under FpEnvGuard.

#if defined(__clang__)
#pragma float_control(precise, on)
#pragma clang fp contract(off)
#pragma clang fp reassociate(off)
#endif

namespace hven::detail::cert {

/// v 2^k rounded up. The power is never a number of its own: it can be infinite.
inline double ldexp_up(double v, int k) { return succ(std::ldexp(v, k)); }

/// An upper bound of the 2-norm of numbers that come one by one, given as magnitudes. Every
/// operation is rounded up, and the exponent of the largest one so far is kept beside the sum, so
/// that neither a square nor the sum leaves the range before the norm does.
class RunningNorm {
  public:
    RunningNorm() = default;
    /// Goes on from what sum() and exponent() returned.
    RunningNorm(double sum, int exponent) : sum_(sum), exponent_(exponent) {}
    [[nodiscard]] double sum() const { return sum_; }
    [[nodiscard]] int exponent() const { return exponent_; }

    void add(double v) {
        if (!(v >= 0.0) || !std::isfinite(v)) {
            sum_ = std::numeric_limits<double>::infinity();
            return;
        }
        if (v == 0.0) { // seen here: a sum that is rounded up does not stay 0
            return;
        }
        const int e = std::ilogb(v);
        if (sum_ == 0.0) {
            exponent_ = e;
        } else if (e > exponent_) {
            sum_ = ldexp_up(sum_, 2 * (exponent_ - e));
            exponent_ = e;
        }
        const double w = ldexp_up(v, -exponent_);
        sum_ = add_up(sum_, mul_up(w, w));
    }
    [[nodiscard]] double value() const {
        return sum_ == 0.0 ? 0.0 : ldexp_up(sqrt_up(sum_), exponent_);
    }

  private:
    double sum_ = 0.0; // of the squares, times 2^(-2 exponent_)
    int exponent_ = 0;
};

} // namespace hven::detail::cert

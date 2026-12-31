// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

#pragma once

// exact_data.h -- random and constructed test data that are the same in every build with
// HVEN_FP_MODE=STRICT. The ordinary flags leave the compiler free to fuse a product with a sum, so
// that the same generator gives different problems in two builds. Here a number that has to be
// rounded is formed exactly, in integers, and rounded once. With SAFER_FAST the compiler may also
// regroup what the generators add by themselves and ignore the sign of a zero: nothing is promised.
//
// In a generator: draw one number per statement (the order within an expression is the
// compiler's), use whole numbers and powers of two where they do, and form everything else here.

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <random>
#include <vector>

#include <hven/detail/qp/walk/exact_sum.h>

namespace hven::exact_data {

/// An exact sum of products, and the doubles next to it.
class Sum {
  public:
    Sum &add(double a, double b = 1.0, double c = 1.0) {
        sum_.add_product({a, b, c});
        return *this;
    }
    Sum &add_dot(const std::vector<double> &a, const std::vector<double> &b) {
        for (std::size_t k = 0; k < a.size(); ++k) {
            sum_.add_product({a[k], b[k]});
        }
        return *this;
    }
    int sign() {
        const detail::ExactSign s = sum_.sign();
        return s == detail::ExactSign::kPositive ? 1 : s == detail::ExactSign::kNegative ? -1 : 0;
    }
    double nearest() { return sum_.value(); }
    bool exact() { return rest() == 0; }
    double up() {
        return rest() > 0 ? std::nextafter(nearest(), std::numeric_limits<double>::infinity())
                          : nearest();
    }
    double down() {
        return rest() < 0 ? std::nextafter(nearest(), -std::numeric_limits<double>::infinity())
                          : nearest();
    }

  private:
    // The sign of what nearest() leaves out.
    int rest() {
        const double v = nearest();
        sum_.add_product({v}, true);
        const int s = sign();
        sum_.add_product({v});
        return s;
    }
    detail::ExactAccumulator sum_;
};

/// A multiple of 2^-51 in [low, high), which are whole numbers or halves between -4 and 4. For
/// std::uniform_real_distribution, whose arithmetic belongs to the library and to the flags.
inline double between(std::mt19937_64 &gen, double low, double high) {
    const auto first = static_cast<std::int64_t>(std::ldexp(low, 51));
    const auto end = static_cast<std::int64_t>(std::ldexp(high, 51));
    const auto step = static_cast<std::int64_t>(gen() % static_cast<std::uint64_t>(end - first));
    return std::ldexp(static_cast<double>(first + step), -51);
}

} // namespace hven::exact_data

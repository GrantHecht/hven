// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

#pragma once

// A saddle that double precision does not see, at ordinary numbers. The rows are
//   x_0 + r_0 w = 0,   x_i - 3 x_(i-1) + r_i w = 0,
// so that along w each x_i is z_i w with z_i = 3 z_(i-1) - r_i: a rounding of z_0 is 3^i times as
// large in z_i. The r_i are such that every z_i is in [-1, 1], an integer times 2^-60. No pivot of
// the basis is small, nor is an entry of its factors large, but its condition is about 3^rows.
// The Hessian has two entries, H(w, x_last) = +-1 and H(w, w), and along w the curvature is -fall.

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <random>
#include <vector>

namespace hven::kernel_test {

struct UnstableChain {
    using Dense = std::vector<std::vector<double>>;
    /// Variable `rows` is w.
    UnstableChain(std::size_t rows, unsigned seed, double sign, double fall)
        : a(rows, std::vector<double>(rows + 1)), h(rows + 1, std::vector<double>(rows + 1)) {
        std::mt19937_64 draw(seed);
        std::int64_t z = 0; // times 2^-60, as all integers here
        for (std::size_t i = 0; i < rows; ++i) {
            const std::int64_t next = static_cast<std::int64_t>(draw() >> 3) - (1LL << 60);
            // Down to 53 bits, and the first one so small that its last bit is 2^-60.
            const std::int64_t r =
                i == 0 ? static_cast<std::int64_t>(draw() >> 12) | 1 : (3 * z - next) / 512 * 512;
            z = 3 * z - r;
            a[i][i] = 1.0;
            a[i][rows] = std::ldexp(static_cast<double>(r), -60);
            if (i > 0) {
                a[i][i - 1] = -3.0;
            }
        }
        h[rows][rows - 1] = h[rows - 1][rows] = sign;
        h[rows][rows] = -2.0 * sign * std::ldexp(static_cast<double>(z), -60) - fall;
    }
    Dense a;
    Dense h;
};

} // namespace hven::kernel_test

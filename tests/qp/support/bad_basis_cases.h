// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// min -w with x, y, p basic and w released: three equality rows of which two are nearly the same.
//   (a)  7x - 5y + 5p - 5w = 0,   7x - (5 - 2^-38) y + (5 - 2^-38) p - 5w = 0,   p - rate w = 0
//   (b)  14x + 6y - 6p - 8w = 0,  14x + (6 + 2^-36) y - (6 + 2^-36) p - 8w = 0,  p - rate w = 0
// Along w, exactly: y = p = rate w and x = 5/7 w or 4/7 w. The upper bound 1 of y is the only side
// besides y >= 0 and the rows, so that the problem is bounded unless the rate is 0.

#pragma once

#include <algorithm>
#include <array>
#include <cstddef>
#include <vector>

namespace hven::kernel_test {

struct BadBasisCase {
    bool first; // (a), else (b)
    double rate;
    std::array<std::size_t, 3> row_order;    // position k holds this row
    std::array<std::size_t, 3> column_order; // position k holds this one of x, y, p; w is last
    std::vector<std::vector<double>> rows;   // in these orders
    std::size_t y;                           // the position of y
};

// Both, with the rates 2^-44, 2^-60 and 0, in all 36 orders of the rows and of x, y, p.
inline std::vector<BadBasisCase> bad_basis_cases() {
    std::vector<BadBasisCase> out;
    for (const bool first : {true, false}) {
        for (const double rate : {0x1p-44, 0x1p-60, 0.0}) {
            const double s = first ? -(5.0 - 0x1p-38) : 6.0 + 0x1p-36;
            const std::vector<std::vector<double>> rows =
                first ? std::vector<std::vector<double>>{{7.0, -5.0, 5.0, -5.0},
                                                         {7.0, s, -s, -5.0},
                                                         {0.0, 0.0, 1.0, -rate}}
                      : std::vector<std::vector<double>>{
                            {14.0, 6.0, -6.0, -8.0}, {14.0, s, -s, -8.0}, {0.0, 0.0, 1.0, -rate}};
            std::array<std::size_t, 3> r{0, 1, 2};
            do {
                std::array<std::size_t, 3> c{0, 1, 2};
                do {
                    BadBasisCase one{first, rate, r, c, {}, 0};
                    for (const std::size_t i : r) {
                        one.rows.push_back(
                            {rows[i][c[0]], rows[i][c[1]], rows[i][c[2]], rows[i][3]});
                    }
                    one.y = static_cast<std::size_t>(std::find(c.begin(), c.end(), 1U) - c.begin());
                    out.push_back(one);
                } while (std::next_permutation(c.begin(), c.end()));
            } while (std::next_permutation(r.begin(), r.end()));
        }
    }
    return out;
}

} // namespace hven::kernel_test

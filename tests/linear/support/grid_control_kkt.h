// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

#pragma once

#include <vector>

#include <Eigen/SparseCore>

#include <hven/core/types.h>

namespace hven::test {

// The KKT matrix of a made-up control problem on an m x m grid, upper triangle: states y and
// controls u under -Laplace y = u, in the order y, u, multipliers.
inline SpMatRM grid_control_kkt(Index m) {
    const Index cells = m * m;
    std::vector<Eigen::Triplet<double>> t;
    for (Index c = 0; c < cells; ++c) {
        const Index i = c % m;
        const Index j = c / m;
        const Index row = 2 * cells + c;
        t.emplace_back(c, c, 1.0 + 0.1 * static_cast<double>((7 * i + 3 * j) % 5));
        t.emplace_back(cells + c, cells + c, 0.01 * static_cast<double>(1 + (i + 2 * j) % 3));
        t.emplace_back(row, row, 0.0);
        t.emplace_back(c, row, 4.0);
        if (i > 0) {
            t.emplace_back(c - 1, row, -1.0);
        }
        if (i + 1 < m) {
            t.emplace_back(c + 1, row, -1.0);
        }
        if (j > 0) {
            t.emplace_back(c - m, row, -1.0);
        }
        if (j + 1 < m) {
            t.emplace_back(c + m, row, -1.0);
        }
        t.emplace_back(cells + c, row, -1.0);
    }
    SpMatRM K(3 * cells, 3 * cells);
    K.setFromTriplets(t.begin(), t.end());
    K.makeCompressed();
    return K;
}

} // namespace hven::test

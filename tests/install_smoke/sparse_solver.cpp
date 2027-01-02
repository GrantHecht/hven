// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// The installed package links working copies of metis-nd and ssids-cpp (HVEN_WITH_SPRAL). No hven
// call reaches them yet, so this file calls them itself: METIS orders a sparse symmetric
// indefinite system, SSIDS factorizes it on two threads and solves it.
//
// The matrix is a 30 by 30 grid with -1 between neighbours and a diagonal of +4.5 and -4.5 in
// turn. It is strictly diagonally dominant, so it is nonsingular and has as many negative
// eigenvalues as negative diagonal entries.

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <vector>

#include <metis_nd.h>
#include <ssids/ssids.hpp>

bool hven_smoke_sparse_solver() {
    constexpr int side = 30;
    constexpr int n = side * side;
    const auto diagonal = [](int row) { return (row % 2 == 0) ? 4.5 : -4.5; };

    std::vector<std::int64_t> col_start{0};
    std::vector<int> row_index;
    std::vector<double> values;
    std::vector<std::int32_t> xadj{0};
    std::vector<std::int32_t> adjncy;
    for (int i = 0; i < n; ++i) {
        row_index.push_back(i);
        values.push_back(diagonal(i));
        const int column = i % side;
        const int neighbours[4] = {column > 0 ? i - 1 : -1, column < side - 1 ? i + 1 : -1,
                                   i - side, i + side < n ? i + side : -1};
        for (const int j : neighbours) {
            if (j < 0) {
                continue;
            }
            adjncy.push_back(j);
            if (j > i) {
                row_index.push_back(j);
                values.push_back(-1.0);
            }
        }
        col_start.push_back(static_cast<std::int64_t>(row_index.size()));
        xadj.push_back(static_cast<std::int32_t>(adjncy.size()));
    }

    std::int32_t order = n;
    std::vector<std::int32_t> perm(n);
    std::vector<std::int32_t> position(n);
    const int metis_status = metis_nd_NodeND(&order, xadj.data(), adjncy.data(), nullptr, nullptr,
                                             perm.data(), position.data());
    if (metis_status != METIS_ND_OK) {
        std::printf("install smoke: METIS returned %d\n", metis_status);
        return false;
    }

    // b = A * 1, so the solution is a vector of ones.
    std::vector<double> x(n, 0.0);
    for (int j = 0; j < n; ++j) {
        for (std::int64_t k = col_start[static_cast<std::size_t>(j)];
             k < col_start[static_cast<std::size_t>(j) + 1]; ++k) {
            const auto entry = static_cast<std::size_t>(k);
            const int i = row_index[entry];
            x[static_cast<std::size_t>(i)] += values[entry];
            if (i != j) {
                x[static_cast<std::size_t>(j)] += values[entry];
            }
        }
    }

    ssids::Solver solver;
    ssids::AnalyseOptions analyse;
    analyse.num_threads = 2;
    ssids::FactorizeOptions factorize;
    factorize.num_threads = 2;
    ssids::Status status = solver.analyse(n, col_start, row_index, position, analyse);
    if (status == ssids::Status::kOk) {
        status = solver.factorize(values, factorize);
    }
    if (status == ssids::Status::kOk) {
        status = solver.solve(x);
    }
    if (status != ssids::Status::kOk) {
        std::printf("install smoke: SSIDS: %s (%s)\n", ssids::describe(status), solver.message());
        return false;
    }

    double error = 0.0;
    for (const double v : x) {
        error = std::fmax(error, std::fabs(v - 1.0));
    }
    const int negative = solver.factor_statistics().negative;
    if (!(error < 1e-10) || negative != n / 2) {
        std::printf("install smoke: SSIDS: error %g, %d negative eigenvalues (expected %d)\n",
                    error, negative, n / 2);
        return false;
    }
    std::printf("install smoke: METIS and SSIDS solved a system of order %d\n", n);
    return true;
}

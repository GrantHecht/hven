// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

#pragma once

// Problems and exact checks shared by the basis factorization's ordinary and seam tests.

#include <cstddef>
#include <cstdint>
#include <random>
#include <span>
#include <vector>

#include <hven/detail/qp/kernel/basis_factor.h>

#include "qp/support/cert_exact_oracle.h"

namespace hven::basis_test {

using detail::basis::Index;

// A constraint matrix with its storage, built from dense rows; zeros are not stored.
struct Problem {
    Index m = 0;
    Index n = 0;
    std::vector<Index> start{0};
    std::vector<Index> row;
    std::vector<double> value;

    static Problem from_rows(const std::vector<std::vector<double>> &rows) {
        Problem p;
        p.m = static_cast<Index>(rows.size());
        p.n = rows.empty() ? 0 : static_cast<Index>(rows.front().size());
        for (Index j = 0; j < p.n; ++j) {
            for (Index i = 0; i < p.m; ++i) {
                const double v = rows[static_cast<std::size_t>(i)][static_cast<std::size_t>(j)];
                if (v != 0.0) {
                    p.row.push_back(i);
                    p.value.push_back(v);
                }
            }
            p.start.push_back(static_cast<Index>(p.row.size()));
        }
        return p;
    }

    detail::basis::MatrixView view() const { return {m, n, start, row, value}; }
    Index slack(Index i) const { return n + i; }

    // B, column-major, for the given labels.
    std::vector<double> basis(std::span<const Index> labels) const {
        std::vector<double> b(static_cast<std::size_t>(m * m), 0.0);
        for (std::size_t k = 0; k < labels.size(); ++k) {
            const std::size_t base = k * static_cast<std::size_t>(m);
            if (labels[k] >= n) {
                b[base + static_cast<std::size_t>(labels[k] - n)] = -1.0;
                continue;
            }
            const auto j = static_cast<std::size_t>(labels[k]);
            for (Index t = start[j]; t < start[j + 1]; ++t) {
                b[base + static_cast<std::size_t>(row[static_cast<std::size_t>(t)])] =
                    value[static_cast<std::size_t>(t)];
            }
        }
        return b;
    }
};

// The recomputation's data with its storage: zero costs and right-hand side by default.
struct Data {
    std::vector<double> rhs;
    std::vector<double> cost;
    explicit Data(const Problem &p)
        : rhs(static_cast<std::size_t>(p.m), 0.0), cost(static_cast<std::size_t>(p.m + p.n), 0.0) {}
    detail::basis::Recomputation view() const { return {rhs, cost}; }
};

// The raw output of std::mt19937_64 (specified exactly by the standard, unlike the
// distributions). One draw per call; callers make one call per full expression.
class Draw {
  public:
    explicit Draw(std::uint64_t seed) : gen_(seed) {}
    Index below(Index bound) {
        return static_cast<Index>(gen_() % static_cast<std::uint64_t>(bound));
    }

  private:
    std::mt19937_64 gen_;
};

// Small integer entries: sparse, bounded by 4, exact in double.
inline Problem random_problem(Draw &draw, Index m, Index n, Index density_percent) {
    std::vector<std::vector<double>> rows(static_cast<std::size_t>(m),
                                          std::vector<double>(static_cast<std::size_t>(n), 0.0));
    for (auto &r : rows) {
        for (double &v : r) {
            const Index roll = draw.below(100);
            const Index entry = draw.below(9);
            v = roll < density_percent ? static_cast<double>(entry - 4) : 0.0;
        }
    }
    return Problem::from_rows(rows);
}

// sigma_min(B) >= sigma, decided exactly.
inline bool sigma_min_at_least(const std::vector<double> &b, Index m, double sigma) {
    const auto n = static_cast<std::size_t>(m);
    return cert_oracle::gram_minus_sigma2_psd(b, n, n, sigma);
}

} // namespace hven::basis_test

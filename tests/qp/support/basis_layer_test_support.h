// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

#pragma once

// A problem with its box and iterate, shared by the basis layer's ordinary and seam tests.

#include <cmath>
#include <cstddef>
#include <limits>
#include <utility>
#include <vector>

#include <gtest/gtest.h>

#include <hven/detail/qp/kernel/basis_layer.h>

#include "qp/support/basis_test_support.h"

namespace hven::basis_test {

// Every label in [-10, 10]; x, targets and costs zero.
struct Scene {
    Problem p;
    std::vector<double> lower;
    std::vector<double> upper;
    std::vector<double> x;
    std::vector<double> target;
    std::vector<double> cost;

    explicit Scene(Problem problem)
        : p(std::move(problem)), lower(static_cast<std::size_t>(p.m + p.n), -10.0),
          upper(static_cast<std::size_t>(p.m + p.n), 10.0), x(static_cast<std::size_t>(p.n), 0.0),
          target(static_cast<std::size_t>(p.m), 0.0),
          cost(static_cast<std::size_t>(p.m + p.n), 0.0) {}

    void fix(Index label, double value) {
        lower[static_cast<std::size_t>(label)] = value;
        upper[static_cast<std::size_t>(label)] = value;
    }
    void free(Index label) {
        lower[static_cast<std::size_t>(label)] = -std::numeric_limits<double>::infinity();
        upper[static_cast<std::size_t>(label)] = std::numeric_limits<double>::infinity();
    }
    bool fixed(Index label) const {
        return lower[static_cast<std::size_t>(label)] == upper[static_cast<std::size_t>(label)];
    }
    detail::basis::LabelBox box() const { return {lower, upper}; }
    detail::basis::KernelPoint point() const { return {x, target, cost}; }
};

// Leaves the layer with the condition reading of a repaired, well-conditioned basis, which the next
// start compares its own with.
inline void start_with_a_repair(detail::basis::BasisLayer &layer) {
    using detail::basis::LabelState;
    const Scene t(Problem::from_rows({{1.0, 2.0}, {1.0, 2.0}}));
    const std::vector<LabelState> seed{LabelState::kBasic, LabelState::kBasic,
                                       LabelState::kNonbasic, LabelState::kNonbasic};
    ASSERT_EQ(layer.start(t.p.view(), t.box(), seed, t.point()).event,
              detail::basis::LayerEvent::kRepaired);
}

// The factors are those of the labelled basis: B y = b for b = B e reproduces e = (1, 2, ...).
inline void check_solve(const Scene &t, detail::basis::BasisLayer &layer) {
    ASSERT_TRUE(layer.factor().usable());
    const auto m = static_cast<std::size_t>(t.p.m);
    const std::vector<double> b = t.p.basis(layer.labels());
    std::vector<double> rhs(m, 0.0);
    for (std::size_t k = 0; k < m; ++k) {
        for (std::size_t i = 0; i < m; ++i) {
            rhs[i] += b[k * m + i] * static_cast<double>(k + 1);
        }
    }
    std::vector<double> y(m, 0.0);
    // The solve needs neither the point nor a refactorization.
    const auto out = layer.solve(t.point(), rhs, y);
    ASSERT_EQ(out.event, detail::basis::LayerEvent::kDone);
    const std::vector<double> now = t.p.basis(layer.labels());
    double scale = 1.0;
    for (const double v : y) {
        scale = std::fmax(scale, std::fabs(v));
    }
    for (std::size_t i = 0; i < m; ++i) {
        double r = rhs[i];
        for (std::size_t k = 0; k < m; ++k) {
            r -= now[k * m + i] * y[k];
        }
        EXPECT_NEAR(r, 0.0, 1e-8 * scale) << "row " << i;
    }
}

} // namespace hven::basis_test

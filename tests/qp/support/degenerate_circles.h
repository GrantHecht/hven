// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

#pragma once

// degenerate_circles.h -- linear problems on which the QP kernel, without its ledger of releases,
// goes round in a circle of six bases of one vertex. Every step has the length 0. Computed in exact
// fractions; in doubles the ties have to fall the same way, which the tests show with the ledger
// switched off. The largest price makes the choice: with the default rule there is no circle.

#include <array>
#include <cstddef>
#include <utility>
#include <vector>

#include <hven/detail/qp/kernel/optimality_phase.h>

#include "qp/support/kernel_test_support.h"

namespace hven::kernel_test {

struct LabelledProblem {
    Qp q;
    std::vector<detail::kernel::Index> basic; // the other labels are at their lower side
    detail::kernel::KernelOptions options;

    LabelledProblem(Qp problem, std::vector<detail::kernel::Index> labels)
        : q(std::move(problem)), basic(std::move(labels)) {
        options.price_rule = detail::kernel::PriceRule::kLargestPrice;
        options.max_iterations = 500;
    }
    [[nodiscard]] detail::kernel::KernelStart start() const {
        using namespace detail::kernel;
        KernelStart s;
        s.kind = StartKind::kWarm;
        const std::size_t labels = q.lower.size() + q.row_lower.size();
        s.labels.state.assign(labels, LabelState::kNonbasic);
        s.labels.side.assign(labels, NonbasicSide::kLower);
        for (const Index l : basic) {
            s.labels.state[static_cast<std::size_t>(l)] = LabelState::kBasic;
        }
        return s;
    }
    [[nodiscard]] detail::kernel::KernelResult solve() const {
        return detail::kernel::minimize(q.input(), start(), options);
    }
};

// Entering and leaving from the start, with x1 the first variable: (x3, x5), (x4, x6), (x1, x3),
// (x2, x4), (x5, x1), (x6, x2), and again. With x3 passed over in the second lap x1 enters, and the
// solve goes on to the minimizer (1/2, 0, 1/2, 0).
struct DegenerateCircle : LabelledProblem {
    DegenerateCircle()
        : LabelledProblem(Qp{{{-3.0, 28.0, 2.0, -28.0, 1.0, 0.0},
                              {-0.25, 2.0, 0.25, -3.0, 0.0, 1.0},
                              {1.0, 1.0, 1.0, 1.0, 0.0, 0.0}},
                             {{0.0, 0.0}, {0.0, 0.0}, {-kInf, 1.0}},
                             std::vector<Qp::Sides>(6, {0.0, kInf})},
                          {4, 5, 8}) {
        q.cost = {-2.0, 29.0, -3.25, 31.0, 0.0, 0.0};
    }
};

// The same circle in phase 1: the cost of DegenerateCircle is a row with an upper side, which the
// start misses. In the second lap x1 enters and leads on: x1 = x3 = 1/2 reaches -21/8, the least
// the row can have, so that at -4 no point meets it.
struct CircleOfPhaseOne : LabelledProblem {
    explicit CircleOfPhaseOne(double side)
        : LabelledProblem(Qp{{{-3.0, 28.0, 2.0, -28.0, 1.0, 0.0},
                              {-0.25, 2.0, 0.25, -3.0, 0.0, 1.0},
                              {1.0, 1.0, 1.0, 1.0, 0.0, 0.0},
                              {-2.0, 29.0, -3.25, 31.0, 0.0, 0.0}},
                             {{0.0, 0.0}, {0.0, 0.0}, {-kInf, 1.0}, {-kInf, side}},
                             std::vector<Qp::Sides>(6, {0.0, kInf})},
                          {4, 5, 8, 9}) {}
    [[nodiscard]] detail::kernel::KernelResult solve() const {
        return detail::kernel::find_feasible_point(q.input(), start(), options);
    }
};

// Beale's problem with the coefficient of one slack changed from 2 to 129/64, with which no
// rounding breaks a tie. (x3, x1), (x4, x2), (x5, x3), (x6, x4), (x1, x5), (x2, x6): then every
// label that could be released has been released in the same place. The minimizer is
// (1/25, 0, 1, 0) with -1/20.
struct CircleWithoutAWayOn : LabelledProblem {
    static inline const std::array<std::vector<detail::kernel::Index>, 2> kStarts{
        std::vector<detail::kernel::Index>{0, 1, 6}, std::vector<detail::kernel::Index>{1, 5, 6}};
    explicit CircleWithoutAWayOn(const std::vector<detail::kernel::Index> &labels)
        : LabelledProblem(Qp{{{0.25, -60.0, -1.0 / 25.0, 9.0, 1.0, 0.0, 0.0},
                              {0.5, -90.0, -1.0 / 50.0, 3.0, 0.0, 129.0 / 64.0, 0.0},
                              {0.0, 0.0, 1.0, 0.0, 0.0, 0.0, 1.0}},
                             {{0.0, 0.0}, {0.0, 0.0}, {1.0, 1.0}},
                             std::vector<Qp::Sides>(7, {0.0, kInf})},
                          labels) {
        q.cost = {-0.75, 150.0, -1.0 / 50.0, 6.0, 0.0, 0.0, 0.0};
    }
};

} // namespace hven::kernel_test

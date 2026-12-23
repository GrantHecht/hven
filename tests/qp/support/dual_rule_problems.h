// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

#pragma once

// Small problems for the rules by column (dual_limits.h): H from its lower triangle, a start with
// every label at its lower side, and a solve with both tolerances 1e-9. Convexity is declared, so
// that the end does not hang on what is known of the basis.

#include <utility>
#include <vector>

#include <hven/detail/qp/kernel/optimality_phase.h>

#include "qp/support/kernel_test_support.h"

namespace hven::dual_rule_test {

inline constexpr double kTol = 1e-9;

struct Entry {
    int row;
    int column;
    double value;
};
struct Hessian {
    Hessian(int n, const std::vector<Entry> &lower) {
        for (int i = 0; i < n; ++i) {
            for (int j = 0; j < n; ++j) {
                for (const Entry &e : lower) {
                    if ((e.row == i && e.column == j) || (e.row == j && e.column == i)) {
                        inner.push_back(j);
                        values.push_back(e.value);
                    }
                }
            }
            outer.push_back(static_cast<detail::cert::Index>(values.size()));
        }
    }
    [[nodiscard]] detail::cert::SymCsrView view() const {
        return {static_cast<detail::cert::Index>(outer.size()) - 1, outer.data(), inner.data(),
                values.data()};
    }
    std::vector<detail::cert::Index> outer{0};
    std::vector<detail::cert::Index> inner;
    std::vector<double> values;
};

inline detail::kernel::KernelStart from(std::vector<detail::kernel::LabelState> states,
                                        std::vector<double> x) {
    detail::kernel::KernelStart start;
    start.kind = detail::kernel::StartKind::kWarm;
    start.labels.side.assign(states.size(), detail::kernel::NonbasicSide::kLower);
    start.labels.state = std::move(states);
    start.x = std::move(x);
    return start;
}

inline detail::kernel::KernelResult
solve(const kernel_test::Qp &q, const Hessian &h, const detail::kernel::KernelStart &start = {},
      detail::cert::DualRule rule = detail::cert::DualRule::kOwnGradient) {
    detail::kernel::KernelInput in = q.input();
    in.hessian = h.view();
    in.convex_declared = true;
    in.optimality_tolerance = kTol;
    in.feasibility_tolerance = kTol;
    detail::kernel::KernelOptions options;
    options.dual_rule = rule;
    return minimize(in, start, options);
}

} // namespace hven::dual_rule_test

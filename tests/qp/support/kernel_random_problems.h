// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

#pragma once

// kernel_random_problems.h -- the random problems near the limits of the tests of an end point.
// Shared by FeasibilityKernel.RandomProblemsNearTheLimit and the comparison program
// tests/qp/kernel_dump/kernel_dump.cpp, so that both solve the same problems. The problems are the
// same in every build with HVEN_FP_MODE=STRICT: each rounded number is formed exactly and rounded
// once (exact_data.h).

#include <cmath>
#include <cstddef>
#include <utility>
#include <vector>

#include <hven/detail/qp/kernel/feasibility_kernel.h>

#include "qp/support/basis_test_support.h"
#include "qp/support/exact_data.h"
#include "qp/support/kernel_test_support.h"

namespace hven::kernel_test {

inline constexpr int kLimitFamilies = 4;
inline constexpr int kLimitProblems = 12000;
inline constexpr int kLimitSeed = 20261222;

struct LimitProblem {
    int family;
    Index m;
    Index n;
    double feasibility_tolerance;
    double trust_radius;
    std::vector<Qp::Sides> sides; ///< of the rows
    std::vector<double> inside;   ///< the point the problem was built around
    Qp q;
    detail::kernel::KernelStart start;

    /// Refers to this object.
    [[nodiscard]] detail::kernel::KernelInput input() const {
        detail::kernel::KernelInput in = q.input();
        in.feasibility_tolerance = feasibility_tolerance;
        in.trust_radius = trust_radius;
        return in;
    }
};

// Points of size up to 2^30, coefficients down to 1e-11, rows in units from 1e-3 to 1e3 and sides
// a few tolerances from the activity at a point: a point that phase 1 accepts often fails the test
// of the end, so corrections, releases and returns are made. Four families: rows with one finite
// side or two equal ones; also rows with two different finite sides; also crossed pairs of bounds
// and sides; all of it, with a trust region.
//
// Problem c = 0, 1, ... of the stream that starts at Draw(kLimitSeed); call it in this order.
inline LimitProblem next_limit_problem(basis_test::Draw &draw, int c) {
    using detail::basis::LabelState;
    using detail::basis::NonbasicSide;
    using detail::kernel::StartKind;
    using exact_data::Sum;
    // Factors that fill the significand.
    constexpr double kPlace = 1.0 / 1025.0;
    constexpr double kGap = 1.0 / 1100.0;
    constexpr double kFourth = 1.0 / 4.1;
    constexpr double kThird = 1.0 / 3.0;
    const int family = c % kLimitFamilies;
    const double ftol = draw.below(2) == 0 ? 1e-9 : 1e-6;
    const Index m = 2 + draw.below(3);
    const Index n = 2 + draw.below(4);
    const auto entry = [&](double factor) {
        const Index roll = draw.below(100);
        const Index v = draw.below(9);
        const double size = roll < 45 ? 1.0 : roll < 60 ? 1e-11 : roll < 70 ? 5e-7 : 0.0;
        return Sum().add(static_cast<double>(v - 4), size, factor).nearest();
    };
    std::vector<Qp::Sides> box;
    std::vector<double> inside;
    for (Index j = 0; j < n; ++j) {
        const Index exponent = draw.below(4);
        const Index place = draw.below(1025);
        const Index gap = draw.below(1025);
        const double width = std::ldexp(1.0, static_cast<int>(10 * exponent));
        const double at = Sum().add(width, static_cast<double>(place), kPlace).nearest();
        inside.push_back(at);
        if (family >= 2 && draw.below(4) == 0 && at < 4.0) {
            box.push_back({Sum().add(at).add(ftol, static_cast<double>(gap), kGap).nearest(), at});
        } else {
            box.push_back({0.0, width});
        }
    }
    std::vector<std::vector<double>> rows;
    std::vector<Qp::Sides> sides;
    for (Index i = 0; i < m; ++i) {
        const Index unit = draw.below(4);
        const double factor = unit == 0 ? 1.0 : unit == 1 ? 1e-3 : unit == 2 ? 0.3 : 1e3;
        std::vector<double> row;
        for (Index j = 0; j < n; ++j) {
            row.push_back(entry(factor));
        }
        const double activity = Sum().add_dot(row, inside).nearest();
        const Index kind = draw.below(4);
        const Index first = draw.below(9);
        const Index second = draw.below(9);
        // One problem in eight can miss a side by far more than the margin of a proof.
        const double near =
            Sum().add(ftol, static_cast<double>(first - 2), c % 32 < 4 ? 1e4 : 1.0).nearest();
        const double far = Sum().add(factor, static_cast<double>(1 + second)).nearest();
        if (kind == 0) {
            sides.push_back({activity, activity});
        } else if (kind == 1) {
            sides.push_back({Sum().add(activity).add(-near).nearest(), kInf});
        } else if (kind == 2) {
            sides.push_back({-kInf, Sum().add(activity).add(near).nearest()});
        } else if (family == 0) {
            sides.push_back({activity, kInf});
        } else if (family >= 2 && second < 5) {
            sides.push_back(
                {Sum().add(activity).add(ftol, static_cast<double>(second), kFourth).nearest(),
                 activity});
        } else if (first % 2 == 0) {
            sides.push_back({Sum().add(activity).add(-std::abs(near)).nearest(),
                             Sum().add(activity).add(far).nearest()});
        } else {
            sides.push_back({Sum().add(activity).add(-far).nearest(),
                             Sum().add(activity).add(std::abs(near)).nearest()});
        }
        rows.push_back(std::move(row));
    }
    const Index radius = draw.below(4);
    const double trust_radius = family == 3 && radius != 0
                                    ? std::ldexp(kThird, static_cast<int>(10 * radius))
                                    : detail::kernel::KernelInput{}.trust_radius;
    detail::kernel::KernelStart start;
    start.kind = draw.below(2) == 0 ? StartKind::kCold : StartKind::kSeeded;
    for (Index l = 0; l < n + m; ++l) {
        const Index state = draw.below(3);
        const Index side = draw.below(2);
        start.labels.state.push_back(state == 0 ? LabelState::kNonbasic : LabelState::kSuperbasic);
        start.labels.side.push_back(side == 0 ? NonbasicSide::kLower : NonbasicSide::kUpper);
    }
    if (draw.below(2) == 0) {
        start.x = inside;
    }
    Qp q(rows, sides, box);
    return {family,
            m,
            n,
            ftol,
            trust_radius,
            std::move(sides),
            std::move(inside),
            std::move(q),
            std::move(start)};
}

} // namespace hven::kernel_test

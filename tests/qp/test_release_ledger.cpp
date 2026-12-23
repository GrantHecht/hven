// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// Solves that would go round in a circle: a label is released, gains nothing and is released again
// in the same place. Every circle was worked out by hand before the first run.

#include <cstddef>
#include <vector>

#include <gtest/gtest.h>

#include <hven/detail/qp/kernel/optimality_phase.h>

#include "qp/support/kernel_test_support.h"

namespace {

using namespace hven::detail::kernel;
using hven::kernel_test::accepts;
using hven::kernel_test::kInf;
using hven::kernel_test::Qp;
namespace hc = hven::detail::cert;
using Point = std::vector<double>;

constexpr Qp::Sides kFree{-kInf, kInf};
constexpr Qp::Sides kUnit{0.0, 1.0};
constexpr double kEps = 1e-9; // both tolerances of the caller

// x0^2 / 2 + 3 x0 x1 + 5 x1^2 over the first two of n variables: with x0 at its minimizer the
// curvature along x1 is 10 - 9.
struct CoupledPair {
    explicit CoupledPair(int n) : outer(static_cast<std::size_t>(n) + 1, 4) {
        outer[0] = 0;
        outer[1] = 2;
    }
    [[nodiscard]] hc::SymCsrView view() const {
        return {static_cast<hc::Index>(outer.size()) - 1, outer.data(), inner.data(),
                values.data()};
    }
    std::vector<hc::Index> outer;
    std::vector<hc::Index> inner{0, 1, 0, 1};
    Point values{1.0, 3.0, 3.0, 10.0};
};

// From 0. With `basic`: these labels are basic, every other one is at its lower side.
KernelResult solve(const Qp &q, const hc::SymCsrView &h, const KernelOptions &options = {},
                   const std::vector<Index> &basic = {}) {
    KernelInput in = q.input();
    in.hessian = h;
    in.optimality_tolerance = kEps;
    in.feasibility_tolerance = kEps;
    KernelStart start;
    if (!basic.empty()) {
        start.kind = StartKind::kWarm;
        const std::size_t labels = q.lower.size() + q.row_lower.size();
        start.labels.state.assign(labels, LabelState::kNonbasic);
        start.labels.side.assign(labels, NonbasicSide::kLower);
        for (const Index l : basic) {
            start.labels.state[static_cast<std::size_t>(l)] = LabelState::kBasic;
        }
    }
    const KernelResult r = minimize(in, start, options);
    EXPECT_TRUE(accepts(in, r.x));
    return r;
}

// The limit of a multiplier is 10 kEps. That of the free x0 is -9 kEps, so x0 makes no step, and
// that of x1, -15 kEps, is beyond the limit. But where x0 is at its minimizer, 9 kEps, the
// multiplier of x1 is -15 kEps + 3 * 9 kEps > 0. So the direction of x1 conjugate to x0 leads
// uphill off its bound, the turned one ends there, and x1 is released again.
TEST(TurnedRelease, IsCounted) {
    Qp q{{}, {}, {kFree, kUnit}};
    q.cost = {-9.0 * kEps, -15.0 * kEps};
    const KernelResult r = solve(q, CoupledPair(2).view());
    EXPECT_EQ(r.status, KernelStatus::kIterationLimit);
    EXPECT_GT(r.optimality.releases_turned, 400);
    EXPECT_EQ(r.optimality.turned_run_max, r.optimality.releases_turned);
    EXPECT_EQ(r.counters.zero_step_run_max, r.optimality.releases_turned);
}

// The same pair, a million times larger beside a cost of 1e8, and x1 is free with a row in the
// place of its bounds. Every step is of positive length, because the tolerance of the row expands.
TEST(TurnedRelease, IsCountedWithoutAStepOfLengthZero) {
    Qp q{{{0.0, 1.0, 0.0}}, {kUnit}, {kFree, kFree, {1.0, 1.0}}};
    q.cost = {-0.9, -1.5, 1e8};
    const KernelResult r = solve(q, CoupledPair(3).view());
    EXPECT_EQ(r.status, KernelStatus::kIterationLimit);
    EXPECT_GT(r.optimality.releases_turned, 400);
    EXPECT_EQ(r.optimality.turned_run_max, r.optimality.releases_turned);
    EXPECT_EQ(r.counters.zero_steps, 0);
}

// min -x0 with x0 - x1 + x2 = 0 from 0, x2 basic: x2 is on its bound and stops x0 at once, which
// takes its place in the basis. Then x1 lets both go to 1. A step of length 0, and no direction
// turned.
TEST(TurnedRelease, AStepOfLengthZeroIsNone) {
    Qp q{{{1.0, -1.0, 1.0}}, {{0.0, 0.0}}, {kUnit, kUnit, kUnit}};
    q.cost = {-1.0, 0.0, 0.0};
    const KernelResult r = solve(q, {}, {}, {2});
    EXPECT_EQ(r.status, KernelStatus::kOptimal);
    EXPECT_EQ(r.x, (Point{1.0, 1.0, 0.0}));
    EXPECT_EQ(r.counters.zero_steps, 1);
    EXPECT_EQ(r.optimality.releases_turned, 0);
    EXPECT_EQ(r.optimality.turned_run_max, 0);
}

} // namespace

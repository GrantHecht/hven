// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// A label is put back because its direction leads uphill off its side, and the Newton step that it
// has asked for cannot be made, or no such step is asked for. No input is known for which the first
// happens. Scripted through OptimalityPhaseSeam.

#include <cmath>
#include <cstddef>
#include <span>
#include <vector>

#include <gtest/gtest.h>

#include <hven/detail/qp/kernel/optimality_phase.h>
#include <hven/detail/qp/kernel/optimality_phase_seam.h>

#include "qp/support/kernel_test_support.h"

namespace {

using namespace hven::detail::kernel;
using hven::kernel_test::kInf;
using hven::kernel_test::Qp;
using Phase = hven::detail::testing::OptimalityPhaseSeam;
namespace hc = hven::detail::cert;
using Point = std::vector<double>;

constexpr double kEps = 1e-9; // both tolerances of the caller

// a x0^2 / 2 + b x0 x1 + c x1^2 / 2 with these bounds of x1; x0 is free. From 0.
struct Pair {
    double a;
    double b;
    double c;
    Point cost;
    Qp::Sides x1{0.0, 1.0};
};

class AskedNewtonStep : public ::testing::Test {
  protected:
    void SetUp() override { Phase::reset(); }
    void TearDown() override { Phase::reset(); }
    static KernelResult solve(const Pair &p, const KernelOptions &options = {}) {
        const Qp q{{}, {}, {{-kInf, kInf}, p.x1}};
        KernelInput in = q.input();
        in.cost = p.cost;
        const std::vector<hc::Index> outer{0, 2, 4};
        const std::vector<hc::Index> inner{0, 1, 0, 1};
        const Point values{p.a, p.b, p.b, p.c};
        in.hessian = {2, outer.data(), inner.data(), values.data()};
        in.optimality_tolerance = kEps;
        in.feasibility_tolerance = kEps;
        return minimize(in, {}, options);
    }
    // The first asked step finds its factor or bound gone, and it cannot be formed again.
    static void take_away(bool factor) {
        if (factor) {
            Phase::loses = [n = 0](bool asked) mutable { return asked && ++n == 1; };
        } else {
            Phase::is_late = [n = 0]() mutable { return ++n == 1; };
        }
        Phase::without_matrix = [n = 0]() mutable { return ++n == 2; }; // 1 was for the release
    }
    static void expect_the_step_after_all(const KernelResult &r) {
        EXPECT_EQ(r.status, KernelStatus::kOptimal) << to_string(r.reason);
        EXPECT_NEAR(r.x[0], 9.0 * kEps, 1e-22);
        EXPECT_EQ(r.x[1], 0.0);
        EXPECT_EQ(r.reduced.stops_no_factor, 0);
        EXPECT_EQ(r.reduced.stops_newton, 0);
        EXPECT_EQ(r.reduced.stationary_kept, 0);
    }
    const Pair coupled_{1.0, 3.0, 10.0, {-9.0 * kEps, -15.0 * kEps}}; // test_release_ledger.cpp
};

TEST_F(AskedNewtonStep, WithoutAFactorDoesNotEndTheSolve) {
    take_away(true);
    const KernelResult r = solve(coupled_);
    expect_the_step_after_all(r);
    EXPECT_EQ(r.optimality.releases_turned, 2);
}

TEST_F(AskedNewtonStep, WithoutABoundDoesNotEndTheSolve) {
    take_away(false);
    const KernelResult r = solve(coupled_);
    expect_the_step_after_all(r);
    EXPECT_EQ(r.optimality.releases_turned, 2);
}

// The multiplier of x0 is within the limit 1e-8, but its curvature is so small that the slope along
// the Newton step, 8.1e-7 in units of the objective, is not. If the descent has no certificate, the
// step is given up as one that gains nothing.
TEST_F(AskedNewtonStep, WithoutDescentDoesNotEndTheSolve) {
    bool refusing = true;
    Phase::refuses_descent = [&](bool) { return refusing; };
    Phase::on_change = [&](hc::ObjectiveChange &c, hc::Index) {
        c.falls = c.falls && !refusing;
        refusing = false;
    };
    const KernelResult r = solve({1e-10, 1.0, 0.0, {-9.0 * kEps, -1.0}});
    EXPECT_FALSE(refusing);
    EXPECT_EQ(r.reduced.stops_no_descent, 0);
    EXPECT_EQ(r.reduced.stationary_kept, 1);
    EXPECT_EQ(r.optimality.releases_turned, 2);
    EXPECT_EQ(r.status, KernelStatus::kOptimal) << to_string(r.reason);
    EXPECT_NEAR(r.x[0], 90.0, 1e-10);
}

// y is basic and on its bound, and no column can replace it. The seam gives it a rate towards the
// bound, too small for a pivot and larger than noise: the step has the length 0 and its side cannot
// be added.
TEST_F(AskedNewtonStep, BeforeASideThatCannotBeAddedDoesNotEndTheSolve) {
    Qp q{{{0.0, 0.0, 1.0}}, {{0.0, 0.0}}, {{-kInf, kInf}, {0.0, 1.0}, {0.0, 5.0}}};
    q.cost = {-9.0 * kEps, -15.0 * kEps, 0.0};
    KernelInput in = q.input();
    const std::vector<hc::Index> outer{0, 2, 4, 4};
    const std::vector<hc::Index> inner{0, 1, 0, 1};
    const Point values{1.0, 3.0, 3.0, 10.0};
    in.hessian = {3, outer.data(), inner.data(), values.data()};
    in.optimality_tolerance = kEps;
    in.feasibility_tolerance = kEps;
    KernelStart start;
    start.kind = StartKind::kWarm;
    start.labels.state = {LabelState::kSuperbasic, LabelState::kNonbasic, LabelState::kBasic,
                          LabelState::kNonbasic};
    start.labels.side.assign(4, NonbasicSide::kLower);
    int calls = 0;
    Phase::on_rates = [&](std::span<double> rate) {
        if (++calls == 1) {
            rate[2] = -1e-12 * std::abs(rate[0]);
        }
    };
    const KernelResult r = minimize(in, start, {});
    EXPECT_GE(calls, 2);
    EXPECT_EQ(r.status, KernelStatus::kOptimal) << to_string(r.reason);
    EXPECT_NEAR(r.x[0], 9.0 * kEps, 1e-22);
    EXPECT_EQ(r.x[1], 0.0);
    EXPECT_EQ(r.reduced.stationary_kept, 1);
    EXPECT_EQ(r.optimality.releases_turned, 2);
}

TEST_F(AskedNewtonStep, ToAnEndPointThatFailsDoesNotEndTheSolve) {
    int calls = 0;
    Phase::refuses_end_point = [&] { return ++calls == 1; };
    const KernelResult r = solve(coupled_);
    EXPECT_GE(calls, 2);
    EXPECT_EQ(r.status, KernelStatus::kOptimal) << to_string(r.reason);
    EXPECT_NEAR(r.x[0], 9.0 * kEps, 1e-22);
    EXPECT_EQ(r.x[1], 0.0);
    EXPECT_EQ(r.reduced.stationary_kept, 1);
    EXPECT_EQ(r.optimality.releases_turned, 2);
}

// The direction of x1 is handed on the wrong way round once. The multiplier of x0 is 0, so that
// there is no step to ask for.
TEST_F(AskedNewtonStep, IsNotMadeWhereEveryMultiplierIsZero) {
    Phase::on_direction = [n = 0](std::span<double> d, bool) mutable {
        if (++n == 1) {
            for (double &v : d) {
                v = -v;
            }
        }
    };
    const KernelResult r = solve({1.0, 0.0, 1.0, {0.0, -1.0}});
    EXPECT_EQ(r.status, KernelStatus::kOptimal) << to_string(r.reason);
    EXPECT_EQ(r.x, (Point{0.0, 1.0}));
    EXPECT_EQ(r.optimality.releases_turned, 1);
    EXPECT_EQ(r.reduced.newton_directions, 0);
}

// A held label is on no side, so that the turned direction is as good as the other one and nothing
// is put back. Here every direction is handed on the wrong way round. The factor has room for x0
// alone, and x1 moves from 0 to 1 and is held again.
TEST_F(AskedNewtonStep, IsNotAskedForByAHeldLabel) {
    Phase::on_direction = [](std::span<double> d, bool) {
        for (double &v : d) {
            v = -v;
        }
    };
    KernelOptions options;
    options.superbasic_limit = 1;
    const KernelResult r = solve({2.0, 0.0, 1.0, {0.0, -1.0}, {-kInf, kInf}}, options);
    EXPECT_EQ(r.x, (Point{0.0, 1.0}));
    EXPECT_EQ(r.status, KernelStatus::kOptimal) << to_string(r.reason);
    EXPECT_EQ(r.labels.state[1], LabelState::kTemporary);
    EXPECT_EQ(r.optimality.released_held, 1);
    EXPECT_EQ(r.optimality.steps, 1);
    EXPECT_EQ(r.optimality.releases_turned, 0);
    EXPECT_EQ(r.optimality.releases_undone, 0);
}

} // namespace

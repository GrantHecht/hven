// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// How large a multiplier of the wrong sign may be: what each phase of the QP kernel works to, and
// what the tests of a finished point accept. Every number that is compared was worked out by hand.

#include <vector>

#include <gtest/gtest.h>

#include <hven/detail/qp/dual_factors.h>
#include <hven/detail/qp/kernel/optimality_phase.h>

#include "qp/support/kernel_test_support.h"

namespace {

using namespace hven::detail::kernel;
using hven::detail::cert::DualRule;
using hven::kernel_test::kInf;
using hven::kernel_test::Qp;
using Point = std::vector<double>;

constexpr double kTol = 1e-9; // the optimality tolerance of every problem here

// ---- what each phase works to ------------------------------------------------------------------

// x0 + a x1 >= 1 with x0 at most 1/2: only x1 can meet the row, and its reduced cost is a / 2, the
// entry of the scaled row. Phase 1 works to ten times the tolerance.
TEST(DualTolerance, PhaseOneWorksToTenTimesTheTolerance) {
    for (const bool enters : {false, true}) {
        SCOPED_TRACE(enters);
        const double a = enters ? 0x1p-25 : 0x1p-26; // a / 2: 1.5e-8 and 7.5e-9
        const Qp q({{1.0, a}}, {{1.0, kInf}}, {{0.0, 0.5}, {0.0, 0x1p30}});
        KernelInput in = q.input();
        in.optimality_tolerance = kTol;
        std::vector<double> left;
        KernelOptions options;
        options.trace = [&](const TraceEvent &e) {
            if (e.kind == TraceKind::kSubtolerance) {
                left.push_back(e.value);
            }
        };
        const KernelResult r = find_feasible_point(in, {}, options);
        EXPECT_EQ(r.status == KernelStatus::kFeasible, enters);
        EXPECT_EQ(left, enters ? std::vector<double>{} : std::vector<double>{-0x1p-27});
    }
}

// min c x on [-1, 1] from 1, where the multiplier is c and has the wrong sign.
TEST(DualTolerance, WithOneScaleTheSecondPhaseWorksToTenTimesTheTolerance) {
    for (const auto &[cost, released] : {std::pair{0x1p-27, false}, {0x1p-26, true}}) {
        SCOPED_TRACE(cost); // 7.5e-9 and 1.5e-8
        Qp q{{}, {}, {{-1.0, 1.0}}};
        q.cost = {cost};
        KernelInput in = q.input();
        in.optimality_tolerance = kTol;
        KernelStart start;
        start.kind = StartKind::kWarm;
        start.x = {1.0};
        start.labels.state = {LabelState::kNonbasic};
        start.labels.side = {NonbasicSide::kUpper};
        const KernelResult r = minimize(in, start);
        EXPECT_EQ(r.status, KernelStatus::kOptimal);
        EXPECT_EQ(r.x, Point{released ? -1.0 : 1.0});
        EXPECT_EQ(r.optimality.released, released ? 1 : 0);
    }
}

// ---- the tests of the finished point -----------------------------------------------------------

// min K b - d s with both in [0, 1], from 0. With one scale K hides that s should be 1, also if d
// is only five times what the column of s allows.
TEST(DualRules, ALargeCostElsewhereDoesNotMakeAPointOptimal) {
    Qp q{{}, {}, {{0.0, 1.0}, {0.0, 1.0}}};
    for (const double d : {1e-3, 5e-8}) {
        SCOPED_TRACE(d);
        q.cost = {1e12, -d};
        KernelInput in = q.input();
        in.optimality_tolerance = kTol;
        KernelOptions options;
        KernelResult r = minimize(in, {}, options);
        EXPECT_EQ(r.status, KernelStatus::kOptimal);
        EXPECT_EQ(r.x, (Point{0.0, 0.0}));
        options.dual_rule = DualRule::kOwnGradient;
        r = minimize(in, {}, options);
        EXPECT_EQ(r.status, KernelStatus::kInexact);
        EXPECT_EQ(r.x, (Point{0.0, 0.0}));
    }
}

} // namespace

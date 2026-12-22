// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// What phase 1 of the QP kernel proves infeasible, and what it leaves undecided.

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <vector>

#include <gtest/gtest.h>

#include <hven/detail/qp/kernel/feasibility_kernel.h>

#include "qp/support/kernel_random_problems.h"
#include "qp/support/kernel_test_support.h"

namespace {

using namespace hven::detail::kernel;
using hven::kernel_test::accepts;
using hven::kernel_test::end_defect;
using hven::kernel_test::kInf;
using hven::kernel_test::Qp;

KernelResult solve(const KernelInput &in, bool limit = true, const KernelStart &start = {}) {
    KernelOptions o;
    o.row_limit_margin = limit;
    KernelResult r = find_feasible_point(in, start, o);
    EXPECT_EQ(end_defect(in, r), "");
    EXPECT_LE(r.proofs.limit_margin, r.reason == KernelReason::kFarkasCertificate ? 1 : 0);
    return r;
}

void expect_undecided(const KernelResult &r) {
    EXPECT_EQ(r.status, KernelStatus::kNumericalError);
    EXPECT_EQ(r.reason, KernelReason::kInfeasibleUncertified);
}

// A proof on the caller's own sides, by a gap beyond the limits of the rows: without a step beyond
// the first optimum of phase 1.
void expect_proved(const Qp &q, const KernelResult &r) {
    ASSERT_EQ(r.status, KernelStatus::kInfeasible);
    EXPECT_EQ(r.reason, KernelReason::kFarkasCertificate);
    EXPECT_TRUE(q.proves_infeasible(r.multipliers, true));
    EXPECT_EQ(r.proofs.limit_margin, 1);
    EXPECT_EQ(r.row_sides.moved, 0);
    EXPECT_EQ(r.counters.clamped_points, 0);
}

// x <= side and x >= side + gap.
Qp gap_at(double side, double gap, Qp::Sides box) {
    return Qp({{1.0}, {1.0}}, {{-kInf, side}, {side + gap, kInf}}, {box});
}

// Rows and variables of size 1e9, and a contradiction of the same size. Phase 1 ends in a basis
// whose multipliers are about 1e6: ten weighted tolerances are more than the contradiction.
TEST(KernelProofs, LargeMultipliersDoNotHideALargeContradiction) {
    constexpr int kProblem = 6219;
    hven::basis_test::Draw draw(hven::kernel_test::kLimitSeed);
    for (int c = 0; c < kProblem; ++c) {
        (void)hven::kernel_test::next_limit_problem(draw, c);
    }
    const auto p = hven::kernel_test::next_limit_problem(draw, kProblem);
    expect_undecided(solve(p.input(), false, p.start));
    expect_proved(p.q.within(p.trust_radius), solve(p.input(), true, p.start));
}

TEST(KernelProofs, AGapBeyondTwoTolerancesIsAProof) {
    const Qp q = gap_at(0.0, 2.01e-9, {-1.0, 1.0});
    expect_proved(q, solve(q.input()));
    expect_undecided(solve(q.input(), false));
    expect_undecided(solve(gap_at(0.0, 1.99e-9, {-1.0, 1.0}).input()));
}

// Per unit of the weights the contradiction is 4.8e-7, the first margin 1e-2, the second 1.7e-9.
TEST(KernelProofs, TheSizeOfASideIsNoTolerance) {
    const Qp q = gap_at(0x1p20, 0x1p-20, {0.0, 0x1p21});
    expect_proved(q, solve(q.input()));
    expect_undecided(solve(q.input(), false));
}

// The contradiction, 1.86e-9 per unit, is more than the tolerance and less than what the row test
// allows for the rounding of the rows: a point passes.
TEST(KernelProofs, WhatRoundingExplainsIsNoContradiction) {
    const KernelResult r = solve(gap_at(0x1p22, 0x1p-28, {0.0, 0x1p23}).input());
    ASSERT_EQ(r.status, KernelStatus::kFeasible);
    EXPECT_EQ(r.x, (std::vector<double>{0x1p22 + 0x1p-30}));
    EXPECT_EQ(r.counters.rows_released, 1);
    EXPECT_EQ(r.row_sides.moved, 1);
    EXPECT_EQ(r.counters.clamped_points, 2);
}

// x0 and x1 free: the rounding of the rows has no bound in the box.
TEST(KernelProofs, WithFreeVariablesOnlyTheFirstMarginIsLeft) {
    const auto rows = [](double at_least) {
        return Qp({{1.0, 1.0}, {1.0, 1.0}}, {{-kInf, 0.0}, {at_least, kInf}},
                  {{-kInf, kInf}, {-kInf, kInf}});
    };
    const KernelResult near = solve(rows(2.01e-9).input());
    expect_undecided(near);
    EXPECT_EQ(near.row_sides.moved, 1);
    const Qp q = rows(1.0);
    const KernelResult far = solve(q.input());
    ASSERT_EQ(far.status, KernelStatus::kInfeasible);
    EXPECT_TRUE(q.proves_infeasible(far.multipliers, true));
    EXPECT_EQ(far.proofs.limit_margin, 0);
    // No point satisfies the rows within the tolerance, but this one passes the row test.
    EXPECT_TRUE(accepts(q.input(), {0x1p60, -0x1p60}));
}

// Rows whose own sides cross, and the caller's side counts.
TEST(KernelProofs, ACrossedRowIsReadAtTheCallersSides) {
    for (const double at_least : {1.7e-9, 2.1e-9}) {
        const Qp q({{1.0}, {1.0}}, {{0.0, -0.5e-9}, {at_least, kInf}}, {{-1.0, 1.0}});
        const KernelResult r = solve(q.input());
        expect_proved(q, r);
        EXPECT_EQ(r.counters.bounds_opened, 0);
    }
    const Qp q({{1.0, 1.0}}, {{1.5e-9, 0.0}}, {{2e-9, 1.0}, {0.0, 1.0}});
    expect_proved(q, solve(q.input()));
}

// A contradiction between two bounds and one row, by 1.2 tolerances and by 0.98.
TEST(KernelProofs, BoundsAgainstOneRow) {
    const auto apart = [](double gap) {
        return Qp({{1.0, -1.0}}, {{0.0, 0.0}}, {{-1.0, 0.0}, {gap, 1.0}});
    };
    expect_proved(apart(1.2e-9), solve(apart(1.2e-9).input()));
    expect_undecided(solve(apart(0.98e-9).input()));
}

// With the second margin verdicts are only won: every end is the same up to the first certificate
// it adds. Judged in exact arithmetic; no point accepted anywhere belongs to a problem proved
// infeasible by its limits.
TEST(KernelProofs, RandomProblemsNearTheLimit) {
    hven::basis_test::Draw draw(hven::kernel_test::kLimitSeed);
    int won = 0;
    for (int c = 0; c < 6000; ++c) {
        const auto p = hven::kernel_test::next_limit_problem(draw, c);
        const KernelInput in = p.input();
        const KernelResult without = solve(in, false, p.start);
        const KernelResult with = solve(in, true, p.start);
        if (with.proofs.limit_margin == 1) {
            ASSERT_TRUE(p.q.within(p.trust_radius).proves_infeasible(with.multipliers, true)) << c;
            ASSERT_NE(without.status, KernelStatus::kFeasible) << c;
            won += without.status == KernelStatus::kNumericalError ? 1 : 0;
        } else {
            ASSERT_EQ(with.status, without.status) << c;
            ASSERT_EQ(with.x, without.x) << c;
        }
    }
    EXPECT_GT(won, 5);
}

} // namespace

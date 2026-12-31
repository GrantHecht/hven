// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// What phase 1 of the QP kernel proves infeasible, and what it leaves undecided.

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <utility>
#include <vector>

#include <gtest/gtest.h>

#include <hven/detail/qp/kernel/feasibility_kernel.h>

#include "qp/support/derived_sides_oracle.h"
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
    o.derive_sides = false;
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
void expect_proved(const Qp &q, const KernelResult &r, double tolerance = 1e-9) {
    ASSERT_EQ(r.status, KernelStatus::kInfeasible);
    EXPECT_EQ(r.reason, KernelReason::kFarkasCertificate);
    EXPECT_TRUE(q.proves_infeasible(r.multipliers, tolerance));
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
    expect_proved(p.q.within(p.trust_radius), solve(p.input(), true, p.start),
                  p.feasibility_tolerance);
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
// for work allows for the rounding of the rows: a point passes that. No proof is made of the gap,
// and the point is not called feasible.
TEST(KernelProofs, WhatRoundingExplainsIsNoContradiction) {
    const KernelResult r = solve(gap_at(0x1p22, 0x1p-28, {0.0, 0x1p23}).input());
    ASSERT_EQ(r.status, KernelStatus::kNumericalError);
    EXPECT_EQ(r.reason, KernelReason::kFeasibilityUncertified) << to_string(r.reason);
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
    EXPECT_TRUE(q.proves_infeasible(far.multipliers));
    EXPECT_EQ(far.proofs.limit_margin, 0);
    // No point satisfies the rows within the tolerance, but this one passes the row test.
    EXPECT_TRUE(accepts(q.input(), {0x1p60, -0x1p60}));
}

// The check of these tests asks for as much as "infeasible" says: a gap beyond the weighted
// tolerances of the rows, here 2e-9, exactly.
TEST(KernelProofs, TheCheckAsksForMoreThanTheTolerancesOfTheRows) {
    const std::vector<double> y{1.0, -1.0};
    EXPECT_FALSE(gap_at(0.0, 1e-9, {-1.0, 1.0}).proves_infeasible(y));
    EXPECT_FALSE(gap_at(0.0, 2.0 * 1e-9, {-1.0, 1.0}).proves_infeasible(y));
    EXPECT_TRUE(gap_at(0.0, std::nextafter(2.0 * 1e-9, 1.0), {-1.0, 1.0}).proves_infeasible(y));
    EXPECT_FALSE(gap_at(0.0, 3e-9, {-1.0, 1.0}).proves_infeasible(y, 1e-6));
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

// A contradiction between two bounds and one row, by 1.2 tolerances and by 0.98. In the second case
// the point on both bounds is within the tolerance.
TEST(KernelProofs, BoundsAgainstOneRow) {
    const auto apart = [](double gap) {
        return Qp({{1.0, -1.0}}, {{0.0, 0.0}}, {{-1.0, 0.0}, {gap, 1.0}});
    };
    expect_proved(apart(1.2e-9), solve(apart(1.2e-9).input()));
    const KernelResult within = solve(apart(0.98e-9).input());
    EXPECT_EQ(within.status, KernelStatus::kFeasible);
    EXPECT_EQ(within.x, (std::vector<double>{0.0, 0.98e-9}));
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
            ASSERT_TRUE(p.q.within(p.trust_radius)
                            .proves_infeasible(with.multipliers, in.feasibility_tolerance))
                << c;
            ASSERT_NE(without.status, KernelStatus::kFeasible) << c;
            won += without.status == KernelStatus::kNumericalError ? 1 : 0;
        } else {
            ASSERT_EQ(with.status, without.status) << c;
            ASSERT_EQ(with.x, without.x) << c;
        }
    }
    EXPECT_GT(won, 5);
}

// ---- sides derived from the rows ----------------------------------------------------------------

struct Derived {
    KernelResult r;
    std::vector<double> lower; // the box of the second reading
    std::vector<double> upper;
    double tolerance = 0.0;
};

// `q` is the problem in the box that the certificates are read against.
Derived solve_derived(const Qp &q, const KernelInput &in, const KernelStart &start = {}) {
    Derived out;
    out.lower = q.lower;
    out.upper = q.upper;
    out.tolerance = in.feasibility_tolerance;
    KernelOptions o;
    o.derive_sides = true;
    std::vector<std::pair<TraceKind, Index>> told;
    o.trace = [&](const TraceEvent &e) {
        if (e.kind == TraceKind::kDerivedLower || e.kind == TraceKind::kDerivedUpper) {
            const std::pair<TraceKind, Index> side{e.kind, e.label};
            EXPECT_EQ(std::count(told.begin(), told.end(), side), 0) << "derived a second time";
            told.push_back(side);
        }
        if (e.kind == TraceKind::kDerivedLower) {
            out.lower[static_cast<std::size_t>(e.label)] = e.value;
        } else if (e.kind == TraceKind::kDerivedUpper) {
            out.upper[static_cast<std::size_t>(e.label)] = e.value;
        }
    };
    out.r = find_feasible_point(in, start, o);
    EXPECT_EQ(end_defect(in, out.r), "");
    const DerivedSideCounters &c = out.r.derived_sides;
    EXPECT_LE(c.second_calls, c.side_missing + c.limit_missing);
    EXPECT_EQ(c.derived, c.side_missing + c.limit_missing > 0 ? 1 : 0);
    EXPECT_LE(c.entries, 4 * static_cast<Index>(q.a.value.size()));
    EXPECT_EQ(c.refused_end, out.r.reason == KernelReason::kInfeasibleUncertified ? 1 : 0);
    EXPECT_LE(c.limit_absent, c.refused_end);
    EXPECT_EQ(c.open_variable >= 0, c.refused_end == 1 && c.side_missing > 0);
    if (c.certified == 0) {
        EXPECT_TRUE(out.r.status != KernelStatus::kInfeasible ||
                    out.r.reason != KernelReason::kFarkasCertificate ||
                    q.proves_infeasible(out.r.multipliers, out.tolerance));
    }
    return out;
}

// The two parts of a proof by the second reading, in exact arithmetic: each derived side follows
// from one row or a small block and the sides before it, and the multipliers prove that this box
// has no point.
bool proves(const Qp &q, const Derived &d) {
    hven::kernel_test::StoredRows rows;
    rows.lower = q.lower;
    rows.upper = q.upper;
    for (std::size_t i = 0; i < q.row_lower.size(); ++i) {
        std::vector<hven::kernel_test::StoredRows::Entry> entries;
        for (std::size_t j = 0; j < q.lower.size(); ++j) {
            for (Index t = q.a.start[j]; t < q.a.start[j + 1]; ++t) {
                if (static_cast<std::size_t>(q.a.row[static_cast<std::size_t>(t)]) == i) {
                    entries.push_back({j, q.a.value[static_cast<std::size_t>(t)]});
                }
            }
        }
        rows.row(q.row_lower[i], entries, q.row_upper[i]);
    }
    Qp box = q;
    box.lower = d.lower;
    box.upper = d.upper;
    return rows.follow(d.lower, d.upper, 4) && box.proves_infeasible(d.r.multipliers, d.tolerance);
}

void expect_proved_with(Index sides, const Qp &q, const Derived &d) {
    ASSERT_EQ(d.r.status, KernelStatus::kInfeasible);
    EXPECT_EQ(d.r.reason, KernelReason::kFarkasCertificate);
    EXPECT_EQ(d.r.derived_sides.sides, sides);
    EXPECT_EQ(d.r.derived_sides.second_calls, 1);
    EXPECT_EQ(d.r.derived_sides.certified, 1);
    EXPECT_EQ(d.r.proofs.limit_margin, 1);
    EXPECT_EQ(d.r.row_sides.moved, 0);
    EXPECT_TRUE(proves(q, d));
}

// x_k - factor x_{k-1} = 0 for k = 1..n with x_0 in [0, 1], and x_n >= last.
Qp chain(std::size_t n, double factor, double last, Qp::Sides others = {-kInf, kInf},
         const std::vector<std::size_t> &order = {}, double sign = 1.0) {
    std::vector<std::vector<double>> rows;
    std::vector<Qp::Sides> sides;
    for (std::size_t at = 0; at <= n; ++at) {
        const std::size_t k = order.empty() ? at : order[at];
        std::vector<double> row(n + 1, 0.0);
        if (k < n) {
            row[k] = -factor * sign;
        }
        row[k < n ? k + 1 : n] = sign;
        rows.push_back(row);
        sides.push_back(k < n ? Qp::Sides{0.0, 0.0}
                              : (sign > 0.0 ? Qp::Sides{last, kInf} : Qp::Sides{-kInf, -last}));
    }
    std::vector<Qp::Sides> box(n + 1, others);
    box[0] = {0.0, 1.0};
    return Qp(rows, sides, box);
}

TEST(KernelDerivedSides, AChainOfRows) {
    for (const double sign : {1.0, -1.0}) {
        const Qp q = chain(3, 0.1, 1.0, {-kInf, kInf}, {}, sign);
        const Derived d = solve_derived(q, q.input());
        expect_proved_with(6, q, d);
        EXPECT_EQ(d.r.derived_sides.side_missing, 1);
        EXPECT_EQ(d.r.derived_sides.entries, 26);
        EXPECT_NEAR(d.upper[2], 0.01 + 1.1e-9, 1e-14);
        EXPECT_NEAR(d.lower[3], 1.0 - 1e-9, 1e-14);
        // Without them there is no verdict.
        const KernelResult r = solve(q.input());
        expect_undecided(r);
        EXPECT_EQ(r.row_sides.moved, 1);
        EXPECT_EQ(r.derived_sides.side_missing, 0);
    }
}

// The needed sides exist, or the trust region is finite: nothing is derived.
TEST(KernelDerivedSides, NothingIsDerivedWhereNothingIsMissing) {
    const Qp q = chain(3, 0.1, 1.0, {0.0, kInf});
    const Derived d = solve_derived(q, q.input());
    EXPECT_EQ(d.r.status, KernelStatus::kInfeasible);
    EXPECT_EQ(d.r.derived_sides.derived, 0);
    const Qp open = chain(3, 0.1, 1.0);
    KernelInput in = open.input();
    in.trust_radius = 10.0;
    const Derived e = solve_derived(open.within(10.0), in);
    EXPECT_EQ(e.r.status, KernelStatus::kInfeasible);
    EXPECT_EQ(e.r.derived_sides.derived, 0);
}

// A trust region that ends at the size of an infinite bound or beyond it gives a variable no sides:
// a proof does not depend on whether the caller writes "infinite" or a number of that size.
TEST(KernelDerivedSides, AHugeTrustRegionGivesNoSides) {
    const Qp q = chain(3, 0.1, 1.0);
    for (const double radius : {1e20, 1e21, 1e30, kInf}) {
        SCOPED_TRACE(radius);
        KernelInput in = q.input();
        in.trust_radius = radius;
        const Derived d = solve_derived(q.within(radius), in);
        ASSERT_EQ(d.r.status, KernelStatus::kInfeasible);
        EXPECT_EQ(d.r.derived_sides.side_missing, 1);
        EXPECT_EQ(d.r.derived_sides.certified, 1);
        EXPECT_EQ(d.r.proofs.limit_margin, 1);
        EXPECT_NEAR(d.upper[2], 0.01 + 1.1e-9, 1e-14);
        // Of the box around it only the sides below that size count.
        Derived open = d;
        for (std::size_t j = 0; j < q.lower.size(); ++j) {
            open.lower[j] = d.lower[j] <= -in.infinite_bound ? -kInf : d.lower[j];
            open.upper[j] = d.upper[j] >= in.infinite_bound ? kInf : d.upper[j];
        }
        EXPECT_TRUE(proves(q, open));
    }
}

// The second reading refuses, and the solve goes on as without it.
TEST(KernelDerivedSides, ASmallContradictionIsLeftToTheMove) {
    const Qp q = chain(3, 0.1, 1e-3 + 1.5e-9);
    const Derived d = solve_derived(q, q.input());
    ASSERT_EQ(d.r.status, KernelStatus::kFeasible);
    EXPECT_NEAR(d.r.x[3], 1.0000005625e-3, 1e-15);
    EXPECT_EQ(d.r.row_sides.moved, 1);
    EXPECT_EQ(d.r.derived_sides.derived, 1);
    EXPECT_EQ(d.r.derived_sides.certified, 0);
    const KernelResult r = solve(q.input());
    EXPECT_EQ(r.x, d.r.x);
    EXPECT_EQ(r.iterations, d.r.iterations);
    EXPECT_EQ(r.labels.state, d.r.labels.state);
}

TEST(KernelDerivedSides, TheOrderOfTheRowsDoesNotMatterToAChain) {
    for (const std::vector<std::size_t> &order :
         {std::vector<std::size_t>{0, 1, 2, 3, 4, 5, 6, 7, 8}, {4, 3, 5, 2, 6, 1, 7, 0, 8}}) {
        const Qp q = chain(8, 0.7, 20.0, {-kInf, kInf}, order);
        const Derived d = solve_derived(q, q.input());
        expect_proved_with(16, q, d);
        EXPECT_EQ(d.r.derived_sides.entries, 66);
    }
}

// All needed sides exist, but a weighted row reaches a variable that lacks the other one: the
// second margin does not exist in the caller's box, and it does in the derived one.
TEST(KernelDerivedSides, ASideForTheSecondMarginOnly) {
    struct Case {
        Qp q;
        double tolerance;
        double upper;
        double accuracy;
        Index released;
    };
    const std::vector<Case> cases{
        {Qp({{1.0}, {1.0}}, {{-kInf, 0.0}, {2.01e-9, kInf}}, {{-1.0, kInf}}), 1e-9, 1e-9, 1e-20, 0},
        {Qp({{1.0, 3e-11}, {0.0, 1.0}}, {{0.0, 0.0}, {1e5, kInf}}, {{0.0, 1.0}, {0.0, kInf}}), 1e-6,
         33333.3, 0.1, 1},
        {Qp({{1.0, 3e-11, -5e-7}, {0.0, 1.0, 0.0}}, {{0.0, 0.0}, {1e5, kInf}},
            {{0.0, 1.0}, {0.0, kInf}, {0.0, 1.0}}),
         1e-6, 50000.0, 0.1, 1}};
    for (const Case &c : cases) {
        KernelInput in = c.q.input();
        in.feasibility_tolerance = c.tolerance;
        const Derived d = solve_derived(c.q, in);
        ASSERT_EQ(d.r.status, KernelStatus::kInfeasible);
        EXPECT_EQ(d.r.derived_sides.side_missing, 0);
        EXPECT_EQ(d.r.derived_sides.limit_missing, 1);
        EXPECT_EQ(d.r.derived_sides.second_calls, 1);
        EXPECT_EQ(d.r.derived_sides.certified, 1);
        EXPECT_EQ(d.r.derived_sides.sides, 1);
        EXPECT_EQ(d.r.proofs.limit_margin, 1);
        EXPECT_EQ(d.r.row_sides.moved, 0);
        EXPECT_EQ(d.r.counters.rows_released, c.released);
        EXPECT_NEAR(d.upper[c.q.upper.size() == 1 ? 0 : 1], c.upper, c.accuracy);
    }
}

// x0 - 3 x1 is 0 in the first row and at least 6e-7 / 0.7 in the second, but for the rounding of
// the coefficients, and x0 is free. The derived sides bound it by 3 * 2^30. The gap is more than
// ten weighted tolerances, so no point is within the tolerance. The limits of the row test are
// larger there: a point passes, the solve starts at it, and without the derived sides it ends there
// without a verdict.
TEST(KernelDerivedSides, AProofByTheDerivedSidesAndTheFirstMargin) {
    const Qp q({{0.1, -0.3}, {0.7, -2.1}}, {{0.0, 0.0}, {6e-7, kInf}},
               {{-kInf, kInf}, {0.0, 0x1p30}});
    KernelStart start;
    start.x = {3.0 * 0x1p30, 0x1p30};
    const KernelResult without = solve(q.input(), true, start);
    ASSERT_EQ(without.reason, KernelReason::kFeasibilityUncertified) << to_string(without.reason);
    EXPECT_EQ(without.rows_beyond_tol, 0);
    EXPECT_GT(without.row_violation_abs, 1e-9);
    const Derived d = solve_derived(q, q.input(), start);
    ASSERT_EQ(d.r.status, KernelStatus::kInfeasible);
    EXPECT_EQ(d.r.reason, KernelReason::kFarkasCertificate);
    EXPECT_EQ(d.r.derived_sides.certified, 1);
    EXPECT_EQ(d.r.proofs.limit_margin, 0);
    // The derived sides are part of the proof: the multipliers alone show nothing, not even that no
    // point meets the rows exactly.
    EXPECT_TRUE(proves(q, d));
    EXPECT_FALSE(q.proves_infeasible(d.r.multipliers, 0.0));
    // The point returned with the proof passes the row test.
    EXPECT_TRUE(accepts(q.input(), d.r.x, d.r.snapped, true));
    EXPECT_EQ(d.r.rows_beyond_tol, 0);
}

// Two rows in two free variables: no side follows, and no second reading is made.
TEST(KernelDerivedSides, NoSideFollows) {
    const Qp q({{1.0, 1.0}, {1.0, 1.0}}, {{-kInf, 0.0}, {2.01e-9, kInf}},
               {{-kInf, kInf}, {-kInf, kInf}});
    const Derived d = solve_derived(q, q.input());
    expect_undecided(d.r);
    EXPECT_EQ(d.r.derived_sides.side_missing, 0);
    EXPECT_GE(d.r.derived_sides.limit_missing, 1);
    EXPECT_EQ(d.r.derived_sides.derived, 1);
    EXPECT_EQ(d.r.derived_sides.sides, 0);
    EXPECT_EQ(d.r.derived_sides.second_calls, 0);
    EXPECT_EQ(d.r.derived_sides.limit_absent, 1);
}

// The same with a gap below twice the tolerance. No side of a variable would turn it into a proof,
// so the end does not blame a missing one.
TEST(KernelDerivedSides, AGapWithinTheTolerancesLacksNoSide) {
    const Qp q({{1.0, 1.0}, {1.0, 1.0}}, {{-kInf, 0.0}, {1.95e-9, kInf}},
               {{-kInf, kInf}, {-kInf, kInf}});
    const Derived d = solve_derived(q, q.input());
    expect_undecided(d.r);
    EXPECT_GE(d.r.derived_sides.limit_missing, 1);
    EXPECT_EQ(d.r.derived_sides.refused_end, 1);
    EXPECT_EQ(d.r.derived_sides.limit_absent, 0);
}

// The first reading suffices, with the first margin: nothing is derived, although a side follows.
TEST(KernelDerivedSides, ACertificateIsLeftAsItIs) {
    const Qp q({{1.0}, {1.0}}, {{-kInf, 0.0}, {1.0, kInf}}, {{-1.0, kInf}});
    const Derived d = solve_derived(q, q.input());
    EXPECT_EQ(d.r.status, KernelStatus::kInfeasible);
    EXPECT_EQ(d.r.derived_sides.derived, 0);
    EXPECT_EQ(d.r.proofs.limit_margin, 0);
}

// Three free variables that only the rounding of the coefficients makes contradictory: a needed
// side stays missing, and the refusal is right, for a point with a very large x_0 exists.
TEST(KernelDerivedSides, ANeededSideCanStayMissing) {
    const auto problem = [](double size) {
        return Qp({{-0.1, 1.0, 0.0}, {0.0, -0.3, 1.0}, {-0.03, 0.0, 1.0}},
                  {{0.0, 0.0}, {0.0, 0.0}, {1.0, kInf}},
                  {{-size, size}, {-kInf, kInf}, {-kInf, kInf}});
    };
    const Qp q = problem(kInf);
    const Derived d = solve_derived(q, q.input());
    expect_undecided(d.r);
    EXPECT_EQ(d.r.row_sides.moved, 1);
    EXPECT_GE(d.r.derived_sides.side_missing, 1);
    EXPECT_EQ(d.r.derived_sides.sides, 0);
    EXPECT_EQ(d.r.derived_sides.limit_absent, 0);
    EXPECT_EQ(d.r.derived_sides.open_variable, 0);
    const Qp bounded = problem(1e6);
    const Derived e = solve_derived(bounded, bounded.input());
    ASSERT_EQ(e.r.status, KernelStatus::kInfeasible);
    EXPECT_EQ(e.r.row_sides.moved, 0);
}

// z_0 in [0, 1], z_1 and z_2 free in two rows that determine them, and z_1 + z_2 >= 4, behind the
// rows and columns given. All sides of the rows given are 0, and all their columns are free.
Qp with_implicit_step(std::vector<std::vector<double>> rows, std::size_t columns) {
    std::vector<Qp::Sides> sides(rows.size(), {0.0, 0.0});
    for (std::vector<double> &row : rows) {
        row.resize(columns + 3, 0.0);
    }
    for (const auto &[a, b, c] :
         {std::array{-0.1, 1.0, -0.1}, std::array{-0.3, 0.1, 1.0}, std::array{0.0, 1.0, 1.0}}) {
        std::vector<double> row(columns, 0.0);
        row.insert(row.end(), {a, b, c});
        rows.push_back(row);
    }
    sides.insert(sides.end(), {{0.0, 0.0}, {0.0, 0.0}, {4.0, kInf}});
    std::vector<Qp::Sides> box(columns + 3, {-kInf, kInf});
    box[columns] = {0.0, 1.0};
    return Qp(rows, sides, box);
}

TEST(KernelDerivedSides, AnImplicitStep) {
    const Qp q = with_implicit_step({}, 0);
    const Derived d = solve_derived(q, q.input());
    expect_proved_with(d.r.derived_sides.sides, q, d);
    EXPECT_EQ(d.r.derived_sides.blocks_used, 1);
    const KernelResult r = solve(q.input());
    expect_undecided(r);
    EXPECT_EQ(r.row_sides.moved, 1);
}

// x_i - 0.1 x_{i+1} - 0.1 x_0 = 0 in a ring of s variables, and x_1 >= 1.
TEST(KernelDerivedSides, TheLargestBlock) {
    for (const std::size_t s : {std::size_t{16}, std::size_t{17}}) {
        std::vector<std::vector<double>> rows;
        std::vector<Qp::Sides> sides(s, {0.0, 0.0});
        for (std::size_t i = 1; i <= s; ++i) {
            std::vector<double> row(s + 1, 0.0);
            row[0] = -0.1;
            row[i] = 1.0;
            row[i % s + 1] = -0.1;
            rows.push_back(row);
        }
        rows.emplace_back(s + 1, 0.0);
        rows.back()[1] = 1.0;
        sides.push_back({1.0, kInf});
        std::vector<Qp::Sides> box(s + 1, {-kInf, kInf});
        box[0] = {0.0, 1.0};
        const Qp q(rows, sides, box);
        const Derived d = solve_derived(q, q.input());
        const DerivedSideCounters &c = d.r.derived_sides;
        EXPECT_EQ(c.blocks_used, s == 16 ? 1 : 0);
        EXPECT_EQ(c.blocks_skipped, s == 16 ? 0 : 1);
        EXPECT_EQ(d.r.row_sides.moved, s == 16 ? 0 : 1);
        if (s == 16) {
            EXPECT_EQ(d.r.status, KernelStatus::kInfeasible);
            EXPECT_EQ(c.certified, 1);
        } else {
            expect_undecided(d.r);
            // One of the ring, for x_0 has both sides. Which one is a matter of rounding: with
            // these multipliers the sum over each column of the ring is 0 in exact arithmetic.
            EXPECT_GE(c.open_variable, 1);
            EXPECT_LE(c.open_variable, static_cast<Index>(s));
        }
    }
}

// x_1 = 1e11 x_0 and x_0 >= 1 has solutions, and phase 1 does not find them.
TEST(KernelDerivedSides, TheVariableToBound) {
    const Qp q({{-1e11, 1.0}, {1.0, 0.0}}, {{0.0, 0.0}, {1.0, kInf}},
               {{-kInf, kInf}, {-kInf, kInf}});
    const Derived d = solve_derived(q, q.input());
    expect_undecided(d.r);
    EXPECT_EQ(d.r.derived_sides.derived, 1);
    EXPECT_EQ(d.r.derived_sides.certified, 0);
    EXPECT_EQ(d.r.derived_sides.open_variable, 0);
}

// 1e-11 x1 - x0 >= 1000 + 1.005e-9 with x0 >= -1000, and a row that says x1 <= 1. At x1 = 0 the row
// is missed by a little more than the tolerance, and only x1 = 1 would help: too small a slope for
// phase 1, and too much for a proof. The term of x0 is 1000 and that of x1 1e-11, but x0 has its
// own side, and that of x1 is a derived one.
TEST(KernelDerivedSides, AVariableWithItsOwnSideIsNotNamed) {
    const Qp q({{-1.0, 1e-11}, {0.0, 1.0}}, {{1000.0 + 1.005e-9, kInf}, {-kInf, 1.0}},
               {{-1000.0, kInf}, {-kInf, kInf}});
    const Derived d = solve_derived(q, q.input());
    expect_undecided(d.r);
    EXPECT_GE(d.r.derived_sides.side_missing, 1);
    EXPECT_EQ(d.r.derived_sides.certified, 0);
    EXPECT_NEAR(d.upper[1], 1.0, 1e-8);
    EXPECT_EQ(d.r.derived_sides.open_variable, 1);
}

// Steps with two free controls each, beside a contradiction that has nothing to do with them.
TEST(KernelDerivedSides, FreeStepsBesideAContradiction) {
    for (const std::size_t steps : {std::size_t{16}, std::size_t{32}}) {
        const std::size_t n = 3 * steps + 1;
        std::vector<std::vector<double>> rows(steps, std::vector<double>(n, 0.0));
        for (std::size_t i = 0; i < steps; ++i) {
            rows[i][3 * i] = -1.0;
            rows[i][3 * i + 1] = 0.1;
            rows[i][3 * i + 2] = 0.1;
            rows[i][3 * i + 3] = 1.0;
        }
        const Qp q = with_implicit_step(rows, n);
        const Derived d = solve_derived(q, q.input());
        EXPECT_EQ(d.r.status, KernelStatus::kInfeasible);
        EXPECT_EQ(d.r.row_sides.moved, 0);
        EXPECT_EQ(d.r.derived_sides.search_stopped, 0);
        EXPECT_EQ(d.r.derived_sides.search_entries, static_cast<Index>(6 * steps + 2));
        EXPECT_EQ(d.r.derived_sides.blocks_used, 1);
    }
}

// A documented limit: a band of 95 rows in which each search moves many pairs found before.
TEST(KernelDerivedSides, TheSearchStopsAtItsLimit) {
    constexpr std::size_t kRows = 95;
    constexpr std::size_t kColumns = 96;
    std::vector<std::vector<double>> rows(kRows, std::vector<double>(kColumns, 0.0));
    for (std::size_t j = 0; j < kColumns; ++j) {
        const std::size_t first = j < 57 ? j : 0;
        const std::size_t last = j == kColumns - 1 ? kRows : first + 39;
        for (std::size_t i = first; i < last; ++i) {
            rows[i][j] = 1.0;
        }
    }
    const Qp q = with_implicit_step(rows, kColumns);
    const Derived d = solve_derived(q, q.input());
    expect_undecided(d.r);
    EXPECT_EQ(d.r.row_sides.moved, 1);
    EXPECT_EQ(d.r.derived_sides.search_stopped, 1);
    EXPECT_EQ(d.r.derived_sides.search_entries, 60953);
    EXPECT_EQ(d.r.derived_sides.open_variable, 97);
    EXPECT_EQ(d.r.derived_sides.blocks_used, 0);
}

// The random problems without a trust region and with half of the sides of the variables removed.
// With the switch the solves differ only where a certificate is refused, and every proof by the
// second reading holds in exact arithmetic.
TEST(KernelDerivedSides, RandomProblemsWithOpenSides) {
    hven::basis_test::Draw draw(hven::kernel_test::kLimitSeed);
    hven::basis_test::Draw remove(20261230);
    int won = 0;
    int undecided = 0;
    int derived = 0; // the variable to bound has both sides in the box of the second reading
    for (int c = 0; c < 6000; ++c) {
        auto p = hven::kernel_test::next_limit_problem(draw, c);
        p.trust_radius = kInf;
        for (std::size_t j = 0; j < p.q.lower.size(); ++j) {
            p.q.lower[j] = remove.below(2) == 0 ? -kInf : p.q.lower[j];
            p.q.upper[j] = remove.below(2) == 0 ? kInf : p.q.upper[j];
        }
        const KernelInput in = p.input();
        const Qp q = p.q.within(kInf);
        const KernelResult without = solve(in, true, p.start);
        const Derived with = solve_derived(q, in, p.start);
        undecided += without.status == KernelStatus::kNumericalError ? 1 : 0;
        if (with.r.derived_sides.open_variable >= 0) {
            const auto j = static_cast<std::size_t>(with.r.derived_sides.open_variable);
            ASSERT_TRUE(q.lower[j] == -kInf || q.upper[j] == kInf) << c;
            derived += with.lower[j] > -kInf && with.upper[j] < kInf ? 1 : 0;
        }
        if (with.r.derived_sides.certified == 1) {
            ASSERT_TRUE(proves(q, with)) << c;
            // True of this set, not in general: AProofByTheDerivedSidesAndTheFirstMargin.
            ASSERT_NE(without.status, KernelStatus::kFeasible) << c;
            won += without.status == KernelStatus::kNumericalError ? 1 : 0;
        } else {
            ASSERT_EQ(with.r.status, without.status) << c;
            ASSERT_EQ(with.r.x, without.x) << c;
            ASSERT_EQ(with.r.iterations, without.iterations) << c;
        }
    }
    EXPECT_GT(won, 40);
    EXPECT_LT(won, undecided);
    EXPECT_GT(derived, 5);
}

} // namespace

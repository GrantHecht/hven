// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// The QP kernel where the ratio test meets no side: sides that it has passed over are found again,
// or are told from rounding noise, and an end "unbounded" says what is proved about it.

#include <cmath>
#include <vector>

#include <gtest/gtest.h>

#include <hven/detail/qp/kernel/descent_certificate.h>
#include <hven/detail/qp/kernel/optimality_phase.h>

#include "qp/support/bad_basis_cases.h"
#include "qp/support/kernel_test_support.h"

namespace {

using namespace hven::detail::kernel;
using hven::kernel_test::accepts;
using hven::kernel_test::events;
using hven::kernel_test::kInf;
using hven::kernel_test::Qp;
using S = LabelState;
using Point = std::vector<double>;

constexpr double kTolerance = 1e-9;
const Qp::Sides kFree{-kInf, kInf};

// From 0 with these labels, every side the lower one.
KernelResult solve_from(const Qp &q, const std::vector<S> &labels,
                        std::vector<TraceEvent> *trace = nullptr) {
    KernelStart start;
    start.kind = StartKind::kWarm;
    start.labels.state = labels;
    start.labels.side.assign(labels.size(), NonbasicSide::kLower);
    KernelOptions options;
    if (trace != nullptr) {
        options.trace = [trace](const TraceEvent &e) { trace->push_back(e); };
    }
    KernelResult r = minimize(q.input(), start, options);
    EXPECT_TRUE(accepts(q.input(), r.x));
    return r;
}
KernelResult solve(const Qp &q) {
    KernelResult r = minimize(q.input(), {});
    EXPECT_TRUE(accepts(q.input(), r.x));
    return r;
}

void expect_no_ray(const KernelResult &r) {
    EXPECT_EQ(r.optimality.ray_exact, -1);
    EXPECT_EQ(r.optimality.ray_length, 0.0);
    EXPECT_EQ(r.optimality.ray_fall, 0.0);
}

// x + e y <= 1 holds y at 1/e. From e = 2^-42 on the ratio test passes over the row. No column can
// replace its slack: the direction ends there, and the point is judged.
void expect_the_end_at_the_row(const KernelResult &r, double e) {
    EXPECT_EQ(r.status, KernelStatus::kInexact);
    EXPECT_EQ(r.reason, KernelReason::kStationarity) << to_string(r.reason);
    EXPECT_EQ(r.x[0], 0.0);
    EXPECT_GE(r.x[1], 1.0 / e);
    EXPECT_LE(r.x[1], (1.0 + kTolerance) / e);
    EXPECT_GE(r.optimality.capped_steps, 1);
    EXPECT_EQ(r.rows_beyond_tol, 0);
    EXPECT_EQ(r.optimality.far_undecided, 0);
    if (e == 0x1p-41) {
        EXPECT_EQ(r.optimality.far_sides, 0);
        EXPECT_EQ(r.optimality.far_small_pivots, 0);
    } else {
        EXPECT_GE(r.optimality.far_sides, 1);
        EXPECT_GE(r.optimality.far_small_pivots, 1);
        // The pivot is the entry of the stored row, that of the caller within a power of two.
        EXPECT_GE(r.optimality.far_pivot_min, 0.25 * e);
        EXPECT_LE(r.optimality.far_pivot_max, e);
    }
    expect_no_ray(r);
}

TEST(KernelFarSides, ARowWithASmallEntryStopsTheStep) {
    for (const double e : {0x1p-41, 0x1p-42, 0x1p-43, 0x1p-44}) {
        SCOPED_TRACE(e);
        Qp q{{{1.0, e}}, {{-kInf, 1.0}}, {{0.0, 1.0}, kFree}};
        q.cost = {0.0, -1.0};
        expect_the_end_at_the_row(solve(q), e);
        // The same with a negative curvature.
        q.lower[1] = 0.0;
        const std::vector<hven::detail::cert::Index> outer{0, 0, 1};
        const std::vector<hven::detail::cert::Index> inner{1};
        const Point minus_one{-1.0};
        KernelInput in = q.input();
        in.hessian = {2, outer.data(), inner.data(), minus_one.data()};
        expect_the_end_at_the_row(minimize(in, {}), e);
    }
}

// Two such rows, y <= 2^44 and z <= 2^46, each met by its own direction.
TEST(KernelFarSides, TheSmallestAndTheLargestPivotAreKept) {
    constexpr double e = 0x1p-44;
    Qp q{{{1.0, 0.0, e, 0.0}, {0.0, 1.0, 0.0, 0.25 * e}},
         {{-kInf, 1.0}, {-kInf, 1.0}},
         {{0.0, 1.0}, {0.0, 1.0}, kFree, kFree}};
    q.cost = {0.0, 0.0, -1.0, -1.0};
    const KernelResult r = solve(q);
    EXPECT_EQ(r.reason, KernelReason::kStationarity) << to_string(r.reason);
    EXPECT_EQ(r.optimality.far_pivot_min, 0.125 * e); // the stored rows are half the given ones
    EXPECT_EQ(r.optimality.far_pivot_max, 0.5 * e);
    EXPECT_GE(r.optimality.capped_steps, 2);
    EXPECT_GE(r.optimality.far_sides, r.optimality.capped_steps);
}

TEST(KernelFarSides, WithoutTheSideOfTheRowTheRayIsProved) {
    Qp q{{{1.0, 0x1p-42}}, {kFree}, {{0.0, 1.0}, kFree}};
    q.cost = {0.0, -1.0};
    const KernelResult r = solve(q);
    EXPECT_EQ(r.reason, KernelReason::kUnbounded) << to_string(r.reason);
    EXPECT_EQ(r.optimality.ray_exact, 1);
    EXPECT_EQ(r.optimality.ray_length, kInf);
    EXPECT_EQ(r.optimality.ray_fall, kInf);
    EXPECT_EQ(r.optimality.far_sides, 0);
    EXPECT_EQ(r.optimality.far_corrections, 0); // no side is approached
}

// 2^200 y + 2^-1000 z >= -1 with z fixed: the slack moves 2^126 times as fast as y.
const Point kLongRow{0x1p200, 0x1p-1000};

TEST(KernelFarSides, TheMovingLabelMeetsItsOwnBound) {
    Qp q{{kLongRow}, {{-1.0, kInf}}, {{0.0, 1.0}, {0.0, 0.0}}};
    q.cost = {-1.0, 0.0};
    const KernelResult r = solve(q);
    EXPECT_EQ(r.status, KernelStatus::kOptimal) << to_string(r.reason);
    EXPECT_EQ(r.x, (Point{1.0, 0.0}));
    EXPECT_EQ(r.optimality.far_sides, 0); // the ratio test itself has met it
}

// The bound of the basic y, through w - factor y = 0. A column can replace y: the step goes to the
// bound and the phase goes on.
TEST(KernelFarSides, ABoundOfABasicVariableStopsTheStep) {
    std::size_t fresh = 0;
    for (const double factor : {1.0, 3.0}) {
        SCOPED_TRACE(factor);
        Qp q{{{0x1p200, 0x1p-1000, 0.0}, {-factor, 0.0, 1.0}},
             {{-1.0, kInf}, {0.0, 0.0}},
             {{0.0, 1.0}, {0.0, 0.0}, kFree}};
        q.cost = {0.0, 0.0, -1.0};
        std::vector<TraceEvent> trace;
        const KernelResult r = solve_from(
            q, {S::kBasic, S::kNonbasic, S::kSuperbasic, S::kBasic, S::kNonbasic}, &trace);
        EXPECT_EQ(r.status, KernelStatus::kOptimal) << to_string(r.reason);
        EXPECT_EQ(r.x, (Point{1.0, 0.0, factor}));
        EXPECT_EQ(r.optimality.far_sides, 1);
        EXPECT_EQ(r.optimality.far_small_pivots, 0);
        // What asks for fresh factors is that nothing is left, before the point is tested.
        const std::vector<TraceEvent> asked = events(trace, TraceKind::kFreshFactors);
        EXPECT_EQ(asked.size(), static_cast<std::size_t>(r.optimality.exit_refactorized));
        for (const TraceEvent &e : asked) {
            EXPECT_EQ(e.value, static_cast<double>(KernelReason::kTerminalUntested));
        }
        fresh += asked.size();
    }
    EXPECT_GE(fresh, 1U);
}

// Two directions in one solve. Along w, on a basis with two columns that differ by 2^-28, y meets
// its bound and leaves the basis; several corrections are needed. Along v nothing is met but noise.
// What was found for the first direction is no part of the second, in which y does not move.
TEST(KernelFarSides, EachDirectionHasItsOwnCorrections) {
    constexpr double close = 7.0 + 0x1p-28;
    Qp q{{{0x1p200, 0x1p-1000, 0.0, 0.0, 0.0, 0.0},
          {3.0, 0.0, -5.0, 7.0, 0.0, 0.0},
          {3.0, 0.0, -5.0, close, 0.0, 0.0},
          {0.0, 0.0, 0.0, 0.0, 3.0, -1.0},
          {0.0, 0.0, 0.0, 0.0, -3.0, 1.0}},
         {{-1.0, kInf}, {0.0, 0.0}, {0.0, 0.0}, {0.0, 0.0}, {-kInf, 1.0}},
         {{0.0, 1.0}, {0.0, 0.0}, kFree, kFree, kFree, kFree}};
    q.cost = {0.0, 0.0, -10.0, 0.0, 0.0, -1.0};
    const KernelResult r = solve_from(q, {S::kBasic, S::kNonbasic, S::kSuperbasic, S::kBasic,
                                          S::kBasic, S::kSuperbasic, S::kBasic, S::kNonbasic,
                                          S::kNonbasic, S::kNonbasic, S::kBasic});
    EXPECT_EQ(r.reason, KernelReason::kUnboundedUncertified) << to_string(r.reason);
    EXPECT_EQ(r.x[0], 1.0);
    EXPECT_EQ(r.labels.state[0], S::kNonbasic);
    EXPECT_EQ(r.optimality.far_sides, 1);
    EXPECT_GE(r.optimality.far_corrections, 3); // the second direction needs two
}

// The mirror image: the lower bound of y is met from above.
TEST(KernelFarSides, ALowerBoundOfABasicVariableStopsTheStep) {
    Qp q{{{0x1p200, 0x1p-1000, 0.0}, {-3.0, 0.0, 1.0}},
         {{-kInf, 1.0}, {0.0, 0.0}},
         {{-1.0, 0.0}, {0.0, 0.0}, kFree}};
    q.cost = {0.0, 0.0, 1.0};
    const KernelResult r =
        solve_from(q, {S::kBasic, S::kNonbasic, S::kSuperbasic, S::kBasic, S::kNonbasic});
    EXPECT_EQ(r.status, KernelStatus::kOptimal) << to_string(r.reason);
    EXPECT_EQ(r.x, (Point{-1.0, 0.0, -3.0}));
    EXPECT_EQ(r.optimality.far_sides, 1);
}

// e x - z = 0 and z - e x <= 1: no side for the direction in which z grows. 1/2 is a number and 1/3
// is not, so that only with e = 2 the rates are exactly 0 and the ray is proved.
TEST(KernelFarSides, OnlyARayWithoutRoundingIsProved) {
    for (const double e : {2.0, 3.0}) {
        SCOPED_TRACE(e);
        Qp q{{{e, -1.0}, {-e, 1.0}}, {{0.0, 0.0}, {-kInf, 1.0}}, {kFree, kFree}};
        q.cost = {0.0, -1.0};
        const KernelResult r = solve_from(q, {S::kBasic, S::kSuperbasic, S::kNonbasic, S::kBasic});
        EXPECT_EQ(r.status, KernelStatus::kNumericalError);
        EXPECT_EQ(r.reason,
                  e == 2.0 ? KernelReason::kUnbounded : KernelReason::kUnboundedUncertified)
            << to_string(r.reason);
        EXPECT_EQ(r.optimality.ray_exact, e == 2.0 ? 1 : 0);
    }
}

// 3x - z = 0 and z - 3x <= limit: the second row is approached by the rounding of 1/3 alone.
TEST(KernelFarSides, NoiseTowardsARowIsNoSide) {
    for (const double limit : {0.0, 1.0}) {
        SCOPED_TRACE(limit);
        Qp q{{{3.0, -1.0}, {-3.0, 1.0}}, {{0.0, 0.0}, {-kInf, limit}}, {kFree, kFree}};
        q.cost = {0.0, -1.0};
        const KernelResult r = solve_from(q, {S::kBasic, S::kSuperbasic, S::kNonbasic, S::kBasic});
        EXPECT_EQ(r.status, KernelStatus::kNumericalError);
        EXPECT_EQ(r.reason, KernelReason::kUnboundedUncertified) << to_string(r.reason);
        EXPECT_EQ(r.x, (Point{0.0, 0.0}));
        EXPECT_EQ(r.optimality.ray_exact, 0);
        EXPECT_NEAR(r.optimality.ray_length, 0x1p54 * kTolerance, 1e-3);
        EXPECT_NEAR(r.optimality.ray_fall, 0x1p54 * kTolerance, 1e-3);
        EXPECT_EQ(r.optimality.far_corrections, 2);
        EXPECT_EQ(r.optimality.far_sides, 0);
        EXPECT_EQ(r.optimality.far_undecided, 0);
    }
}

// z >= 0 as a row and 3x - z = 0, both working. The slack of the first one is released: its rate
// belongs to its row, or the correction would be as large as the direction.
TEST(KernelFarSides, TheRateOfAReleasedSlackBelongsToItsRow) {
    Qp q{{{0.0, 1.0}, {3.0, -1.0}}, {{0.0, kInf}, {0.0, 0.0}}, {kFree, kFree}};
    q.cost = {0.0, -1.0};
    const KernelResult r = solve_from(q, {S::kBasic, S::kBasic, S::kNonbasic, S::kNonbasic});
    EXPECT_EQ(r.reason, KernelReason::kUnboundedUncertified) << to_string(r.reason);
    EXPECT_EQ(r.optimality.far_undecided, 0);
    EXPECT_EQ(r.optimality.ray_exact, 0);
    EXPECT_NEAR(r.optimality.ray_length, 0x1p54 * kTolerance, 1e-3);
}

// 3x - z <= 0 is working and z - 3x has the crossed sides 2^-31 and 0. The report reads the upper
// one of the caller, 0, and not the end of the range between the two.
TEST(KernelFarSides, TheReportReadsTheCallersCrossedSides) {
    Qp q{{{3.0, -1.0}, {-3.0, 1.0}}, {{-kInf, 0.0}, {0x1p-31, 0.0}}, {kFree, kFree}};
    q.cost = {0.0, -1.0};
    const KernelResult r = solve_from(q, {S::kBasic, S::kSuperbasic, S::kNonbasic, S::kBasic});
    EXPECT_EQ(r.reason, KernelReason::kUnboundedUncertified) << to_string(r.reason);
    EXPECT_EQ(r.x, (Point{0.0, 0.0}));
    EXPECT_EQ(r.row_violation_abs, 0x1p-31);
    EXPECT_EQ(r.optimality.ray_exact, 0);
    EXPECT_NEAR(r.optimality.ray_length, 0x1p54 * kTolerance, 1e-3);
}

// 3x - z = 0 and v + 2^-50 z <= 1: as slow as that noise, but the row is there.
TEST(KernelFarSides, ARowApproachedAsSlowlyAsNoiseStopsTheStep) {
    Qp q{{{3.0, -1.0, 0.0}, {0.0, 0x1p-50, 1.0}},
         {{0.0, 0.0}, {-kInf, 1.0}},
         {kFree, kFree, {0.0, 1.0}}};
    q.cost = {0.0, -1.0, 0.0};
    const KernelResult r =
        solve_from(q, {S::kBasic, S::kSuperbasic, S::kNonbasic, S::kNonbasic, S::kBasic});
    EXPECT_EQ(r.reason, KernelReason::kStationarity) << to_string(r.reason);
    EXPECT_GE(r.x[1], 0x1p50);
    EXPECT_LE(r.x[1], (1.0 + kTolerance) * 0x1p50);
    EXPECT_GE(r.optimality.far_sides, 1);
    EXPECT_GE(r.optimality.far_small_pivots, 1);
    EXPECT_EQ(r.rows_beyond_tol, 0);
    expect_no_ray(r);
}

// 3x - z = 0, y - 2^-55 z = 0 and 3x - z + y <= 1, so z <= 2^55. The stored direction leads away
// from the third row, because 3 fl(1/3) is 1 - 2^-54.
TEST(KernelFarSides, ASideThatTheStoredDirectionMissesEndsTheDirection) {
    Qp q{{{3.0, 0.0, -1.0}, {0.0, 1.0, -0x1p-55}, {3.0, 1.0, -1.0}},
         {{0.0, 0.0}, {0.0, 0.0}, {-kInf, 1.0}},
         {kFree, kFree, kFree}};
    q.cost = {0.0, 0.0, -1.0};
    const KernelResult r = solve_from(
        q, {S::kBasic, S::kBasic, S::kSuperbasic, S::kNonbasic, S::kNonbasic, S::kBasic});
    EXPECT_EQ(r.status, KernelStatus::kInexact);
    EXPECT_EQ(r.reason, KernelReason::kStationarity) << to_string(r.reason);
    EXPECT_EQ(r.optimality.far_undecided, 1);
    EXPECT_EQ(r.optimality.far_sides, 0);
    EXPECT_EQ(r.x, (Point{0.0, 0.0, 0.0}));
    EXPECT_EQ(r.optimality.steps, 0);
    EXPECT_EQ(r.optimality.releases_undone, 2); // and after the second chance
    expect_no_ray(r);
}

// 3x - z = 0, y - 2^-55 z = 0, u - 2^-107 z = 0, 3x - z + y <= limit and 3x - z + u <= 1. The first
// correction leaves 3x - z at -2^-108, so that the last row is approached at 2^-108 before the
// second one and at 2^-107 after it: not decided. The row with y is real, and the stored direction
// leads away from it. That is the cause to name where both hold.
TEST(KernelFarSides, ASideThatIsMissedIsNamedBeforeOneThatIsOpen) {
    for (const double limit : {1.0, kInf}) {
        SCOPED_TRACE(limit);
        Qp q{{{3.0, 0.0, 0.0, -1.0},
              {0.0, 1.0, 0.0, -0x1p-55},
              {0.0, 0.0, 1.0, -0x1p-107},
              {3.0, 1.0, 0.0, -1.0},
              {3.0, 0.0, 1.0, -1.0}},
             {{0.0, 0.0}, {0.0, 0.0}, {0.0, 0.0}, {-kInf, limit}, {-kInf, 1.0}},
             {kFree, kFree, kFree, kFree}};
        q.cost = {0.0, 0.0, 0.0, -1.0};
        const KernelResult r =
            solve_from(q, {S::kBasic, S::kBasic, S::kBasic, S::kSuperbasic, S::kNonbasic,
                           S::kNonbasic, S::kNonbasic, S::kBasic, S::kBasic});
        EXPECT_EQ(r.reason, KernelReason::kStationarity) << to_string(r.reason);
        EXPECT_EQ(r.optimality.far_corrections, 2);
        EXPECT_EQ(r.optimality.far_undecided, limit == 1.0 ? 1 : 2);
    }
}

// Three rows whose basic columns a, b and p a + q b + 2^-36 g are close to dependent. Along z the
// variable of a moves at the rate 2^-44 towards its bound 1, so z <= 2^44; the solve leaves an
// error of some 2^-17 in that rate. A single correction leaves more than 2^-44.
TEST(KernelFarSides, ABoundedProblemOnABadlyConditionedBasisIsNotUnbounded) {
    hven::basis_test::Draw draw(6);
    const auto entry = [&](hven::kernel_test::Index low, hven::kernel_test::Index high) {
        return static_cast<double>(low + draw.below(high - low + 1));
    };
    int read = 0;
    for (int round = 0; round < 100; ++round) {
        SCOPED_TRACE(round);
        const double p_1 = entry(1, 3);
        const double p_2 = entry(1, 3);
        std::vector<Point> rows(3, Point(4));
        for (Point &r : rows) {
            r[0] = entry(3, 30);
            r[1] = entry(3, 30);
            r[2] = p_1 * r[0] + p_2 * r[1] + 0x1p-36 * entry(1, 7);
            r[3] = -(r[1] + r[2] + 0x1p-44 * r[0]); // no more than 53 bits
        }
        Qp q{rows, {{0.0, 0.0}, {0.0, 0.0}, {0.0, 0.0}}, {{-kInf, 1.0}, kFree, kFree, kFree}};
        q.cost = {0.0, 0.0, 0.0, -1.0};
        KernelStart start;
        start.kind = StartKind::kWarm;
        start.labels.state = {S::kBasic,    S::kBasic,    S::kBasic,   S::kSuperbasic,
                              S::kNonbasic, S::kNonbasic, S::kNonbasic};
        start.labels.side.assign(7, NonbasicSide::kLower);
        const KernelResult r = minimize(q.input(), start);
        EXPECT_NE(r.reason, KernelReason::kUnbounded);
        EXPECT_NE(r.reason, KernelReason::kUnboundedUncertified);
        EXPECT_LE(r.optimality.far_corrections, 8);
        read += r.optimality.far_corrections > 0 ? 1 : 0;
    }
    EXPECT_GT(read, 0); // against an empty test: elsewhere the ratio test can meet the bound itself
}

// Whole solves with the factors of the kernel. A step to the bound of y can come from the ratio
// test itself, when the rounding of the direction is large enough and has the right sign.
TEST(KernelFarSides, ABoundWithASmallRateOnTwoNearlyEqualRowsIsNotOverlooked) {
    for (const hven::kernel_test::BadBasisCase &c : hven::kernel_test::bad_basis_cases()) {
        SCOPED_TRACE(testing::Message() << (c.first ? "(a)" : "(b)") << ", rate " << c.rate
                                        << ", rows " << testing::PrintToString(c.row_order)
                                        << ", columns " << testing::PrintToString(c.column_order));
        Qp q{c.rows, {{0.0, 0.0}, {0.0, 0.0}, {0.0, 0.0}}, {kFree, kFree, kFree, kFree}};
        q.lower[c.y] = 0.0;
        q.upper[c.y] = 1.0;
        q.cost = {0.0, 0.0, 0.0, -1.0};
        KernelStart start;
        start.kind = StartKind::kWarm;
        start.labels.state = {S::kBasic,    S::kBasic,    S::kBasic,   S::kSuperbasic,
                              S::kNonbasic, S::kNonbasic, S::kNonbasic};
        start.labels.side.assign(7, NonbasicSide::kLower);
        const KernelResult r = minimize(q.input(), start);
        EXPECT_LE(r.optimality.far_corrections, 8);
        if (c.rate == 0.0) {
            EXPECT_EQ(r.optimality.far_sides, 0);
            EXPECT_EQ(r.optimality.far_undecided, 0);
        } else {
            EXPECT_NE(r.reason, KernelReason::kUnbounded);
            EXPECT_NE(r.reason, KernelReason::kUnboundedUncertified);
            EXPECT_LE(r.optimality.far_undecided, 1); // 1: the bound is real
        }
    }
}

} // namespace

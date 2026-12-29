// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// The feasibility phases of the QP kernel: the point, the labels, the statuses and the counters.

#include <algorithm>
#include <array>
#include <atomic>
#include <cfenv>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstring>
#include <limits>
#include <stdexcept>
#include <string>
#include <type_traits>
#include <vector>

#include <fmt/format.h>
#include <gtest/gtest.h>

#include <hven/detail/qp/kernel/feasibility_kernel.h>

#include "qp/support/basis_test_support.h"
#include "qp/support/kernel_random_problems.h"
#include "qp/support/kernel_test_support.h"
#include "qp/support/same_members.h"

#if defined(__x86_64__) || defined(_M_X64)
#include <immintrin.h>
#elif defined(__aarch64__)
#include "qp/support/fp_control_aarch64.h"
#endif

namespace {

using namespace hven::detail::kernel;
using hven::basis_test::Draw;
using hven::detail::basis::BasisReason;
using hven::kernel_test::end_defect;
using hven::kernel_test::events;
using hven::kernel_test::kInf;
using hven::kernel_test::Qp;
using S = LabelState;
using Side = NonbasicSide;
using T = TraceKind;

struct Outcome {
    KernelResult r;
    std::vector<TraceEvent> trace;
    std::vector<TraceEvent> of(T kind) const { return events(trace, kind); }
};

Outcome solve(const KernelInput &in, const KernelStart &start = {}, Index limit = 0,
              bool return_to_saved = false, bool plain = false, bool crossed_rows_as_two = true) {
    Outcome out;
    KernelOptions o;
    o.max_iterations = limit;
    o.return_to_saved = return_to_saved;
    o.move_row_sides = !plain;
    o.row_limit_margin = !plain;
    o.crossed_rows_as_two = crossed_rows_as_two;
    o.derive_sides = !plain;
    o.trace = [&](const TraceEvent &e) { out.trace.push_back(e); };
    out.r = find_feasible_point(in, start, o);
    EXPECT_EQ(end_defect(in, out.r), ""); // after every solve of this file
    return out;
}

// Without the move of the row sides, the second margin of a proof and derived sides, for the tests
// of what phase 1 does where neither applies. test_kernel_row_sides.cpp and test_kernel_proofs.cpp
// have the rest.
Outcome solve_plain(const KernelInput &in, const KernelStart &start = {}, Index limit = 0,
                    bool return_to_saved = false, bool crossed_rows_as_two = true) {
    return solve(in, start, limit, return_to_saved, true, crossed_rows_as_two);
}

// x0 + x1 + x2 = 10, with x0 basic at the start.
Qp three_terms() {
    return Qp({{1.0, 1.0, 1.0}}, {{10.0, 10.0}}, {{0.0, 4.0}, {0.0, 3.0}, {0.0, 10.0}});
}

// ---- phase 0 and the steps -------------------------------------------------------------------

// Phase 0 puts x0 at 10, beyond its bound 4; phase 1 brings it back exactly onto the bound.
TEST(FeasibilityKernel, ABasicVariableLeavesItsBoxInPhase0AndReturns) {
    const Qp q({{1.0, 1.0}}, {{10.0, 10.0}}, {{0.0, 4.0}, {0.0, 10.0}});
    const Outcome s = solve(q.input());
    ASSERT_EQ(s.r.status, KernelStatus::kFeasible);
    EXPECT_EQ(s.r.reason, KernelReason::kNone);
    EXPECT_EQ(s.r.x, (std::vector<double>{4.0, 6.0}));
    EXPECT_EQ(s.r.counters.phase0_outside_box, 1);
    EXPECT_EQ(s.r.iterations, 2);
    EXPECT_EQ(s.r.labels.state, (std::vector<S>{S::kNonbasic, S::kBasic, S::kNonbasic}));
    EXPECT_EQ(s.r.labels.side[0], Side::kUpper);
}

// While x0 is beyond its bound, that bound does not hold: the first step only brings x0 to 7.
TEST(FeasibilityKernel, AViolatedBoundDoesNotClampAStepThatEndsEarlier) {
    const Outcome s = solve(three_terms().input());
    ASSERT_EQ(s.r.status, KernelStatus::kFeasible);
    EXPECT_EQ(s.r.x, (std::vector<double>{4.0, 3.0, 3.0}));
    EXPECT_EQ(s.r.iterations, 3);
    const auto steps = s.of(T::kStep);
    ASSERT_EQ(steps.size(), 2U);
    EXPECT_EQ(steps[0].label, 1); // its own bound; the tie in price goes to the smallest label
    EXPECT_EQ(steps[0].value, 3.0);
    EXPECT_EQ(steps[1].label, 0);
    EXPECT_EQ(steps[1].value, 3.0);
    EXPECT_EQ(s.r.counters.phase1_rt_clamped_ignored, 0);
    EXPECT_EQ(s.r.counters.phase1_rt_clamped_overshoot, 0);
    EXPECT_EQ(s.r.counters.phase1_weak_stop, 0);
}

TEST(FeasibilityKernel, NothingToDoTakesOneIteration) {
    const Qp q({{1.0, 1.0}}, {{3.0, 3.0}}, {{-kInf, kInf}, {0.0, 1.0}});
    const Outcome s = solve(q.input());
    ASSERT_EQ(s.r.status, KernelStatus::kFeasible);
    EXPECT_EQ(s.r.x, (std::vector<double>{3.0, 0.0}));
    EXPECT_EQ(s.r.iterations, 1);
    EXPECT_EQ(s.r.counters.phase1_pricing_solves, 0);
}

TEST(FeasibilityKernel, ASuperbasicEntersUntilARowHolds) {
    const Qp q({{1.0, 1.0}}, {{5.0, kInf}}, {{-10.0, 10.0}, {-10.0, 10.0}});
    const Outcome s = solve(q.input());
    ASSERT_EQ(s.r.status, KernelStatus::kFeasible);
    EXPECT_EQ(s.r.x, (std::vector<double>{5.0, 0.0}));
    EXPECT_EQ(s.r.counters.phase1_superbasic_moves, 1);
    EXPECT_EQ(s.r.superbasics, 1);
    EXPECT_EQ(s.r.labels.state, (std::vector<S>{S::kBasic, S::kSuperbasic, S::kNonbasic}));
    EXPECT_EQ(s.r.labels.side[2], Side::kLower);
    EXPECT_EQ(s.r.shift, (std::vector<double>{0.0}));
}

TEST(FeasibilityKernel, ASuperbasicStopsAtItsOwnBound) {
    const Qp q({{1.0, 1.0}}, {{5.0, kInf}}, {{-10.0, 3.0}, {-10.0, 10.0}});
    const Outcome s = solve(q.input());
    ASSERT_EQ(s.r.status, KernelStatus::kFeasible);
    EXPECT_EQ(s.r.x, (std::vector<double>{3.0, 2.0}));
    EXPECT_EQ(s.r.counters.phase1_superbasic_to_nonbasic, 1);
    EXPECT_EQ(s.r.labels.state[0], S::kNonbasic);
    EXPECT_EQ(s.r.labels.side[0], Side::kUpper);
}

// The working row 0 <= x <= 1 is left at its lower side and stopped at its upper one. Without that
// stop x would reach 5 and the row would be lost.
TEST(FeasibilityKernel, ARowStopsAtItsOtherSide) {
    const Qp q({{1.0}, {1.0}}, {{0.0, 1.0}, {5.0, kInf}}, {{-10.0, 10.0}});
    KernelStart start;
    start.kind = StartKind::kSeeded;
    start.labels = {{S::kSuperbasic, S::kNonbasic, S::kBasic},
                    {Side::kLower, Side::kLower, Side::kLower}};
    const Outcome s = solve(q.input(), start);
    ASSERT_EQ(s.r.status, KernelStatus::kInfeasible);
    EXPECT_EQ(s.r.reason, KernelReason::kFarkasCertificate);
    EXPECT_NEAR(s.r.x[0], 1.0, 1e-9);
    EXPECT_EQ(s.r.labels.state[1], S::kNonbasic);
    EXPECT_EQ(s.r.labels.side[1], Side::kUpper);
    EXPECT_TRUE(q.proves_infeasible(s.r.multipliers));
}

// x0 is basic at its bound 0 and moves at the rate -1e-11, which the ratio test ignores. It stays
// on the bound, and the working row takes up what the clamp left.
TEST(FeasibilityKernel, AClampedVariableChangesTheShiftOfItsRow) {
    const Qp q({{1.0, 1e-11}, {0.0, 1.0}}, {{0.0, 0.0}, {5.0, kInf}}, {{0.0, 10.0}, {0.0, 10.0}});
    const Outcome s = solve(q.input());
    ASSERT_EQ(s.r.status, KernelStatus::kFeasible);
    EXPECT_EQ(s.r.x, (std::vector<double>{0.0, 5.0}));
    EXPECT_EQ(s.r.counters.phase1_rt_ignored_bound, 1);
    EXPECT_EQ(s.r.counters.phase1_rt_clamped_ignored, 1);
    EXPECT_EQ(s.r.counters.phase1_rt_clamped_overshoot, 0);
    EXPECT_EQ(s.r.counters.phase1_clamp_rereads, 1);
    EXPECT_EQ(s.r.counters.phase1_clamp_shift_over, 0);
    EXPECT_NEAR(s.r.shift[0], 2.5e-11, 1e-20); // the row is halved
    EXPECT_EQ(s.r.shift[1], 0.0);
}

// The same, but the variable that moves goes far: the working row ends 3e-6 beyond its side, and no
// violated side shows it. A test relative to |a| |x| = 1e5 would take that for a feasible point at
// the tolerance 1e-9. The problem has none: x0 = -3e-11 x1 <= -3e-6. The correction would move x0
// below its bound, so it changes nothing; the release makes phase 1 see the row, and what is left
// is a proof.
Qp far_row(double coefficient) {
    return Qp({{1.0, coefficient}, {0.0, 1.0}}, {{0.0, 0.0}, {1e5, kInf}},
              {{0.0, 1.0}, {0.0, 1e6}});
}

TEST(FeasibilityKernel, AWorkingRowBeyondItsToleranceIsSeenAtTheEnd) {
    const Qp q = far_row(3e-11);
    for (const double tolerance : {1e-12, 1e-9}) {
        KernelInput in = q.input();
        in.feasibility_tolerance = tolerance;
        const Outcome s = solve(in);
        EXPECT_FALSE(q.accepts({0.0, 1e5}, tolerance));
        const auto tests = s.of(T::kRowTest);
        ASSERT_EQ(tests.size(), 1U);
        EXPECT_EQ(tests[0].label, 2);
        EXPECT_NEAR(tests[0].value, 3e-6, 1e-15);
        const auto corrections = s.of(T::kCorrection);
        ASSERT_EQ(corrections.size(), 1U);
        EXPECT_EQ(corrections[0].label, 2);
        EXPECT_EQ(corrections[0].value, 0.0);
        ASSERT_EQ(s.of(T::kRelease).size(), 1U);
        EXPECT_EQ(s.of(T::kRelease)[0].value, 1.0);
        EXPECT_GE(s.r.counters.phase1_clamp_shift_over, 1);
        EXPECT_EQ(s.r.counters.final_corrections, 1);
        EXPECT_EQ(s.r.counters.final_corrections_repaired, 0);
        EXPECT_EQ(s.r.counters.rows_released, 1);
        EXPECT_EQ(s.r.counters.released_rows_unseen, 0);
        EXPECT_EQ(s.r.counters.rows_unmet_kept, 0);
        ASSERT_EQ(s.r.status, KernelStatus::kInfeasible);
        EXPECT_EQ(s.r.reason, KernelReason::kFarkasCertificate);
        EXPECT_TRUE(q.proves_infeasible(s.r.multipliers, tolerance));
    }
}

// The mirror image: the correction would move x0 = 3e-11 x1 above its bound 0. At 1e-12 the
// relative test fails before it already, so that test does not stand in the way either.
TEST(FeasibilityKernel, ACorrectionDoesNotMoveAVariableAboveItsBound) {
    const Qp q({{1.0, -3e-11}, {0.0, 1.0}}, {{0.0, 0.0}, {1e5, kInf}}, {{-1.0, 0.0}, {0.0, 1e6}});
    for (const double tolerance : {1e-12, 1e-9}) {
        KernelInput in = q.input();
        in.feasibility_tolerance = tolerance;
        const Outcome s = solve(in);
        EXPECT_EQ(s.r.counters.final_corrections, 1);
        ASSERT_EQ(s.of(T::kCorrection).size(), 1U);
        EXPECT_EQ(s.of(T::kCorrection)[0].value, 0.0);
        EXPECT_EQ(s.r.counters.rows_released, 1);
        ASSERT_EQ(s.r.status, KernelStatus::kInfeasible);
        EXPECT_TRUE(q.proves_infeasible(s.r.multipliers, tolerance));
    }
}

// At 1e-6 the violation is three tolerances, which the margin of a proof does not let pass.
TEST(FeasibilityKernel, AViolationWithinTheMarginOfAProofEndsWithoutAVerdict) {
    const Qp q = far_row(3e-11);
    KernelInput in = q.input();
    in.feasibility_tolerance = 1e-6;
    const Outcome s = solve_plain(in);
    EXPECT_EQ(s.r.status, KernelStatus::kNumericalError);
    EXPECT_EQ(s.r.reason, KernelReason::kInfeasibleUncertified);
    EXPECT_EQ(s.r.counters.rows_released, 1);
    EXPECT_EQ(s.r.counters.rows_unmet_kept, 0);
    // No variable is outside its bounds; the point passes the relative test, but not the other.
    ASSERT_EQ(s.of(T::kClampedPoint).size(), 1U);
    EXPECT_EQ(s.of(T::kClampedPoint)[0].label, -1);
    EXPECT_EQ(s.r.counters.clamped_points_rows, 1);

    const Outcome back = solve_plain(in, {}, 0, true);
    EXPECT_EQ(back.r.status, s.r.status);
    EXPECT_EQ(back.r.reason, s.r.reason);
    EXPECT_EQ(back.r.counters.rows_unmet_kept, 1);
    EXPECT_EQ(back.r.counters.rows_unmet_kept_returned, 1);
    EXPECT_EQ(back.r.x, (std::vector<double>{0.0, 1e5}));
    EXPECT_GT(back.r.row_violation_abs, 2.999e-6);
    EXPECT_LT(back.r.row_violation_abs, 3.001e-6);
    EXPECT_EQ(back.r.row_violation_row, 0);
    EXPECT_EQ(back.r.rows_beyond_tol, 1);
}

// The columns of z1, z2 and q are dependent in the first three rows. So the pivot on x2, where q
// enters, is 0 but for rounding: 4e-11 beside entries of 1e5. Taken by its size alone it makes a
// singular basis, and no feasible point is found from it. Read again because the pivot is so small
// beside its column, the new basis is repaired.
TEST(FeasibilityKernel, ABasisMadeOnARoundingErrorIsRepaired) {
    const Qp q({{3.0, 2.0, 0.0, 1.0},
                {3.0 - 0x1p-20, 2.0 - 0x1p-19, 0.0, 0.75},
                {3.0 - 0x1p-18, 2.0 - 0x1p-17, 1.0, 0.0},
                {0.0, 0.0, 0.0, -1.0}},
               {{0.0, 0.0}, {0.0, 0.0}, {0.0, 0.0}, {-kInf, -1.0}},
               {{-0x1p40, 0x1p40}, {-0x1p40, 0x1p40}, {0.0, 1.0}, {0.0, 2.0}});
    KernelStart start;
    start.kind = StartKind::kWarm;
    start.x.assign(4, 0.0);
    start.labels.state = {S::kBasic,    S::kBasic,    S::kBasic,    S::kNonbasic,
                          S::kNonbasic, S::kNonbasic, S::kNonbasic, S::kBasic};
    start.labels.side.assign(8, Side::kLower);
    start.labels.side[7] = Side::kUpper;
    const Outcome s = solve(q.input(), start);
    EXPECT_EQ(s.r.status, KernelStatus::kFeasible);
    EXPECT_EQ(s.r.counters.phase1_band_pivots, 1);
    EXPECT_EQ(s.r.counters.phase1_band_pivots_repaired, 1);
}

// ---- the point put back into its bounds ------------------------------------------------------

// The rows say the same, the second with rounded sides three times as large. The row that is left
// violated exceeds the tolerance of phase 1 by its rounding error at 3e6, and no variable is
// outside its bounds: the point passes as it is.
TEST(FeasibilityKernel, APointThatPassesTheTestsAsItIsIsFeasible) {
    const Qp q({{-1.0, 1.0}, {3.0, -3.0}},
               {{0.5906724082306027, 0.5906724082306027}, {-1.7720172237604856, kInf}},
               {{3058306.245446882, 3058306.745446882}, {3058306.245446882, 3058307.245446882}});
    const Outcome s = solve(q.input());
    const auto last = s.of(T::kIteration);
    ASSERT_FALSE(last.empty());
    ASSERT_EQ(last.back().value, 1.0);
    ASSERT_EQ(s.of(T::kClampedPoint).size(), 1U);
    EXPECT_EQ(s.of(T::kClampedPoint)[0].label, -1);
    EXPECT_EQ(s.r.status, KernelStatus::kFeasible);
    EXPECT_EQ(s.r.counters.clamped_points_feasible, 1);
    EXPECT_EQ(s.r.counters.clamped_variables, 0);
    EXPECT_EQ(s.r.counters.final_corrections, 0);
    EXPECT_EQ(s.r.counters.rows_released, 0);
}

// -3 x0 - x1 = 3 + 9e-10 needs x0 = -1 - 3e-10, and x0 >= -1. That would be a point within the
// tolerance, but it lies further away than a rounding error: the row would change by 9e-10, and
// 1.6e-11 is allowed.
TEST(FeasibilityKernel, APointFarFromItsBoundsIsNotPutBack) {
    const Qp q({{-3.0, -1.0}}, {{3.0000000009, 3.0000000009}}, {{-1.0, 2.0}, {0.0, 4.0}});
    const Outcome s = solve_plain(q.input());
    EXPECT_EQ(s.r.reason, KernelReason::kInfeasibleUncertified);
    EXPECT_EQ(s.r.counters.clamped_points_too_far, 1);
    EXPECT_TRUE(q.accepts({-1.0, 0.0}, 1e-9));
    // The point is as it was until the end puts it into its bounds.
    ASSERT_EQ(s.of(T::kFinalClamp).size(), 1U);
    EXPECT_EQ(s.of(T::kFinalClamp)[0].label, 0);
    ASSERT_EQ(s.of(T::kClampedPoint).size(), 1U);
    EXPECT_EQ(s.of(T::kClampedPoint)[0].label, 0);
    EXPECT_NEAR(s.of(T::kClampedPoint)[0].value, 3e-10, 1e-15);
}

// The only point passes the tests, because the row allows for the rounding of numbers of 1e12. But
// there is a proof that no point meets the row exactly, and the proof comes first.
TEST(FeasibilityKernel, AProofComesBeforeThePointPutBack) {
    const double other = 0x1p40 - 0x1p-12;
    const Qp q({{1.0, -1.0}}, {{0.0, 0.0}}, {{0x1p40, 0x1p40}, {other, other}});
    EXPECT_TRUE(q.accepts({0x1p40, other}, 1e-9));
    const Outcome s = solve(q.input());
    EXPECT_EQ(s.r.status, KernelStatus::kInfeasible);
    EXPECT_TRUE(q.proves_infeasible(s.r.multipliers));
    EXPECT_EQ(s.r.counters.clamped_points, 0);
}

// x <= 0 and x >= 1.8e-9 at the tolerance 1e-9: every x from 0.8e-9 to 1e-9 is acceptable, but
// phase 1 ends on one of the two rows, and this is no search for a point between them.
TEST(FeasibilityKernel, WithoutTheMoveTwoRowsThatOnlyTheirTolerancesReconcileStayUndecided) {
    const Qp q({{1.0}, {1.0}}, {{-kInf, 0.0}, {1.8e-9, kInf}}, {{-1.0, 1.0}});
    EXPECT_TRUE(q.accepts({0.9e-9}, 1e-9));
    const Outcome s = solve_plain(q.input());
    EXPECT_EQ(s.r.reason, KernelReason::kInfeasibleUncertified);
    EXPECT_EQ(s.r.x, (std::vector<double>{0.0}));
    EXPECT_EQ(s.r.counters.rows_released, 0);
    EXPECT_EQ(s.r.counters.clamped_points_end_point, 1);
    EXPECT_EQ(s.r.counters.clamped_variables, 0);
}

// x0 + x1 >= 3 misses by 2^-51 at the upper bounds, less than the rounding error the second test
// allows for. At a tolerance of 1e-16 the first one cannot tell the row from a violated one.
TEST(FeasibilityKernel, APointPutBackHasToPassBothTests) {
    const Qp q({{1.0, 1.0}}, {{3.0, kInf}}, {{0.0, 1.0}, {0.0, 2.0 - 0x1p-51}});
    KernelInput in = q.input();
    in.feasibility_tolerance = 1e-16;
    const Outcome s = solve(in);
    EXPECT_TRUE(q.accepts({1.0, 2.0 - 0x1p-51}, 1e-16));
    EXPECT_EQ(s.r.x, (std::vector<double>{1.0, 2.0 - 0x1p-51}));
    EXPECT_EQ(s.r.reason, KernelReason::kInfeasibleUncertified);
    EXPECT_EQ(s.r.counters.clamped_points_end_point, 1);
    EXPECT_EQ(s.r.rows_beyond_tol, 0);
}

// The verdicts stay true at a tolerance near the largest double, where error terms and tolerances
// overflow.
TEST(FeasibilityKernel, AToleranceNearTheLargestDoubleMakesNoFalseVerdict) {
    constexpr double kLargest = std::numeric_limits<double>::max();
    constexpr double kTolerance = 0x1.ffffffffffffep+1023;
    const auto run = [&](Qp::Sides row, Qp::Sides box) {
        const Qp q({{1.0}}, {row}, {box});
        KernelInput in = q.input();
        in.feasibility_tolerance = kTolerance;
        in.infinite_bound = kInf;
        return solve(in).r;
    };
    // The bounds differ by less than the tolerance, but only the error term shows it, and that is
    // no number.
    const KernelResult hidden = run({-kInf, 0.0}, {-0x1.8p+971, -kLargest});
    EXPECT_EQ(hidden.reason, KernelReason::kCrossedBounds);
    // By the tolerance itself: near.
    const KernelResult near = run({0.0, kInf}, {kTolerance, 0.0});
    EXPECT_EQ(near.status, KernelStatus::kFeasible);
    EXPECT_EQ(near.x, (std::vector<double>{0x1.ffffffffffffep+1022}));
    // By more.
    EXPECT_EQ(run({-kInf, 0.0}, {kTolerance, -0x1p969}).reason, KernelReason::kCrossedBounds);
    // The row's own tolerance overflows and counts as the largest double.
    EXPECT_EQ(run({0x1.8p+1023, kInf}, {0.0, kLargest}).status, KernelStatus::kFeasible);
    const KernelResult within = run({1.0, kInf}, {0.0, 2.0});
    EXPECT_EQ(within.status, KernelStatus::kFeasible);
    EXPECT_EQ(within.x, (std::vector<double>{0.0}));
}

// Two corrections do not repair the first row that fails, one release does.
TEST(FeasibilityKernel, TwoCorrectionsAndARelease) {
    const Qp q({{0.0, -1.0}, {-5.0, 3.0}, {-3.0, 0.0}},
               {{-kInf, -126.0}, {-kInf, 28.0 + 0x1p-27}, {-kInf, -210.0 + 0x1p-23}},
               {{0.0, 256.0}, {0.0, 256.0}});
    const Outcome s = solve(q.input());
    EXPECT_EQ(s.r.status, KernelStatus::kFeasible);
    EXPECT_EQ(s.r.counters.final_corrections, 2);
    EXPECT_EQ(s.r.counters.final_corrections_repaired, 0);
    EXPECT_EQ(s.r.counters.rows_released, 1);
}

// With the other sign x0 = 3e-11 x1 is inside its bounds.
TEST(FeasibilityKernel, TheSameRowWithTheOtherSignIsFeasible) {
    const Qp q = far_row(-3e-11);
    for (const double tolerance : {1e-12, 1e-9, 1e-6}) {
        KernelInput in = q.input();
        in.feasibility_tolerance = tolerance;
        const Outcome s = solve(in);
        EXPECT_EQ(s.r.status, KernelStatus::kFeasible) << tolerance;
        EXPECT_LE(s.r.row_violation_abs, tolerance);
    }
}

// A correction that is not kept leaves x bitwise as it was, and so does the release. The iteration
// limit ends the solve right after it: iteration 1 is the step, 2 finds nothing violated.
TEST(FeasibilityKernel, ARefusedCorrectionAndTheReleaseLeaveThePoint) {
    const Outcome s = solve(far_row(3e-11).input(), {}, 4);
    EXPECT_EQ(s.r.reason, KernelReason::kPhase1Budget);
    EXPECT_EQ(s.r.iterations, 2);
    EXPECT_EQ(s.r.expand_step, 0); // the sequence begins again
    EXPECT_EQ(s.r.expand_length, kExpandLength);
    EXPECT_EQ(s.r.x, (std::vector<double>{0.0, 1e5}));
    EXPECT_EQ(s.r.counters.final_corrections, 1);
    EXPECT_EQ(s.r.counters.final_corrections_repaired, 0);
    EXPECT_EQ(s.r.counters.rows_released, 1);
    // The slack of the failing row leaves its side though the sides are equal; the other row stays.
    EXPECT_EQ(s.r.labels.state,
              (std::vector<S>{S::kBasic, S::kBasic, S::kSuperbasic, S::kNonbasic}));
    EXPECT_EQ(s.r.shift, (std::vector<double>{0.0, 0.0}));
    // Both rows are halved. The row that passes is tightened too: from 1e-9 1e5 to
    // 1e-9 + gamma_2 2e5.
    EXPECT_NEAR(s.r.tolerance_lower[0], 0.5e-9, 1e-15);
    EXPECT_NEAR(s.r.tolerance_lower[1], 0.5 * (1e-9 + 0x1p-52 * 2e5), 1e-14);
    EXPECT_EQ(s.r.tolerance_upper[1], 0.0);
}

// x0 = -3e-11 x1 + 5e-7 x2 needs x2 = 6 at x1 = 1e5, and x2 <= 1. After the release x2 goes to 1
// and phase 1 ends: 2.5e-6 are missing, too little for a proof at 1e-6. Without a return that point
// is the answer, with it the one before the release with everything that belongs to it.
Qp out_of_reach() {
    return Qp({{1.0, 3e-11, -5e-7}, {0.0, 1.0, 0.0}}, {{0.0, 0.0}, {1e5, kInf}},
              {{0.0, 1.0}, {0.0, 1e6}, {0.0, 1.0}});
}

TEST(FeasibilityKernel, ASolveReturnsToThePointOfItsRelease) {
    const Qp q = out_of_reach();
    KernelInput in = q.input();
    in.feasibility_tolerance = 1e-6;
    const Outcome present = solve_plain(in);
    EXPECT_EQ(present.r.reason, KernelReason::kInfeasibleUncertified);
    EXPECT_EQ(present.r.x, (std::vector<double>{0.0, 1e5, 1.0}));
    EXPECT_EQ(present.r.counters.final_corrections, 1);
    EXPECT_EQ(present.r.counters.rows_released, 1);
    EXPECT_NEAR(present.r.tolerance_lower[1], 0.5e-6, 1e-10); // lowered from 0.05

    const Outcome s = solve_plain(in, {}, 0, true);
    EXPECT_EQ(s.r.status, KernelStatus::kNumericalError);
    EXPECT_EQ(s.r.reason, KernelReason::kInfeasibleUncertified);
    EXPECT_EQ(s.r.x, (std::vector<double>{0.0, 1e5, 0.0}));
    EXPECT_EQ(s.r.counters.final_corrections, 1);
    EXPECT_EQ(s.r.counters.final_corrections_repaired, 0);
    EXPECT_EQ(s.r.counters.rows_released, 1);
    EXPECT_EQ(s.r.counters.rows_unmet_kept, 1);
    EXPECT_EQ(s.r.counters.rows_unmet_kept_returned, 1);
    ASSERT_EQ(s.of(T::kReturn).size(), 1U);
    EXPECT_EQ(s.of(T::kReturn)[0].value, 1.0);
    // The labels of that point: x0 holds the first row, x1 was exchanged for the second.
    EXPECT_EQ(s.r.labels.state,
              (std::vector<S>{S::kBasic, S::kBasic, S::kNonbasic, S::kNonbasic, S::kNonbasic}));
    EXPECT_EQ(s.r.labels.side[2], Side::kLower);
    EXPECT_EQ(s.r.labels.side[4], Side::kLower);
    EXPECT_NEAR(s.r.shift[0], 1.5e-6, 1e-15); // the row is halved
    EXPECT_EQ(s.r.shift[1], 0.0);
    EXPECT_EQ(s.r.tolerance_lower[0], 0.5e-6);
    EXPECT_NEAR(s.r.tolerance_lower[1], 0.05, 1e-16); // rounded down
    // What was used is not given back.
    EXPECT_EQ(s.r.iterations, present.r.iterations);
    EXPECT_EQ(s.r.expand_step, present.r.expand_step);
    EXPECT_EQ(s.r.counters.resets_b, present.r.counters.resets_b);

    // A limit of half the iterations returns too, the iteration limit itself does not.
    const Outcome budget = solve_plain(in, {}, 4, true);
    EXPECT_EQ(budget.r.reason, KernelReason::kPhase1Budget);
    EXPECT_EQ(budget.r.counters.rows_unmet_kept_returned, 1);
    EXPECT_EQ(budget.r.labels.state, s.r.labels.state);
    EXPECT_EQ(budget.r.tolerance_lower, s.r.tolerance_lower);
    // Nor does a proof.
    in.feasibility_tolerance = 1e-9;
    const Outcome proof = solve_plain(in, {}, 0, true);
    EXPECT_EQ(proof.r.status, KernelStatus::kInfeasible);
    EXPECT_TRUE(q.proves_infeasible(proof.r.multipliers));
    EXPECT_EQ(proof.r.counters.final_corrections, 1);
    EXPECT_EQ(proof.r.counters.rows_released, 1);
    EXPECT_EQ(proof.r.counters.rows_unmet_kept, 0);
}

// The same with a crossed variable and a crossed row of its own. Both are opened at the optimum
// that follows the release. The return applies that to the labels it puts back. Where the crossed
// row counts as one value, the opened row then has the tolerance of its new sides, 1e-6 100, which
// the release had lowered to 1e-6; without a return it keeps the lowered one. Where it is read as
// two rows, the end of the range is 2^-21 beyond the caller's other side, which leaves this of the
// tolerance, with a return and without one.
TEST(FeasibilityKernel, AnOpeningAfterTheReleaseIsKeptByTheReturn) {
    const Qp q({{1.0, 3e-11, -5e-7, 0.0, 0.0},
                {0.0, 1.0, 0.0, 0.0, 0.0},
                {0.0, 0.0, 0.0, 1.0, 0.0},
                {0.0, 0.0, 0.0, 0.0, 1.0}},
               {{0.0, 0.0}, {1e5, kInf}, {-kInf, 5.0}, {100.0 + 0x1p-21, 100.0}},
               {{0.0, 1.0}, {0.0, 1e6}, {0.0, 1.0}, {1.0 + 0x1p-21, 1.0}, {0.0, 200.0}});
    KernelInput in = q.input();
    in.feasibility_tolerance = 1e-6;
    for (int setting = 0; setting < 4; ++setting) {
        const bool as_two = setting >= 2;
        const bool back = setting % 2 == 1;
        const Outcome s = solve_plain(in, {}, 0, back, as_two);
        EXPECT_EQ(s.r.reason, KernelReason::kInfeasibleUncertified);
        EXPECT_EQ(s.r.counters.rows_released, 1);
        EXPECT_EQ(s.r.counters.bounds_opened, 2);
        ASSERT_EQ(s.of(T::kOpened).size(), 2U);
        EXPECT_GT(s.of(T::kOpened)[0].iteration, s.of(T::kRelease)[0].iteration);
        EXPECT_EQ(s.r.counters.rows_unmet_kept_returned, back ? 1 : 0);
        EXPECT_EQ(s.r.x[2], back ? 0.0 : 1.0);
        EXPECT_EQ(s.r.x[3], 1.0 + 0x1p-22);
        EXPECT_NEAR(s.r.x[4], 100.0 + 0x1p-22, 1e-13);
        EXPECT_EQ(s.r.labels.state[3], S::kSuperbasic);
        EXPECT_EQ(s.r.labels.state[8], S::kSuperbasic);
        EXPECT_EQ(s.r.shift[3], 0.0);
        const double full = as_two ? 1e-6 - 0x1p-21 : back ? 1e-4 : 1e-6;
        const double expected = 0.5 * full; // the row is halved
        const bool exact = as_two || !back;
        EXPECT_NEAR(s.r.tolerance_lower[3], expected, exact ? 1e-13 : 1e-9 * expected) << setting;
        EXPECT_NEAR(s.r.tolerance_upper[3], expected, exact ? 1e-13 : 1e-8 * expected) << setting;
    }
}

// The point meets its row exactly, but at a tolerance far below the rounding error of the row the
// relative test cannot say so. Nothing can be corrected and nothing is violated: the second test
// follows the release without an iteration, and the end is final.
TEST(FeasibilityKernel, AnEndPointThatCannotBeTestedIsNotFeasible) {
    const Qp q({{1.0, 1.0}}, {{3.0, 3.0}}, {{-kInf, kInf}, {0.0, 1.0}});
    KernelInput in = q.input();
    in.feasibility_tolerance = 1e-18;
    for (const bool back : {false, true}) {
        const Outcome s = solve(in, {}, 0, back);
        EXPECT_EQ(s.r.x, (std::vector<double>{3.0, 0.0}));
        EXPECT_EQ(s.r.status, KernelStatus::kNumericalError);
        EXPECT_EQ(s.r.reason, KernelReason::kFeasibilityUncertified);
        EXPECT_EQ(s.r.iterations, 1);
        EXPECT_EQ(s.r.counters.resets_b, 0);
        EXPECT_EQ(s.r.counters.final_corrections, 2); // one for each time
        EXPECT_EQ(s.r.counters.final_corrections_repaired, 0);
        EXPECT_EQ(s.r.counters.rows_released, 1);
        EXPECT_EQ(s.r.counters.rows_unmet_kept, 0); // there was no point to save
        EXPECT_EQ(s.r.rows_beyond_tol, 0);
        EXPECT_EQ(s.r.row_violation_abs, 0.0);
        EXPECT_EQ(s.of(T::kEndPoint).size(), 2U);
    }
}

// At the largest radius below the next double x cannot leave 1: rounded to nearest, the window
// would reach 1 + 2^-52, outside the region.
TEST(FeasibilityKernel, TheTrustRegionIsNeverLeftByRounding) {
    const Qp q({{1.0}}, {{1.0 + 0x1p-52, kInf}}, {{1.0, 3.0}});
    KernelInput in = q.input();
    in.feasibility_tolerance = 1e-18;
    in.trust_radius = 1.5 * 0x1p-53;
    const Outcome s = solve(in);
    EXPECT_EQ(s.r.x, (std::vector<double>{1.0}));
    EXPECT_NE(s.r.status, KernelStatus::kFeasible);
    EXPECT_EQ(s.r.trust_region_pins, (std::vector<Index>{0}));
    in.trust_radius = 0.0;
    EXPECT_EQ(solve(in).r.x, (std::vector<double>{1.0}));
    in.trust_radius = 0x1p-52; // the end is a double and stays
    const Outcome wide = solve(in);
    EXPECT_EQ(wide.r.x, (std::vector<double>{1.0 + 0x1p-52}));
    EXPECT_TRUE(wide.r.trust_region_pins.empty());
}

// x0 stops the first step at the rate 5e-7, where the direction has size 1: counted, not refused.
TEST(FeasibilityKernel, AStopAtAWeakRateIsCounted) {
    const Qp q({{1.0, 5e-7}, {0.0, 1.0}}, {{1e-7, 1e-7}, {5.0, kInf}}, {{0.0, 10.0}, {0.0, 10.0}});
    const Outcome s = solve(q.input());
    EXPECT_EQ(s.r.counters.phase1_weak_stop, 1);
    ASSERT_EQ(s.of(T::kStep).size(), 1U);
    EXPECT_EQ(s.of(T::kStep)[0].label, 0);
    EXPECT_NEAR(s.of(T::kStep)[0].value, 0.2, 1e-9);
    EXPECT_EQ(s.r.status, KernelStatus::kInfeasible); // x1 <= 0.2 by the first row
    EXPECT_TRUE(q.proves_infeasible(s.r.multipliers));
}

// x1 moves at the rate 2^-30 and its bound limits the step, but the step ends earlier, where x0
// reaches the bound it violates. Only a side that ends the step can make it a weak stop.
TEST(FeasibilityKernel, AWeakSideThatDoesNotEndTheStepIsNotCounted) {
    const auto run = [](double upper) {
        const Qp q({{1.0, 0.0, 1.0}, {0.0, 1.0, -0x1p-30}}, {{1.0, 1.0}, {0.0, 0.0}},
                   {{-kInf, 0.0}, {0.0, upper}, {0.0, kInf}});
        KernelInput in = q.input();
        in.feasibility_tolerance = 1e-12; // small beside 2^-31
        return solve(in);
    };
    const Outcome member = run(1.0);
    ASSERT_EQ(member.of(T::kStep).size(), 1U);
    EXPECT_EQ(member.of(T::kStep)[0].label, 0);
    EXPECT_EQ(member.of(T::kStep)[0].value, 1.0);
    EXPECT_EQ(member.r.status, KernelStatus::kFeasible);
    EXPECT_EQ(member.r.counters.phase1_weak_stop, 0);

    const Outcome side = run(0x1p-31);
    ASSERT_FALSE(side.of(T::kStep).empty());
    EXPECT_EQ(side.of(T::kStep)[0].label, 1);
    EXPECT_NEAR(side.of(T::kStep)[0].value, 0.5, 2e-3);
    EXPECT_EQ(side.r.counters.phase1_weak_stop, 1);
}

// q <= 1/2 stops the step at a good rate, but only x1 = 2^-30 q kept the step short enough to end
// there: its bound is reached at 1/2 + 2^-22, and the large side of the row lets q go to about
// 1/2 + 6e-7. The side that gives the limit counts too.
TEST(FeasibilityKernel, AWeakSideThatLimitsAStepEndedByAnotherIsCounted) {
    constexpr double kFixed = 0x1p20;
    const auto run = [&](double excess) {
        const Qp q({{1.0, 0.0, 1.0, 0.0}, {0.0, 1.0, -0x1p-30, 0.0}, {0.0, 0.0, 1.0, 1.0}},
                   {{1.0, 1.0}, {0.0, 0.0}, {-kInf, kFixed + 0.5}},
                   {{-kInf, 0.0}, {0.0, 0x1p-30 * (0.5 + excess)}, {0.0, kInf}, {kFixed, kFixed}});
        KernelInput in = q.input();
        in.feasibility_tolerance = 1e-12;
        return solve(in);
    };
    for (const double excess : {0x1p-22, 0x1p-18}) { // the second does not limit the step
        const Outcome s = run(excess);
        ASSERT_FALSE(s.of(T::kStep).empty());
        EXPECT_EQ(s.of(T::kStep)[0].label, 6);
        EXPECT_NEAR(s.of(T::kStep)[0].value, 0.5, 1e-6);
        EXPECT_EQ(s.r.counters.phase1_weak_stop, excess == 0x1p-22 ? 1 : 0);
    }
}

// The second row is violated by 1e-6 and moves at the rate 1e-17: it does not stop the step, and
// it does not make the entering label ineligible.
TEST(FeasibilityKernel, AMemberWithATinyRateIsIgnored) {
    const Qp q({{1e-3, 0.5}, {1e-17, 0.5}}, {{1.0, kInf}, {1e-6, kInf}}, {{0.0, 1e4}, {0.0, 0.0}});
    const Outcome s = solve(q.input());
    ASSERT_EQ(s.r.status, KernelStatus::kInfeasible);
    ASSERT_FALSE(s.of(T::kStep).empty());
    EXPECT_NEAR(s.of(T::kStep)[0].value, 1000.0, 1e-9);
    EXPECT_NEAR(s.r.x[0], 1000.0, 1e-9);
    EXPECT_GE(s.r.counters.phase1_rt_ignored_member, 1);
    EXPECT_TRUE(q.proves_infeasible(s.r.multipliers));
}

// x2 moves at the rate 2^20, x0 at -4e-11: a small rate, but above the threshold, whatever the size
// of the direction. x0 is on its bound and stops the step at once.
TEST(FeasibilityKernel, ASideJustAboveTheRateThresholdStopsTheStep) {
    const Qp q({{1.0, 0.0, 4e-11}, {0.0, 0x1p-20, -1.0}, {0.0, 0.0, 1.0}},
               {{0.0, 0.0}, {0.0, 0.0}, {5.0, kInf}}, {{0.0, 10.0}, {-kInf, kInf}, {0.0, 10.0}});
    const Outcome s = solve(q.input());
    ASSERT_FALSE(s.of(T::kStep).empty());
    EXPECT_EQ(s.of(T::kStep)[0].label, 0);
    EXPECT_EQ(s.of(T::kStep)[0].value, 0.0);
    EXPECT_NE(s.r.status, KernelStatus::kInfeasible); // x2 = 5 with x0 = -2e-10 is acceptable
}

// The same rate towards a violated side counts in the slope and as a breakpoint.
TEST(FeasibilityKernel, AMemberJustAboveTheRateThresholdCounts) {
    const Qp q({{0x1p-20, -1.0, 0.0}, {0.0, 4e-11, 0.5}}, {{0.0, 0.0}, {1.0, kInf}},
               {{-kInf, kInf}, {0.0, 10.0}, {0.0, 0.0}});
    KernelInput in = q.input();
    in.optimality_tolerance = 1e-12;
    const Outcome s = solve(in);
    EXPECT_EQ(s.r.counters.phase1_rt_ignored_member, 0);
    EXPECT_EQ(s.r.counters.phase1_ineligible_slope, 0);
    ASSERT_FALSE(s.of(T::kStep).empty());
    EXPECT_EQ(s.of(T::kStep)[0].label, 1);
    EXPECT_EQ(s.of(T::kStep)[0].value, 10.0);
}

// ---- pricing ---------------------------------------------------------------------------------

// Variable 0 has the larger reduced cost, but all of it comes from a rate the step ignores.
// Variable 1 lowers the sum at 1.5e-11, the difference of two large rates.
TEST(FeasibilityKernel, ALabelWithoutARealDescentIsPassedOver) {
    const Qp q({{2e-11, 0.0, 0.5}, {0.0, 0.5, 0.5}, {0.0, 0.5 - 1.5e-11, 0.5}},
               {{1.0, kInf}, {1.0, kInf}, {-kInf, -1.0}}, {{0.0, 10.0}, {0.0, 10.0}, {0.0, 0.0}});
    KernelInput in = q.input();
    in.optimality_tolerance = 1e-12;
    const Outcome s = solve(in);
    const auto tried = s.of(T::kEnter);
    ASSERT_GE(tried.size(), 2U);
    EXPECT_EQ(tried[0].label, 0);
    EXPECT_EQ(tried[1].label, 1);
    ASSERT_FALSE(s.of(T::kIneligible).empty());
    EXPECT_EQ(s.of(T::kIneligible)[0].label, 0);
    ASSERT_FALSE(s.of(T::kStep).empty());
    EXPECT_EQ(s.of(T::kStep)[0].iteration, 1);
    EXPECT_NEAR(s.r.x[1], 2.0, 1e-9);
    // At the end variable 0 is all that is left: an optimum with a label passed over.
    EXPECT_EQ(s.r.status, KernelStatus::kInfeasible);
    EXPECT_EQ(s.r.counters.phase1_ineligible_slope, 2);
    // A label that was only tried is not written into the ledger.
    EXPECT_EQ(s.r.phase1_ledger.lines + s.r.phase1_ledger.unread,
              static_cast<Index>(s.of(T::kStep).size()));
    EXPECT_EQ(s.r.counters.phase1_optimum_ineligible, 1);
    EXPECT_EQ(s.r.counters.phase1_optimum_subtol, 0);
}

// x1 = 1e11 x0 and x0 >= 1 has solutions. The only descent is within the tolerance, so the phase
// ends without one, and says that it proved nothing.
TEST(FeasibilityKernel, AnOptimumIsNoProofOfInfeasibility) {
    const Qp q({{-1e11, 1.0}, {1.0, 0.0}}, {{0.0, 0.0}, {1.0, kInf}},
               {{-kInf, kInf}, {-kInf, kInf}});
    const Outcome s = solve_plain(q.input());
    EXPECT_EQ(s.r.status, KernelStatus::kNumericalError);
    EXPECT_EQ(s.r.reason, KernelReason::kInfeasibleUncertified);
    EXPECT_EQ(s.r.counters.phase1_optimum_subtol, 1);
    EXPECT_EQ(s.r.counters.phase1_optimum_ineligible, 0);
    ASSERT_EQ(s.of(T::kVerifier).size(), 1U);
    EXPECT_EQ(s.of(T::kVerifier)[0].value, 0.0);
    EXPECT_EQ(s.r.multipliers, (std::vector<double>{0.0, 0.0}));
    // What was left within the tolerance is named.
    ASSERT_EQ(s.of(T::kSubtolerance).size(), 1U);
    EXPECT_NE(s.of(T::kSubtolerance)[0].value, 0.0);
}

// ---- the resets ------------------------------------------------------------------------------

// x0 = 8 - the others, all in [0, 1]: one bound per iteration.
TEST(FeasibilityKernel, TheExpandingSequenceIsLengthenedByAReset) {
    const std::vector<Qp::Sides> box(9, {0.0, 1.0});
    const Qp q({std::vector<double>(9, 1.0)}, {{8.0, 8.0}}, box);
    const Outcome s = solve(q.input());
    ASSERT_EQ(s.r.status, KernelStatus::kFeasible);
    EXPECT_EQ(s.r.x, (std::vector<double>{1.0, 1.0, 1.0, 1.0, 1.0, 1.0, 1.0, 1.0, 0.0}));
    EXPECT_EQ(s.r.iterations, 8);
    EXPECT_EQ(s.r.counters.resets_a, 1);
    EXPECT_EQ(s.r.counters.resets_b, 0);
    EXPECT_EQ(s.r.expand_length, kExpandLength + kExpandLengthIncrement);
    EXPECT_EQ(s.r.expand_step, 3);
    for (const TraceEvent &e : s.of(T::kIteration)) {
        EXPECT_EQ(e.step, e.iteration <= 5 ? e.iteration : e.iteration - 5);
    }
    EXPECT_TRUE(s.of(T::kResetMove).empty()); // no row works beyond its side
}

// x <= 1 and x >= 1.0015 at the tolerance 1e-3. The start 1.0004 is inside the first row's
// tolerance; the row stops the first step beyond its side. At the optimum the verifier refuses
// (the gap is within its margin), the reset returns x to 1, and the second refusal is final:
// x = 1.0007 is acceptable, so nothing else would be true.
TEST(FeasibilityKernel, AResetAtAnOptimumReturnsTheRowToItsSide) {
    const Qp q({{1.0}, {1.0}}, {{-kInf, 1.0}, {1.0015, kInf}}, {{0.0, 10.0}});
    KernelInput in = q.input();
    in.feasibility_tolerance = 1e-3;
    KernelStart start;
    start.x = {1.0004};
    const Outcome s = solve_plain(in, start);
    EXPECT_EQ(s.r.status, KernelStatus::kNumericalError);
    EXPECT_EQ(s.r.reason, KernelReason::kInfeasibleUncertified);
    EXPECT_EQ(s.r.iterations, 2);
    EXPECT_EQ(s.r.counters.resets_b, 1);
    EXPECT_EQ(s.r.counters.exit_tests_reevaluated, 1);
    EXPECT_EQ(s.r.counters.expand_reset_partial_zero, 0);
    EXPECT_EQ(s.r.counters.expand_reset_partial_cut, 0);
    EXPECT_EQ(s.r.expand_step, 0);
    EXPECT_EQ(s.r.expand_length, kExpandLength);
    EXPECT_NEAR(s.r.x[0], 1.0, 1e-15);
    EXPECT_NEAR(s.r.shift[0], 0.0, 1e-15);
    // The minimum step: 0.49 / 5 of the tolerance.
    ASSERT_EQ(s.of(T::kStep).size(), 1U);
    EXPECT_NEAR(s.of(T::kStep)[0].value, 0.98e-4, 1e-12);
    // The verifier is asked before the reset.
    std::vector<T> order;
    for (const TraceEvent &e : s.trace) {
        if (e.kind == T::kVerifier || e.kind == T::kReset || e.kind == T::kResetMove) {
            order.push_back(e.kind);
        }
    }
    EXPECT_EQ(order, (std::vector<T>{T::kVerifier, T::kReset, T::kResetMove, T::kVerifier}));
}

// The same with a third row x + y >= 1.0009. While x is beyond its side it holds within the
// tolerance of the sequence (0.4 of 0.6 tolerances); after the reset 0.9 tolerances are missing,
// more than the 0.5 it begins with again. So the violations are read anew, and y closes the gap.
TEST(FeasibilityKernel, AfterAResetTheViolationsAreReadAnew) {
    const Qp q({{1.0, 0.0}, {1.0, 0.0}, {1.0, 1.0}}, {{-kInf, 1.0}, {1.0015, kInf}, {1.0009, kInf}},
               {{0.0, 10.0}, {0.0, 1.0}});
    KernelInput in = q.input();
    in.feasibility_tolerance = 1e-3;
    KernelStart start;
    start.x = {1.0004, 0.0};
    const Outcome s = solve_plain(in, start);
    EXPECT_EQ(s.r.reason, KernelReason::kInfeasibleUncertified);
    EXPECT_EQ(s.r.counters.resets_b, 1);
    EXPECT_NEAR(s.r.x[0], 1.0, 1e-15);
    EXPECT_NEAR(s.r.x[1], 9e-4, 1e-12);
}

// The same with a variable that follows x at the rate 1/64 and starts on a bound. On the way back
// it reaches that bound when x is at its start again, and stops the correction; both sides alike.
TEST(FeasibilityKernel, AVariableOnItsWayToABoundLimitsAReset) {
    const double x0 = 1.0004;
    for (const double sign : {1.0, -1.0}) {
        const double side = -sign * (0x1p-6 * x0);
        const Qp q({{1.0, 0.0}, {1.0, 0.0}, {-sign * 0x1p-6, 1.0}},
                   {{-kInf, 1.0}, {1.0015, kInf}, {side, side}},
                   {{0.0, 10.0}, sign > 0.0 ? Qp::Sides{0.0, 10.0} : Qp::Sides{-10.0, 0.0}});
        KernelInput in = q.input();
        in.feasibility_tolerance = 1e-3;
        KernelStart start;
        start.x = {x0, 0.0};
        const Outcome s = solve_plain(in, start);
        EXPECT_EQ(s.r.reason, KernelReason::kInfeasibleUncertified);
        EXPECT_EQ(s.r.counters.resets_b, 2);
        EXPECT_EQ(s.r.counters.expand_reset_partial_zero + s.r.counters.expand_reset_partial_cut,
                  2);
        EXPECT_GE(s.r.counters.expand_reset_partial_cut, 1);
        ASSERT_FALSE(s.of(T::kResetMove).empty());
        EXPECT_NEAR(s.of(T::kResetMove)[0].value, 0.98e-4 / (0.98e-4 + 4e-4), 1e-3);
        EXPECT_NEAR(s.r.x[0], x0, 1e-9);
    }
}

// At the rate 2^-23 the correction by 4.98e-4 would move the variable by 6e-11, which is less than
// 2^-12 of the smallest tolerance (5e-4): it does not limit the correction. It is 1.2e-11 inside
// its bound by then, so it is put on the bound, and what is left of its way is too short a shift
// for a second reset.
TEST(FeasibilityKernel, AVariableThatHardlyMovesDoesNotLimitAReset) {
    const double x0 = 1.0004;
    for (const double sign : {1.0, -1.0}) {
        const double side = -sign * (0x1p-23 * x0);
        const Qp q({{1.0, 0.0}, {1.0, 0.0}, {-sign * 0x1p-23, 1.0}},
                   {{-kInf, 1.0}, {1.0015, kInf}, {side, side}},
                   {{0.0, 10.0}, sign > 0.0 ? Qp::Sides{0.0, 10.0} : Qp::Sides{-10.0, 0.0}});
        KernelInput in = q.input();
        in.feasibility_tolerance = 1e-3;
        KernelStart start;
        start.x = {x0, 0.0};
        const Outcome s = solve_plain(in, start);
        EXPECT_EQ(s.r.reason, KernelReason::kInfeasibleUncertified);
        EXPECT_EQ(s.r.counters.resets_b, 1);
        EXPECT_EQ(s.r.counters.expand_reset_partial_zero, 0);
        EXPECT_EQ(s.r.counters.expand_reset_partial_cut, 0);
        ASSERT_EQ(s.of(T::kResetMove).size(), 1U);
        EXPECT_EQ(s.of(T::kResetMove)[0].value, 1.0);
        EXPECT_NEAR(s.r.x[0], 1.0, 1e-15);
        EXPECT_EQ(s.r.x[1], 0.0);
        EXPECT_NEAR(std::abs(s.r.shift[2]), 0.5 * 4e-4 * 0x1p-23, 1e-14);
    }
}

// ---- infeasible problems ---------------------------------------------------------------------

TEST(FeasibilityKernel, ProvesInfeasibility) {
    const Qp box({{1.0, 1.0}}, {{10.0, 10.0}}, {{0.0, 4.0}, {0.0, 1.0}});
    const Qp rows({{1.0, -1.0}, {-1024.0, 1024.0}}, {{1.0, kInf}, {1024.0, kInf}},
                  {{0.0, 10.0}, {0.0, 10.0}});
    for (const Qp *q : {&box, &rows}) {
        const Outcome s = solve(q->input());
        ASSERT_EQ(s.r.status, KernelStatus::kInfeasible);
        EXPECT_EQ(s.r.reason, KernelReason::kFarkasCertificate);
        EXPECT_TRUE(q->proves_infeasible(s.r.multipliers));
        EXPECT_EQ(s.r.counters.resets_b, 0);
    }
}

// The verifier reads an inequality row as a'x <= b with a weight that is not negative. So a row
// whose lower side is needed has to be handed to it turned round: -a'x <= -lower with the weight
// -y. Here x0 + x1 is at most 2 and the row asks for 3 or more; its upper side is no help.
TEST(FeasibilityKernel, AProofCanNeedTheLowerSideOfARow) {
    const Qp q({{1.0, 1.0}}, {{3.0, 5.0}}, {{0.0, 1.0}, {0.0, 1.0}});
    const Outcome s = solve(q.input());
    ASSERT_EQ(s.r.status, KernelStatus::kInfeasible);
    EXPECT_EQ(s.r.reason, KernelReason::kFarkasCertificate);
    EXPECT_LT(s.r.multipliers[0], 0.0);
    EXPECT_TRUE(q.proves_infeasible(s.r.multipliers));
}

// With h = 2^-31 and v = 2^-21: 1024 x0 + x1 <= 1.5 v and -1024 x0 + x1 >= 0, x1 >= 0.9 v, and x0
// has bounds that cross by 2h. x0 = 0, x1 = 0.9 v is a solution. At x0 = h, where phase 1 starts,
// both rows are violated and every x1 violates them by 0.5 v together: an optimum of phase 1 with
// the multipliers 1 and -1, which the verifier refuses, and the pair is opened. If the second row
// were handed over as -1024 x0 + x1 <= 0 with the weight 1, the sum 2 x1 <= 1.5 v would be a
// contradiction to 2 x1 >= 1.8 v, by seven times the margin.
TEST(FeasibilityKernel, ALowerSideIsNotReadAsAnUpperOne) {
    constexpr double v = 0x1p-21;
    const Qp q({{1024.0, 1.0}, {-1024.0, 1.0}}, {{-kInf, 1.5 * v}, {0.0, kInf}},
               {{0x1p-30, 0.0}, {0.9 * v, 1.0}});
    const Outcome s = solve(q.input());
    ASSERT_EQ(s.r.status, KernelStatus::kFeasible);
    EXPECT_EQ(s.r.counters.bounds_opened, 1);
    const auto asked = s.of(T::kVerifier);
    ASSERT_FALSE(asked.empty());
    EXPECT_EQ(asked[0].value, 0.0);
    EXPECT_EQ(s.r.multipliers, (std::vector<double>{0.0, 0.0}));
}

TEST(FeasibilityKernel, CrossedBoundsEndBeforeAnythingRuns) {
    Qp q = three_terms();
    q.lower[1] = 3.0 + 1e-8;
    KernelStart start;
    start.x = {-7.0, 9.0, 0.5}; // returned as it is, although outside the box
    Outcome s = solve(q.input(), start);
    EXPECT_EQ(s.r.status, KernelStatus::kInfeasible);
    EXPECT_EQ(s.r.reason, KernelReason::kCrossedBounds);
    EXPECT_EQ(s.r.label, 1);
    EXPECT_EQ(s.r.x, start.x);
    EXPECT_EQ(s.r.multipliers, (std::vector<double>{0.0}));
    EXPECT_TRUE(s.trace.empty());
    EXPECT_EQ(s.r.iterations, 0);
    q = three_terms();
    q.row_lower[0] = 10.0 + 1e-7;
    s = solve(q.input());
    EXPECT_EQ(s.r.reason, KernelReason::kCrossedBounds);
    EXPECT_EQ(s.r.label, 3);
    EXPECT_EQ(s.r.x, (std::vector<double>{0.0, 0.0, 0.0}));
}

// One variable whose bounds cross within the tolerance, and one row whose side is a times one of
// the two bounds: x at that bound satisfies the row. At the value between the bounds the row is off
// by |a| gap / 2: 1.5e-7 or more where the factor is 1e3 or more, and at most 4.5e-10 where it is
// 1, against 1e-9 and a rounding term below 3e-9. So the pair is opened for 3 bounds, 2 gaps, 4
// factors, and the equality at either bound or the inequality at the one it points away from. Where
// the bound is not 0, phase 1 accepts that value (its tolerance grows with the side), and the
// release leads to the opening.
TEST(FeasibilityKernel, ANearPairIsOpenedWhereItsValueWillNotDo) {
    int cases = 0;
    int opened = 0;
    for (const double base : {0.0, 1.0, -5.0}) {
        for (const double gap : {3e-10, 9e-10}) {
            for (const double a : {1.0, -1.0, 1e3, -1e3, 1e6, -1e6}) {
                for (const bool at_upper : {false, true}) {
                    for (const bool equality : {false, true}) {
                        const double u = base - gap;
                        const double b = a * (at_upper ? u : base);
                        const Qp q({{a}}, {{equality ? b : -kInf, b}}, {{base, u}});
                        const Outcome s = solve(q.input());
                        ++cases;
                        EXPECT_EQ(s.r.status, KernelStatus::kFeasible)
                            << base << " " << gap << " " << a << " " << b;
                        ASSERT_EQ(s.r.snapped.size(), 1U);
                        EXPECT_EQ(s.r.counters.bounds_snapped, 1);
                        EXPECT_EQ(s.r.x[0], s.r.snapped[0].value);
                        EXPECT_LE(s.r.snapped[0].above_upper, gap * (1.0 + 1e-5));
                        EXPECT_LE(s.r.snapped[0].below_lower, gap * (1.0 + 1e-5));
                        EXPECT_EQ(s.r.snapped[0].opened, s.r.counters.bounds_opened == 1);
                        if (s.r.snapped[0].opened) {
                            ++opened;
                            EXPECT_GE(std::abs(a), 1e3);
                            EXPECT_TRUE(base == 0.0 || s.r.counters.rows_released == 1);
                            EXPECT_NEAR(s.r.x[0], b / a, 1e-12);
                        } else {
                            EXPECT_EQ(s.r.snapped[0].value, 0.5 * base + 0.5 * u);
                        }
                    }
                }
            }
        }
    }
    EXPECT_EQ(cases, 144);
    EXPECT_EQ(opened, 72);
}

// All pairs are opened together, and the iteration goes on where it was: one variable alone cannot
// reach the row, and the third is not needed.
TEST(FeasibilityKernel, SeveralNearPairsAreOpenedTogether) {
    const double u = -0.9e-9;
    const Qp q({{1000.0, -1000.0, 0.0}}, {{-kInf, -0.8e-6}}, {{0.0, u}, {0.0, u}, {0.0, u}});
    const Outcome s = solve(q.input());
    ASSERT_EQ(s.r.status, KernelStatus::kFeasible);
    EXPECT_EQ(s.r.counters.bounds_opened, 3);
    EXPECT_EQ(s.of(T::kOpened).size(), 3U);
    EXPECT_EQ(s.r.x[0], u);
    EXPECT_NEAR(s.r.x[1], -0.1e-9, 1e-12);
    EXPECT_EQ(s.r.x[2], 0.5 * u);
    EXPECT_EQ(s.r.labels.state[2], S::kSuperbasic);
    EXPECT_EQ(s.of(T::kStep).size(), 2U);
    EXPECT_EQ(s.r.counters.resets_a + s.r.counters.resets_b, 0);
    for (const TraceEvent &e : s.of(T::kIteration)) {
        EXPECT_EQ(e.step, e.iteration);
    }
}

// x is between 0 and -0.9e-9, starts halfway, and the row asks for -0.6e-9 or less.
Qp narrow_pair() { return Qp({{1000.0}}, {{-kInf, -0.6e-6}}, {{0.0, -0.9e-9}}); }

// Opened, a variable still stays in the trust region around the value it has had.
TEST(FeasibilityKernel, AnOpenedPairStaysInTheTrustRegion) {
    const double v = 0.5 * -0.9e-9;
    const Qp q = narrow_pair();
    KernelInput in = q.input();
    in.trust_radius = 0.2e-9;
    const Outcome reached = solve(in);
    EXPECT_EQ(reached.r.status, KernelStatus::kFeasible);
    EXPECT_EQ(reached.r.counters.bounds_opened, 1);
    EXPECT_NEAR(reached.r.x[0], -0.6e-9, 1e-12);

    // The row can be met in the whole range, so its end in the trust region proves nothing.
    in.trust_radius = 0.1e-9;
    const Outcome cut_off = solve(in);
    EXPECT_EQ(cut_off.r.reason, KernelReason::kInfeasibleUncertified);
    EXPECT_EQ(cut_off.r.counters.bounds_opened, 1);
    EXPECT_EQ(cut_off.of(T::kStep).size(), 1U);
    EXPECT_EQ(cut_off.r.x[0], v - 0.1e-9);

    // Nothing to open: the end at once.
    in.trust_radius = 0.0;
    const Outcome pinned = solve(in);
    EXPECT_EQ(pinned.r.reason, KernelReason::kInfeasibleUncertified);
    EXPECT_EQ(pinned.r.counters.bounds_opened, 0);
    EXPECT_EQ(pinned.r.iterations, 1);
    EXPECT_EQ(pinned.r.x[0], v);
}

TEST(FeasibilityKernel, ANearPairFarFromTheRowIsProvedInfeasible) {
    const Qp q({{1.0}}, {{-kInf, 0.0}}, {{1.0, 1.0 - 1e-10}});
    const Outcome s = solve(q.input());
    EXPECT_EQ(s.r.status, KernelStatus::kInfeasible);
    EXPECT_EQ(s.r.reason, KernelReason::kFarkasCertificate);
}

// ---- the budget ------------------------------------------------------------------------------

TEST(FeasibilityKernel, RunsExactlyTheAllowedIterations) {
    const Qp q = three_terms(); // needs 3
    struct Expected {
        Index limit;
        KernelStatus status;
        KernelReason reason;
        Index iterations;
    };
    for (const Expected &e : {
             Expected{1, KernelStatus::kIterationLimit, KernelReason::kIterationCap, 1},
             Expected{2, KernelStatus::kIterationLimit, KernelReason::kPhase1Budget, 1},
             Expected{3, KernelStatus::kIterationLimit, KernelReason::kPhase1Budget, 1},
             Expected{5, KernelStatus::kIterationLimit, KernelReason::kPhase1Budget, 2},
             Expected{6, KernelStatus::kFeasible, KernelReason::kNone, 3},
         }) {
        const Outcome s = solve(q.input(), {}, e.limit);
        EXPECT_EQ(s.r.status, e.status) << e.limit;
        EXPECT_EQ(s.r.reason, e.reason) << e.limit;
        EXPECT_EQ(s.r.iterations, e.iterations) << e.limit;
        EXPECT_EQ(s.r.iteration_cap, e.limit);
        // Whatever ended the solve, the point is in the box.
        EXPECT_LE(s.r.x[0], 4.0);
    }
    EXPECT_EQ(solve(q.input()).r.iteration_cap, 500);
    const Qp wide({std::vector<double>(100, 1.0)}, {{-kInf, 1.0}},
                  std::vector<Qp::Sides>(100, {0.0, 1.0}));
    EXPECT_EQ(solve(wide.input()).r.iteration_cap, 1005); // 5 (100 + 1 + 100)
}

// ---- the stop flag ---------------------------------------------------------------------------

TEST(FeasibilityKernel, AStopEndsTheSolveBeforeTheNextIteration) {
    const Qp q = three_terms(); // needs 3
    const Outcome whole = solve(q.input());
    ASSERT_EQ(whole.r.iterations, 3);
    for (const Index during : {0, 1, 2, 3}) { // 0: set before the call
        std::atomic<bool> stop{during == 0};
        KernelOptions o;
        o.stop = &stop;
        o.trace = [&](const TraceEvent &e) {
            if (e.kind == T::kIteration && e.iteration == during) {
                stop = true;
            }
        };
        const KernelResult r = find_feasible_point(q.input(), {}, o);
        EXPECT_EQ(end_defect(q.input(), r), "") << during;
        EXPECT_EQ(r.iterations, during);
        if (during == 3) { // the iteration that has begun finds the end
            EXPECT_EQ(r.status, KernelStatus::kFeasible);
            EXPECT_EQ(r.x, whole.r.x);
            continue;
        }
        EXPECT_EQ(r.status, KernelStatus::kIterationLimit) << during;
        EXPECT_EQ(r.reason, KernelReason::kStopRequested) << during;
        // The point and the labels are a start for the next solve.
        const Outcome next = solve(q.input(), {StartKind::kWarm, r.x, r.labels});
        EXPECT_EQ(next.r.status, KernelStatus::kFeasible) << during;
    }
}

TEST(FeasibilityKernel, ADeadlineInThePastEndsAtTheFirstPoll) {
    const Qp q({{1.0, 1.0}}, {{10.0, 10.0}}, {{0.0, 10.0}, {0.0, 10.0}});
    KernelOptions o;
    o.deadline = std::chrono::steady_clock::now() - std::chrono::seconds(1);
    const KernelResult r = find_feasible_point(q.input(), {}, o);
    EXPECT_EQ(end_defect(q.input(), r), "");
    EXPECT_EQ(r.status, KernelStatus::kIterationLimit);
    EXPECT_EQ(r.reason, KernelReason::kTimeLimit);
    EXPECT_EQ(r.iterations, 0);
    ASSERT_EQ(r.x.size(), 2U);
    EXPECT_GE(r.x[0], 0.0);
    EXPECT_LE(r.x[0], 10.0);
    EXPECT_GE(r.x[1], 0.0);
    EXPECT_LE(r.x[1], 10.0);
    EXPECT_EQ(r.labels.state.size(), 3U);
    EXPECT_EQ(r.labels.side.size(), 3U);
}

TEST(FeasibilityKernel, ADeadlineInTheFutureChangesNothing) {
    const Qp q = three_terms();
    KernelOptions o;
    o.deadline = std::chrono::steady_clock::now() + std::chrono::hours(1);
    const KernelResult base = find_feasible_point(q.input(), {});
    const KernelResult with = find_feasible_point(q.input(), {}, o);
    EXPECT_EQ(with.status, base.status);
    EXPECT_EQ(with.reason, base.reason);
    EXPECT_EQ(with.x, base.x);
    EXPECT_EQ(with.labels.state, base.labels.state);
    EXPECT_EQ(with.labels.side, base.labels.side);
    EXPECT_EQ(with.shift, base.shift);
    EXPECT_EQ(with.tolerance_lower, base.tolerance_lower);
    EXPECT_EQ(with.tolerance_upper, base.tolerance_upper);
    EXPECT_EQ(with.multipliers, base.multipliers);
    EXPECT_EQ(with.row_multipliers, base.row_multipliers);
    EXPECT_EQ(with.bound_multipliers, base.bound_multipliers);
    EXPECT_EQ(with.multiplier_state, base.multiplier_state);
    EXPECT_EQ(with.held_by, base.held_by);
    EXPECT_EQ(with.iterations, base.iterations);
    EXPECT_EQ(with.iteration_cap, base.iteration_cap);
    hven::test_support::expect_same_counts(with.counters, base.counters, "counters");
    hven::test_support::expect_same_members(hven::test_support::members(with.optimality),
                                            hven::test_support::members(base.optimality),
                                            "optimality");
}

// ---- the start -------------------------------------------------------------------------------

TEST(FeasibilityKernel, AValueThatIsNotFiniteStartsAtZero) {
    const Qp q({{1.0, 1.0, 1.0}}, {{-kInf, 100.0}}, {{-1.0, 1.0}, {2.0, 3.0}, {-1.0, 1.0}});
    KernelStart start;
    start.x = {std::numeric_limits<double>::quiet_NaN(), -kInf, 7.0};
    const Outcome s = solve(q.input(), start);
    ASSERT_EQ(s.r.status, KernelStatus::kFeasible);
    EXPECT_EQ(s.r.x, (std::vector<double>{0.0, 2.0, 1.0}));
    EXPECT_EQ(s.r.counters.seed_nonfinite, 2);
}

TEST(FeasibilityKernel, ASeededVariableStartsExactlyOnItsBound) {
    const Qp q({{1.0, 1.0}}, {{-kInf, 100.0}}, {{0.1, 0.7}, {-10.0, 10.0}});
    KernelStart start;
    start.kind = StartKind::kSeeded;
    start.x = {0.3, 0.0};
    start.labels = {{S::kNonbasic, S::kNonbasic, S::kBasic},
                    {Side::kUpper, Side::kUpper, Side::kLower}};
    const Outcome s = solve(q.input(), start);
    ASSERT_EQ(s.r.status, KernelStatus::kFeasible);
    EXPECT_EQ(s.r.x, (std::vector<double>{0.7, 10.0}));

    // A bound beyond the trust region is not held.
    KernelInput in = q.input();
    in.trust_radius = 1.0;
    const Outcome cut = solve(in, start);
    ASSERT_EQ(cut.r.status, KernelStatus::kFeasible);
    EXPECT_EQ(cut.r.x, (std::vector<double>{0.7, 0.0}));
    EXPECT_EQ(cut.r.labels.state[1], S::kSuperbasic);
}

// Neither is a side that does not exist, of a variable or of a row; nothing is moved to the side
// that does.
TEST(FeasibilityKernel, ASeededLabelAtASideThatDoesNotExistIsNotHeld) {
    const Qp q({{1.0, 1.0}}, {{-kInf, 100.0}}, {{-kInf, 5.0}, {-10.0, 10.0}});
    KernelStart start;
    start.kind = StartKind::kSeeded;
    start.x = {1.0, 0.0};
    start.labels = {{S::kNonbasic, S::kSuperbasic, S::kNonbasic},
                    {Side::kLower, Side::kLower, Side::kLower}};
    const Outcome s = solve(q.input(), start);
    ASSERT_EQ(s.r.status, KernelStatus::kFeasible);
    EXPECT_EQ(s.r.x, (std::vector<double>{1.0, 0.0}));
    EXPECT_EQ(s.r.labels.state, (std::vector<S>{S::kSuperbasic, S::kSuperbasic, S::kBasic}));

    // The labels of a warm start are a complete set: there the side that exists is taken.
    start.kind = StartKind::kWarm;
    start.labels = {{S::kNonbasic, S::kSuperbasic, S::kBasic},
                    {Side::kLower, Side::kLower, Side::kLower}};
    const Outcome warm = solve(q.input(), start);
    ASSERT_EQ(warm.r.status, KernelStatus::kFeasible);
    EXPECT_EQ(warm.r.x, (std::vector<double>{5.0, 0.0}));
    EXPECT_EQ(warm.r.labels.state[0], S::kNonbasic);
    EXPECT_EQ(warm.r.labels.side[0], Side::kUpper);
}

// One basis layer over several solves. Its condition record is from the first; only the labels of
// an earlier solve are held against it, and then the third variable takes the place of the second,
// whose pivot has become 2^-10.
TEST(FeasibilityKernel, OnlyAWarmStartIsComparedWithTheConditionRecord) {
    const std::vector<Qp::Sides> free(3, {-kInf, kInf});
    const Qp good({{1.0, 0.0, 1.0}, {0.0, 1.0, 1.0}}, {{0.0, 0.0}, {0.0, 0.0}}, free);
    const Qp poor({{1.0, 0.0, 1.0}, {0.0, 0x1p-10, 1.0}}, {{0.0, 0.0}, {0.0, 0.0}}, free);
    const std::vector<S> first{S::kBasic, S::kBasic, S::kSuperbasic, S::kNonbasic, S::kNonbasic};
    KernelStart seeded;
    seeded.kind = StartKind::kSeeded;
    seeded.labels = {{S::kSuperbasic, S::kSuperbasic, S::kSuperbasic, S::kNonbasic, S::kNonbasic},
                     std::vector<Side>(5, Side::kLower)};
    KernelStart warm;
    warm.kind = StartKind::kWarm;
    warm.labels = {first, std::vector<Side>(5, Side::kLower)};

    struct Second {
        const Qp &problem;
        KernelStart start;
        Index rebases;
    };
    for (const Second &c : {Second{poor, {}, 0}, Second{poor, warm, 1}, Second{good, {}, 0},
                            Second{good, seeded, 0}}) {
        hven::detail::basis::BasisLayer layer;
        const KernelResult r = find_feasible_point(good.input(), {}, {}, layer);
        ASSERT_EQ(r.status, KernelStatus::kFeasible);
        ASSERT_EQ(r.labels.state, first);
        ASSERT_EQ(layer.condition_record(), 1.0);
        const KernelResult second = find_feasible_point(c.problem.input(), c.start, {}, layer);
        ASSERT_EQ(second.status, KernelStatus::kFeasible);
        EXPECT_EQ(second.layer.rebases, c.rebases);
        EXPECT_EQ(second.layer.rebases_rejected, 0);
        EXPECT_EQ(layer.condition_record(), 1.0);
        if (c.rebases == 1) {
            EXPECT_EQ(second.labels.state[1], S::kSuperbasic);
            EXPECT_EQ(second.labels.state[2], S::kBasic);
        }
    }
}

TEST(FeasibilityKernel, AWarmStartKeepsItsLabelsAndNoShift) {
    const Qp q = three_terms();
    const Outcome cold = solve(q.input());
    KernelStart start;
    start.kind = StartKind::kWarm;
    start.x = cold.r.x;
    start.labels = cold.r.labels;
    const Outcome warm = solve(q.input(), start);
    ASSERT_EQ(warm.r.status, KernelStatus::kFeasible);
    EXPECT_EQ(warm.r.iterations, 1);
    EXPECT_EQ(warm.r.x, cold.r.x);
    EXPECT_EQ(warm.r.labels.state, cold.r.labels.state);
    EXPECT_EQ(warm.r.shift, (std::vector<double>{0.0}));
}

TEST(FeasibilityKernel, RefusesAStartThatDoesNotFit) {
    const Qp q = three_terms();
    KernelStart start;
    start.x = {0.0};
    EXPECT_THROW((void)solve(q.input(), start), std::invalid_argument);
    start.x.clear();
    start.kind = StartKind::kSeeded;
    EXPECT_THROW((void)solve(q.input(), start), std::invalid_argument);
    EXPECT_THROW((void)solve(q.input(), {}, -1), std::invalid_argument);
}

TEST(FeasibilityKernel, AProblemWithoutRowsIsFeasible) {
    const Qp q({}, {}, {{1.0, 2.0}, {-kInf, kInf}});
    const Outcome s = solve(q.input());
    ASSERT_EQ(s.r.status, KernelStatus::kFeasible);
    EXPECT_EQ(s.r.x, (std::vector<double>{1.0, 0.0}));
    EXPECT_EQ(s.r.labels.state, (std::vector<S>{S::kNonbasic, S::kSuperbasic}));
    EXPECT_EQ(s.r.superbasics, 1);
    EXPECT_EQ(s.r.end_row, -1);
    EXPECT_EQ(s.of(T::kEndPoint).size(), 1U);

    KernelStart start;
    start.kind = StartKind::kWarm;
    start.labels = {{S::kNonbasic, S::kBasic}, {Side::kLower, Side::kLower}};
    EXPECT_THROW((void)solve(q.input(), start), std::invalid_argument);
}

TEST(FeasibilityKernel, RefusesAWarmStartWithTooManyBasicLabels) {
    const Qp q = three_terms();
    KernelStart start;
    start.kind = StartKind::kWarm;
    start.labels = {{S::kBasic, S::kBasic, S::kNonbasic, S::kNonbasic},
                    std::vector<Side>(4, Side::kLower)};
    EXPECT_THROW((void)solve(q.input(), start), std::invalid_argument);
}

// ---- data at the ends of the range -----------------------------------------------------------

TEST(FeasibilityKernel, ARowWhoseScaleWasLimitedIsSolved) {
    const Qp q({{1e-20}}, {{-kInf, 1e300}}, {{0.0, 1.0}});
    KernelInput in = q.input();
    in.infinite_bound = kInf;
    const Outcome s = solve(in);
    EXPECT_EQ(s.r.status, KernelStatus::kFeasible);
    EXPECT_EQ(s.r.counters.rows_scale_clamped, 1);
}

// Start and target of x are finite, the way between them is not.
TEST(FeasibilityKernel, APhase0StepThatOverflowsEndsTheSolve) {
    const Qp q({{1.0}}, {{1e308, 1e308}}, {{-kInf, kInf}});
    KernelInput in = q.input();
    in.infinite_bound = kInf;
    KernelStart start;
    start.x = {-1.7e308};
    const Outcome s = solve(in, start);
    EXPECT_EQ(s.r.status, KernelStatus::kNumericalError);
    EXPECT_EQ(s.r.reason, KernelReason::kBasis);
    EXPECT_EQ(s.r.basis_reason, BasisReason::kNonfiniteSolve);
    EXPECT_EQ(s.r.iterations, 0);
    EXPECT_EQ(s.r.x, start.x);
}

// The working row asks for x = 1e310: the basis gives x up, and phase 1 has nothing to go on with.
// The end is named after the cause, but not the end of the next solve with the same basis layer.
TEST(FeasibilityKernel, AnEndAfterAColumnWasLostToAnOverflowSaysSo) {
    const Qp q({{1e-300}}, {{1e10, 1e10}}, {{-kInf, kInf}});
    hven::detail::basis::BasisLayer layer;
    const KernelResult lost = find_feasible_point(q.input(), {}, {}, layer);
    EXPECT_EQ(lost.status, KernelStatus::kNumericalError);
    EXPECT_EQ(lost.reason, KernelReason::kBasis);
    EXPECT_EQ(lost.basis_reason, BasisReason::kNonfiniteSolve);
    EXPECT_EQ(lost.iterations, 1);
    EXPECT_GE(lost.factor.repair_nonfinite_removed, 1);

    const Qp other = narrow_pair();
    KernelInput in = other.input();
    in.trust_radius = 0.1e-9;
    EXPECT_EQ(find_feasible_point(in, {}, {}, layer).reason, KernelReason::kInfeasibleUncertified);
}

// Nine terms of 1.7e308 / 4 overflow, although every x is finite: the row's activity must not be
// compared with anything.
TEST(FeasibilityKernel, ARowWhoseActivityOverflowsEndsTheSolve) {
    const Qp q({{1.0, 1.0, 1.0, 1.0, 1.0, 1.0, 1.0, 1.0, 1.0}}, {{-kInf, 0.0}},
               std::vector<Qp::Sides>(9, {-kInf, kInf}));
    KernelInput in = q.input();
    in.infinite_bound = kInf;
    KernelStart start;
    start.x.assign(9, 1.7e308);
    const Outcome s = solve(in, start);
    EXPECT_EQ(s.r.status, KernelStatus::kNumericalError);
    EXPECT_EQ(s.r.reason, KernelReason::kBasis);
    EXPECT_EQ(s.r.basis_reason, BasisReason::kNonfiniteSolve);
    EXPECT_EQ(s.r.iterations, 0);
    EXPECT_EQ(s.r.x, start.x);
}

// q moves x_0 .. x_7 with it, and at the end of its first step the row with nine terms overflows.
// The point is that of the step, and the labels fit it: a q that has left its side and has no bound
// at the new value is free, and the slack it would replace is still basic; a q that ended the step
// itself is on its bound.
TEST(FeasibilityKernel, AStepAfterWhichARowOverflowsIsKept) {
    constexpr double kFar = 0.85e308; // 9 / 4 of it is 1.9e308
    constexpr double kNear = 0.82e308;
    constexpr std::size_t kFollowers = 8;
    std::vector<std::vector<double>> rows(kFollowers + 2, std::vector<double>(kFollowers + 1, 0.0));
    std::vector<Qp::Sides> sides(kFollowers, {0.0, 0.0});
    for (std::size_t i = 0; i < kFollowers; ++i) {
        rows[i][i] = 1.0;
        rows[i][kFollowers] = -1.0;
    }
    rows[kFollowers].assign(kFollowers + 1, 1.0);
    sides.push_back({-1e300, kInf});
    rows[kFollowers + 1][kFollowers] = 1.0;
    sides.push_back({kFar, kInf});
    for (const double lower : {0.0, -1.0}) { // held at 0, or free there
        for (const double upper : {kInf, kNear}) {
            std::vector<Qp::Sides> box(kFollowers, {-kInf, kInf});
            box.push_back({lower, upper});
            const Qp q(rows, sides, box);
            KernelInput in = q.input();
            in.infinite_bound = kInf;
            const Outcome s = solve(in);
            EXPECT_EQ(s.r.status, KernelStatus::kNumericalError);
            EXPECT_EQ(s.r.reason, KernelReason::kBasis);
            EXPECT_EQ(s.r.basis_reason, BasisReason::kNonfiniteSolve);
            EXPECT_EQ(s.r.iterations, 1);
            EXPECT_TRUE(s.of(T::kStep).empty()); // it is not complete
            EXPECT_TRUE(s.of(T::kExchange).empty());
            const double value = upper == kInf ? kFar : kNear;
            for (const double v : s.r.x) {
                EXPECT_NEAR(v, value, 1e-12 * value);
            }
            if (upper == kInf) {
                EXPECT_EQ(s.r.labels.state[kFollowers], S::kSuperbasic);
            } else {
                EXPECT_EQ(s.r.x[kFollowers], kNear);
                EXPECT_EQ(s.r.labels.state[kFollowers], S::kNonbasic);
                EXPECT_EQ(s.r.labels.side[kFollowers], Side::kUpper);
            }
            EXPECT_EQ(s.r.labels.state.back(), S::kBasic); // the slack of the last row
            EXPECT_EQ(std::count(s.r.labels.state.begin(), s.r.labels.state.end(), S::kBasic),
                      static_cast<std::ptrdiff_t>(kFollowers + 2));
            // Labels and point make a start.
            KernelStart again;
            again.kind = StartKind::kWarm;
            again.labels = s.r.labels;
            again.x = s.r.x;
            const Outcome t = solve(in, again);
            EXPECT_EQ(t.r.basis_reason, BasisReason::kNonfiniteSolve);
            EXPECT_EQ(t.r.labels.state, s.r.labels.state);
        }
    }
}

// Three rows x_i <= 0 with x_i >= 1.7e308 prove by a gap of 2.55e308 that there is no point, but
// the margin the tolerance asks for is 5.1e308, more than a double holds. Cut off at the largest
// double it would be passed.
TEST(FeasibilityKernel, AMarginThatOverflowsProvesNothing) {
    const Qp q({{1.0, 0.0, 0.0}, {0.0, 1.0, 0.0}, {0.0, 0.0, 1.0}},
               std::vector<Qp::Sides>(3, {-kInf, 0.0}), std::vector<Qp::Sides>(3, {1.7e308, kInf}));
    KernelInput in = q.input();
    in.infinite_bound = kInf;
    in.feasibility_tolerance = 3.4e307;
    const Outcome s = solve(in);
    EXPECT_EQ(s.r.status, KernelStatus::kNumericalError);
    EXPECT_EQ(s.r.reason, KernelReason::kInfeasibleUncertified);
    ASSERT_FALSE(s.of(T::kVerifier).empty());
    in.feasibility_tolerance = 3.4e306; // a margin of 5.1e307
    EXPECT_EQ(solve(in).r.reason, KernelReason::kFarkasCertificate);
}

// A gap of 5e-9 of the side is less than the margin, ten tolerances of it; 5e-8 is more.
TEST(FeasibilityKernel, TheFirstMarginGrowsWithTheSide) {
    for (const bool wide : {false, true}) {
        const Qp q({{1.0}}, {{1e300, kInf}}, {{0.0, 1e300 * (1.0 - (wide ? 5e-8 : 5e-9))}});
        KernelInput in = q.input();
        in.infinite_bound = kInf;
        const Outcome s = solve_plain(in);
        EXPECT_EQ(s.r.status, wide ? KernelStatus::kInfeasible : KernelStatus::kNumericalError);
        EXPECT_EQ(s.r.reason,
                  wide ? KernelReason::kFarkasCertificate : KernelReason::kInfeasibleUncertified);
    }
}

// The first row is scaled by 2^1030, which is not a double; its multiplier 2^-30 in the scaled
// problem is 2^1000 in the caller's.
TEST(FeasibilityKernel, AMultiplierIsScaledBackByAPowerThatIsNoDouble) {
    const Qp q({{0.0, 0x1p-1031}, {1.0, 0x1p-30}}, {{0.0, 0.0}, {1e300, kInf}},
               {{0.0, 0.0}, {-kInf, kInf}});
    KernelInput in = q.input();
    in.infinite_bound = kInf;
    const Outcome s = solve(in);
    ASSERT_EQ(s.r.status, KernelStatus::kInfeasible);
    EXPECT_EQ(std::abs(s.r.multipliers[0]), 0x1p1000);
    EXPECT_EQ(std::abs(s.r.multipliers[1]), 0.5);
    EXPECT_TRUE(q.proves_infeasible(s.r.multipliers));
}

TEST(FeasibilityKernel, ReasonsHaveNames) {
    EXPECT_EQ(to_string(KernelReason::kPhase1Budget), "phase1_budget");
    EXPECT_EQ(to_string(KernelReason::kStopRequested), "stop_requested");
    EXPECT_EQ(to_string(KernelReason::kTimeLimit), "time_limit");
    EXPECT_EQ(to_string(KernelReason::kInfeasibleUncertified), "infeasible_uncertified");
    EXPECT_EQ(to_string(KernelReason::kFeasibilityUncertified), "feasibility_uncertified");
    EXPECT_EQ(to_string(KernelReason::kFpEnvironmentUnsupported), "fp_environment_unsupported");
    EXPECT_EQ(to_string(KernelReason::kUnboundedUncertified), "unbounded_uncertified");
}

// ---- random problems -------------------------------------------------------------------------

// Small integers; every second problem is built around a point that satisfies it.
TEST(FeasibilityKernel, RandomProblems) {
    Draw draw(20261221);
    int feasible = 0;
    int infeasible = 0;
    int built = 0;
    int built_solved = 0;
    int without_verdict = 0;
    std::string undecided;
    std::string clamped;
    for (int c = 0; c < 3000; ++c) {
        const Index m = 1 + draw.below(5);
        const Index n = 1 + draw.below(6);
        std::vector<std::vector<double>> rows(static_cast<std::size_t>(m));
        for (auto &r : rows) {
            for (Index j = 0; j < n; ++j) {
                const Index roll = draw.below(100);
                const Index v = draw.below(9);
                r.push_back(roll < 60 ? static_cast<double>(v - 4) : 0.0);
            }
        }
        std::vector<Qp::Sides> box;
        std::vector<double> inside;
        for (Index j = 0; j < n; ++j) {
            const Index lower = draw.below(7);
            const Index width = draw.below(5);
            const Index place = draw.below(width + 1);
            box.push_back({static_cast<double>(lower - 5), static_cast<double>(lower - 5 + width)});
            inside.push_back(static_cast<double>(lower - 5 + place));
        }
        const bool around = c % 2 == 0;
        std::vector<Qp::Sides> sides;
        for (Index i = 0; i < m; ++i) {
            double activity = 0.0;
            for (Index j = 0; j < n; ++j) {
                const auto k = static_cast<std::size_t>(j);
                activity += rows[static_cast<std::size_t>(i)][k] * inside[k];
            }
            const Index shift = draw.below(25);
            const double b = around ? activity : static_cast<double>(shift - 12);
            const Index kind = draw.below(4);
            const Index slack = draw.below(3);
            const auto w = static_cast<double>(slack);
            sides.push_back(kind == 0   ? Qp::Sides{b, b}
                            : kind == 1 ? Qp::Sides{b - w, kInf}
                            : kind == 2 ? Qp::Sides{-kInf, b + w}
                                        : Qp::Sides{b - w, b + w});
        }
        const Qp q(rows, sides, box);
        KernelStart start;
        start.kind = draw.below(2) == 0 ? StartKind::kCold : StartKind::kSeeded;
        for (Index l = 0; l < n + m; ++l) {
            const Index state = draw.below(3);
            const Index side = draw.below(2);
            start.labels.state.push_back(state == 0 ? S::kNonbasic : S::kSuperbasic);
            start.labels.side.push_back(side == 0 ? Side::kLower : Side::kUpper);
        }
        const Outcome s = solve(q.input(), start);

        for (std::size_t j = 0; j < s.r.x.size(); ++j) {
            ASSERT_LE(q.lower[j], s.r.x[j]) << "problem " << c;
            ASSERT_LE(s.r.x[j], q.upper[j]) << "problem " << c;
        }
        ASSERT_EQ(std::count(s.r.labels.state.begin(), s.r.labels.state.end(), S::kBasic), m)
            << "problem " << c;
        if (s.r.status == KernelStatus::kFeasible) {
            ++feasible;
            ASSERT_TRUE(q.accepts(s.r.x, 1e-9)) << "problem " << c;
        } else if (s.r.status == KernelStatus::kInfeasible) {
            ++infeasible;
            ASSERT_FALSE(around) << "problem " << c << " has a solution";
            ASSERT_TRUE(q.proves_infeasible(s.r.multipliers)) << "problem " << c;
        } else {
            // Every other end is one of these.
            ASSERT_TRUE(s.r.reason == KernelReason::kPhase1Budget ||
                        s.r.reason == KernelReason::kInfeasibleUncertified ||
                        s.r.reason == KernelReason::kFeasibilityUncertified ||
                        (s.r.reason == KernelReason::kBasis &&
                         s.r.basis_reason == BasisReason::kRepairBarred))
                << "problem " << c << ": " << to_string(s.r.reason);
            ++without_verdict;
            ASSERT_TRUE(around) << "problem " << c;
            undecided += (undecided.empty() ? "problem " : ", problem ") + std::to_string(c) +
                         ": " + std::string(to_string(s.r.reason));
        }
        if (s.r.counters.clamped_points > 0) {
            clamped += (clamped.empty() ? "problem " : ", problem ") + std::to_string(c) +
                       (s.r.counters.clamped_points_feasible > 0 ? ": feasible" : ": not");
        }
        built += around ? 1 : 0;
        built_solved += around && s.r.status == KernelStatus::kFeasible ? 1 : 0;
    }
    RecordProperty("feasible", feasible);
    RecordProperty("infeasible", infeasible);
    RecordProperty("undecided", undecided);
    RecordProperty("without_verdict", without_verdict);
    // Measured, not derived. But each verdict was checked above in exact arithmetic, and all 1500
    // problems with free sides have one: these are the numbers without and with a point.
    EXPECT_EQ(infeasible, 1218);
    EXPECT_EQ(feasible - built_solved, 282);
    // Every built problem has a point. Measured: all are found, two of them only by putting a basic
    // variable back that ended a rounding error beyond its bound, where no step can bring it back.
    // How many depends on the rounding of the platform.
    RecordProperty("clamped", clamped);
    EXPECT_EQ(built_solved + without_verdict, built);
    EXPECT_LE(without_verdict, 5);
}

// The counters as numbers. Every member is an Index.
std::vector<Index> counts(const KernelCounters &c) {
    static_assert(std::is_trivially_copyable_v<KernelCounters>);
    std::vector<Index> out(sizeof(KernelCounters) / sizeof(Index));
    std::memcpy(out.data(), &c, sizeof(KernelCounters));
    return out;
}

// The problems are described in kernel_random_problems.h.
TEST(FeasibilityKernel, RandomProblemsNearTheLimit) {
    struct Tally {
        int feasible = 0;
        int infeasible = 0;
        int without_verdict = 0;
        Index corrections = 0;
        Index repaired = 0;
        Index released = 0;
        Index unseen = 0;
        Index fixed = 0;
        Index unmet = 0;
        Index returned = 0;
        // The same where the worst row is scaled by another power than 1.
        Index scaled_corrections = 0;
        Index scaled_repaired = 0;
        int opened_before = 0; // solves with an opening before or after the release
        int opened_after = 0;
        int opened_returned = 0;
        int proofs = 0; // after a release
        // The ends without a verdict: the reasons, how many follow a release, and how many problems
        // have an acceptable point, the one they were built around.
        int uncertified = 0;
        int no_test_passed = 0;
        int budget = 0;
        int undecided_released = 0;
        int undecided_feasible = 0;
        int two_sided = 0; // releases with such a row among the failing ones
        Index clamped = 0; // the point put back into its bounds: asked for, and what was said
        Index clamped_feasible = 0;
        Index clamped_too_far = 0;
        Index clamped_end_point = 0;
        Index clamped_rows = 0;
        Index clamped_variables = 0;
        int clamped_released = 0; // feasible that way after a release
    };
    std::array<Tally, hven::kernel_test::kLimitFamilies> tallies{};
    Draw draw(hven::kernel_test::kLimitSeed);
    for (int c = 0; c < hven::kernel_test::kLimitProblems; ++c) {
        const hven::kernel_test::LimitProblem p = hven::kernel_test::next_limit_problem(draw, c);
        const Index m = p.m;
        const Index n = p.n;
        const Qp &q = p.q;
        const KernelInput in = p.input();
        Tally &tally = tallies[static_cast<std::size_t>(p.family)];
        const bool back = c % 8 < 4;
        const Outcome s = solve(in, p.start, 0, back); // checks every end exactly
        ASSERT_FALSE(::testing::Test::HasFailure()) << "problem " << c;
        if (back) { // the return changes the point that is reported, and nothing else
            const Outcome plain = solve(in, p.start);
            ASSERT_EQ(plain.r.status, s.r.status) << "problem " << c;
            ASSERT_EQ(plain.r.reason, s.r.reason) << "problem " << c;
            ASSERT_EQ(plain.r.multipliers, s.r.multipliers) << "problem " << c;
            ASSERT_EQ(plain.r.counters.rows_unmet_kept, 0) << "problem " << c;
            KernelCounters rest = s.r.counters;
            rest.rows_unmet_kept = rest.rows_unmet_kept_returned = 0;
            ASSERT_EQ(counts(plain.r.counters), counts(rest)) << "problem " << c;
            ASSERT_TRUE(plain.r.x == s.r.x || s.r.counters.rows_unmet_kept_returned == 1)
                << "problem " << c;
        }
        ASSERT_EQ(std::count(s.r.labels.state.begin(), s.r.labels.state.end(), S::kBasic), m)
            << "problem " << c;
        if (s.r.status == KernelStatus::kFeasible) {
            ++tally.feasible;
        } else if (s.r.status == KernelStatus::kInfeasible) {
            ++tally.infeasible;
            tally.proofs += s.r.counters.rows_released > 0 ? 1 : 0;
            ASSERT_TRUE(q.within(in.trust_radius)
                            .proves_infeasible(s.r.multipliers, in.feasibility_tolerance))
                << "problem " << c;
        } else {
            ++tally.without_verdict;
            ASSERT_TRUE(s.r.reason == KernelReason::kPhase1Budget ||
                        s.r.reason == KernelReason::kInfeasibleUncertified ||
                        s.r.reason == KernelReason::kFeasibilityUncertified ||
                        (s.r.reason == KernelReason::kBasis &&
                         s.r.basis_reason == BasisReason::kRepairBarred))
                << "problem " << c << ": " << to_string(s.r.reason);
            tally.uncertified += s.r.reason == KernelReason::kInfeasibleUncertified ? 1 : 0;
            tally.no_test_passed += s.r.reason == KernelReason::kFeasibilityUncertified ? 1 : 0;
            tally.budget += s.r.reason == KernelReason::kPhase1Budget ? 1 : 0;
            tally.undecided_released += s.r.counters.rows_released > 0 ? 1 : 0;
            tally.undecided_feasible += hven::kernel_test::accepts(in, p.inside) ? 1 : 0;
        }
        const KernelCounters &k = s.r.counters;
        ASSERT_EQ(k.rows_unmet_kept_barred + k.rows_unmet_kept_refused, 0) << "problem " << c;
        ASSERT_TRUE(back || k.rows_unmet_kept == 0) << "problem " << c;
        if (k.rows_unmet_kept_returned > 0) { // at the point the release was made at
            ASSERT_GT(s.r.rows_beyond_tol, 0) << "problem " << c;
        }
        tally.corrections += k.final_corrections;
        tally.repaired += k.final_corrections_repaired;
        tally.released += k.rows_released;
        tally.unseen += k.released_rows_unseen;
        tally.fixed += s.r.row_sides.moved == 0 ? k.released_slacks_fixed : 0;
        tally.unmet += k.rows_unmet_kept;
        tally.returned += k.rows_unmet_kept_returned;
        tally.clamped += k.clamped_points;
        tally.clamped_feasible += k.clamped_points_feasible;
        tally.clamped_too_far += k.clamped_points_too_far;
        tally.clamped_end_point += k.clamped_points_end_point;
        tally.clamped_rows += k.clamped_points_rows;
        tally.clamped_variables += k.clamped_variables;
        tally.clamped_released += k.clamped_points_feasible > 0 && k.rows_released > 0 ? 1 : 0;
        const auto corrections = s.of(T::kCorrection);
        if (!corrections.empty()) {
            const std::vector<int> exponent = read_problem(in).problem.exponent;
            for (const TraceEvent &e : corrections) {
                if (e.label >= n && exponent[static_cast<std::size_t>(e.label - n)] != 0) {
                    ++tally.scaled_corrections;
                    tally.scaled_repaired += e.value == 2.0 ? 1 : 0;
                }
            }
        }
        const auto release = s.of(T::kRelease);
        const auto opened = s.of(T::kOpened);
        if (!release.empty() && !opened.empty()) {
            const bool before = opened[0].iteration < release[0].iteration;
            ++(before ? tally.opened_before : tally.opened_after);
            tally.opened_returned += k.rows_unmet_kept_returned > 0 ? 1 : 0;
        }
        if (!release.empty()) {
            const Index row = s.of(T::kRowTest)[0].label - n;
            const Qp::Sides b = p.sides[static_cast<std::size_t>(row < 0 ? 0 : row)];
            tally.two_sided += row >= 0 && b.lower < b.upper && b.lower > -kInf && b.upper < kInf;
        }
    }
    Tally sum;
    for (std::size_t f = 0; f < tallies.size(); ++f) {
        const Tally &t = tallies[f];
        const std::string text = fmt::format(
            "feasible {} infeasible {} without verdict {}; corrections {} repaired {} "
            "released {} unseen {} fixed {} unmet {} returned {}; scaled rows: "
            "corrections {} repaired {}; opened before a release {} after {} returned "
            "{}; two-sided rows released {}; proofs after a release {}; "
            "undecided: infeasible_uncertified {} feasibility_uncertified {} budget {}, after "
            "a release {}, with a known point {}; put back into the bounds: asked {} feasible {} "
            "(after a release {}, variables moved {}) too far {} end point {} rows {}",
            t.feasible, t.infeasible, t.without_verdict, t.corrections, t.repaired, t.released,
            t.unseen, t.fixed, t.unmet, t.returned, t.scaled_corrections, t.scaled_repaired,
            t.opened_before, t.opened_after, t.opened_returned, t.two_sided, t.proofs,
            t.uncertified, t.no_test_passed, t.budget, t.undecided_released, t.undecided_feasible,
            t.clamped, t.clamped_feasible, t.clamped_released, t.clamped_variables,
            t.clamped_too_far, t.clamped_end_point, t.clamped_rows);
        RecordProperty("family_" + std::to_string(f), text);
        sum.corrections += t.corrections;
        sum.repaired += t.repaired;
        sum.released += t.released;
        sum.unseen += t.unseen;
        sum.fixed += t.fixed;
        sum.returned += t.returned;
        sum.scaled_repaired += t.scaled_repaired;
        sum.opened_before += t.opened_before;
        sum.opened_after += t.opened_after;
        sum.opened_returned += t.opened_returned;
        sum.two_sided += t.two_sided;
    }
    // Every path was taken; how often depends on the rounding of the platform.
    EXPECT_GT(sum.released, 100);
    EXPECT_GT(sum.repaired, 100);
    EXPECT_GT(sum.scaled_repaired, 100);
    EXPECT_GT(sum.returned, 10);
    EXPECT_GT(sum.opened_before, 0);
    EXPECT_GT(sum.opened_after, 0);
    EXPECT_GT(sum.opened_returned, 0);
    EXPECT_GT(sum.two_sided, 10);
    // Not in this mode of phase 1, whatever the input (feasibility_kernel_seam.h); the slacks not
    // without a move of the row sides.
    EXPECT_EQ(sum.unseen, 0);
    EXPECT_EQ(sum.fixed, 0);
}

// ---- the floating-point mode -----------------------------------------------------------------

// Restores the rounding of the test however it ends.
struct Rounding {
    int before = std::fegetround();
    ~Rounding() { std::fesetround(before); }
};

// Before anything else is decided, but after the data is found valid.
TEST(FeasibilityKernel, ACallerThatRoundsUpwardGetsItsStartBack) {
    const Qp q = three_terms();
    Qp crossed = q;
    crossed.lower[1] = 4.0;
    Qp invalid = q;
    invalid.cost[0] = kInf;
    KernelStart start;
    start.x = {-7.0, 9.0, 0.5};
    const Rounding restore;
    ASSERT_EQ(std::fesetround(FE_UPWARD), 0);
    const Outcome ordinary = solve(q.input(), start);
    const Outcome pair = solve(crossed.input(), start);
    bool threw = false;
    try {
        (void)solve(invalid.input(), start);
    } catch (const std::invalid_argument &) {
        threw = true;
    }
    const int after = std::fegetround();
    std::fesetround(restore.before);
    EXPECT_EQ(after, FE_UPWARD);
    for (const Outcome *s : {&ordinary, &pair}) {
        EXPECT_EQ(s->r.status, KernelStatus::kNumericalError);
        EXPECT_EQ(s->r.reason, KernelReason::kFpEnvironmentUnsupported);
        EXPECT_EQ(s->r.x, start.x);
        EXPECT_EQ(s->r.multipliers, (std::vector<double>{0.0}));
        EXPECT_EQ(s->r.row_multipliers, (std::vector<double>{0.0}));
        EXPECT_EQ(s->r.bound_multipliers, std::vector<double>(start.x.size(), 0.0));
        EXPECT_EQ(s->r.iterations, 0);
        EXPECT_TRUE(s->trace.empty());
    }
    EXPECT_TRUE(threw);
}

// The call may change its own mode; if the solve cannot go on in it, it ends there.
TEST(FeasibilityKernel, ATraceThatChangesTheRoundingEndsTheSolve) {
    const Qp q = three_terms();
    const Rounding restore;
    for (const T when : {T::kPhase0, T::kIteration, T::kStep, T::kEndPoint}) {
        bool changed = false;
        int later = 0; // the values the end clamps are still reported
        KernelOptions o;
        o.trace = [&](const TraceEvent &e) {
            later += changed && e.kind != T::kFinalClamp ? 1 : 0;
            if (e.kind == when && !changed) {
                changed = std::fesetround(FE_UPWARD) == 0;
            }
        };
        const KernelResult r = find_feasible_point(q.input(), {}, o);
        const int after = std::fegetround();
        std::fesetround(restore.before);
        ASSERT_TRUE(changed);
        EXPECT_EQ(later, 0);
        EXPECT_EQ(after, FE_UPWARD); // the caller's own change stays
        EXPECT_EQ(r.status, KernelStatus::kNumericalError);
        EXPECT_EQ(r.reason, KernelReason::kFpEnvironmentUnsupported);
        EXPECT_LE(r.iterations, when == T::kPhase0 ? 0 : when == T::kEndPoint ? 3 : 1);
    }
}

// ... also after a step, and then the labels fit the point: x1 is at its bound 3 after the first;
// x0 is at its bound 4 after the second, and x2 = 3, between its bounds, is basic.
TEST(FeasibilityKernel, ASolveEndedAfterAStepHasLabelsThatFit) {
    const Qp q = three_terms();
    const Rounding restore;
    for (const int number : {1, 2}) {
        int steps = 0;
        KernelOptions o;
        o.trace = [&](const TraceEvent &e) {
            if (e.kind == T::kStep && ++steps == number) {
                std::fesetround(FE_UPWARD);
            }
        };
        const KernelResult r = find_feasible_point(q.input(), {}, o);
        std::fesetround(restore.before);
        ASSERT_EQ(r.reason, KernelReason::kFpEnvironmentUnsupported);
        EXPECT_EQ(r.x, number == 1 ? (std::vector<double>{4.0, 3.0, 0.0})
                                   : (std::vector<double>{4.0, 3.0, 3.0}));
        EXPECT_EQ(r.labels.state[0], number == 1 ? S::kBasic : S::kNonbasic);
        EXPECT_EQ(r.labels.side[1], Side::kUpper);
        EXPECT_EQ(r.labels.state[1], S::kNonbasic);
        EXPECT_EQ(r.labels.state[2], number == 1 ? S::kNonbasic : S::kBasic);
    }
}

// ... and at the very end: x0 = 7 is beyond its bound 4 when the problem is proved infeasible, and
// is put on it. The event of that is the last one, and the mode is tested after it.
TEST(FeasibilityKernel, ALastEventThatChangesTheRoundingTakesTheVerdictBack) {
    const Qp q({{1.0, 1.0}}, {{10.0, 10.0}}, {{0.0, 4.0}, {0.0, 3.0}});
    const Rounding restore;
    for (const bool change : {false, true}) {
        TraceEvent last{};
        KernelOptions o;
        o.trace = [&](const TraceEvent &e) {
            last = e;
            if (change && e.kind == T::kFinalClamp) {
                std::fesetround(FE_UPWARD);
            }
        };
        const KernelResult r = find_feasible_point(q.input(), {}, o);
        std::fesetround(restore.before);
        EXPECT_EQ(last.kind, T::kFinalClamp);
        EXPECT_EQ(r.reason, change ? KernelReason::kFpEnvironmentUnsupported
                                   : KernelReason::kFarkasCertificate);
        EXPECT_EQ(r.multipliers[0] == 0.0, change);
    }
}

TEST(FeasibilityKernel, ATraceThatThrowsEndsTheCall) {
    const Qp q = three_terms();
    KernelOptions o;
    o.trace = [](const TraceEvent &e) {
        if (e.kind == T::kStep) {
            throw std::runtime_error("enough");
        }
    };
    EXPECT_THROW((void)find_feasible_point(q.input(), {}, o), std::runtime_error);
}

#if defined(__x86_64__) || defined(_M_X64) || defined(__aarch64__)
// The bits of MXCSR a caller can have set.
constexpr unsigned kFlush = 0x8040U; // flush-to-zero and denormals-are-zero
constexpr unsigned kFlags = 0x003fU;
constexpr unsigned kDivideByZero = 0x0004U;
constexpr unsigned kMasks = 0x1f80U;

bool same(const Outcome &a, const Outcome &b) {
    if (a.r.status != b.r.status || a.r.reason != b.r.reason ||
        a.r.basis_reason != b.r.basis_reason || a.r.x != b.r.x ||
        a.r.labels.state != b.r.labels.state || a.r.multipliers != b.r.multipliers ||
        a.trace.size() != b.trace.size()) {
        return false;
    }
    for (std::size_t i = 0; i < a.trace.size(); ++i) {
        if (a.trace[i].kind != b.trace[i].kind || a.trace[i].label != b.trace[i].label ||
            a.trace[i].value != b.trace[i].value) {
            return false;
        }
    }
    return true;
}

// The caller flushes subnormals: the solve does not, the trace sees the caller's mode, and the
// caller finds it again, whether the solve ends or throws.
TEST(FeasibilityKernel, ACallerThatFlushesSubnormalsGetsTheSameSolve) {
    const Qp q = three_terms();
    const Outcome plain = solve(q.input());
    Qp invalid = q;
    invalid.cost[0] = kInf;
    const unsigned before = _mm_getcsr();
    bool flushed = true;
    Outcome s;
    KernelOptions o;
    o.trace = [&](const TraceEvent &e) {
        flushed = flushed && (_mm_getcsr() & kFlush) == kFlush;
        s.trace.push_back(e);
    };
    _mm_setcsr(before | kFlush);
    s.r = find_feasible_point(q.input(), {}, o);
    const unsigned after = _mm_getcsr();
    EXPECT_THROW((void)find_feasible_point(invalid.input(), {}, o), std::invalid_argument);
    const unsigned after_throw = _mm_getcsr();

    // The trace itself switches it on: the solve goes on without.
    _mm_setcsr(before);
    Outcome switched;
    o.trace = [&](const TraceEvent &e) {
        switched.trace.push_back(e);
        _mm_setcsr(_mm_getcsr() | kFlush);
    };
    switched.r = find_feasible_point(q.input(), {}, o);
    const unsigned after_switch = _mm_getcsr();
    _mm_setcsr(before);
    EXPECT_TRUE(flushed);
    EXPECT_EQ(after & kFlush, kFlush);
    EXPECT_EQ(after_throw & kFlush, kFlush);
    EXPECT_EQ(after_switch & kFlush, kFlush);
    EXPECT_TRUE(same(s, plain));
    EXPECT_TRUE(same(switched, plain));
}

// x = 2^-1060 by its row, and x <= 0: a violation that flushing would hide.
TEST(FeasibilityKernel, ASubnormalViolationIsSeen) {
    const Qp q({{1.0}}, {{0x1p-1060, 0x1p-1060}}, {{-1.0, 0.0}});
    const unsigned before = _mm_getcsr();
    _mm_setcsr(before | kFlush);
    const Outcome s = solve(q.input());
    _mm_setcsr(before);
    EXPECT_EQ(s.r.counters.phase0_outside_box, 1);
    ASSERT_FALSE(s.of(T::kIteration).empty());
    EXPECT_EQ(s.of(T::kIteration)[0].value, 1.0);
    // Too small to prove, and too small to matter: x put back to 0 passes.
    EXPECT_EQ(s.r.status, KernelStatus::kFeasible);
    EXPECT_EQ(s.r.counters.clamped_variables, 1);
    EXPECT_EQ(s.r.x[0], 0.0);
}

// The solve forms infinities on purpose and compares NaNs in the data. A caller that traps either
// gets the same answers and no signal, and keeps its traps; so does one whose trace sets them.
TEST(FeasibilityKernel, ACallerThatTrapsGetsNoSignal) {
    const Qp far({{1.0}}, {{1e308, 1e308}}, {{-kInf, kInf}});
    KernelInput overflows = far.input();
    overflows.infinite_bound = kInf;
    KernelStart start;
    start.x = {-1.7e308};
    const Qp ends = three_terms();
    Qp crossed = ends;
    crossed.lower[1] = 4.0;
    const Outcome plain_far = solve(overflows, start);
    const Outcome plain = solve(ends.input());
    const Outcome plain_crossed = solve(crossed.input());
    const unsigned before = _mm_getcsr();
    // Invalid, divide-by-zero, overflow, underflow, inexact, and all of them.
    for (const unsigned masks : {0x0080U, 0x0200U, 0x0400U, 0x0800U, 0x1000U, kMasks}) {
        const unsigned trapping = before & ~masks & ~kFlags;
        _mm_setcsr(trapping);
        const Outcome a = solve(overflows, start);
        const Outcome b = solve(ends.input());
        const Outcome c = solve(crossed.input());
        const unsigned after = _mm_getcsr();
        _mm_setcsr(before);
        EXPECT_EQ(after, trapping);
        EXPECT_TRUE(same(a, plain_far));
        EXPECT_TRUE(same(b, plain));
        EXPECT_TRUE(same(c, plain_crossed));

        for (const double nan : {std::numeric_limits<double>::quiet_NaN(),
                                 std::numeric_limits<double>::signaling_NaN()}) {
            Qp invalid = ends;
            invalid.lower[1] = nan;
            const KernelInput in = invalid.input();
            bool threw = false;
            _mm_setcsr(trapping);
            try {
                (void)find_feasible_point(in, {}, {});
            } catch (const std::invalid_argument &) {
                threw = true;
            }
            const unsigned after_throw = _mm_getcsr();
            _mm_setcsr(before);
            EXPECT_TRUE(threw);
            EXPECT_EQ(after_throw, trapping);
        }

        Outcome d;
        KernelOptions o;
        o.trace = [&](const TraceEvent &e) {
            d.trace.push_back(e);
            _mm_setcsr(trapping);
        };
        d.r = find_feasible_point(ends.input(), {}, o);
        const unsigned after_trace = _mm_getcsr();
        _mm_setcsr(before);
        EXPECT_EQ(after_trace, trapping);
        EXPECT_TRUE(same(d, plain));
    }
}

// What the solve raised is not left behind, and what the caller had is.
TEST(FeasibilityKernel, TheCallerKeepsItsExceptionFlags) {
    const Qp q({{1.0}}, {{1e308, 1e308}}, {{-kInf, kInf}});
    KernelInput in = q.input();
    in.infinite_bound = kInf;
    KernelStart start;
    start.x = {-1.7e308};
    const unsigned before = _mm_getcsr();
    _mm_setcsr((before & ~kFlags) | kDivideByZero);
    const KernelResult r = find_feasible_point(in, start, {});
    const unsigned after = _mm_getcsr();
    _mm_setcsr(before);
    EXPECT_EQ(r.basis_reason, BasisReason::kNonfiniteSolve);
    EXPECT_EQ(after & kFlags, kDivideByZero);
}
#endif

} // namespace

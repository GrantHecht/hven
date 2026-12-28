// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// The steps of the QP kernel are plain ones: none has to prove that it lowers the objective. What
// ends a solve in which nothing is gained are the test that a run of Newton steps halves the
// multipliers, and the rule that a step cut off by a side that cannot be added ends its direction.
// The first two problems go on to the iteration limit without their rule. And a curvature that the
// rounding of its terms can have made counts as 0: with it a step can be so long that the next
// point misses its rows.

#include <algorithm>
#include <vector>

#include <gtest/gtest.h>

#include <hven/detail/qp/kernel/optimality_phase.h>

#include "qp/kernel_sets/ends.h"
#include "qp/support/dual_rule_problems.h"
#include "qp/support/kernel_test_support.h"
#include "qp/support/known_answers.h"

namespace {

using namespace hven::detail::kernel;
namespace hc = hven::detail::cert;
namespace known = hven::known_answers;
using hven::dual_rule_test::from;
using hven::dual_rule_test::Hessian;
using hven::kernel_test::kInf;
using hven::kernel_test::Qp;
using S = LabelState;
using Point = std::vector<double>;

constexpr int kLimit = 300;

// min 2^99 x^2 - 2^100 x + 2^40 y with x = y and 2^-1000 y >= 0, from (1, 1), where both are basic
// and the slack of the second row is superbasic. The stored row has the entry 1/2, so that the
// multiplier of the slack in units of the given row is 2^1040, no double: with one scale the size
// of the multipliers is infinite before each step and after it. The Newton step is -2^-60 and
// leaves x as it is.
TEST(KernelStep, NewtonStepsThatHalveNothingComeToAnEnd) {
    Qp q{
        {{1.0, -1.0}, {0.0, 0x1p-1000}}, {{0.0, 0.0}, {0.0, kInf}}, {{-kInf, kInf}, {-kInf, kInf}}};
    q.cost = {-0x1p100, 0x1p40};
    const Hessian h(2, {{0, 0, 0x1p100}});
    KernelInput in = q.input();
    in.hessian = h.view();
    in.convex_declared = true;
    in.optimality_tolerance = in.feasibility_tolerance = 0x1p-30;
    KernelOptions options;
    options.dual_rule = hc::DualRule::kOneScale;
    options.max_iterations = kLimit;
    const KernelResult r = minimize(
        in, from({S::kBasic, S::kBasic, S::kNonbasic, S::kSuperbasic}, {1.0, 1.0}), options);
    EXPECT_NE(r.reason, KernelReason::kIterationCap);
    EXPECT_LT(r.iterations, 20);
    EXPECT_EQ(r.reduced.newton_not_halved, 1);
    EXPECT_EQ(r.x, (Point{1.0, 1.0}));
}

// Rows x / 8 + v >= 0, x / 8 + t / 64 + v >= 73 / 64 and v - 2^-38 x <= 1 - 2^-38 with v = 1 and
// w = 2^100 fixed, from x = t = 1. The curvature 9 2^1012 of x and the costs are so large that the
// limit of a multiplier overflows, and the size of the multipliers is 0. The Newton step of the
// first slack is stopped by the third row at the rate 2^-35. Its slack, basic, cannot leave: no
// pivot is large enough. The way that the tolerance of 2^-110 leaves changes no double.
TEST(KernelStep, ANewtonStepThatIsCutOffEndsItsDirection) {
    Qp q{{{0.125, 0.0, 1.0, 0.0}, {0.125, 0x1p-6, 1.0, 0.0}, {-0x1p-38, 0.0, 1.0, 0.0}},
         {{0.0, kInf}, {73.0 / 64.0, kInf}, {-kInf, 1.0 - 0x1p-38}},
         {{-kInf, kInf}, {-kInf, kInf}, {1.0, 1.0}, {0x1p100, 0x1p100}}};
    q.cost = {0x7p1012, -0x1p1016, 0.0, 0.0};
    const Hessian h(4, {{0, 0, 0x9p1012}});
    KernelInput in = q.input();
    in.hessian = h.view();
    in.convex_declared = true;
    in.optimality_tolerance = 16.5;
    in.feasibility_tolerance = 0x1p-110;
    in.infinite_bound = kInf;
    KernelOptions options;
    options.dual_rule = hc::DualRule::kOwnGradient;
    options.max_iterations = kLimit;
    const Point x{1.0, 1.0, 1.0, 0x1p100};
    const KernelResult r = minimize(in,
                                    from({S::kBasic, S::kBasic, S::kNonbasic, S::kNonbasic,
                                          S::kSuperbasic, S::kNonbasic, S::kBasic},
                                         x),
                                    options);
    EXPECT_NE(r.reason, KernelReason::kIterationCap);
    EXPECT_LT(r.iterations, 20);
    EXPECT_EQ(r.reduced.newton_directions, 1);
    EXPECT_EQ(r.reduced.stationary_kept, 1);
    EXPECT_EQ(r.x, x);
}

// min 2^19 x^2 + 2^1021 (y - z)^2 - x with y = z = 16 x and x in [0, 1/256], from 0. Along (1, 16,
// 16) the terms of the curvature overflow and it is no number, though 2^20 is right. Followed to
// the side of x this direction ends where the objective is 8 higher.
TEST(KernelStep, ADirectionWhoseCurvatureOverflowsIsNotFollowed) {
    Qp q{{{-16.0, 1.0, 0.0}, {-16.0, 0.0, 1.0}},
         {{0.0, 0.0}, {0.0, 0.0}},
         {{0.0, 0x1p-8}, {-kInf, kInf}, {-kInf, kInf}}};
    q.cost = {-1.0, 0.0, 0.0};
    const Hessian h(3, {{0, 0, 0x1p20}, {1, 1, 0x1p1022}, {1, 2, -0x1p1022}, {2, 2, 0x1p1022}});
    KernelInput in = q.input();
    in.hessian = h.view();
    KernelOptions options;
    options.max_iterations = kLimit;
    const KernelResult r = minimize(
        in, from({S::kNonbasic, S::kBasic, S::kBasic, S::kNonbasic, S::kNonbasic}, {0.0, 0.0, 0.0}),
        options);
    EXPECT_EQ(r.status, KernelStatus::kInexact) << to_string(r.reason);
    EXPECT_EQ(r.x, (Point{0.0, 0.0, 0.0}));
}

// min (v'x)^2 / 2 + c'x with v = (0, 2, -2, -1, -4, 3, -2), so that the objective is linear along
// all directions but one. Its best value is -111.5, for instance at (4, 4, 2, 0, -4, 1, 3). From a
// feasible point at which every variable but x5 is free.
TEST(KernelStep, RoundingAloneMakesNoCurvature) {
    Qp q{{{0.0, 0.0, -9.0, 0.0, -5.0, 0.0, 5.0},
          {-9.0, -8.0, -2.0, 2.0, 9.0, -2.0, -6.0},
          {0.0, 0.0, -3.0, 0.0, 9.0, 0.0, 0.0}},
         {{13.0, 17.0}, {-132.0, kInf}, {-42.0, -42.0}},
         {{-kInf, kInf},
          {-kInf, kInf},
          {-kInf, 7.0},
          {-kInf, kInf},
          {-kInf, kInf},
          {0.0, kInf},
          {-kInf, kInf}}};
    q.cost = {0.0, -34.0, 67.0, 17.0, 65.0, -51.0, 19.0};
    const Hessian h(7, {{1, 1, 4.0},  {2, 1, -4.0}, {2, 2, 4.0},  {3, 1, -2.0},  {3, 2, 2.0},
                        {3, 3, 1.0},  {4, 1, -8.0}, {4, 2, 8.0},  {4, 3, 4.0},   {4, 4, 16.0},
                        {5, 1, 6.0},  {5, 2, -6.0}, {5, 3, -3.0}, {5, 4, -12.0}, {5, 5, 9.0},
                        {6, 1, -4.0}, {6, 2, 4.0},  {6, 3, 2.0},  {6, 4, 8.0},   {6, 5, -6.0},
                        {6, 6, 4.0}});
    KernelInput in = q.input();
    in.hessian = h.view();
    in.convex_declared = true;
    KernelOptions options;
    options.max_iterations = kLimit;
    const KernelResult r = minimize(
        in,
        from({S::kSuperbasic, S::kSuperbasic, S::kSuperbasic, S::kSuperbasic, S::kSuperbasic,
              S::kNonbasic, S::kSuperbasic, S::kBasic, S::kBasic, S::kBasic},
             {5.0, 2.0, 2.0, 6.0, -4.0, 0.0, 3.0}),
        options);
    ASSERT_EQ(r.status, KernelStatus::kOptimal) << to_string(r.reason);
    const Point v{0.0, 2.0, -2.0, -1.0, -4.0, 3.0, -2.0};
    double along = 0.0;
    double value = 0.0;
    for (std::size_t j = 0; j < v.size(); ++j) {
        along += v[j] * r.x[j];
        value += q.cost[j] * r.x[j];
    }
    EXPECT_NEAR(value + along * along / 2.0, -111.5, 1e-9);
}

// A convex problem with minimizers. The objective is flat along a ray of (x0, x2), and rounding
// can leave a small entry for a variable that curves in the direction. A step to the minimizer that
// this makes is 4e15 long, and its end misses the row.
TEST(KernelStep, RoundingInTheDirectionMakesNoCurvature) {
    Qp q{{{-6.0, 7.0, 1.0, -4.0, 5.0}},
         {{-1.0, kInf}},
         {{-kInf, 0.0}, {-1.0, 9.0}, {-kInf, 3.0}, {-kInf, kInf}, {-kInf, 3.0}}};
    q.cost = {0.0, 3.0 + 0x1p-42, 0.0, -0x1p-27, -0x1p-28};
    const Hessian h(5, {{1, 1, 0x1p-42}, {3, 3, 0x1p-27}, {4, 4, 0x1p-28}});
    KernelInput in = q.input();
    in.hessian = h.view();
    in.convex_declared = true;
    KernelOptions options;
    options.max_iterations = kLimit;
    const KernelResult r = minimize(in, {}, options);
    EXPECT_EQ(r.status, KernelStatus::kOptimal) << to_string(r.reason);
    EXPECT_EQ(r.x[1], -1.0);
}

// A convex problem without a lower limit, of integers and eighths: no curvature is found along its
// ray.
TEST(KernelStep, ARayWithoutCurvatureIsFound) {
    const known::Problem p =
        known::make_problem(known::Family::kConvex, known::Truth::kUnbounded, 1155);
    const known::Stored stored(p);
    KernelOptions options;
    options.max_iterations = kLimit;
    const KernelResult r = minimize(stored.input(), {}, options);
    EXPECT_EQ(r.status, KernelStatus::kNumericalError);
    EXPECT_EQ(r.reason, KernelReason::kUnbounded) << to_string(r.reason);
}

// Here too the rounding is in the direction: an entry of about 1e-16 where the ray has none. Read
// as one that curves it gives steps as long as 1e32, and the solve goes on to its limit. Whether or
// not the ray is found, no other word is said.
TEST(KernelStep, ARayThatRoundingBendsGetsNoWrongWord) {
    const known::Problem p =
        known::make_problem(known::Family::kConvex, known::Truth::kUnbounded, 2005);
    const known::Stored stored(p);
    KernelOptions options;
    options.max_iterations = kLimit;
    const KernelResult r = minimize(stored.input(), {}, options);
    EXPECT_NE(r.reason, KernelReason::kIterationCap);
    const known::Claim claim = hven::kernel_sets::claim_of(r);
    EXPECT_TRUE(claim == known::Claim::kNone || claim == known::Claim::kUnbounded);
}

// Two labels go along the ray in turns here, each held at the minimizer along its line: beside the
// other one it has a pivot of the size of rounding, and cannot join. The objective falls by about
// 1e29 at each step, so no count of releases ends the solve before its limit. That is a matter of
// the size of x: with sides at 1e12 in place of the infinite ones the solve of the same problem
// ends by itself after a few steps. No wrong word is said of either.
TEST(KernelStep, TwoLabelsInTurnsAlongARayGetNoWrongWord) {
    known::Problem p = known::make_problem(known::Family::kConvex, known::Truth::kUnbounded, 2202);
    KernelOptions options;
    options.max_iterations = kLimit;
    {
        const known::Stored stored(p);
        const known::Claim claim =
            hven::kernel_sets::claim_of(minimize(stored.input(), {}, options));
        EXPECT_TRUE(claim == known::Claim::kNone || claim == known::Claim::kUnbounded);
    }
    for (auto &side : p.box) {
        side.lower = std::max(side.lower, -1e12);
        side.upper = std::min(side.upper, 1e12);
    }
    const known::Stored stored(p);
    const KernelResult r = minimize(stored.input(), {}, options);
    const known::Claim claim = hven::kernel_sets::claim_of(r);
    EXPECT_TRUE(claim == known::Claim::kNone || claim == known::Claim::kOptimal)
        << to_string(r.reason);
    EXPECT_LT(r.iterations, 50);
}

// Two convex problems without a lower limit, on which most of the steps are long ones. Whether or
// not the ray is found, no other word is said, and the solve does not run to its limit.
TEST(KernelStep, UnboundedProblemsAreNotCalledAnythingElse) {
    for (const int number : {793, 4051}) {
        SCOPED_TRACE(number);
        const known::Problem p =
            known::make_problem(known::Family::kConvex, known::Truth::kUnbounded, number);
        const known::Stored stored(p);
        KernelOptions options;
        options.max_iterations = kLimit;
        const KernelResult r = minimize(stored.input(), {}, options);
        EXPECT_NE(r.reason, KernelReason::kIterationCap);
        const known::Claim claim = hven::kernel_sets::claim_of(r);
        EXPECT_TRUE(claim == known::Claim::kNone || claim == known::Claim::kUnbounded)
            << to_string(r.reason);
    }
}

} // namespace

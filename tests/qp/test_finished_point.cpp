// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// What a solve says about the point at which nothing is left to release: optimal or not and why,
// the multipliers and their state, what holds each variable, and the rows. Every number that is
// compared was worked out by hand from the data.

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <tuple>
#include <vector>

#include <gtest/gtest.h>

#include <hven/detail/qp/kernel/optimality_phase.h>

#include "qp/kernel_sets/ends.h"
#include "qp/support/kernel_repeat_support.h"
#include "qp/support/kernel_test_support.h"

namespace {

using namespace hven::detail::kernel;
using hven::kernel_test::kInf;
using hven::kernel_test::Qp;
using S = LabelState;
using Report = hven::detail::cert::SecondOrder;
namespace hc = hven::detail::cert;
using Point = std::vector<double>;

struct Entry {
    int row;
    int column;
    double value;
};
// H with both triangles, from its lower one.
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
            outer.push_back(static_cast<hc::Index>(values.size()));
        }
    }
    [[nodiscard]] hc::SymCsrView view() const {
        return {static_cast<hc::Index>(outer.size()) - 1, outer.data(), inner.data(),
                values.data()};
    }
    std::vector<hc::Index> outer{0};
    std::vector<hc::Index> inner;
    std::vector<double> values;
};

// An end that is called optimal is checked in exact arithmetic, whatever the test asks besides.
// `word` is what the exact check says of it.
void check(const KernelInput &in, const KernelResult &r, const char *word = "") {
    EXPECT_EQ(r.optimality.releases_unpaid, 0);
    EXPECT_EQ(r.reason == KernelReason::kNone, r.status == KernelStatus::kOptimal);
    const auto read = hven::kernel_sets::check_end(in, r);
    EXPECT_EQ(read.has_value(), r.status == KernelStatus::kOptimal);
    if (read) {
        EXPECT_EQ(read->false_word, word);
        EXPECT_NE(read->reduced, hven::kernel_test::OptimalReading::Reduced::kMiss);
    }
}

// The certificate is asked for here, so kIndicated means that it was refused. Without it everything
// is the same but the word: kIndicated in place of kCertified.
KernelResult solve(const KernelInput &in, const KernelStart &start = {}, KernelOptions options = {},
                   const char *word = "") {
    options.certify_second_order = true;
    KernelResult r = minimize(in, start, options);
    check(in, r, word);
    options.certify_second_order = false;
    const KernelResult without = minimize(in, start, options);
    check(in, without, word);
    EXPECT_EQ(without.status, r.status);
    EXPECT_EQ(without.reason, r.reason);
    EXPECT_EQ(without.iterations, r.iterations);
    EXPECT_EQ(without.labels.state, r.labels.state);
    EXPECT_EQ(without.row_multipliers, r.row_multipliers);
    EXPECT_EQ(without.finished.has_value(), r.finished.has_value());
    if (r.finished && without.finished) {
        EXPECT_EQ(without.finished->report, r.finished->report == Report::kCertified
                                                ? Report::kIndicated
                                                : r.finished->report);
        EXPECT_EQ(without.finished->weakly_held, r.finished->weakly_held);
    }
    return r;
}

KernelStart warm(const std::vector<S> &states, const Point &x = {}) {
    KernelStart start;
    start.kind = StartKind::kWarm;
    start.x = x;
    start.labels.state = states;
    start.labels.side.assign(states.size(), NonbasicSide::kLower);
    return start;
}

void expect_end(const KernelResult &r, KernelStatus status, KernelReason reason, Report report) {
    EXPECT_EQ(r.status, status);
    EXPECT_EQ(r.reason, reason) << to_string(r.reason);
    ASSERT_TRUE(r.finished.has_value());
    EXPECT_EQ(r.finished->report, report);
    EXPECT_EQ(r.multiplier_state, MultiplierState::kTested);
}
void expect_optimal(const KernelResult &r, Report report) {
    expect_end(r, KernelStatus::kOptimal, KernelReason::kNone, report);
}

// ---- convex, declared, factorized, certified ---------------------------------------------------

TEST(FinishedPoint, AMinimizerAtABoundOfAConvexProblem) {
    Qp q{{}, {}, {{0.0, 0.1}}};
    q.cost = {-1.0};
    const Hessian h(1, {{0, 0, 3.0}});
    KernelInput in = q.input();
    in.hessian = h.view();
    const KernelResult r = solve(in);
    expect_optimal(r, Report::kConvex);
    EXPECT_EQ(r.x, Point{0.1});
    EXPECT_EQ(r.held_by, std::vector<HeldBy>{HeldBy::kUpperBound});
    ASSERT_EQ(r.bound_multipliers.size(), 1U);
    EXPECT_DOUBLE_EQ(r.bound_multipliers[0], -0.7);
    // 3 x^2 and 3 x^2 / 2 - x for the double next to 0.1.
    EXPECT_EQ(r.finished->caps.curvature.lo, 0x1.eb851eb851eb9p-6);
    EXPECT_EQ(r.finished->caps.curvature.hi, 0x1.eb851eb851ebap-6);
    EXPECT_EQ(r.finished->caps.objective.lo, -0x1.5c28f5c28f5c3p-4);
    EXPECT_EQ(r.finished->caps.objective.hi, -0x1.5c28f5c28f5c2p-4);
    EXPECT_EQ(r.rows_beyond_tol, 0);
    EXPECT_EQ(r.within_rounding_only, 0);
    EXPECT_EQ(r.endpoint_passed, 1);
    EXPECT_TRUE(r.finished->weakly_held.empty());
}

// One variable in [0, 1], a row x <= 5 that is far away, and -x^2 / 2. At 0 the basis is the slack.
class FinishedPointAtACorner : public ::testing::Test {
  protected:
    KernelResult solve_with(double cost, double upper = 1.0, bool declared = false) {
        q.cost = {cost};
        q.upper = {upper};
        KernelInput in = q.input();
        in.hessian = h.view();
        in.convex_declared = declared;
        KernelResult r = solve(in, {}, {}, declared ? "declared convex and is not" : "");
        EXPECT_EQ(r.x, Point{0.0});
        EXPECT_EQ(r.held_by, std::vector<HeldBy>{HeldBy::kLowerBound});
        return r;
    }
    Qp q{{{1.0}}, {{-kInf, 5.0}}, {{0.0, 1.0}}};
    Hessian h{1, {{0, 0, -1.0}}};
};

// Without a multiplier of its right sign, or with one within its limit 1e-8, 0 is a maximum, or can
// be one. One label leads down, and the solve goes to 1, where the gradient is -1 at the upper
// bound.
TEST_F(FinishedPointAtACorner, AMaximumAtAWeaklyActiveSideIsLeft) {
    for (const double cost : {0.0, -0x1p-40, 0x1p-40, 0x1p-27}) {
        SCOPED_TRACE(cost);
        q.cost = {cost};
        KernelInput in = q.input();
        in.hessian = h.view();
        const KernelResult r = solve(in);
        expect_optimal(r, Report::kCertified);
        EXPECT_EQ(r.x, Point{1.0});
        EXPECT_EQ(r.held_by, std::vector<HeldBy>{HeldBy::kUpperBound});
        EXPECT_EQ(r.bound_multipliers, Point{cost - 1.0});
        EXPECT_TRUE(r.finished->weakly_held.empty());
        EXPECT_EQ(r.search.released_sides, 1);
    }
}

// -x0 x1 on [0, 1]^2 from 0. Along each side alone the objective is constant and along (1, 1) it
// falls: 0 is no minimizer, and no label alone leads away. Both are weakly held, and the reduced
// Hessian over them has a 0 on its diagonal: no pivot, and not optimal.
// 178 x0^2 - x1^2 / 2 + p x0 at 0 in [-1, 1]^2, x0 + 0.075 x1 >= 0 with the price p. The row holds
// x0 with p and x1 with 0.075 p only: 9e-10, where 1e-8 begins to count. Up along x1 the objective
// falls by 1/2 at no slope at all. In the twin both parts count.
TEST(FinishedPoint, ARowHoldsInEveryColumnOrItIsWeak) {
    const Hessian h(2, {{0, 0, 356.0}, {1, 1, -1.0}});
    const auto at_zero = [&](const Point &cost, bool leave) {
        Qp q{{{1.0, 0.075}}, {{0.0, kInf}}, {{-1.0, 1.0}, {-1.0, 1.0}}};
        q.cost = cost;
        KernelInput in = q.input();
        in.hessian = h.view();
        KernelOptions options;
        options.leave_points = leave;
        return solve(in, warm({S::kBasic, S::kSuperbasic, S::kNonbasic}, {0.0, 0.0}), options);
    };
    KernelResult r = at_zero({1.2e-8, 0.0}, false);
    expect_end(r, KernelStatus::kInexact, KernelReason::kSecondOrderUnverified,
               Report::kUnverified);
    EXPECT_EQ(r.x, (Point{0.0, 0.0}));
    EXPECT_EQ(r.finished->weakly_held, std::vector<hc::Index>{2});
    r = at_zero({1.2e-8, 0.0}, true);
    EXPECT_EQ(r.x[1], 1.0);
    r = at_zero({2.4e-7, 1.8e-8}, true);
    expect_optimal(r, Report::kCertified);
    EXPECT_EQ(r.x, (Point{0.0, 0.0}));
    EXPECT_TRUE(r.finished->weakly_held.empty());
}

// 2 x0 + x1^2 + x1 x2 + x2^2 with x0 + 4e-9 x1 >= 0 in [-1, 1]^3 has its minimizer within 1e-8 of
// 0. The row holds x0 with 2, but x1 with 8e-9 only, so it is weak as a whole, and off the row,
// along x0, there is no curvature: the word is lost. A finer rule, which lets x1 alone leave the
// row, would show itself here.
TEST(FinishedPoint, ARowThatIsWeakInOneColumnCostsTheWord) {
    Qp q{{{1.0, 4e-9, 0.0}}, {{0.0, kInf}}, {{-1.0, 1.0}, {-1.0, 1.0}, {-1.0, 1.0}}};
    q.cost = {2.0, 0.0, 0.0};
    const Hessian h(3, {{1, 1, 2.0}, {2, 1, 1.0}, {2, 2, 2.0}});
    KernelInput in = q.input();
    in.hessian = h.view();
    const KernelResult r =
        solve(in, warm({S::kBasic, S::kSuperbasic, S::kSuperbasic, S::kNonbasic}, {0.0, 0.0, 0.0}));
    expect_end(r, KernelStatus::kInexact, KernelReason::kSecondOrderUnverified,
               Report::kUnverified);
    for (const double x : r.x) {
        EXPECT_NEAR(x, 0.0, 1e-8);
    }
    EXPECT_EQ(r.finished->weakly_held, std::vector<hc::Index>{3});
}

TEST(FinishedPoint, TwoWeaklyHeldSidesAreFactorizedTogether) {
    Qp q{{{1.0, 1.0}}, {{-kInf, 5.0}}, {{0.0, 1.0}, {0.0, 1.0}}};
    const Hessian h(2, {{1, 0, -1.0}});
    for (const double cost : {0.0, -0x1p-40}) {
        SCOPED_TRACE(cost);
        q.cost = {cost, 0.0};
        KernelInput in = q.input();
        in.hessian = h.view();
        const KernelResult r = solve(in);
        EXPECT_EQ(r.x, (Point{0.0, 0.0}));
        expect_end(r, KernelStatus::kInexact, KernelReason::kSecondOrderUnverified,
                   Report::kUnverified);
        EXPECT_TRUE(r.finished->caps.failed.empty());
        EXPECT_EQ(r.finished->weakly_held, (std::vector<hc::Index>{0, 1}));
        EXPECT_EQ(r.finished->evidence.joint_labels, 2);
        EXPECT_EQ(r.finished->evidence.joint_pivots, 0);
        EXPECT_EQ(r.finished->caps.weak_sides, 2);
        EXPECT_EQ(r.finished->search, DescentSearch::kNoneFound);
        EXPECT_EQ(r.within_rounding_only, 0);
    }
}

// The check of these tests (kernel_sets/ends.h) asks for a pivot of every label, which no reading
// of the point could tell.
TEST(FinishedPoint, TheCheckCountsThePivots) {
    const Qp q{{{1.0, 1.0}}, {{-kInf, 5.0}}, {{0.0, 1.0}, {0.0, 1.0}}};
    const Hessian h(2, {{0, 0, 1.0}, {1, 0, 0.5}, {1, 1, 1.0}});
    KernelInput in = q.input();
    in.hessian = h.view();
    KernelResult r = solve(in);
    expect_optimal(r, Report::kIndicated);
    EXPECT_EQ(r.finished->evidence.joint_pivots, 2);
    for (hc::Index hc::SecondOrderEvidence::*const count :
         {&hc::SecondOrderEvidence::joint_labels, &hc::SecondOrderEvidence::joint_pivots}) {
        --(r.finished->evidence.*count);
        EXPECT_NE(hven::kernel_sets::check_end(in, r)->false_word, "");
        ++(r.finished->evidence.*count);
    }
}

TEST_F(FinishedPointAtACorner, AStrictlyActiveSideIsOne) {
    for (const double cost : {1.0, 0x1p-26}) {
        SCOPED_TRACE(cost);
        const KernelResult r = solve_with(cost);
        expect_optimal(r, Report::kCertified);
        EXPECT_TRUE(r.finished->weakly_held.empty());
        EXPECT_EQ(r.finished->evidence.joint_labels, 0);
        EXPECT_EQ(r.finished->caps.weak_sides, 0);
        EXPECT_EQ(r.bound_multipliers, Point{cost});
    }
    expect_optimal(solve_with(0.0, 0.0), Report::kCertified); // no way to go at all
}

// On [0, 2^-30] the objective rises from 0 for either cost, but the smaller one is within its
// limit: with a cost that is changed by the tolerance 0 is the maximum.
TEST_F(FinishedPointAtACorner, ASideWithinItsLimitHoldsNothing) {
    for (const double cost : {0x1p-26, 0x1p-27}) {
        SCOPED_TRACE(cost);
        const KernelResult r = solve_with(cost, 0x1p-30);
        if (cost == 0x1p-26) {
            expect_optimal(r, Report::kCertified);
        } else {
            expect_end(r, KernelStatus::kInexact, KernelReason::kSecondOrderUnverified,
                       Report::kUnverified);
        }
        EXPECT_EQ(r.finished->weakly_held.size(), cost == 0x1p-27 ? 1U : 0U);
    }
}

// (x0 + x1 + x2)^2 / 2 + (x1 - x2)^2 / 2 - x2^2 / 2 + 5 x0 + 8 x1 + 2 x2 with x2 / 10 >= 0 and
// x2 <= 1. At x2 = 0 the least value is that at (-2, -3, 0), where x2 has the slope 0; from there
// it falls along (-2, 1, 1), by 1/2 up to x2 = 1. Started beside that point, where the slope is
// 2^-33 or 2^-31 and the row holds x with a price above 0.
TEST(FinishedPoint, ARowWithinItsLimitIsLeftForALowerPoint) {
    Qp q{{{0.0, 0.0, 0.1}}, {{0.0, kInf}}, {{-kInf, kInf}, {-kInf, kInf}, {-kInf, 1.0}}};
    q.cost = {5.0, 8.0, 2.0};
    const Hessian h(3, {{0, 0, 1.0}, {1, 0, 1.0}, {1, 1, 2.0}, {2, 0, 1.0}, {2, 2, 1.0}});
    KernelInput in = q.input();
    in.hessian = h.view();
    for (const double shift : {0.0, 0x1p-33, 0x1p-31}) {
        SCOPED_TRACE(shift);
        const KernelResult r =
            solve(in, warm({S::kSuperbasic, S::kSuperbasic, S::kBasic, S::kNonbasic},
                           {-2 + shift, -3, 0}));
        expect_optimal(r, Report::kCertified);
        EXPECT_EQ(r.x[2], 1.0);
        EXPECT_NEAR(r.finished->caps.objective.hi, -17.5, 1e-9);
    }
}

// min c x0 + x1 - x1^2 / 2 at x1 = 0 with 3 x0 + k x1 >= side. The double nearest to side / 3 is on
// the row, or above it by 2^-29, more than the tolerance: then the row has lost its multiplier c/3.
// That is no more than x0 allows, 1e-8 / 3. A row without a multiplier holds nothing, and one that
// x0 allows to lose it does not hold x0, although with k = 100 it holds x1.
TEST(FinishedPoint, ARowOffItsSideHoldsNothing) {
    const Hessian h(2, {{1, 1, -1.0}});
    for (const double k : {1.0, 100.0}) {
        for (const bool off : {false, true}) {
            SCOPED_TRACE(k);
            SCOPED_TRACE(off);
            Qp q{{{3.0, k}}, {{0x1p25 + (off ? 2.0 : 1.0), kInf}}, {{-kInf, kInf}, {0.0, 1.0}}};
            q.cost = {9e-9, 1.0};
            KernelInput in = q.input();
            in.hessian = h.view();
            const KernelResult r = solve(
                in, warm({S::kBasic, S::kNonbasic, S::kNonbasic}, {std::round(0x1p25 / 3.0), 0.0}));
            EXPECT_EQ(r.x[1], 0.0);
            EXPECT_EQ(r.finished->caps.by_column.rows_off_side, off ? 1 : 0);
            EXPECT_EQ(r.row_multipliers[0] == 0.0, off);
            expect_end(r, KernelStatus::kInexact, KernelReason::kSecondOrderUnverified,
                       Report::kUnverified);
            EXPECT_EQ(r.finished->weakly_held, std::vector<hc::Index>{2});
        }
    }
}

// 0.3 x0 + (0.3 + d y) x1 over x0 + x1 >= 0 and x0 + (1 + d) x1 >= 0, both working, and a third
// variable for the negative curvature. The second price is y = 3e-8, three times its limit. With
// d = 2^-28 the last digit of a cost is 1.5e-8 in it. For the list of the weakly held labels the
// returned number counts, and a certificate asks whether it is known to be above.
TEST(FinishedPoint, APriceWithinItsErrorIsNoProof) {
    const Hessian h(3, {{2, 2, -1.0}});
    for (const double d : {1.0, 0x1p-28}) {
        SCOPED_TRACE(d);
        Qp q{{{1.0, 1.0, 0.0}, {1.0, 1.0 + d, 0.0}},
             {{0.0, kInf}, {0.0, kInf}},
             {{-kInf, kInf}, {-kInf, kInf}, {0.0, 1.0}}};
        q.cost = {0.3, 0.3 + d * 3e-8, 1.0};
        KernelInput in = q.input();
        in.hessian = h.view();
        const KernelResult r = solve(
            in, warm({S::kBasic, S::kBasic, S::kNonbasic, S::kNonbasic, S::kNonbasic}, {0, 0, 0}));
        EXPECT_NEAR(r.row_multipliers[1], 3e-8, 1e-8);
        EXPECT_EQ(r.finished->caps.weak_sides, 0);
        EXPECT_TRUE(r.finished->weakly_held.empty());
        expect_optimal(r, d == 1.0 ? Report::kCertified : Report::kIndicated);
    }
}

// min x0^2 - x0 x1 + x1^2 / 2 - (1 + c) x1 with x0 + x1 <= 10 and x1 <= 2, from (1 + 2^-32, 2). x0
// is basic and has the slope 2^-31, which the solve with the basis gives to the row. The row does
// not hold x and is returned without a multiplier, and x1 with its own slope, 2^-32 + c. That is
// what counts: with c = 9.5e-9 it is within the limit 1e-8, and with the row's price it would not.
// Then x1 is free too in the factorization, H is positive definite, and no certificate is given.
TEST(FinishedPoint, ThePriceOfABoundIsTheOneThatIsReturned) {
    Qp q{{{1.0, 1.0}}, {{-kInf, 10.0}}, {{-kInf, kInf}, {-kInf, 2.0}}};
    const Hessian h(2, {{0, 0, 2.0}, {1, 0, -1.0}, {1, 1, 1.0}});
    const double x0 = 1.0 + 0x1p-32;
    KernelStart start = warm({S::kBasic, S::kNonbasic, S::kSuperbasic}, {x0, 2.0});
    start.labels.side[1] = NonbasicSide::kUpper;
    for (const double c : {9.5e-9, 1.1e-8}) {
        SCOPED_TRACE(c);
        q.cost = {0.0, -1.0 - c};
        KernelInput in = q.input();
        in.hessian = h.view();
        const KernelResult r = solve(in, start);
        expect_optimal(r, c > 1e-8 ? Report::kCertified : Report::kIndicated);
        EXPECT_EQ(r.finished->weakly_held,
                  c > 1e-8 ? std::vector<hc::Index>{} : std::vector<hc::Index>{1});
        EXPECT_EQ(r.finished->evidence.joint_pivots, c > 1e-8 ? 1 : 2);
        EXPECT_EQ(r.x, (Point{x0, 2.0}));
        EXPECT_EQ(r.row_multipliers, Point{0.0});
        EXPECT_NEAR(r.bound_multipliers[1], -0x1p-32 - c, 1e-15);
    }
}

// min x0 + x1 - x0^2 / 2 - x1^2 / 2 at 0 with x0 >= 2^-31: the row does not hold x, which oversteps
// its side within the tolerance. With the side at x, 0 is a strict minimizer.
TEST(FinishedPoint, AnotherSideMayBeOversteppedWithinTheTolerance) {
    Qp q{{{1.0, 0.0}}, {{0x1p-31, kInf}}, {{0.0, 1.0}, {0.0, 1.0}}};
    q.cost = {1.0, 1.0};
    const Hessian h(2, {{0, 0, -1.0}, {1, 1, -1.0}});
    KernelInput in = q.input();
    in.hessian = h.view();
    const KernelResult r = solve(in);
    expect_optimal(r, Report::kCertified);
    EXPECT_EQ(r.x, (Point{0.0, 0.0}));
    EXPECT_EQ(r.labels.state[2], S::kBasic);
}

// min 9e-10 f + 1.5e-5 l + 1e-6 f^2 / 2 - 1000 l^2 / 2 at 0 with f / 20000 + l >= 0 and l in [0,
// 1]. Along (-20000, 1) it falls without the slope of f being more than its tolerance. Where f is
// free that slope is taken out of its cost, and 0 is a strict minimizer. A bound f <= 0 has that
// slope for its multiplier, which is within the limit: f is free too in the factorization, which
// passes, and there is no certificate.
TEST(FinishedPoint, ASmallSlopeOfAFreeVariableAndOfABound) {
    for (const bool free : {true, false}) {
        SCOPED_TRACE(free);
        Qp q{{{5e-5, 1.0}}, {{0.0, kInf}}, {{-kInf, free ? kInf : 0.0}, {0.0, 1.0}}};
        q.cost = {9e-10, 1.5e-5};
        const Hessian h(2, {{0, 0, 1e-6}, {1, 1, -1000.0}});
        KernelInput in = q.input();
        in.hessian = h.view();
        const KernelResult r = solve(in);
        EXPECT_EQ(r.x, (Point{0.0, 0.0}));
        expect_optimal(r, free ? Report::kCertified : Report::kIndicated);
        EXPECT_EQ(r.finished->weakly_held.empty(), free);
        EXPECT_EQ(r.finished->evidence.joint_pivots, 1);
    }
}

// The kernel does not check the word. Here it is false, and 0 is the maximum: the exact check says
// so.
TEST_F(FinishedPointAtACorner, TheWordOfTheCallerIsEnough) {
    const KernelResult r = solve_with(0.0, 1.0, true);
    expect_optimal(r, Report::kDeclared);
    EXPECT_EQ(r.finished->weakly_held, std::vector<hc::Index>{0}); // that is said all the same
}

// x0 has no reason to move and is not on a bound: nothing is known along it. With H = 0 that does
// not matter, nor if x0 is in no term of the problem: then the objective is constant along it.
TEST(FinishedPoint, AVariableLeftBetweenItsBounds) {
    Qp q{{}, {}, {{0.0, 1.0}, {0.0, 1.0}}};
    KernelStart start;
    start.x = {0.5, 0.0};
    q.cost = {0.0, 1.0};
    KernelInput in = q.input();
    KernelResult r = solve(in, start);
    expect_optimal(r, Report::kConvex);
    EXPECT_EQ(r.x, start.x);
    EXPECT_EQ(r.held_by, (std::vector<HeldBy>{HeldBy::kNothing, HeldBy::kLowerBound}));
    const Hessian h(2, {{1, 1, -1.0}});
    in.hessian = h.view();
    r = solve(in, start);
    expect_optimal(r, Report::kCertified);
    EXPECT_EQ(r.x, start.x);
    EXPECT_TRUE(r.finished->weakly_held.empty());
    EXPECT_EQ(r.labels.state[0], S::kTemporary);
    // With -x0 x1 it is in H, and 0 along x0 alone.
    const Hessian coupled(2, {{1, 0, -1.0}, {1, 1, -1.0}});
    in.hessian = coupled.view();
    r = solve(in, start);
    expect_end(r, KernelStatus::kInexact, KernelReason::kSecondOrderUnverified,
               Report::kUnverified);
    EXPECT_EQ(r.finished->weakly_held, std::vector<hc::Index>{0});
    EXPECT_EQ(r.labels.state[0], S::kTemporary);
}

// The row x0 + x1 / 2 >= 1/2 holds at (0, 1), x1 is basic, and x2 to x4 are fixed at 1. The
// gradient in x0 is 2^18 + (1 + 2^-37) - 2^18, and 1 in double. The multiplier of the row is 10
// tolerance + 2^-49: beyond 10 tolerances, and within 10 tolerances times the exact gradient. So
// the row is weakly held, along with x1 off the row the curvature is -1, and the point is no
// answer.
TEST(FinishedPoint, ALimitIsReadWithTheRoundingOfItsGradient) {
    constexpr double kTolerance = 0x1p-14;
    constexpr double kPrice = 10.0 * kTolerance + 0x1p-49;
    const double inside = 1.0 + 0x1p-37;
    ASSERT_EQ(0x1p18 + inside - 0x1p18, 1.0);
    ASSERT_GT(kPrice, 10.0 * kTolerance);
    ASSERT_LT(kPrice, 10.0 * kTolerance * inside);
    Qp q{{{1.0, 0.5, 0.0, 0.0, 0.0}},
         {{0.5, kInf}},
         {{0.0, kInf}, {-kInf, kInf}, {1.0, 1.0}, {1.0, 1.0}, {1.0, 1.0}}};
    q.cost = {0.0, 1.0 + 0.5 * kPrice, 0.0, 0.0, 0.0};
    const Hessian h(5, {{1, 1, -1.0}, {2, 0, 0x1p18}, {3, 0, inside}, {4, 0, -0x1p18}});
    KernelInput in = q.input();
    in.hessian = h.view();
    in.optimality_tolerance = kTolerance;
    KernelOptions options;
    options.leave_points = false;
    const std::vector<S> states{S::kNonbasic, S::kBasic,    S::kNonbasic,
                                S::kNonbasic, S::kNonbasic, S::kNonbasic};
    const KernelResult r = solve(in, warm(states, {0.0, 1.0, 1.0, 1.0, 1.0}), options);
    expect_end(r, KernelStatus::kInexact, KernelReason::kSecondOrderUnverified,
               Report::kUnverified);
    EXPECT_EQ(r.x, (Point{0.0, 1.0, 1.0, 1.0, 1.0}));
    EXPECT_EQ(std::abs(r.row_multipliers[0]), kPrice);
    EXPECT_EQ(std::count(r.finished->weakly_held.begin(), r.finished->weakly_held.end(), 5), 1);
}

// min 2 x1 - x1^2 / 2 with x1 in [0, 1], at 0: x0 is in no term. Wherever it is and whatever its
// label says, the point is a minimizer, strict in x1.
TEST(FinishedPoint, AnEmptyColumnDoesNotHideTheSecondOrder) {
    const Hessian h(2, {{1, 1, -1.0}});
    for (const double x0 : {0.0, 0.5, 1.0}) {
        for (const bool boxed : {true, false}) {
            for (const bool row : {false, true}) {
                SCOPED_TRACE(x0);
                SCOPED_TRACE(boxed);
                SCOPED_TRACE(row);
                Qp q{{}, {}, {{0.0, 1.0}, {0.0, 1.0}}};
                if (row) {
                    q = Qp{{{0.0, 1.0}}, {{0.0, 5.0}}, {{0.0, 1.0}, {0.0, 1.0}}};
                }
                if (!boxed) {
                    q.lower[0] = -kInf;
                    q.upper[0] = kInf;
                }
                q.cost = {0.0, 2.0};
                KernelInput in = q.input();
                in.hessian = h.view();
                KernelStart start;
                start.x = {x0, 0.0};
                const KernelResult r = solve(in, start);
                expect_optimal(r, Report::kCertified);
                EXPECT_EQ(r.x, start.x);
                EXPECT_EQ(r.bound_multipliers[0], 0.0);
                EXPECT_TRUE(r.finished->weakly_held.empty());
                EXPECT_EQ(r.finished->evidence.columns_aside, 1);
            }
        }
    }
}

// The same with x0 fixed at 1: it cannot move, and the word leaves nothing aside.
TEST(FinishedPoint, AFixedVariableInNoTermIsNotLeftAside) {
    const Hessian h(2, {{1, 1, -1.0}});
    Qp q{{}, {}, {{1.0, 1.0}, {0.0, 1.0}}};
    q.cost = {0.0, 2.0};
    KernelInput in = q.input();
    in.hessian = h.view();
    const KernelResult r = solve(in);
    expect_optimal(r, Report::kCertified);
    EXPECT_EQ(r.x, (Point{1.0, 0.0}));
    EXPECT_EQ(r.finished->evidence.columns_aside, 0);
}

// x0 in a term, however small, or at a maximum: it goes on blocking. The kernel is kept from
// leaving the point, which it otherwise would where the objective falls.
TEST(FinishedPoint, AColumnWithATermIsNotLeftAside) {
    KernelOptions stay;
    stay.leave_points = false;
    enum class Term { kMaximum, kCost, kHessian, kRow };
    for (const Term term : {Term::kMaximum, Term::kCost, Term::kHessian, Term::kRow}) {
        SCOPED_TRACE(static_cast<int>(term));
        Qp q{{}, {}, {{-1.0, 1.0}, {0.0, 1.0}}};
        if (term == Term::kRow) {
            q = Qp{{{1e-300, 1.0}}, {{-kInf, 5.0}}, {{-1.0, 1.0}, {0.0, 1.0}}};
        }
        q.cost = {term == Term::kCost ? 1e-300 : 0.0, 1.0};
        const Hessian h = term == Term::kMaximum   ? Hessian(2, {{0, 0, -1.0}, {1, 1, -1.0}})
                          : term == Term::kHessian ? Hessian(2, {{1, 0, 1e-300}, {1, 1, -1.0}})
                                                   : Hessian(2, {{1, 1, -1.0}});
        KernelInput in = q.input();
        in.hessian = h.view();
        KernelStart start;
        start.x = {0.0, 0.0};
        const KernelResult r = solve(in, start, stay);
        EXPECT_EQ(r.x, start.x);
        expect_end(r, KernelStatus::kInexact, KernelReason::kSecondOrderUnverified,
                   Report::kUnverified);
        EXPECT_EQ(r.finished->weakly_held, std::vector<hc::Index>{0});
    }
}

// The search for a way down asks the two weak sides of -x0 x1 and not the third variable, which is
// in no term.
TEST(FinishedPoint, AnEmptyColumnIsNotAskedForAWayDown) {
    Qp q{{{1.0, 1.0, 0.0}}, {{-kInf, 5.0}}, {{0.0, 1.0}, {0.0, 1.0}, {0.0, 1.0}}};
    const Hessian h(3, {{1, 0, -1.0}});
    KernelInput in = q.input();
    in.hessian = h.view();
    const KernelResult r = solve(in);
    EXPECT_EQ(r.x, (Point{0.0, 0.0, 0.0}));
    expect_end(r, KernelStatus::kInexact, KernelReason::kSecondOrderUnverified,
               Report::kUnverified);
    EXPECT_EQ(r.finished->search, DescentSearch::kNoneFound);
    EXPECT_EQ(r.search.labels, 2);
}

// min x - x^2 / 2 on [0, 1] without a row: there is no basis that could be close to singular.
TEST(FinishedPoint, WithoutARowACornerIsProved) {
    Qp q{{}, {}, {{0.0, 1.0}}};
    q.cost = {1.0};
    const Hessian h(1, {{0, 0, -1.0}});
    KernelInput in = q.input();
    in.hessian = h.view();
    const KernelResult r = solve(in);
    expect_optimal(r, Report::kCertified);
}

// 2^-34 x_j + w_j / 2 = 0 with every x_j basic: the basis is 2^-34 times the unit matrix, and what
// can be proved of its smallest singular value falls with the number of rows.
TEST(FinishedPoint, ABoundBelowTheLimitIsNoProof) {
    for (const std::size_t m : {std::size_t{4}, std::size_t{16}}) {
        SCOPED_TRACE(m);
        std::vector<std::vector<double>> rows(m, std::vector<double>(2 * m, 0.0));
        std::vector<Qp::Sides> box(2 * m, {-1.0, 1.0});
        std::vector<S> states(3 * m, S::kNonbasic);
        for (std::size_t i = 0; i < m; ++i) {
            rows[i][i] = 0x1p-34;
            rows[i][m + i] = 0.5;
            box[m + i] = {0.0, 1.0};
            states[i] = S::kBasic;
        }
        Qp q{rows, std::vector<Qp::Sides>(m, {0.0, 0.0}), box};
        std::fill(q.cost.begin() + static_cast<std::ptrdiff_t>(m), q.cost.end(), 1.0);
        const Hessian h(static_cast<int>(2 * m),
                        {{static_cast<int>(m), static_cast<int>(m), -1.0}});
        KernelInput in = q.input();
        in.hessian = h.view();
        const KernelResult r = solve(in, warm(states));
        ASSERT_TRUE(r.finished.has_value()) << to_string(r.reason);
        EXPECT_EQ(r.optimality.repaired_columns, 0);
        expect_optimal(r, m == 4 ? Report::kCertified : Report::kIndicated);
    }
}

TEST(FinishedPoint, OneLimitForAProofAndForARepair) {
    EXPECT_EQ(hven::detail::basis::BasisTolerances{}.refuted, hc::kCertifiedBasisSigma);
}

// The basis is the triangle of ones and minus ones: no factorization shows that its smallest
// singular value is about 2^-40, but the reading of the certificate does. A variable goes out for a
// slack there, and nothing of it is left in the answer: the word stays, and so do the labels that
// the next solve starts from. The corner is held by its sides whatever the basis is.
struct TriangleOfOnes {
    static constexpr std::size_t m = 42;
    static std::vector<std::vector<double>> rows() {
        std::vector<std::vector<double>> a(m, std::vector<double>(m + 1, 0.0));
        for (std::size_t i = 0; i < m; ++i) {
            a[i][i] = 1.0;
            std::fill(a[i].begin() + static_cast<std::ptrdiff_t>(i) + 1, a[i].end() - 1, -1.0);
        }
        return a;
    }
    TriangleOfOnes() {
        q.lower.back() = 0.0;
        q.cost.back() = 1.0;
        std::fill_n(states.begin(), m, S::kBasic);
        in = q.input();
        in.hessian = h.view();
    }
    Qp q{rows(), std::vector<Qp::Sides>(m, {0.0, 0.0}), std::vector<Qp::Sides>(m + 1, {-1.0, 1.0})};
    const Hessian h{static_cast<int>(m + 1), {{static_cast<int>(m), static_cast<int>(m), -1.0}}};
    std::vector<S> states = std::vector<S>(2 * m + 1, S::kNonbasic);
    KernelInput in;
};
TEST(FinishedPoint, ARepairInTheCertificateChangesNothing) {
    const TriangleOfOnes t;
    int repairs = 0;
    KernelOptions options;
    options.trace = [&](const TraceEvent &e) { repairs += e.kind == TraceKind::kRepair ? 1 : 0; };
    const KernelResult r = solve(t.in, warm(t.states), options);
    expect_optimal(r, Report::kIndicated);
    EXPECT_EQ(repairs, 0);
    EXPECT_EQ(r.optimality.repaired_columns, 0);
    EXPECT_EQ(r.counters.exit_answer_discarded, 0);
    EXPECT_EQ(r.x, Point(t.m + 1, 0.0));
    EXPECT_EQ(r.labels.state, t.states);
}

// A layer that the caller keeps still has the number of superbasic labels of the solve before.
// Without rows it is not started again.
TEST(FinishedPoint, TheSolveBeforeWithTheSameLayerIsForgotten) {
    hven::detail::basis::BasisLayer layer{hven::detail::basis::BasisOptions{}};
    const Qp before{{{1.0}}, {{-kInf, 5.0}}, {{0.0, 1.0}}};
    KernelStart start;
    start.x = {0.5};
    (void)find_feasible_point(before.input(), start, {}, layer);
    ASSERT_EQ(layer.superbasics(), 1);

    Qp q{{}, {}, {{0.0, 1.0}}};
    q.cost = {1.0};
    const Hessian h(1, {{0, 0, -1.0}});
    KernelInput in = q.input();
    in.hessian = h.view();
    expect_optimal(minimize(in, {}, {}, layer), Report::kIndicated);
}

// x_i + x_(i-1) / 4 - w_i = 0 with x free and basic and w in [0, 1] at 0, where the objective
// w_i cost - w_i^2 / 2 has a strict corner. To certify the basis takes 240 solves, in each solve
// anew, more than the 200 that a layer allows for it by itself, and in a layer of its own: the kept
// one does none of them.
TEST(FinishedPoint, EachSolveWithAKeptLayerCertifiesItsBasis) {
    constexpr std::size_t m = 240;
    std::vector<std::vector<double>> rows(m, std::vector<double>(2 * m, 0.0));
    std::vector<Qp::Sides> box(2 * m, {-kInf, kInf});
    std::vector<Entry> entries;
    for (std::size_t i = 0; i < m; ++i) {
        rows[i][i] = 1.0;
        if (i > 0) {
            rows[i][i - 1] = 0.25;
        }
        rows[i][m + i] = -1.0;
        box[m + i] = {0.0, 1.0};
        entries.push_back({static_cast<int>(m + i), static_cast<int>(m + i), -1.0});
    }
    Qp q{rows, std::vector<Qp::Sides>(m, {0.0, 0.0}), box};
    const Hessian h(static_cast<int>(2 * m), entries);
    std::vector<S> states(3 * m, S::kNonbasic);
    std::fill_n(states.begin(), m, S::kBasic);
    hven::detail::basis::BasisLayer layer{hven::detail::basis::BasisOptions{}};
    KernelOptions options;
    options.certify_second_order = true;
    for (int k = 0; k < 3; ++k) {
        SCOPED_TRACE(k);
        std::fill(q.cost.begin() + m, q.cost.end(), 2.0 + 0.125 * k);
        KernelInput in = q.input();
        in.hessian = h.view();
        expect_optimal(minimize(in, warm(states), options, layer), Report::kCertified);
        EXPECT_EQ(layer.factor().counters().reading_solves, 0);
    }
}

// x is fixed at 1 + 1.15e-9, and the sides 1 + 0.9e-9 and 1 of the row cross within the tolerance:
// 0.7e-9 from the value between them, for which phase 1 has looked, and 1.15e-9 from the farther
// one. The answer counts from the caller's sides with either end. Read as two rows, the pair has no
// point within the tolerance, and both ends say so.
TEST(FinishedPoint, WhichSidesOfACrossedPairAreRead) {
    constexpr double at = 1.0 + 1.15e-9;
    const Qp q{{{1.0}}, {{1.0 + 0.9e-9, 1.0}}, {{at, at}}};
    for (const bool finish : {false, true}) {
        SCOPED_TRACE(finish);
        const auto end = [&](bool as_two) {
            KernelOptions o;
            o.crossed_rows_as_two = as_two;
            return finish ? minimize(q.input(), {}, o) : find_feasible_point(q.input(), {}, o);
        };
        const KernelResult as_two = end(true);
        EXPECT_EQ(as_two.reason, KernelReason::kFarkasCertificate);
        EXPECT_EQ(as_two.rows_beyond_tol, 1);
        const KernelResult r = end(false);
        EXPECT_EQ(r.x, Point{at});
        EXPECT_NEAR(r.row_violation_abs, 1.15e-9, 1e-15);
        EXPECT_EQ(r.status, finish ? KernelStatus::kInexact : KernelStatus::kNumericalError);
        EXPECT_EQ(r.reason,
                  finish ? KernelReason::kRowFeasibility : KernelReason::kFeasibilityUncertified)
            << to_string(r.reason);
        EXPECT_EQ(r.rows_beyond_tol, finish ? 1 : 0);
        EXPECT_EQ(r.within_rounding_only, -1);
    }
}

// ---- a subproblem with two local minimizers ----------------------------------------------------

// min p0 / 4 + p1 - p0^2 / 2 with p0 + p1 = 0 and p0 in [-1, 1]: the ends are 1/4 at -1 and -5/4 at
// 1. Which one is found depends on the start, and both are strict local minimizers. The objective
// tells a caller who compares with p = 0 that the first is no improvement.
class FinishedPointOfTwo : public ::testing::Test {
  protected:
    FinishedPointOfTwo() {
        q.cost = {0.25, 1.0};
        in = q.input();
        in.hessian = h.view();
        in.trust_radius = 4.0;
    }
    static void expect(const KernelResult &r, bool worse) {
        expect_optimal(r, Report::kCertified);
        EXPECT_EQ(r.x, worse ? (Point{-1.0, 1.0}) : (Point{1.0, -1.0}));
        ASSERT_TRUE(r.finished.has_value());
        const hc::TerminalCaps &caps = r.finished->caps;
        EXPECT_EQ(caps.objective.lo, worse ? 0.25 : -1.25);
        EXPECT_EQ(caps.objective.hi, worse ? 0.25 : -1.25);
        EXPECT_EQ(caps.curvature.lo, -1.0);
        EXPECT_EQ(caps.curvature.hi, -1.0);
        EXPECT_TRUE(caps.failed.empty());
        EXPECT_EQ(r.row_multipliers, Point{1.0});
        EXPECT_EQ(r.bound_multipliers, (Point{worse ? 0.25 : -1.75, 0.0}));
        EXPECT_EQ(r.held_by, (std::vector<HeldBy>{worse ? HeldBy::kLowerBound : HeldBy::kUpperBound,
                                                  HeldBy::kNothing}));
        EXPECT_EQ(r.endpoint_passed, 1);
        EXPECT_EQ(r.rows_beyond_tol, 0);
        EXPECT_EQ(r.row_violation_abs, 0.0);
        EXPECT_EQ(r.within_rounding_only, 0);
    }
    Qp q{{{1.0, 1.0}}, {{0.0, 0.0}}, {{-1.0, 1.0}, {-kInf, kInf}}};
    Hessian h{2, {{0, 0, -1.0}}};
    KernelInput in;
};

TEST_F(FinishedPointOfTwo, AWarmStartKeepsTheWorseOne) {
    expect(solve(in, warm({S::kNonbasic, S::kBasic, S::kNonbasic})), true);
}

TEST_F(FinishedPointOfTwo, AStartAtZeroFindsTheBetterOne) { expect(solve(in), false); }

TEST_F(FinishedPointOfTwo, ASeedOfWorkingSidesKeepsTheWorseOne) {
    KernelStart start = warm({S::kNonbasic, S::kSuperbasic, S::kNonbasic}, {0.0, 0.0});
    start.kind = StartKind::kSeeded;
    expect(solve(in, start), true);
}

// ---- a test that does not hold -----------------------------------------------------------------

// q(x) = -1e310 is no double. No test reads the objective; the tested pair is returned.
TEST(FinishedPoint, AnObjectiveBeyondTheRangeIsStillOptimal) {
    Qp q{{}, {}, {{0.0, 1e10}}};
    q.cost = {-1e300};
    KernelStart start;
    start.x = {1e10};
    expect_end(solve(q.input(), start), KernelStatus::kOptimal, KernelReason::kNone,
               Report::kConvex);
}

// ---- what holds a variable ---------------------------------------------------------------------

TEST(FinishedPoint, TheWindowAndTheBoundsOfTheCaller) {
    Qp q{{}, {}, {{0.0, 10.0}}};
    const auto held = [&](double cost, double radius) {
        q.cost = {cost};
        KernelInput in = q.input();
        in.trust_radius = radius;
        const KernelResult r = solve(in);
        EXPECT_EQ(r.status, KernelStatus::kOptimal);
        return r.held_by.at(0);
    };
    EXPECT_EQ(held(-1.0, kInf), HeldBy::kUpperBound);
    EXPECT_EQ(held(-1.0, 1.0), HeldBy::kWindowUpper);
    EXPECT_EQ(held(-1.0, 10.0), HeldBy::kUpperBound); // both are there
    EXPECT_EQ(held(1.0, 1.0), HeldBy::kLowerBound);
    // The window has one value. The sign of the multiplier names the side.
    EXPECT_EQ(held(-1.0, 0.0), HeldBy::kWindowUpper);
    EXPECT_EQ(held(1.0, 0.0), HeldBy::kLowerBound);
    EXPECT_EQ(held(0.0, 0.0), HeldBy::kLowerBound);
    q.lower = {-10.0};
    EXPECT_EQ(held(1.0, 1.0), HeldBy::kWindowLower);
    EXPECT_EQ(held(1.0, 0.0), HeldBy::kWindowLower);
    EXPECT_EQ(held(0.0, 0.0), HeldBy::kWindowLower); // no bound of the caller is here
    q.upper = {0.0};
    EXPECT_EQ(held(0.0, 0.0), HeldBy::kUpperBound);
    // Crossed by a rounding: its value is neither of the two.
    q.lower = {0.5e-9};
    EXPECT_EQ(held(1.0, kInf), HeldBy::kLowerBound);
    EXPECT_EQ(held(-1.0, kInf), HeldBy::kUpperBound);
}

// 1024 x0 + x1 <= 1.5 v and -1024 x0 + x1 >= 0 with v = 2^-21 and x1 >= 0.9 v. The bounds of x0,
// 2^-30 and 0, cross, and no value between them is feasible: the pair gets its whole range. The end
// of it at which x0 stands is a bound of the caller and not the window.
TEST(FinishedPoint, ABoundOfAPairThatWasOpenedIsTheCallers) {
    constexpr double v = 0x1p-21;
    Qp q{{{1024.0, 1.0}, {-1024.0, 1.0}},
         {{-kInf, 1.5 * v}, {0.0, kInf}},
         {{0x1p-30, 0.0}, {0.9 * v, 1.0}}};
    q.cost = {1.0, 0.0};
    const KernelResult r = minimize(q.input(), {});
    EXPECT_EQ(r.status, KernelStatus::kOptimal) << to_string(r.reason);
    EXPECT_EQ(r.counters.bounds_opened, 1);
    EXPECT_EQ(r.x[0], 0.0);
    EXPECT_EQ(r.held_by.at(0), HeldBy::kLowerBound);
}

// At the limit the signs are those of the last evaluation: both bounds of x2 are 1, and its
// multiplier -1 says that the upper one holds it.
TEST(FinishedPoint, AtTheLimitTheSignOfAnUntestedMultiplierNamesTheSide) {
    Qp q{{}, {}, {{0.0, 1.0}, {0.0, 1.0}, {1.0, 1.0}}};
    q.cost = {-1.0, -1.0, -1.0};
    KernelOptions options;
    options.max_iterations = 2;
    const KernelResult r = solve(q.input(), {}, options);
    EXPECT_EQ(r.status, KernelStatus::kIterationLimit);
    ASSERT_EQ(r.multiplier_state, MultiplierState::kUntested);
    EXPECT_EQ(r.bound_multipliers.at(2), -1.0);
    EXPECT_EQ(r.held_by.at(2), HeldBy::kUpperBound);
}

// ---- how the multipliers are to be read --------------------------------------------------------

TEST(FinishedPoint, TheStateOfTheMultipliers) {
    Qp free{{}, {}, {{-kInf, kInf}}};
    const Hessian h(1, {{0, 0, 1.0}});
    KernelInput in = free.input();
    in.hessian = h.view();
    KernelResult r = solve(in);
    expect_optimal(r, Report::kConvex); // tested, although all are 0
    EXPECT_EQ(r.bound_multipliers, Point{0.0});

    Qp two{{}, {}, {{0.0, 1.0}, {0.0, 1.0}}};
    two.cost = {-1.0, -1.0};
    KernelOptions options;
    options.max_iterations = 2;
    r = solve(two.input(), {}, options);
    EXPECT_EQ(r.status, KernelStatus::kIterationLimit);
    EXPECT_EQ(r.multiplier_state, MultiplierState::kUntested);
    EXPECT_FALSE(r.finished.has_value());
    EXPECT_EQ(r.within_rounding_only, -1);
    EXPECT_EQ(r.endpoint_passed, 1);

    two.upper = {kInf, 1.0};
    r = solve(two.input());
    EXPECT_EQ(r.reason, KernelReason::kUnbounded);
    EXPECT_EQ(r.multiplier_state, MultiplierState::kZeroed);
    EXPECT_EQ(r.bound_multipliers, (Point{0.0, 0.0}));

    Qp far{{{1.0}}, {{2.0, kInf}}, {{0.0, 1.0}}};
    far.cost = {1.0};
    r = solve(far.input());
    ASSERT_EQ(r.status, KernelStatus::kInfeasible);
    EXPECT_EQ(r.multiplier_state, MultiplierState::kProof);
    EXPECT_EQ(r.within_rounding_only, -1);

    far.lower = {3.0};
    r = solve(far.input());
    EXPECT_EQ(r.reason, KernelReason::kCrossedBounds);
    EXPECT_EQ(r.multiplier_state, MultiplierState::kZeroed);
    EXPECT_EQ(r.held_by, std::vector<HeldBy>{HeldBy::kNothing});
    EXPECT_EQ(r.endpoint_passed, -1);
    EXPECT_EQ(r.rows_beyond_tol, -1);
    EXPECT_EQ(r.within_rounding_only, -1);
}

// ---- rows missed by no more than rounding explains ---------------------------------------------

// 3x = 2^25: the nearest double misses it by 2^-29, more than the tolerance 1e-9 and less than what
// rounding explains. No double meets it within the tolerance, so there is no such answer.
TEST(FinishedPoint, ARowMissedByTheRoundingOfItsNumbers) {
    Qp q{{{3.0}}, {{0x1p25, 0x1p25}}, {{-kInf, kInf}}};
    q.cost = {1.0};
    KernelResult r = solve(q.input());
    expect_end(r, KernelStatus::kInexact, KernelReason::kRowFeasibility, Report::kConvex);
    EXPECT_EQ(r.row_violation_abs, 0x1p-29);
    EXPECT_EQ(r.within_rounding_only, 1);
    EXPECT_EQ(r.rows_beyond_tol, 0);
    r = find_feasible_point(q.input(), {});
    EXPECT_EQ(r.status, KernelStatus::kNumericalError);
    EXPECT_EQ(r.reason, KernelReason::kFeasibilityUncertified) << to_string(r.reason);
    EXPECT_EQ(r.within_rounding_only, 1);
    EXPECT_EQ(r.rows_beyond_tol, 0);
    EXPECT_FALSE(r.finished.has_value());
    KernelInput in = q.input();
    in.feasibility_tolerance = 0x1p-29; // no more than that is asked
    expect_optimal(solve(in), Report::kConvex);
    EXPECT_EQ(find_feasible_point(in, {}).status, KernelStatus::kFeasible);
    q.row_lower = q.row_upper = {3.0};
    r = solve(q.input());
    expect_optimal(r, Report::kConvex);
    EXPECT_EQ(r.within_rounding_only, 0);
}

// u - v = 0 and u - v = 1 have no common point. From 1e16 on u - 1 rounds to u, and the row that is
// missed by 1 is within what double precision resolves there. That must not make a point of it.
TEST(FinishedPoint, RowsThatContradictEachOtherHaveNoAnswer) {
    Qp q{{{1.0, -1.0}, {1.0, -1.0}}, {{0.0, 0.0}, {1.0, 1.0}}, {{-kInf, kInf}, {-kInf, kInf}}};
    int explained = 0;
    for (const double cost : {0.0, 1.0}) {
        for (const double x : {0.0, 1.0, 1e8, 2e15, 1e16, 1e17, 1e20}) {
            for (const std::vector<S> &states :
                 {std::vector<S>{S::kSuperbasic, S::kBasic, S::kNonbasic, S::kBasic},
                  std::vector<S>{S::kSuperbasic, S::kBasic, S::kBasic, S::kNonbasic}}) {
                SCOPED_TRACE(x);
                SCOPED_TRACE(cost);
                q.cost = {cost, -cost};
                const KernelStart start = warm(states, {x, x});
                for (const KernelResult &r :
                     {solve(q.input(), start), find_feasible_point(q.input(), start)}) {
                    EXPECT_NE(r.status, KernelStatus::kOptimal);
                    EXPECT_NE(r.status, KernelStatus::kFeasible);
                    EXPECT_NE(r.within_rounding_only, 0);
                    if (r.within_rounding_only == 1) {
                        ++explained;
                        EXPECT_GE(r.row_violation_abs, 0.5);
                    }
                    if (x < 1e15) {
                        EXPECT_EQ(r.reason, KernelReason::kFarkasCertificate)
                            << to_string(r.reason);
                    }
                }
            }
        }
    }
    EXPECT_GT(explained, 0);
}

// min v - u with u - v <= 1: the optimum is -1. Far out v = u - 1 rounds to u, where the row is
// met, 1 away from the side that its multiplier needs. The rounding of u - v explains that, so the
// multiplier is returned; the point stays inexact.
TEST(FinishedPoint, ARowFarFromItsSideHoldsNothing) {
    Qp q{{{1.0, -1.0}}, {{-kInf, 1.0}}, {{-kInf, kInf}, {-kInf, kInf}}};
    q.cost = {-1.0, 1.0};
    for (const double x : {2e15, 1e16, 1e17, 1e20}) {
        SCOPED_TRACE(x);
        KernelStart start = warm({S::kSuperbasic, S::kBasic, S::kNonbasic}, {x, x});
        start.labels.side[2] = NonbasicSide::kUpper;
        const KernelResult r = solve(q.input(), start);
        const bool reached = x == 2e15;
        EXPECT_EQ(r.x[0] - r.x[1], reached ? 1.0 : 0.0);
        EXPECT_EQ(r.status, reached ? KernelStatus::kOptimal : KernelStatus::kInexact);
        EXPECT_EQ(r.reason, reached ? KernelReason::kNone : KernelReason::kComplementarity)
            << to_string(r.reason);
        EXPECT_EQ(r.within_rounding_only, reached ? 0 : 1);
        EXPECT_EQ(r.row_violation_abs, 0.0);
        EXPECT_EQ(r.row_multipliers, Point{-1.0});
    }
}

// The same row beside u + v = 2e16 with the multiplier 1e12: the multiplier -1 of the row is below
// what the tests of the columns let pass. The point is optimal without it, and it is not put back.
TEST(FinishedPoint, ARowFarFromItsSideThatIsNotNeededLeavesThePointOptimal) {
    Qp q{{{1.0, -1.0}, {1.0, 1.0}}, {{-kInf, 1.0}, {2e16, 2e16}}, {{-kInf, kInf}, {-kInf, kInf}}};
    q.cost = {1e12 - 1.0, 1e12 + 1.0};
    KernelStart start = warm({S::kBasic, S::kBasic, S::kNonbasic, S::kNonbasic}, {1e16, 1e16});
    start.labels.side[2] = NonbasicSide::kUpper;
    const KernelResult r = solve(q.input(), start);
    expect_optimal(r, Report::kConvex);
    EXPECT_EQ(r.x, (Point{1e16, 1e16}));
    EXPECT_EQ(r.row_multipliers, (Point{0.0, 1e12}));
    EXPECT_EQ(r.finished->caps.by_column.rows_off_side, 1);
    EXPECT_FALSE(r.finished->caps.by_column.off_side_by_rounding);
}

// min x with 3x >= 2^25: the returned x is the double nearest to the answer, and it misses the row
// by 2^-29. The word is that of a missed row, and the multiplier 1/3 is there.
TEST(FinishedPoint, ARowMissedByRoundingKeepsItsMultiplier) {
    Qp q{{{3.0}}, {{0x1p25, kInf}}, {{-kInf, kInf}}};
    q.cost = {1.0};
    KernelStart start = warm({S::kBasic, S::kNonbasic}, {0x1p25 / 3.0});
    const KernelResult r = solve(q.input(), start);
    EXPECT_EQ(r.x, Point{0x1p25 / 3.0});
    EXPECT_EQ(r.status, KernelStatus::kInexact);
    EXPECT_EQ(r.reason, KernelReason::kRowFeasibility) << to_string(r.reason);
    EXPECT_EQ(r.within_rounding_only, 1);
    ASSERT_TRUE(r.finished.has_value());
    EXPECT_TRUE(r.finished->caps.failed.contains(hc::Cap::kRows));
    EXPECT_FALSE(r.finished->caps.failed.contains(hc::Cap::kComplementarity));
    EXPECT_EQ(r.row_multipliers, Point{1.0 / 3.0});
}

// 0 x is asked to be at least 0 and at most -2^-30: at every x the upper side is missed by the
// tolerance itself. That is allowed, and every report says so.
TEST(FinishedPoint, ARowMissedByTheToleranceItselfIsMet) {
    Qp q{{{0.0}}, {{0.0, -0x1p-30}}, {{0.0, 1.0}}};
    q.cost = {1.0};
    KernelInput in = q.input();
    in.feasibility_tolerance = 0x1p-30;
    const KernelResult r = solve(in);
    expect_optimal(r, Report::kConvex);
    const KernelResult alone = find_feasible_point(in, {});
    EXPECT_EQ(alone.status, KernelStatus::kFeasible) << to_string(alone.reason);
    for (const KernelResult *one : {&r, &alone}) {
        EXPECT_EQ(one->row_violation_abs, 0x1p-30);
        EXPECT_EQ(one->rows_beyond_tol, 0);
        EXPECT_EQ(one->within_rounding_only, 0);
    }
}

// The sides cross by 0.9e-9 around 1, and the point is between them: each is missed by half.
TEST(FinishedPoint, ACrossedPairOfRowSidesIsReadWithBoth) {
    Qp q{{{1.0}}, {{1.0 + 0.9e-9, 1.0}}, {{-kInf, kInf}}};
    q.cost = {1.0};
    const KernelResult r = solve(q.input());
    expect_optimal(r, Report::kConvex);
    EXPECT_NEAR(r.row_violation_abs, 0.45e-9, 1e-15);
    EXPECT_EQ(r.rows_beyond_tol, 0);
    EXPECT_NEAR(r.finished->caps.rows.violation_absolute, 0.45e-9, 1e-15);
}

// At x = 1e-9 both sides, 2e-9 and 0, are missed by no more than the tolerance 1e-9. The row holds
// x there. Judged like the bounds of a variable the two contradict each other.
TEST(FinishedPoint, RowSidesCanCrossByTwiceTheTolerance) {
    Qp q{{{1.0}}, {{2e-9, 0.0}}, {{-kInf, kInf}}};
    for (const double cost : {-1.0, 1.0}) {
        SCOPED_TRACE(cost);
        q.cost = {cost};
        const KernelResult r = solve(q.input());
        EXPECT_EQ(r.status, KernelStatus::kOptimal) << to_string(r.reason);
        EXPECT_EQ(r.x, Point{1e-9});
        EXPECT_EQ(r.row_multipliers, Point{cost});
        EXPECT_EQ(r.row_violation_abs, 1e-9);
        EXPECT_EQ(r.rows_beyond_tol, 0);
        EXPECT_EQ(r.within_rounding_only, 0);
        // The multiplier belongs to the value that the row was held at, and x is there.
        ASSERT_TRUE(r.finished.has_value());
        EXPECT_LT(r.finished->caps.complementarity.size, 1e-20);
    }
    EXPECT_EQ(find_feasible_point(q.input(), {}).status, KernelStatus::kFeasible);
    KernelOptions o;
    o.crossed_rows_as_two = false;
    for (const KernelResult &w : {solve(q.input(), {}, o), find_feasible_point(q.input(), {}, o)}) {
        EXPECT_EQ(w.status, KernelStatus::kInfeasible);
        EXPECT_EQ(w.reason, KernelReason::kCrossedBounds) << to_string(w.reason);
        EXPECT_EQ(w.label, 1);
    }
}

// ---- "unbounded" at a point that misses a row --------------------------------------------------

// x0 x1 - x0 with row 3 x1 = r, which holds x1. Along x0 the curvature is 0 and H d = (0, 1): the
// slope x1 - 1 depends on x1. For r = 1 the row is missed by a rounding, for r = 3/4 it is not.
TEST(FinishedPoint, ASlopeThatRestsOnAMissedRowIsNotCalledUnbounded) {
    const Hessian mixed(2, {{1, 0, 1.0}});
    const Hessian falling(2, {{0, 0, -1.0}, {1, 0, 1.0}});
    const auto end = [&](double r, const Hessian *h) {
        Qp q{{{0.0, 3.0}}, {{r, r}}, {{0.0, kInf}, {-kInf, kInf}}};
        q.cost = {-1.0, 0.0};
        KernelInput in = q.input();
        if (h != nullptr) {
            in.hessian = h->view();
        }
        KernelResult out = solve(in, warm({S::kSuperbasic, S::kBasic, S::kNonbasic}));
        EXPECT_EQ(out.x[0], 0.0);
        return out;
    };
    const KernelResult withheld = end(1.0, &mixed);
    EXPECT_GT(withheld.row_violation_abs, 0.0);
    EXPECT_EQ(withheld.status, KernelStatus::kInexact);
    EXPECT_EQ(withheld.reason, KernelReason::kStationarity) << to_string(withheld.reason);
    EXPECT_EQ(withheld.optimality.unbounded_withheld, 2); // and after the second chance
    EXPECT_EQ(withheld.optimality.ray_exact, -1);
    EXPECT_EQ(withheld.optimality.releases_undone, 2);
    // Without one of the three it stands.
    for (const KernelResult &r : {end(0.75, &mixed), end(1.0, nullptr), end(1.0, &falling)}) {
        EXPECT_EQ(r.reason, KernelReason::kUnbounded) << to_string(r.reason);
        EXPECT_EQ(r.optimality.unbounded_withheld, 0);
        EXPECT_EQ(r.optimality.ray_exact, 1);
    }
}

// ---- the point 0 in place of the end ------------------------------------------------------------

namespace repeat = hven::kernel_test::repeat;

// x0^2 / 2 + coupling x0 x1 + x1 + 3 x2 with x1 >= 0, 1000 x2 >= 0 and x0 + x1 <= 2^-32 from
// (2^-31, 0, 0). The gradient there is within its tolerance and the last row is missed within its
// own, so this is the end. The value is 2^-63.
struct BesideZero {
    explicit BesideZero(double coupling, double cost = 1.0)
        : h(3, {{0, 0, 1.0}, {1, 0, coupling}}) {
        q.cost = {0.0, cost, 3.0};
        in = q.input();
        in.hessian = h.view();
    }
    [[nodiscard]] KernelResult end(bool certify = false) const {
        KernelOptions options;
        options.certify_second_order = certify;
        KernelStart start =
            warm({S::kSuperbasic, S::kNonbasic, S::kBasic, S::kNonbasic, S::kBasic}, first);
        KernelResult r = minimize(in, start, options);
        EXPECT_EQ(r.status, KernelStatus::kOptimal) << to_string(r.reason);
        EXPECT_EQ(r.x, first);
        return r;
    }
    Point first{0x1p-31, 0.0, 0.0};
    Qp q{{{0.0, 0.0, 1000.0}, {1.0, 1.0, 0.0}},
         {{0.0, kInf}, {-kInf, 0x1p-32}},
         {{-4.0, 4.0}, {0.0, 1.0}, {-4.0, 4.0}}};
    Hessian h;
    KernelInput in;
};

void expect_refused(const KernelInput &in, const KernelResult &end) {
    KernelResult r = end;
    EXPECT_FALSE(move_end_to_zero(in, r));
    repeat::expect_same({{}, r}, {{}, end});
    if (end.finished) {
        EXPECT_EQ(r.finished->caps.stationarity.largest, end.finished->caps.stationarity.largest);
        EXPECT_EQ(r.finished->caps.rows.violation_absolute,
                  end.finished->caps.rows.violation_absolute);
    }
}

// Everything that speaks of the point is that of 0, and the exact check says so. A certificate was
// one for the prices of the end.
TEST(FinishedPoint, AnEndBesideZeroIsMovedToIt) {
    for (const auto &[coupling, certify, report] :
         {std::tuple{0.0, false, Report::kConvex}, std::tuple{1.0, false, Report::kIndicated},
          std::tuple{1.0, true, Report::kCertified}}) {
        SCOPED_TRACE(static_cast<int>(report));
        const BesideZero p(coupling);
        const KernelResult end = p.end(certify);
        ASSERT_TRUE(end.finished.has_value());
        EXPECT_EQ(end.finished->report, report);
        EXPECT_EQ(end.row_violation_abs, 0x1p-32);
        EXPECT_EQ(end.row_violation_row, 1);
        EXPECT_NEAR(end.bound_multipliers[1], 1.0 + coupling * 0x1p-31, 1e-15);
        KernelResult r = end;
        ASSERT_TRUE(move_end_to_zero(p.in, r));
        check(p.in, r);
        EXPECT_EQ(r.x, (Point{0.0, 0.0, 0.0}));
        EXPECT_EQ(r.bound_multipliers, (Point{0.0, 1.0, 0.0}));
        EXPECT_EQ(r.row_multipliers.size(), 2U);
        EXPECT_NEAR(r.row_multipliers[0], 0.003, 1e-17);
        EXPECT_EQ(r.row_multipliers[1], 0.0);
        EXPECT_EQ(r.row_violation_abs, 0.0);
        EXPECT_EQ(r.row_violation_row, -1);
        EXPECT_EQ(r.endpoint_passed, 1);
        // The value is formed only where a certificate was asked for (KernelOptions).
        EXPECT_EQ(r.finished->caps.objective.formed(), certify);
        if (certify) {
            EXPECT_EQ(end.finished->caps.objective.hi, 0x1p-63);
            EXPECT_EQ(r.finished->caps.objective.lo, 0.0);
            EXPECT_EQ(r.finished->caps.objective.hi, 0.0);
        }
        EXPECT_EQ(r.finished->report,
                  report == Report::kConvex ? Report::kConvex : Report::kIndicated);
        EXPECT_TRUE(r.finished->weakly_held.empty());
        EXPECT_EQ(r.held_by, end.held_by);
        EXPECT_EQ(r.labels.state, end.labels.state);
        EXPECT_EQ(r.iterations, end.iterations);
    }
}

// The price of x1 is 9.9e-9 at 0 and above 1e-8, where it begins to count, at the end. A
// declaration does not speak of the labels, and the list is that of 0.
TEST(FinishedPoint, AnEndIsNotMovedWhereASideBecomesWeak) {
    const BesideZero p(4.0, 9.9e-9);
    const KernelResult end = p.end();
    ASSERT_TRUE(end.finished.has_value());
    EXPECT_TRUE(end.finished->weakly_held.empty());
    expect_refused(p.in, end);

    KernelResult certified = end;
    certified.finished->report = Report::kCertified;
    expect_refused(p.in, certified);

    KernelResult declared = end;
    declared.finished->report = Report::kDeclared;
    ASSERT_TRUE(move_end_to_zero(p.in, declared));
    EXPECT_EQ(declared.finished->report, Report::kDeclared);
    EXPECT_EQ(declared.finished->weakly_held, std::vector<hc::Index>{1});

    KernelResult asked = end; // as if it had been asked for
    asked.finished->weakly_held = {1};
    ASSERT_TRUE(move_end_to_zero(p.in, asked));
    EXPECT_EQ(asked.finished->report, Report::kIndicated);
}

TEST(FinishedPoint, AnEndThatIsNoneOrNotBesideZeroIsNotMoved) {
    const BesideZero p(1.0);
    const KernelResult end = p.end();
    KernelResult r = end;
    r.status = KernelStatus::kInexact;
    expect_refused(p.in, r);
    r = end;
    r.finished.reset();
    expect_refused(p.in, r);
    r = end;
    r.fall_since_left.emplace();
    expect_refused(p.in, r);

    KernelInput in = p.in; // sides that cross within the tolerance, and meet at 0
    const Point lower{-4.0, 0x1p-40, -4.0};
    const Point upper{4.0, -0x1p-40, 4.0};
    in.lower = lower;
    in.upper = upper;
    expect_refused(in, end);
    const Point below{4.0, -1.0, 4.0}; // and by more
    in.lower = p.in.lower;
    in.upper = below;
    expect_refused(in, end);

    in = p.in; // a bound, and then a row, that is held beside 0
    const Point beside{-4.0, -0x1p-40, -4.0};
    in.lower = beside;
    expect_refused(in, end);
    in = p.in;
    const Point row_beside{-0x1p-40, -kInf};
    in.row_lower = row_beside;
    expect_refused(in, end);

    in = p.in; // 0 is not stationary
    const Point cost{-0x1p-20, 1.0, 3.0};
    in.cost = cost;
    expect_refused(in, end);
}

} // namespace

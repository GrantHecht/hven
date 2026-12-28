// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// The question whether the label that has moved to a minimizer joins the factor of the reduced
// Hessian, and what becomes of one that does not: it is held there, a temporary. The numbers are
// worked out by hand. OptimalityPhaseSeam leaves the first choice of labels out, so that each has
// to join by itself, and gives the questions the answers that no small problem leads to.

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <limits>
#include <optional>
#include <span>
#include <utility>
#include <vector>

#include <gtest/gtest.h>

#include <hven/detail/qp/kernel/basis_factor_seam.h>
#include <hven/detail/qp/kernel/optimality_phase.h>
#include <hven/detail/qp/kernel/optimality_phase_seam.h>

#include "qp/support/kernel_test_support.h"

namespace {

using namespace hven::detail::kernel;
using hven::kernel_test::events;
using hven::kernel_test::kInf;
using hven::kernel_test::Qp;
using Phase = hven::detail::testing::OptimalityPhaseSeam;
using Lu = hven::detail::testing::BasisFactorSeam;
using Report = hven::detail::cert::SecondOrder;
using S = LabelState;
namespace hc = hven::detail::cert;
using Point = std::vector<double>;
using Labels = std::vector<hc::Index>;

constexpr Qp::Sides kFree{-kInf, kInf};

class LabelTrial : public ::testing::Test {
  protected:
    void SetUp() override {
        reset();
        Phase::free_releases = 0; // the seam that refuses a release is asked at each one
        Phase::holds_back = [](hc::Index) { return true; };
        Phase::on_joining = [this](ReducedEntries &column, hc::Index l) {
            tried.push_back(l);
            if (answer && answer(l) && !column.entry.empty()) {
                column.entry.back() = 0.0; // no curvature is left beside the others
            }
        };
    }
    void TearDown() override { reset(); }
    static void reset() {
        Phase::reset();
        Lu::reset();
    }
    // H dense, by rows; its zeros are not given.
    KernelResult solve(const Qp &q, const std::vector<Point> &h) {
        std::vector<hc::Index> outer{0};
        std::vector<hc::Index> inner;
        Point values;
        for (const Point &r : h) {
            for (std::size_t k = 0; k < r.size(); ++k) {
                if (r[k] != 0.0) {
                    inner.push_back(static_cast<hc::Index>(k));
                    values.push_back(r[k]);
                }
            }
            outer.push_back(static_cast<hc::Index>(values.size()));
        }
        KernelInput in = q.input();
        in.hessian = {static_cast<hc::Index>(h.size()), outer.data(), inner.data(), values.data()};
        in.convex_declared = convex;
        tried.clear();
        trace.clear();
        options.trace = [this](const TraceEvent &e) { trace.push_back(e); };
        return minimize(in, start, options);
    }
    static void expect_end(const KernelResult &r, KernelStatus status, KernelReason reason,
                           Report report, const Point &x) {
        EXPECT_EQ(r.status, status);
        EXPECT_EQ(r.reason, reason) << to_string(r.reason);
        ASSERT_TRUE(r.finished.has_value());
        EXPECT_EQ(r.finished->report, report);
        EXPECT_EQ(r.x, x);
    }
    // The labels in the order in which they were released.
    [[nodiscard]] Labels released() const {
        Labels out;
        for (const TraceEvent &e : trace) {
            if (e.kind == TraceKind::kEnter) {
                out.push_back(e.label);
            }
        }
        return out;
    }

    std::function<bool(hc::Index)> answer; // whether this label is refused
    Labels tried;                          // the labels that asked, in their order
    KernelStart start;
    KernelOptions options;
    bool convex = false; // the caller says so
    std::vector<TraceEvent> trace;
};

// Under the rules by column a multiplier between 1e-9 and about 1e-8 is worth a step, although the
// point passes with it: such a label can be released too.
class LabelTrialByColumn : public LabelTrial {
  protected:
    LabelTrialByColumn() { options.dual_rule = hc::DualRule::kOwnGradient; }
};

// ---- a refused label ---------------------------------------------------------------------------

// What is left of a column beside the others is one. Of x1 only 2^-47 is left beside x0, where 100
// u is asked for, and it is left out of the first factor. With 2^-45 it is taken. x2 has nothing to
// do with either and is taken both times, and x3 can be released. The factorization at the end asks
// for as much as the first one.
TEST_F(LabelTrial, NearlyEqualColumnsAreRefused) {
    Phase::holds_back = nullptr;
    for (const double left : {0x1p-47, 0x1p-45}) {
        SCOPED_TRACE(left);
        Qp q{{}, {}, {kFree, kFree, kFree, {0.0, 1.0}}};
        q.cost = {0.0, 0.0, 0.0, -2.0};
        const KernelResult r = solve(q, {{1.0, 1.0, 0.0, 0.0},
                                         {1.0, 1.0 + left, 0.0, 0.0},
                                         {0.0, 0.0, 1.0, 0.0},
                                         {0.0, 0.0, 0.0, 1.0}});
        if (left < 0x1p-46) {
            expect_end(r, KernelStatus::kInexact, KernelReason::kSecondOrderUnverified,
                       Report::kUnverified, {0.0, 0.0, 0.0, 1.0});
        } else {
            expect_end(r, KernelStatus::kOptimal, KernelReason::kNone, Report::kIndicated,
                       {0.0, 0.0, 0.0, 1.0});
        }
        EXPECT_EQ(r.reduced.start_taken, left < 0x1p-46 ? 2 : 3);
    }
}

// H is positive definite over x0, x1 and x2, with the pivots 1, 2^-38 and 2^-11, and x0 and x1 are
// in the factor. x2 >= 0 begins at its bound with the cost -2^-11. Its direction is (-2^19, 2^19,
// 1), of the curvature 2^-11, and the minimizer has x2 = 1. But the terms of that sum are of the
// size 2^38, and a curvature within the rounding of its own terms counts as zero. No side stops the
// direction, "unbounded" would be wrong and is not said, and x2 goes back without a question. x3,
// without curvature, goes to its other bound. The solve ends without an answer.
TEST_F(LabelTrial, ALabelWhoseCurvatureIsWithinItsRoundingGoesBack) {
    Phase::holds_back = nullptr;
    Qp q{{}, {}, {kFree, kFree, {0.0, kInf}, {0.0, 1.0}}};
    q.cost = {0.0, 0.0, -0x1p-11, -0x1p-12};
    options.price_rule = PriceRule::kLargestPrice;
    const KernelResult r = solve(q, {{1.0, 1.0, 0.0, 0.0},
                                     {1.0, 1.0 + 0x1p-38, -0x1p-19, 0.0},
                                     {0.0, -0x1p-19, 1.0 + 0x1p-11, 0.0},
                                     {0.0, 0.0, 0.0, 0.0}});
    expect_end(r, KernelStatus::kInexact, KernelReason::kStationarity, Report::kUnverified,
               {0.0, 0.0, 0.0, 1.0});
    EXPECT_EQ(r.reduced.start_taken, 2);
    EXPECT_TRUE(tried.empty());
    EXPECT_GE(r.optimality.unbounded_withheld, 1);
    EXPECT_EQ(r.reduced.joins_held, 0);
    EXPECT_EQ(r.reduced.joined, 0);
    EXPECT_EQ(r.labels.state[2], S::kNonbasic);
}

// min x0^2 / 2 + x0 x1 / 2 + x1^2 / 2 - 2 x0 - 3/2 x1 on [0, 10]^2, and x0 is refused each time.
// x0 goes to 2 and is held, x1 goes to 1/2 and joins. With it x0 goes to 5/3, which is the
// minimizer, and is held there as well: the factor has x1 alone, and its bound. The second time no
// trial is made. The third one is that before the end.
TEST_F(LabelTrial, ItIsHeldEachTime) {
    convex = true;
    Qp q{{}, {}, {{0.0, 10.0}, {0.0, 10.0}}};
    q.cost = {-2.0, -1.5};
    options.price_rule = PriceRule::kLargestPrice;
    answer = [](hc::Index l) { return l == 0; };
    for (const hc::DualRule rule : {hc::DualRule::kOneScale, hc::DualRule::kOwnGradient}) {
        tried.clear();
        options.dual_rule = rule;
        const KernelResult r = solve(q, {{1.0, 0.5}, {0.5, 1.0}});
        EXPECT_EQ(r.status, KernelStatus::kOptimal) << to_string(r.reason);
        EXPECT_NEAR(r.x[0], 5.0 / 3.0, 1e-14);
        EXPECT_NEAR(r.x[1], 2.0 / 3.0, 1e-14);
        EXPECT_EQ(tried, (Labels{0, 1, 0}));
        EXPECT_EQ(r.reduced.joins_held, 2);
        EXPECT_EQ(r.reduced.joined, 1);
        EXPECT_EQ(r.labels.state, (std::vector<S>{S::kTemporary, S::kSuperbasic}));
    }
}

// The same where no trial has a factor. The factor stays empty, and the two come nearer to the
// minimizer in turns: each time what is left falls to a quarter, until it is within the tolerance.
TEST_F(LabelTrial, TwoThatAreHeldComeNearerInTurns) {
    convex = true;
    Qp q{{}, {}, {{0.0, 10.0}, {0.0, 10.0}}};
    q.cost = {-2.0, -1.5};
    options.price_rule = PriceRule::kLargestPrice;
    answer = [](hc::Index) { return true; };
    const KernelResult r = solve(q, {{1.0, 0.5}, {0.5, 1.0}});
    EXPECT_EQ(r.status, KernelStatus::kOptimal) << to_string(r.reason);
    EXPECT_NEAR(r.x[0], 5.0 / 3.0, 1e-7);
    EXPECT_NEAR(r.x[1], 2.0 / 3.0, 1e-7);
    EXPECT_GT(r.reduced.joins_held, 10);
    EXPECT_LT(r.reduced.joins_held, 40);
    EXPECT_EQ(r.reduced.joined, 0);
    EXPECT_EQ(tried, (Labels{0, 1})); // each once: nothing has changed since
}

// The same two beside x2 with the minimizer 2^-6 and x3 in the row x3 + x4 = 0, which stops at
// 2^-12. They come nearer in turns until x2 has the largest multiplier. It joins, and each of the
// two is asked once more, and again when x3 has taken the place of x4 in the basis. The factor has
// followed that exchange, and the refusal of x0 stands only with one that is formed anew.
TEST_F(LabelTrial, ARefusalStandsUntilTheFactorOrTheBasisChanges) {
    convex = true;
    options.price_rule = PriceRule::kLargestPrice;
    answer = [](hc::Index l) { return l < 2; };
    Qp q{{{0.0, 0.0, 0.0, 1.0, 1.0}},
         {{0.0, 0.0}},
         {{0.0, 10.0}, {0.0, 10.0}, {0.0, 1.0}, {0.0, 1.0}, {-0x1p-12, 1.0}}};
    q.cost = {-2.0, -1.5, -0x1p-6, -0x1p-12, 0.0};
    start.kind = StartKind::kWarm;
    start.x.assign(5, 0.0);
    start.labels.state = {S::kNonbasic, S::kNonbasic, S::kNonbasic,
                          S::kNonbasic, S::kBasic,    S::kNonbasic};
    start.labels.side.assign(6, NonbasicSide::kLower);
    std::vector<Point> h(5, Point(5, 0.0));
    h[0] = {1.0, 0.5, 0.0, 0.0, 0.0};
    h[1] = {0.5, 1.0, 0.0, 0.0, 0.0};
    h[2][2] = 1.0;
    const KernelResult r = solve(q, h);
    EXPECT_EQ(r.status, KernelStatus::kOptimal) << to_string(r.reason);
    EXPECT_EQ(tried, (Labels{0, 1, 2, 0, 1, 0, 0, 1}));
    EXPECT_GT(r.reduced.joins_held, 10);
    EXPECT_EQ(r.reduced.joined, 1);
}

// Without room there is nothing to try.
TEST_F(LabelTrial, AFullFactorMakesNoTrial) {
    options.superbasic_limit = 1;
    Qp q{{}, {}, {{0.0, 10.0}, {0.0, 10.0}}};
    q.cost = {-2.0, -1.0};
    const KernelResult r = solve(q, {{1.0, 0.0}, {0.0, 1.0}});
    expect_end(r, KernelStatus::kOptimal, KernelReason::kNone, Report::kConvex, {2.0, 1.0});
    EXPECT_EQ(tried.size(), 1U);
    EXPECT_EQ(r.reduced.limit_held, 1);
    EXPECT_EQ(r.reduced.joins_held, 0);
}

// Only the hold at a minimizer is made once. x1 finds the factor full in the first choice, which is
// no hold. It is released, and x0 leaves the factor at its bound 0. At its minimizer 1/2 x1 brings
// no bound and is held. The factorization at the end has room for it.
TEST_F(LabelTrial, ALabelThatFoundNoRoomBeforeIsHeldToo) {
    Phase::holds_back = nullptr;
    options.superbasic_limit = 1;
    answer = [](hc::Index) { return true; };
    Qp q{{}, {}, {{0.0, 10.0}, {0.0, 10.0}}};
    q.cost = {-0.25, -1.0};
    start.kind = StartKind::kWarm;
    start.x = {0.125, 0.0};
    start.labels.state = {S::kSuperbasic, S::kSuperbasic};
    start.labels.side.assign(2, NonbasicSide::kLower);
    const KernelResult r = solve(q, {{2.0, 1.0}, {1.0, 2.0}});
    expect_end(r, KernelStatus::kOptimal, KernelReason::kNone, Report::kIndicated, {0.0, 0.5});
    EXPECT_EQ(r.finished->weakly_held, std::vector<hc::Index>{1}); // a held label is left
    EXPECT_EQ(r.reduced.start_no_room, 1);
    EXPECT_EQ(r.reduced.joins_held, 1);
    EXPECT_EQ(r.reduced.joined, 0);
}

// min u^2 / 2 - (1/2 + 18e-9) u - 9e-9 v with u + v >= 1/2, at (1/2, 0) with v basic. The
// multiplier of the row is -9e-9, that of u too. Each is within the limit, but the end would give
// the row the multiplier 0, and then u has 18e-9. So u is released, and it is no label for last:
// beyond the larger limit it has its turn as every other one.
class WithTheRowOfItsColumn : public LabelTrialByColumn {
  protected:
    WithTheRowOfItsColumn() {
        q.cost = {-0.5 - 18e-9, -9e-9};
        start.kind = StartKind::kWarm;
        start.x = {0.5, 0.0};
        start.labels.state = {S::kSuperbasic, S::kBasic, S::kNonbasic};
        start.labels.side.assign(3, NonbasicSide::kLower);
        answer = [](hc::Index) { return true; };
    }
    Qp q{{{1.0, 1.0}}, {{0.5, kInf}}, {{0.0, 1.0}, {-kInf, 1.0}}};
    const std::vector<Point> h{{1.0, 0.0}, {0.0, 0.0}};
};

// Its step cannot be made. It has not moved and goes back to where it was, a temporary: it is not
// at a minimizer, so it is not asked whether it joins. It counts against an end, so the second
// chance is taken, where the same happens again. The release of the row is refused, or v would go
// to its bound.
TEST_F(WithTheRowOfItsColumn, WithoutAStepItGoesBack) {
    Phase::refuses_step = [] { return true; };
    Phase::refuses = [](hc::Index l) { return l == 2; };
    const KernelResult r = solve(q, h);
    EXPECT_EQ(r.x, (Point{0.5, 0.0}));
    EXPECT_EQ(released(), (Labels{0, 0}));
    EXPECT_TRUE(tried.empty());
    EXPECT_EQ(r.optimality.releases_put_back, 2);
    EXPECT_EQ(r.optimality.second_ledgers, 1);
    EXPECT_EQ(r.status, KernelStatus::kInexact) << to_string(r.reason);
    EXPECT_EQ(r.labels.state[0], S::kTemporary);
}

// min u^2 / 2 - 5e-9 u from the bound 0. w is said to go along and to cost as much as u gains, so
// that u is at its minimizer without a move. It is refused and goes back to its bound: no label
// is left that is held.
TEST_F(LabelTrialByColumn, FromABoundItGoesBackToTheBound) {
    Phase::on_direction = [](std::span<double> d, bool) { d[1] = 5e-9 * d[0]; };
    answer = [](hc::Index) { return true; };
    Qp q{{}, {}, {{0.0, 1.0}, {0.0, 1.0}}};
    q.cost = {-5e-9, 1.0};
    const KernelResult r = solve(q, {{1.0, 0.0}, {0.0, 0.0}});
    expect_end(r, KernelStatus::kOptimal, KernelReason::kNone, Report::kConvex, {0.0, 0.0});
    EXPECT_EQ(tried, (Labels{0}));
    EXPECT_EQ(r.optimality.releases_put_back, 1);
    EXPECT_EQ(r.reduced.joins_held, 1);
    EXPECT_EQ(r.labels.state, (std::vector<S>{S::kNonbasic, S::kNonbasic}));
}

// The same without x2, and x1 ends at 0.55. x0 is held, x1 joins, and x0 is released again, as the
// last one before the second chance. It moves until x1 is at its side. If its next step cannot be
// made it is held there: a label that has moved does not go back to its side. After the second
// chance it is asked once more.
TEST_F(LabelTrialByColumn, HeldAndMovedItDoesNotGoBack) {
    convex = true;
    options.price_rule = PriceRule::kLargestPrice;
    answer = [](hc::Index l) { return l == 0; };
    Qp q{{}, {}, {{0.0, 10.0}, {0.0, 0.55}}};
    q.cost = {-2.0, -1.5};
    const auto late = [this] {
        return std::count_if(trace.begin(), trace.end(),
                             [](const TraceEvent &e) { return e.kind == TraceKind::kStep; }) >= 3;
    };
    for (const hc::DualRule rule : {hc::DualRule::kOneScale, hc::DualRule::kOwnGradient}) {
        options.dual_rule = rule;
        Phase::refuses_step = late;
        const KernelResult r = solve(q, {{1.0, 0.5}, {0.5, 1.0}});
        EXPECT_EQ(r.status, KernelStatus::kInexact) << to_string(r.reason);
        EXPECT_EQ(released(), (Labels{0, 1, 0, 0}));
        EXPECT_EQ(r.labels.state[0], S::kTemporary);
        EXPECT_NEAR(r.x[0], 1.9, 1e-14);
        EXPECT_EQ(r.x[1], 0.55);
        EXPECT_EQ(r.optimality.second_ledgers, 1);
    }
}

// The QP of ItIsHeldEachTime. The second release of x0 comes when no other label is left, and its
// step cannot be made once. It may not end the solve while the second chance is not taken: it goes
// back, counts against an end, and is released again after that.
TEST_F(LabelTrialByColumn, TheLastDoesNotEndBeforeTheSecondChance) {
    convex = true;
    options.price_rule = PriceRule::kLargestPrice;
    answer = [](hc::Index l) { return l == 0; };
    Qp q{{}, {}, {{0.0, 10.0}, {0.0, 10.0}}};
    q.cost = {-2.0, -1.5};
    bool refused = false;
    Phase::refuses_step = [&] { return released().size() == 3 && !std::exchange(refused, true); };
    const KernelResult r = solve(q, {{1.0, 0.5}, {0.5, 1.0}});
    EXPECT_TRUE(refused);
    EXPECT_EQ(r.status, KernelStatus::kOptimal) << to_string(r.reason);
    EXPECT_EQ(released(), (Labels{0, 1, 0, 0}));
    EXPECT_EQ(r.optimality.releases_put_back, 1);
    EXPECT_EQ(r.optimality.second_ledgers, 1);
}

// ---- back without a step -----------------------------------------------------------------------

// The multiplier of x0 is -9e-9, within the limit 1e-8, and x0 is in the factor. x1 is held at 0.
// Its multiplier -15e-9 is beyond the limit, but x0 goes back by as much as x1 goes on, so that the
// slope is -6e-9 only. Until x2 has moved no step of x1 can be made: then x1 stays where it is, set
// aside. After that, with x2 = 1, it goes to its side.
class HeldAgainWithoutAStep : public LabelTrialByColumn {
  protected:
    static constexpr double kSide = 0x1p-6;
    KernelResult solve() {
        Phase::free_releases = ReleaseLedger::kFreeReleases; // no line forbids x1
        Phase::holds_back = [](hc::Index l) { return l != 0; };
        const auto early = [this] {
            const Labels out = released();
            return std::find(out.begin(), out.end(), 2) == out.end();
        };
        Phase::refuses_step = [=] { return early(); };
        start.kind = StartKind::kWarm;
        start.x = {0.0, 0.0, 0.0};
        start.labels.state = {S::kSuperbasic, S::kTemporary, S::kNonbasic};
        start.labels.side.assign(3, NonbasicSide::kLower);
        Qp q{{}, {}, {kFree, {-1.0, kSide}, {0.0, 1.0}}};
        q.cost = {-9e-9, -15e-9, -1.0};
        return LabelTrial::solve(q, {{1.0, 1.0, 0.0}, {1.0, 10.0, -0.25}, {0.0, -0.25, 0.5}});
    }
    // x1 is passed over, x2 goes to its side, and then x1 to its own.
    void expect_the_others_first(const KernelResult &r) {
        EXPECT_EQ(r.status, KernelStatus::kOptimal) << to_string(r.reason);
        EXPECT_EQ(r.x[1], kSide);
        EXPECT_EQ(r.x[2], 1.0);
        EXPECT_EQ(released(), (Labels{1, 2, 1}));
        EXPECT_EQ(r.optimality.releases_again, 0);
        EXPECT_EQ(r.optimality.releases_refused, 0);
        EXPECT_EQ(r.optimality.second_ledgers, 0);
    }
};

// Without x2 there is no other label. x1 is passed over, whether or not its release was read, and
// is asked once more after the second chance.
TEST_F(HeldAgainWithoutAStep, AloneItIsPassedOver) {
    options.dual_rule = hc::DualRule::kOneScale;
    answer = [](hc::Index) { return true; };
    Phase::holds_back = [](hc::Index l) { return l != 0; };
    Phase::refuses_step = [] { return true; };
    start.kind = StartKind::kWarm;
    start.x = {0.0, 0.0};
    start.labels.state = {S::kSuperbasic, S::kTemporary};
    start.labels.side.assign(2, NonbasicSide::kLower);
    Qp q{{}, {}, {kFree, {-1.0, kSide}}};
    q.cost = {-9e-9, -15e-9};
    for (const std::int64_t free : {std::int64_t{0}, ReleaseLedger::kFreeReleases}) {
        SCOPED_TRACE(free);
        Phase::free_releases = free;
        const KernelResult r = LabelTrial::solve(q, {{1.0, 1.0}, {1.0, 10.0}});
        EXPECT_EQ(r.status, KernelStatus::kInexact);
        EXPECT_EQ(r.reason, KernelReason::kMultiplierSign) << to_string(r.reason);
        EXPECT_EQ(r.x, (Point{0.0, 0.0}));
        EXPECT_EQ(released(), (Labels{1, 1}));
        EXPECT_EQ(r.optimality.releases_again, 1);
        EXPECT_EQ(r.optimality.second_ledgers, 1);
        EXPECT_EQ(r.reduced.stops_set_aside, 1);
    }
}

// Released there a second time x1 would end the solve for want of room.
TEST_F(HeldAgainWithoutAStep, WithoutRoomTheOthersHaveTheirTurn) {
    options.superbasic_limit = 1;
    for (const hc::DualRule rule : {hc::DualRule::kOneScale, hc::DualRule::kOwnGradient}) {
        options.dual_rule = rule;
        expect_the_others_first(solve());
    }
}

// ---- a question that has no answer -------------------------------------------------------------

// min x0^2 + x1^2 - 4 x0 with x0 + x1 = 0, x1 basic: x0 goes from 0 to 1. The first solution for
// its column is wrong there, also after its refinement, and the layer makes the factors of the same
// basis anew. That says nothing of x0: the answer with the new ones counts, and it joins.
TEST_F(LabelTrial, FreshFactorsAreNoRefusal) {
    Qp q{{{1.0, 1.0}}, {{0.0, 0.0}}, {{0.0, 10.0}, kFree}};
    q.cost = {-4.0, 0.0};
    start.kind = StartKind::kWarm;
    start.x = {0.0, 0.0};
    start.labels.state = {S::kNonbasic, S::kBasic, S::kNonbasic};
    start.labels.side.assign(3, NonbasicSide::kLower);
    int wrong = 0;
    Lu::on_solve = [&](Lu::Solve kind, std::span<double> out) {
        if (kind == Lu::Solve::kForward && !events(trace, TraceKind::kStep).empty() && wrong < 2) {
            ++wrong;
            out[0] += 1e-3;
        }
    };
    const KernelResult r = solve(q, {{2.0, 0.0}, {0.0, 2.0}});
    EXPECT_EQ(r.status, KernelStatus::kOptimal) << to_string(r.reason);
    EXPECT_EQ(r.x, (Point{1.0, -1.0}));
    EXPECT_EQ(wrong, 2);
    EXPECT_GE(r.factor.working_factorizations, 2);
    EXPECT_EQ(r.reduced.trials, 1);
    EXPECT_EQ(r.reduced.joined, 1);
    EXPECT_EQ(r.reduced.joins_held, 0);
}

// The same where no solution is finite with any factorization: that ends the question and not the
// solve. x0 is held, as if it had been refused.
TEST_F(LabelTrial, ASolveThatFailsAtAMinimizer) {
    Qp q{{{1.0, 1.0}}, {{0.0, 0.0}}, {{0.0, 10.0}, kFree}};
    q.cost = {-4.0, 0.0};
    start.kind = StartKind::kWarm;
    start.x = {0.0, 0.0};
    start.labels.state = {S::kNonbasic, S::kBasic, S::kNonbasic};
    start.labels.side.assign(3, NonbasicSide::kLower);
    Lu::on_solve = [&](Lu::Solve, std::span<double> out) {
        if (!events(trace, TraceKind::kStep).empty() && tried.empty()) {
            out[0] = std::numeric_limits<double>::quiet_NaN();
        }
    };
    const KernelResult r = solve(q, {{2.0, 0.0}, {0.0, 2.0}});
    EXPECT_EQ(r.status, KernelStatus::kOptimal) << to_string(r.reason);
    EXPECT_EQ(r.x, (Point{1.0, -1.0}));
    EXPECT_EQ(r.reduced.trials_failed, 1);
    EXPECT_EQ(r.reduced.trials, 1);
    EXPECT_EQ(r.reduced.joins_held, 1);
    EXPECT_EQ(r.reduced.joined, 0);
}

// And where the basis cannot be factorized: the solve ends, whatever later factorizations would do.
TEST_F(LabelTrial, AnEndIsTheEnd) {
    Qp q{{{1.0, 1.0}}, {{0.0, 0.0}}, {{0.0, 10.0}, kFree}};
    q.cost = {-4.0, 0.0};
    start.kind = StartKind::kWarm;
    start.x = {0.0, 0.0};
    start.labels.state = {S::kNonbasic, S::kBasic, S::kNonbasic};
    start.labels.side.assign(3, NonbasicSide::kLower);
    int spoiled = 0;
    Lu::on_solve = [&](Lu::Solve, std::span<double> out) {
        if (events(trace, TraceKind::kStep).empty() || ++spoiled > 1) {
            return;
        }
        out[0] = std::numeric_limits<double>::quiet_NaN();
        Lu::on_factorize =
            [done = false](const Lu::Request &) mutable -> std::optional<Lu::FactorAnswer> {
            if (std::exchange(done, true)) {
                return std::nullopt;
            }
            return Lu::FactorAnswer{Lu::Status::kOutOfStorage, {}};
        };
    };
    const KernelResult r = solve(q, {{2.0, 0.0}, {0.0, 2.0}});
    EXPECT_GE(spoiled, 1);
    EXPECT_EQ(r.status, KernelStatus::kNumericalError);
    EXPECT_EQ(r.reason, KernelReason::kBasis) << to_string(r.reason);
    EXPECT_EQ(r.basis_reason, hven::detail::basis::BasisReason::kLuOutOfStorage);
    EXPECT_FALSE(r.finished.has_value());
    EXPECT_EQ(r.reduced.joined, 0);
}

} // namespace

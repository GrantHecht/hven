// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// The trial before a superbasic label joins the reduced factor without a move: the reduced Hessian
// with it must have a bound and a factor. The numbers are worked out by hand. OptimalityPhaseSeam
// leaves the first choice of labels out, so that each has to join by itself, and gives the trials
// the answers that no small problem leads to.

#include <cstddef>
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
#include <hven/detail/qp/kernel/reduced_reuse_seam.h>

#include "qp/support/kernel_test_support.h"

namespace {

using namespace hven::detail::kernel;
using hven::kernel_test::events;
using hven::kernel_test::kInf;
using hven::kernel_test::Qp;
using Phase = hven::detail::testing::OptimalityPhaseSeam;
using Lu = hven::detail::testing::BasisFactorSeam;
using Report = hven::detail::cert::SecondOrder;
using Reuse = hven::detail::testing::ReducedReuseSeam;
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
        Phase::on_trial = [this](ReducedRun &run, hc::Index l) {
            tried.push_back(l);
            columns.push_back(run.columns);
            if (answer) {
                answer(run, l);
            }
        };
    }
    void TearDown() override { reset(); }
    static void reset() {
        Phase::reset();
        Lu::reset();
        Reuse::reset();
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
        columns.clear();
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
    // No refused trial may take the bound or the factor of the labels that have joined: then a run
    // over these, or a stop, would follow.
    static void expect_nothing_lost(const KernelResult &r) {
        EXPECT_EQ(r.reduced.runs, 0);
        EXPECT_EQ(r.reduced.stops_no_bound, 0);
        EXPECT_EQ(r.reduced.stops_no_factor, 0);
    }
    // In the row of a label that leaves the basis: too small to enter there, and not 0.
    static void small_entry_of(hc::Index label) {
        Phase::on_entering = [label](EnteringColumn &c) {
            c.entry = c.label == label ? 0x1p-40 : c.entry;
        };
    }
    static void no_bound(ReducedRun &run) { run.in_units.lambda = {}; }
    static void no_factor(ReducedRun &run) { run.in_units.matrix.clear(); }

    std::function<void(ReducedRun &, hc::Index)> answer;
    Labels tried;   // the label of each trial
    Labels columns; // and what it formed
    KernelStart start;
    KernelOptions options;
    bool convex = false; // the caller says so
    std::vector<TraceEvent> trace;
};

// H is positive definite over x0, x1 and x2, and each pivot is far above what the test of a pivot
// asks for: 1, 2^-38 and 2^-11. The smallest eigenvalue over x0 and x1 is about 2^-39, over all
// three it is below 2^-50, which is less than the shift that a bound needs. If x2 joined, x3 in [0,
// 1] with the cost -1 could not be released.
class NoBoundWithTheThird : public LabelTrial {
  protected:
    NoBoundWithTheThird() { q.cost = {0.0, 0.0, 0.0, -1.0}; }
    Qp q{{}, {}, {kFree, kFree, kFree, {0.0, 1.0}}};
    const std::vector<Point> h{{1.0, 1.0, 0.0, 0.0},
                               {1.0, 1.0 + 0x1p-38, -0x1p-19, 0.0},
                               {0.0, -0x1p-19, 1.0 + 0x1p-11, 0.0},
                               {0.0, 0.0, 0.0, 1.0}};
};

TEST_F(NoBoundWithTheThird, TheOthersKeepTheirs) {
    const KernelResult r = solve(q, h);
    expect_end(r, KernelStatus::kInexact, KernelReason::kSecondOrderUnverified, Report::kUnverified,
               {0.0, 0.0, 0.0, 1.0});
    EXPECT_TRUE(r.finished->caps.passed());
    EXPECT_EQ(tried, (Labels{0, 1, 2}));
    EXPECT_EQ(columns, (Labels{1, 2, 3}));
    EXPECT_EQ(r.reduced.trials, 3);
    EXPECT_EQ(r.reduced.trial_columns, 6);
    // One in phase 1, one for each label that joins, the step of x3 in that of the refusal, the
    // end.
    EXPECT_EQ(r.iterations, 5);
    EXPECT_EQ(r.reduced.thawed, 2);
    EXPECT_EQ(r.reduced.thaw_refused_pivot, 0);
    EXPECT_EQ(r.reduced.thaw_refused_bound, 1);
    EXPECT_EQ(r.optimality.released, 1);
    expect_nothing_lost(r);
    EXPECT_EQ(r.labels.state,
              (std::vector<S>{S::kSuperbasic, S::kSuperbasic, S::kTemporary, S::kNonbasic}));
}

// H = (1, 2^-40, 1) on the diagonal: x1 joins x0, and the run of its trial is the only one that is
// made for the two. x2 needs their bound, and no other run follows.
TEST_F(LabelTrial, ATrialThatPassesIsTheRunOfTheEnlargedFactor) {
    Qp q{{}, {}, {kFree, kFree, {0.0, 1.0}}};
    q.cost = {0.0, 0.0, -1.0};
    const KernelResult r = solve(q, {{1.0, 0.0, 0.0}, {0.0, 0x1p-40, 0.0}, {0.0, 0.0, 1.0}});
    expect_end(r, KernelStatus::kOptimal, KernelReason::kNone, Report::kConvex, {0.0, 0.0, 1.0});
    EXPECT_EQ(tried, (Labels{0, 1}));
    EXPECT_EQ(r.reduced.thawed, 2);
    EXPECT_EQ(r.reduced.thaw_refused_bound, 0);
    expect_nothing_lost(r);
}

// x0 + 2 x1 + 3 x2 = 0 with x0 basic: the columns of x1 and x2 are -2 and -3 there. Beside x1 that
// of x2 is formed first, because its error alone can be the answer.
TEST_F(LabelTrial, TheColumnInQuestionIsFormedFirst) {
    Reuse::off = true; // the solves show the order
    const Qp q{{{1.0, 2.0, 3.0}}, {{0.0, 0.0}}, {kFree, kFree, kFree}};
    start.kind = StartKind::kWarm;
    start.x = {0.0, 0.0, 0.0};
    start.labels.state = {S::kBasic, S::kSuperbasic, S::kSuperbasic, S::kNonbasic};
    start.labels.side.assign(4, NonbasicSide::kLower);
    Point found;
    Lu::on_solve = [&](Lu::Solve kind, std::span<double> out) {
        if (kind == Lu::Solve::kForward) {
            found.push_back(out[0]);
        }
    };
    Point in_the_trial;
    answer = [&](ReducedRun &, hc::Index l) {
        if (l == 2) {
            in_the_trial.assign(found.end() - 2, found.end());
        }
    };
    const KernelResult r = solve(q, {{1.0, 0.0, 0.0}, {0.0, 1.0, 0.0}, {0.0, 0.0, 1.0}});
    EXPECT_EQ(r.status, KernelStatus::kOptimal) << to_string(r.reason);
    EXPECT_EQ(tried, (Labels{1, 2}));
    EXPECT_EQ(in_the_trial, (Point{-3.0, -2.0}));
}

// Of the units of each run the counts are added up, and of the exponents the largest is kept.
TEST_F(LabelTrial, TheUnitsAreCountedOverAllRuns) {
    const Qp q{{}, {}, {kFree, kFree}};
    answer = [](ReducedRun &run, hc::Index l) {
        run.units = l == 0 ? UnitCounters{3, 2, 1, 7} : UnitCounters{2, 1, 1, 3};
    };
    const KernelResult r = solve(q, {{1.0, 0.0}, {0.0, 1.0}});
    EXPECT_EQ(r.status, KernelStatus::kOptimal) << to_string(r.reason);
    EXPECT_EQ(tried, (Labels{0, 1}));
    EXPECT_EQ(r.reduced.runs, 0);
    EXPECT_EQ(r.reduced.unit_columns, 5);
    EXPECT_EQ(r.reduced.unit_slacks, 3);
    EXPECT_EQ(r.reduced.unit_refused, 2);
    EXPECT_EQ(r.reduced.unit_exponent_max, 7);
}

// The labels join one by one, in their order. Their sizes are no reason to refuse one: 2^-60 before
// 1, or 2^60 beside 1 in either order.
TEST_F(LabelTrial, NoSizeIsRefused) {
    for (const auto &[first, second] :
         {std::pair{0x1p-60, 1.0}, std::pair{0x1p60, 1.0}, std::pair{1.0, 0x1p60}}) {
        SCOPED_TRACE(first);
        Qp q{{}, {}, {kFree, kFree, {0.0, 1.0}}};
        q.cost = {0.0, 0.0, -1.0};
        const KernelResult r = solve(q, {{first, 0.0, 0.0}, {0.0, second, 0.0}, {0.0, 0.0, 1.0}});
        expect_end(r, KernelStatus::kOptimal, KernelReason::kNone, Report::kConvex,
                   {0.0, 0.0, 1.0});
        EXPECT_EQ(tried, (Labels{0, 1}));
        EXPECT_EQ(r.reduced.thawed, 2);
        EXPECT_EQ(r.reduced.thaw_refused_pivot, 0);
    }
}

// What is left of a column beside the others is one. Of x1 only 2^-47 is left beside x0, where 200
// u is asked for: no trial is made. With 2^-45 x1 joins, and the smallest eigenvalue is about
// 2^-46. That is below 300 u, and x2 is refused although nothing couples it: a third column would
// leave no bound. x3 can be released both times. When x2 has joined, x1 is asked once more before
// the end. The factorization at the end asks for 100 u: with 2^-45 it passes, and that is right.
TEST_F(LabelTrial, NearlyEqualColumnsAreRefused) {
    for (const auto &[left, expected] :
         {std::pair{0x1p-47, Labels{0, 2}}, std::pair{0x1p-45, Labels{0, 1}}}) {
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
        EXPECT_EQ(tried, expected);
        EXPECT_EQ(r.reduced.thaw_refused_pivot, left < 0x1p-46 ? 2 : 1);
        EXPECT_EQ(r.reduced.stops_no_bound, 0);
    }
}

// ---- a refused label ---------------------------------------------------------------------------

// H = 1 for each variable; x3 as before.
class RefusedByTheTrial : public LabelTrial {
  protected:
    RefusedByTheTrial() { q.cost = {0.0, 0.0, 0.0, -1.0}; }
    Qp q{{}, {}, {kFree, kFree, kFree, {0.0, 1.0}}};
    const std::vector<Point> one{
        {1.0, 0.0, 0.0, 0.0}, {0.0, 1.0, 0.0, 0.0}, {0.0, 0.0, 1.0, 0.0}, {0.0, 0.0, 0.0, 1.0}};
};

// The next one joins with the bound of its own trial. It is so with the first label, beside which
// the factor is empty, and with a later one; without a bound and without a factor.
TEST_F(RefusedByTheTrial, TheNextOneJoins) {
    for (const hc::Index refused : {0, 1}) {
        for (const bool bound : {false, true}) {
            SCOPED_TRACE(refused);
            SCOPED_TRACE(bound);
            answer = [&](ReducedRun &run, hc::Index l) {
                if (l == refused) {
                    bound ? no_factor(run) : no_bound(run);
                }
            };
            const KernelResult r = solve(q, one);
            // H is convex by its entries, so a temporary that is left costs nothing.
            expect_end(r, KernelStatus::kOptimal, KernelReason::kNone, Report::kConvex,
                       {0.0, 0.0, 0.0, 1.0});
            EXPECT_EQ(r.reduced.thawed, 2);
            // Once, and before the end once more, because others have joined since.
            EXPECT_EQ(tried, refused == 0 ? (Labels{0, 1, 2, 0}) : (Labels{0, 1, 2, 1}));
            EXPECT_EQ(r.reduced.thaw_refused_bound, 2);
            expect_nothing_lost(r);
            for (hc::Index l = 0; l < 3; ++l) {
                EXPECT_EQ(r.labels.state[static_cast<std::size_t>(l)],
                          l == refused ? S::kTemporary : S::kSuperbasic);
            }
        }
    }
}

// With no other label the factor stays empty, and nothing stops the solve.
TEST_F(RefusedByTheTrial, AloneItLeavesTheFactorEmpty) {
    answer = [](ReducedRun &run, hc::Index) { no_bound(run); };
    const KernelResult r = solve(q, one);
    expect_end(r, KernelStatus::kOptimal, KernelReason::kNone, Report::kConvex,
               {0.0, 0.0, 0.0, 1.0});
    EXPECT_EQ(tried, (Labels{0, 1, 2}));
    EXPECT_EQ(columns, (Labels{1, 1, 1}));
    EXPECT_EQ(r.reduced.thawed, 0);
    EXPECT_EQ(r.reduced.thaw_refused_bound, 3);
    expect_nothing_lost(r);
}

// min 2 x0^2 - x1^2 + 2 x2^2 - 4 x0 with x1 = x0 + x2 <= 1 and x0 >= 0. With x1 basic the curvature
// along x2 is 4 - 2, and its trial is refused. x0 moves until x1 is at 1 after 1 and takes its
// place in the basis. With x0 basic the matrix is another one: x2 is tried again and joins.
TEST_F(LabelTrial, AnExchangeEndsTheRefusal) {
    Qp q{{{1.0, -1.0, 1.0}}, {{0.0, 0.0}}, {{0.0, 10.0}, {-10.0, 1.0}, kFree}};
    q.cost = {-4.0, 0.0, 0.0};
    start.kind = StartKind::kWarm;
    start.x = {0.0, 0.0, 0.0};
    start.labels.state = {S::kNonbasic, S::kBasic, S::kSuperbasic, S::kNonbasic};
    start.labels.side.assign(4, NonbasicSide::kLower);
    answer = [this](ReducedRun &run, hc::Index) {
        if (tried.size() == 1) {
            no_bound(run);
        }
    };
    const KernelResult r = solve(q, {{4.0, 0.0, 0.0}, {0.0, -2.0, 0.0}, {0.0, 0.0, 4.0}});
    expect_end(r, KernelStatus::kOptimal, KernelReason::kNone, Report::kIndicated, {1.0, 1.0, 0.0});
    EXPECT_EQ(tried, (Labels{2, 2}));
    EXPECT_EQ(r.reduced.thaw_refused_bound, 1);
    EXPECT_EQ(r.reduced.thawed, 1);
    EXPECT_EQ(r.labels.state,
              (std::vector<S>{S::kBasic, S::kNonbasic, S::kSuperbasic, S::kNonbasic}));
}

// ---- how long a refusal holds ------------------------------------------------------------------

class Remembered : public LabelTrial {
  protected:
    static void refuse(ReducedRun &run, bool own) {
        no_bound(run);
        run.own_column = own;
    }
    // Refuses the first `times` trials of l.
    void refuse_first(hc::Index l, int times, bool own) {
        answer = [=, asked = 0](ReducedRun &run, hc::Index k) mutable {
            if (k == l && ++asked <= times) {
                refuse(run, own);
            }
        };
    }
};

// x0 joins and x1 is refused. x2 and x3 go from one bound to the other, and x1 is not asked again:
// neither the factor nor the basis is another one, so also not before the end.
TEST_F(Remembered, WhileOnlyXMoves) {
    Qp q{{}, {}, {kFree, kFree, {0.0, 1.0}, {0.0, 1.0}}};
    q.cost = {0.0, 0.0, -2.0, -2.0};
    refuse_first(1, 9, false);
    const KernelResult r = solve(
        q,
        {{1.0, 0.0, 0.0, 0.0}, {0.0, 1.0, 0.0, 0.0}, {0.0, 0.0, 1.0, 0.0}, {0.0, 0.0, 0.0, 1.0}});
    expect_end(r, KernelStatus::kOptimal, KernelReason::kNone, Report::kConvex,
               {0.0, 0.0, 1.0, 1.0});
    EXPECT_EQ(tried, (Labels{0, 1}));
    EXPECT_EQ(r.optimality.steps, 2);
    EXPECT_EQ(r.reduced.thaw_from_memory, 0);
    EXPECT_EQ(r.reduced.thaw_last_asked, 0);
    expect_nothing_lost(r);
}

// H = (1, 2; 2, 5) over x0 and x1, and 1 for x2. x1 is refused beside x0, and x2 joins. That is no
// reason to ask x1 again, but before the end it is asked once more. If it does not join, it stays
// held, and the last factorization, which asks no trial, has it beside the others.
TEST_F(Remembered, WhileOthersJoinAndNotAtTheEnd) {
    const Qp q{{}, {}, {kFree, kFree, kFree}};
    const std::vector<Point> h{{1.0, 2.0, 0.0}, {2.0, 5.0, 0.0}, {0.0, 0.0, 1.0}};
    for (const bool own : {false, true}) {
        for (const bool joins : {true, false}) {
            SCOPED_TRACE(own);
            SCOPED_TRACE(joins);
            refuse_first(1, joins ? 1 : 9, own);
            const KernelResult r = solve(q, h);
            EXPECT_EQ(tried, (Labels{0, 1, 2, 1}));
            EXPECT_EQ(columns, (Labels{1, 2, 2, 3}));
            EXPECT_EQ(r.reduced.thaw_from_memory, 1);
            EXPECT_EQ(r.reduced.thaw_last_asked, 1);
            EXPECT_EQ(r.reduced.thaw_last_joined, joins ? 1 : 0);
            EXPECT_EQ(r.reduced.thaw_refused_bound, joins ? 1 : 2);
            EXPECT_EQ(r.reduced.thaw_refused_own, own ? (joins ? 1 : 2) : 0);
            expect_end(r, KernelStatus::kOptimal, KernelReason::kNone, Report::kIndicated,
                       {0.0, 0.0, 0.0});
            EXPECT_EQ(r.finished->weakly_held, joins ? Labels{} : Labels{1});
            // Phase 1, one for x0, for x2 and for x1 if it joins, the end.
            EXPECT_EQ(r.iterations, joins ? 5 : 4);
            expect_nothing_lost(r);
        }
    }
}

// Each iteration has its question. x1 is refused twice, x2 once, and x3 joins. x4 goes to its
// bound. Asked before the end x1 is refused again, and x2 joins. That makes the refusal of x1 an
// old one: in the next iteration it is asked once more, and joins.
TEST_F(Remembered, InEachIterationAnew) {
    Qp q{{}, {}, {kFree, kFree, kFree, kFree, {0.0, 1.0}}};
    q.cost = {0.0, 0.0, 0.0, 0.0, -2.0};
    std::vector<Point> h(5, Point(5, 0.0));
    for (std::size_t k = 0; k < 5; ++k) {
        h[k][k] = 1.0;
    }
    answer = [one = 0, two = 0](ReducedRun &run, hc::Index l) mutable {
        if ((l == 1 && ++one <= 2) || (l == 2 && ++two <= 1)) {
            refuse(run, false);
        }
    };
    const KernelResult r = solve(q, h);
    expect_end(r, KernelStatus::kOptimal, KernelReason::kNone, Report::kConvex,
               {0.0, 0.0, 0.0, 0.0, 1.0});
    EXPECT_EQ(tried, (Labels{0, 1, 2, 3, 1, 2, 1}));
    // x1 and x2 when x3 has joined, also if they are passed over twice then, and x1 beside x2.
    EXPECT_EQ(r.reduced.thaw_from_memory, 3);
    EXPECT_EQ(r.reduced.thaw_last_asked, 3);
    EXPECT_EQ(r.reduced.thaw_last_joined, 2);
    EXPECT_EQ(r.reduced.thawed, 4);
}

// A label that joins at the minimizer along its line is another one too. x2 goes to 1 and is tried
// there.
TEST_F(Remembered, WhileOneJoinsAtItsMinimizer) {
    Qp q{{}, {}, {kFree, kFree, {0.0, 4.0}}};
    q.cost = {0.0, 0.0, -1.0};
    refuse_first(1, 1, false);
    const KernelResult r = solve(q, {{1.0, 0.0, 0.0}, {0.0, 1.0, 0.0}, {0.0, 0.0, 1.0}});
    expect_end(r, KernelStatus::kOptimal, KernelReason::kNone, Report::kConvex, {0.0, 0.0, 1.0});
    EXPECT_EQ(tried, (Labels{0, 1, 2, 1}));
    EXPECT_EQ(r.reduced.joined, 1);
    EXPECT_EQ(r.reduced.thaw_from_memory, 1);
    EXPECT_EQ(r.reduced.thaw_last_asked, 1);
    EXPECT_EQ(r.reduced.thaw_last_joined, 1);
}

// x1 is refused, and x2 goes to the side 1 of its row and enters the basis. With the term x1 x2 / 2
// the multiplier of x1 is 1/2 there: x1 moves to -1/2, is tried in this basis and joins. It has its
// place then, and is not asked again.
TEST_F(Remembered, NotOfALabelThatHasJoinedByItself) {
    Qp q{{{0.0, 0.0, 1.0}}, {{-kInf, 1.0}}, {kFree, kFree, {0.0, kInf}}};
    q.cost = {0.0, 0.0, -2.0};
    refuse_first(1, 1, false);
    const KernelResult r = solve(q, {{1.0, 0.0, 0.0}, {0.0, 1.0, 0.5}, {0.0, 0.5, 1.0}});
    expect_end(r, KernelStatus::kOptimal, KernelReason::kNone, Report::kIndicated,
               {0.0, -0.5, 1.0});
    EXPECT_EQ(tried, (Labels{0, 1, 1}));
    EXPECT_EQ(r.reduced.joined, 1);
    EXPECT_EQ(r.reduced.thaw_last_asked, 0);
}

// Nor of one that there was no room for: no trial has refused it.
TEST_F(Remembered, NotOfALabelWithoutAPlace) {
    options.superbasic_limit = 1;
    const Qp q{{}, {}, {kFree, kFree, kFree}};
    const KernelResult r = solve(q, {{1.0, 0.0, 0.0}, {0.0, 1.0, 0.0}, {0.0, 0.0, 1.0}});
    expect_end(r, KernelStatus::kOptimal, KernelReason::kNone, Report::kConvex, {0.0, 0.0, 0.0});
    EXPECT_EQ(tried, (Labels{0}));
    EXPECT_EQ(r.reduced.thaw_last_asked, 0);
}

// Of a ray there is no end that a label could change.
TEST_F(Remembered, NotWhereTheObjectiveHasNoLimit) {
    Qp q{{}, {}, {kFree, kFree, kFree, {0.0, kInf}}};
    q.cost = {0.0, 0.0, 0.0, -1.0};
    refuse_first(1, 9, false);
    const KernelResult r = solve(
        q,
        {{1.0, 0.0, 0.0, 0.0}, {0.0, 1.0, 0.0, 0.0}, {0.0, 0.0, 1.0, 0.0}, {0.0, 0.0, 0.0, 0.0}});
    EXPECT_EQ(r.reason, KernelReason::kUnbounded) << to_string(r.reason);
    EXPECT_EQ(tried, (Labels{0, 1, 2}));
    EXPECT_EQ(r.reduced.thaw_from_memory, 1);
    EXPECT_EQ(r.reduced.thaw_last_asked, 0);
}

// The same for a label that no trial is made for: beside x0 its curvature is 1 - 1.
TEST_F(Remembered, WithoutATrial) {
    const Qp q{{}, {}, {kFree, kFree, kFree}};
    const KernelResult r = solve(q, {{1.0, 1.0, 0.0}, {1.0, 1.0, 0.0}, {0.0, 0.0, 1.0}});
    expect_end(r, KernelStatus::kInexact, KernelReason::kSecondOrderUnverified, Report::kUnverified,
               {0.0, 0.0, 0.0});
    EXPECT_EQ(tried, (Labels{0, 2}));
    EXPECT_EQ(r.reduced.thaw_from_memory, 1);
    EXPECT_EQ(r.reduced.thaw_last_asked, 1);
    EXPECT_EQ(r.reduced.thaw_last_joined, 0);
}

// The end can also be that the ledger refuses every label with a price. x3 is such a one.
TEST_F(Remembered, NotWhereAllAreRefused) {
    Qp q{{}, {}, {kFree, kFree, kFree, {0.0, 1.0}}};
    q.cost = {0.0, 0.0, 0.0, -1.0};
    Phase::refuses = [](hc::Index l) { return l == 3; };
    refuse_first(1, 1, false);
    const KernelResult r = solve(
        q,
        {{1.0, 0.0, 0.0, 0.0}, {0.0, 1.0, 0.0, 0.0}, {0.0, 0.0, 1.0, 0.0}, {0.0, 0.0, 0.0, 1.0}});
    EXPECT_EQ(r.reason, KernelReason::kStationarity) << to_string(r.reason);
    EXPECT_EQ(r.reduced.stops_passed_over, 1);
    EXPECT_EQ(tried, (Labels{0, 1, 2, 1}));
    EXPECT_EQ(r.reduced.thaw_last_joined, 1);
}

// x1 is asked again first, and joins. With it x3 has a price that the ledger lets pass, and the
// second chance is not taken.
TEST_F(Remembered, BeforeTheSecondChance) {
    Qp q{{}, {}, {kFree, kFree, kFree, {0.0, 1.0}}};
    q.cost = {0.0, 0.0, 0.0, -1.0};
    Phase::refuses = [this](hc::Index l) { return l == 3 && tried.size() < 4; };
    refuse_first(1, 1, false);
    const KernelResult r = solve(
        q,
        {{1.0, 0.0, 0.0, 0.0}, {0.0, 1.0, 0.0, 0.0}, {0.0, 0.0, 1.0, 0.0}, {0.0, 0.0, 0.0, 1.0}});
    EXPECT_EQ(r.status, KernelStatus::kOptimal) << to_string(r.reason);
    EXPECT_EQ(r.x, (Point{0.0, 0.0, 0.0, 1.0}));
    EXPECT_EQ(r.reduced.thaw_last_joined, 1);
    EXPECT_EQ(r.optimality.second_ledgers, 0);
}

// x0 in [-1/4, 10] and x1 join, x2 is refused. x3 >= 0 with the cost -7/8 and the term x0 x3 / 2
// moves along (-1/2, 0, 0, 1), with the curvature 3/4, until x0 is at -1/4 after 1/2, and goes on
// alone for 1/2, where it is tried. The factor has x1 and x3 now. That can be reason enough for x2:
// it is asked again, and joins. An error of its own column has nothing to do with x0: it is asked
// before the end.
TEST_F(Remembered, UntilALabelLeavesUnlessItsOwnColumnIsTheCause) {
    Qp q{{}, {}, {{-0.25, 10.0}, kFree, kFree, {0.0, 10.0}}};
    q.cost = {0.0, 0.0, 0.0, -0.875};
    const std::vector<Point> h{
        {1.0, 0.0, 0.0, 0.5}, {0.0, 1.0, 0.0, 0.0}, {0.0, 0.0, 1.0, 0.0}, {0.5, 0.0, 0.0, 1.0}};
    for (const bool own : {false, true}) {
        SCOPED_TRACE(own);
        refuse_first(2, 1, own);
        const KernelResult r = solve(q, h);
        expect_end(r, KernelStatus::kOptimal, KernelReason::kNone, Report::kIndicated,
                   {-0.25, 0.0, 0.0, 1.0});
        EXPECT_EQ(tried, (Labels{0, 1, 2, 3, 2}));
        EXPECT_EQ(r.reduced.thawed, 3);
        EXPECT_EQ(r.reduced.thaw_from_memory, own ? 1 : 0);
        EXPECT_EQ(r.reduced.thaw_last_asked, own ? 1 : 0);
        EXPECT_EQ(r.reduced.thaw_last_joined, own ? 1 : 0);
    }
}

// As AnExchangeEndsTheRefusal, but for the error of the own column: that refusal stays. x2 is asked
// again because the factors are made anew before the end; without these it is asked before the end
// as every label is. With a seam this refusal ends with the basis too. Without fresh factors there
// is no word on the second order.
TEST_F(Remembered, UntilTheBasisChanges) {
    Qp q{{{1.0, -1.0, 1.0}}, {{0.0, 0.0}}, {{0.0, 10.0}, {-10.0, 1.0}, kFree}};
    q.cost = {-4.0, 0.0, 0.0};
    start.kind = StartKind::kWarm;
    start.x = {0.0, 0.0, 0.0};
    start.labels.state = {S::kNonbasic, S::kBasic, S::kSuperbasic, S::kNonbasic};
    start.labels.side.assign(4, NonbasicSide::kLower);
    struct Case {
        bool own;
        bool ends;
        bool refactor;
        int from_memory;
        int last_asked;
    };
    for (const Case &c : {Case{false, false, true, 0, 0}, Case{true, true, true, 0, 0},
                          Case{false, true, true, 0, 0}, Case{true, false, true, 1, 0},
                          Case{true, false, false, 1, 1}}) {
        SCOPED_TRACE(testing::Message() << c.own << c.ends << c.refactor);
        Phase::own_column_ends_with_the_basis = c.ends;
        options.refactor_before_end = c.refactor;
        refuse_first(2, 1, c.own);
        const KernelResult r = solve(q, {{4.0, 0.0, 0.0}, {0.0, -2.0, 0.0}, {0.0, 0.0, 4.0}});
        if (c.refactor) {
            expect_end(r, KernelStatus::kOptimal, KernelReason::kNone, Report::kIndicated,
                       {1.0, 1.0, 0.0});
        } else {
            expect_end(r, KernelStatus::kInexact, KernelReason::kSecondOrderUnverified,
                       Report::kUnverified, {1.0, 1.0, 0.0});
        }
        EXPECT_EQ(tried, (Labels{2, 2}));
        EXPECT_EQ(r.reduced.thawed, 1);
        EXPECT_EQ(r.reduced.thaw_from_memory, c.from_memory);
        EXPECT_EQ(r.reduced.thaw_last_asked, c.last_asked);
        EXPECT_EQ(r.reduced.thaw_last_joined, c.last_asked);
    }
}

// ---- at the minimizer along a line -------------------------------------------------------------

// The matrix of NoBoundWithTheThird, where x2 >= 0 begins at its bound with the cost -2^-11. Its
// direction is (-2^19, 2^19, 1), of the curvature 2^-11: it goes to 1. There it brings no bound and
// is held. So x3, without curvature and with a smaller price, can still go to its other bound.
// Every number of the step is a double.
TEST_F(LabelTrial, ALabelThatBringsNoBoundIsHeldAtItsMinimizer) {
    Qp q{{}, {}, {kFree, kFree, {0.0, kInf}, {0.0, 1.0}}};
    q.cost = {0.0, 0.0, -0x1p-11, -0x1p-12};
    options.price_rule = PriceRule::kLargestPrice;
    const KernelResult r = solve(q, {{1.0, 1.0, 0.0, 0.0},
                                     {1.0, 1.0 + 0x1p-38, -0x1p-19, 0.0},
                                     {0.0, -0x1p-19, 1.0 + 0x1p-11, 0.0},
                                     {0.0, 0.0, 0.0, 0.0}});
    expect_end(r, KernelStatus::kInexact, KernelReason::kSecondOrderUnverified, Report::kUnverified,
               {-0x1p19, 0x1p19, 1.0, 1.0});
    EXPECT_EQ(tried, (Labels{0, 1, 2})); // and not again without a move
    EXPECT_EQ(r.reduced.joins_held, 1);
    EXPECT_EQ(r.reduced.joined, 0);
    EXPECT_EQ(r.reduced.stops_no_bound, 0);
    EXPECT_EQ(r.reduced.limit_held, 0);
    EXPECT_EQ(r.labels.state[2], S::kTemporary);
}

// min x0^2 / 2 + x0 x1 / 2 + x1^2 / 2 - 2 x0 - 3/2 x1 on [0, 10]^2, and no trial of x0 has a bound.
// x0 goes to 2 and is held, x1 goes to 1/2 and joins. With it x0 goes to 5/3, which is the
// minimizer, and is held there as well: the factor has x1 alone, and its bound. The second time no
// trial is made. The third one is that before the end.
TEST_F(LabelTrial, ItIsHeldEachTime) {
    convex = true;
    Qp q{{}, {}, {{0.0, 10.0}, {0.0, 10.0}}};
    q.cost = {-2.0, -1.5};
    options.price_rule = PriceRule::kLargestPrice;
    answer = [](ReducedRun &run, hc::Index l) {
        if (l == 0) {
            no_bound(run);
        }
    };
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
        EXPECT_EQ(r.reduced.released_last, 1);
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
    answer = [](ReducedRun &run, hc::Index) { no_factor(run); };
    const KernelResult r = solve(q, {{1.0, 0.5}, {0.5, 1.0}});
    EXPECT_EQ(r.status, KernelStatus::kOptimal) << to_string(r.reason);
    EXPECT_NEAR(r.x[0], 5.0 / 3.0, 1e-7);
    EXPECT_NEAR(r.x[1], 2.0 / 3.0, 1e-7);
    EXPECT_GT(r.reduced.joins_held, 10);
    EXPECT_LT(r.reduced.joins_held, 40);
    EXPECT_EQ(r.reduced.joined, 0);
    EXPECT_EQ(r.reduced.stops_no_bound + r.reduced.stops_no_factor, 0);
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

// ---- where the others have no bound ------------------------------------------------------------

// min -2 x0 + x1^2 / 2 + x2^2 / 2 + (x3^2 / 2 - x3) with x0 <= 0 as a row. x1 is in the factor from
// the start, and the trial of x2 is refused. x0 goes a little past the row and takes the place of
// its slack in the basis. x1 has no entry in the row; a seam says that it has a small one, so that
// factor and bound are lost there. From then on a seam takes away every bound, or every factor, of
// the matrix of x1, so x2 is asked again and cannot join.
class WithoutTheBoundOfTheOthers : public LabelTrial {
  protected:
    KernelResult solve_with(double upper, bool factor_too) {
        Phase::holds_back = [](hc::Index l) { return l == 2; };
        answer = [](ReducedRun &run, hc::Index) { no_bound(run); };
        const auto basis_is_another = [this] {
            return events(trace, TraceKind::kExchange).size() > 0;
        };
        (factor_too ? Phase::without_matrix : Phase::without_bound) = basis_is_another;
        small_entry_of(1);
        Qp q{{{1.0, 0.0, 0.0, 0.0}}, {{-kInf, 0.0}}, {{-1.0, 1.0}, kFree, kFree, {0.0, upper}}};
        q.cost = {-2.0, 0.0, 0.0, -1.0};
        start.kind = StartKind::kWarm;
        start.x = {0.0, 0.0, 0.0, 0.0};
        start.labels.state = {S::kSuperbasic, S::kSuperbasic, S::kSuperbasic, S::kNonbasic,
                              S::kBasic};
        start.labels.side.assign(5, NonbasicSide::kLower);
        return solve(q, {{0.0, 0.0, 0.0, 0.0},
                         {0.0, 1.0, 0.0, 0.0},
                         {0.0, 0.0, 1.0, 0.0},
                         {0.0, 0.0, 0.0, 1.0}});
    }
};

// x3 is fixed and nothing is to be released. That x2 stays held is no reason to stop before the row
// is back on its side.
TEST_F(WithoutTheBoundOfTheOthers, TheEndIsTakenAsEveryOther) {
    for (const bool factor_too : {false, true}) {
        SCOPED_TRACE(factor_too);
        const KernelResult r = solve_with(0.0, factor_too);
        expect_end(r, KernelStatus::kOptimal, KernelReason::kNone, Report::kConvex,
                   {0.0, 0.0, 0.0, 0.0});
        EXPECT_EQ(r.shift[0], 0.0);
        EXPECT_EQ(r.counters.resets_b, 1);
        EXPECT_GE(r.reduced.thaw_without_bound, 1);
        EXPECT_EQ(r.reduced.stops_no_bound + r.reduced.stops_no_factor, 0);
        EXPECT_EQ(r.labels.state[2], S::kTemporary);
    }
}

// x3 is to be released, and for that the bound is needed. The run that has not brought one is not
// made again: one at the start, one in the new basis and one with fresh factors before the end.
TEST_F(WithoutTheBoundOfTheOthers, WhereALabelIsToBeReleasedTheSolveStops) {
    const KernelResult r = solve_with(1.0, false);
    EXPECT_EQ(r.reason, KernelReason::kStationarity) << to_string(r.reason);
    EXPECT_EQ(r.x[3], 0.0);
    EXPECT_EQ(r.reduced.stops_no_bound, 1);
    EXPECT_EQ(r.reduced.thaw_without_bound, 2);
    EXPECT_EQ(r.reduced.runs, 3);
    EXPECT_EQ(solve_with(1.0, true).reduced.stops_no_factor, 1);
}

// x1 and x2 are in the factor, the trial of x3 is refused, and x0 in x0 + x1 <= 1 goes from 0 to
// the side of the row. x0 is barred from the basis, so x1 enters it: the directions that are left
// are among the old ones, and the bound stands with the factor. x0 goes on along (1, -1) to 5/2
// and is held. The factor is given up before the end, to be formed anew. Every matrix after the
// exchange is taken away, and with it the factor that the direction of x3 would need.
TEST_F(LabelTrial, ABoundWithoutAFactorIsNoPlaceToJoin) {
    Phase::holds_back = [](hc::Index l) { return l == 3; };
    Phase::on_entering = [](EnteringColumn &c) { c.allowed = c.allowed && c.label != 0; };
    Phase::without_matrix = [this] { return !events(trace, TraceKind::kExchange).empty(); };
    answer = [](ReducedRun &run, hc::Index) { no_bound(run); };
    Qp q{{{1.0, 1.0, 0.0, 0.0}}, {{-kInf, 1.0}}, {{0.0, 10.0}, kFree, kFree, kFree}};
    q.cost = {-4.0, 0.0, 0.0, 0.0};
    start.kind = StartKind::kWarm;
    start.x = {0.0, 0.0, 0.0, 0.0};
    start.labels.state = {S::kNonbasic, S::kSuperbasic, S::kSuperbasic, S::kSuperbasic, S::kBasic};
    start.labels.side.assign(5, NonbasicSide::kLower);
    const KernelResult r = solve(
        q,
        {{1.0, 0.0, 0.0, 0.0}, {0.0, 1.0, 0.0, 0.0}, {0.0, 0.0, 1.0, 0.0}, {0.0, 0.0, 0.0, 1.0}});
    EXPECT_EQ(r.status, KernelStatus::kOptimal) << to_string(r.reason);
    EXPECT_NEAR(r.x[0], 2.5, 1e-9);
    EXPECT_NEAR(r.x[1], -1.5, 1e-9);
    EXPECT_EQ(r.reduced.exchanges_reduced, 1);
    EXPECT_GE(r.reduced.thaw_without_bound, 1);
    EXPECT_EQ(r.reduced.stops_no_factor, 0);
}

// x0 is in the factor and x2 asks for the bound of its matrix. In that run the factors are made
// anew, and a seam takes its bound away. Parts of it were formed with the old ones, so it says
// nothing of a run with the new ones: that is made, and x2 joins.
TEST_F(LabelTrial, ARunWithFactorsOfTwoKindsIsMadeAgain) {
    Reuse::off = true; // the run is to solve for x0 itself
    Phase::holds_back = [](hc::Index l) { return l == 2; };
    int runs = 0;
    Phase::without_bound = [&] { return ++runs == 1; };
    const Qp q{{{1.0, 1.0, 0.0}}, {{0.0, 0.0}}, {kFree, kFree, kFree}};
    start.kind = StartKind::kWarm;
    start.x = {0.0, 0.0, 0.0};
    start.labels.state = {S::kSuperbasic, S::kBasic, S::kSuperbasic, S::kNonbasic};
    start.labels.side.assign(4, NonbasicSide::kLower);
    int asked = 0; // for the direction of x0: twice in the first choice, then in the run
    int wrong = 0;
    Lu::on_solve = [&](Lu::Solve kind, std::span<double> out) {
        asked += kind == Lu::Solve::kForward && out[0] == -1.0 ? 1 : 0;
        if (kind == Lu::Solve::kForward && asked >= 3 && wrong < 2) {
            ++wrong;
            out[0] += 1e-3;
        }
    };
    const KernelResult r = solve(q, {{2.0, 0.0, 0.0}, {0.0, 2.0, 0.0}, {0.0, 0.0, 1.0}});
    EXPECT_EQ(r.status, KernelStatus::kOptimal) << to_string(r.reason);
    EXPECT_EQ(wrong, 2);
    EXPECT_EQ(runs, 2);
    EXPECT_EQ(r.reduced.thaw_without_bound, 0);
    EXPECT_EQ(r.reduced.thawed, 1);
}

// x2 is in the factor, x3 is refused, and x0 goes to the row x0 + x1 <= 0 and enters the basis. A
// seam gives x2 a small entry in that row, so that factor and bound are lost.
// There the run over x2 has no bound. The reset at the optimum loses the end point, phase 1 goes
// on, and the factor is chosen anew. Its factors can be the same ones; the run is made all the
// same, has a bound, and x3 joins.
TEST_F(LabelTrial, AFactorChosenAnewIsAskedAnew) {
    Phase::holds_back = [](hc::Index l) { return l == 3; };
    small_entry_of(2);
    int points = 0; // that were tested; the first is that of the step
    Phase::refuses_end_point = [&] { return ++points == 2; };
    Phase::without_bound = [&] {
        return points < 2 && !events(trace, TraceKind::kExchange).empty();
    };
    answer = [&](ReducedRun &run, hc::Index) {
        if (points < 2) {
            no_bound(run);
        }
    };
    Qp q{{{1.0, 1.0, 0.0, 0.0}}, {{-kInf, 0.0}}, {{-1.0, 1.0}, {-1.0, 1.0}, kFree, kFree}};
    q.cost = {-1.0, -1.0, 0.0, 0.0};
    start.kind = StartKind::kWarm;
    start.x = {0.0, 0.0, 0.0, 0.0};
    start.labels.state = {S::kSuperbasic, S::kSuperbasic, S::kSuperbasic, S::kSuperbasic,
                          S::kBasic};
    start.labels.side.assign(5, NonbasicSide::kLower);
    const KernelResult r = solve(
        q,
        {{0.0, 0.0, 0.0, 0.0}, {0.0, 0.0, 0.0, 0.0}, {0.0, 0.0, 1.0, 0.0}, {0.0, 0.0, 0.0, 1.0}});
    EXPECT_EQ(r.status, KernelStatus::kOptimal) << to_string(r.reason);
    EXPECT_EQ(r.optimality.reentries, 1);
    EXPECT_GE(r.reduced.thaw_without_bound, 1);
    EXPECT_EQ(r.reduced.thawed, 1);
}

// Only the hold at a minimizer is made once. x1 finds the factor full in the first choice, which is
// no hold. It is released, and x0 leaves the factor at its bound 0. At its minimizer 1/2 x1 brings
// no bound and is held. The factorization at the end has room for it.
TEST_F(LabelTrial, ALabelThatFoundNoRoomBeforeIsHeldToo) {
    Phase::holds_back = nullptr;
    options.superbasic_limit = 1;
    answer = [](ReducedRun &run, hc::Index) { no_bound(run); };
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

// ---- by column: a held label that may not join
// ---------------------------------------------------

// Under the rules by column a multiplier between 1e-9 and about 1e-8 is worth a step, although the
// point passes with it: such a label can ask to join and be released too.
class MayNotJoin : public LabelTrial {
  protected:
    MayNotJoin() { options.dual_rule = hc::DualRule::kOwnGradient; }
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
    static void refuse_descent() {
        Phase::refuses_descent = [](bool) { return true; };
        Phase::on_change = [](hc::ObjectiveChange &c, hc::Index) { c.falls = false; };
    }
};

// As TheOthersKeepTheirs, and x2 has the cost -5e-9. Released, it would take the bound away or be
// held elsewhere. The point passes with it, and so it stays where it is.
TEST_F(MayNotJoin, IsLeftAsItIsIfThePointPasses) {
    Qp q{{}, {}, {kFree, kFree, kFree, {0.0, 1.0}}};
    q.cost = {0.0, 0.0, -5e-9, -1.0};
    const KernelResult r = solve(q, {{1.0, 1.0, 0.0, 0.0},
                                     {1.0, 1.0 + 0x1p-38, -0x1p-19, 0.0},
                                     {0.0, -0x1p-19, 1.0 + 0x1p-11, 0.0},
                                     {0.0, 0.0, 0.0, 1.0}});
    expect_end(r, KernelStatus::kInexact, KernelReason::kSecondOrderUnverified, Report::kUnverified,
               {0.0, 0.0, 0.0, 1.0});
    EXPECT_TRUE(r.finished->caps.passed());
    EXPECT_EQ(tried, (Labels{0, 1, 2}));
    EXPECT_EQ(released(), (Labels{3}));
    EXPECT_EQ(r.optimality.released_held, 0);
    EXPECT_GE(r.reduced.held_by_refusal, 1);
    EXPECT_EQ(r.reduced.joins_held, 0);
    expect_nothing_lost(r);
}

// Without curvature x1 may not join either, but it goes to its other side and is no superbasic
// label any more.
TEST_F(MayNotJoin, WithoutCurvatureItGoesToItsSide) {
    Qp q{{}, {}, {kFree, {0.0, 1.0}}};
    q.cost = {0.0, -5e-9};
    start.kind = StartKind::kWarm;
    start.x = {0.0, 0.5};
    start.labels.state = {S::kSuperbasic, S::kSuperbasic};
    start.labels.side.assign(2, NonbasicSide::kLower);
    const KernelResult r = solve(q, {{1.0, 0.0}, {0.0, 0.0}});
    expect_end(r, KernelStatus::kOptimal, KernelReason::kNone, Report::kConvex, {0.0, 1.0});
    EXPECT_EQ(tried, (Labels{0}));
    EXPECT_EQ(r.optimality.released_held, 1);
    EXPECT_EQ(r.reduced.held_by_refusal, 0);
    EXPECT_EQ(r.reduced.released_last, 0);
    EXPECT_EQ(r.labels.state[1], S::kNonbasic);
}

// min u^2 / 2 - (1/2 + 18e-9) u - 9e-9 v with u + v >= 1/2, at (1/2, 0) with v basic. The
// multiplier of the row is -9e-9, that of u too. Each is within the limit, but the end would give
// the row the multiplier 0, and then u has 18e-9. So u is released, and it is no label for last:
// beyond the larger limit it has its turn as every other one.
class WithTheRowOfItsColumn : public MayNotJoin {
  protected:
    WithTheRowOfItsColumn() {
        q.cost = {-0.5 - 18e-9, -9e-9};
        start.kind = StartKind::kWarm;
        start.x = {0.5, 0.0};
        start.labels.state = {S::kSuperbasic, S::kBasic, S::kNonbasic};
        start.labels.side.assign(3, NonbasicSide::kLower);
        answer = [](ReducedRun &run, hc::Index) { no_bound(run); };
    }
    Qp q{{{1.0, 1.0}}, {{0.5, kInf}}, {{0.0, 1.0}, {-kInf, 1.0}}};
    const std::vector<Point> h{{1.0, 0.0}, {0.0, 0.0}};
};
TEST_F(WithTheRowOfItsColumn, ItCountsTogetherWithTheRow) {
    const KernelResult r = solve(q, h);
    ASSERT_FALSE(released().empty());
    EXPECT_EQ(released()[0], 0);
    EXPECT_GE(r.optimality.released_held, 1);
    EXPECT_EQ(r.reduced.released_last, 0);
    EXPECT_EQ(r.reduced.joins_held, 1);
}

// Its step has no certified descent. It has not moved, brings no bound, and goes back to where it
// was, a temporary. On the way the factors are made anew, so it is tried once more, and still the
// next choice does not ask it: it was refused with these. It counts against an end, so the second
// chance is taken, where the same happens again. The release of the row is refused, or v would go
// to its bound.
TEST_F(WithTheRowOfItsColumn, PutBackItIsNotTriedAgain) {
    refuse_descent();
    Phase::refuses = [](hc::Index l) { return l == 2; };
    int wrong = 0;
    Lu::on_solve = [&](Lu::Solve kind, std::span<double> out) {
        if (kind == Lu::Solve::kForward && tried.size() == 1 && !released().empty() && wrong < 2) {
            ++wrong;
            out[0] += 1e-3;
        }
    };
    const KernelResult r = solve(q, h);
    EXPECT_EQ(wrong, 2);
    EXPECT_EQ(r.x, (Point{0.5, 0.0}));
    EXPECT_EQ(released(), (Labels{0, 0}));
    EXPECT_EQ(tried, (Labels{0, 0}));
    EXPECT_EQ(r.optimality.releases_put_back, 2);
    EXPECT_EQ(r.optimality.second_ledgers, 1);
    EXPECT_EQ(r.status, KernelStatus::kInexact) << to_string(r.reason);
    EXPECT_EQ(r.labels.state[0], S::kTemporary);
    EXPECT_EQ(r.reduced.joins_held, 0);
}

// min u^2 / 2 - 5e-9 u from the bound 0, and again no descent is certified. u brings no bound and
// goes back to its bound: no label is left that is held.
TEST_F(MayNotJoin, FromABoundItGoesBackToTheBound) {
    refuse_descent();
    answer = [](ReducedRun &run, hc::Index) { no_bound(run); };
    Qp q{{}, {}, {{0.0, 1.0}}};
    q.cost = {-5e-9};
    const KernelResult r = solve(q, {{1.0}});
    expect_end(r, KernelStatus::kOptimal, KernelReason::kNone, Report::kConvex, {0.0});
    EXPECT_EQ(tried, (Labels{0}));
    EXPECT_EQ(r.optimality.releases_put_back, 1);
    EXPECT_EQ(r.reduced.joins_held, 0);
    EXPECT_EQ(r.labels.state, (std::vector<S>{S::kNonbasic}));
}

// u^2 / 2 + u f - (f + d) u with f fixed: the gradient of u at 0 is -d, and the bound F of its
// rounding grows with f. x2 in [0, 1] has the cost -1. The trial of u has no bound.
//   f = 2^23, d = 7 2^-29 = 13e-9: beyond what the point passes with, within the larger limit;
//   f = 6 2^20, d = 5 2^-29 = 9.3e-9: within 1e-8 as read, but beyond it with 3 F = 12.6e-9.
// x2 goes first, then u to its minimizer d, where its gradient is 0 exactly and it is held.
TEST_F(MayNotJoin, HasItsTurnAfterTheOthers) {
    convex = true;
    answer = [](ReducedRun &run, hc::Index l) {
        if (l == 0) {
            no_bound(run);
        }
    };
    for (const auto &[f, d] : {std::pair{0x1p23, 7.0 * 0x1p-29}, {6.0 * 0x1p20, 5.0 * 0x1p-29}}) {
        SCOPED_TRACE(d);
        Qp q{{}, {}, {kFree, {f, f}, {0.0, 1.0}}};
        q.cost = {-f - d, 0.0, -1.0};
        const KernelResult r = solve(q, {{1.0, 1.0, 0.0}, {1.0, 0.0, 0.0}, {0.0, 0.0, 0.0}});
        EXPECT_EQ(r.status, KernelStatus::kOptimal) << to_string(r.reason);
        EXPECT_EQ(r.x, (Point{d, f, 1.0}));
        EXPECT_EQ(released(), (Labels{2, 0}));
        EXPECT_EQ(r.reduced.released_last, 1);
        EXPECT_EQ(r.reduced.held_by_refusal, 0);
        EXPECT_EQ(r.reduced.joins_held, 1);
    }
}

// ItIsHeldEachTime with x2 in [0, 1], of the cost -2^-6 and no curvature, and x0 is refused for the
// error of its own column. After x1 has joined, x0 has the multiplier 1/4 again. All the same x2
// goes first: the step of each other label moves the minimizer of x0.
TEST_F(MayNotJoin, HeldItComesAfterTheWork) {
    convex = true;
    options.price_rule = PriceRule::kLargestPrice;
    answer = [](ReducedRun &run, hc::Index l) {
        if (l == 0) {
            no_bound(run);
            run.own_column = true;
        }
    };
    Qp q{{}, {}, {{0.0, 10.0}, {0.0, 10.0}, {0.0, 1.0}}};
    q.cost = {-2.0, -1.5, -0x1p-6};
    for (const hc::DualRule rule : {hc::DualRule::kOneScale, hc::DualRule::kOwnGradient}) {
        options.dual_rule = rule;
        const KernelResult r = solve(q, {{1.0, 0.5, 0.0}, {0.5, 1.0, 0.0}, {0.0, 0.0, 0.0}});
        EXPECT_EQ(r.status, KernelStatus::kOptimal) << to_string(r.reason);
        EXPECT_NEAR(r.x[0], 5.0 / 3.0, 1e-14);
        EXPECT_NEAR(r.x[1], 2.0 / 3.0, 1e-14);
        EXPECT_EQ(r.x[2], 1.0);
        EXPECT_EQ(released(), (Labels{0, 1, 2, 0}));
        EXPECT_EQ(r.reduced.released_last, 1);
        EXPECT_EQ(r.reduced.joins_held, 2);
        EXPECT_EQ(r.reduced.stops_no_bound, 0);
    }
}

// The same without x2, and x1 ends at 0.55. x0 is held, x1 joins, and x0 is released again, as the
// last one before the second chance. It moves until x1 is at its side. If its next step cannot be
// made the solve ends there: a label that has moved does not go back.
TEST_F(MayNotJoin, HeldAndMovedItDoesNotGoBack) {
    convex = true;
    options.price_rule = PriceRule::kLargestPrice;
    answer = [](ReducedRun &run, hc::Index l) {
        if (l == 0) {
            no_bound(run);
            run.own_column = true;
        }
    };
    Qp q{{}, {}, {{0.0, 10.0}, {0.0, 0.55}}};
    q.cost = {-2.0, -1.5};
    const auto late = [this] {
        return std::count_if(trace.begin(), trace.end(),
                             [](const TraceEvent &e) { return e.kind == TraceKind::kStep; }) >= 3;
    };
    for (const hc::DualRule rule : {hc::DualRule::kOneScale, hc::DualRule::kOwnGradient}) {
        for (const bool descent : {false, true}) {
            SCOPED_TRACE(descent);
            options.dual_rule = rule;
            if (descent) {
                Phase::refuses_end_point = nullptr;
                Phase::refuses_descent = [&](bool) { return late(); };
                Phase::on_change = [&](hc::ObjectiveChange &c, hc::Index) {
                    c.falls = c.falls && !late();
                };
            } else {
                Phase::refuses_end_point = late;
            }
            const KernelResult r = solve(q, {{1.0, 0.5}, {0.5, 1.0}});
            EXPECT_EQ(r.status, KernelStatus::kNumericalError);
            EXPECT_EQ(r.reason, descent ? KernelReason::kDescentUncertified
                                        : KernelReason::kFeasibilityUncertified)
                << to_string(r.reason);
            EXPECT_EQ(released(), (Labels{0, 1, 0}));
            EXPECT_NEAR(r.x[0], 1.9, 1e-14);
            EXPECT_EQ(r.x[1], 0.55);
            EXPECT_EQ(r.optimality.second_ledgers, 0);
        }
        Phase::refuses_descent = nullptr;
        Phase::on_change = nullptr;
    }
}

// Two labels that each bring no bound, with a common term: x0^2 / 2 + x0 x1 / 2 + x1^2 / 2 - 3/2 x0
// - 3/2 x1 from 0. In turns they would come nearer to (1, 1) by a quarter in each round.
class HeldTogether : public MayNotJoin {
  protected:
    void SetUp() override {
        MayNotJoin::SetUp();
        convex = true;
        options.price_rule = PriceRule::kLargestPrice;
        answer = [](ReducedRun &run, hc::Index) { no_bound(run); };
    }
};

// Each is released twice, the second time as one that was held. Then they join together, without a
// bound, and one Newton step leads to the minimizer.
TEST_F(HeldTogether, TheyJoinAfterEachHasHadItsTurn) {
    Qp q{{}, {}, {{0.0, 10.0}, {0.0, 10.0}}};
    q.cost = {-1.5, -1.5};
    for (const hc::DualRule rule : {hc::DualRule::kOneScale, hc::DualRule::kOwnGradient}) {
        options.dual_rule = rule;
        const KernelResult r = solve(q, {{1.0, 0.5}, {0.5, 1.0}});
        EXPECT_EQ(r.status, KernelStatus::kOptimal) << to_string(r.reason);
        EXPECT_NEAR(r.x[0], 1.0, 1e-15);
        EXPECT_NEAR(r.x[1], 1.0, 1e-15);
        EXPECT_EQ(released(), (Labels{0, 1, 0, 1}));
        EXPECT_EQ(r.reduced.joins_held, 4);
        EXPECT_EQ(r.reduced.released_last, 2);
        EXPECT_EQ(r.reduced.joined_together, 2);
        EXPECT_EQ(r.reduced.joined, 0);
        EXPECT_EQ(r.labels.state, (std::vector<S>{S::kSuperbasic, S::kSuperbasic}));
    }
}

// Without a factor over both they do not, and are asked for one once in a turn.
TEST_F(HeldTogether, NotWithoutAFactor) {
    answer = [](ReducedRun &run, hc::Index) { no_factor(run); };
    Qp q{{}, {}, {{0.0, 10.0}, {0.0, 10.0}}};
    q.cost = {-1.5, -1.5};
    const KernelResult r = solve(q, {{1.0, 0.5}, {0.5, 1.0}});
    EXPECT_EQ(r.status, KernelStatus::kOptimal) << to_string(r.reason);
    EXPECT_NEAR(r.x[0], 1.0, 1e-7);
    EXPECT_NEAR(r.x[1], 1.0, 1e-7);
    EXPECT_EQ(r.reduced.joined_together, 0);
    EXPECT_GT(r.reduced.joins_held, 10);
    EXPECT_LT(r.reduced.joins_held, 40);
    EXPECT_EQ(tried, (Labels{0, 1, 0})); // each alone, and then both
    EXPECT_EQ(r.reduced.stops_no_factor, 0);
}

// The same two beside x2 = -x0 - x1, a free basic variable, so that the run over both has solves.
// `spoil` alters what the forward solves of that run give, up to its end. It makes them all:
// nothing is taken over from the runs before.
class HeldTogetherWithARow : public HeldTogether {
  protected:
    void SetUp() override {
        HeldTogether::SetUp();
        Reuse::off = true;
        q.cost = {-1.5, -1.5, 0.0};
        start.kind = StartKind::kWarm;
        start.x = {0.0, 0.0, 0.0};
        start.labels.state = {S::kNonbasic, S::kNonbasic, S::kBasic, S::kNonbasic};
        start.labels.side.assign(4, NonbasicSide::kLower);
    }
    KernelResult solve_with(const std::function<void(std::span<double>)> &spoil) {
        spoiled = 0;
        Lu::on_solve = [this, spoil](Lu::Solve kind, std::span<double> out) {
            if (spoil && kind == Lu::Solve::kForward && tried.size() == 2 &&
                events(trace, TraceKind::kStep).size() == 4) {
                ++spoiled;
                spoil(out);
            }
        };
        return solve(q, h);
    }
    static void expect_minimizer(const KernelResult &r) {
        EXPECT_EQ(r.status, KernelStatus::kOptimal) << to_string(r.reason);
        EXPECT_NEAR(r.x[0], 1.0, 1e-7);
        EXPECT_NEAR(r.x[1], 1.0, 1e-7);
        EXPECT_NEAR(r.x[2], -2.0, 1e-7);
    }
    Qp q{{{1.0, 1.0, 1.0}}, {{0.0, 0.0}}, {{0.0, 10.0}, {0.0, 10.0}, kFree}};
    std::vector<Point> h{{1.0, 0.5, 0.0}, {0.5, 1.0, 0.0}, {0.0, 0.0, 0.0}};
    int spoiled = 0;
};

TEST_F(HeldTogetherWithARow, TheyJoin) {
    const KernelResult r = solve_with(nullptr);
    expect_minimizer(r);
    EXPECT_EQ(tried, (Labels{0, 1, 0}));
    EXPECT_EQ(r.reduced.joined_together, 2);
}

TEST_F(HeldTogetherWithARow, FreshFactors) {
    const KernelResult r = solve_with([this](std::span<double> out) {
        if (spoiled <= 2) { // the solution and its refinement
            out[0] += 1e-3;
        }
    });
    EXPECT_GE(spoiled, 2);
    expect_minimizer(r);
}

TEST_F(HeldTogetherWithARow, ASolveThatFails) {
    const KernelResult r = solve_with(
        [](std::span<double> out) { out[0] = std::numeric_limits<double>::quiet_NaN(); });
    EXPECT_GE(spoiled, 1);
    expect_minimizer(r);
    EXPECT_EQ(r.reduced.trials_failed, 1);
    EXPECT_EQ(r.reduced.joined_together, 0);
}

// The choice is made again with each, and the factorization ends that.
TEST_F(HeldTogetherWithARow, FreshFactorsAgainAndAgain) {
    const KernelResult r = solve_with([](std::span<double> out) { out[0] += 1e-3; });
    EXPECT_GT(spoiled, 4);
    EXPECT_EQ(r.status, KernelStatus::kNumericalError);
    EXPECT_EQ(r.reason, KernelReason::kBasis) << to_string(r.reason);
    EXPECT_EQ(r.basis_reason, hven::detail::basis::BasisReason::kSolveResidual);
    EXPECT_EQ(r.reduced.joined_together, 0);
}

TEST_F(HeldTogetherWithARow, ARepair) {
    const KernelResult r = solve_with([this](std::span<double> out) {
        if (spoiled > 1) {
            return;
        }
        out[0] = std::numeric_limits<double>::quiet_NaN();
        Lu::on_factorize =
            [done = false](const Lu::Request &f) mutable -> std::optional<Lu::FactorAnswer> {
            if (f.object != Lu::Object::kRank || std::exchange(done, true)) {
                return std::nullopt;
            }
            return Lu::FactorAnswer{Lu::Status::kSingular, {{2, 0}}}; // x2, the basic one
        };
    });
    EXPECT_EQ(r.optimality.repaired_columns, 1);
    expect_minimizer(r);
}

// With the coupling 2^-7 one step more leads to a point that passes every test. The solve has ended
// all the same: the basis could not be factorized.
TEST_F(HeldTogetherWithARow, AnEndIsTheEnd) {
    for (const double coupling : {0.5, 0x1p-7}) {
        SCOPED_TRACE(coupling);
        h[0][1] = h[1][0] = coupling;
        Lu::on_factorize = nullptr;
        const KernelResult r = solve_with([this](std::span<double> out) {
            if (spoiled > 1) {
                return;
            }
            out[0] = std::numeric_limits<double>::quiet_NaN();
            Lu::on_factorize =
                [done = false](const Lu::Request &) mutable -> std::optional<Lu::FactorAnswer> {
                if (std::exchange(done, true)) {
                    return std::nullopt; // later ones succeed
                }
                return Lu::FactorAnswer{Lu::Status::kOutOfStorage, {}};
            };
        });
        EXPECT_GE(spoiled, 1);
        EXPECT_EQ(r.status, KernelStatus::kNumericalError);
        EXPECT_EQ(r.reason, KernelReason::kBasis) << to_string(r.reason);
        EXPECT_EQ(r.basis_reason, hven::detail::basis::BasisReason::kLuOutOfStorage);
        EXPECT_FALSE(r.finished.has_value());
        EXPECT_EQ(r.reduced.joined_together, 0);
    }
}

// x2 has a term with each, and no work before both are at their minimizer. For its release a bound
// is needed.
TEST_F(HeldTogether, AReleaseAfterItNeedsABound) {
    Qp q{{}, {}, {{0.0, 10.0}, {0.0, 10.0}, {0.0, 1.0}}};
    q.cost = {-1.5, -1.5, -41.0 / 512.0};
    const KernelResult r =
        solve(q, {{1.0, 0.5, 0.0625}, {0.5, 1.0, 0.015625}, {0.0625, 0.015625, 1.0}});
    EXPECT_EQ(r.status, KernelStatus::kInexact) << to_string(r.reason);
    EXPECT_NEAR(r.x[0], 1.0, 1e-15);
    EXPECT_NEAR(r.x[1], 1.0, 1e-15);
    EXPECT_EQ(r.x[2], 0.0);
    EXPECT_EQ(r.reduced.joined_together, 2);
    EXPECT_EQ(r.reduced.stops_no_bound, 1);
    EXPECT_EQ(r.reduced.stops_after_together, 1);
}

// Three of them. After the second step of x0 and of x1 the multiplier of x0 is the largest again,
// but x2 has not had its turn. It has it first: if the others joined before, x2 would be left with
// work and ask for the bound that they cost.
TEST_F(HeldTogether, NotBeforeTheLastOneHasHadItsTurn) {
    Qp q{{}, {}, {{0.0, 10.0}, {0.0, 10.0}, {0.0, 10.0}}};
    q.cost = {-1.5, -1.5, -1.5};
    for (const hc::DualRule rule : {hc::DualRule::kOneScale, hc::DualRule::kOwnGradient}) {
        options.dual_rule = rule;
        const KernelResult r = solve(q, {{1.0, 0.5, 0.0625}, {0.5, 1.0, 0.0}, {0.0625, 0.0, 1.0}});
        EXPECT_EQ(r.status, KernelStatus::kOptimal) << to_string(r.reason);
        // (x0, x1, x2) = (3/2 - x1 / 2 - x2 / 16, 3/2 - x0 / 2, 3/2 - x0 / 16)
        EXPECT_NEAR(r.x[0], 168.0 / 191.0, 1e-14);
        EXPECT_NEAR(r.x[1], 1.5 - 84.0 / 191.0, 1e-14);
        EXPECT_NEAR(r.x[2], 1.5 - 10.5 / 191.0, 1e-14);
        EXPECT_EQ(released(), (Labels{0, 2, 1, 0, 1, 2}));
        EXPECT_EQ(r.reduced.joined_together, 3);
        EXPECT_EQ(r.reduced.stops_no_bound, 0);
    }
}

// The QP of MayNotJoin.HeldWithASignThatTheNormsHide, and x4 brings no bound either. After their
// turns x3 has the multiplier 2^-26, and only a column solve shows its sign. Then they join.
TEST_F(HeldTogether, WithASignThatTheNormsHide) {
    const double third = 1.0 / 3.0;
    Qp q{{{third, 0.0, 0.0, 0.0, 0.0},
          {0.0, 0.5, 0.5, 0.5, 0.5},
          {0.0, 0.5, 0.5 + 0x1p-30, 0.5, 0.5}},
         {{0.0, 0.0}, {0.0, 0.0}, {0.0, 0.0}},
         {{-1.0, 1.0}, {-1.0, 1.0}, {-1.0, 1.0}, {0.0, 1.0}, {0.0, 1.0}}};
    q.cost = {1.0, 0.0, 0.0, -0x1p-21, -1.5 * 0x1p-22};
    start.kind = StartKind::kWarm;
    start.labels.state = {S::kBasic,    S::kBasic,    S::kBasic,    S::kNonbasic,
                          S::kNonbasic, S::kNonbasic, S::kNonbasic, S::kNonbasic};
    start.labels.side.assign(8, NonbasicSide::kLower);
    std::vector<Point> h(5, Point(5, 0.0));
    h[3][3] = h[4][4] = 1.0;
    h[3][4] = h[4][3] = 0.5;
    const KernelResult r = solve(q, h);
    EXPECT_EQ(released(), (Labels{3, 4, 3, 4}));
    EXPECT_EQ(r.reduced.joined_together, 2);
    EXPECT_EQ(r.reduced.stops_no_sign, 0);
    EXPECT_GE(r.optimality.undecided_resolved_by_solve, 1);
    EXPECT_EQ(r.status, KernelStatus::kOptimal) << to_string(r.reason);
}

// x2 is held within the tolerance and asks for no step. No factor is found with it. The other two
// have had their turn, and join without it.
TEST_F(HeldTogether, NotOneThatHadNoTurn) {
    Qp q{{}, {}, {{0.0, 10.0}, {0.0, 10.0}, {0.0, 10.0}}};
    q.cost = {-1.5, -1.5, -8.0};
    answer = [](ReducedRun &run, hc::Index) {
        no_bound(run);
        if (run.columns > 2) {
            no_factor(run);
        }
    };
    const KernelResult r = solve(q, {{1.0, 0.5, 0.0}, {0.5, 1.0, 0.0}, {0.0, 0.0, 1.0}});
    EXPECT_EQ(r.status, KernelStatus::kOptimal) << to_string(r.reason);
    EXPECT_NEAR(r.x[0], 1.0, 1e-15);
    EXPECT_EQ(r.x[2], 8.0);
    EXPECT_EQ(released(), (Labels{2, 0, 1, 0, 1}));
    EXPECT_EQ(r.reduced.joined_together, 2);
    EXPECT_EQ(r.labels.state[2], S::kTemporary);
}

// Between them another label has work: x2, which has a term with x0 and goes the right way for a
// step only after the second one of x0. Then each has its turn again.
TEST_F(HeldTogether, AnotherReleaseBeginsANewTurn) {
    Qp q{{}, {}, {{0.0, 10.0}, {0.0, 10.0}, {0.0, 1.0}}};
    q.cost = {-1.5, -1.5, -21.0 / 256.0};
    answer = [](ReducedRun &run, hc::Index l) {
        if (l != 2) {
            no_bound(run);
        }
    };
    const KernelResult r = solve(q, {{1.0, 0.5, 0.0625}, {0.5, 1.0, 0.0}, {0.0625, 0.0, 1.0}});
    EXPECT_EQ(r.status, KernelStatus::kOptimal) << to_string(r.reason);
    EXPECT_EQ(released(), (Labels{0, 1, 0, 2, 1, 0}));
    EXPECT_EQ(r.reduced.joined_together, 2);
}

// So does a side. x2 >= -1 is in the factor from the start and has the term x0 x2 / 2. It reaches
// its bound in the second step of x0: without it the minimizer of both others is another one. The
// refusals are by their own columns, or they would not outlast the change of the factor.
TEST_F(HeldTogether, ASideBeginsANewTurn) {
    Qp q{{}, {}, {{0.0, 10.0}, {0.0, 10.0}, {-1.0, kInf}}};
    q.cost = {-1.0, -1.0, 0.0};
    answer = [](ReducedRun &run, hc::Index l) {
        if (l != 2) {
            no_bound(run);
            run.own_column = true;
        }
    };
    start.kind = StartKind::kWarm;
    start.x = {0.0, 0.0, 0.0};
    start.labels.state = {S::kNonbasic, S::kNonbasic, S::kSuperbasic};
    start.labels.side.assign(3, NonbasicSide::kLower);
    const KernelResult r = solve(q, {{1.0, -0.5, 0.5}, {-0.5, 1.0, 0.0}, {0.5, 0.0, 1.0}});
    EXPECT_EQ(r.status, KernelStatus::kOptimal) << to_string(r.reason);
    EXPECT_NEAR(r.x[0], 8.0 / 3.0, 1e-14);
    EXPECT_NEAR(r.x[1], 7.0 / 3.0, 1e-14);
    EXPECT_EQ(r.x[2], -1.0);
    EXPECT_EQ(released(), (Labels{0, 1, 0, 1, 0}));
    EXPECT_EQ(r.reduced.joined_together, 2);
}

// x2 joins and is the only one that the factor has room for. The other two are held all the same,
// each time: a larger factor would not take them, and that is no reason to end with its size. They
// come nearer in turns.
TEST_F(HeldTogether, WithoutRoomTheyAreHeldAllTheSame) {
    options.superbasic_limit = 1;
    Qp q{{}, {}, {{0.0, 10.0}, {0.0, 10.0}, {0.0, 10.0}}};
    q.cost = {-1.5, -1.5, -0.25};
    answer = [](ReducedRun &run, hc::Index l) {
        if (l != 2) {
            no_bound(run);
        }
    };
    for (const hc::DualRule rule : {hc::DualRule::kOneScale, hc::DualRule::kOwnGradient}) {
        options.dual_rule = rule;
        const KernelResult r = solve(q, {{1.0, 0.5, 0.0}, {0.5, 1.0, 0.0}, {0.0, 0.0, 1.0}});
        EXPECT_EQ(r.status, KernelStatus::kOptimal) << to_string(r.reason);
        EXPECT_NEAR(r.x[0], 1.0, 1e-7);
        EXPECT_NEAR(r.x[1], 1.0, 1e-7);
        EXPECT_EQ(r.x[2], 0.25);
        EXPECT_GT(r.reduced.joins_held, 10);
        EXPECT_EQ(r.reduced.joined_together, 0);
    }
}

// Three of them, and room for two: these join, and the third goes to the minimizer over all.
TEST_F(HeldTogether, AsManyAsThereIsRoomFor) {
    options.superbasic_limit = 2;
    Qp q{{}, {}, {{0.0, 10.0}, {0.0, 10.0}, {0.0, 10.0}}};
    q.cost = {-2.0, -2.0, -2.0};
    answer = [](ReducedRun &run, hc::Index) {
        if (run.columns < 2) {
            no_bound(run);
        }
    };
    const KernelResult r = solve(q, {{1.0, 0.5, 0.5}, {0.5, 1.0, 0.5}, {0.5, 0.5, 1.0}});
    EXPECT_EQ(r.status, KernelStatus::kOptimal) << to_string(r.reason);
    for (const double v : r.x) {
        EXPECT_NEAR(v, 1.0, 1e-14);
    }
    EXPECT_EQ(r.reduced.joined_together, 2);
    EXPECT_EQ(r.reduced.stops_after_together, 0);
}

// Three of them, and the end point of the second step of x2 is refused. x2 goes back and is left
// aside. x0 has work again and has had its turn, but the second chance comes before any of them
// join.
TEST_F(HeldTogether, NotBeforeTheChanceOfOneLeftAside) {
    Qp q{{}, {}, {{0.0, 10.0}, {0.0, 10.0}, {0.0, 10.0}}};
    q.cost = {-2.0, -2.0, -2.0};
    bool refused = false;
    Phase::refuses_end_point = [&] {
        return released().size() == 6 && !std::exchange(refused, true);
    };
    const KernelResult r = solve(q, {{1.0, 0.5, 0.5}, {0.5, 1.0, 0.5}, {0.5, 0.5, 1.0}});
    EXPECT_TRUE(refused);
    EXPECT_EQ(r.status, KernelStatus::kOptimal) << to_string(r.reason);
    EXPECT_EQ(r.optimality.releases_put_back, 1);
    EXPECT_EQ(r.optimality.second_ledgers, 1);
    EXPECT_EQ(r.reduced.joined_together, 3);
}

// The release of x2 is refused until the second chance is taken. Joined together the two would end
// the phase then, so the chance comes first.
TEST_F(HeldTogether, NotBeforeTheSecondChance) {
    Qp q{{}, {}, {{0.0, 10.0}, {0.0, 10.0}, {0.0, 1.0}}};
    q.cost = {-1.5, -1.5, -0x1p-6};
    int asked = 0;
    Phase::refuses = [&](hc::Index l) { return l == 2 && (released().size() < 4 || ++asked <= 1); };
    const KernelResult r = solve(q, {{1.0, 0.5, 0.0}, {0.5, 1.0, 0.0}, {0.0, 0.0, 0.0}});
    EXPECT_EQ(r.status, KernelStatus::kOptimal) << to_string(r.reason);
    EXPECT_NEAR(r.x[0], 1.0, 1e-15);
    EXPECT_NEAR(r.x[1], 1.0, 1e-15);
    EXPECT_EQ(r.x[2], 1.0);
    EXPECT_EQ(r.optimality.second_ledgers, 1);
    ASSERT_GT(released().size(), 4U);
    EXPECT_EQ(released()[4], 2);
    EXPECT_EQ(r.reduced.joined_together, 2);
}

// The QP of ItIsHeldEachTime. The second release of x0 comes when no other label is left, and its
// end point is refused once. It may not end the solve while the second chance is not taken: it goes
// back, counts against an end, and is released again after that.
TEST_F(MayNotJoin, TheLastDoesNotEndBeforeTheSecondChance) {
    convex = true;
    options.price_rule = PriceRule::kLargestPrice;
    answer = [](ReducedRun &run, hc::Index l) {
        if (l == 0) {
            no_bound(run);
        }
    };
    Qp q{{}, {}, {{0.0, 10.0}, {0.0, 10.0}}};
    q.cost = {-2.0, -1.5};
    bool refused = false;
    Phase::refuses_end_point = [&] {
        return released().size() == 3 && !std::exchange(refused, true);
    };
    const KernelResult r = solve(q, {{1.0, 0.5}, {0.5, 1.0}});
    EXPECT_TRUE(refused);
    EXPECT_EQ(r.status, KernelStatus::kOptimal) << to_string(r.reason);
    EXPECT_EQ(released(), (Labels{0, 1, 0, 0}));
    EXPECT_EQ(r.optimality.releases_put_back, 1);
    EXPECT_EQ(r.optimality.second_ledgers, 1);
}

// The same beside x2 + x3 = 1, where x3 enters the basis first, so that the factors are updated. On
// them the second release of x0 has no certified descent, and it is asked again on new ones. The
// refusal to join has gone with the old ones, but x0 is the last label all the same: its end point
// is refused there, and it goes back before the second chance.
TEST_F(MayNotJoin, TheLastIsStillTheLastOnFreshFactors) {
    convex = true;
    options.price_rule = PriceRule::kLargestPrice;
    answer = [](ReducedRun &run, hc::Index l) {
        if (l == 0) {
            no_bound(run);
        }
    };
    start.kind = StartKind::kWarm;
    start.x = {0.0, 0.0, 1.0, 0.0};
    start.labels.state = {S::kNonbasic, S::kNonbasic, S::kBasic, S::kNonbasic, S::kNonbasic};
    start.labels.side.assign(5, NonbasicSide::kLower);
    Qp q{{{0.0, 0.0, 1.0, 1.0}}, {{1.0, 1.0}}, {{0.0, 10.0}, {0.0, 10.0}, {0.0, 1.0}, {0.0, 10.0}}};
    q.cost = {-2.0, -1.5, 0.0, -10.0};
    bool on_updated = false;
    Phase::on_direction = [&](std::span<double>, bool updated) {
        on_updated = updated && released().size() == 4;
    };
    Phase::refuses_descent = [&](bool) { return on_updated; };
    Phase::on_change = [&](hc::ObjectiveChange &c, hc::Index) { c.falls = c.falls && !on_updated; };
    bool refused = false;
    Phase::refuses_end_point = [&] {
        return released().size() == 5 && !std::exchange(refused, true);
    };
    const KernelResult r = solve(
        q,
        {{1.0, 0.5, 0.0, 0.0}, {0.5, 1.0, 0.0, 0.0}, {0.0, 0.0, 0.0, 0.0}, {0.0, 0.0, 0.0, 0.0}});
    EXPECT_TRUE(refused);
    EXPECT_EQ(r.status, KernelStatus::kOptimal) << to_string(r.reason);
    EXPECT_EQ(released(), (Labels{3, 0, 1, 0, 0, 0}));
    EXPECT_EQ(r.optimality.exit_refactorized, 1);
    EXPECT_EQ(r.optimality.releases_put_back, 1);
    EXPECT_EQ(r.optimality.second_ledgers, 1);
}

// The same, and each later end point is refused. After the second chance that is the end, as it is
// for every label with one scale.
TEST_F(MayNotJoin, TheLastEndsAfterTheSecondChance) {
    convex = true;
    options.price_rule = PriceRule::kLargestPrice;
    answer = [](ReducedRun &run, hc::Index l) {
        if (l == 0) {
            no_bound(run);
        }
    };
    Qp q{{}, {}, {{0.0, 10.0}, {0.0, 10.0}}};
    q.cost = {-2.0, -1.5};
    Phase::refuses_end_point = [&] { return released().size() >= 3; };
    const KernelResult r = solve(q, {{1.0, 0.5}, {0.5, 1.0}});
    EXPECT_EQ(r.status, KernelStatus::kNumericalError);
    EXPECT_EQ(r.reason, KernelReason::kFeasibilityUncertified) << to_string(r.reason);
    EXPECT_EQ(r.optimality.releases_put_back, 1);
    EXPECT_EQ(r.optimality.second_ledgers, 1);
}

// Again, but from its second release on no step of x0 has a certified descent. After the second
// chance too it goes back, and the point is judged: x0 has the multiplier 1/4 there. A numerical
// error would say nothing of the point.
TEST_F(MayNotJoin, HeldWithoutACertifiedDescentThePointIsJudged) {
    convex = true;
    options.price_rule = PriceRule::kLargestPrice;
    answer = [](ReducedRun &run, hc::Index l) {
        if (l == 0) {
            no_bound(run);
        }
    };
    Qp q{{}, {}, {{0.0, 10.0}, {0.0, 10.0}}};
    q.cost = {-2.0, -1.5};
    Phase::refuses_descent = [&](bool) { return released().size() >= 3; };
    Phase::on_change = [&](hc::ObjectiveChange &c, hc::Index) {
        c.falls = c.falls && released().size() < 3;
    };
    for (const hc::DualRule rule : {hc::DualRule::kOneScale, hc::DualRule::kOwnGradient}) {
        options.dual_rule = rule;
        const KernelResult r = solve(q, {{1.0, 0.5}, {0.5, 1.0}});
        EXPECT_EQ(r.status, KernelStatus::kInexact);
        EXPECT_EQ(r.reason, rule == hc::DualRule::kOneScale ? KernelReason::kMultiplierSign
                                                            : KernelReason::kStationarity)
            << to_string(r.reason);
        EXPECT_EQ(r.x, (Point{2.0, 0.5}));
        EXPECT_EQ(released(), (Labels{0, 1, 0, 0}));
        EXPECT_EQ(r.optimality.releases_put_back, 2);
        EXPECT_EQ(r.optimality.second_ledgers, 1);
    }
}

// The costs of ItIsHeldEachTime times 2^-22, for x3 and x4 beside a basis of which two columns are
// nearly parallel. Its norms hide the sign of the multiplier 2^-24 that x3 has after it was held; a
// column solve shows it.
TEST_F(MayNotJoin, HeldWithASignThatTheNormsHide) {
    convex = true;
    options.price_rule = PriceRule::kLargestPrice;
    answer = [](ReducedRun &run, hc::Index l) {
        if (l == 3) {
            no_bound(run);
        }
    };
    const double third = 1.0 / 3.0;
    Qp q{{{third, 0.0, 0.0, 0.0, 0.0},
          {0.0, 0.5, 0.5, 0.5, 0.5},
          {0.0, 0.5, 0.5 + 0x1p-30, 0.5, 0.5}},
         {{0.0, 0.0}, {0.0, 0.0}, {0.0, 0.0}},
         {{-1.0, 1.0}, {-1.0, 1.0}, {-1.0, 1.0}, {0.0, 1.0}, {0.0, 1.0}}};
    q.cost = {1.0, 0.0, 0.0, -0x1p-21, -1.5 * 0x1p-22};
    start.kind = StartKind::kWarm;
    start.labels.state = {S::kBasic,    S::kBasic,    S::kBasic,    S::kNonbasic,
                          S::kNonbasic, S::kNonbasic, S::kNonbasic, S::kNonbasic};
    start.labels.side.assign(8, NonbasicSide::kLower);
    std::vector<Point> h(5, Point(5, 0.0));
    h[3][3] = h[4][4] = 1.0;
    h[3][4] = h[4][3] = 0.5;
    const KernelResult r = solve(q, h);
    EXPECT_EQ(released(), (Labels{3, 4, 3}));
    EXPECT_EQ(r.reduced.released_last, 1);
    EXPECT_EQ(r.reduced.stops_no_sign, 0);
    EXPECT_GE(r.optimality.undecided_resolved_by_solve, 1);
    EXPECT_EQ(r.status, KernelStatus::kOptimal) << to_string(r.reason);
}

// Four kinds beside each other. u and f are those of HasItsTurnAfterTheOthers. x2 and x3 are x0 and
// x1 of ItIsHeldEachTime, so that x2 has been held and has the multiplier 1/4. The release of x4
// in [0, 1], with the cost -2^-6, is refused until the second chance is taken. That comes after
// u and x2: their steps can lower the objective, and then the ledger may take x4 by itself.
TEST_F(MayNotJoin, TheOrderOfTheLast) {
    convex = true;
    options.price_rule = PriceRule::kLargestPrice;
    answer = [](ReducedRun &run, hc::Index l) {
        if (l == 0 || l == 2) {
            no_bound(run);
            run.own_column = l == 2;
        }
    };
    // Of x4 when u and x2 have had their turn: twice, because before the chance u and x2 are asked
    // a last time whether they can join.
    int asked = 0;
    Phase::refuses = [&](hc::Index l) { return l == 4 && (released().size() < 4 || ++asked <= 2); };
    const double d = 7.0 * 0x1p-29;
    Qp q{{}, {}, {kFree, {0x1p23, 0x1p23}, {0.0, 10.0}, {0.0, 10.0}, {0.0, 1.0}}};
    q.cost = {-0x1p23 - d, 0.0, -2.0, -1.5, -0x1p-6};
    const KernelResult r = solve(q, {{1.0, 1.0, 0.0, 0.0, 0.0},
                                     {1.0, 0.0, 0.0, 0.0, 0.0},
                                     {0.0, 0.0, 1.0, 0.5, 0.0},
                                     {0.0, 0.0, 0.5, 1.0, 0.0},
                                     {0.0, 0.0, 0.0, 0.0, 0.0}});
    EXPECT_EQ(r.status, KernelStatus::kOptimal) << to_string(r.reason);
    EXPECT_EQ(r.x[0], d);
    EXPECT_NEAR(r.x[2], 5.0 / 3.0, 1e-14);
    EXPECT_EQ(r.x[4], 1.0);
    EXPECT_EQ(r.optimality.second_ledgers, 1);
    EXPECT_EQ(released(), (Labels{2, 3, 0, 2, 4}));
    EXPECT_EQ(r.reduced.released_last, 2);
    EXPECT_EQ(r.reduced.stops_no_bound, 0);
}

// ---- back without a step -----------------------------------------------------------------------

// The multiplier of x0 is -9e-9, within the limit 1e-8, and x0 is in the factor. x1 is held at 0.
// Its multiplier -15e-9 is beyond the limit, but x0 goes back by as much as x1 goes on, so that the
// slope is -6e-9 only. Until x2 has moved no step of x1 has a certified descent: then x1 is taken
// to be at its minimizer, without a step. After that, with x2 = 1, it goes to its side.
class HeldAgainWithoutAStep : public MayNotJoin {
  protected:
    static constexpr double kSide = 0x1p-6;
    KernelResult solve() {
        Phase::free_releases = ReleaseLedger::kFreeReleases; // no line forbids x1
        Phase::holds_back = [](hc::Index l) { return l != 0; };
        const auto early = [this] {
            const Labels out = released();
            return std::find(out.begin(), out.end(), 2) == out.end();
        };
        Phase::refuses_descent = [=](bool) { return early(); };
        Phase::on_change = [=](hc::ObjectiveChange &c, hc::Index) {
            c.falls = c.falls && !early();
        };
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

TEST_F(HeldAgainWithoutAStep, WithoutABoundTheOthersHaveTheirTurn) {
    options.dual_rule = hc::DualRule::kOneScale;
    answer = [](ReducedRun &run, hc::Index) { no_bound(run); };
    const KernelResult r = solve();
    expect_the_others_first(r);
    EXPECT_EQ(r.reduced.joins_held, 1);
}

// Without x2 there is no other label. x1 is passed over, whether or not its release was read, and
// is asked once more after the second chance.
TEST_F(HeldAgainWithoutAStep, AloneItIsPassedOver) {
    options.dual_rule = hc::DualRule::kOneScale;
    answer = [](ReducedRun &run, hc::Index) { no_bound(run); };
    Phase::holds_back = [](hc::Index l) { return l != 0; };
    Phase::refuses_descent = [](bool) { return true; };
    Phase::on_change = [](hc::ObjectiveChange &c, hc::Index) { c.falls = false; };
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

// ---- a trial that is not finished --------------------------------------------------------------

// min x0^2 + x1^2 + x2^2 / 2 with x0 + x1 = 0, x1 basic: along x0 the curvature is 4. A solution of
// the trial is wrong also after its refinement, and the layer makes the factors of the same basis
// anew. That says nothing of x0: it is tried again, and joins. x2 begins as a temporary beside it.
TEST_F(LabelTrial, FreshFactorsAreNoRefusal) {
    const Qp q{{{1.0, 1.0, 0.0}}, {{0.0, 0.0}}, {kFree, kFree, kFree}};
    start.kind = StartKind::kWarm;
    start.x = {0.0, 0.0, 0.0};
    start.labels.state = {S::kSuperbasic, S::kBasic, S::kSuperbasic, S::kNonbasic};
    start.labels.side.assign(4, NonbasicSide::kLower);
    const std::vector<Point> h{{2.0, 0.0, 0.0}, {0.0, 2.0, 0.0}, {0.0, 0.0, 1.0}};
    const KernelResult plain = solve(q, h);
    EXPECT_EQ(tried, (Labels{0, 2}));
    // The direction of x0 has x1 = -1, and the trial begins with the same solve.
    int asked = 0; // for that direction
    int wrong = 0;
    Lu::on_solve = [&](Lu::Solve kind, std::span<double> out) {
        if (kind != Lu::Solve::kForward) {
            return;
        }
        asked += out[0] == -1.0 ? 1 : 0;
        if (asked >= 2 && wrong < 2) { // the solution and its refinement
            ++wrong;
            out[0] += 1e-3;
        }
    };
    const KernelResult r = solve(q, h);
    EXPECT_EQ(wrong, 2);
    EXPECT_EQ(tried, (Labels{0, 0, 2}));
    EXPECT_EQ(r.reduced.trials, 3);
    EXPECT_EQ(r.reduced.thaw_refused_bound, 0);
    EXPECT_EQ(r.reduced.thawed, 2);
    EXPECT_EQ(r.status, plain.status);
    EXPECT_EQ(r.x, plain.x);
    EXPECT_EQ(r.labels.state, plain.labels.state);
}

// The same at the minimizer along a line: x0 goes from 0 to 1, where the trial begins with the
// solve that its direction began with. Factors made anew say nothing of x0, and the gradient that
// they are read with is that of the new point. The second time it is as if there were no bound.
TEST_F(LabelTrial, FreshFactorsAtAMinimizer) {
    Qp q{{{1.0, 1.0}}, {{0.0, 0.0}}, {{0.0, 10.0}, kFree}};
    q.cost = {-4.0, 0.0};
    start.kind = StartKind::kWarm;
    start.x = {0.0, 0.0};
    start.labels.state = {S::kNonbasic, S::kBasic, S::kNonbasic};
    start.labels.side.assign(3, NonbasicSide::kLower);
    for (const int times : {0, 1, 2}) {
        SCOPED_TRACE(times);
        int wrong = 0;
        Lu::on_solve = [&](Lu::Solve kind, std::span<double> out) {
            // In each trial, all of them after the step, one solution and its refinement.
            const int trials = static_cast<int>(tried.size());
            if (kind == Lu::Solve::kForward && !events(trace, TraceKind::kStep).empty() &&
                trials < times && wrong < 2 * (trials + 1)) {
                ++wrong;
                out[0] += 1e-3;
            }
        };
        const KernelResult r = solve(q, {{2.0, 0.0}, {0.0, 2.0}});
        EXPECT_EQ(r.status, KernelStatus::kOptimal) << to_string(r.reason);
        EXPECT_EQ(r.x, (Point{1.0, -1.0}));
        EXPECT_EQ(wrong, 2 * times);
        EXPECT_EQ(r.reduced.trials, times == 0 ? 1 : 2);
        EXPECT_EQ(r.reduced.joined, times < 2 ? 1 : 0);
        EXPECT_EQ(r.reduced.joins_held, times < 2 ? 0 : 1);
    }
}

// A solve of the trial that is not finite with any factorization ends the trial and not the solve.
// x0 is not said to be wrong: it stays held, x2 joins, and before the end x0 is asked once more.
TEST_F(LabelTrial, ASolveThatFailsEndsTheTrialOnly) {
    const Qp q{{{1.0, 1.0, 0.0}}, {{0.0, 0.0}}, {kFree, kFree, kFree}};
    start.kind = StartKind::kWarm;
    start.x = {0.0, 0.0, 0.0};
    start.labels.state = {S::kSuperbasic, S::kBasic, S::kSuperbasic, S::kNonbasic};
    start.labels.side.assign(4, NonbasicSide::kLower);
    int asked = 0; // for the direction of x0, with which its trial begins too
    Lu::on_solve = [&](Lu::Solve kind, std::span<double> out) {
        asked += kind == Lu::Solve::kForward && out[0] == -1.0 ? 1 : 0;
        if (asked >= 2 && tried.empty()) {
            out[0] = std::numeric_limits<double>::quiet_NaN();
        }
    };
    const KernelResult r = solve(q, {{2.0, 0.0, 0.0}, {0.0, 2.0, 0.0}, {0.0, 0.0, 1.0}});
    EXPECT_EQ(r.status, KernelStatus::kOptimal) << to_string(r.reason);
    EXPECT_EQ(r.x, (Point{0.0, 0.0, 0.0}));
    EXPECT_EQ(tried, (Labels{0, 2, 0}));
    EXPECT_EQ(r.reduced.trials_failed, 1);
    EXPECT_EQ(r.reduced.thaw_last_asked, 1); // not by the next choice
    EXPECT_EQ(r.reduced.thaw_refused_bound, 0);
    EXPECT_EQ(r.reduced.thawed, 2);
}

// At the minimizer along its line x0 is held, as if its trial had no bound.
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

} // namespace

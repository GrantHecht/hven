// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// THE MULTIPLIER STOP OF THE ELASTIC LADDER (detail/sqp/globalization/elastic.h,
// LeastViolationTest; on with SqpSolverImpl::use_active_set_kernel): a ladder
// ends at the first rung whose linearized violation its multipliers prove least, and at no other.

#include <cmath>
#include <limits>
#include <optional>
#include <stdexcept>
#include <vector>

#include <gtest/gtest.h>

#include <hven/detail/model/problem_access.h>
#include <hven/detail/sqp/sqp_solver_impl.h>
#include <hven/sqp/sqp_solver_types.h>

#include "support/sqp_walk.h"

using namespace hven;
using namespace hven::detail;

namespace {

using hven::test_support::with_sqp_walk;

constexpr double kInf = std::numeric_limits<double>::infinity();

struct Rows {
    std::vector<std::vector<double>> a;
    std::vector<double> b;
};

SpMatRM sparse(const std::vector<std::vector<double>> &a, Index cols) {
    SpMatRM m(static_cast<Index>(a.size()), cols);
    for (Index i = 0; i < m.rows(); ++i) {
        for (Index j = 0; j < cols; ++j) {
            const double v = a[static_cast<std::size_t>(i)][static_cast<std::size_t>(j)];
            if (v != 0.0) {
                m.insert(i, j) = v;
            }
        }
    }
    m.makeCompressed();
    return m;
}

Vec vec(const std::vector<double> &v) {
    return Eigen::Map<const Vec>(v.data(), static_cast<Index>(v.size()));
}

// min g'x + 1/2 x' diag(h) x  s.t.  eq.a x = eq.b, le.a x <= le.b, lower <= x <= upper
QpProblem make_qp(const std::vector<double> &h, const std::vector<double> &g, const Rows &eq,
                  const Rows &le, const std::vector<double> &lower,
                  const std::vector<double> &upper) {
    const Index n = static_cast<Index>(g.size());
    QpProblem qp;
    qp.H = SpMatRM(n, n);
    for (Index i = 0; i < n; ++i) {
        if (h[static_cast<std::size_t>(i)] != 0.0) {
            qp.H.insert(i, i) = h[static_cast<std::size_t>(i)];
        }
    }
    qp.H.makeCompressed();
    qp.g = vec(g);
    qp.Ae = sparse(eq.a, n);
    qp.be = vec(eq.b);
    qp.Ai = sparse(le.a, n);
    qp.bi = vec(le.b);
    qp.lower = vec(lower);
    qp.upper = vec(upper);
    return qp;
}

struct Ladder {
    ElasticLadderReport report;
    ElasticStopCounts counts;
};

Ladder climb(const QpProblem &qp, double window, const SqpOptions &opts = {}, bool stop = true,
             std::optional<double> approach_from = std::nullopt) {
    QpEngine engine(opts.qp, 0, linear::DensePolicy::kNever, QpExperimental{});
    SqpCounters counters;
    Ladder l;
    l.report = run_elastic_ladder(engine, qp, {nullptr, nullptr, approach_from}, window, opts,
                                  counters, std::nullopt, nullptr, nullptr, nullptr, kInf, -1,
                                  nullptr, nullptr, stop ? &l.counts : nullptr);
    return l;
}

// p <= -2 with |p| <= 1 and the objective -5000 p: the least violation is 1, at p = -1, and it
// takes a weight above 5000 to get there. Below it every rung ends at p = 1.
QpProblem steep_qp() { return make_qp({0}, {-5000}, {}, {{{1}}, {-2}}, {-1}, {1}); }

TEST(ElasticMultiplierStop, ASteepObjectiveIsClimbedUntilTheViolationIsLeast) {
    const Ladder l = climb(steep_qp(), 10.0);
    ASSERT_EQ(l.report.qp_status, QpStatus::kOptimal);
    EXPECT_EQ(l.report.rungs_climbed, 2);
    EXPECT_DOUBLE_EQ(l.report.rho_final, 1e4);
    EXPECT_NEAR(l.report.slack_l1, 1.0, 1e-6);
    EXPECT_FALSE(l.report.closed);
    EXPECT_TRUE(l.report.weight_exhausted);
    EXPECT_EQ(l.counts.asked, 3);
    EXPECT_EQ(l.counts.exact, 1) << "the plain bound refuses the first two rungs by itself";
    EXPECT_EQ(l.counts.stops, 1);

    // Two equal rungs, on which the option elastic_ladder_early_exit stops, prove nothing. With
    // both on, the option still ends the ladder there and still counts as no proof.
    SqpOptions early;
    early.advanced.elastic_ladder_early_exit = true;
    const Ladder both = climb(steep_qp(), 10.0, early);
    EXPECT_EQ(both.report.rungs_climbed, 1);
    EXPECT_GT(both.report.slack_l1, 1.5);
    EXPECT_FALSE(both.report.weight_exhausted);
    EXPECT_EQ(both.counts.stops, 0);
}

TEST(ElasticMultiplierStop, WithoutItTheLadderClimbsToTheCap) {
    const Ladder l = climb(steep_qp(), 10.0, {}, /*stop=*/false);
    EXPECT_EQ(l.report.rungs_climbed, 6);
    EXPECT_DOUBLE_EQ(l.report.rho_final, kElasticRhoMax);
    EXPECT_NEAR(l.report.slack_l1, 1.0, 1e-6);
}

// p + 1e-14 x <= -2 with |p| <= 1 and x free. The row can be met, at x = -1e14. Its price on x is
// 1e-12 at the first rung: small, and all there is to say that 1 is not the least violation.
QpProblem tiny_price_qp() {
    return make_qp({0, 1}, {0, 0}, {}, {{{1, 1e-14}}, {-2}}, {-1, -kInf}, {1, kInf});
}

TEST(ElasticMultiplierStop, ASmallPriceOnAnAbsentSideIsNoProof) {
    const Ladder l = climb(tiny_price_qp(), kInf);
    ASSERT_EQ(l.report.qp_status, QpStatus::kOptimal);
    EXPECT_DOUBLE_EQ(l.report.rho_final, kElasticRhoMax);
    EXPECT_EQ(l.counts.asked, 7);
    EXPECT_EQ(l.counts.stops, 0);
}

TEST(ElasticMultiplierStop, ASmallPriceIsPaidWhereTheRadiusGivesASide) {
    const Ladder l = climb(tiny_price_qp(), 10.0);
    ASSERT_EQ(l.report.qp_status, QpStatus::kOptimal);
    EXPECT_EQ(l.report.rungs_climbed, 0);
    EXPECT_NEAR(l.report.slack_l1, 1.0, 1e-6);
    EXPECT_TRUE(l.report.weight_exhausted);
}

// p = 2 and p = -2 without an objective: every p in the box has the violation 4, and the rungs may
// end at different ones. The stop reads the violation and not the point.
TEST(ElasticMultiplierStop, AFlatObjectiveStopsAtTheFirstRung) {
    const Ladder l = climb(make_qp({0}, {0}, {{{1}, {1}}, {2, -2}}, {}, {-1}, {1}), 10.0);
    ASSERT_EQ(l.report.qp_status, QpStatus::kOptimal);
    EXPECT_EQ(l.report.rungs_climbed, 0);
    EXPECT_NEAR(l.report.slack_l1, 4.0, 1e-6);
    EXPECT_TRUE(l.report.weight_exhausted);
}

// A violation of 5e-9 that the next weight closes, under a tolerance of 1e-10. An e that is not
// tied to the tolerance, 1e-8 say, would call it least.
TEST(ElasticMultiplierStop, WhatCountsAsLeastFollowsTheCallersTolerance) {
    SqpOptions opts;
    opts.common.feasibility_tol = 1e-10;
    opts.qp.feasibility_tol = 1e-12;
    opts.qp.optimality_tol = 1e-12;
    const Ladder l = climb(make_qp({0}, {-120}, {}, {{{1}}, {-5e-9}}, {-5e-9}, {1}), 10.0, opts);
    ASSERT_EQ(l.report.qp_status, QpStatus::kOptimal);
    EXPECT_TRUE(l.report.closed);
    EXPECT_DOUBLE_EQ(l.report.rho_final, 1e3);
    EXPECT_FALSE(l.report.weight_exhausted);
}

// p + q <= -2 - 0.96e-6 with the objective -500 q: q is at its upper side, 9e-8 above -1, below the
// weight 500 and at -1 above it, and the violation is 1.05e-6 and then 0.96e-6. The first is least
// to within e, but the second closes the relaxation.
TEST(ElasticMultiplierStop, ARelaxationThatTheNextWeightClosesIsNotTakenAway) {
    const Ladder l = climb(
        make_qp({0, 0}, {0, -500}, {}, {{{1, 1}}, {-2 - 0.96e-6}}, {-1, -1}, {1, -1 + 0.09e-6}),
        10.0);
    ASSERT_EQ(l.report.qp_status, QpStatus::kOptimal);
    EXPECT_TRUE(l.report.closed);
    EXPECT_DOUBLE_EQ(l.report.rho_final, 1e3);
    EXPECT_EQ(l.counts.stops, 0);
}

// The steep ladder with a second row, p <= 1e12, which no step comes near. The rounding of that
// row, 7e-4, says nothing of the violation.
TEST(ElasticMultiplierStop, ARowWithRoomDoesNotHideTheLeastViolation) {
    const Ladder l = climb(make_qp({0}, {-5000}, {}, {{{1}, {1}}, {-2, 1e12}}, {-1}, {1}), 10.0);
    ASSERT_EQ(l.report.qp_status, QpStatus::kOptimal);
    EXPECT_EQ(l.report.rungs_climbed, 2);
    EXPECT_EQ(l.counts.stops, 1);
}

// p <= -2 and p + x <= 1 with the objective -50 x: the multiplier of the second row pays for the
// objective, so (lambda, rho) proves too little at every weight. The change from one rung to the
// next has nothing of the objective in it.
TEST(ElasticMultiplierStop, TheChangeOfTheMultipliersProvesWhatTheyDoNot) {
    const Ladder l =
        climb(make_qp({0, 0}, {0, -50}, {}, {{{1, 0}, {1, 1}}, {-2, 1}}, {-1, 0}, {1, 10}), 100.0);
    ASSERT_EQ(l.report.qp_status, QpStatus::kOptimal);
    EXPECT_EQ(l.report.rungs_climbed, 1);
    EXPECT_NEAR(l.report.slack_l1, 1.0, 1e-6);
    EXPECT_TRUE(l.report.weight_exhausted);
}

// Rows of size 1e9 whose data carry rounding: e grows with the violation, or it would lie below
// what the violation is known to.
TEST(ElasticMultiplierStop, LargeRowsAreJudgedRelativeToTheirViolation) {
    const Ladder l =
        climb(make_qp({1, 1}, {0.3, 0.1}, {}, {{{1e9 / 3, 1e9 / 7}}, {-2e9 / 3}}, {-1, -1}, {1, 1}),
              10.0);
    ASSERT_EQ(l.report.qp_status, QpStatus::kOptimal);
    EXPECT_EQ(l.report.rungs_climbed, 0);
    EXPECT_NEAR(l.report.slack_l1, 4e9 / 21, 1.0);
    EXPECT_TRUE(l.report.weight_exhausted);
}

// min 1/2 p^2  s.t.  6e-7 p <= -0.3, |p| <= 0.1: the violation can fall by 6e-8. The first rung
// lowers it by 4e-11. What is left of the fall is less than 1e-7, a tenth of the tolerance, to
// which the stop proves a violation least. Where a step must approach the row the margin is 3e-8,
// the fall that makes it a step, and the ladder climbs to the weight that finds it; elsewhere it
// stops at once.
TEST(ElasticMultiplierStop, TheMarginIsSmallerWhereAStepMustApproach) {
    const QpProblem qp = make_qp({1}, {0}, {}, {{{6e-7}}, {-0.3}}, {-kInf}, {kInf});
    const Ladder any = climb(qp, 0.1);
    ASSERT_EQ(any.report.qp_status, QpStatus::kOptimal);
    EXPECT_EQ(any.report.rungs_climbed, 0);
    EXPECT_EQ(any.counts.stops, 1);
    EXPECT_TRUE(any.report.weight_exhausted);
    EXPECT_FALSE(any.report.reduced);
    const Ladder approach = climb(qp, 0.1, {}, true, 0.3);
    ASSERT_EQ(approach.report.qp_status, QpStatus::kOptimal);
    EXPECT_GT(approach.report.rungs_climbed, 0);
    EXPECT_TRUE(approach.report.reduced);
    EXPECT_TRUE(approach.report.usable);
}

TEST(ElasticMultiplierStop, ALadderThatClosesIsNotAsked) {
    const Ladder l = climb(make_qp({1}, {0}, {{{1}}, {5}}, {}, {-1e6}, {1e6}), 10.0);
    ASSERT_EQ(l.report.qp_status, QpStatus::kOptimal);
    EXPECT_TRUE(l.report.closed);
    EXPECT_EQ(l.counts.asked, 0);
    EXPECT_FALSE(l.report.weight_exhausted);
}

// The test by itself, on p <= -2 with |p| <= 1: the least violation is 1 for steps that meet the
// row and the box exactly, and less for steps that may miss both.
TEST(ElasticLeastViolation, TheMarginCoversStepsThatMissTheirRowsAndTheirBox) {
    const double tol = 1e-3;
    const ElasticQp e = build_elastic_subproblem(steep_qp(), 10.0, 1.0, 1e-6);
    const Vec none(0);
    const Vec one = Vec::Constant(1, 1.0);
    const double row = 1.0 + e.slack_scale(0); // the size of the row, its slack included
    LeastViolationTest with(e, tol);
    LeastViolationTest without(e, 0.0);
    // The box gives tol; the slack's box, tol * scale at the price 0, gives nothing.
    const double least = 1.0 - tol - tol * row;
    EXPECT_TRUE(without.proves_above(none, one, 1.0, 1.0 - 1e-9));
    EXPECT_FALSE(without.proves_above(none, one, 1.0, 1.0));
    EXPECT_FALSE(with.proves_above(none, one, 1.0, 1.0 - 1e-9));
    EXPECT_FALSE(with.proves_above(none, one, 1.0, least + 1e-9));
    EXPECT_TRUE(with.proves_above(none, one, 1.0, least - 1e-9));
    // The plain bound is the same number.
    EXPECT_NEAR(with.plain_gap(none, one, 1.0, 0.0), least, 1e-12);
}

// A rung outside its box, or off its rows by more than the margin covers, is not a step of the
// statement, whatever its multipliers prove.
TEST(ElasticLeastViolation, ARungThatIsNoStepProvesNothing) {
    const ElasticQp e = build_elastic_subproblem(steep_qp(), 10.0, 1.0, 1e-6);
    LeastViolationTest test(e, 1e-9);
    const Vec none(0);
    const Vec one = Vec::Constant(1, 1.0);
    const auto proves = [&](double p, double s) {
        ElasticStopCounts counts;
        const bool yes = test.proves_least(Vec{{p, s / e.slack_scale(0)}}, none, one, 1.0, none,
                                           none, 0.0, 1e-6, counts);
        EXPECT_EQ(counts.asked, 1);
        EXPECT_EQ(counts.stops, yes ? 1 : 0);
        return yes;
    };
    EXPECT_TRUE(proves(-1.0, 1.0));
    EXPECT_FALSE(proves(-1.01, 0.99)) << "outside the box, on its row";
    EXPECT_FALSE(proves(-1.0, 0.99)) << "in the box, off its row";
    // What the row is missed by within the tolerance is part of the violation.
    EXPECT_NEAR(test.violation_above(Vec{{-1.0, (1.0 - 1e-9) / e.slack_scale(0)}}).value(), 1.0,
                1e-12);
}

// After a rung without a useful fall the margin is at most ElasticQp::useful_fall, 1e-6 min(1, r)
// h: here h = 0.3 and r = 0.1, so 3e-8. A tenth of the tolerance, 1e-7, and 1e-6 h are both more
// than the 6e-8 by which the row c p <= -0.3 can still come closer, and with either the rung at p =
// 0 would pass for the least one, and the ladder would end without the step to p = -0.1.
TEST(ElasticLeastViolation, TheMarginHidesNoUsefulFall) {
    const Vec none(0);
    const Vec one = Vec::Constant(1, 1.0);
    const auto proves = [&](double c, double p) {
        const ElasticQp e = build_elastic_subproblem(
            make_qp({0}, {0}, {}, {{{c}}, {-0.3}}, {-kInf}, {kInf}), 0.1, 1.0, 1e-9);
        EXPECT_EQ(e.ns, 1);
        EXPECT_NEAR(e.useful_fall, 3e-8, 1e-20);
        ElasticStopCounts counts;
        return LeastViolationTest(e, 1e-9).proves_least(Vec{{p, 0.3 + c * p}}, none, one, 1.0, none,
                                                        none, 0.0, 1e-6, counts);
    };
    EXPECT_FALSE(proves(6e-7, 0.0)) << "a useful fall is left";
    EXPECT_TRUE(proves(6e-7, -0.1)) << "the step that makes it is the least one";
    EXPECT_TRUE(proves(1e-7, 0.0)) << "what is left, 1e-8, is not useful";
}

// The fall of the rung is read as the ladder reads it, with what the rung misses its own rows by:
// h = 0.3 and r = 1e-3, so a fall is useful above 3e-10. The slack alone falls by 5e-10, and the
// row is missed by 1e-9. That is no useful fall, and the margin must not hide the 5e-8 that are
// left.
TEST(ElasticLeastViolation, TheMarginReadsTheRowsOfTheRungToo) {
    const Vec none(0);
    const Vec one = Vec::Constant(1, 1.0);
    const ElasticQp e = build_elastic_subproblem(
        make_qp({0}, {0}, {}, {{{5e-5}}, {-0.3}}, {-kInf}, {kInf}), 1e-3, 1.0, 1e-9);
    const Vec rung{{1e-5, 0.3 - 5e-10}};
    LeastViolationTest test(e, 1e-9);
    ASSERT_TRUE(test.violation_above(rung).has_value());
    EXPECT_NEAR(*test.violation_above(rung), 0.3 + 5e-10, 1e-14);
    ElasticStopCounts counts;
    EXPECT_FALSE(test.proves_least(rung, none, one, 1.0, none, none, 0.0, 1e-6, counts));
}

// A slack below 0 by less than the tolerance is in the box, and the ladder counts its size: the
// stop's number is never below the ladder's.
TEST(ElasticLeastViolation, ASlackBelowZeroCountsAsInTheLadder) {
    const ElasticQp e = build_elastic_subproblem(
        make_qp({0}, {0}, {}, {{{1}}, {-0.3}}, {-kInf}, {kInf}), 1.0, 1.0, 1e-9);
    const Vec rung{{-0.3 - 5e-10, -5e-10 / e.slack_scale(0)}};
    const std::optional<double> v = LeastViolationTest(e, 1e-9).violation_above(rung);
    ASSERT_TRUE(v.has_value());
    EXPECT_GE(*v, e.slack_violations(rung).lpNorm<1>());
}

// The violation is rounded up. A row that is met with equality can be missed by its rounding, and
// an equality is missed on either side; an inequality with more room than that is not missed.
TEST(ElasticLeastViolation, TheRoundingOfARowThatCouldBeMissedIsCounted) {
    const auto above = [](const Rows &eq, const Rows &le, double p) {
        const ElasticQp e =
            build_elastic_subproblem(make_qp({0}, {0}, eq, le, {-10}, {10}), 10.0, 1.0, 1e-6);
        EXPECT_EQ(e.ns, 0);
        return LeastViolationTest(e, 1e-3).violation_above(Vec::Constant(1, p)).value();
    };
    const double third = 1.0 / 3.0;
    EXPECT_GT(above({}, {{{third}}, {1.0}}, 3.0), 0.0);
    EXPECT_EQ(above({}, {{{third}}, {1.0}}, 2.0), 0.0);
    EXPECT_GE(above({{{1.0}}, {0.0}}, {}, -1e-4), 1e-4);
}

// The plain bound alone never stops. The prices of the three rows on the free x, 1 + 1e-20 - 1,
// are 0 in doubles and 1e-20 exactly, and x has no lower side to pay that with.
TEST(ElasticLeastViolation, TheExactProofDecides) {
    const QpProblem qp = make_qp({0, 0}, {0, 0}, {}, {{{1, 1}, {1, 1e-20}, {1, -1}}, {-2, -2, -2}},
                                 {-1, -kInf}, {1, kInf});
    const ElasticQp e = build_elastic_subproblem(qp, kInf, 1.0, 1e-6);
    ASSERT_EQ(e.ns, 3);
    LeastViolationTest test(e, 1e-9);
    Vec x(5);
    x << -1.0, 0.0, 1.0 / e.slack_scale(0), 1.0 / e.slack_scale(1), 1.0 / e.slack_scale(2);
    const Vec none(0);
    const Vec y = Vec::Ones(3);
    ElasticStopCounts counts;
    EXPECT_GT(test.plain_gap(none, y, 1.0, 2.9), 0.0);
    EXPECT_FALSE(test.proves_least(x, none, y, 1.0, none, none, 0.0, 1e-6, counts));
    EXPECT_EQ(counts.exact, 1);
    EXPECT_EQ(counts.stops, 0);
}

// The failed end widened to the rung: a missed equality and inequality move their slack into the
// basis and their row label to its side; a row missed the other way, a row without a slack, a
// variable at its side and a missed row whose label is not basic are as they were or superbasic.
TEST(ElasticWidenStart, WidenStartCarriesTheFailedLabelsAndFillsMissedSlacks) {
    const double kInf = std::numeric_limits<double>::infinity();
    const Rows eq{{{1, 0, 0, 0}, {0, 1, 0, 0}, {0, 0, 1, 0}}, {1, 1, 0}};
    const Rows le{{{0, 0, 0, 1}, {0, 0, 2, 1}}, {-1, -1}};
    const QpProblem q =
        make_qp({0, 0, 0, 0}, {0, 0, 0, 0}, eq, le, {0, -10, -10, -10}, {10, 10, 10, 10});
    const ElasticQp e = build_elastic_subproblem(q, kInf, 1.0, 1e-6);
    ASSERT_EQ(e.ns, 4);
    ASSERT_EQ(e.eq_slack[0], 4);
    ASSERT_EQ(e.eq_slack[1], 5);
    ASSERT_EQ(e.eq_slack[2], kNoSlack);
    ASSERT_EQ(e.ineq_slack[0], 6);
    ASSERT_EQ(e.ineq_slack[1], 7);

    kernel::KernelStart failed;
    failed.kind = kernel::StartKind::kWarm;
    failed.x = {0.0, 2.0, 1.0, 0.0};
    failed.labels.state.assign(9, kernel::LabelState::kBasic);
    failed.labels.side.assign(9, kernel::NonbasicSide::kLower);
    failed.labels.state[0] = kernel::LabelState::kNonbasic; // x0 at its lower side
    failed.labels.state[3] = kernel::LabelState::kSuperbasic;
    failed.labels.state[6] = kernel::LabelState::kSuperbasic; // E2, no slack
    failed.labels.state[8] = kernel::LabelState::kSuperbasic; // I1, not basic
    failed.labels.state[5] = kernel::LabelState::kBasic;      // E1, missed the other way
    failed.labels.state[7] = kernel::LabelState::kBasic;      // I0

    const kernel::KernelStart start = widen_start(e, q, failed, 1e-9);
    ASSERT_EQ(start.kind, kernel::StartKind::kWarm);
    ASSERT_EQ(start.x.size(), 8U);
    ASSERT_EQ(start.labels.state.size(), 13U);
    ASSERT_EQ(start.labels.side.size(), 13U);
    // Variables carry their failed labels, sides and point; x0 stays at its lower side.
    for (Index j = 0; j < 4; ++j) {
        const auto u = static_cast<std::size_t>(j);
        EXPECT_EQ(start.labels.state[u], failed.labels.state[u]);
        EXPECT_EQ(start.labels.side[u], failed.labels.side[u]);
        EXPECT_DOUBLE_EQ(start.x[u], failed.x[u]);
    }
    // E0: slack x4 = 1, slack basic, row label nonbasic at its lower side; row met exactly.
    EXPECT_DOUBLE_EQ(start.x[4], 1.0);
    EXPECT_EQ(start.labels.state[4], kernel::LabelState::kBasic);
    EXPECT_EQ(start.labels.state[8], kernel::LabelState::kNonbasic);
    EXPECT_EQ(start.labels.side[8], kernel::NonbasicSide::kLower);
    // E1: slack x5 = 0, not basic; row label unchanged.
    EXPECT_DOUBLE_EQ(start.x[5], 0.0);
    EXPECT_EQ(start.labels.state[5], kernel::LabelState::kNonbasic);
    EXPECT_EQ(start.labels.state[9], kernel::LabelState::kBasic);
    // E2 has no slack and is missed: nothing changed.
    EXPECT_EQ(e.eq_slack[2], kNoSlack);
    EXPECT_EQ(start.labels.state[10], kernel::LabelState::kSuperbasic);
    EXPECT_DOUBLE_EQ(start.x[2], 1.0);
    // I0: slack x6 = 1, slack basic, row label nonbasic at its upper side.
    EXPECT_DOUBLE_EQ(start.x[6], 1.0);
    EXPECT_EQ(start.labels.state[6], kernel::LabelState::kBasic);
    EXPECT_EQ(start.labels.state[11], kernel::LabelState::kNonbasic);
    EXPECT_EQ(start.labels.side[11], kernel::NonbasicSide::kUpper);
    // I1: missed, row label not basic: slack x7 = 3 and superbasic, row label unchanged.
    EXPECT_DOUBLE_EQ(start.x[7], 3.0);
    EXPECT_EQ(start.labels.state[7], kernel::LabelState::kSuperbasic);
    EXPECT_EQ(start.labels.state[12], kernel::LabelState::kSuperbasic);
    // E0, I0 and I1 are met exactly; E1, missed the other way, and E2, with no slack, are not.
    const Vec x = vec(start.x);
    const Vec eq_gap = e.qp.Ae * x - e.qp.be;
    EXPECT_NEAR(eq_gap(0), 0.0, 1e-12);
    EXPECT_NEAR(eq_gap(1), 1.0, 1e-12);
    EXPECT_NEAR(eq_gap(2), 1.0, 1e-12);
    const Vec row_gap = e.qp.Ai * x - e.qp.bi;
    EXPECT_LE(row_gap.maxCoeff(), 1e-12);
    EXPECT_NEAR(row_gap(0), 0.0, 1e-12);
    EXPECT_NEAR(row_gap(1), 0.0, 1e-12);

    // A failed end of another size gives an empty cold start.
    kernel::KernelStart short_end = failed;
    short_end.x.pop_back();
    const kernel::KernelStart empty = widen_start(e, q, short_end, 1e-9);
    EXPECT_EQ(empty.kind, kernel::StartKind::kCold);
    EXPECT_TRUE(empty.x.empty());
    EXPECT_TRUE(empty.labels.state.empty());
}

// Hock and Schittkowski, problem 19, from its start.
struct Hs19 : NlpModel {
    Index n() const override { return 2; }
    Index me() const override { return 0; }
    Index mi() const override { return 2; }
    double eval_f(const Vec &x) const override {
        return std::pow(x(0) - 10, 3) + std::pow(x(1) - 20, 3);
    }
    Vec eval_grad(const Vec &x) const override {
        return Vec{{3 * std::pow(x(0) - 10, 2), 3 * std::pow(x(1) - 20, 2)}};
    }
    Vec eval_ce(const Vec &) const override { return Vec(0); }
    Vec eval_ci(const Vec &x) const override {
        return Vec{{100 - std::pow(x(0) - 5, 2) - std::pow(x(1) - 5, 2),
                    std::pow(x(0) - 6, 2) + std::pow(x(1) - 5, 2) - 82.81}};
    }
    SpMatRM eval_hess(const Vec &x, double s, const Vec &, const Vec &l) const override {
        SpMatRM h(2, 2);
        h.insert(0, 0) = 6 * s * (x(0) - 10) - 2 * l(0) + 2 * l(1);
        h.insert(1, 1) = 6 * s * (x(1) - 20) - 2 * l(0) + 2 * l(1);
        h.makeCompressed();
        return h;
    }
    SpMatRM eval_jac_e(const Vec &) const override { return SpMatRM(0, 2); }
    SpMatRM eval_jac_i(const Vec &x) const override {
        SpMatRM j(2, 2);
        j.insert(0, 0) = -2 * (x(0) - 5);
        j.insert(0, 1) = -2 * (x(1) - 5);
        j.insert(1, 0) = 2 * (x(0) - 6);
        j.insert(1, 1) = 2 * (x(1) - 5);
        j.makeCompressed();
        return j;
    }
    const Vec &lower() const override {
        static const Vec l{{13.0, 0.0}};
        return l;
    }
    const Vec &upper() const override {
        static const Vec u{{100.0, 100.0}};
        return u;
    }
    Vec start_point() const override { return Vec{{20.1, 5.84}}; }
};

std::vector<SqpElasticLadderRow> ladders_of(const SqpResult &r) {
    std::vector<SqpElasticLadderRow> rows;
    for (const auto &row : r.history) {
        if (row.diagnostics.sqp && row.diagnostics.sqp->ladder) {
            rows.push_back(*row.diagnostics.sqp->ladder);
        }
    }
    return rows;
}

SqpOptions silent() {
    SqpOptions o;
    o.common.verbosity = Verbosity::kSilent;
    return o;
}

// The second ladder's violation falls between the weights 1e3 and 1e4: 37.07 at the first, where
// two rungs are equal, and 35.79 at the second.
TEST(ElasticMultiplierStop, AWholeSolveTakesTheStepOfTheLastRungThatHelps) {
    const Hs19 m;
    SqpSolver s(silent());
    SqpSolverImpl &impl = SqpSolverAccess::impl(s);
    impl.use_active_set_kernel(true);
    // Twice: the counts are of one solve.
    for (int i = 0; i < 2; ++i) {
        const SqpResult r = s.solve(problem_ref(m), m.start_point());
        ASSERT_EQ(r.status, SolveStatus::kOptimal);
        EXPECT_NEAR(r.f, -6961.8139, 1e-3);
        const std::vector<SqpElasticLadderRow> ladders = ladders_of(r);
        ASSERT_EQ(ladders.size(), 2U);
        EXPECT_EQ(ladders[0].rungs, 0);
        EXPECT_NEAR(ladders[0].slack_l1, 86.8256, 1e-3);
        EXPECT_EQ(ladders[1].rungs, 2);
        EXPECT_NEAR(ladders[1].slack_l1, 35.7856, 1e-3);
        EXPECT_EQ(impl.elastic_stop_counts().stops, 2);
    }
}

TEST(ElasticMultiplierStop, TheWalksLadderDoesNotHaveIt) {
    const Hs19 m;
    SqpSolver s(with_sqp_walk(silent()));
    const std::vector<SqpElasticLadderRow> ladders =
        ladders_of(s.solve(problem_ref(m), m.start_point()));
    ASSERT_EQ(ladders.size(), 2U);
    EXPECT_EQ(ladders[0].rungs, 6);
    EXPECT_EQ(ladders[1].rungs, 6);
    EXPECT_EQ(SqpSolverAccess::impl(s).elastic_stop_counts().asked, 0);
}

TEST(ElasticMultiplierStop, ASolveInFlightKeepsItsSwitch) {
    struct Meddling : Hs19 {
        SqpSolverImpl *solver = nullptr;
        double eval_f(const Vec &x) const override {
            EXPECT_THROW(solver->use_active_set_kernel(false), std::logic_error);
            return Hs19::eval_f(x);
        }
    } m;
    SqpSolver s(silent());
    m.solver = &SqpSolverAccess::impl(s);
    m.solver->use_active_set_kernel(true);
    (void)s.solve(problem_ref(m), m.start_point());
    EXPECT_EQ(m.solver->elastic_stop_counts().stops, 2);
}

// The ladder of the certified fallback is given the stop as well.
TEST(ElasticMultiplierStop, TheFallbacksLadderHasItToo) {
    IpqpInfeasibilityEvidence evidence;
    evidence.fired = true;
    evidence.dual_norm_start = 1.0;
    const SqpOptions opts;
    QpEngine engine(opts.qp, 0, linear::DensePolicy::kNever, QpExperimental{});
    SqpCounters counters;
    SqpMajorRow row;
    std::optional<ElasticLadderReport> report;
    SqpFallbackVerdictTraceEvent verdict;
    ElasticStopCounts counts;
    (void)certified_feasibility_fallback(engine, steep_qp(), NlpEval{}, nullptr, evidence, {}, opts,
                                         10.0, counters, row, report, verdict, nullptr, nullptr,
                                         nullptr, nullptr, nullptr, &counts);
    ASSERT_TRUE(report.has_value());
    EXPECT_EQ(report->rungs_climbed, 2);
    EXPECT_TRUE(report->weight_exhausted);
    EXPECT_EQ(counts.stops, 1);
}

} // namespace

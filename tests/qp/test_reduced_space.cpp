// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// Solves in which several superbasic labels move together, or may not: which labels join the
// factor, how a direction goes past a new side, and what is said of the end. Every path was worked
// out by hand before the first run; the numbers in the comments are exact.

#include <algorithm>
#include <cstddef>
#include <vector>

#include <gtest/gtest.h>

#include <hven/detail/qp/kernel/optimality_phase.h>
#include <hven/detail/qp/kernel/reduced_start.h>

#include "qp/support/basis_test_support.h"
#include "qp/support/exact_terminal.h"
#include "qp/support/kernel_test_support.h"

namespace {

using namespace hven::detail::kernel;
using hven::basis_test::Draw;
using hven::kernel_test::accepts;
using hven::kernel_test::events;
using hven::kernel_test::kInf;
using hven::kernel_test::Qp;
using S = LabelState;
using Report = hven::detail::cert::SecondOrder;
namespace hc = hven::detail::cert;
using Point = std::vector<double>;

struct Hessian {
    explicit Hessian(const std::vector<Point> &rows) {
        for (const Point &r : rows) {
            for (std::size_t k = 0; k < r.size(); ++k) {
                if (r[k] != 0.0) {
                    inner.push_back(static_cast<hc::Index>(k));
                    values.push_back(r[k]);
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
    Point values;
};

constexpr Qp::Sides kFree{-kInf, kInf};

class ReducedSpace : public ::testing::Test {
  protected:
    KernelResult solve(const Qp &q, const Hessian &h, const Point &x = {}) {
        KernelInput in = q.input();
        in.hessian = h.view();
        in.convex_declared = declared;
        KernelStart start;
        start.x = x;
        trace.clear();
        KernelOptions o = options;
        o.trace = [this](const TraceEvent &e) { trace.push_back(e); };
        KernelResult r = minimize(in, start, o);
        EXPECT_EQ(r.optimality.releases_unpaid, 0);
        EXPECT_TRUE(accepts(in, r.x));
        return r;
    }
    static void expect_end(const KernelResult &r, KernelStatus status, KernelReason reason,
                           Report report, const Point &x) {
        EXPECT_EQ(r.status, status);
        EXPECT_EQ(r.reason, reason) << to_string(r.reason);
        ASSERT_TRUE(r.finished.has_value());
        EXPECT_EQ(r.finished->report, report);
        ASSERT_EQ(r.x.size(), x.size());
        for (std::size_t k = 0; k < x.size(); ++k) {
            EXPECT_NEAR(r.x[k], x[k], 1e-13) << k;
        }
    }
    // The label at whose side each step of positive length ends, or -1, and its length.
    struct Step {
        Index label;
        double length;
    };
    void expect_steps(const std::vector<Step> &expected) const {
        const std::vector<TraceEvent> found = events(trace, TraceKind::kStep);
        ASSERT_EQ(found.size(), expected.size());
        for (std::size_t k = 0; k < found.size(); ++k) {
            EXPECT_EQ(found[k].label, expected[k].label) << "step " << k;
            EXPECT_NEAR(found[k].value, expected[k].length, 1e-13) << "step " << k;
        }
    }
    // An end kIndicated is one whose certificate was refused.
    KernelOptions options = [] {
        KernelOptions o;
        o.certify_second_order = true;
        return o;
    }();
    bool declared = false;
    std::vector<TraceEvent> trace;
};

// ---- a label that is held ----------------------------------------------------------------------

// H = 1 beside (1, 2; 2, 1), no cost, all free, and room for one label: x0. The curvature along x1
// and along x2 is 1, and each is conjugate to x0. Along (0, 1, -1) it is -2: 0 is no minimizer,
// although all tests of the point hold and the matrix of the factor is (1).
TEST_F(ReducedSpace, AHeldLabelForbidsAProof) {
    const Qp q{{}, {}, {kFree, kFree, kFree}};
    const Hessian h({{1.0, 0.0, 0.0}, {0.0, 1.0, 2.0}, {0.0, 2.0, 1.0}});
    options.superbasic_limit = 1;
    KernelResult r = solve(q, h);
    expect_end(r, KernelStatus::kInexact, KernelReason::kSecondOrderUnverified, Report::kUnverified,
               {0.0, 0.0, 0.0});
    EXPECT_TRUE(r.finished->caps.passed());
    EXPECT_EQ(r.labels.state, (std::vector<S>{S::kSuperbasic, S::kTemporary, S::kTemporary}));
    EXPECT_EQ(r.reduced.start_taken, 1);
    EXPECT_EQ(r.reduced.start_no_room, 2);
    EXPECT_EQ(r.reduced.limit_held, 2);
    EXPECT_EQ(r.reduced.judged_runs, 0);
    // With room for all x1 joins, and beside it the curvature along x2 is 1 - 4: a way down that
    // nothing ends.
    options.superbasic_limit = 3;
    r = solve(q, h);
    EXPECT_EQ(r.status, KernelStatus::kNumericalError);
    EXPECT_EQ(r.reason, KernelReason::kUnbounded) << to_string(r.reason);
    EXPECT_EQ(r.optimality.ray_exact, 1);
    // With (1, 1; 1, 1) it is 1 - 1, and every point of a line is a minimizer: none is strict.
    r = solve(q, Hessian({{1.0, 0.0, 0.0}, {0.0, 1.0, 1.0}, {0.0, 1.0, 1.0}}));
    expect_end(r, KernelStatus::kInexact, KernelReason::kSecondOrderUnverified, Report::kUnverified,
               {0.0, 0.0, 0.0});
    EXPECT_EQ(r.labels.state, (std::vector<S>{S::kSuperbasic, S::kSuperbasic, S::kTemporary}));
    EXPECT_EQ(r.reduced.limit_held, 0);
}

// min -x2 + x0^2 / 2 + small x1^2 / 2 + x2^2 / 2, x2 in [0, 1], from 0. A pivot of
// 2^-60 is judged beside its own entry, so that x1 is a label like the other, and x2 can be
// released.
TEST_F(ReducedSpace, ASmallCurvatureIsNotHeld) {
    Qp q{{}, {}, {kFree, kFree, {0.0, 1.0}}};
    q.cost = {0.0, 0.0, -1.0};
    const auto h = [](double small, double mixed) {
        return Hessian({{1.0, mixed, 0.0}, {mixed, small, 0.0}, {0.0, 0.0, 1.0}});
    };
    KernelResult r = solve(q, h(0x1p-60, 0.0));
    expect_end(r, KernelStatus::kOptimal, KernelReason::kNone, Report::kConvex, {0.0, 0.0, 1.0});
    EXPECT_EQ(r.labels.state[1], S::kSuperbasic);
    EXPECT_EQ(r.reduced.start_taken, 2);
    expect_steps({{2, 1.0}});
    // Not convex by its entries, and the multiplier of x2 at its bound is within the limit: it is
    // factorized with the two others. The pivot of x1 is below the error that is estimated for an
    // entry, 10 u (2 + 2^-30 + 2^-60).
    q.cost[2] = -1.0 - 4e-9;
    r = solve(q, h(0x1p-60, 0x1p-31));
    expect_end(r, KernelStatus::kInexact, KernelReason::kSecondOrderUnverified, Report::kUnverified,
               {0.0, 0.0, 1.0});
    EXPECT_EQ(r.finished->weakly_held, std::vector<hc::Index>{2});
    EXPECT_EQ(r.finished->evidence.joint_labels, 3);
    EXPECT_EQ(r.finished->evidence.joint_pivots, 2);
    EXPECT_TRUE(r.finished->caps.passed());
    EXPECT_EQ(r.labels.state[1], S::kSuperbasic);
    declared = true;
    r = solve(q, h(0x1p-60, 0x1p-31));
    expect_end(r, KernelStatus::kOptimal, KernelReason::kNone, Report::kDeclared, {0.0, 0.0, 1.0});
    declared = false;
    r = solve(q, h(0x1p-40, 0.0));
    expect_end(r, KernelStatus::kOptimal, KernelReason::kNone, Report::kConvex, {0.0, 0.0, 1.0});
    EXPECT_EQ(r.reduced.start_taken, 2);
}

// min 2^-61 x0^2 + x1^2 / 2 + x2^2 / 2 - 2 x1 - x2 with x1 in [0, 4] and x2 in [0, 2]. x0 is alone
// in the first factor. x1 joins at the minimizer along its line.
TEST_F(ReducedSpace, ALabelJoinsAtItsMinimizerBesideASmallCurvature) {
    Qp q{{}, {}, {kFree, {0.0, 4.0}, {0.0, 2.0}}};
    q.cost = {0.0, -2.0, -1.0};
    const KernelResult r =
        solve(q, Hessian({{0x1p-60, 0.0, 0.0}, {0.0, 1.0, 0.0}, {0.0, 0.0, 1.0}}));
    expect_end(r, KernelStatus::kOptimal, KernelReason::kNone, Report::kConvex, {0.0, 2.0, 1.0});
    EXPECT_EQ(r.reduced.joined, 2);
}

// A LIMITATION. min (3 x0 - x1)^2 / 2 - x0 - x1 with both >= 0 falls without limit along (1, 3).
// The matrix is singular, and rounding leaves its factor a second pivot that is not 0. So x goes
// far away, and the end claims nothing, but it does not say "unbounded" either. With a radius the
// problem has a minimizer, and it is found.
TEST_F(ReducedSpace, LimitationAConvexProblemWithoutAMinimizerIsNotCalledUnbounded) {
    Qp q{{}, {}, {{0.0, kInf}, {0.0, kInf}}};
    q.cost = {-1.0, -1.0};
    const Hessian h({{9.0, -3.0}, {-3.0, 1.0}});
    KernelResult r = solve(q, h);
    EXPECT_NE(r.status, KernelStatus::kOptimal);
    EXPECT_NE(r.status, KernelStatus::kInfeasible);
    EXPECT_NE(r.reason, KernelReason::kUnbounded);
    EXPECT_NE(r.reason, KernelReason::kUnboundedUncertified);
    KernelInput in = q.input();
    in.hessian = h.view();
    in.trust_radius = 1e4;
    r = minimize(in, KernelStart{}, options);
    EXPECT_EQ(r.status, KernelStatus::kOptimal) << to_string(r.reason);
    EXPECT_EQ(r.x[1], 1e4);
}

// ---- a label of the factor that reaches its bound ----------------------------------------------

// min 5/2 x0^2 + 2 x0 x1 + x1^2 / 2 - 3/2 x0 - x1, both in [0, 5]. At the end x0 is at its bound
// with the multiplier 1/2 and x1 = 1.
class ReducedSpaceOfTwo : public ReducedSpace {
  protected:
    ReducedSpaceOfTwo() { q.cost = {-1.5, -1.0}; }
    void expect_the_end(const KernelResult &r) {
        expect_end(r, KernelStatus::kOptimal, KernelReason::kNone, Report::kCertified, {0.0, 1.0});
        EXPECT_EQ(r.x[0], 0.0);
        EXPECT_NEAR(r.bound_multipliers[0], 0.5, 1e-13);
        EXPECT_EQ(r.labels.state, (std::vector<S>{S::kNonbasic, S::kSuperbasic}));
        EXPECT_EQ(r.reduced.judged_columns, 1);
    }
    Qp q{{}, {}, {{0.0, 5.0}, {0.0, 5.0}}};
    const Hessian h{{{5.0, 2.0}, {2.0, 1.0}}};
};

// x0 has the larger price, goes to 3/10 and joins. x1 moves along (-2/5, 1), with the slope -2/5
// and the curvature 1/5, until x0 is back at 0 after 3/4. The direction goes on past that side as
// (0, 1), without another release, for 1/4.
TEST_F(ReducedSpaceOfTwo, WhileAnotherLabelMoves) {
    const KernelResult r = solve(q, h);
    expect_the_end(r);
    expect_steps({{-1, 0.3}, {0, 0.75}, {-1, 0.25}});
    EXPECT_EQ(r.optimality.released, 2);
    EXPECT_EQ(r.reduced.joined, 2);
    EXPECT_EQ(r.reduced.carried_to_temporary, 0);
}

// Both are in the first factor. The Newton step from (1, 1) to (-1/2, 2) ends at 2/3 of its length,
// at (0, 5/3), and the next one belongs to x1 alone.
TEST_F(ReducedSpaceOfTwo, OnANewtonStep) {
    const KernelResult r = solve(q, h, {1.0, 1.0});
    expect_the_end(r);
    expect_steps({{0, 2.0 / 3.0}, {-1, 1.0}});
    EXPECT_EQ(r.optimality.released, 0);
    EXPECT_EQ(r.reduced.start_taken, 2);
    EXPECT_EQ(r.reduced.newton_directions, 2);
}

// ---- a slack among the superbasic labels -------------------------------------------------------

// min x0^2 + 3 x0 x1 + 5/2 x1^2 + x0 + 2 x1 with -10 <= x0 + x1 <= 10, from 0: the minimizer (1,
// -1) is far from both sides of the row. With x0 basic the directions of x1 and of the slack are
// (-1, 1) and (1, 0), and the reduced Hessian is (1, 1; 1, 2). The entries of H do not show that it
// is convex, so the report rests on both columns.
TEST_F(ReducedSpace, ASlackIsJudgedWithTheOthers) {
    Qp q{{{1.0, 1.0}}, {{-10.0, 10.0}}, {kFree, kFree}};
    q.cost = {1.0, 2.0};
    const Hessian h({{2.0, 3.0}, {3.0, 5.0}});
    KernelInput in = q.input();
    in.hessian = h.view();
    KernelStart start;
    start.kind = StartKind::kWarm;
    start.x = {0.0, 0.0};
    start.labels.state = {S::kBasic, S::kSuperbasic, S::kSuperbasic};
    start.labels.side.assign(3, NonbasicSide::kLower);
    const KernelResult r = minimize(in, start, options);
    expect_end(r, KernelStatus::kOptimal, KernelReason::kNone, Report::kCertified, {1.0, -1.0});
    EXPECT_EQ(r.labels.state, (std::vector<S>{S::kBasic, S::kSuperbasic, S::kSuperbasic}));
    EXPECT_EQ(r.reduced.judged_runs, 1);
    EXPECT_EQ(r.reduced.judged_columns, 2);
    EXPECT_EQ(r.finished->evidence.joint_pivots, 2);
    EXPECT_NEAR(r.row_multipliers.at(0), 0.0, 1e-13);
    EXPECT_EQ(hven::kernel_test::strict_defect(in, r), "");
}

// x0^2 / 2 + 16 x0 x1 + 257 x1^2 / 2 - 3 t / 4 x0 - 12 t x1 with t = 2^-20, the optimality
// tolerance, and room for one label: x0, whose multiplier is within the tolerance. That of x1 is
// beyond the limit of an end. x1 is released and moves along (-16, 1), where the slope is 0 and the
// curvature 1: 0 is the minimizer already. x1 has no place in the factor and goes back. The second
// time that is the end, and it stays released although it has not moved.
TEST_F(ReducedSpace, ALabelWithoutAPlaceStaysReleasedAtTheEnd) {
    constexpr double t = 0x1p-20;
    Qp q{{}, {}, {{-4.0, 4.0}, {0.0, 4.0}}};
    q.cost = {-0.75 * t, -12.0 * t};
    const Hessian h({{1.0, 16.0}, {16.0, 257.0}});
    KernelInput in = q.input();
    in.hessian = h.view();
    in.optimality_tolerance = t;
    KernelStart start;
    start.kind = StartKind::kWarm;
    start.x = {0.0, 0.0};
    start.labels.state = {S::kSuperbasic, S::kNonbasic};
    start.labels.side.assign(2, NonbasicSide::kLower);
    options.superbasic_limit = 1;
    const KernelResult r = minimize(in, start, options);
    EXPECT_EQ(r.status, KernelStatus::kSizeLimit);
    EXPECT_EQ(r.x, (Point{0.0, 0.0}));
    EXPECT_EQ(r.optimality.released, 2);
    EXPECT_EQ(r.optimality.releases_undone, 1); // the first time
    EXPECT_EQ(r.labels.state, (std::vector<S>{S::kSuperbasic, S::kSuperbasic}));
}

// ---- a label that the factor refuses -----------------------------------------------------------

// min S (x0 + x1)^2 / 2 + x1^2 / 2 - x1 with S = 2^48 and x1 in [0, 4]. Along (-1, 1) the curvature
// is 1, less than what the rounding of S + 1 can leave of a pivot: x1 does not join. It is held at
// its minimizer 1, where the objective is -1/2, and does not walk on to its side.
TEST_F(ReducedSpace, ARefusedLabelIsHeldAtItsMinimizer) {
    constexpr double big = 0x1p48;
    const auto run = [&](double first, double side, double second, double cost, double end) {
        Qp q{{}, {}, {kFree, {0.0, end}}};
        q.cost = {0.0, cost};
        return solve(q, Hessian({{first, side}, {side, second}}));
    };
    const KernelResult r = run(big, big, big + 1.0, -1.0, 4.0);
    expect_end(r, KernelStatus::kInexact, KernelReason::kSecondOrderUnverified, Report::kUnverified,
               {-1.0, 1.0});
    EXPECT_EQ(r.reduced.joined, 0);
    EXPECT_EQ(r.reduced.joins_held, 1);
    EXPECT_EQ(r.labels.state, (std::vector<S>{S::kSuperbasic, S::kTemporary}));
    // Each number off by itself. One unit in the last place of S is 1/16, and with four of them the
    // curvature is between 3/4 and 5/4. A gradient with terms of the size S is known to 1/16 only,
    // so that nothing is asked of the word at the end.
    Draw draw(20261228);
    for (const double size : {1e-15, 1e-12, 1e-9}) {
        for (int k = 0; k < 40; ++k) {
            SCOPED_TRACE(size);
            SCOPED_TRACE(k);
            const auto places = [&] { return 0x1p-4 * static_cast<double>(draw.below(3) - 1); };
            const auto off = [&] {
                return 1.0 + size * (static_cast<double>(draw.below(2001)) / 1000.0 - 1.0);
            };
            const KernelResult near = run(big + places(), big + places(), big + 1.0 + places(),
                                          -1.0 * off(), 4.0 * off());
            EXPECT_EQ(near.reduced.joined, 0);
            EXPECT_EQ(near.reduced.joins_held, 1);
            EXPECT_GT(near.x[1], 0.7);
            EXPECT_LT(near.x[1], 1.4);
        }
    }
}

// min x0^2 / 8 + 2^1023 x0: the step to the minimizer is not finite. The factor is started anew
// once in an iteration, and then the solve ends by itself.
TEST_F(ReducedSpace, ADirectionThatOverflowsEndsTheSolve) {
    Qp q{{}, {}, {kFree}};
    q.cost = {0x1p1023};
    const KernelResult r = solve(q, Hessian({{0.25}}));
    EXPECT_EQ(r.status, KernelStatus::kNumericalError);
    EXPECT_EQ(r.reason, KernelReason::kBasis) << to_string(r.reason);
    EXPECT_EQ(r.basis_reason, hven::detail::basis::BasisReason::kNonfiniteSolve);
    EXPECT_LE(r.iterations, 3);
    EXPECT_EQ(r.reduced.runs, 1);
}

// A whole factor whose Newton direction is not finite is not formed at once a second time.
TEST_F(ReducedSpace, AWholeFactorWithoutAFiniteDirectionIsNotFormedAtOnceAgain) {
    Qp q{{}, {}, {kFree}};
    q.cost = {0x1p1023};
    const KernelResult r = solve(q, Hessian({{0.25}}));
    EXPECT_EQ(r.status, KernelStatus::kNumericalError);
    EXPECT_EQ(r.reason, KernelReason::kBasis) << to_string(r.reason);
    EXPECT_EQ(r.reduced.runs, 1);
    EXPECT_EQ(r.reduced.starts, 1);
    EXPECT_EQ(r.reduced.starts_whole, 1);
    EXPECT_EQ(r.reduced.starts_whole_refused, 0);
}

// H = R'R with R unit upper triangular and -1 above its diagonal. Every pivot in the given order
// is 1, so the whole factor stands although its Newton direction is not finite.
TEST_F(ReducedSpace, ADirectionThatOverflowsIsAvoidedByThePivots) {
    const Index n = 600;
    const std::size_t un = static_cast<std::size_t>(n);
    const std::vector<Qp::Sides> box(un, {-1.0, 1.0});
    Qp q{{}, {}, box};
    q.cost.assign(un, -1.0);
    std::vector<Point> rows(un, Point(un, 0.0));
    for (std::size_t i = 0; i < un; ++i) {
        for (std::size_t j = i; j < un; ++j) {
            const double value = i == j ? static_cast<double>(i + 1) : static_cast<double>(i) - 1.0;
            rows[i][j] = value;
            rows[j][i] = value;
        }
    }
    const KernelResult r = solve(q, Hessian(rows));
    EXPECT_EQ(r.status, KernelStatus::kOptimal) << to_string(r.reason);
    EXPECT_EQ(r.reduced.starts_whole, 1);
    EXPECT_EQ(r.reduced.starts_whole_refused, 0);
    EXPECT_GE(r.reduced.runs, 1);
    ASSERT_EQ(r.x.size(), un);
    for (std::size_t i = 0; i < un; ++i) {
        SCOPED_TRACE(i);
        double gradient = -1.0;
        for (std::size_t j = 0; j < un; ++j) {
            gradient += rows[i][j] * r.x[j];
        }
        if (r.x[i] == -1.0) {
            EXPECT_GE(gradient, -1e-6);
        } else if (r.x[i] == 1.0) {
            EXPECT_LE(gradient, 1e-6);
        } else {
            EXPECT_NEAR(gradient, 0.0, 1e-6);
        }
    }
}

// ---- what is not asked for ---------------------------------------------------------------------

// Without curvature no label joins and nothing is formed.
TEST_F(ReducedSpace, ALinearProblemHasNoFactor) {
    Qp q{{{1.0, 1.0}}, {{-kInf, 3.0}}, {{0.0, 2.0}, {0.0, 2.0}}};
    q.cost = {-1.0, -2.0};
    const KernelResult r = solve(q, Hessian({{0.0, 0.0}, {0.0, 0.0}}), {0.5, 0.5});
    expect_end(r, KernelStatus::kOptimal, KernelReason::kNone, Report::kConvex, {1.0, 2.0});
    EXPECT_EQ(r.reduced.starts, 0);
    EXPECT_EQ(r.reduced.runs, 0);
}

// H = (1, 1; 1, 1): along (-1, 1) there is no curvature, and the slope is -1.
TEST_F(ReducedSpace, NoSideAndNoCurvatureAlongAConjugateDirection) {
    Qp q{{}, {}, {kFree, {0.0, kInf}}};
    q.cost = {0.0, -1.0};
    const KernelResult r = solve(q, Hessian({{1.0, 1.0}, {1.0, 1.0}}));
    EXPECT_EQ(r.status, KernelStatus::kNumericalError);
    EXPECT_EQ(r.reason, KernelReason::kUnbounded) << to_string(r.reason);
    EXPECT_EQ(r.optimality.ray_exact, 1);
    EXPECT_EQ(r.reduced.start_taken, 1);
}

// H is 2 on the first 100 diagonals and -1 on the last, cost -1 and all free: the first 100 are
// minimized at 1/2, and along x_100 the objective falls without end. The whole start is refused,
// the factor takes the first 100 labels, and the solve ends unbounded at that point.
TEST_F(ReducedSpace, ARefusedWholeStartIsCounted) {
    const Index n = 101;
    const std::size_t un = static_cast<std::size_t>(n);
    const std::vector<Qp::Sides> box(un, kFree);
    Qp q{{}, {}, box};
    q.cost.assign(un, -1.0);
    std::vector<Point> rows(un, Point(un, 0.0));
    for (Index j = 0; j < n; ++j) {
        rows[static_cast<std::size_t>(j)][static_cast<std::size_t>(j)] = j + 1 == n ? -1.0 : 2.0;
    }
    const KernelResult r = solve(q, Hessian(rows));
    EXPECT_EQ(r.status, KernelStatus::kNumericalError);
    EXPECT_EQ(r.reason, KernelReason::kUnbounded) << to_string(r.reason);
    ASSERT_EQ(r.x.size(), un);
    for (std::size_t j = 0; j + 1 < un; ++j) {
        EXPECT_NEAR(r.x[j], 0.5, 1e-13) << j;
    }
    EXPECT_EQ(r.x[un - 1], 0.0);
    EXPECT_EQ(r.labels.state, std::vector<S>(un, S::kSuperbasic));
    EXPECT_EQ(r.reduced.starts_whole, 0);
    EXPECT_EQ(r.reduced.starts_whole_refused, 1);
}

// H = (1/2, 1/4)'(1/2, 1/4), cost 2^1023 on the first free variable and 0 on the second: the
// whole Cholesky of the singular matrix is refused, the way by pivots takes the first label, and
// the overflowing Newton step forms that factor once more. The refusal is counted once.
TEST_F(ReducedSpace, AWholeStartIsNotTriedAgainAfterItsRefusal) {
    Qp q{{}, {}, {kFree, kFree}};
    q.cost = {0x1p1023, 0.0};
    const KernelResult r = solve(q, Hessian({{0.25, 0.125}, {0.125, 0.0625}}));
    EXPECT_EQ(r.status, KernelStatus::kNumericalError);
    EXPECT_EQ(r.reason, KernelReason::kBasis) << to_string(r.reason);
    EXPECT_EQ(r.reduced.runs, 1);
    EXPECT_EQ(r.reduced.starts, 1);
    EXPECT_EQ(r.reduced.starts_whole_refused, 1);
    EXPECT_EQ(r.reduced.starts_whole, 0);
}

// With 150 free directions and a positive definite reduced Hessian, the first factor is formed at
// once and its Newton step reaches the minimizer 1/2 on each.
TEST_F(ReducedSpace, APositiveDefiniteWholeStartIsUsed) {
    const Index n = 150;
    const std::size_t un = static_cast<std::size_t>(n);
    const std::vector<Qp::Sides> box(un, kFree);
    Qp q{{}, {}, box};
    q.cost.assign(un, -1.0);
    std::vector<Point> rows(un, Point(un, 0.0));
    for (std::size_t j = 0; j < un; ++j) {
        rows[j][j] = 2.0;
    }
    const KernelResult r = solve(q, Hessian(rows));
    EXPECT_EQ(r.status, KernelStatus::kOptimal);
    EXPECT_EQ(r.reason, KernelReason::kNone);
    ASSERT_EQ(r.x.size(), un);
    for (std::size_t j = 0; j < un; ++j) {
        EXPECT_NEAR(r.x[j], 0.5, 1e-9);
    }
    EXPECT_GE(r.reduced.starts_whole, 1);
    EXPECT_EQ(r.reduced.starts_whole_refused, 0);
}

// H = (2, 3, 0; 3, 2, 0; 0, 0, 2) and cost (0, 20, 0): the objective
// x0^2 + 3 x0 x1 + x1^2 + 20 x1 + x2^2 is indefinite in the first two, and its only local
// minimizer in [-10, 10]^3 is (10, -10, 0), where the gradient is (-10, 30, 0).
TEST_F(ReducedSpace, AnIndefiniteReducedHessianIsTriedAtOnceOnce) {
    Qp q{{}, {}, {{-10.0, 10.0}, {-10.0, 10.0}, {-10.0, 10.0}}};
    q.cost = {0.0, 20.0, 0.0};
    const KernelResult r = solve(q, Hessian({{2.0, 3.0, 0.0}, {3.0, 2.0, 0.0}, {0.0, 0.0, 2.0}}));
    EXPECT_EQ(r.status, KernelStatus::kOptimal);
    EXPECT_EQ(r.reason, KernelReason::kNone);
    EXPECT_EQ(r.reduced.starts_whole, 0);
    EXPECT_EQ(r.reduced.starts_whole_refused, 1);
    ASSERT_EQ(r.x.size(), 3U);
    EXPECT_EQ(r.x, (Point{10.0, -10.0, 0.0}));
    EXPECT_LE(2.0 * r.x[0] + 3.0 * r.x[1] + q.cost[0], 0.0);
    EXPECT_GE(3.0 * r.x[0] + 2.0 * r.x[1] + q.cost[1], 0.0);
    EXPECT_LE(2.0 * r.x[2] + q.cost[2], 0.0);
    EXPECT_GE(2.0 * r.x[2] + q.cost[2], 0.0);
}

} // namespace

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

#include "qp/support/exact_terminal.h"
#include "qp/support/kernel_test_support.h"

namespace {

using namespace hven::detail::kernel;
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
    KernelOptions options;
    bool declared = false;
    std::vector<TraceEvent> trace;
};

// ---- the error of the matrix -------------------------------------------------------------------

// x0 + x1 + x2 = 0 and x0 + (1 + d) x1 + x2 = 0 with x0 and x1 basic, d = 2^-30: x2 moves x0 alone.
// Along that direction the curvature is -G + 2 G + 1 - G = 1, G = 2^40, and the minimizer of -x2 is
// (-1, 0, 1). The bound of the matrix has G t^2, where t is an error of the solution divided by
// sigma, about d / 2. With the rounding of the sums alone t is about 2^-20 and nothing is left; the
// exact residual shows that the solution has no error.
TEST_F(ReducedSpace, AnErrorIsFormedAgainFromTheExactResidual) {
    const double g = 0x1p40;
    Qp q{{{1.0, 1.0, 1.0}, {1.0, 1.0 + 0x1p-30, 1.0}},
         {{0.0, 0.0}, {0.0, 0.0}},
         {kFree, kFree, kFree}};
    q.cost = {0.0, 0.0, -1.0};
    const Hessian h({{-g, 0.0, -g}, {0.0, 0.0, 0.0}, {-g, 0.0, 1.0 - g}});
    KernelInput in = q.input();
    in.hessian = h.view();
    KernelStart start;
    start.kind = StartKind::kWarm;
    start.x = {0.0, 0.0, 0.0};
    start.labels.state = {S::kBasic, S::kBasic, S::kSuperbasic, S::kNonbasic, S::kNonbasic};
    start.labels.side.assign(5, NonbasicSide::kLower);
    const KernelResult r = minimize(in, start, options);
    expect_end(r, KernelStatus::kOptimal, KernelReason::kNone, Report::kCertifiedStrict,
               {-1.0, 0.0, 1.0});
    EXPECT_EQ(r.reduced.error_hopeless, 0);
    EXPECT_EQ(r.reduced.error_exact, 1);
    EXPECT_EQ(r.reduced.error_exact_won, 1);
}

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
    // With room for all x1 joins, and beside it the curvature along x2 is 1 - 4.
    options.superbasic_limit = 3;
    r = solve(q, h);
    expect_end(r, KernelStatus::kInexact, KernelReason::kSecondOrderUnverified, Report::kUnverified,
               {0.0, 0.0, 0.0});
    EXPECT_EQ(r.labels.state, (std::vector<S>{S::kSuperbasic, S::kSuperbasic, S::kTemporary}));
    EXPECT_EQ(r.reduced.thawed, 0);
    EXPECT_EQ(r.reduced.limit_held, 0);
}

// min -x2 + x0^2 / 2 + small x1^2 / 2 + x2^2 / 2, x2 in [0, 1], from 0. The first choice reads the
// matrix as it is stored and leaves x1 out with 2^-60. In units that is a column like the other, so
// x1 joins, and x2 can be released.
TEST_F(ReducedSpace, ASmallCurvatureIsNotHeld) {
    Qp q{{}, {}, {kFree, kFree, {0.0, 1.0}}};
    q.cost = {0.0, 0.0, -1.0};
    const auto h = [](double small, double mixed) {
        return Hessian({{1.0, mixed, 0.0}, {mixed, small, 0.0}, {0.0, 0.0, 1.0}});
    };
    KernelResult r = solve(q, h(0x1p-60, 0.0));
    expect_end(r, KernelStatus::kOptimal, KernelReason::kNone, Report::kConvex, {0.0, 0.0, 1.0});
    EXPECT_EQ(r.labels.state[1], S::kSuperbasic);
    EXPECT_EQ(r.reduced.start_taken, 1);
    EXPECT_EQ(r.reduced.thawed, 1);
    EXPECT_EQ(r.reduced.thaw_refused_pivot, 0);
    EXPECT_EQ(r.reduced.stops_no_bound, 0);
    EXPECT_EQ(r.reduced.unit_columns, 1); // of x1, in the trial: H is convex by its entries
    EXPECT_EQ(r.reduced.unit_slacks, 0);
    EXPECT_EQ(r.reduced.unit_exponent_max, 30);
    EXPECT_EQ(r.reduced.unit_refused, 0);
    expect_steps({{2, 1.0}});
    // Not convex by its entries, and the multiplier of x2 is 0 at its bound.
    r = solve(q, h(0x1p-60, 0x1p-31));
    expect_end(r, KernelStatus::kInexact, KernelReason::kSecondOrderUnverified, Report::kIndicated,
               {0.0, 0.0, 1.0});
    EXPECT_TRUE(r.finished->caps.passed());
    EXPECT_EQ(r.labels.state[1], S::kSuperbasic);
    EXPECT_EQ(r.reduced.unit_columns, 2); // in the trial and in the judgement
    declared = true;
    r = solve(q, h(0x1p-60, 0x1p-31));
    expect_end(r, KernelStatus::kOptimal, KernelReason::kNone, Report::kDeclared, {0.0, 0.0, 1.0});
    declared = false;
    r = solve(q, h(0x1p-40, 0.0));
    expect_end(r, KernelStatus::kOptimal, KernelReason::kNone, Report::kConvex, {0.0, 0.0, 1.0});
    EXPECT_EQ(r.reduced.start_taken, 2);
    EXPECT_EQ(r.reduced.unit_columns, 1); // in the run for the bound
    EXPECT_EQ(r.reduced.unit_exponent_max, 20);
}

// min 2^-61 x0^2 + x1^2 / 2 + x2^2 / 2 - 2 x1 - x2 with x1 in [0, 4] and x2 in [0, 2]. x0 is alone
// in the first factor. x1 joins at the minimizer along its line, where no test asks whether a bound
// can follow. In units one does.
TEST_F(ReducedSpace, ALabelJoinsAtItsMinimizerBesideASmallCurvature) {
    Qp q{{}, {}, {kFree, {0.0, 4.0}, {0.0, 2.0}}};
    q.cost = {0.0, -2.0, -1.0};
    const KernelResult r =
        solve(q, Hessian({{0x1p-60, 0.0, 0.0}, {0.0, 1.0, 0.0}, {0.0, 0.0, 1.0}}));
    expect_end(r, KernelStatus::kOptimal, KernelReason::kNone, Report::kConvex, {0.0, 2.0, 1.0});
    EXPECT_EQ(r.reduced.stops_no_bound, 0);
    EXPECT_EQ(r.reduced.joined, 2);
    EXPECT_EQ(r.reduced.joined_bound_lost, 0);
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
        expect_end(r, KernelStatus::kOptimal, KernelReason::kNone, Report::kCertifiedStrict,
                   {0.0, 1.0});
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
    expect_end(r, KernelStatus::kOptimal, KernelReason::kNone, Report::kCertifiedStrict,
               {1.0, -1.0});
    EXPECT_EQ(r.labels.state, (std::vector<S>{S::kBasic, S::kSuperbasic, S::kSuperbasic}));
    EXPECT_EQ(r.reduced.judged_runs, 1);
    EXPECT_EQ(r.reduced.judged_columns, 2);
    EXPECT_NEAR(r.row_multipliers.at(0), 0.0, 1e-13);
    EXPECT_EQ(hven::kernel_test::strict_defect(in, r), "");
}

// x0^2 / 2 + 2 x0 x1 + 5 x1^2 / 2 - 6 t x0 - 12 t x1 with t = 2^-20, the optimality tolerance, and
// room for one label: x0, whose multiplier is within its tolerance. x1 is released and moves along
// (-2, 1), where the slope is 0 and the curvature 1: 0 is the minimizer already. x1 has no place in
// the factor, and the second time that is the end. It stays released although it has not moved.
TEST_F(ReducedSpace, ALabelWithoutAPlaceStaysReleasedAtTheEnd) {
    constexpr double t = 0x1p-20;
    Qp q{{}, {}, {{-4.0, 4.0}, {0.0, 4.0}}};
    q.cost = {-6.0 * t, -12.0 * t};
    const Hessian h({{1.0, 2.0}, {2.0, 5.0}});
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
    EXPECT_EQ(r.optimality.releases_undone, 0);
    EXPECT_EQ(r.labels.state, (std::vector<S>{S::kSuperbasic, S::kSuperbasic}));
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
    EXPECT_EQ(r.reduced.thaw_refused_pivot, 0);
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

} // namespace

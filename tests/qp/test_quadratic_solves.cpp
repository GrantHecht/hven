// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// Whole solves of small quadratic problems that end with superbasic labels. Every path and every
// end was worked out by hand before the first run; the numbers in the comments are exact. An end
// that is called optimal is checked in exact arithmetic besides.

#include <algorithm>
#include <cstddef>
#include <limits>
#include <optional>
#include <string>
#include <utility>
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
using hven::kernel_test::terminal_defect;
using S = LabelState;
using Report = hven::detail::cert::SecondOrder;
namespace hc = hven::detail::cert;
using Point = std::vector<double>;
using Labels = std::vector<Index>;

// H by rows, without its zeros.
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

void expect_near(const Point &found, const Point &expected, const char *what) {
    ASSERT_EQ(found.size(), expected.size()) << what;
    for (std::size_t k = 0; k < found.size(); ++k) {
        EXPECT_NEAR(found[k], expected[k], 1e-13) << what << ' ' << k;
    }
}

constexpr Qp::Sides kFree{-kInf, kInf};

// Whether the solve begins with the first factor of reduced_start.h.
// It changes nothing but the one length that asks for it here.
constexpr bool kFirstFactor = true;

class QuadraticSolves : public ::testing::Test {
  protected:
    KernelResult solve(const Qp &q, const Hessian &h, const KernelStart &start = {}) {
        KernelInput in = q.input();
        in.hessian = h.view();
        in.convex_declared = declared;
        trace.clear();
        KernelOptions o = options;
        o.trace = [this](const TraceEvent &e) { trace.push_back(e); };
        KernelResult r = minimize(in, start, o);
        EXPECT_EQ(r.optimality.releases_unpaid, 0);
        EXPECT_TRUE(accepts(in, r.x));
        if (r.status == KernelStatus::kOptimal) {
            EXPECT_EQ(terminal_defect(in, r), "");
        }
        return r;
    }
    // The labels that were let go, in order.
    void expect_released(const Labels &expected) const {
        Labels found;
        for (const TraceEvent &e : events(trace, TraceKind::kEnter)) {
            found.push_back(e.label);
        }
        EXPECT_EQ(found, expected);
    }
    // The label at whose side each step ends, or -1, and its length.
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
    static void expect_end(const KernelResult &r, KernelStatus status, KernelReason reason,
                           Report report, const Point &x, const Point &y, const Point &z) {
        EXPECT_EQ(r.status, status);
        EXPECT_EQ(r.reason, reason) << to_string(r.reason);
        ASSERT_TRUE(r.finished.has_value());
        EXPECT_EQ(r.finished->report, report);
        EXPECT_EQ(r.multiplier_state, MultiplierState::kTested);
        expect_near(r.x, x, "x");
        expect_near(r.row_multipliers, y, "y");
        expect_near(r.bound_multipliers, z, "z");
    }
    static void expect_optimal(const KernelResult &r, Report report, const Point &x, const Point &y,
                               const Point &z) {
        expect_end(r, KernelStatus::kOptimal, KernelReason::kNone, report, x, y, z);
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

KernelStart warm(const std::vector<S> &states, const Point &x) {
    KernelStart start;
    start.kind = StartKind::kWarm;
    start.x = x;
    start.labels.state = states;
    start.labels.side.assign(states.size(), NonbasicSide::kLower);
    return start;
}

const Hessian kCoupled{{{2.0, 1.0}, {1.0, 2.0}}}; // convex, but its entries do not show it

// ---- the limit of the factor -------------------------------------------------------------------

// min x0^2 + x0 x1 + x1^2 - 3 x0 - 3 x1 with x0 + x1 <= 4, from 0. x0 goes to 3/2. Then
// d = (-1/2, 1) with the slope -3/2 and the curvature 3/2 leads to (1, 1).
class QuadraticSolvesOfTwo : public QuadraticSolves {
  protected:
    Qp problem(double upper1) {
        Qp q{{{1.0, 1.0}}, {{-kInf, 4.0}}, {{0.0, 2.0}, {0.0, upper1}}};
        q.cost = {-3.0, -3.0};
        return q;
    }
};

TEST_F(QuadraticSolvesOfTwo, BothInTheFactor) {
    options.superbasic_limit = 2;
    const KernelResult r = solve(problem(2.0), kCoupled);
    ASSERT_NO_FATAL_FAILURE(expect_optimal(r, Report::kCertified, {1.0, 1.0}, {0.0}, {0.0, 0.0}));
    expect_released({0, 1});
    expect_steps({{-1, 1.5}, {-1, 1.0}});
    EXPECT_EQ(r.labels.state, (std::vector<S>{S::kSuperbasic, S::kSuperbasic, S::kBasic}));
}

// With room for one the same point is found, and x1 is held there: nothing is proved of it.
TEST_F(QuadraticSolvesOfTwo, RoomForOne) {
    options.superbasic_limit = 1;
    KernelResult r = solve(problem(2.0), kCoupled);
    ASSERT_NO_FATAL_FAILURE(expect_end(r, KernelStatus::kInexact,
                                       KernelReason::kSecondOrderUnverified, Report::kUnverified,
                                       {1.0, 1.0}, {0.0}, {0.0, 0.0}));
    expect_released({0, 1});
    expect_steps({{-1, 1.5}, {-1, 1.0}});
    EXPECT_EQ(r.finished->weakly_held, std::vector<Index>{1});
    declared = true;
    r = solve(problem(2.0), kCoupled);
    expect_optimal(r, Report::kDeclared, {1.0, 1.0}, {0.0}, {0.0, 0.0});
}

// A label that ends at its bound needs no room.
TEST_F(QuadraticSolvesOfTwo, RoomForOneIsEnoughForABound) {
    options.superbasic_limit = 1;
    const KernelResult r = solve(problem(0.5), kCoupled);
    expect_optimal(r, Report::kCertified, {1.25, 0.5}, {0.0}, {0.0, -0.75});
    expect_released({0, 1});
    expect_steps({{-1, 1.5}, {1, 0.5}});
    EXPECT_EQ(r.labels.state, (std::vector<S>{S::kSuperbasic, S::kNonbasic, S::kBasic}));
    EXPECT_EQ(r.labels.side[1], NonbasicSide::kUpper);
}

// min x'Hx / 2 - 4 (x0 + x1 + x2), H = 2 on the diagonal and 1 beside it, x in [0, 4]^3.
class QuadraticSolvesOfThree : public QuadraticSolves {
  protected:
    QuadraticSolvesOfThree() { q.cost = {-4.0, -4.0, -4.0}; }
    Qp q{{}, {}, {{0.0, 4.0}, {0.0, 4.0}, {0.0, 4.0}}};
    Hessian h{{{2.0, 1.0, 1.0}, {1.0, 2.0, 1.0}, {1.0, 1.0, 2.0}}};
};

// The third direction is (-1/3, -1/3, 1), with the curvature 4/3.
TEST_F(QuadraticSolvesOfThree, AllInTheFactor) {
    options.superbasic_limit = 3;
    const KernelResult r = solve(q, h);
    expect_optimal(r, Report::kCertified, {1.0, 1.0, 1.0}, {}, {0.0, 0.0, 0.0});
    expect_released({0, 1, 2});
    expect_steps({{-1, 2.0}, {-1, 4.0 / 3.0}, {-1, 1.0}});
    EXPECT_EQ(r.labels.state, std::vector<S>(3, S::kSuperbasic));
}

// With room for one: (2, 0, 0), then (4/3, 4/3, 0) and (8/9, 4/3, 8/9), where x1 and x2 are held.
// Now x1 has the multiplier 4/9, is let go again and gets to (28/27, 28/27, 8/9). It needs a column
// for the second time.
TEST_F(QuadraticSolvesOfThree, TheLimitEndsTheSolveTheSecondTime) {
    options.superbasic_limit = 1;
    const KernelResult r = solve(q, h);
    EXPECT_EQ(r.status, KernelStatus::kSizeLimit) << to_string(r.reason);
    expect_near(r.x, {28.0 / 27.0, 28.0 / 27.0, 8.0 / 9.0}, "x");
    expect_released({0, 1, 2, 1});
    expect_steps({{-1, 2.0}, {-1, 4.0 / 3.0}, {-1, 8.0 / 9.0}, {-1, 8.0 / 27.0}});
    EXPECT_EQ(r.row_multipliers, Point{});
    EXPECT_EQ(r.bound_multipliers, Point(3, 0.0));

    // The point and the labels are a warm start for a solve with more room.
    options.superbasic_limit = 3;
    KernelStart start;
    start.kind = StartKind::kWarm;
    start.x = r.x;
    start.labels = r.labels;
    const KernelResult more = solve(q, h, start);
    expect_optimal(more, Report::kCertified, {1.0, 1.0, 1.0}, {}, {0.0, 0.0, 0.0});
}

// ---- rows that stop a step with labels in the factor -------------------------------------------

// The same objective with x0 + x1 / 2 <= 3/4 and free variables. At the end x0 is in the basis and
// M = 3/2 for x1. The path depends on which labels the first factor takes: from 0 with both, half
// of a Newton step to (1/2, 1/2), then another to the end; label by label, 3/4 along x0, then 1.
TEST_F(QuadraticSolves, ARowStopsTheStepAndTakesALabelOfTheFactor) {
    Qp q{{{1.0, 0.5}}, {{-kInf, 0.75}}, {kFree, kFree}};
    q.cost = {-3.0, -3.0};
    const KernelResult r = solve(q, kCoupled);
    expect_optimal(r, Report::kCertified, {0.25, 1.0}, {-1.5}, {0.0, 0.0});
    EXPECT_EQ(r.labels.state, (std::vector<S>{S::kBasic, S::kSuperbasic, S::kNonbasic}));
    EXPECT_EQ(r.labels.side[2], NonbasicSide::kUpper);
}

// Labels 0 and 1 are in the factor at (1, 1, 0). x2 is let go and stopped twice on its way:
//   by x0 + x1 / 2 + x2 <= 7/4 after 1/4: x0 enters the basis, r = (1/2, 0, 0), d' = (-1, 0, 1);
//   by x1 + x2 <= 21/16 after 1/16: x1 enters. The factor was lost by the first exchange and is
//   made anew before the second, M = 3/2: r = (-1/3, 2/3, 0), d'' = (-1/2, -1, 1).
// The slope along d'' is -1/4 and the curvature 11/2.
TEST_F(QuadraticSolves, TwoRowsStopTheSameDirection) {
    options.price_rule = PriceRule::kLargestPrice;
    Qp q{{{1.0, 0.5, 1.0}, {0.0, 1.0, 1.0}},
         {{-kInf, 1.75}, {-kInf, 1.3125}},
         {{0.0, 10.0}, {0.0, 10.0}, {0.0, 10.0}}};
    q.cost = {-3.0, -3.0, -1.0};
    const Hessian h({{2.0, 1.0, 0.0}, {1.0, 2.0, 0.0}, {0.0, 0.0, 2.0}});
    const KernelResult r = solve(q, h);
    expect_optimal(r, Report::kCertified, {161.0 / 176.0, 21.0 / 22.0, 63.0 / 176.0},
                   {-19.0 / 88.0, -3.0 / 44.0}, {0.0, 0.0, 0.0});
    expect_released({0, 1, 2});
    expect_steps({{-1, 1.5}, {-1, 1.0}, {3, 0.25}, {4, 0.0625}, {-1, 1.0 / 22.0}});
    EXPECT_EQ(r.labels.state,
              (std::vector<S>{S::kBasic, S::kBasic, S::kSuperbasic, S::kNonbasic, S::kNonbasic}));
}

// With the first row alone the line along d' ends at (7/8, 1, 3/8). Then x3 is let go. Its
// direction has to be conjugate to a factor that the exchange has cost: M = diag(3/2, 4) for x1 and
// x2, d = (1/3, -2/3, 0, 1) with the slope -1/2 and the curvature 4/3. Along x3 alone the curvature
// is 2, and x1 would have to be corrected afterwards.
TEST_F(QuadraticSolves, AReleaseAfterTheFactorWasLost) {
    options.price_rule = PriceRule::kLargestPrice;
    Qp q{{{1.0, 0.5, 1.0, 0.0}},
         {{-kInf, 1.75}},
         {{0.0, 10.0}, {0.0, 10.0}, {0.0, 10.0}, {0.0, 10.0}}};
    q.cost = {-3.0, -3.0, -1.0, -1.5};
    const Hessian h(
        {{2.0, 1.0, 0.0, 0.0}, {1.0, 2.0, 0.0, 1.0}, {0.0, 0.0, 2.0, 0.0}, {0.0, 1.0, 0.0, 2.0}});
    const KernelResult r = solve(q, h);
    expect_optimal(r, Report::kCertified, {1.0, 0.75, 0.375, 0.375}, {-0.25}, {0.0, 0.0, 0.0, 0.0});
    expect_released({0, 1, 2, 3});
    expect_steps({{-1, 1.5}, {-1, 1.0}, {4, 0.25}, {-1, 0.125}, {-1, 0.375}});
    EXPECT_EQ(r.labels.state, (std::vector<S>{S::kBasic, S::kSuperbasic, S::kSuperbasic,
                                              S::kSuperbasic, S::kNonbasic}));
}

// ---- an equality row and one superbasic label --------------------------------------------------

// min x0^2 / 2 + x0 x1 / 2 + x1^2 / 2 with x0 + x1 = 2, and the same without the mixed term. The
// first step or the start puts one of the two at 2; from there it is one step of length 1.
TEST_F(QuadraticSolves, AnEqualityRow) {
    Qp q{{{1.0, 1.0}}, {{2.0, 2.0}}, {kFree, kFree}};
    const Hessian mixed({{1.0, 0.5}, {0.5, 1.0}});
    KernelResult r = solve(q, mixed);
    expect_optimal(r, Report::kCertified, {1.0, 1.0}, {1.5}, {0.0, 0.0});
    expect_steps({{-1, 1.0}});
    EXPECT_EQ(r.counters.exit_answer_discarded, 0);
    EXPECT_EQ(std::count(r.labels.state.begin(), r.labels.state.end(), S::kSuperbasic), 1);
    declared = true;
    r = solve(q, mixed);
    expect_optimal(r, Report::kDeclared, {1.0, 1.0}, {1.5}, {0.0, 0.0});
    declared = false;
    r = solve(q, Hessian({{1.0, 0.0}, {0.0, 1.0}}));
    expect_optimal(r, Report::kConvex, {1.0, 1.0}, {1.0}, {0.0, 0.0});
    expect_steps({{-1, 1.0}});
}

// ---- two local minimizers, with a superbasic label ---------------------------------------------

// min p0 / 4 + p1 - p0^2 / 2 + p0 p2 / 2 + p2^2 / 2 with p0 + p1 = 0 and p0 in [-1, 1]. Without p1
// and p2 it is -3/4 p0 - 5/8 p0^2: strict local minimizers at -1 with 1/8 and at 1 with -11/8, and
// p2 = -p0 / 2.
class QuadraticSolvesWithTwoEnds : public QuadraticSolves {
  protected:
    QuadraticSolvesWithTwoEnds() { q.cost = {0.25, 1.0, 0.0}; }
    static void expect(const KernelResult &r, bool worse) {
        const double p = worse ? -1.0 : 1.0;
        expect_optimal(r, Report::kCertified, {p, -p, -0.5 * p}, {1.0},
                       {worse ? 0.5 : -2.0, 0.0, 0.0});
        ASSERT_TRUE(r.finished.has_value());
        const hc::TerminalCaps &caps = r.finished->caps;
        EXPECT_NEAR(caps.objective.lo, worse ? 0.125 : -1.375, 1e-13);
        EXPECT_NEAR(caps.objective.hi, worse ? 0.125 : -1.375, 1e-13);
        EXPECT_NEAR(caps.curvature.lo, -1.25, 1e-13);
        EXPECT_NEAR(caps.curvature.hi, -1.25, 1e-13);
        EXPECT_EQ(r.labels.state,
                  (std::vector<S>{S::kNonbasic, S::kBasic, S::kSuperbasic, S::kNonbasic}));
    }
    Qp q{{{1.0, 1.0, 0.0}}, {{0.0, 0.0}}, {{-1.0, 1.0}, kFree, kFree}};
    Hessian h{{{-1.0, 0.0, 0.5}, {0.0, 0.0, 0.0}, {0.5, 0.0, 1.0}}};
    const std::vector<S> labels{S::kNonbasic, S::kBasic, S::kSuperbasic, S::kNonbasic};
};

TEST_F(QuadraticSolvesWithTwoEnds, AWarmStartKeepsTheWorseOne) {
    expect(solve(q, h, warm(labels, {-1.0, 1.0, 0.5})), true);
    expect_steps({}); // p2 has nothing to gain, and only joins the factor
    expect(solve(q, h, warm(labels, {-1.0, 1.0, 0.0})), true);
    // p2 is 1/2 away, with the multiplier -1/2 and the curvature 1. If it is let go it moves with
    // the entry 1, so by the length 1/2; if it is in the factor from the beginning, the step is
    // that of the Newton direction, whose entry is 1/2, with the length 1.
    expect_steps({{-1, kFirstFactor ? 1.0 : 0.5}});
}

// p2 joins the factor first. Then p1 pulls p0 to 1 with d = (1, -1, -1/2), curvature -5/4.
TEST_F(QuadraticSolvesWithTwoEnds, AStartAtZeroFindsTheBetterOne) {
    expect(solve(q, h), false);
    expect_steps({{0, 1.0}});
}

TEST_F(QuadraticSolvesWithTwoEnds, ASeedOfWorkingSidesKeepsTheWorseOne) {
    KernelStart start =
        warm({S::kNonbasic, S::kSuperbasic, S::kSuperbasic, S::kNonbasic}, {0.0, 0.0, 0.0});
    start.kind = StartKind::kSeeded;
    const KernelResult r = solve(q, h, start);
    EXPECT_EQ(r.status, KernelStatus::kOptimal) << to_string(r.reason);
    expect_near(r.x, {-1.0, 1.0, 0.5}, "x");
    ASSERT_TRUE(r.finished.has_value());
    EXPECT_EQ(r.finished->report, Report::kCertified);
}

// ---- the order of the labels at the finished point ---------------------------------------------

// x0 and x1 are free to move and nearly dependent: H over them is (5/4, 20; 20, 320) but for a
// few times 2^-20 and less, and beside x1 the curvature 1.8e-13 of x0 is left. That is 1.5e-13 of
// its own entry, enough for the test of a pivot, but less than the error that is estimated for it
// from the size of H. Taken first x0 has its whole entry, and x1 beside it keeps 4.7e-11. So the
// largest of equal parts must not come first there; the first in order does, and here it is x0.
TEST_F(QuadraticSolves, TheSmallOneOfTwoNearlyDependentLabelsComesFirstAtTheEnd) {
    options.certify_second_order = false;
    Qp q{{}, {}, {kFree, {-kInf, 1.25}, {-0.75, 0.25}}};
    q.cost = {-19.999996662141257, -320.00016021728879, -328.00000762939453};
    const Hessian h({{1.2499995231630692, 20.000005722044079, 19.999996185302734},
                     {20.000005722044079, 320.00030517585401, 320.00015258789062},
                     {19.999996185302734, 320.00015258789062, 320.0}});
    KernelStart start;
    start.kind = StartKind::kWarm;
    start.x = {-16.0, -0.25, 0.25};
    start.labels.state = {S::kSuperbasic, S::kSuperbasic, S::kNonbasic};
    start.labels.side = {NonbasicSide::kLower, NonbasicSide::kLower, NonbasicSide::kUpper};
    const KernelResult r = solve(q, h, start);
    EXPECT_EQ(r.status, KernelStatus::kOptimal) << to_string(r.reason);
    ASSERT_TRUE(r.finished.has_value());
    EXPECT_EQ(r.finished->report, Report::kIndicated);
    EXPECT_EQ(r.finished->evidence.joint_pivots, 2);
}

// ---- a reduced Hessian that cannot be certified ------------------------------------------------

Hessian diagonal(const Point &d) {
    std::vector<Point> rows(d.size(), Point(d.size(), 0.0));
    for (std::size_t k = 0; k < d.size(); ++k) {
        rows[k][k] = d[k];
    }
    return Hessian(rows);
}

// x0 and x1 have nothing to gain at 0. However small the curvature of x1 is, it joins x0, because
// the matrix is certified in units that make both columns alike. x2 can be let go beside them.
TEST_F(QuadraticSolves, TheSizeOfACurvatureIsNoReasonToHoldALabel) {
    Qp q{{}, {}, {kFree, kFree, {0.0, 2.0}}};
    q.cost = {0.0, 0.0, -1.0};
    for (const double small : {0x1p-40, 0x1p-46, 0x1p-47, 0x1p-60, 0x1p-300, 0x1p60}) {
        SCOPED_TRACE(small);
        const KernelResult r = solve(q, diagonal({1.0, small, 1.0}));
        expect_optimal(r, Report::kConvex, {0.0, 0.0, 1.0}, {}, {0.0, 0.0, 0.0});
        expect_released({2});
        expect_steps({{-1, 1.0}});
        EXPECT_EQ(r.labels.state, (std::vector<S>{S::kSuperbasic, S::kSuperbasic, S::kSuperbasic}));
    }
}

// Two columns that are nearly equal: H = (1, 1; 1, 1 + e). Beside one of them e is left of the
// other. That has to be above 200 u, about 2^-45.4. Below it the label is held, and x2 can be let
// go all the same.
TEST_F(QuadraticSolves, APivotOnEachSideOfTheLimit) {
    declared = true;
    Qp q{{}, {}, {kFree, kFree, {0.0, 1.0}}};
    q.cost = {0.0, 0.0, -2.0};
    for (const auto &[left, held] : {std::pair{0x1p-44, 0}, std::pair{0x1p-47, 1}}) {
        SCOPED_TRACE(left);
        const KernelResult r =
            solve(q, Hessian({{1.0, 1.0, 0.0}, {1.0, 1.0 + left, 0.0}, {0.0, 0.0, 1.0}}));
        expect_optimal(r, Report::kDeclared, {0.0, 0.0, 1.0}, {}, {0.0, 0.0, -1.0});
        expect_released({2});
        expect_steps({{2, 1.0}});
        EXPECT_EQ(std::count(r.labels.state.begin(), r.labels.state.end(), S::kTemporary), held);
    }
}

// Now the small curvature comes first, and it keeps nothing out.
TEST_F(QuadraticSolves, ASmallCurvatureThatJoinsFirstKeepsNothingOut) {
    Qp q{{}, {}, {kFree, kFree, {0.0, 1.0}}};
    q.cost = {0.0, 0.0, -1.0};
    const KernelResult r = solve(q, diagonal({0x1p-60, 1.0, 1.0}));
    expect_optimal(r, Report::kConvex, {0.0, 0.0, 1.0}, {}, {0.0, 0.0, 0.0});
    expect_released({2});
    expect_steps({{2, 1.0}});
    EXPECT_EQ(r.labels.state, (std::vector<S>{S::kSuperbasic, S::kSuperbasic, S::kNonbasic}));
}

// There is room for x0 alone. Each of the other two has the curvature 1, but they are a saddle
// together: along (0, 1, -1) it is -2. The certificate for x0 says nothing about them.
TEST_F(QuadraticSolves, TwoLabelsOutsideTheFactorAreASaddle) {
    options.superbasic_limit = 1;
    const Qp q{{}, {}, {kFree, kFree, kFree}};
    const KernelResult r = solve(q, Hessian({{1.0, 0.0, 0.0}, {0.0, 1.0, 2.0}, {0.0, 2.0, 1.0}}));
    ASSERT_NO_FATAL_FAILURE(expect_end(r, KernelStatus::kInexact,
                                       KernelReason::kSecondOrderUnverified, Report::kUnverified,
                                       {0.0, 0.0, 0.0}, {}, {0.0, 0.0, 0.0}));
    expect_steps({});
    EXPECT_EQ(r.labels.state, (std::vector<S>{S::kSuperbasic, S::kTemporary, S::kTemporary}));
    EXPECT_EQ(r.finished->weakly_held, (std::vector<Index>{1, 2}));
}

// A label that has moved joins at the minimizer of its line, and no limit is asked for. Beside a
// curvature of 1 one of 2^-60 costs the certificate nothing.
TEST_F(QuadraticSolves, ALabelJoinsBesideASmallCurvature) {
    Qp q{{}, {}, {kFree, kFree, {0.0, 2.0}}};
    q.cost = {0.0, 0.0, -1.0};
    const KernelResult r = solve(q, diagonal({0x1p-60, 1.0, 1.0}));
    expect_optimal(r, Report::kConvex, {0.0, 0.0, 1.0}, {}, {0.0, 0.0, 0.0});
    expect_released({2});
    expect_steps({{-1, 1.0}});
}

// x1, the larger multiplier, is let go and joins x0 at x1 = 2. x2 can follow, to 1.
TEST_F(QuadraticSolves, BesideASmallCurvatureOneLabelMovesAfterTheOther) {
    Qp q{{}, {}, {kFree, {0.0, 4.0}, {0.0, 2.0}}};
    q.cost = {0.0, -2.0, -1.0};
    const KernelResult r = solve(q, diagonal({0x1p-60, 1.0, 1.0}));
    expect_optimal(r, Report::kConvex, {0.0, 2.0, 1.0}, {}, {0.0, 0.0, 0.0});
    expect_released({1, 2});
    expect_steps({{-1, 2.0}, {-1, 1.0}});
}

// The same where the two other labels are coupled:
// min 2^-61 x0^2 + x1^2 + x1 x2 + x2^2 - 3 x1 - 3 x2. x1 goes to 3/2, and then both along
// (0, -1/2, 1), where the slope is -3/2 and the curvature 3/2, to the minimum -3 at (0, 1, 1).
TEST_F(QuadraticSolves, BesideASmallCurvatureTwoCoupledLabelsMove) {
    declared = true;
    Qp q{{}, {}, {kFree, {0.0, 4.0}, {0.0, 4.0}}};
    q.cost = {0.0, -3.0, -3.0};
    const Hessian h({{0x1p-60, 0.0, 0.0}, {0.0, 2.0, 1.0}, {0.0, 1.0, 2.0}});
    const KernelResult r = solve(q, h);
    expect_optimal(r, Report::kDeclared, {0.0, 1.0, 1.0}, {}, {0.0, 0.0, 0.0});
    expect_released({1, 2});
    expect_steps({{-1, 1.5}, {-1, 1.0}});
}

// The small curvature is that of the label that moves: x1 goes to 2^-20 / 2^-60 = 2^40 and joins
// x0. The multiplier of x2 is given.
class QuadraticSolvesWithALongStep : public QuadraticSolves {
  protected:
    KernelResult solve_with(double curvature, double cost) {
        Qp q{{}, {}, {kFree, {0.0, kInf}, {0.0, 1.0}}};
        q.cost = {0.0, -0x1p-20, cost};
        return solve(q, diagonal({1.0, 0x1p-60, curvature}));
    }
};

TEST_F(QuadraticSolvesWithALongStep, AnotherLabelMovesAfterIt) {
    const KernelResult r = solve_with(1.0, -0x1p-21);
    expect_optimal(r, Report::kConvex, {0.0, 0x1p40, 0x1p-21}, {}, {0.0, 0.0, 0.0});
    expect_released({1, 2});
    expect_steps({{-1, 0x1p40}, {-1, 0x1p-21}});
}

// H is not convex, and x2 is at a strictly active side. The report is for both others: 1 beside
// 2^-60 is below the error that is estimated for an entry, 10 u (2 + 2^-60), and so there is none,
// though these two are exact.
TEST_F(QuadraticSolvesWithALongStep, TheReportIsAboutEverySuperbasicLabel) {
    const KernelResult r = solve_with(-1.0, 1.0);
    expect_end(r, KernelStatus::kInexact, KernelReason::kSecondOrderUnverified, Report::kUnverified,
               {0.0, 0x1p40, 0.0}, {}, {0.0, 0.0, 1.0});
    EXPECT_TRUE(r.finished->caps.passed());
    EXPECT_EQ(r.finished->evidence.joint_labels, 2);
    EXPECT_EQ(r.finished->evidence.joint_pivots, 1);
    expect_steps({{-1, 0x1p40}});
    EXPECT_EQ(r.labels.state, (std::vector<S>{S::kSuperbasic, S::kSuperbasic, S::kNonbasic}));
}

// `ones` free variables with the curvature 1, one with `small` after them, and one in [0, 1] with
// the curvature 1 and something to gain.
class QuadraticSolvesOfMany : public QuadraticSolves {
  protected:
    KernelResult solve_with(std::size_t ones, double small) {
        std::vector<Qp::Sides> box(ones + 1, kFree);
        box.push_back({0.0, 1.0});
        Qp q{{}, {}, box};
        q.cost.back() = -1.0;
        Point d(ones, 1.0);
        d.push_back(small);
        d.push_back(1.0);
        return solve(q, diagonal(d));
    }
    static Point last(std::size_t n, double v) {
        Point out(n, 0.0);
        out.back() = v;
        return out;
    }
};

// 2^-46 is above 100 u but not above 100 u times the sum of the others, 30. Beside its own entry it
// is a pivot like the other ones.
TEST_F(QuadraticSolvesOfMany, TheSumOfTheOthersKeepsNoLabelOut) {
    const KernelResult r = solve_with(30, 0x1p-46);
    expect_optimal(r, Report::kConvex, last(32, 1.0), {}, last(32, 0.0));
    expect_released({31});
    expect_steps({{31, 1.0}});
    EXPECT_EQ(r.reduced.start_taken, 31);
    EXPECT_EQ(r.labels.state[30], S::kSuperbasic);
}

TEST_F(QuadraticSolvesOfMany, OneSmallCurvatureBesideManyLabels) {
    const KernelResult r = solve_with(99, 10100.0 * 0x1p-53);
    expect_optimal(r, Report::kConvex, last(101, 1.0), {}, last(101, 0.0));
    EXPECT_EQ(r.reduced.start_taken, 100);
}

// H = (1, 1; 1, 1 + 2^-44) and 2^-30 for 15 labels more. The smallest eigenvalue of the matrix in
// units is 2^-45, less than the rounding error of a factorization of all 17 may be. Each label is
// judged by its own pivot, and all of them join.
TEST_F(QuadraticSolves, ManySmallCurvaturesBesideTwoEqualColumns) {
    declared = true;
    std::vector<Qp::Sides> box(17, kFree);
    box.push_back({0.0, 1.0});
    Qp q{{}, {}, box};
    q.cost.back() = -1.0;
    std::vector<Point> h(18, Point(18, 0.0));
    for (std::size_t k = 0; k < 18; ++k) {
        h[k][k] = k < 2 || k == 17 ? 1.0 : 0x1p-30;
    }
    h[0][1] = h[1][0] = 1.0;
    h[1][1] = 1.0 + 0x1p-44;
    const KernelResult r = solve(q, Hessian(h));
    Point x(18, 0.0);
    x.back() = 1.0;
    expect_optimal(r, Report::kDeclared, x, {}, Point(18, 0.0));
    expect_steps({{17, 1.0}});
    EXPECT_EQ(r.reduced.start_taken, 17);
}

} // namespace

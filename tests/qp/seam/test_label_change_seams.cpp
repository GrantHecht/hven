// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// What the loop has found for one set of superbasic labels must not be used for another: the bound
// of the curvature, the refusals, the direction. The paths are worked out by hand. The numbers are
// powers of two and small fractions, and the solves meet them without rounding, unless a test says
// otherwise. A side that no input reaches, a column that repairs have barred, comes in through
// OptimalityPhaseSeam.

#include <cstddef>
#include <span>
#include <vector>

#include <gtest/gtest.h>

#include <hven/detail/qp/kernel/optimality_phase.h>
#include <hven/detail/qp/kernel/optimality_phase_seam.h>

#include "qp/support/kernel_test_support.h"

namespace {

using namespace hven::detail::kernel;
using hven::kernel_test::events;
using hven::kernel_test::kInf;
using hven::kernel_test::Qp;
using Phase = hven::detail::testing::OptimalityPhaseSeam;
using Report = hven::detail::cert::SecondOrder;
using S = LabelState;
namespace hc = hven::detail::cert;
using Point = std::vector<double>;

constexpr Qp::Sides kFree{-kInf, kInf};

class LabelChange : public ::testing::Test {
  protected:
    void SetUp() override { Phase::reset(); }
    void TearDown() override { Phase::reset(); }
    // From 0, with these labels, each nonbasic one at its lower side.
    void begin(const std::vector<S> &states, std::size_t structurals) {
        start.kind = StartKind::kWarm;
        start.x.assign(structurals, 0.0);
        start.labels.state = states;
        start.labels.side.assign(states.size(), NonbasicSide::kLower);
    }
    // H dense, by rows.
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
        in.optimality_tolerance = tolerance;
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
        expect_point(r, x);
    }
    static void expect_point(const KernelResult &r, const Point &x) {
        ASSERT_EQ(r.x.size(), x.size());
        for (std::size_t k = 0; k < x.size(); ++k) {
            EXPECT_NEAR(r.x[k], x[k], 1e-13) << k;
        }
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
    KernelStart start;
    KernelOptions options;
    double tolerance = 1e-9;
    std::vector<TraceEvent> trace;
};

// ---- the bound of the curvature ----------------------------------------------------------------

// H over x0 and x1 is (1, 2; 2, 3 + 2^-51): along (1, -1) the curvature is 2^-51, and its error
// bound is larger. So with x1 basic in a row that holds x0 + x1, the matrix over x0 has a factor
// and no bound.
constexpr double kSmall = 0x1p-51;

// x2 = x0 + x1 >= -1, basic, and x0 in the factor: there the matrix over x0 is (1). x1 >= 0 has the
// cost -1 and moves along (-2, 1, -1), with the slope -1 and the curvature 4 - 8 + 3 + 2^-51 < 0,
// until x2 is at -1 after 1. x0 is barred, so x1 itself enters the basis, and the matrix over x0 is
// (2^-51) now. The term -2^10 x1 x3 gives x3 >= 0 the multiplier -2^10 there. That of x0 is 2: with
// an optimality tolerance of 2^-10 it is within the limit, and nothing moves x0. For that x0 has a
// large entry in the gradient: x4 = x0 is basic, and 2^12 x0 - 2^12 x4 changes nothing. To release
// x3 a bound is needed. That of the matrix before says nothing of this one, and the solve stops.
TEST_F(LabelChange, ABoundIsNotKeptForTheMatrixAfterAnExchange) {
    tolerance = 0x1p-10;
    Qp q{{{1.0, 1.0, -1.0, 0.0, 0.0}, {1.0, 0.0, 0.0, 0.0, -1.0}},
         {{0.0, 0.0}, {0.0, 0.0}},
         {kFree, {0.0, 10.0}, {-1.0, 10.0}, {0.0, 1.0}, kFree}};
    q.cost = {0x1p12, -1.0, 0.0, 0.0, -0x1p12};
    begin({S::kSuperbasic, S::kNonbasic, S::kBasic, S::kNonbasic, S::kBasic, S::kNonbasic,
           S::kNonbasic},
          5);
    Phase::on_entering = [](EnteringColumn &c) { c.allowed = c.allowed && c.label != 0; };
    const KernelResult r = solve(q, {{1.0, 2.0, 0.0, 0.0, 0.0},
                                     {2.0, 3.0 + kSmall, 0.0, -0x1p10, 0.0},
                                     {0.0, 0.0, 0.0, 0.0, 0.0},
                                     {0.0, -0x1p10, 0.0, 0.0, 0.0},
                                     {0.0, 0.0, 0.0, 0.0, 0.0}});
    expect_end(r, KernelStatus::kInexact, KernelReason::kStationarity, Report::kUnverified,
               {-2.0, 1.0, -1.0, 0.0, -2.0});
    expect_steps({{2, 1.0}});
    EXPECT_EQ(r.reduced.exchanges_carried, 1);
    EXPECT_EQ(r.optimality.released, 1); // and not x3
    EXPECT_EQ(r.reduced.stops_no_bound, 1);
    EXPECT_EQ(r.reduced.stops_no_factor, 0);
    EXPECT_EQ(r.labels.state, (std::vector<S>{S::kSuperbasic, S::kBasic, S::kNonbasic, S::kNonbasic,
                                              S::kBasic, S::kNonbasic, S::kNonbasic}));
}

// The other way round: a bound stands until another one takes its place. x0, x1 and x2 are in the
// factor, H has 16, 4 and 1 there, and x6 without curvature is held; that asks for the bound. x4 in
// [0, 1] moves with x0 along (1, 1), with the slope -32 and the curvature 17 - 16, until x3 = x0 is
// at 1/2. x0 takes its place in the basis: the factor is lost, and the bound over x1 and x2 stays
// what it was. x4 goes on to 1. To release x5 the matrix is formed again, and that run brings the
// factor and no bound. The one that is known is enough.
TEST_F(LabelChange, ABoundOutlivesARunWithoutOne) {
    Qp q{{{1.0, 0.0, 0.0, -1.0, 0.0, 0.0, 0.0}},
         {{0.0, 0.0}},
         {kFree, kFree, kFree, {-10.0, 0.5}, {0.0, 1.0}, {0.0, 0.5}, kFree}};
    q.cost = {0.0, 0.0, 0.0, 0.0, -32.0, -1.0, 0.0};
    begin({S::kSuperbasic, S::kSuperbasic, S::kSuperbasic, S::kBasic, S::kNonbasic, S::kNonbasic,
           S::kSuperbasic, S::kNonbasic},
          7);
    int runs = 0;
    Phase::without_bound = [&] { return ++runs > 1; };
    std::vector<Point> h(7, Point(7, 0.0));
    h[0][0] = 16.0;
    h[1][1] = 4.0;
    h[2][2] = 1.0;
    h[4][4] = 17.0;
    h[0][4] = h[4][0] = -16.0;
    h[5][5] = 1.0;
    const KernelResult r = solve(q, h);
    expect_point(r, {0.5, 0.0, 0.0, 0.5, 1.0, 0.5, 0.0});
    expect_steps({{3, 0.5}, {4, 0.5}, {5, 0.5}});
    EXPECT_EQ(runs, 2);
    EXPECT_EQ(r.reduced.runs_for_factor, 1);
    EXPECT_EQ(r.reduced.exchanges_reduced, 1);
    EXPECT_EQ(r.reduced.stops_no_bound, 0);
    EXPECT_TRUE(r.finished.has_value() && r.finished->caps.passed());
}

// The bound is one in the units of its labels, and these stay beside it when a label leaves. The
// solve is the one before, with H = 16, 4 and 1 or 4, 16 and 1: x0 is the first or the second label
// of the factor. It leaves by an exchange, or, without the row, because it is at its own side.
TEST_F(LabelChange, TheUnitsOfTheOthersStayWithTheBound) {
    struct Kept {
        std::vector<Index> labels;
        Point unit;
        double lambda;
    };
    for (const bool exchange : {false, true}) {
        for (const double own : {16.0, 4.0}) {
            SCOPED_TRACE(exchange);
            SCOPED_TRACE(own);
            const Qp::Sides side = exchange ? kFree : Qp::Sides{-10.0, 0.5};
            const Qp::Sides other = exchange ? Qp::Sides{-10.0, 0.5} : Qp::Sides{0.0, 0.0};
            const std::vector<Point> rows{{1.0, 0.0, 0.0, -1.0, 0.0, 0.0, 0.0}};
            Qp q{exchange ? rows : std::vector<Point>{},
                 exchange ? std::vector<Qp::Sides>{{0.0, 0.0}} : std::vector<Qp::Sides>{},
                 {side, kFree, kFree, other, {0.0, 1.0}, {0.0, 0.5}, kFree}};
            q.cost = {0.0, 0.0, 0.0, 0.0, -32.0, -1.0, 0.0};
            std::vector<S> states{
                S::kSuperbasic, S::kSuperbasic, S::kSuperbasic, exchange ? S::kBasic : S::kNonbasic,
                S::kNonbasic,   S::kNonbasic,   S::kSuperbasic};
            if (exchange) {
                states.push_back(S::kNonbasic);
            }
            begin(states, 7);
            std::vector<Point> h(7, Point(7, 0.0));
            h[0][0] = own;
            h[1][1] = 20.0 - own;
            h[2][2] = 1.0;
            h[4][4] = own + 1.0;
            h[0][4] = h[4][0] = -own;
            h[5][5] = 1.0;
            Phase::reset();
            int runs = 0;
            Phase::without_bound = [&] { return ++runs > 1; };
            std::vector<Kept> kept;
            Phase::on_bound = [&](const hc::ReducedFactor &factor, const hc::KeptBound &b,
                                  std::span<const Index>) {
                const std::span<const Index> labels = factor.labels();
                if (b.lambda.defined &&
                    (kept.empty() || kept.back().labels.size() != labels.size())) {
                    kept.push_back({{labels.begin(), labels.end()}, b.unit, b.lambda.value});
                }
            };
            const KernelResult r = solve(q, h);
            expect_steps({{exchange ? 3 : 0, 0.5}, {4, 0.5}, {5, 0.5}});
            EXPECT_EQ(r.reduced.stops_no_bound, 0);
            EXPECT_EQ(r.reduced.exchanges_reduced, exchange ? 1 : 0);
            ASSERT_GE(kept.size(), 2U);
            using Labels = std::vector<Index>;
            EXPECT_EQ(kept[0].labels, own > 4.0 ? (Labels{0, 1, 2}) : (Labels{1, 0, 2}));
            EXPECT_EQ(kept[0].unit, (Point{0.25, 0.5, 1.0}));
            EXPECT_EQ(kept[1].labels, (Labels{1, 2}));
            EXPECT_EQ(kept[1].unit, (Point{own > 4.0 ? 0.5 : 0.25, 1.0}));
            EXPECT_EQ(kept[1].lambda, kept[0].lambda);
        }
    }
}

// ---- a label that is held ----------------------------------------------------------------------

// x0 + x1 = 0 with x1 basic, and x2 with the curvature -1: only x0 is taken, and its matrix has no
// bound. x2 may not join whatever is known of that matrix, so this is no reason to stop.
TEST_F(LabelChange, WithoutCurvatureALabelIsPassedOverAlsoWithoutABound) {
    const Qp q{{{1.0, 1.0, 0.0}}, {{0.0, 0.0}}, {kFree, kFree, kFree}};
    begin({S::kSuperbasic, S::kBasic, S::kSuperbasic, S::kNonbasic}, 3);
    const KernelResult r = solve(q, {{1.0, 2.0, 0.0}, {2.0, 3.0 + kSmall, 0.0}, {0.0, 0.0, -1.0}});
    expect_end(r, KernelStatus::kInexact, KernelReason::kSecondOrderUnverified, Report::kUnverified,
               {0.0, 0.0, 0.0});
    EXPECT_EQ(r.reduced.start_taken, 1);
    EXPECT_EQ(r.reduced.runs, 1);
    EXPECT_EQ(r.reduced.stops_no_bound, 0);
    EXPECT_EQ(r.reduced.thaw_refused_pivot, 0);
    EXPECT_EQ(r.labels.state,
              (std::vector<S>{S::kSuperbasic, S::kBasic, S::kTemporary, S::kNonbasic}));
}

// H over x0 and x1 is (1, 2; 2, 1): x0 is taken, and conjugate to it x1 has the curvature -3 and is
// refused. x2 >= 0 with the cost -7/8 and the terms x0 x2 / 2 and x1 x2 / 2 moves along (-1/2, 0,
// 1), with the curvature 3/4, until x0 is at -1/4 after 1/2, and goes on alone for 1/2. Now the
// multiplier of x1 is -1/2 + 1/2 = 0 again, and conjugate to x2 its curvature is 1 - 1/4: it joins.
// The refusal was one beside x0. So it is with (1, 1; 1, 1 + 2^-47) and x1 x2 / 4, where the
// curvature 2^-47 is certified and too small.
TEST_F(LabelChange, ARefusalEndsWhenALabelLeavesTheFactor) {
    Qp q{{}, {}, {{-0.25, 10.0}, kFree, {0.0, 10.0}}};
    q.cost = {0.0, 0.0, -0.875};
    for (const bool certified : {false, true}) {
        SCOPED_TRACE(certified);
        Phase::holds_back = [](hc::Index l) { return l == 1; }; // the largest entry is its own
        const double mixed = certified ? 1.0 : 2.0;
        const double own = certified ? 1.0 + 0x1p-47 : 1.0;
        const double other = 0.25 * mixed;
        const KernelResult r =
            solve(q, {{1.0, mixed, 0.5}, {mixed, own, other}, {0.5, other, 1.0}});
        expect_end(r, KernelStatus::kOptimal, KernelReason::kNone, Report::kIndicated,
                   {-0.25, 0.0, 1.0});
        expect_steps({{0, 0.5}, {-1, 0.5}});
        EXPECT_EQ(r.optimality.held, 1); // at the start; once it has joined it has its place
        EXPECT_EQ(r.reduced.thawed, 1);
        EXPECT_EQ(r.reduced.thaw_refused_pivot, certified ? 1 : 0);
        EXPECT_EQ(r.reduced.thaw_from_memory, 0);
        EXPECT_EQ(r.reduced.thaw_last_asked, 0);
        EXPECT_EQ(r.iterations, 5); // the first phase, two steps, the joining, the end
        EXPECT_EQ(r.labels.state, (std::vector<S>{S::kNonbasic, S::kSuperbasic, S::kSuperbasic}));
    }
}

// min 2 x0^2 - x1^2 + x2^2 / 2 - 4 x0 with x1 = x0 + x2 <= 1 and x0 >= 0. With x1 basic the
// curvature along x2 is 1 - 2: x2 is held, and refused. x0 moves until x1 is at 1 after 1 and takes
// its place in the basis. No label was in the factor, before or after. With x0 basic the curvature
// along x2 is 1 + 4, and all multipliers but that of x1, -2, are 0: x2 joins.
TEST_F(LabelChange, ARefusalEndsWithAnExchange) {
    Qp q{{{1.0, -1.0, 1.0}}, {{0.0, 0.0}}, {{0.0, 10.0}, {-10.0, 1.0}, kFree}};
    q.cost = {-4.0, 0.0, 0.0};
    begin({S::kNonbasic, S::kBasic, S::kSuperbasic, S::kNonbasic}, 3);
    const KernelResult r = solve(q, {{4.0, 0.0, 0.0}, {0.0, -2.0, 0.0}, {0.0, 0.0, 1.0}});
    expect_end(r, KernelStatus::kOptimal, KernelReason::kNone, Report::kIndicated, {1.0, 1.0, 0.0});
    expect_steps({{1, 1.0}});
    EXPECT_EQ(r.reduced.start_taken, 0);
    EXPECT_EQ(r.optimality.held, 1);
    EXPECT_EQ(r.reduced.thawed, 1);
    EXPECT_EQ(r.reduced.thaw_refused_pivot, 0);
    EXPECT_EQ(r.labels.state,
              (std::vector<S>{S::kBasic, S::kNonbasic, S::kSuperbasic, S::kNonbasic}));
}

// min x0^2 + x1^2 / 2 - x1 with room for one label: x0. x1 reaches its minimizer and finds the
// factor full. Only the second time is that the end. It is the first time also for a label that was
// passed over before, and there is no second one: the multiplier of x1 is 0. A label is counted
// once, at the start or later.
TEST_F(LabelChange, ALabelPassedOverIsNotYetRefused) {
    options.superbasic_limit = 1;
    const std::vector<Point> h{{2.0, 0.0}, {0.0, 1.0}};
    for (const bool superbasic : {true, false}) {
        SCOPED_TRACE(superbasic);
        Qp q{{}, {}, {kFree, superbasic ? kFree : Qp::Sides{0.0, 4.0}}};
        q.cost = {0.0, -1.0};
        const KernelResult r = solve(q, h);
        expect_end(r, KernelStatus::kOptimal, KernelReason::kNone, Report::kConvex, {0.0, 1.0});
        expect_steps({{-1, 1.0}});
        EXPECT_EQ(r.reduced.start_no_room, superbasic ? 1 : 0);
        EXPECT_EQ(r.reduced.limit_passed, superbasic ? 0 : 1);
        EXPECT_EQ(r.reduced.limit_held, 1);
        EXPECT_EQ(r.labels.state, (std::vector<S>{S::kSuperbasic, S::kTemporary}));
    }
}

// ---- the direction past a side -----------------------------------------------------------------

// min x0^2 / 2 + x1^2 / 2 - 2 x1 with x2 = x0 / 4 + x1 <= 1, x0 in the factor. x1 takes x2 to 1.
// Its entry in the row of x2 is the larger one, 1 against 1/4, but x0 enters, and x1 goes on along
// (-4, 1, 0): with the slope -1 and the curvature 17, for 1/17.
TEST_F(LabelChange, ALabelOfTheFactorEntersBeforeTheReleasedOne) {
    Qp q{{{0.25, 1.0, -1.0}}, {{0.0, 0.0}}, {kFree, {0.0, 10.0}, {-10.0, 1.0}}};
    q.cost = {0.0, -2.0, 0.0};
    begin({S::kSuperbasic, S::kNonbasic, S::kBasic, S::kNonbasic}, 3);
    const KernelResult r = solve(q, {{1.0, 0.0, 0.0}, {0.0, 1.0, 0.0}, {0.0, 0.0, 0.0}});
    expect_end(r, KernelStatus::kOptimal, KernelReason::kNone, Report::kConvex,
               {-4.0 / 17.0, 18.0 / 17.0, 1.0});
    expect_steps({{2, 1.0}, {-1, 1.0 / 17.0}});
    EXPECT_EQ(r.reduced.exchanges_reduced, 1);
    EXPECT_EQ(r.reduced.exchanges_carried, 0);
    EXPECT_EQ(r.reduced.newton_directions, 0);
    EXPECT_EQ(r.labels.state,
              (std::vector<S>{S::kBasic, S::kSuperbasic, S::kNonbasic, S::kNonbasic}));
}

// x2 = e x0 + x1 <= 1 with e = 2^-33, and x3 in no row. H over x0 and x3 is (1, b; b, 2^-25) with b
// = 2^-13, and 1 for x1, whose cost is -2: x1 moves along (0, 1, 1, 0) until x2 is at 1 after 1. x0
// enters, since e is a sound pivot. The direction that takes x2 off its side is r = (2 e, 0, 2 e^2,
// -2^13 e): the rate of x2 is 2^-45 of the largest one, below the noise of 2^-43. So there is no
// way on past the side, and x1 is held where it is. Its old direction still moves x2. With b = 0
// the rate is e of the largest, and x1 goes on, along (-1 / e, 1, 0, 0). Two iterations are
// made: the first phase counts one, and that of the step is the one that decides.
TEST_F(LabelChange, ADirectionThatVanishesHoldsTheReleasedLabel) {
    options.max_iterations = 2;
    Qp q{{{0x1p-33, 1.0, -1.0, 0.0}}, {{0.0, 0.0}}, {kFree, {0.0, kInf}, {-10.0, 1.0}, kFree}};
    q.cost = {0.0, -2.0, 0.0, 0.0};
    begin({S::kSuperbasic, S::kNonbasic, S::kBasic, S::kSuperbasic, S::kNonbasic}, 4);
    for (const bool vanishes : {true, false}) {
        SCOPED_TRACE(vanishes);
        const double b = vanishes ? 0x1p-13 : 0.0;
        const KernelResult r = solve(q, {{1.0, 0.0, 0.0, b},
                                         {0.0, 1.0, 0.0, 0.0},
                                         {0.0, 0.0, 0.0, 0.0},
                                         {b, 0.0, 0.0, 0x1p-25}});
        EXPECT_EQ(r.status, KernelStatus::kIterationLimit);
        EXPECT_EQ(r.reason, KernelReason::kIterationCap) << to_string(r.reason);
        expect_point(r, {0.0, 1.0, 1.0, 0.0});
        expect_steps({{2, 1.0}});
        EXPECT_EQ(r.reduced.start_taken, 2);
        EXPECT_EQ(r.reduced.exchanges_reduced, 1);
        EXPECT_EQ(r.reduced.carried_to_temporary, vanishes ? 1 : 0);
        EXPECT_EQ(r.labels.state,
                  (std::vector<S>{S::kBasic, vanishes ? S::kTemporary : S::kSuperbasic,
                                  S::kNonbasic, S::kSuperbasic, S::kNonbasic}));
    }
}

// min x0^2 / 2 + x0 x1 / 2 + x1^2 / 2 - 2 x1 with x0 >= -1/2, x1 >= 0 and x2 = 2^k x0, free and
// basic. x1 moves along (-1/2, 1, -2^(k-1)) until x0 is at -1/2 after 1. Past that side the
// direction is (0, 1, 0): an entry of 2^(k-1) has gone, more than 2^20 times what is left if k =
// 22. x1 goes on for 5/4.
TEST_F(LabelChange, ACancellationPastASideIsCounted) {
    for (const bool much : {true, false}) {
        SCOPED_TRACE(much);
        const double k = much ? 0x1p22 : 0x1p20;
        Qp q{{{k, 0.0, -1.0}}, {{0.0, 0.0}}, {{-0.5, 10.0}, {0.0, 10.0}, kFree}};
        q.cost = {0.0, -2.0, 0.0};
        begin({S::kSuperbasic, S::kNonbasic, S::kBasic, S::kNonbasic}, 3);
        const KernelResult r = solve(q, {{1.0, 0.5, 0.0}, {0.5, 1.0, 0.0}, {0.0, 0.0, 0.0}});
        expect_end(r, KernelStatus::kOptimal, KernelReason::kNone, Report::kIndicated,
                   {-0.5, 2.25, -0.5 * k});
        expect_steps({{0, 1.0}, {-1, 1.25}});
        EXPECT_EQ(r.reduced.directions_cancelled, much ? 1 : 0);
        EXPECT_EQ(r.reduced.carried_to_temporary, 0);
    }
}

} // namespace

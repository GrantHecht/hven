// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// The optimality phase of the QP kernel. It ends without a verdict in this version, so each test
// says why it ended, where, and by which steps.

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <random>
#include <utility>
#include <vector>

#include <gtest/gtest.h>

#include <hven/detail/qp/kernel/expand.h>
#include <hven/detail/qp/kernel/optimality_phase.h>

#include "qp/kernel_sets/ends.h"
#include "qp/support/cert_exact_oracle.h"
#include "qp/support/kernel_test_support.h"
#include "qp/support/same_members.h"

namespace {

using namespace hven::detail::kernel;
using hven::kernel_test::accepts;
using hven::kernel_test::events;
using hven::kernel_test::kInf;
using hven::kernel_test::Qp;
using S = LabelState;
namespace hc = hven::detail::cert;

// A dense symmetric H with its storage.
struct Hessian {
    explicit Hessian(const std::vector<std::vector<double>> &rows) {
        for (const std::vector<double> &r : rows) {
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
    std::vector<double> values;
};

class OptimalityPhase : public ::testing::Test {
  protected:
    KernelResult solve(const KernelInput &in, const KernelStart &start = {}) {
        trace.clear();
        KernelOptions o = options;
        o.trace = [this](const TraceEvent &e) { trace.push_back(e); };
        KernelResult r = minimize(in, start, o);
        EXPECT_EQ(r.optimality.releases_unpaid, 0);
        EXPECT_TRUE(accepts(in, r.x)); // every end of this phase is at a feasible point
        EXPECT_EQ(std::count(r.multipliers.begin(), r.multipliers.end(), 0.0),
                  static_cast<std::ptrdiff_t>(r.multipliers.size()));
        return r;
    }
    KernelResult solve(const Qp &q, const Hessian &h) {
        KernelInput in = q.input();
        in.hessian = h.view();
        return solve(in);
    }
    std::vector<Index> released() const {
        std::vector<Index> out;
        for (const TraceEvent &e : events(trace, TraceKind::kEnter)) {
            out.push_back(e.label);
        }
        return out;
    }
    std::vector<double> steps() const {
        std::vector<double> out;
        for (const TraceEvent &e : events(trace, TraceKind::kStep)) {
            out.push_back(e.value);
        }
        return out;
    }
    KernelOptions options;
    std::vector<TraceEvent> trace;
};

// min -2 x0 - x1 with x0 + x1 <= 4. The larger multiplier goes first and stops at the row, which
// replaces its slack in the basis. Then x1 has the multiplier 1 the other way and pulls x0 along,
// until x0 is on its bound.
TEST_F(OptimalityPhase, ALinearProblemOfTwoSteps) {
    Qp q{{{1.0, 1.0}}, {{-kInf, 4.0}}, {{-10.0, 10.0}, {-10.0, 10.0}}};
    q.cost = {-2.0, -1.0};
    const KernelResult r = solve(q.input());
    EXPECT_EQ(r.status, KernelStatus::kOptimal) << to_string(r.reason);
    EXPECT_EQ(r.x, (std::vector<double>{10.0, -6.0}));
    EXPECT_EQ(released(), (std::vector<Index>{0, 1}));
    EXPECT_EQ(steps(), (std::vector<double>{4.0, 6.0}));
    EXPECT_EQ(r.labels.state, (std::vector<S>{S::kNonbasic, S::kBasic, S::kNonbasic}));
    EXPECT_EQ(r.labels.side[0], NonbasicSide::kUpper);
    EXPECT_EQ(r.labels.side[2], NonbasicSide::kUpper);
    EXPECT_EQ(r.shift[0], 0.0);
    EXPECT_EQ(r.iterations, 4); // phase 1 finds the point feasible in one
    // What asks for fresh factors is that nothing is left, before the point is tested.
    const std::vector<TraceEvent> asked = events(trace, TraceKind::kFreshFactors);
    ASSERT_FALSE(asked.empty());
    EXPECT_EQ(asked.back().value, static_cast<double>(KernelReason::kTerminalUntested));
    EXPECT_EQ(r.optimality.starts, 1);
    EXPECT_EQ(r.optimality.iterations, 3);
    EXPECT_EQ(r.optimality.held, 2);
    EXPECT_EQ(r.optimality.released, 2);
    EXPECT_EQ(r.optimality.steps, 2);
    EXPECT_EQ(r.optimality.exact_line_models, 0);
    EXPECT_EQ(r.expand_step, 4); // the sequence goes on from phase 1
}

TEST_F(OptimalityPhase, TheFeasibilityPhasesAloneStopBeforeIt) {
    Qp q{{{1.0, 1.0}}, {{-kInf, 4.0}}, {{-10.0, 10.0}, {-10.0, 10.0}}};
    q.cost = {-2.0, -1.0};
    const KernelResult r = find_feasible_point(q.input(), {});
    EXPECT_EQ(r.status, KernelStatus::kFeasible);
    EXPECT_EQ(r.x, (std::vector<double>{0.0, 0.0}));
    EXPECT_EQ(r.optimality.starts, 0);
}

// The multiplier of a row's slack is compared in the units of the caller's row, and a tie goes to
// the smallest label. Here every column has an entry, so that the rows are scaled.
TEST_F(OptimalityPhase, TheLargestMultiplierIsReadInTheCallersUnits) {
    // Start: x0 basic in row 0, which is far from its sides, its slack superbasic; x1 superbasic.
    // The cost 1 of x0 is 1/1024 for a unit of the row 1024 x0, and 1/2 in the row 2 x0.
    for (const double scale : {1024.0, 2.0}) {
        SCOPED_TRACE(scale);
        Qp q{{{scale, 0.0}}, {{-1e6, 1e6}}, {{-100.0, 100.0}, {-1.0, 1.0}}};
        q.cost = {1.0, 0.0625};
        KernelStart start;
        start.kind = StartKind::kWarm;
        start.x = {1.0, 0.0};
        start.labels.state = {S::kBasic, S::kSuperbasic, S::kSuperbasic};
        start.labels.side.assign(3, NonbasicSide::kLower);
        const KernelResult r = solve(q.input(), start);
        EXPECT_EQ(r.status, KernelStatus::kOptimal) << to_string(r.reason);
        EXPECT_EQ(r.x, (std::vector<double>{-100.0, -1.0}));
        EXPECT_EQ(released(), scale > 16.0 ? (std::vector<Index>{1, 2}) //
                                           : (std::vector<Index>{2, 1}));
    }
    Qp tie{{}, {}, {{-1.0, 1.0}, {-1.0, 1.0}}};
    tie.cost = {1.0, -1.0};
    EXPECT_EQ(solve(tie.input()).x, (std::vector<double>{-1.0, 1.0}));
    EXPECT_EQ(released(), (std::vector<Index>{0, 1}));
}

// At the tolerance 1.28e-11 the working row stands off its side by less than 3.7e-11 in the stored
// row, which is more than the tolerance of the caller's: it is put back before the end.
TEST_F(OptimalityPhase, AShiftAboveATightToleranceIsTakenBack) {
    Qp q{{{-100.0, 5.0, -7667.2}}, {{-kInf, -7667.2}}, {{-1.0, 1.0}, {-1.0, 1.0}, {0.0, 1.0}}};
    q.cost = {100.0, -10.0, 766720.0};
    KernelInput in = q.input();
    in.feasibility_tolerance = 1.28e-11;
    const KernelResult r = solve(in);
    EXPECT_EQ(r.status, KernelStatus::kOptimal) << to_string(r.reason);
}

// The norm of the stored column decides, not the multiplier alone: the row 4 x0 + x1 <= 4 is stored
// as (1/2, 1/8), and the scores are 2 / (1/2) and 1 / (1/8).
TEST_F(OptimalityPhase, AMultiplierIsWeighedByItsColumn) {
    Qp q{{{4.0, 1.0}}, {{-kInf, 4.0}}, {{0.0, 10.0}, {0.0, 10.0}}};
    q.cost = {-2.0, -1.0};
    KernelResult r = solve(q.input());
    EXPECT_EQ(r.x, (std::vector<double>{0.0, 4.0}));
    EXPECT_EQ(released(), std::vector<Index>{1});
    EXPECT_EQ(r.iterations, 3);
    EXPECT_EQ(r.optimality.price_weight_reset, 0);
    options.price_rule = PriceRule::kLargestPrice;
    r = solve(q.input());
    EXPECT_EQ(r.x, (std::vector<double>{0.0, 4.0}));
    EXPECT_EQ(released(), (std::vector<Index>{0, 1}));
    EXPECT_EQ(r.iterations, 4);
}

TEST_F(OptimalityPhase, TheOrderOfThreeColumns) {
    Qp q{{{2.0, 2.0, -2.0}, {-2.0, -2.0, -1.0}},
         {{-kInf, 6.0}, {-kInf, 6.0}},
         {{0.0, 10.0}, {0.0, 10.0}, {0.0, 10.0}}};
    q.cost = {-2.0, -5.0, -4.0};
    KernelResult r = solve(q.input());
    EXPECT_EQ(r.x, (std::vector<double>{3.0, 10.0, 10.0}));
    EXPECT_EQ(released(), (std::vector<Index>{2, 1, 0}));
    EXPECT_EQ(r.iterations, 5);
    EXPECT_EQ(r.optimality.exact_line_models, 0); // H = 0: the curvature is exactly 0
    options.price_rule = PriceRule::kLargestPrice;
    r = solve(q.input());
    EXPECT_EQ(r.x, (std::vector<double>{3.0, 10.0, 10.0}));
    EXPECT_EQ(released(), (std::vector<Index>{1, 2, 3, 0}));
    EXPECT_EQ(r.iterations, 6);
}

// x in [0, 1], y free, x + y = 0, and costs -1e4 and -1e4 + 5e-6. With y basic the row
// multiplier is c_y, so the price of x at its lower bound is c_x - c_y = -5e-6, while |g_x| = 1e4.
// At tau = 1e-9 the unit is 1e-5 and x stays at 0; a price cap of 1e-7 cuts it and x moves to 1.
TEST_F(OptimalityPhase, APriceCapMakesTheKernelLeaveASide) {
    Qp q{{{1.0, 1.0}}, {{0.0, 0.0}}, {{0.0, 1.0}, {-kInf, kInf}}};
    q.cost = {-1e4, -9999.999995};
    KernelInput in = q.input();
    in.optimality_tolerance = 1e-9;
    KernelStart start;
    start.kind = StartKind::kWarm;
    start.x = {0.0, 0.0};
    start.labels.state = {S::kNonbasic, S::kBasic, S::kNonbasic};
    start.labels.side = {NonbasicSide::kLower, NonbasicSide::kLower, NonbasicSide::kLower};
    KernelResult r = solve(in, start);
    EXPECT_EQ(r.status, KernelStatus::kOptimal) << to_string(r.reason);
    EXPECT_EQ(r.x[0], 0.0);

    const std::vector<double> cap{1e-7, 1e-7};
    in.price_cap = cap;
    r = solve(in, start);
    EXPECT_EQ(r.status, KernelStatus::kOptimal) << to_string(r.reason);
    EXPECT_EQ(r.x[0], 1.0);
    EXPECT_EQ(r.x[1], -1.0);
}

// min x with 3 x = 0: the row takes the cost but for the rounding of 1/3, 2^-54. The loop cannot do
// better, and a cap far below that is not met: the end does not claim it.
TEST_F(OptimalityPhase, APriceCapBelowTheRoundingIsNotClaimed) {
    Qp q{{{3.0}}, {{0.0, 0.0}}, {{-kInf, kInf}}};
    q.cost = {1.0};
    KernelInput in = q.input();
    EXPECT_EQ(solve(in).status, KernelStatus::kOptimal);
    const std::vector<double> cap{0x1p-60};
    in.price_cap = cap;
    const KernelResult r = solve(in);
    EXPECT_EQ(r.status, KernelStatus::kInexact);
    EXPECT_EQ(r.reason, KernelReason::kStationarity) << to_string(r.reason);
}

// As above, but the price of x at its lower bound is 0, and the objective falls along x by its
// curvature: 5e-6 up to x = 1. That is within 1e-4, the limit of a weakly held label, and beyond
// ten times the cap. The cap has no part in this question: the label is left with it too.
TEST_F(OptimalityPhase, APriceCapDoesNotMoveTheLimitOfAWeakLabel) {
    Qp q{{{1.0, 1.0}}, {{0.0, 0.0}}, {{0.0, 1.0}, {-kInf, kInf}}};
    q.cost = {-1e4, -1e4};
    const Hessian h({{-1e-5, 0.0}, {0.0, 0.0}});
    KernelInput in = q.input();
    in.hessian = h.view();
    KernelStart start;
    start.kind = StartKind::kWarm;
    start.x = {0.0, 0.0};
    start.labels.state = {S::kNonbasic, S::kBasic, S::kNonbasic};
    start.labels.side.assign(3, NonbasicSide::kLower);
    const std::vector<double> cap(2, 1e-7);
    for (const bool capped : {false, true}) {
        SCOPED_TRACE(capped);
        in.price_cap = capped ? std::span<const double>(cap) : std::span<const double>();
        const KernelResult r = solve(in, start);
        EXPECT_EQ(r.reason, KernelReason::kSecondOrderUnverified) << to_string(r.reason);
        EXPECT_EQ(r.x[0], 0.0);
        EXPECT_EQ(r.search.too_small, 1);
    }
}

// A common factor of the stored rows changes nothing in the order by weights. The factor comes from
// a fixed variable whose entry is that much larger than the others; it is never released.
TEST_F(OptimalityPhase, ACommonFactorOfTheRowsDoesNotChangeTheOrder) {
    for (const double large : {0x1p6, 0x1p31}) {
        SCOPED_TRACE(large);
        Qp q{{{2.0, 2.0, -2.0, large}, {-2.0, -2.0, -1.0, large}},
             {{-kInf, 6.0}, {-kInf, 6.0}},
             {{0.0, 10.0}, {0.0, 10.0}, {0.0, 10.0}, {0.0, 0.0}}};
        q.cost = {-2.0, -5.0, -4.0, 0.0};
        const KernelResult r = solve(q.input());
        EXPECT_EQ(r.status, KernelStatus::kOptimal) << to_string(r.reason);
        EXPECT_EQ(r.x, (std::vector<double>{3.0, 10.0, 10.0, 0.0}));
        EXPECT_EQ(released(), (std::vector<Index>{2, 1, 0}));
        EXPECT_EQ(r.iterations, 5);
    }
}

// A column without an entry has the weight 1: scores 2 and 1. A stored 0 is no entry.
TEST_F(OptimalityPhase, AnEmptyColumnHasTheWeightOne) {
    Qp q{{{1.0, 0.0}}, {{-kInf, 1.0}}, {{0.0, 1.0}, {0.0, 1.0}}};
    q.cost = {-1.0, -1.0};
    const std::vector<Index> start{0, 1, 2};
    const std::vector<Index> row{0, 0};
    const std::vector<double> value{1.0, 0.0};
    KernelInput stored_zero = q.input();
    stored_zero.a = {1, 2, start, row, value};
    for (const KernelInput &in : {q.input(), stored_zero}) {
        const KernelResult r = solve(in);
        EXPECT_EQ(r.x, (std::vector<double>{1.0, 1.0}));
        EXPECT_EQ(released(), (std::vector<Index>{0, 1}));
        EXPECT_EQ(r.optimality.price_weight_reset, 1);
    }
}

// The stored rows are (1/2, 1/8) and (1/8, 1/2), so both columns weigh the same. The columns of the
// caller, about 1024 and 4096, would put x0 first.
TEST_F(OptimalityPhase, TheWeightsAreThoseOfTheStoredColumns) {
    Qp q{{{4.0, 1.0}, {1024.0, 4096.0}},
         {{-kInf, 4.0}, {-kInf, 4096.0}},
         {{0.0, 10.0}, {0.0, 10.0}}};
    q.cost = {-2.0, -3.0};
    const KernelResult r = solve(q.input());
    EXPECT_EQ(r.status, KernelStatus::kOptimal) << to_string(r.reason);
    EXPECT_NEAR(r.x[0], 0.8, 1e-9);
    EXPECT_NEAR(r.x[1], 0.8, 1e-9);
    EXPECT_EQ(released(), (std::vector<Index>{1, 0}));
}

// A held label goes before every side, whatever their multipliers.
TEST_F(OptimalityPhase, HeldLabelsAreReleasedBeforeSides) {
    Qp q{{}, {}, {{0.0, 1.0}, {-1.0, 1.0}}};
    q.cost = {-9.0, -1.0};
    const KernelResult r = solve(q.input());
    EXPECT_EQ(r.x, (std::vector<double>{1.0, 1.0}));
    EXPECT_EQ(released(), (std::vector<Index>{1, 0}));
}

TEST_F(OptimalityPhase, ADirectionThatNoSideStops) {
    Qp q{{{0.0, 1.0}}, {{-kInf, 1.0}}, {{-kInf, kInf}, {-kInf, kInf}}};
    q.cost = {-1.0, 0.0};
    const KernelResult r = solve(q.input());
    EXPECT_EQ(r.status, KernelStatus::kNumericalError);
    EXPECT_EQ(r.reason, KernelReason::kUnbounded);
    EXPECT_EQ(r.x, (std::vector<double>{0.0, 0.0}));
    EXPECT_EQ(r.optimality.steps, 0);
    EXPECT_EQ(r.labels.state[0], S::kSuperbasic);
}

// The ratio test passes over a side whose rate is at most 2^-43 of the largest one. The stored row
// has half the entries of these: with 2^-42 its rate is at the threshold. The exact sums before
// "unbounded" find the row, which holds y at 1 / entry; its slack cannot leave the basis,
// so that the direction ends there.
TEST_F(OptimalityPhase, ARowWithASmallEntryIsFoundBeforeUnbounded) {
    for (const double entry : {0x1p-44, 0x1p-42}) {
        SCOPED_TRACE(entry);
        Qp q{{{1.0, entry}}, {{-kInf, 1.0}}, {{0.0, 1.0}, {-kInf, kInf}}};
        q.cost = {0.0, -1.0};
        const KernelResult r = solve(q.input());
        EXPECT_EQ(r.status, KernelStatus::kInexact);
        EXPECT_EQ(r.reason, KernelReason::kStationarity) << to_string(r.reason);
        EXPECT_EQ(r.x[0], 0.0);
        EXPECT_GE(r.x[1], 1.0 / entry);
        EXPECT_LE(r.x[1], (1.0 + 1e-9) / entry);
        EXPECT_GE(r.optimality.far_sides, 1);
    }
    Qp q{{{1.0, 0x1p-30}}, {{-kInf, 1.0}}, {{0.0, 1.0}, {-kInf, kInf}}}; // far above it
    q.cost = {0.0, -1.0};
    EXPECT_EQ(solve(q.input()).x, (std::vector<double>{0.0, 0x1p30}));
}

// The bounds of the label that moves count at any rate. The entry 2^-1000 keeps the row from being
// scaled by less than 2^-74. The slack has then the rate 2^126 and the variable, whose bound 1 is
// the minimizer, the rate 1.
TEST_F(OptimalityPhase, ABoundOfTheMovingLabelIsMetBesideALargeEntry) {
    Qp q{{{0x1p200, 0x1p-1000}}, {{-1.0, kInf}}, {{0.0, 1.0}, {0.0, 0.0}}};
    q.cost = {-1.0, 0.0};
    KernelResult r = solve(q.input());
    EXPECT_EQ(r.status, KernelStatus::kOptimal) << to_string(r.reason);
    EXPECT_EQ(r.x, (std::vector<double>{1.0, 0.0}));
    EXPECT_EQ(r.optimality.far_sides, 0);
    q = Qp{{{0x1p100, 0x1p-1000}}, {{-1.0, kInf}}, {{0.0, 1.0}, {0.0, 0.0}}};
    q.cost = {-1.0, 0.0};
    r = solve(q.input()); // here the rate of the slack is 2^26
    EXPECT_EQ(r.status, KernelStatus::kOptimal) << to_string(r.reason);
    EXPECT_EQ(r.x, (std::vector<double>{1.0, 0.0}));
}

// The distance over the rate is no double. The side is there all the same, so this is not
// "unbounded". The longest step there is is made: it reaches the bound, or not yet the row.
TEST_F(OptimalityPhase, ASideIsSeenAtAnyDistance) {
    Qp bounds{{}, {}, {{-1.5e308, 1.5e308}}};
    bounds.cost = {-1.0};
    KernelStart start;
    start.x = {-1.5e308};
    for (const double infinite_bound : {kInf, 1.7e308}) {
        KernelInput in = bounds.input();
        in.infinite_bound = infinite_bound;
        const KernelResult r = solve(in, start);
        EXPECT_EQ(r.status, KernelStatus::kOptimal) << to_string(r.reason);
        EXPECT_EQ(r.x, std::vector<double>{1.5e308});
        EXPECT_EQ(r.labels.state, (std::vector<S>{S::kNonbasic}));
    }
    // The row holds up to 1e19 / 2^-962.
    Qp row{{{0x1p-962}}, {{-kInf, 1e19}}, {{-kInf, kInf}}};
    row.cost = {-1.0};
    const KernelResult r = solve(row.input());
    EXPECT_EQ(r.reason, KernelReason::kStationarity) << to_string(r.reason);
    EXPECT_EQ(r.x, (std::vector<double>{std::numeric_limits<double>::max()}));
    row.row_upper = {kInf}; // without it nothing stops x0
    EXPECT_EQ(solve(row.input()).reason, KernelReason::kUnbounded);
}

// A shift left by a step is taken back also before "unbounded", and the answer is read again.
TEST_F(OptimalityPhase, AShiftIsTakenBackBeforeUnbounded) {
    Qp q{{{1.0, 1.0, 0.0}}, {{-kInf, 0.0}}, {{-1.0, 1.0}, {0.0, 0.0}, {-kInf, kInf}}};
    q.cost = {-1.0, 0.0, -0.5};
    KernelStart start;
    start.kind = StartKind::kWarm;
    start.labels.state = {S::kSuperbasic, S::kNonbasic, S::kSuperbasic, S::kBasic};
    start.labels.side.assign(4, NonbasicSide::kLower);
    const KernelResult r = solve(q.input(), start);
    EXPECT_EQ(r.reason, KernelReason::kUnbounded);
    ASSERT_EQ(steps().size(), 1U);
    EXPECT_GT(steps()[0], 0.0);
    EXPECT_EQ(r.x[0], 0.0);
    EXPECT_EQ(r.shift[0], 0.0);
    EXPECT_EQ(r.counters.resets_b, 1);
    EXPECT_EQ(r.counters.exit_tests_reevaluated, 1);
}

// Every end has multipliers for all rows and variables, also one before the solve begins.
TEST_F(OptimalityPhase, CrossedBoundsReturnMultipliersOfFullLength) {
    Qp q{{{1.0, 1.0}}, {{-kInf, 4.0}}, {{1.0, -1.0}, {-10.0, 10.0}}};
    const KernelResult r = minimize(q.input(), {});
    EXPECT_EQ(r.reason, KernelReason::kCrossedBounds);
    EXPECT_EQ(r.row_multipliers, (std::vector<double>{0.0}));
    EXPECT_EQ(r.bound_multipliers, (std::vector<double>{0.0, 0.0}));
}

// A side is left for a multiplier of the wrong sign, and a fixed variable for none.
TEST_F(OptimalityPhase, ASideWithAWrongSignIsLeft) {
    Qp q{{}, {}, {{0.0, 10.0}}};
    for (const double c : {-1.0, 1.0}) {
        q.cost = {c};
        KernelResult r = solve(q.input()); // starts on its lower bound
        EXPECT_EQ(r.status, KernelStatus::kOptimal) << to_string(r.reason);
        EXPECT_EQ(r.x[0], c < 0.0 ? 10.0 : 0.0);
        EXPECT_EQ(r.optimality.released_sides, c < 0.0 ? 1 : 0);
        EXPECT_EQ(r.optimality.released_held, 0);
        KernelStart start;
        start.x = {10.0};
        r = solve(q.input(), start);
        EXPECT_EQ(r.x[0], c < 0.0 ? 10.0 : 0.0);
        EXPECT_EQ(r.optimality.released_sides, c < 0.0 ? 0 : 1);
    }
    q.cost = {-1.0};
    q.lower = q.upper = {0.0};
    const KernelResult r = solve(q.input());
    EXPECT_EQ(r.status, KernelStatus::kOptimal) << to_string(r.reason);
    EXPECT_EQ(r.optimality.released, 0);
}

// The label stays at the minimizer along its line, where its multiplier is 0.
TEST_F(OptimalityPhase, AMinimizerAlongALineEndsTheMove) {
    Qp p{{}, {}, {{-10.0, 10.0}}};
    p.cost = {-1.0};
    KernelResult r = solve(p, Hessian({{1.0}}));
    EXPECT_EQ(r.status, KernelStatus::kOptimal) << to_string(r.reason);
    EXPECT_EQ(r.x[0], 1.0);
    EXPECT_EQ(r.labels.state[0], S::kSuperbasic);
    p.upper = {0.5}; // before the minimizer
    r = solve(p, Hessian({{1.0}}));
    EXPECT_EQ(r.status, KernelStatus::kOptimal) << to_string(r.reason);
    EXPECT_EQ(r.x[0], 0.5);
    EXPECT_EQ(r.labels.state[0], S::kNonbasic);
}

// x1 = x0 and H = (1, -1; -1, 1): d'Hd = 0 along (1, 1) by cancellation, and the slope is -1.
class OptimalityPhaseCurvature : public OptimalityPhase {
  protected:
    KernelResult solve_from(double x, bool convex_declared = false) {
        Qp q{{{-1.0, 1.0}}, {{0.0, 0.0}}, {{-kInf, kInf}, {-kInf, kInf}}};
        q.cost = {-1.0, 0.0};
        const Hessian h({{1.0, -1.0}, {-1.0, 1.0}});
        KernelInput in = q.input();
        in.hessian = h.view();
        in.convex_declared = convex_declared;
        KernelStart start;
        start.kind = StartKind::kWarm;
        start.x = {x, x};
        start.labels.state = {S::kSuperbasic, S::kBasic, S::kNonbasic};
        start.labels.side.assign(3, NonbasicSide::kLower);
        return solve(in, start);
    }
};

// Nothing stops the direction, and no step is made along it.
TEST_F(OptimalityPhaseCurvature, IsZeroByCancellation) {
    for (const double x : {0.0, -0x1p49, 5e14}) {
        SCOPED_TRACE(x);
        const KernelResult r = solve_from(x);
        EXPECT_EQ(r.reason, KernelReason::kUnbounded) << to_string(r.reason);
        EXPECT_EQ(r.x, (std::vector<double>{x, x}));
        EXPECT_EQ(r.optimality.steps, 0);
        EXPECT_EQ(r.optimality.exact_line_models, 1);
    }
}

// The objective -u has no lower limit there. So far out that the sign of the multiplier is not
// certain, the kernel cannot know that, but the reduced gradient of u is -1 at every point. From
// about 1.5e15 on that is within the rounding of its terms, which must not make the point an
// optimal one.
TEST_F(OptimalityPhaseCurvature, AFarPointIsNotOptimal) {
    for (const bool declared : {true, false}) {
        for (const double x : {1e15, 1.51e15, 1e16, 1e17, 1e20, -1e15, -1.51e15, -1e17}) {
            SCOPED_TRACE(x);
            SCOPED_TRACE(declared);
            const KernelResult r = solve_from(x, declared);
            EXPECT_EQ(r.status, KernelStatus::kInexact);
            EXPECT_EQ(r.reason, KernelReason::kStationarity); // not that of the second order
            ASSERT_TRUE(r.finished);
            EXPECT_EQ(r.finished->report,
                      declared ? hc::SecondOrder::kDeclared : hc::SecondOrder::kUnverified);
            EXPECT_TRUE(r.finished->caps.rows.holds);
            EXPECT_EQ(r.finished->caps.by_column.failed, 1);
            EXPECT_EQ(r.finished->caps.by_column.quotient_column, 0);
            EXPECT_NEAR(r.finished->caps.by_column.largest_quotient, 1.0 / 1e-9, 1.0);
            EXPECT_EQ(r.x[0], x);
        }
    }
}

// (x0 + x1 - x2 - x3)^2 / 2 - x0 and 2^29 (x0 + x1 + x2 + x3)^2 - x0 have no lower limit. At points
// where the sum is 0 the first gradient entry is -1, but its double is -2^27 and 2^24.
TEST_F(OptimalityPhase, AGradientThatIsRoundingIsNoMeasure) {
    for (const bool declared : {true, false}) {
        for (const bool near : {false, true}) {
            SCOPED_TRACE(declared);
            SCOPED_TRACE(near);
            Qp q{{}, {}, {{-kInf, kInf}, {-kInf, kInf}, {-kInf, kInf}, {-kInf, kInf}}};
            q.cost = {-1.0, 0.0, 0.0, 0.0};
            const Hessian far_one({{1.0, 1.0, -1.0, -1.0},
                                   {1.0, 1.0, -1.0, -1.0},
                                   {-1.0, -1.0, 1.0, 1.0},
                                   {-1.0, -1.0, 1.0, 1.0}});
            const Hessian near_one(std::vector<std::vector<double>>(4, std::vector(4, 0x1p30)));
            KernelInput in = q.input();
            in.hessian = near ? near_one.view() : far_one.view();
            in.convex_declared = declared;
            in.optimality_tolerance = near ? 1e-8 : 1e-9;
            KernelStart start;
            start.kind = StartKind::kWarm;
            start.x = near ? std::vector{0x1p48, 1.5 * 0x1p-5, -0x1p48, -1.5 * 0x1p-5}
                           : std::vector{0x1p80, 0x1p27, 0x1p80, 0x1p27};
            start.labels.state.assign(4, S::kSuperbasic);
            start.labels.side.assign(4, NonbasicSide::kLower);
            const KernelResult r = solve(in, start);
            EXPECT_EQ(r.status, KernelStatus::kInexact);
            EXPECT_EQ(r.reason, KernelReason::kStationarity);
            EXPECT_EQ(r.x, start.x);
        }
    }
}

// The row is met at its side. The step is not 0 but its expansion over the rate, which leaves a
// shift; before the end the working row is brought back to its side, and the end is read again.
TEST_F(OptimalityPhase, AShiftIsTakenBackBeforeTheEnd) {
    Qp q{{{1.0, 1.0}}, {{-kInf, 0.0}}, {{-1.0, 1.0}, {0.0, 0.0}}};
    q.cost = {-1.0, 0.0};
    KernelStart start;
    start.kind = StartKind::kWarm;
    start.labels.state = {S::kSuperbasic, S::kNonbasic, S::kBasic};
    start.labels.side.assign(3, NonbasicSide::kLower);
    const KernelResult r = solve(q.input(), start);
    EXPECT_EQ(r.status, KernelStatus::kOptimal) << to_string(r.reason);
    EXPECT_EQ(r.x[0], 0.0);
    ASSERT_EQ(steps().size(), 1U);
    EXPECT_NEAR(steps()[0], 0.98e-10, 1e-24); // 1e-9 (0.99 - 0.5) / 5
    EXPECT_EQ(r.counters.resets_b, 1);
    EXPECT_EQ(r.counters.exit_tests_reevaluated, 1);
    EXPECT_EQ(r.expand_length, kExpandLength); // the end of a sequence alone makes the next longer
    EXPECT_EQ(r.shift[0], 0.0);
    EXPECT_EQ(r.expand_step, 0);
}

// The row's entry for x0 is below the pivot tolerance and no other column can replace its slack:
// the row ends the step and is not added, and with the step the direction of x0 ends. The second
// chance releases x0 once more; that step reaches the tolerance of the present k.
TEST_F(OptimalityPhase, ASideThatCannotBeAddedEndsTheDirection) {
    Qp q{{{1e-11, 1.0}}, {{-kInf, 0.0}}, {{-1000.0, 1000.0}, {0.0, 0.0}}};
    q.cost = {-1.0, 0.0};
    KernelStart start;
    start.kind = StartKind::kWarm;
    start.labels.state = {S::kSuperbasic, S::kNonbasic, S::kBasic};
    start.labels.side.assign(3, NonbasicSide::kLower);
    const KernelResult r = solve(q.input(), start);
    EXPECT_EQ(r.status, KernelStatus::kInexact);
    EXPECT_EQ(r.reason, KernelReason::kStationarity) << to_string(r.reason);
    EXPECT_EQ(r.optimality.capped_steps, 2);
    EXPECT_EQ(r.optimality.steps, 2);
    EXPECT_EQ(r.optimality.released, 2);
    ASSERT_EQ(steps().size(), 2U);
    EXPECT_NEAR(steps()[0], 69.6, 1e-9); // 1e-9 (0.5 + 0.49 * 2 / 5) / 1e-11
    EXPECT_NEAR(steps()[1], 9.8, 1e-9);
    EXPECT_NEAR(r.x[0], 79.4, 1e-9);
    EXPECT_EQ(r.labels.state, (std::vector<S>{S::kTemporary, S::kNonbasic, S::kBasic}));
}

// x2 = 2^-37 (x0 + x1) stands at its upper bound 0, basic. Its bound stops the release of x0 and
// that of x1 at length 0, and no column can replace x2 with a sound entry. x2 leaves nevertheless;
// 2^-36 is far within the tolerance of the row. Without that each release goes back, and x stays at
// 0.
TEST_F(OptimalityPhase, ABoundThatStopsEveryReleaseLeavesTheBasis) {
    Qp q{{{0x1p-37, 0x1p-37, -1.0}}, {{0.0, 0.0}}, {{0.0, 1.0}, {0.0, 1.0}, {-1.0, 0.0}}};
    q.cost = {-1.0, -1.0, 0.0};
    KernelStart start;
    start.kind = StartKind::kWarm;
    start.labels.state = {S::kNonbasic, S::kNonbasic, S::kBasic, S::kNonbasic};
    start.labels.side.assign(4, NonbasicSide::kLower);
    const KernelResult r = solve(q.input(), start);
    EXPECT_EQ(r.status, KernelStatus::kOptimal) << to_string(r.reason);
    EXPECT_EQ(r.optimality.unsound_exchanges, 1);
    EXPECT_EQ(r.optimality.releases_put_back, 0);
    EXPECT_EQ(r.x, (std::vector<double>{1.0, 1.0, 0.0}));
}

// ---- steps as short as the rounding of the new point -------------------------------------------

// x1 = 1e8 + x0 and a way of 1e-8 to the bound of x0. The objective is -x1, whose neighbour is
// 1.5e-8 away. The new point misses the row by 4.9e-9, as near as x1 can come, and so it is not
// called optimal.
TEST_F(OptimalityPhase, AStepBelowTheResolutionOfXIsMade) {
    Qp q{{{-1.0, 1.0}}, {{1e8, 1e8}}, {{-1.0, 1e-8}, {-kInf, kInf}}};
    q.cost = {0.0, -1.0};
    KernelStart start;
    start.kind = StartKind::kWarm;
    start.x = {0.0, 1e8};
    start.labels.state = {S::kSuperbasic, S::kBasic, S::kNonbasic};
    start.labels.side.assign(3, NonbasicSide::kLower);
    KernelResult r = solve(q.input(), start);
    EXPECT_EQ(r.status, KernelStatus::kInexact);
    EXPECT_EQ(r.reason, KernelReason::kRowFeasibility) << to_string(r.reason);
    EXPECT_EQ(r.within_rounding_only, 1);
    EXPECT_NEAR(r.row_violation_abs, 4.9e-9, 1e-11);
    EXPECT_EQ(r.x, (std::vector<double>{1e-8, 1e8 + 0x1p-26}));
    EXPECT_EQ(r.labels.state, (std::vector<S>{S::kNonbasic, S::kBasic, S::kNonbasic}));
    EXPECT_EQ(r.labels.side[0], NonbasicSide::kUpper);
    EXPECT_EQ(r.optimality.steps, 1);
    EXPECT_EQ(r.optimality.releases_undone, 0);
    q.upper[0] = 1e-7; // seven units
    r = solve(q.input(), start);
    EXPECT_EQ(r.reason, KernelReason::kRowFeasibility) << to_string(r.reason);
    EXPECT_EQ(r.x[0], 1e-7);
}

TEST_F(OptimalityPhase, TheLastUnitBeforeABound) {
    Qp q{{}, {}, {{0.0, 1.0}}};
    q.cost = {-1.0};
    KernelStart start;
    start.kind = StartKind::kWarm;
    start.x = {1.0 - 0x1p-53};
    start.labels.state = {S::kSuperbasic};
    start.labels.side = {NonbasicSide::kLower};
    const KernelResult r = solve(q.input(), start);
    EXPECT_EQ(r.status, KernelStatus::kOptimal) << to_string(r.reason);
    EXPECT_EQ(r.x, std::vector<double>{1.0});
}

// The row is 2^-28 away from x0 = 1e8, a quarter of a unit: the new point is the old one. The row
// is added by a step of length 0. Its multiplier needs x at a side
// that no double x0 is nearer to than 2^-28, so the end is not optimal.
TEST_F(OptimalityPhase, AStepThatMovesNothingAddsItsRow) {
    Qp q{{{1.0, -1.0}}, {{-kInf, 0x1p-28}}, {{-kInf, kInf}, {1e8, 1e8}}};
    q.cost = {-1.0, 0.0};
    KernelStart start;
    start.kind = StartKind::kWarm;
    start.x = {1e8, 1e8};
    start.labels.state = {S::kSuperbasic, S::kNonbasic, S::kBasic};
    start.labels.side.assign(3, NonbasicSide::kLower);
    const KernelResult r = solve(q.input(), start);
    EXPECT_EQ(r.status, KernelStatus::kInexact);
    EXPECT_EQ(r.reason, KernelReason::kComplementarity) << to_string(r.reason);
    EXPECT_EQ(r.within_rounding_only, 1);
    EXPECT_EQ(r.row_violation_abs, 0.0);
    EXPECT_EQ(r.x, start.x);
    EXPECT_EQ(r.labels.state, (std::vector<S>{S::kBasic, S::kNonbasic, S::kNonbasic}));
    EXPECT_EQ(r.labels.side[2], NonbasicSide::kUpper);
    EXPECT_EQ(r.counters.zero_steps, 1);
    EXPECT_EQ(r.optimality.steps, 0);
}

TEST_F(OptimalityPhase, ADeadlineInThePastEndsAtTheFirstPoll) {
    Qp q{{}, {}, {{-1.0, 1.0}, {-1.0, 1.0}}};
    q.cost = {-1.0, 0.0};
    options.deadline = std::chrono::steady_clock::now() - std::chrono::seconds(1);
    const KernelResult r = solve(q.input());
    EXPECT_EQ(r.status, KernelStatus::kIterationLimit);
    EXPECT_EQ(r.reason, KernelReason::kTimeLimit);
    EXPECT_EQ(r.optimality.starts, 1);
    EXPECT_EQ(r.optimality.iterations, 0);
    ASSERT_EQ(r.x.size(), 2U);
    EXPECT_EQ(r.labels.state.size(), 2U);
}

TEST_F(OptimalityPhase, ADeadlineInTheFutureChangesNothing) {
    Qp q{{{1.0, 1.0}}, {{-kInf, 4.0}}, {{-10.0, 10.0}, {-10.0, 10.0}}};
    q.cost = {-2.0, -1.0};
    const KernelResult base = solve(q.input());
    options.deadline = std::chrono::steady_clock::now() + std::chrono::hours(1);
    const KernelResult with = solve(q.input());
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

TEST_F(OptimalityPhase, AStopEndsThePhaseBeforeTheNextIteration) {
    Qp q{{{1.0, 1.0}}, {{-kInf, 4.0}}, {{-10.0, 10.0}, {-10.0, 10.0}}};
    q.cost = {-2.0, -1.0};
    std::atomic<bool> stop{false};
    options.stop = &stop;
    KernelResult r = solve(q.input()); // a flag that is not set changes nothing
    const std::vector<TraceEvent> armed = trace;
    options.stop = nullptr;
    EXPECT_EQ(r.status, KernelStatus::kOptimal);
    EXPECT_EQ(solve(q.input()).x, r.x);
    ASSERT_EQ(trace.size(), armed.size());
    for (std::size_t i = 0; i < trace.size(); ++i) {
        EXPECT_EQ(trace[i].kind, armed[i].kind);
        EXPECT_EQ(trace[i].label, armed[i].label);
        EXPECT_EQ(trace[i].value, armed[i].value);
    }

    KernelOptions o;
    o.stop = &stop;
    o.trace = [&](const TraceEvent &e) { stop = stop || e.kind == TraceKind::kStep; };
    r = minimize(q.input(), {}, o);
    EXPECT_EQ(r.status, KernelStatus::kIterationLimit);
    EXPECT_EQ(r.reason, KernelReason::kStopRequested);
    EXPECT_EQ(r.iterations, 2); // one of phase 1, and the step to the row
    EXPECT_EQ(r.x, (std::vector<double>{4.0, 0.0}));
    r = solve(q.input(), {StartKind::kWarm, r.x, r.labels});
    EXPECT_EQ(r.status, KernelStatus::kOptimal);
    EXPECT_EQ(r.x, (std::vector<double>{10.0, -6.0}));
}

// The flag is set when the label has been chosen: no step is made along it, and it is nonbasic
// again.
TEST_F(OptimalityPhase, AStopWithinAnIterationMakesNoStep) {
    Qp q{{{1.0, 1.0}}, {{-kInf, 4.0}}, {{-10.0, 10.0}, {-10.0, 10.0}}};
    q.cost = {-2.0, -1.0};
    std::atomic<bool> stop{false};
    KernelOptions o;
    o.stop = &stop;
    o.trace = [&](const TraceEvent &e) { stop = stop || e.kind == TraceKind::kEnter; };
    KernelResult r = minimize(q.input(), {}, o);
    EXPECT_EQ(r.status, KernelStatus::kIterationLimit);
    EXPECT_EQ(r.reason, KernelReason::kStopRequested);
    EXPECT_EQ(r.optimality.released, 1);
    EXPECT_EQ(r.optimality.releases_undone, 1);
    EXPECT_EQ(r.optimality.steps, 0);
    EXPECT_EQ(std::count(r.labels.state.begin(), r.labels.state.end(), S::kSuperbasic), 0);
    r = solve(q.input(), {StartKind::kWarm, r.x, r.labels});
    EXPECT_EQ(r.status, KernelStatus::kOptimal);
    EXPECT_EQ(r.x, (std::vector<double>{10.0, -6.0}));
}

// A flag that stands when the solve begins, or a time limit that has passed: the basis of the start
// is not factorized.
TEST_F(OptimalityPhase, AStandingStopAsksForNoFactorization) {
    Qp q{{{1.0, 1.0}}, {{-kInf, 4.0}}, {{-10.0, 10.0}, {-10.0, 10.0}}};
    q.cost = {-2.0, -1.0};
    const std::atomic<bool> stop{true};
    for (const bool timed : {false, true}) {
        SCOPED_TRACE(timed);
        KernelOptions o;
        if (timed) {
            o.deadline = std::chrono::steady_clock::now();
        } else {
            o.stop = &stop;
        }
        const KernelResult r = minimize(q.input(), {}, o);
        EXPECT_EQ(r.status, KernelStatus::kIterationLimit);
        EXPECT_EQ(r.reason, timed ? KernelReason::kTimeLimit : KernelReason::kStopRequested);
        EXPECT_EQ(r.factor.working_factorizations, 0);
    }
}

TEST_F(OptimalityPhase, TheIterationLimitCoversBothPhases) {
    Qp q{{{1.0, 1.0}}, {{-kInf, 4.0}}, {{-10.0, 10.0}, {-10.0, 10.0}}};
    q.cost = {-2.0, -1.0};
    options.max_iterations = 2;
    KernelResult r = solve(q.input());
    EXPECT_EQ(r.status, KernelStatus::kIterationLimit);
    EXPECT_EQ(r.reason, KernelReason::kIterationCap);
    EXPECT_EQ(r.iterations, 2);
    EXPECT_EQ(r.x, (std::vector<double>{4.0, 0.0}));
    options.max_iterations = 4;
    EXPECT_EQ(solve(q.input()).status, KernelStatus::kOptimal);
    options.superbasic_limit = -1;
    EXPECT_THROW((void)minimize(q.input(), {}, options), std::invalid_argument);
}

// The line x1 = x0 with H = (1, -1; -1, 1) after an exchange of x2: "unbounded" is not said on
// updated factors, but read again with fresh ones.
TEST_F(OptimalityPhase, NoEndOnUpdatedFactorsAfterAStep) {
    Qp q{{{-1.0, 1.0, 0.0}, {0.0, 0.0, 1.0}},
         {{0.0, 0.0}, {-kInf, 1.0}},
         {{-kInf, kInf}, {-kInf, kInf}, {-kInf, kInf}}};
    q.cost = {-1.0, 0.0, -8.0};
    const Hessian h({{1.0, -1.0, 0.0}, {-1.0, 1.0, 0.0}, {0.0, 0.0, 0.0}});
    KernelInput in = q.input();
    in.hessian = h.view();
    KernelStart start;
    start.kind = StartKind::kWarm;
    start.x = {-0x1p49, -0x1p49, 0.0};
    start.labels.state = {S::kSuperbasic, S::kBasic, S::kSuperbasic, S::kNonbasic, S::kBasic};
    start.labels.side.assign(5, NonbasicSide::kLower);
    options.refactor_before_end = false;
    KernelResult r = solve(in, start);
    EXPECT_EQ(released(), (std::vector<Index>{2, 0}));
    EXPECT_EQ(r.reason, KernelReason::kUnbounded) << to_string(r.reason);
    EXPECT_EQ(r.optimality.steps, 1); // that of x2
    EXPECT_EQ(r.optimality.exit_refactorized, 0);
    options.refactor_before_end = true;
    r = solve(in, start);
    EXPECT_EQ(released(), (std::vector<Index>{2, 0}));
    EXPECT_EQ(r.optimality.exit_refactorized, 1);
    EXPECT_EQ(r.optimality.directions_renewed, 1);
    EXPECT_EQ(r.reason, KernelReason::kUnbounded) << to_string(r.reason);
    EXPECT_EQ(r.iterations, 3); // that of phase 1, x2, and the one that ends
}

// ---- multipliers -------------------------------------------------------------------------------

// The limit returns the multipliers of the last evaluation, or none if one of them overflows in the
// caller's units; those of phase 1 belong to another objective.
TEST_F(OptimalityPhase, TheIterationLimitReturnsMultipliers) {
    constexpr double c = 0x1p508;
    Qp q{{{0x1p-520, 0.0, 0.0}}, {{1.0, kInf}}, {{0.0, 0x1p524}, {0.0, 1.0}, {0.0, 1.0}}};
    q.cost = {c, -c, -c};
    const std::vector<double> none(3, 0.0);
    options.max_iterations = 4;
    KernelResult r = solve(q.input());
    EXPECT_EQ(r.status, KernelStatus::kIterationLimit);
    EXPECT_EQ(r.reason, KernelReason::kIterationCap);
    EXPECT_EQ(r.x, (std::vector<double>{0x1p520, 1.0, 1.0}));
    EXPECT_EQ(r.row_multipliers, std::vector<double>{0.0});
    EXPECT_EQ(r.bound_multipliers, none);

    q = Qp{{{1.0, 0.0, 0.0}}, {{1e10, kInf}}, {{0.0, 1e12}, {0.0, 1.0}, {0.0, 1.0}}};
    q.cost = {c, -c, -c};
    r = solve(q.input());
    EXPECT_EQ(r.reason, KernelReason::kIterationCap);
    EXPECT_EQ(r.x, (std::vector<double>{1e10, 1.0, 1.0}));
    EXPECT_EQ(r.row_multipliers, std::vector<double>{c});
    EXPECT_EQ(r.bound_multipliers, (std::vector<double>{0.0, -c, -c}));
    options.max_iterations = 2;
    r = solve(q.input());
    EXPECT_EQ(r.reason, KernelReason::kPhase1Budget);
    EXPECT_EQ(r.row_multipliers, std::vector<double>{0.0});
    EXPECT_EQ(r.bound_multipliers, none);
    options.max_iterations = 0;
    r = solve(q.input());
    EXPECT_EQ(r.status, KernelStatus::kOptimal) << to_string(r.reason);
    EXPECT_EQ(r.row_multipliers, std::vector<double>{c});
    EXPECT_EQ(r.bound_multipliers, (std::vector<double>{0.0, -c, -c}));
    q.upper[1] = kInf;
    r = solve(q.input()); // another end
    EXPECT_EQ(r.status, KernelStatus::kNumericalError);
    EXPECT_EQ(r.reason, KernelReason::kUnbounded) << to_string(r.reason);
    EXPECT_EQ(r.row_multipliers, std::vector<double>{0.0});
    EXPECT_EQ(r.bound_multipliers, none);
}

// Two columns of the basis are nearly parallel, and x3 is one of them; the residual of the first
// multiplier over the small singular value hides the signs of x3 and x4, a column solve shows them.
TEST_F(OptimalityPhase, AColumnSolveShowsASignThatTheNormsHide) {
    const double third = 1.0 / 3.0;
    Qp q{{{third, 0.0, 0.0, 0.0, 0.0},
          {0.0, 0.5, 0.5, 0.5, 0.5},
          {0.0, 0.5, 0.5 + 0x1p-30, 0.5, 0.5}},
         {{0.0, 0.0}, {0.0, 0.0}, {0.0, 0.0}},
         {{-1.0, 1.0}, {-1.0, 1.0}, {-1.0, 1.0}, {0.0, 1.0}, {0.0, 1.0}}};
    KernelStart start;
    start.kind = StartKind::kWarm;
    start.labels.state = {S::kBasic,    S::kBasic,    S::kBasic,    S::kNonbasic,
                          S::kNonbasic, S::kNonbasic, S::kNonbasic, S::kNonbasic};
    start.labels.side.assign(8, NonbasicSide::kLower);
    q.cost = {1.0, 0.0, 0.0, -0x1p-24, 0.0};
    KernelResult r = solve(q.input(), start);
    EXPECT_EQ(released().front(), 3);
    EXPECT_EQ(r.optimality.undecided_column_solves, 1);
    EXPECT_EQ(r.optimality.undecided_resolved_by_solve, 1);
    // The order is that of the multipliers over the norms, and the first that is certified goes.
    q.cost = {1.0, 0.0, 0.0, -0x1p-24, -0x1p-23};
    r = solve(q.input(), start);
    EXPECT_EQ(released().front(), 4);
    // Held labels likewise.
    start.labels.state[3] = start.labels.state[4] = S::kSuperbasic;
    q.lower[3] = q.lower[4] = -1.0;
    r = solve(q.input(), start);
    EXPECT_EQ(released().front(), 4);
    EXPECT_GE(r.optimality.undecided_resolved_by_solve, 1);
}

// ---- random linear problems --------------------------------------------------------------------

// The best objective value that the duals pi of the labels' basis prove, by weak duality: for any y
//   c'x >= sum_j min over the box of (c - A'y)_j x_j + sum_i min over the sides of y_i s_i.
// y = pi is found here by elimination on the caller's rows, without a function of the kernel. A
// coefficient below `zero` is taken for 0.
struct Bound {
    bool exists = true;
    long double value = 0.0L;
};
Bound weak_duality(const Qp &q, const std::vector<std::vector<double>> &a,
                   const std::vector<S> &state, long double zero = 1e-12L) {
    const std::size_t n = q.cost.size();
    const std::size_t m = a.size();
    // B'y = c_B, one equation for each basic label; that of a slack is y_i = 0.
    std::vector<std::vector<long double>> t;
    for (std::size_t l = 0; l < n + m; ++l) {
        if (state[l] == S::kBasic) {
            std::vector<long double> e(m + 1, 0.0L);
            for (std::size_t i = 0; i < m; ++i) {
                e[i] = l < n ? a[i][l] : (l - n == i ? 1.0L : 0.0L);
            }
            e[m] = l < n ? q.cost[l] : 0.0L;
            t.push_back(e);
        }
    }
    EXPECT_EQ(t.size(), m);
    for (std::size_t k = 0; k < m; ++k) {
        std::size_t p = k;
        for (std::size_t i = k; i < m; ++i) {
            p = std::abs(t[i][k]) > std::abs(t[p][k]) ? i : p;
        }
        std::swap(t[k], t[p]);
        EXPECT_GT(std::abs(t[k][k]), 1e-9L);
        for (std::size_t i = 0; i < m; ++i) {
            const long double f = i == k ? 0.0L : t[i][k] / t[k][k];
            for (std::size_t j = k; f != 0.0L && j <= m; ++j) {
                t[i][j] -= f * t[k][j];
            }
        }
    }
    Bound out;
    const auto add = [&](long double w, double lower, double upper) {
        if (std::abs(w) < zero) {
            return;
        }
        const double end = w > 0.0L ? lower : upper;
        out.exists = out.exists && end > -kInf && end < kInf;
        out.value += out.exists ? w * end : 0.0L;
    };
    std::vector<long double> y(m);
    for (std::size_t i = 0; i < m; ++i) {
        y[i] = t[i][m] / t[i][i];
        add(y[i], q.row_lower[i], q.row_upper[i]);
    }
    for (std::size_t j = 0; j < n; ++j) {
        long double d = q.cost[j];
        for (std::size_t i = 0; i < m; ++i) {
            d -= y[i] * a[i][j];
        }
        add(d, q.lower[j], q.upper[j]);
    }
    return out;
}

// Integers, half of the variables on a bound at the start, ties of every kind. "Terminal" has to be
// an optimum, "unbounded" a problem whose value falls with the box; every end is feasible; the
// objective is never above that of the start; a second solve gives the same bits; and both orders
// of release end alike. The one other end is a step to a bound that is a few units in the last
// place away, too short to be certified; it is no verdict, and rare.
TEST_F(OptimalityPhase, RandomProblems) {
    using namespace cert_oracle;
    std::mt19937_64 rng(20261222);
    const auto pick = [&](int lo, int hi) {
        return static_cast<double>(
            lo + static_cast<int>(rng() % static_cast<std::uint64_t>(hi - lo + 1)));
    };
    int terminal = 0;
    int unbounded = 0;
    Index total_steps = 0;
    Index sides_left = 0;
    for (int trial = 0; trial < 4000; ++trial) {
        SCOPED_TRACE(trial);
        const auto n = static_cast<std::size_t>(pick(1, 7));
        const auto m = static_cast<std::size_t>(pick(0, 6));
        std::vector<std::vector<double>> a(m, std::vector<double>(n));
        std::vector<Qp::Sides> sides;
        for (auto &row : a) {
            for (double &v : row) {
                v = pick(0, 2) == 0.0 ? 0.0 : pick(-3, 3);
            }
            const int kind = static_cast<int>(pick(0, 7));
            sides.push_back(kind == 0  ? Qp::Sides{0.0, 0.0}
                            : kind < 4 ? Qp::Sides{-kInf, pick(0, 6)}
                                       : Qp::Sides{pick(-6, 0), pick(1, 6)});
        }
        std::vector<Qp::Sides> box;
        for (std::size_t j = 0; j < n; ++j) {
            const double lower = pick(0, 1) == 0.0 ? 0.0 : pick(-5, -1);
            box.push_back(
                {pick(0, 8) == 0.0 ? -kInf : lower, pick(0, 5) == 0.0 ? kInf : pick(1, 5)});
        }
        Qp q{a, sides, box};
        for (double &c : q.cost) {
            c = pick(-4, 4);
        }
        const KernelResult r = solve(q.input());
        total_steps += r.optimality.steps;
        sides_left += r.optimality.released_sides;
        Dyadic exact = dy_zero(); // 0 at the start
        long double objective = 0.0L;
        for (std::size_t j = 0; j < n; ++j) {
            exact = dy_add(exact, dy_mul(decode(q.cost[j]), decode(r.x[j])));
            objective += static_cast<long double>(q.cost[j]) * r.x[j];
        }
        EXPECT_LE(dy_sign(exact), 0);
        EXPECT_EQ(r.expand_length, kExpandLength + kExpandLengthIncrement * r.counters.resets_a);
        if (r.status == KernelStatus::kOptimal) {
            ++terminal;
            const Bound best = weak_duality(q, a, r.labels.state);
            ASSERT_TRUE(best.exists);
            EXPECT_NEAR(static_cast<double>(objective - best.value), 0.0, 1e-7);
        } else {
            EXPECT_TRUE(r.reason == KernelReason::kUnbounded ||
                        r.reason == KernelReason::kUnboundedUncertified)
                << to_string(r.reason);
            EXPECT_EQ(r.reason, r.optimality.ray_exact == 1 ? KernelReason::kUnbounded
                                                            : KernelReason::kUnboundedUncertified)
                << to_string(r.reason);
            ++unbounded;
            KernelInput boxed = q.input();
            double last = static_cast<double>(objective);
            for (const double radius : {1e3, 1e4}) {
                boxed.trust_radius = radius;
                const KernelResult far = minimize(boxed, {});
                ASSERT_EQ(far.status, KernelStatus::kOptimal) << to_string(far.reason);
                double value = 0.0;
                for (std::size_t j = 0; j < n; ++j) {
                    value += q.cost[j] * far.x[j];
                }
                EXPECT_LT(value, last - 50.0);
                last = value;
            }
        }
        const KernelResult again = minimize(q.input(), {});
        EXPECT_EQ(again.x, r.x);
        EXPECT_EQ(again.labels.state, r.labels.state);
        EXPECT_EQ(again.iterations, r.iterations);
        KernelOptions other;
        other.price_rule = PriceRule::kLargestPrice;
        const KernelResult second = minimize(q.input(), {}, other);
        EXPECT_TRUE(second.status == r.status && second.reason == r.reason);
    }
    EXPECT_GT(terminal, 1000);
    EXPECT_GT(unbounded, 100);
    RecordProperty("terminal", terminal);
    RecordProperty("unbounded", unbounded);
    RecordProperty("steps", static_cast<int>(total_steps));
    RecordProperty("sides_left", static_cast<int>(sides_left));
}

// The squares of the multipliers are no doubles; their bounds are, and the signs are certified. At
// the limit one multiplier of the caller's row is not finite either: then none is returned.
TEST_F(OptimalityPhase, MultipliersAtTheEndOfTheRange) {
    Qp q{{{1e-10, 0.0, 0.0}}, {{1.0, kInf}}, {{0.0, 1e12}, {0.0, 1.0}, {0.0, 1.0}}};
    q.cost = {1e300, -1e300, -1e300};
    options.max_iterations = 4;
    KernelResult r = solve(q.input());
    EXPECT_EQ(r.reason, KernelReason::kIterationCap) << to_string(r.reason);
    EXPECT_EQ(r.optimality.iterations, 2);
    EXPECT_EQ(r.x, (std::vector<double>{1e10, 1.0, 1.0}));
    EXPECT_EQ(r.row_multipliers, (std::vector<double>{0.0}));
    EXPECT_EQ(r.bound_multipliers, (std::vector<double>{0.0, 0.0, 0.0}));

    q = Qp{{{1.0, 0.0, 0.0}}, {{1e10, kInf}}, {{0.0, 1e12}, {0.0, 1.0}, {0.0, 1.0}}};
    q.cost = {1e300, -1e300, -1e300};
    r = solve(q.input());
    EXPECT_EQ(r.reason, KernelReason::kIterationCap) << to_string(r.reason);
    EXPECT_EQ(r.x, (std::vector<double>{1e10, 1.0, 1.0}));
    EXPECT_EQ(r.row_multipliers, (std::vector<double>{1e300}));
    EXPECT_EQ(r.bound_multipliers, (std::vector<double>{0.0, -1e300, -1e300}));
}

// Started from any labels and any point in the box, rows and columns in units of their own, some
// with a small H. At a "terminal" point no other feasible one is better to first order: x minimizes
// g'y over the polyhedron, g the gradient at x.
TEST_F(OptimalityPhase, RandomWarmStarts) {
    std::mt19937_64 rng(20261223);
    const auto pick = [&](int lo, int hi) {
        return static_cast<double>(
            lo + static_cast<int>(rng() % static_cast<std::uint64_t>(hi - lo + 1)));
    };
    int terminal = 0;
    int terminal_with_h = 0;
    int unbounded = 0;
    int others = 0;
    int beyond = 0;
    int optimal = 0;
    int strict = 0;
    int strict_superbasic = 0; // of these, with a superbasic label: no corner
    int factorized = 0;        // called optimal without a certificate
    int misses = 0;            // of both, no minimizer in exact arithmetic
    int second_order = 0;
    int row_feasibility = 0;
    for (int trial = 0; trial < 4000; ++trial) {
        SCOPED_TRACE(trial);
        const auto n = static_cast<std::size_t>(pick(1, 6));
        const auto m = static_cast<std::size_t>(pick(1, 5));
        std::vector<double> unit(n);
        for (double &u : unit) {
            u = std::ldexp(1.0, static_cast<int>(pick(-4, 4)));
        }
        std::vector<std::vector<double>> a(m, std::vector<double>(n));
        std::vector<Qp::Sides> sides;
        for (auto &row : a) {
            const double r = std::ldexp(1.0, static_cast<int>(pick(-4, 4)));
            for (std::size_t j = 0; j < n; ++j) {
                row[j] = pick(0, 2) == 0.0 ? 0.0 : pick(-3, 3) * r * unit[j];
            }
            const double upper = r * pick(0, 6);
            sides.push_back(pick(0, 1) == 0.0 ? Qp::Sides{-kInf, upper}
                                              : Qp::Sides{r * pick(-6, 0), upper});
        }
        std::vector<Qp::Sides> box;
        KernelStart start;
        start.kind = StartKind::kWarm;
        for (std::size_t j = 0; j < n; ++j) {
            const double lower = pick(-5, 0);
            const double upper = pick(1, 5);
            box.push_back({pick(0, 8) == 0.0 ? -kInf : lower / unit[j],
                           pick(0, 5) == 0.0 ? kInf : upper / unit[j]});
            start.x.push_back((lower + (upper - lower) * pick(0, 4) / 4.0) / unit[j]);
        }
        Qp q{a, sides, box};
        std::size_t basics = 0;
        for (std::size_t l = 0; l < n + m; ++l) {
            const int kind = static_cast<int>(pick(0, 3));
            const bool basic = kind < 2 && basics < m;
            basics += basic ? 1 : 0;
            const bool lower = l < n ? q.lower[l] > -kInf : q.row_lower[l - n] > -kInf;
            const bool upper = l < n ? q.upper[l] < kInf : q.row_upper[l - n] < kInf;
            start.labels.state.push_back(basic                             ? S::kBasic
                                         : kind == 2 || (!lower && !upper) ? S::kSuperbasic
                                                                           : S::kNonbasic);
            start.labels.side.push_back(lower && (!upper || pick(0, 1) == 0.0)
                                            ? NonbasicSide::kLower
                                            : NonbasicSide::kUpper);
        }
        std::vector<std::vector<double>> h(n, std::vector<double>(n, 0.0));
        const bool quadratic = pick(0, 3) == 0.0;
        for (std::size_t j = 0; j < n; ++j) {
            q.cost[j] = pick(-4, 4) * unit[j];
            for (std::size_t k = 0; quadratic && k <= j; ++k) {
                h[j][k] = h[k][j] = pick(-1, 1) * unit[j] * unit[k] / 64.0;
            }
        }
        const Hessian hessian(h);
        KernelInput in = q.input();
        if (quadratic) {
            in.hessian = hessian.view();
        }
        KernelOptions options;
        options.certify_second_order = true;
        const KernelResult r = minimize(in, start, options);
        // Where a ray does not stand the point can be anywhere.
        if (r.status == KernelStatus::kOptimal ||
            (r.status == KernelStatus::kInexact && r.optimality.unbounded_withheld == 0)) {
            ++terminal;
            optimal += r.status == KernelStatus::kOptimal ? 1 : 0;
            second_order += r.reason == KernelReason::kSecondOrderUnverified ? 1 : 0;
            row_feasibility += r.reason == KernelReason::kRowFeasibility ? 1 : 0;
            bool convex = true; // by its entries
            for (std::size_t j = 0; j < n; ++j) {
                for (std::size_t k = 0; k < n; ++k) {
                    convex = convex && (j == k ? h[j][k] >= 0.0 : h[j][k] == 0.0);
                }
            }
            if (r.rows_beyond_tol > 0) {
                EXPECT_EQ(r.status, KernelStatus::kInexact);
                EXPECT_EQ(r.reason, KernelReason::kRowFeasibility) << to_string(r.reason);
            } else if (convex) {
                EXPECT_EQ(r.status, KernelStatus::kOptimal) << to_string(r.reason);
            } else if (r.status != KernelStatus::kOptimal) {
                EXPECT_EQ(r.reason, KernelReason::kSecondOrderUnverified) << to_string(r.reason);
            }
            if (r.status == KernelStatus::kOptimal) {
                const auto read = hven::kernel_sets::check_end(in, r);
                ASSERT_TRUE(read.has_value());
                EXPECT_EQ(read->false_word, "");
                misses += read->reduced == hven::kernel_test::OptimalReading::Reduced::kMiss;
                ASSERT_TRUE(r.finished.has_value());
                EXPECT_EQ(r.finished->report == hven::detail::cert::SecondOrder::kConvex, convex);
                factorized += r.finished->report == hven::detail::cert::SecondOrder::kIndicated;
                if (r.finished->report == hven::detail::cert::SecondOrder::kCertified) {
                    ++strict;
                    strict_superbasic +=
                        std::count(r.labels.state.begin(), r.labels.state.end(), S::kSuperbasic) > 0
                            ? 1
                            : 0;
                }
            }
            terminal_with_h += quadratic ? 1 : 0;
            Qp there = q;
            long double value = 0.0L;
            for (std::size_t j = 0; j < n; ++j) {
                for (std::size_t k = 0; k < n; ++k) {
                    there.cost[j] += h[j][k] * r.x[k];
                }
                value += static_cast<long double>(there.cost[j]) * r.x[j];
            }
            const Bound best = weak_duality(there, a, r.labels.state, 1e-6L);
            ASSERT_TRUE(best.exists);
            EXPECT_NEAR(static_cast<double>(value - best.value), 0.0, 1e-5);
            // A shift below kNontrivialShift is not taken back before an end. It belongs to the
            // scaled row, so in the caller's it can be more than the tolerance.
            beyond += accepts(in, r.x) ? 0 : 1;
            EXPECT_LT(r.row_violation_abs, 1e-7);
        } else {
            const bool says_unbounded = r.reason == KernelReason::kUnbounded ||
                                        r.reason == KernelReason::kUnboundedUncertified;
            unbounded += says_unbounded ? 1 : 0;
            others += says_unbounded ? 0 : 1;
            if (says_unbounded) {
                EXPECT_EQ(r.reason, r.optimality.ray_exact == 1
                                        ? KernelReason::kUnbounded
                                        : KernelReason::kUnboundedUncertified)
                    << to_string(r.reason);
            }
        }
    }
    EXPECT_GT(terminal, 2000);
    EXPECT_GT(terminal_with_h, 100);
    EXPECT_GT(unbounded, 100);
    EXPECT_LT(others, 20);
    EXPECT_LT(beyond, 40);
    EXPECT_GT(strict, 0);
    EXPECT_GT(strict_superbasic, 0);
    EXPECT_GT(factorized, 0);
    EXPECT_EQ(misses, 0);
    std::printf("RandomWarmStarts: strict %d, with a superbasic label %d, factorized %d, "
                "optimal %d, second_order_unverified %d, row_feasibility %d\n",
                strict, strict_superbasic, factorized, optimal, second_order, row_feasibility);
    RecordProperty("terminal", terminal);
    RecordProperty("terminal_with_h", terminal_with_h);
    RecordProperty("unbounded", unbounded);
    RecordProperty("others", others);
    RecordProperty("beyond", beyond);
}

namespace {

struct LowRankProblem {
    Qp q;
    std::vector<Index> outer;
    std::vector<Index> inner;
    std::vector<double> values;
    std::vector<double> u;
    std::vector<double> theta;
    std::vector<double> v;
    std::vector<std::vector<double>> dense;

    explicit LowRankProblem(const std::vector<std::vector<double>> &rows,
                            const std::vector<Qp::Sides> &sides, const std::vector<Qp::Sides> &box,
                            std::mt19937_64 &rng, bool psd)
        : q(rows, sides, box) {
        const Index n = q.a.n;
        const Index p = psd ? 3 : 0;
        const Index qn = 1;
        theta = psd ? std::vector<double>{4.0, 1.0, 1.0} : std::vector<double>{};
        u.assign(static_cast<std::size_t>(n * p), 0.0);
        v.assign(static_cast<std::size_t>(n * qn), 0.0);
        for (Index j = 0; j < n; ++j) {
            for (Index k = 0; k < p; ++k) {
                u[static_cast<std::size_t>(j + k * n)] =
                    static_cast<double>(static_cast<int>(rng() % 9) - 4) * 0.25;
            }
            if (psd) {
                v[static_cast<std::size_t>(j)] = u[static_cast<std::size_t>(j)];
            } else {
                v[static_cast<std::size_t>(j)] = 1.0;
            }
        }
        outer.resize(static_cast<std::size_t>(n + 1));
        inner.resize(static_cast<std::size_t>(n));
        values.assign(static_cast<std::size_t>(n), 1.0);
        for (Index j = 0; j < n; ++j) {
            outer[static_cast<std::size_t>(j)] = j;
            inner[static_cast<std::size_t>(j)] = j;
        }
        outer[static_cast<std::size_t>(n)] = n;
        dense.assign(static_cast<std::size_t>(n),
                     std::vector<double>(static_cast<std::size_t>(n), 0.0));
        for (Index j = 0; j < n; ++j) {
            for (Index i = 0; i < n; ++i) {
                double sum = i == j ? 1.0 : 0.0;
                for (Index k = 0; k < p; ++k) {
                    const auto uj = static_cast<std::size_t>(j + k * n);
                    const auto ui = static_cast<std::size_t>(i + k * n);
                    sum += theta[static_cast<std::size_t>(k)] * u[uj] * u[ui];
                }
                for (Index k = 0; k < qn; ++k) {
                    const auto vj = static_cast<std::size_t>(j + k * n);
                    const auto vi = static_cast<std::size_t>(i + k * n);
                    sum -= v[vj] * v[vi];
                }
                dense[static_cast<std::size_t>(j)][static_cast<std::size_t>(i)] = sum;
            }
        }
    }
    [[nodiscard]] KernelInput input() const {
        KernelInput in = q.input();
        in.hessian = {
            q.a.n,
            outer.data(),
            inner.data(),
            values.data(),
            {q.a.n, static_cast<Index>(theta.size()), 1, u.data(), theta.data(), v.data()}};
        return in;
    }
};

} // namespace

// Convex QPs with n = 30 and p + q = 4, with bounds, rows and free variables: the low-rank Hessian
// and the same matrix stored in full end alike, whether H is declared convex or not.
TEST_F(OptimalityPhase, RandomConvexProblemsWithALowRankHessian) {
    std::mt19937_64 rng(20261229);
    for (int trial = 0; trial < 30; ++trial) {
        SCOPED_TRACE(trial);
        const Index n = 30;
        std::vector<std::vector<double>> rows(8, std::vector<double>(static_cast<std::size_t>(n)));
        std::vector<Qp::Sides> sides;
        for (std::vector<double> &row : rows) {
            for (double &v : row) {
                if (rng() % 4 == 0) {
                    v = static_cast<double>(static_cast<int>(rng() % 5) - 2);
                }
            }
            const int kind = static_cast<int>(rng() % 3);
            const double side = static_cast<double>(1 + rng() % 4);
            sides.push_back(kind == 0   ? Qp::Sides{-kInf, side}
                            : kind == 1 ? Qp::Sides{-side, kInf}
                                        : Qp::Sides{-side, side});
        }
        std::vector<Qp::Sides> box;
        for (Index j = 0; j < n; ++j) {
            const int kind = static_cast<int>(rng() % 4);
            if (kind == 0) {
                box.push_back({-kInf, kInf});
            } else {
                const double side = static_cast<double>(1 + rng() % 4);
                box.push_back({-side, side});
            }
        }
        LowRankProblem low(rows, sides, box, rng, true);
        for (double &c : low.q.cost) {
            c = static_cast<double>(static_cast<int>(rng() % 9) - 4) * 0.25;
        }
        const Hessian whole(low.dense);
        for (const bool declared : {false, true}) {
            SCOPED_TRACE(declared);
            KernelInput in = low.input();
            in.convex_declared = declared;
            KernelInput full = in;
            full.hessian = whole.view();
            KernelOptions options;
            const KernelResult a = minimize(in, {}, options);
            const KernelResult b = minimize(full, {}, options);
            EXPECT_EQ(a.status, b.status) << to_string(a.reason) << " / " << to_string(b.reason);
            ASSERT_EQ(a.x.size(), static_cast<std::size_t>(n));
            ASSERT_EQ(b.x.size(), static_cast<std::size_t>(n));
            double worst = 0.0;
            for (Index j = 0; j < n; ++j) {
                worst = std::max(worst, std::abs(a.x[static_cast<std::size_t>(j)] -
                                                 b.x[static_cast<std::size_t>(j)]));
            }
            EXPECT_LE(worst, 1e-9);
        }
    }
}

TEST_F(OptimalityPhase, AnIndefiniteLowRankVDoesNotSayConvex) {
    std::mt19937_64 rng(20261230);
    const Index n = 30;
    std::vector<std::vector<double>> rows(4, std::vector<double>(static_cast<std::size_t>(n)));
    std::vector<Qp::Sides> sides;
    for (std::vector<double> &row : rows) {
        for (double &v : row) {
            if (rng() % 5 == 0) {
                v = static_cast<double>(static_cast<int>(rng() % 5) - 2);
            }
        }
        sides.push_back({-4.0, 4.0});
    }
    std::vector<Qp::Sides> box(static_cast<std::size_t>(n), Qp::Sides{-1.0, 1.0});
    LowRankProblem low(rows, sides, box, rng, false);
    for (double &c : low.q.cost) {
        c = static_cast<double>(static_cast<int>(rng() % 9) - 4) * 0.25;
    }
    const Hessian whole(low.dense);
    KernelInput in = low.input();
    KernelInput full = in;
    full.hessian = whole.view();
    const KernelResult a = minimize(in, {});
    const KernelResult b = minimize(full, {});
    if (a.finished) {
        EXPECT_NE(a.finished->report, hc::SecondOrder::kConvex);
    }
    if (b.finished) {
        EXPECT_NE(b.finished->report, hc::SecondOrder::kConvex);
    }
    EXPECT_EQ(a.status, b.status) << to_string(a.reason) << " / " << to_string(b.reason);
}

// (a) H = e0 e0' and c = (0, 0, -1): along e2, Hd = 0 and c'd = -1, so the objective falls without
// limit. (b) H = -e2 e2' and the same cost: along e2 the curvature is -1. (c) H = e2 e2' and the
// same cost: the minimum is x2 = 1, where Hx + c = 0.
TEST_F(OptimalityPhase, AnUnboundedLowRankHessian) {
    const Qp q{{}, {}, {{-kInf, kInf}, {-kInf, kInf}, {-kInf, kInf}}};
    const std::vector<double> cost{0.0, 0.0, -1.0};
    const std::vector<double> u0{1.0, 0.0, 0.0};
    const std::vector<double> u2{0.0, 0.0, 1.0};
    const std::vector<double> v2{0.0, 0.0, 1.0};
    const std::vector<double> theta{1.0};

    KernelInput low = q.input();
    low.cost = cost;
    low.hessian = {3, nullptr, nullptr, nullptr, {3, 1, 0, u0.data(), theta.data(), nullptr}};
    const Hessian full({{1.0, 0.0, 0.0}, {0.0, 0.0, 0.0}, {0.0, 0.0, 0.0}});
    KernelInput dense = low;
    dense.hessian = full.view();
    KernelResult r = solve(low);
    EXPECT_EQ(r.reason, KernelReason::kUnbounded) << to_string(r.reason);
    KernelResult s = solve(dense);
    EXPECT_EQ(r.status, s.status);
    EXPECT_EQ(r.reason, s.reason);

    low.hessian = {3, nullptr, nullptr, nullptr, {3, 0, 1, nullptr, nullptr, v2.data()}};
    const Hessian negative({{0.0, 0.0, 0.0}, {0.0, 0.0, 0.0}, {0.0, 0.0, -1.0}});
    dense.hessian = negative.view();
    r = solve(low);
    s = solve(dense);
    EXPECT_NE(r.status, KernelStatus::kOptimal);
    EXPECT_TRUE(r.reason == KernelReason::kUnbounded ||
                r.reason == KernelReason::kUnboundedUncertified)
        << to_string(r.reason);
    EXPECT_TRUE(s.reason == KernelReason::kUnbounded ||
                s.reason == KernelReason::kUnboundedUncertified)
        << to_string(s.reason);
    EXPECT_EQ(r.status, s.status);

    low.hessian = {3, nullptr, nullptr, nullptr, {3, 1, 0, u2.data(), theta.data(), nullptr}};
    const Hessian positive({{0.0, 0.0, 0.0}, {0.0, 0.0, 0.0}, {0.0, 0.0, 1.0}});
    dense.hessian = positive.view();
    r = solve(low);
    s = solve(dense);
    EXPECT_EQ(r.status, KernelStatus::kOptimal) << to_string(r.reason);
    EXPECT_EQ(r.reason, KernelReason::kNone);
    EXPECT_EQ(r.x, (std::vector<double>{0.0, 0.0, 1.0}));
    EXPECT_EQ(s.status, r.status);
    EXPECT_EQ(s.x, r.x);
}

// With S = I and u = (1, 1, 1, 1), theta = 1, H = I + u u' and c = (-4, -4, -4, -4): the minimizer
// is the interior point x = (4/5, 4/5, 4/5, 4/5), where H x + c = 0. Room for two superbasics is
// too little and ends with kSizeLimit; the default limit is optimal there.
TEST_F(OptimalityPhase, ALowRankProblemReachesTheSuperbasicLimit) {
    constexpr Index n = 4;
    Qp q({}, {}, std::vector<Qp::Sides>(static_cast<std::size_t>(n), {-10.0, 10.0}));
    q.cost.assign(n, -4.0);
    const std::vector<Index> outer{0, 1, 2, 3, 4};
    const std::vector<Index> inner{0, 1, 2, 3};
    const std::vector<double> values{1.0, 1.0, 1.0, 1.0};
    const std::vector<double> u{1.0, 1.0, 1.0, 1.0};
    const std::vector<double> theta{1.0};
    KernelInput in = q.input();
    in.hessian = {
        n, outer.data(), inner.data(), values.data(), {n, 1, 0, u.data(), theta.data(), nullptr}};
    options.superbasic_limit = 2;
    KernelResult r = solve(in);
    EXPECT_EQ(r.status, KernelStatus::kSizeLimit) << to_string(r.reason);
    options.superbasic_limit = 1000;
    r = solve(in);
    EXPECT_EQ(r.status, KernelStatus::kOptimal) << to_string(r.reason);
    for (const double x : r.x) {
        EXPECT_NEAR(x, 0.8, 1e-9);
    }
}

// With H = u u', u = (1, 0), theta = 1, the row x0 + x1 = 0 and x0 in [0, 1], x1 free, the price
// of x0 at 0 is c0 - c1 = -5e-6 while |g0| = 1e4: without a cap the unit 1e-5 holds x0 at 0; with
// a cap of 1e-7 x0 moves to the minimizer 5e-6. The low-rank and full H end alike, with the same
// x, multipliers and weakly held labels.
TEST_F(OptimalityPhase, APriceCapDecidesWithALowRankHessian) {
    Qp q{{{1.0, 1.0}}, {{0.0, 0.0}}, {{0.0, 1.0}, {-kInf, kInf}}};
    q.cost = {-1e4, -9999.999995};
    const std::vector<double> u{1.0, 0.0};
    const std::vector<double> theta{1.0};
    KernelInput low = q.input();
    low.optimality_tolerance = 1e-9;
    low.hessian = {2, nullptr, nullptr, nullptr, {2, 1, 0, u.data(), theta.data(), nullptr}};
    const Hessian h({{1.0, 0.0}, {0.0, 0.0}});
    KernelInput full = low;
    full.hessian = h.view();
    KernelStart start;
    start.kind = StartKind::kWarm;
    start.x = {0.0, 0.0};
    start.labels.state = {S::kNonbasic, S::kBasic, S::kNonbasic};
    start.labels.side = {NonbasicSide::kLower, NonbasicSide::kLower, NonbasicSide::kLower};

    const KernelResult uncapped = solve(low, start);
    EXPECT_EQ(uncapped.status, KernelStatus::kOptimal) << to_string(uncapped.reason);
    EXPECT_EQ(uncapped.x[0], 0.0);

    const std::vector<double> cap{1e-7, 1e-7};
    low.price_cap = cap;
    full.price_cap = cap;
    const KernelResult a = solve(low, start);
    const KernelResult b = solve(full, start);
    EXPECT_EQ(a.status, KernelStatus::kOptimal) << to_string(a.reason);
    EXPECT_EQ(a.status, b.status);
    EXPECT_EQ(a.reason, b.reason);
    ASSERT_EQ(a.x.size(), 2U);
    EXPECT_NEAR(a.x[0], 5e-6, 1e-12);
    EXPECT_NEAR(a.x[1], -5e-6, 1e-12);
    for (std::size_t k = 0; k < a.x.size(); ++k) {
        EXPECT_NEAR(a.x[k], b.x[k], 1e-14);
    }
    ASSERT_EQ(a.row_multipliers.size(), b.row_multipliers.size());
    for (std::size_t k = 0; k < a.row_multipliers.size(); ++k) {
        EXPECT_NEAR(a.row_multipliers[k], b.row_multipliers[k], 1e-9);
    }
    ASSERT_EQ(a.bound_multipliers.size(), b.bound_multipliers.size());
    for (std::size_t k = 0; k < a.bound_multipliers.size(); ++k) {
        EXPECT_NEAR(a.bound_multipliers[k], b.bound_multipliers[k], 1e-9);
    }
    ASSERT_TRUE(a.finished.has_value());
    ASSERT_TRUE(b.finished.has_value());
    EXPECT_EQ(a.finished->weakly_held, b.finished->weakly_held);
}

} // namespace

// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// What the loop has found for one set of superbasic labels must not be used for another: the
// refusals, the direction. The paths are worked out by hand. The numbers are
// powers of two and small fractions, and the solves meet them without rounding, unless a test says
// otherwise. A side that no input reaches, a column that repairs have barred, comes in through
// OptimalityPhaseSeam.

#include <algorithm>
#include <cstddef>
#include <optional>
#include <span>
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
using Seam = hven::detail::testing::BasisFactorSeam;
using Report = hven::detail::cert::SecondOrder;
using S = LabelState;
namespace hc = hven::detail::cert;
using Point = std::vector<double>;

constexpr Qp::Sides kFree{-kInf, kInf};

class LabelChange : public ::testing::Test {
  protected:
    void SetUp() override {
        Phase::reset();
        Seam::reset();
    }
    void TearDown() override {
        Phase::reset();
        Seam::reset();
    }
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
    static void expect_point(const KernelResult &r, const Point &x, double error = 1e-13) {
        ASSERT_EQ(r.x.size(), x.size());
        for (std::size_t k = 0; k < x.size(); ++k) {
            EXPECT_NEAR(r.x[k], x[k], error) << k;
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
    KernelResult solve_carried_exchange() {
        // The second row lets a repair replace a basic label while x1 stays basic.
        Qp q{{{0.25, 1.0, -1.0, 0.0, 0.0}, {0.0, 0.0, 0.0, 0.0, 1.0}},
             {{0.0, 0.0}, {0.0, 0.0}},
             {kFree, {0.0, 10.0}, {-10.0, 1.0}, kFree, kFree}};
        q.cost = {0.0, -2.0, 0.0, 0.0, 0.0};
        begin({S::kSuperbasic, S::kNonbasic, S::kBasic, S::kSuperbasic, S::kBasic, S::kNonbasic,
               S::kNonbasic},
              5);
        return solve(q, {{1.0, 0.0, 0.0, 0.0, 0.0},
                         {0.0, 1.0, 0.0, 0.0, 0.0},
                         {0.0, 0.0, 0.5, 0.0, 0.0},
                         {0.0, 0.0, 0.0, 1.0, 0.0},
                         {0.0, 0.0, 0.0, 0.0, 4.0}});
    }

    static void spoil_carried_solve(int &bad_solves) {
        Phase::on_entering = [&](EnteringColumn &c) {
            if (c.carried && c.label == 1 && c.entry != 0.0 && bad_solves == 0) {
                Seam::on_solve = [&](Seam::Solve side, std::span<double> out) {
                    if (side == Seam::Solve::kForward && bad_solves < 2) {
                        // One bad answer alone can be fixed by refinement.
                        out[0] += 0x1p-10;
                        ++bad_solves;
                    }
                };
            }
        };
    }

    static void expect_labels(std::span<const Index> found, const std::vector<Index> &expected) {
        std::vector<Index> sorted(found.begin(), found.end());
        std::ranges::sort(sorted);
        EXPECT_EQ(sorted, expected);
    }

    static void expect_reduced_matrix(const hc::ReducedFactor &f, const std::vector<Index> &labels,
                                      const Point &diagonal) {
        expect_labels(f.labels(), labels);
        ASSERT_TRUE(f.stands());
        EXPECT_FALSE(f.updated());
        for (std::size_t l = 0; l < labels.size(); ++l) {
            const Index j = f.position(labels[l]);
            ASSERT_GE(j, 0) << labels[l];
            for (Index i = 0; i <= j; ++i) {
                double value = 0.0;
                for (Index k = 0; k <= i; ++k) {
                    value += f.entry(k, i) * f.entry(k, j);
                }
                EXPECT_NEAR(value, i == j ? diagonal[l] : 0.0, 1e-13)
                    << "labels " << f.labels()[static_cast<std::size_t>(i)] << ", " << labels[l];
            }
        }
    }

    static void expect_carried_end(const KernelResult &r, double error = 1e-13) {
        EXPECT_EQ(r.status, KernelStatus::kOptimal) << to_string(r.reason);
        EXPECT_EQ(r.reason, KernelReason::kNone) << to_string(r.basis_reason);
        ASSERT_TRUE(r.finished.has_value());
        EXPECT_EQ(r.finished->report, Report::kConvex);
        expect_point(r, {-4.0 / 17.0, 18.0 / 17.0, 1.0, 0.0, 0.0}, error);
    }

    KernelStart start;
    KernelOptions options;
    double tolerance = 1e-9;
    std::vector<TraceEvent> trace;
};

// ---- a label that is held ----------------------------------------------------------------------

// H over x0 and x1 is (1, 2; 2, 1): x0 is taken, and conjugate to it x1 has the curvature -3 and is
// held. x2 >= 0 with the cost -7/8 and the terms x0 x2 / 2 and x1 x2 / 2 moves along (-1/2, 0, 1),
// with the curvature 3/4, until x0 is at -1/4 after 1/2, and goes on alone for 1/2. Now the
// multiplier of x1 is -1/2 + 1/2 = 0 again, and conjugate to x2 its curvature is 1 - 1/4. Nothing
// is to be gained by x1 and it stays held, but the factorization at the end takes it: what was
// found beside x0 is no part of that. So it is with (1, 1; 1, 1 + 2^-47) and x1 x2 / 4, where the
// curvature 2^-47 is too small beside x0.
TEST_F(LabelChange, ALabelHeldBesideAnotherOneIsTakenAtTheEnd) {
    Qp q{{}, {}, {{-0.25, 10.0}, kFree, {0.0, 10.0}}};
    q.cost = {0.0, 0.0, -0.875};
    for (const bool small : {false, true}) {
        SCOPED_TRACE(small);
        Phase::holds_back = [](hc::Index l) { return l == 1; }; // the largest entry is its own
        const double mixed = small ? 1.0 : 2.0;
        const double own = small ? 1.0 + 0x1p-47 : 1.0;
        const double other = 0.25 * mixed;
        const KernelResult r =
            solve(q, {{1.0, mixed, 0.5}, {mixed, own, other}, {0.5, other, 1.0}});
        expect_end(r, KernelStatus::kOptimal, KernelReason::kNone, Report::kIndicated,
                   {-0.25, 0.0, 1.0});
        expect_steps({{0, 0.5}, {-1, 0.5}});
        EXPECT_EQ(r.reduced.start_taken, 1);
        EXPECT_EQ(r.finished->evidence.joint_labels, 2);
        EXPECT_EQ(r.labels.state, (std::vector<S>{S::kNonbasic, S::kTemporary, S::kSuperbasic}));
    }
}

// min 2 x0^2 - x1^2 + x2^2 / 2 - 4 x0 with x1 = x0 + x2 <= 1 and x0 >= 0. With x1 basic the
// curvature along x2 is 1 - 2, and x2 is held. x0 moves until x1 is at 1 after 1 and takes its
// place in the basis. With x0 basic the curvature along x2 is 1 + 4, and all multipliers but that
// of x1, -2, are 0: the factorization at the end takes x2.
TEST_F(LabelChange, ALabelHeldWithAnotherBasisIsTakenAtTheEnd) {
    Qp q{{{1.0, -1.0, 1.0}}, {{0.0, 0.0}}, {{0.0, 10.0}, {-10.0, 1.0}, kFree}};
    q.cost = {-4.0, 0.0, 0.0};
    begin({S::kNonbasic, S::kBasic, S::kSuperbasic, S::kNonbasic}, 3);
    const KernelResult r = solve(q, {{4.0, 0.0, 0.0}, {0.0, -2.0, 0.0}, {0.0, 0.0, 1.0}});
    expect_end(r, KernelStatus::kOptimal, KernelReason::kNone, Report::kIndicated, {1.0, 1.0, 0.0});
    expect_steps({{1, 1.0}});
    EXPECT_EQ(r.reduced.start_taken, 0);
    EXPECT_EQ(r.finished->evidence.joint_labels, 1);
    EXPECT_EQ(r.labels.state,
              (std::vector<S>{S::kBasic, S::kNonbasic, S::kTemporary, S::kNonbasic}));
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
// Its entry in the row of x2 is the larger one, 1 against 1/4, and it enters. The factor is formed
// anew with the other basis, where x0 has the slope 1/4 and the curvature 17/16 along (1, -1/4, 0):
// one Newton step leads to x0 = -4/17.
TEST_F(LabelChange, TheReleasedLabelEntersWithTheLargerEntry) {
    Qp q{{{0.25, 1.0, -1.0}}, {{0.0, 0.0}}, {kFree, {0.0, 10.0}, {-10.0, 1.0}}};
    q.cost = {0.0, -2.0, 0.0};
    begin({S::kSuperbasic, S::kNonbasic, S::kBasic, S::kNonbasic}, 3);
    const KernelResult r = solve(q, {{1.0, 0.0, 0.0}, {0.0, 1.0, 0.0}, {0.0, 0.0, 0.0}});
    expect_end(r, KernelStatus::kOptimal, KernelReason::kNone, Report::kConvex,
               {-4.0 / 17.0, 18.0 / 17.0, 1.0});
    expect_steps({{2, 1.0}, {-1, 1.0}});
    EXPECT_EQ(r.reduced.exchanges_reduced, 0);
    EXPECT_EQ(r.reduced.exchanges_carried, 1);
    EXPECT_EQ(r.reduced.exchanges_carried_kept, 0);
    EXPECT_EQ(r.reduced.runs, 1);
    EXPECT_EQ(r.reduced.newton_directions, 1);
    EXPECT_EQ(r.labels.state,
              (std::vector<S>{S::kSuperbasic, S::kBasic, S::kNonbasic, S::kNonbasic}));
}

// The same with x3 superbasic, whose curvature is 1 and whose cost is 0: the factor holds two
// labels when x1 enters the basis in place of x2. It is appended before the exchange and taken out
// after, and the factor stays. Held out of the first factor, x1 enters as before.
TEST_F(LabelChange, TheReleasedLabelEntersWithTheFactorKept) {
    Qp q{{{0.25, 1.0, -1.0, 0.0}}, {{0.0, 0.0}}, {kFree, {0.0, 10.0}, {-10.0, 1.0}, kFree}};
    q.cost = {0.0, -2.0, 0.0, 0.0};
    const std::vector<Point> h{
        {1.0, 0.0, 0.0, 0.0}, {0.0, 1.0, 0.0, 0.0}, {0.0, 0.0, 0.0, 0.0}, {0.0, 0.0, 0.0, 1.0}};
    const Point expected{-4.0 / 17.0, 18.0 / 17.0, 1.0, 0.0};
    const double expected_objective = -26.0 / 17.0;
    const auto objective = [](const Point &x) {
        return 0.5 * (x[0] * x[0] + x[1] * x[1] + x[3] * x[3]) - 2.0 * x[1];
    };
    Point first_x;
    double first_objective = 0.0;
    for (const bool kept : {false, true}) {
        SCOPED_TRACE(kept);
        Phase::reset();
        if (!kept) {
            Phase::holds_back = [](hc::Index l) { return l == 3; };
        }
        begin({S::kSuperbasic, S::kNonbasic, S::kBasic, S::kSuperbasic, S::kNonbasic}, 4);
        const KernelResult r = solve(q, h);
        EXPECT_EQ(r.status, KernelStatus::kOptimal) << to_string(r.reason);
        EXPECT_EQ(r.reason, KernelReason::kNone) << to_string(r.reason);
        expect_point(r, expected);
        const double value = objective(r.x);
        EXPECT_NEAR(value, expected_objective, 1e-12);
        EXPECT_EQ(r.reduced.exchanges_carried, 1);
        EXPECT_EQ(r.reduced.exchanges_carried_kept, kept ? 1 : 0);
        if (!kept) {
            first_x = r.x;
            first_objective = value;
        } else {
            expect_point(r, first_x);
            EXPECT_NEAR(value, first_objective, 1e-12);
        }
    }
}

TEST_F(LabelChange, ACarriedColumnIsNotUsedWhenItsSolveFactorizesTheBasis) {
    int bad_solves = 0;
    spoil_carried_solve(bad_solves);
    int before_exchange = 0;
    Seam::on_factorize = [&](const Seam::Request &r) -> std::optional<Seam::FactorAnswer> {
        if (bad_solves == 2 && r.object == Seam::Object::kWorking &&
            events(trace, TraceKind::kExchange).empty()) {
            ++before_exchange;
        }
        return std::nullopt;
    };

    bool saw_lost = false;
    bool saw_rebuilt = false;
    Phase::on_factor = [&](const hc::ReducedFactor &f, std::span<const Index> basic) {
        if (events(trace, TraceKind::kExchange).empty() || saw_rebuilt) {
            return;
        }
        expect_labels(basic, {1, 4});
        if (!saw_lost) {
            saw_lost = true;
            EXPECT_FALSE(f.stands());
            expect_labels(f.labels(), {0, 3});
        } else if (f.stands()) {
            saw_rebuilt = true;
            // z0 has entries 1 at x0 and -1/4 at x1.
            expect_reduced_matrix(f, {0, 3}, {17.0 / 16.0, 1.0});
        }
    };

    const KernelResult r = solve_carried_exchange();
    EXPECT_EQ(bad_solves, 2);
    EXPECT_EQ(before_exchange, 1);
    EXPECT_TRUE(saw_lost);
    EXPECT_TRUE(saw_rebuilt);
    EXPECT_TRUE(events(trace, TraceKind::kRepair).empty());
    EXPECT_EQ(r.reduced.exchanges_carried, 1);
    EXPECT_EQ(r.reduced.exchanges_carried_kept, 0);
    expect_carried_end(r);
}

TEST_F(LabelChange, ARepairInTheCarriedColumnStopsTheExchange) {
    int bad_solves = 0;
    spoil_carried_solve(bad_solves);
    bool forced = false;
    Seam::on_factorize = [&](const Seam::Request &r) -> std::optional<Seam::FactorAnswer> {
        if (bad_solves == 2 && !forced && r.object == Seam::Object::kWorking &&
            events(trace, TraceKind::kExchange).empty()) {
            forced = true;
            return Seam::FactorAnswer{Seam::Status::kSingular, {{2, 0}}};
        }
        return std::nullopt;
    };

    bool checked = false;
    Phase::on_factor = [&](const hc::ReducedFactor &f, std::span<const Index> basic) {
        if (!checked && !events(trace, TraceKind::kRepair).empty()) {
            checked = true;
            expect_labels(basic, {4, 5});
            // x2 is free of the old basis, so its curvature is now 1/2.
            expect_reduced_matrix(f, {0, 1, 2, 3}, {1.0, 1.0, 0.5, 1.0});
        }
    };

    const KernelResult r = solve_carried_exchange();
    EXPECT_EQ(bad_solves, 2);
    EXPECT_TRUE(forced);
    EXPECT_TRUE(checked);
    const std::vector<TraceEvent> repairs = events(trace, TraceKind::kRepair);
    ASSERT_EQ(repairs.size(), 1);
    EXPECT_EQ(repairs.front().label, 2);
    EXPECT_EQ(repairs.front().value, 0.0);
    for (const TraceEvent &e : events(trace, TraceKind::kExchange)) {
        EXPECT_GT(e.iteration, repairs.front().iteration);
    }
    // Returning to the repaired side uses the working tolerance.
    expect_carried_end(r, 1e-10);
}

TEST_F(LabelChange, ARepairInTheExchangeOfTheCarriedLabelClearsTheFactor) {
    bool armed = false;
    int column_solves = 0;
    bool singular_update = false;
    bool forced = false;
    Phase::on_entering = [&](EnteringColumn &c) {
        if (c.carried && c.label == 1 && c.entry != 0.0 && !singular_update) {
            armed = true;
        }
    };
    Seam::on_solve = [&](Seam::Solve side, std::span<double>) {
        if (armed && side == Seam::Solve::kForward && events(trace, TraceKind::kExchange).empty()) {
            ++column_solves;
        }
    };
    Seam::on_update = [&](Seam::Update &u) {
        if (armed) {
            armed = false;
            singular_update = true;
            EXPECT_EQ(u.outcome, hven::detail::basis::UpdateOutcome::kOk);
            u.outcome = hven::detail::basis::UpdateOutcome::kSingular;
        }
    };
    Seam::on_factorize = [&](const Seam::Request &r) -> std::optional<Seam::FactorAnswer> {
        if (singular_update && !forced && r.object == Seam::Object::kRank) {
            forced = true;
            // Repair the other basic column so x1 must leave the reduced factor.
            return Seam::FactorAnswer{Seam::Status::kSingular, {{4, 1}}};
        }
        return std::nullopt;
    };

    bool checked = false;
    Phase::on_factor = [&](const hc::ReducedFactor &f, std::span<const Index> basic) {
        if (!checked && !events(trace, TraceKind::kRepair).empty()) {
            checked = true;
            expect_labels(basic, {1, 6});
            // The new factor takes x4 and uses x1 in z0.
            expect_reduced_matrix(f, {0, 3, 4}, {17.0 / 16.0, 1.0, 4.0});
        }
    };

    const KernelResult r = solve_carried_exchange();
    EXPECT_EQ(column_solves, 1);
    EXPECT_TRUE(singular_update);
    EXPECT_TRUE(forced);
    EXPECT_TRUE(checked);
    const std::vector<TraceEvent> repairs = events(trace, TraceKind::kRepair);
    ASSERT_EQ(repairs.size(), 1);
    EXPECT_EQ(repairs.front().label, 4);
    EXPECT_EQ(repairs.front().value, 1.0);
    const std::vector<TraceEvent> exchanges = events(trace, TraceKind::kExchange);
    ASSERT_EQ(exchanges.size(), 1);
    EXPECT_EQ(exchanges.front().label, 2);
    EXPECT_EQ(exchanges.front().iteration, repairs.front().iteration);
    expect_carried_end(r);
}

// x2 = e x0 + e x1 / 2 <= e / 2 with e = 2^-33, and x3 in no row. H over x0 and x3 is (1, b; b,
// 2^-25) with b = 2^-13, and 1 for x1, whose cost is -2: x1 moves along (0, 1, e / 2, 0) until x2
// is at e / 2 after 1. x0 enters with the larger entry, and e is a sound pivot. The direction that
// takes x2 off its side is r = (2 e, 0, 2 e^2, -2^13 e): the rate of x2 is 2^-45 of the largest
// one, below the noise of 2^-43. So there is no way on past the side, and x1 is held where it is.
// Its old direction still moves x2. With b = 0 the rate is e of the largest, and x1 goes on, along
// (-1/2, 1, 0, 0). Two iterations are made: the first phase counts one, and that of the step is the
// one that decides.
TEST_F(LabelChange, ADirectionThatVanishesHoldsTheReleasedLabel) {
    options.max_iterations = 2;
    constexpr double e = 0x1p-33;
    Qp q{{{e, 0.5 * e, -1.0, 0.0}}, {{0.0, 0.0}}, {kFree, {0.0, kInf}, {-10.0, 0.5 * e}, kFree}};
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
        expect_point(r, {0.0, 1.0, 0.5 * e, 0.0});
        expect_steps({{2, 1.0}});
        EXPECT_EQ(r.reduced.start_taken, 2);
        EXPECT_EQ(r.reduced.exchanges_reduced, 1);
        EXPECT_EQ(r.reduced.carried_to_temporary, vanishes ? 1 : 0);
        EXPECT_EQ(r.labels.state,
                  (std::vector<S>{S::kBasic, vanishes ? S::kTemporary : S::kSuperbasic,
                                  S::kNonbasic, S::kSuperbasic, S::kNonbasic}));
    }
}

// A released label that is held because no direction leads past a side has not been tried from
// there. So it is released again at once, before the last variable, whose cost is -1/16 and which
// has no term with another, and the one second chance of the solve is not taken for it. H over x0
// and x2, which are in the factor, is (1, b; b, 4 b^2) with b = 2^-46. The direction that takes x0
// off a side is a multiple of (4 b, -1), so that its rate there is below the noise of 2^-43.
// With a row, x3 = x0 + x1 / 4 <= 1/4, x1 moves alone until x3 is at 1/4 after 1, and x0 enters the
// basis. Then x1 goes on along (-1/4, 1, 1 / (16 b)) with the slope -1 and the curvature 1 + 1/16 -
// 1/64. Without a row, x0 <= 1, x1 has the terms -x0 x1 and -b x1 x2 and moves along (1, 1, 0)
// until x0 is at 1 after 1 and leaves the factor. Then x1 goes on along (0, 1, 1 / (4 b)) with the
// slope -2 and the curvature 3 - 1 / 4. The curvature of x2 is less than the error of an entry that
// the end reckons with.
TEST_F(LabelChange, ALabelHeldAtASideIsReleasedAgain) {
    constexpr double b = 0x1p-46;
    constexpr double c = 4.0 * b * b;
    for (const bool row : {true, false}) {
        SCOPED_TRACE(row);
        KernelResult r;
        if (row) {
            Qp q{{{1.0, 0.25, 0.0, -1.0, 0.0}},
                 {{0.0, 0.0}},
                 {kFree, {0.0, kInf}, kFree, {-10.0, 0.25}, {0.0, kInf}}};
            q.cost = {0.0, -2.0, 0.0, 0.0, -0.0625};
            begin({S::kSuperbasic, S::kNonbasic, S::kSuperbasic, S::kBasic, S::kNonbasic,
                   S::kNonbasic},
                  5);
            r = solve(q, {{1.0, 0.0, b, 0.0, 0.0},
                          {0.0, 1.0, 0.0, 0.0, 0.0},
                          {b, 0.0, c, 0.0, 0.0},
                          {0.0, 0.0, 0.0, 0.0, 0.0},
                          {0.0, 0.0, 0.0, 0.0, 1.0}});
        } else {
            Qp q{{}, {}, {{-10.0, 1.0}, {0.0, kInf}, kFree, {0.0, kInf}}};
            q.cost = {0.0, -4.0, 0.0, -0.0625};
            begin({S::kSuperbasic, S::kNonbasic, S::kSuperbasic, S::kNonbasic}, 4);
            r = solve(
                q,
                {{1.0, -1.0, b, 0.0}, {-1.0, 3.0, -b, 0.0}, {b, -b, c, 0.0}, {0.0, 0.0, 0.0, 1.0}});
        }
        EXPECT_EQ(r.status, KernelStatus::kInexact);
        EXPECT_EQ(r.reason, KernelReason::kSecondOrderUnverified) << to_string(r.reason);
        std::vector<hc::Index> released;
        for (const TraceEvent &e : events(trace, TraceKind::kEnter)) {
            released.push_back(e.label);
        }
        EXPECT_EQ(released, (std::vector<hc::Index>{1, 1, row ? 4 : 3}));
        expect_steps({{row ? 3 : 0, 1.0}, {-1, row ? 64.0 / 67.0 : 8.0 / 11.0}, {-1, 0.0625}});
        EXPECT_EQ(r.reduced.carried_to_temporary, 1);
        EXPECT_EQ(r.optimality.releases_put_back, 0);
        EXPECT_EQ(r.optimality.second_ledgers, 0);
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

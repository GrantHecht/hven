// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// The optimality phase of the QP kernel. It ends without a verdict in this version, so each test
// says why it ended, where, and by which steps.

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <random>
#include <vector>

#include <gtest/gtest.h>

#include <hven/detail/qp/kernel/optimality_phase.h>

#include "qp/support/cert_exact_oracle.h"
#include "qp/support/kernel_test_support.h"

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
    EXPECT_EQ(r.status, KernelStatus::kNoVerdict);
    EXPECT_EQ(r.reason, KernelReason::kTerminalUntested);
    EXPECT_EQ(r.x, (std::vector<double>{10.0, -6.0}));
    EXPECT_EQ(released(), (std::vector<Index>{0, 1}));
    EXPECT_EQ(steps(), (std::vector<double>{4.0, 6.0}));
    EXPECT_EQ(r.labels.state, (std::vector<S>{S::kNonbasic, S::kBasic, S::kNonbasic}));
    EXPECT_EQ(r.labels.side[0], NonbasicSide::kUpper);
    EXPECT_EQ(r.labels.side[2], NonbasicSide::kUpper);
    EXPECT_EQ(r.shift[0], 0.0);
    EXPECT_EQ(r.iterations, 4); // phase 1 finds the point feasible in one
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
        EXPECT_EQ(r.reason, KernelReason::kTerminalUntested);
        EXPECT_EQ(r.x, (std::vector<double>{-100.0, -1.0}));
        EXPECT_EQ(released(), scale > 16.0 ? (std::vector<Index>{1, 2}) //
                                           : (std::vector<Index>{2, 1}));
    }
    Qp tie{{}, {}, {{-1.0, 1.0}, {-1.0, 1.0}}};
    tie.cost = {1.0, -1.0};
    EXPECT_EQ(solve(tie.input()).x, (std::vector<double>{-1.0, 1.0}));
    EXPECT_EQ(released(), (std::vector<Index>{0, 1}));
}

// A multiplier of up to ten optimality tolerances times max(1, |c|, |Hx|) is 0.
TEST_F(OptimalityPhase, AMultiplierWithinTheToleranceIsNoReason) {
    Qp q{{}, {}, {{-1.0, 1.0}, {0.0, 0.0}}};
    q.cost = {0.9e-8, 0.0};
    EXPECT_EQ(solve(q.input()).x[0], 0.0);
    q.cost = {1.1e-8, 0.0};
    EXPECT_EQ(solve(q.input()).x[0], -1.0);
    q.cost = {1.1e-8, 100.0};
    EXPECT_EQ(solve(q.input()).x[0], 0.0);
    // The scale is read at the present x: 1 where the phase starts, 100 after the first step.
    Qp p{{}, {}, {{-1.0, 100.0}, {-1.0, 1.0}}};
    p.cost = {-1.0, -5e-7};
    const KernelResult r = solve(p, Hessian({{-1.0, 0.0}, {0.0, 0.0}}));
    EXPECT_EQ(r.reason, KernelReason::kTerminalUntested);
    EXPECT_EQ(r.x, (std::vector<double>{100.0, 0.0}));
    EXPECT_EQ(r.optimality.released, 1);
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

// This version can neither leave a side nor go on from a minimizer along a line, and says so.
TEST_F(OptimalityPhase, TheRulesThatAreMissingAreNamed) {
    Qp q{{}, {}, {{0.0, 10.0}}};
    q.cost = {-1.0};
    KernelResult r = solve(q.input()); // starts on its bound
    EXPECT_EQ(r.status, KernelStatus::kNoVerdict);
    EXPECT_EQ(r.reason, KernelReason::kReleaseNotAvailable);
    EXPECT_EQ(r.x[0], 0.0);
    q.cost = {1.0};
    EXPECT_EQ(solve(q.input()).reason, KernelReason::kTerminalUntested);
    q.lower = {0.0};
    q.upper = {0.0};
    q.cost = {-1.0}; // a fixed variable is not released for any sign
    EXPECT_EQ(solve(q.input()).reason, KernelReason::kTerminalUntested);

    Qp p{{}, {}, {{-10.0, 10.0}}};
    p.cost = {-1.0};
    r = solve(p, Hessian({{1.0}}));
    EXPECT_EQ(r.status, KernelStatus::kNoVerdict);
    EXPECT_EQ(r.reason, KernelReason::kReducedHessianNotAvailable);
    EXPECT_EQ(r.x[0], 1.0);
    p.upper = {0.5}; // before the minimizer
    r = solve(p, Hessian({{1.0}}));
    EXPECT_EQ(r.reason, KernelReason::kTerminalUntested);
    EXPECT_EQ(r.x[0], 0.5);
    EXPECT_EQ(r.labels.state[0], S::kNonbasic);
}

// x1 = x0 and H = (1, -1; -1, 1): d'Hd = 0 along (1, 1) by cancellation, which the rounded
// enclosure cannot tell from a small curvature of either sign. A step is as long as that allows:
// about 2^50 (1 - 12 u |x|), as the slope is -1 with an error of 12 u |x|.
class OptimalityPhaseCurvature : public OptimalityPhase {
  protected:
    KernelResult solve_from(double x) {
        Qp q{{{-1.0, 1.0}}, {{0.0, 0.0}}, {{-kInf, kInf}, {-kInf, kInf}}};
        q.cost = {-1.0, 0.0};
        const Hessian h({{1.0, -1.0}, {-1.0, 1.0}});
        KernelInput in = q.input();
        in.hessian = h.view();
        KernelStart start;
        start.kind = StartKind::kWarm;
        start.x = {x, x};
        start.labels.state = {S::kSuperbasic, S::kBasic, S::kNonbasic};
        start.labels.side.assign(3, NonbasicSide::kLower);
        return solve(in, start);
    }
};

// The steps go past 0, where the error is small. The third in a row is the last.
TEST_F(OptimalityPhaseCurvature, WithoutASignEndsAfterThreeSteps) {
    const KernelResult r = solve_from(-0x1p49);
    EXPECT_EQ(r.status, KernelStatus::kNumericalError);
    EXPECT_EQ(r.reason, KernelReason::kCurvatureUndecided);
    EXPECT_EQ(r.optimality.steps, 3);
    EXPECT_EQ(r.optimality.released, 1);
    EXPECT_EQ(r.optimality.exact_line_models, 0);
    EXPECT_GT(r.x[0], 0x1p49);
    EXPECT_EQ(r.x[0], r.x[1]);
}

// From 0 one step makes the error as large as the slope. The exact sums are asked, and they give
// the curvature 0: nothing stops the direction.
TEST_F(OptimalityPhaseCurvature, IsZeroByExactSums) {
    const KernelResult r = solve_from(0.0);
    EXPECT_EQ(r.reason, KernelReason::kUnbounded);
    EXPECT_EQ(r.optimality.steps, 1);
    EXPECT_EQ(r.optimality.exact_line_models, 1);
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
    EXPECT_EQ(r.reason, KernelReason::kTerminalUntested);
    EXPECT_EQ(r.x[0], 0.0);
    ASSERT_EQ(steps().size(), 1U);
    EXPECT_NEAR(steps()[0], 0.98e-10, 1e-24); // 1e-9 (0.99 - 0.5) / 5
    EXPECT_EQ(r.counters.resets_b, 1);
    EXPECT_EQ(r.counters.exit_tests_reevaluated, 1);
    EXPECT_EQ(r.shift[0], 0.0);
    EXPECT_EQ(r.expand_step, 0);
}

// The row's entry for x0 is below the pivot tolerance and no other column can replace its slack:
// the row ends the steps, but is not added, and x0 keeps its direction. Each step reaches the
// tolerance of the present k. After the sequence ends it is smaller, and nothing is left.
TEST_F(OptimalityPhase, ASideThatCannotBeAddedEndsTheStepOnly) {
    Qp q{{{1e-11, 1.0}}, {{-kInf, 0.0}}, {{-1000.0, 1000.0}, {0.0, 0.0}}};
    q.cost = {-1.0, 0.0};
    KernelStart start;
    start.kind = StartKind::kWarm;
    start.labels.state = {S::kSuperbasic, S::kNonbasic, S::kBasic};
    start.labels.side.assign(3, NonbasicSide::kLower);
    const KernelResult r = solve(q.input(), start);
    EXPECT_EQ(r.status, KernelStatus::kNumericalError);
    EXPECT_EQ(r.reason, KernelReason::kRankUndecided);
    EXPECT_EQ(r.optimality.capped_steps, 4); // k = 2, 3, 4, 5
    EXPECT_EQ(r.optimality.steps, 4);
    EXPECT_EQ(r.optimality.released, 1);
    ASSERT_EQ(steps().size(), 4U);
    EXPECT_NEAR(steps()[0], 69.6, 1e-9); // 1e-9 (0.5 + 0.49 * 2 / 5) / 1e-11
    EXPECT_NEAR(steps()[1], 9.8, 1e-9);
    EXPECT_NEAR(r.x[0], 99.0, 1e-9);
    EXPECT_EQ(r.labels.state, (std::vector<S>{S::kSuperbasic, S::kNonbasic, S::kBasic}));
}

// x1 = 1e8 + x0 and a way of 1e-8 to the bound of x0. The objective is -x1, whose neighbour is
// 1.5e-8 away: the error bound of the stored step is larger than its gain. Exact sums of the line
// change nothing about that. The point stays, and so does the released label.
TEST_F(OptimalityPhase, AStepBelowTheResolutionOfXIsNotMade) {
    Qp q{{{-1.0, 1.0}}, {{1e8, 1e8}}, {{-1.0, 1e-8}, {-kInf, kInf}}};
    q.cost = {0.0, -1.0};
    KernelStart start;
    start.kind = StartKind::kWarm;
    start.x = {0.0, 1e8};
    start.labels.state = {S::kSuperbasic, S::kBasic, S::kNonbasic};
    start.labels.side.assign(3, NonbasicSide::kLower);
    KernelResult r = solve(q.input(), start);
    EXPECT_EQ(r.status, KernelStatus::kNumericalError);
    EXPECT_EQ(r.reason, KernelReason::kDescentUncertified);
    EXPECT_EQ(r.x, start.x);
    EXPECT_EQ(r.labels.state, start.labels.state);
    EXPECT_EQ(r.optimality.exact_line_models, 1);
    EXPECT_EQ(r.optimality.steps, 0);
    q.upper[0] = 1e-7; // seven units
    r = solve(q.input(), start);
    EXPECT_EQ(r.reason, KernelReason::kTerminalUntested);
    EXPECT_EQ(r.x[0], 1e-7);
    EXPECT_EQ(r.optimality.exact_line_models, 0);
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
    EXPECT_EQ(solve(q.input()).reason, KernelReason::kTerminalUntested);
    options.superbasic_limit = -1;
    EXPECT_THROW((void)minimize(q.input(), {}, options), std::invalid_argument);
}

// Random small linear problems of integers, all variables away from their bounds at the start. The
// objective falls in every step in exact arithmetic, every end is feasible, and a second solve
// gives the same bits.
TEST_F(OptimalityPhase, RandomProblems) {
    using namespace cert_oracle;
    std::mt19937_64 rng(20261222);
    const auto pick = [&](int lo, int hi) {
        return static_cast<double>(
            lo + static_cast<int>(rng() % static_cast<std::uint64_t>(hi - lo + 1)));
    };
    std::vector<int> ends(64, 0);
    Index total_steps = 0;
    for (int trial = 0; trial < 2000; ++trial) {
        SCOPED_TRACE(trial);
        const auto n = static_cast<std::size_t>(pick(1, 6));
        const auto m = static_cast<std::size_t>(pick(0, 5));
        std::vector<std::vector<double>> a(m, std::vector<double>(n));
        std::vector<Qp::Sides> sides;
        for (auto &row : a) {
            for (double &v : row) {
                v = pick(0, 2) == 0.0 ? 0.0 : pick(-3, 3);
            }
            const double lower = pick(-6, 0);
            sides.push_back({pick(0, 3) == 0.0 ? -kInf : lower, pick(0, 6)});
        }
        std::vector<Qp::Sides> box;
        for (std::size_t j = 0; j < n; ++j) {
            box.push_back(
                {pick(0, 5) == 0.0 ? -kInf : pick(-5, -1), pick(0, 5) == 0.0 ? kInf : pick(1, 5)});
        }
        Qp q{a, sides, box};
        for (double &c : q.cost) {
            c = pick(-4, 4);
        }
        const KernelResult r = solve(q.input());
        ++ends[static_cast<std::size_t>(r.reason)];
        total_steps += r.optimality.steps;
        ASSERT_TRUE(r.reason == KernelReason::kTerminalUntested ||
                    r.reason == KernelReason::kReleaseNotAvailable ||
                    r.reason == KernelReason::kUnbounded)
            << to_string(r.reason);
        Dyadic objective = dy_zero(); // 0 at the start
        for (std::size_t j = 0; j < n; ++j) {
            objective = dy_add(objective, dy_mul(decode(q.cost[j]), decode(r.x[j])));
        }
        const bool moved = std::any_of(r.x.begin(), r.x.end(), [](double v) { return v != 0.0; });
        EXPECT_EQ(dy_sign(objective), moved ? -1 : 0);
        const KernelResult again = minimize(q.input(), {});
        EXPECT_EQ(again.x, r.x);
        EXPECT_EQ(again.labels.state, r.labels.state);
        EXPECT_EQ(again.iterations, r.iterations);
    }
    for (const KernelReason reason :
         {KernelReason::kTerminalUntested, KernelReason::kReleaseNotAvailable,
          KernelReason::kUnbounded}) {
        EXPECT_GT(ends[static_cast<std::size_t>(reason)], 50) << to_string(reason);
        RecordProperty(std::string(to_string(reason)), ends[static_cast<std::size_t>(reason)]);
    }
    RecordProperty("steps", static_cast<int>(total_steps));
}

} // namespace

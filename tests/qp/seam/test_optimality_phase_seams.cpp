// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// The optimality phase of the QP kernel where a step is refused, a pivot is small or a call of the
// basis layer fails, scripted through OptimalityPhaseSeam and BasisFactorSeam.

#include <algorithm>
#include <cfenv>
#include <cmath>
#include <cstddef>
#include <functional>
#include <limits>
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
using hven::detail::basis::BasisReason;
using hven::detail::basis::UpdateOutcome;
using hven::kernel_test::events;
using hven::kernel_test::kInf;
using hven::kernel_test::Qp;
using S = LabelState;
using Factor = hven::detail::testing::BasisFactorSeam;
using Phase = hven::detail::testing::OptimalityPhaseSeam;

constexpr double kNan = std::numeric_limits<double>::quiet_NaN();
const std::vector<double> kOptimum{10.0, -6.0};

class OptimalityPhaseSeams : public ::testing::Test {
  protected:
    OptimalityPhaseSeams() { q.cost = {-2.0, -1.0}; }
    void SetUp() override { reset(); }
    void TearDown() override { reset(); }
    static void reset() {
        Factor::reset();
        Phase::reset();
    }
    KernelResult solve() {
        trace.clear();
        KernelOptions o = options;
        o.trace = [this](const TraceEvent &e) {
            trace.push_back(e);
            if (on_event) {
                on_event(e);
            }
        };
        return minimize(q.input(), start, o);
    }
    std::vector<double> steps() const {
        std::vector<double> out;
        for (const TraceEvent &e : events(trace, TraceKind::kStep)) {
            out.push_back(e.value);
        }
        return out;
    }
    // x0 and the slack of row 0: x0 is superbasic at 0, everything else is held at a bound.
    void one_mover(std::size_t n) {
        start.kind = StartKind::kWarm;
        start.labels.state.assign(n + 1, S::kNonbasic);
        start.labels.state.front() = S::kSuperbasic;
        start.labels.state.back() = S::kBasic;
        start.labels.side.assign(n + 1, NonbasicSide::kLower);
    }

    // x0 goes to the row at 4 and replaces its slack; x1 goes down and takes x0 to its bound.
    Qp q{{{1.0, 1.0}}, {{-kInf, 4.0}}, {{-10.0, 10.0}, {-10.0, 10.0}}};
    KernelStart start;
    KernelOptions options;
    std::vector<TraceEvent> trace;
    std::function<void(const TraceEvent &)> on_event;
};

TEST_F(OptimalityPhaseSeams, WithoutAFault) {
    const KernelResult r = solve();
    EXPECT_EQ(r.reason, KernelReason::kTerminalUntested);
    EXPECT_EQ(r.x, kOptimum);
    EXPECT_EQ(steps(), (std::vector<double>{4.0, 6.0}));
}

// ---- a step that is not certified --------------------------------------------------------------

TEST_F(OptimalityPhaseSeams, ARefusedStepIsReadOnceMoreByExactSums) {
    int asked = 0;
    Phase::refuses_descent = [&](bool exact) {
        ++asked;
        return !exact;
    };
    const KernelResult r = solve();
    EXPECT_EQ(r.x, kOptimum);
    EXPECT_EQ(asked, 4);
    EXPECT_EQ(r.optimality.exact_line_models, 2);
    EXPECT_EQ(steps(), (std::vector<double>{4.0, 6.0}));
}

TEST_F(OptimalityPhaseSeams, AStepThatIsNeverCertifiedChangesNothing) {
    Phase::refuses_descent = [](bool) { return true; };
    KernelResult r = solve();
    EXPECT_EQ(r.status, KernelStatus::kNumericalError);
    EXPECT_EQ(r.reason, KernelReason::kDescentUncertified);
    EXPECT_EQ(r.x, (std::vector<double>{0.0, 0.0}));
    EXPECT_EQ(r.labels.state, (std::vector<S>{S::kTemporary, S::kTemporary, S::kBasic}));
    EXPECT_EQ(r.optimality.releases_undone, 1);
    EXPECT_TRUE(steps().empty());

    Phase::reset();
    Phase::refuses_end_point = [] { return true; };
    r = solve();
    EXPECT_EQ(r.status, KernelStatus::kNumericalError);
    EXPECT_EQ(r.reason, KernelReason::kFeasibilityUncertified);
    EXPECT_EQ(r.x, (std::vector<double>{0.0, 0.0}));
    EXPECT_EQ(r.labels.state, (std::vector<S>{S::kTemporary, S::kTemporary, S::kBasic}));
    EXPECT_EQ(r.end_row, 0);
    EXPECT_TRUE(steps().empty());
}

// A side that was left for nothing is on its bound again, a row with its shift.
TEST_F(OptimalityPhaseSeams, ASideLeftForNothingIsTakenBack) {
    start.kind = StartKind::kWarm;
    start.x = {4.0, 0.0};
    start.labels.state = {S::kBasic, S::kNonbasic, S::kNonbasic};
    start.labels.side = {NonbasicSide::kLower, NonbasicSide::kLower, NonbasicSide::kUpper};
    q.lower[1] = 0.0;
    q.cost = {1.0, 1.0};
    const KernelResult free = solve();
    EXPECT_EQ(events(trace, TraceKind::kEnter).front().label, 2);
    EXPECT_EQ(free.x, (std::vector<double>{-10.0, 0.0}));
    Phase::refuses_descent = [](bool) { return true; };
    const KernelResult r = solve();
    EXPECT_EQ(r.reason, KernelReason::kDescentUncertified);
    EXPECT_EQ(r.x, start.x);
    EXPECT_EQ(r.labels.state, start.labels.state);
    EXPECT_EQ(r.labels.side, start.labels.side);
    EXPECT_EQ(r.optimality.releases_undone, 1);
}

// A side within reach of its expansion is added at the present x where its step is refused.
TEST_F(OptimalityPhaseSeams, ASideCloseByIsAddedWithoutAStep) {
    q = Qp{{{1.0, 1.0}}, {{-kInf, 0.0}}, {{-1.0, 1.0}, {0.0, 0.0}}};
    q.cost = {-1.0, 0.0};
    one_mover(2);
    Phase::refuses_descent = [](bool) { return true; };
    const KernelResult r = solve();
    EXPECT_EQ(r.reason, KernelReason::kTerminalUntested);
    EXPECT_EQ(r.x[0], 0.0);
    EXPECT_EQ(steps(), std::vector<double>{0.0});
    EXPECT_EQ(r.counters.zero_steps, 1);
    EXPECT_EQ(r.shift[0], 0.0);
    EXPECT_EQ(r.labels.state, (std::vector<S>{S::kBasic, S::kNonbasic, S::kNonbasic}));
    EXPECT_EQ(r.optimality.exact_line_models, 0);
    EXPECT_EQ(r.optimality.steps, 0);
}

// ---- small pivots ------------------------------------------------------------------------------

// x1 is fixed; its rate makes the direction so large that a rate of 1 is no pivot.
TEST_F(OptimalityPhaseSeams, ASideWithASmallPivot) {
    q = Qp{{{1.0, 1.0}}, {{-kInf, 3.0}}, {{-10.0, 10.0}, {0.0, 0.0}}};
    q.cost = {-1.0, 0.0};
    one_mover(2);
    Phase::on_rates = [](std::span<double> rate) { rate[1] = 1e12; };
    // A column can replace the slack: the row is added.
    KernelResult r = solve();
    EXPECT_EQ(r.reason, KernelReason::kTerminalUntested);
    EXPECT_EQ(r.x[0], 3.0);
    EXPECT_EQ(r.labels.state[0], S::kBasic);
    EXPECT_EQ(r.optimality.capped_steps, 0);
    // The side is that of the label that moves.
    q.upper[0] = 2.0;
    r = solve();
    EXPECT_EQ(r.reason, KernelReason::kTerminalUntested);
    EXPECT_EQ(r.x[0], 2.0);
    EXPECT_EQ(r.labels.state[0], S::kNonbasic);
    EXPECT_EQ(r.optimality.capped_steps, 0);
    // Neither: the step goes to the tolerance of the row, and the label keeps its direction.
    q.upper[0] = 10.0;
    Phase::on_entering = [](EnteringColumn &c) { c.entry = 1e-12; };
    r = solve();
    EXPECT_EQ(r.reason, KernelReason::kRankUndecided);
    EXPECT_EQ(r.optimality.capped_steps, 4);
    EXPECT_EQ(r.optimality.released, 1);
    ASSERT_FALSE(steps().empty());
    EXPECT_NEAR(steps()[0], 3.0 + 3.0 * 0.696e-9, 1e-14); // the tolerance grows with the side
    EXPECT_EQ(r.labels.state, (std::vector<S>{S::kSuperbasic, S::kNonbasic, S::kBasic}));
}

// x1 is basic on its bound with the rate 0. Rounding noise towards the bound does not stop x0; a
// rate just beyond the limit of the noise does.
TEST_F(OptimalityPhaseSeams, NoiseTowardsABoundDoesNotStopTheStep) {
    q = Qp{{{0.0, 1.0}}, {{0.0, 0.0}}, {{-1.0, 3.0}, {0.0, 5.0}}};
    q.cost = {-1.0, 0.0};
    start.kind = StartKind::kWarm;
    start.labels.state = {S::kSuperbasic, S::kBasic, S::kNonbasic};
    start.labels.side.assign(3, NonbasicSide::kLower);
    for (const double noise : {0.0, -0x1p-54, -0x1p-43}) {
        SCOPED_TRACE(noise);
        Phase::on_rates = [noise](std::span<double> rate) { rate[1] = noise; };
        const KernelResult r = solve();
        EXPECT_EQ(r.reason, KernelReason::kTerminalUntested);
        EXPECT_EQ(r.x, (std::vector<double>{3.0, 0.0}));
        EXPECT_EQ(steps(), std::vector<double>{3.0});
    }
    Phase::on_rates = [](std::span<double> rate) { rate[1] = -0x1.0000001p-43; };
    const KernelResult r = solve();
    EXPECT_EQ(r.reason, KernelReason::kRankUndecided);
    EXPECT_EQ(r.x, (std::vector<double>{0.0, 0.0}));
}

TEST_F(OptimalityPhaseSeams, AnExchangeOnASmallEntryIsReadAndCounted) {
    int readings = 0;
    Factor::on_factorize = [&](const Factor::Request &f) -> std::optional<Factor::FactorAnswer> {
        readings += f.object == Factor::Object::kRank ? 1 : 0;
        return std::nullopt;
    };
    EXPECT_EQ(solve().x, kOptimum);
    EXPECT_EQ(readings, 0);
    Phase::on_entering = [](EnteringColumn &c) { c.entry = 1e-12; };
    const KernelResult r = solve();
    EXPECT_EQ(r.x, kOptimum);
    EXPECT_EQ(r.optimality.unsound_exchanges, 2);
    EXPECT_EQ(readings, 2);
}

// The step stands, and so do the old basic labels.
TEST_F(OptimalityPhaseSeams, ABarredColumnEndsTheSolveAtTheNewPoint) {
    Phase::on_entering = [](EnteringColumn &c) { c.allowed = false; };
    const KernelResult r = solve();
    EXPECT_EQ(r.status, KernelStatus::kNumericalError);
    EXPECT_EQ(r.reason, KernelReason::kBasis);
    EXPECT_EQ(r.basis_reason, BasisReason::kRepairBarred);
    EXPECT_EQ(r.x, (std::vector<double>{4.0, 0.0}));
    EXPECT_EQ(r.labels.state, (std::vector<S>{S::kSuperbasic, S::kTemporary, S::kBasic}));
}

// x1 has the larger entry in the row, but it is held: it keeps value and state.
TEST_F(OptimalityPhaseSeams, AHeldLabelIsNoCandidate) {
    q = Qp{{{1.0, 8.0}}, {{-kInf, 4.0}}, {{-10.0, 10.0}, {-10.0, 10.0}}};
    q.cost = {-2.0, -1.0};
    std::vector<Index> offered;
    Phase::on_entering = [&](EnteringColumn &c) { offered.push_back(c.label); };
    options.max_iterations = 2;
    const KernelResult r = solve();
    EXPECT_EQ(offered, std::vector<Index>{0});
    EXPECT_EQ(r.x, (std::vector<double>{4.0, 0.0}));
    EXPECT_EQ(r.labels.state, (std::vector<S>{S::kBasic, S::kTemporary, S::kNonbasic}));
}

// ---- what an update can answer -----------------------------------------------------------------

TEST_F(OptimalityPhaseSeams, AnUpdateThatCostsTheFactorsCostsNoMore) {
    for (const UpdateOutcome o :
         {UpdateOutcome::kUnstable, UpdateOutcome::kSingular, UpdateOutcome::kNonfiniteDiagonal,
          UpdateOutcome::kNoFactors, UpdateOutcome::kOutOfStorage}) {
        SCOPED_TRACE(static_cast<int>(o));
        int updates = 0;
        Factor::on_update = [&](Factor::Update &u) {
            ++updates;
            u.outcome = o;
        };
        const KernelResult r = solve();
        EXPECT_EQ(updates, 2);
        EXPECT_EQ(r.reason, KernelReason::kTerminalUntested);
        EXPECT_EQ(r.x, kOptimum);
        EXPECT_EQ(r.labels.state, (std::vector<S>{S::kNonbasic, S::kBasic, S::kNonbasic}));
        EXPECT_EQ(r.optimality.repaired_columns, 0);
    }
}

TEST_F(OptimalityPhaseSeams, ASpikeThatStaysNonfiniteEndsTheSolveAtTheNewPoint) {
    Factor::on_solve = [&](Factor::Solve kind, std::span<double> out) {
        if (kind == Factor::Solve::kSpike) {
            out[0] = kNan;
        }
    };
    const KernelResult r = solve();
    EXPECT_EQ(r.status, KernelStatus::kNumericalError);
    EXPECT_EQ(r.basis_reason, BasisReason::kNonfiniteSolve);
    EXPECT_EQ(r.x, (std::vector<double>{4.0, 0.0}));
    EXPECT_EQ(r.labels.state, (std::vector<S>{S::kSuperbasic, S::kTemporary, S::kBasic}));
}

// The second exchange, x1 for x0, finds the old basis singular. The repair takes x0 out for the
// slack: x0 and x1 are superbasic then, are held, and are released again.
TEST_F(OptimalityPhaseSeams, ARepairInsideAnExchange) {
    const auto script = [] {
        int updates = 0;
        bool spoiled = false;
        bool answered = false;
        Factor::on_update = [updates](Factor::Update &) mutable { ++updates; };
        Factor::on_solve = [spoiled, spikes = 0](Factor::Solve kind,
                                                 std::span<double> out) mutable {
            if (kind == Factor::Solve::kSpike && ++spikes >= 2 && !spoiled) {
                spoiled = true;
                out[0] = kNan;
            }
        };
        Factor::on_factorize =
            [answered,
             working = 0](const Factor::Request &f) mutable -> std::optional<Factor::FactorAnswer> {
            // The first working factorization is that of the start, the second that of the old
            // basis after the spike.
            if (f.object != Factor::Object::kWorking || ++working != 2 || answered) {
                return std::nullopt;
            }
            answered = true;
            return Factor::FactorAnswer{Factor::Status::kSingular, {{0, 0}}};
        };
    };
    script();
    KernelResult r = solve();
    EXPECT_EQ(r.reason, KernelReason::kTerminalUntested);
    EXPECT_EQ(r.x, kOptimum);
    EXPECT_EQ(r.optimality.repaired_columns, 1);
    EXPECT_EQ(r.counters.repair_in_phase1, 0);
    EXPECT_EQ(r.optimality.held, 4);
    EXPECT_EQ(r.optimality.released, 4);

    // The same repair where two superbasics are too many.
    options.superbasic_limit = 1;
    script();
    r = solve();
    EXPECT_EQ(r.status, KernelStatus::kSizeLimit);
    EXPECT_EQ(r.reason, KernelReason::kBasis);
    EXPECT_EQ(r.basis_reason, BasisReason::kRepairNsCap);
    EXPECT_EQ(r.x, kOptimum);
    EXPECT_EQ(r.labels.state, (std::vector<S>{S::kSuperbasic, S::kSuperbasic, S::kBasic}));
}

// ---- solves, resets, the mode ------------------------------------------------------------------

// Multipliers and direction come from one set of factors: the choice is made again.
TEST_F(OptimalityPhaseSeams, ARefactorizationRepeatsTheChoice) {
    bool updated = false;
    bool spoiled = false;
    int duals = 0;
    Factor::on_update = [&](Factor::Update &) { updated = true; };
    Factor::on_solve = [&](Factor::Solve kind, std::span<double> out) {
        duals += spoiled && kind == Factor::Solve::kTranspose ? 1 : 0;
        if (kind == Factor::Solve::kForward && updated && !spoiled) {
            spoiled = true;
            out[0] = kNan;
        }
    };
    const KernelResult r = solve();
    ASSERT_TRUE(spoiled);
    EXPECT_EQ(r.x, kOptimum);
    EXPECT_EQ(r.iterations, 4);
    EXPECT_EQ(r.optimality.released, 2);
    // The evaluation of the new factors, the choice again, the column that enters, the last
    // multipliers.
    EXPECT_EQ(duals, 4);
}

// The point after a reset stands also if it fails its test; then phase 1 goes on from it.
TEST_F(OptimalityPhaseSeams, AResetThatLosesTheEndPointLeadsBackToPhase1) {
    q = Qp{{{1.0, 1.0}}, {{-kInf, 0.0}}, {{-1.0, 1.0}, {-1.0, 1.0}}};
    q.cost = {-1.0, -1.0};
    start.kind = StartKind::kWarm;
    start.labels.state = {S::kSuperbasic, S::kSuperbasic, S::kBasic};
    start.labels.side.assign(3, NonbasicSide::kLower);
    int asked = 0;
    Phase::refuses_end_point = [&] { return ++asked == 2; }; // the first is that of the step
    const KernelResult r = solve();
    EXPECT_EQ(r.reason, KernelReason::kTerminalUntested);
    EXPECT_EQ(r.x, (std::vector<double>{0.0, 0.0}));
    EXPECT_EQ(r.optimality.reentries, 1);
    EXPECT_EQ(r.optimality.starts, 2);
    EXPECT_EQ(r.optimality.held, 3); // x0 and x1, then x1 once more
    EXPECT_EQ(r.counters.resets_b, 1);
    EXPECT_EQ(r.iterations, 5);
    EXPECT_EQ(r.optimality.iterations, 3);
    EXPECT_EQ(r.labels.state, (std::vector<S>{S::kBasic, S::kTemporary, S::kNonbasic}));
}

TEST_F(OptimalityPhaseSeams, ACallerThatChangesTheRoundingEndsTheSolve) {
    on_event = [](const TraceEvent &e) {
        if (e.kind == TraceKind::kExchange) {
            std::fesetround(FE_UPWARD);
        }
    };
    const KernelResult r = solve();
    std::fesetround(FE_TONEAREST);
    EXPECT_EQ(r.status, KernelStatus::kNumericalError);
    EXPECT_EQ(r.reason, KernelReason::kFpEnvironmentUnsupported);
    EXPECT_EQ(r.x, (std::vector<double>{4.0, 0.0}));
    EXPECT_EQ(r.labels.state, (std::vector<S>{S::kSuperbasic, S::kTemporary, S::kBasic}));
}

// At the last step x0 is basic and on its bound with the exact rate 0. A solver may compute
// rounding noise there, and toward the bound that would be a step of length 0 with no pivot.
TEST_F(OptimalityPhaseSeams, NoiseInARateThatIsZeroStopsNothing) {
    q = Qp{{{0.0, -1.0, -2.0, 2.0},
            {-3.0, -2.0, 0.0, -1.0},
            {-3.0, 0.0, 0.0, -2.0},
            {2.0, 1.0, 1.0, 0.0},
            {1.0, -1.0, -1.0, 0.0},
            {-1.0, -1.0, 0.0, 0.0},
            {2.0, 1.0, 3.0, 2.0},
            {1.0, -2.0, 2.0, -2.0}},
           {{-kInf, -0.5},
            {-kInf, -1.5},
            {-kInf, -1.0},
            {-kInf, 1.5},
            {-kInf, -1.5},
            {-kInf, -0.5},
            {-kInf, 5.5},
            {-kInf, 0.0}},
           {{0.0, 2.0}, {0.0, 2.0}, {0.0, 2.0}, {0.0, 2.0}}};
    q.cost = {-3.0, 3.0, 2.0, -2.0};
    int replaced = 0;
    for (const bool noise : {false, true}) {
        SCOPED_TRACE(noise);
        if (noise) {
            Phase::on_rates = [&](std::span<double> rate) {
                if (std::abs(rate[0]) < 0x1p-40) {
                    rate[0] = -0x1p-54;
                    ++replaced;
                }
            };
        }
        const KernelResult r = solve();
        EXPECT_EQ(r.reason, KernelReason::kTerminalUntested) << to_string(r.reason);
        EXPECT_NEAR(-3.0 * r.x[0] + 3.0 * r.x[1] + 2.0 * r.x[2] - 2.0 * r.x[3], 1.5, 1e-12);
    }
    EXPECT_GT(replaced, 0);
}

} // namespace

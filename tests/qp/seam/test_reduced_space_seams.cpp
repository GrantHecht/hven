// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// The judgement of a last point with superbasic labels, where a solve that it needs surprises the
// basis layer, and where the loop had to stop before it was done. Scripted through
// OptimalityPhaseSeam and, for the solves, BasisFactorSeam: the layer reacts as it always does.

#include <algorithm>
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

#include "qp/support/kernel_test_support.h"

namespace {

using namespace hven::detail::kernel;
using hven::detail::basis::BasisReason;
using hven::detail::basis::LayerEvent;
using hven::detail::basis::LayerOutcome;
using hven::kernel_test::kInf;
using hven::kernel_test::Qp;
using Phase = hven::detail::testing::OptimalityPhaseSeam;
using Lu = hven::detail::testing::BasisFactorSeam;
using Report = hven::detail::cert::SecondOrder;
using S = LabelState;
namespace hc = hven::detail::cert;
using Point = std::vector<double>;
using Index = hc::Index;

constexpr Qp::Sides kFree{-kInf, kInf};

class ReducedSpaceSeams : public ::testing::Test {
  protected:
    void SetUp() override { reset(); }
    void TearDown() override { reset(); }
    static void reset() {
        Phase::reset();
        Lu::reset();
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
        in.convex_declared = declared;
        return minimize(in, start, options);
    }
    static void expect_end(const KernelResult &r, KernelStatus status, KernelReason reason,
                           Report report) {
        EXPECT_EQ(r.status, status);
        EXPECT_EQ(r.reason, reason) << to_string(r.reason);
        ASSERT_TRUE(r.finished.has_value());
        EXPECT_EQ(r.finished->report, report);
    }
    static void expect_the_same(const KernelResult &r, const KernelResult &as) {
        EXPECT_EQ(r.x, as.x);
        EXPECT_EQ(r.row_multipliers, as.row_multipliers);
        EXPECT_EQ(r.bound_multipliers, as.bound_multipliers);
        EXPECT_EQ(r.labels.state, as.labels.state);
        EXPECT_EQ(r.labels.side, as.labels.side);
    }
    enum class Fault {
        kDependent, // a rank reading then calls the basic column dependent: a repair
        kNotFinite, // and a rank reading finds nothing
        kWrong      // finite, but no solution
    };
    // `basic`: a structural basic label.
    static void spoil_one(Fault fault, Index basic, std::span<double> out) {
        if (fault == Fault::kWrong) {
            out[0] += 1e-3;
        } else {
            out[0] = std::numeric_limits<double>::quiet_NaN();
        }
        if (fault == Fault::kDependent) {
            Lu::on_factorize =
                [basic,
                 done = false](const Lu::Request &q) mutable -> std::optional<Lu::FactorAnswer> {
                if (q.object != Lu::Object::kRank || done) {
                    return std::nullopt;
                }
                done = true;
                return Lu::FactorAnswer{Lu::Status::kSingular, {{basic, 0}}};
            };
        }
    }
    KernelStart start;
    KernelOptions options;
    bool declared = false;
};

// ---- the solves of the judgement ---------------------------------------------------------------

// min x0^2 / 2 + x0 x1 / 2 + x1^2 / 2 with x0 + x1 = 2: (1, 1), one superbasic label. The judgement
// solves three times: once to read the basis, and twice for the run over the label.
class JudgedSolves : public ReducedSpaceSeams {
  protected:
    enum Which { kReading, kFirst, kSecond };
    // The answer of one solve in the first `judgements` judgements, `times` times in a row, or that
    // of the reading: it refutes the basis, which is always followed by a repair. One wrong
    // solution is still repaired by its refinement, two are not.
    static void spoil(Which which, Fault fault, int judgements = 1, int times = 1) {
        Phase::on_caps = [=, judged = 0](hc::TerminalCaps &) mutable {
            if (++judged > judgements) {
                Lu::reset();
                return;
            }
            if (which == kReading) {
                Lu::refutes = [done = false]() mutable { return !std::exchange(done, true); };
                return;
            }
            // x0 enters the basis as long as it may, which is twice after a repair at the most.
            const Index basic = judged <= 2 ? 0 : 1;
            Lu::on_solve = [=, k = 0](Lu::Solve, std::span<double> out) mutable {
                if (k >= which && k < which + times) {
                    spoil_one(fault, basic, out);
                }
                ++k;
            };
        };
    }
    Qp q{{{1.0, 1.0}}, {{2.0, 2.0}}, {kFree, kFree}};
    std::vector<Point> h{{1.0, 0.5}, {0.5, 1.0}};
};

TEST_F(JudgedSolves, WithoutASurprise) {
    std::vector<Lu::Solve> solves;
    Phase::on_caps = [&](hc::TerminalCaps &) {
        Lu::on_solve = [&](Lu::Solve kind, std::span<double>) { solves.push_back(kind); };
    };
    const KernelResult r = solve(q, h);
    expect_end(r, KernelStatus::kOptimal, KernelReason::kNone, Report::kCertifiedStrict);
    EXPECT_NEAR(r.x[0], 1.0, 1e-13);
    EXPECT_NEAR(r.x[1], 1.0, 1e-13);
    EXPECT_EQ(r.counters.exit_answer_discarded, 0);
    EXPECT_EQ(r.reduced.judged_runs, 1);
    EXPECT_EQ(r.reduced.judged_columns, 1);
    EXPECT_EQ(solves, (std::vector<Lu::Solve>{Lu::Solve::kTranspose, Lu::Solve::kForward,
                                              Lu::Solve::kTranspose}));
}

TEST_F(JudgedSolves, ARepairDiscardsTheAnswer) {
    const KernelResult plain = solve(q, h);
    for (const Which which : {kReading, kFirst, kSecond}) {
        SCOPED_TRACE(which);
        reset();
        spoil(which, Fault::kDependent);
        KernelResult r = solve(q, h);
        expect_end(r, KernelStatus::kOptimal, KernelReason::kNone, Report::kCertifiedStrict);
        EXPECT_NEAR(r.x[0], 1.0, 1e-9);
        EXPECT_NEAR(r.x[1], 1.0, 1e-9);
        EXPECT_EQ(r.counters.exit_answer_discarded, 1);
        EXPECT_EQ(r.optimality.repaired_columns, 1);
        EXPECT_GT(r.iterations, plain.iterations);
        // The same with no iteration left after the discarded answer.
        reset();
        spoil(which, Fault::kDependent);
        options.max_iterations = plain.iterations;
        r = solve(q, h);
        options.max_iterations = 0;
        EXPECT_EQ(r.status, KernelStatus::kIterationLimit);
        EXPECT_EQ(r.counters.exit_answer_discarded, 1);
        EXPECT_EQ(r.x, plain.x);
        EXPECT_FALSE(r.finished.has_value());
        EXPECT_NE(r.multiplier_state, MultiplierState::kTested);
        EXPECT_EQ(r.superbasics, 2);
    }
}

// A repair leaves two superbasic labels where one is allowed.
TEST_F(JudgedSolves, ARepairCanLeaveTooManyLabels) {
    options.superbasic_limit = 1;
    const KernelResult plain = solve(q, h);
    expect_end(plain, KernelStatus::kOptimal, KernelReason::kNone, Report::kCertifiedStrict);
    for (const Which which : {kReading, kFirst, kSecond}) {
        SCOPED_TRACE(which);
        reset();
        spoil(which, Fault::kDependent);
        const KernelResult r = solve(q, h);
        EXPECT_EQ(r.status, KernelStatus::kSizeLimit);
        EXPECT_EQ(r.reason, KernelReason::kBasis) << to_string(r.reason);
        EXPECT_EQ(r.basis_reason, BasisReason::kRepairNsCap);
        EXPECT_EQ(r.x, plain.x);
        EXPECT_FALSE(r.finished.has_value());
        EXPECT_EQ(r.row_multipliers, Point{0.0});
        EXPECT_EQ(r.bound_multipliers, (Point{0.0, 0.0}));
    }
}

// No label is taken out of the basis more than twice. With a repair at every judgement x0 is, and
// then x1, and after that no column may take the place of the slack.
TEST_F(JudgedSolves, ARepairAtEveryJudgementComesToAnEnd) {
    options.max_iterations = 1000;
    for (const Which which : {kReading, kFirst, kSecond}) {
        SCOPED_TRACE(which);
        reset();
        spoil(which, Fault::kDependent, 1000);
        const KernelResult r = solve(q, h);
        EXPECT_LT(r.iterations, 100);
        EXPECT_EQ(r.status, KernelStatus::kNumericalError);
        EXPECT_EQ(r.reason, KernelReason::kBasis) << to_string(r.reason);
        EXPECT_EQ(r.basis_reason, BasisReason::kRepairBarred);
        EXPECT_EQ(r.counters.exit_answer_discarded, 4);
        EXPECT_EQ(r.optimality.repaired_columns, 4);
    }
}

// A solve that fails with every factorization that the layer tries costs the statement only.
TEST_F(JudgedSolves, AStatusCostsTheStatementOnly) {
    const KernelResult plain = solve(q, h);
    for (const Which which : {kFirst, kSecond}) {
        for (const auto &[fault, reason] :
             {std::pair{Fault::kNotFinite, BasisReason::kNonfiniteSolve},
              std::pair{Fault::kWrong, BasisReason::kSolveResidual}}) {
            SCOPED_TRACE(testing::Message() << which << " " << static_cast<int>(fault));
            reset();
            spoil(which, fault, 1, 1000);
            const KernelResult r = solve(q, h);
            expect_end(r, KernelStatus::kInexact, KernelReason::kSecondOrderUnverified,
                       Report::kUnverified);
            EXPECT_EQ(r.basis_reason, reason);
            EXPECT_TRUE(r.finished->caps.passed());
            expect_the_same(r, plain);
            EXPECT_EQ(r.counters.exit_answer_discarded, 0);
            EXPECT_EQ(r.reduced.judged_columns, 0);
        }
    }
}

// Another factorization of the same basis changes nothing. The reading never asks for one: what it
// refutes is repaired.
TEST_F(JudgedSolves, FreshFactorsOfTheSameBasisChangeNothing) {
    int made = 0;
    const auto count = [&](const Lu::Request &) -> std::optional<Lu::FactorAnswer> {
        ++made;
        return std::nullopt;
    };
    Lu::on_factorize = count;
    const KernelResult plain = solve(q, h);
    const int before = made;
    for (const Which which : {kFirst, kSecond}) {
        SCOPED_TRACE(which);
        reset();
        spoil(which, Fault::kWrong, 1, 2);
        Lu::on_factorize = count;
        made = 0;
        const KernelResult r = solve(q, h);
        EXPECT_EQ(made, before + 1);
        expect_end(r, KernelStatus::kOptimal, KernelReason::kNone, Report::kCertifiedStrict);
        expect_the_same(r, plain);
        EXPECT_EQ(r.counters.exit_answer_discarded, 0);
        EXPECT_EQ(r.reduced.judged_columns, 1);
    }
}

// Where the answer is known without them nothing is solved.
TEST_F(JudgedSolves, NothingIsSolvedThatCannotChangeTheStatement) {
    int readings = 0;
    Phase::on_reading = [&](LayerOutcome &) { ++readings; };
    KernelResult r = solve(q, {{1.0, 0.0}, {0.0, 1.0}});
    expect_end(r, KernelStatus::kOptimal, KernelReason::kNone, Report::kConvex);
    EXPECT_EQ(r.reduced.judged_runs, 0);
    declared = true;
    r = solve(q, h);
    expect_end(r, KernelStatus::kOptimal, KernelReason::kNone, Report::kDeclared);
    EXPECT_EQ(r.reduced.judged_runs, 0);
    EXPECT_EQ(readings, 0);
    // A reading that ends with a status is not followed by a run.
    declared = false;
    Phase::on_reading = [&](LayerOutcome &o) {
        o.event = LayerEvent::kStatus;
        o.reason = BasisReason::kLuLadderExhausted;
    };
    r = solve(q, h);
    expect_end(r, KernelStatus::kInexact, KernelReason::kSecondOrderUnverified,
               Report::kUnverified);
    EXPECT_EQ(r.basis_reason, BasisReason::kLuLadderExhausted);
    EXPECT_EQ(r.reduced.judged_runs, 0);
}

// The layer counts its superbasic labels itself. A list that misses one of them would prove too
// little, so the solve ends without a statement, and not with a weaker report.
TEST_F(JudgedSolves, AListThatMissesALabelIsAnError) {
    Phase::on_free = [](std::vector<Index> &free) {
        ASSERT_FALSE(free.empty());
        free.pop_back();
    };
    Qp two{{{1.0, 1.0}}, {{-10.0, 10.0}}, {kFree, kFree}};
    two.cost = {1.0, 2.0};
    start.kind = StartKind::kWarm;
    start.x = {0.0, 0.0};
    start.labels.state = {S::kBasic, S::kSuperbasic, S::kSuperbasic};
    start.labels.side.assign(3, NonbasicSide::kLower);
    const KernelResult r = solve(two, {{2.0, 3.0}, {3.0, 5.0}});
    EXPECT_EQ(r.status, KernelStatus::kNumericalError);
    EXPECT_EQ(r.reason, KernelReason::kBasis) << to_string(r.reason);
    EXPECT_EQ(r.basis_reason, BasisReason::kLuContractViolation);
    EXPECT_FALSE(r.finished.has_value());
}

// ---- a loop that stops before it is done -------------------------------------------------------

// min -x2 + x0^2 / 2 + 2^-61 x1^2 + x2^2 / 2, x2 in [0, 1]: at the end x1 is held.
class StoppedLoop : public ReducedSpaceSeams {
  protected:
    StoppedLoop() { q.cost = {0.0, 0.0, -1.0}; }
    static std::vector<Point> h(double mixed) {
        return {{1.0, mixed, 0.0}, {mixed, 0x1p-60, 0.0}, {0.0, 0.0, 1.0}};
    }
    // Stops where the plain solve has its answer.
    KernelResult stopped_at_the_end(const Qp &p, const std::vector<Point> &of,
                                    KernelResult &plain) {
        reset();
        plain = solve(p, of);
        Phase::stops = [at = plain.iterations](hc::Index iteration, hc::Index) {
            return iteration >= at;
        };
        const KernelResult r = solve(p, of);
        EXPECT_EQ(r.reduced.stops_no_bound, 1);
        EXPECT_EQ(r.iterations, plain.iterations);
        expect_the_same(r, plain);
        return r;
    }
    Qp q{{}, {}, {kFree, kFree, {0.0, 1.0}}};
};

// The tests of the point and what is known of the objective decide, not the way that led there.
TEST_F(StoppedLoop, AtTheEndTheAnswerIsTheSame) {
    KernelResult plain;
    KernelResult r = stopped_at_the_end(q, h(0.0), plain);
    expect_end(r, KernelStatus::kOptimal, KernelReason::kNone, Report::kConvex);
    EXPECT_EQ(plain.reduced.stops_no_bound, 0);
    r = stopped_at_the_end(q, h(0x1p-31), plain);
    expect_end(r, KernelStatus::kInexact, KernelReason::kSecondOrderUnverified,
               Report::kUnverified);
    declared = true;
    r = stopped_at_the_end(q, h(0x1p-31), plain);
    expect_end(r, KernelStatus::kOptimal, KernelReason::kNone, Report::kDeclared);
    declared = false;
    const Qp row{{{1.0, 1.0}}, {{2.0, 2.0}}, {kFree, kFree}};
    r = stopped_at_the_end(row, {{1.0, 0.5}, {0.5, 1.0}}, plain);
    expect_end(r, KernelStatus::kOptimal, KernelReason::kNone, Report::kCertifiedStrict);
}

TEST_F(StoppedLoop, BeforeTheEndTheTestsRefuse) {
    Phase::stops = [](hc::Index, hc::Index) { return true; };
    const KernelResult r = solve(q, h(0.0));
    expect_end(r, KernelStatus::kInexact, KernelReason::kMultiplierSign, Report::kConvex);
    EXPECT_EQ(r.x, (Point{0.0, 0.0, 0.0}));
    EXPECT_EQ(r.reduced.stops_no_bound, 1);
    EXPECT_EQ(r.reduced.stops_after_test, 1); // x0 was taken, and no bound had been asked for
}

// min x0^2 / 2 - x1^2 / 2 + x2^2 / 4 - x2 with x1 in [-1, 1] and x2 in [0, 1]. x2 goes to its
// bound, and x0 and x1 are at 0. Then x1 is made the released label: it is superbasic, has no place
// in the factor and is no temporary. The matrix over x0 alone is (1).
TEST_F(StoppedLoop, TheReleasedLabelIsJudgedToo) {
    Qp p{{}, {}, {kFree, {-1.0, 1.0}, {0.0, 1.0}}};
    p.cost = {0.0, 0.0, -1.0};
    int asked = 0;
    Phase::carries = [&] { return ++asked == 2 ? hc::Index{1} : hc::Index{-1}; };
    Phase::stops = [](hc::Index, hc::Index carried) { return carried == 1; };
    const KernelResult r = solve(p, {{1.0, 0.0, 0.0}, {0.0, -1.0, 0.0}, {0.0, 0.0, 0.5}});
    expect_end(r, KernelStatus::kInexact, KernelReason::kSecondOrderUnverified,
               Report::kUnverified);
    EXPECT_TRUE(r.finished->caps.passed());
    EXPECT_FALSE(r.finished->evidence.temporary_left);
    EXPECT_FALSE(r.finished->evidence.weakly_active);
    EXPECT_EQ(r.labels.state, (std::vector<S>{S::kSuperbasic, S::kSuperbasic, S::kNonbasic}));
    EXPECT_EQ(r.reduced.judged_columns, 2);
}

// min x0^2 / 2 + x0 x1 / 2 + x1^2 / 2 - 10 x1 with x2 = 4 x0 in [-1, 5] and x1 >= 0, from 0, x0 in
// the factor. x1 moves along (-1/2, 1, -2) and takes x2 to -1 after 1/2. x0 takes the place of x2
// in the basis, and x1 goes on alone. Then the loop is stopped, on updated factors. The direction
// of x1 was read on others: with fresh ones the stop is asked for once more, and then it stands.
TEST_F(StoppedLoop, WithADirectionReadOnOtherFactors) {
    const Qp p = [] {
        Qp out{{{-4.0, 0.0, 1.0}}, {{0.0, 0.0}}, {kFree, {0.0, kInf}, {-1.0, 5.0}}};
        out.cost = {0.0, -10.0, 0.0};
        return out;
    }();
    start.kind = StartKind::kWarm;
    start.x = {0.0, 0.0, 0.0};
    start.labels.state = {S::kSuperbasic, S::kNonbasic, S::kBasic, S::kNonbasic};
    start.labels.side.assign(4, NonbasicSide::kLower);
    int asked = 0;
    Phase::stops = [&](hc::Index, hc::Index carried) {
        asked += carried == 1 ? 1 : 0; // the first time before its step
        return carried == 1 && asked > 1;
    };
    const KernelResult r = solve(p, {{1.0, 0.5, 0.0}, {0.5, 1.0, 0.0}, {0.0, 0.0, 0.0}});
    EXPECT_EQ(asked, 3);
    // x2 is at its bound with the multiplier 0, which leaves an estimate.
    expect_end(r, KernelStatus::kInexact, KernelReason::kStationarity, Report::kIndicated);
    EXPECT_EQ(r.x, (Point{-0.25, 0.5, -1.0}));
    EXPECT_EQ(r.labels.state[0], S::kBasic);
    EXPECT_EQ(r.labels.state[1], S::kSuperbasic);
    EXPECT_EQ(r.reduced.stops_no_bound, 1);
    EXPECT_EQ(r.reduced.exchanges_reduced, 1);
    EXPECT_EQ(r.optimality.exit_refactorized, 1);
}

// The same with x3 beside: x3^2 / 2 + x1 x3 / 2, free, not in the row. It stays in the factor, so
// past the side x1 goes along (0, 1, 0, -1/2), with the slope -39/4 and the curvature 3/4. On fresh
// factors the direction is read anew and is the same: x1 goes 13 further, and nothing is left for a
// Newton step to put right.
class RenewedDirection : public StoppedLoop {
  protected:
    RenewedDirection() {
        p.cost = {0.0, -10.0, 0.0, 0.0};
        start.kind = StartKind::kWarm;
        start.x = {0.0, 0.0, 0.0, 0.0};
        start.labels.state = {S::kSuperbasic, S::kNonbasic, S::kBasic, S::kSuperbasic,
                              S::kNonbasic};
        start.labels.side.assign(5, NonbasicSide::kLower);
    }
    // `spoil` gets each solve from the renewal on, counted from 0.
    KernelResult renewed(const std::function<void(std::size_t, std::span<double>)> &spoil,
                         double within = 1e-12) {
        reset();
        solves.clear();
        Phase::stops = [this, spoil, asked = 0](hc::Index, hc::Index carried) mutable {
            asked += carried == 1 ? 1 : 0;
            if (carried == 1 && asked == 3) { // the factors are fresh now
                Lu::on_solve = [this, spoil](Lu::Solve kind, std::span<double> out) {
                    solves.push_back(kind);
                    spoil(solves.size() - 1, out);
                };
            }
            return carried == 1 && asked == 2;
        };
        const KernelResult r = solve(p, {{1.0, 0.5, 0.0, 0.0},
                                         {0.5, 1.0, 0.0, 0.5},
                                         {0.0, 0.0, 0.0, 0.0},
                                         {0.0, 0.5, 0.0, 1.0}});
        EXPECT_GE(solves.size(), 2U);
        EXPECT_EQ(solves.at(0), Lu::Solve::kForward);
        expect_end(r, KernelStatus::kOptimal, KernelReason::kNone, Report::kCertifiedStrict);
        EXPECT_NEAR(r.x.at(0), -0.25, within);
        EXPECT_NEAR(r.x.at(1), 13.5, within);
        EXPECT_NEAR(r.x.at(2), -1.0, within);
        EXPECT_NEAR(r.x.at(3), -6.75, within);
        return r;
    }
    Qp p{{{-4.0, 0.0, 1.0, 0.0}}, {{0.0, 0.0}}, {kFree, {0.0, kInf}, {-1.0, 5.0}, kFree}};
    std::vector<Lu::Solve> solves;
};

// The solves of the renewal: two for the matrix over x3, one for the direction, and from the fourth
// on those that make it conjugate. So it is if one of them needs still other factors.
TEST_F(RenewedDirection, IsConjugateAndKeepsItsRate) {
    for (const std::size_t wrong :
         {std::size_t{99}, std::size_t{0}, std::size_t{2}, std::size_t{3}}) {
        SCOPED_TRACE(wrong);
        const KernelResult r = renewed([wrong](std::size_t k, std::span<double> out) {
            out[0] += k == wrong || k == wrong + 1 ? 1e-3 : 0.0; // and its refinement
        });
        if (wrong == 99) {
            using K = Lu::Solve;
            const std::vector<K> first{K::kForward, K::kTranspose, K::kForward, K::kTranspose};
            ASSERT_GE(solves.size(), first.size());
            EXPECT_TRUE(std::equal(first.begin(), first.end(), solves.begin()));
        }
        EXPECT_EQ(r.optimality.directions_renewed, 1);
        EXPECT_EQ(r.reduced.newton_directions, 0);
        EXPECT_EQ(r.optimality.steps, 2);
    }
}

// A repair in the run over x3 or in the solve for the direction puts the slack of the row in the
// place of x0. x1 is then no longer the released label: it, x0 and x3 are taken into a new factor,
// and a Newton direction follows. The renewal that was asked for is void with the label.
TEST_F(RenewedDirection, ARepairTakesTheRenewalWithIt) {
    for (const std::size_t at : {std::size_t{0}, std::size_t{2}}) {
        SCOPED_TRACE(at);
        const KernelResult r = renewed(
            [at](std::size_t k, std::span<double> out) {
                if (k == at) {
                    spoil_one(Fault::kDependent, 0, out);
                }
            },
            1e-9); // the row that stops a step of length 0 is left by the expansion of its
                   // tolerance
        EXPECT_EQ(r.optimality.repaired_columns, 1);
        EXPECT_EQ(r.optimality.directions_renewed, 0);
        EXPECT_GE(r.reduced.newton_directions, 1);
    }
}

// min x0^2 + x0 x1 + x1^2 + x2^2 - 3 x0 - 3 x1 - x2 with x0 + x1 / 2 + x2 <= 7/4, x1 + x2 <= 21/16
// and 0 <= x <= 10. x0 and x1 join. x2 moves until the first row stops it, x0 enters the basis, and
// the factor is lost. The second row stops x2 after another 1/16. Without a factor of x1 nothing
// says how to go on past it: x2 is held, and let go again. By then x1 is basic, and the way is the
// same.
TEST_F(ReducedSpaceSeams, ASideWithoutAFactorHoldsTheReleasedLabel) {
    options.price_rule = PriceRule::kLargestPrice;
    Qp q{{{1.0, 0.5, 1.0}, {0.0, 1.0, 1.0}},
         {{-kInf, 1.75}, {-kInf, 1.3125}},
         {{0.0, 10.0}, {0.0, 10.0}, {0.0, 10.0}}};
    q.cost = {-3.0, -3.0, -1.0};
    const std::vector<Point> h{{2.0, 1.0, 0.0}, {1.0, 2.0, 0.0}, {0.0, 0.0, 2.0}};
    for (const bool fails : {false, true}) {
        SCOPED_TRACE(fails);
        reset();
        std::vector<hc::Index> released;
        std::vector<double> steps;
        options.trace = [&](const TraceEvent &e) {
            if (e.kind == TraceKind::kEnter) {
                released.push_back(e.label);
            } else if (e.kind == TraceKind::kStep) {
                steps.push_back(e.value);
            }
        };
        // The run before the second row is the only one after the third step.
        Phase::without_matrix = [&] { return fails && steps.size() == 3; };
        const KernelResult r = solve(q, h);
        expect_end(r, KernelStatus::kOptimal, KernelReason::kNone, Report::kCertifiedStrict);
        EXPECT_EQ(released,
                  fails ? (std::vector<hc::Index>{0, 1, 2, 2}) : (std::vector<hc::Index>{0, 1, 2}));
        const std::vector<double> expected{1.5, 1.0, 0.25, 0.0625, 1.0 / 22.0};
        ASSERT_EQ(steps.size(), expected.size());
        ASSERT_EQ(r.x.size(), 3U);
        const Point x{161.0 / 176.0, 21.0 / 22.0, 63.0 / 176.0};
        for (std::size_t k = 0; k < expected.size(); ++k) {
            EXPECT_NEAR(steps[k], expected[k], 1e-13) << k;
        }
        for (std::size_t k = 0; k < x.size(); ++k) {
            EXPECT_NEAR(r.x[k], x[k], 1e-13) << k;
        }
        EXPECT_EQ(r.reduced.carried_to_temporary, fails ? 1 : 0);
        EXPECT_EQ(r.optimality.released_held, fails ? 1 : 0);
        EXPECT_EQ(r.labels.state, (std::vector<S>{S::kBasic, S::kBasic, S::kSuperbasic,
                                                  S::kNonbasic, S::kNonbasic}));
    }
}

} // namespace

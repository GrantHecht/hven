// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// What the adapter of the QP kernel makes of results that no input is known to give. They come in
// through KernelQpAdapterSeam (docs/testing.md); the solves behind them are real.

#include <atomic>
#include <functional>
#include <limits>
#include <numeric>
#include <stdexcept>
#include <utility>
#include <vector>

#include <gtest/gtest.h>

#include <hven/detail/qp/kernel/fp_outward.h>
#include <hven/detail/qp/walk/terminal_certificate.h>
#include <hven/detail/sqp/kernel_qp_adapter.h>
#include <hven/detail/sqp/kernel_qp_adapter_seam.h>

#include "qp/support/fp_mode.h"

namespace {

using namespace hven;
using namespace hven::detail;
using hven::Index;
using hven::Vec;
using kernel::KernelReason;
using kernel::KernelResult;
using kernel::KernelStatus;
using Refusal = KernelQpRefusal;
using Seam = hven::detail::testing::KernelQpAdapterSeam;

constexpr double kInf = std::numeric_limits<double>::infinity();

// min 1/4 x0 + x1 - 1/2 x0^2 on x0 + x1 = b, -1 <= x0 <= 1, |x1| <= 4. For b = 0 there are two
// strict minimizers, (-1, 1) with the value 1/4 and (1, -1) with -5/4. The seed leads to the first,
// which is worse than x = 0, and the solve from 0 to the second.
struct TwoEnds {
    TwoEnds() {
        qp.g = Vec(2);
        qp.g << 0.25, 1.0;
        qp.H = SpMatRM(2, 2);
        qp.H.insert(0, 0) = -1.0;
        qp.Ae = SpMatRM(1, 2);
        qp.Ae.insert(0, 0) = 1.0;
        qp.Ae.insert(0, 1) = 1.0;
        qp.be = Vec::Zero(1);
        qp.Ai = SpMatRM(0, 2);
        qp.bi = Vec(0);
        qp.lower = Vec(2);
        qp.lower << -1.0, -4.0;
        qp.upper = -qp.lower;
        seed.x = Vec::Zero(2);
        seed.bound_state = {BoundState::kAtLower, BoundState::kFree};
    }
    QpProblem qp;
    QpSolution seed;
};

Index made(const KernelResult &r) {
    return static_cast<Index>(r.factor.working_factorizations + r.factor.rank_factorizations);
}

class KernelQpAdapterSeams : public ::testing::Test {
  protected:
    void SetUp() override { Seam::reset(); }
    void TearDown() override { Seam::reset(); }

    KernelQpAnswer solve() { return adapter.solve({.qp = p.qp, .seed = &p.seed}); }
    void expect_sums() const {
        const KernelQpCounters &c = adapter.counters();
        EXPECT_EQ(c.asked,
                  c.taken() + std::accumulate(c.refused.begin(), c.refused.end(), Index{0}));
        EXPECT_EQ(c.zero_failed, c.zero_repaired + c.zero_given_unproved + c.zero_failed_again +
                                     c.zero_repeat_no_point + c.zero_repeat_infeasible +
                                     c.zero_repeat_refused);
    }
    // The next solve has its factors from the start: no layer was kept.
    void expect_nothing_kept() {
        Index in_layer = 0;
        Seam::on_result = [&](int, KernelResult &r) { in_layer = made(r); };
        const KernelQpAnswer a = solve();
        Seam::reset();
        ASSERT_TRUE(a.usable()) << to_string(a.refusal);
        EXPECT_EQ(a.start, kernel::StartKind::kSeeded);
        EXPECT_EQ(a.factorizations, in_layer);
    }

    TwoEnds p;
    KernelQpAdapter adapter{QpOptions{}};
};

// min x0 + x1 + x2 on x0 - e x2 = 1 and x1 - e x2 = 1 with e = 2^-53, 0 <= x <= 4. The multiplier
// of x2 at its lower bound is 1 + 2 e: the kernel's sum is rounded to 1, that of the reading is
// not. The kernel is said to have called this point inexact, and the reading holds. The answer
// stays inexact, for the kernel's reason, and given are the multipliers that were read. The solver
// takes the step, for the numbers of the reading are good.
TEST_F(KernelQpAdapterSeams, AReadingThatHoldsDoesNotRaiseWhatTheKernelSays) {
    QpProblem qp;
    qp.g = Vec::Constant(3, 1.0);
    qp.H = SpMatRM(3, 3);
    qp.Ae = SpMatRM(2, 3);
    qp.Ae.insert(0, 0) = 1.0;
    qp.Ae.insert(0, 2) = -0x1p-53;
    qp.Ae.insert(1, 1) = 1.0;
    qp.Ae.insert(1, 2) = -0x1p-53;
    qp.be = Vec::Constant(2, 1.0);
    qp.Ai = SpMatRM(0, 3);
    qp.bi = Vec(0);
    qp.lower = Vec::Zero(3);
    qp.upper = Vec::Constant(3, 4.0);
    KernelQpAnswer a = adapter.solve({.qp = qp});
    ASSERT_TRUE(a.usable()) << to_string(a.refusal);
    EXPECT_EQ(a.solution.status, QpStatus::kOptimal);
    EXPECT_EQ(a.solution.z(2), 1.0);

    Seam::on_result = [](int, KernelResult &r) {
        ASSERT_EQ(r.status, KernelStatus::kOptimal);
        r.status = KernelStatus::kInexact;
        r.reason = KernelReason::kStationarity;
        r.finished->caps.failed.add(cert::Cap::kStationarity);
    };
    const QpInexactBounds bounds = qp_inexact_bounds(QpOptions{}, 1e-6, 1e-6);
    for (const QpInexactBounds *judge : {static_cast<const QpInexactBounds *>(nullptr), &bounds}) {
        a = adapter.solve({.qp = qp, .inexact = judge});
        ASSERT_TRUE(a.usable()) << to_string(a.refusal);
        EXPECT_EQ(a.status, KernelStatus::kInexact);
        EXPECT_EQ(a.solution.status, QpStatus::kInexact);
        const TerminalCertificate &c = a.solution.certificate;
        EXPECT_FALSE(c.holds);
        EXPECT_EQ(c.reason, QpCertificateRefusal::kStationarity);
        EXPECT_EQ(c.failed, 1U << static_cast<unsigned>(QpCertificateRefusal::kStationarity));
        EXPECT_EQ(a.solution.inexact_reason,
                  public_inexact_reason(QpCertificateRefusal::kStationarity));
        EXPECT_EQ(a.solution.z(2), 1.0 + 0x1p-52);
    }
    EXPECT_EQ(adapter.counters().inexact_read_optimal, 2);
    EXPECT_EQ(adapter.counters().inexact, 2);
    EXPECT_EQ(adapter.counters().optimal, 1);
    expect_sums();
}

TEST_F(KernelQpAdapterSeams, AStepTwiceWorseThanNoneIsRefused) {
    KernelResult first;
    Seam::on_result = [&](int solve, KernelResult &r) {
        if (solve == 1) {
            first = r;
            return;
        }
        const auto factor = r.factor; // the count of the layer goes on
        r = first;
        r.factor = factor;
    };
    const KernelQpAnswer a = solve();
    EXPECT_EQ(a.refusal, Refusal::kWorseThanZero);
    EXPECT_EQ(a.solves, 2);
    EXPECT_EQ(a.zero.missed, 0.0);
    EXPECT_EQ(a.zero.excess(), 0.25);
    EXPECT_EQ(a.against_zero, ZeroComparison::kNotRead); // there is no answer to compare
    EXPECT_EQ(a.solution.status, QpStatus::kNumericalError);
    EXPECT_EQ(a.solution.x.size(), 0);
    EXPECT_EQ(adapter.counters().zero_failed_again, 1);
    EXPECT_EQ(adapter.counters().refused[static_cast<std::size_t>(Refusal::kWorseThanZero)], 1);
    expect_sums();

    // Where 0 misses the row, by a little, the same point is given, as unproved.
    p.qp.be(0) = 0x1p-40;
    const KernelQpAnswer b = solve();
    ASSERT_TRUE(b.usable()) << to_string(b.refusal);
    EXPECT_EQ(b.against_zero, ZeroComparison::kUnproved);
    EXPECT_EQ(b.solution.x(0), -1.0);
    EXPECT_EQ(adapter.counters().zero_given_unproved, 1);
    expect_sums();
}

TEST_F(KernelQpAdapterSeams, ThePointThatWasLeftIsTheSecondSolves) {
    for (const int leaves : {1, 2}) {
        SCOPED_TRACE(leaves);
        Seam::on_result = [&](int solve, KernelResult &r) {
            r.fall_since_left.reset();
            r.left_end.reset();
            if (solve == leaves) {
                r.fall_since_left = 1.0;
                r.left_end = {r.x, r.labels, r.row_multipliers, r.bound_multipliers};
            }
        };
        const KernelQpAnswer a = solve();
        EXPECT_EQ(a.solves, 2);
        EXPECT_EQ(a.fall_since_left.has_value(), leaves == 2);
        EXPECT_EQ(a.left_end.has_value(), leaves == 2);
    }
}

TEST_F(KernelQpAdapterSeams, TheWorkOfBothSolvesIsCounted) {
    Index iterations = 0;
    Index factorizations = 0;
    Seam::on_result = [&](int, KernelResult &r) {
        iterations += static_cast<Index>(r.iterations);
        factorizations = made(r);
    };
    const KernelQpAnswer a = solve();
    ASSERT_TRUE(a.usable()) << to_string(a.refusal);
    EXPECT_EQ(a.solves, 2);
    EXPECT_EQ(a.iterations, iterations);
    EXPECT_EQ(a.factorizations, factorizations);
    EXPECT_EQ(a.solution.counters.minor_iters, iterations);
    EXPECT_EQ(a.solution.counters.factorizations, factorizations);

    // The layer is kept now and goes on counting; a call has its own part, also without an answer.
    const Index before = factorizations;
    Seam::on_result = [&](int solve, KernelResult &r) {
        factorizations = made(r);
        if (solve == 2) {
            r.status = KernelStatus::kIterationLimit;
            r.reason = KernelReason::kIterationCap;
        }
    };
    const KernelQpAnswer b = solve();
    EXPECT_EQ(b.refusal, Refusal::kIterationLimit);
    EXPECT_GT(b.iterations, 0);
    EXPECT_GT(b.factorizations, 0);
    EXPECT_EQ(b.factorizations, factorizations - before);
    expect_sums();
}

// An error that ended the solve after the end that is returned. What it says of the layer counts
// all the same; an end without an error leaves the layer as it is.
TEST_F(KernelQpAdapterSeams, AnErrorBehindTheReturnedEndCostsTheLayer) {
    const auto with = [&](KernelStatus status, KernelReason reason) {
        Seam::on_result = [status, reason](int, KernelResult &r) {
            r.replaced = kernel::ReplacedEnd{status, reason, basis::BasisReason::kNone};
        };
        const KernelQpAnswer a = solve();
        Seam::reset();
        ASSERT_TRUE(a.usable()) << to_string(a.refusal);
    };
    with(KernelStatus::kNumericalError, KernelReason::kBasis);
    expect_nothing_kept();
    with(KernelStatus::kIterationLimit, KernelReason::kIterationCap);
    Index in_layer = 0;
    Seam::on_result = [&](int, KernelResult &r) { in_layer = made(r); };
    EXPECT_LT(solve().factorizations, in_layer);
}

// What the kernel says of a way down reaches the caller, with an answer and without one. The end is
// (1, -1), where x'Hx < 0: called inexact, it is refused by the rule of the solver.
TEST_F(KernelQpAdapterSeams, TheWordOnAWayDownIsHandedOn) {
    using Search = kernel::DescentSearch;
    const QpInexactBounds bounds = qp_inexact_bounds(QpOptions{}, 1e-6, 1e-6);
    EXPECT_EQ(solve().search, Search::kNotAsked);
    for (const Search word : {Search::kNoneFound, Search::kBlockedAtZero, Search::kStopped,
                              Search::kSeenNotMade, Search::kGivenBack}) {
        for (const bool taken : {true, false}) {
            Seam::on_result = [&](int, KernelResult &r) {
                ASSERT_TRUE(r.finished.has_value());
                r.finished->search = word;
                r.search.released_held = 2;
                r.search.released_sides = 3;
                if (!taken) {
                    r.status = KernelStatus::kInexact;
                    r.reason = KernelReason::kSecondOrderUnverified;
                    r.finished->report = cert::SecondOrder::kIndicated;
                }
            };
            const KernelQpAnswer a =
                adapter.solve({.qp = p.qp, .seed = &p.seed, .inexact = &bounds});
            EXPECT_EQ(a.refusal, taken ? Refusal::kNone : Refusal::kInexactRefused);
            EXPECT_EQ(a.search, word);
            EXPECT_EQ(a.searched.released_held, 2);
            EXPECT_EQ(a.searched.released_sides, 3);
        }
    }
}

TEST_F(KernelQpAdapterSeams, AStopEndsTheSecondSolve) {
    std::atomic<bool> stop{false};
    Seam::on_result = [&](int, KernelResult &) { stop = true; };
    const KernelQpAnswer a = adapter.solve({.qp = p.qp, .seed = &p.seed, .stop = &stop});
    EXPECT_EQ(a.refusal, Refusal::kStopped);
    EXPECT_EQ(a.solves, 2);
    EXPECT_EQ(adapter.counters().zero_repeat_no_point, 1);
    expect_sums();
}

TEST_F(KernelQpAdapterSeams, EveryEndOfTheKernelHasItsRefusal) {
    struct Case {
        KernelStatus status;
        KernelReason reason;
        Refusal refusal;
    };
    using St = KernelStatus;
    using Re = KernelReason;
    Index asked = 0;
    for (const Case &c :
         {Case{St::kNumericalError, Re::kUnbounded, Refusal::kUnbounded},
          Case{St::kNumericalError, Re::kBasis, Refusal::kBasis},
          Case{St::kNumericalError, Re::kRankUndecided, Refusal::kRankUndecided},
          Case{St::kNumericalError, Re::kDescentUncertified, Refusal::kDescentUncertified},
          Case{St::kNumericalError, Re::kSideOutOfReach, Refusal::kSideOutOfReach},
          Case{St::kNumericalError, Re::kFeasibilityUncertified, Refusal::kFeasibilityUncertified},
          Case{St::kNumericalError, Re::kFpEnvironmentUnsupported, Refusal::kKernelDefect},
          Case{St::kNumericalError, Re::kBoxContractViolation, Refusal::kKernelDefect},
          Case{St::kNoVerdict, Re::kInfeasibleUncertified, Refusal::kInfeasibleUnproved},
          Case{St::kIterationLimit, Re::kPhase1Budget, Refusal::kIterationLimit},
          Case{St::kIterationLimit, Re::kStopRequested, Refusal::kStopped},
          Case{St::kSizeLimit, Re::kSuperbasicLimit, Refusal::kSuperbasicLimit},
          Case{St::kInfeasible, Re::kCrossedBounds, Refusal::kKernelDefect},
          Case{St::kFeasible, Re::kNone, Refusal::kKernelDefect}}) {
        SCOPED_TRACE(to_string(c.refusal));
        Seam::on_result = [&](int, KernelResult &r) {
            r.status = c.status;
            r.reason = c.reason;
        };
        const KernelQpAnswer a = solve();
        EXPECT_EQ(a.refusal, c.refusal);
        EXPECT_EQ(a.solves, 1);
        EXPECT_EQ(a.solution.status, QpStatus::kNumericalError);
        EXPECT_EQ(adapter.counters().asked, ++asked);
        if (c.status == St::kNumericalError) {
            expect_nothing_kept();
            ++asked;
        }
    }
    expect_sums();
}

TEST_F(KernelQpAdapterSeams, ASecondSolveCanFailInItsOwnWay) {
    Seam::on_result = [](int solve, KernelResult &r) {
        if (solve == 2) {
            r.status = KernelStatus::kInfeasible;
            r.reason = KernelReason::kFarkasCertificate;
        }
    };
    KernelQpAnswer a = solve();
    EXPECT_EQ(a.refusal, Refusal::kRepeatInfeasible);
    EXPECT_EQ(a.proof_e.size(), 0);
    EXPECT_EQ(adapter.counters().zero_repeat_infeasible, 1);

    Seam::on_result = [](int solve, KernelResult &r) {
        if (solve == 2) {
            r.x[0] = std::numeric_limits<double>::quiet_NaN();
        }
    };
    a = solve();
    EXPECT_EQ(a.refusal, Refusal::kNotFinite);
    EXPECT_EQ(adapter.counters().zero_repeat_refused, 1);
    expect_sums();
}

TEST_F(KernelQpAdapterSeams, WhatIsNotFiniteOrOffTheRowsIsNoAnswer) {
    p.qp.be(0) = 1.0; // 0 is no reference
    for (const int which : {0, 1, 2}) {
        SCOPED_TRACE(which);
        Seam::on_result = [which](int, KernelResult &r) {
            (which == 0 ? r.x : which == 1 ? r.row_multipliers : r.bound_multipliers)[0] = kInf;
        };
        EXPECT_EQ(solve().refusal, Refusal::kNotFinite);
    }
    Seam::on_result = [](int, KernelResult &r) { r.x[1] += 1.0; };
    const KernelQpAnswer a = solve();
    EXPECT_EQ(a.refusal, Refusal::kReading);
    EXPECT_EQ(a.solution.status, QpStatus::kNumericalError);
    EXPECT_EQ(a.solution.certificate.reason, QpCertificateRefusal::kRowStructural);
    EXPECT_EQ(a.solution.x.size(), 0);
    expect_sums();
}

// The kernel's word is no proof: its vector is read once more, on the problem as it was given.
TEST_F(KernelQpAdapterSeams, AProofThatDoesNotHoldIsNoAnswer) {
    p.qp.be(0) = 9.0;
    // No multipliers with a proof, whatever the kernel leaves in them.
    Seam::on_result = [](int, KernelResult &r) {
        r.row_multipliers.assign(1, 1.0);
        r.bound_multipliers.assign(2, 1.0);
    };
    const KernelQpAnswer proved = solve();
    ASSERT_EQ(proved.solution.status, QpStatus::kInfeasible);
    EXPECT_EQ(proved.solution.lambda_e, Vec::Zero(1));
    EXPECT_EQ(proved.solution.z, Vec::Zero(2));
    Seam::on_result = [](int, KernelResult &r) {
        for (double &y : r.multipliers) {
            y = -y;
        }
    };
    const KernelQpAnswer a = solve();
    EXPECT_EQ(a.refusal, Refusal::kProofRejected);
    EXPECT_EQ(a.proof_e.size(), 0);
    expect_sums();

    // A loose row with a wrong sign. The verifier reads it as 0 and accepts the rest, but what is
    // given out would not be what it has read.
    p.qp.Ai = SpMatRM(1, 2);
    p.qp.Ai.insert(0, 0) = 1.0;
    p.qp.bi = Vec::Constant(1, 5.0);
    Seam::on_result = [](int, KernelResult &r) { r.multipliers[1] = -1.0; };
    EXPECT_EQ(solve().refusal, Refusal::kProofRejected);
    Seam::reset();
    EXPECT_EQ(solve().solution.status, QpStatus::kInfeasible);
    expect_sums();
}

TEST_F(KernelQpAdapterSeams, AnExceptionLeavesTheCountersAsTheyWere) {
    ASSERT_TRUE(solve().usable());
    for (const int at : {1, 2}) {
        SCOPED_TRACE(at);
        const KernelQpCounters before = adapter.counters();
        Seam::on_result = [at](int solve, KernelResult &) {
            if (solve == at) {
                throw std::runtime_error("from the kernel");
            }
        };
        EXPECT_THROW((void)solve(), std::runtime_error);
        const KernelQpCounters &c = adapter.counters();
        EXPECT_EQ(c.asked, before.asked);
        EXPECT_EQ(c.cold + c.seeded + c.warm, before.cold + before.seeded + before.warm);
        EXPECT_EQ(c.zero_read, before.zero_read);
        EXPECT_EQ(c.zero_failed, before.zero_failed);
        expect_sums();
        expect_nothing_kept();
    }
    // This one is the kernel's word for data it does not take.
    Seam::on_result = [](int, KernelResult &) { throw std::invalid_argument("from the kernel"); };
    const KernelQpAnswer a = solve();
    EXPECT_EQ(a.refusal, Refusal::kInvalidInput);
    EXPECT_EQ(a.solves, 1);
    expect_sums();
    expect_nothing_kept();
}

// min x0 on 0 <= x0 <= 1, inexact and with x0 on its bound but not held there, so without a price.
// The price that was read goes out, with the side; if that side is the window's, as a window.
TEST_F(KernelQpAdapterSeams, AnInexactAnswerHasThePriceOfABoundThatTheKernelDoesNotHold) {
    QpProblem &qp = p.qp;
    qp.g = Vec::Ones(1);
    qp.H = SpMatRM(1, 1);
    qp.Ae = SpMatRM(0, 1);
    qp.be = Vec(0);
    qp.Ai = SpMatRM(0, 1);
    qp.lower = Vec::Zero(1);
    qp.upper = Vec::Ones(1);
    KernelStatus status = KernelStatus::kInexact;
    Seam::on_result = [&status](int, KernelResult &r) {
        r.status = status;
        r.labels.state[0] = kernel::LabelState::kSuperbasic;
        r.bound_multipliers[0] = 0.0;
    };
    KernelQpAnswer a = adapter.solve({.qp = qp});
    ASSERT_TRUE(a.usable()) << to_string(a.refusal);
    EXPECT_EQ(a.solution.status, QpStatus::kInexact);
    EXPECT_EQ(a.solution.z(0), 1.0);
    EXPECT_EQ(a.solution.bound_state[0], BoundState::kAtLower);
    EXPECT_EQ(a.solution.bound_exports, std::vector<Index>{0});
    EXPECT_FALSE(a.solution.tr_active[0]);

    qp.lower(0) = -4.0;
    a = adapter.solve({.qp = qp, .radius = 2.0});
    ASSERT_TRUE(a.usable()) << to_string(a.refusal);
    EXPECT_EQ(a.solution.x(0), -2.0);
    EXPECT_EQ(a.solution.z(0), 0.0);
    EXPECT_EQ(a.solution.bound_state[0], BoundState::kFree);
    EXPECT_TRUE(a.solution.tr_active[0]);

    status = KernelStatus::kOptimal; // then the kernel's own multiplier goes out
    qp.lower(0) = 0.0;
    a = adapter.solve({.qp = qp});
    ASSERT_TRUE(a.usable()) << to_string(a.refusal);
    EXPECT_EQ(a.solution.status, QpStatus::kOptimal);
    EXPECT_EQ(a.solution.z(0), 0.0);
    EXPECT_TRUE(a.solution.bound_exports.empty());
}

// min 2^20 x0 + g1 x1 + 1/2 x2^2 - x2 on x0, x1 >= 0 and |x2| <= 4, ended at (0, 0, 1) with x0 and
// x1 on their sides. Their multipliers are 2^20 and g1, and the scale of the stationarity is 2^20:
// g1 = -2^-10 is wrong by 2^-30 < 1e-8 of it, and by more than 1e-6 on its own.
class KernelQpAdapterSigns : public KernelQpAdapterSeams {
  protected:
    static constexpr double kWrong = -0x1p-10;
    KernelQpAdapterSigns() {
        qp.H = SpMatRM(3, 3);
        qp.H.insert(2, 2) = 1.0;
        qp.g = Vec(3);
        qp.g << 0x1p20, kWrong, -1.0;
        qp.Ae = SpMatRM(0, 3);
        qp.be = Vec(0);
        qp.Ai = SpMatRM(0, 3);
        qp.bi = Vec(0);
        qp.lower = Vec(3);
        qp.lower << 0.0, 0.0, -4.0;
        qp.upper = Vec(3);
        qp.upper << kInf, 8.0, 4.0;
    }
    void SetUp() override {
        KernelQpAdapterSeams::SetUp();
        end_at(0.0, kernel::NonbasicSide::kLower);
    }
    void end_at(double x1, kernel::NonbasicSide side) {
        Seam::on_result = [this, x1, side](int, KernelResult &r) {
            r.status = KernelStatus::kInexact;
            r.x = {0.0, x1, 1.0};
            r.labels.state.assign(3, kernel::LabelState::kNonbasic);
            r.labels.state[2] = kernel::LabelState::kSuperbasic;
            r.labels.side = {kernel::NonbasicSide::kLower, side, kernel::NonbasicSide::kLower};
            r.bound_multipliers = {qp.g(0), qp.g(1), 0.0};
        };
    }
    KernelQpAnswer ask(double radius = kInf) {
        return adapter.solve(
            {.qp = qp, .radius = radius, .inexact = &bounds, .compare_with_zero = false});
    }
    // x3 in [1, 1] with the cost `g3`, beside the three.
    void hold_at_one(double g3) {
        widen(g3, 1.0, 1.0);
        const auto end = Seam::on_result;
        Seam::on_result = [this, end](int solve, KernelResult &r) {
            end(solve, r);
            r.x.push_back(1.0);
            r.labels.state.push_back(kernel::LabelState::kNonbasic);
            r.labels.side.push_back(kernel::NonbasicSide::kLower);
            r.bound_multipliers.push_back(qp.g(3));
        };
    }
    // x3 >= 0 with the cost `weight` closes the row x2 + x3 = 2. g2 is such that x2 = 1 stays.
    void elastic(double weight) {
        widen(weight, 0.0, 16.0);
        qp.g(2) = weight - 1.0;
        qp.Ae = SpMatRM(1, 4);
        qp.Ae.insert(0, 2) = 1.0;
        qp.Ae.insert(0, 3) = 1.0;
        qp.be = Vec::Constant(1, 2.0);
        const auto end = Seam::on_result;
        Seam::on_result = [weight, end](int solve, KernelResult &r) {
            end(solve, r);
            r.x.push_back(1.0);
            r.labels.state.push_back(kernel::LabelState::kBasic);
            r.labels.side.push_back(kernel::NonbasicSide::kLower);
            r.bound_multipliers.push_back(0.0);
            r.labels.state.push_back(kernel::LabelState::kNonbasic); // the row
            r.labels.side.push_back(kernel::NonbasicSide::kLower);
            r.row_multipliers = {weight};
        };
    }
    void widen(double g3, double lower, double upper) {
        const auto wide = [](const Vec &v, double last) {
            Vec w(4);
            w << v, last;
            return w;
        };
        qp.H = SpMatRM(4, 4);
        qp.H.insert(2, 2) = 1.0;
        qp.g = wide(qp.g, g3);
        qp.lower = wide(qp.lower, lower);
        qp.upper = wide(qp.upper, upper);
        qp.Ae = SpMatRM(0, 4);
        qp.Ai = SpMatRM(0, 4);
    }
    void expect_usable_with_decrease(double decrease, bool compare_with_zero) {
        const KernelQpAnswer a =
            adapter.solve({.qp = qp, .inexact = &bounds, .compare_with_zero = compare_with_zero});
        ASSERT_TRUE(a.usable()) << to_string(a.refusal);
        EXPECT_EQ(a.sides_let_go, std::vector<Index>{1});
        EXPECT_LE(a.let_go.decrease, decrease);
        EXPECT_GE(a.let_go.decrease, decrease * (1.0 - 0x1p-40));
    }
    void expect_refused() {
        const KernelQpAnswer a = ask();
        EXPECT_EQ(a.refusal, Refusal::kInexactRefused);
        EXPECT_EQ(adapter.counters().signs_freed, 0);
        EXPECT_TRUE(a.sides_let_go.empty());
        expect_sums();
    }
    QpProblem qp;
    QpInexactBounds bounds = qp_inexact_bounds(QpOptions{}, 1e-6, 1e-6);
};

TEST_F(KernelQpAdapterSigns, ASideWithinTheToleranceOfTheStationarityIsLetGo) {
    KernelQpAnswer a = adapter.solve({.qp = qp, .compare_with_zero = false});
    ASSERT_TRUE(a.usable()) << to_string(a.refusal);
    // Nobody judges it here, so the answer is the kernel's. The common rule refuses it, as before.
    EXPECT_EQ(a.solution.z(1), kWrong);
    EXPECT_EQ(a.solution.bound_state[1], BoundState::kAtLower);
    EXPECT_EQ(a.solution.certificate.sign, 0x1p-30);
    EXPECT_EQ(a.solution.certificate.dual_sign, 0x1p-10);
    EXPECT_EQ(qp_inexact_verdict(a.solution.certificate, bounds), QpInexactVerdict::kRefusedSign);
    EXPECT_EQ(adapter.counters().signs_freed, 0);
    EXPECT_TRUE(a.sides_let_go.empty());

    a = ask();
    ASSERT_TRUE(a.usable()) << to_string(a.refusal);
    const QpSolution &s = a.solution;
    EXPECT_EQ(s.status, QpStatus::kInexact);
    EXPECT_EQ(s.x, (Vec(3) << 0.0, 0.0, 1.0).finished());
    EXPECT_EQ(s.z, (Vec(3) << 0x1p20, 0.0, 0.0).finished());
    EXPECT_EQ(s.bound_state[0], BoundState::kAtLower);
    EXPECT_EQ(s.bound_state[1], BoundState::kFree);
    EXPECT_FALSE(s.tr_active[1]);
    EXPECT_TRUE(s.bound_exports.empty());
    EXPECT_EQ(s.certificate.dual_sign, 0.0);
    EXPECT_EQ(s.certificate.sign, 0.0);
    // What was the multiplier is now in the stationarity, less the rounding of the reading.
    EXPECT_GT(s.certificate.stationarity, 0x1p-31);
    EXPECT_LE(s.certificate.stationarity, 0x1p-30);
    EXPECT_EQ(qp_inexact_verdict(s.certificate, bounds), QpInexactVerdict::kAccepted);
    EXPECT_EQ(adapter.counters().signs_freed, 1);
    EXPECT_EQ(a.sides_let_go, std::vector<Index>{1});
    EXPECT_EQ(adapter.counters().inexact_read_optimal, 2); // once for each solve
    expect_sums();
}

// The reading forms the multipliers of the bounds anew. Here every number of the kernel is finite,
// and 2^40 lambda = 2^1040 is not.
TEST_F(KernelQpAdapterSigns, AMultiplierThatOverflowsInTheReadingIsNoAnswer) {
    qp.Ai = SpMatRM(1, 3);
    qp.Ai.insert(0, 0) = 0x1p40;
    qp.bi = Vec::Zero(1);
    double multiplier = -1.0;
    const auto end = Seam::on_result;
    Seam::on_result = [&](int solve, KernelResult &r) {
        end(solve, r);
        r.labels.state.push_back(kernel::LabelState::kNonbasic);
        r.labels.side.push_back(kernel::NonbasicSide::kUpper);
        r.row_multipliers = {multiplier};
    };
    KernelQpAnswer a = adapter.solve({.qp = qp, .compare_with_zero = false});
    ASSERT_TRUE(a.usable()) << to_string(a.refusal);
    EXPECT_EQ(a.solution.status, QpStatus::kInexact);
    EXPECT_EQ(a.solution.z(0), 0x1p20 + 0x1p40);
    multiplier = -0x1p1000;
    a = adapter.solve({.qp = qp, .compare_with_zero = false});
    EXPECT_EQ(a.refusal, Refusal::kNotFinite);
    EXPECT_EQ(a.solution.z.size(), 0);
    expect_sums();
}

// H x = 2^1100, and the scale of the certificate would be infinite: every error over it reads 0.
TEST_F(KernelQpAdapterSigns, AScaleThatOverflowsIsNoReading) {
    qp.H.coeffRef(2, 2) = 0x1p600;
    qp.upper(2) = 0x1p501;
    const auto end = Seam::on_result;
    Seam::on_result = [end](int solve, KernelResult &r) {
        end(solve, r);
        r.x[2] = 0x1p500;
    };
    EXPECT_EQ(adapter.solve({.qp = qp, .compare_with_zero = false}).refusal, Refusal::kNotFinite);
    EXPECT_EQ(ask().refusal, Refusal::kNotFinite);
    expect_sums();
}

// Here H x = 2^600 is finite and x'Hx is not.
TEST_F(KernelQpAdapterSigns, AValueThatOverflowsIsNoReading) {
    qp.g(2) = -0x1p600;
    qp.upper(2) = 0x1p601;
    const auto end = Seam::on_result;
    Seam::on_result = [end](int solve, KernelResult &r) {
        end(solve, r);
        r.x[2] = 0x1p600;
    };
    EXPECT_EQ(adapter.solve({.qp = qp, .compare_with_zero = false}).refusal, Refusal::kNotFinite);
    expect_sums();
}

// The term g'x = 2^1030 alone is not finite.
TEST_F(KernelQpAdapterSigns, ALinearTermThatOverflowsIsNoReading) {
    qp.g(0) = 0x1p1000;
    qp.lower(0) = 0x1p30;
    const auto end = Seam::on_result;
    Seam::on_result = [end](int solve, KernelResult &r) {
        end(solve, r);
        r.x[0] = 0x1p30;
    };
    EXPECT_EQ(adapter.solve({.qp = qp, .compare_with_zero = false}).refusal, Refusal::kNotFinite);
    expect_sums();
}

TEST_F(KernelQpAdapterSigns, NoAnswerBecomesOptimalByASideLetGo) {
    const auto end = Seam::on_result;
    Seam::on_result = [end](int solve, KernelResult &r) {
        end(solve, r);
        r.status = KernelStatus::kOptimal;
    };
    std::vector<bool> read;
    Seam::on_reading = [&read](bool freed, TerminalCertificate &c) {
        read.push_back(freed);
        c.holds = freed;
        c.reason = freed ? QpCertificateRefusal::kNone : QpCertificateRefusal::kComplementarity;
    };
    const KernelQpAnswer a = ask();
    EXPECT_EQ(a.refusal, Refusal::kInexactRefused);
    EXPECT_EQ(read, (std::vector<bool>{false, true}));
    EXPECT_TRUE(a.sides_let_go.empty());
    EXPECT_EQ(adapter.counters().signs_freed, 0);
    expect_sums();
}

TEST_F(KernelQpAdapterSigns, AnUpperSideIsLetGoToo) {
    qp.g(1) = -kWrong;
    end_at(8.0, kernel::NonbasicSide::kUpper);
    const KernelQpAnswer a = ask();
    ASSERT_TRUE(a.usable()) << to_string(a.refusal);
    EXPECT_EQ(a.solution.x(1), 8.0);
    EXPECT_EQ(a.solution.z(1), 0.0);
    EXPECT_EQ(a.solution.bound_state[1], BoundState::kFree);
    EXPECT_EQ(adapter.counters().signs_freed, 1);
}

// The step is at the radius with or without a multiplier, and the caller has to see that.
TEST_F(KernelQpAdapterSigns, ASideOfTheWindowStaysOne) {
    qp.g(1) = -kWrong;
    end_at(2.0, kernel::NonbasicSide::kUpper);
    const KernelQpAnswer a = ask(2.0);
    ASSERT_TRUE(a.usable()) << to_string(a.refusal);
    EXPECT_EQ(a.solution.z(1), 0.0);
    EXPECT_EQ(a.solution.bound_state[1], BoundState::kFree);
    EXPECT_TRUE(a.solution.tr_active[1]);
    EXPECT_TRUE(a.solution.bound_exports.empty());
    EXPECT_EQ(adapter.counters().signs_freed, 1);

    qp.g(1) = kWrong;
    qp.lower(1) = -8.0;
    end_at(-2.0, kernel::NonbasicSide::kLower);
    const KernelQpAnswer b = ask(2.0);
    ASSERT_TRUE(b.usable()) << to_string(b.refusal);
    EXPECT_EQ(b.solution.z(1), 0.0);
    EXPECT_TRUE(b.solution.tr_active[1]);
    EXPECT_EQ(b.sides_let_go, std::vector<Index>{1});
    EXPECT_EQ(adapter.counters().signs_freed, 2);
}

// Nothing is tried there, which the count of the variables off their sides would show.
TEST_F(KernelQpAdapterSigns, AMultiplierBeyondTheRelativeToleranceIsRefused) {
    qp.g(1) = -0x1p-6; // 2^-26 > 1e-8 of the scale
    end_at(0x1p-60, kernel::NonbasicSide::kLower);
    expect_refused();
    EXPECT_EQ(adapter.counters().signs_off_side, 0);

    qp.g(1) = kWrong; // within it, but the kernel's own test of the signs has failed
    const auto end = Seam::on_result;
    Seam::on_result = [&](int solve, KernelResult &r) {
        end(solve, r);
        ASSERT_TRUE(r.finished.has_value());
        r.finished->caps.failed.add(cert::Cap::kSign);
    };
    expect_refused();
    EXPECT_EQ(adapter.counters().signs_off_side, 0);
}

TEST_F(KernelQpAdapterSigns, TheRelativeToleranceIsTheCallers) {
    bounds.sign = 0x1p-31;
    expect_refused();
}

// In the caller's units the multiplier is 2^-10 / 2^10 and within the limit: nothing is done.
TEST_F(KernelQpAdapterSigns, TheAbsoluteLimitIsInTheCallersUnits) {
    bounds.caller_units = true;
    bounds.units.ji = &qp.Ai;
    bounds.units.obj = 0x1p10;
    KernelQpAnswer a = ask();
    ASSERT_TRUE(a.usable()) << to_string(a.refusal);
    EXPECT_EQ(a.solution.z(1), kWrong);
    EXPECT_EQ(adapter.counters().signs_freed, 0);
    bounds.units.obj = 1.0;
    a = ask();
    ASSERT_TRUE(a.usable()) << to_string(a.refusal);
    EXPECT_EQ(a.solution.z(1), 0.0);
    EXPECT_EQ(adapter.counters().signs_freed, 1);
}

TEST_F(KernelQpAdapterSigns, AMultiplierWithinTheAbsoluteLimitStays) {
    qp.g(1) = -0x1p-21; // 4.8e-7
    const KernelQpAnswer a = ask();
    ASSERT_TRUE(a.usable()) << to_string(a.refusal);
    EXPECT_EQ(a.solution.z(1), -0x1p-21);
    EXPECT_EQ(a.solution.bound_state[1], BoundState::kAtLower);
    EXPECT_EQ(adapter.counters().signs_freed, 0);
}

// x1 is off its sides and the row -x1 <= -1 holds it, with the multiplier g1 < 0.
TEST_F(KernelQpAdapterSigns, ARowKeepsTheAbsoluteLimit) {
    qp.Ai = SpMatRM(1, 3);
    qp.Ai.insert(0, 1) = -1.0;
    qp.bi = Vec::Constant(1, -1.0);
    Seam::on_result = [this](int, KernelResult &r) {
        r.status = KernelStatus::kInexact;
        r.x = {0.0, 1.0, 1.0};
        r.labels.state = {kernel::LabelState::kNonbasic, kernel::LabelState::kBasic,
                          kernel::LabelState::kSuperbasic, kernel::LabelState::kNonbasic};
        r.labels.side.assign(4, kernel::NonbasicSide::kLower);
        r.labels.side[3] = kernel::NonbasicSide::kUpper;
        r.row_multipliers = {-qp.g(1)}; // g + H x = A'y + z with A = (0, -1, 0)
        r.bound_multipliers = {qp.g(0), 0.0, 0.0};
    };
    expect_refused();
}

// x'Hx = -1, so an answer is given only if something else says that the point is a minimizer. A
// certificate for the sides that hold does; with one of them let go it says nothing any more.
TEST_F(KernelQpAdapterSigns, ACertificateDoesNotGoOnWithoutTheSide) {
    qp.H.coeffRef(2, 2) = -1.0;
    qp.g(2) = 1.0;
    qp.lower(0) = -0x1p-19; // the model goes down by 2 along x0, and up by 1/2 along x2
    const auto end_at_zero = Seam::on_result;
    const auto end = [&](int solve, KernelResult &r) {
        end_at_zero(solve, r);
        r.x[0] = qp.lower(0);
    };
    cert::SecondOrder report = cert::SecondOrder::kUnverified;
    Seam::on_result = [&](int solve, KernelResult &r) {
        end(solve, r);
        ASSERT_TRUE(r.finished.has_value());
        r.finished->report = report;
    };
    for (const cert::SecondOrder said :
         {cert::SecondOrder::kUnverified, cert::SecondOrder::kCertifiedStrict}) {
        report = said;
        const KernelQpAnswer a = ask();
        EXPECT_EQ(a.refusal, Refusal::kInexactRefused);
        EXPECT_TRUE(a.sides_let_go.empty());
        EXPECT_EQ(a.solution.certificate.dual_sign, 0.0); // the sign was no longer in the way
        EXPECT_FALSE(a.solution.certificate.inertia_trusted);
        EXPECT_EQ(a.solution.certificate.curvature, -1.0);
    }
    EXPECT_EQ(adapter.counters().signs_freed, 0);
    qp.g(1) = -0x1p-21; // within the absolute limit: the side stays, and the certificate counts
    report = cert::SecondOrder::kUnverified;
    KernelQpAnswer a = ask();
    EXPECT_EQ(a.refusal, Refusal::kInexactRefused);
    EXPECT_EQ(a.solution.certificate.dual_sign, 0x1p-21);
    report = cert::SecondOrder::kCertifiedStrict;
    a = ask();
    ASSERT_TRUE(a.usable()) << to_string(a.refusal);
    EXPECT_TRUE(a.solution.certificate.inertia_trusted);
    EXPECT_EQ(adapter.counters().signs_freed, 0);
    expect_sums();
}

// Every test would pass without the multiplier, but not because the point is any better.
TEST_F(KernelQpAdapterSigns, AVariableOffItsSideIsNotLetGo) {
    end_at(0x1p-60, kernel::NonbasicSide::kLower);
    expect_refused();
    EXPECT_EQ(adapter.counters().signs_off_side, 1);
    qp.g(1) = -kWrong;
    end_at(8.0 - 0x1p-50, kernel::NonbasicSide::kUpper);
    expect_refused();
    EXPECT_EQ(adapter.counters().signs_off_side, 2);
}

// HOW MUCH A SIDE MAY BE WORTH. Here x1 could gain 2^-10 times its way of 8, and the model goes
// down by 1/2.
TEST_F(KernelQpAdapterSigns, WhatASideLetGoIsWorthIsReported) {
    const KernelQpAnswer a = ask();
    ASSERT_TRUE(a.usable()) << to_string(a.refusal);
    EXPECT_EQ(a.let_go.multiplier, 0x1p-10);
    EXPECT_EQ(a.let_go.relative, 0x1p-30);
    EXPECT_GE(a.let_go.gain, 0x1p-7);
    EXPECT_LE(a.let_go.gain, 0x1p-7 * (1.0 + 0x1p-50));
    EXPECT_LE(a.let_go.decrease, 0.5);
    EXPECT_GE(a.let_go.decrease, 0.5 * (1.0 - 0x1p-50));
    EXPECT_EQ(adapter.counters().signs_too_dear, 0);

    qp.g(1) = -0x1p-21; // within the absolute limit: no side comes into question
    EXPECT_EQ(ask().let_go.multiplier, 0.0);
}

// Near the end of a solve: hardly a step is left, and the scale is still 2^20. The multiplier is a
// thousand times the absolute limit, and no test but this one stands in the way.
TEST_F(KernelQpAdapterSigns, WithHardlyADecreaseLeftASideIsNotLetGo) {
    const double step = 0x1p-20;
    qp.g(2) = -step;
    const auto end = Seam::on_result;
    Seam::on_result = [&](int solve, KernelResult &r) {
        end(solve, r);
        r.x[2] = step;
    };
    const KernelQpAnswer a = adapter.solve({.qp = qp, .inexact = &bounds}); // 0 is the reference
    EXPECT_EQ(a.refusal, Refusal::kInexactRefused);
    EXPECT_TRUE(a.sides_let_go.empty());
    EXPECT_EQ(a.solution.certificate.dual_sign, 0x1p-10); // refused as it was read
    EXPECT_EQ(adapter.counters().signs_too_dear, 1);
    EXPECT_EQ(adapter.counters().signs_freed, 0);
    EXPECT_GT(a.let_go.decrease, 0.0);
    EXPECT_LE(a.let_go.decrease, 0x1p-41);
    expect_sums();
}

// The largest way that is a tenth of the decrease: 0.05 / 2^-10 = 51.2.
TEST_F(KernelQpAdapterSigns, ASideMayBeWorthATenthOfTheDecrease) {
    qp.upper(1) = 51.1875;
    ASSERT_TRUE(ask().usable());
    EXPECT_EQ(adapter.counters().signs_freed, 1);
    qp.upper(1) = 51.21875;
    const KernelQpAnswer a = ask();
    EXPECT_EQ(a.refusal, Refusal::kInexactRefused);
    EXPECT_EQ(adapter.counters().signs_too_dear, 1);
    qp.upper(1) = 1e3; // the way ends at the radius, too
    EXPECT_FALSE(ask().usable());
    EXPECT_TRUE(ask(8.0).usable());
    expect_sums();
}

// Two sides that are worth 3/4 of the tenth each.
TEST_F(KernelQpAdapterSigns, TheSidesAreCountedTogether) {
    qp.upper(1) = 38.0;
    ASSERT_TRUE(ask().usable());
    qp.g(0) = kWrong;
    qp.g(2) = -0x1p20;
    qp.H.coeffRef(2, 2) = 0x1p40;
    qp.upper(0) = 38.0;
    const auto end = Seam::on_result;
    Seam::on_result = [&](int solve, KernelResult &r) {
        end(solve, r);
        r.x[2] = 0x1p-20; // the decrease is 1/2 as before
    };
    const KernelQpAnswer both = ask();
    EXPECT_EQ(both.refusal, Refusal::kInexactRefused);
    EXPECT_EQ(both.let_go.multiplier, 0x1p-10);
    EXPECT_EQ(adapter.counters().signs_too_dear, 1);
    qp.upper(0) = 1.0;
    const KernelQpAnswer a = ask();
    ASSERT_TRUE(a.usable()) << to_string(a.refusal);
    EXPECT_EQ(a.sides_let_go, (std::vector<Index>{0, 1}));
}

TEST_F(KernelQpAdapterSigns, ASideWithoutAnotherSideIsNotLetGo) {
    qp.upper(1) = kInf;
    const KernelQpAnswer a = ask();
    EXPECT_EQ(a.refusal, Refusal::kInexactRefused);
    EXPECT_EQ(a.let_go.gain, kInf);
    EXPECT_EQ(adapter.counters().signs_too_dear, 1);
    ASSERT_TRUE(ask(8.0).usable()); // the radius ends the way
    expect_sums();
}

// Both sides are finite, and the product is not.
TEST_F(KernelQpAdapterSigns, AGainThatOverflowsIsNoGain) {
    qp.g(0) = 0x1p60;
    qp.g(1) = -0x1p30;
    qp.upper(1) = 0x1p1000;
    const KernelQpAnswer a = ask();
    EXPECT_EQ(a.refusal, Refusal::kInexactRefused);
    EXPECT_EQ(a.let_go.multiplier, 0x1p30);
    EXPECT_EQ(a.let_go.gain, kInf);
    EXPECT_EQ(adapter.counters().signs_too_dear, 1);
}

// The model is above its value at 0: x3 is held at 1 and costs 3.
TEST_F(KernelQpAdapterSigns, WithoutADecreaseNoSideIsLetGo) {
    hold_at_one(3.0);
    const KernelQpAnswer a = ask();
    EXPECT_EQ(a.refusal, Refusal::kInexactRefused);
    EXPECT_LE(a.let_go.decrease, -2.5);
    EXPECT_EQ(adapter.counters().signs_too_dear, 1);
    qp.g(3) = -3.0;
    expect_usable_with_decrease(3.5, false);
}

// An elastic problem in small: the row x2 + x3 = 2 with the slack x3 >= 0, which costs 3. The
// answer is x2 = 1 and x3 = 1, where the model is at 5.5, and at x2 = 0 the slack would cost 6. The
// price of the row is 3, so 6 - 5.5 is the decrease. Compared with 0, which misses the row, there
// is none.
TEST_F(KernelQpAdapterSigns, AnElasticProblemIsMeasuredWithThePriceOfItsRows) {
    elastic(3.0);
    expect_usable_with_decrease(0.5, false);
    KernelQpAnswer a = adapter.solve({.qp = qp, .inexact = &bounds});
    EXPECT_EQ(a.refusal, Refusal::kInexactRefused);
    EXPECT_LE(a.let_go.decrease, -5.5);
    EXPECT_EQ(adapter.counters().signs_too_dear, 1);

    // This decrease can be too small as well: its tenth over 2^-10 is a way of 51.2.
    qp.upper(1) = 51.1875;
    ASSERT_TRUE(ask().usable());
    qp.upper(1) = 51.21875;
    a = ask();
    EXPECT_EQ(a.refusal, Refusal::kInexactRefused);
    EXPECT_GT(a.let_go.decrease, 0.49);
    EXPECT_EQ(adapter.counters().signs_too_dear, 2);
    expect_sums();
}

// What the kernel gives as the multiplier does not decide: the reading forms it from the other
// terms.
TEST_F(KernelQpAdapterSigns, TheMultiplierIsTheOneThatWasRead) {
    const auto end = Seam::on_result;
    Seam::on_result = [&](int solve, KernelResult &r) {
        end(solve, r);
        r.bound_multipliers[1] = 0.5;
    };
    KernelQpAnswer a = ask();
    ASSERT_TRUE(a.usable()) << to_string(a.refusal);
    EXPECT_EQ(a.solution.z(1), 0.0);
    EXPECT_LE(a.solution.certificate.stationarity, 0x1p-30);
    EXPECT_EQ(adapter.counters().signs_freed, 1);
}

// The labels are kept, so the same activity goes on from them, and the side is held there.
TEST_F(KernelQpAdapterSigns, TheNextSolveGoesOnFromTheLabels) {
    const KernelQpAnswer first = ask();
    ASSERT_TRUE(first.usable()) << to_string(first.refusal);
    const KernelQpAnswer a = adapter.solve(
        {.qp = qp, .seed = &first.solution, .inexact = &bounds, .compare_with_zero = false});
    ASSERT_TRUE(a.usable()) << to_string(a.refusal);
    EXPECT_EQ(a.start, kernel::StartKind::kWarm);
}

// ---- the floating-point mode of the caller ---------------------------------------------------

#ifdef HVEN_TEST_HAS_FP_MODE

constexpr double kEta = 0x1p-1074; // the smallest double above 0

// The fixture's own numbers are ordinary. Each test asks in the default mode and as a caller that
// flushes subnormal numbers to 0.
class KernelQpAdapterModeSeams : public KernelQpAdapterSigns {
  protected:
    void SetUp() override {
        KernelQpAdapterSigns::SetUp();
        if (!cert::FpEnvGuard::supported()) {
            GTEST_SKIP() << "no guard for this environment";
        }
        ASSERT_TRUE(fp_mode::in(fp_mode::kFlushing, fp_mode::flushes));
    }
    // One variable without rows.
    static QpProblem one(double g, double lower, double upper) {
        QpProblem q;
        q.g = Vec::Constant(1, g);
        q.H = SpMatRM(1, 1);
        q.Ae = SpMatRM(0, 1);
        q.be = Vec(0);
        q.Ai = SpMatRM(0, 1);
        q.bi = Vec(0);
        q.lower = Vec::Constant(1, lower);
        q.upper = Vec::Constant(1, upper);
        return q;
    }
    // `judge` sees the answer of a new adapter for each mode.
    template <class F> static void in_both(const KernelQpRequest &request, F &&judge) {
        for (const unsigned mode : {fp_mode::kPlain, fp_mode::kFlushing}) {
            SCOPED_TRACE(mode);
            KernelQpAdapter asked{QpOptions{}};
            const KernelQpAnswer a = fp_mode::in(mode, [&] { return asked.solve(request); });
            judge(a, asked.counters());
        }
    }
};

// min x on [0, 1], and the first end is said to be at eta: the value there is above that at 0.
TEST_F(KernelQpAdapterModeSeams, AValueAboveZeroByTheSmallestNumberIsAbove) {
    const QpProblem q = one(1.0, 0.0, 1.0);
    Seam::on_result = [](int solve, KernelResult &r) {
        if (solve == 1) {
            r.x[0] = kEta;
        }
    };
    in_both({.qp = q}, [](const KernelQpAnswer &a, const KernelQpCounters &c) {
        ASSERT_TRUE(a.usable()) << to_string(a.refusal);
        EXPECT_EQ(a.solves, 2);
        EXPECT_EQ(a.solution.x(0), 0.0);
        EXPECT_EQ(a.against_zero, ZeroComparison::kHolds);
        EXPECT_EQ(a.zero_first_excess, kEta);
        EXPECT_EQ(c.zero_failed, 1);
        EXPECT_EQ(c.zero_repaired, 1);
        EXPECT_EQ(c.zero_excess_convex, kEta);
    });
}

// 0 misses the row by eta: no reference that refuses an answer, and no promise about it either.
TEST_F(KernelQpAdapterModeSeams, AZeroThatMissesARowByTheSmallestNumberRefusesNothing) {
    p.qp.be(0) = kEta;
    KernelResult first;
    Seam::on_result = [&first](int solve, KernelResult &r) {
        if (solve == 1) {
            first = r;
            return;
        }
        const auto factor = r.factor;
        r = first;
        r.factor = factor;
    };
    in_both({.qp = p.qp, .seed = &p.seed}, [](const KernelQpAnswer &a, const KernelQpCounters &c) {
        ASSERT_TRUE(a.usable()) << to_string(a.refusal);
        EXPECT_EQ(a.solves, 2);
        EXPECT_EQ(a.zero.missed, kEta);
        EXPECT_EQ(a.against_zero, ZeroComparison::kUnproved);
        EXPECT_EQ(c.zero_given_unproved, 1);
    });
}

// x >= 3 and x <= 5 on [0, 1]. The weight of the loose row is -eta, which is no weight of a proof.
TEST_F(KernelQpAdapterModeSeams, ANegativeWeightOfAProofIsNegative) {
    QpProblem q = one(1.0, 0.0, 1.0);
    q.Ai = SpMatRM(2, 1);
    q.Ai.insert(0, 0) = 1.0;
    q.Ai.insert(1, 0) = -1.0;
    q.bi = Vec(2);
    q.bi << 5.0, -3.0;
    Seam::on_result = [](int, KernelResult &r) { r.multipliers[0] = -kEta; };
    in_both({.qp = q}, [](const KernelQpAnswer &a, const KernelQpCounters &) {
        EXPECT_EQ(a.refusal, Refusal::kProofRejected);
        EXPECT_EQ(a.proof_i.size(), 0);
    });
}

// min -x on [0, eta], ended at 0 with the multiplier -1. A bound of its own has a sign, a fixed
// variable has none.
TEST_F(KernelQpAdapterModeSeams, AWrongSignBetweenTwoBoundsIsNotOptimal) {
    const QpProblem q = one(-1.0, 0.0, kEta);
    Seam::on_result = [](int, KernelResult &r) {
        r.status = KernelStatus::kOptimal;
        r.x = {0.0};
        r.labels.state = {kernel::LabelState::kNonbasic};
        r.labels.side = {kernel::NonbasicSide::kLower};
        r.bound_multipliers = {-1.0};
    };
    in_both({.qp = q}, [](const KernelQpAnswer &a, const KernelQpCounters &) {
        EXPECT_NE(a.solution.status, QpStatus::kOptimal);
    });
}

TEST_F(KernelQpAdapterModeSeams, AVariableOffItsSideByTheSmallestNumberIsNotLetGo) {
    end_at(kEta, kernel::NonbasicSide::kLower);
    in_both({.qp = qp, .inexact = &bounds, .compare_with_zero = false},
            [](const KernelQpAnswer &a, const KernelQpCounters &c) {
                EXPECT_EQ(a.refusal, Refusal::kInexactRefused);
                EXPECT_EQ(c.signs_off_side, 1);
                EXPECT_EQ(c.signs_freed, 0);
            });
}

// x3 >= 0 has no other side and the multiplier -eta: what it could gain has no limit.
TEST_F(KernelQpAdapterModeSeams, AMultiplierOfTheSmallestSizeHasASign) {
    widen(-kEta, 0.0, kInf);
    const auto end = Seam::on_result;
    Seam::on_result = [end](int solve, KernelResult &r) {
        end(solve, r);
        r.x.push_back(0.0);
        r.labels.state.push_back(kernel::LabelState::kNonbasic);
        r.labels.side.push_back(kernel::NonbasicSide::kLower);
        r.bound_multipliers.push_back(-kEta);
    };
    in_both({.qp = qp, .inexact = &bounds, .compare_with_zero = false},
            [](const KernelQpAnswer &a, const KernelQpCounters &c) {
                EXPECT_EQ(a.refusal, Refusal::kInexactRefused);
                EXPECT_EQ(c.signs_too_dear, 1);
                EXPECT_EQ(c.signs_freed, 0);
            });
}

TEST_F(KernelQpAdapterModeSeams, TheControlWordComesBackAfterAnException) {
    Seam::on_result = [](int, KernelResult &) { throw std::runtime_error("from the kernel"); };
    for (const unsigned mode : {fp_mode::kPlain, fp_mode::kFlushing, fp_mode::kUpward}) {
        const auto [before, after] = fp_mode::in(mode, [&] {
            constexpr unsigned kControl = ~0x3FU; // without the exception flags
            const unsigned word = _mm_getcsr() & kControl;
            try {
                (void)solve();
            } catch (const std::runtime_error &) {
                return std::pair{word, _mm_getcsr() & kControl};
            }
            return std::pair{word, ~word};
        });
        EXPECT_EQ(after, before);
    }
}

#endif // HVEN_TEST_HAS_FP_MODE

} // namespace

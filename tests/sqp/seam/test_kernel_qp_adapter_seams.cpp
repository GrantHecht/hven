// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// What the adapter of the QP kernel makes of results that no input is known to give. They come in
// through KernelQpAdapterSeam (docs/testing.md); the solves behind them are real.

#include <atomic>
#include <functional>
#include <limits>
#include <numeric>
#include <stdexcept>
#include <vector>

#include <gtest/gtest.h>

#include <hven/detail/sqp/kernel_qp_adapter.h>
#include <hven/detail/sqp/kernel_qp_adapter_seam.h>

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

} // namespace

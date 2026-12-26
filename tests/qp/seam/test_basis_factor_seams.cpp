// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// The basis factorization's reactions to answers the LU library gives only on rare input, or not
// at a chosen place: the stability ladder and its exhaustion, overflows on either LU object, the
// refinement and refactorization of a failed solve, and every outcome of an update. The answers
// come through BasisFactorSeam (hven/detail/qp/kernel/basis_factor_seam.h).

#include <algorithm>
#include <array>
#include <cstddef>
#include <functional>
#include <limits>
#include <optional>
#include <span>
#include <stdexcept>
#include <utility>
#include <vector>

#include <gtest/gtest.h>

#include <hven/detail/qp/kernel/basis_factor.h>
#include <hven/detail/qp/kernel/basis_factor_seam.h>

#include "qp/support/basis_test_support.h"

namespace {

using namespace hven::detail::basis;
using hven::basis_test::Data;
using hven::basis_test::Problem;
using hven::basis_test::sigma_min_at_least;
using Seam = hven::detail::testing::BasisFactorSeam;
using Labels = std::vector<Index>;

constexpr double kNan = std::numeric_limits<double>::quiet_NaN();

class BasisFactorSeams : public ::testing::Test {
  protected:
    void SetUp() override {
        Seam::reset();
        d.rhs = {1.0, 2.0, 3.0};
        d.cost = {1.0, 1.0, 2.0, 0.0, 0.0, 0.0, 0.0};
    }
    void TearDown() override { Seam::reset(); }

    // Answers each factorization of `object` in turn; past the list, or at an empty entry, the
    // library answers. Every request is recorded.
    using Answers = std::vector<std::optional<Seam::FactorAnswer>>;
    void script(Answers working, Answers rank = {}) {
        requests.clear();
        std::size_t w = 0;
        std::size_t r = 0;
        Seam::on_factorize =
            [this, working, rank, w,
             r](const Seam::Request &q) mutable -> std::optional<Seam::FactorAnswer> {
            requests.push_back(q);
            const bool is_work = q.object == Seam::Object::kWorking;
            const Answers &list = is_work ? working : rank;
            std::size_t &k = is_work ? w : r;
            return k < list.size() ? list[k++] : std::nullopt;
        };
    }
    // Alters the outputs of the solves of `kind` numbered [from, to), counted from now on.
    void corrupt(Seam::Solve kind, int from, int to, double add) {
        int seen = 0;
        Seam::on_solve = [=](Seam::Solve k, std::span<double> out) mutable {
            if (k == kind) {
                if (seen >= from && seen < to) {
                    out[0] += add;
                }
                ++seen;
            }
        };
    }
    static Seam::FactorAnswer answer(Seam::Status s, std::vector<Removal> flags = {}) {
        return {s, std::move(flags)};
    }
    static Answers repeat(int n, Seam::Status s) {
        return Answers(static_cast<std::size_t>(n), answer(s));
    }
    void start(const Labels &labels = {0, 1, 2}) {
        f = BasisFactor();
        f.reset(p.view(), labels);
    }
    void accept() { ASSERT_EQ(f.factorize(d.view()).event, BasisEvent::kAccepted); }
    Labels labels() const { return {f.labels().begin(), f.labels().end()}; }

    // Column 1 has the smallest pivot.
    Problem p =
        Problem::from_rows({{4.0, 0.0, 1.0, 2.0}, {1.0, 0.5, 0.0, 1.0}, {0.0, 0.0, 5.0, 3.0}});
    Data d{p};
    BasisFactor f;
    std::vector<Seam::Request> requests;
};

TEST_F(BasisFactorSeams, TheLadderRunsAllItsEntriesInOrder) {
    start();
    script(repeat(kLadderEntries, Seam::Status::kNonFinite));
    const BasisOutcome out = f.factorize(d.view());
    ASSERT_EQ(out.event, BasisEvent::kStatus);
    EXPECT_EQ(out.reason, BasisReason::kLuNonfiniteFactors); // nothing but overflows
    EXPECT_EQ(f.counters().lu_nonfinite_factors, 1);
    EXPECT_EQ(f.counters().ladder_steps, kLadderEntries - 1);
    EXPECT_FALSE(f.usable());
    constexpr std::array<double, 7> tolerances{3.99, 2.00, 1.41, 1.19, 1.09, 1.02, 1.01};
    ASSERT_EQ(requests.size(), 21U);
    for (std::size_t k = 0; k < requests.size(); ++k) {
        EXPECT_EQ(requests[k].object, Seam::Object::kWorking);
        EXPECT_EQ(requests[k].entry, static_cast<int>(k) + 1);
        EXPECT_EQ(requests[k].pivoting, static_cast<int>(k / 7));
        EXPECT_EQ(requests[k].factor_tolerance, tolerances[k % 7]);
        EXPECT_EQ(requests[k].singularity_tolerance, 3.7e-11);
        EXPECT_TRUE(requests[k].keep_factors);
    }
}

TEST_F(BasisFactorSeams, AnOverflowClimbsOneEntryAndTheNextFactorizationStartsOver) {
    start();
    script(repeat(1, Seam::Status::kNonFinite));
    accept();
    EXPECT_EQ(f.ladder_entry(), 2);
    EXPECT_EQ(f.counters().ladder_steps, 1);
    EXPECT_EQ(f.counters().rank_factorizations, 0);
    f.set_basis(labels());
    accept();
    EXPECT_EQ(requests.back().entry, 1);
    EXPECT_EQ(f.ladder_entry(), 1);
}

TEST_F(BasisFactorSeams, TheAcceptedFactorizationIsMadeAgainAtItsRecordedEntry) {
    hven::basis_test::Draw draw(41);
    // Sparse, so that the pivot search has a choice the tolerance restricts.
    std::vector<std::vector<double>> rows(24, std::vector<double>(24, 0.0));
    for (std::size_t i = 0; i < rows.size(); ++i) {
        for (std::size_t j = 0; j < rows.size(); ++j) {
            const Index keep = draw.below(100);
            const Index roll = draw.below(1999);
            if (keep < 15 || i == j) {
                rows[i][j] = static_cast<double>(roll - 999) / 64.0;
            }
        }
    }
    p = Problem::from_rows(rows);
    d = Data(p);
    for (double &v : d.rhs) {
        v = static_cast<double>(draw.below(9));
    }
    for (double &v : d.cost) {
        v = static_cast<double>(draw.below(9));
    }
    Labels all(24);
    for (std::size_t k = 0; k < all.size(); ++k) {
        all[k] = static_cast<Index>(k);
    }
    start(all);
    accept();
    const FactorExport at_default = f.export_factors();

    constexpr int kRecorded = 6;
    script({});
    ASSERT_EQ(f.factorize(d.view(), kRecorded).event, BasisEvent::kAccepted);
    ASSERT_EQ(requests.size(), 1U);
    EXPECT_EQ(requests[0].entry, kRecorded);
    EXPECT_EQ(requests[0].factor_tolerance, 1.02);
    ASSERT_EQ(f.ladder_entry(), kRecorded);
    const FactorExport accepted = f.export_factors();
    ASSERT_EQ(accepted.status, ExportStatus::kOk);
    const double sigma = f.sigma_ind();
    const double condition = f.condition_estimate();
    double kappa = 0.0;
    ASSERT_TRUE(f.factor_condition(kappa));
    const double x_ref = f.reference_x();
    const double pi_ref = f.reference_pi();
    // The two entries pivot differently here, so that the entry is visible in the factors.
    ASSERT_NE(at_default.lower.value, accepted.lower.value);

    // Every stricter entry fails: the factors are gone.
    script({});
    corrupt(Seam::Solve::kForward, 0, 1000, 1e-3);
    ASSERT_EQ(f.factorize(d.view(), kRecorded + 1).event, BasisEvent::kStatus);
    EXPECT_EQ(requests.size(), static_cast<std::size_t>(kLadderEntries - kRecorded));
    EXPECT_FALSE(f.usable());
    EXPECT_EQ(f.ladder_entry(), kLadderEntries);

    // Only the status is read: no solve runs.
    script({});
    const Index solves = f.counters().solves;
    const BasisOutcome again = f.remake(kRecorded);
    ASSERT_EQ(again.event, BasisEvent::kAccepted);
    EXPECT_TRUE(f.usable());
    EXPECT_TRUE(again.from_position.empty());
    EXPECT_EQ(f.counters().solves, solves);
    ASSERT_EQ(requests.size(), 1U);
    EXPECT_EQ(requests[0].entry, kRecorded);
    EXPECT_EQ(f.ladder_entry(), kRecorded);
    const FactorExport remade = f.export_factors();
    ASSERT_EQ(remade.status, ExportStatus::kOk);
    EXPECT_EQ(remade.row_order, accepted.row_order);
    EXPECT_EQ(remade.column_order, accepted.column_order);
    for (const auto &[a, b] :
         {std::pair{&remade.lower, &accepted.lower}, std::pair{&remade.upper, &accepted.upper}}) {
        EXPECT_EQ(a->start, b->start);
        EXPECT_EQ(a->column, b->column);
        EXPECT_EQ(a->value, b->value);
    }
    EXPECT_EQ(f.sigma_ind(), sigma);
    EXPECT_EQ(f.condition_estimate(), condition);
    double kappa_again = 0.0;
    ASSERT_TRUE(f.factor_condition(kappa_again));
    EXPECT_EQ(kappa_again, kappa);
    EXPECT_EQ(f.reference_x(), x_ref);
    EXPECT_EQ(f.reference_pi(), pi_ref);

    EXPECT_THROW((void)f.factorize(d.view(), 0), std::invalid_argument);
    EXPECT_THROW((void)f.factorize(d.view(), kLadderEntries + 1), std::invalid_argument);
    EXPECT_THROW((void)f.remake(0), std::invalid_argument);
}

TEST_F(BasisFactorSeams, TheStatusesOfARemake) {
    using Case = std::pair<Seam::Status, BasisReason>;
    for (const auto &[s, reason] :
         {Case{Seam::Status::kOutOfStorage, BasisReason::kLuOutOfStorage},
          Case{Seam::Status::kNonFinite, BasisReason::kLuNonfiniteFactors}}) {
        start();
        accept();
        script(repeat(1, s));
        const BasisOutcome out = f.remake(1);
        ASSERT_EQ(out.event, BasisEvent::kStatus);
        EXPECT_EQ(out.reason, reason);
        EXPECT_FALSE(f.usable());
        EXPECT_EQ(requests.size(), 1U); // no ladder pass
    }
    start();
    accept();
    script({answer(Seam::Status::kSingular, {{1, 1}})});
    EXPECT_EQ(f.remake(1).event, BasisEvent::kRepair);
    // Only an entry this basis matrix was accepted at can be made again.
    Seam::reset();
    const auto defect = [&](int entry) {
#ifdef NDEBUG
        const BasisOutcome out = f.remake(entry);
        EXPECT_EQ(out.event, BasisEvent::kStatus);
        EXPECT_EQ(out.reason, BasisReason::kLuContractViolation);
#else
        EXPECT_DEATH((void)f.remake(entry), "contract");
#endif
    };
    start();
    defect(1); // never factorized
    accept();
    defect(2);
    ASSERT_EQ(f.replace(0, 3).outcome, UpdateOutcome::kOk);
    defect(1); // another basis matrix
}

// A basis accepted by a reading at a raised singularity tolerance is made again at the ordinary
// one: the tolerance decides the flags only, so the factors are the same.
TEST_F(BasisFactorSeams, AFactorizationAcceptedAtARaisedToleranceIsMadeAgain) {
    p = Problem::from_rows({{4.0, 1.0, 0.0, 2.0}, {1.0, 3.0, 1.0, 1.0}, {0.0, 1.0, 5.0, 3.0}});
    d = Data(p);
    d.rhs = {1.0, 2.0, 3.0};
    start();
    script(repeat(2, Seam::Status::kNonFinite)); // accepted at the third entry
    ASSERT_EQ(f.reading(d.view(), 1e-5).event, BasisEvent::kAccepted);
    ASSERT_EQ(f.ladder_entry(), 3);
    EXPECT_EQ(requests.back().singularity_tolerance, 1e-5);
    const FactorExport accepted = f.export_factors();
    ASSERT_EQ(accepted.status, ExportStatus::kOk);
    const double sigma = f.sigma_ind();

    script({});
    corrupt(Seam::Solve::kForward, 0, 1000, 1e-3);
    ASSERT_EQ(f.factorize(d.view(), 4).event, BasisEvent::kStatus);
    script({});
    ASSERT_EQ(f.remake(3).event, BasisEvent::kAccepted);
    ASSERT_EQ(requests.size(), 1U);
    EXPECT_EQ(requests[0].singularity_tolerance, 3.7e-11);
    const FactorExport remade = f.export_factors();
    ASSERT_EQ(remade.status, ExportStatus::kOk);
    EXPECT_EQ(remade.row_order, accepted.row_order);
    EXPECT_EQ(remade.column_order, accepted.column_order);
    EXPECT_EQ(remade.lower.value, accepted.lower.value);
    EXPECT_EQ(remade.upper.value, accepted.upper.value);
    EXPECT_EQ(f.sigma_ind(), sigma);
}

TEST_F(BasisFactorSeams, AnUnstableFactorizationClimbsWithoutARankFactorization) {
    for (const Seam::Solve side : {Seam::Solve::kForward, Seam::Solve::kTranspose}) {
        start();
        script({});
        corrupt(side, 0, 1, 1e-6);
        accept();
        EXPECT_EQ(f.ladder_entry(), 2);
        EXPECT_EQ(f.counters().rank_factorizations, 0);
        EXPECT_EQ(f.counters().refinements, 0);
    }
}

TEST_F(BasisFactorSeams, AnExhaustedLadderOutsideARepairIsAStatus) {
    start();
    script({});
    corrupt(Seam::Solve::kForward, 0, 1000, 1e-3);
    const BasisOutcome out = f.factorize(d.view());
    ASSERT_EQ(out.event, BasisEvent::kStatus);
    EXPECT_EQ(out.reason, BasisReason::kLuLadderExhausted);
    EXPECT_EQ(f.counters().lu_ladder_exhausted, 1);
    EXPECT_EQ(f.counters().working_factorizations, kLadderEntries);
    // One stable-looking entry among overflows is no longer "nothing but overflows".
    start();
    Answers mixed = repeat(kLadderEntries, Seam::Status::kNonFinite);
    mixed[4] = std::nullopt;
    script(mixed);
    corrupt(Seam::Solve::kForward, 0, 1000, 1e-3);
    EXPECT_EQ(f.factorize(d.view()).reason, BasisReason::kLuLadderExhausted);
}

TEST_F(BasisFactorSeams, AnExhaustedLadderInsideARepairRemovesTheSmallestDiagonal) {
    start();
    script({});
    corrupt(Seam::Solve::kForward, 0, 1000, 1e-3);
    BasisOutcome out = f.reading(d.view(), 1e-9);
    ASSERT_EQ(out.event, BasisEvent::kRepair);
    EXPECT_EQ(out.cause, RepairCause::kLadderExhausted);
    EXPECT_EQ(out.removal, (std::vector<Removal>{{1, 1}}));
    EXPECT_EQ(f.counters().repair_ladder_exhausted, 1);
    EXPECT_EQ(f.counters().repair_fallback_working_jumin, 0);
    // The rank-revealing factorization comes first, at the reading's tolerance.
    EXPECT_EQ(requests[0].object, Seam::Object::kRank);
    EXPECT_EQ(requests[0].pivoting, 1);
    EXPECT_EQ(requests[0].factor_tolerance, 2.5);
    EXPECT_FALSE(requests[0].keep_factors);
    for (const Seam::Request &q : requests) {
        EXPECT_EQ(q.singularity_tolerance, 1e-9);
    }

    // It overflowed: the working factorization's record.
    start();
    script({}, repeat(1, Seam::Status::kNonFinite));
    corrupt(Seam::Solve::kForward, 0, 1000, 1e-3);
    out = f.reading(d.view(), 1e-9);
    ASSERT_EQ(out.event, BasisEvent::kRepair);
    EXPECT_EQ(out.removal, (std::vector<Removal>{{1, 1}}));
    EXPECT_EQ(f.counters().repair_fallback_working_jumin, 1);
    EXPECT_EQ(f.counters().br_nonfinite, 1);

    // Neither object ever answered.
    start();
    script(repeat(kLadderEntries, Seam::Status::kNonFinite), repeat(1, Seam::Status::kNonFinite));
    out = f.reading(d.view(), 1e-9);
    ASSERT_EQ(out.event, BasisEvent::kStatus);
    EXPECT_EQ(out.reason, BasisReason::kRepairNoEvidence);
    EXPECT_EQ(f.counters().repair_no_evidence, 1);
    EXPECT_FALSE(f.usable());
}

TEST_F(BasisFactorSeams, AWorkingRecordOfAnotherBasisIsNotEvidence) {
    start();
    accept(); // leaves a record for {0, 1, 2}
    ASSERT_EQ(f.replace(0, 3).outcome, UpdateOutcome::kOk);
    script(repeat(kLadderEntries, Seam::Status::kNonFinite), repeat(1, Seam::Status::kNonFinite));
    EXPECT_EQ(f.reading(d.view(), 1e-9).reason, BasisReason::kRepairNoEvidence);
}

TEST_F(BasisFactorSeams, ANonFiniteRecomputationIsReadByTheRankFactorization) {
    // Nothing flagged: its smallest diagonal goes.
    start();
    script({});
    corrupt(Seam::Solve::kForward, 0, 1, kNan);
    BasisOutcome out = f.factorize(d.view());
    ASSERT_EQ(out.event, BasisEvent::kRepair);
    EXPECT_EQ(out.cause, RepairCause::kNonfiniteRecheck);
    EXPECT_EQ(out.removal, (std::vector<Removal>{{1, 1}}));
    EXPECT_EQ(f.counters().repair_nonfinite_removed, 1);
    EXPECT_EQ(f.counters().rank_factorizations, 1);
    EXPECT_EQ(f.counters().ladder_steps, 0); // not an instability
    // Flags: they are the removal.
    start();
    script({}, {answer(Seam::Status::kSingular, {{2, 0}})});
    corrupt(Seam::Solve::kTranspose, 0, 1, kNan);
    out = f.factorize(d.view());
    ASSERT_EQ(out.event, BasisEvent::kRepair);
    EXPECT_EQ(out.cause, RepairCause::kFlagged);
    EXPECT_EQ(out.removal, (std::vector<Removal>{{2, 0}}));
    EXPECT_EQ(f.evidence(), RankEvidence::kRefuted);
}

TEST_F(BasisFactorSeams, ASingularFactorizationPrefersTheRankFactorizationsFlags) {
    const std::vector<Removal> working{{0, 0}};
    const std::vector<Removal> rank{{2, 2}, {1, 1}};
    start();
    script({answer(Seam::Status::kSingular, working)}, {answer(Seam::Status::kSingular, rank)});
    BasisOutcome out = f.factorize(d.view());
    EXPECT_EQ(out.cause, RepairCause::kSingular);
    EXPECT_EQ(out.removal, rank);
    // It flags nothing, or overflows: the triggering flags stand.
    for (const Answers &r : {Answers{}, repeat(1, Seam::Status::kNonFinite)}) {
        start();
        script({answer(Seam::Status::kSingular, working)}, r);
        out = f.factorize(d.view());
        ASSERT_EQ(out.event, BasisEvent::kRepair);
        EXPECT_EQ(out.removal, working);
        // Already read on this basis: no second reading.
        script({answer(Seam::Status::kSingular, working)});
        out = f.factorize(d.view());
        EXPECT_EQ(out.removal, working);
        EXPECT_EQ(f.counters().rank_factorizations, 1);
        EXPECT_EQ(f.counters().br_latch_reused, 1);
    }
    // Inside a repair the working flags are used, after the one rank-revealing factorization.
    start();
    script({answer(Seam::Status::kSingular, working)});
    out = f.reading(d.view(), 1e-9);
    EXPECT_EQ(out.cause, RepairCause::kFlagged);
    EXPECT_EQ(out.removal, working);
    EXPECT_EQ(f.counters().rank_factorizations, 1);
}

TEST_F(BasisFactorSeams, AnOverflowingEstimateGivesNoIndicatedConditioning) {
    start();
    script({}, repeat(1, Seam::Status::kNonFinite));
    corrupt(Seam::Solve::kForward, 1, 2, kNan); // the estimator's first solve
    accept();
    EXPECT_EQ(f.sigma_ind(), 0.0);
    EXPECT_EQ(f.condition_estimate(), std::numeric_limits<double>::infinity());
    EXPECT_EQ(f.latch().outcome, LatchRecord::Outcome::kInconclusive);
    EXPECT_EQ(f.counters().rank_factorizations, 1);
    // An update cannot raise it from zero.
    Seam::reset();
    ASSERT_EQ(f.replace(0, 3).outcome, UpdateOutcome::kOk);
    EXPECT_EQ(f.sigma_ind(), 0.0);
}

TEST_F(BasisFactorSeams, AReadingReusesARecordOnlyAtItsToleranceOrAbove) {
    start();
    script({}, repeat(1, Seam::Status::kNonFinite));
    ASSERT_EQ(f.reading(d.view(), 1e-9).event, BasisEvent::kAccepted);
    ASSERT_EQ(f.reading(d.view(), 1e-10).event, BasisEvent::kAccepted);
    EXPECT_EQ(f.counters().rank_factorizations, 1);
    ASSERT_EQ(f.reading(d.view(), 1e-8).event, BasisEvent::kAccepted);
    EXPECT_EQ(f.counters().rank_factorizations, 2);
    EXPECT_EQ(f.latch().theta, 1e-8);
    // The working flags depend on the tolerance too: each reading made its own factorization.
    EXPECT_EQ(f.counters().working_factorizations, 3);
}

TEST_F(BasisFactorSeams, EveryStatusOfAFactorizationHasAReason) {
    const auto reason = [&](Answers w, Answers r) {
        start();
        script(std::move(w), std::move(r));
        const BasisOutcome out = f.reading(d.view(), 1e-9);
        EXPECT_EQ(out.event, BasisEvent::kStatus);
        EXPECT_FALSE(f.usable());
        return out.reason;
    };
    EXPECT_EQ(reason(repeat(1, Seam::Status::kOutOfStorage), {}), BasisReason::kLuOutOfStorage);
    EXPECT_EQ(reason({}, repeat(1, Seam::Status::kOutOfStorage)), BasisReason::kLuOutOfStorage);
    start();
    Seam::on_factorize = [](const Seam::Request &) -> std::optional<Seam::FactorAnswer> {
        throw std::runtime_error("injected");
    };
    const Labels before = labels();
    EXPECT_EQ(f.factorize(d.view()).reason, BasisReason::kLuInternalError);
    EXPECT_EQ(f.counters().lu_internal_error, 1);
    // Exhausted memory reaches the caller with the basis intact.
    Seam::on_factorize = [](const Seam::Request &) -> std::optional<Seam::FactorAnswer> {
        throw std::bad_alloc();
    };
    EXPECT_THROW((void)f.factorize(d.view()), std::bad_alloc);
    EXPECT_FALSE(f.usable());
    EXPECT_EQ(labels(), before);
    Seam::reset();
    accept();

    for (const Seam::Status s : {Seam::Status::kNonFiniteInput, Seam::Status::kNoDiagonalPivot}) {
#ifdef NDEBUG
        EXPECT_EQ(reason(repeat(1, s), {}), BasisReason::kLuContractViolation);
        EXPECT_EQ(f.counters().lu_contract_violation, 1);
#else
        start();
        script(repeat(1, s));
        EXPECT_DEATH((void)f.factorize(d.view()), "contract");
#endif
    }
}

TEST_F(BasisFactorSeams, AFailedResidualIsRefinedThenRefactorizedThenClimbs) {
    const std::vector<double> b{5.0, 1.5, 5.0}; // B (1, 1, 1)
    std::vector<double> x(3);
    const auto expect_solution = [&] {
        for (const double v : x) {
            EXPECT_NEAR(v, 1.0, 1e-12);
        }
    };
    // One refinement is enough.
    start();
    accept();
    corrupt(Seam::Solve::kForward, 0, 1, 1e-3);
    ASSERT_EQ(f.solve(d.view(), b, x).event, BasisEvent::kAccepted);
    expect_solution();
    EXPECT_EQ(f.counters().refinements, 1);
    EXPECT_EQ(f.counters().working_factorizations, 1);
    // Fresh factors, refinement fails too: the ladder from the next entry.
    corrupt(Seam::Solve::kForward, 0, 2, 1e-3);
    ASSERT_EQ(f.solve(d.view(), b, x).event, BasisEvent::kAccepted);
    expect_solution();
    EXPECT_EQ(f.ladder_entry(), 2);
    EXPECT_EQ(f.counters().demand_refactorizations, 0);
    // Updated factors: one refactorization at the first entry.
    ASSERT_EQ(f.replace(0, 3).outcome, UpdateOutcome::kOk);
    ASSERT_EQ(f.replace(3, 0).outcome, UpdateOutcome::kOk);
    corrupt(Seam::Solve::kForward, 0, 2, 1e-3);
    ASSERT_EQ(f.solve(d.view(), b, x).event, BasisEvent::kAccepted);
    expect_solution();
    EXPECT_EQ(f.counters().demand_refactorizations, 1);
    EXPECT_EQ(f.ladder_entry(), 1);
    EXPECT_EQ(f.updates(), 0);
}

TEST_F(BasisFactorSeams, ASolveNoLadderEntryCanRepairIsAStatus) {
    start();
    accept();
    // Only this right-hand side and its refinement are corrupted: every factorization passes its
    // own test.
    int solves = 0;
    bool refining = false;
    Seam::on_solve = [&](Seam::Solve k, std::span<double> out) {
        if (k != Seam::Solve::kForward) {
            return;
        }
        ++solves;
        const bool here = out[1] > 50.0;
        if (here || refining) {
            out[0] += 1.0;
        }
        refining = here;
    };
    const std::vector<double> b{0.0, 50.0, 0.0}; // x_1 = 100
    std::vector<double> x(3);
    const BasisOutcome out = f.solve(d.view(), b, x);
    ASSERT_EQ(out.event, BasisEvent::kStatus);
    EXPECT_EQ(out.reason, BasisReason::kSolveResidual);
    EXPECT_EQ(f.counters().solve_residual, 1);
    EXPECT_EQ(f.counters().working_factorizations, kLadderEntries);
    EXPECT_FALSE(f.usable());
    EXPECT_GT(solves, kLadderEntries);
}

TEST_F(BasisFactorSeams, ANonFiniteSolve) {
    const std::vector<double> b{5.0, 1.5, 5.0};
    std::vector<double> x(3);
    // Fresh factors: a refactorization would repeat it, so the rank is read instead.
    start();
    accept();
    corrupt(Seam::Solve::kForward, 0, 1000, kNan);
    BasisOutcome out = f.solve(d.view(), b, x);
    ASSERT_EQ(out.event, BasisEvent::kStatus);
    EXPECT_EQ(out.reason, BasisReason::kNonfiniteSolve);
    EXPECT_EQ(f.counters().working_factorizations, 1);
    EXPECT_EQ(f.counters().rank_factorizations, 1);
    // Flags turn it into a repair.
    Seam::reset();
    start();
    accept();
    script({}, {answer(Seam::Status::kSingular, {{1, 1}})});
    corrupt(Seam::Solve::kForward, 0, 1000, kNan);
    out = f.solve(d.view(), b, x);
    ASSERT_EQ(out.event, BasisEvent::kRepair);
    EXPECT_EQ(out.cause, RepairCause::kFlagged);
    // Updated factors: one refactorization, and the solve again.
    Seam::reset();
    start();
    accept();
    ASSERT_EQ(f.replace(0, 3).outcome, UpdateOutcome::kOk);
    ASSERT_EQ(f.replace(3, 0).outcome, UpdateOutcome::kOk);
    corrupt(Seam::Solve::kForward, 0, 1, kNan);
    ASSERT_EQ(f.solve(d.view(), b, x).event, BasisEvent::kAccepted);
    EXPECT_NEAR(x[0], 1.0, 1e-12);
    EXPECT_EQ(f.counters().demand_refactorizations, 1);
    EXPECT_EQ(f.counters().rank_factorizations, 0);
}

// A certified reading's solve that overflows ends the reading, not the factors.
TEST_F(BasisFactorSeams, ANonFiniteReadingSolveSaysNothingAboutTheBasis) {
    start();
    accept();
    corrupt(Seam::Solve::kTranspose, 1, 2, kNan); // the second row
    EXPECT_EQ(f.read_bound(), BoundReading::kUnresolved);
    EXPECT_EQ(f.counters().readings_unresolved, 1);
    EXPECT_EQ(f.counters().reading_solves, 2);
    EXPECT_FALSE(f.certified_bound().defined());
    EXPECT_TRUE(f.usable());
    EXPECT_EQ(f.evidence(), RankEvidence::kIndicated);
    EXPECT_EQ(f.counters().nonfinite_solve, 0);
    EXPECT_EQ(f.counters().rank_factorizations, 0);
    // These factors have had their reading; those of another ladder entry have not.
    EXPECT_EQ(f.read_bound(), BoundReading::kSkipped);
    accept();
    EXPECT_EQ(f.read_bound(), BoundReading::kSkipped);
    ASSERT_EQ(f.factorize(d.view(), 2).event, BasisEvent::kAccepted);
    EXPECT_EQ(f.read_bound(), BoundReading::kBound);
    EXPECT_EQ(f.evidence(), RankEvidence::kCertified);
}

// Rows of the inverse that are finite and wrong: nothing is proved either way.
TEST_F(BasisFactorSeams, AWrongReadingSolveGivesNoBound) {
    start();
    accept();
    corrupt(Seam::Solve::kTranspose, 0, 1, 1.0);
    EXPECT_EQ(f.read_bound(), BoundReading::kUnresolved);
    EXPECT_EQ(f.counters().readings_unresolved, 1);
    EXPECT_FALSE(f.certified_bound().defined());
}

// The bound is about the matrix, the rank evidence about the factorizations: a refutation ends with
// an accepted one, whatever is proved.
TEST_F(BasisFactorSeams, ABoundDoesNotEndARefutation) {
    start();
    accept();
    ASSERT_EQ(f.read_bound(), BoundReading::kBound);
    f.follow_exchange(0, 3);
    Seam::on_update = [](Seam::Update &u) { u.outcome = UpdateOutcome::kSingular; };
    ASSERT_EQ(f.replace(0, 3).outcome, UpdateOutcome::kSingular);
    Seam::reset();
    EXPECT_EQ(f.certified_bound().source, BoundSource::kExchange);
    EXPECT_TRUE(sigma_min_at_least(p.basis(f.labels()), 3, f.certified_bound().sigma_lo));
    EXPECT_EQ(f.evidence(), RankEvidence::kRefuted);
    ASSERT_EQ(f.reading(d.view(), 3.7e-11).event, BasisEvent::kAccepted);
    EXPECT_EQ(f.evidence(), RankEvidence::kCertified);
    EXPECT_EQ(f.certified_bound().source, BoundSource::kExchange);
}

// Factors that are not to be used say nothing against the bound found with the old ones.
TEST_F(BasisFactorSeams, AnUnstableUpdateLeavesTheBoundFoundBeforeIt) {
    start();
    accept();
    ASSERT_EQ(f.read_bound(), BoundReading::kBound);
    f.follow_exchange(0, 3);
    Seam::on_update = [](Seam::Update &u) { u.outcome = UpdateOutcome::kUnstable; };
    ASSERT_EQ(f.replace(0, 3).outcome, UpdateOutcome::kUnstable);
    Seam::reset();
    EXPECT_FALSE(f.usable());
    const CertifiedBound found = f.certified_bound();
    EXPECT_EQ(found.source, BoundSource::kExchange);
    EXPECT_EQ(found.reading, 1);
    EXPECT_EQ(found.steps, 1);
    EXPECT_GT(found.sigma_lo, 0.0);
    EXPECT_TRUE(sigma_min_at_least(p.basis(f.labels()), 3, found.sigma_lo));
    EXPECT_FALSE(f.bound_reading_due());
    EXPECT_EQ(f.evidence(), RankEvidence::kCertified);
    accept();
    EXPECT_EQ(f.certified_bound().sigma_lo, found.sigma_lo);
    EXPECT_EQ(f.certified_bound().phi_hi, found.phi_hi);
}

// The estimate starts anew at every attempt at a reading, also at one that gives nothing: what the
// exchanges have cost so far is then no reason to try again.
TEST_F(BasisFactorSeams, AFailedReadingStartsTheEstimateAnew) {
    start();
    accept();
    ASSERT_EQ(f.read_bound(), BoundReading::kBound);
    ASSERT_EQ(labels(), (Labels{0, 1, 2}));
    // B^-1 (2, 1, 3) = (0.35, 1.3, 0.6), the second entry off by 0.25.
    f.follow_exchange(0, 3, std::vector<double>{0.35, 1.55, 0.6});
    ASSERT_EQ(f.replace(0, 3).outcome, UpdateOutcome::kOk);
    const CertifiedBound loose = f.certified_bound();
    ASSERT_TRUE(loose.defined());
    EXPECT_GT(loose.phi_hi, 2.0 * loose.phi_estimate);
    EXPECT_TRUE(f.bound_reading_due());
    corrupt(Seam::Solve::kTranspose, 0, 1, kNan);
    EXPECT_EQ(f.read_bound(), BoundReading::kUnresolved);
    EXPECT_FALSE(f.bound_reading_due());
    EXPECT_EQ(f.certified_bound().phi_estimate, loose.phi_hi);
    EXPECT_EQ(f.certified_bound().phi_hi, loose.phi_hi);
    EXPECT_EQ(f.certified_bound().sigma_lo, loose.sigma_lo);
    EXPECT_EQ(f.certified_bound().source, BoundSource::kExchange);
}

TEST_F(BasisFactorSeams, ATransposedRightHandSideFollowsAReorderingRefactorization) {
    // A slack enters behind a structural; the refactorization moves it to the front.
    start();
    accept();
    ASSERT_EQ(f.replace(2, p.slack(2)).outcome, UpdateOutcome::kOk);
    ASSERT_EQ(labels(), (Labels{0, 1, p.slack(2)}));
    const std::vector<double> c{4.0 + 2.0, 1.0, -3.0}; // B' (1, 2, 3)
    std::vector<double> y(3);
    corrupt(Seam::Solve::kTranspose, 0, 2, 1e-3);
    const BasisOutcome out = f.solve_transpose(d.view(), c, y);
    ASSERT_EQ(out.event, BasisEvent::kAccepted);
    EXPECT_EQ(labels(), (Labels{p.slack(2), 0, 1}));
    EXPECT_EQ(out.from_position, (std::vector<Index>{2, 0, 1}));
    EXPECT_NEAR(y[0], 1.0, 1e-12);
    EXPECT_NEAR(y[1], 2.0, 1e-12);
    EXPECT_NEAR(y[2], 3.0, 1e-12);
}

TEST_F(BasisFactorSeams, ANonFiniteSpikeMakesNoUpdate) {
    start();
    accept();
    corrupt(Seam::Solve::kSpike, 0, 1, kNan);
    EXPECT_EQ(f.replace(0, 3).outcome, UpdateOutcome::kNonfiniteSpike);
    EXPECT_EQ(labels(), (Labels{0, 1, 2}));
    EXPECT_TRUE(f.usable());
    EXPECT_EQ(f.updates(), 0);
    EXPECT_EQ(f.replace(0, 3).outcome, UpdateOutcome::kOk);
}

TEST_F(BasisFactorSeams, TheLabelsFollowTheFactorsAtEveryUpdateOutcome) {
    const double sigma = [&] {
        start();
        accept();
        return f.sigma_ind();
    }();
    const auto run = [&](UpdateOutcome o) {
        start();
        BasisOptions opt;
        opt.tol.condition = 1.0; // the latch is set by the first factorization
        f = BasisFactor(opt);
        f.reset(p.view(), Labels{0, 1, 2});
        EXPECT_EQ(f.factorize(d.view()).event, BasisEvent::kAccepted);
        EXPECT_TRUE(f.latch().set);
        Seam::on_update = [o](Seam::Update &u) { u.outcome = o; };
        const UpdateOutcome seen = f.replace(0, 3).outcome;
        Seam::reset();
        return seen;
    };
    for (const UpdateOutcome o : {UpdateOutcome::kUnstable, UpdateOutcome::kSingular}) {
        EXPECT_EQ(run(o), o);
        EXPECT_EQ(labels(), (Labels{3, 1, 2}));
        EXPECT_FALSE(f.usable());
        EXPECT_FALSE(f.latch().set);
        EXPECT_TRUE(f.refactorization_due());
        EXPECT_EQ(f.evidence(),
                  o == UpdateOutcome::kSingular ? RankEvidence::kRefuted : RankEvidence::kNone);
    }
    for (const UpdateOutcome o : {UpdateOutcome::kNoFactors, UpdateOutcome::kOutOfStorage}) {
        EXPECT_EQ(run(o), o);
        EXPECT_EQ(labels(), (Labels{0, 1, 2}));
        EXPECT_FALSE(f.usable());
        EXPECT_TRUE(f.latch().set); // the basis matrix has not changed
    }
    EXPECT_EQ(run(UpdateOutcome::kOk), UpdateOutcome::kOk);
    EXPECT_LE(f.sigma_ind(), sigma);
#ifdef NDEBUG
    EXPECT_EQ(run(UpdateOutcome::kRejectedSpike), UpdateOutcome::kRejectedSpike);
    EXPECT_EQ(labels(), (Labels{0, 1, 2}));
#else
    EXPECT_DEATH((void)run(UpdateOutcome::kRejectedSpike), "contract");
#endif
}

TEST_F(BasisFactorSeams, FactorsAfterAnUnstableUpdateAreNotUpdated) {
    start();
    accept();
    Seam::on_update = [](Seam::Update &u) { u.outcome = UpdateOutcome::kUnstable; };
    ASSERT_EQ(f.replace(0, 3).outcome, UpdateOutcome::kUnstable);
    Seam::reset();
#ifdef NDEBUG
    EXPECT_EQ(f.replace(3, 0).outcome, UpdateOutcome::kContractViolation);
    EXPECT_EQ(labels(), (Labels{3, 1, 2}));
#else
    EXPECT_DEATH((void)f.replace(3, 0), "contract");
#endif
}

// A row of ones over the identity: ||B||_1 = 2 and ||B||_inf = 40. The transposed residual is
// measured against the first.
TEST_F(BasisFactorSeams, ATransposedResidualIsMeasuredWithTheColumnNorm) {
    std::vector<std::vector<double>> rows(40, std::vector<double>(40, 0.0));
    Labels all;
    for (std::size_t i = 0; i < rows.size(); ++i) {
        rows[0][i] = 1.0;
        rows[i][i] = 1.0;
        all.push_back(static_cast<Index>(i));
    }
    p = Problem::from_rows(rows);
    d = Data(p);
    std::vector<double> c(40, 2.0); // B' e
    c[0] = 1.0;
    std::copy(c.begin(), c.end(), d.cost.begin());
    start(all);
    // The bound is 1e-10 (2 + 2) here, 1e-9 (2 + 2) in a checked solve.
    corrupt(Seam::Solve::kTranspose, 0, 1, 1e-9);
    accept();
    EXPECT_EQ(f.ladder_entry(), 2);
    corrupt(Seam::Solve::kTranspose, 0, 1, 1e-8);
    std::vector<double> y(40);
    ASSERT_EQ(f.solve_transpose(d.view(), c, y).event, BasisEvent::kAccepted);
    EXPECT_EQ(f.counters().refinements, 1);
}

TEST_F(BasisFactorSeams, AnOverflowingDiagonalReportedAsSuccessIsNotTrusted) {
    start();
    accept();
    Seam::on_update = [](Seam::Update &u) { u.diagonal = kNan; };
#ifdef NDEBUG
    EXPECT_EQ(f.replace(0, 3).outcome, UpdateOutcome::kNonfiniteDiagonal);
    EXPECT_EQ(labels(), (Labels{3, 1, 2}));
    EXPECT_FALSE(f.usable());
#else
    EXPECT_DEATH((void)f.replace(0, 3), "overflowing update");
#endif
}

// ---- the positions that the library gives ------------------------------------------------------

// Each kind of a position that cannot be used as an index. The orders have `n` entries at least.
struct WrongPosition {
    const char *name;
    std::function<void(Seam::Positions &)> make;
};
const std::vector<WrongPosition> &wrong_positions() {
    static const std::vector<WrongPosition> all{
        {"a row below 0", [](Seam::Positions &at) { at.row.back() = -1; }},
        {"a row past the last", [](Seam::Positions &at) { at.row.back() = std::ssize(at.row); }},
        {"a row twice", [](Seam::Positions &at) { at.row.back() = at.row.front(); }},
        {"a row too few", [](Seam::Positions &at) { at.row.pop_back(); }},
        {"a row too many", [](Seam::Positions &at) { at.row.push_back(std::ssize(at.row)); }},
        {"a column below 0", [](Seam::Positions &at) { at.column.back() = -1; }},
        {"a column past the last",
         [](Seam::Positions &at) { at.column.back() = std::ssize(at.column); }},
        {"a column twice", [](Seam::Positions &at) { at.column.back() = at.column.front(); }},
        {"a column too few", [](Seam::Positions &at) { at.column.pop_back(); }},
        {"a column too many",
         [](Seam::Positions &at) { at.column.push_back(std::ssize(at.column)); }},
        {"a flagged position below 0", [](Seam::Positions &at) { at.flagged = {-1}; }},
        {"a flagged position past the last",
         [](Seam::Positions &at) {
             at.flagged = {std::max(std::ssize(at.row), std::ssize(at.column))};
         }},
        {"a smallest diagonal past the last column",
         [](Seam::Positions &at) { at.smallest = std::ssize(at.column); }},
    };
    return all;
}

TEST_F(BasisFactorSeams, AWrongPositionOfABasisIsRefused) {
    // The second problem is singular: its first two columns are parallel.
    const Problem flat = Problem::from_rows({{1.0, 2.0, 0.0}, {2.0, 4.0, 0.0}, {0.0, 0.0, 1.0}});
    const Data at_flat(flat);
    for (const bool singular : {false, true}) {
        for (const Seam::Object object : {Seam::Object::kWorking, Seam::Object::kRank}) {
            for (const WrongPosition &wrong : wrong_positions()) {
                SCOPED_TRACE(wrong.name);
                SCOPED_TRACE(singular ? "singular" : "regular");
                SCOPED_TRACE(object == Seam::Object::kWorking ? "working" : "rank");
                Seam::reset();
                f = BasisFactor();
                f.reset(singular ? flat.view() : p.view(), Labels{0, 1, 2});
                int seen = 0;
                Seam::on_positions = [&](Seam::Positions &at) {
                    if (at.object == object) {
                        ++seen;
                        wrong.make(at);
                    }
                };
                const Data &data = singular ? at_flat : d;
                const auto run = [&] {
                    return object == Seam::Object::kWorking ? f.factorize(data.view())
                                                            : f.reading(data.view(), 1e-11);
                };
#ifdef NDEBUG
                const BasisOutcome out = run();
                EXPECT_EQ(seen, 1);
                EXPECT_EQ(out.event, BasisEvent::kStatus);
                EXPECT_EQ(out.reason, BasisReason::kLuContractViolation);
                EXPECT_EQ(f.counters().lu_contract_violation, 1);
                EXPECT_FALSE(f.usable());
                EXPECT_EQ(labels(), (Labels{0, 1, 2}));
#else
                EXPECT_DEATH((void)run(), "contract");
#endif
            }
        }
    }
}

TEST_F(BasisFactorSeams, AWrongPositionOfASelectionIsRefused) {
    // Three rows and two or four columns, chosen and as a matrix of their own.
    const Problem tall = Problem::from_rows({{4.0, 1.0}, {1.0, 0.0}, {0.0, 5.0}});
    const Labels two{0, 2};
    const Labels four{0, 1, 2, 3};
    const auto selections = std::to_array<std::function<PivotSelection()>>({
        [&] { return f.select_pivots(two); },
        [&] { return f.select_pivots(four); },
        [&] { return f.select_pivots(tall.view()); },
        [&] { return f.select_pivots(p.view()); },
    });
    for (std::size_t k = 0; k < selections.size(); ++k) {
        for (const WrongPosition &wrong : wrong_positions()) {
            SCOPED_TRACE(wrong.name);
            SCOPED_TRACE(k);
            Seam::reset();
            start();
            Seam::on_positions = [&](Seam::Positions &at) { wrong.make(at); };
#ifdef NDEBUG
            const PivotSelection out = selections[k]();
            EXPECT_EQ(out.reason, BasisReason::kLuContractViolation);
            EXPECT_FALSE(out.inconclusive);
            EXPECT_TRUE(out.pivoted.empty() && out.deficient.empty() && out.rows_left.empty());
            EXPECT_EQ(f.counters().lu_contract_violation, 1);
#else
            EXPECT_DEATH((void)selections[k](), "contract");
#endif
        }
    }
}

// The hook alone changes nothing, and what it puts in place is what is read.
TEST_F(BasisFactorSeams, PositionsInOrderAreTakenAsTheyAre) {
    start();
    const PivotSelection plain = f.select_pivots(Labels{0, 1});
    ASSERT_EQ(plain.pivoted.size(), 2U);
    ASSERT_EQ(plain.rows_left.size(), 1U);
    Seam::on_positions = [](Seam::Positions &) {};
    const PivotSelection same = f.select_pivots(Labels{0, 1});
    EXPECT_EQ(same.pivoted, plain.pivoted);
    EXPECT_EQ(same.rows_left, plain.rows_left);
    // The last position has a row and no column: a flag there says nothing about a column.
    Seam::on_positions = [](Seam::Positions &at) { at.flagged = {0, 2}; };
    const PivotSelection flagged = f.select_pivots(Labels{0, 1});
    EXPECT_EQ(flagged.reason, BasisReason::kNone);
    EXPECT_EQ(flagged.deficient, (std::vector{plain.pivoted[0]}));
    EXPECT_EQ(flagged.pivoted, (std::vector{plain.pivoted[1]}));
    EXPECT_EQ(flagged.rows_left, plain.rows_left);
    // With more columns than rows the last position has a column and no row.
    Seam::reset();
    const PivotSelection wide = f.select_pivots(p.view());
    ASSERT_EQ(wide.pivoted.size(), 3U);
    Seam::on_positions = [](Seam::Positions &at) { at.flagged = {3}; };
    const PivotSelection beyond = f.select_pivots(p.view());
    EXPECT_EQ(beyond.reason, BasisReason::kNone);
    EXPECT_EQ(beyond.pivoted, wide.pivoted);
    EXPECT_TRUE(beyond.deficient.empty() && beyond.rows_left.empty());
}

TEST_F(BasisFactorSeams, ASecondUnstableUpdateRightAfterRefactorizingIsCounted) {
    start();
    accept();
    Seam::on_update = [](Seam::Update &u) { u.outcome = UpdateOutcome::kUnstable; };
    (void)f.replace(0, 3);
    EXPECT_EQ(f.counters().unstable_repeat, 0);
    accept();
    (void)f.replace(3, 0);
    EXPECT_EQ(f.counters().unstable_repeat, 1);
    // A good update in between ends the run.
    Seam::reset();
    accept();
    ASSERT_EQ(f.replace(0, 3).outcome, UpdateOutcome::kOk);
    accept();
    Seam::on_update = [](Seam::Update &u) { u.outcome = UpdateOutcome::kUnstable; };
    (void)f.replace(3, 0);
    EXPECT_EQ(f.counters().unstable_repeat, 1);
}

} // namespace

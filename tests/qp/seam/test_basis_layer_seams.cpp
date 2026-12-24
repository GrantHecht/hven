// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// The basis layer's reaction to every outcome of an update, and the later rounds of a repair, with
// the LU library's answers scripted through BasisFactorSeam.

#include <algorithm>
#include <array>
#include <cstddef>
#include <functional>
#include <limits>
#include <new>
#include <optional>
#include <span>
#include <stdexcept>
#include <utility>
#include <vector>

#include <gtest/gtest.h>

#include <hven/detail/qp/kernel/basis_factor_seam.h>
#include <hven/detail/qp/kernel/basis_layer.h>

#include "qp/support/basis_layer_test_support.h"
#include "qp/support/basis_test_support.h"

namespace {

using namespace hven::detail::basis;
using hven::basis_test::check_solve;
using hven::basis_test::Problem;
using hven::basis_test::Scene;
using hven::basis_test::sigma_min_at_least;
using hven::basis_test::start_with_a_repair;
using Seam = hven::detail::testing::BasisFactorSeam;
using S = LabelState;
using Labels = std::vector<Index>;

Labels labels_of(const BasisLayer &layer) { return {layer.labels().begin(), layer.labels().end()}; }

constexpr double kNan = std::numeric_limits<double>::quiet_NaN();

class BasisLayerSeams : public ::testing::Test {
  protected:
    void SetUp() override { begin(); }
    void TearDown() override { Seam::reset(); }

    // Basic x0, x1, x2; x3 and the slacks 4..6 nonbasic.
    void begin() {
        Seam::reset();
        layer = BasisLayer();
        const std::vector<S> seed{S::kBasic,    S::kBasic,    S::kBasic,   S::kNonbasic,
                                  S::kNonbasic, S::kNonbasic, S::kNonbasic};
        ASSERT_EQ(layer.start(t.p.view(), t.box(), seed, t.point()).event, LayerEvent::kDone);
    }
    static void force(UpdateOutcome o) {
        Seam::on_update = [o, done = false](Seam::Update &u) mutable {
            u.outcome = done ? u.outcome : o;
            done = true;
        };
    }
    static void spoil_spikes(int count) {
        Seam::on_solve = [count](Seam::Solve k, std::span<double> out) mutable {
            if (k == Seam::Solve::kSpike && count > 0) {
                --count;
                out[0] = kNan;
            }
        };
    }
    // The next `count` factorizations on `object` answer `status`.
    static void answer(Seam::Object object, int count, Seam::FactorAnswer a) {
        Seam::on_factorize =
            [=](const Seam::Request &q) mutable -> std::optional<Seam::FactorAnswer> {
            if (q.object != object || count == 0) {
                return std::nullopt;
            }
            --count;
            return a;
        };
    }
    void expect_old_basis() {
        for (Index l = 0; l < 7; ++l) {
            EXPECT_EQ(layer.state(l), l < 3 ? S::kBasic : S::kNonbasic) << l;
        }
        EXPECT_EQ(layer.violation(), "");
    }

    Scene t{Problem::from_rows({{4.0, 0.0, 1.0, 2.0}, {1.0, 0.5, 0.0, 1.0}, {0.0, 0.0, 5.0, 3.0}})};
    BasisLayer layer;
};

TEST_F(BasisLayerSeams, AnExchangeStandsWhereTheLibraryMovedOrLostItsFactors) {
    for (const UpdateOutcome o :
         {UpdateOutcome::kOk, UpdateOutcome::kUnstable, UpdateOutcome::kNonfiniteDiagonal,
          UpdateOutcome::kSingular, UpdateOutcome::kNoFactors, UpdateOutcome::kOutOfStorage}) {
        SCOPED_TRACE(static_cast<int>(o));
        begin();
        force(o);
        const LayerOutcome out = layer.exchange({0, 3}, t.point());
        EXPECT_EQ(out.event, LayerEvent::kDone);
        EXPECT_TRUE(out.committed);
        EXPECT_EQ(out.refactorized, o != UpdateOutcome::kOk);
        EXPECT_EQ(layer.state(0), S::kNonbasic);
        EXPECT_EQ(layer.state(3), S::kBasic);
        EXPECT_EQ(layer.violation(), "");
        // Only a singular update asks for the rank-revealing factorization.
        EXPECT_EQ(layer.factor().counters().rank_factorizations,
                  o == UpdateOutcome::kSingular ? 1 : 0);
        check_solve(t, layer);
    }
}

TEST_F(BasisLayerSeams, ALowPivotExchangeIsReadByTheRankFactorization) {
    LayerOutcome out = layer.exchange({0, 3, true}, t.point());
    EXPECT_EQ(out.event, LayerEvent::kDone);
    EXPECT_EQ(layer.factor().counters().rank_factorizations, 1);
    EXPECT_EQ(layer.counters().depblk_classical_ok, 1);
    EXPECT_EQ(layer.counters().depblk_classical_ok_repaired, 0);

    // It flags the entering column: the committed basis is repaired.
    begin();
    answer(Seam::Object::kRank, 1, {Seam::Status::kSingular, {{3, 0}}});
    out = layer.exchange({0, 3, true}, t.point());
    EXPECT_EQ(out.event, LayerEvent::kRepaired);
    EXPECT_TRUE(out.committed);
    EXPECT_FALSE(out.abandoned);
    EXPECT_EQ(out.repaired, (std::vector<Repaired>{{3, 0, S::kNonbasic}}));
    EXPECT_EQ(layer.state(0), S::kNonbasic);
    EXPECT_EQ(layer.state(3), S::kSuperbasic);
    EXPECT_EQ(layer.counters().depblk_classical_ok_repaired, 1);
    check_solve(t, layer);
}

TEST_F(BasisLayerSeams, FactorsLostForGoodLeaveTheOldBasis) {
    force(UpdateOutcome::kNoFactors);
    answer(Seam::Object::kWorking, kLadderEntries, {Seam::Status::kNonFinite, {}});
    LayerOutcome out = layer.exchange({0, 3}, t.point());
    EXPECT_EQ(out.event, LayerEvent::kStatus);
    EXPECT_EQ(out.reason, BasisReason::kLuNonfiniteFactors);
    EXPECT_FALSE(out.committed);
    EXPECT_FALSE(layer.factor().usable());
    EXPECT_EQ(layer.factor().ladder_entry(), 1); // the old basis's, not the last one tried
    expect_old_basis();

    begin();
    force(UpdateOutcome::kNoFactors);
    Seam::on_factorize = [](const Seam::Request &) -> std::optional<Seam::FactorAnswer> {
        throw std::bad_alloc();
    };
    EXPECT_THROW((void)layer.exchange({0, 3}, t.point()), std::bad_alloc);
    Seam::reset();
    expect_old_basis();
    EXPECT_EQ(layer.maintain(t.point()).event, LayerEvent::kDone);
    check_solve(t, layer);
}

// The basis matrix is unchanged when the labels are restored, so what was read about it holds.
TEST_F(BasisLayerSeams, AnExchangeThatFailsKeepsTheRankRecordOfTheOldBasis) {
    ASSERT_EQ(layer.read_rank(t.point()).event, LayerEvent::kDone);
    const LatchRecord record = layer.factor().latch();
    const double sigma = layer.factor().sigma_ind();
    ASSERT_TRUE(record.set);
    ASSERT_GE(record.jumin_label, 0);
    force(UpdateOutcome::kNoFactors);
    answer(Seam::Object::kWorking, kLadderEntries, {Seam::Status::kNonFinite, {}});
    ASSERT_EQ(layer.exchange({0, 3}, t.point()).event, LayerEvent::kStatus);
    Seam::reset();
    expect_old_basis();
    EXPECT_FALSE(layer.factor().usable());
    const LatchRecord kept = layer.factor().latch();
    EXPECT_TRUE(kept.set);
    EXPECT_EQ(kept.outcome, record.outcome);
    EXPECT_EQ(kept.jumin_label, record.jumin_label);
    EXPECT_EQ(kept.jumin_row, record.jumin_row);
    EXPECT_EQ(kept.theta, record.theta);
    EXPECT_EQ(layer.factor().sigma_ind(), sigma);

    // Any use of the labels factorizes them again, and a reading reuses the record.
    const BasisCounters before = layer.factor().counters();
    EXPECT_TRUE(layer.maintain(t.point()).refactorized);
    EXPECT_EQ(layer.read_rank(t.point()).event, LayerEvent::kDone);
    const BasisCounters &after = layer.factor().counters();
    EXPECT_EQ(after.working_factorizations, before.working_factorizations + 1);
    EXPECT_EQ(after.rank_factorizations, before.rank_factorizations);
    EXPECT_EQ(after.br_latch_reused, before.br_latch_reused + 1);
    check_solve(t, layer);
}

// The same for what is proved: the slack basis's bound stays until the exchange is made.
TEST_F(BasisLayerSeams, AnExchangeThatFailsKeepsTheCertifiedBoundOfTheOldBasis) {
    const std::vector<S> slacks{S::kNonbasic, S::kNonbasic, S::kNonbasic, S::kNonbasic,
                                S::kBasic,    S::kBasic,    S::kBasic};
    ASSERT_EQ(layer.start(t.p.view(), t.box(), slacks, t.point()).event, LayerEvent::kDone);
    const auto expect_slack_bound = [&] {
        const CertifiedBound &bound = layer.factor().certified_bound();
        EXPECT_EQ(bound.source, BoundSource::kSlackBasis);
        EXPECT_EQ(bound.sigma_lo, 1.0);
        EXPECT_EQ(bound.phi_hi, 3.0);
        EXPECT_EQ(layer.factor().evidence(), RankEvidence::kCertified);
    };
    expect_slack_bound();
    force(UpdateOutcome::kNoFactors);
    answer(Seam::Object::kWorking, kLadderEntries, {Seam::Status::kNonFinite, {}});
    ASSERT_EQ(layer.exchange({4, 0}, t.point()).event, LayerEvent::kStatus);
    Seam::reset();
    EXPECT_FALSE(layer.factor().usable());
    expect_slack_bound();
    ASSERT_EQ(layer.maintain(t.point()).event, LayerEvent::kDone);
    expect_slack_bound();

    ASSERT_EQ(layer.exchange({4, 0}, t.point()).event, LayerEvent::kDone);
    EXPECT_FALSE(layer.factor().certified_bound().defined());
    EXPECT_EQ(layer.factor().evidence(), RankEvidence::kIndicated);
    // A repair down to the slack basis proves it again.
    ASSERT_EQ(layer.repair_refuted(t.point()).event, LayerEvent::kRepaired);
    expect_slack_bound();
}

// And for a basis with a reading of its own, after the new basis's bound had been found.
TEST_F(BasisLayerSeams, AnExchangeThatFailsAfterItsBoundWasFoundKeepsTheOldBound) {
    layer.certify_bounds(true);
    ASSERT_EQ(layer.refactorize(t.point()).event, LayerEvent::kDone);
    const CertifiedBound old = layer.factor().certified_bound();
    ASSERT_EQ(old.source, BoundSource::kReading);
    const auto expect_old_bound = [&] {
        const CertifiedBound &now = layer.factor().certified_bound();
        EXPECT_EQ(now.source, old.source);
        EXPECT_EQ(now.reading, old.reading);
        EXPECT_EQ(now.steps, old.steps);
        EXPECT_EQ(now.sigma_lo, old.sigma_lo);
        EXPECT_EQ(now.phi_hi, old.phi_hi);
        EXPECT_EQ(now.phi_estimate, old.phi_estimate);
    };
    const Index followed = layer.factor().counters().bounds_followed;
    force(UpdateOutcome::kNoFactors);
    answer(Seam::Object::kWorking, kLadderEntries, {Seam::Status::kNonFinite, {}});
    ASSERT_EQ(layer.exchange({0, 3}, t.point()).event, LayerEvent::kStatus);
    Seam::reset();
    EXPECT_EQ(layer.factor().counters().bounds_followed, followed + 1);
    expect_old_basis();
    EXPECT_FALSE(layer.factor().usable());
    expect_old_bound();

    // Without the fault the same exchange has the bound that was found.
    ASSERT_EQ(layer.maintain(t.point()).event, LayerEvent::kDone);
    expect_old_bound();
    ASSERT_EQ(layer.exchange({0, 3}, t.point()).event, LayerEvent::kDone);
    EXPECT_EQ(layer.factor().certified_bound().source, BoundSource::kExchange);
    EXPECT_NE(layer.factor().certified_bound().sigma_lo, old.sigma_lo);
}

// The exchange stands on new factors: the bound that was found is there, and a reading follows.
TEST_F(BasisLayerSeams, TheFollowedBoundDoesNotDependOnTheUpdate) {
    BasisOptions opt;
    opt.reading_fraction = 0.0;
    opt.reading_allowance = 6; // a reading and one exchange
    for (const UpdateOutcome o : {UpdateOutcome::kUnstable, UpdateOutcome::kNonfiniteDiagonal,
                                  UpdateOutcome::kSingular, UpdateOutcome::kNoFactors}) {
        SCOPED_TRACE(static_cast<int>(o));
        layer = BasisLayer(opt);
        layer.certify_bounds(true);
        const std::vector<S> seed{S::kBasic,    S::kBasic,    S::kBasic,   S::kNonbasic,
                                  S::kNonbasic, S::kNonbasic, S::kNonbasic};
        ASSERT_EQ(layer.start(t.p.view(), t.box(), seed, t.point()).event, LayerEvent::kDone);
        ASSERT_EQ(layer.factor().certified_bound().source, BoundSource::kReading);
        force(o);
        const LayerOutcome out = layer.exchange({0, 3}, t.point());
        Seam::reset();
        ASSERT_EQ(out.event, LayerEvent::kDone);
        EXPECT_TRUE(out.refactorized);
        EXPECT_EQ(layer.factor().certified_bound().source, BoundSource::kExchange);
        EXPECT_TRUE(sigma_min_at_least(t.p.basis(layer.labels()), 3,
                                       layer.factor().certified_bound().sigma_lo));
        EXPECT_EQ(layer.factor().evidence(), RankEvidence::kCertified);
        EXPECT_EQ(layer.factor().counters().readings_unaffordable, 1);
    }
}

// An event that ends the solve after a singular update leaves the refutation and the bound beside
// each other: a caller that asks for the label is told the first.
TEST_F(BasisLayerSeams, ARefutedBasisMayKeepItsBoundButNotTheLabel) {
    layer.certify_bounds(true);
    ASSERT_EQ(layer.refactorize(t.point()).event, LayerEvent::kDone);
    force(UpdateOutcome::kSingular);
    answer(Seam::Object::kRank, 1, {Seam::Status::kOutOfStorage, {}});
    const LayerOutcome out = layer.exchange({0, 3}, t.point());
    Seam::reset();
    ASSERT_EQ(out.event, LayerEvent::kStatus);
    EXPECT_EQ(out.reason, BasisReason::kLuOutOfStorage);
    EXPECT_TRUE(out.committed);
    const CertifiedBound &b = layer.factor().certified_bound();
    ASSERT_EQ(b.source, BoundSource::kExchange);
    EXPECT_TRUE(sigma_min_at_least(t.p.basis(layer.labels()), 3, b.sigma_lo));
    EXPECT_EQ(layer.factor().evidence(), RankEvidence::kRefuted);
    EXPECT_FALSE(layer.factor().usable());
    // An accepted factorization ends the refutation.
    ASSERT_EQ(layer.maintain(t.point()).event, LayerEvent::kDone);
    EXPECT_EQ(layer.factor().evidence(), RankEvidence::kCertified);
}

TEST_F(BasisLayerSeams, ARankReadingWithoutStorageEndsTheSolve) {
    answer(Seam::Object::kRank, 1, {Seam::Status::kOutOfStorage, {}});
    const LayerOutcome out = layer.read_rank(t.point());
    EXPECT_EQ(out.event, LayerEvent::kStatus);
    EXPECT_EQ(out.reason, BasisReason::kLuOutOfStorage);
    EXPECT_FALSE(layer.factor().usable());
    expect_old_basis();
}

// Every way an exchange ends the solve with the old basis: if the step moved the entering variable
// off its bound, the exit labels say so, and nothing else changes.
TEST_F(BasisLayerSeams, AStatusInsideAnExchangeKeepsTheMoveOfTheEnteringLabel) {
    struct Exit {
        const char *name;
        bool updated; // on factors with an update
        std::function<void()> arm;
        BasisReason reason;
    };
    const auto out_of_storage = [](int count) {
        answer(Seam::Object::kWorking, count, {Seam::Status::kOutOfStorage, {}});
    };
    std::vector<Exit> exits{
        {"spike, fresh factors", false, [] { spoil_spikes(1); }, BasisReason::kNonfiniteSolve},
        {"spike, twice", true, [] { spoil_spikes(2); }, BasisReason::kNonfiniteSolve},
        {"old basis cannot be refactorized", true,
         [&] {
             spoil_spikes(1);
             out_of_storage(1);
         },
         BasisReason::kLuOutOfStorage},
        {"library error", false, [] { force(UpdateOutcome::kInternalError); },
         BasisReason::kLuInternalError},
        {"library misuse", false, [] { force(UpdateOutcome::kContractViolation); },
         BasisReason::kLuContractViolation},
        {"factors lost, new basis overflows", false,
         [] {
             force(UpdateOutcome::kNoFactors);
             answer(Seam::Object::kWorking, kLadderEntries, {Seam::Status::kNonFinite, {}});
         },
         BasisReason::kLuNonfiniteFactors},
        {"factors lost, out of storage", false,
         [&] {
             force(UpdateOutcome::kOutOfStorage);
             out_of_storage(1);
         },
         BasisReason::kLuOutOfStorage},
    };
#ifdef NDEBUG // a Debug build stops at the library's refusal
    exits.push_back({"refused spike", false, [] { force(UpdateOutcome::kRejectedSpike); },
                     BasisReason::kLuNonfiniteSpike});
#endif
    for (const Exit &exit : exits) {
        for (const S entering_state : {S::kNonbasic, S::kSuperbasic}) {
            for (const bool moved : {false, true}) {
                SCOPED_TRACE(testing::Message()
                             << exit.name << ", moved " << moved << ", superbasic "
                             << (entering_state == S::kSuperbasic));
                begin();
                Index leaving = 0;
                Index entering = 3;
                if (exit.updated) {
                    ASSERT_EQ(layer.exchange({0, 3}, t.point()).event, LayerEvent::kDone);
                    std::swap(leaving, entering);
                }
                if (entering_state == S::kSuperbasic) {
                    ASSERT_TRUE(layer.to_superbasic(entering));
                }
                const Index superbasics = layer.superbasics();
                Labels basis = labels_of(layer);
                std::sort(basis.begin(), basis.end());
                exit.arm();
                const LayerOutcome out =
                    layer.exchange({leaving, entering, false, moved}, t.point());
                Seam::reset();
                ASSERT_EQ(out.event, LayerEvent::kStatus);
                EXPECT_EQ(out.reason, exit.reason);
                EXPECT_FALSE(out.committed);
                EXPECT_FALSE(out.abandoned);
                const bool relabelled = moved && entering_state == S::kNonbasic;
                EXPECT_EQ(out.relabelled, relabelled);
                EXPECT_EQ(layer.state(entering), relabelled ? S::kSuperbasic : entering_state);
                EXPECT_EQ(layer.state(leaving), S::kBasic);
                EXPECT_EQ(layer.superbasics(), superbasics + (relabelled ? 1 : 0));
                EXPECT_EQ(layer.counters().abandoned_to_superbasic, relabelled ? 1 : 0);
                Labels now = labels_of(layer);
                std::sort(now.begin(), now.end());
                EXPECT_EQ(now, basis);
                EXPECT_EQ(layer.violation(), "");
                ASSERT_NE(layer.maintain(t.point()).event, LayerEvent::kStatus);
                check_solve(t, layer);
            }
        }
    }

    // The same when memory runs out: the caller has no outcome, but the labels are right.
    begin();
    force(UpdateOutcome::kNoFactors);
    Seam::on_factorize = [](const Seam::Request &) -> std::optional<Seam::FactorAnswer> {
        throw std::bad_alloc();
    };
    EXPECT_THROW((void)layer.exchange({0, 3, false, true}, t.point()), std::bad_alloc);
    EXPECT_EQ(layer.state(0), S::kBasic);
    EXPECT_EQ(layer.state(3), S::kSuperbasic);
    EXPECT_EQ(layer.violation(), "");
}

TEST_F(BasisLayerSeams, ASpikeThatOverflowsOnUpdatedFactorsIsTriedOnceMore) {
    ASSERT_EQ(layer.exchange({0, 3}, t.point()).event, LayerEvent::kDone);
    ASSERT_EQ(layer.factor().updates(), 1);
    spoil_spikes(1);
    const LayerOutcome out = layer.exchange({3, 0}, t.point());
    EXPECT_EQ(out.event, LayerEvent::kDone);
    EXPECT_TRUE(out.committed);
    EXPECT_TRUE(out.refactorized);
    EXPECT_EQ(layer.factor().updates(), 1);
    expect_old_basis();
}

TEST_F(BasisLayerSeams, ASpikeThatOverflowsOnFreshFactorsEndsOrAbandons) {
    spoil_spikes(1);
    LayerOutcome out = layer.exchange({0, 3}, t.point());
    EXPECT_EQ(out.event, LayerEvent::kStatus);
    EXPECT_EQ(out.reason, BasisReason::kNonfiniteSolve);
    EXPECT_FALSE(out.committed);
    expect_old_basis();

    for (const bool moved : {false, true}) {
        begin();
        spoil_spikes(1);
        answer(Seam::Object::kRank, 1, {Seam::Status::kSingular, {{1, 1}}});
        out = layer.exchange({0, 3, false, moved}, t.point());
        EXPECT_EQ(out.event, LayerEvent::kRepaired);
        EXPECT_TRUE(out.abandoned);
        EXPECT_FALSE(out.committed);
        EXPECT_EQ(out.relabelled, moved);
        EXPECT_EQ(layer.state(0), S::kBasic);
        EXPECT_EQ(layer.state(1), S::kSuperbasic);
        EXPECT_EQ(layer.state(3), moved ? S::kSuperbasic : S::kNonbasic);
        EXPECT_EQ(layer.counters().exchange_abandoned, 1);
        check_solve(t, layer);
    }
}

TEST_F(BasisLayerSeams, AnAbandonedEnteringSlackIsSuperbasicBeforeTheRepairInsertsIt) {
    spoil_spikes(1);
    answer(Seam::Object::kRank, 1, {Seam::Status::kSingular, {{1, 1}}});
    const LayerOutcome out = layer.exchange({0, 5, false, true}, t.point());
    ASSERT_EQ(out.event, LayerEvent::kRepaired);
    EXPECT_TRUE(out.relabelled);
    EXPECT_EQ(out.repaired, (std::vector<Repaired>{{1, 1, S::kSuperbasic}}));
    EXPECT_EQ(layer.state(5), S::kBasic);
    EXPECT_EQ(layer.superbasics(), 1); // x1 took the slack's place
    EXPECT_EQ(layer.counters().repair_slack_from_s, 1);
    EXPECT_EQ(layer.counters().abandoned_to_superbasic, 1);
    check_solve(t, layer);
}

TEST_F(BasisLayerSeams, ARepairRaisesItsToleranceAndEndsWithTheSlackBasis) {
    std::vector<double> theta;
    Index next = 0;
    Seam::on_factorize = [&](const Seam::Request &q) -> std::optional<Seam::FactorAnswer> {
        if (q.object != Seam::Object::kRank) {
            return std::nullopt;
        }
        theta.push_back(q.singularity_tolerance);
        // Flag one more column in every round, the last round's included.
        const Index column = next++;
        return column < 3
                   ? std::optional(Seam::FactorAnswer{Seam::Status::kSingular, {{column, column}}})
                   : std::nullopt;
    };
    const LayerOutcome out = layer.repair_refuted(t.point());
    ASSERT_EQ(out.event, LayerEvent::kRepaired);
    EXPECT_EQ(out.repaired.size(), 3u);
    EXPECT_EQ(theta, (std::vector<double>{3.7e-11, 3.7e-11, 1e-8, 1e-5}));
    EXPECT_EQ(layer.counters().repair_all_slack, 0);
    EXPECT_EQ(layer.counters().repair_readings, 3);
    EXPECT_EQ(layer.superbasics(), 3);
    check_solve(t, layer);

    // The raised tolerance ends with the repair.
    theta.clear();
    ASSERT_EQ(layer.exchange({4, 0, true}, t.point()).event, LayerEvent::kDone);
    EXPECT_EQ(theta, (std::vector<double>{3.7e-11}));
}

TEST_F(BasisLayerSeams, ARepairNoRoundEndsTakesAllSlacks) {
    // Four structurals and four rows: a flag in each of the three rounds after the first.
    Scene big(Problem::from_rows({{2.0, 0.0, 0.0, 0.0, 0.0},
                                  {0.0, 3.0, 0.0, 0.0, 0.0},
                                  {0.0, 0.0, 4.0, 0.0, 0.0},
                                  {0.0, 0.0, 0.0, 5.0, 0.0},
                                  {0.0, 0.0, 0.0, 0.0, 6.0}}));
    std::vector<S> seed(10, S::kNonbasic);
    for (std::size_t j = 0; j < 5; ++j) {
        seed[j] = S::kBasic;
    }
    BasisLayer all;
    ASSERT_EQ(all.start(big.p.view(), big.box(), seed, big.point()).event, LayerEvent::kDone);
    Index next = 0;
    Seam::on_factorize = [&](const Seam::Request &q) -> std::optional<Seam::FactorAnswer> {
        if (q.object != Seam::Object::kRank) {
            return std::nullopt;
        }
        const Index column = next++;
        return Seam::FactorAnswer{Seam::Status::kSingular, {{column, column}}};
    };
    const LayerOutcome out = all.repair_refuted(big.point());
    ASSERT_EQ(out.event, LayerEvent::kRepaired);
    EXPECT_EQ(next, 4);
    EXPECT_EQ(all.counters().repair_all_slack, 1);
    EXPECT_EQ(all.superbasics(), 5);
    EXPECT_EQ(out.repaired.size(), 5u);
    for (Index i = 0; i < 5; ++i) {
        EXPECT_EQ(all.state(big.p.slack(i)), S::kBasic);
    }
    EXPECT_EQ(all.factor().sigma_ind(), 1.0);
    EXPECT_EQ(all.factor().certified_bound().source, BoundSource::kSlackBasis);
    EXPECT_EQ(all.violation(), "");
    check_solve(big, all);

    // Its basics have grown by 6e7 since the last reading: the slack basis is not read for that.
    // Over the caller's limit it ends the solve, without usable factors.
    big.x.assign(5, 1e7);
    for (const Index limit : {Index{5}, Index{4}}) {
        next = 0;
        ASSERT_EQ(all.start(big.p.view(), big.box(), seed, big.point()).event, LayerEvent::kDone);
        const LayerOutcome end = all.repair_refuted(big.point(), limit);
        EXPECT_EQ(next, 4);
        EXPECT_EQ(end.event, limit == 5 ? LayerEvent::kRepaired : LayerEvent::kStatus);
        EXPECT_EQ(end.reason, limit == 5 ? BasisReason::kNone : BasisReason::kRepairNsCap);
        EXPECT_EQ(all.factor().usable(), limit == 5);
        EXPECT_EQ(all.factor().reference_x(), 6e7);
        EXPECT_EQ(all.violation(), "");
    }
}

TEST_F(BasisLayerSeams, ARefutedBasisUsesTheReadingItHas) {
    BasisOptions opt;
    opt.tol.condition = 1.0; // the first factorization is read
    layer = BasisLayer(opt);
    const std::vector<S> seed{S::kBasic,    S::kBasic,    S::kBasic,   S::kNonbasic,
                              S::kNonbasic, S::kNonbasic, S::kNonbasic};
    ASSERT_EQ(layer.start(t.p.view(), t.box(), seed, t.point()).event, LayerEvent::kDone);
    ASSERT_TRUE(layer.factor().latch().set);
    const LatchRecord record = layer.factor().latch();
    const Index reused = layer.factor().counters().br_latch_reused;
    const LayerOutcome out = layer.repair_refuted(t.point());
    ASSERT_EQ(out.event, LayerEvent::kRepaired);
    EXPECT_EQ(out.repaired,
              (std::vector<Repaired>{{record.jumin_label, record.jumin_row, S::kNonbasic}}));
    EXPECT_GE(layer.factor().counters().br_latch_reused, reused + 1);
    // One rank-revealing factorization in all: that of the repaired basis.
    EXPECT_EQ(layer.factor().counters().rank_factorizations, 2);
}

TEST_F(BasisLayerSeams, AStatusInsideARepairLeavesNoFactorsAndTheEventsLabels) {
    Index calls = 0;
    Seam::on_factorize = [&](const Seam::Request &q) -> std::optional<Seam::FactorAnswer> {
        if (q.object != Seam::Object::kRank) {
            return std::nullopt;
        }
        ++calls;
        return calls < 3 ? Seam::FactorAnswer{Seam::Status::kSingular, {{calls - 1, calls - 1}}}
                         : Seam::FactorAnswer{Seam::Status::kOutOfStorage, {}};
    };
    const LayerOutcome out = layer.repair_refuted(t.point());
    EXPECT_EQ(out.event, LayerEvent::kStatus);
    EXPECT_EQ(out.reason, BasisReason::kLuOutOfStorage);
    EXPECT_FALSE(layer.factor().usable());
    EXPECT_EQ(layer.state(0), S::kSuperbasic);
    EXPECT_EQ(layer.state(1), S::kSuperbasic);
    EXPECT_EQ(layer.state(2), S::kBasic);
    EXPECT_EQ(layer.violation(), "");
    Seam::reset();
    // The labels can be factorized: the next use starts from them.
    ASSERT_EQ(layer.maintain(t.point()).event, LayerEvent::kDone);
    check_solve(t, layer);
}

TEST_F(BasisLayerSeams, AnOverflowingRecomputationInARepairRemovesTheSmallestDiagonal) {
    answer(Seam::Object::kRank, 1, {Seam::Status::kSingular, {{0, 0}}});
    Seam::on_solve = [done = false](Seam::Solve k, std::span<double> out) mutable {
        if (k == Seam::Solve::kForward && !done) {
            out[0] = kNan;
            done = true;
        }
    };
    const LayerOutcome out = layer.repair_refuted(t.point());
    ASSERT_EQ(out.event, LayerEvent::kRepaired);
    EXPECT_EQ(out.repaired.size(), 2u);
    EXPECT_EQ(layer.factor().counters().repair_nonfinite_removed, 1);
    EXPECT_EQ(layer.factor().counters().ladder_steps, 0);
    EXPECT_EQ(layer.counters().repair_readings, 2);
    check_solve(t, layer);
}

// The columns and rows that a factorization names are checked before one of them is exchanged.
// Basic are x1, x2 and the slack 4 of row 0.
TEST_F(BasisLayerSeams, ANameThatDoesNotFitTheBasisIsRefused) {
    struct Case {
        const char *name;
        std::vector<Removal> flags;
    };
    const std::vector<Case> cases{
        {"no column", {{-1, 1}}},
        {"a column beyond the last label", {{7, 1}}},
        {"a slack", {{4, 1}}},
        {"a nonbasic column", {{0, 1}}},
        {"no row", {{1, -1}}},
        {"a row beyond the last", {{1, 3}}},
        {"a row with a basic slack", {{1, 0}}},
        {"a column twice", {{1, 1}, {1, 2}}},
        {"a row twice", {{1, 1}, {2, 1}}},
        {"wrong after a right one", {{1, 1}, {0, 2}}},
    };
    for (const Case &c : cases) {
        SCOPED_TRACE(c.name);
        begin();
        ASSERT_EQ(layer.exchange({0, 4}, t.point()).event, LayerEvent::kDone);
        const Labels before = labels_of(layer);
        answer(Seam::Object::kRank, 1, {Seam::Status::kSingular, c.flags});
#ifdef NDEBUG
        const LayerOutcome out = layer.repair_refuted(t.point());
        EXPECT_EQ(out.event, LayerEvent::kStatus);
        EXPECT_EQ(out.reason, BasisReason::kLuContractViolation);
        EXPECT_TRUE(out.repaired.empty());
        EXPECT_EQ(layer.factor().counters().lu_contract_violation, 1);
        EXPECT_FALSE(layer.factor().usable());
        EXPECT_EQ(labels_of(layer), before);
        EXPECT_EQ(layer.superbasics(), 0);
        EXPECT_EQ(layer.violation(), "");
#else
        EXPECT_DEATH((void)layer.repair_refuted(t.point()), "partition");
#endif
    }
}

#ifdef NDEBUG // a Debug build stops there
TEST_F(BasisLayerSeams, AWrongNameInALaterRoundKeepsTheEarlierRepairs) {
    int round = 0;
    Seam::on_factorize = [&](const Seam::Request &q) -> std::optional<Seam::FactorAnswer> {
        if (q.object != Seam::Object::kRank) {
            return std::nullopt;
        }
        ++round;
        return Seam::FactorAnswer{Seam::Status::kSingular, {{0, round - 1}}}; // x0 each time
    };
    const LayerOutcome out = layer.repair_refuted(t.point());
    EXPECT_EQ(round, 2);
    EXPECT_EQ(out.event, LayerEvent::kStatus);
    EXPECT_EQ(out.reason, BasisReason::kLuContractViolation);
    ASSERT_EQ(out.repaired.size(), 1u);
    EXPECT_EQ(layer.state(0), S::kSuperbasic);
    EXPECT_EQ(layer.state(4), S::kBasic);
    EXPECT_EQ(layer.repair_removals(0), 1);
    EXPECT_EQ(layer.violation(), "");
}
#endif

TEST_F(BasisLayerSeams, ARepairThatFollowsAnExhaustedLadderIsCounted) {
    // No entry is stable on the first basis, every one is after a column has gone.
    Index working = 0;
    Seam::on_factorize = [&](const Seam::Request &q) -> std::optional<Seam::FactorAnswer> {
        if (q.object != Seam::Object::kWorking || working++ >= kLadderEntries) {
            return std::nullopt;
        }
        return Seam::FactorAnswer{Seam::Status::kNonFinite, {}};
    };
    force(UpdateOutcome::kSingular);
    const LayerOutcome out = layer.exchange({0, 3}, t.point());
    ASSERT_EQ(out.event, LayerEvent::kRepaired);
    EXPECT_EQ(out.repaired.size(), 1u);
    EXPECT_EQ(layer.factor().counters().repair_ladder_exhausted, 1);
    EXPECT_EQ(layer.counters().repair_ladder_exhausted_then_accepted, 1);
    check_solve(t, layer);
}

TEST_F(BasisLayerSeams, AnExchangeIsAbandonedWhenTheOldBasisTurnsOutSingular) {
    ASSERT_EQ(layer.exchange({0, 3}, t.point()).event, LayerEvent::kDone);
    ASSERT_EQ(layer.factor().updates(), 1);
    spoil_spikes(1);
    answer(Seam::Object::kWorking, 1, {Seam::Status::kSingular, {{1, 1}}});
    const std::vector<double> x = t.x;
    const LayerOutcome out = layer.exchange({1, 0, false, true}, t.point());
    ASSERT_EQ(out.event, LayerEvent::kRepaired);
    EXPECT_TRUE(out.abandoned);
    EXPECT_FALSE(out.committed);
    EXPECT_TRUE(out.relabelled);
    EXPECT_EQ(layer.state(0), S::kSuperbasic);
    EXPECT_EQ(layer.state(1), S::kSuperbasic); // removed: it is not the exchange's leaving label
    EXPECT_EQ(layer.repair_removals(1), 1);
    EXPECT_EQ(layer.counters().exchange_abandoned, 1);
    EXPECT_EQ(t.x, x);
    check_solve(t, layer);
}

TEST_F(BasisLayerSeams, ASolveThatMustRefactorizeReadsThePoint) {
    ASSERT_EQ(layer.exchange({0, 3}, t.point()).event, LayerEvent::kDone);
    t.x[0] = std::numeric_limits<double>::infinity();
    Seam::on_solve = [](Seam::Solve, std::span<double> out) { out[0] = kNan; };
    std::vector<double> y(3);
    const LayerOutcome out = layer.solve(t.point(), std::vector<double>{1.0, 1.0, 1.0}, y);
    EXPECT_EQ(out.event, LayerEvent::kStatus);
    EXPECT_EQ(out.reason, BasisReason::kNonfiniteSolve);
    EXPECT_EQ(layer.factor().counters().working_factorizations, 1); // it ended before one
    EXPECT_FALSE(layer.factor().usable());
}

// Random exchanges with random answers of the library: whatever it says, the partition stays
// consistent, a call ends within its stated number of factorizations, and a label is removed at
// most twice.
TEST_F(BasisLayerSeams, EveryReactionIsBounded) {
    hven::basis_test::Draw draw(77);
    Index calls = 0;
    Index statuses = 0;
    Index events = 0;
    Index largest_event = 0;
    for (int trial = 0; trial < 60; ++trial) {
        Seam::reset();
        const Index m = 3 + draw.below(6);
        const Index n = m + draw.below(5);
        Scene s(hven::basis_test::random_problem(draw, m, n, 50));
        for (Index l = 0; l < n + m; ++l) {
            if (draw.below(8) == 0) {
                s.fix(l, 0.0);
            }
        }
        BasisOptions opt;
        opt.max_updates = 5;
        BasisLayer one(opt);
        std::vector<S> seed(static_cast<std::size_t>(n + m), S::kNonbasic);
        for (Index i = 0; i < m; ++i) {
            seed[static_cast<std::size_t>(n + i)] = S::kBasic;
        }
        ASSERT_EQ(one.start(s.p.view(), s.box(), seed, s.point()).event, LayerEvent::kDone);
        Index events_at_start = one.counters().repair_events;

        const auto basic_structurals = [&] {
            Labels out;
            for (const Index l : one.factor().labels()) {
                if (l < n) {
                    out.push_back(l);
                }
            }
            return out;
        };
        const auto inject = [&](bool hopeless) {
            Seam::on_factorize =
                [&, hopeless](const Seam::Request &q) -> std::optional<Seam::FactorAnswer> {
                const Labels candidates = basic_structurals();
                // No entry of any ladder is any good while a structural is basic.
                if (hopeless && q.object == Seam::Object::kWorking && !candidates.empty()) {
                    return Seam::FactorAnswer{Seam::Status::kNonFinite, {}};
                }
                const Index roll = draw.below(100);
                if (candidates.empty() || roll >= 30) {
                    return std::nullopt;
                }
                if (roll >= 12) {
                    return Seam::FactorAnswer{Seam::Status::kNonFinite, {}};
                }
                if (roll == 0) {
                    return Seam::FactorAnswer{Seam::Status::kOutOfStorage, {}};
                }
                const Index pick = draw.below(static_cast<Index>(candidates.size()));
                Index row = 0;
                while (one.factor().position(n + row) >= 0) {
                    ++row;
                }
                return Seam::FactorAnswer{Seam::Status::kSingular,
                                          {{candidates[static_cast<std::size_t>(pick)], row}}};
            };
            Seam::on_solve = [&](Seam::Solve, std::span<double> out) {
                const Index roll = draw.below(100);
                if (!basic_structurals().empty() && roll < 5) {
                    out[0] = roll < 2 ? kNan : out[0] + 1e-2;
                }
            };
            Seam::on_update = [&](Seam::Update &u) {
                constexpr std::array<UpdateOutcome, 4> kOutcomes{
                    UpdateOutcome::kUnstable, UpdateOutcome::kSingular, UpdateOutcome::kNoFactors,
                    UpdateOutcome::kOutOfStorage};
                const Index roll = draw.below(20);
                if (roll < 4) {
                    u.outcome = kOutcomes[static_cast<std::size_t>(roll)];
                }
            };
        };
        const auto made = [&] {
            const BasisCounters &c = one.factor().counters();
            return c.working_factorizations + c.rank_factorizations;
        };
        for (int step = 0; step < 60; ++step) {
            SCOPED_TRACE(testing::Message() << "trial " << trial << " step " << step);
            const Index kind = draw.below(4);
            const Index entering = draw.below(n + m);
            const Index at = draw.below(m);
            const Index leaving = one.labels()[static_cast<std::size_t>(at)];
            const Index before = made();
            const Index repair_before = one.counters().repair_factorizations;
            const Index events_before = one.counters().repair_events;
            inject(draw.below(6) == 0);
            LayerOutcome out = one.maintain(s.point());
            Index calls_made = 1;
            if (out.event == LayerEvent::kDone) {
                std::vector<double> d(static_cast<std::size_t>(m), 0.0);
                std::vector<double> column = s.p.basis(Labels{entering});
                column.resize(static_cast<std::size_t>(m));
                out = one.solve(s.point(), column, d);
                ++calls_made;
                const S state = one.state(entering);
                if (out.event == LayerEvent::kDone && !one.factor().refactorization_due() &&
                    (state == S::kNonbasic || state == S::kSuperbasic) && !s.fixed(entering) &&
                    one.entry_allowed(entering) && one.state(leaving) == S::kBasic) {
                    out = one.exchange({leaving, entering, kind == 0, kind == 1}, s.point());
                    ++calls_made;
                }
            }
            Seam::reset();
            calls += calls_made;
            ASSERT_EQ(one.violation(), "");
            const Index repair = one.counters().repair_factorizations - repair_before;
            const Index new_events = one.counters().repair_events - events_before;
            largest_event = std::max(largest_event, repair);
            events += new_events;
            // Per event: three readings of 1 + 21 factorizations and the slack basis; the reading
            // before the first removal belongs to the call.
            EXPECT_LE(new_events, 1);
            EXPECT_LE(repair, 3 * 22 + 1);
            EXPECT_LE(made() - before - repair, calls_made * 2 * 22);
            EXPECT_LE(one.counters().repair_events - events_at_start, 2 * n);
            for (Index l = 0; l < n; ++l) {
                EXPECT_LE(one.repair_removals(l), 2);
            }
            if (out.event == LayerEvent::kStatus) {
                ++statuses;
                events_at_start = one.counters().repair_events;
                ASSERT_NE(one.start(s.p.view(), s.box(), seed, s.point()).event,
                          LayerEvent::kStatus);
            } else {
                check_solve(s, one);
            }
        }
    }
    EXPECT_GT(calls, 5000);
    EXPECT_GT(statuses, 20);
    EXPECT_GT(events, 200);
    EXPECT_GT(largest_event, 60); // three full ladders
}

TEST_F(BasisLayerSeams, AStartThatCannotReadItsShortBasisEnds) {
    const std::vector<S> seed{S::kBasic,    S::kNonbasic, S::kNonbasic, S::kNonbasic,
                              S::kNonbasic, S::kNonbasic, S::kNonbasic};
    Seam::on_select = [] { return std::optional(Seam::Status::kNonFinite); };
    BasisLayer fresh;
    LayerOutcome out = fresh.start(t.p.view(), t.box(), seed, t.point());
    EXPECT_EQ(out.event, LayerEvent::kStatus);
    EXPECT_EQ(out.reason, BasisReason::kRepairNoEvidence);
    Seam::on_select = [] { return std::optional(Seam::Status::kOutOfStorage); };
    out = fresh.start(t.p.view(), t.box(), seed, t.point());
    EXPECT_EQ(out.reason, BasisReason::kLuOutOfStorage);
    EXPECT_EQ(fresh.factor().counters().lu_out_of_storage, 1);
}

// The selection of a short basis names each row and column once, but gives a slack up, or a place
// to a slack that is basic already.
TEST_F(BasisLayerSeams, AShortBasisIsNotCompletedAgainstItsOwnLabels) {
    // Basic: the slack 4 of the first row and x0, columns 0 and 1 of the selection.
    const std::vector<S> seed{S::kBasic, S::kNonbasic, S::kNonbasic, S::kNonbasic,
                              S::kBasic, S::kNonbasic, S::kNonbasic};
    const auto place = [](std::vector<Index> &order, Index what) {
        return std::find(order.begin(), order.end(), what);
    };
    struct Case {
        const char *name;
        std::function<void(Seam::Positions &)> make;
    };
    const std::vector<Case> cases{
        {"the slack is given up",
         [&](Seam::Positions &at) {
             at.flagged = {static_cast<Index>(place(at.column, 0) - at.column.begin())};
         }},
        {"a column gives its place to the basic slack",
         [&](Seam::Positions &at) {
             const auto k = place(at.column, 1) - at.column.begin();
             std::iter_swap(at.row.begin() + k, place(at.row, 0));
             at.flagged = {static_cast<Index>(k)};
         }},
        {"the row without a pivot is the one of the basic slack",
         [&](Seam::Positions &at) { std::iter_swap(at.row.end() - 1, place(at.row, 0)); }},
    };
    for (const Case &c : cases) {
        SCOPED_TRACE(c.name);
        Seam::reset();
        Seam::on_positions = [&](Seam::Positions &at) {
            if (at.object == Seam::Object::kRank) {
                c.make(at);
            }
        };
        BasisLayer fresh;
#ifdef NDEBUG
        const LayerOutcome out = fresh.start(t.p.view(), t.box(), seed, t.point());
        EXPECT_EQ(out.event, LayerEvent::kStatus);
        EXPECT_EQ(out.reason, BasisReason::kLuContractViolation);
        EXPECT_TRUE(out.repaired.empty());
        EXPECT_EQ(fresh.factor().counters().lu_contract_violation, 1);
        EXPECT_EQ(fresh.counters().repair_events, 0);
        EXPECT_EQ(fresh.counters().seed_completed, 0);
        EXPECT_EQ(labels_of(fresh), (Labels{4, 5, 6}));
        EXPECT_EQ(fresh.state(0), S::kSuperbasic);
        EXPECT_EQ(fresh.violation(), "");
#else
        EXPECT_DEATH((void)fresh.start(t.p.view(), t.box(), seed, t.point()), "partition");
#endif
    }
}

// A position out of range ends a start and a re-basis before anything is written with it.
TEST_F(BasisLayerSeams, AWrongPositionEndsAStartAndARebasis) {
    const auto wrong = [](Seam::Positions &at) {
        if (at.object == Seam::Object::kRank) {
            at.row.front() = 1 << 20;
        }
    };
    const std::vector<S> shorter{S::kBasic,    S::kNonbasic, S::kNonbasic, S::kNonbasic,
                                 S::kNonbasic, S::kNonbasic, S::kNonbasic};
    Seam::on_positions = wrong;
    BasisLayer fresh;
    Scene near(Problem::from_rows({{1.0, 1.0, 0.0}, {1.0, 1.0 + 0x1p-20, 1.0}}));
    const std::vector<S> seed{S::kBasic, S::kBasic, S::kSuperbasic, S::kNonbasic, S::kNonbasic};
#ifdef NDEBUG
    LayerOutcome out = fresh.start(t.p.view(), t.box(), shorter, t.point());
    EXPECT_EQ(out.event, LayerEvent::kStatus);
    EXPECT_EQ(out.reason, BasisReason::kLuContractViolation);
    EXPECT_EQ(labels_of(fresh), (Labels{4, 5, 6}));
    EXPECT_EQ(fresh.violation(), "");

    Seam::reset();
    start_with_a_repair(layer);
    Seam::on_positions = wrong;
    out = layer.start(near.p.view(), near.box(), seed, near.point());
    EXPECT_EQ(out.event, LayerEvent::kStatus);
    EXPECT_EQ(out.reason, BasisReason::kLuContractViolation);
    EXPECT_FALSE(out.rebased);
    EXPECT_EQ(labels_of(layer), (Labels{0, 1}));
    EXPECT_EQ(layer.factor().counters().lu_contract_violation, 1);
    EXPECT_EQ(layer.violation(), "");
#else
    EXPECT_DEATH((void)fresh.start(t.p.view(), t.box(), shorter, t.point()), "contract");
    Seam::reset();
    start_with_a_repair(layer);
    Seam::on_positions = wrong;
    EXPECT_DEATH((void)layer.start(near.p.view(), near.box(), seed, near.point()), "contract");
#endif
}

TEST_F(BasisLayerSeams, ARebasisThatCannotBeReadKeepsTheBasisOrEnds) {
    Scene near(Problem::from_rows({{1.0, 1.0, 0.0}, {1.0, 1.0 + 0x1p-20, 1.0}}));
    const std::vector<S> seed{S::kBasic, S::kBasic, S::kSuperbasic, S::kNonbasic, S::kNonbasic};
    start_with_a_repair(layer);
    Index selections = 0;
    Seam::on_select = [&] {
        ++selections;
        return std::optional(Seam::Status::kNonFinite);
    };
    for (int k = 0; k < 2; ++k) { // the reading of the kept basis is recorded: asked once
        const LayerOutcome out = layer.start(near.p.view(), near.box(), seed, near.point());
        EXPECT_EQ(out.event, LayerEvent::kDone);
        EXPECT_FALSE(out.rebased);
        EXPECT_EQ(selections, 1);
    }
    EXPECT_EQ(layer.factor().counters().br_nonfinite, 1);
    check_solve(near, layer);

    Seam::reset();
    start_with_a_repair(layer);
    Seam::on_select = [] { return std::optional(Seam::Status::kOutOfStorage); };
    const LayerOutcome out = layer.start(near.p.view(), near.box(), seed, near.point());
    EXPECT_EQ(out.event, LayerEvent::kStatus);
    EXPECT_EQ(out.reason, BasisReason::kLuOutOfStorage);
    EXPECT_EQ(layer.factor().counters().lu_out_of_storage, 1);
}

// ---- a re-basis that is given up ---------------------------------------------------------------

class BasisLayerRebasisSeams : public ::testing::Test {
  protected:
    void SetUp() override { layer = fresh(); }
    void TearDown() override { Seam::reset(); }

    // Every accepted basis is read once, so there is a rank record to come back to.
    static BasisLayer fresh() {
        Seam::reset();
        BasisOptions opt;
        opt.tol.condition = 1.0;
        return BasisLayer(opt);
    }
    using Answer = std::optional<Seam::FactorAnswer>;
    static Answer refuse(Seam::Status status) { return Seam::FactorAnswer{status, {}}; }
    // `answer` answers the n-th working factorization from here on (n = 1, 2, ...). The
    // conditioning estimate made on the spoiled-th one comes out far too small.
    void script(std::function<Answer(const Seam::Request &, Index)> answer, Index spoiled = 0) {
        working = 0;
        Seam::on_factorize = [this, answer = std::move(answer)](const Seam::Request &q) -> Answer {
            if (q.object != Seam::Object::kWorking) {
                return std::nullopt;
            }
            forward = 0;
            return answer(q, ++working);
        };
        Seam::on_solve = [this, spoiled](Seam::Solve k, std::span<double> out) {
            // The first forward solve is the recomputation of the basics.
            if (k == Seam::Solve::kForward && ++forward > 1 && working == spoiled) {
                out[0] += 1e12;
            }
        };
    }
    LayerOutcome start(BasisLayer &l) { return l.start(t.p.view(), t.box(), seed, t.point()); }

    // Basic x0 and x1 are nearly parallel; superbasic x2 repairs that.
    Scene t{Problem::from_rows({{1.0, 1.0, 0.0}, {1.0, 1.0 + 0x1p-20, 4.0}})};
    std::vector<S> seed{S::kBasic, S::kBasic, S::kSuperbasic, S::kNonbasic, S::kNonbasic};
    BasisLayer layer;
    Index working = 0;
    Index forward = 0;
};

TEST_F(BasisLayerRebasisSeams, AReadingThatIsNotFiniteAsksForNothing) {
    for (const double bad :
         {std::numeric_limits<double>::infinity(), std::numeric_limits<double>::quiet_NaN()}) {
        SCOPED_TRACE(bad);
        layer = fresh();
        start_with_a_repair(layer);
        const double record = layer.condition_record().value();
        Seam::on_condition = [&](double &kappa) { kappa = bad; };
        const LayerOutcome out = start(layer);
        ASSERT_EQ(out.event, LayerEvent::kDone);
        EXPECT_FALSE(out.rebased);
        EXPECT_EQ(layer.counters().rebases + layer.counters().rebases_rejected, 0);
        EXPECT_EQ(layer.condition_record(), 0.9 * record); // no re-basis was asked for
        // Without a record, nothing is recorded.
        layer = fresh();
        Seam::on_condition = [&](double &kappa) { kappa = bad; };
        ASSERT_EQ(start(layer).event, LayerEvent::kDone);
        EXPECT_FALSE(layer.condition_record().has_value());
    }
}

TEST_F(BasisLayerRebasisSeams, AnAcceptedBasisWithoutAReadingDropsTheRecord) {
    for (const double bad :
         {std::numeric_limits<double>::infinity(), std::numeric_limits<double>::quiet_NaN()}) {
        SCOPED_TRACE(bad);
        layer = fresh();
        start_with_a_repair(layer);
        script([](const Seam::Request &, Index) { return std::nullopt; });
        // The second factorization is the new basis's.
        Seam::on_condition = [&](double &kappa) { kappa = working >= 2 ? bad : kappa; };
        const LayerOutcome out = start(layer);
        Seam::reset();
        ASSERT_EQ(out.event, LayerEvent::kDone);
        ASSERT_TRUE(out.rebased);
        EXPECT_FALSE(layer.condition_record().has_value());
        // The next start with a finite reading records it and asks for nothing.
        EXPECT_FALSE(start(layer).rebased);
        double kappa = 0.0;
        ASSERT_TRUE(layer.factor().factor_condition(kappa));
        EXPECT_EQ(layer.condition_record(), kappa);
    }
}

TEST_F(BasisLayerRebasisSeams, EverythingKnownAboutTheOldBasisComesBack) {
    // Both starts accept the old basis at ladder entry 2. Only `layer` has a record, so only it
    // tries a re-basis.
    t.target = {1.0, 1.0};
    t.cost = {1.0, 2.0, 30.0, 0.0, 0.0};
    BasisLayer control = fresh();
    script([](const Seam::Request &, Index n) {
        return n == 1 ? refuse(Seam::Status::kNonFinite) : std::nullopt;
    });
    ASSERT_EQ(start(control).event, LayerEvent::kDone);
    EXPECT_EQ(control.counters().rebases_rejected, 0);

    layer = fresh();
    start_with_a_repair(layer);
    const BasisCounters before = layer.factor().counters();
    double reference = 0.0;
    script(
        [&](const Seam::Request &q, Index n) {
            if (n == 4) { // the third is the new basis's
                reference = layer.factor().reference_pi();
                EXPECT_EQ(q.entry, 2);
            }
            return n == 1 ? refuse(Seam::Status::kNonFinite) : std::nullopt;
        },
        3);
    const LayerOutcome out = start(layer);
    Seam::reset();
    ASSERT_EQ(out.event, LayerEvent::kDone) << to_string(out.reason);
    EXPECT_FALSE(out.rebased);
    EXPECT_EQ(working, 4);
    ASSERT_EQ(layer.counters().rebases_rejected, 1);
    EXPECT_EQ(layer.counters().rebases, 0);

    const BasisFactor &a = layer.factor();
    const BasisFactor &b = control.factor();
    EXPECT_TRUE(a.usable());
    EXPECT_EQ(reference, b.reference_pi()); // already back before the factorization
    EXPECT_EQ(labels_of(layer), labels_of(control));
    EXPECT_EQ(layer.superbasics(), control.superbasics());
    for (Index l = 0; l < 5; ++l) {
        EXPECT_EQ(layer.state(l), control.state(l)) << l;
    }
    EXPECT_EQ(layer.condition_record(), control.condition_record());
    EXPECT_EQ(a.ladder_entry(), 2);
    EXPECT_EQ(b.ladder_entry(), 2);
    EXPECT_EQ(a.sigma_ind(), b.sigma_ind());
    EXPECT_EQ(a.condition_estimate(), b.condition_estimate());
    EXPECT_EQ(a.evidence(), b.evidence());
    EXPECT_EQ(a.reference_x(), b.reference_x());
    EXPECT_EQ(a.reference_pi(), b.reference_pi());
    EXPECT_TRUE(a.latch().set);
    EXPECT_EQ(a.latch().outcome, b.latch().outcome);
    EXPECT_EQ(a.latch().jumin_label, b.latch().jumin_label);
    EXPECT_EQ(a.latch().jumin_row, b.latch().jumin_row);
    const FactorExport ea = a.export_factors();
    const FactorExport eb = b.export_factors();
    ASSERT_EQ(ea.status, ExportStatus::kOk);
    ASSERT_EQ(eb.status, ExportStatus::kOk);
    EXPECT_EQ(ea.row_order, eb.row_order);
    EXPECT_EQ(ea.column_order, eb.column_order);
    EXPECT_EQ(ea.lower.value, eb.lower.value);
    EXPECT_EQ(ea.upper.value, eb.upper.value);
    EXPECT_EQ(a.counters().lu_nonfinite_factors, before.lu_nonfinite_factors);
    // The old basis is made again, not evaluated again: its rank record was not asked for.
    EXPECT_EQ(a.counters().br_latch_reused, before.br_latch_reused);
    check_solve(t, layer);
}

// Whatever keeps the new basis from being accepted as it is, no repair is started on it, no status
// it asked for ends the solve, and none is counted.
TEST_F(BasisLayerRebasisSeams, ANewBasisThatIsNotAcceptedAsItIsIsGivenUp) {
    struct Case {
        const char *name;
        Index factorizations; // working ones: old basis, new basis, old basis again
        std::function<Answer(Index)> answer;
    };
    const std::array<Case, 4> cases{{
        {"flagged", 3,
         [](Index n) {
             return n == 2 ? Answer(Seam::FactorAnswer{Seam::Status::kSingular, {{2, 0}}})
                           : std::nullopt;
         }},
        {"out of storage", 3,
         [](Index n) { return n == 2 ? refuse(Seam::Status::kOutOfStorage) : std::nullopt; }},
        {"no finite factors", 2 + kLadderEntries,
         [](Index n) {
             return n >= 2 && n < 2 + kLadderEntries ? refuse(Seam::Status::kNonFinite)
                                                     : std::nullopt;
         }},
        {"accepted", 2, [](Index) { return Answer(); }},
    }};
    for (const Case &c : cases) {
        SCOPED_TRACE(c.name);
        layer = fresh();
        start_with_a_repair(layer);
        const LayerCounters layer_before = layer.counters();
        const BasisCounters before = layer.factor().counters();
        script([&](const Seam::Request &, Index n) { return c.answer(n); });
        const LayerOutcome out = start(layer);
        Seam::reset();
        const bool accepted = c.factorizations == 2;
        ASSERT_EQ(out.event, LayerEvent::kDone) << to_string(out.reason);
        EXPECT_EQ(out.rebased, accepted);
        EXPECT_TRUE(out.repaired.empty());
        EXPECT_EQ(layer.counters().rebases_rejected, accepted ? 0 : 1);
        EXPECT_EQ(layer.counters().repair_events, layer_before.repair_events);
        EXPECT_EQ(layer.repair_removals(2), 0);
        EXPECT_EQ(layer.state(0) == S::kBasic && layer.state(1) == S::kBasic, !accepted);
        const BasisCounters &after = layer.factor().counters();
        EXPECT_EQ(after.working_factorizations - before.working_factorizations, c.factorizations);
        EXPECT_EQ(after.lu_out_of_storage, before.lu_out_of_storage);
        EXPECT_EQ(after.lu_nonfinite_factors, before.lu_nonfinite_factors);
        EXPECT_EQ(layer.violation(), "");
        check_solve(t, layer);
    }
}

TEST_F(BasisLayerRebasisSeams, AStartCostsAtMostFortySixFactorizations) {
    // Both bases are stable at the last ladder entry only, and both are read: 22 each, and one for
    // the choice. A rejection makes the old factors once more.
    for (const bool rejected : {false, true}) {
        layer = fresh();
        start_with_a_repair(layer);
        const BasisCounters before = layer.factor().counters();
        script(
            [](const Seam::Request &q, Index) {
                return q.entry < kLadderEntries ? refuse(Seam::Status::kNonFinite) : std::nullopt;
            },
            rejected ? 2 * kLadderEntries : 0);
        const LayerOutcome out = start(layer);
        Seam::reset();
        ASSERT_EQ(out.event, LayerEvent::kDone);
        EXPECT_EQ(out.rebased, !rejected);
        EXPECT_EQ(layer.counters().rebases_rejected, rejected ? 1 : 0);
        const BasisCounters &after = layer.factor().counters();
        EXPECT_EQ(after.working_factorizations - before.working_factorizations +
                      after.rank_factorizations - before.rank_factorizations,
                  rejected ? 46 : 45);
        check_solve(t, layer);
    }
}

TEST_F(BasisLayerRebasisSeams, ARejectionThatCannotReturnEndsWithTheOldLabels) {
    const auto old_labels = [&] {
        for (std::size_t l = 0; l < seed.size(); ++l) {
            EXPECT_EQ(layer.state(static_cast<Index>(l)), seed[l]) << l;
        }
        EXPECT_EQ(layer.violation(), "");
    };
    BasisLayer control = fresh();
    ASSERT_EQ(start(control).event, LayerEvent::kDone);
    double old_reading = 0.0;
    ASSERT_TRUE(control.factor().factor_condition(old_reading));
    // The new basis is refused, then the old basis's factorization, made again, fails.
    struct Case {
        Seam::Status status;
        BasisReason reason;
    };
    LayerOutcome out;
    for (const Case &c : {Case{Seam::Status::kOutOfStorage, BasisReason::kLuOutOfStorage},
                          Case{Seam::Status::kNonFinite, BasisReason::kLuNonfiniteFactors}}) {
        SCOPED_TRACE(to_string(c.reason));
        layer = fresh();
        start_with_a_repair(layer);
        script([&](const Seam::Request &, Index n) {
            return n == 2   ? refuse(Seam::Status::kOutOfStorage)
                   : n == 3 ? refuse(c.status)
                            : std::nullopt;
        });
        out = start(layer);
        Seam::reset();
        EXPECT_EQ(working, 3);
        EXPECT_EQ(out.event, LayerEvent::kStatus);
        EXPECT_EQ(out.reason, c.reason);
        EXPECT_FALSE(out.rebased);
        // Only the status that ended the solve is counted.
        const BasisCounters &counted = layer.factor().counters();
        const bool storage = c.status == Seam::Status::kOutOfStorage;
        EXPECT_EQ(counted.lu_out_of_storage, storage ? 1 : 0);
        EXPECT_EQ(counted.lu_nonfinite_factors, storage ? 0 : 1);
        EXPECT_EQ(layer.counters().rebases_rejected, 1);
        EXPECT_EQ(layer.condition_record(), old_reading);
        EXPECT_FALSE(layer.factor().usable());
        old_labels();
        ASSERT_EQ(layer.maintain(t.point()).event, LayerEvent::kDone);
        check_solve(t, layer);
    }

    // It turns out singular: a property of the old basis, which is repaired.
    layer = fresh();
    start_with_a_repair(layer);
    const Index repairs = layer.counters().repair_events;
    script([](const Seam::Request &, Index n) {
        return n == 2   ? refuse(Seam::Status::kOutOfStorage)
               : n == 3 ? Answer(Seam::FactorAnswer{Seam::Status::kSingular, {{0, 0}}})
                        : std::nullopt;
    });
    out = start(layer);
    Seam::reset();
    EXPECT_EQ(out.event, LayerEvent::kRepaired) << to_string(out.reason);
    EXPECT_EQ(out.repaired, (std::vector<Repaired>{{0, 0, S::kNonbasic}}));
    EXPECT_EQ(layer.counters().rebases_rejected, 1);
    EXPECT_EQ(layer.counters().repair_events, repairs + 1);
    double kappa = 0.0;
    ASSERT_TRUE(layer.factor().factor_condition(kappa));
    EXPECT_EQ(layer.condition_record(), kappa);
    EXPECT_NE(kappa, old_reading);
    check_solve(t, layer);

    // Memory runs out in the new basis's factorization.
    layer = fresh();
    start_with_a_repair(layer);
    script([](const Seam::Request &, Index n) -> Answer {
        return n == 2 ? throw std::bad_alloc() : std::nullopt;
    });
    EXPECT_THROW((void)start(layer), std::bad_alloc);
    Seam::reset();
    old_labels();

    // An unexpected error of the library is a status, not a reason to go on.
    layer = fresh();
    start_with_a_repair(layer);
    script([](const Seam::Request &, Index n) -> Answer {
        return n == 2 ? throw std::runtime_error("the library's") : std::nullopt;
    });
    out = start(layer);
    Seam::reset();
    EXPECT_EQ(out.reason, BasisReason::kLuInternalError);
    EXPECT_EQ(layer.factor().counters().lu_internal_error, 1);
    EXPECT_EQ(layer.counters().rebases_rejected, 0);
    old_labels();
}

} // namespace

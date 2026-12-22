// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// The basis layer on real factorizations: the start of a solve, the guarded transitions, chains of
// exchanges checked against the exact basis, and repair of singular bases. What the LU library
// never answers on chosen input is in seam/test_basis_layer_seams.cpp.

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <limits>
#include <span>
#include <stdexcept>
#include <vector>

#include <gtest/gtest.h>

#include <hven/detail/qp/kernel/basis_layer.h>

#include "qp/support/basis_layer_test_support.h"
#include "qp/support/basis_test_support.h"

namespace {

using namespace hven::detail::basis;
using hven::basis_test::check_solve;
using hven::basis_test::Draw;
using hven::basis_test::Problem;
using hven::basis_test::Scene;
using hven::basis_test::sigma_min_at_least;
using hven::basis_test::start_with_a_repair;
using S = LabelState;
using States = std::vector<LabelState>;

constexpr double kInf = std::numeric_limits<double>::infinity();

// ---- the start ---------------------------------------------------------------------------------

TEST(BasisLayer, InheritedLabelsAreFittedToTheNewBox) {
    // Labels: x0..x3, then slacks 4..6.
    Scene t(Problem::from_rows({{2.0, 0.0, 1.0, 0.0}, {0.0, 3.0, 0.0, 1.0}, {1.0, 0.0, 0.0, 5.0}}));
    t.fix(0, 1.0); // fixed structural, inherited basic
    t.fix(5, 2.0); // equality row, slack inherited superbasic
    t.free(2);     // free structural, inherited nonbasic
    t.x = {7.0, 0.0, 3.0, 4.0};
    States seed{S::kBasic, S::kBasic,      S::kNonbasic, S::kTemporary,
                S::kBasic, S::kSuperbasic, S::kNonbasic};
    std::vector<NonbasicSide> side(7, NonbasicSide::kUpper);
    const SeedChanges changes = fit_start_labels(t.box(), {seed, side, t.x, t.target});
    EXPECT_EQ(changes.relabelled, 4);
    EXPECT_EQ(changes.moved, 0);
    EXPECT_EQ(seed, (States{S::kNonbasic, S::kBasic, S::kSuperbasic, S::kSuperbasic, S::kBasic,
                            S::kNonbasic, S::kNonbasic}));
    EXPECT_EQ(t.x, (std::vector<double>{1.0, 0.0, 3.0, 4.0}));
    EXPECT_EQ(t.target, (std::vector<double>{0.0, 2.0, 0.0})); // row 2 kept its label and target

    BasisLayer layer;
    const LayerOutcome out = layer.start(t.p.view(), t.box(), seed, t.point());
    // x1 covers row 1, slack 4 row 0; row 2 gets its slack.
    ASSERT_EQ(out.event, LayerEvent::kRepaired);
    EXPECT_EQ(layer.violation(), "");
    EXPECT_EQ(out.repaired, (std::vector<Repaired>{{-1, 2, S::kNonbasic}}));
    EXPECT_EQ(layer.state(6), S::kBasic);
    EXPECT_EQ(layer.counters().seed_completed, 1);
    check_solve(t, layer);

    // A temporary slack of a row that has become an equality is nonbasic as well; a basic one
    // stays, and a second pass changes nothing.
    seed[5] = S::kTemporary;
    EXPECT_EQ(fit_start_labels(t.box(), {seed, side, t.x, t.target}).relabelled, 1);
    EXPECT_EQ(seed[5], S::kNonbasic);
    seed[5] = S::kBasic;
    EXPECT_EQ(fit_start_labels(t.box(), {seed, side, t.x, t.target}).relabelled, 0);
    EXPECT_EQ(seed[5], S::kBasic);
}

TEST(BasisLayer, ANonbasicLabelStartsAtAFiniteSideOrIsSuperbasic) {
    // Labels: x0..x4, slacks 5..7. "At the upper side" everywhere.
    Scene t(Problem::from_rows(std::vector<std::vector<double>>(3, std::vector<double>(5, 1.0))));
    t.upper[0] = kInf;  // one finite side: moves to it
    t.lower[1] = -kInf; // at its finite side already
    t.free(2);          // none: superbasic at its value
    t.free(3);          // none, and no usable value
    t.upper[5] = kInf;
    t.free(6);
    t.lower[7] = 1.0;
    t.x = {kInf, 9.0, 2.5, kInf, 4.0};
    t.target = {kInf, 3.0, 4.0};
    States state(8, S::kNonbasic);
    std::vector<NonbasicSide> side(8, NonbasicSide::kUpper);
    const SeedChanges changes = fit_start_labels(t.box(), {state, side, t.x, t.target});
    EXPECT_EQ(changes.moved, 2);
    EXPECT_EQ(changes.relabelled, 3);
    EXPECT_EQ(state, (States{S::kNonbasic, S::kNonbasic, S::kSuperbasic, S::kSuperbasic,
                             S::kNonbasic, S::kNonbasic, S::kSuperbasic, S::kNonbasic}));
    EXPECT_EQ(side[0], NonbasicSide::kLower);
    EXPECT_EQ(side[1], NonbasicSide::kUpper);
    EXPECT_EQ(side[5], NonbasicSide::kLower);
    EXPECT_EQ(side[7], NonbasicSide::kUpper);
    // A nonbasic variable is never away from its bound; x4's inherited value was.
    EXPECT_EQ(t.x, (std::vector<double>{-10.0, 10.0, 2.5, 0.0, 10.0}));
    // The free row's target is not read any more, and the last row was at its side.
    EXPECT_EQ(t.target, (std::vector<double>{-10.0, 3.0, 4.0}));

    // The mirror image: at the lower side, which is infinite.
    t.upper[0] = 10.0;
    t.lower[0] = -kInf;
    state[0] = S::kNonbasic;
    side[0] = NonbasicSide::kLower;
    EXPECT_EQ(fit_start_labels(t.box(), {state, side, t.x, t.target}).moved, 1);
    EXPECT_EQ(side[0], NonbasicSide::kUpper);
    EXPECT_EQ(t.x[0], 10.0);

    BasisLayer layer;
    ASSERT_NE(layer.start(t.p.view(), t.box(), state, t.point()).event, LayerEvent::kStatus);
    EXPECT_EQ(layer.violation(), "");
}

TEST(BasisLayer, AnEmptyOrDependentStartIsCompletedWithSlacks) {
    Scene t(Problem::from_rows({{1.0, 2.0, 0.0}, {2.0, 4.0, 1.0}, {3.0, 6.0, 0.0}}));
    BasisLayer empty;
    ASSERT_NE(empty.start(t.p.view(), t.box(), States(6, S::kNonbasic), t.point()).event,
              LayerEvent::kStatus);
    for (Index i = 0; i < 3; ++i) {
        EXPECT_EQ(empty.state(t.p.slack(i)), S::kBasic);
    }
    EXPECT_EQ(empty.counters().seed_completed, 3);

    // Two proportional columns and nothing else: one is removed, and its removal is charged.
    BasisLayer layer;
    const States seed{S::kBasic, S::kBasic, S::kNonbasic, S::kNonbasic, S::kNonbasic, S::kNonbasic};
    const LayerOutcome out = layer.start(t.p.view(), t.box(), seed, t.point());
    ASSERT_EQ(out.event, LayerEvent::kRepaired);
    EXPECT_EQ(layer.violation(), "");
    EXPECT_EQ(layer.superbasics(), 1);
    EXPECT_EQ(layer.repair_removals(0) + layer.repair_removals(1), 1);
    EXPECT_EQ(out.repaired.size(), 2u);
    check_solve(t, layer);
}

TEST(BasisLayer, TheStartRejectsInconsistentInput) {
    Scene t(Problem::from_rows({{1.0, 2.0}}));
    BasisLayer layer;
    const auto rejected = [&](const States &seed) {
        EXPECT_THROW((void)layer.start(t.p.view(), t.box(), seed, t.point()),
                     std::invalid_argument);
        States state(3, S::kNonbasic);
        std::vector<NonbasicSide> side(3, NonbasicSide::kLower);
        try {
            (void)fit_start_labels(t.box(), {state, side, t.x, t.target});
        } catch (const std::invalid_argument &) {
            return true;
        }
        return false;
    };
    const States good{S::kNonbasic, S::kNonbasic, S::kBasic};
    ASSERT_EQ(layer.start(t.p.view(), t.box(), good, t.point()).event, LayerEvent::kDone);
    EXPECT_FALSE(rejected(States(2, S::kNonbasic)));
    EXPECT_FALSE(rejected(States(3, S::kBasic))); // three for one row
    EXPECT_FALSE(rejected({S::kNonbasic, S::kTemporary, S::kBasic}));
    const std::vector<Index> bad_row{0, 5};
    const MatrixView bad{1, 2, t.p.start, bad_row, t.p.value};
    EXPECT_THROW(
        (void)layer.start(bad, t.box(), States{S::kBasic, S::kNonbasic, S::kNonbasic}, t.point()),
        std::invalid_argument);
    // What was there before a rejected start is still there.
    EXPECT_EQ(layer.violation(), "");
    EXPECT_TRUE(layer.factor().usable());
    t.free(1);
    EXPECT_FALSE(rejected(good)); // nonbasic without a finite side
    t.fix(1, 1.0);
    EXPECT_FALSE(rejected({S::kNonbasic, S::kSuperbasic, S::kBasic}));
    // Boxes that no label fits: crossed, NaN, fixed at an infinite value.
    t.upper[1] = 0.0;
    EXPECT_TRUE(rejected(good));
    t.lower[1] = std::numeric_limits<double>::quiet_NaN();
    EXPECT_TRUE(rejected(good));
    t.fix(1, 0.0);
    for (const double side : {kInf, -kInf}) { // an equality row whose scaled side overflowed
        t.fix(t.p.slack(0), side);
        EXPECT_TRUE(rejected(good));
    }
}

TEST(BasisLayer, AnIllConditionedInheritedBasisIsChosenAnew) {
    // Basic x0 and x1 are nearly parallel; superbasic x2 repairs that.
    const double eps = 0x1p-20;
    Scene t(Problem::from_rows({{1.0, 1.0, 0.0}, {1.0, 1.0 + eps, 1.0}}));
    const States bad{S::kBasic, S::kBasic, S::kSuperbasic, S::kNonbasic, S::kNonbasic};
    // The first solve's basis has nothing to be compared with; it becomes the record itself.
    BasisLayer first;
    EXPECT_FALSE(first.condition_record().has_value());
    double own = 0.0;
    for (const double of_own : {1.0, 0.9}) {
        ASSERT_EQ(first.start(t.p.view(), t.box(), bad, t.point()).event, LayerEvent::kDone);
        EXPECT_EQ(first.counters().rebases, 0);
        EXPECT_EQ(first.factor().counters().rank_factorizations, 0);
        ASSERT_TRUE(first.factor().factor_condition(own));
        EXPECT_GT(own, 1e5);
        EXPECT_EQ(first.condition_record(), of_own * own);
    }
    // Compared with a well-conditioned first basis it is chosen anew, with no repair before.
    BasisLayer second;
    const States good{S::kBasic, S::kNonbasic, S::kBasic, S::kNonbasic, S::kNonbasic};
    ASSERT_EQ(second.start(t.p.view(), t.box(), good, t.point()).event, LayerEvent::kDone);
    EXPECT_TRUE(second.start(t.p.view(), t.box(), bad, t.point()).rebased);
    EXPECT_EQ(second.counters().repair_events, 0);

    BasisLayer layer;
    start_with_a_repair(layer);
    const LayerOutcome out = layer.start(t.p.view(), t.box(), bad, t.point());
    ASSERT_EQ(out.event, LayerEvent::kDone);
    EXPECT_TRUE(out.rebased);
    EXPECT_EQ(layer.counters().rebases, 1);
    EXPECT_EQ(layer.state(2), S::kBasic);
    EXPECT_EQ(layer.superbasics(), 1);
    EXPECT_EQ(layer.violation(), "");
    double kappa = 0.0;
    ASSERT_TRUE(layer.factor().factor_condition(kappa));
    EXPECT_LT(kappa, 100.0);
    check_solve(t, layer);

    // Nothing better is offered: the basis and its factors stand, and its reading is the new
    // record, so the same start does not ask again.
    start_with_a_repair(layer);
    const States alone{S::kBasic, S::kBasic, S::kNonbasic, S::kNonbasic, S::kNonbasic};
    const Index rank = layer.factor().counters().rank_factorizations;
    for (int k = 0; k < 2; ++k) {
        const LayerOutcome same = layer.start(t.p.view(), t.box(), alone, t.point());
        ASSERT_EQ(same.event, LayerEvent::kDone);
        EXPECT_FALSE(same.rebased);
        EXPECT_EQ(layer.factor().counters().rank_factorizations, rank + 1);
    }
}

TEST(BasisLayer, ANewStartIsNeverChosenAnew) {
    Scene t(Problem::from_rows({{1.0, 1.0, 0.0}, {1.0, 1.0 + 0x1p-20, 1.0}}));
    const States bad{S::kBasic, S::kBasic, S::kSuperbasic, S::kNonbasic, S::kNonbasic};
    const auto start = [](BasisLayer &layer, const Scene &s, const States &seed, SeedOrigin o) {
        return layer.start(s.p.view(), s.box(), seed, s.point(), kNoSuperbasicLimit, o);
    };
    // Its reading is recorded where none is, and never tightened by another new start.
    BasisLayer first;
    double own = 0.0;
    for (int k = 0; k < 2; ++k) {
        ASSERT_EQ(start(first, t, bad, SeedOrigin::kNew).event, LayerEvent::kDone);
        ASSERT_TRUE(first.factor().factor_condition(own));
        EXPECT_GT(own, 1e5);
        EXPECT_EQ(first.condition_record(), own);
    }
    // A record it is far above asks for nothing and stays as it is.
    BasisLayer layer;
    start_with_a_repair(layer);
    const double record = layer.condition_record().value();
    EXPECT_LT(record, 100.0);
    const Index read = layer.factor().counters().rank_factorizations;
    const LayerOutcome out = start(layer, t, bad, SeedOrigin::kNew);
    ASSERT_EQ(out.event, LayerEvent::kDone);
    EXPECT_FALSE(out.rebased);
    EXPECT_EQ(layer.counters().rebases + layer.counters().rebases_rejected, 0);
    EXPECT_EQ(layer.factor().counters().rank_factorizations, read);
    EXPECT_EQ(layer.condition_record(), record);
    EXPECT_EQ(layer.state(2), S::kSuperbasic);
    // The same labels as an earlier solve's do ask.
    EXPECT_TRUE(start(layer, t, bad, SeedOrigin::kEarlierSolve).rebased);
    // A repair at a new start writes the record as anywhere else.
    const Scene dependent(Problem::from_rows({{1.0, 2.0}, {1.0, 2.0}}));
    const States both{S::kBasic, S::kBasic, S::kNonbasic, S::kNonbasic};
    ASSERT_EQ(start(first, dependent, both, SeedOrigin::kNew).event, LayerEvent::kRepaired);
    ASSERT_TRUE(first.factor().factor_condition(own));
    EXPECT_LT(own, 100.0);
    EXPECT_EQ(first.condition_record(), own);
}

// The reading of a basis whose U is diagonal is the ratio of its largest to its smallest entry.
TEST(BasisLayer, ARemovalWhileAStartIsCompletedWritesTheRecord) {
    // x0 and x2 are parallel, so one of the three basics of the second start has to go. The larger
    // x0 stays: 2 over the 2^-9 of x3 is 1024.
    const double small = 0x1p-9;
    Scene t(Problem::from_rows({{2.0, 0.0, small, 0.0},
                                {0.0, 2.0, 0.0, small},
                                {0.0, 0.0, 0.0, 0.0},
                                {0.0, 0.0, 0.0, 0.0}}));
    const States good{S::kBasic,    S::kBasic,    S::kNonbasic, S::kNonbasic,
                      S::kNonbasic, S::kNonbasic, S::kBasic,    S::kBasic};
    const States dependent{S::kBasic,    S::kSuperbasic, S::kBasic,    S::kBasic,
                           S::kNonbasic, S::kNonbasic,   S::kNonbasic, S::kNonbasic};
    for (const SeedOrigin origin : {SeedOrigin::kNew, SeedOrigin::kEarlierSolve}) {
        SCOPED_TRACE(static_cast<int>(origin));
        BasisLayer layer;
        ASSERT_EQ(
            layer.start(t.p.view(), t.box(), good, t.point(), kNoSuperbasicLimit, SeedOrigin::kNew)
                .event,
            LayerEvent::kDone);
        ASSERT_EQ(layer.condition_record(), 1.0);
        const LayerOutcome out =
            layer.start(t.p.view(), t.box(), dependent, t.point(), kNoSuperbasicLimit, origin);
        ASSERT_EQ(out.event, LayerEvent::kRepaired);
        EXPECT_EQ(layer.repair_removals(2), 1);
        EXPECT_EQ(layer.state(2), S::kSuperbasic);
        EXPECT_EQ(layer.counters().repair_events, 1);
        // Neither kept, as at a new start without a removal, nor compared, nor tightened.
        EXPECT_EQ(layer.condition_record(), 1024.0);
        EXPECT_FALSE(out.rebased);
        EXPECT_EQ(layer.counters().rebases + layer.counters().rebases_rejected, 0);
        EXPECT_EQ(layer.violation(), "");
        check_solve(t, layer);
    }
}

TEST(BasisLayer, AStartFilledWithSlacksAloneIsComparedLikeAnyOther) {
    const double small = 0x1p-9;
    Scene t(
        Problem::from_rows({{2.0, 0.0, small, 0.0}, {0.0, 2.0, 0.0, 0.0}, {0.0, 0.0, 0.0, 2.0}}));
    const States good{S::kBasic,    S::kBasic,    S::kNonbasic, S::kBasic,
                      S::kNonbasic, S::kNonbasic, S::kNonbasic};
    // x2 and x3 leave row 1 to its slack, and the reading is 2 over 2^-9.
    const States shorter{S::kSuperbasic, S::kNonbasic, S::kBasic,   S::kBasic,
                         S::kNonbasic,   S::kNonbasic, S::kNonbasic};
    for (const SeedOrigin origin : {SeedOrigin::kNew, SeedOrigin::kEarlierSolve}) {
        SCOPED_TRACE(static_cast<int>(origin));
        const bool warm = origin == SeedOrigin::kEarlierSolve;
        BasisLayer layer;
        ASSERT_EQ(
            layer.start(t.p.view(), t.box(), good, t.point(), kNoSuperbasicLimit, SeedOrigin::kNew)
                .event,
            LayerEvent::kDone);
        ASSERT_EQ(layer.condition_record(), 1.0);
        const LayerOutcome out =
            layer.start(t.p.view(), t.box(), shorter, t.point(), kNoSuperbasicLimit, origin);
        ASSERT_EQ(out.event, LayerEvent::kRepaired);
        EXPECT_EQ(layer.counters().repair_events, 0);
        EXPECT_EQ(layer.counters().seed_completed, 1);
        // Warm: 1024 is above ten times the record, and x0 takes the place of x2.
        EXPECT_EQ(out.rebased, warm);
        EXPECT_EQ(layer.state(0), warm ? S::kBasic : S::kSuperbasic);
        EXPECT_EQ(layer.state(2), warm ? S::kSuperbasic : S::kBasic);
        EXPECT_EQ(layer.state(3), S::kBasic);
        EXPECT_EQ(layer.state(t.p.slack(1)), S::kBasic);
        // Of the new basis, or as it was.
        EXPECT_EQ(layer.condition_record(), 1.0);
        double kappa = 0.0;
        ASSERT_TRUE(layer.factor().factor_condition(kappa));
        EXPECT_EQ(kappa, warm ? 1.0 : 1024.0);
        EXPECT_EQ(layer.violation(), "");
        check_solve(t, layer);
    }
}

TEST(BasisLayer, ARankShortfallOfTheRebasisIsCompletedWithASlack) {
    // [x0 x1] is accepted: its last diagonal 2^-34 passes at the scale of its entries. Beside the
    // larger x2 the same difference is below the tolerance.
    const double gap = 0x1p-34;
    Scene t(Problem::from_rows({{1.0, 1.0, 4.0}, {1.0, 1.0 + gap, 4.0}}));
    BasisLayer layer;
    start_with_a_repair(layer);
    const States seed{S::kBasic, S::kBasic, S::kSuperbasic, S::kNonbasic, S::kNonbasic};
    const Index read = layer.factor().counters().rank_factorizations;
    const LayerOutcome out = layer.start(t.p.view(), t.box(), seed, t.point());
    ASSERT_EQ(out.event, LayerEvent::kDone);
    EXPECT_TRUE(out.rebased);
    // The choice, and the reading of the basis that had to be completed.
    EXPECT_EQ(layer.factor().counters().rank_factorizations, read + 2);
    EXPECT_EQ(layer.state(2), S::kBasic);
    // A working row became basic, so there is one superbasic more.
    EXPECT_EQ(layer.superbasics(), 2);
    EXPECT_NE(layer.state(3) == S::kBasic, layer.state(4) == S::kBasic);
    EXPECT_TRUE(sigma_min_at_least(t.p.basis(layer.labels()), 2, 0.5));
    EXPECT_EQ(layer.violation(), "");
    check_solve(t, layer);
}

// The completing slack was nonbasic, so the re-basis above makes one superbasic more.
TEST(BasisLayer, ARebasisWithMoreSuperbasicsThanAllowedIsGivenUp) {
    Scene t(Problem::from_rows({{1.0, 1.0, 4.0}, {1.0, 1.0 + 0x1p-34, 4.0}}));
    const States seed{S::kBasic, S::kBasic, S::kSuperbasic, S::kNonbasic, S::kNonbasic};
    for (const Index limit : {Index{1}, Index{2}}) {
        SCOPED_TRACE(limit);
        BasisLayer layer;
        start_with_a_repair(layer);
        const BasisCounters before = layer.factor().counters();
        const LayerOutcome out = layer.start(t.p.view(), t.box(), seed, t.point(), limit);
        ASSERT_EQ(out.event, LayerEvent::kDone);
        const bool allowed = limit == 2;
        EXPECT_EQ(out.rebased, allowed);
        EXPECT_EQ(layer.counters().rebases, allowed ? 1 : 0);
        EXPECT_EQ(layer.counters().rebases_rejected, allowed ? 0 : 1);
        EXPECT_EQ(layer.superbasics(), limit);
        EXPECT_EQ(layer.factor().counters().repair_ns_cap, 0);
        EXPECT_EQ(layer.violation(), "");
        double kappa = 0.0;
        ASSERT_TRUE(layer.factor().factor_condition(kappa));
        EXPECT_EQ(layer.condition_record(), kappa);
        if (!allowed) {
            // Known before the new basis is factorized: the old factors never went away.
            const BasisCounters &after = layer.factor().counters();
            EXPECT_EQ(after.working_factorizations, before.working_factorizations + 1);
            EXPECT_EQ(after.rank_factorizations, before.rank_factorizations + 1);
            for (std::size_t l = 0; l < seed.size(); ++l) {
                EXPECT_EQ(layer.state(static_cast<Index>(l)), seed[l]) << l;
            }
            EXPECT_FALSE(layer.start(t.p.view(), t.box(), seed, t.point(), limit).rebased);
            EXPECT_EQ(layer.counters().rebases_rejected, 1); // not tried again at once
        }
        check_solve(t, layer);
    }
    // A re-basis that adds none is not refused for superbasics the caller already had.
    Scene near(Problem::from_rows({{1.0, 1.0, 0.0}, {1.0, 1.0 + 0x1p-20, 1.0}}));
    BasisLayer layer;
    start_with_a_repair(layer);
    EXPECT_TRUE(layer.start(near.p.view(), near.box(), seed, near.point(), 0).rebased);
    EXPECT_EQ(layer.superbasics(), 1);
}

TEST(BasisLayer, ARepairBetweenStartsIsWhatTheNextStartComparesWith) {
    Scene t(Problem::from_rows({{1.0, 1.0, 0.0}, {1.0, 1.0 + 0x1p-20, 1.0}}));
    const States bad{S::kBasic, S::kBasic, S::kSuperbasic, S::kNonbasic, S::kNonbasic};
    BasisLayer layer;
    ASSERT_EQ(layer.start(t.p.view(), t.box(), bad, t.point()).event, LayerEvent::kDone);
    ASSERT_GT(layer.condition_record().value(), 1e5);
    // Alone, that record never asks for a re-basis of the same basis.
    ASSERT_EQ(layer.repair_refuted(t.point()).event, LayerEvent::kRepaired);
    double kappa = 0.0;
    ASSERT_TRUE(layer.factor().factor_condition(kappa));
    EXPECT_LT(kappa, 100.0);
    EXPECT_EQ(layer.condition_record(), kappa); // as it is, not tightened
    const LayerOutcome out = layer.start(t.p.view(), t.box(), bad, t.point());
    ASSERT_EQ(out.event, LayerEvent::kDone);
    EXPECT_TRUE(out.rebased);
}

TEST(BasisLayer, ARepairOverTheSuperbasicLimitEndsTheSolve) {
    Scene t(Problem::from_rows({{2.0, 0.0}, {0.0, 3.0}}));
    const States seed{S::kBasic, S::kBasic, S::kNonbasic, S::kNonbasic};
    for (const Index limit : {Index{1}, Index{0}}) {
        BasisLayer layer;
        ASSERT_EQ(layer.start(t.p.view(), t.box(), seed, t.point()).event, LayerEvent::kDone);
        const LayerOutcome out = layer.repair_refuted(t.point(), limit);
        EXPECT_EQ(layer.counters().repair_readings, 1); // the first round is accepted
        EXPECT_EQ(layer.superbasics(), 1);
        EXPECT_EQ(out.event, limit == 1 ? LayerEvent::kRepaired : LayerEvent::kStatus);
        EXPECT_EQ(out.reason, limit == 1 ? BasisReason::kNone : BasisReason::kRepairNsCap);
        EXPECT_EQ(layer.factor().usable(), limit == 1);
    }
}

TEST(BasisLayer, ARepairWithoutAPivotedStructuralLeavesNoConditionReading) {
    BasisLayer layer;
    start_with_a_repair(layer);
    ASSERT_TRUE(layer.condition_record().has_value());
    // The only structural of this basis goes: the slack basis has no reading, and that of the
    // earlier solve does not stand in for it.
    const Scene one(Problem::from_rows({{3.0}}));
    ASSERT_EQ(
        layer.start(one.p.view(), one.box(), States{S::kBasic, S::kNonbasic}, one.point()).event,
        LayerEvent::kDone);
    ASSERT_EQ(layer.repair_refuted(one.point()).event, LayerEvent::kRepaired);
    EXPECT_FALSE(layer.condition_record().has_value());
    Scene t(Problem::from_rows({{1.0, 1.0, 0.0}, {1.0, 1.0 + 0x1p-20, 1.0}}));
    const States bad{S::kBasic, S::kBasic, S::kSuperbasic, S::kNonbasic, S::kNonbasic};
    EXPECT_FALSE(layer.start(t.p.view(), t.box(), bad, t.point()).rebased);
    EXPECT_TRUE(layer.condition_record().has_value());
}

TEST(BasisLayer, OnlyAFiniteReadingIsRecorded) {
    Scene t(Problem::from_rows({{1e300, 0.0, 1.0}, {0.0, 1e-9, 1.0}}));
    // Without this limit the rank-revealing factorization would flag so wide a basis.
    BasisOptions opt;
    opt.tol.condition = kInf;
    BasisLayer layer(opt);
    double kappa = 0.0;
    // The slack basis has no reading, and the ratio of the next basis overflows.
    const States slacks{S::kNonbasic, S::kNonbasic, S::kNonbasic, S::kBasic, S::kBasic};
    ASSERT_EQ(layer.start(t.p.view(), t.box(), slacks, t.point()).event, LayerEvent::kDone);
    EXPECT_FALSE(layer.factor().factor_condition(kappa));
    EXPECT_FALSE(layer.condition_record().has_value());
    const States wide{S::kBasic, S::kBasic, S::kNonbasic, S::kNonbasic, S::kNonbasic};
    ASSERT_EQ(layer.start(t.p.view(), t.box(), wide, t.point()).event, LayerEvent::kDone);
    ASSERT_TRUE(layer.factor().factor_condition(kappa));
    EXPECT_EQ(kappa, kInf);
    EXPECT_FALSE(layer.condition_record().has_value());
    // The first finite reading is. After it, an infinite one asks for nothing and leaves the
    // record to its ordinary tightening.
    const States one{S::kNonbasic, S::kNonbasic, S::kBasic, S::kBasic, S::kNonbasic};
    ASSERT_EQ(layer.start(t.p.view(), t.box(), one, t.point()).event, LayerEvent::kDone);
    EXPECT_EQ(layer.condition_record(), 1.0);
    States offered = wide;
    offered[2] = S::kSuperbasic;
    const Index read = layer.factor().counters().rank_factorizations;
    ASSERT_EQ(layer.start(t.p.view(), t.box(), offered, t.point()).event, LayerEvent::kDone);
    EXPECT_EQ(layer.factor().counters().rank_factorizations, read);
    EXPECT_EQ(layer.counters().rebases + layer.counters().rebases_rejected, 0);
    EXPECT_EQ(layer.condition_record(), 0.9);
}

TEST(BasisLayer, ABasicEqualitySlackStaysBasicInTheRebasis) {
    // Row 0 is an equality with a basic slack, so the choice sees row 1 only: x1 = (big, 1) looks
    // better there than x2 = (0, 0.9), and makes a basis with an inverse of size `big`. The
    // library's flags do not look at the rows of slacks: only the estimate shows the coupling.
    for (const double big : {8.0, 1e14}) {
        Scene t(Problem::from_rows({{0.0, big, 0.0}, {1e-6, 1.0, 0.9}}));
        t.fix(t.p.slack(0), 0.0);
        BasisLayer layer;
        start_with_a_repair(layer);
        const Index repairs = layer.counters().repair_events;
        const States seed{S::kBasic, S::kSuperbasic, S::kSuperbasic, S::kBasic, S::kNonbasic};
        const LayerOutcome out = layer.start(t.p.view(), t.box(), seed, t.point());
        ASSERT_EQ(out.event, LayerEvent::kDone);
        const bool better = big == 8.0;
        EXPECT_EQ(out.rebased, better);
        EXPECT_EQ(layer.counters().rebases, better ? 1 : 0);
        EXPECT_EQ(layer.counters().rebases_rejected, better ? 0 : 1);
        EXPECT_EQ(layer.state(t.p.slack(0)), S::kBasic);
        EXPECT_EQ(layer.state(better ? 1 : 0), S::kBasic);
        EXPECT_EQ(layer.superbasics(), 2);
        EXPECT_EQ(layer.violation(), "");
        EXPECT_EQ(layer.counters().repair_events, repairs);
        EXPECT_TRUE(sigma_min_at_least(t.p.basis(layer.labels()), 2, better ? 0.1 : 0.9e-6));
        EXPECT_GE(layer.factor().sigma_ind(), better ? 0.05 : 0.9e-6);
        check_solve(t, layer);

        // The coupled basis itself is accepted, with nothing flagged.
        const States coupled{S::kNonbasic, S::kBasic, S::kNonbasic, S::kBasic, S::kNonbasic};
        BasisLayer plain;
        ASSERT_EQ(plain.start(t.p.view(), t.box(), coupled, t.point()).event, LayerEvent::kDone);
        EXPECT_NEAR(plain.factor().sigma_ind() * (big + 1.0), 1.0, 1e-9);
    }
}

// The superbasic columns form the triangular matrix with 1 on and -1 above its diagonal, whose
// inverse has entries of size 2^45. Its pivots are the better ones, there is no equality row, and
// every row has norm at most 1.
TEST(BasisLayer, ARebasisIntoANearlySingularBasisIsGivenUp) {
    constexpr std::size_t kOrder = 47;
    std::vector<std::vector<double>> rows(kOrder, std::vector<double>(2 * kOrder, 0.0));
    for (std::size_t i = 0; i < kOrder; ++i) {
        rows[i][i] = i + 1 < kOrder ? 0.3 : 2e-5;
        double norm2 = rows[i][i] * rows[i][i];
        for (std::size_t j = i; j < kOrder; ++j) {
            rows[i][kOrder + j] = j == i ? 1.0 : -1.0;
            norm2 += 1.0;
        }
        double scale = 1.0;
        while (norm2 * scale * scale > 1.0) {
            scale *= 0.5;
        }
        for (double &v : rows[i]) {
            v *= scale;
        }
    }
    Scene t(Problem::from_rows(rows));
    States seed(3 * kOrder, S::kNonbasic);
    std::fill_n(seed.begin(), kOrder, S::kBasic);
    States other = seed;
    std::rotate(other.begin(), other.end() - kOrder, other.end()); // the triangular columns basic
    std::fill_n(seed.begin() + kOrder, kOrder, S::kSuperbasic);

    BasisLayer plain;
    ASSERT_EQ(plain.start(t.p.view(), t.box(), other, t.point()).event, LayerEvent::kDone);
    EXPECT_LT(plain.factor().sigma_ind(), 1e-13);
    double good_reading = 0.0;
    ASSERT_TRUE(plain.factor().factor_condition(good_reading));

    BasisLayer layer;
    start_with_a_repair(layer);
    const LayerOutcome out = layer.start(t.p.view(), t.box(), seed, t.point());
    ASSERT_EQ(out.event, LayerEvent::kDone);
    EXPECT_FALSE(out.rebased);
    EXPECT_EQ(layer.counters().rebases_rejected, 1);
    double reading = 0.0;
    ASSERT_TRUE(layer.factor().factor_condition(reading));
    EXPECT_GT(reading, 100.0 * good_reading);
    EXPECT_EQ(layer.condition_record(), reading);
    EXPECT_GT(layer.factor().sigma_ind(), 1e-6);
    for (std::size_t l = 0; l < seed.size(); ++l) {
        EXPECT_EQ(layer.state(static_cast<Index>(l)), seed[l]) << l;
    }
    check_solve(t, layer);
    // The record is the reading of the basis that stayed: not tried again at the next start.
    ASSERT_EQ(layer.start(t.p.view(), t.box(), seed, t.point()).event, LayerEvent::kDone);
    EXPECT_EQ(layer.counters().rebases_rejected, 1);
}

// Row 0 is an equality whose slack stays basic. With x = (c, v) beside it the estimate is
// v / (c + 1), here 1, 0.3 and 0.09; the choice takes the largest v.
TEST(BasisLayer, ARebasisIsComparedWithTheBasisItReplaces) {
    Scene t(Problem::from_rows({{1.0, 19.0, 199.0}, {2.0, 6.0, 18.0}}));
    t.fix(t.p.slack(0), 0.0);
    BasisLayer layer;
    // Solves from `basic` with `offered` superbasic until the slowly tightening record asks for a
    // re-basis. The number of starts it took; `taken` says how it ended.
    bool taken = false;
    const auto offer = [&](std::size_t basic, std::size_t offered) {
        States seed(5, S::kNonbasic);
        seed[3] = S::kBasic;
        seed[basic] = S::kBasic;
        seed[offered] = S::kSuperbasic;
        const LayerCounters before = layer.counters();
        for (int k = 1; k <= 30; ++k) {
            const LayerOutcome out = layer.start(t.p.view(), t.box(), seed, t.point());
            EXPECT_EQ(out.event, LayerEvent::kDone);
            taken = layer.counters().rebases > before.rebases;
            EXPECT_EQ(out.rebased, taken);
            if (taken || layer.counters().rebases_rejected > before.rebases_rejected) {
                EXPECT_EQ(layer.state(static_cast<Index>(taken ? offered : basic)), S::kBasic);
                return k;
            }
        }
        return 0;
    };
    // From 1 to 0.09 in one step: given up, and with the same reading asked for again at every
    // 23rd start (10 * 0.9^22 < 1). The very first start makes the record.
    for (const int starts : {24, 23, 23}) {
        EXPECT_EQ(offer(0, 2), starts);
        EXPECT_FALSE(taken);
        EXPECT_NEAR(layer.factor().sigma_ind(), 1.0, 1e-12);
    }
    // In two steps of about 0.3 it is taken: only the replaced basis counts.
    EXPECT_EQ(offer(0, 1), 23);
    EXPECT_TRUE(taken);
    EXPECT_NEAR(layer.factor().sigma_ind(), 0.3, 1e-12);
    EXPECT_EQ(offer(1, 2), 23);
    EXPECT_TRUE(taken);
    EXPECT_NEAR(layer.factor().sigma_ind(), 0.09, 1e-12);
}

// ---- transitions -------------------------------------------------------------------------------

TEST(BasisLayer, TransitionsKeepTheBasisAndCountSuperbasics) {
    Scene t(Problem::from_rows({{1.0, 2.0}}));
    BasisLayer layer;
    ASSERT_NE(
        layer.start(t.p.view(), t.box(), States{S::kNonbasic, S::kNonbasic, S::kBasic}, t.point())
            .event,
        LayerEvent::kStatus);
    EXPECT_TRUE(layer.to_superbasic(0));
    EXPECT_EQ(layer.superbasics(), 1);
    EXPECT_TRUE(layer.to_temporary(0));
    EXPECT_EQ(layer.superbasics(), 0);
    EXPECT_TRUE(layer.to_superbasic(0));
    EXPECT_TRUE(layer.to_nonbasic(0));
    EXPECT_EQ(layer.superbasics(), 0);
    EXPECT_EQ(layer.violation(), "");
    EXPECT_TRUE(layer.factor().usable());
}

TEST(BasisLayer, AForbiddenTransitionIsADefect) {
    Scene t(Problem::from_rows({{1.0, 2.0, 1.0}}));
    t.fix(0, 0.0);
    t.free(1);
    BasisLayer layer;
    const States seed{S::kNonbasic, S::kSuperbasic, S::kNonbasic, S::kBasic};
    ASSERT_EQ(layer.start(t.p.view(), t.box(), seed, t.point()).event, LayerEvent::kDone);
    BasisOptions opt;
    opt.max_updates = 1;
    BasisLayer due(opt); // with x1, which has no side, basic after its one update
    ASSERT_EQ(due.start(t.p.view(), t.box(), seed, t.point()).event, LayerEvent::kDone);
    ASSERT_EQ(due.exchange({3, 1}, t.point()).event, LayerEvent::kDone);
    ASSERT_TRUE(due.factor().refactorization_due());
#ifdef NDEBUG
    EXPECT_FALSE(layer.to_superbasic(0));  // fixed
    EXPECT_FALSE(layer.to_nonbasic(1));    // no finite side
    EXPECT_FALSE(layer.to_temporary(2));   // nonbasic
    EXPECT_FALSE(layer.to_superbasic(3));  // basic
    EXPECT_FALSE(layer.to_superbasic(99)); // no such label
    for (const Exchange &e : {Exchange{3, 0}, Exchange{2, 1}, Exchange{3, 3}, Exchange{3, 99}}) {
        const LayerOutcome out = layer.exchange(e, t.point());
        EXPECT_EQ(out.event, LayerEvent::kStatus);
        EXPECT_EQ(out.reason, BasisReason::kLuContractViolation);
        EXPECT_FALSE(out.committed);
    }
    EXPECT_EQ(layer.violation(), "");
    EXPECT_TRUE(layer.factor().usable());
    ASSERT_EQ(layer.exchange({3, 1}, t.point()).event, LayerEvent::kDone);
    EXPECT_EQ(layer.exchange({1, 2}, t.point()).event, LayerEvent::kStatus); // x1 has no side
    EXPECT_EQ(layer.state(1), S::kBasic);
    t.lower[1] = 0.0;
    EXPECT_EQ(due.exchange({1, 2}, t.point()).event, LayerEvent::kStatus); // refactorize first
    ASSERT_EQ(due.maintain(t.point()).event, LayerEvent::kDone);
    EXPECT_EQ(due.exchange({1, 2}, t.point()).event, LayerEvent::kDone);
#else
    EXPECT_DEATH((void)layer.to_superbasic(0), "partition");
    EXPECT_DEATH((void)layer.to_nonbasic(1), "partition");
    EXPECT_DEATH((void)layer.exchange({3, 0}, t.point()), "partition");
    EXPECT_DEATH((void)due.exchange({1, 2}, t.point()), "partition");
#endif
}

// ---- exchanges ---------------------------------------------------------------------------------

TEST(BasisLayer, ChainsOfExchangesKeepPartitionLabelsAndFactorsTogether) {
    Draw draw(20261221);
    Index exchanges = 0;
    Index estimates = 0;
    Index repairs = 0;
    for (int trial = 0; trial < 120; ++trial) {
        const Index m = 2 + draw.below(7);
        const Index n = m + draw.below(6);
        Scene t(hven::basis_test::random_problem(draw, m, n, 45));
        for (Index l = 0; l < n + m; ++l) {
            const Index kind = draw.below(6);
            const Index at = draw.below(5);
            if (kind == 0) {
                t.fix(l, static_cast<double>(at));
            }
        }
        for (double &v : t.x) {
            v = static_cast<double>(draw.below(7) - 3);
        }
        BasisOptions opt;
        opt.max_updates = 6;
        BasisLayer layer(opt);
        States seed(static_cast<std::size_t>(n + m), S::kNonbasic);
        for (Index i = 0; i < m; ++i) {
            seed[static_cast<std::size_t>(n + i)] = S::kBasic;
        }
        ASSERT_EQ(layer.start(t.p.view(), t.box(), seed, t.point()).event, LayerEvent::kDone);
        for (int step = 0; step < 40; ++step) {
            SCOPED_TRACE(testing::Message() << "trial " << trial << " step " << step);
            ASSERT_NE(layer.maintain(t.point()).event, LayerEvent::kStatus);
            const Index q = draw.below(n + m);
            if (layer.state(q) == S::kBasic || t.fixed(q) || !layer.entry_allowed(q)) {
                continue;
            }
            const std::vector<double> column = t.p.basis(std::vector<Index>{q});
            std::vector<double> d(static_cast<std::size_t>(m));
            const std::span<const double> aq(column.data(), static_cast<std::size_t>(m));
            ASSERT_EQ(layer.solve(t.point(), aq, d).event, LayerEvent::kDone);
            const Index r = draw.below(m);
            if (!(std::fabs(d[static_cast<std::size_t>(r)]) > 1e-9)) {
                continue;
            }
            const std::vector<Index> before(layer.labels().begin(), layer.labels().end());
            const Index leaving = before[static_cast<std::size_t>(r)];
            const LayerOutcome out = layer.exchange({leaving, q, step % 7 == 0, true}, t.point());
            ASSERT_NE(out.event, LayerEvent::kStatus) << to_string(out.reason);
            ASSERT_EQ(layer.violation(), "");
            ++exchanges;
            repairs += out.event == LayerEvent::kRepaired ? 1 : 0;
            if (out.event == LayerEvent::kDone) {
                EXPECT_TRUE(out.committed);
                EXPECT_EQ(layer.state(leaving), S::kNonbasic);
                EXPECT_EQ(layer.state(q), S::kBasic);
            }
            ASSERT_FALSE(out.from_position.empty());
            for (std::size_t k = 0; k < before.size(); ++k) {
                const Index from = out.from_position[k];
                const Index label = layer.labels()[k];
                if (from >= 0) {
                    EXPECT_EQ(label, before[static_cast<std::size_t>(from)]);
                } else {
                    EXPECT_EQ(std::count(before.begin(), before.end(), label), 0);
                }
            }
            check_solve(t, layer);
            // Decided exactly: the basis is nonsingular, and at fresh factors the estimate has its
            // stated relation to the smallest singular value.
            const std::vector<double> b = t.p.basis(layer.labels());
            EXPECT_TRUE(sigma_min_at_least(b, m, 0x1p-40));
            if (layer.factor().updates() == 0) {
                const double bound = std::sqrt(static_cast<double>(m)) * layer.factor().sigma_ind();
                EXPECT_FALSE(sigma_min_at_least(b, m, bound * 1.000001));
                ++estimates;
            }
        }
    }
    EXPECT_GE(exchanges, 1000);
    EXPECT_GE(estimates, 100);
    RecordProperty("repairs", static_cast<int>(repairs));
}

TEST(BasisLayer, ALowPivotExchangeOnARealBasisIsReadOnce) {
    // The pivot is 3e-11; the library's diagonal of 6e-11 passes its tests.
    Scene t(Problem::from_rows({{1.0, 1.0, 1.0}, {-1.0, 1.0, -1.0 + 6e-11}}));
    BasisLayer layer;
    const States seed{S::kBasic, S::kBasic, S::kNonbasic, S::kNonbasic, S::kNonbasic};
    ASSERT_EQ(layer.start(t.p.view(), t.box(), seed, t.point()).event, LayerEvent::kDone);
    const LayerOutcome out = layer.exchange({1, 2, true}, t.point());
    EXPECT_EQ(out.event, LayerEvent::kDone);
    EXPECT_TRUE(out.committed);
    EXPECT_TRUE(out.refactorized);
    EXPECT_EQ(layer.factor().counters().rank_factorizations, 1);
    EXPECT_EQ(layer.counters().depblk_classical_ok, 1);
    EXPECT_EQ(layer.counters().depblk_classical_ok_repaired, 0);
}

TEST(BasisLayer, TheRecomputationUsesTheActivityOfASuperbasicRow) {
    // Row 0 is superbasic with x1 = 3 in it, row 1 working at 7: B x_B = (s0, s1) - A_N x_N.
    Scene t(Problem::from_rows({{2.0, 0.0, 1.0}, {0.0, 4.0, 1.0}}));
    t.x = {5.0, 0.0, 3.0};
    t.target = {100.0, 7.0};
    BasisLayer layer;
    const States seed{S::kBasic, S::kBasic, S::kNonbasic, S::kSuperbasic, S::kNonbasic};
    ASSERT_EQ(layer.start(t.p.view(), t.box(), seed, t.point()).event, LayerEvent::kDone);
    EXPECT_EQ(layer.factor().reference_x(), 5.0); // x0 = (2 * 5 + 3 - 3) / 2, x1 = (7 - 3) / 4
}

// The simplex direction of the entering x0 grows to 2^37 along the chain x_k = 2 x_(k-1), so the
// leaving slack's element 0.5 is large absolutely and tiny relatively. The new basis is triangular
// with diagonals of at least 0.25, and the reading accepts it.
TEST(BasisLayer, AnExchangeOnARelativelySmallPivotIsAccepted) {
    constexpr Index kLinks = 37;
    std::vector<std::vector<double>> rows(kLinks + 1, std::vector<double>(kLinks + 1, 0.0));
    for (std::size_t k = 1; k <= kLinks; ++k) {
        rows[k - 1][k] = 0.25;
        rows[k - 1][k - 1] = -0.5;
    }
    rows[kLinks][0] = 0.5;
    Scene t(Problem::from_rows(rows));
    States seed(2 * (kLinks + 1), S::kNonbasic);
    seed[0] = S::kSuperbasic;
    for (Index k = 1; k <= kLinks; ++k) {
        t.free(k);
        t.fix(t.p.slack(k - 1), 0.0);
        seed[static_cast<std::size_t>(k)] = S::kBasic;
    }
    const Index row = t.p.slack(kLinks);
    t.lower[static_cast<std::size_t>(row)] = 0.5;
    t.upper[static_cast<std::size_t>(row)] = kInf;
    seed[static_cast<std::size_t>(row)] = S::kBasic;
    BasisLayer layer;
    ASSERT_EQ(layer.start(t.p.view(), t.box(), seed, t.point()).event, LayerEvent::kDone);
    EXPECT_EQ(layer.factor().counters().rank_factorizations, 0);

    // The step to the row's bound has been taken.
    double value = 1.0;
    for (double &v : t.x) {
        v = value;
        value *= 2.0;
    }
    t.target[static_cast<std::size_t>(kLinks)] = 0.5;
    const LayerOutcome out = layer.exchange({row, 0, true, true}, t.point());
    ASSERT_EQ(out.event, LayerEvent::kDone);
    EXPECT_TRUE(out.repaired.empty());
    EXPECT_EQ(layer.factor().counters().rank_factorizations, 1);
    EXPECT_EQ(layer.state(0), S::kBasic);
    EXPECT_EQ(layer.factor().reference_x(), 0x1p37); // the recomputed basics are the new x
}

TEST(BasisLayer, ASingularExchangeLosesTheStructuralNotTheSlack) {
    // x0 = e_0; the slack of row 0 enters behind it.
    Scene t(Problem::from_rows({{1.0, 0.1}, {0.0, 0.8}}));
    BasisLayer layer;
    const States seed{S::kNonbasic, S::kBasic, S::kNonbasic, S::kBasic};
    ASSERT_EQ(layer.start(t.p.view(), t.box(), seed, t.point()).event, LayerEvent::kDone);
    ASSERT_EQ(layer.exchange({3, 0}, t.point()).event, LayerEvent::kDone);
    const LayerOutcome out = layer.exchange({1, 2, true}, t.point());
    ASSERT_EQ(out.event, LayerEvent::kRepaired);
    EXPECT_TRUE(out.committed);
    EXPECT_EQ(out.repaired, (std::vector<Repaired>{{0, 1, S::kNonbasic}}));
    EXPECT_EQ(layer.state(0), S::kSuperbasic);
    EXPECT_EQ(layer.state(1), S::kNonbasic);
    check_solve(t, layer);
}

TEST(BasisLayer, FlagsAreReadInTheOrderOfTheFactorizationThatMadeThem) {
    // The slack of row 2 replaces x2 and stays behind the structurals; then x3, parallel to x0 up
    // to 2e-11, replaces x1. The rank-revealing factorization puts the slack first.
    Scene t(Problem::from_rows(
        {{1.0, 1.0, 0.0, 1.0}, {-1.0, 1.0, 0.0, -1.0 + 2e-11}, {0.0, 0.0, 1.0, 0.0}}));
    BasisLayer layer;
    const States seed{S::kBasic,    S::kBasic,    S::kBasic,   S::kNonbasic,
                      S::kNonbasic, S::kNonbasic, S::kNonbasic};
    ASSERT_EQ(layer.start(t.p.view(), t.box(), seed, t.point()).event, LayerEvent::kDone);
    ASSERT_EQ(layer.exchange({2, 6}, t.point()).event, LayerEvent::kDone);
    ASSERT_EQ(layer.factor().updates(), 1);
    const LayerOutcome out = layer.exchange({1, 3, true}, t.point());
    ASSERT_EQ(out.event, LayerEvent::kRepaired);
    ASSERT_EQ(out.repaired.size(), 1u);
    EXPECT_TRUE(out.repaired[0].label == 0 || out.repaired[0].label == 3);
    EXPECT_LT(out.repaired[0].row, 2);
    EXPECT_EQ(layer.state(6), S::kBasic);
    EXPECT_TRUE(sigma_min_at_least(t.p.basis(layer.labels()), 3, 0.3));
    check_solve(t, layer);
}

TEST(BasisLayer, AReadingOnRequestIsMadeOncePerBasis) {
    Scene t(Problem::from_rows({{2.0, 1.0, 1.0}, {1.0, 3.0, 1.0}}));
    BasisLayer layer;
    const States seed{S::kBasic, S::kBasic, S::kNonbasic, S::kNonbasic, S::kNonbasic};
    ASSERT_EQ(layer.start(t.p.view(), t.box(), seed, t.point()).event, LayerEvent::kDone);
    ASSERT_EQ(layer.exchange({0, 2}, t.point()).event, LayerEvent::kDone);
    const BasisCounters &c = layer.factor().counters();
    for (int k = 0; k < 2; ++k) { // on updated factors, then on the fresh ones it made
        const LayerOutcome out = layer.read_rank(t.point());
        EXPECT_EQ(out.event, LayerEvent::kDone);
        EXPECT_EQ(out.refactorized, k == 0);
        EXPECT_EQ(c.rank_factorizations, 1);
        EXPECT_EQ(c.working_factorizations, 2);
    }
}

// ---- repair ------------------------------------------------------------------------------------

TEST(BasisLayer, NearSingularBasesAreRepairedAtThePublishedTolerance) {
    struct Case {
        double gap;
        bool repaired;
    };
    for (const auto &[gap, repaired] : {Case{0x1p-29, false}, Case{0x1p-35, true},
                                        Case{0x1p-39, true}}) { // 1.9e-9, 2.9e-11, 1.8e-12
        Scene t(Problem::from_rows({{1.0, 1.0}, {1.0, 1.0 + gap}}));
        EXPECT_TRUE(sigma_min_at_least(t.p.basis(std::vector<Index>{0, 1}), 2, 0.49 * gap));
        EXPECT_FALSE(sigma_min_at_least(t.p.basis(std::vector<Index>{0, 1}), 2, 0.51 * gap));
        BasisLayer layer;
        const LayerOutcome out =
            layer.start(t.p.view(), t.box(),
                        States{S::kBasic, S::kBasic, S::kNonbasic, S::kNonbasic}, t.point());
        EXPECT_EQ(out.event, repaired ? LayerEvent::kRepaired : LayerEvent::kDone) << gap;
        EXPECT_EQ(sigma_min_at_least(t.p.basis(layer.labels()), 2, 0.5), repaired);
        check_solve(t, layer);
    }
}

// Partial pivoting takes the tiny column 0 first and flags it on row 0; replacing it there leaves
// the dependent rows 1 to 3 and needs a second round. The rank-revealing flags do it in one.
TEST(BasisLayer, TheRankFactorizationsFlagsRepairInOneRound) {
    Scene t(Problem::from_rows(
        {{1.7192274887654136e-12, 1.1848781644470021, -1.3492146808067595, 0.72907542699189432},
         {1.1733205910343081e-12, -0.66556355836384296, 0.96161656219150915, 1.721528015315954},
         {1.0434957592031759e-12, -1.4003775278565207, 1.9011327969913026, 1.7990386594880892},
         {0.0, -2.0659410862203638, 2.8627493591828115, 3.5205666748040434}}));
    BasisLayer layer;
    States seed(8, S::kNonbasic);
    std::fill(seed.begin(), seed.begin() + 4, S::kBasic);
    const LayerOutcome out = layer.start(t.p.view(), t.box(), seed, t.point());
    ASSERT_EQ(out.event, LayerEvent::kRepaired);
    ASSERT_EQ(out.repaired.size(), 1u);
    EXPECT_EQ(out.repaired[0].label, 0);
    EXPECT_NE(out.repaired[0].row, 0);
    EXPECT_EQ(layer.counters().repair_readings, 1);
    EXPECT_TRUE(sigma_min_at_least(t.p.basis(layer.labels()), 4, 0.01));
    check_solve(t, layer);
}

TEST(BasisLayer, ASingularInheritedBasisIsRepairedByRelabelling) {
    // x0 and x1 are parallel; row 1 is nonbasic, row 0's slack superbasic.
    Scene t(Problem::from_rows({{1.0, 2.0}, {2.0, 4.0}}));
    BasisLayer layer;
    const States seed{S::kBasic, S::kBasic, S::kSuperbasic, S::kNonbasic};
    const std::vector<double> x = t.x;
    const LayerOutcome out = layer.start(t.p.view(), t.box(), seed, t.point());
    ASSERT_EQ(out.event, LayerEvent::kRepaired);
    ASSERT_EQ(out.repaired.size(), 1u);
    const Repaired r = out.repaired.front();
    EXPECT_EQ(layer.state(r.label), S::kSuperbasic);
    EXPECT_EQ(layer.state(t.p.slack(r.row)), S::kBasic);
    EXPECT_EQ(r.slack_before, r.row == 0 ? S::kSuperbasic : S::kNonbasic);
    // A superbasic slack swaps with the column; a nonbasic one adds a superbasic.
    EXPECT_EQ(layer.superbasics(), r.row == 0 ? 1 : 2);
    EXPECT_EQ(layer.repair_removals(r.label), 1);
    EXPECT_EQ(layer.counters().repair_events, 1);
    EXPECT_EQ(t.x, x);
    check_solve(t, layer);

    // The same repair over the caller's limit ends the solve.
    BasisLayer limited;
    const LayerOutcome end = limited.start(t.p.view(), t.box(), seed, t.point(), 0);
    EXPECT_EQ(end.event, LayerEvent::kStatus);
    EXPECT_EQ(end.reason, BasisReason::kRepairNsCap);
    EXPECT_FALSE(limited.factor().usable());
}

TEST(BasisLayer, ARefutedBasisLosesAColumnAndASecondRemovalBarsIt) {
    Scene t(Problem::from_rows({{3.0}}));
    BasisLayer layer;
    ASSERT_EQ(layer.start(t.p.view(), t.box(), States{S::kBasic, S::kNonbasic}, t.point()).event,
              LayerEvent::kDone);
    for (int k = 1; k <= 2; ++k) {
        const LayerOutcome out = layer.repair_refuted(t.point());
        ASSERT_EQ(out.event, LayerEvent::kRepaired);
        EXPECT_EQ(out.repaired, (std::vector<Repaired>{{0, 0, S::kNonbasic}}));
        EXPECT_EQ(layer.repair_removals(0), k);
        EXPECT_EQ(layer.entry_allowed(0), k < 2);
        if (k == 1) {
            // Ordinary exchanges in and out are neither counted nor limited.
            for (Index cycle = 1; cycle <= 4; ++cycle) {
                ASSERT_EQ(layer.exchange({1, 0}, t.point()).event, LayerEvent::kDone);
                EXPECT_EQ(layer.counters().repair_reentry, cycle);
                if (cycle < 4) {
                    ASSERT_EQ(layer.exchange({0, 1}, t.point()).event, LayerEvent::kDone);
                }
            }
            EXPECT_EQ(layer.repair_removals(0), 1);
        }
    }
    EXPECT_EQ(layer.counters().repair_events, 2); // twice the number of structurals
#ifdef NDEBUG
    EXPECT_EQ(layer.exchange({1, 0}, t.point()).reason, BasisReason::kLuContractViolation);
#else
    EXPECT_DEATH((void)layer.exchange({1, 0}, t.point()), "partition");
#endif
    EXPECT_EQ(layer.counters().repair_recurrence, 1);
    EXPECT_EQ(layer.end_barred().reason, BasisReason::kRepairBarred);
    EXPECT_EQ(layer.factor().counters().repair_barred, 1);
    // A new solve forgets the removals.
    ASSERT_NE(layer.start(t.p.view(), t.box(), States{S::kBasic, S::kNonbasic}, t.point()).event,
              LayerEvent::kStatus);
    EXPECT_TRUE(layer.entry_allowed(0));
}

// ---- certified bounds --------------------------------------------------------------------------

void expect_true_bound(const Problem &p, const BasisLayer &layer) {
    const CertifiedBound &b = layer.factor().certified_bound();
    ASSERT_TRUE(b.defined());
    EXPECT_GT(b.sigma_lo, 0.0);
    EXPECT_TRUE(sigma_min_at_least(p.basis(layer.labels()), p.m, b.sigma_lo));
}

TEST(BasisLayer, BoundsAreLookedForOnlyOnRequest) {
    Scene t(Problem::from_rows({{2.0, 0.0, 1.0}, {1.0, 3.0, 0.0}}));
    const States seed{S::kBasic, S::kBasic, S::kNonbasic, S::kNonbasic, S::kNonbasic};
    BasisLayer layer;
    ASSERT_EQ(layer.start(t.p.view(), t.box(), seed, t.point()).event, LayerEvent::kDone);
    ASSERT_EQ(layer.refactorize(t.point(), 2).event, LayerEvent::kDone);
    ASSERT_EQ(layer.exchange({1, 2}, t.point()).event, LayerEvent::kDone);
    EXPECT_EQ(layer.factor().counters().reading_solves, 0);
    EXPECT_FALSE(layer.factor().certified_bound().defined());
    // One for a caller that asks, on updated factors.
    ASSERT_EQ(layer.certify(t.point()).event, LayerEvent::kDone);
    EXPECT_EQ(layer.factor().certified_bound().source, BoundSource::kReading);
    EXPECT_EQ(layer.factor().counters().reading_solves, 2);
    expect_true_bound(t.p, layer);
    ASSERT_EQ(layer.certify(t.point()).event, LayerEvent::kDone);
    EXPECT_EQ(layer.factor().counters().reading_solves, 2);

    // Of the layer's own accord: at the start, along an exchange, at fresh factors.
    layer.certify_bounds(true);
    ASSERT_EQ(layer.start(t.p.view(), t.box(), seed, t.point()).event, LayerEvent::kDone);
    EXPECT_EQ(layer.factor().certified_bound().source, BoundSource::kReading);
    expect_true_bound(t.p, layer);
    ASSERT_EQ(layer.exchange({1, 2}, t.point()).event, LayerEvent::kDone);
    EXPECT_EQ(layer.factor().certified_bound().source, BoundSource::kExchange);
    EXPECT_EQ(layer.factor().counters().reading_solves, 7);
    expect_true_bound(t.p, layer);
    ASSERT_EQ(layer.refactorize(t.point()).event, LayerEvent::kDone);
    EXPECT_EQ(layer.factor().counters().certified_readings, 3); // the better of the two is kept
    EXPECT_EQ(layer.factor().counters().reading_solves, 9);
    expect_true_bound(t.p, layer);
    // And no more.
    layer.certify_bounds(false);
    const Index solves = layer.factor().counters().reading_solves;
    ASSERT_EQ(layer.exchange({2, 1}, t.point()).event, LayerEvent::kDone);
    EXPECT_FALSE(layer.factor().certified_bound().defined());
    EXPECT_EQ(layer.factor().counters().reading_solves, solves);
    // Vectors of a wrong size are refused though nothing would read them.
    const std::vector<double> three(3);
    Exchange misfit{1, 2};
    misfit.column = three;
    EXPECT_THROW((void)layer.exchange(misfit, t.point()), std::invalid_argument);
    misfit.column = {};
    misfit.row = three;
    EXPECT_THROW((void)layer.exchange(misfit, t.point()), std::invalid_argument);
}

// The library itself calls the exchange singular. Its new basis has a bound all the same, and is
// repaired all the same; the repaired basis has a bound of its own.
TEST(BasisLayer, ASingularExchangeWithABoundIsRepaired) {
    Scene t(Problem::from_rows({{1.0, 0.0, 1e-11}, {0.0, 1.0, 1.0}}));
    BasisLayer layer;
    layer.certify_bounds(true);
    const States seed{S::kBasic, S::kBasic, S::kNonbasic, S::kNonbasic, S::kNonbasic};
    ASSERT_EQ(layer.start(t.p.view(), t.box(), seed, t.point()).event, LayerEvent::kDone);
    const LayerOutcome out = layer.exchange({0, 2}, t.point());
    ASSERT_EQ(out.event, LayerEvent::kRepaired);
    EXPECT_TRUE(out.committed);
    ASSERT_EQ(out.repaired.size(), 1u);
    EXPECT_EQ(out.repaired[0].row, 0);
    EXPECT_EQ(layer.factor().counters().bounds_followed, 1);
    EXPECT_EQ(layer.factor().certified_bound().source, BoundSource::kReading);
    EXPECT_GT(layer.factor().certified_bound().sigma_lo, 0.1);
    EXPECT_EQ(layer.factor().evidence(), RankEvidence::kCertified);
    expect_true_bound(t.p, layer);
    check_solve(t, layer);
}

TEST(BasisLayer, SolutionsPassedWithAnExchangeSaveSolvesAndABadOneCostsAReading) {
    Scene t(Problem::from_rows({{2.0, 0.0, 1.0}, {1.0, 3.0, 0.0}}));
    const States seed{S::kBasic, S::kBasic, S::kNonbasic, S::kNonbasic, S::kNonbasic};
    const std::vector<double> good{0.5, -1.0 / 6.0};
    const std::vector<double> row{-1.0 / 6.0, 1.0 / 3.0};
    const std::vector<double> bad{5.0, 7.0};
    for (const bool wrong : {false, true}) {
        SCOPED_TRACE(wrong);
        BasisLayer layer;
        layer.certify_bounds(true);
        ASSERT_EQ(layer.start(t.p.view(), t.box(), seed, t.point()).event, LayerEvent::kDone);
        ASSERT_EQ(layer.labels()[0], 0);
        ASSERT_EQ(layer.factor().counters().reading_solves, 2);
        Exchange e{1, 2};
        e.column = wrong ? bad : good;
        e.row = row;
        ASSERT_EQ(layer.exchange(e, t.point()).event, LayerEvent::kDone);
        const CertifiedBound &b = layer.factor().certified_bound();
        EXPECT_EQ(b.source, wrong ? BoundSource::kReading : BoundSource::kExchange);
        EXPECT_EQ(b.reading, wrong ? 2 : 1);
        EXPECT_EQ(layer.factor().counters().reading_solves, wrong ? 5 : 3);
        EXPECT_NEAR(b.phi_hi, 6.0, 1e-9);
        expect_true_bound(t.p, layer);
        const std::vector<double> three(3);
        Exchange misfit{2, 1};
        misfit.column = three;
        EXPECT_THROW((void)layer.exchange(misfit, t.point()), std::invalid_argument);
        misfit.column = {};
        misfit.row = three;
        EXPECT_THROW((void)layer.exchange(misfit, t.point()), std::invalid_argument);
        EXPECT_EQ(layer.state(2), S::kBasic);
    }
}

// A solve with bounds from its first basis to its last: whatever the layer does in between, a bound
// that is there is the present basis's.
TEST(BasisLayer, BoundsHoldThroughoutChainsOfExchanges) {
    Draw draw(20261222);
    Index exchanges = 0;
    Index bounded = 0;
    Index carried = 0;
    Index repairs = 0;
    for (int trial = 0; trial < 80; ++trial) {
        const Index m = 2 + draw.below(6);
        const Index n = m + draw.below(6);
        Scene t(hven::basis_test::random_problem(draw, m, n, 45));
        BasisOptions opt;
        opt.max_updates = 8;
        opt.certify_always = trial % 2 == 0;
        BasisLayer layer(opt);
        layer.certify_bounds(true);
        States seed(static_cast<std::size_t>(n + m), S::kNonbasic);
        for (Index i = 0; i < m; ++i) {
            seed[static_cast<std::size_t>(n + i)] = S::kBasic;
        }
        ASSERT_EQ(layer.start(t.p.view(), t.box(), seed, t.point()).event, LayerEvent::kDone);
        expect_true_bound(t.p, layer);
        for (int step = 0; step < 40; ++step) {
            SCOPED_TRACE(testing::Message() << "trial " << trial << " step " << step);
            ASSERT_NE(layer.maintain(t.point()).event, LayerEvent::kStatus);
            const Index q = draw.below(n + m);
            const Index r = draw.below(m);
            if (layer.state(q) == S::kBasic || !layer.entry_allowed(q)) {
                continue;
            }
            const auto size = static_cast<std::size_t>(m);
            const std::vector<double> column = t.p.basis(std::vector<Index>{q});
            std::vector<double> d(size);
            ASSERT_EQ(layer.solve(t.point(), {column.data(), size}, d).event, LayerEvent::kDone);
            if (!(std::fabs(d[static_cast<std::size_t>(r)]) > 1e-9)) {
                continue;
            }
            std::vector<double> unit(size, 0.0);
            unit[static_cast<std::size_t>(r)] = 1.0;
            std::vector<double> y(size);
            const Index leaving = layer.labels()[static_cast<std::size_t>(r)];
            ASSERT_EQ(layer.solve_transpose(t.point(), unit, y).event, LayerEvent::kDone);
            Exchange e{leaving, q};
            // A solve that made new factors may have moved the positions.
            if (step % 2 == 0 && layer.labels()[static_cast<std::size_t>(r)] == leaving) {
                e.column = d;
                e.row = y;
            }
            const LayerOutcome out = layer.exchange(e, t.point());
            ASSERT_NE(out.event, LayerEvent::kStatus) << to_string(out.reason);
            ASSERT_EQ(layer.violation(), "");
            ++exchanges;
            repairs += out.event == LayerEvent::kRepaired ? 1 : 0;
            if (layer.factor().certified_bound().defined()) {
                ++bounded;
                expect_true_bound(t.p, layer);
            }
            check_solve(t, layer);
        }
        // The next problem has the same labels, and rows on another scale.
        Scene next = t;
        for (std::size_t k = 0; k < next.p.value.size(); ++k) {
            next.p.value[k] *= next.p.row[k] % 2 == 0 ? 0.5 : 1.0;
        }
        for (Index l = 0; l < n + m; ++l) {
            seed[static_cast<std::size_t>(l)] = layer.state(l);
        }
        const Index before = layer.factor().counters().bounds_carried;
        ASSERT_NE(layer.start(next.p.view(), next.box(), seed, next.point()).event,
                  LayerEvent::kStatus);
        carried += layer.factor().counters().bounds_carried - before;
        if (layer.factor().certified_bound().defined()) {
            expect_true_bound(next.p, layer);
        }
    }
    EXPECT_GE(exchanges, 600);
    EXPECT_GE(bounded, exchanges * 9 / 10);
    EXPECT_GE(carried, 60);
    RecordProperty("repairs", static_cast<int>(repairs));
}

TEST(BasisLayer, ANewSolveStartsFromTheOldBoundWhereAReadingCostsTooMuch) {
    BasisOptions opt;
    opt.reading_fraction = 0.02;
    opt.reading_allowance = 0;
    BasisLayer layer(opt);
    layer.certify_bounds(true);
    Scene t(Problem::from_rows({{2.0, 0.0, 1.0}, {1.0, 3.0, 0.0}}));
    const States seed{S::kBasic, S::kBasic, S::kNonbasic, S::kNonbasic, S::kNonbasic};
    ASSERT_EQ(layer.start(t.p.view(), t.box(), seed, t.point()).event, LayerEvent::kDone);
    // A hundred solves pay for the two of a reading. The next solve starts with a few.
    std::vector<double> y(2);
    for (int k = 0; k < 100; ++k) {
        ASSERT_EQ(layer.solve_transpose(t.point(), std::vector<double>{1.0, 1.0}, y).event,
                  LayerEvent::kDone);
    }
    ASSERT_EQ(layer.certify(t.point()).event, LayerEvent::kDone);
    EXPECT_EQ(layer.factor().certified_bound().source, BoundSource::kReading);
    const Scene next(Problem::from_rows({{8.0, 0.0, 4.0}, {1.0, 3.0 + 1e-7, 0.0}}));
    ASSERT_EQ(layer.start(next.p.view(), next.box(), seed, next.point()).event, LayerEvent::kDone);
    EXPECT_EQ(layer.factor().certified_bound().source, BoundSource::kNewData);
    EXPECT_EQ(layer.factor().certified_bound().reading, 1);
    EXPECT_EQ(layer.factor().counters().reading_solves, 2);
    expect_true_bound(next.p, layer);
}

TEST(BasisLayer, ABasisThatAReadingRefutesIsRepaired) {
    // The triangle of ones and minus ones: no factorization flags it, and its smallest singular
    // value is about 2^-40.
    const Index m = 42;
    std::vector<std::vector<double>> rows(m, std::vector<double>(m, 0.0));
    for (std::size_t i = 0; i < rows.size(); ++i) {
        rows[i][i] = 1.0;
        std::fill(rows[i].begin() + static_cast<std::ptrdiff_t>(i) + 1, rows[i].end(), -1.0);
    }
    const Scene t(Problem::from_rows(rows));
    States seed(static_cast<std::size_t>(2 * m), S::kNonbasic);
    std::fill(seed.begin(), seed.begin() + m, S::kBasic);
    BasisOptions opt;
    opt.certify_always = true;
    for (const bool on : {false, true}) {
        SCOPED_TRACE(on);
        BasisLayer layer(opt);
        layer.certify_bounds(on);
        LayerOutcome out = layer.start(t.p.view(), t.box(), seed, t.point());
        if (!on) {
            ASSERT_EQ(out.event, LayerEvent::kDone);
            out = layer.certify(t.point());
        }
        ASSERT_EQ(out.event, LayerEvent::kRepaired);
        EXPECT_FALSE(out.repaired.empty());
        EXPECT_EQ(layer.violation(), "");
        EXPECT_GE(layer.factor().counters().readings_refuted, 1);
        ASSERT_TRUE(layer.factor().certified_bound().defined());
        check_solve(t, layer);
        // The repaired basis has a bound, and a second attempt finds nothing to do.
        EXPECT_EQ(layer.certify(t.point()).event, LayerEvent::kDone);
    }
    // The repair counts against the superbasic limit like any other, where it frees a variable.
    Scene free = t;
    for (Index j = 0; j < m; ++j) {
        free.free(j);
    }
    BasisLayer layer(opt);
    layer.certify_bounds(true);
    const LayerOutcome out = layer.start(free.p.view(), free.box(), seed, free.point(), 0);
    EXPECT_EQ(out.event, LayerEvent::kStatus);
    EXPECT_EQ(out.reason, BasisReason::kRepairNsCap);
}

TEST(BasisLayer, APointThatOverflowsEndsTheSolve) {
    Scene t(Problem::from_rows({{1e10, 1.0}}));
    BasisLayer layer;
    ASSERT_EQ(
        layer.start(t.p.view(), t.box(), States{S::kNonbasic, S::kNonbasic, S::kBasic}, t.point())
            .event,
        LayerEvent::kDone);
    t.x[0] = 1e300;
    const LayerOutcome out = layer.refactorize(t.point());
    EXPECT_EQ(out.event, LayerEvent::kStatus);
    EXPECT_EQ(out.reason, BasisReason::kNonfiniteSolve);
    EXPECT_FALSE(layer.factor().usable());
    t.x[0] = kInf;
    EXPECT_EQ(layer.refactorize(t.point()).reason, BasisReason::kNonfiniteSolve);
}

TEST(BasisLayer, ACallersOwnStatusIsCountedAndTouchesNothing) {
    const Scene t(Problem::from_rows({{2.0, 1.0}}));
    BasisLayer layer;
    ASSERT_EQ(
        layer.start(t.p.view(), t.box(), States{S::kBasic, S::kNonbasic, S::kNonbasic}, t.point())
            .event,
        LayerEvent::kDone);
    EXPECT_THROW((void)layer.end_solve(BasisReason::kNone), std::invalid_argument);
    for (const BasisReason reason :
         {BasisReason::kNonfiniteSolve, BasisReason::kRowResidual, BasisReason::kTerminalResidual,
          BasisReason::kNonfiniteSolve}) {
        const LayerOutcome out = layer.end_solve(reason);
        EXPECT_EQ(out.event, LayerEvent::kStatus);
        EXPECT_EQ(out.reason, reason);
        EXPECT_TRUE(out.from_position.empty());
    }
    const BasisCounters &c = layer.factor().counters();
    EXPECT_EQ(c.nonfinite_solve, 2);
    EXPECT_EQ(c.row_residual, 1);
    EXPECT_EQ(c.terminal_residual, 1);
    EXPECT_EQ(c.repair_barred, 0);
    EXPECT_EQ(layer.state(0), S::kBasic);
    EXPECT_EQ(layer.violation(), "");
    check_solve(t, layer);
}

TEST(BasisLayer, ASolveOnGoodFactorsDoesNotReadThePoint) {
    Scene t(Problem::from_rows({{2.0, 1.0}}));
    BasisLayer layer;
    ASSERT_EQ(
        layer.start(t.p.view(), t.box(), States{S::kBasic, S::kNonbasic, S::kNonbasic}, t.point())
            .event,
        LayerEvent::kDone);
    t.x[1] = kInf;
    std::vector<double> y(1);
    EXPECT_EQ(layer.solve(t.point(), std::vector<double>{4.0}, y).event, LayerEvent::kDone);
    EXPECT_EQ(y[0], 2.0);
    EXPECT_EQ(layer.solve_transpose(t.point(), std::vector<double>{4.0}, y).event,
              LayerEvent::kDone);
    EXPECT_EQ(y[0], 2.0);
}

} // namespace

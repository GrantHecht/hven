// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// test_qpd_walk_seam.cpp -- QPD R1a's closing flag as the WALK itself lived it, on the walk seam
// (docs/testing.md). The ordinary suite (tests/qp/test_degeneracy_bands.cpp) reads counters; a
// counter incremented inside the branch a mutation changes cannot kill that mutation. These tests
// read what the engine did instead: at the end of each ordinary pass the walk's record carries the
// closing flag (after the event clear) and the size of the point memory.
//
// The scenario is qpd_closing_scenario() (qp/support/qpd_scenarios.h), hand-derived: pass 1
// re-picks the lower bound of x0 over row 0 and flags (the equality is tracked), pass 2 is the
// flagged pass that closes the residual (x1 moves 1e-8, x2 moves 0.5) and completes with alpha = 1,
// pass 3 is the KKT point.

#include <vector>

#include <gtest/gtest.h>

#include <hven/detail/qp/walk/walk_engine.h>

#include "qp/support/qpd_scenarios.h"

using namespace hven;
using Obs = hven::detail::testing::QpWalkObserver;
using Record = hven::detail::testing::QpWalkMinorRecord;
using hven::test_support::qpd_closing_options;
using hven::test_support::qpd_closing_scenario;
using hven::test_support::qpd_exhaustion_scenario;
using hven::test_support::qpd_refused_closing_scenario;

namespace {

struct Walk {
    detail::QpSolution solution;
    std::vector<Record> records;
};

Walk observed(const QpOptions &o, const detail::QpProblem &qp = qpd_closing_scenario()) {
    Obs::reset();
    Obs::active = true;
    Walk w;
    w.solution = detail::QpEngine(o, 0, hven::linear::DensePolicy::kNever).solve(qp);
    w.records = Obs::records;
    Obs::active = false;
    Obs::reset();
    return w;
}

} // namespace

// Killer of M-A2-1 (the flag suppresses the point-memory clear again), M1a-9 (a bound re-pick is
// not flagged) and the band_pass_end site (the event clear). The re-pick pass ends flagged with the
// pin in the point memory (it entered at the new point, after the step's clear); the flagged pass
// that moves clears the memory like any moving step (QPD-A2: the memory is per point) and,
// completing with alpha = 1, ends with the flag cleared.
TEST(QpdWalkSeam, ClosingFlagLifetime) {
    const Walk w = observed(qpd_closing_options(true));
    ASSERT_EQ(w.solution.status, QpStatus::kOptimal);
    std::vector<const Record *> passes;
    for (const Record &r : w.records) {
        if (r.band_active_end >= 0) {
            passes.push_back(&r);
        }
    }
    ASSERT_GE(passes.size(), 2U);
    const Record &repick = *passes[0];
    EXPECT_EQ(repick.block, detail::testing::QpWalkBlock::kBound);
    EXPECT_EQ(repick.block_index, 0);
    EXPECT_EQ(repick.band_active_end, 1);
    EXPECT_GE(repick.pt_memory_end, 1);

    const Record &closing = *passes[1];
    EXPECT_EQ(closing.block, detail::testing::QpWalkBlock::kNone);
    EXPECT_GT(closing.dx_inf, 0.0); // the step that closes the residual moves
    EXPECT_EQ(closing.pt_memory_end, 0) << "a flagged moving step clears the memory (QPD-A2)";
    EXPECT_EQ(closing.band_active_end, 0) << "the full step ends the flag";
    EXPECT_EQ(passes.size(), 2U);
}

// The same QP with R1a off: nothing is flagged on any pass.
TEST(QpdWalkSeam, FlagOffWhenOptionOff) {
    const Walk w = observed(qpd_closing_options(false));
    for (const Record &r : w.records) {
        if (r.band_active_end >= 0) {
            EXPECT_EQ(r.band_active_end, 0);
        }
    }
}

// S-1 (C620) site B1 on the walk's own records (qpd_refused_closing_scenario, qpd_scenarios.h): the
// two adds of row 0 -- the ordinary closing re-pick (minor 3) and THE REFUSED-BLOCKER EXCHANGE's
// restore of it (minor 8) -- each end FLAGGED; the pass between them (the bound x1, minor 6) ends
// unflagged. Killer of M1a-18 and M1a-13: without the note the restore's commit sets nothing and
// minor 8 ends unflagged.
TEST(QpdWalkSeam, RefusedRestoreEndsFlagged) {
    QpOptions o;
    o.degeneracy_ratio_band = true;
    const Walk w = observed(o, qpd_refused_closing_scenario());
    ASSERT_EQ(w.solution.status, QpStatus::kOptimal);
    ASSERT_EQ(w.solution.counters.dep_refused_exchanges, 1);
    std::vector<const Record *> row0;
    Index repairs_between = 0;
    for (const Record &r : w.records) {
        if (r.action == detail::testing::QpWalkAction::kAdd &&
            r.block == detail::testing::QpWalkBlock::kIneq && r.block_index == 0) {
            row0.push_back(&r);
        }
        if (row0.size() == 1 && r.action == detail::testing::QpWalkAction::kRankRepair) {
            ++repairs_between;
        }
    }
    ASSERT_EQ(row0.size(), 2U);
    EXPECT_EQ(row0[0]->minor, 3);
    EXPECT_EQ(row0[1]->minor, 8);
    EXPECT_EQ(repairs_between, 2); // released by the first repair; the second is the miss
    EXPECT_EQ(row0[0]->band_active_end, 1);
    EXPECT_EQ(row0[1]->dx_inf, 0.0) << "the restore takes the refused row's own zero-motion step";
    EXPECT_EQ(row0[1]->band_active_end, 1) << "the restore's commit is a closing commit";
}

// S-1 (C620): the lifetime budget runs out in the engine (qpd_exhaustion_scenario's ledger). Row 4
// is added seven times at the start of the walk (minors 3, 9, 11, 13, 15, 17, 19); the first six
// adds end flagged and the seventh -- the 24th unit, 2 (n + mi) with n = 3, mi = 9 -- exhausts the
// budget, so it ends unflagged and no later pass is flagged. Killer of M1a-19 and M1a-20 (a larger
// budget leaves minor 19 flagged).
TEST(QpdWalkSeam, BudgetExhaustsOnTheLedger) {
    QpOptions o;
    o.degeneracy_ratio_band = true;
    const Walk w = observed(o, qpd_exhaustion_scenario());
    EXPECT_EQ(w.solution.counters.band_budget_exhausted, 1);
    std::vector<const Record *> row4;
    for (const Record &r : w.records) {
        if (r.action == detail::testing::QpWalkAction::kAdd &&
            r.block == detail::testing::QpWalkBlock::kIneq && r.block_index == 4 && r.minor <= 24) {
            row4.push_back(&r);
        }
    }
    // QPD-A2: the flagged steps of passes 3, 5 and 7 move (dx 3e-9, 3e-9, 2.2e-8 > step_tol), so
    // their point memory clears; the zero-motion add / rank-repair cycle of row 4 then runs at
    // passes 11-24 (it ran at 9-19 when v3.1 kept the memory through flagged moves).
    ASSERT_EQ(row4.size(), 9U);
    const Index minors[] = {3, 7, 12, 14, 16, 18, 20, 22, 24};
    for (std::size_t k = 0; k < row4.size(); ++k) {
        EXPECT_EQ(row4[k]->minor, minors[k]);
        EXPECT_EQ(row4[k]->band_active_end, k + 1 < row4.size() ? 1 : 0) << "add " << k;
    }
    for (const Record &r : w.records) {
        if (r.minor > 24 && r.band_active_end >= 0) {
            EXPECT_EQ(r.band_active_end, 0)
                << "minor " << r.minor << ": exhausted means never flagged again";
        }
    }
}


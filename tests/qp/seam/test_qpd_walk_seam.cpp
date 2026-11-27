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

namespace {

struct Walk {
    detail::QpSolution solution;
    std::vector<Record> records;
};

Walk observed(const QpOptions &o) {
    Obs::reset();
    Obs::active = true;
    Walk w;
    w.solution =
        detail::QpEngine(o, 0, hven::linear::DensePolicy::kNever).solve(qpd_closing_scenario());
    w.records = Obs::records;
    Obs::active = false;
    Obs::reset();
    return w;
}

} // namespace

// Killer of M1a-6 (the flag does not suppress the point-memory clear), M1a-9 (a bound re-pick is
// not flagged) and the band_pass_end site (the event clear). The re-pick pass ends flagged with the
// pin in the point memory; the flagged pass that moves keeps the memory (the flag suppresses the
// clear a moving step would otherwise do) and, completing with alpha = 1, ends with the flag
// cleared.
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
    EXPECT_GE(closing.pt_memory_end, 1) << "the flagged moving step must not clear the memory";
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

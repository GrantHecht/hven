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

#include <algorithm>
#include <cmath>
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
    w.solution =
        detail::QpEngine(o, 0, hven::linear::DensePolicy::kNever, hven::detail::QpExperimental{})
            .solve(qp);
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
    ASSERT_EQ(w.solution.counters.diagnostics.dep_refused_exchanges, 1);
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
    EXPECT_EQ(w.solution.counters.diagnostics.band_budget_exhausted, 1);
    std::vector<const Record *> row4;
    for (const Record &r : w.records) {
        if (r.action == detail::testing::QpWalkAction::kAdd &&
            r.block == detail::testing::QpWalkBlock::kIneq && r.block_index == 4 && r.minor <= 24) {
            row4.push_back(&r);
        }
    }
    // QPD-A2: the flagged steps of passes 3, 5 and 7 move (dx 3e-9, 3e-9, 2.2e-8 > step_tol), so
    // their point memory clears; the zero-motion add / rank-repair cycle of row 4 then runs at
    // passes 11-24 (it ran at 9-19 when v3.1 kept the memory through flagged moves). These minors
    // are a SNAPSHOT read off the walk's records under A2 (rider R5), not hand-derived; what the
    // mutants M1a-19 / M1a-20 move -- the unit that exhausts -- is fixed by 2 (n + mi) = 24.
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

// QPD rider R1, restated per riders N1/N2: a REPAIR-LOOP / L1 CHARACTERIZATION, not evidence for
// the no-remedy ruling (that rests on the decision-level proxy of design section 4.4; the billed
// member below already exits in the worst class, kNumericalError, so this family cannot show a
// worse one). qpd_exhaustion_scenario with b4 moved around the loop point's computed Aix_4. Row 4
// is
// (-3e-6, 0, 0): its Aix_4 = fl(-3e-6 x0) is ONE rounded product, the same in every build, so b4 is
// CALIBRATED here, not hard-coded: to a fixed point of b4 -> Aix_4 at the loop a free walk reaches
// with that b4 (it ends at the dead end from that point with zero motion), found by iteration: the
// iterate comes from the sparse backend and its last digits are the backend's (rider N1). Members
// b4 = Aix_4 + {0, 1, 4} ulps; at the loop the re-add of row 4 has alpha = 0, so rho = b4 - Aix_4
// against phi + E ~ 1.5-3 ulps of Aix_4 (E = gamma_3 |a_4 x| (1 + gamma_12)): 0 and 1 ulp are FREE
// (exact tie, demoted), 4 ulps is BILLED. Each member's class is CONFIRMED from the walk's records
// (a billed re-add ends flagged) before the family is asserted. Each member's walk must end at the
// same loop point (the fixed point, re-read). What every member shows: from the first repair the
// walk sits at one point (the memory never clears) where the dead-end rank repair releases row 4
// again and again and the ratio test re-adds it -- a member released, re-entered and released again
// at one point, so v3.1's L1 is false -- and the per-solve kRankRepairBudget = 8 ends the loop
// (killer of M-R1-1, a ninth repair). All members, and R (band off), end kNumericalError with one
// dependent-blocker termination and no cap. MEASURED, a snapshot characterization.
namespace {
double r1_aix4(const detail::QpSolution &s) { return -3.0000000000000001e-06 * s.x(0); }

struct R1Loop {
    Index repairs = 0; // kRankRepair records
    Index readds = 0;  // zero-step adds of row 4 after the first repair
    Index flagged = 0; // of those, the ones that end flagged (billed)
    bool one_point = true;
};

R1Loop r1_loop(const std::vector<Record> &recs) {
    R1Loop l;
    std::size_t first = recs.size();
    std::size_t last = 0;
    for (std::size_t k = 0; k < recs.size(); ++k) {
        if (recs[k].action == detail::testing::QpWalkAction::kRankRepair) {
            first = std::min(first, k);
            last = k;
            ++l.repairs;
        }
    }
    for (std::size_t k = first; k < recs.size(); ++k) {
        const Record &r = recs[k];
        if (r.action == detail::testing::QpWalkAction::kAdd &&
            r.block == detail::testing::QpWalkBlock::kIneq && r.block_index == 4 &&
            r.dx_inf == 0.0) {
            ++l.readds;
            l.flagged += r.band_active_end == 1 ? 1 : 0;
        }
        // One point from the first repair to the last: nothing moves, the memory never clears.
        if (k <= last && (r.dx_inf > 0.0 || r.pt_memory_end == 0)) {
            l.one_point = false;
        }
    }
    return l;
}
} // namespace

TEST(QpdWalkSeam, R1RepairLoopCharacterization) {
    QpOptions o;
    o.degeneracy_ratio_band = true;
    // Calibration: b4 at a FIXED POINT of b4 -> Aix_4(loop(b4)). The loop's iterate moves weakly
    // with b4 (slope ~1e-4 measured), so iterate b4 <- Aix_4 at the walk's exit, starting 1e-6
    // relative below the reference build's fixed point 0x1.4ed780fd43f46p-44: from below, every
    // iterate leaves row 4 slack 0 at the loop (an exact tie, free), so every walk ends at its
    // loop point, and the iterates increase to the fixed point. At it, b4 equals the loop's own
    // Aix_4, whatever the backend's last digits.
    double aix4 = 0x1.4ed780fd43f46p-44 * (1.0 - 1e-6);
    bool fixed = false;
    for (int it = 0; it < 20 && !fixed; ++it) {
        detail::QpProblem probe = qpd_exhaustion_scenario();
        probe.bi(4) = aix4;
        const Walk wp = observed(o, probe);
        ASSERT_EQ(wp.solution.status, QpStatus::kNumericalError);
        const double next = r1_aix4(wp.solution);
        fixed = next == aix4;
        aix4 = next;
    }
    ASSERT_TRUE(fixed) << "no fixed point of b4 -> Aix_4(loop) in 20 iterations";
    struct Member {
        int ulps;
        bool free;
        const char *name;
    };
    constexpr Member kMembers[] = {
        {0, true, "exact tie"}, {1, true, "demoted"}, {4, false, "billed"}};
    for (const Member &m : kMembers) {
        SCOPED_TRACE(m.name);
        double b4 = aix4;
        for (int k = 0; k < m.ulps; ++k) {
            b4 = std::nextafter(b4, 1.0);
        }
        detail::QpProblem qp = qpd_exhaustion_scenario();
        qp.bi(4) = b4;
        const Walk w = observed(o, qp);
        const QpCounters &c = w.solution.counters;
        const R1Loop l = r1_loop(w.records);
        // The fixed point, re-read: a free member's walk ends at the same loop point (a billed one
        // exhausts the budget and steps off it after the loop).
        if (m.free) {
            ASSERT_EQ(r1_aix4(w.solution), aix4) << "the loop point moved with b4";
        }
        // The class, confirmed from the records before the family is asserted.
        ASSERT_GE(l.readds, 7);
        if (m.free) {
            ASSERT_EQ(l.flagged, 0) << "a free re-add spends nothing and ends unflagged";
        } else {
            ASSERT_GE(l.flagged, 1) << "a billed re-add ends flagged";
        }
        // The loop: one point, eight repairs, row 4 released and re-added at it repeatedly.
        EXPECT_TRUE(l.one_point) << "the loop moved or cleared the point memory";
        EXPECT_EQ(l.repairs, 8);
        EXPECT_EQ(c.diagnostics.rank_repairs, 8);
        EXPECT_EQ(c.diagnostics.rank_repair_releases, 8);
        EXPECT_EQ(c.diagnostics.band_budget_exhausted, m.free ? 0 : 1);
        // The exit: R's class, and nothing caps.
        EXPECT_EQ(w.solution.status, QpStatus::kNumericalError);
        EXPECT_EQ(c.diagnostics.dep_blocker_terminations, 1);
        EXPECT_EQ(c.diagnostics.zero_motion_cap_hits, 0);
        EXPECT_EQ(c.diagnostics.zero_motion_exhausted, 0);
        EXPECT_LT(c.minor_iters, 40);
        ASSERT_FALSE(w.records.empty());
        EXPECT_EQ(w.records.back().action, detail::testing::QpWalkAction::kTerminal);
    }
    // R itself (band off) on the tie member: the same exit class.
    detail::QpProblem qp = qpd_exhaustion_scenario();
    qp.bi(4) = aix4;
    const Walk off = observed(QpOptions{}, qp);
    EXPECT_EQ(off.solution.status, QpStatus::kNumericalError);
    EXPECT_EQ(off.solution.counters.diagnostics.dep_blocker_terminations, 1);
    EXPECT_EQ(off.solution.counters.diagnostics.zero_motion_cap_hits, 0);
}

// QPD-A2, the two engine-level killers of design section 4.2 (found by the seeded search; the QPs
// are in qpd_scenarios.h). Each runs the four band variants the search ran: either exchange band,
// either working-set algebra.
namespace {
QpOptions a2_variant(int v) {
    QpOptions o;
    o.degeneracy_ratio_band = true;
    o.degeneracy_exchange_band = (v & 2) != 0;
    o.working_set_algebra =
        (v & 1) != 0 ? QpWorkingSetAlgebra::kRefactorize : QpWorkingSetAlgebra::kSchurBorder;
    return o;
}
} // namespace

namespace {
// The pass that ENTERED flagged: the last ordinary pass before record k ended with the flag held.
bool entered_flagged(const std::vector<Record> &recs, std::size_t k) {
    for (std::size_t j = k; j-- > 0;) {
        if (recs[j].band_active_end >= 0) {
            return recs[j].band_active_end == 1;
        }
    }
    return false;
}
} // namespace

// Killer of M-A2-2 (the exchange lock reads `moves && !band.active` again): on the walk's records,
// a pass that entered flagged MOVES (dx > step_tol) and meets its blocker with an EXCHANGE (the
// blocker enters and a member leaves: the working set's size is unchanged across an add), and the
// walk reaches its KKT point. Rider N7: the scenario is a seeded-search QP whose walk runs on the
// sparse backend, so the exact minor count is a backend-sensitive snapshot and is not asserted;
// the event and the exit are.
TEST(QpdWalkSeam, FlaggedMovingExchangeReadsMoves) {
    for (int v = 0; v < 4; ++v) {
        SCOPED_TRACE(v);
        const Walk w = observed(a2_variant(v), hven::test_support::qpd_moving_lock_scenario());
        EXPECT_EQ(w.solution.status, QpStatus::kOptimal);
        EXPECT_EQ(w.solution.counters.diagnostics.band_closing_repicks, 1);
        EXPECT_GE(w.solution.counters.diagnostics.ws_exchanges, 1);
        Index flagged_moving_exchanges = 0;
        for (std::size_t k = 0; k < w.records.size(); ++k) {
            const Record &r = w.records[k];
            if (r.action == detail::testing::QpWalkAction::kAdd && r.dx_inf > r.step_tol &&
                r.ws_size_out == r.ws_size_in && entered_flagged(w.records, k)) {
                ++flagged_moving_exchanges;
            }
        }
        EXPECT_GE(flagged_moving_exchanges, 1) << "no exchange in a flagged pass that moves";
    }
}

// Killer of M-A2-1 on the solve's exit and on the records (ClosingFlagLifetime kills it too): every
// pass that entered flagged and MOVED ends with its point memory cleared (at most the blocker that
// entered after the step), so no member released before the move is exempt after it; the walk has
// no zero-motion exhaustion and reaches its KKT point. Rider N7: backend-sensitive minors not
// asserted (see above).
TEST(QpdWalkSeam, NoStaleExhaustion) {
    for (int v = 0; v < 4; ++v) {
        SCOPED_TRACE(v);
        const Walk w = observed(a2_variant(v), hven::test_support::qpd_stale_memory_scenario());
        EXPECT_EQ(w.solution.status, QpStatus::kOptimal);
        EXPECT_EQ(w.solution.counters.diagnostics.zero_motion_exhausted, 0);
        EXPECT_EQ(w.solution.counters.diagnostics.band_closing_repicks, 1);
        Index flagged_moves = 0;
        for (std::size_t k = 0; k < w.records.size(); ++k) {
            const Record &r = w.records[k];
            if (r.band_active_end >= 0 && r.dx_inf > r.step_tol && entered_flagged(w.records, k)) {
                ++flagged_moves;
                EXPECT_LE(r.pt_memory_end, 1) << "minor " << r.minor << ": a flagged move clears";
            }
        }
        EXPECT_GE(flagged_moves, 1);
    }
}

// KNOWN GAP (design rider N2, open risk 9): a labelled SNAPSHOT of a worse exit, kept as the
// regression target for the band-level legs -- NOT an accepted behaviour. qpd_known_gap_bound_
// repick_scenario (search seed 77529): a bound released at zero motion is re-picked by the band at
// the same point as an exact tie (its slack is 0 exactly, so no data twin exists); with the band on
// the walk spends the eight rank repairs and ends kNumericalError, while R (band off) reaches
// kOptimal. When a band-level change fixes this QP, this test fails on purpose: update it to the
// new exit and say so.
TEST(QpdWalkSeam, KnownGapFreeBoundRepick77529) {
    const detail::QpProblem qp = hven::test_support::qpd_known_gap_bound_repick_scenario();
    for (int v = 0; v < 4; ++v) {
        SCOPED_TRACE(v);
        const Walk w = observed(a2_variant(v), qp);
        EXPECT_EQ(w.solution.status, QpStatus::kNumericalError);
        EXPECT_EQ(w.solution.counters.diagnostics.rank_repairs, 8);
        EXPECT_GE(w.solution.counters.diagnostics.reentry_exemptions, 1);
    }
    const Walk off = observed(QpOptions{}, qp);
    EXPECT_EQ(off.solution.status, QpStatus::kOptimal);
}

// Rider N4 (design section 2.5), killer of M-N4-1 / M-N4-2 and the backing of the Lean cap's
// accounting: qpd_cap_repair_rerelease_scenario's point sees 2 (n + mi) + 1 releases and
// re-entries, eight of the releases the repair's re-releases. The derived cap 2 (n + mi +
// re-releases) lets the walk reach the dead end after the eighth repair (the per-solve budget, not
// the cap, ends it); v3.1's 2 (n + mi) capped it there. Rider N7's caveat applies: a seeded-search
// QP on the sparse backend, so the minors are not asserted.
TEST(QpdWalkSeam, ZeroMotionCapCountsRepairReReleases) {
    const detail::QpProblem qp = hven::test_support::qpd_cap_repair_rerelease_scenario();
    for (int v = 0; v < 4; ++v) {
        SCOPED_TRACE(v);
        const Walk w = observed(a2_variant(v), qp);
        const QpCounters &c = w.solution.counters;
        EXPECT_EQ(w.solution.status, QpStatus::kNumericalError);
        EXPECT_EQ(c.diagnostics.zero_motion_cap_hits, 0)
            << "the repair's re-releases are not a cycle";
        EXPECT_EQ(c.diagnostics.rank_repairs, 8);
        EXPECT_EQ(c.diagnostics.dep_blocker_terminations, 1);
    }
}

// Rider N5, killer of M-R1-2 (the repair budget reset per point): qpd_repair_budget_scenario
// repairs at more than one point (a moving pass between two repairs on the records) and spends
// exactly kRankRepairBudget = 8 repairs in the solve.
TEST(QpdWalkSeam, RepairBudgetIsPerSolve) {
    const detail::QpProblem qp = hven::test_support::qpd_repair_budget_scenario();
    for (int v = 0; v < 4; ++v) {
        SCOPED_TRACE(v);
        const Walk w = observed(a2_variant(v), qp);
        EXPECT_EQ(w.solution.status, QpStatus::kNumericalError);
        EXPECT_EQ(w.solution.counters.diagnostics.rank_repairs +
                      w.solution.counters.diagnostics.rank_repair_misses,
                  8);
        Index points_with_repairs = 0;
        bool repaired_here = false;
        for (const Record &r : w.records) {
            if (r.action == detail::testing::QpWalkAction::kRankRepair) {
                points_with_repairs += repaired_here ? 0 : 1;
                repaired_here = true;
            } else if (r.dx_inf > r.step_tol) {
                repaired_here = false;
            }
        }
        EXPECT_GE(points_with_repairs, 2) << "the repairs must span more than one point";
    }
}

// Rider N4, the backing of the Lean model's cap premise and killer of M-N4-4 (no cap): the cap ENDS
// the solve. After the correction the cap is reached only by rare search QPs whose walks are
// build-sensitive (design section 2.5: seeds 452769 and 696874 in Release, neither in Debug), so
// the cap's SIZE is overridden through QpZeroMotionCapSeam (docs/testing.md) and the test that ends
// the walk is the production one: qpd_exhaustion_scenario's loop point makes far more than one
// release and re-entry, so with the cap at 1 the walk ends there, kNumericalError, one cap hit, on
// a terminal record; unarmed, the same walk never caps.
TEST(QpdWalkSeam, ZeroMotionCapEndsTheSolve) {
    QpOptions o;
    o.degeneracy_ratio_band = true;
    const Walk unarmed = observed(o, qpd_exhaustion_scenario());
    EXPECT_EQ(unarmed.solution.counters.diagnostics.zero_motion_cap_hits, 0);
    struct Arm {
        Arm() { detail::testing::QpZeroMotionCapSeam::cap = 1; }
        ~Arm() { detail::testing::QpZeroMotionCapSeam::cap = -1; }
    };
    Walk w;
    {
        const Arm arm;
        w = observed(o, qpd_exhaustion_scenario());
    }
    EXPECT_EQ(w.solution.status, QpStatus::kNumericalError);
    EXPECT_EQ(w.solution.counters.diagnostics.zero_motion_cap_hits, 1);
    EXPECT_LT(w.solution.counters.minor_iters, unarmed.solution.counters.minor_iters);
    ASSERT_FALSE(w.records.empty());
    EXPECT_EQ(w.records.back().action, detail::testing::QpWalkAction::kTerminal);
}

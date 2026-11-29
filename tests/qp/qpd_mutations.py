#!/usr/bin/env python3
"""QPD must-kill mutation runner (design v3.1 section 5).

Each mutation is an exact-once text replacement in one source file. The runner:
  1. BASELINE: builds the unmutated tree and runs the union of every named killer; ABORTS (exit 2)
     if any named killer fails clean -- a killer that fails on the head kills nothing.
  2. For each selected mutation: applies it, rebuilds, runs ITS named killers (gtest filters on the
     given test executable). KILLED = at least one named killer fails (a killer that starts and then
     dies before gtest's summary is a failure, marked CRASHED); SURVIVED = all pass;
     BUILD-FAIL = the mutated tree did not compile (reported, never counted as a kill).
  3. Restores the file (git checkout of that path), rebuilds, and re-runs the baseline killers so the
     tree ends verified clean.

Usage: qpd_mutations.py --root ROOT --build BUILD_DIR [--exe PATH] [--target hven_qp_tests]
                        [--seam-exe PATH] [--seam-target hven_qp_seam_tests]
                        [--ids M1d-1,M1d-2] [--jobs N] [--out FILE]
Run it under box-lane (BOX_LANE_JOBS gives -j). The tree must have no uncommitted change in a
mutated file. Mutations name `killers` as gtest filters (colon-joined patterns) run on the ordinary
executable, and `seam` killers the same on the seam executable (the walk's own records). Every
killer must RUN at least one test (zero tests matched is a failure, in the baseline and per
mutation), every subprocess has a timeout, and the log goes under .scratch of the root.
"""
import argparse, os, re, subprocess, sys, time

BUILD_TIMEOUT = 3600  # seconds, one (re)build
TEST_TIMEOUT = 900    # seconds, one killer filter

WE = "src/qp/walk/walk_engine.cpp"

# id -> dict(file, old, new, killers, what)
MUTATIONS = {}

def mut(id, what, file, old, new, killers, seam=""):
    MUTATIONS[id] = dict(what=what, file=file, old=old, new=new, killers=killers, seam=seam)

# ---- R1d -------------------------------------------------------------------------------------
mut("M1d-1", "no snap (the fixed key keeps the raw diagonal)", WE,
    "        if (std::abs(hdiag(i)) <= floor) {\n            if (hdiag(i) != 0.0 && snapped != nullptr) {",
    "        if (false && std::abs(hdiag(i)) <= floor) {\n            if (hdiag(i) != 0.0 && snapped != nullptr) {",
    "RepairOrder.NoiseSnap")
mut("M1d-2", "absolute s_H (the floor is kBandTauD, not kBandTauD * max|H|)", WE,
    "    const double floor = detail::kBandTauD * s_h;",
    "    const double floor = detail::kBandTauD * 1.0;",
    "RepairOrder.RelativeScale")

# ---- R1b -------------------------------------------------------------------------------------
mut("M1b-1", "exact angle compare (band width 0): the first of the largest angle", WE,
    "    const double bar = (1.0 - eta_d) * best;",
    "    const double bar = (1.0 - 0.0 * eta_d) * best;",
    "DropBand.AngleNearTie:DropBand.EngineRepicksOnNearEqualAngles")

# ---- R1a -------------------------------------------------------------------------------------
BAND_COND = ("    if (band != nullptr && band->state != nullptr && band->state->pick_ratio && !band->read_only &&\n"
             "        !band->state->exhausted && band->state->budget > 0 && kind != BlockKind::kNone &&\n")
mut("M1a-1", "pass 2 dropped (the first pass's pick stands)", WE,
    BAND_COND, BAND_COND.replace("if (band != nullptr &&", "if (false && band != nullptr &&"),
    "RatioBand.LargestPivotWins")
mut("M1a-2", "fixed key replaced by last-scanned (the LAST member at the best pivot)", WE,
    "        if (ties[k].pivot >= bar) {\n            return k; // the first in the fixed key order",
    "        if (ties[k].pivot >= bar && !(k + 1 < ties.size() && ties[k + 1].pivot >= bar)) {\n            return k; // MUTANT: the last in the band",
    "RatioBand.ExactTieLowestKey")
mut("M1a-3", "H-max step (the step is taken to the band pick's own ratio)", WE,
    "        band_repick(qp, ws, x, Aix, p, Aip, best, *band, kind, block_idx, block_state, counters);\n",
    "        band_repick(qp, ws, x, Aix, p, Aip, best, *band, kind, block_idx, block_state, counters);\n"
    "        if (kind == BlockKind::kIneq) {\n"
    "            best = std::max(0.0, qp.bi(block_idx) - Aix(block_idx)) / Aip(block_idx);\n"
    "        } else if (block_state == BoundState::kAtUpper) {\n"
    "            best = std::max(0.0, qp.upper(block_idx) - x(block_idx)) / p(block_idx);\n"
    "        } else {\n"
    "            best = std::min(0.0, qp.lower(block_idx) - x(block_idx)) / p(block_idx);\n"
    "        }\n",
    "RatioBand.HMinStepBitwise")
mut("M1a-4", "bound band not column-aware (the colcap term dropped)", WE,
    "                             std::min(std::max({1.0, std::abs(bound), ctx.x_inf}), colcap);",
    "                             (std::max({1.0, std::abs(bound), ctx.x_inf}) + 0.0 * colcap);",
    "RatioBand.ColumnAwareBoundBand")
mut("M1a-5", "PassOverScan exact-min (no band in `next`)", WE,
    "        if (st != nullptr && st->pick_ratio && !st->exhausted && st->budget > 0 &&\n            !(cap_at_unit && best > 1.0)) {",
    "        if (false && st != nullptr && st->pick_ratio && !st->exhausted && st->budget > 0 &&\n            !(cap_at_unit && best > 1.0)) {",
    "RatioBand.PassOverUsesBand")
# M1a-6 (a closing pass clears the point memory) is RETIRED by design amendment QPD-A2: it is now the
# rule. Its inverse is M-A2-1 below.
mut("M1a-7", "budget not enforced in the ratio test", WE,
    "        !band->state->exhausted && band->state->budget > 0 && kind != BlockKind::kNone &&\n",
    "        kind != BlockKind::kNone &&\n",
    "RatioBand.BudgetReverts")
mut("M1a-8", "a read-only probe re-picks (read_only ignored)", WE,
    "    if (band != nullptr && band->state != nullptr && band->state->pick_ratio && !band->read_only &&\n        !band->state->exhausted",
    "    if (band != nullptr && band->state != nullptr && band->state->pick_ratio &&\n        !band->state->exhausted",
    "RatioBand.ReadOnlyNoBudget")
mut("M1a-9", "bound re-pick not flagged", WE,
    "    if (tracked.empty()) {\n        return; // a pin with no working row",
    "    if (tracked.empty() || !is_ineq) {\n        return; // a pin with no working row",
    "RatioBand.BoundRepickClosing", seam="QpdWalkSeam.ClosingFlagLifetime")
mut("M1a-10", "flag cleared after one flagged pass instead of the alpha = 1 event", WE,
    "    if (was_flagged_in && full_step) {\n        // The event clears",
    "    if (was_flagged_in) {\n        // The event clears",
    "RatioBand.FlagClearsOnFullStep")
mut("M1a-11", "lifetime bound not charged to flagged passes", WE,
    "    ++counters.band_flag_extra_passes;\n    (void)band_consume(st, counters);",
    "    ++counters.band_flag_extra_passes;",
    "RatioBand.LifetimeCharged")

mut("M1a-13", "band_commit reads only the pass's latest note (B1: restores commit an earlier blocker)", WE,
    "    for (std::size_t k = st.notes.size(); k-- > 0;) {",
    "    for (std::size_t k = st.notes.size(); k-- > st.notes.size() - 1;) {",
    "RatioBand.NoteSurvivesLaterDecisions:RatioBand.RefusedRestoreClosingCommit",
    seam="QpdWalkSeam.RefusedRestoreEndsFlagged")
mut("M1a-13b", "band_commit consumes only the latest note of the committed blocker (a duplicate note charges a second commit)", WE,
    "    if (found) {\n        st.notes.erase(std::remove_if(",
    "    if (false && found) {\n        st.notes.erase(std::remove_if(",
    "RatioBand.NoteSurvivesLaterDecisions")
mut("M1a-14", "the event clear drops every tracked member, this pass's own commit included (B3b)", WE,
    "        st.tracked.erase(st.tracked.begin(),\n                         st.tracked.begin() + static_cast<std::ptrdiff_t>(st.entry_count));",
    "        st.tracked.clear();",
    "RatioBand.EventClearsOnlyEntryMembers")
mut("M1a-15", "members that left W are not pruned (B2)", WE,
    "        if (!detail::band_member_in_w(st.tracked[k], ws)) {\n            continue;\n        }\n        if (k < st.entry_count) {",
    "        if (false && !detail::band_member_in_w(st.tracked[k], ws)) {\n            continue;\n        }\n        if (k < st.entry_count) {",
    "RatioBand.PrunesMembersThatLeftW")
mut("M1a-16", "PassOverScan ignores the lifetime budget", WE,
    "        if (st != nullptr && st->pick_ratio && !st->exhausted && st->budget > 0 &&\n            !(cap_at_unit && best > 1.0)) {",
    "        if (st != nullptr && st->pick_ratio && !st->exhausted &&\n            !(cap_at_unit && best > 1.0)) {",
    "RatioBand.PassOverScanBudgetGuard")
mut("M1a-17", "band_pass_end never told the step was full (the event clear is dead)", WE,
    "detail::band_pass_end(seen.band, ws, band_flagged_in, !ride_blocked && alpha >= 1.0);",
    "detail::band_pass_end(seen.band, ws, band_flagged_in, false);",
    "", seam="QpdWalkSeam.ClosingFlagLifetime")

mut("M1a-18", "the refused-blocker restore drops the pass's notes (its commit cannot see the ratio test's re-pick)", WE,
    "                    xpick = std::move(fx);\n                    add_exit = AddExit::kNone;\n                    ++counters.dep_refused_exchanges;\n",
    "                    xpick = std::move(fx);\n                    add_exit = AddExit::kNone;\n                    ++counters.dep_refused_exchanges;\n                    seen.band.notes.clear();\n",
    "RatioBand.RefusedRestoreClosingCommit", seam="QpdWalkSeam.RefusedRestoreEndsFlagged")
mut("M1a-19", "the engine starts the lifetime budget at twice kBandBudget", WE,
    "        seen.band.budget = detail::band_budget(n, mi);",
    "        seen.band.budget = 2 * detail::band_budget(n, mi);",
    "RatioBand.EngineBudgetExhaustion", seam="QpdWalkSeam.BudgetExhaustsOnTheLedger")
mut("M1a-20", "kBandBudget one unit larger than 2 (n + mi)", "include/hven/detail/qp/walk/degeneracy_band.h",
    "inline Index band_budget(Index n, Index mi) { return 2 * (n + mi); }",
    "inline Index band_budget(Index n, Index mi) { return 2 * (n + mi) + 1; }",
    "RatioBand.EngineBudgetExhaustion", seam="QpdWalkSeam.BudgetExhaustsOnTheLedger")

# ---- QPD-A1 (closing floor) and QPD-A2 (point memory per point) -------------------------------
mut("M-A1-1", "closing floor is phi alone (the evaluation-error term ignored)", WE,
    "        !(last.rho > last.phi + last.eval)) {",
    "        !(last.rho > last.phi)) {",
    "ClosingFloor.RowNoiseIsNotClosing:ClosingFloor.BoundUsesItsMagnitude")
mut("M-A1-2", "the row's term count dropped from the floor (gamma_2 instead of gamma_{nnz+2})", "include/hven/detail/qp/walk/degeneracy_band.h",
    "    return band_gamma(kn + 2.0) * (abs_ax + alpha * abs_ap) * (1.0 + band_gamma(2.0 * kn + 10.0)) +",
    "    return band_gamma(2.0) * (abs_ax + alpha * abs_ap) * (1.0 + band_gamma(2.0 * kn + 10.0)) +",
    "ClosingFloor.RowNoiseIsNotClosing:ClosingFloor.HelperValues")
mut("M-A1-3", "the step term alpha * sum |a||p| dropped from the row floor", "include/hven/detail/qp/walk/degeneracy_band.h",
    "    return band_gamma(kn + 2.0) * (abs_ax + alpha * abs_ap) * (1.0 + band_gamma(2.0 * kn + 10.0)) +",
    "    return band_gamma(kn + 2.0) * (abs_ax + 0.0 * alpha * abs_ap) * (1.0 + band_gamma(2.0 * kn + 10.0)) +",
    "ClosingFloor.StepTermCounts")
mut("M-A1-4", "the pass-over scan's note carries no evaluation-error term", WE,
    "            if (&pick != &c) {\n                // QPD-A1",
    "            if (false && &pick != &c) {\n                // QPD-A1",
    "ClosingFloor.PassOverScanFloor")
mut("M-A1-5", "floor 16x too wide", "include/hven/detail/qp/walk/degeneracy_band.h",
    "    return band_gamma(kn + 2.0) * (abs_ax + alpha * abs_ap) * (1.0 + band_gamma(2.0 * kn + 10.0)) +",
    "    return 16.0 * band_gamma(kn + 2.0) * (abs_ax + alpha * abs_ap) * (1.0 + band_gamma(2.0 * kn + 10.0)) +",
    "ClosingFloor.RowNoiseIsNotClosing")
mut("M-A1-6", "a bound pick's floor is phi alone (its update rounding ignored)", WE,
    "            note.eval = detail::band_bound_eval_error(bound, pick.slack, alpha_min);",
    "            note.eval = 0.0 * detail::band_bound_eval_error(bound, pick.slack, alpha_min);",
    "ClosingFloor.BoundUsesItsMagnitude")
mut("M-A1-7", "the floor is max(phi, eval), not their sum", WE,
    "        !(last.rho > last.phi + last.eval)) {",
    "        !(last.rho > std::max(last.phi, last.eval))) {",
    "ClosingFloor.FloorIsTheSumNotTheMax")
mut("M-A1-8", "the row floor's step term drops alpha (sum |a||p|, not alpha sum |a||p|)", "include/hven/detail/qp/walk/degeneracy_band.h",
    "    return band_gamma(kn + 2.0) * (abs_ax + alpha * abs_ap) * (1.0 + band_gamma(2.0 * kn + 10.0)) +",
    "    return band_gamma(kn + 2.0) * (abs_ax + abs_ap) * (1.0 + band_gamma(2.0 * kn + 10.0)) +",
    "ClosingFloor.StepTermScalesWithAlpha")
mut("M-A1-9", "the pass-over scan's candidate does not count its terms (nnz = 0)", WE,
    "                        c.abs_ap += std::abs(it.value()) * std::abs(p(it.index()));\n                        ++c.nnz;",
    "                        c.abs_ap += std::abs(it.value()) * std::abs(p(it.index()));",
    "ClosingFloor.PassOverScanFloor")
mut("M-A1-10", "the pass-over scan's candidate drops sum |a||p|", WE,
    "                        c.abs_ap += std::abs(it.value()) * std::abs(p(it.index()));\n                        ++c.nnz;",
    "                        ++c.nnz;",
    "ClosingFloor.PassOverScanStepTerm")
mut("M-A1-11", "the pass-over scan's bound note carries no evaluation-error term", WE,
    "                        ? detail::band_bound_eval_error(pick.bound_value, pick.slack, best)",
    "                        ? 0.0 * detail::band_bound_eval_error(pick.bound_value, pick.slack, best)",
    "ClosingFloor.PassOverScanBoundFloor")
# rider N5: the survivors of the re-review.
mut("M-A1-12", "the row floor drops its magnitude factor (1 + gamma_{2 nnz + 10})", "include/hven/detail/qp/walk/degeneracy_band.h",
    "    return band_gamma(kn + 2.0) * (abs_ax + alpha * abs_ap) * (1.0 + band_gamma(2.0 * kn + 10.0)) +",
    "    return band_gamma(kn + 2.0) * (abs_ax + alpha * abs_ap) +",
    "ClosingFloor.HelperMagnitudeFactors")
mut("M-A1-13", "the bound floor drops its magnitude factor (1 + gamma_8)", "include/hven/detail/qp/walk/degeneracy_band.h",
    "    return band_gamma(2.0) * (std::abs(bound) + slack) * (1.0 + band_gamma(8.0)) +",
    "    return band_gamma(2.0) * (std::abs(bound) + slack) +",
    "ClosingFloor.HelperMagnitudeFactors")
mut("M-A1-14", "the pass-over scan's row note is formed at alpha = 1, not at its step", WE,
    "                        : detail::band_row_eval_error(pick.nnz, pick.abs_ax, best, pick.abs_ap,",
    "                        : detail::band_row_eval_error(pick.nnz, pick.abs_ax, 1.0, pick.abs_ap,",
    "ClosingFloor.PassOverScanStepTermScalesWithAlpha")
mut("M-A1-15", "the pass-over scan's bound note is formed at alpha = 1, not at its step", WE,
    "                        ? detail::band_bound_eval_error(pick.bound_value, pick.slack, best)",
    "                        ? detail::band_bound_eval_error(pick.bound_value, pick.slack, 1.0)",
    "ClosingFloor.BoundFloorUsesTheStepTaken")
mut("M-A1-16", "the pass-over scan's row note reads |a|_1 as 0", WE,
    "                                                      (*st->ai_row_norm1)(pick.idx));",
    "                                                      0.0);",
    "ClosingFloor.RowAbsoluteTermReadsTheRowNorm")
mut("M-A1-17", "the pass-over scan's row note reads |a|_1 as sum |a||x|", WE,
    "                                                      (*st->ai_row_norm1)(pick.idx));",
    "                                                      pick.abs_ax);",
    "ClosingFloor.RowAbsoluteTermReadsTheRowNorm")
mut("M-A1-18", "the ratio test's row note reads |a|_1 as 0", WE,
    "                                                    (*st.ai_row_norm1)(pick.idx));",
    "                                                    0.0);",
    "ClosingFloor.RowAbsoluteTermReadsTheRowNorm")
mut("M-A1-19", "the ratio test's row note reads |a|_1 as sum |a||x|", WE,
    "                                                    (*st.ai_row_norm1)(pick.idx));",
    "                                                    abs_ax);",
    "ClosingFloor.RowAbsoluteTermReadsTheRowNorm")
mut("M-A1-20", "the pass-over scan's candidate counts one term short (gamma_{nnz+1})", WE,
    "                        ++c.nnz;\n                    }\n                    c.delta =",
    "                        ++c.nnz;\n                    }\n                    --c.nnz; // MUTANT\n                    c.delta =",
    "ClosingFloor.TermCountIsExact")
mut("M-A1-21", "the pass-over scan's candidate counts one term over (gamma_{nnz+3})", WE,
    "                        ++c.nnz;\n                    }\n                    c.delta =",
    "                        ++c.nnz;\n                    }\n                    ++c.nnz; // MUTANT\n                    c.delta =",
    "ClosingFloor.TermCountIsExact")
mut("M-A1-22", "the ratio test's bound note is formed at alpha = 1, not at the step taken", WE,
    "            note.eval = detail::band_bound_eval_error(bound, pick.slack, alpha_min);",
    "            note.eval = detail::band_bound_eval_error(bound, pick.slack, 1.0);",
    "ClosingFloor.BoundFloorUsesTheStepTaken")
mut("M-A2-1", "a flagged moving step keeps the point memory (the suppression restored)", WE,
    "                    ++counters.band_closing_passes;\n                }\n                pt_clear(seen); // the iterate moved",
    "                    ++counters.band_closing_passes;\n                }\n                if (!seen.band.active) pt_clear(seen); // MUTANT",
    "", seam="QpdWalkSeam.ClosingFlagLifetime:QpdWalkSeam.NoStaleExhaustion")
mut("M-A2-2", "the exchange lock reads `moves && !band.active` again (a moving flagged pass keeps the lock)", WE,
    "                const bool moves_lock = moves;\n",
    "                const bool moves_lock = moves && !seen.band.active;\n",
    "", seam="QpdWalkSeam.FlaggedMovingExchangeReadsMoves")

# ---- rider R1 (the termination restatement: repair releases are bounded per solve) ------------
mut("M-R1-1", "kRankRepairBudget one larger (a ninth dead-end repair per solve)", "include/hven/detail/qp/walk/walk_engine.h",
    "constexpr Index kRankRepairBudget = 8;",
    "constexpr Index kRankRepairBudget = 9;",
    "", seam="QpdWalkSeam.R1RepairLoopCharacterization")

mut("M-R1-2", "the repair budget is per point, not per solve (reset on every moving step's clear)", WE,
    "                    ++counters.band_closing_passes;\n                }\n                pt_clear(seen); // the iterate moved\n",
    "                    ++counters.band_closing_passes;\n                }\n                pt_clear(seen); // the iterate moved\n                rank_repairs_left = detail::kRankRepairBudget; // MUTANT\n",
    "", seam="QpdWalkSeam.RepairBudgetIsPerSolve")

# ---- rider N4 (the zero-motion cap's sizing) ----------------------------------------------------
mut("M-N4-1", "the zero-motion cap without its repair term (v3.1's 2 (n + mi))", WE,
    "                                                                    2 * (n + mi + seen.pt_repair_rereleases))) {\n#else",
    "                                                                    2 * (n + mi))) {\n#else",
    "", seam="QpdWalkSeam.ZeroMotionCapCountsRepairReReleases")
mut("M-N4-2", "a repair re-release is not counted (the repair term never grows)", WE,
    "                            ++seen.pt_repair_rereleases; // THE ZERO-MOTION CAP's repair term",
    "                            (void)0; // MUTANT",
    "", seam="QpdWalkSeam.ZeroMotionCapCountsRepairReReleases")
mut("M-N4-4", "no zero-motion cap", WE,
    "        if (eff_opts.independent_working_set && seen.pt_events > detail::testing::QpZeroMotionCapSeam::size(",
    "        if (false && eff_opts.independent_working_set && seen.pt_events > detail::testing::QpZeroMotionCapSeam::size(",
    "", seam="QpdWalkSeam.ZeroMotionCapEndsTheSolve")

# ---- R1c -------------------------------------------------------------------------------------
mut("M1c-1", "sigma = sigma_pick (the step is taken to the leaver's own ratio)", WE,
    "    out.e = residual(c);\n",
    "    out.sigma = std::max(c.m, 0.0) / c.v;\n    out.e = residual(c);\n",
    "ExchangeBand.SigmaMinKeepsSigns")
mut("M1c-2", "no band (the band X shrinks to the exact minimum)", WE,
    "        if (residual(cands[k]) <= delta_m && cands[k].scaled >= bar) {\n            out.pick = k; // the first in the fixed key order\n            break;\n        }",
    "        if (residual(cands[k]) <= 0.0 && cands[k].scaled >= bar) {\n            out.pick = k; // the first in the fixed key order\n            break;\n        }",
    "ExchangeBand.ExactSigmaTieKey")
mut("M1c-3", "the most-negative-m tie-break kept", WE,
    "        if (residual(cands[k]) <= delta_m && cands[k].scaled >= bar) {\n            out.pick = k; // the first in the fixed key order\n            break;\n        }",
    "        if (residual(cands[k]) <= delta_m && cands[k].scaled >= bar &&\n            (out.phi == 0.0 || cands[k].m < cands[out.pick].m)) {\n            out.pick = k;\n            out.phi = 1.0; // MUTANT: the most negative m among the band\n        }",
    "ExchangeBand.TieBreakDeleted")
mut("M1c-4", "select_exchange does not write the band's leaver back into the pick", WE,
    "                pk.j_is_ineq = c.row;\n                pk.j = c.member;\n                best_ratio = bp.sigma;",
    "                best_ratio = bp.sigma;",
    "ExchangeBand.SelectExchangeWritesTheBandPick")
mut("M1a-12b", "the engine's closing-exchange commit passes the leaver, not the entering blocker", WE,
    "pick.leaver_phi,\n                                     kind == BlockKind::kIneq, block_idx);",
    "pick.leaver_phi,\n                                     kind == BlockKind::kIneq, pick.j);",
    "ExchangeBand.CommitTracksTheEnteringBlocker")
mut("M1a-12", "R1c tracks the leaver (a member not in W), not the entering member", WE,
    "                       entering_idx};\n    const bool known",
    "                       -1};\n    const bool known",
    "ExchangeBand.TracksEntering")

# ---- QPD-P ------------------------------------------------------------------------------------
mut("M-P1", "status on perturbed data (no restoration at the terminal KKT point)", WE,
    "                if (seen.perturb.active > 0) {\n                    detail::perturb_restore(seen.perturb, ws, x);",
    "                if (seen.perturb.active > 1000000) {\n                    detail::perturb_restore(seen.perturb, ws, x);",
    "Perturb.TerminalRestores")
mut("M-P2", "restoration leaves the pins at the perturbed bounds", WE,
    "    for (std::size_t i = 0; i < bs.size(); ++i) {\n        const Index c = static_cast<Index>(i);",
    "    for (std::size_t i = 0; i < 0; ++i) {\n        const Index c = static_cast<Index>(i);",
    "Perturb.RestoreIsExact")
mut("M-P4", "restoration does not clamp free coordinates into the exact box", WE,
    "            x(c) = std::min(std::max(x(c), st.exact->lower(c)), st.exact->upper(c));",
    "            (void)c;",
    "Perturb.RestoreClampsFreeCoordinates")
mut("M-P3", "rows relaxed inward instead of outward", WE,
    "                st.work->bi(m.idx) = st.exact->bi(m.idx) + st.eps_row[k];",
    "                st.work->bi(m.idx) = st.exact->bi(m.idx) - st.eps_row[k];",
    "Perturb.ActivationBreaksTie")

def sh(cmd, cwd, log=None, check=False, timeout=TEST_TIMEOUT):
    try:
        r = subprocess.run(cmd, cwd=cwd, shell=True, stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                           text=True, timeout=timeout)
        out, rc = r.stdout, r.returncode
    except subprocess.TimeoutExpired as e:
        out = (e.stdout.decode() if isinstance(e.stdout, bytes) else (e.stdout or "")) + f"\nTIMEOUT after {timeout} s\n"
        rc = 124
    if log is not None:
        log.write(f"$ {cmd}\n{out}\n")
        log.flush()
    if check and rc != 0:
        raise SystemExit(f"command failed ({rc}): {cmd}\n{out[-2000:]}")
    return subprocess.CompletedProcess(cmd, rc, out)

def tests_run(out):
    """The number of tests gtest STARTED (its `[ RUN      ]` lines; 0 when the filter matched
    nothing). Counted from the start lines, not the closing summary: a killer that fails and then
    aborts (a mutant can index out of range after the assertions have already failed) never prints
    the summary, and must not be mistaken for a filter that matched nothing."""
    return len(re.findall(r"^\[ RUN      \] ", out, re.M))

def finished(out):
    """gtest printed its closing summary (the process did not die mid-test)."""
    return re.search(r"^\[==========\] \d+ tests? from .* ran", out, re.M) is not None

def killer_list(m):
    return [(k, "ord") for k in m["killers"].split(":") if k] + [(k, "seam") for k in m["seam"].split(":") if k]

def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--root", required=True)
    ap.add_argument("--build", required=True)
    ap.add_argument("--target", default="hven_qp_tests")
    ap.add_argument("--exe", default=None)
    ap.add_argument("--seam-target", default="hven_qp_seam_tests")
    ap.add_argument("--seam-exe", default=None)
    ap.add_argument("--ids", default=None)
    ap.add_argument("--jobs", default=os.environ.get("BOX_LANE_JOBS", "4"))
    ap.add_argument("--out", default=None)
    a = ap.parse_args()
    root = os.path.abspath(a.root)
    build = os.path.abspath(a.build)
    exe = a.exe or os.path.join(build, "tests", "qp", a.target)
    # Both executables are built in the same directory (tests/qp of the build tree).
    seam_exe = a.seam_exe or os.path.join(os.path.dirname(exe), a.seam_target)
    ids = a.ids.split(",") if a.ids else list(MUTATIONS)
    for i in ids:
        if i not in MUTATIONS:
            raise SystemExit(f"unknown mutation {i}")
    out = open(a.out, "w") if a.out else sys.stdout
    os.makedirs(os.path.join(root, ".scratch"), exist_ok=True)
    log = open(a.out + ".log" if a.out else os.path.join(root, ".scratch", "qpd_mutations.log"), "w")
    exes = {"ord": exe, "seam": seam_exe}
    targets = [a.target] + ([a.seam_target] if any(MUTATIONS[i]["seam"] for i in ids) else [])

    def build_it():
        return sh(f"cmake --build {build} --target {' '.join(targets)} -j{a.jobs}", root, log,
                  timeout=BUILD_TIMEOUT)

    def run_killer(k, kind):
        return sh(f"{exes[kind]} --gtest_filter='{k}'", root, log)

    all_killers = sorted({kk for i in ids for kk in killer_list(MUTATIONS[i])})
    out.write(f"# QPD mutation run {time.strftime('%Y-%m-%d %H:%M:%S')} root={root}\n")
    out.write(f"# commit {sh('git rev-parse HEAD', root).stdout.strip()}\n")
    # --- baseline
    r = build_it()
    if r.returncode != 0:
        out.write("BASELINE BUILD FAILED\n")
        out.write(r.stdout[-3000:])
        sys.exit(2)
    for k, kind in all_killers:
        r = run_killer(k, kind)
        if r.returncode != 0 or tests_run(r.stdout) == 0:
            out.write(f"BASELINE ABORT: named killer {k} ({kind}) fails or runs zero tests on the unmutated tree\n")
            out.write(r.stdout[-3000:])
            sys.exit(2)
    out.write(f"baseline: all {len(all_killers)} named killers run and pass clean\n")
    # --- mutations
    table = []
    for i in ids:
        m = MUTATIONS[i]
        path = os.path.join(root, m["file"])
        src = open(path).read()
        n = src.count(m["old"])
        names = ":".join(k for k, _ in killer_list(m))
        if n != 1:
            table.append((i, m["what"], names, f"BAD-SPEC (old text occurs {n}x)", ""))
            continue
        open(path, "w").write(src.replace(m["old"], m["new"], 1))
        try:
            rb = build_it()
            if rb.returncode != 0:
                table.append((i, m["what"], names, "BUILD-FAIL", ""))
            else:
                failed = []
                for k, kind in killer_list(m):
                    rk = run_killer(k, kind)
                    if tests_run(rk.stdout) == 0:
                        failed.append(k + "(NO TEST RAN)")
                    elif rk.returncode != 0:
                        failed.append(k if finished(rk.stdout) else k + "(CRASHED)")
                killed = any("NO TEST RAN" not in f for f in failed)
                table.append((i, m["what"], names, "KILLED" if killed else "SURVIVED", ",".join(failed)))
        finally:
            sh(f"git checkout -- {m['file']}", root, log)
    # --- restore and re-verify
    rb = build_it()
    clean_ok = rb.returncode == 0
    for k, kind in all_killers:
        rk = run_killer(k, kind)
        clean_ok = clean_ok and rk.returncode == 0 and tests_run(rk.stdout) > 0
    out.write("\n| id | mutation | killer(s) | result | failing killer(s) |\n|---|---|---|---|---|\n")
    for row in table:
        out.write("| " + " | ".join(row) + " |\n")
    out.write(f"\nrestored tree rebuilt and killers pass clean: {clean_ok}\n")
    out.flush()
    bad = [r for r in table if r[3] != "KILLED"]
    sys.exit(1 if bad or not clean_ok else 0)

if __name__ == "__main__":
    main()

#!/usr/bin/env python3
# Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
# (see LICENSE).
"""Mutation runner for the stationarity-witness reading (leg L6).

Spec: see the stationarity-witness design notes in docs/notes.

usage: run_mutations.py <build dir> [--only M5,ME2] [--extra FILE.json] [--anchors-only]
                        [--instruments FILE]

The build dir must hold built `hven_qp_tests`, `hven_qp_seam_tests` and `hven_sqp_seam_tests`
(ninja; Release for the L6 leg). Each mutation copies ONE source file (src/qp/walk/stationarity_witness.cpp,
or the file of src/sqp/driver/ in SQP for MF1-MF5), applies exact (old, new) string replacements (each `old` must
occur EXACTLY ONCE: otherwise the mutant is INVALID), compiles that one translation unit with the flags
the build recorded for the real one, links the executables its killers live in with the mutated object
(hven_qp_tests: ahead of libhven.a, so the engine's own call resolves to the mutant; the seam
executables, which carry the whole library as HVEN_TESTING objects and do not link libhven.a: in place
of the original object, compiled with the seam flags), runs the killers' suites and reads the failing
tests. The production tree is never touched: everything is written under <build dir>/witness_mutations/.

Killer naming. A bare name is a `StationarityWitness.` test of hven_qp_tests. A dotted name is a full
gtest name; its suite picks the executable: StationarityWitness -> hven_qp_tests, QpWitnessSeam ->
hven_qp_seam_tests, SqpWitnessFold -> hven_sqp_seam_tests. Each executable's suite runs whole.

Kill rules. A mutation is KILLED when at least one named killer fails under it. The ME1-ME5 and
MF1-MF5 mutants (AMENDMENT 3.5, 5 row 8) are PARITY mutants: EVERY named killer must fail under them
(killer parity); one that kills fewer is PARITY (broken) even if another named killer fires.

rc (r3-4.10), exactly:
  0  the baseline passes, no mutant survives, no anchor is INVALID, every parity mutant is killed by
     all its named killers
  1  a mutant SURVIVED, or killer parity is broken
  2  the baseline fails (a named killer fails on the unmutated build, an executable is missing or does
     not run), or any mutant is INVALID (an anchor that does not occur exactly once, a mutant that does
     not compile or link), or R-SELF fails (this script's blob sha differs from its INSTRUMENTS.txt line)
  (rc 2 takes precedence over rc 1.) The first output lines are the R-SELF blob line and a provenance
  stamp. The last line is `RESULT rc=<n> <tokens>`.

--extra FILE.json adds rehearsal-only mutants (case 33): a list of objects
{"id", "desc", "file", "repl": [[old, new], ...], "killers": [...], "parity": bool}.

ID MAPPING (the amendment's MF1-MF5 are the SQP driver's fold drops; this runner's two flip mutants
that were called MF1 and MF2 before the amendment are renamed FL1 and FL2):
  FL1 (was MF1)  the flip reading's noise share nu removed on both sides   killer FF_FlipCountsBeyondTheNoiseShare
  FL2 (was MF2)  the flip reading's noise share removed on the star side   killer FNS_UnsnappedFloorWinnerReadsTheStarNoiseShare
  MF1 fold dropped at the main subproblem          (mj.qs)      killer SqpWitnessFold.MainSubproblemReadsAreFolded
  MF2 fold dropped at the SOC resolve              (mj.qs_soc)  killer SqpWitnessFold.SocResolveReadsAreFolded
  MF3 fold dropped at the cap retry                (retried)    killer SqpWitnessFold.CapRetryReadsAreFolded
  MF4 fold dropped at the elastic rung             (qs_e)       killer SqpWitnessFold.ElasticRungReadsAreFolded
  MF5 fold dropped at the restoration phase        (phase)      killer SqpWitnessFold.RestorationPhaseReadsAreFolded
(MFk follows the order of the five SqpWitnessFold tests.)
"""
import datetime
import hashlib
import json
import os
import platform
import re
import shlex
import socket
import subprocess
import sys

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", "..", ".."))
HERE = os.path.dirname(os.path.abspath(__file__))
WITNESS = "src/qp/walk/stationarity_witness.cpp"
SQP = {"MF1": "src/sqp/driver/sqp_major.cpp",
       "MF2": "src/sqp/driver/sqp_major.cpp",
       "MF3": "src/sqp/driver/sqp_qp_engines.cpp",
       "MF4": "src/sqp/driver/sqp_elastic_ladder.cpp",
       "MF5": "src/sqp/driver/sqp_restoration.cpp"}
EXE_OF_SUITE = {"StationarityWitness": "hven_qp_tests", "QpWitnessSeam": "hven_qp_seam_tests",
                "SqpWitnessFold": "hven_sqp_seam_tests"}

PARITY_IDS = {"ME1", "ME2", "ME3", "ME4", "ME5", "MF1", "MF2", "MF3", "MF4", "MF5"}
# id -> dict(desc, file, repl [(old, new)], killers, parity)
MUT = {}


def mut(mid, desc, repl, killers, file=WITNESS, parity=None):
    MUT[mid] = dict(desc=desc, file=file, repl=repl, killers=killers,
                    parity=(mid in PARITY_IDS) if parity is None else parity)




mut("M1", "component-maximum floor admitted as a pass rank (ev.rho_comp in rank)",
    [("(ev.rho_loc <= 1.0 ? 1 : 2)", "(ev.rho_comp <= 1.0 ? 1 : 2)")],
    ["F1_ProbeW_NoPassTier"])

mut("M2", "local floor joined through the global gradient magnitude (a pinned column's |g|)",
    [("const double e_loc = std::max(0.0, base - kKw * kUnitRoundoff * mA);",
      "const double e_loc = std::max(0.0, base - kKw * kUnitRoundoff * (mA + f.qp_.g.lpNorm<Eigen::Infinity>()));")],
    ["F3_ReviewProbe_RowlessRefusal"])

mut("M3", "a global u-floor on the column residual (over the whole problem's magnitude)",
    [("return std::abs(v.r) - f.c_(i) * kUnitRoundoff * v.m;",
      "return std::abs(v.r) - f.c_(i) * kUnitRoundoff * v.m - 100.0 * kUnitRoundoff * f.mhg_.lpNorm<Eigen::Infinity>();")],
    ["F4_DecoupledSmallCRowlessRefusal"])

mut("M4", "absorption over non-working inequality rows",
    [("if (it.value() != 0.0 && working[static_cast<std::size_t>(j)] &&\n                    !in_in[static_cast<std::size_t>(j)]) {",
      "if (it.value() != 0.0 &&\n                    !in_in[static_cast<std::size_t>(j)]) {")],
    ["F3_ReviewProbe_RowlessRefusal"])

mut("M5", "tau 1x instead of 10x",
    [("tau_(kCertificateGateStationarityFactor * otol)", "tau_(1.0 * otol)")],
    ["F10_ResidualAtFiveOtolIsColumnLocal"])

mut("M6", "component join over explicit stored zeros",
    [("if (it.value() != 0.0 && f.is_free_[static_cast<std::size_t>(k)] &&\n                !col_in[static_cast<std::size_t>(k)]) {",
      "if (f.is_free_[static_cast<std::size_t>(k)] &&\n                !col_in[static_cast<std::size_t>(k)]) {"),
     ("for (SpMatCM::InnerIterator it(f.ae_cm_, i); it; ++it) {\n                const Index j = it.row();\n                if (it.value() != 0.0 && !eq_in",
      "for (SpMatCM::InnerIterator it(f.ae_cm_, i); it; ++it) {\n                const Index j = it.row();\n                if (!eq_in")],
    ["F13b_ExplicitStoredZeroNeverJoins"])

mut("M7", "no finiteness guard and a NaN-dropping comparison: a non-finite column reads as a pass",
    [("if (!hv.finite()) {\n            out.tier = WitnessTier::kNumericalSkip;\n            return;\n        }\n        const double e = column_excess(f, i, hv);",
      "const double e = column_excess(f, i, hv);"),
     ("if (!(ri <= 1.0)) {\n            failing.push_back(i);", "if (ri > 1.0) {\n            failing.push_back(i);")],
    ["F14_OverflowAndNaNAreNumericalSkips"])

mut("M8", "data-half witness reading taken on lambda^ instead of lambda*",
    [("certificate_reading(qp, ws, x, le_star, li_star, z_star)",
      "certificate_reading(qp, ws, x, lambda_e, lambda_i, z_star)")],
    ["F12_SlackRowPricedOnlyByTheWitness"])

mut("M9", "z* sign reading dropped (both the flip and the sign refusal)",
    [("out.clean = !(out.sign_refusal ||",
      "out.sign_refusal = false;\n    out.bound_sign_flip = false;\n    out.clean = !(out.sign_refusal ||")],
    ["F11_BoundSignFlipAndSignRefusal"])

mut("M26", "the sign-refusal reading alone dropped",
    [("out.clean = !(out.sign_refusal ||",
      "out.sign_refusal = false;\n    out.clean = !(out.sign_refusal ||")],
    ["F11_BoundSignFlipAndSignRefusal"])

mut("M27", "z* on a touched pinned column taken incrementally (z^ + a dlambda) instead of from scratch",
    [("z_star(k) = read_column(f, k, le_star, li_star).r;",
      "z_star(k) = z(k) + (read_column(f, k, le_star, li_star).r - read_column(f, k, lambda_e, lambda_i).r);")],
    ["F11_BoundSignFlipAndSignRefusal"])

mut("M10", "a numerical skip folded as an exact pass",
    [("++exp_slot(s, kExpSlotQpWitnessNumericalSkips);",
      "++exp_slot(s, kExpSlotQpWitnessExactPasses);")],
    ["SkipsFoldAsSkipsNeverPasses"])

mut("M11", "one-hop component (columns joined by a row are not expanded)",
    [("col_in[static_cast<std::size_t>(k)] = 1;\n                stack.push_back(k);",
      "col_in[static_cast<std::size_t>(k)] = 1;")],
    ["F1_ProbeW_NoPassTier"])

mut("M12", "v2 data weights 1/max|a_ji| instead of 1/m_i (not row-scale invariant)",
    [("w1(a) = hat_ev.m(a) > 0.0 ? 1.0 / hat_ev.m(a) : 0.0;",
      "{ double mx = 0.0; for (Index j = 0; j < comp.nu(); ++j) { mx = std::max(mx, std::abs(comp.b(a, j))); } w1(a) = mx > 0.0 ? 1.0 / mx : 0.0; }")],
    ["F15_PowerOfTwoMetamorphic"])  # killed by base 2 (inconsistent LS over a two-row column)

STALE_DECL = "namespace {\n\nconstexpr double kUnitRoundoff"
STALE_FILL = ("    out.lambda_e = lambda_e;\n    out.lambda_i = lambda_i;\n    out.z = z;\n",
              "    out.lambda_e = lambda_e;\n    out.lambda_i = lambda_i;\n    out.z = z;\n"
              "    g_stale_atl = Vec::Zero(n);\n    g_stale_m = Vec::Zero(n);\n"
              "    for (Index si = 0; si < n; ++si) {\n"
              "        const ColumnVals sv = read_column(f, si, lambda_e, lambda_i);\n"
              "        g_stale_atl(si) = sv.r - f.hx_(si) - qp.g(si);\n        g_stale_m(si) = sv.m;\n    }\n")
STALE_GLOBALS = (STALE_DECL, "namespace {\nthread_local Vec g_stale_atl;\nthread_local Vec g_stale_m;\nthread_local std::vector<char> g_in_f;\n\nconstexpr double kUnitRoundoff")

mut("M13", "stale scale: the candidate check reads t(lambda^) instead of its own t*",
    [STALE_GLOBALS, STALE_FILL,
     ("const double r = v.r, m = v.m, mA = v.m_a, t = v.t;",
      "const double r = v.r, m = v.m, mA = v.m_a;\n        const double t = std::max({std::abs(f.qp_.g(i)), std::abs(f.hx_(i)), std::abs(g_stale_atl(i))});")],
    ["F6_StaleScaleIsARefusal"])

mut("M13b", "stale magnitude: the rounding allowance reads m(lambda^) instead of m*",
    [STALE_GLOBALS, STALE_FILL,
     ("return std::abs(v.r) - f.c_(i) * kUnitRoundoff * v.m;",
      "return std::abs(v.r) - f.c_(i) * kUnitRoundoff * (static_cast<Index>(g_stale_m.size()) > i ? std::max(v.m, g_stale_m(i)) : v.m);")],
    ["F6_StaleScaleIsARefusal"])

# The write goes into x: the engine's export invariant zeroes z on every FREE variable after the
# gate, so a z(0) write is masked on free columns and the first version of this mutant (z only)
# survived for that reason, not because the neutrality fixture was blind. x is exported untouched.
mut("M18", "the reading writes back into the exported point (x)",
    [("    StationarityWitnessReading out;\n    // ONE try block",
      "    const_cast<Vec &>(x)(0) += 1.0;\n    StationarityWitnessReading out;\n    // ONE try block")],
    ["F18_ReadingIsNeutral"])

# z written at an index whose variable is bound-ACTIVE (variable 2 of decoupled_ineq_qp: g(2) = big
# > 0 against lower(2) = 0, so x(2) sits on its lower bound and z(2) is the live bound multiplier
# the export keeps). The export invariant only zeroes z on FREE variables, so this write reaches
# the returned QpSolution; the bitwise same_solution comparison in F18 must catch it.
mut("M18z", "the reading writes back into z at a bound-active variable",
    [("    StationarityWitnessReading out;\n    // ONE try block",
      "    if (z.size() > 2) {\n        const_cast<Vec &>(z)(2) += 1.0;\n    }\n    StationarityWitnessReading out;\n    // ONE try block")],
    ["F18_ReadingIsNeutral"])

mut("M20", "the scale-floor reading keeps max(1, S_rel)",
    [("const double s_rel = stationarity_relative_scale(qp, x, lambda_e, lambda_i);",
      "const double s_rel = std::max(1.0, stationarity_relative_scale(qp, x, lambda_e, lambda_i));")],
    ["F8_ZeroObjectiveScaleFloorReadings", "F21_ProbeV6_EngineLevel"])

mut("M22", "the dense factor's threads are not pinned",
    [("factor.set_threads(1);", "factor.set_threads(0);")],
    ["F22_ThreadInvariant"])

mut("M23", "the candidate check runs over the failing columns F, not the component C",
    [STALE_GLOBALS,
     ("    out.failing_columns = static_cast<Index>(failing.size());\n",
      "    out.failing_columns = static_cast<Index>(failing.size());\n    g_in_f.assign(static_cast<std::size_t>(n), 0);\n    for (Index fi : failing) { g_in_f[static_cast<std::size_t>(fi)] = 1; }\n"),
     ("        const Index i = comp.cols[static_cast<std::size_t>(a)];\n        const ColumnVals v = read_column(f, i, le, li);",
      "        const Index i = comp.cols[static_cast<std::size_t>(a)];\n        if (!g_in_f[static_cast<std::size_t>(i)]) { ev.r(a) = 0; ev.m(a) = 0; ev.m_a(a) = 0; ev.t(a) = 0; continue; }\n        const ColumnVals v = read_column(f, i, le, li);")],
    ["F23_CheckRunsOverTheComponentNotTheFailingColumns"])


mut("M24", "stage 2 (the tested weights) removed (a completeness mutation)",
    [("            if (!found_exact) {\n                // Stage 2 starts", "            if (false) {\n                // Stage 2 starts")],
    ["F17_TestedWeightsRecoverTheSmallColumn"])

mut("M25", "the null candidate removed (a completeness mutation)",
    [("            add_candidate(kCandidateNull, Vec::Zero(comp.nu()), 0);\n", "")],
    ["FN_NullWinsWhenTheRowIsVisible"])

# ---- the row snap and the flip noise share ( amendment). A snap only generates
# candidates and every verdict is the from-scratch check of the snapped vector, so no snap mutation
# can create a pass: these are completeness / invariance mutations, each with a named killer.
SNAP_READ_THROUGH = ("        const Index k = snap_rows(sd, lam, snap_scratch);\n        add_candidate(id, lam, k);",
                     "        add_candidate(id, lam, 0);")
SNAP_HAT = ("            const Index k = snap_rows(sd, lam, snap_scratch);\n            if (k > 0) {",
            "            const Index k = 0;\n            if (k > 0) {")

mut("MS1", "no snap: snap(lambda^) never built, iterates not read through",
    [SNAP_READ_THROUGH, SNAP_HAT],
    ["FS1_NoiseRowSnapsWhateverTheNoise"])

mut("MS2", "own-included scale: every row's term (S included) counts in T_k",
    [("        for (std::size_t u = 0; u < nu; ++u) {\n            if (in_s[u]) {\n                continue;\n            }\n            const double lam = std::abs(lam_u(static_cast<Index>(u)));\n            for (const SnapData::Entry &e : sd.row_entries[u]) {\n                t(e.col) = std::max(t(e.col), e.abs_a * lam);",
      "        for (std::size_t u = 0; u < nu; ++u) {\n            const double lam = std::abs(lam_u(static_cast<Index>(u)));\n            for (const SnapData::Entry &e : sd.row_entries[u]) {\n                t(e.col) = std::max(t(e.col), e.abs_a * lam);")],
    ["FS3_JointNoiseRowsSnapTogether"])

mut("MS3", "data-only liveness: a column is tested only when its snap-proof part t_out is nonzero",
    [("                const double tk = t(e.col);", "                const double tk = sd.t_out(e.col) > 0.0 ? t(e.col) : 0.0;")],
    ["FS2_SmallNeededMultiplierIsNeverSnapped"])

mut("MS4", "absolute snap |lambda_u| <= kappa_z u",
    [("                if (tk > 0.0 && !(e.abs_a * lam <= kZu * tk)) {", "                if (tk >= 0.0 && !(lam <= kZu)) {")],
    ["FS2_SmallNeededMultiplierIsNeverSnapped"])

mut("MS5", "kappa_z x 10",
    [("constexpr double kZu = kWitnessSnapFactor * kUnitRoundoff;", "constexpr double kZu = 10.0 * kWitnessSnapFactor * kUnitRoundoff;")],
    ["FS1_NoiseRowSnapsWhateverTheNoise"])

mut("MS6", "kappa_z / 10",
    [("constexpr double kZu = kWitnessSnapFactor * kUnitRoundoff;", "constexpr double kZu = 0.1 * kWitnessSnapFactor * kUnitRoundoff;")],
    ["FS1_NoiseRowSnapsWhateverTheNoise"])

mut("MS8", "one pass instead of the fixed point",
    [("        if (!changed) {\n            return in_s;\n        }\n        in_s = std::move(keep);", "        return keep;")],
    ["FS2_SmallNeededMultiplierIsNeverSnapped"])

mut("FL1", "the flip reading's noise share nu removed (both sides)",
    [("hv.m - nu_hat(k);", "hv.m;"), ("sv.m - nu_star(k);", "sv.m;")],
    ["FF_FlipCountsBeyondTheNoiseShare"])

# ---- the review riders and the exact/floor decision: one mutant per newly covered site.
mut("MEF", "exact turned into floor at the boundary: the candidate evaluation's exact allowance halved",
    [("        const double e = column_excess(f, i, v);",
      "        const double e = std::max(0.0, std::abs(v.r) - 0.5 * f.c_(i) * kUnitRoundoff * v.m);")],
    ["FBd_ResidualInsideTheExactAllowanceIsExact"])

mut("MT1", "t_out ignores equality rows outside U",
    [("                if (!eq_in[static_cast<std::size_t>(it.row())]) {", "                if (false) {")],
    ["FT_RowOutsideUOnAPinnedColumnKeepsTheRowVisible"])

mut("MP1", "the snap test skips pinned columns (entries on free columns only)",
    [("            if (it.value() != 0.0) {\n                sd.row_entries",
      "            if (it.value() != 0.0 && f.is_free_[static_cast<std::size_t>(it.col())]) {\n                sd.row_entries")],
    ["FT_RowOutsideUOnAPinnedColumnKeepsTheRowVisible", "FHx_HessianTermOnADataFreeColumnKeepsTheRowVisible"])

mut("MH1", "|Hx| dropped from t_out (data liveness through g only)",
    [("        double tk = std::max(std::abs(qp.g(k)), std::abs(f.hx_(k)));", "        double tk = std::abs(qp.g(k));")],
    ["FHx_HessianTermOnADataFreeColumnKeepsTheRowVisible"])

mut("MI1", "t_out's in_in test inverted (inequality rows inside U counted, outside ignored)",
    [("                if (!in_in[static_cast<std::size_t>(it.row())]) {", "                if (in_in[static_cast<std::size_t>(it.row())]) {")],
    ["FI_InequalityRowSnapAndOutsideInequalityRow"])

mut("MI2", "inequality rows of U get no snap entries",
    [("            if (it.value() != 0.0) {\n                sd.row_entries",
      "            if (it.value() != 0.0 && eq) {\n                sd.row_entries")],
    ["FI_InequalityRowSnapAndOutsideInequalityRow"])

mut("MS9", "the fixed point capped at two passes",
    [("    for (;;) {\n        for (Index k : sd.cols) {", "    for (int pass_ = 0;; ++pass_) {\n        for (Index k : sd.cols) {"),
     ("        if (!changed) {\n            return in_s;\n        }", "        if (!changed || pass_ == 2) {\n            return in_s;\n        }")],
    ["F3P_ThreePassEvictionChain"])

mut("MSW", "stage-2 iterates not read through the snap",
    [("add_snapped(kCandidateStage2 + static_cast<int>(k), its2[k]);",
      "add_candidate(kCandidateStage2 + static_cast<int>(k), its2[k], 0);")],
    ["FS2W_StageTwoWinnerIsReadThroughTheSnap"])

mut("FL2", "the flip reading's noise share removed on the star side only",
    [("sv.m - nu_star(k);", "sv.m;")],
    ["FNS_UnsnappedFloorWinnerReadsTheStarNoiseShare"])

# completeness mutations formerly detected only by leg L4 (field level there); their unit killers
# read the winning candidate class, which is rounding-robust on these fixtures (the amendment's
# section 3 argues why a tier-level killer would be rounding-fragile)
mut("C3", "zero-magnitude weight factor 2^53 -> 1",
    [("w(a) = best > 0.0 ? best * kWitnessZeroMagnitudeWeight : 1.0;", "w(a) = best > 0.0 ? best * 1.0 : 1.0;")],
    ["FH_ZeroMagnitudeColumnHeldInStageOne"])

mut("C4", "refinement steps 2 -> 0",
    [("for (int k = 0; k <= kWitnessRefinementSteps; ++k) {", "for (int k = 0; k <= 0; ++k) {")],
    ["FR_RefinementWinsInStageOne"])


# ---- the exit data-half reading. Each names its killers; FX3
# (QpWitnessSeam.FX3_*, hven_qp_seam_tests) is the engine-level killer of ME2 and ME3. All are PARITY
# mutants: every named killer must fail under them.
FX3 = "QpWitnessSeam.FX3_KnownC2RefusalIsReadAndCountedOnBothAlgebras"
EXIT_CALL = ("            !certificate_data_half_holds(certificate_reading(qp, ws, x, lambda_e, lambda_i, z),\n"
             "                                         opts.feasibility_tol, opts.optimality_tol);")

mut("ME1", "the exit reading reads (lambda*, z*) instead of the exported multipliers",
    [(EXIT_CALL,
      "            !certificate_data_half_holds(certificate_reading(qp, ws, x,\n"
      "                out.lambda_e.size() == lambda_e.size() ? out.lambda_e : lambda_e,\n"
      "                out.lambda_i.size() == lambda_i.size() ? out.lambda_i : lambda_i,\n"
      "                out.z.size() == z.size() ? out.z : z),\n"
      "                                         opts.feasibility_tol, opts.optimality_tol);")],
    ["FX5_SearchedExactTierReadsTheExportedMultipliers"])

mut("ME2", "the exit reading is constant false",
    [("        out.exit_data_half_refusal =\n            !certificate_data_half_holds(",
      "        out.exit_data_half_refusal =\n            false && !certificate_data_half_holds(")],
    ["FX1_ColumnLocalExitRowPastTenFeasTolRefuses",
     "FX5_SearchedExactTierReadsTheExportedMultipliers", "FX6_NonPassTierStillReadsTheExit", FX3])

mut("ME3", "the exit reading is skipped (false) on non-pass tiers",
    [("        out.exit_data_half_refusal =\n            !certificate_data_half_holds(",
      "        out.exit_data_half_refusal =\n            (out.tier == WitnessTier::kColumnLocal || out.tier == WitnessTier::kExact ||\n"
      "             out.tier == WitnessTier::kFloor) && !certificate_data_half_holds(")],
    ["FX6_NonPassTierStillReadsTheExit", FX3])

mut("ME4", "feasibility_tol and optimality_tol swapped in the exit call",
    [(EXIT_CALL,
      "            !certificate_data_half_holds(certificate_reading(qp, ws, x, lambda_e, lambda_i, z),\n"
      "                                         opts.optimality_tol, opts.feasibility_tol);")],
    ["FX1_ColumnLocalExitRowPastTenFeasTolRefuses"])

mut("ME5", "an exit refusal counted on contract errors",
    [("        ++exp_slot(s, kExpSlotQpWitnessContractErrors);\n        return; // no other reading survives a contract error",
      "        ++exp_slot(s, kExpSlotQpWitnessContractErrors);\n        ++exp_slot(s, kExpSlotQpWitnessExitDataHalfRefusals);\n        return;")],
    ["FX4_ContractErrorCountsNoExitRefusal"])

# ---- the five fold-drop mutants: the experimental store's fold
# (`+=`, which carries the qp.witness_* counters since step 9a of the final API round) dropped at SQP
# fold site k, killed by the SqpWitnessFold test of site k. Sites 1-4 fold through
# accumulate_qp_counters, so their mutant hands it a copy of that site's counters with the
# experimental store cleared; site 5 folds the store itself.
WALK_FOLD = "detail::accumulate_qp_counters(%s, %s.counters);"
UNFOLDED = ("{ QpCounters unfolded = %s.counters; unfolded.diagnostics.experimental = {};"
            " detail::accumulate_qp_counters(%s, unfolded); }")
for _mid, _total, _answer, _killer, _site in (
        ("MF1", "st.record.out.counters", "mj.qs", "MainSubproblemReadsAreFolded", "main subproblem"),
        ("MF2", "st.record.out.counters", "mj.qs_soc", "SocResolveReadsAreFolded", "SOC resolve"),
        ("MF3", "st.record.out.counters", "retried", "CapRetryReadsAreFolded", "cap retry"),
        ("MF4", "out", "qs_e", "ElasticRungReadsAreFolded", "elastic rung")):
    old = WALK_FOLD % (_total, _answer)
    if _mid == "MF4":
        old = old[len("detail::"):]  # this site is inside namespace detail
    mut(_mid, "the witness fold dropped at the %s site" % _site,
        [(old, UNFOLDED % (_answer, _total))], ["SqpWitnessFold." + _killer], file=SQP[_mid])
mut("MF5", "the witness fold dropped at the restoration phase site",
    [("record.out.counters.diagnostics.experimental += phase.counters.diagnostics.experimental;",
      "(void)0;")],
    ["SqpWitnessFold.RestorationPhaseReadsAreFolded"], file=SQP["MF5"])


def run(cmd, cwd, check=True, capture=True):
    r = subprocess.run(cmd, cwd=cwd, shell=isinstance(cmd, str), capture_output=capture, text=True)
    if check and r.returncode != 0:
        raise RuntimeError("command failed (%d): %s\n%s" % (r.returncode, cmd, (r.stdout or "") + (r.stderr or "")))
    return r


# ---- R-SELF and the provenance stamp -----------------------------------------------------------------
def self_blob():
    r = subprocess.run(["git", "hash-object", os.path.abspath(__file__)], capture_output=True, text=True)
    return r.stdout.strip() if r.returncode == 0 else hashlib.sha1(
        b"blob %d\0" % os.path.getsize(__file__) + open(__file__, "rb").read()).hexdigest()


def stamp(blob):
    r = subprocess.run(["git", "-C", HERE, "rev-parse", "--show-toplevel"], capture_output=True, text=True)
    top = r.stdout.strip() if r.returncode == 0 else None
    commit = "unknown"
    if top:
        r = subprocess.run(["git", "-C", top, "rev-parse", "HEAD"], capture_output=True, text=True)
        commit = r.stdout.strip() or "unknown"
    print("R-SELF blob %s %s" % (blob, os.path.relpath(os.path.abspath(__file__), top) if top else __file__))
    print("STAMP toolchain=python%s host=%s utc=%s qpcs-m8=%s"
          % (platform.python_version(), socket.gethostname(),
             datetime.datetime.now(datetime.timezone.utc).strftime("%Y-%m-%dT%H:%M:%SZ"), commit))
    return top


def check_self(blob, top, instruments):
    path = instruments or os.path.join(ROOT, "docs", "notes", "data", "2026-11-m8-qpcs", "legs-r3", "INSTRUMENTS.txt")
    if not os.path.exists(path):
        if instruments:
            return "INSTRUMENTS file %s does not exist" % instruments
        print("R-SELF UNPINNED (no legs-r3/INSTRUMENTS.txt; stage-2 rehearsal use)")
        return None
    rel = os.path.relpath(os.path.abspath(__file__), top) if top else os.path.basename(__file__)
    seen = 0
    for line in open(path):
        f = line.split()
        if len(f) >= 3 and (f[1] == rel or f[1].endswith("/" + os.path.basename(__file__))):
            seen += 1
            if f[2] != blob:
                return "blob %s differs from the INSTRUMENTS.txt line (%s)" % (blob, f[2])
    if seen == 0:
        return "no INSTRUMENTS.txt line names this instrument"
    print("R-SELF PASS (%d INSTRUMENTS.txt line(s))" % seen)
    return None


# ---- build plumbing ----------------------------------------------------------------------------------
def compile_flags(cc, tu, where):
    """The compiler and flags the build recorded for `tu` compiled into `where` ('hven.dir' for the
    production library, 'hven_testing_library.dir' for the HVEN_TESTING objects the seam executables
    link)."""
    entry = []
    for e in cc:
        if not e["file"].endswith(tu):
            continue
        toks = shlex.split(e["command"])
        if "-o" in toks and ("/" + where + "/") in toks[toks.index("-o") + 1]:
            entry.append(toks)
    if len(entry) != 1:
        raise RuntimeError("expected exactly one compile_commands entry for %s in %s, got %d" % (tu, where, len(entry)))
    cmd = entry[0]
    flags, i = [], 1
    while i < len(cmd):
        a = cmd[i]
        if a in ("-o", "-MF", "-MT", "-MQ"):
            i += 2
            continue
        if a in ("-c", "-MD", "-MMD"):
            i += 1
            continue
        if a.endswith(tu):
            i += 1
            continue
        flags.append(a)
        i += 1
    return cmd[0], flags


def link_command(build, exe):
    """(link tokens, index of -o, index of the libhven.a token or None)."""
    raw = run(["ninja", "-t", "commands", exe], build).stdout.strip().splitlines()[-1]
    segs = [sg.strip() for sg in raw.split("&&")]
    segs = [sg for sg in segs if sg and sg != ":" and " -o " in sg]
    if len(segs) != 1:
        raise RuntimeError("expected exactly one link segment for %s, got %d" % (exe, len(segs)))
    toks = shlex.split(segs[0])
    li = [k for k, t in enumerate(toks) if t.endswith("libhven.a")]
    return toks, toks.index("-o"), (li[0] if li else None)


def gtest_failures(out):
    names = set()
    for m in re.finditer(r"\[  FAILED  \] ([\w./]+)", out):
        if "." in m.group(1):
            names.add(m.group(1))
    return names


def full_name(k):
    return k if "." in k else "StationarityWitness." + k


def exe_of(killer):
    return EXE_OF_SUITE[full_name(killer).split(".")[0]]


def suite_of(killer):
    return full_name(killer).split(".")[0]


def run_suite(exe_path, suite, build):
    r = run([exe_path, "--gtest_filter=%s.*" % suite], build, check=False)
    return r.returncode, gtest_failures(r.stdout + r.stderr), (r.stdout + r.stderr)


def main():
    argv = sys.argv[1:]
    if not argv or argv[0].startswith("--"):
        print(__doc__)
        return 2
    blob = self_blob()
    top = stamp(blob)
    instruments = argv[argv.index("--instruments") + 1] if "--instruments" in argv else None
    bad = check_self(blob, top, instruments)
    if bad:
        print("R-SELF %s" % bad)
        print("RESULT rc=2 R-SELF")
        return 2
    build = os.path.abspath(argv[0])
    only = argv[argv.index("--only") + 1].split(",") if "--only" in argv else None
    if "--extra" in argv:
        for m in json.load(open(argv[argv.index("--extra") + 1])):
            mut(m["id"], m["desc"], [tuple(p) for p in m["repl"]], m["killers"], file=m.get("file", WITNESS),
                parity=bool(m.get("parity", False)))
    work = os.path.join(build, "witness_mutations")
    os.makedirs(work, exist_ok=True)
    selected = [mid for mid in MUT if not only or mid in only]
    missing = [o for o in (only or []) if o not in MUT]
    if missing:
        print("INVALID unknown mutant id(s) %s" % missing)
        print("RESULT rc=2 INVALID")
        return 2
    srcs = {f: open(os.path.join(ROOT, f)).read() for f in {MUT[m]["file"] for m in selected}}
    # every anchor must occur exactly once BEFORE any compile or run
    invalid = []
    for mid in selected:
        for old, _new in MUT[mid]["repl"]:
            n = srcs[MUT[mid]["file"]].count(old)
            if n != 1:
                invalid.append(mid)
                print("INVALID %s: anchor occurs %d times (want 1) in %s: %r" % (mid, n, MUT[mid]["file"], old[:70]))
    if invalid:
        print("RESULT rc=2 INVALID %s" % " ".join(sorted(set(invalid))))
        return 2
    if "--anchors-only" in argv:
        print("all anchors occur exactly once (%d mutants)" % len(selected))
        print("RESULT rc=0 ANCHORS")
        return 0

    try:
        cc = json.load(open(os.path.join(build, "compile_commands.json")))
        need = sorted({exe_of(k) for m in selected for k in MUT[m]["killers"]})
        links = {e: link_command(build, e) for e in need}
    except (OSError, RuntimeError, ValueError) as ex:
        print("BASELINE the build is not usable: %s" % str(ex)[-400:].replace("\n", " | "))
        print("RESULT rc=2 BASELINE")
        return 2

    def exe_path(exe):
        toks, oi, _li = links[exe]
        p = toks[oi + 1]
        return p if os.path.isabs(p) else os.path.join(build, p)

    # BASELINE: the unmutated executables must pass every named killer, or a "kill" below would be a
    # failure of clean code.
    killers_of_exe = {e: sorted({full_name(k) for m in selected for k in MUT[m]["killers"] if exe_of(k) == e}) for e in need}
    base_failed = {}
    for e in need:
        suite_names = sorted({n.split(".")[0] for n in killers_of_exe[e]})
        failed_all = set()
        for su in suite_names:
            rc0, failed0, out0 = run_suite(exe_path(e), su, build)
            if rc0 != 0 and not failed0:
                print("BASELINE %s --gtest_filter=%s.* exited %d with no failed test (crash or no tests): %s"
                      % (e, su, rc0, out0[-300:].replace("\n", " | ")))
                print("RESULT rc=2 BASELINE")
                return 2
            failed_all |= failed0
        bad_k = [k for k in killers_of_exe[e] if k in failed_all]
        if bad_k:
            print("BASELINE FAILED on the unmutated %s: named killers %s fail (all failing: %s)"
                  % (e, bad_k, sorted(failed_all)))
            print("RESULT rc=2 BASELINE")
            return 2
        base_failed[e] = failed_all
        if failed_all:
            print("note: baseline failures outside the named killers in %s: %s" % (e, sorted(failed_all)))
        print("baseline: %s passes all %d named killers" % (e, len(killers_of_exe[e])), flush=True)

    results = {}
    for mid in selected:
        m = MUT[mid]
        text = srcs[m["file"]]
        for old, new in m["repl"]:
            text = text.replace(old, new)
        mpath = os.path.join(work, mid + ".cpp")
        open(mpath, "w").write(text)
        exes = sorted({exe_of(k) for k in m["killers"]})
        failed_by_exe = {}
        try:
            for e in exes:
                where = "hven.dir" if e == "hven_qp_tests" else "hven_testing_library.dir"
                cxx, flags = compile_flags(cc, m["file"], where)
                obj = os.path.join(work, "%s.%s.o" % (mid, "prod" if e == "hven_qp_tests" else "seam"))
                # the mutant is compiled from the build folder: a quoted include of a header that
                # stands beside the real source is looked up in the source's folder
                quoted = ["-iquote", os.path.dirname(os.path.join(ROOT, m["file"]))]
                run([cxx] + flags + quoted + ["-c", mpath, "-o", obj], build)
                toks, oi, li = links[e]
                lt = list(toks)
                exe = os.path.join(work, "exe_%s_%s" % (mid, e))
                lt[oi + 1] = exe
                if e == "hven_qp_tests":
                    lt.insert(li, obj)
                else:
                    orig = [k for k, t in enumerate(lt)
                            if "hven_testing_library.dir/" in t and t.endswith("/" + m["file"] + ".o")]
                    if len(orig) != 1:
                        raise RuntimeError("expected exactly one object of %s in the %s link line, got %d"
                                           % (m["file"], e, len(orig)))
                    lt[orig[0]] = obj
                run(lt, build)
                failed = set()
                for su in sorted({suite_of(k) for k in m["killers"] if exe_of(k) == e}):
                    rc1, f1, out1 = run_suite(exe, su, build)
                    if rc1 != 0 and not f1:
                        raise RuntimeError("mutant executable %s crashed or ran no tests (exit %d)" % (e, rc1))
                    failed |= f1
                failed_by_exe[e] = failed
                os.remove(exe)
        except RuntimeError as ex:
            # an uncompilable or unrunnable mutant is a defect of the mutation text, never a kill
            results[mid] = ("INVALID", [], m["desc"])
            print("INVALID %s (mutant does not compile/link/run): %s" % (mid, str(ex)[-600:].replace("\n", " | ")), flush=True)
            continue
        failed_all = set().union(*failed_by_exe.values()) if failed_by_exe else set()
        want = [full_name(k) for k in m["killers"]]
        killed = [k for k in want if k in failed_all]
        if m["parity"]:
            status = "KILLED" if len(killed) == len(want) else ("PARITY" if killed else "SURVIVED")
        else:
            status = "KILLED" if killed else "SURVIVED"
        results[mid] = (status, sorted(failed_all), m["desc"])
        print("%s %s killers=%s killed_by=%s failed=%s  # %s" % (status, mid, want, killed, sorted(failed_all), m["desc"]),
              flush=True)

    inval = sorted(m for m, v in results.items() if v[0] == "INVALID")
    surv = sorted(m for m, v in results.items() if v[0] == "SURVIVED")
    par = sorted(m for m, v in results.items() if v[0] == "PARITY")
    print("summary: %d mutations, %d killed, %d survived %s, %d parity-broken %s, %d invalid %s"
          % (len(results), sum(1 for v in results.values() if v[0] == "KILLED"), len(surv), surv, len(par), par,
             len(inval), inval))
    if inval:
        print("RESULT rc=2 INVALID %s" % " ".join(inval))
        return 2
    if surv or par:
        print("RESULT rc=1 %s" % " ".join(["SURVIVED"] * bool(surv) + ["PARITY"] * bool(par)))
        return 1
    print("RESULT rc=0 PASS")
    return 0


if __name__ == "__main__":
    sys.exit(main())

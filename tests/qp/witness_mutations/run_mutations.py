#!/usr/bin/env python3
# Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
# (see LICENSE).
"""Mutation dry run for the stationarity-witness reading (M8 QPC-S).

usage: run_mutations.py <build dir> [--only M5,M6] [--jobs-lane]

The build dir must hold a built `hven_qp_tests` (ninja). Each mutation copies
src/qp/walk/stationarity_witness.cpp, applies a list of exact (old, new) string replacements
(each `old` must occur EXACTLY ONCE: a stale anchor fails loudly, never silently), compiles that
one translation unit with the flags the build recorded for the real one, links the test executable
with the mutated object AHEAD of libhven.a (so the engine's own call resolves to the mutant), runs
`StationarityWitness.*`, and runs `StationarityWitness.*`. A BASELINE run of the UNMUTATED build comes first and aborts the
script if any named killer fails there (a killer that fails on clean code would "kill" every
mutation for the wrong reason). A mutation is KILLED when at least one of its named killers fails
under it, and SURVIVED otherwise (the script then exits non-zero).

The production tree is never touched: everything is written under <build dir>/witness_mutations/.
Run it under box-lane; it compiles one TU and links per mutation.
"""
import json
import os
import re
import shlex
import subprocess
import sys

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", "..", ".."))
SRC = os.path.join(ROOT, "src", "qp", "walk", "stationarity_witness.cpp")

# id -> (description, [(old, new), ...], [killer test names (suffix after StationarityWitness.)])
MUT = {}


def mut(mid, desc, repl, killers):
    MUT[mid] = (desc, repl, killers)


mut("M1", "component-maximum floor admitted as a pass rank (ev.rho_comp in rank)",
    [("(ev.rho_loc <= 1.0 ? 1 : 2)", "(ev.rho_comp <= 1.0 ? 1 : 2)")],
    ["F1_ProbeW_NoPassTier"])

mut("M2", "local floor joined through the global gradient magnitude (a pinned column's |g|)",
    [("const double e_loc = std::max(0.0, base - kKw * kUnitRoundoff * mA);",
      "const double e_loc = std::max(0.0, base - kKw * kUnitRoundoff * (mA + f.qp.g.lpNorm<Eigen::Infinity>()));")],
    ["F3_ReviewProbe_RowlessRefusal"])

mut("M3", "a global u-floor on the column residual (over the whole problem's magnitude)",
    [("return std::abs(v.r) - f.c(i) * kUnitRoundoff * v.m;",
      "return std::abs(v.r) - f.c(i) * kUnitRoundoff * v.m - 100.0 * kUnitRoundoff * f.mhg.lpNorm<Eigen::Infinity>();")],
    ["F4_DecoupledSmallCRowlessRefusal"])

mut("M4", "absorption over non-working inequality rows",
    [("if (it.value() != 0.0 && working[static_cast<std::size_t>(j)] &&\n                    !in_in[static_cast<std::size_t>(j)]) {",
      "if (it.value() != 0.0 &&\n                    !in_in[static_cast<std::size_t>(j)]) {")],
    ["F3_ReviewProbe_RowlessRefusal"])

mut("M5", "tau 1x instead of 10x",
    [("tau(kCertificateGateStationarityFactor * otol)", "tau(1.0 * otol)")],
    ["F10_ResidualAtFiveOtolIsColumnLocal"])

mut("M6", "component join over explicit stored zeros",
    [("if (it.value() != 0.0 && f.is_free[static_cast<std::size_t>(k)] &&\n                !col_in[static_cast<std::size_t>(k)]) {",
      "if (f.is_free[static_cast<std::size_t>(k)] &&\n                !col_in[static_cast<std::size_t>(k)]) {"),
     ("for (SpMatCM::InnerIterator it(f.ae_cm, i); it; ++it) {\n                const Index j = it.row();\n                if (it.value() != 0.0 && !eq_in",
      "for (SpMatCM::InnerIterator it(f.ae_cm, i); it; ++it) {\n                const Index j = it.row();\n                if (!eq_in")],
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
    [("++w.witness_numerical_skips;", "++w.witness_exact_passes;")],
    ["SkipsFoldAsSkipsNeverPasses"])

mut("M11", "one-hop component (columns joined by a row are not expanded)",
    [("col_in[static_cast<std::size_t>(k)] = 1;\n                stack.push_back(k);",
      "col_in[static_cast<std::size_t>(k)] = 1;")],
    ["F1_ProbeW_NoPassTier"])

mut("M12", "v2 data weights 1/max|a_ji| instead of 1/m_i (not row-scale invariant)",
    [("w1(a) = hat_ev.m(a) > 0.0 ? 1.0 / hat_ev.m(a) : 0.0;",
      "{ double mx = 0.0; for (Index j = 0; j < comp.nu(); ++j) { mx = std::max(mx, std::abs(comp.B(a, j))); } w1(a) = mx > 0.0 ? 1.0 / mx : 0.0; }")],
    ["F15_PowerOfTwoMetamorphic"])  # killed by base 2 (inconsistent LS over a two-row column)

STALE_DECL = "namespace {\n\nconstexpr double kUnitRoundoff"
STALE_FILL = ("    out.lambda_e = lambda_e;\n    out.lambda_i = lambda_i;\n    out.z = z;\n",
              "    out.lambda_e = lambda_e;\n    out.lambda_i = lambda_i;\n    out.z = z;\n"
              "    g_stale_atl = Vec::Zero(n);\n    g_stale_m = Vec::Zero(n);\n"
              "    for (Index si = 0; si < n; ++si) {\n"
              "        const ColumnVals sv = read_column(f, si, lambda_e, lambda_i);\n"
              "        g_stale_atl(si) = sv.r - f.hx(si) - qp.g(si);\n        g_stale_m(si) = sv.m;\n    }\n")
STALE_GLOBALS = (STALE_DECL, "namespace {\nthread_local Vec g_stale_atl;\nthread_local Vec g_stale_m;\nthread_local std::vector<char> g_in_f;\n\nconstexpr double kUnitRoundoff")

mut("M13", "stale scale: the candidate check reads t(lambda^) instead of its own t*",
    [STALE_GLOBALS, STALE_FILL,
     ("const double r = v.r, m = v.m, mA = v.mA, t = v.t;",
      "const double r = v.r, m = v.m, mA = v.mA;\n        const double t = std::max({std::abs(f.qp.g(i)), std::abs(f.hx(i)), std::abs(g_stale_atl(i))});")],
    ["F6_StaleScaleIsARefusal"])

mut("M13b", "stale magnitude: the rounding allowance reads m(lambda^) instead of m*",
    [STALE_GLOBALS, STALE_FILL,
     ("return std::abs(v.r) - f.c(i) * kUnitRoundoff * v.m;",
      "return std::abs(v.r) - f.c(i) * kUnitRoundoff * (static_cast<Index>(g_stale_m.size()) > i ? std::max(v.m, g_stale_m(i)) : v.m);")],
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
      "        const Index i = comp.cols[static_cast<std::size_t>(a)];\n        if (!g_in_f[static_cast<std::size_t>(i)]) { ev.r(a) = 0; ev.m(a) = 0; ev.mA(a) = 0; ev.t(a) = 0; continue; }\n        const ColumnVals v = read_column(f, i, le, li);")],
    ["F23_CheckRunsOverTheComponentNotTheFailingColumns"])


mut("M24", "stage 2 (the tested weights) removed (a completeness mutation)",
    [("            if (!found_exact) {\n                // Stage 2 starts", "            if (false) {\n                // Stage 2 starts")],
    ["F17_TestedWeightsRecoverTheSmallColumn"])

mut("M25", "the null candidate removed (a completeness mutation)",
    [("            add_candidate(kCandidateNull, Vec::Zero(comp.nu()), 0);\n", "")],
    ["FN_NullWinsWhenTheRowIsVisible"])

# ---- the row snap and the flip noise share (settler C621 amendment). A snap only generates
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

mut("MF1", "the flip reading's noise share nu removed (both sides)",
    [("hv.m - nu_hat(k);", "hv.m;"), ("sv.m - nu_star(k);", "sv.m;")],
    ["FF_FlipCountsBeyondTheNoiseShare"])

# ---- the review riders (M4) and the exact/floor ruling: one mutant per newly covered site.
mut("MEF", "exact turned into floor at the boundary: the candidate evaluation's exact allowance halved",
    [("        const double e = column_excess(f, i, v);",
      "        const double e = std::max(0.0, std::abs(v.r) - 0.5 * f.c(i) * kUnitRoundoff * v.m);")],
    ["FBd_ResidualInsideTheExactAllowanceIsExact"])

mut("MT1", "t_out ignores equality rows outside U",
    [("                if (!eq_in[static_cast<std::size_t>(it.row())]) {", "                if (false) {")],
    ["FT_RowOutsideUOnAPinnedColumnKeepsTheRowVisible"])

mut("MP1", "the snap test skips pinned columns (entries on free columns only)",
    [("            if (it.value() != 0.0) {\n                sd.row_entries",
      "            if (it.value() != 0.0 && f.is_free[static_cast<std::size_t>(it.col())]) {\n                sd.row_entries")],
    ["FT_RowOutsideUOnAPinnedColumnKeepsTheRowVisible", "FHx_HessianTermOnADataFreeColumnKeepsTheRowVisible"])

mut("MH1", "|Hx| dropped from t_out (data liveness through g only)",
    [("        double tk = std::max(std::abs(qp.g(k)), std::abs(f.hx(k)));", "        double tk = std::abs(qp.g(k));")],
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

mut("MF2", "the flip reading's noise share removed on the star side only",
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


# ---- the exit data-half reading (AMENDMENT-QPCS-M8 section 3.5). Each names its reading-level
# killer(s) here; FX3 (QpWitnessSeam.FX3_*, hven_qp_seam_tests), the engine-level killer the
# amendment also lists for ME2 and ME3, is not run by this runner (it runs hven_qp_tests only).
# MF1-MF5 of AMENDMENT-QPCS-M8 section 5 row 8 (fold drops at the five SQP sites, killed by
# SqpWitnessFold.*) mutate src/sqp/sqp_solver.cpp and need hven_sqp_seam_tests: not wired here.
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
     "FX5_SearchedExactTierReadsTheExportedMultipliers", "FX6_NonPassTierStillReadsTheExit"])

mut("ME3", "the exit reading is skipped (false) on non-pass tiers",
    [("        out.exit_data_half_refusal =\n            !certificate_data_half_holds(",
      "        out.exit_data_half_refusal =\n            (out.tier == WitnessTier::kColumnLocal || out.tier == WitnessTier::kExact ||\n"
      "             out.tier == WitnessTier::kFloor) && !certificate_data_half_holds(")],
    ["FX6_NonPassTierStillReadsTheExit"])

mut("ME4", "feasibility_tol and optimality_tol swapped in the exit call",
    [(EXIT_CALL,
      "            !certificate_data_half_holds(certificate_reading(qp, ws, x, lambda_e, lambda_i, z),\n"
      "                                         opts.optimality_tol, opts.feasibility_tol);")],
    ["FX1_ColumnLocalExitRowPastTenFeasTolRefuses"])

mut("ME5", "an exit refusal counted on contract errors",
    [("        ++w.witness_contract_errors;\n        return; // no other reading survives a contract error",
      "        ++w.witness_contract_errors;\n        ++w.witness_exit_data_half_refusals;\n        return;")],
    ["FX4_ContractErrorCountsNoExitRefusal"])


def run(cmd, cwd, check=True, capture=True):
    r = subprocess.run(cmd, cwd=cwd, shell=isinstance(cmd, str), capture_output=capture, text=True)
    if check and r.returncode != 0:
        raise RuntimeError("command failed (%d): %s\n%s" % (r.returncode, cmd, (r.stdout or "") + (r.stderr or "")))
    return r


def main():
    argv = sys.argv[1:]
    if not argv:
        print(__doc__)
        return 2
    build = os.path.abspath(argv[0])
    only = None
    if "--only" in argv:
        only = argv[argv.index("--only") + 1].split(",")
    work = os.path.join(build, "witness_mutations")
    os.makedirs(work, exist_ok=True)
    src = open(SRC).read()
    # every anchor must occur exactly once BEFORE any compile: a drifted anchor (clang-format
    # re-indents multi-line anchors) is found here, not after the first mutants have been built
    anchor_bad = [(mid, old[:70]) for mid, (_d, repl, _k) in MUT.items() for old, _n in repl
                  if src.count(old) != 1]
    if anchor_bad:
        print("ANCHOR CHECK FAILED: %s" % anchor_bad)
        return 4
    if "--anchors-only" in argv:
        print("all anchors occur exactly once")
        return 0
    # the compile command of the real TU
    cc = json.load(open(os.path.join(build, "compile_commands.json")))
    entry = [e for e in cc if e["file"].endswith("src/qp/walk/stationarity_witness.cpp")]
    if not entry:
        raise RuntimeError("no compile_commands entry for stationarity_witness.cpp")
    cmd = shlex.split(entry[0]["command"])
    # drop -o X, -c, -MD/-MT/-MF groups and the source; keep flags
    flags, i = [], 1
    while i < len(cmd):
        a = cmd[i]
        if a in ("-o", "-MF", "-MT", "-MQ"):
            i += 2
            continue
        if a in ("-c", "-MD", "-MMD"):
            i += 1
            continue
        if a.endswith("stationarity_witness.cpp"):
            i += 1
            continue
        flags.append(a)
        i += 1
    # the link command of the test executable: ninja prints `: && <link> && :`, split on `&&` and
    # keep only the segment that links (the one writing -o <executable>)
    raw = run(["ninja", "-t", "commands", "hven_qp_tests"], build).stdout.strip().splitlines()[-1]
    segs = [sg.strip() for sg in raw.split("&&")]
    segs = [sg for sg in segs if sg and sg != ":" and "libhven.a" in sg and " -o " in sg]
    if len(segs) != 1:
        raise RuntimeError("expected exactly one link segment in the ninja command, got %d" % len(segs))
    ltoks = shlex.split(segs[0])
    li = [k for k, t in enumerate(ltoks) if t.endswith("libhven.a")]
    oi = ltoks.index("-o")
    # BASELINE: the unmutated test executable must pass every named killer, or a "kill" below
    # would be a failure of clean code.
    base_exe = [t for t in ltoks[oi + 1:oi + 2]][0]
    base_exe = base_exe if os.path.isabs(base_exe) else os.path.join(build, base_exe)
    all_killers = sorted({k for (_d, _r, ks) in MUT.values() for k in ks})
    r0 = run([base_exe, "--gtest_filter=StationarityWitness.*"], build, check=False)
    out0 = r0.stdout + r0.stderr
    failed0 = set(re.findall(r"\[  FAILED  \] StationarityWitness\.(\w+)", out0))
    bad = [k for k in all_killers if k in failed0]
    if bad:
        print("BASELINE FAILED on the unmutated build: named killers %s fail (all failing: %s); aborting" % (bad, sorted(failed0)))
        return 3
    if failed0:
        print("note: baseline failures outside the named killers: %s" % sorted(failed0))
    print("baseline: all %d named killers pass on the unmutated build" % len(all_killers), flush=True)
    results = {}
    for mid, (desc, repl, killers) in MUT.items():
        if only and mid not in only:
            continue
        text = src
        for old, new in repl:
            n = text.count(old)
            if n != 1:
                raise RuntimeError("%s: anchor occurs %d times (want 1): %r" % (mid, n, old[:70]))
            text = text.replace(old, new)
        mpath = os.path.join(work, mid + ".cpp")
        open(mpath, "w").write(text)
        obj = os.path.join(work, mid + ".o")
        lt = list(ltoks)
        exe = os.path.join(work, "exe_" + mid)
        lt[oi + 1] = exe
        lt.insert(li[0], obj)
        try:
            run([cmd[0]] + flags + ["-c", mpath, "-o", obj], build)
            run(lt, build)
        except RuntimeError as ex:
            # an uncompilable mutant is a defect of the mutation text, never a kill
            results[mid] = ("INVALID", [], desc)
            print("%-5s INVALID  (mutant does not compile/link): %s" % (mid, str(ex)[-600:].replace("\n", " | ")), flush=True)
            continue
        r = run([exe, "--gtest_filter=StationarityWitness.*"], build, check=False)
        out = r.stdout + r.stderr
        failed = set(re.findall(r"\[  FAILED  \] StationarityWitness\.(\w+)", out))
        killed = [k for k in killers if k in failed]
        status = "KILLED" if killed else "SURVIVED"
        results[mid] = (status, sorted(failed), desc)
        print("%-5s %-8s killers=%s failed=%s  # %s" % (mid, status, killers, sorted(failed), desc), flush=True)
        os.remove(exe)
    surv = [m for m, v in results.items() if v[0] != "KILLED"]
    print("summary: %d mutations, %d killed, %d survived %s" % (len(results), len(results) - len(surv), len(surv), surv))
    return 1 if surv else 0


if __name__ == "__main__":
    sys.exit(main())

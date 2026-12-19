#!/usr/bin/env python3
# Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
# (see LICENSE).
"""Completeness-mutation run for leg L4 (design v3 delta section 5: "stage 2 removed, null removed,
the 2^53 factor set to 1, refinement steps set to 0 -- killed by leg L4: replay must match offline").

usage: run_l4_mutations.py <build dir> <work dir> <offline.tsv>... -- <dump dir>...
         [--lane] [--only A,B] [--strict]

--strict compiles the baseline and every mutant with -fno-fast-math -ffp-contract=off (the
production regime is -ffast-math -march=native; see the L4 results note on why the strict build is
the one whose unmutated replay agrees with the offline reference on every dump).

The build dir holds a built `hven_witness_replay` (ninja). Each mutant is a SOURCE copy of
src/qp/walk/stationarity_witness.cpp with exact (old, new) replacements (each `old` must occur
EXACTLY ONCE in the file: a stale anchor fails loudly), compiled with the flags the build recorded
for the real TU and linked into the replay tool AHEAD of libhven.a, as
tests/qp/witness_mutations/run_mutations.py does for the unit-test executable. The production tree
is never touched; everything is written under <work dir>.

For each mutant the replay tool runs over the dump directories, and the result is compared two ways
to the offline reference: the number of dumps whose TIER differs from offline (the baseline,
unmutated replay is run first and printed), and the rows that differ from the baseline replay in
any compared field. A mutant is KILLED by L4 when its replay differs from offline where the
baseline's does not agree-with-offline, i.e. when its tier-mismatch set against offline is not the
baseline's, or any compared field of any row moved from the baseline's. SURVIVED otherwise.
With --lane every compile, link and replay run is wrapped in a serialized-run launcher.
"""
import json
import os
import shlex
import subprocess
import sys

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", "..", ".."))
SRC = os.path.join(ROOT, "src", "qp", "walk", "stationarity_witness.cpp")
HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import compare_l4  # noqa: E402

MUT = {}
DIAG = {}  # id -> (description, extra compile flags): the UNMUTATED source built under other flags


def mut(mid, desc, repl):
    MUT[mid] = (desc, repl)


def diag(did, desc, extra_flags):
    DIAG[did] = (desc, extra_flags)


mut("C1_stage2_removed", "stage 2 (the tested weights) removed",
    [("            if (!found_exact) {\n                // Stage 2 starts", "            if (false) {\n                // Stage 2 starts")])
mut("C2_null_removed", "the null candidate (lambda*_U = 0) removed",
    [("            add_candidate(kCandidateNull, Vec::Zero(comp.nu()), 0);\n", "")])
mut("C3_hard_factor_1", "the zero-magnitude weight factor 2^53 set to 1",
    [("w(a) = best > 0.0 ? best * kWitnessZeroMagnitudeWeight : 1.0;", "w(a) = best > 0.0 ? best * 1.0 : 1.0;")])
mut("C5_snap_removed", "the row snap removed (snap(lambda^) not built, iterates not read through)",
    [("        const Index k = snap_rows(sd, lam, snap_scratch);\n        add_candidate(id, lam, k);",
      "        add_candidate(id, lam, 0);"),
     ("            const Index k = snap_rows(sd, lam, snap_scratch);\n            if (k > 0) {",
      "            const Index k = 0;\n            if (k > 0) {")])
mut("C4_refinement_0", "refinement steps set to 0 (the first regularized solve only)",
    [("for (int k = 0; k <= kWitnessRefinementSteps; ++k) {", "for (int k = 0; k <= 0; ++k) {")])


# Diagnostic variants (not mutations): the same source compiled strict-IEEE, to attribute a
# replay/offline difference to the flag regime's rounding (-ffast-math, -march=native FMA
# contraction) rather than to the algorithm.
diag("D1_strict_fp", "stationarity_witness.cpp compiled -fno-fast-math -ffp-contract=off",
     ["-fno-fast-math", "-ffp-contract=off"])


def run(cmd, cwd, lane, check=True):
    if lane:
        cmd = [os.path.expanduser("~/.local/bin/box-lane"), "--"] + list(cmd)
    r = subprocess.run(cmd, cwd=cwd, capture_output=True, text=True)
    if check and r.returncode != 0:
        raise RuntimeError("command failed (%d): %s\n%s" % (r.returncode, cmd, (r.stdout or "") + (r.stderr or "")))
    return r


def rows_differ(a, b):
    """Dumps whose compared fields differ between two replay TSVs (same field rules as compare_l4)."""
    return [d["file"] for d in compare_l4.compare(a, b)]


def tier_mismatch(off, rep):
    return {d["file"] for d in compare_l4.compare(off, rep) if {"tier", "exact_floor_unpredicted"} & set(d["fields"])}


def main():
    argv = sys.argv[1:]
    lane = "--lane" in argv
    strict = "--strict" in argv
    argv = [a for a in argv if a not in ("--lane", "--strict")]
    extra = ["-fno-fast-math", "-ffp-contract=off"] if strict else []
    only = None
    if "--only" in argv:
        k = argv.index("--only")
        only = argv[k + 1].split(",")
        argv = argv[:k] + argv[k + 2:]
    sep = argv.index("--")
    build, work = os.path.abspath(argv[0]), os.path.abspath(argv[1])
    offs, dumps = argv[2:sep], [os.path.abspath(p) for p in argv[sep + 1:]]
    os.makedirs(work, exist_ok=True)
    src = open(SRC).read()
    bad = [(m, o[:60]) for m, (_d, rp) in MUT.items() for o, _n in rp if src.count(o) != 1]
    if bad:
        print("ANCHOR CHECK FAILED: %s" % bad)
        return 4
    off = {}
    for p in offs:
        off.update(compare_l4.read(p))
    cc = json.load(open(os.path.join(build, "compile_commands.json")))
    entry = [e for e in cc if e["file"].endswith("src/qp/walk/stationarity_witness.cpp")][0]
    cmd = shlex.split(entry["command"])
    flags, i = [], 1
    while i < len(cmd):
        a = cmd[i]
        if a in ("-o", "-MF", "-MT", "-MQ"):
            i += 2
            continue
        if a in ("-c", "-MD", "-MMD") or a.endswith("stationarity_witness.cpp"):
            i += 1
            continue
        flags.append(a)
        i += 1
    raw = run(["ninja", "-t", "commands", "hven_witness_replay"], build, False).stdout.strip().splitlines()[-1]
    segs = [s.strip() for s in raw.split("&&")]
    segs = [s for s in segs if s and s != ":" and "libhven.a" in s and " -o " in s]
    if len(segs) != 1:
        raise RuntimeError("expected exactly one link segment, got %d" % len(segs))
    ltoks = shlex.split(segs[0])
    li = [k for k, t in enumerate(ltoks) if t.endswith("libhven.a")][0]
    oi = ltoks.index("-o")
    base_exe = ltoks[oi + 1]
    base_exe = base_exe if os.path.isabs(base_exe) else os.path.join(build, base_exe)

    def replay(exe, tag):
        out = os.path.join(work, "replay_%s.tsv" % tag)
        r = run([exe, out] + dumps, work, lane, check=False)
        if not os.path.exists(out):
            raise RuntimeError("replay produced no output: %s" % r.stderr)
        return compare_l4.read(out)

    if strict:
        base_exe = os.path.join(work, "exe_baseline_strict")
        lt0 = list(ltoks)
        lt0[oi + 1] = base_exe
        lt0.insert(li, os.path.join(work, "baseline_strict.o"))
        run([cmd[0]] + flags + extra + ["-c", SRC, "-o", os.path.join(work, "baseline_strict.o")], build, lane)
        run(lt0, build, lane)
    base = replay(base_exe, "baseline")
    base_mis = tier_mismatch(off, base)
    print("baseline (unmutated replay vs offline): %d dumps, %d tier mismatches" % (len(base), len(base_mis)), flush=True)
    results = {}
    for mid, (desc, repl) in MUT.items():
        if only and mid not in only:
            continue
        text = src
        for old, new in repl:
            text = text.replace(old, new)
        mpath = os.path.join(work, mid + ".cpp")
        open(mpath, "w").write(text)
        obj = os.path.join(work, mid + ".o")
        exe = os.path.join(work, "exe_" + mid)
        lt = list(ltoks)
        lt[oi + 1] = exe
        lt.insert(li, obj)
        try:
            run([cmd[0]] + flags + extra + ["-c", mpath, "-o", obj], build, lane)
            run(lt, build, lane)
        except RuntimeError as ex:
            results[mid] = ("INVALID", 0, 0, 0)
            print("%-20s INVALID (does not compile/link): %s" % (mid, str(ex)[-400:].replace("\n", " | ")), flush=True)
            continue
        rep = replay(exe, mid)
        mis = tier_mismatch(off, rep)
        moved = rows_differ(base, rep)
        new_mis = sorted(mis - base_mis)
        fixed = sorted(base_mis - mis)
        killed = bool(new_mis) or bool(moved) or bool(fixed)
        results[mid] = ("KILLED" if killed else "SURVIVED", len(mis), len(new_mis), len(moved))
        print("%-20s %-8s tier-mismatches vs offline: %d (baseline %d, newly mismatching %d, now matching %d); "
              "dumps changed vs baseline replay: %d  # %s"
              % (mid, results[mid][0], len(mis), len(base_mis), len(new_mis), len(fixed), len(moved), desc), flush=True)
        if new_mis:
            print("    e.g. %s" % ", ".join(new_mis[:6]))
        by_field = {}
        for d in compare_l4.compare(base, rep):
            for f in d["fields"]:
                by_field[f] = by_field.get(f, 0) + 1
        print("    fields moved vs baseline replay: %s" % by_field)
        os.remove(exe)
    for did, (desc, extra) in DIAG.items():
        if strict or (only and did not in only):
            continue
        mpath = SRC
        obj = os.path.join(work, did + ".o")
        exe = os.path.join(work, "exe_" + did)
        lt = list(ltoks)
        lt[oi + 1] = exe
        lt.insert(li, obj)
        run([cmd[0]] + flags + extra + ["-c", mpath, "-o", obj], build, lane)
        run(lt, build, lane)
        rep = replay(exe, did)
        mis = tier_mismatch(off, rep)
        moved = rows_differ(base, rep)
        print("DIAG %-16s tier-mismatches vs offline: %d (baseline %d); dumps changed vs baseline replay: %d  # %s"
              % (did, len(mis), len(base_mis), len(moved), desc), flush=True)
        os.remove(exe)
    surv = [m for m, v in results.items() if v[0] != "KILLED"]
    print("summary: %d mutants, %d killed, %d not killed %s" % (len(results), len(results) - len(surv), len(surv), surv))
    return 1 if surv else 0


if __name__ == "__main__":
    sys.exit(main())

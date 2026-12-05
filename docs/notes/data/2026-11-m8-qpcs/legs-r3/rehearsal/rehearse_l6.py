#!/usr/bin/env python3
# Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
# (see LICENSE).
"""Rehearsal driver for run_mutations.py (DECLARATION-QPCS-legs-r3 r3-8 cases 33 and 35; matrix column K).

usage: rehearse_l6.py <repo> <build dir> [--keep]

The build dir must hold built hven_qp_tests (Release or Debug). The rehearsal-only mutants are the
committed l6/33-extra-mutants.json (passed with --extra). Case 33: R33A (an anchor that matches nothing)
must be reported INVALID, rc 2; R33B (a parity table naming a killer that does not kill its mutant) must
give rc 1 PARITY. Controls: R33C (the same mutation, true killer only) rc 0; R33D (a non-parity survivor)
rc 1 SURVIVED. Case 35: R-SELF with an altered blob sha rc 2; the unaltered line passes R-SELF.
"""
import os
import shutil
import subprocess
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
TOP = subprocess.run(["git", "-C", HERE, "rev-parse", "--show-toplevel"], capture_output=True, text=True).stdout.strip()
TOOL = os.path.join(TOP, "tests", "qp", "witness_mutations", "run_mutations.py")
EXTRA = os.path.join(HERE, "l6", "33-extra-mutants.json")


def blob(p):
    return subprocess.run(["git", "hash-object", p], capture_output=True, text=True).stdout.strip()


def tool(args):
    r = subprocess.run([sys.executable, TOOL] + args, capture_output=True, text=True)
    res = [l for l in r.stdout.splitlines() if l.startswith("RESULT ")]
    toks = set(res[-1].split()[2:]) if res else {"<no RESULT line>"}
    return r.returncode, toks


def main():
    build = os.path.abspath(sys.argv[2])
    keep = "--keep" in sys.argv
    tmp = tempfile.mkdtemp(prefix="l6-rehearsal-")
    print("L6 rehearsal: run_mutations.py blob %s; extra mutants blob %s; build %s" % (blob(TOOL), blob(EXTRA)[:12], build))
    print("| case | input | expected | observed | match |")
    print("|---|---|---|---|---|")
    bad = 0

    def row(cid, inp, erc, etok, rc, toks):
        nonlocal bad
        ok = rc == erc and toks == etok
        bad += not ok
        print("| %s | %s | rc %d %s | rc %d %s | %s |" % (cid, inp, erc, " ".join(sorted(etok)), rc, " ".join(sorted(toks)),
                                                         "PASS" if ok else "**FAIL**"))

    rc, toks = tool([build, "--extra", EXTRA, "--only", "R33A"])
    row("33a", "R33A (anchor matches nothing)", 2, {"INVALID", "R33A"}, rc, toks)
    rc, toks = tool([build, "--extra", EXTRA, "--only", "R33B"])
    row("33b", "R33B (parity table names F1_ProbeW_NoPassTier, which does not kill it)", 1, {"PARITY"}, rc, toks)
    rc, toks = tool([build, "--extra", EXTRA, "--only", "R33C"])
    row("33-control", "R33C (true killer only, parity)", 0, {"PASS"}, rc, toks)
    rc, toks = tool([build, "--extra", EXTRA, "--only", "R33D"])
    row("33-survivor", "R33D (non-parity, killer does not fail)", 1, {"SURVIVED"}, rc, toks)
    for label, sha, erc, etok in (("altered blob", "0" * 40, 2, {"R-SELF"}), ("correct blob", blob(TOOL), 0, {"ANCHORS"})):
        ip = os.path.join(tmp, "INSTR-%s.txt" % label.replace(" ", "-"))
        open(ip, "w").write("L6 %s %s legs-r3/rehearsal-L6.txt 0000000\n" % (os.path.relpath(TOOL, TOP), sha))
        rc, toks = tool([build, "--anchors-only", "--instruments", ip])
        row("35 (%s)" % label, "INSTRUMENTS.txt line (--anchors-only)", erc, etok, rc, toks)
    if not keep:
        shutil.rmtree(tmp, ignore_errors=True)
    print("L6 rehearsal: %s" % ("ALL PASS" if not bad else "%d FAILING" % bad))
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())

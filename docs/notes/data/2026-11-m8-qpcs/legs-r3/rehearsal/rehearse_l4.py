#!/usr/bin/env python3
# Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
# (see LICENSE).
"""Rehearsal driver for the L4 instruments (DECLARATION-QPCS-legs-r3 r3-8 cases 31, 32, 35):
l4_identity.sh (matrix column G) and compare_l4.py (column H).

usage: rehearse_l4.py <repo> [--keep]

Case 31: `l4-mutants/31a-byte.patch` (one byte changed in include/hven/detail/qp/working_set.h) is
applied to base 7121e69a4 through a throwaway index and committed as a scratch commit (read-tree,
apply --cached, commit-tree); l4_identity.sh on it must report CHANGED, rc 1. `31b.argv` (an
unresolvable commit) must give rc 2 UNRESOLVED. Controls: 7121e69a4 against itself IDENTICAL rc 0.
Case 32: l4/offline-p7.tsv and l4/replay-p7.tsv are the offline reference and the replay over the 1,116
p7 dumps (see l4/PROVENANCE.txt); a copy of the replay file with ONE exit_data_half_refusal value
flipped must give rc 1 DISAGREE; the same pair with 1115 rows rc 2 COUNT; with the exit column removed
rc 2 FIELD; the unmodified pair is the control (reported). Case 35: R-SELF on both instruments.
"""
import os
import shutil
import subprocess
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
LEG = os.path.dirname(HERE)
IDENT = os.path.join(LEG, "l4_identity.sh")
TOP = subprocess.run(["git", "-C", HERE, "rev-parse", "--show-toplevel"], capture_output=True, text=True).stdout.strip()
CMP = os.path.join(TOP, "tests", "qp", "witness_replay", "compare_l4.py")
MUT = os.path.join(HERE, "l4-mutants")
OFF = os.path.join(HERE, "l4", "offline-p7.tsv")
REP = os.path.join(HERE, "l4", "replay-p7.tsv")


def sh(cmd, env=None, check=True):
    r = subprocess.run(cmd, capture_output=True, text=True, env=env)
    if check and r.returncode != 0:
        raise RuntimeError("%s: %s" % (cmd, r.stderr))
    return r


def blob(p):
    return sh(["git", "hash-object", p]).stdout.strip()


def run_tool(cmd):
    r = sh(cmd, check=False)
    res = [l for l in r.stdout.splitlines() if l.startswith("RESULT ")]
    toks = set(res[-1].split()[2:]) if res else {"<no RESULT line>"}
    return r.returncode, toks, r.stdout


def main():
    repo = os.path.abspath(sys.argv[1])
    keep = "--keep" in sys.argv
    tmp = tempfile.mkdtemp(prefix="l4-rehearsal-")
    env = dict(os.environ, GIT_AUTHOR_NAME="rehearsal", GIT_AUTHOR_EMAIL="r@localhost",
               GIT_COMMITTER_NAME="rehearsal", GIT_COMMITTER_EMAIL="r@localhost")
    print("L4 rehearsal: l4_identity.sh blob %s; compare_l4.py blob %s" % (blob(IDENT), blob(CMP)))
    print("| case | instrument | input | input blob | scratch SHA | expected | observed | match |")
    print("|---|---|---|---|---|---|---|---|")
    bad = 0

    def row(cid, inst, inp, ib, scratch, erc, etok, rc, toks):
        nonlocal bad
        ok = rc == erc and toks == etok
        bad += not ok
        print("| %s | %s | %s | %s | %s | rc %d %s | rc %d %s | %s |" % (
            cid, inst, inp, ib[:12], scratch[:12], erc, " ".join(sorted(etok)), rc, " ".join(sorted(toks)),
            "PASS" if ok else "**FAIL**"))

    base = sh(["git", "-C", repo, "rev-parse", "7121e69a4"]).stdout.strip()
    pf = os.path.join(MUT, "31a-byte.patch")
    ienv = dict(env, GIT_INDEX_FILE=os.path.join(tmp, "index31a"))
    sh(["git", "-C", repo, "read-tree", base], env=ienv)
    sh(["git", "-C", repo, "apply", "--cached", pf], env=ienv)
    tree = sh(["git", "-C", repo, "write-tree"], env=ienv).stdout.strip()
    scratch = sh(["git", "-C", repo, "commit-tree", tree, "-p", base, "-m", "l4 rehearsal 31a"], env=env).stdout.strip()
    rc, toks, _ = run_tool([IDENT, repo, scratch])
    row("31a", "l4_identity.sh", "l4-mutants/31a-byte.patch on 7121e69a4", blob(pf), scratch, 1, {"CHANGED"}, rc, toks)
    af = os.path.join(MUT, "31b.argv")
    args = [a.replace("@REPO@", repo) for a in open(af).read().split()]
    rc, toks, _ = run_tool([IDENT] + args)
    row("31b", "l4_identity.sh", "l4-mutants/31b.argv", blob(af), "-", 2, {"UNRESOLVED"}, rc, toks)
    rc, toks, _ = run_tool([IDENT, repo, "7121e69a4"])
    row("31-control", "l4_identity.sh", "7121e69a4 against itself", "-", "-", 0, {"IDENTICAL"}, rc, toks)

    # case 32
    have = os.path.exists(OFF) and os.path.exists(REP)
    if not have:
        print("| 32 | compare_l4.py | l4/offline-p7.tsv, l4/replay-p7.tsv | - | - | rc 1 DISAGREE | INPUT MISSING | **FAIL** |")
        bad += 1
    else:
        lines = open(REP).read().split("\n")
        head = lines[0].split("\t")
        k = head.index("exit_data_half_refusal")
        rows = [l for l in lines[1:] if l]
        assert len(rows) == 1116, len(rows)
        planted = list(rows)
        f = planted[500].split("\t")
        f[k] = "1" if f[k] == "0" else "0"
        planted[500] = "\t".join(f)
        pp = os.path.join(tmp, "replay-planted.tsv")
        open(pp, "w").write("\n".join([lines[0]] + planted) + "\n")
        rc, toks, _ = run_tool([sys.executable, CMP, OFF, pp, "--quiet"])
        row("32", "compare_l4.py", "replay-p7.tsv with row 501's exit_data_half_refusal flipped", blob(REP), "-", 1,
            {"DISAGREE", "STOP"}, rc, toks)
        short = os.path.join(tmp, "replay-short.tsv")
        open(short, "w").write("\n".join([lines[0]] + rows[:-1]) + "\n")
        rc, toks, _ = run_tool([sys.executable, CMP, OFF, short, "--quiet"])
        row("32-count", "compare_l4.py", "replay with 1115 rows", "-", "-", 2, {"COUNT"}, rc, toks)
        nocol = os.path.join(tmp, "replay-nocol.tsv")
        open(nocol, "w").write("\n".join("\t".join(c for i, c in enumerate(l.split("\t")) if i != k)
                                         for l in [lines[0]] + rows) + "\n")
        rc, toks, _ = run_tool([sys.executable, CMP, OFF, nocol, "--quiet"])
        row("32-field", "compare_l4.py", "replay without the exit column", "-", "-", 2, {"FIELD"}, rc, toks)
        rc, toks, out = run_tool([sys.executable, CMP, OFF, REP, "--quiet"])
        ctl = [l for l in out.splitlines() if l.startswith("exit data-half")]
        print("| 32-control | compare_l4.py | the unmodified pair (reported, not a matrix cell) | - | - | rc 0 PASS | rc %d %s; %s | %s |"
              % (rc, " ".join(sorted(toks)), ctl[0] if ctl else "", "PASS" if rc == 0 else "REPORTED"))

    for label, sha, erc, etok in (("altered blob", "0" * 40, 2, {"R-SELF"}), ("correct blob", None, 0, None)):
        for inst, path, cmdf in (("l4_identity.sh", IDENT, lambda ip: [IDENT, repo, "7121e69a4", "--instruments", ip]),
                                 ("compare_l4.py", CMP, lambda ip: [sys.executable, CMP, OFF, REP, "--quiet", "--instruments", ip])):
            if inst == "compare_l4.py" and not have:
                continue
            ip = os.path.join(tmp, "INSTR-%s-%s.txt" % (inst, label.replace(" ", "-")))
            open(ip, "w").write("L4 %s %s legs-r3/rehearsal-L4.txt 0000000\n" % (os.path.relpath(path, TOP), sha or blob(path)))
            rc, toks, _ = run_tool(cmdf(ip))
            if sha is None:  # the positive control: R-SELF passes, the verdict is the tool's own
                ok = "R-SELF" not in toks and rc in (0, 1)
                bad += not ok
                print("| 35 (correct blob) | %s | INSTRUMENTS.txt line | - | - | R-SELF PASS | rc %d %s | %s |"
                      % (inst, rc, " ".join(sorted(toks)), "PASS" if ok else "**FAIL**"))
            else:
                row("35 (altered blob)", inst, "INSTRUMENTS.txt line", "-", "-", erc, etok, rc, toks)
    if not keep:
        shutil.rmtree(tmp, ignore_errors=True)
    print("L4 rehearsal: %s" % ("ALL PASS" if not bad else "%d FAILING" % bad))
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())

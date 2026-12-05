#!/usr/bin/env python3
# Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
# (see LICENSE).
"""Rehearsal driver for c2_static_guard.py (DECLARATION-QPCS-legs-r3 r3-8 cases 30, 35, 36-41, as read
under r4-4 rows 6-14: base f02e11035). Prints the evidence table.

usage: rehearse_guard.py <repo> [--keep]

Every mutant is a committed `.patch` file in guard-mutants/, applied to f02e11035 through a throwaway index
(read-tree, apply --cached, commit-tree: no work tree is checked out) and committed as a scratch commit; the case records base SHA, the patch's git blob sha, the scratch commit
SHA, the expected and the observed rc and rule tokens. The patch (not the scratch SHA) is the durable
input. Exit status 0 iff every case matches its expected value.
"""
import os
import re
import shutil
import subprocess
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
GUARD = os.path.join(os.path.dirname(HERE), "c2_static_guard.py")
MUT = os.path.join(HERE, "guard-mutants")
BASE = "f02e11035"

# id, patch/argv file stem, flag, expected rc, expected result tokens (a set; PASS for rc 0)
CASES = [
    ("30a", None, False, 0, {"PASS"}),
    ("30b", "30b-benign-rename", False, 0, {"PASS"}),
    ("30c", "30c-moved-kOptimal", False, 0, {"PASS"}),
    ("30d", "30d-enum-four", False, 0, {"PASS"}),
    ("30e", "30e-enum-kDataHalf", False, 1, {"G1", "G2"}),
    ("30f", "30f-enum-kExtra", False, 1, {"G2"}),
    ("30g", "30g-gate-refusal-write", False, 1, {"G3"}),
    ("30h", "30h-gate-refusal-write-testing", False, 1, {"G3"}),
    ("30i", "30i-data-half-call", False, 1, {"G4"}),
    ("30j", "30j-new-status-branch", False, 1, {"G6"}),
    ("30k", "30k-added-witness-cpp", False, 1, {"G5"}),
    ("36a", "36a-if-defined", False, 2, {"PP-FORM"}),
    ("36b", "36b-ifndef", False, 2, {"PP-FORM"}),
    ("36c", "36c-elif", False, 2, {"PP-FORM"}),
    ("37a", "37a-unclosed", False, 2, {"PP-UNBALANCED"}),
    ("37b", "37b-stray-endif", False, 2, {"PP-UNBALANCED"}),
    ("38a", "38a-invalid-utf8", False, 2, {"UNREADABLE"}),
    ("39a", "@39a.argv", None, 2, {"BAD-COMMIT"}),
    ("39b", "@39b.argv", None, 2, {"BAD-COMMIT"}),
    ("40a", "@40a.argv", None, 2, {"EMPTY-SET"}),
    ("40b", "40b-docs-only", True, 2, {"EMPTY-SET"}),
    ("41a", "41a-benign-added-file", True, 0, {"PASS"}),
    ("41b", "41b-benign-deleted-file", True, 0, {"PASS"}),
]


def sh(cmd, cwd=None, env=None, check=True):
    r = subprocess.run(cmd, cwd=cwd, capture_output=True, text=True, env=env)
    if check and r.returncode != 0:
        raise RuntimeError("%s: %s" % (cmd, r.stderr))
    return r


def blob(path):
    return sh(["git", "hash-object", path]).stdout.strip()


def guard(args, extra_env=None):
    r = subprocess.run([sys.executable, GUARD] + args, capture_output=True, text=True)
    res = [l for l in r.stdout.splitlines() if l.startswith("RESULT ")]
    toks = set(res[-1].split()[2:]) if res else {"<no RESULT line>"}
    return r.returncode, toks, r.stdout


def main():
    repo = os.path.abspath(sys.argv[1])
    keep = "--keep" in sys.argv
    base_sha = sh(["git", "-C", repo, "rev-parse", BASE]).stdout.strip()
    tmp = tempfile.mkdtemp(prefix="guard-rehearsal-", dir=os.environ.get("REHEARSAL_TMP"))
    env = dict(os.environ, GIT_AUTHOR_NAME="rehearsal", GIT_AUTHOR_EMAIL="r@localhost",
               GIT_COMMITTER_NAME="rehearsal", GIT_COMMITTER_EMAIL="r@localhost")
    print("guard rehearsal: base %s (%s); guard blob %s" % (BASE, base_sha, blob(GUARD)))
    print("| case | base | input | input blob | scratch SHA | expected | observed | match |")
    print("|---|---|---|---|---|---|---|---|")
    bad = 0
    for cid, stem, flag, erc, etok in CASES:
        scratch = "-"
        inp, iblob = "(none: base against itself)", "-"
        if stem is None:
            args = [repo, BASE, BASE]
        elif stem.startswith("@"):
            f = os.path.join(MUT, stem[1:])
            inp, iblob = "guard-mutants/" + stem[1:], blob(f)
            args = [a.replace("@REPO@", repo) for a in open(f).read().split()]
        else:
            pf = os.path.join(MUT, stem + ".patch")
            inp, iblob = "guard-mutants/%s.patch" % stem, blob(pf)
            idx = os.path.join(tmp, "index-" + cid)
            ienv = dict(env, GIT_INDEX_FILE=idx)
            sh(["git", "-C", repo, "read-tree", base_sha], env=ienv)
            sh(["git", "-C", repo, "apply", "--cached", pf], env=ienv)
            tree = sh(["git", "-C", repo, "write-tree"], env=ienv).stdout.strip()
            scratch = sh(["git", "-C", repo, "commit-tree", tree, "-p", base_sha, "-m", "guard rehearsal " + cid],
                         env=env).stdout.strip()
            args = [repo, BASE, scratch] + (["--require-src-change"] if flag else [])
        rc, toks, _out = guard(args)
        ok = rc == erc and toks == etok
        bad += not ok
        print("| %s | %s | %s | %s | %s | rc %d %s | rc %d %s | %s |" % (
            cid, BASE, inp, iblob[:12], scratch[:12], erc, " ".join(sorted(etok)), rc, " ".join(sorted(toks)),
            "PASS" if ok else "**FAIL**"))
    # the existing commit that carries kDataHalf
    c2 = "98e109d45"
    have = sh(["git", "-C", repo, "cat-file", "-e", c2], check=False).returncode == 0
    if have:
        rc, toks, _ = guard([repo, BASE, c2])
        ok = rc == 1 and "G1" in toks
        bad += not ok
        print("| 30-98e109d45 | %s | existing commit (git cat-file -e succeeded) | - | %s | rc 1 G1 | rc %d %s | %s |"
              % (BASE, c2, rc, " ".join(sorted(toks)), "PASS" if ok else "**FAIL**"))
    else:
        bad += 1
        print("| 30-98e109d45 | %s | existing commit | - | - | rc 1 G1 | commit absent from this repository | **FAIL** |" % BASE)
    # case 35: R-SELF
    gb = blob(GUARD)
    top = sh(["git", "-C", HERE, "rev-parse", "--show-toplevel"]).stdout.strip()
    rel = os.path.relpath(GUARD, top)
    for label, sha, erc2, etok2 in (("altered blob", "0" * 40, 2, {"R-SELF"}), ("correct blob", gb, 0, {"PASS"})):
        ip = os.path.join(tmp, "INSTRUMENTS-%s.txt" % label.replace(" ", "-"))
        open(ip, "w").write("L0 %s %s legs-r3/rehearsal-L0.txt 0000000\n" % (rel, sha))
        rc, toks, _ = guard([repo, BASE, BASE, "--instruments", ip])
        ok = rc == erc2 and toks == etok2
        bad += not ok
        print("| 35 (%s) | %s | INSTRUMENTS.txt line | - | - | rc %d %s | rc %d %s | %s |" % (
            label, BASE, erc2, " ".join(sorted(etok2)), rc, " ".join(sorted(toks)), "PASS" if ok else "**FAIL**"))
    if not keep:
        shutil.rmtree(tmp, ignore_errors=True)
    print("guard rehearsal: %s" % ("ALL PASS" if not bad else "%d FAILING" % bad))
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())

#!/usr/bin/env python3
"""l7_check.py -- the L7 reader: CI on the landing PR (DECLARATION-QPCS-legs-r3 r3-4 row L7, r3-4.11; r4).

  l7_check.py --leg L7 --run-json <committed `gh run view <id> --json headSha,jobs` output> --pr-head <40-hex PR head SHA>
              [--run-id ID] [--instruments F]

rc 0 iff headSha equals the PR head SHA, each of the four declared jobs (linux-clang-release, macos-clang-release, linux-clang-coverage,
windows-clang-release) appears exactly once with conclusion `success`, and no other job concluded `failure`.
rc 1: a declared job missing (JOB-MISSING), appearing more than once (JOB-DUPLICATE), or concluding anything other than `success`:
      `failure` (JOB-FAIL), `cancelled` (JOB-CANCELLED), anything else, including skipped, timed_out, null and the empty conclusion of a
      job still running (JOB-NOT-SUCCESS); or an undeclared job that concluded `failure` (JOB-UNDECLARED).
rc 2: headSha different from the PR head (SHA); unparseable input (PARSE: not JSON, no headSha string, no jobs list, a job without a
      string name, a --pr-head that is not 40 hex); this script's blob sha not equal to its INSTRUMENTS line for the leg, or that line
      missing, duplicated or malformed, or its stage-2 commit unresolvable (R-SELF).  rc 2 outranks rc 1: on a refused input the job
      findings are still printed but are not a verdict.
Every finding line begins with its token.  The first two lines are the instrument line (path, blob sha, leg) and the provenance stamp.
The run id (when given) and every job's conclusion are printed for RESULTS (r3-4.11).  This check reads conclusions only: it records no
Accelerate or other hardware value, so nothing here stands for a value observed on real Mac hardware."""
import argparse
import datetime
import json
import os
import re
import socket
import subprocess
import sys

DECLARED = ("linux-clang-release", "macos-clang-release", "linux-clang-coverage", "windows-clang-release")


class Refuse(Exception):
    def __init__(self, token, msg):
        super().__init__(msg)
        self.token, self.msg = token, msg


def git(root, *args):
    p = subprocess.run(["git", "-C", root] + list(args), capture_output=True, text=True)
    return p.returncode, p.stdout.strip()


def self_check(script, leg, instr):
    """R-SELF, printing the instrument line and the stamp first (as r3core.self_check does for the store readers)."""
    here = os.path.dirname(script)
    rc, root = git(here, "rev-parse", "--show-toplevel")
    if rc != 0:
        print("INSTRUMENT %s blob=? leg=%s" % (script, leg))
        raise Refuse("R-SELF", "cannot find the repository of %s" % script)
    rel = os.path.relpath(os.path.realpath(script), os.path.realpath(root))
    rc, me = git(root, "hash-object", script)
    _, head = git(root, "rev-parse", "HEAD")
    _, gv = git(root, "--version")
    print("INSTRUMENT %s blob=%s leg=%s" % (rel, me if rc == 0 else "?", leg))
    print("STAMP toolchain=python%s;%s host=%s utc=%s qpcs-m8=%s" % (
        sys.version.split()[0], gv or "git", socket.gethostname(),
        datetime.datetime.now(datetime.timezone.utc).strftime("%Y-%m-%dT%H:%M:%SZ"), head))
    if rc != 0:
        raise Refuse("R-SELF", "git hash-object failed for %s" % script)
    if not os.path.exists(instr):
        raise Refuse("R-SELF", "INSTRUMENTS file %s is missing" % instr)
    mine = []
    for ln in open(instr):
        t = ln.split()
        if not t or t[0].startswith("#"):
            continue
        if len(t) != 5:
            raise Refuse("R-SELF", "malformed INSTRUMENTS line: %s" % ln.strip())
        if t[0] == leg and t[1] == rel:
            mine.append(t)
    if len(mine) != 1:
        raise Refuse("R-SELF", "INSTRUMENTS has %d lines for %s at leg %s (need exactly 1)" % (len(mine), rel, leg))
    if mine[0][2] != me:
        raise Refuse("R-SELF", "%s blob %s != INSTRUMENTS %s (leg %s)" % (rel, me, mine[0][2], leg))
    if git(root, "cat-file", "-e", mine[0][4] + "^{commit}")[0] != 0:
        raise Refuse("R-SELF", "stage-2 commit %s of %s does not resolve" % (mine[0][4], rel))


def load_run(path):
    try:
        with open(path) as h:
            doc = json.load(h)
    except (OSError, ValueError) as e:
        raise Refuse("PARSE", "run JSON %s is unreadable or not JSON: %s" % (path, e))
    if not isinstance(doc, dict) or not isinstance(doc.get("headSha"), str) or not isinstance(doc.get("jobs"), list):
        raise Refuse("PARSE", "run JSON %s needs a string headSha and a jobs list (gh run view --json headSha,jobs)" % path)
    jobs = []
    for i, j in enumerate(doc["jobs"]):
        if not isinstance(j, dict) or not isinstance(j.get("name"), str) or not j["name"]:
            raise Refuse("PARSE", "jobs[%d] has no string name" % i)
        c = j.get("conclusion")
        if c is not None and not isinstance(c, str):
            raise Refuse("PARSE", "jobs[%d] (%s) has a non-string conclusion %r" % (i, j["name"], c))
        jobs.append((j["name"], c, j.get("status")))
    return doc["headSha"], jobs


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--leg", required=True)
    ap.add_argument("--run-json", required=True)
    ap.add_argument("--pr-head", required=True)
    ap.add_argument("--run-id", default=None)
    ap.add_argument("--instruments", default=None)
    a = ap.parse_args()
    script = os.path.abspath(__file__)
    instr = a.instruments or os.path.join(os.path.dirname(script), "INSTRUMENTS.txt")
    refused, failed = [], []
    try:
        self_check(script, a.leg, instr)
        if a.leg != "L7":
            raise Refuse("R-SELF", "this reader serves leg L7 only, got %s" % a.leg)
        if not re.fullmatch(r"[0-9a-f]{40}", a.pr_head):
            raise Refuse("PARSE", "--pr-head %r is not a 40-hex commit SHA" % a.pr_head)
        head, jobs = load_run(a.run_json)
        print("L7 run=%s headSha=%s pr_head=%s jobs=%d" % (a.run_id or "?", head, a.pr_head, len(jobs)))
        for name, c, s in jobs:
            print("JOB %s conclusion=%s status=%s declared=%s" % (name, "null" if c is None else (c or "''"), s, "yes" if name in DECLARED else "no"))
        if head != a.pr_head:
            refused.append(("SHA", "run headSha %s != PR head %s" % (head, a.pr_head)))
        for d in DECLARED:
            hits = [c for name, c, _ in jobs if name == d]
            if not hits:
                failed.append(("JOB-MISSING", "%s: declared job absent from the run" % d))
            elif len(hits) > 1:
                failed.append(("JOB-DUPLICATE", "%s: declared job appears %d times" % (d, len(hits))))
            elif hits[0] != "success":
                tok = {"failure": "JOB-FAIL", "cancelled": "JOB-CANCELLED"}.get(hits[0], "JOB-NOT-SUCCESS")
                failed.append((tok, "%s: conclusion %s, not success" % (d, "null" if hits[0] is None else (hits[0] or "''"))))
        for name, c, _ in jobs:
            if name not in DECLARED and c == "failure":
                failed.append(("JOB-UNDECLARED", "%s: undeclared job concluded failure" % name))
    except Refuse as e:
        refused.append((e.token, e.msg))
    for tok, msg in refused + failed:
        print("%s %s" % (tok, msg))
    rc = 2 if refused else 1 if failed else 0
    if rc == 0:
        print("PASS the four declared jobs each succeeded exactly once on the PR head; no other job failed")
    print("RESULT l7_check rc=%d refusals=%d failures=%d" % (rc, len(refused), len(failed)))
    return rc


if __name__ == "__main__":
    sys.exit(main())

#!/usr/bin/env python3
"""rehearse_l7.py -- the l7_check.py rehearsal (DECLARATION-QPCS-legs-r3 r3-8 cases 34 and 35, column L; plus every other rc class
r3-4.11 defines).  Reads only committed inputs under legs-r3/rehearsal/l7/ (gen_l7_inputs.py output + the two real run JSONs) and writes
the evidence to stdout in the `CASE ... verdict=PASS|FAIL` form (INTERPRETATIONS-r4 reading 11).

Non-vacuity, per fault case: (1) its passing anchor (the positive control on the same base, or the same JSON under the ok INSTRUMENTS
file) is itself run and must PASS with rc 0 and no finding token; (2) the fault input differs from that anchor by exactly its planted
change (the JSON diff from in/MANIFEST.txt, or the argument / INSTRUMENTS file named on the case line); (3) the observed token SET
equals the expected set exactly (no extra or missing finding); (4) every job-level token line names the planted job.  The first lines
of l7_check's output (INSTRUMENT with the blob, STAMP) are checked on the positive control."""
import os
import re
import subprocess
import sys

here = os.path.dirname(os.path.abspath(__file__))
L = os.path.dirname(os.path.dirname(here))  # legs-r3
TOOL = os.path.join(L, "l7_check.py")
PRE = os.path.join(L, "preflight_leg.sh")
IN, INSTR = os.path.join(here, "in"), os.path.join(here, "instr")
REAL_OK = os.path.join(here, "real-46341112851-dispatch.json")
REAL_PR = os.path.join(here, "real-46347873200-pr.json")
HEAD = "191b6d310dfec4f845e07cb070d0137d2a02dfa1"
OTHER = "f02e11035d117c17a76fcf4528cff4e2acaa4e6a"
TOKENS = ("JOB-FAIL", "JOB-CANCELLED", "JOB-NOT-SUCCESS", "JOB-MISSING", "JOB-DUPLICATE", "JOB-UNDECLARED", "SHA", "PARSE", "R-SELF",
          "INSTR-MISSING", "INSTR-BLOB", "EVIDENCE")
manifest = {ln.split(" | ")[0]: ln.strip() for ln in open(os.path.join(IN, "MANIFEST.txt")) if not ln.startswith("#")}


def run(argv):
    p = subprocess.run(argv, capture_output=True, text=True)
    out = p.stdout + p.stderr
    toks = {}
    for ln in out.splitlines():
        t = ln.split(" ", 1)[0]
        if t in TOKENS:
            toks.setdefault(t, []).append(ln)
    return p.returncode, out, toks


def l7(js, head=HEAD, instr="ok", leg="L7"):
    a = [sys.executable, TOOL, "--leg", leg, "--run-json", js, "--pr-head", head, "--run-id", "rehearsal"]
    if instr is not None:
        a += ["--instruments", os.path.join(INSTR, instr + ".txt")]
    return a


fails = 0


def case(cid, argv, rc_exp, toks_exp, job=None, anchor=None, change=None, show=False):
    global fails
    rc, out, toks = run(argv)
    ok = rc == rc_exp and set(toks) == set(toks_exp)
    if ok and job:
        for t in toks_exp:
            if t.startswith("JOB-") and not all(job in ln for ln in toks[t]):
                ok = False
    if show or not ok:
        for ln in out.splitlines():
            print("  | " + ln)
    else:  # every finding line, so each fault's cause is on the record
        for t in sorted(toks):
            for ln in toks[t]:
                print("  | " + ln)
    fails += not ok
    print("CASE %s expected=%d/%s observed=%d/%s job=%s anchor=%s change=%s verdict=%s" % (
        cid, rc_exp, ",".join(sorted(toks_exp)) or "-", rc, ",".join(sorted(toks)) or "-", job or "-", anchor or "-",
        change or manifest.get(cid.split("@")[0], "-").split(" | ", 1)[-1], "PASS" if ok else "FAIL"))
    return rc, out


# positive controls (the anchors) -------------------------------------------------------------------------------------------------
rc, out = case("pos-real-dispatch", l7(REAL_OK), 0, [], change="none: real run 46341112851 (workflow_dispatch, 191b6d310), ok INSTRUMENTS", show=True)
first = out.splitlines()[:2]
blob = subprocess.run(["git", "-C", L, "hash-object", TOOL], capture_output=True, text=True).stdout.strip()
okhead = len(first) == 2 and first[0].startswith("INSTRUMENT ") and ("blob=%s" % blob) in first[0] and first[1].startswith("STAMP ") \
    and "PASS the four declared jobs" in out
fails += not okhead
print("CASE pos-output-form expected=INSTRUMENT+blob,STAMP,PASS-line observed=%s verdict=%s" % ("as-expected" if okhead else repr(first), "PASS" if okhead else "FAIL"))
case("x6-undeclared-cancelled", l7(os.path.join(IN, "x6-undeclared-cancelled.json")), 0, [], anchor="pos-real-dispatch")

# rc 1 classes --------------------------------------------------------------------------------------------------------------------
A = "pos-real-dispatch"
case("34a-declared-failure", l7(os.path.join(IN, "34a-declared-failure.json")), 1, ["JOB-FAIL"], "macos-clang-release", A)
case("34b-declared-missing", l7(os.path.join(IN, "34b-declared-missing.json")), 1, ["JOB-MISSING"], "windows-clang-release", A)
case("34c-declared-cancelled", l7(os.path.join(IN, "34c-declared-cancelled.json")), 1, ["JOB-CANCELLED"], "linux-clang-release", A)
case("34d-undeclared-failure", l7(os.path.join(IN, "34d-undeclared-failure.json")), 1, ["JOB-UNDECLARED"], "extra-lint", A)
case("x1-declared-duplicate", l7(os.path.join(IN, "x1-declared-duplicate.json")), 1, ["JOB-DUPLICATE"], "linux-clang-coverage", A)
case("x2-declared-skipped", l7(os.path.join(IN, "x2-declared-skipped.json")), 1, ["JOB-NOT-SUCCESS"], "linux-clang-coverage", A)
case("x3-declared-timed-out", l7(os.path.join(IN, "x3-declared-timed-out.json")), 1, ["JOB-NOT-SUCCESS"], "macos-clang-release", A)
case("x4-declared-null", l7(os.path.join(IN, "x4-declared-null.json")), 1, ["JOB-NOT-SUCCESS"], "linux-clang-release", A)
case("x5-declared-running", l7(os.path.join(IN, "x5-declared-running.json")), 1, ["JOB-NOT-SUCCESS"], "windows-clang-release", A)
case("x0-real-pr-coverage-skipped", l7(REAL_PR), 1, ["JOB-NOT-SUCCESS"], "linux-clang-coverage", "pos-real-dispatch (same SHA)",
     "real run 46347873200 (pull_request event, 191b6d310): ci.yml skips linux-clang-coverage on pull_request", show=True)

# rc 2 classes --------------------------------------------------------------------------------------------------------------------
case("34e-sha", l7(REAL_OK, head=OTHER), 2, ["SHA"], anchor=A, change="--pr-head %s instead of %s (JSON unchanged)" % (OTHER, HEAD))
case("x7-sha-and-failure", l7(os.path.join(IN, "x7-sha-and-failure.json"), head=OTHER), 2, ["SHA", "JOB-FAIL"], "macos-clang-release", A,
     "macos-clang-release failure AND --pr-head %s: rc 2 outranks rc 1, both findings printed" % OTHER)
for p in ("p1-not-json", "p2-job-without-name", "p3-non-string-conclusion", "p4-no-jobs-key", "p5-no-headsha"):
    case(p, l7(os.path.join(IN, p + ".json")), 2, ["PARSE"], anchor=A)
case("p6-pr-head-not-40-hex", l7(REAL_OK, head="191b6d310"), 2, ["PARSE"], anchor=A, change="--pr-head 191b6d310 (abbreviated)")
case("p7-run-json-missing", l7(os.path.join(IN, "nonexistent.json")), 2, ["PARSE"], anchor=A, change="--run-json names no file")
for k, ch in (("blob-altered", "the L7 line's blob set to 40 zeros"), ("no-line", "the only line is at leg L5"),
              ("two-lines", "the L7 line duplicated"), ("commit-unresolvable", "the stage-2 commit set to 40 zeros"),
              ("malformed", "the L7 line has 4 fields")):
    case("35-%s" % k, l7(REAL_OK, instr=k), 2, ["R-SELF"], anchor=A, change="INSTRUMENTS file instr/%s.txt: %s (JSON unchanged)" % (k, ch))
case("35-instruments-missing", l7(REAL_OK, instr="nonexistent"), 2, ["R-SELF"], anchor=A, change="--instruments names no file")
case("35-wrong-leg", l7(REAL_OK, leg="L5"), 2, ["R-SELF"], anchor=A, change="--leg L5 (the ok file has no L5 line for this reader)")

# column M, case 35 at leg L7: preflight with l7_check.py missing from the INSTRUMENTS file -> rc 1 INSTR-MISSING ------------------
pre = os.path.join(INSTR, "preflight-l7-missing.txt")
rc, out, toks = run(["bash", PRE, "L7", pre])
okm = rc == 1 and set(toks) == {"INSTR-MISSING"} and all("l7_check.py" in ln for ln in toks["INSTR-MISSING"])
fails += not okm
for ln in out.splitlines():
    print("  | " + ln)
print("CASE 35-M-preflight-l7-instrument-missing expected=1/INSTR-MISSING observed=%d/%s job=l7_check.py anchor=- change=instr/preflight-l7-missing.txt "
      "holds preflight_leg.sh's own L7 line only verdict=%s" % (rc, ",".join(sorted(toks)) or "-", "PASS" if okm else "FAIL"))
print("SUMMARY l7 rehearsal fails=%d" % fails)
sys.exit(1 if fails else 0)

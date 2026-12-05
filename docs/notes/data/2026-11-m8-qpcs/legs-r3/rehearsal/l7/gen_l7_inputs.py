#!/usr/bin/env python3
"""gen_l7_inputs.py <dir> <l7_check blob> <l7_check commit> -- the synthetic inputs of the l7_check.py rehearsal (r3-8 cases 34, 35),
derived from the REAL run JSON real-46341112851-dispatch.json (191b6d310, all four declared jobs success).  Writes each variant to
<dir>/in/<case>.json and the rehearsal INSTRUMENTS files to <dir>/instr/; writes <dir>/in/MANIFEST.txt with each variant's planted change
and its structural diff against the base, which the generator itself checks (non-vacuity: every fault input differs from the passing
base by exactly its planted change).  Deterministic: re-running it reproduces the committed files byte for byte."""
import copy
import json
import os
import sys

d, blob, commit = sys.argv[1], sys.argv[2], sys.argv[3]
PATH = "docs/notes/data/2026-11-m8-qpcs/legs-r3/l7_check.py"
EV = "docs/notes/data/2026-11-m8-qpcs/legs-r3/rehearsal-L7.txt"
base = json.load(open(os.path.join(d, "real-46341112851-dispatch.json")))
os.makedirs(os.path.join(d, "in"), exist_ok=True)
os.makedirs(os.path.join(d, "instr"), exist_ok=True)


def job(doc, name):
    hits = [j for j in doc["jobs"] if j["name"] == name]
    assert len(hits) == 1, name
    return hits[0]


def with_conclusion(name, c):
    v = copy.deepcopy(base)
    job(v, name)["conclusion"] = c
    return v


def without(name):
    v = copy.deepcopy(base)
    v["jobs"] = [j for j in v["jobs"] if j["name"] != name]
    return v


def plus(j):
    v = copy.deepcopy(base)
    v["jobs"].append(j)
    return v


extra_fail = dict(copy.deepcopy(job(base, "linux-clang-release")), name="extra-lint", conclusion="failure", databaseId=1)
extra_cancel = dict(copy.deepcopy(job(base, "linux-clang-release")), name="extra-lint", conclusion="cancelled", databaseId=1)
dup = dict(copy.deepcopy(job(base, "linux-clang-coverage")), databaseId=2)
running = with_conclusion("windows-clang-release", "")
job(running, "windows-clang-release")["status"] = "in_progress"
both = with_conclusion("macos-clang-release", "failure")

variants = {  # case -> (doc, planted change); JSON-level only (the SHA and PARSE-argument cases need no new file)
    "34a-declared-failure": (with_conclusion("macos-clang-release", "failure"), "macos-clang-release conclusion success -> failure"),
    "34b-declared-missing": (without("windows-clang-release"), "windows-clang-release removed"),
    "34c-declared-cancelled": (with_conclusion("linux-clang-release", "cancelled"), "linux-clang-release conclusion success -> cancelled"),
    "34d-undeclared-failure": (plus(extra_fail), "job extra-lint added, conclusion failure"),
    "x1-declared-duplicate": (plus(dup), "a second linux-clang-coverage job added, conclusion success"),
    "x2-declared-skipped": (with_conclusion("linux-clang-coverage", "skipped"), "linux-clang-coverage conclusion success -> skipped"),
    "x3-declared-timed-out": (with_conclusion("macos-clang-release", "timed_out"), "macos-clang-release conclusion success -> timed_out"),
    "x4-declared-null": (with_conclusion("linux-clang-release", None), "linux-clang-release conclusion success -> null"),
    "x5-declared-running": (running, "windows-clang-release conclusion success -> '' and status completed -> in_progress"),
    "x6-undeclared-cancelled": (plus(extra_cancel), "job extra-lint added, conclusion cancelled (not failure: no finding)"),
    "x7-sha-and-failure": (both, "macos-clang-release conclusion success -> failure (run with a wrong --pr-head too)"),
    "p2-job-without-name": (None, "jobs[0].name deleted"),
    "p3-non-string-conclusion": (with_conclusion("linux-clang-release", 1), "linux-clang-release conclusion success -> 1 (a number)"),
    "p4-no-jobs-key": (None, "jobs key deleted"),
    "p5-no-headsha": (None, "headSha key deleted"),
}
v = copy.deepcopy(base)
del v["jobs"][0]["name"]
variants["p2-job-without-name"] = (v, variants["p2-job-without-name"][1])
v = copy.deepcopy(base)
del v["jobs"]
variants["p4-no-jobs-key"] = (v, variants["p4-no-jobs-key"][1])
v = copy.deepcopy(base)
del v["headSha"]
variants["p5-no-headsha"] = (v, variants["p5-no-headsha"][1])


def flat(doc):
    """{path: value} of every leaf, jobs keyed by (name, databaseId) so that order does not matter."""
    out = {}
    if "headSha" in doc:
        out["headSha"] = doc["headSha"]
    if "jobs" not in doc:
        out["<jobs>"] = "<absent>"
        return out
    for j in doc["jobs"]:
        k = "job[%s#%s]" % (j.get("name", "<no name>"), j.get("databaseId"))
        for f in ("name", "conclusion", "status"):
            out["%s.%s" % (k, f)] = j.get(f, "<absent>")
    return out


fb = flat(base)
lines = ["# l7 rehearsal inputs, derived from real-46341112851-dispatch.json (headSha %s); diff = leaves changed vs the base" % base["headSha"]]
for case, (doc, change) in variants.items():
    fv = flat(doc)
    diff = sorted(k for k in set(fb) | set(fv) if fb.get(k, "<absent>") != fv.get(k, "<absent>"))
    assert diff, "%s: identical to the passing base (vacuous)" % case
    with open(os.path.join(d, "in", case + ".json"), "w") as h:
        json.dump(doc, h, indent=1, sort_keys=True)
        h.write("\n")
    lines.append("%s | planted: %s | diff(%d): %s" % (case, change, len(diff), "; ".join(diff)))
with open(os.path.join(d, "in", "p1-not-json.json"), "w") as h:
    h.write('{"headSha": "%s", "jobs": [\n' % base["headSha"])  # truncated: not JSON
lines.append("p1-not-json | planted: the base truncated after the jobs bracket | diff: not JSON")
with open(os.path.join(d, "in", "MANIFEST.txt"), "w") as h:
    h.write("\n".join(lines) + "\n")

instr = {
    "ok": ["L7 %s %s %s %s" % (PATH, blob, EV, commit)],
    "blob-altered": ["L7 %s %s %s %s" % (PATH, "0" * 40, EV, commit)],
    "no-line": ["L5 %s %s %s %s" % (PATH, blob, EV, commit)],
    "two-lines": ["L7 %s %s %s %s" % (PATH, blob, EV, commit)] * 2,
    "commit-unresolvable": ["L7 %s %s %s %s" % (PATH, blob, EV, "0" * 40)],
    "malformed": ["L7 %s %s %s" % (PATH, blob, EV)],
}
pre_l7 = [ln.strip() for ln in open(os.path.join(os.path.dirname(os.path.dirname(os.path.abspath(d))), "INSTRUMENTS.txt"))
          if ln.startswith("L7 docs/notes/data/2026-11-m8-qpcs/legs-r3/preflight_leg.sh ")]
assert len(pre_l7) == 1, "INSTRUMENTS.txt must hold exactly one L7 preflight_leg.sh line"
instr["preflight-l7-missing"] = pre_l7  # preflight's own L7 line only: l7_check.py absent (case 35, column M)
for k, ls in instr.items():
    with open(os.path.join(d, "instr", k + ".txt"), "w") as h:
        h.write("# rehearsal INSTRUMENTS file (%s); fields: leg path git-blob-sha rehearsal-evidence stage-2-commit\n" % k)
        h.write("\n".join(ls) + "\n")
print("GEN variants=%d instruments=%d" % (len(variants) + 1, len(instr)))

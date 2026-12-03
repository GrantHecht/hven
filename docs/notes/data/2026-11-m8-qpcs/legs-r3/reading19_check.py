#!/usr/bin/env python3
"""reading19_check.py -- settler ruling C755 item 6: demonstrate INTERPRETATIONS-r4 reading 19 (no solver rows).

  reading19_check.py derive  --bench <hven-bench-qpcs checkout>
  reading19_check.py rmode   --store <.scratch/legs-r3/store>

derive: (a) re-derives the h1-bootstrap OPTIONS-DIGESTS entries from the FROZEN inputs only -- the table as frozen at 423274bc0 (git
        show), the declared pin alias tu/tu2_spec.json `set_pin_alias`, and i19_run.py's `out["h1-bootstrap"] = out[<sv>]` line (which
        names the alias target's set_version) -- and diffs the derived entries against (i) the 24 lines commit 63b840325 added and (ii)
        the table at HEAD.  The rule has no free choice: every frozen entry whose set_version is the alias target gives exactly one entry
        (arm, label, alias, same digest).  rc 0 iff all three sets are equal and the HEAD table is the frozen table plus the derived set.
rmode:  (b) re-reads the R-MODE digest key of every corpora results.csv row in the store (all arms, all four corpora, superseded rows
        included and counted separately) under the frozen table and under the extended table, and compares with the recorded verdicts:
        L1 run 1 (frozen table) refused exactly the 12 B8/X8 h1-bootstrap rows listed in gate-r3/L1/corpora-run1.txt; L1 relaunch, L2, L3
        (extended table) recorded no R-MODE line.  rc 0 iff both reproduce exactly.  The instruments themselves are re-run separately."""
import ast
import csv
import json
import os
import re
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
DATA = os.path.dirname(HERE)
ROOT = subprocess.check_output(["git", "-C", HERE, "rev-parse", "--show-toplevel"], text=True).strip()
TBL = "docs/notes/data/2026-11-m8-qpcs/runner-r3/OPTIONS-DIGESTS.txt"
FROZEN, FIX = "423274bc0", "63b840325"


def git(*a):
    return subprocess.check_output(["git", "-C", ROOT] + list(a), text=True)


def parse(text):
    out = []
    for ln in text.splitlines():
        t = ln.split()
        if t and not ln.startswith("#"):
            out.append((t[0], t[1], " ".join(t[2:-1]), t[-1]))
    return out


def derive(bench):
    frozen = parse(git("show", "%s:%s" % (FROZEN, TBL)))
    head = parse(open(os.path.join(ROOT, TBL)).read())
    added = [tuple(l[1:].split()[:2]) + (" ".join(l[1:].split()[2:-1]), l[1:].split()[-1])
             for l in git("diff", FROZEN, FIX, "--", TBL).splitlines() if l.startswith("+") and not l.startswith("+++")]
    removed = [l for l in git("diff", FROZEN, FIX, "--", TBL).splitlines() if l.startswith("-") and not l.startswith("---")]
    spec = json.load(open(os.path.join(bench, "tu", "tu2_spec.json")))
    alias = spec["set_pin_alias"]
    src = open(os.path.join(bench, "tu", "i19_run.py")).read()
    assigns = re.findall(r'out\["([^"]+)"\]\s*=\s*out\["([^"]+)"\]', src)
    print("INPUT frozen table %s:%s entries=%d" % (FROZEN, TBL, len(frozen)))
    print("INPUT HEAD table entries=%d; diff %s..%s: +%d -%d" % (len(head), FROZEN, FIX, len(added), len(removed)))
    print("INPUT tu2_spec.json set_pin_alias=%s; i19_run.py alias assignments=%s; bench HEAD %s" % (
        alias, assigns, subprocess.check_output(["git", "-C", bench, "rev-parse", "HEAD"], text=True).strip()))
    rc = 0
    derived = []
    for name, target in sorted(alias.items()):
        tsv = [b for a, b in assigns if a == name]
        cands = sorted({e[2] for e in frozen if e[2].split()[0] == target})
        print("ALIAS %s -> %s: i19_run target set_version %s; frozen-table set_versions of %s: %s" % (name, target, tsv, target, cands))
        if len(tsv) != 1 or cands != tsv:
            print("CHOICE the alias target set_version is not determined uniquely (i19_run %s vs table %s)" % (tsv, cands))
            rc = 1
            continue
        if any(e[2] == name for e in frozen):
            print("CHOICE the frozen table already holds %s entries" % name)
            rc = 1
        derived += [(a, l, name, d) for a, l, sv, d in frozen if sv == tsv[0]]
    print("DERIVED n=%d" % len(derived))
    for e in derived:
        print("DERIVED %s %s %s %s" % e)
    sd, sa = set(derived), set(added)
    hs = set(head)
    ok_added = sd == sa and len(added) == len(sa) and not removed
    ok_head = hs == set(frozen) | sd and len(head) == len(frozen) + len(derived)
    print("DIFF derived vs %s added lines: only-derived=%s only-added=%s removed-lines=%d -> %s" % (
        FIX, sorted(sd - sa), sorted(sa - sd), len(removed), "EQUAL" if ok_added else "DIFFERENT"))
    print("DIFF HEAD table vs frozen + derived: only-HEAD=%s missing-from-HEAD=%s -> %s" % (
        sorted(hs - (set(frozen) | sd)), sorted((set(frozen) | sd) - hs), "EQUAL" if ok_head else "DIFFERENT"))
    rc = rc or (0 if ok_added and ok_head else 1)
    print("RESULT reading19_check derive rc=%d" % rc)
    return rc


CORPORA = ("TRAIN-238", "CAP-238-1", "CAP-238-01", "NLP-46")
ARMS = ("B8", "X8", "RD8", "RD8ON")


def rmode(store):
    frozen = {(a, l, sv): d for a, l, sv, d in parse(git("show", "%s:%s" % (FROZEN, TBL)))}
    ext = {(a, l, sv): d for a, l, sv, d in parse(open(os.path.join(ROOT, TBL)).read())}
    stats = {}
    miss_frozen, miss_ext, bad_frozen, bad_ext = [], [], [], []
    for corpus in CORPORA:
        for arm in ARMS:
            n = ns = 0
            for dp, _, fn in sorted(os.walk(os.path.join(store, corpus, arm))):
                if "results.csv" not in fn:
                    continue
                skip = set()
                if os.path.exists(os.path.join(dp, "superseded.txt")):
                    skip = {l.strip() for l in open(os.path.join(dp, "superseded.txt")) if l.strip()}
                lines = [l for l in open(os.path.join(dp, "results.csv"), newline="") if not l.startswith("#")]
                for r in csv.DictReader(lines):
                    if r["cell_id"] in skip:
                        ns += 1
                        continue
                    n += 1
                    k = (arm, r["options_label"], r["set_version"])
                    cid = r["cell_id"].replace("+qp.stationarity_witness_reading=true", "")
                    for tbl, miss, bad in ((frozen, miss_frozen, bad_frozen), (ext, miss_ext, bad_ext)):
                        if k not in tbl:
                            miss.append((corpus, arm, cid, k))
                        elif tbl[k] != r["options_digest"]:
                            bad.append((corpus, arm, cid, k))
            stats[(corpus, arm)] = (n, ns)
            print("ROWS %s %s read=%d superseded-skipped=%d" % (corpus, arm, n, ns))
    print("TOTAL rows read=%d" % sum(v[0] for v in stats.values()))
    print("FROZEN-TABLE missing=%d mismatched=%d" % (len(miss_frozen), len(bad_frozen)))
    for m in miss_frozen:
        print("FROZEN-MISSING %s %s %s %s" % (m[0], m[1], m[2], m[3]))
    print("EXTENDED-TABLE missing=%d mismatched=%d" % (len(miss_ext), len(bad_ext)))
    for m in miss_ext + bad_ext:
        print("EXTENDED-FAIL %s %s %s %s" % m)
    # recorded verdicts
    run1 = sorted(l.strip() for l in open(os.path.join(DATA, "gate-r3", "L1", "corpora-run1.txt")) if l.startswith("R-MODE "))
    pred = sorted("R-MODE %s %s %s: no OPTIONS-DIGESTS entry for (%s, %s, %s)" % (c, a, cid, *k)
                  for c, a, cid, k in miss_frozen if a in ("B8", "X8"))
    ok1 = run1 == pred and not [b for b in bad_frozen if b[1] in ("B8", "X8")]
    print("RECORDED L1 run 1 (frozen table, arms B8 X8): R-MODE lines recorded=%d predicted=%d -> %s" % (len(run1), len(pred), "REPRODUCED" if ok1 else "DIFFERENT"))
    for x in sorted(set(run1) ^ set(pred)):
        print("  DIFFERS %s" % x)
    rec = {}
    for leg, f, arms in (("L1", "corpora.txt", ("B8", "X8")), ("L2", "corpora.txt", ("B8", "RD8")), ("L3", "corpora.txt", ("B8", "RD8ON"))):
        txt = open(os.path.join(DATA, "gate-r3", leg, f)).read()
        nrec = len([l for l in txt.splitlines() if l.startswith("R-MODE")])
        rcl = [l for l in txt.splitlines() if l.startswith("RESULT ")]
        npred = len([m for m in miss_ext + bad_ext if m[1] in arms])
        ok = nrec == 0 and npred == 0
        rec[leg] = ok
        print("RECORDED %s (extended table, arms %s): R-MODE lines recorded=%d predicted=%d; recorded %s -> %s" % (
            leg, " ".join(arms), nrec, npred, rcl[-1] if rcl else "?", "REPRODUCED" if ok else "DIFFERENT"))
    # the frozen-table prediction for the arms each leg reads, had the table not been extended (context, not a recorded verdict)
    for leg, arms in (("L2", ("B8", "RD8")), ("L3", ("B8", "RD8ON"))):
        print("CONTEXT %s under the frozen table would have refused %d rows (%s)" % (
            leg, len([m for m in miss_frozen if m[1] in arms]), ", ".join(sorted({"%s %s" % (m[1], m[3][2]) for m in miss_frozen if m[1] in arms}))))
    rc = 0 if ok1 and all(rec.values()) and not bad_ext and not miss_ext else 1
    print("RESULT reading19_check rmode rc=%d" % rc)
    return rc


if __name__ == "__main__":
    import argparse
    ap = argparse.ArgumentParser()
    ap.add_argument("mode", choices=("derive", "rmode"))
    ap.add_argument("--bench", default="/home/ghecht/Projects/hven-bench-qpcs")
    ap.add_argument("--store", default=os.path.join(ROOT, ".scratch", "legs-r3", "store"))
    a = ap.parse_args()
    head = git("rev-parse", "HEAD").strip()
    print("INSTRUMENT %s blob=%s qpcs-m8=%s python=%s" % (os.path.relpath(os.path.abspath(__file__), ROOT),
          git("hash-object", os.path.abspath(__file__)).strip(), head, sys.version.split()[0]))
    sys.exit(derive(a.bench) if a.mode == "derive" else rmode(a.store))

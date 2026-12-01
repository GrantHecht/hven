#!/usr/bin/env python3
"""make_columns_r3.py -- writes the frozen-at-stage-2 runner files that can only be derived from the R3 health stores
(DECLARATION-QPCS-legs-r3 r3-8 pre-flight): COLUMNS-results.txt, COLUMNS-counters-hven-sqp.txt, COLUMNS-sensq.txt (from the B8 health
store), OPTIONS-DIGESTS.txt (every (arm, options_label, set_version) -> options_digest of the health rows; INTERPRETATIONS-r4 reading 17) and, with --l5-results, L5-RUNMODE.txt
(the `# run.mode:` header of the exclusive L5 health cell).

  make_columns_r3.py --health <health store root> --out <runner dir> [--l5-results <results.csv of the exclusive L5 health cell>]

Refuses (rc 2) an inconsistent health store: two B8 files of one kind with different column sets, a duplicate column, a witness.* column
on B8, one (arm, label, set_version) with two digests, an arm name outside B8/X8/RD8/RD8ON, a missing B8 file kind.  It reads the store only; it writes
only into --out and never overwrites an existing file (rc 2)."""
import argparse
import csv
import os
import sys

ARMS = ("B8", "X8", "RD8", "RD8ON")


def read(path):
    lines = [ln for ln in open(path, newline="").read().splitlines() if not ln.startswith("#")]
    hdr = {}
    for ln in open(path):
        if ln.startswith("#"):
            k, s, v = ln[1:].lstrip().partition(":")
            if s and k.strip() not in hdr:
                hdr[k.strip()] = v.strip()
    return hdr, list(csv.reader(lines))


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--health", required=True)
    ap.add_argument("--out", required=True)
    ap.add_argument("--l5-results", default=None)
    a = ap.parse_args()
    sets = {"results": None, "counters": None, "sensq": None}
    digests = {}

    def bail(msg):
        print("R-SCHEMA " + msg)
        sys.exit(2)

    def setcols(kind, cols, path):
        if len(set(cols)) != len(cols):
            bail("%s: duplicate column" % path)
        if any(c.startswith("witness.") for c in cols):
            bail("%s: a B8 file carries a witness. column" % path)
        if sets[kind] is None:
            sets[kind] = cols
        elif set(sets[kind]) != set(cols):
            bail("%s: column set differs from the other B8 %s files" % (path, kind))

    for corpus in sorted(os.listdir(a.health)):
        cd = os.path.join(a.health, corpus)
        if corpus == "sensq" or not os.path.isdir(cd):
            continue
        for arm in sorted(os.listdir(cd)):
            if not os.path.isdir(os.path.join(cd, arm)):
                continue
            if arm not in ARMS:
                bail("%s/%s: arm name outside %s" % (corpus, arm, ARMS))
            for dp, _, fn in os.walk(os.path.join(cd, arm)):
                if "results.csv" in fn:
                    _, rows = read(os.path.join(dp, "results.csv"))
                    cols = rows[0]
                    if arm == "B8":
                        setcols("results", cols, os.path.join(dp, "results.csv"))
                        if "counters-hven-sqp.csv" in fn:
                            setcols("counters", read(os.path.join(dp, "counters-hven-sqp.csv"))[1][0], os.path.join(dp, "counters-hven-sqp.csv"))
                    ix = {c: i for i, c in enumerate(cols)}
                    for r in rows[1:]:
                        if not r[ix["set_version"]].strip():
                            bail("%s: a row with an empty set_version" % os.path.join(dp, "results.csv"))
                        k = (arm, r[ix["options_label"]], r[ix["set_version"]])
                        if digests.setdefault(k, r[ix["options_digest"]]) != r[ix["options_digest"]]:
                            bail("%s: label %s set_version %s has two digests" % (arm, k[1], k[2]))
    sp = os.path.join(a.health, "sensq", "B8.csv")
    if os.path.exists(sp):
        setcols("sensq", read(sp)[1][0], sp)
    for k, v in sets.items():
        if v is None:
            bail("no B8 health file of kind %s" % k)
    os.makedirs(a.out, exist_ok=True)
    outs = {"COLUMNS-results.txt": sets["results"], "COLUMNS-counters-hven-sqp.txt": sets["counters"], "COLUMNS-sensq.txt": sets["sensq"]}
    files = dict((n, "\n".join(c) + "\n") for n, c in outs.items())
    files["OPTIONS-DIGESTS.txt"] = "".join("%s %s %s %s\n" % (arm, lab, sv, d) for (arm, lab, sv), d in sorted(digests.items()))
    if a.l5_results:
        h, _ = read(a.l5_results)
        if not h.get("run.mode"):
            bail("%s: no run.mode header" % a.l5_results)
        files["L5-RUNMODE.txt"] = h["run.mode"] + "\n"
    for n in files:
        if os.path.exists(os.path.join(a.out, n)):
            print("R-SCHEMA %s already exists; refusing to overwrite" % os.path.join(a.out, n))
            return 2
    for n, t in files.items():
        open(os.path.join(a.out, n), "w").write(t)
        print("WROTE %s (%d lines)" % (os.path.join(a.out, n), t.count("\n")))
    return 0


if __name__ == "__main__":
    sys.exit(main())

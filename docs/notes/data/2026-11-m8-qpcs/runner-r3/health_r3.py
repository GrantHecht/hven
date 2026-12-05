#!/usr/bin/env python3
"""health_r3.py -- the R3 pre-flight HEALTH cells (DECLARATION-QPCS-legs-r3 r3-8): one cell per (corpus, set, base label) of one arm, run
through the harness's own planner and legs (one box-lane acquisition per leg), into a health store.  Rows are health rows: discarded as
evidence, read only by make_columns_r3.py.  Same planner as `i19_run.py arm`, with the cell list of each (set, base) cut to its first cell.
  health_r3.py <arm> --store ROOT --binary LANE --binaries HARNESS-BINARIES --hven-sha SHA --hven-prefix P [--corpora a,b] [--phase corun|exclusive|all]"""
import argparse
import os
import sys

BENCH = os.environ.get("BENCH", "/home/ghecht/Projects/hven-bench-qpcs")
sys.path.insert(0, os.path.join(BENCH, "tu"))
import i19_run as H  # noqa: E402

ap = argparse.ArgumentParser()
ap.add_argument("arm")
ap.add_argument("--store", required=True)
ap.add_argument("--binary", required=True)
ap.add_argument("--binaries", required=True)
ap.add_argument("--hven-sha", required=True)
ap.add_argument("--hven-prefix", required=True)
ap.add_argument("--corpora", default="TRAIN-238,CAP-238-1,CAP-238-01,NLP-46")
ap.add_argument("--phase", default="all")
ap.add_argument("--one-lane", action="store_true", help="the whole health set inside ONE box-lane acquisition (BOX_LANE must be set): legs are not individually wrapped")
a = ap.parse_args()
spec = H.load_spec()
if not H.check_declared_arm(spec, a.arm, a.binary, a.binaries, a.hven_sha):
    sys.exit("R-PIN %s is not declared in %s" % (a.arm, a.binaries))
full = H.problems_by_set


def first_cell(spec_, corpus):
    out = full(spec_, corpus)
    for s, by_base in out.items():
        for b in by_base:
            by_base[b] = by_base[b][:1]
    return out


H.problems_by_set = first_cell
if a.one_lane and not os.environ.get("BOX_LANE"):
    sys.exit("health_r3: --one-lane needs BOX_LANE (run under box-lane)")
if a.one_lane and a.phase != "corun":
    sys.exit("health_r3: --one-lane is the co-run phase only (exclusive legs take box-lane --exclusive)")
H.run_arm(spec, a.store, a.arm, a.corpora.split(","), a.phase, a.binary, box_lane=None if a.one_lane else "box-lane",
          env=H.arm_env(a.hven_sha, a.hven_prefix))
print("HEALTH_DONE %s" % a.arm)

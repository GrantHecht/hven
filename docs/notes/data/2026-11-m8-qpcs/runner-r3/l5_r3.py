#!/usr/bin/env python3
"""l5_r3.py -- the L5 NLP-46 cells of one arm, serial (DECLARATION-QPCS-legs-r3 r3-4 row L5, r3-10; r4).

  l5_r3.py <RD8|RD8ON> --store <.../store-l5> --cells <gate-r3/L5/L5-cells.txt> --binary LANE --binaries HARNESS-BINARIES
           --hven-sha SHA --hven-prefix P [--dry]

Same planner and legs as `i19_run.py arm` (as health_r3.py uses them), in the EXCLUSIVE phase only, with each (set, base) problem list cut
to the cells named in the L5 cell list that `l5_cells_r3.py` derived from the L3 store.  Every leg (one per base label) is its own
`box-lane --exclusive` acquisition, so the box is released between legs; every row is `run.mode: serial`.  Refuses (exit 2): an arm other
than RD8/RD8ON, a store root whose basename is not store-l5, a cell list with no NLP-46 cell or a duplicate, a listed cell the corpus does
not hold, and running inside box-lane.  --dry prints the planned legs and runs nothing (the rehearsal)."""
import argparse
import os
import sys

BENCH = os.environ.get("BENCH", "/home/ghecht/Projects/hven-bench-qpcs")
sys.path.insert(0, os.path.join(BENCH, "tu"))
import i19_run as H  # noqa: E402

ap = argparse.ArgumentParser()
ap.add_argument("arm")
ap.add_argument("--store", required=True)
ap.add_argument("--cells", required=True)
ap.add_argument("--binary", required=True)
ap.add_argument("--binaries", required=True)
ap.add_argument("--hven-sha", required=True)
ap.add_argument("--hven-prefix", required=True)
ap.add_argument("--dry", action="store_true")
a = ap.parse_args()
if a.arm not in ("RD8", "RD8ON"):
    sys.exit("l5_r3: L5 compares RD8ON against RD8 only, got arm %s" % a.arm)
if os.path.basename(os.path.normpath(a.store)) != "store-l5":
    sys.exit("l5_r3: store root %s is not store-l5 (r3-2)" % a.store)
if os.environ.get("BOX_LANE") and not a.dry:
    sys.exit("l5_r3: run outside box-lane (every leg takes its own --exclusive acquisition)")
want = [ln.split(None, 1)[1].strip() for ln in open(a.cells) if ln.startswith("NLP-46 ")]
if not want or len(set(want)) != len(want):
    sys.exit("l5_r3: cell list %s is empty or holds a duplicate" % a.cells)
keys = set()
for cid in want:
    parts = cid.split("/")
    if len(parts) != 4 or parts[2] != H.LANE:
        sys.exit("l5_r3: malformed cell id %s" % cid)
    keys.add((parts[1], parts[3]))  # (problem, base label)
spec = H.load_spec()
if not H.check_declared_arm(spec, a.arm, a.binary, a.binaries, a.hven_sha):
    sys.exit("R-PIN %s is not declared in %s" % (a.arm, a.binaries))
full = H.problems_by_set
planned = []


def l5_cells(spec_, corpus):
    out = full(spec_, corpus)
    for s, by_base in out.items():
        for b in list(by_base):
            by_base[b] = [p for p in by_base[b] if (p, b) in keys]
            planned.extend((p, b) for p in by_base[b])
            if not by_base[b]:
                del by_base[b]
    return out


H.problems_by_set = l5_cells
log = H.run_arm(spec, a.store, a.arm, ["NLP-46"], "exclusive", a.binary, box_lane="box-lane", dry=a.dry,
                env=H.arm_env(a.hven_sha, a.hven_prefix))
missing = keys - set(planned)
if missing and not a.dry:
    sys.exit("l5_r3: listed cells the NLP-46 corpus does not hold: %s" % sorted(missing))
if a.dry:
    print("L5_DRY %s legs=%d cells_listed=%d cells_planned=%d unmatched=%s" % (a.arm, len(log), len(keys), len(set(planned)), sorted(missing)))
    for w in log:
        print("L5_DRY_LEG exclusive=%s problems=%s" % ("--exclusive" in w, w[w.index("--problems") + 1]))
    sys.exit(2 if missing or len(set(planned)) != len(keys) or not all("--exclusive" in w for w in log) else 0)
print("L5_DONE %s cells=%d" % (a.arm, len(set(planned))))

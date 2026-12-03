#!/usr/bin/env python3
"""l5b_r3.py -- the L5b NLP-46 cells of one arm, serial, inside ONE exclusive hold (INTERPRETATIONS-r4 reading 21; settler ruling C755).

  l5b_r3.py <B8|RD8> --store <.../store-l5b | .../store-l5b-rerun> --cells <cell list> --binary LANE --binaries HARNESS-BINARIES
            --hven-sha SHA --hven-prefix P [--dry]

The same planner and legs as `l5_r3.py` (`i19_run.py`, EXCLUSIVE phase only, each (set, base) problem list cut to the listed cells), with
ONE difference: the legs are NOT wrapped in box-lane.  The caller holds `box-lane --exclusive -- setsid -w` around the whole arm
(reading 21: one hold per arm, never nested), so this script refuses to run unless BOX_LANE=all (the exclusive hold's export).  Every row
is `run.mode: serial`.  Refuses (exit 2 via sys.exit text): an arm other than B8/RD8, a store root whose basename is not store-l5b or
store-l5b-rerun, a cell list with no NLP-46 cell or a duplicate, a listed cell the corpus does not hold, a planned co-run leg, and running
outside an exclusive hold.  --dry prints the planned legs and runs nothing (the rehearsal).  l5_r3.py is not changed."""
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
if a.arm not in ("B8", "RD8"):
    sys.exit("l5b_r3: L5b compares RD8 against B8 only, got arm %s" % a.arm)
if os.path.basename(os.path.normpath(a.store)) not in ("store-l5b", "store-l5b-rerun"):
    sys.exit("l5b_r3: store root %s is not store-l5b or store-l5b-rerun (reading 21)" % a.store)
if not a.dry and os.environ.get("BOX_LANE") != "all":
    sys.exit("l5b_r3: must run inside `box-lane --exclusive -- setsid -w` (BOX_LANE=all), got BOX_LANE=%r" % os.environ.get("BOX_LANE"))
want = [ln.split(None, 1)[1].strip() for ln in open(a.cells) if ln.startswith("NLP-46 ")]
if not want or len(set(want)) != len(want):
    sys.exit("l5b_r3: cell list %s is empty or holds a duplicate" % a.cells)
keys = set()
for cid in want:
    parts = cid.split("/")
    if len(parts) != 4 or parts[2] != H.LANE:
        sys.exit("l5b_r3: malformed cell id %s" % cid)
    keys.add((parts[1], parts[3]))  # (problem, base label)
spec = H.load_spec()
if not H.check_declared_arm(spec, a.arm, a.binary, a.binaries, a.hven_sha):
    sys.exit("R-PIN %s is not declared in %s" % (a.arm, a.binaries))
full = H.problems_by_set
planned = []


def l5b_cells(spec_, corpus):
    out = full(spec_, corpus)
    for s, by_base in out.items():
        for b in list(by_base):
            by_base[b] = [p for p in by_base[b] if (p, b) in keys]
            planned.extend((p, b) for p in by_base[b])
            if not by_base[b]:
                del by_base[b]
    return out


H.problems_by_set = l5b_cells
log = H.run_arm(spec, a.store, a.arm, ["NLP-46"], "exclusive", a.binary, box_lane=None, dry=a.dry,
                env=H.arm_env(a.hven_sha, a.hven_prefix))
missing = keys - set(planned)
corun = [w for w in log if "--corun-width" in w]
if a.dry:
    print("L5B_DRY %s legs=%d cells_listed=%d cells_planned=%d unmatched=%s corun_legs=%d" % (
        a.arm, len(log), len(keys), len(set(planned)), sorted(missing), len(corun)))
    for w in log:
        print("L5B_DRY_LEG boxlane_wrapped=%s corun=%s problems=%s" % ("box-lane" in w[0], "--corun-width" in w, w[w.index("--problems") + 1]))
    sys.exit(2 if missing or len(set(planned)) != len(keys) or corun or any("box-lane" in w[0] for w in log) else 0)
if missing:
    sys.exit("l5b_r3: listed cells the NLP-46 corpus does not hold: %s" % sorted(missing))
if corun:
    sys.exit("l5b_r3: a co-run leg was planned (serial only)")
print("L5B_DONE %s cells=%d" % (a.arm, len(set(planned))))

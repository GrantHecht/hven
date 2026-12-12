#!/usr/bin/env python3
"""harness_binaries_r3.py <BINARIES.txt> <out> -- derives, from the r3 BINARIES.txt (keyed tokens, read by r3core), the harness's own
declared-binaries file (hven-bench-qpcs tu/i19_cells.read_declared_binaries: `declare NAME [options=H0] [set=k:v] prefix=P bin=B lane_src=S
<hven pin sha> <lane sha256>`).  The two formats are different files for different readers; this is a pure re-spelling of the same
fields.  RD8ON carries set=qp.stationarity_witness_reading:true.  Refuses (rc 2) to overwrite."""
import os
import shlex
import sys

if len(sys.argv) != 3:
    sys.exit("usage: harness_binaries_r3.py BINARIES.txt OUT")
src, out = sys.argv[1:]
if os.path.exists(out):
    print("R-PIN %s exists; refusing to overwrite" % out)
    sys.exit(2)
lines = []
for ln in open(src):
    if not ln.strip() or ln.startswith("#"):
        continue
    t = shlex.split(ln)
    arm = t[1]
    kv = dict(x.split("=", 1) for x in t[2:] if not x.startswith("D:"))
    rd = "RD8" if arm == "RD8ON" else arm
    lane = os.path.join(kv["prefix"], "..", "lane", "lanes", "hven", "hven_bench_cell")
    lane = os.path.realpath(lane)
    ex = " set=qp.stationarity_witness_reading:true" if arm == "RD8ON" else ""
    lines.append("declare %s options=H0%s prefix=%s bin=%s lane_src=%s %s %s" % (arm, ex, kv["prefix"], lane, kv["lane_src"], kv["hven_sha"], kv["lane_sha256"]))
open(out, "w").write("\n".join(lines) + "\n")
print("WROTE %s (%d arms)" % (out, len(lines)))

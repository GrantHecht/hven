#!/usr/bin/env python3
"""Gate 1 derived constants (PREFREEZE-GATES.md G1): eta_d from W lines (drop-rule in-window angle runner-up gap
u = (a1 - a2)/a1) and tau_d from HR lines (|hdiag_i| / s_H at the repair ordering). Mass rule: count within +-1/2 decade.
usage: calib_extra.py <rundir> [glob=*__H0.diag]"""
import glob, math, os, sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from diaglines import lines
rd = sys.argv[1]; pat = sys.argv[2] if len(sys.argv) > 2 else "*__H0.diag"
SQ = math.sqrt(10.0)
us, rs = [], []; zeros = 0; hr = 0; drops = 0
for f in sorted(glob.glob(os.path.join(rd, pat))):
    for k, l in lines(f):
        if k == "W":
            t = l.split(); drops += 1
            iw, a1, a2 = int(t[2]), float(t[5]), float(t[6])
            if iw >= 2 and a2 >= 0 and a1 > 0: us.append((a1 - a2) / a1)
        elif k == "HR":
            t = l.split(); hr += 1; sh = float(t[1])
            if not sh > 0: continue
            for e in t[3:]:
                v = abs(float(e.split(":")[1])) / sh
                if v == 0.0: zeros += 1
                else: rs.append(v)
def mass(vals, k): return sum(1 for v in vals if k / SQ <= v <= k * SQ)
def pick(vals, grid, prov):
    best = None
    for g in grid:
        key = (mass(vals, g), abs(math.log10(g) - math.log10(prov)))
        if best is None or key < best[0]: best = (key, g)
    return best[1]
ge = [10 ** (x / 4) for x in range(-32, -3)]
gt = [10 ** (x / 2) for x in range(-40, -7)]
print(f"drops {drops}; in-window angle gaps {len(us)} (zero gaps {sum(1 for u in us if u == 0)}); HR lines {hr}, ratios {len(rs)} nonzero + {zeros} zero")
for g in ge: print(f"  eta_d={g:.3g}: mass {mass(us, g)}")
ed = pick(us, ge, 1.78e-6)
print(f"RULE PICK eta_d = {ed:.3g} (min mass, ties nearest the provisional 1.78e-6); mass at provisional {mass(us, 1.78e-6)}")
for g in gt: print(f"  tau_d={g:.3g}: mass {mass(rs, g)}")
td = pick(rs, gt, 1e-12)
print(f"RULE PICK tau_d = {td:.3g} (min mass, ties nearest the provisional 1e-12); mass at provisional {mass(rs, 1e-12)}")

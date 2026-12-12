#!/usr/bin/env python3
"""P-BAND / I1 / I8 / R1b reader over B, R, X, W, P lines of H0 diag logs.
usage: band.py <rundir> [glob=*__H0.diag]"""
import sys, glob, math, collections, os
rd = sys.argv[1]; pat = sys.argv[2] if len(sys.argv) > 2 else "*__H0.diag"
files = sorted(glob.glob(os.path.join(rd, pat)))
SQ = math.sqrt(10.0)
ru = []        # runner-up kappa per decision ratio test (site 1,3)
allk = []      # every non-setter candidate kappa
Tsets = []     # per decision test: list of (kappa, pi, is_setter)
i1 = collections.Counter(); i1rel = []; marg_tests = 0; ndec = 0; zero_single = 0
cap_edge = collections.Counter(); nR = 0
xl = []; xelig_edge = 0; xcand = 0; nX = 0; xru = []
W = []; Pn = []
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from diaglines import lines
for f in files:
    for kk, l in lines(f):
        c = kk + " " if kk in ("B", "R", "X", "W", "P") else "--"
        if c == "B ":
            t = l.split()
            site = int(t[1]); best = float(t[4]); ft = float(t[5]); pi_set = float(t[7]); pi_max = float(t[8]); rate_set = float(t[9]); nmarg = int(t[10])
            if site not in (1, 3): continue
            ndec += 1
            ents = []
            for e in t[12:]:
                k, j, r, pi = e.split(":")
                ents.append((int(k), int(j), float(r) / ft, float(pi)))
            setter = (int(t[2]), int(t[3]))
            others = [e for e in ents if (e[0], e[1]) != setter]
            if others: ru.append(min(max(e[2], 0.0) for e in others))
            else: ru.append(float("inf"))
            allk.extend(max(e[2], 0.0) for e in others)
            Tsets.append([(max(e[2], 0.0), e[3], (e[0], e[1]) == setter) for e in ents])
            if pi_set >= 0 and pi_max > 0:
                rel = pi_set / pi_max; i1rel.append((best == 0.0, rel, rate_set))
            if rate_set >= 0 and rate_set <= 1e2 * 1e-12: marg_tests += 1
        elif c == "R ":
            t = l.split(); nR += 1
            best = float(t[3]); cap = t[6] == "1"
            if cap and math.isfinite(best) and best > 0:
                d = abs(best - (1 + 1e-9))
                for w in (1e-12, 1e-10, 1e-8, 1e-6):
                    if d <= w: cap_edge[w] += 1
        elif c == "X ":
            t = l.split(); nX += 1
            sig = float(t[5]); tol = float(t[6]); ot = float(t[7]); pick = (int(t[4]), int(t[3]))
            es = []
            for e in t[9:]:
                row, j, m, v, el, fl = e.split(":")
                el = float(el); m = float(m); v = float(v); xcand += 1
                if 10**-0.5 <= el <= 10**0.5: xelig_edge += 1
                if el > 1 and fl[0] == "1" and fl[1] == "0":
                    if (int(row), int(j)) != pick: es.append((max(m, 0.0) - sig * v) / ot)
            xru.append(min(es) if es else float("inf"))
        elif c == "W ":
            t = l.split(); W.append((int(t[1]), int(t[2]), float(t[3]), float(t[4]), float(t[5]), float(t[6])))
        elif c == "P ":
            t = l.split(); Pn.append(float(t[2]))
print(f"files {len(files)}  decision ratio tests (site 1/3, blocking) {ndec}  R lines {nR}  X {nX}  W(drops) {len(W)}")
def hist(vals, lo=-8, hi=4, step=0.5, label=""):
    h = collections.Counter(); n = len(vals); z = sum(1 for v in vals if v == 0); inf = sum(1 for v in vals if not math.isfinite(v))
    for v in vals:
        if v > 0 and math.isfinite(v): h[math.floor(math.log10(v) / step)] += 1
    print(f"  {label}: n={n} zero={z} none/inf={inf}; per {step}-decade bins (log10 lower edge: count):")
    lowc = sum(c for b, c in h.items() if b * step < lo); hic = sum(c for b, c in h.items() if b * step >= hi)
    print(f"    <1e{lo}: {lowc}")
    for b in range(int(lo / step), int(hi / step)):
        print(f"    1e{b*step:+.1f}: {h.get(b,0)}")
    print(f"    >=1e{hi}: {hic}")
print("\n== P-BAND kappa_H: runner-up band residual in units of ftol*scale (kappa needed to admit it)")
hist(ru, label="runner-up kappa")
def mass(vals, k):
    return sum(1 for v in vals if k / SQ <= v <= k * SQ)
grid = [10 ** (e / 4) for e in range(-20, 9)]
print("  edge mass M(kappa_H) = #runner-up within +-1/2 decade | #all candidates within:")
best = None
for k in grid:
    m1 = mass(ru, k); m2 = mass(allk, k)
    print(f"    kappa_H={k:.3g}: runner-up {m1}  candidates {m2}")
    key = (m1, m2, abs(math.log10(k) + 1))
    if best is None or key < best[0]: best = (key, k)
kH = best[1]
print(f"  RULE PICK kappa_H = {kH:.3g} (min runner-up mass, then candidate mass, then nearest 0.1)")
# eta
print("\n== P-BAND eta at kappa_H: u_j = 1 - pi_j / max_T pi over T members")
us = []; tests_T = 0
for T in Tsets:
    mem = [e for e in T if e[0] <= kH or e[2]]
    if len(mem) < 2: continue
    tests_T += 1
    pm = max(e[1] for e in mem)
    if pm <= 0: continue
    for e in mem:
        u = 1 - e[1] / pm
        if u > 0: us.append(u)
print(f"  tests with |T|>1 at kappa_H: {tests_T} of {len(Tsets)}")
hist(us, lo=-16, hi=0, label="u = 1 - pi/max pi")
beste = None
for e in [10 ** (x / 4) for x in range(-32, -3)]:
    m = mass(us, e)
    print(f"    eta={e:.3g}: mass {m}")
    key = (m, abs(math.log10(e) + 3))
    if beste is None or key < beste[0]: beste = (key, e)
print(f"  RULE PICK eta = {beste[1]:.3g}")
# exchange
print("\n== P-BAND delta_m: exchange runner-up edge (m+ - sigma_min v)/opt_tol over eligible non-pick members")
hist(xru, lo=-8, hi=4, label="exchange runner-up")
bestd = None
for d in [10 ** (x / 4) for x in range(-24, 9)]:
    m = mass(xru, d)
    print(f"    delta_m/opt_tol={d:.3g}: mass {m}")
    key = (m, abs(math.log10(d) + 1))
    if bestd is None or key < bestd[0]: bestd = (key, d)
print(f"  RULE PICK delta_m = {bestd[1]:.3g} * opt_tol")
xties = sum(1 for v in xru if v == 0)
print(f"  exchange decisions {nX}; exact sigma ties (runner-up e == 0, m tie-break decides): {xties}")
print(f"\n== I8: select_exchange eligibility edge: candidates with scaled/(kDepCoeffTol*vmax) within +-1/2 decade of 1: {xelig_edge} of {xcand} logged; exchanges {nX}")
print("\n== I1: alpha-setter normalised pivot / largest eligible pivot")
for cls, name in ((True, "zero-length step"), (False, "positive step")):
    rels = [r for z, r, _ in i1rel if z == cls]
    if not rels: continue
    rels.sort(); q = lambda p: rels[min(len(rels) - 1, int(p * len(rels)))]
    small = sum(1 for r in rels if r < 1e-3); tiny = sum(1 for r in rels if r < 1e-6)
    print(f"  {name}: n={len(rels)} median {q(.5):.3g} p10 {q(.1):.3g} p1 {q(.01):.3g}; rel<1e-3 {small} ({100*small/len(rels):.2f}%), rel<1e-6 {tiny}")
print(f"  setter rate <= 1e2*kEngineDenomTol (marginal): {marg_tests} of {ndec} decision tests")
print(f"\n== I1 unit-step cap edge: capped R lines with |best - (1+1e-9)| <= w: " + ", ".join(f"w={w:g}: {cap_edge[w]}" for w in sorted(cap_edge)) + f"  (of {nR} R lines)")
print("\n== R1b drop rule")
nd = len(W)
win_edge = sum(1 for n, iw, b, v2, a1, a2 in W if b > 0 and v2 > 0 and 10**-12.5 <= (b - v2) / b <= 10**-11.5)
win_9 = sum(1 for n, iw, b, v2, a1, a2 in W if b > 0 and v2 > 0 and (b - v2) / b <= 1e-9)
ang_ex = sum(1 for n, iw, b, v2, a1, a2 in W if iw >= 2 and a2 >= 0 and a1 == a2)
ang_12 = sum(1 for n, iw, b, v2, a1, a2 in W if iw >= 2 and a2 >= 0 and a1 > 0 and (a1 - a2) / a1 <= 1e-12)
inwin = sum(1 for w in W if w[1] >= 2)
print(f"  drops {nd}; in-window >=2 (drop_ties) {inwin}; window-edge near-ties (gap in 1e-12 +-1/2 dec) {win_edge}; gap<=1e-9 outside window {win_9}")
print(f"  angle exact ties {ang_ex}; angle rel gap <= 1e-12 (incl exact) {ang_12}")
prim = sum(1 for n, iw, b, v2, a1, a2 in W if (b > 0 and v2 > 0 and 10**-12.5 <= (b - v2) / b <= 10**-11.5) or (iw >= 2 and a2 >= 0 and a1 > 0 and (a1 - a2) / a1 <= 1e-12))
print(f"  PRIMARY near-tie count (window edge OR angle <=1e-12) = {prim} = {100*prim/max(nd,1):.3f}% of drops -> R1b {'IN' if prim >= 0.005*nd else 'OUT (register)'} (rule: >= 0.5%)")
thr = sum(1 for v in Pn if v <= 1e-3); thr6 = sum(1 for v in Pn if v <= 1e-6)
print(f"  drop-threshold proximity (P lines, |viol-opt_tol|/opt_tol): <=1e-3 {thr}, <=1e-6 {thr6} of {len(Pn)} passes")

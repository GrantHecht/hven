#!/usr/bin/env python3
"""G-CANON re-identification classifier (QPD design v3.1 sec. 7.2 item 3; declared in PREFREEZE-GATES.md G3).
For a pair (A = <tag>__<a>, B = <tag>__<b>) of runs with V records (HVEN_PDIV_VEC), the FIRST QP-LEVEL SPLIT is the first
walk solve (V-record index k, in order) at which the status, the working set (wi/wb), the trust-region record (tr) or the
dimension differ, or one sequence ends first. The pair is PRIMAL-DEGENERATE iff at that k both statuses are kOptimal (0),
the dimensions agree, ||x_A - x_B||_inf / max(1, ||x_A||_inf) <= 1e-12 and |obj_A - obj_B| <= 1e-10 * max(1, |obj_A|).
usage: canon_classify.py <rundir> <pairs: TAG:A:B ...>   (or --pdiv26 <rundir>: the 26 cells x {P,X1,X2} vs H0)
Prints one line per pair: tag a b k class (x_rel, obj_rel)."""
import os, sys
P_TOL, OBJ_TOL = 1e-12, 1e-10
def vrecs(p):
    with open(p) as f:
        while True:
            h = f.readline()
            if not h: return
            t = h.split()
            rec = {"k": int(t[1]), "st": int(t[2]), "obj": float(t[3])}
            for key in ("x", "le", "li", "z"):
                l = f.readline().split(); rec[key] = [float(v) for v in l[1:]]
            for key in ("wi", "wb", "fi", "fb", "tr"):
                l = f.readline().rstrip("\n"); rec[key] = l[len(key) + 1:]
            yield rec
def first_split(pa, pb):
    ia, ib = vrecs(pa), vrecs(pb); k = 0
    while True:
        ra, rb = next(ia, None), next(ib, None)
        if ra is None and rb is None: return None, None, None
        if ra is None or rb is None: return k, ra, rb
        if (ra["st"] != rb["st"] or ra["wi"] != rb["wi"] or ra["wb"] != rb["wb"] or ra["tr"] != rb["tr"]
                or len(ra["x"]) != len(rb["x"])):
            return k, ra, rb
        k += 1
def classify(ra, rb):
    if ra is None or rb is None: return "SEQUENCE-LENGTH", None, None
    if ra["st"] != 0 or rb["st"] != 0: return ("STATUS-FLIP" if ra["st"] != rb["st"] else "NON-OPTIMAL"), None, None
    if len(ra["x"]) != len(rb["x"]): return "DIMENSION", None, None
    xa = max((abs(v) for v in ra["x"]), default=0.0)
    dx = max((abs(u - v) for u, v in zip(ra["x"], rb["x"])), default=0.0) / max(1.0, xa)
    do = abs(ra["obj"] - rb["obj"]) / max(1.0, abs(ra["obj"]))
    return ("PRIMAL-DEGENERATE" if dx <= P_TOL and do <= OBJ_TOL else "OPTIMAL-DISTINCT"), dx, do
def main():
    a = sys.argv[1:]
    if a and a[0] == "--pdiv26":
        rd = a[1]
        tags = sorted({f.rsplit("__", 1)[0] for f in os.listdir(rd) if f.endswith("__H0.vec")})
        pairs = [(t, "H0", v) for t in tags for v in ("P", "X1", "X2")]
    else:
        rd = a[0]; pairs = [tuple(s.split(":")) for s in a[1:]]
    n = 0
    for tag, x, y in pairs:
        pa, pb = f"{rd}/{tag}__{x}.vec", f"{rd}/{tag}__{y}.vec"
        if not (os.path.exists(pa) and os.path.exists(pb)):
            print(f"{tag} {x} {y} - MISSING"); continue
        k, ra, rb = first_split(pa, pb)
        if k is None: print(f"{tag} {x} {y} - NO-SPLIT"); continue
        cls, dx, do = classify(ra, rb)
        n += cls == "PRIMAL-DEGENERATE"
        print(f"{tag} {x} {y} {k} {cls}" + (f" {dx:.3e} {do:.3e}" if dx is not None else ""))
    print(f"PRIMAL-DEGENERATE {n} of {len(pairs)}")
if __name__ == "__main__":
    main()

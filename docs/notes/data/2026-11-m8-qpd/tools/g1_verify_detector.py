"""Per-row proof that the G1 control deltas (r6 minus r6R / r6S) in the three detector-solve counters are exactly the
solves issued by the diagnostic probe pdiv_dep_probe (src/qp/walk/ws_independence.cpp; called only from
QpEngine::test_candidate, only when HVEN_PDIV_LOG is set), reconstructed from r6's own T lines.
Usage: g1_verify_detector.py <qpd scratch dir containing r6, r6R, r6S>.
Model read from the code (see the report): the probe ran iff the T line's 11 trailing columns o[] are neither the -2 fill nor
o[0]==-1.  sys.solve calls = 1 (y0) + L (stationary refinement) + G (GMRES):
  L = o[2] if o[1]==1 else (o[2]+1 if o[2]<10 else 10)   (a stall exit does its solve before breaking)
  G = o[3] if o[3]>=0 else 10                            (conv_it==-1: kmax=10, no early breakdown assumed)
Backend solves per sys.solve: eliminated KktFactor = 1; bordered SchurComplement = 2 (two K0 solves; the Schur block's
dense factor_.solve is not tallied).  Each solve is one rhs column.  The view pointer (T line field 3) fixes which one;
pointers are not labelled in the log, so for each row we ask: is there an assignment of weight 1/2 to each distinct
pointer that reproduces delta_solves exactly?  (HEUR = heap pointer->2, stack pointer->1.)
Refinement steps are Pardiso-internal and not logged: only reported."""
import glob, os, sys, collections
Q = sys.argv[1]
K = ["side.backend_solves_detector", "side.backend_solve_rhs_detector", "side.backend_solve_refine_detector"]
def fields(p):
    d = {}
    for l in open(p):
        if "=" in l:
            k, v = l.rstrip("\n").split("=", 1); d[k] = v
    return d
print("run row delta_solves delta_rhs delta_refine r6R_refine probes ptrs heur_pred assignments_exact verdict")
st = collections.Counter(); notes = []
for ref in ("r6R", "r6S"):
    for f in sorted(glob.glob(f"{Q}/{ref}/*.row")):
        bn = os.path.basename(f)[:-4]
        a = fields(f); b = fields(f"{Q}/r6/{bn}.row")
        d = [int(b[k]) - int(a[k]) for k in K]
        g = collections.Counter(); probes = 0; gm1 = collections.Counter()
        for l in open(f"{Q}/r6/{bn}.diag"):
            if not l.startswith("T "): continue
            p = l.split(); o = [float(x) for x in p[-11:]]
            if o[0] in (-1, -2): continue
            probes += 1
            L = int(o[2]) if o[1] == 1 else (int(o[2]) + 1 if o[2] < 10 else 10)
            G = int(o[3]) if o[3] >= 0 else 10
            g[p[2]] += 1 + L + G
            if o[3] < 0: gm1[p[2]] += 1
        heur = sum((2 if int(p, 16) < 0x7f0000000000 else 1) * s for p, s in g.items())
        dp = {0: 1}
        for p, s in g.items():
            nd = collections.Counter()
            for t, c in dp.items():
                nd[t + s] += c; nd[t + 2 * s] += c
            dp = nd
        nsol = dp.get(d[0], 0)
        if d[0] == 0 and probes == 0: v = "EXACT-ZERO (no probe lines)"
        elif d[0] != d[1]: v = "RHS!=SOLVES"
        elif heur == d[0]: v = "EXACT(heur)"
        elif nsol > 0: v = "EXACT(ptr-weights)"
        else:
            reach = sorted(dp)
            over = [t - d[0] for t in reach if t >= d[0]]
            sf = over[0] if over else None
            v = f"SHORTFALL {sf} (pred exceeds delta; only GMRES early exit on o[3]=-1 probes can explain; gmres=-1 probes {sum(gm1.values())})"
        st[v.split()[0].split("(")[0]] += 1
        if not v.startswith("EXACT"): notes.append((bn, v))
        print(ref, bn, d[0], d[1], d[2], a[K[2]], probes, len(g), heur, nsol, v)
print("SUMMARY", dict(st))
for n in notes: print("NOTE", n)

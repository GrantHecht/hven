#!/usr/bin/env python3
"""G6 power simulation (PREFREEZE-GATES.md G6; QPD design v3.1 sec. 7.2.6).
usage: <qpdr venv python> power.py <hven-bench-qpdr> <store> <nlp5 rundir> <stabe-cells.txt> [--B 2000] [--selftest]
Reads R's K=41 evaluation rows (members x101..x141; TRAIN/CAP from the store via the harness scanner, the five NLP-46
pdiv cells from runcells2 .row files), builds p_hat per cell, simulates shapes (a)-(d) and none, and prints the power
table and the frozen decision."""
import math, os, sys
import numpy as np

SEEDS = list(range(101, 142))
KGRID = [11, 16, 21, 26, 31, 36, 41]
O, A_, F = 0, 1, 2
RNG_SEED = 20261126


def klass(status, ended=True):
    if not ended: return F
    return O if status == "optimal" else A_ if status == "acceptable" else F


# ----------------------------------------------------------------------------- data
def load_rows(hb, store, nlp5, stabe):
    sys.path.insert(0, os.path.join(hb, "tu"))
    import i19_run
    cells = []          # (set, corpus, problem, base)
    for line in open(stabe):
        t = line.split()
        if not t: continue
        cells.append((t[0], t[1], t[3], t[4], t[2]))
    corp = ["TRAIN-238", "CAP-238-1", "CAP-238-01"]
    counts = {}
    for s in SEEDS:
        d = i19_run.load_arm_data(store, "R@x%d" % s, corp)
        for cid, r in d.items():
            want = "ens_member=x%d+" % s
            if want not in (r.get("options_label", "") + "+"):
                raise SystemExit("STOP: row %s of R@x%d carries label %r" % (cid, s, r.get("options_label")))
            corpus, sid, prob, base = cid
            c = counts.setdefault((corpus, prob, base), np.zeros(3, int))
            c[klass(r.get("status"), r.get("ended", True))] += 1
    for line in os.listdir(nlp5):
        if not line.endswith(".row"): continue
        prob, corpus, base, mem = line[:-4].split("__")
        txt = open(os.path.join(nlp5, line)).read()
        kv = dict(l.split("=", 1) for l in txt.splitlines() if "=" in l)
        ended = "CELL_END" in txt
        c = counts.setdefault((corpus, prob, base), np.zeros(3, int))
        c[klass(kv.get("status"), ended)] += 1
    out = []
    for st, corpus, prob, base, sid in cells:
        c = counts.get((corpus, prob, base))
        if c is None or c.sum() != len(SEEDS):
            raise SystemExit("STOP: cell %s %s %s has %s rows (need %d)" % (corpus, prob, base, None if c is None else c.sum(), len(SEEDS)))
        out.append((st, corpus, prob, base, c.copy()))
    return out


# ----------------------------------------------------------------------------- statistics
def Dpop(p): return 1.0 - float(np.dot(p, p))


def Dc_counts(n, K):
    """pairwise disagreement over K members from class counts n (... x 3)."""
    return (K * K - (n * n).sum(-1)) / (K * (K - 1))


def mode_of(p):
    return int(np.argmax(p + np.array([2e-12, 1e-12, 0.0])))   # ties O > A > F


def mix_to(p, vertex, target, increasing=True):
    """p'(t) = (1-t) p + t e_vertex.  D(t) = c0 + b t + a t^2 with S = sum p^2, pv = p[vertex]: a = 2pv - S - 1,
    b = 2(S - pv), c0 = 1 - S.  increasing: the smallest t with D(t) = target on [0, argmax] (the argmax if the target is
    out of reach); otherwise (towards the mode, where D falls): the smallest t in [0, 1] with D(t) = target."""
    S = float(np.dot(p, p)); pv = float(p[vertex])
    a, b, c0 = 2 * pv - S - 1.0, 2 * (S - pv), 1.0 - S
    e = np.zeros(3); e[vertex] = 1.0
    if increasing:
        ts = min(1.0, max(0.0, -b / (2 * a))) if a < 0 else 1.0
        if c0 + b * ts + a * ts * ts <= target: t = ts
        else:
            disc = b * b - 4 * a * (c0 - target)
            r = [x for x in ((-b - math.sqrt(max(disc, 0))) / (2 * a), (-b + math.sqrt(max(disc, 0))) / (2 * a)) if -1e-15 <= x <= ts + 1e-15] if a != 0 else [(target - c0) / b]
            t = min(r)
    else:
        if a == 0: t = (target - c0) / b if b != 0 else 0.0
        else:
            disc = b * b - 4 * a * (c0 - target)
            r = [x for x in ((-b - math.sqrt(max(disc, 0))) / (2 * a), (-b + math.sqrt(max(disc, 0))) / (2 * a)) if -1e-15 <= x <= 1 + 1e-15]
            t = min(r)
    t = min(1.0, max(0.0, t))
    return (1 - t) * p + t * e


def halve(p):
    m = mode_of(p); tgt = Dpop(p) / 2.0
    # p' = lam p + (1-lam) e_m: D decreases as lam -> 0 (t = 1 - lam towards the mode)
    return mix_to(p, m, tgt, increasing=False)


def worsen(p, target):
    m = mode_of(p); alt = F if m != F else O
    if Dpop(p) >= target: return p
    return mix_to(p, alt, target, increasing=True)


def signed_rank_p(d, direction):
    """exact one-sided signed-rank p (zeros dropped, midranks). direction +1: H1 d > 0; -1: H1 d < 0."""
    d = np.asarray(d, float); d = d[d != 0.0]
    n = len(d)
    if n == 0: return 1.0
    a = np.abs(d); order = np.argsort(a, kind="mergesort"); ranks = np.empty(n)
    sa = a[order]; i = 0
    while i < n:
        j = i
        while j + 1 < n and sa[j + 1] == sa[i]: j += 1
        ranks[order[i:j + 1]] = (i + j) / 2.0 + 1.0
        i = j + 1
    r2 = np.rint(2 * ranks).astype(int)
    tot = int(r2.sum())
    dist = np.zeros(tot + 1); dist[0] = 1.0
    for r in r2:
        nd = dist * 0.5; nd[r:] += dist[:tot + 1 - r] * 0.5; dist = nd
    w = int(r2[(d > 0) if direction > 0 else (d < 0)].sum())
    return float(dist[w:].sum())


# ----------------------------------------------------------------------------- simulation
class Sim:
    def __init__(self, rows, rng):
        self.rng = rng
        self.rows = rows
        self.P = np.array([r[4] / r[4].sum() for r in rows])          # p_hat per cell
        self.cnt41 = np.array([r[4] for r in rows])
        self.isS = np.array([r[0] == "STAB-E" for r in rows])
        self.prob = [r[2] for r in rows]
        sn = sorted({p for p, s in zip(self.prob, self.isS) if s})
        cn = sorted({p for p, s in zip(self.prob, self.isS) if not s})
        self.snames, self.cnames = sn, cn
        self.s_cells = {n: [i for i, (p, s) in enumerate(zip(self.prob, self.isS)) if s and p == n] for n in sn}
        self.c_cells = {n: [i for i, (p, s) in enumerate(zip(self.prob, self.isS)) if (not s) and p == n] for n in cn}
        D41 = Dc_counts(self.cnt41, 41)
        self.Dn41 = {n: float(np.mean(D41[self.s_cells[n]])) for n in sn}
        self.U = [n for n in sn if self.Dn41[n] > 0]
        self.Dmed = float(np.median([self.Dn41[n] for n in self.U])) if self.U else 0.0
        self.Dpop_c = np.array([Dpop(p) for p in self.P])

    @staticmethod
    def rhu(x): return max(1, int(math.floor(x + 0.5)))

    def shape(self, kind):
        """returns P' (cells x 3) and info."""
        Pp = self.P.copy(); rng = self.rng; info = {}
        if kind == "none": return Pp, info
        if kind in ("a", "c", "d"):
            k = self.rhu(0.15 * len(self.U)); drop = list(rng.choice(self.U, size=min(k, len(self.U)), replace=False))
            for n in drop:
                for i in self.s_cells[n]:
                    e = np.zeros(3); e[mode_of(self.P[i])] = 1.0; Pp[i] = e
            info["drop"] = drop
        if kind == "b":
            k = self.rhu(0.30 * len(self.U)); hv = list(rng.choice(self.U, size=min(k, len(self.U)), replace=False))
            for n in hv:
                for i in self.s_cells[n]: Pp[i] = halve(self.P[i])
        if kind == "c":
            others = [n for n in self.snames if n not in set(info["drop"])]
            k = self.rhu(0.10 * len(others)); wv = list(rng.choice(others, size=min(k, len(others)), replace=False))
            for n in wv:
                for i in self.s_cells[n]:
                    if self.Dpop_c[i] < self.Dmed: Pp[i] = worsen(self.P[i], self.Dmed)
        if kind == "d":
            G = sum(float(np.mean(self.Dpop_c[self.s_cells[n]])) for n in info["drop"])
            m5 = self.rhu(0.05 * len(self.cnames)); dD = G / m5
            wv = list(rng.choice(self.cnames, size=min(m5, len(self.cnames)), replace=False))
            got = 0.0
            for n in wv:
                for i in self.c_cells[n]:
                    Pp[i] = worsen(self.P[i], min(2.0 / 3.0, self.Dpop_c[i] + dD))
                got += float(np.mean([Dpop(Pp[i]) for i in self.c_cells[n]])) - float(np.mean(self.Dpop_c[self.c_cells[n]]))
            info.update(G=G, m5=m5, dD=dD, achieved=got)
        return Pp, info

    def draw_counts(self, P, K):
        u = self.rng.random((P.shape[0], K))
        c = np.cumsum(P, axis=1); c[:, -1] = 1.0
        cls = (u[:, :, None] > c[:, None, :]).sum(-1)
        return np.stack([(cls == k).sum(1) for k in range(3)], axis=1)

    def draw_R(self, K):
        u = self.rng.random((self.P.shape[0], 41))
        c = np.cumsum(self.P, axis=1); c[:, -1] = 1.0
        cls = (u[:, :, None] > c[:, None, :]).sum(-1)
        sub = self.rng.choice(41, size=K, replace=False)       # the same seed subset across all cells
        cls = cls[:, sub]
        return np.stack([(cls == k).sum(1) for k in range(3)], axis=1)

    def dn(self, Dc, names, cellmap):
        return np.array([np.mean(Dc[cellmap[n]]) for n in names])


def run(rows, B, out=print):
    rng = np.random.Generator(np.random.PCG64(RNG_SEED))
    S = Sim(rows, rng)
    pdiv = {"BRITGAS", "SAWPATH", "ACOPP118", "STEENBRD", "STEENBRE", "BT7", "CRESC100", "DEMBO7", "HS101", "OPTPRLOC",
            "MISTAKE", "WATER", "ACOPP30", "HS56", "LAKES", "MESH", "MSS1", "NET1", "HS117", "CRESC50"}
    held = [n for n in S.snames if n not in pdiv]
    out(f"STAB-E cells {int(S.isS.sum())} names {len(S.snames)} (calibration {len(S.snames) - len(held)}, held-out {len(held)}); "
        f"complement cells {int((~S.isS).sum())} names {len(S.cnames)}")
    out(f"UNSTABLE names (D_n(R,41) > 0): {len(S.U)}; D_med {S.Dmed:.4f}")
    res = {}
    for K in KGRID:
        for kind in ("none", "a", "b", "c", "d"):
            rej_i = rej_h = rej_c = 0; dd = []
            for b in range(B):
                Pp, info = S.shape(kind)
                cR = S.draw_R(K); cA = S.draw_counts(Pp, K)
                DR, DA = Dc_counts(cR, K), Dc_counts(cA, K)
                dS = S.dn(DR, S.snames, S.s_cells) - S.dn(DA, S.snames, S.s_cells)
                if kind != "d":
                    rej_i += signed_rank_p(dS, +1) <= 0.05
                    dH = S.dn(DR, held, S.s_cells) - S.dn(DA, held, S.s_cells)
                    rej_h += signed_rank_p(dH, +1) <= 0.05
                if kind in ("d", "none"):
                    dC = S.dn(DR, S.cnames, S.c_cells) - S.dn(DA, S.cnames, S.c_cells)
                    rej_c += signed_rank_p(dC, -1) <= 0.10
                if kind == "d": dd.append((info["G"], info["dD"], info["achieved"]))
            res[(K, kind)] = (rej_i / B, rej_h / B, rej_c / B)
            extra = ""
            if dd:
                g = np.mean(dd, axis=0); extra = f"  [d: mean G {g[0]:.3f}, per-name dD {g[1]:.3f} vs D_med {S.Dmed:.3f}, achieved total {g[2]:.3f}]"
            out(f"K={K:2d} shape {kind:4s}: improvement power {res[(K, kind)][0]:.3f}  held-out {res[(K, kind)][1]:.3f}  "
                f"complement-worsening rejection {res[(K, kind)][2]:.3f}{extra}")
            sys.stdout.flush()
    Kimp = next((K for K in KGRID if min(res[(K, s)][0] for s in "abc") >= 0.8), None)
    Kfin = None
    if Kimp is not None:
        Kfin = next((K for K in KGRID if K >= Kimp and min(res[(K, s)][0] for s in "abc") >= 0.8 and res[(K, "d")][2] >= 0.8), None)
    out(f"DECISION: improvement K (least favourable of a-c >= 0.8): {Kimp}; with complement power under (d) >= 0.8: {Kfin}")
    out("DECISION: " + (f"K = {Kfin}" if Kfin else "EXPLORATORY (a power condition fails at K = 41): no improvement-gated ship"))
    if Kfin:
        out(f"  at K={Kfin}: held-out power a/b/c {res[(Kfin,'a')][1]:.3f}/{res[(Kfin,'b')][1]:.3f}/{res[(Kfin,'c')][1]:.3f}; "
            f"null rejection improvement {res[(Kfin,'none')][0]:.3f}, complement {res[(Kfin,'none')][2]:.3f}")
    return res


def selftest():
    assert abs(signed_rank_p([1, 2, 3, 4, 5], +1) - 1 / 32) < 1e-12
    assert abs(signed_rank_p([-1, 2, 3, 4, 5], +1) - 2 / 32) < 1e-12
    assert abs(signed_rank_p([1, 1, -1], +1) - 0.5) < 1e-12           # ranks 2,2,2: P(W+ >= 4) = 4/8
    p = np.array([0.5, 0.2, 0.3]); h = halve(p); assert abs(Dpop(h) - Dpop(p) / 2) < 1e-9
    w = worsen(np.array([1.0, 0, 0]), 0.3); assert abs(Dpop(w) - 0.3) < 1e-9
    n = np.array([[41, 0, 0], [20, 0, 21]]); D = Dc_counts(n, 41); assert D[0] == 0 and abs(D[1] - 2 * 20 * 21 / (41 * 40)) < 1e-12
    print("selftest ok")


if __name__ == "__main__":
    if "--selftest" in sys.argv: selftest(); sys.exit(0)
    hb, store, nlp5, stabe = sys.argv[1:5]
    B = int(sys.argv[sys.argv.index("--B") + 1]) if "--B" in sys.argv else 2000
    run(load_rows(hb, store, nlp5, stabe), B)

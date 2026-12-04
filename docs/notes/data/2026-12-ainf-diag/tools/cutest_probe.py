"""Evaluate a decoded CUTEst problem at a point and test whether the point is a
local minimizer of the l1 constraint violation h(x) = sum_i dist(c_i(x), [cl_i, cu_i])
over the variable box.  Diagnostic only (ainf-diag); never part of the tree.

usage: python cutest_probe.py DECODED_DIR POINT_FILE|start [--seed N]
POINT_FILE: whitespace/line separated floats (the lane's --dump-point output; lines
that are not floats are ignored).
"""
import ctypes as C
import os
import sys

import numpy as np

LIB = os.path.expanduser("~/Software/cutest/lib/libcutest_double.so")


class Cutest:
    def __init__(self, d):
        self.dir = d
        os.chdir(d)
        self.L = C.CDLL(LIB)
        self.L.cutest_load_routines_(b"./libpb.so")
        st = C.c_int(0); fu = C.c_int(42); ierr = C.c_int(0)
        self.L.fortran_open_(C.byref(fu), b"OUTSDIF.d", C.byref(ierr))
        n = C.c_int(0); m = C.c_int(0)
        self.L.cutest_cdimen_(C.byref(st), C.byref(fu), C.byref(n), C.byref(m))
        self.n, self.m = n.value, m.value
        dv = lambda k: (C.c_double * max(k, 1))()
        bv = lambda k: (C.c_bool * max(k, 1))()
        x, bl, bu, v, cl, cu = dv(self.n), dv(self.n), dv(self.n), dv(self.m), dv(self.m), dv(self.m)
        eq, lin = bv(self.m), bv(self.m)
        iout = C.c_int(6); ibuf = C.c_int(11); zero = C.c_int(0)
        self.L.cutest_cint_csetup_(C.byref(st), C.byref(fu), C.byref(iout), C.byref(ibuf), C.byref(n),
                                   C.byref(m), x, bl, bu, v, cl, cu, eq, lin, C.byref(zero), C.byref(zero),
                                   C.byref(zero))
        assert st.value == 0, st.value
        a = lambda arr, k: np.array(arr[:k], dtype=float)
        self.x0, self.bl, self.bu = a(x, self.n), a(bl, self.n), a(bu, self.n)
        self.cl, self.cu = a(cl, self.m), a(cu, self.m)
        self.bl[self.bl <= -1e20] = -np.inf; self.bu[self.bu >= 1e20] = np.inf
        self.cl[self.cl <= -1e20] = -np.inf; self.cu[self.cu >= 1e20] = np.inf

    def fc(self, x):
        st = C.c_int(0); n = C.c_int(self.n); m = C.c_int(self.m)
        xv = (C.c_double * self.n)(*x); f = C.c_double(0); c = (C.c_double * max(self.m, 1))()
        self.L.cutest_cfn_(C.byref(st), C.byref(n), C.byref(m), xv, C.byref(f), c)
        return f.value, np.array(c[:self.m])

    def jac(self, x):
        st = C.c_int(0); n = C.c_int(self.n); m = C.c_int(self.m)
        xv = (C.c_double * self.n)(*x); c = (C.c_double * max(self.m, 1))()
        J = (C.c_double * (self.m * self.n))()
        jt = C.c_bool(False); l1 = C.c_int(self.m); l2 = C.c_int(self.n); g = C.c_bool(True)
        self.L.cutest_cint_ccfg_(C.byref(st), C.byref(n), C.byref(m), xv, c, C.byref(jt), C.byref(l1),
                                 C.byref(l2), J, C.byref(g))
        return np.array(J[:]).reshape(self.n, self.m).T  # Fortran column-major m x n

    def hessc(self, x, y):
        st = C.c_int(0); n = C.c_int(self.n); m = C.c_int(self.m)
        xv = (C.c_double * self.n)(*x); yv = (C.c_double * max(self.m, 1))(*y)
        H = (C.c_double * (self.n * self.n))(); lh = C.c_int(self.n)
        self.L.cutest_cdhc_(C.byref(st), C.byref(n), C.byref(m), xv, yv, C.byref(lh), H)
        return np.array(H[:]).reshape(self.n, self.n)

    def viol(self, c):
        return np.maximum(self.cl - c, 0) + np.maximum(c - self.cu, 0)

    def h(self, x):
        return float(self.viol(self.fc(x)[1]).sum())


def read_point(path, n):
    for line in open(path):
        if line.startswith("x "):
            return np.array([float(t) for t in line.split()[1:]])
    vals = []
    for tok in open(path).read().replace(",", " ").split():
        try:
            vals.append(float(tok))
        except ValueError:
            pass
    if len(vals) < n:
        raise SystemExit(f"point file has {len(vals)} floats, need {n}")
    return np.array(vals[-n:]) if len(vals) != n else np.array(vals)


def main():
    d, pf = sys.argv[1], sys.argv[2]
    seed = int(sys.argv[sys.argv.index("--seed") + 1]) if "--seed" in sys.argv else 1
    P = Cutest(d)
    x = P.x0.copy() if pf == "start" else read_point(os.path.abspath(pf) if not os.path.isabs(pf) else pf, P.n)
    if pf == "start" and "--project" in sys.argv:
        x = np.clip(x, P.bl, P.bu)
    np.set_printoptions(precision=6, linewidth=160)
    f, c = P.fc(x)
    v = P.viol(c)
    print(f"n={P.n} m={P.m} f={f:.10g} h_l1={v.sum():.6g} h_inf={v.max() if P.m else 0:.6g}")
    print("x  =", x)
    print("box lo/up active:", [(i, 'L' if x[i] - P.bl[i] <= 1e-8 else 'U') for i in range(P.n)
                                if x[i] - P.bl[i] <= 1e-8 or P.bu[i] - x[i] <= 1e-8])
    big = np.argsort(-v)[:12]
    for i in big:
        if v[i] > 0:
            print(f"  row {i}: c={c[i]:.6g} in [{P.cl[i]:.4g},{P.cu[i]:.4g}] viol={v[i]:.6g}")
    J = P.jac(x)
    # selector: +1 where c < cl (we want to increase c: d h/dc = -1), -1 where c > cu.
    tol = 1e-7
    s = np.where(c < P.cl - tol, -1.0, np.where(c > P.cu + tol, 1.0, 0.0))  # dh/dc_i
    g = J.T @ s  # gradient of h restricted to the violated rows
    # active satisfied rows (at a bound within tol): selector in [-1,0] at cl, [0,1] at cu,
    # chosen to minimise the projected gradient norm (small active-set, brute-force NNLS).
    act = [i for i in range(P.m) if s[i] == 0 and (abs(c[i] - P.cl[i]) <= 1e-6 or abs(c[i] - P.cu[i]) <= 1e-6)]
    def proj_grad(gr):
        pg = gr.copy()
        atl = x - P.bl <= 1e-8; atu = P.bu - x <= 1e-8
        pg[atl] = np.minimum(pg[atl], 0.0)  # at lower: descent needs -g>0 i.e. g<0 component free
        pg[atu] = np.maximum(pg[atu], 0.0)
        return pg
    best = (np.linalg.norm(proj_grad(g), np.inf), np.zeros(len(act)))
    if act:
        A = J[act].T
        rng = np.random.default_rng(0)
        lo = np.array([-1.0 if abs(c[i] - P.cl[i]) <= 1e-6 else 0.0 for i in act])
        hi = np.array([0.0 if abs(c[i] - P.cl[i]) <= 1e-6 else 1.0 for i in act])
        w = np.zeros(len(act))
        for _ in range(4000):  # projected gradient on 0.5||proj(g + A w)||^2
            r = proj_grad(g + A @ w)
            w = np.clip(w - 0.5 / (np.linalg.norm(A, 2) ** 2 + 1e-12) * (A.T @ r), lo, hi)
        val = np.linalg.norm(proj_grad(g + A @ w), np.inf)
        best = (val, w)
    print(f"first-order: ||P_box(grad h)||_inf over subgradient = {best[0]:.3e}  (violated rows {int((s!=0).sum())}, active-satisfied {len(act)})")
    print("  grad over violated rows only:", g)
    lam = s.copy()
    for k, i in enumerate(act):
        lam[i] = best[1][k]
    Hh = P.hessc(x, lam)
    free = ~((x - P.bl <= 1e-8) | (P.bu - x <= 1e-8))
    ev = np.linalg.eigvalsh(Hh[np.ix_(free, free)]) if free.any() else np.array([])
    print("  eig(Hessian of sum lam_i c_i) on free vars:", ev)
    for i in np.where(~free)[0]:
        sgn = 1.0 if x[i] - P.bl[i] <= 1e-8 else -1.0
        print(f"  bound-active var {i}: interior dir slope {sgn*(J.T@lam)[i]:.3e}, curvature {Hh[i,i]:.3e}")
    print("  lam (dh/dc selectors) =", lam)
    # Empirical local-min test: sample h on rays in the box.
    rng = np.random.default_rng(seed)
    h0 = v.sum()
    best_drop = (0.0, None, None)
    for t in [1e-6, 1e-4, 1e-3, 1e-2, 1e-1, 3e-1, 1.0]:
        for k in range(400 + 2 * P.n):
            if k < 2 * P.n:
                dvec = np.zeros(P.n); dvec[k // 2] = 1.0 if k % 2 == 0 else -1.0
            else:
                dvec = rng.standard_normal(P.n); dvec /= np.linalg.norm(dvec)
            y = np.clip(x + t * max(1.0, np.linalg.norm(x, np.inf)) * dvec, P.bl, P.bu)
            hy = P.h(y)
            if hy < h0 - best_drop[0]:
                best_drop = (h0 - hy, t, y.copy())
    if best_drop[1] is None:
        print(f"sampling: no point with lower h found (h0={h0:.6g}) -- consistent with a local minimizer of h")
    else:
        print(f"sampling: h drops by {best_drop[0]:.6g} at radius t={best_drop[1]} (h={h0-best_drop[0]:.6g}); y={best_drop[2]}")
    for t in [1e-6, 1e-4, 1e-3, 1e-2, 1e-1]:
        drops = []
        for k in range(300):
            dvec = rng.standard_normal(P.n); dvec /= np.linalg.norm(dvec)
            y = np.clip(x + t * max(1.0, np.linalg.norm(x, np.inf)) * dvec, P.bl, P.bu)
            drops.append(h0 - P.h(y))
        print(f"  radius {t:g}: max drop {max(drops):.3e}  (fraction of rays decreasing h: {np.mean(np.array(drops) > 1e-14):.2f})")


if __name__ == "__main__":
    main()

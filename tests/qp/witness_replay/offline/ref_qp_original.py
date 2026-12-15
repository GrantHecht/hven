#!/usr/bin/env python3
"""QPC-S v2 INDEPENDENT REFERENCE on QPCSDUMP files (diagnostic; numpy/scipy only, no hven code).

For each dumped verdict (the QP the walk solved -- internal TR bounds included -- and its exported x, multipliers and
working set), computes from the QP data alone:

  (1) FIRST-ORDER KKT TEST AT x^ (independent of the walk's multipliers): the active set A(x^) is read from x^ by
      tolerance (equalities; inequality rows with a_j x - b_j >= -ftol*rs_j; bounds within ftol*bs_i); the multipliers
      minimise sum_i ((Hx+g)_i + sum_A a_ji mu_j - zeta_i)^2 / tau_i^2 with sign constraints (NNLS on the
      sign-normalised unknowns; equality multipliers split mu+ - mu-), tau_i = max(|g_i|, |(Hx)_i|, |(A'lambda^)_i|).
      rho = max_i |residual_i| / tau_i  (per-column relative; no global scale).
  (2) REFERENCE OPTIMUM: a primal active-set walk from x^ (dense, float64 with long-double residual refinement)
      starting from A(x^), exact ratio tests, drop of the most negative own-scale-relative multiplier, until KKT holds
      to 1e-11 per column relative (or 200 changes, or a non-convex face). Reports x_ref, the gain dq = q(x^) - q(x_ref),
      the moved support, and the PER-COMPONENT relative gain dq / Q_moved, Q_moved = sum over moved columns' connected
      component (H off-diagonals + active rows of x_ref) of |g_i x_i| + 1/2 sum_k |H_ik x_i x_k| (at x^ and x_ref, max).
      Classes: HONEST (no move, or dq/Q_moved <= 1e-13), GRAY (<= 1e-9), FALSE (> 1e-9), NONCONVEX (face indefinite on
      the walk: first-order only), SKIP (n_free + |A| > 2500), FAIL (reference loop did not converge).
usage: ref_qp.py <dir-with-qpcs_*.txt> [more dirs]   -> one line per dump + a summary
"""
import glob
import math
import os
import sys

import numpy as np
from scipy.optimize import nnls

U = 2.0 ** -53


def load(path):
    d = {}
    with open(path) as f:
        lines = f.read().split("\n")
    i = 0

    def nxt():
        nonlocal i
        s = lines[i]
        i += 1
        return s

    assert nxt().startswith("QPCSDUMP")
    d["why"] = nxt().split(None, 1)[1] if True else ""
    d["meta"] = nxt()[5:]
    _, n, me, mi = nxt().split()
    n, me, mi = int(n), int(me), int(mi)
    d["n"], d["me"], d["mi"] = n, me, mi
    d["inf"] = float(nxt().split()[1])
    o = nxt().split()
    d["delta"], d["mu"], d["ftol"], d["otol"] = map(float, o[1:5])
    while i < len(lines):
        s = nxt().strip()
        if not s:
            continue
        p = s.split()
        name = p[0]
        if name in ("H", "Ae", "Ai"):
            r, c, nnz = int(p[1]), int(p[2]), int(p[3])
            M = np.zeros((r, c))
            for _ in range(nnz):
                a, b, v = nxt().split()
                M[int(a), int(b)] = float(v)
            if name == "H":
                M = M + np.triu(M, 1).T
            d[name] = M
        elif name in ("bound_state", "active_ineq"):
            k = int(p[1])
            d[name] = [int(nxt()) for _ in range(k)]
        else:
            k = int(p[1])
            d[name] = np.array([float(nxt()) for _ in range(k)])
    return d


def q_of(d, x):
    return 0.5 * x @ d["H"] @ x + d["g"] @ x


def rowscale(A, b, x):
    return np.maximum.reduce([np.ones(len(b)), np.abs(b), np.abs(A).sum(axis=1) * np.max(np.abs(x), initial=0.0)])


def active_set(d, x, tolf=1.0):
    ftol = d["ftol"] * tolf
    n, inf = d["n"], d["inf"]
    xmag = np.max(np.abs(x), initial=0.0)
    act_i = []
    if d["mi"]:
        rs = rowscale(d["Ai"], d["bi"], x)
        s = d["Ai"] @ x - d["bi"]
        act_i = [j for j in range(d["mi"]) if s[j] >= -ftol * rs[j]]
    lo, up = d["lower"], d["upper"]
    at = np.zeros(n, dtype=int)  # 0 free, 1 lower, 2 upper, 3 fixed
    for k in range(n):
        hl, hu = lo[k] > -inf, up[k] < inf
        if hl and hu and lo[k] == up[k]:
            at[k] = 3
        elif hl and x[k] - lo[k] <= ftol * max(1.0, abs(lo[k]), xmag):
            at[k] = 1
        elif hu and up[k] - x[k] <= ftol * max(1.0, abs(up[k]), xmag):
            at[k] = 2
    return act_i, at


def first_order(d, x, act_i, at):
    """NNLS multiplier fit over A(x); returns rho (max per-column relative residual) and the multipliers."""
    n, me = d["n"], d["me"]
    H, g = d["H"], d["g"]
    hx = H @ x
    lam_hat = np.zeros(n)
    if me:
        lam_hat += d["Ae"].T @ d["lambda_e"]
    if d["mi"]:
        lam_hat += d["Ai"].T @ d["lambda_i"]
    tau = np.maximum.reduce([np.abs(g), np.abs(hx), np.abs(lam_hat)])
    tau = np.maximum(tau, 1e-300)
    r0 = hx + g
    cols = []  # unknowns: columns of the matrix M (n rows): each is a sign-normalised generator
    for j in range(me):
        a = d["Ae"][j]
        cols.append(a)
        cols.append(-a)
    for j in act_i:
        cols.append(d["Ai"][j])  # mu_j >= 0
    for k in range(n):
        e = np.zeros(n)
        if at[k] == 1:  # r - z = 0, z >= 0  -> generator -e_k
            e[k] = -1.0
            cols.append(e)
        elif at[k] == 2:
            e[k] = 1.0
            cols.append(e)
        elif at[k] == 3:
            e[k] = 1.0
            cols.append(e)
            cols.append(-e)
    if not cols:
        res = r0
        return float(np.max(np.abs(res) / tau, initial=0.0)), res, tau
    M = np.array(cols).T / tau[:, None]
    b = -r0 / tau
    cn = np.linalg.norm(M, axis=0)
    cn[cn == 0] = 1.0
    y, _ = nnls(M / cn, b, maxiter=50 * M.shape[1])
    res = r0 + (np.array(cols).T @ (y / cn))
    # rounding allowance per column: c_i u m_i
    m = np.abs(H) @ np.abs(x) + np.abs(g) + np.abs(np.array(cols).T) @ np.abs(y / cn)
    c = (H != 0).sum(axis=1) + 1 + (np.array(cols).T != 0).sum(axis=1)
    e = np.maximum(0.0, np.abs(res) - c * U * m)
    return float(np.max(e / tau, initial=0.0)), res, tau


def refine_solve(K, rhs):
    try:
        sol = np.linalg.solve(K, rhs)
    except np.linalg.LinAlgError:
        sol = np.linalg.lstsq(K, rhs, rcond=None)[0]
    Kl = K.astype(np.longdouble)
    for _ in range(2):
        r = (rhs.astype(np.longdouble) - Kl @ sol.astype(np.longdouble)).astype(np.float64)
        try:
            dsol = np.linalg.solve(K, r)
        except np.linalg.LinAlgError:
            dsol = np.linalg.lstsq(K, r, rcond=None)[0]
        sol = sol + dsol
    return sol


def reference(d, x0, max_changes=200):
    n, me, mi = d["n"], d["me"], d["mi"]
    H, g, inf = d["H"], d["g"], d["inf"]
    lo, up = d["lower"], d["upper"]
    act_i, at = active_set(d, x0)
    W = set(act_i)
    x = x0.copy()
    Ae = d["Ae"] if me else np.zeros((0, n))
    Ai = d["Ai"] if mi else np.zeros((0, n))
    changes = drops = adds = 0
    for it in range(max_changes + 50):
        F = [k for k in range(n) if at[k] == 0]
        Wl = sorted(W)
        A = np.vstack([Ae[:, F], Ai[Wl][:, F]]) if F else np.zeros((me + len(Wl), 0))
        nf, m = len(F), A.shape[0]
        if nf + m > 2500:
            return dict(cls="SKIP", x=x, changes=changes)
        grad = H @ x + g
        # face EQP step: [H_FF A'; A 0][p; -nu] = [-grad_F; 0]
        K = np.zeros((nf + m, nf + m))
        K[:nf, :nf] = H[np.ix_(F, F)]
        K[:nf, nf:] = A.T
        K[nf:, :nf] = A
        rhs = np.concatenate([-grad[F], np.zeros(m)])
        # row residual correction (keep the face satisfied)
        if m:
            rr = np.concatenate([Ae @ x - d["be"] if me else np.zeros(0), Ai[Wl] @ x - d["bi"][Wl]])
            rhs[nf:] = -rr
        # convexity on the face: reduced Hessian
        if nf:
            if m:
                Q, R = np.linalg.qr(A.T, mode="complete")
                rk = int(np.sum(np.abs(np.diag(R)) > 1e-12 * max(1.0, np.max(np.abs(R), initial=0.0)))) if R.size else 0
                Z = Q[:, rk:]
            else:
                Z = np.eye(nf)
            if Z.shape[1]:
                ev = np.linalg.eigvalsh(Z.T @ H[np.ix_(F, F)] @ Z)
                hs = max(1e-300, np.max(np.abs(ev), initial=0.0))
                if ev.min() < -1e-10 * hs:
                    return dict(cls="NONCONVEX", x=x, changes=changes)
        sol = refine_solve(K, rhs) if nf + m else np.zeros(0)
        p = np.zeros(n)
        p[F] = sol[:nf]
        nu = sol[nf:]
        # ratio test over inactive rows / bounds
        alpha, blk = 1.0, None
        for k in F:
            if p[k] > 0 and up[k] < inf:
                a = (up[k] - x[k]) / p[k]
                if a < alpha:
                    alpha, blk = max(a, 0.0), ("u", k)
            elif p[k] < 0 and lo[k] > -inf:
                a = (lo[k] - x[k]) / p[k]
                if a < alpha:
                    alpha, blk = max(a, 0.0), ("l", k)
        if mi:
            ad = Ai @ p
            sl = d["bi"] - Ai @ x
            for j in range(mi):
                if j in W or ad[j] <= 0:
                    continue
                a = sl[j] / ad[j]
                if a < alpha:
                    alpha, blk = max(a, 0.0), ("r", j)
        x = x + alpha * p
        if blk is not None:
            if blk[0] == "r":
                W.add(blk[1])
            else:
                at[blk[1]] = 1 if blk[0] == "l" else 2
                x[blk[1]] = lo[blk[1]] if blk[0] == "l" else up[blk[1]]
            adds += 1
            changes += 1
            if changes > max_changes:
                return dict(cls="FAIL", x=x, changes=changes)
            continue
        # full step: multipliers at x: grad + A_W' nu_ = 0 on F; nu = -lambda convention: K uses +A' nu with rhs -grad
        lam_rows = -nu if m else np.zeros(0)  # stationarity grad + A' lam = 0 -> K solved with sol = [p; nu], H p + A' nu = -grad
        lam_rows = nu
        grad = H @ x + g
        rfull = grad.copy()
        if m:
            rfull += np.vstack([Ae, Ai[Wl]]).T @ lam_rows
        # bound multipliers z = r on pinned columns (r - z = 0)
        worst, wkind, widx = 0.0, None, None
        hx = H @ x
        for t, j in enumerate(Wl):
            lj = lam_rows[me + t]
            if lj < 0:
                a = Ai[j]
                sc = 0.0
                atl = np.vstack([Ae, Ai[Wl]]).T @ lam_rows
                for k in np.nonzero(a)[0]:
                    sc = max(sc, max(abs(g[k]), abs(hx[k]), abs(atl[k] - a[k] * lj)) / abs(a[k]))
                rel = -lj / max(sc, 1e-300)
                if rel > worst:
                    worst, wkind, widx = rel, "r", j
        for k in range(n):
            if at[k] in (1, 2):
                zk = rfull[k]
                wrong = -zk if at[k] == 1 else zk
                if wrong > 0:
                    sc = max(abs(g[k]), abs(hx[k]), abs(rfull[k] - grad[k]))
                    rel = wrong / max(sc, 1e-300)
                    if rel > worst:
                        worst, wkind, widx = rel, "b", k
        if worst > 1e-11:
            if wkind == "r":
                W.discard(widx)
            else:
                at[widx] = 0
            drops += 1
            changes += 1
            if changes > max_changes:
                return dict(cls="FAIL", x=x, changes=changes)
            continue
        return dict(cls="DONE", x=x, changes=changes, drops=drops, adds=adds, W=W, at=at)
    return dict(cls="FAIL", x=x, changes=changes)


def comp_magnitude(d, x, cols):
    H, g = d["H"], d["g"]
    return float(sum(abs(g[i] * x[i]) + 0.5 * np.sum(np.abs(H[i] * x[i] * x)) for i in cols))


def components(d, mask_cols, act_i):
    """connected components over H off-diagonals + rows in act_i; returns list of column sets touching mask_cols."""
    n = d["n"]
    par = list(range(n))

    def f(a):
        while par[a] != a:
            par[a] = par[par[a]]
            a = par[a]
        return a

    Hn = np.argwhere(np.triu(d["H"] != 0, 1))
    for a, b in Hn:
        par[f(a)] = f(b)
    rows = list(d["Ae"]) if d["me"] else []
    rows += [d["Ai"][j] for j in act_i]
    for a in rows:
        nz = np.nonzero(a)[0]
        for k in nz[1:]:
            par[f(nz[0])] = f(k)
    roots = {f(i) for i in mask_cols}
    return [i for i in range(n) if f(i) in roots]


def main():
    files = []
    for p in sys.argv[1:]:
        files += sorted(glob.glob(os.path.join(p, "qpcs_*.txt")))
    counts = {}
    for path in files:
        try:
            d = load(path)
        except Exception as ex:  # noqa: BLE001
            print(f"REF {os.path.basename(path)} LOADFAIL {ex}")
            continue
        x = d["x"]
        act_i, at = active_set(d, x)
        nact = d["me"] + len(act_i)
        nfree = int(np.sum(at == 0))
        if nfree + nact > 2500:
            cls = "SKIP"
            print(f"REF {os.path.basename(path)} why={d['why']} n={d['n']} cls=SKIP")
            counts[(d["why"], cls)] = counts.get((d["why"], cls), 0) + 1
            continue
        rho, _, _ = first_order(d, x, act_i, at)
        rho_l, _, _ = first_order(d, x, *active_set(d, x, tolf=1e3))
        ref = reference(d, x)
        q0 = q_of(d, x)
        line = (f"REF {os.path.basename(path)} why={d['why']} n={d['n']} me={d['me']} mi={d['mi']} nfree={nfree} "
                f"nact={nact} rho={rho:.3e} rho_loose={rho_l:.3e} ref={ref['cls']} changes={ref.get('changes', 0)}")
        cls = ref["cls"]
        if ref["cls"] in ("DONE",):
            xr = ref["x"]
            dq = q0 - q_of(d, xr)
            dx = np.abs(xr - x)
            moved = [i for i in range(d["n"]) if dx[i] > 4 * U * max(abs(x[i]), abs(xr[i]))]
            if moved:
                comp = components(d, moved, act_i)
                Qm = max(comp_magnitude(d, x, comp), comp_magnitude(d, xr, comp), 1e-300)
                dq_rel = dq / Qm
                mrel = max(dx[i] / max(abs(x[i]), abs(xr[i]), 1e-300) for i in moved)
            else:
                Qm, dq_rel, mrel = 0.0, 0.0, 0.0
            if not moved or dq_rel <= 1e-13:
                cls = "HONEST"
            elif dq_rel <= 1e-9:
                cls = "GRAY"
            else:
                cls = "FALSE"
            line += (f" drops={ref['drops']} adds={ref['adds']} dq={dq:.3e} q={q0:.6e} moved={len(moved)} "
                     f"dq_rel_comp={dq_rel:.3e} mrel={mrel:.3e}")
        line += f" cls={cls} meta[{d['meta']}]"
        print(line)
        counts[(d["why"], cls)] = counts.get((d["why"], cls), 0) + 1
    print("SUMMARY")
    for k in sorted(counts):
        print(f"  why={k[0]} cls={k[1]} n={counts[k]}")


if __name__ == "__main__":
    main()

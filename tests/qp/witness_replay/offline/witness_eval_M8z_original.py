# QPC-S v3 design scratch (DIAGNOSTIC ONLY): offline witness re-implementation on QPCSDUMP files.
# usage: witness_eval.py <tools dir with ref_qp.py> <dump dir> [more dirs]
# For every dump whose L test fails, builds the v2 component (failing free columns <-> equality and working
# inequality rows, transitive), then tries several least-squares solves for dlambda and checks the RESULTING
# witness lambda* = lambda^ + dlambda FROM SCRATCH on (x, lambda*): r* = Hx + g + A'lambda*, rounding c_i u m*_i,
# t*_i = max(|g_i|, |Hx_i|, |(A'lambda*)_i|). Tiers per solve:
#   free  : e*_i <= tau t*_i for every free column (no floor beyond the evaluation rounding term)
#   local : e*_i - kw u (|A|'|lambda*|)_i <= tau t*_i  (column-local floor; componentwise backward error)
#   comp  : e*_i - kw u (sum_{j in U}|a_ji|) max_U |lambda*_j| <= tau t*_i (the v2 component-max floor; NOT a pass)
import sys, os, glob, re, collections, math
import numpy as np
from scipy.linalg import lapack

sys.path.insert(0, sys.argv[1])
from ref_qp import load

U = 2.0 ** -53
KW = 100.0
KZ = float(os.environ.get("KZ", "100"))
SNAP = os.environ.get("SNAP", "col")
HARD = float(os.environ.get("HARD", str(2.0**53)))


def sym_solve_factory(K):
    """dsytrf on the upper triangle (the DenseSymmetricFactor path: LAPACK dsytrf/dsytrs, Bunch-Kaufman)."""
    lu, piv, info = lapack.dsytrf(K, lower=0)
    if info > 0:
        return None
    def solve(rhs):
        x, info2 = lapack.dsytrs(lu, piv, rhs, lower=0)
        return x
    return solve


def analyse(d, variants):
    n, me, mi = d["n"], d["me"], d["mi"]
    H, g, x = d["H"], d["g"], d["x"]
    Ae = d["Ae"] if me else np.zeros((0, n))
    Ai = d["Ai"] if mi else np.zeros((0, n))
    le = d["lambda_e"] if me else np.zeros(0)
    li = d["lambda_i"] if mi else np.zeros(0)
    z = d["z"]
    bs = np.array(d["bound_state"])
    aw = sorted(d["active_ineq"])
    tau = 10 * d["otol"]
    free = bs == 0
    hx = H @ x
    cH = (H != 0).sum(1) + 1.0
    cnt = cH + (Ae != 0).sum(0) + (Ai != 0).sum(0)
    absA_e, absA_i = np.abs(Ae), np.abs(Ai)
    mHg = np.abs(H) @ np.abs(x) + np.abs(g)

    def reading(le_, li_):
        atl = Ae.T @ le_ + Ai.T @ li_
        r = hx + g + atl
        mA = absA_e.T @ np.abs(le_) + absA_i.T @ np.abs(li_)
        m = mHg + mA
        e = np.maximum(0.0, np.abs(r) - cnt * U * m)
        t = np.maximum.reduce([np.abs(g), np.abs(hx), np.abs(atl)])
        return r, e, t, mA, m

    r0, e0, t0, mA0, m0 = reading(le, li)
    t0z = np.maximum(t0, np.abs(z))
    failing = [i for i in range(n) if free[i] and not (e0[i] <= tau * t0z[i])]
    out = dict(nfail=len(failing))
    if not failing:
        return out
    col_in = np.zeros(n, bool)
    rows = []
    eq_in = np.zeros(me, bool)
    in_in = np.zeros(mi, bool)
    awset = set(aw)
    stack = list(failing)
    col_in[failing] = True
    cols = []
    while stack:
        i = stack.pop()
        cols.append(i)
        for j in np.nonzero(Ae[:, i])[0]:
            if eq_in[j]:
                continue
            eq_in[j] = True
            rows.append((0, j))
            for k in np.nonzero(Ae[j])[0]:
                if free[k] and not col_in[k]:
                    col_in[k] = True
                    stack.append(k)
        for j in np.nonzero(Ai[:, i])[0]:
            if in_in[j] or j not in awset:
                continue
            in_in[j] = True
            rows.append((1, j))
            for k in np.nonzero(Ai[j])[0]:
                if free[k] and not col_in[k]:
                    col_in[k] = True
                    stack.append(k)
    cols = np.array(cols)
    nc, nu = len(cols), len(rows)
    out.update(nc=nc, nu=nu)
    B = np.zeros((nc, nu))
    lam0 = np.zeros(nu)
    for u, (k, j) in enumerate(rows):
        B[:, u] = (Ae if k == 0 else Ai)[j, cols]
        lam0[u] = (le if k == 0 else li)[j]
    an1 = np.abs(B).sum(1)
    freeidx = np.nonzero(free)[0]
    pinned_touched = sorted({k for (kk, j) in rows for k in np.nonzero((Ae if kk == 0 else Ai)[j])[0] if not free[k]})

    def lam_of(dl):
        le2, li2 = le.copy(), li.copy()
        for u, (k, j) in enumerate(rows):
            if k == 0:
                le2[j] = le[j] + dl[u]
            else:
                li2[j] = li[j] + dl[u]
        return le2, li2

    def check(dl):
        le2, li2 = lam_of(dl)
        r, e, t, mA, m = reading(le2, li2)
        lamt = lam0 + dl
        ymax = np.abs(lamt).max() if nu else 0.0
        compfl = np.zeros(n)
        compfl[cols] = KW * U * an1 * ymax

        def rho(fl):
            ee = np.maximum(0.0, e - fl)[freeidx]
            tt = t[freeidx]
            with np.errstate(divide="ignore", invalid="ignore"):
                q = np.where(ee == 0, 0.0, np.where(tt > 0, ee / (tau * np.where(tt > 0, tt, 1)), np.inf))
            return float(q.max()) if q.size else 0.0

        rf = rho(0.0)
        rl = rho(KW * U * mA)
        rc = rho(compfl)
        # local kappa required (decade reading of comp-only)
        ee = e[freeidx] - tau * t[freeidx]
        bad = ee > 0
        kreq = 0.0
        if bad.any():
            den = U * mA[freeidx][bad]
            kreq = float(np.max(np.where(den > 0, ee[bad] / np.where(den > 0, den, 1), np.inf)))
        # witness signs: working inequality rows (lambda* >= 0), pinned touched z* sign
        sgn = 0.0
        for u, (k, j) in enumerate(rows):
            if k == 1 and lamt[u] < 0:
                sgn = max(sgn, -lamt[u])
        zs = 0.0
        for kcol in pinned_touched:
            zstar = r[kcol]  # z* = r(lambda*) on a pinned column
            wrong = -zstar if bs[kcol] == 1 else (zstar if bs[kcol] == 2 else 0.0)
            if bs[kcol] in (1, 2) and wrong > 0:
                zs = max(zs, wrong / max(t[kcol], 1e-300))
        # the v2/reviewer form: r + B dl with doubled counts and |B||dl| magnitudes (not a from-scratch recomputation)
        rt = r0[cols] + B @ dl
        madd = np.abs(B) @ np.abs(dl)
        cadd = (B != 0).sum(1)
        tt = np.maximum(t0[cols], np.abs((Ae.T @ le + Ai.T @ li)[cols] + B @ dl))
        ee2 = np.maximum(0, np.abs(rt) - (cnt[cols] + cadd) * U * (m0[cols] + madd))
        with np.errstate(divide="ignore", invalid="ignore"):
            q2 = np.where(ee2 == 0, 0.0, np.where(tt > 0, ee2 / (tau * np.where(tt > 0, tt, 1)), np.inf))
        rf2 = float(q2.max())
        lamt_ = lam0 + dl
        def q_of(fl):
            ee = np.maximum(0, ee2 - fl)
            with np.errstate(divide="ignore", invalid="ignore"):
                q = np.where(ee == 0, 0.0, np.where(tt > 0, ee / (tau * np.where(tt > 0, tt, 1)), np.inf))
            return float(q.max())
        rl2 = q_of(KW * U * (np.abs(B) @ np.abs(lamt_)))
        rc2 = q_of(KW * U * an1 * (np.abs(lamt_).max() if nu else 0.0))
        # from-scratch check but with the doubled count (isolates the count from the recomputation)
        e3 = np.maximum(0.0, np.abs(r) - 2 * cnt * U * m)[freeidx]
        with np.errstate(divide="ignore", invalid="ignore"):
            q3 = np.where(e3 == 0, 0.0, np.where(t[freeidx] > 0, e3 / (tau * np.where(t[freeidx] > 0, t[freeidx], 1)), np.inf))
        rf3 = float(q3.max())
        atl_ = Ae.T @ le2 + Ai.T @ li2
        gsc = max(1.0, np.abs(hx).max(initial=0), np.abs(g).max(initial=0), np.abs(Ae.T @ le2).max(initial=0), np.abs(Ai.T @ li2).max(initial=0))
        gsc0 = max(np.abs(hx).max(initial=0), np.abs(g).max(initial=0), np.abs(Ae.T @ le2).max(initial=0), np.abs(Ai.T @ li2).max(initial=0))
        ww = 0.0
        for j in aw:
            ww = max(ww, -li2[j])
        for kcol in range(n):
            if bs[kcol] == 1: ww = max(ww, -r[kcol])
            elif bs[kcol] == 2: ww = max(ww, r[kcol])
        ww0 = 0.0
        for j in aw:
            ww0 = max(ww0, -li[j])
        for kcol in range(n):
            if bs[kcol] == 1: ww0 = max(ww0, -z[kcol])
            elif bs[kcol] == 2: ww0 = max(ww0, z[kcol])
        sign_ok = ww <= d["otol"] * gsc
        sign_ok_H = ww0 <= d["otol"] * max(1.0, np.abs(hx).max(initial=0), np.abs(g).max(initial=0), np.abs(Ae.T @ le).max(initial=0), np.abs(Ai.T @ li).max(initial=0))
        return dict(sign_ok=sign_ok, sign_ok_H=sign_ok_H, gsc0=gsc0, rf=rf, rl=rl, rc=rc, rf2=rf2, rl2=rl2, rc2=rc2, rf3=rf3, kreq=kreq, sgn=sgn, zs=zs, dlmax=float(np.abs(dl).max()) if nu else 0.0)

    out["zs_hat"] = check(np.zeros(nu))["zs"]
    if nu == 0:
        c0 = check(np.zeros(0))
        for v in variants:
            out[v] = c0
        return out

    # weights
    w_data = np.abs(B).max(1)
    tpos = t0[cols][t0[cols] > 0]
    tfloor = tpos.min() if tpos.size else 1.0
    w_data = np.where(w_data > 0, 1.0 / np.where(w_data > 0, w_data, 1), 1.0 / np.maximum(t0[cols], tfloor))

    def lstsq_w(wv, rres, rcond=None):
        Bw = B * wv[:, None]
        cn = np.linalg.norm(Bw, axis=0)
        cn[cn == 0] = 1
        y, *_ = np.linalg.lstsq(Bw / cn, -rres * wv, rcond=rcond)
        return y / cn

    def neighbour_fill(w):
        """w_i = 0 marks a column with no magnitude: give it the row-relative weight of its heaviest neighbour,
        max over rows j through it and columns k (w_k > 0) of w_k |a_jk| / |a_ji| (scale-covariant convention)."""
        w = w.copy()
        Babs = np.abs(B)
        for a in np.nonzero(w == 0)[0]:
            best = 0.0
            for u in np.nonzero(Babs[a])[0]:
                col = Babs[:, u] * w
                if col.max() > 0:
                    best = max(best, col.max() / Babs[a, u])
            w[a] = (best * HARD) if best > 0 else 1.0
        return w

    def tol_weights(dl):
        le2, li2 = lam_of(dl)
        r, e, t, mA, m = reading(le2, li2)
        tol = tau * t[cols] + cnt[cols] * U * m[cols]
        w = np.where(tol > 0, 1.0 / np.where(tol > 0, tol, 1.0), 0.0)
        return neighbour_fill(w)

    def resid_cols(dl):
        le2, li2 = lam_of(dl)
        r, *_ = reading(le2, li2)
        return r[cols]

    def aug_solve(wv, dl_start, delta, nref):
        """min ||W(r + B dl)|| by the regularized augmented system [I M; M' -delta^2 I] (M = W B D, unit columns),
        dense dsytrf; then nref refinement steps against the UNREGULARIZED system, each reusing the factor.
        Returns the list of iterates (dl after the solve and after each refinement step)."""
        Bw = B * wv[:, None]
        cn = np.linalg.norm(Bw, axis=0)
        cn[cn == 0] = 1
        M = Bw / cn
        K = np.zeros((nc + nu, nc + nu))
        K[:nc, :nc] = np.eye(nc)
        K[:nc, nc:] = M
        K[nc:, :nc] = M.T
        K[nc:, nc:] = -delta * delta * np.eye(nu)
        if not np.all(np.isfinite(K)):
            return None
        sol = sym_solve_factory(K)
        if sol is None:
            return None
        its = []
        yhat = np.zeros(nu)
        s = np.zeros(nc)
        rr = resid_cols(dl_start)
        b = -rr * wv
        for it in range(nref + 1):
            # unregularized augmented residual: [b - s - M yhat; -M' s]
            f1 = b - s - M @ yhat
            f2 = -(M.T @ s)
            corr = sol(np.concatenate([f1, f2]))
            if not np.all(np.isfinite(corr)):
                break
            s = s + corr[:nc]
            yhat = yhat + corr[nc:]
            its.append(dl_start + yhat / cn)
        return its

    def snap(dl):
        """Zero every component row multiplier that is ROUNDING-ZERO at the candidate: |lambda*_j| ||a_j||inf <=
        KZ u s_j, s_j = max over supp(a_j) of t*_k EXCLUDING row j's own term (own-excluded local scale)."""
        le2, li2 = lam_of(dl)
        atl = Ae.T @ le2 + Ai.T @ li2
        lamt = lam0 + dl
        out_dl = dl.copy()
        for u, (k, j) in enumerate(rows):
            a = (Ae if k == 0 else Ai)[j]
            supp = np.nonzero(a)[0]
            own = a[supp] * lamt[u]
            if SNAP == "max":
                s_j = np.max(np.maximum.reduce([np.abs(g[supp]), np.abs(hx[supp]), np.abs(atl[supp] - own)]))
                if abs(lamt[u]) * np.abs(a[supp]).max() <= KZ * U * s_j:
                    out_dl[u] = -lam0[u]
            else:
                # PER-COLUMN: |a_jk lambda_j| <= KZ u t_k^(-j) on every column k of row j whose other terms are not all zero
                tex = np.maximum.reduce([np.abs(g[supp]), np.abs(hx[supp]), np.abs(atl[supp] - own)])
                live = tex > 0
                if np.all(np.abs(own[live]) <= KZ * U * tex[live]):
                    out_dl[u] = -lam0[u]
        return out_dl

    def best_of(cands, with_snap=False):
        if with_snap:
            cands = list(cands) + [snap(dl) for dl in cands]
        best = None
        for dl in cands:
            c = check(dl)
            key = (0 if c["rf"] <= 1 else (1 if c["rl"] <= 1 else 2), c["rf"])
            if best is None or key < best[0]:
                best = (key, c, dl)
        return best

    for v in variants:
        zs = v.endswith("z")
        if zs:
            v0 = v[:-1]
        else:
            v0 = v
        if v0 == "Z":
            out[v] = best_of([np.zeros(nu)], True)[1]
            continue
        if zs and v0 == "v2":
            out[v] = best_of([lstsq_w(w_data, r0[cols])], True)[1]
            continue
        if zs and (v0.startswith("M") or v0.startswith("T")):
            # M<d>z: stage 1 weights 1/m_i (row-, column- and objective-scale invariant), stage 2 tested weights;
            # T<d>z: tested weights only. Both with the null candidate (lambda*_U = 0) and the snap.
            dexp = int(v0[1:]); delta = 10.0 ** (-dexp)
            null = -lam0.copy()
            cands = [np.zeros(nu), null]
            b0 = best_of(cands, True)
            if v0.startswith("M"):
                mm = m0[cols].copy()
                w1 = neighbour_fill(np.where(mm > 0, 1.0 / np.where(mm > 0, mm, 1.0), 0.0))
            else:
                w1 = tol_weights(np.zeros(nu))
            st1 = aug_solve(w1, np.zeros(nu), delta, 2)
            if st1 is None:
                out[v] = dict(skip=1); continue
            cands += st1
            b1 = best_of(st1, False)  # stage 2 starts from the best stage-1 LS iterate (never from null/snap)
            if v0.startswith("M"):
                st2 = aug_solve(tol_weights(b1[2]), b1[2], delta, 2)
                if st2 is not None:
                    cands += st2
            out[v] = best_of(cands, True)[1]
            continue
        if zs and v0.startswith("A"):
            dexp = int(v0[1:].split("r")[0]); nref = int(v0.split("r")[1]) if "r" in v0 else 2
            delta = 10.0 ** (-dexp)
            st1 = aug_solve(w_data, np.zeros(nu), delta, nref)
            if st1 is None:
                out[v] = dict(skip=1); continue
            b1 = best_of(st1, False)
            st2 = aug_solve(tol_weights(b1[2]), b1[2], delta, nref)
            out[v] = best_of([np.zeros(nu), -lam0.copy()] + list(st1) + (st2 if st2 is not None else []), True)[1]
            continue
        if zs and v0 == "S2":
            dl = lstsq_w(w_data, r0[cols]); c = [np.zeros(nu), dl]
            wt = 1.0 / np.maximum(t0[cols], tfloor)
            for _ in range(3):
                dl = dl + lstsq_w(wt, resid_cols(dl), rcond=1e-15); c.append(dl)
            out[v] = best_of(c, True)[1]
            continue
        if v == "v2":
            out[v] = check(lstsq_w(w_data, r0[cols]))
        elif v == "S2":
            dl = lstsq_w(w_data, r0[cols])
            wt = 1.0 / np.maximum(t0[cols], tfloor)
            for _ in range(3):
                dl = dl + lstsq_w(wt, resid_cols(dl), rcond=1e-15)
            out[v] = check(dl)
        elif v.startswith("A"):
            # A<delta exp>: two-stage, production algebra. stage 1 data weights; stage 2 tested weights at stage-1 point
            dexp = int(v[1:].split("r")[0])
            nref = int(v.split("r")[1]) if "r" in v else 2
            delta = 10.0 ** (-dexp)
            st1 = aug_solve(w_data, np.zeros(nu), delta, nref)
            if st1 is None:
                out[v] = dict(skip=1)
                continue
            b1 = best_of(st1)
            st2 = aug_solve(tol_weights(b1[2]), b1[2], delta, nref)
            cands = list(st1) + (st2 if st2 is not None else [])
            b = best_of(cands)
            out[v] = b[1]
        elif v.startswith("T"):
            # tested weights only (single stage), production algebra
            dexp = int(v[1:])
            st = aug_solve(tol_weights(np.zeros(nu)), np.zeros(nu), 10.0 ** (-dexp), 2)
            out[v] = dict(skip=1) if st is None else best_of(st)[1]
        elif v.startswith("L"):
            # Lawson IRLS: A-variant then k reweighting rounds w <- w * sqrt(|res|/tol) (normalized)
            k = int(v[1:])
            delta = 1e-8
            st1 = aug_solve(w_data, np.zeros(nu), delta, 2)
            if st1 is None:
                out[v] = dict(skip=1)
                continue
            b = best_of(st1)
            cands = list(st1)
            wv = tol_weights(b[2])
            for _ in range(k + 1):
                st = aug_solve(wv, b[2], delta, 2)
                if st is None:
                    break
                cands += st
                b = best_of(cands)
                rr = np.abs(resid_cols(b[2]))
                ratio = rr * tol_weights(b[2])
                wv = wv * np.sqrt(np.maximum(ratio, 1e-3))
            out[v] = b[1]
    return out


def main():
    variants = os.environ.get("VARIANTS", "v2,S2,A8,A6,A10,T8,L2").split(",")
    C = collections.Counter()
    tier = collections.defaultdict(collections.Counter)
    detail = []
    for dd in sys.argv[2:]:
        for p in sorted(glob.glob(os.path.join(dd, "qpcs_*.txt"))):
            if os.path.getsize(p) > 3e6:
                C["skip_big"] += 1
                continue
            d = load(p)
            if d["n"] > 1500:
                C["skip_big"] += 1
                continue
            Pm = re.search(r"P=(\d)", d["meta"]).group(1) == "1"
            o = analyse(d, variants)
            if o["nfail"] == 0:
                C[("Lok", Pm)] += 1
                continue
            v2 = o["v2"]
            # engine-equivalent classes from the v2 solve
            if v2["rf"] <= 1:
                cls = "v2free"
            elif v2["rl"] <= 1:
                cls = "v2local"
            elif v2["rc"] <= 1:
                cls = "v2componly"
            else:
                cls = "v2refuse"
            rv = "free" if v2["rf2"] <= 1 else ("local" if v2["rl2"] <= 1 else ("componly" if v2["rc2"] <= 1 else "refuse"))
            cls = "rev-" + rv + "/fs-" + cls[2:]
            C[(Pm, cls)] += 1
            for v in variants:
                c = o[v]
                if c.get("skip"):
                    tv = "skip"
                elif c["rf"] <= 1:
                    tv = "free"
                elif c["rl"] <= 1:
                    tv = "local"
                elif c["rc"] <= 1:
                    tv = "componly"
                else:
                    tv = "refuse"
                tier[(Pm, cls, v)][tv] += 1
                if tv in ("free", "local") and not c["sign_ok"]:
                    tier[(Pm, cls, v)]["pass_but_witness_sign_fails"] += 1
                if tv in ("free", "local") and not c["sign_ok_H"]:
                    tier[(Pm, cls, v)]["pass_but_H_sign_fails"] += 1
                if tv in ("free", "local") and c["zs"] > d["otol"]:
                    tier[(Pm, cls, v)]["pass_zstar_wrong_rel_t"] += 1
                    if o["zs_hat"] > d["otol"]:
                        tier[(Pm, cls, v)]["  ...already_wrong_at_lambda_hat"] += 1
                    if c["zs"] > 1e-3:
                        tier[(Pm, cls, v)]["  ...zstar_wrong_gt_1e-3_rel_t"] += 1
                if c["gsc0"] < 1.0:
                    tier[(Pm, cls, v)]["gscale_floor_binds"] += 1
            detail.append((os.path.basename(p), d["why"].strip(), d["n"], Pm, cls, o))
    print("dump classes (engine P, v2-solve class):")
    for k, v in sorted(C.items(), key=str):
        print("  ", k, v)
    print("tiers per variant, by (engine P, v2 class):")
    for k in sorted(tier, key=str):
        print("  ", k, dict(tier[k]))
    if os.environ.get("DETAIL"):
        for nm, why, n, Pm, cls, o in detail:
            print(nm, why, n, Pm, cls, o.get("nc"), o.get("nu"),
                  {v: {kk: (f"{vv:.2g}" if isinstance(vv, float) else vv) for kk, vv in o[v].items()} for v in variants})


main()

"""The harness's independent KKT reading of a point (x, and optionally multipliers) on a QP.

Everything here is recomputed from the QP data; nothing is read from the solver's counters.
Sign convention (hven's): stationarity r = Hx + g + Ae'le + Ai'li - z, li >= 0, z >= 0 at a lower
bound, z <= 0 at an upper bound, against the EFFECTIVE box (trust region folded in).

Scales (all dimensionless readings divide by these):
  row j:        s_j = max(1, |b_j|, ||a_j||_1 ||x||_inf)       (the walk's own row scale)
  bound i:      s_i = max(1, |bound_i|, ||x||_inf)               (the walk's own bound scale)
  stationarity: S   = max(1, ||g||_inf, ||Hx||_inf)              (the data's gradient scale; the
                multiplier terms are deliberately NOT in S, so a huge multiplier cannot hide a
                residual), after each component's rounding floor c_i u m_i is taken out
                (m_i = the sum of the magnitudes of the terms forming r_i, c_i their count).
Active set for the multiplier search: a row / bound whose slack is at most TAU_ACT times its scale.

kkt_point() reads x in two stages and reports the smaller dual residual:
  stage 1 (`given`): the given row multipliers, wrong signs projected to 0 and multipliers on
    rows the point is not on set to 0; every active bound's multiplier chosen optimally (the
    sign-constrained value that best cancels its component -- this also recovers the TR duals the
    walk exports as 0);
  stage 2 (`best`): the best sign-respecting multipliers on the active set, by bounded linear
    least squares -- the question "is x a KKT point at all", independent of what was returned.
For a convex QP a point passing primal and stage-2 dual tolerances is optimal (a certificate);
for a nonconvex one it is a first-order point, and second_order() reads the curvature of H on the
null space of every active constraint (a negative eigenvalue there refutes a local minimum)."""
import numpy as np
import scipy.sparse as sp
from scipy.optimize import lsq_linear

U = np.finfo(float).eps / 2
TAU_ACT = 1e-6
DENSE_LSQ_MAX = 800


def primal(q, x):
    xi = float(np.max(np.abs(x))) if len(x) else 0.0
    out = {'eq_abs': 0.0, 'eq_rel': 0.0, 'ineq_abs': 0.0, 'ineq_rel': 0.0, 'box_abs': 0.0, 'box_rel': 0.0}
    if q.me:
        a1 = np.asarray(abs(q.Ae).sum(axis=1)).ravel()
        r = np.abs(q.Ae @ x - q.be)
        s = np.maximum.reduce([np.ones(q.me), np.abs(q.be), a1 * xi])
        out['eq_abs'], out['eq_rel'] = float(r.max()), float((r / s).max())
    if q.mi:
        a1 = np.asarray(abs(q.Ai).sum(axis=1)).ravel()
        v = np.maximum(0.0, q.Ai @ x - q.bi)
        s = np.maximum.reduce([np.ones(q.mi), np.abs(q.bi), a1 * xi])
        out['ineq_abs'], out['ineq_rel'] = float(v.max()), float((v / s).max())
    vlo = np.where(np.isfinite(q.lo), q.lo - x, 0.0)
    vup = np.where(np.isfinite(q.up), x - q.up, 0.0)
    v = np.maximum(0.0, np.maximum(vlo, vup))
    b = np.where(vlo >= vup, np.abs(np.where(np.isfinite(q.lo), q.lo, 0.0)),
                 np.abs(np.where(np.isfinite(q.up), q.up, 0.0)))
    s = np.maximum(np.maximum(1.0, b), xi)
    if len(x):
        out['box_abs'], out['box_rel'] = float(v.max()), float((v / s).max())
    out['primal_rel'] = max(out['eq_rel'], out['ineq_rel'], out['box_rel'])
    out['primal_abs'] = max(out['eq_abs'], out['ineq_abs'], out['box_abs'])
    return out


def active_sets(q, x, tau=TAU_ACT):
    xi = float(np.max(np.abs(x))) if len(x) else 0.0
    act_i = np.zeros(q.mi, dtype=bool)
    slack_rel = np.zeros(q.mi)
    if q.mi:
        a1 = np.asarray(abs(q.Ai).sum(axis=1)).ravel()
        s = np.maximum.reduce([np.ones(q.mi), np.abs(q.bi), a1 * xi])
        slack_rel = (q.bi - q.Ai @ x) / s
        act_i = slack_rel <= tau
    bl = np.where(np.isfinite(q.lo), np.abs(q.lo), 0.0)
    bu = np.where(np.isfinite(q.up), np.abs(q.up), 0.0)
    at_lo = np.isfinite(q.lo) & ((x - q.lo) <= tau * np.maximum(np.maximum(1.0, bl), xi))
    at_up = np.isfinite(q.up) & ((q.up - x) <= tau * np.maximum(np.maximum(1.0, bu), xi))
    return act_i, slack_rel, at_lo, at_up


def _bound_fill(r, at_lo, at_up):
    """Chooses each active bound's multiplier optimally for residual r (before -z): at a lower
    bound z = max(r, 0) leaves min(r, 0); at an upper one z = min(r, 0) leaves max(r, 0); at a
    fixed (both) any z: 0 left. Returns (residual after, z)."""
    z = np.zeros_like(r)
    both = at_lo & at_up
    lo_only = at_lo & ~at_up
    up_only = at_up & ~at_lo
    z[both] = r[both]
    z[lo_only] = np.maximum(r[lo_only], 0.0)
    z[up_only] = np.minimum(r[up_only], 0.0)
    return r - z, z


def _stat_reading(q, x, hx, le, li, z, r):
    """Relative stationarity of residual r, beyond each component's rounding floor."""
    S = max(1.0, float(np.max(np.abs(q.g))) if q.n else 0.0, float(np.max(np.abs(hx))) if q.n else 0.0)
    absH = abs(q.H)
    m = absH @ np.abs(x) + np.abs(q.g) + np.abs(z)
    c = np.asarray((absH != 0).sum(axis=1)).ravel() + 2.0
    if q.me:
        m += abs(q.Ae).T @ np.abs(le)
        c += np.asarray((q.Ae != 0).sum(axis=0)).ravel()
    if q.mi:
        m += abs(q.Ai).T @ np.abs(li)
        c += np.asarray((q.Ai != 0).sum(axis=0)).ravel()
    beyond = np.maximum(0.0, np.abs(r) - c * U * m)
    worst = int(np.argmax(beyond)) if q.n else -1
    return {'S': S, 'stat_rel': float(beyond.max() / S) if q.n else 0.0,
            'stat_raw_rel': float(np.max(np.abs(r)) / S) if q.n else 0.0, 'stat_worst_index': worst}


def stage_given(q, x, le, li, act_i, at_lo, at_up):
    hx = q.H @ x
    le = np.zeros(q.me) if le is None or len(le) != q.me else le
    li = np.zeros(q.mi) if li is None or len(li) != q.mi else li
    lip = np.where(act_i, np.maximum(li, 0.0), 0.0)
    r0 = hx + q.g
    if q.me:
        r0 = r0 + q.Ae.T @ le
    if q.mi:
        r0 = r0 + q.Ai.T @ lip
    r, z = _bound_fill(r0, at_lo, at_up)
    out = _stat_reading(q, x, hx, le, lip, z, r)
    return out, (le, lip, z)


def stage_best(q, x, act_i, at_lo, at_up, time_cap=60.0, force_iterative=False):
    """Bounded least squares over (le free, li_active >= 0, bound multipliers sign-constrained)."""
    hx = q.H @ x
    rhs = -(hx + q.g)
    cols, lb, ub = [], [], []
    if q.me:
        cols.append(q.Ae.T.tocsc())
        lb += [-np.inf] * q.me
        ub += [np.inf] * q.me
    ia = np.flatnonzero(act_i)
    if len(ia):
        cols.append(q.Ai[ia].T.tocsc())
        lb += [0.0] * len(ia)
        ub += [np.inf] * len(ia)
    il = np.flatnonzero(at_lo)
    iu = np.flatnonzero(at_up)
    if len(il):  # -z_lo e_i, z_lo >= 0
        cols.append(sp.csc_matrix((-np.ones(len(il)), (il, np.arange(len(il)))), shape=(q.n, len(il))))
        lb += [0.0] * len(il)
        ub += [np.inf] * len(il)
    if len(iu):  # +w e_i, w = -z_up >= 0
        cols.append(sp.csc_matrix((np.ones(len(iu)), (iu, np.arange(len(iu)))), shape=(q.n, len(iu))))
        lb += [0.0] * len(iu)
        ub += [np.inf] * len(iu)
    le = np.zeros(q.me)
    li = np.zeros(q.mi)
    z = np.zeros(q.n)
    if cols:
        M = sp.hstack(cols).tocsc()
        k = M.shape[1]
        # column scaling for conditioning; the bounds are 0/inf, so scaling keeps them
        cn = np.sqrt(np.asarray(M.multiply(M).sum(axis=0)).ravel())
        cn[cn == 0] = 1.0
        Ms = M @ sp.diags(1.0 / cn)
        if not force_iterative and k <= DENSE_LSQ_MAX and q.n <= 5 * DENSE_LSQ_MAX:
            res = lsq_linear(Ms.toarray(), rhs, bounds=(lb, ub), method='bvls', tol=1e-14, max_iter=50 * k + 100)
        else:
            res = lsq_linear(Ms, rhs, bounds=(lb, ub), method='trf', lsq_solver='lsmr', tol=1e-12,
                             lsmr_tol=1e-14, max_iter=300)
        y = res.x / cn
        o = 0
        if q.me:
            le = y[:q.me]
            o = q.me
        if len(ia):
            li[ia] = y[o:o + len(ia)]
            o += len(ia)
        if len(il):
            z[il] += y[o:o + len(il)]
            o += len(il)
        if len(iu):
            z[iu] -= y[o:o + len(iu)]
    r = hx + q.g - z
    if q.me:
        r = r + q.Ae.T @ le
    if q.mi:
        r = r + q.Ai.T @ li
    return _stat_reading(q, x, hx, le, li, z, r), le, li, z


def kkt_point(q, x, le=None, li=None, z=None, want_best=True, tight=None):
    """The full reading. `tight`: when given, stage 2 runs only if stage 1 is above it."""
    p = primal(q, x)
    act_i, slack_rel, at_lo, at_up = active_sets(q, x)
    g1, mult1 = stage_given(q, x, le, li, act_i, at_lo, at_up)
    out = dict(p)
    out['n_act_ineq'] = int(act_i.sum())
    out['n_act_bound'] = int((at_lo | at_up).sum())
    out['stat_given'] = g1['stat_rel']
    out['stat_given_raw'] = g1['stat_raw_rel']
    out['S'] = g1['S']
    best = None
    if want_best and (tight is None or g1['stat_rel'] > tight):
        try:
            best, ble, bli, bz = stage_best(q, x, act_i, at_lo, at_up)
        except (np.linalg.LinAlgError, ValueError):
            # the least-squares solver's own SVD failed: retry on the iterative path, which needs none
            best, ble, bli, bz = stage_best(q, x, act_i, at_lo, at_up, force_iterative=True)
        out['stat_best'] = best['stat_rel']
        out['best_lambda_inf'] = float(max(np.max(np.abs(ble)) if q.me else 0.0,
                                           np.max(np.abs(bli)) if q.mi else 0.0,
                                           np.max(np.abs(bz)) if q.n else 0.0))
        out['stat_best_worst_index'] = best['stat_worst_index']
        out['_mult'] = (ble, bli, bz)
    else:
        out['stat_best'] = g1['stat_rel']
        out['_mult'] = mult1
    out['stat_xonly'] = min(out['stat_given'], out['stat_best'])
    # returned-multiplier readings (signature only): wrong signs and complementarity, as given
    if le is not None or li is not None or z is not None:
        S = g1['S']
        sign = 0.0
        comp = 0.0
        if q.mi and li is not None and len(li) == q.mi:
            sign = max(sign, float(np.max(np.maximum(0.0, -li))) / S)
            comp = max(comp, float(np.max(np.minimum(np.abs(li) / S, np.maximum(slack_rel, 0.0)))))
        if z is not None and len(z) == q.n:
            # z > 0 belongs at a lower bound, z < 0 at an upper one
            wrong = np.where(z > 0, ~at_lo, np.where(z < 0, ~at_up, False))
            sign_b = np.where((z > 0) & ~np.isfinite(q.lo), z, 0.0) + np.where((z < 0) & ~np.isfinite(q.up), -z, 0.0)
            sign = max(sign, float(np.max(np.abs(sign_b))) / S if q.n else 0.0)
            xi = float(np.max(np.abs(x))) if q.n else 0.0
            dl = np.where(np.isfinite(q.lo), (x - q.lo) / np.maximum(np.maximum(1.0, np.abs(np.where(np.isfinite(q.lo), q.lo, 0))), xi), np.inf)
            du = np.where(np.isfinite(q.up), (q.up - x) / np.maximum(np.maximum(1.0, np.abs(np.where(np.isfinite(q.up), q.up, 0))), xi), np.inf)
            sl = np.where(z > 0, dl, np.where(z < 0, du, 0.0))
            if q.n and wrong.any():
                comp = max(comp, float(np.max(np.where(wrong, np.minimum(np.abs(z) / S, sl), 0.0))))
        out['given_sign'] = sign
        out['given_compl'] = comp
        # the objective value the export's complementarity hides: sum |multiplier| x ABSOLUTE slack
        # (a positive multiplier on a row/bound the point is off by an absolute slack that is tiny
        # only relative to a large row scale)
        cobj = 0.0
        if q.mi and li is not None and len(li) == q.mi:
            cobj += float(np.maximum(li, 0.0) @ np.maximum(q.bi - q.Ai @ x, 0.0))
        if z is not None and len(z) == q.n:
            dl = np.where(np.isfinite(q.lo), np.maximum(x - q.lo, 0.0), 0.0)
            du = np.where(np.isfinite(q.up), np.maximum(q.up - x, 0.0), 0.0)
            cobj += float(np.maximum(z, 0.0) @ dl + np.maximum(-z, 0.0) @ du)
        out['given_compl_obj'] = cobj
        # the returned multipliers' own stationarity (no projection, TR duals read from the
        # residual as the walk exports them as 0) -- what a data half reading the export sees
        hx = q.H @ x
        r = hx + q.g
        if q.me and le is not None and len(le) == q.me:
            r = r + q.Ae.T @ le
        if q.mi and li is not None and len(li) == q.mi:
            r = r + q.Ai.T @ li
        if z is not None and len(z) == q.n:
            r = r - z
        out['given_stat_raw'] = float(np.max(np.abs(r)) / S) if q.n else 0.0
        out['given_lambda_inf'] = float(max(np.max(np.abs(le)) if (q.me and le is not None and len(le)) else 0.0,
                                            np.max(np.abs(li)) if (q.mi and li is not None and len(li)) else 0.0,
                                            np.max(np.abs(z)) if (z is not None and len(z)) else 0.0))
    return out


def violation_price(q, x, mult):
    """sum_j |multiplier_j| * violation_j(x): the first-order objective value a point x can buy by
    violating the constraints, priced at the multipliers `mult` = (le, li, z) (README: the
    feasibility-adjusted objective gap)."""
    le, li, z = mult
    p = 0.0
    if q.me:
        p += float(np.abs(le) @ np.abs(q.Ae @ x - q.be))
    if q.mi:
        p += float(np.abs(li) @ np.maximum(0.0, q.Ai @ x - q.bi))
    vlo = np.where(np.isfinite(q.lo), np.maximum(0.0, q.lo - x), 0.0)
    vup = np.where(np.isfinite(q.up), np.maximum(0.0, x - q.up), 0.0)
    p += float(np.abs(z) @ (vlo + vup))
    return p


def second_order(q, x, nmax=3000):
    """lambda_min of Z'HZ, Z a basis of the null space of every active constraint at x (equality
    rows, active rows, active bounds). None when n > nmax. A value below -1e-8 max(1, ||H||)
    refutes a local minimum (second-order necessary condition on the critical cone's subspace)."""
    if q.n > nmax:
        return None, None
    act_i, _, at_lo, at_up = active_sets(q, x)
    rows = []
    if q.me:
        rows.append(q.Ae.toarray())
    if act_i.any():
        rows.append(q.Ai[np.flatnonzero(act_i)].toarray())
    ib = np.flatnonzero(at_lo | at_up)
    if len(ib):
        E = np.zeros((len(ib), q.n))
        E[np.arange(len(ib)), ib] = 1.0
        rows.append(E)
    H = q.H.toarray()
    hn = float(np.max(np.abs(H))) if q.n else 0.0
    if rows:
        A = np.vstack(rows)
        _, s, vt = np.linalg.svd(A, full_matrices=True)
        rk = int((s > 1e-10 * max(1.0, s[0] if len(s) else 1.0)).sum())
        Z = vt[rk:].T
    else:
        Z = np.eye(q.n)
    if Z.shape[1] == 0:
        return float('inf'), hn
    return float(np.linalg.eigvalsh(Z.T @ H @ Z).min()), hn

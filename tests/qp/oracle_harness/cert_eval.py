#!/usr/bin/env python3
"""Offline terminal-certificate readings of every OPTIMAL claim in harness passes.

For each (QP, arm) whose replay status is `optimal`, reads the QP dump and the replay's exported
(x, lambda_e, lambda_i, z, tr_active) and computes, from the QP data only (hven's sign convention:
r = Hx + g + Ae'le + Ai'li - z, li >= 0, z >= 0 at a lower bound, z <= 0 at an upper one, against
the EFFECTIVE box -- trust region folded in), the readings a complete terminal certificate could
apply IN THE WALK, i.e. on the exported multipliers (no least-squares re-pricing):

  primal     p_rel     worst violation / walk row scale max(1,|b_j|,||a_j||_1 ||x||inf)
                       (eq two-sided, ineq one-sided, box); p_rel_beyond the same past each row's
                       rounding floor (nnz+1) u (|a_j||x| + |b_j|); h_l1 = sum|Ae x-be| + sum(Ai x-bi)+
                       over ALL rows (the SQP's h at the linearization); h_floor its rounding level
  stationarity         res = r with z as exported, TR-pinned z recovered as the residual (the walk
                       clears it at export; in the walk the gate sees it), beyond each component's
                       rounding floor c_i u m_i:
                       stat_data  / S_data = max(1,||g||,||Hx||)        (multipliers left out)
                       stat_walk  raw / S_walk = max(S_data,||Ae'le||,||Ai'li||) (the walk's
                                  free_block_stationarity scale, normwise)
                       stat_comp  componentwise / max(1, t_i), t_i = max|terms of r_i|
  signs      sign_data worst wrong-signed multiplier / S_data (li < 0; z > 0 with no finite lower
                       bound or z < 0 with no finite upper bound; a TR-recovered z of the wrong side)
             sign_comp the same, each over its own local scale max(1, t over its columns)
  complementarity      gap_abs = sum li+ * (bi - Ai x)+ + sum z+ (x - lo)+ + sum z- (up - x)+
                       (the objective a slack priced row/bound hides); gap_rel = gap_abs/max(1,|f|);
                       slack_priced = worst slack/row scale over rows/bounds whose multiplier is not
                       rounding-zero (the data half's slack)
  data half  dh_*      detail::certificate_reading as walk_engine.h defines it (working set
                       approximated: rows with li != 0, bounds with z != 0 or x on the bound) and
                       its verdict certificate_data_half_holds at feas = opt = 1e-9.
  re-priced  *_rz      the same stationarity, sign and complementarity readings after THE BOUND
                       RE-PRICE: z on every pinned column recomputed at the exported x (the walk
                       prices z at its pass's EQP answer, which the stationary disjunct does not
                       export); signs read against the side x sits on.
  2nd order  so2_strong, n_weak (nonconvex, n <= 1500): lambda_min of H on the null space of the
                       strongly active constraints, and the count of weakly active ones.
A row whose reading raised carries `ERR ...` under dh_holds; with such a row the program prints their
count and ends with exit code 1, the table written.
Design and tables: docs/notes/2026-12-qp-terminal-certificate.md; curves: cert_curves.py.
usage: cert_eval.py CORPUSROOT OUT.tsv RUNDIR:JUDGED.tsv [RUNDIR:JUDGED.tsv ...]
(on Windows the two paths of a pair are joined by ';' instead of ':')"""
import csv
import math
import multiprocessing as mp
import os
import sys

HARNESS = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HARNESS)

import reserved_names

if __name__ == '__main__':  # before the packages are needed
    try:
        _PAIRS = [reserved_names.split_pair(spec) for spec in sys.argv[3:]]
    except ValueError as e:
        sys.exit(f'cert_eval.py: {e}')
    _JUDGED = [reserved_names.read_lines(judged) for _, judged in _PAIRS]

import numpy as np
import scipy.sparse as sp

import qpio

U = np.finfo(float).eps / 2
FEAS = OPT = 1e-9


def rowwise(A, x, b, two_sided):
    """per-row (viol_abs, row_scale, floor, norm1, norm_inf, resid)"""
    m = A.shape[0]
    if m == 0:
        z = np.zeros(0)
        return z, z, z, z, z, z
    xi = float(np.max(np.abs(x))) if len(x) else 0.0
    absA = abs(A)
    n1 = np.asarray(absA.sum(axis=1)).ravel()
    ninf = np.asarray(absA.max(axis=1).todense()).ravel()
    nnz = np.diff(A.indptr).astype(float)
    resid = A @ x - b
    viol = np.abs(resid) if two_sided else np.maximum(0.0, resid)
    scale = np.maximum.reduce([np.ones(m), np.abs(b), n1 * xi])
    floor = (nnz + 1.0) * U * (absA @ np.abs(x) + np.abs(b))
    return viol, scale, floor, n1, ninf, resid


def evaluate(q, r):
    n, me, mi = q.n, q.me, q.mi
    x = r['x']
    le = r.get('lambda_e', np.zeros(me))
    li = r.get('lambda_i', np.zeros(mi))
    z = r.get('z', np.zeros(n)).copy()
    tra = r.get('tr_active', np.zeros(n))
    if len(le) != me:
        le = np.zeros(me)
    if len(li) != mi:
        li = np.zeros(mi)
    if len(tra) != n:
        tra = np.zeros(n)
    lo, up = q.lo, q.up
    xi = float(np.max(np.abs(x))) if n else 0.0
    hx = q.H @ x
    ae_t = q.Ae.T @ le if me else np.zeros(n)
    ai_t = q.Ai.T @ li if mi else np.zeros(n)
    atl = ae_t + ai_t
    r0 = hx + q.g + atl
    # TR-pinned z: the walk exports 0; it held the residual
    tr_sign_wrong = 0.0
    for i in np.flatnonzero(tra > 0.5):
        z[i] = r0[i]
        dlo = abs(x[i] - lo[i]) if np.isfinite(lo[i]) else np.inf
        dup = abs(up[i] - x[i]) if np.isfinite(up[i]) else np.inf
        if dlo <= dup and z[i] < 0:
            tr_sign_wrong = max(tr_sign_wrong, -z[i])
        if dup < dlo and z[i] > 0:
            tr_sign_wrong = max(tr_sign_wrong, z[i])
    res = r0 - z
    S_data = max(1.0, float(np.max(np.abs(q.g))) if n else 0.0, float(np.max(np.abs(hx))) if n else 0.0)
    S_walk = max(S_data, float(np.max(np.abs(ae_t))) if me else 0.0, float(np.max(np.abs(ai_t))) if mi else 0.0)
    absH = abs(q.H)
    m_i = absH @ np.abs(x) + np.abs(q.g) + np.abs(z)
    c_i = np.asarray((absH != 0).sum(axis=1)).ravel() + 2.0
    if me:
        m_i = m_i + abs(q.Ae).T @ np.abs(le)
        c_i = c_i + np.asarray((q.Ae != 0).sum(axis=0)).ravel()
    if mi:
        m_i = m_i + abs(q.Ai).T @ np.abs(li)
        c_i = c_i + np.asarray((q.Ai != 0).sum(axis=0)).ravel()
    fl = c_i * U * m_i
    beyond = np.maximum(0.0, np.abs(res) - fl)
    t = np.maximum.reduce([np.abs(q.g), np.abs(hx), np.abs(atl), np.abs(z)]) if n else np.zeros(0)
    out = {}
    out['S_data'] = S_data
    out['S_walk'] = S_walk
    out['stat_data'] = float(beyond.max() / S_data) if n else 0.0
    out['stat_data_raw'] = float(np.abs(res).max() / S_data) if n else 0.0
    out['stat_walk'] = float(np.abs(res).max() / S_walk) if n else 0.0
    out['stat_comp'] = float((beyond / np.maximum(1.0, t)).max()) if n else 0.0
    # Oettli-Prager: each component over the SUM of its term magnitudes (the SQP guard's form)
    out['stat_op'] = float((beyond / np.maximum(1.0, m_i)).max()) if n else 0.0
    # primal
    ve, se, fe, n1e, nie, re_ = rowwise(q.Ae, x, q.be, True)
    vi, si, fi, n1i, nii, ri_ = rowwise(q.Ai, x, q.bi, False)
    vlo = np.where(np.isfinite(lo), lo - x, -np.inf)
    vup = np.where(np.isfinite(up), x - up, -np.inf)
    vb = np.maximum(0.0, np.maximum(vlo, vup))
    bb = np.where(vlo >= vup, np.where(np.isfinite(lo), np.abs(lo), 0.0), np.where(np.isfinite(up), np.abs(up), 0.0))
    sb = np.maximum(np.maximum(1.0, bb), xi)
    parts = [(ve / se) if me else np.zeros(1), (vi / si) if mi else np.zeros(1), (vb / sb) if n else np.zeros(1)]
    out['p_rel'] = float(max(p.max() for p in parts))
    out['p_eq_rel'] = float(parts[0].max())
    out['p_ineq_rel'] = float(parts[1].max())
    out['p_box_rel'] = float(parts[2].max())
    pb = [(np.maximum(0.0, ve - fe) / se) if me else np.zeros(1), (np.maximum(0.0, vi - fi) / si) if mi else np.zeros(1),
          (vb / sb) if n else np.zeros(1)]
    out['p_rel_beyond'] = float(max(p.max() for p in pb))
    out['p_abs'] = float(max(ve.max() if me else 0.0, vi.max() if mi else 0.0, vb.max() if n else 0.0))
    out['h_l1'] = float(ve.sum() + vi.sum())
    out['h_floor'] = float(fe.sum() + fi.sum())
    # signs
    wrong_li = np.maximum(0.0, -li) if mi else np.zeros(0)
    # side a variable sits on: the nearer finite bound; fixed (lo == up) is unsigned
    dlo_ = np.where(np.isfinite(lo), x - lo, np.inf)
    dup_ = np.where(np.isfinite(up), up - x, np.inf)
    fixed_ = np.isfinite(lo) & np.isfinite(up) & (lo == up)
    side_lo = dlo_ <= dup_
    # a z of the wrong sign for the side x is on (or with no bound on its side) is wrong-signed
    wrong_z = np.where(fixed_, 0.0, np.where(side_lo, np.maximum(0.0, -z), np.maximum(0.0, z)))
    wrong_z = np.where(np.isfinite(wrong_z), wrong_z, 0.0)
    sd = max(float(wrong_li.max()) if mi else 0.0, float(wrong_z.max()) if n else 0.0, tr_sign_wrong)
    out['sign_data'] = sd / S_data
    # local scale per row = max t over its columns
    def row_local(A):
        if A.shape[0] == 0:
            return np.zeros(0)
        Ab = A.tocsr()
        loc = np.zeros(A.shape[0])
        for j in range(A.shape[0]):
            cols = Ab.indices[Ab.indptr[j]:Ab.indptr[j + 1]]
            loc[j] = t[cols].max() if len(cols) else 0.0
        return loc
    loc_i = row_local(q.Ai)
    loc_e = row_local(q.Ae)
    sc = 0.0
    if mi:
        sc = max(sc, float((wrong_li / np.maximum(1.0, loc_i)).max()))
    if n:
        sc = max(sc, float((wrong_z / np.maximum(1.0, t)).max()))
    out['sign_comp'] = sc
    # complementarity
    slack_i = np.maximum(0.0, -ri_) if mi else np.zeros(0)
    dl = np.where(np.isfinite(lo), np.maximum(0.0, x - lo), 0.0)
    du = np.where(np.isfinite(up), np.maximum(0.0, up - x), 0.0)
    gap = (float(np.maximum(li, 0.0) @ slack_i) if mi else 0.0) + float(np.maximum(z, 0.0) @ dl + np.maximum(-z, 0.0) @ du)
    f = qpio.objective(q, x)
    out['f'] = f
    out['gap_abs'] = gap
    out['gap_rel'] = gap / max(1.0, abs(f))
    fs = max(1.0, abs(f), abs(float(q.g @ x)), abs(float(x @ hx)))
    out['gap_rel2'] = gap / fs
    # data half (detail::certificate_reading), working set approximated
    rz = 100.0 * U
    prod = 0.0
    slack_pr = 0.0
    if me:
        loc = np.maximum(loc_e, np.abs(le) * nie)
        num = (np.abs(re_) / se) * np.abs(le)
        prod = max(prod, float(np.where(num == 0, 0.0, num / np.maximum(loc, 1e-308)).max()))
    if mi:
        w = li != 0
        loc = np.maximum(loc_i, np.abs(li) * nii)
        num = (np.abs(ri_) / si) * np.abs(li)
        pr = np.where(w & (num != 0), num / np.maximum(loc, 1e-308), 0.0)
        prod = max(prod, float(pr.max()))
        priced = w & ~(np.abs(li) * nii <= rz * loc)
        if priced.any():
            slack_pr = max(slack_pr, float((np.abs(ri_)[priced] / si[priced]).max()))
    # bounds: pinned = z != 0 or x exactly on a bound
    on_lo = np.isfinite(lo) & (x == lo)
    on_up = np.isfinite(up) & (x == up)
    pinned = (z != 0) | on_lo | on_up
    at = np.where(z > 0, lo, np.where(z < 0, up, np.where(on_lo, lo, up)))
    bdist = np.where(pinned & np.isfinite(at), np.abs(x - at), 0.0)
    bnum = (bdist / sb) * np.abs(z)
    if n:
        prod = max(prod, float(np.where(bnum == 0, 0.0, bnum / np.maximum(t, 1e-308)).max()))
        bpriced = pinned & ~(np.abs(z) <= rz * t)
        if bpriced.any():
            slack_pr = max(slack_pr, float((bdist[bpriced] / sb[bpriced]).max()))
    # free-block stationarity beyond rounding over S_walk (the data half's own reading)
    free = ~pinned
    dh_stat = float((beyond[free]).max() / S_walk) if free.any() else 0.0
    out['slack_priced'] = slack_pr
    out['dh_rows'] = out['p_rel']
    out['dh_product'] = prod
    out['dh_stat'] = dh_stat
    # THE BOUND RE-PRICE (free in the walk): z on every pinned column recomputed AT THE EXPORTED x,
    # z_i = r0_i; then stationarity on the free columns and signs of the re-priced z.
    zr = np.where(pinned | (tra > 0.5), r0, 0.0)
    res_r = r0 - zr
    m_r = m_i - np.abs(z) + np.abs(zr)
    beyond_r = np.maximum(0.0, np.abs(res_r) - c_i * U * m_r)
    t_r = np.maximum.reduce([np.abs(q.g), np.abs(hx), np.abs(atl), np.abs(zr)]) if n else np.zeros(0)
    out['stat_data_rz'] = float(beyond_r.max() / S_data) if n else 0.0
    out['stat_walk_rz'] = float(np.abs(res_r).max() / S_walk) if n else 0.0
    out['stat_comp_rz'] = float((beyond_r / np.maximum(1.0, t_r)).max()) if n else 0.0
    out['stat_op_rz'] = float((beyond_r / np.maximum(1.0, m_r)).max()) if n else 0.0
    wz = np.where(fixed_, 0.0, np.where(side_lo, np.maximum(0.0, -zr), np.maximum(0.0, zr)))
    wz = np.where(np.isfinite(wz), wz, 0.0)
    sdr = max(float(wrong_li.max()) if mi else 0.0, float(wz.max()) if n else 0.0)
    out['sign_data_rz'] = sdr / S_data
    scr = float((wrong_li / np.maximum(1.0, loc_i)).max()) if mi else 0.0
    if n:
        scr = max(scr, float((wz / np.maximum(1.0, t_r)).max()))
    out['sign_comp_rz'] = scr
    # complementarity after the re-price: rows as before, bounds at their own side's distance
    dist_r = np.where(side_lo, np.where(np.isfinite(dlo_), dlo_, 0.0), np.where(np.isfinite(dup_), dup_, 0.0))
    gap_r = (float(np.maximum(li, 0.0) @ slack_i) if mi else 0.0) + float(np.abs(zr) @ np.maximum(dist_r, 0.0))
    out['gap_rel_rz'] = gap_r / max(1.0, abs(f))
    out['dh_holds'] = int(out['p_rel'] <= 10 * FEAS and prod <= 100 * FEAS and dh_stat <= 10 * OPT
                          and slack_pr <= 100 * FEAS)
    # second order (nonconvex only, dense, n <= 1500): lambda_min of H on the null space of the
    # STRONGLY active constraints (multiplier above 1e-8 of its local scale) -- a sufficient
    # condition on the critical cone -- and the count of weakly active ones (active, multiplier
    # below that), which is where a working-face inertia read and the critical cone part.
    out['so2_strong'] = ''
    out['n_weak'] = ''
    if getattr(q, '_nonconvex', False) and n <= 1500:
        act_i = (slack_i / si <= 1e-6) if mi else np.zeros(0, dtype=bool)
        strong_i = act_i & (np.abs(li) * nii > 1e-8 * np.maximum(1.0, loc_i)) if mi else act_i
        alo = np.isfinite(lo) & ((x - lo) <= 1e-6 * sb)
        aup = np.isfinite(up) & ((up - x) <= 1e-6 * sb)
        act_b = alo | aup
        strong_b = act_b & (np.abs(z) > 1e-8 * np.maximum(1.0, t))
        out['n_weak'] = int((act_i & ~strong_i).sum() + (act_b & ~strong_b).sum())
        rows = []
        if me:
            rows.append(q.Ae.toarray())
        if mi and strong_i.any():
            rows.append(q.Ai[np.flatnonzero(strong_i)].toarray())
        ib = np.flatnonzero(strong_b)
        if len(ib):
            E = np.zeros((len(ib), n))
            E[np.arange(len(ib)), ib] = 1.0
            rows.append(E)
        Hd = q.H.toarray()
        if rows:
            A = np.vstack(rows)
            _, sv, vt = np.linalg.svd(A, full_matrices=True)
            rk = int((sv > 1e-10 * max(1.0, sv[0] if len(sv) else 1.0)).sum())
            Z = vt[rk:].T
        else:
            Z = np.eye(n)
        out['so2_strong'] = float(np.linalg.eigvalsh(Z.T @ Hd @ Z).min()) if Z.shape[1] else float('inf')
        out['h_norm'] = float(np.max(np.abs(Hd))) if n else 0.0
    out['lam_inf'] = float(max(np.abs(le).max() if me else 0.0, np.abs(li).max() if mi else 0.0, np.abs(z).max() if n else 0.0))
    out['x_inf'] = xi
    return out


COLS_J = ['id', 'label', 'problem', 'kind', 'major', 'n', 'me', 'mi', 'cls', 'truth', 'arm', 'status', 'class',
          'reason', 'class_1e-8', 'primal_rel', 'stat_given', 'stat_best', 'stat_xonly', 'gap_rel', 'so2_min',
          'given_stat_raw', 'gate_row_gray']
COLS_M = ['S_data', 'S_walk', 'stat_data', 'stat_data_raw', 'stat_walk', 'stat_comp', 'stat_op', 'p_rel', 'p_eq_rel',
          'p_ineq_rel', 'p_box_rel', 'p_rel_beyond', 'p_abs', 'h_l1', 'h_floor', 'sign_data', 'sign_comp', 'f',
          'gap_abs', 'gap_rel', 'gap_rel2', 'slack_priced', 'dh_rows', 'dh_product', 'dh_stat', 'dh_holds',
          'stat_data_rz', 'stat_walk_rz', 'stat_comp_rz', 'stat_op_rz', 'sign_data_rz', 'sign_comp_rz',
          'gap_rel_rz', 'so2_strong', 'n_weak', 'h_norm', 'lam_inf', 'x_inf']


def work(item):
    """(the output row, whether its reading raised)"""
    root, rundir, row = item  # all a worker needs: it shares no global that main() set
    failed = False
    try:
        q = qpio.load_dump(os.path.join(root, row['id']))
        q._nonconvex = row.get('cls', '') != 'convex'
        r = qpio.load_result(os.path.join(rundir, 'runs', row['id'], row['arm'] + '.res'))
        m = evaluate(q, r)
    except Exception as e:  # a row, never a crash
        failed = True
        m = {c: '' for c in COLS_M}
        m['dh_holds'] = 'ERR ' + type(e).__name__ + ' ' + str(e)[:60]
    return [os.path.basename(rundir.rstrip('/'))] + [row.get(c, '') for c in COLS_J] + [m.get(c, '') for c in COLS_M], failed


def main():
    root = sys.argv[1]
    outp = sys.argv[2]
    items = []
    for (rundir, _), judged in zip(_PAIRS, _JUDGED):
        for row in csv.DictReader(judged, delimiter='\t'):
            if row['status'] == 'optimal':
                items.append((root, rundir, row))
    with open(outp, 'w') as f:
        w = csv.writer(f, delimiter='\t', lineterminator='\n')
        w.writerow(['run'] + COLS_J + COLS_M)
        with mp.Pool(int(os.environ.get('BOX_LANE_JOBS', '4'))) as pool:
            errors = 0
            for row, failed in pool.imap(work, items, chunksize=4):
                w.writerow(row)
                errors += failed
    if errors:
        sys.exit(f'cert_eval.py: {errors} of {len(items)} rows ended in an error (dh_holds in {outp})')


if __name__ == '__main__':
    main()

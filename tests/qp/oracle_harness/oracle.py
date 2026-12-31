#!/usr/bin/env python3
"""The oracle: independent solvers give one QP's truth (README.md, "Oracle").

Comparators are external tools, called through their Python packages; none is linked into hven
or vendored. Per QP (the effective QP: trust region folded into the box):
  convexity  lambda_min(H) (dense eigvalsh up to n = 4000, else Lanczos); convex iff
             lambda_min >= -1e-10 max(1, |lambda_max|); `unknown` if the estimate fails.
  feasibility of the linear constraints, two LPs: HiGHS (simplex) and Clarabel (zero objective).
  optimum    convex: IPOPT (cyipopt), Clarabel, HiGHS QP; nonconvex: IPOPT only (a LOCAL solution).
Truth (truth.status / truth.obj / truth.source):
  infeasible  both LPs infeasible;            feasible: both LPs feasible; else UNKNOWN.
  convex, feasible: `optimal` when two or more QP oracles report optimal with objectives within
    AGREE_REL of each other (truth.obj = the smallest; source `agree:<names>`), or exactly one does,
    no other contradicts it, and its point passes the KKT reading at KKT_VERIFY (source
    `kkt:<name>`); `unbounded` when Clarabel and HiGHS both report it; otherwise UNKNOWN.
  nonconvex, feasible: `local` from IPOPT when its point passes the KKT reading at KKT_VERIFY;
    otherwise UNKNOWN. A local truth is never used to call a hven answer false by objective.
Writes OUT.json and OUT.npz (each oracle's x).
usage: oracle.py DUMP OUT_PREFIX"""
import json
import math
import sys
import time
import os

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

import reserved_names

if __name__ == '__main__':  # before the packages are needed
    reserved_names.refuse([sys.argv[1]], 'DUMP')

import numpy as np
import scipy.sparse as sp

import kkt
import qpio

AGREE_REL = 1e-7
KKT_VERIFY = 1e-8
TIME_CAP = float(os.environ.get('QPH_ORACLE_TIME', '120'))
HIGHS_QP_CAP = 20.0  # HiGHS' QP solver stalls on some degenerate elastic QPs; a time-out is 'failed'


def convexity(q):
    if q.n == 0:
        return 'convex', 0.0, 0.0
    try:
        if q.n <= 4000:
            ev = np.linalg.eigvalsh(q.H.toarray())
            lmin, lmax = float(ev[0]), float(ev[-1])
        else:
            from scipy.sparse.linalg import eigsh
            lmax = float(eigsh(q.H, k=1, which='LA', return_eigenvectors=False, maxiter=20000, tol=1e-8)[0])
            lmin = float(eigsh(q.H, k=1, which='SA', return_eigenvectors=False, maxiter=20000, tol=1e-8)[0])
    except Exception:
        return 'unknown', None, None
    cls = 'convex' if lmin >= -1e-10 * max(1.0, abs(lmax)) else 'nonconvex'
    return cls, lmin, lmax


def rows_of(q):
    A = sp.vstack([q.Ae, q.Ai]).tocsr() if (q.me + q.mi) else sp.csr_matrix((0, q.n))
    rl = np.concatenate([q.be, np.full(q.mi, -np.inf)])
    ru = np.concatenate([q.be, q.bi])
    return A, rl, ru


def highs_solve(q, with_hessian, time_cap=TIME_CAP):
    import highspy
    h = highspy.Highs()
    h.setOptionValue('output_flag', False)
    h.setOptionValue('time_limit', time_cap)
    h.setOptionValue('primal_feasibility_tolerance', 1e-9)
    h.setOptionValue('dual_feasibility_tolerance', 1e-9)
    inf = highspy.kHighsInf
    A, rl, ru = rows_of(q)
    lp = highspy.HighsLp()
    lp.num_col_ = q.n
    lp.num_row_ = A.shape[0]
    lp.col_cost_ = q.g.copy() if with_hessian else np.zeros(q.n)
    lp.col_lower_ = np.where(np.isfinite(q.lo), q.lo, -inf)
    lp.col_upper_ = np.where(np.isfinite(q.up), q.up, inf)
    lp.row_lower_ = np.where(np.isfinite(rl), rl, -inf)
    lp.row_upper_ = np.where(np.isfinite(ru), ru, inf)
    Ac = A.tocsc()
    lp.a_matrix_.format_ = highspy.MatrixFormat.kColwise
    lp.a_matrix_.start_ = Ac.indptr
    lp.a_matrix_.index_ = Ac.indices
    lp.a_matrix_.value_ = Ac.data
    lp.a_matrix_.num_col_ = q.n
    lp.a_matrix_.num_row_ = A.shape[0]
    model = highspy.HighsModel()
    model.lp_ = lp
    if with_hessian:
        L = sp.tril(q.H).tocsc()
        hs = highspy.HighsHessian()
        hs.dim_ = q.n
        hs.format_ = highspy.HessianFormat.kTriangular
        hs.start_ = L.indptr
        hs.index_ = L.indices
        hs.value_ = L.data
        model.hessian_ = hs
    t0 = time.time()
    st = h.passModel(model)
    if st == highspy.HighsStatus.kError:
        return {'status': 'failed', 'msg': 'passModel error', 'time': 0.0}, None
    h.run()
    ms = h.getModelStatus()
    name = h.modelStatusToString(ms)
    out = {'raw': name, 'time': time.time() - t0}
    x = None
    if ms == highspy.HighsModelStatus.kOptimal:
        sol = h.getSolution()
        x = np.array(sol.col_value)
        if with_hessian and sol.dual_valid:
            # HiGHS: c + Qx - A'y - z = 0 -> hven's (+A'lambda, -z): lambda = -y, z = col_dual
            y = -np.array(sol.row_dual)
            out['_mult'] = (y, np.array(sol.col_dual))
        out['status'] = 'optimal'
        out['obj'] = qpio.objective(q, x) if with_hessian else 0.0
    elif ms == highspy.HighsModelStatus.kInfeasible:
        out['status'] = 'infeasible'
    elif ms == highspy.HighsModelStatus.kUnbounded:
        out['status'] = 'unbounded'
    else:
        out['status'] = 'failed'
    return out, x


def clarabel_solve(q, with_hessian, time_cap=TIME_CAP):
    import clarabel
    n = q.n
    blocks, b, cones = [], [], []
    if q.me:
        blocks.append(q.Ae)
        b.append(q.be)
        cones.append(clarabel.ZeroConeT(q.me))
    nn = 0
    if q.mi:
        blocks.append(q.Ai)
        b.append(q.bi)
        nn += q.mi
    iu = np.flatnonzero(np.isfinite(q.up))
    il = np.flatnonzero(np.isfinite(q.lo))
    if len(iu):
        blocks.append(sp.csr_matrix((np.ones(len(iu)), (np.arange(len(iu)), iu)), shape=(len(iu), n)))
        b.append(q.up[iu])
        nn += len(iu)
    if len(il):
        blocks.append(sp.csr_matrix((-np.ones(len(il)), (np.arange(len(il)), il)), shape=(len(il), n)))
        b.append(-q.lo[il])
        nn += len(il)
    if nn:
        cones.append(clarabel.NonnegativeConeT(nn))
    A = sp.vstack(blocks).tocsc() if blocks else sp.csc_matrix((0, n))
    bb = np.concatenate(b) if b else np.zeros(0)
    P = sp.triu(q.H).tocsc() if with_hessian else sp.csc_matrix((n, n))
    c = q.g.copy() if with_hessian else np.zeros(n)
    s = clarabel.DefaultSettings()
    s.verbose = False
    s.time_limit = time_cap
    s.max_iter = 500
    s.tol_gap_abs = 1e-10
    s.tol_gap_rel = 1e-10
    s.tol_feas = 1e-10
    s.tol_ktratio = 1e-8
    t0 = time.time()
    try:
        sol = clarabel.DefaultSolver(P, c, A, bb, cones, s).solve()
    except Exception as e:
        return {'status': 'failed', 'msg': str(e)[:200], 'time': time.time() - t0}, None
    name = str(sol.status)
    out = {'raw': name, 'time': time.time() - t0}
    x = None
    if name in ('Solved',):
        x = np.array(sol.x)
        if with_hessian:
            # Clarabel: Px + q + A'z = 0 over the rows [Ae; Ai; I_up; -I_lo] -> hven's multipliers
            zz = np.array(sol.z)
            zb = np.zeros(n)
            o = q.me + q.mi
            zb[iu] -= zz[o:o + len(iu)]
            zb[il] += zz[o + len(iu):o + len(iu) + len(il)]
            out['_mult'] = (zz[:q.me + q.mi], zb)
        out['status'] = 'optimal'
        out['obj'] = qpio.objective(q, x) if with_hessian else 0.0
    elif name in ('PrimalInfeasible',):
        out['status'] = 'infeasible'
    elif name in ('DualInfeasible',):
        out['status'] = 'unbounded'
    else:
        out['status'] = 'failed'
    return out, x


def ipopt_solve(q, time_cap=TIME_CAP):
    import cyipopt
    n = q.n
    A, rl, ru = rows_of(q)
    Ac = A.tocoo()
    Hl = sp.tril(q.H).tocoo()
    jr, jc, jv = Ac.row, Ac.col, Ac.data
    hr, hc, hv = Hl.row, Hl.col, Hl.data
    H = q.H
    g = q.g

    class P:
        def objective(self, x):
            return float(g @ x + 0.5 * x @ (H @ x))

        def gradient(self, x):
            return g + H @ x

        def constraints(self, x):
            return A @ x

        def jacobianstructure(self):
            return jr, jc

        def jacobian(self, x):
            return jv

        def hessianstructure(self):
            return hr, hc

        def hessian(self, x, lam, of):
            return of * hv

    big = 1e20
    lb = np.where(np.isfinite(q.lo), q.lo, -big)
    ub = np.where(np.isfinite(q.up), q.up, big)
    cl = np.where(np.isfinite(rl), rl, -big)
    cu = np.where(np.isfinite(ru), ru, big)
    nlp = cyipopt.Problem(n=n, m=A.shape[0], problem_obj=P(), lb=lb, ub=ub, cl=cl, cu=cu)
    for k, v in [('print_level', 0), ('sb', 'yes'), ('tol', 1e-10), ('max_iter', 3000),
                 ('max_cpu_time', time_cap), ('bound_relax_factor', 0.0), ('honor_original_bounds', 'yes'),
                 ('fixed_variable_treatment', 'make_constraint'), ('hessian_constant', 'yes'),
                 ('jac_c_constant', 'yes'), ('jac_d_constant', 'yes'), ('nlp_scaling_method', 'gradient-based')]:
        nlp.add_option(k, v)
    x0 = np.clip(q.x0, lb, ub)
    t0 = time.time()
    try:
        x, info = nlp.solve(x0)
    except Exception as e:
        return {'status': 'failed', 'msg': str(e)[:200], 'time': time.time() - t0}, None, None
    st = info['status']
    out = {'raw': int(st), 'msg': str(info['status_msg'])[:80], 'time': time.time() - t0}
    mult = None
    if st in (0, 1):
        out['status'] = 'optimal'
        out['obj'] = qpio.objective(q, np.asarray(x))
        mult = (np.asarray(info['mult_g']), np.asarray(info['mult_x_L']) - np.asarray(info['mult_x_U']))
    elif st == 2:
        out['status'] = 'infeasible'
    elif st == 4:
        out['status'] = 'unbounded'
    else:
        out['status'] = 'failed'
    return out, np.asarray(x), mult


def verify(q, x, mult=None):
    if mult is not None:
        mg, zb = mult
        r = kkt.kkt_point(q, x, mg[:q.me], mg[q.me:], zb, tight=KKT_VERIFY)
    else:
        r = kkt.kkt_point(q, x)
    return {'primal_rel': r['primal_rel'], 'stat_xonly': r['stat_xonly'],
            'pass': bool(r['primal_rel'] <= KKT_VERIFY and r['stat_xonly'] <= KKT_VERIFY),
            'pass_1e6': bool(r['primal_rel'] <= 1e-6 and r['stat_xonly'] <= 1e-6)}


def main():
    dump, outp = sys.argv[1], sys.argv[2]
    q = qpio.load_dump(dump)
    res = {'dump': dump, 'n': q.n, 'me': q.me, 'mi': q.mi, 'tr': q.tr if math.isfinite(q.tr) else None}
    cls, lmin, lmax = convexity(q)
    res.update(cls=cls, lam_min=lmin, lam_max=lmax)
    xs = {}
    if np.any(q.lo > q.up):
        res['feas'] = {'box': 'crossed'}
        res['feas_truth'] = 'infeasible'
    else:
        f1, _ = highs_solve(q, False)
        f2, _ = clarabel_solve(q, False)
        res['feas'] = {'highs': f1, 'clarabel': f2}
        ss = {f1['status'], f2['status']}
        res['feas_truth'] = ('feasible' if ss == {'optimal'} else 'infeasible' if ss == {'infeasible'}
                             else 'unknown')
    orc = {}
    mults = {}
    if res['feas_truth'] != 'infeasible':
        o, x, mult = ipopt_solve(q)
        orc['ipopt'] = o
        if x is not None and o['status'] == 'optimal':
            xs['ipopt'] = x
            mults['ipopt'] = mult
        if cls == 'convex':
            o, x = clarabel_solve(q, True)
            orc['clarabel'] = o
            if x is not None:
                xs['clarabel'] = x
            o, x = highs_solve(q, True, time_cap=HIGHS_QP_CAP)
            orc['highs'] = o
            if x is not None:
                xs['highs'] = x
        for k, x in xs.items():
            m = mults.get(k, orc[k].pop('_mult', None))
            orc[k]['verify'] = verify(q, x, m)
        for v in orc.values():
            v.pop('_mult', None)
    res['oracles'] = orc
    truth = {'status': 'unknown', 'obj': None, 'source': ''}
    if res['feas_truth'] == 'infeasible':
        truth = {'status': 'infeasible', 'obj': None, 'source': 'lp:highs+clarabel'}
    elif res['feas_truth'] == 'feasible':
        opt = {k: v for k, v in orc.items() if v.get('status') == 'optimal'}
        if cls == 'convex':
            names = sorted(opt)
            agree = []
            for a in names:
                grp = [b for b in names if abs(opt[a]['obj'] - opt[b]['obj']) <= AGREE_REL * max(1.0, abs(opt[a]['obj']), abs(opt[b]['obj']))]
                if len(grp) > len(agree):
                    agree = grp
            contradict = [k for k, v in orc.items() if v.get('status') in ('infeasible', 'unbounded')]
            if len(agree) >= 2:
                truth = {'status': 'optimal', 'obj': min(opt[k]['obj'] for k in agree), 'source': 'agree:' + '+'.join(agree)}
                if len(agree) < len(opt):
                    truth['dissent'] = sorted(set(opt) - set(agree))
            elif len(opt) == 1 and not contradict:
                k = names[0]
                if opt[k].get('verify', {}).get('pass'):
                    truth = {'status': 'optimal', 'obj': opt[k]['obj'], 'source': 'kkt:' + k}
            elif len(opt) == 0 and orc.get('clarabel', {}).get('status') == 'unbounded' and orc.get('highs', {}).get('status') == 'unbounded':
                truth = {'status': 'unbounded', 'obj': None, 'source': 'agree:clarabel+highs'}
            if truth['status'] == 'unknown' and len(opt) >= 2:
                # oracles disagree beyond AGREE_REL: a KKT-verified one is still a certificate (convex)
                ver = [k for k in names if opt[k].get('verify', {}).get('pass')]
                if ver:
                    best = min(ver, key=lambda k: opt[k]['obj'])
                    truth = {'status': 'optimal', 'obj': opt[best]['obj'], 'source': 'kkt:' + best,
                             'disagree': {k: opt[k]['obj'] for k in names}}
                else:
                    truth['disagree'] = {k: opt[k]['obj'] for k in names}
        elif 'ipopt' in opt and opt['ipopt'].get('verify', {}).get('pass'):
            truth = {'status': 'local', 'obj': opt['ipopt']['obj'], 'source': 'kkt:ipopt'}
    res['truth'] = truth
    with open(outp + '.json.tmp', 'w') as f:
        json.dump(res, f, indent=1, default=float)
    os.replace(outp + '.json.tmp', outp + '.json')
    if xs:
        np.savez_compressed(outp + '.npz', **xs)


if __name__ == '__main__':
    main()

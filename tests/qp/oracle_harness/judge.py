#!/usr/bin/env python3
"""The judge: classifies every (QP, arm) from the arm's returned point and the oracle's truth
(README.md, "Judge"). Every KKT quantity is recomputed here (kkt.py); nothing is read from the
solver's own verdict except its status.

Classes, for a status the arm returned:
  optimal  -> correct_optimal | FALSE_OPTIMAL (reasons: P primal past TOL_P, D no sign-respecting
              multiplier meets stationarity past TOL_D, F objective worse than an ESTABLISHED convex
              optimum past TOL_F relative to max(1, |f*|); F ALONE is not a false optimum but
              tolerance_band: the point is a KKT point within tolerance whose objective is still
              more than TOL_F off) | optimal_saddle (nonconvex: first-order point with negative
              curvature on the active face's null space)
  infeasible -> correct_infeasible | FALSE_INFEASIBLE (both LPs find the constraints feasible) |
              infeasible_unverified (feasibility truth unknown)
  anything else (iteration_limit, numerical_error, threw, the per-QP cap) -> honest_failure
Tolerances: TOL_P = TOL_D = TOL_F = 1e-6 (README: 1000x the walk's own feasibility/optimality
tolerances of 1e-9, so nothing flagged is a tolerance artifact of the solve; sensitivity columns
record the verdict at 1e-8 and 1e-4 too).

usage: judge.py CORPUSROOT RUNDIR ORACLEDIR LISTFILE OUT.tsv [MANIFEST...]
A QP whose judging raised is a `judge_error` row; with such rows the table is written whole and the exit
code is 4 (run_corpus.sh)."""
import csv
import multiprocessing as mp
import json
import math
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

import reserved_names

if __name__ == '__main__':  # before the packages are needed
    _IDS = reserved_names.read_ids(sys.argv[4])

import numpy as np

import kkt
import qpio

TOL = 1e-6
EXIT_UNJUDGED = 4  # run_corpus.sh tests for it
_CTX = None  # set in each worker by _set_ctx
SENS = (1e-8, 1e-4)
STATUS_NUM = {0: 'optimal', 1: 'iteration_limit', 2: 'infeasible', 3: 'numerical_error'}
WIT = ['witness_reads', 'witness_column_local_passes', 'witness_exact_passes', 'witness_floor_passes',
       'witness_component_only_k4', 'witness_component_only_k8', 'witness_component_only_k16',
       'witness_component_only_kinf', 'witness_rowless_refusals', 'witness_refusals', 'witness_size_skips',
       'witness_numerical_skips', 'witness_sign_refusals', 'witness_bound_sign_flips',
       'witness_data_half_refusals', 'witness_exit_data_half_refusals', 'witness_clean_passes',
       'witness_contract_errors', 'witness_scale_relative_stationarity_refusals',
       'witness_scale_relative_sign_refusals']
WIT_FLAG = ['witness_rowless_refusals', 'witness_refusals', 'witness_sign_refusals', 'witness_bound_sign_flips',
            'witness_data_half_refusals', 'witness_exit_data_half_refusals',
            'witness_component_only_k4', 'witness_component_only_k8', 'witness_component_only_k16',
            'witness_component_only_kinf']


def classify(status, rd, truth, cls, so2, tol):
    if status == 'optimal':
        reasons = []
        if rd['primal_rel'] > tol:
            reasons.append('P')
        if rd['stat_xonly'] > tol:
            reasons.append('D')
        if truth.get('status') == 'optimal' and rd.get('gap_rel') is not None and rd['gap_rel'] > tol:
            reasons.append('F')
        if reasons == ['F']:
            # TOLERANCE-BAND (walk-degenerate-faces note): x passes primal feasibility,
            # stationarity with sign-respecting multipliers on its active set (so multiplier signs
            # and complementarity too) within tol on the independent recomputation; only the
            # objective gap to the established optimum exceeds tol -- the stationarity residual
            # times the distance to the optimum. Reported on its own, not a false optimum.
            return 'tolerance_band', 'F'
        if reasons:
            return 'FALSE_OPTIMAL', ''.join(reasons)
        if cls != 'convex' and so2 is not None and so2[0] is not None and so2[0] < -1e-8 * max(1.0, so2[1]):
            return 'optimal_saddle', 'S'
        return 'correct_optimal', ''
    if status == 'infeasible':
        ft = truth.get('feas_truth')
        if ft == 'infeasible':
            return 'correct_infeasible', ''
        if ft == 'feasible':
            return 'FALSE_INFEASIBLE', ''
        return 'infeasible_unverified', ''
    return 'honest_failure', status


def _set_ctx(ctx):
    """The pool's initializer: a worker that was spawned has none of the parent's globals."""
    global _CTX
    _CTX = ctx


def judge_one(i):
    try:
        return _judge_one(i)
    except Exception as e:  # a judge error is a row, never a crash of the pass
        _, _, _, _, cols = _CTX
        row = {c: '' for c in cols}
        row.update(id=i, arm='*', status='judge_error', reason=type(e).__name__ + ': ' + str(e)[:80])
        row['class'] = 'judge_error'
        return [[row[c] for c in cols]]


def _judge_one(i):
    root, rundir, odir, manifest, cols = _CTX
    res = []
    dump = os.path.join(root, i)
    try:
        o = json.load(open(os.path.join(odir, i) + '.json'))
    except Exception:
        o = {'truth': {'status': 'unknown'}, 'feas_truth': 'unknown', 'cls': 'unknown'}
    truth = dict(o.get('truth', {}))
    truth['feas_truth'] = o.get('feas_truth', 'unknown')
    cls = o.get('cls', 'unknown')
    rdir = os.path.join(rundir, i)
    if not os.path.isdir(rdir):
        return res
    q = None
    xs_oracle = {}
    try:
        with np.load(os.path.join(odir, i) + '.npz') as z:
            xs_oracle = {k: z[k] for k in z.files
                         if o.get('oracles', {}).get(k, {}).get('status') == 'optimal'}
    except Exception:
        pass
    mrow = manifest.get(i)
    label, prob, kind, major = (mrow[1], mrow[2], mrow[6], mrow[4]) if mrow else ('', '', '', '')
    rc = open(os.path.join(rdir, 'rc')).read().split()[0] if os.path.exists(os.path.join(rdir, 'rc')) else '?'
    arms = sorted(f[:-4] for f in os.listdir(rdir) if f.endswith('.res'))
    want = os.environ.get('QPH_ARMS')
    if want:
        listed = want.split(',')
        for a in listed:
            if a not in arms:
                arms.append(a)  # missing result: the per-QP cap hit before this arm
    for arm in arms:
        path = os.path.join(rdir, arm + '.res')
        if q is None:
            q = qpio.load_dump(dump)
        row = {c: '' for c in cols}
        row.update(id=i, label=label, problem=prob, kind=kind, major=major, n=q.n, me=q.me, mi=q.mi, cls=cls,
                   lam_min=o.get('lam_min'), feas_truth=truth['feas_truth'], truth=truth.get('status'),
                   truth_src=truth.get('source', ''), truth_obj=truth.get('obj'),
                   incell=STATUS_NUM.get(q.incell_status, 'external' if q.external else '?'), arm=arm)
        if not os.path.exists(path):
            rca = os.path.join(rdir, 'rc_' + arm)
            arc = open(rca).read().split()[0] if os.path.exists(rca) else rc
            row.update(status='cap' if arc == '124' else 'missing', **{'class': 'honest_failure'},
                       reason='cap' if arc == '124' else 'missing')
            res.append([row[c] for c in cols])
            continue
        r = qpio.load_result(path)
        st = r.get('status', 'other')
        row['status'] = st
        k = r['k']
        row['wall'] = r.get('wall', '')
        row['minors'] = k.get('minors', '')
        row['facts'] = k.get('facts', '')
        row['iters'] = k.get('ipqp_iters', k.get('ssn_iters', ''))
        for g in ('gate_holds', 'gate_kind', 'gate_bound_worst', 'gate_signs_hold', 'gate_row_gray'):
            row[g] = k.get(g, '')
        for c in WIT:
            row[c] = k.get(c, '')
        row['witness_flag'] = int(any(k.get(c, 0) > 0 for c in WIT_FLAG)) if 'witness_reads' in k and k['witness_reads'] > 0 else ''
        so2 = None
        if st != 'threw' and 'x' in r and len(r['x']) == q.n and np.all(np.isfinite(r['x'])):
            x = r['x']
            rd = kkt.kkt_point(q, x, r.get('lambda_e'), r.get('lambda_i'), r.get('z'), tight=SENS[0],
                              want_best=(st == 'optimal'))  # stage 2 decides only an optimal claim
            f = qpio.objective(q, x)
            rd['gap_rel'] = None
            rd['gap_raw'] = None
            if truth.get('obj') is not None:
                rd['gap_raw'] = (f - truth['obj']) / max(1.0, abs(truth['obj']))
                rd['gap_rel'] = rd['gap_raw']
                # FEASIBILITY-ADJUSTED GAP (README): an oracle point that undercuts x only by violating
                # constraints within its own tolerance does not refute x. Each optimal oracle's
                # objective is charged the value of its violations at x's best multipliers; the gap is
                # read against the cheapest charged oracle.
                if '_mult' in rd and xs_oracle:
                    fo = min(qpio.objective(q, xo) + kkt.violation_price(q, xo, rd['_mult'])
                             for xo in xs_oracle.values())
                    rd['gap_rel'] = (f - fo) / max(1.0, abs(truth['obj']))
            if st == 'optimal' and cls != 'convex':
                try:
                    so2 = kkt.second_order(q, x)
                except (np.linalg.LinAlgError, ValueError):
                    so2 = None
            row.update(primal_rel=rd['primal_rel'], primal_abs=rd['primal_abs'], stat_given=rd['stat_given'],
                       stat_best=rd['stat_best'], stat_xonly=rd['stat_xonly'], obj=f,
                       gap_rel=rd['gap_rel'] if rd['gap_rel'] is not None else '',
                       gap_raw=rd['gap_raw'] if rd['gap_raw'] is not None else '',
                       so2_min=so2[0] if so2 and so2[0] is not None else '',
                       given_sign=rd.get('given_sign', ''), given_compl=rd.get('given_compl', ''),
                       given_compl_obj=(rd['given_compl_obj'] / max(1.0, abs(truth['obj'])) if truth.get('obj') is not None and 'given_compl_obj' in rd else rd.get('given_compl_obj', '')),
                       given_stat_raw=rd.get('given_stat_raw', ''), given_lambda_inf=rd.get('given_lambda_inf', ''),
                       best_lambda_inf=rd.get('best_lambda_inf', ''))
        else:
            rd = {'primal_rel': math.inf, 'stat_xonly': math.inf}
        c, why = classify(st, rd, truth, cls, so2, TOL)
        row['class'], row['reason'] = c, why
        row['class_1e-8'] = '/'.join(classify(st, rd, truth, cls, so2, SENS[0])).rstrip('/')
        row['class_1e-4'] = '/'.join(classify(st, rd, truth, cls, so2, SENS[1])).rstrip('/')
        res.append([row[c2] for c2 in cols])
    return res


def main():
    root, rundir, odir, _, outp = sys.argv[1:6]
    manifest = {}
    for mf in sys.argv[6:]:
        for row in csv.reader(open(mf), delimiter='\t'):
            manifest[row[0]] = row
    cols = ['id', 'label', 'problem', 'kind', 'major', 'n', 'me', 'mi', 'cls', 'lam_min', 'feas_truth', 'truth',
            'truth_src', 'truth_obj', 'incell', 'arm', 'status', 'class', 'reason', 'class_1e-8', 'class_1e-4',
            'primal_rel', 'primal_abs', 'stat_given', 'stat_best', 'stat_xonly', 'obj', 'gap_rel', 'gap_raw', 'so2_min',
            'given_sign', 'given_compl', 'given_compl_obj', 'given_stat_raw', 'given_lambda_inf', 'best_lambda_inf',
            'gate_holds', 'gate_kind', 'gate_bound_worst', 'gate_signs_hold', 'gate_row_gray',
            'minors', 'facts', 'iters', 'wall', 'witness_flag'] + WIT
    out = open(outp + '.tmp', 'w')
    w = csv.writer(out, delimiter='\t', lineterminator='\n')
    w.writerow(cols)
    nproc = int(os.environ.get('BOX_LANE_JOBS', '4'))
    errors = 0
    with mp.Pool(nproc, initializer=_set_ctx, initargs=((root, rundir, odir, manifest, cols),)) as pool:
        for rows in pool.imap(judge_one, _IDS, chunksize=1):
            for row in rows:
                w.writerow(row)
                errors += row[cols.index('status')] == 'judge_error'
            out.flush()
    out.close()
    os.replace(outp + '.tmp', outp)
    if errors:
        print(f'judge.py: {errors} QPs ended in judge_error', file=sys.stderr)
        sys.exit(EXIT_UNJUDGED)


if __name__ == '__main__':
    main()

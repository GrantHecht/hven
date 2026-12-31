#!/usr/bin/env python3
"""Trade-off curves for candidate terminal tests over cert_eval.py's output (pooled, compact).
usage: cert_curves.py EVAL.tsv > curves.md"""
import csv
import math
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

import reserved_names

rows = list(csv.DictReader(reserved_names.read_lines(sys.argv[1]), delimiter='\t'))

import numpy as np


def f(r, c):
    try:
        return float(r.get(c, ''))
    except ValueError:
        return math.nan


def mx(*vals):
    out = 0.0
    for v in vals:
        if math.isnan(v):
            return math.inf
        out = max(out, v)
    return out


TAUS = [1e-12, 1e-11, 1e-10, 3e-10, 1e-9, 3e-9, 1e-8, 3e-8, 1e-7, 3e-7, 1e-6, 1e-5]
P = lambda r: f(r, 'p_rel_beyond')
TESTS = [
    ('P', 'primal, every row and bound, past rounding, / walk row scale', P),
    ('Sd', 'stationarity (export) / data scale max(1,|g|,|Hx|)', lambda r: f(r, 'stat_data')),
    ('Sw', 'stationarity (export) / walk scale (with multiplier terms)', lambda r: f(r, 'stat_walk')),
    ('Sc', 'stationarity (export) componentwise / max(1, largest term)', lambda r: f(r, 'stat_comp')),
    ('So', 'stationarity (export) componentwise / max(1, sum of terms)', lambda r: f(r, 'stat_op')),
    ('Sd*', 'stationarity after bound re-price / data scale', lambda r: f(r, 'stat_data_rz')),
    ('Sw*', 'stationarity after bound re-price / walk scale', lambda r: f(r, 'stat_walk_rz')),
    ('Sc*', 'stationarity after bound re-price, componentwise / max(1, largest term)', lambda r: f(r, 'stat_comp_rz')),
    ('So*', 'stationarity after bound re-price, componentwise / max(1, sum of terms)', lambda r: f(r, 'stat_op_rz')),
    ('D*', 'wrong-signed multiplier after re-price / data scale', lambda r: f(r, 'sign_data_rz')),
    ('Dc*', 'wrong-signed multiplier after re-price / local scale', lambda r: f(r, 'sign_comp_rz')),
    ('C*', 'complementarity gap after re-price / max(1,|f|)', lambda r: f(r, 'gap_rel_rz')),
    ('ALL-d', 'P, Sd*, D*, C* all at tau', lambda r: mx(P(r), f(r, 'stat_data_rz'), f(r, 'sign_data_rz'), f(r, 'gap_rel_rz'))),
    ('ALL-w', 'P, Sw*, D*, C* all at tau', lambda r: mx(P(r), f(r, 'stat_walk_rz'), f(r, 'sign_data_rz'), f(r, 'gap_rel_rz'))),
    ('ALL-c', 'P, Sc*, Dc*, C* all at tau', lambda r: mx(P(r), f(r, 'stat_comp_rz'), f(r, 'sign_comp_rz'), f(r, 'gap_rel_rz'))),
    ('ALL-o', 'P, So*, Dc*, C* all at tau', lambda r: mx(P(r), f(r, 'stat_op_rz'), f(r, 'sign_comp_rz'), f(r, 'gap_rel_rz'))),
]


def grp(r):
    return {'default': 'Ad', 'sqp-qn': 'Aq', 'mm': 'B'}[r['label']]


def cell(sel, fn, tau):
    k = sum(1 for r in sel if not (fn(r) <= tau))
    return k


cls = lambda c, arm: [r for r in rows if r['class'] == c and r['arm'] == arm]
print('# Candidate terminal tests over every optimal claim of the base2 passes\n')
print('Rows: tau. Columns: refusals at tau (reading > tau). FO = FALSE_OPTIMAL caught; band = '
      'tolerance_band caught; sad = optimal_saddle caught; CO = correct_optimal REFUSED (the cost); '
      'CO-fix = of those, x passes the judge\'s best-multiplier stationarity at max(tau, 1e-9) and '
      'primal at tau (a multiplier re-solve could recover the certificate). base / on arms; '
      'A default + A sqp-qn + MM pooled, per-corpus split in brackets for CO.\n')
for key, desc, fn in TESTS:
    print(f'## {key}: {desc}\n')
    print('| tau | FO base | FO on | band base | band on | sad base | sad on | CO base [Ad/Aq/B] | CO on [Ad/Aq/B] | CO-fix base | CO-fix on |')
    print('|---|---|---|---|---|---|---|---|---|---|---|')
    for tau in TAUS:
        out = [f'{tau:.0e}']
        for c in ('FALSE_OPTIMAL', 'tolerance_band', 'optimal_saddle'):
            for arm in ('base', 'on'):
                sel = cls(c, arm)
                out.append(f'{cell(sel, fn, tau)}/{len(sel)}')
        for arm in ('base', 'on'):
            sel = cls('correct_optimal', arm)
            ref = [r for r in sel if not (fn(r) <= tau)]
            split = '/'.join(str(sum(1 for r in ref if grp(r) == g)) for g in ('Ad', 'Aq', 'B'))
            out.append(f'{len(ref)}/{len(sel)} [{split}]')
        for arm in ('base', 'on'):
            sel = cls('correct_optimal', arm)
            ref = [r for r in sel if not (fn(r) <= tau)]
            fix = sum(1 for r in ref if f(r, 'stat_best') <= max(tau, 1e-9) and P(r) <= tau)
            out.append(f'{fix}')
        print('| ' + ' | '.join(out) + ' |')
    print()

print('## Existing data half (certificate_data_half_holds at feas = opt = 1e-9; working set approximated)\n')
print('| arm | FO | band | saddle | CO refused |')
print('|---|---|---|---|---|')
for arm in ('base', 'on'):
    o = [arm]
    for c in ('FALSE_OPTIMAL', 'tolerance_band', 'optimal_saddle', 'correct_optimal'):
        sel = cls(c, arm)
        o.append(f"{sum(1 for r in sel if r['dh_holds'] != '1')}/{len(sel)}")
    print('| ' + ' | '.join(o) + ' |')
print()

print('## Every non-correct optimum: readings\n')
cols = ['label', 'arm', 'problem', 'kind', 'major', 'cls', 'class', 'reason', 'p_rel_beyond', 'h_l1', 'stat_data',
        'stat_walk', 'stat_data_rz', 'stat_comp_rz', 'stat_op_rz', 'sign_data_rz', 'gap_rel_rz', 'stat_best',
        'so2_min', 'so2_strong', 'n_weak', 'lam_inf']
print('| ' + ' | '.join(cols) + ' |')
print('|' + '---|' * len(cols))
for r in sorted(rows, key=lambda r: (r['class'], r['label'], r['problem'], r['id'], r['arm'])):
    if r['class'] == 'correct_optimal':
        continue
    o = []
    for c in cols:
        v = r.get(c, '')
        try:
            v = f'{float(v):.1e}' if c != 'major' else v
        except ValueError:
            pass
        o.append(str(v))
    print('| ' + ' | '.join(o) + ' |')
print()

print('## Correct optima: distribution of each reading (both arms, all corpora)\n')
reads = ['p_rel_beyond', 'stat_data', 'stat_walk', 'stat_data_rz', 'stat_walk_rz', 'stat_comp_rz', 'stat_op_rz',
         'sign_data_rz', 'sign_comp_rz', 'gap_rel_rz', 'stat_best']
print('| reading | n | p50 | p90 | p99 | p99.9 | max |')
print('|---|---|---|---|---|---|---|')
corr = [r for r in rows if r['class'] == 'correct_optimal']
for c in reads:
    v = np.array([f(r, c) for r in corr])
    v = v[~np.isnan(v)]
    q = np.quantile(v, [0.5, 0.9, 0.99, 0.999])
    print(f'| {c} | {len(v)} | ' + ' | '.join(f'{x:.1e}' for x in q) + f' | {v.max():.1e} |')
print()

print('## Nonconvex optimal claims: second order (dense, n <= 1500)\n')
nc = [r for r in rows if r['cls'] != 'convex' and r.get('so2_strong', '') != '']
for arm in ('base', 'on'):
    sel = [r for r in nc if r['arm'] == arm]
    for c in ('correct_optimal', 'optimal_saddle', 'FALSE_OPTIMAL'):
        s2 = [r for r in sel if r['class'] == c]
        weak = sum(1 for r in s2 if f(r, 'n_weak') > 0)
        neg_strong = sum(1 for r in s2 if f(r, 'so2_strong') < -1e-8 * max(1.0, f(r, 'h_norm')))
        print(f'- {arm} {c}: {len(s2)} read; {weak} with a weakly active constraint; '
              f'{neg_strong} not PD on the strongly-active null space (sufficient test fails)')

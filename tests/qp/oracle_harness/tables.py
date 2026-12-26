#!/usr/bin/env python3
"""Tables from judge.py output (README.md, "Reading the table").

usage: tables.py JUDGED.tsv [JUDGED.tsv ...]  -> markdown on stdout:
  1. per (corpus = label, arm): counts of every class (+ the 1e-8 / 1e-4 sensitivity of the
     FALSE_OPTIMAL count);
  2. every FALSE_OPTIMAL and FALSE_INFEASIBLE row (id, kind, cls, reason, magnitudes);
  3. the base arm's false optima by SIGNATURE: what the walk's own terminal certificate gate read on
     the exported point (gate_*), what the exported multipliers show (given_*), and the witness
     arm's reading of the same QP;
  4. what each arm changes against base, QP by QP (class transitions);
  5. oracle agreement (from the judged rows' truth columns).
"""
import collections
import csv
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

import reserved_names

CLASSES = ['correct_optimal', 'FALSE_OPTIMAL', 'tolerance_band', 'optimal_saddle', 'correct_infeasible', 'FALSE_INFEASIBLE',
           'infeasible_unverified', 'honest_failure']
TOL = 1e-6
ARM_ORDER = ['base', 'wit', 'ipqp', 'ssn']


def f(x):
    try:
        return float(x)
    except (TypeError, ValueError):
        return None


def g(x):
    v = f(x)
    return '' if v is None else f'{v:.1e}'


def signature(r):
    """The base arm's false optimum, by which certificate measure let it through."""
    P = 'P' in r['reason']
    D = 'D' in r['reason']
    sign = f(r['given_sign']) or 0.0
    comp = f(r['given_compl']) or 0.0
    gstat = f(r['given_stat_raw'])
    tags = []
    if P:
        if r['gate_holds'] not in ('1', '1.0'):
            tags.append('primal-past-tol(gate refuses the export)')
        elif r['gate_row_gray'] in ('1', '1.0'):
            tags.append('primal-past-tol(row contract read GRAY, past 1x, certified anyway)')
        else:
            tags.append('primal-past-tol(inside the structural/footprint allowance)')
    if D:
        if gstat is not None and gstat > TOL:
            tags.append('exported-multipliers-not-stationary(no data half)')
        if sign > TOL:
            tags.append('exported-sign-wrong-past-tol')
        if comp > TOL:
            tags.append('exported-complementarity-past-tol')
        if (gstat is None or gstat <= TOL) and sign <= TOL and comp <= TOL:
            tags.append('exported-KKT-holds-on-face-but-not-at-x(active-set/tolerance)')
    if 'F' in r['reason'] and not (P or D):
        cobj = f(r.get('given_compl_obj')) or 0.0
        gap = f(r['gap_rel']) or 0.0
        if cobj >= 0.5 * gap:
            tags.append('objective-only: a positive multiplier on a row/bound off by ABSOLUTE slack (complementarity at row scale)')
        else:
            tags.append('objective-only(KKT within tol, gap not explained by the export)')
    return '; '.join(tags)


def main():
    rows = []
    for lines in [reserved_names.read_lines(p) for p in sys.argv[1:]]:
        rows += list(csv.DictReader(lines, delimiter='\t'))
    by = collections.defaultdict(collections.Counter)
    sens = collections.defaultdict(lambda: [0, 0])
    for r in rows:
        key = (r['label'], r['arm'])
        by[key][r['class']] += 1
        by[key]['total'] += 1
        if r['class_1e-8'].startswith('FALSE_OPTIMAL'):
            sens[key][0] += 1
        if r['class_1e-4'].startswith('FALSE_OPTIMAL'):
            sens[key][1] += 1
        if r['class'] == 'honest_failure' and r['truth'] in ('optimal', 'local'):
            by[key]['fail_solvable'] += 1
    labels = sorted({k[0] for k in by})
    arms = [a for a in ARM_ORDER if any(k[1] == a for k in by)] + sorted({k[1] for k in by} - set(ARM_ORDER))
    print('## 1. Base rates (counts per class)\n')
    # A QP that was not judged has one row, under the arm `*`: a column of this table only.
    counted = CLASSES + ['judge_error']
    print('| corpus | arm | QPs | ' + ' | '.join(counted) + ' | FALSE_OPT @1e-8 | FALSE_OPT @1e-4 | failures on solvable QPs |')
    print('|' + '---|' * (len(counted) + 6))
    for l in labels:
        for a in arms:
            c = by.get((l, a))
            if not c:
                continue
            print(f'| {l} | {a} | {c["total"]} | ' + ' | '.join(str(c[k]) for k in counted) +
                  f' | {sens[(l, a)][0]} | {sens[(l, a)][1]} | {c["fail_solvable"]} |')
    print('\n### 1b. Base arm by subproblem kind\n')
    kinds = collections.defaultdict(collections.Counter)
    for r in rows:
        if r['arm'] == 'base':
            kinds[(r['label'], r['kind'])][r['class']] += 1
    print('| corpus | kind | ' + ' | '.join(CLASSES) + ' |')
    print('|' + '---|' * (len(CLASSES) + 2))
    for (l, k), c in sorted(kinds.items()):
        print(f'| {l} | {k} | ' + ' | '.join(str(c[x]) for x in CLASSES) + ' |')
    print('\n## 2. Every FALSE_OPTIMAL / FALSE_INFEASIBLE / tolerance_band (reason band:F)\n')
    print('| corpus | arm | id | kind | cls | truth | reason | primal_rel | stat_xonly | gap_rel | given_sign | given_stat | gate | witness |')
    print('|' + '---|' * 14)
    for r in sorted(rows, key=lambda r: (r['label'], ARM_ORDER.index(r['arm']) if r['arm'] in ARM_ORDER else 99, r['id'])):
        if r['class'] in ('FALSE_OPTIMAL', 'FALSE_INFEASIBLE', 'tolerance_band'):
            gate = f"h{r['gate_holds'][:1]} s{r['gate_signs_hold'][:1]} b{g(r['gate_bound_worst'])}" if r['gate_holds'] != '' else ''
            print(f"| {r['label']} | {r['arm']} | {r['id'].split('/', 1)[-1]} | {r['kind']} | {r['cls']} | {r['truth']} |"
                  f" {r['class'] if r['class'] == 'FALSE_INFEASIBLE' else ('band:' if r['class'] == 'tolerance_band' else '') + r['reason']} | {g(r['primal_rel'])} |"
                  f" {g(r['stat_xonly'])} | {g(r['gap_rel'])} | {g(r['given_sign'])} | {g(r['given_stat_raw'])} | {gate} |"
                  f" {r['witness_flag']} |")
    # 3. signature of the base arm's false optima, with the witness arm's reading of the same QP
    wit = {r['id']: r for r in rows if r['arm'] == 'wit'}
    print('\n## 3. Base-arm false optima by signature\n')
    sig = collections.Counter()
    witc = collections.Counter()
    for r in rows:
        if r['arm'] == 'base' and r['class'] == 'FALSE_OPTIMAL':
            s = signature(r)
            sig[(r['label'], s)] += 1
            w = wit.get(r['id'])
            witc[(r['label'], s, w['witness_flag'] if w else 'n/a')] += 1
    print('| corpus | signature | count | witness flagged (1) / passed (0) |')
    print('|---|---|---|---|')
    for (l, s), n in sorted(sig.items()):
        wf = ', '.join(f'{k[2]}:{v}' for k, v in witc.items() if k[0] == l and k[1] == s)
        print(f'| {l} | {s} | {n} | {wf} |')
    # witness false alarms on correct optima
    print('\n| corpus | witness arm: correct_optimal flagged | FALSE_OPTIMAL flagged |')
    print('|---|---|---|')
    for l in labels:
        co = [r for r in rows if r['label'] == l and r['arm'] == 'wit' and r['class'] == 'correct_optimal']
        fo = [r for r in rows if r['label'] == l and r['arm'] == 'wit' and r['class'] == 'FALSE_OPTIMAL']
        print(f"| {l} | {sum(1 for r in co if r['witness_flag'] == '1')} / {len(co)} |"
              f" {sum(1 for r in fo if r['witness_flag'] == '1')} / {len(fo)} |")
    # 4. arm transitions against base
    print('\n## 4. Arm vs base, QP by QP (class transitions; unchanged omitted)\n')
    base = {(r['label'], r['id']): r['class'] for r in rows if r['arm'] == 'base'}
    tr = collections.defaultdict(collections.Counter)
    for r in rows:
        if r['arm'] == 'base':
            continue
        b = base.get((r['label'], r['id']))
        if b is not None and b != r['class']:
            tr[(r['label'], r['arm'])][(b, r['class'])] += 1
    print('| corpus | arm | transitions (base -> arm: count) |')
    print('|---|---|---|')
    for (l, a), c in sorted(tr.items()):
        print(f"| {l} | {a} | " + '; '.join(f'{x}->{y}: {n}' for (x, y), n in sorted(c.items())) + ' |')
    # 5. oracle agreement
    print('\n## 5. Truth / oracle agreement (one row per QP)\n')
    seen = {}
    for r in rows:
        if r['arm'] == 'base':
            seen[(r['label'], r['id'])] = r
    oc = collections.defaultdict(collections.Counter)
    for (l, i), r in seen.items():
        src = r['truth_src'].split(':')[0] if r['truth_src'] else ''
        oc[l][(r['cls'], r['truth'], src)] += 1
    print('| corpus | convexity | truth | source | QPs |')
    print('|---|---|---|---|---|')
    for l in labels:
        for (c, t, s), n in sorted(oc[l].items()):
            print(f'| {l} | {c} | {t} | {s} | {n} |')


if __name__ == '__main__':
    main()

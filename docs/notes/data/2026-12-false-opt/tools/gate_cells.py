#!/usr/bin/env python3
"""Every cell whose TOP-LEVEL solve fired the column gate on base (trace `sqp.solve.end` depth 0: columns_active),
with base/branch: fired, col_spread, status, iterations, objective, shared caller-unit stationarity.
usage: gate_cells.py BASEDIR BRANCHDIR [BASEDIR2 BRANCHDIR2 ...]"""
import sys, os, json
def end(tr):
    if not os.path.exists(tr): return None
    last = None
    for l in open(tr):
        if '"solve.end"' in l and '"depth":0' in l:
            try:
                j = json.loads(l)
            except Exception:
                continue
            if j.get('eng') == 'sqp': last = j
    return last
def blk(j):
    if j is None: return (None, None)
    s = json.dumps(j)
    import re
    a = re.search(r'"columns_active": (true|false)', s); sp = re.search(r'"col_spread": ([0-9.e+-]+)', s)
    return (a.group(1) if a else None, float(sp.group(1)) if sp else None)
def rd(p):
    return dict(l.rstrip('\n').split('=', 1) for l in open(p) if '=' in l) if os.path.exists(p) else {}
args = sys.argv[1:]; n = 0
print('| cell | problem | base fired / spread | branch fired / spread | base status/iters/f/caller-stat | branch status/iters/f/caller-stat |')
print('|---|---|---|---|---|---|')
for B, X in zip(args[::2], args[1::2]):
    for t in sorted(os.listdir(B)):
        if not os.path.isdir(f'{B}/{t}'): continue
        for fn in sorted(os.listdir(f'{B}/{t}')):
            if not fn.endswith('.trace'): continue
            p = fn[:-6]
            ba, bs = blk(end(f'{B}/{t}/{fn}')); xa, xs = blk(end(f'{X}/{t}/{fn}'))
            if ba != 'true': continue
            n += 1
            b = rd(f'{B}/{t}/{p}.out'); x = rd(f'{X}/{t}/{p}.out')
            g = lambda r: f"{r.get('status')}/{r.get('iterations')}/{r.get('objective')}/{r.get('kkt_stationarity')}"
            tag = t.replace('_x0_perturb_rel_3.552713678800501e-15_x0_perturb_seed_', ' s').replace('ens_member_', '')
            print(f'| {tag} | {p} | {ba} / {bs:.3g} | {xa} / {xs if xs is None else f"{xs:.3g}"} | {g(b)} | {g(x)} |')
print(f'\nbase-fired cells: {n}')

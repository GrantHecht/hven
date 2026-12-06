#!/usr/bin/env python3
"""guard_table.py LEGDIR [REFCELL]: per cell, the guard's verdicts at every scaled-converged iterate
(dbg dump, `guard` events): refusals, and at the accepted point the measure, the worst component
(index, caller residual, caller summands), ||lambda||inf, and -- when REFCELL (a cell dir name) is
given -- max_j |x_j - xref_j| / max(1, |xref_j|) against REFCELL's accepted point."""
import json, os, sys
D = sys.argv[1]; ref = sys.argv[2] if len(sys.argv) > 2 else None
def acc_point(c):
    p = os.path.join(D, c, 'SAWPATH.dump')
    if not os.path.exists(p): return None, []
    ev = [json.loads(l) for l in open(p) if '"guard"' in l]
    a = [e for e in ev if e['acc']]
    return (a[-1] if a else None), ev
xr = None
if ref:
    a, _ = acc_point(ref); xr = a['x'] if a else None
print('| cell | refused | accepted at major | measure | worst j | r_j caller | S_j caller | lambda_inf | x dev vs ref |')
print('|---|---|---|---|---|---|---|---|---|')
for c in sorted(os.listdir(D)):
    if not os.path.isdir(os.path.join(D, c)): continue
    a, ev = acc_point(c)
    nref = sum(1 for e in ev if not e['acc'])
    if a is None:
        print(f'| {c[:60]} | {nref} | none | | | | | | |'); continue
    w = a['worst'][0]
    dev = ''
    if xr and a['x']:
        dev = '%.2g' % max(abs(x - y) / max(1.0, abs(y)) for x, y in zip(a['x'], xr))
    print(f"| {c[:60]} | {nref} | {a['iter']} | {a['measure']:.3g} | {w[0]} | {w[2]:.3g} | {w[3]:.3g} | {a.get('laminf', float('nan')):.3g} | {dev} |")

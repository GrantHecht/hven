#!/usr/bin/env python3
"""(b) separation data: for every cell of the given prun.py dirs whose run ended `optimal`, the scratch dump's
last top-level `conv` line (the point the scaled test passed at): caller-unit stationarity absolute and in three
relative forms. usage: sep_table.py DIR..."""
import sys, os, json, math
def out(p):
    d = {}
    for l in open(p):
        if '=' in l:
            k, v = l.rstrip('\n').split('=', 1); d[k] = v
    return d
rows = []
for D in sys.argv[1:]:
    for t in sorted(os.listdir(D)):
        for f in sorted(os.listdir(os.path.join(D, t))):
            if not f.endswith('.dump'):
                continue
            p = f[:-5]; o = out(os.path.join(D, t, p + '.out'))
            if o.get('status') != 'optimal':
                continue
            conv = [json.loads(l) for l in open(os.path.join(D, t, f)) if '"conv"' in l]
            conv = [c for c in conv if c['restoration'] == 0]
            if not conv:
                continue
            c = conv[-1]
            a = c['caller_stat']
            rows.append((c['colscaled'], a, a / max(1.0, c['lam_inf']), a / c['s_d'], a / max(1.0, c['gradf_inf']), p, t[:50], o.get('iterations')))
sc = [r for r in rows if r[0]]
un = [r for r in rows if not r[0]]
print(f'optimal cells with a top-level conv record: {len(rows)}; column-scaled {len(sc)}; unscaled {len(un)}')
if un:
    print(f'unscaled: max caller-unit stationarity {max(r[1] for r in un):.3g} (= the tested measure; <= optimality_tol by construction)')
print('\n| problem | cell | iters | abs caller stat | / max(1,|lam|inf) | / s_d (IPOPT, s_max 100) | / max(1,|grad f|inf) |')
print('|---|---|---|---|---|---|---|')
for r in sorted(sc, key=lambda r: (r[5], r[6])):
    print(f'| {r[5]} | {r[6]} | {r[7]} | {r[1]:.3g} | {r[2]:.3g} | {r[3]:.3g} | {r[4]:.3g} |')

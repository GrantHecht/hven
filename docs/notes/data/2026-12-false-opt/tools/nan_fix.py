#!/usr/bin/env python3
"""(c): rows whose shared stationarity/complementarity were NaN on base and are measured on the branch: the new values
against optimality_tol (1e-6), with the sweep magnitude. usage: nan_fix.py BASEDIR BRANCHDIR"""
import sys, os, math
def rd(p):
    return dict(l.rstrip('\n').split('=', 1) for l in open(p) if '=' in l) if os.path.exists(p) else {}
def f(v):
    try: return float(v)
    except: return float('nan')
B, X = sys.argv[1:3]; n = 0; bad = []
for t in sorted(os.listdir(X)):
    if not os.path.isdir(f'{X}/{t}'): continue
    for fn in sorted(os.listdir(f'{X}/{t}')):
        if not fn.endswith('.out'): continue
        b = rd(f'{B}/{t}/{fn}'); x = rd(f'{X}/{t}/{fn}')
        if b.get('status') in ('optimal', 'acceptable') and math.isnan(f(b.get('kkt_stationarity'))):
            n += 1
            s, c = f(x.get('kkt_stationarity')), f(x.get('kkt_complementarity'))
            line = f"{t[:60]} {fn[:-4]} {x.get('status')} stat {s:.3g} comp {c:.3g} own {f(x.get('side.sqp_stationarity')):.3g} swept {x.get('side.ssn.ssn_sign_swept')} max {f(x.get('side.ssn.ssn_sign_sweep_max')):.3g}"
            print(line)
            if not (s <= 1e-6 and c <= 1e-6): bad.append(line)
print(f'# NaN-on-base optimal rows: {n}; above 1e-6 at the exported duals: {len(bad)}')
for l in bad: print('ABOVE', l)

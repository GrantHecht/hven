#!/usr/bin/env python3
"""(a) variant comparison over the targeted cells: per variant, the 36 false-optimal rows, the 12 other fired
hs033/HS33 rows, SAWPATH, the NaN problems, and the unfired hs033/HS33 rows. usage: variant_summary.py V0DIR VDIR..."""
import sys, os, collections
def out(p):
    d = {}
    if os.path.exists(p):
        for l in open(p):
            if '=' in l:
                k, v = l.rstrip('\n').split('=', 1); d[k] = v
    return d
v0 = sys.argv[1]
cells = sorted((t, f[:-4]) for t in os.listdir(v0) for f in os.listdir(os.path.join(v0, t)) if f.endswith('.out'))
def cls(t, p):
    b = out(f'{v0}/{t}/{p}.out')
    if p in ('hs033', 'HS33'):
        if b.get('status') == 'optimal' and b.get('iterations') == '0': return 'A false-optimal (36)'
        return 'B other hs033/HS33'
    if p == 'SAWPATH': return 'C SAWPATH'
    return 'D NaN problems'
def honest(o):
    try: return o.get('status') == 'optimal' and float(o.get('kkt_stationarity', 'nan')) <= 1e-6
    except: return False
for V in sys.argv[1:]:
    agg = collections.defaultdict(collections.Counter)
    for t, p in cells:
        o = out(f'{V}/{t}/{p}.out')
        c = cls(t, p)
        st = o.get('status', 'MISSING')
        if st == 'optimal':
            st = 'optimal(caller-stat<=1e-6)' if honest(o) else 'optimal(caller-stat>1e-6 or NaN)'
        agg[c][st] += 1
    print(f'## {V}')
    for c in sorted(agg):
        print(f'  {c}: ' + ', '.join(f'{k} {v}' for k, v in sorted(agg[c].items())))

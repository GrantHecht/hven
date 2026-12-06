#!/usr/bin/env python3
"""tally.py LEGDIR: per cell status, majors, objective, kkt_stationarity (caller-unit at the returned point),
refusals; grouped by config x perturbation. 'false-optimal@0' = optimal with 0 majors and caller stat > 1e-3."""
import sys, os, collections
D = sys.argv[1]; rows = []
for t in sorted(os.listdir(D)):
    p = os.path.join(D, t)
    if not os.path.isdir(p): continue
    for f in sorted(os.listdir(p)):
        if not f.endswith('.out'): continue
        r = {}
        for l in open(os.path.join(p, f)):
            if '=' in l:
                k, v = l.rstrip('\n').split('=', 1); r[k] = v
        st = r.get('status', 'NOROW'); it = r.get('iterations', '?')
        try: ks = float(r.get('kkt_stationarity', 'nan'))
        except: ks = float('nan')
        cls = st
        if st == 'optimal' and it == '0' and not ks <= 1e-3: cls = 'false-optimal@0'
        rows.append((t, f[:-4], cls, it, r.get('objective'), r.get('kkt_stationarity'), r.get('side.scaled_convergence_refusals'), r.get('side.column_scaling_active', r.get('side.columns_active', '?'))))
grp = collections.Counter()
for t, p, cls, *_ in rows:
    cfg = t.split('_ens')[0]; rel = t.split('perturb_rel_')[1].split('_')[0] if 'perturb_rel_' in t else 'm0'
    grp[(cfg, rel, cls)] += 1
for k in sorted(grp): print(f'{grp[k]:4d} {k[0]}_{k[1]} {k[2]}')
if len(sys.argv) > 2:
    for r in rows: print('\t'.join(str(x) for x in r))

#!/usr/bin/env python3
"""Base vs branch over prun.py leg dirs. A cell is BIT-IDENTICAL when every key of the branch .out that also exists
in the base .out has the same value (hven_pin_sha, wall_s and the side.timing_* wall-clock columns aside). Lists: status/iteration movers
(with objective, shared caller-unit stationarity `kkt_stationarity`, the engine's `side.sqp_stationarity`,
complementarity and refusals, before -> after), other-column changes (keys), and the NaN census of the shared
stationarity/complementarity on optimal/acceptable rows, base and branch.
usage: movers2.py BASEDIR BRANCHDIR"""
import sys, os, math
base, br = sys.argv[1], sys.argv[2]
IGN = {'hven_pin_sha', 'wall_s', 'side.timing_engine_seconds'}
def read(p):
    d = {}
    if not os.path.exists(p):
        return None
    for l in open(p):
        l = l.rstrip('\n')
        if '=' in l:
            k, v = l.split('=', 1); d[k] = v
    return d
def isnan(v):
    try: return math.isnan(float(v))
    except Exception: return True
ident = 0; total = 0; movers = []; other = []; missing = []
nan = {'base': 0, 'branch': 0}; opt = {'base': 0, 'branch': 0}
for t in sorted(os.listdir(br)):
    if not os.path.isdir(os.path.join(br, t)):
        continue
    for f in sorted(os.listdir(os.path.join(br, t))):
        if not f.endswith('.out'):
            continue
        p = f[:-4]; total += 1
        b = read(os.path.join(base, t, f)); x = read(os.path.join(br, t, f))
        if not b or not x or 'status' not in b or 'status' not in x:
            missing.append((t, p)); continue
        for name, r in (('base', b), ('branch', x)):
            if r['status'] in ('optimal', 'acceptable'):
                opt[name] += 1
                if isnan(r.get('kkt_stationarity')) or isnan(r.get('kkt_complementarity')):
                    nan[name] += 1
        diff = [k for k in x if k in b and k not in IGN and not k.startswith('side.timing_') and x[k] != b[k]]
        if not diff:
            ident += 1; continue
        if b['status'] != x['status'] or b.get('iterations') != x.get('iterations'):
            g = lambda r, k: r.get(k, '-')
            movers.append((t, p, f"{b['status']}->{x['status']}", f"{g(b,'iterations')}->{g(x,'iterations')}",
                           f"{g(b,'objective')}->{g(x,'objective')}",
                           f"{g(b,'kkt_stationarity')}->{g(x,'kkt_stationarity')}",
                           f"{g(b,'side.sqp_stationarity')}->{g(x,'side.sqp_stationarity')}",
                           f"{g(b,'kkt_complementarity')}->{g(x,'kkt_complementarity')}",
                           f"{g(b,'side.scaled_convergence_refusals')}->{g(x,'side.scaled_convergence_refusals')}"))
        else:
            other.append((t, p, diff))
print(f'cells {total}; bit-identical {ident}; status/iteration movers {len(movers)}; other-column changes {len(other)}; missing {len(missing)}')
print(f'optimal/acceptable rows with NaN shared stationarity or complementarity: base {nan["base"]} of {opt["base"]}, branch {nan["branch"]} of {opt["branch"]}')
print('\n## movers: cell problem | status | iterations | objective | kkt_stationarity (shared, caller units) | side.sqp_stationarity (engine record, caller units) | kkt_complementarity | scaled_convergence_refusals')
for m in movers:
    print(' | '.join(m))
print('\n## other-column changes (status and iterations equal): cell problem keys')
for t, p, d in other:
    print(t, p, d[:12], '...' if len(d) > 12 else '')
for t, p in missing:
    print('MISSING', t, p)

#!/usr/bin/env python3
"""Oracle agreement over a list of QPs (oracle.py outputs): the two feasibility LPs, the QP oracles'
statuses, and pairwise objective agreement at AGREE_REL and at 1e-5.
usage: oracle_agreement.py ORACLEDIR LISTFILE [LISTFILE...] -> markdown on stdout"""
import collections
import itertools
import json
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

import reserved_names

AGREE_REL = 1e-7


def main():
    odir = sys.argv[1]
    ids = []
    for lf in sys.argv[2:]:
        ids += reserved_names.read_ids(lf)
    c = collections.Counter()
    pair = collections.Counter()
    disagree = []
    for i in ids:
        p = os.path.join(odir, i) + '.json'
        if not os.path.exists(p):
            c['no oracle output (cap)'] += 1
            continue
        o = json.load(open(p))
        grp = i.split('/')[0] + '/' + i.split('/')[1]
        c[(grp, 'cls', o.get('cls'))] += 1
        f = o.get('feas', {})
        if 'highs' in f:
            c[(grp, 'feasibility LPs', f['highs']['status'] + '|' + f['clarabel']['status'])] += 1
        orc = o.get('oracles', {})
        c[(grp, 'oracle statuses', '|'.join(f"{k}:{v.get('status')}" for k, v in sorted(orc.items())))] += 1
        opt = {k: v['obj'] for k, v in orc.items() if v.get('status') == 'optimal'}
        for a, b in itertools.combinations(sorted(opt), 2):
            d = abs(opt[a] - opt[b]) / max(1.0, abs(opt[a]), abs(opt[b]))
            pair[(grp, a + '~' + b, 'agree@1e-7' if d <= AGREE_REL else 'agree@1e-5' if d <= 1e-5 else 'DISAGREE')] += 1
            if d > 1e-5:
                disagree.append((i, a, opt[a], b, opt[b]))
        c[(grp, 'truth', f"{o['truth']['status']}:{o['truth'].get('source', '').split(':')[0]}")] += 1
    print('| group | item | value | QPs |\n|---|---|---|---|')
    for k, n in sorted(c.items(), key=str):
        print(f'| {" | ".join(map(str, k)) if isinstance(k, tuple) else k + " | | "} | {n} |')
    print('\n| group | pair | agreement | QPs |\n|---|---|---|---|')
    for k, n in sorted(pair.items()):
        print(f'| {k[0]} | {k[1]} | {k[2]} | {n} |')
    print(f'\nPairs disagreeing beyond 1e-5 relative ({len(disagree)}):\n')
    for d in disagree[:80]:
        print(f'- {d[0]}: {d[1]} {d[2]:.10g} vs {d[3]} {d[4]:.10g}')


if __name__ == '__main__':
    main()

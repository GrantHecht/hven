#!/usr/bin/env python3
"""Column-rule scan over prun.py output: per cell, the base rule's spread/fired, the smallest row-relative
column size rho_min (columns with data), and the spread/fired under each candidate floor.
usage: scan_table.py DIR"""
import sys, os, json
D = sys.argv[1]
rows = []
for t in sorted(os.listdir(D)):
    for f in sorted(os.listdir(os.path.join(D, t))):
        if not f.endswith('.dump'):
            continue
        cr = None
        for l in open(os.path.join(D, t, f)):
            try:
                j = json.loads(l)
            except Exception:
                continue
            if j['ev'] == 'colrule':
                cr = j; break
        if cr is None:
            continue
        rho = cr['smallest_rho'][0][1] if cr['smallest_rho'] else None
        rows.append((t, f[:-5], cr, rho))
fired = [r for r in rows if r[2]['active']]
print(f'cells with a column-rule read: {len(rows)}; fired on base: {len(fired)}')
for t, p, cr, rho in fired:
    print(f'FIRED {p:10s} {t[:40]:40s} spread {cr["spread"]:.3g} rho_min {rho:.3g} floors {cr["floors"]}')
print('\n# smallest row-relative column size rho_min below 1e-6 (any cell), sorted')
for t, p, cr, rho in sorted([r for r in rows if r[3] is not None and r[3] < 1e-6], key=lambda r: r[3]):
    print(f'{rho:.3g} {p:10s} {t[:40]:40s} spread {cr["spread"]:.3g} fired {cr["active"]}')
print('\n# cells whose fired state or spread changes under a floor')
for t, p, cr, rho in rows:
    ch = {k: v for k, v in cr['floors'].items() if v[1] != cr['active'] or v[0] != cr['spread']}
    if ch:
        print(f'{p:10s} {t[:40]:40s} base [{cr["spread"]:.3g},{cr["active"]}] -> {ch}')

#!/usr/bin/env python3
"""pvar.py LANEBIN OUTDIR SPECFILE: co-run cells, each with its own env (spec lines: name<TAB>label<TAB>problem<TAB>K=V,K=V).
One process per physical core of the lane (BOX_LANE_PHYS), MKL_NUM_THREADS=1, 600 s deadline (CLAUDE.md s7)."""
import os, subprocess, sys, concurrent.futures as cf, queue
lane, out, spec = sys.argv[1:4]
A='/home/ghecht/hvb-data/tmp/stat-guard/arm2'
rows=[l.rstrip('\n').split('\t') for l in open(spec) if l.strip()]
phys=os.environ.get('BOX_LANE_PHYS','0 1 2 3').split(); q=queue.Queue(); [q.put(c) for c in phys]
def run(r):
    name,label,p,envs=r
    d=os.path.join(out,name); os.makedirs(d,exist_ok=True)
    env=dict(os.environ,MKL_NUM_THREADS='1',OMP_NUM_THREADS='1',TMPDIR=f'{A}/tmp',HVEN_SCRATCH_DUMP=f'{d}/{p}.dump')
    for kv in filter(None,envs.split(',')): k,v=kv.split('=',1); env[k]=v
    try: os.remove(f'{d}/{p}.dump')
    except FileNotFoundError: pass
    c=q.get()
    try:
        with open(f'{d}/{p}.out','w') as fo, open(f'{d}/{p}.err','w') as fe:
            rc=subprocess.run(['taskset','-c',c,'timeout','600',lane,'--lane','hven-sqp','--problem',p,'--options',label,'--trace',f'{d}/{p}.trace'],cwd=f'{A}/cell',env=env,stdout=fo,stderr=fe).returncode
        return f'{name} {label} {p} rc={rc}'
    finally: q.put(c)
print(f'# co-run {len(phys)} procs on {phys}, MKL_NUM_THREADS=1, {len(rows)} cells',flush=True)
with cf.ThreadPoolExecutor(len(phys)) as ex:
    for s in ex.map(run,rows): print(s,flush=True)
print('# done',flush=True)

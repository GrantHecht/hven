#!/usr/bin/env python3
"""Co-run sweep of hven_bench_cell cells: one process per physical core of the box lane
(BOX_LANE_PHYS, SMT siblings idle), MKL_NUM_THREADS=1 per process, 600 s per-cell budget.
Counters/statuses only; wall-clock from this run is informational (CLAUDE.md section 7).
usage: sweep.py LANEBIN OUTDIR LABELS(comma) PROBLEMFILE(one name per line, col 2 if tabbed) [SKIPFILE(label problem)]"""
import os, subprocess, sys, concurrent.futures as cf, queue, time
lane, out, labels, pfile = sys.argv[1], sys.argv[2], sys.argv[3].split(','), sys.argv[4]
probs = [l.split('\t')[1] if '\t' in l else l.strip() for l in open(pfile) if l.strip()]
phys = os.environ.get('BOX_LANE_PHYS', '0 1 2 3').split()
cores = queue.Queue()
for c in phys:
    cores.put(c)
cell = '/home/ghecht/hvb-data/tmp/stat-guard/arm2/cell'
env = dict(os.environ, MKL_NUM_THREADS='1', OMP_NUM_THREADS='1', TMPDIR='/home/ghecht/hvb-data/tmp/stat-guard/arm2/tmp')
os.makedirs(env['TMPDIR'], exist_ok=True)
def run(job):
    label, p = job
    d = os.path.join(out, label); os.makedirs(d, exist_ok=True)
    c = cores.get()
    try:
        t0 = time.time()
        with open(f'{d}/{p}.out', 'w') as fo, open(f'{d}/{p}.err', 'w') as fe:
            r = subprocess.run(['taskset', '-c', c, 'timeout', '600', lane, '--lane', 'hven-sqp', '--problem', p,
                                '--options', label, '--trace', f'{d}/{p}.trace'], cwd=cell, env=env, stdout=fo, stderr=fe)
        return f'{label} {p} rc={r.returncode} wall={time.time()-t0:.1f}'
    finally:
        cores.put(c)
skip = set()
if len(sys.argv) > 5:
    skip = {tuple(l.split()) for l in open(sys.argv[5]) if l.strip()}
jobs = [(l, p) for l in labels for p in probs if (l, p) not in skip]
print(f'# skipped (deadline-truncated in both v1 runs, not run here): {sorted(skip)}', flush=True)
print(f'# co-run: {len(phys)} processes pinned one per physical core {phys}, MKL_NUM_THREADS=1, {len(jobs)} cells', flush=True)
with cf.ThreadPoolExecutor(len(phys)) as ex:
    for s in ex.map(run, jobs):
        print(s, flush=True)
print('# done', flush=True)

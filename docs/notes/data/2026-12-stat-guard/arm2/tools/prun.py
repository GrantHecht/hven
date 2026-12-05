#!/usr/bin/env python3
"""Co-run cells (one process per physical core of the box lane, BOX_LANE_PHYS, SMT siblings idle,
MKL_NUM_THREADS=1, 600 s per-cell deadline, the lane's 300-iteration budget). Counters/statuses only;
wall-clock is informational (CLAUDE.md section 7).
usage: prun.py LANEBIN OUTDIR CELLFILE [ENV=VAL ...]
CELLFILE: one cell per line, '<label>\t<problem>'. Outputs OUTDIR/<tag(label)>/<problem>.{out,err,trace,dump}.
ENV=VAL pairs are exported to every cell (prototype switches); HVEN_SCRATCH_DUMP is set per cell."""
import os, subprocess, sys, concurrent.futures as cf, queue, time
lane, out, cfile = sys.argv[1], sys.argv[2], sys.argv[3]
extra = dict(kv.split('=', 1) for kv in sys.argv[4:])
D = '/home/ghecht/hvb-data/tmp/stat-guard/arm2'
cells = [tuple(l.rstrip('\n').split('\t')) for l in open(cfile) if l.strip()]
phys = os.environ.get('BOX_LANE_PHYS', '0 1 2 3').split()
cores = queue.Queue()
for c in phys:
    cores.put(c)
env0 = dict(os.environ, MKL_NUM_THREADS='1', OMP_NUM_THREADS='1', TMPDIR=f'{D}/tmp', **extra)
def tag(label):
    return label.replace('+', '_').replace('=', '_')[:120]
def run(job):
    label, p = job
    d = os.path.join(out, tag(label)); os.makedirs(d, exist_ok=True)
    for ext in ('dump',):
        try: os.remove(f'{d}/{p}.{ext}')
        except FileNotFoundError: pass
    env = dict(env0, HVEN_SCRATCH_DUMP=f'{d}/{p}.dump')
    c = cores.get()
    try:
        t0 = time.time()
        with open(f'{d}/{p}.out', 'w') as fo, open(f'{d}/{p}.err', 'w') as fe:
            r = subprocess.run(['taskset', '-c', c, 'timeout', '600', lane, '--lane', 'hven-sqp', '--problem', p,
                                '--options', label, '--trace', f'{d}/{p}.trace'], cwd=f'{D}/cell', env=env, stdout=fo, stderr=fe)
        return f'{label} {p} rc={r.returncode} wall={time.time()-t0:.1f}'
    finally:
        cores.put(c)
print(f'# co-run: {len(phys)} processes pinned one per physical core {phys}, MKL_NUM_THREADS=1, {len(cells)} cells, env {extra}', flush=True)
with cf.ThreadPoolExecutor(len(phys)) as ex:
    for s in ex.map(run, cells):
        print(s, flush=True)
print('# done', flush=True)

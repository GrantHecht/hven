#!/usr/bin/env python3
"""Corpus A: subproblem QPs dumped from real SQP solves (tests/qp/oracle_harness/README.md).

Runs hven_bench_cell cells (the driver patched by lane-dump.patch, so HVEN_QPH_DUMP_DIR turns the
library's own kAll QP dump on), co-run: one process pinned per physical core of the machine
(BOX_LANE_PHYS), MKL_NUM_THREADS=1, a per-cell deadline. After each cell it SAMPLES the cell's dumps
into the corpus and deletes the rest, so the disk peak is one cell's dumps per core.

Sampling, per cell (deterministic, in the dumps' solve order):
  - every walk solve that did NOT end optimal, up to NONOPT_CAP; beyond the cap the first and last
    NONOPT_CAP/3 and an evenly spaced NONOPT_CAP/3 of the rest;
  - optimal solves: all of them when there are at most OPT_ALL; otherwise the first, the last and
    evenly spaced ones to OPT_KEEP in total;
  - a QP larger than SIZE_CAP (n + me + mi) is not kept; it is counted in the manifest's skip log.
Kinds: depth 0 `main`, `soc`, `retry`, `fallback`, `rung<k>` -> `elastic`; depth 1 -> `rest-<kind>`.

usage: corpus_a.py LANEBIN STAGEDIR CORPUSDIR LABELS PROBLEMFILE [SKIPFILE]
writes CORPUSDIR/<label>/<problem>/<dump>, CORPUSDIR/manifest-<label>.tsv (one row per kept QP),
STAGEDIR/<label>/<problem>.{out,err,trace}, STAGEDIR/sample-<label>.tsv (per-cell counts)."""
import concurrent.futures as cf
import hashlib
import os
import queue
import re
import shutil
import subprocess
import sys
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

import reserved_names

NONOPT_CAP = 60
OPT_ALL = 40
OPT_KEEP = 24
SIZE_CAP = 20000
ID_PREFIX = os.environ.get('QPH_ID_PREFIX', 'A/')  # ids are relative to the qp-corpus root
DEADLINE = int(os.environ.get('QPH_DEADLINE', '600'))
NAME = re.compile(r'qp_p(\d+)_s(\d+)_(\d+)_d(\d+)_m(-?\d+)_([A-Za-z0-9_]+)\.txt$')


def kind_of(depth, site):
    k = 'elastic' if site.startswith('rung') else site
    return k if depth == 0 else 'rest-' + k


def head_info(path):
    dims = status = None
    with open(path) as f:
        for _ in range(12):
            line = f.readline()
            if line.startswith('dims '):
                dims = tuple(int(t) for t in line.split()[1:4])
            elif line.startswith('result '):
                m = re.search(r'status=(\d+)', line)
                status = int(m.group(1)) if m else None
                break
    return dims, status


def spaced(items, k):
    if len(items) <= k:
        return list(items)
    if k <= 2:
        return [items[0], items[-1]][:k]
    idx = {0, len(items) - 1}
    for j in range(1, k - 1):
        idx.add(round(j * (len(items) - 1) / (k - 1)))
    return [items[i] for i in sorted(idx)]


def select(dumps):
    """dumps: list of (seq, name, status, dims) in solve order -> kept names (list)."""
    nonopt = [d for d in dumps if d[2] != 0]
    opt = [d for d in dumps if d[2] == 0]
    if len(nonopt) > NONOPT_CAP:
        t = NONOPT_CAP // 3
        mid = nonopt[t:-t]
        nonopt = nonopt[:t] + spaced(mid, NONOPT_CAP - 2 * t) + nonopt[-t:]
    if len(opt) > OPT_ALL:
        opt = spaced(opt, OPT_KEEP)
    return sorted(nonopt + opt)


def main():
    lane, stage, corpus, labels, pfile = sys.argv[1:6]
    labels = labels.split(',')
    probs = [l.split('\t')[1] if '\t' in l else l.strip() for l in reserved_names.read_lines(pfile) if l.strip()]
    skip = set()
    if len(sys.argv) > 6:
        skip = {tuple(l.split()) for l in open(sys.argv[6]) if l.strip()}
    phys = os.environ.get('BOX_LANE_PHYS', '0 1 2 3').split()
    cores = queue.Queue()
    for c in phys:
        cores.put(c)
    celldir = os.environ.get('QPH_CELLDIR', '/home/ghecht/hvb-data/tmp/qp-harness/cell')
    tmp = os.environ.get('TMPDIR', '/home/ghecht/hvb-data/tmp/qp-harness/tmp')
    env = dict(os.environ, MKL_NUM_THREADS='1', OMP_NUM_THREADS='1', TMPDIR=tmp)
    dumproot = os.path.join(stage, 'dumps')

    def run(job):
        label, p = job
        d = os.path.join(stage, label)
        os.makedirs(d, exist_ok=True)
        dd = os.path.join(dumproot, label, p)
        shutil.rmtree(dd, ignore_errors=True)
        os.makedirs(dd)
        c = cores.get()
        try:
            t0 = time.time()
            e = dict(env, HVEN_QPH_DUMP_DIR=dd)
            with open(f'{d}/{p}.out', 'w') as fo, open(f'{d}/{p}.err', 'w') as fe:
                r = subprocess.run(['taskset', '-c', c, 'timeout', str(DEADLINE), lane, '--lane', 'hven-sqp',
                                    '--problem', p, '--options', label, '--trace', f'{d}/{p}.trace'],
                                   cwd=celldir, env=e, stdout=fo, stderr=fe)
            wall = time.time() - t0
        finally:
            cores.put(c)
        dumps, skipped = [], 0
        for fn in os.listdir(dd):
            m = NAME.match(fn)
            if not m:
                continue
            dims, st = head_info(os.path.join(dd, fn))
            if dims is None or st is None:
                continue
            dumps.append((int(m.group(3)), fn, st, dims, int(m.group(4)), int(m.group(5)), m.group(6)))
        dumps.sort()
        small = [x for x in dumps if sum(x[3]) <= SIZE_CAP]
        skipped = len(dumps) - len(small)
        kept = select(small)
        rows = []
        if kept:
            od = os.path.join(corpus, label, p)
            os.makedirs(od, exist_ok=True)
            for seq, fn, st, dims, depth, major, site in kept:
                src = os.path.join(dd, fn)
                dst = os.path.join(od, fn)
                shutil.copyfile(src, dst)
                h = hashlib.sha256(open(dst, 'rb').read()).hexdigest()
                rows.append('\t'.join(map(str, [f'{ID_PREFIX}{label}/{p}/{fn}', label, p, depth, major, site,
                                                kind_of(depth, site), seq, st, *dims,
                                                os.path.getsize(dst), h])))
        nopt = sum(1 for x in dumps if x[2] == 0)
        summ = '\t'.join(map(str, [label, p, r.returncode, f'{wall:.1f}', len(dumps), nopt,
                                   len(dumps) - nopt, skipped, len(kept)]))
        shutil.rmtree(dd, ignore_errors=True)
        return label, rows, summ

    jobs = [(l, p) for l in labels for p in probs if (l, p) not in skip]
    print(f'# corpus A: {len(jobs)} cells, co-run {len(phys)} processes pinned {phys}, MKL_NUM_THREADS=1, '
          f'deadline {DEADLINE}s; caps NONOPT={NONOPT_CAP} OPT_ALL={OPT_ALL} OPT_KEEP={OPT_KEEP} SIZE={SIZE_CAP}',
          flush=True)
    os.makedirs(corpus, exist_ok=True)
    os.makedirs(stage, exist_ok=True)
    mans = {l: open(os.path.join(corpus, f'manifest-{l}.tsv'), 'a') for l in labels}
    sums = {l: open(os.path.join(stage, f'sample-{l}.tsv'), 'a') for l in labels}
    with cf.ThreadPoolExecutor(len(phys)) as ex:
        for label, rows, summ in ex.map(run, jobs):
            for row in rows:
                mans[label].write(row + '\n')
            mans[label].flush()
            sums[label].write(summ + '\n')
            sums[label].flush()
            print(summ, flush=True)
    print('# done', flush=True)


if __name__ == '__main__':
    main()

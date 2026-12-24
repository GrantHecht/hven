#!/usr/bin/env python3
"""Runs the replay or the oracle over a list of dumps, co-run: one process pinned per physical
core of the machine (BOX_LANE_PHYS), MKL_NUM_THREADS=1, a per-QP wall cap (`timeout`). Counters
and statuses only; wall-clock from such a run is informational (CLAUDE.md section 7).

usage: run_pool.py replay LISTFILE CORPUSROOT RUNDIR ARMS [CAP_S]
       run_pool.py oracle LISTFILE CORPUSROOT ORACLEDIR [CAP_S]
LISTFILE: one dump id per line (its path relative to CORPUSROOT). Output per dump:
  replay: RUNDIR/<id>/<arm>.res (+ RUNDIR/<id>/rc: the process's exit code; 124 = the cap)
  oracle: ORACLEDIR/<id>.json/.npz (+ .rc)
A dump whose outputs already exist is skipped (re-runnable)."""
import concurrent.futures as cf
import os
import queue
import subprocess
import sys
import time

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)

import reserved_names

REPLAY = os.environ.get('QPH_REPLAY', '/home/ghecht/hvb-data/tmp/qp-harness/bin/hven_qp_oracle_replay')
PY = os.environ.get('QPH_PYTHON', '/home/ghecht/hvb-data/tmp/qp-harness/env/bin/python')


def main():
    mode, listfile, root, out = sys.argv[1:5]
    ids = reserved_names.read_ids(listfile)
    if mode == 'replay':
        arms = sys.argv[5]
        cap = int(sys.argv[6]) if len(sys.argv) > 6 else 600
    else:
        cap = int(sys.argv[5]) if len(sys.argv) > 5 else 600
    phys = os.environ.get('BOX_LANE_PHYS', '0 1 2 3').split()
    cores = queue.Queue()
    for c in phys:
        cores.put(c)
    env = dict(os.environ, MKL_NUM_THREADS='1', OMP_NUM_THREADS='1', OPENBLAS_NUM_THREADS='1')

    def run(i):
        dump = os.path.join(root, i)
        if mode == 'replay' and os.environ.get('QPH_PER_ARM') == '1':
            # per-arm mode: one process and one cap per arm, so a slow arm cannot starve the arms
            # after it; an arm with a result or an rc_<arm> file is skipped
            od = os.path.join(out, i)
            os.makedirs(od, exist_ok=True)
            msgs = []
            for a in arms.split(','):
                if os.path.exists(os.path.join(od, a + '.res')) or os.path.exists(os.path.join(od, 'rc_' + a)):
                    continue
                c = cores.get()
                try:
                    t0 = time.time()
                    r = subprocess.run(['taskset', '-c', c, 'timeout', str(cap), REPLAY, dump, od, a], env=env,
                                       stdout=subprocess.DEVNULL, stderr=subprocess.PIPE)
                    wall = time.time() - t0
                finally:
                    cores.put(c)
                with open(os.path.join(od, 'rc_' + a), 'w') as f:
                    f.write(f'{r.returncode} {wall:.2f}\n')
                msgs.append(f'{a}:rc={r.returncode}:{wall:.0f}s')
            return f'{i} ' + ' '.join(msgs) if msgs else None
        if mode == 'replay':
            od = os.path.join(out, i)
            if os.path.exists(os.path.join(od, 'rc')):
                return None
            os.makedirs(od, exist_ok=True)
            cmd = [REPLAY, dump, od, arms]
            rcfile = os.path.join(od, 'rc')
        else:
            op = os.path.join(out, i)
            # an oracle that produced no truth file (it hit the cap, or failed) is retried once per
            # pass; QPH_NO_RETRY=1 skips it
            if os.path.exists(op + '.json') or (os.path.exists(op + '.rc') and os.environ.get('QPH_NO_RETRY') == '1'):
                return None
            os.makedirs(os.path.dirname(op), exist_ok=True)
            cmd = [PY, '-I', os.path.join(HERE, 'oracle.py'), dump, op]
            rcfile = op + '.rc'
        c = cores.get()
        try:
            t0 = time.time()
            r = subprocess.run(['taskset', '-c', c, 'timeout', str(cap)] + cmd, env=env,
                               stdout=subprocess.DEVNULL, stderr=subprocess.PIPE)
            wall = time.time() - t0
        finally:
            cores.put(c)
        with open(rcfile, 'w') as f:
            f.write(f'{r.returncode} {wall:.2f}\n')
            if r.returncode != 0:
                f.write(r.stderr.decode(errors='replace')[-2000:])
        return f'{i} rc={r.returncode} wall={wall:.1f}'

    print(f'# {mode}: {len(ids)} dumps, co-run {len(phys)} processes pinned {phys}, MKL_NUM_THREADS=1, cap {cap}s',
          flush=True)
    done = 0
    with cf.ThreadPoolExecutor(len(phys)) as ex:
        for s in ex.map(run, ids):
            done += 1
            if s and (' rc=0 ' not in s or done % 200 == 0):
                print(f'[{done}/{len(ids)}] {s}', flush=True)
    print('# done', flush=True)


if __name__ == '__main__':
    main()

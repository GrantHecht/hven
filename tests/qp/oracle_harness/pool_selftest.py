#!/usr/bin/env python3
"""Tests of judge.py and cert_eval.py with their pool workers started by `spawn`, the default on Windows
and macOS, where a worker has none of the globals the parent set. Three QPs made here are judged, then the
judged table is evaluated: one right optimum, one wrong point called optimal, one whose result file cannot
be read. Needs numpy and scipy; without them it ends with exit code 77 (skipped).

usage: pool_selftest.py"""
import csv
import os
import subprocess
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)

# The script runs as __main__, so that a spawned worker imports it as it would when called by hand.
SPAWN = ('import multiprocessing, runpy, sys; multiprocessing.set_start_method("spawn"); '
         'sys.argv = sys.argv[1:]; runpy.run_path(sys.argv[0], run_name="__main__")')


def call(script, *args):
    return subprocess.run([sys.executable, '-I', '-B', '-c', SPAWN, os.path.join(HERE, script), *args],
                          env=dict(os.environ, BOX_LANE_JOBS='2'), stdin=subprocess.DEVNULL, stdout=subprocess.PIPE,
                          stderr=subprocess.PIPE, universal_newlines=True, timeout=300)


failed = 0


def check(ok, what):
    global failed
    if not ok:
        failed += 1
        print('FAILED ' + what)


def table(path):
    if not os.path.exists(path):
        return {}
    with open(path) as f:
        return {r['id']: r for r in csv.DictReader(f, delimiter='\t')}


def result(x, le):
    return (f'QPRES 1\nstatus optimal\nx {len(x)}\n' + ''.join(f'{v!r}\n' for v in x) +
            f'lambda_e 1\n{le!r}\nlambda_i 1\n0.0\nz 2\n0.0\n0.0\n')


def main():
    try:
        import numpy as np
        import scipy.sparse as sp
    except ImportError as e:
        print(f'not run: {e}')
        return 77
    import qpio

    with tempfile.TemporaryDirectory(prefix='hven_pool_') as top:
        corpus, run, oracle = (os.path.join(top, d) for d in ('corpus', 'pass', 'oracle'))
        runs = os.path.join(run, 'runs')
        # min |x|^2 / 2  s.t.  x0 + x1 = 2, x0 <= 5: the optimum is (1, 1) with the multiplier -1.
        answers = {'T/right.txt': result([1.0, 1.0], -1.0), 'T/wrong.txt': result([3.0, 1.0], 0.0),
                   'T/unread.txt': 'status optimal\nx 2\nnot-a-number\n1.0\n'}
        os.makedirs(os.path.join(corpus, 'T'))
        os.makedirs(oracle)
        for i, text in answers.items():
            qpio.write_dump(os.path.join(corpus, i), sp.eye(2), np.zeros(2), sp.csr_matrix([[1.0, 1.0]]),
                            np.array([2.0]), sp.csr_matrix([[1.0, 0.0]]), np.array([5.0]), np.full(2, -10.0),
                            np.full(2, 10.0))
            os.makedirs(os.path.join(runs, i))
            with open(os.path.join(runs, i, 'base.res'), 'w') as f:
                f.write(text)
        listed, judged, evaluated = (os.path.join(top, n) for n in ('list.txt', 'judged.tsv', 'eval.tsv'))
        with open(listed, 'w') as f:
            f.write(''.join(i + '\n' for i in answers))

        r = call('judge.py', corpus, runs, oracle, listed, judged)
        got = table(judged)
        check(r.returncode == 0, f'judge.py ends with {r.returncode}: {r.stderr[-600:]}')
        check('judge.py: 1 QPs ended in judge_error' in r.stderr, f'judge.py does not count its error: {r.stderr[-300:]}')
        for i, want in (('T/right.txt', 'correct_optimal'), ('T/wrong.txt', 'FALSE_OPTIMAL'),
                        ('T/unread.txt', 'judge_error')):
            check(got.get(i, {}).get('class') == want, f'judge.py: {i} is {got.get(i, {}).get("class")!r}, not {want!r}')

        # The unread QP's row is a judge_error, not optimal: cert_eval.py leaves it out.
        r = call('cert_eval.py', corpus, evaluated, run + os.pathsep + judged)
        got = table(evaluated)
        check(r.returncode == 0, f'cert_eval.py ends with {r.returncode}: {r.stderr[-600:]}')
        check(sorted(got) == ['T/right.txt', 'T/wrong.txt'], f'cert_eval.py evaluates {sorted(got)}')
        right = got.get('T/right.txt', {})
        check(right.get('dh_holds') == '1' and right.get('p_rel') == '0.0', f'cert_eval.py: the right optimum reads '
              f'dh_holds={right.get("dh_holds")!r} p_rel={right.get("p_rel")!r}')

        # An evaluation that raises: the table is written whole, the count printed, the exit code 1.
        os.remove(os.path.join(runs, 'T/wrong.txt', 'base.res'))
        r = call('cert_eval.py', corpus, evaluated, run + os.pathsep + judged)
        got = table(evaluated)
        check(r.returncode == 1 and '1 of 2 rows ended in an error' in r.stderr,
              f'cert_eval.py with an unreadable row ends with {r.returncode}: {r.stderr[-300:]}')
        check(got.get('T/wrong.txt', {}).get('dh_holds', '').startswith('ERR FileNotFoundError'),
              'cert_eval.py: the unreadable row does not say ERR')
        check(got.get('T/right.txt', {}).get('dh_holds') == '1', 'cert_eval.py: the right optimum beside it is lost')

    print('FAILED' if failed else 'passed')
    return 1 if failed else 0


if __name__ == '__main__':
    sys.exit(main())

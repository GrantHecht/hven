#!/usr/bin/env python3
"""Tests of judge.py and cert_eval.py with their pool workers started by `spawn`, the default on Windows
and macOS, where a worker has none of the globals the parent set. Three QPs made here are judged, then the
judged table is evaluated: one right optimum, one wrong point called optimal, one whose result file cannot
be read. Then run_corpus.sh over made-up QPs, with a stand-in for the replay and the oracle's answers in
place: with one unreadable dump it writes tables.md and ends without RUN_OK; without it, RUN_OK. That part
needs bash, taskset and timeout, and says so where they are missing. Needs numpy and scipy; without them it ends with exit code 77 (skipped).

usage: pool_selftest.py"""
import csv
import os
import shutil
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


def corpus_pass(top, name, ids):
    """run_corpus.sh over `ids` of the corpus in `top`: (the finished process, the pass's folder)"""
    listed = os.path.join(top, name + '.txt')
    with open(listed, 'w') as f:
        f.write(''.join(i + '\n' for i in ids))
    env = dict(os.environ, HVB_DATA=top, QPH_CORPUS=os.path.join(top, 'corpus'), QPH_RUNS=os.path.join(top, 'passes'),
               QPH_PYTHON=sys.executable, QPH_REPLAY=os.path.join(top, 'replay'), BOX_LANE_JOBS='2',
               BOX_LANE_PHYS=' '.join(str(c) for c in sorted(os.sched_getaffinity(0))[:2]))
    env.pop('QPH_PER_ARM', None)
    r = subprocess.run(['bash', os.path.join(HERE, 'run_corpus.sh'), name, listed, 'base'], env=env,
                       stdin=subprocess.DEVNULL, stdout=subprocess.PIPE, stderr=subprocess.PIPE,
                       universal_newlines=True, timeout=300)
    return r, os.path.join(top, 'passes', name)


def first_table(out):
    """The rows of tables.md's first table, as dictionaries."""
    path = os.path.join(out, 'tables.md')
    if not os.path.exists(path):
        return []
    with open(path) as f:
        lines = f.read().split('\n')
    at = next(i for i, l in enumerate(lines) if l.startswith('| corpus | arm | QPs |'))
    cells = [[c.strip() for c in l.split('|')[1:-1]] for l in lines[at:lines.index('', at)]]
    return [dict(zip(cells[0], c)) for c in cells[2:]]


def test_run_corpus(write_qp):
    missing = [p for p in ('bash', 'taskset', 'timeout') if not shutil.which(p)]
    if os.name != 'posix' or missing:
        print(f'not run, run_corpus.sh: {"no " + ", ".join(missing) if missing else "not a POSIX system"}')
        return
    with tempfile.TemporaryDirectory(prefix='hven_pass_') as top:
        corpus = os.path.join(top, 'corpus')
        os.makedirs(os.path.join(corpus, 'T'))
        os.makedirs(os.path.join(corpus, 'oracle', 'T'))
        good = ['T/a.txt', 'T/b.txt']
        for i in good:
            write_qp(os.path.join(corpus, i))
        with open(os.path.join(corpus, 'T/unread.txt'), 'w') as f:
            f.write('not a dump\n')
        for i in good + ['T/unread.txt']:  # the oracle skips a QP whose answer is there
            with open(os.path.join(corpus, 'oracle', i + '.json'), 'w') as f:
                f.write('{"truth": {"status": "optimal", "obj": 1.0}, "feas_truth": "feasible", "cls": "convex"}')
        with open(os.path.join(top, 'replay'), 'w') as f:
            f.write(f'#!{sys.executable}\nimport sys\nopen(sys.argv[2] + "/base.res", "w").write('
                    f'{result([1.0, 1.0], -1.0)!r})\n')
        os.chmod(os.path.join(top, 'replay'), 0o755)

        r, out = corpus_pass(top, 'clean', good)
        check(r.returncode == 0 and f'RUN_OK {out}' in r.stdout, f'a clean pass ends with {r.returncode}: {r.stderr[-600:]}')
        check([(t['arm'], t['QPs'], t['correct_optimal'], t.get('judge_error')) for t in first_table(out)] ==
              [('base', '2', '2', '0')], f'a clean pass counts {first_table(out)}')

        r, out = corpus_pass(top, 'one', good + ['T/unread.txt'])
        check(r.returncode == 4, f'a pass with an unjudged QP ends with {r.returncode}: {r.stderr[-600:]}')
        check('RUN_OK' not in r.stdout, 'a pass with an unjudged QP says RUN_OK')
        check('1 rows were not judged' in r.stderr, f'a pass with an unjudged QP says {r.stderr[-300:]!r}')
        check([(t['arm'], t.get('judge_error')) for t in first_table(out)] == [('base', '0'), ('*', '1')],
              f'a pass with an unjudged QP counts {first_table(out)}')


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
        def write_qp(path):
            qpio.write_dump(path, sp.eye(2), np.zeros(2), sp.csr_matrix([[1.0, 1.0]]), np.array([2.0]),
                            sp.csr_matrix([[1.0, 0.0]]), np.array([5.0]), np.full(2, -10.0), np.full(2, 10.0))

        for i, text in answers.items():
            write_qp(os.path.join(corpus, i))
            os.makedirs(os.path.join(runs, i))
            with open(os.path.join(runs, i, 'base.res'), 'w') as f:
                f.write(text)
        listed, judged, evaluated = (os.path.join(top, n) for n in ('list.txt', 'judged.tsv', 'eval.tsv'))
        with open(listed, 'w') as f:
            f.write(''.join(i + '\n' for i in answers))

        r = call('judge.py', corpus, runs, oracle, listed, judged)
        got = table(judged)
        check(r.returncode == 4, f'judge.py with an unjudged QP ends with {r.returncode}: {r.stderr[-600:]}')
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

        test_run_corpus(write_qp)

    print('FAILED' if failed else 'passed')
    return 1 if failed else 0


if __name__ == '__main__':
    sys.exit(main())

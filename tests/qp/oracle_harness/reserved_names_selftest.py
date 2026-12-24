#!/usr/bin/env python3
"""Tests that no script of this folder takes a problem reserved for final evaluation (reserved_names.py):
the names in every spelling, the splitting of an argument that joins two paths (split_pair), and each
script called with a good input and with the same input with one reserved name in it. With that name
a script must end with exit code 3 and the message, print nothing else, run nothing and leave no file
behind. With the good input the message must not come; how the call ends is not tested, for the packages and programs that some scripts need may be missing. A script that is
in neither table below fails the test. Standard library only.

usage: reserved_names_selftest.py"""
import os
import shutil
import subprocess
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)

import reserved_names

RESERVED = ['some/folder/HS76.txt', 'hs038.mat', 'hs076', 'HS0076', 'Hs76', 'HS76I', 'hs76mod', 'HS1', 'hs01', 'HS1NE',
            'A/default/hs001/qp_p1_s1_00000_d0_m0_main.txt', 'hs1.txt', 'HS24', 'HS_24', 'hs-24', 'HS 24', 'HS.24',
            'HS38', 'sqp_hs38_walk', 'default\ths038\t0', './HS38/x']
FREE = ['HS10', 'HS100', 'HS100LNP', 'HS11', 'HS118', 'HS14', 'HS176', 'HS21MOD', 'HS240', 'HS3', 'hs035', 'HS380', 'HS760',
        'A/default/HS15/qp_p76_s1_00024_d1_m38_main.txt', 'LAKES/qp_p24_s1_00076_d1_m1_main.txt', 'DHS1', 'CONT-100', '76', '']

# script -> its arguments; {in} is the list, table, folder or dump, {out} an empty folder, {none} does not exist
LIST, TABLE, FOLDER, ROWS, DUMP = 'list', 'table', 'folder', 'rows', 'dump'
CALLS = [('reserved_names.py', LIST, ['{in}']),
         ('corpus_a.py', LIST, ['{none}', '{out}/stage', '{out}/corpus', 'default', '{in}']),
         ('mm_convert.py', FOLDER, ['{in}', '{out}/mm']),
         ('run_pool.py', LIST, ['replay', '{in}', '{none}', '{out}/runs', 'base', '5']),
         ('run_pool.py', LIST, ['oracle', '{in}', '{none}', '{out}/oracle', '5']),
         ('run_corpus.sh', LIST, ['pass', '{in}', 'base']),
         ('oracle.py', DUMP, ['{in}', '{out}/truth']),
         ('judge.py', LIST, ['{none}', '{none}', '{none}', '{in}', '{out}/judged.tsv']),
         ('tables.py', TABLE, ['{in}']),
         ('oracle_agreement.py', LIST, ['{none}', '{in}']),
         ('kernel_judge.py', LIST, ['run', '{none}', '{in}', '{none}', '{out}/runs']),
         ('kernel_judge.py', LIST, ['judge', '{in}', '{none}', '{none}', '--rows', '{out}/rows.tsv']),
         ('better_point.py', LIST, ['{in}', '{none}', '{none}', '{out}/better.tsv']),
         ('cert_eval.py', TABLE, ['{none}', '{out}/eval.tsv', '{none}' + os.pathsep + '{in}']),
         ('cert_curves.py', TABLE, ['{in}']),
         ('cmp_rows.py', ROWS, ['{in}', '{in}']),
         ('cmp_rows.py', ROWS, ['{out}', '{in}'])]
NO_PROBLEMS = {'curvature.py', 'kkt.py', 'qpio.py', 'kernel_judge_selftest.py', 'pool_selftest.py', 'qpio_selftest.py',
               'reserved_names_selftest.py'}
GOOD, BAD = ['A/default/HS10/a.txt', 'B/mm/HS118.txt'], ['A/default/HS10/a.txt', 'A/default/hs076.txt']


def make(kind, ids, at):
    if kind == LIST:
        with open(at, 'w') as f:
            f.write(''.join(i + '\n' for i in ids))
    elif kind == TABLE:
        with open(at, 'w') as f:
            f.write('id\tlabel\tstatus\n' + ''.join(i + '\tdefault\tnone\n' for i in ids))
    elif kind == DUMP:
        os.makedirs(at)
        at = os.path.join(at, os.path.basename(ids[-1]))
        open(at, 'w').close()
    else:
        d = os.path.join(at, 'default') if kind == ROWS else at
        os.makedirs(d)
        for i in ids:
            name = os.path.basename(i)[:-len('.txt')] + ('.out' if kind == ROWS else '.mat')
            open(os.path.join(d, name), 'w').close()
    return at


def call(script, args):
    # Everything a script could start or write by default lies in the folder of the test or does not exist.
    none, tmp = os.path.join(args['none'], 'x'), args['out']
    env = dict(os.environ, HVB_DATA=args['none'], QPH_CORPUS=args['none'], QPH_RUNS=os.path.join(tmp, 'passes'),
               QPH_REPLAY=none, QPH_PYTHON=sys.executable, QPH_CELLDIR=tmp, TMPDIR=tmp)
    for name in ('QPH_PER_ARM', 'PYTHONPATH'):
        env.pop(name, None)
    start = ['bash'] if script[0].endswith('.sh') else [sys.executable, '-B']
    return subprocess.run(start + [os.path.join(HERE, script[0])] + [a.format(**args) for a in script[2]], env=env,
                          cwd=tmp, stdin=subprocess.DEVNULL, stdout=subprocess.PIPE, stderr=subprocess.PIPE,
                          universal_newlines=True, timeout=300)


failed = 0


def check(ok, what):
    global failed
    if not ok:
        failed += 1
        print('FAILED ' + what)


for name in RESERVED:
    check(reserved_names.NAME.search(name), f'{name!r} is reserved')
for name in FREE:
    check(not reserved_names.NAME.search(name), f'{name!r} is not reserved')

# Both separators on every platform: a drive letter's ':' must not cut a Windows path.
for sep, pair in ((';', (r'C:\Users\x\runs', r'D:\a\judged.tsv')), (':', ('/home/x/runs', 'judged.tsv'))):
    try:
        got = reserved_names.split_pair(sep.join(pair), sep)
    except ValueError as e:
        got = e
    check(got == pair, f'{sep.join(pair)!r} split at {sep!r} gives {got!r}')
    for spec in (pair[0], sep.join(pair + pair[:1]), pair[0] + sep, sep + pair[1]):
        try:
            got = reserved_names.split_pair(spec, sep)
        except ValueError:
            continue
        check(False, f'{spec!r} split at {sep!r} is not refused: {got!r}')

here = {f for f in os.listdir(HERE) if f.endswith(('.py', '.sh'))}
check(here == {c[0] for c in CALLS} | NO_PROBLEMS, f'every script is in a table: {sorted(here ^ ({c[0] for c in CALLS} | NO_PROBLEMS))}')

for script in CALLS:
    what = ' '.join([script[0]] + script[2])
    if script[0].endswith('.sh') and (os.name != 'posix' or not shutil.which('bash')):
        print(f'not run, no bash: {what}')
        continue
    for ids, bad in ((GOOD, False), (BAD, True)):
        with tempfile.TemporaryDirectory(prefix='hven_names_') as top:
            args = {'in': make(script[1], ids, os.path.join(top, 'input')), 'out': os.path.join(top, 'out'),
                    'none': os.path.join(top, 'missing')}
            os.makedirs(args['out'])
            r = call(script, args)
            said = 'reserved for final evaluation; not to be used in development runs' in r.stderr
            if not bad:
                check(not said and r.returncode != reserved_names.EXIT, f'{what}: a good input is refused')
                continue
            check(said and r.returncode == reserved_names.EXIT, f'{what}: ends with {r.returncode}: {r.stderr[-300:]}')
            check(not r.stdout, f'{what}: prints before it ends')
            check(not os.listdir(args['out']) and not os.path.exists(args['none']), f'{what}: leaves something behind')

print('FAILED' if failed else 'passed')
sys.exit(1 if failed else 0)

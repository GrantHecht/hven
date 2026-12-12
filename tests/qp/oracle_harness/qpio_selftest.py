"""qpio.py's self-test (ctest QpDump.PythonReader, run under `python3 -I`; the grammar, parse_dump,
needs neither numpy nor scipy): the Python twin of
tests/qp/test_qp_dump.cpp and seam/test_qp_dump_seams.cpp. Every checked-in fixture parses under
the frozen version-1 grammar with its status read; synthetic dumps outside either version's grammar
refuse; version 2's `experimental` line is read against a synthetic key table (the library's own
keys have no kNoAbsent or tombstoned entry), which reaches the absent, kNoAbsent and tombstone rules.

Usage: python3 -I qpio_selftest.py <tests/qp/fixtures>"""
import importlib.util
import os
import sys
import tempfile

_here = os.path.dirname(os.path.abspath(__file__))
_spec = importlib.util.spec_from_file_location('qpio', os.path.join(_here, 'qpio.py'))
qpio = importlib.util.module_from_spec(_spec)
_spec.loader.exec_module(qpio)

FAILS = []


def check(cond, what):
    if not cond:
        FAILS.append(what)


def text(version, result, after=''):
    return (f'D4QP {version}\ndims 2 0 0\ninfinite_bound 1e+20\n'
            'opts 1e-08 1e-08 1e-09 1e-09 0 128 1000000000 1 inf 1 1\n'
            'overrides inf -1 -1\nwarm 0 seed 0 hot 0 k0_reused 0\n' + result + '\n' + after +
            'H 2 2 2\n0 0 1\n1 1 1\ng 2\n1\n-1\nAe 0 2 0\nbe 0\nAi 0 2 0\nbi 0\n'
            'lower 2\n-1\n-1\nupper 2\n1\n1\nx_final 2\n0\n0\n')


TMP = tempfile.mkdtemp(prefix='qpio_selftest_')


def load(body, **kw):
    path = os.path.join(TMP, 'd.txt')
    with open(path, 'w') as f:
        f.write(body)
    return qpio.parse_dump(path, **kw)


def refusal(body, **kw):
    try:
        load(body, **kw)
    except qpio.DumpError as e:
        return str(e)
    return '<no refusal>'


R = 'result status=0 minors=1 facts=1 hkc=0 maxiter=10'
EXT = 'result status=-1 minors=0 facts=0 hkc=0 maxiter=0 src=external mm=QSCFXM2'

# ---- every checked-in fixture: version 1, nothing refused ----
root = sys.argv[1]
files = sorted(os.path.join(d, f) for d, _, fs in os.walk(root) for f in fs
               if f.endswith('.txt') and f != 'FORMAT.txt')
check(len(files) == 88, f'{len(files)} fixtures, expected 88')
ABSENT = {n: v[1] for n, v in qpio.QP_EXPERIMENTAL_KEYS.items()}
for f in files:
    try:
        q = qpio.parse_dump(f)
        check(q.version == 1, f'{f}: version {q.version}')
        # a version-1 dump predates every key: each live key takes its absent value (an external
        # dump, which no hven solve wrote, takes the defaults and records none)
        want = {} if q.external else ABSENT
        check(q.experimental == want, f'{f}: experimental {q.experimental}')
    except qpio.DumpError as e:
        FAILS.append(f'fixture refused: {e}')

# ---- version 1: the three result forms, the switches, and the refusals ----
check(load(text(1, R)).incell_status == 0, 'v1 form 1')
load(text(1, 'result entry solve=9'))
load(text(1, qpio.V1_PROSE_RESULT))
check(load(text(1, EXT)).external, 'v1 external')
check(load(text(1, R + ' cr=1 src=1 tcr=6')).result_tokens['src'] == '1', 'v1 switches')
for tok in ('rk=1', 'db=1', 'rb=1', 'eb=1', 'pt=1'):
    r = refusal(text(1, R + ' ' + tok))
    check('degeneracy arms were removed in 0.2.0' in r, f'v1 removed arm {tok}: {r}')
check("'zz' is not a version-1 key" in refusal(text(1, R + ' zz=1')), 'v1 unknown key')
check("'stray' is not a key=value token" in refusal(text(1, R + ' stray')), 'v1 bare word')
check('not a key=value token' in refusal(text(1, qpio.V1_PROSE_RESULT.replace('pass 42', 'pass 43'))),
      'v1 altered prose')
check('appears twice' in refusal(text(1, R + ' hkc=1')), 'v1 key twice')
check('outside its spelling' in refusal(text(1, R + ' rk=0')), 'v1 switch spelling')
check("'notes' is not a version-1 section" in refusal(text(1, R, 'notes 1\nx\n')), 'v1 section')
check("is not 'D4QP 1' or 'D4QP 2'" in refusal(text(1, R).replace('D4QP 1', 'D4QP 3')), 'version')
check('warm reads' in refusal(text(1, R).replace(' k0_reused 0', '')), 'v1 warm')
check('ends early' in refusal(text(1, R).replace('x_final 2\n0\n0\n', 'x_final 2\n0\n')),
      'v1 short section')

# ---- version 2 ----
check(load(text(2, R + ' tcr=6', 'experimental\n')).version == 2, 'v2 parses')
check(load(text(2, EXT)).external, 'v2 external')
for tok in ('rk=1', 'db=1', 'rb=1', 'eb=1', 'pt=1', 'cr=1', 'src=1', 'blk_term=0', 'solve=3'):
    r = refusal(text(2, R + ' ' + tok, 'experimental\n'))
    check('is not a version-2 key' in r or 'outside its spelling' in r, f'v2 {tok}: {r}')
check("expected the 'experimental' line" in refusal(text(2, R)), 'v2 missing experimental line')
check('external dump carries no experimental line' in refusal(text(2, EXT, 'experimental\n')),
      'v2 external with experimental line')
check("'qp.no_such_key' is not known" in refusal(text(2, R, 'experimental qp.no_such_key=true\n')),
      'v2 unknown name')
check("'final_active_ineq' is not a version-2 section" in
      refusal(text(2, R, 'experimental\nfinal_active_ineq 0\n')), 'v2 scratch section')
check('infinite_bound' in refusal(text(2, R, 'experimental\n').replace('infinite_bound 1e+20\n', '')),
      'v2 infinite_bound required')

# ---- version 2 against a synthetic key table (the C++ seam cases' twin) ----
keys = {'qp.probe': ('bool', 'false')}
removed = {'qp.gone': 'removed in 0.2.1 (removed; the walk always does this)'}
check(load(text(2, R, 'experimental qp.probe=true\n'), keys=keys).experimental == {'qp.probe': 'true'},
      'v2 live key read')
check(load(text(2, R, 'experimental\n'), keys=keys).experimental == {'qp.probe': 'false'},
      'v2 missing key takes absent')
check(load(text(1, R), keys=keys).experimental == {'qp.probe': 'false'}, 'v1 takes absent')
check(load(text(2, EXT), keys=keys).experimental == {}, 'external takes the defaults')
check('takes a bool' in refusal(text(2, R, 'experimental qp.probe=yes\n'), keys=keys), 'v2 spelling')
check("'qp.gone' was removed in 0.2.1" in
      refusal(text(2, R, 'experimental qp.gone=true\n'), keys=keys, removed=removed), 'v2 tombstone')
no_absent = {'qp.probe': ('bool', None)}
check("predates experimental option 'qp.probe'" in
      refusal(text(2, R, 'experimental\n'), keys=no_absent), 'v2 kNoAbsent')
check("predates experimental option 'qp.probe'" in refusal(text(1, R), keys=no_absent),
      'v1 kNoAbsent')

for f in os.listdir(TMP):
    os.remove(os.path.join(TMP, f))
os.rmdir(TMP)
if FAILS:
    print('qpio_selftest: FAILED')
    for f in FAILS:
        print('  ' + f)
    sys.exit(1)
print(f'qpio_selftest: OK ({len(files)} fixtures)')

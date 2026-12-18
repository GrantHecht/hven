"""qpio.py's self-test (ctest QpDump.PythonReader, run under `python3 -I`; the grammar, parse_dump,
needs neither numpy nor scipy): the Python twin of
tests/qp/test_qp_dump.cpp and seam/test_qp_dump_seams.cpp. Every checked-in fixture parses under
the frozen version-1 grammar with its status read; synthetic dumps outside either version's grammar
refuse; version 2's `experimental` line is read against a synthetic key table (the library's own
keys have no kNoAbsent or tombstoned entry), which reaches the absent, kNoAbsent and tombstone rules.

Version 2 is also read from the library's real writer (step 9e): the replay tool given as the
second argument writes each walk arm's solve of a fixture sample, and each written dump must read
back to the fixture's problem with the arm's configuration and replay like the fixture.

Two kinds of claim live in that round trip, and they are asserted differently.
  * The READER/WRITER's (deterministic, every platform): the written dump parses as version 2 with
    the arm's configuration, and every number the solve reads from it -- infinite_bound, opts,
    overrides, hkc, the problem and seed sections -- is BIT-equal to the version-1 fixture's
    (same IEEE-754 bits; +0 and -0 differ; NaN matches only NaN).
  * The SOLVER's: the two replays run in two separate processes (the version-1 route in one, the
    written dump's in another), so their equality is a route claim, pinned on the reference build
    only (docs/testing.md "The reference build"; HVEN_TEST_ROUTE_REFERENCE's verdict, passed as the
    third argument). There every line of the two result bodies must agree. Off it, the `status`
    line must agree and any other differing line is REPORTED as UNOBSERVED-ROUTE, not failed: on
    Apple Accelerate two processes have produced different walk counters from bit-equal data.

Usage: python3 -I qpio_selftest.py <tests/qp/fixtures> <hven_qp_oracle_replay> reference|off-reference"""
import importlib.util
import math
import os
import shutil
import struct
import subprocess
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

# ---- every checked-in fixture: version 1 (kernel-fix/: the writer's version 2, recorded before
# qp.restore_face_before_pricing), nothing refused ----
root = sys.argv[1]
files = sorted(os.path.join(d, f) for d, _, fs in os.walk(root) for f in fs
               if f.endswith('.txt') and f != 'FORMAT.txt')
check(len(files) == 91, f'{len(files)} fixtures, expected 91')
ABSENT = {n: v[1] for n, v in qpio.QP_EXPERIMENTAL_KEYS.items()}
for f in files:
    try:
        q = qpio.parse_dump(f)
        check(q.version == (2 if os.sep + 'kernel-fix' + os.sep in f else 1),
              f'{f}: version {q.version}')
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

# ---- version 2 from the real writer (step 9e) ----
# argv[2] is hven_qp_oracle_replay: with a DUMPDIR it has the library's QP dump writer record each
# walk arm's solve (version 2). For a sample spanning the fixture families, each arm's written dump
# must parse here as version 2 with the arm's configuration on its `experimental` line, carry the
# fixture's problem, options, overrides and seed, and replay (arm `base`, the dump's own recorded
# configuration) to the same result file as the version-1 fixture under that arm.
ARM_CONFIG = {
    'base': {},
    'wit': {'qp.stationarity_witness_reading': 'true'},
    'cr': {'qp.converged_refinement': 'true'},
    'src': {'qp.strict_row_certificate': 'true'},
    'on': {'qp.converged_refinement': 'true', 'qp.strict_row_certificate': 'true'},
}
SAMPLE = [  # (family/file, every arm; else base and on only)
    ('walk-degen/Ad_FLETCHER_m1_main.txt', True), ('walk-degen/Aq_HS91_m11_main.txt', True),
    ('walk-degen/Ad_LEWISPOL_m0_rung3.txt', True), ('walk-degen/Ad_MESH_m10_main.txt', True),
    ('walk-degen/Aq_CRESC100_m12_soc.txt', True), ('row-accuracy/Td_ALLINITC_m20_main.txt', True),
    ('qp-degen/Ad_CRESC50_m207_soc.txt', True), ('qp-degen/Ad_SPANHYD_m43_main.txt', True),
    ('qp-degen/Ad_NET3_m11_main.txt', False), ('e2-d4/I18_qp_m137.txt', True),
    ('e2-d4/SEQ4_LAKES_qp0.txt', False), ('e2-d4/C11_YORKNET_qp0.txt', True),
    ('e2-d4/DALLASM_def-qp0.txt', False), ('e2-d4/BPS_ACOPP57_entry1.txt', True),
    ('e2-d4/YRK_YORKNET_qp26_m42.txt', False),
]
PROBLEM_SECTIONS = ('H', 'g', 'Ae', 'be', 'Ai', 'bi', 'lower', 'upper', 'seed_x',
                    'seed_bound_state', 'seed_ineq_active')


def same_num(a, b):
    """Bit equality of two doubles (a NaN matches any NaN: the dump spells every NaN `nan`)."""
    if math.isnan(a) or math.isnan(b):
        return math.isnan(a) and math.isnan(b)
    return struct.pack('<d', a) == struct.pack('<d', b)


def same_section(s1, s2):
    (h1, b1), (h2, b2) = s1, s2
    if h1 != h2 or len(b1) != len(b2):
        return False
    return all(len(x.split()) == len(y.split()) and
               all(same_num(float(u), float(v)) for u, v in zip(x.split(), y.split()))
               for x, y in zip(b1, b2))


def res_body(path):
    with open(path) as f:
        return [ln for ln in f.read().split('\n') if not ln.startswith(('arm ', 'wall_s '))]


def status_lines(body):
    return [ln for ln in body if ln.startswith('status ')]


def res_difference(v1, v2, limit=5):
    """The first `limit` lines where two replay bodies differ, both routes shown, so a lane that
    cannot be reproduced locally still names the cause."""
    out = []
    if len(v1) != len(v2):
        out.append(f'{len(v1)} lines (version-1 route) vs {len(v2)} (version-2 replay)')
    for i, (a, b) in enumerate(zip(v1, v2)):
        if a != b and len(out) < limit:
            out.append(f'line {i}: v1 {a[:160]!r} | v2 {b[:160]!r}')
    return '; '.join(out)


v2_cases = 0
ROUTE_REPORTS = []  # off the reference build: (case, differing lines), reported, not failed
if len(sys.argv) > 2:
    tool = sys.argv[2]
    route = sys.argv[3] if len(sys.argv) > 3 else None
    if route not in ('reference', 'off-reference'):
        print(f'qpio_selftest: the third argument is the build\'s route verdict, reference or '
              f'off-reference (tests/qp/CMakeLists.txt); got {route!r}')
        sys.exit(2)
    names = sorted(qpio.QP_EXPERIMENTAL_KEYS)
    for rel, every in SAMPLE:
        fx = os.path.join(root, rel)
        stem = os.path.basename(fx)[:-4]
        arms = list(ARM_CONFIG) if every else ['base', 'on']
        out1, dumps = os.path.join(TMP, 'r1_' + stem), os.path.join(TMP, 'd_' + stem)
        rc = subprocess.run([tool, fx, out1, ','.join(arms), dumps]).returncode
        if rc != 0:
            FAILS.append(f'{rel}: the replay tool exited {rc}')
            continue
        q1 = qpio.parse_dump(fx)
        for arm in arms:
            written = sorted(os.listdir(os.path.join(dumps, arm)))
            if len(written) != 1:
                FAILS.append(f'{rel} {arm}: {len(written)} dumps written')
                continue
            path = os.path.join(dumps, arm, written[0])
            try:
                q2 = qpio.parse_dump(path)
            except qpio.DumpError as e:
                FAILS.append(f'{rel} {arm}: the written dump refused: {e}')
                continue
            with open(path) as f:
                raw = f.read().split('\n')
            want = {n: ARM_CONFIG[arm].get(n, 'false') for n in names}
            check(raw[0] == 'D4QP 2', f'{rel} {arm}: header {raw[0]!r}')
            check(raw[raw.index(q2.result) + 1] ==
                  'experimental ' + ' '.join(f'{n}={want[n]}' for n in names),
                  f'{rel} {arm}: the experimental line')
            check(q2.version == 2 and not q2.external, f'{rel} {arm}: version/external')
            check(not any(k in q2.result_tokens for k in ('cr', 'src')), f'{rel} {arm}: switches')
            check(q2.experimental == want, f'{rel} {arm}: experimental {q2.experimental}')
            # The opts line records the cap the solve ran at (as version 1's writer did): a
            # fixture whose cap was derived (recorded 0) reads back with the derived cap, the
            # written result line's maxiter (and the fixture's, when its result line has one).
            o1 = list(q1.opts)
            if o1[4] <= 0:
                cap = float(q2.result_tokens.get('maxiter', 'nan'))
                check(cap > 0, f'{rel} {arm}: the written cap {cap}')
                if 'maxiter' in (q1.result_tokens or {}):
                    check(cap == float(q1.result_tokens['maxiter']), f'{rel} {arm}: cap vs fixture')
                o1[4] = cap
            check(len(o1) == len(q2.opts) and all(same_num(a, b) for a, b in zip(o1, q2.opts)),
                  f'{rel} {arm}: opts')
            check(len(q1.overrides) == len(q2.overrides) and
                  all(same_num(a, b) for a, b in zip(q1.overrides, q2.overrides)),
                  f'{rel} {arm}: overrides')
            check((q1.result_tokens or {}).get('hkc', '0') == q2.result_tokens.get('hkc', '0'),
                  f'{rel} {arm}: hkc')
            check(q1.has_seed == q2.has_seed, f'{rel} {arm}: seed flag')
            check(same_num(q1.infinite_bound, q2.infinite_bound), f'{rel} {arm}: infinite_bound')
            for s in PROBLEM_SECTIONS:
                if s in q1.sections or s in q2.sections:
                    check(s in q1.sections and s in q2.sections and
                          same_section(q1.sections[s], q2.sections[s]), f'{rel} {arm}: section {s}')
            out2 = os.path.join(TMP, f'r2_{stem}_{arm}')
            rc = subprocess.run([tool, path, out2, 'base']).returncode
            check(rc == 0, f'{rel} {arm}: replaying the written dump exited {rc}')
            if rc == 0:
                body1 = res_body(os.path.join(out1, arm + '.res'))
                body2 = res_body(os.path.join(out2, 'base.res'))
                if route == 'reference':
                    check(body2 == body1,
                          f'{rel} {arm}: the version-2 replay differs from the version-1 route: ' +
                          res_difference(body1, body2))
                else:
                    check(status_lines(body2) == status_lines(body1),
                          f'{rel} {arm}: the version-2 replay\'s status differs from the version-1 '
                          f'route\'s: ' + res_difference(body1, body2))
                    if body2 != body1:
                        ROUTE_REPORTS.append((f'{rel} {arm}', res_difference(body1, body2)))
            v2_cases += 1
    check(v2_cases >= 24, f'only {v2_cases} writer round-trip cases ran')
else:
    FAILS.append('no replay tool given (argv[2]): the writer round trip did not run')

# The Python producer (qpio.write_dump, mm_convert.py) writes version 2 external dumps.
try:
    import numpy as np
    import scipy.sparse as sps
except ImportError:
    np = None
if np is not None:
    path = os.path.join(TMP, 'external.txt')
    qpio.write_dump(path, np.eye(2), np.array([1.0, -1.0]), np.zeros((0, 2)), np.zeros(0),
                    np.zeros((0, 2)), np.zeros(0), np.array([-1.0, -1.0]), np.array([1.0, 1.0]))
    q = qpio.parse_dump(path)
    check(q.version == 2 and q.external and q.experimental == {}, 'write_dump: version 2 external')
    WRITE_DUMP_CHECK = 'round trip'
else:
    # numpy/scipy absent (write_dump needs them): the header it writes, read from its source.
    import inspect
    check("out = ['D4QP 2'," in inspect.getsource(qpio.write_dump), 'write_dump writes D4QP 2')
    WRITE_DUMP_CHECK = 'source text (numpy/scipy absent)'

shutil.rmtree(TMP)
for case, diff in ROUTE_REPORTS:
    print(f'qpio_selftest: UNOBSERVED-ROUTE off the reference build: {case}: the two replay '
          f'processes agree on status and differ on: {diff}')
if FAILS:
    print('qpio_selftest: FAILED')
    for f in FAILS:
        print('  ' + f)
    sys.exit(1)
print(f'qpio_selftest: OK ({len(files)} fixtures, {v2_cases} writer round trips, write_dump '
      f'checked by {WRITE_DUMP_CHECK}; replay outputs compared '
      + ('line for line (reference build)' if v2_cases and route == 'reference' else
         f'on status, {len(ROUTE_REPORTS)} route differences reported (off-reference)'
         if v2_cases else 'nowhere') + ')')

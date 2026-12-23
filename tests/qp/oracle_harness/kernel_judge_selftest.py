#!/usr/bin/env python3
"""Tests of kernel_judge.py's checks: for each class that must stay empty a right answer, which it
passes, and the same with one thing wrong, which it names. Standard library only.

usage: kernel_judge_selftest.py"""
import os
import random
import sys
import tempfile
from fractions import Fraction

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

import better_point
import curvature
import kernel_judge


def problem(g, h, ae, be, ai, bi, lower, upper, radius='inf'):
    n = len(g)
    seed = ['seed_x', 'seed_bound_state']
    out = ['D4QP 2', f'dims {n} {len(be)} {len(bi)}', 'infinite_bound 1e+20',
           'opts 1e-08 1e-08 1e-09 1e-09 500 128 1000000000 1 inf 1 1', f'overrides {radius} -1 -1',
           'warm 1 seed 1 hot 0 k0_reused 0', 'result status=0 minors=0 facts=0 hkc=0 maxiter=500',
           'experimental']
    for name, rows, m in (('H', h, n), ('Ae', ae, len(be)), ('Ai', ai, len(bi))):
        entries = [(i, j, v) for i, row in enumerate(rows) for j, v in enumerate(row) if v != 0]
        out.append(f'{name} {m} {n} {len(entries)}')
        out += [f'{i} {j} {v!r}' for i, j, v in entries]
        rest = {'H': ('g', g), 'Ae': ('be', be), 'Ai': ('bi', bi)}[name]
        out += [f'{rest[0]} {len(rest[1])}'] + [repr(v) for v in rest[1]]
    for name, v in (('lower', lower), ('upper', upper), (seed[0], [0.0] * n), (seed[1], [0] * n),
                    ('seed_ineq_active', [0] * len(bi)), ('x_final', [0.0] * n)):
        out += [f'{name} {len(v)}'] + [repr(e) for e in v]
    with tempfile.NamedTemporaryFile('w', suffix='.txt', delete=False) as f:
        f.write('\n'.join(out) + '\n')
    try:
        return kernel_judge.Exact(f.name)
    finally:
        os.unlink(f.name)


def answer(x, le, li, z, held=None, read=0.0, holds=1.0, report=2.0):
    return {'status': 'optimal', 'x': x, 'lambda_e': le, 'lambda_i': li, 'z': z,
            'tr_active': held or [0.0] * len(x), 's': {},
            'k': {'zero_last_read': read, 'against_zero': holds, 'report': report}}


def infeasible(e, i, without_radius=None):
    k = {} if without_radius is None else {'proof_without_radius': without_radius}
    return {'status': 'infeasible', 'proof_e': e, 'proof_i': i, 's': {}, 'k': k}


failed = 0


MAIN, RUNG = 'qp_p1_s1_00001_d0_m1_main.txt', 'qp_p1_s1_00001_d0_m1_rung0.txt'


def expect(name, p, r, wrong, arm='kernel', dump=MAIN):
    global failed
    p.name = dump
    got = kernel_judge.check(p, arm, r)[0]
    if got != wrong:
        failed += 1
        print(f'FAILED {name}: {got}, expected {wrong}')


# min -2 x0 - x1, x0 + x1 <= 4 on [-10, 10]^2, and min x0 + 3 x1, x0 + x1 = 2 on [0, 10]^2.
row = problem([-2.0, -1.0], [], [], [], [[1.0, 1.0]], [4.0], [-10.0] * 2, [10.0] * 2)
expect('row', row, answer([10.0, -6.0], [], [1.0], [-1.0, 0.0], read=1.0), [])
expect('row, sign of z', row, answer([10.0, -6.0], [], [1.0], [1.0, 0.0], read=1.0),
       ['not_first_order', 'curvature'])  # the side does not hold x0 then
expect('row, sign of lambda', row, answer([10.0, -6.0], [], [-1.0], [-3.0, -2.0], read=1.0),
       ['not_first_order', 'curvature'])
expect('row, not met', row, answer([10.0, -5.0], [], [1.0], [-1.0, 0.0], read=1.0), ['not_first_order'])
expect('row, not working', row, answer([10.0, -7.0], [], [1.0], [-1.0, 0.0], read=1.0),
       ['not_first_order'])
expect('row, reading', row, answer([10.0, -6.0], [], [1.0], [-1.0, 0.0]), ['wrong_reading'])


# min -2^-30 x0 + 4 x1 - x2 on [0, 8]^3, at (0, 0, 8): x0 has a multiplier of the wrong sign, 2^-32 of the
# scale, that could gain 2^-27 beside a decrease of 8. On the side of the radius 8 of [0, 9] with the other
# sign it is the same.
def freed(p, x, z, names, told=1.0, held=None, read=1.0):
    r = answer(x, [], [], z, held=held, read=read, report=0.0)
    r['status'] = 'inexact'
    r['k']['signs_freed'] = told
    if names:
        r['signs_freed_at'] = names
    return r


small = 2.0**-30
rest = [0.0, 4.0, -1.0]
side = problem([-small, 4.0, -1.0], [], [], [], [], [], [0.0] * 3, [8.0] * 3)
expect('let go', side, freed(side, [0.0, 0.0, 8.0], rest, [0.0]), [], 'kernel_judged')
expect('let go, not named', side, freed(side, [0.0, 0.0, 8.0], rest, []), ['let_go'], 'kernel_judged')
expect('let go, not counted', side, freed(side, [0.0, 0.0, 8.0], rest, [0.0], 0.0), ['let_go'], 'kernel_judged')
expect('none let go', side, freed(side, [0.0, 0.0, 8.0], [-small, 4.0, -1.0], [], 0.0), [], 'kernel_judged')
expect('let go, off its side', side, freed(side, [2.0**-40, 0.0, 8.0], rest, [0.0]), ['let_go'], 'kernel_judged')
expect('let go, has a multiplier', side, freed(side, [0.0, 0.0, 8.0], [-small, 4.0, -1.0], [0.0]), ['let_go'],
       'kernel_judged')
expect('let go, right sign', side, freed(side, [0.0, 0.0, 8.0], [0.0, 0.0, -1.0], [1.0]), ['let_go'], 'kernel_judged')
large = problem([-2.0**-22, 4.0, -1.0], [], [], [], [], [], [0.0] * 3, [8.0] * 3)  # 6e-8 of the scale
expect('let go, too large', large, freed(large, [0.0, 0.0, 8.0], rest, [0.0]), ['let_go'], 'kernel_judged')
near = 2.0**-40
for part, wrong in ((1 - near, []), (1 + near, ['let_go'])):  # the limit is 1e-8 of the scale, 4
    edge = problem([-4e-8 * part, 4.0, -1.0], [], [], [], [], [], [0.0] * 3, [8.0] * 3)
    expect(f'let go, the limit of one side times {part}', edge, freed(edge, [0.0, 0.0, 8.0], rest, [0.0]), wrong,
           'kernel_judged')
# What it could gain, small times the way up, against a decrease of 8 t: a tenth of it is allowed.
for t, up, wrong in ((small * 10, 8.0, []), (small * 10 * (1 + near), 8.0, []),
                     (small * 10 * (1 - near), 8.0, ['let_go']), (small * 10, 16.0, ['let_go']),
                     (small * 10, 2e20, ['let_go'])):
    dear = problem([-small, 4.0, -t], [], [], [], [], [], [0.0] * 3, [up, 8.0, 8.0])
    expect(f'let go, beside a decrease of {8 * t:.1e}, way {up:.0e}', dear,
           freed(dear, [0.0, 0.0, 8.0], [0.0, 4.0, -t], [0.0]), wrong, 'kernel_judged')
still = problem([-small, 4.0, 1.0], [], [], [], [], [], [0.0] * 3, [8.0] * 3)
expect('let go, no decrease', still, freed(still, [0.0] * 3, [0.0, 4.0, 1.0], [0.0]), ['let_go'], 'kernel_judged')
for t, wrong in ((small * 12, ['let_go']), (small * 20 * (1 - near), ['let_go']), (small * 20 * (1 + near), [])):
    both = problem([-small, -small, -t], [], [], [], [], [], [0.0] * 3, [8.0] * 3)
    expect(f'let go, two beside a decrease of {8 * t:.1e}', both,
           freed(both, [0.0, 0.0, 8.0], [0.0, 0.0, -t], [0.0, 1.0]), wrong, 'kernel_judged')
# x2 = 8 is asked for by a row now and costs 8: no decrease from 0, but for the price of the row, 16.
asked = problem([-small, 4.0, 1.0], [], [[0.0, 0.0, 1.0]], [8.0], [], [], [0.0] * 3, [8.0, 8.0, 9.0])
r = freed(asked, [0.0, 0.0, 8.0], [0.0, 4.0, 0.0], [0.0])
r['lambda_e'] = [-2.0]
r['k']['zero_last_read'] = 0.0
expect('let go, with the price of the rows', asked, r, [], 'kernel_plain')
expect('let go, without the price of the rows', asked, r, ['let_go'], 'kernel_judged')
expect('let go, with the price of the rows, rung', asked, r, [], 'kernel_judged', RUNG)
# With the multiplier -(1 + t) of the row the decrease is 8 t with its price: the limit is t = 10 small.
for part, wrong in ((1 + 2.0**-20, []), (1 - 2.0**-20, ['let_go'])):
    r['lambda_e'] = [-(1.0 + small * 10 * part)]
    expect(f'let go, rung, the limit times {part}', asked, r, wrong, 'kernel_judged', RUNG)
# The side of the radius 0.1 about 1 is the next double inside: 1.1 is above 1 + 0.1.
for sign, lo, up in ((1.0, 1.0, 9.0), (-1.0, -9.0, -1.0)):
    inside = problem([sign * small, -1.0], [], [], [], [], [], [lo, 0.0], [up, 9.0], 0.1)
    for at, wrong in ((1.0999999999999999, []), (1.1, ['let_go'])):
        r = freed(inside, [sign * at, 0.1], [0.0] * 2, [0.0], held=[1.0] * 2, read=0.0)
        expect(f'let go, side of the radius at {sign * at}', inside, r, wrong, 'kernel_judged')
# The rounding e. 1 + y = -16 u is left over for x0, e = 3 u (1 + |y|), so the limit is a decrease of 100 u, about.
# With x2, whose own is less than its e, nothing changes.
u, eta = 2.0**-53, 2.0**-1074
for part, wrong in ((1 + 2.0**-20, []), (1 - 2.0**-20, ['let_go'])):
    t = 100 * u * part
    narrow = problem([1.0, -t, 1.0], [], [[1.0, 0.0, 0.0], [0.0, 0.0, 1.0]], [0.0] * 2, [], [], [0.0] * 3, [1.0] * 3)
    r = freed(narrow, [0.0, 1.0, 0.0], [0.0, -t, 0.0], [0.0, 2.0])
    r['lambda_e'] = [-1.0 - 16 * u, -1.0 - 2 * u]
    expect(f'let go, rounding, the limit times {part}', narrow, r, wrong, 'kernel_judged')
tiny = problem([-4 * eta, -20 * eta], [], [], [], [], [], [0.0] * 2, [1.0] * 2)
expect('let go, underflow', tiny, freed(tiny, [0.0, 1.0], [0.0, -20 * eta], [0.0]), [], 'kernel_judged')
# Two rows that cancel: e is 2^-30 there, and it does not enlarge the scale, which is 1.
for g, wrong in ((1.05e-8, []), (1.2e-8, ['let_go'])):
    cancel = problem([-g, -1.0], [], [[1.0, 0.0]] * 2, [0.0] * 2, [], [], [0.0] * 2, [1.0] * 2)
    r = freed(cancel, [0.0, 1.0], [0.0, -1.0], [0.0])
    r['lambda_e'] = [2.0**20, -2.0**20]
    expect(f'let go, {g} on a side with much rounding', cancel, r, wrong, 'kernel_judged')
# The scale is an entry of H x, 8. Where that is a difference of large terms, with its rounding of 1.2e-6.
for g, much, wrong in ((8e-8 * (1 - near), 0.0, []), (8e-8 * (1 + near), 0.0, ['let_go']),
                       (8e-8 * (1 + 1e-7), 2.0**30, []), (8e-8 * (1 + 2e-7), 2.0**30, ['let_go'])):
    bent = [[0.0] * 5, [0.0, 0.0, 0.0, much, 0.0], [0.0, 0.0, 0.0, -much, 0.0], [0.0, 0.0, 0.0, 0.0, 1.0], [0.0] * 5]
    steep = problem([-g, -1.0, -1.0, 0.0, -1.0], bent, [], [], [], [], [0.0] * 5, [1.0, 1.0, 1.0, 8.0, 8.0])
    expect(f'let go, {g} beside H x, {much:.0e}', steep,
           freed(steep, [0.0, 1.0, 1.0, 0.0, 8.0], [0.0, -1.0, -1.0, 8.0, -1.0], [0.0]), wrong, 'kernel_judged')
if os.sep in problem([0.0], [], [], [], [], [], [0.0], [1.0]).name:
    failed += 1
    print('FAILED the name of a dump has its folder')
window = problem([small, 4.0, -1.0], [], [], [], [], [], [-9.0, 0.0, 0.0], [9.0] * 3, 8.0)
at_side = [1.0, 0.0, 1.0]
expect('let go, window', window, freed(window, [8.0, 0.0, 8.0], [0.0, 4.0, 0.0], [0.0], held=at_side), [],
       'kernel_judged')
expect('let go, no comparison', window,
       freed(window, [8.0, 0.0, 8.0], [0.0, 4.0, 0.0], [0.0], held=at_side, read=0.0), [], 'kernel_plain')
falling = problem([-small, 4.0, -1.0], [], [], [], [], [], [-9.0, 0.0, 0.0], [9.0] * 3, 8.0)
expect('let go, right sign at an upper side', falling,
       freed(falling, [8.0, 0.0, 8.0], [0.0, 4.0, 0.0], [0.0], held=at_side), ['let_go'], 'kernel_judged')
expect('let go, wrong side of the window', window,
       freed(window, [-8.0, 0.0, 8.0], [0.0, 4.0, 0.0], [0.0], held=at_side, read=0.0), ['let_go'], 'kernel_plain')
# 1 + y is left over for x0: right sign, by its rounding or more. x1 gives the decrease.
turned = problem([1.0, -1.0], [], [[1.0, 0.0]], [0.0], [], [], [0.0] * 2, [1.0] * 2)
for y, wrong in ((-1.0 + 2.0**-53, []), (-1.0 + 2.0**-40, ['let_go'])):
    r = freed(turned, [0.0, 1.0], [0.0, -1.0], [0.0])
    r['lambda_e'] = [y]
    expect(f'let go, right sign by {1.0 + y}', turned, r, wrong, 'kernel_judged')
flat = problem([1.0, 1.0], [], [[1.0, 0.0]], [0.0], [], [], [0.0] * 2, [1.0] * 2)
r = freed(flat, [0.0, 0.0], [0.0, 1.0], [0.0])
r['lambda_e'] = [-1.0 + 2.0**-53]
expect('let go, nothing to gain and no decrease', flat, r, ['let_go'], 'kernel_judged')
r = freed(turned, [1.0, 1.0], [0.0, -1.0], [0.0], read=0.0)
r['lambda_e'] = [1.0 - 2.0**-53]
expect('let go, right sign at an upper side by its rounding',
       problem([-1.0, -1.0], [], [[1.0, 0.0]], [1.0], [], [], [0.0] * 2, [1.0] * 2), r, [], 'kernel_plain')
expect('row, a value that is not finite', row, answer([10.0, float('nan')], [], [1.0], [-1.0, 0.0]),
       ['not_first_order'])
equal = problem([1.0, 3.0], [], [[1.0, 1.0]], [2.0], [], [], [0.0] * 2, [10.0] * 2)
expect('equality', equal, answer([2.0, 0.0], [-1.0], [], [0.0, 2.0]), [])
expect('equality, sign', equal, answer([2.0, 0.0], [1.0], [], [0.0, 2.0]), ['not_first_order'])

# Both triangles of H, and a variable that the window holds: its z is 0.
curved = problem([-20.0, -20.0], [[2.0, 1.0], [0.0, 4.0]], [], [], [], [], [0.0] * 2, [1.0, 9.0], 2.0)
expect('curved', curved, answer([1.0, 2.0], [], [], [-16.0, 0.0], [0.0, 1.0], read=1.0), [])
expect('curved, window not said', curved, answer([1.0, 2.0], [], [], [-16.0, 0.0], read=1.0),
       ['not_first_order'])

# x0 + x1 = 5 on [0, 1]^2, and x0 + x1 <= -1; and x0 = 5 with the radius 2.
above = problem([0.0] * 2, [], [[1.0, 1.0]], [5.0], [], [], [0.0] * 2, [1.0] * 2)
expect('proof', above, infeasible([-1.0], []), [])
expect('proof, sign', above, infeasible([1.0], []), ['bad_proof'])
expect('proof, none', above, infeasible([], []), ['bad_proof'])
below = problem([0.0] * 2, [], [], [], [[1.0, 1.0]], [-1.0], [0.0] * 2, [1.0] * 2)
expect('proof of a row', below, infeasible([], [1.0]), [])
expect('proof of a row, sign', below, infeasible([], [-1.0]), ['bad_proof'])
for radius, wrong in ((2.0, []), (5.0, ['bad_proof'])):
    window = problem([0.0], [], [[1.0]], [5.0], [], [], [-10.0], [10.0], radius)
    expect(f'proof in the window {radius}', window, infeasible([-1.0], []), wrong)
    expect(f'needs the window {radius}', window, infeasible([-1.0], [], 0.0), wrong)
    expect(f'needs no window {radius}', window, infeasible([-1.0], [], 1.0), ['bad_proof'])
for said, wrong in ((1.0, []), (0.0, ['bad_proof'])):
    expect(f'proof by the bounds {said}', above, infeasible([-1.0], [], said), wrong)
crossed = problem([0.0], [], [], [], [], [], [1.0], [0.0])
expect('crossed bounds', crossed, infeasible([], []), [])
expect('crossed bounds, no window', crossed, infeasible([], [], 1.0), [])
expect('crossed bounds, window', crossed, infeasible([], [], 0.0), ['bad_proof'])

# x0/4 + x1 - x0^2/2 on x0 + x1 = b, -1 <= x0 <= 1: at (-1, 1 + b) the model is 1/4 + b.
for b, holds, wrong in ((0.0, 1.0, ['above_zero']), (0.0, 0.0, ['above_zero']),
                        (1e-7, 1.0, ['above_allowance']), (1e-7, 0.0, []), (1e-5, 1.0, ['wrong_reading'])):
    ends = problem([0.25, 1.0], [[-1.0, 0.0], [0.0, 0.0]], [[1.0, 1.0]], [b], [], [], [-1.0, -1e20],
                   [1.0, 1e20])
    r = answer([-1.0, 1.0 + b], [-1.0], [], [0.25, 0.0], read=1.0, holds=holds)
    expect(f'zero, {b}, {holds}', ends, r, wrong)
    expect(f'zero, {b}, {holds}, read all the same', ends, r, ['wrong_reading'], arm='kernel_plain')
    r['k']['zero_last_read'] = 0.0
    expect(f'zero, {b}, {holds}, not compared', ends, r, [], arm='kernel_plain')

# Which answers are to be compared with 0, by the arm and the name of the dump.
for dump, rung in ((MAIN, False), (RUNG, True), ('a_rung12.txt', True), ('a_rung_algebra.txt', False),
                   ('a_rung0_rung_algebra.txt', False), ('a_rung_algebra_rung0.txt', True), ('a_rung', False),
                   ('a_elastic0.txt', False)):
    for arm, compared in (('kernel', True), ('kernel_plain', False), ('kernel_judged', not rung)):
        if kernel_judge.compares_with_zero(arm, dump) != compared:
            failed += 1
            print(f'FAILED compared with 0, {arm}, {dump}')
# An elastic rung, x0 + x1 - x2 = 2^-37 with slacks that cost 100: 0 is in the box and misses the row by 7e-12.
low = 2.0**-37
elastic = problem([-1.0, 100.0, 100.0], [], [[1.0, 1.0, -1.0]], [low], [], [], [0.0] * 3, [1.0] * 3)
for status in ('inexact', 'optimal'):
    r = dict(answer([low, 0.0, 0.0], [1.0], [], [0.0, 101.0, 99.0], holds=0.0), status=status)
    expect(f'rung, {status}', elastic, r, [], 'kernel_judged', RUNG)
    for dump, arm in ((MAIN, 'kernel_judged'), ('a_rung_algebra.txt', 'kernel_judged'), (RUNG, 'kernel')):
        expect(f'rung, {status}, not read, {arm}, {dump}', elastic, r, ['wrong_reading'], arm, dump)
    r['k']['zero_last_read'] = 1.0
    expect(f'rung, {status}, read all the same', elastic, r, ['wrong_reading'], 'kernel_judged', RUNG)
    expect(f'{status}, read', elastic, r, [], 'kernel_judged', MAIN)
expect('rung, stationarity', elastic, answer([low, 0.0, 0.0], [0.5], [], [0.0, 100.5, 99.5]), ['not_first_order'],
       'kernel_judged', RUNG)
expect('rung, curvature', problem([0.0] * 2, [[1.0, 0.0], [0.0, -1.0]], [], [], [], [], [-1.0] * 2, [1.0] * 2),
       answer([0.0] * 2, [], [], [0.0] * 2), ['curvature'], 'kernel_judged', RUNG)
expect('rung, proof', above, infeasible([-1.0], []), [], 'kernel_judged', RUNG)
expect('rung, proof, sign', above, infeasible([1.0], []), ['bad_proof'], 'kernel_judged', RUNG)

# What "optimal" rests on, at 0 with g = 0. H is [1 1; 1 1 - e]: with v = (1, -1) v'Hv = -e, and its terms have the size 4.
def flat(h, ae=(), ai=(), radius=1.0):
    return problem([0.0] * 2, h, list(ae), [0.0] * len(ae), list(ai), [0.0] * len(ai), [-1.0] * 2, [1.0] * 2, radius)


for e, report, wrong in ((0.0, 1.0, []), (2.0**-53, 1.0, []), (2.0**-50, 1.0, ['curvature']), (1.0, 1.0, ['curvature']),
                         (0.0, 2.0, ['curvature']), (2.0**-53, 2.0, ['curvature']), (-2.0**-50, 2.0, []),
                         (0.0, 3.0, ['curvature']), (0.0, None, ['curvature']), (2.0**-53, 0.0, ['curvature'])):
    expect(f'curvature {e} {report}', flat([[1.0, 1.0], [0.0, 1.0 - e]]),
           answer([0.0] * 2, [], [], [0.0] * 2, read=1.0, report=report), wrong)
saddle = [[1.0, 0.0], [0.0, -1.0]]
for name, ae, ai, y, held, wrong in (
        ('no side', [], [], [], [0.0, 0.0], ['curvature']), ('window without a multiplier', [], [], [], [0.0, 1.0], ['curvature']),
        ('window on the other', [], [], [], [1.0, 0.0], ['curvature']),
        ('row', [[1.0, 2.0]], [], [0.0], [0.0, 0.0], []), ('steep row', [[2.0, 1.0]], [], [0.0], [0.0, 0.0], ['curvature']),
        ('row along', [[0.0, 1.0]], [], [0.0], [0.0, 0.0], []),
        ('inequality without a multiplier', [], [[0.0, 1.0]], [0.0], [0.0, 0.0], ['curvature'])):
    expect(f'curvature, {name}', flat(saddle, ae, ai),
           answer([0.0] * 2, y if ae else [], y if ai else [], [0.0] * 2, held, read=1.0), wrong)
working = problem([0.0, -1.0], saddle, [], [], [[0.0, 1.0]], [0.0], [-1.0] * 2, [1.0] * 2, 1.0)
expect('curvature, inequality with a multiplier of the wrong sign', flat(saddle, (), [[0.0, 1.0]]),
       answer([0.0] * 2, [], [-1e-9], [0.0] * 2, read=1.0), ['curvature'])
expect('curvature, window', flat(saddle), answer([0.0, 1.0], [], [], [0.0] * 2, [0.0, 1.0], read=1.0), [])
cut = problem([0.0, 1e-9], saddle, [], [], [], [], [0.0] * 2, [1.0] * 2)
for sign, wrong in ((1.0, []), (-1.0, ['curvature'])):
    expect(f'curvature, bound, {sign}', cut, answer([0.0] * 2, [], [], [0.0, sign * 1e-9], read=1.0), wrong)
expect('curvature, inequality with a multiplier', working, answer([0.0] * 2, [], [1.0], [0.0] * 2, read=1.0), [])

# The second reading: an error beside one large entry that belongs to another column, row or variable.
def expect_own(name, p, r, names):
    global failed
    y = list(r['lambda_e']) + list(r['lambda_i'])
    got = p.own_terms(*map(kernel_judge.fractions, (r['x'], y, r['z'])), [v != 0 for v in r['tr_active']])
    if got != set(names):
        failed += 1
        print(f'FAILED own terms, {name}: {got}, expected {set(names)}')


big = 2.0**30
apart = problem([1e-3, big], [[1.0, 0.0], [0.0, 0.0]], [], [], [], [], [-1.0, 0.0], [1.0, 1.0])
expect_own('a free column', apart, answer([0.0, 0.0], [], [], [0.0, big]), ['stationarity'])
expect('not seen by the largest entry', apart, answer([0.0, 0.0], [], [], [0.0, big], read=1.0, report=1.0), [])
expect_own('a free column at its minimum', apart, answer([-1e-3, 0.0], [], [], [0.0, big]), [])
expect_own('at the lower side', side, answer([0.0, 0.0], [], [], [0.0, 4.0]), [])  # 2^-30 is within 1e-8
expect_own('wrong sign at a lower side', large, answer([0.0, 0.0], [], [], [0.0, 4.0]), ['sign'])
expect_own('wrong sign at an upper side', problem([1e-3], [], [], [], [], [], [0.0], [8.0]),
           answer([8.0], [], [], [0.0]), ['sign'])
expect_own('a fixed variable', problem([-5.0], [], [], [], [], [], [2.0], [2.0]), answer([2.0], [], [], [-5.0]), [])
steep = problem([-1.0, big], [], [], [], [[1.0, 0.0], [0.0, -1.0]], [1.0, 0.0], [-4.0, 0.0], [4.0, 1.0])
expect_own('rows', steep, answer([1.0, 0.0], [], [1.0, 0.0], [0.0, big]), [])
expect_own('sign of a row', steep, answer([1.0, 0.0], [], [1.0, -1e-3], [0.0, big]), ['sign'])
expect_own('a row that is not met', steep, answer([1.0 + 1e-6, 0.0], [], [1.0, 0.0], [0.0, big]), ['rows'])
expect_own('a slack row with a multiplier', steep, answer([1.0 - 1e-3, 0.0], [], [1.0, 0.0], [0.0, big]),
           ['complementarity'])
expect_own('a bound that is not met', steep, answer([1.0, -1e-6], [], [1.0, 0.0], [0.0, big]),
           ['bounds', 'complementarity', 'rows'])

# The eliminations against a definition: by a congruence with a matrix of determinant 1 the signs are known, and v is checked.
random.seed(1)
for case in range(400):
    n, m = random.randint(1, 7), random.randint(0, 3)
    d = [random.choice([1, 2, 5]) for _ in range(n)]
    if case % 4:
        d[-1] = random.choice([0, -1, Fraction(-1, 2**60), Fraction(1, 2**60)])
    low = [[1 if i == j else random.randint(-2, 2) if j < i else 0 for j in range(n)] for i in range(n)]
    h = {(i, j): sum(low[i][k] * d[k] * low[j][k] for k in range(n)) for i in range(n) for j in range(i, n)}
    h = {k: v for k, v in h.items() if v}
    # n + m variables, the last m given by the rows v_{n+i} = sum of some of the others; there H is whatever it likes.
    rows = [{n + i: 1.0, **{j: float(random.randint(-2, 2)) for j in range(n)}} for i in range(m)]
    rows = [{j: v for j, v in r.items() if v} for r in rows]
    for good, v, right in ((*curvature.curves_upwards(h), min(d) >= 0), (*curvature.eliminate(h, False), min(d) >= 0),
                           (*curvature.on_null_space(h, rows, range(n + m)), min(d) > 0)):
        shown = good or v and any(v.values()) and curvature.quadratic(h, v) <= 0
        if good != right or not shown or \
                len(curvature.lines(h)) == n and curvature.surely_positive(h) and min(d) <= 0:
            failed += 1
            print(f'FAILED curvature, case {case}: {good}, expected {right}')
    if min(d) > 0 and not curvature.surely_positive({(i, i): v for i, v in enumerate(d)}):
        failed += 1
        print('FAILED curvature, a diagonal')
# [1 1; 1 1 - e] is the convex [1 1; 1 1] up to one rounding of its entries for e <= 4 u, about: from any v that curves
# down the answer is the same. (0, 1, ...) also with a third variable that is worth nothing.
for e, beyond in ((1, False), (3, False), (5, True), (2**20, True)):
    e *= Fraction(1, 2**53)
    h = {(0, 0): Fraction(1), (0, 1): Fraction(1), (1, 1): 1 - e, (2, 2): Fraction(1)}
    for v in ({0: Fraction(1), 1: Fraction(-1)}, {0: 1 + e / 3, 1: Fraction(-1), 2: e / 2}):
        got, w = curvature.beyond_rounding(h, v)
        if got != beyond or curvature.quadratic(h, w) >= 0 or beyond and curvature.cancelled(h, w) <= curvature.U:
            failed += 1
            print(f'FAILED beyond the rounding, {float(e)}: {got}')
# Too near to singular for the first bound of surely_positive: the residual proves it; one step further nothing may.
n = 40
near = {(i, j): 1.0 for i in range(n) for j in range(i, n)}
for e, good in ((2.0**-42, True), (0.0, False), (-2.0**-42, False)):
    h = {(i, j): v + (e if i == j else 0.0) for (i, j), v in near.items()}
    if curvature.surely_positive(h) != good:
        failed += 1
        print(f'FAILED residual, {e}')
for l in (Fraction(1, 2**60), Fraction(3)):
    s = curvature.shift({(0, 0): -l, (1, 1): 4})
    if not l <= s <= l * Fraction(102, 100):
        failed += 1
        print(f'FAILED shift, {float(s)}')

# The search beside an answer: at 0 in [0, 1]^2 with g = 0 unless said.
def corner(h, g=(0.0, 0.0), ai=(), upper=1.0):
    return problem(list(g), h, [], [], list(ai), [0.0] * len(ai), [0.0] * 2, [upper] * 2)


pair = [[1.0, -2.0], [0.0, 1.0]]  # x0^2/2 - 2 x0 x1 + x1^2/2: each side alone has a positive curvature
for name, p, y, z, want in (
        ('convex', corner([[1.0, 0.0], [0.0, 1.0]]), [], [0.0, 0.0], ('convex', 'no', '', '')),
        ('strict', corner([[1.0, 0.0], [0.0, -1.0]], (0.0, 1.0)), [], [0.0, 1.0], ('strict', 'no', '', '')),
        ('one side', corner([[1.0, 0.0], [0.0, -1.0]]), [], [0.0, 0.0], ('search', 'yes', '5.000e-01', 'side 1')),
        ('two sides', corner(pair), [], [0.0, 0.0], ('search', 'yes', '3.750e-01', 'side 0 side 1')),  # at (1/2, 1)
        ('flat', corner([[0.0, -1.0], [0.0, 0.0]]), [], [0.0, 0.0], ('search', 'yes', '5.000e-01', 'side 0 side 1')),
        ('only outwards', corner([[0.0, 1.0], [0.0, 0.0]]), [], [0.0, 0.0], ('search', 'none', '', '')),
        ('row in the way', corner([[1.0, 0.0], [0.0, -1.0]], ai=[[0.0, 1.0]]), [0.0], [0.0, 0.0], ('search', 'none', '', ''))):
    got = better_point.look(p, answer([0.0] * 2, [], y, z))
    if (got[0], got[1], got[2], got[4]) != want:
        failed += 1
        print(f'FAILED search, {name}: {got}, expected {want}')

# The unscaled miss: both sides of an equality row, one side of an inequality row.
for name, p, x, miss in (('equality, below', equal, [1.0, 0.5], 0.5), ('equality, above', equal, [3.0, 0.0], 1.0),
                         ('row, inside', row, [0.0, 0.0], 0), ('row, outside', row, [4.0, 0.25], 0.25)):
    if p.row_miss(kernel_judge.fractions(x)) != miss:
        failed += 1
        print(f'FAILED miss, {name}: {p.row_miss(kernel_judge.fractions(x))}')

print('FAILED' if failed else 'passed')
sys.exit(1 if failed else 0)

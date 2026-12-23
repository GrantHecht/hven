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


def expect(name, p, r, wrong, arm='kernel'):
    global failed
    got = kernel_judge.check(p, arm, r)[0]
    if got != wrong:
        failed += 1
        print(f'FAILED {name}: {got}, expected {wrong}')


# min -2 x0 - x1, x0 + x1 <= 4 on [-10, 10]^2, and min x0 + 3 x1, x0 + x1 = 2 on [0, 10]^2.
row = problem([-2.0, -1.0], [], [], [], [[1.0, 1.0]], [4.0], [-10.0] * 2, [10.0] * 2)
expect('row', row, answer([10.0, -6.0], [], [1.0], [-1.0, 0.0], read=1.0), [])
expect('row, sign of z', row, answer([10.0, -6.0], [], [1.0], [1.0, 0.0], read=1.0), ['not_first_order'])
expect('row, sign of lambda', row, answer([10.0, -6.0], [], [-1.0], [-3.0, -2.0], read=1.0),
       ['not_first_order'])
expect('row, not met', row, answer([10.0, -5.0], [], [1.0], [-1.0, 0.0], read=1.0), ['not_first_order'])
expect('row, not working', row, answer([10.0, -7.0], [], [1.0], [-1.0, 0.0], read=1.0),
       ['not_first_order'])
expect('row, reading', row, answer([10.0, -6.0], [], [1.0], [-1.0, 0.0]), ['wrong_reading'])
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
    expect(f'zero, {b}, {holds}, not compared', ends, r, [], arm='kernel_plain')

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
        ('no side', [], [], [], [0.0, 0.0], ['curvature']), ('window', [], [], [], [0.0, 1.0], []),
        ('window on the other', [], [], [], [1.0, 0.0], ['curvature']),
        ('row', [[1.0, 2.0]], [], [0.0], [0.0, 0.0], []), ('steep row', [[2.0, 1.0]], [], [0.0], [0.0, 0.0], ['curvature']),
        ('row along', [[0.0, 1.0]], [], [0.0], [0.0, 0.0], []),
        ('inequality without a multiplier', [], [[0.0, 1.0]], [0.0], [0.0, 0.0], ['curvature'])):
    expect(f'curvature, {name}', flat(saddle, ae, ai),
           answer([0.0] * 2, y if ae else [], y if ai else [], [0.0] * 2, held, read=1.0), wrong)
working = problem([0.0, -1.0], saddle, [], [], [[0.0, 1.0]], [0.0], [-1.0] * 2, [1.0] * 2, 1.0)
expect('curvature, inequality with a multiplier', working, answer([0.0] * 2, [], [1.0], [0.0] * 2, read=1.0), [])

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

# The unscaled miss: both sides of an equality row, one side of an inequality row.
for name, p, x, miss in (('equality, below', equal, [1.0, 0.5], 0.5), ('equality, above', equal, [3.0, 0.0], 1.0),
                         ('row, inside', row, [0.0, 0.0], 0), ('row, outside', row, [4.0, 0.25], 0.25)):
    if p.row_miss(kernel_judge.fractions(x)) != miss:
        failed += 1
        print(f'FAILED miss, {name}: {p.row_miss(kernel_judge.fractions(x))}')

print('FAILED' if failed else 'passed')
sys.exit(1 if failed else 0)

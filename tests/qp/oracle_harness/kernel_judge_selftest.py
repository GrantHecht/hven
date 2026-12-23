#!/usr/bin/env python3
"""Tests of kernel_judge.py's checks: for each class that must stay empty a right answer, which it
passes, and the same with one thing wrong, which it names. Standard library only.

usage: kernel_judge_selftest.py"""
import os
import sys
import tempfile

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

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


def answer(x, le, li, z, held=None, read=0.0, holds=1.0):
    return {'status': 'optimal', 'x': x, 'lambda_e': le, 'lambda_i': li, 'z': z,
            'tr_active': held or [0.0] * len(x), 's': {}, 'k': {'zero_last_read': read, 'against_zero': holds}}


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

# The unscaled miss: both sides of an equality row, one side of an inequality row.
for name, p, x, miss in (('equality, below', equal, [1.0, 0.5], 0.5), ('equality, above', equal, [3.0, 0.0], 1.0),
                         ('row, inside', row, [0.0, 0.0], 0), ('row, outside', row, [4.0, 0.25], 0.25)):
    if p.row_miss(kernel_judge.fractions(x)) != miss:
        failed += 1
        print(f'FAILED miss, {name}: {p.row_miss(kernel_judge.fractions(x))}')

print('FAILED' if failed else 'passed')
sys.exit(1 if failed else 0)

#!/usr/bin/env python3
"""Replays QP dumps under the active-set kernel's arms and checks its answers (README.md, "The kernel
arms"). Python's standard library only. Every number is recomputed from the dump's text and the
result file in rational arithmetic, without a rounding and without the library: the solver's own
certificate, its counters and its proofs are claims here. There is no oracle: whether a problem is
infeasible or a point optimal is judge.py's question.

usage: kernel_judge.py run   REPLAY LISTFILE CORPUSROOT RUNDIR [--arms A,..] [--cap S]
       kernel_judge.py judge LISTFILE CORPUSROOT RUNDIR [--lifted IDS] [--rows OUT.tsv]

run    one process at a time, one per (QP, arm), each with a wall-clock cap; a result that exists is
       kept. run_pool.py with QPH_PER_ARM=1 writes the same files, pinned and co-run.
judge  prints the tables; the exit code is 1 if a class that must be empty is not.
LISTFILE: one dump per line, its path below CORPUSROOT. A main subproblem is one whose file name
ends in `_main.txt`, as the library writes it, and that is not of a restoration (`_d1_`).
IDS lists the main subproblems that carry the extra variables of a quasi-Newton Hessian; they get a
column of their own. "Given" counts the answers of the kernel, "given and accepted" those that the SQP
driver would use at its default tolerances: optimal, infeasible, and an inexact one with the verdict
that the arm has taken from the library.

Classes that must be empty (arms kernel, kernel_plain and kernel_judged):
  bad_proof       "infeasible" with bounds that do not cross and without a y that proves it, exactly;
                  or a word on whether the proof needs the trust radius that is not true of this y
  not_first_order "optimal" with a row, a bound, a sign, a complementarity or the stationarity of the
                  returned multipliers off by more than 1e-6 of its scale
  curvature       "optimal" and H is not what `k report` says. Report 0, convex by its entries, and 2,
                  positive definite on the null space of the sides that hold: any vector v there with
                  v'Hv <= 0 (0: < 0), for both claims are exact. The sides that hold are the equality rows,
                  the fixed variables and the sides whose multiplier is not 0 and has the right sign; that of
                  a side of the trust radius is formed anew from the other terms. Report 1, declared
                  convex by the caller: a v with v'Hv < 0 beyond the rounding of H, that is, such that no
                  change of each entry by at most its own rounding makes H positive semidefinite
  above_zero      0 is in the box and meets every row exactly, and the model at the answer is above
                  its value there (only an answer to be compared with 0)
  above_allowance 0 misses a row within the tolerance, the answer claims to hold the comparison, and
                  the model is above what the closing of the rows can cost (only such an answer)
  wrong_reading   the arm and this file differ on whether the answer was read against 0: it is to be if
                  0 is near enough and the answer is one to be compared with 0
  let_go          `signs_freed_at` is there and `signs_freed` is not 1, or the other way round; or a
                  variable that it names is not exactly on a side of the box with the trust radius, has
                  a multiplier, or what the other terms leave over there, r_j, has the right sign, beyond its
                  rounding e_j; or |r_j| - e_j is above the limit of the arm: 10 times the optimality
                  tolerance, times the largest entry of g and H x, at least 1, with its rounding.
                  Or all of them together could still gain more than a tenth of the decrease D of the
                  model from 0 to x: sum (|r_j| - e_j) way_j > 0.1 D, with way_j the way to the other side.
                  Where the answer is not to be compared with 0, the price of closing the rows is part of D.
                  The arm rounds its sum up and D down, so it needs no more than e_j. What is not seen: a
                  rule broken by less than 2 sum e_j way_j, or on one side alone by less than 2 e_j and the
                  rounding of the limit
To be compared with 0 are all answers of kernel, none of kernel_plain, and those of kernel_judged except
for an elastic rung: compares_with_zero(). One table counts the answers judged with and without it.
Declared convex, and indefinite, but positive semidefinite after such a change: counted and listed, no
error. With l the smallest shift that makes H + l I positive semidefinite, and far_j the distance from
x_j to the further side of the box with the trust radius, no point of the box is better by more than
l/2 sum_j far_j^2, beside the allowance of first order. "Open": over the limit of the work, listed too.
A second reading, of the "optimal" of every arm and of the walk, decides nothing. It is counted by the
folder of the dump. The classes above divide an error by the largest entry of a vector, so that one
large entry elsewhere hides it; here each error stands beside its own terms:
  stationarity, sign  of column j, with r = g + H x + A'y: beyond the rounding of its k terms, that is
                      (k + 2) 2^-53 m, more than 10 optimality_tol max(1, m), m = |g_j| + (|H||x|)_j +
                      (|A|'|y|)_j. Of a variable that is held, only the part of r_j that has the wrong
                      sign for the nearer side. The sign of a row's y is read against max(1, |y_i|)
  complementarity     the sum of the products of multiplier and distance is more than 100 feasibility_tol
  rows, bounds        a miss of more than feasibility_tol + gamma_(n+1) (|a|'|x| + |b|) + (n + |a|_1) eta,
                      or + gamma_1 |x_j|, with n the entries of the row, eta the smallest double
To be looked at one by one: an "infeasible" where another arm, or the solve the dump was taken from,
has a point within 1e-6 of the rows and the box. The proof excludes a feasible point; it does not
exclude one that violates something by a little."""
import argparse
import collections
import math
import os
import subprocess
import sys
from fractions import Fraction as F

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

import curvature
import qpio

TOL = F(1, 10**6)
NLP_TOL = 1e-6  # what the arm hands over (qp_oracle_replay.cpp)
MANY = 200      # basic structurals from which on a basis is as a rule not certified
KERNEL = ('kernel', 'kernel_plain', 'kernel_judged')
VERDICT = ('accepted', 'refused, sign', 'refused, reading', 'refused, curvature')  # QpInexactVerdict
WRONG = ('bad_proof', 'not_first_order', 'curvature', 'above_zero', 'above_allowance', 'wrong_reading',
         'let_go')
OWN = ('stationarity', 'sign', 'complementarity', 'rows', 'bounds')
ZERO = ('zero_read', 'zero_failed', 'zero_failed_convex', 'zero_repaired', 'zero_given_unproved',
        'zero_failed_again', 'zero_repeat_no_point', 'zero_repeat_infeasible', 'zero_repeat_refused')


class Exact:
    """The problem of a dump in fractions; None is an absent bound."""

    def __init__(self, path):
        self.name = os.path.basename(path)
        q = qpio.parse_dump(path)
        self.n, self.me, self.mi = q.n, q.me, q.mi

        def vec(name):
            return [float(v) for v in q.sections[name][1]]

        def mat(name):
            entries = (line.split() for line in q.sections[name][1])
            return [(int(i), int(j), F(float(v))) for i, j, v in entries if float(v) != 0.0]

        self.g = [F(v) for v in vec('g')]
        self.h = mat('H')
        self.h_upper = {(i, j): float(v) for i, j, v in self.h}
        self.h += [(j, i, v) for i, j, v in self.h if i != j]
        self.rows = mat('Ae') + [(q.me + i, j, v) for i, j, v in mat('Ai')]
        self.b = [F(v) for v in vec('be') + vec('bi')]
        inf = q.infinite_bound
        self.lower = [None if v <= -inf else F(v) for v in vec('lower')]
        self.upper = [None if v >= inf else F(v) for v in vec('upper')]
        r = q.overrides[0] if math.isfinite(q.overrides[0]) else q.opts[8]
        self.radius = F(r) if math.isfinite(r) else None
        self.feasibility_tol = 1e-9 if q.external else q.opts[2]
        self.optimality_tol = 1e-9 if q.external else q.opts[3]
        self.lo, self.up = list(self.lower), list(self.upper)
        if self.radius is not None:
            seed = vec('seed_x') if q.has_seed else [0.0] * q.n
            for j, s in enumerate(seed):
                c = F(s)
                if self.lower[j] is not None:
                    c = max(c, self.lower[j])
                if self.upper[j] is not None:
                    c = min(c, self.upper[j])
                lo, up = c - self.radius, c + self.radius
                self.lo[j] = lo if self.lo[j] is None else max(lo, self.lo[j])
                self.up[j] = up if self.up[j] is None else min(up, self.up[j])
        self.row_norm = [F(0)] * (q.me + q.mi)
        for i, _, v in self.rows:
            self.row_norm[i] += abs(v)
        self.crossed = any(lo is not None and up is not None and lo > up
                           for lo, up in zip(self.lo, self.up))
        self.x_final = vec('x_final')

    def times(self, x):
        out = [F(0)] * (self.me + self.mi)
        for i, j, v in self.rows:
            out[i] += v * x[j]
        return out

    def transposed(self, y):
        out = [F(0)] * self.n
        for i, j, v in self.rows:
            out[j] += v * y[i]
        return out

    def curved(self, x):
        out = [F(0)] * self.n
        for i, j, v in self.h:
            out[i] += v * x[j]
        return out

    def value(self, x):
        return sum(((g + hx / 2) * v for g, hx, v in zip(self.g, self.curved(x), x)), F(0))

    def violation(self, x):
        """The largest violation of a row or a side of the box over its scale, and unscaled."""
        size = max([F(1)] + [abs(v) for v in x])
        rel = plain = F(0)
        for i, v in enumerate(self.times(x)):
            miss = v - self.b[i]
            miss = abs(miss) if i < self.me else max(miss, F(0))
            plain = max(plain, miss)
            rel = max(rel, miss / max(F(1), abs(self.b[i]), self.row_norm[i] * size))
        for v, lo, up in zip(x, self.lo, self.up):
            miss = max(F(0), F(0) if lo is None else lo - v, F(0) if up is None else v - up)
            plain = max(plain, miss)
            rel = max(rel, miss / size)
        return rel, plain

    def row_miss(self, x):
        """The largest amount by which x misses a row, unscaled."""
        return max((abs(v - b) if i < self.me else max(v - b, F(0))
                    for i, (v, b) in enumerate(zip(self.times(x), self.b))), default=F(0))

    def proves_infeasible(self, y, radius=True):
        """min over the box of (A'y)'x > b'y, with y >= 0 on the inequality rows. The box is cut by
        the radius, or not."""
        if len(y) != self.me + self.mi or any(v < 0 for v in y[self.me:]):
            return False
        least = -sum((b * v for b, v in zip(self.b, y)), F(0))
        box = (self.lo, self.up) if radius else (self.lower, self.upper)
        for w, lo, up in zip(self.transposed(y), *box):
            if w != 0:
                side = lo if w > 0 else up
                if side is None:
                    return False
                least += w * side
        return least > 0

    def first_order(self, x, y, z, held):
        """The errors of the point with its own multipliers, over their scales. `held`: the window
        holds the variable, and what the other terms leave over is its multiplier."""
        size = max([F(1)] + [abs(v) for v in x])
        hx = self.curved(x)
        scale = max([F(1)] + [abs(v) for v in self.g] + [abs(v) for v in hx])
        ax = self.times(x)
        sign = compl = stat = F(0)
        for i in range(self.me, self.me + self.mi):
            sign = max(sign, -y[i])
            slack = max(self.b[i] - ax[i], F(0)) / max(F(1), abs(self.b[i]), self.row_norm[i] * size)
            compl = max(compl, min(abs(y[i]) / scale, slack))
        for j, aty in enumerate(self.transposed(y)):
            rest = self.g[j] + hx[j] + aty
            dual = rest if held[j] else z[j]
            stat = max(stat, abs(rest - dual))
            side = self.lo[j] if dual > 0 else self.up[j]
            if dual != 0:
                away = F(1) if side is None else abs(x[j] - side) / size
                compl = max(compl, min(abs(dual) / scale, away))
        return {'feasibility': self.violation(x)[0], 'sign': sign / scale, 'complementarity': compl,
                'stationarity': stat / scale}

    def slopes(self, x, y):
        """By column: |g_j| + (|H||x|)_j + (|A|'|y|)_j, and the rounding of g + H x + A'y in double. With k
        products no term is rounded more than k + 1 times, in any order of the sum, with or without a fused
        product: (1 + u)^(k + 1) - 1 <= (k + 2) u for k < 9e7. Each product can also lose eta / 2."""
        size, count = [abs(v) for v in self.g], [2] * self.n
        for i, j, v in self.h:
            size[i] += abs(v * x[j])
            count[i] += 1
        for i, j, v in self.rows:
            size[j] += abs(v * y[i])
            count[j] += 1
        return size, [k * (F(1, 2**53) * s + F(1, 2**1074)) for k, s in zip(count, size)]

    def own_terms(self, x, y, z, held):
        """What fails when each error is read against its own terms, a set of names of OWN."""
        u, eta, fails = F(1, 2**53), F(1, 2**1074), set()
        slope, rounding = self.slopes(x, y)
        size, entries = [abs(b) for b in self.b], [1] * len(self.b)
        for i, j, v in self.rows:
            size[i] += abs(v * x[j])
            entries[i] += 1
        tol, gap = 10 * F(self.optimality_tol), F(0)
        rest = [g + h + a for g, h, a in zip(self.g, self.curved(x), self.transposed(y))]
        for j, (v, lo, up) in enumerate(zip(x, self.lo, self.up)):
            away = [None if lo is None else abs(v - lo), None if up is None else abs(up - v)]
            near = min((a for a in away if a is not None), default=F(0))
            low = away[0] == near
            for miss in (F(0) if lo is None else lo - v, F(0) if up is None else v - up):
                if miss > F(self.feasibility_tol) + u / (1 - u) * abs(v):
                    fails.add('bounds')
            if lo == up and lo is not None:
                continue
            fixed = held[j] or z[j] != 0 or v in (lo, up)
            miss = abs(rest[j]) if not fixed else -rest[j] if low else rest[j]
            if miss - rounding[j] > tol * max(F(1), slope[j]):
                fails.add('sign' if fixed else 'stationarity')
            gap += abs(rest[j] if held[j] else z[j]) * near
        for i, ax in enumerate(self.times(x)):
            miss = abs(ax - self.b[i]) if i < self.me else ax - self.b[i]
            share = entries[i] * u
            if miss > (F(self.feasibility_tol) + share / (1 - share) * size[i] +
                       (entries[i] - 1 + self.row_norm[i]) * eta):
                fails.add('rows')
            if i >= self.me:
                if -y[i] > tol * max(F(1), abs(y[i])):
                    fails.add('sign')
                gap += max(y[i], F(0)) * max(-miss, F(0))
        if gap > 100 * F(self.feasibility_tol):
            fails.add('complementarity')
        return fails

    def zero(self):
        """Whether 0 is in the real box, and the largest amount by which it misses a row."""
        inside = all((lo is None or lo <= 0) and (up is None or up >= 0)
                     for lo, up in zip(self.lower, self.upper))
        missed = [abs(b) for b in self.b[:self.me]] + [max(F(0), -b) for b in self.b[self.me:]]
        return inside, max(missed, default=F(0))

    def allowance(self, y):
        return sum((max(F(0), -v * b) if i < self.me else max(F(0), v) * max(F(0), -b)
                    for i, (v, b) in enumerate(zip(y, self.b))), F(0))


def fractions(v):
    return [F(float(e)) for e in v]


def finite(v):
    return all(math.isfinite(e) for e in v)


def holding(p, r, x, y, z):
    """The rows and the free variables that are left if every side goes whose multiplier is 0 or has the
    wrong sign. A side of the trust radius has no multiplier in the answer: it is what the other terms
    leave over, exactly."""
    rest = None
    if any(r['tr_active']):
        rest = [g + h + a for g, h, a in zip(p.g, p.curved(x), p.transposed(y))]
    free = []
    for j, (lo, up) in enumerate(zip(p.lo, p.up)):
        if lo is not None and lo == up:
            continue
        dual = rest[j] if r['tr_active'][j] else z[j]
        at_lower = up is None or lo is not None and abs(x[j] - lo) <= abs(up - x[j])
        if not (dual > 0 if at_lower else dual < 0):
            free.append(j)
    rows = [{} for _ in y]
    for i, j, v in p.rows:
        rows[i][j] = float(v)
    return [a for i, a in enumerate(rows) if i < p.me or y[i] > 0], free


def second_order(p, r, x, y, z):
    """What `optimal` rests on: (the name for the table, whether it is wrong, a line for the list)."""
    report = r['k'].get('report')
    name = {0.0: 'convex by its entries', 1.0: 'declared convex', 2.0: 'certified strict'}.get(report)
    if name is None:
        return 'no ground', True, ''
    if report == 2.0:
        good, v = curvature.on_null_space(p.h_upper, *holding(p, r, x, y, z))
    else:
        good, v = curvature.curves_upwards(p.h_upper)
    if good is not False:
        return f'{name}: {"holds" if good else "open"}', False, '' if good else 'over the limit of the work'
    beyond, v = curvature.beyond_rounding(p.h_upper, v) if report == 1.0 else (True, v)
    line = f'v\'Hv = -{float(curvature.cancelled(p.h_upper, v)):.2e} of the size of its terms'
    if beyond is None:
        return f'{name}: indefinite, open whether beyond the rounding of H', False, line
    if beyond:
        return f'{name}: does not hold', True, line
    shift = curvature.shift(p.h_upper)
    named = {j for e in p.h_upper for j in e}
    far = [None if p.lo[j] is None or p.up[j] is None else max(x[j] - p.lo[j], p.up[j] - x[j]) for j in named]
    cost = math.inf if None in far else float(shift / 2 * sum(w * w for w in far))
    return (f'{name}: only up to the rounding of H', False,
            f'{line}, shift {float(shift):.2e}, costs at most {cost:.2e}, value {float(p.value(x)):.3e}')


def compares_with_zero(arm, name):
    """Whether the arm compares its answer to this dump with x = 0, by the rule of qp_oracle_replay.cpp. An
    elastic rung has a digit after the last `_rung` of its name; `_rung_algebra` is none."""
    _, tag, rest = name.rpartition('_rung')
    rung = tag != '' and rest[:1] in tuple('0123456789')
    return arm == 'kernel' or arm == 'kernel_judged' and not rung


def inwards(lo, up):
    """The sides as the arm has them: one of the trust radius is the next double inside. A bound is one."""
    a, b = float(lo), float(up)
    return (F(a if a >= lo else math.nextafter(a, math.inf)), F(b if b <= up else math.nextafter(b, -math.inf)))


def let_go(p, compared, r, x, y, z):
    """Whether the variables whose side was let go are as the arm's rule wants them."""
    named = [int(j) for j in r.get('signs_freed_at', [])]
    if (r['k'].get('signs_freed', 0) == 1.0) != bool(named):
        return False
    if not named:
        return True
    curved = p.curved(x)
    rest = [g + h + a for g, h, a in zip(p.g, curved, p.transposed(y))]
    # An infinite way is an infinite gain.
    if any(p.lo[j] is None or p.up[j] is None for j in named):
        return False
    side = {j: inwards(p.lo[j], p.up[j]) for j in named}
    rounding = p.slopes(x, y)[1]
    # The arm tests |z_j| / scale <= 10 tol in double, with the scale from its own H x.
    scale = max([F(1)] + [abs(v) for v in p.g] +
                [abs(v) + e for v, e in zip(curved, p.slopes(x, [F(0)] * len(y))[1])])
    limit = F(10 * p.optimality_tol) * (1 + F(1, 2**52)) * scale
    if not all(z[j] == 0 and abs(rest[j]) - rounding[j] <= limit and
               (x[j] == side[j][0] and rest[j] < rounding[j] or x[j] == side[j][1] and -rest[j] < rounding[j])
               for j in named):
        return False
    gain = sum((max(F(0), abs(rest[j]) - rounding[j]) * (side[j][1] - side[j][0]) for j in named), F(0))
    decrease = (F(0) if compared else p.allowance(y)) - p.value(x)
    return decrease > 0 and gain <= F(0.1) * decrease


def check(p, arm, r):
    """The wrong classes of one result, and the numbers for the tables."""
    wrong, facts = [], {}
    status, k = r.get('status', 'other'), r['k']
    if status == 'infeasible':
        y = list(r.get('proof_e', [])) + list(r.get('proof_i', []))
        good = bool(y) and finite(y)
        proved = p.crossed or good and p.proves_infeasible(fractions(y))
        without = p.crossed or good and p.proves_infeasible(fractions(y), radius=False)
        said = k.get('proof_without_radius')  # not in files of an earlier version
        if not proved or said not in (None, float(without)):
            wrong.append('bad_proof')
    if status not in ('optimal', 'inexact'):
        return wrong, facts
    given = [r['x'], list(r['lambda_e']) + list(r['lambda_i']), r['z']]
    if [len(v) for v in given] != [p.n, p.me + p.mi, p.n] or not all(finite(v) for v in given):
        return ['not_first_order'], facts
    x, y, z = map(fractions, given)
    errors = p.first_order(x, y, z, [v != 0 for v in r['tr_active']])
    facts['error'] = max(errors, key=errors.get), float(max(errors.values()))
    if status == 'optimal' and max(errors.values()) > TOL:
        wrong.append('not_first_order')
    facts['value'] = p.value(x)
    if status == 'optimal':
        facts['second order'], bad, facts['curvature'] = second_order(p, r, x, y, z)
        if bad:
            wrong.append('curvature')
    facts['compared'] = compares_with_zero(arm, p.name)
    if not let_go(p, facts['compared'], r, x, y, z):
        wrong.append('let_go')
    inside, missed = p.zero()
    near = facts['compared'] and inside and missed <= F(max(p.feasibility_tol, NLP_TOL))
    if near != (k.get('zero_last_read') == 1.0):
        wrong.append('wrong_reading')
    if near:
        above = facts['value'] - p.allowance(y)
        facts['above'] = float(above)
        if above > 0 and missed == 0:
            wrong.append('above_zero')
        elif above > 0 and k.get('against_zero') == 1.0:
            wrong.append('above_allowance')
    return wrong, facts


class Table:
    """Counts by name, main subproblems, the lifted ones among them and the others apart, the first and
    the last with and without a radius."""

    def __init__(self):
        self.count = collections.defaultdict(lambda: [0] * 6)

    def add(self, name, column, by=1):
        self.count[name][0] += by
        self.count[name][column] += by

    def show(self, title, names=None):
        print(f'\n{title}\n\n| | all | main, radius | main, no radius | other, radius | '
              'other, no radius | main, lifted |')
        print('|---|---:|---:|---:|---:|---:|---:|')
        for name in sorted(self.count) if names is None else names:
            print('| ' + ' | '.join([name] + [str(v) for v in self.count[name]]) + ' |')


def size_class(missed):
    if missed == 0:
        return 'every row met at 0'
    for e in (-15, -12, -9, -8, -7, -6):
        if missed <= 10.0**e:
            return f'missed by at most 1e{e:03d}'
    return 'missed by more'


def load(rundir, i, arm):
    path = os.path.join(rundir, i, arm + '.res')
    if os.path.exists(path):
        return qpio.load_result(path)
    rc = os.path.join(rundir, i, 'rc_' + arm)
    if not os.path.exists(rc):
        return None
    code = open(rc).read().split()[0]
    return {'k': {}, 's': {}, 'status': 'time' if code == '124' else 'no result, exit code ' + code}


def judge(args):
    outcome, wrong, against, compared = ({a: Table() for a in KERNEL} for _ in range(4))
    zero, sizes = Table(), Table()
    largest = collections.defaultdict(float)
    urgent, lost, listed, rows = [], [], [], []
    work = {a: [] for a in KERNEL}
    misses = {a: [] for a in KERNEL}
    own, below = collections.defaultdict(collections.Counter), []
    lifted = {s.strip() for s in open(args.lifted)} if args.lifted else set()
    for i in [s.strip() for s in open(args.list) if s.strip()]:
        results = {a: load(args.rundir, i, a) for a in ('base', 'wit', 'ipqp', 'ssn') + KERNEL}
        results = {a: r for a, r in results.items() if r is not None}
        if not any(a in results for a in KERNEL):
            continue
        p = Exact(os.path.join(args.root, i))
        column = (1 if i.endswith('_main.txt') and '_d1_' not in i else 3) + (p.radius is None)
        column = 5 if i in lifted else column
        points = {a: r['x'] for a, r in results.items()
                  if r['status'] in ('optimal', 'inexact') and len(r['x']) == p.n and finite(r['x'])}
        if finite(p.x_final):
            points['the recorded solve'] = p.x_final
        near = {}
        for a, x in points.items():
            rel, plain = p.violation(fractions(x))
            if rel <= TOL:
                near[a] = (float(plain), p.value(fractions(x)))
        base = results.get('base', {}).get('status', 'not run')
        for a, r in results.items():
            if r['status'] == 'optimal' and a in ('base',) + KERNEL:
                given = [r['x'], list(r['lambda_e']) + list(r['lambda_i']), r['z']]
                if [len(v) for v in given] == [p.n, p.me + p.mi, p.n] and all(finite(v) for v in given):
                    fails = p.own_terms(*map(fractions, given), [v != 0 for v in r['tr_active']])
                    cell = own[a, os.path.dirname(i)]
                    cell['answers'] += 1
                    cell['any'] += bool(fails)
                    cell.update(fails)
                    if fails:
                        below.append(f'{a} {", ".join(n for n in OWN if n in fails)}: {i}')
        for arm in KERNEL:
            if arm not in results:
                continue
            r = results[arm]
            k, status = r['k'], r['status']
            t = outcome[arm]
            t.add('asked', column)
            given = status in ('optimal', 'inexact', 'infeasible')
            t.add('given' if given else 'not given', column)
            if status == 'inexact':
                v = VERDICT[int(k['driver_verdict'])]
                t.add(f'inexact, the driver: {v}', column)
                given = v == 'accepted'
            t.add('given and accepted', column, int(given))
            if given and status != 'infeasible' and finite(r['x']):
                misses[arm].append((float(p.row_miss(fractions(r['x']))), status, i))
            t.add(status + (': ' + r['reason'] if r.get('reason') else ''), column)
            t.add('inexact: sides let go', column, int(status == 'inexact' and k.get('signs_freed', 0) == 1.0))
            bad, facts = check(p, arm, r)
            if 'second order' in facts:
                t.add('optimal, ' + facts['second order'], column)
                if facts['curvature']:
                    listed.append(f'{arm} {facts["second order"]}: {facts["curvature"]}: {i}')
            if 'compared' in facts:
                compared[arm].add('with' if facts['compared'] else 'without', column)
            for w in bad:
                wrong[arm].add(w, column)
                listed.append(f'{arm} {w} {i} {facts.get("error", "")} {facts.get("above", "")}')
            against[arm].add(f'walk {base}, kernel {status}', column)
            if status == 'infeasible':
                t.add({1.0: 'infeasible: also without the radius', 0.0: 'infeasible: proof needs the radius'}
                      .get(k.get('proof_without_radius'), 'infeasible: radius not told'), column)
                urgent += [f'{arm}: {a} has a point that violates by {plain:.1e}: {i}'
                           for a, (plain, _) in near.items()]
            solved = [a for a in results if a not in KERNEL and results[a]['status'] == 'optimal']
            if status == 'refused' and solved:
                lost.append(f'{arm} {r["reason"]}, optimal in {", ".join(solved)}'
                            f'{", which has a point within 1e-6" if set(solved) & set(near) else ""}: {i}')
            if status in ('optimal', 'inexact') and base in ('optimal', 'inexact'):
                w = results['base']['k']
                work[arm].append([k['minors'], w['minors'], k['facts'], w['facts']])
            if status == 'optimal' and near and 'value' in facts:
                a, (_, v) = min(near.items(), key=lambda e: e[1][1])
                gap = float(facts['value'] - v)
                side = 'above' if gap > 1e-6 * max(1.0, abs(float(v))) else 'not above'
                kind = 'quadratic' if p.h else 'linear'
                against[arm].add(f'{kind}: optimal, {side} the best point of the others', column)
                if side == 'above':
                    listed.append(f'{arm} {kind} above {a} by {gap:.3e} (its value {float(v):.3e}): {i}')
            if k.get('basic_structurals', 0) > MANY:
                sizes.add(f'{arm}: more than {MANY} basic structurals', column)
                if k['basis_evidence'] == 0 and status in ('optimal', 'inexact'):
                    sizes.add(f'{arm}: more than {MANY}, {status}, basis not certified', column)
            if arm == 'kernel':
                _, missed = p.zero()
                for name in ZERO:
                    zero.add(name, column, int(k.get(name, 0)))
                    if name != 'zero_failed_convex' and k.get(name, 0):
                        zero.add(f'{name}, {size_class(missed)}', column)
                if k.get('zero_failed', 0):
                    first = k['zero_first_excess']
                    last = k['zero_value_hi'] - k['zero_allowance']
                    listed.append(f'kernel: comparison with 0 failed by {first:.3e}, 0 misses '
                                  f'{float(missed):.1e}, then {status} {r.get("reason", "")} by '
                                  f'{last:.3e}: {i}')
                    largest['first'] = max(largest['first'], first)
                    if k.get('zero_given_unproved', 0):
                        largest['given'] = max(largest['given'], last)
            rows.append([i, arm, p.n, p.me, p.mi, 'inf' if p.radius is None else float(p.radius), status,
                         r.get('reason', ''), ','.join(bad), k.get('kernel_status', ''),
                         r['s'].get('kernel_reason', ''), *facts.get('error', ('', '')),
                         facts.get('above', '')] +
                        [k.get(c, '') for c in ('solves', 'minors', 'start', 'report', 'basis_evidence',
                                                'basic_structurals', 'superbasics', 'zero_missed',
                                                'zero_first_excess', 'facts', 'driver_verdict')] + [base])
    for arm in KERNEL:
        c = outcome[arm].count
        if not c:
            continue
        first = ['asked', 'given', 'given and accepted', 'not given']
        outcome[arm].show(f'## {arm}: asked, given, not given and why', first + sorted(set(c) - set(first)))
        wrong[arm].show(f'## {arm}: wrong, must be 0', WRONG)
        compared[arm].show(f'## {arm}: answers judged with and without the comparison with 0', ('with', 'without'))
        against[arm].show(f'## {arm} against the other arms')
        print(f'\n## {arm}: work, {len(work[arm])} QPs where the walk gave a point too\n')
        print('| | kernel | walk | kernel less | the same | kernel more |\n|---|---:|---:|---:|---:|---:|')
        for name, c in (('iterations', 0), ('factorizations', 2)):
            a, b = [w[c] for w in work[arm]], [w[c + 1] for w in work[arm]]
            print(f'| {name}, sum | {sum(a):.0f} | {sum(b):.0f} | {sum(x < y for x, y in zip(a, b))} | '
                  f'{sum(x == y for x, y in zip(a, b))} | {sum(x > y for x, y in zip(a, b))} |')
        print(f'\n## {arm}: the largest miss of a row, unscaled, by the points that the driver takes\n')
        for status in ('optimal', 'inexact'):
            m = sorted((e for e in misses[arm] if e[1] == status), reverse=True)
            print(f'- {status}: {len(m)} points, {sum(e[0] > NLP_TOL for e in m)} of them miss a row by '
                  f'more than {NLP_TOL:g}; the largest: '
                  + ('; '.join(f'{e[0]:.3e} {e[2]}' for e in m[:5]) or 'none'))
    zero.show('## kernel: the comparison with 0')
    print(f'\nLargest amount: of a first answer {largest["first"]:.3e}, of a second one that was given '
          f'all the same {largest["given"]:.3e}')
    sizes.show('## Size of the basis')
    print(f'\n## "Infeasible" where a point is near: {len(urgent)}\n')
    print('\n'.join(urgent))
    print(f'\n## No answer where another arm says optimal: {len(lost)}\n')
    print('\n'.join(lost))
    print(f'\n## One by one: {len(listed)}\n')
    print('\n'.join(listed))
    print('\n## "Optimal" read against its own terms: decides nothing\n')
    print('| arm | folder | answers | fail | ' + ' | '.join(OWN) + ' |\n|---|---|' + '---:|' * (len(OWN) + 2))
    total = collections.defaultdict(collections.Counter)
    for (a, folder), c in own.items():
        total[a, 'all'].update(c)
    shown = {k: c for k, c in own.items() if c['any']}
    for (a, folder), c in sorted(total.items()) + sorted(shown.items()):
        print(f'| {a} | {folder} | ' + ' | '.join(str(c[n]) for n in ('answers', 'any') + OWN) + ' |')
    print('\n' + '\n'.join(below))
    if args.rows:
        with open(args.rows, 'w') as f:
            f.write('\t'.join(['id', 'arm', 'n', 'me', 'mi', 'radius', 'status', 'reason', 'wrong',
                               'kernel_status', 'kernel_reason', 'worst', 'worst_error', 'above_zero',
                               'solves', 'iterations', 'start', 'report', 'basis_evidence',
                               'basic_structurals', 'superbasics', 'zero_missed', 'zero_first_excess',
                               'factorizations', 'driver_verdict', 'walk']) + '\n')
            f.writelines('\t'.join(map(str, row)) + '\n' for row in rows)
    return 1 if any(wrong[a].count[w][0] for a in KERNEL for w in WRONG) else 0


def run(args):
    env = dict(os.environ, MKL_NUM_THREADS='1', OMP_NUM_THREADS='1', VECLIB_MAXIMUM_THREADS='1')
    for i in [s.strip() for s in open(args.list) if s.strip()]:
        out = os.path.join(args.rundir, i)
        os.makedirs(out, exist_ok=True)
        for arm in args.arms.split(','):
            if any(os.path.exists(os.path.join(out, f)) for f in (arm + '.res', 'rc_' + arm)):
                continue
            try:
                code = subprocess.run([args.replay, os.path.join(args.root, i), out, arm], env=env,
                                      timeout=args.cap).returncode
            except subprocess.TimeoutExpired:
                code = 124
            with open(os.path.join(out, 'rc_' + arm), 'w') as f:
                f.write(f'{code}\n')
            if code != 0:
                print(f'{i} {arm} rc={code}', flush=True)
    return 0


def main():
    a = argparse.ArgumentParser(description='README.md, "The kernel arms"')
    sub = a.add_subparsers(dest='mode', required=True)
    r = sub.add_parser('run')
    r.add_argument('replay')
    j = sub.add_parser('judge')
    for s in (r, j):
        s.add_argument('list')
        s.add_argument('root')
        s.add_argument('rundir')
    r.add_argument('--arms', default='base,kernel,kernel_plain')
    r.add_argument('--cap', type=float, default=600.0)
    j.add_argument('--lifted')
    j.add_argument('--rows')
    args = a.parse_args()
    return run(args) if args.mode == 'run' else judge(args)


if __name__ == '__main__':
    sys.exit(main())

#!/usr/bin/env python3
"""Replays QP dumps under the active-set kernel's arms and checks its answers (README.md, "The kernel
arms"). Python's standard library only. Every number is recomputed from the dump's text and the
result file in rational arithmetic, without a rounding and without the library: the solver's own
certificate, its counters and its proofs are claims here. There is no oracle: whether a problem is
infeasible or a point optimal is judge.py's question.

usage: kernel_judge.py run   REPLAY LISTFILE CORPUSROOT RUNDIR [--arms A,..] [--cap S]
       kernel_judge.py judge LISTFILE CORPUSROOT RUNDIR [--lifted IDS] [--rows OUT.tsv]
                             [--dual-rule by-column|whole-vector]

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
  not_first_order "optimal" that fails the reading by column or the one by the whole-vector scale, below.
                  With --dual-rule whole-vector, for an engine that claims no more, only the second
  returned_z      "optimal" with a returned bound multiplier that is not what the other terms leave over in
                  its column: "returned bound multiplier", below. Not with --dual-rule whole-vector
  curvature       "optimal" and H is not what `k report` says. Report 0, convex by its entries, and 2,
                  positive definite on the null space of the sides that hold: any vector v there with
                  v'Hv <= 0 (0: < 0), for both claims are exact. The sides that hold are the equality rows,
                  the fixed variables and the sides that x is within the tolerance of, exactly, whose
                  multiplier has the right sign and is above 10 m_j (below; of a row: its part in one
                  column that is not fixed); that of a side of the trust radius is formed
                  anew from the other terms. Report 1, declared convex by the caller: a v with v'Hv < 0
                  beyond the rounding of H, that is, such that no change of each entry by at most its own
                  rounding makes H positive semidefinite. Report 3: only a miss that rounding
                  does not explain, below
  above_zero      0 is in the box and meets every row exactly, and the model at the answer is above
                  its value there (only an answer to be compared with 0)
  above_allowance 0 misses a row within the tolerance, the answer claims to hold the comparison, and
                  the model is above what the closing of the rows can cost (only such an answer)
  wrong_reading   the arm and this file differ on whether the answer was read against 0: it is to be if
                  0 is near enough and the answer is one to be compared with 0
  let_go          `signs_freed_at` is there and `signs_freed` is not 1, or the other way round; or a
                  variable that it names is not exactly on a side of the box with the trust radius, has
                  a multiplier, or what the other terms leave over there, r_j, has the right sign, beyond its
                  rounding e_j; or |r_j| is above the limit of the arm: 10 times the optimality tolerance,
                  times the largest entry of g and H x, at least 1. Or all of them together could still
                  gain more than a tenth of the decrease D of the model from 0 to x: sum |r_j| way_j > 0.1 D,
                  over the r_j with the wrong sign, with way_j the way to the other side. Where the answer
                  is not to be compared with 0, the price of closing the rows is part of D.
                  All of it exactly. At large |x| the rounding e_j of the arm's own numbers can hide a wrong
                  side: a table counts the answers that are wrong here only because e_j is not taken off.
                  Only a right sign within e_j is let pass: such a side gains nothing, and its r_j is
                  within the same limit
To be compared with 0 are all answers of kernel, none of kernel_plain, and those of kernel_judged except
for an elastic rung: compares_with_zero(). One table counts the answers judged with and without it.
Declared convex, and indefinite, but positive semidefinite after such a change: counted and listed, no
error. With l the smallest shift that makes H + l I positive semidefinite, and far_j the distance from
x_j to the further side of the box with the trust radius, no point of the box is better by more than
l/2 sum_j far_j^2, beside the allowance of first order. "Open": over the limit of the work, listed too.
A miss: "optimal" with report 3, a factorization in double precision over the null space of the sides that
hold, a row here with its part in every column that is not fixed, and a v there with v'Hv <= 0. The
factorization is no proof and the word claims none, so this is counted and listed, with |v'Hv| over the size of
its terms, and is no error while rounding explains it. Above 2^-40, where fewer than 40 bits cancel, only a wrong
v can, from a basis that is nearly singular: it is an error (curvature), and these are listed before all others.
Three readings of the "optimal" of every arm and of the walk are printed side by side. Of the walk they
decide nothing, and the third decides nothing at all.
By column: exact, in the caller's units, and with NO allowance for the rounding of the solver, however large it
may be: an "optimal" that double precision cannot bear out is a failure here. The unit of column j is
m_j = optimality_tol max(1, |g_j + (H x)_j|), and r = g + H x + A'y with the returned y.
  stationarity        |r_j| > 10 m_j, x_j within feasibility_tol of no side of the box
  sign                the part of r_j that has the wrong sign for the side that x_j is within
                      feasibility_tol of is more than 10 m_j; or a column fails when the y of inequality
                      rows with the wrong sign are taken as 0
  complementarity     a column fails when also the y of inequality rows are taken as 0 that are more than
                      feasibility_tol inside
  rows, bounds        a miss of more than feasibility_tol. A row that is missed keeps its y
A fixed variable, with equal bounds, has no test of its column: it stands at both sides, so its multiplier may have
either sign and takes whatever is left over. An "inexact" is not read by column: it claims none of these limits. Its
reason names a test that did not hold, the caller is told so, and the driver takes or refuses it by the numbers of
its certificate. The sides let go and the comparison with 0 are checked for it too.
The caller uses z as well, so it is read too, in the columns that pass, fixed variables included:
  returned bound multiplier
                      the returned z_j is more than 10 m_j from r_j, and by more than half a unit in the last
                      place of z_j. A second count has the answers in which nothing of the above fails
If it is within that half unit, no returned number could do better: a double of about 1e12 has a spacing of 1e-4.
That is counted apart and is no failure. For a side of the radius the arm returns no multiplier, but a mark; such a
column is left out.
One number beside it decides nothing. "Rows, all within the rounding of x": each row missed is missed by at most
sum_j |a_ij| 2^-53 |x_j|, what rounding the entries of x to the nearest double can cost.
By the whole-vector scale: the largest error of a kind is divided by the largest entry of g and H x (rows and
bounds: of x, times the row), at least 1, and may be 1e-6. One large entry hides an error in every other
column, and a large |x| that of a row and the distance from it. The 1e-6 is this file's own and no arm's rule.
The certificate that the walk and the adapter share (terminal_certificate.cpp) has tau s on the same scale s,
tau = 10 optimality_tol, and its allowance for the rounding, at most tau s once more, on top: up to 2 tau s in a
column that it reads exactly, up to 3 tau s in one that it reads in double. Two rows beside the table count the
answers with an exact stationarity above tau s and above 2 tau s, and decide nothing.
By its own terms, counted by the folder of the dump. It takes the rounding of each sum off, so at large |x|,
or with large terms that cancel, that it finds nothing is no evidence:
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
import reserved_names

TOL = F(1, 10**6)
NLP_TOL = 1e-6  # what the arm hands over (qp_oracle_replay.cpp)
MANY = 200      # basic structurals from which on a basis is counted as a large one
KERNEL = ('kernel', 'kernel_plain', 'kernel_judged')
LARGE_MISS = 'factorized: a miss that rounding does not explain'
VERDICT = ('accepted', 'refused, sign', 'refused, reading', 'refused, curvature')  # QpInexactVerdict
WRONG = ('bad_proof', 'not_first_order', 'curvature', 'above_zero', 'above_allowance', 'wrong_reading',
         'let_go', 'returned_z')
COLUMN = ('stationarity', 'sign', 'complementarity', 'rows', 'bounds')
BESIDE = 'rows, all within the rounding of x'
RETURNED = ('returned bound multiplier', 'returned bound multiplier, nothing else',
            'returned bound multiplier, no double could do better')
WHOLE = ('feasibility', 'sign', 'complementarity', 'stationarity')
TAU = ('stationarity above tau s', 'stationarity above 2 tau s')
FACTORS = ('up to 100', 'up to 1000', 'more')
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

    def scale(self, x):
        """The largest entry of g and H x, at least 1."""
        return max([F(1)] + [abs(v) for v in self.g] + [abs(v) for v in self.curved(x)])

    def first_order(self, x, y, z, held):
        """The errors of the point with its own multipliers, over the whole-vector scales. `held`: the
        window holds the variable, and what the other terms leave over is its multiplier."""
        size = max([F(1)] + [abs(v) for v in x])
        hx = self.curved(x)
        scale = self.scale(x)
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

    def by_column(self, x, y, z, held):
        """An answer in the caller's units, exactly and without an allowance: ({name of COLUMN: (error in its
        unit, index)}, the largest of each name; whether the rows that are missed are so by no more than the
        rounding of x; for each name of RETURNED but the second the same as in the first). A column has one name."""
        tol, near, fails, returned = F(self.optimality_tol), F(self.feasibility_tol), {}, {}

        def note(name, error, at, limit, kept=fails):
            if error > limit and error > kept.get(name, (0,))[0]:
                kept[name] = error, at
            return error > limit

        within = [F(0)] * len(self.b)
        for i, j, v in self.rows:
            within[i] += abs(v * x[j]) * F(1, 2**53)
        inside = [b - v for b, v in zip(self.b, self.times(x))]
        missed = [i for i, v in enumerate(inside) if note('rows', (abs(v) if i < self.me else -v) / near, i, 1)]
        beside = bool(missed) and all(abs(inside[i]) <= within[i] for i in missed)
        slope = [g + h for g, h in zip(self.g, self.curved(x))]
        signed = [v if i < self.me else max(v, F(0)) for i, v in enumerate(y)]
        counted = [v if i < self.me or inside[i] <= near else F(0) for i, v in enumerate(signed)]
        columns = [self.transposed(w) for w in (y, signed, counted)]
        for j, (v, lo, up) in enumerate(zip(x, self.lo, self.up)):
            note('bounds', max(F(0) if lo is None else lo - v, F(0) if up is None else v - up) / near, j, 1)
            unit = tol * max(F(1), abs(slope[j]))
            fixed = lo is not None and lo == up
            lo, up = inwards(lo, up)
            low, high = lo is not None and v - lo <= near, up is not None and up - v <= near
            for name, w in zip(('sign' if low or high else 'stationarity', 'sign', 'complementarity'), columns):
                rest = slope[j] + w[j]
                if not fixed and note(name, max(F(0) if low else rest, F(0) if high else -rest) / unit, j, 10):
                    break
            else:
                error = abs(slope[j] + columns[0][j] - z[j])
                if not held[j]:
                    note(RETURNED[2 * (2 * error <= F(math.ulp(float(z[j]))))], error / unit, j, 10, returned)
        return fails, beside, returned

    def terms(self, j, x, y):
        """What cancels in a column: |g_j|, |(H x)_j|, the largest |h_jk x_k| and the largest |a_ij y_i|."""
        bent = [v * x[k] for i, k, v in self.h if i == j]
        return (abs(self.g[j]), abs(sum(bent, F(0))), max(map(abs, bent), default=F(0)),
                max((abs(v * y[i]) for i, k, v in self.rows if k == j), default=F(0)))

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


def holding(p, r, x, y, z, every=False):
    """The rows and the free variables that are left if every side goes whose multiplier has the wrong sign or
    is not above 10 m_j, or that x is further from than the tolerance. Of a row that is |a_ij| y_i, in one
    column that is not fixed, or with `every` in each of them. A side of the trust radius has no multiplier in the answer: it is what the other
    terms leave over, exactly."""
    near, slope = F(p.feasibility_tol), [g + h for g, h in zip(p.g, p.curved(x))]
    rest = [s + a for s, a in zip(slope, p.transposed(y))]
    limit = [10 * F(p.optimality_tol) * max(F(1), abs(s)) for s in slope]
    fixed = [lo is not None and lo == up for lo, up in zip(p.lo, p.up)]
    free = []
    for j, (lo, up) in enumerate(zip(p.lo, p.up)):
        if fixed[j]:
            continue
        dual = rest[j] if r['tr_active'][j] else z[j]
        at_lower = up is None or lo is not None and abs(x[j] - lo) <= abs(up - x[j])
        side = lo if at_lower else up
        if side is None or abs(x[j] - side) > near or not (dual if at_lower else -dual) > limit[j]:
            free.append(j)
    rows, parts = [{} for _ in y], [[] for _ in y]
    for i, j, v in p.rows:
        rows[i][j] = float(v)
        if v and not fixed[j]:
            parts[i].append(abs(v) * y[i] > limit[j])
    holds = [i < p.me or bool(e) and (all(e) if every else any(e)) for i, e in enumerate(parts)]
    slack = [abs(b - v) for b, v in zip(p.b, p.times(x))]
    return [a for i, a in enumerate(rows) if holds[i] and (i < p.me or slack[i] <= near)], free


def second_order(p, r, x, y, z):
    """What `optimal` rests on: (the name for the table, whether it is wrong, a line for the list)."""
    report = r['k'].get('report')
    name = {0.0: 'convex by its entries', 1.0: 'declared convex', 2.0: 'certified strict',
            3.0: 'factorized'}.get(report)
    if name is None:
        return 'no ground', True, ''
    if report >= 2.0:
        good, v = curvature.on_null_space(p.h_upper, *holding(p, r, x, y, z, report == 3.0))
    else:
        good, v = curvature.curves_upwards(p.h_upper)
    if good is not False:
        return f'{name}: {"holds" if good else "open"}', False, '' if good else 'over the limit of the work'
    beyond, v = curvature.beyond_rounding(p.h_upper, v) if report == 1.0 else (True, v)
    line = f'v\'Hv = -{float(curvature.cancelled(p.h_upper, v)):.2e} of the size of its terms'
    if report == 3.0:
        large = curvature.cancelled(p.h_upper, v) > F(1, 2**40)
        return LARGE_MISS if large else f'{name}: a miss', large, line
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
    a, b = None if lo is None else float(lo), None if up is None else float(up)
    return (None if lo is None else F(a if a >= lo else math.nextafter(a, math.inf)),
            None if up is None else F(b if b <= up else math.nextafter(b, -math.inf)))


def let_go(p, compared, r, x, y, z):
    """Whether the variables whose side was let go are as the arm's rule wants them, exactly, and the same
    with the rounding e_j taken off."""
    named = [int(j) for j in r.get('signs_freed_at', [])]
    if (r['k'].get('signs_freed', 0) == 1.0) != bool(named):
        return False, False
    if not named:
        return True, True
    rest = [g + h + a for g, h, a in zip(p.g, p.curved(x), p.transposed(y))]
    # An infinite way is an infinite gain.
    if any(p.lo[j] is None or p.up[j] is None for j in named):
        return False, False
    side = {j: inwards(p.lo[j], p.up[j]) for j in named}
    rounding = p.slopes(x, y)[1]
    wrong = {j: -rest[j] if x[j] == side[j][0] else rest[j] for j in named}  # above 0: the wrong sign
    decrease = (F(0) if compared else p.allowance(y)) - p.value(x)
    if decrease <= 0 or not all(z[j] == 0 and x[j] in side[j] and -wrong[j] < rounding[j] for j in named):
        return False, False
    limit = F(10 * p.optimality_tol) * p.scale(x)

    def within(e):
        return (all(abs(rest[j]) - e * rounding[j] <= limit for j in named) and F(0.1) * decrease >=
                sum((max(F(0), wrong[j] - e * rounding[j]) * (side[j][1] - side[j][0]) for j in named), F(0)))
    return within(0), within(1)


def read(p, r):
    """x, y and z of an answer in fractions, or None if one is not there or not finite."""
    given = [r['x'], list(r['lambda_e']) + list(r['lambda_i']), r['z']]
    if [len(v) for v in given] != [p.n, p.me + p.mi, p.n] or not all(finite(v) for v in given):
        return None
    return tuple(map(fractions, given))


def check(p, arm, r, by_column=True):
    """The wrong classes of one result, and the numbers for the tables. by_column: whether the reading by
    column is part of not_first_order."""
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
    given = read(p, r)
    if given is None:
        return ['not_first_order'], facts
    x, y, z = given
    held = [v != 0 for v in r['tr_active']]
    errors = p.first_order(x, y, z, held)
    facts['error'] = max(errors, key=errors.get), float(max(errors.values()))
    fails, _, returned = p.by_column(x, y, z, held) if status == 'optimal' and by_column else ({}, False, {})
    if status == 'optimal' and (max(errors.values()) > TOL or fails):
        wrong.append('not_first_order')
    if RETURNED[0] in returned:
        wrong.append('returned_z')
    facts['value'] = p.value(x)
    if status == 'optimal':
        facts['second order'], bad, facts['curvature'] = second_order(p, r, x, y, z)
        if bad:
            wrong.append('curvature')
    facts['compared'] = compares_with_zero(arm, p.name)
    good, apart_from_rounding = let_go(p, facts['compared'], r, x, y, z)
    if not good:
        wrong.append('let_go')
    if r.get('signs_freed_at'):
        facts['let go'] = 'within' if good else 'hidden by the rounding' if apart_from_rounding else 'beyond'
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
    ids = reserved_names.read_ids(args.list)
    outcome, wrong, against, compared, freed = ({a: Table() for a in KERNEL} for _ in range(5))
    zero, sizes = Table(), Table()
    largest = collections.defaultdict(float)
    urgent, lost, large, listed, rows = [], [], [], [], []
    work = {a: [] for a in KERNEL}
    misses = {a: [] for a in KERNEL}
    own, below = collections.defaultdict(collections.Counter), []
    columns, whole = ({a: Table() for a in ('base',) + KERNEL} for _ in range(2))
    factors, beyond, off, priced = collections.defaultdict(collections.Counter), [], [], []
    missing = collections.defaultdict(list)
    lifted = {s.strip() for s in open(args.lifted)} if args.lifted else set()
    for i in ids:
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
            given = read(p, r) if r['status'] == 'optimal' and a in ('base',) + KERNEL else None
            if given is None:
                continue
            x, y, z = given
            held, folder = [v != 0 for v in r['tr_active']], os.path.dirname(i)
            fails = p.own_terms(x, y, z, held)
            cell = own[a, folder]
            cell['answers'] += 1
            cell['any'] += bool(fails)
            cell.update(fails)
            if fails:
                below.append(f'{a} {", ".join(n for n in OWN if n in fails)}: {i}')
            errors = p.first_order(x, y, z, held)
            fails = [n for n in WHOLE if errors[n] > TOL]
            above = [n for k, n in enumerate(TAU, 1) if errors['stationarity'] > 10 * k * F(p.optimality_tol)]
            for n in ['answers'] + ['any'] * bool(fails) + fails + above:
                whole[a].add(n, column)
            fails, beside, returned = p.by_column(x, y, z, held)
            missing[a].append((float(p.row_miss(x)), i))
            for n in ['answers'] + ['any'] * bool(fails) + list(fails) + [BESIDE] * beside + list(returned):
                columns[a].add(n, column)
            if RETURNED[0] in returned and not fails:
                columns[a].add(RETURNED[1], column)
            for n, (quotient, j) in returned.items():
                rest = float(p.g[j] + p.curved(x)[j] + p.transposed(y)[j])
                priced.append((a, n, -float(quotient), f'{a} {n} {float(quotient):.4g} m_j, column {j}, '
                               f'z {float(z[j])!r}, left over {rest!r}{", other failures too" if fails else ""}: {i}'))
            for n in ('rows', 'bounds'):
                if n in fails:
                    size, j = fails.pop(n)
                    off.append((a, n, -float(size), f'{a} {n} {float(size):.4g} feasibility_tol, {n[:-1]} {j}'
                                f'{", " + BESIDE if n == "rows" and beside else ""}: {i}'))
            cell = factors[a, folder]
            cell['answers'] += 1
            if fails:
                name, (quotient, j) = max(fails.items(), key=lambda e: e[1][0])
                cell.update(['any', FACTORS[(quotient > 100) + (quotient > 1000)]])
                g, hx, h, ay = map(float, p.terms(j, x, y))
                beyond.append((a, folder, -float(quotient), f'{a} {name} {float(quotient):.4g} m_j, column {j}, '
                               f'|g_j| {g:.3g}, |(H x)_j| {hx:.3g}, largest |h_jk x_k| {h:.3g}, '
                               f'largest |a_ij y_i| {ay:.3g}, '
                               f'whole vector {float(max(errors.values())):.1e}: {i}'))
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
            bad, facts = check(p, arm, r, args.dual_rule == 'by-column')
            if 'second order' in facts:
                t.add('optimal, ' + facts['second order'], column)
                if facts['curvature']:
                    line = f'{arm} {facts["second order"]}: {facts["curvature"]}: {i}'
                    (large if facts['second order'] == LARGE_MISS else listed).append(line)
            if 'let go' in facts:
                freed[arm].add(facts['let go'], column)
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
                        [k.get(c, '') for c in ('solves', 'minors', 'start', 'report', 'basic_structurals',
                                                'superbasics', 'zero_missed', 'zero_first_excess', 'facts',
                                                'driver_verdict')] + [base])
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
    print(f'\n## One by one: {len(large + listed)}\n')
    print('\n'.join(large + listed))
    for a in ('base',) + KERNEL:
        if not columns[a].count:
            continue
        name = 'the walk' if a == 'base' else a
        columns[a].show(f'## {name}: "optimal" read by column, exactly',
                        ('answers', 'any') + COLUMN + (BESIDE,) + RETURNED)
        print('\nThe largest exact miss of a row: ' +
              '; '.join(f'{m:.3e} {i}' for m, i in sorted(missing[a], reverse=True)[:3]))
        whole[a].show(f'## {name}: "optimal" read by the whole-vector scale', ('answers', 'any') + WHOLE + TAU)
    for arm in KERNEL:
        if freed[arm].count:
            freed[arm].show(f'## {arm}: sides let go, against the limits of the arm, exactly',
                            ('within', 'hidden by the rounding', 'beyond'))
    print('\n## "Optimal" beyond 10 m_j, by the folder of the dump and the factor\n')
    print('| arm | folder | answers | fail | ' + ' | '.join(FACTORS) + ' |')
    print('|---|---|' + '---:|' * (len(FACTORS) + 2))
    for (a, folder), c in sorted(factors.items()):
        if c['any']:
            print(f'| {a} | {folder} | ' + ' | '.join(str(c[n]) for n in ('answers', 'any') + FACTORS) + ' |')
    print('\n' + '\n'.join(e[3] for e in sorted(beyond)))
    print(f'\n## "Optimal" that misses a row or a bound by more than feasibility_tol: {len(off)}\n')
    print('\n'.join(e[3] for e in sorted(off)))
    print(f'\n## Returned bound multipliers of "optimal" more than 10 m_j from what is left over: {len(priced)}\n')
    print('\n'.join(e[3] for e in sorted(priced)))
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
                               'solves', 'iterations', 'start', 'report', 'basic_structurals',
                               'superbasics', 'zero_missed', 'zero_first_excess',
                               'factorizations', 'driver_verdict', 'walk']) + '\n')
            f.writelines('\t'.join(map(str, row)) + '\n' for row in rows)
    return 1 if any(wrong[a].count[w][0] for a in KERNEL for w in WRONG) else 0


def run(args):
    env = dict(os.environ, MKL_NUM_THREADS='1', OMP_NUM_THREADS='1', VECLIB_MAXIMUM_THREADS='1')
    for i in reserved_names.read_ids(args.list):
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
    j.add_argument('--dual-rule', choices=('by-column', 'whole-vector'), default='by-column')
    args = a.parse_args()
    return run(args) if args.mode == 'run' else judge(args)


if __name__ == '__main__':
    sys.exit(main())

#!/usr/bin/env python3
"""Whether a better point lies beside an answer of the active-set kernel. In rational arithmetic, apart
from kernel_judge.py's tests of what the kernel says. Python's standard library only.

    better_point.py list.txt CORPUS RUNS out.tsv [--arm kernel] [--seconds 30]

What it tries. For each "optimal" and "inexact" answer x:
  convex   H is positive semidefinite, proved. Then a point of first order is a global minimizer, and
           nothing is searched.
  strict   Else every side goes whose multiplier is 0 or has the wrong sign (kernel_judge.holding). If H is
           positive definite on what the others leave, proved, no direction that keeps them has curvature
           <= 0. Nothing is searched.
  search   Else the equality rows, the fixed variables and the sides with a multiplier of the right sign
           stay. Of the weak sides, those x is on whose multiplier is 0 or has the wrong sign, there go: none;
           each alone; all; and the first 60 pairs. For each such choice ONE vector v with v'Hv <= 0 on the null
           space of what stays, the one that the elimination finds, is followed in the direction in which
           the model does not rise, to the next side or row. A hit is a step t v, t > 0, that crosses nothing
           which x does not cross already, with a value below that of x, all exactly.
What a hit says: x is not a local minimizer if v'Hv < 0; the gain is that of the one step. A gain of the
size of the rounding of x says no more than that. What "none" says: nothing beyond the vectors that were
tried. Other vectors of the same null spaces, more sides at a time, and steps that also turn a side with a
multiplier are not tried. "open": the limit of the work or of the time came first. For "convex" and
"strict" the errors of first order remain; kernel_judge.py reads those.

Columns: problem, status, report, checked (convex, strict, search), hit (no, yes, none, open), the gain
over max(1, |q(x)|), the gain, the weak sides that went, and how many there are."""
import argparse
import collections
import itertools
import os
import time
from fractions import Fraction as F

import curvature
import kernel_judge
import qpio
import reserved_names

NEAR = F(1, 10**12)  # a row with less slack than this, over its scale, counts as one x is on
PAIRS = 60


class Search:
    def __init__(self, p, r):
        self.p = p
        self.x, z = kernel_judge.fractions(r['x']), kernel_judge.fractions(r['z'])
        self.y = kernel_judge.fractions(list(r['lambda_e']) + list(r['lambda_i']))
        self.rows, self.free = kernel_judge.holding(p, r, self.x, self.y, z)

    def prepare(self):
        p, x = self.p, self.x
        self.gradient = [a + b for a, b in zip(p.g, p.curved(x))]
        self.slack = [b - a for a, b in zip(p.times(x), p.b)]
        self.coef = [{} for _ in self.y]
        for i, j, v in p.rows:
            self.coef[i][j] = v
        size = max([F(1)] + [abs(v) for v in x])
        self.weak = [('side', j) for j in self.free if x[j] in (p.lo[j], p.up[j])]
        self.weak += [('row', i) for i in range(p.me, p.me + p.mi) if self.y[i] <= 0 and
                      abs(self.slack[i]) <= NEAR * max(F(1), abs(p.b[i]), p.row_norm[i] * size)]

    def step(self, v):
        """The change of the model over the longest step along v that crosses nothing, or None."""
        p, x, rooms = self.p, self.x, []
        for j, w in v.items():
            side = p.up[j] if w > 0 else p.lo[j]
            if side is not None:
                rooms.append((side - x[j]) / w)
        for i in range(p.me, len(self.y)):
            w = sum((a * v[j] for j, a in self.coef[i].items() if j in v), F(0))
            if w > 0:
                rooms.append(self.slack[i] / w)
        if not rooms or min(rooms) <= 0:
            return None
        t = min(rooms)
        return t * (sum((self.gradient[j] * w for j, w in v.items()), F(0)) + t * curvature.quadratic(p.h_upper, v) / 2)

    def attempt(self, gone):
        """The change that the vector of this choice brings; 'none' or 'open'."""
        stay = {k for k in self.weak if k not in gone}
        rows = self.rows + [{j: float(v) for j, v in self.coef[i].items()} for what, i in stay if what == 'row']
        good, v = curvature.on_null_space(self.p.h_upper, rows, [j for j in self.free if ('side', j) not in stay])
        if good is not False:
            return 'open' if good is None else 'none'
        v = {j: F(w) for j, w in v.items() if w}
        slope = sum((self.gradient[j] * w for j, w in v.items()), F(0))
        for sign in (1, -1) if slope == 0 else (1,) if slope < 0 else (-1,):
            change = self.step({j: sign * w for j, w in v.items()})
            if change is not None and change < 0:
                return change
        return 'none'

    def run(self, seconds):
        """(hit, gain, the sides that went)"""
        self.prepare()
        choices = [()] + [(w,) for w in self.weak] + ([tuple(self.weak)] if len(self.weak) > 1 else [])
        choices += itertools.islice(itertools.combinations(self.weak, 2), PAIRS) if len(self.weak) > 2 else []
        best, opened, start = (F(0), ()), False, time.monotonic()
        for gone in choices:
            got = self.attempt(gone)
            opened = opened or got == 'open'
            if isinstance(got, F) and got < best[0]:
                best = got, gone
            if time.monotonic() - start > seconds:
                opened = opened or gone != choices[-1]
                break
        return ('yes' if best[0] < 0 else 'open' if opened else 'none'), -best[0], best[1]


def look(p, r, seconds=30.0):
    """The columns after `report`."""
    if curvature.curves_upwards(p.h_upper)[0]:
        return 'convex', 'no', '', '', '', ''
    s = Search(p, r)
    if curvature.on_null_space(p.h_upper, s.rows, s.free)[0]:
        return 'strict', 'no', '', '', '', ''
    hit, gain, gone = s.run(seconds)
    size = max(F(1), abs(p.value(s.x)))
    if hit != 'yes':
        return 'search', hit, '', '', '', str(len(s.weak))
    names = ' '.join(f'{what} {i}' for what, i in gone) or 'none'
    return 'search', hit, f'{float(gain / size):.3e}', f'{float(gain):.3e}', names, str(len(s.weak))


def main():
    a = argparse.ArgumentParser()
    for name in ('list', 'corpus', 'runs', 'out'):
        a.add_argument(name)
    a.add_argument('--arm', default='kernel')
    a.add_argument('--seconds', type=float, default=30.0)
    a = a.parse_args()
    count = collections.Counter()
    ids = reserved_names.read_ids(a.list)
    with open(a.out, 'w') as out:
        print('problem\tstatus\treport\tchecked\thit\tgain_rel\tgain\tgone\tweak', file=out)
        for i in ids:
            path = os.path.join(a.runs, i, a.arm + '.res')
            r = qpio.load_result(path) if os.path.exists(path) and os.path.getsize(path) else {}
            status, report = r.get('status', 'no result'), r.get('k', {}).get('report')
            shown = '' if report is None else f'{report:g}'
            row = look(kernel_judge.Exact(os.path.join(a.corpus, i)), r, a.seconds) if status in ('optimal', 'inexact') else [''] * 6
            if row[0]:
                count[status, shown, row[0], row[1] + (' > 1e-6' if row[2] and float(row[2]) > 1e-6 else '')] += 1
            print(i, status, shown, *row, sep='\t', file=out, flush=True)
    print('| status | report | checked | hit | problems |\n|---|---|---|---|---:|')
    for k, v in sorted(count.items()):
        print('| ' + ' | '.join(k) + f' | {v} |')


if __name__ == '__main__':
    main()

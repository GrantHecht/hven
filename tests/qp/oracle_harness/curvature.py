"""Whether a symmetric matrix curves upwards, on everything or on the null space of some rows, for
kernel_judge.py. Python's standard library only. "Yes" is a proof: by a Cholesky factorization in
doubles whose rounding is counted against it, or by an elimination in fractions. "No" comes with a
vector that shows it, in fractions. Where the work is over a limit, neither is said.

A matrix is a dictionary of its upper triangle, (i, j) -> float or Fraction, i <= j, without zeros."""
import collections
import math
from fractions import Fraction as F

U = F(1, 2**53)
DOUBLES = 40_000_000  # multiplications in doubles, over which no factorization is tried
FRACTIONS = 400_000   # and in fractions


def lines(h):
    out = collections.defaultdict(dict)
    for (i, j), v in h.items():
        out[i][j] = out[j][i] = v
    return out


def quadratic(h, v):
    return sum((F(a) * v[i] * v[j] * (1 if i == j else 2) for (i, j), a in h.items() if i in v and j in v), F(0))


def cancelled(h, v):
    """|v'Hv| over the sum of the sizes of its terms, S(v) = sum_ij |v_i| |h_ij| |v_j|."""
    sizes = quadratic({k: abs(a) for k, a in h.items()}, {k: abs(a) for k, a in v.items()})
    return abs(quadratic(h, v)) / sizes if sizes else F(0)


def beyond_rounding(h, v):
    """For v'Hv < 0, whether H is indefinite beyond the rounding of its entries: (answer, vector).

    If every entry changes by at most its own rounding, |change of h_ij| <= u |h_ij|, u = 2^-53, then
    w'Hw changes by at most u S(w). True: a w with w'Hw < -u S(w), so every such H is indefinite.
    False: a change E of that size with H + E positive semidefinite, so w'Hw >= -u S(w) for every w.
    E has the signs of w_i w_j for the last w that was found. None: neither was found."""
    for _ in range(20):
        if cancelled(h, v) > U:
            return True, v
        moved = {(i, j): F(a) + U * abs(F(a)) * (-1 if (v.get(i, 0) < 0) != (v.get(j, 0) < 0) else 1)
                 for (i, j), a in h.items()}
        good, w = curves_upwards(moved)
        if good is not False:
            return (False if good else None), v
        v = w
    return None, v


def factor(m, c):
    """The Cholesky factor of m - c I in doubles by columns, or None if it breaks down or is too much work."""
    m = {i: dict(row) for i, row in m.items()}
    columns, work = [], 0
    for k in sorted(m, key=lambda i: len(m[i])):
        row = m.pop(k)
        pivot = row.pop(k) - c
        work += len(row) ** 2
        if not pivot > 0 or work > DOUBLES:
            return None
        root = math.sqrt(pivot)
        row = {j: v / root for j, v in row.items()}
        for i, v in row.items():
            mi = m[i]
            del mi[k]
            for j, w in row.items():
                mi[j] = mi.get(j, 0.0) - v * w
        row[k] = root
        columns.append(row)
    return columns


def log2(v):
    """log2(v), or its bit-length exponent where a double overflows or flushes to zero."""
    try:
        if float(v):
            return math.log2(v)
    except OverflowError:
        pass
    return v.numerator.bit_length() - v.denominator.bit_length()


def surely_positive(h):
    """A proof that h is positive definite on the variables that it names, or False. The matrix is
    scaled by powers of two, exactly, to M with a diagonal near 1. First, if the factorization of
    M - c I in doubles runs through, then M is positive definite for every c of at least
    gamma_{n+1} / (1 - gamma_{n+1}) tr M (Rump, BIT 46, 2006). c is 4 (n + 2) u tr M: the rest covers
    the rounding of c, of the subtraction, and of entries that were fractions. Then with smaller c:
    M = c I + LL' + R with R in integers, so |R|_F < c is a proof whatever the rounding in L was."""
    a = lines(h)
    n = len(a)
    if any(not d.get(i, 0) > 0 for i, d in a.items()):
        return False
    power = {i: -round(log2(d[i]) / 2) for i, d in a.items()}
    m = {i: {j: float(F(v) * F(2) ** (power[i] + power[j])) for j, v in d.items()}
         for i, d in a.items()}
    proven = 4 * (n + 2) * 2.0**-53 * math.fsum(d[i] for i, d in m.items())
    if factor(m, proven) is not None:
        return True
    one = 2**64
    for e in (36, 40, 44, 47):
        if 2.0**-e >= proven:
            continue
        columns = factor(m, 2.0**-e)
        if columns is None:
            continue
        if sum(len(q) ** 2 for q in columns) > DOUBLES // 4:
            return False
        rest = {(i, j): F(v) * F(2) ** (power[i] + power[j]) * one * one for (i, j), v in h.items()}
        for i in a:
            rest[i, i] -= F(one * one, 2**e)
        product = collections.defaultdict(int)
        for q in columns:
            q = sorted((i, int(F(v) * one)) for i, v in q.items())
            for s, (i, v) in enumerate(q):
                for j, w in q[s:]:
                    product[i, j] += v * w
        for k, v in product.items():
            rest[k] = rest.get(k, F(0)) - v
        if sum(v * v * (1 if i == j else 2) for (i, j), v in rest.items()) < F(one * one, 2**e) ** 2:
            return True
    return False


def eliminate(h, strict):
    """(True, None), or (False, v) with v'Hv < 0, or v'Hv = 0 and v not 0 if `strict`; (None, None)
    if it is too much work."""
    a = {i: {j: F(v) for j, v in d.items()} for i, d in lines(h).items()}
    done, work = [], 0
    while a:
        k = min(a, key=lambda i: (len(a[i]), i))
        row = a.pop(k)
        d = row.pop(k, F(0))
        for j in row:
            del a[j][k]
        row = {j: r for j, r in row.items() if r}
        if d < 0 or d == 0 and (row or strict):
            v = {k: F(1)}
            if d == 0 and row:  # [0 r; r s]
                j, r = next(iter(row.items()))
                v = {k: -(a[j].get(j, F(0)) + 1) / (2 * r), j: F(1)}
            for q, rq, dq in reversed(done):
                s = sum((c * v[j] for j, c in rq.items() if j in v), F(0))
                if s:
                    v[q] = -s / dq
            return False, v
        work += len(row) ** 2 * (1 + len(done) // 20)  # the numbers grow
        if work > FRACTIONS:
            return None, None
        for i, r in row.items():
            t = r / d
            for j, w in row.items():
                a[i][j] = a[i].get(j, F(0)) - t * w
        if d:
            done.append((k, row, d))
    return True, None


def curves_upwards(h, strict=False):
    """Positive semidefinite, or definite on the variables that it names; as eliminate()."""
    if not h or surely_positive(h):
        return True, None
    return eliminate(h, strict)


def on_null_space(h, rows, free):
    """Whether v'Hv > 0 for every v != 0 that is 0 outside `free` and in the null space of `rows`, a
    list of dictionaries column -> number. (True, None), (False, v) or (None, None)."""
    free = set(free)
    h = {(i, j): v for (i, j), v in h.items() if i in free and j in free}
    rows = [r for r in ({j: v for j, v in r.items() if j in free} for r in rows) if r]
    # H + t A'A positive definite proves it. The rows are scaled to a largest entry near 1, and t to the size of H.
    size = max((abs(v) for v in h.values()), default=1.0)
    near = [{j: math.ldexp(v, -math.frexp(max(map(abs, r.values())))[1]) for j, v in r.items()} for r in rows]
    if sum(len(r) ** 2 for r in near) < 1_000_000:
        aa = collections.defaultdict(F)
        for r in near:
            for i, v in r.items():
                for j, w in r.items():
                    if i <= j:
                        aa[i, j] += F(v) * F(w)
        for power in (0, 6, 12, 20):
            t = F(2) ** (math.floor(log2(size)) + 1 + power)
            m = {k: t * v for k, v in aa.items()}
            for k, v in h.items():
                m[k] = m.get(k, F(0)) + F(v)
            if free == {i for i, j in m if i == j} and surely_positive({k: v for k, v in m.items() if v}):
                return True, None
    # Else each row gives one of its variables by the others, in fractions.
    a = {i: {j: F(v) for j, v in d.items()} for i, d in lines(h).items()}
    todo = [{j: F(v) for j, v in r.items()} for r in rows]
    given, work = [], 0
    while todo:
        r = todo.pop(min(range(len(todo)), key=lambda q: len(todo[q])))
        if not r:
            continue
        k = min(r, key=lambda j: (len(a.get(j, ())), -abs(r[j]), j))
        by = {j: -v / r[k] for j, v in r.items() if j != k}  # v_k = sum by_j v_j
        given.append((k, by))
        for q in todo:
            v = q.pop(k, None)
            if v:
                work += len(by)
                for j, w in by.items():
                    q[j] = q.get(j, F(0)) + v * w
                    if not q[j]:
                        del q[j]
        old = a.pop(k, {})
        d = old.pop(k, F(0))
        work += len(by) * (len(old) + len(by))
        if work * (1 + len(given) // 20) > FRACTIONS:
            return None, None
        for j in old:
            del a[j][k]
        for i, w in by.items():
            for j, v in old.items():
                a.setdefault(i, {})[j] = a[i].get(j, F(0)) + w * v
                a.setdefault(j, {})[i] = a[j].get(i, F(0)) + w * v if i != j else a[i][i] + w * v
            if d:
                for j, v in by.items():
                    a.setdefault(i, {})[j] = a[i].get(j, F(0)) + d * w * v
    left = free - {k for k, _ in given}
    flat = [i for i in left if not any(a.get(i, {}).values())]
    if flat:
        good, v = False, {flat[0]: F(1)}
    else:
        good, v = curves_upwards({(i, j): w for i, d in a.items() for j, w in d.items() if i <= j and w}, strict=True)
    if v is not None:
        for k, by in reversed(given):
            v[k] = sum((w * v[j] for j, w in by.items() if j in v), F(0))
        v = {k: w for k, w in v.items() if w}
    return good, v


def shift(h):
    """An upper bound, at most 1 % too large, of the smallest l >= 0 with H + l I positive
    semidefinite, for an H that is not."""
    def enough(l):
        m = {k: F(v) for k, v in h.items()}
        for i in lines(h):
            m[i, i] = m.get((i, i), F(0)) + l
        return eliminate(m, False)[0]
    high = F(1, 2**100)
    while not enough(high):
        high *= 4
    low = high / 4
    while high > low * F(101, 100):
        middle = (low + high) / 2
        low, high = (low, middle) if enough(middle) else (middle, high)
    return high

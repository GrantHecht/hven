"""QP oracle harness I/O: the D4QP dump reader/writer (docs/qp-dump-format.md) and the replay's
result-file reader (qp_oracle_replay.cpp). numpy + scipy only.

The QP:  min g'x + x'Hx/2  s.t.  Ae x = be,  Ai x <= bi,  lo <= x <= up, where (lo, up) is the
EFFECTIVE box: the real bounds intersected with |x - x0|_inf <= tr about x0 = clamp(seed_x or 0,
lower, upper) when the effective radius (the override when finite, else the opts radius) is
finite. A bound at or beyond infinite_bound in magnitude is absent (stored as +-inf here)."""
import math

import numpy as np
import scipy.sparse as sp


def _f(s):
    return float(s)


class Qp:
    pass


def load_dump(path):
    q = Qp()
    q.path = path
    q.infinite_bound = 1e20
    q.result = ''
    q.opts = None
    q.tr_override = math.inf
    vecs, mats, ivecs = {}, {}, {}
    with open(path) as f:
        lines = f.read().split('\n')
    i = 0
    n = me = mi = 0
    q.has_seed = False
    while i < len(lines):
        line = lines[i]
        i += 1
        t = line.split()
        if not t or t[0] == 'D4QP':
            continue
        k = t[0]
        if k == 'dims':
            n, me, mi = int(t[1]), int(t[2]), int(t[3])
        elif k == 'infinite_bound':
            q.infinite_bound = _f(t[1])
        elif k == 'opts':
            q.opts = [_f(x) for x in t[1:]]
        elif k == 'overrides':
            q.tr_override = _f(t[1])
        elif k == 'warm':
            q.has_seed = int(t[3]) != 0
        elif k == 'result':
            q.result = line
        elif len(t) == 4:  # matrix: name rows cols nnz
            r, c, nnz = int(t[1]), int(t[2]), int(t[3])
            if nnz:
                a = np.array([ln.split() for ln in lines[i:i + nnz]], dtype=float).reshape(nnz, 3)
                M = sp.csr_matrix((a[:, 2], (a[:, 0].astype(int), a[:, 1].astype(int))), shape=(r, c))
            else:
                M = sp.csr_matrix((r, c))
            mats[k] = M
            i += nnz
        elif len(t) == 2:
            cnt = int(t[1])
            if k in ('seed_bound_state', 'seed_ineq_active') or k.startswith('final_'):
                ivecs[k] = np.array([int(x) for x in lines[i:i + cnt]], dtype=int)
            else:
                vecs[k] = np.array([_f(x) for x in lines[i:i + cnt]], dtype=float)
            i += cnt
        else:
            raise ValueError(f'bad line {line!r} in {path}')
    q.n, q.me, q.mi = n, me, mi
    Hu = mats.get('H', sp.csr_matrix((n, n)))
    q.Hu = Hu
    q.H = (Hu + sp.triu(Hu, 1).T).tocsr()
    q.g = vecs['g']
    q.Ae = mats.get('Ae', sp.csr_matrix((me, n)))
    q.Ai = mats.get('Ai', sp.csr_matrix((mi, n)))
    if q.Ae.shape != (me, n):
        q.Ae = sp.csr_matrix((me, n))
    if q.Ai.shape != (mi, n):
        q.Ai = sp.csr_matrix((mi, n))
    q.be = vecs.get('be', np.zeros(me))
    q.bi = vecs.get('bi', np.zeros(mi))
    lower = vecs['lower'].copy()
    upper = vecs['upper'].copy()
    ib = q.infinite_bound
    lower[lower <= -ib] = -np.inf
    upper[upper >= ib] = np.inf
    q.lower, q.upper = lower, upper
    q.seed_x = vecs.get('seed_x') if q.has_seed else None
    q.x_final = vecs.get('x_final')
    tr_opt = q.opts[8] if q.opts else math.inf
    tr = q.tr_override if math.isfinite(q.tr_override) else tr_opt
    q.tr = tr
    lo, up = lower.copy(), upper.copy()
    x0 = np.zeros(n) if q.seed_x is None else q.seed_x.copy()
    x0 = np.minimum(np.maximum(x0, lower), upper)
    if math.isfinite(tr):
        lo = np.maximum(lo, x0 - tr)
        up = np.minimum(up, x0 + tr)
    q.lo, q.up, q.x0 = lo, up, x0
    q.external = 'src=external' in q.result
    m = [tok for tok in q.result.split() if tok.startswith('status=')]
    q.incell_status = int(m[0].split('=')[1]) if m else None
    return q


def objective(q, x):
    return float(q.g @ x + 0.5 * x @ (q.H @ x))


STATUS = {'optimal', 'iteration_limit', 'infeasible', 'numerical_error', 'threw', 'other'}


def load_result(path):
    r = {'k': {}}
    with open(path) as f:
        lines = f.read().split('\n')
    i = 0
    while i < len(lines):
        t = lines[i].split(' ', 2)
        i += 1
        if not t or not t[0]:
            continue
        k = t[0]
        if k == 'QPRES':
            continue
        if k in ('arm', 'status', 'what'):
            r[k] = lines[i - 1].split(' ', 1)[1] if len(t) > 1 else ''
        elif k == 'wall_s':
            r['wall'] = float(t[1])
        elif k == 'k':
            r['k'][t[1]] = float(t[2])
        elif k in ('x', 'lambda_e', 'lambda_i', 'z', 'tr_active'):
            cnt = int(t[1])
            v = np.array([float(x) for x in lines[i:i + cnt]], dtype=float) if cnt else np.zeros(0)
            r[k] = v
            i += cnt
    return r


def _fmt(v):
    return repr(float(v)) if math.isfinite(v) else ('inf' if v > 0 else '-inf')


def write_dump(path, H_upper, g, Ae, be, Ai, bi, lower, upper, note='src=external'):
    """Writes a cold-start D4QP 1 file (no seed, no trust region) whose result line carries
    `note` (the replay runs a `src=external` dump on default-constructed QpOptions)."""
    n = len(g)
    me, mi = Ae.shape[0], Ai.shape[0]
    out = ['D4QP 1', f'dims {n} {me} {mi}', 'infinite_bound 1e+20',
           # the replay ignores this line for src=external dumps; the values are QpOptions{}'s
           'opts 1e-08 1e-08 1e-09 1e-09 0 128 1000000000 1 inf 1 1',
           'overrides inf -1 -1', 'warm 0 seed 0 hot 0 k0_reused 0',
           f'result status=-1 minors=0 facts=0 hkc=0 maxiter=0 {note}']

    def mat(name, M):
        M = sp.coo_matrix(M)
        out.append(f'{name} {M.shape[0]} {M.shape[1]} {M.nnz}')
        for r, c, v in zip(M.row, M.col, M.data):
            out.append(f'{r} {c} {_fmt(v)}')

    def vec(name, v):
        out.append(f'{name} {len(v)}')
        out.extend(_fmt(x) for x in v)

    mat('H', sp.triu(sp.csr_matrix(H_upper)))
    vec('g', g)
    mat('Ae', Ae)
    vec('be', be)
    mat('Ai', Ai)
    vec('bi', bi)
    vec('lower', np.where(np.isfinite(lower), lower, -1e20))
    vec('upper', np.where(np.isfinite(upper), upper, 1e20))
    vec('x_final', np.zeros(n))
    with open(path, 'w') as f:
        f.write('\n'.join(out) + '\n')

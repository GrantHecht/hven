"""QP oracle harness I/O: the D4QP dump reader by version (docs/qp-dump-format.md: version 1,
frozen, and version 2) and writer (version 1), and the replay's result-file reader
(qp_oracle_replay.cpp). numpy + scipy only. qpio_selftest.py is its test.

The QP:  min g'x + x'Hx/2  s.t.  Ae x = be,  Ai x <= bi,  lo <= x <= up, where (lo, up) is the
EFFECTIVE box: the real bounds intersected with |x - x0|_inf <= tr about x0 = clamp(seed_x or 0,
lower, upper) when the effective radius (the override when finite, else the opts radius) is
finite. A bound at or beyond infinite_bound in magnitude is absent (stored as +-inf here)."""
import math

try:
    import numpy as np
    import scipy.sparse as sp
except ImportError:  # parse_dump (the grammar) needs neither; qpio_selftest.py runs without them
    np = sp = None


def _f(s):
    return float(s)


class Qp:
    pass


# ---- The dump grammar by version (docs/qp-dump-format.md; the C++ twin is
# tests/qp/support/qp_dump.h, and the two refuse the same things) ----------------------------------

# THE FROZEN VERSION-1 `result` GRAMMAR, inventoried from the 88 checked-in fixtures plus every token
# the version-1 writer can emit. Version 1 is never written again once the writer moves to version
# 2, so this set never grows.
V1_RESULT_KEYS = frozenset({
    # the writer's
    'status', 'minors', 'facts', 'hkc', 'maxiter', 'tcr', 'rk', 'db', 'rb', 'eb', 'pt', 'cr', 'src',
    # the producer note (src=external) and mm_convert.py's matrix name
    'mm',
    # the e2-d4 scratch instrumentation's
    'blk_term', 'cert', 'cert_rej', 'zmcap', 'zmexh', 'retreats', 'exch', 'deferred', 'undec',
    'site', 'solve',
    # the platform-retake scratch dump's (e2-d4/SEQ4_LAKES_qp0.txt)
    'scaled', 'matched', 'retake_refusals'})
# The one prose `result` line of the corpus (e2-d4/YRK_YORKNET_qp26_m42.txt), matched exactly.
V1_PROSE_RESULT = ('result derived from YRK_YORKNET_qp26.txt: warm seed = the walk state at the '
                   'top of pass 42 under the sparse-equil-v2 matched arm M (trust region baked '
                   'into the bounds)')
# Version 2's `result` keys: the switches moved to the `experimental` line.
V2_RESULT_KEYS = frozenset({'status', 'minors', 'facts', 'hkc', 'maxiter', 'tcr', 'src', 'mm'})
_SWITCHES = frozenset({'rk', 'db', 'rb', 'eb', 'pt', 'cr'})

# The library's live QP-layer experimental keys (detail::qp_dump_keys()): name -> (type, absent
# value in dump spelling, or None when no value reproduces the solver from before the key, so a
# dump that predates it refuses). QpDump.ThePythonReadersKeyTableMirrorsTheRegistry checks it
# against the library; a key added there is added here in the same commit.
# BEGIN QP_EXPERIMENTAL_KEYS
QP_EXPERIMENTAL_KEYS = {
    'qp.converged_refinement': ('bool', 'false'),
    'qp.restore_face_before_pricing': ('bool', 'false'),
    'qp.stationarity_witness_reading': ('bool', 'false'),
    'qp.strict_row_certificate': ('bool', 'false'),
}
# END QP_EXPERIMENTAL_KEYS
# The tombstoned QP-layer names: name -> '<kind> in <release> (<replacement>)'.
# BEGIN QP_EXPERIMENTAL_REMOVED
QP_EXPERIMENTAL_REMOVED = {
}
# END QP_EXPERIMENTAL_REMOVED


class DumpError(ValueError):
    pass


def _int(s):
    return len(s) > 0 and (s[1:] if s[0] == '-' else s).isdigit()


def _spelled(typ, v):
    if typ == 'bool':
        return v in ('true', 'false')
    if typ in ('integer', 'enum'):
        return _int(v)
    try:
        float(v)
        return True
    except ValueError:
        return False


def _result_tokens(toks, keys, version, refuse):
    out = {}
    for tok in toks:
        key, eq, value = tok.partition('=')
        if not eq or not key:
            refuse(f"result: '{tok}' is not a key=value token")
        if key not in keys:
            refuse(f"result: '{key}' is not a version-{version} key")
        if key in out:
            refuse(f"result: '{key}' appears twice")
        if key == 'mm':
            ok = value != ''
        elif key == 'src':
            ok = value == 'external' or (version == 1 and value == '1')
        elif key in _SWITCHES:
            ok = value == '1'
        elif key == 'hkc':
            ok = value in ('0', '1')
        else:
            ok = _int(value)
        if not ok:
            refuse(f"result: '{tok}' has a value outside its spelling")
        out[key] = value
    return out


def _experimental(named, keys, removed, external, refuse):
    """The effective QP-layer configuration: name -> value in dump spelling."""
    out = {}
    for name, value in named:
        if name in out:
            refuse(f"experimental: '{name}' appears twice")
        if name in removed:
            refuse(f"experimental: experimental option '{name}' was {removed[name]}")
        if name not in keys:
            refuse(f"experimental: experimental option '{name}' is not known to this reader")
        if not _spelled(keys[name][0], value):
            refuse(f"experimental: '{name}' takes a {keys[name][0]}; got '{value}'")
        out[name] = value
    if not external:
        for name, (_typ, absent) in sorted(keys.items()):
            if name in out:
                continue
            if absent is None:
                refuse(f"the dump predates experimental option '{name}', which has no value that "
                       f"reproduces the solver from before it existed")
            out[name] = absent
    return out


def parse_dump(path, keys=None, removed=None):
    """Reads one dump's text; the header line selects the version's parser (`D4QP 1`, frozen, or
    `D4QP 2`). Anything outside the version's grammar raises DumpError: nothing is skipped
    unread. `keys` / `removed` default to the module's mirror of the library's registry. The data
    sections are checked (arity, counts, number spelling) and kept as text in `q.sections`:
    name -> (header tokens, data lines); load_dump builds the arrays."""
    keys = QP_EXPERIMENTAL_KEYS if keys is None else keys
    removed = QP_EXPERIMENTAL_REMOVED if removed is None else removed
    with open(path) as f:
        lines = f.read().split('\n')
    if lines and lines[-1] == '':
        lines.pop()
    i = 0

    def refuse(why, at=None):
        raise DumpError(f'{path}:{(i if at is None else at)}: {why}')

    if not lines or lines[0] not in ('D4QP 1', 'D4QP 2'):
        refuse(f"the header {lines[0] if lines else ''!r} is not 'D4QP 1' or 'D4QP 2'", 1)
    q = Qp()
    q.path = path
    q.version = ver = int(lines[0][5])
    q.infinite_bound = 1e20
    q.tr_override = math.inf
    i = 1

    def nxt(key):
        nonlocal i
        if i >= len(lines):
            refuse(f"missing the '{key}' line", i + 1)
        t = lines[i].split()
        if not t or t[0] != key:
            refuse(f"expected the '{key}' line", i + 1)
        i += 1
        return t

    def num(s):
        try:
            return float(s)
        except ValueError:
            refuse(f"'{s}' is not a number")

    def integer(s):
        if not _int(s):
            refuse(f"'{s}' is not an integer")
        return int(s)

    t = nxt('dims')
    if len(t) != 4:
        refuse('dims takes 3 integers')
    n, me, mi = integer(t[1]), integer(t[2]), integer(t[3])
    if ver == 2 or (i < len(lines) and lines[i].startswith('infinite_bound ')):
        t = nxt('infinite_bound')
        if len(t) != 2:
            refuse('infinite_bound takes 1 number')
        q.infinite_bound = num(t[1])
    t = nxt('opts')
    if len(t) != 12:
        refuse('opts takes 11 values')
    q.opts = [num(x) for x in t[1:]]
    t = nxt('overrides')
    if len(t) not in (4, 6):
        refuse('overrides takes 3 values, or 5 with the row-accuracy cap')
    q.overrides = [num(x) for x in t[1:]]
    q.tr_override = q.overrides[0]
    t = nxt('warm')
    if len(t) != 8 or t[2] != 'seed' or t[4] != 'hot' or t[6] != 'k0_reused':
        refuse("warm reads 'warm W seed S hot H k0_reused K'")
    for x in t[1::2]:
        integer(x)
    q.has_seed = integer(t[3]) != 0
    t = nxt('result')
    q.result = lines[i - 1]
    tokens = {}
    if ver == 1 and q.result == V1_PROSE_RESULT:
        pass
    elif ver == 1 and len(t) == 3 and t[1] == 'entry' and t[2].startswith('solve=') \
            and _int(t[2][6:]):
        pass
    else:
        tokens = _result_tokens(t[1:], V1_RESULT_KEYS if ver == 1 else V2_RESULT_KEYS, ver, refuse)
    q.result_tokens = tokens
    for arm in ('rk', 'db', 'rb', 'eb', 'pt'):
        if arm in tokens:
            # The degeneracy-arm switches (version 1): the arm the dump recorded no longer exists.
            refuse(f"result token '{arm}={tokens[arm]}' names a QPD degeneracy arm; the degeneracy "
                   'arms were removed in 0.2.0 (the walk now always runs the default path)')
    q.external = tokens.get('src') == 'external'
    named = []
    if ver == 2:
        if q.external:
            if i < len(lines) and lines[i].startswith('experimental'):
                refuse('an external dump carries no experimental line', i + 1)
        else:
            for tok in nxt('experimental')[1:]:
                name, eq, value = tok.partition('=')
                if not eq or not name or not value:
                    refuse(f"experimental: '{tok}' is not a name=value token")
                named.append((name, value))
    q.experimental = _experimental(named, keys, removed, q.external, refuse)
    if ver == 1 and not q.external:
        # Version 1's walk-degen switch tokens (absent: false) are these two keys.
        for tok, name in (('cr', 'qp.converged_refinement'), ('src', 'qp.strict_row_certificate')):
            if tokens.get(tok) == '1' and name in q.experimental:
                q.experimental[name] = 'true'

    vec_keys = {'g', 'be', 'bi', 'lower', 'upper', 'seed_x', 'x_final'}
    mat_keys = {'H', 'Ae', 'Ai'}
    int_keys = {'seed_bound_state', 'seed_ineq_active'}
    if ver == 1:
        int_keys |= {'final_bound_state', 'final_active_ineq'}
    q.sections = {}
    while i < len(lines):
        at = i + 1
        t = lines[i].split()
        i += 1
        if not t:
            refuse('an empty line inside the dump', at)
        k = t[0]
        if k in q.sections:
            refuse(f"the section '{k}' appears twice", at)
        if k in mat_keys:
            if len(t) != 4:
                refuse(f'{k} takes rows cols nnz', at)
            integer(t[1]), integer(t[2])
            cnt = integer(t[3])
        elif k in vec_keys or k in int_keys:
            if len(t) != 2:
                refuse(f'{k} takes a count', at)
            cnt = integer(t[1])
        else:
            refuse(f"'{k}' is not a version-{ver} section", at)
        if i + cnt > len(lines):
            refuse('the section ends early', len(lines) + 1)
        body = lines[i:i + cnt]
        for e in body:
            w = e.split()
            if k in mat_keys:
                if len(w) != 3:
                    refuse(f"{k}: an entry reads 'i j v'")
                integer(w[0]), integer(w[1]), num(w[2])
            elif len(w) != 1:
                refuse(f'{k}: one value per line')
            elif k in int_keys:
                integer(w[0])
            else:
                num(w[0])
        q.sections[k] = (t, body)
        i += cnt
    for req in ('H', 'g', 'Ae', 'be', 'Ai', 'bi', 'lower', 'upper', 'x_final'):
        if req not in q.sections:
            refuse(f"missing the '{req}' section")
    for s in ('seed_x', 'seed_bound_state', 'seed_ineq_active'):
        if (s in q.sections) != q.has_seed:
            refuse(f"the '{s}' section and the warm line's seed flag disagree")
    for k, cnt in (('g', n), ('be', me), ('bi', mi)):
        if len(q.sections[k][1]) != cnt:
            refuse('inconsistent dimensions')
    q.n, q.me, q.mi = n, me, mi
    q.incell_status = int(tokens['status']) if 'status' in tokens else None
    return q


def load_dump(path, keys=None, removed=None):
    """parse_dump, then the arrays (numpy + scipy): the QP, its effective box and the seed."""
    q = parse_dump(path, keys, removed)
    n, me, mi = q.n, q.me, q.mi
    vecs, mats, ivecs = {}, {}, {}
    for k, (t, body) in q.sections.items():
        if len(t) == 4:
            r, c, nnz = int(t[1]), int(t[2]), int(t[3])
            if nnz:
                a = np.array([ln.split() for ln in body], dtype=float).reshape(nnz, 3)
                M = sp.csr_matrix((a[:, 2], (a[:, 0].astype(int), a[:, 1].astype(int))), shape=(r, c))
            else:
                M = sp.csr_matrix((r, c))
            mats[k] = M
        elif k in ('seed_bound_state', 'seed_ineq_active') or k.startswith('final_'):
            ivecs[k] = np.array([int(x) for x in body], dtype=int)
        else:
            vecs[k] = np.array([float(x) for x in body], dtype=float)
    Hu = mats['H']
    q.Hu = Hu
    q.H = (Hu + sp.triu(Hu, 1).T).tocsr()
    q.g = vecs['g']
    q.Ae = mats['Ae']
    q.Ai = mats['Ai']
    if q.Ae.shape != (me, n):
        q.Ae = sp.csr_matrix((me, n))
    if q.Ai.shape != (mi, n):
        q.Ai = sp.csr_matrix((mi, n))
    q.be = vecs['be']
    q.bi = vecs['bi']
    lower = vecs['lower'].copy()
    upper = vecs['upper'].copy()
    ib = q.infinite_bound
    lower[lower <= -ib] = -np.inf
    upper[upper >= ib] = np.inf
    q.lower, q.upper = lower, upper
    q.seed_x = vecs.get('seed_x') if q.has_seed else None
    q.x_final = vecs.get('x_final')
    tr_opt = q.opts[8]
    tr = q.tr_override if math.isfinite(q.tr_override) else tr_opt
    q.tr = tr
    lo, up = lower.copy(), upper.copy()
    x0 = np.zeros(n) if q.seed_x is None else q.seed_x.copy()
    x0 = np.minimum(np.maximum(x0, lower), upper)
    if math.isfinite(tr):
        lo = np.maximum(lo, x0 - tr)
        up = np.minimum(up, x0 + tr)
    q.lo, q.up, q.x0 = lo, up, x0
    return q


def objective(q, x):
    return float(q.g @ x + 0.5 * x @ (q.H @ x))


STATUS = {'optimal', 'iteration_limit', 'infeasible', 'numerical_error', 'threw', 'other', 'refused'}


def load_result(path):
    r = {'k': {}, 's': {}}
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
        if k in ('arm', 'status', 'reason', 'what'):
            r[k] = lines[i - 1].split(' ', 1)[1] if len(t) > 1 else ''
        elif k == 'wall_s':
            r['wall'] = float(t[1])
        elif k == 'k':
            r['k'][t[1]] = float(t[2])
        elif k == 's':
            r['s'][t[1]] = t[2]
        elif k in ('x', 'lambda_e', 'lambda_i', 'z', 'tr_active', 'signs_freed_at', 'proof_e', 'proof_i'):
            cnt = int(t[1])
            v = [float(x) for x in lines[i:i + cnt]]
            r[k] = v if np is None else np.array(v, dtype=float)  # kernel_judge.py runs without numpy
            i += cnt
    return r


def _fmt(v):
    return repr(float(v)) if math.isfinite(v) else ('inf' if v > 0 else '-inf')


def write_dump(path, H_upper, g, Ae, be, Ai, bi, lower, upper, note='src=external'):
    """Writes a cold-start D4QP 2 file (no seed, no trust region) whose result line carries
    `note` (the replay runs a `src=external` dump on default-constructed QpOptions and the default
    experimental configuration; an external dump carries no `experimental` line)."""
    n = len(g)
    me, mi = Ae.shape[0], Ai.shape[0]
    out = ['D4QP 2', f'dims {n} {me} {mi}', 'infinite_bound 1e+20',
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

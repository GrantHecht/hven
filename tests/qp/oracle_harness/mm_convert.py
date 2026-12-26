#!/usr/bin/env python3
"""Corpus B: converts the Maros-Meszaros convex QP set (the qpbenchmark .mat files: minimize
x'Px/2 + q'x + r s.t. l <= Ax <= u, the last n rows of A the identity = the variable bounds,
+-1e20 = none) into cold-start D4QP dumps the replay reads (qpio.write_dump, `src=external`).

Rows: l == u -> an equality row; otherwise a finite u gives a <= row and a finite l gives the
negated row. The identity tail becomes lower/upper (checked; a set without it keeps every row as
a general row). The constant r is dropped (no reading here depends on it). A problem with
n + me + mi > SIZE_CAP is skipped and listed.

usage: mm_convert.py RAWDIR OUTDIR [SIZE_CAP]  -> OUTDIR/<NAME>.txt, OUTDIR/manifest-mm.tsv"""
import hashlib
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

import reserved_names

if __name__ == '__main__':  # before the packages are needed
    _FILES = reserved_names.names_in(sys.argv[1])

import numpy as np
import scipy.io as sio
import scipy.sparse as sp

import qpio

INF = 1e19


def convert(path):
    d = sio.loadmat(path)
    n = int(np.squeeze(d['n']))
    m = int(np.squeeze(d['m']))
    P = sp.csr_matrix(d['P'])
    q = np.asarray(d['q'], dtype=float).ravel()
    A = sp.csr_matrix(d['A'])
    l = np.asarray(d['l'], dtype=float).ravel()
    u = np.asarray(d['u'], dtype=float).ravel()
    if abs(P - P.T).max() > 1e-12 * max(1.0, abs(P).max()):
        # stored as one triangle: symmetrize
        P = sp.triu(P) + sp.triu(P, 1).T
    lower = np.full(n, -np.inf)
    upper = np.full(n, np.inf)
    mg = m
    if m >= n and (A[m - n:] - sp.eye(n)).count_nonzero() == 0:
        lower = np.where(l[m - n:] > -INF, l[m - n:], -np.inf)
        upper = np.where(u[m - n:] < INF, u[m - n:], np.inf)
        mg = m - n
    Ag, lg, ug = A[:mg], l[:mg], u[:mg]
    eq = (lg == ug) & (np.abs(lg) < INF)
    ie_u = ~eq & (ug < INF)
    ie_l = ~eq & (lg > -INF)
    Ae = Ag[np.flatnonzero(eq)]
    be = lg[eq]
    Ai = sp.vstack([Ag[np.flatnonzero(ie_u)], -Ag[np.flatnonzero(ie_l)]]).tocsr()
    bi = np.concatenate([ug[ie_u], -lg[ie_l]])
    return P, q, Ae, be, Ai, bi, lower, upper


def main():
    raw, out = sys.argv[1], sys.argv[2]
    cap = int(sys.argv[3]) if len(sys.argv) > 3 else 20000
    os.makedirs(out, exist_ok=True)
    man = open(os.path.join(out, 'manifest-mm.tsv'), 'w')
    for fn in _FILES:
        if not fn.endswith('.mat'):
            continue
        name = fn[:-4]
        P, q, Ae, be, Ai, bi, lo, up = convert(os.path.join(raw, fn))
        n, me, mi = len(q), Ae.shape[0], Ai.shape[0]
        if n + me + mi > cap:
            print(f'skip {name} n={n} me={me} mi={mi} (size cap {cap})')
            continue
        dst = os.path.join(out, name + '.txt')
        qpio.write_dump(dst, sp.triu(P), q, Ae, be, Ai, bi, lo, up, note=f'src=external mm={name}')
        h = hashlib.sha256(open(dst, 'rb').read()).hexdigest()
        # manifest columns as corpus_a's: id label problem depth major site kind seq status n me mi bytes sha256
        man.write('\t'.join(map(str, [f'B/mm/{name}.txt', 'mm', name, 0, -1, 'cold', 'mm', 0, -1, n, me, mi,
                                      os.path.getsize(dst), h])) + '\n')
    man.close()


if __name__ == '__main__':
    main()

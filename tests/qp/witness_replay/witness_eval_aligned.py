#!/usr/bin/env python3
# Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
# (see LICENSE).
"""Offline reference for leg L4: variant M8z of the stationarity-witness reading, ALIGNED to the
v3 delta spec and to the library (src/qp/walk/stationarity_witness.cpp).

usage: witness_eval_aligned.py <out.tsv> <dump-file-or-dir>...

Derived from offline/witness_eval_M8z_original.py (the design agent's scratch tool, copied
byte-for-byte beside it) and the loader of offline/ref_qp_original.py. The original is the
EVIDENCE for the delta's tables and is never edited; this copy is changed ONLY where the spec,
settler amendment C601 A12 or settler decision C605(2) says so. Every alignment edit is listed
here; nothing else differs in the algebra (weights, regularization, refinement, dsytrf/dsytrs).

ALIGNMENT EDITS (original -> aligned)

 E1  Candidate order (C601 A12; delta section 1 step 3): the original ran the candidates
     {lambda^, null} + stage-1 + stage-2 and then added a snapped copy of EVERY candidate, and
     picked the best over all of them. Aligned: lambda^, null, stage-1 k = 0, 1, 2, stage-2
     k = 0, 1, 2, in that order, and the walk STOPS at the first candidate with rho <= 1 (exact).
 E2  The snap is dropped (C601 A5): no candidate is snapped.
 E3  A failed stage 2 is a numerical skip (C601 A12). The original ignored it silently
     (`if st2 is not None`) and carried on with the candidates it had. A failed stage 1 was
     already a skip. Skips here: non-finite K, b or iterate; dsytrf info > 0 (exactly singular).
 E4  Zero-magnitude weights use the INPUT positive weights only (C605 decision 2). The original's
     `neighbour_fill` mutated w in place, so a filled column's weight fed the next column's fill
     and the result depended on the column order.
 E5  Selection (delta section 1 step 4): key = (rank, rho, candidate order), rank 0 = rho <= 1,
     rank 1 = rho_loc <= 1, rank 2 otherwise, taken over every candidate the walk evaluated. The
     original selected with the same key but over the snap-augmented list, and (see E9) tested the
     tier on the selected candidate alone.
 E6  Stage 2 seed: "the best stage-1 LS iterate" is the one with the smallest rho, earliest on a
     tie -- the library's reading of the spec (the original keyed on (rank, rho)). SEED_KEY=rank in
     the environment restores the original key, to measure whether the two ever differ.
 E7  Check over C, not over every free column (C601 A3): rho, rho_loc, rho_comp and kappa_req are
     maxima over the component's columns. (Free columns outside C touch no row of U and passed at
     lambda^, so this only matters for the VALUE of rho when it is <= 1.)
 E8  Component order: C ascending by column, U = equality rows ascending then working inequality
     rows ascending (delta section 1 step 2). The original used traversal order.
 E9  Component-only (C601 A8): the tier applies when SOME evaluated candidate has rho_comp <= 1;
     the bucket is read from the MINIMUM kappa_req over the candidates (original: the selected
     candidate's own). Buckets (<=1e4, <=1e8, <=1e16, above or infinite) as in the delta.
 E10 Rowless (C601 A12): per failing column of the best candidate -- a refusal is rowless when
     some column with rho_i > 1 touches no row of U (U = empty included). The original had no
     rowless tier.
 E11 The failing test is the spec's: rho_i = e_i / (tau t_i) with 0/0 = 0, e > 0 over t = 0 = inf,
     and t_i = max(|g|, |Hx|, |atl|) with NO |z| (the original's t0z joined |z|; on a free column z
     is exported as 0, so this changes nothing on the corpus, but it is the spec).
 E12 The three witness flags, which the original did not compute in the delta's form: the sign
     refusal (gate sign function at lambda*_i, z*, scale from free_block_stationarity at lambda*),
     the bound sign flip (per touched pinned column, beyond rounding, z^ side at t^ and z* side at
     t*), and the data-half refusal (certificate_reading/certificate_data_half_holds on
     (x, lambda*, z*)); z* = r(lambda*) from scratch on touched pinned columns (C601 A1).
 E13 M = Omega B D is formed by multiplying by 1/||.|| and lambda_start + yhat * (1/||.||), like
     the library (the original divided); delta is the literal 1e-8.

AMENDMENT EDITS (settler C621, after leg L4; the library amendment of the same commit range)

 E14 The row snap, restored (C601 A5's drop reversed) in the library's form: the rounding-zero set
     S is the fixed point S_0 = {u : lambda_u != 0}, S <- {u in S : |a_uk lambda_u| <= KZ u T_k(S)
     at every stored nonzero with T_k(S) > 0}, T_k(S) = max(|g_k|, |(Hx)_k|, max over rows NOT in S
     of |a_vk lambda_v|), KZ = 100 (kCertificateGateRoundingZeroFactor). Candidates: lambda^ (0),
     snap(lambda^) (1, only when S is not empty), null (2), snap(stage-1 iterate k) (3-5),
     snap(stage-2 iterate k) (6-8); stage 2 is seeded from the best (snapped) stage-1 candidate.
 E15 The bound-sign-flip reading subtracts nu_k = sum over S rows through k of |a_uk lambda_u| from
     each side's wrongness (z^ side at S(lambda^), z* side at S(lambda*)).

 E16 The exit data-half reading (AMENDMENT-QPCS-M8 section 3, adopted by settler ruling; AMENDMENT
     section 5 row 12): `exit_data_half_refusal` = NOT data_half_holds on the EXPORTED point and
     multipliers (x, lambda^_e, lambda^_i, z^) with the dump's own tolerances (feasibility_tol,
     optimality_tol). It is computed for every dump whatever its tier (including the early skips: a
     non-finite exported vector reads as a refusal) and is not a term of `clean`. Output column
     `exit_data_half_refusal`, appended last.

 Diagnostic switches (all default to the reference; none is used to produce the L4 reference):
 SNAPMODE=none (E14 off: the pre-amendment candidate list and ids), FLIPNOISE=0 (E15 off),
 LIVE=own (the delta's literal one-shot own-excluded scale) or LIVE=data (only columns with g or Hx
 nonzero are tested), FMA=1 (lambda_start + dscale * yhat fused with math.fma -- the production
 contraction L4 identified; this emulation reproduces the L4 production replay's tiers 1,116/1,116
 on the pre-amendment reference), PERTURB=<seed> with PAMP (every iterate component perturbed by
 xi * PAMP * u * (|lambda_start| + |dscale yhat|), a rounding stress test).

Output: one line per dump, columns as hven_witness_replay prints them plus rho_loc, rho_comp and
kappa_min of the selected candidate (the deciding quantities compare_l4.py reads at a boundary), and
nsnap (rows the snap zeroed in the winning candidate), snapnear / snapcalls / snapmargin (snap
decisions within a factor 2 of the threshold, snap evaluations, and the smallest |log2| margin), and
the report-only exact/floor columns dcol / r_over_exact / r_over_floor (exact and floor tiers), and
the last column exit_data_half_refusal (E16).
Run with the numpy/scipy venv, `python -I`.
"""
import glob
import math
import os
import sys

import ctypes

import numpy as np
from scipy.linalg import lapack

U = 2.0 ** -53
KW = 100.0
TAU_FACTOR = 10.0
DELTA = 1e-8
NREF = 2
HARD = float(os.environ.get("HARD", str(2.0 ** 53)))  # the delta's 2^53 (set to 1 only to study M-mutants)
SEED_KEY = os.environ.get("SEED_KEY", "rho")
SNAPMODE = os.environ.get("SNAPMODE", "rt")  # AMENDMENT: "rt" = read-through row snap (the amendment); "none" = the aligned L4 reference
FMA = os.environ.get("FMA", "") == "1"  # emulate a fused multiply-add in lam_start + dscale * yhat (the production-flag mechanism)
PERTURB = os.environ.get("PERTURB", "")  # integer seed: perturb every LS iterate component by xi * PAMP * u * (|lam_start| + |dscale yhat|), xi ~ U[-1, 1]
PAMP = float(os.environ.get("PAMP", "4"))
LIVE = os.environ.get("LIVE", "fp")  # AMENDMENT: "data" = a column joins the snap test only if g_k or (Hx)_k is nonzero; "own" = the delta literal (t^(-u)_k > 0)
FLIPNOISE = os.environ.get("FLIPNOISE", "1") == "1"  # AMENDMENT: the flip reading subtracts the rounding-zero rows' share of z
SNAP = os.environ.get("SNAP", "")  # "col" restores the original's snap candidates (E2 reversed): DIAGNOSTIC ablation only
KZ = float(os.environ.get("KZ", "100"))  # kappa_z; KZ=10 / KZ=1000 = the review's L2 sensitivity runs (report only, never to choose)
MAX_N = 1500
INF = float("inf")
_rng = None


def load(path):
    """The QPCSDUMP 1 loader of ref_qp_original.py (unchanged)."""
    d = {}
    with open(path) as f:
        lines = f.read().split("\n")
    i = 0

    def nxt():
        nonlocal i
        s = lines[i]
        i += 1
        return s

    assert nxt().startswith("QPCSDUMP")
    d["why"] = nxt().split(None, 1)[1]
    d["meta"] = nxt()[5:]
    _, n, me, mi = nxt().split()
    n, me, mi = int(n), int(me), int(mi)
    d["n"], d["me"], d["mi"] = n, me, mi
    d["inf"] = float(nxt().split()[1])
    o = nxt().split()
    d["delta"], d["mu"], d["ftol"], d["otol"] = map(float, o[1:5])
    while i < len(lines):
        s = nxt().strip()
        if not s:
            continue
        p = s.split()
        name = p[0]
        if name in ("H", "Ae", "Ai"):
            r, c, nnz = int(p[1]), int(p[2]), int(p[3])
            M = np.zeros((r, c))
            for _ in range(nnz):
                a, b, v = nxt().split()
                M[int(a), int(b)] = float(v)
            if name == "H":
                M = M + np.triu(M, 1).T
            d[name] = M
        elif name in ("bound_state", "active_ineq"):
            k = int(p[1])
            d[name] = [int(nxt()) for _ in range(k)]
        else:
            k = int(p[1])
            d[name] = np.array([float(nxt()) for _ in range(k)])
    return d


# LAPACK=mkl (diagnostic, NOT the reference): factor and solve with MKL's own dsytrf/dsytrs through
# ctypes (the factorization the library calls), to attribute a replay/offline difference to the
# LAPACK implementation (scipy's bundled one vs MKL) rather than to the algebra. The reference
# numbers are the default (scipy LAPACK, as in the design agent's M8z run).
_MKL = None
if os.environ.get("LAPACK", "scipy") == "mkl":
    _MKL = ctypes.CDLL(os.environ.get("MKL_RT", "/opt/intel/oneapi/mkl/latest/lib/libmkl_rt.so"))


def _p(v):
    return ctypes.byref(v)


def dsytrf(K):
    """(factor, pivots, info) of the UPPER triangle of K."""
    if _MKL is None:
        lu, piv, info = lapack.dsytrf(K, lower=0)
        return (lu, piv), info
    a = np.asfortranarray(K.copy())
    n = ctypes.c_int(a.shape[0])
    lda = ctypes.c_int(a.shape[0])
    ipiv = np.zeros(a.shape[0], dtype=np.int32)
    info = ctypes.c_int(0)
    uplo = ctypes.c_char(b"U")
    work = ctypes.c_double(0.0)
    lwork = ctypes.c_int(-1)
    _MKL.dsytrf_(_p(uplo), _p(n), a.ctypes.data_as(ctypes.c_void_p), _p(lda), ipiv.ctypes.data_as(ctypes.c_void_p),
                 _p(work), _p(lwork), _p(info))
    lw = max(1, int(work.value))
    wk = np.zeros(lw)
    lwork = ctypes.c_int(lw)
    _MKL.dsytrf_(_p(uplo), _p(n), a.ctypes.data_as(ctypes.c_void_p), _p(lda), ipiv.ctypes.data_as(ctypes.c_void_p),
                 wk.ctypes.data_as(ctypes.c_void_p), _p(lwork), _p(info))
    return (a, ipiv), info.value


def dsytrs(fac, rhs):
    if _MKL is None:
        lu, piv = fac
        return lapack.dsytrs(lu, piv, rhs, lower=0)
    a, ipiv = fac
    b = np.asfortranarray(rhs.reshape(-1, 1).copy())
    n = ctypes.c_int(a.shape[0])
    nrhs = ctypes.c_int(1)
    lda = ctypes.c_int(a.shape[0])
    ldb = ctypes.c_int(a.shape[0])
    info = ctypes.c_int(0)
    uplo = ctypes.c_char(b"U")
    _MKL.dsytrs_(_p(uplo), _p(n), _p(nrhs), a.ctypes.data_as(ctypes.c_void_p), _p(lda),
                 ipiv.ctypes.data_as(ctypes.c_void_p), b.ctypes.data_as(ctypes.c_void_p), _p(ldb), _p(info))
    return b[:, 0].copy(), info.value


def ratio(e, t, tau):
    """rho_i = e / (tau t), 0/0 = 0, e > 0 over t = 0 = +inf."""
    with np.errstate(divide="ignore", invalid="ignore"):
        return np.where(e == 0, 0.0, np.where(t > 0, e / (tau * np.where(t > 0, t, 1.0)), INF))


def analyse(d):
    n, me, mi = d["n"], d["me"], d["mi"]
    H, g, x = d["H"], d["g"], d["x"]
    Ae = d["Ae"] if me else np.zeros((0, n))
    Ai = d["Ai"] if mi else np.zeros((0, n))
    be = d["be"] if me else np.zeros(0)
    bi = d["bi"] if mi else np.zeros(0)
    le = d["lambda_e"] if me else np.zeros(0)
    li = d["lambda_i"] if mi else np.zeros(0)
    z = d["z"]
    lower, upper = d["lower"], d["upper"]
    bs = np.array(d["bound_state"])
    aw = sorted(d["active_ineq"])
    otol, ftol = d["otol"], d["ftol"]
    tau = TAU_FACTOR * otol
    free = bs == 0
    res = dict(F=0, C=0, U=0, rho_hat=0.0, tier="numerical_skip", bucket=-1, win=-1, rho=0.0,
               sign=0, flip=0, dhalf=0, nfac=0, rho_loc=0.0, rho_comp=0.0, kmin=0.0,
               nsnap=0, snapnear=0, snapcalls=0, snapmargin=INF, dcol=-1, r_over_exact=0.0, r_over_floor=0.0)

    if not (np.isfinite(x).all() and np.isfinite(le).all() and np.isfinite(li).all() and np.isfinite(z).all()):
        return res
    hx = H @ x
    cH = (H != 0).sum(1) + 1.0
    cnt = cH + (Ae != 0).sum(0) + (Ai != 0).sum(0)
    absA_e, absA_i = np.abs(Ae), np.abs(Ai)
    mHg = np.abs(H) @ np.abs(x) + np.abs(g)

    def reading(le_, li_):
        atl = Ae.T @ le_ + Ai.T @ li_
        r = hx + g + atl
        mA = absA_e.T @ np.abs(le_) + absA_i.T @ np.abs(li_)
        m = mHg + mA
        base = np.abs(r) - cnt * U * m
        e = np.maximum(0.0, base)
        t = np.maximum.reduce([np.abs(g), np.abs(hx), np.abs(atl)])
        return r, base, e, t, mA, m

    r0, base0, e0, t0, mA0, m0 = reading(le, li)
    if not (np.isfinite(r0[free]).all() and np.isfinite(m0[free]).all() and np.isfinite(t0[free]).all()):
        return res
    rho_i0 = ratio(e0, t0, tau)
    failing = [i for i in range(n) if free[i] and not (rho_i0[i] <= 1.0)]
    res["F"] = len(failing)
    res["rho_hat"] = float(rho_i0[free].max()) if free.any() else 0.0
    res["rho"] = res["rho_hat"]

    # ---- tier L
    if not failing:
        res["tier"] = "column_local"
        return res

    # ---- the component (E8: sorted)
    col_in = np.zeros(n, bool)
    eq_in = np.zeros(me, bool)
    in_in = np.zeros(mi, bool)
    awset = set(aw)
    stack = list(failing)
    col_in[failing] = True
    while stack:
        i = stack.pop()
        for j in np.nonzero(Ae[:, i])[0]:
            if eq_in[j]:
                continue
            eq_in[j] = True
            for k in np.nonzero(Ae[j])[0]:
                if free[k] and not col_in[k]:
                    col_in[k] = True
                    stack.append(k)
        for j in np.nonzero(Ai[:, i])[0]:
            if in_in[j] or j not in awset:
                continue
            in_in[j] = True
            for k in np.nonzero(Ai[j])[0]:
                if free[k] and not col_in[k]:
                    col_in[k] = True
                    stack.append(k)
    cols = np.nonzero(col_in)[0]
    rows = [(0, int(j)) for j in np.nonzero(eq_in)[0]] + [(1, int(j)) for j in np.nonzero(in_in)[0]]
    nc, nu = len(cols), len(rows)
    res["C"], res["U"] = int(nc), int(nu)
    if nc + nu > MAX_N:
        res["tier"] = "size_skip"
        return res

    B = np.zeros((nc, nu))
    lam0 = np.zeros(nu)
    for u, (k, j) in enumerate(rows):
        B[:, u] = (Ae if k == 0 else Ai)[j, cols]
        lam0[u] = (le if k == 0 else li)[j]
    col_deg = (B != 0).sum(1)
    col_abs_sum = np.abs(B).sum(1)
    pinned_touched = sorted({int(k) for (kk, j) in rows for k in np.nonzero((Ae if kk == 0 else Ai)[j])[0] if not free[k]})

    def lam_of(lam_u):
        le2, li2 = le.copy(), li.copy()
        for u, (k, j) in enumerate(rows):
            if k == 0:
                le2[j] = lam_u[u]
            else:
                li2[j] = lam_u[u]
        return le2, li2

    class Skip(Exception):
        pass

    row_vec = [(Ae if k == 0 else Ai)[j] for (k, j) in rows]
    row_supp = [np.nonzero(a)[0] for a in row_vec]

    def row_noise(lam_u):
        """AMENDMENT: the rounding-zero row set S*(lam_u) and per-row margins.

        LIVE=fp (the amendment): S_0 = {u in U : lam_u != 0}; repeat S <- {u in S : for every stored
        nonzero a_uk (any column) with T_k(S) > 0, |a_uk lam_u| <= KZ u T_k(S)}, where
        T_k(S) = max(|g_k|, |(Hx)_k|, max over rows v NOT in S (all rows, U or not) of |a_vk lam_v|),
        until S stops changing. Each pass removes every violator at once (order-free); T_k only grows
        as S shrinks, so the sequence is decreasing and ends in at most |U| passes.
        LIVE=own: the delta's literal one-shot rule, T = max(|g|, |Hx|, |atl - a_uk lam_u|).
        LIVE=data: one-shot, only columns with g_k or (Hx)_k nonzero are tested (rejected rule).
        Returns (fires[u], margin[u]); margin = min over tested k of KZ u T_k / |a_uk lam_u| at the
        final S (inf when nothing is tested, nan when lam_u == 0)."""
        le2, li2 = lam_of(lam_u)
        fires = np.zeros(nu, bool)
        margin = np.full(nu, np.nan)
        if LIVE in ("own", "data"):
            atl = Ae.T @ le2 + Ai.T @ li2
            for u in range(nu):
                if lam_u[u] == 0.0:
                    continue
                a = row_vec[u]
                supp = row_supp[u]
                own = a[supp] * lam_u[u]
                tex = np.maximum.reduce([np.abs(g[supp]), np.abs(hx[supp]), np.abs(atl[supp] - own)])
                if LIVE == "data":
                    live = np.maximum(np.abs(g[supp]), np.abs(hx[supp])) > 0
                else:
                    live = tex > 0
                fires[u] = bool(np.all(np.abs(own[live]) <= KZ * U * tex[live]))
                if live.any():
                    with np.errstate(divide="ignore"):
                        margin[u] = float(np.min(KZ * U * tex[live] / np.abs(own[live])))
                else:
                    margin[u] = INF
            return fires, margin
        # LIVE == "fp"
        base = np.maximum(np.abs(g), np.abs(hx))
        in_u_e = np.zeros(me, bool)
        in_u_i = np.zeros(mi, bool)
        for (k, j) in rows:
            (in_u_e if k == 0 else in_u_i)[j] = True
        # terms of rows outside U never snap: they always count in T
        Tout = base.copy()
        if me:
            te = np.abs(Ae) * np.abs(le2)[:, None]
            te[in_u_e] = 0.0
            Tout = np.maximum(Tout, te.max(0))
        if mi:
            ti = np.abs(Ai) * np.abs(li2)[:, None]
            ti[in_u_i] = 0.0
            Tout = np.maximum(Tout, ti.max(0))
        terms = [np.abs(row_vec[u][row_supp[u]] * lam_u[u]) for u in range(nu)]
        S = np.array([lam_u[u] != 0.0 for u in range(nu)])
        while True:
            T = Tout.copy()
            for u in range(nu):
                if not S[u]:
                    np.maximum.at(T, row_supp[u], terms[u])
            keep = S.copy()
            for u in np.nonzero(S)[0]:
                Tk = T[row_supp[u]]
                live = Tk > 0
                if not np.all(terms[u][live] <= KZ * U * Tk[live]):
                    keep[u] = False
            if (keep == S).all():
                break
            S = keep
        fires = S
        T = Tout.copy()
        for u in range(nu):
            if not S[u]:
                np.maximum.at(T, row_supp[u], terms[u])
        for u in range(nu):
            if lam_u[u] == 0.0:
                continue
            Tk = T[row_supp[u]]
            live = Tk > 0
            if live.any():
                with np.errstate(divide="ignore"):
                    margin[u] = float(np.min(KZ * U * Tk[live] / terms[u][live]))
            else:
                margin[u] = INF
        return fires, margin

    def snap_rt(lam_u):
        """AMENDMENT: the read-through snap -- every rounding-zero row (decided simultaneously on the
        un-snapped lam_u) reads as exactly 0.0."""
        fires, margin = row_noise(lam_u)
        res["snapcalls"] += 1
        fin = margin[np.isfinite(margin)]
        if fin.size:
            res["snapnear"] += int(np.sum((fin >= 0.5) & (fin <= 2.0)))
            res["snapmargin"] = min(res["snapmargin"], float(np.min(np.abs(np.log2(fin)))))
        out = lam_u.copy()
        out[fires] = 0.0
        return out, int(fires.sum())

    def flip_noise(lam_u):
        """AMENDMENT (flip reading): nu_k = sum over U rows through k that are rounding-zero at lam_u
        of |a_uk lam_u| -- the share of z_k that rounding-zero multipliers put there."""
        nuv = np.zeros(n)
        if not FLIPNOISE:
            return nuv
        fires, _ = row_noise(lam_u)
        for u in range(nu):
            if fires[u]:
                supp = row_supp[u]
                nuv[supp] += np.abs(row_vec[u][supp] * lam_u[u])
        return nuv

    def evaluate(lam_u):
        """R(lambda*) from scratch over C (E7), the three floors, kappa_req."""
        lam_max = float(np.abs(lam_u).max()) if nu else 0.0
        if not math.isfinite(lam_max):
            raise Skip()
        le2, li2 = lam_of(lam_u)
        r, base, e, t, mA, m = reading(le2, li2)
        if not (np.isfinite(r[cols]).all() and np.isfinite(m[cols]).all() and np.isfinite(t[cols]).all()):
            raise Skip()
        rc, bc, ec, tc, mAc, mc = r[cols], base[cols], e[cols], t[cols], mA[cols], m[cols]
        e_loc = np.maximum(0.0, bc - KW * U * mAc)
        e_comp = np.maximum(0.0, bc - KW * U * col_abs_sum * lam_max)
        rho_col = ratio(ec, tc, tau)
        bad = ec > tau * tc
        kreq = 0.0
        if bad.any():
            den = U * mAc[bad]
            kreq = float(np.max(np.where(den > 0, (ec[bad] - tau * tc[bad]) / np.where(den > 0, den, 1), INF)))
        return dict(lam=lam_u, rho=float(rho_col.max()), rho_loc=float(ratio(e_loc, tc, tau).max()),
                    rho_comp=float(ratio(e_comp, tc, tau).max()), kreq=kreq, rho_col=rho_col,
                    r=rc, m=mc, mA=mAc, t=tc, le=le2, li=li2, rfull=r, mfull=m, tfull=t, mAfull=mA)

    def rank(c):
        return 0 if c["rho"] <= 1.0 else (1 if c["rho_loc"] <= 1.0 else 2)

    def fill_zero_weights(w_in):
        """E4: zero-magnitude columns weigh HARD x the heaviest row-relative weight of a neighbour,
        from the INPUT's positive weights only."""
        w = w_in.copy()
        Babs = np.abs(B)
        col_max = np.zeros(nu)
        for j in range(nu):
            pos = w_in > 0
            if pos.any():
                col_max[j] = (w_in[pos] * Babs[pos, j]).max()
        for a in np.nonzero(w_in <= 0)[0]:
            best = 0.0
            for j in range(nu):
                if B[a, j] != 0 and col_max[j] > 0:
                    best = max(best, col_max[j] / Babs[a, j])
            w[a] = best * HARD if best > 0 else 1.0
        return w

    def run_stage(omega, lam_start, r_start, out):
        """K = [[I, M], [M', -delta^2 I]] by dsytrf (upper), first solve + NREF refinements toward the
        unregularized system on the same factor. Returns the iterates, or None = numerical skip (E3)."""
        Bw = B * omega[:, None]
        cn = np.sqrt((Bw * Bw).sum(0))
        dscale = np.where((cn > 0) & np.isfinite(cn), 1.0 / np.where(cn > 0, cn, 1.0), 1.0)
        M = Bw * dscale[None, :]
        b = -(omega * r_start)
        if not (np.isfinite(M).all() and np.isfinite(b).all()):
            return None
        N = nc + nu
        K = np.zeros((N, N))
        K[:nc, :nc] = np.eye(nc)
        K[:nc, nc:] = M
        K[nc:, :nc] = M.T
        K[nc:, nc:] = -DELTA * DELTA * np.eye(nu)
        out["nfac"] += 1
        fac, info = dsytrf(K)
        if info != 0:
            return None
        its = []
        yhat = np.zeros(nu)
        s = np.zeros(nc)
        for _ in range(NREF + 1):
            f1 = b - s - M @ yhat
            f2 = -(M.T @ s)
            sol, info2 = dsytrs(fac, np.concatenate([f1, f2]))
            if info2 != 0 or not np.isfinite(sol).all():
                return None
            s = s + sol[:nc]
            yhat = yhat + sol[nc:]
            if FMA:
                cand = np.array([math.fma(float(dscale[j]), float(yhat[j]), float(lam_start[j])) for j in range(nu)])
            else:
                cand = lam_start + dscale * yhat
            if PERTURB:
                xi = _rng.uniform(-1.0, 1.0, nu)
                cand = cand + xi * PAMP * U * (np.abs(lam_start) + np.abs(dscale * yhat))
            if not np.isfinite(cand).all():
                return None
            its.append(cand)
        return its

    # ---- the candidates, in the spec's order, stopping at the first exact one (E1, E2)
    cands = []

    def add(cid, lam_u):
        c = evaluate(lam_u)
        c["id"] = cid
        cands.append(c)
        return c["rho"] <= 1.0

    RT = SNAPMODE == "rt"
    ID_NULL, ID_S1, ID_S2 = (2, 3, 6) if RT else (1, 2, 5)

    def add_snapped(cid, lam_u):
        """AMENDMENT: in read-through mode every LS iterate is read as snap(iterate)."""
        if RT:
            lam_u, k = snap_rt(lam_u)
        else:
            k = 0
        ok = add(cid, lam_u)
        cands[-1]["nsnap"] = k
        return ok

    found = False
    try:
        found = add(0, lam0.copy())
        cands[-1]["nsnap"] = 0
        if not found and nu > 0 and RT:
            # AMENDMENT: snap(lambda^) is candidate 1 when it differs from lambda^.
            s_hat, k_hat = snap_rt(lam0)
            if k_hat > 0:
                found = add(1, s_hat)
                cands[-1]["nsnap"] = k_hat
        if not found and nu > 0:
            found = add(ID_NULL, np.zeros(nu))
            cands[-1]["nsnap"] = 0
            if not found:
                hat = cands[0]
                w1 = np.where(hat["m"] > 0, 1.0 / np.where(hat["m"] > 0, hat["m"], 1.0), 0.0)
                its1 = run_stage(fill_zero_weights(w1), lam0, hat["r"], res)
                if its1 is None:
                    raise Skip()
                first1 = len(cands)
                for k, lam_u in enumerate(its1):
                    if add_snapped(ID_S1 + k, lam_u):
                        found = True
                        break
                if not found:
                    st1 = cands[first1:first1 + len(its1)]
                    best1 = 0
                    for k in range(1, len(st1)):
                        if SEED_KEY == "rank":
                            better = (rank(st1[k]), st1[k]["rho"]) < (rank(st1[best1]), st1[best1]["rho"])
                        else:
                            better = st1[k]["rho"] < st1[best1]["rho"]
                        if better:
                            best1 = k
                    seed = st1[best1]
                    tol = tau * seed["t"] + cnt[cols] * U * seed["m"]
                    w2 = np.where(tol > 0, 1.0 / np.where(tol > 0, tol, 1.0), 0.0)
                    its2 = run_stage(fill_zero_weights(w2), seed["lam"], seed["r"], res)
                    if its2 is None:
                        raise Skip()
                    for k, lam_u in enumerate(its2):
                        if add_snapped(ID_S2 + k, lam_u):
                            found = True
                            break
    except Skip:
        res["tier"] = "numerical_skip"
        res["win"] = -1
        res["bucket"] = -1
        return res

    if SNAP == "col" and not found:
        # Ablation of E2 (diagnostic): the original's per-column rounding-zero snap of every candidate.
        def snap(lam_u):
            le2, li2 = lam_of(lam_u)
            atl = Ae.T @ le2 + Ai.T @ li2
            out_l = lam_u.copy()
            for u, (k, j) in enumerate(rows):
                a = (Ae if k == 0 else Ai)[j]
                supp = np.nonzero(a)[0]
                own = a[supp] * lam_u[u]
                tex = np.maximum.reduce([np.abs(g[supp]), np.abs(hx[supp]), np.abs(atl[supp] - own)])
                live = tex > 0
                if np.all(np.abs(own[live]) <= KZ * U * tex[live]):
                    out_l[u] = 0.0
            return out_l
        try:
            for c in list(cands):
                if add(10 + c["id"], snap(c["lam"])):
                    found = True
                    break
        except Skip:
            pass
    # ---- selection (E5)
    best = cands[0]
    for c in cands:
        if rank(c) < rank(best) or (rank(c) == rank(best) and c["rho"] < best["rho"]):
            best = c
    if found:
        best = cands[-1]
    res["nsnap"] = best.get("nsnap", 0)
    res.update(win=best["id"], rho=best["rho"], rho_loc=best["rho_loc"], rho_comp=best["rho_comp"],
               kmin=min(c["kreq"] for c in cands))
    rk = rank(best)
    if rk == 0:
        res["tier"] = "exact"
    elif rk == 1:
        res["tier"] = "floor"
    else:
        if any(c["rho_comp"] <= 1.0 for c in cands):  # E9
            k = res["kmin"]
            res["tier"] = "component_only"
            res["bucket"] = 0 if k <= 1e4 else (1 if k <= 1e8 else (2 if k <= 1e16 else 3))
        else:
            rowless = bool(np.any((best["rho_col"] > 1.0) & (col_deg == 0)))  # E10
            res["tier"] = "rowless" if rowless else "refusal"
        return res

    # ---- the exact/floor report (settler ruling on L4, option (a); report only, never compared):
    # over every FREE column at the winner, the column with the largest exact-allowance excess ratio
    # (ties: the larger |r|/(c u m)), and its |r| against the exact allowance c u m and the floor
    # allowance c u m + kappa_w u mA. Same definition as hven_witness_replay's PassResidual.
    rf, mf, mAf, tf = best["rfull"], best["mfull"], best["mAfull"], best["tfull"]
    dbest = (-1.0, -1.0)
    for i in range(n):
        if not free[i]:
            continue
        ex = cnt[i] * U * mf[i]
        fl = ex + KW * U * mAf[i]
        rho_i = float(ratio(np.array([max(0.0, abs(rf[i]) - ex)]), np.array([tf[i]]), tau)[0])
        rx = abs(rf[i]) / ex if ex > 0 else (0.0 if rf[i] == 0 else INF)
        if (rho_i, rx) > dbest:
            dbest = (rho_i, rx)
            res["dcol"] = i
            res["r_over_exact"] = rx
            res["r_over_floor"] = abs(rf[i]) / fl if fl > 0 else (0.0 if rf[i] == 0 else INF)

    # ---- the three witness flags on (x, lambda*, z*) (E12)
    le_s, li_s = best["le"], best["li"]
    rfull, mfull, tfull = best["rfull"], best["mfull"], best["tfull"]
    z_star = z.copy()
    for k in pinned_touched:
        z_star[k] = rfull[k]  # from scratch, never z^ + B dlambda (C601 A1)
    if not np.isfinite(z_star).all():
        res.update(tier="numerical_skip", win=-1, bucket=-1)
        return res
    # (a) sign: the gate's own function at (lambda*_i, z*), scale from free_block_stationarity at lambda*
    ww = 0.0
    for j in aw:
        ww = max(ww, -li_s[j])
    for k in range(n):
        if bs[k] == 1:
            ww = max(ww, -z_star[k])
        elif bs[k] == 2:
            ww = max(ww, z_star[k])
    scale_star = max([1.0, float(np.abs(hx).max(initial=0)), float(np.abs(g).max(initial=0)),
                      float(np.abs(Ae.T @ le_s).max(initial=0)) if me else 0.0,
                      float(np.abs(Ai.T @ li_s).max(initial=0)) if mi else 0.0])
    res["sign"] = int(not (ww <= otol * scale_star))
    # (b) bound sign flip: per touched pinned column, beyond rounding; z^ side at t^, z* side at t*
    nu_hat = flip_noise(lam0)
    nu_star = flip_noise(best["lam"])
    for k in pinned_touched:
        if bs[k] not in (1, 2):
            continue
        sgn = -1.0 if bs[k] == 1 else 1.0
        wrong_hat = sgn * z[k] - cnt[k] * U * m0[k] - nu_hat[k]
        wrong_star = sgn * z_star[k] - cnt[k] * U * mfull[k] - nu_star[k]
        if (wrong_star > otol * tfull[k]) and not (wrong_hat > otol * t0[k]):
            res["flip"] = 1
    # (c) data half on (x, lambda*, z*)
    res["dhalf"] = int(not data_half_holds(d, x, le_s, li_s, z_star, bs, aw, hx, Ae, Ai, be, bi, cnt, ftol, otol))
    return res


def exit_data_half_refusal(d):
    """E16: the data half read on the exported (x, lambda^, z^), whatever the tier."""
    n, me, mi = d["n"], d["me"], d["mi"]
    H, x = d["H"], d["x"]
    Ae = d["Ae"] if me else np.zeros((0, n))
    Ai = d["Ai"] if mi else np.zeros((0, n))
    be = d["be"] if me else np.zeros(0)
    bi = d["bi"] if mi else np.zeros(0)
    le = d["lambda_e"] if me else np.zeros(0)
    li = d["lambda_i"] if mi else np.zeros(0)
    bs = np.array(d["bound_state"])
    aw = sorted(d["active_ineq"])
    with np.errstate(invalid="ignore", over="ignore"):
        hx = H @ x
        cnt = (H != 0).sum(1) + 1.0 + (Ae != 0).sum(0) + (Ai != 0).sum(0)
        return int(not data_half_holds(d, x, le, li, d["z"], bs, aw, hx, Ae, Ai, be, bi, cnt, d["ftol"], d["otol"]))


def data_half_holds(d, x, le, li, z, bs, aw, hx, Ae, Ai, be, bi, cnt, ftol, otol):
    """certificate_reading + certificate_data_half_holds (walk_engine.h), in numpy."""
    n, me, mi = d["n"], d["me"], d["mi"]
    g, lower, upper = d["g"], d["lower"], d["upper"]
    H = d["H"]
    if not (np.isfinite(x).all() and np.isfinite(le).all() and np.isfinite(li).all() and np.isfinite(z).all()):
        return False
    atl = (Ae.T @ le if me else 0.0) + (Ai.T @ li if mi else 0.0)
    atl = np.zeros(n) + atl
    t = np.maximum.reduce([np.abs(g), np.abs(hx), np.abs(atl), np.abs(z)])
    free = bs == 0
    # stationarity beyond rounding, over free_block_stationarity's scale
    scale = max([1.0, float(np.abs(hx).max(initial=0)), float(np.abs(g).max(initial=0)),
                 float(np.abs(Ae.T @ le).max(initial=0)) if me else 0.0,
                 float(np.abs(Ai.T @ li).max(initial=0)) if mi else 0.0])
    r = hx + g + atl
    m = np.abs(H) @ np.abs(x) + np.abs(g)
    if me:
        m = m + np.abs(Ae).T @ np.abs(le)
    if mi:
        m = m + np.abs(Ai).T @ np.abs(li)
    beyond = max(0.0, float(np.max((np.abs(r) - cnt * U * m)[free], initial=0.0))) / max(scale, 1e-300)
    xmag = float(np.abs(x).max(initial=0.0))
    rows = prod = slack = off = 0.0
    kround = 100.0 * U

    def priced(mult, norm_inf, local):
        return not (abs(mult) * norm_inf <= kround * local)

    def local_product(rel, mult, local):
        num = rel * abs(mult)
        if num == 0.0:
            return 0.0
        return num / max(local, np.finfo(float).tiny)

    awset = set(aw)

    def row_reading(a, b_j, resid, mult, two_sided, read_product, read_slack):
        nonlocal rows, prod, slack
        supp = np.nonzero(a)[0]
        norm1 = float(np.abs(a[supp]).sum())
        norm_inf = float(np.abs(a[supp]).max(initial=0.0))
        local = float(t[supp].max(initial=0.0))
        row_scale = max(1.0, abs(b_j), norm1 * xmag)
        viol = abs(resid) if two_sided else max(0.0, resid)
        rows = max(rows, viol / row_scale)
        if read_product:
            local = max(local, abs(mult) * norm_inf)
            prod = max(prod, local_product(abs(resid) / row_scale, mult, local))
            if read_slack and priced(mult, norm_inf, local):
                slack = max(slack, abs(resid) / row_scale)

    if me:
        rese = Ae @ x - be
        for j in range(me):
            row_reading(Ae[j], be[j], rese[j], le[j], True, True, False)
    if mi:
        resi = Ai @ x - bi
        for j in range(mi):
            w = j in awset
            row_reading(Ai[j], bi[j], resi[j], li[j], False, w, w)
            if not w:
                off = max(off, abs(li[j]))
    with np.errstate(invalid="ignore", over="ignore"):
        for i in range(n):
            below = lower[i] - x[i]
            above = x[i] - upper[i]
            bound = lower[i] if below >= above else upper[i]
            row_scale = max(1.0, abs(bound), xmag)
            viol = max(0.0, below, above)
            rows = max(rows, viol / row_scale)
            if bs[i] != 0:
                at = upper[i] if bs[i] == 2 else lower[i]
                rel = abs(x[i] - at) / row_scale
                prod = max(prod, local_product(rel, z[i], t[i]))
                if priced(z[i], 1.0, t[i]):
                    slack = max(slack, rel)
            else:
                off = max(off, abs(z[i]))
    return (rows <= 10.0 * ftol and prod <= 100.0 * ftol and beyond <= 10.0 * otol
            and slack <= 100.0 * ftol and off == 0.0)


HEADER = ("file\tF\tC\tU\trho_hat\ttier\tbucket\twinning_candidate\trho\tsign_refusal\tbound_sign_flip\t"
          "data_half_refusal\tfactorizations\trho_loc\trho_comp\tkappa_min\tnsnap\tsnapnear\tsnapcalls\tsnapmargin\t"
          "dcol\tr_over_exact\tr_over_floor\texit_data_half_refusal")


def main():
    out_path = sys.argv[1]
    files = []
    for p in sys.argv[2:]:
        if os.path.isdir(p):
            files += sorted(glob.glob(os.path.join(p, "qpcs_*.txt")))
        else:
            files.append(p)
    with open(out_path, "w") as out:
        out.write(HEADER + "\n")
        for p in files:
            global _rng
            if PERTURB:
                import zlib
                _rng = np.random.default_rng(int(PERTURB) * 1000003 + zlib.crc32(os.path.basename(p).encode()))
            d = load(p)
            r = analyse(d)
            out.write("%s\t%d\t%d\t%d\t%.17g\t%s\t%d\t%d\t%.17g\t%d\t%d\t%d\t%d\t%.17g\t%.17g\t%.17g\t%d\t%d\t%d\t%.6g\t%d\t%.17g\t%.17g\t%d\n" % (
                os.path.basename(p), r["F"], r["C"], r["U"], r["rho_hat"], r["tier"], r["bucket"], r["win"],
                r["rho"], r["sign"], r["flip"], r["dhalf"], r["nfac"], r["rho_loc"], r["rho_comp"], r["kmin"], r["nsnap"], r["snapnear"], r["snapcalls"], r["snapmargin"],
                r["dcol"], r["r_over_exact"], r["r_over_floor"], exit_data_half_refusal(d)))
            out.flush()


if __name__ == "__main__":
    main()

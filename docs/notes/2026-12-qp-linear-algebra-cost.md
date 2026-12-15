# The QP walk's linear-algebra cost: why it refactorizes and re-analyses on nearly every minor

Date 2026-12-07, extended 2026-12-09. Branch `qp-la-cost`, from `m8` 5aded0a55. Diagnosis
plus one landed change: the retained-analysis list grows from 8 up to 32 entries, ADAPTIVELY
(section 8.1; the flat 32 of 2026-12-07 cost memory where it bought nothing). Option (b) was
worked out, prototyped and measured (section 10); the recommendation is section 11.

Counters are the currency; wall-clock is informational and, where quoted, is serial and
single-threaded under one `box-lane --exclusive` hold per cell (CLAUDE.md section 7).

## 1. The measurement that opened this

Serial hven-vs-IPOPT timing on the medium problems (`$HVB_DATA/tmp/m8-prof`, hven
62caaed55): ACOPP118 default takes 14 majors, 33,922 QP minors, 34,235 numeric
factorizations, 16,214 backend symbolic analyses, 73,364 ordinary solves and 41.8 s
against IPOPT's 17 iterations and 0.05 s. A sampling profile of that cell attributes
38.4% of samples to Pardiso's symbolic/reordering phase, 32.5% to solves, 11.2% to
numeric factorization, 10.1% to walk logic and 0.03% to model evaluation. NET3 default
and STEENBRB default are the same shape (29,924 / 30,607 / 17,651 and 22,871 / 29,827 /
28,391).

So two questions, independent of each other: why a numeric factorization per minor, and
why a backend symbolic analysis on roughly every second minor.

## 2. How it was measured

A scratch, env-gated tap (`HVEN_QPLA=<path>`, never committed; patch kept at
`$HVB_DATA/tmp/qp-la-cost/qpla_tap.patch`) added, to a Release build of 5aded0a55:

- in `src/kkt/kkt_factor.cpp`'s `analyze_if_needed`, one line per analysis REQUEST
  (`A` = a backend analysis, `R` = a retained-analysis hit), carrying the factor
  object's identity, the pattern hash, `K.rows()` and `K.nonZeros()`;
- in `src/qp/walk/walk_engine.cpp`, one line per minor pass carrying the QP-solve id, the
  minor index, `num_free()`, the pin count, `active_ineq().size()`, the iterate's motion
  since the previous pass, the EQP path taken, and the factorization / analysis / reuse
  deltas. The path is recorded by a `note_path()` call at each of the nine sites in
  `border_candidate` / `border_solve_or_fall_back` that returns through
  `eliminated_candidate`, and at the border path's own success return.

**The tap is inert.** The three cells' rows are byte-identical to the corresponding
`$HVB_DATA/tmp/m8-cmp/T1` rows on every field except `side.timing_*`, which is also
the identity check between 5aded0a55 and the 62caaed55 the profile was taken at.

Raw traces and the analysis script: `$HVB_DATA/tmp/qp-la-cost/logs/*.qpla`,
`analyze.py`, `analysis_{ACOPP118,NET3,STEENBRB}.txt`.

## 3. Per-major shape: the cost is concentrated, and 1 in 3 minors does not move

ACOPP118 default has 14 majors and 14 QP solves (`side.harness_qp_ledger_solves=14`);
`soc_steps`, `elastic_activations` and `restoration_iters` are all 0, so every QP is a
main QP and there is no retry/SOC/elastic/restoration split to report. NET3 has 98 QP
solves for 13 majors, STEENBRB 124 for 81.

ACOPP118 default, per QP solve (full table in `analysis_ACOPP118.txt`):

| qp | minors | facts | analyses | reuses | zero-motion | n_free min/max | pins min/max |
|---|---|---|---|---|---|---|---|
| 1 | 587 | 1247 | 634 | 8 | 60 | 236/344 | 0/108 |
| 2 | 317 | 443 | 266 | 1 | 5 | 236/302 | 42/108 |
| 3 | 37 | 44 | 23 | 0 | 1 | 294/305 | 39/50 |
| **4** | **4710** | 4617 | 3326 | 1001 | 2315 | 236/305 | 39/108 |
| 5 | 4 | 1 | 0 | 0 | 2 | 304/305 | 39/40 |
| **6** | **4710** | 4622 | 2327 | 1716 | 1568 | 236/305 | 39/108 |
| 7 | 2 | 1 | 0 | 0 | 1 | 305/305 | 39/39 |
| **8** | **4710** | 4627 | 2414 | 1789 | 1702 | 236/305 | 39/108 |
| **9** | **4710** | 4663 | 2294 | 2225 | 2123 | 236/305 | 39/108 |
| **10** | **4710** | 4654 | 2390 | 1965 | 1956 | 236/305 | 39/108 |
| **11** | **4710** | 4652 | 67 | 3560 | 1551 | 236/305 | 39/108 |
| **12** | **4710** | 4654 | 2462 | 2000 | 2063 | 236/305 | 39/108 |
| 13 | 3 | 3 | 2 | 0 | 1 | 305/306 | 38/39 |
| 14 | 2 | 1 | 0 | 0 | 1 | 305/305 | 39/39 |

Seven QPs stop at exactly 4710 minors, which is the solve's minor cap
(`side.qp_maxiter_exits=7`); together they are 32,970 of the 33,922 minors, 97%. NET3's
QP 3 alone is 13,325 of 29,924 (45%) and its QP 4 another 1,351. The cost is a
degenerate crawl inside a handful of QPs, not spread work. **That crawl is the other
track** (`docs/notes/2026-12-walk-degenerate-faces.md`); this note is about what each
of its minors pays.

Zero-motion minors (iterate moved by 0 in the infinity norm from the previous pass):
ACOPP118 13,349/33,922 = 39.4%, NET3 10,351/29,924 = 34.6%, STEENBRB 7,424/22,871 =
32.5%.

Working-set motion between consecutive minors, as (d n_free, d n_working):

| cell | (-1, 0) | (+1, 0) | (0, 0) | other |
|---|---|---|---|---|
| ACOPP118 | 13,317 | 12,908 | 7,682 | one (-90, 0) |
| NET3 | 18,216 | 8,523 | 1,480 | (0,+1) 702, (0,-1) 497, (-1,-1) 228, (+1,+1) 175 |
| STEENBRB | 9,599 | 4,551 | 8,561 | a handful of multi-pin jumps |

So: one bound pin enters or leaves per minor, essentially always, and on ACOPP118 and
STEENBRB no inequality ROW ever enters the working set at all (`n_working` is 0 for the
whole solve).

## 4. Why a numeric factorization per minor: the border path is off

`QpOptions::working_set_algebra` defaults to `kSchurBorder`
(`include/hven/qp/qp_types.h:139`), which holds one full-variable K0 and carries
working-set changes as GMSW borders. It is not what these solves run on. Path counts
over every minor:

| path / fallback reason | ACOPP118 | NET3 | STEENBRB |
|---|---|---|---|
| `eliminated_only` for the rest of the solve | **32,703 (96.4%)** | 0 | 0 |
| latch held, served from elimination | 305 | **28,884 (96.5%)** | **22,408 (98.0%)** |
| rebuild would be a no-op -> latch taken | 320 | 538 | 137 |
| border path actually used | 576 (1.7%) | 499 (1.7%) | 160 (0.7%) |
| EQP residual check refused the bordered answer | 0 | 0 | 146 |
| bordered answer uncertified | 9 | 3 | 20 |

Two mechanisms, and neither is a size threshold on the KKT matrix:

**(a) The cap latch** (NET3, STEENBRB). `detail::latch_still_holds`,
`src/qp/walk/walk_engine.cpp:6730-6736`:

```
const Index pinned = ws.n() - ws.num_free();
if (pinned > schur_cap) {
    return true;
}
```

`schur_cap` is `QpOptions::max_schur_border_dimension`, default 128
(`include/hven/qp/qp_types.h:137`). STEENBRB sits at 360-364 pins for nearly the whole
solve and NET3's big QPs reach 954, so the latch holds at every entry and
`border_candidate` returns `eliminated_candidate` (`walk_engine.cpp:4685-4686`). The
latch is taken in the first place by `take_latch` (`walk_engine.cpp:6780-6790`) from
`border_solve_or_fall_back` (`walk_engine.cpp:4763-4765`) when
`rebuild_would_be_noop` (`walk_engine.cpp:6716-6728`) holds: every live border is a
variable pin over K0's own rows. It is a no-op because `rebuild_k0` rebuilds through
`assemble_kkt_full`, which by construction eliminates nothing
(`include/hven/detail/kkt/kkt_assembly.h`, `assemble_kkt_full`) -- so a rebuild cannot
fold a pin back into K0, the `needs_refactorization()` trigger survives the rebuild, and
the code comment at `walk_engine.cpp:4751-4762` names this as "a permanent trigger that
is quadratic in n on a box-shaped QP".

**(b) The standstill / dependency border retreat** (ACOPP118). `eliminated_only`
(`walk_engine.cpp:928`) is a once-per-solve latch set at
`walk_engine.cpp:1629` (a zero-motion pass on a border-stack face reading inertia
`kWrong` while the iterate carries a structural equality violation),
`walk_engine.cpp:3674` (two consecutive qualifying full steps) or
`walk_engine.cpp:3193` (the dependency test's border retreat). Once set, the whole rest
of the solve calls `eliminated_candidate` directly
(`walk_engine.cpp:1177-1179`). ACOPP118's pin count never exceeds 108, under the 128
cap, so it is this retreat and not the latch. On ACOPP118 this is reached in QPs 4, 6, 8,
9, 10, 11 and 12 -- exactly the seven that then crawl to the minor cap.

`eliminated_candidate` charges one factorization unconditionally
(`walk_engine.cpp:4562`) and calls `solve_eqp`, which assembles the bound-eliminated K
for the CURRENT working set and factorizes it. That is the numeric factorization per
minor: nothing is reused across a working-set change on this path, and `facts` tracks
`minors` to within 1% on all three cells.

## 5. Why a symbolic analysis on roughly every second minor

The eliminated K's sparsity pattern is a function of the FREE SET. `assemble_kkt_core`
with `eliminate_bounds = true` lays K out as
`[free-variable Hessian rows | equality rows | working-inequality rows]` and drops every
pinned variable's row and column entirely (`kkt_assembly.h`). One pin entering or leaving
therefore moves the pattern -- and section 3 shows that is what happens on essentially
every minor. `analysis_decision` (`src/kkt/kkt_factor.cpp:24-32`) hashes K, compares
against `k.analyzed_pattern` and reports `needed`; `analyze_if_needed`
(`src/kkt/kkt_factor.cpp:152-215`) then looks the pattern up in THE RETAINED ANALYSES,
an LRU list of at most `kRetainedAnalyses` previously analyzed backend sessions keyed on
(hash, order, stored-entry count) and confirmed by an exact index-array comparison
(`holds_pattern`, `src/kkt/kkt_factor.cpp:78-87`). A hit refactorizes into the retained
symbolic with no backend analysis; a miss analyzes K on a fresh session and evicts the
least recently used entry (`swap_in`, `src/kkt/kkt_factor.cpp:89-108`).

Nothing else is in the way. There is no platform retake in these cells
(`sparse_scaled_retakes` = `sparse_matched_retakes` = 0), no dense arm
(`dense_factorizations` = 0), and `side.symbolic_analyses` -- the K0 rebuild path's own
count -- is 1 on ACOPP118, 492 on NET3 and 10 on STEENBRB. The 16,214 / 17,651 / 28,391
backend analyses are the elimination path's EQP factors and nothing else.

So the only question is how often the LRU hits. Replaying each cell's own
analysis-request stream offline (`analyze.py`, per factor object, the same LRU policy):

| cap | ACOPP118 hits | NET3 hits | STEENBRB hits |
|---|---|---|---|
| 8 (shipped) | 13,993 / 30,476 = 45.9% | 12,478 / 29,968 = 41.6% | 591 / 28,814 = 2.1% |
| 16 | 57.2% | 41.7% | 2.5% |
| 32 | **86.4%** | 41.8% | 2.6% |
| 64 | 92.3% | 41.8% | 2.7% |
| 128 | 92.3% | 41.8% | 2.9% |
| unbounded | 92.4% (2,330 misses) | 41.9% (17,407 misses) | 5.7% (27,178 misses) |
| distinct patterns | **2,322** | **17,323** | **26,821** |

Two completely different regimes, and this is the finding that decides what is worth
doing:

- **ACOPP118 revisits.** 2,322 distinct patterns carry 30,476 requests, and the working
  LRU is 8. The cap is the whole problem; 32 captures almost all of the reuse there is.
- **NET3 and STEENBRB do not revisit.** 17,323 and 26,821 distinct patterns in ~29,000
  requests: the walk marches through free sets it never returns to. No cache of any size
  helps. Only a pattern that does not move at all does.

K is small in all three: dim 456-580 and nnz 1,747-3,426 on ACOPP118, dim 192-756 on
STEENBRB, dim 788-1,811 on NET3.

## 6. Prior art

What other solvers do about re-analysis, and -- importantly -- what they do not do.

- **The GMSW Schur-complement / block-LU family.** Gill, Murray, Saunders & Wright, *A
  Schur-complement method for sparse quadratic programming*, in Cox & Hammarling (eds.),
  *Reliable Numerical Computation*, OUP 1990, 113-138; block-LU form for LP in the same
  authors' *Sparse matrix methods in optimization*, SIAM J. Sci. Stat. Comput. 5(3):562-589,
  1984 (lineage Bisschop & Meeraus 1977/1980). (*Maintaining LU factors of a general
  sparse matrix*, Linear Algebra Appl. 88/89:239-270, 1987, is the LUSOL paper, not this
  one.) K0 is factorized once and working-set changes become borders; the dense Schur
  complement C is maintained by LUMOD. **QPBLU** (Hanh Huynh, Stanford PhD 2008, section
  6.5.5) refactorizes on any of five triggers -- iterations on the current K0, columns in
  Y or Z, nnz in Y or Z, **dimension of C (default 50)**, and an ill-conditioning estimate
  of C. **QPBLUR** (Christopher Maes, Stanford PhD 2010, section 9.2) bounds C by
  `nCmax = 200`, "found to work well on a large variety of problems", plus a `condCmax`
  condition estimate. hven's `max_schur_border_dimension = 128` and its cap/conditioning
  latch are the same device at a value between the two.
  **The caveat that matters here:** in both theses K0 is over the moving set and its
  factors shrink after a refactorization, so the pattern MOVES and each refactorization
  is a fresh analyse plus factorize. Neither claims symbolic reuse across
  refactorizations. Block-LU reduces the NUMBER of refactorizations; it does not make one
  cheaper.
- **SQOPT 7** (Gill, Murray & Saunders, user's guide section 4; documentation only):
  `Factorization frequency` defaults to 100 for LP and **50 for QP** -- "at most k basis
  changes will occur between factorizations of the basis matrix" -- with `LU factor
  tolerance` / `LU update tolerance` governing refactorization and updating. This is the
  reduced-gradient basis B, not a KKT matrix, and the guide does not mention reusing an
  ordering (LUSOL redoes a Markowitz search per factorization).
- **Dense updating solvers have no symbolic problem at all.** qpOASES (Ferreau, Kirches,
  Potschka, Bock & Diehl, Math. Prog. Comp. 6(4):327-363, 2014, section 2.3) maintains a
  TQ factorization of the working-set constraint matrix plus a Cholesky factor of the
  null-space-projected Hessian; DAQP (Arnstrom, Bemporad & Axehill, IEEE TAC
  67(8):4362-4369, 2022, section II-B) maintains an LDL^T of `A_W H^-1 A_W^T`, adding by
  bordering and removing by a rank-one update. Both are dense: there is no fill-reducing
  ordering, no elimination tree and no pattern to recompute, so their cost model says
  nothing about the sparse case.
- **Interior-point solvers get a fixed pattern by construction.** Zanetti & Gondzio
  (HiPO, arXiv:2508.04370 section 4.2): "the IPM needs to solve linear systems that
  always have the same sparsity structure", so "the ordering and symbolic factorisation
  need only be computed once and can be reused for all subsequent factorisations".
  Clarabel (Goulart & Chen, arXiv:2405.12762): static regularisation makes K
  quasidefinite, so L's pattern depends only on the problem's pattern. PIQP (Schwan et
  al., arXiv:2304.00290 section III): "we can reuse the elimination tree and fill-in
  pattern for every subsequent solve". OSQP (Stellato, Banjac, Goulart, Bemporad & Boyd,
  Math. Prog. Comp. 12:637-672, 2020, sections 3, 3.3, 5.2): one factorization at fixed
  rho; a rho change needs a new NUMERIC factorization only, because the pattern does not
  change; rho is adapted only when accumulated iteration time passes a nominal 40% of the
  factorization time and the new rho differs by 5x or more. (IPOPT's symbolic-once
  behaviour is widely assumed but was not verified from a paper or official doc; and
  HiGHS's IPX solves the normal equations by preconditioned CG, so it has no Cholesky
  pattern to reuse -- HiGHS's direct IPM is HiPO above.)
- **The fixed-pattern trick for an ACTIVE-SET solver: no publication found.** Keeping all
  variables and all constraint rows in the KKT matrix at a permanently fixed pattern, with
  inactive rows decoupled by a diagonal entry and pinned variables carried as unit rows
  with explicit-zero off-diagonals, so that the symbolic analysis is never redone, is not
  something the search turned up in the literature. What exists is the fixed-base-plus-
  Schur-border family: GALAHAD QPA (docs) factorizes a "reference" matrix K^(l) and solves
  later iterations of a major iteration through its factors plus a dense Schur complement
  from SCU, ending the major iteration once the Schur complement's storage passes a
  threshold; QPSchur (Bartlett & Biegler, Optim. Eng. 7(1):5-32, 2006) is a dual
  active-set method on a fixed KKT factorization with a small dense Schur complement;
  SQIC/icQP (Gill & Wong, Math. Prog. Comp. 7:71-112, 2015) run block-LU over
  LUSOL/MA57/UMFPACK. That is a different device -- the base pattern is REPLACED at each
  refactorization.
- **Reusing an ordering across a CHANGED pattern** is itself a research subject:
  Zarebavani, Kaufman, Levin & Mehri Dehnavi, *Adaptive Algebraic Reuse of Reordering in
  Cholesky Factorizations with Dynamic Sparsity Patterns*, ACM TOG 44(4), 2025
  (arXiv:2501.04011) section 6, which also gives the only concrete symbolic-vs-numeric
  measurement found: symbolic analysis is "generally the same magnitude as numerical
  costs", **MKL spends on average 71.8% of its solve time on symbolic analysis**, and the
  fill-reducing ordering is 62.3% of MKL's symbolic time. Caveat: SPD Cholesky on
  simulation meshes, not indefinite KKT LDL^T. No published analyse:factorize ratio for a
  KKT augmented system, and no published "N numeric factorizations per symbolic analysis"
  rule of thumb, was located; the defensible statement is the arithmetic one, break-even
  at `1 + t_sym/t_num` factorizations.

hven's own 38.4%-symbolic profile share on ACOPP118 is consistent with the one published
MKL figure, on a different matrix class.

## 7. Design options, with the effect each would have

Estimates are from the counts above, not from a built arm, except (a) which is measured.

**(a) Raise the retained-analysis cap. LANDED.** `kRetainedAnalyses` 8 -> 32. Measured:
ACOPP118 default 16,214 -> 4,162 backend symbolic analyses and 41.8 s -> 28.7 s serial
(1.46x); no other cell of the 13 moves by more than 1% in count or wall. Bounded above
by the distinct-pattern count: the ceiling for this cell is 2,322 analyses (cap 64
reaches 2,367 and 26.7 s). **Does nothing for NET3 or STEENBRB** -- their patterns do not
repeat. Costs peak memory in proportion to the cap (section 8).

**(b) One symbolic analysis per QP (or per NLP solve) on a superset pattern.** Assemble K
at the fixed shape `n + m_eq + m_ineq`, pinned variables carried as unit rows and
inactive inequality rows decoupled by a diagonal entry, with the off-diagonal entries of
a pinned row stored as EXPLICIT ZEROS so the pattern never moves. Symbolic analyses would
go 16,214 -> ~1 on ACOPP118, 17,651 -> ~1 on NET3 and 28,391 -> ~1 on STEENBRB -- the only
option that fixes NET3 and STEENBRB. `tests/qp/test_walk_engine_border.cpp`'s
`BorderPinEquivalence` already pins the pin-by-border vs pin-by-elimination equivalence
this rests on.
**It is not obviously a net win and must not be adopted without measuring it.** The
explicit zeros are in the pattern the symbolic phase sees, so the elimination tree and
the fill are those of the FULL K0: every minor would pay a full-variable numeric
factorization and a full-size triangular solve pair instead of the small eliminated
ones. On ACOPP118 the superset dim is 344 + 236 + 372 = 952 against a measured 456-580,
with nnz about 5,600 against 1,747-3,426; against a profile of 11.2% numeric and 32.5%
solves that plausibly cancels the 38.4% symbolic saving. On STEENBRB, where 360 of 468
variables are pinned, the eliminated K is dim ~216 against a 576 superset and the trade
is worse still. **The measurement to take first** is cheap and does not need the feature:
assemble both forms at a sample of the traced working sets and time one factorization
plus one solve of each. Do that before writing any of it.

**(c) Make the update path carry the default config -- i.e. fix the pins-only dead end.**
The border path is the GMSW/QPBLU answer and hven has it; what kills it is that
`rebuild_k0` goes through `assemble_kkt_full`, which cannot fold a pin into K0, so a
rebuild is a no-op and the walk latches (section 4a). Rebuilding with the current pins
ELIMINATED -- one symbolic plus one numeric per rebuild -- would clear the pin borders,
shrink C to the inequality-row borders, and let the border path survive. That is exactly
QPBLU's periodic refactorization (Huynh section 6.5.5, Maes section 9.2), and it is how
those codes keep the Schur complement small. Effect, if rebuilds happen every ~128 pin
changes: STEENBRB 28,391 symbolic analyses and 29,827 factorizations -> order 200 of
each, with the rest of the work becoming O(dim(C)^2) border updates. **Not local.**
Eliminating pins in K0 moves the free-variable map, makes `rhs_shift` nonzero on the
border path, and touches every border index map, the hot-start reuse gate, the latch
bookkeeping and the cross-mode equivalence batteries; it changes the trajectory, so it
needs its own round with its own oracle. This is the one with the largest headroom.

**(d) Reuse the ORDERING across a changed pattern** (Parth, arXiv:2501.04011): compute a
fill-reducing permutation once on the superset pattern and hand it to the backend as a
user permutation for each eliminated K. This is the only option that would cut the
symbolic cost without growing the factorized system. It requires Pardiso's user-supplied
permutation, i.e. `iparm[4]`, which is an **IPARM-SURFACE** change under CLAUDE.md
section 6 and needs a labelled, evidenced commit and the tycho-lane review. Not attempted
here. Note also that Accelerate's `SparseFactor` has no equivalent hook, so this would be
platform-asymmetric.

**(e) Cross-reference, not for this track:** 97% of ACOPP118's minors and 45% of NET3's
are inside QPs that run to the minor cap, and a third of all minors move the iterate by
zero. Reducing the minor count is worth more than reducing the cost of a minor. That is
`docs/notes/2026-12-walk-degenerate-faces.md`.

## 8. What was landed, and its evidence

`include/hven/detail/kkt/kkt_factor.h`: `kRetainedAnalyses` 8 -> 32, with the rationale,
the measured effect and the measured memory cost recorded at the constant.
`tests/kkt/test_kkt_retained_analyses.cpp`: THE BOUND test restated in terms of the cap
instead of the literal 8, so the constant can move without rewriting indices.

Nothing else changed. The Pardiso `iparm` surface is untouched. The macOS/Accelerate path
is unchanged: the cap governs how many `linear::SymmetricFactor` sessions a `KktFactor`
retains, which is backend-agnostic, and the existing identity test in
`test_kkt_retained_analyses.cpp` is the Accelerate observation of the same claim on the
macOS CI lane.

**Why this is numerics-neutral.** A retained-analysis hit refactorizes into a symbolic
analysis of the IDENTICAL pattern -- confirmed entry by entry against the stored index
arrays, so a hash collision cannot select another pattern's symbolic -- and the backend's
ordering is a deterministic function of the pattern. The cap therefore decides only
whether a given analysis is paid again, never what it produces. Measured, not assumed:
every row below is byte-identical between the two arms outside
`side.backend_symbolic_analyses`, `side.backend_symbolic_repeats`,
`side.symbolic_analysis_reuses` and `side.timing_*`.

### Serial timing and counters, the 13 cells of `$HVB_DATA/tmp/m8-prof/summary.md`

Provenance: hven `qp-la-cost` off `m8` 5aded0a55; both arms built from the same worktree
(cap 8 = `base`, cap 32 = `r32`) with the `m8-cmp` lane source and binary
`hven_bench_cell_mi`-equivalent (`hven_bench_cell`), Release `-O3 -DNDEBUG`, clang++
22.1.8, `HVEN_MKL_THREADING=sequential`, LTO off. One `box-lane --exclusive -- setsid -w`
hold per cell, `taskset -c 2`, `MKL_NUM_THREADS=OMP_NUM_THREADS=1`, options string
`<config>+common.max_iterations=3000`. CPU AMD Ryzen 7 5800X3D, kernel
7.2.12-200.fc44.x86_64, 2026-12-07. Baseline arm reproduces the `m8-prof` walls (e.g.
ACOPP118 42.08 vs 41.76 s, ACOPR118 49.26 vs 49.26 s, NET3 78.58 vs 77.89 s).

| cell | wall 8 (s) | wall 32 (s) | ratio | symbolic 8 | symbolic 32 | repeats 8 | repeats 32 | reuses 8 | reuses 32 | peak RSS 8/32 (MB) | row |
|---|---|---|---|---|---|---|---|---|---|---|---|
| ACOPP57 default | 0.09 | 0.08 | 0.89 | 41 | 41 | 10 | 10 | 3 | 3 | 16/21 | identical |
| MSS1 sqp-qn | 3.51 | 3.52 | 1.00 | 650 | 647 | 249 | 246 | 18 | 21 | 27/43 | identical |
| ZAMB2-8 sqp-qn | 0.92 | 0.92 | 1.00 | 12 | 12 | 5 | 5 | 5 | 5 | 20/23 | identical |
| NET1 sqp-qn | 1.76 | 1.77 | 1.01 | 233 | 233 | 88 | 88 | 2 | 2 | 20/23 | identical |
| ACOPR57 default | 1.98 | 2.00 | 1.01 | 1,527 | 1,526 | 118 | 117 | 14 | 15 | 20/34 | identical |
| SMBANK sqp-qn | 4.06 | 4.05 | 1.00 | 31 | 31 | 26 | 26 | 0 | 0 | 16/16 | identical |
| ACOPP118 sqp-qn | 6.03 | 6.03 | 1.00 | 89 | 89 | 42 | 42 | 0 | 0 | 31/31 | identical |
| DALLASM sqp-qn | 8.96 | 8.99 | 1.00 | 493 | 493 | 6 | 6 | 12 | 12 | 54/88 | identical |
| BIGBANK default | 23.09 | 22.79 | 0.99 | 2,347 | 2,347 | 8 | 8 | 0 | 0 | 223/272 | identical |
| STEENBRB default | 25.04 | 25.21 | 1.01 | 28,391 | 28,240 | 1,560 | 1,409 | 445 | 596 | 59/75 | identical |
| ACOPP118 default | 42.08 | 28.68 | 0.68 | 16,214 | 4,162 | 13,891 | 1,839 | 14,265 | 26,317 | 27/40 | identical |
| ACOPR118 default | 49.26 | 49.39 | 1.00 | 10,271 | 10,245 | 100 | 74 | 439 | 465 | 52/121 | identical |
| NET3 default | 78.58 | 78.59 | 1.00 | 17,651 | 17,645 | 314 | 308 | 12,351 | 12,357 | 332/335 | identical |

Cap 64, run on the same four cells that move, for the choice of 32: ACOPP118 default
2,367 analyses, 26.69 s and 56 MB (2 s better than 32 for twice the retained memory);
ACOPR118 default 10,245 analyses, 49.57 s and 207 MB (no count or wall change over 32,
86 MB more); BIGBANK default 2,347 analyses, 22.93 s and 315 MB; DALLASM sqp-qn 493
analyses, 9.04 s and 130 MB. Raw rows: `$HVB_DATA/tmp/qp-la-cost/t13/{base,r32,r64}/`.

Total over the 13 cells: 245.36 s -> 232.02 s. Read that as "one cell got much faster and
twelve did not move", not as a 5% speedup; the per-cell ratios are what the change means.

Peak RSS is `/usr/bin/time %M` of the whole bench process, so it includes CUTEst and MKL;
read the deltas, not the absolutes. The retained list is freed at every QP solve's exit
(`release_retained_analyses`), so the footprint is transient, but it is not bounded in
absolute terms -- see the registered follow-up at the constant.

### TRAIN 547-cell sweep

The 547 cells of `$HVB_DATA/tmp/row-accuracy/nlp/cells-train-off.tsv` (labels default /
sqp-ipm / sqp-qn / sqp-ssn, no HOLDOUT), both arms, 4-wide co-run under one `box-lane`
hold, one process per pinned physical core with SMT siblings idle,
`MKL_NUM_THREADS=OMP_NUM_THREADS=1`, 600 s per-cell deadline, the lane's iteration
budget. The sweep asserts counters and statuses only, which are scheduling-invariant at
one MKL thread (CLAUDE.md section 7); its wall-clock is not quoted anywhere.

547 of 547 cells are **ROW-IDENTICAL** between the two arms on every field except
`side.backend_symbolic_analyses`, `side.backend_symbolic_repeats` and
`side.symbolic_analysis_reuses` -- same status, same iteration count, same objective, same
residuals, same `factorizations`, same `qp_minor_iters`, same evaluation counts. All 547
cells returned rc=0 on both arms. Total backend symbolic analyses over the set: 1,054,057
-> 1,025,645 (-2.7%).

**No cell pays MORE analyses, and 497 of the 547 do not move at all.** The reduction is
concentrated in the same handful of cells the three traced ones predicted:

| cell | symbolic 8 | symbolic 32 | change |
|---|---|---|---|
| default / ACOPP118 | 16,214 | 4,162 | -74.3% |
| sqp-ipm / ACOPP118 | 15,782 | 7,421 | -53.0% |
| sqp-ipm / ACOPP57 | 1,746 | 574 | -67.1% |
| sqp-ipm / STEENBRB | 38,202 | 36,618 | -4.1% |
| sqp-ipm / STEENBRE | 31,756 | 30,825 | -2.9% |
| sqp-qn / SAWPATH | 9,724 | 9,529 | -2.0% |
| sqp-ipm / STEENBRG | 37,417 | 36,998 | -1.1% |
| default / BRITGAS | 35,398 | 35,027 | -1.0% |

50 of the 304 cells that pay any analysis changed; the other 254 are byte-identical in
all three counters too. The heaviest symbolic payers on this set are the STEENBR* family
at 26k-39k analyses each and they barely move -- exactly what section 5's distinct-pattern
count says must happen, and the reason option (b) and not this change is what those cells
need. Raw rows and the comparison script: `$HVB_DATA/tmp/qp-la-cost/sweep/{base,r32}/`,
`cmp_sweep.py`.

### Tests

`ctest -j4 --timeout 3000` on this worktree: **Release 4584/4584 passed** (254 s),
**Debug 4584/4584 passed** (1227 s), each under its own `box-lane` hold. Debug keeps
Eigen's runtime asserts live, which is why both were run.

### 8.1 The adaptive capacity (2026-12-09), replacing the flat 32

**Why.** Peak RSS of the whole bench process, flat 32 against 8, measured on the four
heaviest TRAIN-class cells (BIGBANK is the largest TRAIN problem, n = 2,230): MSS2 sqp-ipm
659 -> 959 MB, BIGBANK sqp-qn 341 -> 434 MB, ACOPR118 default 53 -> 123 MB, BIGBANK default
229 -> 279 MB -- and none of the four gains anything from the extra entries. That is
material. Making the cap a function of K's size was tried first (a floor of 8, then extra
entries only while the retained patterns' stored entries sum to at most 2^17) and
**measured not to work**: BIGBANK default 273 MB and ACOPR118 123 MB, unchanged. A retained
session's memory is mostly fixed overhead (about 2-3 MB at ~3,400 stored entries, 12 MB on
MSS2), and ACOPP118 (needs the entries) and ACOPR118 (does not) have K's of the same size.
What separates them is REUSE.

**What.** The list's capacity starts at `kRetainedAnalysesFloor` = 8 (the M8 behaviour)
and grows by one, up to `kRetainedAnalyses` = 32, on each miss whose pattern was recently
EVICTED -- a hit a larger list would have had (an ARC-style ghost list: Megiddo & Modha,
*ARC: A Self-Tuning, Low Overhead Replacement Cache*, FAST 2003). `KktFactor::evicted`
keeps the hashes of the last 32 evictions, eight bytes each, no session. The ghost match is
on the hash alone: it only sizes the list, and a hit is still confirmed index array by
index array. Capacity and ghosts are reset with the list at every QP-solve exit. Tests:
`tests/kkt/test_kkt_retained_analyses.cpp` (THE BOUND restated on the floor;
`TheCapacityGrowsOnlyWithDemonstratedReuse`: a non-revisiting stream stays at 8, a cycle
grows to exactly its length minus one and then pays no analyses, a cycle longer than the cap
stops at 32, release resets).

**Measured.** Peak RSS (co-run, RSS only, not a timing):

| cell | cap 8 | flat 32 | K-size budget | adaptive |
|---|---|---|---|---|
| MSS2 sqp-ipm | 659 MB | 959 | 651 | 621 |
| BIGBANK sqp-qn | 341 | 434 | 350 | 343 |
| ACOPR118 default | 53 | 123 | 123 | 52 |
| BIGBANK default | 229 | 279 | 273 | 229 |

(Raw: `$HVB_DATA/tmp/qp-la-cost/mem/`. The MSS2 spread at and below the cap-8 level is
allocator noise between runs, not a saving.) **TRAIN 547** (same protocol as section 8, against the same m8 base rows): **547 of 547
ROW-IDENTICAL** outside the three symbolic counters, all rc=0; **no cell pays more analyses
than at cap 8**; total backend symbolic analyses 1,054,057 -> 1,027,219 (-2.5%; flat 32:
1,025,645). The adaptive list keeps essentially all of flat 32's reuse: ACOPP118 default
16,214 -> 4,221 (flat 32: 4,162), ACOPP118 sqp-ipm 15,782 -> 7,473 (7,421), ACOPP57 sqp-ipm
1,746 -> 578 (574), STEENBRB sqp-ipm 38,202 -> 36,673 (36,618). 32 cells change their count
against cap 8; 50 pay slightly more than at flat 32, by at most 59 analyses (ACOPP118
default, +1.4%) or 8.6% (ACOPR118 sqp-qn, 209 -> 227, i.e. its cap-8 count).
Rows: `$HVB_DATA/tmp/qp-la-cost/sweep/adapt/`. **ctest `--timeout 3000`: Release 4585/4585,
Debug 4585/4585.** **Serial timing: not re-taken for the adaptive arm.** The 13-cell
serial re-run was started and abandoned after one cell: concurrent agents' lane jobs kept
the `box-lane --exclusive` hold from being granted for over 30 minutes per cell. The wall
evidence is therefore the flat-32 table above, which the adaptive arm matches in every
counter that can move a wall: on the one cell whose wall moved (ACOPP118 default, 1.46x)
it pays 4,221 analyses against flat 32's 4,162 (+1.4%), and on the cells where the extra
entries bought nothing its counts are cap 8's, whose walls were already within 1% of flat
32's. Inferred, not measured: the adaptive arm's ACOPP118 default wall is within a few
percent of 28.7 s.

## 9. Registered follow-ups

1. ~~Bound retained-analysis memory, not count.~~ Done differently: the capacity adapts to
   demonstrated reuse (8.1). A memory budget on top would still need
   `linear::SymmetricFactor` to report backend memory (Pardiso `iparm[14..16]`,
   read-only; `UNOBSERVED` on Accelerate); not needed by any cell measured.
2. ~~Measure option (b)'s factorization cost before building it.~~ Done, by a shadow run
   at identical working sets (section 10.3): mixed cost, inexact on the backend.
3. **Option (c), the pins-in-K0 rebuild**, now with a pattern-preserving fold (10.6). The
   largest headroom and a round of its own.
4. **Option (d) and Pardiso's low-rank refactorization (10.4) need an `IPARM-SURFACE`
   decision** before any work starts.

## 10. Option (b) worked out, prototyped and measured: exact on paper, not on the backend

Date 2026-12-09. Prototype on the experiment branch `qp-la-cost-fixed-pattern` (commit
8797a94cc, default off, internal switch `HVEN_QP_FIXED_PATTERN=1`); NOT on `qp-la-cost`.

### 10.1 The design

Keep the eliminated system exactly as the walk defines it -- `K` of order
`n_free + me + n_working`, its right-hand sides, residual checks, refinement, polish and
platform retakes all unchanged -- and change only what the backend factors. With `kept`
the strictly increasing map of K's rows into the full-variable layout of
`assemble_kkt_full` (free variable k -> `free_of_full[k]`, constraint row r ->
`r + n - n_free`), factor

    K_pad = pattern of K_full;  K_pad[kept i, kept j] = K[i, j];
            K_pad[p, p] = pad for every pinned variable p;  every other entry an EXPLICIT 0,

with `pad = max |K_ij|`. Up to a symmetric permutation, `K_pad = diag(K, pad * I)`. The
pattern is a function of the working ROWS only, so a pin entering or leaving does not
move it and the retained analyses serve every free set. `KktFactor` carries the map
(`pad_kept`, `pad_dim`); `solve_vec` / `solve_mat` scatter `[r; 0]` and gather the kept
part; `kkt_inertia` subtracts the pad count from the positive class; a platform retake
factors K itself, so the retake path is the eliminated one bit for bit; the map is cleared
with the rest of the numerics' description whenever any factorization returns. Fallbacks to
the plain eliminated factorization: a pending platform-retake request, a K the dense arm
would take, an empty or non-finite K.

### 10.2 The equivalence argument, and where it stops

**Exact arithmetic.** Solutions: the kept block of `K_pad^-1 [r; 0]` is `K^-1 r`, and the
pad block is 0. Multipliers: unchanged by construction, since the walk recovers bound
multipliers from the eliminated answer exactly as before. **Inertia:** each pad row is
decoupled, so `inertia(K_pad) = inertia(K) + (n_pinned, 0, 0)`. This also holds through a
pivoted LDL^T in floating point: a pad row's off-diagonals start as exact zeros, every
update into them is a product with an exact zero, so they stay exactly zero in any
elimination order; the pad pivot stays exactly `pad`. Since `pad` equals the max-abs entry,
it does not raise the max-abs, one or infinity norm of the matrix, so a backend's
perturbation threshold (`1e-8 ||K||` on Pardiso) is not moved by the padding and a pad
pivot is never perturbed. `tests/kkt/test_kkt_fixed_pattern.cpp` pins this on a
regularized K and on a saddle point (mu = 0): solves agree to 1e-10 relative, inertia is
exact, and four pinned sets cost ONE backend analysis against four.

**Where it stops: the elimination ORDER.** One fixed analysis means one fixed fill-reducing
order, restricted to the free set; the eliminated path's order is recomputed for each free
set. In exact arithmetic the order does not matter. On this backend it does, well above
rounding: hven's walk factors with `primal_regularization = dual_regularization = 1e-8`,
which is at or under Pardiso's static-pivot threshold `1e-8 ||K||`. Whether a constraint
pivot is taken in a 2x2 block or perturbed therefore depends on the order, and so do the
answer (to ~1/(1e-8 ||K||) in near-null directions, then partly repaired by refinement) and
the inertia reading. That is not something padding can fix. The only way to make the two
paths agree would be to factor the eliminated K in the padded system's restricted order,
i.e. hand Pardiso a user permutation (`iparm[4]`, an IPARM-SURFACE change, not made). That
would also need a fresh symbolic analysis per free set (a user permutation is input to the
analysis), which defeats the purpose. **Exactness and one-analysis-per-pattern are
incompatible on Pardiso under hven's regularization.** On Accelerate (threshold partial
pivoting, no static perturbation; no perturbed-pivot report) the order dependence is at
the rounding-times-condition level, which at a 1e-8 regularization is still well above
1e-16 -- not observed on Mac hardware here, so UNOBSERVED.

**Interaction with regularization and with the border path.** The kept block carries the
same delta and mu entries; the padding adds nothing to them. The border path is untouched:
it already factors K0 over all variables, with pins as GMSW borders.

### 10.3 Measured: the shadow run (same working sets, both forms)

A scratch build (`HVEN_QPFP_SHADOW`, never committed; patch
`$HVB_DATA/tmp/qp-la-cost/proto_plus_shadow.patch`) factors every eliminated-path K BOTH
ways at the same working set, continues on the eliminated answer (the trajectory is the
baseline's: majors, minors and statuses equal the m8 rows), and records per-form time,
analyses, inertia and the relative difference of the two answers to the same right-hand
side. Serial: one `box-lane --exclusive` hold per cell, `taskset -c 2`, MKL/OMP threads 1,
Release `-O3`, clang++ 22.1.8, `HVEN_MKL_THREADING=sequential`, AMD Ryzen 7 5800X3D, kernel
7.2.12-200.fc44, 2026-12-09, tree = qp-la-cost 1dc14c36b (flat cap 32) + prototype + shadow.
Times are in-process sums of the factorization (with its analyses) and ONE solve per
minor; the walk's real solve count per minor is about 2 (ACOPP118: 73,364 solves for
33,922 minors), which favours the eliminated form further.

| cell | facts | analyses elim / pad | fact s elim / pad (+assembly) | 1 solve s elim / pad | dim elim / pad | nnz elim / pad | total s elim / pad |
|---|---|---|---|---|---|---|---|
| ACOPP118 default | 33,702 | 4,158 / 1 | 9.14 / 7.17 (+1.56) | 2.55 / 3.24 | 478 / 580 | 2,252 / 3,426 | 11.69 / 11.97 |
| STEENBRB default | 29,665 | 28,208 / 3 | 11.83 / 17.86 (+1.38) | 1.16 / 3.55 | 243 / 587 | 746 / 4,137 | 12.99 / 22.79 |
| NET3 default | 29,990 | 17,307 / 1,296 | 24.99 / 12.16 (+1.83) | 3.50 / 6.45 | 917 / 1,771 | 2,047 / 4,040 | 28.49 / 20.43 |
| ACOPR118 default | 9,530 | 8,595 / 1,483 | 10.87 / 3.74 (+0.49) | 0.99 / 1.02 | 562 / 623 | 3,372 / 3,554 | 11.86 / 5.24 |
| BIGBANK default | 3,197 | 2,344 / 1 | 10.73 / 1.94 (+0.36) | 0.97 / 1.31 | 2,454 / 3,192 | 5,250 / 7,218 | 11.71 / 3.61 |

(NET3's and ACOPR118's padded analyses are working-ROW changes, which still move the
pattern.) **Cost: mixed, and decided by the pin share.** Where few variables are pinned
(ACOPR118, BIGBANK, NET3) the padded matrix is barely larger and the saved analyses win
(-28% to -69% on this linear algebra); where most are pinned (STEENBRB: 360 of 468) the
padded factor is 5.5x the stored entries and costs MORE than analysis plus factorization
of the small K (+75%); ACOPP118 is a wash at cap 32.

| cell | inertia readings that disagree | answers differing >= 1e-1 relative | median difference (decade [1e-k, 1e-k+1)) |
|---|---|---|---|
| ACOPP118 default | 154 / 33,700 (0.5%) | 115 (0.3%) | 1e-10 |
| STEENBRB default | 6,130 / 29,660 (20.7%) | 12,109 (40.8%) | 1e-3 |
| NET3 default | 309 / 29,990 (1.0%) | 6,930 (23.1%) | 1e-5 |
| ACOPR118 default | 293 / 9,528 (3.1%) | 284 (3.0%) | 1e-13 |
| BIGBANK default | 0 / 3,197 | 0 | 1e-12 |

**Exactness: not achieved, and not for a bug.** BIGBANK, the one cell with almost no
perturbed pivots (382 in 3,197 factorizations, all in one), agrees to <= 1.4e-7 with zero
inertia disagreements. The cells with many (STEENBRB: 41,788 perturbed pivots eliminated,
51,014 padded; 3,673 vs 7,658 factorizations carrying one) disagree at O(1) on a large
share of faces, in BOTH directions of correctness (STEENBRB's inertia verdict is right on
11,310 eliminated vs 13,784 padded faces).

**And it changes the trajectory** (switch on vs off, same binary, co-run, counters only):
ACOPP118 default 14 -> 5 majors and 33,922 -> 945 minors (same optimum to 2e-11 relative);
ACOPP57 default 85 -> 523 minors; STEENBRB default 81 -> 88 majors, 22,871 -> 37,711
minors; NET3 default optimal -> numerical_error. Rows: `$HVB_DATA/tmp/qp-la-cost/smoke/`.
The TRAIN 547 sweep for the prototype was NOT run: by the task's own terms, an equivalence
that cannot be made exact is the ruling point, and a 547-cell outcome table would judge a
trajectory change the design did not set out to make.

### 10.4 Low-rank updates of the numeric factorization

`hven::linear` exposes analyze / factorize / solve / partial solve; neither backend
offers it a rank-one update of an existing LDL^T. MKL Pardiso documents a "low rank
update" mode (`iparm[38]`, oneMKL Developer Reference, from memory; the documentation is
not on the box and the semantics were NOT verified here) that accelerates a numeric
refactorization when the caller lists the few entries that changed -- exactly the
padded-K situation (a pin changes one row and column). It is an `iparm` write, so an
IPARM-SURFACE change; not made. The evidence it would need: a residual and inertia battery
against a full refactorization at the same pattern; per-minor factorization time on the 13
cells; the TRAIN 547 outcome sweep; the tycho-lane review. Accelerate offers `SparseRefactor`
(symbolic reuse); a partial/low-rank refactorization API was not verified (UNOBSERVED).

### 10.5 Prior art for keep-versus-eliminate

IPOPT's documented `fixed_variable_treatment` option chooses between eliminating fixed
variables (`make_parameter`, the default) and keeping them in the system as constraints or
relaxed bounds (`make_constraint`, `relax_bounds`). That is the same trade-off at
problem-setup time, where IPOPT's pattern is fixed afterwards anyway. Section 6 stands as
written. Nothing found keeps an active-set KKT at a fixed pattern by decoupled rows, and
this measurement says why that is not a free lunch: it buys the analysis back at the price
of the larger factor and of the order-dependence above.

### 10.6 What the prototype does point to

The padded K IS the border path's K0 with the current pins folded in by decoupling rather
than by borders, and that pattern is K0's own. So the pins-only dead end of option (c) (a
K0 rebuild "cannot fold a pin back into K0", section 4a) has a pattern-preserving answer:
`rebuild_k0` can fold the current pins into K0 as pad rows -- a NUMERIC refactorization of
K0, no symbolic analysis -- clearing the pin borders and letting the GMSW update path carry
the next ~`max_schur_border_dimension` changes. That gives per-minor border updates
instead of per-minor factorizations, with one analysis per working-row pattern. It changes
the trajectory just as the prototype does (same order-dependence), so it needs its own
round, judged on outcomes with its own oracle, not on identity. This is the redesign that
section 11 recommends.

## 11. Recommendation, and what share of the gap to IPOPT is left

1. **Land the adaptive retained-analysis capacity (8.1) as the default.** It keeps
   ACOPP118's measured 1.46x, is numerics-neutral by construction and by the TRAIN sweep,
   and costs no memory where it buys nothing.
2. **Do not land the fixed-pattern prototype, neither as the default nor as an option.**
   The equivalence the walk depends on cannot be made exact on Pardiso under hven's
   1e-8 regularization (10.2). Its cost is mixed: -28% to -69% of the eliminated path's
   linear algebra where few variables are pinned, +75% on STEENBRB, a wash on ACOPP118
   (10.3). An option nobody should switch on is a maintenance cost. It stays on the
   experiment branch as the record.
3. **The redesign worth a round is 10.6**: fold the pins into the border path's K0 by
   decoupling at each rebuild (numeric refactorization only, K0's own pattern), so the
   GMSW update path survives box-shaped working sets instead of latching onto elimination.
   It is a declared trajectory change, judged on TRAIN outcomes with its own oracle. A
   cheaper interim, also a trajectory change: pad only when `pad_dim <= ~1.3 * dim(K)`,
   which keeps NET3's, ACOPR118's and BIGBANK's gains and skips STEENBRB.
4. **The gap to IPOPT is the crawl, not the linear algebra.** ACOPP118 default: 28.7 s
   serial at the landed change against IPOPT's 0.05 s. The profile of section 1 puts about
   10% of the run in walk logic and 0.03% in evaluations; the shadow run puts the
   eliminated path's factorizations plus one solve per minor at 11.7 s. If ALL linear
   algebra were free, the walk's own logic over 33,922 minors (10.1% of the 41.8 s
   profile, about 4 s) would still be about 80x IPOPT's wall, whose 17 iterations it is
   set against. So the linear algebra is at most about half of hven's wall on this cell,
   and removing it entirely would still leave that 80x. NET3 (78 s vs 0.42 s;
   28.5 s of factorization plus one solve per minor) and STEENBRB (25 s vs 0.15 s; 13.0 s)
   are the same shape. What moves the gap is the minor count:
   `docs/notes/2026-12-walk-degenerate-faces.md` (phase 1, anti-degeneracy). The prototype's
   accidental trajectory change shows how fragile the crawl is: ACOPP118 solved to the same
   optimum in 5 majors and 945 minors when only the pivot order changed (co-run,
   informational, 4.9 s engine time).

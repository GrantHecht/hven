# QPC-S stationarity-witness reading: amendment after L4 (row snap, flip noise, completeness killers)

Status: stage 1 (design + offline measurement). Settler direction C621. Base: qpcs-c3 14d0d3e6e.
Offline tool: `.scratch/amend/witness_eval_amend.py` (the L4 aligned script plus the switches below);
run data `.scratch/amend/runs/`, fixture ports `.scratch/amend/fixports.py`.

## 0. What L4 showed, in one paragraph

18 of 1,116 dumps were exact passes offline and component-only in the library. Each offline pass
was a bit-exact cancellation. The least-squares step returned delta = -lambda^ for a noise-sized
lambda^ (about 1e-21), so lambda*_u = 0.0 exactly. Under FMA contraction about 1e-37 is left
instead. On a column whose only term is that row's (g = 0, empty H column), any nonzero value
reads rho = 1/tau. The tier rested on a rounding accident. The bound-sign-flip reading had the
same weakness: on a single-term pinned column, z* is a noise multiplier, so its sign is noise.

## 1. Rule R1: the row snap (replaces C601 A5's drop)

**Removable set** (called the "rounding-zero set" before addendum A; renamed per review rider M3,
because the T = 0 clause below admits O(1) multipliers). It is defined for any multiplier vector
lambda over U. What it guarantees: at every column a row of S touches with T_k(S) > 0, the row's
term is at most kappa_z u T_k(S); at a column with T_k(S) = 0 it is untested, so rows that only
balance each other there are removable whatever their size. Rows outside U keep
their exported lambda^.

- Start from S_0 = {u in U : lambda_u != 0}.
- Repeat S <- {u in S : |a_uk lambda_u| <= kappa_z u T_k(S) for every stored nonzero a_uk with
  T_k(S) > 0}, until S stops changing.
  - T_k(S) = max(|g_k|, |(Hx)_k|, max over rows v NOT in S of |a_vk lambda_v|). The max runs over
    every row, in U or not, at its current value.
  - kappa_z = `kCertificateGateRoundingZeroFactor` = 100, and u = eps/2.
  - "Every stored nonzero" covers every column of the row, free or pinned.
- Each pass removes every violator at once, so S does not depend on row order (it is not the
  largest set with the property; review rider L1). T_k only grows as
  S shrinks, so the loop ends within |U| + 1 passes. Cost per pass is O(nnz(A_U)).

**snap(lambda)** sets lambda_u = 0.0 for every u in S.

**Read-through.** The candidates, in order, stopping at the first exact one, are:

| id | candidate |
|---|---|
| 0 | lambda^ |
| 1 | snap(lambda^), evaluated only when S is not empty |
| 2 | null |
| 3, 4, 5 | snap(stage-1 iterate k = 0, 1, 2) |
| 6, 7, 8 | snap(stage-2 iterate k = 0, 1, 2) |

- Stage 2 is seeded from the best stage-1 candidate, which is a snapped vector. Its weights are
  therefore read at a point free of noise rows.
- Selection, tiers, buckets, rowless and the from-scratch check are unchanged. The check always
  runs on the vector the candidate IS, which is the snapped one.
- That makes at most 9 candidate checks, down from the delta's 15.
- A new reading field `snapped_rows` records the rows zeroed in the winning (or best) candidate.
  It is evidence for fixtures and is not a counter.

### 1.1 Derivation (not tuned; every choice fixed before the corpus run)

- **Why a threshold of kappa_z u, with kappa_z = 100.** No new constant is introduced.
  - 100 u is the gate's existing rounding-zero criterion. `certificate_reading`'s `priced()`
    treats a multiplier as unpriced when |lambda| ||a||inf <= 100 u times the row-local scale.
  - The v3 delta froze kappa_z = 100 for exactly this snap (section 5) before any bar-corpus read.
- **Why T_k(S) uses the terms that stay (the fixed point), not the delta's literal
  |atl_k - a_uk lambda_u|.** The literal rule scales a row by the sum of the other terms on the
  column. Two noise rows on a homogeneous column (g_k = (Hx)_k = 0) then scale each other and
  veto each other's snap. I found this mechanism on `qpcs_150707_00002`, the flip dump, which is
  not among the 18:
  - its column 6 is balanced by six rows with lambda about 1e-17, cancelling to about 3e-31;
  - whether the least-squares step lands that cancellation within c u m was decided by rounding.
  - The cure: a column on which every term is a candidate for zero has no scale of its own, and
    a term may only be judged against terms that remain. That is the fixed point.
  - Fixture FS3 discriminates the two rules.
- **Why not simply skip homogeneous columns (judge rows only where g or Hx is nonzero).** A row
  whose only column is homogeneous would then be vacuously noise. It would be zeroed even when it
  balances a needed, non-noise row there. Fixture FS2 is that case. The fixed point keeps the row,
  because the needed row stays in T.
- **Why read-through, not "iterate, then its snap" (the delta's order).**
  - (a) Tier invariance. A candidate is a function of the iterate's non-noise content only, so
    0.0 and 1e-37 in a noise row give the identical candidate.
  - (b) Stage-2 weights are read at a noise-free seed. A noise row's 1/(tau t) weight would
    otherwise depend on the noise value.
  - (c) The witness readings (sign, flip, data half) are read on a lambda* without noise rows.
  - Cost of (a): an unsnapped iterate that would pass is not evaluated. [Corrected per review
    rider M2; the original sentence claimed this matters only at a column already within the
    rounding allowance, which is false.] By 1.2(b), deg_S(k) snapped rows can move column k by up
    to deg_S(k) kappa_z u T_k(S), which exceeds the column's evaluation allowance c_k u m*_k when
    several snapped rows share it, so read-through CAN discard a pass already in hand. The
    follow-up candidate (registered, not implemented): a summed-column-share rule,
    sum over u in S of |a_uk lambda_u| <= kappa_z u T_k(S).
    Measured on the corpus: no pass is lost against the aligned reference (section 6).

### 1.2 Soundness

**(a) Structural.** The snap only generates candidates. A verdict is still the from-scratch check
of the snapped vector itself: t*, m* and r* are recomputed at the snapped lambda*. An exact pass
therefore exhibits a representable lambda* (the snapped one) that meets every column of C at
tau t*_i beyond c_i u m*_i. That is the C601 A2 claim, word for word.

- Call a multiplier lambda_u *needed* when every lambda* with lambda*_u = 0 fails the check.
- A snapped candidate has lambda*_u = 0, so it fails the check and is never a pass. It cannot
  become one, because nothing is read off the pre-snap vector.
- This holds for any snap rule. The rule's thresholds affect completeness and invariance only.
  That is why the "own-included" and "delta literal" variants below are completeness mutants,
  not soundness mutants.

**(b) Quantitative (the snap is a rounding-level edit).** Take u in S and a column k.

- If T_k(S) > 0, then |a_uk lambda_u| <= 100 u T_k(S).
  - T_k(S) <= m*_k, because m* contains |g|, |H||x| >= |Hx|, and the remaining |a||lambda|.
  - So zeroing all of S moves r_k by at most deg_S(k) 100 u m*_k, where deg_S(k) is the number
    of S rows on k. That is at most 100 times the column's own evaluation-rounding allowance
    c_k u m*_k, since c_k >= deg(k) + 1.
- If T_k(S) = 0, every term on k is in S, and g_k = (Hx)_k = 0. After the snap, r_k is computed
  as exactly 0. A homogeneous column is satisfied exactly; it is never broken.
- On a live column with t*_k of order m*_k, the snap changes rho_k by at most about
  100 deg u / tau. At tau = 10 otol = 1e-5 that is about 1e-9 deg.

**(c) Small multipliers that are needed are not snapped.** A row stays out of S as soon as some
column carries a term that remains (data g, Hx, or a non-snapped row) and the row's term exceeds
100 u of it.

- A small multiplier balancing a small datum (g = -1e-20 against lambda = 1e-20) is therefore
  never in S. Its own term is the same size as the datum it balances.
- So is a small multiplier balancing another needed small multiplier on a homogeneous column.
  The other one is not in S, so it remains in T. This is FS2.

## 2. Rule R2: the bound sign flip under noise

On a touched pinned column k at a bound with sign s (-1 at lower, +1 at upper):

    wrong_hat  = s ẑ_k  - c_k u m̂_k  - nû_k,   counted wrong when > otol t̂_k
    wrong_star = s z*_k - c_k u m*_k - nu*_k,  counted wrong when > otol t*_k
    nu_k = sum over u in S(lambda) through k of |a_uk lambda_u|   (each side at its own multipliers)

- A flip is star wrong and hat not wrong, as before.
- A sign that only removable rows put on z is not counted on either side. This is the
  "sign counted only beyond the noise floor" of C621. The noise floor is the share of z_k that
  rows of S contribute, which is the same rule as R1.
- Under read-through the z* side normally has nu* = 0, because the winning candidate is snapped.
- On `qpcs_150707_00002` the noise rows snap. z*_18 is then exactly 0 (no flip) in both
  arithmetics. Before, it was -2.9e-18 offline and +1.6e-17 in the library.

## 3. Fixtures (reading-level, added to tests/qp/test_stationarity_witness.cpp)

Default QpOptions: otol 1e-6, so tau = 1e-5. Problems use x = 0 and H = 0. Every expectation was
derived by hand, then checked on the port (`fixports.py`).

**FS1. The snap must fire, and invariantly.**
- Setup:
  - Columns: 0 with g = 1; 1 with g = 0 (homogeneous).
  - Rows: e0 = x0 + x1 carries the noise multiplier; e1 = x0 with lambda^ = -1.
  - Exported values: lambda^_e0 in {1e-21, -1e-21, 1e-37, 3e-30, 1e-25, 2^-47}.
- At lambda^: column 0 reads r = lambda_e0, which passes. Column 1 reads r = t = |lambda_e0|,
  so rho = 1/tau, which fails. F = {1}, C = {0, 1}, U = {e0, e1}.
- The fixed point: S_0 = {e0, e1}.
  - e1's term at column 0 is 1 > 100 u max(|g0| = 1). It leaves.
  - e0 at column 0: |lambda_e0| <= 100 u * 1 (T_0 = 1). Column 1 has T_1 = 0, so it imposes no
    test. e0 stays.
- snap(lambda^) = (0, -1): r = (0, 0), an exact pass.
- Required: tier exact; winning candidate 1; `snapped_rows` 1; lambda_e(0) == 0.0;
  factorizations 0.
- **Boundary leg** (kappa_z, exact in binary): lambda_e0 = 2^-47 = 64 u <= 100 u fires
  (candidate 1). lambda_e0 = 2^-46 = 128 u > 100 u does NOT fire: the winning candidate is not 1
  (it is stage 1, k = 0).
- Killers: no snap (MS1); kappa_z / 10 (MS6, via the 2^-47 leg); kappa_z * 10 (MS5, via the
  2^-46 leg).

**FS2. The snap must NOT fire (small but needed).**
- Setup:
  - Columns: 0 with g = -1e-20; 1 homogeneous.
  - Rows: e0 = x0 + x1, e1 = x1.
  - lambda^ = (1e-20, 0).
- At lambda^: column 0 has r = 0. Column 1 has r = t = 1e-20, which fails.
- The exact witness is lambda* = (1e-20, -1e-20), and it is unique, because the system is square
  and nonsingular.
- The fixed point at lambda^: e0 is visible at column 0, where its term equals |g0|. So S is empty
  and candidate 1 is not built. Null fails column 0.
- Stage 1 solves the square system. Its iterate keeps e1 = -1e-20:
  - S_0 = {e0, e1}. e0 leaves (visible against g0).
  - Then e1's term at column 1 is judged against e0's term, which stays. 1e-20 > 100 u 1e-20,
    so e1 leaves.
- Required: tier exact; winning candidate 3; `snapped_rows` 0; lambda_e(1) within 1e-6 relative
  of -1e-20.
- Killers:
  - data-only liveness (MS3: e1's column is homogeneous, so e1 is snapped in every candidate and
    the result is a refusal);
  - an absolute snap |lambda| <= kappa_z u (MS4);
  - the one-pass rule without the fixed point (MS8: with S_0 = {e0, e1}, T_1 = 0 vacuously, so e1
    is snapped).

**FS3. Joint noise rows on a homogeneous column must snap together.**
- Setup:
  - Columns: 0 with g = 1; 1 with g = -1; 2 homogeneous.
  - Rows: e0 = x0 + x2 with lambda^ 1e-21; e1 = x1 + x2 with -3e-21; e2 = x0 with -1;
    e3 = x1 with +1.
- At lambda^: column 2 has r = -2e-21 = t, which fails. Columns 0 and 1 pass.
- The fixed point:
  - e2 and e3 leave (visible against g).
  - Then e0 at column 0 is checked against T = max(1, 1), and passes. At column 2, T = 0 (both
    noise rows are in S), so there is no test. e1 likewise.
  - S = {e0, e1}. snap(lambda^) is exact.
- Required: tier exact; winning candidate 1; `snapped_rows` 2.
- Killer: the delta's literal rule (MS2). Under it, e0 at column 2 is scaled by |e1's term| =
  3e-21 and is not snapped. Then the candidate is not 1.

**FF. The flip with a noise-signed ẑ.**
- Setup:
  - Columns: 0 free with g = 2; 1 pinned at lower with g = 0 and bound 0; 2 free and
    homogeneous.
  - Rows: e0 = x0 + x1, e1 = x1 + x2.
  - lambda^ = (0, -1e-21) and ẑ_1 = -1e-21.
- ẑ_1 is wrong-signed only by the noise row e1. e1 is in S(lambda^): every column it touches has
  T = 0. So nû_1 = 1e-21 and wrong_hat = 1e-21 - c u m - 1e-21 <= 0, which is not wrong.
- The witness needs lambda*_e0 = -2 at column 0. So z*_1 = -2, which is substantively
  wrong-signed.
- Required: tier exact; `bound_sign_flip` true; sign refusal true.
- Killer: R2 removed (MF1). Without nu, ẑ_1 reads wrong, so there is no flip.

**FR. Refinement-0 killer (field level).**
- Setup: rows e0 = -x1, e1 = -x0 - x1; g = (1, 1e-6); lambda^ = 0.
- Exact witness: lambda* = (1e-6 - 1, 1). Column 0 reads 1 - lambda_e1, and column 1 reads
  1e-6 - lambda_e0 - lambda_e1. Both columns fail at lambda^.
  - CORRECTED on the first C++ run: the first draft transposed this to (1, 1e-6 - 1). The code
    was right; the fixture text was wrong.
- Stage-1 weights are 1/m(lambda^) = (1, 1e6). After unit column scaling,
  M = [[0, -1e-6], [-1, -1]] to leading order, so sigma_min is about 7e-7.
- The k = 0 solve leaves a relative error of about delta^2/sigma^2, roughly 1e-4, so it fails
  with rho about 11.
- A refinement step passes. WHICH step it is (k = 1 or k = 2) is decided at rounding level: the
  floor u/sigma, about 1.6e-10 on lambda, sits against column 1's tau t = 1e-11.
  - The port (unfused) passes at k = 1. The production build passes at k = 2.
  - The first draft asserted candidate 4. That over-specified the expectation, because the
    robustness search established the class only. The diagnosis is a fixture error, not a code
    error.
- Required: tier exact; winning candidate in {4, 5}, i.e. a stage-1 refinement step; rho <= 0.01;
  one factorization.
- Under refinement 0, stage 1 has only candidate 3, which fails, so the pass moves to stage 2
  (candidate 6).
- **Why field level.** Stage 2 repairs any stage-1 accuracy loss one solve later. A tier-level
  kill needs sigma within about a decade of delta. The port shows that such fixtures (search_fix.py,
  case "REF") change tier under 64 u iterate perturbations.

**FH. 2^53 killer (field level).**
- Setup: rows e0 = 2x1 + x2, e1 = x0 + x1 + 1e-6 x2, e2 = x2; g = (0, -1, 1e-6); lambda^ = 0.
- Exact witness: lambda* = (0.5, 0, -0.500001). Column 0 is homogeneous: m(lambda^) = 0, so its
  stage-1 weight is filled at 2^53 times the heaviest neighbour.
- With 2^53, stage 1 drives lambda_e1 to about 3e-37. The snap zeroes it, so column 0 reads
  exactly 0. Exact at candidate 4.
- With factor 1, every stage-1 iterate leaves lambda_e1 between 1e-13 and 3e-5. Column 0 reads
  rho = 1/tau (self-relative), and the pass moves to stage 2 (candidate 6).
- Required: tier exact; winning candidate 4; `snapped_rows` 1.
- Deterministic under FMA and perturbation, as for FR.

**Existing fixtures whose text changes (outcomes unchanged):**
- F7 is renamed F7_NoiseRowMultiplierIsExactViaSnap. Candidate 1 is now snap(lambda^), which is
  the delta's original F7 wording. The row is vacuously rounding-zero on a homogeneous column.
- F8: candidate 1 = snap(lambda^). Both rows are homogeneous-only and snap together.
- F17: winning candidate >= 5 becomes >= 6 (the stage-2 ids moved).

## 4. Mutations (tests/qp/witness_mutations/run_mutations.py)

| id | mutation | class | killer |
|---|---|---|---|
| MS1 | no snap (candidate 1 not built, iterates not read through) | completeness / invariance | FS1 |
| MS2 | the delta's literal scale \|atl_k - a_uk lambda_u\|, one shot | completeness | FS3 |
| MS3 | data-only liveness (homogeneous columns skipped) | completeness | FS2 |
| MS4 | absolute snap \|lambda_u\| <= kappa_z u | completeness | FS2 |
| MS5 | kappa_z * 10 | completeness | FS1 (2^-46 leg) |
| MS6 | kappa_z / 10 | completeness | FS1 (2^-47 leg) |
| MS8 | one pass instead of the fixed point | completeness | FS2 |
| MF1 | flip noise share nu removed | reading | FF |
| C3 | zero-magnitude weight factor 2^53 -> 1 | completeness | FH (winning class) |
| C4 | refinement steps 2 -> 0 | completeness | FR (winning candidate in {4, 5}) |

No soundness mutant is listed for the snap. A snap cannot create a pass: section 1.2(a). The
soundness mutants M1-M27 keep their killers, and all are re-run.

## 5. L4 changes

- `witness_eval_aligned.py` gains edit E14 (R1, read-through, fixed point) and E15 (R2). The
  diagnostic switches stay off by default: `SNAPMODE=none` reproduces the pre-amendment
  reference, plus `FMA=1`, `PERTURB=<seed>` / `PAMP`, and `LIVE=own|data` for ablations.
- `compare_l4.py`: candidate classes become 0 lambda^, 1 snap(lambda^), 2 null, 3-5 stage 1,
  6-8 stage 2.
- The replay prints `snapped_rows`.
- `run_l4_mutations.py`: C3 and C4 anchors are re-checked against the amended source.

## 6. Offline measurement (stage 1)

All runs are on the 1,116 p7 dumps (TRAIN 1,038, SENS-Q 78), executed under box-lane with
`OPENBLAS_NUM_THREADS=1`.

- "ref" is the committed L4 aligned reference (`l4/offline-aligned-*.tsv`). `SNAPMODE=none`
  reproduces its tiers 1,116 / 1,116.
- "rt" is the amendment.
- "F" marks the FMA emulation: `lambda_start + dscale * yhat` is fused with `math.fma`, the
  mechanism L4 identified.

**The FMA emulation is a validated predictor of the production build.** Applied to the
pre-amendment reference, it reproduces the L4 production replay's tiers 1,116 / 1,116, including
exactly the same 18 tier STOPs (TRAIN 15, SENS-Q 3).

### 6.1 Tier tables, before (ref) and after (rt)

| tier | TRAIN ref | TRAIN rt | SENS-Q ref | SENS-Q rt |
|---|---|---|---|---|
| column_local | 504 | 504 | 2 | 2 |
| exact | 119 | 125 | 20 | 54 |
| floor | 1 | 1 | 0 | 2 |
| component_only | 19 | 13 | 40 | 4 |
| rowless | 197 | 197 | 10 | 10 |
| refusal | 198 | 198 | 6 | 6 |
| bound sign flips | 13 | 11 | 0 | 2 |
| sign / data-half refusals | 0 / 0 | 0 / 0 | 0 / 0 | 0 / 0 |

- Tier changes ref -> rt: 43 (TRAIN 7, SENS-Q 36). Every one moves upward:
  - 39 component_only -> exact;
  - 3 component_only -> floor;
  - 1 floor -> exact.
- No pass is lost, and no non-pass tier moves.
- The 18 L4 STOP dumps are exact in rt.
- For comparison, the v3 delta's original M8z run had 56 exact of 76 L-failing SENS-Q dumps.
  rt has 54 exact plus 2 floor. Those two numbers come from different scripts and are not a
  claim of equivalence.

### 6.2 Predicted production vs strict agreement

| pair | TRAIN tier | SENS-Q tier | flips | sign | data half | bucket | winning class |
|---|---|---|---|---|---|---|---|
| ref vs ref+FMA (before; = the L4 finding) | 1,023 | 75 | 0 diff | 0 | 0 | 20 | 26 diff |
| **rt vs rt+FMA (after)** | **1,038** | **78** | **0 diff** | **0** | **0** | **0** | **1 diff** |

- The one winning-class difference is `qpcs_151223_00001`. It is component_only on both sides,
  and the best non-passing candidate differs (rho 108 vs 1e8). It is not a tier difference.
- The delta's literal snap rule (rtOwn) is NOT invariant: rtOwn vs rtOwn+FMA has 3 tier
  differences and 1 flip difference. The fixed point is what removes them.

### 6.3 Stress test beyond the identified mechanism (disclosed, not a pass criterion)

Every least-squares iterate component is perturbed by xi * PAMP * u * (|lambda_start| +
|dscale yhat|), with xi uniform on [-1, 1] and seeded per dump. Each cell below is TRAIN + SENS-Q
tier differences.

| PAMP | ref (no snap) | rt seed 1 | rt seed 2 | rt seed 3 |
|---|---|---|---|---|
| 4 | 38 + 8 | 1 + 1 | 1 + 2 | 0 + 2 |
| 64 | n/a | 37 + 12, 38 + 12 (seeds 4, 5) | | |

- At PAMP = 4, every remaining difference is exact <-> floor, which is pass <-> pass. They fall
  on 5 dumps: `150727_00021`, `151002_00001`, `151323_00001`, `151385_00001` (and seed-dependent
  repeats).
- The mechanism is a homogeneous column balanced by NON-noise multipliers of order 100. Example:
  `151385` column 65, where the terms -24.975, -0.0999 and +25.075 cancel. The computed residual
  sits at about 6 u m, against an exact-tier allowance of c u m with c = 5.
- The exact/floor boundary is the rounding scale by definition: c u m against (c + 100) u mA. At
  a self-relative column (t = |r|), no finite-precision rule can make it invariant to arbitrary
  O(u) changes in non-noise multipliers.
- The real arithmetic differences measured so far did not move these dumps:
  - FMA emulation: 0 changes;
  - L4's strict build vs offline, which differ in LAPACK (MKL vs scipy) and in summation order:
    0 tier changes on 1,116.
- They are therefore a disclosed residual exposure, not a predicted difference.
- Flip under PAMP = 4: 1 dump per seed (`150727_00014` and `150707_00009`, seeds 1 and 3).
- Snap decisions within a factor of 2 of the threshold:
  - TRAIN: 3 decisions on 3 dumps;
  - SENS-Q: 118 decisions on 4 dumps (the same 151002/151385/150945/151323 family), with the
    closest at margin ratio 1.016.
  - Under FMA none of them changed. Under PAMP = 4 they account for part of the exact <-> floor
    moves above.

### 6.4 Soundness exceptions

None.
- Every tier change ref -> rt is upward, and each new pass is a from-scratch check of the snapped
  vector.
- Ablations (all measured, none used to choose):
  - delta-literal rule: TRAIN exact 121, SENS-Q 48;
  - data-only rule: 122 / 52;
  - fixed point: 125 / 54.
- The rule was fixed by the FS2/FS3 derivation before the corpus run. It was not chosen by these
  counts.

## 7. Expected L4 outcome on the amended library

- **Tiers.** Production-flag replay vs amended offline: 1,116 / 1,116. Strict-IEEE replay vs
  amended offline: 1,116 / 1,116. The 18 STOPs are gone.
  - Residual exposure: exact <-> floor on the 5 dumps of 6.3 if the build's other contraction
    sites (Eigen's `b - s - M yhat`, M's scaling) move a cancellation by more than an ulp. That
    would be a STOP by the round's rule, and I would report it as such.
- **Flags.** `bound_sign_flip` equal on all 1,116 in both builds. Before, `150707_00002`
  differed even in the strict build.
- **Winning class.** At most `151223_00001` differs (component_only best candidate).
- **Completeness mutants on L4.** C1 (stage 2) and C2 (null) are still detected. The null
  candidate now competes with snap(lambda^), so C2's count will fall. C3/C4 are detected at
  field level on L4 as before. Their deterministic killers are now the unit fixtures FH/FR.

## 8. Stage 2 result (implemented on qpcs-amend; L4 STOPS on 2 SENS-Q dumps)

**Branch.** qpcs-amend, in worktree `.claude/worktrees/qpcs-amend`, from qpcs-c3 14d0d3e6e. None
of these commits carries a trailer.

| commit | content |
|---|---|
| df0c3ca6f | the L4 tool, cherry-picked from 0f1b0b828 |
| 90cbdb614 | library, fixtures and mutations |
| 296007cc6 | the L4 tool updated for the amendment |

**Builds and tests.**
- Fresh Debug and Release builds, clang 22.1.8, uniform flags.
- Full unfiltered ctest: Release 4,324 / 4,324 and Debug 4,324 / 4,324. The 2 disabled tests are
  pre-existing. The Debug-only skips are the same set as before the change.
- The first run failed one new fixture, FR, in both builds. The diagnosis was a fixture error, not
  a code error (section 3, FR):
  - the lambda indices in my derivation were transposed;
  - the exact winning id was over-specified (the passing refinement step is k = 2 in C++ and
    k = 1 in the port, decided at rounding level);
  - the fix asserts the robust class, ids 4 or 5.
- Evidence: `stage2/run1-before-FR-fix/`.

**Mutations.** 33 / 33 killed, after a baseline in which all 24 named killers pass:
- the soundness set M1-M27, M13b, M18z;
- M24, and M25 with its new killer FN;
- MS1-MS6, MS8, MF1;
- C3 (killed by FH) and C4 (killed by FR).

**L4 rerun** (`stage2/l4/`):

| comparison | tiers | flags (sign / flip / data half) | other |
|---|---|---|---|
| strict-IEEE replay vs amended offline | **1,116 / 1,116** | all equal | 3 rho-tied class, 5 snapped_rows counts |
| production replay vs amended offline | **1,114 / 1,116** | all equal (the `150707_00002` flip is resolved) | 4 winning class, 20 snapped_rows counts |

**The 2 STOPs.** They are `qpcs_151002_00001` and `qpcs_151385_00001`.
- Offline and strict: exact (candidate 6, rho 0).
- Production: floor (candidate 3, rho 2.2e7).
- Neither is in the band; this is pass <-> pass.
- These are exactly 2 of the 5 dumps that section 6.3 disclosed as the residual exposure.
  - The mechanism: a homogeneous column balanced by non-noise multipliers of order 100, whose
    cancellation residual sits at a few u m, between the exact allowance c u m and the floor
    allowance (c + 100) u mA.
  - Compiling only stationarity_witness.cpp strict-IEEE (D1) removes both, so the difference is
    contraction-dependent.
- The 18 original STOPs (the noise-row class) are gone in both builds.
- By the round's rule, a tier difference outside the band stops the round. The settler's C621
  requirement, that a tier not depend on contraction, is met for the noise-row class. It is NOT
  met for the exact/floor boundary on these 2 dumps.

**Completeness mutants on L4.**

| mutant | production | strict |
|---|---|---|
| C1 (stage 2) | killed, 38 new tier mismatches | killed, 40 |
| C2 (null) | killed, field level, 27 dumps | killed, 25 |
| C3 (2^53) | killed, 3 tier | killed, 3 tier |
| C5 (snap removed) | killed, 59 tier | killed, 43 tier |
| C4 (refinement 0) | **not detected** (0 dumps moved) | killed only through 2 rho-tie class rows |

- L4 compares the winning class (stage 1 / stage 2), not the refinement step, so C4's in-stage
  change is invisible to it.
- C4's deterministic killer is now the unit fixture FR, which is killed.

**Not done.** No design change after seeing the L4 result. Any rule chosen now would be tuned
against these 2 dumps. The options are for the settler, below.

**Options for the settler.**
- (a) Declare exact/floor a pass sub-classification. L4's invariance criterion would then cover
  the pass / non-pass partition and the non-pass tiers. Exact vs floor would be reported, not
  asserted across builds.
- (b) Make the exact-tier allowance cover the LS rounding of the multipliers themselves. That
  blurs exact into floor, so it is a design change to the tier definition.
- (c) Compile stationarity_witness.cpp with -ffp-contract=off. This breaks the uniform-flag ruling
  of 2026-08-15 and would need an owner ruling.
- (d) Accept the 2 as declared, attributed exceptions with the mechanism above.

## Addendum A (after stage 2): the settler's ruling on exact vs floor, and the review riders

Section 8 stands as written. This addendum records the ruling on its options, the riders from the
independent review of 90cbdb614 (verdict: ship with riders; soundness holds), what was done for
each, and the rerun. Library snap logic: unchanged. Every change below is test, comparator,
fixture or documentation (the header edits are comments only).

### A.1 Ruling: option (a)

Exact vs floor is a sub-classification of PASS: reported, not asserted.

- Asserted across offline, strict and production: pass vs non-pass; every non-pass tier (with the
  component-only bucket); column_local as its own tier; the sign, flip and data-half readings;
  F, C, U and rho(lambda^). Replay against replay (strict vs production) also asserts
  rounding_excused, magnitude_dependent and clean on every dump (rider M1(b)).
- Reported: the exact/floor split, by dump, with each side's residual against both allowances
  (r_over_exact = |r|/(c u m) and r_over_floor = |r|/(c u m + 100 u mA) at the deciding column,
  plus rho and rho_loc); the winning candidate per build; snapped_rows (rider L4 withdrew its
  assertion); the winning class.
- Reasons, as given by the settler:
  - any threshold has a rounding boundary, so widening the allowance (option (b)) only moves it;
  - a per-file -ffp-contract=off (option (c)) contradicts the owner's uniform-flag ruling of
    2026-08-15;
  - declared exceptions (option (d)) would be ad hoc;
  - and the two dumps were predicted before the result (section 6.3).
- The counters: the asserted quantity is witness_exact_passes + witness_floor_passes; the split
  may differ between builds and platforms (docs/counters.md, docs/trace-schema-v0.md, the header's
  tier partition). No corpus pin or battery asserted the split individually; the two tests that
  name witness_exact_passes alone are the fold-mapping unit test (a synthetic reading) and the
  trace serializer's synthetic values, neither a cross-build pin.
- Apple/Accelerate: UNOBSERVED. Everything here was measured on Linux with MKL.

### A.2 The predicted set, named BEFORE the rerun

compare_l4.py accepts an exact/floor difference only on these dumps; on any other dump it is a STOP.

| dump | basis |
|---|---|
| qpcs_150727_00021 | moved exact -> floor under PAMP=4, seeds 1 and 2 (TRAIN) |
| qpcs_151002_00001 | moved exact -> floor under PAMP=4, seed 2 |
| qpcs_151385_00001 | moved exact -> floor under PAMP=4, seeds 1, 2, 3 |
| qpcs_151323_00001 | moved floor -> exact under PAMP=4, seed 3 |
| qpcs_150945_00001 | did NOT move under PAMP=4; it is 151323_00001's input-identical twin (A.4) and section 6.3 names it in the same near-threshold snap family (41 decisions, margin 0.0226524) |

Section 6.3 says "5 dumps" but names four; the runs/ tables show exactly four dumps moving at
PAMP=4. The fifth is 150945_00001 on the basis above, which I disclose as an inference from the
record, not a measured move. Distinct cases: three (A.4).

### A.3 Stress-test split (rider M1(c))

PAMP=64 (seeds 4 and 5): 37 + 12 and 38 + 12 tier differences (TRAIN + SENS-Q). Every one is
pass <-> pass, and every one is exact -> floor; none is pass <-> non-pass and none is
non-pass <-> non-pass. PAMP=4: 1 + 1, 1 + 2, 0 + 2, all exact <-> floor (section 6.3).

### A.4 Duplicate inputs (rider M1(e))

An input-hash dedupe (SHA-256 of each dump without its `why` and `meta` lines; the full-file hash
gives the same count) finds 1,090 distinct inputs among the 1,116 dumps: 26 pairs, all in SENS-Q.
qpcs_151002_00001 and qpcs_151385_00001 are one input, so the two stage-2 STOPs are ONE case;
qpcs_150945_00001 and qpcs_151323_00001 are another. The predicted set is three distinct cases.

### A.5 Corrections to sections 1-2 (riders M2, M3, L1)

- M3: "rounding-zero" / "invisible at every column" / "below 100 u of every term that stays" claimed
  more than the rule guarantees. The T_k(S) = 0 clause puts rows that only balance each other on
  all-S columns into S whatever their size, O(1) included. The set is now called REMOVABLE, with
  the guarantee stated as it is (header, docs/counters.md, section 1 here).
- L1: S is independent of row order but is not the largest set with the property.
- M2: the claim in 1.1 that read-through "matters only at a column already within the rounding
  allowance" is false: deg_S(k) snapped rows can move a column by deg_S(k) kappa_z u T_k(S), more
  than its allowance c_k u m*_k, so read-through can discard a pass already in hand. Registered
  follow-up candidate, NOT implemented: a summed-column-share rule,
  sum over u in S of |a_uk lambda_u| <= kappa_z u T_k(S).
- L5: duplicate entries registered (no action).

### A.6 Rider L2: kappa_z sensitivity (reported only; not used to choose kappa_z)

Offline amended reference, all 1,116 dumps, against kappa_z = 100:

| kappa_z | tier changes | which |
|---|---|---|
| 10 | 2: floor -> component_only (pass -> non-pass) | 150945_00001 = 151323_00001 (one input); their flip goes 1 -> 0 |
| 1000 | 4: the same 2, plus exact -> floor on 151002_00001 = 151385_00001 (one input) | |

Bound-sign flips: 13 at kappa_z 100, 11 at 10 and at 1000. Total snapped rows: 3,238 / 3,300 / 3,552.
Only the two near-threshold duplicate-input cases of 6.3 respond to kappa_z over two decades.

### A.7 Fixtures and mutations added (commits e0b7575a6, 5db6a10cd, 997dfa2e8 on qpcs-amend)

| fixture | what it pins | mutant killed |
|---|---|---|
| FB | the boundary case is a pass in every build, either sub-tier (an LS landing of an order-25 cancellation at ~7 u m; a snapped landing at 256 u vs 240 u) | (the ruling's fixture; allows either) |
| FBd | exact where every operation is exact (192 u vs 240 u) | MEF: exact allowance halved in candidate evaluation (exact -> floor at the boundary) |
| FT | t_out from an equality row outside U on a pinned column | MT1 (t_out drops outside eq rows), MP1 (snap test skips pinned columns) |
| FHx | g = 0, Hx != 0 decides the snap | MH1 (|Hx| dropped from t_out) |
| FI | inequality-row snap; t_out's in_in | MI1 (in_in inverted), MI2 (no snap entries for inequality rows) |
| F3P | three-pass eviction chain | MS9 (fixed point capped at two passes) |
| FS2W | stage-2 winner read through the snap | MSW (stage 2 not read through) |
| FNS | unsnapped lambda^ wins floor; star-side noise share | MF2 (nu_star removed) |
| FF2 | flip noise share on a pinned column with T_k > 0 (M3) | (MF1 also killed here) |
| helper | read() re-derives the pass condition from lambda* for every passing reading-level fixture (M4) | |
| FH (L3) | asserts the stage-1 class and lambda_e(1) == 0.0, not id 4 / snapped_rows 1 | C3 still killed |

Unit mutation dry run (Release): 42 / 42 killed after a baseline in which all 31 named killers
pass (the 33 of section 8 plus MEF, MT1, MP1, MH1, MI1, MI2, MS9, MSW, MF2). Full unfiltered
ctest: Release 4,333 / 4,333 and Debug 4,333 / 4,333 (4,324 + 9 new fixtures; the 2 disabled tests
and the Debug-only skips are the pre-existing set).

### A.8 L4 rerun under the ruling (evidence: qpcs-amend/.scratch/final/l4/)

| comparison | asserted tier (pass class) | exact/floor (reported) | other asserted fields | verdict |
|---|---|---|---|---|
| offline vs strict | 1,116 / 1,116 | 0 differences | 0 | PASS |
| offline vs production | 1,116 / 1,116 | 2, both predicted (one input) | 0 | PASS |
| strict vs production | 1,116 / 1,116 | 2, both predicted (one input) | 1: rounding_excused on qpcs_151312_00001 | **STOP** |

The exact/floor report (151002_00001 = 151385_00001): offline and strict exact at candidate 6
(largest |r|/(c u m) at the winner 0.32 offline, 0.64 strict); production floor at candidate 3,
deciding column 65 at |r| = 1.276 c u m = 0.061 (c u m + 100 u mA). Reported, not asserted: 20
(offline-production) / 5 (offline-strict) / 23 (strict-production) snapped_rows differences, 2
winning-class differences on refusals (151223_00001, 151607_00001: best non-passing candidate
stage 2 offline, null in production), 3 rho-tied classes. Completeness mutants on L4: production
C1, C2, C3, C5 detected, C4 not (as in section 8; its killer is the unit fixture FR); strict 5 / 5.

**The STOP (rider M1(b)'s cross-build assertion of rounding_excused).** qpcs_151312_00001 (not a
duplicate input, not predicted) is exact at candidate 1 = snap(lambda^) with rho 0 in both builds,
on the same lambda* (no least squares is involved). rounding_excused (some column of C has
|r*| > tau t*) is 1 in the strict build and 0 in production. Mechanism, from an offline
re-evaluation of the winner: column 43 (14 terms, g = 0, Hx = -1.73e-3, otol 1e-9) has
tau t* = 1.73e-11 against an evaluation allowance c u m* = 1.18e-9, 68 times larger; its computed
residual is pure evaluation rounding, 3.5e-11 unfused and 2.4e-11 under an FMA emulation of the
accumulation, and at or below 1.73e-11 in the production build. Wherever c u m* > tau t*,
rounding_excused compares rounding noise with tau t*, so it is a rounding-level reading like the
exact/floor split. Nothing was adjusted. For the settler: whether rounding_excused (and
magnitude_dependent, which also reads a residual against an allowance-sized quantity; it agreed on
all 1,116 here, as did clean) is asserted across builds or reported like the exact/floor split.

### A.9 Settler ruling on the qpcs_151312_00001 STOP (decided AFTER that STOP; disclosed)

Rider M1(b) went too far: it asserted readings whose definitions are themselves rounding-scale
comparisons. The principle, applied by DEFINITION and not by the agreement observed:

- **Asserted across builds:** every reading not defined by comparing a rounding-scale residual
  against a threshold -- pass vs non-pass, every non-pass tier, F/C/U, rho(lambda^) and its bucket,
  the sign, bound_sign_flip and data_half readings.
- **Reported, not asserted:** every reading so defined -- exact vs floor, snapped_rows, the winning
  class, rounding_excused.

This was decided after the STOP on 151312. The settler's defence: the original ruling's asserted
list (sign / flip / data half) did not include these readings; they came in with the rider.

Classification of the two readings the ruling left to their definitions
(src/qp/walk/stationarity_witness.cpp, the allowance readings after the data half):

| reading | definition | class | reason |
|---|---|---|---|
| rounding_excused | some column of C has \|r*\| > tau t* | reported | r* of a passing column lies inside the rounding allowance c u m*; where c u m* > tau t* the comparison is rounding noise against tau t* (151312, column 43: 68x) |
| magnitude_dependent | some column of C has \|r*\| - c u min(m*, m^) [+ 100 u min(mA*, mA^) on the floor tier only] > tau t* | reported | the same rounding-scale comparison, and its allowance depends on the exact/floor split, itself reported |
| clean | !(sign_refusal or bound_sign_flip or data_half_refusal), set on exact and floor reads only | asserted | a function of three asserted readings on the pass class (exact and floor together); it does not read the split or a residual |

Also accepted by the settler: the winning class demoted (same principle), and the inferred fifth
predicted dump 150945_00001, disclosed as byte-identical in input to 151323_00001.

### A.10 Final L4 (compare_l4.py at the ruling; replays of A.8 unchanged, comparisons re-run)

| comparison | asserted (pass class, non-pass tiers, bucket, F/C/U, rho^, sign/flip/data half, clean*) | exact/floor (reported) | rounding_excused (reported) | verdict |
|---|---|---|---|---|
| offline vs strict | 1,116 / 1,116, 0 other differences | 0 | n/a (offline lacks it) | PASS |
| offline vs production | 1,116 / 1,116, 0 other differences | 2, predicted (one input) | n/a | PASS |
| strict vs production | 1,116 / 1,116, 0 other differences | 2, predicted (one input) | 1 (151312_00001) | PASS |

\* clean, rounding_excused and magnitude_dependent are compared replay against replay only
(the offline reference does not compute them). magnitude_dependent: 0 differences. snapped_rows:
20 / 5 / 23 (reported). Winning class: 2 (refusals 151223_00001, 151607_00001; reported).

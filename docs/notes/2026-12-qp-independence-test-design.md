# The QP walk's metric-free independence test: design (2026-12)

Design with measurements; no production code. Branch `qp-indep-design` from `origin/qp-indep`
(32137d87f). Background: `docs/notes/2026-12-qp-phase2-degeneracy.md` (the spike note), sections
2.2-2.4, 5.2 and 10. Scratch (scripts, outputs, prior-art copies):
`$HVB_DATA/tmp/qp-indep-design/` (`tools/`, `out/`, `prior-art/`). Every number below names the script
that produced it. Nothing here was built or run through the solver: the inputs are the spike's
logs (`$HVB_DATA/tmp/qp-indep/runs/`, read only), the oracle harness corpora
(`$HVB_DATA/qp-corpus/`: dumps, m8 replay results, judged tables), and offline numpy/scipy
experiments on those dumps.

## 0. The answer in brief

**Recommendation.** One decision rule, two computation paths that produce the same three numbers.

- **What is decided.** The question is not "is the candidate's distance from the working rows
  nonzero". It is "does the working set stay numerically full rank if the candidate joins": the
  smallest singular value of the new working rows on the free columns, sigma_min(N), against one
  threshold tau_sigma (rows over their 2-norms, pins unit).
- **How it is decided (section 4).** Three numbers, all metric-free:
  - rho, the candidate's residual against an EXPLICIT combination of the working rows;
  - ||c||, that combination's coefficient norm;
  - a certified bracket on the current set's sigma_min.

  A two-sided bound proved in section 4.2,
  `min(sigma_W, s) / sqrt(2) <= sigma_min(N) <= min(sigma_W, s)` with `s = rho / sqrt(1 + ||c||^2)`,
  turns those numbers into three verdicts:
  - **DEPENDENT**: a witness residual, certified at the rounding floor;
  - **NEAR-DEPENDENT**: the upper bound is below tau_sigma, which is rigorous;
  - **INDEPENDENT**: the lower bound clears tau_sigma;
  - **UNDECIDED**: between those, a band of width sqrt(2) plus the rounding terms.

  Dependent and near-dependent candidates are never admitted. Both exchange along c, the
  metric-free dependency coefficients. Undecided candidates are never admitted either, and leave
  by the exits of section 4.5.
- **Computation (section 5).**
  - Small free sets (n_F up to a dense cap; proposed 1,500) use a DENSE path: a Householder QR of
    A_{W,F}^T, updated per change. This is the textbook (qpOASES-TQ-like) method and the reference
    implementation.
  - Large free sets use a SPARSE path: a SNAPSHOT factor of the identity-metric augmented system
    `K_alpha = [alpha I, A_{W0,F0}^T; A_{W0,F0}, 0]`, refactored rarely, plus a dense Schur border
    holding the CHANGES since the snapshot, capped at 128. That cap is the KKT border's cap, and
    the border is hven's `SchurComplement`, extended to a general border block D.
  - **alpha = tau_sigma is essential, not a detail.** It moves K_alpha's smallest pivots from
    sigma^2 to ~sigma, above Pardiso's static-perturbation floor (measured, section 3.4).
- **Fixed part (ruling 3).** A once-per-solve rank reading of A_E on the non-fixed columns. Its
  outcomes:
  - consistent dependent rows are removed for the walk;
  - inconsistent ones go to the Farkas path.

**What it rests on.**

| claim | basis |
|---|---|
| A distance-only test (ruling 1 as worded) does not keep the set full rank: greedy admissions at d >= 1e-6 drove ACOPP118 m5's sigma_min to 9e-11 | MEASURED (3.3) |
| The two-sided bound; measured sigma_min(N) / min(sigma_W, s) in [0.71, 1.00] on 2,008 candidates, 0 violations | PROVED (4.2) + MEASURED (3.3) |
| A fixed/changing split by working-set SIZE does not fit: the changing part (working inequalities + pins) is > 128 on 37-55% of minors on the A corpora; churn is ~0.6 changes per minor | MEASURED (3.1, 3.2) |
| So the dense part must hold changes SINCE A REFRESH, not the changing part itself | ARGUED from the measurements |
| alpha = 1 puts BK pivots below 1e-8 of norm(K) and gives projection errors up to 5e-5; alpha = tau_sigma gives none below, and errors of 1e-11..1e-13 | MEASURED offline, dense BK and sparse LU (3.4); Pardiso's sparse ordering NOT measured |
| A_E itself is rank-deficient on 200 A-corpus QPs (MESH, MSS1, MSS2, LAKES, LEWISPOL) and 5 + 7 MM QPs | MEASURED (3.5) |
| **But ACOPR118 m1's deficiency is NOT that class.** A_E has full rank there (sigma_min 3.5e-3, no fixed columns). The rank repair reads kStuck: an INCONSISTENT dependency of depth 17-25, created by changing members | MEASURED (3.5); corrects spike note 10.3 item 3 |
| Even the metric-free gate at the add site (spike `orc`) leaves deficiency on 6 of the 21 QPs. Likely why: the exchange uses the H-metric factor's coefficients, and the other growth sites are ungated | MEASURED (3.6) + INFERRED |
| Prior art: the production metric-free codes keep a factor of the constraint rows alone (LUSOL basis, TQ, HiGHS basis LU); the KKT-solve tests (Gill-Wong, qpOASES "full") are exact only with an unregularized (2,2) block | VERIFIED in sources (section 2) |

**Corrections to the rulings, to be ruled on:**
1. The criterion becomes sigma_min of the post-admission set, not the candidate's distance.
2. The dense/sparse choice follows n_F (the dense factor's size). The border cap follows the
   changes since the last refresh, not the changing part's size.
3. ACOPR118 m1 is not the mandatory-row case. The changing-part gate, its exits and the entry
   reading carry it, not the fixed-part check.

## 1. What was measured, and how

| script (`tools/`) | input | output (`out/`) |
|---|---|---|
| `passes.py` | spike `shadow3O` logs (m8 trajectory, oracle on), P lines: minor, m = me + W_I, nfree, rank, sigma | `passes_shadow3O.txt` |
| `corpus.py`, `corpus_summ.py` | manifests (n, me, mi); judged.tsv (class, minors, facts; arm base); m8 replay `base.res` (final z, lambda_i) | `corpus.txt`, `corpus_summ.txt` |
| `dhist.py` | C/O/P lines of `shadow3O` and `orc`: oracle distance d and singular-value gap | `dhist_*.txt` |
| `eqrank_all.py` | every dump of the three corpora: rank of A_E on the non-fixed columns (dense SVD, 1e-9 relative; 13 large MM skipped) | `eqrank_all.txt` |
| `finalws.py`, `eqrank.py` | ACOPR118 m1, ACOPP118 m5, SAWPATH | inline (3.5) |
| `greedy_trace.py`, `sigma_exp2.py` | ACOPP118 m5, NET3 m11, ACOPR118 m1 dumps + m8 final iterates | `greedy_acopp_m5.txt`, `sigma_exp2*.txt` |

Limits:
- The spike logs carry working-set SIZES per pass, not member identities. Exchanges (one in, one
  out) are invisible in the size churn, and the border dimension under a refresh policy cannot be
  simulated from them. Section 7 lists what a logging prototype must add.
- The corpus working-set figures are END-of-solve counts of nonzero multipliers: a LOWER bound on
  the final working set, which misses degenerate members.

## 2. Prior art (A)

Sources were opened by a research sub-agent unless marked; see its report (summarized here). Rules
followed:
- SNOPT, SQOPT and MINOS: user guides and papers only, no source.
- qpOASES (LGPL) and SuiteSparseQR (GPL): papers, manuals and user guides only.
- HiGHS (MIT, commit ae2dc9ee98), DAQP (MIT, f93cf023f5) and LUSOL (`nwh/lusol` LICENSE.md: BSD/MIT,
  (c) 2016 SOL, e35b66d237): source read, nothing copied.

Copies are in `prior-art/`. VERIFIED means read in the source at the page or file:line given;
FROM-MEMORY is marked.

| code | object factored | independence test | per candidate | per change | free-variable changes | undecided / dependent |
|---|---|---|---|---|---|---|
| **SQOPT/SNOPT/MINOS** (SNOPT SIAM Rev. 47 (2005) §4.3, §5.1-5.4; SQOPT 7 guide pp. 35-41; CME 338 notes 7/8/10) | LU of the basis B (LUSOL) in the B-S-N partition; Z = P[-B^-1 S; I; 0]; dense Cholesky of Z'HZ | built into the representation: a superbasic that hits a bound is always independent. A basic one needs a superbasic to enter B. Algebraically e_r is independent iff S'z != 0 with B'z = e_r (restated in Gill & Wong 2015, Result 5.1(b)): METRIC-FREE | one B' solve + S'z | Bartels-Golub-Reid LU update | bounds ARE the representation (variables move between B, S, N) | ratio-test pivot tolerance eps^(2/3) keeps tiny a'p from blocking. Basis repair: BR (TRP/TCP, tau_L <= 2.5) swaps slacks for dependent columns; BS re-picks a well-conditioned B (sigma_min(Z) >= 1). Ladder TPP -> TRP -> TCP over tau_L 3.99 ... 1.01, then "numerical error". Superbasic choice "max abs y_q" is FROM-MEMORY (Murtagh & Saunders 1978 not opened) |
| **LUSOL** (`lusol.f90:288-331, 140-154, 6292-6297`; Householder XIX 2014 talk) | sparse LU with TPP / TRP / TCP / TSP | U diagonal "small" if <= Utol1 = eps^0.67 (absolute) or <= Utol2 * max of its column (relative); on a column replacement, relative to the new column's norm: metric-free | - | lu8rpc reports rank -1 / 0 / +1 | - | the caller swaps in slacks. TRP is claimed rank-revealing in practice ("LU version of SVD"); TPP is not; all variants fail on some structured matrices |
| **qpOASES** (Ferreau et al., MPC 6 (2014) §2.2-2.3, §3.9 eqs. (13)-(17), (31)-(32); Potschka et al. 2010 report §4.2; manual 3.2) | dense TQ of A on the FREE variables, A_F (Z Y) = (0 T); Cholesky of Z'H_F Z | FAST test (default): `abs((Z'a)_i) > eps_LI ||a||^2` for some i, Euclidean, metric-free. FULL test ("reliable" preset): a KKT solve, dependent iff p = 0 (H metric) | O(n nZ); or one KKT backsolve | O(n^2) Givens | a bound fixes a variable: drop its column, update TQ | ratio test on the dependency coefficients (eq. 16-17, eps_den = eps_num = 1e3 eps, maxDualJump 1e8); "infinite step" means infeasible |
| **qpOASES-Schur** (Janka et al., MPC 8 (2016); paper NOT opened; doxygen only) | MA57 LDL' of K0 + dense Schur complement (maxSchurUpdates 75, rCondMin) | the full (KKT-metric) test, INFERRED | K0 + Schur solve | border | border | not verified |
| **HiGHS QUASS** (`qpsolver/quass.cpp:157-188, 497-510`; `basis.cpp:284-411`; `settings.hpp:35,71`) | an n x n basis of active rows/bounds + filler; simplex LU (HFactor), threshold 0.1 | d = Z'a by one ftran, restricted to the inactive-in-basis slots. Dependent if max abs(d_i) < 1e-12 (ABSOLUTE); otherwise swap with the largest pivot: metric-free | one ftran | LU update; refactor every 1000 | bounds are rows e_j of the same basis | returns kUndetermined: no repair, no exchange; ratio-test denominator 1e-8 filters |
| **DAQP** (arXiv 2103.16236 eq. (15); `factorization.c:19-118`; `auxiliary.c:348-450, 531-553, 689, 818-849`; `constants.h:34`) | LDL' of A_W H^-1 A_W' (dual; H^-1 metric; rows normalized) | new pivot D < 3.7e-11 (absolute on the squared distance); if rounding may dominate, `refine_pivot` forms the explicit residual, takes ONE correction (CSNE-like), and calls it singular if the residual falls 10x | O(abs(W) n + abs(W)^2) | rank-1 LDL' up/down-date | (dual; n/a) | singular direction p, ratio test on the dependency coefficients (Goldfarb-Idnani); `implied_last` drops an implied new row; `certified_dependency` checks the residual of A'p <= 1e-11 ||p||_1 |
| **Gill & Wong / SQIC; QPBLU** (Gill & Wong, MPC 7 (2015) §3, §5.2, §7, Results 3.3, 3.5, 4.2, 5.1; Wong thesis 2011; Huynh-Saunders and Maes-Saunders talks) | block-LU of the KKT: K0 once (MA57 / LUSOL / UMFPACK), dense C by LUMOD | a KKT solve with rhs (a, 0): independent iff u != 0, implemented as [u_B]_r <= 5e-9 [p_B]_r (H metric). In variable-reduction mode, the metric-free S'z | K solve + C solve | border; refactor at dim C > min(1000, (n_B + m)/2) or cond C > 1e16 | bounds are borders | the dependent blocker is swapped with the constraint being released (forced partner; "delayed deletion"). QPBLU "KKT repair" (TRP-LUSOL on A, then MA57) is costly. QPBLUR regularizes [H+dI A'; A -mu I] and STOPS detecting dependence ("KKT repair is not needed"): hven's present situation |
| **CSNE** (Björck, LAA 88/89 (1987) 31-48, restated in Carson & Dauzickaite, arXiv 2405.18363 §3; originals NOT opened) | Q-less R | residual with one correction step | 2 triangular solves per step | - | - | forward error ~ u^2 kappa^3 + the QR terms: "as accurate as QR" while kappa <~ u^(-1/2) for small residuals |
| **SuiteSparseQR** (user guide only; GPL, not usable as a dependency) | multifrontal QR | Heath: a column with norm <= 20 (m+n) eps max-col-norm counts as zero | - | refactor | - | "often but not always" right (Foster & Davis, TOMS 2013; not opened) |
| **GALAHAD QPA** (docs; BSD-3) | reference KKT (SLS) + Schur update (SCU, max_sc) | factorization pivot tolerance for dependencies | Schur solve | border | border | not documented in the part read |

**What prior art settles for hven:**

1. **Every metric-free production test reads a factor of the constraint rows alone** (basis LU, TQ,
   simplex basis), never through H. qpOASES's default fast test, `Z'a` on the free variables, is
   exactly the distance in ruling 1. Its own threshold scales with `||a||^2`: an absolute-on-squared
   style that DAQP shares.
2. **The KKT-solve tests are exact only with an exactly zero (2,2) block.** Gill-Wong, qpOASES-full
   and qpOASES-Schur (inferred) all need it. QPBLUR, with mu > 0, gave up on detection. hven's
   walk sits where QPBLUR sits. (The agent's inference, which agrees with spike 10.8: a primal shift
   alone keeps "u = 0 iff dependent". It is the mu block and the swamped zero test that break it.)
3. **Large-scale codes do not test "distance > tau" alone.** They control the CONDITIONING of the
   factor:
   - SQOPT's BS factorization targets sigma_min(Z) >= 1;
   - LUSOL's TRP bounds L to make U rank-revealing;
   - GW refactor on cond(C).

   That is the measured lesson of 3.3.
4. **Undecided / dependent exits in the literature:**
   - forced swap with the released constraint (GW);
   - ratio test on the dependency coefficients with a dual-jump cap (qpOASES, DAQP);
   - implied-row drop (DAQP);
   - basis repair by slack substitution (SQOPT).

   No surveyed code admits an undecided candidate.
5. **Free-variable changes** are either columns dropped from a dense factor on the free variables
   (qpOASES) or bounds as rows of one basis (HiGHS, SQOPT, GW borders). The sparse codes treat a
   bound like a constraint row and border it.

## 3. Measurements (B)

### 3.1 The 21-QP set, per pass (m8 trajectory, `passes.py`)

Changing part c = W_I + pins (pins = n - nfree). F changes = the fraction of consecutive passes
whose nfree differs (a LOWER bound: a pin-for-pin exchange keeps nfree).

| QP (base arm) | n / me / mi | W_I med/max | pins med/max | c med/max | nfree min/med | size churn per pass | F changes |
|---|---|---|---|---|---|---|---|
| ACOPP118 m3..m11 (7) | 344 / 236 / 372 | 0 / 0 | 96-108 / 108 | 96-108 / 108 | 236 / 236-248 | 0.28-0.88 | 0.28-0.88 |
| ACOPR118 m1 | 344 / 236 / 608 | 37 / 57 | 71 / 92 | 108 / 108 | 252 / 273 | 0.06 | 0.17 |
| BRITGAS m22, m27 | 450 / 360 / 0 | 0 | 68-81 / 75-85 | 68-81 / 85 | 365-375 | 0.17-0.68 | 0.17-0.68 |
| MSS1 d1m8a/b | 236 / 73 / 0 | 0 | 129-162 / 163 | 129-162 / 163 | 73-107 | 0.03-0.83 | 0.03-0.83 |
| NET3 m11 / m42 | 464 / 394 / 127 | 17 / 18 | 52 / 55 | 69-70 / 70 | 409-412 | 0.29-0.65 | 0-0.30 |
| NET3 d1m0 | 1379 / 394 / 127 | 34 / 38 | 747 / 954 | 783 / 985 | 425 / 631 | 0.93 | 0.91 |
| SAWPATH d1m2 | 1935 / 578 / 196 | 27 / 30 | 1329 / 1353 | 1356 / 1357 | 582 / 606 | 0.67 | 0.60 |
| STADAT1/2 (unskipped passes) | 2001 / 0 / 5999 | 353 / 706 | 0 | 353 / 706 | 2001 | 1.00 | 0 |
| STEENBRD m178 | 480 / 98 / 0 | 0 | 347 / 349 | 347 / 349 | 131 / 133 | 0.24 | 0.24 |
| YORKNET qp5 / qp26 | 824 / 256 / 0 | 0 | 546-568 / 568 | 546-568 / 568 | 256-274 | 0.36-0.55 | 0.36-0.55 |

All 23,750 unskipped passes, both arms:
- c: median 108, p90 699, p99 1357;
- c <= 128 on 62.5% of passes;
- mean size churn 0.63 per pass;
- nfree changes on 45% of passes.

**Shape.** On many of these QPs nfree equals me + W_I: ACOPP118 at 236 = me, MSS1 at 73, YORKNET qp5 at
256. Those are VERTICES in the free space, where any further pin is dependent by count (the
existing integer screen). The working set is mostly pins.

### 3.2 The three corpora (`corpus_summ.py`; end-of-solve counts, so lower bounds)

| corpus | QPs / minors | KKT facts per minor | n p50/p90/p99 | me p50/p90/p99 | end c = pins + W_I: p50/p90/p99/max | minors in QPs with end c <= 128 | minors in QPs with n <= 1000 / 2000 |
|---|---|---|---|---|---|---|---|
| A default | 2965 / 218,980 | 1.16 | 7 / 468 / 1379 | 3 / 114 / 578 | 2 / 90 / 740 / 963 | 63% | 84% / 98.5% |
| A sqp-qn | 3560 / 202,670 | 0.76 | 7 / 552 / 2182 | 2 / 118 / 713 | 1 / 53 / 949 / 1354 | 45% | 76% / 97% |
| MM | 113 / 85,405 | 0.83 | 480 / 4001 / 10000 | 77 / 1000 / 7500 | 1 / 346 / 3995 / 9999 | 65% | 30% / 62% |

Working rows dominate on MM (end W_I up to 9,999); pins dominate on the A corpora.

**This decides the structure** (ruling 2 tested):
- A DENSE factor of the changing part capped at 128 fits only 45-65% of the minors.
- The changing part is hundreds to thousands of members exactly where minors concentrate.
- But it changes by ~0.6 members per minor, and by construction of the walk by at most 2 per minor
  (add, drop, or exchange; entry repairs batch more).
- So the right dense object is the set of changes since a snapshot (the KKT border's own
  structure), with a refresh that refactors the snapshot. Its dimension is at most 2 x
  (minors since refresh), and smaller when members re-enter (a re-entry cancels its border).
- At a cap of 128 that is a refresh at most every 64 minors.
- Against the KKT's 0.76-1.16 factorizations per minor, the independence machinery adds at most
  1/64 per minor (<= 1.6%) in factorizations. ARGUED: the true border growth needs member identities
  (section 7).

### 3.3 Distance is not enough: what to threshold (`dhist.py`, `greedy_trace.py`, `sigma_exp2.py`)

**The oracle distance d has a clean gap once the invariant is enforced.**
- On the `orc` trajectory, of 14,571 readings none falls in [1e-12, 1e-8); 44 fall in [1e-8, 1e-6),
  27 of them on SAWPATH. Exact dependence clusters at 1e-16..1e-13.
- On the m8 trajectory (`shadow3O`, with W already deficient) the middle is filled: 1,529 readings
  in [1e-13, 1e-6), mostly ACOPR118 m1 (160), MSS1 d1m8b (178) and ACOPP118.
- **Witness threshold: tau_D = 1e-10 relative** sits in the empty decade with two decades of margin
  on each side. For contrast, the production H-metric rho of the oracle-dependent candidates spans
  1e-25..1e3, median ~1e-4: no threshold on it separates anything.

**But admitting on d >= 1e-6 does not keep the set full rank.**
- Measured on ACOPP118 m5: Ae, then the m8 final pins, seed pins and at-bound columns, each
  admitted iff d >= 1e-6 against the current set (dense).
- 94 admitted and 14 refused (refused d = 1e-17..2e-11: genuinely dependent).
- Along the way sigma_min(A_F)/sigma_max fell 3.8e-7 (pin 12, d = 1.0e-6), then 8.5e-9 (pin 14, d =
  2.3e-5), then 9.1e-11 (pin 224, d = 3.5e-5).
- Each pin was well clear of the span, by the distance test. The SET became numerically singular:
  removing a column from A_F shrinks sigma_min multiplicatively.
- A set at sigma ~1e-10 has the non-unique-multiplier pathology of spike 2.2 even though no single
  admission was "dependent". Spike 2.2a's cr-m10 run (independent, sigma ~3.75e-5, sigma^2 < mu)
  cycled for the same reason.

**What does predict the new set's sigma_min.**
- Write the candidate (unit norm, on F) as a = A'c + r, with r orthogonal to the rows. Then
  s = ||r|| / sqrt(1 + ||c||^2).
- On three QPs (2,008 candidates against W built at sigma_min >= 1e-6): ACOPP118 m5, NET3 m11 and
  ACOPR118 m1.
- `sigma_min([A; a']) / min(sigma_min(A), s)` lies in [0.71, 1.00] (median 0.97-1.00). The upper and
  lower bounds of 4.2 held on every candidate (0 violations).
- The naive lower bound `min(sigma_A, ||r||)/(1 + ||c||)` is 13 to 8e5 times too pessimistic: do not
  use it.
- Candidates' s spans every decade 1e-8..1e-3 on ACOPP118: there is NO empty band in sigma there.
  The tau_sigma choice therefore moves the trajectory; it must be swept (section 6).

### 3.4 The augmented system needs alpha = tau_sigma (`sigma_exp2.py`)

The working set W was built at sigma_min ~1e-6, with K_alpha = [alpha I, A'; A, 0] (dense
Bunch-Kaufman pivots via scipy.linalg.ldl; projection by sparse LU, no regularization):

| QP | alpha | min abs(eig)/norm(K) | min abs(BK pivot)/norm(K) | pivots < 1e-8 norm(K) | projection error |
|---|---|---|---|---|---|
| ACOPP118 m5 (sigma 1.2e-6) | 1 | 5.8e-13 | 3.2e-10 | 1 | 5.5e-8 |
| | 1e-6 | 4.2e-7 | 7.2e-7 | 0 | 5.5e-13 |
| ACOPP118 m5 (sigma 1e-7 build) | 1 | 4.2e-15 | 6.2e-12 | 2 | 5.1e-5 |
| | 1e-7 | 3.4e-8 | 6.2e-8 | 0 | 1.0e-11 |
| NET3 m11 | 1 | 2.2e-10 | 3.3e-10 | 2 | 4.9e-14 |
| | 1e-6 | 4.9e-7 | 9.9e-7 | 0 | 1.5e-13 |
| ACOPR118 m1 | 1 | 3.3e-7 | 1.0e-5 | 0 | 1.4e-11 |
| | 1e-6 | 5.4e-7 | 6.0e-7 | 0 | 8.7e-13 |

**Why.** K_alpha's eigenvalues are (alpha +- sqrt(alpha^2 + 4 sigma_i^2))/2.
- With alpha = 1 the negative ones are ~ -sigma^2: 1e-12..1e-14 for sigma 1e-6..1e-7. That is below
  Pardiso's static perturbation (`pivot_perturbation_exponent = 8`, i.e. 1e-8 relative), the same
  wall the spike hit at mu = 0.
- With alpha ~ sigma_min they are ~sigma. That is Björck's scaled augmented system, condition ~
  kappa(A), not kappa(A)^2.
- **Consequence.** tau_sigma has a floor set by the backend. With exponent 8, tau_sigma = 1e-7 leaves
  only ~3-6x margin over the perturbation threshold; **1e-6 leaves ~40-100x**.
- The Gram route (Cholesky of AA', pivots ~ sigma^2) and CSNE on it hit the same perturbation floor
  through `hven::linear` as configured. The rank repair avoids the floor only by a shift plus inverse
  iteration (resolution about sqrt(eps)).

NOT measured: Pardiso's sparse ordering and pivoting on K_alpha. Dense BK on a natural order is
evidence, not proof. Accelerate reports no perturbed-pivot count (UNOBSERVED).

### 3.5 The fixed part (ruling 3 tested; `eqrank_all.py`, `finalws.py`)

**A_E is rank-deficient on the non-fixed columns:**

| corpus | problems (QPs) | deficiency |
|---|---|---|
| A default | MESH (57) | 1-2 |
| | MSS1 (33) | 18-28 |
| | LAKES (2) | 1-2 |
| A sqp-qn | MESH (62) | 1-2 |
| | MSS1 (30) | 8-28 |
| | MSS2 (4) | 52-325 |
| | LAKES (3) | - |
| | LEWISPOL (1) | 3 |
| MM (73 checked; 13 large skipped) | QBORE3D | 2 |
| | QETAMACR | 1 |
| | QSCORPIO | 30 |
| | QSHELL | 1 |
| | QSIERRA | 10 |
| MM, all-zero equality rows on the non-fixed columns | QBRANDY (27), QPILOTNO (24), QRECIPE (3), QSHIP04L/S (42), QSHIP08L/S (66) | - |

Ruling 3's once-per-solve treatment is therefore needed (about 3% of A QPs, 10-16% of MM).

**But it does not cover the case it was raised for.**
- **A_E has full rank in every 21-set QP checked:**
  - ACOPR118 m1: 236/236, sigma_min/sigma_max 3.5e-3, 0 fixed columns;
  - ACOPP118 m5: 3.2e-3;
  - NET3 m11: 1.2e-5;
  - SAWPATH: 8.7e-2;
  - MSS1 d1m8a/b: 0.95;
  - STEENBRD: 0.35.
- **ACOPR118 m1's deficiency is created by changing members.** The `on` arms' R lines read the rank
  repair as kStuck with deficiency 17-25: an INCONSISTENT dependency with no releasable member of
  the right orientation.
- At the m8 final iterate the working set is full rank (250 rows, sigma_min 1.6e-3).
- So ACOPR118 m1 is the pin/inequality-created class, entered while the walk ran on a dependent set.
  The changing-part gate prevents it, and the entry reading plus its exits must clear it. Spike
  note 10.3 item 3 should be re-labelled.

### 3.6 The gate alone is not the invariant (`orc` P lines)

Under `orc` (the metric-free oracle gating the add site), 6 QPs still develop deficiency from
full-rank seeds:

| QP, arm | passes with deficiency |
|---|---|
| NET3 m42 base | 31/52 |
| NET3 m42 on | 67/88 |
| SAWPATH base | 36/489 |
| SAWPATH on | 81/519 |
| YORKNET qp5 base | 355/928 |
| NET3 d1m0 on | 124/1400 |
| MSS1 d1m8a | 15/199 |
| ACOPR118 m1 base (dependent at its first logged pass) | 2336/2791 |

Example: NET3 m42 minor 3, where a row leaves and a pin enters, and the rank goes 406 -> 405.

Per the spike header, `orc` exchanges with "the pass factor's coefficients" (H metric), and gates
only the add site. INFERRED: an exchange whose leaver is not in the metric-free dependency, or an
ungated growth site (ride add, repair pins, entry), keeps or creates the deficiency. The design
therefore gates EVERY growth site and takes exchange coefficients from the SAME metric-free factor.

## 4. The decision rule

### 4.1 Objects

- **Rows.** Equality rows, working inequality rows, and the candidate, each divided by its 2-norm on
  the full column set. Pins are e_j.
- **F.** The free columns (neither pinned nor fixed). A = A_{W,F} (m x n_F). A candidate a is
  restricted to F, keeping its FULL-column normalization, the same normalization as the members
  (a pin is e_j on F). (Ruled 2026-12-11, amending "unit-normalized on F": then s and the bound of
  4.2 read exactly the matrix the set will hold, and a row whose mass sits on pinned columns reads
  as dependent, as the pins-as-rows equivalence below requires.)
- **Equivalence.** dist(a_F, range(A_F')) equals the distance of a from the span of the rows plus
  the pins' e_j (section 2's "pins as rows"). Also, sigma_min(A_{F minus j}) >= sigma_min([A_F; e_j'])
  (Schur complement), so certifying the pins-as-rows matrix certifies the column-deleted one.
- **Invariant.** sigma_min(A_{W,F}) >= tau_sigma at every pass where the fixed part allows it.
- **Thresholds.** One set, every path:
  - tau_D = 1e-10 (witness);
  - tau_sigma (default 1e-6, swept);
  - band factor sqrt(2).

### 4.2 The bound (proof)

Let A have full row rank, with sigma_A = sigma_min(A), G = AA' and c = G^-1 A a, and let
r = a - A'c (orthogonal to the rows), rho = ||r||, and N = [A; a'].

Then NN' = L diag(G, rho^2) L' with L = [[I, 0], [c', 1]]. For a unit vector x = (x1, x2), let
y = L'x = (x1 + c x2, x2). Then:

- x' NN' x = y1' G y1 + rho^2 x2^2 >= sigma_A^2 ||x1 + c x2||^2 + rho^2 x2^2.
- The components of x1 orthogonal to c contribute >= sigma_A^2.
- Along x1 = -s c/||c||, the form is the 2 x 2 matrix [[sigma_A^2, -sigma_A^2 ||c||],
  [-sigma_A^2 ||c||, sigma_A^2 ||c||^2 + rho^2]]. Its determinant is sigma_A^2 rho^2, so
  lambda_min >= det/trace.

Hence:

`sigma_min(N)^2 >= 1 / (1/sigma_A^2 + (1 + ||c||^2)/rho^2)   =>   sigma_min(N) >= min(sigma_A, s)/sqrt(2)`.

Upper bound:
- For y = (-c, 1), ||N'y|| / ||y|| = rho / sqrt(1 + ||c||^2) = s.
- Interlacing gives sigma_min(N) <= sigma_A.

So:

**min(sigma_A, s)/sqrt(2) <= sigma_min(N) <= min(sigma_A, s).** Measured tight (ratio 0.71-1.00, 3.3).

Notes:
- The UPPER bound holds for ANY coefficient vector c and its explicit residual. That is the
  rigorous side, and the one that decides refusals.
- **Drops never lower sigma_min.** Deleting a row, or freeing a pin (adding a column), cannot
  decrease the smallest singular value of the rest (interlacing), so a certified lower bound
  survives drops.

### 4.3 Floating point: the three verdicts and their band

From one solve (section 5) we have a computed c and the explicit residual r_hat = fl(a - A'c). Then:

**1. Witness floor.** As R-E's `dependency_rounding_floor`:
`phi = kappa (n_F + m) eps (1 + ||c||_1)` with unit rows and kappa = 10. The true residual of THIS c is
<= rho_hat + phi with rho_hat = ||r_hat||. This needs only the standard model. Near the threshold,
r_hat can be formed exactly with `ExactSum` (one expansion per pinned/free entry).

**2. Orthogonality defect.** True distance d* = ||(I - P) a||, with P r_hat = A'G^-1 A r_hat. Then:
- d* >= rho_hat - phi - ||A r_hat||/sigma_A^lo;
- ||c*|| <= ||c|| + ||A r_hat||/(sigma_A^lo)^2.

Both are computable from one product A r_hat (plus its own floor) and the current set's certified
lower bound sigma_A^lo. One correction step (CSNE / refinement on the same factor) makes A r_hat
small. DAQP's `refine_pivot` does exactly this.

**3. Brackets.**
- `s_hi = (rho_hat + phi) / sqrt(1 + ||c||^2)`: rigorous.
- `s_lo = d*_lo / sqrt(1 + (||c||_hi)^2)`.
- `sig_hi = min(sigma_A^hi, s_hi)`.
- `sig_lo = min(sigma_A^lo, s_lo) / sqrt(2)`.

**4. Verdicts, in order:**

| verdict | condition | effect |
|---|---|---|
| **DEPENDENT** | rho_hat + phi <= tau_D | certified, with coefficients c (exchange, Farkas consistency gamma = c'b - b_a as the rank repair reads it) |
| **NEAR-DEPENDENT** | sig_hi < tau_sigma | certified that the new set would be numerically rank-deficient; treated as dependent, with the same c |
| **INDEPENDENT** | sig_lo >= tau_sigma | admit; the new set's sigma_A^lo := sig_lo, sigma_A^hi := sig_hi |
| **UNDECIDED** | otherwise | never admitted (4.5) |

**The band.** Its width is the sqrt(2) of 4.2 times the ratio sigma_A^hi/sigma_A^lo of the current
bracket, plus phi and the defect terms. The refresh (5.3) re-measures sigma_A, which keeps that
ratio near 1.

**The bound decays.** sigma_A^lo decays by at most sqrt(2) per admission while the old sigma_A is the
binding term. When sigma_A^lo falls below sqrt(2) tau_sigma while sigma_A^hi does not, the next
candidate triggers a re-measurement (5.3), not a refusal.

**Both paths.** The dense path computes the same quantities from its QR. There, sigma_A can be read
exactly: the SVD of R at refresh, or ICE (Bischof, SIMAX 11 (1990) 312-322) between refreshes. ICE
gives an UPPER bound: it moves sigma_A^hi, never sigma_A^lo.

### 4.4 Scale

Rows are 2-norm normalized, and pins are unit. The criterion is Euclidean in the QP's own (already
scaled) variables. That is a choice, the one qpOASES's fast test and HiGHS make, and the note says
so.

tau_sigma is absolute on the normalized rows. sigma_max <= sqrt(m) can be folded in (the rank
repair uses kRankNullTol x ||M_F||); propose relative to ||A||_F / sqrt(m) and sweep.

### 4.5 Exits (dependent / near-dependent / undecided)

In the order tried:

1. **Implied-row drop (DAQP `implied_last`).** The candidate is implied by the set when the
   dependency is CONSISTENT (|gamma| <= the rank repair's consistency margin) and the candidate
   becomes active at the same point. It is passed over permanently for this face (point memory).
   This is the dependent/consistent case; it makes no change to the working set.
2. **Exchange along c.** Leaver = argmin of the ratio test on the dependency coefficients
   (qpOASES eq. 16-17, Goldfarb-Idnani, DAQP). Guards:
   - eps_den = 1e3 eps on |c_k| relative to ||c||_inf;
   - a cap on the multiplier jump (1e8, as maxDualJump).

   The exchanged set is RE-TESTED by the same rule: the leaver must leave the set with
   sigma_min >= tau_sigma, which the exchange's own s on the new set certifies. The forced GW
   partner (the constraint being released) is preferred when the walk is in an intermediate
   (delayed-deletion) iterate.
3. **Pass-over** within the existing allowance, then the existing refused-blocker path.
4. **Honest end** (kNumericalError) with a counter.

An UNDECIDED candidate uses (2) with its c (a valid near-dependency vector), never admission.

## 5. Candidate designs (C)

### 5.1 Design 1 as ruled: fixed sparse factor of A_E (once per solve) + dense changing part

- **What it is.** Factor the projection onto null(A_E) once per solve: K_alpha on A_E, all non-fixed
  columns, pins as rows. Keep the changing rows (working inequalities and pins as e_j) as a dense
  incrementally updated QR of their projections P_E C', with a cap.
- **Correctness.** As 4.3. sigma of the full set comes from sigma(A_E) (once per solve) and the dense
  R of the projected rows, via the same L-factor argument (block form).
- **Cost.**
  - Per candidate: 2 K solves (projection) + O(n k) dense + one correction (2 more solves).
  - Per add: 1 K solve + O(n k).
  - Per drop: O(n k) Givens.
  - Per F change: a pin is a row add/drop in the dense part.
  - Memory: n x k dense (P_E C' columns).
- **Verdict: REFUTED by 3.1-3.2.** k = c = W_I + pins exceeds 128 on 37-55% of the A corpora's minors
  and on 6 of the 21 QPs throughout (NET3 d1m0 985, SAWPATH 1357, YORKNET 568, STEENBRD 349, MSS1
  163, STADAT 706). A cap-and-fallback would be the common path, not the exception.
- **What survives.** The fixed-part factorization, as the once-per-solve rank check of ruling 3,
  and the idea of a sparse factor with a dense correction.

### 5.2 Design 2: a second sparse factor with the identity in the (1,1) block (RECOMMENDED for large n_F, in snapshot form)

- **Object.** K_alpha = [alpha I_{F0}, A_{W0,F0}'; A_{W0,F0}, 0] for a SNAPSHOT (W0, F0) taken at
  refresh. Snapshot pins are eliminated (columns removed), as on the bound-eliminated KKT path.
  alpha = tau_sigma (3.4).
- **Projection.** K_alpha [u; v] = [alpha a; 0] gives u = (I - P) a, and c = v / alpha, the explicit
  coefficients. The witness is r_hat = a - A'c, formed from A, not from u.
- **Borders, since the snapshot.** The Gill-Murray-Saunders-Wright 1990 / GW 2015 §5.2 bordering,
  applied to the projection system instead of the KKT:

  | change | border vector | D entry |
  |---|---|---|
  | added row b | [b_{F0}; 0] | 0 |
  | added pin j in F0 | [e_j; 0] | 0 |
  | dropped snapshot row i | [0; e_i] | 0 (the row's equation is absorbed, v_i = 0) |
  | released snapshot pin j (column re-enters F) | [0; A_{W0, j}] | alpha |

  A re-entry of a member dropped since the snapshot (or vice versa) DELETES its border instead of
  adding one. The walk's re-entry pattern (spike 2.2: drop j, re-enter j) therefore keeps the border
  small.
- **Free-column changes** are exactly the pin rows. Mixed terms appear only between an added row and
  a released snapshot pin: the coupling D_{row,col} = b_j. So D is a small DENSE symmetric block, not
  a diagonal.
- **Reuse.**
  - `hven::linear::SymmetricFactor` (a separate instance, the KKT options).
  - The Schur-complement border stack (`detail/kkt/schur_complement.h`: cached K0^-1 v per border,
    two K0 solves per solve, batching, the 128 cap via `needs_refactorization`, the condition
    estimate).
  - It needs ONE extension: a general symmetric D (today D = diag). That is a contained change to C's
    assembly; the invariant ("C bit-identical to a from-scratch assembly") carries over.
  - R-E's rounding floor and `ExactSum` for the witness.
  - `ws_independence` keeps the entry structural tests (R-A).
- **Symbolic analysis.** K_alpha's pattern is a subset of the eliminated-path KKT pattern (H's
  off-diagonals absent, the (2,2) diagonal present). Two options:
  - give it its own analysis, which has less fill;
  - or factor it on the KKT's analysis with H's off-diagonals as explicit zeros, with no new
    analysis but the KKT's fill. To measure (section 6, S3).
- **Refresh** (one factorization of K_alpha, and an analysis when W0's rows change) when any of:
  - border dim > 128;
  - `needs_refactorization` (C's condition > 1e9 or near-singular);
  - a candidate needs sigma_A re-measured (4.3);
  - the factor reports perturbed pivots > 0 (MKL), or the projection's explicit residual check fails.
- **Re-measuring sigma_A at refresh.** Block inverse iteration on the factor (as the rank repair's
  Ritz reading), few solves. That gives an estimate, and an UPPER bound by Rayleigh.
- **The certified lower bound at refresh** comes from the factor's backward stability with no
  perturbed pivot (MKL). sigma_min(K_alpha) is read from the inverse iteration with a safety factor
  of 10. This is the one estimate-based step; it is stated as such. On Accelerate (no perturbation
  count, UNOBSERVED) each projection's explicit residual `||alpha u + A'v - alpha a||,
  ||A u||` is checked against its floor, never assumed.
- **Cost:**
  - per candidate: 2 K0 solves + O(n k) + one correction (2 K0 solves), so <= 4 backend solves (the
    spike's exact test: 2.0-5.7);
  - per add / F change: 1 K0 solve (cached K0^-1 v) + C update O(k^2) + dense refactor O(k^3/3) at
    k <= 128, i.e. < 1e6 flops;
  - per drop: one border (snapshot member) or one deletion O(k^2);
  - per refresh: 1 factorization (+ analysis), at most every 64 minors at the walk's <= 2 changes per
    minor;
  - memory: k cached n-vectors, at most 20,000 x 128 doubles = 20 MB at the corpus maximum.
- **Failure modes.**
  - Pardiso's ordering yields small pivots on K_alpha anyway (unmeasured). Response: refresh, then
    the dense path if n_F allows, else UNDECIDED reads plus an honest end. If perturbed pivots are
    frequent, a per-instance `pivot_perturbation_exponent` for THIS factor is an **IPARM-SURFACE**
    item: labelled, with validation evidence, not done here.
  - sigma_A decays fast, causing refresh churn: count it.
  - The D-extension is a new code path in a numerically sensitive class: fault-injection tests are
    needed.

### 5.3 Design 3: sparse rank-revealing LU of the working rows (LUSOL TRP / SQOPT-style basis)

- **Object.** A_{W,F}' (n_F x m) factored by LUSOL with TRP (tau_L <= 2.5-4), or an SQOPT basis
  B (m x m) chosen from the free columns with Z = [-B^-1 S; I].
- **Test.** S'z with B'z = e_r for a basic-variable bound (metric-free, GW Result 5.1). For a row,
  the U diagonal of the bordered factor; LUSOL's lu8 update reports rank -1/0/+1 against
  Utol2 x ||new column||.
- **Cost.** One B' solve per candidate. One Bartels-Golub update per change. Refactor every ~100
  updates.
- **Correctness.** TRP is rank-revealing in practice, not in theory (LUSOL's own talk: all variants
  fail on some structured matrices). Its "small diagonal" is relative to the column, not sigma_min:
  the same shortfall as 3.3's distance test, which is why SQOPT adds the BS repair targeting
  sigma_min(Z) >= 1.
- **Reuse.** None. It is a second sparse LU engine outside `hven::linear`. The backend ruling
  (production LA through MKL/Accelerate via `hven::linear`) forbids it without a new ruling. LUSOL is
  BSD/MIT-licensed (vendorable, with a notices entry) but Fortran 90, and has no Accelerate
  counterpart.
- **Verdict.** A strong algorithmic reference (the BS repair's sigma_min(Z) target is the
  conditioning control this design adopts), but not recommended for hven: governance, a second
  engine, and no rank guarantee beyond Design 2's.

### 5.4 The dense path (small n_F; also the reference)

- **Object.** Householder QR of A_{W,F}' (n_F x m), with full Q (n_F x n_F) as qpOASES's TQ keeps it,
  or thin Q with Daniel-Gragg-Kaufman-Stewart reorthogonalization (Math. Comp. 30 (1976) 772-795).
- **Test.**
  - Q'a gives c (via R) and r = the null part, all from one O(n_F m) product.
  - phi from the Householder backward error, `c n_F m eps`.
  - sigma_A exact from R: ICE per update, SVD at refresh.
- **Updates.**
  - Row add: append a column, O(n_F m).
  - Row drop: delete a column, Givens O(m^2) + O(n_F m).
  - Pin add: delete a row of A', O(n_F m).
  - Pin release: add a row.
- **Memory.** n_F^2 doubles: 18 MB at the proposed cap n_F <= 1500. This covers the QPs carrying 84%
  / 76% / 30% (n <= 1000) or 98.5% / 97% / 62% (n <= 2000) of the minors on Ad / Aq / MM (3.2).
- **Choice of path.** The dense/sparse choice follows n_F, which sets the dense factor's memory and
  flops. It does not follow the problem's KKT backend choice, nor the changing part's size (amending
  ruling 2).
- **Reference role.** For n_F under the cap, the dense path IS production. Above it, the dense path
  is the test reference for the sparse path on the problems where both apply.
- **The dense-SVD oracle** (spike `DenseOracle`) stays a test-only seam (`HVEN_TESTING`).

### 5.5 Fixed part, once per solve (ruling 3)

- **Reading.** A_E over its 2-norms, on the non-fixed columns. Dense path: a rank-revealing QR (or
  SVD) at most once per solve. Sparse path: K_alpha with W0 = E, plus the rank repair's Gram reading
  (the existing `rank_repair` machinery: block inverse iteration, a Ritz read from M itself).
  All-zero rows are read structurally.
- **Consistent dependent rows** (gamma within the rank repair's consistency margin): removed for the
  walk. Their multipliers are reported as 0, and the classification re-reads the full rows at the
  end. The terminal certificate and the Farkas verifier always see the full A_E.
- **Inconsistent:** the existing Farkas route.
- **Measured need:** about 3% of A QPs and 10-16% of MM QPs (3.5). None of the 21-set.

## 6. Recommendation and staged plan (D)

**Recommended design.** The rule of section 4 (tau_D witness; sigma_min bracket with the sqrt(2)
bound; tau_sigma; exits of 4.5), applied at EVERY growth site, with exchange coefficients from the
same factor. Computation:
- the dense QR path for n_F <= 1500;
- Design 2 in snapshot form above;
- the fixed-part reading once per solve.

**Stages** (each on its own branch, each gated by its criteria; the 21-QP set of spike 10.3 is the
regression list throughout):

**S0. Logging prototype (env-gated, no behaviour change).**
- Per pass, log:
  - member identities (or add/drop events with indices) for rows and pins;
  - per tested candidate: rho_hat, ||c||, s_hi, the dense sigma_min(N) and sigma_min(A);
  - which growth site produced each admission.
- Measures:
  - the border dimension under the proposed refresh policy (replay offline);
  - the s distribution on all three corpora (which tau_sigma);
  - the growth-site attribution of 3.6.
- Accept when: the logs reproduce m8's trajectories (42/42 results identical as in the spike), and
  the offline border replay gives p99 refresh interval and refreshes per minor on each corpus.

**S1. Dense reference + rule, n_F <= cap.**
- `ws_independence`: a `DenseIndependence` factor, with the add site, the ride add, the repair pins,
  the exchange re-test and the entry reading routed through the rule.
- Exits (4.5) with counters.
- The H-metric gray re-read retired for n_F <= cap.
- Above the cap, production is unchanged (staged).
- tau_sigma swept over {1e-7, 1e-6, 1e-5} as arms, the pre-registered default 1e-6.

Accept only if ALL of the following hold:
1. **Zero false answers on the 21-QP set against the oracle seam:**
   - no INDEPENDENT verdict with oracle sigma_min(N) < tau_sigma / sqrt(2);
   - no DEPENDENT verdict with oracle d > 10 tau_D;
   - no NEAR-DEPENDENT verdict with oracle sigma_min(N) >= tau_sigma.
2. Deficiency 0 (oracle rank at 1e-9, and sigma_min >= tau_sigma / 2) at every pass after the entry
   reading, on every 21-set QP whose A_E has full rank on F0 (all of them, 3.5).
3. ACOPP118 x7 correct on both arms.
4. Harness, three corpora x {base, on}: no new FALSE_OPTIMAL / FALSE_INFEASIBLE; correct optima >= m8
   on every (corpus, arm); every class change outside failure -> optimum explained.
5. TRAIN 547: no solved-cell loss.
6. Cost (counters): mean backend-free dense work only (no new factorization) for n_F <= cap; wall time
   informational.

**S2. Fixed-part reading** (5.5). Accept if:
- MESH, MSS1 main, MSS2, LAKES, LEWISPOL and the MM five run with deficiency 0 after the reduction, and
  are no worse in class than m8;
- the zero-row MM QPs read structurally;
- the S1 harness and TRAIN criteria hold.

**S3. Sparse path** (Design 2 snapshot + general-D border).

Accept if:
1. **Verdict agreement with the dense path (S1) on every candidate where both run** (n_F <= cap, sparse
   forced): no opposite certified verdicts (I vs D/near-D). UNDECIDED disagreements are counted and
   reported.
2. **Perturbed pivots on K_alpha** (MKL): measured on all three corpora. Target 0. If nonzero on more
   than 1% of refreshes, STOP and raise the IPARM-SURFACE question with the evidence.
3. **Cost budget** (pre-registered, counters), per corpus:
   - independence factorizations <= 3% of KKT factorizations;
   - independence backend solves <= 4 per tested candidate (mean) and <= 25% of the KKT's backend
     solves;
   - border dimension <= 128 by construction, with refreshes per minor reported.
4. The S1 harness and TRAIN criteria, now on all n_F.

**S4.** mu = 0 by refinement on certified sets (spike 10.6 S4), unchanged. Its premise ("certified
independent") is what S1-S3 provide. The tau_sigma floor of 3.4 is also S4's floor.

**Cost budget, stated once:**
- dense path: no factorization; O(n_F m) per candidate and per change;
- sparse path: <= 4 solves per candidate, 1 solve plus O(k^2 + k^3/3) per change, <= 1
  factorization per 64 minors (argued) and <= 3% of the KKT's (accepted);
- fixed part: <= 1 reading per solve.

## 7. Open risks and what a prototype must log

1. **tau_sigma moves trajectories.** ACOPP118's candidates populate every decade of s from 1e-8 to
   1e-3 (3.3). Hence the S1 sweep, with the TRAIN and harness criteria per arm.
   - With mu = 1e-8 kept (before S4), directions with sigma in [1e-6, 1e-4] are still
     under-resolved by the KKT solve (sigma^2 < mu).
   - A tau_sigma of 1e-4 would match mu, but refuses more.
   - The sweep decides; the floor is set by 3.4.
2. **Pardiso on K_alpha is unmeasured.** Its sparse ordering's pivots on the scaled augmented system,
   and Accelerate's behaviour, which is UNOBSERVED (no perturbation count): explicit residual checks
   are mandatory there.
3. **Undecided refusals can end solves.** That is the spike's `on` failure class 1. The exits are
   prior-art standard, but their yield is unmeasured. The harness's honest-failure column is the
   check.
4. **The seed or entry set may already be dependent and inconsistent** (ACOPR118 m1 class). The entry
   reading must release on consistent directions and route inconsistent ones to the existing
   orientation / Farkas logic. kStuck readings must be counted, and are a STOP for S1 if they are
   not resolved.
5. **The SchurComplement general-D extension** touches a class whose bit-identity invariant other
   code relies on. It needs its own tests and review.
6. **The sigma_A lower bound at refresh** on the sparse path is estimate-based (5.2). That is the one
   non-rigorous link. A mis-estimate admits a set below tau_sigma, never an exactly dependent one:
   the witness and the upper-bound sides stay rigorous.

**What S0 must log** (the data on disk does not carry it):
- member identities per pass;
- per candidate: rho_hat, ||c||_2, ||c||_1, s_hi, the oracle sigma_min(N) and sigma_min(A_{W,F});
- the growth site of each admission;
- exchange leaver choices and their coefficient source;
- per refresh: perturbed pivots, inertia, the sigma_A estimate.

## 7a. S0 measurement (2026-12-11): border dimension and refresh rate

The S0 logging prototype (`HVEN_QPINDEP=s0`, commit 8224e8b8b; inert when unset) logged member
identities per pass and the growth site of every admission. Identity: with the switch unset AND with
the logging on, the 21-QP set's 42 replay results are identical to m8; the three corpora with the
logging on are identical to the spike's switch-unset passes (5,930 / 7,120 / 219 result files, 0
different). Offline replay (`$HVB_DATA/tmp/qp-indep/s1/tools/border.py`) of the snapshot + border
policy of 5.2: snapshot at the walk's first pass and at each refresh, border = members added plus
members dropped since the snapshot (a re-entry cancels), refresh when the border would exceed 128.
"Minors" counts the logged passes from a walk's first to its last (a one-pass walk contributes 0).

| corpus / arm | minors | refreshes per minor | walks with a refresh | interval p10 / p50 / p90 (minors) | border p50 / p90 / p99 (minor-weighted) |
|---|---|---|---|---|---|
| A default base | 121,255 | 0.0016 | 2.9% | 113 / 129 / 219 | 58 / 104 / 125 |
| A default on | 133,798 | 0.0016 | 3.3% | 118 / 129 / 209 | 56 / 105 / 125 |
| A sqp-qn base | 72,215 | 0.0023 | 2.7% | 129 / 129 / 278 | 36 / 103 / 126 |
| A sqp-qn on | 87,878 | 0.0023 | 3.4% | 129 / 129 / 211 | 43 / 104 / 125 |
| MM base | 82,729 | 0.0065 | 53% | 105 / 129 / 135 | 66 / 115 / 127 |
| MM on | 125,944 | 0.0063 | 57% | 100 / 129 / 143 | 66 / 116 / 127 |

So the argued bound (at most one refresh per 64 minors, <= 1.6% in factorizations) holds MEASURED:
the border grows by about one member per minor (re-entries cancel rarely; interval p50 = cap + 1),
and refreshes cost 0.16-0.23% of minors on the A corpora and 0.65% on MM. This settles the
"border dimension and refresh rate" item of section 8 for S3.

Growth-site attribution on the 21-QP set (m8 trajectory, oracle on, tau_sigma = 1e-6): of the
admissions after which the dense sigma_min crossed below tau, exchange 111, ordinary add 53, shift
add 8, ride 3 -- the exchange (H-metric coefficients) leads, as 3.6 inferred. The rule's would-be
verdicts there (sigma_W read exactly): I 9,819, N 9,679, D 3,145, U 70; zero false verdicts against
the oracle sigma_min(N).

## 8. Verified vs inferred

**Measured (scripts and outputs in scratch):** every table in section 3:
- the 21-set per-pass structure;
- the corpus structure (end-of-solve, lower bounds);
- the d gap on `orc`;
- the greedy sigma collapse;
- the [0.71, 1.00] tightness and 0 bound violations (2,008 candidates, 3 QPs);
- the alpha table (dense BK + sparse LU, offline);
- A_E rank across the corpora;
- ACOPR118 m1's full-rank A_E and kStuck readings;
- the `orc` deficiencies.

**Proved:** the two-sided bound of 4.2, and the drop monotonicity.

**Argued, not measured:**
- the border dimension and refresh rate: MEASURED by S0 (section 7a);
- Pardiso/Accelerate pivots on K_alpha;
- the cost of K_alpha's analysis vs reuse;
- the exits' yield;
- that every 3.6 deficiency comes from ungated sites or H-metric exchange coefficients.

**Prior art:** VERIFIED entries cite the page or file:line read. Not opened:
- Murtagh & Saunders 1978;
- Janka et al. 2016;
- Huynh 2008;
- Björck 1987 (original) and his 1996 book;
- Davis 2011 and Foster & Davis 2013;
- Gill, Murray, Saunders & Wright 1990;
- Bartlett & Biegler 2006;
- Saunders 1996.

The claims attributed to them are restated from secondary sources or marked FROM-MEMORY.

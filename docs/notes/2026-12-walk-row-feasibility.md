# The walk's row feasibility (walk-rows, 2026-12)

Branch `walk-rows` from m8 1e8034590. A correctness defect in the active-set QP walk: on QPs an
external oracle solves, the walk ended `kNumericalError` (or at the minor cap) standing OFF its own
mandatory rows -- the linearized equalities or the box -- by far more than the feasibility
tolerance. This note states the root causes as measured, the invariant, the fix, the termination
argument, the prior art, and the evidence. It is the design record; the code's contract text is in
`walk_engine.h` section 5 (THE ROW GUARD, THE MANDATORY-ROW INVARIANT, THE LEAK BUDGET) and in
`eqp_solve.h` (THE ROW GUARD's KRYLOV REFINEMENT).

## 1. Root causes, per leak path (measured)

Instrument: the walk-diag scratch build (m8 + a temporary exit-line patch) with a per-pass trace
added in a scratch worktree (never landed): at every pass top, the equality-row and box violation
of the iterate; after every EQP solve, the residual of the answer's LANDING POINT on its equality
rows, working rows and pins, and its ratio to the row's contract tolerance (`row_tolerance` at the
iterate's row scale); every blocker's dependency verdict, every pass-over check and every step.
Replays of the 18 dumped failing QPs (`/home/ghecht/hvb-data/tmp/walk-diag/replays`, SHA256SUMS
there) on a fresh engine. Data: `/home/ghecht/hvb-data/tmp/walk-rows/trace-*`.

**Root cause 1 -- the regularized EQP answer does not land on its face (the dominant one).** The
walk solves each working set's EQP through K = [H + delta I, A'; A, -mu I] (mu = 1e-8) and one
mu-free refinement step. Per eigen-direction of S = A_W (H_FF + delta I)^-1 A_W', the regularized
answer resolves a constraint direction only to s_i / (s_i + mu), and the refinement step contracts
the remaining error by mu / (mu + s_i). When s_i << mu that factor is ~1: the answer moves along the
unresolved direction as if the row were absent, and the step leaves the row by the full motion. The
walk then reads every later verdict (dependency test, exchange, the dead end, the certificate) at a
point off its own face. Nothing corrected it: the existing ROW-DRIFT CHECK fires only on order-one
drift relative to a row scale that itself grows with the (runaway) answer, and the CONVERGED
REFINEMENT, armed only at a release re-admission, is the same stationary iteration.
- ALLINITC sqp-qn m22 (n = 4; the minimal fixture). Row -5.75e-6 x0 + 2 x1 = 0 with x1 pinned at
  0 and x3 fixed: the face holds x0 = 1.4e-6. s = (5.75e-6)^2 / 47 = 7e-13 << mu. Pass 1's answer
  moved x0 by 1.3e4 (|p|), clipped at alpha = 3.8e-5 by x2's trust-region bound, leaving the row
  8.9e-8 off; pass 2's answer walked x0 to its trust-region bound -0.5 (2.87e-6 off the row).
  There x0's bound blocked, screen-dependent (exactly so: e0 lies in span{row, e1}), and was
  EXCHANGED for x1's pin; on the new face {row, x0 = -0.5} the row demands x1 = -1.4e-6 < 0, the
  next blocker x1 >= 0 is exactly dependent (rho 2.9e-9) with no admissible member and no
  pass-over, and the dead end (walk_engine.cpp 3047) ended the solve. The dependency verdicts and
  the exchange were CORRECT for the point they were read at; the point was wrong. The hypothesis
  of the walk-diag brief -- a false dependency verdict at rho ~ 1e-6 -- is refuted by the trace.
- MSS2 sqp-qn m5 (704 equality rows, sigma_min 8e-5, ||H|| 3.3e5: s ~ 2e-14): the first answer
  landed 2.44e-5 off the rows (162x the contract tolerance), and the second pass, at zero motion,
  the row-half refusal (1694) ended the solve. Equality rows only: no dependency decision at all.
- SPANHYD sqp-qn m0 (H = 8.6e7 I, lambda ~ 2e7): every one of its 42 passes' answers landed 0.8
  off the rows (ratio 1e5); the iterate drifted to 0.28 off.
- SPANHYD default m0 / m1 / rung 6 / m5 and STEENBRB sqp-qn m60: the same signature (478 / 780 /
  126 / 68 / 4 passes landing off; lambda ~ 1e8 on SPANHYD).

**Dual regularization makes the KKT solve return steps that violate the equality rows -- yes,
measured on every fixture above -- and the walk did not correct for it.** The proximal centring
(M7 W2 E4) centres the PRIMAL delta; the dual mu was backed out by one stationary step only.

**Root cause 2 -- the implied pass-over's leak allowance.** The implied blocker (QC-8) is passed
over within `implied_leak_allowance` = max(feas_tol * scale, sum_k |v_k| footprint_k), the members'
footprints weighted by the dependency coefficients |v_k|. Nothing capped the sum. YORKNET default m8:
allowances of 0.76 and 0.84 passed bounds over to a box violation of 3.3e-2, then 7.1e-2, then 0.1;
the classification read the bound as structurally violated and the certificate bound refusal (2037)
ended the solve -- the exit was fixed in advance by the pass-over. The underlying leak there is root
cause 1 again (the implied blocker's computed rate is the members' footprint), on a face the guard
cannot re-solve (root cause 3).

**Root cause 3 (not fixed here) -- a numerically rank-deficient working set.** YORKNET default m7 /
m8 carry, at their final points, 20 and 26 dependent active members (smallest singular value of the
active rows ~1e-18). On such a face the proximal system does not determine the step, no re-solve
meets the rows (the guard's re-solves miss there and are declined), and the iterate stays off the
rows (m7: 2.3e-4 at the end). That is the independent working set failing to stay independent, the
degenerate/rank-deficient class the brief parks with MSS1 m6 / m8, MESH and SPANHYD m0 / m5.

Exits: the dead end (3047), the zero-motion exhaustion (1842), the certificate bound refusal (2037)
and the row-half refusal (1694) were each the SYMPTOM of root cause 1 (and on YORKNET m8, 2) at the
fixtures measured; none of them is wrong for the point it was read at. One root cause, read at four
exits, plus the uncapped allowance as an amplifier.

## 2. The invariant

The MANDATORY rows are: every equality row; every inequality row the iterate meets; every bound of
the box the walk solves in (the trust-region window included). A pass may not LEAVE one: end with
it violated by more than its tolerance AND grown by more than that tolerance (a walk that starts off
its rows -- the SQP's linearized equalities at d = 0 -- approaches them; that is not a leak).
Tolerances, both read at the larger of the two iterates' magnitudes:
- `row_leaks` (the contract): each row's `row_tolerance(row_scale, lambda)` = max(feas_tol *
  row_scale, min(dual_mu |lambda|, 1e-6 row_scale)), row_scale = max(1, |b|, ||a||_1 ||x||_inf) --
  exactly what the walk's own classification reads as met; a bound's feas_tol * max(1, |bound|,
  ||x||_inf). The footprint term is the walk's documented allowance for dual_mu's residual
  (`row_tolerance`, `kInfeasibilityAbsorbTol`).
- `row_leaks_abs` (the brief's unit): feas_tol itself, absolute and unscaled, floored only by the
  row's rounding bound (nnz(a) + 1) eps (|b| + ||a||_1 ||x||_inf), below which a computed residual
  says nothing.
Read at every pass top and at the exit, on both walks (the option-off walk counts too; nothing
reads the counters). Cost: one Ae x and one Ai x product and O(n + me + mi) comparisons per pass --
the same order as `refresh_shifts`' own Ai x per pass; measured in section 7.
Debug assert: a GUARDED ordinary step (its landing verified on the rows, no pass-over, no ride)
leaves no row beyond the footprint's cap. Proof: its iterate is (1 - alpha) x + alpha x_land with
alpha in [0, 1], each row residual is affine, so |r_j(x+)| <= max(|r_j(x)|, |r_j(x_land)|) <=
max(|r_j(x)|, row_tolerance(scale, inf)); the ratio test keeps every non-working row and free
bound; the blocking bound is snapped onto its bound.

**A departure from the brief's unit, and why.** The brief rules "within feas_tol (absolute,
unscaled)". The walk's contract (its classification of kOptimal, `row_tolerance`) is scaled and
carries the dual_mu footprint by design (M7 W2: "an invariant stated any tighter fires on the
accuracy the regularized walk legitimately holds", ACOPR57 at 6.1e-7). Both are counted; the guard
TRIGGERS on the contract tolerance. Two measurements decided it: (i) an absolute pass-over
allowance (every pass-over at max(feas_tol, rounding)) turned STEENBRB sqp-qn m60, which the guard
alone solves to the oracle, into a dead end (its degenerate vertex is crossed by implied pass-overs
whose allowances sit between 1.7e-7 and 1.6e-5); (ii) the guard at the contract tolerance already
puts every fixed fixture on its rows at 1e-13 or better (section 6). The settler may rule otherwise;
the `row_leaks_abs` distribution (section 7) is the evidence for that ruling.

## 3. The fix

**(A) THE ROW GUARD, at the source of root cause 1.** After the pass's EQP answer is final (after
the refusal ladder, the independence detector and the start repair, just before pricing), on the
independent walk with dual_mu > 0 and a kOk regularized inertia: if the answer's landing point is
off its working rows or pins beyond the contract tolerance (`landing_row_ratio` > 1, read at the
ITERATE's row scale, never the answer's), the face is re-solved on a local eliminated factor with
`EqpRefinement::kRowGuard`: after the mandatory mu-free step, restarted GMRES (3 cycles x 30) on the
proximal system K0 d = r (mu backed out, delta kept), right-preconditioned by the regularized factor
and left-scaled by K's row equilibration. The re-solve is taken when finite, unrefused, of kOk
inertia and landing on the rows; otherwise the pass keeps its own answer and that working set is not
re-solved again until it changes. One factorization per re-solve (in `factorizations`). Why kOk
suffices for the mu-free system: kOk of K_mu means H + delta I + A'A / mu is positive definite on the
free block; restricted to null(A_W) that is Z'(H + delta I)Z, so the proximal face has a unique
minimiser and K0 is nonsingular -- the re-solve computes the same model's step, accurately.
Why Krylov and not more stationary steps or mu = 0: measured on the 18 dumps (section 6):
- mu = 0 on a local factor: Pardiso's static pivoting perturbs every zero-diagonal constraint
  pivot (inertia kSuspect on every re-solve) -- an implicit regularization of the same size --
  and MSS2 stays 2.4e-5 off (ratio 5.5e5);
- unscaled GMRES (30 iterations, one cycle): ALLINITC, MSS2 (to 5e-7), SPANHYD default x3 and
  STEENBRB fixed; SPANHYD sqp-qn not (its 8.6e7 Hessian rows dominate the 2-norm: ratio 1.2);
- scaled, restarted GMRES (the landed form): all of the above plus SPANHYD sqp-qn; MSS2 to 5e-9.
Counters: `row_guard_solves`, `row_guard_adoptions`, `row_guard_krylov_iters`.

**(B) The implied pass-over's allowance capped at the blocker's structural band (root cause 2).**
`min(implied_leak_allowance, kInfeasibilityMarginFactor * row_tolerance(scale, +inf))`: a pass-over
may never leave a violation the classification reads as structural. The brief's "admissible only
within feas_tol (absolute)" was measured both ways and not taken: absolute on N2 and the implied
allowance, and the implied allowance at N2's feas_tol * scale, each cost STEENBRB sqp-qn m60 (solved
-> dead end) and gained nothing the cap does not (YORKNET m8 still ends at the dead end, on its rows).
The N2 rule (feas_tol * row_scale), the dependency test (kDepTol), the exchange and the certificates
are unchanged: no measured leak came from them once the landing point is right.

**(C) "Re-establish the rows before classifying at a dead end."** Subsumed: the guard runs on every
pass, the dead-end pass included, before its add site; a dead end reached off the rows is reached
on a face the guard could not bring onto them (root cause 3), where a re-solve has just missed.

Default path, no option: a correctness defect. The option-off walk (independent_working_set =
false, the declared control arm) is untouched apart from counting the invariant.

## 4. Termination and certificates

The termination model (`proofs/lean/QpdProofs/Termination.lean`) is unchanged and needs no re-proof.
The guard adds no pass, no `continue`, no release, no admit and no memory clear: a pass still makes
one step from one EQP answer, and the answer is the SAME face's proximal minimiser computed more
accurately. Every constructor's precondition and effect is untouched; `h_descent` -- R's
exact-arithmetic descent idealization, the one UNBACKED premise -- is approached, not weakened: the
computed step is closer to the exact one, and the measured violation of the idealization (a step
that leaves the face and ascends relative to it) is what the guard removes. Its cost per pass is
bounded (one factorization, at most 90 Krylov iterations), and the missed-set memory keeps a face
from being re-solved twice. The allowance cap (B) only moves a decision between existing branches of
the add site (pass-over / the set-aside exchange / the unlock / the end), each an existing
constructor (QC-8 R3); no budget changes. Certificates: none issued differently. The Farkas
certificate (N1) is tried before any pass-over and does not read the allowance; the kOptimal
classification, the terminal polish and the refusals read the same tolerances as before; a
guard-adopted answer is an eliminated answer (`refine_steps` 0), so the verdict-site refinement's
provenance witness still holds.

## 5. Prior art

Surveyed (sources read 2026-12-04; source read where open, nothing copied; SNOPT/SQOPT documentation
only): qpOASES (coin-or/qpOASES; Ferreau et al. 2014), DAQP (Arnstrom, Bemporad & Axehill, IEEE TAC
67(8) 2022), the HiGHS QP solver (qpsolver/QUASS), GALAHAD QPA (Gould & Toint, Appl. Numer. Math. 43,
2002), Gill & Wong (Math. Prog. Comp. 7, 2015) with SQIC/SQOPT, QPBLUR (Maes & Saunders, ISMP 2012
slides), Goldfarb & Idnani (Math. Prog. 27, 1983) with eiquadprog.

| question | practice found | hven |
|---|---|---|
| dependency test, units | relative / normalized: DAQP (pivot 3.7e-11 on normalized rows, rho ~ 6e-6), Gill-Wong (5e-9 relative to the step component), QPA (cosine eps^0.4); absolute: eiquadprog (eps on z'z), HiGHS (1e-12 on |d|); qpOASES default unit-inconsistent (O(||a||) against eps ||a||^2) | relative rho <= 1e-6 (unchanged): within the DAQP / QPA range |
| dependent blocker | exchange via a multiplier ratio test (qpOASES `addConstraint_ensureLI`, DAQP, Goldfarb-Idnani); Gill-Wong exchanges with the nonbinding constraint; HiGHS refuses and aborts; QPA never adds one (it is passed over: a < eps^0.4 cosine is not a blocker) | exchange (Gill-Wong 3.4(b)), else certificate, else pass-over, else end (unchanged) |
| keeping x on working rows | exact factorizations (null-space or unregularized KKT) plus periodic refactorization (HiGHS every 1000 updates; SQIC on Schur size / condition) and 1 refinement step on the full KKT residual (qpOASES, SQIC, DAQP); SQOPT/SQIC: a residual check every 60 iterations then refactor and recompute basics, and EXPAND's reset onto exact bounds; qpOASES moves the DATA to the iterate (drift correction, ramping); DAQP recomputes x from lambda every iteration | the guard (A) removes the regularization's leak at each pass; the invariant counts what remains |
| regularized KKT leaking off rows | qpOASES, DAQP, HiGHS: primal regularization only (proximal outer loops in qpOASES/DAQP), no dual mu; QPBLUR (primal delta and dual mu): an outer augmented-Lagrangian / proximal-method-of-multipliers loop updates the dual centre | dual mu kept (it carries the walk's degenerate-face behaviour); its leak removed per pass by Krylov refinement |
| Krylov correction with a regularized/inexact factor as preconditioner | none of the surveyed QP solvers; established in linear algebra: Arioli & Duff, ETNA 33 (2009), FGMRES preconditioned by an inexact factorization recovers backward stability | (A): GMRES on the proximal system preconditioned by the regularized factor |
| capping a skipped (passed-over) constraint | no explicit cap anywhere; the analogue is EXPAND (SQOPT/SQIC), whose working feasibility tolerance is capped at delta and periodically reset; QPA bounds skipping only through its l1 merit | (B): the implied allowance capped at the structural band |

**Follows / departs, and why.**
- Dependency test and exchange: FOLLOWS common practice (relative test; multiplier exchange). No
  change: the trace shows correct verdicts at the points they were read.
- Removing the regularization's leak: DEPARTS. The simpler established practices were considered:
  (1) no dual regularization at all (qpOASES, DAQP, HiGHS) -- not sufficient here: the walk's
  dependent and degenerate faces rely on mu (M7 E2/E4, QC-8), and a mu = 0 local factorization on
  this backend is statically perturbed by the same amount (measured: MSS2 unfixed); (2) QPBLUR's
  outer proximal-method-of-multipliers loop -- the existing CONVERGED REFINEMENT is that iteration
  per solve, and it contracts by mu / (mu + s_i) ~ 0.99993 on ALLINITC's row, so it cannot close a
  direction with s_i << mu in any affordable number of steps; (3) a periodic residual check plus
  refactor (SQOPT) -- refactoring the same regularized system reproduces the same leak. Krylov
  refinement removes one isolated small eigenvalue per iteration (ALLINITC: 5 iterations; MSS2:
  180 over two re-solves) on the factor already held, so it is what fixes the defect at its source.
  Better than the stationary iteration measurably: the converged refinement's target, reached.
- Capping the pass-over allowance: FOLLOWS the EXPAND principle (a bounded working tolerance) at the
  walk's own structural band, not at feas_tol: the absolute cap was measured to cost STEENBRB.
- Drift correction / periodic reset (qpOASES, SQOPT EXPAND): NOT adopted. With (A) the walk's
  steps land on their rows, and the measured remaining leaks are pass-overs within the band and
  rank-deficient faces (section 7), which a reset does not repair; a reset that moves x onto its
  rows would itself need the face to be consistent and well-determined.

## 6. Evidence: the 18 dumps, before and after (WORK IN PROGRESS -- see section 8)

Standalone replays at the guard's current form (trigger LandingTol::kKeep, qualifier, reach rule,
implied-allowance cap), `/home/ghecht/hvb-data/tmp/walk-rows/trace-wrk` against
`trace-base` (m8 1e8034590 + the walk-diag exit-line patch):

| dump | before | after | oracle |
|---|---|---|---|
| ALLINITC sqp-qn m22 | numerical_error (3047), eq 2.9e-6 | optimal, eq 4.9e-15, f 4.00868e-5 | 4.01131e-5 |
| MSS2 sqp-qn m5 | numerical_error (1694), eq 2.4e-5 | optimal, eq 5.1e-9, f 868.2528 | 868.2534 |
| SPANHYD sqp-qn m0 | numerical_error (3047), eq 0.28 | optimal, eq 8.7e-17, f -4.835077e7 | -4.835077e7 |
| STEENBRB sqp-qn m60 | numerical_error (2037), eq 6e-7, box 8e-8 | optimal, eq 1e-16, f -8.454839e5 | -8.454839e5 |
| SPANHYD default m0 | iter_limit, eq 6.3e-4 | optimal, eq 1.3e-14, f -4.025640e8 | -4.025640e8 |
| SPANHYD default m1 | iter_limit, eq 6.5e-4 | optimal, eq 2.6e-9, f -3.950973e8 | -3.950973e8 |
| SPANHYD default m2 rung 6 | numerical_error (3047), eq 4.5e-3 | optimal, eq 2.4e-15, f -3.704043e8 | -3.704043e8 |
| YORKNET default m7 | numerical_error (3047), eq 7.4e-3 | numerical_error, eq 8.9e-3 | -87.236 |
| YORKNET default m8 | numerical_error (2037), box 0.10 | numerical_error, eq 8.5e-6, box 8.5e-6 | -272.71 |
| SPANHYD default m5, MSS1 m6/m7/m7r0/m8, MESH x4 (out of scope) | numerical_error | unchanged (MESH m7: same exit, rows 4e-11) | -- |

## 7. Evidence so far: ctest and the TRAIN co-run sweep (WORK IN PROGRESS)

ctest Release (r3, current form): 4448 run, 36 failed. Every one was read; none is an
infeasible-QP certificate lost at the shipped dual_mu. They are characterization tests of the
mechanisms the regularization footprint used to reach (stagnation reading, release re-admission,
standstill retreat, implied pass-over, terminal mu refine, polish, unlock, QPD repair loops) whose
fixtures now take the guarded step and never reach the mechanism, and route pins (factorization,
minor and major counts) on the HS battery / sweeps, warm-start battery, SSN-mode and scale smoke
tests. Status-level changes among them: four improvements (QpCertificateSign Britgas, Dallasm, Mss2
now kOptimal; QpE4ProximalEqp STEENBRB restoration qp2 kOptimal), two losses on unsolved fixtures
(HS15 warm sweep's knife-edge rescue at p = 1 no longer happens -- the test calls that rescue a
rounding matter; YORKNET qp26 from pass 42 ends at the minor cap instead of kNumericalError, a
pre-existing period-4 cycle reached by a different trajectory). None of these has been rewritten
yet.

TRAIN co-run sweep (ainf-fix-v3b procedure, 547 cells, 4 labels, one lane, MKL_NUM_THREADS = 1):
base = origin/m8 1e8034590 (`sweep/sweep-base`), branch = the current form (`sweep/sweep-wrk`).
330 cells identical on every shared column (timing aside); 66 status/iteration movers; 144
other-column-only movers. Solved -> unsolved: sqp-ipm BRITGAS, sqp-qn SAWPATH; sqp-ssn STEENBRD now
throws the pre-existing SSN start-price exception (sqp-ssn STEENBRG, which threw at base, now
solves). Unsolved -> solved: sqp-qn ACOPR57, MSS1 (acceptable), SPANHYD; sqp-ssn CRESC100. Deadline:
sqp-ipm MSS2 (base 525 s) and sqp-qn YORKNET (base 115 s) reach the 600 s budget on the branch.
The BRITGAS sqp-ipm walk dumps, replayed base vs branch: 72 identical outcomes, and TWO QPs the base
walk solves that the branch walk does not (major 20 elastic rung 0, major 38 main;
`celldiag/sqp-ipm/BRITGAS/dumps/qp_p2163082_s1_00025_d0_m20_rung0.txt`, `..._00040_d0_m38_main.txt`)
-- per-QP regressions of the guard, undiagnosed.
An earlier form (trigger at feas_tol absolute on every row) was swept too (`sweep/sweep-wrabs`):
0 solved -> unsolved, the same 4 gains, but 85 691 re-solves (30 200 adopted) and its ctest broke
the warm-start hot-reuse contract (a re-solve is a factorization on a reused K0).

## 8. Status: STOPPED for a ruling (not done)

See the hand-back. The guard fixes 7 of the 11 in-scope leak dumps and gains 4 TRAIN cells, but it
loses 2 solved TRAIN cells (with 2 per-QP regressions identified and not yet diagnosed), pushes 2
cells past their deadline, and moves 36 characterization tests. m8 has since landed the terminal
certificate-gate refactor (b1b986122), which this branch has not merged.

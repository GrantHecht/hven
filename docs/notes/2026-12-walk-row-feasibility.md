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

The first form of this branch (WIP 9c1e52ae6: a per-pass "row guard" that re-solved an off-face
answer on a NEW local factorization with restarted GMRES) was not accepted: 85 691 re-solves across
210 of 540 TRAIN cells said the step was inaccurate AT SOURCE, and a factorization per pass treated
the symptom. The landed form fixes the source first and corrects what remains on the factorization
already held.

**(A) THE SCALE-AWARE DUAL REGULARIZATION, at the source of root cause 1** (`kkt_assembly.h`).
The dual regularization is per constraint row, not one -mu I:

    mu_i = mu * clamp(s_i / kappa, phi, 1)  if 0 < s_i < kappa,   else mu,
    s_i  = sum_j a_ij^2 / max(|H_jj|, delta)   over the row's free columns,
    kappa = 1 (kDualMuRowScale),  phi = 1e-8 (kDualMuRowFloor).

Derivation. Eliminating the free block from K = [H + delta I, A'; A, -M] (M = diag(mu_i)) gives the
Schur system (S + M) lambda = r with S = A (H + delta I)^-1 A'. Along a row whose diagonal s_i
dominates its coupling, the regularized multiplier is s_i / (s_i + mu_i) of the exact one, the row
lands mu_i |lambda_i| off, and the mandatory mu-free step leaves (mu_i / (s_i + mu_i))^2 of the
error. With mu_i = mu every row whose own scale s_i is below mu -- small coefficients on the face
(ALLINITC: s = 7e-13) or large curvature (SPANHYD sqp-qn: H = 8.6e7 I, s ~ 1e-8) -- is treated as
absent. Scaling row i of A by 1/sqrt(s_i) (row equilibration of the constraint block, so every
equilibrated row has Schur diagonal 1) and regularizing the equilibrated system with one mu is
EXACTLY mu_i = mu s_i on the original rows: every row is resolved to the same relative accuracy mu
that a unit-scaled row already had. s_i is the Jacobi estimate of a_i (H + delta I)^-1 a_i' (exact
for a diagonal H; computed in O(nnz) per assembly, no solve). The clamp at 1 makes the change
one-sided: mu_i <= mu keeps every tolerance the walk derives from dual_mu (row_tolerance's
footprint, kInfeasibilityAbsorbTol, the pass-over allowances) an upper bound on the footprint
mu_i |lambda_i| it absorbs, and every row at or above the reference scale keeps its K entry
bit-for-bit (max(|H_jj|, delta), not |H_jj| + delta, so a unit row on a unit Hessian is exactly at
the reference). The floor phi keeps a row whose estimate is tiny for a reason the estimate cannot
see from losing more than 8 decades of regularization; a row with no free column (s_i = 0, fully
determined by its pins) keeps mu, the stabilization it needs. The same rule gives the border
diagonals on the Schur path (a pin border's row is e_j: s = 1 / max(|H_jj|, delta); a row border's
over all columns), and the SQP predictor's borders use it too. Every consumer that backs the dual
regularization out (the refinement residuals of both paths, the verdict-site refinement, the
polish) reads it off K's constraint-block diagonal (`constraint_regularization`), so it is stated
once. kappa was chosen by measurement (section 6): 1 -- the reference scale itself -- fixed every
in-scope dump with zero guard triggers; 1e-2 and 1e-4 left MSS2 "optimal" 2.5e-7 / 2.7e-6 off its
rows at the wrong objective, and 1e2 lost SPANHYD m1 / m5.

What (A) cannot express is near-dependence BETWEEN rows: on the Schur path the pins are separate
rows, so ALLINITC's face {row, pin x1} has a small singular value no per-row scale sees. That
remainder is (B)'s.

**(B) THE ROW GUARD, on the factorization already held.** After the pass's EQP answer is final
(after the refusal ladder, the independence detector and the start repair, just before pricing), on
the independent walk with dual_mu > 0 and a kOk regularized inertia: if the answer's landing point
is off its working rows or pins (`landing_row_ratio`, LandingTol::kKeep: a row the iterate already
meets at feas_tol absolute must land within feas_tol absolute; a row being reached, within its
contract tolerance), the pass's OWN solve is re-run on the factorization it already holds -- the
eliminated path's `kkt` when this pass factorized the face there (EliminatedFace::holds), else the
live Schur stack -- with `EqpRefinement::kRowGuard`: after the mandatory mu-free step, restarted
GMRES on the proximal system K0 d = r (mu backed out, delta kept), right-preconditioned by the
regularized factor and left-scaled by K's row equilibration. NO FACTORIZATION: `solve_eqp(...,
factor_held = true)` skips the factorize and the platform retake; `solve_bordered_eqp` never
factorizes. The re-solve is taken when finite, unrefused, certified, landing within the rows'
contract and strictly closer (kKeep) than the pass's own answer.
Bounded, declared cost per trigger: at most kRowGuardKrylovCycles (2) x kRowGuardKrylovIters (30)
GMRES iterations, each one solve through the held factor and one mat-vec; a cycle whose residual
estimate has not fallen below 0.1 of its start after 10 iterations ends (kRowGuardKrylovStall*: the
operator has no small isolated cluster to remove -- a numerically rank-deficient face); and after
kRowGuardMissBudget (8) re-solves that did not land, the guard stands aside for the rest of the QP
solve. A face whose re-solve missed is not re-solved again until the working set changes.
Why Krylov and not more stationary steps or mu = 0: measured on the 18 dumps in the first form and
unchanged here -- mu = 0 is statically pivot-perturbed by Pardiso (kSuspect inertia), and the
stationary refinement contracts an unresolved direction by mu / (mu + s_i) ~ 1 per step.
Counters (unchanged names): `row_guard_solves` (re-solves run), `row_guard_adoptions`,
`row_guard_krylov_iters`.

**(C) The implied pass-over's allowance capped at the blocker's structural band (root cause 2).**
`min(implied_leak_allowance, kInfeasibilityMarginFactor * row_tolerance(scale, +inf))`: a pass-over
may never leave a violation the classification reads as structural. Measured both ways under (A) +
(B) on the 20 replayed QPs and on the four TRAIN cells that move: the cap changes no outcome there
(YORKNET m8 differs in its final point only); it is kept because it makes a certain failed exit
impossible rather than because a cell needs it. Under the uniform mu it did cost one QP (BRITGAS
sqp-ipm major 20 rung 0: dead end 3143 with the cap, kOptimal without); under (A) that QP ends at the
same dead end with and without the cap (section 6, where it is diagnosed).

(D) "Re-establish the rows before classifying at a dead end" is subsumed by (B), which runs on every
pass, the dead-end pass included.

Default path, no option: a correctness defect. The option-off walk (independent_working_set =
false, the declared control arm) gets (A) -- it is the system both walks assemble -- and not (B).

## 4. Termination and certificates

The termination model (`proofs/lean/QpdProofs/Termination.lean`) still covers the walk, unchanged,
and needs no re-proof. Its states and constructors abstract a PASS (one EQP answer, one step, the
add site's branches, the memory clears and the budgets); the EQP answer enters only through
`h_descent` -- R's exact-arithmetic descent idealization, the one UNBACKED premise. Neither change
adds a pass, a `continue`, a release, an admit or a memory clear:
- (A) changes the numbers of the system every pass solves, not what a pass does with its answer.
  The answer is still the face's proximal minimiser of a regularized KKT system (now with a
  diagonal M <= mu I instead of mu I), so every constructor's precondition and effect is untouched;
  `h_descent` is APPROACHED, not weakened -- the regularized answer is closer to the exact one, and
  the measured violation of the idealization (a step that leaves the face and ascends relative to
  it) is what (A) removes at source.
- (B) re-runs the same pass's solve on the same factor and either replaces the answer with a more
  accurate one of the SAME face or keeps the pass's own; its cost per pass is bounded (2 x 30
  Krylov iterations) and per solve its misses are bounded (kRowGuardMissBudget), so it cannot turn
  a terminating run into a non-terminating one or move the minor cap.
- (C) only moves a decision between existing branches of the add site (pass-over / the set-aside
  exchange / the unlock / the end), each an existing constructor (QC-8 R3); no budget changes.
Certificates: none issued differently. The Farkas certificate (N1) is tried before any pass-over and
does not read the allowance; the kOptimal classification, the terminal polish and the refusals read
the same tolerances as before, which remain upper bounds on the footprint because mu_i <= mu; a
guard-adopted answer reports `refine_steps` 0 on the eliminated path, so the verdict-site
refinement's provenance witness still holds.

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
| keeping x on working rows | exact factorizations (null-space or unregularized KKT) plus periodic refactorization (HiGHS every 1000 updates; SQIC on Schur size / condition) and 1 refinement step on the full KKT residual (qpOASES, SQIC, DAQP); SQOPT/SQIC: a residual check every 60 iterations then refactor and recompute basics, and EXPAND's reset onto exact bounds; qpOASES moves the DATA to the iterate (drift correction, ramping); DAQP recomputes x from lambda every iteration | (3A) removes the leak at source, (3B) what remains per pass; the invariant counts what is left |
| regularized KKT leaking off rows | qpOASES, DAQP, HiGHS: primal regularization only (proximal outer loops in qpOASES/DAQP), no dual mu; QPBLUR (primal delta and dual mu): an outer augmented-Lagrangian / proximal-method-of-multipliers loop updates the dual centre | dual mu kept (it carries the walk's degenerate-face behaviour), scaled per row (3A); the remainder removed by Krylov refinement on the held factor (3B) |
| Krylov correction with a regularized/inexact factor as preconditioner | none of the surveyed QP solvers; established in linear algebra: Arioli & Duff, ETNA 33 (2009), FGMRES preconditioned by an inexact factorization recovers backward stability | (3B): GMRES on the proximal system preconditioned by the factor the pass already holds |
| capping a skipped (passed-over) constraint | no explicit cap anywhere; the analogue is EXPAND (SQOPT/SQIC), whose working feasibility tolerance is capped at delta and periodically reset; QPA bounds skipping only through its l1 merit | (3C): the implied allowance capped at the structural band |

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

**Regularized KKT systems: how the dual regularization is scaled** (surveyed 2026-12-05; papers,
documentation and permissive source read, nothing copied; SNOPT/SQOPT documentation only).

| solver / reference | dual (constraint-block) regularization | relation to row scale |
|---|---|---|
| IPOPT (Wachter & Biegler 2006 section 3.1; `IpPDPerturbationHandler.cpp`, EPL) | one scalar delta_c = 1e-8 mu^(1/4), applied ONLY when the Jacobian is detected degenerate or the matrix singular; 0 otherwise | uniform, but on a problem already row-scaled by the gradient-based NLP scaling (each constraint scaled so its gradient's inf-norm is at most 100) |
| OSQP (Stellato et al., Math. Prog. Comp. 12, 2020; `auxil.c` `set_rho_vec`, Apache-2.0) | the constraint block is -diag(rho)^-1, PER ROW: equality rows 1e3 rho, inequality rows rho, free rows rho_min | per-row by row TYPE, on Ruiz-equilibrated data |
| Clarabel (settings docs, Apache-2.0) | static eps = 1e-8 plus eps(T)^2 * max abs diagonal, dynamic regularization of tiny pivots; iterative refinement (to 1e-12, 10 steps) against the unregularized system | uniform after Ruiz equilibration of the data (factors clamped to [1e-4, 1e4]) |
| Altman & Gondzio (Optim. Methods Softw. 11-12, 1999) | PER PIVOT: primal and dual regularization entries chosen dynamically during the factorization, only where a pivot is too small | per row, by the pivot actually met |
| Saunders & Tomlin (1996), Friedlander & Orban (Math. Prog. Comp. 4, 2012), QPBLUR (Maes & Saunders) | uniform delta, mu (rho, delta); the regularization is removed by an outer proximal / augmented-Lagrangian loop | uniform; stability of the quasi-definite factorization is argued for well-scaled data (||A|| ~ 1), scaling being a precondition |
| GALAHAD SBLS (documentation) | the constraint block is a user-supplied matrix C, any symmetric (so any per-row diagonal) | left to the caller |
| qpOASES, DAQP, HiGHS QP | no dual regularization (primal / proximal only) | -- |

**Follows / departs.** Every surveyed method that keeps a UNIFORM dual regularization pairs it with
row equilibration of the data first (IPOPT's gradient scaling, OSQP's and Clarabel's Ruiz), so the
scalar is uniform in units where the rows are comparable; OSQP and Altman-Gondzio go further and
choose the regularization per row. The walk had a uniform mu on UNSCALED rows, with no
equilibration in front of it -- the combination none of them uses. hven's form (kkt_assembly.h,
THE SCALE-AWARE DUAL REGULARIZATION) FOLLOWS the equilibrate-then-regularize principle but applies
it inside the KKT assembly rather than to the problem data: equilibrating constraint row i by
1/sqrt(s_i) and regularizing with one mu is exactly mu_i = mu s_i on the unscaled row, with no
change to the problem the walk reports on (its tolerances, multipliers and certificates stay in
the caller's units). It DEPARTS in two deliberate ways: (1) the scale is the row's own
Schur-complement scale a_i (H + delta)^-1 a_i' (Jacobi estimate), not its norm, because the
swamping is relative to the curvature (SPANHYD: H = 8.6e7 I with unit rows); (2) it only ever
LOWERS mu (mu_i <= mu), so every tolerance the walk derives from dual_mu remains an upper bound on
the footprint it absorbs, and rows already at the reference scale are bit-identical to before.
The remainder (near-dependence between rows, which no per-row scale can express) is corrected by
Krylov refinement on the factorization already held, the Clarabel / IPOPT refinement principle
taken to GMRES (Arioli & Duff, ETNA 33, 2009: FGMRES preconditioned by an inexact factorization).

## 6. Evidence: the 18 dumps and the two BRITGAS QPs, before and after

Standalone replays (`qp_replay`, production build, base arm only, MKL_NUM_THREADS = 1),
`/home/ghecht/hvb-data/tmp/walk-rows/spike/` (tables `tab-*.txt`, script `scripts/spiketab.py`).
"before" = this branch with the uniform mu and no guard (`HVEN_SPIKE_KAPPA=0 HVEN_SPIKE_NOGUARD=1`,
the m8 walk plus the invariant's counting and the pass-over cap); "(A)" = the scale-aware mu alone;
"(A)+(B)" = the form under ruling (6677dbcc0). trig = guard re-solves (the meter; in the arms without
the guard, the off-face landings counted, at most kRowGuardMissBudget per solve).

| dump | before | (A) alone | (A)+(B) | oracle |
|---|---|---|---|---|
| ALLINITC sqp-qn m22 | numerical_error, eq 2.9e-6 | optimal, eq 1.2e-21, f 4.011058e-5, trig 0 | same | 4.011308e-5 |
| MSS2 sqp-qn m5 | numerical_error, eq 2.4e-5 | optimal, eq 1.1e-10, f 868.2533, trig 0 | same | 868.2534 |
| SPANHYD sqp-qn m0 | numerical_error, eq 0.28 | optimal, eq 3.2e-17, trig 0 | same | -4.835077e7 |
| STEENBRB sqp-qn m60 | numerical_error, eq 6e-7, box 8e-8 | optimal, eq 1.4e-16, trig 0 | same | -8.454839e5 |
| SPANHYD default m0 | iter_limit, eq 6.3e-4 | optimal, eq 9.2e-10 | optimal, eq 4.2e-16, 20 adopted | -4.025640e8 |
| SPANHYD default m1 | iter_limit, eq 6.5e-4 | numerical_error, eq 4.5e-5 | optimal, eq 5.2e-8, 14/15 adopted | -3.950973e8 |
| SPANHYD default m2 rung 6 | numerical_error, eq 4.5e-3 | iter_limit, eq 4.5e-4 | optimal, eq 3.3e-16, 12 adopted | -3.704043e8 |
| SPANHYD default m5 (out of scope) | numerical_error | optimal | optimal, 8 adopted | -7.802895e7 |
| MESH csl1 m11 / m13 (out of scope) | numerical_error x2 | optimal x2 | optimal x2 | -1.258148e4 / -0.83981 (m13: f -0.81915, see below) |
| MESH default m7 / m8, MSS1 m6 / m7 / m7r0 / m8 (out of scope) | numerical_error | numerical_error / iter_limit (MSS1 m7r0 at the minor cap) | same as (A) | -- |
| YORKNET default m7 (rank-deficient) | numerical_error, eq 8.9e-3 | iter_limit, eq 1.3e-2 | same | -87.236 |
| YORKNET default m8 (rank-deficient) | numerical_error, box 8.5e-6 | iter_limit (2560 minors), eq 1e-6 | same | -272.71 |
| BRITGAS sqp-ipm m20 rung 0 | numerical_error (dead end 3143), eq 0.19 | numerical_error (dead end 3143), eq 6.6e-11, box 4.9e-7 | same | base m8: optimal (589 minors) |
| BRITGAS sqp-ipm m38 | optimal | optimal | optimal | base m8: optimal |

Totals over the 20: optimal 1 / 9 / 11; guard triggers 84 / 67 / 96 (the first form, with a new
factorization per trigger: 754, 2 010 before it); row_leaks 696 / 163 / 104.
BRITGAS m20 rung 0: the base m8 walk solves it; the uniform-mu branch walk WITH the pass-over cap
(C) ends at the dependent-blocker dead end (the cap's doing: without the cap the same walk is
optimal); under (A) the walk is ON its rows (eq 6.6e-11) and ends at the same dead end 4.9e-7 outside
a bound after 537 minors, with and without the cap and with and without the guard. Its cell (sqp-ipm
BRITGAS) solves in the TRAIN sweep under (A)+(B) (the m20 QP is a replay outside its in-cell state).
UNRESOLVED: why (A)'s walk reaches that dead end -- not diagnosed further (ruling point).
BRITGAS m38: the first form's per-QP regression (optimal -> numerical_error) was the local
re-factorization's doing; it is optimal under every arm of the landed form.
MESH csl1 m13: "optimal" at f = -0.81915 against IPOPT's -0.83981 on the same effective QP: a
different KKT point of a nonconvex QP (both report kOptimal; not investigated).

## 7. Evidence: TRAIN co-run sweep vs m8 0df64eaf3

Procedure: ainf-fix-v3b (547 cells = 141 TRAIN problems x {default, sqp-qn, sqp-ssn, sqp-ipm} minus
the 17 deadline-truncated ones; one box-lane lane, one process pinned per physical core,
MKL_NUM_THREADS = 1, 300 majors, 600 s per cell; counters and statuses only, wall-clock
informational). base = origin/m8 0df64eaf3 (`sweep/sweep-m8base`; against the old base 1e8034590:
0 status/iteration movers, 5 other-column cells -- the scaling fix does not move SAWPATH or
BRITGAS); branch = 6677dbcc0 (`sweep/sweep-wr3`); compare: `sweep/compare-wr3.txt`.

| | first form (guard on a new factorization) | (A)+(B), no stall stop / miss budget (242afeb21) | (A)+(B) landed form (6677dbcc0) |
|---|---|---|---|
| guard re-solves | 85 691 (210 cells) | 72 326 (189 cells) | 15 740 (189 cells, max 1 351) |
| adoptions | 29 184 | 13 785 | 4 935 |
| Krylov iterations | 3 273 868 | 3 205 193 | 267 637 |
| extra factorizations | 1 per re-solve | 0 | 0 |
| row_leaks / row_leaks_abs | 22 767 / 37 577 | 41 772 / 76 788 | 42 439 / 79 237 |
| solved -> unsolved | 2 | 4 | 6 (5 problems-labels, see below) |
| unsolved -> solved | 4 | 12 | 10 |
| past the 600 s deadline | 2 | 2 | 1 (sqp-ipm MSS2) |

(row_leaks is higher than the first form's because (A) changes the multipliers the contract
tolerance prices, and because the guard now runs less; the absolute form counts rows met at 1e-9
that a later pass leaves by more -- most of them on the ACOPR118 / BRITGAS / LAKES degenerate faces.)

Unsolved -> solved (10): default YORKNET, sqp-qn YORKNET, sqp-qn SPANHYD, sqp-qn CRESC50
(acceptable), sqp-ipm CRESC100, sqp-ipm HS89, sqp-ssn ALLINITC, CRESC100, HS88, HS89.

Solved -> unsolved (6), each re-run ALONE (`box-lane --exclusive`, serial; `alone.txt`) and
reproduced, and attributed by arm (`cellvar3.txt`: (A) alone = `HVEN_SPIKE_NOGUARD`, (B) alone =
`HVEN_SPIKE_KAPPA=0`):
- default ALLINITC and sqp-ipm ALLINITC (one trajectory: identical in both labels): optimal (28
  majors) -> max_iter (300). Caused by (A): (A) alone fails identically, (B) alone solves. The SQP
  reaches f = 30.49634 (the optimum is 30.49655) by major 19 and then sits there with stationarity
  O(10) and repeated subproblem numerical_errors / restoration entries. ALLINITC is the degenerate
  NLP M8 QPC measured as needing the uniform dual stabilization ("global convergence removes the
  zero-centred stabilization a degenerate NLP needs"); its active row's gradient degenerates in x0
  (the -5.75e-6 coefficient of the sqp-qn dump). INFERRED, not verified: shrinking mu on that weak
  row removes the bound the regularization put on its multiplier, and the SQP's stationarity
  estimate then does not converge.
- sqp-qn SAWPATH: optimal (44) -> numerical_error (22). (A) alone and (B) alone each fail
  (numerical_error at 22 majors, different objectives), so neither component alone explains it;
  kappa = 1e-4 solved it in a co-run probe (cellvar2.txt) with 9 189 guard re-solves. Not
  diagnosed further: a trajectory-sensitive cell (UNRESOLVED).
- sqp-ssn ACOPR57: optimal (16) -> max_iter (296). Caused by (A) ((A) alone fails, (B) alone
  solves). Not diagnosed further (UNRESOLVED).
- sqp-ssn STEENBRB and STEENBRC: optimal -> threw: the PRE-EXISTING SSN start-price exception
  (`SsnEngine::solve: start.z(i) prices variable i's UPPER bound, but that bound is absent`; base m8
  throws it on sqp-ssn BRITGAS, DECONVC, STEENBRG and YORKNET), reached on the (A)+(B) trajectory:
  either component alone solves both (STEENBRB under (A) alone at f = 9159.69, a different local
  optimum from base's 9075.86). The defect is the SSN mode's start validation, not the walk; the
  STEENBRC start z of -6.0e18 shows the warm start it was handed is itself wild (not traced).
Past the deadline: sqp-ipm MSS2 (base: numerical_error at 523 s; branch: 600 s timeout). (A)
alone also times out (`mss2.txt`), so it is the source fix's trajectory, not the guard's cost; the
cell was unsolved at base.
sqp-qn YORKNET: base numerical_error at 1 major in 117 s; branch optimal at 156 majors in 586 s
(co-run), 33 310 Krylov iterations -- (A) alone ends numerical_error at 161 majors in 173 s. The
guard's cost is what brings this cell to within 14 s of its deadline, and it is also what solves
it.

**Open: the bordered certificate's fallbacks under (A).** ACOPR118 default, exclusive, serial
(`timing.txt`, informational): base 22 majors 49.3 s; the invariant counting alone (uniform mu, no
guard) 22 majors 49.4 s (the check's cost is not measurable here); (A) alone 45 majors 299.6 s;
(A)+(B) 34 majors 289.8 s with 385 re-solves and 10 610 Krylov iterations. The per-major cost under
(A) is the bordered answer's certificate failing (`border_uncertified_fallbacks` 3 -> 925 under (A)
alone, 682 under (A)+(B)), each fallback an eliminated factorization. Reading the stopping rule's
footprint at the uniform mu instead of the per-row one (tried, 2476a6e31, reverted) moved it only to
650, so the cause is not the footprint's units. Candidate, NOT tested: pin borders carrying
mu_pin = mu / max(|H_jj|, delta) << mu make the Schur stack's two-solve cancellation worse
(bordered_eqp.h, WHY ONE STEP IS NOT ALWAYS ENOUGH); the `HVEN_SPIKE_NOPIN` arm (pins keep mu)
is the test. This is also the most likely driver of the trajectory movers on the Schur path.

## 8. Status: STOPPED for a ruling (not done)

See the hand-back. Not yet done, deliberately, because the ruling can change the design they
encode: the Release ctest at 6677dbcc0 fails 71 of 4527 (characterization / route pins moved by (A)'s
trajectories and the QpRowGuard fixtures; list in `walk-rows/failed_wr3.txt`), Debug ctest, CI, the
CHANGELOG / counters.md / testing.md entries (the new HVEN_TESTING seam `DualMuScaleSeam`), and the
removal of the SPIKE-only environment switches in the library (`HVEN_SPIKE_KAPPA`, `_FLOOR`,
`_NOGUARD`, `_NOCAP`, `_NOPIN`: measurement-only, default = the measured form).

# The walk's row feasibility (walk-rows, 2026-12)

Branch `walk-rows` from m8 1e8034590. A correctness defect in the active-set QP walk: on QPs an
external oracle solves, the walk ended `kNumericalError` (or at the minor cap) standing OFF its own
mandatory rows -- the linearized equalities or the box -- by far more than the feasibility
tolerance. This note states the root causes as measured, the invariant, the fix, the termination
argument, the prior art, and the evidence. It is the design record. **Round 3 (section 8) narrowed the fix**: sections 3, 6 and 7 record
round 2's form -- (A) the scale-aware dual regularization on every row, (B) the row guard, (C) the
pass-over cap -- which the branch no longer carries; the round-3 candidate (section 8.4: the
row-scaled dual regularization ON DEMAND, (B) and (C) removed) is what the code's contract text in
`walk_engine.h` section 5 (THE ROW-SCALED DUAL REGULARIZATION, ON DEMAND; THE MANDATORY-ROW
INVARIANT) and `kkt_assembly.h` states.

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

## 8. Round 3 (2026-12-05): the minimal scope -- spike, diagnoses, candidate, ruling point

Ruling at the end of round 2: (A) was applied too broadly; find the minimal scope that keeps the
fix. Landing bar: no solved -> unsolved TRAIN cell without a verified cause and the settler's
acceptance; no default-config loss; ACOPR118's fallback count and wall near base; cells whose
walks never leak ideally identical to base; no cell pushed past its deadline (sqp-ipm MSS2
accepted). Data: `/home/ghecht/hvb-data/tmp/walk-rows/r3/` (cells/, rep/, diag/, alone/, the
tables below regenerate from them; scripts in `../scripts/`: cellvar.py, rep_arms.py, reptab.py,
rep1.sh, diagcell.sh, multi.sh, alone_r3.sh). Spike binaries built from the WIP spike commits
d2913be6a..782fd5361 (`HVEN_SPIKE_ARM`, measurement only, removed in 7d25f342b).

### 8.1 Arms

- A-all: round 2's (A) everywhere (+ (B) + (C)).
- A-nopin: pin borders (walk and SQP predictor) keep the uniform mu.
- A-rowsonly: A-nopin, and the predictor's row borders uniform too.
- A-elimonly: (A) in the eliminated assembly only; K0, every border and the predictor uniform.
- B-only: uniform mu everywhere, the guard (B) on, the cap off.
- A-on-demand ("od-*"): uniform mu by default; a row joins a per-solve set carrying the scaled mu
  when the per-pass landing check flags it, and the pass is re-solved on a fresh factorization
  when the set grows (bounded by the row count; counted). Three triggers:
  od-any = every flagged row (rows the iterate meets AND rows it is still reaching);
  od-reach = rows it meets, plus rows it reaches when the answer's landing point is inside the box
  and every row outside the face (the guard's REACHING rule); od-keep = only rows the iterate
  already meets (at feas_tol absolute) that the answer leaves. Each with the guard (+B) and
  without it; the cap (C) off in every od arm (with it, od-any moved no cell: identical outcomes
  on the 17 cells and the 20 QPs).

### 8.2 The spike

20 replay QPs (`rep/`, oracle = IPOPT on the effective QP; "false opt" = kOptimal more than the
fixture tolerance away from the oracle's objective):

| arm | optimal / 20 | false optimum | notes |
|---|---|---|---|
| m8 base (round-2 "before") | 1 | -- | |
| A-all | 11 | -- | BRITGAS m20 rung 0 dead end (base: optimal) |
| A-nopin, A-rowsonly | 11 | -- | as A-all |
| A-elimonly | 9 | MSS2 (868.220, eq 3.4e-7) | loses BRITGAS m38 (base-optimal) |
| B-only | 8 | MSS2 (868.220) | SPANHYD m1 to the minor cap |
| od-any +B | 11 | -- | MSS2 868.2531 |
| od-keep +B | 11 | MSS2 (865.578, eq 9.6e-6) | |
| od-reach +B | 11 | -- | |
| od-any (no B) | 10 | MSS2 (868.214, eq 3.5e-6) | |
| od-reach (no B) | 10 | MSS2 (868.214) | |
| **od-keep (no B)** | **8** | **none** | MSS2 m5 and SPANHYD rung 6 stay unsolved (honest kNumericalError / kIterationLimit); BRITGAS m20 and m38 optimal |

od-keep's 8: ALLINITC qn m22, SPANHYD qn m0, STEENBRB qn m60, SPANHYD default m0 / m1 / m5,
BRITGAS ipm m20 rung 0 and m38. Not fixed: MSS2 qn m5 and SPANHYD rung 6 (both start off rows
they then fail to reach -- the case od-keep deliberately leaves to the uniform walk), the MESH /
MSS1 / YORKNET out-of-scope dumps.

The 6 round-2 loss cells, the 10 round-2 gain cells and ACOPR118 default (`cells/`, co-run, one
lane, one process per physical core, MKL_NUM_THREADS = 1, 600 s; status + majors; TIMEOUT = the
600 s deadline):

| cell | base | A-all | nopin | rowsonly | elimonly | B-only | od-keep+B | od-reach+B | od-any+B | **od-keep** | od-reach |
|---|---|---|---|---|---|---|---|---|---|---|---|
| default ALLINITC | opt28 | mi300 | mi300 | mi300 | opt28 | opt28 | opt28 | opt28 | opt28 | **opt28** | opt28 |
| sqp-ipm ALLINITC | opt28 | mi300 | mi300 | mi300 | opt28 | opt28 | opt28 | opt28 | opt28 | **opt28** | opt28 |
| sqp-qn SAWPATH | opt44 | ne22 | opt49 | opt49 | opt56 | ne22 | mi246 | TIMEOUT | TIMEOUT | **opt45** | TIMEOUT |
| sqp-ssn ACOPR57 | opt16 | mi296 | opt17 | opt17 | opt19 | opt16 | opt18 | opt16 | opt25 | **opt24** | opt16 |
| sqp-ssn STEENBRB | opt81 | threw | threw | threw | opt84 | opt83 | threw | threw | threw | **threw** | threw |
| sqp-ssn STEENBRC | opt108 | threw | threw | threw | opt154 | opt78 | opt77 | opt77 | opt77 | **opt100** | opt100 |
| default ACOPR118 | opt22 | opt34 | opt53 | opt53 | opt94 | opt31 | opt23 | opt26 | opt25 | **opt29** | opt28 |
| default YORKNET | ne12 | opt75 | ne112 | ne112 | ne51 | ne31 | ne27 | ne34 | ne93 | **ne55** | ne55 |
| sqp-qn YORKNET | ne1 | TIMEOUT | TIMEOUT | TIMEOUT | opt139 | ne11 | ne83 | ne178 | ne150 | **TIMEOUT** | TIMEOUT |
| sqp-qn SPANHYD | ne24 | opt20 | opt20 | opt20 | opt20 | opt20 | opt20 | opt20 | opt20 | **ne19** | ne38 |
| sqp-qn CRESC50 | mi289 | acc257 | mi288 | mi288 | ne262 | ne262 | ne262 | ne262 | ne262 | **mi289** | mi289 |
| sqp-ipm CRESC100 | mi227 | opt53 | mi227 | mi227 | mi227 | mi227 | mi227 | mi227 | mi227 | **mi227** | mi227 |
| sqp-ipm HS89 | mi300 | opt21 | opt21 | opt21 | opt21 | mi300 | mi300 | mi300 | mi300 | **mi300** | mi300 |
| sqp-ssn ALLINITC | mi300 | opt23 | opt23 | opt23 | opt23 | mi299 | mi299 | mi299 | mi299 | **mi300** | mi300 |
| sqp-ssn CRESC100 | mi266 | opt25 | opt25 | opt25 | opt25 | opt25 | opt25 | opt25 | opt25 | **mi266** | mi266 |
| sqp-ssn HS88 | mi278 | opt27 | opt27 | opt27 | opt27 | mi278 | mi278 | mi278 | mi278 | **mi278** | mi278 |
| sqp-ssn HS89 | mi300 | opt21 | opt21 | opt21 | opt21 | mi300 | mi300 | mi300 | mi300 | **mi300** | mi300 |

ACOPR118 default's cost (co-run engine seconds, informational; QP minors and the bordered
certificate's fallbacks are counters):

| arm | majors | QP minors | fallbacks | rescale re-solves | engine s |
|---|---|---|---|---|---|
| base | 22 | 13 085 | 3 | -- | 50.7 |
| A-all | 34 | 89 614 | 682 | -- | 300.0 |
| A-nopin | 53 | 98 272 | 956 | -- | 284.9 |
| A-elimonly | 94 | 122 797 | 910 | -- | 275.8 |
| B-only | 31 | 15 649 | 10 | -- | 56.9 |
| od-any +B | 25 | 88 835 | 732 | 874 | 245.5 |
| od-keep +B | 23 | 13 455 | 66 | 328 | 55.0 |
| od-reach +B | 26 | 16 014 | 1 | 422 | 61.9 |
| **od-keep** | **29** | **14 743** | **25** | **345** | **58.6** |
| od-reach | 28 | 13 351 | 6 | 261 | 51.1 |

Solo (`box-lane --exclusive`, serial, `alone/`; wall informational): od-keep ACOPR118 default
optimal 29 majors in 56.2 s (base 49.3 s, round 2's timing.txt); sqp-qn SAWPATH optimal 45 majors
in 446.0 s (base co-run 175.6 s); sqp-qn YORKNET **600 s TIMEOUT** (base kNumericalError at 1
major, 117 s co-run).

### 8.3 Diagnoses

- **default (and sqp-ipm, one trajectory) ALLINITC under (A): VERIFIED.** The cells' traces
  are identical to base until major 20; there the QP (dumped with HVEN_DIAG_QP_DUMP_ALL, n = 4:
  H = diag(2.05e7, 2.05e7, 13, 61) + couplings, one row -1.81e-6 x0 + 2 x1 = -8.2e-13, x1 >= 0
  at its bound, x3 fixed) was replayed per arm and solved exactly (numpy KKT enumeration): its
  minimizer RELEASES x1 (x = (-1.36e-6, -1.6e-12, -9.9e-7, 0), f = -1.8965e-5, lambda = -1.67);
  the face with x1 pinned has f = +1.4751e-5 and an exact bound multiplier z1 = -4.1e7 (the wrong
  sign). (A) on K0's row (s over all columns = 2e-7) returns the true minimizer; the uniform mu
  (base, elimonly, B-only, od-*) returns the pinned face as kOptimal -- the row's multiplier is
  regularized to ~0, so the wrong-signed bound multiplier never shows. The SQP converges ONLY
  along that false answer: with the true QP minimizer it cycles with period 3 (stationarity 27.9
  / 14.0 / 10.5) from major 20 to the 300 cap. So (A) did not break the QP; it removed a false
  QP optimum a degenerate NLP's SQP leans on (M8 QPC: "the zero-centred stabilization a
  degenerate NLP needs"). od-keep AVOIDS this (the row is never left by the iterate -- the
  landing is within its tolerance -- so it is never rescaled); it does not remove the cause, which
  is the walk's uniform-mu kOptimal on a face with a wrong-signed exact multiplier. Not fixed
  here: a separate item (the footprint contract by design absorbs it).
- **ACOPR118 default under (A): VERIFIED (mechanism), and the certificate question answered.**
  Majors 0-1 identical; major 2's QP (`diag/a118-ondemand/.../qp_..._m2_main.txt`, n = 344,
  236 equality rows, a NONCONVEX QP: lambda_min(H) = -1045) is solved by the uniform walk in 1 070
  minors and runs to the 5 300 minor cap under A-all, A-elimonly and od-any, ending 0.9-1.1 off its
  equality rows. The per-pass leak trace (`a118m2d/`, the diag build's HVEN_DIAG_LEAKS) shows
  ordinary steps (no pass-over) LEAVING rows from pass 115 on by up to 1.7e-3, 1 173 times
  (uniform: 103). The QP starts OFF its equality rows (an SQP linearization), and the rows being
  REACHED are exactly what od-any rescales (9 re-solves, 297 rows): od-keep, which never rescales
  a reached row, solves it in 1 062 minors with 25 re-solves (ACOPR118 cell back to 14 743
  minors). So the cost was the QPs, not the Schur path: under A-elimonly -- K0 and every border
  bit-identical to base -- the bordered certificate still fails 914 times. Its failure RATE when
  armed (`DIAG_CERT`, diag build tally in solve_bordered_eqp): uniform 10 / 1 567 armed, A-all
  691 / 2 694, A-elimonly 914 / 3 495, od-any 732 / 1 304 -- it rises with the walk's off-row
  wandering, not with the borders' mu. The round-2 candidate "pin borders' mu breaks the Schur
  cancellation" is REFUTED (A-nopin: 956 fallbacks).
- **sqp-qn SAWPATH: VERIFIED for B, INFERRED for A.** B-only (uniform mu + guard) loses it at major
  22; uniform without the guard is base (opt 44, `diag/sp-unng`). The traces are identical through
  major 14; the first divergence is the FEASIBILITY RESTORATION entered at major 15 (depth 1),
  which ends at f = 8634.4 with the guard against 10408.4 without; from there every elastic step
  is rejected and the second restoration request is refused by the entry rule ("restoration
  requested and could not be serviced ... the entry cap spent") at major 21. The guard's
  re-solves inside restoration's QPs moved the restoration endpoint; the loss is the SQP's
  restoration-entry cap meeting a different point. A-all and A-alone also lose it (round 2), the
  pure-(A) arms nopin / rowsonly / elimonly solve it: trajectory-sensitive at the restoration;
  not traced further. od-keep (no guard) solves it (45 majors) but 2.5x slower: its re-solves
  (252, each a K0 rebuild on the bordered path) sit in restoration's QPs (`diag/sw-odkng`: 445 s
  of 450 s in depth 1). od-reach / od-any push it past 600 s: a restoration QP
  (`r3/saw_d1m42.txt`) runs to its 17 525 minor cap under EVERY arm, uniform included, so the
  reach rescale only adds re-solves to an already capped walk.
- **sqp-ssn ACOPR57 under (A): not traced.** It solves under every od arm and every arm without
  pin borders; A-all and A-alone lose it. INFERRED: the same pin-border (A) path, avoided by
  od-keep.
- **sqp-ssn STEENBRB / STEENBRC: the pre-existing SSN start-price exception, VERIFIED message.**
  Under od-keep STEENBRB throws `SsnEngine::solve: start.z(395) = -4.437450407124288e-12 prices
  variable 395's UPPER bound, but that bound is absent (upper = inf ...)`: the start z the walk
  hands the SSN carries a rounding-level negative multiplier on an absent upper bound (m8 base
  throws the same on sqp-ssn BRITGAS, DECONVC, STEENBRG and YORKNET). Handled by the separate
  ssn-start agent; STEENBRC solves under od-keep (100 majors).
- **BRITGAS sqp-ipm m20 rung 0 under (A): VERIFIED (mechanism).** The leak trace (`brit20/`)
  shows the 4.88e-7 box violation on x244 created at pass 516 by a pass-over (the previous pass's
  pass-over count moved; no ordinary step) inside its allowance; 21 passes later the dependent-
  blocker dead end ends the walk with the iterate still outside that bound. Under uniform mu the
  walk takes a different face sequence and never meets that pass-over (589 minors, optimal; with
  the round-2 cap the uniform walk dead-ends instead, the cap's doing, as round 2 recorded).
  od-keep solves it (578 minors, 1 row rescaled): avoided, not removed -- a pass-over leaving a
  bound inside its allowance and a later dead end reading the point is the pass-over budget's
  design (QC-8), not a row leak.
- **sqp-qn YORKNET under od-keep (the deadline): VERIFIED (where the time goes).** Base: major 0's
  QP fails, elastic, restoration, kNumericalError at 117 s. od-keep: major 0's QP now SOLVES (the
  fix), majors 0-6 are accepted, then elastic is exhausted and the restoration phase's QPs hit their
  7 680 minor cap again and again (`diag/yk-odkng`: restoration majors 23-45 nearly all `max_iter`
  at 7 680 minors, 20-60 s each) until the deadline. YORKNET's faces are the numerically
  rank-deficient class of root cause 3 (section 1), which no arm fixes.

### 8.4 The candidate on the branch (7d25f342b): od-keep

THE ROW-SCALED DUAL REGULARIZATION, ON DEMAND (`kkt_assembly.h`; `walk_engine.h` section 5):
every row carries the uniform mu (the m8 system, bit for bit) until a pass's answer LEAVES a row
the iterate MEETS (feas_tol absolute, floored by the rounding bound); then every such row whose
scaled mu_i = mu clamp(s_i, 1e-8, 1) differs from mu joins the solve's set, the factor state is
discarded and the pass is solved again (`dual_mu_scaled_rows`, `dual_mu_rescale_solves`; at most
me + mi + n re-solves per solve). Rows being reached never join. The set is per solve; a K0
built with a non-empty set is never handed to the next solve. The SQP predictor and the
option-off walk are uniform. (B) the row guard and its Krylov refinement, and (C) the pass-over
cap, are removed: B was the verified cause of SAWPATH's B-only loss and, with od-keep, produced
the MSS2 false optimum; C moved no measured outcome under any od arm (it was the sole cause of the
uniform walk's BRITGAS m20 dead end). The mandatory-row invariant (row_leaks, row_leaks_abs) and
its Debug assert are kept (the assert now reads "an ordinary step whose landing point was on its
rows", no guard needed). Tests: `QpRowGuard.*` replaced by `QpWalkRows.*`
(tests/qp/seam/test_qp_walk_rows.cpp; section 8.6).

Against the bar on the spike set: no default loss; ALLINITC (both), SAWPATH, ACOPR57, STEENBRC
solved; STEENBRB the pre-existing SSN exception; ACOPR118 29 majors, 25 fallbacks, 56 s solo vs
49 s; the never-leaking gain cells back to base bit for bit (CRESC*, HS88/89, sqp-ssn ALLINITC:
same status, iterations and objective as m8); **sqp-qn YORKNET pushed past its deadline** (base:
unsolved in 117 s). SAWPATH costs 2.5x (446 s solo).

### 8.4b The candidate's TRAIN sweep vs m8 0df64eaf3

Same procedure as section 7 (547 cells, one lane, co-run, 600 s); `sweep/sweep-land`,
`sweep/compare-land.txt`, binary `hven_bench_cell.land` (7d25f342b). Deviating cells re-run alone
(`box-lane --exclusive`, serial; `r3/alone/land/`).
- **431 of 539 compared cells never rescale a row, and all 431 are identical to base on every
  shared column** (statuses, iterations, objectives, residuals, every counter; timing aside).
  The other 108 rescale (74 059 rows, 5 525 re-solves in all; per cell max 443 re-solves, median
  19) and all 108 move somewhere: 60 status/iteration movers, 48 other-column only.
- Solved -> unsolved (both reproduced alone): **sqp-ipm DEMBO7** optimal 246 -> max_iter 270
  (stationarity 145; 258 re-solves) and **sqp-qn ACOPP118** optimal 119 -> max_iter 300 (same
  objective to 14 digits, stationarity 1.08e-6 against 1e-6: a near miss). Not diagnosed.
  Downgrade: sqp-qn DALLASM optimal -> acceptable.
- Unsolved -> solved: sqp-qn ACOPR57 (max_iter -> optimal 243), sqp-qn MSS1 (numerical_error ->
  acceptable); sqp-ssn STEENBRG (base threw the SSN start-price exception -> optimal 77).
- Threw: sqp-ssn STEENBRB (optimal -> the SSN start-price exception, start.z(395) = -4.4e-12 on an
  absent upper bound; section 8.3). sqp-ssn YORKNET: base threw -> numerical_error.
- Past the 600 s deadline: sqp-ipm MSS2 (accepted), **sqp-qn YORKNET** (base 117 s; solo 600 s,
  section 8.2) and **sqp-qn ACOPR118** (base stalled at 154 majors in 181 s co-run; solo 600 s timeout).
- Iteration movers among solved cells: 37 (both directions; e.g. default ACOPR118 22 -> 29,
  default STEENBRD 107 -> 140, sqp-ipm STEENBRD 118 -> 92, default STEENBRG 116 -> 77).

### 8.5 The ruling point

No arm meets the bar as written. On the 17 spike cells od-keep is the closest (its one
violation there: sqp-qn YORKNET pushed past the deadline -- the fix doing its job on major 0, then
restoration QPs capping out on rank-deficient faces, root cause 3). Its full TRAIN sweep (8.4b)
adds two undiagnosed solved -> unsolved cells (sqp-ipm DEMBO7, sqp-qn ACOPP118, both reproduced
alone), a second deadline push (sqp-qn ACOPR118, unsolved at base), one QP-level regression in
the suite (ACOPR57_def-qp1, 8.6), and the SSN exception on sqp-ssn STEENBRB; it keeps every
never-rescaling cell bit-identical to base (431 of 539) and ACOPR118 default near base. Questions
for the settler:
1. Accept od-keep with sqp-qn YORKNET's deadline (like sqp-ipm MSS2), or require it inside the
   deadline (which needs root cause 3, or a restoration-side budget, out of this branch's scope)?
2. Accept SAWPATH's 2.5x cost (its restoration QPs re-learn the same rows every solve), or
   persist the set across a QpEngine's solves (fewer K0 rebuilds; a deviation from "per solve"
   that changes leaking cells' trajectories again)?
3. Accept that od-keep fixes 8 of the 20 QPs (not MSS2 m5, SPANHYD rung 6: rows being reached)
   with no false optimum, against round 2's 11 with the guard?
4. ALLINITC default's base convergence rests on a walk kOptimal with a wrong-signed exact bound
   multiplier (8.3); open that as its own item?
An untested cheaper alternative suggested by the diagnoses: scale, at assembly, only the rows the
current iterate already meets (no trigger, no re-solve) on the eliminated path.

### 8.6 The candidate's Release ctest (7d25f342b)

16 of 4 521 fail (round 2: 71 of 4 527); the 7 new QpWalkRows tests pass. Log:
`/home/ghecht/hvb-data/tmp/walk-rows/r3/ctest_failed_out.log`.
- QP-level, base kOptimal -> kNumericalError: QpE2WorkingSet.TheLockedVertexUnlocksOnTheAcopr57PrimalQps
  (ACOPR57_def-qp1, both algebras). Replayed (`r3/a57q1/`): uniform 181 minors optimal; od-keep
  rescales 6 rows, then ordinary steps keep leaving rows 80 / 81 / 101 by up to 1e-3 (rows the
  iterate no longer meets, so keep-only never names them again -- near-dependence between rows,
  not a row's own scale) and the walk ends at the dependent-blocker dead end; A-all and A-elimonly
  fail it too. In-cell, default ACOPR57 is unchanged (optimal, 16 majors).
- QP-level, base kNumericalError -> kOptimal: QpE4ProximalEqp.TheSteenbrbRestorationQp2ExitsFiniteAndSaysWhy
  (the declared pin "not optimal at the shipped polish step cap").
- Route / characterization pins moved by the rescale (statuses unchanged): RatioBand.EngineBudgetExhaustion,
  QpCertificateSign.Mss2QnSubproblemMuFootprintIsNotInfeasible, QpCertificateSign.BritgasQnSubproblemOffBoxLeakIsNotInfeasible,
  QpQc8ImpliedBlocker.DallasmQp1Refactorize, QpE2Fix9StandstillRetreat.Acopr118Qp3Border / Qp6Border,
  QpE2Fix7Acopr118.Major17 / Major18 SubproblemCertifies{Border,Refactorize},
  QpdWalkSeam.BudgetExhaustsOnTheLedger / R1RepairLoopCharacterization.
- SQP trajectory pins: HsSweepCorpus.Corpus and HsSweepCorpus.Hs15WarmKdOffWithTheFailedSubproblemStep
  (HS15 warm 40 -> 57 majors; corpus minors 3 406 -> 4 009).
None rewritten yet (pending the ruling).

### 8.7 Not done (deliberately, pending the ruling)

Rewriting the moved pins, Debug ctest, CI, the timing of one more large cell, CHANGELOG,
docs/counters.md, docs/testing.md (the round-2 seams QpRowGuardSeam and DualMuScaleSeam no longer
exist; QpWalkRows needs no seam: the rescale firing IS the leak's evidence, and the option-off
walk is the natural control arm), the draft PR.

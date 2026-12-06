# Why the SQP loses three TRAIN cells when its QPs are answered "more exactly" (2026-12)

Branch `outer-exact` from `walk-degen` a9ac2185b (the exact-step candidate:
`QpOptions::converged_refinement` and `strict_row_certificate` default ON). Base for comparison:
m8 cc6717b33 (the candidate's own base; TRAIN rows `ssn-start/review-fixes/sweep-after`, binary
pinned ff37fad5d, the same solver code). Data and scripts: `$HVB_DATA/tmp/outer-exact/`
(`iv/` interventions, `pert-*/` and `iv/*-pert2/` robustness members, `scr/diag3.patch` the
diagnostic hooks, `sweep-h01/` and `d3-chk/` the TRAIN measurements of section 5). STATUS: diagnosis done and verified by
intervention; a fix direction is measured with an env-gated prototype; NOT implemented in the
library -- held for a ruling (section 6). Nothing under `src/` or `include/` is committed on this
branch.

Counters and statuses only. Every run below is a co-run per CLAUDE.md section 7 (one process per
physical core of one box lane, `MKL_NUM_THREADS=1`, 300-iteration budget, 600 s deadline); no
wall-clock is quoted.

## 1. Summary

| cell | divergence | mechanism | verified by | class |
|---|---|---|---|---|
| ALLINITC default, sqp-ipm (one trajectory) | major 20 | the converged walk returns a point that leaves the linearized equality row violated by its REGULARIZATION FOOTPRINT (3.3e-12, 4x the NLP's own infeasibility 8.2e-13); m8's walk removed the footprint with its terminal unregularized polish, which the converged answer no longer triggers. The step trades feasibility for objective (accepted f-type), then a period-5 cycle inside the funnel until the funnel closes, then QP failures | the one-step walk handed to the candidate from major 20 on: solved in 28 (m8's count); at 20 alone or 0-19: not. The unregularized polish forced on rows past 0.1 h_k (the prototype, section 5): solved in 28, both labels, all 16 perturbed members | (d) -- same QP class, materially different row residual; NOT (b): m8's multipliers diverge too (lambda ~ 1/x1, 1.3e9 at major 27) |
| BRITGAS default | major 0 (the first elastic QP) | chaotic trajectory; the candidate's ends in a restoration exit whose every later QP fails | x0 members: candidate solves 6/6 finished (2 hit the deadline), m8 7/8; ANY small change to the candidate's path solves it (one-step walk at major 0: 59; the row polish at 1e-14: 57) | (e) |
| CRESC100 default | major 0 (the first elastic QP) | both runs end in the same SOC-assisted f-type creep (radius 0.4 reject / 0.2 accept, h creeping up, h_lin ~ 0); m8 leaves it at major 209 by chance, the candidate does not within the budget | x0 members: m8 7/8, candidate 5/8 (its two extra losses are restoration sub-solve failures at majors 1-2); the row polish never fires on CRESC100 (0 solves) | (e), with a pre-existing globalization weakness both arms share |

The premise "answered MORE exactly" is false for the one systematic loss: at ALLINITC major 20 the
candidate's answer is more exact in stationarity and LESS exact in its equality row; the harness
judge passes both (the row is inside 1e-6), which is why section 14 of the walk-degen note saw
"same class or better" everywhere.

## 2. ALLINITC: the mechanism

**The problem.** `x1^2 + x2^2 = 1`, `x2 >= 1`, `x4 = 2` fixed: the feasible set is the point
`(0, 1)` in `(x1, x2)`. LICQ and MFCQ fail and the gradient of f has a component along `x1` that
no multiplier cancels: the solution is a Fritz-John point with an EMPTY multiplier set. Any SQP
converges there only with `lambda -> infinity` (stationarity in `x1` needs `2 x1 lambda = g1`).
m8 does exactly that: the QP at major k keeps `x2` on its bound and takes the Newton step on
`x1^2 = h` (h quarters, `x1` halves), the row multiplier doubles every major (H00 = 2.05e7 at
major 20, 2.7e9 at 27, read from the dumped Hessians), and at major 27 `x1^2` underflows the row
to 0 and the KKT test passes with `lambda ~ 4e9`.

**Major 20 (the first divergence; majors 0-19 bit-identical in f and h).** The QP
(`qp-corpus/runs/walk-degen-r2-train-m8/default/ALLINITC/..._m20_main.txt`): n = 4, one row
`-1.812e-6 dx0 + 2 dx1 = -8.21e-13`, `dx1 >= 0` in W (seed), H00 = 2.05e7. On that face the row
fixes `dx0 = +4.53e-7` (the exact answer, harness note section 5). The regularized EQP
(dual_mu = 1e-8) sees the row with stiffness `S = a0^2 / H00 = 1.6e-19`, eleven decades below
dual_mu: the regularized step IGNORES the row and is the unconstrained Newton step in `x0`,
`dx0 = -g0/H00 = -1.36e-6`, leaving the row violated by 3.28e-12 (trace replay `tr/m20.*.txt`:
the first pass's step is 1.359e-6 under EVERY arm and binary, m8's included).
- m8's one-step walk stops with stationarity 3.7e-9; the terminal polish opens (stationarity past
  its trigger), re-solves the face with dual_mu = 0, gets the exact `dx0 = 4.53e-7`, adopts it
  (`terminal_polish_adopted 1`).
- The candidate's converged refinement drives stationarity to 1.4e-11 but cannot remove the row
  residual: its contraction on this face is `dual_mu / (dual_mu + S) ~ 1` (the rate rule stops it),
  and its floor `kBorderRefineRelFloor * max(1, ||rhs||)` is relative to the gradient-sized rhs
  (~43) anyway. Stationarity is now below the polish trigger; the row residual 3.28e-12 is inside
  the row contract (`row_tolerance`: feas_tol * row_scale = 1e-9, plus the dual_mu|lambda|
  footprint allowance); no polish runs, and kOptimal is certified on the footprint.

**What the SQP does with it.** The candidate's step is `dx0 = -1.36e-6` instead of `+4.53e-7`:
it moves x1 AWAY from 0. Its linearized violation `h_lin = 3.28e-12` exceeds the current
`h = 8.21e-13` (trace: m8 h_lin = 0 on every major). pred_df = +1.9e-5 >> delta h^2, so the
switching condition makes it f-type and it is accepted (f falls 3.8e-5, h rises to 5.1e-12). From
there a period-5 cycle (f-type step off feasibility, three h-type steps back; f and h repeat to
~1e-7 relative, h drifting down slowly) runs until the funnel width, halved on each h-type step,
falls to the cycle's h (major ~59); then f-type steps are rejected, the radius collapses, an
indefinite Hessian appears (lambda_min -1.5 from major 84),
QPs fail and restoration is refused (numerical_error, 103 majors). The cycle is NOT a globalization
defect: KLV's funnel permits f-type steps that raise h within the width and closes the width only
on h-type steps -- the theory bounds this cycle, it does not forbid it. What the theory assumes and
the step violates is a QP answer that satisfies the linearized constraints.

**Verified (interventions, `iv/`, diagnostic binary = a9ac2185b + env-gated hooks, `scr/diag2.patch`;
without the env it reproduces the candidate's sweep row exactly):**

| intervention | ALLINITC default / sqp-ipm |
|---|---|
| none | numerical_error 103 / 103 (= the TRAIN row) |
| one-step walk (converged_refinement off) at majors >= 20 | optimal 28 / 28 (= m8) |
| one-step walk at major 20 only | numerical_error 103 / 103 |
| one-step walk at majors 0-19 | numerical_error 103 / 103 |
| converged walk + unregularized polish when a row exceeds 1e-14 * row_scale (no footprint allowance) | optimal 28 / 28 |
| same at 1e-12 | numerical_error 29 / 29 (threshold-fragile: m20's 3.3e-12 polished, a later one not) |
| converged walk + polish when a row exceeds 0.1 * h_k (prototype of section 6) | optimal 28 / 28 |

**Robustness of m8's success (verified).** 16 members (`x0_perturb_rel = 1e-13`, seeds 1-8,
default and sqp-ipm; 1e-13 stays below the column-scaling no-data floor 2^-40 so the problem's
scaling path is unchanged): m8 16/16 optimal in 28; candidate 0/16 (all numerical_error 103);
prototype 16/16 optimal in 28. ALLINITC is systematic, not luck. (At `x0_perturb_rel = 1e-10`
m8 fails 8/8 -- stalled at 13 -- because the perturbed x1 entry crosses the no-data floor and
column scaling engages (scaled stationarity 108 vs caller 27.8): a different path, recorded, not
used.)

## 3. BRITGAS and CRESC100

Both trajectories diverge at major 0, in the first (elastic) QP of an infeasible start
(minors 279 vs 101; 70 vs 140); from major 1 the iterates have nothing in common, so no single
major's answer can be handed across. The test is robustness:

| cell | m8 cc6717b33: perturbed members solved (rel 1e-10, seeds 1-8) | candidate a9ac2185b |
|---|---|---|
| BRITGAS default | 7/8 (x1 max_iter at 4) | 6/6 finished, 2 at the 600 s deadline |
| CRESC100 default | 7/8 (x3 max_iter) | 5/8 (x6 max_iter; x4, x5 numerical_error at majors 1-2: restoration sub-solve failures) |

BRITGAS: every perturbation of the candidate's path solves it (perturbed starts, the one-step walk
at major 0 only: optimal 59, the row polish at 1e-14: optimal 57); the unperturbed run alone ends
at a restoration exit (major 46, h = 8.3e-11) whose every subsequent QP fails -- and the one-step walk handed to it from major 47 on fails there too (stalled, 50): the dead end is the restoration exit point, not the exact step. Class (e).

CRESC100: the candidate's run ends in a two-major creep -- radius 0.4 rejected, 0.2 accepted with
a second-order correction, f falling ~1e-5 per accepted step, h RISING ~2% per step (9.7e-6 ->
1.3e-5), h_lin ~ 1e-16 (the QP answers are linearly feasible) -- to the budget. m8's run shows the
SAME creep (majors <=150 to 208, the same radius oscillation and SOC pattern) and leaves it at 209 by an h-type step.
The row polish never fires on CRESC100. Class (e) for the cell, on top of a globalization weakness
both arms share: SOC-assisted f-type steps that raise h inside a funnel whose width never shrinks
on f-type steps. That creep is a separate item (not caused by exact QP answers). The candidate's
two early restoration failures on perturbed members are restoration sub-solve failures (resto-mono
territory), not analysed further here.

## 4. Prior art, and the stabilization question

Sources (papers and documentation; citations checked against publisher metadata by the research
pass; items marked [unverified] could not be checked):
- Stabilized SQP: S. J. Wright, Comput. Optim. Appl. 11 (1998) 253-275; W. W. Hager, Comput.
  Optim. Appl. 12 (1999) 253-273; D. Fernandez and M. Solodov, Math. Program. 125 (2010) 47-73;
  A. F. Izmailov and M. V. Solodov on critical multipliers (Math. Program. 117 (2009) 271-304;
  Math. Program. 126 (2011) 231-257); S. J. Wright, SIAM J. Optim. 15 (2005) 673-696. The
  subproblem relaxes the linearized constraints by `rho_k (lambda - lambda_k)`: CENTRED AT THE
  CURRENT MULTIPLIER, with rho_k driven to zero with the optimality residual. Local theory assumes
  a multiplier satisfying second-order sufficiency exists.
- P. E. Gill and D. P. Robinson, Comput. Optim. Appl. 51 (2012) 1-25 and SIAM J. Optim. 23 (2013)
  1983-2010; Gill, Kungurtsev and Robinson, IMA J. Numer. Anal. 37 (2017) 407-443 and Math.
  Program. 163 (2017) 369-410: stabilized SQP globalized through a primal-dual augmented
  Lagrangian merit function; the regularization is centred at an estimate y^E that is updated only
  on residual progress and CLIPPED to +-y_max; mu^R tied to the optimality residual
  (min(mu, ||r||^{3/2})); line search jointly in (x, y).
- SNOPT (Gill, Murray and Saunders, SIAM J. Optim. 12 (2002) 979-1006; SIAM Rev. 47 (2005)
  99-131): the QP multipliers are NOT substituted; the augmented-Lagrangian merit line search moves
  (x, pi) together; elastic mode is entered when the QP multipliers exceed gamma0 ||g|| (gamma0 =
  1e4), which caps them.
- filterSQP (Fletcher and Leyffer, Math. Program. 91 (2002) 239-269; Fletcher, Gould, Leyffer,
  Toint and Wachter, SIAM J. Optim. 13 (2002) 635-659): QP multipliers go into the Hessian; the
  convergence theory assumes bounded Hessians (hence bounded multipliers) and exact QP solutions.
  No documented multiplier cap [unverified].
- IPOPT (Wachter and Biegler, Math. Program. 106 (2006) 25-57; options documentation): multipliers
  stepped, not replaced; least-squares estimates discarded above `constr_mult_init_max`;
  `kappa_sigma` clips bound multipliers; resets after restoration; its constraint-block
  regularization `-delta_c I` (zero-centred, like the walk's) is applied only when the KKT matrix
  is singular and DECAYS with mu.
- Uno (Vanaret and Leyffer, arXiv:2406.13454): handles CQ failure through an objective multiplier
  (Fritz-John form); no multiplier stabilization found.
- Inexact SQP: R. H. Byrd, F. E. Curtis and J. Nocedal, "An inexact SQP method for equality
  constrained optimization", SIAM J. Optim. 19 (2008) 351-369: a subproblem solution is an
  acceptable SQP step only if its linearized constraint residual is a fraction of the current
  infeasibility (plus a model-reduction condition) -- the condition the ALLINITC step violates.
- Points without multipliers: Andreani, Haeser and Martinez, Optimization 60 (2011) 627-641 (AKKT);
  Andreani, Martinez and Svaiter, SIAM J. Optim. 20 (2010) 3533-3554 (CAKKT); safeguarded AL with
  boxed multipliers (Andreani, Birgin, Martinez and Schuverdt, SIAM J. Optim. 18 (2007)
  1286-1309).

**Is the walk's dual regularization an accidental stabilized-SQP term?** Structurally it is the
stabilized subproblem with the centre moved from lambda_k to ZERO and rho = dual_mu fixed: the
regularized answer satisfies `c + J p = dual_mu * lambda` on its working rows. Centred at zero that
is a quadratic-penalty (Courant) step, whose fixed points are not KKT points -- a bias of
dual_mu|lambda| in the linearization, not a proximal term that vanishes at the solution. On
ALLINITC it did NOT act as a stabilizer of the outer iteration: m8's multipliers diverge as the
problem forces them to (1e9 at the end), and m8 converges BECAUSE its terminal polish takes the
footprint back out (dual_mu = 0) before the step reaches the SQP. The loss appears exactly where
the footprint survives into the step and is larger than the NLP's own infeasibility. So the answer
is: no accidental stabilization was being leaned on here; an UNACCOUNTED BIAS was being removed by
accident (the polish's stationarity trigger), and exact refinement stopped removing it on faces
whose stiffness is below dual_mu.

**Should stabilization live in the outer iteration?** The sources say yes where it is wanted:
centre at the current (or a safeguarded) multiplier estimate, tie the parameter to the optimality
residual, account for the relaxation in the merit/acceptance test, and keep subproblem answers
exact (Wright, Hager, Gill-Robinson). For a problem with NO multiplier (ALLINITC) stabilized SQP's
local theory does not apply at all; the literature's tools there are bounded-multiplier fallbacks
(clipped y^E, safeguarded AL boxes, SNOPT's elastic trigger on large multipliers) and AKKT-type
stopping. None of these is needed to recover ALLINITC: the iteration m8 runs (unbounded lambda,
exact linearization) converges. What IS needed is that the step the SQP receives satisfies the
inexact-SQP condition. An outer-iteration stabilization is a separate, larger design (a merit
function in (x, lambda), a centre, a mu schedule) and is not indicated by these three cells.

## 5. Fix direction, measured (prototype, env-gated, NOT the library)

**Rule (prototype).** Under `converged_refinement`, at a kOptimal terminal point, the terminal
polish ALSO opens when an equality or working-inequality row's residual exceeds
`kappa * h_k * row_scale` (kappa = 0.1; h_k = the SQP's current infeasibility in the QP's units;
only when this is tighter than the QP's own feasibility_tol; floor 1e-15), read WITHOUT the
dual_mu|lambda| footprint allowance. The polish (existing code) re-solves the face with dual_mu = 0
and adopts the result only under its existing no-worse / strictly-better / feasibility rules. This
is the inexact-SQP condition `||c_k + J_k p|| <= kappa ||c_k||` (Byrd-Curtis-Nocedal) enforced
where the walk can enforce it, with the walk's own exact-face machinery.

**ALLINITC:** solved, both labels and 16/16 members (section 2). BRITGAS: still stalled (50) --
consistent with (e). CRESC100: unchanged (0 polishes).

**Recommended form: `depth0`** (table below): the rule on the main iteration only. Prototype
hooks: `$HVB_DATA/tmp/outer-exact/scr/diag3.patch` (env `HVEN_DIAG_POLISH_HREL=0.1`,
`HVEN_DIAG_POLISH_DEPTH0=1`; thread-local globals -- a measurement device, never library code).

**TRAIN 547 (`sweep-h01`, diag2 binary with `HVEN_DIAG_POLISH_HREL=0.1`) vs the candidate's own
rows (`walk-degen/nlp/sweep-k`) and vs m8 cc6717b33 (`ssn-start/review-fixes/sweep-after`):**
Two variants. `h01` applies the rule on every walk solve, restoration sub-solves included (each
sub-solve reads its own h); `depth0` only on the main iteration's solves (inside restoration the
rule is off). Status/iteration movers are every cell whose status or iteration count changed;
every other changed column is listed in the movers files.

| arm | solved of 547 | vs candidate (status) | vs m8 cc6717b33 (status) | status/iteration movers vs candidate |
|---|---|---|---|---|
| m8 cc6717b33 | 483 | -- | -- | -- |
| candidate a9ac2185b | 483 | -- | -4 / +4 (ALLINITC x2, BRITGAS, CRESC100 default lost; CRESC100 sqp-ipm/ssn, ACOPR57 sqp-qn, MSS1 sqp-qn gained) | -- |
| candidate + rule, `h01` | 484 | +2 (ALLINITC default / sqp-ipm), -1 (SAWPATH sqp-qn optimal 47 -> numerical_error 19) | -3 / +4 | 17 (`movers-h01-vs-cand.txt`) |
| candidate + rule, `depth0` | 485 | +2 (ALLINITC default / sqp-ipm), -0 | -2 / +4 (only BRITGAS and CRESC100 default lost: class (e), section 3) | 7 (`movers-d3-vs-cand.txt`) |

- How the `depth0` row is obtained: the `h01` sweep left 495 cells with every non-timing column
  equal to the candidate's rows -- the rule opened no polish there (an opened polish always moves
  `terminal_polish_solves` or `terminal_polish_adopted`) -- so it cannot act there under the
  narrower `depth0` either; the other 52 cells were re-run under `depth0` (`d3-chk/`).
- The binary is not a confound: the same 52 cells re-run on the diagnostic binary WITHOUT the env
  (`ctl-noenv/`) reproduce the candidate's rows in every non-timing column.
- SAWPATH sqp-qn under `h01`: the rule fires inside the restoration sub-solve of major 15 (a
  sub-solve is its own SQP with its own h); that sub-solve ends at a different point (h 0.034 vs
  4e-16) and the parent fails. Reproduced ALONE (`box-lane --exclusive`, `solo-*`): h01
  numerical_error 19, candidate optimal 47. Under `depth0`: optimal 43.
- `depth0` movers vs the candidate, every one: ALLINITC default / sqp-ipm (the mechanism, solved
  in 28); HS92 default / sqp-ipm (optimal both, 147 -> 114, same objective to 4e-8 relative);
  ALLINITC sqp-qn (failure both, 56 -> 39, now ending at the right point: f 30.4965513, h 1e-16);
  MESH sqp-qn (failure both); SAWPATH sqp-qn (optimal both, 47 -> 43). 45 more cells change only
  in polish / factorization / KKT-residual columns with status and iterations equal.
- Cost (`h01`, over the 546 cells both arms finished): terminal polish solves 4 527 -> 4 637
  (+2.4%), factorizations +2.9%, minors +2.4%, majors -1.8% -- trajectory changes dominate;
  the rule itself is one dual_mu = 0 face solve where it fires.
- The deadline cell MSS2 sqp-ipm stays at the deadline (both).

## 6. For the ruling

THE DESIGN (if adopted), and why it is not implemented here: it is not local. It needs (i) a
per-solve input from the SQP to the QP (the outer infeasibility, or a row-accuracy ceiling), i.e. a
new `QpSolveOverrides` field -- a public contract change -- that the D4QP dump format must record
for the harness to replay faithfully; (ii) the walk's polish trigger reading it; (iii) the SQP
setting it on the main iteration's walk solves (main, retry, SOC, elastic rungs) and NOT inside
restoration sub-solves (section 5: SAWPATH sqp-qn) -- each site must be defined; (iv) the options-layout pins, the dump format version,
and the harness replay. The prototype measures its effect; the contract is the settler's call.

Alternatives considered:
- QP-only, absolute threshold (polish any row past a fixed relative floor): works at 1e-14, fails
  at 1e-12 on ALLINITC -- the right threshold is the outer infeasibility, which the QP does not
  know. Rejected as fragile.
- Removing the dual_mu|lambda| footprint allowance from the row contract under converged
  refinement: does not reach ALLINITC (the residual 3.3e-12 is inside feas_tol = 1e-9 anyway).
- An SQP-side acceptance guard (refuse f-type when h_lin > h_k): not measured; it treats the
  symptom -- the QP answer would still be the wrong step for the model it came from.
- Outer-iteration stabilization (section 4): not indicated by these cells; a larger design.

**Verified:** majors 0-19 identical and the major-20 answers (dumps, harness judgement, trace
replay under m8's and the candidate's binaries); every intervention row (co-run cells); the
robustness members; the h_lin / pred_df / verdict sequences (traces); the CRESC100 creep in both
runs (traces). **Inferred:** that BRITGAS's and CRESC100's losses carry no further QP-level
mechanism (no single-major hand-off is possible on trajectories that differ from major 1); that
the restoration failures on CRESC100 x4/x5 are restoration-path issues; that the creep is
bounded only by f's lower bound under the funnel (not proved).

# The contract between the QP's terminal certificate and the SQP driver (diagnosis and design; 2026-12)

Branch `qp-cert-driver`, from `qp-terminal-enforce` 570ac227b (stage B of
`docs/notes/2026-12-qp-terminal-certificate.md`, which this note presumes). DIAGNOSIS AND DESIGN for
the ruling: **no solver behaviour is changed on this branch.** The only code is a measurement
prototype behind environment switches that are read nowhere else (`detail/qp/walk/cert_probe.h`;
unset = the stage-B build exactly). Evidence, scripts and per-cell outputs:
`$HVB_DATA/tmp/qp-cert-driver/` (README). Everything is marked measured, read (from the code) or
inferred.

## 0. The answer in brief

**Status: diagnosis and design (sections 0-6) closed; the ruled contract is IMPLEMENTED on branch
qp-cert-contract (section 7, with its evidence). Arm Final measured 486 solved / 0 lost on the
stage-A base; the implementation on m8 c28a08271 solves 489 against 487, 0 lost.**

- **The driver does not throw a refused main-QP step away**: `qp_failure_step` (default on) already
  judges it, but with the OLD multipliers, no SOC and no radius growth. Stage B's five losses come from
  the other consumers: an elastic rung that refuses (NET3 x3: ladder exhausted -> a restoration
  cycle), refusals inside the restoration phase (SAWPATH qn), and a refine_on_face refusal chain
  followed by stale-multiplier failure steps that slid along infeasibility (HS91 ipm). (Measured; read.)
- **The refused steps were mildly inexact and good**: on the base trajectory 105 of 156 gray walk rows
  are within 10x tau_P and all stationarity failures within 2.3x; the base accepted them about as often
  as any step, with actual/predicted reduction median 1.07. refine_on_face is different: 1,408 hidden
  refusals, its sign failures wrong-signed by the gradient's own size.
- **Using the uncertified walk point removes every loss**: kappa in {inf, 1e3, 1e2, 10} and the
  NLP-relative rule with eta = 0.1 all lose 0 base-solved cells; kappa = 10 solves 486 (base 484: + WATER
  ssn, ALLINITC ssn, both by refusing far-off refine_on_face answers); the quadratic forcing term loses
  HS91/HS92 ssn on a degenerate face near the solution. Every solved answer equals the base's to 1e-6
  (MSS1 qn improves). Second-order arms change nothing on TRAIN.
- **No QP false optimum leaked into a wrong NLP claim** (4 candidates, all correct against references);
  the NLP KKT test guards the claim but does not read sign(lambda_i) -- a conjunct to add.
- **Recommendation**: a distinct QP outcome `kInexact` (readings attached, multipliers kept; never
  kOptimal for a standalone user); ONE driver acceptance rule at every consumer site: accept iff every
  first-order reading is below one decade under the NLP's own tolerance (rho = 0.1 x the SQP
  tolerance; at defaults 1e-7 = 10 tau), a sign failure never; second order by curvature along the step
  with convexification as the fallback; add the lambda_i sign conjunct to the NLP test; do not design
  around gray rows (D2 removes the footprint).


## 1. What the driver does today with a QP that is not kOptimal (read, sqp_solver.cpp at 570ac227b)

The stage-B note says the driver "throws the step away". Read site by site, that is true of some
sites and not of the main QP.

| site | what consumes a non-kOptimal walk answer | what a certificate refusal costs there |
|---|---|---|
| main QP (`tag_qp_dump(..., "main")`) | `SqpOptions::qp_failure_step` (default **on**, `sqp_options.h:323`): the refused x is judged by the UNCHANGED strategy when its model predicts a decrease or it halves h. Accepted: committed with the **old multipliers kept** (`if (!mj.failure_step) st.lambda_i = mj.qs.lambda_i;`), no SOC, no radius growth. Otherwise: the retry ladder (shrink, cold, algebra, regularization; `choose_retry_rung`), then elastic at h > feas_tol, the trust-region floor, restoration, or `kFinishQpFailure`. | The step is used, the multipliers are not. TRAIN 547, base -> stage B: failure steps judged 1194 -> 1610, accepted 1060 -> 1472 (measured, `side.qp_failure_steps_*`). |
| elastic rung (`run_elastic_ladder`) | `if (qs_e.status != kOptimal) break;` and, with `elastic_last_optimal_rung` off (default), the ladder is unusable | Ladder exhausted -> restoration entry. This is NET3's loss (section 3.1). |
| SOC re-solve | used only when kOptimal | SOC skipped. |
| restoration sub-driver | the same code, inside the phase | as the main QP; SAWPATH's loss (3.1). |
| `refine_on_face` (SSN tier 3, IPQP tier 3) | returns false; the caller keeps its own (SSN / IPQP) answer or routes to the SSN warm grade and then the walk | No failure is counted anywhere (3.5). HS91's loss starts here. |

## 2. Prior art (papers, user guides, permissive source; no SNOPT, qpOASES or CasADi source read)

Retrieved for this note; items not confirmed from a primary source are marked.

**Production SQP codes and an unfinished QP.**

- **SNOPT** (Gill, Murray, Saunders, *SIAM Rev.* 47 (2005) section 6.3; *User's Guide for SNOPT 7*,
  2008, "Minor iterations limit", p. 78, and the major-log flags, section 8). Early QP termination
  is designed in, on Murray-Prieto: once a QP stationary point has been reached, "any subsequent
  point ... generated by a QP solver is suitable, provided that x̂k - xk is nonzero." At the minor
  limit "all nonbasic QP variables that have not yet moved are frozen ... and the reduced QP is
  solved to optimality ... to ensure that the terminated point gives a suitable direction for the
  linesearch." Tolerances: "SNOPT sets a loose but decreasing optimality tolerance for the early QPs
  (somewhat smaller than a measure of the current primal-dual infeasibility for (NP)) ... in the
  manner of inexact Newton methods." The major log flags such QPs (`t`, `T`, `w` weak solution);
  nonlinear feasibility is judged by the Major tolerance, "not by t". An infeasible or unbounded QP
  (or large multipliers) enters elastic mode.
- **acados** (BSD-2 source, `ocp_nlp_sqp.c`, `ocp_nlp_common.c`): a QP status of MAXITER is used as
  the step; every other non-success aborts with QP_FAILURE. Its adaptive QP tolerance is
  `max(safety x NLP_tol, min(reduction_factor x NLP_residual, 1e-2))` per KKT component, the
  inexact-Newton rule again.
- **blockSQP** (Janka, Kirches, Sager, Wächter, *Math. Prog. Comp.* 8 (2016), Algorithm 1; zlib
  source): a truncated qpOASES answer ("Maximum number of QP iterations exceeded ... just continue")
  goes to the filter line search; an SR1 QP whose reduced Hessian is not positive definite is
  re-solved with the convex block-BFGS Hessian (a convexification ladder, not a refusal).
- **NLPQLP** (Schittkowski, guide 4.2, 2015): QP-solver errors are IFAIL > 100; on an uphill search
  direction (IFAIL 2) the BFGS matrix is reset to rho x I and the step re-solved.
- **KNITRO active-set** (Byrd, Gould, Nocedal, Waltz, *Math. Prog.* B 100 (2004) sections 5-6): the EQP
  is solved inexactly (projected CG) by design; safety comes from a Cauchy step along the LP
  direction and a backtracking on the EQP segment until the model decreases. A bad step shrinks the
  trust region and is discarded.
- **IPOPT** (Wächter, Biegler, *Math. Prog.* 106 (2006) section 3.1): a step that cannot be computed
  even under heavy regularization goes directly to restoration.
- Unverified (sources not reached): filterSQP/bqpd's internal handling of a bqpd failure, WORHP,
  CasADi's documentation (a forum statement only: a QP failure raises unless `error_on_fail=false`).

**What the theory requires of an inexact QP step.**

| condition | what is bounded | by what | source |
|---|---|---|---|
| SMART Test I | the residuals (rho, r) of the primal-dual system | kappa x the NLP KKT residual at x_k, `\|\|(g + A'λ, c)\|\|`, plus a model reduction `Dm >= sigma pi max(\|\|c\|\|, \|\|r\|\| - \|\|c\|\|)` | Byrd, Curtis, Nocedal, *SIAM J. Optim.* 19 (2008), (3.2)-(3.3) |
| SMART Test II | linearized infeasibility r; dual residual rho | eps \|\|c\|\|; beta \|\|c\|\| (then the penalty is raised) | same, (3.5)-(3.7) |
| iSQO Test 1 (inequalities, active-set QP solver) | the QP's KKT residual at (d, y+) | kappa x max(NLP stationarity measure at mu, at 0) at x_k; multipliers bounded; model reduction `Dl >= theta \|\|d\|\|^2` | Curtis, Johnson, Robinson, Wächter, *SIAM J. Optim.* 24 (2014), (2.17)-(2.19) |
| iSQO convexification | `0.5 d'Hd` | `>= theta \|\|d\|\|^2`, else `H <- H + xi I` and re-solve | same, Algorithm 1 step 4 |
| inexact trust-region SQP | linearized-feasibility gain of the quasi-normal step; reduced-gradient error | `k1 \|\|C\|\| min(k2 \|\|C\|\|, Delta)`; `xi1 min(\|\|ĝ\|\|, Delta)` | Heinkenschloss, Vicente, *SIAM J. Optim.* 12 (2002), (3.4), (4.3) |
| filter trust-region SQP | normal step size; tangential model decrease | `k_usc theta`; Cauchy decrease `k_tmd chi min(chi/beta, Delta)` | Fletcher, Gould, Leyffer, Toint, Wächter, *SIAM J. Optim.* 13 (2002), (2.10), (2.15) |
| incomplete QP solution | the step from any QP stationary point p̂ | used as is when its multipliers are >= 0; otherwise p̂ + gamma d along a descent direction of a wrong-signed member; "to always use p̂ ... will not in general ensure convergence" | Murray, Prieto, SOL TR 93-3 (1993) (2.21)-(2.22); *SIAM J. Optim.* 5 (1995) |
| local rate | the perturbation of the Newton/SQP step | o(distance to the solution) | Izmailov, Solodov (perturbed SQP / inexact Josephy-Newton; **not reached in a primary source**, recorded from a secondary survey only) |

**What this says for hven.** Every production code above uses a QP answer that is not certified
optimal as a step, in one of two ways: a truncated answer with a known, bounded inexactness
(SNOPT's frozen reduced QP; acados and blockSQP's MAXITER), or an inexact solve whose tolerance is
tied to the current NLP residual (SNOPT's loose-but-decreasing minor tolerance; acados' adaptive
tolerance; the SMART and iSQO tests). The theory bounds the QP residual RELATIVE to the NLP's own
optimality measure at x_k, adds a model-reduction condition, and handles curvature by
convexification, not by refusal. No code surveyed lets an uncertified QP answer stand in for the
NLP's own termination test, and none reports a failed check as "optimal" to a standalone QP user
(the stage-A note, section 3).

## 3. Measurements

**Procedure.** One probe binary (`hven_bench_cell_probe`, the lane build of this branch) run in
several modes on TRAIN 547 (141 problems x default / sqp-qn / sqp-ssn / sqp-ipm). Co-run per CLAUDE.md
section 7: 4 processes pinned one per physical core of a box-lane lane, SMT siblings idle,
`MKL_NUM_THREADS=1`, 600 s per cell; statuses and counters only, no wall-clock. Every leg: 547 / 547
rows, 0 exception rows (the deadline cells are listed). Arms:

- **R** (`HVEN_CERT_MODE=read`): stage A, read and never act. **547 / 547 cells byte-identical** to the
  m8 base sweep (`qp-terminal-cert/b/nlp/sweep/base`) in status, iterations, factorizations,
  objective and the four KKT residuals (measured). This is the base.
- **E** (default mode): stage B. **547 / 547 identical** to the stage-B candidate sweep of round 2
  (measured; the same two deadline cells).
- **U** (`use`): stage B, but a refusal on row_gray / sign / stationarity / complementarity whose
  readings are within kappa of their tolerances (or, in Urel, within the NLP-relative rule of
  section 4.2) is returned **kOptimal with the failed reading attached**, so every consumer (main,
  SOC, elastic rung, restoration, refine_on_face) treats it as a step and the globalization judges it.
  The repairs, gray returns and releases of stage B run first, unchanged. row_structural, bound and
  cap refusals keep stage B's routes.
- **SOa / SOc**: the same for second_order_unverified only (SOa: always; SOc: iff x'Hx >= 0 along the
  returned point); first-order refusals as stage B.

In R, E and U each failing certificate decision is logged (`TCRD`: reason, P/S/D/C readings, the
tolerances, trusted, x'Hx) and joined to the driver row it belongs to (`ITER` marker at
`push_history`, matched 1:1 to the trace's iter events; `scripts/join.py`).

### 3.1 B.1: the refusal population, and what the base did with the same steps

**Two populations, not one.** Stage B's "222 refusals in 24 cells" are the walk's. The walk's are not
the larger set: `refine_on_face` refuses as well, and those refusals are counted nowhere the SQP can
see (3.5).

| arm | walk refusals (cells) | refine_on_face refusals (cells) | gray returns | re-solve adoptions | releases |
|---|---|---|---|---|---|
| E (stage B) | 225 (26) | 1,408 (19) | 252 | 41 | 4 |

(225 vs round 2's 222: the two deadline cells, whose counter sums round 2 could not read, are
included here.)

**How inexact the steps were.** Readings of every failing certificate on the BASE trajectory (arm R:
the base used every one of these answers as an optimal QP). Ratio = the worst reading over its
tolerance (tau_P = tau_S = 1e-8, tau_C = 1e-7 at the SQP's QP options).

| population | reason | n | <=2x | 2-10x | 10-100x | 100-1e3x | >1e3x | max |
|---|---|---|---|---|---|---|---|---|
| walk, base | row_gray | 156 | 49 | 56 | 39 | 9 | 3 | 3.5e7 |
| | second_order (first order exact) | 48 | -- | -- | -- | -- | -- | (readings <= 0.06x) |
| | complementarity | 12 | 1 | 1 | 3 | 4 | 3 | 1.5e5 |
| | stationarity | 3 | 2 | 1 | 0 | 0 | 0 | 2.3 |
| refine_on_face, base | row_gray | 1,096 | 7 | 25 | 915 | 149 | 0 | 393 |
| | sign | 271 | 1 | 0 | 0 | 0 | 270 | 1.2e8 |
| | row_structural | 3 | | | | | 3 | 7.7e5 |
| walk, stage-B refusals | row_gray 174+15 rung, second_order 33, stationarity 3 | | | | | | | |
| refine_on_face, stage-B refusals | row_gray 1,377, sign 26, row_structural 5 | | | | | | | |

- The walk population is **mildly inexact**: 105 of 156 gray rows within 10x, 144 within 100x; every
  stationarity failure within 2.3x. The second-order failures are first-order exact (worst reading
  0.06x).
- The refine_on_face population is **not mildly inexact**: its sign failures are wrong-signed face
  prices of the order of the gradient (median reading 0.86 of the data scale, i.e. 1e8x tau_D): the
  SSN / IPQP tier identified a wrong face and the face solve priced it honestly. Its gray rows sit at
  10-400x.

**What the base did with those steps** (arm R, the driver row each reading belongs to; walk readings):

| reason, site | rows | accept_f | accept_h | reject | restore |
|---|---|---|---|---|---|
| row_gray, main | 88 | 18 | 40 | 30 | 0 |
| row_gray, elastic rung | 49 | 25 | 2 | 1 | 21 |
| row_gray, SOC | 19 | 1 | 0 | 18 | 0 |
| second_order, main | 38 | 12 | 12 | 14 | 0 |
| complementarity, main / rung | 8 / 4 | 8 / 0 | 0 / 4 | 0 | 0 |
| stationarity, main | 3 | 1 | 1 | 1 | 0 |
| all base rows (reference) | 20,717 | 10,291 | 4,919 | 4,605 | 184 |

(A rung or SOC reading belongs to the major's row, so its verdict is the major's, not the
subproblem's alone; SOC rows read "reject" when the SOC trial was the rejected one.)

- On the main QP, the uncertified steps were accepted about as often as steps in general (row_gray 66 %,
  second order 63 %, complementarity 8 / 8; all rows 74 %).
- Accepted objective-type steps with a predicted decrease (44): actual / predicted reduction median
  **1.07**, 89 % at or above 0.1 (measured). They were good steps in practice: the model predicted
  them as well as it predicts certified ones.
- On the refine_on_face population the base adopted the tier-3 answer and the major was accepted on
  1,211 of 1,370 rows.

**The five lost cells** (arm R vs arm E, each first refusal on the shared trajectory prefix; all five
reproduced solo in round 2):

| cell | where | ratio | base | stage B |
|---|---|---|---|---|
| NET3 default / ssn / ipm | elastic rungs 0-6 of major 8, row_gray | 8.6 | accept_f, predicted 48,183, actual 48,305 | 16 gray returns, then the rung refuses -> ladder exhausted -> restoration; the restoration/elastic cycle repeats 9 times; then second_order at major 11 (x'Hx = 0.068 > 0), row_gray 34x at 22, 4.3x on a rung at 37; restoration refused at 50 -> numerical_error |
| SAWPATH sqp-qn | restoration sub-driver majors 4, 5, 6 (main), row_gray | 1.2, 3.8, 4.4 | major 4 accept_h, h 5.73 -> 3e-10 | refused; failure steps; then stationarity 2.1x at 44 -> numerical_error |
| HS91 sqp-ipm | 35 refine_on_face gray rows on the base path (median 74x), then the walk | 4-79 (rof); 36-109 (walk) | rof answers adopted; base optimal at major 62 | 39 rof refusals (the tier's own answers kept), then 4 walk refusals in a row at majors 58-61; two of them were taken as failure steps (old multipliers) and walked f from 1.36266 to 1.36190 while h rose to 7.3e-7 (an infeasible slide inside the funnel); numerical_error |

So the losses are: an elastic rung that cannot be uncertified (NET3), steps inside the restoration
phase (SAWPATH), and the failure-step route's stale multipliers plus a tier-3 refusal chain (HS91).
In each the base step was a good one (NET3, SAWPATH) or the answer the base reached was correct (HS91).

### 3.2 B.2: the counterfactual arms (driver USES the uncertified point)

All arms against R (the base). "Solved" = optimal + acceptable; iterations are summed over the cells
solved in both. The deadline column counts cells at the 600 s cap (sqp-ipm MSS2 in every use arm: a
base numerical_error; sqp-qn YORKNET in E, SOa, SOc: a base numerical_error).

| arm | rule | solved | lost vs base | gained vs base | iterations | QP numerical exits | walk uses / refusals | rof uses / refusals |
|---|---|---|---|---|---|---|---|---|
| R (base) | read only | 484 | -- | -- | 10,729 | 1,173 | -- | -- |
| E (stage B) | refuse | 481 | **5**: NET3 x3, SAWPATH qn, HS91 ipm | 2: ALLINITC ssn, WATER ssn | 10,592 -> 10,503 | 1,385 | 0 / 225 | 0 / 1,408 |
| Uinf | FO, kappa = inf | 484 | 0 | 0 (MSS1 qn acceptable -> optimal) | 10,729 -> 10,767 | 1,205 | 71 / 31 | 1,375 / 4 |
| U1e3 | FO, kappa = 1e3 | 485 | 0 | WATER ssn | -> 10,767 | 1,208 | 69 / 35 | 1,104 / 30 |
| U1e2 | FO, kappa = 1e2 | 485 | 0 | WATER ssn | -> 10,763 | 1,221 | 60 / 57 | 982 / 176 |
| **U10** | FO, kappa = 10 | **486** | **0** | ALLINITC ssn, WATER ssn | -> 10,770 | 1,376 | 38 / 202 | 30 / 1,400 |
| Urel | FO, r <= max(tau, 0.1 Theta_k) | 484 | 0 | 0 | -> 10,767 | 1,205 | 71 / 31 | 1,374 / 5 |
| Uq | FO, r <= max(tau, min(0.1, Theta_k) Theta_k) | 482 | **2**: HS91 ssn, HS92 ssn | 0 | 10,544 -> 10,583 | 1,205 | 71 / 31 | 545 / 1,479 |
| SOa | SO accept (FO refused) | 481 | 5 (as E) | 2 (as E) | 10,592 -> 10,480 | 1,206 | 32 SO / 38 | 0 / 1,408 |
| SOc | SO iff x'Hx >= 0 (FO refused) | 481 | 5 (as E) | 2 (as E) | 10,592 -> 10,500 | 1,386 | 27 SO (10 refused) / 205 | 0 / 1,408 |
| RecQ | Uq + SOc | 482 | 2 (as Uq) | 0 | 10,544 -> 10,631 | 1,203 | 94 / 9 | 545 / 1,479 |
| RecL | Urel + SOc | 484 | 0 | 0 | -> 10,815 | | | |
| Rec | Urel + sign never accepted + SOc | 485 (484 optimal) | 0 | WATER ssn | 10,729 -> 10,815 | 1,203 | 94 / 9 | 1,104 / 30 |
| Final | kappa = 10 + sign never accepted + SOc (the recommended rule, 4.2) | **486** (484 optimal) | **0** | ALLINITC ssn, WATER ssn | 10,729 -> 10,803 | 1,368 | 47 / 176 | 30 / 1,400 |

Measured, and what it means:

- **Using the uncertified walk point removes every stage-B loss.** Every FO arm with kappa >= 10, and
  the NLP-relative rule with a constant forcing term (Urel), loses no base-solved cell; all five losses
  come back (NET3 x3 through the elastic rung at 8.6x; SAWPATH through restoration steps at 1.2-4.4x;
  HS91 ipm). The second-order arms alone recover none of them: the losses are first-order refusals.
- **Every solved answer is the base's.** In every arm, every cell solved in both has the base's
  objective to 1e-6 relative except sqp-qn MSS1, which improves from acceptable at -15.0000003 to
  optimal at -16.0000000. No arm produced a different NLP answer.
- **The size of the defect the walk population needs is small.** U10 accepts only 38 walk points
  (and refuses 202) yet recovers all five; the losses' own ratios are 1.2-8.6x (HS91 ipm recovers on a
  different path). Accepting the rest (Uinf: 71) adds nothing.
- **refine_on_face is where the arms differ.** Its refusal is not a failure (the tier's own answer
  stands), and the two base-unsolved cells stage B happens to gain (ALLINITC ssn, WATER ssn) are
  gained by REFUSING face answers that are far off (gray rows 17-570x, face prices wrong-signed by
  9e7x); kappa = 10 keeps both gains. Conversely a rule too strict near a solution loses: Uq refuses
  HS91 / HS92 ssn's face answer at Theta_k = 5.5e-6 (a gray row of 77x the tolerance, the same
  value at every major) and the solve stalls to max_iter where the base adopted it and converged.
  Those faces are degenerate (HS91/92's restoration faces carry dependent rows): this is the
  regularization footprint of section 4.5, which no forcing term can remove before D2.
- **No uncertified walk exit on TRAIN occurs near a solution:** at every one Theta_k >= 0.44 (median
  1.0e3; arm Urel logs Theta_k). Refine_on_face exits occur down to Theta_k = 8e-4, second-order ones
  down to 1.1e-6 (STEENBRE ipm).
- Cost: iterations +0.4 % (Uinf, U10, Urel) on the cells solved in both; QP numerical exits back near the
  base (1,205) when walk points are used, near stage B (1,376) under kappa = 10.
- Second order: SOa and SOc change no solved count. 8 of SOa's 32 accepted points have negative
  curvature along themselves; SOc refuses 10 and accepts 27.


### 3.3 B.3: do QP false optima leak into wrong NLP claims?

On the base (arm R), 484 cells end optimal or acceptable. In **4** of them the QP of the LAST accepted
step failed its certificate reading (no other leak point exists: the NLP's terminal multipliers come
from that QP, or from an earlier one through a failure step):

| cell | final QP's reading | NLP answer | reference | verdict |
|---|---|---|---|---|
| sqp-qn MSS1 | row_gray 1.6x | acceptable, f = -15.0000003, stationarity 4.8e-3 | none in the IPOPT rows; the U arms reach optimal at f = -16.0000000 | labelled acceptable (not optimal): honest, and not the best point |
| sqp-ipm STEENBRB | second_order (first order exact) | optimal, 9075.8553755 | IPOPT 9075.8553866 (rel 1.2e-9) | correct |
| sqp-ipm STEENBRE | second_order | optimal, 27459.163, KKT 2.8e-10, feasible | default/ssn: 27464.971; no IPOPT row | a lower KKT point (a different local minimum), not a wrong claim |
| sqp-ipm HS108 | refine_on_face sign 1.96x | optimal, -0.8660255914, ineq violation 2.2e-7 | Hock-Schittkowski f* = -0.8660254038; sqp-qn reaches it exactly; IPOPT -0.6749814 (another local minimum) | correct to the feasibility tolerance |

**No QP false optimum leaked into a wrong NLP claim on TRAIN** (measured against the references
available). The guard is the NLP's own test at the iterate: `evaluate_kkt_over` reads stationarity of
grad L with the bound multipliers' signs enforced through the activity test, feasibility (rows and
box), and complementarity |λ_i c_i| (`mj.converged`, sqp_solver.cpp ~9442), on the multipliers the
driver holds. A wrong price fails stationarity or complementarity there. **One gap, read in the
code: the test does not read the sign of λ_i** (an inequality multiplier < 0 on an active row passes
all three conjuncts). Today the walk's sign half refuses wrong signs past tolerance before they reach
the driver, and refine_on_face's wrong signs were adopted by the base (ssn_refine_neg_duals counts
them) -- so the NLP sign conjunct is needed the moment any uncertified multiplier is adopted
(section 4.4).

### 3.4 B.4: the 26 failing tests under the proposed contract

Each test was re-run under each probe mode (`tests-out/`). In read mode all 26 pass, so the probe's
read mode reproduces the base at test level too (measured).

| tests | what the pin holds | mechanism (logged) | pass under U (kappa 1e3) / SOa | disposition under the contract |
|---|---|---|---|---|
| QpE2WorkingSet SteenbrbRestorationQp4/5/6; QpPlatformRetake CoupledScaledFixture (6 scales), YorknetQp26; QpYrkRefusedExchange Qp26 Border/Refactorize (7 tests) | kOptimal on a nonconvex face | second_order_unverified after the one re-read (12 refusals; first order exact, readings <= 6e-14; x'Hx 6e-5..1.15 > 0) | pass under SOa | **The point is valid; the label is not.** QP level: re-pin to the uncertified status with reason second_order_unverified (4.1). SQP level they are usable steps. |
| QpWa1AscentFootprint SyntheticRide | kOptimal | row_gray 1.92e-8 (1.9x) | pass | inexact but usable: re-pin to the uncertified status. |
| QpWalkDegen StrictRowCertificateRefusesLewispolsFalseOptimum | kOptimal on LEWISPOL | row_gray 5.8e-7 (58x): the stage-A note's LEWISPOL false optimum | passes under U only because the prototype labels it kOptimal | **pinned a wrong answer**: re-pin to uncertified (standalone) -- never kOptimal. |
| Threads.ZeroLeavesEveryFactor; SqpSolverRestorationSeed x6; F7ColdScaleSmoke x2; CorpusTask6bPhaseB | NLP-level behaviour (a hot handle at the exit; restoration seed offers and counts; sign-sweep repairs; the shipped kSsn counts) | walk row_gray refusals and refine_on_face sign refusals | **all pass under U (kappa 1e3)** | pins remain valid: the steps they exercise are inexact-but-usable under the contract. |
| QpCertificateSign.WrongSignInsideTheRelativeTolerance | exported z = the presented (-2.5e-9, -5) | no failure: the certified exit exports the re-priced z = (5, -5), the KKT multipliers at x = (0, 0, 0.5) (read: step 0 prices z = Hx + g on pinned columns) | fails in every mode but read | the pin held a presentation artifact; re-pin to the re-priced values (the property -- certified, not refused -- holds). |
| QpDegeneracyArm.CertificateToleratesABoundViolation... | x returned bit-for-bit off its box (v = margin/2, margin) | `repaired` r0 = bound, 16 of 16 cases: the face re-solve's x lies on the box and is adopted | fails in every mode but read | the pin held an off-box point as kOptimal, which tau_P forbids; re-pin to the repaired x. |
| QpWitnessSeam C2Guard, FX3 | x = the presented (0.5 + 1.01e-8, 0.5 - 1.01e-8) | `repaired` r0 = stationarity, 4 of 4 (the presented point is 1.01x tau_S by construction) | fails in every mode but read | the old gate certified a point the ruled S reading refuses; re-pin to the repaired (exact) point. |
| B1Gate.TheWatchdogRestore... | the solve ends kIterationLimit | major 0's QP certified x = 0 with λ_i = 1e6 on a row 8e-7 slack: complementarity reading 0.80 (8e6x tau_C), a **QP false optimum**; stage B releases the row, the walk moves, the solve converges in 14 rows (NLP complementarity 1.1e-12; the problem's KKT point is unique) | fails under U too (the release precedes any use) | **pinned a wrong answer**: the kIterationLimit was the consequence of the false optimum. The test's property (the refused triple is never certified) still holds; re-pin kOptimal at x* = eps. |
| HsSweepCorpus.Corpus, Hs15WarmKdOffWithTheFailedSubproblemStep | HS10 warm 28/42, HS15 22/29 majors, 3355 minors | 12 `repaired` r0 = complementarity at main QPs (priced slack rows repaired by the re-solve) -> HS10 26/40, HS15 21/28, 3343 minors | fail under U too | trajectory pins moved by a repair that makes the QP answer correct: re-derive (fewer majors). |
| SqpSolverAdaptiveMu.MuScheduleIsQuantizedAndMonotoneDenseArm (Debug only) | Debug sees one mu decade drop | major 9's QP: row_gray 4.9e-8 (4.9x, the mu footprint) on the base; stage B's re-solve repairs it to an exact row, so the footprint the schedule reacts to is gone and mu holds -- as it already does in Release | -- | a Debug-only artifact of the footprint: the premise becomes "no drop" on both builds. |

Summary: of the 26 (+1 Debug): **8** QP-level pins hold valid points that must carry the uncertified
label (7 second order, Wa1); **10** NLP-level pins remain valid unchanged once the driver uses
uncertified steps (Threads, RestorationSeed x6, F7 x2, CorpusTask6b); **2** pinned a wrong answer
(LEWISPOL's kOptimal; B1Gate's kIterationLimit, the consequence of a QP false optimum); **6** pin values
a repair made correct (CertificateSign, DegeneracyArm, C2Guard, FX3, HsSweepCorpus x2); AdaptiveMu's
Debug premise was a footprint artifact.

### 3.5 B.5: refine_on_face refusals are not in the SQP-visible counters (confirmed by reading)

- `refine_on_face` counts its reading into the refined solution's own `QpCounters`
  (`count_terminal_certificate(out.counters, ...)`, `++out.counters.terminal_cert_refusals` on a
  refusal, walk_engine.cpp).
- Its three SQP callers (SSN tier 3, sqp_solver.cpp ~6129; IPQP tier 3, ~6482; the SSN warm grade,
  ~12000) fold only a hand-listed set of fields (factorizations, eqp_*, optimal_row_gray_exits, the
  sparse/dense retake fields; `charge_refused_face_refinement` and the inline lists). On acceptance
  `refined.counters` is then **overwritten** by the tier's own counters before the swap. No
  `terminal_cert_*` field exists in `SqpCounters` at all.
- So round 2's per-cell sums (an observation patch summing the walk-site QpCounters) could not see
  them: HS91's sums read row_gray 7 = 4 refusals + 3 gray returns, all walk, against the 39
  refine_on_face refusals it printed (measured in round 2's stderr; 1,408 such refusals in 19 cells on
  TRAIN, arm E).

## 4. Options and design

### 4.1 The QP status vocabulary (what a standalone user sees, and what the driver sees)

**Option S1: one status, kNumericalError, reason attached (stage B as built).** Honest for the
standalone user, but it merges two different things: "no usable answer" (a factorization that failed,
a point off its box, a structural row) and "an answer with a known, bounded defect". The driver
cannot tell them apart without decoding a detail reason, the multipliers are cleared, and every
consumer then treats a gray row of 1.2x like a broken solve. This is what lost the five cells.

**Option S2: kOptimal with a flag.** Rejected: it is exactly the false claim the certificate exists
to remove; a standalone user reading the status would be misled, and every consumer that reads the
status alone (several do, section 1) would silently treat an uncertified answer as certified.

**Option S3 (recommended): a distinct outcome, "stopped at an uncertified point, readings
attached".**

- `kOptimal`: certified (P, S, D, C, the cap, and a trusted second order on nonconvex H). Unchanged.
- **New `kInexact`**: the walk ended at ITS OWN answer -- a finite point in the effective box, a
  stationary point of its final working face, with that face's multipliers -- and after the bounded
  repairs of stage B the certificate still fails with reason row_gray, sign, stationarity,
  complementarity or second_order_unverified. The multipliers are KEPT (they are the ones the
  readings were taken on), and the reading is part of the result.
- `kNumericalError`: no usable answer, and the three reasons whose point is not a step of the
  subproblem: row_structural (the routes of SDL-6 stay), bound (off the box), cap (the inexact-SQP
  row condition the caller handed in was violated). Multipliers cleared, as today.
- `kInfeasible`, `kIterationLimit`: unchanged.

A standalone QP user sees `kInexact` and the readings, never `kOptimal`, for every point the
certificate refuses -- the convention of OSQP (`SOLVED_INACCURATE`), Gurobi (`SUBOPTIMAL`), CPLEX
(`OPTIMAL_INFEAS`), and of SQOPT's "weak minimizer" exit for the second-order case.

**Proposed public names (for the ruling; nothing public is added on this branch):**
`QpStatus::kInexact`; `QpCertificateReason` (public mirror of `detail::QpCertificateRefusal`:
kNone, kRowGray, kSign, kStationarity, kComplementarity, kSecondOrderUnverified, and for
kNumericalError kRowStructural, kBound, kRowAccuracyCap); `QpCertificateReport { reason; row; bound;
stationarity; sign; complementarity; tau_p; tau_s; tau_c; inertia_trusted; }` on `QpSolution`.
Alternatives for the status name: `kUncertified`, `kOptimalInaccurate`.

`refine_on_face` returns the same outcome to its callers instead of `false` (its caller then decides
with the rule below whether the face answer or its own tier answer is the step).

### 4.2 The driver's acceptance rule for a kInexact step

**Option A1: never use it** (stage B). Measured: 5 solved cells lost (arm E).

**Option A2: an absolute bound, every reading <= kappa x its tolerance.** Measured with kappa = inf,
1e3, 1e2, 10 (section 3.2). It is a tolerance fudge: it ties the step's acceptability to the QP's
own tolerance, which has no relation to how inexact a step the NLP can afford at x_k. At kappa = inf
it accepts refine_on_face face prices wrong-signed by the gradient's own size (WATER, DALLASM); at
small kappa it refuses mildly gray steps far from any solution, where the NLP needs only a descent
step.

**Option A3 (recommended): the inexact-SQP rule -- the QP's residual bounded relative to the NLP's
own optimality measure at x_k.** At every consumer site (main, SOC, elastic rung, restoration
sub-driver, refine_on_face), through ONE driver function:

    accept a kInexact answer as a step candidate iff
        every first-order reading r_X <= max(tau_X, eta_k * Theta_k),  X in {P, S, D, C},
    where Theta_k = max(stationarity, feasibility, complementarity) of the NLP at x_k
          (engine units, the quantities mj.converged reads) and
          eta_k   = min(eta_max, Theta_k), eta_max = 0.1 (a forcing term that vanishes as
          Theta_k -> 0)

- This is the iSQO termination test (Curtis-Johnson-Robinson-Wächter 2014, (2.17): the QP residual
  <= kappa x the NLP stationarity measure at x_k) and SMART Test I (Byrd-Curtis-Nocedal 2008, (3.3)),
  with the forcing term of inexact Newton methods (eta_k -> 0 gives the o(distance) perturbation the
  local superlinear rate needs; the Izmailov-Solodov condition, secondary source only). In practice
  it is SNOPT's "loose but decreasing" minor tolerance and acados' adaptive QP tolerance, applied
  after the fact to a reading the walk already took.
- Near a solution (Theta_k <= tau / eta_max) it collapses to the certificate itself: the final
  steps must be certified. Far from one it accepts what the NLP can afford.
- Model reduction is NOT added as a new test: the funnel already judges every step on predicted vs
  actual reduction (and refuses an f-type step with no predicted decrease); measured, the base's
  accepted uncertified steps had actual/predicted median 1.07 (section 3.1).
- A step accepted this way is an ORDINARY step: its multipliers are adopted, SOC and radius growth
  are allowed, and the row records `qp_status = inexact` with the reason (a counter per reason).
- **When the rule is not met:** today's failure route, unchanged -- the failure step with the old
  multipliers (Murray-Prieto: a QP stationary point is a usable direction only with its sign
  repaired), the retry ladder, elastic, restoration. For an elastic rung, a kInexact rung that fails
  the rule ends the ladder as a non-optimal rung does today.
- What is measured of it: Urel (eta_k = 0.1) and Uq (eta_k = min(0.1, Theta_k)), section 3.2. On
  TRAIN every uncertified WALK exit occurred at Theta_k >= 0.44 (median 1e3), so the rule accepts all
  of them; refine_on_face exits occur down to Theta_k = 8e-4, where the quadratic forcing term starts
  to refuse (829 of 1,374).


**REVISED RECOMMENDATION AFTER THE ARMS (supersedes the eta_k form above as the rule to implement
first):** accept a kInexact answer iff every first-order reading r_X <= max(tau_X, rho_X) with
rho_X = 0.1 x the SQP's own tolerance for the matching NLP measure (optimality_tol for S, feasibility_tol
for P and C; at the defaults rho = 1e-7 = 10 tau: arm U10), and never on reason sign (Murray-Prieto:
a stationary point with a wrong-signed multiplier is not a usable direction unrepaired).
- Why it is not a tolerance fudge: it is the stage-A invariant `kCert x qp_tol <= sqp_tol / 10` carried
  from "certified" to "usable" -- a defect a decade under the NLP's own resolution cannot be seen by,
  or change, any NLP test; and because Theta_k > tol at every non-terminal iterate, rho <= 0.1 Theta_k,
  so the rule is a SUBSET of iSQO Test 1 / SMART Test I with kappa = 0.1 (it inherits their global
  convergence argument, with the funnel supplying model reduction).
- Measured: U10 (this bound without the sign clause, SO refused) solves 486, loses 0; the package with
  the sign clause and SOc is arm Final: 486 solved (484 optimal), loses 0, gains ALLINITC ssn and WATER ssn,
  iterations 10,729 -> 10,803.
- The far-field allowance eta Theta_k (Urel) is measured equal to the base (484) but forfeits the two
  refine_on_face gains; the superlinear form (Uq) loses 2 before D2. Both are held for re-measurement
  after D2.
- Units caveat (an implementation item): the readings are relative to row / data scales, Theta_k and the
  SQP tolerances are in engine units; the measured arms compare them directly.

**Option A4: accept kInexact only at the main QP (extend the existing failure step to keep the
multipliers).** Not recommended: two of the five losses are at other sites (elastic rung: NET3;
restoration: SAWPATH), and the multipliers the failure step keeps are stale by construction.

### 4.3 Curvature when the inertia verdict is untrusted

The walk keeps stage B's one fresh inertia re-read. If it still does not read kOk, the answer is
`kInexact(second_order_unverified)`: first order holds (worst reading 0.06x on the base population).
The driver then needs what the theory asks for, curvature along the step, not on the whole face:

- **Recommended:** accept iff `d'Hd >= theta_c ||d||^2` along the returned step (iSQO Algorithm 1
  step 4; BCN 2010's tangential condition), theta_c = 0 in the measured arm (SOc). Otherwise
  CONVEXIFY rather than refuse: re-solve with `H + xi I` (the regularized restart the driver already
  owns for a trusted kWrong, and blockSQP's fallback to a convex Hessian), never a plain failure.
- Measured: of the 48 base second-order failures, 12 have d'Hd < 0 along the returned point
  (8 of 32 under SOa); SOa (accept all) and SOc (curvature test, refuse otherwise) change no solved
  count on TRAIN against stage B (section 3.2). The convexification fallback was NOT measured.
- Not recommended: accepting on first order alone (8 accepted steps had negative curvature along
  themselves), or refusing (stage B; the SQP has a better response than a failure).

### 4.4 Termination: what guards the NLP's final claim

- **Today:** the NLP KKT test at the iterate (`mj.converged`: stationarity of grad L with the bound
  multipliers' signs enforced, feasibility, complementarity |λ_i c_i|), on the multipliers the
  driver holds. It does not read the QP's certificate, and it should not have to: a first-order
  claim about the NLP is checkable at the NLP's own point.
- **Evidence (3.3):** in 4 of 484 solved base cells the final step's QP failed its certificate; none of
  the four NLP answers is wrong against the available references.
- **The gap:** the test does not read sign(λ_i). Under the recommended contract uncertified
  multipliers (reason sign within the rule) can reach the driver, so the implementation adds the
  conjunct `min_j λ_i(j) >= -optimality_tol` (engine units, the same tolerance as stationarity) to
  `mj.converged`. With it, the NLP's claim is self-certifying on every first-order condition and
  the QP's certificate is not needed for it.
- **Not recommended:** requiring the final QP to be certified (B.3 found no leak to guard against,
  and near a solution the rule of 4.2 already forces certified steps).

### 4.5 Interaction with the independence fix (D2, branch qp-indep / qp-degen note section 5.2)

- **row_gray is the regularization footprint** `mu |lambda_j|` on a working row (stage-A note 1.4);
  it is large where multipliers are large and non-unique, i.e. on dependent working sets (MSS1,
  QCAPRI: 1e6 prices). D2 certifies independence and then solves at mu = 0, which removes the
  footprint on every independent face. So the gray-row refusals -- 156 of the 219 failing walk
  readings and 1,096 of the 1,370 refine_on_face readings on the base trajectory -- should largely
  disappear with D2 (inferred; not measured here: D2 is not implemented).
- Therefore do NOT design around gray rows: no raise of tau_P, no gray-specific kappa, no tuning of
  kGrayReturnBudget for the driver's sake. The acceptance rule of 4.2 is reason-agnostic, which is
  why it survives D2 unchanged.
- **What D2 does not touch:** refine_on_face's sign failures (wrong-signed face prices of the order of
  the gradient, 271 on the base trajectory): these are faces the SSN / IPQP tier mis-identified, not
  a dependent-row artifact. The rule refuses them near a solution and the tier's own answer stands,
  as stage B does; far from a solution they are steps like any other. Also untouched: the
  complementarity and stationarity readings (12 and 3 on the base trajectory) and second order.
- Ordering: the contract (4.1-4.4) can land before or after D2; landing it first removes stage B's NLP
  cost immediately, and D2 then shrinks the kInexact population, which is how its effect should be
  measured (kInexact counts per reason, before vs after).


## 5. Pre-registered criteria for an implementation round

Pre-registered for the implementation round (status vocabulary 4.1, rule 4.2 as revised, curvature
4.3, sign conjunct 4.4); all co-run per CLAUDE.md section 7, any deviation re-run alone:

1. **QP harness** (A default, A sqp-qn, MM; base and on arms, against the stage-B passes): zero
   FALSE_OPTIMAL and zero FALSE_INFEASIBLE; every stage-B refusal that the rule would accept reported as
   kInexact with its reason, none as kOptimal; class counts otherwise identical to stage B.
2. **NLP TRAIN 547** against the m8 base: no solved-cell loss (every co-run loss re-run alone under
   `box-lane --exclusive` before it counts); every solved objective equal to the base's to 1e-6 unless
   better and explained; iterations on cells solved in both within +2 % of the base; kInexact steps
   counted per reason and per site. Target from the arms: >= 484 solved, expected 486 (U10).
3. **The sign conjunct**: zero TRAIN status changes from it alone (measured as its own leg), else
   each change explained. *Measured (review round, section 7.1): zero movers between the head and
   the R3-off build.*
4. **Tests**: the dispositions of section 3.4 applied as declared re-pins (no silent pin change); the
   7 second-order and Wa1 QP pins re-pinned to kInexact; LEWISPOL and B1Gate re-pinned as corrected
   wrong answers; the 10 NLP-level pins pass unchanged; the 6 repaired-value pins and AdaptiveMu's
   Debug premise re-derived.
5. **refine_on_face counters** folded into SqpCounters (B.5) before any of the above is read.
6. After D2 lands: re-measure the kInexact population per reason, and the Urel / Uq forms.


## 6. Measured, read, inferred; not done

**Measured:** every table in section 3 (arms, readings, verdicts, B.3 references, B.4 test runs per
mode, the Debug AdaptiveMu run); the identity of the probe's read and enforce modes with the base and
stage-B sweeps (547/547 each) and with the base at test level (26/26 pass in read mode).

**Read (code):** section 1 (what each consumer does), B.5, the NLP test's conjuncts and the missing sign
conjunct, the B.4 mechanisms (confirmed by the logged certificate actions).

**Inferred:** that D2 removes most gray-row readings (4.5); that the convexification fallback of 4.3
performs (not measured); the theory's applicability to this driver's funnel (cited, not proved here).

**At hand-back:** arms Rec and Final (section 3.2) are measured and lose nothing, so no solo `--exclusive`
re-run of a loss was needed (sqp-ipm MSS2 is at the 600 s co-run cap in the use arms; see the MSS2 solo
result in section 7.1). Removal of the scratch test trees `$HVB_DATA/tmp/qp-cert-driver/build-{Release,Debug}`
is the one item left.

**Not done:** HOLDOUT; a Mac build; the exact-step (converged_refinement) NLP labels; a harness pass of
the use modes at QP level (the status split changes only the label, not the walk).


## 7. The implementation (branch qp-cert-contract, from m8 c28a08271) and its evidence

**Rulings implemented** (owner, 2026-12-10): (1) `QpStatus::kInexact` -- the walk's own answer kept
with its multipliers and reading when the certificate still fails after stage B's repairs on a gray
row, a sign, stationarity, complementarity or an unverified second order; structural row, bound and
cap stay `kNumericalError`; `refine_on_face` returns the same outcome. (2) One acceptance function,
`detail::qp_inexact_verdict` (`detail/sqp/qp_inexact_acceptance.h`), at every consumer: accept iff every
first-order reading <= max(tau_X, 0.1 x the SQP tolerance) -- rows against `feasibility_tol`,
stationarity, signs and complementarity against `optimality_tol` (the NLP's own complementarity
tolerance; owner-accepted) -- never on reason sign, and x'Hx >= 0 whenever the second order is
unverified (any reason; owner-accepted). Accepted = an ordinary step; refused = stage B's failed
subproblem, the walk's bound exports taken back (owner ruling: the next warm seed is stage B's).
(3) Stage B's single inertia re-read, no convexification. (4) No NLP sign conjunct
(*superseded in the review round, section 7.1: the conjunct is added, always on*). (5) Commit (a)
first: `SqpCounters::terminal_cert` folds every reading, refine_on_face's included -- trajectory
neutral, proven on ctest Release: the merge base and (a) fail the same 24 tests (stage B's), and the
three new fold tests pass. Under the exact-step option (`converged_refinement`, off in the SQP) a
kInexact walk triggers the one-step fallback as the refusal did; only a verdict is adopted.

**NLP, TRAIN 547** (co-run per CLAUDE.md section 7: 4 processes pinned one per physical core of a
box lane, SMT siblings idle, `MKL_NUM_THREADS=1`, 600 s per cell; statuses and counters only), m8
c28a08271 vs the branch: solved 487 -> **489**, optimal 485 -> 487, **0 lost**; gained sqp-ssn
ALLINITC (max_iter -> acceptable, f 30.4636 -> 30.4730) and sqp-ssn WATER (max_iter -> optimal, same
f to 7e-16) -- the two refine_on_face gains arm U10/Final predicted; iterations on the 487 cells solved
in both 10,870 -> 10,898 (+0.26 %). Objectives of common solved cells: all within 1e-6 except sqp-qn
MSS1, which improves (acceptable -15.0000003 -> optimal -16.0000000, as in every use arm). Other
movers: sqp-ssn YORKNET numerical_error -> max_iter (unsolved both); sqp-ipm MSS2 numerical_error ->
the 600 s deadline in the co-run -- run ALONE (`box-lane --exclusive`, 1800 s budget) it ends
numerical_error at major 7 (m8: numerical_error at major 5), so unsolved both. The driver's decisions
over the 547 cells: accepted 75 (row_gray 45, second_order 27, stationarity 3; main 30, face 30, SOC
10, elastic 5), refused 1,574 (reading 1,539, sign 26, curvature 9); certificate readings 32,164,
kInexact exits 1,649, refusals (structural) 4.

**QP oracle harness** (three corpora, both arms, m8 replay vs the branch's): **zero FALSE_OPTIMAL and
zero FALSE_INFEASIBLE** in every corpus and arm (m8: 9 / 4 / 13 / 5 false optima, 5 / 7 saddles, 11 /
10 tolerance-band in A default / A sqp-qn); every class count equals stage B's. Correct optima m8 ->
branch: A default 2090 -> 2079 (base arm), 2221 -> 2204 (on); A sqp-qn 2531 -> 2524, 2601 -> 2597; MM
68 -> 67, 74 -> 73 -- the correct optima the certificate cannot certify, now `inexact` (row_gray,
stationarity, second_order) where stage B said numerical_error: a standalone user sees the label,
never `optimal`.

**Tests** (dispositions of section 3.4, as declared re-pins): the 8 relabels (STEENBRB qp4-qp6, the
coupled scaled fixture, YORKNET qp26 x3, Wa1) and the E2-on walks of STEENBRB qp5/qp6 (same untrusted
face); LEWISPOL and B1Gate re-pinned as corrected wrong answers; the repaired values (CertificateSign,
DegeneracyArm, C2Guard, FX3, HsSweepCorpus x2); AdaptiveMu "no drop" on both builds. **The note's "10
NLP-level pins pass unchanged" did not hold under the ruled rule** (it was measured at kappa = 1e3
with sign allowed). Traced to the QP answer that no longer reaches the driver:
- F7 R6 sign-sweep pair and CorpusTask6bPhaseB (f7_n1000_path_neutral): tier-3 face answers whose
  certificate fails on a SIGN (readings 3e-7..1e-5 of the data scale) -- exactly the wrong-signed face
  prices the R6 export sweep used to clamp -- are never taken; the tier's answer stands. Re-premised:
  the F7 pair asserts the producer still fires and every such face is refused (`qp_inexact_refused_sign
  > 0`), no adopted face answer carries a negative price, and the export invariant; Task6b's compared
  row is re-derived in the test (refinements 3 -> 1, refused 1 -> 3, neg duals 10 -> 0, stationarity
  3.22e-7 -> 9.2e-9: the clamp's cost is gone), the frozen artifact untouched.
- SqpSolverRestorationSeed x5: the seed candidate is the elastic ladder's step, and the rung answer
  ends kInexact on a gray row of 4.77e-7 (4.8x the bound at feasibility_tol 1e-6): refused, ladder
  ends, no candidate. Seeding is still reachable: at feasibility_tol 1e-5 (bound 1e-6) the same answers
  are accepted and the take returns with the exact counts the three evaluation tests pin (28 / 36 /
  37), so those fixtures run there; the two dense-arm offer pins read 0 takes in every mode, like the
  sparse arm, their subjects (mode independence; the ladder's exhaustion site) unchanged.

Evidence and scripts: `$HVB_DATA/tmp/qp-cert-contract/` (cmp-train.txt, cmp-harness.txt, solo/,
sweep/{m8,cand}, harness/runs/{m8,cand}-*, ctest logs).

### 7.1 Review round (independent review NOT READY; owner rulings R1-R5, R2', R4')

**Findings and dispositions.**
- BLOCKER, a wrong sign reaching an NLP kOptimal. (i) The certificate's sign reading is divided by the
  global data scale `s_data = max(1, ||g||inf, ||Hx||inf)` but compared with an absolute SQP tolerance:
  a column at 1e12 read a multiplier of -5e4 as 5e-8. (ii) Only `reason == kSign` was refused, and a gray
  row is named before a sign. (iii) Loose QP tolerances void the "certificate tolerance <= SQP / 10"
  invariant. Disposition below (R1, R2', R3, R4').
- SHOULD-FIX 1, the exact-step fallback dropped the `terminal_cert_*` counters of the walk it did not
  keep: every field of both walks is now summed (the counter field-list macro); fixture
  `QpWalkDegen.TheOneStepFallbackSumsEveryTerminalCertificateCounter` (LEWISPOL, exact steps on, strict row
  certificate off -- with it on the fallback reaches no would-be kOptimal exit; primary kInexact with 2
  readings, fallback kInexact with 1; every field equals the sum, each walk run alone through the seam).
- SHOULD-FIX 2, the two seed-offer pins read zero takes in every mode and could not see a mode gate.
  Measured over feasibility_tol 1e-6..1e-4 x elastic_funnel_restoration x working-set algebra x
  independent working set x both dense policies: the sparse arm (kNever) on the default Schur-border
  algebra takes the seed in all three modes at every tolerance, Release and Debug; the dense arm (kAuto)
  never has all three take -- the ssn kernel never does -- and with the independent working set reads
  walk 1, ssn 0, ipm 1. The fixtures now run there. **Mutation check:** a `qp_mode == kWalk` gate on the
  offer guard fails the sparse test on ssn and ipm and the dense twin on ipm (reverted). **Limit:** the
  dense twin's ssn arm cannot see a gate.
- NIT: kInexact counted as the fifth status and exercised in both trace tables; the stale counters
  comment fixed.
- macOS CI on the previous head (run 48686435402): Accelerate read the face's inertia trusted and
  certified kOptimal (reason none) where MKL reads kInexact (second order unverified) on STEENBRB
  restoration qp5/qp6 and the coupled scaled fixture. The pins now assert the backend invariant --
  a certified kOptimal or a second-order kInexact -- with the MKL label pinned off Apple. Only the
  status and reason observed in that log are used.

**R1.** `TerminalCertificate::failed` records every failing condition (bit per `QpCertificateRefusal`;
`reason` stays the first in reading order). The acceptance rule refuses whenever the sign conjunct
failed, whichever condition is named first.

**R2' (as corrected by the owner).** The first implementation read the certificate's sign conjunct per
entry in each column's own units (`|lambda_j^-| max(1,|a_ji|) / max(1,|g_i|,|(Hx)_i|)`) and priced
free-on-bound columns at a per-column threshold. Measured, that was over-strict: it moved 17 default-path
tests and cost the harness 17 correct optima, refusing rounding-level prices -- HS101 restoration major
15: lambda = -3.5e-12 on a row with ||a||inf = 1.38e5 at a column whose g = 0 and Hx = -1.1e-6, read
4.8e-7 against tau_D = 1e-8; SPANHYD major 39: 7.2e-2 from a free column on its bound newly priced where
g = 0 and the residual is the remainder of cancelling constraint terms. Corrected: the certificate's sign
conjunct and the re-price threshold are the global-scale form the oracle validated (zero false optima),
and the protection lives in the NLP's units, in ONE reading shared by acceptance and termination:
**dual_sign = max_j |lambda_j^-| max(1, ||a_j||inf), and for a non-fixed column the wrong-signed bound
price |z_i^-| (a unit row)** -- absolute, in the stationarity measure's units, so no global scale
dilutes it. The certificate reports it (`TerminalCertificate::dual_sign`, re-priced z); the acceptance
rule refuses an inexact answer whose dual_sign exceeds the SQP's `optimality_tol`. An accepted answer
therefore cannot by itself fail the NLP's dual-sign conjunct. HS101's 4.8e-7 passes; -5e4 cannot.

**R3.** The SQP declares convergence only if `SqpKkt::dual_sign = max_j |lambda_i(j)^-| max(1,
||grad cI_j||inf) <= optimality_tol` (always on; the acceptable tier reads it against
`acceptable_stationarity_tol`, so a refused point is not relabelled acceptable). Bound prices are
model-implied and already signed inside the stationarity measure. It is the backstop for a certified
kOptimal QP answer whose sign the global scale masks. `HVEN_MEASURE_NO_NLP_DUAL_SIGN` (a compile
definition on the measurement binary only, never an option) turns it off for the measured leg.

**The caller's units (scoped re-review blocker).** `dual_sign` is defined in the CALLER's units at
both sites. A scaled solve runs on J~ = R J D with prices lambda~ = obj lambda / r (row factors r,
objective factor obj, column factors d), so the engine's |lambda~^-| ||J~_j|| is the caller's
|lambda^-| ||J_j|| only when no layer is on: under column scaling alone it is |lambda^-| ||J_j D||.
The reviewer's counterexample (cI = 2^14 x0 <= 0, cE = x1 = 0, f = 6.4e-5 x0, d0 = 2^-7) read 5e-7 in
engine units at x = 0 with lambda_i = -3.90625e-9 -- under the tolerance, with feasibility,
complementarity and the caller-stationarity guard passing -- against the caller's 6.4e-5; the solve
certified kOptimal there and the export sweep's caller-unit re-measurement then reported stationarity
6.4e-5 beside it. Now one function, `detail::caller_dual_sign`, maps back through the factors:
lambda_j = lambda~_j r_j / obj, grad c_j = J~_j / (r_j d), and a bound price z_i = z~_i / (obj d_i)
(the inverse of the maps the caller-stationarity guard and the column layer's answer use). Per mode:
unscaled, engine = caller, and the reading is untouched (the default path is bit-identical); row
scaling, r_j cancels between the price and the row and obj divides out, leaving the caller's price
times the caller's row; column scaling, the price is unchanged and each row entry is divided by its
column factor, leaving the caller's row; both together compose. The NLP conjunct reads it in
`SqpSolverImpl::measure_kkt`, so the convergence decision itself is taken on the caller's reading
(the precedent of the caller-stationarity guard, which also decides in caller units before the
status is set; nothing is revalidated after the fact); the acceptance rule re-takes a kInexact
answer's reading through the same factors (`QpInexactBounds::caller_units`, set by the driver on a
scaled solve, the elastic ladder and the feasibility fallback included). With the conjunct in caller
units the counterexample simply continues and ends kOptimal at x0 = -1. Bound: the export sweep that
zeroes wrong-signed prices then moves each caller stationarity component by at most the sum of the
swept rows' readings, each <= optimality_tol. Tests: `NlpDualSignConjunct.AShrunkColumnCannotHide
AWrongSignedPriceFromTheCaller` (the counterexample verbatim; with the caller-unit reading disabled it
certifies x0 = 0 -- mutation checked), the column-scaled arm of the earlier NLP test now with unequal
data-bearing columns and `columns_active` asserted (it never engaged before), and
`QpInexactAcceptance.AColumnScaledSolveReadsTheDualSignInTheCallersUnits` (rows and bounds). The
bench exposes no option to force column scaling, so there is no column-scaled TRAIN leg; TRAIN's
`default` and `sqp-qn` labels run `column_scaling = kAuto`, which engages the column (and row) layer on
the badly scaled cells, so the head-vs-head comparison covers those.

**R4' (as corrected).** The QP <= SQP/10 invariant holds at the defaults (qp 1e-9 against SQP 1e-6). A
caller who loosens the qp.* tolerances weakens the QP's certificates and the acceptance bound
max(tau, 0.1 x SQP tolerance); the NLP's claims stay guarded by the NLP test, its dual-sign conjunct
included. No option validation change. **Queued as separate work (the reviewer's point):** deriving the
engines' QP tolerances from the SQP's (cap each certificate tolerance at a tenth of the SQP tolerance it
serves, with a floor near rounding). Built and measured in this round, then removed: it is
default-neutral but moves every tight-tolerance trajectory (WarmStartBattery.Corpus and
CrossoverChainOnTheBridgeFamilyBeatsCold at 1e-8, F7ColdScaleSmoke.SchurCapExhaustion at 1e-9, ScaleF7 at
1e-8 -- each passes with it off), so it needs its own measured round.

**Regression tests for the blocker (R5).** `QpInexactAcceptance.AMaskedWrongSignIsReadAndRefusedInEvery
ScalingMode`: the step QP of `min x0 + 1e12 x1, x0 <= 0` at d = 0 with lambda_i = -1 and a gray equality
row inside the driver's row bound, unscaled, row-scaled and column-scaled, through the real certificate:
the global-scale sign passes (<= 1e-8, the mask), dual_sign >= 1, the gray row is named first, and the
rule refuses (kNumericalError, lambda cleared, counted refused_sign) -- the old rule accepted it and
adopted lambda_i = -1. `NlpDualSignConjunct.AWrongSignedPriceAtAnActiveRowIsNeverCertified`: `min x0 + 1e6
x1, x0 <= 0` warm-started (kWarm, verbatim duals) at x = 0 with lambda_i = -1, in the three scaling
modes: the NLP never certifies the ingested point and solves to x0 = -1; **with R3 off it certifies
kOptimal in zero majors at f = 0 in every mode** (mutation build). Units: `AGrayRowFirstWithASignFailure
BehindItIsRefused`, `TheDualSignReadingIsBoundedByTheSqpOptimalityTolerance`. The walk does not produce a
masked-sign answer on demand, so the QP side is driven through the real certificate on real data at a
constructed point and the NLP side through a real solve; nothing is injected.

**Evidence after the caller-unit fix (head 497d08051; `$HVB_DATA/tmp/qp-cert-contract-r2/`, chain3).**
- ctest Release 4684/4684, Debug 4684/4684.
- TRAIN 547 (co-run, 4 processes pinned one per physical core, `MKL_NUM_THREADS=1`; statuses and counters
  only), head 497d08051 vs the previous head a5ab3eff6: **0 status movers**, 489 solved on both, iterations
  11,124 -> 11,124, no objective differing by more than 1e-6 relative. Head vs m8 c28a08271: solved
  487 -> **489** (optimal 485 -> 487), **0 lost**, gained sqp-ssn ALLINITC and sqp-ssn WATER, iterations on
  the 487 common solved cells 10,870 -> 10,898 (+0.26%), one objective change: sqp-qn MSS1 -15.000000 ->
  -16.000000 (acceptable -> optimal).
- The QP oracle harness is not re-run for 497d08051: the certificate and the walk are untouched, the change
  is in the SQP driver, and nothing the oracle replay runs changed; its numbers are those of a5ab3eff6
  below.
- The independent review cap for this change was spent on the review and one scoped re-review; the
  column-scaling fix was read by the maintainer before landing.

**Evidence (head a5ab3eff6; e2ee8ea33 adds only the seed test's measured Debug value).**
- ctest Release 4682/4682 at a5ab3eff6; Debug 4681/4682, the single failure
  `OptionsReference.CheckedInFileIsCurrent` (the hand-edited generated options reference), fixed by
  4ae024a71; Debug is 4684/4684 at 497d08051 (chain3). The earlier Debug failure at a5ab3eff6 on the seed
  test's wrong Debug split (measured: walk takes 1 in Debug too) was fixed in e2ee8ea33 and passing there.
- TRAIN 547 (co-run, 4 processes pinned one per physical core of a box lane, SMT siblings idle,
  `MKL_NUM_THREADS=1`, 600 s per cell; statuses and counters only), m8 c28a08271 -> head: solved 487 ->
  **489**, optimal 485 -> 487, **0 lost**; gained sqp-ssn ALLINITC and sqp-ssn WATER; movers identical to
  the previous head (MSS1 sqp-qn acceptable -> optimal, YORKNET sqp-ssn numerical_error -> max_iter,
  MSS2 sqp-ipm numerical_error -> deadline); head vs previous head a44ab7781: **0 movers**; **R3-off vs
  head: 0 movers, iterations 11,124 = 11,124** (the conjunct costs nothing on TRAIN). Declared deadline
  cell: sqp-ipm MSS2 runs past the 600 s co-run deadline in both trees; the preflight accepts exactly that
  cell as "no CELL_END" and fails on anything else. Its solo `--exclusive` re-run on the head: sqp-ipm
  MSS2 numerical_error at iteration 7, objective -40.421252 (m8: numerical_error at iteration 5) --
  unsolved on both sides, not a loss.
- QP oracle harness, three corpora, base arm / on arm correct optima, m8 -> head: default (Ad) 2090 / 2221
  -> 2079 / 2204, sqp-qn (Aq) 2531 / 2601 -> 2524 / 2597, mm 68 / 74 -> 67 / 73. FALSE_OPTIMAL m8 9 / 4
  (Ad), 13 / 5 (Aq), 0 / 0 (mm) -> 0 everywhere at the head; FALSE_INFEASIBLE 0 everywhere at the head.

Evidence and scripts: `$HVB_DATA/tmp/qp-cert-contract-r2/` (cmp-train-*.txt, cmp-harness.txt, sweep/,
harness/runs/r2-*, solo/, ctest-*.log, chain*.sh, scan and diagnostic outputs).

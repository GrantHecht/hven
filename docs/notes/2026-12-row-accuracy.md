# The row-accuracy cap: the inexact-SQP condition for the exact-step QP options (2026-12)

Branch `row-accuracy` from `walk-degen` 62caaed55 (= m8 b830743c1 + the QP walk's two EXPERIMENTAL
options `QpOptions::converged_refinement` and `strict_row_certificate`, both default OFF). Implements
the ruling on `docs/notes/2026-12-outer-exact.md` (branch `outer-exact`), section 6. Data and scripts:
`$HVB_DATA/tmp/row-accuracy/` (`nlp/legs/` the NLP sweeps, `harness/` the derived-cap corpus, `scr/`
scripts and the never-committed measurement patch `scratch.diff`), harness runs
`$HVB_DATA/qp-corpus/runs/row-accuracy-*`. The option defaults are NOT flipped: that is the settler's
ruling on the evidence of section 7.

Counters and statuses only. Every NLP run is a co-run per CLAUDE.md section 7 (one process per
physical core of one box lane, `MKL_NUM_THREADS=1`, the lane's 300-iteration budget, 600 s per cell);
no wall-clock is quoted.

## 1. What was wrong (recap of outer-exact)

At ALLINITC major 20 the NLP has no multiplier (a Fritz-John point); the QP's one equality row has
stiffness a0^2 / H00 = 1.6e-19, eleven decades below dual_mu = 1e-8, so the regularized face step
ignores the row and the converged refinement cannot take the footprint back out. The walk certifies
kOptimal with the row violated by 3.3e-12 -- inside the row contract (feas_tol * row_scale plus the
dual_mu |lambda| allowance), four times the NLP's own infeasibility h_k = 8.2e-13. m8 escaped only
because its less exact answer tripped the terminal polish's stationarity trigger. The SQP then takes an
f-type step that RAISES h and cycles inside the funnel until it closes.

## 2. The rule as implemented

**Contract.** `QpSolveOverrides` (internal QP solver input) gains two fields:
`row_accuracy_cap` (+inf = no cap, the default; must be >= 0 or +inf, never NaN) and
`row_accuracy_eq_rows` (how many LEADING equality rows the cap reads; -1 = all). The QP dump writes
them after the three levers on the `overrides` line ONLY when the cap is finite, so an uncapped dump
is byte-identical to the format before (the `D4QP 1` header is unchanged: the absent-token convention
of `cr=1` / `src=1`); the loader (`tests/qp/support/qp_dump.h`) reads the pair when present and
leaves the defaults otherwise, so every earlier dump loads as "no cap" (`QpRowAccuracy.TheCapRoundTrips
ThroughTheQpDumpAndIsAbsentWhenUnset`). The harness's Python reader (`qpio.py`) reads only the first
lever and needs no change.

**The SQP side** (`SqpSolverImpl::set_row_accuracy`, `sqp_solver_impl.h` kRowAccuracyKappa):
under `opts.qp.converged_refinement`, and NOT inside a restoration sub-driver, every main-iteration
walk solve gets `row_accuracy_cap = kappa * h_k` with `h_k = constraint_violation_l1(st.ev)` and
`row_accuracy_eq_rows = st.qp.me()`. Sites: the main solve (and through the same overrides the retry
ladder, the IPQP tier's walk, the certified fallback's cold walk), the SOC solve, and every elastic
rung (`run_elastic_ladder` gains the pair; the certified fallback's rung A passes the main overrides'
pair). With the option off the overrides are untouched, so the solve and its dumps are bit-identical
to m8's (section 5).

**The QP side** (`walk_engine.h`, THE ROW-ACCURACY CAP; `row_accuracy_reading`): armed under
`converged_refinement` and on that option's one-step fallback walk (the exact-step path, like the
dead-end certificate), and read only when the cap is finite. At a would-be kOptimal exit the walk reads
`residual = sum_{j < eq_rows} |a_j x - b_j| + sum_{j in W} max(0, a_j x - b_j)` -- the mandatory rows'
l1 linearized violation, no row scale, no footprint allowance -- and its rounding floor
`floor = sum_j (nnz_j + 1) u (|a_j|^T |x| + |b_j|)`. If `residual > max(cap, floor)` the terminal polish
(the existing dual_mu = 0 re-solve of the face) opens as a ROW-TRIGGERED entry (a candidate must close
every row's contract and is not refused for stationarity at rounding) and is adopted only under the
polish's existing acceptance test. The cap therefore cannot certify anything the walk would not; it
makes the answer more exact where the face allows it. Counted: `QpCounters::row_accuracy_polish_opens`.
No loop is added (termination, section 9).

## 3. Derivation (kappa, the floor, the units)

**The condition.** Byrd, Curtis and Nocedal's Termination Test II accepts an inexact SQP step only if
its linearized residual is a fraction of the current infeasibility, ||c_k + A_k d|| <= epsilon ||c_k||,
0 < epsilon < 1 (SIAM J. Optim. 19 (2008) 351-369, (3.5a)). Here it is stated in the funnel's OWN
measure: `h = ||c_E||_1 + ||c_I^+||_1` (`constraint_violation_l1`, what `funnel.h`'s StepContext reads),
and its linearization at the step p, `h_lin(p) = ||c_E + J_E p||_1 + ||(c_I + J_I p)^+||_1`.

**Units.** The QP is built from the iterate's evaluation `st.ev` in the ENGINE's units (row-scaled on a
scaled solve), `be = -c_E`, `bi = -c_I` exactly (`build_subproblem`), so the QP's row residual at p IS
`c + J p` in the units h_k is measured in -- no conversion, and h_k equals the QP's own violation at
p = 0 bit for bit (pinned: `QpRowAccuracyCap.MainSolvesCarryKappaTimesHkUnderTheOptionAndNoCapWithoutIt`
reads every main dump's cap against it). The quasi-Newton mixed lift appends its own equality rows
after the model's (`mixed_lift.cpp`: rhs `-c` of the lift, not a constraint); `row_accuracy_eq_rows`
keeps them out of the reading, which is why the contract carries the count.

**Norm.** l1, the acceptance measure, summed over the rows a re-solve of the face can repair (equality
and working inequality rows). The prototype's per-row reading (`max_j |r_j| <= kappa h_k * row_scale`)
bounds h_lin only by `|W| kappa h_k`; the l1 sum bounds it by `kappa h_k` on those rows. Non-working
inequality rows are not read: the walk's ratio test keeps them feasible to its own tolerance and the
polish cannot move them.

**kappa.** Two requirements, both from this code's globalization (`funnel.h`, [KLV] =
Kiessling-Leyffer-Vanaret, arXiv:2409.09208):
1. *Descent for h.* For the l1 measure, the directional derivative satisfies
   `D h(x; p) <= h_lin(p) - h_k`, so `h_lin <= kappa h_k` gives `D h <= -(1 - kappa) h_k < 0` iff
   kappa < 1: the step is a descent direction for the infeasibility. ALLINITC's step had
   kappa_eff = 4 -- an ASCENT direction for h, which is the cycle.
2. *The h-type test.* [KLV] Lemmas 2-3 use exact linearized feasibility to get
   `h(x + d) <= (1/2) n m M Delta^2 <= beta tau` for a small enough radius. With the inexact condition
   `h(x + d) <= kappa h_k + (1/2) n m M Delta^2`, and since `h_k <= tau`, the same lemma holds iff
   kappa < beta (= kFunnelBeta = 0.99), at radius `Delta^2 <= 2 (beta - kappa) tau / (n m M)`: the
   smaller kappa, the larger the radius at which an h-type trial is guaranteed acceptable.
So kappa is admissible in (0, 0.99); the margin (beta - kappa) / beta is 0.90 at kappa = 0.1, 0.49 at
0.5, 0.99 at 0.01. Locally (Dembo-Eisenstat-Steihaug), a FIXED forcing term gives q-linear convergence
of the feasibility at rate <= kappa in the worst case; here the cap only opens the dual_mu = 0 polish,
whose answer is exact on the face, so kappa bounds what is ADMITTED without the polish, not the rate
achieved when it runs. kappa = 0.1 is BCN 2008's own experimental value (epsilon = 0.1, Table 5.1) and
leaves 90% of the funnel's margin; sensitivity is measured in section 6 (0.01 / 0.1 / 0.5) and the
choice is not a knife edge there.

**The floor (h_k at or near 0).** At h_k = 0 the condition demands J p = 0 exactly, which floating
point cannot certify. The reading's floor is its own rounding level: the first-order forward-error
bound of evaluating each residual, `gamma_k (|a_j|^T |x| + |b_j|)` with `gamma_k = k u`,
`k = nnz(a_j) + 1` (Higham, Accuracy and Stability of Numerical Algorithms, 2nd ed., section 3.1),
summed over the read rows. Below it a residual is indistinguishable from zero in the walk's arithmetic,
so `max(cap, floor)` is compared and a polish is never opened for rounding. No floor tied to the NLP
tolerance: ALLINITC's h_k = 8.2e-13 is far below any NLP tolerance and is exactly where the defect
bites.

## 4. Prior art

Papers and documentation only (citations checked against the publishers' or authors' PDFs by a
research pass; [unverified] marks what could not be checked). No solver source was read.

| source | condition on the subproblem's linearized residual | values used |
|---|---|---|
| R. H. Byrd, F. E. Curtis, J. Nocedal, "An inexact SQP method for equality constrained optimization", SIAM J. Optim. 19(1) (2008) 351-369, doi:10.1137/060674004 | Termination Test II: `||c_k + A_k d|| <= epsilon ||c_k||` (3.5a) with the dual residual `||rho_k|| <= beta ||c_k||` (3.5b), 0 < epsilon < 1; then the model reduction is `>= tau (1 - epsilon) pi ||c||`. l2. | epsilon = 0.1, tau = 0.1 (Table 5.1) |
| Byrd, Curtis, Nocedal, "An inexact Newton method for nonconvex equality constrained optimization", Math. Program. 122 (2010) 273-299, doi:10.1007/s10107-008-0248-3 | the same Test II (4.3a), plus a curvature-or-normality condition | epsilon = 1e-2 |
| F. E. Curtis, J. Nocedal, A. Wachter, "A matrix-free algorithm for equality constrained optimization problems with rank-deficient Jacobians", SIAM J. Optim. 20(3) (2009) 1224-1249, doi:10.1137/08072471X | DEGENERATE case: the residual is bounded RELATIVE TO WHAT A NORMAL STEP ACHIEVES, `||c|| - ||c + A d|| >= eps_3 (||c|| - ||c + A v||)` (2.16), because `||c + A d|| <= kappa ||c||` can be unattainable when A is rank-deficient | eps_3 = 1 - 1e-4 |
| F. E. Curtis, T. C. Johnson, D. P. Robinson, A. Wachter, "An inexact sequential quadratic optimization algorithm for nonlinear optimization", SIAM J. Optim. 24(3) (2014) 1041-1074, doi:10.1137/130918320 | with INEQUALITIES and in l1: unless the multipliers are large, the step's linearized l1 violation must be at most `(1 - eps) v_k` (Test 2(a), (2.19)-(2.20)) -- the condition implemented here, with kappa = 1 - eps | eps = 0.1, i.e. kappa = 0.9 |
| F. E. Curtis, O. Schenk, A. Wachter, SIAM J. Sci. Comput. 32(6) (2010) 3447-3475, doi:10.1137/090747634 (inexact interior point) | as Curtis-Nocedal-Wachter 2009 (normal-step-relative) | eps_3 = 0.99 |
| R. S. Dembo, S. C. Eisenstat, T. Steihaug, "Inexact Newton methods", SIAM J. Numer. Anal. 19(2) (1982) 400-408, doi:10.1137/0719025 | forcing term `||F + F' s|| <= eta_k ||F||`, eta_k <= eta_max < 1: q-linear (rate <= eta_max, in a weighted norm); eta_k -> 0 superlinear; eta_k = O(||F||) quadratic (verified through Eisenstat-Walker's restatement) | -- |
| S. C. Eisenstat, H. F. Walker, "Choosing the forcing terms in an inexact Newton method", SIAM J. Sci. Comput. 17(1) (1996) 16-32, doi:10.1137/0917003 | adaptive eta_k (their Choices 1 and 2), safeguarded | eta_0 = 0.5, eta_max = 0.9 |
| SNOPT (Gill, Murray, Saunders; User's Guide v7, documentation only) | the QP satisfies the linearized constraints to the ABSOLUTE Minor feasibility tolerance (through slack bounds); nonlinear feasibility is judged by the Major feasibility tolerance "not by t"; no statement ties QP accuracy to the current nonlinear violation was found [the 2002 / 2005 papers' text unverified on this point] | both 1e-6 |
| IPOPT (options documentation; Wachter-Biegler 2006) | an essentially exact linear solve: iterative refinement to a scale-relative residual ratio (residual_ratio_max = 1e-10), not relative to the infeasibility; the inexact variant is Curtis-Schenk-Wachter 2010 | -- |
| filterSQP (Fletcher-Leyffer 2002; Fletcher, Gould, Leyffer, Toint, Wachter, SIAM J. Optim. 13 (2002)) and the funnel [KLV] | the convergence theory assumes EXACT linearized feasibility of the QP step ([KLV] Lemma 2 "by feasibility of d"); no allowance for an inexact subproblem | [KLV] beta = 0.99 |
| KNITRO (cg_stoptol 0.01, relative CG tolerance) and Uno | no documented condition relative to the constraint residual [unverified] | -- |

What follows for hven. The funnel's theory, like filterSQP's, assumes the QP answer satisfies its
linearization exactly; the walk's dual regularization makes that false by `dual_mu |lambda|` per row,
which is harmless while that footprint is small against h_k and is exactly ALLINITC's failure when it
is not. The inexact-SQP literature supplies the repair: bound the residual by a fraction of the CURRENT
infeasibility, in the merit's own norm (CJRW 2014 does it in l1 with inequalities, as here). The
published values range from kappa = 0.01 (BCN 2010) through 0.1 (BCN 2008) to 0.9 (CJRW 2014); the
funnel's own bound (section 3) is kappa < beta = 0.99. SNOPT's absolute minor tolerance is the
practice the walk's row contract already follows (feasibility_tol * row_scale) -- and that absolute
tolerance is what lets a 3.3e-12 residual through against h_k = 8.2e-13. The degenerate case
(Curtis-Nocedal-Wachter 2009) is relevant to ALLINITC's family: where `kappa h_k` is unattainable the
literature bounds the residual by a normal step's; here the polish's acceptance test plays that role
(it adopts the exact face answer only if it is no worse, so an unattainable cap costs one factorization
and changes nothing).

## 5. Default-path identity

Options OFF (the default) against m8-lineage TRAIN (547 single starts: default / sqp-ipm / sqp-qn /
sqp-ssn, hs and CUTEst problems) on the same lane build: `movers2.py` reports **547 of 547 cells
bit-identical** (every `.out` key but wall-clock; 0 status or iteration movers, 0 other-column
changes, 0 missing, NaN census 0 of 484 on optimal/acceptable rows). Two caveats on provenance: the
report written when the leg was taken (`nlp/movers-off-vs-m8.txt`) does not record its base directory;
I re-derived the identity here against `$HVB_DATA/tmp/resto-mono/review-fixes/sweep-merged`, the one
m8-lineage TRAIN leg on disk that matches all 547 cells bit for bit, so the identity is verified, but
that this leg is exactly the 62caaed55 build is inferred from the bit identity, not from a stamp.
The dump side is covered by `QpRowAccuracy.TheCapRoundTripsThroughTheQpDumpAndIsAbsentWhenUnset`
(an uncapped dump is byte-identical to the old format) and by `...TheCapIsInertWithConvergedRefinementOff`.

## 6. Sensitivity of kappa

Existing legs, TRAIN 547 single starts, options ON (`converged_refinement` + `strict_row_certificate`).
kappa = 0.1 is the committed binary (`train-on`); the 0.01 / 0.5 / no-cap legs were taken with the
measurement-only scratch patch (`scr/scratch.diff`, an env switch on the same code, never committed),
which at its default reproduces `train-on` (the resto-parent leg shows 0 status movers against it).
Counters are co-run, `MKL_NUM_THREADS=1`.

| leg | solved (of 547) | status movers vs kappa = 0.1 | major iters | QP minors | factorizations | terminal polishes |
|---|---|---|---|---|---|---|
| no cap (rule disabled, options ON) | 481 | 3 | -0.44% | +0.21% | +0.41% | -11.4% |
| kappa = 0.01 | 483 | 2 | -0.83% | +0.19% | +0.05% | -1.3% |
| **kappa = 0.1** | 482 | -- | 16653 | 1821295 | 1993638 | 4863 |
| kappa = 0.5 | 483 | 1 | -1.24% | -0.16% | -0.13% | -5.6% |

Movers against 0.1: no cap -- ALLINITC (default and sqp-ipm) optimal -> numerical_error (the defect
the rule exists for; the cap fixes it), sqp-qn ACOPP118 max_iter -> optimal; 0.01 -- sqp-qn ACOPP118
max_iter -> optimal, sqp-qn ACOPR118 stalled -> MISSING (a deadline-class cell in that co-run); 0.5 --
sqp-qn ACOPP118 max_iter -> optimal. ACOPP118 (sqp-qn) is optimal in the OFF leg and in every
kappa leg but 0.1: a chaotic cell, not a kappa effect. So the choice is not a knife edge: the three
kappas differ on at most one cell outside ALLINITC, and the no-cap leg loses exactly ALLINITC.
A separate question, whether restoration sub-solves should read their own h or the parent's: reading
the parent's violation (`HVEN_SCRATCH_RAC_RESTO=parent`) moves 0 statuses and 5 iteration counts on
TRAIN; reading the sub-problem's own h was run on the one SAWPATH cell only (numerical_error at 19
iterations, no matched control on disk). Not a decision for this round; the committed code leaves
restoration sub-solves uncapped (section 8).

## 7. The flip decision: options ON vs OFF, same code

Options ON (`converged_refinement` + `strict_row_certificate`, with the row-accuracy cap) against
OFF, SAME code (`hven_bench_cell.ra`, commit 7e4ad8717), on the 547 TRAIN cells and the member
ensemble (every TRAIN cell at starts x1..x5: the start perturbed by 3.55e-15 relative, seeds 1..5; 2735
cells, 4 configs). Co-run per CLAUDE.md section 7 (one process per physical core of the lane,
`MKL_NUM_THREADS=1`, 300-iteration budget, 600 s per-cell deadline); counters and statuses only.
Both legs of each pair ran on the same lane under the same protocol. **Options are NOT flipped by this
note**; the numbers are for the settler.

### 7.1 TRAIN, single starts (547 cells)

| config | cells | solved OFF | solved ON | acceptable OFF | acceptable ON |
|---|---|---|---|---|---|
| default | 136 | 125 | 123 | 0 | 0 |
| sqp-ipm | 138 | 123 | 123 | 0 | 1 |
| sqp-qn | 137 | 113 | 114 | 2 | 1 |
| sqp-ssn | 136 | 121 | 122 | 0 | 0 |
| ALL | 547 | 482 | 482 | 2 | 2 |

Cost over the 546 cells present in both: major iterations 16810 -> 16653 (-0.93%), QP minor iterations
1631840 -> 1821295 (+11.61%), factorizations 1818118 -> 1993638 (+9.65%), terminal polish solves
3873 -> 4863 (+25.56%). Status movers: 21 (plus 72 iteration-only, 332 other-column-only, 122 identical):

```
default x0 BRITGAS | optimal -> stalled | 50 -> 50 | 0 -> 9.546734115492408e-05
default x0 CRESC100 | optimal -> max_iter | 211 -> 272 | 0.56760271636285275 -> 0.56917022829445507
default x0 LAKES | numerical_error -> stalled | 11 -> 10 | 728495951628.13489 -> 731682786995.15833
default x0 MESH | max_iter -> numerical_error | 273 -> 27 | -8.1453339138274874 -> -4.6310297643243681
default x0 YORKNET | numerical_error -> stalled | 12 -> 51 | 53081.683829806236 -> 14682.404536886344
sqp-ipm x0 ACOPP57 | optimal -> acceptable | 13 -> 8 | 41737.786850017226 -> 41737.786849123877
sqp-ipm x0 CRESC100 | max_iter -> optimal | 227 -> 48 | 0.5692071646127701 -> 0.56760271025267284
sqp-ipm x0 MESH | max_iter -> numerical_error | 273 -> 27 | -8.1453339138274874 -> -4.6310297643243681
sqp-ipm x0 MSS2 | numerical_error -> MISSING | 5 -> - | -11.039301363741405 -> -
sqp-qn x0 ACOPP118 | optimal -> max_iter | 119 -> 300 | 129660.68619604301 -> 129660.68619604314
sqp-qn x0 ACOPR57 | max_iter -> optimal | 300 -> 140 | 41737.786035180936 -> 41737.786035180885
sqp-qn x0 HS99EXP | max_iter -> numerical_error | 1 -> 139 | -968028703135.65076 -> -1138641382262.3379
sqp-qn x0 MESH | stalled -> numerical_error | 127 -> 74 | -63396074397.873497 -> -7129.220061218979
sqp-qn x0 MSS1 | acceptable -> optimal | 86 -> 32 | -15.000000281934552 -> -14.000000000000002
sqp-qn x0 NET3 | numerical_error -> max_iter | 4 -> 6 | 6409696.2427292522 -> 6404099.4761649165
sqp-qn x0 STEENBRB | numerical_error -> max_iter | 64 -> 284 | 46510529.562034786 -> 9425.2516120163782
sqp-qn x0 STEENBRC | numerical_error -> max_iter | 47 -> 277 | 4730987803.5613146 -> 28680.364070272793
sqp-qn x0 STEENBRG | numerical_error -> stalled | 45 -> 169 | 4731396757.4470644 -> 28625.205174714301
sqp-ssn x0 CRESC100 | max_iter -> optimal | 266 -> 44 | 0.56919431091749928 -> 0.56760270972622884
sqp-ssn x0 LAKES | numerical_error -> stalled | 11 -> 10 | 728495951628.13489 -> 731682786995.15833
sqp-ssn x0 YORKNET | numerical_error -> stalled | 12 -> 117 | 53081.683829806236 -> 14682.7583410031
```

Net: ON gains CRESC100 (sqp-ipm, sqp-ssn: max_iter -> optimal, 227/266 -> 48/44 iterations), ACOPR57
(sqp-qn max_iter -> optimal), MSS1 (sqp-qn acceptable -> optimal, objective -15 -> -14, a different local
point); loses BRITGAS (default optimal -> stalled), CRESC100 (default optimal -> max_iter), ACOPP57
(sqp-ipm optimal -> acceptable), ACOPP118 (sqp-qn optimal -> max_iter, a chaotic cell: optimal in the OFF
leg and in every kappa leg but one, section 6); MSS2 sqp-ipm is a deadline cell (below). Solved is flat
at 482 of 547.

**Re-run alone.** The 21 movers were each re-run solo (one process at a time on one core, both arms,
`legs/rerun-{off,on}`): all 21 reproduce, 20 bit-identical in every column, the 21st (MSS2 sqp-ipm ON)
again reaches the 600 s deadline (deadline-class; not a status in either run). So no mover is a co-run
artifact; the deadline cells (MSS2, MSS3, READING8, TAX*; `deadline17.txt`) are budget-dependent and
are not counted as either gain or loss.

### 7.2 Member ensemble (x1..x5 over TRAIN, 2735 cells)

| config | cells | solved OFF | solved ON | acceptable OFF | acceptable ON |
|---|---|---|---|---|---|
| default | 680 | 626 | 629 | 1 | 3 |
| sqp-ipm | 690 | 614 | 619 | 0 | 3 |
| sqp-qn | 685 | 565 | 578 | 17 | 9 |
| sqp-ssn | 680 | 613 | 615 | 1 | 3 |
| ALL | 2735 | 2418 | 2441 | 19 | 18 |

(The first ON leg taken for this table used override keys in a non-ascending order, which the lane
rejects at 0 s for every cell (rc=2, `legs/mem-on-badlabels`); it contributed nothing and was re-taken
with the keys sorted. A leg that fails every cell is not a result.)

Cost over the 2720 cells present in both: major iterations 78012 -> 82727 (+6.04%), QP minor iterations
7715680 -> 8536948 (+10.64%), factorizations 8662500 -> 9556772 (+10.32%), terminal polish solves
18861 -> 21667 (+14.88%). 13 ON cells ended at the 600 s deadline (rc=124), 5 of them BRITGAS
members whose OFF arm solves.

Status movers, 115 (356 more differ in iteration count only). Net by "optimal" class: 36 cells
become optimal under ON, 13 stop being optimal (BRITGAS x5 deadline, NET3 x1 stalled in three configs,
CRESC100 sqp-ipm x4, HS101 sqp-qn x2, MSS1 sqp-qn x2, WATER sqp-ssn x4 and x5). Per-problem solve rate over
the five members, only where OFF and ON differ:

| config | problem | OFF | ON |
|---|---|---|---|
| default | BRITGAS | 4/5 | 3/5 |
| default | CRESC100 | 4/5 | 5/5 |
| default | SPANHYD | 0/5 | 2/5 |
| default | STEENBRB | 4/5 | 5/5 |
| sqp-ipm | BRITGAS | 5/5 | 4/5 |
| sqp-ipm | CRESC100 | 1/5 | 0/5 |
| sqp-ipm | CRESC4 | 4/5 | 5/5 |
| sqp-ipm | S365 | 3/5 | 4/5 |
| sqp-ipm | SPANHYD | 0/5 | 2/5 |
| sqp-ipm | STEENBRB | 4/5 | 5/5 |
| sqp-ipm | STEENBRG | 4/5 | 5/5 |
| sqp-ipm | WATER | 4/5 | 5/5 |
| sqp-qn | ACOPR57 | 4/5 | 5/5 |
| sqp-qn | DALLASM | 2/5 | 5/5 |
| sqp-qn | HS101 | 3/5 | 4/5 |
| sqp-qn | MSS2 | 0/5 | 3/5 |
| sqp-qn | SAWPATH | 2/5 | 5/5 |
| sqp-qn | SPANHYD | 0/5 | 2/5 |
| sqp-ssn | BRITGAS | 4/5 | 3/5 |
| sqp-ssn | CRESC100 | 4/5 | 5/5 |
| sqp-ssn | SPANHYD | 0/5 | 2/5 |
| sqp-ssn | STEENBRB | 4/5 | 5/5 |
| sqp-ssn | WATER | 2/5 | 1/5 |

Every mover:

```
default x1 CRESC50 | numerical_error -> max_iter | 38 -> 248 | 1.1486515378390116 -> 0.59344247094054481
default x1 NET3 | optimal -> stalled | 38 -> 1 | 5859393.7023180611 -> 202309.17489451295
default x1 SPANHYD | numerical_error -> acceptable | 13 -> 82 | 16656628787.955578 -> 239.73800065831858
default x2 BRITGAS | optimal -> MISSING | 65 -> - | 0 -> -
default x2 LAKES | stalled -> numerical_error | 10 -> 11 | 731682786995.15833 -> 728495951523.6123
default x2 SPANHYD | numerical_error -> optimal | 49 -> 61 | 9017406282.525856 -> 239.73800065831858
default x2 YORKNET | numerical_error -> stalled | 86 -> 48 | 14691.029816581251 -> 14682.737554938611
default x3 LAKES | stalled -> numerical_error | 10 -> 11 | 731682786995.15857 -> 728477715897.13647
default x3 MSS1 | stalled -> numerical_error | 20 -> 19 | -18.694501178337021 -> -8.3203379917321492
default x3 SPANHYD | numerical_error -> acceptable | 11 -> 79 | 21146618452.895897 -> 239.73800065831858
default x3 STEENBRB | numerical_error -> optimal | 8 -> 106 | 46280433260.330688 -> 9075.8553755338289
default x4 BRITGAS | acceptable -> optimal | 107 -> 46 | 0 -> 0
default x4 CRESC50 | numerical_error -> max_iter | 38 -> 248 | 1.148651540163506 -> 0.59344246918232102
default x4 LAKES | stalled -> numerical_error | 10 -> 11 | 731682786995.15833 -> 728495951523.61279
default x4 SPANHYD | numerical_error -> optimal | 45 -> 60 | 10283510695.711 -> 239.73800065831858
default x5 BRITGAS | optimal -> MISSING | 51 -> - | 0 -> -
default x5 CRESC100 | max_iter -> optimal | 267 -> 114 | 0.56913327628516974 -> 0.56760270973460258
default x5 MSS1 | numerical_error -> stalled | 28 -> 14 | -12.545711029306217 -> -12.778229146829499
default x5 NET3 | numerical_error -> optimal | 27 -> 17 | 6302692.2961460641 -> 5859393.702318077
default x5 SPANHYD | numerical_error -> acceptable | 9 -> 89 | 21256533375.684559 -> 239.73800065831858
sqp-ipm x1 NET3 | optimal -> stalled | 38 -> 1 | 5859393.7023180611 -> 202309.17489451295
sqp-ipm x1 SPANHYD | numerical_error -> acceptable | 13 -> 82 | 16656628787.955578 -> 239.73800065831858
sqp-ipm x1 STEENBRB | numerical_error -> optimal | 6 -> 71 | 148225286354.93903 -> 9075.8553755390712
sqp-ipm x2 BRITGAS | optimal -> MISSING | 49 -> - | 0 -> -
sqp-ipm x2 SPANHYD | numerical_error -> optimal | 49 -> 61 | 9017406282.525856 -> 239.73800065831858
sqp-ipm x2 STEENBRG | numerical_error -> optimal | 102 -> 166 | 28249.634260341511 -> 27471.281865200395
sqp-ipm x2 YORKNET | numerical_error -> stalled | 32 -> 57 | 16888.710276425187 -> 14682.641442471839
sqp-ipm x3 CRESC100 | numerical_error -> stalled | 20 -> 19 | 1.6197408884128031 -> 0.8974979929367386
sqp-ipm x3 CRESC4 | max_iter -> optimal | 288 -> 83 | 1.8921325710351251 -> 0.87189754845306455
sqp-ipm x3 LAKES | stalled -> numerical_error | 10 -> 11 | 731682786995.15857 -> 728477715897.13647
sqp-ipm x3 MSS1 | stalled -> numerical_error | 20 -> 20 | -18.694501178337021 -> -9.2574277571759076
sqp-ipm x3 MSS2 | numerical_error -> MISSING | 4 -> - | -11.367398685676307 -> -
sqp-ipm x3 SPANHYD | numerical_error -> acceptable | 11 -> 79 | 21146618452.895897 -> 239.73800065831858
sqp-ipm x3 WATER | numerical_error -> optimal | 92 -> 46 | 76636.522440703324 -> 10549.379466956932
sqp-ipm x4 CRESC100 | optimal -> max_iter | 183 -> 285 | 0.56760270975786531 -> 0.56885966727178428
sqp-ipm x4 SPANHYD | numerical_error -> optimal | 45 -> 60 | 10283510695.711 -> 239.73800065831858
sqp-ipm x5 MSS1 | numerical_error -> stalled | 28 -> 65 | -12.545711029306217 -> -15.999997011051846
sqp-ipm x5 NET3 | numerical_error -> optimal | 27 -> 17 | 6302692.2961460641 -> 5859393.702318077
sqp-ipm x5 S365 | stalled -> optimal | 54 -> 55 | -2.3612339559040163e-27 -> 8.6948007200121067e-21
sqp-ipm x5 SPANHYD | numerical_error -> acceptable | 9 -> 89 | 21256533375.684559 -> 239.73800065831858
sqp-qn x1 ACOPR118 | stalled -> MISSING | 148 -> - | 129660.6877502772 -> -
sqp-qn x1 ACOPR57 | max_iter -> optimal | 300 -> 169 | 41737.786035579091 -> 41737.786035181009
sqp-qn x1 DALLASM | acceptable -> optimal | 157 -> 132 | -48198.188192053029 -> -48198.188192052963
sqp-qn x1 MESH | stalled -> numerical_error | 56 -> 74 | -12345499.455268502 -> -7129.220061218989
sqp-qn x1 MSS2 | stalled -> optimal | 115 -> 24 | -117.00000185910334 -> -117.00000000000003
sqp-qn x1 NET3 | max_iter -> numerical_error | 4 -> 3 | 6408528.5457990533 -> 6411293.2855331125
sqp-qn x1 SAWPATH | max_iter -> optimal | 242 -> 40 | 750.45894596513187 -> 750.45894675975205
sqp-qn x1 SPANHYD | numerical_error -> optimal | 24 -> 29 | 22418147008.538086 -> 239.73800065831858
sqp-qn x1 STEENBRB | numerical_error -> max_iter | 64 -> 284 | 46510532.226635993 -> 9417.1409314788343
sqp-qn x1 STEENBRC | numerical_error -> stalled | 46 -> 196 | 4730987702.2558413 -> 28689.605289115312
sqp-qn x1 STEENBRG | numerical_error -> max_iter | 48 -> 277 | 4731396865.746933 -> 28546.584032049872
sqp-qn x1 YORKNET | MISSING -> numerical_error | - -> 84 | - -> 15101.415417658325
sqp-qn x2 CRESC50 | acceptable -> max_iter | 202 -> 289 | 0.59407331487220461 -> 0.59385282720761268
sqp-qn x2 HS101 | optimal -> max_iter | 270 -> 291 | 1809.7647657932057 -> 1809.7647657932059
sqp-qn x2 HS99EXP | max_iter -> numerical_error | 1 -> 139 | -6.595933325450621e-30 -> -1138641382262.5798
sqp-qn x2 MESH | stalled -> numerical_error | 57 -> 75 | -12712270.051027179 -> -7129.2200612189836
sqp-qn x2 MSS1 | optimal -> numerical_error | 118 -> 57 | -15.000000000000007 -> -14.99988927683755
sqp-qn x2 MSS2 | acceptable -> numerical_error | 86 -> 88 | -117.0000927242574 -> -119.00002828020973
sqp-qn x2 NET3 | max_iter -> numerical_error | 4 -> 3 | 6410519.7584683662 -> 6409344.42773908
sqp-qn x2 STEENBRB | numerical_error -> max_iter | 64 -> 284 | 46510527.756779462 -> 9380.1147253573017
sqp-qn x2 STEENBRC | numerical_error -> stalled | 46 -> 237 | 4730987701.1826572 -> 28661.157345971762
sqp-qn x2 STEENBRG | numerical_error -> max_iter | 46 -> 277 | 4731396837.317791 -> 28553.743083798636
sqp-qn x3 CRESC50 | acceptable -> max_iter | 253 -> 289 | 0.59374459064434859 -> 0.5939637477927846
sqp-qn x3 HS101 | max_iter -> optimal | 291 -> 272 | 1809.7647657932066 -> 1809.7647657932066
sqp-qn x3 HS99EXP | max_iter -> numerical_error | 1 -> 139 | -1040902572909.7878 -> -1138641382262.8164
sqp-qn x3 MESH | max_iter -> numerical_error | 287 -> 74 | -12350722.191764513 -> -7129.2200612189836
sqp-qn x3 MSS2 | numerical_error -> optimal | 62 -> 26 | -117.00002465551009 -> -117.00000000000011
sqp-qn x3 STEENBRB | numerical_error -> max_iter | 64 -> 284 | 46510529.56493441 -> 9382.4135720222239
sqp-qn x3 STEENBRC | numerical_error -> max_iter | 48 -> 277 | 4730987712.4352522 -> 28684.436415906915
sqp-qn x3 STEENBRG | numerical_error -> max_iter | 46 -> 277 | 4731396818.1652565 -> 28499.744477685064
sqp-qn x4 CRESC50 | max_iter -> acceptable | 274 -> 231 | 0.59348656755275897 -> 0.59381123491343146
sqp-qn x4 DALLASM | acceptable -> optimal | 238 -> 144 | -48198.188192053029 -> -48198.188192053865
sqp-qn x4 HS101 | max_iter -> optimal | 291 -> 272 | 1809.7647657932052 -> 1809.7647657932052
sqp-qn x4 HS99EXP | max_iter -> numerical_error | 1 -> 146 | -825226885288.30261 -> -1138641380182.8889
sqp-qn x4 MESH | max_iter -> numerical_error | 287 -> 75 | -12350722.191764513 -> -7129.220061218979
sqp-qn x4 MSS2 | stalled -> optimal | 103 -> 24 | -117.00000224930392 -> -117
sqp-qn x4 SAWPATH | max_iter -> optimal | 244 -> 37 | 750.45894586201189 -> 750.45894675975194
sqp-qn x4 SPANHYD | numerical_error -> optimal | 24 -> 28 | 22418172262.082199 -> 239.73800065831858
sqp-qn x4 STEENBRB | numerical_error -> max_iter | 64 -> 284 | 46510530.692142077 -> 9394.0442355357391
sqp-qn x4 STEENBRC | numerical_error -> max_iter | 46 -> 277 | 4730987736.4958696 -> 28672.72487552153
sqp-qn x4 STEENBRG | numerical_error -> stalled | 46 -> 216 | 4731396757.7042198 -> 28594.770586994287
sqp-qn x4 YORKNET | stalled -> numerical_error | 1 -> 69 | 119008.23632083079 -> 15140.233900309988
sqp-qn x5 ACOPR118 | MISSING -> numerical_error | - -> 152 | - -> 129660.6877869537
sqp-qn x5 CRESC100 | numerical_error -> max_iter | 3 -> 276 | 36.628393741776037 -> 0.5693141921418885
sqp-qn x5 CRESC50 | acceptable -> max_iter | 237 -> 289 | 0.59400000741682391 -> 0.59365373180398251
sqp-qn x5 DALLASM | acceptable -> optimal | 162 -> 145 | -48198.188192053029 -> -48198.188192053283
sqp-qn x5 MESH | max_iter -> numerical_error | 287 -> 74 | -12350722.191764509 -> -7129.2200612189745
sqp-qn x5 MSS1 | acceptable -> optimal | 85 -> 45 | -16.000000029071334 -> -16
sqp-qn x5 MSS2 | acceptable -> numerical_error | 80 -> 132 | -117.00009471149757 -> -120.00004977684148
sqp-qn x5 NET3 | max_iter -> numerical_error | 4 -> 3 | 6408531.5385462772 -> 6411336.2152837794
sqp-qn x5 SAWPATH | numerical_error -> optimal | 17 -> 36 | 1644.0759876571212 -> 750.45894675975194
sqp-qn x5 STEENBRB | numerical_error -> max_iter | 64 -> 284 | 46510527.753068984 -> 9399.0804906645753
sqp-qn x5 STEENBRC | numerical_error -> max_iter | 46 -> 277 | 4730987750.8003769 -> 28675.64351380782
sqp-qn x5 STEENBRG | numerical_error -> max_iter | 46 -> 277 | 4731396802.9172707 -> 28547.417043830483
sqp-qn x5 YORKNET | stalled -> numerical_error | 1 -> 50 | 119008.23632083097 -> 15244.676441614933
sqp-ssn x1 CRESC100 | max_iter -> optimal | 220 -> 55 | 0.56929068925892512 -> 0.56760270975454929
sqp-ssn x1 NET3 | optimal -> stalled | 38 -> 1 | 5859393.7023180611 -> 202309.17489451295
sqp-ssn x1 SPANHYD | numerical_error -> acceptable | 13 -> 82 | 16656628787.955578 -> 239.73800065831858
sqp-ssn x1 YORKNET | stalled -> numerical_error | 86 -> 22 | 14690.568744546872 -> 33006.671486164407
sqp-ssn x2 BRITGAS | optimal -> MISSING | 44 -> - | 2.7675627632430172e-13 -> -
sqp-ssn x2 LAKES | stalled -> numerical_error | 10 -> 11 | 731682786995.15833 -> 728495951523.6123
sqp-ssn x2 SPANHYD | numerical_error -> optimal | 49 -> 61 | 9017406282.525856 -> 239.73800065831858
sqp-ssn x3 LAKES | stalled -> numerical_error | 10 -> 11 | 731682786995.15857 -> 728477715897.13647
sqp-ssn x3 SPANHYD | numerical_error -> acceptable | 11 -> 79 | 21146618452.895897 -> 239.73800065831858
sqp-ssn x3 STEENBRB | numerical_error -> optimal | 8 -> 106 | 46280433260.330688 -> 9075.8553755849043
sqp-ssn x3 WATER | max_iter -> optimal | 286 -> 79 | 10549.379466956925 -> 10549.379466956834
sqp-ssn x4 BRITGAS | acceptable -> optimal | 95 -> 52 | 0 -> 0
sqp-ssn x4 LAKES | stalled -> numerical_error | 10 -> 11 | 731682786995.15833 -> 728495951523.61279
sqp-ssn x4 SPANHYD | numerical_error -> optimal | 45 -> 60 | 10283510695.711 -> 239.73800065831858
sqp-ssn x4 WATER | optimal -> max_iter | 46 -> 286 | 10549.379466956929 -> 10549.379466956929
sqp-ssn x5 BRITGAS | optimal -> MISSING | 50 -> - | 2.8766763422486992e-13 -> -
sqp-ssn x5 MSS1 | numerical_error -> stalled | 28 -> 14 | -12.545711029306217 -> -12.778229146829499
sqp-ssn x5 NET3 | numerical_error -> optimal | 27 -> 17 | 6302692.2961460641 -> 5859393.702318077
sqp-ssn x5 SPANHYD | numerical_error -> acceptable | 9 -> 89 | 21256533375.684559 -> 239.73800065831858
sqp-ssn x5 WATER | optimal -> max_iter | 46 -> 286 | 10549.379466956932 -> 10549.379466956932
```

**Re-run alone.** 115 movers exceed the 30-cell rule, so a random 30 (python `random.seed(20261206)`
over the mover list) plus every cell that stopped being optimal under ON (13; three already in the
sample) -- 40 cells, both arms, were re-run. Non-deadline cells: 4-wide co-run on the lane's physical
cores (counters are scheduling-invariant at `MKL_NUM_THREADS=1`; statuses and counters, not wall-clock,
are compared); BRITGAS (about 400 s solo, deadline-class) one process at a time. Result: of the 40 cells, **no
status differed from the original leg anywhere**: OFF 38 of 40 cells bit-identical to the original in every
column, ON 33 of 40, and the only cells that differ are the ones that reach the 600 s deadline in the ON
arm (the five BRITGAS ON members -- default x2, x5, sqp-ipm x2, sqp-ssn x2, x5 -- time out solo too,
while their OFF arm solves in about 350-400 s solo, 44-65 iterations; the ON arm of BRITGAS is a real
cost on this problem, not co-run contention, but the 600 s budget decides the status, so it is a
deadline-class mover). So the sampled movers are not co-run artifacts; the 75 unsampled non-loss
movers were not re-run.

### 7.3 What the tables say

Not a clean win and not a loss. At the engine the options are a clear gain (QP harness, section 9:
+131 / +70 / +9 correct optima, false optima 9 -> 4 and 13 -> 5); at the NLP level the single-start TRAIN
count is flat (482 / 482), the ensemble is +23 solved (2441 vs 2418, mostly sqp-qn: +13) and every
config but sqp-qn gains 2-5, at about +10% QP minors and factorizations (+11% / +10% single start).
The gains concentrate on a handful of problems (DALLASM 2/5 -> 5/5, SAWPATH 2/5 -> 5/5, MSS2 0/5 ->
3/5, SPANHYD 0/5 -> 2/5 in all four configs); the losses are BRITGAS (cost: it needs about 400 s solo and
its ON arm exceeds the co-run deadline), CRESC100 and WATER members, NET3. These are the open items
for a flip decision; this round does not resolve them.

## 8. Restoration, and the dead-end row certificate

**Restoration.** Whether restoration sub-solves should carry a cap (own h or the parent's) was NOT
investigated beyond the exploratory legs in section 6; the committed code leaves them uncapped, pinned by
`QpRowAccuracyCap.RestorationSubSolvesCarryNoCap`.

**Dead-end row certificate on the default path.** Measured on disk, not as a design question: the
certificate armed with the options OFF (scratch switch `HVEN_SCRATCH_DEC=1`, the same code). NLP:
TRAIN 547 off vs off+certificate: 0 status movers (solved 482 both), 54 cells with other-column changes.
QP harness, base arm, certificate armed: corpus A default correct infeasible 501 -> 545 (honest failures
358 -> 314), A sqp-qn 724 -> 738 (honest 280 -> 265), Maros-Meszaros unchanged (68 correct); false
optima unchanged (9 / 13 / 0) and no false infeasible. So the certificate alone buys about 44 and 14
correct infeasibility verdicts and nothing else on the default path. Not investigated: its cost, and a
decision on arming it outside `converged_refinement`; that is a separate ruling.

## 9. Harness, tests, termination; verified vs inferred

**Harness** (QP oracle harness, `QPH_NO_RETRY=1`, passes `$HVB_DATA/qp-corpus/runs/row-accuracy-*`), the
committed binary, options ON, against the landed option-on tables:

| corpus | arm | QPs | correct optimal | false optimal | false infeasible | honest failure |
|---|---|---|---|---|---|---|
| A default | base | 2965 | 2090 | 9 | 0 | 358 |
| A default | on | 2965 | 2221 | 4 | 0 | 184 |
| A default | on, derived-cap corpus | 2965 | 2221 | 4 | 0 | 184 |
| A sqp-qn | base | 3560 | 2531 | 13 | 0 | 280 |
| A sqp-qn | on | 3560 | 2601 | 5 | 0 | 200 |
| A sqp-qn | on, derived-cap corpus | 3560 | 2601 | 5 | 0 | 200 |
| B (Maros-Meszaros) | base | 113 | 68 | 0 | 0 | 45 |
| B (Maros-Meszaros) | on | 113 | 77 | 0 | 0 | 36 |

Identical to the landed tables (2221 / 2601 / 77 correct optima; 4 / 5 / 0 false optima; no false
infeasible). **Capless old dumps.** The corpus was recorded before the cap existed, so its dumps carry
no `row_accuracy_cap` and load as "no cap" -- the `on` rows above therefore measure the QP's behaviour
with the cap absent, which is the landed behaviour by construction. To exercise the cap path itself,
`scr/derive_caps.py` writes a scratch copy of corpus A whose main / retry / fallback / elastic dumps carry
the cap the SQP would have handed (kappa * h_k, h_k read from the dump's own rows at p = 0, summed in
the SQP's order; soc dumps take the cap of the same cell's main dump of the same major; restoration
(depth >= 1) dumps stay uncapped; for sqp-qn the eq-row count is the default config's main `me`, since the
mixed lift appends rows). On that corpus the on arm gives the same counts (rows "derived-cap" above).
Class counts match; the capped pass ran the on arm only, so no per-QP transition table against the
uncapped on pass was produced (counts only). Caveat: B was not run on a derived-cap corpus (its dumps are uncapped).

**Tests added by this change** (all in the commit): `tests/qp/seam/test_qp_row_accuracy.cpp`
(ALLINITC major-20 fixture `tests/qp/fixtures/row-accuracy/Td_ALLINITC_m20_main.txt` with its cap: without
the cap the walk certifies a row past the NLP's infeasibility, under it the oracle's exact face point;
a cap the answer already meets changes nothing; boundary refusal of NaN / negative caps; default
overrides carry no cap; the cap is inert with `converged_refinement` off; the reading's sum and rounding
floor; dump round trip, including an uncapped (old-format) dump loading as no cap) and
`tests/sqp/test_caller_step_limit_and_qp_dump.cpp` (main solves carry kappa * h_k under the option and no
cap without it, equality-checked against every main dump; restoration sub-solves carry none).

**Termination.** The cap adds no loop: it is read once at a would-be kOptimal exit and can open the
existing terminal polish at most once per solve (the polish is itself a bounded single re-solve), adopted
only under its existing acceptance test, so every path still ends in a status within the walk's
iteration bound.

**Verified vs inferred.** Verified by measurement above: default-path identity (547 / 547 bit-identical),
harness tables, the kappa legs, the ensemble and single-start tables of section 7, the unit tests.
Inferred: that the m8-lineage base leg is 62caaed55 (section 5); that kappa in (0, beta) is admissible
(an argument from the funnel lemmas, section 3, not a proof checked by a solver); any claim that the
ALLINITC mechanism generalizes beyond the cells the rule touched. Not done: restoration sub-solve caps,
the dead-end certificate's cost and arming decision, macOS/Windows-specific measurements.

# The caller-unit stationarity guard and the column gate's confirmation read (stat-guard)

> Branch `stat-guard` from `origin/m8` `0df64eaf3`. Follows
> `docs/notes/2026-12-scaling-degenerate-column.md` (false-opt), whose part (b) left the residual
> class open. Provenance: clang 22, Release, sequential-MKL lane binary (the `hven-bench` lane source
> of the ainf-fix rounds), AMD Ryzen 7 5800X3D, 2026-12-05. Every build and run went through
> `box-lane`. Cells co-ran one process per physical core of one lane, `MKL_NUM_THREADS=1`, the
> lane's 300-iteration budget, a 600 s per-cell deadline (CLAUDE.md section 7). Counters and
> statuses only; wall-clock is informational. Data: `docs/notes/data/2026-12-stat-guard/`.
> Second review round (B2, S3: section (3), its evidence section, `data/.../arm2/`), same
> provenance, 2026-12-05.

> **Later change (v0.2.3): the componentwise arm below was removed.** A residual small against its
> own terms is a small relative change of the data, but it does not bound the distance to a
> solution, so the arm could accept points far from every one. The guard is now the absolute test
> alone. The rest of this note is the record of what was decided and measured then.

A new note rather than an extension of the false-opt note: that note records a measured decision
("the predicate is unchanged") that this one reverses, and its evidence stays as it was.

## The defect

After the no-data floor, hs033/HS33 from a start whose first two coordinates are ~1e-10..1e-8 (the
`x0_perturb_rel = 1e-10` and `1e-8` ensemble members) still returned `optimal` at major 0 with
caller-unit stationarity exactly 1: 24 of the 40 cells of that band (`largepert` below). The
Jacobian columns `2 x1`, `2 x2` sit ~3e-11..3e-9 of their rows' largest entry (6). That is above
the floor (`2^-40`), so it is data, and the one-point column rule amplified those two columns by
~2^33. The one-sided objective factor, read off the column-scaled gradient (`d_1 * 11`), fell to
~1e-10, every scaled residual with it, and the only caller-unit stationarity guard, the absolute
ceiling `<= 1`, read exactly 1 (`d/dx3 f = 1`, no constraint active, lambda = 0) and passed.

## What was measured before deciding

**Refusal alone is not a fix.** With the ceiling replaced by the componentwise guard below and
nothing else changed, all 24 false cells became `max_iter` at f = -3 (`largepert`, arm `guard-only`).
The trace shows why: from major 1 on every QP step is exactly 0. The crushed component's scaled
gradient is `6.6e-11`, under the QP's own stationarity resolution, so the subproblem's answer is
"already stationary", the scaled test passes again, the guard refuses again, 300 times. The
false-opt note's variant (ii) (objective factor from the caller-unit gradient) also ended these
cells at `max_iter` (`largepert_tally.txt` there); why was not traced (inferred, not measured: the
amplified columns' curvature, `d_1^2 * 12` ~ 1e20, would then dominate the step). Either way the
scaled problem is wrong, not the test: `d_1, d_2 ~ 2^33` are not units of `x1, x2`.

**Why one point cannot tell.** `d(x^2)/dx = 2x` is small at x ~ 1e-10 because the start sits near
a zero of the derivative, not because `x1` is measured in tiny units. SAWPATH's genuinely small
columns (Vandermonde coefficients `x_j^i`, constant in the variables) sit at `1.66e-11` of their
rows: inside the same range. No floor separates them; a second look at a different point does,
because a unit is a property of the variable and survives, while a near-zero of the derivative
does not. IPOPT's equilibration-based scaling reads its Jacobians at perturbed points around x0
for this reason.

**The merged factors would move SAWPATH.** Re-running the rule on the entrywise max of the two
reads (as IPOPT averages) solved the band (80 of 80) and kept SAWPATH's gate firing with the same
spread (`6.87e10`), but changed the factors of its nonlinear rows' columns: `sqp-qn` SAWPATH went
from `optimal` (44 majors) to `numerical_error` (arm `merged-factors`). So the second read is used
as a veto on the gate only, never to change a factor.

## (1) The confirmation read

When the one-point rule would install factors (`cs.active`), the driver reads the Jacobians once
more at `column_probe_point(x)`: `x_j + 0.1 max(1, |x_j|)`, or minus that when the upper bound is
closer, projected onto the box (a coordinate an unprojected start left outside its box is not
pulled in). The rule is re-run on `abs_max_merge` of the two reads (entrywise max of absolute
values over the union pattern; a non-finite side gives way to the finite one). If that does not
fire, nothing is installed and the reported spread is the merged one. If it does, the one-point
factors are installed unchanged.

- The radius 0.1 is IPOPT's `point_perturbation_radius` default, adopted, not fitted. The band
  is insensitive to it: at the probe point the hs033 columns are `0.2` of `6.6`, spread 32.
- Cost: one `evals_values` on a solve the one-point rule fires; none otherwise, so no unscaled
  solve and no eval-count pin of an unfired solve moves.
- A problem the gate fires on for real keeps the factors it always had (SAWPATH: bit-identical
  factors, every SAWPATH cell's iterates identical to base except where the guard below decides
  differently).
- What it does not cover: a problem with genuinely small columns AND a near-zero-derivative column
  at the start keeps the one-point factors, artifact included. The guard below is the net for that
  case; it was not met on any measured cell.

## (2) The guard

A column-scaled `optimal` needs, for every component j of the caller-unit Lagrangian gradient
(`r_j`, the sided arms of the KKT measurement, in the caller's units):

    |r_j| <= tol                                                    (absolute)
    or
    |r_j| <= max(tol, 2^-40) * (|grad f_j| + sum_i |J_ij lambda_i|)   (componentwise, Oettli-Prager)

with `tol = optimality_tol` and lambda the caller-unit multipliers of both row blocks. It replaces
the ceiling. Implementation: `detail::caller_stationarity_guard`; refusals are counted in
`scaled_convergence_refusals` as before. **Neither arm reads a quantity of another component.**
Until the second review round the first arm was SNOPT-style normwise, `tol (1 + ||lambda||inf)`;
section (3) says why it went and what replaced its one job.

### Derivation of the threshold

*What `optimal` claims.* On an unscaled solve it claims `|r_j| <= tol` in the caller's units. On a
scaled solve the engine tests `obj d_j |r_j| <= tol`: the same number against a residual measured
in units the scaling chose. That is the right test when the scaling is right (each engine
component's terms O(1), so `tol` means "tol relative to the size of the terms"), and it is the
false-opt mechanism when it is not: a component whose engine terms are crushed far below `tol` is
invisible to it. The guard states the claim in units the scaling cannot choose.

*The componentwise arm is a backward error.* By Oettli and Prager (Numer. Math. 6, 1964; Higham,
*Accuracy and Stability of Numerical Algorithms*, 2nd ed., ch. 7), `omega_j = |r_j| / S_j`,
`S_j = |grad f_j| + sum_i |J_ij lambda_i|`, is the smallest epsilon such that (x, lambda) is an
exact stationary point in component j of a problem whose gradient entry and Jacobian entries of
column j are each perturbed by at most epsilon relative. `omega_j <= tol` says: the point is
exactly stationary for derivative data that agree with the caller's to `tol` relative. That is
the same number as the scaled test, read as relative accuracy of the data rather than as an
absolute residual. The ratio is invariant under every positive diagonal scaling of variables,
rows and objective (each term of the sum and the residual scale alike), which is why it is the
right currency for a test of a scaled solve; the arithmetic runs in engine units for that reason.
On an equilibrated problem (engine terms O(1)) the componentwise arm and the scaled test agree;
they part only where the scaling shrank a component's terms (the scaled test is then lenient:
refused here) or blew them up (stricter: nothing changes).

*Rounding.* Forming `r_j` in floating point commits up to `gamma_k S_j` (gamma_k = k u /(1 - k u),
Higham ch. 3, inner products), plus the evaluation's own rounding. A relative threshold below that
cannot be met reliably, so the componentwise arm reads `max(tol, 2^-40)`: `2^-40` is `gamma_k` at
`k = 2^13`, the same allowance the no-data floor uses. At the default `tol = 1e-6` it is inactive
(six decades of margin over rounding). This is also the guard's rounding-aware term: it is built
from the summands of exactly the rows that touch column j, so it needs no separate arm.

*Why an absolute arm.* With lambda = 0 a component's only summand is `|grad f_j| = |r_j|`, so
`omega_j = 1` whatever the residual: a purely relative test cannot accept a free variable's small
gradient. The absolute caller-unit test, the one an unscaled solve applies, is the natural
second arm. Together the two read `|r_j| <= tol max(1, S_j)` (above the rounding floor): the
guard's `measure` is `max_j |r_j| / max(1, S_j)`, the smallest tolerance the point passes at.

*No special cases.* lambda = 0 needs none; all summands zero gives `r_j = 0`, which passes; a
bound-active component's sided arm is the measurement's own (`z_j` adds no summand: where the arm
reads it, a residual is non-zero only when the sign-feasible price is 0). Non-finite or mis-sized
input refuses.

*Replace, not supplement.* The ceiling (`<= 1`, IPOPT's `dual_inf_tol`) is an absolute caller-unit
number with no unit-free meaning. It passed the hs033 point (exactly 1, by `<=`) and the
false-opt note's ALLINITC false optima (0.113), and it sat 1.3% from refusing SAWPATH `sqp-qn`'s
true optimum (0.987, a component of 7e12-sized cancelling terms) for reasons unrelated to
optimality. Kept beside the new guard it could only refuse true optima of that kind.

## (3) Second review round: the normwise arm goes (B2), a refusal must make progress (S3)

### B2: the normwise arm could certify a false point

The arm `|r_j| <= tol (1 + ||lambda||inf)` read the largest multiplier ANYWHERE. A free component
with residual 1 and summand 1 (not stationary to any tolerance under 1) passed it as soon as some
unrelated row was priced at `1e6`, including a row whose Jacobian is zero: the component's
threshold was set by a quantity that bears on another component, or on none. That is a
constructible false certificate (tests `AFarPriceDoesNotMoveAComponentsThreshold`, structurally
empty and stored-zero rows, and `AWrongSignResidualAtAnActiveBoundIsRefusedBesideAHugePrice`). The
arm is gone; the acceptance test for component j now reads only `r_j`, `grad f_j`, and
`J_ij lambda_i` over the rows touching column j.

Two candidates the review named were weighed and not adopted. A column-local multiplier measure,
`tol (1 + max_{i: J_ij != 0} |lambda_i|)`, is B2-proof but is the componentwise arm's weaker
cousin (it drops `|grad f_j|` and replaces a sum by a max of prices without their Jacobian
entries, so it still depends on the rows' units); on the traced numbers below it does not accept
SAWPATH's refused component either (its one row is priced 2.7e-3, so the threshold is
`1.003e-6` against a residual of `2.38e-6`). A rounding-aware term from the summands of the rows touching j is what the
componentwise arm's `2^-40` floor already is.

### What the normwise arm was for: SAWPATH `sqp-qn`, traced

The arm was added because, without it, SAWPATH `sqp-qn` m0 went from `optimal` (36 majors) to
`max_iter` with every later major refused. That run was traced with an instrumented scratch build
(the guard with the normwise arm switched off, a per-major dump of every component; never
committed; `arm2/trace/`):

- From major 36 on the scaled test passes at every major (to the 225th, where the run met the
  lane's budget: `max_iter`). From major 54 to the end (172 majors) exactly ONE component fails:
  index 8, the point value `p(1)` (column entry -1 in its defining equality `e3`, gradient
  `2 (p_1 - y_1) = 2.7345e-3`). Its residual is `g_8 - lambda_e3`, between `-2.17e-6` and
  `-2.43e-6` over those 172 majors, against its own terms `S_8 = 5.47e-3` (relative 4.4e-4).
- **x is at the optimum.** Every coordinate is within `9.6e-12` (relative to `max(1, |x*|)`) of
  the `default` configuration's accepted point, f within `4e-12` relative.
- **The error is in one multiplier.** `lambda_e3 = 2.73686e-3`; the `default` solve's is
  `2.73448e-3`, which is `g_8` to all digits. `p(1)`'s column has a single entry, so its
  component is exactly `g_8 - lambda_e3`: the price is off by 8.7e-4 of itself.
- **It is not a floating-point floor**, in either unit system. In caller units the exact price is
  a single subtraction away, and moving `lambda_e3` by `2.4e-6` moves the coefficient columns'
  components by at most `x_1^4 * 2.4e-6 ~ 1e-4` against their `S ~ 7e12`. In engine units
  (`obj = 5.1e-5`, `d_8 = 2`) the component's residual is `2.44e-10` against summands
  `S~_8 = 5.6e-7`, while the coefficient columns, whose engine summands are the largest
  (`1.7e3`), sit at `5e-12..3e-11` (relative `3e-15..4e-13`, their rounding level): `p(1)`'s
  engine residual is 8-50x above the engine's actual rounding floor and 4e-4 relative to its own
  terms. What it is below is the scaled iteration's resolution: the convergence test's
  `optimality_tol = 1e-6` by 4000x, and the walk QP's own `optimality_tol = 1e-9`, the tolerance
  to which each subproblem's multipliers are produced. Lowering the QP's proximal regularization
  to `1e-12` left it at `-1.9e-6` (verified); a QP tolerance of `1e-12`, or a dual regularization
  of `1e-12`, broke the solve before major 36 (`numerical_error` at 16 and 22), so the QP
  tolerance is the remaining limit by elimination and by magnitude, not by a run that removed it
  (inferred).

So the residual is a genuine stationarity error in the caller's units that the scaled iteration
cannot see, and its cause is the multiplier, not the point. The normwise arm accepted it on the
argument that "multipliers are only determined to `tol (1 + ||pi||)`"; for this component that is
false (its price is determined to rounding by its own column), and the same argument is what let
B2 through. The design therefore keeps the strict test and makes the refusal fix the price.

### S3: what a refusal now does

1. **The multiplier polish** (`detail::polish_stationarity_multipliers`). At the refused point,
   same x and same evaluation (no model call), the row prices are re-estimated by weighted least
   squares:

       min_dlambda || W (r~ + J~_U' dlambda) ||_2,   W = diag(1 / min(1, max(obj d_j, S~_j)))

   over the free (not bound-active) components and the rows `U` = every equality row and every
   inequality row with a positive price (the others keep theirs). The weight is derived, not
   fitted: component j must meet the engine test `s~_j <= tol` and the guard
   `s~_j <= tol max(obj d_j, S~_j)`, so `min(1, max(obj d_j, S~_j))` is the size against which its
   residual is judged, and `W r~` reads every component against what a certificate needs of it.
   The columns of `W J~_U'` are normalized to unit 2-norm; the quasi-definite system
   `[[I, M], [M', -delta^2 I]]` is factorized once through `hven::linear` (the SQP's own factor
   options) and refined twice toward the unregularized least squares -- the M8 QPC-S
   stationarity witness's construction, carried to the NLP. The witness factorizes densely with
   `delta = 1e-8`; the polish runs on the SQP's factor, whose sparse arm perturbs any pivot under
   `1e-8` of the matrix (MKL's symmetric-indefinite default), so it uses `delta^2 = 1e-8`: the
   regularization is then its own, not the backend's substitute. Measured on a fixture (first
   draft, `delta = 1e-8`, sparse arm): a weak direction of singular value ~5e-8 kept half its
   misfit after the refinements; at `delta^2 = 1e-8` a direction of singular value 3.5e-3 is
   fitted to `5e-9` of a residual of 10 (`RefinementReachesTheUnregularizedLeastSquares`). A
   direction near or below `delta` stays under-fitted; the candidate then fails the
   re-measurement and the refusal stands. It proposes; it never certifies:
   the candidate is re-measured from scratch (`measure_kkt`), and adopted only when the engine's
   convergence test (stationarity, feasibility, complementarity) AND the guard pass at it. A
   negative inequality price is no candidate (the export's sign sweep would zero it). One
   factorization per refusal, counted in `stationarity_polishes`; adoptions in
   `stationarity_polish_adoptions`. The certificate the solve returns is then the one read at the
   prices it returns.
2. **If the polish does not resolve it**, the major is refused and the solve iterates on (the
   point may be wrong, not only the prices: hs033's crushed component has no row to move).
3. **The bounded honest exit.** The guard's best measure over the refusal streak is tracked; when
   `kRefusalStallWindow = 10` refused majors pass without it falling by 10% (the restoration stall
   rule's factor), the solve ends `kStalled` with the new `StopReason::kCallerStationarityStalled`
   at the point the scaled test passed. It is labelled `kAcceptable` (the existing weaker status;
   stop reason `kNone`, the exit named in the message) only when every caller-unit component passes
   the guard at `termination.acceptable_stationarity_tol` (1e-2) and the point passes the rest of
   the acceptable tier: for this exit the acceptable tier reads the caller-unit stationarity in
   place of the engine's, which passed the scaled test and says nothing. A crushed component with
   `r_j = 1` (hs033) is therefore `stalled`, never `acceptable`. The window is a chosen constant
   (10 majors: the traced approach on SAWPATH halved the measure every major, so 10 majors without
   10% is not a convergent approach), recorded as such.

Why not the other liveness routes the review listed. A tightened per-variable scaled tolerance on
the refused components cannot help by itself: the trace shows the component sitting below the
QP's own resolution, which a convergence-test tolerance does not move. Re-scaling the refused
columns mid-solve (raising `d_j` until `S~_j >= 1`, which makes the scaled test imply the
componentwise one) would let the iteration resolve such a component itself, but it changes the
engine problem under the L-BFGS memory, the trust radius, the funnel and the hot factorization; it
is not attempted here and is recorded below. An unscaled fall-back cannot certify SAWPATH at all:
its coefficient columns' caller-unit rounding floor (`u * 7e12 ~ 1e-3`) is above every absolute
tolerance (false-opt note, part (b)).

## Prior art

Sources read for facts, never copied. SNOPT: the published paper and the user guide only.

### SNOPT's test, verified at the source (the owner's question)

The previous text said SNOPT's test is `|d_j| <= tau_D (1 + ||pi||inf)` "(GMS 2005, section 2.11)"
without quoting it. Read in the paper itself -- Gill, Murray and Saunders, "SNOPT: An SQP
Algorithm for Large-Scale Constrained Optimization", *SIAM Review* 47(1), 2005, pp. 99-131,
section 2.11 "Convergence Tests", equation (2.9), p. 108:

> Let tau_P and tau_D be specified small positive constants, and define
> tau_x = tau_P (1 + ||x||inf), tau_pi = tau_D (1 + ||pi||inf). The SQP algorithm terminates if
> c_i(x) >= -tau_x, pi_i >= -tau_pi, c_i(x) pi_i <= tau_pi, |d_j| <= tau_pi, (2.9)
> where d = g(x) - J(x)^T pi.

(the paper's generic problem (GNP), `c(x) >= 0`). The citation was right as a statement of the
paper. Three things around it were not:

- **The shipped test is stated differently.** *User's Guide for SNOPT Version 7* (Gill, Murray,
  Saunders, June 16 2008), section 7.7 "Description of the optional parameters", "Major optimality
  tolerance", equation (7.2), p. 76: `maxComp = max_j Comp_j / ||pi|| <= d` (default `1.0e-6`),
  with `Comp_j = d_j min{x_j - l_j, 1}` if `d_j >= 0` and `-d_j min{u_j - x_j, 1}` if `d_j < 0`,
  the `d_j` reduced gradients from the final QP's duals. It divides by `||pi||` (a norm the guide
  does not define at that point), not `1 + ||pi||inf`, and weights each residual by its distance
  to a bound, capped at 1.
- **SNOPT applies it to the scaled problem.** The guide (section 7.7, "Minor feasibility
  tolerance": "If Scale option >= 1, feasibility is defined in terms of the scaled problem";
  section 8, the solution print: with Scale option > 0 the optimality keys "are made on the scaled
  problem"; section 7.7, "Scale option": default 1 for nonlinear problems) and the paper (its
  section 7.1 runs: "Linear constraints and variables are scaled (Scale option 1)"). So "SNOPT's test evaluated in the caller's units" was a hven construction,
  not SNOPT's practice, and the claim that "a hven `optimal` on a column-scaled solve is never
  weaker than SNOPT's major optimality test" was an overstatement: the two tests are in different
  units and different normalizations. That sentence is withdrawn with the arm.
- **The rationale was hven's, not SNOPT's.** Neither source justifies the `(1 + ||pi||)` factor as
  "multipliers are only determined to that accuracy"; the note had supplied that reading.

### What each solver does when the scaled test passes and an unscaled one does not

| solver (source read) | units of the stationarity test | what follows such a point | weaker status |
|---|---|---|---|
| IPOPT 3.14 (`IpOptErrorConvCheck.cpp`) | scaled overall error <= `tol` AND unscaled `dual_inf_tol` (1), `constr_viol_tol` (1e-4), `compl_inf_tol` (1e-4), one conjunction | nothing specific: the iteration continues; no counter, no remedy | `acceptable_iter` (15) consecutive iterates within `acceptable_tol` (1e-6), `acceptable_dual_inf_tol` (1e10), `acceptable_constr_viol_tol` and `acceptable_compl_inf_tol` (1e-2) -> `Solved_To_Acceptable_Level`; else `Maximum_Iterations_Exceeded` |
| Uno (`DefaultOptions.cpp`) | IPOPT's: `tight_unscaled_stationarity_tolerance` 1, `tight_unscaled_primal_infeasibility_tolerance` / `..._complementarity_tolerance` 1e-4 | as IPOPT | `acceptable_tolerance` 1e-6, `acceptable_unscaled_*` (stationarity 1e10), `acceptable_iteration_threshold` 15 |
| Knitro (user guide "Termination criteria", return codes) | the scaled problem ("the optimality conditions apply to the scaled form of the problem"); no unscaled stationarity test | none; the documented remedy is tighter tolerances or `scale = no` | -100 `KN_RC_NEAR_OPT` ("appears to be optimal, but desired accuracy in dual feasibility could not be achieved"), -101..-103 |
| SNOPT 7 (paper, guide; above) | the scaled problem | none | paper Table 1 `e` "essentially optimal (optimal if tau_P or tau_D were increased by a factor of 10)"; guide section 8, INFO 41 "current point cannot be improved" |
| OSQP (`auxil.c`) | the UNSCALED residuals by default (`scaled_termination` off; D, E, c undone) | iterates to the limit | at `max_iter` / time limit, `check_termination(approximate)` with `eps_abs`, `eps_rel` x10 -> `OSQP_SOLVED_INACCURATE` |
| Clarabel (`info.rs`) | de-equilibrated residuals | iterates | `AlmostSolved` at reduced tolerances, checked only at `MaxIterations` / `MaxTime` / an error |
| WORHP | a `ScaledKKT` option; SCIP's WORHP interface groups `AcceptableSolutionSKKT`, `AcceptableSolutionScaled`, `AcceptablePreviousScaled` as "a feasible point but KKT are violated in unscaled space" | manual not reachable (login) | those acceptable statuses |
| Arioli, Demmel and Duff 1989 (SIMAX 10) | componentwise backward error for sparse Ax = b; denominators at rounding level switch to a normwise denominator | | the mixed componentwise / normwise criterion |

**Where hven follows and where it departs.**

- No solver read re-estimates multipliers when its unscaled test refuses a scaled-converged
  point: SNOPT and Knitro make no unscaled test; IPOPT and Uno test a coarse absolute backstop and
  iterate on. hven's guard is stricter in the caller's units than any of them (componentwise, at
  `optimality_tol`), and the polish is what lets it stay that strict without losing a true
  optimum whose only fault is a price below the scaled iteration's resolution.
- The polish is the classical least-squares multiplier estimate at a fixed x (as active-set SQP
  methods use for first-order multiplier estimates; inferred from the literature, not cited to a
  section here), read in the guard's componentwise weights, and built exactly as hven's own QP
  stationarity witness (M8 QPC-S) builds its least squares.
- The honest exit follows SNOPT's INFO 41 and Knitro's -100 in kind (a named stall rather than
  an iteration limit) and IPOPT's acceptable tier in the weaker label, with the stationarity half
  of that tier read in the caller's units for this exit.
- The componentwise arm remains new among these solvers; the mixed structure follows Arioli,
  Demmel and Duff. hven's switch between its arms is a disjunction of two component-local tests,
  not their rounding-level switch.
- *The confirmation read follows IPOPT's equilibration-based scaling* (Jacobians read at points
  perturbed by `point_perturbation_radius = 0.1` relative to `max(1, |x|)`), deterministic and
  only when the gate would fire, and used as a veto rather than as an average, because averaging
  moved SAWPATH's factors and lost a configuration.

## Evidence, first round (the normwise arm; superseded where section (3) says so)

Base `0df64eaf3` (origin/m8), branch `0721f09a1`, both Release lane binaries (`hven_pin_sha`), the
co-run protocol of the header. A cell is identical when every `.out` column matches,
`hven_pin_sha` and wall-clock columns aside (`tools/movers2.py`). Prototype arms (scratch builds,
never committed): `guard-only` = the componentwise guard without the confirmation read (no
normwise arm; with lambda = 0 at these points the two forms coincide); `merged-factors` = the
confirmation read installing the merged factors; `strict` = both, with the absolute arm
`|r_j| <= tol` instead of SNOPT's.

### The band (hs033 and HS33, `x0_perturb_rel` 1e-12 / 1e-10 / 1e-8 / 1e-6, members x1..x5,
`default` and `sqp-qn`; 80 cells, of which the 1e-10 and 1e-8 rows are the 40-cell band)

| arm | 1e-10 + 1e-8 (40 cells) | 1e-12 + 1e-6 (40 cells) |
|---|---|---|
| base | **24 `optimal` at major 0, caller stationarity 1** (false); 16 optimal | 40 optimal |
| guard-only | 24 `max_iter` at f = -3 (every step 0 from major 1; 301 refusals each); 16 optimal | 40 optimal |
| merged-factors | 40 optimal | 40 optimal |
| **branch** | **40 optimal**, 4..7 majors, caller stationarity <= 2.4e-8 | 40 optimal, identical to base |

On the branch none of the 80 fires the gate. All 32 movers (`movers-largepert.txt`) end at one of
HS33's two KKT points: f = -4 at (0, 0, 2), the unperturbed start's answer, or f = -4.5858 at
(0, sqrt 2, sqrt 2), the global one, with caller-unit stationarity <= 2.4e-8. 24 are the false
optima; 8 are fired solves of base that were already optimal (5..108 majors) and now run unscaled.

### SAWPATH, every cell (TRAIN member 0 and members x1..x5, 4 configurations; 24 cells)

Statuses: base 21 optimal, 3 failing (`sqp-qn` x1 and x4 `max_iter`, x5 `numerical_error`); branch
the same 21 optimal and the same 3 failures, the same status each. The gate fires on all 24 with
the same spread (`6.87e10`) and bit-identical factors; every cell pays the one extra Jacobian read
(`eval_jac`, `evals_values` +1). 21 cells have identical iterations; three `sqp-qn` cells stop
earlier at the same optimum:

| cell | base majors (ceiling refusals) | branch majors (refusals) | f base -> branch | max_j |x_j - x*_j| / max(1, |x*_j|) |
|---|---|---|---|---|
| `sqp-qn` | 44 (8) | 36 (0) | 750.45894675974705 -> 750.45894675954787 | 2.0e-9 |
| `sqp-qn` x2 | 64 (2) | 62 (0) | 750.45894675975092 -> 750.45894675971783 | 3.4e-10 |
| `sqp-qn` x3 | 40 (3) | 37 (0) | 750.4589467591145 -> 750.45894675901275 | 3.3e-11 |

x* is the `default` configuration's accepted point. The base refused these iterates because some
component's caller-unit residual exceeded 1 (a component of ~2e5..7e12-sized cancelling terms).
The branch accepts them: the reported caller-unit stationarity of the returned point is 82..177
(base 0.006..0.99), every component within the guard (measure below), the point within 2e-9 of
the optimum. They are true optima, accepted earlier.

The guard's measure at every accepted SAWPATH point (`guard_table.md`; instrumented build):
`default`, `sqp-ipm`, `sqp-ssn`: <= 4.1e-10 (all but two <= 4.7e-16); `sqp-qn`: 7.3e-10..5.1e-8.
The margin to `optimality_tol` is at least 20x. The hs033 false point's measure is 1.

**The strict arm (absolute `|r_j| <= tol` instead of SNOPT's).** `sqp-qn` SAWPATH m0 went from
`optimal` to `max_iter` (190 refusals) and x3 needed 22 refusals: the component of `p(1)` (terms
~5e-3) stays at a caller-unit residual of 2.4e-6 (relative 4e-4) that the scaled iteration does not
resolve. That is what the normwise arm accepts (section (2)).

### TRAIN and the gate-firing members

| leg | cells | identical | status / iteration movers | other changes |
|---|---|---|---|---|
| TRAIN, member 0, 4 configurations (the ainf-fix-v3b cell set) | 547 | 539 | 1: SAWPATH `sqp-qn`, optimal 44 -> optimal 36 (above) | 3: SAWPATH `default`, `sqp-ipm`, `sqp-ssn`, the extra Jacobian read only |
| members x1..x5 of the 9 problems whose rule fired on the false-opt base, 4 configurations | 180 | 160 | 2: SAWPATH `sqp-qn` x2, x3, optimal -> optimal (above) | 18: the other SAWPATH member cells, the extra Jacobian read only |

The 4 TRAIN `sqp-ssn` cells without a row (BRITGAS, DECONVC, STEENBRG, YORKNET) throw the existing
SSN start-price error in both arms, with the same last stderr line. On TRAIN and the members the
gate fires only on SAWPATH (24 cells, `gate_cells.py`), in both arms, with the same spread: the
confirmation read vetoed nothing there, and the 8 other problems of the members leg (ALLINITC,
BT12, BT8, HS61, READING6, TRY-B, hs033, HS33) are bit-identical. No `optimal` row has a NaN
stationarity or complementarity in either arm.

**Every mover, verified.** Band: 32 cells, all `optimal` at a KKT point of HS33 (24 were false).
SAWPATH: 3 `sqp-qn` cells, `optimal` -> `optimal` within 2e-9 of the optimum, earlier. No cell
went from solved to unsolved or changed status otherwise. Every mover was re-run alone (one
process, `MKL_NUM_THREADS=1`) in both arms and reproduced (`solo_check.txt`).

### Suites and mutants

Suites (`linux-clang-release` and `linux-clang-debug` presets, `-DHVEN_SIMD_ARCH=x86-64-v3`, Debug
`--timeout 3000`, at `78543cdbc`): Release 4528 passed of 4528 run, Debug 4528 of 4528 (4530
registered each: 2 disabled `EqpRefinementAb` batteries are not run, and `FailByDesignControl` is skipped by design, as on m8).

Mutants (`mutants.txt`; each applied alone, `hven_sqp_tests` column-scaling and guard tests run):
no confirmation read (killed by the band solve test and the +2 eval pins); the confirmation read
installing the merged factors (killed by the two rule-point tests); no `(1 + ||lambda||inf)` in
the normwise arm (killed by the normwise-arm test); no componentwise arm and no rounding floor
(each killed by the floor test); the guard always accepting (killed by eight tests, including
both pre-existing hidden-gradient solve tests); the old ceiling back in place of both arms
(killed by four guard tests). 7 of 7 killed.

## Pins moved

- `evals_values` of a fired column-scaled solve is the kOff solve's `+ 2` (was `+ 1`): the shared
  driver-exit helper of `test_column_scaling.cpp` (used by `TheScaledSolveIsTheUnscaledSolveOfTheScaledModel`,
  `ACertifiedExitMapsTheFeasibilityPrice`, `ARestorationExitAtTheCapMapsTheFeasibilityPriceToo`)
  and `AFiredDecisionIsCarriedWithoutAProbe` (a re-read costs 2 over a carried decision).
- `docs/options-reference.md` regenerated (the guarantee paragraph).
- No golden trace line, options dump or unfired solve's eval count moves: the read runs only when
  the one-point rule fires, and the guard only on column-scaled solves.
- Second review round (declared): `SqpCounters` gains `stationarity_polishes` and
  `stationarity_polish_adoptions` (appended last among the direct fields): `sizeof(SqpCounters)`
  1952 -> 1968 (`test_callback.cpp`), 143 -> 145 direct `Index` fields (`test_threads.cpp`),
  `kSqpCountersFieldCount` 139 -> 141 (`test_json_lines_trace_sink.cpp`), the two inline
  `solve.end` golden strings there, and `tests/trace/golden/trace_v1/sqp_complete.jsonl`
  re-derived (`HVEN_REGEN_GOLDENS=1`; the diff is the two new keys, value 0, on each of its two
  `solve.end` lines, nothing else). `StopReason` gains `kCallerStationarityStalled` = 19
  (`caller_stationarity_stalled`): the stop-reason count pin 19 -> 20 and the spelling table in
  `test_json_lines_trace_sink.cpp`, the labelable table (7 -> 8 pairs) in `test_sqp_solver.cpp`.
  The hidden-gradient warm-start tests (`ScaledConvergenceGuard.*`) no longer count a refusal: the
  guard's refusal is resolved by an adopted polish at the warm point. `docs/options-reference.md`
  regenerated. No options dump, eval count or unfired solve moves.

## Review fixes

An outside read of the branch raised five findings; each was reproduced by a failing test on
`a20d51a6b` first, then fixed in its own commit (the acceptance arms, what follows a refusal and the
no-data floor are untouched).

1. **Bound activity in caller units.** The guard compared `x~ - l~` with `feasibility_tol`; `x - l = d_j
   (x~ - l~)`, so with `d_j = 2^30` a point one caller unit inside its lower bound was active and its
   positive grad L accepted as a bound price. The threshold is `feasibility_tol / d_j`, shared by the
   guard and the history rows' `caller_unit_stationarity` (now in `detail`).
4. **The confirmation read can fail.** A probe `EvaluationError` aborted the solve, a non-finite probe
   Jacobian entry was replaced by the first read's value ("confirming" without a confirmation), and
   `x + step` could overflow. `column_probe_point` returns `nullopt` when no direction is finite and
   steps down on overflow; no probe, a thrown `EvaluationError` or a non-finite stored entry vetoes the
   scaling, the attempted read charged (`evals_values` = unscaled + 2). A coordinate the caller left
   outside its box is still probed where it is, as documented (not changed).
5. **Carried decisions.** `SqpWarmState` now carries `ColumnDecisionPolicy` (mode, effective gate,
   effective factor limit, no-data floor) beside the factors; a receiving solve with any other policy,
   or a record with none, re-runs the rule and both reads.
6. **Guard input contract.** Non-finite or non-positive tolerances, a mis-sized or non-positive
   `per_var_tol`/`d`, non-finite prices (also on structurally empty rows), non-finite `x` and a NaN box
   all fail closed.
7. **Cleared-dual exit.** On the non-finite-subproblem exit the prices are zeroed, but the declared
   stash was built after that, with `z_at` the old `z`, and passed `finish`'s price match: the shared
   stationarity/complementarity described old `z`. The stash now marks the dual half unmeasured there
   (NaN), as the failed-restoration arm does; `z` is zeroed after, with no diagnostic left describing it.

Evidence. Failing-first on `a20d51a6b` (Release): findings 1, 6, 7 and the throw/overflow cases of 4 and
finding 5's three option changes fail; the probe-NaN case and the no-provenance case of 5 are covered by
the same tests but were not separately run on the old tree (the first aborts on the throw, the second
needs the new field). Full ctest Release and Debug: 4535/4535 each. TRAIN sweep (547 cells: 141 problems
x default/sqp-qn/sqp-ssn/sqp-ipm, 17 deadline cells skipped), Release lane binaries at `a20d51a6b` and
`c223f0580`, one process per physical core, `MKL_NUM_THREADS=1`: 543 cells identical on every column
(timing aside), 0 differ, and the 4 `sqp-ssn` cells (BRITGAS, DECONVC, STEENBRG, YORKNET) that throw the
pre-existing SSN start-price error do so with the identical last stderr line in both. No mover.

## Evidence, second review round (B2 and S3)

Three Release lane binaries, built as the first round's were: **m8** `0df64eaf3` (outputs reused
from the first round, `legs/*-base`), **branch** `4c077603e` (the normwise arm, the review fixes;
rebuilt from that tree), and **arm 2** (this round's code, committed as `cc904318c`; `hven_pin_sha` `wip-arm2`). Co-run protocol of the header (one process per physical core of one
`box-lane` lane, `MKL_NUM_THREADS=1`, 300 iterations, 600 s). Counters and statuses only. Data:
`docs/notes/data/2026-12-stat-guard/arm2/` (movers files, the trace, the x check, mutants, tools).

| leg | cells | vs branch: identical / movers / other | vs m8: identical / movers / other |
|---|---|---|---|
| band (hs033, HS33; 4 perturbation levels x5 members x 2 configurations) | 80 | 80 / 0 / 0 | 48 / 32 / 0 (the first round's 32, unchanged) |
| SAWPATH, every cell (member 0 and x1..x5, 4 configurations) | 24 | 21 / 0 / 3 | 0 / 3 / 21 |
| members x1..x5 of the 9 problems the rule fired on (false-opt base), 4 configurations | 180 | 178 / 0 / 2 | 160 / 2 / 18 |
| TRAIN, member 0, 4 configurations (the ainf-fix-v3b cell set) | 547 | 542 / 0 / 1 (+4 no row, as before) | 539 / 1 / 3 (+4 no row, as before) |

**The band** stays free of false optima and fully solved: 80 of 80 `optimal`, caller-unit
stationarity <= 2.4e-8 on every row, and the gate fires on none of them (the confirmation read), so
the guard and the polish never run there; arm 2 is bit-identical to the branch on all 80.

**SAWPATH: no true optimum lost, and none delayed.** All 21 optima of m8 and of the branch are
`optimal` under arm 2; the same 3 `sqp-qn` cells fail as before, with the same status each
(`max_iter` x1, x4; `numerical_error` x5), bit-identical to the branch. The 3 cells the
normwise arm used to accept now hit the guard, are polished once, and are adopted at the SAME
major the branch accepted at -- zero refusals:

| cell | m8 majors (ceiling refusals) | branch majors (normwise arm) | arm 2 majors | arm 2 polishes / adoptions | max_j |x_j - x*_j| / max(1, |x*_j|) | caller stationarity m8 / branch / arm 2 |
|---|---|---|---|---|---|---|
| `sqp-qn` | 44 (8) | 36 | 36 | 1 / 1 | 2.0e-9 | 0.99 / 121 / 94 |
| `sqp-qn` x2 | 64 (2) | 62 | 62 | 1 / 1 | 3.4e-10 | 0.10 / 83 / 16 |
| `sqp-qn` x3 | 40 (3) | 37 | 37 | 1 / 1 | 3.3e-11 | 0.0062 / 5.0 / 1.4 |

x* is the `default` configuration's accepted point, read with an instrumented copy of arm 2
(`xcheck.txt`; the instrumentation only prints the iterate, `trace/xcheck-instrumentation.diff`).
f agrees with the branch's to all printed digits on each cell. The caller stationarity of a
polished point is still far above `optimality_tol` in absolute terms: it is the coefficient
columns' cancellation (terms ~7e12), within the componentwise arm by >= 3e4x; the polish did
not have to, and does not, move it to the absolute scale. On the 18 SAWPATH member cells of the
other configurations and the 3 polished cells, the extra Jacobian read is the only m8 difference;
the 3 polished cells also differ from the branch in the backend's solve tallies
(`backend_symbolic_analyses`, `backend_solves_*`: the polish's one factorization and its three
solves) and in the reported residuals.

A first draft of the polish used the witness's `delta = 1e-8` on the SQP's sparse factor
(`*-d8` legs, never committed): there SAWPATH `sqp-qn` m0 was polished at major 36 and 37
without adoption (2 refusals) and adopted at 38, x2 at 63 (1 refusal). That is the backend's
pivot perturbation under-fitting the least squares (section (3)); at `delta^2 = 1e-8` every one
is adopted at the first scaled-converged major.

**Members and TRAIN.** The members leg moves exactly the two polished SAWPATH members against
the branch (prices and residuals only), and against m8 the same two movers and 18 extra-read
cells as the first round. On TRAIN the only cell that differs from the branch is SAWPATH
`sqp-qn` (polished; same majors, same f); against m8 it is the first round's single mover
(`sqp-qn` SAWPATH, 44 -> 36) and the three SAWPATH cells that pay the extra Jacobian read. No
other TRAIN cell reaches the guard (only SAWPATH fires the gate), so no other cell runs the
polish; `stationarity_polishes` is non-zero on that one cell alone. The 4 `sqp-ssn` cells without
a row (BRITGAS, DECONVC, STEENBRG, YORKNET) throw the existing SSN start-price error with the
same last stderr line as the branch's. No `optimal` row has a NaN stationarity or
complementarity. Every cell that differs from the branch (the three polished SAWPATH `sqp-qn`
cells) was re-run alone (one process, `MKL_NUM_THREADS=1`) and reproduced every column, wall-clock aside (`solo_check.txt`).

**The honest exit, on a fixture.** No measured cell reaches it (no refusal survives a polish on
any leg). `CrushedComponentModel` (`tests/sqp/test_column_scaling.cpp`) is the class it exists
for: a component no row touches, its engine gradient ~1e-8 of its caller value under the
objective factor. With caller residual 0.1 the solve ends `stalled`
(`caller_stationarity_stalled`) at major 11 (11 refusals: the first sets the best measure, ten more do not improve it; 11 polishes, 0 adoptions) instead of
running to the 300-major cap; with 1e-3 (inside `acceptable_stationarity_tol`) it is labelled
`acceptable`, the exit named in the message.

### Tests and mutants

New or changed tests (`tests/sqp/test_column_scaling.cpp` unless noted):
`AFarPriceDoesNotMoveAComponentsThreshold` (B2: an unrelated row priced 1e6, a structurally empty
row and a stored-zero row priced 1e6, and the same in engine units), `AWrongSignResidualAtAnActiveBoundIsRefusedBesideAHugePrice`,
`AnInaccuratePriceOnASmallComponentIsRefused`, the `StationarityPolish` suite (re-estimation at
the same x in caller and engine units, nothing proposed without a row, sign-infeasible
inequality price, invalid input, misfit shared by each component's own scale, a bound-active
column not fitted, refinement to the unregularized least squares),
`ACallerUnitGradientAColumnFactorHidIsRefusedThenPolished` and `TheCeilingDividesByTheObjectiveFactorOnTheDefaultPath`
(a refusal followed by progress: polished and adopted at the warm point, `major_iters` 0),
`AnUnresolvableRefusalEndsStalledNotAtTheCap` (the bounded honest exit and its `acceptable`
label), `Rf1AcceptableLabel.OnlyTheFailureExitsAreLabelable` (`test_sqp_solver.cpp`, 8 labelable
pairs), the status message (`test_status_mapping.cpp`), the trace spelling
(`test_json_lines_trace_sink.cpp`).

Mutants (`mutants-round1.txt`, `mutants-round2.txt`; each applied alone, `hven_sqp_tests` rebuilt,
the guard/polish/column-scaling tests run): the normwise arm restored (killed by the B2 tests and the
scaling-invariance test); a polish candidate adopted without its re-measurement, or without the
guard (killed by the stall test); no polish (killed by the warm-start polish test); the stall
window never reached, or every refusal counted as progress (killed by the stall test); the
acceptable label reading the engine stationarity (killed by the stall test); the componentwise
arm removed; the guard always accepting (26 failures). Three survived the first round and got
tests: uniform weights in the least squares, bound-active columns fitted, no refinement steps;
all three are killed in round 2. 13 of 13 killed.

### Suites

`linux-clang-release` and `linux-clang-debug` presets, `-DHVEN_SIMD_ARCH=x86-64-v3`, `--timeout 3000`,
at `cc904318c`: Release and Debug each 4545 run, 0 failed (4547 registered: the 2 disabled
`EqpRefinementAb` batteries are not run; `FailByDesignControl` is skipped by design, and Debug also
skips its five long-fixture tests, the same seven as the first round's Debug run). The evidence
binaries were built before `clang-format`, one source comment (the `qp.mode` site scanner's
annotation on the polish's solve) and one header doc comment (`sqp_options.h`); the committed
code differs from them by whitespace and comments only.

## Re-review fixes (stasis, work ceiling, solve failures, counters)

A scoped outside review of the B2/S3 round (`a20d51a6b..0d9c190a7`) found no path to a false
`optimal` and three should-fix items and a nit. Each was fixed failing-test-first, one commit each.

1. **The stall exit fires only on stasis.** The window ended the solve `kStalled` when the guard's
   best measure had not fallen 10% over 10 refused majors, without asking whether the iterate had
   stopped (the S3 fixture itself inched toward its optimum), and it survived elastic/restoration
   activity. Ruled rule, now `detail::RefusalWindow`: the exit needs `kRefusalStallWindow = 10`
   refused majors that each left x unchanged to rounding level, componentwise
   `|dx_j| <= 10 eps max(1, |x_j|)` (`kGuardStasisRoundingFactor`, the engine's variables), AND a
   best measure that did not fall by 10%. Movement beyond that level restarts the window at that
   refusal; so does `enter_restoration` (`reset()`; the one entry of every elastic and restoration
   phase). Tests: slow progress must not stall (eps = 100: z advances every major, measure constant
   or 100 -> 24 over the 300 majors; ends at the cap); true stasis still stalls (x frozen after one
   step at eps = 1e-3: `acceptable`; z = 1e14 advancing 0.1 per major, 1e-15 of its size: `stalled`);
   `RefusalWindow` unit tests (stasis-only completion, movement restart, rounding-level movement,
   falling measure, `reset()`). **Not covered by an integration test:** a restoration entry inside
   a refusal window (no column-scaled fixture reaches one); the `reset()` call in
   `enter_restoration` is verified by inspection and the unit test of `reset()` only.
   *Fixture note:* the first fixtures (eps = 0.1) passed in Release and failed in Debug: the engine
   gradient there (~1e-9) is the QP's own tolerance and the step flips between builds; eps = 100 is
   clear of it and identical in both (checked).
2. **The polish respects `max_factorizations`.** It factorized with the ceiling checked only later,
   and the factorization was uncounted. Now the ceiling is polled before the polish (at or over it
   no polish runs, the refusal stands, the limit ends the solve `kWorkLimit`) and each polish
   factorization taken is charged to `factorizations`. Tests: zero cap, at cap, caps 2..20 (exactly
   the cap spent; factorizations = one ordinary per major + one per polish). **Pin moved:** the
   `factorizations` of every column-scaled solve that polishes, +1 per polish. On the measured sets
   that is SAWPATH `sqp-qn` only (TRAIN: 47398 -> 47399, one polish; the other two SAWPATH `sqp-qn`
   ensemble members that polish: +1 each); statuses, iterations and every other column unchanged.
3. **A polish solve failure is no proposal.** The `try` ended before the refinement solves. Now
   the factorization and all three solves sit under one `catch (const std::exception &)`: the dense
   arm's `BackendError` and a platform session's raw `std::runtime_error` both mean "no proposal".
   A boundary-level test cannot reach it (no input makes a healthy solve throw), so a seam was
   added by the repository's convention (docs/testing.md, "A tenth seam"):
   `SolveThrowInjector`, `HVEN_TESTING`-gated at the top of `SymmetricFactor::solve`/`solve_single`
   in the two Apache-2.0 adapter files; `SqpPolishSolveSeam.*` throws at each of the three solves
   under both dense policies. Production cost: none (compiled out). The Accelerate hook mirrors
   the MKL one and is compiled by the macOS CI lane.
4. **Counters.** `stationarity_polishes` / `stationarity_polish_adoptions` are declared AFTER
   `witness`, so every offset the struct had before stat-guard (`qpd`, `witness`) is preserved. The
   table keeps them last among the direct fields, so the offsets-increase assert, the JSON key
   order, the trace goldens, the field count and `sizeof` (1968) are unchanged. The prose no longer
   says "one factorization each": the counter counts polishes entered; each that reaches its
   factorization is charged one in `factorizations`.

### Evidence

Failing first, Release, against the pre-fix source (`0d9c190a7`) with the final tests (the test
files and the injector hooks copied in; `RefusalWindow` tests removed, being new API): the
slow-progress test fails (stalled after 11 majors, `kCallerStationarityStalled`; z at 2047), the
ceiling test fails (polishes uncharged), and the seam test fails with the raw
`std::runtime_error` escaping the polish. The true-stasis test passes before and after, as it must.

Merged tree (`origin/m8` cc6717b33 merged; no conflicts): ctest Release 4560 run, 0 failed
(4562 registered; `FailByDesignControl` skipped, the 2 disabled `EqpRefinementAb` not run).
ctest Debug see the PR; counts are in the report that closed this round.

TRAIN 547 cells (141 problems x 4 labels less the 17 deadline-truncated), one process per physical
core, `MKL_NUM_THREADS=1`, counters and statuses only. Against m8 cc6717b33 (a fresh base sweep):
543 bit-identical; **SAWPATH `sqp-qn`** optimal -> optimal, 44 -> 36 majors, 8 refusals -> 0, one
polish adopted (the intended change); SAWPATH `default`, `sqp-ipm`, `sqp-ssn`: only the extra
Jacobian read of the confirmation read (`eval_jac`, `evals_values`, `harness_eval_jac`). The four
`sqp-ssn` cells that threw the SSN start-price error on older m8 now run on both sides and are
identical (BRITGAS 36, DECONVC 197, STEENBRG 170 optimal; YORKNET `numerical_error` at 12, as on
m8). Against the pre-fix branch rows (`arm2`): 542 bit-identical, one cell differs, SAWPATH
`sqp-qn`, in `factorizations` only (+1, the charged polish); the four SSN cells are absent from
the pre-fix rows. The 80-cell perturbation band: 80/80 optimal, bit-identical to the pre-fix
rows. The 24 SAWPATH cells: statuses unchanged (21 optimal, 2 max_iter, 1 numerical_error); three
`sqp-qn` cells differ from the pre-fix rows in `factorizations` only (+1 each).

## Open for a ruling

- **The reported caller-unit stationarity of an accepted point can still be large.** SAWPATH
  `sqp-qn` returns `optimal` with `stationarity` 1.4..94 (branch 5..121; m8 0.006..0.99): the
  coefficient columns' ~7e12-sized cancelling terms, within the componentwise arm by >= 3e4x. A
  true optimum (x within 2e-9 of `default`'s), and the contract says why the number can be large;
  a user reading `stationarity` alone will still be surprised.
- **The honest exit is a new `StopReason`** (`kCallerStationarityStalled`, value 19), a public
  enum change on the M8 branch, and its window (10 refused majors without a 10% fall of the
  guard's measure) is a chosen constant. No measured cell reaches it.
- **Re-scaling the refused columns** (raising `d_j` until `S~_j >= 1`, so the scaled test
  implies the componentwise one) would let the scaled iteration itself resolve a refused
  component whose point, not only price, is wrong. Not attempted: it changes the engine problem
  under the quasi-Newton memory, the radius, the funnel and the hot factorization. Today such a
  point ends `stalled` instead.
- **The polish's least squares under-fits directions of the weighted Jacobian with singular value
  near or below `delta = 1e-4`** (unit columns). A refusal there stands (safe), and ends in the
  stall exit if it persists. None measured.
- **Row-only scaling is not guarded.** The guard runs where the ceiling ran, on column-scaled
  solves. A row-layer-only solve (opt-in `row_scaling`) can crush the objective factor too
  (one-sided, by the gradient norm, as IPOPT does); not measured here.
- **The confirmation read is a veto, not a rescaling.** A problem with genuinely small columns
  AND a near-zero-derivative column keeps the artifact factor; the guard is then the only net.

## What is verified and what is inferred

Verified, from rows, traces and instrumented dumps: every number above; the band's statuses,
points and objectives; SAWPATH's accepted points against the `default` optimum (both rounds);
the second round's trace of the refused SAWPATH `sqp-qn` component (x at the optimum, one
multiplier off, its engine residual 8-50x above the engine's rounding floor and 4e-4 of its own
terms); the polish adopting at the first scaled-converged major; the mutants; the SNOPT formulas,
read in the SIAM Review paper and the version-7 user guide.

Inferred: that the walk QP's `optimality_tol = 1e-9` is what holds the refused multiplier where
it was (by magnitude and by eliminating the proximal regularization; tightening the QP tolerance
or the dual regularization broke the solve before the point, so no run removed it); why variant
(ii) of the false-opt note stalls (not traced); that the radius 0.1 is robust beyond the band;
that no TRAIN-like problem outside the measured sets has a refused component the polish cannot
resolve; the textbook lineage of the least-squares multiplier estimate (not cited to a page).
HOLDOUT was not read. WORHP's manual was not reachable.

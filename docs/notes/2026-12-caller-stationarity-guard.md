# The caller-unit stationarity guard and the column gate's confirmation read (stat-guard)

> Branch `stat-guard` from `origin/m8` `0df64eaf3`. Follows
> `docs/notes/2026-12-scaling-degenerate-column.md` (false-opt), whose part (b) left the residual
> class open. Provenance: clang 22, Release, sequential-MKL lane binary (the `hven-bench` lane source
> of the ainf-fix rounds), AMD Ryzen 7 5800X3D, 2026-12-05. Every build and run went through
> `box-lane`. Cells co-ran one process per physical core of one lane, `MKL_NUM_THREADS=1`, the
> lane's 300-iteration budget, a 600 s per-cell deadline (CLAUDE.md section 7). Counters and
> statuses only; wall-clock is informational. Data: `docs/notes/data/2026-12-stat-guard/`.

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

    |r_j| <= tol * (1 + ||lambda||inf)                              (normwise, SNOPT)
    or
    |r_j| <= max(tol, 2^-40) * (|grad f_j| + sum_i |J_ij lambda_i|)   (componentwise, Oettli-Prager)

with `tol = optimality_tol` and lambda the caller-unit multipliers of both row blocks. It replaces
the ceiling. Implementation: `detail::caller_stationarity_guard`; refusals are counted in
`scaled_convergence_refusals` as before.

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
(six decades of margin over rounding).

*Why a second, normwise arm.* With lambda = 0 a component's only summand is `|grad f_j| = |r_j|`,
so `omega_j = 1` whatever the residual: a purely relative test cannot accept a free variable's
small gradient. An absolute arm is needed and `tol` in the caller's units is the natural one (the
test an unscaled solve applies). Measured, that is not enough: SAWPATH under `sqp-qn` reaches the
optimum with one small component (`p(1)`, terms ~5e-3, a single row whose price is ~2.7e-3) left
at a caller-unit residual of `2.4e-6` (relative 4e-4), while `||lambda||inf = 2.6e5`. The engine
cannot resolve it further (its terms are 5.5e-7 in engine units, under the scaled test's
resolution; 190 refused majors did not move it), and refusing it loses a true optimum (`x` agrees
with the `default` configuration's to 1e-11, f to 1e-14). SNOPT's major optimality test reads
exactly this situation: `|d_j| <= tol (1 + ||pi||inf)` (Gill, Murray and Saunders, SIAM Review
47, 2005, section 2.11): a dual residual small against the size of the multipliers is converged,
because the multipliers are only determined to that accuracy. With lambda = 0 it reduces to the
absolute caller-unit test. Its threshold is `optimality_tol`, as SNOPT's is its
`Major optimality tolerance` (default 1e-6 in both). The arm is normwise, so it depends on the
caller's row units, as SNOPT's and IPOPT's tests do; the componentwise arm does not.

*What an `optimal` therefore guarantees* (stated in `options-reference.md` and
`getting-started.md`): every caller-unit stationarity component is within SNOPT's test or within
`optimality_tol` relative to its own terms. A hven `optimal` on a column-scaled solve is never
weaker than SNOPT's major optimality test evaluated in the caller's units, and a component it
accepts above that is backward stable to `optimality_tol`.

*No special cases.* lambda = 0 needs none (the normwise arm is then the absolute test); all
summands zero gives `r_j = 0`, which passes; a bound-active component's sided arm is the
measurement's own (`z_j` adds no summand: where the arm reads it, a residual is non-zero only when
the sign-feasible price is 0). Non-finite or mis-sized input refuses.

*Replace, not supplement.* The ceiling (`<= 1`, IPOPT's `dual_inf_tol`) is an absolute caller-unit
number with no unit-free meaning. It passed the hs033 point (exactly 1, by `<=`) and the
false-opt note's ALLINITC false optima (0.113), and it sat 1.3% from refusing SAWPATH `sqp-qn`'s
true optimum (0.987, a component of 7e12-sized cancelling terms) for reasons unrelated to
optimality. Kept beside the new guard it could only refuse true optima of that kind.

## Prior art

Sources read for facts, never copied. SNOPT: documentation and papers only.

| solver | scaled test | unscaled / caller-unit stationarity | relative form |
|---|---|---|---|
| IPOPT 3.14 (`IpOptErrorConvCheck.cpp`, `IpIpoptCalculatedQuantities.cpp`; Waechter and Biegler 2006, eq. (5)-(6)) | `max(||grad L||/s_d, ||c||, ||compl||/s_c) <= tol` (1e-8), `s_d = max(s_max, mean |multipliers|)/s_max`, `s_max = 100` | `dual_inf_tol = 1` absolute on the unscaled problem (scaled grad L mapped back, / obj factor); `constr_viol_tol`, `compl_inf_tol = 1e-4` | normwise, multipliers (s_d); none componentwise |
| Uno (MIT, `DefaultOptions.cpp`) | IPOPT's s_d form, `dual_tolerance = 1e-8` | `tight_unscaled_stationarity_tolerance = 1` absolute | as IPOPT |
| Knitro (termination docs) | `OptErr <= min(tau2 opttol, opttol_abs)`, `tau2 = max(1, ||grad f(x^k)||inf)`, on the internally scaled problem | none for stationarity (feasibility is unscaled) | normwise, gradient |
| SNOPT 7 (user guide section 7; GMS 2005 section 2.11) | `max_j Comp_j / ||pi|| <= Major optimality tolerance` (1e-6), on the scaled problem | none documented | normwise, `tau_D (1 + ||pi||inf)` |
| OSQP (docs) | `||Px + q + A'y||inf <= eps_abs + eps_rel max(||Px||, ||A'y||, ||q||)` on the UNSCALED problem by default | (that is the test) | normwise, terms |
| WORHP | `TolOpti`, `ScaledKKT` exist (SCIP interface); the manual needs a login | not verified | not verified |
| Arioli, Demmel and Duff 1989 (SIMAX 10) | componentwise backward error for sparse Ax = b; components whose denominator is at rounding level switch to a normwise denominator | | the mixed componentwise / normwise criterion |

**Where hven follows and where it departs.**

- *The normwise arm follows SNOPT* exactly in form and threshold, evaluated in the caller's units.
  It departs from IPOPT and Uno, whose caller-unit backstop is the absolute `1`: measured, that
  number does not separate a false optimum from a true one (the false-opt note, part (b)).
- *The componentwise arm is new among these solvers.* None of IPOPT, Uno, Knitro, SNOPT or OSQP
  tests stationarity componentwise. hven needs it because its column layer can crush one
  component while leaving the others meaningful, which a normwise measure averages away (the
  hs033 point's normwise measures were 0.09..1, against SAWPATH's 0.14..0.40). The mixed
  componentwise / normwise structure follows Arioli, Demmel and Duff. hven's switch is a
  disjunction (either arm accepts) rather than their rounding-level switch, because the
  components it must accept on the normwise arm (SAWPATH's `p(1)`) are not at rounding level
  but below the scaled test's resolution.
- *The confirmation read follows IPOPT's equilibration-based scaling* (Jacobians read at points
  perturbed by `point_perturbation_radius = 0.1` relative to `max(1, |x|)`), deterministic and
  only when the gate would fire, and used as a veto rather than as an average, because averaging
  moved SAWPATH's factors and lost a configuration.

## Evidence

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

## Open for a ruling

- **The reported caller-unit stationarity of an accepted point can be large.** SAWPATH `sqp-qn`
  now returns `optimal` with `stationarity` 82..177 (base 0.006..0.99): a component of ~1e12-sized
  cancelling terms, relative error <= 5e-8. It is a true optimum, and the contract now says why the
  number can be large; a user reading `stationarity` alone will still be surprised. The ceiling
  used to hide that by refusing until a luckier iterate.
- **The normwise arm depends on the caller's row units** (as SNOPT's and IPOPT's tests do). A
  false point with a crushed component and `||lambda||inf >= |r_j| / tol` would pass it; none was
  met. The componentwise arm alone is unit-free but loses SAWPATH `sqp-qn`.
- **Row-only scaling is not guarded.** The guard runs where the ceiling ran, on column-scaled
  solves. A row-layer-only solve (opt-in `row_scaling`) can crush the objective factor too
  (one-sided, by the gradient norm, as IPOPT does); not measured here.
- **The confirmation read is a veto, not a rescaling.** A problem with genuinely small columns
  AND a near-zero-derivative column keeps the artifact factor; the guard is then the only net.

## What is verified and what is inferred

Verified, from rows, traces and instrumented dumps: every number above; the band's statuses,
points and objectives; SAWPATH's accepted points against the `default` optimum; the guard
measures; the mutants. Inferred: why variant (ii) stalls (not traced); that the radius 0.1 is
robust beyond the band (the band reads 0.2 against 6.6; only this class was measured); that no
TRAIN-like problem outside the measured sets has a crushed component with large multipliers.
HOLDOUT was not read.

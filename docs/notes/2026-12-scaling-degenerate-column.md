# The column rule's no-data floor (false-opt), a declared change to the SCW rule

> Branch `false-opt`, base `origin/m8` `1e8034590`. Commits: (a) `441dbc0a8` the floor, (b) `ad40c7a3b` the
> ceiling decision (comment only), (c) `2422155d5` measured residuals at the exported duals and caller-unit
> history stationarity, (d) this note and the user-facing contract. Provenance: clang 22, Release, sequential
> MKL lane binary (`hven-bench` lane source of the ainf-fix rounds), AMD Ryzen 7 5800X3D, 2026-12-04/05.
> Every build and run went through `box-lane`. Cells co-ran one process per physical core of one lane,
> `MKL_NUM_THREADS=1`, the lane's 300-iteration budget, a 600 s per-cell deadline (CLAUDE.md section 7). Counters
> and statuses only; wall-clock is informational. Data: `docs/notes/data/2026-12-false-opt/`.

## The defect

`hs033` / `HS33` from the TRAIN ensemble's rounding-level members (`x0_perturb_rel = 2^-48`) returned `optimal`
at major 0 with caller-unit stationarity exactly 1, on 36 rows (6 configurations). The start is `(a, b, 3)`
with `a, b` at most `3.6e-15`. Their Jacobian columns are `2a`, `2b`, about `1e-15` of the rows' largest entry
`6`. The kAuto column rule (Ruiz on `[Je; Ji]` at `x0`, SCW item 2) counted every finite nonzero entry as
data. Those columns therefore got the clamped factor `2^39`..`2^40`, and the spread `1.1e12` fired the `2^26`
gate. An exactly zero column is "no data" and keeps factor 1, so the rule was discontinuous at zero. The
one-sided objective factor is read off the column-scaled gradient. `D grad f` has `11 * 2^40` in column 0,
so the factor came out `1.65e-11`. Every scaled residual was then ~1e-11. The only caller-unit stationarity
guard (SCW item 4, `<= 1`) read exactly `1.0` (`d/dx3 f = 1`) and passed.

The same rule also damaged 12 other `hs033` / `HS33` member rows: 6 `max_iter`, 2 `numerical_error`, and 4
`optimal` after 104 or 9 majors where the unperturbed start takes 4..7. Over every TRAIN problem and member
(816 cells, configuration `default`, `scan_table.txt`), the rule fired on 44 cells. 38 of them are this class
on 8 problems: ALLINITC, BT12, BT8, HS61, READING6, TRY-B, hs033 and HS33. On these 38, the smallest
row-relative column size is at most `5.8e-15`. The other 6 fired cells are SAWPATH, the one genuinely
badly scaled TRAIN problem, whose smallest column is `1.66e-11` of its row. No column in any cell lies
between those two values.

## (a) The change: a relative no-data floor

An entry is data only when `|J_ij| > 2^-40 * max_k |J_ik|`, relative to the largest finite entry of its own
row (`kColumnNoDataFloor`, `column_scaling.h`). Below that it is treated exactly as a stored zero. The rule
is therefore continuous as an entry goes to zero: `0`, `1e-300`, `2^-48` and `1e-14` give one answer (unit
test). The floor is relative to the row, so it does not depend on the row's units (`1e-26` in a row of
`1e-20` is data). It is read once, on the rows the model evaluated, before any sweep.

**Why `2^-40`.** One evaluation of a row in double precision fixes its entries only to about
`gamma_k = k u` of the row's largest entry (u = `2^-53`, k = rounding steps; Higham, *Accuracy and Stability
of Numerical Algorithms*, section 3.1). One sample point cannot tell such an entry from a structural zero.
`2^-40` is `gamma_k` at `k = 2^13`, a generous allowance. It is also roughly where kAuto's default clamp
stops (`scaling_factor_max = 1e12` allows `2^39`), so a column that far under its rows could not have been
equilibrated by kAuto anyway. The value was chosen on this argument, not fitted to hs033. The measured gap
confirms it: rounding-level columns sit at `<= 5.8e-15` (26 u, 157x under the floor), and SAWPATH's smallest
genuine column at `1.66e-11` (18x over it). The SCW record had rejected a `sqrt(eps)` floor because it moved
SAWPATH. At `2^-40` SAWPATH's factors are bit-identical (spread `6.87e10` either way).

**The candidates, measured** (`variant_summary.txt`; 140 targeted cells: the 36 false rows, 36 other
`hs033`/`HS33` rows, 8 SAWPATH cells, 60 cells of the five NaN problems; scratch builds with switches, never
committed):

| variant | 36 false-optimal rows | 36 other hs033/HS33 rows (8 failing on base) | SAWPATH (7 optimal, 1 max_iter on base) |
|---|---|---|---|
| base | 36 optimal at major 0, caller stationarity 1 | 28 optimal, 6 max_iter, 2 numerical_error | 7 optimal, 1 max_iter |
| (i) floor `2^-40` | **36 optimal, caller stationarity <= 1e-6, the unperturbed solve** | **36 optimal** | **unchanged (factors identical)** |
| (ii) objective factor from the caller-unit gradient | 36 max_iter (no progress from f = -3) | unchanged | 4 numerical_error, 4 stalled (all lost) |
| (ii') objective factor max(rule, caller-unit rule) | 36 max_iter | unchanged | 4 numerical_error, 4 stalled |
| (iii) `grad f(x0)` as an extra row of the equilibration | 24 optimal, 9 max_iter, 3 numerical_error | unchanged | 6 numerical_error, 2 stalled (all lost) |

**(i) alone is adopted.** It is the minimal variant, it solves every hs033/HS33 row honestly (the unperturbed
solve's point, iterations and residuals), and it harms nothing measured.

**What (ii) and (iii) would have added.** Both target the mechanism rather than this instance: a column
amplified by genuinely small Jacobian entries crushes the objective factor. (ii) removes the false verdict
but does not solve (hs033 makes no progress in the amplified variables), and it loses SAWPATH, whose
legitimate factor is `5.1e-5`. (iii) follows IPOPT's equilibration-based scaling, which includes `grad f`
in the matrix. On top of the floor it closes the residual class below (79 of 80 cells solved), but as
prototyped it loses all of SAWPATH: the gradient row cuts its spread to `5.4e8` and its objective factor to
1. It would also cost one gradient evaluation per cold solve, which moves every pinned eval count.

**The residual class: open.** Above the floor, the mechanism still fires. hs033/HS33 from
`x0_perturb_rel = 1e-10` or `1e-8` (start coordinates ~1e-10, 1e-8, real data) return `optimal` at major 0
with caller-unit stationarity exactly 1 on 24 of 40 cells per configuration pair
(`largepert_tally.txt`). Not one TRAIN cell is in this class: no TRAIN start has such a column. It is
recorded for a ruling, with two candidates that have evidence: (iii) re-weighted so SAWPATH survives, or the
componentwise guard of part (b).

## (b) The caller-unit guard: unchanged

Every `optimal` cell of the base runs was measured at the point its scaled test passed (`sep_table.md`; 848
cells, 61 column-scaled). On unscaled solves the caller-unit stationarity is the tested measure, at most
`8.7e-7`. On column-scaled ones:

| population | absolute | / max(1, `|lambda|inf`) | / s_d (IPOPT, s_max 100) | / max(1, `|grad f|inf`) |
|---|---|---|---|---|
| SAWPATH optima (10 cells: 4 configurations, 6 members) | 1.0e-5 .. 0.987 | 4e-11 .. 3.8e-6 | 4e-6 .. 0.40 | 1.5e-6 .. 0.14 |
| hs033/HS33 false points | 1 | 1 | 1 | 0.091 |

**SAWPATH's optima are true optima** (verified, `proto/sawpath2`): one point to `1e-11` (relative) across all
ten cells, f equal to `4e-11` relative. At the worst component the residual is 0.006..0.37 ulp of that
component's own summands `|g_j| + sum_i |J_ij lambda_i|` (`7.2e12`) under the default configuration, and
64..621 ulp (relative `1.4e-13`) under `sqp-qn`. They sit on the rounding floor of an
`|lambda|inf = 2.6e5` problem.

**Decision: the predicate is unchanged.** IPOPT's s_d form and the gradient form do not separate the two
populations: 0.40 against 1, and 0.14 against 0.091, the wrong way round. The multiplier form separates them
(3.8e-6 against 1), but on one problem's optima. Any threshold across five decades would be fitted, and
with `lambda = 0` it reduces to the absolute bound at a new value below 1, which is the special-casing the
ruling excluded. A componentwise rounding-floor form (each residual against u times its own summands) also
separates them: at most 621 against `4.5e15`. It is principled (`gamma_k`) and would refuse the residual class
above, but it is a stricter guard than the ceiling and is left to a ruling. The ceiling stays a backstop.

## (c) No NaN on an optimal exit; the trace's caller-unit stationarity

`finish()` reported the shared `stationarity` / `complementarity` only when the exported prices equalled the
measured ones. The R6 sign sweep (negative inequality prices set to 0 at export) runs after the measurement,
so a swept solve reported NaN. This affected 72 optimal rows of the QB set (HS17, MISTAKE, S365, DEMBO7,
HS108), every one with `ssn_sign_swept >= 1` (sweep magnitudes `1.6e-21 .. 2.9e-10`). The stash now also
measures the dual half at the swept vector: `grad L + Ji^T (swept - lambda_i)`, from the evaluation already
in hand, with no model call. Of the 26 such rows in the targeted cells, all are now finite and all are within
`optimality_tol` at the exported duals: stationarity at most `5.1e-8`, complementarity at most `4.5e-8`
(`nan_fix.txt`). The exported multipliers satisfy the tolerance the verdict was based on in every case
measured.

The trace's `stationarity_caller` (history rows) on a column-scaled solve divided the engine maximum by the
objective factor only. hs033's fired start read 0.5 (`= d_3`) where the caller's residual was 1. Each
variable's residual is now divided by its own `obj * d_j`, which is the ceiling's measure, and
`feasibility_caller` is the caller-unit measure also without the row layer. This is declared in
`trace-schema-v1.md` section 6. No golden line is column-scaled.

## Prior art

Sources were read for facts, never copied. SNOPT: documentation only.

| solver | (1) near-zero / empty columns | (2) factor clamp | (3) objective | (4) units of the convergence test |
|---|---|---|---|---|
| IPOPT gradient-based (`IpGradientScaling.cpp`; options reference) | rows only, no variable scaling; a zero row falls into the no-scaling branch | factors `>= nlp_scaling_min_value = 1e-8`; one-sided (never > 1) | `min(1, nlp_scaling_max_gradient / |grad f(x0)|inf)`, `g_max = 100` | `tol` on the scaled NLP error; `dual_inf_tol = 1`, `constr_viol_tol = 1e-4`, `compl_inf_tol = 1e-4` absolute on the unscaled problem |
| IPOPT equilibration-based (`IpEquilibrationScaling.cpp`) | values averaged over 4 randomly perturbed points around `x0`; exact zeros dropped before MC19 | none in that file | `grad f` is an extra row, equilibrated jointly | as above |
| OSQP (`src/scaling.c`, `osqp_api_constants.h`) | a Ruiz norm `< OSQP_MIN_SCALING = 1e-4` sets that factor to 1: an absolute no-data floor on the current matrix | norms capped at `OSQP_MAX_SCALING = 1e4` per sweep | cost scaled separately: `c = 1 / max(mean col-norm of P, |q|inf)`, same limits | unscaled residuals by default (`scaled_termination = 0`) |
| SCS (`src/normalize.c`) | a norm under `MIN_NORMALIZATION_FACTOR` leaves the factor at 1 | `[1e-4, 1e4]` | `c` and `b` scaled by one `sigma` from their norms | not verified |
| HiGHS (`HighsLpUtils.cpp`, `HighsOptions.h`) | entries `<= small_matrix_value = 1e-9` (absolute) are treated as zero when the LP is assessed | power-of-two factors within `2^allowed_matrix_scale_factor = 2^20` | costs join the column equilibration only when the smallest nonzero cost is `< 0.1` | not verified from source |
| SNOPT (options documentation) | `Scale option` 0/1/2 (linear constraints and variables / all constraints and variables), `Scale tolerance 0.9` | not documented on the page read | not documented on the page read | `Major optimality tolerance 1e-6` on the dual variables; the scaled/unscaled relation is not documented there |
| WORHP, Uno | not reached: WORHP's manual needs a login, Uno's sources were not read for scaling | | | |

**Where hven follows practice and where it departs.**

- *Near-zero columns.* Every equilibration code read has a no-data floor of some kind, so the discontinuity
  at zero was hven's alone. hven's floor is relative to the entry's row, where OSQP's (`1e-4`) and HiGHS's
  (`1e-9`) are absolute. hven departs on purpose: an absolute floor depends on the caller's row units, and
  `1e-26` in a row of `1e-20` is real data. IPOPT's averaging over perturbed points targets the same
  "one sample point" problem by a different route. It costs extra evaluations and is not deterministic per
  `x0`. The relative floor is simpler and sufficient for the measured class.
- *Clamp.* hven keeps its `scaling_factor_max = 1e12` (power-of-two, `2^39`), which is much wider than
  OSQP/SCS (`1e4`) and HiGHS (`2^20`). The floor makes the wide clamp safer: a factor near the clamp now
  needs a column that is at least `2^-40` of its row, not a rounding residue.
- *Objective.* hven follows IPOPT's one-sided gradient rule. IPOPT applies it to an unscaled-variable
  gradient because it scales no variables. hven applies it after the column layer, and that combination is
  the root of the residual class. IPOPT's equilibration and HiGHS (conditionally) put the objective into the
  equilibration. That is variant (iii): measured here, it closes the residual class but loses SAWPATH as
  prototyped. It is recorded, not adopted.
- *Units of the test.* hven follows IPOPT: tolerances on the scaled problem plus absolute unscaled
  backstops. hven's caller-unit feasibility guard is tighter than IPOPT's (`feasibility_tol` against
  `constr_viol_tol = 1e-4`), and its stationarity backstop equals IPOPT's `dual_inf_tol = 1`. OSQP's default
  of unscaled termination would hold the caller-unit stationarity to `optimality_tol`. Measured, that
  refuses SAWPATH's true optima: its caller-unit floor is `1e-5`..`1`, rounding of `7e12`-sized summands.

## Pins moved

- `ColumnScalingRule.TheClampKeepsAPowerOfTwoInsideTheLimit`: its small column `1e-30` (now no data) became
  `1e-6`. The clamp result (512) is unchanged.
- `ScaledConvergenceGuard.TheCeilingDividesByTheObjectiveFactorOnTheDefaultPath`: `HiddenGradientModel`'s
  coefficient `1e16 -> 1e8` and the warm price perturbation `2e-15 -> 2e-7`, the same caller-unit gradient of 20.
  At `1e16` the second column is `1e-16` of its row, now no data, and kAuto would not fire.
- `docs/options-reference.md`: regenerated, with a new section on what `optimal` guarantees.
- No eval-count, golden or options-dump pin moved. The floor changes no factor on any cell where the rule
  read data above `2^-40`, which is every cell except the 38 rounding-level ones.

## Evidence

Base `1e8034590`, branch `2422155d5` (the lane binary's `hven_pin_sha`), both Release, sequential MKL. All
runs co-ran under the protocol in the header. A cell is "identical" when every `.out` column matches,
`hven_pin_sha` and the `side.timing_*` wall-clock columns aside (`tools/movers2.py`).

| leg | cells | identical | status/iteration movers | other changes |
|---|---|---|---|---|
| TRAIN, member 0, 4 configurations (the ainf-fix-v3b cell set: 141 problems minus the 17 deadline-truncated cells) | 547 | 538 | **0** | 5: HS17 (3), MISTAKE (2), NaN -> measured stationarity/complementarity |
| every TRAIN cell whose rule fired on base, members x1..x5, 4 configurations (`cells-members`) | 180 | 28 | 152 | 0 |
| targeted: hs033/HS33 (6 configurations incl. `caller_step_limit`), SAWPATH, the five NaN problems | 140 | 66 | 48 | 26 (NaN -> measured) |

The 4 TRAIN `sqp-ssn` cells with no row (BRITGAS, DECONVC, STEENBRG, YORKNET) throw the existing SSN
start-price error in both arms, with the same last stderr line.

**Gate-firing cells** (`gate-train.md`, `gate-members.md`). On TRAIN member 0 only SAWPATH fires (4
configurations), and its rows are identical. In the members leg 172 cells fire on base: 20 SAWPATH cells
stay fired with identical spread `6.87e10`, and 152 un-fire (spread 1, 2 or 4).

**Every mover** (`movers-members.txt`, `movers-targeted.txt`; before -> after):
- hs033/HS33 false optima: the 36 rows of the QB set, plus 12 more under `sqp-ssn` and `sqp-ipm` (48
  distinct cells), go from `optimal` at 0 majors with caller-unit stationarity 1 to `optimal` in 4..7 majors
  at the unperturbed solve's point (f = -4, caller-unit stationarity `<= 2.4e-8`).
- Solved -> unsolved: 5. `sqp-ssn` ALLINITC x1..x5 go `optimal` (231 majors) -> `max_iter`. **These were
  false optima.** Base stopped at f = 30.49703, 4.7e-4 above the optimum 30.496551 that `default` reaches,
  with caller-unit stationarity 0.113. Only the ceiling (`<= 1`) let them pass. On the branch each is exactly
  the unperturbed `sqp-ssn` ALLINITC cell (`max_iter`, f = 30.4636, the same residuals), a pre-existing
  `sqp-ssn` failure on this problem that the TRAIN leg shows unchanged.
- Unsolved -> solved: 120 cells of ALLINITC, BT12, BT8, HS61, READING6, TRY-B, hs033 and HS33
  (`numerical_error` 72, `max_iter` 24, `stalled` 16 in members; 8 in targeted). All are now `optimal` with
  caller-unit stationarity `<= 9.6e-7`.
- Unsolved -> unsolved: 5 `sqp-qn` ALLINITC cells, `numerical_error` or `max_iter` -> `numerical_error` after
  39 majors, again the unperturbed cell's own outcome.
- Optimal -> optimal with different iterations: 4 hs033/HS33 rows (104 or 9 majors -> 4 or 6), the
  unperturbed solve.

**No NaN on an optimal exit.** Rows with NaN stationarity or complementarity on an `optimal` or `acceptable`
exit: 5 of 480 on base TRAIN -> 0, and 26 of 126 -> 0 in the targeted leg. On all 31, stationarity and
complementarity at the exported duals are within `optimality_tol` (largest `5.1e-8`, `nan_fix.txt`).

**Suites.** `linux-clang-release` and `linux-clang-debug` (`-DHVEN_SIMD_ARCH=x86-64-v3`, Debug
`--timeout 3000`): 4445 passed of 4445 run, 4447 registered (m8: 4435 of 4435, 4437; +10 new tests). The
install smoke and the export contract ran as the Linux CI lane runs them.

**Mutants** (Debug, `mutate.sh` in the scratch dir): floor default 0 (killed by the HS33 regression and the
floor-boundary test); swept-price arm off (killed by the F7 sweep smoke); history caller-unit mapping off
(killed by the history-row test).

**What is verified and what is inferred.** Verified: every number above, from rows and traces, and SAWPATH's
optimality (point agreement and the rounding floor). Inferred: that the TRAIN gap between rounding-level
columns (`<= 5.8e-15`) and genuine ones (`>= 1.66e-11`) holds beyond TRAIN; that `gamma_k` with `k = 2^13`
covers practical model evaluations. HOLDOUT was not read.

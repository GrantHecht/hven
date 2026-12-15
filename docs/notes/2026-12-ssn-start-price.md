# The SSN start-price exception (ssn-start, 2026-12-05)

## 1. The defect

On m8 0df64eaf3 four `sqp-ssn` TRAIN cells -- BRITGAS, DECONVC, STEENBRG, YORKNET -- ended in an
exception thrown out of `SqpSolver::solve`:

    SsnEngine::solve: start.z(169) = -3.5425000000006936 prices variable 169's UPPER bound, but
    that bound is absent (upper = inf, at or beyond the subproblem's infinite_bound inf)

The SQP driver built that start itself, from the previous major's QP solution. A solver must not
throw at its caller for a state it produced.

## 2. The value path (traced, not inferred)

A diagnostic build (m8 0df64eaf3 plus an env-gated print in `SsnEngine::solve`, never committed)
printed every seeded price on an absent side, together with the seed's own `bound_state` for that
variable. Run alone, all 491 such prices across the four cells and STEENBRB/STEENBRC had the same
shape:

| cell     | j (thrown) | start z(j) | QP lower / upper | seed bound_state | previous QP           |
|----------|------------|------------|------------------|------------------|-----------------------|
| YORKNET  | 169        | -3.5425    | 0 / +inf         | kAtLower         | walk, kIterationLimit |
| BRITGAS  | 18         | -1.87e-3   | 0 / +inf         | kAtLower         | walk, kIterationLimit |
| STEENBRG | 96         | -8.24e-11  | 0 / +inf         | kAtLower         | walk, kOptimal        |
| DECONVC  | 51         | -4.00e-12  | 0 / +inf         | kAtLower         | walk, kOptimal        |

(BRITGAS's same start also carried -27.9 and -3.0 on two other such variables.)

All 491 were `hint = kAtLower`, `x0 = 0` (the step's lower bound `l - x = 0` is active), `upper = +inf`,
`z < 0`. At each of the four throwing starts the previous subproblem was the walk's (the trace
shows the SSN escaping and the walk finishing that QP: kIterationLimit for YORKNET and BRITGAS,
kOptimal for STEENBRG and DECONVC), and `route_through_ssn_tier` seeded the next major from it through
`ssn_start_from_qp_seed`, which copied `QpSolution::z` verbatim.

So the price is a **wrong-signed lower-bound multiplier**, not an upper-bound one:

* `QpSolution::z` is signed (`>= 0` at an active lower bound, `<= 0` at an active upper one), but the
  walk reports it to its own tolerance. Its drop rule (`QpEngine::drop_worst`) releases a bound only
  when `-z > optimality_tol` (and not for a drop-exempt member), so a kOptimal exit may keep
  `z in [-optimality_tol, 0)` on a pinned bound (STEENBRG, DECONVC). At a capped exit
  (kIterationLimit) the last pricing ran before the drop that would have released it, so the
  wrong-signed price can be of any size (YORKNET -3.5, BRITGAS -27.9). The walk's own test
  `QpEngineExportInvariant.AFreeVariableCarriesNoBoundPriceAtACappedExit` pins that such a price is
  KEPT on a still-pinned variable -- deliberately, as the walk's honest state.
* `SsnStart::z` reads the sign AS the side: `split_bound_multipliers` sends `max(-z, 0)` to the upper
  row. With no upper bound there is no row, and the engine refuses (correctly -- for a caller, mass
  on a row that does not exist is an error).

The defect is therefore in the conversion between the two conventions, in the SQP driver: the
sign of a walk price is only meaningful together with the walk's `bound_state`, and the conversion
dropped that reading. The same mis-reading happened silently whenever the variable DID have an
upper bound: a wrong-signed lower price became a positive multiplier on the far upper bound's row,
against a hint that said the lower bound was the active one.

Huge vs absent bounds are not involved: the SQP stamps `QpProblem::infinite_bound = +inf` and every
absent side is already an infinity (`absent_bound.h`); the bounds here are real `+inf`.

STEENBRB/STEENBRC reach the same mechanism on m8 too (82 and 51 prices), but all within the
engine's round-off band (`kSsnAbsentPriceRoundoff * max(1, ||z||inf)`), so they solve; the
-6e18 seen on STEENBRC on another branch is the same class at a capped exit.

## 3. The fix

`detail::project_seeded_bound_prices(z, bound_state, qp)` is the one rule for reading a walk's
exported prices under the walk's own working set. It projects what the consumer cannot carry to 0:

* kAtLower and `z < 0`, or kAtUpper and `z > 0`: wrong-signed for the side the seed reports active -> 0;
* a price on a side `qp` does not have (`QpProblem::has_lower` / `has_upper`, the engine's own test,
  now also used by `split_bound_multipliers`) -> 0;
* otherwise (kFree, kFixed, no hint) the sign names the side and the price is kept.

0 is the projection of a wrong-signed multiplier onto the dual-feasible set, and it is what the walk
itself would have reached by dropping the bound. Two consumers read a walk's z by its sign and both
go through the projection: `ssn_start_from_qp_seed` (the kSsn arm and the IPQP warm grade into the
SSN) and `build_ipqp_disproval_seed(certified, qp)`, which splits the disproved entry's certified z
into the IPQP seed's `(zl, zu)`. The activity hint is carried unchanged. Every z the SSN start
returns passes the engine's absent-side check whatever the seed.

**The IPQP -> SSN call site should never need it.** The IPQP tier exports sign-consistent prices
(`ipqp_engine.cpp`: `z = zl` at kAtLower, `-zu` at kAtUpper, each only on a side the QP has, 0 at
kFree), so the start built there equals the result's own z. A projection that fired on that route
would mask an IPQP export regression, so a Debug-only `assert` at the call site checks the equality
(compiled out in Release, behaviour unchanged) and a unit test pins it on IPQP result fixtures.

**The engine's validation is unchanged.** A caller-supplied `SsnStart` whose z prices an absent side
is still refused at `SsnEngine::solve`.

### Recoverable QP failure instead of an exception? No.

The question was whether a driver-produced invalid start should become a recoverable subproblem
failure (catch, escape to the walk) rather than an exception. Decided against:

1. The engine cannot tell a driver's bad start from a caller's; the refusal is a contract check at
   its API boundary, and both callers in this repository now satisfy it by construction.
2. Catching `std::invalid_argument` in the driver would turn every future contract bug of this kind
   into a quiet escape and an iteration cost -- the silent-failure shape -- instead of a loud failure
   in tests and sweeps. That is how this defect was found.
3. The fix makes the driver's start valid by construction, with a unit test over every input class,
   so the exception is unreachable from the driver rather than handled.

## 4. Prior art

None of the solvers checked refuses a wrong-signed warm-start bound multiplier; they repair or drop
it, and a multiplier on an infinite bound has no storage or cannot be active.

* **IPOPT** (EPL, stable/3.14): bounds below `nlp_lower_bound_inf` / above `nlp_upper_bound_inf`
  (default -/+1e19) get no z_L / z_U entry at all (`TNLPAdapter::GetSpaces`); a user's warm-start
  z on such a bound is discarded by `TNLPAdapter::GetStartingPoint`. `WarmStartIterateInitializer`
  caps z at `warm_start_mult_init_max` and then takes an elementwise max with
  `warm_start_mult_bound_push` (1e-3), so a wrong-signed multiplier is projected, never refused
  (https://coin-or.github.io/Ipopt/OPTIONS.html).
* **SNOPT** (User's Guide v7, documentation only): npOpt's warm start requires the multiplier sign to
  match the state array (>= 0 lower active, <= 0 upper active, 0 inactive), and "if necessary, npOpt
  will change cMul to match these rules" -- the working set is the authority and the sign is
  repaired. Bounds at or beyond the infinite bound (1e20) do not exist.
  This is the closest precedent to the rule adopted here.
* **OSQP** (Apache-2.0): `osqp_warm_start` copies y without projection and lets the ADMM iteration
  correct it; an infinite bound (`OSQP_INFTY`) can never be classified active in polishing.
* **qpOASES** (LGPL; manual v3.2, source read only to confirm): infinite bounds are replaced by far
  bounds, and an initial working set derived from y's sign is not checked against bound
  finiteness; with a guessed working set and y both given the manual asks the caller to keep them
  consistent. The one solver of the four that trusts the sign as given.

## 5. Evidence

Runs and tools: `$HVB_DATA/tmp/ssn-start/` (README.txt). Lane: hven-bench lane source
`ainf-fix-v2/lanesrc`, Release, sequential MKL, `MKL_NUM_THREADS=1`, the lane's 300-iteration
budget, a 600 s per-cell deadline. Counters and statuses only; wall-clock is not quoted.

**The four cells, each run alone** (base = m8 0df64eaf3, fix = b2c0ad396):

| cell     | base                 | fix                                                 |
|----------|----------------------|-----------------------------------------------------|
| BRITGAS  | threw (no status)    | optimal, 36 iterations, f = -5.9e-15                |
| DECONVC  | threw                | optimal, 197 iterations, f = 5.5e-12                |
| STEENBRG | threw                | optimal, 170 iterations, f = 27445.056              |
| YORKNET  | threw                | numerical_error, 12 iterations, f = 53081.68        |

* BRITGAS and DECONVC reach the same minimum value as the other three labels (0, about 1e-11).
* STEENBRG is a KKT point, but at a different local minimizer from `default` and `sqp-ipm`
  (27420.93), 0.09% higher. `sqp-qn` stalls on this problem.
* YORKNET's fix row equals the `default` label's m8 row: same status, iteration count and objective.
  Once the SSN escapes, the walk runs the rest, and the walk's subproblem returns `numerical_error`
  on three consecutive majors. Every label ends YORKNET in `numerical_error` on m8, and that
  failure belongs to the walk, outside this fix's scope.
* STEENBRB and STEENBRC are unchanged (optimal, 81 and 108 iterations). Their absent-side prices
  were all inside the engine's round-off band.

**TRAIN, 547 cells** (141 problems x {default, sqp-qn, sqp-ssn, sqp-ipm}, minus the 17
deadline-truncated cells), co-run under CLAUDE.md section 7: one box lane, one process pinned per
physical core (SMT siblings idle), `MKL_NUM_THREADS=1`. The base is the m8 0df64eaf3 sweep
`walk-rows/sweep/sweep-m8base`, taken under the same protocol, cell list and lane binary family.
All 547 cells returned rc = 0.

* **543 cells are identical in every column of the row** (timing columns aside).
* **The movers are exactly the four cells above**: no status row on the base, a status row on the
  fix. Each fix row is identical to the same cell run alone.
* No other cell moved, in any label. So wherever the projection acted outside the four cells, it
  had no observable effect at row granularity.

**Tests.** Every table below runs the full Cartesian product bound_state {kFree, kAtLower, kAtUpper,
kFixed} x sign {-, 0, +} x lower present x upper present (48 variables) plus two genuine `l == u`
variables with kFixed (z = +2 and -2, both kept).

* `SqpSolverSsnMode.TheSsnStartProjectsEveryPriceTheStartContractCannotCarry`: the product through
  `ssn_start_from_qp_seed`, against an oracle written separately from the implementation; the
  unhinted case; the wrong-size passthrough.
* `SqpSolverSsnMode.ThePresenceThresholdIsTheQpsInfiniteBoundOnBothSides`: both exact boundaries of
  `infinite_bound` (lower = -1e20 absent, the next double inside present; upper likewise), through the
  SSN start and the disproval seed.
* `SqpSolverSsnMode.TheIpqpDisprovalSeedSplitsOnlyPricesTheProjectionKeeps` and
  `...NeverPricesAnAbsentSideFromAWrongSignedPrice`: the same product through the IPQP disproval
  conversion, and the named lower-only / upper-only regressions (z = -1e-7 at a kAtLower lower-only
  variable used to become `zu = 1e-7`). Failing first: both fail, with the old sign-only split, on
  the product's wrong-signed rows and on the regressions.
* `SqpSolverSsnMode.AnIpqpResultsPricesAreSignConsistentSoTheSsnStartLeavesThemUntouched`: IPQP
  results on four fixtures (lower-only, upper-only, boxed, with a coupling inequality; with and
  without a trust region) are sign-consistent and the start built from each equals the result's z.
  The invariant held on every fixture. A declaration-pinned (`l == u`) variable makes the tier decline,
  so a fixed variable has no IPQP export to pin.
* `SqpSolverSsnMode.ACappedWalksWrongSignedPriceOnALowerOnlyVariableStartsTheSsn` is the minimal
  end-to-end fixture. A walk capped at one minor keeps z = -0.5 on a still-pinned lower-only variable.
  The raw start is refused at the engine, and the start built from it solves to (0.5, 0.5).
* `SsnEngineLocal.TheAbsentSideTestReadsTheSideThePriceNames` checks the engine boundary per side.

The existing mirror test was updated because its seed carried exactly the wrong-signed price that is
now projected. Mutants killed on the SSN-start version (the previous review round, before the rule
was lifted into the shared helper, and not re-run on it):

* removing the projection (also the failing-first run);
* ignoring the hint;
* ignoring presence;
* swapping the presence sides;
* flipping the kAtLower clause;
* dropping the kAtUpper clause;
* removing the size guard;
* swapping either side test in the engine.

**ctest**, the full suite. At b2c0ad396: Release 4517/4517 passed, Debug (`--timeout 3000`) 4517/4517.
After the review follow-up (section 6, +4 tests): Release 4521/4521 and Debug 4521/4521 passed, of 4523
registered. In both builds the tests that did not run are the build's standing skips (the thread-count
tests that skip under sequential MKL, the old-seam control) and the two disabled `EqpRefinementAb`
probes.

## 6. Review follow-up: the IPQP disproval seed

The first version of this branch fixed only the SSN start and listed `build_ipqp_disproval_seed` as
"related, not changed". Review found it a real instance of the same defect: it split a walk's
certified z by sign alone, so a kAtLower variable's kept wrong-signed price (z < 0, within
`optimality_tol` -- `walk_engine.cpp`'s drop rule -- and carried unchanged through `elastic_project`)
became an IPQP upper-bound multiplier, on a variable that may have no upper bound. It now goes
through the same `project_seeded_bound_prices` (section 3), with the destination `QpProblem` passed
in.

**Sweep, before vs after the follow-up** (TRAIN, the same 547 cells, same lane source and protocol as
section 5, co-run one process per physical core, `MKL_NUM_THREADS=1`; before = the b2c0ad396 sweep,
whose code equals ff37fad5d's, after = this follow-up): **547 of 547 cells identical in every column
(timing aside), 0 movers, all rc = 0.** The projection in the disproval seed therefore changed no
observable row, `sqp-ipm` included. Artifacts: `$HVB_DATA/tmp/ssn-start/review-fixes/`
(`diff_before_after.txt`).

## 7. Related, not changed here

* Why the throwing cells had no row: `hven_bench_cell` catches a solver exception and writes a
  minimal `threw=1` row (no `status`) with exit 0, by design. hven-bench's `run_serial.py` maps
  that row to `error` and records it in `solver_exceptions.csv`. The ad-hoc co-run sweeps
  (`tools/sweep.py`) call the cell binary directly and record only its exit code, so they showed
  rc = 0 and a row with no status.

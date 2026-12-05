# stat-guard evidence (2026-12-05)

The evidence for `docs/notes/2026-12-caller-stationarity-guard.md`. Not a governed measurement
round: counters and statuses only, wall-clock informational. Rows, traces and dumps are in the
scratch directory `hvb-data/tmp/stat-guard/` (`legs/`); these files are the derived tables.

Protocol: every build and run through `box-lane`; co-runs one process per physical core of one
lane (`BOX_LANE_PHYS`), `MKL_NUM_THREADS=1`, the lane's 300-iteration budget, 600 s per cell
(`tools/prun.py`). Movers re-run alone: one process, `MKL_NUM_THREADS=1` (`solo_check.txt`).
Binaries: `base` = origin/m8 `0df64eaf3`; `br3` = branch `0721f09a1` (code as shipped); prototype
arms, scratch builds never committed: `g1` = componentwise guard with absolute arm `tol`, no
confirmation read (guard-only); `p1` = `g1` plus the confirmation read installing the MERGED
factors (env switch); `g2` = `g1` plus the confirmation read as a veto (strict); `dbg` = `br3` plus
`guard-dump-instrumentation.diff` (the guard's verdict, measure and worst components at every
scaled-converged iterate).

| file | what it is |
|---|---|
| `largepert_tally.txt` | hs033/HS33 x `x0_perturb_rel` 1e-12/1e-10/1e-8/1e-6 x members x1..x5 x `default`/`sqp-qn` (80 cells), per arm |
| `movers-largepert.txt` | base vs branch on those 80 |
| `movers-sawpath.txt` | base vs branch, every SAWPATH cell (TRAIN member 0 + members x1..x5, 4 configurations; 24) |
| `sawpath_arms.txt` | the `p1` (merged factors) and `g2` (strict) arms on SAWPATH vs base |
| `guard_table.md` | `dbg`: per SAWPATH cell, refusals, the accepted point's guard measure, worst component, ||lambda||inf, and its distance to the `default` optimum |
| `movers-train.txt` | base vs branch, TRAIN member 0 (547 cells, the ainf-fix-v3b set) |
| `movers-members.txt` | base vs branch, members x1..x5 of the 9 problems whose rule fired on the false-opt base (180 cells) |
| `solo_check.txt` | every mover re-run alone, both arms |
| `mutants.txt` | the 7 mutants and the tests that killed them (`tools/mutate.sh`) |
| `tools/` | runner, table scripts and the build/leg wrappers, as run |

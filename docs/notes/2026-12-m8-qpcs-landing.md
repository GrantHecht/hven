# QPC-S landing on m8 (2026-12-04)

## What lands

- The option `QpOptions::stationarity_witness_reading` (default `false`).
- The `witness` counter group: 26 `Index` counters, nested in `QpCounters::witness` and summed in
  `SqpCounters::witness`, declared last so no earlier offset moves.
- The terminal certificate gate refactor on the default path (`terminal_certificate_gate` in
  `src/qp/walk/walk_engine.cpp`). It is meant to be behaviour-neutral; the evidence below is the
  check on that claim.

## Evidence

Branch code commit 51aa8f37a against `origin/m8` 1e8034590. Not a governed measurement round;
counters, statuses, residuals and the returned point only. Source:
`/home/ghecht/hvb-data/tmp/qpcs-r2-identity/` (`README.txt`, `cmp_M_R0.txt`, `cmp_R0_R1.txt`,
`witness_report.txt`, `control_and_trace.txt`).

- Sweep: 547 cells = 141 TRAIN problems x labels default, sqp-qn, sqp-ssn, sqp-ipm (564) minus
  17 cells excluded up front because earlier sweeps deadline-truncated them. No cell hit a time
  budget in this sweep. No HOLDOUT.
- Four sqp-ssn cells (BRITGAS, DECONVC, STEENBRG, YORKNET) throw a pre-existing start-price
  error in all three arms and produce no row, so they were not compared. 543 cells have rows.
- m8 against the branch with the option off (R0): 547 cells compared, 547 exact-class identical,
  0 differences; every residual column bit-equal in 547; returned point bit-identical in 543
  (4 not available, the throwing cells).
- Branch option off against option on (R1): the same figures, apart from the `witness.*`
  counters. In R1, 463 of 543 cells record at least one witness read (32394 reads in total, 0
  contract errors); in M and R0 no cell has a nonzero witness counter.
- Controls: identical rows compare as identical; a deliberately perturbed row is flagged; two
  different cells are flagged. Trace reader: 547 files per arm, 0 reader errors, 0 refused.
- Environment: clang++ 22.1.8, Release, sequential MKL, one process per physical core,
  `MKL_NUM_THREADS=1`.

## Merge onto m8: conflict resolutions

Taken from PR #23. The rule was a union: m8's order is kept and the QPC-S additions come after
it. Fields, option dumps, the counter structs and tables, the dump and trace sinks, the SQP fold
sites, the comparators and the docs were all merged this way; the pins that depend on counts
(`sizeof(SqpCounters)` 1952, the dump and trace key counts, the source count 68) were
re-derived. `golden/trace_v1/sqp_complete.jsonl` was regenerated and checked to be m8's bytes
plus the 26-key `witness` object. The certificate exit auto-merged: m8's QPD edits and QPC-S's
gate edits touch disjoint regions, and QPD-P restores the exact data before the terminal path.

## Fingerprint tag

Both sides used tag `fold(2)` in `options_fingerprint`. m8 keeps 2..6; the witness option moves
to tag 7. It is still folded only when set, so default options hash as on m8.

## Not re-taken on this base

- The branch's replay-identity leg.
- The branch's mutation-testing leg (its anchor lines moved with m8's walk changes).
- The informational wall-clock ratio.

## Open item

The runtime cost of the default-off scaffolding against m8 has not been measured.

## Local and CI results

ctest on 51aa8f37a: 4504 of 4504 run passed, Release and Debug (4506 registered). CI passed on
linux, macOS and windows.

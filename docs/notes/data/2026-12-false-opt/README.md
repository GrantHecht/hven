# false-opt evidence (2026-12-04/05)

The evidence for `docs/notes/2026-12-scaling-degenerate-column.md`. This is not a governed measurement round.
Only counters and statuses are reported; wall-clock is informational. The rows, traces and logs themselves
are in the scratch directory `hvb-data/tmp/false-opt/` (`legs/`, `proto/`). These files are the derived
tables.

| file | what it is |
|---|---|
| `scan_table.txt` | the column rule at every TRAIN problem x member (`default`, 816 cells), base rule. Lists every fired cell, every column whose size relative to its row is below 1e-6, and the fired state under candidate floors (`u`, `4u`, `16u`, `64u`, `2^-40`, `sqrt(u)`) |
| `variant_summary.txt` | the (a) candidates on the 140 targeted cells: base, floor `2^-40`, objective factor from the caller-unit gradient (two forms), and `grad f` as an equilibration row |
| `largepert_tally.txt` | hs033/HS33 from `x0_perturb_rel` `1e-12`, `1e-10`, `1e-8` and `1e-6` under the floor, floor + gradient row, and floor + objective form: the residual class |
| `sep_table.md` | (b): caller-unit stationarity, absolute and relative, at the point the scaled test passed, on every column-scaled `optimal` of the base runs |
| `movers-train.txt`, `movers-members.txt`, `movers-targeted.txt` | base `1e8034590` vs branch `2422155d5`, per leg |
| `gate-train.md`, `gate-members.md` | every cell whose top-level solve fired the gate on base, base and branch side by side |
| `nan_fix.txt` | (c): the rows that reported NaN on base, now measured at the exported duals |
| `prototype-switches.diff` | the scratch instrumentation and candidate switches (environment-gated), applied to the base for the candidate runs and never committed |
| `tools/` | the runner (`prun.py`) and the table scripts |

Protocol: every build and run went through `box-lane`. Co-runs use one process per physical core of one
lane, `MKL_NUM_THREADS=1`, the lane's 300-iteration budget and a 600 s per-cell deadline. Lane source:
hven-bench at the ainf-fix-v2 lane source. The longest SAWPATH cell took 348 s and ended on its iteration
cap in both arms. Its outcome does not depend on the deadline.

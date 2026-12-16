# 2026-12-v0.2.0-corpus -- the v0.2.0 walk-census baseline

`walk_baseline.csv`: the 57-cell walk census of the v0.2.0 close gate (leg L9 of gate r1, carried into r2), file bytes exactly as the census run produced them (the run's own provenance header, then the schema-76 rows; `scripts/census_compare.py` reads the first 13 columns). Source: `evidence-archive/2026-12-m8-close-gate-r1/L9/walk_census.csv`.

Pin: `6fa60cf3d` (binary stamp `snopt-shim-base-1-719-g6fa60cf3dd17`); `src/`, `include/` and `bench/` are identical between that commit and the `v0.2.0` tag (`ef0cc6796`). Generated 2026-12-15, Linux (8 physical cores), MKL, `MKL_NUM_THREADS=1`.

Protocol: parallel-tiered v1 -- T1 (42 cells) 4-wide pinned one process per physical core, T2 (3 wall-sensitive cells) solo, T3 (12 dnf cells) 4-wide at the full budget; counters asserted, `wall_s` informational.

Declared event: the new baseline of record for the walk census. Against `../2026-10-m7-close-corpus/walk_baseline.csv` (the baseline at the pin) exactly seven rows differ, the declared movers of `docs/notes/2026-12-m8-close-gate-declaration-r2.md` (r1 section 3.1): `f7_n1000_path_corrupted`, `f7_n2000_path_corrupted`, `f7_n5000_path_physics`, `f7_n5000_path_activity`, `f7_n800_path_neutral`, `f7_n800_path_corrupted`, `f7_n800_path_warm`. The older baseline directories are unchanged. Apple/Accelerate and Windows values: UNOBSERVED.

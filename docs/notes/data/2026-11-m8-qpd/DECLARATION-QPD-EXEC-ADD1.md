# DECLARATION-QPD-EXEC-ADD1: the H5R rows-artifact packager and legs/ROW-MAP.txt (mechanics addendum)

> **Status: DRAFT, 2026-12-04 -- NOT frozen.** Written under settler ruling C781. Its rehearsal FAILED on the one case that
> must pass (section 5): `hvb read` with RUNNER-NLP5's params gives rc 1 on the health cell. Two open questions (section 6)
> are for the settler. No governed row exists, and none is produced under this draft.
> It amends `DECLARATION-QPD-EXEC.md` (FROZEN r3; EXEC) as amended by `DECLARATION-QPD-EXEC-KITPIN.md` (FROZEN). It does not
> edit either of them, and it does not edit `round.toml` (raw_sha256 4d0f6adb..., config_sha256 b95e1df7..., unchanged).

## 1. The gap

- **EXEC M-5** (EXEC:521-525) makes RUNNER-NLP5 (`row_identity`, legs `["H5R", "H5"]`) a preflight gate for G6, NUL and
  STAB. **EXEC M-17 step 9** (EXEC:793-794) runs "H5 and H5R, then RUNNER-NLP5 rc 0".
- `hvb read RUNNER-NLP5` reads H5R only as a sealed kit `rows` artifact leg. The kit's layout (`hvb/store/artifact.py:26-31`)
  is exactly `<arm>/RUN.prov` (required keys including `member`, `:83`), `<arm>/ROW-MAP.txt` and `<arm>/rows/<name>.row`, and
  nothing else (`_arm_of`, `:322-334`; checks `_check_rows`, `:474-511`).
- I-25 (`legs/runcells_qpd.sh`, blob 1c3f8e91, pinned and rehearsed) writes `<out>/PROD-R/` with RUN.prov (`members=x101`, no
  `member` key; `legs/runcells_qpd.sh`, the RUN.prov block), tasks.tsv, runcells2.log, tmp/, `<task>.row`, `<task>.err`,
  `<task>.jsonl`, and no ROW-MAP.
- **EXEC M-11** (EXEC:659-660) declares `legs/ROW-MAP.txt`, derived from ACOPP30__default__H0 run both ways on QB's
  corpus-lane build. **I-ROWMAP** (INT:9-18) says it must be a bijection on the compared surface. No step of M-17 derives it
  before step 9, and no packager exists. round.toml:420 (the H5R producer comment) already names ".row files + ROW-MAP.txt".

## 2. The two additions

1. **`legs/ROW-MAP.txt`, derived now** as M-11 / I-ROWMAP say. The derivation is moved earlier; its rule and its cell are
   unchanged.
   - Script `legs/add1/derive_rowmap.py`, driver `legs/add1/run_derive.sh`.
   - The I-25 side: ACOPP30 H0 through `runcells_qpd.sh --leg REHEARSAL-QC --run rq-corpus` (QB corpus build 3eabb217).
   - The kit side: one kit row of ACOPP30 H0 on QB, leg K1 of the UNGOVERNED scratch round `legs/add1/round.toml` (id
     `2026-12-qpd-add1`, cache = false, own data root `$HVB_DATA/tmp/qpd-x-add1/data`).
   - The rule (stated in the script before any cell is read):
     - a results-column key maps to itself;
     - `side.<c>` maps to `counters.<c>`, for each counters column `<c>` of the kit row. This is the spelling that
       `hvb/stats/row_identity.py`'s docstring names;
     - every other key, and every key whose target is a RUNNER-NLP5 `exclude_columns` entry, maps to `none`;
     - every compared column must have exactly one source key, else rc 2 and no map is written.
2. **`legs/rows_pack.py`, a new instrument** (`runcells_qpd.sh` is not changed). Its input is one I-25 sub-run and a leg id.
   Its output is the kit rows-artifact source tree. `hvb ingest <round> <leg> <tree>` is a separate step; the packager prints
   the exact command on its `INGEST-CMD` line.
   - It derives `member` from the sub-run's own `members=`: `x<n>` becomes `x<n>`, and `H0` becomes `m0`. It refuses more
     than one member, and a task whose name does not end in `__<member>`.
   - It copies only the `.row` files that tasks.tsv names. Missing, extra (stray) or duplicate rows are refused.
   - It writes the committed ROW-MAP.txt, checked against its own leg-scoped INSTRUMENTS.txt data line.
   - It runs a leg-scoped R-SELF (`qpdcore.start`). It refuses unless the sub-run has `runcells2_rc=0`, the tasks.tsv hash
     is right and `leg` matches.
   - It re-walks its output tree, then runs the kit's own `population_of` + `check_structure` on it.
   - Every refusal is fail-closed with rc 2.

**Unchanged.** No rule, bar, population, reader, condition, parameter or decision row changes. RUNNER-NLP5 keeps its
round.toml params and `exclude_columns` verbatim.

**Why blind.** No governed row exists. Everything here ran on ACOPP30 H0 only, QB arm, in a scratch store of an ungoverned
round. The round store `2026-12-qpd-x` and the pilot store were not touched.

## 3. ROW-MAP result

Evidence: `legs/add1/run_derive.log`, and its reproduction `run_derive-run1.log`.

- The I-25 `.row` hashes to sha256 29680952..., byte-equal to the G-13 spike row (`legs/spike-g13/cor-at-cor`). The kit leg
  K1: `hvb run` rc 0, `hvb verify` rc 0, `ERRCOUNT rows=1 walled=0 ... exception=0 harness_error=0`.
- Key counts: 326 `.row` keys. 318 are mapped (21 results columns and 297 counters columns). 8 map to `none`: source_path,
  options_label (excluded), hven_pin_sha, threw, and the four reference_* keys.
- **Bijection ok:** 318 compared columns, each with exactly one source key.
- `legs/ROW-MAP.txt` (blob 83e7e060, sha256 70fb709f...) came out byte-identical in two derivation runs.
- Informational: on this cell, 317 of the 318 compared values agree. The one that does not is **`traced` (I-25 1, kit 0)**.

## 4. Packager rehearsal

Evidence: `legs/add1/rehearse_rows_pack-run3.log`. Runs 1 and 2 failed on script-regex defects, explained in the commits.

| case | with guard | guard removed (mirror) |
|---|---|---|
| clean pack -> ingest -> read with RUNNER-NLP5's params | pack rc 0, ingest rc 0, **read rc 1, `DIFF cutest/ACOPP30/default traced 1 != 0`** (FAIL) | -- |
| counter changed in one `.row` | pack/ingest rc 0 (values are not read by design), read rc 1, `DIFF ... counters.qp_minor_iters 483 != 482` | guard is the kit reader |
| wrong `member`: provenance member != task member | rc 2 MEMBER | rc 0, wrongly packs member=x101 on an H0 row |
| wrong `member` key in the packed tree | ingest rc 0, read rc 2 STATS-PARAM | kit guard |
| `member` key removed / two members | ingest rc 2 ROWS-PROV / pack rc 2 MEMBER | kit / -- |
| extra file in the tree (QB/notes.txt; a `.err` in rows/) | ingest rc 2 ARTIFACT-FILES (both) | kit guard; the clean tree is the control |
| ROW-MAP entry dropped | tree: ingest rc 2 ROW-MAP; packager: rc 2 R-SELF on the data line | no data-line check: rc 2 ROW-MAP (coverage); no coverage check either: rc 2 OUT (the kit's check_structure). Three layers |
| `.row` not named in tasks.tsv | rc 2 COUNT | rc 0, wrongly packs with the stray row left behind |
| R-SELF (packager edited) / wrong leg | rc 2 R-SELF / rc 2 R-SELF | the line re-pointed at the edit: rc 0 |
| also: missing row, duplicate task, `runcells2_rc=1`, tasks.tsv hash, out exists, H5R-leg on a REHEARSAL-QC sub-run, x101 mapping | rc 2 COUNT, COUNT, PROV, PROV, OUT, PROV; x101 -> member=x101 rc 0 | -- |

Result: `REHEARSAL rows_pack cases=35 fails=1 rc=1`. The one failure is the required clean read.

## 5. Why Part 1 is not complete (the read)

`row_identity` compares `traced` exactly. It is a canonical `pin` column (`hvb/schema/columns.py:133`) and is not in
RUNNER-NLP5's `exclude_columns`.
- runcells2 always passes `--trace` (`tools/runcells2.py:29`, blob 64f99796, pinned by I-25), so every reached I-25 `.row`
  carries `traced=1`.
- The kit never traces (`hvb/run/cell.py:47`, "traced -> 0 (the kit passes no --trace)"), so every H5 row carries
  `traced=0`.
- So RUNNER-NLP5 can only be rc 1 on any H5R/H5 pair that both sides reach.
- ROW-MAP cannot map `traced` to `none`: a compared column with zero sources is rc 2 ROW-MAP (I-ROWMAP;
  `row_identity.py`).

## 6. Open questions for the settler (STOP)

- **Q1 (`traced`).** RUNNER-NLP5 as frozen fails on the trace flag alone. Every other compared value of the health cell
  agrees. Which remedy applies? Each one is outside this addendum's no-rule-change scope:
  - (a) add `traced` to RUNNER-NLP5's `exclude_columns`. This is a round.toml edit: a new config sha, re-derivation of
    FREEZE.json, KIT-LEG-TRIPLE and the rehearse record;
  - (b) a runcells2 / I-25 profile without `--trace`. This means new blobs and re-rehearsal, and the G6 / LANE-NLP5 rows
    would differ from H5R in the same way;
  - (c) another remedy.
- **Q2 (the H5R label join).** For H5R, I-25's `.row` echoes the task's FULL label
  `default+ens_member=x101+x0_perturb_rel=...+x0_perturb_seed=101`. runcells2 passes it as `--options`, and
  `qpdcore.py:662` requires the echo to equal it. `row_identity` joins on the kit cell's BASE label (`row_identity.py:158`,
  "the external harness passes the seed out of band").
  - Diagnostic `d-label-read` (same row bytes, label rewritten to the x101 form): `COUNT row_identity: the join is not
    one-to-one`, rc 2.
  - So even with Q1 settled, RUNNER-NLP5 is rc 2 COUNT on the five x101 H5R rows.
  - Options: the packager rewrites the `options_label` echo to the base label (a change to `.row` bytes; options_label is
    excluded and maps to `none`, so nothing compared is lost), a kit change, or another remedy.
- **Q3 (H0 -> m0).** The packager maps I-25's `H0` to the kit code `m0`, the member with no ensemble keys. The rehearsal
  needs this; H5R itself is x101. Confirm.
- **Q4 (preflight).** `legs/preflight_leg.sh` (f0819552) lists the H5R runcells2-table instruments literally (line 244,
  `RINSTR=`), not from an index. Having it check `rows_pack.py` and `ROW-MAP.txt` for H5R is a new preflight blob with its
  full rehearsal re-run. Not done, pending Q1/Q2, because either answer may change the packager or the map.

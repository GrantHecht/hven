# DECLARATION-QPD-EXEC-ADD1: the runner check RUNNER-NLP5 by a round-local instrument (amendment A-9) and ROW-MAP (mechanics)

> **Status: DRAFT, 2026-12-04 -- for ONE external review, then a settler freeze. NOT frozen.** Written under settler ruling
> C782, which replaces this file's earlier draft (ruling C781: a rows-artifact packager; its STOP questions Q1-Q4 are answered
> by C782). No governed row exists, and none is produced under this draft.
>
> It amends `DECLARATION-QPD-EXEC.md` (FROZEN r3; EXEC) as amended by `DECLARATION-QPD-EXEC-KITPIN.md` (FROZEN). It edits
> neither of them, nor `DECLARATION-QPD.md`, nor `round.toml` (raw_sha256 4d0f6adb..., config_sha256 b95e1df7..., both
> unchanged; `hvb check` rc 0, `legs/add1/hvb-check-a9.log`).
>
> **What kind of change.** Part I is a SUBSTANTIVE amendment in EXEC's sense (EXEC:15-17): it changes **the content of a pass
> condition** -- the rule of a preflight gate. RUNNER-NLP5 is not a decision input and gates no decision row, but it gates
> whether G6, NUL and STAB may start, so it is stated as a rule change, not as mechanics. Part II is mechanics.

---

# Part I -- Substantive amendment

## A-9 The runner check RUNNER-NLP5 is the round-local instrument `legs/runner_nlp5_check.py`, not `hvb read`

**Frozen text.**
- EXEC:521-525 (M-5): "**RUNNER-NLP5** is the r1 condition `LANE-NLP5` renamed, with its params unchanged (`row_identity`,
  legs `["H5R", "H5"]`, QB at x101) ... **It is a preflight gate:** `preflight_leg.sh` for G6, NUL and STAB requires `hvb read`
  of RUNNER-NLP5 rc 0, else rc 2 `RUNNER` and a STOP for those legs."
- round.toml:1360-1366: `[[condition]] RUNNER-NLP5`, `test = "row_identity"`, `legs = ["H5R", "H5"]`, `params = {arm = "QB",
  member = "x101", exclude_columns = ["wall_s", "options_label", "options_digest", "cell_id", "set_digest", "split",
  "budget_wall_s", "counters.cell_id"]}`.
- `legs/preflight_leg.sh` at blob f0819552, lines 31-32 (the rule: "RUNNER (EXEC M-5), for G6, NUL and STAB only:
  `hvb read <round> --condition RUNNER-NLP5` rc 0; otherwise REFUSE, rc 2 RUNNER") and lines 222-227 (its code); line 244
  (`RINSTR=`, H5R's instrument list).
- Also read through these: EXEC:793 (M-17 step 9, "H5 and H5R, then RUNNER-NLP5 rc 0"), EXEC:218-219 (A-5), EXEC:249-250
  (A-6), EXEC:625 (M-9), EXEC:691 (M-14's preflight row).

**New text.**
- The runner check is the round-local instrument **`legs/runner_nlp5_check.py`**. RUNNER-NLP5 stays its name. The
  `[[condition]] RUNNER-NLP5` stays in round.toml, unread by anything; the config sha does not change.
- **Inputs.** The H5R I-25 sub-run (`.row` files, member x101, corpus build 3eabb21723212e26) and the H5 kit rows (member
  x101, the same build), for the five NLP5 cells at their census labels.
  - H5R's I-25 output is `$HVB_DATA/rows/2026-12-qpd-x/H5R` (sub-run `.../PROD-R`).
  - H5's rows are read with the kit's own loader, read-only, from the store.
- **Same binary.** Both sides must record the same binary: the I-25 RUN.prov (build_id, binary_sha256, hven_pin_sha, and every
  `.row`'s hven_pin_sha) must equal the H5 manifest's arms.QB (build_id, lane_sha256, hven_sha), with build_id
  3eabb21723212e26. A mismatch is a refusal (rc 2 BINARY).
- **Join.** On (problem, base label, member). Exactly one row per side per cell, and exactly five cells. Anything else is
  rc 2 COUNT.
- **What is compared.** Every compared column, through the committed `legs/ROW-MAP.txt`. The columns not compared are the frozen
  `exclude_columns` of RUNNER-NLP5, verbatim, **plus `traced`**.
- **`traced` control.** `traced` must be exactly 1 on every I-25 row and exactly 0 on every kit row, else the check fails
  (rc 1). So the extra exclusion can hide nothing but the known difference that both runners have by construction.
- **Rules.**
  - Statuses and counters must match exactly. Measure-class columns go by R-MEASURE.
  - R-ERR and R-WALL come first.
  - A wall on one side only is a difference.
  - A wall on both sides is handled as the kit's row_identity handles it (`hvb/stats/row_identity.py:249-252`): the cell is
    NOT-REACHED, listed and never compared, with an unconfirmed kit wall disclosed.
  - A kit wall that is not solo-confirmed while the `.row` reached is rc 2 WALL-UNCONFIRMED (`row_identity.py:253-256`).
- **Pass.** It passes iff rc 0 and compared_cells == 5. R-SELF is in the house style. It fails closed on any input it cannot
  read.
- **Preflight.** For G6, NUL and STAB, preflight requires this instrument's rc 0 on the recorded H5/H5R outputs, in place of
  `hvb read RUNNER-NLP5`. The token stays RUNNER.
  - The recorded result is `legs/runner/RUNNER-NLP5.SOURCE.json`, committed with its log. At M-17 step 9 it is written by
    `runner_nlp5_check.py check` with the governed defaults; no override is allowed.
  - Preflight does not trust that file. It re-verifies it against the live tree (`runner_nlp5_check.py verify`):
    - mode governed, the governed params, rc 0, compared_cells 5;
    - the live blobs of the checker, the I-3 core and ROW-MAP;
    - the round's config_sha256 and the kit tree;
    - the declared input locations;
    - the sha256 of every input file, both the H5 manifest and every file it lists, and the H5R sub-run's RUN.prov, tasks.tsv,
      runcells2.log and every `.row`.
  - Anything else is rc 2 RUNNER.
- **M-17 step 9** reads: "H5 and H5R, then the runner check (A-9) rc 0, its result and log committed".

**Disclosed.**
- The two runners differ in tracing by construction. runcells2 always passes `--trace` (`tools/runcells2.py:29`, blob
  64f99796, pinned by I-25). The kit never does (`hvb/run/cell.py:47`, "traced -> 0 (the kit passes no --trace)"). `traced`
  is a canonical `pin` column (`hvb/schema/columns.py:133`).
- That tracing moves no other compared value is shown in two places:
  - on ACOPP30 H0, where 317 of the 318 compared values agree and only `traced` differs (`legs/add1/run_derive.log`,
    VALUE-DIFF traced 1 / 0);
  - and by the five-cell check itself, which compares all the other columns.
- H0 vs the kit's member code `m0` does not matter for H5R, which is x101 on both sides. It matters only for the ACOPP30 H0
  rehearsal profile.
- The governed check is not rehearsable before H5 exists. Its rehearsal profile is ACOPP30 H0 (1 cell, kit member m0) and
  is never accepted by preflight (Part II).

**Why needed.** The frozen check cannot pass, for three independent reasons:
1. **`traced`.** I-25 rows carry `traced=1`, kit rows `traced=0`, and `traced` is compared (it is not in `exclude_columns`).
   ROW-MAP cannot map it to `none`: a compared column with no source is rc 2 ROW-MAP (`row_identity.py:209-213`). Evidence:
   `legs/add1/rehearse_rows_pack-run3.log`, case read-0: `hvb read` with RUNNER-NLP5's params gives rc 1,
   `DIFF cutest/ACOPP30/default traced 1 != 0`.
2. **The label join.** I-25's x101 rows echo the FULL label (`default+ens_member=x101+...`; runcells2 passes it as
   `--options`, and qpdcore's PARSE requires the echo to equal it). row_identity joins on the kit cell's BASE label
   (`row_identity.py:27-30`, `:158`). So the join is not 1:1, rc 2 COUNT. Evidence: the same log, diagnostic d-label-read.
3. **The layout.** I-25's output (`<out>/PROD-R/`: RUN.prov with `members=`, tasks.tsv, `<task>.row/.err/.jsonl`, no ROW-MAP;
   `legs/add1/i25/`) is not the kit's rows-artifact layout (`hvb/store/artifact.py:26-31`: `<arm>/RUN.prov` with `member`,
   `<arm>/ROW-MAP.txt`, `<arm>/rows/*.row`, nothing else), which is the only form `hvb read` takes for H5R.

**Why blind.** No governed row exists: neither H5 nor H5R has run. The instrument was written from code and from the health
facts above. It was rehearsed only on ACOPP30 H0, QB arm, in scratch stores: the I-25 sub-run and the kit leg K1 of the
ungoverned scratch round `2026-12-qpd-add1`. RUNNER-NLP5 is not a decision input (EXEC:526; `[decision] inputs` does not
name it). No bar, threshold, alpha, K rule, arm, member set, population, decision row or FWER term changes. G6, NUL and STAB
stay gated on the runner check exactly as before. The only change is the rule by which that check passes.

---

# Part II -- Mechanics

## ADD1-M1 ROW-MAP is derived now, before step 9 (EXEC M-11)

EXEC:659-660 (M-11) declares `legs/ROW-MAP.txt`, derived from ONE health cell, ACOPP30__default__H0, run both ways on QB's
corpus-lane build. I-ROWMAP (INT:9-18) requires a bijection on the compared surface. No step of M-17 derived it before
step 9. It is derived now, by the rule and on the cell that M-11 declares. Only the time moves.
- Script `legs/add1/derive_rowmap.py`, driver `legs/add1/run_derive.sh`. The rule is fixed in the script's docstring before
  any cell is read:
  - a results column maps to itself;
  - `side.<c>` maps to `counters.<c>` for each counters column of the kit row;
  - every other key, and every key whose target is a RUNNER-NLP5 `exclude_columns` entry, maps to `none`;
  - every compared column must have exactly one source key, else rc 2 and no map is written.
- The I-25 side: ACOPP30 H0 through `runcells_qpd.sh --leg REHEARSAL-QC --run rq-corpus` (build 3eabb217). Its `.row` has
  sha256 29680952..., byte-equal to the G-13 spike row. The evidence is copied to `legs/add1/i25/`.
- The kit side: leg K1 of the UNGOVERNED scratch round `legs/add1/round.toml` (id `2026-12-qpd-add1`, cache = false, data root
  `$HVB_DATA/tmp/qpd-x-add1/data`). `hvb run` rc 0, `hvb verify` rc 0.
- Result (`legs/add1/run_derive.log`, reproduced by `run_derive-run1.log`):
  - 326 `.row` keys. 318 are mapped (21 results columns and 297 counters columns). 8 map to `none`: source_path,
    options_label (excluded), hven_pin_sha, threw, and the four reference_* keys.
  - **Bijection ok:** 318 compared columns, each with exactly one source key.
  - `legs/ROW-MAP.txt` is blob 83e7e060 (sha256 70fb709f...). It came out byte-identical in two derivation runs.
- Under A-9 the map is read by `runner_nlp5_check.py`. It is pinned there by its INSTRUMENTS.txt line covering RUNNER-NLP5, and
  edited bytes are rc 2 ROW-MAP. Its `traced -> traced` line is the source of the `traced` control. `traced` is the one target
  allowed outside the compared surface.
- **`legs/rows_pack.py` is WITHDRAWN.** Its INSTRUMENTS.txt line now carries `legs={WITHDRAWN}`, so no leg's R-SELF accepts it.
  The file and its rehearsal logs are kept as history. **H5R is not ingested**: no rows artifact is built, and `hvb ingest` is
  never run for H5R.

## ADD1-M2 How the instrument is held to the rule (no rule content)

- **Modes.**
  - The governed parameters are the defaults and cannot be changed: round.toml, kit leg H5, member x101, I-25 leg H5R / run
    h5r, the declared sub-run, 5 cells from the x101 lines of `tools/tasks_nlp5_x.tsv` (blob a2508b8b) at the census labels
    of `readings/stabe-cells.txt` (blob ec8bc88e).
  - `--rehearsal` switches to one fixed profile: the scratch round, kit leg K1, kit member m0 / I-25 member H0, 1 cell
    (ACOPP30 at `default`), and a sub-run given by `--rows`.
  - The mode is printed on the RESULT line, e.g. `mode=REHEARSAL[cells=1 member=m0/H0 kit_leg=K1 i25_leg=REHEARSAL-QC; NOT the
    governed check]`, and recorded in SOURCE.json. `verify` refuses any result that is not mode governed with the governed
    params, so preflight rejects a rehearsal-mode result.
- **How kit rows are read.** Through the kit's own loader, read-only: `hvb.store.load.load_leg` on the store's leg with
  `hvb.run.context.make_context`, exactly as `hvb read`'s default loader builds it (`hvb/cli.py:430-433`).
  - cli.py's three one-line private helpers are spelled out as the public calls they wrap: `_kit` (:62-65) =
    `kit_identity(kit_root())`, `_governed` (:77-78) = `lr.corpora_governed`, and `_store_root` (:81-83) =
    `hvb.data.paths.store_root`.
  - No kit-private name is used. Rows are read with the public `ReachedRow.raw` / `counters().raw` and `WalledRow.confirmed`.
  - This path verifies the leg (manifest, journal, parts) and gives the kit's own wall confirmation. Reading the decoded part
    files directly (as `g6_input_check.py` does) would not, and would need the wall and error classes re-derived.
- **Instruments listed.** INSTRUMENTS.txt now carries:
  - the checker, legs={RUNNER-NLP5,H5R,G6,STAB};
  - the I-3 core (blob ad415c63, unchanged), legs={RUNNER-NLP5};
  - ROW-MAP (blob 83e7e060, unchanged), legs={RUNNER-NLP5,G6,STAB};
  - `legs/preflight_leg.sh`, new blob 8fc8b8bc (after the intermediate 96628634, which failed rehearsal run 1). Its RUNNER
    check is the `verify` call; G6 and STAB list the checker; H5R lists the checker and ROW-MAP.txt.
  - qpdcore's blob is unchanged.

## Rehearsal (synthetic, never evidence)

- **Checker.** `legs/rehearsal/runner_nlp5/rehearse_runner_nlp5.py`, run 4 log `rehearse_runner_nlp5-run4.log`: `RESULT
  rehearse_runner_nlp5 rc=0 checks=130 pass=130 preconditions=10/10`. ACOPP30 H0 only, the existing artifacts, no solve.
  - Covered: every case C782 names, the R-MEASURE gate, STATS-NULL, STALE, and the `verify` faults.
  - Each guard has a guard-removal mutation that is shown to pass wrongly. Where a guard is backed by a later layer, the
    layers are removed together.
  - Runs 1-3 are kept, with their causes, in the INSTRUMENTS.txt line.
- **Preflight** (blob 8fc8b8bc). `legs/rehearsal/preflight_x/run_pfx_add1.sh`, run 2 log `run_pfx_add1-run2.log`: `REHEARSAL
  I-2 kit-leg cases=74 fails=0 rc=0`.
  - All of run 5's cases are re-run on the frozen tree (FREEZE.json is committed now: the real tree is the positive control,
    and the FREEZE refusals run on a throwaway tree without it). Every earlier mutation binds again.
  - The A-9 cases cover H5R's list (the checker and ROW-MAP.txt) and the list of G6 and STAB (the checker).
  - The RUNNER PASS path, never rehearsable before, runs on a fixture data root with a forged governed-shaped committed
    result: G6 rc 0.
  - Its refusals, each rc 2 RUNNER: a stale input, a rehearsal-mode result, a SOURCE not committed, the real data root
    (LOCATION), and the checker edited after the record (BLOB).
  - Each A-9 guard has a guard-removal mutation; removing the verify call gives rc 0 on a stale result.
  - Run 1 (6 FAIL) is kept: preflight's refusal message showed the checker's `R-SELF ... ok` line. The rc was right; the
    message is fixed in 8fc8b8bc.

## Step-5 check (row-free): nothing else needs RUNNER-NLP5 read or H5R ingested

- **`hvb decide`** requires a verdict only for the conditions the decision reads (`hvb/decide/engine.py:255`, `:307-308`;
  `table.py:64-69`). RUNNER-NLP5 is in neither `[decision] inputs` nor any composite (round.toml:1371, :1392-1421). A verdict
  for it would be refused, as "not read by the decision" (`engine.py:283-284`).
- **Artifact manifests** are bound only for the verdicts given (`engine.py:299`, `:175-181`).
- **Governance** (`hvb/guard/self.py:104-122`) and phase 2 (`check_phase2`) look at the round and the table, not at legs.
- **`hvb status`** prints `LEG H5R ABSENT` and returns 0 (`hvb/cli.py:201-202`, `:225-238`).
- **`hvb verify`** reads one named leg. RESULTS rendering lists a condition with no verdict file as "NOT READ"
  (`hvb/report/results.py:218-222`), so RUNNER-NLP5 will appear there as NOT READ. That is disclosed here.
- **Usage note, not a requirement.** `--all` on `hvb read` or `corun_nr.py` would select RUNNER-NLP5 (`hvb/read/engine.py:
  334-343`) and refuse it on the un-ingested H5R. The step-18 readers name the decision's conditions (EXEC M-2 F1).
- `hvb check` rc 0 and config_sha256 b95e1df7... unchanged: `legs/add1/hvb-check-a9.log`.

## Unchanged

No bar, threshold, alpha, K rule, arm, member set, population, decision row, FWER term, STOP rule or order changes. The
following are not edited: round.toml (its `[[condition]] RUNNER-NLP5` with its params), EXEC, KITPIN, DECL, INT, the kits,
hven-bench, and any file under src/, include/, tests/, cmake/ or bench/. Nothing has run H5, H5R, LANE-NLP5 or G6. The round
store `2026-12-qpd-x` and the pilot store were only read (the preflight rehearsal reads the store, and copies its files into a
fixture root).

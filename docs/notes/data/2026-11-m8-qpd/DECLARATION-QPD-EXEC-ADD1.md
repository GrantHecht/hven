# DECLARATION-QPD-EXEC-ADD1: the runner check RUNNER-NLP5 by a round-local instrument (amendment A-9) and ROW-MAP (mechanics)

> **Status: DRAFT, 2026-12-04 -- revised under settler ruling C785 (the rulings on the one external review, verdict NOT SAFE
> TO FREEZE), for a settler freeze. NOT frozen.** First written under ruling C782, which replaced this file's earlier draft
> (ruling C781: a rows-artifact packager; its STOP questions Q1-Q4 are answered by C782). No governed row exists, and none is
> produced under this draft.
>
> It amends `DECLARATION-QPD-EXEC.md` (FROZEN r3; EXEC) as amended by `DECLARATION-QPD-EXEC-KITPIN.md` (FROZEN). It edits
> neither of them, nor `DECLARATION-QPD.md`, nor `round.toml` (raw_sha256 4d0f6adb..., config_sha256 b95e1df7..., both
> unchanged; `hvb check` rc 0, `legs/add1/hvb-check-a9.log` and `legs/add1/hvb-check-c785.log`).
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
- round.toml:1364-1367: `[[condition]] RUNNER-NLP5`, `test = "row_identity"`, `legs = ["H5R", "H5"]`, `params = {arm = "QB",
  member = "x101", exclude_columns = ["wall_s", "options_label", "options_digest", "cell_id", "set_digest", "split",
  "budget_wall_s", "counters.cell_id"]}`; round.toml:134-136, `[exclude] cells`, which lists NLP-46 BRITGAS default and
  NLP-46 STEENBRE default among its five cells.
- The frozen reader: the kit's `hvb/stats/row_identity.py` (kit-p6b-qpd-1a1a0c1): exclusions :166-169 and :231-232, walls
  :243-259, comparison :262-278, the pass rule :289-292 with `min_population` (:139; `hvb/stats/rules.py:79-80`, default 1).
- `legs/preflight_leg.sh` at blob f0819552, lines 31-32 (the rule: "RUNNER (EXEC M-5), for G6, NUL and STAB only:
  `hvb read <round> --condition RUNNER-NLP5` rc 0; otherwise REFUSE, rc 2 RUNNER") and lines 222-227 (its code); line 244
  (`RINSTR=`, H5R's instrument list).
- Also read through these: EXEC:793 (M-17 step 9, "H5 and H5R, then RUNNER-NLP5 rc 0"), EXEC:218-219 (A-5), EXEC:249-250
  (A-6), EXEC:625 (M-9), EXEC:691 (M-14's preflight row).

**New text.**
- The runner check is the round-local instrument **`legs/runner_nlp5_check.py`**. RUNNER-NLP5 stays its name. The
  `[[condition]] RUNNER-NLP5` stays in round.toml, unread by `hvb`; the checker reads its params (`exclude_columns`,
  `min_population`) and round.toml's `[exclude]` through the kit loader. The config sha does not change.
- **Inputs.** The H5R I-25 sub-run (`.row` files, member x101, corpus build 3eabb21723212e26) and the H5 kit rows (member
  x101, the same build), for the five NLP5 cells at their census labels.
  - H5R's I-25 output is `$HVB_DATA/rows/2026-12-qpd-x/H5R` (sub-run `.../PROD-R`). Its RUN.prov, tasks.tsv and
    runcells2.log are mandatory: a missing one is a refusal (rc 2 INPUT-MISSING), never a file left out of the hash set.
  - H5's rows are read with the kit's own loader, read-only, from the store.
- **Same binary.** Both sides must record the same binary: the I-25 RUN.prov (build_id, binary_sha256, hven_pin_sha) must
  equal the H5 manifest's arms.QB (build_id, lane_sha256, hven_sha), with build_id 3eabb21723212e26, and every complete `.row`'s
  `hven_pin_sha` must equal RUN.prov's (no truthiness guard; a wall file's too, where it carries one). A mismatch is a refusal
  (rc 2 BINARY).
- **Join.** On (problem, base label, member). Exactly one row per side per cell, and exactly the five roster cells on both
  sides. Anything else is rc 2 COUNT.
- **Exclusions, as the frozen reader.** A kit cell whose cell key (the planned cell's pair key without its member part) is in
  round.toml's `[exclude]`, and the `.row` that joins it, are removed from the comparison and listed on an `EXCLUDED` line each
  (row_identity.py:166-169, :231-232, :286). At the census labels this removes BRITGAS default and STEENBRE default, so at
  most three of the five cells are compared. The excluded cells are still read and structurally checked -- roster, join, label
  echo, member, budget facts, R-SCHEMA, PARSE, empty values, the pin, I-26 and the kit loader -- because the kit reads and
  structurally checks every `.row` of an artifact before it excludes anything (artifact `check_structure`, row_identity.py:126;
  its join counts duplicates over every row, :224-230). R-ERR, R-WALL, the `traced` control and the comparison are not
  applied to them, as the kit applies its walls and comparison only to the cells it keeps (:243-278). A cell that is never
  compared cannot hide a difference.
- **What is compared.** Every compared column, through the committed `legs/ROW-MAP.txt`. The columns not compared are the frozen
  `exclude_columns` of RUNNER-NLP5, verbatim, **plus `traced`**.
- **`traced` control.** `traced` must be exactly 1 on every kept reached I-25 row and exactly 0 on every kept reached kit row,
  else the check fails (rc 1). So the extra exclusion can hide nothing but the known difference that both runners have by
  construction.
- **Empty values.** An empty value of any key in any `.row` (complete or a wall file, excluded cells included) is rc 2
  STATS-NULL, exactly as the kit's rows-artifact rule (`hvb/store/artifact.py` `_check_rows`, :497-499; `parse_row_file` :224
  reads an empty value as a null). An empty value in a reached kit row is refused the same way.
- **Rules.**
  - Statuses and counters must match exactly. Measure-class columns go by R-MEASURE.
  - R-ERR and R-WALL come first, on the kept cells.
  - **R-ERR refuses a HARNESS failure and compares a SOLVER failure.** On the I-25 side, qpdcore's R-ERR unchanged: threw=1,
    status `error`, a void row (iterations 0 and eval_f 0) and a crash (no CELL_END, no timeout record) are refused. On the kit
    side, a cell in the manifest's `error_cells` or `exception_cells`, or a row of the kit's own class EXCEPTION, HARNESS_ERROR
    or VOID, is refused. A solve that ends in a solver failure (status stalled, diverging, numerical_error or interrupted;
    outcome `error`) is an ordinary row on both sides and is compared: a solver failure identical on both runners is agreement.
    The facts and citations are in "Error rows" below.
  - A wall on one side only is a difference (rc 1); a kit wall that is not solo-confirmed while the `.row` reached is rc 2
    WALL-UNCONFIRMED (row_identity.py:253-256).
  - A wall on both sides is NOT-REACHED: listed, never compared, and omitted from the count, as the frozen reader
    (row_identity.py:249-252), with an unconfirmed kit wall disclosed on its line.
- **Pass.** It passes (rc 0) iff no difference, no one-sided wall, no `traced` violation, and compared_cells >=
  `min_population` -- RUNNER-NLP5 declares none, so the frozen default 1 (`rules.min_population`, read through the kit).
  Fewer compared cells with nothing found is rc 3 NONVAC, as the frozen reader. (The earlier draft's "compared_cells == 5" is
  WITHDRAWN, ruling C785 R3: with the two excluded cells it could never pass.) R-SELF is in the house style. It fails closed on
  any input it cannot read.
- **Preflight.** For G6, NUL and STAB, preflight requires this instrument's `verify` rc 0 on the committed result, in place of
  `hvb read RUNNER-NLP5`. The token stays RUNNER.
  - The committed result is `legs/runner/RUNNER-NLP5.SOURCE.json` with its log. At M-17 step 9 it is written by
    `runner_nlp5_check.py check` with the governed defaults; no override is allowed, and the governed entry points cannot take
    a hook.
  - **`verify` does not trust the record; it re-runs the comparison** (ruling C785 R1):
    - early, named checks of the record against the live tree: mode governed with the governed params, rc 0, the live blobs
      of the checker, the I-3 core and ROW-MAP, the round's config_sha256, the kit tree, the declared input locations, and the
      sha256 of every input file (the H5 manifest and every file it lists; the sub-run's RUN.prov, tasks.tsv, runcells2.log and
      every `.row`);
    - then it **re-runs the governed check itself on the live declared inputs** (H5 through the kit's own loader), requires
      the re-run's rc 0, and requires the committed record to **equal the document the re-run produces**, field for field,
      except the listed non-semantic fields: only `values.utc`.
  - Anything else is rc 2 RUNNER.
- **M-17 step 9** reads: "H5 and H5R, then the runner check (A-9) rc 0, its result and log committed".

**Semantic delta from the frozen `row_identity`.** Every difference between this instrument and `hvb read RUNNER-NLP5` (the
frozen reader at kit-p6b-qpd-1a1a0c1 with RUNNER-NLP5's params), after rulings C785 R1-R3:
- **Weaker (one item).** `traced` is not compared. It is excluded beyond the frozen `exclude_columns`, with the 1/0 control
  above, because the two runners differ in it by construction (see Disclosed).
- **Stricter, and affirmed by the settler (C785 R4):**
  - the same-binary and provenance cross-check: RUN.prov's build, binary and pin against the H5 manifest's arms.QB, the binary
    re-hashed on disk, the RUN.prov fields of the I-25 table (leg, run, profile PROD-R, wall 300 s, MKL/OMP 1, corpus harness
    at e80654847, lane build corpus, rerun 0, runcells2 rc 0), each complete row's pin equal to RUN.prov's, and I-26 on the
    rows (the frozen reader checks RUN.prov's key formats only, `_check_rows`);
  - the exact roster, member, census label and budget: the five x101 lines of `tools/tasks_nlp5_x.tsv` at their census
    labels, tasks.tsv equal to them, the `.row` set equal to the task set, and the kit leg planning exactly those cells with
    those budget facts. One consequence: a missing `.row` of an EXCLUDED cell is rc 2 COUNT here, where the frozen reader
    would not count it (it joins only the cells it keeps, row_identity.py:233);
  - the exact `.row` schema key set (qpdcore R-SCHEMA against `COLUMNS-QB-row.txt`) and PARSE (echo = task, integer counts,
    a status);
  - the harness-error refusal: the frozen reader has no error rule and compares two identical rows whatever they are; this
    instrument refuses a harness failure on either side (and compares a solver failure, as the frozen reader does);
  - the full-label echo equality: the `.row`'s full label must equal the kit cell's planned full label (the frozen reader joins
    on the base label only);
  - the ROW-MAP blob pin and its key set equal to `COLUMNS-QB-row.txt`, the measure-set cross-check (the harness's measure keys
    map onto the kit's measure columns), the mandatory I-25 files, input hashes before and after the read (STALE), and verify's
    re-run;
  - the empty-value rejection, which is now EQUAL to the frozen rule on the `.row` side (any null in any `.row`,
    artifact.py:497-499; the earlier draft refused an empty value only in a compared column, and let an empty pin through) and
    also applied to the kit rows, where the kit never writes an empty value.
- **Unchanged from the frozen reader:** the compared-column coverage (every canonical column minus the exclusions, each with
  exactly one source key through a bijective ROW-MAP, row_identity.py:186-219); the measure tolerance (the harness's
  `schema/compare.py:58-84` at e80654847 and the kit's `hvb/schema/measure.py:18-44` are the same function, MEASURE_REL 1e-5
  and MEASURE_ABS_FLOOR 1e-13 in both); the exclusions (round.toml's `[exclude]`, applied by cell key); the walls (both-walled
  NOT-REACHED and omitted, one-sided rc 1, unconfirmed kit wall rc 2); `min_population` (the declared value, default 1); the
  legacy-wall relaxation refused (row_identity.py:89-91).

**Error rows (C785 R3; facts, with file:line).**
- **A `.row`** is the lane binary's stdout cell block, written verbatim by runcells2 (`tools/runcells2.py:31`). The lane is
  `lanes/hven/hven_bench_cell.cpp` at hven-bench e80654847 (blob cbfe6851, the `lanes` tree 4319ab15 that build 3eabb217 names
  as its lane_src).
  - Harness failure, (i): a thrown exception writes a block with `threw=1` and `exception=...` and no status or outcome
    (:2189-2200); a crash or kill leaves no CELL_END, and a timeout leaves runcells2's `rc=124` record (qpdcore `SubRun`,
    `qpdcore.py:416-422`); a void row has iterations 0 and eval_f 0. qpdcore's R-ERR refuses threw=1, status `error`, a void
    row and a crash (`qpdcore.py:695-727`); a threw=1 block also fails R-SCHEMA first (its key set is not COLUMNS-QB-row.txt).
  - Solver failure, (ii): a solve writes `status=<hven::to_string(SolveStatus)>` and `outcome=<normalise_outcome>`
    (:2216-2217). kStalled, kDiverging, kNumericalError and kInterrupted give outcome `error` (:166-184) with status
    `stalled` / `diverging` / `numerical_error` / `interrupted` (hven `src/core/enum_names.cpp:32-53` at f02e11035, the pin of
    build 3eabb217); kIterationLimit / kWorkLimit / kTimeLimit give outcome `dnf_budget` with status `max_iter` /
    `work_limit` / `time_limit`; kInfeasible gives `infeasible`. The lane never writes status `error`. qpdcore's R-ERR classes
    all of these `reached`, so they are compared.
- **A kit row** is written by `hvb/run/cell.py` `make_row`.
  - Harness failure, (i): a threw=1 block or an empty or failed process is verdict `error` (`cell.py:212-217`, with the
    defects of :219-239), written with outcome `error` and status as the block gave it (null when absent: :79-80, :103); the
    journal lists such a cell in the manifest's `error_cells`, a threw=1 cell also in `exception_cells`
    (`hvb/store/journal.py:136-139`); the loader refuses a failed process outright (ERR-EXIT, `hvb/store/load.py:799-804`) and
    keeps a cleanly-exited exception as an ERR-EXC row. The kit's `row_class` (`hvb/store/reading.py:67-82`) classes rows
    EXCEPTION (an exception cell), HARNESS_ERROR (status null), VOID or INVALID.
  - Solver failure, (ii): verdict `ok`, outcome the lane's own (`cell.py:82`), status the lane's name; `row_class` REACHED.
- The checker does the classification itself; qpdcore's blob (and its R-ERR, frozen text for other legs) is unchanged.

**Disclosed.**
- The two runners differ in tracing by construction. runcells2 always passes `--trace` (`tools/runcells2.py:29`, blob
  64f99796, pinned by I-25). The kit never does (`hvb/run/cell.py:47`, "traced -> 0 (the kit passes no --trace)"). `traced`
  is a canonical `pin` column (`hvb/schema/columns.py:133`).
- **What the 1/0 control shows, and what it does not.** The control shows which mode each runner ran in: tracing on for every
  I-25 row, off for every kit row. That tracing moves no OTHER compared value is an EMPIRICAL observation, not a proof:
  - on ACOPP30 H0, where 317 of the 318 compared values agree and only `traced` differs (`legs/add1/run_derive.log:83-87`,
    `VALUE-DIFF traced row(traced)=1 kit=0`);
  - in the earlier attached-observer evidence, `docs/notes/data/2026-09-m6-w6-attached-cost/README.md` (M6 W6 T6, HEAD
    b0a7ffaa): an attached observer left the counters byte-identical in all 55 comparisons (1597 cell-comparisons) -- evidence
    about hven's observer path at another commit, not about this lane's `--trace` at f02e11035;
  - and, when H5/H5R run, on the compared cells of the check itself.
  It is NOT shown for near-wall behaviour (a trace sink's cost could move a cell across the 300 s wall) or for any member other
  than x101.
- **Why the round proceeds on that.** G6's NLP5 rows feed the power computation only (EXEC M-4, PREFREEZE-GATES-r4 G6); every
  wall is re-run alone (I-21) before any row is read, so a wall a trace sink could cause is re-run; and the frozen check had the
  same x101-only scope (round.toml:1367, `member = "x101"`). The amendment does not widen what the frozen check could show.
- H0 vs the kit's member code `m0` does not matter for H5R, which is x101 on both sides. It matters only for the ACOPP30 H0
  rehearsal profile.
- The governed check is not rehearsable on real rows before H5 exists. Its rehearsal profile is ACOPP30 H0 (1 cell, kit member
  m0) and is never accepted by preflight; the governed profile is rehearsed on FIXTURE data roots (Part II).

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

**Why blind.** No governed row exists: neither H5 nor H5R has run. The instrument was written from code and from the facts
above. It was rehearsed on ACOPP30 H0 (QB arm, the existing scratch artifacts of the ROW-MAP derivation) and on synthetic
FIXTURE data roots, never on an NLP5 row. RUNNER-NLP5 is not a decision input (EXEC:526; `[decision] inputs` does not name it).
No bar, threshold, alpha, K rule, arm, member set, population, decision row or FWER term changes. G6, NUL and STAB stay gated on
the runner check exactly as before. The only change is the rule by which that check passes.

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
  - **No hook in a governed path (C785 R5).** `run()`, which `check` and `verify` call, has no hook parameter. The rehearsal seam
    `kit_hook` (a function applied to the loaded kit rows before any rule reads them) is accepted only by `run_rehearsal()`,
    and only in the rehearsal profile; the governed profile is refused rc 2 HOOK there and in the internal `_run()`.
- **How kit rows are read.** Through the kit's own loader, read-only: `hvb.store.load.load_leg` on the store's leg with
  `hvb.run.context.make_context`, exactly as `hvb read`'s default loader builds it (`hvb/cli.py:430-433`).
  - cli.py's three one-line private helpers are spelled out as the public calls they wrap: `_kit` (:62-65) =
    `kit_identity(kit_root())`, `_governed` (:77-78) = `lr.corpora_governed`, and `_store_root` (:81-83) =
    `hvb.data.paths.store_root`.
  - No kit-private name is used. Rows are read with the public `ReachedRow.raw` / `counters().raw` and `WalledRow.confirmed`.
  - This path verifies the leg (manifest, journal, parts) and gives the kit's own wall confirmation. Reading the decoded part
    files directly (as `g6_input_check.py` does) would not, and would need the wall and error classes re-derived.
- **SOURCE.json** is format `qpd-runner-nlp5/2`: rc, counts (cells, excluded, compared, differing, one-sided and both walls,
  traced violations), the finding lines, values (mode, params, blobs, config, kit tree, exclusions, min_population, token, utc)
  and the input hashes. `verify` rebuilds this document from its re-run.
- **Instruments listed.** INSTRUMENTS.txt carries:
  - the checker, new blob 2c2a92a5 (was 1211b86d), legs={RUNNER-NLP5,H5R,G6,STAB};
  - the I-3 core (blob ad415c63, unchanged), legs={RUNNER-NLP5};
  - ROW-MAP (blob 83e7e060, unchanged), legs={RUNNER-NLP5,G6,STAB};
  - `legs/preflight_leg.sh`, new blob 8323819a (was 8fc8b8bc): its RUNNER comment now says verify re-runs the check; its code
    is unchanged. G6 and STAB list the checker; H5R lists the checker and ROW-MAP.txt.
  - qpdcore's blob is unchanged.

## Rehearsal (synthetic, never evidence)

- **Fixtures for the governed profile.** `legs/rehearsal/runner_nlp5/make_fixture_h5.py` writes, into a fixture data root
  under `$HVB_DATA/tmp` (links to the real venvs/kits/builds/decoded/sources, a copy of the round store's BINARIES.json and
  MODE/), a kit leg H5 of round.toml **by the kit's own writer** -- the plan, builds, mode table and load context of
  `make_context`, a journal appended through the kit's `Journal`, published by `complete_leg` with `make_row` and
  `audit_staged`, so the kit's audit accepts it or the builder fails -- and an H5R sub-run whose five `.row` files agree with it.
  Options: `--solver-failure P` (a solver failure on both sides), `--wall P` (a solo-confirmed kit wall and an echo-only `.row`
  with a timeout record). The governed result in the PASS path is then written by **`runner_nlp5_check.py check` itself**.
- **Checker.** `legs/rehearsal/runner_nlp5/rehearse_runner_nlp5.py`, run 6 log `rehearse_runner_nlp5-run6.log`: `RESULT
  rehearse_runner_nlp5 rc=0 checks=203 pass=203 preconditions=15/15` (run 5, `-run5.log`, 199/199, is the same without the
  governed both-walled case). No solve.
  - R1: the governed check on the fixture FG gives rc 0 with 3 compared and 2 excluded, and `verify` of that result rc 0; the
    hand-made governed-shaped record of runs 1-4 (five copies of one row, K1 copied as H5) is now REFUSED (`VERIFY-FAIL RERUN
    ... rc 2 R-PROV`, `VERIFY-FAIL RECORD`), and so is a hand-made record bound to FG's real inputs that claims 5 compared
    (RECORD). Guard-removal mutation: with the re-run removed, both forged records wrongly pass (rc 0). A missing runcells2.log
    is refused in check (INPUT-MISSING) and in verify; with the reviewed code restored it is silently left out (rc 0).
  - R2: empty pin, empty source_path, empty reference_ok, an empty value in a wall file, an empty compared value, an empty kit
    value in an excluded and in a compared column: each rc 2 STATS-NULL; a different non-empty pin rc 2 BINARY. Mutations: the
    empty-value rule removed gives rc 0 on the none-mapped keys; with it removed AND the pin check given back its truthiness
    guard (the reviewed defect), an empty pin gives rc 0.
  - R3: an excluded cell is listed and not compared (rc 3 in the 1-cell profile), is still structurally checked (STATS-NULL,
    COUNT) and gets no R-ERR; min_population 2 with one compared cell is rc 3; a solver failure identical on both sides is rc 0
    (in-process and governed on FS); on one side only rc 1 DIFF; kit harness failures (error_cells, VOID, status null) and I-25
    ones (void, crash, status error, threw) are refused; the governed both-walled case (FW: ACOPP118 walled on both runners) is
    rc 0 with 2 compared. Mutations: the exclusion removed compares the excluded cell; min_population removed passes 1 < 2; the
    reviewed kit rule restored refuses an identical solver failure (rc 2); the error_cells test removed passes a harness
    failure; the WITHDRAWN `compared_cells == cells` restored gives rc 3 on FW.
  - R5: the governed profile with a hook is refused HOOK in `run_rehearsal` and `_run`; `run` has no hook parameter; with both
    guards removed the governed run takes the hook.
  - Every verify pre-check removed alone is backed by the re-run (RECORD or RERUN, rc 2); removed together with the re-run it
    gives rc 0.
- **Expectations changed from runs 1-4, and why.**
  - c6b (both walled, 1-cell profile): rc 3 still, now because compared 0 < min_population 1, not compared != cells; in the
    governed profile a both-walled cell is omitted and no longer forces rc 3 (new case g2: rc 0).
  - The forged governed-shaped record (run 4's v0, the preflight's a9-pass): was the PASS path, rc 0; now REFUSED (v-forged,
    a9-forged), because verify re-runs the comparison. The PASS path is a result the checker produced on a fixture (g0/v0).
  - v3b (compared_cells recorded as 4): was an RC refusal against `== 5`; the count is no longer a pre-check, and the claim is
    refused by RECORD (the re-run's document says 3).
  - mut-vmode / -vrc / -vblob / -vcfg / -vkit / -vstale / -vloc (one verify check removed): were rc 0; now rc 2 (the re-run
    backs each one); the wrong pass needs the check AND the re-run removed (the `-all` variants).
  - mut-null (the comparison's STATS-NULL removed): was rc 1 DIFF; now the structural empty-value rule refuses first (rc 2, a
    LAYER); removing both gives rc 1 DIFF.
  - v2b / v2c (an extra `.row`, an edited kit part): STALE as before, now also a RERUN refusal (COUNT, KIT-LOAD).
  - A missing `.row` of an excluded cell (new c26c): rc 2 COUNT by the exact roster, where the frozen reader would not count it
    (listed under the stricter items of the semantic delta).
  - RESULT lines read `compared_cells=N excluded=M of P` (was `N/P`): e0, e1, mut-args.
- **Preflight** (blob 8323819a). `legs/rehearsal/preflight_x/run_pfx_add1.sh` (edited in place; runs 1-2 at its earlier blob
  d5fec51a), run 3 log `run_pfx_add1-run3.log` (base 4993b00d0, driver c06f005e): `REHEARSAL I-2 kit-leg cases=76 fails=0 rc=0`, 60/60 preconditions.
  - Every case of runs 1-2 again; the RUNNER PASS path (a9-pass-G6 rc 0) now on a SOURCE written by the tree's own checker on
    the fixture F2 (make_fixture_h5.py); the hand-made forged SOURCE is the negative case a9-forged (rc 2 RUNNER, `VERIFY-FAIL
    RERUN`), and its guard-removal mutation mut-a9-rerun (the checker's re-run removed, the mutant blob declared and REHEARSED
    in its throwaway tree) gives G6 rc 0 on the forgery.
  - Its other A-9 refusals, each rc 2 RUNNER: a stale input, a rehearsal-mode result, a forged mode=rehearsal, a SOURCE not
    committed, the real data root (LOCATION), and the checker edited after the record (BLOB); removing preflight's verify call
    gives rc 0 on a stale result.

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
  334-343`) and refuse it on the un-ingested H5R. Conditions are always named explicitly; the step-18 readers name the
  decision's conditions (EXEC M-2 F1).
- `hvb check` rc 0 and config_sha256 b95e1df7... unchanged: `legs/add1/hvb-check-a9.log`, `legs/add1/hvb-check-c785.log`.

## Unchanged

No bar, threshold, alpha, K rule, arm, member set, population, decision row, FWER term, STOP rule or order changes. The
following are not edited: round.toml (its `[[condition]] RUNNER-NLP5` with its params, its `[exclude]`), EXEC, KITPIN, DECL,
INT, qpdcore.py, the kits, hven-bench, and any file under src/, include/, tests/, cmake/ or bench/. Nothing has run H5, H5R,
LANE-NLP5 or G6. The round store `2026-12-qpd-x` and the pilot store were only read (the rehearsals copy its BINARIES.json,
MODE/ and, for preflight, the whole store into fixture roots).

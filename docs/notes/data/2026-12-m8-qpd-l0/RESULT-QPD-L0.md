# RESULT-QPD-L0: round 2026-12-qpd-l0

Evidence for this note is in `runs/final/` (paths below are relative to this directory). The store, rows and runner
state were read-only throughout the close-out; nothing was run, rebuilt or re-decided. DECLARATION-QPD-L0.md,
round.toml, FREEZE.json, INSTRUMENTS.txt and `legs/` are as frozen.

## 1 Outcome: STOP (instrument refusal)

Settler ruling C813: the formal outcome of this round is **STOP (instrument refusal)**. It is not SHIP-CAP and not NOTHING.

Why, from `runs/final/decide-output.txt` (the decide step, lines 149-195 of `runs/final/run_l0.log`):

- Every leg completed. `hvb verify` of EA and EAN, the walls, errors and budget readers, both certificate conditions, the
  READY precondition and the 18 filtered conditions all returned rc 0.
- `hvb decide` returned **rc 3**. Four conditions, ONETRAIN-Q0, ONECAP1-Q0, ONECAP01-Q0 and ONENLP46-Q0
  (`signed_rank` on `stability_D`, `expect = "no_reject"`), each carry a verdict with rc 3 and the line
  `NONVAC no non-zero difference among N` (N = 119, 119, 119 and 19). Decide reports
  `NONVAC condition <id>: verdict rc 3 (a population below its minimum) carries no answer` for each.
- The other 14 filtered conditions (V2-QB, V2-Q0, ZC-Q0-EA and ZC-Q0-EAN among them) are rc 0, passed true; READY is true.
- Under DECLARATION-QPD-L0.md section 4 ("Refusals and STOPs") and DECL D-12 rule 1, a verdict with rc 2 or 3 is a decide
  refusal, which is a STOP, never a NOTHING.
- The runner ended in `STATE FAILED 2026-12-04T22:27:57Z` (`runs/final/STATE`, `runs/final/FAILED`). It was not cleared.

The sentence the four rc 3 lines support: on the compared problems there was no problem whose `stability_D` differed
between the arms, so the signed-rank test had no population. Section 5 reports the row-level identity measured afterwards.

## 2 Conditions and READY

All rc and passed values are from `runs/final/filtered/<id>.verdict.json` (field `verdict.rc`, `verdict.passed`);
filtered means the `corun_nr` file that decide read (the `.corun-nr.json` companions are beside them). V2-QB's
unfiltered copy is also in `runs/final/v2qb-filtered/`.

| condition | test | rc | passed | key line |
|---|---|---|---|---|
| ONETRAIN-Q0 | signed_rank | 3 | none | NONVAC no non-zero difference among 119 |
| ONECAP1-Q0 | signed_rank | 3 | none | NONVAC no non-zero difference among 119 |
| ONECAP01-Q0 | signed_rank | 3 | none | NONVAC no non-zero difference among 119 |
| ONENLP46-Q0 | signed_rank | 3 | none | NONVAC no non-zero difference among 19 |
| R1TC-Q0 | tail_guard | 0 | true | (no lines; violations: none) |
| R1NLP-Q0 | tail_guard | 0 | true | (no lines; violations: none) |
| S1rlTC-Q0 | robust_loss | 0 | true | ROBUST strict losses=0 loss_names=0 gains=0; ROBUST acceptable losses=0 loss_names=0 gains=0 |
| S1rlNLP-Q0 | robust_loss | 0 | true | same two lines, all zero |
| S1spTC-Q0 | sum_p | 0 | true | 16 SUM-P lines, 16 PASS (e.g. cap01-q strict cells=118 sum_p_arm=100.333 sum_p_base=100.333 margin=+0.500 PASS) |
| S1spNLP-Q0 | sum_p | 0 | true | 4 SUM-P lines, 4 PASS (e.g. nlp-q strict cells=18 sum_p_arm=6.000 sum_p_base=6.000 margin=+0.500 PASS) |
| S2TC-Q0 | geomean_ratio | 0 | true | GEOMEAN LA median=1.000000 max=1.05; GEOMEAN EV median=1.000000 max=1.05 |
| S2NLP-Q0 | geomean_ratio | 0 | true | GEOMEAN LA median=1.000000 max=1.05; GEOMEAN EV median=1.000000 max=1.05 |
| S2FTC-Q0 | family_sign | 0 | true | (no lines; every family's plus/minus flag false in the verdict values) |
| S2FNLP-Q0 | family_sign | 0 | true | (no lines; same) |
| V2-QB | certificates | 0 | true | CERTS QB rows=179 STATIONARY=179 |
| V2-Q0 | certificates | 0 | true | CERTS Q0 rows=179 STATIONARY=179 |
| ZC-Q0-EA | zero_counters | 0 | true | 14 qpd.* columns; `nonzero` empty; reached Q0 rows read: CAP-238-01 1422, CAP-238-1 1428, TRAIN-238 1416 |
| ZC-Q0-EAN | zero_counters | 0 | true | 14 qpd.* columns; `nonzero` empty; reached Q0 rows read: NLP-46 100 |
| READY | external (precondition) | 0 | true (value 1) | counts a1_legs_checked=4, legs_complete=4, rehearsals_checked=7; budget `E-A reruns=0 cap=60 ok` |

READY: `runs/final/READY/READY.json` (recorded 2026-12-04T22:27:20Z) and its source `runs/final/READY/READY.source.json`
(sha256 646b13bd..., the figure in `run_l0.log`; byte-equal to the copy under `$HVB_DATA/rows/2026-12-qpd-l0/`).
Note: that source cites `run_l0.log` by the sha256 it had when READY was produced (311731d0...), which is not the
sha256 of the finished log copied here, because the log grew afterwards (the runner appended the 14-step tail).

The four rc 3 populations (from each verdict's `sizes`): ONETRAIN, ONECAP1 and ONECAP01 had 119 problem units each;
ONENLP46 had 19 units (34 cells, 10 not-reached cells in 32 not-reached pairs, 2 absent pairs).

## 3 Run timeline

From `runs/final/run_l0.log` (SLICE-START / SLICE-END and PROJECTION lines) and, for the ok/wall split of the EAN
exclusive attempts, from the EAN journal (`runs/final/slice-attempts.py`, output `runs/final/slice-attempts-EAN.txt`;
journal sha256 f4d1a676... in `runs/final/SHA256-store.txt`). Times are UTC on 2026-12-04. Wall-clock is informational
only (CLAUDE.md section 7); no duration here is a quotable measurement.

| # | leg | tier | start | end | attempts | notes |
|---|---|---|---|---|---|---|
| 1 | EA | corun | 14:03:34 | 14:18:44 | 8,568 | drained, rc 0; journal: 8,432 ok + 136 reference, 0 walls |
| 2 | EAN | corun | 14:18:44 | 14:34:34 | 156 | drained, rc 5 (exclusive cells remain) |
| 3 | EAN | exclusive (journal s0002) | 14:34:34 | 15:43:36 | 20 | end=budget; 9 ok, 11 walled |
| - | | | | | | PAUSED-FOR-PROJECTION 15:43:37; resumed by `--continue` 16:02:32 |
| 4 | EAN | exclusive (s0003) | 16:02:33 | 17:31:24 | 18 | end=budget; 6 ok, 12 walled |
| 5 | EAN | exclusive (s0004) | 17:31:24 | 18:54:56 | 20 | end=budget; 10 ok, 10 walled |
| 6 | EAN | exclusive (s0005) | 18:54:56 | 20:00:51 | 20 | end=budget; 10 ok, 10 walled |
| 7 | EAN | exclusive (s0006) | 20:00:51 | 21:06:09 | 18 | end=budget; 7 ok, 11 walled |
| 8 | EAN | exclusive (s0007) | 21:06:09 | 22:12:22 | 20 | end=budget; 10 ok, 10 walled |
| 9 | EAN | exclusive (s0008) | 22:12:22 | 22:25:03 | 4 | drained, rc 0; 2 ok, 2 walled; EAN COMPLETE |
| 10 | CERT-QB | corun | 22:25:47 | 22:26:12 | 179 | drained, rc 0 |
| 11 | CERT | corun | 22:26:21 | 22:26:46 | 179 | drained, rc 0 |

- EAN exclusive total: 120 attempts, 54 ok and 66 walled (sum of the table; matches the 120 exclusive cells of the
  declaration section 7). The 66 walled rows are 33 cell pairs walled in both arms (section 5).
- The first hold's projection (`PROJECTION` lines) gave attempts=20, completed=20, walled=11; the line agrees with
  slice 3 above.
- After EAN: `hvb verify` EA rows=8,568, EAN rows=276, exception=0, harness_error=0; walls reader `corun_nr_pairs=192`;
  errors reader `corun_errors=0`; budget `E-A reruns=0 cap=60 ok`.
- READY recorded 22:27:20; `corun_nr --all` produced 18 FILTER lines; decide ran at 22:27:56 and the runner wrote
  FAILED at 22:27:57.
- A-1 passed before the first row of every leg: four records in `runs/final/A1.jsonl`, each ok with
  fetch/rev-parse/diff rc 0; origin/m8 = b9b6fffc8a3ee238f8c81c30f41e33e3abea8130 and the name list `CLAUDE.md`
  (`A1-dry.jsonl` is the earlier dry-run record, kept for completeness).
- Builds: QB 3eabb21723212e26, Q0 fc4defa86710f110, as declared (`runs/final/hvb-build.log`).

## 4 Disclosed omissions (declared; not restated)

The three omissions of DECLARATION-QPD-L0.md section 6 hold unchanged for this round: (1) VQP-Q0, the QP certificates on
the SENS-Q grids, an accepted risk (items 1 and section 1); (2) N-CAP attribution (a), (b), (d) (item 2); (3) NLP
certificates on the @t and PILOT rows (item 4). Cosmetic: the first line of `INSTRUMENTS.txt` still reads
"DRAFT (after C807)" although the file is the frozen instrument list. It was not edited.

## 5 Row identity (descriptive, outside the pre-registered decision)

Measured after the round, from the finished store, with `runs/final/identity/identity_qb_q0.py` (output
`identity-report.txt`, `identity-diffs.json` beside it). It loads the legs through the kit's own loader
(`hvb.store.load.load_leg` of the pinned kit tree d87a6d8c, as `hvb verify` does; read-only) and compares each (leg,
corpus, problem, config, member) cell's QB row with its Q0 row. Column classes: (i) excluded identity columns
`cell_id`, `options_label`, `options_digest` (the kit's own exclusions; `options_digest` differs between arms by
construction); (ii) excluded wall-clock `wall_s` (no counters column is a time); (iii) compared exactly: `status`,
`outcome`, `iterations`, `factorizations`, `eval_*` and every counters column except those in (iv), with the pin columns
checked equal as a pairing sanity check; (iv) residual-class floats: `objective`, `kkt_*`, and the kit's
`MEASURE_COLUMNS` in the counters file, reported as bit-equality and relative difference without asserting.

Totals (all 4,422 cell pairs; one arm per pair in each count):

| leg | corpus | paired | walled / not compared | compared | exactly equal on (iii) | differing on (iii) | (iv) values bit-equal | max rel. diff (iv) |
|---|---|---|---|---|---|---|---|---|
| EA | TRAIN-238 | 1,428 | 0 | 1,428 | 1,428 | 0 | 17,136 / 17,136 | 0 |
| EA | CAP-238-1 | 1,428 | 0 | 1,428 | 1,428 | 0 | 17,136 / 17,136 | 0 |
| EA | CAP-238-01 | 1,428 | 0 | 1,428 | 1,427 | 1 | 17,136 / 17,136 | 0 |
| EA | all | 4,284 | 0 | 4,284 | 4,283 | 1 | 51,408 / 51,408 | 0 |
| EAN | NLP-46 | 138 | 33 (both arms) | 105 | 105 | 0 | 1,260 / 1,260 | 0 |

- Unpaired cells: none in either leg. The 33 EAN walled/not-reached pairs are walled in both arms (66 walled rows); none is
  walled in one arm only.
- Class (iv): every compared residual-class value is bit-identical between the arms (52,668 of 52,668); the top-20
  worst relative differences list is therefore empty.
- Columns present in one arm only: the 14 `qpd.*` counters columns exist in Q0's counters only (`qpd.band_budget_exhausted,
  band_closing_passes, band_closing_repicks, band_flag_extra_passes, band_pin_shift_admits, drop_band_repicks,
  exchange_band_repicks, exchange_leaver_residual_drops, perturb_activations, perturb_resets, perturb_resumes,
  ratio_band_repicks, ratio_band_ties, repair_order_snaps`). They are 0 on every reached Q0 row of EA (4,284) and EAN
  (105); none is null. No other column is one-sided.

**The one differing cell.** `CAP-238-01 / cutest/DEMBO7 / hven-sqp / sqp-qn / member x4`. Status, outcome, `iterations`,
`eval_*`, every residual-class value, and all other counters are equal. Sixteen counters differ (the results-file
`factorizations` is the same quantity as the counters-file one), QB then Q0:

- `factorizations` 1740 / 1741, `dense_factorizations` 1754 / 1755, `harness_factorizations_total` 1751 / 1752
- `backend_solves_ordinary` 7028 / 7030, `backend_solves_detector` 7477 / 7495, `backend_solves_polish` 5388 / 5389
- `backend_solve_rhs_ordinary` 13958 / 13960, `backend_solve_rhs_detector` 7477 / 7495, `backend_solve_rhs_polish` 5388 / 5389
- `symbolic_analysis_reuses` 866 / 867
- `harness_qpsum_dep_test_solves` 5032 / 5050, `harness_qpsum_dep_tests` 1507 / 1510, `harness_qpsum_dep_dependent` 781 / 784,
  `harness_qpsum_dep_passovers` 95 / 97, `harness_qpsum_dep_blocker_terminations` 4 / 5
- `harness_qpsum_zero_motion_cap_hits` **1 / 0**

This cell is on the round's `[exclude]` list (`round.toml`, "spike-touched cells", pair key without member part, so all
members): no condition read it. Outside the exclude list all 4,266 compared EA pairs and all 100 compared EAN pairs are
exactly equal on (iii) and bit-equal on (iv) (`identity-report.txt`, "split by round.toml [exclude]").

**Does the changed code path execute?** Only partly answerable from the rows.

- No column carries `pt_repair_rereleases`, nor the dead-end repair's release counters (`rank_repairs`,
  `rank_repair_releases`), in either arm's rows, so the cap's new term cannot be read directly. This is a plain gap.
- The only observable proxy is `harness_qpsum_zero_motion_cap_hits` (the old-cap termination counter; the line it guards
  is `walk_engine.cpp:1013-1016` at 6399124ff). QB: non-zero on 1 of 4,284 EA rows (the DEMBO7 cell above) and 0 of 105
  EAN rows. Q0: 0 of 4,284 and 0 of 105. `harness_qpsum_zero_motion_exhausted` is non-zero on 225 EA and 45 EAN rows in
  both arms, with identical values on every cell.
- Inference, not verified from the rows: the code change raises the cap by `pt_repair_rereleases` (incremented at
  `walk_engine.cpp:2957` at 6399124ff, which I read), so the old and new caps differ only on a walk where the old cap
  terminates it, which QB records as a cap hit. The single cap-hit row is then the one row where the path could have
  differed, and its pattern (cap hit 1 in QB, 0 in Q0, same iteration count, a few extra solves and factorizations, same
  result) is what a continued walk would leave. Whether Q0's walk there actually ran the repair term was not observed.

**Instrument controls** (`identity-report.txt`, "INSTRUMENT CONTROLS"). (1) EAN QB rows against a copy with four cells
perturbed in memory (`major_iters` +1; `status` altered; `objective` +1 ulp; `sqp_kkt_residual` set to 1.5e-3): the script
reported exactly those four (two class (iii) cells, two class (iv) values, at relative difference 1.589e-16 and 1.0).
(2) QB member 0 against QB member x1 on EAN: of 35 compared cells, 0 equal on (iii) and 257 of 420 residual-class values
not bit-equal, with relative differences up to 1.0. The script does detect differences.

## 6 What this round does and does not establish

- It establishes that, on the EA and EAN populations as run, every condition other than the four stability guards
  passed, both certificate conditions passed (179 of 179 STATIONARY for each arm), the 14 new `qpd.*` counters stayed zero
  in Q0, and the legs were complete and clean (0 harness errors, 0 walls reruns).
- It does **not** establish SHIP-CAP. The decision table's L2 row needs N to hold, and N includes the four guards, which
  returned no answer; the formal outcome is STOP. **Nothing ships under this declaration.**
- The row identity above is descriptive and was not pre-registered. It does not convert the STOP into a pass and is not
  a substitute for the declared conditions.
- It carries the declared omissions of section 4, including that QP certificates on the SENS-Q grids were not checked.

## 7 Registered riders

1. A `signed_rank` condition with `expect = "no_reject"` has no declared answer when every paired difference is zero:
   the kit returns rc 3 NONVAC, which decide treats as a refusal and the declaration (section 4) as a STOP. A guard
   meant to pass on identical arms therefore cannot pass in the case where the arms are identical.
2. The rehearsal fixtures (`legs/rehearsal/`) never exercised an all-zero-difference population, so the failure was not
   seen before the freeze.

## 8 Evidence index

All under `runs/final/`: `run_l0.log`, `STATE`, `FAILED`, `FIRST-EXCL`, `A1.jsonl`, `A1-dry.jsonl`, `projection.out`,
`continue2.out`, `slice-001..011-*.log`, `hvb-*.log`, `journal-*.log`, `corun_nr-*.log`, `ready_check.log`,
`precondition-READY.log`, `decide.log`, `decide-output.txt`, `legs/<LEG>/MANIFEST.json` and `LEG.json` (EA, EAN, CERT,
CERT-QB), `READY/`, `filtered/` (18 verdicts and 18 corun-nr files), `v2qb-filtered/`, `BINARIES.json`, `identity/`,
`slice-attempts.py`, `slice-attempts-EAN.txt`, `SHA256SUMS` (every committed file). Left only on disk, with sha256:
`SHA256-store.txt` (plan.jsonl, cells.jsonl, TOPOLOGY.txt, certificates.csv of each leg; the row parts are 9,312 files, 49
MB for EA, listed per file in `parts-sha256.txt.gz`, aggregate listing sha256 in `SHA256-store.txt`). The row parts and
the journals stay under `$HVB_DATA/stores/2026-12-qpd-l0/legs/` (read-only).

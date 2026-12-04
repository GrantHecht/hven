# DECLARATION-QPD-EXEC-KITPIN: kit re-pin of the frozen QPD-x round (f5a8437 -> 1a1a0c1)

> **Status: FROZEN, 2026-12-04 — frozen by settler ruling C779 at edf096a54 + this commit.** An amendment to `DECLARATION-QPD-EXEC.md` (FROZEN r3; EXEC below). It
> changes the **tool**, not a rule: no bar, threshold, alpha, K rule, arm, member set, population, condition, decision row,
> FWER term, STOP rule, instrument spec or order changes. `DECLARATION-QPD-EXEC.md`, `round.toml` and its decision block are
> not edited (round.toml sha256 = raw_sha256 4d0f6adb..., unchanged).

## 1. The frozen text being replaced

| file:line | frozen text | becomes |
|---|---|---|
| EXEC:37-38 (Terms, KIT) | "the read-only export `$HVB_DATA/kits/kit-p5-qpd-f5a8437` (hven-bench f5a8437, KIT-TREE d9b02673; INT I-REPIN-P5, INT:83)" | the read-only export `$HVB_DATA/kits/kit-p6b-qpd-1a1a0c1` (hven-bench 1a1a0c1, KIT-TREE d87a6d8c; this file). Interpreter, TMPDIR rule and "kit citations are paths under `hvb/`" unchanged. |
| EXEC:603 (M-8) | "Each new record carries round `2026-12-qpd-x`, the new config sha and the recording kit tree d9b02673." | unchanged and still true: the six records were recorded under d9b02673 and are kept byte for byte (section 5). Under the new kit a re-record of each is a verified no-op. |
| INSTRUMENTS.txt:16-22 (KIT line, as of 9b391f2db) | tag kit-p5-qpd-f5a8437, commit f5a8437, KIT-TREE d9b02673, export path, PYTHONPATH | the new pin, with the old one recorded in a KIT RE-PIN note (commit 9e5ce57d2) |
| INSTRUMENTS.txt:285 (KIT-LEG-TRIPLE) | `kit_tree=d9b0267... rehearse=legs/rehearsal/hvb-rehearse-x.json rehearse_sha256=578baae0...` | `kit_tree=d87a6d8c... rehearse=legs/rehearsal/hvb-rehearse-p6b.json rehearse_sha256=07e048b6...` (the committed record of the new `hvb rehearse`, section 6) |
| `legs/preflight_leg.sh` lines 108 and 230, `legs/g6_input_check.py` line 86, `legs/nlp5_lane_check.py` line 54 | the literal export path `kit-p5-qpd-f5a8437` | `kit-p6b-qpd-1a1a0c1` (path only; section 6) |

Not replaced, because they are historical records: INT:83-94 (I-REPIN-P5, the earlier re-pin) and INT:130; INSTRUMENTS.txt:305
(the rehearsal on kit-p5); every committed log that names kit-p5 (evidence of runs made under it).

## 2. The new pin

- hven-bench commit `1a1a0c1a93ec57d5a2fed7f5a782cc43cd5f291b`, branch `kit-p6b`, PR #3 to main, CI green; it contains PR #2
  (merged to main at 2e7d466). Settler ruling C772: SAFE TO PIN. No tag (this re-pin does not modify hven-bench).
- kit version 1.0.0 (round.toml `kit = "1.0.0"` holds for both kits).
- KIT-TREE `d87a6d8c6f959705499cfb10b36c21ab3fb267ff` (the kit's own algorithm, computed both from git and by `kit_identity` on
  the export's files).
- Export `$HVB_DATA/kits/kit-p6b-qpd-1a1a0c1`, made by the kit-p5 procedure (git archive of hvb corpora lanes sets
  pyproject.toml, KIT-TREE file, `chmod -R a-w`); 249 files, manifest `legs/kitpin/kit-p6b-export.sha256sum`, sha256
  `e277cd89aaa65c5254955c87c571fb8bc4303fee5ba9fc445ab0b07850768c87` (`legs/kitpin/EXPORT.txt`). The kit-p5 export stays in place.
- Interpreter: unchanged (`$HVB_DATA/venvs/kit-p5`, freeze sha256 794c07d8...): pyproject.toml is byte-identical between the two
  exports.

## 3. Why

The pinned kit's `hvb run` crashes in its preflight on every leg that mixes problem sets with and without a `budget_facts`
ceiling (hs sets carry an integer ceiling, the cutest sets none): `run/leg.py:440` (f5a8437) sorts mode keys
`(arm, lane, label, budget_facts)` with plain `sorted()`, and Python cannot order `int` against `None`.

- Evidence: `legs/rehearsal/corun_nr/c5/run_c5-run1.log` (`KIT-BUG TypeError("'<' not supported between instances of
  'NoneType' and 'int'")`, `RESULT run rc=4`) and `legs/rehearsal/corun_nr/c5/kitbug_sortcheck.log` (the frozen round's legs
  sorted the kit's way: every mixed leg raises).
- Scope: 18 of the round's 24 planned legs are mixed (`legs/kitpin/preflight_legs_p6b.log`: `mixed=1`), plus the pilot. The
  round cannot run under the frozen pin. The old `hvb check` did not exercise `hvb run`'s preflight, so check stayed rc 0.

## 4. The kit diff f5a8437..1a1a0c1, every file

15 commits (`legs/kitpin/kit-log.txt`), 26 files, +1632/-20 (`legs/kitpin/kit-diff-stat.txt`). Only the first five files are
in the export; the patch of the exported part is `legs/kitpin/kit-diff-exported.patch`. `diff -rq` of the two exports: exactly
those five files and KIT-TREE differ, no file added or removed.

| file | what changed | can it affect a reader, statistic, classifier, cache key, journal or decision? |
|---|---|---|
| `hvb/config/check.py` (+19) | `hvb check` also drives every planned leg, and each certificate leg row-free from its source plans, through `hvb run`'s row-free preflight; a raise becomes finding `RUN-PREFLIGHT` (rc 4) | No. Adds findings to `hvb check` only. On this round: rc 0, output byte-identical to `legs/interp/hvb-check-exec.log` apart from the KIT/STAMP header (section 5). |
| `hvb/config/model.py` (1 line) | `CorpusSet.budget_facts` must be `>= 0` (`Field(ge=0)`) | No. A load-time validation; no corpus of the round has a negative ceiling. config_sha256 is unchanged (b95e1df7...). |
| `hvb/guard/mode.py` (+16/-2) | `mode_key_order` / `ordered_mode_keys`: one total order over mode keys (None before every int, ints ascending), used by `hvb mode` for the table's entry order | MODE.json's entry order only, and only where the old lambda (None as -1) and the new key disagree, i.e. for a negative ceiling, now refused. Measured: the new kit regenerates MODE/ byte-identically (MODE.json 041733da..., MANIFEST 99dfbcd0..., `diff -r` identical). No reader, statistic, classifier, cache key, journal or decision. |
| `hvb/run/leg.py` (+47/-8) | **The fix:** `expect_mode_keys` visits the leg's mode keys in `ordered_mode_keys` order (was `sorted()` of tuples with int/None, the crash); the per-key check `guard_mode.expected` is unchanged. `queue_order` extracts the slice's existing cell-order logic unchanged (plan order, or the scheduler's order over the row-cache history; certificates never scheduled), the history now built lazily through a closure. `preflight_row_free` is new, called only by `hvb check`. | Only whether a mixed leg can start. The MODE-KEY check covers the same key set (visit order changes only which missing key is named first). Cell order is unchanged in logic and is a scheduling matter, not a row value. Cache lookup/ingest, journal records, verdicts and readers are untouched. |
| `hvb/run/plan.py` (+33/-2) | `cert_task_cell` extracted from `plan_cert_leg` (same tier mapping corun-nr -> corun); `plan_cert_leg_row_free` new, used only by `hvb check` | No. `plan_cert_leg`'s output is unchanged; the new function feeds `hvb check` only. |
| `tu/i19_run.py` (+4/-1), `tests/test_ens.py` (+13) | `member_stores` takes only directories as arm stores (commit e4f8df4, patch-identical to bb69c59 -- same diff sha256 c7928e5f...; bb69c59 is not an ancestor of f5a8437, 1a1a0c1 or kit-v1.0.0, e4f8df4 is an ancestor of 1a1a0c1 and kit-v1.0.0, not of f5a8437) | No. `tu/` and `tests/` are outside the export; no `hvb` call of this round imports them. The round's runcells2 instruments use the harness checkouts pinned in INSTRUMENTS.txt (hven-bench-qpc e80654847, i19 56fa03f), not this commit. |
| `tests/regression/test_preflight_mixed_facts.py` (+349), `tests/support/fakeround.py` (+6/-3) | regression tests for the fix; the fake-round helper gains `corpus_text` and `schedule` parameters | No (tests, outside the export). |
| `runs/2026-12-kit-p6-mixed-smoke/` (7 files), `runs/2026-12-kit-p6b-smoke/` (6 files), `runs/2026-12-kit-p6b-evidence/` (5 files) | the kit's own evidence: mixed-leg end-to-end smokes, the frozen round's check before/after, a sort audit, the MODE-seed regeneration (`mode_regen.py`, used read-only here) | No (evidence, outside the export). |

## 5. Why it is blind to data

- No decision-relevant row, pilot row or gate-input row exists. The store `2026-12-qpd-x` holds BINARIES.json, MODE/ and the
  six precondition records only (no `legs/`); the rows taken before (EXEC header, "Blindness") are unchanged and unread here.
- config_sha256 `b95e1df754568e36ed78a0925ae6f64d74b062f215d8c6ec99fe27904b1ed3ed` and raw_sha256 `4d0f6adb...` are unchanged
  (`legs/kitpin/hvb-check-p6b.log`, `preflight_legs_p6b.log`).
- The MODE table regenerates byte-identically under the new kit (`legs/kitpin/mode-regen-p6b.log`).
- The diff (section 4) touches no reader, statistic, classifier, cache key, journal or decision code. The re-pin was chosen
  from a crash, before any row.

## 6. The store question, and the re-derivations

**Store.** The text keeps `$HVB_DATA/stores/2026-12-qpd-x`:
- EXEC Terms define the store as `2026-12-qpd-x`; the kit derives the store from `[round] id` in round.toml, which this
  amendment may not change, so a fresh store would need a new round id, i.e. a round.toml edit and a new config sha.
- M-1's reason for a fresh store (records bind round_id and config_sha256 and are immutable) does not arise: neither moves.
- The kit's own rules make the kept store valid under the new kit: `hvb build` is idempotent (`data/builds.py`, unchanged;
  build_id does not involve the kit tree); MODE.json and BINARIES.json carry no kit tree; `hvb mode` refuses an existing
  table (`MODE-TABLE`, MODE/ is immutable) and the run preflight reads MODE through `load_mode_table` and `stale_reasons`
  (config, raw, arm options), not the kit tree; `hvb precondition record` treats a record differing only in `utc` and `kit`
  as identical and returns it unchanged (`store/precondition.py:177`, unchanged in the diff), and `hvb decide` validates
  a record by round, config sha, kind, source hash and rc, not by kit tree (`store/precondition.py:206-230`).
- Only the six precondition records name a kit tree (d9b02673, as M-8 says). They stay as they are; the measurements' own
  provenance is their kept source JSON, as before.

**Re-derivations under the new kit** (`legs/kitpin/rederive_p6b.sh`; logs in `legs/kitpin/`):

| item | old | new | result |
|---|---|---|---|
| `hvb check` | rc 0 (`legs/interp/hvb-check-exec.log`) | rc 0, KIT tree d87a6d8c; now drives all 24 planned legs (22 + CERT-QB, CERT row-free) through the run preflight with no finding; body byte-identical to the old log | `hvb-check-p6b.log`; per-leg record `preflight_legs_p6b.log` (24 legs ok, 18 mixed; NR, EP, Q, H5R are artifact legs, not planned, as in check) |
| BINARIES.json | 271785d5... | 271785d5... | `hvb build` idempotent, every arm BUILT with the same build_id, lane sha256 and closure (`hvb-build-p6b.log`) |
| MODE.json | 041733da... (MANIFEST 99dfbcd0...) | 041733da... (MANIFEST 99dfbcd0...) | `hvb mode` in the store: rc 2 `MODE-TABLE` (immutable, recorded in `hvb-mode-p6b.log`); the new kit's `write_mode` into a scratch store: byte-identical, `diff -r` identical (`mode-regen-p6b.log`) |
| P4/P13 (`mode_ea_check.py`, blob unchanged) | rc 0 | rc 0, same lines | `mode_ea_check-p6b.log` |
| L-F1, L-F3, L-MUT, L-LEAN, L-SEAM, G1-B | records d9f43341, e73ba3fd, bdcea592, 55e25ba4, 880057b3, f53e238a | the same bytes | each: rc 0, "unchanged (identical record)", sources cmp-equal; rc/passed/counts as before; `kit`/`utc` keep their recorded values (`precondition-record-p6b.log`) |
| `hvb rehearse` (M-8, M-9 triple) | `hvb-rehearse-x.json` 578baae0..., 21 x 123 = 2583, all PASS | `hvb-rehearse-p6b.json` 07e048b6..., `MATRIX instruments=21 faults=123 cells=2583 pass=2583 fail=0 uncovered=0 error=0 rc=0` (`legs/kitpin/run_rehearse_p6b.sh`; log `hvb-rehearse-p6b.log`) | committed as `legs/rehearsal/hvb-rehearse-p6b.json` + log; the triple's `rehearse_sha256` = 07e048b6... |
| INSTRUMENTS.txt KIT, KIT-TREE, KIT-LEG-TRIPLE, KIT-BINARIES | kit-p5 / d9b02673 | kit-p6b / d87a6d8c | commit 9e5ce57d2 |

**Round-local instruments** (`grep kit-p5-qpd-f5a8437\|d9b02673` over legs/, tools/, land/, pilot/):
- Hard-coded export path, re-blobbed (path only) and re-rehearsed against the new kit (D-3 stage 2 item 2: rehearsal is
  against the committed blob): `legs/preflight_leg.sh` bc44e56b -> f0819552 (run_pfx run 5, after the new rehearse record);
  `legs/g6_input_check.py` 3d39a9ac -> 44b09298 (rehearse_g6 run 2); `legs/nlp5_lane_check.py` 5a5a6276 -> a2b37063 (its
  `HVB_KIT` default; no caller sets HVB_KIT; rehearse_nlp5_lane run 5).
- `legs/corun_nr.py` (blob ed835913, unchanged) uses kit-private names and internals: full rehearsal m1-m6, c1-c4 (run 5)
  and the c5 end-to-end case re-run against the new kit; any difference = STOP.

**Rehearsal results against the new kit** (driver `legs/kitpin/rehearse_p6b.sh`; each in its own box-lane lane hold):

| instrument | blob | evidence | result |
|---|---|---|---|
| `legs/corun_nr.py` | ed835913 (unchanged) | `legs/rehearsal/corun_nr/rehearse_corun_nr-run5.log` | `RESULT rehearse_corun_nr rc=0 cases=10 pass=10`; every CASE/FILTER/RESULT line equal to run 4 apart from scratch paths and the verdict files' sha256 (those also differ between runs 3 and 4 under one kit) |
| `legs/g6_input_check.py` | 44b09298 (was 3d39a9ac) | `legs/rehearsal/g6/rehearse_g6-run2.log` | `RESULT rehearse_g6 rc=0 cases=55 pass=55 preconditions=8/8`; equal to run 1 apart from the synthetic views' manifest sha256 and scratch paths |
| `legs/nlp5_lane_check.py` | a2b37063 (was 5a5a6276) | `legs/rehearsal/nlp5_lane/rehearse_nlp5_lane-run5.log` | `RESULT rehearse_nlp5_lane rc=0 cases=34 pass=34 preconditions=7/7`; equal to run 4 apart from instrument/mutant blob names and scratch paths |
| corun_nr case c5 | ed835913 | `legs/kitpin/c5/run_c5_p6b.log` (driver `legs/kitpin/c5/run_c5_p6b.sh`: run_c5.sh's steps, new kit, scratch data root so the cited store 2026-12-qpd-c5 is untouched; the scratch store's C5S/C5H journals and MANIFESTs kept in `legs/kitpin/c5/journal/`) | `RESULT run_c5 rc=0`: both legs `hvb verify` rc 0; `FILTER C5-TG ... forced=0 kit_rc=0 filtered_rc=0 byte_equal=1 cache_hits_followed=1`; every SLICE/CACHE/ERRCOUNT/RESULT line equal to the kit-p5 run (`run_c5.log`) apart from paths and the verdict sha256 (c5511302 vs 2049dfc9: the store path and C5H MANIFEST sha256 inside it). Run 1 (`run_c5_p6b-run1.log`) stopped at `hvb mode` on an environment fault of the driver (a symlinked cellroot, `CELLROOT`), not the kit |
| `legs/preflight_leg.sh` | f0819552 (was bc44e56b) | `legs/rehearsal/preflight_x/run_pfx-run5.log` (driver `run_pfx_p6b.sh`: run_pfx.sh with KITX = kit-p6b and case rehearse-sha naming hvb-rehearse-p6b.json) | `REHEARSAL I-2 kit-leg cases=55 fails=0 rc=0`, 39/39 preconditions, 7/7 MUT cases bind; every CASE and MUT line equal to run 4 |
| `legs/freeze_write.py`, `legs/freeze_check.py` | 4dc97626, 10fb9538 (unchanged) | `legs/rehearsal/freeze/rehearse_freeze-p6b.log` (driver `rehearse_freeze_p6b.sh`: the old KIT-TREE literal d9b02673 -> d87a6d8c) | `RESULT rehearse_freeze rc=0 cases=12 pass=12`; re-run although the blobs are unchanged, because FREEZE.json binds the kit tree |

KIT-LEGS.txt and RUNCELLS-LEGS.txt carry the new REHEARSED lines for corun_nr.py (run 5), g6_input_check.py (44b09298, run 2),
nlp5_lane_check.py (a2b37063, run 5) and freeze_check.py (rehearse_freeze-p6b.log); preflight_leg.sh's evidence is on its INSTRUMENTS.txt line.
- Unchanged blobs that read the KIT-TREE / export from INSTRUMENTS.txt (`holdout_check.py`, `qpdcore.py`, `runcells_qpd.sh`,
  `freeze_write.py`, `freeze_check.py`, `journal_read.py`, `mode_ea_check.py`; the closed legs' `l_build.sh`, `g1b_read.py`):
  their bytes do not change, and D-3 stage 2 item 2 ties a rehearsal to the committed blob, so their evidence stands. They
  pick up the new kit through the INSTRUMENTS.txt KIT line, which is what the INSTRUMENTS header makes part of their identity.
- Rehearsal drivers that name the old export (`rehearsal/preflight_x/run_pfx.sh`, `i25x/run_i25x.sh`, `i25x/check_subrun.py`,
  `i21x/run_i21x.sh`, `corun_nr/c5/run_c5.sh`, `freeze/rehearse_freeze.sh` (d9b02673 literal), `qpd-x-chain.sh`,
  `hvbx-rehearse-x.sh` (default, overridable by `HVB_ROOT`)) are evidence of past runs and are not edited; a re-run against
  the new kit uses a new driver or the override.

# DECLARATION-QPCS-legs-r3 -- successor to DECLARATION-QPCS-legs-r2 (QPC-S re-premised on m8; DRAFT for review, not frozen)

> Successor, by the QPC convention, to the frozen legs table (`.superpowers/qpcs-design-v3-delta-2026-11-26.md` section 7, legs
> L0-L7) and to `DECLARATION-QPCS-legs-r2.md` (qpcs-c3 deabef9f2 + addendum 55e4a00ac). The design premise change is
> `AMENDMENT-QPCS-M8.md` (this directory). Freezing this file is a settler act recorded on its status line. No leg row, rehearsal row
> or arm build used for evidence may be produced before the freeze commit.
>
> Premise tags: **[production]** = what m8 191b6d310 ships; **[offline]** = bench arms or stored rows; **[derived]** = from code
> reading, confirmed at first build. Every number in this file is [offline] unless tagged.

## r3-0 Why a successor, and what governs

- QPC shipped C1 alone (m8 191b6d310) [production]. B = ff371b35e carries C2, which did not ship.
- Governing clauses (settler ruling: they govern the partial ship as they govern "ships nothing"):
  - v3 delta section 7, Arms: "**B:** the landing base."
  - Ledger C624(1): "QPC-S is therefore COUPLED to QPC (C622 item 4): if QPC ships nothing, QPC-S rebases onto m8 with L1/L2 re-run
    there."
- r2 line 5 fixes arms "B = ff371b35e, X = 98e109d45, RD = 14d0d3e6e". Changing arms requires this successor.

## r3-1 Supersession disclosure

The following stay committed on qpcs-c3 as the record of what was seen. **They are NOT evidence for the QPC-S landing**, because they
were taken on a base carrying C2:
- L1/L2: 884ad4ffb (B/X/RD, four corpora + SENS-Q; 749 compared, 0 differences, 11 NOT-REACHED); 8331d9cd2 (B vs RDA, same).
- L2W: 7cbfe0f4c (B/X/RD), 37fc04c35 (B vs RDA).
- The informational RD-on SENS-Q partition (54 reads per algebra).
- L4 at 7121e69a4 (C640).

[offline] 39 of the 749 compared B cells carry `certificate_gate_refusals` > 0 (AMENDMENT-QPCS-M8 section 0). Nothing from those
runs is carried over, and no cell is exempted from re-measurement.

## r3-2 Arms

| arm | definition | pin |
|---|---|---|
| **B'** | m8 191b6d310dfec4f845e07cb070d0137d2a02dfa1, the landing base | this file |
| **X'** | B' + commit 1' (extraction without the data half; AMENDMENT section 1) | SHA recorded in `runner-r3/BINARIES.txt` before any X' row |
| **RDA'** | qpcs-m8 head after commit 4' (counters, reading, C640 snap amendment, exit data-half reading), option off | SHA recorded in `runner-r3/BINARIES.txt` before any RDA' row; must be a built, reviewed head (R2 review passed) |
| **RDA'-on** | RDA' with the lane override `qp.stationarity_witness_reading=true` (C624(2) route) | same binary as RDA' |

- **Build recipe:** that of B/X/RD/RDA (qpcs-c3 `docs/notes/data/2026-11-m8-qpcs/runner/build_rda.sh`: census_build.sh, Release,
  clang 22.1.8, no LTO, sequential MKL). Copied into `runner-r3/` in R3.
- **Harness:** hven-bench checkout `/home/ghecht/Projects/hven-bench-qpcs`, branch `qpcs-witness` 903675bc4, lane source ea4463c7a
  (unchanged; its harness neutrality proof is qpcs-c3 `compare/harness-neutrality-BOLD-vs-B.txt`). The 26th witness column arrives
  through dump_counters with no lane change [derived]. Confirmed by the rehearsal (r3-7 item 1).
- **Store:** a FRESH root `.scratch/legs-r3/store`, with arm directory names `B8`, `X8`, `RD8`, `RD8ON`. These must never be
  `B`/`X`/`RD`/`RDA`, so a B-era row cannot be read under an r3 name.
- **BINARIES.txt line per arm:** arm, SHA, lane binary sha256, lane src, install prefix, written before the arm's first row.
  Instrument: the r3 comparer's pin check (r3-4).

## r3-3 Legs, bars and instruments (every bar names its instrument; a bar whose instrument is not committed and rehearsed at freeze is a STOP for that leg)

| leg | what | bar | instrument (reader) |
|---|---|---|---|
| **L0** | ctest, Release and Debug, at RDA' and at B' | RDA' pass set = B' pass set (from m8) plus the new and re-homed tests of AMENDMENT section 5 and FX1-FX4; 0 failures; every test of AMENDMENT section 5 rows 1-12 present by name | `legs-r3/ctest_passset.py` reads both builds' `ctest --output-junit` XML and prints MISSING, NEW, FAILED; rc 0 iff no FAILED, no MISSING, and every name in its declared new-test list present |
| **L1** | X' against B': TRAIN-238, CAP-238-1, CAP-238-01, NLP-46 (member 0); SENS-Q both algebras | bitwise equal: status, every counter, objective (`%.17g`), x hash (fnv1a64, `HVEN_BENCH_XHASH_SIDE`); SENS-Q every common column incl. status, counters, objective_hex, x_fnv, readings | corpora: `legs-r3/qpcs_compare_r3.py` (r3-4); SENS-Q: `legs-r3/sensq_compare_r3.py` (qpcs-c3 `legs/sensq_compare.py` plus the pin check and the count check 134) |
| **L2** | RDA' against B', same corpora and SENS-Q | as L1; additionally every `witness_*` column of RDA' (26) is 0 on every row (option off) | same two comparers; the witness-zero check is in both |
| **L2W** | counter evidence on the NOT-REACHED cells of L1/L2 | r2-2 bar unchanged: bitwise-equal status, every counter, objective, x hash across B'/X'/RDA' on each cell ending with a counters row; a cell still `dnf_wall` on every arm at 1200 s is "neutrality unobserved", by name, counts toward no pass | cell list: `legs-r3/l2w_cells_r3.py` (r3-5); comparison: `qpcs_compare_r3.py` with corpus `L2W:<n>` where n is the derived count |
| **L3** | RDA'-on against B', same corpora; SENS-Q both algebras (grid `--witness`) | (a) every non-witness column identical to B' (as L2); (b) per row, partition identity sum of the 11 tier counters (column_local, exact, floor, component_only k4/k8/k16/kinf, rowless, refusals, size skips, numerical skips) + witness_contract_errors == witness_reads; (c) witness_contract_errors == 0 on every row; (d) witness_exit_data_half_refusals <= witness_reads - witness_contract_errors on every row. Its tier tables are the product QPD calibrates against | `legs-r3/qpcs_l3_reader.py` (identity (a) through the same comparison core as qpcs_compare_r3.py; (b)-(d) per row; writes `compare-r3/L3-tiers-<corpus>.csv`); SENS-Q: `sensq_compare_r3.py --witness` |
| **L4** | C++ replay (test-only `tests/qp/witness_replay/witness_replay.cpp`) on the 1,116 p7 dumps against the aligned offline reference | C640 terms, plus the exit reading: every ASSERTED field agrees on 1116/1116 in offline-strict, offline-production and strict-production. Asserted: pass/non-pass, every non-pass tier, sign/flip/data-half, `exit_data_half_refusal` (new), clean. Reported: exact/floor, snapped_rows, winning class, rounding_excused, magnitude_dependent. exact/floor differing outside the named dumps of C635/C639 = STOP | first `legs-r3/l4_identity.sh`: `git diff --quiet 7121e69a4 <RDA'> --` over the L4 inputs (src/qp/walk/stationarity_witness.cpp, include/hven/detail/qp/walk/stationarity_witness.h, include/hven/detail/qp/walk/walk_engine.h, include/hven/detail/qp/working_set.h, include/hven/detail/qp/qp_problem.h, tests/qp/witness_replay/). The exit reading changes stationarity_witness.{h,cpp}, so the identity check is expected to report CHANGED and **L4 is re-run (planned)** with `tests/qp/witness_replay/compare_l4.py` (as amended 1c4508361, gaining the exit field) against `witness_eval_aligned.py` (gaining the exit reading) |
| **L5** | wall-clock, serial `box-lane --exclusive`, sliced 60-90 min: SENS-Q, plus every NLP-46 cell with `witness_factorizations` > 0 in its L3 row; RDA'-on against RDA' | informational only; no bar; never compared with a co-run timing | `legs-r3/l5_cells_r3.py` derives the cell list from the L3 store (rc 2 if the L3 store is missing or short); `legs-r3/qpcs_l5_report.py` prints per-cell wall ratio with the provenance stamp |
| **L6** | mutations at RDA' (Release build) | every soundness mutant killed, incl. ME1-ME5 and the fold-drop mutants MF1-MF5 (AMENDMENT sections 3 and 5); killer parity against the declared table (each mutant killed by its named test); completeness mutants run and reported | `tests/qp/witness_mutations/run_mutations.py` (baseline-first, INVALID mutants reported, anchors validated by count); `tests/qp/witness_replay/run_l4_mutations.py` for the completeness mutants |
| **L7** | CI on the landing branch, macOS included | all four jobs green (linux-clang-release, macos-clang-release, linux-clang-coverage, windows-clang-release); any value not observed on real Mac hardware recorded as UNOBSERVED | `gh pr checks` / `gh run watch --interval 120` on the landing PR; the run id and per-job conclusion recorded in RESULTS |

## r3-4 The r3 comparer (`legs-r3/qpcs_compare_r3.py`)

It is `legs/qpcs_compare_r2.py` (qpcs-c3 8331d9cd2) with every r2 rule kept (A10, fail-closed edges, rc 2 on a missing or empty arm
store or a short count, solver_exceptions and void rows fail), plus:
- **Pin-sha check.** For every store file read, the `# hven.pin.sha:` header must equal the arm's SHA in `runner-r3/BINARIES.txt`,
  and `# lane.binary.sha256:` must equal the declared lane binary hash. A mismatch, a missing header or a missing BINARIES line
  gives rc 2.
- **Option-off witness check.** On an arm declared option off, any non-zero `witness_*` column gives rc 1. On an arm declared
  option on, the witness columns are excluded from identity and handed to the L3 reader.
- **Arm names.** It refuses arm names `B`, `X`, `RD`, `RDA` (rc 2).

## r3-5 L2W cells by rule, not by names

- **Rule:** L2W runs exactly the cells that are NOT-REACHED under r2-1 (A10: `dnf_wall` on every arm among B', X', RDA' and no
  counters row on any arm) in the r3 L1/L2 run, on all four corpora. No other cells are added and none is removed.
- **Instrument:** `legs-r3/l2w_cells_r3.py` reads the r3 L1/L2 store through the same A10 code as the comparer. It writes
  `compare-r3/L2W-cells.txt` and its count n, and is committed before L2W runs. If n = 0, L2W is vacuous and recorded as "no
  NOT-REACHED cells".
- **Terms:** unchanged from r2-2: `--budget-iters 2`, `--budget-wall-s 1200.0`, every other argument as `i19_run.plan_legs` builds it
  for the cell, one box-lane acquisition per (arm, label), co-run width 4, MKL_NUM_THREADS=1, counters only. Store
  `.scratch/legs-r3/store-l2w`, never merged into the L1/L2 store.
- **Expectation, not a bar:** [offline, from QPC-C1 rows on harness e806548, a different pin] YORKNET sqp-qn, which walled on B
  under C2's 22 refusals, is reached on m8, so n may be 10 rather than 11. The rule decides, not this expectation.

## r3-6 STOP rules (pre-registered; a STOP halts the round for diagnosis; nothing is patched to pass)

1. Any L1 or L2 difference after the solo re-run rule (r3-8): STOP.
2. Any non-witness L3 difference (L3 (a)): STOP.
3. Any partition-identity failure, any `witness_contract_errors` > 0, or any exit-identity failure (L3 (b)-(d)): STOP.
4. Any non-zero `witness_*` column on an option-off row (L2, L1 by construction): STOP.
5. An L4 asserted-field disagreement, or exact/floor differing outside the named dumps: STOP.
6. A surviving soundness mutant, or killer parity broken (L6): STOP.
7. Any comparer or reader rc != 0 that is not a declared DIFF outcome (pin mismatch, short count, missing store, exceptions,
   void rows): STOP. Harness exit 0 is never read alone (C617).
8. An engine-level fixture of AMENDMENT section 5 row 10 changing outcome at first build: STOP for diagnosis.

## r3-7 Rehearsal (R3; required before any leg row; rows health-only and discarded)

Pre-flight, at the start of R3:
- every corpus source, with decoded CUTEst libpb.so present for all problems of the four corpora (sha256 manifest equal to the
  hven-bench-ens provisioning);
- every arm built and its BINARIES line written;
- the lane accepting `qp.stationarity_witness_reading=true` on RDA' and refusing it nowhere (item 1: one health cell per arm,
  discarded);
- the grid built per arm.

Each instrument of r3-3 must fail closed on these deliberately bad inputs (evidence `legs-r3/rehearsal-r3.txt`, expected rc stated
per case, all must PASS):
1. A store whose `hven.pin.sha` is ff371b35e placed under `B8` -> rc 2 (pin check).
2. A store with a lane.binary.sha256 different from BINARIES.txt -> rc 2.
3. A store under the name `B` or `RDA` -> rc 2 (name refusal).
4. One planted counter difference (copy of a real row, one counter +1) -> rc 1.
5. One-arm `dnf_wall` (wall on one arm, reached on the others) -> rc 1, cell named as re-run-alone candidate.
6. A counters row on one side only -> rc 1.
7. Missing arm store; empty arm store -> rc 2 each.
8. A cell missing on one arm (count short) -> rc 2.
9. A non-zero `witness_*` column in an option-off row -> rc 1.
10. An L3 row breaking partition identity; one with contract_errors = 1; one with exit_data_half_refusals > reads -> rc 1 each
    (L3 reader).
11. A `solver_exceptions.csv` cell present -> non-zero rc.
12. A store where every row is an error row with no solve and the harness exited 0 -> non-zero rc (C617).
13. `l2w_cells_r3.py` on a store with a one-arm wall -> it lists no L2W cell for it and reports the DIFF (rc 1); on a missing arm
    -> rc 2.
14. `l5_cells_r3.py` on a missing or short L3 store -> rc 2.
15. `ctest_passset.py` with one planted FAILED and one MISSING name -> rc 1.
16. `l4_identity.sh` with one input byte changed -> reports CHANGED.
17. A positive control: each comparer on two identical copies of one real health store -> rc 0.

The rehearsal script, its synthetic inputs and its evidence are committed before the first leg row.

## r3-8 dnf_wall rule (unchanged from r2-1; restated)

- A wall-capped row (`dnf_wall`) has no counters row. A cell `dnf_wall` on every arm with no counters row on any arm is
  **NOT-REACHED**: status and outcome are compared, the cell is listed on its own NOT-REACHED line, and it is **never counted** toward
  any pass. Nothing is zero-filled.
- `dnf_wall` on one arm only (or on some arms and reached on others) is a **DIFF**. Per CLAUDE.md section 7 that cell is re-run ALONE
  under `~/.local/bin/box-lane --exclusive` before it is called a deviation. If the re-run reproduces it, it is a deviation (STOP 1);
  if not, both runs are recorded.

## r3-9 Protocol (CLAUDE.md section 7; C622 item 4)

- **Counter legs** (L1, L2, L2W, L3): one process per pinned PHYSICAL core in ONE box-lane (width <= 4), SMT siblings idle,
  MKL_NUM_THREADS=1, OMP_NUM_THREADS=1. Wall-clock informational and never quoted.
- **NLP-46 solo-tier cells and wall-dependent statuses:** `box-lane --exclusive`, in 60-90 minute resumable slices with build windows
  between.
- **L5:** serial and exclusive only.
- Every artifact carries the provenance stamp (toolchain, hardware, date, commit).
- **Order:** freeze this file -> R1 rebase (built state) -> R2 review -> arms built and pinned -> R3 rehearsal committed -> L0, L6, L4
  -> L1/L2 -> L2W (cells derived) -> L3 -> L5 -> RESULTS -> L7 at the landing PR.
- **Instruments in `legs-r3/`, `runner-r3/`** (this directory), committed in R3 before any row.

## r3-10 RESULTS

`RESULTS-QPCS-r3.md` in this directory, with:
- the provenance;
- per-corpus compared / differences / NOT-REACHED counts, with the NOT-REACHED and "neutrality unobserved" lists by name;
- the L3 tier tables and identity results;
- the L4 comparison;
- the L5 informational table;
- the L6 killer table;
- the L7 run id.

It states that the r3-1 evidence is superseded, and tags every number [offline] or [production].

## r3-11 Disclosures

- The 39-cell figure and the YORKNET expectation were read from B-era and QPC-era rows before this declaration. Neither is a bar.
- The exit data-half reading was adopted after the B-era rows were seen. It is non-enforcing, and its bars are identities, not
  outcome targets.
- The search constants of the reading are unchanged (C600, in-sample on p7, disclosed there).

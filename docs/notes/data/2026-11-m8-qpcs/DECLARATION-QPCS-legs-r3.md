# DECLARATION-QPCS-legs-r3 -- successor to DECLARATION-QPCS-legs-r2 (QPC-S re-premised on m8)

> **Superseded in part by r4 (base re-pin); see `DECLARATION-QPCS-legs-r4.md`.**

> Status: FROZEN 2026-11-30 at stage 1 (bars and instrument specs); stage-2 instruments per r3-3. Review chain: Codex session 01a22a8f..., REWORK x3, then settler verification. Successor, by the QPC convention, to the frozen legs table
> (`.superpowers/qpcs-design-v3-delta-2026-11-26.md` section 7, legs L0-L7) and to `DECLARATION-QPCS-legs-r2.md` (qpcs-c3 deabef9f2 +
> addendum 55e4a00ac). The design premise change is `AMENDMENT-QPCS-M8.md` (this directory). Freezing this file is a settler act
> recorded on its status line (stage 1, r3-3). No leg row, rehearsal row or arm build used for evidence may be produced before that
> freeze commit.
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

## r3-2 Arms, corpora, schemas

| arm (store name) | definition | pin |
|---|---|---|
| **B'** (`B8`) | m8 191b6d310dfec4f845e07cb070d0137d2a02dfa1, the landing base | this file |
| **X'** (`X8`) | B' + commit 1' (extraction without the data half; AMENDMENT section 1) | SHA in `runner-r3/BINARIES.txt` before any X' row |
| **RDA'** (`RD8`) | qpcs-m8 head after commit 4' (counters, reading, C640 snap amendment, exit data-half reading), option off | SHA in `runner-r3/BINARIES.txt` before any RDA' row; a built head that passed R2 review |
| **RDA'-on** (`RD8ON`) | RDA' with the lane override `qp.stationarity_witness_reading=true` (C624(2) route) | same binary as RDA' |

- **Store names.** Arm directories are exactly `B8`, `X8`, `RD8`, `RD8ON`. Every reader refuses `B`, `X`, `RD`, `RDA`, `RDON`, `BOLD`
  and any other name (rc 2), so a B-era row cannot be read under an r3 name.
- **Store roots (fresh).** `.scratch/legs-r3/store` (L1, L2, L3, SENS-Q under `sensq/`), `.scratch/legs-r3/store-l2w` (L2W, never
  merged into the L1/L2 store), `.scratch/legs-r3/store-l5` (L5). The runner `runner-r3/run_arm_r3.sh` refuses (rc 2) to write into an
  arm directory that exists and is non-empty. Every reader resolves the real path of each file it reads and refuses (rc 2) one
  outside the root it was given.
- **Build recipe:** that of B/X/RD/RDA (qpcs-c3 `docs/notes/data/2026-11-m8-qpcs/runner/build_rda.sh`: hven-bench-qpcs
  `scripts/census_build.sh`, Release, clang 22.1.8, no LTO, sequential MKL), as `runner-r3/build_r3.sh`. Its BINARIES line records
  what r3-4.1 checks.
- **Harness:** hven-bench checkout `/home/ghecht/Projects/hven-bench-qpcs`, branch `qpcs-witness`,
  harness.sha 903675bc42ed8122862d09c87977f7cb3cb085a3, lane source ea4463c7a (unchanged; its harness neutrality proof is qpcs-c3
  `compare/harness-neutrality-BOLD-vs-B.txt`). The 26th witness column arrives through dump_counters with no lane change [derived],
  confirmed by the R3 health cells (r3-8).
- **BINARIES.txt line per arm** (written by `build_r3.sh` before the arm's first row): arm, hven SHA, lane binary sha256, lane src,
  install prefix, grid binary sha256, `census_build.sh` blob sha, CMAKE_BUILD_TYPE, the compiler's `--version` first line, and every
  `-D` cache entry that `census_build.sh` passes, as `name=value` read back from the build's `CMakeCache.txt`.
- **Corpora and counts (frozen):** TRAIN-238 = 238 cells, CAP-238-1 = 238, CAP-238-01 = 238, NLP-46 = 46 (member 0); SENS-Q = 134
  rows (67 dumps x {refactorize, border}).
- **The 26 witness fields (frozen, exact; columns are `witness.<name>`):** witness_column_local_passes, witness_exact_passes,
  witness_floor_passes, witness_component_only_k4, witness_component_only_k8, witness_component_only_k16,
  witness_component_only_kinf, witness_rowless_refusals, witness_refusals, witness_size_skips, witness_numerical_skips,
  witness_sign_refusals, witness_bound_sign_flips, witness_data_half_refusals, witness_scale_floor_binds,
  witness_scale_relative_stationarity_refusals, witness_scale_relative_sign_refusals, witness_scale_relative_witnessed,
  witness_factorizations, witness_factorization_work, witness_reads, witness_rounding_excused_passes,
  witness_magnitude_dependent_passes, witness_clean_passes, witness_contract_errors, witness_exit_data_half_refusals.
  The 11 tier counters are the first 11 names.
- **Frozen positive controls (L3 non-vacuity):** SENS-Q rows `C10_STEENBRB_qp2.txt`, `C10_STEENBRB_qp3.txt`, `A0_YORKNET_qp3.txt`,
  each on refactorize and border (6 rows). [offline] At B-era RDON each was read once on both algebras (column_local, exact and refusal
  respectively); SENS-Q took no C2 refusal at B, so m8 is expected to reach the same exits. The bar is reads >= 1, not the tier.

## r3-3 The two-stage freeze (settler ruling; neither stage can be waived)

**Stage 1 -- the declaration freeze.** One settler commit sets this file's status line to FROZEN. It freezes:
- the arms' definitions and the rule that pins their SHAs; store names and roots; corpora and counts; the 26 witness names; the
  positive controls;
- every bar (r3-4), every STOP rule (r3-7), the immutable new-test list (r3-5), the fixture expectations by reference to AMENDMENT
  sections 1.3, 3.4-3.6 and 5;
- the SPEC of every instrument (r3-4.1-r3-4.12): its inputs, its outputs, its rc semantics and its fail-closed cases;
- the rehearsal case list (r3-8).

**Stage 2 -- each instrument committed and rehearsed against its spec before its leg starts.** For each leg, before its first row:
1. Every instrument the leg names in r3-4 is committed on `qpcs-m8` (under `legs-r3/` or `runner-r3/` in this directory; the
   instruments that live under `tests/` are committed in RDA').
2. Each one's rehearsal cases (r3-8) are run against that committed blob and all PASS with the stated rc. The evidence
   `legs-r3/rehearsal-<leg>.txt` is committed, headed by the instrument path, its git blob sha, the commit SHA and the provenance
   stamp.
3. `legs-r3/INSTRUMENTS.txt` gains one line per instrument: leg, path, git blob sha, rehearsal evidence path, and the SHA of the commit
   that holds 1 and 2.
4. The leg's first act is `legs-r3/preflight_leg.sh <leg>` (r3-4.12); its output is committed with the leg's evidence. rc != 0 means
   the leg is **STOPPED** and produces no row.

**After the leg's first row an instrument may not change.** Every instrument checks its own blob sha against `INSTRUMENTS.txt` on
every run (r3-4.1 R-SELF) and prints it on every output. Every store file a reader accepts must have `generated.utc` later than the
commit time of the leg's stage-2 commit (r3-4.1 R-PROV), so no row can predate its instrument. An instrument changed after its leg's
first row voids that leg's rows (STOP 15).

**Non-waiver.** No ruling under r3 can start a leg without stage 2, or let an instrument change after its leg's first row, or change a
stage-1 item. Stage 2 cannot amend a spec. An instrument that cannot be built to its spec, or a spec that turns out wrong, is a STOP for
that leg. The only route past either stage is a successor declaration (r4), frozen as this one is, and every leg it touches restarts
from its first row.

## r3-4 Legs, bars and instruments

| leg | what | bar | instrument(s) (stage 2 before the leg's first row) |
|---|---|---|---|
| **L0** | ctest, Release and Debug, at RDA' and at B'; the C2 static guard at 1', 2', 3', 4' and RDA' | per build type: names(RDA') == names(B') union NEW exactly, with NEW the r3-5 list and names(B') disjoint from NEW; FAILED empty on both; skipped(RDA') == skipped(B'), so no NEW test is skipped; `c2_static_guard.py` rc 0 on every commit | `legs-r3/ctest_passset.py` (r3-4.7); `legs-r3/c2_static_guard.py` (r3-4.6) |
| **L1** | X' against B': TRAIN-238, CAP-238-1, CAP-238-01, NLP-46 (member 0); SENS-Q both algebras | bitwise equal on every column of the declared column sets except the declared exclusions (r3-4.2): status, every counter, objective (`%.17g`), x hash (fnv1a64, `HVEN_BENCH_XHASH_SIDE`); SENS-Q status, counters, objective_hex, x_fnv, readings | corpora: `legs-r3/qpcs_compare_r3.py` (r3-4.2); SENS-Q: `legs-r3/sensq_compare_r3.py` (r3-4.3) |
| **L2** | RDA' against B', same corpora and SENS-Q | as L1; additionally all 26 `witness.*` columns of RDA' are 0 on every row (option off) | same two comparers |
| **L2W** | counter evidence on the NOT-REACHED cells of L1/L2 | r2-2 bar unchanged: bitwise-equal status, every counter, objective, x hash across B'/X'/RDA' on each cell ending with a counters row; a cell still `dnf_wall` on every arm at 1200 s is "neutrality unobserved", by name, counts toward no pass | cell list: `legs-r3/l2w_cells_r3.py` (r3-4.5); comparison: `qpcs_compare_r3.py` with corpus `L2W:<n>`, n the derived count |
| **L3** | RD8ON against B', same corpora; SENS-Q both algebras (grid `--witness 1`) | (a) every non-witness column identical to B' (as L2); (b) per row, sum of the 11 tier counters + witness_contract_errors == witness_reads; (c) witness_contract_errors == 0 on every row; (d) witness_exit_data_half_refusals <= witness_reads - witness_contract_errors on every row; (e) NON-VACUITY: witness_reads >= 1 on each of the 6 positive-control SENS-Q rows (r3-2), and the sum of witness_reads over each corpus > 0. Its tier tables are the product QPD calibrates against | `legs-r3/qpcs_l3_reader.py` (r3-4.4; (a) through the same comparison core as `qpcs_compare_r3.py`); SENS-Q: `sensq_compare_r3.py --witness` |
| **L4** | C++ replay (test-only `tests/qp/witness_replay/witness_replay.cpp`) on the 1,116 p7 dumps against the aligned offline reference | C640 terms, plus the exit reading: every ASSERTED field agrees on 1116/1116 in offline-strict, offline-production and strict-production. Asserted: pass/non-pass, every non-pass tier, sign/flip/data-half, `exit_data_half_refusal` (new), clean. Reported: exact/floor, snapped_rows, winning class, rounding_excused, magnitude_dependent. exact/floor differing outside the named dumps of C635/C639 = STOP | `legs-r3/l4_identity.sh` then `tests/qp/witness_replay/compare_l4.py` against `witness_eval_aligned.py` (r3-4.8). The exit reading changes stationarity_witness.{h,cpp}, so the identity check is expected to report CHANGED and **L4 is re-run (planned)** |
| **L5** | wall-clock, serial `box-lane --exclusive`, sliced 60-90 min: SENS-Q, plus every NLP-46 cell with `witness.witness_factorizations` > 0 in its L3 RD8ON row; RD8ON against RD8 | informational only; no bar; never compared with a co-run timing. NON-VACUITY: the derived NLP-46 cell list is non-empty | `legs-r3/l5_cells_r3.py`, `legs-r3/qpcs_l5_report.py` (r3-4.9) |
| **L6** | mutations at RDA' (Release build) | every soundness mutant killed, incl. ME1-ME5 and MF1-MF5 (AMENDMENT sections 3.5 and 5 row 8); killer parity: each of those mutants is killed by its named killer(s) among others; completeness mutants run and reported | `tests/qp/witness_mutations/run_mutations.py`; `tests/qp/witness_replay/run_l4_mutations.py` (r3-4.10) |
| **L7** | CI on the landing PR, macOS included | the four jobs linux-clang-release, macos-clang-release, linux-clang-coverage, windows-clang-release each present exactly once with conclusion `success` on the PR head SHA; no other job in the run concluded `failure`; any value not observed on real Mac hardware recorded as UNOBSERVED | `legs-r3/l7_check.py` (r3-4.11) on the committed `gh run view <id> --json headSha,jobs` output |

### r3-4.1 Rules every store reader applies (`qpcs_compare_r3.py`, `sensq_compare_r3.py`, `qpcs_l3_reader.py`, `l2w_cells_r3.py`, `l5_cells_r3.py`, `qpcs_l5_report.py`)

rc semantics, all readers: **0** PASS; **1** a bar failure or a declared DIFF (difference, one-arm wall, identity failure, void row,
exception cell); **2** input refused (fail-closed: pin, provenance, protocol header, name, root, schema, count, duplicate, malformed,
mode, self-check, all-error store); **3** non-vacuity failure (a declared non-empty set came out empty or a positive control read 0).
Every rc != 0 is a STOP (r3-7) unless it is the one-arm `dnf_wall` DIFF, which goes through the solo re-run rule (r3-9) first.

- **R-SELF.** The reader's own git blob sha must equal its `INSTRUMENTS.txt` line for the leg it is run for; else rc 2. It prints the
  blob sha and a provenance stamp (toolchain, host, UTC date, qpcs-m8 commit) as the first lines of its output.
- **R-NAMES / R-ROOT.** Arm names and store roots as r3-2; else rc 2.
- **R-PIN.** For every store file read: `# hven.pin.sha:` equals the arm's SHA in BINARIES.txt; `# lane.binary.sha256:` equals the
  arm's lane hash; `# harness.sha:` equals 903675bc42ed8122862d09c87977f7cb3cb085a3; `# hven.pin.compiler:` equals the compiler line
  in BINARIES.txt. For the arm's BINARIES line: CMAKE_BUILD_TYPE is `Release`; the compiler line contains `clang version 22.1.8`; the
  `census_build.sh` blob sha and every recorded `-D` entry are identical across B8, X8 and RD8. A missing header, a missing BINARIES
  line, a missing BINARIES field, or any mismatch: rc 2.
- **R-PROV.** Every store file carries non-empty `hven.pin.compiler`, `host.name`, `host.cpu`, `generated.utc`, `hven.pin.sha`;
  `generated.utc` is later than the commit time of the leg's stage-2 commit (from INSTRUMENTS.txt); `host.name` equals the reading
  host's name. Else rc 2.
- **R-PROTO (counter legs L1, L2, L2W, L3).** `# mkl.num_threads: 1`; `# run.corun.threads:` contains `MKL_NUM_THREADS=1` and
  `OMP_NUM_THREADS=1`; `# run.corun.width:` <= 4; every entry of `# run.corun.core_map:` names a distinct (package, core_id) pair on
  this host, read from `/sys/devices/system/cpu/cpu<N>/topology/{physical_package_id,core_id}`, and no two entries are SMT siblings.
  Else rc 2. (What this does and does not prove: r3-10.)
- **R-SCHEMA (exact; no intersection comparison anywhere).** For each file kind (`results.csv`, `counters-hven-sqp.csv`, the SENS-Q
  CSV): the header has no duplicate column; the column set of every B8 and X8 file equals `runner-r3/COLUMNS-<kind>.txt` exactly; the
  column set of every RD8 and RD8ON file equals that set union {`witness.<name>` for the 26 r3-2 names} exactly; the B8 set contains no
  `witness.` column. A missing column, an extra column, or a misnamed witness column: rc 2. `COLUMNS-<kind>.txt` is written at stage 2
  from the B8 health store of the R3 pre-flight (r3-8) and committed with the instrument.
- **R-EXCLUDE (exact).** Cross-arm byte equality covers every column of the declared set except exactly: `results.csv` {`wall_s`,
  `options_label`, `options_digest`}; `counters-hven-sqp.csv` {the 26 `witness.*` columns}; SENS-Q CSV {`grid_hven_pin_sha`,
  `grid_witness_mode`, the 26 `witness.*` columns}. Each excluded column is checked by its own rule (R-MODE, R-PIN, the witness rules);
  none is unchecked.
- **R-MODE (option binding, every row).** Corpora: for each results row, the cell's options dump `options/<problem>-hven-sqp.txt` in
  the same leaf directory must exist and, on B8 and X8, contain no `qp.stationarity_witness_reading` line; on RD8 contain exactly one
  line `qp.stationarity_witness_reading = false`; on RD8ON exactly one line `qp.stationarity_witness_reading = true`, with the row's
  `options_label` ending in `+qp.stationarity_witness_reading=true`. The row's `options_digest` must equal the (arm, label) digest in
  `runner-r3/OPTIONS-DIGESTS.txt` (written at stage 2 from the R3 health cells). SENS-Q: each row's `grid_witness_mode` must be
  `absent` on B8/X8, `0` on RD8, `1` on RD8ON, and `grid_hven_pin_sha` must equal the arm's SHA. Any off row under RD8ON, on row under
  RD8, or digest mismatch: rc 2.
- **R-COUNT.** Cell keys are unique per arm; the per-corpus cell count equals r3-2's; SENS-Q has exactly 134 rows with unique
  (file, algebra) keys; the key sets of all arms are equal. A malformed row (field count different from the header, a non-integer in a
  counter column, an empty status) is rc 2.
- **R-ERR (C617; harness exit 0 is never read alone).** Kept from r2: a void row (0 iterations and 0 f-evaluations) is rc 1; a
  non-empty `solver_exceptions.csv` is rc 1. Added: an `outcome` outside {optimal, infeasible, dnf_budget, dnf_wall, error} is rc 2;
  an `error` row with an empty or `null` status is rc 2; an arm whose rows in a corpus are 100% `outcome = error`, of any kind, with or
  without a solve, is rc 2. The per-arm, per-corpus count of `error` rows is printed.

### r3-4.2 `legs-r3/qpcs_compare_r3.py` (corpora; L1, L2, L2W, L3 (a))

`legs/qpcs_compare_r2.py` (qpcs-c3 8331d9cd2) with every r2 rule kept (A10 NOT-REACHED, the one-arm-wall DIFF, counters on one side
only, missing x hash, rc 2 on a missing or empty arm store or a short count), plus r3-4.1. Changes from r2, stated so that none is
silent: the r2 side-column comparison over `set(sa) & set(sb)` (r2 :92-102) is replaced by R-SCHEMA + R-EXCLUDE; options_label and
options_digest move from ALLOW to R-MODE. Option-off arms (B8, X8, RD8): any non-zero `witness.*` value is rc 1. RD8ON: the witness
columns go to the L3 reader. Inputs: hven-bench checkout, store root, x-hash dir, baseline arm, `corpus:count,...`, arms. Output: the
r2 per-corpus lines plus the R-ERR counts.

### r3-4.3 `legs-r3/sensq_compare_r3.py` (SENS-Q; L1, L2, L3) and its grid

- **Grid** (`legs-r3/grid/qp_dump_grid.cpp`, built per arm by `runner-r3/build_r3.sh`): qpcs-c3 `legs/grid/qp_dump_grid.cpp` plus two
  per-row columns: `grid_hven_pin_sha` (a compile definition set to the arm's SHA) and `grid_witness_mode` (`absent` when
  `QpOptions` has no `stationarity_witness_reading`, else the value read back from the options object passed to the engine, `0` or
  `1`). The runner `runner-r3/sensq_r3.sh` writes `<arm>.csv` and `<arm>.prov` (hven SHA, grid sha256, compiler line, host, UTC date,
  `MKL_NUM_THREADS`/`OMP_NUM_THREADS`).
- **Comparer.** Replaces qpcs-c3 `legs/sensq_compare.py`, whose column list is the intersection `[c for c in B[k] if c in A[k]]`
  (:21-38); no intersection is used. It applies R-SELF, R-NAMES, R-SCHEMA, R-EXCLUDE, R-MODE, R-COUNT (duplicate key rc 2, malformed
  row rc 2, 134 rows), and R-PIN/R-PROV against `<arm>.prov` and BINARIES.txt (missing `.prov`, missing field or mismatch rc 2).
  Option-off witness-zero (the L2 bar, SENS-Q half): on an option-off arm (RD8, the only option-off arm that carries `witness.*`
  columns; B8 and X8 carry none, R-SCHEMA), any non-zero `witness.*` value in any row is rc 1, printed with the rule token
  `WITNESS-OFF` and the (file, algebra) key, a STOP (r3-7); it is the same rule the corpora comparer applies (r3-4.2).
  A `CELL_FAIL` line in the run log is rc 1. `--witness` adds the L3 witness rules (identity (b)-(d), positive controls (e): a missing
  control row is rc 2, a control row with witness_reads 0 is rc 3).

### r3-4.4 `legs-r3/qpcs_l3_reader.py` (L3 corpora)

Inputs: as r3-4.2 with arms `B8 RD8ON`. Applies r3-4.1. (a) through the r3-4.2 comparison core. (b)-(d) per row on RD8ON (rc 1 on any
failure, naming cell and identity). (e) sum of `witness.witness_reads` per corpus > 0, else rc 3. Writes `compare-r3/L3-tiers-<corpus>.csv`
(the 26 fields summed per corpus).

### r3-4.5 `legs-r3/l2w_cells_r3.py` (L2W cell list)

Reads the r3 L1/L2 store through the r3-4.2 A10 code (and r3-4.1). Writes `compare-r3/L2W-cells.txt` and n. rc 1 if any cell is a
one-arm wall (it is a DIFF, never an L2W cell); rc 2 on a missing arm or short count. n = 0 is allowed and recorded as "no NOT-REACHED
cells" (L2W vacuous by rule, not by failure). For the L2W store, every results row must carry `budget_iters = 2` and
`budget_wall_s = 1200.0`; else rc 2.

### r3-4.6 `legs-r3/c2_static_guard.py` (L0; R1 on each commit)

Spec: AMENDMENT-QPCS-M8 section 1.2, rules G1-G6 and its fail-closed list. Inputs: repository path, `191b6d310`, the commit under
check, and the optional flag `--require-src-change`. Output: per rule PASS or the offending file:line. rc 0 iff G1-G6 pass; rc 1 on any
rule failure; rc 2 on the five fail-closed branches of AMENDMENT section 1.2 (non-canonical preprocessing, unbalanced preprocessing,
unreadable file, unresolvable commit, and, only with the flag, an empty changed-file list). The guard is a lexical screen, necessary
and not sufficient (AMENDMENT section 1.2, last paragraph); a rc 0 from it is not evidence that C2 is absent, and no leg treats it so.

### r3-4.7 `legs-r3/ctest_passset.py` (L0)

Inputs: the four `ctest --output-junit` XML files (B' and RDA', Release and Debug) and the r3-5 list (embedded verbatim in the
script; R-SELF pins it). Output per build type: MISSING (in B', not in RDA'), UNDECLARED (in RDA', not in B', not in r3-5), ABSENT
(in r3-5, not in RDA'), COLLIDING (in r3-5 and in B'), FAILED, SKIP-MISMATCH. rc 0 iff all six are empty for both build types; rc 1
otherwise; rc 2 on a missing or unparseable XML, a duplicate test name in one XML, or a testcase status other than
passed/failed/skipped.

### r3-4.8 `legs-r3/l4_identity.sh` and the L4 comparison

`l4_identity.sh`: `git diff --quiet 7121e69a4 <RDA'> --` over src/qp/walk/stationarity_witness.cpp,
include/hven/detail/qp/walk/stationarity_witness.h, include/hven/detail/qp/walk/walk_engine.h, include/hven/detail/qp/working_set.h,
include/hven/detail/qp/qp_problem.h, tests/qp/witness_replay/; prints IDENTICAL or CHANGED with the changed paths; rc 0 on IDENTICAL, rc 1 on CHANGED, rc 2 if either
commit does not resolve. `tests/qp/witness_replay/compare_l4.py` (as amended 1c4508361, gaining the exit field) against
`witness_eval_aligned.py` (gaining the exit reading): rc 0 iff every asserted field agrees on 1116/1116 in all three pairings and
exact/floor differs only on the named dumps; rc 1 otherwise; rc 2 on a dump count other than 1116 or a missing reading field.

### r3-4.9 `legs-r3/l5_cells_r3.py`, `legs-r3/qpcs_l5_report.py` (L5)

`l5_cells_r3.py`: applies r3-4.1 to the L3 store; derives the NLP-46 cells with `witness.witness_factorizations` > 0 on RD8ON; rc 2 if
the L3 store is missing or short; rc 3 if the list is empty. `qpcs_l5_report.py`: per-cell wall ratio RD8ON/RD8 with the provenance
stamp; it refuses (rc 2) a store whose `run.mode` header is not the serial value recorded at stage 2 in `runner-r3/L5-RUNMODE.txt` from
an exclusive health cell.

### r3-4.10 Mutation runners (L6)

`tests/qp/witness_mutations/run_mutations.py` (baseline-first, INVALID mutants reported, anchors validated by count) with the AMENDMENT
3.5 rows and MF1-MF5; rc 0 iff the baseline passes, no soundness mutant survives, no anchor is INVALID, and each ME/MF mutant is killed
by its named killer(s); rc 1 on a survivor or broken parity; rc 2 on a failing baseline or an INVALID anchor.
`tests/qp/witness_replay/run_l4_mutations.py` for the completeness mutants (reported, no bar).

### r3-4.11 `legs-r3/l7_check.py` (L7)

Inputs: the committed JSON of `gh run view <id> --json headSha,jobs` and the PR head SHA. rc 0 iff headSha equals the PR head SHA,
each of the four declared job names appears exactly once with conclusion `success`, and no other job concluded `failure`; rc 1 if a
declared job is missing, appears twice, or concluded anything other than `success` (failure, cancelled, skipped, timed_out, null), or
another job failed; rc 2 on a headSha mismatch or unparseable input. The run id and per-job conclusions go into RESULTS.

### r3-4.12 `legs-r3/preflight_leg.sh <leg>`

rc 0 iff every instrument r3-4 lists for `<leg>` has an `INSTRUMENTS.txt` line, the working-tree blob sha of each equals its line,
and each line's rehearsal evidence exists with every case PASS; rc 1 otherwise; rc 2 on an unknown leg or a missing INSTRUMENTS.txt.

## r3-5 L0: the immutable new-test list (ctest names; no wildcards; 69 names)

NEW is exactly the following set. An extra test at RDA' that is not in B' and not listed here fails L0 (UNDECLARED); a listed test
absent at RDA' fails it (ABSENT). The list changes only by a successor declaration.

- `tests/qp/test_terminal_certificate_gate.cpp` (7): Gate.HoldsOnAnExactPoint, Gate.BoundHalfRefusesFirstAndStopsTheSequence,
  Gate.SignHalfRefusesAWrongSignedRow, Gate.GrayRowDefersOrIsRecorded, Gate.DataHalfIsNotRead, Gate.ExtractedNeutral,
  Gate.SignPrecedesRowContract.
- same file (1): Witness.ScaffoldingIsNeutral.
- `tests/qp/test_stationarity_witness.cpp` (51): StationarityWitness.F1_ProbeW_NoPassTier, StationarityWitness.F2_ProbeZ_RowlessRefusal,
  StationarityWitness.F3_ReviewProbe_RowlessRefusal, StationarityWitness.F4_DecoupledSmallCRowlessRefusal,
  StationarityWitness.F5_InflationRecipeIsNotAPassTier, StationarityWitness.F6_StaleScaleIsARefusal,
  StationarityWitness.F7_NoiseRowMultiplierIsExactViaSnap, StationarityWitness.F8_ZeroObjectiveScaleFloorReadings,
  StationarityWitness.F9_LocalFloorBoundary, StationarityWitness.F10_ResidualAtFiveOtolIsColumnLocal,
  StationarityWitness.F11_BoundSignFlipAndSignRefusal, StationarityWitness.F12_SlackRowPricedOnlyByTheWitness,
  StationarityWitness.F13_OversizeComponentIsASizeSkip, StationarityWitness.F13b_ExplicitStoredZeroNeverJoins,
  StationarityWitness.F14_OverflowAndNaNAreNumericalSkips, StationarityWitness.SkipsFoldAsSkipsNeverPasses,
  StationarityWitness.F15_PowerOfTwoMetamorphic, StationarityWitness.F16_SmallObjectiveTiersAreIdentical,
  StationarityWitness.F17_TestedWeightsRecoverTheSmallColumn, StationarityWitness.F21_ProbeV6_EngineLevel,
  StationarityWitness.F1_ProbeW_EngineLevel, StationarityWitness.EngineLevel_DecoupledProbesReadRowless,
  StationarityWitness.F18_ReadingIsNeutral, StationarityWitness.OptionIsOffByDefault, StationarityWitness.F22_ThreadInvariant,
  StationarityWitness.F23_CheckRunsOverTheComponentNotTheFailingColumns,
  StationarityWitness.ShapeMismatchIsAContractErrorNotASkip,
  StationarityWitness.NonPositiveOrNonFiniteToleranceIsAContractError, StationarityWitness.FoldWritesExactlyOneTierPerReading,
  StationarityWitness.CleanExactPassAndAllowanceReadings, StationarityWitness.FS1_NoiseRowSnapsWhateverTheNoise,
  StationarityWitness.FS2_SmallNeededMultiplierIsNeverSnapped, StationarityWitness.FS3_JointNoiseRowsSnapTogether,
  StationarityWitness.FF_FlipCountsBeyondTheNoiseShare, StationarityWitness.FR_RefinementWinsInStageOne,
  StationarityWitness.FH_ZeroMagnitudeColumnHeldInStageOne, StationarityWitness.FN_NullWinsWhenTheRowIsVisible,
  StationarityWitness.FB_BoundaryCaseIsAPassEitherSubTier, StationarityWitness.FBd_ResidualInsideTheExactAllowanceIsExact,
  StationarityWitness.FT_RowOutsideUOnAPinnedColumnKeepsTheRowVisible,
  StationarityWitness.FHx_HessianTermOnADataFreeColumnKeepsTheRowVisible,
  StationarityWitness.FI_InequalityRowSnapAndOutsideInequalityRow, StationarityWitness.F3P_ThreePassEvictionChain,
  StationarityWitness.FS2W_StageTwoWinnerIsReadThroughTheSnap,
  StationarityWitness.FNS_UnsnappedFloorWinnerReadsTheStarNoiseShare,
  StationarityWitness.FF2_FlipNoiseShareOnAPinnedColumnWithPositiveScale,
  StationarityWitness.FX1_ColumnLocalExitRowPastTenFeasTolRefuses, StationarityWitness.FX2_ExactKktPointExitHolds,
  StationarityWitness.FX4_ContractErrorCountsNoExitRefusal,
  StationarityWitness.FX5_SearchedExactTierReadsTheExportedMultipliers, StationarityWitness.FX6_NonPassTierStillReadsTheExit.
- `tests/sqp/test_hs_battery.cpp` (1): HsBattery.WitnessReadingPartitionIdentityAndNeutrality.
- `tests/qp/seam/test_qp_witness_seams.cpp` (4): QpWitnessSeam.WitnessReadsAnchorTheExitSeamCounts,
  QpWitnessSeam.OptionOffTakesNoReading, QpWitnessSeam.C2Guard_DataHalfFailingPointCertifiesKOptimal,
  QpWitnessSeam.FX3_KnownC2RefusalIsReadAndCountedOnBothAlgebras.
- `tests/sqp/seam/test_sqp_witness_fold_seams.cpp` (5): SqpWitnessFold.MainSubproblemReadsAreFolded,
  SqpWitnessFold.SocResolveReadsAreFolded, SqpWitnessFold.CapRetryReadsAreFolded, SqpWitnessFold.ElasticRungReadsAreFolded,
  SqpWitnessFold.RestorationPhaseReadsAreFolded.

Provenance of the list: every `TEST(`/`TEST_F(` line added by `git diff ff371b35e 7121e69a4 -- tests` (qpcs-c3 + C640), minus
`Gate.DataHalfVerdictIsTheReturnedVerdict` (replaced, AMENDMENT section 5 row 4) and
`QpCertificateData.WitnessReadsAnchorTheGateSeamCounts` (re-homed, row 7), plus the AMENDMENT's new tests. None of the 69 names exists
at m8 191b6d310 (checked by grep of `tests/` before this draft).

## r3-6 L2W cells by rule, not by names

- **Rule:** L2W runs exactly the cells that are NOT-REACHED under r2-1 (A10: `dnf_wall` on every arm among B8, X8, RD8 and no
  counters row on any arm) in the r3 L1/L2 run, on all four corpora. No other cells are added and none is removed.
- **Instrument:** `legs-r3/l2w_cells_r3.py` (r3-4.5), under stage 2 before L2W's first row.
- **Terms:** unchanged from r2-2: `--budget-iters 2`, `--budget-wall-s 1200.0`, every other argument as `i19_run.plan_legs` builds it
  for the cell, one box-lane acquisition per (arm, label), co-run width 4, MKL_NUM_THREADS=1, counters only. Store
  `.scratch/legs-r3/store-l2w`.
- **Expectation, not a bar:** [offline, from QPC-C1 rows on harness e806548, a different pin] YORKNET sqp-qn, which walled on B
  under C2's 22 refusals, is reached on m8, so n may be 10 rather than 11. The rule decides, not this expectation.

## r3-7 STOP rules (pre-registered; a STOP halts the round for diagnosis; nothing is patched to pass)

1. Any L1 or L2 difference after the solo re-run rule (r3-9): STOP.
2. Any non-witness L3 difference (L3 (a)): STOP.
3. Any partition-identity failure, any `witness_contract_errors` > 0, or any exit-identity failure (L3 (b)-(d)): STOP.
4. Any non-zero `witness.*` column on an option-off row (L1, L2): STOP.
5. An L4 asserted-field disagreement, or exact/floor differing outside the named dumps: STOP.
6. A surviving soundness mutant, or killer parity broken (L6): STOP.
7. Any instrument rc != 0 other than a one-arm `dnf_wall` DIFF awaiting its solo re-run: STOP. Harness exit 0 is never read alone
   (C617; r3-4.1 R-ERR).
8. An engine-level fixture of AMENDMENT section 5 row 10 changing outcome at first build: STOP for diagnosis.
9. L0 rc != 0 (MISSING, UNDECLARED, ABSENT, COLLIDING, FAILED or SKIP-MISMATCH in either build type), including a failure at B': STOP.
10. `c2_static_guard.py` rc != 0 on any of 1', 2', 3', 4' or RDA': STOP.
11. Option-mode binding broken (r3-4.1 R-MODE): an off row under RD8ON, an on row under RD8, a witness key on B8/X8, or a digest
    mismatch: STOP.
12. Non-vacuity (rc 3): an L3 positive-control row with witness_reads 0 (or missing), a corpus whose RD8ON witness_reads sum is 0, or
    an empty L5 NLP-46 cell list: STOP.
13. L7: any of the four declared jobs missing, duplicated or not `success` on the PR head, or any other job failed: STOP. The PR does
    not merge on a STOP.
14. A leg whose instruments are not committed and rehearsed (stage 2; `preflight_leg.sh` rc != 0): that leg is STOPPED.
15. An instrument changed after its leg's first row: the leg's rows are void; STOP.
16. A [derived] fixture expectation of the AMENDMENT (FX1-FX6, the C2 guard fixture, section 1.3 and 3.4-3.6) contradicted at first
    build, on either algebra: STOP for diagnosis. No fixture is swapped and no expectation is edited.

## r3-8 Rehearsal (R3; stage 2; rows health-only and discarded)

Pre-flight, at the start of R3 (its rows are health rows, discarded, and never read by a leg):
- every corpus source, with decoded CUTEst libpb.so present for all problems of the four corpora (sha256 manifest equal to the
  hven-bench-ens provisioning);
- every arm built and its BINARIES line written by `build_r3.sh`;
- one health cell per arm and label, and one SENS-Q row per arm: the lane accepting `qp.stationarity_witness_reading=true` on RD8ON and
  refusing it nowhere; from these, `COLUMNS-<kind>.txt` (from B8) and `OPTIONS-DIGESTS.txt` are written and committed;
- one exclusive L5 health cell, from which `L5-RUNMODE.txt` is written;
- the grid built per arm.

Each case below applies to the instruments the applicability matrix (end of this section) marks, and only those: every cell of the
matrix is the expected rc and output token for that (case, instrument) pair, or `n/a` with a one-word reason. A case is not required
of an instrument whose cell is `n/a`. Synthetic inputs are derived from the health stores; evidence `legs-r3/rehearsal-<leg>.txt`;
all applicable cells must PASS before the leg's first row. Every refusal an instrument prints begins its line with the rule token
named in the matrix (`R-PIN`, `R-SCHEMA`, ...).

*Pins, names, roots, provenance (every store reader)*
1. `hven.pin.sha` of ff371b35e in a store under `B8` -> rc 2.
2. `lane.binary.sha256` different from BINARIES.txt -> rc 2.
3. A store under the name `B`, `RDA` or `RDON` -> rc 2.
4. A store file with its `# hven.pin.sha:` header line deleted -> rc 2.
5. BINARIES.txt with the arm's line deleted; with its CMAKE_BUILD_TYPE field set to `Debug` -> rc 2 each.
6. A store file with `generated.utc` before the leg's stage-2 commit; one with `host.cpu` deleted -> rc 2 each.
7. `mkl.num_threads: 2`; `run.corun.width: 5`; a core map naming two SMT siblings of one core -> rc 2 each.
8. A store file outside the given root (symlinked in) -> rc 2.

*Schemas and modes*
9. A counter column deleted from one B8 counters file; the same from every arm's file -> rc 2 each (the second against
   `COLUMNS-<kind>.txt`).
10. One `witness.*` column deleted from an RD8 file or an RD8ON file (25 present); one renamed (`witness.witness_exit_data_half_refusal`); one
    extra unknown column; a `witness.*` column present in a B8 file (the B8 set carries none) -> rc 2 each, token `R-SCHEMA`. This
    is the case that gives the L3 reader (B8 and RD8ON only) its rc 2 on a witness column: it never sees an option-off witness row.
11. An RD8ON cell whose options dump says `= false`; one whose label lacks the suffix; an RD8 cell whose dump says `= true`; a B8 cell
    whose dump contains the key; a row with an `options_digest` not in OPTIONS-DIGESTS.txt -> rc 2 each.
12. A SENS-Q row with `grid_witness_mode` 0 under RD8ON; one with a wrong `grid_hven_pin_sha`; a missing `<arm>.prov` -> rc 2 each.
13. SENS-Q: a duplicated (file, algebra) row; a row with one field missing; a non-integer counter; 133 rows -> rc 2 each.

*Comparisons*
14. One planted counter difference (copy of a real row, one counter +1) -> rc 1.
15. One-arm `dnf_wall` (wall on one arm, reached on the others) -> rc 1, cell named as re-run-alone candidate.
16. A counters row on one side only -> rc 1.
17. Missing arm store; empty arm store -> rc 2 each.
18. A cell missing on one arm (count short) -> rc 2.
19. A non-zero `witness.*` value in an option-off row (a corpora counters row, and a SENS-Q row of the RD8 arm) -> rc 1, token `WITNESS-OFF`.
20. A positive control: `qpcs_compare_r3.py`, `sensq_compare_r3.py` and `qpcs_l3_reader.py` each on two identical copies of one real
    health store -> rc 0; `l2w_cells_r3.py` (which derives cells across B8, X8 and RD8) on three identical copies of one real health
    store, one per arm, with no NOT-REACHED cell -> rc 0, n = 0 recorded.

*Errors (C617)*
21. A non-empty `solver_exceptions.csv` -> rc 1.
22. A store where every row is a void error row (no solve) and the harness exited 0 -> rc 1 (void) and rc 2 (100% error).
23. A store where every row is `outcome = error` WITH a solve (iterations > 0) and the harness exited 0 -> rc 2.
24. An `error` row with status `null`; a row with outcome `crashed` -> rc 2 each.

*L3 and L5*
25. An L3 row breaking partition identity; one with contract_errors = 1; one with exit_data_half_refusals > reads - contract_errors
    -> rc 1 each.
26. An RD8ON SENS-Q store with one positive-control row's witness_reads set to 0; one with a control row deleted; a corpus with every
    witness_reads 0 -> rc 3, rc 2, rc 3.
27. `l5_cells_r3.py` on a missing or short L3 store -> rc 2; on an L3 store with no NLP-46 cell having witness_factorizations > 0 ->
    rc 3. `qpcs_l5_report.py` on a store whose `run.mode` is `co-run` -> rc 2.

*L2W*
28. `l2w_cells_r3.py` on a store with a one-arm wall -> rc 1, no L2W cell listed for it; on a missing arm -> rc 2; an L2W store row with
    `budget_iters = 3` -> rc 2.

*L0*
29. `ctest_passset.py` with one planted FAILED and one MISSING name -> rc 1; with one UNDECLARED new name (`StationarityWitness.FX7_Extra`)
    -> rc 1; with one r3-5 name removed from RDA' (ABSENT) -> rc 1; with one r3-5 name skipped -> rc 1; with one r3-5 name present in
    B' (COLLIDING) -> rc 1; with the Debug XML of RDA' missing -> rc 2.
30. `c2_static_guard.py`, controls and rule mutants. Every mutant is a committed patch file
    `legs-r3/rehearsal/guard-mutants/<id>.patch`, applied to the named base SHA `191b6d310` in a throwaway worktree and committed
    there; the case records base SHA + patch blob sha + resulting scratch SHA -> rc. The throwaway worktree and branch may be deleted
    after the run; the patch is the durable input and the scratch SHA is only its record. Sub-cases:

    | id | base | patch effect | expected rc / rule |
    |---|---|---|---|
    | 30a | 191b6d310 | none (191b6d310 against itself, no `--require-src-change`; G2 passes because the type is absent) | 0 |
    | 30b | 191b6d310 | rename one local variable in `src/qp/walk/walk_engine.cpp` (benign) | 0 |
    | 30c | 191b6d310 | move m8's `status = QpStatus::kOptimal;` within its file (multiset unchanged) | 0 (G6 does not see moves) |
    | 30d | 191b6d310 | declare `enum class CertificateRefusal { kNone, kBound, kSign, kRowGrayDefer };` in `walk_engine.h` | 0 (G2 positive control) |
    | 30e | 191b6d310 | declare that enum with `kDataHalf` as a fifth enumerator | 1 (G1 and G2) |
    | 30f | 191b6d310 | declare that enum with a fifth enumerator `kExtra` (no `kDataHalf`) | 1 (G2 only) |
    | 30g | 191b6d310 | `++counters.certificate_gate_refusals;` in `walk_engine.cpp` production code | 1 (G3) |
    | 30h | 191b6d310 | the same line inside `#ifdef HVEN_TESTING` | 1 (G3, test view) |
    | 30i | 191b6d310 | a `certificate_data_half_holds(` call in `walk_engine.cpp` | 1 (G4) |
    | 30j | 191b6d310 | `status = QpStatus::kNumericalError;` in a new branch at the certified exit | 1 (G6) |
    | 30k | 191b6d310 | add `src/qp/walk/stationarity_witness.cpp` (absent at 191b6d310, so an added file with an empty baseline) containing a `QpStatus` token | 1 (G5, not rc 2) |

    Also the existing commit qpcs-c3 98e109d45 (carries `kDataHalf`) -> rc 1 (G1); it is a repository commit, not a scratch one, and the
    evidence records `git cat-file -e 98e109d45` succeeding.
36. `c2_static_guard.py`, fail-closed branch 1 (non-canonical preprocessing): patches `36a-if-defined.patch`
    (`#if defined(HVEN_TESTING)`), `36b-ifndef.patch` (`#ifndef HVEN_TESTING`), `36c-elif.patch` (an `#elif` after `#ifdef HVEN_TESTING`),
    each on base `191b6d310`, each in a changed file under `src/` -> rc 2 each.
37. fail-closed branch 2 (unbalanced preprocessing): `37a-unclosed.patch` (`#ifdef HVEN_TESTING` with no `#endif`),
    `37b-stray-endif.patch` (an `#endif` with no opener), base `191b6d310` -> rc 2 each.
38. fail-closed branch 3 (unreadable file): `38a-invalid-utf8.patch` (a `git diff --binary` patch adding `src/qp/walk/garbage.cpp` whose
    bytes are not valid UTF-8), base `191b6d310` -> rc 2.
39. fail-closed branch 4 (unresolvable commit): the committed argv files `guard-mutants/39a.argv` (commit under check `0000000`) and
    `39b.argv` (the base argument `0000000`) -> rc 2 each.
40. fail-closed branch 5 (empty changed-file list): `191b6d310` against itself with `--require-src-change` (no patch; argv file
    `40a.argv`), and `40b-docs-only.patch` (a patch touching only `docs/`) on base `191b6d310` with the flag -> rc 2 each.
41. added and deleted source files are expected absences, not fail-closed: `41a-benign-added-file.patch` (adds a benign
    `src/qp/walk/benign_added.cpp` with no status assignment, counter write or checked token) -> rc 0; `41b-benign-deleted-file.patch`
    (deletes a benign existing `src/` file carrying none of the checked tokens) -> rc 0; both on base `191b6d310`, with
    `--require-src-change`.

*L4, L6, L7, self-check*
31. `l4_identity.sh` with one input byte changed (committed patch `legs-r3/rehearsal/l4-mutants/31a-byte.patch` against base `7121e69a4`)
    -> reports CHANGED, rc 1; with an unresolvable commit (committed argv file `31b.argv`) -> rc 2.
32. `compare_l4.py` with one planted `exit_data_half_refusal` disagreement -> rc 1.
33. `run_mutations.py` with a rehearsal-only mutant whose anchor matches nothing -> INVALID, rc 2; with a parity table naming a killer
    that does not kill its mutant -> rc 1.
34. `l7_check.py` on a run JSON with one declared job `failure`; one declared job missing; one `cancelled`; an undeclared job `failure`;
    a headSha different from the PR head -> rc 1, rc 1, rc 1, rc 1, rc 2.
35. Every instrument run with its INSTRUMENTS.txt blob sha altered -> rc 2 (R-SELF). `preflight_leg.sh` with one instrument missing
    from INSTRUMENTS.txt -> rc 1.

**Durable inputs.** The rehearsal scripts, their synthetic inputs and their evidence are committed before the first row of the leg they
cover (stage 2), under `legs-r3/rehearsal/`: every git-based mutant (the guard mutants of cases 30 and 36-41 and the L4 mutant of case
31) as a `.patch` file applied to a named base SHA, every unresolvable-argument case as a committed argv file, and every store-,
XML- or JSON-derived input as the derived file itself (or its generator script together with the committed health-store file it
reads). Scratch worktrees and branches are not inputs and may be deleted; a case's record is base SHA + patch blob sha (or argv
file) -> expected rc, reproducible from the committed files alone.

### Applicability matrix (instrument by case)

Instruments: **A** `qpcs_compare_r3.py`; **B** `sensq_compare_r3.py`; **C** `qpcs_l3_reader.py`; **D** `l2w_cells_r3.py`;
**E** `c2_static_guard.py`; **F** `ctest_passset.py`; **G** `l4_identity.sh`; **H** `compare_l4.py`; **I** `l5_cells_r3.py`;
**J** `qpcs_l5_report.py`; **K** `run_mutations.py`; **L** `l7_check.py`; **M** `preflight_leg.sh`. (`run_l4_mutations.py` declares
no rc and no bar in r3-4.10 and is not an instrument of this matrix.) A cell is `rc/token`; `n/a-store` = the instrument reads no
run store; `n/a-input` = it does not read the artifact the case mutates.

| case | A | B | C | D | E | F | G | H | I | J | K | L | M |
|---|---|---|---|---|---|---|---|---|---|---|---|---|---|
| 1 | 2/R-PIN | 2/R-PIN | 2/R-PIN | 2/R-PIN | n/a-store | n/a-store | n/a-store | n/a-store | 2/R-PIN | n/a-input | n/a-store | n/a-store | n/a-store |
| 2 | 2/R-PIN | 2/R-PIN | 2/R-PIN | 2/R-PIN | n/a-store | n/a-store | n/a-store | n/a-store | 2/R-PIN | 2/R-PIN | n/a-store | n/a-store | n/a-store |
| 3 | 2/R-NAMES | 2/R-NAMES | 2/R-NAMES | 2/R-NAMES | n/a-store | n/a-store | n/a-store | n/a-store | 2/R-NAMES | 2/R-NAMES | n/a-store | n/a-store | n/a-store |
| 4 | 2/R-PIN | 2/R-PIN | 2/R-PIN | 2/R-PIN | n/a-store | n/a-store | n/a-store | n/a-store | 2/R-PIN | 2/R-PIN | n/a-store | n/a-store | n/a-store |
| 5 | 2/R-PIN | 2/R-PIN | 2/R-PIN | 2/R-PIN | n/a-store | n/a-store | n/a-store | n/a-store | 2/R-PIN | 2/R-PIN | n/a-store | n/a-store | n/a-store |
| 6 | 2/R-PROV | 2/R-PROV | 2/R-PROV | 2/R-PROV | n/a-store | n/a-store | n/a-store | n/a-store | 2/R-PROV | 2/R-PROV | n/a-store | n/a-store | n/a-store |
| 7 | 2/R-PROTO | n/a-input | 2/R-PROTO | 2/R-PROTO | n/a-store | n/a-store | n/a-store | n/a-store | 2/R-PROTO | n/a-input | n/a-store | n/a-store | n/a-store |
| 8 | 2/R-ROOT | 2/R-ROOT | 2/R-ROOT | 2/R-ROOT | n/a-store | n/a-store | n/a-store | n/a-store | 2/R-ROOT | 2/R-ROOT | n/a-store | n/a-store | n/a-store |
| 9 | 2/R-SCHEMA | n/a-input | 2/R-SCHEMA | 2/R-SCHEMA | n/a-store | n/a-store | n/a-store | n/a-store | 2/R-SCHEMA | n/a-input | n/a-store | n/a-store | n/a-store |
| 10 | 2/R-SCHEMA | 2/R-SCHEMA | 2/R-SCHEMA | 2/R-SCHEMA | n/a-store | n/a-store | n/a-store | n/a-store | n/a-input | n/a-input | n/a-store | n/a-store | n/a-store |
| 11 | 2/R-MODE | n/a-input | 2/R-MODE | 2/R-MODE | n/a-store | n/a-store | n/a-store | n/a-store | 2/R-MODE | 2/R-MODE | n/a-store | n/a-store | n/a-store |
| 12 | n/a-input | 2/R-MODE | n/a-input | n/a-input | n/a-store | n/a-store | n/a-store | n/a-store | n/a-input | n/a-input | n/a-store | n/a-store | n/a-store |
| 13 | n/a-input | 2/R-COUNT | n/a-input | n/a-input | n/a-store | n/a-store | n/a-store | n/a-store | n/a-input | n/a-input | n/a-store | n/a-store | n/a-store |
| 14 | 1/DIFF | 1/DIFF | 1/DIFF | n/a-input | n/a-store | n/a-store | n/a-store | n/a-store | n/a-input | n/a-input | n/a-store | n/a-store | n/a-store |
| 15 | 1/DIFF | n/a-input | 1/DIFF | 1/DIFF | n/a-store | n/a-store | n/a-store | n/a-store | n/a-input | n/a-input | n/a-store | n/a-store | n/a-store |
| 16 | 1/DIFF | n/a-input | 1/DIFF | n/a-input | n/a-store | n/a-store | n/a-store | n/a-store | n/a-input | n/a-input | n/a-store | n/a-store | n/a-store |
| 17 | 2/R-COUNT | 2/R-COUNT | 2/R-COUNT | 2/R-COUNT | n/a-store | n/a-store | n/a-store | n/a-store | n/a-input | n/a-input | n/a-store | n/a-store | n/a-store |
| 18 | 2/R-COUNT | n/a-input | 2/R-COUNT | 2/R-COUNT | n/a-store | n/a-store | n/a-store | n/a-store | n/a-input | n/a-input | n/a-store | n/a-store | n/a-store |
| 19 | 1/WITNESS-OFF | 1/WITNESS-OFF | n/a-input | n/a-input | n/a-store | n/a-store | n/a-store | n/a-store | n/a-input | n/a-input | n/a-store | n/a-store | n/a-store |
| 20 | 0/PASS | 0/PASS | 0/PASS | 0/PASS(3 arms, n=0) | n/a-store | n/a-store | n/a-store | n/a-store | n/a-input | n/a-input | n/a-store | n/a-store | n/a-store |
| 21 | 1/R-ERR | n/a-input | 1/R-ERR | 1/R-ERR | n/a-store | n/a-store | n/a-store | n/a-store | 1/R-ERR | 1/R-ERR | n/a-store | n/a-store | n/a-store |
| 22 | 1,2/R-ERR | n/a-input | 1,2/R-ERR | 1,2/R-ERR | n/a-store | n/a-store | n/a-store | n/a-store | 1,2/R-ERR | 1,2/R-ERR | n/a-store | n/a-store | n/a-store |
| 23 | 2/R-ERR | n/a-input | 2/R-ERR | 2/R-ERR | n/a-store | n/a-store | n/a-store | n/a-store | 2/R-ERR | 2/R-ERR | n/a-store | n/a-store | n/a-store |
| 24 | 2/R-ERR | n/a-input | 2/R-ERR | 2/R-ERR | n/a-store | n/a-store | n/a-store | n/a-store | 2/R-ERR | 2/R-ERR | n/a-store | n/a-store | n/a-store |
| 25 | n/a-input | 1/L3-ID | 1/L3-ID | n/a-input | n/a-store | n/a-store | n/a-store | n/a-store | n/a-input | n/a-input | n/a-store | n/a-store | n/a-store |
| 26 | n/a-input | 3,2/NONVAC,R-COUNT | 3/NONVAC | n/a-input | n/a-store | n/a-store | n/a-store | n/a-store | n/a-input | n/a-input | n/a-store | n/a-store | n/a-store |
| 27 | n/a-input | n/a-input | n/a-input | n/a-input | n/a-store | n/a-store | n/a-store | n/a-store | 2,3/R-COUNT,NONVAC | 2/RUNMODE | n/a-store | n/a-store | n/a-store |
| 28 | n/a-input | n/a-input | n/a-input | 1,2,2/DIFF,R-COUNT,BUDGET | n/a-store | n/a-store | n/a-store | n/a-store | n/a-input | n/a-input | n/a-store | n/a-store | n/a-store |
| 29 | n/a-input | n/a-input | n/a-input | n/a-input | n/a-input | 1,1,1,1,1,2/FAILED+MISSING,UNDECLARED,ABSENT,SKIP-MISMATCH,COLLIDING,XML | n/a-input | n/a-input | n/a-input | n/a-input | n/a-input | n/a-input | n/a-input |
| 30 | n/a-input | n/a-input | n/a-input | n/a-input | 0 on 30a-d; 1 on 30e-k (+98e109d45) / G-token per sub-case | n/a-input | n/a-input | n/a-input | n/a-input | n/a-input | n/a-input | n/a-input | n/a-input |
| 31 | n/a-input | n/a-input | n/a-input | n/a-input | n/a-input | n/a-input | 1,2/CHANGED,UNRESOLVED | n/a-input | n/a-input | n/a-input | n/a-input | n/a-input | n/a-input |
| 32 | n/a-input | n/a-input | n/a-input | n/a-input | n/a-input | n/a-input | n/a-input | 1/DISAGREE | n/a-input | n/a-input | n/a-input | n/a-input | n/a-input |
| 33 | n/a-input | n/a-input | n/a-input | n/a-input | n/a-input | n/a-input | n/a-input | n/a-input | n/a-input | n/a-input | 2,1/INVALID,PARITY | n/a-input | n/a-input |
| 34 | n/a-input | n/a-input | n/a-input | n/a-input | n/a-input | n/a-input | n/a-input | n/a-input | n/a-input | n/a-input | n/a-input | 1,1,1,1,2/JOB-FAIL,JOB-MISSING,JOB-CANCELLED,JOB-UNDECLARED,SHA | n/a-input |
| 35 | 2/R-SELF | 2/R-SELF | 2/R-SELF | 2/R-SELF | 2/R-SELF | 2/R-SELF | 2/R-SELF | 2/R-SELF | 2/R-SELF | 2/R-SELF | 2/R-SELF | 2/R-SELF | 2,1/R-SELF,INSTR-MISSING |
| 36 | n/a-input | n/a-input | n/a-input | n/a-input | 2/PP-FORM | n/a-input | n/a-input | n/a-input | n/a-input | n/a-input | n/a-input | n/a-input | n/a-input |
| 37 | n/a-input | n/a-input | n/a-input | n/a-input | 2/PP-UNBALANCED | n/a-input | n/a-input | n/a-input | n/a-input | n/a-input | n/a-input | n/a-input | n/a-input |
| 38 | n/a-input | n/a-input | n/a-input | n/a-input | 2/UNREADABLE | n/a-input | n/a-input | n/a-input | n/a-input | n/a-input | n/a-input | n/a-input | n/a-input |
| 39 | n/a-input | n/a-input | n/a-input | n/a-input | 2/BAD-COMMIT | n/a-input | n/a-input | n/a-input | n/a-input | n/a-input | n/a-input | n/a-input | n/a-input |
| 40 | n/a-input | n/a-input | n/a-input | n/a-input | 2/EMPTY-SET | n/a-input | n/a-input | n/a-input | n/a-input | n/a-input | n/a-input | n/a-input | n/a-input |
| 41 | n/a-input | n/a-input | n/a-input | n/a-input | 0/PASS | n/a-input | n/a-input | n/a-input | n/a-input | n/a-input | n/a-input | n/a-input | n/a-input |

Option-off witness-zero audit of the other comparers: `qpcs_compare_r3.py` (r3-4.2) and `sensq_compare_r3.py` (r3-4.3) carry the rule;
`qpcs_l3_reader.py` has no valid input on which to apply it (it accepts only B8, which may carry no `witness.*` column, and RD8ON, which is
option-on; a B8 row carrying a witness column is rc 2 R-SCHEMA, cases 9 and 10); `l2w_cells_r3.py`
only derives a cell list and asserts no witness bar (the zero bar for those stores is `qpcs_compare_r3.py`'s); `l5_cells_r3.py` and
`qpcs_l5_report.py` serve an informational leg with no witness bar. No further gap found, so no other cell changes.

Coverage, by construction: every case row has at least one non-`n/a` cell; every instrument column has at least one fail-closed (rc 2)
cell (A-D, I, J by cases 1-13 and 17-18; E by 36-40; F by 29; G by 31; H, K, L, M by 35, with K also by 33 and L also by 34).

## r3-9 dnf_wall rule (unchanged from r2-1; restated)

- A wall-capped row (`dnf_wall`) has no counters row. A cell `dnf_wall` on every arm with no counters row on any arm is
  **NOT-REACHED**: status and outcome are compared, the cell is listed on its own NOT-REACHED line, and it is **never counted** toward
  any pass. Nothing is zero-filled.
- `dnf_wall` on one arm only (or on some arms and reached on others) is a **DIFF**. Per CLAUDE.md section 7 that cell is re-run ALONE
  under `~/.local/bin/box-lane --exclusive` before it is called a deviation. If the re-run reproduces it, it is a deviation (STOP 1);
  if not, both runs are recorded.

## r3-10 Protocol (CLAUDE.md section 7; C622 item 4), and how each condition is checked

Every bar in r3-4 names an instrument. The protocol conditions below do not all have one; each is marked **INSTRUMENT-CHECKED** (and
by what) or **PROCESS-ATTESTED** (true because the runner or the agent did it, checked by review of the committed logs, not by a
reader). No condition is claimed to be instrument-checked unless it is listed so here.

| condition | status | checker or attestation |
|---|---|---|
| Build recipe (census_build.sh, Release, clang 22.1.8, no LTO, sequential MKL) | INSTRUMENT-CHECKED against the build record; the record itself PROCESS-ATTESTED | R-PIN reads BINARIES.txt fields (CMAKE_BUILD_TYPE, compiler line, census_build.sh blob sha, the `-D` entries identical across B8/X8/RD8) and ties every row to the lane binary hash. That the fields were read from the real `CMakeCache.txt` is attested by `build_r3.sh`'s committed log |
| Counter legs: one process per pinned PHYSICAL core, width <= 4, SMT siblings idle | header INSTRUMENT-CHECKED; the pinning itself HARNESS-ATTESTED | R-PROTO checks the harness's `run.corun.*` headers against this host's sysfs topology. That the children actually ran under those affinities is the harness's own record, not re-observed |
| MKL_NUM_THREADS=1, OMP_NUM_THREADS=1 | INSTRUMENT-CHECKED (headers) | R-PROTO (`mkl.num_threads`, `run.corun.threads`); SENS-Q via `<arm>.prov` |
| NLP-46 solo-tier cells and wall-dependent statuses under `box-lane --exclusive`, 60-90 min slices | PROCESS-ATTESTED | the runner log and box-lane hold lines committed with the leg |
| L5 serial and exclusive only | header INSTRUMENT-CHECKED; exclusivity PROCESS-ATTESTED | `qpcs_l5_report.py` refuses a store whose `run.mode` is not the stage-2 serial value; that nothing else ran on the box is box-lane's hold, attested by its log |
| Fresh store root | INSTRUMENT-CHECKED | `run_arm_r3.sh` refuses a non-empty arm directory; R-ROOT, R-NAMES; R-PROV `generated.utc` after the stage-2 commit |
| Provenance stamp (toolchain, hardware, date, commit) on every artifact | INSTRUMENT-CHECKED for store files and instrument outputs; PROCESS-ATTESTED for RESULTS | R-PROV (store files); R-SELF (each instrument prints its stamp); RESULTS-QPCS-r3.md's own stamp is checked at review |
| L2W budget terms | INSTRUMENT-CHECKED | r3-4.5 (`budget_iters`, `budget_wall_s` per row) |
| One box-lane acquisition per (arm, label) | PROCESS-ATTESTED | runner log |
| Debug and Release builds for L0 from the same SHAs | INSTRUMENT-CHECKED in part | `ctest_passset.py` reads four XMLs; the SHA each was built from is recorded in the L0 log (PROCESS-ATTESTED) |

**Order:** freeze this file (stage 1) -> R1 rebase (built state; `c2_static_guard.py` on each commit) -> R2 review -> arms built and
pinned -> R3 pre-flight and, per leg, stage 2 (instrument committed, rehearsed, INSTRUMENTS.txt line) -> L0, L6, L4 -> L1/L2 -> L2W
(cells derived) -> L3 -> L5 -> RESULTS -> L7 at the landing PR. Each leg begins with `preflight_leg.sh`.

## r3-11 RESULTS

`RESULTS-QPCS-r3.md` in this directory, with:
- the provenance;
- per-corpus compared / differences / NOT-REACHED counts, with the NOT-REACHED and "neutrality unobserved" lists by name;
- the L3 tier tables, identity results and the non-vacuity values (positive-control reads; per-corpus read sums);
- the L4 comparison;
- the L5 informational table;
- the L6 killer table;
- the L7 run id and per-job conclusions;
- the INSTRUMENTS.txt blob shas the cited outputs were produced by.

It states that the r3-1 evidence is superseded, and tags every number [offline] or [production]. The exit data-half count is reported
as what it is: m8 kOptimal exits whose exported point fails the old C2 predicate, on the m8 trajectory (AMENDMENT section 2); it is not
compared with any B-era figure.

## r3-12 Disclosures

- The 39-cell figure, the YORKNET expectation and the positive-control rows were read from B-era and QPC-era rows before this
  declaration. None is a bar except the controls' reads >= 1, which is a non-vacuity floor, not an outcome target.
- The exit data-half reading was adopted after the B-era rows were seen. It is non-enforcing, and its bars are identities, not
  outcome targets.
- The search constants of the reading are unchanged (C600, in-sample on p7, disclosed there).
- The fixture tiers of FX3, FX5 and FX6 are [derived] by hand from the qpcs-c3 reading; first build confirms them or STOPs (STOP 16).

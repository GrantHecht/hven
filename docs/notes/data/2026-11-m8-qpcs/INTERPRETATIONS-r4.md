# INTERPRETATIONS-r4 -- the settler's readings of the frozen spec (DECLARATION-QPCS-legs-r3, as amended by r4)

> These are READINGS of the frozen text, recorded at stage 2 so that every instrument and every reviewer reads the spec the same way.
> They are NOT bar changes: no bar, STOP rule, arm definition, corpus count or instrument spec in r3/r4 is altered by this file, and
> a reading that turned out to contradict the frozen text would be a STOP, not an amendment.

1. **R-PROTO.** Serial-mode files (the exclusive tier) need `mkl.num_threads: 1` and no co-run lines; any other `run.mode` is rc 2.
2. **Witness union.** The witness union applies to the counters and SENS-Q kinds only; `results.csv` carries no `witness.*`.
3. **Case 22.** Some void error rows give rc 1; all rows void gives rc 2 (the C617 class).
4. **Case 12.** A missing `<arm>.prov` prints under token R-MODE.
5. **SENS-Q positive controls.** The six SENS-Q positive controls are checked in `sensq_compare_r3.py --witness`, per the spec; the L3 reader checks the per-corpus read sum.
6. **R-COUNT scope.** The counts for TRAIN-238, CAP-238-1, CAP-238-01, NLP-46 and `L2W:<n>` are hard-enforced.
7. **Integer columns.** In corpora counters files only `witness.*` must be integers; other mismatches surface as DIFF. For SENS-Q the integer columns are as `r3core` documents.
8. **L5 report.** The L5 report reads NLP-46 `wall_s` only; the SENS-Q CSV has no wall column.
9. **`--l2w-store`.** `l2w_cells_r3.py` gains `--l2w-store` for the budget and cell-set checks (case 28c).
10. **R-PROV stage-2 time.** The R-PROV stage-2 time is the latest commit time among the leg's INSTRUMENTS lines.
11. **Evidence line format.** `CASE ... verdict=PASS|FAIL`.
12. **G3 "writes".** G3 "writes" excludes member declarations.
13. **`certificate_gate_refusals` is RESERVED.** Nothing writes it, including the seam.
14. **DISCLOSURE (L4 exit data-half).** L4's exit data-half field is 0 on all 1116 p7 dumps, so L4 agreement on that field is vacuous. The field's correctness is covered non-vacuously by L0 (FX3, FX5 and FX6 assert an exit refusal of true). RESULTS must state this.
15. **`run_l4_mutations.py`.** It declares no rc and no bar (r3-4.10). It is not a preflight instrument for L6, and `preflight_leg.sh` no longer lists it in L6's instrument set (amended before any leg row; the script's blob, every INSTRUMENTS line for it, and its rehearsal evidence were regenerated).
16. **D-entry rule (BINARIES.txt `D:` entries).** `D:` records every -D entry of the hven build and the lane build (prefixed `hven.` / `lane.`), EXCEPT a closed list of path/identity entries: CMAKE_INSTALL_PREFIX, CMAKE_PREFIX_PATH, HVEN_I19_ARM_SHA, HVEN_I19_ARM_PREFIX. Each excluded entry must equal the arm's own recorded `prefix=` or `hven_sha` value; `build_r3.sh` (through `binaries_line_r3.py`) asserts this at build time and fails closed (non-zero exit, no BINARIES line written) on any mismatch, and refuses any -D entry outside the closed list that differs between arms. These path/identity entries do not change compiled code beyond the arm identity the lane hash already captures. Rehearsed with a planted mismatching prefix and a planted extra arm-specific -D (`runner-r3/rehearsal-build_r3.txt`); both fail.
17. **Options-digest key.** R-MODE's expected options digest is keyed by (arm, label, set_version), not (arm, label). The options dump legitimately includes set-level terms (for example `common.max_factorizations`), so the frozen (arm, label) key cannot describe valid rows (observed on the R3 health cells: the same label has different digests under the hs and sd sets). The finer key is strictly stronger: every row is still bound to exactly one expected digest, and no bar is loosened. No leg row exists, and stage-2 instruments may change until their leg's first row; `make_columns_r3.py`, `r3core.py` and the rehearsal driver were changed accordingly and re-rehearsed. `OPTIONS-DIGESTS.txt` lines are `<arm> <label> <set_version> <digest>`.
18. **Canonical test identity in `ctest_passset.py` (instrument defect, found at the first L0 read).** The first L0 read (chain stopped at reader `ctest_passset.py`, rc 1) reported 176 MISSING lines per build type, all value-parametrized gtest names whose printed parameter is gtest's raw byte dump (`<N>-byte object <hex ...>`, alone or inside a tuple). The dump contains memory addresses, which differ between the B' and RDA' builds, so raw names cannot match across builds. This was an INSTRUMENT DEFECT in name identity, not a test result: both builds had 0 failed tests (Release B' 4263 tests, RDA' 4332). It was found before any L0 verdict was recorded, and the instrument was fixed before L0's first row: the superseded L0 outputs (including the junit XMLs) were moved, not deleted, to `.scratch/legs-r3/superseded/L0-run1/`, and L0 is re-run fresh. The reader now compares a canonical identity: each dump is reduced to `<N>-byte object <*>` (N kept), and per canonical name the two builds must agree on the instance COUNT (a multiset), with failed instances and skipped counts read per canonical name under the unchanged FAILED and SKIP-MISMATCH rules. Names with no dump keep exact string identity. None of the 69 declared NEW names carries a dump (checked), so they still match exactly. A raw duplicate name within one XML remains rc 2. Tightness is unchanged: identity is exact for every name without a dump, and count-exact plus status-exact for dumped names. Rehearsed by R18a (dump bytes respelled, PASS), R18b (count 4 vs 3, MISSING), R18b2 (count 4 vs 5, UNDECLARED), R18c (a dumped instance failed, FAILED), R18d (a dumped instance skipped in RDA' only, SKIP-MISMATCH); the ctest_passset blob and the L0 evidence commit in `INSTRUMENTS.txt` were refreshed (the c2_static_guard line's evidence commit too, since both share `rehearsal-L0.txt`, regenerated whole).

19. **OPTIONS-DIGESTS completeness for declared pin aliases (wiring correction, class (a); found at the first L1 corpora read).** The first L1 corpora read (chain stopped at reader `qpcs_compare_r3.py`, rc 2) refused every block of B8 and X8 with R-MODE "no OPTIONS-DIGESTS entry for (arm, label, h1-bootstrap)". Cause: `OPTIONS-DIGESTS.txt` (commit 423274bc0) is produced by `make_columns_r3.py` from the health store, and `health_r3.py` sampled only the first problem per harness set-id. HS071 carries set_version `h1-bootstrap`, a declared pin alias of `hs-27 v2` (`hven-bench-qpcs/tu/tu2_spec.json` `set_pin_alias` {"h1-bootstrap": "hs-27"}; `i19_run.py` `budget_facts_by_version`: `out["h1-bootstrap"] = out["hs-27 v2"]`), so the health sample never saw that set_version and the table lacked its keys. The ERRCOUNT rows in the same output are solver-reported statuses (stalled/numerical_error), i.e. results and not harness errors; no action. Fix: 24 entries were appended to `OPTIONS-DIGESTS.txt` (4 arms x 6 labels; 80 lines in all), each copying the digest of the same (arm, label) under `hs-27 v2` (source = health table plus the declared alias only). As a separate check, not the source, all 18 measured `h1-bootstrap` rows in `.scratch/legs-r3/store` (B8, X8, RD8 x 6 labels, one HS071 row each) carry exactly the digest of their added entry, and every other row in the store matches its table entry (0 disagreements). The 6 RD8ON entries have no measured rows yet (L3 not run) and are justified by the alias alone; the L3 reader will check them. No frozen instrument was modified (every INSTRUMENTS blob verified unchanged before and after). The L1 rows are not voided or remeasured; only the reader step (`reader:corpora`) reruns, after removing `gate-r3/chain-r3.STOPPED`, with the superseded refusal output kept beside the new one as `gate-r3/L1/corpora-run1.txt` and `corpora-run1.rc`. Rehearsal gap: no rehearsal case had a real set-id mixing two set_versions with health sampling only the first problem; registered as a kit rider (the health sampler must enumerate every distinct (arm, label, set_version) of the planned cells, and the digest table must be completeness-checked against the cell plan before the first leg).

Added entries (arm label, each with set_version `h1-bootstrap`): for each of B8, X8, RD8: `default`, `default+caller_step_limit=0.1`, `default+caller_step_limit=1`, `sqp-qn`, `sqp-qn+caller_step_limit=0.1`, `sqp-qn+caller_step_limit=1`; for RD8ON: the same six labels each with the suffix `+qp.stationarity_witness_reading=true` (`default+...`, `default+caller_step_limit=0.1+...`, `default+caller_step_limit=1+...`, `sqp-qn+...`, `sqp-qn+caller_step_limit=0.1+...`, `sqp-qn+caller_step_limit=1+...`).

20. **L5 deferral, and its lifting (owner ruling 2026-12-03; recorded after RESULTS-QPCS-r3 section 5 item 1 asked for it).** *What was
recorded.* The r3 chain (`runner-r3/chain_r3.sh`, introduced by commit 7e315db91) ran L0 L1 L2 L2W L3 L4 L6 and not L5. Its header gives
the reason: "settler ruling: QPC-S is a tier-1, default-off, measurement-only round; L5 is DEFERRED and is not run here, and L7 is the
landing PR's CI, not a box leg"; the commit message says "L5 deferred by settler ruling". Until this reading, no frozen document and no
reading recorded it. L5 is "informational only; no bar" (r3-4), so the deferral changes no verdict of RESULTS-QPCS-r3. Stage 2 for L5
was already complete (INSTRUMENTS lines for `l5_cells_r3.py`, `qpcs_l5_report.py`, `r3core.py` and `preflight_leg.sh` at leg L5;
`legs-r3/rehearsal-L5.txt`; `runner-r3/L5-RUNMODE.txt` = `serial`), and none of those files is changed by this reading.
*Consequence while deferred.* The wall cost of the landing is unmeasured. That covers the per-solve cost of the default-off code every
production solve would carry (AMENDMENT section 2: `accumulate_witness_counters` adds 26 zeros per fold at the five SQP fold sites with
the option off, a cost it assigns to "the L5 wall ratio (informational)"), and the option-on cost of the reading. L1/L2 prove counter,
status, objective and x-hash identity. They prove nothing about wall time.
*The ruling.* L5 runs **before the landing PR**, exactly as r3-4 and r3-4.9 declare it: serial `box-lane --exclusive`, sliced 60-90 min
with the box released between slices, SENS-Q plus every NLP-46 cell with `witness.witness_factorizations` > 0 in its L3 RD8ON row,
RD8ON against RD8. It stays informational, with no bar, and is reported in the form `qpcs_l5_report.py` defines. The reason is the
project rule (CLAUDE.md section 5): runtime neutrality is proven, not presumed, before code enters the build.
*What L5 as declared can and cannot show (stated so that nothing broader is claimed).* RD8 and RD8ON are one binary (r3-2). Both
execute the scaffolding's folds. RD8ON adds the reading and the folding of its non-zero values. So the RD8ON/RD8 ratio prices the
**option-on reading**. It does **not** isolate the default-off scaffolding's cost against m8, which would be RD8 against B8, a pair L5
does not declare and `qpcs_l5_report.py` refuses (R-NAMES: it takes exactly RD8 RD8ON). The declaration does not settle that
measurement. It is put to the owner as a ruling item. It is not added to L5 here, because that would change a declared leg, which
r3-3's non-waiver reserves to a successor. The L5 report also reads no SENS-Q wall (reading 8: the SENS-Q CSV has no wall column), so
L5 taking the SENS-Q rows yields no SENS-Q wall figure.

21. **L5b, an added informational leg: the default-off code's wall cost against m8 (settler ruling C755 item 2, 2026-12-03; recorded
before any L5b row).** *Why.* Reading 20 states that L5 prices only the option-on reading (RD8ON against RD8, one binary) and that the
default-off code's wall cost against m8 (RD8 against B8) is unmeasured. CLAUDE.md section 5: runtime neutrality is proven, not presumed.
The settler ruled that this pair is measured as an added leg. L5b is **not** a leg of r3/r4 and does not alter L5 or any declared leg,
bar, STOP rule or instrument: it is informational, carries **no bar**, and no aggregate claim is made from it. Its one hard condition
(below) can only stop the round; it can never pass anything. Every L5b number is [offline].
*Arms.* B8 = the round's pinned m8 build (f02e11035; `runner-r3/BINARIES.txt` line `B8`, lane sha256 6c4163c4..; the lane binary on disk
re-hashed equal to the pin before the leg, its source tree clean at f02e11035, flags the recorded `D:` entries; no new arm is built) and
RD8 = 5466e5367 with `qp.stationarity_witness_reading` off (the default; BINARIES line `RD8`, lane sha256 baebd1f3..).
*Cells.* The same 28 NLP-46 cells as L5: `gate-r3/L5/L5-cells.txt` (committed at 5e8e96634, sha256 f0e1beef8cd755cf..., n=28). No
SENS-Q rows (L5b reads no SENS-Q wall, as reading 8).
*Protocol.* Serial. Each arm is one slice, run as `~/.local/bin/box-lane --exclusive -- setsid -w bash runner-r3/l5b_r3.sh <arm> ...`;
inside the hold the harness's own planner and legs (`i19_run.py`, exclusive tier, one leg per base label, `run.mode: serial`,
MKL_NUM_THREADS=1 OMP_NUM_THREADS=1) run with **no nested box-lane**. Slice 1 = B8, slice 2 = RD8. A slice is bounded at 90 min
(the runner stops the slice at 5400 s); a slice that does not complete is resumed by removing that arm's incomplete store directory
and re-running the slice fresh, and the incompletion is reported. Store root `store-l5b` (re-runs: `store-l5b-rerun`), fresh.
*Reader.* A new instrument, `legs-r3/qpcs_l5b_report.py` (INSTRUMENTS leg `L5b`, with `r3core.py`), not a change to
`qpcs_l5_report.py`, which refuses the pair B8 RD8 by design and stays as it is. It applies the r3-4.1 store rules L5's report applies
(R-SELF R-NAMES R-ROOT R-PIN R-PROV R-SCHEMA R-MODE R-COUNT R-ERR, RUNMODE = `runner-r3/L5-RUNMODE.txt`); the cell set of each arm must
equal the cell list. `preflight_leg.sh` has no L5b case and is not changed (that would move its blob under every leg's line); R-SELF in
the reader is L5b's preflight. Rehearsed before any row (`legs-r3/rehearsal-L5b.txt`): a planted counter difference and a planted status
difference give rc != 0, and a planted ratio > 1.05 is flagged.
*Hard condition (a STOP, not a bar).* On every cell, B8 and RD8 agree on status and outcome, on every `results.csv` column except
`wall_s`, `options_label` and `options_digest` (the last two are R-MODE's), and on every non-witness column of `counters-hven-sqp.csv`,
byte for byte; the residual-class columns (the hven-bench schema class `measure`: objective, kkt_stationarity, kkt_primal_eq,
kkt_primal_ineq, kkt_complementarity) are compared by the round's calibrated near-ulp gate (hven-bench `schema/compare.py`
`measures_agree`, rel 1e-5, abs floor 1e-13, non-finite never passes), and every gate-only agreement is listed by name. Every
`witness.*` on RD8 is 0. Any difference is rc 1 and a **STOP**: the leg hands back to the settler, and no re-run is made.
*Flag rule (fixed here).* Ratio = RD8 wall_s / B8 wall_s per cell. Any cell whose ratio falls outside [0.95, 1.05] is re-run **once**,
alone, on both arms (slice 3 = B8 flagged cells, slice 4 = RD8 flagged cells, each its own `box-lane --exclusive -- setsid -w` hold,
store `store-l5b-rerun`), and read by the same reader under the same hard condition. A cell whose re-run ratio is again > 1.05 is listed
**by name** for the settler. A re-run ratio inside the window, or a reproduced ratio < 0.95, is reported as it is, with no claim. One
sample per arm per run gives no noise estimate: no cell's ratio is called a cost or a gain, and no aggregate is formed.
*What L5b can show.* Per cell, whether the default-off landing's wall time on these 28 cells is within a few percent of m8's in single
serial samples, with counter and status identity re-observed in the same processes. *What it cannot show.* A measured per-solve cost
with an error bar; any cell outside the 28 (which were chosen by option-on witness activity, not by fold count); SENS-Q; other hardware.

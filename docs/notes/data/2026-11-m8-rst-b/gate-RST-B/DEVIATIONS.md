# RST-B deviations and execution notes (separate from the frozen declaration; ruling C579)

The frozen declaration (`../DECLARATION-RST-B.md`, freeze commit 0bc786791, freeze files bed41d732) is not edited. This file records,
in one place, where execution differs from or fills a gap in its text.

1. **N0r binary.** The declaration names "the P binary before the rider (`5375bfbf5`+naming)"; that is the naming commit
   `70d67680f78de5f00a90f005b037194ae927d324` (declaration line 47). Built from a detached worktree at that commit with
   hven-bench `scripts/census_build.sh` (harness checkout `hven-bench-ens-reader`, lanes tree `4319ab15...`, the P recipe), install
   `.scratch/inst-N0r/install`, lane `.scratch/lane-N0r/lanes/hven/hven_bench_cell`. Declared for the run only in the scratch
   file `hven-bench-rstb/.scratch/rstb-run/BINARIES-n0r.txt` (BINARIES.txt copy plus one `declare N0r options=H0 ...` line);
   `gate-RST-B/BINARIES.txt` is not edited. Arm F+B1+B2 is P's defaults (no `set=`), so N0r runs member 0 with the H0 label
   `default`. **Lane sha256: RECORDED AT BUILD (see RESULTS / the file `.scratch/rstb-run/logs/chainN.out`, line "N0r lane sha").**
   If an option the label needs is absent at that commit the leg STOPS and is reported.
2. **Leg C script.** `legs/ctest.sh` is named by the declaration but does not exist. Leg C is run with the repository's
   `.scratch/build.sh` / `.scratch/ctest.sh` (Release then Debug, `ctest -j4`, one box lane per step, under setsid), at the
   branch head after the mutation leg has restored the tree (`.scratch/rstb-run/legC.sh`; counts in its `legC/ctest-*.log`).
3. **NLP-46 tier assignment.** The declaration says the census's assignment, verbatim: the 10 declared solo problems x 2 labels =
   20 exclusive cells. The harness's own `i19_run.py tiers` derives 12 exclusive cells from the H0 rows (the I19-2a precedent). The
   20-cell assignment was written by hand into the evidence store (`store-rstb/NLP-46/tier-assignment.csv`, ruling C579 item 3);
   the 12 derived cells are all inside it; the derived file is kept at `hven-bench-rstb/.scratch/tier-assignment.derived12.csv`.
4. **Stale text left as-is.** The declaration's title still ends "(DRAFT)" and `BINARIES.txt` line 1 still says "UNFROZEN draft";
   the FROZEN header paragraph governs.
5. **Harness additions (additive, row paths untouched).** hven-bench `rstb-harness` moved from 911d0eb to 6ff0dd4 (descendant;
   `git diff --quiet 27c0268 6ff0dd4 -- lanes/ runners/ schema/ tu/ens_members.py` holds): `tu/rstb_nleg.py` + test (the store-row
   N0-N5 comparator; `compare_replay.py` takes replay CSVs this round does not produce), and `scripts/rstb_pilots.py` (registers the
   declared binary arms before `census_pilots.py` plans PILOT-62; census_pilots alone only knows spec arms). Rows produced before
   this move carry harness.sha 911d0eb or bab378e; both read under the harness-sha rule.
6. **Selection columns not evaluable on some corpora.** PILOT-62 rows carry only status/outcome/factorizations/certified, so N1-N5's
   selections cannot be evaluated there (reported NOT-EVALUABLE; only N0 is read on PILOT rows, where a status-only move is
   listed as a relabel candidate because the refusal counter is not observable). TU2-48 rows lack `nonfinite_step_rollbacks`, so N1
   is not evaluable on TU-2; N2-N5 are. The ensemble corpora (TRAIN, CAP, NLP-46) evaluate every selection.
7. **Certificate leg.** `i19_run.py certs` covers the ensemble corpora and PILOT-62; it has no TU2-48 path. TU-2 false-certificate
   check = the `certified` column of the TU2 rows against status, read by the results step.
8. **Concurrency.** Measured legs run as two driver streams plus a mutation leg and other agents' lane jobs share the box lanes; every
   cell is one pinned physical core per process, MKL_NUM_THREADS=1; wall-clock is informational.
9. **Power outage 2026-11-26 ~10:04 EST (declared interruption, not a protocol change).** The box lost power and rebooted (boot 10:03:35);
   every process died. Recovered by a recovery agent at 10:12-10:20 under the rule: a complete co-run counter leg is kept; a partial
   leg re-runs WHOLE with its partial outputs moved (never deleted) to `hven-bench-rstb/.scratch/rstb-run/run1-outage/` (store partials under
   `run1-outage/store-rstb/`, claim dirs under `claims/`, logs and the old chain scripts/pid files under `logs/` and `chain/`); timing
   (exclusive) legs re-run whole if not complete. Frozen code, declaration and freeze files untouched.
   **A defect pre-dating the outage was found while taking the inventory.** The `rstb-harness` checkout had no `sets/cutest/sif/` (the CUTEst
   instances are fetched, git-ignored, never committed): every `sd` leg of the ensemble corpora crashed at 17:47-18:01 on 2026-11-25
   (`FileNotFoundError .../sets/cutest/sif/ACOPP30.SIF`, rc=3) for `tc-F+B1+B2-0`, `tc-F+B1+B2-1` and `n0r-tc`; the `hs` sub-legs of those steps
   had completed, and streams A, B and N stopped at STREAM_STOP. No ensemble arm row of TRAIN/CAP/NLP-46 had therefore been completed before
   the outage. Repair: `sets/cutest/sif/` copied from `hven-bench-ens` (same pin) and proven by `scripts/fetch_cutest_sif.py --verify`
   ("rule re-applied at ebbc673b87f5 -- 35 problems, matching the pin; 0 fetched, 35 already the pinned bytes"). No code or row-path change.
   **Leg-by-leg state at the outage:**
   | leg | state | disposition |
   |---|---|---|
   | build C', P (installs, lanes) | complete before the leg run | kept (lane shas H0 7d2f9f37, C' 054aac01, P afa3a040 re-verified by sha256) |
   | build N0r (70d67680f) | complete (MKN0R rc=0) | kept; lane sha re-verified `fcce15e129270316c42b2af75a37aab59fb7fd765cc67099d68d53f8be4acb35` (this is the value item 1 left to the build log; BINARIES-n0r.txt carries it) |
   | mutation leg M | complete, committed 9bd763141 (VERDICT MUTATIONS_AS_DECLARED) | kept |
   | leg C (ctest Release + Debug at 077798fe6) | complete (4279/4279 and 4279/4279, rc 0, `legC.out` LEGC_DONE) | kept |
   | co-run T+CAP, NLP-46: `tc-F+B1+B2-0`, `-1` | PARTIAL (hs sub-legs done, sd crashed, see above) | store dirs `TRAIN-238/F+B1+B2` and `F+B1+B2@x1` and both claims moved aside; re-run whole |
   | co-run T+CAP, NLP-46: the other 70 of the 72 steps (48 T+CAP, 24 NLP-46; two are the partials above) | not started | planned afresh |
   | N0r `n0r-tc` | PARTIAL (same crash) | `TRAIN-238/N0r` and its claim moved aside; whole N0r phase re-runs |
   | N0r later steps (nlp, pilot, tu2, exclusive, alone) | not started | planned afresh |
   | pilots P-0..P-6 (28 members: F+B1+B2 x6, F x6, F+B1 x6, F2+B1+B2 x6, F2'+B1+B2 member 0 and x1..x3; every row file verified: 62 data rows, 7 columns, trailing newline; per-step log "pilot rcs ... 0") | complete | KEPT (co-run counter legs; one pinned physical core per process) |
   | pilot P-7 (F2'+B1+B2@x4, @x5, F2, F2@x1) | PARTIAL (24-26 of 62 rows each) | the four `PILOT-62/<arm>` dirs and the claim moved aside; re-runs whole |
   | pilots P-8..P-10, C' pilots, TU-2 (all), H0 TU-2 | not started | planned afresh |
   | exclusive chain X (NLP-46 solo tier, alone-pilot, alone-tu2) | not started (an early 14:49 start was blocked on the box lock and left only a stub log and a stub leg.json, no rows) | planned afresh |
   | certificate chain Z | not started | planned afresh |
   **Relaunch (2026-11-26, original order and scripts' logic, new chain scripts in `rstb-run/`, originals preserved in `run1-outage/chain/`):**
   chainA (corun A, then pilot A, tu2 A), chainB (corun B, pilot B, tu2 B), chainX (waits chainA+chainB pids, then `excl X`), chainZ (waits chainX,
   then `certs Z`), chainN (lane sha check, then `n0r N` with BINARIES-n0r.txt). Same driver.py and claim rule, same box-lane acquisition per
   step (`--exclusive` for the exclusive phases, handled inside i19_run/rstb_pilots). Real pids (argv `bash chain<X>.sh`) are in
   `rstb-run/chain<X>.pid`: A 72506, B 72507, X 72580, Z 72605, N 72630. The relaunched stream log lines carry the new date; the pre-outage
   stream logs are in `run1-outage/logs/`. Co-run width and pinning are unchanged (one process per physical core of a lane, SMT idle,
   MKL_NUM_THREADS=1); wall-clock stays informational.

10. **Certificate-leg harness crash and its repair (appended 2026-12-02; committed BEFORE the rehearsal and the re-run it governs).**
    **The crash.** The first `driver.py certs Z` (`i19_run.py certs`, log `rstb-run/logs/certs-all.log`, `stream-Z.log` `END certs-all rc=1`) crashed at once, before any
    certificate was read or any lane was run: `ValueError: not a member arm name` in `ens_members.split_arm`, called from `i19_run.member_stores`. `member_stores` listed every
    entry of every directory under the store and treated the point-dump FILES under `points/` (names such as `TRAIN-238__H0@x1__cutest_BURKEHAN_hven-sqp_default+ens_member=x1+....txt`,
    the census H0 certificate points copied in with the store) as member arm names because they contain `@`. **The certificate leg therefore produced no rows: NO RST-B arm has a
    certificate row, and NO certificate verdict (STATIONARY or NOT STATIONARY) exists for any RST-B arm.** The store's `certificates.csv` / `certs-done.json` are the census H0 rows
    copied in on 2026-11-25 (288 lines / 5 corpora per H0 member), untouched by the crash; copies of both were taken at `rstb-run/certificates.csv.pre-r2`, `certs-done.json.pre-r2`
    before the re-run.
    **The fix (harness only; no row-producing path).** hven-bench `i19_run.member_stores` now considers only directory entries (`os.path.isdir`) whose name contains `@`: arm stores are
    directories; a file is never an arm. A regression test (`tests/test_ens.py::test_member_stores_skip_point_dump_files_with_an_at_sign`: a `points/` directory and a corpus-level stray
    file with `@`-bearing names beside a real `F@x1` arm directory) fails on the old code with the same ValueError and passes on the new. Harness `rstb-harness` moved from `6ff0dd4`
    to `ec32111df42598609c3b80f8af9e30a72c623c5e` (a descendant, one commit touching `tu/i19_run.py` and `tests/test_ens.py`); the same change was applied as a separate commit to
    hven-bench `main` (`bb69c59e1`). Rows written by the re-run carry harness sha `ec32111`; every earlier row keeps its own header. The certificate step reads the same certified cells,
    runs the same `--dump-point` re-runs with the same binaries and applies the same section 9 LP as before; nothing but the arm enumeration changed.
    **The known sibling defect.** The same certificate code runs one `box-lane` acquisition per cell with `subprocess.run(..., timeout=wall+60)` (`dump_point`), so a queue wait counts
    against the timeout and an uncaught `TimeoutExpired` kills the leg (found in the QPC round; QPC `gate-QPC/DEVIATIONS.md` item 15, `DECLARATION-QPC-r4.md`). **The QPC-r4-style wrapper
    is adopted here for the certificate leg** (evidence: QPC `gate-QPC/rehearsal-r4/summary.txt`, rehearsal cases a-d all as specified, and the QPC certificate re-run): `gate-RST-B/chain/cert_leg.sh`
    (ported; ONE `~/.local/bin/box-lane --` around the whole `i19_run.py certs` with `env PATH=<shim>:$PATH`; rc 0 continues, rc 3 = harness STOP text, any other non-zero rc =
    `CERT-NOT-READ harness-crash`, never "false certificate"), `gate-RST-B/chain/shim/box-lane` (byte-identical to QPC's pass-through shim: drops a leading `--`, `exec "$@"`; the real lane
    still pins CPUs and is inherited through exec), `gate-RST-B/chain/env.sh`, `gate-RST-B/chain/certs_real.sh` (the real step). The harness's `dump_point` is unchanged. The binary and arms are
    exactly the driver's `certs` step (`--binary` = the H0 lane, `--binaries` = `BINARIES.txt`, all arms: spec arms, composites, declared binary arms and every member store). The rehearsal
    script `legs/rstb_certs_rehearsal.sh` runs the four QPC cases (a forced timeout, b planted NOT STATIONARY point, c missing point, d lanes held with queue wait excluded) with arm `F`
    against a throwaway copy of the store; its evidence goes under `gate-RST-B/rehearsal-certs/`. No bar or verdict is computed by this glue; the readers and the decision rule are a separate step.
    **Addendum to item 10 (2026-12-02): second harness defect and second sha change (committed BEFORE the re-run; coordinator ruling).** The first wrapped run of the real step
    (`rstb-run/logs/certs-all-r2.log`, `certs-real-r2.out`) read 800 certificate cells (28 arm names; all STATIONARY, none NOT STATIONARY, none NOT REPRODUCED, from the log only)
    and then crashed with `OSError: [Errno 36] File name too long` on the point file of `F2'@x1` (member plus `advanced.*` labels exceed 255 bytes). The wrapper reported it as
    `CERT-NOT-READ harness-crash rc=1`, as designed. `run_certs` wrote its rows only at the end, so none of the 800 reached `certificates.csv` (still the 288 census H0 lines); they
    are log-only and are SUPERSEDED by the re-run's stored rows. **Fix (harness only; no verdict path).** (i) `i19_run.point_file`: every point path (corpus and PILOT-62) goes through
    one function; a name over 200 bytes becomes a readable prefix + `~` + sha256(full stem)[:32], deterministic, and two different stems mapping to one path is a Stop. (ii) `append_certs` writes
    one fsynced O_APPEND write per row and `run_certs` calls it per cell, so a crash keeps the rows already read; the done/skip logic is unchanged and a resumed run does not duplicate
    rows. Tests: name over 255 bytes, collision refusal, rows surviving a mid-run crash with no duplicate on resume. rstb-harness moved `ec32111` -> `8a3d2f97d8348ab7bce7e70780a54eb0e18b3042`;
    on hven-bench the two fixes are separate commits on branch `rstb-cert-fixes` (based on main 39c38a4; `1e50cef` member_stores, `a0a2de8` this fix); main was not pushed. The rehearsal smoke
    (case a) is re-run at the new sha before the real step.

11. **N0r certificate cells (appended 2026-12-02; committed BEFORE the run it governs).** N0r (`F+B1+B2` on the pre-rider P-line binary `70d67680f`, lane sha
    `fcce15e1...`) is declared only in `rstb-run/BINARIES-n0r.txt` (copied to `gate-RST-B/BINARIES-n0r.txt`), not in `gate-RST-B/BINARIES.txt`, so the certificate step of item 10
    (`certs_real.sh`, `--binaries BINARIES.txt`) never covered its certified cells. They are read now through the SAME wrapper (`chain/cert_leg.sh`: one `box-lane --` around the whole
    `i19_run.py certs`, shim first on PATH, rc mapping unchanged) with `--binaries BINARIES-n0r.txt` and the positional arm name `N0r` (a first attempt with `--name N0r` was refused by argparse, rc 2, before any cell ran) (the step script `chain/certs_n0r.sh` differs from `certs_real.sh`
    only in those two lines). Harness `rstb-harness` 8a3d2f97 (unchanged). Only N0r's certified cells are re-run (`--dump-point` with the N0r lane); nothing else in the store is
    touched; the marker `certs-done.json` gains the key `N0r`. Existing rows are not rewritten (the done-set skip is unchanged).

12. **Supplementary readers for the measured round (appended 2026-12-02; committed BEFORE any supplementary figure is computed).** The pinned readers (hven-bench `rstb-harness` 8a3d2f97:
    `tu/rstb_read.py`, `tu/rstb_nleg.py`, `tu/ens.py`) were run first and their outputs are stored unchanged (`gate-RST-B/readers/`, `gate-RST-B/nlegs/`). Reading them against the data
    showed five places where the pinned reader STOPS, fails or counts a row that was not reached; none touches a row-producing path. The supplementary script
    `gate-RST-B/readers/supp/rstb_supp.py` (imports the pinned modules, changes only the items below) is the declared remedy. **No not-reached row (`outcome = dnf_wall`, or `rc = KILL`
    after the alone re-run) is ever counted, compared or zero-filled by it: it is set aside and listed.**
    - **pcell, U (TU2-48).** The pinned `pcell` STOPS on any KILL row ("re-run it alone before any read"). The alone pass is already done (`TU2-48/<arm>/alone/rows.csv`) and the KILL rows of
      YORKNET cells in H0@x1/x2, C'@x1/x2, F@x1/x2, F+B1@x1/x2, F2@x2, F2'@x1/x2 are KILL AGAIN alone (wall kill at 900 s), so the pinned reader can never read U. `--nr exclude`: a cell with a
      KILL row in any member of the base or the arm is NOT-REACHED for that pair, listed, and left out of robust losses/gains and of sum p; the pinned `pcell_compare` runs on the others.
    - **robust, N (NLP-46).** The pinned robust/sum-p reading (`ens.strict_fraction`, `rstb_read.robust_compare`) counts a not-reached member row as a non-solve in p (10-12 of 46 cells per
      member on NLP-46 are `dnf_wall` at the 300 s wall; none on T+CAP). `--nr exclude`: cells with a not-reached member row in the base or the arm are listed and left out. The pinned
      figures stay the declared reading; the supplementary figure is reported beside them wherever it differs.
    - **N-legs (`rstb_nleg.py`).** S1: on the pilot-format corpora (TU2-48, PILOT-62) the `label` column differs between two arms by construction (the arm's option overrides are in it; pairs are
      matched by base label), so it is not a difference. S2 (N0 only): on TU2-48 a column the base binary does not emit (blank in H0) and the C' binary does is a "C' counter" (declared allowed). S3:
      the N0 relabel test reads `restoration_no_progress_requests >= 1`, a P-line name; the C' binary's counter is `restoration_no_progress_refusals` (side file), so the supplementary test accepts either
      name on the C' row. S4 (N1): the F3 relabel (`trust_region_floor` -> `subproblem_failure`) moves `trust_region_floor_exits` from 1 to 0 and nothing else; allowed only as exactly 1 -> 0 and listed.
      S5: a cell whose row is not reached in either arm is set aside and listed; a selection column absent from a row that RAN makes that cell (not the whole member) not evaluable and listed;
      PILOT-62 rows carry no selection column (declared) so N1-N5 stay NOT-EVALUABLE on PILOT-62. N0 is read through `rstb_nleg.py` over the round's own x0 members of every corpus; the declaration's
      `scripts/compare_replay.py` (walk/ssn/ipm replay corpora) was NOT run (those corpora are not part of this round's store).
    - **S6 (found after the first supplementary run on the flat corpora, before any figure was kept; committed before the re-run).** The pinned `rstb_nleg.load_flat` keys the pilot-format rows
      by (problem, `base_label(label)`), so PILOT-62's 62 cells collapse to 10 keys and TU2-48's 48 cells to 8 (the last row of a key wins): the pinned N-legs on PILOT-62 and TU2-48 compare 10 and 8
      cells, not 62 and 48. The supplementary reader pairs these rows by the DECLARED CELL LIST (`i19_cells.pilot62()`; `tu2_cells.tsv`, copied to `readers/supp/`) through
      `i19_cells.merge_pilot_label`, exactly as the pinned `pcell` does. The first supplementary run (which still used the collapsing loader) is superseded and not stored.
    - **S2 amended, S7 (found on the first full supplementary run; committed before the re-run).** S2 also covers N0r and both directions, and only the six P/C' counter columns
      (`restoration_factorizations`, `restoration_unproductive_entries`, `restoration_no_progress_requests`, `restoration_budget_cuts`, `restoration_no_accept_refusals`,
      `restoration_refusal_feasibility`): the pre-rider N0r binary (70d67680f) does not emit the last three, so on the pilot-format corpora they are blank in N0r and filled in F+B1+B2. S7: on
      the first run 149 N0 cells differed ONLY in `status`, always `numerical_error` (R) -> `stalled` (C'), and the C' ledger counter that was to evidence the relabel
      (`restoration_no_progress_refusals >= 1`) read 0 on some of them: the relabel fires at "below the entry cap and no step accepted since the resume" (`sqp_solver.cpp`, commit 46761076f), which the
      ledger counter (tolerance 1, solved accepts only) does not mirror. The supplementary classifier lists a cell whose ONLY difference is `status numerical_error -> stalled` as its own kind
      (`RELABEL(status-only)`), beside the counter-evidenced `RELABEL(noprog)`; whether status-only relabels satisfy N0's allowance is the settler's reading (the argument that no other C' path changes a
      status is code-level, not row-level).
    - **pdiv-nlp.** The pinned `rstb_read.py pdiv` cannot read the endpoint's five NLP-46 cells (its CLI refuses a pooled corpus list and its NLP-only branch loads an empty list); `rstb_supp.py pdiv-nlp`
      calls the same `pdiv_report` on the NLP-46 ensemble (member 0 + x1, x2). A not-reached member prints status `not-reached` with `la=None`, never a number.
    - **N0r** is read with a small script (`rstb_supp.py n0r`): `rstb_nleg.compare_sets`, no selection, N0r vs `F+B1+B2` member 0, every corpus, exactly as STATE specified; a second reading sets aside not-reached rows.
    **A/A check (stored with the outputs, `gate-RST-B/readers/supp/aa/`).** With the switches OFF (`pcell --nr off`, `robust --nr off`, `nleg --supp off`) the script calls the pinned `main` and its output
    is byte-compared with the pinned CLI output saved earlier (N0-N5: all six; robust and pcell: every arm on the corpora without a not-reached row, T+CAP and PILOT-62). With the switches ON on those
    corpora (nothing to set aside) `pcell --nr exclude` and `robust --nr exclude` must reproduce the pinned reading's numbers exactly. A failed A/A voids the supplementary figure.

13. **Section 3e reports and prediction scoring (appended 2026-12-02; committed BEFORE the figures are computed).** The pinned readers produce the 26-cell endpoint (`pdiv`) but none produces the 33-cell
    table, the hit/miss scoring or the h-at-B1-refusal list that section 3e requires. `gate-RST-B/readers/supp/report_3e.py` reads the stored rows and prints them; the scoring applies the declaration's
    scoring text literally (member 0 unless stated; PILOT-62 on status and factorizations only), and where the text names a quantity no row carries (the stop reason `restoration_work_limit`, the
    major index of a refusal) the prediction is scored on the observable parts and says so. A not-reached row prints `NR` and makes the prediction NOT-SCOREABLE for that member (never a hit or a miss). The
    "(per member) restoration counters" and the h list use the C562 counters (`restoration_entries`, `restoration_budget_cuts`, `restoration_no_accept_refusals`, `restoration_refusal_feasibility`). The
    informational owner replay (issue-#19 variants) was NOT run. Nothing here feeds the decision rule.

# M8 close gate (hven v0.2.0), declaration r2: the successor of r1

GATE_PIN2=cbac2c19b8bfc88412817597f08d2871d70a6cd5

Status: FINAL TEXT, frozen by the FREEZE commit that adds this file at
`docs/notes/2026-12-m8-close-gate-declaration-r2.md`. That commit's only parent is `GATE_PIN2`: the declaration names
its own parent. The line above is the one place the pin is set; every other mention of `GATE_PIN2` below means that
value. The driver reads it from the committed file and refuses if the line is missing, duplicated or not 40 hex. A
second value is filled at the freeze: the sha256 of `ref/carried-r1.sha256` in section 8. L0 refuses a declaration in
which either is still unfilled.

Predecessor: declaration r1 (`docs/notes/2026-12-m8-close-gate-declaration-r1.md`, GATE_PIN
`6fa60cf3dd176082f66acdaefa7df986b31df94c`, FREEZE `4ed6aec0265d192845135b35180659326a9ceb84` on the local branch
`m8-close-gate-r1`). Everything r1 declared stands unless this text changes it; r1's sections are cited as "r1 §n".
Ledger: r1 C1216; failures C1218 (L12), C1220/C1221 (L11); fix C1219, C1222; r2 rulings: the owner's brief for this
package (2026-12-15, items A to E).

Premise tags as in r1: [V:x] verified by a reading or a recorded run; [A] assumed; [S:x] measured by spike x.

## 0. Preconditions (all met before the freeze)

| # | precondition | state |
|---|---|---|
| P1 | The r1 L12 failure is fixed test-side only: PR #47 (`m8-qpio-offref` → `m8-api-round`) | MERGED by fast-forward; `m8-api-round` head `cbac2c19b` at the time of writing [V: git, gh 2026-12-15T08:4xZ]. Three green macOS attempts on run 49479604005 (C1222). `GATE_PIN2` = the head of `m8-api-round` at the freeze. |
| P2 | r1's carried legs L6, L7, L8, L9, L10 (and the r1 legs they stood on, L0 and L1) are PASS | L0, L1, L6, L7, L8, L10 PASS at the time of writing; L9 RUNNING (r1 chain A, pid 4133079). `run-gate.sh carry-manifest` refuses unless every one of the seven is a plain `PASS` with `DONE` in r1's evidence directory, and only then writes `ref/carried-r1.sha256`. Without that file the freeze cannot be made (section 8). A CANDIDATE or RESOLVED r1 leg is NOT carried: that needs an owner ruling and, if L9 is re-run, a different successor text. |
| P3 | hven-bench | One commit on `hven-v020-api` after r1's `2efec4026`, moving the pin `6fa60cf3d → GATE_PIN2` exactly as r1's pin move did (LAUNCH-r2 §2). L0 accepts no other change since `2efec4026` and requires `lanes/` unchanged. |
| P4 | r1's evidence is archived as is | `$HVB_DATA/evidence-archive/2026-12-m8-close-gate-r1/` is r1's record, never written by r2 (the driver refuses `--out` = that directory). r2 writes `$HVB_DATA/evidence-archive/2026-12-m8-close-gate-r2/`. |
| P5 | CI | Not a precondition: leg L12, two consecutive green attempts on `GATE_PIN2`. |

## 1. Pin, freeze, files

- `GATE_PIN2`: the head of `m8-api-round` after PR #47 (fast-forward). Against r1's pin it differs in exactly four
  paths [V: `git diff --name-status 6fa60cf3d cbac2c19b`]: `docs/known-limitations.md`, `docs/testing.md`,
  `tests/qp/CMakeLists.txt`, `tests/qp/oracle_harness/qpio_selftest.py`. L0 enforces the shape, not this list:
  `git diff --quiet <r1 pin> GATE_PIN2 -- src include bench scripts cmake CMakeLists.txt dep` exits 0; the tests/
  paths that differ are exactly the two files above (both modified); every other changed path is under `docs/`.
- FREEZE: a commit whose only parent is `GATE_PIN2` and which adds only this file, on a new local branch
  `m8-close-gate-r2`, made by plumbing (no checkout). Pushed only after L12 is recorded PASS (r1 §1's reason: a push to
  `m8-api-round` while the L12 re-run is in flight would cancel it).
- Frozen files (section 8): the driver `run-gate.sh`, its helper `lib/gatelib.py`, the reference files under `ref/` as listed
  (r1's, unchanged, plus the three L11 files and the carried-evidence manifest). L0 checks every hash against the gate
  directory `/home/ghecht/hvb-data/tmp/v020-close/gate-r2/`.
- Evidence: `$HVB_DATA/evidence-archive/2026-12-m8-close-gate-r2/` (one subdirectory per run leg, plus `SUMMARY.txt`).
  Build trees and clones in `gate-r2/work/` (scratch; fresh, so every build is from empty). r1's directory is read,
  never written.
- Box: as r1 (`box-lane -- setsid -w …`; `--exclusive` only for L11's run_serial slices; `MKL_NUM_THREADS=1`).
- Order: L0, then two chains that may run at the same time: chain A `L1 → L2 L3 L5`, with `L4` after L0 (the driver
  runs them in the order L1 L2 L3 L4 L5); chain B `L11`. L12 (GitHub) and L13 (Mac) off box, in parallel. L14 at the
  tag.

## 2. Legs: what r2 re-runs and what it carries

| leg | r2 | asserts, against | run form | duration (informational) |
|---|---|---|---|---|
| L0 pre-flight | RE-RUN, extended | r1's L0 (r1 §2) with these changes: the freeze reads `GATE_PIN2`; every `FROZEN` line must parse (an unfilled one FAILS); the carry premise of section 2.1 (identity paths, the tests/ diff, the docs-only remainder); hven-bench = r1's `2efec4026` + the pin files only, `lanes/` unchanged; the toolchain stamp **byte-identical** to r1's `L0/toolchain.txt` (compilers, cmake, ninja, MKL, venv Python, kernel, CPU line); the L11 rosters equal the TRAIN split of the moved set pins (+hs071) and are HOLDOUT-guarded; the 5 declared reference cells; `carry_verify` (r1 verdicts + `ref/carried-r1.sha256`); the L11 judge falsifiers (section 3.2). Dropped from r1's L0: the kit build-id expectation and the "L10 store must not exist" check (L10 is carried). | lane (pytest only), no solves | ~20 min |
| L1 builds from empty | RE-RUN | as r1 (three trees, REFERENCE / forced OFF, align 32, describe stamp of the pin, clean clone). New, INFORMATIONAL: the rel-ref `hven_qp_oracle_replay` sha256 printed beside r1's `c9aba4fa…` (IDENTICAL/DIFFERENT; no verdict, section 2.1). | 3 lane holds | ~20 min (r1: 17 min) |
| L2 suites | RE-RUN | exactly `100% tests passed, 0 tests failed out of 4828` (Rel ref), `4828` (Rel off-ref), `4827` (Debug). r1's branch that accepted any count when a non-library diff was acknowledged is removed. | 3 lane holds | ~80 min (r1) |
| L3 examples | RE-RUN | as r1: 10 found, 10 rc 0 | lane | ~10 min |
| L4 install smoke + export | RE-RUN | as r1 | 3 lane holds | ~10–45 min |
| L5 patch compatibility | RE-RUN | as r1 (clone-local tag `v0.2.0` at `GATE_PIN2`) | lane | ~20 min |
| L6 QP oracle replay (88) | **CARRIED from r1** | r1 L6 PASS: 88/0 vs `fixres-s12a`, 88/0 vs `fixres-c7` | — | — |
| L7 27-cell replay ×3 | **CARRIED from r1** | r1 L7 PASS: 0 differences ×3 engines, = S-API rows | — | — |
| L8 interior leg | **CARRIED from r1** | r1 L8 PASS: 0 differences, 43 rows | — | — |
| L9 57-cell census | **CARRIED from r1** | r1 L9 as r1 §3.1 declared it; carried only if PASS (P2) | — | — |
| L10 kit TRAIN identity | **CARRIED from r1** | r1 L10 PASS: 284 cells reproduce S-API arm H | — | — |
| L11 suite v1 end-to-end | RE-RUN, corrected assertions (section 3.2) | rc 0, or rc 1 with exactly the declared reference cells; complete rosters by SET; header and stamps exact; split by column name | excl, one hold per set × lane | ~1.6 h (r1) + the lane rebuild at the new pin |
| L12 CI | RE-RUN at `GATE_PIN2` | the `pull_request` ci run of PR #43 (`m8-api-round` → `m8`) on `GATE_PIN2`: attempt 1 (the push/merge run) and attempt 2 (one re-run), both `success`, and no third attempt (section 3.3) | off-box | ~1.5 h each |
| L13 Mac lane | RE-RUN at `GATE_PIN2` | Release + Debug ctest at `GATE_PIN2` as r1 §2; the file names `GATE_PIN2=<40 hex>` and its sha256 equals the one the Mac reported (`record-mac <file> <sha256>`). RECORDED. | off-box | ~1–2 h |
| L14 tag tree | at the tag | as r1, with `GATE_PIN2`: `git diff --name-only GATE_PIN2 <tag>` only under `docs/`, `CHANGELOG.md`, `proofs/`; tag tree = m8 head tree | read-only | min |

Carried legs appear in r2's SUMMARY as `CARRIED from r1 (<evidence path>, verdict PASS, sha256 of VERDICT, sha256 of
log, manifest verified)`. Every SUMMARY re-verifies the manifest; a mismatch marks the leg `CARRY-BROKEN` and the gate
FAILED. `run L6 … L10` is refused by the r2 driver; re-running any of them would be a further successor (r3).

### 2.1 Why L6 to L10 may be carried (the identity premise), and the L6 decision

Precedent: M7's close gate r3 let r1's legs 1–5 and r2's leg 6 stand (`docs/notes/2026-10-m7-close.md` §2, ledger
C180). **Difference from that precedent, disclosed:** M7's r3 kept the same pin (`d4b8e84b`); r2 here moves the pin by
a test-only fix plus docs. So the carry rests on an identity premise that L0 enforces mechanically, not on "same pin":

1. **Library and bench inputs identical.** `git diff --quiet 6fa60cf3d GATE_PIN2 -- src include bench scripts cmake
   CMakeLists.txt dep` exits 0 (L0). Every carried leg's binary is built from those trees: `hven_sqp_corpus` (L7, L8,
   L9) from `bench/` + the library; the kit lane binary (L10) from an installed prefix built with
   `-DHVEN_BUILD_TESTS=OFF -DHVEN_BUILD_BENCH=OFF` (hven-bench `scripts/build_hven_pin.sh`, `hvb/data/builds.py`
   [V: reading]), so `tests/` is not even configured for it.
2. **The only tests/ change and the build graph.** `tests/` differs in exactly `tests/qp/oracle_harness/qpio_selftest.py`
   (a Python script, read only by the CTest command `QpDump.PythonReader`; no target compiles, embeds or configures it
   [V: `git grep qpio_selftest` at `cbac2c19b`: tests/qp/CMakeLists.txt is the one reference outside docs]) and
   `tests/qp/CMakeLists.txt`. The CMake diff [V: `git diff 6fa60cf3d cbac2c19b -- tests/qp/CMakeLists.txt`] adds,
   after every target definition in that file (`hven_qp_oracle_replay` is defined at lines 146–150, untouched):
   - `if(_hven_reference_dispatch) set(_hven_qpio_route reference) else() set(_hven_qpio_route off-reference) endif()`
     — a new directory-scope variable, read by nothing but the next line [V: `git grep _hven_qpio_route`: 3 hits, all
     in this block]; `_hven_reference_dispatch` is only read;
   - one more argument (`${_hven_qpio_route}`) to `add_test(NAME QpDump.PythonReader …)`. `add_test` registers a CTest
     command; it adds no build rule, and it changes no compile definition, option, include path, link item or source of
     any target.

   **L6 decision: CARRIED.** The change cannot alter how `hven_qp_oracle_replay` (or any other target) is built: no
   `add_compile_definitions`/`add_compile_options`/`target_*`/`set_property` line changed, and the new variable feeds
   only a test command line. L6 runs the replay tool directly on the 88 fixtures (r1 §2), never through
   `QpDump.PythonReader`. As a cross-check (no verdict), r2's L1 prints the new rel-ref `hven_qp_oracle_replay`
   sha256 beside r1's `c9aba4fab2f64364f0be43276bc7c1a41203f6f6ead79cc279bad159d0346521` [V: sha256 of
   `gate/work/build-rel-ref/tests/qp/hven_qp_oracle_replay`, the binary r1's L6 ran; it contains neither the pin sha
   nor the build path, so IDENTICAL is plausible but not promised].
3. **Same toolchain.** L0 requires r2's toolchain stamp byte-identical to r1's L0 `toolchain.txt`.
4. **Same harness inputs for L10.** hven-bench differs from r1's `2efec4026` only in the four pin files; `lanes/`
   unchanged (L0). L10's kit numerics are a function of the library code, the recipe, the lanes tree and the compiler;
   the pin sha enters only as a stamp (r1 §3.2, "the sha is the only input that moves").
5. **The evidence is pinned.** `ref/carried-r1.sha256` lists the sha256 of every file in r1's L6, L7, L8, L9, L10
   directories and the L10 store `$HVB_DATA/stores/2026-12-v020-gate-r1-l10`; its own sha256 is frozen in section 8.
   L0 and every SUMMARY verify all files present, unchanged, and none added or removed.

Why L11 is NOT carried although the same argument nearly applies: L11 failed in r1, and its hven lane binary embeds
the pin sha (r1 §2 requires the literal), so a carry would need r1's binary under r2's pin. It is re-run (~1.6 h).

## 3. Predictions and assertions

### 3.1 L1–L5, L12, L13: unchanged from r1
- L2 counts unchanged, 4828 / 4828 / 4827 [V: reading of PR #47's diff: no `add_test`, `gtest_discover_tests`,
  `hven_add_test_executable` or test source is added or removed; `QpDump.PythonReader` stays one registered test with
  one more argument; it is registered whenever Python 3 is found, as before]. A count other than predicted is a FAIL.
- `QpDump.PythonReader` now passes the route verdict: on the two reference trees it compares the two replay processes
  line for line (as r1 did everywhere); on the off-reference tree it requires equal status and reports other
  differences as `UNOBSERVED-ROUTE`. Linux has never shown such a difference [V: C1219, 20 fresh-process repeats].

### 3.2 L11 (corrected, ledger C1221)
Per set × lane slice (8 with `--l11-scope full`, 4 with `hs`), judged by `gatelib.py l11judge` from the slice's files,
every check run, verdict = their conjunction:
- **Runner rc.** 0 → acceptable. 1 → acceptable only if explained by `run_serial: REFERENCE FAILURE` lines (at least
  one) and everything below holds. Any other rc (2 refusal, 4 fail-closed, a crash or signal) → FAIL. rc 0 with a
  REFERENCE FAILURE line → FAIL (inconsistent).
- **Log.** Exactly one completion line `run_serial: N cells -> <slice>/results.csv` with N = the roster size; no line
  containing `Traceback`, `CELL ERROR`, `FAIL-CLOSED`, `LANE SKIPPED`, `WATCHDOG`, `run_serial: REFUSED` or
  `run_serial: SKIPPED lane` (applied to every slice, rc 0 included).
- **Reference cells.** The set of `REFERENCE FAILURE <cell>` lines over the leg equals the declared five
  (`ref/l11-reference-failures.txt`): `hs/hs025/{hven-ipm,hven-sqp,snopt}/default`, `hs/hs033/{hven-sqp,snopt}/default`
  — the same five as the M7 close. Per slice: an undeclared cell → CANDIDATE, with the solo `run_serial --problems`
  command printed (re-run ALONE, CLAUDE.md §7); a declared cell that does not occur → recorded as a MOVER, not a
  failure; each reference cell must be a row of its slice. These are first-order points, not minimizers
  (docs/known-limitations.md at `GATE_PIN2`, C1221): hs033/hven-sqp and snopt stop at a saddle, hs025 at the
  near-stationary standard start.
- **No `solver_exceptions.csv`** in the slice.
- **Header** (read in Python, no pipeline): each exactly once — `# schema: v1`, `# hven.pin.sha: GATE_PIN2`,
  `# harness.sha: <the hven-bench HEAD L0 recorded>`, `# split.policy: split-v1`; for hven-ipm and hven-sqp also
  `# lane.binary.sha256: <lane>=<sha256 of the hven lane binary L11 built>`; no `# lane.<x>: SKIPPED` stamp.
- **Columns** `cell_id`, `problem_set`, `problem`, `split`, `lane`, `hessian_provenance`, `status`, `outcome`, each
  present once as a whole field; every row has the column line's field count.
- **Rows.** Cell ids distinct; row count = roster size; the SET of `problem` = the declared roster
  (`ref/l11-roster-hs.txt`, 22 = the 21 TRAIN problems of hs-27 v2 + hs071; `ref/l11-roster-cutest.txt`, 23 = the TRAIN
  problems of cutest-nlp-35 v2); `split` == TRAIN in every row (by column name); `lane` and `problem_set` columns equal
  the slice's. An `error` outcome is NOT asserted against: it is also a solver-reported class (r1: cutest ipopt 2,
  snopt 3) with no harness flag; a harness error flags the cell, prints `CELL ERROR` and FAILS by the log rule.
- **Outcome table** from the `outcome` column by name (r1 read column 15, which is `status`): informational, private
  (SNOPT rows), no bar. r1's outcomes for reference (C1221): cutest TRAIN hven-ipm 17/23, hven-sqp 17/23, ipopt 15,
  snopt 15; hs 22/22 on all lanes.
- **Run vs judge.** A slice's run is complete only when `<set>-<lane>.rc` exists (written after the runner exits); an
  incomplete slice is moved aside and re-run. The judge re-runs over every slice on every invocation, so a resume
  cannot inherit a stale per-slice verdict (r1 wrote a per-slice DONE even after a failed check and would have skipped
  that slice on resume).

### 3.3 L12 (identification and strictness)
After PR #47's fast-forward, the sha `cbac2c19b` carries two `pull_request` ci runs: PR #47's own (head branch
`m8-qpio-offref`) and PR #43's (head branch `m8-api-round`) [V: gh, 2026-12-15T08:4xZ]. r1's selector (latest
`createdAt` on the sha) would pick PR #43's only by timing. r2 selects exactly one run with head branch
`m8-api-round`, checks that its `pull_requests` include #43, and requires `run_attempt` = 2 with attempts 1 and 2 both
`success` on `GATE_PIN2`. r1's code accepted "the last two attempts", which would have let a third attempt stand in
for a failed first one; r1's text said "1 = the push, 2 = the re-run", which r2 now enforces. A third attempt means
L12 FAILS (no fishing for two greens, C1218).

### 3.4 Carried legs: r1 §3.1 (census movers, promotion), §3.2 (kit), §3.3 (replays) stand as r1 measured them.

## 4. Disclosures (r1's D1–D8 stand; these are added)

R2-D1. **r1 failed on two legs for non-solver reasons.**
- L12: attempt 1 green, attempt 2 failed on macOS: `QpDump.PythonReader` asserted equality of solver COUNTERS between
  two separate replay processes off the reference route (Accelerate, `walk-degen/Aq_CRESC100_m12_soc.txt`, arms
  cr/on: eqp_polish_steps 13 vs 14, border_refine_steps 220 vs 231) — a test-design defect under the project's rule
  that exact pins live on the reference route only (C1218). Fixed test-side (PR #47): data round trip exact by IEEE
  bits on every platform; solver-output equality exact on the reference build; off it, status exact and the rest
  reported (C1219). No library change.
- L11: (ii) the r1 declaration required runner rc 0 although `run_serial` exits 1 on reference-outcome rows by design;
  the three rc-1 slices carried exactly the five reference cells of the M7 close; (iii) a checker bug,
  `awk … | head -1 | grep -q` under `set -o pipefail`, made awk die of SIGPIPE (141) on every multi-row file, so the
  header check failed on all eight slices although all eight headers are correct (C1221). No new wrong HS answer; all
  22 HS cells match the M7 close on all lanes.

R2-D2. **The rehearsal gap.** r1's L11 was rehearsed on one problem per lane and its header checked by eye, never
through the gate's own checker on realistically sized outputs. r2 closes it: REHEARSAL-r2 runs the patched checker
(`run-gate.sh judge-l11`, judge-only mode with `--pin-for-header`/`--hb-sha-for-header`/`--lane-sha-for-header`, valid
only for that command) on the eight archived r1 slices as they are, then on deliberately broken copies; and L0 itself
re-runs 20 judge falsifiers on a copy of r1's real `hs-hven-sqp` slice at every pre-flight, each required to fail on
its own check. That rehearsal earned its keep at once: it caught a wrong assertion in the first r2 judge draft (it
failed any `error` outcome, which on the real r1 files is a solver-reported class for ipopt and snopt), removed before
the hashes in section 8 were taken (REHEARSAL-r2, "What earlier runs caught").

R2-D3. **Carried legs, under a moved pin** (section 2.1): L6–L10 from r1, justified by the identity premise that L0
enforces; the M7 precedent kept the same pin, this one does not.

R2-D4. **r1's evidence is archived as is**, under `2026-12-m8-close-gate-r1/`; r2 has its own directory. Nothing
under r1's directory is written by r2; L9, still running at the time of writing, finishes under r1's driver.

R2-D5. **Checker changes beyond L11** (all in the frozen driver; REHEARSAL-r2 lists each):
- L2: the any-count branch is removed (r2 predicts exact counts).
- L4: `readelf -d … | grep -q iomp5 && FAIL` → readelf to a file, then grep. Under `pipefail`, an early-exiting grep
  that SIGPIPEs readelf makes the pipeline non-zero and SKIPS the FAIL branch exactly when libiomp5 IS present (a
  false pass in principle; readelf's output is small enough that it did not bite in r1). A missing consumer binary now
  FAILS instead of passing silently. The align value is read with `sed` instead of `grep | grep | head`.
- L12: identification (section 3.3); the runner-CPU lines are read from a saved log. r1's `gh run view --log | grep
  -m6 … || echo UNOBSERVED` overwrote the found lines with UNOBSERVED whenever grep's early exit SIGPIPE'd gh.
- L13: the full 40-hex pin and the Mac-reported sha256 are required (r1: the 12-character prefix anywhere).
- L0: every `FROZEN` line must parse; carry and identity checks (section 2); r1's two L10-specific checks dropped.
- Audit of every remaining pipeline: the ones left (`--version | head -1`, `git show | sed | head -1`, display
  pipelines) feed a value or the log only; no pipeline STATUS decides a verdict.

R2-D6. **r1's chain A evidence the carry depends on was produced while r1 was already FAILED** (L12 failed at
06:18Z, L11 at 07:56Z; L6 finished 07:24Z, L7/L8 08:06Z, L9 later). r1 §6 says "independent legs continue"; those legs
ran under r1's frozen driver at r1's pin, unchanged. Nothing was re-run under r1.

R2-D7. **Documentation in the pin.** `GATE_PIN2` adds the known-limitations item "an optimal solve is first-order
only" (hs025, hs033) (cbac2c19b) and the testing.md paragraph on the off-reference route (2552d53de).

## 5. M8 exit criteria

r1 §5 stands, with: criterion 3 (examples in CI, two consecutive greens on one head) → L12 of r2; criterion 13 (close
gate green) → this gate; criterion 12 (documentation) also covers the first-order-only item (R2-D7).

## 6. Failure protocol (as r1 §6, renamed)
- A FAIL leg is DONE with VERDICT FAIL; independent legs continue; SUMMARY marks the gate FAILED. A FAIL freezes r2 as
  a record (its evidence archived as is), and a successor r3 is re-derived on the final range.
- A CANDIDATE is re-run ALONE with the printed command and recorded with `run-gate.sh resolve <leg> PASS|FAIL "<what
  the solo run showed>"`; a deviation that reproduces solo is a FAIL.
- An interrupted leg has no DONE; re-running the driver resumes it (from-empty build directories refuse until moved
  aside; an L11 slice without its `.rc` is moved to `.partial-<t>` and re-run).
- L0 may be re-run after a fix that touches nothing frozen. A carried leg found broken (manifest mismatch) is a FAIL of
  the gate, not something r2 can repair.

## 7. After green (SUMMARY: every run leg PASS or RECORDED, every carried leg verified; L14 last)
1. Baseline promotion (r1 §3.1, unchanged content): r1's carried `L9/walk_census.csv` becomes
   `bench/baselines/2026-12-v0.2.0-corpus/walk_baseline.csv`, in one commit on the release branch naming this
   declaration and r1's L9 evidence path.
2. Evidence: archive BOTH `2026-12-m8-close-gate-r1` (as is) and `2026-12-m8-close-gate-r2` deterministically
   (docs/evidence/README.md command), sha256 each, MANIFEST.tsv rows (class private: both carry SNOPT rows; r2 cites
   r1's for L6–L10).
3. Docs left over: CHANGELOG consolidation; the close page (r1 §5 table, r1 D2 list, the golden-rig drop, the HB-3
   move, R2-D1 to R2-D7).
4. hven-bench: one PR `hven-v020-api` → main for the owner (r1 §7.4).
5. Merges as r1 §7.5, then BOTH freeze commits (`m8-close-gate-r1`, a record; `m8-close-gate-r2`), each docs-only.
   Then fast-forward `m8`, then PR to `main`; the owner merges.
6. Tag `v0.2.0` on main's merge commit; `run-gate.sh record-tag <tag-commit> <m8-head>` (L14, against `GATE_PIN2`);
   `scripts/check_patch_compat.sh v0.2.0 <build>` with the real tag.
7. Cleanup: as r1 §7.7, plus `gate-r2/work` and `gate-r2/rehearsal-r2/` scratch.

## 8. Frozen files (sha256, paths relative to the gate directory `gate-r2/`; L0 verifies each)
```
FROZEN 04e366071eafed9bf086e84085a68b8237b8adc5a6ec34b0df83f88a5980cc1c  run-gate.sh
FROZEN f313b558b1ed8bc3494c6ab823443828514e9add0639348b62e1d0a3c514067f  lib/gatelib.py
FROZEN 7e2b88b7625177d88c1cdfc14144a7d71758ab98ea257e4a4a60e164646c52c3  ref/l9-expected.csv
FROZEN 8308ebe6c476a81107188690c72e469d5faac9b5b9fd57f95df24e2d03b852d2  ref/l9-tiers.txt
FROZEN 5a706e086c960cb84f31495bb0988d4648c7f84b6c78817b9e69cbd85c8e69fd  ref/l9-movers.txt
FROZEN cbbc287f8230a11728c253cdcf614978b41644731ceb22a1ca514c2f5537f0b2  ref/u0-replay-cells.txt
FROZEN f54d5d356da89d49363444bfd39d07f3d788b2f16e31342903c0b9f82431b5c7  ref/fixres.sha256
FROZEN 48ed4ae4eb09b9f08a0fc1bb4baf915b6f6999f6b41153ee9077dd951043b466  ref/l10-sapi-h.sha256
FROZEN 58f61d9661129b19a980cc3ee3510307e9281ec30e6984a23d440cd4de3aa62d  ref/l10-sapi-b.sha256
FROZEN e75ceb7a4fb3bf56ef90a3c22cbac189b4a04001acca8d3009422e60b79e4b7f  ref/sapi/base-ipm.csv
FROZEN b3d3e4353689b242061c427b2c96f7384cad6aeebe29adb358a9056ee0e3eda8  ref/sapi/base-ssn.csv
FROZEN da0149250810badc2cd7e74f6a5e3d4c4b8ac25607fe4388d86f825f866c918c  ref/sapi/base-walk.csv
FROZEN 18044f6684637f4d5c05874551bf7d5c5b6272b2f5c0825ca49969f51e6aa884  ref/sapi/compare-kit.txt
FROZEN d246460ba6f58ab6d46c21631e3ad8ed31006b53aa5e3b7cc52d5cb39f91e965  ref/sapi/declared-missing-38.txt
FROZEN 9a71c0183c203492b397388a3350721f46410c649b743c7a8380284c19029b28  ref/sapi/head-interior.csv
FROZEN 240607a19e150ea2da24c140d3040d27cfdbe875b47dac210400c5918962efb1  ref/sapi/head-ipm.csv
FROZEN 9b6abc2305c98a8fd3d48a1b04e4ae9562321da4112f3fc6dbe191011f59e218  ref/sapi/head-ssn.csv
FROZEN 02b5057ba8e6915f17b4e157eae7b5f56076533f3fd1766f5eee155467d4a7c3  ref/sapi/head-walk.csv
FROZEN 86220223174fb50376c5007b286909f1be5b7baa7942c2e0737cc2ca1db093e3  ref/l11-roster-hs.txt
FROZEN 69d97cb98ea053d0bb03367fce59675960c90beaac33d1456b0c6e91643e8fc4  ref/l11-roster-cutest.txt
FROZEN f2d727e939c140f049035066f675a94486b944d86b2364500577cb46851081a3  ref/l11-reference-failures.txt
FROZEN f8e8f0547598b59379130bdf87b0ceac8074f57962556cb5c859d60183a0f9cb  ref/carried-r1.sha256
```

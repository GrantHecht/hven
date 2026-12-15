# M8 close gate (hven v0.2.0), declaration r1

GATE_PIN=6fa60cf3dd176082f66acdaefa7df986b31df94c

Status: FINAL TEXT, frozen by the FREEZE commit that adds this file at
`docs/notes/2026-12-m8-close-gate-declaration-r1.md`. That commit's only parent is `GATE_PIN`: the declaration names
its own parent. The line above is the one place the pin is set. Every other mention of it below means that value.
The driver reads it from the committed file and refuses if the line is missing, duplicated or not 40 hex.

Form: the M6/M7 recipe (a frozen declaration; legs run once; a failure freezes r1 and a successor r2 is re-derived) plus
the C622 rules (spikes, rehearsal, a fail-closed harness, premise tags). One departure is disclosed in section 4 (D1).
Ledger: rulings C1173 (Q1 to Q12); P1 C1179; spikes C1201, C1204 to C1213. Draft: `gate-draft/DECLARATION-M8-CLOSE-r1.DRAFT.md`.

Premise tags: [V:x] verified by a reading or a recorded run, x being the source; [A] assumed; [S:x] measured by spike x.
Every [U→S-x] of the draft is now resolved.

## 0. Preconditions (all met before the freeze unless marked)

| # | precondition | state |
|---|---|---|
| P1 | API step 15, the v0.2.0 ABI manifest, the CHANGELOG heading and the version-agreement test land before the freeze | MET at `c0ff1bcd2` [V:C1179]. Then one docs-only batch on `m8-api-round` gives `GATE_PIN`. L0 refuses unless `src/` and `include/` at `GATE_PIN` equal `c0ff1bcd2`'s. It lists every other changed path. If any path under `bench/ tests/ scripts/ cmake/ CMakeLists.txt` changed, it stops until the owner acknowledges that exact list (`--ack-nonlib-diff <sha256>`), because the predictions in L2, L6 and L9 assume those trees too. |
| P2 | Spikes run, movers attributed and ruled | MET. S-CEN [S:C1207, C1210, C1213]; S-API [S:C1204, C1205, C1208, C1212]. |
| P3 | hven-bench ready | MET at `hven-v020-api` `0f1af9bbc` [V:C1201]. Branch state: rstb-cert-fixes merged in at 14a32a1; pin c0ff1bcd2; pytest under a lane hold 2157 passed, 21 skipped, 0 failed; 5-problem rehearsal with fail-closed cases. **Before L0 (settler):** one commit on `hven-v020-api` that moves the pin `c0ff1bcd2 → GATE_PIN` (a `cmake/hven_pin.cmake` MOVED entry and the `hven_pin_sha` of `sets/hs-27.json` and `sets/cutest-nlp.json`; `tests/test_i19.py` only if it names the sha). L0 accepts no other change on that branch since `0f1af9bbc`, and requires `lanes/` to be unchanged. |
| P4 | Replay references archived before the freeze | MET. `fixres/s12a` and `fixres/c7` from the API round are copied into the gate directory under `ref/` and listed with their sha256 (`ref/fixres.sha256`). They go into the gate's evidence directory. |
| P5 | CI | Not a precondition. It is leg L12, two consecutive green attempts on `GATE_PIN`. The green run at `c0ff1bcd2` (C1189) is a different sha and does not count. |

## 1. Pin, freeze, files

- `GATE_PIN`: the head of `m8-api-round` after the docs-only batch. Library code equals `c0ff1bcd2`, which equals
  `304d37804` in src/include/bench/scripts/cmake [V: git diff].
- FREEZE: a commit whose only parent is `GATE_PIN` and which adds only this file, on a new branch
  `m8-close-gate-r1`. It is pushed to origin only after L12 is recorded. The ci workflow runs on `pull_request` with
  `cancel-in-progress` on the PR ref, so a push to `m8-api-round` while the L12 re-run is in flight would cancel that
  re-run. A branch with no PR triggers nothing. At release the FREEZE commit is merged into the release branch
  (docs only, inside L14's allowance).
- Frozen files (section 8): the driver `run-gate.sh`, its helper `lib/gatelib.py`, and the reference files under `ref/`.
  L0 checks every hash listed there against the gate directory `/home/ghecht/hvb-data/tmp/v020-close/gate/`.
- Evidence directory: `$HVB_DATA/evidence-archive/2026-12-m8-close-gate-r1/` (one subdirectory per leg, plus
  `SUMMARY.txt`). Build trees and clones go in `gate/work/` (scratch, removed at cleanup). The L10 kit store is
  `$HVB_DATA/stores/2026-12-v020-gate-r1-l10/` (immutable; referenced by path). After the gate the evidence directory
  is archived deterministically, with the docs/evidence/README.md command, as
  `2026-12-m8-close-gate-r1.tar.zst`, and gets a MANIFEST.tsv row (path
  `docs/notes/data/2026-12-m8-close-gate-r1`, class **private** because L11 carries SNOPT rows, `on_origin_main`
  `no`). That row lands in a post-gate docs commit.
- Box: every box action is `~/.local/bin/box-lane -- setsid -w …`. `--exclusive` is used only for the L9 T2 cells,
  the L10 exclusive tier and all of L11. `MKL_NUM_THREADS=1` throughout.
- Order: L0, then two chains that may run at the same time:
  - chain A: L1 → L2 L3 L5 L6 L7 L8 → L9, with L4 anywhere after L0;
  - chain B: L10 → L11.

  L12 (GitHub) and L13 (Mac) run off-box in parallel. L14 runs at the tag. Exclusive holds serialize through
  box-lane's turnstile.

## 2. Legs

Run forms: "lane" is one `box-lane` hold of 4 physical cores; "excl" is `--exclusive`. Durations are box estimates
from the spikes and the API-round verify. They are informational.

| leg | command (driver function) | asserts, against | run form | duration | premises |
|---|---|---|---|---|---|
| L0 pre-flight | `run-gate.sh --freeze F preflight` | Every check fails closed and all of them are reported. The freeze shape (parent = `GATE_PIN`, one file, byte-equal to the gate copy). Frozen hashes. src/include equal `c0ff1bcd2`; the non-library diff is listed and acknowledged. m8 `bcf77d151` is an ancestor. Baseline blobs at the pin: census `a78d6c4c…`, interior `a2dcac30…`. The committed manifest `v0.2.0.txt` is present and no tag `v0.2.0` exists. A fresh build clone at the pin: clean, submodules at their recorded commits, describe names the pin and is not dirty. hven-bench as in P3, and the expected kit build id computed. Toolchain stamp: clang 22.1.8-4.fc44, g++ 16.2.1-3, cmake 4.3.0, ninja 1.13.2, MKL latest = 2026.2, venv Python 3.13.12. The decoded CUTEst manifest. The HOLDOUT guard over the kit corpora, the 27 replay cells, the 57 census cells, the 88 fixture names and `decoded/`. Declared counts: 27, 42/3/12 = 57, 7 movers, 88, 11 interior cells, 284 kit cells. S-API stores unchanged (sha256). Free space ≥ 40 GB. 20 falsifiers: the comparers, the classifiers and the HOLDOUT guard are fed bad input and must fail. The census slice wrapper is fed a failing stub binary and must write no row. hven-bench pytest inside a lane hold: 0 failed. | lane (pytest only), no solves | ~20 min | toolchain = the API-round verify [V: part33 logs; s-cen/s-api PROVENANCE] |
| L1 builds from empty | three `cmake -G Ninja -DHVEN_FP_MODE=SAFER_FAST -DCMAKE_CXX_COMPILER=/usr/bin/clang++ -DHVEN_BUILD_TESTS=ON -DHVEN_BUILD_BENCH=ON -DHVEN_BUILD_EXAMPLES=ON` trees in a clean clone at the pin: Release reference, Release off-reference (`-DHVEN_TEST_ROUTE_REFERENCE_DISPATCH=OFF`), Debug reference | rc 0. Reference configures print `-> REFERENCE (route pins asserted)`; off-reference prints `forced OFF`. Align 32. Every `hven_sqp_corpus` carries the describe stamp of the pin, not dirty. The builds leave the clone clean. | 3 lane holds (two lanes at once) | ~1–1.5 h wall | from-empty builds at this library code: S-CEN, S-API (bench target) [S]; full trees [A] |
| L2 suites | `ctest -j$BOX_LANE_JOBS --no-tests=error --output-on-failure`, absolute TMPDIR, each tree | exactly `100% tests passed, 0 tests failed out of 4828` (Rel ref), `4828` (Rel off-ref), `4827` (Debug) | 3 lane holds | Rel ~3 min, Debug ~17 min | [V:C1179, part33 logs at c0ff1bcd2] |
| L3 examples | `build-rel-ref/examples/hven_example_*` | 10 found, 10 rc 0 | lane | min | [V: part33] |
| L4 install smoke + export | `scripts/check_install_smoke.sh` ×3, the CI's variants: GNU front end; `-DCMAKE_CXX_COMPILER=clang++`; clang + `-DHVEN_MKL_THREADING=sequential` (+ `MKL threading layer = sequential`, consumer without libiomp5); `scripts/check_export_contract.sh <hvenTargets.cmake> linux 32` | three PASSED, sequential checks, align 32, export contract OK | 3 lane holds | ~30–45 min | [V: part33 verify; CI yml] |
| L5 patch compatibility | in a second clone at the pin with a **clone-local** tag `v0.2.0`: `check_patch_compat.sh v0.2.0 <build-rel-ref>`; `tests/compat/test_patch_surface.sh scripts/check_patch_surface.sh` | rc 0. The output says `== base manifest: the committed …` (the literal tag name makes it read the committed manifest, C1179) and `is patch-compatible`. Surface self-test passes. | lane | ~20–30 min | [V: C1179, a scratch-clone tag at c0ff1bcd2 PASS; mutated manifest FAIL] |
| L6 QP oracle replay | `build-rel-ref/tests/qp/hven_qp_oracle_replay <fixture> <dir> base` over the 88 fixtures at the pin | 88 result sets. Byte-identical to `ref/fixres-s12a` with `wall*` and `cert_second_order` lines removed, AND to `ref/fixres-c7` with only `wall*` removed: 88/0 and 88/0. | lane (serial) | ~10 min | [V: part33 at c0ff1bcd2: 88/0 vs s12a, 88/0 full-key vs c7] |
| L7 27-cell replay ×3 engines | BASE `bcf77d151` built from empty in a clean clone (bench target only, the S-API recipe); HEAD = the L1 Release-ref `hven_sqp_corpus`; walk/ssn/ipm, three processes pinned to three physical cores; the cells from `ref/u0-replay-cells.txt` (sha256 `cbbc287f…`) | `compare_replay.py` (pin copy) with no gate: 27×75 per engine, **0 differences**. Also gate-HEAD = S-API HEAD rows and gate-BASE = S-API BASE rows (0). | 1 lane build + 2 lane holds | ~20 min | [S: S-API part 1, 0/0/0] |
| L8 interior leg | HEAD `--engine interior` on the 11 cells of the baseline's own invocation line, one pinned process | `compare_replay.py` against `bench/baselines/2026-11-m8-ap5-gs-ipm-leg/interior_baseline.csv` **at the pin**: 0 differences (43 rows × 30 columns). Also = S-API part 2 rows. | lane | ~1 min | [S: S-API part 2] |
| L9 57-cell walk census | per-cell `taskset -c <core> hven_sqp_corpus --engine walk --cells <c> --csv <row>` with the L1 Release-ref binary, sliced per hold. T1 (42 cells) 4-wide, one lane hold. T2 solo, one excl hold per cell: f7_n2000_path_neutral, f7_n2000_path_corrupted, f7_n10000_path_physics. T3 (12 dnf cells) 4-wide at the full budget, 3 lane holds. Then `scripts/run_walk_census.sh --baseline <pin baseline>` merges, scores and stamps (resume path). The tier lists must equal the runner's own `--dry-run` from the pin baseline. | Section 3.1. Baseline = `git show $GATE_PIN:bench/baselines/2026-10-m7-close-corpus/walk_baseline.csv`, never a working-tree copy. Comparator: the pin's `scripts/census_compare.py --residual-gate 1e-5`, against (a) the EXPECTED file (pin baseline with the 7 declared rows replaced by the S-CEN rows) and (b) the pin baseline. The declared-mover check is `lib/gatelib.py l9`. | lane + 3 excl + 3 lane | ~6–7 h (about 2 h of it excl) | [S: S-CEN + bisect, C1210/C1213] |
| L10 kit TRAIN identity | hven-bench `hven-v020-api` with the pin moved. Round `2026-12-v020-gate-r1-l10`, one arm G = `GATE_PIN`, member 0, train-238@1 + nlp-46@1, labels default + sqp-qn, 284 cells. `hvb check / build / mode / run` (co-run slices, then exclusive slices) `/ verify / status` | Section 3.2. Stamp trap: build id = the one L0 computed; BUILD.json sha = `GATE_PIN`; the pin literal is in the lane binary; prefix `HVEN_PIN.txt` = `GATE_PIN`. 284 rows, 0 exception rows, `COMPLETE run_verdict=0 audit=0 error=0`. Every part stamps `hven.pin.sha: GATE_PIN`. | lane + excl (nlp-46's 10 exclusive problems × 2 labels) | ~2–2.5 h | [S: S-API part 3 + solo confirm C1208] |
| L11 suite v1 end-to-end | in hven-bench: `scripts/build_hven_pin.sh` (prefix at `GATE_PIN`); `./configure.sh && cmake --build build`; `.scratch/h3/decoded` → `$HVB_DATA/decoded/cutest` (the manifested dir; a symlink in an ignored path); then per set × lane `runners/run_serial.py --problem-set {hs: --budget-wall-s 600, cutest: 300} --lanes {hven-ipm,hven-sqp,ipopt,snopt} --options default` (TRAIN) | Each of 8 (HS-only: 4) runs: rc 0 (run_serial exits 4 on any exception or error row); rows = roster (hs 22 = 21 TRAIN of hs-27 v2 + hs071; cutest 23 TRAIN of cutest-nlp-35 v2); every row TRAIN; schema v1 header; rows stamp `GATE_PIN`. All three lane binaries must exist: an absent external lane would be skipped silently. The outcome table is informational, private, with no bar. | excl, one hold per set × lane | full ~4–6 h; HS-only ~1 h | the IPOPT link fix d371f06 has never run for real [A]; run_serial at this branch has never run for real since rstb-cert-fixes [A]; roster 22 [V: roster.cpp hs071 + hs-27 split] |
| L12 CI | `run-gate.sh record-ci` (gh, read-only) | The `pull_request` ci run on `GATE_PIN`: its last two attempts (1 = the push, 2 = the re-run) both `success`; job tables and runner CPUs recorded (or UNOBSERVED); m8 is an ancestor, so the PR merge tree = the pin tree | off-box | ~1.5 h each | — |
| L13 Mac lane | hven-mac: Release + Debug ctest at `GATE_PIN`, serial, `VECLIB_MAXIMUM_THREADS=1`, clean worktree; `run-gate.sh record-mac <file>` | The file names the pin; counts recorded as observed; anything not observed is UNOBSERVED. Verdict RECORDED (an observation, not a bar). | off-box | ~1–2 h | — |
| L14 tag tree | `run-gate.sh record-tag <tag-commit> <m8-head>` | `git diff --name-only GATE_PIN <tag>` lies only under `docs/`, `CHANGELOG.md`, `proofs/`. The tag commit's tree = the m8 head tree. | read-only | min | — |

Dropped or moved: the three-seam golden-rig leg is dropped (Q5; its adapters have not compiled since ~2026-11-18, C394;
the native seam runs inside L2). Criterion 7 (HB-3) moves to M8.5 (Q6). L11 is kept; the owner may cut it to HS at
launch with `--l11-scope hs`, which is recorded and fixed for resumes (Q7).

## 3. Predicted movers, with attributions

### 3.1 L9 census (57 cells; S-CEN at 304d37804, the same library code; every co-run mover confirmed solo, C1213)
Columns 1–6 are unchanged. Predicted values: status, factorizations, qp_minors, escapes, qp_subproblems, qp_fact_per_qp,
kkt_residual.

| cell | moves | predicted | attribution (final, C1213) |
|---|---|---|---|
| f7_n1000_path_corrupted | factorizations, minors, subproblems, fact_per_qp, residual | Optimal,3473,4251,0,3,3471;1;1,8.699695857e-12 | 29828 → 3590 at PF-1 `e55cecde` (the CEN-R1 fix; declared in DN-3 r5 / dense-gate r2, never promoted); 3590 → 3587 at QPC-C1 `191b6d310`; 3587 → 3473 at `4e4100ac7` (merge of PR #37 qp-degen, the D1 cycle-proofing, C912); probes in `s-cen/analysis/bisect/out/stage3.txt` |
| f7_n2000_path_corrupted | factorizations, fact_per_qp (QP2 20001 → 19928) | WorkLimit,59672,60000,0,3,19872;19928;19872,9.843817033e-02 | `4e4100ac7` (same boundary, adc90f02a → 4e4100ac7, solo, stage4). Same stop, same point. |
| f7_n5000_path_physics | factorizations +4, minors +189, residual | Optimal,37,5559,0,2,18;19,9.261751366e-10 | UNATTRIBUTED within `c41c759fa..83a595f93` (already NEW at 83a595f93, so not PF-4; candidates kOptimal 1× f27d07f67, WA-1 48e1eeae2, I17, TU-0, I18). No further bisect before the tag (C1210). |
| f7_n5000_path_activity | factorizations +4, minors +190, residual | Optimal,178,8404,0,2,159;19,2.723824779e-09 | as above |
| f7_n800_path_neutral | kkt_residual only (within the gate) | Optimal,9637,10822,0,4,1;9634;1;1,1.874360667e-10 | PF-4 (OLD at 83a595f93, NEW at 5c19d71d9; batched K0 solves 61d43d7d6/5c19d71d9, C459) |
| f7_n800_path_corrupted | kkt_residual only (within the gate via the 1e-13 floor; relative 4.6e-5) | Optimal,14,2310,0,3,12;1;1,8.378704685e-12 | PF-4, as above |
| f7_n800_path_warm | kkt_residual only (within the gate) | Optimal,2,6,0,2,1;1,4.212493600e-10 | PF-4 (declared in PF-4's replay and runtime legs; confirmed by the bisect) |

Rule, per tier (`lib/gatelib.py l9`):
- T1 and T2: status and every counter exact. The 7 movers must equal the prediction; the 37 other terminating cells
  must equal the pin baseline.
- `kkt_residual`: byte equality first, otherwise |a−b| ≤ max(1e-5·max(|a|,|b|), 1e-13). Non-finite values never pass.
  A WITHIN-GATE line is listed and is not a failure.
- T3 and f7_n10000_path_physics (wall-dependent): status class only. dnf rows carry −1 sentinels. A change among
  dnf_* statuses, or a dnf cell that terminates, is a CANDIDATE, to be re-run alone at the full budget.

Verdicts:
- A T1 deviation is a CANDIDATE (co-run). The driver prints the exact `box-lane --exclusive` solo command; nothing fails
  automatically (CLAUDE.md section 7).
- A T2 non-dnf deviation was measured solo and is a FAIL.
- A missing or short row, a roster change, or a baseline mismatch outside the declared four is a FAIL.

No outcome regression is predicted: 42 Optimal, 2 WorkLimit and 13 dnf on both sides. Factorizations fall 13.6 % overall
(−65 excluding n1000_corrupted), minors rise by 379 excluding n1000_corrupted [S: C1210].

**Promotion (declared event, after green):** the gate's 57 merged rows (`L9/walk_census.csv`) become
`bench/baselines/2026-12-v0.2.0-corpus/walk_baseline.csv`. The U0 and M7-close baselines are untouched. This is one
post-gate commit on the release branch by the settler, after SUMMARY shows L9 PASS and before the merge to m8. It
carries this declaration's name and the L9 evidence path. When bench/ moves to hven-bench after the tag, the
directory moves with it (Q3).

### 3.2 L10 kit (284 cells; predicted = the S-API arm-H rows, store `2026-12-sapi-h`, hven c0ff1bcd2, harness 0f1af9b)
- **Against arm H: zero movers.**
  - Exact: every results column outside the gate, `options_digest` included (same library code, same dump text), and
    every `counters-hven-sqp.csv` side counter (`--no-map`; both files use 0.2.0 naming), on all 274 non-deadline cells.
  - Residual class: at the comparer's built-in gate (1e-5 relative, 1e-13 absolute).
  - The 10 `dnf_wall` cells are compared on status only; their rows are null by construction. They are MSS2/default,
    MSS3, READING8, TAX213322 and TAX53322 under both labels, and BIGBANK/sqp-qn. All are nlp-46 exclusive problems,
    run solo with the full 300 s budget.
  - Wall columns are informational.
- **Expected movers against the pre-round arm B (bcf77d151), already in the H rows** (the classification of C1205,
  reproduced as a consistency check: the B-vs-G mover sets must equal the S-API B-vs-H sets):
  - class (c), e6209fdc7 (the SQP's reported complementarity/stationarity at wrong-signed bound multipliers), on
    `kkt_complementarity`/`kkt_stationarity`:
    - default label: BIGBANK, BRITGAS, DALLASM, YORKNET, CRESC4, HS99EXP, SPANHYD;
    - sqp-qn label: DALLASM, STEENBRB, STEENBRC, STEENBRG, DEMBO7, SPANHYD;
    - sub-gate: STEENBRD and STEENBRE (sqp-qn), MESH ×2, MISTAKE;
    - judgement: BIGBANK/default OPTIMAL_REJECTED → OPTIMAL.
  - **The FMA-contraction cells**, 2fdf16d9d (API step 9b) changed codegen, not source arithmetic (C1212). Both
    reproduce H's values deterministically (co-run plus two solo attempts per arm, C1208):
    - STEENBRE/default: 112 majors, 27920 factorizations, same local minimum, objective differs from B by 1.6e-11;
    - STEENBRD/default: identical NLP path; eqp_polish_steps 17586, perturb_activations 186.
  - Class (a) renames and the 38 declared-missing side columns (`ref/sapi/declared-missing-38.txt`); class (f)
    options_digest.
  - No class (d)/(e) mover was observed.
- **Kit build id.** `build_id = sha256(hven_sha, recipe, HEAD:lanes tree, compiler line)[:16]`, so it changes with the
  pin sha even though only docs differ (c0ff1bcd2 gave 4f99e3537675f3c9). L0 computes the expected id for `GATE_PIN`
  with the harness's own `build_id()`. It reproduces 4f99e3537675f3c9 for c0ff1bcd2 [V: rehearsal]. L10's stamp trap
  requires exactly that id, the BUILD.json sha `GATE_PIN`, the `GATE_PIN` literal inside the lane binary and the
  prefix `HVEN_PIN.txt`. The lanes tree is required unchanged from `0f1af9bbc` (L0), so the sha is the only input
  that moves.
- **Deviation rules.**
  - A deviation on a co-run (pool) cell, or on a cell that is dnf_wall on one side, is a CANDIDATE, re-run alone (the
    S-API solo template).
  - A deviation on an exclusive-tier non-wall cell is a FAIL.
  - Any comparer refusal or roster change is a FAIL.
- **Seed.** These rows become the v0.2.0 TRAIN seed (Q12, member 0). The ensemble is re-derived at the M8.5 start.

### 3.3 L7 / L8: zero differences predicted (S-API parts 1–2, BASE bcf77d151 vs c0ff1bcd2: walk, ssn, ipm 27×75 each, interior 43×30)
A difference measured under co-run is a CANDIDATE: residual-only (re-read through the 1e-5 gate) or counter; the driver
prints the solo command. Rows must be 27 (L7) or equal the baseline's count (L8), with no error rows. A tool failure is
a FAIL.

### 3.4 Wall-clock: informational everywhere; nothing in this gate is a quotable timing.

## 4. Disclosures

D1. **Spike first, then freeze: a departure from C622 rule 1 (predict before measuring).** The gate's cells are the
spikes' cells. Every prediction in section 3 is a measured row from S-CEN or S-API, ruled before the freeze (Q2, the
M7-r3 form). The spikes earn no gate credit. The gate re-measures every cell once, at the pin, under this declaration.

D2. **CEN-R3 lapse.** The census baseline was last re-derived at B3 (`90b553b60`, 2026-11-02). Census movers declared
since then (PF-1 C253; DN-3 r5 I2; dense-gate r2 I2 C344) were never promoted into the file. Walk-touching landings
followed that had no census of their own. Their movers were first seen in another round's reference arm (RF-1 r3 C′,
2026-11-22) or not until S-CEN. The list below is verbatim from the S-CEN attribution (C1210):

(a) Nov 14–22. Movers f7_n5000_path_physics and _activity, f7_n800_path_neutral and _corrupted, and the residual digits
of f7_n1000_path_corrupted. These were recorded as pre-existing by RF-1 r3 and QPC N3 and were never attributed:
- zero-step abb9523a2 (C365)
- kOptimal 1× f27d07f67 (C367) and kopt-1x-r2 (C392)
- AP-5 G2–G7 (C348–C370)
- TR-A–E (C378–C385)
- GL-0 (C404)
- sparse-equil-v4 c71c0a7d9 (C410)
- WA-1 48e1eeae2 (C425)
- I17 331b31837 (C439)
- TU-0 8281d7595 (C448)
- I18 83a595f93 (C454)
- integ1, PF-4 + TR-S1 + AP-4: 0ee37c2ca (C459). PF-4 declared the f7_n800_path_warm residual mover in its replay and runtime legs only, not in a census.
- integ2 / PF-5 692727dc8 (C473)

(b) After the QPC base 99712ec32. Movers f7_n1000_path_corrupted (3590→3473) and f7_n2000_path_corrupted (QP2 20001→19928):
- QPC-C1 alone 191b6d310 (C670; the census was taken on QPC-full only)
- polish OOB fix f02e11035 (C681)
- QP code with options off, including the QPD rider N4 production change, + ainf-fix c1c28d6a5 (C816)
- QPC-S b1b986122 (C823)
- false-opt 0df64eaf3 (C825)
- SSN start-price 10a16aa4d (C835)
- QP harness cc6717b33 (C838)
- stat-guard 1b76fffac (C843)
- restoration c78af6c22 (C849) and b830743c1 (C852)
- exact-step options off 62caaed55 (C855)
- row-accuracy cap off 5aded0a55 (C864)
- terminal certificate stage A 4f1cf3269 (C889)
- Farkas unbounded columns 605befac8 (C892)
- restoration trigger c28a08271 (C898)
- terminal certificate enforced / kInexact adc90f02a (C905)
- D1 cycle-proofing 4e4100ac7 (C912)
- fallback removal 6a1e7beaa (C929)
- the API round, including Farkas exact recheck a94623aab (C1084) and e6209fdc7 (C1057)
- S0 through 304d37804 (C1141–C1171)

Final attributions after the solo confirm and bisect (C1213):
- n1000_corrupted: PF-1 e55cecde, then QPC-C1 191b6d310 (3590→3587), then 4e4100ac7 (3587→3473). The bisect places
  its residual digits at the same boundaries, not in group (a) as the verbatim list says.
- n2000_corrupted: 4e4100ac7.
- n800 ×3: PF-4.
- n5000 ×2: UNATTRIBUTED within c41c759fa..83a595f93.

Paid for by S-CEN attribution, with bisects only for non-deadline status losses (Q4). None occurred.

D3. **The spikes read two inputs from a working tree, not the pin.**
- S-CEN compared against `/home/ghecht/Projects/hven/bench/baselines/…/walk_baseline.csv` from the main checkout,
  which is on branch m7. That is a pre-B3 copy: two rows MaxIter where the pin's file says WorkLimit. It reported 8
  mismatches where the pin baseline gives 4 plus 3 within the gate (C1210). Tiering was unaffected: tiers do not
  depend on non-dnf status.
- S-API read the 27-cell list from the same m7 working tree. Its content was verified by sha256 `cbbc287f…`, which is
  why it is not a finding.

The gate reads both baselines with `git show $GATE_PIN:` and verifies their blob ids. The cell list is a frozen
reference file checked by sha256.

D4. **The FMA change (C1212): accept and declare.** API step 9b (2fdf16d9d) replaced `band_repick()` with
`perturb_near_ties()`. A product that was used twice became a product used once. Under SAFER_FAST
(`-ffp-contract=fast`, `-march=native`) clang now fuses it (`vfnmadd213sd`). The near-tie band test therefore decides
membership at sub-ulp resolution differently. This was confirmed causal: head plus a rounding barrier reproduces arm B
exactly on both cells.

Effect, measured on the 284 kit cells: STEENBRE/default and STEENBRD/default only. Same minima. Neither rounding is
better.

Consequences:
- The step-9b claim "no behaviour change on any default solve / same arithmetic, same order", and the round's identity
  claims from 9b on, are footnoted in the CHANGELOG and known-limitations (docs batch).
- Pre-9b pinned STEENBR values are re-derived.
- No source change.

Registered for the QP-engine rework (v0.2.3):
- the near-tie band needs a floating-point resolution floor;
- a rule: an "arithmetic-neutral" refactor in a fast-math TU must show an object diff of the touched functions (count
  of fused ops).

D5. **Spike binaries versus gate binaries.**
- S-CEN ran `304d37804` built with `HVEN_BUILD_TESTS=OFF`. S-API ran c0ff1bcd2 the same way. The gate's L7/L8/L9
  binary is the L1 Release-ref tree (`TESTS=ON`) at `GATE_PIN`.
- The library code is identical (L0). The reference-dispatch option is a tests-only setting (`tests/CMakeLists.txt`)
  and does not touch the bench target.
- L7 checks gate-HEAD rows against S-API HEAD rows (27×3 cells) as a direct check that the binaries behave the same.

D6. **Census widths 4/4 versus the M7 gate's 6/5.** This is a consequence of the two-lane box (a lane is 4 physical
cores). It was declared in the S-CEN protocol header and is carried here in `L9/PROTOCOL.txt`.

D7. **The draft's "t10b control" for L7 is not carried.** No t10b control was defined in the draft or run in S-API.
The only in-tree t10b artifact is an ipm-arm baseline of M6 W1. The owner may add it before the freeze. As written, L7
is BASE-vs-HEAD plus the S-API cross-check.

D8. **Harness environment.**
- The kit and the comparers run from the venv
  `/home/ghecht/hvb-data/tmp/v020-close/bench-update/venv` (the S-API one). `bench-update/` is removed only after the
  gate (H7).
- L11 creates `.scratch/h3/decoded` in the hven-bench worktree as a symlink to the manifested
  `$HVB_DATA/decoded/cutest`. That path is git-ignored. The worktree had no decoded directory, and run_serial resolves
  problems there.

## 5. M8 exit criteria (brief 2026-11-m8-brief.md §3, amended by C924), at the freeze

| # | verdict | evidence |
|---|---|---|
| 1 examples + friction dispositioned | MET | EX-1 C197; AP-1 C202/C204; the G-API approval line has not been located [C# unknown] |
| 2 break = one declared event + guide | MET. AP-2 B1–B8 (C220…C244; replay 27 EXACT ×3 per B-step). The final API round (C924): the 27-cell NLP replay across it is now TAKEN, S-API part 1, 0 differences ×3 engines, and L7 repeats it. Kit level: 282/284 unchanged. The other 2 are the declared FMA cells (D4). The guide was amended by the owner to none (C201 Q1); `docs/migration-0.2.md` exists anyway | |
| 3 examples in CI, 3 lanes, via the install tree, 2 consecutive green on one head | PENDING → L12 | AP-3 C429; examples 01–10 |
| 4 small-dense round | MET | DN-0 C267; DN-1 N set C269; DN-3 flip C325 |
| 5 CEN-R1/CEN-R2 | MET. PF-1 discharged C447 (and in this gate's L9 the CEN-R1 cell is now 3473); PF-2 accepted at 1.14–1.34× C467 | |
| 6 M7 criterion 5 | MET: the escape-path target was RETIRED; 0 escapes on 134+22 rows; 5 deadline cells disclosed (C435). L9 re-asserts escapes = 0 on all 44 terminating census cells | |
| 7 harness complete for publication | MOVED to M8.5 with the comparison (Q6, C1173; the owner may veto). HB-3 not done (C509). HB-1 C306, HB-2 C311/C318, HB-4 C302; HB-5 status unknown | |
| 8 trace surfaces on v1 | MET: TR-1 C315; TR-A..E; M7-4 closed C385; M7-19 closed C381; TR-S1 C456 | |
| 9 tuned defaults by the TU-1 rule; labels | MET as read: TU-1/TU-3 declarations 31ffd74db; TU-3 no label (C538); QPC-C1 shipped by its rule (C670); I19-2a, RST-B and QPD ship nothing; the flip deferred (C939). The tuning-holdout report MOVED to M8.5 (C924) | |
| 10 holdout read | MOVED to M8.5 (C924) | |
| 11 comparison artifact | MOVED to M8.5 (C924 (4)) | |
| 12 documentation; AP-4 drift pin | MET subject to L2 (OptionsReference/HeaderDocs/CountersReference ctest). The docs batch carries the known-limitations update and the FMA footnote. The stale counters.md sizeof paragraph and the CHANGELOG consolidation are docs-only and may land after the gate (C1179) | |
| 13 carry dispositioned + close gate green | PENDING: this gate; the carry table goes to the close page. WX: Intel off-reference stays UNOBSERVED after 04d06081f (C481) unless L12 lands on Intel (recorded per attempt). CF-1-R1b/c and WX-R12 status unknown | |

Roadmap hard gates: presentation MET (8, 12); first-order MOVED to M9 (2026-08-31 amendment); comparison MOVED to M8.5
(C924). Open debt carried: the engine-level `QpInexactReason::kComplementarity` fixture (#17, C1179).

## 6. Failure protocol
- The driver never deletes rows. A FAIL leg is DONE with VERDICT FAIL. Independent legs continue; SUMMARY marks the
  gate FAILED.
- A FAIL freezes r1 as a record (evidence archived as is, `gates-run1/` style). The fix lands. A successor declaration
  r2 is **re-derived** on the final range: fresh pin, re-measured predictions for anything the fix can reach, and a
  new FREEZE. Nothing is re-run under r1.
- A CANDIDATE is not a failure. It is re-run ALONE with the command the driver printed (CLAUDE.md section 7). The
  outcome is recorded with `run-gate.sh resolve <leg> PASS|FAIL "<what the solo run showed>"`. A deviation that
  reproduces solo becomes a FAIL.
- An interrupted leg has no DONE. Re-running the driver resumes it:
  - census and kit rows already written are kept;
  - a from-empty build directory that exists refuses until moved aside (never reused);
  - an L11 slice without DONE is moved to `.partial-<t>`.
- L0 may be re-run after a fix that touches nothing frozen (it measures nothing). A fix that touches a frozen file
  means a successor declaration.

## 7. After green (SUMMARY: every leg PASS or RECORDED; L14 last)
1. Baseline promotion, by the settler, in one commit on the release branch: `bench/baselines/2026-12-v0.2.0-corpus/`
   (section 3.1), naming this declaration and the evidence path.
2. Evidence: archive `2026-12-m8-close-gate-r1` deterministically (docs/evidence/README.md command), sha256, and a
   MANIFEST.tsv row (class private), in a docs commit. The L10 store stays in `$HVB_DATA/stores`.
3. The docs left over (counters.md sizeof paragraph, CHANGELOG consolidation, close page with the section 5 table, the
   D2 list, the golden-rig drop and the HB-3 move): docs only.
4. hven-bench: one PR `hven-v020-api` → main for the owner to merge at his pace (Q11 as amended).
5. Merges: `mac/lean-glob-integrated` @ fa5d92dc2 and `mac/lean-qp-kernel` @ 9b016d595 (proofs only; C1199, C1203),
   plus `mac/design-departures-audit`, into the release branch. Then `m8-close-gate-r1` (FREEZE). Then fast-forward
   `m8`. Then PR to `main`; the owner merges.
6. Tag: `v0.2.0` on main's merge commit (owner or settler on his word). Then:
   - `run-gate.sh record-tag <tag-commit> <m8-head>` (L14);
   - in a Release build of the tag, `scripts/check_patch_compat.sh v0.2.0 <build>` with the real tag (it must say
     `== base manifest: the committed …`);
   - the version-agreement test is already in L2.
7. Cleanup:
   - remove scratch `v020-close/{hven-424270f7b,bench-update,s-cen,s-api}`, `gate/work`, the bisect builds
     4e4100ac7/adc90f02a and the diag hb-B/hb-H worktrees;
   - close PR #43/#16 as appropriate;
   - delete merged remote branches;
   - post-tag: delete the dead golden-rig adapters and make the CLAUDE.md section 1 edit (owner told).

## 8. Frozen files (sha256, paths relative to the gate directory; L0 verifies each)
```
FROZEN b8ed072655a6bd73f1ac316e326a1cab03543a416084fa35bceb1280c8221d15  run-gate.sh
FROZEN f5cb24b9ad8bb923ae57291adcf18f069ff0d0cdeda4b43bbad8c4ff340f6847  lib/gatelib.py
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
```

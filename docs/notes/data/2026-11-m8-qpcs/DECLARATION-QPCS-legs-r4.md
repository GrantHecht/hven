# DECLARATION-QPCS-legs-r4 -- successor to DECLARATION-QPCS-legs-r3 (base re-pin B' = f02e11035)

> Status: FROZEN 2026-11-30 at stage 1, as the successor to r3 (settler ruling: a pre-leg base re-pin). Docs only: no source edited,
> nothing run. This file is a DELTA. It supersedes `DECLARATION-QPCS-legs-r3.md` in exactly the respects listed in r4-1 to r4-6, and
> **in every other respect r3 governs unchanged** (arms' definitions other than B', corpora and counts, store names and roots, the 26
> witness names, positive controls, the two-stage freeze, every bar, every instrument spec, every STOP rule, the rehearsal case list
> and its expected rc values, the harness pin). `AMENDMENT-QPCS-M8.md` likewise stands; it is read through r4-4.
>
> Premise tags as r3: **[production]** = what m8 f02e11035 ships; **[offline]** = bench arms or stored rows; **[derived]** = from code
> reading or desk check.

## r4-0 Why a successor

r3 froze B' = 191b6d310. Before any leg ran, m8 moved to f02e11035, which adds the QP polish out-of-bounds fix (57502d406,
a3dea2253, f02e11035; src touched: `include/hven/detail/qp/walk/walk_engine.h`, `src/qp/walk/walk_engine.cpp`). The QPC-S code
(commits 1'-4') has been rebased onto f02e11035 with no conflicts; full ctest is green in Debug and Release on the rebased head.
r3-3 sends every change after freeze through a successor declaration, so this is r4. No leg row, rehearsal row, arm build or
BINARIES line existed under r3 (r4-5).

## r4-1 Supersession (the only changes)

1. **B' = m8 f02e11035** (r3-2 row `B'`/`B8`: was 191b6d310dfec4f845e07cb070d0137d2a02dfa1). The full 40-hex SHA is read with
   `git rev-parse f02e11035` and written into `runner-r3/BINARIES.txt` with B8's line. Store name remains `B8`.
2. **X', RDA', RDA'-on are rebuilt from the rebased head** (commits 1'-4' on f02e11035; X' = B' + 1'). Their SHAs, and B8's, are
   pinned in `runner-r3/BINARIES.txt` before any row, exactly as r3-2 specifies (BINARIES line contents, `build_r3.sh`, R-PIN).
   No binary built at any r3-era SHA (including 191b6d310 and the pre-rebase 1'-4') is used for any row.
3. **L0 computes "new" against B' = f02e11035** (r4-3).
4. **Every 191b6d310 base or comparison reference in r3 takes the r4 value of r4-4.**
5. **Production premise restated** (r4-2).

Directory names `legs-r3/`, `runner-r3/`, `compare-r3/`, `.scratch/legs-r3/` and store names `B8`, `X8`, `RD8`, `RD8ON` are
UNCHANGED (r3-2 refuses B-era names; r4 introduces no new name, so no row can be read under a name it was not taken for).

## r4-2 Production premise

[production] m8 f02e11035 ships QPC-C1 (converged refinement at the release re-admission) plus the polish fix (the terminal polish
adopts a pass EQP answer only on the face it was solved on), and **no data half**. C2 is absent; B = ff371b35e remains the C2-carrying
base of r3-0 and is not an arm. [derived] The AMENDMENT section 1.2 statements about the baseline (the five counter `+=` writes, the
`status = QpStatus::k...` multiset, no `CertificateRefusal` type, no `stationarity_witness.cpp`) hold at f02e11035: `git diff
191b6d310 f02e11035 -- src include` touches only `walk_engine.h` and `walk_engine.cpp` and adds or removes none of those tokens
(desk check by grep of the diff; confirmed mechanically by rehearsal case 30a, whose expected rc is unchanged).

## r4-3 L0 and the r3-5 new-test list

- The frozen r3-5 list of 69 names is **UNCHANGED**, byte for byte; `ctest_passset.py` embeds it verbatim (R-SELF) and is not
  changed by r4.
- L0's rule is unchanged in form: per build type, names(RDA') == names(B') union NEW exactly, NEW disjoint from names(B'), where B'
  is now f02e11035. "New" is therefore computed against B' = f02e11035, not 191b6d310.
- The polish fix's tests, added between 191b6d310 and f02e11035 (`git diff 191b6d310 f02e11035 -- tests`), are **base tests**, present
  in B' and in RDA', not members of NEW:
  - `QpPolishFace.ASameSizeAnswerFromAnotherFaceIsRefused`
  - `QpPolishFace.AnAnswerUnderOtherBoundStatesIsRefused`
  - `QpPolishFace.AnAnswerFromASmallerFaceGoesToStageTwo`
  - `WalkPolishStaleFace.Seed1002099EmptyFaceGainsOneRow`
  - `WalkPolishStaleFace.Seed136513FaceOfTwoGainsOneRow`
  - `WalkPolishStaleFace.Seed254806EmptyFaceGainsThreeRows`

  (That diff also changes `tests/qp/CMakeLists.txt`, `tests/qp/seam/test_qp_dense_arm.cpp` and `tests/qp/support/qp_engine_test_access.h`
  and adds `tests/qp/test_walk_polish_stale_face.cpp`; no other test names are added.)
- The r3-5 sentence "None of the 69 names exists at m8 191b6d310" is re-checked at f02e11035: [derived] by grep of `tests/` at
  f02e11035, no `TEST(`/`TEST_F(` line carries a name of the r3-5 list. The check is repeated as part of rehearsal case 29
  (COLLIDING branch) and L0 itself would report a collision as COLLIDING (STOP 9).

## r4-4 Every 191b6d310 reference in r3 and its r4 disposition

| # | r3 location | what it says | r4 value |
|---|---|---|---|
| 1 | header line 9 (premise tags) | "[production] = what m8 191b6d310 ships" | m8 f02e11035 (r4-2) |
| 2 | r3-0, line 14 | "QPC shipped C1 alone (m8 191b6d310)" | m8 f02e11035 ships C1 plus the polish fix, no data half (r4-2). The historical fact that the QPC landing commit is 191b6d310 stays true and is not re-written; it is no longer the arm |
| 3 | r3-2 table, row B', line 37 | B' = m8 191b6d310dfec4f845e07cb070d0137d2a02dfa1 | f02e11035 (full SHA from `git rev-parse`) (r4-1) |
| 4 | r3-4.6 `c2_static_guard.py`, line 203 | inputs: repo path, `191b6d310` (the base argument), commit under check | base argument = `f02e11035`. The instrument's spec text is otherwise unchanged; its own default or embedded base, if any, is f02e11035 and R-SELF pins its blob sha |
| 5 | r3-5 provenance, line 301 | "None of the 69 names exists at m8 191b6d310" | at f02e11035 (r4-3), same result |
| 6 | r3-8 case 30 intro, line 410 | mutant patches "applied to the named base SHA `191b6d310`" | base SHA `f02e11035`; patches are authored against f02e11035 and the case records base SHA + patch blob sha + resulting scratch SHA |
| 7 | case 30a (line 416) | 191b6d310 against itself, no flag, rc 0 | f02e11035 against itself, rc 0 |
| 8 | cases 30b-30k (lines 417-426) | base column 191b6d310; description of 30k "absent at 191b6d310" | base column f02e11035; effects and expected rc unchanged. 30b's benign rename and 30c's moved `status = QpStatus::kOptimal;` are placed in `walk_engine.cpp` as it stands at f02e11035; 30k's "absent at" reads f02e11035 (verified: `src/qp/walk/stationarity_witness.cpp` is absent there) |
| 9 | case 36 (line 432) | patches 36a-c, base 191b6d310 | base f02e11035, rc 2 each |
| 10 | case 37 (line 434) | patches 37a-b, base 191b6d310 | base f02e11035, rc 2 each |
| 11 | case 38 (line 436) | patch 38a, base 191b6d310 | base f02e11035, rc 2 |
| 12 | case 40 (lines 439-440) | `40a.argv` 191b6d310 against itself with `--require-src-change`; `40b-docs-only.patch` on base 191b6d310 | f02e11035 in both; rc 2 each |
| 13 | case 41 (line 443) | 41a and 41b, base 191b6d310, with `--require-src-change` | base f02e11035; 41b deletes a benign existing `src/` file carrying none of the checked tokens, chosen at f02e11035; rc 0 each |
| 14 | `guard-mutants/39a.argv`, `39b.argv` (case 39) | `0000000` unresolvable arguments | unchanged (no 191b6d310 in the case); the valid companion argument in each argv file is f02e11035 |

Line numbers in this section are those of r3 as frozen, before the pointer line was added at its top (add 2). The set below is the complete set of occurrences of the string `191b6d310` outside the header, r3-0, r3-2 and r3-5 sentences
above (grep of r3 at the freeze of r4: lines 9, 14, 37, 203, 301, 410, 416-426, 432, 434, 436, 439, 440, 443).

**References that stay as they are, and why.** (a) Case 31 and r3-4.8 name `7121e69a4` (the C640 L4 input pin, a qpcs-c3 commit), not
191b6d310; unchanged. (b) r3-1's supersession list (884ad4ffb, 8331d9cd2, 7cbfe0f4c, 37fc04c35, 7121e69a4) and r3-0's mention of
B = ff371b35e are historical citations of what was seen on the C2-carrying base; unchanged. (c) `AMENDMENT-QPCS-M8.md` cites 191b6d310
in its premise tags and section 0 (the QPC landing; historical, stays) and in section 1.2 as the guard baseline (lines 59-94) and
section 7 (line 343, "Rebased onto 191b6d310"). In section 1.2 it is a baseline to compute against: r4 reads it as f02e11035, per
r4-4 row 4 and r4-2. Section 7's rebase record is a historical record of what was built at that time and stays. The AMENDMENT file is
frozen and is not edited; this paragraph is the reading rule.

## r4-5 Disclosure: nothing superseded as evidence

No leg row, rehearsal row, arm build, BINARIES line or instrument commit existed under r3 (stage 2 had not begun), so r4
supersedes no evidence. The r3-1 disclosure (B-era rows on qpcs-c3 are NOT evidence for the QPC-S landing) stands unchanged. The
polish fix is a base change that applies equally to B', X', RDA' and RDA'-on; it is not an arm difference. L1 neutrality
(B8 vs X8, and L2 B8 vs RD8) is measured on the new base, so any effect the polish fix has on a cell is present on both sides of
every comparison and cannot appear as a difference. The pre-rebase 1'-4' commits are not evidence either; the rebased commits are.

## r4-6 Process

- Stage 1 of r3-3 is satisfied for r4 by the status line above (one settler commit). Stage 2 (instrument commit, rehearsal evidence,
  `INSTRUMENTS.txt` line, `preflight_leg.sh`) proceeds exactly as r3-3, with the r4-4 values; `legs-r3/rehearsal-<leg>.txt` headers
  additionally cite this file.
- r3-3 non-waiver and the "only route past is a successor" rule apply to r4 as to r3.

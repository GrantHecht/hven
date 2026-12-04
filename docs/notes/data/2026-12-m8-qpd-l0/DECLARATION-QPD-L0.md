# DECLARATION-QPD-L0: the landing check for the options-off QPD commit

> **Status: FROZEN, 2026-12-04 — frozen by settler ruling C808 at 3c0b454af + this commit (settler rulings C800, C802, C803,
> C804, C807, C808).** No row existed at the freeze; FREEZE.json (section 8 step 6) names this commit. It cites the terminated round's frozen text rather than restating it: DECLARATION-QPD.md (DECL),
> DECLARATION-QPD-EXEC.md (EXEC), and round.toml at 67b462a3a (Xtoml), all in `docs/notes/data/2026-11-m8-qpd/`. The closure
> is recorded in CLOSE-QPD-X.md there. Nothing here reads that round's store, rows or verdicts.

## 1 Question, answer set and objective

- **The question.** Does Q0 do no harm against its base QB on the E-A populations? Q0 is H = qpd-amend-m8 6399124ff with
  every QPD default false: it carries A0, the revised zero-motion cap (rider N4), the counter fold and the four inert
  options. QB is f02e11035 (DECL D-2.1/D-2.2).
- **The possible answers** are SHIP-CAP (Q0's commit lands, as DECL D-9.3 "What ships", SHIP-CAP), NOTHING, or STOP.
- **No improvement is claimed.** The four QP options are not evaluated here (CLOSE-QPD-X.md).
- **What this check is.** The frozen N condition definitions applied to the E-A and E-A NLP-46 populations (legs EA and
  EAN), on the overlapping cell identities. It is not the frozen N check: the frozen populations and execution context differ
  (section 4 "Context differences"; three disclosed omissions, section 6).
- **Accepted risk: QP certificates on the SENS-Q grids (C803 L0-6).** VQP-Q0 is not run: its instrument was never built.
  Q0's QP certificates are guarded by the unchanged verifier (`verify_terminal_farkas` byte-identical to QB's, section 6.1)
  and, at the NLP level, by V2 on the EA/EAN rows. The SENS-Q grid check is not described as covered. The larger cap can
  continue a solve that QB terminated at the old cap and then reach a Farkas verdict (the external review's point, finding
  6); a false QP certificate on such a SENS-Q state would not be seen here. QP-certificate testing of the options moves
  with them to the standalone QP harness.

## 2 Arms, round, kit

- **Round and store.** Round `2026-12-qpd-l0`, store `$HVB_DATA/stores/2026-12-qpd-l0` (fresh). Configuration in
  `round.toml` here; the instrument pins are in `INSTRUMENTS.txt`.
- **Kit and interpreter.** The pinned kit export kit-p6b-qpd-1a1a0c1 (KIT-TREE d87a6d8c) and the kit-p5 interpreter,
  both unchanged.
- **Arms.** QB and Q0 only. Their `[[arm]]` blocks are copied verbatim from Xtoml:36-39 and Xtoml:47-53.
- **Binaries: the same as round 2026-12-qpd-x.** QB is build 3eabb21723212e26 (lane sha256 0fd3d30d...) and Q0 is build
  fc4defa86710f110 (lane sha256 dfc4cf70...). The source is that store's BINARIES.json, sha256 271785d5...
  - `hvb build` returns an existing COMPLETE build of the same build_id untouched (kit data/builds.py `build_arm`), so
    nothing is compiled.
  - Step 3 and READY check that the new BINARIES.json holds exactly QB and Q0, each entry byte-equal (canonical JSON) to
    the old one.

## 3 Legs (`round.toml`; planning output in `legs/dryrun/plan-counts.log`)

| leg | content | co-run cells | exclusive cells |
|---|---|---|---|
| EA | TRAIN-238, CAP-238-1, CAP-238-01; members 0, x1..x5; QB, Q0 | 2 × 4,284 | 0 planned (pool walls are re-run in the exclusive tier) |
| EAN | NLP-46 (own ensemble); members 0, x1, x2; QB, Q0. Census tiering: the kit plans the 10 declared solo problems exclusive (ACOPR118, BIGBANK, BRITGAS, MSS2, MSS3, READING8, SAWPATH, TAX213322, TAX53322, YORKNET) | 2 × 78 | 2 × 60 |
| CERT-QB | NLP certificates of every QB row of EA and EAN | tasks of co-run source cells | tasks of exclusive source cells (≤ 4,422 tasks in all, row-free superset) |
| CERT | NLP certificates of every Q0 row of EA and EAN | as CERT-QB | as CERT-QB |

- **Totals.** 2 × 4,362 co-run cells and 2 × 60 exclusive cells, plus certificate tasks: one per infeasible-and-certified
  row (kit run/plan.py `plan_cert_leg`), each inheriting its source cell's tier.
- **Not run here:** EAT, PILOT, G6, NUL, STAB, COMP, Q, N0/N1, N-CAP's diagnostic run, N-R and EP.
- **No cache.** `[run] cache = false`: no lookup and no ingest (kit run/leg.py:482, :825), so every cell runs here.
  - The kit's row cache is global (`$HVB_DATA/cache`) and would otherwise consult other governed stores for QB baseline
    hits.
  - No QB or Q0 row at these members exists in any store in any case: round 2026-12-qpd-x ran no E-R or E-A leg.
  - This keeps DECL D-2.1's "QB's rows are run fresh".

## 4 Conditions and decision

- **The rule-4 conditions N for Q0, minus VQP-Q0.** These are the 15 condition definitions of Xtoml:1141-1240: S1
  robust_loss and sum_p, S2 geomean_ratio and family_sign, R1 tail_guard, the four G-STAB-1 signed_rank guards, and V2-Q0,
  in their TRAIN/CAP and NLP-46 variants, applied to EA, EAN and CERT.
- **V2-QB** (Xtoml:445-449), applied to CERT-QB. A false NLP certificate on a QB row is a STOP (DECL D-12 rule 7).
- **Byte-identity.** Each block (id, test, legs, claim, params) is byte-identical to its source.
  `legs/PARAM-EQUALITY.txt` is generated from both files by `legs/param_equality.py`: 16 of 16 BYTE-EQUAL, and VQP-Q0 is
  the only source N condition not carried.
- **Context differences** (C803 L0-8; the external review, finding 8). Byte-equal blocks on overlapping cell identities do
  not make the execution context equal:
  - two arms instead of seven: the co-run peers differ, and with them the walls and errors that co-running can cause;
  - cache off: QB's EA/EAN rows are measured fresh here, where the source sourced them as cache hits of ER/ERN;
  - narrower certificate coverage: V2-QB and V2-Q0 read the EA/EAN rows only (section 6.4);
  - the shared E-A walls budget covers EA and EAN only (no EAT/PILOT work);
  - ZC-Q0-EA and ZC-Q0-EAN are wider in members than NCAPc (all members, not member 0) and are not its population.
- **ZC-Q0-EA and ZC-Q0-EAN (new; C804).** Each is NCAPc's block (Xtoml:1325-1329) with exactly two lines changed: `id`
  (NCAPc becomes ZC-Q0-EA / ZC-Q0-EAN) and `legs` (`["N0-QP"]` becomes `["EA"]` / `["EAN"]`).
  - The test is `zero_counters`, with arm Q0, the 14 `qpd.*` columns and token NCAP-NONZERO, all verbatim.
  - Each is read on every reached Q0 row of its leg, at every member (C802 Q4: decided).
  - One condition per leg because the kit refuses a single-population view whose cells have different member sets
    (STATS-MEMBERS, kit stats/populations.py:285), and EA (0, x1..x5) and EAN (0, x1, x2) differ. The draft's single
    ZC-Q0 over EA+EAN would have been refused rc 2 on every run, a STOP; found by the L0 rehearsal (section 10).
  - A non-zero value is DECL D-12 rule 2 and a STOP.
- **READY (new precondition; C803 L0-2, L0-5).** Kind `external`, recorded by `hvb precondition record round.toml READY`
  from the source JSON of the pinned round-local `legs/ready_check.py`. It is true only if ALL hold:
  1. A-1 passed before the first row of each of EA, EAN, CERT-QB and CERT (C807 L0-11). The runner appends one structured
     record per leg to `A1.jsonl` in its state directory: the 40-hex origin/m8 sha, the return codes of `git fetch`,
     `git rev-parse` and `git diff` (each tested separately), the diff name list and its sha256, an ok flag, and the UTC time.
     READY requires exactly one record per leg. Each record must have ok true and all three return codes 0, a 40-hex sha, a
     name list that hashes to the recorded digest and passes the forbidden-path test, and a time no later than that leg's
     first `SLICE-START`. The runner log's A-1 line must name the record's sha256 before that slice. An empty name list is
     accepted only when origin/m8 is the base itself. An absent, empty or failed A-1 fails READY;
  2. the store's BINARIES.json is byte-equal, entry by entry, to 2026-12-qpd-x's for QB and Q0;
  3. the rehearsal records are present at their pins with rc 0: the `hvb rehearse` wrapper record of the live config, and a
     REHEARSED line at the live blob for each of rehearse_l0.py, corun_nr.py, journal_read.py, freeze_write.py,
     freeze_check.py and ready_check.py;
  4. the walls budget is at most 60 (`journal_read.py budget`, the shared EA+EAN cap);
  5. every leg is COMPLETE and loads, with exception=0, harness_error=0 and EA/EAN rows equal to the planned 8,568 / 276;
  6. no leg has prior attempts (empty `prior_attempts`, no attempt directory);
  7. `journal_read.py errors` returns rc 0.

  READY is rehearsed with a positive control and one fault per item (`legs/rehearsal/ready/`, synthetic, never evidence).
- **READY is bound to this round and to the pinned checker (C807 L0-10).** The source JSON carries `round_id`,
  `config_sha256` (the kit loader's), `checker_blob` (the git blob of `ready_check.py` as run) and the counts `legs_complete`
  and `rehearsals_checked`.
  - The kit recorder itself ignores `values`: it validates only the format, rc and the non-vacuity counts. A source from
    another round, or a fabricated minimal one, would record as true (rehearsal case v-forge). This is a kit rider.
  - The binding is therefore checked by the runner, with `ready_check.py --verify-record`. Step 13 produces the source fresh
    and checks its identity (round id, live config sha, checker blob = the INSTRUMENTS.txt pin) before recording it.
  - Immediately before decide (step 15), the runner re-verifies the RECORDED READY (`preconditions/READY.json` and its cited
    source): round id, the live config sha, the pinned checker blob, `legs_complete` == 4 and `rehearsals_checked` == 7.
    Any mismatch is a STOP. A READY false by count therefore STOPs at this check, before decide; a READY false with exact
    counts STOPs in decide (row L1).
- **`--new-attempt` is forbidden** (C803 L0-5). The runner never passes it; any need for it is a settler STOP; READY item 6
  rejects any prior attempt.
- **The `[exclude]` cells** are carried verbatim (Xtoml:134-136).
- **Decision.** `hvb decide` on the kit's own table (`hvb check`: "decision: 2 inputs, 4 valid assignments of 4, 3 rows").
  NOSTOP is the conjunction of V2-QB, ZC-Q0-EA, ZC-Q0-EAN and READY; N is the 15 conditions above.

| row | when | outcome |
|---|---|---|
| L1 | not NOSTOP | `STOP <first false of V2-QB, ZC-Q0-EA, ZC-Q0-EAN, READY>` |
| L2 | NOSTOP and N | `SHIP-CAP` (hypothesis none: it claims no improvement; `hvb check` "FWER ship SHIP-CAP (row L2) needs claims {}") |
| L3 | NOSTOP and not N | `NOTHING` |

- **The outcome token stays SHIP-CAP** (C802 Q3: decided); EXEC M-15's LAND template selects on it.
- **Refusals and STOPs.** A verdict with rc 2 or 3, a missing one, or an absent READY record is a decide refusal. Under
  DECL D-12 rule 1 that is a STOP, never a NOTHING.
- **Landing.** SHIP-CAP lands Q0's commit on QB as measured, through DECL D-2.5 and EXEC M-15's LAND round with token
  SHIP-CAP (template `land/` of the terminated round, copied here before use with its own pin; its corun_nr F3 rehearsal is
  owed with that copy), then I-27 where m8 moved, and CI.
- **Decide's inputs.** decide reads only the filtered verdict files of step 14 and the READY record.

## 5 Rules carried unchanged (cited, not restated)

- **A-1** base-pin check before the first row of each leg: EXEC:55-85. It is bound into the decision through READY item 1.
  The runner tests `git fetch`, `git rev-parse` and `git diff` separately; any failure, or a forbidden path, is a STOP and
  leaves a record with ok false (C807 L0-11).
- **Walls.**
  - Pool-phase wall rule and classes: EXEC M-2, EXEC:343-455.
  - D-8 itself: DECL:911-924. A both-arm co-run wall is NOT-REACHED; a one-arm wall is re-run alone by the kit's
    solo-confirm (`[wall] rule = "solo-confirm"`).
  - Exclusive-tier one-side walls are reproduced deviations without a second run (EXEC:452-455).
- **The co-run wall class.** The pinned kit still has no co-run wall class: it re-runs every co-run wall, and its
  classifier reads final records (EXEC:350-356). So `legs/corun_nr.py` is used.
  - It is a byte-identical COPY with its own pin in this round's INSTRUMENTS.txt (blob ed835913), not a reference into the
    terminated round.
  - It produces artifact F1 only. Every decision input passes through it, and its `filtered/` files are decide's only
    verdict inputs (EXEC:404-435). There is no F2/NCAP-POP.
- **Walls budget: at most 60 re-runs, one cap shared by EA and EAN** (C802 Q4: decided). Read by
  `legs/journal_read.py budget round.toml --legs EA,EAN` after EAN and before any reader, and again by READY item 4. More
  than 60 is a STOP (DECL D-12 rule 9). One cap shared by both legs is stricter than a cap per leg (rehearsal case j12).
- **Error rows.** Solver failures are legitimate rows; harness failures are not. A co-run error replaced by a solo success
  is not a STOP (A-7, EXEC:261-289). The void definition and R-ERR follow DECL D-6.1.
  - `legs/journal_read.py` is the terminated round's copy with ONE declared change (C803 L0-7): `errors` returns rc 1 when a
    co-run error is reproduced as the final attempt (the source returned rc 0 whatever it listed). It is therefore no
    longer byte-identical and carries its own pin (blob b5032970); rehearsal case j6b proves rc 1.
- **Co-run protocol and measurement discipline:** DECL D-11 (DECL:1286-1297) and CLAUDE.md §7. No wall-clock is asserted.
- **HOLDOUT** is enforced by the kit planner (`finish_plan`, kit run/plan.py:300).
- **Build evidence** for the same binaries is cited, not re-run. These are the 2026-12-qpd-x precondition records (sha256
  prefixes):
  - L-F1 d9f43341 and L-F3 e73ba3fd: F1 Debug and F3 Release full ctest at H, with the N2/N3 names;
  - L-MUT bdcea592: 61/61 killed, with the A0 re-add equivalent;
  - L-LEAN 55e25ba4 and L-SEAM 880057b3.

  All are rc 0, passed=True, in `$HVB_DATA/stores/2026-12-qpd-x/preconditions/`.
- **Rehearsal of the kit matrix: a round-local wrapper (C802 Q1).** The pinned kit's `hvb rehearse` crashes on this round:
  `KIT-BUG KeyError('reach')`, rc 4 (`legs/dryrun/hvb-rehearse-kitbug.log`). `_observe_artifact` (kit rehearse/matrix.py:630)
  indexes the round's artifact legs without the "no artifact leg: UNCOVERED" guard that `_expect_artifact` has (:361-364),
  and this round has no artifact leg. `legs/rehearse_l0.py` (pinned) calls the kit's own `hvb rehearse` with the matrix's
  instrument list restricted to the 17 readers this round can supply. It leaves out exactly `reach`, `endpoint_classes`,
  `qp_certificates` (population kind artifact) and `row_identity` (kind rowmap): each reads a sealed artifact leg this round
  does not declare, and no condition uses them. It refuses (rc 2) if the round declares an artifact leg or a condition on
  one of the four, or if the kit's artifact/rowmap set differs from those four. Its output is the kit's own document,
  marked synthetic and never evidence, plus the left-out list; its record is committed and named on INSTRUMENTS.txt's
  REHEARSE-RECORD line. Reported as a kit rider.

## 6 Dropped or narrowed relative to the frozen N and PRE, with reasons

1. **V-QP on the SENS-Q grids for Q0 (VQP-Q0): an accepted risk** (section 1; C803 L0-6). What the code read shows, with
   every option false (`git diff f02e11035 6399124ff -- src include`: 13 files):
   - **The certificate check is unchanged.** `verify_terminal_farkas` is byte-identical: QB walk_engine.cpp:5803 against
     H:5999, 110 lines each, by `diff`.
   - **The only new certificate-touching line is gated off.** H:3028 voids `farkas` inside
     `if (add_exit != AddExit::kNone && seen.perturb.active > 0)` (H:3022). `perturb.active` is 0 unless
     `degeneracy_perturbation` (default `PerturbState::active = 0`; `perturb_init` only under the option, H:652).
   - **Every band hook is inert.**
     - `seen.band.enabled` is set only under ratio_band, exchange_band or perturbation (H:638-651).
     - The ratio test's second pass and the pass-over scan need a band context, which is built only when enabled
       (H:2506, H:7153, H:7623).
     - `band_commit` returns when not enabled (H:7839), and the closing flag is set only after that guard.
     - `band_pass_top` and `band_pass_end` return when the flag is down (H:7878, H:7896).
     - R1b is gated at H:6752; R1c at H:5704, with its pointer null unless the option is on (H:658-659); R1d falls back
       to production's `stable_sort` (H:7672).
   - **The asserts compile to nothing in Release.** A0 (H:1533, `assert(!seen.band.active)`; DECL:35, "behaviour-identical")
     and the `h_first_entry` assert (H:5558) are Release no-ops, and their conditions hold with the options off.
   - **The only algorithmic outcome change found is the cap** (C803 L0-9). QB:960 tests `seen.pt_events > 2 * (n + mi)`.
     H:1013-1015 tests `> HVEN_QPD_ZERO_MOTION_CAP_SIZE(2 * (n + mi + seen.pt_repair_rereleases))`.
     - The macro is the identity in production (walk_trace.h:1195 at H).
     - The counter is incremented only on a rank-repair re-release (H:2956-2958).
     - A solve that QB ended at the old cap (kNumericalError) may continue under Q0 and then reach a verdict, including a
       Farkas certificate, through the unchanged code above.
   - **Observable output changes that are not algorithmic** (listed separately, C803 L0-9): with every option false, H also
     writes a `qpd` object in the JSON-lines trace (src/trace/json_lines_trace_sink.cpp:282-288 at H) and the fourteen
     `qpd.*` counter-dump fields (src/solver/counters_dump.cpp:113-115 at H; the 14 columns ZC-Q0-EA/EAN read), plus option
     plumbing and ABI changes.
   - **What covers the cap path.** V2-Q0 covers its NLP-level consequence on every EA/EAN row. The QP-level certificate on
     SENS-Q is not checked here: the accepted risk of section 1.
   - **Not found.** The QPD-AMEND-DESIGN section 3 proof document was not found in this repository: not in any worktree,
     branch or `.superpowers/` file searched. The A0 claim above rests on the code read and DECL:35, not on that document.
2. **N-CAP attribution (a), (b) and (d)** (DECL:709-722). They confirm a mechanism premise (P1, DECL:397) and need the
   `Q0+reach-r2` diagnostic builds. Harm is tested directly by N, which "do[es] not depend on attribution" (DECL D-9.3,
   rule 4's rationale). N-CAP (c) is kept as ZC-Q0-EA and ZC-Q0-EAN. Disclosed: without attribution an unattributed QB/Q0
   difference below N's thresholds can pass; ZC proves only that the new QPD counters stayed zero.
3. **REACH, N0/N1, NULL, the endpoint and LANE-NLP5.** Each guards a band arm or a K-ranged reading that this check does
   not make.
4. **The third omission: certificates on @t and PILOT rows** (C803 L0-1). The frozen V2-QB also read the ERT/ERP
   certificates and the frozen V2-Q0 the EAT/PILOT ones. Here V2-QB and V2-Q0 read the certificates of the EA/EAN rows
   only, the rows this check produces; the @t and PILOT rows are not produced. A false certificate on an @t or PILOT row is
   therefore not seen.

## 7 Cost rule

Exclusive-tier work (EAN's 120 cells, the exclusive re-runs of any leg's pool walls, and the certificate tasks of exclusive
source cells) runs in resumable `box-lane --exclusive` holds of at most 70 minutes of new starts each (`--slice-minutes
70`; a hold ends within one 300 s wall cap after that: inside DECL:1291's 60–90 minutes).

After the FIRST exclusive hold of the round, whichever leg it serves, the runner PAUSES and reports to the settler: cells
attempted, completed and walled in that hold, per-problem elapsed (informational, never quoted), and the work remaining.
It resumes (`run_l0.sh --continue`) only after the settler has taken the projection to the owner. Co-run slices hold a box
lane and are never quoted as timings.

The pause cannot be consumed without its report (C807 L0-13). The projection step's exit status (the whole pipeline) is
checked BEFORE the first-exclusive marker and the pause state are written. If it fails, the runner enters FAILED and the
pause stays pending. After `--clear-failed`, the next run reports that same hold first, before any new slice, and then
pauses.

## 8 Run order (after the freeze; nothing below has run)

`legs/run_l0.sh` executes steps 2-4 and 7-15 exactly as written here (state in `$HVB_DATA/tmp/qpd-l0/run/`; resumable).

- **Every STOP is terminal (C807 L0-12).** It writes state FAILED with the interrupted state and the reason. `--continue`
  and a fresh start refuse FAILED. It is cleared only by `run_l0.sh --clear-failed "<settler ruling id>"`, which logs the id
  (`CLEAR-FAILED ruling=…`) and restores the interrupted state; `--continue` then resumes. No other path continues past a
  declared failure.
- **Plan discovery (C807 L0-12).** A certificate leg is planned at run time, so its first slice runs before its plan exists.
  That slice may be a zero-attempt plan-discovery slice (rc 5, attempts 0), for example when every task inherits the
  exclusive tier. The tiers are then recomputed from the plan. Any other zero-attempt slice with work pending is a STOP.

Notation: run from the worktree root; `RT` = `docs/notes/data/2026-12-m8-qpd-l0/round.toml`; `hvb` =
`env PYTHONPATH=$HVB_DATA/kits/kit-p6b-qpd-1a1a0c1 $HVB_DATA/venvs/kit-p5/bin/python -m hvb`; `py` = the same interpreter
and PYTHONPATH running a round-local script; `LANE` = `~/.local/bin/box-lane -- setsid -w`; `EXCL` =
`~/.local/bin/box-lane --exclusive -- setsid -w`; `OUT` = `$HVB_DATA/rows/2026-12-qpd-l0`; `legs/` = this directory's legs/.

| # | step | expected rc |
|---|---|---|
| 1 | Settler freeze: the status line of this file; round.toml committed | — |
| 2 | `hvb check RT` | 0 |
| 3 | `LANE hvb build RT` (idempotent; no compile). Then BINARIES.json = {QB, Q0}, each entry byte-equal to 2026-12-qpd-x's, else STOP | 0 |
| 4 | `LANE hvb mode RT` (health dumps per arm) | 0 |
| 5 | Rehearsal records committed: `LANE py legs/rehearse_l0.py RT --out legs/rehearsal/hvb-rehearse-l0.json --problems-per-set 3` of the frozen config, and every driver of `legs/rehearsal/KIT-LEGS.txt` at the live blobs | 0 each |
| 6 | `py legs/freeze_write.py RT <freeze-commit>`, then commit FREEZE.json; `py legs/freeze_check.py RT` | 0, 0 |
| 7 | Gate (runner): round dir clean; every INSTRUMENTS.txt blob live; the REHEARSE-RECORD of the live config; the REHEARSED lines; FREEZE.json committed; freeze_check | 0 |
| 8 | EA: A-1, then `LANE hvb run RT --leg EA --tier corun` repeated while co-run work is pending; then `EXCL hvb run RT --leg EA --tier exclusive --slice-minutes 70` repeated while exclusive work (pool-wall re-runs) is pending | 5 per partial slice; 0 only with `LEG EA COMPLETE` |
| 9 | EAN: A-1, then the same two commands with `--leg EAN` (its 120 planned exclusive cells and any pool-wall re-runs in the exclusive tier) | as step 8 |
| — | **PAUSE after the first exclusive hold of the round** (in step 8 or 9): report per section 7, then resume | — |
| 10 | `hvb verify RT --leg EA` and `hvb verify RT --leg EAN` (ERRCOUNT exception=0, harness_error=0; rows 8,568 and 276); `py legs/journal_read.py walls RT --legs EA,EAN`; `py legs/journal_read.py errors RT --legs EA,EAN`; `py legs/journal_read.py budget RT --legs EA,EAN` | 0, 0, 0, 0 (errors rc 1 = a reproduced co-run error: STOP), 0 (budget rc 1 = STOP 9) |
| 11 | CERT-QB: A-1, then `LANE hvb run RT --leg CERT-QB --tier corun` while co-run tasks are pending and `EXCL hvb run RT --leg CERT-QB --tier exclusive --slice-minutes 70` while exclusive tasks are pending; then `py legs/corun_nr.py RT --out OUT/v2qb --condition V2-QB` and read the filtered V2-QB verdict. A false certificate (verdict rc 1) or a refusal (rc 2/3) is a STOP here, before CERT | 5 / 0 as step 8; 0; verdict rc 0 |
| 12 | CERT: A-1, then the same two commands with `--leg CERT` | 5 / 0 as step 8 |
| 13 | `py legs/ready_check.py RT --out OUT/READY.source.json --runner-log $HVB_DATA/tmp/qpd-l0/run/run_l0.log --a1-records $HVB_DATA/tmp/qpd-l0/run/A1.jsonl`, produced fresh (rc 1 = READY false: recorded as is); `py legs/ready_check.py RT --verify-record OUT/READY.source.json --verify-mode identity --want-config <kit loader's config_sha256> --want-blob <INSTRUMENTS.txt pin of legs/ready_check.py>`; then `hvb precondition record RT READY --from OUT/READY.source.json` | 0 or 1; 0; 0 |
| 14 | `py legs/corun_nr.py RT --out OUT --all` | 0 |
| 15 | `py legs/ready_check.py RT --verify-record $HVB_DATA/stores/2026-12-qpd-l0/preconditions/READY.json --verify-mode full --want-config … --want-blob …` (any mismatch: STOP), then `hvb decide RT OUT/filtered/*.verdict.json` | 0; 0, the output holding exactly one `ROW L<n> when '…'` line and one `DECISION <token>` line, paired as `ROW L2` / `DECISION SHIP-CAP`, `ROW L3` / `DECISION NOTHING` or `ROW L1` / `DECISION STOP <first false>` (the runner greps both, C807 L0-14); any other rc or pairing is a STOP |
| 16 | Only after SHIP-CAP: the LAND round (EXEC M-15 order), I-27 if m8 moved, then CI | as EXEC M-15 |

`--new-attempt` appears nowhere in this order and is never passed.

## 9 Settler rulings recorded

- **C802 Q1.** The rehearsal runs through the round-local wrapper `legs/rehearse_l0.py` (section 5, last item).
- **C802 Q2.** The copied instruments' rehearsal drivers are re-run against this config before any real read
  (`legs/rehearsal/`, INSTRUMENTS.txt). They are not paths-only adaptations: the source drivers hard-code the terminated
  round's arm QP, conditions and legs; each L0 copy states its changes in full.
- **C802 Q3.** The outcome token stays SHIP-CAP: decided.
- **C802 Q4.** ZC reads every member: decided. The shared EA+EAN walls cap of 60 stays: decided.
- **C803.** The external review's findings 1-9, dispositions in section 10.
- **C804.** ZC-Q0 split into ZC-Q0-EA and ZC-Q0-EAN, both in NOSTOP (section 4).
- **C807.** The scoped re-review's findings 1-5, rulings L0-10 .. L0-14 (section 10).

## 10 Review

External review of 74b5fd1cf (NOT READY); dispositions by ruling C803, plus one finding of the rehearsal (C804).

| # | finding | disposition |
|---|---|---|
| 1 | V2 does not use the frozen populations (@t, PILOT omitted) | Third disclosed omission (section 6.4); "frozen N condition definitions applied to the E-A / E-A NLP-46 populations" (section 1) |
| 2 | mandatory STOPs and PRE not bound into the decision | Precondition READY (seven items) added to NOSTOP; rehearsed with one fault per item (section 4) |
| 3 | run order not executable as written | Section 8 rewritten with every command in full, rc 5 / rc 0 at COMPLETE, PAUSE-report-resume, both tiers for the certificate legs; `legs/run_l0.sh` follows it |
| 4 | no governing rehearsal wrapper or record at the target commit | `legs/rehearse_l0.py` and its record committed and pinned; the copied-instrument drivers re-run and committed (INSTRUMENTS.txt) |
| 5 | `--new-attempt` leaves a post-hoc reroll path | Forbidden; any need is a settler STOP; READY item 6 rejects prior attempts; the runner never passes it |
| 6 | omitting VQP leaves a certificate-safety hole | Accepted risk, stated in section 1 with its guards; the SENS-Q check is not described as covered; moves to the standalone QP harness |
| 7 | `journal_read.py errors` contradicts its own contract | The L0 copy returns rc 1 on a reproduced error (declared change, new pin b5032970, rehearsal case j6b) |
| 8 | byte-equal blocks do not imply an equal execution context | Reworded: frozen condition definitions on overlapping cell identities; the context differences listed (section 4) |
| 9 | "only behaviour change is the cap" too broad | "The only algorithmic outcome change found is the cap"; the trace object and the 14 counter-dump fields listed separately (section 6.1) |
| R | (rehearsal, not the review) ZC-Q0 over EA+EAN is refused STATS-MEMBERS (different member sets): a certain STOP | Split into ZC-Q0-EA and ZC-Q0-EAN (C804); rehearsal cases z1-z3 check every condition's member sets and both ZC conditions |

Scoped re-review of b4919342b (NOT READY); dispositions by ruling C807. Prior findings 1 and 4-9 were CLOSED there, and 2-3
were PARTIALLY closed pending the findings below.

| # | finding | disposition |
|---|---|---|
| 1 | READY is not bound to the pinned checker or the target round (the kit recorder ignores `values`) | L0-10. The source carries round_id, config_sha256, checker_blob and the counts. The runner produces it fresh and checks its identity before recording, and re-verifies the RECORDED READY immediately before decide (exact counts 4 and 7); a mismatch is a STOP. The kit's indifference to `values` is a kit rider. Rehearsal: `legs/rehearsal/ready/` cases v0, v-rid, v-cfg, v-blob, v-legs, v-reh, v-forge, v-cli; `legs/rehearsal/runner/` cases ready-ok, ready-counts, ready-blob |
| 2 | A-1 can pass with its comparison never completed (unchecked `git diff` / `git rev-parse`) | L0-11. The three git commands are tested separately, and each leg gets one structured record that READY validates (section 4, item 1). Rehearsal: runner cases a1-fetch, a1-revparse, a1-diff, a1-forb, a1-ok; READY cases f-a1-fail, f-a1-sha, f-a1-none, f-a1-dup, f-a1-forb, f-a1-empty, f-a1-dig (each fails A1 only) |
| 3 | a valid zero-attempt certificate plan is treated as a STOP, and `--continue` runs past a declared failure | L0-12. A plan-discovery first slice is allowed for the certificate legs and the tiers are recomputed after it. `die` writes a terminal FAILED that only `--clear-failed "<ruling id>"` clears. Runner cases disc-excl, disc-zero, disc-noplan, disc-ea, failed |
| 4 | the projection pause can be consumed without its report | L0-13. The projection status is checked before the marker and the pause state; on failure FAILED, the pause stays pending and is re-reported first on resume. Runner cases proj-fail, proj-resume, proj-next |
| 5 | (nit) the declared decide output format is not the kit's | L0-14. Section 8 step 15 describes the `ROW …` and `DECISION …` lines, and the runner checks that exactly one of each is present and correctly paired. Runner cases decide-l1/l2/l3, decide-mismatch, decide-two, decide-oldform |

The review cap is reached: there is no further external re-review. The settler verifies these dispositions.

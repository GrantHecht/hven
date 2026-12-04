# DECLARATION-QPD-L0: the landing check for the options-off QPD commit

> **Status: DRAFT, 2026-12-04 (settler ruling C800).** No row exists and none is produced under this draft. It cites the
> terminated round's frozen text rather than restating it: DECLARATION-QPD.md (DECL), DECLARATION-QPD-EXEC.md (EXEC), and
> round.toml at 67b462a3a (Xtoml), all in `docs/notes/data/2026-11-m8-qpd/`. The closure is recorded in CLOSE-QPD-X.md
> there. Nothing here reads that round's store, rows or verdicts.

## 1 Question and answer set

- **The question.** Does Q0 do no harm against its base QB on the E-A populations? Q0 is H = qpd-amend-m8 6399124ff with
  every QPD default false: it carries A0, the revised zero-motion cap (rider N4), the counter fold and the four inert
  options. QB is f02e11035 (DECL D-2.1/D-2.2).
- **The possible answers** are SHIP-CAP (Q0's commit lands, as DECL D-9.3 "What ships", SHIP-CAP), NOTHING, or STOP.
- **No improvement is claimed.** The four QP options are not evaluated here (CLOSE-QPD-X.md).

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
  - The run order checks that the new BINARIES.json entries equal the old ones field for field.

## 3 Legs (`round.toml`; planning output in `legs/dryrun/plan-counts.log`)

| leg | content | co-run cells | exclusive cells |
|---|---|---|---|
| EA | TRAIN-238, CAP-238-1, CAP-238-01; members 0, x1..x5; QB, Q0 | 2 × 4,284 | 0 |
| EAN | NLP-46 (own ensemble); members 0, x1, x2; QB, Q0. Census tiering: the kit plans the 10 declared solo problems exclusive (ACOPR118, BIGBANK, BRITGAS, MSS2, MSS3, READING8, SAWPATH, TAX213322, TAX53322, YORKNET) | 2 × 78 | 2 × 60 |
| CERT-QB | NLP certificates of every QB row of EA and EAN | data-dependent | ≤ 4,422 tasks (row-free superset) |
| CERT | NLP certificates of every Q0 row of EA and EAN | data-dependent | ≤ 4,422 tasks (row-free superset) |

- **Totals.** 2 × 4,362 co-run cells and 2 × 60 exclusive cells, plus certificate tasks: one per infeasible-and-certified
  row (kit run/plan.py `plan_cert_leg`).
- **Not run here:** EAT, PILOT, G6, NUL, STAB, COMP, Q, N0/N1, N-CAP's diagnostic run, N-R and EP.
- **No cache.** `[run] cache = false`: no lookup and no ingest (kit run/leg.py:482, :825), so every cell runs here.
  - The kit's row cache is global (`$HVB_DATA/cache`) and would otherwise consult other governed stores for QB baseline
    hits.
  - No QB or Q0 row at these members exists in any store in any case: round 2026-12-qpd-x ran no E-R or E-A leg.
  - This keeps DECL D-2.1's "QB's rows are run fresh".

## 4 Conditions and decision

- **The rule-4 conditions N for Q0, minus VQP-Q0.** These are the 15 conditions of Xtoml:1141-1240: S1 robust_loss and
  sum_p, S2 geomean_ratio and family_sign, R1 tail_guard, the four G-STAB-1 signed_rank guards, and V2-Q0, in their TRAIN/CAP
  and NLP-46 variants.
- **V2-QB** (Xtoml:445-449). A false NLP certificate on a QB row is a STOP (DECL D-12 rule 7).
- **Byte-identity.** Each block (id, test, legs, claim, params) is byte-identical to its source.
  `legs/PARAM-EQUALITY.txt` is generated from both files: it shows 16 of 16 BYTE-EQUAL, and VQP-Q0 is the only source N
  condition not carried.
- **ZC-Q0 (new).** This is NCAPc's block (Xtoml:1325-1329) with exactly two lines changed: `id` (NCAPc becomes ZC-Q0) and
  `legs` (`["N0-QP"]` becomes `["EA", "EAN"]`).
  - The test is `zero_counters`, with arm Q0, the 14 `qpd.*` columns and token NCAP-NONZERO, all verbatim.
  - It is read on every reached Q0 row, at every member. That is wider than N-CAP (c)'s member 0 (DECL:717).
  - A non-zero value is DECL D-12 rule 2 and a STOP.
- **The `[exclude]` cells** are carried verbatim (Xtoml:134-136).
- **Decision.** `hvb decide` on the kit's own table (`hvb check`: "decision: 2 inputs, 4 valid assignments of 4, 3 rows").
  NOSTOP is the conjunction of V2-QB and ZC-Q0; N is the 15 conditions above.

| row | when | outcome |
|---|---|---|
| L1 | not NOSTOP | `STOP <first false of V2-QB, ZC-Q0>` |
| L2 | NOSTOP and N | `SHIP-CAP` (hypothesis none: it claims no improvement; `hvb check` "FWER ship SHIP-CAP (row L2) needs claims {}") |
| L3 | NOSTOP and not N | `NOTHING` |

- **Refusals and STOPs.** A verdict with rc 2 or 3, or a missing one, is a decide refusal. Under DECL D-12 rule 1 that is a
  STOP, never a NOTHING.
- **Landing.** SHIP-CAP lands Q0's commit on QB as measured, through DECL D-2.5 and EXEC M-15's LAND round with token
  SHIP-CAP (template `land/` of the terminated round, copied here before use with its own pin), then I-27 where m8 moved,
  and CI.
- **Decide's inputs.** decide reads only the filtered verdict files of §5.

## 5 Rules carried unchanged (cited, not restated)

- **A-1** base-pin check before the first row of each leg: EXEC:55-85.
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
    inputs (EXEC:404-435). There is no F2/NCAP-POP.
- **Walls budget: at most 60 re-runs per leg.** Read by `legs/journal_read.py budget --legs EA,EAN` (copy, blob 1aff4d17)
  after EAN and before any reader. More than 60 is a STOP (DECL D-12 rule 9).
  - Its map sends EA and EAN to one capped leg. That is stricter than a cap per leg, and disclosed.
- **Error rows.** Solver failures are legitimate rows; harness failures are not. A co-run error replaced by a solo success
  is not a STOP (A-7, EXEC:261-289). The void definition and R-ERR follow DECL D-6.1.
- **Co-run protocol and measurement discipline:** DECL D-11 (DECL:1286-1297) and CLAUDE.md §7. No wall-clock is asserted.
- **HOLDOUT** is enforced by the kit planner (`finish_plan`, kit run/plan.py:300).
- **Build evidence** for the same binaries is cited, not re-run. These are the 2026-12-qpd-x precondition records (sha256
  prefixes):
  - L-F1 d9f43341 and L-F3 e73ba3fd: F1 Debug and F3 Release full ctest at H, with the N2/N3 names;
  - L-MUT bdcea592: 61/61 killed, with the A0 re-add equivalent;
  - L-LEAN 55e25ba4 and L-SEAM 880057b3.

  All are rc 0, passed=True, in `$HVB_DATA/stores/2026-12-qpd-x/preconditions/`.

## 6 Dropped relative to the frozen N and PRE, with reasons

1. **V-QP on the SENS-Q grids for Q0 (VQP-Q0).** This is admissible because, with every option false, the QB→H source
   diff reaches QP-certificate code only through the revised cap. The diff is `git diff f02e11035 6399124ff -- src include`:
   13 files.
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
   - **The one behaviour change with options false is the cap.** QB:960 tests `seen.pt_events > 2 * (n + mi)`. H:1013-1015
     tests `> HVEN_QPD_ZERO_MOTION_CAP_SIZE(2 * (n + mi + seen.pt_repair_rereleases))`.
     - The macro is the identity in production (walk_trace.h:1195 at H).
     - The counter is incremented only on a rank-repair re-release (H:2956-2958).
     - A solve that QB ended at the old cap (kNumericalError) may continue under Q0 and then reach a verdict, including a
       Farkas certificate, through the unchanged code above.
   - **What covers that path.** V2-Q0 covers its NLP-level consequence on every E-A row. The QP-level certificate on SENS-Q
     is not re-checked here (disclosed).
   - **Not found.** The QPD-AMEND-DESIGN section 3 proof document was not found in this repository: not in any worktree,
     branch or `.superpowers/` file searched. The A0 claim above rests on the code read and DECL:35, not on that document.
2. **N-CAP attribution (a), (b) and (d)** (DECL:709-722). They confirm a mechanism premise (P1, DECL:397) and need the
   `Q0+reach-r2` diagnostic builds. Harm is tested directly by N, which "do[es] not depend on attribution" (DECL D-9.3,
   rule 4's rationale). N-CAP (c) is kept as ZC-Q0.
3. **REACH, N0/N1, NULL, the endpoint and LANE-NLP5.** Each guards a band arm or a K-ranged reading that this check does
   not make.

## 7 Cost rule

Exclusive-tier work (EAN's 120 cells, and the certificate tasks, which inherit their source cell's tier) runs in
resumable `box-lane --exclusive` holds of 60–90 minutes (DECL:1291).

After the FIRST exclusive hold, the runner stops and reports a projection to the settler before continuing. Co-run
slices hold a box lane and are never quoted as timings.

## 8 Run order (after the freeze; nothing below has run)

| # | step | expected rc |
|---|---|---|
| 1 | Settler freeze: the status line of this file; round.toml committed | — |
| 2 | `hvb check round.toml` | 0 |
| 3 | `hvb build round.toml` in the fresh store (idempotent; no compile). The BINARIES.json QB and Q0 entries must equal §2, else STOP | 0 |
| 4 | `hvb mode round.toml` (health dumps per arm) | 0 |
| 5 | Rehearsal record committed (Q1) | 0 |
| 6 | `legs/freeze_write.py round.toml <freeze-commit>`, then commit FREEZE.json; `legs/freeze_check.py round.toml` | 0, 0 |
| 7 | Re-run the corun_nr, journal_read and freeze rehearsal drivers against this round (Q2) | PASS |
| 8 | A-1, then `hvb run round.toml --leg EA --tier corun` (resumable slices) | 0 per slice; `LEG EA COMPLETE` |
| 9 | A-1, then `hvb run --leg EAN`: co-run, then exclusive holds per §7. **STOP after the first exclusive hold with a projection** | 0 |
| 10 | `hvb verify --leg EA` and `--leg EAN`; `journal_read.py walls`, `errors`, and `budget --legs EA,EAN` | 0, 0, 0, 0 (budget rc 1 = STOP 9) |
| 11 | `hvb run --leg CERT-QB` (exclusive holds), then read V2-QB through `corun_nr.py` (pass-through). A false certificate is a STOP here, before CERT | 0 |
| 12 | `hvb run --leg CERT` | 0 |
| 13 | `corun_nr.py round.toml --out filtered --all` | 0 |
| 14 | `hvb decide round.toml filtered/*.verdict.json` | prints exactly one of `SHIP-CAP [L2]`, `NOTHING [L3]`, `STOP … [L1]` |
| 15 | Only after SHIP-CAP: the LAND round (EXEC M-15 order), I-27 if m8 moved, then CI | as EXEC M-15 |

## 9 Open questions (settler)

- **Q1. `hvb rehearse` cannot run on this round.** Verbatim output:
  `KIT-BUG KeyError('reach')` / `RESULT rehearse rc=4`.
  - **Cause.** The matrix observes every registry reader, including the artifact readers (reach, endpoint_classes,
    qp_certificates). `_observe_artifact` indexes `self.s.artifacts[...]` without the "no artifact leg: UNCOVERED" guard
    that `_expect_artifact` has (kit rehearse/matrix.py:630 vs :361-364). A round with no artifact leg therefore crashes.
    The terminated round had all four kinds.
  - With `--problems-per-set 1` it refuses earlier: `REHEARSE-VACUOUS ... CERT-QB has 2 task(s)`. `--problems-per-set 3`
    gets past that.
  - **Recommendation:** a round-local `legs/rehearse_l0.py` that calls the kit's own `hvb.rehearse.command.run`, with
    `matrix.instruments_of` restricted to readers whose population kind this round has (dropping the artifact and rowmap
    readers). It is pinned and its record committed, disclosed as such, and reported as a kit rider.
  - A scratch probe of exactly that (`legs/dryrun/rehearse_subset_probe.py`, `--problems-per-set 3`, under a lane hold;
    synthetic, never evidence) printed `INSTRUMENTS kept 17 of 21 dropped ['endpoint_classes', 'qp_certificates', 'reach',
    'row_identity']` and `MATRIX instruments=17 faults=123 cells=2091 pass=2091 fail=0 uncovered=0 error=0 rc=0`. Its JSON
    has sha256 618a8656... Log: `legs/dryrun/rehearse-subset.log`. The kit's own refusals are in
    `legs/dryrun/hvb-rehearse-kitbug.log`.
- **Q2. The copied instruments** carry the terminated round's rehearsal at the same blobs. Recommendation: re-run those
  drivers against this config (step 7) rather than accept carried evidence.
- **Q3. The outcome token** is the kit's SHIP-CAP (no-claim ship, DECL D-9.8 rule 4), not a new LAND token. Recommendation:
  keep it, because EXEC M-15's LAND template selects on SHIP-CAP.
- **Q4. ZC-Q0 reads every member,** wider than N-CAP (c)'s member 0. Recommendation: keep it (stricter).

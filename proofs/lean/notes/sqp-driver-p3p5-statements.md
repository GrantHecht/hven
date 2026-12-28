# SQP driver model: P3-P5 statements (statements-first)

Status: **code pin 907091f84** (the v0.2.1 release candidate). Its SQP and QP code is
byte-identical to `69dd2182c`, the pin these statements were drafted at (`git diff 69dd2182c
907091f84` touches only interior-point files and one QP test), so every anchor below reads the same
at both. Drafted 2026-12-17. §1 (P3): approved to prove 2026-12-17; **PROVED 2026-12-17;
REVIEWED 2026-12-17** (§1.11, review fix rounds §1.12). §2 (P4): **PROVED 2026-12-17; REVIEWED
2026-12-17** (§2.11); `sr2_unbounded` and `sr2_h_tendsto` are COMPLETE since 2026-12-18 (the
convergent witness at tolerance zero, §2.11 witness 5, REVIEWED 2026-12-18 by check). §2.12 (the
zero-step dichotomy, P5'c): **PROVED 2026-12-18; REVIEWED 2026-12-18**. §3 (P5): **PROVED
2026-12-18; REVIEWED 2026-12-18** (§3.13); its content witnesses (§3.12) REVIEWED 2026-12-18; the
second correction of 2026-12-18 (§3.13, end) REVIEWED 2026-12-18 by check; riders 1-8 of the
two-variable witness review (§3.13): REVIEWED 2026-12-18. §0 and the package as a whole (this note's
P3-P5 statements with the contract rows, sheets, worklist items and README entry they rest on):
REVIEWED 2026-12-18 by the final review, riders applied (§3.13, "Final review").

- The merged P1/P2 model (`GlobalizationProofs/SqpDriver*.lean`, notes
  `sqp-driver-p1p2-statements.md`) is pinned at `ef0cc6796` (tag `v0.2.0`). This note does not
  edit it, and it does not edit any contract sheet. §0 lists what a re-pin of that model to
  `69dd2182c` must change. §1 states P3, §2 P4 and §3 P5 against `69dd2182c`.
- Every P3, P4 and P5 signature below was type-checked against the merged modules with `sorry` bodies, in a
  scratch file outside the repository (never committed). §1 is proved (2026-12-17, §1.11), §2
  (2026-12-17, §2.11; §2.12 on 2026-12-18) and §3 (2026-12-18, §3.13).
- Abbreviations as in `contracts/README.md`: S = `src/sqp/sqp_solver.cpp`, SI =
  `include/hven/detail/sqp/sqp_solver_impl.h`, FH/FC = `funnel.h`/`funnel.cpp`, TRH =
  `trust_region.h`, RH = `restoration.h`, SER = `src/sqp/globalization/soc_elastic_restoration.cpp`,
  SO2C = `src/sqp/globalization/second_order_certificate.cpp`, AES =
  `src/sqp/assembly_eval_seam.cpp`, QIA/QIAC = `qp_inexact_acceptance.h`/`.cpp`. Unless a line
  says "old", every anchor is at `69dd2182c` (and so at `907091f84`); an `ef0cc6796` anchor is
  written `S@old:N`.
- Background (restated 2026-12-17 so that this note stands alone): P3-P5 were held on 2026-12-14
  for re-opening against the v0.2.1 driver, on three paths: the failure-step commit, the
  restoration hand-back gates, and the radius handling. §0 says what actually changed on each.
  Where a later section mentions the "design", it names a decision whose content that section
  states in full (for example the snapshot strengthening, `BoxInv`, §1.1); nothing here depends on
  a document outside the repository.

## 0. Re-pin delta of the P1/P2 model, `ef0cc6796` → `69dd2182c`

Status: REVIEWED 2026-12-18 (the final review re-checked the delta claim over the full diff
`ef0cc6796..907091f84` of the SQP, QP, model and core code, §3.13, "Final review").

### 0.1 What changed in the SQP code

`git log ef0cc6796..69dd2182c -- src/sqp include/hven/detail/sqp include/hven/sqp` has 13
commits (two of them merges, one interior-point only). Those that touch the driver's transition behaviour:

| Commit | Change | Effect on the model |
|---|---|---|
| `e63899189`, `a44c4bd00`, `2b0d3a9b9` (merged at `b22931ddb`) | **The answer guard.** Every kernel answer is checked where it enters the driver (S:2015, 2200-2218, 6370, 6417, 6523, 6781, 6889, 7078, the fallback's cold walks, the cap retry, the SOC re-solve, S:12867, 12932). A last check on the major's answer, after every producer, is at **S:10893** (`demote_unusable_optimal_answer`), before the stagnation projection (S:10900), `step_norm` (S:11285) and the zero-step test (S:11590-11592). The SOC answer gets the same check at **S:11738**. A refused answer becomes `kNumericalError`, keeps its `x`, and has its multipliers zeroed (`take_back_qp_answer`, QIAC:242-293). | QP-15 flips from "assumed; open code defect" to **enforced by code** (§0.3). No `Major` constructor changes: the oracle relation already admits a `numError` answer with any `p`. |
| `bd1bc921a` | **Experimental `sqp.trust_region_reset`** (registry id 19, default `false`): `start_of_iteration_radius(Δ) = max(Δ, restoration_restart_radius())` (S:12646-12653), applied at the solve start (**S:6194**, after W1/W2) and after the commit's growth (**S:12322**, on every commit, the failure step included). | W1/W2 and W7 change under the key; two new write sites in the radius census (FP-18). |
| `0b9ca066c` | **Experimental `sqp.trust_region_shrink_to_step`** (registry id 22, default `false`). `rejected_radius(Δ, s) = min(Δ, s)·½` under the key when both are finite, else `shrunk_radius(Δ)`; `rejection_hits_floor(Δ, s) = isfinite(Δ) ∧ rejected_radius(Δ, s) < Δmin` (S:12631-12644). Used by the reject branch's floor test (**S:11997**) and shrink (**S:12035**) with `s = row.step_norm`, and by the non-finite rollback's admission (**S:9566-9567**) and write (**S:9584**) with the snapshot's new field `rollback.step_inf` (S:5456-5460, armed at **S:12293**). The retry rung keeps `shrunk_radius` and `shrink_hits_floor` (S:10971, 11193, 11470). | X1, T13, X2, N1, N2, T1 and T6 (through `RB`) change under the key; `Snap` needs a step-norm field. |
| `5b7da3e57` | `FunnelStrategy::reset()` now clears `full_step_` and the last reject cause (FC:31-34). | `FunnelSt.reset` changes definitionally; no reachable-state effect (below). |
| `91f8ba9ad`, `e49129c57`, `35fcb01f1`, `d71b5343e`, `0a3f08e26` | Review repairs inside the QP certificate and the inexact rule, the problem-scaling header move, formatting, and option-stability wording. | None beyond re-anchoring. |

Off both experimental keys, `rejected_radius` is `shrunk_radius`, `rejection_hits_floor` is
`shrink_hits_floor` and `start_of_iteration_radius` is the identity (S:12631-12653, [R]). **So at
shipped defaults the driver's transition behaviour is the one the merged model transcribes.**
Every difference is either key-gated, or inside an oracle (the answer guard), or not reachable
(the funnel reset).

On the three paths the 2026-12-14 decision named:

- **Failure-step commit.** The gate S:11373-11410 is byte-identical. The commit
  (S:12243-12401) gains the `rollback.step_inf` snapshot (S:12293) and, under
  `trust_region_reset`, the post-growth `max(Δ, restart)` (S:12322). Default behaviour is
  unchanged. The answer guard can now hand the failure route a `numError` answer whose `x` was
  an optimal answer's: a broken multiplier block with a finite step passes `retryable`.
- **Restoration hand-back gates.** **UNCHANGED.** `enter_restoration` (S:7318-8903) differs from
  `S@old:7193-8771` only by an `HVEN_TESTING` block (S:8114-8120). The resume gate
  (S:8566-8583), the resume writes (S:8596-8633), the exits (S:8487-8515, 8654-8902), the restart
  radius (S:12655-12659) and the sub-driver options (S:7587-7675) are byte-identical.
- **Radius handling.** CHANGED, but only under the two default-off experimental keys.

### 0.2 `Major` constructors and model definitions

Legend: **UNCHANGED** means the same anchor lines; **RE-ANCHORED** means byte-identical content
at new lines; **CHANGED** means the code differs; **NEW** means new code the model must
transcribe. "Key" means the change is gated by an experimental key that is off by default.

| Constructor / definition | Old anchor → new anchor | Class | Note |
|---|---|---|---|
| `rollbackMeasure` (N1) | push 9447 → **9579**; lambda 9433-9473 → 9565-9605 | **CHANGED (key)** | admission S:9566-9567, write S:9584 read `rollback.step_inf`; `RB` and `rollbackState` need the key-gated forms |
| `nonfiniteIterate` (T1) | 9503 → **9635** (S:9629-9693) | **CHANGED (key)** | through `¬RB` only |
| `stopExitTest` (T3) | 10033 → **10165**; caller 10043 → 10175 | RE-ANCHORED | |
| `finishTest` (T2/T4) | 10047 → **10179** (S:10171-10232) | RE-ANCHORED | |
| `hfCert` (T5) | 10238 → **10370** | RE-ANCHORED | |
| `rollbackSubproblem` (N2) | caller 10242 → **10374** | **CHANGED (key)** | as N1 |
| `nonfiniteSubproblem` (T6) | 10276 → **10408** (S:10377-10409) | **CHANGED (key)** | through `¬RB` only |
| `stopBuild`, `stopDispatch`, `stopLadder` (T7) | callers 10283, 10496, 10956 → **10415, 10628, 11107** | RE-ANCHORED | |
| `ladderRung` (E1) | 11058 → **11209** (S:11182-11212) | RE-ANCHORED | rung shrink keeps `shrunk_radius` (S:10971); gate keeps `shrink_hits_floor` (S:11193) |
| `ladderFeasibleExit` (T8) | 11073 → **11224** | RE-ANCHORED | |
| `ladderRestoration` (E2) | 11102 → **11253**; candidate 11003-11012 → 11154-11163 | RE-ANCHORED | |
| `curvatureSwitch` (T9) | 11192 → **11343** | RE-ANCHORED | |
| `failureStep` (F1) | 11257 → **11408**; gate 11222-11259 → 11373-11410 | gate RE-ANCHORED; commit **CHANGED (key)** | the commit is `commitState` (row "commit" below) |
| `floorExitRouted`, `feasibleFailureExit`, `routedRestoration`, `routedRung`, `failureExit` (T10, T11, F3, F2, T12) | 11331, 11339, 11353, 11365, 11372 → **11482, 11490, 11504, 11516, 11523** (S:11469-11529) | RE-ANCHORED | the routed floor keeps `shrink_hits_floor` (S:11470) |
| `eqbHandoffZero` (Z0) | 11455 → **11606** | RE-ANCHORED | |
| `floorExitReject` (T13) | 11836 → **12003**; floor test 11830 → **11997** | **CHANGED (key)** | `rejection_hits_floor(Δ, row.step_norm)` |
| `floorRestoration` (X2) | 11853 → **12020** | **CHANGED (key)** | same floor test |
| `rejectShrink` (X1) | 11863 → **12030**; shrink 11864 → **12035** | **CHANGED (key)** | floor test and `rejected_radius(Δ, row.step_norm)` |
| `restoreVerdict` (X3) | 11894 → **12065** | RE-ANCHORED | |
| `accept` (A1-A6) | 11903 → **12074**; pipeline 11465-11773 → 11616-11937 | pipeline RE-ANCHORED; commit **CHANGED (key)** | the SOC re-solve gains the source guard (S:11729) and the last check (S:11738); the model's `socRan` already requires `socA.p.isSome` |
| commit `commitState` (C1) | 12121-12225 → 12292-12400 | **CHANGED (key)** + **NEW** field | `rollback.step_inf := row.step_norm` (S:12293, always written; read only under the key); `Δ := start_of_iteration_radius(grown Δ)` (S:12322) |
| C0 `stoppedState` | 12084-12115 → 12255-12286 | RE-ANCHORED | |
| `Init` / `InitRadius` (W1/W2) | 6089-6092 → 6190-6193, plus **S:6194** | **CHANGED (key)** | `max(·, restart)` under `trust_region_reset` |
| `FunnelSt.reset` | FC:20-31 → FC:20-35 | **CHANGED** | now `full := false` (FC:34). No reachable effect: `reset` runs only in `seedState` under `¬started`, and every reachable state with `started = false` has `funnel.full = false` (`Init` and the mirror companion `fs.isSome → started`). The code item that P1/P2 notes §7 item 8 recorded is closed by this commit; the line in `Init`'s docstring saying that `reset` does not clear the mode is stale. |
| `seedState`, `watchState` (P2-P5) | 9566-9614 → 9698-9746; 9624-9748 → 9756-9880 | RE-ANCHORED | |
| `buildState` (B1/B2) | 10130-10208 → 10262-10340 | RE-ANCHORED | |
| `qpState`, `dispatchState`, `optState` | 10280, 10405, 11380-11383 → 10412, 10537, 11531-11534 | RE-ANCHORED | |
| `restoStep`, `Resto`, `ResumeGate`, `resumeState`, `exitState`, `admitState`, `subCfg` | S@old:7193-8771 → S:7318-8903 | RE-ANCHORED | only `HVEN_TESTING` lines S:8114-8120 were inserted |
| `Label.pushSite` | all 22 | RE-ANCHORED | 9579, 9635, 10165, 10179, 10370, 10408, 11209, 11224, 11253, 11343, 11408, 11482, 11490, 11504, 11516, 11523, 11606, 12003, 12020, 12030, 12065, 12074; `end_with_attempt`'s push 9411 → 9543. `push_history(` appears 23 times at both pins. |
| `Cfg` | — | **NEW** fields needed | `trShrinkToStep`, `trReset : Bool` (`experimental_.trust_region_*`, inherited by the sub-driver: `ropts` is a copy of `opts_`, S:7587, and the constructor re-resolves the experimental keys from it, S:3318) |
| `Snap` | S@old:5359-5368 → S:5452-5464 | **NEW** field | `step_inf`. A `Rd`, since the default is NaN (S:5457) and `rejected_radius` takes the `shrunk` branch on a non-finite value. |

### 0.3 Contract rows P1/P2 consume

| Row | Class | New anchors / note |
|---|---|---|
| QP-1 | RE-ANCHORED | S:7082, 10699, 2468, 2530; the inexact rule's refusal is now `take_back_qp_answer` (QIAC:173 → 242-293): same `numError`, same zeroed multipliers, plus re-sized activity vectors that no row reads |
| QP-2 | **CHANGED → [R]** | sized on optimal: enforced by the same guard as QP-15 (`qp_answer_blocks_unusable` checks the sizes) |
| QP-5 | RE-ANCHORED | S:1314-1333 (box conjunct S:1327-1331) |
| QP-9 | RE-ANCHORED; census re-run | no listed field is written in the dispatch S:10418-10907; the answer guard writes engine state only (cache invalidation, `answer_refused`). New write sites outside the dispatch: `st.delta` at S:6194 and S:12322, `rollback.step_inf` at S:12293 |
| QP-13 | RE-ANCHORED | S:1339-1364, 10948-11007; clears S:8620, 11404, 11532 |
| QP-14 | RE-ANCHORED | S:1241-1249; QN form `qn_lift_bridge.cpp:135-145`; reads S:11380-11381, 11477-11478, 11566-11567. Still true; under the guard its premise on `optimal` is now unreachable |
| **QP-15** | **CHANGED: enforced by code at `69dd2182c`** | The dispatch answer: S:10893, after every producer (walk S:7078, SSN S:6370 with face refinements S:6417/6523, IPQP S:6781/6889, the cap retry and the certified fallback), before the projection (S:10900), `step_norm` (S:11285), the trial (S:11558) and the zero-step test (S:11590-11592). E3's projected answer: every rung answer is checked (S:2200, 2202, 2218), and `elastic_project` copies the sized, finite `head(n)` (SER:230). Tag [R]. The model's `p = none` reading of an optimal answer stops being a faithfulness premise: it becomes a contract row, **`QP_15`** (§1.2), which P3 consumes. Assert unchanged: S:11558. |
| EL-4, EL-6 | RE-ANCHORED | SER unchanged; S:11265-11268; SI unchanged |
| SOC-4 | RE-ANCHORED | S:11727-11728 (the guard follows at S:11738) |
| EV-2 | RE-ANCHORED | S:2967-2977 |
| FP-1 | **CHANGED (key)** | The reject and rollback pairs read `rejection_hits_floor`/`rejected_radius`, which evaluate ONE product, `fl(min(Δ, s)·0.5)`, in both (S:12639, 12643). So "not floor → written radius ≥ Δmin" stays exact in IEEE arithmetic [R]. The rung pair is unchanged (S:12623-12629). |
| FP-2, FP-3, FP-17 | RE-ANCHORED | growth S:12313-12319; restart S:12655-12659 |
| FP-4 | **CHANGED (key)** | S:6190-6194: `max(clamp(w, Δmin, Δinit), restart)` under `trust_region_reset`; still ≥ Δmin |
| FP-5 | RE-ANCHORED | every new write maps non-NaN to non-NaN: `max` of non-NaN values; `min(Δ, s)` only with both finite |
| FP-7, FP-8 | RE-ANCHORED | S:11590-11592; S:1371-1375 |
| FP-18 | **CHANGED** | Writes S:6190, 6192, **6194**, 8616, 9584 (new expression), 10971, 12035 (new expression), 12318, **12322**. Aliases S:5796, 6336, 6689. |
| RS-1 … RS-8, RS-13, RS-16, RS-17 | RE-ANCHORED | S:7339-7402, 8487-8549, 8566-8633, 12515-12594, 7587-7675, 3317-3318 |
| KM-3 | UNCHANGED | SI:628-649 |
| EQ-3, EQ-4, EQ-7, EQ-9 | RE-ANCHORED | the `eqb.on := true` site S@old:6200 → S:6302 |

### 0.4 Which merged P1/P2 statements would change

- **At shipped defaults (both experimental keys `false`): none.** No statement changes in form or
  truth. The re-pin is anchors plus docstrings:
  - `QpOut`, `ZeroStep`, `QP_14` and `accept_has_step` said, at `ef0cc6796`, that QP-15 was an
    open defect; QP-15 is enforced by code since `69dd2182c`, and these docstrings say so since
    the P1/P2 re-pin (`contracts/README.md` correction 35, merged here 2026-12-18).
  - `Init`'s docstring says that `reset` does not clear the mode.
  - FP-18's census gains two sites.
- **To cover the keys** (recommended, so that the model is faithful for every validated option
  value):
  - Add `Cfg.trShrinkToStep`, `Cfg.trReset` and `Snap.stepInf`, and the key-gated functions
    `rejected`, `rejectionHitsFloor`, `startRadius`.
  - Use them in `RB`, `rollbackState`, `shrinkState`, the X1/T13/X2 guards, `commitState` and
    `InitRadius`.
  - Then:
    - `rejectShrink_frame` (`SqpDriverStay`): conjuncts 2 and 3 are **FALSE under
      `trShrinkToStep`** as written (`s'.Δ = shrunk Δmax s.Δ`, `¬ shrinkHitsFloor Δmin s.Δ`).
      Restate them with `rejected` and `rejectionHitsFloor`.
    - `reject_floor_split`: its `↔ ¬ shrinkHitsFloor` is **FALSE under the key**. Restate it
      the same way.
    - `radius_ge_min_init/step/term/reach`, `shrunk_ge_of_not_floor` and the census
      `major_radius` stay TRUE. They need site lemmas for the two new writes and the two new
      expressions; FP-1 keeps the floor pair FP-exact.
    - `stay_run_bounded_count`, `stay_run_bounded_sharp`, `stay_run_bounded` and
      `se1_request_or_floorExit` stay TRUE, because `rejected ≤ shrunk` keeps the halving
      budget falling. The step `halvingBudget_shrunk` needs a `rejected` variant.
    - `Init`/`InitRadius` gain the `trReset` disjunct.
  - Unaffected: `rung_fresh`, `rung_at_floor`, every `book_*`/`entries_*`/`resume_*`/`accept_*`
    statement, `rollback_*`, `rej_reset_commit_resume`, `zero_commit_width_untouched`,
    `subCfg_valid`, `mirror_*`, `runMajor_cases/sound/complete`. Some proofs need the new
    definitions, but no statement changes.
- **`FunnelSt.reset`**: update it to `full := false`. No statement changes; `mirror_step`'s
  proof gets simpler.

## 1. P3: box invariance at every commit site, and the depth-1 restoration recursion

**Status: P3 approved to prove 2026-12-17; PROVED 2026-12-17; REVIEWED 2026-12-17** (§1.11, code pin
`907091f84`). **Review fix round 2026-12-17; REVIEWED 2026-12-17** (§1.12): the exact-box claim at the
accept commits is withdrawn (the box FINDING); QP-3, EL-5 and SOC-6 are restated relative, at the
engine tolerance `ε_QP`; the statements below are the CURRENT ones, marked `-- RESTATED
2026-12-17` where they changed, and §1.12 lists every change old → new. Three hypotheses are
dropped as unused (§1.11, marked `-- DROPPED` below). **Second review fix 2026-12-17; REVIEWED 2026-12-17**
(§1.12, "Second review fix"): QP-3 and SOC-6 take EL-5's form, so the three engine rows share one
(the certificate's reading at some magnitude `m ≥ ‖v‖∞`), and `StepScale` bounds that `m`; the
`kInexact` promotion's bound tolerance is corrected to `10 · qp.feasibility_tol`; the scaled-bridge
anchors of RS-20 are corrected.

**Scope (decided 2026-12-17).** P3 covers the shipped defaults: both experimental radius keys,
`sqp.trust_region_shrink_to_step` and `sqp.trust_region_reset`, are OFF. No P3 statement reads
the radius, so neither key changes a P3 statement (§1.7, last item). **`qp_mode`: all three modes
are covered** (`kWalk`, the default; `kSsn`; `kIpqp`; added 2026-12-17): the statements take the
engine tolerance `εQP` as a parameter, and QP-3's reading holds at `εQP = ε_QP(qp.feasibility_tol,
common.feasibility_tol)` on every route of the walk and on the face refinements of `kSsn`/`kIpqp`
([R]), and at `max(ε_QP, fb_tol)` on the SSN tier's own answer kept when its refinement is
refused ([I]; §1.12). **`hessian_mode`: both modes are covered** (`kExact`; `kLbfgsDamped`, added
2026-12-17 with the second review fix): under `kLbfgsDamped` every main, retry, SOC and rung solve
goes through `QnLiftBridge::solve`, the engine solves the LIFTED problem, and the certificate's
magnitude is the lifted primal's norm, `≥ ‖v‖∞`; QP-3, EL-5 and SOC-6 read the certificate at some
magnitude `m ≥ ‖v‖∞`, which covers it. **`advanced.elastic_rung_engine`: `kWalk` only** (the
default, `include/hven/sqp/sqp_options.h:240`; scoped 2026-12-18 at the final review). EL-5's [R]
engine reading is the walk's terminal certificate; under the experimental `kTier` each rung is
solved by the interior-point kernel (`solve_elastic_rung_on_tier`, S:1993-2037) and marked
`kOptimal` by `ipqp_exit_is_a_usable_step` (S:2018-2020), with no box certificate. No P3 statement
covers a parent run under `kTier` (§1.7). The restoration sub-driver forces `kWalk` (S:7651).

### 1.1 Type extensions (and only these)

`Sig`, `DState`, `Ans`, `Major` and `Oracles` are **unchanged**. P3 adds one structure beside
`Sig` and the predicates over it:

```lean
/-- EXTENSION (P3). The variable box as the engine reads it: `seam.lower()/upper()`, where the
rule for a missing bound was applied once at assembly (AES:28-30), so a bound beyond
`common.infinite_bound` is ±∞. Also the step box of a built subproblem (`qp.lower`, `qp.upper`:
a field of the opaque `QpCtx`). -/
structure BoxSig (σ : Sig) where
  lb : Fin σ.n → EReal
  ub : Fin σ.n → EReal
  hlu : ∀ i, lb i ≤ ub i
  lo : σ.QpCtx → Fin σ.n → EReal
  up : σ.QpCtx → Fin σ.n → EReal

def InBoxε (B : BoxSig σ) (ε : ℝ) (x : Vec σ.n) : Prop :=
  ∀ i, B.lb i - (ε : EReal) ≤ (x i : EReal) ∧ (x i : EReal) ≤ B.ub i + (ε : EReal)
def InStep (B : BoxSig σ) (ctx : σ.QpCtx) (ε : ℝ) (v : Vec σ.n) : Prop :=
  ∀ i, B.lo ctx i - (ε : EReal) ≤ (v i : EReal) ∧ (v i : EReal) ≤ B.up ctx i + (ε : EReal)
def BuildBox (B : BoxSig σ) (ctx : σ.QpCtx) (x : Vec σ.n) : Prop :=        -- BX-1
  ∀ i, B.lb i ≤ (x i : EReal) + B.lo ctx i ∧ (x i : EReal) + B.up ctx i ≤ B.ub i
def ClampSpec (B : BoxSig σ) : Prop := ∀ x, InBoxε B 0 (σ.clamp x)          -- BX-3
/-- The box tolerance: `feasTol` when the failure step is on, else 0 (the exact box). -/
def boxTol (cfg : Cfg) : ℝ := if cfg.qpFailureStep = true then cfg.feasTol else 0
def BoxInv (B : BoxSig σ) (ε : ℝ) (s : DState σ) : Prop :=
  InBoxε B ε s.x ∧ (∀ r, s.rollback = some r → InBoxε B ε r.x) ∧
    (∀ w, s.fs = some w → InBoxε B ε w.bx)
```

`BoxInv` covers the two snapshots that the rollback (N1/N2) and the watchdog revert (P5) move
`x` back to (the "snapshots strengthening": the invariant is stated on the snapshots too, not only
on the iterate).

The engine tolerance (added 2026-12-17, §1.12):

```lean
def kCertificateRowFactor : ℝ := 10           -- terminal_certificate.h:97
def kInexactAcceptanceFraction : ℝ := 1 / 10  -- qp_inexact_acceptance.h:64
def epsQP (qpFeasTol sqpFeasTol : ℝ) : ℝ :=   -- QIAC:65-66
  max (kCertificateRowFactor * qpFeasTol) (kInexactAcceptanceFraction * sqpFeasTol)
def certScale (b : EReal) (m : ℝ) : ℝ := max 1 (max |b.toReal| m)   -- terminal_certificate.cpp:280
def InStepRel (B : BoxSig σ) (ctx : σ.QpCtx) (ε m : ℝ) (v : Vec σ.n) : Prop :=
  ∀ i, B.lo ctx i - ((ε * certScale (B.lo ctx i) m : ℝ) : EReal) ≤ (v i : EReal) ∧
    (v i : EReal) ≤ B.up ctx i + ((ε * certScale (B.up ctx i) m : ℝ) : EReal)
def ScaleLe (B : BoxSig σ) (ctx : σ.QpCtx) (m S : ℝ) : Prop :=
  m ≤ S ∧ ∀ j, |(B.lo ctx j).toReal| ≤ S ∧ |(B.up ctx j).toReal| ≤ S
def StepScale (B : BoxSig σ) (εQP S : ℝ) (O : Oracles σ) : Prop :=   -- named hypothesis
  1 ≤ S ∧                                       -- RESTATED 2026-12-17 (second review fix)
    (∀ i q v, O.qp i q → q.status = .optimal → q.p = some v →
      ∃ m, ‖v‖ ≤ m ∧ InStepRel B i.ctx εQP m v ∧ ScaleLe B i.ctx m S) ∧
    (∀ i q r v, O.lad i q r → r.usable = true → r.proj.p = some v →
      ∃ m, ‖v‖ ≤ m ∧ InStepRel B i.ctx εQP m v ∧ ScaleLe B i.ctx m S) ∧
    (∀ i a v, O.soc i a → a.status = .optimal → a.p = some v →
      ∃ m, ‖v‖ ≤ m ∧ InStepRel B i.ctx εQP m v ∧ ScaleLe B i.ctx m S)
def QpStepIn (B : BoxSig σ) (η : ℝ) (O : Oracles σ) : Prop :=        -- the absolute form
  (∀ i q v, O.qp i q → q.status = .optimal → q.p = some v → InStep B i.ctx η v) ∧
    (∀ i q r v, O.lad i q r → r.usable = true → r.proj.p = some v → InStep B i.ctx η v) ∧
    (∀ i a v, O.soc i a → a.status = .optimal → a.p = some v → InStep B i.ctx η v)
def EngineExactBox (B : BoxSig σ) (O : Oracles σ) : Prop := QpStepIn B 0 O   -- named; NOT a code fact
def runTol (cfg : Cfg) (εQP S : ℝ) : ℝ := max (boxTol cfg) (εQP * S)
```

The P3 conformance of a major's answers follows `EqbConform`/`MajorEqb` (`SqpDriverStay`). It
gives the RECORDED readings their meaning:

```lean
structure BoxConform (B : BoxSig σ) (cfg : Cfg) (s : DState σ) (a : Ans σ) : Prop where
  build : BuildBox B a.qctx (buildState (preludeState cfg s a) a).x                       -- BX-1
  inBoxTol : a.inBoxTol = true → ∀ v, a.qs.p = some v → InStep B a.qctx cfg.feasTol v       -- BX-2
  b2 : ∀ x ev, a.b2 = some (x, ev) → x = σ.clamp (preludeState cfg s a).x                   -- BX-4
  sr : ∀ ε v, 0 ≤ ε → (qsE a).p = some v → InBoxε B ε ((dispS cfg s a).x + v) →
    InBoxε B ε a.srX                                                  -- BX-5; RESTATED 2026-12-17

def MajorBox (B : BoxSig σ) (cfg : Cfg) (O : Oracles σ) (c : Leaf) (s : DState σ)
    (r : Outcome σ) : Prop :=
  ∃ a ra, AnsOk cfg O s a ∧ RestoAnsOk cfg O s a ra ∧ runMajor cfg a ra s = (c, r) ∧
    BoxConform B cfg s a
def StepBox B cfg O s s' := ∃ c, MajorBox B cfg O c s (.cont s')
def ReachBox B cfg O := Relation.ReflTransGen (StepBox B cfg O)
```

For P3b (the recursion), three more objects:

- `subRunCfg`, a refinement of `subCfg`. `subCfg` is faithful for the radius only; the sub-solve
  also runs with no warm start (`sub.solve(wrapper, wrapper.start_point(), budget)`, S:8122) and
  with its own budget (S:7675).
- `Wrap`, the wrapper's map to the original variables and its start (RS-20).
- `SubChain`, the sub-solve chain: the first solve, then a regularized restart and escape
  restarts.

### 1.2 Contract rows: the five HELD rows re-pinned, and the new rows P3 needs

These are draft rows. The sheets are not edited here.

| id | P3 form (Lean) | Anchors at `69dd2182c` | Tag / assert |
|---|---|---|---|
| **QP-3** (re-pin; RESTATED 2026-12-17, again in the second review fix) | `QP_3 B εQP O := ∀ i q v, O.qp i q → q.status = .optimal → q.p = some v → ∃ m, ‖v‖ ≤ m ∧ InStepRel B i.ctx εQP m v`: off the step box by at most `εQP · max(1, |bound|, m)` per violated bound, `m` the certificate's `xmag` (the step's norm under `kExact`; the lifted primal's norm, `≥ ‖v‖∞`, under `kLbfgsDamped`); read at `εQP = epsQP qp.feasibility_tol common.feasibility_tol` | construction `seam.build_subproblem` (AES:837-838, via S:13466) and `build_subproblem_without_hessian` (AES:886-887, via S:7212, 13475); `detail::build_subproblem` (S:1203-1233) is not called by the driver; caller step limit only tightens (S:7101-7120: `max(lower, -lim)`, `min(upper, lim)`); engines: terminal_certificate.cpp:89, 106, 265-284, 409, 430; walk_engine.cpp:2413-2477 (polish), 375-388, 505 (face refinement); QIAC:65-66, 92, 151-163 (`kInexact` promotion); the guard S:10893 / QIAC:322-331 checks size and finiteness only. The premise `p = some v` on `optimal` is [R] (QP-15). | [R] construction; [R] engine on the walk and the face refinements; [I] the SSN tier's own answer (at `max(ε_QP, fb_tol)`). ASSERT @ S:10908 on the relative reading, route-aware (2026-12-18): `max(ε_QP, fb_tol)` on the SSN tier's own answer, the route the QP-3 TRACE records. |
| **QP-4** (re-pin) | unchanged (window). **Not consumed by P3**: the box needs no window. Carried to P5. | S:1377-1397, 10903; SER:73-75 (unchanged) | [I]; TRACE @ S:10908 as in the sheet |
| **EL-5** (re-pin; RESTATED 2026-12-17) | `EL_5 B εQP O := ∀ i q r v, O.lad i q r → r.usable = true → r.proj.p = some v → ∃ m, ‖v‖ ≤ m ∧ InStepRel B i.ctx εQP m v`, `m` the elastic QP's own `‖x‖∞` (slacks included, and the lift's auxiliaries under `kLbfgsDamped`; not modelled); the form QP-3 and SOC-6 share. Stated on `proj`, the answer E3 routes on: `elastic_project` sets `proj.x = qs_e.x.head(n)` (SER:230), which is `p_elastic` on a usable (optimal) rung. | SER:63-76 (rung x-block bounds `max(lower, c-w)`, `min(upper, c+w)`, a tightening toward the clamped origin), SER:221-262; S:11265-11268; the engine anchors of QP-3 | [R] build and projection; [R] engine on the walk. ASSERT @ S:11110 |
| **SOC-6** (re-pin; RESTATED 2026-12-17, again in the second review fix) | `SOC_6 B εQP O := ∀ i a v, O.soc i a → a.status = .optimal → a.p = some v → ∃ m, ‖v‖ ≤ m ∧ InStepRel B i.ctx εQP m v` (`m` as QP-3; the SOC solve goes through the lift under `kLbfgsDamped`, S:11720-11721). `i.ctx` is the major's context: `qpIn (dispS …)` carries `dispS.qp = a.qctx`. | SER:25-28, SOCH:28-31 (box copied); the **reduced branch** also copies it (`build_reduced_soc_subproblem` calls `build_soc_subproblem`, S:4906-4916), so P3 needs no `¬eqb.reduces` hypothesis; re-solve S:11706-11739 with the guard at S:11738 (size and finiteness only); the engine anchors of QP-3 | [R] build; [R] engine on the walk. ASSERT @ S:11816 |
| **SO-3** (re-pin, ε-form) | `SO_3 B ε Esc := ∀ x xe, Esc x xe → InBoxε B ε x → InBoxε B ε xe`. This is **stronger than the sheet**: it allows an `x` that is only ε-close. | SO2C:538-548 (`box_room`), 698-744, 751-753 (`t_box > 0` required), 769; driver S:8272-8444, escape restart S:8436-8441 | **[R] over ℝ**, by a coordinate check. With `0 < 4·t₁ ≤ t_box`, a coordinate with `d_j > 0` moves up but stays ≤ `up_j` (and ≥ `x_j ≥ lo_j - ε`); `d_j < 0` is symmetric; `d_j = 0` does not move. The clamp branch (SO2C:730) is exact. The checker reads `resto_base`'s DECLARED box (`check.model = &resto_base`, S:8279), which lies inside the effective box `B`, so the conclusion holds for `B` (2026-12-18). ASSERT @ S:8333: `refuted ∧ x_r` in the ε-box `→ x_escape` in the ε-box (the antecedent on the base point added 2026-12-18). |
| **QP-15** (new P3 form) | `QP_15 O := (∀ i q, O.qp i q → q.status = .optimal → q.p.isSome) ∧ (∀ i q r, O.lad i q r → r.usable = true → r.proj.p.isSome)` | §0.3 | **[R]**, enforced by code. ASSERT @ S:11558 |
| BX-1 | `BoxConform.build` | AES:837-838 (via S:13466) and AES:886-887 (via S:7212, 13475) (step box = box − x; re-anchored 2026-12-17: `detail::build_subproblem`, S:1203-1233, is not called by the driver); S:7109-7116 (tightening). `a.qctx` is built at the post-build point: B2 rebuilds after its clamp (S:10325-10330), and every other move of `x` marks the subproblem stale (`buildState` docstring census). | [R]. ASSERT @ S:10412: `lower + x ≥ lb`, `upper + x ≤ ub` componentwise, exact over ℝ; checked at FP-6's `16·ε·max(1, |bound|, ‖x‖∞)` (2026-12-18: an exact comparison is expected to fail by ulps) |
| BX-2 | `BoxConform.inBoxTol` (QP-5's recorded box conjunct, opened) | S:1327-1331, called with `common.feasibility_tol` (S:11378) | [R] transcription. UNIT exists (QP-5) |
| BX-3 | `ClampSpec B` | B2: `x.cwiseMax(seam.lower()).cwiseMin(seam.upper())` (S:10317); E2 candidate clamp (S:11154-11163); `lb ≤ ub` | [R]; exact in IEEE (`max`/`min` do not round) |
| BX-4 | `BoxConform.b2` | S:10314-10325 | [R] |
| BX-5 | `BoxConform.sr` (sub-driver only, experimental; ε-form, RESTATED 2026-12-17) | S:11883-11888 (`x_reset := x_trial`, then `reset_restoration_trial`); `reset_slacks` rewrites only the slack block to `max(0,·)/σ` with `σ ≥ 1` (SER:453-476); wrapper slack box `[0, +∞)` (SER:352-353) | [R] over ℝ; the slack block's `max(0,·)/σ ≥ 0` is exact in IEEE |
| RS-19 | `RS_19 B ε O := ∀ i o xr, O.sub i o → o.stopped = false → o.xr = some xr → InBoxε B ε i.x → (∀ c, i.cand = some c → InBoxε B ε c) → InBoxε B ε xr` | the resume (S:8566-8633) and the kept exit (S:8654-8902) both install `xr` | **discharged by P3b** (`rs19_of_subRefines`); stated as a row so that P3a stands alone; read at the run tolerance `runTol cfg εQP S` (2026-12-17) |
| RS-20 | `Wrap` fields. `orig` is `original_x` = `y.head(nx)` (SER:430-432). The wrapper box is the model box on the x-block and `[0, +∞)` on the slacks (SER:352-355). The start's x-block is `clamp(x_entry)`, or `x_entry` when the rows are not finite at the clamp (SER:357-392), and its slacks are `max(0,·)/σ ≥ 0` (SER:401-408). The sub-driver may then clamp its start too (`project_start_point` is inherited, S:4444-4470). | SER:345-432; S:7582-7604, 8122; nlp_model_assembly.cpp:269-270; AES:283-288 | [R] for the map, box and start. **[R] since 2026-12-17** (§1.12, N3): the parent's iterate and the wrapper's x-block share coordinates and effective box; `HeadWrap` carries these facts and `wrapBox_head` proves `WrapBox` from them. Only `WrapBox` is consumed: `Wrap.orig` and `Wrap.start` are unconstrained fields. |
| RS-21 | `Returned`: the point a sub-solve returns is the final state's `x`, a terminal state's `x`, or the best snapshot `st.mb.x`. The snapshot is taken from `st.x` after the watchdog (S:9949; the watchdog is S:9756-9880), so it is `(preludeState cfg s a).x` for some major. | `finish` S:13088-13108 with its callers S:12208 (`finish_best`), 12277, 12432, 12495, 12534, 12578; the non-finite exit S:9636-9637 (`st.out.x = st.x`, returned through S:9693 → 12402-12412) | **[R]** (census completed 2026-12-17, §1.12 N1): every caller passes `st.mb.x` or `st.x`. |

### 1.3 P3a statements: ε-box invariance at every commit site

Read these with ε = `runTol cfg εQP S = max(boxTol cfg, εQP · S)`: the engines' tolerance
`εQP · S`, widened to `feasTol` when the failure step is on. Every statement takes (RESTATED
2026-12-17) `QpBox B εQP S O := QP_3 B εQP O ∧ EL_5 B εQP O ∧ SOC_6 B εQP O ∧ QP_15 O ∧
StepScale B εQP S O ∧ 0 ≤ εQP`, and the invariant statements take `εQP · S ≤ ε`. The exact box
holds only under `EngineExactBox` (`accept_inBox_exact`, `box_reach_exact`). (Before: `QpBox B O
:= QP_3 B O ∧ EL_5 B O ∧ SOC_6 B O ∧ QP_15 O`, the exact rows.)

```lean
theorem MajorBox.major (hq : QP_14 O) (h : MajorBox B cfg O c s r) : Major cfg O c s r
theorem inBoxε_mono (h : ε ≤ ε') (hx : InBoxε B ε x) : InBoxε B ε' x
theorem step_lands (hb : BuildBox B ctx x) (hv : InStep B ctx ε v) : InBoxε B ε (x + v)
theorem boxTol_nonneg (hε : 0 ≤ cfg.feasTol) : 0 ≤ boxTol cfg
theorem box_init (h0 : Init cfg s₀) (hx : InBoxε B ε s₀.x) : BoxInv B ε s₀
theorem build_inv (hε : 0 ≤ ε) (hcl : ClampSpec B) (hbc : BoxConform B cfg s a)
    (hs : BoxInv B ε s) : BoxInv B ε (buildState (preludeState cfg s a) a)

-- the engine tolerance (new 2026-12-17)
theorem epsQP_default : epsQP (1 / 10 ^ 9) (1 / 10 ^ 6) = 1 / 10 ^ 7
theorem qpFeasTol_le_epsQP (hq : 0 ≤ qf) : qf ≤ epsQP qf sf
theorem inStepRel_of_inStep (hδ : 0 ≤ δ) (hδε : δ ≤ ε) (h : InStep B ctx δ v) : InStepRel B ctx ε m v
theorem inStep_of_inStepRel (hε : 0 ≤ ε) (h1 : 1 ≤ S) (hs : ScaleLe B ctx m S)
    (h : InStepRel B ctx ε m v) : InStep B ctx (ε * S) v
theorem rel_lower_of_tighter (hε : 0 ≤ ε) (hle : lo ≤ le) (hz : le = lo ∨ le ≤ 0)
    (h : le - ε * max 1 (max |le| m) ≤ v) : lo - ε * max 1 (max |lo| m) ≤ v     -- and _upper_
theorem window_lower (hlu : lo ≤ up) (hw : 0 ≤ w) :
    max lo (min (max 0 lo) up - w) = lo ∨ max lo (min (max 0 lo) up - w) ≤ 0  -- and _upper
theorem qpStepIn_of_qpBox (hq : QpBox B εQP S O) : QpStepIn B (εQP * S) O
theorem qpBox_of_exact (he : EngineExactBox B O) (h15 : QP_15 O) (hS : StepScale B εQP S O)
    (hε : 0 ≤ εQP) : QpBox B εQP S O

-- the commit sites
theorem accept_inBox (hq : QpBox B εQP S O)                                  -- RESTATED 2026-12-17
    (hb : MajorBox B cfg O (.accept k .commit) s (.cont s')) : InBoxε B (εQP * S) s'.x
theorem accept_inBox_exact (he : EngineExactBox B O) (h15 : QP_15 O)         -- new 2026-12-17
    (hb : MajorBox B cfg O (.accept k .commit) s (.cont s')) : InBoxε B 0 s'.x
theorem failureStep_inBoxTol
    (hb : MajorBox B cfg O (.failureStep v .commit) s (.cont s')) : InBoxε B cfg.feasTol s'.x
theorem rollback_inBox (hε : 0 ≤ ε) (hcl : ClampSpec B) (hs : BoxInv B ε s)
    (hb : MajorBox B cfg O (.rollback site) s (.cont s')) : InBoxε B ε s'.x
    -- DROPPED 2026-12-17: hε, hcl (unused; §1.11)
theorem resume_inBox (hε : 0 ≤ ε) (hcl : ClampSpec B) (hq : QpBox B εQP S O)  -- RESTATED
    (hεq : εQP * S ≤ ε) (hr : RS_19 B ε O)
    (hs : BoxInv B ε s) (hb : MajorBox B cfg O c s (.cont s')) (hres : c.resumes = true) :
    InBoxε B ε s'.x

-- the invariant (each RESTATED 2026-12-17: `QpBox B εQP S O` and `εQP * S ≤ ε`)
theorem box_step (hε : 0 ≤ ε) (hεt : boxTol cfg ≤ ε) (hcl : ClampSpec B) (hq : QpBox B εQP S O)
    (hεq : εQP * S ≤ ε) (hr : RS_19 B ε O) (hs : BoxInv B ε s)
    (hb : MajorBox B cfg O c s (.cont s')) : BoxInv B ε s'
theorem box_term (hε : 0 ≤ ε) (hcl : ClampSpec B) (hq : QpBox B εQP S O) (hεq : εQP * S ≤ ε)
    (hr : RS_19 B ε O) (hs : BoxInv B ε s) (hb : MajorBox B cfg O c s (.term arm s')) :
    InBoxε B ε s'.x                                   -- DROPPED 2026-12-17: hεt (unused; §1.11)
theorem box_reach (hε : 0 ≤ ε) (hεt : boxTol cfg ≤ ε) (hcl : ClampSpec B) (hq : QpBox B εQP S O)
    (hεq : εQP * S ≤ ε) (hr : RS_19 B ε O) (h0 : Init cfg s₀) (hx : InBoxε B ε s₀.x)
    (hreach : ReachBox B cfg O s₀ s) : BoxInv B ε s
theorem box_reach_boxTol (hft : 0 ≤ cfg.feasTol) (hcl : ClampSpec B) (hq : QpBox B εQP S O)
    (hr : RS_19 B (runTol cfg εQP S) O) (h0 : Init cfg s₀) (hx : InBoxε B (runTol cfg εQP S) s₀.x)
    (hreach : ReachBox B cfg O s₀ s) : BoxInv B (runTol cfg εQP S) s           -- the headline
theorem box_run_prefix (hε : 0 ≤ ε) (hεt : boxTol cfg ≤ ε) (hcl : ClampSpec B)
    (hq : QpBox B εQP S O) (hεq : εQP * S ≤ ε) (hr : RS_19 B ε O) (seq : ℕ → DState σ) (N : ℕ)
    (hstep : ∀ k < N, StepBox B cfg O (seq k) (seq (k + 1))) (h0 : BoxInv B ε (seq 0)) :
    ∀ k ≤ N, BoxInv B ε (seq k)
theorem box_reach_exact (hε : 0 ≤ ε) (hεt : boxTol cfg ≤ ε) (hcl : ClampSpec B)  -- new
    (he : EngineExactBox B O) (h15 : QP_15 O) (hr : RS_19 B ε O) (h0 : Init cfg s₀)
    (hx : InBoxε B ε s₀.x) (hreach : ReachBox B cfg O s₀ s) : BoxInv B ε s

-- exactness: refuted at F1, and the measure identity in ε-form
theorem exact_box_refuted_at_F1 :
    ∃ (σ : Sig) (B : BoxSig σ) (cfg : Cfg) (O : Oracles σ) (v : Verdict) (s s' : DState σ),
      0 ≤ cfg.feasTol ∧ ClampSpec B ∧ (EngineExactBox B O ∧ QP_15 O) ∧ RS_19 B 0 O ∧ -- RESTATED
      BoxInv B 0 s ∧ MajorBox B cfg O (.failureStep v .commit) s (.cont s') ∧ ¬ InBoxε B 0 s'.x
theorem boxViol1_le_of_inBox {l u x ε : ℝ} (hlu : l ≤ u) (hε : 0 ≤ ε)
    (h : l - ε ≤ x ∧ x ≤ u + ε) : boxViol1 l u x ≤ ε
theorem hFull_le_reach (hε : 0 ≤ ε) (hεt : boxTol cfg ≤ ε) (hcl : ClampSpec B)   -- RESTATED
    (hq : QpBox B εQP S O) (hεq : εQP * S ≤ ε) (hr : RS_19 B ε O) (h0 : Init cfg s₀)
    (hx : InBoxε B ε s₀.x)
    (hreach : ReachBox B cfg O s₀ s) (l u : Fin σ.n → ℝ) (hl : ∀ j, B.lb j = (l j : EReal))
    (hu : ∀ j, B.ub j = (u j : EReal)) (hval : ℝ) :      -- `hval` cancels (renamed from `h`)
    hval ≤ hval + ∑ j, boxViol1 (l j) (u j) (s.x j) ∧
      hval + ∑ j, boxViol1 (l j) (u j) (s.x j) ≤ hval + σ.n * ε
```

The annotations:

| Statement | Tag | Why |
|---|---|---|
| `MajorBox.major`, `inBoxε_mono`, `step_lands`, `boxTol_nonneg`, `box_init`, `boxViol1_le_of_inBox` | [provable]; **PROVED 2026-12-17; REVIEWED 2026-12-17** | definitional, or EReal and ℝ arithmetic |
| `build_inv` | [provable]; **PROVED 2026-12-17; REVIEWED 2026-12-17** | The seed arms `fs` with `bx := x`, and the watchdog records `bx := x`, so the snapshots stay in the box. The revert moves to `w.bx`. B2 is a clamp (BX-3, BX-4). |
| engine-tolerance lemmas (`epsQP_default`, `qpFeasTol_le_epsQP`, `inStepRel_of_inStep`, `inStep_of_inStepRel`, `rel_lower_of_tighter`/`_upper_`, `window_lower`/`_upper`, `qpStepIn_of_qpBox`, `qpBox_of_exact`) | [provable]; **PROVED 2026-12-17 (review fix round); REVIEWED 2026-12-17** | ℝ/EReal arithmetic; they carry the certificate's relative reading to the step box and to an absolute tolerance |
| `accept_inBox` (RESTATED 2026-12-17) | [provable], conditional on QpBox and BX-1/BX-5; **PROVED 2026-12-17; REVIEWED 2026-12-17** | **No pre-state hypothesis.** A QP step lands within `εQP · S` of the box from any `x`, because the step box is `box − x` (BX-1) and the step is within `εQP · S` of the step box (QP-3 with `StepScale`). The exact box needs `EngineExactBox` (`accept_inBox_exact`, new, same proof at `η = 0`). The routed answer is checked per site: A1/A2/A4/A5 read `a.qs` (QP-3) or E3's `proj` (EL-5); A3 reads `socA` (SOC-6); A6 rests on BX-5 and needs QP-15 for its base point. QP-15 is consumed **here only**. Without it, the model admits an optimal answer with `p = none` and an admitted slack reset whose base point has no box fact. |
| `failureStep_inBoxTol` | [provable], conditional on BX-1/BX-2; **PROVED 2026-12-17; REVIEWED 2026-12-17** | `retryable` gives `inBoxTol`. No pre-state hypothesis. |
| `rollback_inBox`, `resume_inBox` | [provable], conditional; **PROVED 2026-12-17; REVIEWED 2026-12-17** | The snapshot comes from `BoxInv`. The resume uses RS-19; the requester's point is ε-in-box by `build_inv`; the candidate is in the ε-box (E2's clamp, exact, BX-3; X2/X3's `xT = x + p` with an optimal `p`, within `εQP · S ≤ ε`, QP-3/EL-5). |
| `box_step`, `box_term`, `box_reach`, `box_reach_boxTol`, `box_run_prefix` (RESTATED 2026-12-17) | [provable], conditional schema (PROCESS rule 3); **PROVED 2026-12-17; REVIEWED 2026-12-17** | The case split is over the 26 constructors, through `runMajor_sound`. `box_term` covers the terminal states, including the kept restoration exit (RS-19) and the stopped C0 state. `box_reach_boxTol` is the headline at `runTol cfg εQP S`. |
| `box_reach_exact` (new 2026-12-17) | [provable], conditional schema on `EngineExactBox`; **PROVED 2026-12-17; REVIEWED 2026-12-17** | `box_reach`'s proof with the absolute rows at `η = 0`. |
| `exact_box_refuted_at_F1` (RESTATED 2026-12-17) | [provable]; refutation class **RULE-LEVEL** (PROCESS rule 4); **not reproduced on an engine**; **PROVED 2026-12-17; REVIEWED 2026-12-17** | The witness is a model run satisfying every P3 row in its strongest form (`EngineExactBox` with QP-15) in which the failure step commits `x + v` with `v` `feasTol/2` outside the step box. The gate S:1327-1331 admits any step within `feasTol` of the step box; no run in which an engine returns such a step has been recorded. Not SHIPPED-BEHAVIOUR. |
| `hFull_le_reach` (RESTATED 2026-12-17) | [provable]; **PROVED 2026-12-17; REVIEWED 2026-12-17** | The SF-5 measure identity in ε-form. `hval` is a free real that cancels (renamed from `h`, N5): the content is `0 ≤ Σ boxViol1 ≤ n·ε`. On the exact box it is `h_eq_full_on_box`, reached only under `EngineExactBox` with `qpFailureStep = false`. |

**Merged theorems discharged.**

- `SqpBoxInvariance.box_run_invariant` (:56):
  - its `hstep` is discharged by taking `sites := StepBox B cfg O` (the model's continuing
    majors);
  - its `hpres` is discharged by `box_step`, with `inBox := BoxInv B ε`, reduced to the oracle
    rows QP-3/EL-5/SOC-6 (relative, at `εQP`), `StepScale`, QP-15 and RS-19, at `ε ≥ εQP · S`;
  - its `h0` stays a hypothesis. It holds when `project_start_point` is on and the start is not a
    warm point (S:4444-4470, 4122).

  It is restated in **prefix form** (`box_run_prefix`). The `∀ k` form over an infinite
  continuing run is vacuous in this model (`isLeafRun_impossible`, notes §7 items 17 and 19), so
  it is not restated.
- The schema's code hypotheses:
  - **B1** (the QP box is hard): **NOT a code fact** (2026-12-17, the box FINDING, §1.12). In
    its exact form it is the named hypothesis `EngineExactBox`; what the code gives is QP-3,
    EL-5 and SOC-6 relative at `εQP`, plus BX-1, so the schema is discharged at `ε ≥ εQP · S`.
  - **B2** ("the failed-QP offer route requires the trial in-box"): **refuted as an exact
    statement** (`exact_box_refuted_at_F1`), and true in `feasTol` form
    (`failureStep_inBoxTol`).
  - **B3**: EL-5.
  - **B4**: RS-19, then P3b.
  - **B5**: `hx`.
- `SqpBoxInvariance.h_eq_full_on_box` (:90) becomes usable along runs. It is exact under
  `EngineExactBox` with `qpFailureStep = false`, and gives `h ≤ hFull ≤ h + n·ε` otherwise, with
  `ε = runTol cfg εQP S` (`hFull_le_reach`).

### 1.4 P3b statements: the depth-1 recursion `Sub := Major(role = sub)`

```lean
def subRunCfg (cfg : Cfg) (Δ : Radius) (sp : Bool) (budget : ℕ) : Cfg :=
  { subCfg cfg Δ sp with warmIngest := false, warmWidth := none, maxIter := budget }
theorem subRunCfg_fields (hv : cfg.Valid) (Δ : Radius) (sp : Bool) (b : ℕ) :
    (subRunCfg cfg Δ sp b).Valid ∧ (subRunCfg cfg Δ sp b).role = .sub ∧
      (subRunCfg cfg Δ sp b).Δmin = cfg.Δmin ∧ boxTol (subRunCfg cfg Δ sp b) = boxTol cfg

-- depth 1: a sub-driver's every restoration request is refused (RS-1), so `Sub` is never read
theorem sub_no_resume (hrole : cfg.role = .sub) (h : Major cfg O c s r) : c.resumes = false
theorem sub_box_reach (hrole : cfg.role = .sub) (hε : 0 ≤ ε) (hεt : boxTol cfg ≤ ε)
    (hcl : ClampSpec B) (hq : QpBox B εQP S O) (hεq : εQP * S ≤ ε)              -- RESTATED
    (h0 : Init cfg s₀) (hx : InBoxε B ε s₀.x)
    (hreach : ReachBox B cfg O s₀ s) : BoxInv B ε s            -- no RS-19 hypothesis

def Returned (B : BoxSig σ) (cfg : Cfg) (O : Oracles σ) (s : DState σ) (y : Vec σ.n) : Prop :=
  y = s.x ∨ (∃ c arm s', MajorBox B cfg O c s (.term arm s') ∧ y = s'.x) ∨
    (∃ a, y = (preludeState cfg s a).x)                                         -- RS-21
theorem returned_inBox (hrole : cfg.role = .sub) (hε : 0 ≤ ε)                  -- RESTATED
    (hcl : ClampSpec B) (hq : QpBox B εQP S O) (hεq : εQP * S ≤ ε) (hs : BoxInv B ε s)
    (hy : Returned B cfg O s y) :
    InBoxε B ε y                                      -- DROPPED 2026-12-17: hεt (unused; §1.11)

structure Wrap {σ' : Sig} (B : BoxSig σ) (B' : BoxSig σ') where               -- RS-20 [R]
  orig : Vec σ'.n → Vec σ.n
  start : Vec σ.n → Vec σ'.n → Prop
/-- The parent's iterate and the wrapper's x-block share coordinates and effective box: a NAMED
hypothesis of the generic statements, discharged for the code's wrapper shape by `wrapBox_head`
(2026-12-17; RS-20 [R]). -/
def WrapBox (W : Wrap B B') : Prop :=
  (∀ ε y, InBoxε B' ε y → InBoxε B ε (W.orig y)) ∧
    (∀ ε xe y, 0 ≤ ε → W.start xe y → InBoxε B ε xe → InBoxε B' ε y)
-- new 2026-12-17: the code's wrapper shape, its fields [R] (RS-20)
structure HeadWrap (B : BoxSig σ) (B' : BoxSig σ') where
  emb : Fin σ.n → Fin σ'.n
  lb_x : ∀ i, B'.lb (emb i) = B.lb i
  ub_x : ∀ i, B'.ub (emb i) = B.ub i
  lb_s : ∀ j, (∀ i, emb i ≠ j) → B'.lb j = ((0 : ℝ) : EReal)
  ub_s : ∀ j, (∀ i, emb i ≠ j) → B'.ub j = ⊤
def HeadWrap.wrap (H : HeadWrap B B') : Wrap B B' where
  orig y := fun i => y (H.emb i)
  start xe y := ∃ y₀, ((fun i => y₀ (H.emb i)) = σ.clamp xe ∨ (fun i => y₀ (H.emb i)) = xe) ∧
    (∀ j, (∀ i, H.emb i ≠ j) → 0 ≤ y₀ j) ∧ (y = y₀ ∨ y = σ'.clamp y₀)
theorem wrapBox_head (H : HeadWrap B B') (hcl : ClampSpec B) (hcl' : ClampSpec B') :
    WrapBox H.wrap

def SubSolve (W : Wrap B B') (cfg' : Cfg) (O' : Oracles σ') (xe xr : Vec σ.n) : Prop :=
  ∃ s₀ s y, Init cfg' s₀ ∧ W.start xe s₀.x ∧ ReachBox B' cfg' O' s₀ s ∧
    Returned B' cfg' O' s y ∧ xr = W.orig y
def SubOk (B' : BoxSig σ') (ε : ℝ) (cfg' : Cfg) (O' : Oracles σ') : Prop :=   -- RESTATED
  cfg'.role = .sub ∧ 0 ≤ cfg'.feasTol ∧ boxTol cfg' ≤ ε ∧
    (∃ εQP S, QpBox B' εQP S O' ∧ εQP * S ≤ ε) ∧ ClampSpec B'
inductive SubChain (W : Wrap B B') (ε : ℝ) (Esc : Vec σ.n → Vec σ.n → Prop) :
    Vec σ.n → Vec σ.n → Prop
  | solve   (cfg' O') (hok : SubOk B' ε cfg' O') (h : SubSolve W cfg' O' xe xr) : SubChain … xe xr
  | restart (h₁ : SubChain … xe x₁) (cfg' O') (hok : SubOk B' ε cfg' O')
      (h₂ : SubSolve W cfg' O' x₁ xr) : SubChain … xe xr            -- regularized, S:8152-8178
  | escape  (h₁ : SubChain … xe x₁) (he : Esc x₁ x₂) (cfg' O') (hok : SubOk B' ε cfg' O')
      (h₂ : SubSolve W cfg' O' x₂ xr) : SubChain … xe xr            -- escape, S:8434-8442

theorem subChain_inBox (hε : 0 ≤ ε) (hwb : WrapBox W) (hso : SO_3 B ε Esc)
    (h : SubChain W ε Esc xe xr) (hx : InBoxε B ε xe) : InBoxε B ε xr

/-- The depth-1 recursion as a refinement of the `Sub` oracle: every non-stopped answer with a
point ends a sub-solve chain entered at the requester's point or its candidate. -/
def SubRefines (W : Wrap B B') (ε : ℝ) (Esc : Vec σ.n → Vec σ.n → Prop) (O : Oracles σ) :
    Prop :=
  ∀ i o xr, O.sub i o → o.stopped = false → o.xr = some xr →
    ∃ xe, (xe = i.x ∨ i.cand = some xe) ∧ SubChain W ε Esc xe xr
theorem rs19_of_subRefines (hε : 0 ≤ ε) (hwb : WrapBox W) (hso : SO_3 B ε Esc)
    (h : SubRefines W ε Esc O) : RS_19 B ε O
theorem box_reach_depth1 (hft : 0 ≤ cfg.feasTol) (hcl : ClampSpec B)            -- RESTATED
    (hq : QpBox B εQP S O) (hwb : WrapBox W) (hso : SO_3 B (runTol cfg εQP S) Esc)
    (href : SubRefines W (runTol cfg εQP S) Esc O) (h0 : Init cfg s₀)
    (hx : InBoxε B (runTol cfg εQP S) s₀.x) (hreach : ReachBox B cfg O s₀ s) :
    BoxInv B (runTol cfg εQP S) s
theorem box_reach_depth1_head (H : HeadWrap B B') (hft : 0 ≤ cfg.feasTol)          -- new
    (hcl : ClampSpec B) (hcl' : ClampSpec B') (hq : QpBox B εQP S O)
    (hso : SO_3 B (runTol cfg εQP S) Esc) (href : SubRefines H.wrap (runTol cfg εQP S) Esc O)
    (h0 : Init cfg s₀) (hx : InBoxε B (runTol cfg εQP S) s₀.x)
    (hreach : ReachBox B cfg O s₀ s) : BoxInv B (runTol cfg εQP S) s
```

The annotations:

| Statement | Tag | Why |
|---|---|---|
| `subRunCfg_fields` | [provable]; **PROVED 2026-12-17; REVIEWED 2026-12-17** | from `subCfg_valid`; `subCfg` changes neither `feasTol` nor `qpFailureStep` |
| `sub_no_resume` | [provable]; **PROVED 2026-12-17; REVIEWED 2026-12-17** | `RefuseEntry` with `role = sub` and `allRows = false` |
| `sub_box_reach` | [provable]; **PROVED 2026-12-17; REVIEWED 2026-12-17** | `box_reach`'s proof with the resume case empty; the base case of the recursion needs no `Sub` row |
| `returned_inBox` | [provable]; **PROVED 2026-12-17; REVIEWED 2026-12-17** | the three branches of RS-21; the post-prelude point is `x` or `w.bx` |
| `subChain_inBox` | [provable], conditional on `WrapBox`; **PROVED 2026-12-17; REVIEWED 2026-12-17** | induction on the chain: `WrapBox` for the start and the map, `sub_box_reach` for each link, SO-3 (ε-form) for escapes |
| `rs19_of_subRefines`, `box_reach_depth1` | [provable], conditional on `SubRefines` and `WrapBox`; **PROVED 2026-12-17; REVIEWED 2026-12-17** | P3a plus P3b |
| `WrapBox` | a NAMED hypothesis of the generic statements; **[R] for the code's wrapper since 2026-12-17**: discharged by `wrapBox_head` from `HeadWrap`, whose fields are read (§1.12, N3) | the wrapper repeats `resto_base`'s declared box (SER:352-355; equality_basis.cpp:1404-1405), the sub-solve's bridge normalizes it under the parent bridge's threshold (S:7593; nlp_model_assembly.cpp:269-270) as the parent's lay did (AES:283-288), and the sub-solve runs unscaled in the parent's variables (S:7600, 7604; S:4072-4073; on a column-scaled parent, the scaled bridge S:4226-4232 handed to `solve_impl` at S:4265). Kept out of the definition of `Wrap` so that every generic signature that uses it says so |
| `wrapBox_head`, `box_reach_depth1_head` (new 2026-12-17) | [provable]; **PROVED 2026-12-17; REVIEWED 2026-12-17** | coordinatewise: the x-block by `HeadWrap`'s box agreement and BX-3; the slacks `≥ 0` against `[0, +∞)`; a clamped start by BX-3 on the wrapper |
| `SubRefines` itself | **[I], pending the test item P3-SUB** (2026-12-17; was "[empirical]", a tag then undefined: `contracts/README.md` now defines it, and P3-SUB has not yet run), a code-structure hypothesis | it states that `run_phase`'s answer is a chain of real sub-driver solves on the wrapper, with each link's `Major` run conforming (`MajorBox` under `subRunCfg`). To be checked by the registered test item P3-SUB below, not proved |

Two notes on `SubRefines`. First, it **replaces the oracle by the model**: a `Sub` answer used by
a resume or a kept exit is the end of `Major(role = sub)` runs. The
model then shows RS-19, which before was a `Sub` contract the sheet listed as NOT promised.
Second, the hypothesis is **assertable**, and the assertion is a registered test item (to be
entered in `contracts/LINUX-WORKLIST.md` under `restoration-subsolve.md` when the sheets are next
edited), in the worklist's line format:

- **P3-SUB** | TRACE @ S:8122 (first solve), S:8173 (regularized restart), S:8440 (escape
  restart), and LBL-0 on the sub-driver's own push sites | per restoration entry, emit the chain:
  for each link, its start point (the wrapper start's x-block), its returned point (`run_phase`'s
  `x_r` before S:8516) and the sub-run's per-major leaves. The replay asserts: (i) the first
  link's start is `clamp(x_entry)` or `x_entry` or the accepted candidate (RS-20, EV-7); (ii) each
  later link starts at the previous link's returned point (restart) or at the probe's escape
  point (escape, SO-3); (iii) every sub-major matches its `Major` constructor under
  `subRunCfg` with the guard true on the recorded readings (LBL-0); (iv) the entry's `x_r` is the
  last link's returned point mapped by `original_x` (SER:430-432). A failure of (i)-(iv) is a
  counterexample to `SubRefines` on that entry.

Depth 1 is by construction. `allow_restoration_ = false` on the sub-driver (S:3317-3323, RS-14)
makes `sub_no_resume` hold, so the recursion never reads `O'.sub`. The all-rows continuation is
a second `O.sub` call at the parent level (RS-13), and RS-19 covers it with `cand = none`.

### 1.5 PROCESS rule 6: satisfiability witness plan

Each hypothesis set must be shown satisfiable on a realizable problem. The plan extends the P2
consistency model `SqpDriverP2Model` (one equality row, `f(x) = (1-2x)²`, `c(x) = 1-x`, run
`x = 0, 0, ½, ¾`).

*2026-12-17, as carried out (§1.11):* item 1 cannot sit on `cmSig` itself. `cmSig.QpCtx = Unit`,
so the step box cannot depend on the build point, and `cmSig.clamp = id`, so `ClampSpec` fails for
the box `[0, 1]`. The witnesses use `bxSig`: `cmSig` with `QpCtx := ℝ` (the build point) and the
clamp onto `[0, 1]`, with the same problem, configuration and answers; the five-major P2 run is
rebuilt on it. Item 3 runs on `cmCfg` (the parent's majors 0-2 of that run), not `cmCfgS`.

1. **Box.** `BoxSig` on `cmSig` with `lb = 0`, `ub = 1`, and the step box `lo = -x`,
   `up = 1 - x`, which is the context's x-dependence. `ClampSpec` holds by construction. The run
   stays in `[0, 1]`. Apply `box_reach_boxTol` to the P2 run (`p2_accept_between`, five majors,
   two resumes), with `RS_19` discharged on that run's `Sub` answers (`xr ∈ [0, 1]`).
   NON-DEGENERATE in its box readings: every QP step is inside its radius and its step box.
2. **F1 refutation.** For `exact_box_refuted_at_F1`, a one-major failure-step commit from
   `x = 1`, with `p = feasTol/2` and `inBoxTol = true`, judged as an h-accept. Labelled
   DEGENERATE in its QP reading: the answer is admitted by the relation, not produced by an
   engine.
3. **Recursion.** A `SubChain.solve` witness. Sub-signature `σ'` with `n' = 2`: `x` and one
   slack pair collapsed to a single slack, box `[0,1] × [0, ∞)`, `orig = head`. One sub-major
   on `subRunCfg cmCfgS …` ends in a feasible resume. `SubRefines` holds for the oracle that
   admits exactly that answer. Also an `escape` witness with an `Esc` admitting one in-box
   point, so that `SO_3` is exercised.
4. Applied: every theorem of §1.3-§1.4 except `exact_box_refuted_at_F1`, which is itself the
   witness.

**What stays unexercised** (rule 5). No witness above exercises:

- `fs` armed (the warm full-step mode), so `BoxInv`'s third conjunct (the watch snapshot) and the
  watchdog revert's move to `w.bx` are exercised by no run;
- a B2 move (`BoxConform.b2`, BX-3/BX-4);
- an E3 (elastic) commit and an SOC commit, so EL-5 and SOC-6 are consumed by no witness;
- the slack reset (BX-5), a sub-driver-only path;
- a regularized restart and an all-rows continuation (`SubChain.restart`, RS-13);
- a scaled parent: the wrapper's box agreement (`HeadWrap`, 2026-12-17) is exercised on an
  unscaled solve only;
- an F1 commit that stays INSIDE the exact box, and a failure step at all on the main run (item 2
  is a one-major refutation, not a run);
- a box with an infinite bound (`EReal` `±⊤`);
- the effective-box rule (a declared bound beyond `common.infinite_bound`);
- (added 2026-12-17, review fix round, N8) RS-19's second installer, the kept restoration exit
  (both witness sub-solves resume);
- the N2 rollback (the rollback witness is N1);
- the X2, X3 and F3 restoration requesters (both witness resumes are E2);
- a step box strictly tighter than `box − x` (the caller step limit, S:7101-7120; every witness
  build has `lo = lb − x`, `up = ub − x`);
- `hessian_mode = kLbfgsDamped`: its builder (`build_subproblem_without_hessian`, AES:886-887 via
  S:7212) and its lift (`QnLiftBridge::solve`; the model distinguishes neither the builders nor
  the modes);
- `qp_mode = kSsn` and `kIpqp` (the witness oracle families are mode-agnostic; no witness reads a
  face refinement or the SSN tier's own answer);
- the off-box tolerance itself is unexercised (witnesses run at ε > 0 on exact-engine oracles):
  no engine answer sits OFF the step box within `εQP`, and no scale `S > 1`; the witness steps are
  exact, so the relative rows hold at `εQP = εW > 0` through `inStepRel_of_inStep`, not by a step
  the exact rows would refuse;
- (added with the second review fix, 2026-12-17) a certificate magnitude `m > ‖v‖∞`: every witness
  reads QP-3, EL-5 and SOC-6 at `m = ‖v‖∞` (the lift's auxiliaries and the elastic slacks are not
  modelled).

### 1.6 PROCESS rule 7: tolerance gaps, repeated in every docstring that claims code behaviour

- **The engine tolerance** (added 2026-12-17). An optimal step is certified off the step box by
  up to `εQP · max(1, |bound|, ‖x_QP‖∞)` (QP-3, EL-5, SOC-6), `x_QP` the primal the engine solves
  for (the step; the lifted primal under `kLbfgsDamped`; with the slacks on the ladder). This is a tolerance of the CODE,
  carried by the model through `εQP` and the scale bound `S`; it is not a gap between model and
  code. Every docstring that claims commit-site behaviour states it.
- **FP-6, the rounding gap.** The step box is `fl(l − x)`, `fl(u − x)` (AES:837-838, 886-887),
  so `fl(x + v)` can sit ulps beyond what the ℝ model says. `step_lands` is exact over ℝ. B2 (S:10314) repairs it only when the next
  subproblem is non-finite and the excess is at most `16·ε_mach·max(1, |bound|, ‖x‖∞)`
  (S:3057-3068). No commit projects (S:12359). In IEEE arithmetic the invariant holds up to that
  rounding, **not bounded by the model**. The ε-box TRACE of FP-6 (`box_violation_inf(x)` per row,
  `≤ 16·ε·scale` outside F1, `≤ feasTol` after F1) is the evidence channel.
- **The F1 tolerance.** `feasTol` is `common.feasibility_tol` (S:11378), an absolute
  per-coordinate slack. It is not scaled.
- **SO-3's ε-form** is over ℝ. `x + t·d` rounds (FP-6, the same gap).
- **FP-9** for `hFull_le_reach`: `h` is an FP sum; the identity is over ℝ.
- **The effective box.** The box is the engine's, so a declared bound beyond
  `common.infinite_bound` is not enforced (AES:28-30). That is shipped behaviour, not a gap of
  the model. The statements are about the effective box.
- **Scope.** The usual exclusions apply: `strategy = FunnelStrategy`, production build only, and
  exception unwinding out of scope. The `HVEN_TESTING` seam `perturb_restoration_walk_step`
  breaks QP-3 in the test build (QP-12), and the v0.2.1 corruption injectors run before the
  answer guard, so a box replay runs with every seam at its default.

### 1.7 What P3 does NOT cover

- **The returned point of the main solve.** `finish_best` returns `st.mb.x`, in the box by
  RS-21's argument. A restoration-exit arm may return the pre-restoration point. P3 states
  nothing about the returned point at the main level; `box_term` covers terminal states only.
- **The start point.** `hx` stays a hypothesis: a warm point is not projected (the solve start
  takes `x = warm_ingest ? warm.x : x0`, S:6091, after the `x0`-only projection S:4444-4470;
  corrected 2026-12-18 from S:4122, the column-scaling rule), and `project_start_point = false` is
  legal.
- **`advanced.elastic_rung_engine = kTier`** (added 2026-12-18). A tier-solved rung is `kOptimal`
  on `ipqp_exit_is_a_usable_step` (S:2018-2020), with no box certificate, so EL-5's engine half is
  not established for it; P3 is stated for `kWalk`, the default (§1, scope).
- **Trial points that are not committed**: rejected trials, SOC trials whose SOC was not
  promoted, and rollback-abandoned points while they are current. The point the rollback
  abandons is the committed `s'.x` of the previous major, which is covered.
- **The window** (QP-4). It is not consumed here; it is carried to P5.
- **Multipliers, bound activity, `tr_active`.**
- **The engines' box exactness.** It is NOT a code fact (the box FINDING, §1.12); P3 states the
  exact box only under the named hypothesis `EngineExactBox`.
- **The FP-6 TRACE bound `16·ε·scale` outside F1** (`floating-point.md`, pinned `ef0cc6796`, not
  edited here): with the engine tolerance an accept commit may exceed it; the BOX-COMMIT trace
  (LINUX-WORKLIST, 2026-12-17) is the evidence channel for accept commits.
- **The experimental keys.** They do not move `x`, so P3 holds under them. P3 is stated against
  the P1 model, which transcribes the keys off (§0.4); the radius is not read by any P3 statement.

### 1.8 Type-check status

All 25 declarations type-check with `sorry` bodies against `GlobalizationProofs.SqpDriverCases`
and `GlobalizationProofs.SqpBoxInvariance` (scratch file outside the repository; `lake env lean`,
2026-12-17), with no error. The P3a signatures needed two corrections, both made before this
draft:

1. `QP_15` was added to `QpBox`. Without it `accept_inBox` is false of the model, in the A6 case.
2. `box_step`/`box_reach` take a general `ε ≥ boxTol cfg`. The sub-run starts in the parent's
   ε-box, not its own.

Third correction, 2026-12-17 (§1.10): `WrapBox` split out of `Wrap`.

### 1.9 Estimate

| Item | Lines |
|---|---|
| P3a definitions, rows, `build_inv`, site lemmas, `box_step`/`box_term` (26-way split) | ≈420 |
| P3a `exact_box_refuted_at_F1` witness, measure corollary | ≈180 |
| P3b `subRunCfg`, `sub_no_resume`, `returned_inBox`, `subChain_inBox`, `rs19_of_subRefines` | ≈260 |
| rule 6 witnesses (§1.5) | ≈300 |
| **P3 total** | **≈1,160** |

If the re-pin of §0.4 adopts the keys, P3's proofs are unaffected: no P3 statement reads `Δ`.

### 1.10 Edits of 2026-12-17 (no statement's content changed)

1. Scope line and status line at the head of §1.
2. **The column-scaling coordinate identity is a named hypothesis.** It was folded into the
   definition of `Wrap` (fields `orig_inBox`, `start_inBox`). Those fields moved into a separate
   `WrapBox W : Prop`, and the three signatures that used them now take `(hwb : WrapBox W)`:
   `subChain_inBox`, `rs19_of_subRefines`, `box_reach_depth1`. A `Wrap` with the old fields is
   exactly a `Wrap` with `WrapBox` true, so the content of each statement is the same; only where
   the hypothesis is visible changed. `SubSolve`, `SubChain` and `SubRefines` are unchanged.
   Re-type-checked (scratch file, `lake env lean`, 2026-12-17): all 26 declarations (the 25 of
   §1.8 plus `WrapBox`), no error.
3. `SubRefines` stays [empirical]; its trace assertion is written out as the registered test
   item P3-SUB (§1.4).
4. `exact_box_refuted_at_F1` keeps RULE-LEVEL and now says "not reproduced on an engine".
5. §1.5 lists what stays unexercised.

### 1.11 Proof status (2026-12-17; REVIEWED 2026-12-17)

Code pin **`907091f84`** (SQP and QP code byte-identical to `69dd2182c`). Scope: both experimental
radius keys off. Everything below is **PROVED 2026-12-17; REVIEWED 2026-12-17** (PROCESS rule 2), in the
namespace `GlobalizationProofs.SqpDriver`.

**Modules** (registered in `GlobalizationProofs.lean`):

| Module | Content |
|---|---|
| `GlobalizationProofs/SqpDriverBox.lean` | P3a: §1.1-§1.2 definitions (verbatim), the §1.3 theorems except `exact_box_refuted_at_F1` |
| `GlobalizationProofs/SqpDriverDepth1.lean` | P3b: `SO_3` and the §1.4 definitions (verbatim), the §1.4 theorems |
| `GlobalizationProofs/SqpDriverBoxModel.lean` | `exact_box_refuted_at_F1`; the rule-6 witnesses of P3a |
| `GlobalizationProofs/SqpDriverDepth1Model.lean` | the rule-6 witnesses of P3b |

**The §1.3-§1.4 statements and their Lean names.** Every statement is proved as written, under its
§1 name, apart from the three drops below. P3a (`SqpDriverBox`): `MajorBox.major`, `inBoxε_mono`,
`step_lands`, `boxTol_nonneg`, `box_init`, `build_inv`, `accept_inBox`, `failureStep_inBoxTol`,
`rollback_inBox`, `resume_inBox`, `box_step`, `box_term`, `box_reach`, `box_reach_boxTol`,
`box_run_prefix`, `boxViol1_le_of_inBox`, `hFull_le_reach`; `exact_box_refuted_at_F1`
(`SqpDriverBoxModel`). P3b (`SqpDriverDepth1`): `subRunCfg_fields`, `sub_no_resume`,
`sub_box_reach`, `returned_inBox`, `subChain_inBox`, `rs19_of_subRefines`, `box_reach_depth1`.

**Dropped hypotheses** (a statement carries only what its proof uses):

- 2026-12-17: `rollback_inBox` drops `hε` and `hcl`. The restored point is a snapshot, which
  `BoxInv` covers; no clamp and no widening is involved.
- 2026-12-17: `box_term` drops `hεt`. No terminal leaf commits a failure step: F1's `·STOPPED` arm
  keeps `x` (C0, S:12255-12286).
- 2026-12-17: `returned_inBox` drops `hεt`, for the same reason (its terminal branch is `box_term`'s).

**Side conditions added: none.** No statement is false or unprovable as written, and no merged
definition or statement was changed.

**Proof route.** `MajorBox` is stated over `runMajor` with the answers in hand, so the case split
follows the cascade `branch` (the pattern of `eqb_on_step`), not the `Major` constructors:
`branch_path` records what the cascade knows at each leaf (`BrPath`), and `runMajor_box` covers the
26 leaves and the unreachable `junk` branch in one lemma (`OutBox`: the invariant on a continuing
state, with the failure-step commit in the `feasTol` box; the ε-box on a terminal state's point).
The restoration shell goes through `restoStep_box`, which takes "RS-19 or `role = sub`" so that the
sub-driver's base case (`sub_box_reach`) needs no RS-19. `restoStep_cases` restates the merged
`restoStep_admitted` with the continuation's guard `o₁.r3` kept, which the `Sub` admission of `o₂`
needs. The helper lemmas are public and audited (`box_step_of`, `box_term_of`, `box_reach_of`,
`xT_inBox`, `qsE_step`, `f1_inBoxTol`, `restoStep_box`, `resto_out`, `subSolve_inBox`,
`resto_sub_refused` and the frame lemmas of `SqpDriverBox`).

**Witnesses** (PROCESS rules 5 and 6; details in the module docstrings):

1. **The box on the P2 run.** On `bxSig` (§1.5, the 2026-12-17 line: `cmSig` with `QpCtx := ℝ` and
   the clamp onto `[0, 1]`), the five majors of `p2_accept_between` are box-conforming majors
   (`bx_run5`) for the oracle family `bxO`, with `Sub` answers in the box. NON-DEGENERATE in its box
   readings (BX-1 holds at every build point, `bx_conform`). Applied: `box_reach_boxTol`,
   `box_init`, `box_run_prefix` (`p3_box_run`); `accept_inBox` (A1, A2), `resume_inBox` (both
   resumes), `box_step`, `build_inv`, `MajorBox.major` (`p3_commit_sites`); `hFull_le_reach`
   (`p3_hFull`); `step_lands`, `inBoxε_mono`, `boxTol_nonneg`, `boxViol1_le_of_inBox`
   (`p3_arith`); `rollback_inBox` on a `ROLLBACK/MEASURE` from `bxS2` (`p3_rollback`, DEGENERATE in
   its recorded `kf = false`, as `cm_majorRb`); `box_term` on a `FINISH_TEST/LIMIT/TIME` at the end
   of the run (`p3_term`; a time limit is an environment reading).
2. **The F1 refutation** (`exact_box_refuted_at_F1`): one failure-step commit from `x = 1` with the
   step `feasTol/2 = 1/2000` outside the step box `[-1, 0]`, judged an h-accept (`f1_judge`). Its
   problem is its own, `f(x) = -x`, `c(x) = 2 - x` (the row's root lies outside the box, so the
   linearised QP is infeasible in the box): with the P2 problem an outward step at either bound
   raises both `f` and `h`, so the gate would need a recorded `pred > 0` that the problem's own
   linear model contradicts, whereas here `pred = -g·p = 1/2000` is the linear model's. DEGENERATE
   in its QP reading (the `iterLimit` answer is admitted, not produced). RULE-LEVEL; not reproduced
   on an engine. `failureStep_inBoxTol` is applied to it (`f1_inBoxTol_witness`).
3. **The recursion** (`SqpDriverDepth1Model`): a wrapper signature `wSig` (`x` and one slack, box
   `[0, 1] × [0, +∞)`, `orig = head`); one NON-DEGENERATE sub-major on `subRunCfg cmCfg 1 false 97`
   (the LP's own step from `(½, ½)` to `(1, 0)`, an f-accept); the chain `SubChain.solve` from
   `x = ½` to `x_r = 1`; a parent run (majors 0, 1 of witness 1, then an E2 FEASIBLE resume at
   `x_r = 1`) whose `Sub` admits exactly that answer at that request, so `SubRefines` holds by
   construction (`d_subRefines`). Applied: `subRunCfg_fields`, `sub_no_resume`, `sub_box_reach`,
   `returned_inBox` (`p3b_sub`); `subChain_inBox`, `rs19_of_subRefines` (`p3b_chain`);
   `box_reach_depth1` (`p3b_depth1`).
4. **An escape** (`wEscChain`, `SubChain.escape`): `Esc` admits one in-box point, `x = 1`, re-solved
   by a zero-major sub-solve (DEGENERATE: the escape starts at an optimal point). `subChain_inBox` is
   applied to it, so SO-3 is exercised.

**What stays unexercised** is §1.5's list, unchanged, with these readings: the B2 move, the watch
(`fs` armed), the E3 and SOC commits, the slack reset, the regularized restart and the all-rows
continuation, a scaled wrapper, an F1 commit inside the exact box or on a run, an infinite bound and
the effective-box rule. Also: a sub-run longer than one major, and RS-21's terminal and
best-snapshot branches (both sub-solves return the final state's point).

**Rows and test items.** New sheet `contracts/box.md` (BX-1..BX-5); RS-19..RS-21 appended to
`contracts/restoration-subsolve.md`; `contracts/README.md` counts 124 → 132 rows (111 → 119
assertable, 13 not); `contracts/LINUX-WORKLIST.md` gains BX-1..BX-5, RS-19..RS-21 and the test item
P3-SUB. The re-pinned forms of QP-3, EL-5, SOC-6, SO-3 and QP-15 (§1.2) are compiled in
`SqpDriverBox`/`SqpDriverDepth1`; their sheet rows are not edited here.

**Audit.** `globalization-axioms.txt`: 985 → 1159 entries (174 appended, every theorem of the four
modules); the earlier file is a byte-identical prefix; every new entry depends on
`[propext, Classical.choice, Quot.sound]` only. `axioms.txt` and `qp-kernel-axioms.txt` are
byte-identical.

**A pointer for the review** (no statement depends on it): S:7593-7594 sets the sub-solve's
`infinite_bound` from the parent bridge and states that the sub-solve runs unscaled. If that holds
end to end, RS-20's [I] half (`WrapBox`) may be readable as [R]. It was not traced here.
(2026-12-17, review fix round: traced; RS-20 is [R] and `WrapBox` is discharged, §1.12 N3.)

### 1.12 Review fix round (2026-12-17; REVIEWED 2026-12-17)

An independent faithfulness review of P3 at `f07e3f063` found the Lean sound, with no merged
definition or statement changed, and did not sign off: one blocking finding (B1) and nine
non-blocking items (N1-N9). This round answers each. Everything below stays **REVIEWED 2026-12-17**
(PROCESS rule 2); the conditional schemas stay conditional schemas (rule 3). Code pin `907091f84`.
Abbreviations as in the head of this note, plus TC = `src/qp/walk/terminal_certificate.cpp`, TCH
= `include/hven/detail/qp/walk/terminal_certificate.h`, WE = `src/qp/walk/walk_engine.cpp`, SSN =
`src/qp/ssn/ssn_engine.cpp`.

#### B1. The exact box at the accept commits is not supported

The approved QP-3, EL-5 and SOC-6 put an optimal step in the EXACT step box, and §1.3 called the
gap "ulps only" (FP-6). Neither holds. An `optimal` step can lie off the step box by a tolerance,
and the driver neither projects nor checks. The routes, read at `907091f84`:

1. **The walk's terminal certificate** (`qp_mode = kWalk`, the default). TC:89 sets `tau_p =
   kCertificateRowFactor · qp.feasibility_tol`. TC:265-284 measure each bound violation `v`
   relative to `max(1, |bound|, xmag)`; TC:409 and TC:430 pass the reading when `bound_worst ≤
   tau_p`. An adopted terminal polish moves `x` and is gated only by that reading (WE:2413-2477).
2. **`kInexact` promoted to `kOptimal`** (corrected in the second review fix, 2026-12-17).
   `resolve_qp_inexact` (QIAC:151-163) promotes when `cert.bound ≤ b.row` (QIAC:92), `b.row =
   max(kCertificateRowFactor · qp.feasibility_tol, kInexactAcceptanceFraction ·
   sqp_feasibility_tol)` (QIAC:65-66), the SQP tolerance being `common.feasibility_tol` (S:2062).
   It applies to the main QP, the retry (S:10693-10700), the SOC and the rungs. **But a promoted
   `kInexact` answer always has its BOUND reading `≤ tau_p = kCertificateRowFactor ·
   qp.feasibility_tol`.** Whenever `bound_worst > tau_p` the certificate's reason is
   `kRowStructural` or `kBound` (TC:428-431; `kRowStructural` outranks `kBound`), and
   `certificate_reason_is_inexact` excludes both (TCH:186-191), so the walk refuses with
   `kNumericalError`, not `kInexact` (its own refusal: the outcome `kRefuse`, WE:4918, taken at
   WE:2641-2661; corrected 2026-12-18: WE:454-458 is the same refusal inside the face refinement
   `QpEngine::refine_on_face`, which starts at WE:231; its two `kInexact` exits are a held
   certificate, WE:2587-2590, and the same reason gate, WE:2634-2638 through WE:4913). The IPQP
   tier never returns `kInexact` (`src/qp/ipqp/ipqp_engine.cpp:852`; no other occurrence in the
   tier), nor does the SSN tier (no `kInexact` in SSN). So the `0.1 · sqp.feasibility_tol` term
   of `b.row` is unreachable for the bound reading: on every traced route the bound tolerance is
   `tau_p = 10 · qp.feasibility_tol`, `1e-8` relative at the defaults.
3. **`QpEngine::refine_on_face`** (WE:375-388), reached under `qp_mode = kSsn`/`kIpqp` (S:6415,
   6521, 6887, 12930): it gates `eqp.x` against `lo_eff − feasibility_tol` (absolute) and
   returns it unclamped (WE:505). (It also reads the certificate, WE:421.)
4. **Found in this round: the SSN tier's own answer.** When the face refinement is refused, the
   SSN tier keeps its own `kOptimal` answer (`ssn_result_to_qp_solution`, S:6487, refused at
   S:6565; on the IPQP chain's SSN grade, S:12920 → 12966). Its box reading is the
   Fischer-Burmeister test `‖φ‖∞ ≤ fb_tol` (SSN:251; corrected 2026-12-18 from SSN:250, the line before), with `fb_tol = min(common.optimality_tol,
   common.feasibility_tol)` (S:12693, S:1566-1567; `1e-6` at the defaults). For a violated bound
   (a negative slack `a`) `|φ(a, b)| ≥ |a|` whatever the multiplier `b` (`φ = a + b −
   √(a² + b²)`, `include/hven/detail/qp/ssn/ssn_engine.h:87-91`), so the violation is at most
   `fb_tol`, absolute. That is NOT within `ε_QP` at the
   defaults (`1e-6 > 1e-7`) when the scale is below 10. [I]: which bounds enter the SSN as rows was
   not traced.

The driver guards check size and finiteness only (S:10893, QIAC:322-331); the trial is
`x_trial = st.x + mj.qs.x` (S:11382 for F1, S:11559) and the SOC point `st.x + qs_soc.x`
(S:11816), committed with no projection (S:12337, S:12359).

**The scale vector (pinned; corrected in the second review fix).** TC:106 is `const double xmag
= x.lpNorm<Eigen::Infinity>();`, where `x` is the certificate's own argument: the primal of the QP
the ENGINE solves, never the NLP iterate. Which QP that is depends on `hessian_mode`:

- **`kExact`**: the engine solves the driver's subproblem, whose variable is the STEP (`qp.lower =
  lower_ - x`, AES:837-838; the trial adds `qs.x` to `st.x`, S:11559). So `xmag = ‖d‖∞`, the norm
  of the step.
- **`kLbfgsDamped`**: every main, retry and SOC solve (and every rung) goes through
  `QnLiftBridge::solve` (S:7067-7070, 10693-10694, 11720-11721; the rungs S:2011, 2190), which
  hands the engine the LIFTED problem: `engine.solve(lp, …)`,
  `src/sqp/quasi_newton/qn_lift_bridge.cpp:244-245, 254-256, 266-268`, its auxiliary variables
  boxed `±∞` (`src/sqp/quasi_newton/mixed_lift.cpp:216-219`). The certificate's `xmag` is then the
  lifted primal's norm, which is `≥ ‖d‖∞` (the step is its head, `unlift_walk`,
  qn_lift_bridge.cpp:218-226) and can exceed it. On that route the QP's variable is not the step
  alone.
- **The elastic QP**: the primal includes the elastic slacks (and, under `kLbfgsDamped`, the
  lift's auxiliaries), so its `xmag ≥ ‖p_elastic‖∞`.

Hence one form for all three rows: the reading holds at SOME magnitude `m ≥ ‖v‖∞`. The `|bound|` in the
scale (TC:279-280) is the EFFECTIVE QP's bound (TCH:21, "trust region folded into the box"),
normalized (TC:107-109). The effective lower end rises above the step box's only to a value `≤ 0`
(the window is centred at `clamp(0, lo, up)`, WE:377-381; the caller step limit is `max(lower,
-lim)`, S:7101-7120; the rung window, SER:63-76), so `|lo_eff| ≤ |lo|` and the effective reading
implies the step-box reading (`rel_lower_of_tighter`, `window_lower`, and their upper twins).

**ε_QP** (`epsQP`, a function of the two tolerances, not a number):

```lean
def kCertificateRowFactor : ℝ := 10           -- TCH:97
def kInexactAcceptanceFraction : ℝ := 1 / 10  -- QIA:64
def epsQP (qpFeasTol sqpFeasTol : ℝ) : ℝ :=   -- QIAC:65-66
  max (kCertificateRowFactor * qpFeasTol) (kInexactAcceptanceFraction * sqpFeasTol)
```

At the defaults (`qp.feasibility_tol = 1e-9`, `include/hven/qp/qp_types.h:136`;
`common.feasibility_tol = 1e-6`, `include/hven/solver/common_options.h:87`) it is
`max(1e-8, 1e-7) = 1e-7` (`epsQP_default`). On every traced route the BOUND reading passes at the
first term alone, `tau_p = 10 · qp.feasibility_tol` (`1e-8`): the walk's certificate, and the
`kInexact` promotion too (route 2, corrected in the second review fix). `ε_QP = max(10 · qf,
sf/10)` remains a sound upper bound, `10×` loose at the defaults; it is kept as the parameter, so
the Lean does not change for this correction. Route 4 (the SSN tier at `fb_tol`, absolute) is a
separate bound.

**One relative row covers all three `qp_mode` values.** For the face refinement of
`kSsn`/`kIpqp`, the absolute bound `feasibility_tol` implies the relative one: the scale is
`≥ 1`, and `ε_QP ≥ kCertificateRowFactor · qp.feasibility_tol = 10 · qp.feasibility_tol ≥
qp.feasibility_tol` (`qpFeasTol_le_epsQP`, with `inStepRel_of_inStep`). For route 4 the same
lemma gives the row at `max(ε_QP, fb_tol)`; the statements are generic in `εQP`, so they carry
there with that value. The scope line of §1 says so.

**The restated rows** (compiled in `SqpDriverBox`; sheets `qp-subproblem.md`,
`elastic-ladder.md`, `soc-subproblem.md` updated):

- QP-3: `QP_3 B εQP O := ∀ i q v, O.qp i q → q.status = .optimal → q.p = some v → ∃ m, ‖v‖ ≤ m
  ∧ InStepRel B i.ctx εQP m v`, i.e. each coordinate off the STEP box by at most `εQP · max(1,
  |bound|, m)` on the side it violates, `m` the certificate's magnitude (the second review fix's
  form; this round first stated it at `m = ‖v‖∞`).
- EL-5: `∃ m, ‖v‖ ≤ m ∧ InStepRel B i.ctx εQP m v` on a usable ladder's projection (`m` the elastic
  QP's `‖x‖∞`).
- SOC-6: as QP-3 for an optimal SOC step, against the major's step box (the same form).
- New named hypotheses: `StepScale B εQP S O` (every routed answer's certificate scale, at the
  magnitude the certificate used, is at most `S`, with `1 ≤ S`), and `EngineExactBox B O` (the
  engines are exact; NOT a code fact).

**The restated headline.** At the accept commits the point is within `εQP · S` of the box
(`accept_inBox`); at the failure step it is within `feasTol` (`failureStep_inBoxTol`, unchanged);
along runs the invariant holds at `runTol cfg εQP S = max(boxTol cfg, εQP · S)`
(`box_reach_boxTol`). The exact box holds only under `EngineExactBox` (`accept_inBox_exact`;
`box_reach_exact`, which gives the exact box along runs with the failure step off).

**Statement changes, old → new** (names kept; nothing retired):

| Declaration | Old | New |
|---|---|---|
| `QP_3` (def) | `QP_3 B O`: `… → InStep B i.ctx 0 v` | `QP_3 B εQP O`: `… → InStepRel B i.ctx εQP ‖v‖ v` (superseded by the second review fix, below: `∃ m, ‖v‖ ≤ m ∧ InStepRel B i.ctx εQP m v`) |
| `EL_5` (def) | `EL_5 B O`: `… → InStep B i.ctx 0 v` | `EL_5 B εQP O`: `… → ∃ m, ‖v‖ ≤ m ∧ InStepRel B i.ctx εQP m v` |
| `SOC_6` (def) | `SOC_6 B O`: `… → InStep B i.ctx 0 v` | `SOC_6 B εQP O`: `… → InStepRel B i.ctx εQP ‖v‖ v` (superseded by the second review fix, below: `∃ m, ‖v‖ ≤ m ∧ InStepRel B i.ctx εQP m v`) |
| `QpBox` (def) | `QpBox B O := QP_3 B O ∧ EL_5 B O ∧ SOC_6 B O ∧ QP_15 O` | `QpBox B εQP S O := QP_3 B εQP O ∧ EL_5 B εQP O ∧ SOC_6 B εQP O ∧ QP_15 O ∧ StepScale B εQP S O ∧ 0 ≤ εQP` |
| `BoxConform.sr` (field) | `∀ v, (qsE a).p = some v → InBoxε B 0 (x + v) → InBoxε B 0 a.srX` | `∀ ε v, 0 ≤ ε → (qsE a).p = some v → InBoxε B ε (x + v) → InBoxε B ε a.srX` |
| `accept_inBox` | `(hq : QpBox B O) … : InBoxε B 0 s'.x` | `(hq : QpBox B εQP S O) … : InBoxε B (εQP * S) s'.x` |
| `resume_inBox` | `(hq : QpBox B O)` | `(hq : QpBox B εQP S O) (hεq : εQP * S ≤ ε)` |
| `box_step`, `box_term`, `box_reach`, `box_run_prefix` | `(hq : QpBox B O)` | `(hq : QpBox B εQP S O) (hεq : εQP * S ≤ ε)` |
| `box_reach_boxTol` | `(hq : QpBox B O) (hr : RS_19 B (boxTol cfg) O) … (hx : InBoxε B (boxTol cfg) s₀.x) … : BoxInv B (boxTol cfg) s` | `(hq : QpBox B εQP S O) (hr : RS_19 B (runTol cfg εQP S) O) … (hx : InBoxε B (runTol cfg εQP S) s₀.x) … : BoxInv B (runTol cfg εQP S) s` |
| `hFull_le_reach` | `(hq : QpBox B O) … (h : ℝ) : h ≤ h + Σ … ∧ h + Σ … ≤ h + n * ε` | `(hq : QpBox B εQP S O) (hεq : εQP * S ≤ ε) … (hval : ℝ) : hval ≤ hval + Σ … ∧ hval + Σ … ≤ hval + n * ε` (N5) |
| `exact_box_refuted_at_F1` | `… ∧ QpBox B O ∧ …` | `… ∧ (EngineExactBox B O ∧ QP_15 O) ∧ …` (the old content; the refutation now reads "even with exact engines") |
| `sub_box_reach`, `returned_inBox` | `(hq : QpBox B O)` | `(hq : QpBox B εQP S O) (hεq : εQP * S ≤ ε)` |
| `SubOk` (def) | `… ∧ QpBox B' O' ∧ …` | `… ∧ (∃ εQP S, QpBox B' εQP S O' ∧ εQP * S ≤ ε) ∧ …` |
| `box_reach_depth1` | `(hq : QpBox B O)`, `boxTol cfg` in `hso`, `href`, `hx` and the conclusion | `(hq : QpBox B εQP S O)`, `runTol cfg εQP S` in each |
| helpers `qsE_step`, `xT_inBox`, `runMajor_box`, `box_step_of`, `box_term_of`, `box_reach_of` | `(hq : QpBox B O)`; `qsE_step` gives `InStep … 0 v`, `xT_inBox` gives `InBoxε B 0 xC` | `(hq : QpStepIn B η O) (h15 : QP_15 O)` with `η ≤ ε`; `qsE_step` gives `InStep … η v`; `xT_inBox` takes `0 ≤ ε`, `η ≤ ε` and gives `InBoxε B ε xC` |
| `window_upper` (new this round) | — | drops an unused `lo ≤ up` (a statement carries only what its proof uses) |

Unchanged statements whose MEANING moves with a changed definition: `build_inv`, `MajorBox`,
`StepBox`, `ReachBox` (through `BoxConform.sr`); `subSolve_inBox`, `subChain_inBox`,
`rs19_of_subRefines` (through `SubOk`). Unchanged outright: `MajorBox.major`, `inBoxε_mono`,
`step_lands`, `boxTol_nonneg`, `box_init`, `failureStep_inBoxTol`, `rollback_inBox`,
`boxViol1_le_of_inBox`, `subRunCfg_fields`, `sub_no_resume`, `WrapBox`, `SubSolve`, `SubChain`,
`SubRefines`, `Returned`, `SO_3`, `RS_19`, `QP_15`.

New declarations (appended to the audit): `epsQP_default`, `qpFeasTol_le_epsQP`, `epsQP_nonneg`,
`certScale_one_le`, `inStepRel_of_inStep`, `inStep_of_inStepRel`, `rel_lower_of_tighter`,
`rel_upper_of_tighter`, `window_lower`, `window_upper`, `qpBox_nonneg`, `qpStepIn_of_qpBox`,
`qpBox_of_exact`, `runTol_ge`, `accept_inBox_of`, `accept_inBox_exact`, `box_reach_exact`
(`SqpDriverBox`); `HeadWrap`, `HeadWrap.wrap`, `wrapBox_head`, `box_reach_depth1_head`
(`SqpDriverDepth1`); and the witness theorems below.

#### The box FINDING (2026-12-17)

**FINDING.** The SQP driver commits `x + d` without projecting onto the variable bounds (S:11559 →
S:12359; the SOC point S:11816 → S:12337), and no driver guard reads the step against the box
(S:10893 and QIAC:322-331 check size and finiteness only). An `optimal` step is certified off the
step box by up to `ε_QP · max(1, |bound|, m)` relative (routes 1-3 above; up to `fb_tol`
absolute on route 4), where `|bound|` is the effective step-box bound on the violated side and
`m ≥ ‖d‖∞` is the certificate's magnitude: the whole STEP's norm under `kExact`, the lifted
primal's under `kLbfgsDamped`. On every traced route the bound reading actually passes at
`tau_p = 10 · qp.feasibility_tol` (route 2, corrected), so `ε_QP` is a sound upper bound. So a
committed iterate can violate a bound by that amount.

What that means in caller units, for a variable of size `1e6`, at `qp.feasibility_tol = 1e-9` and
`common.feasibility_tol` at its default `1e-6` (so the bound reading passes at `tau_p = 1e-8` on
every traced route; `ε_QP = 1e-7` bounds it, `10×` loose), with no column scaling (column factor
1), under `kExact` (under `kLbfgsDamped` the magnitude can only be larger):

- Take `x_i = 1e6` with lower bound `l_i = 0` and a step that drives it to its bound, `d_i ≈ -1e6`.
  Then `‖d‖∞ ≈ 1e6`, the step-box bound is `lo_i = -1e6`, and the scale is `max(1, 1e6, 1e6) =
  1e6`. The committed `x_i + d_i` may be as low as `-tau_p · 1e6 = -1e-8 · 1e6 = -0.01`, a
  certified walk answer and a promoted `kInexact` answer alike (corrected in the second review
  fix: this example read `-ε_QP · 1e6 = -0.1` for a promoted answer, which route 2 cannot reach).
- The absolute feasibility tolerance is `1e-6`. The bound on the committed violation, `0.01`,
  exceeds it by a factor of `1e4`.
- The scale's `‖d‖∞` is shared by all coordinates: one coordinate moving by `1e6` lets EVERY
  coordinate's bound be violated by up to `0.01`, including a variable of size 1 sitting at its
  bound. Conversely, a variable of size `1e6` that sits near its bound with a small step (scale
  `1`) is off by at most `1e-8`, within the tolerance: the magnitude that matters is the step's
  and the bound distance's, not the iterate's.
- Route 4 is separate: the SSN tier's own answer is off by at most `fb_tol = 1e-6` absolute at
  the defaults, whatever the scale.
- On a column-scaled solve (`column_scaling = kAuto`, the default, when it fires) the statements
  are in the engine's variables `x / c`; a caller-unit violation is the column factor `c_i` (a
  power of two) times the engine-unit one.

The code side is registered for a later release: reproduce the violation on an engine, then clamp
at commit, which would make the exact box a fact read from the code. **The proofs do not assume
that fix**: they state the code as it is, with `εQP`, and keep the exact box behind the named
hypothesis `EngineExactBox`. The evidence channel is the worklist item BOX-COMMIT
(`contracts/LINUX-WORKLIST.md`).

#### Non-blocking items

- **N1 (RS-21).** The `finish(` census, verified line by line: S:12208 (`finish_best`, `st.mb.x`),
  S:12277, 12432, 12495, 12534, 12578 (each `st.x`); the exit that bypasses `finish`, the
  non-finite exit, sets `st.out.x = st.x` (S:9636-9637) and returns through `kFinishManual`
  (S:9693 → 12402-12412); exception unwinding (`record_interrupted_solve`, S:13491) is out of
  scope and returns `st.x` too. RS-21 is **[R]**. Sheet and worklist updated.
- **N2 (BX-1, QP-3 anchors).** The driver never calls `detail::build_subproblem` (S:1203-1233).
  The step box is built by `seam.build_subproblem` (AES:837-838, via S:13466) and
  `build_subproblem_without_hessian` (AES:886-887, via S:7212 and S:13475), both `qp.lower =
  lower_ - x`, `qp.upper = upper_ - x`. Re-anchored in the sheets, the worklist and the Lean
  docstrings.
- **N3 (WrapBox).** The one step left is done: `NlpModelAssembly` normalizes every record under
  its `infinite_bound` (`src/model/nlp_model_assembly.cpp:269-270`, `normalize_bound(lower[index],
  infinite_bound_)`), as `RestorationModel` normalizes its clamp box (SER:306-314). The sub-driver's
  bridge is laid with `opts_.common.infinite_bound` (S:3453), which is `ropts.common.infinite_bound
  = bridge.infinite_bound()` (S:7593, carried to the sub-driver at S:7927, 7942). The wrapper's
  x-block box is `resto_base.lower()/upper()` as declared (SER:352-355; for the row-subset view
  the model's, equality_basis.cpp:1404-1405), so the sub-driver's effective x-block box is the
  parent's effective box (AES:283-288). The sub-solve runs unscaled in the parent's variables
  (S:7600, 7604; `solve_column_scaled` runs `solve_impl` directly, S:4072-4073; on a column-scaled
  parent `bridge.model()` is already the scaled model read under `+∞`: the scaled bridge is built
  at S:4226-4232 and handed to `solve_impl` at S:4265; corrected in the second review fix, the
  citation was S:4211-4218, the NOT-scaled branch). **WrapBox is
  [R]**, and is **discharged** where the Lean shape allows: `HeadWrap` carries these facts as
  fields and `wrapBox_head` proves `WrapBox` from them and the two clamps;
  `box_reach_depth1_head` is the recursion with `WrapBox` so discharged. The generic statements
  keep `WrapBox` as a named hypothesis (their `Wrap` is abstract).
- **N4 ([empirical]).** `SubRefines` is now **[I], pending P3-SUB** (§1.4, the Lean docstrings,
  RS-19). The tag [empirical] is defined in `contracts/README.md` ("What a contract sheet is"):
  it requires a registered test item that decides the hypothesis on one run, a named corpus and
  configuration, and a recorded replay artifact with provenance in which it held; until then the
  hypothesis is [I] with the item named. That definition is what the regime tags of §2 and §3
  refer to.
- **N5 (`hFull_le_reach`).** The free real `h` cancels; it is renamed `hval` and the docstring
  says so (the content is `0 ≤ Σ boxViol1 ≤ n·ε`). Listed in the table above.
- **N6 (RS-20).** `Wrap.orig` and `Wrap.start` are unconstrained; RS-20's "consumed by" now says
  that only `WrapBox` is consumed.
- **N7 (stale text).** `contracts/README.md`'s "P3 … HELD" lines are updated; the "consumed by"
  columns of QP-3, SOC-6, EL-5, SO-3 and RS-17 name their P3 consumers; the LINUX-WORKLIST QP-3
  assert is at S:10908 (verified: after the answer guard S:10893 and the stagnation projection
  S:10900-10907, before F4), and EL-5, SOC-6 and SO-3 are re-pinned to S:11110, S:11816, S:8333.
- **N8 (unexercised).** §1.5's list gains RS-19's second installer, the N2 rollback, the X2/X3/F3
  requesters, a strictly tightened step box, the quasi-Newton builder and `kSsn`/`kIpqp`, and an
  engine answer off the step box with a scale `S > 1`.
- **N9 (wording).** The head of this note no longer cites a design file outside the repository,
  and `exact_box_refuted_at_F1`'s annotation and docstring no longer cite "the design's finding
  1"; both now say what they mean in place.

#### Witnesses (PROCESS rules 5 and 6), re-checked

Every restated hypothesis is instantiated at a POSITIVE engine tolerance:
`εW := epsQP cmCfg.qpFeasTol cmCfg.feasTol = max(10 · 1e-9, 0.1 · 1e-3) = 1e-4` (`εW_eq`).

- The oracle families `bxO` and `wO` gain the scale conjunct `ScaleLe … ‖v‖ 1` on their optimal
  steps (each witness step is built at a point of `[0, 1]` and has `‖v‖∞ ≤ 1`: `bx_scale`,
  `w_scale`). `bx_qpBox` and `w_qpBox` now give `QpBox … εQP 1 …` for every `εQP ≥ 0`, through
  `qpBox_of_exact`; `bx_exact` and `bx_qp15` give `EngineExactBox` and QP-15.
- The five-major run (`p3_box_run`, `bx_inv`, `p3_commit_sites`, `p3_hFull`, `p3_term`) and the
  recursion (`w_subOk`, `escD_so3`, `wChain`, `wEscChain`, `d_subRefines`, `p3b_sub`, `p3b_chain`,
  `p3b_depth1`) run at `ε = εW` (`runTol cmCfg εW 1 = εW`, `bx_runTol`); RS-19 at `εW`
  (`bx_rs19`; the exact form is `bx_rs19_exact`).
- New: `p3_exact` (`box_reach_exact` along the run and `accept_inBox_exact` at majors 1 and 3);
  `bx_inv0` (the exact invariant), which keeps `p3_rollback`'s statement at the exact box;
  `p3_tol` (`epsQP_default`, `qpFeasTol_le_epsQP`, `window_lower`, `rel_lower_of_tighter` on
  numbers); `p3b_depth1_head` (`wrapBox_head`, `box_reach_depth1_head`).
- The wrapper `wW` is now `wH.wrap` for the `HeadWrap` `wH`, and `w_wrapBox` is `wrapBox_head`.
- The F1 refutation keeps its run; its oracle rows are now `EngineExactBox ∧ QP-15`.

Witness statement changes (old → new): `bx_qpBox` (`QpBox bxB (bxO E S)` → `0 ≤ εQP → QpBox bxB
εQP 1 (bxO E S)`); `bx_qp_ok` (+ `0 ≤ c`, `c ≤ 1`); `bx_rs19` (`RS_19 bxB 0 bxOm` → `RS_19 bxB εW
bxOm`); `p3_box_run` (`boxTol cmCfg`, `0`, `0` → `runTol cmCfg εW 1`, `εW`, `εW`); `bx_inv` (`0` →
`εW`); `p3_commit_sites` (`0` → `εW * 1` at the two accepts, `εW` elsewhere); `p3_hFull` (`h` →
`hval`, `n * 0` → `n * εW`); `p3_term` (`0` → `εW`); `w_qpBox` (`QpBox wB wO` → `0 ≤ εQP → QpBox wB
εQP 1 wO`); `w_subOk`, `escD_so3`, `wChain`, `wEscChain`, `d_subRefines`, `p3b_sub`, `p3b_chain`
(`0` → `εW`); `p3b_depth1` (`boxTol cmCfg` → `runTol cmCfg εW 1`). The defs `bxO`, `wO` (the scale
conjunct) and `wW` (`wH.wrap`) changed. Unchanged: `p3_rollback`, `p3_arith`, `f1_major`,
`f1_inBoxTol_witness`, `w_solve`, `w_solveE`, `w_wrapBox` (proof only).

**What stays unexercised** is §1.5's list, extended by N8.

#### Audit

`globalization-axioms.txt`: 1159 → 1191 entries (32 appended: every new theorem of the four
modules); the earlier file is a byte-identical prefix; no entry is retired; every new entry
depends on `[propext, Classical.choice, Quot.sound]` only. `axioms.txt` and
`qp-kernel-axioms.txt` are byte-identical. No `sorry`, `native_decide` or added axiom.
`lakefile.toml`, `lean-toolchain`, `lake-manifest.json`, `include/` and `src/` are unchanged.

#### Second review fix (2026-12-17; REVIEWED 2026-12-17)

A second faithfulness review of this round raised one blocking item (R1) and two corrections (N-a,
N-b). Code pin `907091f84`; everything stays **REVIEWED 2026-12-17** (PROCESS rule 2).

**R1 (blocking): the certificate's magnitude under the quasi-Newton lift.** QP-3 and SOC-6 fixed
the magnitude at `‖v‖∞`. Under `hessian_mode = kLbfgsDamped` that is wrong: every main, retry and
SOC solve goes through `QnLiftBridge::solve`, which hands the engine the LIFTED problem
(`engine.solve(lp, …)`, qn_lift_bridge.cpp:244-245, 254-256, 266-268; the driver's call sites
S:7067-7070, 10693-10694, 11720-11721, and the rungs S:2011, 2190), whose auxiliary variables are
boxed `±∞` (mixed_lift.cpp:216-219). The certificate's `xmag` is the lifted primal's norm, which
can exceed `‖v‖∞`, so `InStepRel … ‖v‖ v` can fail; and on that route the QP's variable is not
the step alone (the scale vector paragraph above is corrected). Anchors verified at `907091f84`.
The fix gives QP-3 and SOC-6 EL-5's form, so all three rows share ONE form, `∃ m ≥ ‖v‖∞,
InStepRel B ctx εQP m v`, and `StepScale` bounds whatever `m` the certificate used by `S`. The
proofs carry: `qpStepIn_of_qpBox` now reads all three rows' magnitudes from `StepScale`, as it
already did for EL-5. Both `hessian_mode` values are in the scope line (§1).

Statement changes, old → new (names kept; nothing added, nothing retired):

| Declaration | Old | New |
|---|---|---|
| `QP_3` (def) | `∀ i q v, O.qp i q → q.status = .optimal → q.p = some v → InStepRel B i.ctx εQP ‖v‖ v` | `∀ i q v, O.qp i q → q.status = .optimal → q.p = some v → ∃ m, ‖v‖ ≤ m ∧ InStepRel B i.ctx εQP m v` |
| `SOC_6` (def) | `∀ i a v, O.soc i a → a.status = .optimal → a.p = some v → InStepRel B i.ctx εQP ‖v‖ v` | `∀ i a v, O.soc i a → a.status = .optimal → a.p = some v → ∃ m, ‖v‖ ≤ m ∧ InStepRel B i.ctx εQP m v` |
| `StepScale` (def), QP conjunct | `∀ i q v, O.qp i q → q.status = .optimal → q.p = some v → ScaleLe B i.ctx ‖v‖ S` | `∀ i q v, O.qp i q → q.status = .optimal → q.p = some v → ∃ m, ‖v‖ ≤ m ∧ InStepRel B i.ctx εQP m v ∧ ScaleLe B i.ctx m S` |
| `StepScale` (def), SOC conjunct | `∀ i a v, O.soc i a → a.status = .optimal → a.p = some v → ScaleLe B i.ctx ‖v‖ S` | `∀ i a v, O.soc i a → a.status = .optimal → a.p = some v → ∃ m, ‖v‖ ≤ m ∧ InStepRel B i.ctx εQP m v ∧ ScaleLe B i.ctx m S` |

`EL_5` and `StepScale`'s ladder conjunct are unchanged (they were already in this form). No theorem's
statement text changed. Proofs changed, statements not: `qpStepIn_of_qpBox`, `qpBox_of_exact`
(`SqpDriverBox`); `bx_qpBox` (`SqpDriverBoxModel`); `w_qpBox` (`SqpDriverDepth1Model`); each witness
names `m = ‖v‖∞`. Statements whose MEANING moves with the changed definitions: `QpBox` and every
statement that takes it (`accept_inBox`, `resume_inBox`, `box_step`, `box_term`, `box_reach`,
`box_reach_boxTol`, `box_run_prefix`, `hFull_le_reach`, `qpBox_nonneg`, `qpStepIn_of_qpBox`,
`qpBox_of_exact`, `sub_box_reach`, `returned_inBox`, `box_reach_depth1`, `box_reach_depth1_head`,
`SubOk` and its consumers), and the witnesses that instantiate it (`bx_qpBox`, `w_qpBox` and every
witness applying them). The rows' new reading is weaker than the old one (`m = ‖v‖∞` is one
admissible magnitude), so every oracle that satisfied the old rows satisfies the new ones;
`StepScale`'s new QP and SOC conjuncts are implied by the old ones together with the old rows.

**N-a: route 2 and the FINDING's numbers.** Verified at `907091f84`: a promoted `kInexact` answer
always has its BOUND reading `≤ tau_p = kCertificateRowFactor · qp.feasibility_tol` (route 2
above: TC:428-431, TCH:186-191, the walk's refusal WE:2641-2661 and WE:4918 (corrected 2026-12-18:
WE:454-458, cited here before, is inside `QpEngine::refine_on_face`, from WE:231), and the walk's
`kInexact` exits; the IPQP tier
never returns `kInexact`, ipqp_engine.cpp:852). The `0.1 · sqp.feasibility_tol` term of `b.row`
(QIAC:65-66, 92) is unreachable for the bound reading; on every traced route the bound tolerance is
`tau_p = 10 · qf`, `1e-8` relative at the defaults. The FINDING's example becomes `-0.01`, not
`-0.1`: `1e4×` the absolute feasibility tolerance. `ε_QP = max(10 · qf, sf/10)` remains a sound
upper bound, `10×` loose at the defaults, and stays the parameter, so the Lean does not change for
N-a. The fourth route, the SSN tier at `fb_tol = 1e-6` absolute, stands as stated: a separate
absolute bound. Rewritten here (route 2, the `ε_QP` paragraph, the FINDING), in `SqpDriverBox`
(§2a, `epsQP`) and in `contracts/qp-subproblem.md` (QP-3).

**N-b: the scaled-bridge anchors.** `HeadWrap`'s docstring and N3 cited S:4211-4218, which is the
NOT-scaled branch of `solve_column_scaled`. The scaled bridge is built at S:4226-4232 and its
`solve_impl` call is at S:4265 (verified: S:4266 is the closing brace of that block). Corrected in
`SqpDriverDepth1` (`HeadWrap`), `SqpDriverDepth1Model` (the unexercised list), N3 and §1.4's
`WrapBox` row of this note, and RS-20 in `contracts/restoration-subsolve.md`.

**Unexercised.** §1.5's list keeps "the off-box tolerance itself is unexercised (witnesses run at
ε > 0 on exact-engine oracles)", and gains a certificate magnitude `m > ‖v‖∞` (every witness reads
the rows at `m = ‖v‖∞`) and `hessian_mode = kLbfgsDamped` (its builder and its lift).

**Audit.** No declaration is added or removed, so `globalization-axioms.txt`, regenerated, is
byte-identical to the previous file (1191 entries; trivially a prefix); every entry depends on
`propext`, `Classical.choice` and `Quot.sound` only, or a subset. `axioms.txt` and
`qp-kernel-axioms.txt` are byte-identical. No `sorry`, `native_decide` or added axiom.
`lakefile.toml`, `lean-toolchain`, `lake-manifest.json`, `include/` and `src/` are unchanged.

## 2. P4 (SR-2): reference steps, the watchdog at most once, the regime hypotheses

**Scope (decided 2026-12-17).** P4 covers the shipped defaults: both experimental radius keys,
`sqp.trust_region_shrink_to_step` and `sqp.trust_region_reset`, are OFF. The statements are
read against the P1 model as merged, which transcribes the keys off (§0.4). Every place where
turning a key on would change a P4 statement, its truth or its proof is marked **KEY**, and
§2.8 collects them.

### 2.1 What SR-2 asks, and why the merged form cannot be discharged as written

The target is the `hstep` hypothesis of

- `SqpResume.sqp_capped_resume_outcome_of_reference_steps` (:351), `RefStep ∨ (R k ∧ HvenResume)`
  at every `k`;
- `SqpResume.sqp_capped_resume_outcome_of_eventual_reference_steps` (:370), the same from `K₀`;
- `SqpResume.reduction_theorem1` (:282) and `SqpResumeClamped.reduction_run_never_widens`
  (:196), `RefStep ∨ ReductionArm`;
- `FunnelConvergence.resume_finite_theorem1` (:354), `RefStep` from `K`;
- the code hypotheses K2/K3 of `SqpResumeClamped` and README model–code item 16 (the enumeration
  of accepted transitions outside `RefStep`/`HvenResume`).

Four facts about the model decide the shape of P4.

1. **The unconditional form is false.** The model has continuing majors whose projection is
   neither a reference step nor a resume: the watchdog revert, the first-major seed, the B2 box
   projection, full-step commits, unjudged zero-step commits and the non-finite rollback (design
   §3b). P4 classifies every continuing leaf (§2.3) and replaces `hstep` by `hstep'`:
   reference step, resume, or stay, outside an enumerated exceptional set.
2. **Rejections are stays.** X1, F2, E1 and Z0 keep the point, its evaluation and the width, so
   the merged theorems' run (which has no stay constructor) is the run with stays erased. The
   merged docstring already reads it so ("rejected trials ... collapsed").
3. **An infinite run of one solve does not exist in the model** (`isLeafRun_impossible`,
   `cont_run_length_le`: at most `maxIter + 1` continuing majors). The merged theorems are
   asymptotic. Discharging their `∀ k` hypothesis over `Major cfg` for a fixed `cfg` would be
   VACUOUS (P1/P2 notes §7 items 17, 19). P4 therefore states the run-level discharge twice: in
   prefix form for one solve (`sr2_prefix`), and over the **budget-lifted relation**
   `UMajorRef` (every major may carry its own `maxIter`), which is the unbounded-budget
   idealization the asymptotic theorems are about (`sr2_unbounded`). The lift is stated as an
   idealization, not as shipped behaviour (§2.7).
4. **`RefStep` needs a line-search datum `D` whose `trial` is a function of the point.** The
   model has no such function: the QP answer depends on the whole pre-state (seed, pending rung,
   equality basis), the model's evaluation is a relation (EV-9), and QP determinism (Q4) is
   unverified and unused (C3). P4 uses the **trial-family reading** the README (:284, :551-553)
   and design §3b name: `α` indexes the trials of one run, `D.trial · (k+1)` is the `k`-th
   step's committed point and `D.model · (k+1)` is minus its judged `pred_df` (`runLS`). The
   KLV switching test (10) does not read `α` (`FunnelParams.switching`), so nothing in the
   acceptance tests depends on the reading. SOC commits, slack-reset commits and failure-step
   commits are reference steps under it (each is judged with one `pred_df` read by switching and
   Armijo, H1). This reading is enough for SR-2. It is NOT enough for P5, whose `trial` is
   indexed by the radius (§3).

### 2.2 Type extensions (and only these)

`Sig`, `DState`, `Ans`, `Major` and `Oracles` are unchanged. P4 adds:

```lean
/-- An evaluated iterate, as the acceptance core sees it. -/
abbrev Pt (σ : Sig) := Vec σ.n × Vals σ
/-- `θ = h` (EV-4; `max 0` only carries `θ ≥ 0`), `φ = f`. NaN reads as 0 (`Rd.toR`); no
judged path reads a NaN (FC:51-52). -/
def measV (v : Vals σ) : Meas := ⟨max 0 v.h.toR, v.f.toR, le_max_left _ _⟩
/-- The projection: the point with its evaluation, and the width. `Δ`, `λ`, the counters and the
book are dropped. -/
def proj (s : DState σ) : St (Pt σ) ℝ := ⟨(s.x, s.ev), s.funnel.τ⟩
/-- The funnel constants of `FunnelParams` are the driver's (FH:90-113). -/
def PK (P : FunnelParams) (K : FunnelK) : Prop :=
  P.τbar = K.τbar ∧ P.κbar = K.κbar ∧ P.β = K.β ∧ P.κ = K.κ ∧ P.δ = K.δ
/-- One-step data: every trial is `e'`, the model value is `-pred`. -/
def stepLS (e' : Pt σ) (pred : ℝ) : LSData (Pt σ) :=
  ⟨fun e => measV e.2, fun _ _ => e', fun _ _ => -pred⟩
/-- Run-built data (the trial-family reading): the trial at `α = k + 1` is `E (k + 1)`. -/
def runLS (E : ℕ → Pt σ) (pr : ℕ → ℝ) : LSData (Pt σ) :=
  ⟨fun e => measV e.2, fun _ α => E ⌈α⌉₊, fun _ α => -(pr (⌈α⌉₊ - 1))⟩

/-- The resume as the projection sees it: the Eq. (13) re-base at the returned point (FC:121-136
via S:8611), through either arm of RS-7. The feasibility arm's test reads the sub-solve's KKT
feasibility, which `proj` does not carry; the reduction arm's test is on the projection. -/
inductive ResumeStep (P : FunnelParams) (κr : ℝ) : St (Pt σ) ℝ → St (Pt σ) ℝ → Prop
  | feasibility (st) (y : Pt σ) : ResumeStep P κr st ⟨y, P.rebase st.s (measV y.2).θ⟩
  | reduction (st) (y : Pt σ) (hκ : 0 < κr)
      (hred : (measV y.2).θ ≤ κr * (measV st.x.2).θ) :
      ResumeStep P κr st ⟨y, P.rebase st.s (measV y.2).θ⟩

/-- The exceptional classes (design §3b, completed). -/
inductive Exc | seed | wdRestore | boxProject | fullStep | zeroStep | rollback
def WdRev (cfg : Cfg) (s : DState σ) (a : Ans σ) : Prop :=
  a.kf = true ∧ (seedState cfg s).fs.isSome = true ∧
    (watchState cfg a.resid (seedState cfg s)).fs = none
def ExcAt (cfg : Cfg) (c : Leaf) (s : DState σ) (a : Ans σ) : Exc → Prop
  | .seed => a.kf = true ∧ s.started = false                              -- S:9700-9746
  | .wdRestore => WdRev cfg s a                                            -- S:9783-9874
  | .boxProject => a.kf = true ∧ Ptest cfg (preludeState cfg s a) a ∧ a.b2.isSome = true
                                                                           -- S:10314-10330
  | .fullStep => a.kf = true ∧ (preludeState cfg s a).fs.isSome = true ∧ c.commits = true
                                                                           -- FC:62-64
  | .zeroStep => c = .accept .zero .commit                                 -- S:11590-11592
  | .rollback => c.label = .ROLLBACK                                       -- S:9565-9605
```

`fullStep` is "a commit while the mode is armed", not the leaf kind `.fullStep`. The two differ
on the model's edge where an armed major's first judge rejects a non-finite context and an SOC
or slack-reset trial is then accepted by the bypass (FC:62-64): its leaf kind is `.soc` or
`.slackReset`, its acceptance tested nothing. Keying the class on `fs` covers that edge. (In the
code the edge needs a non-finite `pred_df` with finite trial values; the model admits it because
it does not encode EV-3.)

The conformance of a major's answers follows `BoxConform`/`MajorBox` (§1.1):

```lean
/-- EV-8 and EV-4, opened for the readings the projection needs. -/
structure RefConform (cfg : Cfg) (s : DState σ) (a : Ans σ) : Prop where
  commitEv : Popt cfg s a →                                                 -- EV-8, S:12338-12364
    a.evC.f = (vOut cfg s a).ctx.fNew ∧ a.evC.h = (vOut cfg s a).ctx.hNew
  failEv : Pfail cfg s a → F1g cfg s a → a.evC.f = a.evF1.f ∧ a.evC.h = a.evF1.h
                                                                           -- EV-8, S:11383 → S:12359-12364
  hnn : ∀ v : Vals σ, (v = a.evT ∨ v = a.evF1 ∨ v = a.socA.ev ∨ v = a.srEv ∨ v = a.evC ∨
      ∃ x, a.b2 = some (x, v)) → ∀ h, v.h.fin = some h → 0 ≤ h            -- EV-4
def MajorAns cfg O c s r a := ∃ ra, AnsOk cfg O s a ∧ RestoAnsOk cfg O s a ra ∧
  runMajor cfg a ra s = (c, r)
def MajorRef cfg O c s r a := MajorAns cfg O c s r a ∧ RefConform cfg s a
theorem MajorAns.major (hq : QP_14 O) (h : MajorAns cfg O c s r a) : Major cfg O c s r
/-- New row RS-22: the read-back `h_r` is `h` of the returned evaluation, and nonnegative. -/
def RS_22 (O : Oracles σ) : Prop :=
  ∀ i o, O.sub i o → o.evr.h = o.hR ∧ ∀ h, o.hR.fin = some h → 0 ≤ h
/-- The state invariant the projection needs: every stored `h` is nonnegative. -/
def HNN (s : DState σ) : Prop :=
  (∀ h, s.ev.h.fin = some h → 0 ≤ h) ∧
    (∀ r, s.rollback = some r → ∀ h, r.ev.h.fin = some h → 0 ≤ h) ∧
    (∀ w, s.fs = some w → ∀ h, w.bev.h.fin = some h → 0 ≤ h)
```

Unlike P3, the major's answers `a` are exposed (`MajorAns … a`), because the exceptional classes
are properties of the answers (`a.b2`, `a.resid`), not of the leaf.

New contract rows (draft; the sheets are not edited here):

| id | Lean | Anchors at `69dd2182c` | Tag / assert |
|---|---|---|---|
| EV-8 (opened) | `RefConform.commitEv`, `.failEv` | direct accept S:12359-12364 (`refresh_derivatives_at` does not re-evaluate values, AES:769-770); SOC S:12338; failure step: `mj.ev_trial` set at S:11383 and committed at S:12364 | [R]. ASSERT (the sheet's, re-anchored) after S:12364: `constraint_violation_l1(st.ev) == mj.ctx.h_new` and `st.ev.f == mj.ctx.f_new`, bitwise |
| EV-4 (opened) | `RefConform.hnn` | S:655-669 (a sum of absolute values and positive parts, NaN propagating) | [R]. No assert needed: nonnegativity is by construction |
| **RS-22** (new) | `RS_22` | `h_r = constraint_violation_l1(ev_r)` S:8516, `st.ev = ev_r` S:8597, `resume_from_restoration(h_r)` S:8611 | [R]. ASSERT @ S:8611: `h_r == constraint_violation_l1(st.ev)` (moved 2026-12-18 to right after S:8516, `h_r == constraint_violation_l1(ev_r)` and `h_r ≥ 0` when finite, so that the exits are covered too: `restoration-subsolve.md`, RS-22) |

### 2.3 P4a: the classification of every continuing leaf

| Leaf (label) | Projection `proj s → proj s'` when no exceptional class fires | Why |
|---|---|---|
| `ACCEPT/f·COMMIT` (A1), `ACCEPT/h·COMMIT` (A2) | `RefStep.f` / `RefStep.h` at `stepLS (proj s').x pred` | the judge's tests (FC:51-110) are `FStep`/`HStep` of `P.strategy P.klvUpdate` with `η = σA` (`fStep_iff_code`, `hStep_iff_code` shape); the commit's evaluation is the judged one (EV-8); the h-type width is `klvUpdate` (FC:113) |
| `ACCEPT/soc·COMMIT` (A3) | `RefStep` (trial-family reading) | judged on `socCtx`: the SOC point's values with the ORIGINAL `pred_df` (S:11729-11816; the merged `SqpTrustRegion` T1) |
| `ACCEPT/slackReset·COMMIT` (A6, sub-driver only) | `RefStep` (trial-family reading) | judged on `srCtx` (S:11716-11773) |
| `FAILURE_STEP/<v>·COMMIT` (F1) | `RefStep` (trial-family reading) | judged on `f1Ctx` (S:11373-11410); `fs = none` is in its gate (S:11375), so the bypass never applies |
| `*_RESTORATION/resumed/…` (E2, F3, X2, X3) | `ResumeStep` from the requester | RS-8 re-base, RS-22; the requester's projection is the major's own when clean (the reject bookkeeping, `failFunnel` and `vOut.F` keep `τ` on every non-accepting verdict, `judge_tau_of_ne`) |
| `REJECT_SHRINK` (X1), `ROUTED_RUNG` (F2), `LADDER_RUNG` (E1), `EQB_HANDOFF_ZERO` (Z0) | stay: `proj s' = proj s` | they move neither `x`, `ev` nor `τ` (`rejectShrink_frame`, `takeRung`, `eqbHandoffZero_frame`) |
| `ACCEPT/zero·COMMIT` (A4) | **exceptional** `zeroStep` | unjudged (S:11590-11592, FH:451) |
| any commit with the mode armed (A5, and the edge above) | **exceptional** `fullStep` | the bypass (FC:62-64) tests nothing |
| `ROLLBACK/*` (N1, N2) | **exceptional** `rollback`, an undo (`rollback_undo`) | it returns to the previous commit's pre-commit projection |
| the first measured major | **exceptional** `seed` (prelude) | `reset(h₀)` and the warm re-base write `τ` (S:9700-9727) |
| a major whose prelude reverts | **exceptional** `wdRestore` (prelude) | `x, ev := best`, `τ := clampRebase(τ, h_best)` (S:9789-9840) |
| a major whose build projects | **exceptional** `boxProject` | `x, ev` move (S:10314-10330), and the judge then reads `f_old` after B2 but `h_old` before it (P1 correction 4), so the commit is not a reference step from either point |

```lean
theorem sr2_major (hPK : PK P cfg.K) (hq : QP_14 O) (hr : RS_22 O) (hs : HNN s)
    (h : MajorRef cfg O c s (.cont s') a) (hclean : ∀ e, ¬ ExcAt cfg c s a e) :
    (c.commits = true → ∃ pr : ℝ,
        RefStep (P.strategy P.klvUpdate) cfg.K.σA (stepLS (proj s').x pr) (proj s) (proj s')) ∧
      (c.resumes = true → ResumeStep P cfg.rrr (proj s) (proj s')) ∧
      (c.commits = false → c.resumes = false → proj s' = proj s)
/-- The same from the post-prelude state: the seed and the watchdog revert are pre-moves. -/
theorem sr2_major_post (hPK) (hq) (hr) (hs) (h : MajorRef cfg O c s (.cont s') a)
    (hkf : a.kf = true)
    (hmain : ¬ ExcAt cfg c s a .boxProject ∧ ¬ ExcAt cfg c s a .fullStep ∧
      ¬ ExcAt cfg c s a .zeroStep) :
    let m := preludeState cfg s a
    (c.commits = true → ∃ pr, RefStep (P.strategy P.klvUpdate) cfg.K.σA
        (stepLS (proj s').x pr) (proj m) (proj s')) ∧
      (c.resumes = true → ResumeStep P cfg.rrr (proj m) (proj s')) ∧
      (c.commits = false → c.resumes = false → proj s' = proj m)
/-- The two pre-moves on the projection. The revert's re-base is exactly the clamped form of
`SqpResumeClamped` (S:9838-9839). -/
theorem prelude_proj (hPK : PK P cfg.K) (hs : HNN s) :
    (s.started = true → ¬ WdRev cfg s a → proj (preludeState cfg s a) = proj s) ∧
      (WdRev cfg s a → ∃ w, (seedState cfg s).fs = some w ∧
        proj (preludeState cfg s a) =
          ⟨(w.bx, w.bev), P.clampRebase (seedState cfg s).funnel.τ (measV w.bev).θ⟩)
theorem hnn_step (hr : RS_22 O) (hs : HNN s) (h : MajorRef cfg O c s (.cont s') a) : HNN s'
theorem resumeStep_reductionArm (h : ResumeStep P κr st st')
    (hred : ∃ y, st'.x = y ∧ (measV y.2).θ ≤ κr * (measV st.x.2).θ) :
    ReductionArm P κr (stepLS st'.x 0) st st'
```

The F1 entry deserves a sentence. The failure step is judged on its own trial with the same
judge, and the commit installs the judged values. What is unusual about it is outside the
projection: `λ` is kept and the radius does not grow. So it is a reference step. Its box excursion
(P3, `exact_box_refuted_at_F1`) does not touch SR-2.

### 2.4 P4b: the counts

```lean
/-- The seed happens on the first major only. -/
theorem started_after_first (h0 : Init cfg (seq 0))
    (hrun : ∀ k < N, MajorAns cfg O (leaf k) (seq k) (.cont (seq (k + 1))) (ans k)) :
    ∀ k, 1 ≤ k → k ≤ N → (seq k).started = true
/-- **At most one watchdog restore per solve** (design `wd_restore_le_one`). The count includes
the run's last major, which may be terminal. -/
theorem wd_restore_le_one (h0 : Init cfg (seq 0))
    (hrun : ∀ k < N, MajorAns cfg O (leaf k) (seq k) (.cont (seq (k + 1))) (ans k))
    (hlast : ∃ c r, MajorAns cfg O c (seq N) r (ans N)) :
    ((Finset.range (N + 1)).filter (fun k => WdRev cfg (seq k) (ans k))).card ≤ 1
/-- No restore without the warm full-step regime. -/
theorem wd_needs_arming (h0 : Init cfg s₀) (hr : Reach cfg O s₀ s) (hw : WdRev cfg s a) :
    cfg.warmIngest = true ∧ cfg.warmFullStep = true
/-- Once started and disarmed, the mode never comes back. -/
theorem fs_disarm_absorbing (hst : s.started = true) (hfs : s.fs = none)
    (h : Major cfg O c s (.cont s')) : s'.started = true ∧ s'.fs = none
/-- **The rollback is an undo**: it follows a commit and returns the projection to that
commit's pre-commit (post-prelude, post-build) projection. -/
theorem rollback_undo (h0 : Init cfg (seq 0))
    (hrun : ∀ k < N, MajorAns cfg O (leaf k) (seq k) (.cont (seq (k + 1))) (ans k))
    (hk : k < N) (hl : (leaf k).label = .ROLLBACK) :
    ∃ j, k = j + 1 ∧ (leaf j).commits = true ∧
      proj (seq (k + 1)) = proj (buildState (preludeState cfg (seq j) (ans j)) (ans j))
```

**The watchdog bound, checked at `69dd2182c`.** The proof reads three code facts:

1. The mode is armed at ONE site, `st.full_step_funnel = funnel` (S:9742), inside
   `if (!st.funnel_started)` (S:9700). `funnel_started` is written only there, to `true`
   (S:9745; the declaration S:5443 is its only other occurrence).
2. Both disarming sites clear the pointer: the revert (S:9840) and the resume (S:8615). Nothing
   re-arms.
3. The revert runs only with the pointer set (S:9756).

So `fs` goes from `some` to `none` at most once along a run, and the revert is the only
transition that does so in the prelude. `wd_needs_arming` adds that the arming needs
`warm_state_ingest ∧ warm_full_step` (S:9739). The sub-driver never arms: its solve has no warm
state (`sub.solve(wrapper, wrapper.start_point(), budget)`, S:8122), so the bound there is 0. The
counter `watchdog_restores` (S:9873) is the assert channel.

**The `FunnelStrategy::reset` change (`5b7da3e57`, FC:33) does not strengthen this bound. It is
neutral to it, and it strengthens something else.** The bound reads `fs` and `started` only;
`reset` writes neither, and it runs only at S:9701, under `¬funnel_started`. What the change
closes is the case the bound does not see: the judge's bypass (`full_step_`) armed with NO watch
(`fs = none`). Before the change, a `FunnelStrategy` object reused across two solves (a
caller-supplied `make_strategy` returning the same object) entered the second solve with
`full_step_` still true from the first. The whole second solve would then have run with the
bypass on and no watchdog: unbounded untested commits, and no revert to count. The model excluded
this by `Init`'s conjunct `funnel.full = false`, scoped to a fresh strategy (P1/P2 notes §7 item
8). With the change, the first seed clears `full_step_`, so the mirror `fs.isSome ↔ funnel.full`
holds on every state after the first seed whatever the strategy object's history. `Init`'s
conjunct is then needed only for `s₀` itself, and the scope restriction on a reused strategy
object can be dropped at the re-pin. P4's `fullStep` class (bypass ⇔ armed watch) relies on the
mirror, so the change widens the scope in which P4's classification is faithful. It does not
change any P4 statement.

### 2.5 P4c: the regime hypotheses and the run-level discharge

**The exceptional classes, per solve.**

| Class | Bound per solve | Status |
|---|---|---|
| `seed` | exactly the first major | **[provable]** `started_after_first` |
| `wdRestore` | ≤ 1, and 0 unless `warmIngest ∧ warmFullStep` | **[provable]** `wd_restore_le_one`, `wd_needs_arming` |
| `rollback` | not bounded by itself; each one undoes the commit before it | **[provable]** `rollback_undo`; erased pairwise (`erase_run`) |
| `fullStep` | 0 unless `warmIngest ∧ warmFullStep`; otherwise no bound independent of the budget, because each new best resets the window (S:9764-9771) | **Rg-FS**: eventually `fs = none`. [provable] that it is absorbing once reached (`fs_disarm_absorbing`) and free in the cold regime; **[Hyp]** in the warm full-step regime |
| `zeroStep` | none found; at positive tolerances one is forced on every convergent tail (§2.11, "Convergent runs") | **Rg-Z**: eventually no zero-step commit. **[I], pending P4-RG-Z**, a code fact (the zero-step test FP-7 reads the QP's step). It EXCLUDES convergent tails when `qpFeasTol > 0` |
| `boxProject` | none found | **Rg-B2**: eventually no B2. **[I], pending P4-RG-B2**, a code fact (B2 needs a non-finite subproblem at a point outside the box by rounding, S:10314-10315) |

```lean
def Regime (cfg : Cfg) (c : Leaf) (s : DState σ) (a : Ans σ) : Prop :=
  ¬ ExcAt cfg c s a .boxProject ∧ ¬ ExcAt cfg c s a .zeroStep ∧ ¬ ExcAt cfg c s a .fullStep
inductive StepCls | ref | stay | undo

/-- **SR-2 on one solve (prefix form).** From `K₀` on (past the seed and the one revert, in the
regime), every major is a reference step, a resume, a stay, or an undo of the step before it. -/
theorem sr2_prefix (hPK : PK P cfg.K) (hq : QP_14 O) (hr : RS_22 O) (h0 : Init cfg (seq 0))
    (hnn0 : HNN (seq 0))
    (hrun : ∀ k < N, MajorRef cfg O (leaf k) (seq k) (.cont (seq (k + 1))) (ans k))
    (hK : 1 ≤ K₀) (hwd : ∀ k, K₀ ≤ k → k < N → ¬ WdRev cfg (seq k) (ans k))
    (hreg : ∀ k, K₀ ≤ k → k < N → Regime cfg (leaf k) (seq k) (ans k))
    (hK0 : K₀ < N → (leaf K₀).label ≠ .ROLLBACK) :
    ∃ (cls : ℕ → StepCls) (pr : ℕ → ℝ), ∀ k, K₀ ≤ k → k < N →
      (cls k = .ref →
        RefStep (P.strategy P.klvUpdate) cfg.K.σA (stepLS (proj (seq (k + 1))).x (pr k))
          (proj (seq k)) (proj (seq (k + 1))) ∨
        ((leaf k).resumes = true ∧ ResumeStep P cfg.rrr (proj (seq k)) (proj (seq (k + 1))))) ∧
      (cls k = .stay → proj (seq (k + 1)) = proj (seq k)) ∧
      (cls k = .undo → K₀ < k ∧ cls (k - 1) = .ref ∧ proj (seq (k + 1)) = proj (seq (k - 1)))

/-- Erasing stays and undone pairs from a classified sequence leaves a run of `R`. -/
theorem erase_run {T : Type} (R : T → T → Prop) (E : ℕ → T) (cls : ℕ → StepCls) (N : ℕ)
    (href : ∀ k < N, cls k = .ref → R (E k) (E (k + 1)))
    (hstay : ∀ k < N, cls k = .stay → E (k + 1) = E k)
    (hundo : ∀ k < N, cls k = .undo → ∃ j, k = j + 1 ∧ cls j = .ref ∧ E (k + 1) = E j) :
    ∃ (M : ℕ) (ι : ℕ → ℕ), ι 0 = 0 ∧ ι M ≤ N ∧ E (ι M) = E N ∧
      (∀ j < M, ι j < ι (j + 1)) ∧ ∀ j < M, R (E (ι j)) (E (ι (j + 1)))

/-- The unbounded-budget idealization: each major may carry its own `maxIter`. -/
def UMajorRef (cfg : Cfg) (O : Oracles σ) (c : Leaf) (s : DState σ) (r : Outcome σ)
    (a : Ans σ) : Prop :=
  ∃ M : ℕ, MajorRef { cfg with maxIter := M } O c s r a

/-- **SR-2, the `hstep` of the merged capped theorems, on the idealized infinite run.** After
erasing stays and undone pairs, infinitely many steps remain, each from `K₁` on a reference step
of the published funnel at the run-built data or a capped resume. At positive tolerances
(`qpFeasTol > 0`, the shipped configuration) NO RUN WHOSE ITERATES CONVERGE TO A POINT SATISFIES
THE HYPOTHESES (the zero-step test eventually fires; §2.11, "Convergent runs"): the conclusion is
informative only on tails whose steps do not vanish. At tolerance zero the model admits the
configuration and the theorem describes the idealized algorithm. -/
theorem sr2_unbounded (hv : cfg.Valid) (hΔmax : cfg.Δmax < ⊤) (hPK : PK P cfg.K)
    (hq : QP_14 O) (hr : RS_22 O) (on : σ.Eqb → Bool) (h0 : Init cfg (seq 0)) (hnn0 : HNN (seq 0))
    (hrun : ∀ k, UMajorRef cfg O (leaf k) (seq k) (.cont (seq (k + 1))) (ans k))
    (heqb : ∀ k, EqbConform on cfg (seq k) (ans k))
    (hreg : ∀ k, K₀ ≤ k → Regime cfg (leaf k) (seq k) (ans k)) :
    ∃ (ι : ℕ → ℕ) (pr : ℕ → ℝ) (Rs : ℕ → Prop) (K₁ : ℕ), StrictMono ι ∧
      (∀ j ≥ K₁,
        RefStep (P.strategy P.klvUpdate) cfg.K.σA
            (runLS (fun i => (proj (seq (ι i))).x) pr) (proj (seq (ι j))) (proj (seq (ι (j + 1)))) ∨
          (Rs j ∧ ResumeStep P cfg.rrr (proj (seq (ι j))) (proj (seq (ι (j + 1)))))) ∧
      (∀ n, ((Finset.range n).filter Rs).card ≤ cfg.maxEntries) ∧
      (∀ k, ∃ j, k ≤ ι j)

/-- The merged capped theorem with the resume relation generalized. Its proof
(`eventually_of_count_le` then `resume_finite_theorem1`) never reads the `HvenResume` clause,
so any relation `Q` works. -/
theorem capped_outcome_eventual_gen (P : FunnelParams) (η : ℝ) (D : LSData X) (hη : 0 < η)
    {Q : St X ℝ → St X ℝ → Prop} {R : ℕ → Prop} [DecidablePred R] (Mcap : ℕ)
    {seq : ℕ → St X ℝ} {K₀ : ℕ}
    (hstep : ∀ k ≥ K₀, RefStep (P.strategy P.klvUpdate) η D (seq k) (seq (k + 1)) ∨
      (R k ∧ Q (seq k) (seq (k + 1))))
    (hcap : ∀ n, ((Finset.range n).filter R).card ≤ Mcap)
    (hbdd : ∃ L, ∀ k, L ≤ (curM D (seq k)).φ) : Tendsto (hSeq D seq) atTop (𝓝 0)

/-- The composition: on the idealized run, in the regime, with `f` bounded below, `h → 0` along
the erased run. Same reading as `sr2_unbounded`: at positive tolerances no run whose iterates
converge to a point satisfies the hypotheses, so the conclusion is informative only on tails whose
steps do not vanish; at tolerance zero it describes the idealized algorithm. -/
theorem sr2_h_tendsto (hv : cfg.Valid) (hΔmax : cfg.Δmax < ⊤) (hPK : PK P cfg.K)
    (hσA : 0 < cfg.K.σA) (hq : QP_14 O) (hr : RS_22 O) (on : σ.Eqb → Bool)
    (h0 : Init cfg (seq 0)) (hnn0 : HNN (seq 0))
    (hrun : ∀ k, UMajorRef cfg O (leaf k) (seq k) (.cont (seq (k + 1))) (ans k))
    (heqb : ∀ k, EqbConform on cfg (seq k) (ans k))
    (hreg : ∀ k, K₀ ≤ k → Regime cfg (leaf k) (seq k) (ans k))
    (hL1 : ∃ L, ∀ k, L ≤ (measV (seq k).ev).φ) :
    ∃ ι : ℕ → ℕ, StrictMono ι ∧
      Tendsto (fun j => (measV (seq (ι j)).ev).θ) atTop (𝓝 0)
```

Why `sr2_unbounded` needs `Δmax < ⊤` and `EqbConform`: infinitely many erased-kept steps need
the stays and the undone pairs to be finite between two kept steps. Stays are bounded by
`stay_run_bounded` (which takes both). Undone pairs at one point halve the snapshot's radius
each time (the snapshot is taken BEFORE the growth, S:12292, and the rollback writes
`shrunk(r.Δ)`, S:9584), so after finitely many the rollback is refused (`RB`), which is terminal.

### 2.6 Annotations and discharges

| Statement | Tag | Why |
|---|---|---|
| `sr2_major`, `sr2_major_post` | [provable], conditional on `PK`, QP-14, RS-22, EV-4/EV-8 (`RefConform`), `HNN` | a 26-way split through `runMajor_sound`. The ref case is `fStep_iff_code`/`hStep_iff_code` in the driver's terms; the width uses `commit_width`; the stays use the P2 frames |
| `prelude_proj`, `hnn_step` | [provable] | `watchState` transcription; `hnn_step` by the write census of `ev` (commit, resume, B2, rollback, revert) |
| `resumeStep_reductionArm` | [provable] | definitional |
| `started_after_first`, `wd_restore_le_one`, `wd_needs_arming`, `fs_disarm_absorbing` | [provable], unconditional on the model | the three code facts above; `Init` gives `fs = none`, `started = false` |
| `rollback_undo` | [provable] | `rollback_armed_only_by_commit`, the snapshot written by `commitState`, and `retract` of the committed funnel restores the pre-judge `τ` (every judge call in a major starts from the post-prelude `τ`: rejects keep it, `judge_tau_of_ne`) |
| `sr2_prefix`, `erase_run` | [provable], conditional on `Regime` | `erase_run` is combinatorics on a stack |
| `sr2_unbounded`, `sr2_h_tendsto` | [provable], CONDITIONAL SCHEMA over the idealization; Rg-B2, Rg-Z are **[I], pending P4-RG-B2 / P4-RG-Z**, (warm) Rg-FS is **[Hyp]**. At positive tolerances (`qpFeasTol > 0`, shipped) no run whose iterates converge to a point satisfies the hypotheses (the zero-step test eventually fires), so the conclusion is informative only on tails whose steps do not vanish (the divergent witness, `x → ∞`); at tolerance zero the model admits the configuration and they describe the idealized algorithm. NOT COMPLETE until the convergent witness at tolerance zero (planned) exists and applies them (§2.11) | erasure is infinite by the stay and undo budgets; the cap by `entries_le_max`; `capped_outcome_eventual_gen` closes |
| `capped_outcome_eventual_gen` | [provable] | the merged proof, verbatim |
| Rg-B2, Rg-Z | **[I], pending P4-RG-B2 / P4-RG-Z** | code facts, not provable from the model; see the trace checks below |
| Rg-FS (warm regime) | **[Hyp]** | a code fact, not provable from the model |

**Merged theorems discharged or restated.**

- `SqpResume.sqp_capped_resume_outcome_of_eventual_reference_steps` (:370): its `hstep` is
  discharged on the erased idealized run by `sr2_unbounded`, with `D := runLS …`,
  `η := σA`, `R := Rs`, `Mcap := maxEntries`, provided the resume clause is read through
  `capped_outcome_eventual_gen` (the merged statement names `HvenResume P O εf κr D`, whose
  `ResumeObs` must be a function of the point; the sub-solve's `noClaim`/`unstopped` are not, so
  the merged form is not instantiated directly). Its `hcap` is discharged by
  `entries_le_max_reach`.
- `SqpResume.sqp_capped_resume_outcome_of_reference_steps` (:351): discharged only for runs with
  no exceptional class at all, i.e. `K₀ = 0`; with the seed always present that is the run
  started after the first major. In practice the eventual form above is the one that applies.
- `FunnelConvergence.resume_finite_theorem1` (:354): its `hstep` holds on the erased run past
  the last resume (which exists by the cap). COMPOSED in Lean (review fix, 2026-12-17):
  `sr2_last_resume` (from `sr2_unbounded` and `eventually_of_count_le`).
- `SqpResume.reduction_theorem1` (:282), `SqpResumeClamped.reduction_run_never_widens` (:196):
  discharged on the erased run from `K₁` under ONE more hypothesis, **Rg-RA**: every resume on
  the tail is a reduction-arm resume. Which arm fires is the sub-solve's answer, so Rg-RA is
  **[I], pending P4-RG-RA** (TRACE: RS-7's `feasible_resume`, `reduction_resume` at S:8611).
  COMPOSED in Lean on the erased run (review fix, 2026-12-17): `resumeStep_reductionArm_runLS`
  gives `ReductionArm` on the run-built data `runLS` (the earlier `resumeStep_reductionArm` gives
  it on `stepLS st'.x 0` only); `sr2_tail_never_widens` and `sr2_tail_theorem1` apply
  `reduction_run_never_widens` and `reduction_theorem1` to the tail of any erased run of the
  `sr2_unbounded` shape on which every resume meets the reduction inequality; their `h0`
  (membership at the tail start) is discharged when the tail starts after a reference step by
  `sr2_tail_never_widens_of_ref` (`klv_refStep_member`). **ARGUED, NOT COMPOSED**: the transfer
  of Rg-RA from the driver's resumes (what `P4-RG-RA` checks) to the erased run's resumes. Each
  erased resume is a driver resume at the same two projections, but that correspondence lives
  inside `sr2_unbounded`'s proof (its `κ`), not in its statement.
- `SqpResumeClamped` code hypotheses: **K3, RESTATED (review fix, 2026-12-17).** Old: "a
  widening resume needs a transition outside the reference set; the outside transitions are
  exactly `{seed, wdRestore, boxProject, fullStep, zeroStep}` plus undone commits." That list
  omitted the **feasibility-arm resume**. Code check (pin `907091f84`): its gate is the inf-norm
  `kkt_r.feasibility <= feasibility_tol` over rows and box (S:8567), while the re-base reads the
  rows' l1 violation `h_r = constraint_violation_l1(ev_r)` (S:8516), passed to
  `resume_from_restoration(h_r)` (S:8611), which writes `τ' = (1−κ)h_r + κτ` (FC:133) with no
  clamp. With `m` rows `h_r` can reach `m·feasibility_tol`, and `τ` has no positive lower bound,
  so `h_r > τ` is possible. The resume then widens (`τ' > τ`) and the resumed point lies outside
  its re-based funnel (`τ' < h_r`): `resumeStep_widens` (new, Lean). A later reduction-arm resume
  from that point can widen again (`gate_widen_iff`). New: **K3. A widening resume needs a
  transition outside `{reference steps, reduction-arm resumes}` (the run relation of
  `reduction_run_never_widens`); in the driver the transitions outside that set are exactly the
  classes `{seed, wdRestore, boxProject, fullStep, zeroStep}`, undone commits, AND feasibility-arm
  resumes that fail the reduction inequality.** Chosen form: the list completed (it holds on every
  run); on a tail where every resume is a reduction-arm resume (Rg-RA) the added member is empty
  and the list is the old one. The watchdog's member re-bases CLAMPED (`prelude_proj`), so it never
  widens; B2, full-step and zero-step commits leave `τ` untouched but may leave the point outside;
  a feasibility-arm resume with `h_r > τ` both widens and leaves the point outside. No Lean
  statement changes (K3 is a prose code hypothesis; the K3 text of the merged
  `SqpResumeClamped` header is not edited in this round). **K2** is about the conform candidate
  (`ClampedResume`), which is not shipped code; it is not discharged.
- README model–code item 16: the enumeration it asks for is `sr2_major` plus the class table
  (§2.5). Item 16's "watchdog restore at most once per solve" is `wd_restore_le_one`.

### 2.7 Rule 6 (witnesses), rule 7 (gaps), vacuity, and what P4 does not cover

**Witness plan** (extending `SqpDriverP2Model`):

1. `sr2_major` on the P2 run's majors: the X1 at `x = 0` (stay), the accepts `0 → ½ → ¾`
   (h-type reference steps; non-degenerate: every QP step is inside its radius), the reduction
   resume of `p2_accept_between` (`ResumeStep.reduction`). Conformance: `evC` equal to the judged
   values, which the P2 answers already choose.
2. `wd_restore_le_one`, attained: a new two-major warm witness on `cmCfg` with
   `warmIngest ∧ warmFullStep`, residual growing twice, so the revert fires once (count = 1). Also
   a cold run (count = 0, `wd_needs_arming`).
3. `rollback_undo`: `cm_majorRb` (exists; DEGENERATE in its `kf` reading).
4. `erase_run`: a five-step sequence with one stay and one undo.
5. `sr2_unbounded`, `sr2_h_tendsto`: an INFINITE lifted run on the P2 problem
   (`f = (1-2x)²`, `c = 1-x`), `x_{k+1} = (1 + x_k)/2` from `x = ½`, every major an h-type accept
   (`f` rises, so `pred < 0` and switching fails; `h` halves, so `h ≤ β τ` holds after the update),
   major `k` carrying `maxIter := k + 1`. Rg-B2, Rg-Z and Rg-FS hold on it. NON-DEGENERATE if each
   QP step fits its radius; to check when written.
6. `capped_outcome_eventual_gen`: through 5.

**Regimes not exercised** (rule 5): a warm full-step run whose mode stays armed (Rg-FS failing);
B2 inside a run; an SOC, slack-reset or failure-step commit as a reference step; a
feasibility-arm resume; the all-rows continuation.

**Rule 7 gaps**, repeated in every docstring that claims code behaviour:

- ℝ width (FP-11) and ℝ `h` (FP-9); `measV` reads `Rd.toR`, so a NaN reads 0. No judged path
  reads a NaN (FC:51-52); a resume's `h_r` is finite by the resume gate, not by KM-2 (corrected
  2026-12-18, `contracts/README.md` correction 38: an l1 sum of finite entries can overflow,
  S:678-692): the feasible arm bounds every `|cE_i|` and every positive `cI_j` by `feasTol` (S:8567)
  and the reduction arm bounds `h_r` by `rrr · h_in` (S:8576).
- **The trial-family reading.** `α` is an index, not a step size. The KLV switching test does not
  read `α`, so the reading is sound for the funnel. It would NOT be for a W&B05 (9) switching test
  (`α^{1-s_f}`); the filter strategy (IF-2) does not inherit SR-2.
- `σA` is the Armijo constant `η` (H1; `kFunnelSigma`, FH:98).
- The run is in engine units (column scaling); `h` and `f` are the engine's.
- QP-15 (now enforced, §0.3) is what makes "an optimal answer has a step" hold, through
  QP-14 in `runMajor_sound`.
- **The idealization.** `UMajorRef` lets every major carry its own iteration budget. No shipped
  solve is an infinite run; the restoration sub-solve's budget input (`subIn`) differs between a
  solve and its lift, so the lift is not "the same solve, longer". The asymptotic conclusions are
  about the idealized driver.
- Scope: `strategy = FunnelStrategy`, the production build, exception unwinding out of scope.

**Vacuity check.**

- `sr2_major`'s `hclean` and `RefConform` are satisfiable (item 1). `PK` is satisfiable at the
  shipped constants (`cmK` satisfies `FunnelParams`' positivity fields).
- `sr2_prefix`: prefix-only, `K₀ = 1` on the P2 run.
- **`sr2_unbounded`, `sr2_h_tendsto`: an infinite hypothesis.** Over `Major cfg` for one `cfg`
  it would be unsatisfiable (`cont_run_length_le`), which is why the lift is there. The lift is
  satisfiable only if item 5 is built; until then the two theorems are NOT WITNESSED and must
  say so.
- `wd_restore_le_one`: non-vacuous only with a witness attaining 1 (item 2).
- Rg-RA (for `reduction_theorem1`) and the warm Rg-FS are satisfiable on item 5 trivially (no
  resume, no mode). A run that satisfies Rg-RA with a resume is item 1's.

**What P4 does not cover.**

- Finite solves' convergence: a shipped solve is finite; P4 gives the prefix classification and
  the idealized limit, not a rate or a stopping guarantee.
- The radius, `λ`, the book beyond the cap, and the returned point.
- Whether B2, zero-step commits or (warm) full-step commits recur: Rg-B2, Rg-Z, Rg-FS stay
  hypotheses.
- Which resume arm fires (Rg-RA).
- The commit-indexed, radius-indexed run of `CriticalityRun` (P5).
- The undone commits' own points: `h → 0` is along the erased run, which skips them.
- The filter strategy.

### 2.8 Where the experimental keys matter for P4

| Statement | `trust_region_shrink_to_step` on | `trust_region_reset` on |
|---|---|---|
| `sr2_major`, `sr2_major_post`, `prelude_proj`, `hnn_step` | UNCHANGED: `proj` has no radius; the reject and rollback write only `Δ` | UNCHANGED: S:12322 and S:6194 write only `Δ` |
| `wd_restore_le_one`, `wd_needs_arming`, `fs_disarm_absorbing`, `started_after_first` | UNCHANGED | UNCHANGED: the watchdog keeps `Δ` (S:9855-9871) and neither key writes `fs` |
| `rollback_undo` | UNCHANGED in form. The rollback's ADMISSION changes (S:9566-9567 reads `rejection_hits_floor(r.Δ, r.step_inf)`), so which majors roll back changes | UNCHANGED |
| `sr2_prefix`, `erase_run` | UNCHANGED | UNCHANGED |
| `sr2_unbounded`, `sr2_h_tendsto` | statement UNCHANGED and TRUE; **proof changes (KEY)**: the undo budget reads `rejected(r.Δ, r.stepInf) ≤ shrunk(r.Δ)` and the stay budget reads `rejected ≤ shrunk` (§0.4's `halvingBudget` variant) | statement UNCHANGED and TRUE; **proof changes (KEY)**: the undo budget needs the order "snapshot (S:12292) before growth and reset (S:12313-12322)", so a commit-rollback pair still halves the snapshot radius even though the commit lifts `Δ` to `restart` |
| Rg-Z, Rg-B2 | form UNCHANGED | form UNCHANGED; **KEY**: plausibility moves, since a start radius `≥ restart` makes radius-limited steps rarer, and the zero-step test needs `¬regionLimited` |

No P4 statement is false under either key.

### 2.9 Type-check status

All 34 declarations of §2.2-§2.5 (18 definitions and types, 16 theorems) type-check with `sorry` bodies
against `GlobalizationProofs.SqpDriverStay`, `SqpDriverBookPrefix`, `SqpDriverInvariants`,
`SqpDriverRollback` and `SqpResumeClamped` (scratch file outside the repository; `lake env lean`,
2026-12-17), with no error. Corrections made before this draft:

1. `sr2_prefix` gained `hK0`: without it, a rollback at `K₀` undoes a commit before the regime
   starts, and no class fits it.
2. `fullStep` is keyed on the armed watch, not on the leaf kind (§2.2).

### 2.10 Estimate

| Item | Lines |
|---|---|
| definitions, `sr2_major` (26-way split), `prelude_proj`, `hnn_step` | ≈450 |
| counts (`wd_restore_le_one` and companions, `rollback_undo`) | ≈200 |
| `erase_run`, `sr2_prefix` | ≈200 |
| `sr2_unbounded` (erasure infinite: stay and undo budgets), `capped_outcome_eventual_gen`, `sr2_h_tendsto` | ≈350 |
| rule 6 witnesses (§2.7; the infinite lifted run is most of it) | ≈350 |
| **P4 total** | **≈1,550** |

### 2.11 Proof status (2026-12-17; REVIEWED 2026-12-17)

Code pin **`907091f84`** (SQP and QP code byte-identical to `69dd2182c`). Scope: both experimental
radius keys off. Everything below is **PROVED 2026-12-17; REVIEWED 2026-12-17** (PROCESS rule 2;
`sr2_unbounded` and `sr2_h_tendsto` are COMPLETE since 2026-12-18: the convergent witness at
tolerance zero exists and applies them, witness 5 below; the witness itself is added and REVIEWED
2026-12-18 by check), in the namespace `GlobalizationProofs.SqpDriver`.

**Modules** (registered in `GlobalizationProofs.lean`):

| Module | Content |
|---|---|
| `GlobalizationProofs/SqpDriverSr2.lean` | the §2.2-§2.5 definitions (verbatim) and `RegimeU` (correction 4); the 16 theorems; the helper lemmas |
| `GlobalizationProofs/SqpDriverSr2Model.lean` | the rule-5/6 witnesses, every P4 theorem applied |
| `GlobalizationProofs/SqpDriverZeroTolWitness.lean` | witness 5 (added and REVIEWED 2026-12-18 by check): the convergent run at tolerance zero |

**The statements and their Lean names.** P4a: `sr2_major`, `sr2_major_post`, `prelude_proj`,
`hnn_step`, `resumeStep_reductionArm`, `MajorAns.major`. P4b: `started_after_first`,
`wd_restore_le_one`, `wd_needs_arming`, `fs_disarm_absorbing`, `rollback_undo`. P4c:
`sr2_prefix`, `erase_run`, `sr2_unbounded`, `capped_outcome_eventual_gen`, `sr2_h_tendsto`.
`sr2_unbounded`, `sr2_h_tendsto` and `wd_restore_le_one` are marked proved because their witnesses
exist and apply them (below). `sr2_unbounded` and `sr2_h_tendsto` are CONDITIONAL SCHEMAS over the
idealization `UMajorRef` and the regime (Rg-B2, Rg-Z [I], pending P4-RG-B2 / P4-RG-Z; Rg-FS
[Hyp] in the warm full-step regime). At positive tolerances no run whose iterates converge to a
point satisfies their hypotheses ("Convergent runs", below); the convergent witness at tolerance
zero (witness 5) exists and applies them, so they are COMPLETE (2026-12-18).

**Corrections of 2026-12-17** (each statement false or unprovable as first written; old → new
approved on 2026-12-17):

1. `sr2_major`, `sr2_major_post`: add `hm : Mirror s`. Counterexample: a started state with
   `fs = none` and `funnel.full = true` satisfies `hclean` (the `fullStep` class reads `fs`), and
   `judge` then accepts any finite trial by the bypass (FC:58-60), which is not a reference step.
   `Mirror` holds on every reachable state (`mirror_step`); `sr2_prefix` and `sr2_unbounded`
   derive it, so their signatures are unchanged.
2. `sr2_major_post`: `hmain` gains `¬ ExcAt cfg c s a .rollback`. Counterexample: a measured major
   ending in `ROLLBACK/SUBPROBLEM` (N2) continues, neither commits nor resumes, and restores the
   snapshot, so `proj s' = proj m` fails.
3. `prelude_proj`: add `hkf : a.kf = true`. Counterexample: `preludeState` does not read `kf` and
   `WdRev` contains `kf = true`, so with `kf = false` the first conjunct's `¬ WdRev` holds while the
   watchdog can still revert. The code runs the prelude only on measured majors: the non-finite
   KKT test S:9625 returns (a rollback, S:9626-9627, or `kFinishManual`, S:9693) before the seed
   (S:9700-9746) and the watchdog (S:9756-9874).
4. `sr2_unbounded`, `sr2_h_tendsto`: `hreg : ∀ k, K₀ ≤ k → RegimeU cfg (leaf k) (seq k) (ans k)`,
   where `RegimeU` is `Regime` with the B2 clause read WITHOUT the iteration budget:
   `¬ (a.kf = true ∧ a.b2.isSome = true)`. In plain words: **no bound-projection commit at this
   major at any iteration budget**, no zero-step commit, no commit with the mode armed. The first
   form `Regime cfg` was unprovable: `ExcAt .boxProject` contains `Ptest cfg`, whose `iterLimit`
   reads `cfg.maxIter`; on the infinite lifted run `iter` rises at every continuing major, so the
   clause is eventually vacuous and B2 at every later major is admitted (a B2 commit is a
   reference step from neither point, the judge reading `f_old` after B2 and `h_old` before it).
   A budget-quantified form (`∀ M, Regime {cfg with maxIter := M} …`) was also considered; the
   budget-free `RegimeU` was chosen because it is just as easy to prove from, it implies `Regime`
   at every budget (PROVED, review fix 2026-12-17: `regimeU_regime`; its B2 clause drops a
   conjunct, and the other two clauses do not read `maxIter`), and it reads only recorded
   answers, so a trace checks it directly (`P4-RG-B2`). The converse on a continuing measured
   major (the build is reached there, so the dropped `Ptest` conjunct holds and `Regime` at that
   major's own budget gives `RegimeU`) is ARGUED, not proved. The infinite witness satisfies it
   (`lf_reg`).

**Dropped hypotheses** (a statement carries only what its proof uses):

- 2026-12-17: `wd_restore_le_one` drops `h0` and `hlast`. After a revert, "started and disarmed"
  is absorbing (`wd_disarms`, `absorbing`), whatever the run's start and its last major.
- 2026-12-17: `sr2_major` and `sr2_major_post` drop `hq`. QP-14 is not read; the cascade hands
  the committed point to the leaf.

**Side conditions added: none** beyond the four corrections. No merged definition or statement was
changed.

**Proof route.** `cont_shape` follows the cascade (`branch_p4`, the pattern of `branch_path` in
`SqpDriverBox`) and records, for each continuing leaf, the writes P4 reads: N1, N2, a stay
(`StayW`), a resume (`ResW`, through `resto_shape`) or a commit (`ComW`: the pre-commit state, the
committed context, and the committed funnel as ONE accepting `judge` call or the zero-step note,
`pipe_accept`). `refStep_of_judge` turns an accepting `judge` call into `RefStep.f`/`RefStep.h` of
the published funnel; `watch_cases` gives the revert's clamped re-base. `undo_pair` is the
two-major undo at any two configurations, which the lifted run needs. `sr2_unbounded` erases
through `kept_seq`: every stay and every undone pair lowers the potential `phi` (the EQ-9 `on` bit,
the halving budget of the radius, the unused rungs), so infinitely many kept steps remain;
`refStep_runLS` converts the one-step data to the run-built data at `α = j + 1`; the cap is the
entry count (`book_step`). Helper lemmas are public and audited.

**Witnesses** (PROCESS rules 5 and 6; `SqpDriverSr2Model`, details in its docstrings):

1. **The five-major P2 run** under `rfO` (`cmO` with RS-22 on `Sub`): `sr2_major_post` at the
   seed major (X1 stay), `sr2_major` at the A1 f-type commit, the two E2 reduction resumes and the
   A2 h-type commit (`p4_sr2_major_run`) and at a clean F2 stay (`p4_stay`); `hnn_step`,
   `started_after_first`, `sr2_prefix` (`K₀ = 1`, `N = 5`), `MajorAns.major`, `prelude_proj` (first
   conjunct), `resumeStep_reductionArm` (`p4_prefix_run`, `rf_hnn`); `rollback_undo` on 0, 1 and
   the `ROLLBACK/MEASURE` of `cm_majorRb`, `fs_disarm_absorbing` (`p4_rollback_undo`). DEGENERATE in
   the recorded `pred` values, the contract-level steps of major 3 and of the F2 stay, and the
   rollback's `kf = false`, as in `SqpDriverModel`/`SqpDriverP2Model`.
2. **`erase_run`** on five classified steps (`p4_erase`).
3. **The watchdog, count EXACTLY 1** (`p4_watchdog`, `wd_count_eq_one`): on `wdCfg` (warm ingest
   and warm full-step on) from `Init`, major 0 seeds and arms the watch and the bypass commits the
   QP's own step `p = 1`; major 1 at `x = 1` commits the GENUINE zero step; major 2's prelude
   reverts after two consecutive residual growths and the exit test ends the run. Applied:
   `wd_restore_le_one` (attained), `wd_needs_arming`, `prelude_proj` (second conjunct, the clamped
   re-base); the cold corollary `p4_cold_no_revert`. DEGENERATE in the recorded residual readings
   `1, 2, 3`, and in major 2's recorded `converged = true` (`wdA2`): at the restored point
   `x = 0`, where `h = 1`, that reading is false; its only role is to end the run.
4. **The INFINITE budget-lifted run, QP readings honest in exact arithmetic** (`p4_lifted`;
   in IEEE double `λ_k` overflows near `k = 709` and `h_k = e^{-k}` underflows near `k = 745`, so
   the witness is about the exact model, not a floating-point solve). A DIVERGENT tail. NOT on the P2
   problem. One variable, `f(x) = x`, ONE equality row `c(x) = e^{-x}` (`h = e^{-x}`), `x_k = k`,
   `Δ = 2`. The linearised row `e^{-x}(1 - p) = 0` has the one solution `p = 1`, so every QP answer
   is the QP's own: optimal, `p = 1` strictly inside the radius (`regionLimited = false`), the
   zero-step test fails (`1 > qpFeasTol`), the radius never grows (no binding step) and never
   reaches the floor. `pred = -(1 + μ_k/2) < 0` with the exact Lagrangian Hessian at the QP's own
   multipliers, so every major is an h-type `ACCEPT/H·COMMIT`; major `k` carries `maxIter = k + 1`.
   Every hypothesis of `sr2_unbounded` and `sr2_h_tendsto` is proved (`lf_run`: `UMajorRef`;
   `lf_reg`: `RegimeU`; `lf_eqb`, `lf_hnn0`, `lf_init`, `lf_fbdd`), the run is infinite
   (`lf_infinite`), and `h_k = e^{-k} → 0` directly (`lf_h_tendsto`). The recorded
   `converged = false` rests on the QP's multipliers (the stationarity residual stays above `2/5`,
   `lf_stationarity`); a multiplier re-estimate or a polish proposal would zero it and the
   convergence test would then fire once `h ≤ feasTol`. Disclosed in the docstring.
5. **Convergent witness at tolerance zero: BUILT (added and REVIEWED 2026-12-18 by check;
   `SqpDriverZeroTolWitness.p4_zero_tol`).** `f = x`, one equality row `c(x) = x + x²`, on `zCfg`
   (`cmCfg` with `qpFeasTol = optTol = feasTol = 0`, `Δinit = 1`), start `x₀ = 1/4`. Every QP
   reading is the QP's own in exact arithmetic: the linearised row has the one solution
   `p_k = -(x_k + x_k²)/(1 + 2x_k)`, so `x_{k+1} = x_k²/(1 + 2x_k)` with `0 < x_{k+1} ≤ x_k/2`
   (by an invariant, not a closed form); `|p_k| < 1 = Δ` (`regionLimited = false`); `p_k ≠ 0`
   at tolerance zero (`ZeroStep` false); `converged = false` (`h_k > 0`, no exact KKT point);
   the multipliers are the QP's own, `λ_{k+1} = -(1 + 2λ_k p_k)/(1 + 2x_k) ∈ [-1, 0)`,
   `λ_k → -1 = λ*` (LICQ at `x* = 0`); `pred_k = -p_k - λ_k p_k²` from the QP's model at those
   multipliers. Every accept is the judge's f-type verdict under `cmK` (ceiling, switching
   `0.999·h_k² ≤ |p_k| ≤ pred_k`, Armijo); `τ = 100` throughout; no growth, floor, reject,
   restore or zero step. Applied: `sr2_unbounded` and `sr2_h_tendsto` on the budget-lifted run
   (`K₀ = 0`, `on = id`), every hypothesis proved (`z_run`: `UMajorRef`; `z_reg`: `RegimeU`,
   including Rg-Z; `z_eqb`, `z_init0`, `z_hnn0`, `z_fbdd`, `cm_PK`, `z_qp14`, `z_rs22`). A
   GENUINE convergent instance: infinite (`z_infinite`), `x_k → 0` (`zX_tendsto`), `h_k → 0`
   along the whole run (`z_h_tendsto`). The same run applies P5'a (§3.13). Unexercised: the
   h-type arm, a reject, a resume, a stay, an undo, the cap, the floor and growth.

**Finding (the P2 problem cannot host the lifted witness honestly).** On `f = (1 - 2x)²`,
`c = 1 - x`, the linearised row's own step reaches the feasible optimum `x = 1` in one major
whenever it fits the radius, and every later QP step is `p = 0`: zero-step commits, so Rg-Z fails.
Keeping the steps nonzero while `x → 1` needs a binding radius, but commits never shrink the
radius and `Δ ≥ Δmin` (`radius_ge_min_reach`), so the steps eventually lie strictly inside it, the
honest `regionLimited` is `false`, and the zero-step test fires once `‖p‖ ≤ qpFeasTol`. More
generally: **on a tail where the iterates converge, the steps go to zero inside a radius bounded
below, so the zero-step test eventually fires and Rg-Z fails; Rg-Z and a convergent tail do not
coexist on an honest run at positive tolerances (`qpFeasTol > 0`).** `sr2_unbounded`/`sr2_h_tendsto` are therefore informative on tails
whose steps do NOT vanish (here `x → ∞` with `h → 0`), and say nothing about tails that converge to
a point, which end in zero-step commits (and, in the shipped solver, in the convergence test). The
§2.7 witness plan item 5 (a P2-problem run) was replaced by witness 4 for this reason. The trace
check `P4-RG-Z` classifies zero-step commits on a convergent tail separately.

**Convergent runs (review fix, 2026-12-17; stated at each theorem).** This finding is now stated
in the docstrings of `sr2_unbounded`, `sr2_h_tendsto`, `sr2_last_resume`, the module header
("What is proved", CONDITIONAL SCHEMAS), §2.5 and the §2.6 table, in two parts:

- (a) **At positive tolerances** (`qpFeasTol > 0`, the shipped configuration), **no run whose
  iterates converge to a point satisfies the hypotheses**: the zero-step test is absolute below
  step norm 1 (`‖p‖ ≤ qpFeasTol·max(1, ‖p‖)`, S:11590-11592) and the radius never falls below its
  floor (`radius_ge_min_reach`), so once the steps vanish they lie strictly inside the radius and
  the test eventually fires, which `RegimeU` excludes. The conclusion is informative only on tails
  whose steps do not vanish, as in the divergent witness (`x → ∞`). ARGUED, not a Lean theorem.
  Related and PROVED since 2026-12-18 (§3.13, rider 3; `SqpDriverP5Zero`):
  `zero_dichotomy_not_converge` (under `RegimeNZ` with `HonestRL` on the tail, at
  `0 < qpFeasTol < 1`, recurring plain commits give a non-convergent run) and
  `regime5_not_converge` (a run in `Regime5` with `HonestRL` on its tail does not converge). The
  `RegimeU` claim above stays ARGUED.
- (b) **At tolerance zero** (`qpFeasTol = optTol = feasTol = 0`, the mathematical algorithm), the
  model admits the configuration. No hypothesis or definition of P4 needs those tolerances
  positive: `Cfg.Valid` reads only `Δmin > 0` and the radius order, and `ZeroStep` becomes
  exactly `p = 0` (`‖v‖ ≤ 0·max(1, ‖v‖)`). Convergent runs are then not excluded, and the theorems
  describe the idealized algorithm: the zero-step test reads an exact zero step and the
  convergence test an exact KKT point; floating-point arithmetic is outside the model.
  Convergent witness at tolerance zero: BUILT (witness 5 above; added and REVIEWED 2026-12-18 by check);
  it applies the infinite-run theorems, which are therefore COMPLETE.

**What stays unexercised** (rule 5): a B2 move inside a run; an SOC, slack-reset or failure-step
commit as a reference step; a feasibility-arm resume (both resumes take RS-7's reduction
disjunct); the all-rows continuation; a resume with the stop latch set; an E1 rung or a shrink
rung as a stay; Z0 inside a run; `sr2_prefix`'s undo class on a run (the undo is exercised by
`rollback_undo` and on the toy sequence of `erase_run`); `sr2_prefix` from a `K₀` other than the
first post-seed major; a warm run whose mode stays armed (Rg-FS failing) and continuing majors
after a revert; on the lifted run, a resume (`Rs` empty), a stay or an undo, the restoration cap
and the radius floor.

**Trace checks** (`contracts/LINUX-WORKLIST.md`, beside P3-SUB): `P4-RG-B2` (Rg-B2),
`P4-RG-Z` (Rg-Z), `P4-RG-RA` (Rg-RA, for `reduction_theorem1` and
`reduction_run_never_widens`), and the asserts `P4-RS-22` and `P4-EV-8` for the rows P4 consumes.
Rg-B2, Rg-Z and Rg-RA are **[I], pending** their trace checks; Rg-FS stays **[Hyp]** in the warm
full-step regime. The regime index `K₀` of the three checks is fixed BEFORE the checked span is
read, by a rule stated in the worklist (review fix, 2026-12-17), so a check can fail.
The rows RS-22 and the opened EV-4/EV-8 forms (§2.2) are drafted here and in the worklist; the
sheets `restoration-subsolve.md` and `model-evaluation.md` are not edited in this round. [Updated
2026-12-18: the sheets now carry them, RS-22 in `restoration-subsolve.md` and EV-4 (opened),
EV-8 (opened) in `model-evaluation.md`, at pin `907091f84`, REVIEWED 2026-12-18; the anchors
were re-read there. EV-4's body is at S:678-692 at this pin (S:655-669 is its `ef0cc6796` line),
and the EV-8 ASSERT sits at S:12381, after the commit's branch closes, so that it also sees the
SOC commit (S:12338); the worklist's P4-EV-8 line is placed accordingly.]

**K2 and K3.** K3 is RESTATED (review fix, 2026-12-17; §2.6): the transitions outside
{reference steps, reduction-arm resumes} include the feasibility-arm resume, and with it added the
list is discharged by the classification. **K2 stays undischarged**: it
concerns the clamped-resume candidate `ClampedResume`, a candidate code change that is not
shipped, so no theorem about the shipped driver can discharge it.

**Audit.** `globalization-axioms.txt`: 1159 → 1312 entries (153 appended: every theorem of the two
modules); the earlier file is a byte-identical prefix; every new entry depends on a subset of
`[propext, Classical.choice, Quot.sound]` (two on `[propext]` alone). `axioms.txt` and
`qp-kernel-axioms.txt` are byte-identical.

**Review fix (2026-12-17; REVIEWED 2026-12-17).** One blocking point and six non-blocking points.

- **Convergent runs (blocking).** Stated at each theorem: see "Convergent runs" above.
- **K3 list completed.** The feasibility-arm resume is added (§2.6, with the code check);
  `resumeStep_widens` (new) proves that any resume with `h_r > τ` widens and leaves the resumed
  point outside. K3 is a prose code hypothesis, so **no Lean statement changes**: old → new is
  the K3 text, recorded in §2.6.
- **Discharges.** COMPOSED in Lean: `sr2_last_resume` (`resume_finite_theorem1`'s `hstep` past
  the last resume), `resumeStep_reductionArm_runLS`, `sr2_tail_never_widens`,
  `sr2_tail_never_widens_of_ref` (the `h0` through `klv_refStep_member`), `sr2_tail_theorem1`
  (`reduction_run_never_widens`, `reduction_theorem1` on the erased run). ARGUED, NOT COMPOSED:
  the transfer of Rg-RA from the driver's resumes to the erased run's (§2.6).
- **`regimeU_regime`** PROVED (`RegimeU` implies `Regime` at every budget); its converse on a
  continuing measured major stays ARGUED.
- **Witness labels.** Witness 3's `converged = true` at major 2 is DEGENERATE; witness 4 is
  honest in exact arithmetic only.
- **Trace checks.** `P4-RG-B2`, `P4-RG-Z`, `P4-RG-RA` read the checked span from a `K₀` fixed
  by a prefix rule before the span is read (worklist); `P4-RG-Z` states that a violation near the
  end of a converging solve concludes nothing about the theorems.
- **Regime tags.** Rg-B2, Rg-Z, Rg-RA read **[I], pending** their trace checks, in place of
  [empirical].

**Audit (review fix).** `globalization-axioms.txt`: 1312 → 1319 entries (7 appended: the seven
new theorems of section 10 of `SqpDriverSr2`); the earlier file is a byte-identical prefix; every
new entry depends on a subset of `[propext, Classical.choice, Quot.sound]`. `axioms.txt` and
`qp-kernel-axioms.txt` are byte-identical.

### 2.12 The convergent-tail follow-up: the zero-step dichotomy (drafted 2026-12-17; PROVED 2026-12-18; REVIEWED 2026-12-18)

**Status: approved to prove 2026-12-17 (as P5'c of §3.10); PROVED 2026-12-18; REVIEWED 2026-12-18**
(`GlobalizationProofs/SqpDriverP5Zero.lean`; §3.13). First type-checked with `sorry` bodies against
`GlobalizationProofs.SqpDriverSr2` in a scratch file outside the repository (`lake env lean`,
2026-12-17, no error). Code pin `907091f84`; every S anchor in this section is at `907091f84`.
The draft below is shown AS CORRECTED: `HonestRL` reads the floor (correction of 2026-12-18), and
D3 and D4 carry no `hΔinit` (the correction of 2026-12-17 that added it is superseded by that of
2026-12-18). Both corrections, with their reasons, are in §3.13.

**Why.** `sr2_unbounded` and `sr2_h_tendsto` assume Rg-Z (no zero-step commit on the tail). §2.11's
finding says Rg-Z and a tail converging to a point do not coexist on an honest run at the shipped
tolerances. The precise form of that finding: at a plain commit (`ACCEPT/F` or `ACCEPT/H`), the
committed point is the post-optimal point plus the QP step `v`, and the zero-step test
(S:11590-11592) is false there. So either `regionLimited` is false and
`‖v‖∞ > qpFeasTol·max(1, ‖v‖∞) ≥ qpFeasTol`, or `regionLimited` is true, and the honest reading
(S:11285-11292, caller step limit off; corrected 2026-12-18, §3.13) is the floor itself,
`‖v‖∞ ≥ min(Δmin, qpFeasTol)`; the first draft's `‖v‖∞ = Δ ≥ Δmin` is not what the engines give
(the window's centre is `clamp(0, lo, up)`, and a trust-region row can read active with a positive
slack). Every plain commit therefore moves the post-optimal point by at least
`min(Δmin, qpFeasTol)` (`1e-10` at the shipped defaults, `trust_region_min = 1e-10`,
`qp.feasibility_tol = 1e-9`). The follow-up states the run
WITHOUT Rg-Z as a dichotomy.

**The draft statements** (namespace `GlobalizationProofs.SqpDriver`):

```lean
/-- The three leaves a zero-step test that fires on a `P_opt` major can end in (S:11590-11668). -/
def ZeroLeaf : Leaf → Prop
  | .eqbHandoffZero => True
  | .restoreVerdict .zeroElastic _ => True
  | .accept .zero _ => True
  | _ => False

/-- `RegimeU` minus Rg-Z. -/
def RegimeNZ (cfg : Cfg) (c : Leaf) (s : DState σ) (a : Ans σ) : Prop :=
  ¬ (a.kf = true ∧ a.b2.isSome = true) ∧ ¬ ExcAt cfg c s a .fullStep

/-- The honest `regionLimited` reading (S:11285-11292, caller step limit off), as D3 reads it
(corrected 2026-12-18; §3.13 has the first form). -/
def HonestRL (cfg : Cfg) (_s : DState σ) (a : Ans σ) : Prop :=
  (qsE a).regionLimited = true → ∀ v, (qsE a).p = some v → min cfg.Δmin cfg.qpFeasTol ≤ ‖v‖

/-- (D1) One major: the three zero-step leaves, with their writes. -/
theorem zero_step_leaf (h : MajorAns cfg O c s r a) (hP : Popt0 cfg s a)
    (hZ : ZeroStep cfg (qsE a)) :
    (c = .eqbHandoffZero ∧ a.eqbOn = true ∧ a.eqbSuspect = true ∧
        ∃ s', r = .cont s' ∧ s'.x = (optS cfg s a).x ∧ s'.Δ = (optS cfg s a).Δ) ∨
      (∃ o, c = .restoreVerdict .zeroElastic o ∧ elasticApplied a = true ∧
        (preludeState cfg s a).ev.h.gtR cfg.feasTol) ∨
      (∃ v sfx, (qsE a).p = some v ∧ ‖v‖ ≤ cfg.qpFeasTol * max 1 ‖v‖ ∧ c = .accept .zero sfx ∧
        (sfx = .commit → ∃ s', r = .cont s' ∧ s'.x = (optS cfg s a).x + v ∧
          s'.Δ = (optS cfg s a).Δ ∧ s'.lamE = a.lamC.1 ∧ s'.lamI = a.lamC.2))

/-- (D2) The terminal test reads the RECORDED `converged`. -/
theorem finish_of_converged (h : MajorAns cfg O c s r a) (hkf : a.kf = true)
    (hc : a.converged = true) :
    c = .finishTest .converged ∧ r = .term .current (contState (preludeState cfg s a) a)

/-- (D3) The step floor at a plain commit. No `hΔinit` (§3.13: added 2026-12-17, dropped
2026-12-18); the validity, the initial state and the reachability are dropped too (none is read;
2026-12-18, `9b9a85626`). -/
-- Dropped 2026-12-18 (a statement carries only what it needs): hv, h0, hreach, none read.
-- Its region-limited case is exactly the HonestRL assumption; only the other case is derived.
theorem plain_commit_step_floor (hqf : cfg.qpFeasTol < 1)
    (h : MajorAns cfg O (.accept k .commit) s (.cont s') a) (hk : k = .f ∨ k = .h)
    (hon : HonestRL cfg s a) :
    min cfg.Δmin cfg.qpFeasTol ≤ ‖s'.x - (optS cfg s a).x‖

/-- (D4) The convergent-tail dichotomy on the budget-lifted run in the regime minus Rg-Z.
No `hΔinit` (§3.13). -/
theorem sr2_zero_dichotomy (hv : cfg.Valid) (hΔmax : cfg.Δmax < ⊤) (hPK : PK P cfg.K)
    (hσA : 0 < cfg.K.σA) (hq : QP_14 O) (hr : RS_22 O) (on : σ.Eqb → Bool)
    (h0 : Init cfg (seq 0)) (hnn0 : HNN (seq 0))
    (hrun : ∀ k, UMajorRef cfg O (leaf k) (seq k) (.cont (seq (k + 1))) (ans k))
    (heqb : ∀ k, EqbConform on cfg (seq k) (ans k))
    (hreg : ∀ k, K₀ ≤ k → RegimeNZ cfg (leaf k) (seq k) (ans k))
    (hon : ∀ k, K₀ ≤ k → HonestRL cfg (seq k) (ans k)) (hqf : cfg.qpFeasTol < 1)
    (hL1 : ∃ L, ∀ k, L ≤ (measV (seq k).ev).φ) :
    (∃ k, K₀ ≤ k ∧ ZeroLeaf (leaf k)) ∨
      ((∀ k, K₀ ≤ k → (leaf k = .accept .f .commit ∨ leaf k = .accept .h .commit) →
          min cfg.Δmin cfg.qpFeasTol ≤ ‖(seq (k + 1)).x - (optS cfg (seq k) (ans k)).x‖) ∧
        ∃ ι : ℕ → ℕ, StrictMono ι ∧
          Tendsto (fun j => (measV (seq (ι j)).ev).θ) atTop (𝓝 0))
```

Branch (ii) follows from `sr2_h_tendsto` (no zero leaf on the tail means `RegimeU` holds there) and
D3. Non-convergence on (ii) was CLAIMED here and is now PROVED under its condition (2026-12-18,
§3.13): D3's floor is relative to the post-optimal point, which is the iterate past the last
watchdog revert at a measured major with no B2 answer (`optS_x_eq`), so a plain commit moves the
iterate by the floor (`plain_commit_move`); if plain commits recur, the iterates do not converge
at `0 < qpFeasTol` (`zero_dichotomy_not_converge`). `RegimeNZ` alone does not force the
recurrence (SOC, slack-reset and failure-step commits and resumes are admitted); `Regime5` does
(`regime5_plain_recur`, `regime5_not_converge`). D1-D3 are one-major and reachability facts.
`HonestRL` is a reading of the QP answer, **[I], pending `P4-ZS-READ`** (below); `hqf` holds at
the defaults.

**(i) What the driver does when the zero-step test fires** (S:11590-11592:
`zero_step = !region_limited ∧ ‖p‖∞ ≤ qp_no_motion_tol(qp.feasibility_tol, ‖p‖∞)`,
`qp_no_motion_tol(t, s) = t·max(1, s)`, `qp_problem.h:286`):

1. **`EQB_HANDOFF_ZERO`** (S:11602-11608), when the equality basis is on and suspect: the basis is
   handed back, the row-coordinate carries are dropped, the subproblem is marked stale, and the
   major continues. No move, and the radius, funnel and rejection count are unchanged. The next major re-solves
   from the same point with every row. This leaf has no terminal reading of its own.
2. **`RESTORE_VERDICT/ZERO_ELASTIC`** (S:11614-11618, S:12049-12053), when the zero step came from the
   elastic tier and `h_old > feasibility_tol`: this is exhaustion, not KLV's `‖d‖ = 0`. Restoration
   is entered with no candidate (the trial is `x`). The reading is infeasible-side: inside the
   radius the elastic tier could not reduce the linearized violation. This is no KKT claim.
3. **`ACCEPT/ZERO·COMMIT`** otherwise (S:11616-11617: the verdict is `kAcceptObjectiveStep`,
   unjudged; S:11664-11668: `note_unjudged_commit`). The commit (S:12285-12392) moves to `x + p` with
   `‖p‖∞ ≤ qpFeasTol·max(1, ‖p‖∞)` and installs the QP's prices as `λ`. The radius does not grow,
   because the growth test needs a binding step and `region_limited` is false. At the NEXT major the
   point is re-measured and the convergence test (S:10017-10020) reads:
   - `stationarity ≤ optimality_tol`;
   - `engine_within(feasibility_tol)` (rows and box);
   - `complementarity ≤ optimality_tol`;
   - `dual_sign_within(optimality_tol)`;
   - on a scaled solve, also the caller-unit feasibility guard (S:10031-10035) and the column guard
     (S:10057-10103).

   The readings it gets at `x + p`, with the QP's prices `λ`:
   - **Stationarity:** `‖∇ₓL(x + p, λ)‖ ≤ r_stat + (‖H‖ + Lip(∇L))·‖p‖`, where `r_stat` is the QP's own
     stationarity residual `‖g + Hp + Jᵀλ‖`.
   - **Feasibility:** `|c(x + p)| ≤ r_row + O(‖p‖²)`, where `r_row` is the QP's own row residual
     `‖c + Jp‖`.

   So the test reads the QP's own KKT residuals at its tolerance, up to `O(qpFeasTol)`. That is
   three decades below the default `optimality_tol = feasibility_tol = 1e-6`
   (`docs/migration-0.2.md`, "Zero-step short-circuit"). Complementarity and the dual sign are
   NOT implied by the zero step: a row strictly slack at the iterate can carry a positive price
   (S:9997-10007). If the test passes, the leaf is `FINISH_TEST/CONVERGED` (D2;
   `kFinishCurrent`, S:10171-10233; `kOptimal`, S:12434). If it fails, the solve continues. A QP
   answering zero again commits again in place, until a limit leaf (`FINISH_TEST/LIMIT`). So branch
   (i) ends the solve only through the convergence test.

In the model, `converged` is a RECORDED answer: D2 says only that the leaf follows it. The
residual readings above are **[I], pending `P4-ZS-READ`**.

**Trace item** (registered in `contracts/LINUX-WORKLIST.md`): `P4-ZS-READ`. Per zero-step leaf, it
records the leaf and, for `ACCEPT/ZERO·COMMIT`, the next major's four conjuncts and the QP's own
residuals. Per `ACCEPT/F`/`ACCEPT/H` commit, it records `region_limited`, the step's inf-norm, the
radius and the active trust-region pins (the `HonestRL` reading, corrected 2026-12-18:
`region_limited → ‖p‖∞ ≥ min(trust_region_min, qp.feasibility_tol)`).

**At tolerance zero** (§3.10). With `qpFeasTol = 0` the floor of D3 is `0`. Branch (ii) then admits
runs that converge to a point, and P4's run-level schemas apply to them.

## 3. P5: the extraction to `CriticalityRun`, and the resume clause redesigned

**Scope (decided 2026-12-17).** The statements below are for the shipped defaults: both
experimental radius keys OFF. The keys are NOT modelled in Lean. §3.6 says, per hypothesis, what
each key makes FALSE, leaves UNCHANGED, or makes DISCHARGEABLE.

### 3.1 What P5 must supply, and what P4 does not

The targets are the hypotheses of `SqpCriticality.sq1_trichotomy` (:713), `sq1_fTail_liminf`
(:895), `sq1_trichotomy_with_hb` (:972), `sq1_carry_forward_floor` (:1049) and
`SqpNoSubPropagation.sq1_noSub_of_start_floor` (:268), all over a `CriticalityRun` (:162):
`kind`, `Δ`, `Δ_pos`, `f_coh`, `h_coh`, `r_coh`, and the rows `h0` (`FunnelInit`), `hL5`,
`hL6`, `hcf`, `hcap`. The rows L1, L3, L7 and `HBranchCriticality` are analysis hypotheses about
the oracle; P5 does not touch them.

P4's erased run is almost a `CriticalityRun`. Three things separate them.

1. **The trial is indexed by the radius.** `f_coh` reads `D.trial x (Δ k)`, and L3, L6 and L7
   quantify over radii the run never tried. P4's trial-family reading (`runLS`, `α` an index)
   cannot supply that. P5 needs a radius-indexed trial map per erased point. The model's QP is a
   relation and Q4 (determinism) is unverified and unused (C3), so P5 takes the map as a given
   object `T : TrialMap σ` with a Q4-shaped CONFORMANCE: at every radius the run tried at that
   point, `T` returns the trial the run judged. At untried radii `T` is the analysis object the
   L-rows speak of. It is indexed by the erased index, not by the point, so the seed and
   pending-rung dependence of the QP (which differ between two visits of one point) do not make
   it ill-defined.
2. **`r_coh` cannot be met.** It asks a restore to satisfy the KLV restoration postcondition
   (`member`, `hProgress`); the shipped resume's gate reads neither (`SqpResume` header; design
   §3e). P5 replaces it by the resume's actual shape (`HvenCritRun.r_coh'`) and uses the entry
   cap to reach a restore-free tail, which IS a `CriticalityRun` with `r_coh` vacuous.
3. **`FunnelInit` holds only at a cold start.** A warm re-base (S:9722-9727) or any resume makes
   `τ ≠ max(τ̄, κ̄h₀)`. The merged theorems read `FunnelInit` only for `h → 0`
   (`sqp_KLV_theorem1`) and for width positivity (`crit_run_width_pos`). P5 restates the
   trichotomy with `0 < τ₀` and membership at the tail start (`sq1_trichotomy_tail`).

### 3.2 Type extensions

```lean
/-- The criticality run's point: the erased-run index with the evaluated iterate. -/
abbrev CX (σ : Sig) := ℕ × Pt σ
/-- The radius-indexed trial map at each erased index (Q4 replaced by a selection), and `χ`. -/
structure TrialMap (σ : Sig) where
  trial : ℕ → ℝ → Pt σ
  pred : ℕ → ℝ → ℝ
  crit : ℕ → ℝ
  crit_nonneg : ∀ j, 0 ≤ crit j
def TrialMap.toCrit (T : TrialMap σ) : CritData (CX σ) where
  meas e := measV e.2.2
  trial e Δ := (e.1 + 1, T.trial e.1 Δ)
  pred e Δ := T.pred e.1 Δ
  crit e := T.crit e.1
  crit_nonneg e := T.crit_nonneg e.1

/-- `CriticalityRun` with `r_coh` replaced by the shipped resume's shape (RS-8 re-base, RS-22),
and the start radius recorded. -/
structure HvenCritRun (P : FunnelParams) (η κr : ℝ) (D : CritData (CX σ)) where
  seq : ℕ → St (CX σ) ℝ
  kind : ℕ → StepKind
  Δ : ℕ → ℝ
  Δstart : ℕ → ℝ
  Δ_pos : ∀ k, 0 < Δ k
  f_coh : ∀ k, kind k = .fStep →
    FStep (P.strategy P.klvUpdate) η D.toLS (seq k) (Δ k) ∧
      seq (k + 1) = ⟨D.toLS.trial (seq k).x (Δ k), (seq k).s⟩
  h_coh : ∀ k, kind k = .hStep →
    HStep (P.strategy P.klvUpdate) D.toLS (seq k) (Δ k) ∧
      seq (k + 1) = ⟨D.toLS.trial (seq k).x (Δ k),
        P.klvUpdate (seq k).s (curM D.toLS (seq k)) (trialM D.toLS (seq k) (Δ k))⟩
  r_coh' : ∀ k, kind k = .restore → ∃ y : Pt σ,
    seq (k + 1) = ⟨((seq k).x.1 + 1, y), P.rebase (seq k).s (measV y.2).θ⟩

/-- The P5 regime on a major, beyond P4's `Regime` (criticality notes §5 item 5, made formal). -/
def Regime5 (cfg : Cfg) (c : Leaf) (s : DState σ) (a : Ans σ) : Prop :=
  Regime cfg c s a ∧ c.label ≠ .ROLLBACK ∧ c.label ≠ .FAILURE_STEP ∧
    elasticApplied a = false ∧ (vOut cfg s a).socApplied = false ∧
    (vOut cfg s a).srAdmitted = false ∧
    (∀ r, c ≠ .ladderRung .shrink ∧ c ≠ .routedRung .shrink r) ∧
    (c.label = .REJECT_SHRINK → a.evT.finite = true)

/-- Q4-shaped conformance: at every major of the stretch of erased point `j`, the map's value at
that major's radius is the trial the major judged (the committed point at the commit). -/
def TrialConform (cfg : Cfg) (seq : ℕ → DState σ) (leaf : ℕ → Leaf) (ans : ℕ → Ans σ)
    (ι : ℕ → ℕ) (T : TrialMap σ) : Prop :=
  ∀ j k, ι j ≤ k → k < ι (j + 1) → ∀ r : ℝ, (seq k).Δ = (r : Radius) →
    ((leaf k).label = .REJECT_SHRINK → ∃ v, (qsE (ans k)).p = some v ∧
        T.trial j r = ((seq k).x + v, (ans k).evT) ∧ T.pred j r = (qsE (ans k)).pred.toR) ∧
    ((leaf k).commits = true → T.trial j r = (proj (seq (k + 1))).x ∧
        T.pred j r = (vOut cfg (seq k) (ans k)).ctx.pred.toR)
```

Each clause of `Regime5`, and why it is there:

| Clause | Excludes | Because |
|---|---|---|
| no rollback | undone commits | the undone commit's trial was ACCEPTED at its radius, so `hL6`'s "first acceptable compatible rung" is false at the rung below it |
| no failure-step commit | F1 | its trial is a failed QP's step, not the radius-`Δ` QP solution the L-rows read |
| no elastic-applied major | E3, the fallback | the judged step solves the elastic subproblem, not the radius-`Δ` QP |
| no SOC or slack-reset commit | A3, A6 | the committed point is not `trial(x, Δ)` (`f_coh`'s equation) |
| no shrink rung | a radius halved after a failed QP | no trial was judged at the abandoned radius, so `hL6`'s `¬Acceptable` there is about an untried radius |
| a rejected trial is finite | a NaN trial | `measV` reads NaN as 0, so `Acceptable` could hold in Lean at a trial the judge rejected as non-finite (FC:51-52) |

Non-shrink rungs and Z0 stay allowed: they keep the radius, and the trial judged after them at
that radius is the map's value there.

### 3.3 Statements

```lean
/-- The tail past the last restore is a `CriticalityRun` (`r_coh` is vacuous on it). -/
def HvenCritRun.tail (R : HvenCritRun P η κr D) (Kr : ℕ)
    (hcap : ∀ k, Kr ≤ k → R.kind k ≠ .restore) : CriticalityRun (P.strategy P.klvUpdate) η D
theorem HvenCritRun.tail_seq (R) (Kr) (hcap) :
    ∀ k, (R.tail Kr hcap).seq k = R.seq (Kr + k) ∧ (R.tail Kr hcap).kind k = R.kind (Kr + k) ∧
      (R.tail Kr hcap).Δ k = R.Δ (Kr + k)

/-- **The extraction (keys off).** An idealized run (P4's `UMajorRef`) in the P5 regime from
`K₀`, read on P4's erased indices `ι` past `J₀`, is an `HvenCritRun` for every conforming trial
map, and a conforming map exists. Its radius rows are discharged: `hL5` at `Δfl = Δmin`, `hL6`
with `γ = ½` at the tried radii, `hcf` on non-restore steps, `hcap` by the entry cap. -/
theorem extract_hvenCritRun (hv : cfg.Valid) (hΔmax : cfg.Δmax < ⊤) (hΔinit : cfg.Δinit < ⊤)
    (hPK : PK P cfg.K) (hq : QP_14 O) (hr : RS_22 O) (on : σ.Eqb → Bool)
    (h0 : Init cfg (seq 0)) (hnn0 : HNN (seq 0))
    (hrun : ∀ k, UMajorRef cfg O (leaf k) (seq k) (.cont (seq (k + 1))) (ans k))
    (heqb : ∀ k, EqbConform on cfg (seq k) (ans k))
    (hreg : ∀ k, K₀ ≤ k → Regime5 cfg (leaf k) (seq k) (ans k)) :
    ∃ (ι : ℕ → ℕ) (J₀ : ℕ), StrictMono ι ∧ (∃ T, TrialConform cfg seq leaf ans ι T) ∧
    ∀ T : TrialMap σ, TrialConform cfg seq leaf ans ι T →
    ∃ R : HvenCritRun P cfg.K.σA cfg.rrr T.toCrit,
      (∀ j, R.seq j = ⟨(J₀ + j, (proj (seq (ι (J₀ + j)))).x), (proj (seq (ι (J₀ + j)))).s⟩) ∧
      (∀ j, cfg.Δmin ≤ R.Δstart j) ∧                                               -- hL5
      (∀ j, ∃ m, R.Δ j = R.Δstart j * (1 / 2) ^ m ∧ ∀ i < m,                       -- hL6
        ¬ Acceptable (P.strategy P.klvUpdate) cfg.K.σA T.toCrit.toLS (R.seq j)
          (R.Δstart j * (1 / 2) ^ i)) ∧
      (∀ j, R.kind j ≠ .restore → R.Δ j ≤ R.Δstart (j + 1)) ∧                     -- hcf
      (∃ Kr, ∀ j, Kr ≤ j → R.kind j ≠ .restore)                                    -- hcap

/-- The trichotomy on a tail: `sq1_trichotomy` with `h0 : FunnelInit` replaced by
`hτ0 : 0 < (R.seq 0).s` and `hmem0 : (curM D.toLS (R.seq 0)).θ ≤ (R.seq 0).s`; every other
hypothesis and the conclusion verbatim. -/
theorem sq1_trichotomy_tail {X : Type} (P : FunnelParams) (D : CritData X) {η : ℝ}
    (R : CriticalityRun (P.strategy P.klvUpdate) η D) (hη0 : 0 < η) (hη1 : η < 1)
    (hτ0 : 0 < (R.seq 0).s) (hmem0 : (curM D.toLS (R.seq 0)).θ ≤ (R.seq 0).s)
    … -- hL1, hκH, hL3, hΔfl, hγ0, hγ1, hL5, hμ₆, hL6, hL7f, hL7h exactly as in `sq1_trichotomy`
    : Tendsto (hSeq D.toLS R.seq) atTop (𝓝 0) ∧
      ((∃ᶠ k in atTop, R.kind k ≠ .fStep) ∨
        ∀ ε, 0 < ε → ∃ᶠ k in atTop, R.kind k = .fStep ∧ D.crit (R.seq k).x < ε)
```

How they compose: `extract_hvenCritRun` gives `R` and `Kr`; `R.tail (Kr + 1) _` is a
`CriticalityRun` whose first step follows a reference step, so `hmem0` holds
(`klv_refStep_member`) and `hτ0` holds (the width stays positive on every reachable state: `τ₀ ≥
τ̄ > 0` and every write is a convex blend with a nonnegative `h`). `hL5` and `hL6` transfer to
the tail with `Δstart` shifted; `hL6`'s compatibility gate `μ₆·h ≤ Δstart·γ^i` only weakens the
extracted clause. Then `sq1_trichotomy_tail` applies, and `sq1_trichotomy_with_hb`,
`sq1_fTail_liminf` and `sq1_carry_forward_floor` restate the same way (their `h0` replaced as
above; `hcap` of `_with_hb` is vacuous on the tail).

### 3.4 Annotations, and the hypothesis-by-hypothesis discharge

| Hypothesis of the merged theorems | P5 status (keys off) | Basis |
|---|---|---|
| `kind` | **[provable]** a definition: `.fStep`/`.hStep` by the committing major's verdict (`acceptF`/`acceptH`), `.restore` for a resume | P4 `sr2_major`; `acceptKind` |
| `Δ`, `Δ_pos` | **[provable]** `Δ j` = the committing major's radius; `≥ Δmin > 0`; finite under `Δinit < ⊤` | P2 `radius_ge_min_reach`; `grow`, `shrunk`, `restartRadius` keep a finite radius finite |
| `Δstart` | **[provable]** a definition: the radius at the first major of the stretch of erased point `j` (after the previous commit's growth, S:12313-12319) | — |
| `f_coh`, `h_coh` | **[provable]**, conditional on `TrialConform` | P4 `sr2_major`'s tests at the radius-indexed data; `fStep_iff_code`, `hStep_iff_code` |
| `TrialConform` | its existence at the tried radii: **[provable]** under `Regime5` (the radii of the judged trials at one point are strictly decreasing, so the map is well defined there). That the analysis object at UNTRIED radii is the QP map: **[I], pending `P5-LROWS`** (was [empirical], Q4-shaped, NOT assertable beyond the tried radii; superseded 2026-12-18: [empirical] needs a recorded replay, `contracts/README.md`, and none exists; and rider 2 of §3.13 shows the proofs read the L-rows only at the tried radii, so the untried-radius reading is not used: `TrialConformN` fixes the map only there, and `vals_realize` makes the rest free; what remains is the tried-radius check `P5-LROWS`) | X1 shrinks before the next judged trial; commits end the stretch |
| `r_coh` | **replaced** by `r_coh'`, **[provable]** | P4 `ResumeStep`; RS-8, RS-22 |
| `h0` (`FunnelInit`) | **replaced** by `hτ0`, `hmem0` on the tail, **[provable]**; `sq1_trichotomy_tail` itself **[provable]** if the merged proof reads `FunnelInit` only through `sqp_KLV_theorem1` and `crit_run_width_pos` (checked by reading :409-430, :746, :816: it does) | `resume_finite_theorem1` replaces `sqp_KLV_theorem1` |
| `hL5` | **[provable]** at `Δfl = trust_region_min` | P2 radius invariant; criticality notes §10 FINDING, re-checked at `69dd2182c` (§0.4: every write keeps `Δ ≥ Δmin` at defaults) |
| `hL6` ladder equation, `γ = ½` | **[provable]** under `Regime5` | only X1 halves (S:12035 with `rejected = shrunk` off the key); non-shrink rungs and Z0 keep `Δ` |
| `hL6` `¬Acceptable` at the rungs below | **[provable]** at the tried radii under `TrialConform` and `Regime5` | each rung below was a judged, finite, rejected trial |
| `hcf` | **[provable]** on non-restore steps | the accept site keeps or grows (S:12313-12319) |
| `hcap` | **[provable]** | `entries_le_max_reach` (P2), P4 |
| `hNoSub` (T6), `hsm` (P-1) | **[Hyp]**, unchanged | analysis-scale, not code-checkable (criticality notes §10) |
| L1, L3, L7, `HBranchCriticality` | **[Hyp]**, unchanged | analysis |
| `Regime5` beyond `Regime` | **[I], pending `P5-RG5-CENSUS`** (was [empirical]; superseded 2026-12-18 by §3.10: [empirical] needs a recorded replay, and none exists) | code facts: whether SOC, elastic, failure-step, rollback and shrink-rung majors stop recurring |

### 3.5 Witnesses, gaps, vacuity, what P5 does not cover

**Witness plan.** P4's infinite lifted run (§2.7 item 5), prefixed by the P2 run's first two
majors: X1 at `x = 0`, radius 1 (the judged trial `x = 1` is rejected on Armijo), then the
h-type accept at radius ½. So the first erased stretch has a ladder with `m = 1` and a judged
rejected rung (`hL6` non-degenerate), and the tail is all h-type with no rejection (`m = 0`).
`TrialMap` from the 1-D linearized QP: `p(Δ) = clip(1 - x, ±Δ)`, which at the tried radii is the
run's step. A resume witness for `r_coh'`: `p2_accept_between`'s reduction resume, followed by the
tail. `sq1_trichotomy_tail` applied to the tail: its L-rows are the criticality notes' own
consistency models (`CriticalityModels`), not re-witnessed here.

**Unexercised:** warm start (`FunnelInit` false at the start), a rollback, any `Regime5`
exclusion, a feasibility-arm resume, an f-type commit on the tail of the infinite run, `TrialMap`
values at untried radii beyond the 1-D QP.

**Rule 7 gaps** (in addition to P4's): the radius is in engine units under column scaling; the
floor test and the shrink are one product in IEEE (FP-1), so `hL5` and the ladder are exact;
the trichotomy's floor `min(Δfl, γ·Δacc)` at `Δfl = trust_region_min` sits at the `1e-10` scale
(criticality notes §10, review R4); `measV`'s NaN-as-0 is why `Regime5` needs finite rejected
trials.

**Vacuity check.**

- `extract_hvenCritRun` takes P4's infinite lifted run: satisfiable only with P4's witness 5
  (NOT WITNESSED until it is built).
- `TrialConform` is stated for the extraction's own `ι`, and the theorem asserts that a
  conforming map exists. An earlier draft quantified it over every `ι`; that hypothesis is
  unsatisfiable for unrelated index sequences (two stretches forced to one value), which would
  have made the theorem vacuous. Corrected before this draft.
- `Regime5` with `Regime`: satisfiable on the witness.
- `hΔinit : Δinit < ⊤`: satisfiable (`cmCfg`).

**What P5 does not cover.** Majors outside `Regime5` (SOC, elastic, failure-step, slack-reset,
rolled-back commits, shrink rungs); the radius-indexed QP map at untried radii (Q4); the f/h
criticality rows; finite solves; warm starts at the run's own start (only through the tail);
the filter strategy.

### 3.6 The experimental keys, per hypothesis (not modelled in Lean)

| Hypothesis | `trust_region_shrink_to_step` on | `trust_region_reset` on |
|---|---|---|
| `kind`, `f_coh`, `h_coh`, `r_coh'`, `TrialConform` | UNCHANGED in form; the tried radii differ | UNCHANGED in form |
| `Δ`, `Δ_pos` | UNCHANGED (the floor pair is still one product, FP-1, so `Δ ≥ Δmin`) | UNCHANGED |
| `Δstart` | UNCHANGED as a definition | CHANGED as a value: `Δstart (j+1) = max(grown Δ j, restart)` (S:12322); the first `Δstart` is `max(·, restart)` (S:6194) |
| `hL5` | UNCHANGED: DISCHARGEABLE at `Δmin` | DISCHARGEABLE at the user-scale `Δfl = restart = max(Δmin, 0.1·Δbase)` for `j ≥ 1` (S:12646-12659). It was already dischargeable at `Δmin` with the key off: the key raises the scale, not the validity |
| `hL6` ladder equation `Δ = Δstart·γ^m` | **FALSE**: a rejection writes `min(Δ, ‖d‖∞)·½` (S:12631-12640, used at S:12035), not `Δ·½`. A restated ladder ("each rung at most half the one before, and every skipped radius `¬Acceptable`") is DISCHARGEABLE only under a QP-monotonicity hypothesis (the radius-`Δ'` solution equals the rejected step for every `Δ' ≥ ‖d‖∞`; the global-optimality ingredient `HBranchCriticality` already names) | UNCHANGED |
| `hL6` `¬Acceptable` at tried radii | UNCHANGED | UNCHANGED |
| `hcf` | UNCHANGED: the key changes rejections only | UNCHANGED and still TRUE (`max` only raises `Δstart`); across a resume still FALSE (the resume writes `restart` directly, S:8616), which the tail avoids |
| `hcap` | UNCHANGED | UNCHANGED |
| `h0` → `hτ0`, `hmem0` | UNCHANGED | UNCHANGED |
| `hNoSub`, `hsm` | UNCHANGED | validity UNCHANGED; the threshold at which they become automatic moves from `Δmin/μ` to `restart/μ` |
| L1, L3, L7, `HBranchCriticality` | UNCHANGED | UNCHANGED |
| `Regime5` | the no-shrink-rung clause UNCHANGED (the rung keeps `shrunk_radius`, S:10971) | UNCHANGED |

**No P5 hypothesis is dischargeable only with `trust_region_reset` on.** The code comment at
S:12647-12651 says FLT02 Theorem 7 "needs it: in the f-type case it bounds the accepted radius
below by min(rho_bar/2, rho0), which a carried radius cannot". In this model the carried radius
is floored at `trust_region_min > 0` (every shrink is guarded, P2-R; unchanged at `69dd2182c`
off the keys), so the accepted radius is bounded below by `trust_region_min`, and `hL5` holds at
`Δfl = trust_region_min`. The reset buys the bound at user scale (`0.1·Δbase` instead of
`1e-10`), which is what makes Theorem 7's per-step decrease meaningful in practice, but not its
validity. The comment's "cannot" is right only for a carried radius without a floor. This is a
wording item for the comment, not a candidate default change.

### 3.7 What P5 takes from P4

- `sr2_major`: the classification of every committing leaf, which defines `kind`, and the tests
  that give `f_coh`/`h_coh` once the trial map conforms.
- `erase_run` and `sr2_unbounded`: the erased indices `ι`, which are P5's commit-and-resume
  index. Under `Regime5` there is no undo, so the erasure removes stays only.
- `ResumeStep` and RS-22: `r_coh'`.
- `wd_restore_le_one`, `started_after_first`, `fs_disarm_absorbing`: the `K₀` past which the
  seed, the revert and (warm) the mode are gone.
- `Regime`, which `Regime5` extends; `RefConform`, `HNN`, `PK`, `UMajorRef`.
- `capped_outcome_eventual_gen` is not needed: `h → 0` on the tail comes from
  `resume_finite_theorem1` inside `sq1_trichotomy_tail`.

If P4's statements change, `extract_hvenCritRun` changes with them; P5 adds no transition fact of
its own beyond the ladder (X1 is the only halving under `Regime5`).

### 3.8 Type-check status and estimate

All 10 P5 declarations type-check with `sorry` bodies, together with the P4 definitions they
use, against the merged modules plus `GlobalizationProofs.SqpNoSubPropagation` (scratch file
outside the repository; `lake env lean`, 2026-12-17), with no error. `sq1_trichotomy_tail` was
checked with every hypothesis written out.

| Item | Lines |
|---|---|
| `TrialMap`, `HvenCritRun`, `tail`, `Regime5`, `TrialConform` | ≈150 |
| `extract_hvenCritRun` (the five discharged rows; existence of a conforming map) | ≈450 |
| `sq1_trichotomy_tail` and the three companion restatements | ≈200 |
| witnesses (§3.5; on top of P4's infinite run) | ≈200 |
| **P5 total** | **≈1,000** |

### 3.9 Witness-first finding (2026-12-17): the statement shape, not the theory

Before any P5 proof, §3.5's witness plan was checked first: can an HONEST infinite run satisfy
`Regime5`, `TrialConform` and the `HvenCritRun` fields together?

1. **The divergent run satisfies them, and the conclusion is trivial on it.** P4's lifted run
   (`f = x`, `c = e^{-x}`, `x_k = k`, `Δ = 2`, `p = 1`) satisfies `Regime5`. `TrialConform` holds
   with `ι = id`, `T.trial j r = (x_{j+1}, ev(x_{j+1}))`, `T.pred j r = -(1 + μ_j/2)`. That is the
   QP's own map for `r ≥ 1`; for `r < 1` the QP is infeasible and the value is unassertable. The
   fields hold with `kind = hStep`, `Δ = Δstart = 2`, `m = 0`, and no restore. Every step is h-type,
   so the trichotomy holds by its first arm and says nothing beyond `h_k = e^{-k} → 0`.
2. **At the shipped tolerances no honest run in the regime converges to a point.** §2.12 gives the
   reason: every plain commit moves `x` by at least `min(Δmin, qpFeasTol)` (PROVED 2026-12-18 for a
   run in `Regime5` with `HonestRL` on its tail: `regime5_not_converge`, §3.13). A second obstacle is
   independent of the first: a run converging to a KKT point with converging prices drives the
   recorded convergence test (S:10017-10020) true, and `FINISH_TEST/CONVERGED` ends it.
3. **At tolerance zero both obstacles go away** (§3.10). Tolerance zero is a MATHEMATICAL
   idealization, not a configuration the solver accepts: the shipped option validation rejects
   every zero tolerance (§3.13, 2026-12-18). `Cfg.Valid` reads only `Δmin > 0` and the
   radius order. With `qpFeasTol = 0`, `ZeroStep` means an exact zero step. `converged` is a
   recorded answer, so tolerance zero is a reading: an exact KKT point. No P3-P5 statement and no
   definition it reads (`Regime`, `RegimeU`, `Regime5`, `TrialConform`, `HvenCritRun`, `PK`,
   `RefConform`, `EqbConform`) needs a positive tolerance. An honest convergent run exists
   (§3.12), and it satisfies P4's `sr2_unbounded` and `sr2_h_tendsto` too.
4. **`Regime5` had a defect** (correction, 2026-12-17). It was built on `Regime cfg`, whose box
   clause contains `Ptest cfg`. That reads `cfg.maxIter`, so on the budget-lifted run the clause is
   eventually vacuous and B2 moves are admitted; a B2 commit is not `trial(x, Δ)`. This is P4's
   correction 4 again. Old: `Regime5 := Regime cfg c s a ∧ …`. New: `Regime5 := RegimeU cfg c s a ∧ …`.

### 3.10 The restated P5 (drafted 2026-12-17, approved to prove 2026-12-17; PROVED 2026-12-18; REVIEWED 2026-12-18)

**Status:** approved to prove on 2026-12-17 and PROVED on 2026-12-18, REVIEWED 2026-12-18, with the dated
corrections and the review riders of §3.13; §3.13 is the status of record. The text below is the
draft as approved, with pointers where §3.13 corrects it.

These supersede §3.2's `Regime5` and §3.3. Every declaration below type-checks with `sorry`
bodies against `GlobalizationProofs.SqpDriverSr2` and `GlobalizationProofs.SqpCriticality`, in a
scratch file outside the repository (`lake env lean`, 2026-12-17, no error). The type extensions
`CX`, `TrialMap`, `TrialMap.toCrit` and `HvenCritRun` are as in §3.2. `TrialConform` is §3.2's,
with its body factored as `ConformAt … j`.

**Order of the layers.** P5'b is the headline. P5'a is the structural layer under it, with no
budget lift. P5'c is §2.12. P5'd is the infinite extraction and the tail trichotomy, about the
tolerance-zero algorithm.

#### Regime5 (corrected)

```lean
def Regime5 (cfg : Cfg) (c : Leaf) (s : DState σ) (a : Ans σ) : Prop :=
  RegimeU cfg c s a ∧ c.label ≠ .ROLLBACK ∧ c.label ≠ .FAILURE_STEP ∧
    elasticApplied a = false ∧ (vOut cfg s a).socApplied = false ∧
    (vOut cfg s a).srAdmitted = false ∧
    (∀ r, c ≠ .ladderRung .shrink ∧ c ≠ .routedRung .shrink r) ∧
    (c.label = .REJECT_SHRINK → a.evT.finite = true)   -- corrected: `JudgedFin` (§3.13)
```

**NOT covered by any P5 statement**, because `Regime5` excludes it:
- rollback commits (undone commits);
- failure-step commits (F1);
- elastic-applied majors (E3, the fallback);
- SOC commits (A3) and slack-reset commits (A6);
- B2 bound projections, zero-step commits and commits with the full-step mode armed (`RegimeU`);
- shrink rungs (ladder or routed);
- rejected trials that are not finite.

Z0 (`EQB_HANDOFF_ZERO`) and the non-shrink rungs stay admitted. Whether these exclusions stop
recurring on a run is **[I], pending `P5-RG5-CENSUS`** (`contracts/LINUX-WORKLIST.md`). That item
records which exclusions fire, per problem, and the last index at which one fires.

**The trial map at untried radii.** `TrialConform` fixes `T` only at the radii the run tried.
That `T` at an UNTRIED radius is the radius-`Δ` QP map is not observed by any run, and no P5
statement needs it. The L-rows (L3, L7) quantify over every radius in their premise range, but
the proofs read them only at TRIED radii (the rejected rungs and the committed rung); at an
untried radius `T` is free. So the family is equivalent to the rows at the tried radii in the
premise range, read at the recorded values, and that is checkable on a trace given the constants
(corrected 2026-12-18, review rider; §3.13, `P5-LROWS`).

#### P5'a: the finite-run extraction (no budget lift)

```lean
structure CritPrefix (P : FunnelParams) (η : ℝ) (D : CritData X) (N : ℕ) where
  seq : ℕ → St X ℝ
  kind : ℕ → StepKind
  Δ : ℕ → ℝ
  Δstart : ℕ → ℝ
  Δ_pos : ∀ k < N, 0 < Δ k
  f_coh : ∀ k < N, kind k = .fStep → FStep … (seq k) (Δ k) ∧ seq (k + 1) = ⟨trial, (seq k).s⟩
  h_coh : ∀ k < N, kind k = .hStep → HStep … (seq k) (Δ k) ∧ seq (k + 1) = ⟨trial, klvUpdate …⟩
  r_coh' : ∀ k < N, kind k = .restore → ∃ y, seq (k + 1) = ⟨y, P.rebase (seq k).s (D.toLS.meas y).θ⟩

def TrialConformN cfg seq leaf ans ι M T : Prop := ∀ j < M, ConformAt cfg seq leaf ans ι T j
def endLeaf (leaf : ℕ → Leaf) (ι : ℕ → ℕ) (j : ℕ) : Leaf := leaf (ι (j + 1) - 1)

theorem extract_prefix (hv : cfg.Valid) (hΔinit : cfg.Δinit < ⊤) (hPK : PK P cfg.K)
    (hq : QP_14 O) (hr : RS_22 O) (h0 : Init cfg (seq 0)) (hnn0 : HNN (seq 0))
    (hrun : ∀ k < N, MajorRef cfg O (leaf k) (seq k) (.cont (seq (k + 1))) (ans k))
    (hK : 1 ≤ K₀) (hwd : ∀ k, K₀ ≤ k → k < N → ¬ WdRev cfg (seq k) (ans k))
    (hreg : ∀ k, K₀ ≤ k → k < N → Regime5 cfg (leaf k) (seq k) (ans k)) :
    ∃ (M : ℕ) (ι : ℕ → ℕ), ι 0 = K₀ ∧ ι M ≤ N ∧ (∀ j < M, ι j < ι (j + 1)) ∧
      proj (seq (ι M)) = proj (seq N) ∧ (∃ T, TrialConformN cfg seq leaf ans ι M T) ∧
      ∀ T, TrialConformN cfg seq leaf ans ι M T →
      ∃ R : CritPrefix P cfg.K.σA T.toCrit M,
        (∀ j ≤ M, R.seq j = ⟨(j, (proj (seq (ι j))).x), (proj (seq (ι j))).s⟩) ∧
        (∀ j < M, (R.kind j = .fStep ↔ endLeaf leaf ι j = .accept .f .commit) ∧
          (R.kind j = .hStep ↔ endLeaf leaf ι j = .accept .h .commit) ∧
          (R.kind j = .restore ↔ (endLeaf leaf ι j).resumes = true)) ∧
        (∀ j < M, cfg.Δmin ≤ R.Δstart j) ∧                                        -- hL5
        (∀ j < M, ∃ m, R.Δ j = R.Δstart j * (1 / 2) ^ m ∧ ∀ i < m,                -- hL6
          ¬ Acceptable (P.strategy P.klvUpdate) cfg.K.σA T.toCrit.toLS (R.seq j)
            (R.Δstart j * (1 / 2) ^ i)) ∧
        (∀ j, j + 1 < M → R.kind j ≠ .restore → R.Δ j ≤ R.Δstart (j + 1)) ∧     -- hcf
        ((Finset.range M).filter (fun j => R.kind j = .restore)).card ≤ cfg.maxEntries
```

This is P4's `sr2_prefix` (one solve, a fixed budget) together with the ladder bookkeeping. Under
`Regime5` there is no undo, so the erasure removes stays only. The hL6 extracted here is UNGATED:
every rung below the committed one was judged and rejected. It implies the merged gated form at
every `μ₆ > 0`. `hΔmax` is not needed, because a finite radius stays finite.

#### P5'b: finite-horizon counting (the HEADLINE)

The constants, written out. They are the ones `sq1_accept_radius` constructs inside the merged
trichotomy proof, which already has a finite form: it is a per-major statement. The asymptotic
part of the merged proof is ONLY the use of `h → 0` to put `μ·h` under the ladder's gap. Here that
use is an explicit hypothesis on the stretch, `hsmall`.

```lean
def accCeil (η ε c₁ κH n m M ν τlo : ℝ) : ℝ :=
  min ν (min 1 (min (2 * τlo / (n * m * M)) (min (ε / (1 + κH)) ((1 - η) * c₁ * ε / (n * M)))))
def accSlope (P : FunnelParams) (μA ε c₁ Δacc : ℝ) : ℝ := max μA (max 1 (P.δ * Δacc / (c₁ * ε)))
def fDec (η ε c₁ κH Δfl γ Δacc : ℝ) : ℝ :=
  η * (c₁ * (ε * min (ε / (1 + κH)) (min Δfl (γ * Δacc))))
def hRho (P : FunnelParams) : ℝ := P.κ + (1 - P.κ) * P.β
```

1. **`sq1_fStretch_count`** (analysis layer, any `CritPrefix`). Take consecutive f-type steps
   `[a, b)` with `ε ≤ χ_k`, under:
   - the stretch's L3 rows (band row and above-`ν` row: `c₁`, `κH`, `μc`, `ν`);
   - L7f and L7h (`n`, `m`, `M`, the same `μc` and `ν`);
   - L5 (`Δfl`) and L6 (`γ`, `μ₆`);
   - `0 < τ_a`;
   - the gate `hsmall : accSlope P (max μ₆ μc) ε c₁ Δacc · h_k ≤ min(γ·Δacc, Δfl)` on the
     stretch, with `Δacc = accCeil η ε c₁ κH n m M ν τ_a`;
   - L1 at the end only: `L ≤ φ_b`.

   The conclusion is `(b − a)·fDec η ε c₁ κH Δfl γ Δacc ≤ φ_a − L`. In words: at most
   `N_f(ε) = (φ_a − L)/(η·c₁·ε·min(ε/(1+κH), min(Δfl, γ·Δacc)))` f-type steps with `χ ≥ ε` in a
   row. The width stays at `τ_a` on an f-stretch (f-steps keep it), which is why `Δacc` is built
   at `τ_a`.
2. **`hStretch_width`** (the h-type companion). On a restore-free stretch `[a, b)`:
   `τ_b ≤ ρ^{#h}·τ_a` with `ρ = κ + (1 − κ)·β < 1`. Each h-type step writes
   `τ' = (1 − κ)·h' + κ·τ` with `h' ≤ β·τ`, and an f-type step keeps `τ`. At the defaults
   (`κ = ½`, `β = 0.99`), `ρ = 0.995`.
3. **`hStretch_count`** (which floor makes the h-count finite). The width has NO floor of its own:
   `τ' ≥ κ·τ > 0` shrinks geometrically forever. The count is finite only under a floor on `h`.
   If `hlo ≤ h_b` at the end of a non-empty restore-free stretch, then `hlo ≤ ρ^{#h}·τ_a`, because
   `h_b ≤ τ_b` (membership after an accept). So `#h ≤ log(τ_a/hlo)/log(1/ρ)`. Taken with
   `hlo = feasTol` and read in the contrapositive: after more than `log(τ_a/feasTol)/log(1/ρ)`
   h-type steps, `h < feasTol`. That meets the FEASIBILITY conjunct of the convergence test only,
   not the test.
4. **`regime5_fStretch_count`** (the plain-terms corollary on the driver). Assume
   `extract_prefix`'s hypotheses with `0 < σA < 1`. Then there are `M`, `ι` and a conforming map,
   and for EVERY conforming map `T` the following holds. Take erased points `[a, b) ⊆ [0, M)`,
   each ending in `ACCEPT/F·COMMIT`, with `ε ≤ T.crit j`, `L ≤ f(x_{ι b})`, and the L3/L7 rows of
   `T` at the erased points (`c₁`, `κH`, `μc`, `ν`, `n`, `m`, `M'`). Take also
   `0 < τ_{ι a}` and the gate with `γ = ½`, `Δfl = Δmin`, `μ₆ = μc`. Then
   `(b − a)·fDec σA ε c₁ κH Δmin ½ Δacc ≤ f(x_{ι a}) − L`.

   In plain terms: under L1, L3, L7 and the gate, a run in the regime reaches `χ < ε` within
   `N_f(ε)` consecutive f-type commits, or the stretch ends first. A stretch ends in one of these
   ways:
   - an h-type commit, bounded by items 2-3 under an `h` floor;
   - a resume (`*/RESUMED`; at most `maxEntries`);
   - the gate failing (`h` too large for the compatible ladder);
   - the end of the one-solve run: a zero-step leaf (§2.12: `ACCEPT/ZERO`, `EQB_HANDOFF_ZERO`,
     `RESTORE_VERDICT/ZERO_ELASTIC`), a terminal leaf (`FINISH_TEST/*`, `STOP/*`, the exits), or
     a major outside `Regime5` (the list above).

**Assumed, not derived:**
- **L1:** `L`, at the stretch end.
- **L3:** `c₁`, `μc`, `ν`, and the above-`ν` clause.
- **L7:** `n`, `m`, `M`.
- **L2:** `κH` (the Hessian bound).
- **The gate:** `hsmall`.

**Derived:** L5 (`Δfl = Δmin`), L6 (`γ = ½`, ungated), the classification, the width, and the
entry cap.

**Status:** CONDITIONAL SCHEMAS (PROCESS rule 3). L3 and L7 are analysis rows about `T`. The
proofs read them only at the tried radii (the rejected rungs and the committed rung), where `T` is
the run's recorded values; with `T` free at the untried radii (`vals_realize`), the family is
equivalent to the rows at the tried radii in the premise range, checkable on a trace once the
constants are fixed (`P5-LROWS`; corrected 2026-12-18, §3.13). `hsmall` reads only recorded `h`
and the constants, so it is checkable on a trace the same way. Their constants are not
code-known.

#### P5'c: the zero-step dichotomy

P5'c is §2.12 (D1-D4), unchanged.

#### P5'd: the infinite extraction and the tail trichotomy (the tolerance-zero algorithm)

`HvenCritRun.tail`, `HvenCritRun.tail_seq`, `extract_hvenCritRun` and `sq1_trichotomy_tail` are as
in §3.3. `extract_hvenCritRun` reads the corrected `Regime5`. Its signature is otherwise unchanged
and carries no tolerance hypothesis: it holds at every configuration. Its docstring and the
note carry the label:

> Stated for the tolerance-zero algorithm (`qpFeasTol = optTol = feasTol = 0`): the zero-step
> test reads an exact zero step and the convergence test an exact KKT point; floating-point
> arithmetic is outside the model.

The idealization is mathematical: the shipped option validation rejects zero tolerances (§3.13,
2026-12-18). At the shipped tolerances it holds too, but a run in its regime with `HonestRL` on its
tail does not converge to a point (§2.12; PROVED 2026-12-18, `regime5_not_converge`), so there it
speaks only of non-convergent runs. `HvenCritRun.tail`, `HvenCritRun.tail_seq` and
`sq1_trichotomy_tail` read no tolerance: their docstrings say "Tolerance-independent; used for the
tolerance-zero reading" (2026-12-18). `extract_hvenCritRun` and `sq1_trichotomy_tail` are
CONDITIONAL SCHEMAS: `Regime5` is a hypothesis about the run, and `TrialConform` fixes the map
only at tried radii.

### 3.11 What P5 does not cover (restated)

- Everything `Regime5` excludes (§3.10 list).
- The radius-indexed QP map at untried radii (Q4).
- The f/h criticality rows L3/L7, and `HBranchCriticality`.
- Warm starts at the run's own start (only through the tail).
- The filter strategy.
- At the shipped tolerances, convergent runs on the infinite side (P5'd); they are covered on the
  finite side by P5'b and P5'c.
- **The h-type arm on a convergent tail.** On the planned convergent witnesses `pred` is of
  order `‖p‖`, while `δ·h²` is of order `‖p‖²`, so the switching test holds and every accept is
  f-type (§3.12). No convergent run in the plan exercises `h_coh` on a tail.

### 3.12 Witness plan (PLANNED; BUILT 2026-12-18: `SqpDriverZeroTolWitness`, REVIEWED 2026-12-18 by check; `SqpDriverP5Witness2D` and `SqpDriverP5Witness2DApply`, REVIEWED 2026-12-18)

**The convergent witness** (P5'd, and P4's `sr2_unbounded`/`sr2_h_tendsto` at tolerance zero),
non-degenerate:
- Data: `f(x) = x`, ONE equality row `c(x) = x + x²`. The configuration is `cmCfg` with
  `qpFeasTol = optTol = feasTol = 0`.
- Start `x₀ = 1/4`, `Δ = 1`.
- The linearised row `c + (1 + 2x)p = 0` has the ONE solution `p = -(x + x²)/(1 + 2x)`, so the QP's
  answer is its own: optimal. `|p| ≤ x < Δ`, so honestly `regionLimited = false`.
- Iterates: `x_{k+1} = x_k²/(1 + 2x_k)`. They are positive, quadratically convergent to `x* = 0`,
  and never exactly `0`.
- `x* = 0`: `c'(0) = 1`, so LICQ holds. With the convention `L = f + λc`, `λ* = -1`.
- Prices: `λ_k = -(1 + 2λ_{k-1}·p_k)/(1 + 2x_k)` with `λ_{-1} = 0`. By induction they stay in
  `[-1, 0)`.
- `pred_k = |p_k| + |λ_{k-1}|·p_k² > 0`.
- Judge (`cmK`):
  - ceiling: `h_{k+1} ≤ τ = 100`;
  - switching: `0.999·h_k² ≤ |p_k|` holds while `0.999·x(1 + x)(1 + 2x) ≤ 1`, i.e. at `x₀ = 1/4`
    and below;
  - Armijo: `σA·pred ≤ 2σA·|p| ≤ |p| = f_k − f_{k+1}`.
- So EVERY accept is f-type and `τ` stays `100`. The radius stays `1`: no binding step, so no
  growth.
- `converged = false` at tolerance zero: `h(x_k) > 0`.
- `TrialConform` with `ι = id`.
- The fields: `kind = fStep`, `Δ = Δstart = 1`, `m = 0` (DEGENERATE ladder), no restore.

**The analytic hypotheses on this problem, checked.** The trichotomy's `crit` is GT 2010's
`π_k`, the tangential criticality measure. Here `n = m = 1` and `c'(x) ≠ 0`, so the tangent space
is `{0}` and **`χ ≡ 0`**. Consequences:
- **L3** (both clauses), **L7f** and **L7h** hold VACUOUSLY: their premise `ε ≤ χ_k` fails for
  every `ε > 0`.
- **L1** holds with `L = 0`: `f(x_k) = x_k > 0`.
- **L2** holds with `κH = 2`: the Lagrangian Hessian is `2λ_{k-1}` with `|λ| ≤ 1`.
- **L5** holds at `Δmin`.
- **L6** holds with `m = 0`.
- `hτ0` and `hmem0` hold: `τ = 100 > 0` and `h ≤ τ`.

So the trichotomy holds by its f-arm TRIVIALLY (`χ_k = 0 < ε`), and the witness is non-vacuity
for the extraction only. It is NOT evidence that the criticality conclusion has content on a
convergent run.

**A variant whose criticality conclusion has content.** PROPOSED here; BUILT and REVIEWED
2026-12-18 (§3.13, "The two-variable witness BUILT"); every value below re-derived against the
definitions. It needs a two-variable signature. Data: `f(x, y) = x + y²/2 + y⁴/4`, ONE row `c(x, y) = x + x²`, start
`(1/4, 1)`, `Δ = 1`.
- The `y`-step is Newton's: `y_{k+1} = 2y_k³/(1 + 3y_k²)`. It is quadratic and never `0`, and SOSC
  holds.
- `χ_k = π_k = |y_k + y_k³| > 0`, and `χ_k → 0`.
- Every compatible radius is feasible. With `μc = 1`, `h = x + x² ≥ |p_x|`, so L3/L7 read only
  the QP's own map.
- The rows hold with no tail (`K = 0`):
  - **L3:** `c₁ = ½`, `κH = 4`, `μc = 1`, `ν = 1`. Unclipped, `pred_y = φ'²/(2φ'') ≥ ½·φ'²/(1 + κH)`;
    clipped, `pred_y = φ'Δ − ½φ''Δ² ≥ ½φ'Δ`; and `pred_x ≥ 0`.
  - **L7f:** `n·M = 9/4`, since `ared − pred = −|λ|p_x² − (y·p_y³ + p_y⁴/4) ≥ −(9/4)Δ²`.
  - **L7h:** `½·n·m·M = 1`, since `θ(trial) = p_x² ≤ Δ²`.
- Every accept is f-type (switching from `pred ≥ |p_x|`), so the trichotomy's conclusion is its
  f-arm. That arm follows from `χ_k → 0`, which the witness proves directly (corrected
  2026-12-18, rider of the witness review; it said "genuine content"). What the witness adds is
  that the premise `ε ≤ χ_k` is satisfiable on a convergent run and that the trichotomy's first
  arm is refuted there.
- The counts against the run (2026-12-18, the independent review's evaluation, re-computed from
  the definitions): on the shipped-tolerance prefix (`ε = 1/200`, `U = 1`, `L = 0`, `τ_a = 100`)
  the combined bound `N(ε)` is about `9.8·10¹³` commits with the witness's radius floor
  `Δmin = 1/100`, and about `5.5·10²⁷` with the shipped floor `1e-10`, against 3 actual commits;
  the f-stretch decrease constant `fDec` is `1.25·10⁻¹⁰`, against an actual decrease of about
  `1.77·10⁻⁵`. The counts are worst-case termination guarantees, not rate estimates.

**The divergent witness** (non-vacuity of the extraction at the shipped tolerances) is P4's lifted
run (§3.9 item 1). It needs no new construction.

### 3.13 Proof status (2026-12-18; REVIEWED 2026-12-18, except the dated additions marked otherwise)

`GlobalizationProofs/SqpDriverP5.lean`. Code pin `907091f84`.

**Corrections of 2026-12-17 (approved).**
1. `Regime5`'s last conjunct. Old: `c.label = .REJECT_SHRINK → a.evT.finite = true`. New:
   `c.label = .REJECT_SHRINK → JudgedFin cfg s a`, where `JudgedFin` says the five readings the
   judge reads (`f_old`, `f_new`, `h_old`, `h_new`, `pred_df` of the judged context) are finite.
   Reason: the measure `measV` reads a non-finite reading as `0` (`Rd.toR`), so a reject verdict
   through the judge's non-finite arm (FC:47-51) does not give "not Acceptable" at the recorded
   values, and the ungated ladder cannot be extracted; `Vals.finite` is a separate recorded flag
   (EV-2 gives only `finite = false → f = NaN`, and since 2026-12-18 only on a values evaluation,
   `contracts/README.md` correction 37). `JudgedFin` is **[I], pending
   `P5-RG5-CENSUS`**.
2. Conformance at a rejected trial needs the step (`ConformAt` asks `(qsE a).p = some v`).
   `extract_prefix` takes QP-15 as an oracle hypothesis (`h15 : QP_15 O`, the P3 form in
   `SqpDriverBox`; [R], enforced by code at S:10893). The same hypothesis goes to
   `regime5_fStretch_count` and `extract_hvenCritRun`.
3. `extract_prefix` (and `regime5_fStretch_count`) gains `hKN : K₀ ≤ N`. Countermodel without it:
   `N = 0`, `K₀ = 1`, every run hypothesis vacuous, while the conclusion `ι 0 = K₀ ∧ ι M ≤ N`
   forces `K₀ ≤ N`.

**Added to §3.10's NOT-covered list:** a rejected trial with a non-finite judged reading.

**P5'a proved.** `extract_prefix`, with the corrections above and otherwise as in §3.10. Per major:
`p5_commit` (A1/A2: the leaf is `ACCEPT/F·COMMIT` or `ACCEPT/H·COMMIT`, and the start point,
the committed point and the recorded `pred_df` pass the published tests of that type),
`p5_reject` (X1: QP-15 gives the step, `JudgedFin` turns the reject verdict into "not
Acceptable"), `p5_stay`. Run level: `p5_run_inv` (the mirror, `HNN` and the new radius invariant
`RadInv`: the radius and the armed snapshot's radius are finite and in `[Δmin, Δmax]` when
`Δinit < ⊤`, `radInv_step`), `stretch_split`. `RadInv` is what makes the committed radius a real
number (`Δ_pos`) and the carry-forward hold (`grow` never lowers a radius `≤ Δmax`). CONDITIONAL
SCHEMA on `PK`, QP-14, QP-15, RS-22, `RefConform` and `Regime5`.

**P5'b proved (2026-12-18; REVIEWED 2026-12-18).** `GlobalizationProofs/SqpDriverP5Count.lean`:
`sq1_fStretch_count`, `hStretch_width`, `hStretch_count`, `regime5_fStretch_count` (items 1-4,
as in §3.10 with `h15` and `hKN` on item 4), and the further statement below. The per-major
content of the merged `sq1_accept_radius` and of the trichotomy's ladder floor is restated at one
point (`accept_pt`, `ladder_pt`), with the ceiling given by its properties; the merged statements
are unchanged. Drops (2026-12-18): `sq1_fStretch_count` drops `hμc : 0 < μc` and
`hμ₆ : 0 < μ₆`; `regime5_fStretch_count` drops the premise `0 < μc`. None is read.

**The combined count (further statement, drafted 2026-12-17, approved to prove the same day).**
The f-stretch count alone does not rule out unboundedly many commits with `χ ≥ ε`: stretches can
alternate with h-type commits. The intended line (an h-type commit only above the f-gate,
`h_old ≤ τ`, so `τ` is bounded below and `#h` is bounded) BREAKS on the merged constants: the
acceptance ceiling `accCeil` contains the LINEAR membership term `2τ/(nmM)`, so the f-gate is
`c(ε)·τ` for small `τ`, and with `c < 1` the h-type commits are consistent at every scale. L7h
itself gives the SQUARE-ROOT term (`½nmMΔ² ≤ τ ⇔ Δ ≤ √(2τ/(nmM))`). With the ceiling
`accCeilS = min(accK, √(2τ/(nmM)))` and the width-free slope `slopeS`, the f-gate is of order
`√τ` and the line goes through:
- `gate_width`: at a width `τ ≤ hGate` the f-gate is at least `τ`; so every h-type commit with
  `χ ≥ ε` has width `> hGate`. NO floor on `h` is assumed.
- `sq1_combined_count`: on a restore-free stretch with `χ ≥ ε`, `H = 0 ∨ hGate < ρ^(H-1)·τ_a`,
  the width stays at least `τlo = min(τ_a, κ·hGate)`, and `#f·fDecC ≤ (H + 1)·(U − L)`. Every
  f-type commit pays `fDecC`: below the gate through the certificate, above it through the
  switching test (`pred ≥ δh²`), so no f-type commit is uncovered.
- `sq1_combined_bound`: at most `N(ε) = H̄ + (H̄ + 1)·(U − L)/fDecC` commits,
  `H̄ = ⌊log_ρ(hGate/τ_a)⌋₊ + 1`. The order (2026-12-18): `N(ε) = O(ε⁻² log(1/ε))·(U − L)` per
  stretch (below, "Review riders", item 1).
- `regime5_combined_count` (the HEADLINE): on the driver, in `Regime5`, for every conforming
  trial map, every restore-free stretch of erased points with `χ ≥ ε` has at most `N(ε)`
  commits, and the erased run has at most `maxEntries` resumes. Within `N(ε)` regime commits
  after a stretch start the run reaches `χ < ε`, resumes, or leaves the regime by a named exit.
  Assumed: `L`, `U` (L1 and L1⁺), `c₁`, `μc`, `ν` (L3), `n`, `m`, `M'` (L7), `κH` (L2), `hmem`,
  `0 < τ_a`. Derived: `Δfl = Δmin`, `γ = ½`, `ρ`, `hGate`, `fDecC`, the classification, the
  width, the entry cap. No gate `hsmall`.

Two named hypotheses the single-stretch count did not need:
- **`hU` (L1⁺):** f bounded ABOVE along the stretch. An h-type commit may raise `f`, so the
  decrease of one f-run cannot be carried across it without an upper bound. Supplied, for
  example, by bounded iterates with `f` continuous (KLV26 Assumption 1's compactness).
- **`hmem`:** the stretch starts inside its funnel, `h_a ≤ τ_a`. It holds after every accept and
  after a reduction-arm resume. It FAILS after a feasibility-arm resume that lands outside its
  funnel (`h_r > τ`): the re-base gives `τ < τ' < h_r` (`SqpDriverSr2.resumeStep_widens`).

A code change that clamps the re-based width at the returned violation (width `≥ h_r`) is the
leading candidate for removing `hmem`: it would make `hmem` a fact after every resume. It is not
assumed anywhere.

**Added to the NOT-covered list (§3.11), 2026-12-17/18:**
- a rejected trial with a non-finite judged reading (excluded by `Regime5`'s `JudgedFin`);
- a stretch that starts at a feasibility-arm resume landing outside its funnel (`hmem` fails;
  `resumeStep_widens`).

**Unexercised by any witness (2026-12-18):**
- the h-type arm on a convergent run (§3.11);
- a rejected trial: NEITHER planned witness has any rejected trial, so the ungated ladder is
  exercised only with `m = 0`, and `JudgedFin` and `p5_reject` only vacuously;
- a rejected trial with a non-finite judged reading (outside the regime by construction).

**LATER item (not built).** A witness with one genuine rejected rung. On the two-variable problem
of §3.12 the radius never binds (`|p_y| = ½ < Δ = 1` at the start, Newton steps after) and every
full step passes membership, switching and Armijo, so no rung is rejected; a cheap variant was
not found. A rejected rung needs a first trial that fails Armijo or membership (for example a
start where the clipped step's model is inaccurate), on a different problem or start.

**P5'c (D1-D4) proved (2026-12-18; REVIEWED 2026-12-18).** `GlobalizationProofs/SqpDriverP5Zero.lean`:
`zero_step_leaf` (D1), `finish_of_converged` (D2), `plain_commit_step_floor` (D3, with the core
`plain_commit_step_floor_core`), `sr2_zero_dichotomy` (D4). Signatures as in §2.12, with:
- **Correction of 2026-12-17 (approved; SUPERSEDED 2026-12-18, see "Review riders" below): D3
  and D4 gain `hΔinit : cfg.Δinit < ⊤`.**
  Counterexample to the first form: `Cfg.Valid` admits `Δinit = ⊤`; `Init` then gives `Δ = ⊤`
  on a reachable state, and `Δ` stays `⊤` until the first shrink (`grow ⊤ = ⊤`, also under
  `Δmax < ⊤`). `HonestRL` reads only a finite radius, so it holds vacuously there, and a
  region-limited commit with `0 < ‖v‖ < min(Δmin, qpFeasTol)` violates the floor. With `hΔinit`
  the radius stays finite (`radInv_reach`). At the shipped defaults the hypothesis holds:
  `trust_region_initial = 1.0` (`include/hven/sqp/sqp_options.h:687`); its validation
  `r_gt(0.0, false)` (`include/hven/detail/sqp/sqp_options_fields.h:514`) admits `+inf`, which is
  outside D3/D4.
- `HonestRL` was unchanged on 2026-12-17: a reading about the TRUST REGION only (SUPERSEDED
  2026-12-18: it now reads the floor, below). **Scope of `HonestRL`, D3 and D4: caller step limit
  off** (`caller_step_limit ≤ 0`; `limit_subproblem_step`, S:7148-7152).
- D4's zero-step leaves' terminal readings stay **[I], pending `P4-ZS-READ`**.
- **Observed by code reading, [I], pending `P4-ZS-READ`; registered as a solver item:** after a
  zero step that does not pass the convergence test, the driver keeps committing in place until a
  limit leaf (`FINISH_TEST/LIMIT`): a zero step that neither terminates nor makes progress.

**Added to the NOT-covered list (2026-12-17):** the caller step-limit pin case. With the limit on,
`release_step_limit_pins` (S:7128-7146) folds the step-limit pins into `tr_active`, so
`region_limited` can be true with the step at the column-scaled limit (S:7148-7160). A later
model extension: it needs a `Cfg` step-limit field and the column-factor scaling.

**P5'd proved (2026-12-18; REVIEWED 2026-12-18).** `GlobalizationProofs/SqpDriverP5Inf.lean`:
`extract_hvenCritRun`, `HvenCritRun.tail`, `HvenCritRun.tail_seq`, `sq1_trichotomy_tail`, and the
shared core `prefix_core` (the run's own conforming map `confMap`; the explicit data `erasedSt`,
`kindOf ∘ endLeaf`, `radR`). Every P5'd docstring carried the label of §3.10 ("Stated for the
tolerance-zero algorithm …"); since 2026-12-18 `HvenCritRun.tail`, `HvenCritRun.tail_seq` and
`sq1_trichotomy_tail` say "Tolerance-independent; used for the tolerance-zero reading" instead.
Every stretch of the lifted run ends because the stays lower P4's potential (`phi_stay_lt`: EQ-9
and `Δmax < ⊤`); the construction takes `J₀ = 0`.
- `extract_hvenCritRun` gains `h15 : QP_15 O` (correction 2 above).
- Drop (2026-12-18): `sq1_trichotomy_tail` drops `hmem0`. Part (a) is the merged
  `resume_finite_theorem1` at `K = 0`, which reads no initial membership; the f-branch reads only
  the width's positivity (`tail_width_pos`, from `hτ0`).
- The composition of §3.3 (extraction, `tail` past the last restore, then
  `sq1_trichotomy_tail`) is not stated as one theorem here; its three parts are.

**Merge-time item.** P4's two infinite-run docstrings (`sr2_unbounded`, `sr2_h_tendsto`,
`SqpDriverSr2.lean`) carry the tolerance-zero wording since the P4 review fix; no edit to
`SqpDriverSr2.lean` was made on this branch.

**Witnesses (§3.12): NOT BUILT on this branch (2026-12-18).** Both were stopped on cost; no
statement was weakened. The reasons:
- **The 1-D run** (`f = x`, `c = x + x²`, `x₀ = ¼`, `Δ = 1`, tolerances 0; criticality measure
  identically zero here) is the non-vacuity witness for P5'a and for P4's two infinite-run
  theorems. P4's lifted witness (`SqpDriverSr2Model`, section 7) is about 400 lines for iterates
  in closed form (`x_k = k`). This run needs, in addition:
  - recursive iterates `x_{k+1} = x_k²/(1 + 2x_k)` with an inductive positivity and smallness
    invariant;
  - the prices `λ_k ∈ [-1, 0)` by induction;
  - the readings `pred_k`, `h`, `f` as exact reals;
  - the tolerance-zero configuration;
  - the P5 obligations: `Regime5`, QP-15, `JudgedFin` (vacuous: no rejects), and `hKN`.
- **The two-variable run** (`f = x + y²/2 + y⁴/4`, `c = x + x²`, start `(¼, 1)`) needs:
  - a new two-variable signature (the model witnesses use the one-variable `cmSig`);
  - the radius-`Δ` QP map at EVERY radius, as the trial map at untried radii (clipped Newton in
    `y`, exact in `x`);
  - L3 (`c₁ = ½`, `κH = 4`, `μc = ν = 1`, both clauses), L7f (`nM = 9/4`) and L7h
    (`½nmM = 1`) checked on all compatible radii;
  - the driver run itself.
  Estimate: about 1,500-2,500 lines. (BUILT 2026-12-18, about 1,650 lines: below.)

**LATER items (not built).**
- **A cheap convergent run with h-type accepts.** The same 1-D problem started OUTSIDE the
  switching region, at `x₀ = 1`:
  - `c = 2`, `p = -⅔` (unclipped at `Δ = 1`), trial `x = ⅓`, `h' = 4/9`, `pred = ⅔`;
  - switching fails, since `0.999·h₀² ≈ 4 > ⅔`, and the trial passes membership and the
    h-progress test at `τ = 100`;
  - so the first accept is h-type, and every later one is f-type (`0.999·x(1+x)(1+2x) ≤ 1` at
    `x = ⅓`).
  It exercises `h_coh` once. It does not exercise the h-type arm on a tail.
- A witness with a genuine rejected rung (above).

#### Review riders (2026-12-18; REVIEWED 2026-12-18)

The independent review of P5 at `4cfe84bb3` signed off with no blocking finding. These are its
riders, applied in one commit.

1. **The order of `N(ε)`.** `N(ε) = O(ε⁻² log(1/ε))·(U − L)` PER STRETCH, as `ε → 0` with the
   other constants fixed. From the definitions (`SqpDriverP5Count`): `accK = Θ(ε)`, `slopeS =
   Θ(1)`, so `hGate = Θ(ε)`; `τlo = min(τ_a, κ·hGate) = Θ(ε)`, so `accCeilS(τlo) = Θ(ε)`,
   `fGate(τlo) = Θ(ε)` and `fDecC = Θ(ε²)`; and `H̄ = O(log(τ_a/ε)/log(1/ρ))`. That is a log factor
   above the classical `O(ε⁻²)`. `N` is per stretch (a resume starts a new one) and depends on
   `τ_a`, through `H̄` and `τlo`. The constant is large at the defaults: `ρ = κ + (1 − κ)·β = 0.995`
   (`κ = ½`, `β = 0.99`), so `1/log(1/ρ) ≈ 199.5` and `H̄ ≈ 200·ln(τ_a/hGate)`. Stated in the
   docstrings of `sq1_combined_bound` and `regime5_combined_count`.
2. **The L-rows bind only at TRIED radii.** Every count proof reads L3, L7f and L7h only at the
   rungs of a stretch's ladder: the rejected rungs (`sq1_ladder_floor` evaluates the acceptance
   interval only at `Δstart·γ^i`, `i < j`) and the committed rung (`ladder_pt`). On the driver
   these are the tried radii, where `TrialConformN` fixes the map to the run's recorded values. At
   an untried radius the map is free. **The `Vals` check:** `Vals` admits every finite reading the
   rows need. `vals_realize` (proved): for every `θ ≥ 0`, every `φ` and any bundle there is a
   finite evaluation whose recorded `f`, `h` are `φ`, `θ` and whose `measV` reads `(θ, φ)`; `pred`
   is a plain real; and `θ ≥ 0` is no restriction, since `measV` carries it. So at an untried
   radius the map can be given a large enough `pred` (L3) and a trial with `θ = 0` (L7h) and
   `φ = φ_cur − pred` (L7f). The counts' bounds do not read the map, and the criticality value
   enters only through `ε ≤ χ` with a certificate monotone in `χ`. Hence the hypothesis family is
   EQUIVALENT to the rows at the tried radii in the premise range, read at the recorded `pred_df`,
   `f` and `h` (at `χ = ε`): checkable on a trace given the constants. "Unassertable" overstated
   the case. [Argued; the realizability step is proved.] Trace item `P5-LROWS` registered in
   `contracts/LINUX-WORKLIST.md`. Rewritten in `SqpDriverP5Count` (module header,
   `regime5_fStretch_count`, `regime5_combined_count`), `SqpDriverP5` (module header,
   `extract_prefix`), `SqpDriverP5Inf` (module header, `extract_hvenCritRun`,
   `sq1_trichotomy_tail`) and §3.10.
3. **Non-convergence at a positive tolerance: PROVED** (it was claimed). D4 bounds the distance
   from the post-optimal point, `PFrame` does not fix `x`, and `RegimeNZ` has no no-watchdog
   hypothesis; the proof supplies all three:
   - `optS_x_eq`: at a measured major with no B2 answer, from a started state with no watchdog
     revert, `(optS cfg s a).x = s.x` (`prelude_proj`, `disp_clean`);
   - `plain_commit_move`: so a plain commit moves the iterate itself by `min(Δmin, qpFeasTol)`;
   - `lifted_run_facts`: on the lifted run, `HNN`, started from index 1, at most one revert;
   - `zero_dichotomy_not_converge`: in `RegimeNZ` with `HonestRL` on the tail, at
     `0 < qpFeasTol < 1`, if plain commits recur the iterates converge to no point;
   - `regime5_plain_recur`: in `Regime5` plain commits recur (every stretch of stays ends,
     `phi_stay_lt`; resumes are at most `maxEntries`; a regime commit is plain, `p5_commit`);
   - `regime5_not_converge`: a run in `Regime5` with `HonestRL` on its tail does not converge at
     `0 < qpFeasTol < 1`.
   `RegimeNZ` alone does not force the recurrence (SOC, slack-reset and failure-step commits and
   resumes are admitted), so D4's docstring no longer claims non-convergence; it points to the two
   theorems. The P5'd docstrings and §3.10 now cite `regime5_not_converge`.
4. **`HonestRL` as D3 reads it.** The first form is refutable on the engines while D3's floor
   holds. Anchors verified at `907091f84`:
   - the IPQP window is centred at `c = min(max(0, lo), up)`, with `lo_eff = max(lo, c − Δ)`,
     `up_eff = min(up, c + Δ)` (`src/qp/ipqp/ipqp_engine.cpp:465-468`; the cited `:457-459` are the
     bound reads just above), and the SQP hands the SSN tier that centre (S:12855-12859). With
     `lo > 0` a pin is at `lo + Δ`, so `|p_i| = lo + Δ > Δ`. The walk centres its window at the
     clamped warm seed, not at `clamp(0, lo, up)` (`src/qp/walk/walk_engine.cpp:779-780`,
     `start_center` `:4347-4362`; the face refinement's gate at `:380-384` uses `clamp(0, lo, up)`),
     so with a seed a pinned coordinate is `c ± Δ` for the seed's `c`;
   - SSN flags a trust-region row active when `λ > slack` (`src/qp/ssn/ssn_engine.cpp:1366-1380`)
     and IPQP when `slack < κ·dual ∧ dual > μ` (`ipqp_engine.cpp:3086-3089`, `tr_active` at
     `:3135-3138`), so a flagged step's inf-norm can sit a slack below `Δ`;
   - `region_limited` is `any(tr_active)` (S:11291-11292).
   Neither reading follows from the code (a seed-centred pin can sit near `0`); the new one is the
   weaker, D3's own, and stays **[I], pending `P4-ZS-READ`**.
   Statement change: `HonestRL` old `(qsE a).regionLimited = true → ∀ v, (qsE a).p = some v →
   ∀ r : ℝ, (optS cfg s a).Δ = (r : Radius) → r ≤ ‖v‖`; new `(qsE a).regionLimited = true →
   ∀ v, (qsE a).p = some v → min cfg.Δmin cfg.qpFeasTol ≤ ‖v‖` (the state binder is now `_s`,
   unread). The worklist text (`P4-ZS-READ`) now asserts this floor, not `‖p‖∞ = Δ`.
5. **`hΔinit` dropped from D3 and D4** (this SUPERSEDES the correction of 2026-12-17). With the new
   `HonestRL`, the 2026-12-17 counterexample (a region-limited commit at `Δ = ⊤` with
   `0 < ‖v‖ < min(Δmin, qpFeasTol)`) violates `HonestRL` itself, and D3/D4 read no radius. The
   finite-radius conjunct the rider proposed ("`regionLimited → (radius finite ∧ floor)`") is not
   needed: D3 does not read it, so the weaker reading is taken. Anchor verified: at `Δ = +inf` no
   pin exists at the default `qp.trust_region_radius = +inf`
   (`include/hven/detail/qp/qp_options_fields.h:89`): the `+inf` override resolves to the QP option
   (`ipqp_engine.cpp:579-583`); a non-finite radius builds no window (`ipqp_engine.cpp:451-454`,
   `:467-468`; `walk_engine.cpp:759, 768-780`; `ssn_engine.cpp:1123-1140`); so `region_limited` is
   false and `HonestRL` holds vacuously. Caveat: with a FINITE `qp.trust_region_radius` and
   `Δ = +inf`, the IPQP and walk engines pin at the QP option's radius, and `HonestRL` is then the
   trace check. So the legal configuration `trust_region_initial = +inf` is back in scope of D3
   and D4. Statement changes: `plain_commit_step_floor_core` drops `(hΔ : RadOK cfg s.Δ)`;
   `plain_commit_step_floor` drops `(hΔinit : cfg.Δinit < ⊤)`; its now-unread `hv`, `h0`,
   `hreach` were at first renamed `_hv`, `_h0`, `_hreach` and kept, and were then DROPPED in the
   P5 tag commit `9b9a85626` (2026-12-18; a strengthening, fewer hypotheses; the §2.12 signature
   shows the final form);
   `sr2_zero_dichotomy` drops `(hΔinit : cfg.Δinit < ⊤)`.
6. **`P5-RG5-CENSUS` fixed** (`contracts/LINUX-WORKLIST.md`): `K₀ = max(K₀(P4), 1 + e)` with `e`
   the last exclusion and `K₀(P4)` the index P4's rule fixes before the replay (it gives `K₀ ≥ 1`
   and no watchdog revert from `K₀` on); `K₀` is defined after the fact, because this is a census,
   not a conformance check. Only the `ACCEPT/ZERO·COMMIT` is excluded among the zero-step leaves
   (`Regime5` admits `EQB_HANDOFF_ZERO`; `RESTORE_VERDICT/ZERO_ELASTIC` carries `elastic_applied`).
   The census records watchdog reverts.
7. **The tolerance-zero label.** `HvenCritRun.tail`, `HvenCritRun.tail_seq` and
   `sq1_trichotomy_tail` read no tolerance; they now say "Tolerance-independent; used for the
   tolerance-zero reading." Disclosed in `SqpDriverP5Inf` (module header, `extract_hvenCritRun`)
   and §3.9-§3.10: the shipped option validation REJECTS zero tolerances. Anchors verified at
   `907091f84`: `common.optimality_tol` `r_gt(0.0)`
   (`include/hven/detail/solver/common_options_fields.h:22`), `common.feasibility_tol` `r_gt(0.0)`
   (`:34`), `qp.feasibility_tol` `r_gt(0.0)` (`include/hven/detail/qp/qp_options_fields.h:57`),
   `qp.optimality_tol` `r_gt(0.0)` (`:64`). The tolerance-zero algorithm is a mathematical
   idealization, not a configuration the solver accepts.
8. **Stale text.** §2.12's heading and status (it said "statement draft, not proved, not
   approved"; its D3/D4 signatures are now shown as corrected, pointing here); §3.10's heading;
   `SqpDriverP5.lean`'s status ("IN PROGRESS" → "PROVED 2026-12-18; UNREVIEWED"). `HvenCritRun`'s
   parameter `κr` was read by no field (the resume shape `r_coh'` replaced §3.2's reduction-arm
   `r_coh`); it is REMOVED. Statement changes: `HvenCritRun (P) (η κr : ℝ) (D)` →
   `HvenCritRun (P) (η : ℝ) (D)`; `HvenCritRun.tail` and `HvenCritRun.tail_seq` lose the implicit
   `κr` (`R : HvenCritRun P η κr D` → `R : HvenCritRun P η D`); `extract_hvenCritRun`'s
   conclusion `∃ R : HvenCritRun P cfg.K.σA cfg.rrr T.toCrit` → `∃ R : HvenCritRun P cfg.K.σA
   T.toCrit`.

**Statement changes, complete list** (all P5; no merged, P3 or P4 statement changes; names
kept): `HonestRL`; `plain_commit_step_floor_core`; `plain_commit_step_floor`;
`sr2_zero_dichotomy`; `HvenCritRun`; `HvenCritRun.tail`; `HvenCritRun.tail_seq`;
`extract_hvenCritRun` (items 4, 5, 8 above). **New, appended:** `vals_realize`
(`SqpDriverP5Count`), `optS_x_eq`, `plain_commit_move`, `lifted_run_facts`,
`zero_dichotomy_not_converge`, `regime5_plain_recur`, `regime5_not_converge` (`SqpDriverP5Zero`).

**Audit.** `globalization-axioms.txt`: 1414 → 1421 entries (the seven new theorems appended); the
earlier file is a byte-identical prefix; every entry depends on a subset of
`[propext, Classical.choice, Quot.sound]`. `axioms.txt` and `qp-kernel-axioms.txt` are
byte-identical. No `sorry`, `native_decide`, `sorryAx` or new axiom.

**The 1-D witness BUILT (added and REVIEWED 2026-12-18 by check).** `GlobalizationProofs/SqpDriverZeroTolWitness.lean`
(registered in `GlobalizationProofs.lean`). The run of §3.12 (`f = x`, `c = x + x²`, `x₀ = ¼`,
`Δ = 1`, tolerances 0; P4 witness 5 in §2.11). Iterates, multipliers and `pred` by invariants
(`zX_bd`, `zX_succ_le`, `zLam_bd`, `zLam_mem`, `zPred_bd`), not closed forms. Applied:
- P4: `sr2_unbounded`, `sr2_h_tendsto` (`p4_zero_tol`); they are now COMPLETE (§2.11). The
  docstrings of the two theorems and the `SqpDriverSr2` module header record it; no statement
  changed. This closes the merge-time item above.
- P5'a: `extract_prefix` on the first `N ≥ 1` majors at the fixed budget `maxIter = N`, `K₀ = 1`
  (`hKN`: `1 ≤ N`), with QP-15 (`z_qp15`, the step is sized and finite) and `Regime5`
  (`z_reg5`) (`p5_zero_tol_prefix`). Non-vacuity (`p5_zero_tol_nonvacuous`, `N ≥ 2`): the
  extraction reaches the last state (`ι M = N`), `M ≥ 1`, every extracted step f-type.
  `TrialConformN` with the explicit map `zT` and `ι j = j + 1` (`z_trialConform`): at the one
  tried radius `Δ = 1` its trial and `pred` are the QP's own answers. `zT` is constant in the
  radius, which is NOT the QP map at a radius `< |p_k|`; `TrialConformN` does not read it there.
- P5'b: `regime5_fStretch_count` and `regime5_combined_count` instantiate on the same prefix
  (`p5b_zero_tol`); their per-stretch counts are vacuous.
- **Label:** criticality measure identically zero here (`n = m = 1`, `c′ ≠ 0`); every P5
  criticality conclusion holds on this run vacuously. The witness is non-vacuity for the
  extraction only.
- **Unexercised:** the h-type arm (`h_coh`); a rejected rung (`JudgedFin` and `p5_reject` only
  vacuously, the ladder only with `m = 0`); a resume, a stay, an undo; the restoration cap; the
  radius floor and growth; the criticality content. The two-variable run of §3.12 was NOT
  BUILT at that point; it is built below. Added 2026-12-18 (rider of the two-variable witness
  review): inequality rows and bounds (`mi = 0`, no box); the equality basis ON, and the Z0
  hand-off (the basis is recorded off: below, "Riders of the two-variable witness review",
  item 1); the watchdog; scaling.
- **Audit:** `globalization-axioms.txt` 1414 → 1470 entries (56 appended: every theorem of the
  new module); the earlier file is a byte-identical prefix; every new entry depends on
  `[propext, Classical.choice, Quot.sound]`. `axioms.txt` and `qp-kernel-axioms.txt` are
  byte-identical.

**The two-variable witness BUILT (added 2026-12-18; REVIEWED 2026-12-18, with the riders below).**
`GlobalizationProofs/SqpDriverP5Witness2D.lean` (the run, the trial map, the rows) and
`GlobalizationProofs/SqpDriverP5Witness2DApply.lean` (the applications), both registered in
`GlobalizationProofs.lean`. No statement changed. The problem of §3.12: `f = x + y²/2 + y⁴/4`, ONE
row `c = x + x²`, start `(1/4, 1)`, `Δ = 1`; a new signature `d2Sig` (`n = 2`, `me = 1`, `mi = 0`).
The `x`-iteration, the multipliers and `pred_x` are the 1-D witness's (`zX`, `zLam`, `zPred`); the
`y`-step is Newton's, `y_{k+1} = 2y³/(1 + 3y²)`: `(1/4, 1) → (1/24, 1/2) → (1/624, 1/7) →
(1/390624, 1/182) → …`. The run is parametric in the three tolerances (`d2B ft ot qt`, `cmCfg`
otherwise); its invariant holds up to every `N` before which the zero-step test does not fire.
- **Honesty of the readings.** Each QP answer is the QP's own in exact arithmetic (ARGUED, not
  proved: rider 5 below): the Hessian is
  the exact Lagrangian Hessian at the state's multiplier, `diag(2λ_k, 1 + 3y_k²)`; the row fixes
  `p_x`; the `y`-part's minimizer over `|p_y| ≤ Δ` is `max(-g/H, -Δ)`. At the tried radius `Δ = 1`
  the step is strictly inside (`d2_step_inside`), so `regionLimited = false`, `converged = false`
  (`h_k > 0`, and at the shipped tolerances `h_k > feasTol` on the states used), `pred` from the
  QP model at the state's multiplier. Every accept is f-type (switching holds at every radius,
  `d2_switch_all`); the radius stays `1`; no reject, no restore.
- **The trial map** `d2T o`: the QP's own answer at every radius where the QP is feasible
  (`|p_x| ≤ Δ`); below that the QP is infeasible and the value is not a QP answer, and no row reads
  it (every row is gated by `μc·h ≤ Δ`, `μc = 1`, and `|p_x| ≤ h`). Criticality `χ = y + y³`.
- **The rows, re-derived** (at every state, no tail index): L3 with `c₁ = ½`, `κH = 4`, `μc = 1`,
  `ν = 1` (band and above-`ν`); L7f with `n = 1`, `M = 9/4` (`ared - pred = λp_x² - q³(y + q/4) ≥
  -(5/4)Δ²`, slack against `9/4`); L7h with `m = 8/9` (`½nmM = 1`; `h(trial) = p_x² ≤ Δ²`). The
  values of §3.12 are confirmed.
- **Each stretch is one major** (`d2_iota_succ`): the P5 theorems export the erased indices only
  existentially; on this run a conforming map forces `ι (j + 1) = ι j + 1` (one radius, pairwise
  distinct iterates).
- **(A) shipped tolerances** (`feasTol = optTol = 1e-6`, `qpFeasTol = 1e-9`; the radius bounds
  are `cmCfg`'s), the prefix of majors `0..3` (`N = 4`, `K₀ = 1`): the zero-step test does not fire
  (`|p_y| ≥ 1/728`), the convergence test does not pass (`h_k > 2.5·10⁻⁶`; at state `4`,
  `h < 10⁻¹¹`, the prefix ends), `χ ≥ ε = 1/200`. Applied with every hypothesis met (`hU` with
  `U = 1`, `hmem`, the L-rows, `JudgedFin` vacuous, `h15`, `hKN`): `extract_prefix`
  (`d2Sh_extract`, `M = 3`, `ι j = 1 + j`); `sq1_combined_count` and `sq1_combined_bound` on
  `[0, 3)` (`p5_w2_shipped_combined`); `sq1_fStretch_count` on `[2, 3)` (`p5_w2_shipped_fStretch`;
  the gate `hsmall` holds only at erased point `2`, `d2Sh_gate`); the driver forms
  `regime5_combined_count` (`p5_w2_regime5_combined`) and `regime5_fStretch_count`
  (`p5_w2_regime5_fStretch`, stretches with `2 ≤ a`).
- **Observed (no statement changed at the time; CLOSED by the correction of 2026-12-18 below):**
  `regime5_fStretch_count` and `regime5_combined_count` do not export `extract_prefix`'s coverage
  `proj (seq (ι M)) = proj (seq N)`. Their `M` is therefore bounded only from above (`M ≤ 3`
  here), and the driver-form bound alone could be about an empty range; the content on this
  prefix is shown through `extract_prefix` and the analysis layer (`M = 3`).
- **(B) tolerance zero**, the infinite budget-lifted run, converging to the KKT point `(0, 0)` with
  `λ → -1` (`d2Z_honest`): `extract_hvenCritRun` (`K₀ = 0`), `HvenCritRun.tail`,
  `HvenCritRun.tail_seq`, `sq1_trichotomy_tail` (`p5_w2_zero_tol`). `TrialConform` holds for the
  QP's own map `d2T (ι 0)`; every extracted step is f-type (`d2Z_kind`), so the trichotomy's first
  arm is false and its conclusion is the f-arm. The ε-packages are given at `K = 0`, where the
  premise `ε ≤ χ` holds for every `0 < ε ≤ χ_k` (`χ_k > 0` at every point). Content: `h → 0`, and
  for every `ε > 0` f-type steps with `χ < ε` recur, with `χ → 0`.
- **The rejected-first-trial check (done first).** Not available cheaply: on the planned start the
  first trial is accepted at every initial radius down to `|p_x| = 5/24`; on another start Armijo
  cannot fail at major `0` (multiplier `0`, so `ared ≥ pred`), a `decrease` reject needs
  `h(trial) > 99`, and a ceiling reject needs `p_x² > max(100, 1.25·h₀)`, only near the singular
  point `x = -1/2` of the row, where the shrunk rung's QP is infeasible (the elastic route). Also,
  major `0` lies outside every extraction (`1 ≤ K₀`), so a rejected first trial would not be an
  extracted rung. The rejected-rung witness stays a LATER item, on a different problem.
- **Unexercised:** a rejected rung (`JudgedFin`, `p5_reject` only vacuously; the ladder only with
  `m = 0`); the h-type arm on a convergent tail (`h_coh` never used); a resume (the restoration
  cap only with zero resumes), a stay, an undo; the radius floor and growth; the warm keys, B2,
  SOC, slack reset, failure steps, the elastic ladder; at the shipped tolerances, any major past
  `3`. Added 2026-12-18 (rider 4 below): inequality rows and bounds (`mi = 0`, no box, so
  complementarity and the dual sign are never non-trivial); the equality basis ON, and the Z0
  hand-off; the watchdog; scaling.
- **Audit:** `globalization-axioms.txt` 1477 → 1587 entries (110 appended: every theorem of the
  two modules); the earlier file is a byte-identical prefix; every new entry depends on
  `[propext, Classical.choice, Quot.sound]`. `axioms.txt` and `qp-kernel-axioms.txt` are
  byte-identical.

**Correction of 2026-12-18 (REVIEWED 2026-12-18): the driver counts export that the erased range
reaches `N`.** Two strengthenings, names kept; the two-variable witness exposed the gap (the bullet
"Observed" above). In both statements the conclusion gains `extract_prefix`'s
`proj (seq (ι M)) = proj (seq N)`, placed after the monotonicity; the proofs pass that conjunct
through.
1. `regime5_fStretch_count`. Old: `∃ M ι, ι 0 = K₀ ∧ ι M ≤ N ∧ (∀ j < M, ι j < ι (j + 1)) ∧
   (∃ T, TrialConformN cfg seq leaf ans ι M T) ∧ ∀ T, …`. New: `∃ M ι, ι 0 = K₀ ∧ ι M ≤ N ∧
   (∀ j < M, ι j < ι (j + 1)) ∧ proj (seq (ι M)) = proj (seq N) ∧ (∃ T, …) ∧ ∀ T, …` (the rest
   unchanged).
2. `regime5_combined_count`. Old: `∃ M ι, ι 0 = K₀ ∧ ι M ≤ N ∧ (∀ j < M, ι j < ι (j + 1)) ∧
   (∃ T, …) ∧ (resumes ≤ maxEntries) ∧ ∀ T, …`. New: the same with
   `proj (seq (ι M)) = proj (seq N)` after the monotonicity.

Reason: without the relation `M` is bounded only from above (`ι M ≤ N`), the statements do not
exclude `M = 0`, and a bound read from the statement alone could be about an empty range of
commits. With it the erased points `K₀ = ι 0 < … < ι M ≤ N` reach `N`. (Corrected 2026-12-18,
rider 3 of the witness review: this paragraph first also said that the majors of `[ι M, N)` move
neither the point nor the width and that the `M` erased steps are the run's commits and resumes in
`[K₀, N)`. Neither was exported by this correction: only the endpoint equation was; the rest was
a property of `extract_prefix`'s construction. Both are exported since the second correction
below.)

**Single-stretch versus combined (recorded in both docstrings).** On the witness's shipped-
tolerance prefix (the three f-type commits of majors `1..3`, erased points `0..2`, `χ ≥ 1/200`),
the single-stretch count applies only on `[2, 3)`: its gate `hsmall` fails earlier, at erased
points `0` and `1` (`h ≈ 0.043` and `0.0016` against `1/2000`, `d2Sh_gate`). The combined count
covers `[0, 3)` with no gate. This is the practical argument for the combined form: the gate asks
`h` to be small against the acceptance ceiling at every point of the stretch, which the early
majors of a run need not meet.

**The witnesses apply the strengthened forms.**
- Two-variable witness (`SqpDriverP5Witness2DApply`): `d2Sh_iota_reach` (from the exported
  relation and pairwise distinct `y`-iterates, `M = 3`); `p5_w2_regime5_combined_reach` (the
  driver combined count with `M = 3` read from its statement, so `[0, 3)` is covered: three
  commits `≤ N(ε)`); `p5_w2_regime5_fStretch_reach` (the driver single-stretch count with `M = 3`,
  non-vacuous on `[2, 3)`). `p5_w2_regime5_combined` and `p5_w2_regime5_fStretch` keep their
  statements (`M ≤ 3`) and are now proved as weakenings of the two `_reach` forms; their caveat is
  closed.
- 1-D witness (`SqpDriverZeroTolWitness`): `p5b_zero_tol` keeps its statement (the proof discards
  the new conjunct); `p5b_zero_tol_reach` (`N ≥ 2`) reads `ι M = N` and `1 ≤ M` from both driver
  statements alone. The per-stretch counts stay vacuous there (`χ ≡ 0`).

**Statement changes, complete list:** `regime5_fStretch_count`, `regime5_combined_count` (both
strengthenings). **New, appended:** `p5b_zero_tol_reach`, `d2Sh_iota_reach`,
`p5_w2_regime5_combined_reach`, `p5_w2_regime5_fStretch_reach`.

**Audit:** `globalization-axioms.txt` 1587 → 1591 entries (the four new theorems appended); the
earlier file is a byte-identical prefix; every entry depends on a subset of
`[propext, Classical.choice, Quot.sound]`. `axioms.txt` and `qp-kernel-axioms.txt` are
byte-identical. No `sorry`, `native_decide`, `sorryAx` or new axiom.

#### Riders of the two-variable witness review (2026-12-18; riders text REVIEWED 2026-12-18; the second correction below REVIEWED 2026-12-18 by check)

The independent review of the two-variable witness at `d10467ea2` signed off with no blocking
finding. It re-derived every recorded answer with exact fractions. Its riders, applied in
one commit:

1. **The equality basis is recorded OFF.** Both witnesses record `eqb = false` with `on = id`, and
   every answer has `eqbB = false`, `eqbRung = none`, `eqbOn = false`, `eqbZ = false`. At the
   release the default is ON. Anchors verified at `907091f84`: `equality_basis = true`
   (`include/hven/sqp/sqp_options.h:398`); `st.eqb.on = opts_.advanced.equality_basis &&
   seam.me() > 0` (S:6302). So all four `EqbConform` clauses hold vacuously on the witnesses:
   `rebuild` and `rung` through the recorded `false`/`none`, `view` and `handOff` through the zero
   step not firing (and `eqbOn = false`). The effect on these runs is nil: each has one row, which
   is independent (`c' ≠ 0` on the run), so the basis drops nothing (a split that drops nothing
   leaves every QP byte-identical to off, `sqp_options.h:394`). Disclosed in the headers of
   `SqpDriverP5Witness2D`, `SqpDriverP5Witness2DApply` and `SqpDriverZeroTolWitness`, and in their
   unexercised lists.
2. **The configuration differs from shipped in more than the radius.** Anchors verified at
   `907091f84`: `second_order_correction = true` (`sqp_options.h:133`), `qp_failure_step = true`
   (`:387`); `cmCfg` has `soc = false`, `qpFailureStep = false`, and the prefix runs at
   `maxIter = 4` (shipped then at `max_iterations = 100`, `include/hven/solver/common_options.h:97`;
   the default is 1000 now). Also
   different, found when checking: `maxFail = 5` (`max_consecutive_qp_failures = 3`, `:354`),
   `maxEsc = 1` (`max_restoration_escapes = 3`, `:566`), `rrr = 1/2`
   (`restoration_resume_reduction = 0.1`, `:452`), `elasticSeed = false`
   (`restoration_elastic_seed = true`, `:588`), `warmFullStep = false` (`warm_full_step = true`,
   `:183`), and `machEps = 1e-6` (the noise floor's double epsilon). Each is inert on the run, with
   the reason, in `SqpDriverP5Witness2DApply`'s header: SOC needs a rejected trial (none); the
   failure step needs a failed subproblem (every answer is optimal); major `k` is the same at every
   budget `M > k` (`d2_major`); the restoration fields need a restoration or a failed QP (none); the
   warm full step cannot affect a cold solve; `machEps` is read only by the floor exit, which needs
   `within = true` (false at every state). The radius floor `Δmin = 1/100` (shipped `1e-10`) is inert
   on the run but enters the bounds' constants (`Δfl = Δmin`).
3. **"What `M` counts".** The docstrings of `regime5_fStretch_count` and `regime5_combined_count`,
   and this note's Reason paragraph of the first correction, claimed more than was exported: only
   the endpoint equation `proj (seq (ι M)) = proj (seq N)` was. Path taken: EXPORT (the second
   correction, below). The Reason paragraph is corrected in place (dated).
4. **Unexercised lists**, both witnesses: inequality rows and bounds (`mi = 0`, no box, so
   complementarity and the dual sign are never non-trivial); the equality basis ON, and the Z0
   hand-off; the watchdog; scaling.
5. **The QP answers are ARGUED.** The Lean proves the pieces, but the oracle relation `d2O.qp` is
   the weakest one the contract rows allow and the multiplier `zLam` is a definition, not a proved
   KKT row. An independent check with exact fractions confirmed them: at each major the step
   is the unique KKT point of the QP, with the Hessian at the state's multiplier as the code builds
   it, and the KKT residuals are exactly `0` at `k = 0..4`. Said in both 2-D headers.
6. **§3.13's heading** now reads "REVIEWED 2026-12-18, except the dated additions marked
   otherwise".
7. **§3.12's last bullet** no longer says "genuine content": the f-arm follows from `χ → 0`, which
   the witness proves directly; what the witness adds is that the premise `ε ≤ χ_k` is satisfiable
   and that the first arm is refuted. The same sentence is in `SqpDriverP5Witness2DApply`, (B).
8. **The review's numbers**, re-computed from the definitions (`nEps`, `hGate`, `fDecC`, `fDec`) at
   `ε = 1/200`, `U = 1`, `L = 0`, `τ_a = 100`, `c₁ = ½`, `κH = 4`, `μc = ν = 1`, `n = 1`, `m = 8/9`,
   `M = 9/4`, `γ = ½`, `cmK`: the combined bound is about `9.8·10¹³` commits at `Δmin = 1/100`
   (`H̄ = 2436`, `fDecC ≈ 2.5·10⁻¹¹`) and about `5.5·10²⁷` at the shipped `1e-10`, against 3 actual
   commits; the f-stretch decrease constant is `1.25·10⁻¹⁰`, against an actual decrease of about
   `1.77·10⁻⁵`. Recorded in `SqpDriverP5Witness2DApply`'s header and in §3.12;
   `regime5_combined_count`'s docstring gains one sentence: a worst-case termination guarantee,
   not a rate estimate.

**Status tags.** `SqpDriverP5Witness2D` and `SqpDriverP5Witness2DApply`, every theorem in them,
and the first correction of 2026-12-18 (`d10467ea2`: the strengthened `regime5_fStretch_count`
and `regime5_combined_count`, with `p5b_zero_tol_reach`) are REVIEWED 2026-12-18. The stale
status line of `SqpDriverP5Witness2DApply` (it listed the applied P5 theorems as UNREVIEWED; they
are REVIEWED 2026-12-18, above) is corrected.

**Second correction of 2026-12-18 (REVIEWED 2026-12-18 by check; rider of the 2026-12-18 witness review): the
driver counts and the extraction export what the erased points are.** Three strengthenings,
names kept. `extract_prefix` did not export it either (it was proved inside its proof, from
`stretch_split` and `p5_stay`), so it is strengthened the same way. The new conjunct, placed after
`proj (seq (ι M)) = proj (seq N)` in all three:

```lean
((∀ j < M, (endLeaf leaf ι j).commits = true ∨ (endLeaf leaf ι j).resumes = true) ∧
  (∀ j < M, ∀ k, ι j ≤ k → k + 1 < ι (j + 1) → (leaf k).commits = false ∧
    (leaf k).resumes = false ∧ proj (seq (k + 1)) = proj (seq k)) ∧
  (∀ k, ι M ≤ k → k < N → (leaf k).commits = false ∧ (leaf k).resumes = false ∧
    proj (seq (k + 1)) = proj (seq k)))
```

1. `extract_prefix`. Old: `∃ M ι, ι 0 = K₀ ∧ ι M ≤ N ∧ (∀ j < M, ι j < ι (j + 1)) ∧
   proj (seq (ι M)) = proj (seq N) ∧ (∃ T, TrialConformN cfg seq leaf ans ι M T) ∧ ∀ T, …`. New:
   the same with the conjunct above after `proj (seq (ι M)) = proj (seq N)`.
2. `regime5_fStretch_count`. Old: the new form of the first correction,
   `∃ M ι, ι 0 = K₀ ∧ ι M ≤ N ∧ (∀ j < M, ι j < ι (j + 1)) ∧ proj (seq (ι M)) = proj (seq N) ∧
   (∃ T, …) ∧ ∀ T, …`. New: the same with the conjunct above after the endpoint equation.
3. `regime5_combined_count`. Old: `∃ M ι, ι 0 = K₀ ∧ ι M ≤ N ∧ (∀ j < M, ι j < ι (j + 1)) ∧
   proj (seq (ι M)) = proj (seq N) ∧ (∃ T, …) ∧ (resumes ≤ maxEntries) ∧ ∀ T, …`. New: the same
   with the conjunct above after the endpoint equation.

Reason: the endpoint equation alone does not say what the `M` erased steps are. With the
conjunct, the last major of each stretch commits or resumes and every other major of `[K₀, N)`
(the non-final majors of each stretch and the majors of `[ι M, N)`) is a stay that moves neither
the point nor the width; so the majors of `[K₀, N)` that commit or resume are exactly the `M`
stretch ends, and the bounds read as bounds on the run's commits. The proofs pass the conjunct
through (`extract_prefix` assembles it from `stretch_split`'s `hend`, `hmid`, `htail` and
`p5_stay`). The statement in §3.10 is shown before the corrections; the corrections in this
section apply to it.

**The witnesses still apply.** No witness statement changes. The proofs that destructure the
three conclusions skip the new conjunct: `d2Sh_extract`, `p5_w2_regime5_combined_reach`,
`p5_w2_regime5_fStretch_reach` (`SqpDriverP5Witness2DApply`); `p5_zero_tol_prefix` (its statement
restates `extract_prefix`'s old conclusion; the proof now drops the conjunct), `p5b_zero_tol`,
`p5b_zero_tol_reach` (`SqpDriverZeroTolWitness`).

**Statement changes, complete list:** `extract_prefix`, `regime5_fStretch_count`,
`regime5_combined_count` (strengthenings). No new theorem.

**Audit:** `globalization-axioms.txt` 1591 entries, unchanged (no theorem added; the regenerated
file is byte-identical); every entry depends on a subset of `[propext, Classical.choice,
Quot.sound]`. `axioms.txt` and `qp-kernel-axioms.txt` are byte-identical. No `sorry`,
`native_decide`, `sorryAx` or new axiom.

#### Final review of the P3-P5 package (2026-12-18; REVIEWED 2026-12-18)

An independent review of the contract-sheet package at `1e459e4dc` signed off with no blocking
finding and 23 riders. The riders are applied as text only: no Lean statement or definition
changed (comments and docstrings only), and the three audit files are byte-identical after the
build.

**Confirmed independently by the review.**
- The sheet totals 133 rows, 120 assertable, 13 not assertable (`contracts/README.md`).
- RS-20 is [R], including that the regularized restart (S:8172) and the escape restarts
  (S:8439) also pass `bridge.infinite_bound()`, as the first phase does (S:7586, 7593).
- The `finish(` census of RS-21 is complete.
- All 39 anchors of QP-3 were opened at `907091f84`.
- Every commit reaches S:12381 (the P4-EV-8 ASSERT site).
- The QP-15 guard (`demote_unusable_optimal_answer`, S:10893; the rungs S:2200, 2202, 2218; the
  SOC answer S:11738) covers every route.
- The re-pin delta claim of §0 holds, checked over the full diff `ef0cc6796..907091f84` of the SQP,
  QP, model and core code.
- All eight riders of the two-variable witness review are applied, including the two
  refinements.

**NOT COVERED by the review** (recorded here; nothing below is claimed as reviewed):
- that every walk `kOptimal` path passes the full certificate beyond walk_engine.cpp:2663 and the
  polish gate;
- the `kIpqp` arm past `ipqp_refine_refused` (S:6940 onward);
- the recomputation of the `5.5·10²⁷` bound (rider 8 of the two-variable witness review);
- hand-off clause (iii) of P3-SUB on the sub-driver's own pushes.

**Riders applied** (anchors at `907091f84`; each re-read before use).
1. `Regime5`: P5-RG5-CENSUS fixes `K₀` after the fact, so it cannot upgrade `Regime5` to
   [empirical] (`contracts/README.md`, the named hypotheses).
2. The README list of named hypotheses gains `StepScale`, `EngineExactBox`, `SubRefines`
   (P3-SUB) and the L-rows (P5-LROWS).
3. `box.md`, NOT promised: a warm point is not projected at S:6091 (`x = warm_ingest ? warm.x :
   x0`), after the `x0`-only projection S:4444-4470; S:4122 was the column-scaling rule. The same
   anchor is corrected in §1.7 and in `box_init`'s docstring.
4. BX-1's ASSERT @ S:10412 reads at FP-6's `16·ε·max(1, |bound|, ‖x‖∞)` (sheet and worklist).
5. RS-19's replay asserts at `runTol = max(boxTol, εQP · S)`, the tolerance the row and
   `box_reach_depth1` read (sheet and worklist).
6. RS-21's TRACE gains S:12412: the `kFinishManual` return when `best_applies` fails (no snapshot,
   or `stop_phase_on_qp_failure_` with a curvature switch, S:12230-12236) bypasses `finish`.
7. RS-21: on the sub-driver (`return_best = kOnAnyNonOptimal`) the non-finite exit usually returns
   `st.mb.x` through `finish_best` (S:12405-12406); still inside `Returned`.
8. RS-21's `out.x` census gains S:4279 (`map_column_scaled_answer`, via S:4640) and S:13540; both
   are inert on the sub-driver (`column_scaling = kOff`, S:7604).
9. RS-17: the default strategy is [R], `make_strategy ? make_strategy() :
   std::make_unique<FunnelStrategy>()` (S:4475-4477).
10. QP-3: the walk's own refusal is at walk_engine.cpp:2641-2661 (the outcome `kRefuse`, :4918);
    :454-458 is inside `QpEngine::refine_on_face` (from :231). Corrected in `qp-subproblem.md`,
    §1.12 (two places) and the `SqpDriverBox` docstring.
11. QP-3: the Fischer-Burmeister test is at ssn_engine.cpp:251 (`:250` is `bool verifying =
    false;`). Corrected in the sheet, §1.12 and the `QP_3` docstring.
12. The QP-3 ASSERT @ S:10908 is route-aware: `max(εQP, fb_tol)` on the SSN tier's own answer,
    the route the QP-3 TRACE records.
13. `advanced.elastic_rung_engine` is SCOPED OUT except `kWalk`, the default
    (`sqp_options.h:240`). The scope text, in the `SqpDriverBox` module header, the elastic-ladder
    sheet, the README scope and §1: EL-5's [R] engine reading is the walk's terminal certificate;
    under the experimental `kTier`, `solve_elastic_rung_on_tier` (S:1993-2037) solves each rung on
    the interior-point kernel and marks it `kOptimal` by `ipqp_exit_is_a_usable_step`
    (S:2018-2020), with no box certificate, so EL-5 is not claimed there and no P3-P5 statement
    covers a parent run under `kTier`; the option is read only by `elastic_rung_tier`
    (S:12798-12808), for both ladder call sites; the restoration sub-driver forces `kWalk`
    (S:7651). A NOT-covered line for `kTier` is in §1.7 and in the elastic-ladder sheet.
14. SO-3: the checker reads `resto_base`'s DECLARED box (`check.model = &resto_base`, S:8279),
    which lies inside the effective box, so the conclusion holds; the ASSERT @ S:8333 gains the
    antecedent that the base point `x_r` is in the ε-box.
15. `LINUX-WORKLIST.md`'s status line: re-pinned to `907091f84`, items reviewed per phase, dated.
16. P5-LROWS: the judged context is S:11562-11569 and the judge call S:11618 at the pin
    (S:11411-11418 was the `ef0cc6796` line). The same anchor is corrected in the docstrings of
    `JudgedFin` (`SqpDriverP5`) and `pipe_ctx_old` (`SqpDriverSr2`).
17. RS-22's ASSERT moves to right after S:8516, which every path reading `h_r` passes (sheet and
    worklist).
18. QP-15's history reads forward: at `ef0cc6796` an open defect; enforced by code since
    `69dd2182c` (`contracts/README.md` correction 30, `GlobalizationProofs/README.md` P2 sign-off,
    §0.4).
19. `SqpDriverZeroTolWitness`: the step is the QP's own (proved: the feasible set is one point);
    the multiplier `zLam` is a definition, not a proved KKT row, as in the two-variable header.
20. Stale status wording: `restoration-subsolve.md` (corrections 31-33 reviewed 2026-12-16; the
    scope; RS-3, RS-8, RS-18, the NOT-promised list), `second-order-probe.md` scope,
    `qp-subproblem.md` QP-7, `equality-basis.md` EQ-3 (and the EQ-9 tags of corrections 27 and 34,
    reviewed 2026-12-16), `floating-point.md` FP-6, and the README legend. RS-18 now says that P3b
    ASSUMES the sub-solve returns and does not prove its termination. The meaning of a sheet
    header's "UNREVIEWED (P0)" is stated once, in the README legend: approved to build on, not
    independently reviewed.
21. Neutral wording for the review groups: each such tag now reads "REVIEWED 2026-12-18".
22. Checkout-location wording in `QpKernelProofs/ExactAcc.lean` and
    `notes/filter-criticality-statements.md` is replaced by the commit sha alone.
23. An internal planning label for a decision is replaced by "the 0.2.0 decision" (the work it
    labelled closed at tag `v0.2.0`, `ef0cc6796`, by git history), in
    `GlobalizationProofs/README.md`, `IpmL1Condensation.lean` (comment) and
    `notes/globalization-menu.md`, where a planning-stage word is also made neutral ("second
    stage").

**Tags.** REVIEWED 2026-12-18: the contract-sheet rows RS-19..RS-22 and EV-4/EV-8 opened; QP-3,
EL-5, SOC-6, SO-3 and RS-17 as restated; `box.md`; the P3, P4 and P5 items of
`LINUX-WORKLIST.md`; the README scope paragraphs and the [empirical] definition; §0; the riders
text of the two-variable witness review; the `GlobalizationProofs/README.md` P3-P5 entry. Brought
in line with the P2 sign-off of 2026-12-16 (which already covered them): the P2 status tags of
`notes/sqp-driver-p1p2-statements.md` and the tags of corrections 27 and 31-34 in
`restoration-subsolve.md` and `equality-basis.md`, now "reviewed 2026-12-16". Left as they are:
the "UNREVIEWED (P0)" sheet headers (meaning stated in the README legend) and the P1 sheet
revisions that the README status line lists as going into the P2 review, whose review is not
recorded.

**Audit.** `globalization-axioms.txt`, `axioms.txt` and `qp-kernel-axioms.txt` are byte-identical
after the build; every modified `.lean` file is identical to its parent once comments and
docstrings are removed.

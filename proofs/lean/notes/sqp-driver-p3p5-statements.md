# SQP driver model: P3-P5 statements (statements-first)

Status: **STATEMENTS ONLY, UNREVIEWED; code pin 69dd2182c.** Drafted 2026-12-17.

- The merged P1/P2 model (`GlobalizationProofs/SqpDriver*.lean`, notes
  `sqp-driver-p1p2-statements.md`) is pinned at `ef0cc6796` (tag `v0.2.0`). This note does not
  edit it, and it does not edit any contract sheet. §0 lists what a re-pin of that model to
  `69dd2182c` must change. §1 states P3 against `69dd2182c`.
- Every P3 signature below was type-checked against the merged modules with `sorry` bodies, in a
  scratch file outside the repository (never committed). Nothing here is proved.
- Abbreviations as in `contracts/README.md`: S = `src/sqp/sqp_solver.cpp`, SI =
  `include/hven/detail/sqp/sqp_solver_impl.h`, FH/FC = `funnel.h`/`funnel.cpp`, TRH =
  `trust_region.h`, RH = `restoration.h`, SER = `src/sqp/globalization/soc_elastic_restoration.cpp`,
  SO2C = `src/sqp/globalization/second_order_certificate.cpp`, AES =
  `src/sqp/assembly_eval_seam.cpp`, QIA/QIAC = `qp_inexact_acceptance.h`/`.cpp`. Unless a line
  says "old", every anchor is at `69dd2182c`; an `ef0cc6796` anchor is written `S@old:N`.
- Design reference: the approved transition design (`sqp-driver-transition-design.md`, not in the
  repository), §3a, §5, §6. The 2026-12-14 review decision held P3-P5 for re-opening against the
  v0.2.1 driver, naming three paths: the failure-step commit, the restoration hand-back gates,
  and the radius handling. §0 says what actually changed on each.

## 0. Re-pin delta of the P1/P2 model, `ef0cc6796` → `69dd2182c`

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
  - `QpOut`, `ZeroStep`, `QP_14` and `accept_has_step` say QP-15 is an open defect; they should
    say it is enforced at `69dd2182c`.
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
`x` back to. This is design §3a's "snapshots strengthening".

The P3 conformance of a major's answers follows `EqbConform`/`MajorEqb` (`SqpDriverStay`). It
gives the RECORDED readings their meaning:

```lean
structure BoxConform (B : BoxSig σ) (cfg : Cfg) (s : DState σ) (a : Ans σ) : Prop where
  build : BuildBox B a.qctx (buildState (preludeState cfg s a) a).x                       -- BX-1
  inBoxTol : a.inBoxTol = true → ∀ v, a.qs.p = some v → InStep B a.qctx cfg.feasTol v       -- BX-2
  b2 : ∀ x ev, a.b2 = some (x, ev) → x = σ.clamp (preludeState cfg s a).x                   -- BX-4
  sr : ∀ v, (qsE a).p = some v → InBoxε B 0 ((dispS cfg s a).x + v) → InBoxε B 0 a.srX     -- BX-5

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
| **QP-3** (re-pin) | `QP_3 B O := ∀ i q v, O.qp i q → q.status = .optimal → q.p = some v → InStep B i.ctx 0 v` | construction S:1218-1233 (`qp.lower = normalize(l) - x`, S:1224-1229) and AES:837-838, 886-887; caller step limit only tightens (S:7101-7120: `max(lower, -lim)`, `min(upper, lim)`); stagnation projection S:10900-10907 → S:1377-1397; QIA:10 banner. The premise `p = some v` on `optimal` is now [R] (QP-15). | [R] construction; **[empirical]** engines (walk, SSN, IPQP and face refinements not read). ASSERT @ S:10908, exact on `optimal`; an ulp failure is FP-6 evidence. |
| **QP-4** (re-pin) | unchanged (window). **Not consumed by P3**: the box needs no window. Carried to P5. | S:1377-1397, 10903; SER:73-75 (unchanged) | [I]; TRACE @ S:10908 as in the sheet |
| **EL-5** (re-pin) | `EL_5 B O := ∀ i q r v, O.lad i q r → r.usable = true → r.proj.p = some v → InStep B i.ctx 0 v`. Stated on `proj`, the answer E3 routes on: `elastic_project` sets `proj.x = qs_e.x.head(n)` (SER:230), which is `p_elastic` on a usable (optimal) rung. | SER:63-76 (rung x-block bounds `max(lower, c-w)`, `min(upper, c+w)`), SER:221-262; S:11265-11268 | [R] build and projection; **[empirical]** engine. ASSERT @ S:11110 |
| **SOC-6** (re-pin) | `SOC_6 B O := ∀ i a v, O.soc i a → a.status = .optimal → a.p = some v → InStep B i.ctx 0 v`. `i.ctx` is the major's context: `qpIn (dispS …)` carries `dispS.qp = a.qctx`. | SER:25-28, SOCH:28-31 (box copied); the **reduced branch** also copies it (`build_reduced_soc_subproblem` calls `build_soc_subproblem`, S:4906-4916), so P3 needs no `¬eqb.reduces` hypothesis; re-solve S:11706-11739 with the guard at S:11738 | [R] build; **[empirical]** engine. ASSERT @ S:11816 |
| **SO-3** (re-pin, ε-form) | `SO_3 B ε Esc := ∀ x xe, Esc x xe → InBoxε B ε x → InBoxε B ε xe`. This is **stronger than the sheet**: it allows an `x` that is only ε-close. | SO2C:538-548 (`box_room`), 698-744, 751-753 (`t_box > 0` required), 769; driver S:8272-8444, escape restart S:8436-8441 | **[R] over ℝ**, by a coordinate check. With `0 < 4·t₁ ≤ t_box`, a coordinate with `d_j > 0` moves up but stays ≤ `up_j` (and ≥ `x_j ≥ lo_j - ε`); `d_j < 0` is symmetric; `d_j = 0` does not move. The clamp branch (SO2C:730) is exact. ASSERT @ S:8333 on the ε-box. |
| **QP-15** (new P3 form) | `QP_15 O := (∀ i q, O.qp i q → q.status = .optimal → q.p.isSome) ∧ (∀ i q r, O.lad i q r → r.usable = true → r.proj.p.isSome)` | §0.3 | **[R]**, enforced by code. ASSERT @ S:11558 |
| BX-1 | `BoxConform.build` | S:1224-1229, AES:837-838 (step box = box − x); S:7109-7116 (tightening). `a.qctx` is built at the post-build point: B2 rebuilds after its clamp (S:10325-10330), and every other move of `x` marks the subproblem stale (`buildState` docstring census). | [R]. ASSERT @ S:10412: `lower + x ≥ lb`, `upper + x ≤ ub` componentwise, exact over ℝ (FP-6) |
| BX-2 | `BoxConform.inBoxTol` (QP-5's recorded box conjunct, opened) | S:1327-1331, called with `common.feasibility_tol` (S:11378) | [R] transcription. UNIT exists (QP-5) |
| BX-3 | `ClampSpec B` | B2: `x.cwiseMax(seam.lower()).cwiseMin(seam.upper())` (S:10317); E2 candidate clamp (S:11154-11163); `lb ≤ ub` | [R]; exact in IEEE (`max`/`min` do not round) |
| BX-4 | `BoxConform.b2` | S:10314-10325 | [R] |
| BX-5 | `BoxConform.sr` (sub-driver only, experimental) | S:11883-11888 (`x_reset := x_trial`, then `reset_restoration_trial`); `reset_slacks` rewrites only the slack block to `max(0,·)/σ` with `σ ≥ 1` (SER:453-476); wrapper slack box `[0, +∞)` (SER:352-353) | [R] over ℝ; the slack block's `max(0,·)/σ ≥ 0` is exact in IEEE |
| RS-19 | `RS_19 B ε O := ∀ i o xr, O.sub i o → o.stopped = false → o.xr = some xr → InBoxε B ε i.x → (∀ c, i.cand = some c → InBoxε B ε c) → InBoxε B ε xr` | the resume (S:8566-8633) and the kept exit (S:8654-8902) both install `xr` | **discharged by P3b** (`rs19_of_subRefines`); stated as a row so that P3a stands alone |
| RS-20 | `Wrap` fields. `orig` is `original_x` = `y.head(nx)` (SER:430-432). The wrapper box is the model box on the x-block and `[0, +∞)` on the slacks (SER:352-355). The start's x-block is `clamp(x_entry)`, or `x_entry` when the rows are not finite at the clamp (SER:357-392), and its slacks are `max(0,·)/σ ≥ 0` (SER:401-408). The sub-driver may then clamp its start too (`project_start_point` is inherited, S:4444-4470). | SER:345-432; S:7582-7593, 8122 | [R] for the map, box and start. **[I]**: the parent's iterate and the wrapper's x-block share coordinates and effective box. The sub-solve reads its box under the parent bridge's threshold (S:7593); the column-scaling identity is not traced. |
| RS-21 | `Returned`: the point a sub-solve returns is the final state's `x`, a terminal state's `x`, or the best snapshot `st.mb.x`. The snapshot is taken from `st.x` after the watchdog (S:9949; the watchdog is S:9756-9880), so it is `(preludeState cfg s a).x` for some major. | `finish` S:13108 with its callers S:12208 (`finish_best`), 12277, 12578 | [R] for the three sites read. **[I]** that no other `finish` caller passes another point. |

### 1.3 P3a statements: ε-box invariance at every commit site

Read these with ε = `boxTol cfg`: the exact box when `qpFailureStep = false`, the `feasTol` box
otherwise. Every statement takes `QpBox B O := QP_3 B O ∧ EL_5 B O ∧ SOC_6 B O ∧ QP_15 O`.

```lean
theorem MajorBox.major (hq : QP_14 O) (h : MajorBox B cfg O c s r) : Major cfg O c s r
theorem inBoxε_mono (h : ε ≤ ε') (hx : InBoxε B ε x) : InBoxε B ε' x
theorem step_lands (hb : BuildBox B ctx x) (hv : InStep B ctx ε v) : InBoxε B ε (x + v)
theorem boxTol_nonneg (hε : 0 ≤ cfg.feasTol) : 0 ≤ boxTol cfg
theorem box_init (h0 : Init cfg s₀) (hx : InBoxε B ε s₀.x) : BoxInv B ε s₀
theorem build_inv (hε : 0 ≤ ε) (hcl : ClampSpec B) (hbc : BoxConform B cfg s a)
    (hs : BoxInv B ε s) : BoxInv B ε (buildState (preludeState cfg s a) a)

-- the commit sites
theorem accept_inBox (hq : QpBox B O)
    (hb : MajorBox B cfg O (.accept k .commit) s (.cont s')) : InBoxε B 0 s'.x
theorem failureStep_inBoxTol
    (hb : MajorBox B cfg O (.failureStep v .commit) s (.cont s')) : InBoxε B cfg.feasTol s'.x
theorem rollback_inBox (hε : 0 ≤ ε) (hcl : ClampSpec B) (hs : BoxInv B ε s)
    (hb : MajorBox B cfg O (.rollback site) s (.cont s')) : InBoxε B ε s'.x
theorem resume_inBox (hε : 0 ≤ ε) (hcl : ClampSpec B) (hq : QpBox B O) (hr : RS_19 B ε O)
    (hs : BoxInv B ε s) (hb : MajorBox B cfg O c s (.cont s')) (hres : c.resumes = true) :
    InBoxε B ε s'.x

-- the invariant
theorem box_step (hε : 0 ≤ ε) (hεt : boxTol cfg ≤ ε) (hcl : ClampSpec B) (hq : QpBox B O)
    (hr : RS_19 B ε O) (hs : BoxInv B ε s) (hb : MajorBox B cfg O c s (.cont s')) :
    BoxInv B ε s'
theorem box_term (hε : 0 ≤ ε) (hεt : boxTol cfg ≤ ε) (hcl : ClampSpec B) (hq : QpBox B O)
    (hr : RS_19 B ε O) (hs : BoxInv B ε s) (hb : MajorBox B cfg O c s (.term arm s')) :
    InBoxε B ε s'.x
theorem box_reach (hε : 0 ≤ ε) (hεt : boxTol cfg ≤ ε) (hcl : ClampSpec B) (hq : QpBox B O)
    (hr : RS_19 B ε O) (h0 : Init cfg s₀) (hx : InBoxε B ε s₀.x)
    (hreach : ReachBox B cfg O s₀ s) : BoxInv B ε s
theorem box_reach_boxTol (hft : 0 ≤ cfg.feasTol) (hcl : ClampSpec B) (hq : QpBox B O)
    (hr : RS_19 B (boxTol cfg) O) (h0 : Init cfg s₀) (hx : InBoxε B (boxTol cfg) s₀.x)
    (hreach : ReachBox B cfg O s₀ s) : BoxInv B (boxTol cfg) s
theorem box_run_prefix (hε : 0 ≤ ε) (hεt : boxTol cfg ≤ ε) (hcl : ClampSpec B)
    (hq : QpBox B O) (hr : RS_19 B ε O) (seq : ℕ → DState σ) (N : ℕ)
    (hstep : ∀ k < N, StepBox B cfg O (seq k) (seq (k + 1))) (h0 : BoxInv B ε (seq 0)) :
    ∀ k ≤ N, BoxInv B ε (seq k)

-- exactness: refuted at F1, and the measure identity in ε-form
theorem exact_box_refuted_at_F1 :
    ∃ (σ : Sig) (B : BoxSig σ) (cfg : Cfg) (O : Oracles σ) (v : Verdict) (s s' : DState σ),
      0 ≤ cfg.feasTol ∧ ClampSpec B ∧ QpBox B O ∧ RS_19 B 0 O ∧ BoxInv B 0 s ∧
      MajorBox B cfg O (.failureStep v .commit) s (.cont s') ∧ ¬ InBoxε B 0 s'.x
theorem boxViol1_le_of_inBox {l u x ε : ℝ} (hlu : l ≤ u) (hε : 0 ≤ ε)
    (h : l - ε ≤ x ∧ x ≤ u + ε) : boxViol1 l u x ≤ ε
theorem hFull_le_reach (hε : 0 ≤ ε) (hεt : boxTol cfg ≤ ε) (hcl : ClampSpec B)
    (hq : QpBox B O) (hr : RS_19 B ε O) (h0 : Init cfg s₀) (hx : InBoxε B ε s₀.x)
    (hreach : ReachBox B cfg O s₀ s) (l u : Fin σ.n → ℝ) (hl : ∀ j, B.lb j = (l j : EReal))
    (hu : ∀ j, B.ub j = (u j : EReal)) (h : ℝ) :
    h ≤ h + ∑ j, boxViol1 (l j) (u j) (s.x j) ∧
      h + ∑ j, boxViol1 (l j) (u j) (s.x j) ≤ h + σ.n * ε
```

The annotations:

| Statement | Tag | Why |
|---|---|---|
| `MajorBox.major`, `inBoxε_mono`, `step_lands`, `boxTol_nonneg`, `box_init`, `boxViol1_le_of_inBox` | [provable] | definitional, or EReal and ℝ arithmetic |
| `build_inv` | [provable] | The seed arms `fs` with `bx := x`, and the watchdog records `bx := x`, so the snapshots stay in the box. The revert moves to `w.bx`. B2 is a clamp (BX-3, BX-4). |
| `accept_inBox` | [provable], conditional on QpBox and BX-1/BX-5 | **No pre-state hypothesis.** A QP step lands in the exact box from any `x`, because the step box is `box − x` (BX-1). The routed answer is checked per site: A1/A2/A4/A5 read `a.qs` (QP-3) or E3's `proj` (EL-5); A3 reads `socA` (SOC-6); A6 rests on BX-5 and needs QP-15 for its base point. QP-15 is consumed **here only**. Without it, the model admits an optimal answer with `p = none` and an admitted slack reset whose base point has no box fact. |
| `failureStep_inBoxTol` | [provable], conditional on BX-1/BX-2 | `retryable` gives `inBoxTol`. No pre-state hypothesis. |
| `rollback_inBox`, `resume_inBox` | [provable], conditional | The snapshot comes from `BoxInv`. The resume uses RS-19; the requester's point is ε-in-box by `build_inv`; the candidate is exact (E2's clamp, BX-3; X2/X3's `xT = x + p` with an optimal `p`, QP-3/EL-5). |
| `box_step`, `box_term`, `box_reach`, `box_reach_boxTol`, `box_run_prefix` | [provable], conditional schema (PROCESS rule 3) | The case split is over the 26 constructors, through `runMajor_sound`. `box_term` covers the terminal states, including the kept restoration exit (RS-19) and the stopped C0 state. |
| `exact_box_refuted_at_F1` | [provable]; refutation class **RULE-LEVEL** (PROCESS rule 4) | The witness is a model run satisfying every P3 row in which the failure step commits `x + v` with `v` `feasTol/2` outside the step box. The gate S:1327-1331 admits it. Whether an engine returns such a step is **not** established: the design records it as finding 1, and a reproduction is pending. Not SHIPPED-BEHAVIOUR. |
| `hFull_le_reach` | [provable] | The SF-5 measure identity in ε-form. On the exact box (`qpFailureStep = false`) it is `h_eq_full_on_box`. |

**Merged theorems discharged.**

- `SqpBoxInvariance.box_run_invariant` (:56):
  - its `hstep` is discharged by taking `sites := StepBox B cfg O` (the model's continuing
    majors);
  - its `hpres` is discharged by `box_step`, with `inBox := BoxInv B ε`, reduced to the oracle
    rows QP-3/EL-5/SOC-6/QP-15 and RS-19;
  - its `h0` stays a hypothesis. It holds when `project_start_point` is on and the start is not a
    warm point (S:4444-4470, 4122).

  It is restated in **prefix form** (`box_run_prefix`). The `∀ k` form over an infinite
  continuing run is vacuous in this model (`isLeafRun_impossible`, notes §7 items 17 and 19), so
  it is not restated.
- The schema's code hypotheses:
  - **B1** (the QP box is hard): reduced to QP-3, EL-5 and SOC-6, plus BX-1. The engine halves
    are [empirical], with asserts.
  - **B2** ("the failed-QP offer route requires the trial in-box"): **refuted as an exact
    statement** (`exact_box_refuted_at_F1`), and true in `feasTol` form
    (`failureStep_inBoxTol`).
  - **B3**: EL-5.
  - **B4**: RS-19, then P3b.
  - **B5**: `hx`.
- `SqpBoxInvariance.h_eq_full_on_box` (:90) becomes usable along runs. It is exact under
  `qpFailureStep = false`, and gives `h ≤ hFull ≤ h + n·feasTol` otherwise (`hFull_le_reach`).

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
    (hcl : ClampSpec B) (hq : QpBox B O) (h0 : Init cfg s₀) (hx : InBoxε B ε s₀.x)
    (hreach : ReachBox B cfg O s₀ s) : BoxInv B ε s            -- no RS-19 hypothesis

def Returned (B : BoxSig σ) (cfg : Cfg) (O : Oracles σ) (s : DState σ) (y : Vec σ.n) : Prop :=
  y = s.x ∨ (∃ c arm s', MajorBox B cfg O c s (.term arm s') ∧ y = s'.x) ∨
    (∃ a, y = (preludeState cfg s a).x)                                         -- RS-21
theorem returned_inBox (hrole : cfg.role = .sub) (hε : 0 ≤ ε) (hεt : boxTol cfg ≤ ε)
    (hcl : ClampSpec B) (hq : QpBox B O) (hs : BoxInv B ε s) (hy : Returned B cfg O s y) :
    InBoxε B ε y

structure Wrap {σ' : Sig} (B : BoxSig σ) (B' : BoxSig σ') where               -- RS-20
  orig : Vec σ'.n → Vec σ.n
  start : Vec σ.n → Vec σ'.n → Prop
  orig_inBox : ∀ ε y, InBoxε B' ε y → InBoxε B ε (orig y)
  start_inBox : ∀ ε xe y, 0 ≤ ε → start xe y → InBoxε B ε xe → InBoxε B' ε y

def SubSolve (W : Wrap B B') (cfg' : Cfg) (O' : Oracles σ') (xe xr : Vec σ.n) : Prop :=
  ∃ s₀ s y, Init cfg' s₀ ∧ W.start xe s₀.x ∧ ReachBox B' cfg' O' s₀ s ∧
    Returned B' cfg' O' s y ∧ xr = W.orig y
def SubOk (B' : BoxSig σ') (ε : ℝ) (cfg' : Cfg) (O' : Oracles σ') : Prop :=
  cfg'.role = .sub ∧ 0 ≤ cfg'.feasTol ∧ boxTol cfg' ≤ ε ∧ QpBox B' O' ∧ ClampSpec B'
inductive SubChain (W : Wrap B B') (ε : ℝ) (Esc : Vec σ.n → Vec σ.n → Prop) :
    Vec σ.n → Vec σ.n → Prop
  | solve   (cfg' O') (hok : SubOk B' ε cfg' O') (h : SubSolve W cfg' O' xe xr) : SubChain … xe xr
  | restart (h₁ : SubChain … xe x₁) (cfg' O') (hok : SubOk B' ε cfg' O')
      (h₂ : SubSolve W cfg' O' x₁ xr) : SubChain … xe xr            -- regularized, S:8152-8178
  | escape  (h₁ : SubChain … xe x₁) (he : Esc x₁ x₂) (cfg' O') (hok : SubOk B' ε cfg' O')
      (h₂ : SubSolve W cfg' O' x₂ xr) : SubChain … xe xr            -- escape, S:8434-8442

theorem subChain_inBox (hε : 0 ≤ ε) (hso : SO_3 B ε Esc) (h : SubChain W ε Esc xe xr)
    (hx : InBoxε B ε xe) : InBoxε B ε xr

/-- The depth-1 recursion as a refinement of the `Sub` oracle: every non-stopped answer with a
point ends a sub-solve chain entered at the requester's point or its candidate. -/
def SubRefines (W : Wrap B B') (ε : ℝ) (Esc : Vec σ.n → Vec σ.n → Prop) (O : Oracles σ) :
    Prop :=
  ∀ i o xr, O.sub i o → o.stopped = false → o.xr = some xr →
    ∃ xe, (xe = i.x ∨ i.cand = some xe) ∧ SubChain W ε Esc xe xr
theorem rs19_of_subRefines (hε : 0 ≤ ε) (hso : SO_3 B ε Esc) (h : SubRefines W ε Esc O) :
    RS_19 B ε O
theorem box_reach_depth1 (hft : 0 ≤ cfg.feasTol) (hcl : ClampSpec B) (hq : QpBox B O)
    (hso : SO_3 B (boxTol cfg) Esc) (href : SubRefines W (boxTol cfg) Esc O)
    (h0 : Init cfg s₀) (hx : InBoxε B (boxTol cfg) s₀.x) (hreach : ReachBox B cfg O s₀ s) :
    BoxInv B (boxTol cfg) s
```

The annotations:

| Statement | Tag | Why |
|---|---|---|
| `subRunCfg_fields` | [provable] | from `subCfg_valid`; `subCfg` changes neither `feasTol` nor `qpFailureStep` |
| `sub_no_resume` | [provable] | `RefuseEntry` with `role = sub` and `allRows = false` |
| `sub_box_reach` | [provable] | `box_reach`'s proof with the resume case empty; the base case of the recursion needs no `Sub` row |
| `returned_inBox` | [provable] | the three branches of RS-21; the post-prelude point is `x` or `w.bx` |
| `subChain_inBox` | [provable] | induction on the chain: RS-20 for the start and the map, `sub_box_reach` for each link, SO-3 (ε-form) for escapes |
| `rs19_of_subRefines`, `box_reach_depth1` | [provable], conditional on `SubRefines` | P3a plus P3b |
| `SubRefines` itself | **[empirical]**, a code-structure hypothesis | it states that `run_phase`'s answer is a chain of real sub-driver solves on the wrapper, with each link's `Major` run conforming (`MajorBox` under `subRunCfg`) |

Two notes on `SubRefines`. First, it **replaces the oracle by the model**, the design's "phase
3": a `Sub` answer used by a resume or a kept exit is the end of `Major(role = sub)` runs. The
model then shows RS-19, which before was a `Sub` contract the sheet listed as NOT promised.
Second, the hypothesis is **assertable**: per entry, TRACE the chain's starts and returned
points (S:8122, 8173, 8440) and the sub-run's per-major labels; the conformance replay then
checks every link.

Depth 1 is by construction. `allow_restoration_ = false` on the sub-driver (S:3317-3323, RS-14)
makes `sub_no_resume` hold, so the recursion never reads `O'.sub`. The all-rows continuation is
a second `O.sub` call at the parent level (RS-13), and RS-19 covers it with `cand = none`.

### 1.5 PROCESS rule 6: satisfiability witness plan

Each hypothesis set must be shown satisfiable on a realizable problem. The plan extends the P2
consistency model `SqpDriverP2Model` (one equality row, `f(x) = (1-2x)²`, `c(x) = 1-x`, run
`x = 0, 0, ½, ¾`).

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

**Regimes not exercised** (rule 5): `fs` armed (the warm full-step mode); a B2 move; E3 and
SOC commits; the slack reset; a regularized restart; a column-scaled solve.

### 1.6 PROCESS rule 7: tolerance gaps, repeated in every docstring that claims code behaviour

- **FP-6, the box exactness gap.** The step box is `fl(l − x)`, `fl(u − x)` (AES:837-838,
  S:1228-1229), so `fl(x + v)` for a `v` at its bound can sit ulps outside `[l, u]`. The ℝ model
  has no such gap: `step_lands` is exact over ℝ. B2 (S:10314) repairs it only when the next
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
- **The start point.** `hx` stays a hypothesis: a warm point is not projected (S:4122), and
  `project_start_point = false` is legal.
- **Trial points that are not committed**: rejected trials, SOC trials whose SOC was not
  promoted, and rollback-abandoned points while they are current. The point the rollback
  abandons is the committed `s'.x` of the previous major, which is covered.
- **The window** (QP-4). It is not consumed here; it is carried to P5.
- **Multipliers, bound activity, `tr_active`.**
- **The column-scaling coordinate identity** between the parent and the wrapper (RS-20 [I]).
- **The engines' box exactness** (QP-3/EL-5/SOC-6 engine halves, [empirical]).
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

### 1.9 Estimate

| Item | Lines |
|---|---|
| P3a definitions, rows, `build_inv`, site lemmas, `box_step`/`box_term` (26-way split) | ≈420 |
| P3a `exact_box_refuted_at_F1` witness, measure corollary | ≈180 |
| P3b `subRunCfg`, `sub_no_resume`, `returned_inBox`, `subChain_inBox`, `rs19_of_subRefines` | ≈260 |
| rule 6 witnesses (§1.5) | ≈300 |
| **P3 total** | **≈1,160** |

If the re-pin of §0.4 adopts the keys, P3's proofs are unaffected: no P3 statement reads `Δ`.

## §2 P4 — to follow

## §3 P5 — to follow

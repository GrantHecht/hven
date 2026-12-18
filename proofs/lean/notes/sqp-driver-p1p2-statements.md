# SQP driver model: P1 definitions and P2 statements (statements-first)

Status: **APPROVED at `12ca39b20` (with conditions); P1 REVIEWED 2026-12-16 (independent review @ d1741ec25 and dc1f9c46c; checked @ 0c1ffb925); P2
REVIEWED 2026-12-16** (independent review @ `90726562e`, scoped re-review @ `3d9b14d79`;
`GlobalizationProofs/README.md`, "SQP driver P2 sign-off"; status tags of this note brought in
line 2026-12-18). Code pin `907091f84` (the v0.2.1 release candidate), re-pinned from `ef0cc6796`
(tag `v0.2.0`) on 2026-12-17 by a scripted comparison of every cited range
(`contracts/README.md` correction 35); no statement changed. Earlier re-pin: `f651ed1f8` →
`ef0cc6796` on 2026-12-16 (correction 15).
Approved design: `sqp-driver-transition-design.md` (a working copy outside the repository), decided 2026-12-14, P0
approval with conditions C1-C3.

What this note is:

- The P1 top-level definitions are real Lean: `GlobalizationProofs/SqpDriver.lean` (1,768 lines,
  mostly docstrings). It compiles with no `sorry` and adds no `#print` line, so the audit is
  unchanged.
- The P2 signatures below were type-checked against that module with `sorry` bodies in a scratch
  file outside the repository. That file is never committed.
- Nothing here is proved.

## 1. Definitions overview (`SqpDriver.lean`)

| § | Definition | What it is |
|---|---|---|
| 0 | `Radius := WithTop ℝ`; `Rd` (`EReal` or `nan`), with `leR`, `gtR`, `fin`, `toR`, `sub` | the radius (condition 5) and NaN-capable readings (FP-15). Every comparison on NaN is false. |
| 0 | `Sig` | the dimensions `n me mi`, the opaque carriers (`Bundle QpCtx Eqb Seed FP Best`), and the box `clamp` |
| 1 | `FunnelK`, `Role`, `Cfg`, `Cfg.Valid` | the funnel constants, kept symbolic (shipped values in the docstring); the configuration of design §1.1; the validation OC:164-215 |
| 2 | `shrinkHitsFloor`, `shrunk`, `grow`, `restartRadius`, `GrowsP` | S:12623-12629, 12655-12659 and TRH:37-53, exactly as FP-1, FP-3 and FP-17 state them |
| 3 | `FunnelSt` (+`toF` into `SqpRetraction.FState`), `reset`, `resume`, `beginFull`, `retract`, `noteUnjudged`, `JCtx`, `judge` | `FunnelStrategy` transcribed with its state (FC:20-137). `judge` returns the verdict, `last_reject_cause()` and the new state. |
| 4 | `Rung`, `RungIn`, `chooseRung` | `choose_retry_rung` (S:1339-1364), new row QP-13 |
| 5 | `Vals`, `Snap`, `FsWatch`, `Latch`, `RestoBook`, `DState`, `DState.book`, `admissible` | the state (below) |
| 6 | `QpStatus`, `QpOut`, `QpIn`, `retryable`, `LadReport`, `SocAns`, `SolveStatus`, `SubOut`, `SubIn`, `EvKind`, `Oracles`, the rows `QP_1 EL_4 EL_6 SOC_4 EV_2`, `Oracles.Contract` | the oracle relations and the contract rows P1 encodes |
| 7 | `Label` (22, `pushSite`, `Label.all`), the sub-label types, `Leaf`, `Leaf.label`, `Leaf.resumes`, `Leaf.commits` | the conformance labels (condition 1) |
| 8 | `FinishArm`, `Outcome` | the 6 finishing `MajorOutcome` tags plus `commitStopped` (C0); `cont`/`term` |
| 9 | `Ans` | everything the oracles and the environment answered in one major |
| 10 | `pushLatch`, `seedState`, `watchState`, `preludeState`, `buildState`, `qpState`, `dispatchState`, `optState`, `qpIn`, `takeRung`, `rollbackState` | the micro-steps, as total functions |
| 11 | `RB`, `StopT`, `ExitT`, `noiseOK`, `FloorExit`, `FF`, `nextRung`, `NF`, `LT`, `E1g`, `qsE`, `elasticApplied`, `weightExh`, `F1pre`, `F1gate`, `f1Ctx`, `ZeroStep`, `mainCtx`, `firstV`, `v1`, `F1v`, `SocGate`, `VOut`, `verdictPipe`, `acceptKind`, `commitState`, `C0`, `stoppedState`, `contState` | the label table's named quantities, the verdict pipeline (S:11616-11937) and the commit (C0/C1) |
| 12 | `RestoResult`, `RefuseEntry`, `RefuseBudget`, `admitState`, `ResumeGate`, `resumeState`, `exitState`, `subCfg`, `restoStep`, `subIn`, `Resto`, `restoOutcome` | restoration as a SUB-SOLVE ORACLE: the transcribed shell around `Sub`, with depth ≤ 1 by construction |
| 13 | `preDispS`, `dispS`, `Ptest`, `Pqp`, `PastElastic`, `Pfail`, `Popt0`, `Popt`, `f1J`, `F1judged`, `F1g`, `failFunnel`, `RouteP`, `RO`, `NFat`, `routedState`, `failState`, `optS`, `vOut`, `rejS`, `shrinkState` | the path prefixes and the per-branch states |
| 14 | `AnsOk` | path-aware admissibility: an answer is constrained only if the path reads it |
| 15 | `Major cfg O : Leaf → DState → Outcome → Prop` | **26 constructors over the 22 labels**, each with its anchor range and a one-line "INVALIDATED BY" |
| 16 | `Step`, `Reach`, `IsLeafRun`, `InitRadius`, `Init`, `RestoAns`, `RunMajorSig` | runs, the initial state, and the TYPE of `runMajor` (`IsLeafRun` moved to `SqpDriverBookPrefix` by correction 26, §7 item 19) |

**`DState` fields** (design §1.2): `iter`, `x`, `lamE`, `lamI`, `ev`, `Δ`, `funnel`, `rej`,
`counted`, `qpFail`, `rungs`, `pending`, `fp`, `stale`, `haveSeed`, `atStart`, `started`, `seed`,
`qp`, `resto`, `stepsAccepted`, `spentResto`, `rollback`, `fs`, `eqb`, `latch`, `best`. That is
27 fields. Two differ from the design:

- `iter` is added. It is the budget clock `iter + restoration_iters` (S:10173, 7331).
- `qp` (the built subproblem, opaque) is added, so that `qpIn` reads it from the state.

`fs` fuses the watch struct with `full_step_funnel`, as the design proposed.

**Oracles** (`Oracles σ`, condition 4):

| Field | Sheet | Kind |
|---|---|---|
| `qp` | `qp-subproblem.md` | the whole dispatch, after the cap retry and the stagnation projection |
| `lad` | `elastic-ladder.md` | the ladder report, including `elastic_project` |
| `soc` | `soc-subproblem.md` | the re-solve and its trial evaluation |
| `sub` | `restoration-subsolve.md` | the `Sub` sub-solve: phase run, restarts, escapes and SO probes |
| `ev` | `model-evaluation.md` | one model evaluation at a point |
| `build` | B1, opaque | the subproblem build |
| `eqb` | `equality-basis.md` | the equality-basis steps |

Three further sheets have no relation of their own:

- `Env` is the free fields of `Ans`: `token`, `s1`-`s3`, `tokC`, `cb`.
- `Pol` is `Ans.polish` and `Ans.hf`. Adoption is decided by the driver's own test; for the model
  it is a recorded answer.
- `kkt-measurement.md` is recorded as `kf`, `converged` and `within`.

`linear-algebra.md` has no relation by LA-1.

`Oracles.Contract` encodes QP-1, EL-4, EL-6, SOC-4 and EV-2 (EV-2 restricted to values
evaluations since 2026-12-18, `contracts/README.md` correction 37: `k = .values` is a hypothesis;
no statement changed). The rows only HELD phases consume
are not encoded: QP-3, QP-4, EL-5, SOC-6 and SO-*. Permission rows are the absence of
constraints.

**Labels:** 22 (`Label`, with `Label.pushSite` giving the census line). `Leaf` adds the
sub-labels:

| Sub-label | Labels |
|---|---|
| rollback site | 1 |
| `/START` | 2, 6 |
| stop site | 3 |
| finish kind | 4 |
| rung | 7, 15 |
| `/REPLAY` | 15 |
| restoration outcome | 9, 14, 19, 21 |
| `/SEEDED` | 9 |
| `/NO_RUNG`, `/FLOOR` | 12-14 |
| cause and `/ELASTIC` | 20 |
| `/ZERO_ELASTIC`, `/OVERRIDE`, `/SIGNATURE` | 21 |
| accept kind | 22 |
| suffix `·COMMIT`/`·STOPPED` | 11, 22 |

**Major:** 26 constructors. Label 1 has two callers (N1/N2) and label 3 has four (T3 and the
three T7 polls). Every other label is one constructor.

**RECORDED vs transcribed.** The model transcribes everything that writes `DState`:

- the funnel, the radius, the rung ladder and the replay guard;
- the restoration shell;
- the commit and the rollback;
- the watchdog;
- the verdict pipeline.

It RECORDS, as `Ans` fields, the readings it does not transcribe at this stage: `kf`,
`converged`, `within`, `resid`, `limit`/`budgetBest`, `qf`, `eg`, `inBoxTol`, `warmNonempty`,
`regDiffers`, `ovr`, `eqbOn`/`eqbSuspect`, `srParentOk`, and the environment polls. Each has a
`REC-*` or sheet line in `contracts/LINUX-WORKLIST.md`, so the replay checks it. A recorded
reading over-approximates: every normal-return code behaviour is a model behaviour (exception
unwinding is out of scope; correction 13 below). That is sound for every P2
statement below, because none of them reads a recorded value's meaning.

**Deferred to the long push:**

- `runMajor`'s body. Its type is committed as `RunMajorSig`.
- `runMajor_cases`.
- The transcription lemmas.
- The rule 5 consistency model.

## 2. The label/guard table

FINAL for P1: [`contracts/sqp-driver-conformance-labels.md`](../contracts/sqp-driver-conformance-labels.md).
It now carries a "Lean mapping" section: label → `Leaf` → `Major` constructor(s) → Lean guard.

Two differences from the code-level table, both equivalences:

- `P_fail`/`P_opt` use `PastElastic` (no reliance on EL-4).
- A6 keys on the explicit `srAdmitted` (worklist LBL-3).

The four instrumentation points are worklist LBL-1 … LBL-4:

| Point | Worklist line |
|---|---|
| the rollback-refusal reason, captured before S:9568 | LBL-1 |
| the `stop_exit` caller label | LBL-2 |
| the `/SLACK_RESET` `admitted` flag | LBL-3 |
| the commit/stop suffix inside each branch at S:12255 | LBL-4 |

## 3. Exhaustiveness

- **What is claimed: MODEL match-completeness.** `runMajor` (long push) is a total Lean function
  whose every branch is an `if`/`match` on decidable predicates of the state and the answers.
  Lean's match-completeness makes "every model path ends in a leaf" true by construction.
  `runMajor_cases` will state that `Major` is its graph on admitted answers. Both are statements
  about the MODEL only.
- **What it does not claim: model↔code completeness.** That is not a Lean theorem. For normal
  returns (exception unwinding is out of scope: `SqpDriver.lean` "Exclusions", §7 item 13) it
  rests on two things:
  1. **The push-site census.** There are 22 path-ending `push_history` sites (`Label.pushSite`),
     plus S:9543 inside `end_with_attempt`, which pushes the terminal second row and is not a
     leaf: 23 `push_history(` lines in S at the pin. The code enforces exactly-once push
     accounting itself (S:12151-12157, 12168-12176).
  2. **The Linux conformance replay** (worklist LBL-0): every observed major's leaf must match a
     `Major` constructor whose guard holds on the recorded readings.
- **The header comment's "ten push sites" is wrong.** SI:1999 says `run_major` "Holds all ten
  push sites". There are 22. The same stale "ten" is at SI:2055, S:5676, S:8922, S:9263 and
  S:12180.
- **One model-completeness obligation for the long push.** The `accept` constructor needs the
  committed point `xT = some xC`. A non-finite `p` gives a non-finite `pred_df`, which the
  judge's finite guard rejects (FC:51-55), so the JUDGE never accepts a non-finite step. The code
  does not route every such step to the judge, though: on `optimal`, the zero-step test
  (S:11590-11592) reads `step_norm = lpNorm<Infinity>` (S:11285), a `PropagateFast` `maxCoeff`
  with undefined NaN semantics, so an optimal answer holding a NaN could take the unjudged ZERO
  accept (S:11615-11617). At `ef0cc6796` the model excluded that case BY ASSUMPTION, QP-15 (then
  an open code defect; corrected in review fix 3, correction 30). Since `69dd2182c` QP-15 is
  ENFORCED BY CODE [R]: the answer guard `demote_unusable_optimal_answer` (S:10893) demotes a
  mis-sized or non-finite optimal answer to `numError` before `step_norm` is read, so no such
  answer reaches the zero-step test (correction 35). The model records `pred`
  with the QP answer, so `runMajor_cases`
  needs a row tying `pred` to `p`: "`p` not a finite size-`n` vector → `pred` not finite". That
  row is [R] arithmetic (S:1241-1249), with QP-2 for the size ([I] at `ef0cc6796`, [R] at `907091f84`). Added as QP-14 at the re-pin
  (`contracts/qp-subproblem.md`, status [R]).

## 4. P2 signatures

Every signature below type-checks against `SqpDriver.lean` (scratch file, `sorry` bodies, not
committed). Shared notation: `variable {σ : Sig}`, namespace `GlobalizationProofs.SqpDriver`.

Every docstring that makes a claim about the code repeats the model's tolerance gaps (PROCESS
rule 7):

- ℝ arithmetic for the funnel width (FP-11) and `h` (FP-9);
- NaN collapses to "every comparison fails" (FP-15);
- the strategy is fixed to `FunnelStrategy`;
- the production build only.

"Consumes" lists the contract rows whose content the proof uses, with their tag after the P1
upgrades. In every case, consuming the oracle frames QP-9 [R] and EQ-7 [R] is implicit: the
model's oracles write no `DState` field.

### P2-R. Radius ≥ trust_region_min at every major (design §3f)

```lean
theorem shrunk_ge_of_not_floor {cfg : Cfg} (hv : cfg.Valid) {Δ : Radius}
    (h : ¬ shrinkHitsFloor cfg.Δmin Δ) : ((cfg.Δmin : ℝ) : Radius) ≤ shrunk cfg.Δmax Δ

theorem radius_ge_min_init {cfg : Cfg} {s : DState σ} (hv : cfg.Valid) (h0 : Init cfg s) :
    ((cfg.Δmin : ℝ) : Radius) ≤ s.Δ

theorem radius_ge_min_step {cfg : Cfg} {O : Oracles σ} {c : Leaf} {s s' : DState σ}
    (hv : cfg.Valid) (hs : ((cfg.Δmin : ℝ) : Radius) ≤ s.Δ) (h : Major cfg O c s (.cont s')) :
    ((cfg.Δmin : ℝ) : Radius) ≤ s'.Δ

theorem radius_ge_min_term {cfg : Cfg} {O : Oracles σ} {c : Leaf} {s s' : DState σ}
    {arm : FinishArm} (hv : cfg.Valid) (hs : ((cfg.Δmin : ℝ) : Radius) ≤ s.Δ)
    (h : Major cfg O c s (.term arm s')) : ((cfg.Δmin : ℝ) : Radius) ≤ s'.Δ

theorem radius_ge_min_reach {cfg : Cfg} {O : Oracles σ} {s₀ s : DState σ} (hv : cfg.Valid)
    (h0 : Init cfg s₀) (hr : Reach cfg O s₀ s) : ((cfg.Δmin : ℝ) : Radius) ≤ s.Δ

theorem subCfg_valid {cfg : Cfg} (hv : cfg.Valid) (Δ : Radius) (sp : Bool) :
    (subCfg cfg Δ sp).Valid ∧ (subCfg cfg Δ sp).Δmin = cfg.Δmin
```

- **Discharges:**
  - design §3f;
  - `Δ_pos` and `hL5` (`SqpCriticality:727`) of the HELD criticality extraction, with
    `Δfl = Δmin`;
  - the radius half of `SqpNoSubPropagation.sq1_noSub_of_start_floor`'s `hfl` (:243).
- **Unconditional on the model**, given `Cfg.Valid`. There is no `Δmax < ⊤` hypothesis: this is
  an invariant, not a termination statement.
- **FP:**
  - FP-1 makes `shrunk_ge_of_not_floor` exact in IEEE, because the floor test and the shrink
    evaluate the same product.
  - Growth is `min(2Δ, Δmax)`, which is ≥ Δ, or `+∞` on FP-2's overflow edge, which is ≥ Δmin
    too. So the invariant holds in IEEE as well. The docstring says the ℝ model has no overflow
    (FP-2's edge is a disclosed gap that does not break the invariant).
- **Sub-driver:** `subCfg_valid` covers the sub-driver as far as the oracle model reaches. Running
  `radius_ge_min_reach` on the sub-run is the HELD depth-1 recursion.
- **Consumes:**

  | Row | Tag | Note |
  |---|---|---|
  | FP-1 | [R] | |
  | FP-2 | [R] | arithmetic only; its [I] reachability clause is not consumed |
  | FP-3 | [R] | |
  | FP-4 | [R] | |
  | FP-5 | [R] | upgraded by C1 |
  | FP-17 | [R] | |
  | FP-18 | [R] | the write census |
  | RS-8 | [R] | |
  | RS-17 | [R] | radius part only; its [I] "default strategy" clause is not consumed |

- **Lines:** ≈160 (one write lemma per site, plus the frame lemmas for prelude, build and
  dispatch on `Δ`, shared below).

### P2-B. Restoration counters (design §5 rows 2-4, finding 5)

```lean
theorem book_step {cfg : Cfg} {O : Oracles σ} {c : Leaf} {s s' : DState σ}
    (h : Major cfg O c s (.cont s')) :
    (s'.book = ⟨s.book.entries + 1, s.book.accepted, s.book.accepted⟩ ∧
        SqpRestorationGuards.EntryAdmissible s.book.entries cfg.maxEntries s.book.accepted
          s.book.acceptedAtResume ∧ c.resumes = true) ∨
      (s'.book = ⟨s.book.entries, s.book.accepted + 1, s.book.acceptedAtResume⟩ ∧
        c.commits = true) ∨
      (s'.book = s.book ∧ c.resumes = false ∧ c.commits = false)

-- §7 item 19 (correction 26): the IsLeafRun forms are RETIRED; the approved run statements are
-- the prefix forms (`SqpDriverBookPrefix`).
theorem book_isSolveRun_prefix {cfg : Cfg} {O : Oracles σ} {seq : ℕ → DState σ}
    {leaf : ℕ → Leaf} {n : ℕ}
    (hrun : ∀ k < n, Major cfg O (leaf k) (seq k) (.cont (seq (k + 1)))) :
    SqpRestorationGuards.IsSolveRun cfg.maxEntries (fun k => (seq (min k n)).book)

theorem entries_le_max_reach {cfg : Cfg} {O : Oracles σ} {s₀ s : DState σ}
    (h0 : Init cfg s₀) (hr : Reach cfg O s₀ s) : s.resto.entries ≤ cfg.maxEntries

theorem resume_count_le_max_prefix {cfg : Cfg} {O : Oracles σ} {seq : ℕ → DState σ}
    {leaf : ℕ → Leaf} {n : ℕ}
    (hrun : ∀ k < n, Major cfg O (leaf k) (seq k) (.cont (seq (k + 1))))
    (h0 : (seq 0).resto.entries = 0) :
    ((Finset.range n).filter (fun k => (leaf k).resumes = true)).card ≤ cfg.maxEntries

theorem accept_between_resumes_prefix {cfg : Cfg} {O : Oracles σ} {seq : ℕ → DState σ}
    {leaf : ℕ → Leaf} {k₁ k₂ : ℕ}
    (hrun : ∀ k ≤ k₂, Major cfg O (leaf k) (seq k) (.cont (seq (k + 1)))) (hlt : k₁ < k₂)
    (h₁ : (leaf k₁).resumes = true) (h₂ : (leaf k₂).resumes = true) :
    (seq k₁).stepsAccepted < (seq k₂).stepsAccepted

theorem entries_counts_admissions {cfg : Cfg} {O : Oracles σ} {c : Leaf} {s s' : DState σ}
    {arm : FinishArm} (h : Major cfg O c s (.term arm s'))
    (hc : (∃ sd, c = .ladderRestoration .exited sd) ∨ (∃ nr, c = .routedRestoration .exited nr) ∨
      c = .floorRestoration .exited ∨ (∃ w, c = .restoreVerdict w .exited)) :
    s'.resto.entries = s.resto.entries + 1
```

- **Discharges:**

  | Existing theorem | Hypotheses removed | Route |
  |---|---|---|
  | `SqpRestorationGuards.entries_le_max` (:104) | `hrun`, `h0` | `book_isSolveRun_prefix` + `Init` (on a reachable state: `entries_le_max_reach`) |
  | `resume_count_le_max` (:119) | `hR` | |
  | `accept_between_resumes` (:151) | `hres₁`, `hnores`, `hadm₂` | |

  The existing theorems stay as they are; the model versions sit beside them.
- **Finding 5 stated formally.**
  - `entries` counts ADMISSIONS (S:7389), not resumes (S:8614).
  - On a continuing major, admission and resume coincide (`book_step`): R5 and the refusals are
    terminal (RS-16).
  - On a terminal major they need not: `entries_counts_admissions` shows an `exited` restoration
    raises `entries` without a resume.
- **Unconditional on the model.**
- **Consumes:**

  | Row | Tag | Note |
  |---|---|---|
  | RS-1 | [R] | |
  | RS-2 | [R] | |
  | RS-3 | [R] | scope corrected |
  | RS-4 | [R] | |
  | RS-5 | [R] | |
  | RS-8 | [R] | |
  | RS-13 | [R] | the continuation does not count |
  | RS-16 | [R] | |
  | QP-9 | [R] | census: `entries`, `accepted_at_resume` and `steps_accepted` are written only at S:7389, 8614 and 12381 |

- **Lines:** ≈220.

### P2-SE1. `hfrozen` and the corrected `hforce' : request ∨ floorExit` (design §3c, finding 3)

```lean
theorem rejectShrink_frame {cfg : Cfg} {O : Oracles σ} {rc : Cause} {el : Bool}
    {s s' : DState σ} (h : Major cfg O (.rejectShrink rc el) s (.cont s')) :
    s'.book = s.book ∧ s'.Δ = shrunk cfg.Δmax s.Δ ∧ ¬ shrinkHitsFloor cfg.Δmin s.Δ

theorem reject_floor_split {cfg : Cfg} {O : Oracles σ} {c : Leaf} {s : DState σ}
    {r : Outcome σ} (h : Major cfg O c s r)
    (hc : c.label = .REJECT_SHRINK ∨ c.label = .FLOOR_EXIT_REJECT ∨
      c.label = .FLOOR_RESTORATION) :
    (c.label = .REJECT_SHRINK ↔ ¬ shrinkHitsFloor cfg.Δmin s.Δ)

theorem se1_request_or_floorExit {cfg : Cfg} {O : Oracles σ} (hv : cfg.Valid)
    (hΔmax : cfg.Δmax < ⊤) (seq : ℕ → DState σ) (leaf : ℕ → Leaf)
    (hroute : ∀ k, (∀ j < k, (leaf j).label = .REJECT_SHRINK) →
      ((leaf k).label = .REJECT_SHRINK ∨ (leaf k).label = .FLOOR_EXIT_REJECT ∨
        (leaf k).label = .FLOOR_RESTORATION) ∧ ∃ r, Major cfg O (leaf k) (seq k) r)
    (hlink : ∀ k, (leaf k).label = .REJECT_SHRINK →
      Major cfg O (leaf k) (seq k) (.cont (seq (k + 1)))) :
    ∃ k, ((leaf k).label = .FLOOR_EXIT_REJECT ∨ (leaf k).label = .FLOOR_RESTORATION) ∧
      (∀ j < k, (leaf j).label = .REJECT_SHRINK) ∧ (seq k).book = (seq 0).book
```

- **Discharges or restates:** `SqpElastic.elastic_trigger_floor_equivalent` (:262).
  - `hfrozen` (:268) is discharged: book equality along the route, from `rejectShrink_frame`.
  - `hforce` (:266) is replaced by its corrected form. The route ends in `FLOOR_RESTORATION` (the
    request, X2) **or** `FLOOR_EXIT_REJECT` (the floor exit, T13).
  - The admissibility conclusion follows from the book equality.
- **Stays Hyp:** `hroute` is the N1 "route stays an elastic reject" half: empirical and
  oracle-dependent (EL NOT-promised list). The docstring will say it is the hypothesis.
  `hΔmax : Δmax < ⊤` is needed only when the route starts at `Δ = +∞` (the liveness finding).
- **The QP-infeasibility persistence** (the third conjunct of the existing theorem) is a QP fact,
  not a model fact. It stays with `infeasible_persists_under_shrink` and needs no restatement.
- **Consumes:**

  | Row | Tag |
  |---|---|
  | FP-1 | [R] |
  | FP-8 | [R] |
  | KM-3 | [R] |
  | RS-3 | [R] |
  | QP-9 | [R] |

  It also uses the transcription of the reject branch S:11954-12041 (labels 18-20).
- **Lines:** ≈200.

### P2-ST2. Corrected floor routing with bounded rungs (design §3d, finding 2)

```lean
theorem rung_fresh {cfg : Cfg} {O : Oracles σ} {c : Leaf} {s s' : DState σ} {r : Rung}
    (h : Major cfg O c s (.cont s')) (hc : c = .ladderRung r ∨ ∃ rp, c = .routedRung r rp) :
    r ∉ s.rungs ∧ s'.rungs = insert r s.rungs

theorem rung_at_floor {cfg : Cfg} {O : Oracles σ} {c : Leaf} {s s' : DState σ} {r : Rung}
    (h : Major cfg O c s (.cont s')) (hc : c = .ladderRung r ∨ ∃ rp, c = .routedRung r rp)
    (hfl : shrinkHitsFloor cfg.Δmin s.Δ) : r ≠ .shrink ∧ s'.Δ = s.Δ

theorem stay_run_bounded {cfg : Cfg} {O : Oracles σ} (hv : cfg.Valid) (hΔmax : cfg.Δmax < ⊤)
    (seq : ℕ → DState σ) (leaf : ℕ → Leaf) :
    ∃ B : ℕ, ∀ N, (∀ k < N, Major cfg O (leaf k) (seq k) (.cont (seq (k + 1))) ∧
        ((leaf k).label = .REJECT_SHRINK ∨ (leaf k).label = .ROUTED_RUNG ∨
          (leaf k).label = .LADDER_RUNG)) → N ≤ B
```

- **Restates:** `SqpTrustRegion.rejection_run_ends` (:219). That theorem's premise, "the only
  non-exiting outcome halves the radius", is false (finding 2). It is replaced by the model's
  actual stay set: X1, F2, E1 and Z0, the continuing leaves that do not move `x` (Z0 was missing
  from the approved statement; added in the P2 review fix round, §7 item 20, with the restated
  signatures below).
  - `stay_run_bounded` proves every such run is finite. The docstring will name the bound
    `B = 5·(⌈log₂(Δ₀/Δmin)⌉ + 2)`, with `Δ₀` the start radius, or `Δmax` if the run starts at `+∞`.
  - The proof uses the lexicographic measure `(⌈log₂(Δ/Δmin)⌉, 4 − |rungs|)`. X1 lowers the
    first component and resets the second. A shrink rung lowers the first. A non-shrink rung
    keeps the first and raises `|rungs|` (`rung_fresh`, QP-13).
- **The corrected ST-2 set.** At the floor the legal leaves are F1, F2 and E1 with a non-shrink
  rung, T8, T10, T11, T12, F3, E2 and T9.
  - `rung_at_floor` is its restrictive half: at the floor a rung is never `shrink`, and the radius
    is kept.
  - Its permissive half is that F1 and non-shrink rungs ARE legal at the floor: F1's guard has no
    floor conjunct, and the rung guards exclude only `shrink`. That half is a fact about the
    guards. It is recorded in the transcription lemmas, not as an existence theorem, because an
    existence theorem would need a consistency model (rule 5).
- **Needs `Δmax < ⊤`** (the liveness finding, condition 5).
- **Consumes:**

  | Row | Tag | Note |
  |---|---|---|
  | QP-5 | [R] | |
  | QP-13 | [R] | new |
  | FP-1 | [R] | |
  | FP-8 | [R] | |
  | EQ-4 | [R] | a rung's eqb recompute only marks the subproblem stale |
  | EQ-7 | [R] | |
  | QP-9 | [R] | census: `retry_rungs_used` is written only at S:8620, 10967, 11404 and 11532 |

- **Lines:** ≈280 (most of it the measure).
- **Restated in the P2 review fix round (§7 item 20; reviewed 2026-12-16).** Z0 (`EQB_HANDOFF_ZERO`) is in
  the stay set; it keeps `x` and `Δ` and CLEARS the rung set (S:11532 runs before S:11602). The
  count without any conformance, and the Z0 bound under EQ-9 (`equality-basis.md`):

  ```lean
  theorem stay_run_bounded_count {cfg : Cfg} {O : Oracles σ} (hv : cfg.Valid)
      (hΔmax : cfg.Δmax < ⊤) (seq : ℕ → DState σ) (leaf : ℕ → Leaf) :
      ∀ N, (∀ k < N, Major cfg O (leaf k) (seq k) (.cont (seq (k + 1))) ∧
          ((leaf k).label = .REJECT_SHRINK ∨ (leaf k).label = .ROUTED_RUNG ∨
            (leaf k).label = .LADDER_RUNG ∨ (leaf k).label = .EQB_HANDOFF_ZERO)) →
        N ≤ 4 * (⌊Real.logb 2 (effRadius cfg (seq 0).Δ / cfg.Δmin)⌋₊ +
          (if (seq 0).Δ = ⊤ then 1 else 0) +
          ((Finset.range N).filter (fun k => (leaf k).label = .EQB_HANDOFF_ZERO)).card) + 3

  structure EqbConform (on : σ.Eqb → Bool) (cfg : Cfg) (s : DState σ) (a : Ans σ) : Prop where
    rebuild : (preludeState cfg s a).stale = true → on a.eqbB = true → on s.eqb = true
    rung : ∀ b, a.eqbRung = some b → on b = true →
      on (buildState (preludeState cfg s a) a).eqb = true
    view : ZeroStep cfg (qsE a) → a.eqbOn = true → on (dispS cfg s a).eqb = true
    handOff : ZeroStep cfg (qsE a) ∧ a.eqbOn = true ∧ a.eqbSuspect = true → on a.eqbZ = false

  def MajorEqb (on : σ.Eqb → Bool) (cfg : Cfg) (O : Oracles σ) (c : Leaf) (s : DState σ)
      (r : Outcome σ) : Prop :=
    ∃ a ra, AnsOk cfg O s a ∧ RestoAnsOk cfg O s a ra ∧ runMajor cfg a ra s = (c, r) ∧
      EqbConform on cfg s a

  theorem z0_at_most_once {cfg : Cfg} {O : Oracles σ} (on : σ.Eqb → Bool) (seq : ℕ → DState σ)
      (leaf : ℕ → Leaf) (N : ℕ)
      (hrun : ∀ k < N, MajorEqb on cfg O (leaf k) (seq k) (.cont (seq (k + 1)))) :
      ((Finset.range N).filter (fun k => (leaf k).label = .EQB_HANDOFF_ZERO)).card ≤ 1

  theorem stay_run_bounded_sharp {cfg : Cfg} {O : Oracles σ} (hv : cfg.Valid)
      (hΔmax : cfg.Δmax < ⊤) (hq : QP_14 O) (on : σ.Eqb → Bool) (seq : ℕ → DState σ)
      (leaf : ℕ → Leaf) :
      ∀ N, (∀ k < N, MajorEqb on cfg O (leaf k) (seq k) (.cont (seq (k + 1))) ∧
          ((leaf k).label = .REJECT_SHRINK ∨ (leaf k).label = .ROUTED_RUNG ∨
            (leaf k).label = .LADDER_RUNG ∨ (leaf k).label = .EQB_HANDOFF_ZERO)) →
        N ≤ 4 * (⌊Real.logb 2 (effRadius cfg (seq 0).Δ / cfg.Δmin)⌋₊ +
          (if (seq 0).Δ = ⊤ then 1 else 0)) + 7

  theorem stay_run_bounded {cfg : Cfg} {O : Oracles σ} (hv : cfg.Valid) (hΔmax : cfg.Δmax < ⊤)
      (hq : QP_14 O) (on : σ.Eqb → Bool) (seq : ℕ → DState σ) (leaf : ℕ → Leaf) :
      ∀ N, (∀ k < N, MajorEqb on cfg O (leaf k) (seq k) (.cont (seq (k + 1))) ∧
          ((leaf k).label = .REJECT_SHRINK ∨ (leaf k).label = .ROUTED_RUNG ∨
            (leaf k).label = .LADDER_RUNG ∨ (leaf k).label = .EQB_HANDOFF_ZERO)) →
        N ≤ 5 * (⌈Real.logb 2 (effRadius cfg (seq 0).Δ / cfg.Δmin)⌉₊ + 3)
  ```

  Consumes, in addition: EQ-3 [R] (Z0's frame), EQ-9 [R] (new; the conformance hypothesis),
  QP-14 [R] (`MajorEqb.major`, via `runMajor_sound`). `se1_request_or_floorExit` keeps its
  statement; its route has no Z0, so its termination uses `stay_run_bounded_count` with `Z = 0`.

### P2-R2 / P2-S3 / P2-hs (`SqpRetraction` R2, `SqpSignature` S3, `SqpZeroStep` hs)

```lean
theorem rollback_armed_only_by_commit {cfg : Cfg} {O : Oracles σ} {c : Leaf} {s s' : DState σ}
    (h : Major cfg O c s (.cont s')) (hr : s'.rollback.isSome = true) : c.commits = true

theorem rollback_some_started {cfg : Cfg} {O : Oracles σ} {s₀ s : DState σ}
    (h0 : Init cfg s₀) (hr : Reach cfg O s₀ s) (hrb : s.rollback.isSome = true) :
    s.started = true

theorem rollback_retracts_first {cfg : Cfg} {O : Oracles σ} {site : RollbackSite}
    {s : DState σ} {r : Outcome σ} (hst : s.started = true)
    (h : Major cfg O (.rollback site) s r) :
    ∃ s', r = .cont s' ∧ s'.funnel.toF = SqpRetraction.retract s.funnel.toF

theorem rej_reset_commit_resume {cfg : Cfg} {O : Oracles σ} {c : Leaf} {s s' : DState σ}
    (h : Major cfg O c s (.cont s')) (hc : c.commits = true ∨ c.resumes = true) :
    s'.rej = 0 ∧ s'.counted = 0

theorem rollback_rej {cfg : Cfg} {O : Oracles σ} {site : RollbackSite} {s s' : DState σ}
    (h : Major cfg O (.rollback site) s (.cont s')) :
    ∃ r, s.rollback = some r ∧ s'.rej = r.rej + 1 ∧ s'.counted = r.counted

theorem zero_commit_width_untouched {cfg : Cfg} {O : Oracles σ} {s s' : DState σ}
    (hst : s.started = true) (hfs : s.fs = none)
    (h : Major cfg O (.accept .zero .commit) s (.cont s')) :
    s'.funnel.τ = s.funnel.τ ∧ s'.funnel.judged = false
```

**R2** (`SqpRetraction` code hypothesis R2: "the driver retracts before any judge() of the new
major").

- The rollback is armed only by a commit (`rollback_armed_only_by_commit`), and every other leaf
  disarms it: S:10412, the rollback itself, and the P5 revert. So the snapshot always belongs to
  the immediately preceding commit.
- At a rollback leaf the funnel written is `retract` of the major-start funnel: no `judge` ran
  before it (`rollback_retracts_first`). That is exactly the `retract ∘ judge` shape
  `SqpRetraction.judge_after_retract` consumes.
- `rollback_some_started` supplies `hst` on reachable states.
- **Consumes:** QP-9 [R] (census: `rollback.valid` is written only at S:9568, 9588, 9794, 10412
  and 12333), and the FH:444-449 transcription.
- **Lines:** ≈90.

**S3** (`SqpSignature` code hypothesis S3, the `Ctx.rej` reset).

- `rej_reset_commit_resume` discharges "reset on every commit and resume": S:12392 and RS-8.
- `rollback_rej` is the refinement design §5 records. A rollback sets `rej := r.rej + 1`, not 0,
  so "reset whenever `x` moves" would be false. B2 also moves `x` without a reset (finding 4).
- **Consumes:**

  | Row | Tag | Note |
  |---|---|---|
  | RS-8 | [R] | |
  | QP-9 | [R] | census: `rejections_at_iterate` is written only at S:8617, 9585, 9841, 11203, 11456, 11964 and 12392 |

- **Lines:** ≈50.

**hs** (`SqpZeroStep.unjudged_zero_commit_preserves`'s `hs : st'.s = st.s`).

- A zero-step commit leaves the width untouched and clears the judgement. The zero step bypasses
  `judge` (S:11616-11618), `note_unjudged_commit` runs (S:11664-11668), and no SOC or slack reset
  can run, because both need a reject.
- `hst` and `hfs` exclude the prelude's own width writes (the first-major seed, the P5 revert).
  The general form, relative to the post-prelude funnel, has the same proof.
- `hx` (Z2, the exact-zero idealization) stays a hypothesis: the code commits `x + p`.
- **Consumes:** FP-7 [R], and the FC/FH transcription.
- **Lines:** ≈60.

### Totals

| Item | Lines |
|---|---|
| P2 proofs | ≈1,060 |
| Shared frame lemmas (prelude, build, dispatch and the routing states leave `Δ`, `book`, `rungs`, `rollback`, `rej` as stated) | ≈250 |
| **P2 total** | **≈1,310** |

## 5. [I] rows: upgraded vs carried (C1)

**Upgraded to [R] by reading the code at the pin:**

- **QP-9 (the dispatch frame), by a per-field write census of S.** Every write site of `x`,
  `lambda_e/i`, `ev`, `delta`, the strategy mutators, `rejections_at_iterate`,
  `counted_run_at_iterate`, `qp_failures_in_a_row`, `retry_rungs_used`, `rollback`,
  `fs`/`full_step_funnel`, `st.resto`, `steps_accepted`, `seed` and `have_seed` was enumerated
  (field list aligned with QP-9's row 2026-12-18; the row's anchors now list every write site).
  None lies in the dispatch, the tier bodies or `solve_with_walk`. `st` is local to
  `solve_impl_body`, and the tier aliases are never assigned.
- **EQ-7 (the eqb frame), by the same census.** The eqb entry points take `st.eqb`, not `st`.
- **FP-5 (Δ is never NaN), by the induction read write by write over FP-18.**
- **QP-13** is new and [R]: the retry rung is fresh.

**Carried, not consumed by any P2 theorem:**

| Row | Where it enters |
|---|---|
| QP-1 (SSN/IPQP tier mappings) | `Oracles.Contract`, which no P2 theorem assumes |
| QP-2 | the `accept_has_step` obligation, §3; [R] at `907091f84`, enforced by the answer guard (S:10893) |
| QP-15 | the model's `p = none` reading of an optimal answer (`QpOut.p`, `ZeroStep`): not a conjunct of `Oracles.Contract`; an open code defect at `ef0cc6796` (review fix 3), ENFORCED BY CODE [R] since `69dd2182c` (S:10893 at `907091f84`; correction 35) |
| QP-3, QP-4, EL-5, SOC-6, SO-3 | HELD P3 |
| QP-6, QP-8, LA-5, POL-5, SO-8, RS-6 non-negativity | absorbed by ℕ in the model |
| LA-4 (not a non-negativity row; moved out of the row above 2026-12-18 at the second review) | not consumed: a QP oracle answer is any relation output; NOT ASSERTABLE since 2026-12-18 (`contracts/linear-algebra.md`) |
| KM-1 | measurement as a recorded reading ([R] since 2026-12-18) |
| KM-2 | `seedState`/`resumeState` read `h` through `Rd.toR` on a finite measurement; the docstrings say so ([R] since 2026-12-18; a resume's finite `h` comes from the resume gate, not from KM-2: `contracts/README.md` correction 38) |
| EV-9, LA-6, LA-7 | permissions |
| RS-17 "default strategy" | not consumed |
| SOC-3 accessor | ASSERT only |
| EQ (eqb permission) | |
| FP-11, FP-12 | disclosed gaps |
| The labels table's verdict-rewrite census behind `/SLACK_RESET` | replaced by LBL-3 |

No P2 theorem needs a "conditional on contract row X ([I], assert pending)" clause.

## 6. Estimates for the long push

| Item | Lines |
|---|---|
| **P1:** `runMajor` body (with `restoStep` reuse) | ≈350 |
| **P1:** `runMajor_cases` (graph lemma, both directions) | ≈300 |
| **P1:** transcription lemmas, 26 constructors + restoration shell, ≈15-20 each | ≈550 |
| **P1:** exhaustiveness (`Label.all`, push-site injectivity, outcome-arm coverage, the QP-14 `accept_has_step`) | ≈150 |
| **P1:** mirror invariant `fs.isSome ↔ funnel.full` and "at most one mutating verdict commits" (FH:227-235) | ≈250 |
| **P1:** rule 5 consistency model (all-failure run, a commit run, a resume) | ≈250 |
| **P1 long-push total** | **≈1,850** |
| **P2 total** | **≈1,310** |
| **P1 + P2 still to write** | **≈3,160** |

The 1,768 lines already written are about half docstrings.

### P1 long-push status (2026-12-16, REVIEWED 2026-12-16 (independent review @ d1741ec25 and dc1f9c46c; checked @ 0c1ffb925))

Done, each stage green with its audits: `runMajor` (`SqpDriverRun.lean`); `runMajor_cases`,
`runMajor_sound`, `runMajor_complete`, `accept_has_step` (`SqpDriverCases.lean`); the 26
transcription lemmas and the restoration shell (`SqpDriverTranscription.lean`); exhaustiveness,
the mirror invariant and "at most one mutating verdict commits" (`SqpDriverInvariants.lean`);
the rule-5 consistency model (`SqpDriverModel.lean`). Corrections 8-10 below. P2 is not started.

## 7. Corrections found while writing P1

Status of the P1 items below: **REVIEWED 2026-12-16 (independent review @ d1741ec25 and
dc1f9c46c; checked @ 0c1ffb925).**

These are recorded in `contracts/README.md`, corrections 9-14:

1. **Labels `kf`.** The S:9625 `kf` is the S:9606 measurement. The P5 re-measure runs after it.
2. **RS-3 scope.** A refusal of the all-rows continuation follows an admission. The model's
   `refused` carries a state. (Superseded by correction 33, reviewed 2026-12-16: that refusal is
   unreachable in the code, and `restoStep` no longer has it.)
3. **Design §1.5.f, slack-reset gate.** It also needs `ev_trial.all_finite`, the wrapper, and
   `ev_reset.all_finite`.
4. **Design §2.2, B2 hazard.** It applies to the failure-step context too: `f_old` is post-B2,
   `h_old` pre-B2.
5. **Design §1.5.g C1.** The commit also sets `have_seed := true`.
6. **Design §1.5.d E1 vs F2.** E1 increments `qpFail` with no replay check and does not update
   `fp`; F2 does both (S:11194 vs S:11438-11447). The design rows are right; this note pins the
   difference so the transcription lemmas do not merge them.
7. **Design §1.5.h.** `excursion_h_in` (RS-7's `h_in`) is `h(st.ev)` at entry, after any B2
   move (S:7489), not the measured `row.violation_l1`.

No correction changes a P2 statement's truth relative to the design's verdicts. Each one only
fixes how the model transcribes the code.

Found in the P1 long push (2026-12-16):

8. **The mirror invariant needs `funnel.full = false` at the start, and `Init` does not say it.**
   As written, "`fs.isSome ↔ funnel.full` on every reachable state" is false of the model.
   LOGICAL COUNTERMODEL: any `s₀` with `Init cfg s₀` and `s₀.funnel.full = true` (Init constrains
   `fs = none` but not the funnel's mode); `s₀` is reachable from itself, and there
   `fs.isSome = false` while `funnel.full = true`. It cannot happen in shipped code: a fresh
   `FunnelStrategy` has `full_step_ = false` (FH:472). The statement was NOT changed:
   `mirror_reach` (`SqpDriverInvariants`) carries `hfull : s₀.funnel.full = false` as a named
   hypothesis, and `mirror_step` proves the step preservation (with the companion
   `fs.isSome → started`, needed because the first-major seed's warm re-base clears `full`).
   Open choice: either add `s.funnel.full = false` to `Init` (it is [R] at FH:472) or keep the
   hypothesis.
   **RESOLVED by (A), decided 2026-12-16.** `Init` now has the conjunct
   `s.funnel.full = false`, and `mirror_reach` no longer takes `hfull`. The anchor is construction,
   not `reset`: S:4473-4477 builds one fresh strategy per `solve()` (default
   `std::make_unique<FunnelStrategy>()`), and FH:472 initialises `full_step_ = false`;
   `FunnelStrategy::reset()` (FC:20-31 at `ef0cc6796`) did NOT clear `full_step_` (recorded as a code item
   records). Scope, stated in `Init`'s docstring: the default strategy, and a caller-supplied
   `make_strategy` only if it returns a fresh `FunnelStrategy`. Lines verified at `ef0cc6796`.
   **Code item CLOSED (2026-12-17, re-pin to `907091f84`).** Since `5b7da3e57`
   `FunnelStrategy::reset()` clears `full_step_` and the last reject cause (FC:31-34). `Init`'s
   docstring says so. The `Init` conjunct and `mirror_reach` are unchanged; the conjunct still
   rests on construction (S:4473-4477, FH:472). The model's `FunnelSt.reset` now sets
   `full := false` as well, a definition change with no statement change (`contracts/README.md`
   correction 36).
9. **`runMajor` needed one more answer.** The two rollback leaves take a free best `b` (the
   `mb_before` swap, S:9593-9596). For `runMajor` to be a function of its answers, `Ans` gains
   `rbBest`; the `Major` constructors are unchanged (they keep `b` free), and
   `runMajor_complete` instantiates `rbBest := b`. Definition change only; no statement moves.
10. **`runMajor_cases` assumes QP-14, as §3 foresaw**, and the restoration answers are admitted
    path-aware (`RestoAnsOk`: the `Sub` oracle at the path's request only, exactly as `Resto`).
    The converse direction (`runMajor_complete`) needs no contract row.

P1 review fix round, 2026-12-16 (decisions on the review of `d1741ec25`; recorded in
`contracts/README.md` corrections 18-23; P1 stayed UNREVIEWED until the scoped re-review; it is
now REVIEWED 2026-12-16 (independent review @ d1741ec25 and dc1f9c46c; checked @ 0c1ffb925)):

11. **P1 review fix round 2026-12-16, finding 1.** The QP oracle now takes the post-build,
    PRE-dispatch state (`preDispS`), so it sees the pending rung the dispatch reads (S:10424-10427,
    S:7059) before the S:10537 clear. `O.lad` takes the same input (the IPQP fallback's report is
    produced inside the dispatch); `O.soc` keeps `dispS` (S:11706-11722 runs after the clear).
    Lemmas `qpIn_pending`, `ansOk_qp_pending`.
12. **P1 review fix round 2026-12-16, finding 2.** `exitState` writes `atStart := false` on a kept
    restored point (S:8663); the no-worse revert restores the entry value (S:8886), which the
    model writes as "unchanged". Stop case: a stopped phase returns the entry point through
    `return_entry_point` (S:8468-8481, stash S:7446-7452) on both exits (S:8508-8509,
    S:8894-8895), so `keep`'s `stopped = false` was right; the non-finite exit's `λ := 0` is now
    skipped when stopped (the stash restore undoes it).
13. **P1 review fix round 2026-12-16, finding 3.** Exceptions are OUT OF SCOPE. The claim is now
    "every normal-return behaviour of the code is a model behaviour"; `FinishArm` has no exception
    arm and `Major` no exception constructor (none is added). Exclusions, listed in the
    `SqpDriver.lean` header: callback throws (S:9038-9041, ENV-9), uncaught evaluation throws
    (EV-5, EV-6), the sub-solve's rethrow (RS-14), QP throws (QP-11, QP-14's size case), the
    probe's malformed call (SO-9), all unwinding through `record_interrupted_solve`
    (S:12113-12123).
14. **P1 review fix round 2026-12-16, finding 5.** `commit_width` ties its answers to the leaf:
    `∃ a, AnsOk ∧ (guard ∧ leaf equation from a ∧ installed funnel ∧ (τ' = τ ∨ (acceptH ∧
    τ' = upd ctx τ)))`, with `ctx = f1Ctx …` for `FAILURE_STEP` and `(vOut …).ctx` for `ACCEPT`.
15. **P1 review fix round 2026-12-16, finding 6.** The `/START` sub-label of T1 and T6 reads the
    state's `atStart` (`at_start_point(st)` is `st.at_start`, S:13389): `s.atStart` at S:9632,
    the post-build state's at S:10378. `Ans.atStartPt` is removed.
16. **P1 review fix round 2026-12-16, finding 4.** The rule-5 consistency model is rebuilt as a
    CONTRACT-LEVEL witness on a realizable problem: one equality row, `f(x) = (1 - 2x)²`,
    `c(x) = 1 - x`, run `x = 0, 0, ½, ¾` with `h = 1, 1, ½, ¼`, every evaluation at its own point
    (`cm_at_points`), every QP step inside its radius (`cm_step_fit`); the resume is RS-7's
    reduction resume.

Found in the P2 push (2026-12-16; reviewed 2026-12-16; recorded in `contracts/README.md` corrections 24-25):

17. **`IsLeafRun` is unsatisfiable; three P2-B statements are vacuous.** No infinite run of
    continuing majors exists in the model (`isLeafRun_impossible`: the budget clock `iter` rises at
    every continuing major, every continuing leaf but `ROLLBACK/MEASURE` needs `iter < maxIter`,
    and two `ROLLBACK/MEASURE` never follow each other). LOGICAL COUNTERMODEL class.
    The nearest non-vacuous forms are the prefix forms `book_isSolveRun_prefix`,
    `resume_count_le_max_prefix`, `accept_between_resumes_prefix` (`SqpDriverBookPrefix`).
    Superseded in part by item 19: the three vacuous statements are retired.
18. **`stay_run_bounded` (decided 2026-12-16).** The bound is in the statement,
    `N ≤ 5·(⌈log₂(Δeff/Δmin)⌉₊ + 2)` with `Δeff = effRadius cfg (seq 0).Δ`, derived from
    `stay_run_bounded_sharp`, `N ≤ 4·(⌊log₂(Δeff/Δmin)⌋₊ + [Δ₀ = ⊤]) + 3`. The proof does not use
    the lexicographic measure of §4 but the potential `k + 4·budget(Δ_k) ≤ 4·budget(Δ_0) +
    |rungs_k ∖ {shrink}|` (`halvingBudget`, `stay_step`). No statement is false.

Decision on correction 24 (2026-12-16; reviewed 2026-12-16; recorded in `contracts/README.md`
correction 26):

19. **The vacuous `IsLeafRun` statements are RETIRED; the prefix forms are approved.** A true but
    vacuous theorem in the axiom list reads as evidence it is not. `book_isSolveRun`,
    `resume_count_le_max_model` and `accept_between_resumes_model` are DELETED (with their audit
    entries; they had no helper of their own). The APPROVED P2-B run statements are
    `book_isSolveRun_prefix`, `resume_count_le_max_prefix`, `accept_between_resumes_prefix`
    (§4 now shows them). `isLeafRun_impossible` stays, restated for what it is: under the model no
    solve has infinitely many continuing majors, because `iter` rises at every continuing major
    and `maxIter` binds. New `cont_run_length_le`: a run of `n` continuing majors from `seq 0` has
    `n ≤ maxIter - (seq 0).iter + 1`, so at most `maxIter + 1` from an initial state.
    `ROLLBACK/MEASURE` raises `iter` like every continuing major (`cont_iter`), but skips the exit
    test and consumes the armed snapshot, so it supplies the `+1` once and never twice in a row.
    `isLeafRun_impossible` is now its corollary. `IsLeafRun` moved from `SqpDriver.lean` §16 to
    `SqpDriverBookPrefix`, unchanged, next to its only use.
    **Infinite-sequence audit** of every theorem in the `SqpDriver*` modules (P1 and P2) whose
    hypotheses range over `ℕ → DState`, `ℕ → Leaf` or `∀ k`:
    - `isLeafRun_impossible`: concludes `¬ IsLeafRun`, so no satisfiability question arises.
    - `book_isSolveRun_prefix`, `resume_count_le_max_prefix`: prefix-only, satisfiable (`p2_book_prefix`).
    - `accept_between_resumes_prefix`: prefix-only (`∀ k ≤ k₂`); NOT WITNESSED (needs two
      resumes), a disclosed gap. (Witnessed since item 21: `p2_accept_between`.)
    - `cont_run_length_le`: prefix-only, satisfiable (`p2_run_length`).
    - `stay_run_bounded_sharp`, `stay_run_bounded`: quantify over `N` with a prefix hypothesis
      (`∀ k < N`), satisfiable (`p2_stay`, `N = 2`).
    - `se1_request_or_floorExit`: takes `seq`, `leaf : ℕ → …`, but `hroute` constrains only the X1
      prefix and the first major after it and `hlink` only X1 majors, so it is satisfiable.
      Witnesses: `p2_se1` (request) and the new `p2_se1_floorExit` (floor exit).
    - P1 modules (`SqpDriver`, `SqpDriverModel`, `SqpDriverRun`, `SqpDriverCases`,
      `SqpDriverInvariants`, `SqpDriverTranscription`): no theorem takes an infinite-sequence
      hypothesis. The only `∀` hypotheses there range over the four rungs.
    No other vacuous hypothesis set found. New witness: a `FLOOR_EXIT_REJECT` route on `cmCfgT`
    from `x = 1` (`cmU0`, `cmU_major0`, `cmU_majorX`, `p2_floorExit`, `p2_se1_floorExit`),
    DEGENERATE in its QP readings: at `x = 1` the linearised row forces `p = 0`, and `pred = 0` is
    recorded. A stay run with a halving AND a shrink rung is not witnessed: on `cmCfgT` the first
    halving lands at `Δmax`, already at the floor, so it needs another configuration.

P2 review fix round (review of `90726562e`; 2026-12-16; reviewed 2026-12-16; recorded in
`contracts/README.md` corrections 27-29):

20. **Finding 1: the stay set omitted Z0.** `EQB_HANDOFF_ZERO` (S:11598-11608) continues without
    moving `x`, `Δ`, the funnel or `rej`/`counted`, so it is a stay leaf, and the model let it
    repeat: its reading `a.eqbOn` and its written basis `a.eqbZ` were answers tied to nothing
    (`O.eqb` is declared but `AnsOk` never consults it). Z0 also CLEARS the rung set: `optState`
    (S:11531-11534) runs before the Z0 test (S:11602), so after a Z0 the rung budget restarts. Code
    facts at the pin: the only write of `eqb.on := true` is the solve start S:6302; the in-loop
    writes (S:4781, 4791, 4802, via S:10263-10301, 11002-11006, 11603) write `false`. New contract
    row EQ-9 (`equality-basis.md`), entered as the conformance `EqbConform` of a major's answers
    through a projection `on : σ.Eqb → Bool`, and `MajorEqb` (a major realized by conforming
    admitted answers through `runMajor`). Proved: `eqb_on_step`, `z0_at_most_once` (at most one
    Z0 along any conforming run), `stay_run_bounded_count` (`N ≤ 4·(A + Z) + 3`, no conformance),
    and the RESTATED `stay_run_bounded_sharp` (`N ≤ 4·A + 7`) and `stay_run_bounded`
    (`N ≤ 5·(⌈log₂(Δeff/Δmin)⌉₊ + 3)`), both over `MajorEqb` runs with QP-14. `cmSig`'s equality
    basis is now `Bool` (witness change only). Satisfiable: `p2_z0_once`, `p2_stay_z0`.
21. **Finding 2: the witness headline was false.** `SqpDriverP2Model` and the README claimed every
    non-vacuous P2 theorem was applied to a witness while `accept_between_resumes_prefix` and
    `entries_counts_admissions` were not. Now applied: an exited floor restoration on `cmCfgS`
    (`p2_entries_exited`) and a five-major run with a second resume after a commit
    (`p2_accept_between`); also applied, so that the headline is exact: `rejectShrink_rungs`,
    `radius_ge_min_init/step/term`, `shrunk_ge_of_not_floor`, `major_radius`, `subCfg_valid`.
    The headline now reads: every theorem named in the P2 README rows is applied, except the
    refutation `isLeafRun_impossible`.
22. **Finding 6: the SE-1 request witness was degenerate.** T1' (`cmAF`, `p = -1/64` at `x = 0`)
    is not the linearised QP's answer (`1 - p = 0` needs `p = 1`, which the radius `1/64`
    excludes). `p2_se1` now uses the route of `cmCfgS` (`Δmax = 1`, `Δmin = ¾`), whose request
    major takes the linearised step `p = 1` at the floor; T1' stays as `p2_reject`'s witness,
    labelled DEGENERATE.

## 8. P2 status and the statement → theorem map (2026-12-16, reviewed 2026-12-16)

All P2 items of §4 are proved, each stage green with its audits (insertions only in
`globalization-axioms.txt`, apart from the three entries item 19 retires; `axioms.txt` and
`qp-kernel-axioms.txt` unchanged). P3-P5 stay HELD. The P2 review fix round (items 20-22) appends
51 entries and retires none; `stay_run_bounded_sharp`, `stay_run_bounded`, `p2_stay`, `p2_se1`
and `cmT_stayRun` keep their names with restated statements.

| §4 item | Approved statement | Theorem (module) |
|---|---|---|
| shared frames | — | `PFrame`, `*_frame`, `*_rungs`, `*_rollback`, `takeRung_fields`, `chooseRung_fresh`, `restoStep_Δ`, `restoStep_book` (`SqpDriverFrames`) |
| P2-R | `shrunk_ge_of_not_floor`, `radius_ge_min_init/step/term/reach`, `subCfg_valid` | same names (`SqpDriverRadiusBook`); census `major_radius` |
| P2-B | `book_step`, `entries_le_max_reach`, `entries_counts_admissions`; the run statements `book_isSolveRun_prefix`, `resume_count_le_max_prefix`, `accept_between_resumes_prefix` (approved by item 19; the `IsLeafRun` forms `book_isSolveRun`, `resume_count_le_max_model`, `accept_between_resumes_model` are RETIRED) | `book_step`, `entries_le_max_reach`, `entries_counts_admissions` (`SqpDriverRadiusBook`); the prefix forms, `isLeafRun_impossible` and `cont_run_length_le` (items 17, 19) (`SqpDriverBookPrefix`) |
| P2-SE1 | `rejectShrink_frame`, `reject_floor_split`, `se1_request_or_floorExit` | same names, plus the companion `rejectShrink_rungs` (`SqpDriverStay`); `se1_request_or_floorExit` is a CONDITIONAL SCHEMA (`hroute` empirical, oracle-dependent) |
| P2-ST2 | `rung_fresh`, `rung_at_floor`, `stay_run_bounded` (restated, item 20) | same names, via `rung_step`, `stay_step`, `halvingBudget_shrunk`, `eqbHandoffZero_frame`, `stay_run_bounded_count`, `z0_at_most_once` (EQ-9: `EqbConform`, `MajorEqb`, `eqb_on_step`) and `stay_run_bounded_sharp` (items 18, 20) (`SqpDriverStay`) |
| P2-R2 | `rollback_armed_only_by_commit`, `rollback_some_started`, `rollback_retracts_first` | same names, via `cont_rollback`, `toF_retract`, `preludeState_funnel_or_disarmed` (`SqpDriverRollback`) |
| P2-S3 | `rej_reset_commit_resume`, `rollback_rej` | same names (`SqpDriverRollback`) |
| P2-hs | `zero_commit_width_untouched` | same name, via `pipe_zero` (`SqpDriverRollback`) |
| rule 5 | — | `SqpDriverP2Model`: `p2_radius`, `p2_book_step`, `p2_entries`, `p2_book_prefix`, `p2_run_length`, `p2_rej_reset`, `p2_rollback_armed`, `p2_rollback` (`cm_majorRb`, degenerate `kf`), `p2_zero` (`cm_majorZ`, standalone), and on `cmCfgT` (`Δinit = +∞`): `p2_stay` (count form), `p2_rung`, `p2_reject` (T1' DEGENERATE, item 22), and from `cmU0` (`x = 1`; degenerate QP readings) `p2_floorExit`, `p2_se1_floorExit`; Z0 (item 20): `p2_z0_once`, `p2_stay_z0`; on `cmCfgS` (items 21-22): `p2_se1` (non-degenerate request), `p2_entries_exited`, `p2_reject_nondeg`, `p2_radius_parts`; the run extended to five majors: `p2_accept_between`. Every theorem named in the P2 README rows is applied except `isLeafRun_impossible` (a refutation). Unexercised list in its header. |

# IPM driver model — P1 statements (statements-first, for review)

Status: **STATEMENTS PROVED. REVIEWED 2026-12-17.** All 37 live items of §4 were proved on 2026-12-17:
(1)–(12) and (39) in `GlobalizationProofs/IpmDriverModelProofs.lean`, the other twenty in
`GlobalizationProofs/IpmDriverStepProofs.lean` (§4A).
Code pin `907091f84`, the 0.2.1 release candidate (re-anchored 2026-12-17 from `d1b883faf`, itself
re-pinned from `f651ed1f8`; per-item triage in §1A). Every anchor was read with
`git show d1b883faf:<path>` and moved to `907091f84` through the diff; the changed ranges were
re-read there (`../contracts/README.md`, IPM section, "Re-anchor to `907091f84`": no P1 statement
changes). File abbreviations are in `../contracts/README.md` (IPM
section): IS = `src/ipm/ipm_solver.cpp`, IG = `src/ipm/ipm_solver_globalization.cpp`; the paths are
unchanged from `f651ed1f8`. Tags: **[R]** read at the anchor, **[I]** inferred from read code, with
the reasoning given. Papers are cited by equation or section number only: WB06 = Wächter and
Biegler 2006; KLV 2026 = Kiessling, Leyffer and Vanaret 2026.

**Scope at `907091f84`.** As in the six re-pinned contract sheets (commit `9a87bd27a`):
`acceptance_mode ∈ {kFilter, kFunnel}`, every experimental key at its resolved 0.2.1 default, so
`ipm.line_search_alpha_min` and `ipm.monotone_barrier` are on (REG:136, 299). `restoration_mode`,
`watchdog`, `max_second_order_corrections`, `max_extended_backtracks` and the line-search mode stay
free. The keys-off v0.2.0 search is left to the `f651ed1f8` text of this note
(`git show 9a87bd27a:proofs/lean/notes/ipm-driver-p1-statements.md`); there is no second column.

**What the re-pin changes.** Under the key: the ladder runs down to the strategy's minimum step
α_min instead of a fixed count (no `m`); an exhausted ladder is never committed; the second-order
correction runs inside the main ladder after a rejected first trial, and the chain's SOC and
extended links are inert; the tiny step (WB06 §3.9) is taken untested; the filter's clear budget is
the phase's and survives μ-events; the funnel keeps its width at a μ-event and uses KLV 2026's
switching condition (10) and width update (13); a nested phase that returned is not counted against
`max_restoration_entries`. The P1 design (`ipm-driver-transition-design.md`, approved; decided
2026-12-14: P0 and P1 APPROVED, P2–P5 HELD) is unchanged in shape; its IF-1 sharpened target and
its IC-1/F3 exposure are what move (§1B, §4.1).

The `f651ed1f8` signatures and definitions were type-checked, sorry-bodied, in a scratch file
outside the repository. **The restated set below was not type-checked at this re-pin; it was
type-checked on 2026-12-17** (§2A): the §2 definitions compile as
`GlobalizationProofs/IpmDriverModel.lean` and `GlobalizationProofs/IpmDriverStep.lean`
(definitions only, no theorem, no `sorry`), and all 37 §4 signatures type-check with `sorry` bodies
in a scratch file outside the repository. Nothing was proved at that type-check (§4A records
the proofs since).

## 0. What P1 models, and how the conditions apply

- **Modules.** The `f651ed1f8` plan was one module, `GlobalizationProofs/IpmDriverModel.lean`. The
  restated set is larger (§7); the plan is now two: `IpmDriverModel.lean` (definitions §2, the
  acceptance and epoch lemmas, IF-1) and `IpmDriverStep.lean` (the ladder, the cap, the chain, the
  dispatch, the commit census and the witnesses), namespace `GlobalizationProofs.IpmDriver`. They
  import `IpmWatchdog` (the machine `W`/`step`/`reset0` is **reused verbatim**), `IpmFilterBudget`,
  and, for the discharges of §5, `IpmV021Commit`, `IpmV021Soc` and `IpmLineSearchTermination`.
- **Shape.** P1 is the **sub-machine layer**: every object is a **total function** of its state and
  of oracle answers — `accTest`, `ladderGo`/`socGo`/`ladder`, the cap operations, `chainRun`,
  `dispatch` — and the epoch operations on the acceptance state. Nondeterminism lives only in the
  oracle answers (`Rung`, `SocCorr`, the `LadderIn` and `DispIn` bits, the μ-event bit), each
  constrained by a contract sheet (condition 4). Constructors are the arms of these functions plus
  the inductive tags (`Verdict`, `AccEv`, `Acc`, `Exit`, `Chain`, `StepClass`); each carries a label
  (condition 1, `../contracts/ipm-driver-conformance-labels.md`), an anchor and an invalidation line.
- **Exhaustiveness** (condition 3) is match-completeness of those functions; model↔code
  completeness rests on the labels file's census (26 live dispatch code leaves ↔ 32 `StepClass`
  leaves; the rung loop's 3 pre-rung exits and 4 per-rung outcomes; 6 `accTest` returns) plus the
  Linux replay.
- **Exact arithmetic over ℝ**, `WithTop ℝ` for the funnel width's `+∞` sentinel. Every gap is in
  `../contracts/ipm-floating-point.md`. Two are new in scope: the code's acceptance comparisons
  carry the round-off relaxation `lhs − rhs ≤ 10ε|base|` (WB06 §3.10; SA:282-284), which the model
  does not (IFP-12), and α_min's floor and powers are FP (IFP-1, IFP-8).
- **Relation to the design's state record (§1.2).** `AccS` is the design's `AccS` without `opaque`.
  `FBook` is the design's `FilterBook`. `Core` is `SwitchCore` with `θmin/θmax`, `inFeas`, and now
  two init flags, the θ-bound stash, the funnel's keep flag and the filter's pre-stage flag. The
  retraction copy is explicit (`ret`/`τret`). `CapS` replaces `RollS`. `ChainSt` no longer carries
  the acceptance state: no chain link in scope touches it.

## 1. Scope cuts inside P1 (HELD-phase items, not gaps in P1's statements)

- The restoration **iterations** (return tests, the nested return IS:1926-2042, the stall door
  IS:4719-4754) are P2. P1 sees restoration only as reads (`DispIn.active/nestedActive/recentered/
  permitted/cw`, `ChainIn.active/entries/returned`) and as the `AccEv.enter`/`AccEv.resume` events.
- The rollback **trigger** (a failed screen of the committed point, IS:3904-3963) is P2; P1 has the
  cap arithmetic and the `AccEv.retract` event.
- The **stall entry door** (IS:4742-4749) does not pass through the P1 dispatch; `GatedEntersC` is a
  named hypothesis for it until P2 (DP-4).
- **Composition of iterations into a phase trace** is P2. P1's IF-1 is stated over any acceptance
  trace; its iteration-budget form takes the trace cut into iterations (`PerIter`, a named
  hypothesis whose three clauses are the census rows BG-10, DP-4, DP-12). Amended 2026-12-17:
  the BG-10 clause is dropped (no theorem reads it); the two left are DP-4 and DP-12.
- The tiny-step rule's run and the governor's tiny floor (IS:5120-5194, 5645-5657) are P2; P1 reads
  `tinyFloor` and `L.tiny`.

## 1A. Triage of the 41 `f651ed1f8` signatures

UNCHANGED means the proposition is the same, read over the re-transcribed definitions of §2; where
the only textual change is the ladder's or the chain's new argument bundle, the row says so.

| # | `f651ed1f8` name | class | note |
|---|---|---|---|
| 1 | `nres_le_max` | UNCHANGED | `nres` moves only in `filterRegister` (IG:2703-2714), copies, and the zeroing resets; ≤ 5 per context |
| 2 | `clear_only_on_filter_accept` | UNCHANGED | the clear is in `register_accepted_step` only (IG:2706-2710) |
| 3 | `retract_restores_saved` | UNCHANGED | IG:2204-2209, 2737-2749; `prep` sits in `Core` and is not restored, as in the code |
| 4 | `funnel_no_clears` | UNCHANGED | the funnel has no clear |
| 5 | `lazy_wipe_after_testless_episode` | RESTATED | F-2 still wipes the filter's LIST but keeps its clear budget; the funnel re-derives `max(100, 1.25θ₀)` unless its keep flag is set |
| 6 | `funnel_inf_stash_persists` | RESTATED | F-3's μ-event route is closed (a μ-event keeps a finite width, IG:2391-2394); the route left is an entry before the phase's first test |
| 7 | `enter_logic_error_iff` | UNCHANGED | IG:2493-2497, 2803-2807 |
| 8 | `resume_logic_error_iff` | UNCHANGED | IG:2521-2525, 2851-2855 |
| 9 | `enters_le_budget` | RESTATED | **`nEnter ≤ Mr` is FALSE for the nested strategy** (IRS:119-123; IS:2041); restated on the counted entries, with the iteration-budget bound and the falsity witness |
| 10 | `if1_clears_le` | RESTATED | `≤ 5·(1 + E_f) + R`: μ-events no longer open a clear epoch |
| 11 | `if1_sharpened` | RESTATED | **`5·(1 + E_μ + Mr) + R` is FALSE for the nested strategy**; restated as `5·(1 + T) + T` over the phase's `T` iterations, and `5·(1 + Mr) + R` for the proximal switch |
| 12 | `if1_implies_budget_form` | RESTATED | `m := E_f + R` (the `f651ed1f8` form, with `E_μ`, stays true but describes epochs that no longer exist) |
| 13 | `ladder_trace` | RESTATED | the ladder's events now include the corrected trials' tests and the tiny step's `unchecked` |
| 14 | `ladder_accept_rung` | RESTATED | no `m`: `j = 0`, or `j < 100` with the absolute rung at or above α_min |
| 15 | `ladder_exhaust_alpha` | RESTATED | exhaustion is the α_min exit or the 100-trial bound; the returned α is never committed |
| 16 | `ladder_tested_alphas` | RESTATED | main rungs `(1/d)^i`, `i < 100`, admitted; corrected points at `α = 1` on `soc k` |
| 17 | `ladder_exhaust_disarmed` | UNCHANGED | argument bundle only |
| 18 | `ladder_all_uneval_frame` | RESTATED | the un-evaluable count is the number of rungs tested, not `m` |
| 19 | `soc_needs_judged_rung0` | SUPERSEDED | by `no_soc_after_eval_error` (IpmLineSearchTermination); the SOC arm sits in the judged-reject branch at rung 0 (IG:1313), so the P1 lemma is by construction |
| 20 | `cap_bounds_inv` | UNCHANGED | `capFloor` is now the constant `10⁻¹²` (IS:3699-3702; IFP-2) |
| 21 | `rollback_admitted_after_accept` | RESTATED | admitted iff `(1/d)^(j+1) ≥ 10⁻¹²`; no longer for every accepted rung |
| 22 | `rollback_refused_after_exhaust` | OBSOLETE | no exhaustion commit under the key (IS:5926-5968); merged `Commit` has no `commitFb` |
| 23 | `chain_trace` | OBSOLETE | no chain link makes an acceptance test (IG:1632-1633, 1867-1868); the restated `step_trace` covers the iteration |
| 24 | `chain_never_gives_up` | UNCHANGED | DP-13; argument bundle only |
| 25 | `step_trace` | RESTATED | the iteration's events are the ladder's plus the soft pre-stage's `prep` |
| 26 | `inertia_dispatch_alpha_zero` | UNCHANGED | IS:5758-5809; the new watchdog-cancel leaf has α = 0 too |
| 27 | `lsNone_never_dispatches` | RESTATED | needs `tinyFloor = false` (the tiny-step ending precedes every arm, IS:5732) |
| 28 | `notify_iff_plain_accept` | RESTATED | the in-ladder SOC accept and the tiny step are plain, notified accepts (IS:6127-6135) |
| 29 | `rescue_fed_not_notified` | OBSOLETE | no chain rescue in scope (SOC link inert IG:1632-1633, extended inert IG:1867-1868); the SOC accept is a ladder accept (SC-7), and merged `CommitS.socF/socH` are unlabelled commits |
| 30 | `armed_after_commit` | RESTATED | armed ⇔ a strategy accept or an in-ladder SOC accept; `extAccept` is gone |
| 31 | `commit_alpha_cases` | RESTATED | no exhaustion arm; new tiny arm; the watchdog's relaxed commits take α = 1 |
| 32 | `exhaust_commit_untested_ext0` | OBSOLETE | no exhaustion commit (IS:5926-5968); merged `Commit` (no `commitFb`), `commit_none_ref` |
| 33 | `exhaust_commit_tested_rejected` | OBSOLETE | same; extended backtracking is inert (IG:1867-1868) |
| 34 | `exhaust_commit_m0` | OBSOLETE | no `m` and no exhaustion commit under the key (IG:1189-1190, 1220-1222) |
| 35 | `wd_commit_untested` | RESTATED | renamed `wd_commit_first_trial`: the relaxed commit now takes the first trial, which was tested and rejected (IS:5969-5980) |
| 36 | `fallback_commit_no_uneval` | RESTATED | the watchdog's commits only |
| 37 | `exhaust_needs_refusal` | RESTATED | renamed `ls_failure_needs_refusal`: what needs a refusal is now the line-search failure exit (no commit), and for the nested strategy only after the soft budget |
| 38 | `chain_entry_needs_exhaustion` | RESTATED | the soft step is no longer gated by `entry_permitted` (IG:2135-2137); the switch and the escalation are |
| 39 | `phantom_register_breaks_membership` | UNCHANGED | the statement holds over the published width update; the witness data change (§6) |
| 40 | `consistency_default_exhaust` | RESTATED | renamed `consistency_default_v021`: witnesses at the 0.2.1 defaults |
| 41 | `consistency_ext_exhaust` | OBSOLETE | extended backtracking is inert under the key (IG:1867-1868) |

**Totals: 11 UNCHANGED, 22 RESTATED, 7 OBSOLETE, 1 SUPERSEDED.** The 22 restated items give 26
theorems (items 9 and 11 give three each); with the 11 unchanged, the live set is **37 theorems**.

## 1B. What bounds the quantities that depended on the number of entries

Stated plainly, at `907091f84` (as at `d1b883faf`), in scope:

- **Restoration entries per phase.** For the **nested** strategy the entry guard counts
  `entries − returned` against `max_restoration_entries` (IRS:119-123; `note_returned` at the
  nested return, IS:2041; both counters zeroed only at the phase boundary, IG:3295-3296). A phase
  that returned is free. So **the number of nested entries per phase is bounded only by the
  iteration budget** (one entry per loop pass at most, DP-4; the loop is IS:3832,
  `effective_max_iters_`). Only the entries that did not return are bounded by `Mr`. For the
  **proximal** switch every entry counts and `nEnter ≤ Mr` still holds. The P0 statement
  `enters_le_budget : nEnter ≤ Mr` is **false** for the nested strategy.
- **Nested returns per phase.** `nRet ≤ nEnter ≤ T` (iteration budget); nothing tighter.
- **Filter clears per phase (IF-1).** The clear budget `n_filter_resets_` is the phase's: a μ-event
  keeps it (`reset_keeps_phase_state()`, SA:213-215; IG:2573-2575, 2592-2593; `θinit` survives the
  μ-event's `reset()`, IG:2193-2194, because the bounds are fixed under the key, IS:1284). Each entry
  starts a fresh budget for the feasibility episode (the stash clears `θinit`, SA:186-191, so the
  entry's `reset()` zeroes the count), and the resume puts the outer count back (IG:2877). So clears
  per phase are at most `5·(1 + E_f) + R` — and since `E_f` (entries) and `R` (retractions) are each
  at most one per iteration, **at most `5·(1 + T) + T` with `T` the phase's iterations**. The P0
  bound `5·(1 + E_μ + Mr) + R` is **false** for the nested strategy (unboundedly many returned
  episodes, each with a fresh budget of 5). For the proximal switch it is `5·(1 + Mr) + R`.
- **`IpmFilterBudget`'s `m`** (epochs) is `E_f + R`, bounded by `2T`; `clears_eventually_stop`
  needs a finite phase, which the iteration budget gives.
- **Soft pre-stages per phase.** At most `kMaxSoftRestoIters = 10` soft steps in a row (FSR:27,
  IG:2135), but the counter is zeroed by every notified accept (FSR:141-144) and at every entry and
  exit (IS:1830, 1919): the number of pre-stages per phase is bounded only by the iteration budget.
- **μ-reductions per solve** (`notes/ipm-driver-v021-statements.md` (a), A7): the resets include
  every nested entry and return, so the count is bounded only through the iteration budget.

No hypothesis bounding the number of entries is introduced: every bound above reads the iteration
count, through `PerIter` (§2.3), whose clauses are the code facts "at most one μ-reset, one entry
and one retraction per loop pass". (Amended 2026-12-17: the μ-reset clause is dropped from
`PerIter`; no theorem reads it.)

## 2. Definitions (restated; type-checked 2026-12-17, §2A)

### 2.0 Kept verbatim from the `f651ed1f8` text

`Meas`, `Meas.φ`, `Entry`, `filterAcceptable`, `filterAugment`, `FBook`, `FBook.empty`, `AccMode`,
`RestoMode`, `AccS` (constructors `filter (c) (live stash ret)` and `funnel (c) (τ τstash τret)`),
`AccS.core`, `AccS.withCore`, `wscale`, `wconv`, `TestIn`, `Cause`, `Verdict`, `Verdict.isAcc`,
`armijo`, `accToCurrent`, `member`, `hprog`, `noteRej`, `save`, `filterRegister`, `retractOp`,
`CapS`, `capCommit`, `capClean`, `capRollback`, `Action`, `Depth`, `Chain`, `chainShape`. Their
anchors move: FA:46-63 (membership, margins), IG:2625-2671 (acceptable-to-current, membership,
H-progress), IG:2673-2693 (`noteRej`), IG:2703-2730 (`filterRegister`; its `h` argument is now the
A-7 verdict, below), IG:2737-2749 (`save`/restore), IG:2204-2209 (`retractOp`), IS:6374-6388
(`capCommit`), IS:3932-3939 (`capClean`), IS:3940-3963 (`capRollback`), IS:1339-1370 (`chainShape`).
The constants `kThetaMinFact` (SA:27), `kThetaMaxFact` (SA:31), `kSwDelta`/`kSPhi`/`kSTheta`
(SA:17-19), `kEtaPhi` (SA:23), `kGammaTheta`/`kGammaPhi` (FA:17, 20), `kObjMaxInc` (FA:29),
`kResetTrigger`/`kMaxResets` (FA:32, 35), `kBeta`/`kKappa` (FU:20, 23), `kSocDecrease` (ISOC:21),
`kWdT`/`kWdM` (WD:25-26), `kMaxSoft` (FSR:27), `kNearFeas` (IRS:25) keep their values. `kTauBar`,
`kKappaBar` (FU:15, 17) are not read in scope.

### 2.1 Constants, configuration, acceptance state

```lean
namespace IpmDriverP1
open scoped Classical
noncomputable section

def kTauBarPub : ℝ := 100          -- FU:29   (KLV 2026 Table 1)
def kKappaBarPub : ℝ := 1.25       -- FU:30
def kKlvDelta : ℝ := 0.999         -- SA:30   (KLV 2026 (10))
def kAlphaMinFrac : ℝ := 0.05      -- FA:25   (WB06 (23))
def kAlphaMinFloor : ℝ := 1e-12    -- AM:39
def kMaxTrials : ℕ := 100          -- AM:48
def kAlmostFeas : ℝ := 1e-2        -- IRS:33  (nested strategy, key)

/-- `m` (max_line_search_backtracks, OPT:272) is not read in scope (IG:1189-1190, 1220-1222):
dropped. `ext` (OPT:252) is read only by `chainShape` (the link exists, inert, IG:1867-1868). -/
structure Cfg where
  acc : AccMode
  d : ℝ              -- backtrack_divisor (OPT:275; finite, > 1)
  soc : ℕ            -- max_second_order_corrections (OPT:243; default 4)
  ext : ℕ            -- max_extended_backtracks (OPT:252)
  wd : Bool          -- watchdog (OPT:256)
  resto : RestoMode  -- restoration_mode (OPT:231; default nested)
  Mr : ℕ             -- max_restoration_entries (OPT:267; default 2)
  lsNone : Bool      -- line-search mode kNone
  feasTol : ℝ        -- common.feasibility_tol

def Cfg.valid (c : Cfg) : Prop := 1 < c.d ∧ 0 < c.feasTol

/-- `fixed_switching_bounds_` and `restore_switching_bounds_on_return_` are on in scope
(IS:1284, 1286-1290) and are not fields. -/
structure Core where
  init : Bool        -- bounds_initialized_ (SA:310): the subclass's lazy state
  θinit : Bool       -- theta_bounds_initialized_ (SA:313); a μ-event keeps it (IG:2193-2194)
  armed : Bool       -- retraction_armed_ (SA:324)
  θmin : ℝ
  θmax : ℝ
  inFeas : Bool
  θs : Bool × ℝ × ℝ  -- the stashed (θinit, θmin, θmax) (SA:186-191, 320-322)
  keep : Bool        -- funnel keep_width_ (IG:2371-2374, 2391-2394); false for the filter
  prep : Bool        -- filter restoration_start_prepared_ (IG:2815-2820, 2838-2844); false for the funnel
  nr : Bool          -- filter nested_return_test_ (IS:1257-1258): configuration, never written
```

### 2.2 The acceptance test `is_iterate_acceptable` (IG:2266-2361)

```lean
/-- (19), gated (the acceptance test) or ungated (A-7), IG:2221-2249; the funnel's switching is
KLV 2026 (10), no gate (SA:205-217; set with the published width update, FU:127-131). `t.α` is the
ABSOLUTE step `aMax·α` (IG:1288). The round-off relaxation is not modelled (IFP-12). -/
def switching (A : AccS) (t : TestIn) (gate : Bool) : Prop :=
  match A with
  | .filter c _ _ _ => (gate = false ∨ t.cur.θ ≤ c.θmin) ∧ 0 < t.predF ∧
      kSwDelta * t.cur.θ ^ kSTheta < t.α * (t.predF / t.α) ^ kSPhi
  | .funnel _ _ _ _ => 0 < t.predF ∧ kKlvDelta * (t.cur.θ * t.cur.θ) ≤ t.predF / t.α

/-- Lazy init (IG:2283-2292): θ bounds first, then the subclass state. The filter's
`initialize_bounds` (IG:2566-2577) empties the list and keeps the clear budget, because `θinit`
was set just before (SA:213-215); the funnel's (IG:2369-2382) keeps its width once if `keep`. -/
def lazyInit (A : AccS) (θ0 : ℝ) : AccS :=
  let c1 : Core := if A.core.θinit then A.core else
    { A.core with θinit := true, θmin := kThetaMinFact * max 1 θ0, θmax := kThetaMaxFact * max 1 θ0 }
  if A.core.init then A.withCore c1 else
  let c : Core := { c1 with init := true, keep := false }
  match A with
  | .filter _ l s r => .filter c { l with F := [], succ := 0, lastF := false } s r
  | .funnel oc τ ts tr =>
      .funnel c (if oc.keep then τ else ((max kTauBarPub (kKappaBarPub * θ0) : ℝ) : WithTop ℝ)) ts tr

/-- `register_accepted_step`, then `retraction_armed_ := true`. `h` = the H branch (the funnel's
width moves only there, IG:2430-2437, KLV 2026 (13)); `aug` = augment (the filter: H and not A-7,
IG:2726-2730). The filter's register also ends a pre-stage (`prep := false`, IG:2717). -/
def registerArm (A : AccS) (t : TestIn) (h aug : Bool) : AccS × Bool :=
  match A with
  | .filter c l s r =>
      let p := filterRegister l t.cur aug
      (.filter { c with armed := true, prep := false } p.1 s r, p.2)
  | .funnel c τ ts tr =>
      (.funnel { c with armed := true } (if h then wconv kKappa τ t.trial.θ else τ) ts tr, false)

/-- **The acceptance test**, transcribed (IG:2266-2361). -/
def accTest (A : AccS) (t : TestIn) : Verdict × AccS × Bool :=
  let A0 := A.withCore { A.core with armed := false }                       -- IG:2275
  let A1 := lazyInit A0 t.cur.θ                                             -- IG:2283-2292
  if A1.core.θmax < t.trial.θ then (.rej .ceiling, A1, false)               -- IG:2297-2300
  else if ¬ member A1 t then                                                -- IG:2304-2318
    let spec : Bool := decide (if switching A1 t true then armijo t else hprog A1 t)
    (.rej .membership, noteRej A1 .membership spec, false)
  else if switching A1 t true then                                          -- IG:2321-2336
    if armijo t then let p := registerArm (save A1) t false false; (.accF, p.1, p.2)
    else (.rej .armijo, noteRej A1 .armijo false, false)
  else if hprog A1 t then                                                   -- IG:2340-2360
    let aug : Bool := decide (¬ (switching A1 t false ∧ armijo t))          -- A-7, IG:2352-2356
    let p := registerArm (save A1) t true aug; (.accH, p.1, p.2)
  else (.rej .hprog, noteRej A1 .hprog false, false)
```

### 2.3 Epoch operations, the event alphabet, and the trace hypotheses

```lean
/-- `reset()` (IG:2191-2197) + `reset_bounds` (IG:2579-2609 filter; IG:2384-2407 funnel). `ph` is
the funnel's `phase_reset_` (a phase start or an entry). `θinit` is kept (fixed bounds), so the
filter keeps its clear budget iff `θinit`. -/
def resetCore (ph : Bool) (A : AccS) : AccS :=
  let c : Core := { A.core with init := false, armed := false }
  match A with
  | .filter oc l s r =>
      .filter { c with prep := false } ⟨[], 0, if oc.θinit then l.nres else 0, false⟩
        (if oc.inFeas then s else FBook.empty) r
  | .funnel oc τ ts tr =>
      if ¬ ph ∧ τ ≠ ⊤ then .funnel { c with keep := true } τ ts tr
      else .funnel { c with keep := false } ⊤ (if oc.inFeas then ts else ⊤) tr

def resetOp (A : AccS) : AccS := resetCore false A                -- a μ-event (IS:5282, 5290)
def resetPhaseOp (A : AccS) : AccS :=                              -- reset_phase (IS:8454; IG:2199-2202, 2482-2486)
  resetCore true (A.withCore { A.core with θinit := false })

/-- `notify_switch_to_feasibility` (IG:2797-2836 filter; IG:2488-2514 funnel); `none` = the
`logic_error`. The filter skips the entry augmentation after a pre-stage (IG:2815-2820). -/
def enterOp (A : AccS) (e : Meas) : Option AccS :=
  if A.core.inFeas then none else
  let st (c : Core) : Core :=
    { c with θs := (c.θinit, c.θmin, c.θmax), θinit := false, inFeas := true }
  match A with
  | .filter c l _ r =>
      let l' : FBook := if c.prep then l else { l with F := filterAugment l.F e.φ e.θ }
      some (resetCore true (.filter (st { c with prep := false }) l' l' r))
  | .funnel c τ _ tr => some (resetCore true (.funnel (st c) τ τ tr))

/-- `notify_switch_to_optimality` (IG:2846-2889 filter; IG:2516-2542 funnel). `init` is NOT
touched; θ bounds come back from the stash (SA:197-203). The nested strategy's filter adds no exit
pair, on any route (IG:2884-2885). -/
def resumeOp (A : AccS) (x : Meas) : Option AccS :=
  if ¬ A.core.inFeas then none else
  let c : Core := { A.core with inFeas := false, armed := false, θinit := A.core.θs.1,
                                θmin := A.core.θs.2.1, θmax := A.core.θs.2.2 }
  match A with
  | .filter oc _ s r =>
      some (.filter c (if oc.nr then s else { s with F := filterAugment s.F x.φ x.θ }) s r)
  | .funnel _ _ ts tr => some (.funnel c (wconv kKappa ts x.θ) ts tr)

/-- `prepare_restoration_start` (IS:6053 → IG:2838-2844); the funnel's is the no-op (AM:189). -/
def prepOp (A : AccS) (x : Meas) : AccS :=
  match A with
  | .filter c l s r =>
      if c.prep then A else .filter { c with prep := true } { l with F := filterAugment l.F x.φ x.θ } s r
  | A => A

/-- `notify_unchecked_step` (the tiny step, IG:1268 → SA:156). -/
def uncheckedOp (A : AccS) : AccS := A.withCore { A.core with armed := false }

inductive AccEv
  | test (t : TestIn)          -- one is_iterate_acceptable call (main rung or corrected trial)
  | muReset                    -- IS:5282 (nested, deferred) / IS:5290
  | enter (e : Meas)           -- IS:1817 (five doors)
  | resume (x : Meas) (ret : Bool)   -- IS:1918; `ret` = the nested return (IS:2041-2042)
  | retract                    -- IS:3963
  | prep (x : Meas)            -- IS:6053
  | unchecked                  -- IG:1268

def accStep (A : AccS) : AccEv → Option (AccS × ℕ)
  | .test t => let r := accTest A t; some (r.2.1, if r.2.2 then 1 else 0)
  | .muReset => some (resetOp A, 0)
  | .enter e => (enterOp A e).map (fun B => (B, 0))
  | .resume x _ => (resumeOp A x).map (fun B => (B, 0))
  | .retract => some (retractOp A, 0)
  | .prep x => some (prepOp A x, 0)
  | .unchecked => some (uncheckedOp A, 0)

-- `accRun` as at f651ed1f8 (fold of `accStep`, summing the clears).

/-- A phase starts from `reset_phase()` outside the feasibility phase (IS:8454; the teardown
IS:6561 guarantees `¬inFeas`). -/
def PhaseFresh (A : AccS) : Prop := ∃ B, B.core.inFeas = false ∧ A = resetPhaseOp B

-- nMu, nEnter, nRetract as at f651ed1f8; and
def AccEv.isRet : AccEv → Bool | .resume _ true => true | _ => false
def nRet (es : List AccEv) : ℕ := (es.filter AccEv.isRet).length

/-- Every `enter` is preceded by a permitting budget check on the COUNTED entries: for the nested
strategy `entries − returned` (IRS:119-123, key), otherwise `entries` (DP-1, DP-3, DP-4). -/
def GatedEntersC (nested : Bool) (Mr : ℕ) (es : List AccEv) : Prop :=
  ∀ k (hk : k < es.length), (es.get ⟨k, hk⟩).isEnter = true →
    (if nested then nEnter (es.take k) - nRet (es.take k) else nEnter (es.take k)) < Mr

/-- The phase's trace cut into its iterations (loop passes, IS:3832). At most one entry (DP-4:
each door ends the dispatch, the stall door `continue`s), one retraction (DP-12: the rollback runs
once, `rollback_valid := false`, IS:3950-3963). A named hypothesis until P2 composes iterations.
Amended 2026-12-17: the clause `nMu s ≤ 1` (BG-10: IS:5282 and IS:5290 are exclusive) is dropped;
no theorem reads it. -/
def PerIter (segs : List (List AccEv)) : Prop :=
  ∀ s ∈ segs, nEnter s ≤ 1 ∧ nRetract s ≤ 1
```

### 2.4 The ladder (IG:1121-1336) with its first-trial SOC (IG:1313-1330, 1639-1848)

```lean
inductive Rung | uneval | judged (trial : Meas)

/-- One correction's oracle answer (KD-9, TE-9, SC-4, SC-6). -/
inductive SocCorr
  | nonfiniteDir                          -- IG:1748-1749
  | dir (trial : Rung) (accumOk : Bool)   -- the ONE corrected trial; the accumulation (IG:1820-1826)

inductive DirTag | main | soc (k : ℕ)
  deriving DecidableEq

inductive Acc                             -- what the ladder accepted
  | main (j : ℕ) (v : Verdict)            -- rung j (IG:1287-1291)
  | soc (k : ℕ) (v : Verdict)             -- correction k (IG:1324-1328)
  | tiny                                  -- the tiny step (IG:1263-1270)

inductive Exit | accepted | alphaMin | bound
  deriving DecidableEq

structure LadderIn where
  cur : Meas       -- IG:1157-1166
  dd : ℝ           -- the slope on the FTB-scaled (capped) direction (IG:1177-1179)
  aMax : ℝ         -- ladder_primal_fraction_ (IG:1093; IS:5588); also SOC's α_{k,0} (IG:1726)
  tiny : Bool      -- ctx.tiny_step_ (IS:5563-5573)
  socOn : Bool     -- the first-trial SOC is wired and may act (IG:1313-1314, 1654-1655; SC-1)
  θc : ℝ           -- SOC's trigger θ, ‖RHS.tail(ncons)‖₁ (IG:1668-1672)
  socSeedOk : Bool -- IG:1696-1705
  socCorr : ℕ → SocCorr
  capped : Bool    -- step_cap < 1: the capped path (IS:5574-5595), outside compute_step, so no
                   -- first-trial SOC is wired (IG:1106-1111; SC-1, KD-8). Added 2026-12-17 (review
                   -- fix round); read only by `StepIn.wf`.

structure LadderRes where
  acc : Option Acc
  A : AccS
  α : ℝ                                 -- the returned alpha (relative)
  rungs : ℕ                             -- rungs_tested (IG:1238)
  αmin : ℝ                              -- report.alpha_min (0 until computed, IG:1227-1228)
  exit : Option Exit                    -- none only if the fuel ran out (unreachable, §4)
  firstRej : Option ℕ
  θFirstRej : Option ℝ
  uneval : ℕ                            -- log entries: rungs, SOC seed, corrected trials, accumulations
  clears : ℕ
  tested : List (DirTag × ℝ × Verdict)  -- (direction, relative α, verdict) per test
  events : List AccEv                   -- the acceptance events, in order

def LadderRes.start (A : AccS) : LadderRes := ⟨none, A, 1, 0, 0, none, none, none, 0, 0, [], []⟩

/-- `minimum_step_length` (IG:2550-2564 filter, WB06 (23); FU:147-151 funnel), read after rung 0. -/
def alphaMin (A : AccS) (cur : Meas) (sl : ℝ) : ℝ :=
  match A with
  | .funnel _ _ _ _ => kAlphaMinFloor
  | .filter c _ _ _ =>
    let θmin := if c.θinit then c.θmin else kThetaMinFact * max 1 cur.θ
    let a0 : ℝ :=
      if sl < 0 then
        let a1 := min kGammaTheta (kGammaPhi * cur.θ / (-sl))
        if cur.θ ≤ θmin then min a1 (kSwDelta * cur.θ ^ kSTheta / (-sl) ^ kSPhi) else a1
      else kGammaTheta
    max (kAlphaMinFrac * a0) kAlphaMinFloor

/-- The correction loop (IG:1738-1835; ISOC:72-77, 108-123). Correction `k` tests ONE point at the
reference step `aMax` and slope `sl` (IG:1204-1210, 1723-1736, 1792-1801). Fuel = `max_soc`. -/
def socGo (L : LadderIn) (sl : ℝ) : ℕ → ℕ → ℝ → LadderRes → LadderRes
  | 0, _, _, r => r
  | n + 1, k, prev, r =>
    match L.socCorr k with
    | .nonfiniteDir => r
    | .dir .uneval _ => { r with uneval := r.uneval + 1 }                  -- IG:1810-1812
    | .dir (.judged tr) accumOk =>
      let t : TestIn := ⟨L.cur, tr, L.aMax * (-sl), L.aMax⟩                 -- IG:1280, 1288
      let o := accTest r.A t
      let r' := { r with A := o.2.1, tested := r.tested ++ [(.soc k, 1, o.1)],
                         events := r.events ++ [.test t] }
      if o.1.isAcc then
        { r' with acc := some (.soc k o.1), α := 1, exit := some .accepted,
                  clears := r.clears + (if o.2.2 then 1 else 0) }           -- IG:1803-1805
      else if ¬ accumOk then { r' with uneval := r'.uneval + 1 }            -- IG:1820-1826
      else if tr.θ ≤ kSocDecrease * prev then socGo L sl n (k + 1) tr.θ r'  -- ISOC:72-77
      else r'

/-- The rung loop (IG:1218-1332). Fuel `kMaxTrials + 1` suffices: the bound exit fires at j = 100. -/
def ladderGo (cfg : Cfg) (L : LadderIn) (ans : ℕ → Rung) : ℕ → ℕ → ℝ → LadderRes → LadderRes
  | 0, _, _, r => r
  | n + 1, j, α, r =>
    let sl := if 0 < L.aMax then L.dd / L.aMax else L.dd                     -- IG:1211-1214
    let am := if 0 < j ∧ r.αmin = 0 then alphaMin r.A L.cur sl else r.αmin    -- IG:1227-1228
    if 0 < j ∧ L.aMax * α < am then { r with αmin := am, α := α, exit := some .alphaMin }   -- IG:1229-1232
    else if 0 < j ∧ kMaxTrials ≤ j then { r with αmin := am, α := α, exit := some .bound }  -- IG:1233-1236
    else
    let r := { r with αmin := am, rungs := r.rungs + 1 }                       -- IG:1238
    match ans j with
    | .uneval =>                                                               -- IG:1250-1257
        ladderGo cfg L ans n (j + 1) (α / cfg.d)
          { r with α := α / cfg.d, uneval := r.uneval + 1,
                   firstRej := r.firstRej.orElse (fun _ => some j) }
    | .judged tr =>
      if L.tiny ∧ j = 0 then                                                   -- IG:1263-1270
        { r with acc := some .tiny, A := uncheckedOp r.A, α := α, exit := some .accepted,
                 events := r.events ++ [.unchecked] }
      else
      let t : TestIn := ⟨L.cur, tr, -α * L.dd, L.aMax * α⟩                     -- IG:1279-1288
      let o := accTest r.A t
      if o.1.isAcc then                                                        -- IG:1289-1291
        { r with acc := some (.main j o.1), A := o.2.1, α := α, exit := some .accepted,
                 clears := r.clears + (if o.2.2 then 1 else 0),
                 tested := r.tested ++ [(.main, α, o.1)], events := r.events ++ [.test t] }
      else
        let r' := { r with                                                     -- IG:1292-1301
                    A := o.2.1, α := α / cfg.d,
                    θFirstRej := if r.firstRej.isNone then some tr.θ else r.θFirstRej,
                    firstRej := r.firstRej.orElse (fun _ => some j),
                    tested := r.tested ++ [(.main, α, o.1)], events := r.events ++ [.test t] }
        if j = 0 ∧ L.socOn ∧ 0 ≤ tr.θ ∧ L.θc ≤ tr.θ then                     -- IG:1313; ISOC:49-56
          if ¬ L.socSeedOk then
            ladderGo cfg L ans n 1 (α / cfg.d) { r' with uneval := r'.uneval + 1 }   -- IG:1696-1705
          else
            let s := socGo L sl cfg.soc 0 tr.θ r'                              -- N3: θ_old = θ(trial 0)
            match s.acc with
            | some _ => s                                                      -- IG:1324-1328
            | none => ladderGo cfg L ans n 1 (α / cfg.d) { s with α := α / cfg.d }   -- SC-10
        else ladderGo cfg L ans n (j + 1) (α / cfg.d) r'

/-- `run_acceptance_backtrack` on the generic path (IG:1121-1140). -/
def ladder (cfg : Cfg) (L : LadderIn) (ans : ℕ → Rung) (A : AccS) : LadderRes :=
  if cfg.lsNone then { LadderRes.start A with acc := some (.main 0 .accF), exit := some .accepted }
  else ladderGo cfg L ans (kMaxTrials + 1) 0 1 (LadderRes.start A)
```

[I] The reference step and slope of a correction (IG:1723-1736) are `primal_step_fraction` of the
original lengths and the main slope over it: the same expressions on the same data as `aMax` and
`sl` (no correction runs on a capped iteration, KD-8), so the model reuses them (IFP-13's reading).

### 2.5 The cap

```lean
/-- The floor under the key: the constant `kLineSearchAlphaMinFloor` (IS:3699-3702; IFP-2).
`cfg` is kept as an argument so the cap statements keep their text. -/
def capFloor (_cfg : Cfg) : ℝ := kAlphaMinFloor
-- capCommit (IS:6374-6388), capClean (IS:3932-3939), capRollback (IS:3940-3963): as at f651ed1f8.
```

### 2.6 The recovery chain (IS:1339-1370; IG:1623-2182) in scope

```lean
structure ChainIn where
  μ : ℝ                 -- step_mu (IS:5815)
  merit : ℝ             -- prim_obj + barr_obj (IG:1939)
  active : Bool         -- restoration_->is_active()
  nestedActive : Bool   -- IG:1929-1931 (live; equals the IS:5102 snapshot, DP-9)
  θc : ℝ                -- ‖RHS.tail(ncons)‖₁ (IG:2119; DP-2)
  entries : ℕ
  returned : ℕ

structure ChainSt where
  w : WdStub.W
  soft : ℕ
  prog : Bool           -- progress_unresolved_ (IG:1925, 1979)

structure ChainOut where
  act : Action
  depth : Depth
  st : ChainSt
  accepted : Bool       -- Citer.accepted after the chain
  wdOut : Option WdStub.Out
  cancelled : Bool      -- the feasibility switch cancelled the watchdog (IG:2129-2133, 2155-2159)

/-- `entry_permitted` (IRS:101-126), in scope. -/
def entryPermitted (cfg : Cfg) (θ : ℝ) (entries returned : ℕ) : Prop :=
  if cfg.resto = .nested then ¬ (θ ≤ kAlmostFeas * cfg.feasTol) ∧ entries - returned < cfg.Mr
  else ¬ (θ ≤ kNearFeas * cfg.feasTol) ∧ entries < cfg.Mr

def cancels (s : ChainSt) : Bool := s.w.armed || s.prog          -- IG:2016-2018

def chainRun (cfg : Cfg) : Chain → ChainIn → ChainSt → ChainOut
  | .noop, _, s => ⟨.asIs, .unresolved, s, false, none, false⟩                          -- NR:39
  | .chained _ _, _, s => ⟨.asIs, .unresolved, s, false, none, false⟩                   -- IG:1632-1633, 1867-1868, 2073
  | .watchdog inner, i, s =>
    if i.nestedActive then chainRun cfg inner i { s with prog := false }                -- IG:1925-1935
    else
    let p := WdStub.step kWdT kWdM s.w i.μ i.merit                                       -- IG:1940
    match p.2 with
    | .accumulate => { chainRun cfg inner i { s with w := p.1, prog := false } with wdOut := some .accumulate }
    | .progress => { chainRun cfg inner i { s with w := p.1, prog := true } with wdOut := some .progress }
    | .armedO => ⟨.asIs, .wd, { s with w := p.1, prog := false }, true, some .armedO, false⟩   -- IG:1952-1970
    | .relax => ⟨.asIs, .wd, { s with w := p.1, prog := false }, true, some .relax, false⟩
    | .revert => ⟨.retry, .wd, { s with w := p.1, prog := false }, true, some .revert, false⟩  -- IG:1985-2010
  | .feasSwitch inner, i, s =>
    let o := chainRun cfg inner i s
    let cancel : ChainOut := { o with act := .retry, depth := .wd, accepted := true, cancelled := true,
                                      st := { o.st with w := WdStub.reset0, prog := false } }
    if o.act ≠ .asIs ∨ o.depth ≠ .unresolved ∨ i.active then o                          -- IG:2105-2113
    else if cfg.resto = .nested then                                                     -- IG:2128-2142 (key)
      if cancels o.st then cancel
      else if o.st.soft + 1 ≤ kMaxSoft then
        { o with act := .soft, depth := .resto, st := { o.st with soft := o.st.soft + 1 } }
      else if ¬ entryPermitted cfg i.θc i.entries i.returned then
        { o with st := { o.st with soft := o.st.soft + 1 } }
      else { o with act := .switchFeas, depth := .resto, st := { o.st with soft := o.st.soft + 1 } }
    else                                                                                 -- IG:2146-2182 (proximal)
      if ¬ entryPermitted cfg i.θc i.entries i.returned then o
      else if cancels o.st then cancel
      else { o with act := .switchFeas, depth := .resto }
```

### 2.7 The dispatch (IS:5732-6135) and one iteration's step selection

```lean
inductive StepClass
  | strategyAccept (j : ℕ) | lsNoneAccept | socAccept (k : ℕ) | tinyAccept
  | wdArmCommit | wdRelaxCommit | wdRevert | wdCancel
  | switchEntry | switchAcceptableStop
  | softStep | softAcceptableStop | softRefusedStop | softEscalate
  | asIsRecenter | unevalAcceptableStop | unevalWdCancel | unevalEntry | unevalAbort
  | lsFailAcceptableStop | lsFailStall
  | inertiaAcceptableStop | inertiaRecenter | inertiaWdCancel | inertiaEntry
  | noNumericsAbort | singularAbort
  | tinyFloorAcceptableStop | tinyFloorStall
  | noDirNonfinite | noDirHard | giveUp
  deriving DecidableEq

structure DispIn where
  tinyFloor : Bool       -- tiny_step_floor (IS:5120-5194, 5732)
  (noNum numeric finiteDir exhausted : Bool)   -- `Dir` (KD rows)
  lad : LadderRes        -- the main ladder
  (active nestedActive recentered : Bool)      -- DP-8, DP-9
  acceptable : Bool      -- iterate_acceptable(Citer) (DP-6)
  resto : RestoMode
  permitted : Bool       -- entry_permitted at the door (DP-1, DP-2)
  cw : Bool              -- cancel_watchdog's answer at the door (IG:2016-2031)
  softReduced : Bool     -- try_soft_feasibility_step (TE-10)

def DispIn.good (x : DispIn) : Bool := !x.noNum && x.finiteDir

structure DispOut where
  cls : StepClass
  α : ℝ
  dir : DirTag
  accepted : Bool        -- Citer.accepted after the dispatch
  notify : Bool          -- recovery_->notify_step_accepted() (IS:6127-6135)
  enter : Bool           -- dispatch_restoration_entry ran
  prep : Bool            -- prepare_restoration_start ran (IS:6048-6054)

def dispatch (cfg : Cfg) (x : DispIn) (o : ChainOut) : DispOut :=
  let z0 (c : StepClass) (acc en pr : Bool) : DispOut := ⟨c, 0, .main, acc, false, en, pr⟩
  if x.tinyFloor then                                                                   -- IS:5732-5757
    if x.acceptable then z0 .tinyFloorAcceptableStop false false false else z0 .tinyFloorStall false false false
  else if (x.exhausted && x.good) || (x.noNum && x.numeric) then                         -- IS:5758-5809
    if x.noNum && x.numeric && !x.active && x.acceptable then z0 .inertiaAcceptableStop false false false
    else if x.nestedActive && !x.recentered then z0 .inertiaRecenter false false false
    else if x.resto ≠ .off && !x.active && x.permitted && x.cw then z0 .inertiaWdCancel false false false
    else if x.resto ≠ .off && !x.active && x.permitted then z0 .inertiaEntry false true false
    else if x.noNum && x.numeric then z0 .noNumericsAbort false false false
    else z0 .singularAbort false false false
  else if !x.good then
    (if x.noNum then z0 .noDirHard false false false else z0 .noDirNonfinite false false false)
  else match x.lad.acc with
    | some (.main j _) =>                                                                -- IS:6127-6135
      if cfg.lsNone then ⟨.lsNoneAccept, 1, .main, true, true, false, false⟩
      else ⟨.strategyAccept j, x.lad.α, .main, true, true, false, false⟩
    | some (.soc k _) => ⟨.socAccept k, 1, .soc k, true, true, false, false⟩
    | some .tiny => ⟨.tinyAccept, 1, .main, true, true, false, false⟩
    | none =>
      match o.act with
      | .asIs =>
        if x.nestedActive && o.depth = .unresolved && !x.recentered then
          z0 .asIsRecenter false false false                                             -- IS:5840-5843
        else if 0 < x.lad.uneval then                                                    -- IS:5844-5925
          if !x.active && x.acceptable then z0 .unevalAcceptableStop false false false
          else if x.resto ≠ .off && !x.active && x.permitted && x.cw then z0 .unevalWdCancel false false false
          else if x.resto ≠ .off && !x.active && x.permitted then z0 .unevalEntry false true false
          else z0 .unevalAbort false false false
        else if o.depth = .unresolved then                                               -- IS:5926-5968
          (if !x.active && x.acceptable then z0 .lsFailAcceptableStop false false false
           else z0 .lsFailStall false false false)
        else                                                                             -- IS:5969-5980
          ⟨if o.wdOut = some .armedO then .wdArmCommit else .wdRelaxCommit,
           if 0 < x.lad.rungs then 1 else 0, .main, true, false, false, false⟩
      | .retry =>                                                                        -- IS:5982-5985
        if o.cancelled then z0 .wdCancel true false false else z0 .wdRevert true false false
      | .switchFeas =>
        if cfg.resto = .nested ∧ x.acceptable then z0 .switchAcceptableStop false false false   -- IS:6003-6015
        else z0 .switchEntry false true false                                            -- IS:6016-6020
      | .soft =>                                                                         -- IS:6022-6118
        if x.softReduced then ⟨.softStep, 1, .main, true, false, false, true⟩
        else if x.acceptable then z0 .softAcceptableStop false false true
        else if ¬ x.permitted then z0 .softRefusedStop false false true
        else z0 .softEscalate false true true
      | .giveUp => z0 .giveUp false false false                                          -- IS:6119-6122

structure StepIn where
  cfg : Cfg
  L : LadderIn
  ans : ℕ → Rung
  A : AccS
  chainIn : ChainIn
  st : ChainSt
  disp : LadderRes → DispIn

def StepIn.lad (z : StepIn) : LadderRes := ladder z.cfg z.L z.ans z.A
def StepIn.out (z : StepIn) : ChainOut := chainRun z.cfg (chainShape z.cfg) z.chainIn z.st
def StepIn.res (z : StepIn) : DispOut := dispatch z.cfg (z.disp z.lad) z.out
/-- The pre-stage's measures: (θ at the door, prim_obj, barr_obj) (IS:6049-6052; DP-2). -/
def StepIn.prepMeas (z : StepIn) : Meas := ⟨z.chainIn.θc, z.L.cur.f, z.L.cur.aux⟩
/-- The acceptance state the iteration leaves (before any entry notification). -/
def StepIn.finalA (z : StepIn) : AccS := if z.res.prep then prepOp z.lad.A z.prepMeas else z.lad.A
def StepIn.events (z : StepIn) : List AccEv :=
  z.lad.events ++ (if z.res.prep then [.prep z.prepMeas] else [])

/-- Well-formedness: the dispatch reads the iteration's ladder; the chain and the dispatch read
the same restoration state and the same θ at every door (DP-2, DP-9); the SOC arm is wired only
with corrections on, outside a nested phase (IG:1654-1655), with no watchdog window open
(IG:1313-1314; `in_watchdog()` is the watchdog's `armed`, read at IS:5564 from the incoming state)
and off the capped path (IS:5574-5595; IG:1106-1111) (SC-1); `cw` is `cancels` of the watchdog
state the door sees (the incoming one on the inertia arm, the chain's after it otherwise); without a
good direction no ladder runs, so the ladder records no event (IS:5596-5609); outside a nested
phase the ladder's current θ, SOC's trigger θ and the θ at the door are one quantity (IS:2056;
IG:1157-1166, 1668-1672, 2119). Amended 2026-12-17 (review fix round): the last two clauses and
the SOC clause's watchdog and cap guards are added. -/
def StepIn.wf (z : StepIn) : Prop :=
  z.cfg.valid ∧ (z.disp z.lad).lad = z.lad ∧
  z.chainIn.active = (z.disp z.lad).active ∧ z.chainIn.nestedActive = (z.disp z.lad).nestedActive ∧
  (z.cfg.resto = .off → (z.disp z.lad).active = false) ∧ (z.disp z.lad).resto = z.cfg.resto ∧
  ((z.disp z.lad).permitted = true ↔
    entryPermitted z.cfg z.chainIn.θc z.chainIn.entries z.chainIn.returned) ∧
  (z.L.socOn = true → 0 < z.cfg.soc ∧ z.chainIn.nestedActive = false ∧
    (z.cfg.wd = true → z.st.w.armed = false) ∧ z.L.capped = false) ∧
  (z.disp z.lad).cw = cancels
    (if ((z.disp z.lad).exhausted && (z.disp z.lad).good) || ((z.disp z.lad).noNum && (z.disp z.lad).numeric)
     then z.st else z.out.st) ∧
  ((z.disp z.lad).good = false → z.lad.events = []) ∧
  (z.chainIn.nestedActive = false → z.L.θc = z.L.cur.θ ∧ z.chainIn.θc = z.L.cur.θ)

/-- The 0.2.1 defaults relevant to P1 (OPT:193, 231, 243, 252, 256, 267, 275). -/
def defaultCfg (tol : ℝ) : Cfg := ⟨.filter, 2, 4, 0, false, .nested, 2, false, tol⟩

end
end IpmDriverP1
```

## 2A. Type-check record (2026-12-17)

The §2 text compiles as two modules, namespace `GlobalizationProofs.IpmDriver`:
`IpmDriverModel.lean` (§2.0–§2.3: constants, `Cfg`, the acceptance state and test, the epoch
operations, `AccEv`, `accRun`, the trace hypotheses) and `IpmDriverStep.lean` (§2.4–§2.7: the
ladder, the cap, the chain, the dispatch, `StepIn`). The only merged definitions reused are
`IpmWatchdog`'s `W`, `Out`, `step` and `reset0` (the text's `WdStub`); every other module §0 names
is needed only by the §5 discharges and is not imported yet. Typo-level fixes, none changing a
meaning:

1. The namespace `IpmDriverP1` of the text is `GlobalizationProofs.IpmDriver` (§0's plan), and
   `WdStub.W`/`WdStub.Out`/`WdStub.step`/`WdStub.reset0` are `IpmWatchdog.*`.
2. The "as at `f651ed1f8`" items (§2.0; `accRun`, `nMu`/`nEnter`/`nRetract` with their `AccEv.is*`
   tests; `CapS`, `capCommit`, `capClean`, `capRollback`) are copied verbatim from the `f651ed1f8`
   text (`git show 9a87bd27a:proofs/lean/notes/ipm-driver-p1-statements.md`). Its `kTauBar`,
   `kKappaBar` (not read in scope), `funnelRegister` and `GatedEnters` (superseded by the §2.2
   width update and `GatedEntersC`) are not carried. The §2.0 constants' values were re-read at
   `d1b883faf` and are unchanged.
3. `DispIn`: a structure field line names one field unless it is parenthesized, so
   `noNum numeric finiteDir exhausted : Bool` and `active nestedActive recentered : Bool` are
   written `(… : Bool)` (corrected above).
4. `ladderGo`, the judged-reject record `r'`: the continuation fields sat left of the first
   field's column, which Lean's structure-instance layout rejects; the fields are re-laid
   (corrected above).

Statement-level review of the 37 signatures (same date): one statement change, to (6)
`funnel_inf_stash_persists`, accepted and applied in §4 (decided 2026-12-17). As first written,
the hypotheses fixed a test-less episode (enter, then resume at once). The entry's reset clears
`init` and `keep`, and the resume leaves them cleared, so the first test after the exit runs the
lazy init and re-derives the width: the `⊤` the old conclusion gave was never read by a test.
The exposure §9 (2) describes needs a test inside the episode. The amended form takes an episode
trace `es` with no entry (a resume inside `es` would make `hC` impossible) and adds the conjunct
that, with `init` or `keep` set at the exit, the next lazy init keeps `⊤`. The old statement is
the case `es = []` of the first conjunct. The amended signature type-checks with a `sorry` body.

**Plan for the proof phase (decided 2026-12-17).**

- (6) `funnel_inf_stash_persists` comes with (a) a witness that reaches `init = true` through one
  test inside the episode, so the second conjunct is not vacuous; (b) a second witness, or a
  docstring sentence, for the `keep = true` route (a μ-event inside the episode after a test);
  (c) a docstring line saying that this is the open funnel point registered for the follow-up
  funnel release (v0.2.4), and not a defect of the default search.
- (37) `ls_failure_needs_refusal`: the hypothesis `hsnap` looks unused (in the inactive case the
  second disjunct does not read `nestedActive`; in the active case the dispatch's re-centre guard
  gives the first). It is dropped if the proof confirms that it is unused. **Confirmed unused and
  dropped (2026-12-17)**; §4 carries the amended signature.

## 3. Constructor list: labels, anchors, guards, reads/writes, invalidation

Label numbers refer to `../contracts/ipm-driver-conformance-labels.md` (re-pinned with this note).

### 3.1 The acceptance test and its helpers

| arm | label | anchor | guard | reads → writes | invalidated by |
|---|---|---|---|---|---|
| disarm | — | IG:2275 | every call | → `armed := false` | a test that does not disarm |
| `lazyInit` | 6 | IG:2283-2292; IG:2566-2577 (filter), IG:2369-2382 (funnel) | `¬θinit` / `¬init` | θ bounds from `cur.θ`; filter: list, `succ`, `lastF` emptied, **`nres` kept**; funnel: `τ := max(100, 1.25θ₀)` unless `keep` | a second init trigger; zeroing `nres` in `initialize_bounds` |
| ceiling | 3 `/CEILING` | IG:2297-2300 | `θmax < trial.θ` | → `rej ceiling`; `lastF` untouched | reordering ceiling after membership |
| membership | 3 `/MEMBERSHIP` | IG:2304-2318; FA:46-52; IG:2409-2415 | `¬member` | `spec := switching(gated) ? armijo : hprog` → filter `lastF := spec` | changing the speculative-T1 attribution |
| F-type accept | 4 `/F` | IG:2321-2331 | `member ∧ switching(gated) ∧ armijo` | → `save`; `register(h = false, aug = false)`; `armed` | a change to (19)/(20)/KLV (10) or to the save/register order |
| F-type reject | 3 `/ARMIJO` | IG:2333-2335 | `member ∧ switching ∧ ¬armijo` | → filter `lastF := false` | as above |
| H-type accept | 4 `/H`, `·AUG` | IG:2340-2360 | `member ∧ ¬switching ∧ hprog` | → `save`; `register(h = true, aug = ¬(switching(ungated) ∧ armijo))`; `armed` | a change to A-7's verdict (IG:2352-2356) |
| H-type reject | 3 `/HPROG` | IG:2340-2343 | `member ∧ ¬switching ∧ ¬hprog` | → filter `lastF := false` | as above |
| `filterRegister` | 4 `·CLEAR`, 7 | IG:2703-2730 | any filter accept | as at `f651ed1f8`; augments with the **current** pair iff `aug`; `prep := false` | the trigger/cap constants (FA:32, 35) or clear → augment order |
| funnel width | 4 | IG:2425-2437 | H accept | `τ := κτ + (1−κ)θ_t` (KLV 2026 (13)) | a change to the published update |

### 3.2 Epoch operations and the `AccEv` alphabet

| constructor | label | anchor | guard | writes | invalidated by |
|---|---|---|---|---|---|
| `AccEv.test` | 2–4 | IG:2266-2361 | each judged rung (not the tiny rung), each judged corrected trial | §3.1 | a new caller of `is_iterate_acceptable` |
| `AccEv.muReset` / `resetOp` | 43 | IS:5281-5282, 5289-5290 | the nested remembered-μ change, or `mu_event` (BG-2, BG-3) | `init, armed := false`; filter: list emptied, **`nres` kept iff `θinit`**, stash dropped iff `¬inFeas`, `prep := false`; funnel: finite width **kept** (`keep := true`), else `⊤` | a new `acceptance_->reset()` site (BG-7); re-arming `θinit` at a μ-event |
| `PhaseFresh` / `resetPhaseOp` | 44 | IS:8454 | phase start, `¬inFeas` | `θinit := false`, then a reset with `ph`: `nres := 0`, width `⊤` | carrying state across phases |
| `AccEv.enter` / `enterOp` | 45 | IS:1817 → IG:2797-2836 / 2488-2514 | an entry (DP-4); `none` iff `inFeas` | θ bounds stashed, `θinit := false`; filter: augment(entry) unless `prep`, stash := live; funnel: stash := τ; reset (budget 0, width `⊤`) | augmenting after stashing; not re-arming `θinit` |
| `AccEv.resume` / `resumeOp` | 46, 69 | IS:1918 → IG:2846-2889 / 2516-2542 | an exit (DP-5); `none` iff `¬inFeas` | live := stash (+ exit pair unless `nr`); funnel `τ := κ·τs + (1−κ)θ`; θ bounds from the stash; **`init` untouched** | re-arming lazy init at the exit |
| `AccEv.retract` / `retractOp` | 47 | IS:3963 → IG:2204-2209, 2744-2749 | `armed` | live := `ret`; `armed := false` (`prep` not restored) | a second retraction caller (DP-12) |
| `AccEv.prep` / `prepOp` | 68 | IS:6048-6054 → IG:2838-2844 | the soft arm under the key | filter: augment(current) once per pre-stage, `prep := true`; funnel: nothing | augmenting per soft step |
| `AccEv.unchecked` / `uncheckedOp` | 67 | IG:1268 → SA:156 | the tiny step | `armed := false` | registering the tiny step |

### 3.3 The ladder (`ladderGo`, `socGo`, `ladder`)

| arm | label | anchor | guard | reads → writes | invalidated by |
|---|---|---|---|---|---|
| `lsNone` | 1 | IG:1129-1134 | `lsmode = kNone` | accepted, α = 1, no test | a line search under `kNone` |
| α_min exit | 51 | IG:1227-1232 | `0 < j ∧ aMax·α < α_min` | `αmin` computed once, after rung 0; `exit := alphaMin`; α = `(1/d)^j` | comparing rung 0 with α_min; a relative-unit α_min |
| trial bound | 52 | IG:1233-1236 | `0 < j ∧ j ≥ 100` | `exit := bound` | a different bound (AM:48) |
| `.uneval` | 2 | IG:1250-1257 | admitted, threw | `α := α/d`, `uneval+1`, `firstRej`; no test; `θFirstRej` unset | catching more than `EvaluationError` |
| tiny | 53, 67 | IG:1263-1270 | `L.tiny ∧ j = 0`, judged | accepted, α = 1, `unchecked` | testing the tiny step |
| judged accept | 4 | IG:1287-1291 | `accTest` accepts | `acc := main j`, α kept | dividing before the break |
| judged reject | 3 | IG:1292-1301 | `accTest` rejects | `α := α/d`, `θFirstRej` iff first | the first-rejection selects |
| SOC arm | 8–10, 54 | IG:1313-1330; IG:1639-1848 | `j = 0 ∧ socOn ∧` trigger (ISOC:49-56) | seed (`uneval+1` if it throws), then `socGo`; accept ends the ladder with `acc := soc k`, α = 1; else rung 1 | running SOC at a later rung, or on the capped path |
| `socGo` | 9, 10, 54 | IG:1738-1835 | per correction | one test at `(aMax, sl)`; stop on non-finite, un-evaluable, accumulation failure, stagnation, cap | testing more than one point per correction |

### 3.4 The cap

As at `f651ed1f8` (labels 48–50), with `capFloor := 10⁻¹²` (IS:3699-3702). Invalidated by: a floor
in absolute units, or a different `next_cap`.

### 3.5 The recovery chain (`chainRun`)

| arm | label | anchor | guard | writes | invalidated by |
|---|---|---|---|---|---|
| `.noop` / `.chained` | — | NR:39; IG:1632-1633, 1867-1868, 2073 | shape | asIs, unresolved, nothing | a chained link that acts under the key |
| `.watchdog` nested bypass | 13 `/NESTED_BYPASS` | IG:1925-1935 | `nestedActive` | inner chain; `W` untouched | a watchdog inside a nested phase |
| `.watchdog` forward | 13 | IG:1940-1950, 1972-1983 | `accumulate` / `progress` | `W`; `prog` on progress; inner chain | feeding after delegating |
| `.watchdog` armed / relax | 14, 15 | IG:1952-1970 | `armedO` / `relax` | `W`; asIs, depth wd, accepted | consulting the inner chain while armed |
| `.watchdog` revert | 16 | IG:1985-2010 | `revert` | `W`; retry, α = 0 | restoring A or μ at revert |
| `.feasSwitch` pass | 17 | IG:2105-2113, 2139-2140, 2147-2148 | resolved, active, or refused (nested: after the soft budget) | inner answer (nested: `soft+1`) | a different discriminator |
| `.feasSwitch` cancel | 55 | IG:2129-2133, 2155-2159 | `cancels` (proximal: after `pm`) | retry, depth wd, `W := reset0` | entering from a relaxed trial point |
| `.feasSwitch` soft | 18 | IG:2135-2137 | nested, `soft+1 ≤ 10` — **no `pm`** | `soft+1`; soft, resto | gating the soft step by `entry_permitted` |
| `.feasSwitch` switch | 19 | IG:2141-2142, 2182 | `pm ∧` (nested `∧ soft+1 > 10`, or proximal) | switch, resto | as above |

### 3.6 The dispatch leaves (`StepClass`; 32)

| constructor | label | anchor | guard (model) | α / writes |
|---|---|---|---|---|
| `tinyFloorAcceptableStop` / `tinyFloorStall` | 57 / 58 | IS:5732-5757 | `tinyFloor`; acceptable / not | α := 0; stop |
| `inertiaAcceptableStop` | 35 | IS:5760-5766 | numeric no-numerics `∧ ¬active ∧ acceptable` | α := 0 |
| `inertiaRecenter` | 36 | IS:5767-5776 | nested-active snapshot `∧ ¬recentered` | α := 0 (A keeps any phantom registration) |
| `inertiaWdCancel` | 59 | IS:5777-5786 | restoration inactive, permitted, `cw` | α := 0; XSL := the watchdog's reference |
| `inertiaEntry` | 37 | IS:5787-5796 | as 59 with `¬cw` | α := 0; entry |
| `noNumericsAbort` / `singularAbort` | 38 / 39 | IS:5797-5807 | none of the above; numeric / exhausted | α := 0; halt (P2) |
| `noDirNonfinite` / `noDirHard` | 40 / 41 | IS:5607-5609 → 6191; IS:5442-5444 → 6201-6240 | `¬good` outside the inertia arm | α := 0 |
| `strategyAccept j` / `lsNoneAccept` | 20 / 21 | IS:6127-6135 | the ladder accepted at rung `j` / `lsNone` | `α = (1/d)^j` / 1; notify |
| `socAccept k` | 25 | IG:1324-1328 → IS:6127-6135 | the ladder accepted correction `k` | α = 1 on `soc k`; notify |
| `tinyAccept` | 56 | IG:1263-1270 → IS:6127-6135 | the tiny step | α = 1; notify |
| `asIsRecenter` | 31 | IS:5840-5843 | asIs, nested-active, unresolved, `¬recentered` | α := 0 |
| `unevalAcceptableStop` / `unevalWdCancel` / `unevalEntry` / `unevalAbort` | 32 / 60 / 33 / 34 | IS:5844-5925 | asIs, `ue > 0`; then acceptable outside restoration / permitted with `cw` / permitted / neither | α := 0 |
| `lsFailAcceptableStop` / `lsFailStall` | 61 / 62 | IS:5926-5968 | asIs, `ue = 0`, unresolved; acceptable outside restoration / not | α := 0; stop |
| `wdArmCommit` / `wdRelaxCommit` | 23 / 24 | IS:5969-5980 | asIs, `ue = 0`, depth wd | α := 1 (rungs > 0); accepted |
| `wdRevert` / `wdCancel` | 27 / 63 | IS:5982-5985 | retry; revert / the switch's cancel | α := 0; accepted |
| `switchAcceptableStop` / `switchEntry` | 64 / 28 | IS:6003-6020 | switch; nested `∧` acceptable / otherwise | α := 0; stop / entry |
| `softStep` / `softAcceptableStop` / `softRefusedStop` / `softEscalate` | 29 / 65 / 66 / 30 | IS:6022-6118 | soft (after `prep`); reduced / acceptable / refused / otherwise | α := 1, accepted / α := 0 stop / α := 0 stop / α := 0 entry |
| `giveUp` | 42 | IS:6119-6122 | giveUp | throws (unreachable, `chain_never_gives_up`) |

## 4. Theorem signatures (the live set: 37; type-checked 2026-12-17 with `sorry` bodies, outside the repository)

```lean
-- ── IF-1: the acceptance sub-machines and the per-phase clear bound ──

-- (1) UNCHANGED. nres ≤ 5 per context (IG:2703-2710; copies at IG:2824-2827, 2875-2878).
-- PROVED 2026-12-17 (IpmDriverModelProofs; REVIEWED 2026-12-17).
theorem nres_le_max (A0 : AccS) (h0 : PhaseFresh A0) (es : List AccEv) (A : AccS) (n : ℕ)
    (hr : accRun A0 es = some (A, n)) :
    ∀ c l s r, A = .filter c l s r → l.nres ≤ kMaxResets ∧ s.nres ≤ kMaxResets

-- (2) UNCHANGED.
-- PROVED 2026-12-17 (IpmDriverModelProofs; REVIEWED 2026-12-17).
theorem clear_only_on_filter_accept (A : AccS) (t : TestIn) (h : (accTest A t).2.2 = true) :
    (accTest A t).1.isAcc = true ∧ ∃ c l s r, (accTest A t).2.1 = .filter c l s r

-- (3) UNCHANGED.
-- PROVED 2026-12-17 (IpmDriverModelProofs; REVIEWED 2026-12-17).
theorem retract_restores_saved (A : AccS) (ha : A.core.armed = true) (c : Core) (l s r : FBook)
    (hA : A = .filter c l s r) : retractOp A = .filter { c with armed := false } r s r

-- (4) UNCHANGED.
-- PROVED 2026-12-17 (IpmDriverModelProofs; REVIEWED 2026-12-17).
theorem funnel_no_clears (A0 : AccS) (τ τs τr : WithTop ℝ) (c : Core)
    (h0 : A0 = .funnel c τ τs τr) (es : List AccEv) (A : AccS) (n : ℕ)
    (hr : accRun A0 es = some (A, n)) : n = 0

-- (5) RESTATED.
-- PROVED 2026-12-17 (IpmDriverModelProofs; REVIEWED 2026-12-17).
/-- F-2 at `907091f84`: a resume that finds `init = false` is followed, at the next test, by the
lazy initialization. The filter's LIST, success counter and attribution flag are emptied but its
clear budget is KEPT (IG:2571-2576: `θinit` was set just before, IG:2283-2288, SA:213-215); the
funnel's re-based width is replaced by `max(100, 1.25·θ₀)` (IG:2376-2378) unless a μ-event of the
episode left the keep flag set (IG:2371-2374). -/
theorem lazy_wipe_after_testless_episode (A B : AccS) (x : Meas) (θ0 : ℝ)
    (hr : resumeOp A x = some B) (hinit : A.core.init = false) :
    (lazyInit B θ0).core.init = true ∧
    (∀ c l s r, B = .filter c l s r → ∀ c' l' s' r', lazyInit B θ0 = .filter c' l' s' r' →
      l'.F = [] ∧ l'.succ = 0 ∧ l'.lastF = false ∧ l'.nres = l.nres) ∧
    (∀ c τ ts tr, B = .funnel c τ ts tr → ∀ c' τ' ts' tr', lazyInit B θ0 = .funnel c' τ' ts' tr' →
      τ' = if c.keep then τ else ((max kTauBarPub (kKappaBarPub * θ0) : ℝ) : WithTop ℝ))

-- (6) RESTATED; amended 2026-12-17 (an episode trace `es` added; second conjunct added; see §2A).
-- PROVED 2026-12-17 (IpmDriverModelProofs; REVIEWED 2026-12-17).
/-- F-3 at `907091f84`. The μ-event route is closed: a μ-event keeps a finite width
(IG:2391-2394). The route left: an entry before the phase's first test stashes `⊤` (the phase
reset set it, IG:2398), the episode keeps the stash, and the exit re-base keeps `⊤`
(IG:2535-2536). The `⊤` is read after the exit when the episode left `init` set (it made a test)
or `keep` set (a μ-event inside the episode kept a finite width). -/
theorem funnel_inf_stash_persists (A0 : AccS) (h0 : PhaseFresh A0) (c : Core) (τ τs τr : WithTop ℝ)
    (hA : A0 = .funnel c τ τs τr) (e x : Meas) (B : AccS) (hB : enterOp A0 e = some B)
    (es : List AccEv) (hes : nEnter es = 0) (B' : AccS) (k : ℕ) (hrun : accRun B es = some (B', k))
    (C : AccS) (hC : resumeOp B' x = some C) :
    (∃ c' τr', C = .funnel c' ⊤ ⊤ τr') ∧
    ((B'.core.init = true ∨ B'.core.keep = true) →
      ∀ θ0, ∃ c'' τr'', lazyInit C θ0 = .funnel c'' ⊤ ⊤ τr'')

-- (7), (8) UNCHANGED.
-- PROVED 2026-12-17 (IpmDriverModelProofs; REVIEWED 2026-12-17).
theorem enter_logic_error_iff (A : AccS) (e : Meas) : enterOp A e = none ↔ A.core.inFeas = true
theorem resume_logic_error_iff (A : AccS) (x : Meas) :
    resumeOp A x = none ↔ A.core.inFeas = false

-- (9) RESTATED (three theorems). The P0 form `nEnter es ≤ Mr` is FALSE for the nested strategy.
-- PROVED 2026-12-17 (IpmDriverModelProofs; REVIEWED 2026-12-17).
/-- (a) The counted bound: entries that did not return ≤ `Mr` (nested); all entries ≤ `Mr`
(proximal). IRS:119-123; IS:2041. -/
theorem enters_le_budget (nested : Bool) (Mr : ℕ) (es : List AccEv)
    (h : GatedEntersC nested Mr es) :
    (if nested then nEnter es - nRet es else nEnter es) ≤ Mr
/-- (b) What bounds the nested entries: the iteration budget. -/
theorem enters_le_iters (segs : List (List AccEv)) (h : PerIter segs) :
    nEnter segs.flatten ≤ segs.length
/-- (c) The P0 bound fails: with `Mr = 1`, a gated nested trace with any number of entries. -/
theorem enters_P0_form_fails (N : ℕ) :
    ∃ es : List AccEv, GatedEntersC true 1 es ∧ N ≤ nEnter es

-- (10) RESTATED.
-- PROVED 2026-12-17 (IpmDriverModelProofs; REVIEWED 2026-12-17).
/-- **IF-1 at `907091f84`, trace form.** Clears in one phase ≤ 5·(1 + E_f) + R. μ-events no
longer open an epoch (the budget is the phase's: IG:2573-2575, 2584-2593; SA:213-215; `θinit`
survives a μ-event, IG:2193-2194); each entry opens one fresh budget (SA:186-191 → IG:2592-2593);
a resume puts the stashed one back (IG:2877); a retraction gives back at most one (IG:2744-2749). -/
theorem if1_clears_le (A0 : AccS) (h0 : PhaseFresh A0) (es : List AccEv) (A : AccS) (n : ℕ)
    (hr : accRun A0 es = some (A, n)) :
    n ≤ 5 * (1 + nEnter es) + nRetract es

-- (11) RESTATED (three theorems). The P0 form `5·(1 + E_μ + Mr) + R` is FALSE for the nested
-- strategy: returned phases are uncounted (IRS:119-123, IS:2041) and each episode has a fresh
-- budget (enter_fresh_budget).
-- PROVED 2026-12-17 (IpmDriverModelProofs; REVIEWED 2026-12-17).
/-- (a) The iteration-budget form: `T` iterations, each with at most one entry and one
retraction, give at most `5·(1 + T) + T` clears. -/
theorem if1_sharpened (A0 : AccS) (h0 : PhaseFresh A0) (segs : List (List AccEv))
    (hseg : PerIter segs) (A : AccS) (n : ℕ) (hr : accRun A0 segs.flatten = some (A, n)) :
    n ≤ 5 * (1 + segs.length) + segs.length
/-- (b) The proximal switch keeps the gated form. -/
theorem if1_sharpened_prox (Mr : ℕ) (A0 : AccS) (h0 : PhaseFresh A0) (es : List AccEv)
    (hg : GatedEntersC false Mr es) (A : AccS) (n : ℕ) (hr : accRun A0 es = some (A, n)) :
    n ≤ 5 * (1 + Mr) + nRetract es
/-- (c) The mechanism that breaks the P0 form: every entry leaves a filter whose live clear
budget is zero, whatever was spent before. -/
theorem enter_fresh_budget (A B : AccS) (e : Meas) (h : enterOp A e = some B) :
    ∀ c l s r, B = .filter c l s r → l.nres = 0

-- (12) RESTATED.
-- PROVED 2026-12-17 (IpmDriverModelProofs; REVIEWED 2026-12-17).
/-- `IpmFilterBudget`'s shape with `m := E_f + R`; hepoch/hcap are not hypotheses. -/
theorem if1_implies_budget_form (A0 : AccS) (h0 : PhaseFresh A0) (es : List AccEv) (A : AccS)
    (n : ℕ) (hr : accRun A0 es = some (A, n)) :
    n ≤ 5 * ((nEnter es + nRetract es) + 1)

-- ── The ladder ──

-- (13) RESTATED.
-- PROVED 2026-12-17 (IpmDriverStepProofs; REVIEWED 2026-12-17).
theorem ladder_trace (cfg : Cfg) (L : LadderIn) (ans : ℕ → Rung) (A : AccS) :
    accRun A (ladder cfg L ans A).events =
      some ((ladder cfg L ans A).A, (ladder cfg L ans A).clears)

-- (14) RESTATED; amended 2026-12-17: `hv` dropped (the proof does not read it). Amended again
-- 2026-12-17 (review fix round): `hls` dropped; it is not implied by `h`, but the statement also
-- holds under `kNone` (rung 0 accepted untested, α = 1 = (1/d)^0).
-- PROVED 2026-12-17 (IpmDriverStepProofs; REVIEWED 2026-12-17).
/-- An accepted main rung: the first rung, or an admitted rung (below the trial bound, the
absolute rung at or above α_min, IG:1223-1237); every earlier rung un-evaluable or tested and
rejected. Bridges the merged `Commit.ladderF/H` `hmin`, `hfirst`. -/
theorem ladder_accept_rung (cfg : Cfg) (L : LadderIn)
    (ans : ℕ → Rung) (A : AccS) (j : ℕ) (v : Verdict)
    (h : (ladder cfg L ans A).acc = some (.main j v)) :
    v.isAcc = true ∧ (ladder cfg L ans A).α = (1 / cfg.d) ^ j ∧
    (j = 0 ∨ (j < kMaxTrials ∧ (ladder cfg L ans A).αmin ≤ L.aMax * (1 / cfg.d) ^ j)) ∧
    ∀ i < j, ans i = .uneval ∨
      ∃ tr c, ans i = .judged tr ∧ (DirTag.main, (1 / cfg.d) ^ i, Verdict.rej c) ∈
        (ladder cfg L ans A).tested

-- (15) RESTATED.
-- PROVED 2026-12-17 (IpmDriverStepProofs; REVIEWED 2026-12-17). Amended 2026-12-17: `hv` dropped (unused).
-- Amended again 2026-12-17 (review fix round): `hls` dropped (implied by `h`).
/-- An exhausted ladder: every test rejected, and the exit is the α_min test or the trial bound. -/
theorem ladder_exhaust_alpha (cfg : Cfg) (L : LadderIn)
    (ans : ℕ → Rung) (A : AccS) (h : (ladder cfg L ans A).acc = none) :
    1 ≤ (ladder cfg L ans A).rungs ∧
    (ladder cfg L ans A).α = (1 / cfg.d) ^ (ladder cfg L ans A).rungs ∧
    (((ladder cfg L ans A).exit = some .alphaMin ∧
        L.aMax * (1 / cfg.d) ^ (ladder cfg L ans A).rungs < (ladder cfg L ans A).αmin) ∨
     ((ladder cfg L ans A).exit = some .bound ∧ (ladder cfg L ans A).rungs = kMaxTrials)) ∧
    ∀ p ∈ (ladder cfg L ans A).tested, p.2.2.isAcc = false

-- (16) RESTATED.
-- PROVED 2026-12-17 (IpmDriverStepProofs; REVIEWED 2026-12-17). Amended 2026-12-17: `hv` dropped (unused).
-- Amended again 2026-12-17 (review fix round): `hls` dropped (implied by `hp`).
theorem ladder_tested_alphas (cfg : Cfg) (L : LadderIn)
    (ans : ℕ → Rung) (A : AccS) (p : DirTag × ℝ × Verdict)
    (hp : p ∈ (ladder cfg L ans A).tested) :
    (p.1 = .main ∧ ∃ i < kMaxTrials, p.2.1 = (1 / cfg.d) ^ i ∧ (∃ tr, ans i = .judged tr) ∧
       (i = 0 ∨ (ladder cfg L ans A).αmin ≤ L.aMax * (1 / cfg.d) ^ i)) ∨
    (∃ k < cfg.soc, p.1 = .soc k ∧ p.2.1 = 1)

-- (17) UNCHANGED (argument bundle only).
-- PROVED 2026-12-17 (IpmDriverStepProofs; REVIEWED 2026-12-17).
theorem ladder_exhaust_disarmed (cfg : Cfg) (L : LadderIn) (ans : ℕ → Rung) (A : AccS)
    (h : (ladder cfg L ans A).acc = none) (hj : (ladder cfg L ans A).tested ≠ []) :
    (ladder cfg L ans A).A.core.armed = false

-- (18) RESTATED.
-- PROVED 2026-12-17 (IpmDriverStepProofs; REVIEWED 2026-12-17).
theorem ladder_all_uneval_frame (cfg : Cfg) (hls : cfg.lsNone = false) (L : LadderIn)
    (ans : ℕ → Rung) (A : AccS) (h : ∀ i, ans i = .uneval) :
    (ladder cfg L ans A).A = A ∧ (ladder cfg L ans A).acc = none ∧
    (ladder cfg L ans A).uneval = (ladder cfg L ans A).rungs ∧
    (ladder cfg L ans A).θFirstRej = none ∧ (ladder cfg L ans A).events = []

-- ── The cap ──

-- (20) UNCHANGED (capFloor := 10⁻¹²).
-- PROVED 2026-12-17 (IpmDriverStepProofs; REVIEWED 2026-12-17).
theorem cap_bounds_inv (cfg : Cfg) (hv : cfg.valid) (s : CapS)
    (hrb : s.rbValid = true → s.rbCap ≤ 1 ∧ 0 < s.rbα ∧ s.rbα ≤ 1) (s' : CapS)
    (h : capRollback cfg s = some s') : capFloor cfg ≤ s'.cap ∧ s'.cap ≤ 1

-- (21) RESTATED.
-- PROVED 2026-12-17 (IpmDriverStepProofs; REVIEWED 2026-12-17).
/-- The floor is the constant `10⁻¹²` (IS:3699-3702), compared with the RELATIVE `rbCap·rbα/d`
(IS:3940-3942): a rollback of an accepted rung `j` of an uncapped iteration is admitted iff
`(1/d)^(j+1) ≥ 10⁻¹²` (for `d = 2`: `j ≤ 38`). The ladder's α_min (≥ 10⁻¹², IG:2563) bounds the
ABSOLUTE rung `aMax·(1/d)^j ≤ (1/d)^j`, so an accepted rung can be refused a rollback. -/
theorem rollback_admitted_after_accept (cfg : Cfg) (hv : cfg.valid) (s : CapS) (hc : s.cap = 1)
    (j : ℕ) : capRollback cfg (capCommit s ((1 / cfg.d) ^ j) false) ≠ none ↔
      capFloor cfg ≤ (1 / cfg.d) ^ (j + 1)

-- ── The chain and the dispatch ──

-- (24) UNCHANGED (argument bundle only).
-- PROVED 2026-12-17 (IpmDriverStepProofs; REVIEWED 2026-12-17).
theorem chain_never_gives_up (cfg : Cfg) (c : Chain) (i : ChainIn) (s : ChainSt) :
    (chainRun cfg c i s).act ≠ .giveUp

-- (25) RESTATED. The chain contributes no event. Amended 2026-12-17: `hz` dropped (the proof
-- does not read it).
-- PROVED 2026-12-17 (IpmDriverStepProofs; REVIEWED 2026-12-17).
theorem step_trace (z : StepIn) :
    ∃ n, accRun z.A z.events = some (z.finalA, n)

-- (26) UNCHANGED.
-- PROVED 2026-12-17 (IpmDriverStepProofs; REVIEWED 2026-12-17).
theorem inertia_dispatch_alpha_zero (cfg : Cfg) (x : DispIn) (o : ChainOut)
    (h : ((x.exhausted && x.good) || (x.noNum && x.numeric)) = true) :
    (dispatch cfg x o).α = 0

-- (27) RESTATED. Amended 2026-12-17 (review fix round): `hn` dropped (implied by `hg`).
-- PROVED 2026-12-17 (IpmDriverStepProofs; REVIEWED 2026-12-17).
theorem lsNone_never_dispatches (z : StepIn) (hz : z.wf) (hls : z.cfg.lsNone = true)
    (htf : (z.disp z.lad).tinyFloor = false) (hg : (z.disp z.lad).good = true)
    (hk : (z.disp z.lad).exhausted = false) :
    z.res.cls = .lsNoneAccept ∧ z.res.α = 1 ∧ z.res.notify = true

-- (28) RESTATED.
-- PROVED 2026-12-17 (IpmDriverStepProofs; REVIEWED 2026-12-17).
/-- `notify_step_accepted` fires exactly on a ladder accept (IS:6127-6135): a rung, `kNone`, the
in-ladder SOC accept (SC-7) or the tiny step; never on a chain or dispatch arm. -/
theorem notify_iff_plain_accept (cfg : Cfg) (x : DispIn) (o : ChainOut) :
    (dispatch cfg x o).notify = true ↔
      ((∃ j, (dispatch cfg x o).cls = .strategyAccept j) ∨ (dispatch cfg x o).cls = .lsNoneAccept ∨
       (∃ k, (dispatch cfg x o).cls = .socAccept k) ∨ (dispatch cfg x o).cls = .tinyAccept)

-- (30) RESTATED. Amended 2026-12-17 (review fix round): `hls` dropped (implied by `htest`).
-- PROVED 2026-12-17 (IpmDriverStepProofs; REVIEWED 2026-12-17).
/-- Retraction alignment: after a commit that moved the point, the retraction is armed exactly
when the commit was strategy-judged, provided the main ladder made a judged test this iteration
(without it, a soft step after an all-un-evaluable ladder leaves an earlier arming in place). -/
theorem armed_after_commit (z : StepIn) (hz : z.wf)
    (htest : z.lad.events.any (fun e => match e with | .test _ => true | _ => false) = true)
    (hα : 0 < z.res.α) :
    z.finalA.core.armed = true ↔
      ((∃ j, z.res.cls = .strategyAccept j) ∨ ∃ k, z.res.cls = .socAccept k)

-- ── The commit census and the failure exit (IC-1/F3 at 907091f84) ──

-- (31) RESTATED.
-- PROVED 2026-12-17 (IpmDriverStepProofs; REVIEWED 2026-12-17).
/-- Commit-α census: no arm commits an untested rung. -/
theorem commit_alpha_cases (z : StepIn) (hz : z.wf) (hα : 0 < z.res.α) :
    (∃ j, z.res.cls = .strategyAccept j ∧ z.res.α = (1 / z.cfg.d) ^ j ∧ z.res.dir = .main ∧
       (j = 0 ∨ (j < kMaxTrials ∧ z.lad.αmin ≤ z.L.aMax * (1 / z.cfg.d) ^ j))) ∨
    ((z.res.cls = .lsNoneAccept ∨ z.res.cls = .tinyAccept ∨ z.res.cls = .softStep) ∧
       z.res.α = 1 ∧ z.res.dir = .main) ∨
    (∃ k < z.cfg.soc, z.res.cls = .socAccept k ∧ z.res.α = 1 ∧ z.res.dir = .soc k) ∨
    ((z.res.cls = .wdArmCommit ∨ z.res.cls = .wdRelaxCommit) ∧ z.res.α = 1 ∧ z.res.dir = .main)

-- (35) RESTATED, renamed (was wd_commit_untested).
-- PROVED 2026-12-17 (IpmDriverStepProofs; REVIEWED 2026-12-17).
/-- The watchdog's relaxed commit takes the FIRST trial (α = 1 on the main direction,
IS:5969-5980), which was evaluated and rejected; the inner chain was not consulted. -/
theorem wd_commit_first_trial (z : StepIn) (hz : z.wf)
    (h : z.res.cls = .wdArmCommit ∨ z.res.cls = .wdRelaxCommit) :
    z.res.α = 1 ∧ z.res.dir = .main ∧ z.lad.uneval = 0 ∧
    ∃ c, (DirTag.main, (1 : ℝ), Verdict.rej c) ∈ z.lad.tested

-- (36) RESTATED.
-- PROVED 2026-12-17 (IpmDriverStepProofs; REVIEWED 2026-12-17).
theorem fallback_commit_no_uneval (z : StepIn)
    (h : z.res.cls = .wdArmCommit ∨ z.res.cls = .wdRelaxCommit) :
    (z.disp z.lad).lad.uneval = 0

-- (37) RESTATED, renamed (was exhaust_needs_refusal). Amended 2026-12-17: `hsnap` dropped (the
-- proof does not read it; §2A).
-- PROVED 2026-12-17 (IpmDriverStepProofs; REVIEWED 2026-12-17).
/-- Under the key an exhausted ladder nothing resolved is not committed: the phase stops there
(IS:5926-5968). With restoration configured that needs a refusal: restoration active (nested with
the one-shot re-centre spent, or proximal), or, inactive, the entry refused — for the nested
strategy only once the soft pre-stage's budget is spent (IG:2135-2140). -/
theorem ls_failure_needs_refusal (z : StepIn) (hz : z.wf) (hres : z.cfg.resto ≠ .off)
    (h : z.res.cls = .lsFailAcceptableStop ∨ z.res.cls = .lsFailStall) :
    ((z.disp z.lad).active = true ∧
      ((z.disp z.lad).nestedActive = false ∨ (z.disp z.lad).recentered = true)) ∨
    ((z.disp z.lad).active = false ∧
      ¬ entryPermitted z.cfg z.chainIn.θc z.chainIn.entries z.chainIn.returned ∧
      (z.cfg.resto = .nested → kMaxSoft < z.out.st.soft))

-- (38) RESTATED.
-- PROVED 2026-12-17 (IpmDriverStepProofs; REVIEWED 2026-12-17).
/-- The restore trigger is still ladder exhaustion (the α_min exit or the trial bound). The
switch and the escalation are gated by `entry_permitted`; the soft step is NOT (IG:2135-2137). -/
theorem chain_entry_needs_exhaustion (z : StepIn) (hz : z.wf)
    (h : z.res.cls = .switchEntry ∨ z.res.cls = .softStep ∨ z.res.cls = .softEscalate) :
    (z.disp z.lad).tinyFloor = false ∧ (z.disp z.lad).good = true ∧
    (z.disp z.lad).exhausted = false ∧ z.lad.acc = none ∧ z.out.depth = .resto ∧
    (z.disp z.lad).active = false ∧
    (z.res.cls = .switchEntry ∨ z.res.cls = .softEscalate →
      entryPermitted z.cfg z.chainIn.θc z.chainIn.entries z.chainIn.returned) ∧
    (z.res.cls = .softStep ∨ z.res.cls = .softEscalate → z.cfg.resto = .nested)

-- ── Witnesses (RULE-LEVEL) and rule-5 consistency ──

-- (39) UNCHANGED (witness data change: §6).
-- PROVED 2026-12-17 (IpmDriverModelProofs; REVIEWED 2026-12-17).
theorem phantom_register_breaks_membership :
    ∃ (c : Core) (τ τs τr : WithTop ℝ) (t : TestIn),
      (accTest (.funnel c τ τs τr) t).1 = .accH ∧ ((t.cur.θ : ℝ) : WithTop ℝ) ≤ τ ∧
      ∃ c' τ', (accTest (.funnel c τ τs τr) t).2.1 = .funnel c' τ' τs τ ∧
        τ' < ((t.cur.θ : ℝ) : WithTop ℝ)

-- (40) RESTATED, renamed (was consistency_default_exhaust).
-- PROVED 2026-12-17 (IpmDriverStepProofs; REVIEWED 2026-12-17).
theorem consistency_default_v021 (tol : ℝ) (htol : 0 < tol) :
    (∃ z : StepIn, z.wf ∧ z.cfg = defaultCfg tol ∧ ∃ j, z.res.cls = .strategyAccept j) ∧
    (∃ z : StepIn, z.wf ∧ z.cfg = defaultCfg tol ∧ ∃ k, z.res.cls = .socAccept k) ∧
    (∃ z : StepIn, z.wf ∧ z.cfg = defaultCfg tol ∧ z.res.cls = .softStep) ∧
    (∃ z : StepIn, z.wf ∧ z.cfg = defaultCfg tol ∧ z.res.cls = .lsFailStall)

-- (40) companion, ADDED 2026-12-17 (review fix round; not one of the 37). The non-degenerate
-- failure stall outside restoration: (37)'s second disjunct, `kMaxSoft < soft` included.
-- PROVED 2026-12-17 (IpmDriverStepProofs; REVIEWED 2026-12-17).
theorem consistency_ls_failure_refused (tol : ℝ) (htol : 0 < tol) :
    ∃ z : StepIn, z.wf ∧ z.cfg = defaultCfg tol ∧ z.res.cls = .lsFailStall ∧
      (z.disp z.lad).active = false ∧ (z.disp z.lad).nestedActive = false ∧ z.L.socOn = true ∧
      z.lad.acc = none ∧ z.lad.uneval = 0 ∧
      0 < z.chainIn.θc ∧ z.chainIn.θc ≤ kAlmostFeas * z.cfg.feasTol ∧ z.st.soft = kMaxSoft ∧
      ¬ entryPermitted z.cfg z.chainIn.θc z.chainIn.entries z.chainIn.returned ∧
      kMaxSoft < z.out.st.soft
```

**OBSOLETE and SUPERSEDED (one line each).**

- (19) `soc_needs_judged_rung0` — SUPERSEDED by `no_soc_after_eval_error` (IpmLineSearchTermination).
- (22) `rollback_refused_after_exhaust` — OBSOLETE: no exhaustion commit under the key (IS:5926-5968); merged `Commit` has no `commitFb`.
- (23) `chain_trace` — OBSOLETE: no chain link tests a trial under the key (IG:1632-1633, 1867-1868); the restated `step_trace` covers the iteration.
- (29) `rescue_fed_not_notified` — OBSOLETE: no chain rescue exists (SOC link and extended link inert); the SOC accept is a notified ladder accept, an unlabelled `CommitS.socF/socH` commit (IpmV021Soc).
- (32) `exhaust_commit_untested_ext0` — OBSOLETE: no exhaustion commit (IS:5926-5968); merged `Commit`, `commit_none_ref` (IpmV021Commit).
- (33) `exhaust_commit_tested_rejected` — OBSOLETE: same, and extended backtracking is inert (IG:1867-1868).
- (34) `exhaust_commit_m0` — OBSOLETE: no `m` (IG:1189-1190, 1220-1222) and no exhaustion commit.
- (41) `consistency_ext_exhaust` — OBSOLETE: extended backtracking is inert (IG:1867-1868).

### 4.1 What the IF-1 and commit statements say, in words

- **`if1_clears_le`**: on any acceptance trace of one phase the operations accept, the heuristic
  filter clears are at most `5·(1 + E_f) + R` (entries, retractions). The proof is a credit
  invariant: `clears + (5 − live.nres) + [inFeas]·(5 − stash.nres) ≤ 5·(1 + entries) + R`, with the
  side invariant "`θinit = false → nres = 0`" for the live book and for the stash (with the stashed
  `θinit`), which is what makes a μ-event's reset harmless to the budget (it zeroes `nres` only when
  `θinit` is false, and then `nres` is already 0). The `f651ed1f8` "`else 5`" term for the post-resume
  lazy wipe is no longer needed: under the key the lazy init never zeroes `nres`.
- **`if1_sharpened`** reads the bound through the iteration budget: `PerIter` gives `E_f ≤ T` and
  `R ≤ T`. The P0 form with `Mr` is false for the nested strategy (§1B); `if1_sharpened_prox` keeps
  it for the proximal switch; `enters_P0_form_fails` and `enter_fresh_budget` are the mechanism.
- **`commit_alpha_cases`** is the IC-1 successor: every commit with α > 0 is a tested and accepted
  rung (`j = 0` or admitted), a tested and accepted corrected point, or one of the named exceptions
  of the merged `NamedExc` — tiny (untested by design, WB06 §3.9), soft (WB06 §3.3.2), watchdog
  relaxed (the first trial, tested and rejected) — or the `kNone` step. There is no exhaustion
  commit; `ls_failure_needs_refusal` says what ends the phase instead and when.

### 4A. Proof record (2026-12-17; REVIEWED 2026-12-17)

Items (1)–(12) and (39) are proved in `GlobalizationProofs/IpmDriverModelProofs.lean`, namespace
`GlobalizationProofs.IpmDriver`, each with its §4 signature verbatim (checked textually): (1)
`nres_le_max`, (2) `clear_only_on_filter_accept`, (3) `retract_restores_saved`, (4)
`funnel_no_clears`, (5) `lazy_wipe_after_testless_episode`, (6) `funnel_inf_stash_persists`
(amended form), (7) `enter_logic_error_iff`, (8) `resume_logic_error_iff`, (9)
`enters_le_budget`, `enters_le_iters`, `enters_P0_form_fails`, (10) `if1_clears_le`, (11)
`if1_sharpened`, `if1_sharpened_prox`, `enter_fresh_budget`, (12) `if1_implies_budget_form`,
(39) `phantom_register_breaks_membership`. No side condition is added to any signature.

- **Hypothesis drop (2026-12-17).** `PerIter`'s clause `nMu s ≤ 1` (BG-10) is unused by every
  theorem and is dropped from the definition (§2.3, `IpmDriverModel.lean`). No other hypothesis
  is unused.
- **IF-1** is the credit invariant of §4.1, as planned (`FInv`, `credit`, `finv_step`): the
  potential is `(5 − live.nres) + [inFeas]·(5 − stash.nres)`, each entry adds 5, each retraction
  1. The side invariant needs, beyond §4.1's two `θinit` clauses, that an armed state's saved
  book is within one clear of the live one and has `θinit` set (what makes a retraction cost at
  most one). `IpmFilterBudget` is not used as a lemma: its `hepoch`/`hcap` are not hypotheses.
- **Witnesses for (6)** (RULE-LEVEL): `funnel_inf_stash_persists_init_witness` (a funnel phase
  start, an entry, one test, the exit: `B'.core.init = true`, and the next test admits every
  trial θ) and `funnel_inf_stash_persists_keep_witness` (a test, then a μ-event: `init = false`,
  `keep = true`, same conclusion). Data: the §6 phantom data's test point. The docstring records
  that this is the open funnel point registered for v0.2.4, not a defect of the default search.
- **(9c)** is a RULE-LEVEL counter-family: `N` episodes `enter, resume (returned)` with `Mr = 1`.
- **Conditional schemas** (PROCESS rule 3): `enters_le_budget`, `if1_sharpened_prox` (on
  `GatedEntersC`); `enters_le_iters`, `if1_sharpened` (on `PerIter`).

Items (13)–(18), (20), (21), (24)–(28), (30), (31), (35)–(38) and (40) are proved in
`GlobalizationProofs/IpmDriverStepProofs.lean` (2026-12-17; REVIEWED 2026-12-17), same namespace, each with
its §4 signature verbatim (checked textually; the hypothesis drops below are dated in §4): (13)
`ladder_trace`, (14) `ladder_accept_rung`, (15) `ladder_exhaust_alpha`, (16)
`ladder_tested_alphas`, (17) `ladder_exhaust_disarmed`, (18) `ladder_all_uneval_frame`, (20)
`cap_bounds_inv`, (21) `rollback_admitted_after_accept`, (24) `chain_never_gives_up`, (25)
`step_trace`, (26) `inertia_dispatch_alpha_zero`, (27) `lsNone_never_dispatches`, (28)
`notify_iff_plain_accept`, (30) `armed_after_commit`, (31) `commit_alpha_cases`, (35)
`wd_commit_first_trial`, (36) `fallback_commit_no_uneval`, (37) `ls_failure_needs_refusal`, (38)
`chain_entry_needs_exhaustion`, (40) `consistency_default_v021`. With the seventeen above, the 37
live items are all proved. No side condition is added to any signature. Added at the review's fix
round (2026-12-17): `consistency_ls_failure_refused`, (40)'s companion (below).

- **Hypothesis drops (2026-12-17).** `hv` in (14), `hz` in (25) and `hsnap` in (37): each confirmed
  unused by its proof and removed from the §4 signature (dated there). (14) reads no property of
  `d`: the rung α is `(1/d)^j` for any `d`. (25) is the ladder's trace plus the pre-stage's event,
  whatever the dispatch's input. (37): §2A's reading is confirmed.
- **Also dropped (2026-12-17).** `hv` in (15) and (16) is not read either and is dropped, by the
  same rule (a statement carries only what it needs); no linter switch remains.
- **Dropped at the review's fix round (2026-12-17).** `hls` in (15) and (16): implied by `h` and
  `hp` (under `kNone` the ladder accepts and tests nothing). `hn` in (27): implied by `hg` (a good
  direction has `noNum = false`). `hls` in (30): implied by `htest` (under `kNone` the ladder
  records no event). `hls` in (14): NOT implied by `h` (`kNone` accepts rung 0 with `.accF`), but
  the theorem also holds without it, since under `kNone` the conclusion holds at `j = 0` (α = 1 =
  `(1/d)^0`, no earlier rung). The proofs now derive `lsNone = false` where they read it, or split
  on it (14); `commit_alpha_cases` (31) calls (14) without it.
- **`StepIn.wf` strengthened (2026-12-17, review fix round).** Three changes (§2.7): the SOC
  clause also requires no open watchdog window and the uncapped path (`LadderIn.capped` is a new
  field, read only here); `good = false → lad.events = []`; and, outside a nested phase,
  `L.θc = L.cur.θ ∧ chainIn.θc = L.cur.θ`. Every theorem with an `hz : z.wf` hypothesis now assumes
  more: (27), (30), (31), (35), (37), (38). None of their statement texts changed and none of their
  proofs changed for it (each reads only the clauses it read before); (40) was re-witnessed.
  Helpers restated under their names: `ladderGo_ceiling` (the SOC case with non-finite
  corrections added), `witL`, `witChainIn`, `witSt`, `witDisp`, `witStep`, `witOut_inactive`,
  `witOut_active`, `witStep_wf` (new arguments). New: `socGo_nonfinite`, `witShape`,
  `witOut_spent`, `witOut_cancels`, `wit_ceiling_ladder`, `witCurF_refused`,
  `consistency_ls_failure_refused` (audit 1181 → 1188 entries, the old file a byte-identical
  prefix; no entry removed).
- **Method.** One invariant of the rung loop (`LEntry`, preserved by `ladderGo`, giving `LRes` at
  the return: `ladderGo_spec`), with the correction loop's (`socGo_spec`); the fuel `kMaxTrials + 1`
  is shown to suffice inside the invariant, so the fuel-out branch is unreachable. The six ladder
  items are corollaries. The chain: `noFS_act`, `chainShape_cases`, `feasSwitch_entry`,
  `feasSwitch_fail`; the dispatch: leaf characterizations (`dispatch_pos`, `dispatch_wd`,
  `dispatch_lsFail`, `dispatch_entry`). The §5 rows are bridges (the code side of merged rule-level
  statements on other model types); none of those theorems is a lemma here.
- **Classification.** No theorem of this batch is a conditional schema in PROCESS rule 3's sense:
  `StepIn.wf` is the model's wiring (§6), satisfied by the witnesses; `htest` and `htf` restrict
  the scope and are checkable on the iteration itself.
- **Consistency witnesses (40)**, at `defaultCfg tol` (`tol > 0`), each through the transcribed
  ladder, chain and dispatch. Common data: a filter state lazily initialized at `θ = 1` (`θ_min =
  10⁻⁴`, `θ_max = 10⁴`, empty list, unarmed), slope `dd = −1`, `aMax = 1`, the uncapped path, the
  watchdog reset, no entry yet, the door's permission read off `entry_permitted`. In (i)–(iv) the
  current point is `θ = 1`, `φ = 0`, and SOC's trigger θ and the door's θ are 1 too (re-witnessed
  2026-12-17 at the review's fix round: the door's θ was 0 and the permission `false`, which the
  strengthened `StepIn.wf` excludes outside a nested phase). (i) rung 0's trial `θ = 0` (same `φ`)
  is an H-type accept → `strategyAccept 0` (the SOC wired, not reached). (ii) rung 0's trial `θ = 2`
  is rejected (H-progress fails); SOC fires (`θ_trial = 2 ≥ θc = 1`), correction 0's trial `θ = 0`
  is an H-type accept → `socAccept 0`. (iii) every rung's trial `θ = 2·10⁴` is above the ceiling, so
  the ladder exhausts (the SOC fires after rung 0 and its first correction's back-solve is
  non-finite); restoration inactive, the nested feasibility switch gives the soft step (`soft`
  0 → 1), the soft step reduces → `softStep`. (iv) the same exhausted ladder with the SOC off (it is
  not wired inside a nested phase); restoration active and nested with the re-centre spent, the
  switch passes the unresolved as-is answer, not acceptable → `lsFailStall` (DEGENERATE: the
  restoration flags are set by hand).
- **(40)'s companion, `consistency_ls_failure_refused`** (added 2026-12-17; RULE-LEVEL consistency
  witness, NON-DEGENERATE: no flag set by hand). Restoration inactive, the current point
  `θ = tol/1000` (so the door's θ is `≤ 10⁻²·tol`: almost feasible), `ChainSt.soft = 10`, the
  ladder exhausted on the ceiling as in (iii) (SOC firing, back-solve non-finite). The nested
  feasibility switch finds no watchdog to cancel, the soft budget spent (`soft` 10 → 11) and the
  entry refused at the door, and passes the unresolved as-is answer; not acceptable →
  `lsFailStall`. It exercises `ls_failure_needs_refusal`'s second disjunct in full, `kMaxSoft < soft`
  included.
- **Not exercised** by (40) or its companion: the funnel at a step level; the watchdog; the
  proximal switch; the capped path; the tiny step and the tiny floor; the inertia arm; an F-type
  accept and a membership or Armijo rejection; an un-evaluable rung; an un-evaluable SOC seed or
  correction, an accumulation failure, SOC stagnation; an entry permitted at the door and read by
  the dispatch; a nested-active phase beyond (iv); every FP edge (IFP).

## 5. Existing theorems each P1 theorem discharges or restates

| P1 theorem(s) | existing theorem (module) | effect |
|---|---|---|
| `if1_clears_le`, `if1_sharpened`, `if1_sharpened_prox`, `if1_implies_budget_form`, `enters_le_budget`, `enters_le_iters` | `budgeted_clears_bound`, `clears_eventually_stop` (IpmFilterBudget) | `hepoch`/`hcap` are no longer hypotheses; epochs are the phase and its entries (no μ term), plus one clear per retraction. `clears_eventually_stop` needs `E_f`, `R` finite, i.e. a finite phase: the iteration budget, not `Mr` |
| `nres_le_max`, `clear_only_on_filter_accept`, `retract_restores_saved`, `enter_fresh_budget` | IpmFilterBudget V2's reading of `filter_acceptance.h:32-35` | V2 becomes a lemma |
| `ladder_accept_rung`, `ladder_tested_alphas` | `Commit.ladderF/H` `hmin`, `hfirst` (IpmV021Commit); `lsOut_ladder_commit`, `AccE` (IpmLineSearchTermination) | the code side of `hmin` (absolute rung, first rung exempt) and of `hfirst` (an un-evaluable rung counts as rejected, N1), for the transcribed ladder in exact reals (the round-off relaxation is IFP-12's gap) |
| `ladder_exhaust_alpha`, `chain_entry_needs_exhaustion` | `LSOut.restore`, `lsOut_restore_hrej`; `Commit.restore` `hrej` | the α_min exit is the merged restore precondition; the 100-trial exit is NOT covered by the merged `CommitA7.restore` (`ipm-v021-targets.md` (d) preamble) and is stated here |
| `ladder_all_uneval_frame` | `no_soc_after_eval_error`, N1 | an all-un-evaluable ladder leaves the acceptance state as it was |
| the SOC arm (`socGo`) | `SocReached`, `CommitS.socF/socH`, `commitS_eval_error`, `ls_terminates_flooredRule` (IpmV021Soc, IpmLineSearchTermination) | the rule is covered there; P1 transcribes it to connect the code |
| `commit_alpha_cases`, `wd_commit_first_trial`, `fallback_commit_no_uneval` | `Commit` (no `commitFb`), `NamedExc.tiny/relax/soft` (IpmV021Commit); `committed_not_tested`, `committed_rung_tested_iff` (IpmConformed) | the code side of "no constructor commits an untested trial"; IpmConformed's X1 exposure has no instance in scope |
| `commit_alpha_cases`'s commit arms | `commit_conform` (IpmV021Conform, REVIEWED 2026-12-17) | the committed point is `post` of the tested one on each tested arm |
| `notify_iff_plain_accept` | IpmWatchdog **W2** and its F-7 refinement | under the key the SOC accept is a ladder accept and is notified; W2's "fed = dispatched rejections" holds with no rescue left |
| `ls_failure_needs_refusal`, `chain_entry_needs_exhaustion` | FilterCriticality **IL6R**; finding **F3** | the trigger is still exhaustion; F3(ii)'s untested commit is gone, replaced by the failure exit |
| `lsNone_never_dispatches` | `kNone_dispatch_never` (IpmStepRules), **Y3** | Y3 derived, with `tinyFloor = false` |
| `lazy_wipe_after_testless_episode` | IpmWipe **W2** | F-2 wipes the filter's list (not its budget) and the funnel's width (unless kept) |
| `funnel_inf_stash_persists` | — (design F-3) | the mechanism, re-routed |
| `armed_after_commit` | design `retract_aligns` (for IU-3, P4) | the P1 half |
| `phantom_register_breaks_membership` | IpmConformed **IU-3** exposure (c) | still a breaker (KD-6); now also through the in-ladder SOC on an exhausted factorization |
| `cap_bounds_inv`, `rollback_admitted_after_accept` | — | new; IFP-2 |

Nothing in IpmWatchdog is restated.

## 6. Hypotheses that remain, and the consistency model (PROCESS rule 5)

**Named hypotheses carried by the live theorems** (none is an oracle contract):

- `Cfg.valid` (`1 < d`, `0 < feasTol`).
- `StepIn.wf` (§2.7): one ladder, one restoration state and one θ at every door (DP-2, DP-9); the
  SOC arm wired only with corrections on, outside a nested phase, with no watchdog window open and
  off the capped path (SC-1); `cw` read off the watchdog state the door sees; no ladder event
  without a good direction (IS:5596-5609); outside a nested phase, one θ for the ladder's current
  point, SOC's trigger and the door (IS:2056; IG:1157-1166, 1668-1672, 2119). The last two clauses
  and the SOC clause's watchdog and cap guards were added on 2026-12-17 at the review's fix round.
- `PhaseFresh A0`: the phase starts from `reset_phase()` outside the feasibility phase.
- `GatedEntersC nested Mr es`: every `enter` was permitted on the counted entries. Each door the
  dispatch owns (IS:5788/5793, 5896/5897, IG:2139/IS:5997, IS:6085-6087/6112) is gated by
  `entryPermitted` (via `StepIn.wf`); no theorem derives `GatedEntersC` from that (P2 composes the
  trace). The stall door (IS:4742/4749) is P2. (Corrected 2026-12-17 at the review's fix round: the
  text said the dispatch discharges `GatedEntersC`, which no theorem does.)
- `PerIter segs`: at most one entry, one retraction per iteration (DP-4, DP-12); the μ-reset
  clause (BG-10) was dropped on 2026-12-17, unused. P2 composes iterations. It bounds nothing
  beyond the iteration count.
- `htest` (`armed_after_commit`), `htf` (`lsNone_never_dispatches`).
- The integer reading of IFP-10 for `soc` (`≤ INT_MAX`); the exact-arithmetic reading of every IFP
  row, and the round-off relaxation omitted (IFP-12), repeated in the docstrings.

**Consistency model.** `consistency_default_v021` exhibits well-formed steps at the 0.2.1 defaults
(filter, nested restoration, `soc = 4`, watchdog off, `Mr = 2`, `d = 2`) reaching (i) a plain
strategy accept, (ii) the in-ladder SOC accept (rung 0 rejected with `θ(trial) ≥ θc`, correction 0
accepted), (iii) the soft step (exhausted ladder, `soft = 0`, `softReduced`), (iv) the failure stall
(exhausted ladder, restoration active with the re-centre spent; DEGENERATE, as the `f651ed1f8`
witness was). Its companion `consistency_ls_failure_refused` (added 2026-12-17) reaches the failure
stall outside restoration with no flag set by hand: an almost-feasible door (`θ = tol/1000`), the
soft budget spent (`soft = 10`), the entry refused, so `ls_failure_needs_refusal`'s second disjunct
holds in full (`kMaxSoft < soft` included). `phantom_register_breaks_membership`'s data at the
published update: `κ = 1/2`, `τ = 1`, `θ_c = 9/10`, `θ_t = 0`, `predF ≤ 0` (so KLV (10) fails),
`init = θinit = true`, `θmax ≥ 0`: `τ' = κτ + (1−κ)θ_t = 1/2 < 9/10`. Regimes **not** exercised
(the list in (40)'s docstring; extended 2026-12-17 to match it): the funnel at a step level; the
watchdog; the proximal switch; the capped path; the tiny step and the tiny floor; the inertia arm;
an F-type accept and a membership or Armijo rejection; an un-evaluable rung; an un-evaluable SOC
seed or correction, an accumulation failure, SOC stagnation; an entry permitted at the door and
read by the dispatch; a nested-active phase beyond (iv); every FP edge (IFP).

## 7. Size estimate (the restated set)

| block | Lean lines |
|---|---|
| definitions (§2: acceptance state and test, epoch operations, the ladder with its SOC arm and α_min, the chain, the 32-leaf dispatch; the watchdog is imported) | ≈ 760 |
| acceptance and epoch lemmas (`nres_le_max` … `resume_logic_error_iff`, `enter_fresh_budget`) | ≈ 130 |
| IF-1 credit invariant, the five IF-1/entry bounds, `PerIter`, `enters_P0_form_fails` | ≈ 190 |
| ladder lemmas (one generalized `ladderGo`/`socGo` invariant, then six corollaries) | ≈ 220 |
| cap | ≈ 35 |
| chain and dispatch lemmas (give-up, trace, inertia, lsNone, notify, armed) | ≈ 110 |
| commit census, watchdog commit, failure exit, entry trigger | ≈ 130 |
| witnesses (phantom, four consistency witnesses) | ≈ 120 |
| **total** | **≈ 1,700 (range 1,450–1,950), 37 theorems, 2 modules** |

Above the `f651ed1f8` estimate (≈ 1,390) because the ladder now carries α_min, the trial bound, the
tiny step and the SOC arm, and the dispatch has 32 leaves. Trims, each a statement change: (a) make
the SOC correction loop an oracle (`socGo` returns a `LadderRes` constrained by SC rows): about
−110; (b) move the cap to P2 beside the rollback trigger: about −70; (c) drop the RULE-LEVEL
`enters_P0_form_fails` and keep the falsity in prose: about −20.

## 8. Findings and design corrections from the `f651ed1f8` text, at `d1b883faf` (anchors at `907091f84`)

1. IpmConformed's F-1 wording: **obsolete** (no exhaustion commit, IS:5926-5968).
2. **Phantom registration**: **still applies**, re-anchored (IS:5574-5609, 5642-5643; KD-6); now also
   through the in-ladder SOC on an exhausted factorization, and on the tiny-floor arm (§9).
3. IF-1's epoch openings and the post-resume lazy wipe: **obsolete** as stated; replaced by §1B and
   the restated `if1_clears_le`.
4. An un-evaluable rung 0 disables SOC: **still applies** (IG:1250-1257; the SOC arm is in the
   judged-reject branch); superseded by `no_soc_after_eval_error`.
5. Entry-counter anchors: **re-anchored**: increments IG:3217, 3268, 3397; zeroed IG:3227, 3295;
   `returned_` IG:3228, 3296, IS:2041.
6. SOC ignores the post-rollback cap: **obsolete** (no correction on a capped iteration, KD-8).
7. F-9 (the filter's restoration exit reads a restoration-phase φ): **still applies to the proximal
   switch only** (IS:4318-4321, 4385-4386; IG:2756-2795).
8. Soft step without evaluation: **obsolete** (IS:2264).
9. Release builds are fast-math: **still applies** (CML:125, CMK:286-293, 303).
10. Integer narrowing: **only `max_second_order_corrections`** remains read in scope (IG:1645; IFP-10).
11. No numerics after the governor: **still applies**, re-anchored (IS:5136-5190, 5287-5290,
    5344-5420; KD-4).

## 9. Disclosures recorded at this re-pin (2026-12-17)

Already known and recorded elsewhere, not re-reported: the rollback does not restore
`slack_relaxation_` (fixed at `62980eda2`, in `907091f84`); the soft test reads `eval_mu` (fixed at
`59a035b63`, in `907091f84`: it reads `step_mu` under the key, TE-10); stale "default off" comments
at IS:3733-3735, 3742-3743, 3745-3746 (fixed at `c0c9f163f`, in `907091f84`); the cap floor's units (`rollback_admitted_after_accept`); returned nested phases are uncounted
(§1B).

New, none outcome-changing as far as P1 can see:

1. **The tiny-floor arm discards a ladder that ran.** With `tiny_step_floor` the tiny test is
   skipped (IS:5566), the ladder runs and may register an accept, and IS:5732-5757 then stop the
   phase with α = 0: a phantom registration whose state the phase does not use again. The same arm
   also shadows the `!GoodStep` leaves inside the dispatch; the loop tail still reads `!GoodStep`
   (IS:6220, 6332), and which status wins is P2.
2. **F-3 is still reachable**, by a different route: an entry before the phase's first acceptance
   test (the stall door at a phase start, or a no-numerics inertia entry at the first iteration)
   stashes the funnel width `+∞`, the exit keeps `+∞`, and if the episode made a test the funnel
   then admits every θ ≤ θ_max until the next μ-event re-derives the width. This is the design's
   F-3 with the μ-event route closed (`funnel_inf_stash_persists`).
3. **Dead branch.** IS:6096-6101 (an acceptable iterate after a failed soft step and a refused
   entry) cannot be reached: IS:6073 takes an acceptable iterate first, with the same `Citer`.
4. **Inside an active restoration phase a failed ladder now ends the phase kStalled**
   (IS:5926-5967: nested once the one-shot re-centre is spent, proximal at once), where `f651ed1f8`
   committed the untested step. A behaviour change under the key, recorded for P2.
5. **`Citer.accepted` after a watchdog cancel differs by site**: the feasibility switch's cancel sets
   it true with α = 0 (IG:2129-2133, 2155-2159), the dispatch's inertia cancel leaves it as the force
   at IS:5643 left it (false), the un-evaluable cancel sets it false (IS:5893). No P1 reader depends
   on it; the iteration record does.
6. **`Citer.soc` can be true on an iteration that committed nothing**: an exhausted factorization
   whose ladder SOC-accepted keeps `Citer.soc = true` (IG:1326) through the inertia arm, which does
   not reset it (only the chain arm does, IS:6124). Diagnostic only.
7. **The F-2 wipe is asymmetric for the funnel**: after a test-less episode the width is re-derived
   as `max(100, 1.25θ₀)` (possibly an increase), unless a μ-event inside the episode left the keep
   flag set, which preserves the exit re-base (`lazy_wipe_after_testless_episode`).
8. **More stale "default off" comments** beyond the known ones: IG:1181-1183 and SA:105-112 still
   describe `ipm.line_search_alpha_min` as off by default; it resolves on (REG:136). At
   `907091f84` both are fixed: IG:1181-1183 by `c0c9f163f`, SA:105-112 by the comment-only
   commit that makes `907091f84` (the same eight lines reworded; no line moves).
9. **Retraction after a soft step on an all-un-evaluable ladder** retracts an earlier iteration's
   accept (`armed_after_commit`'s `htest`; unchanged from `f651ed1f8`).

**Dispositions (decided 2026-12-17).**

- **(2) is a KNOWN OPEN POINT: registered for the funnel work (v0.2.4); not a release item.** The
  funnel width's `+∞` stashed at an entry before the phase's first test survives the exit re-base.
  It is read only if the episode made a test (a test-less episode is harmless: the entry's reset
  clears `init` and `keep`, so the first test after the exit re-derives the width). Recorded in
  `../contracts/ipm-driver-conformance-labels.md` (labels 44–46) and against IFP-7 in
  `../contracts/ipm-floating-point.md`.
- **(1) is recorded:** the tiny-floor arm discards a ladder that ran. It is harmless, because the
  phase ends there and the acceptance state it leaves is not used again.
- **(4) is confirmed intended:** a failed line search inside an active restoration phase ends the
  phase (restoration failed), as in Ipopt.
- **(7) and (9) are already noted** (above, and in `lazy_wipe_after_testless_episode` and
  `armed_after_commit`'s `htest`); no further action.

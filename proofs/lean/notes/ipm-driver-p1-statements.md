# IPM driver model — P1 statements (statements-first, for review)

Status: **P0 deliverable (b). Statements only. UNREVIEWED. Nothing here is proved.**
Code pin `f651ed1f8`; every anchor was read with `git show f651ed1f8:<path>`. File abbreviations
are in `../contracts/README.md` (IPM section): IS = `src/ipm/ipm_solver.cpp`, IG =
`src/ipm/ipm_solver_globalization.cpp` (the design's `S`/`G`). Tags: **[R]** read at the anchor,
**[I]** inferred from read code, with the reasoning given.

Design: `ipm-driver-transition-design.md` (approved). Decided 2026-12-14: P0 and P1 APPROVED (about 1,200
lines together); P1 = the acceptance sub-machines (filter, funnel), the line-search ladder (cap,
divisor, exhaustion commit, un-evaluable rungs, extended backtracking) and recovery; it unlocks
**IF-1 sharpened** (clears ≤ 5·(1 + μ-events + Mr) + R per phase) and **IC-1/F3** (exhaustion-commit
exposure in both regimes of `max_extended_backtracks`). P2–P5 are HELD.

Every signature and definition in §2 and §4 was type-checked, sorry-bodied, in a scratch file
outside the repository (Lean `v4.36.0`, Mathlib at the manifest's pin; the scratch re-declares
`IpmWatchdog`'s machine as `WdStub` so it imports Mathlib only). The scratch is not committed.

## 0. What P1 models, and how the conditions apply

- **One module** (condition 2): `GlobalizationProofs/IpmDriverModel.lean`, namespace
  `GlobalizationProofs.IpmDriver`. It imports `IpmWatchdog` (the watchdog machine `W`/`step`/
  `reset0`/`recordAccepted` is **reused verbatim**, not re-transcribed), `IpmFilterBudget` and
  `IpmConformed` (for the restatement corollaries in §5).
- **Shape.** The design's Layer E/Layer T split is a P2 matter. P1 is the **sub-machine layer**:
  every P1 object is a **total function** of its state and of oracle answers — `accTest`,
  `ladderGo`/`ladder`, the cap operations, `socGo`/`extGo`/`chainRun`, `dispatch` — and the epoch
  operations on the acceptance state. Nondeterminism lives only in the oracle answers (`Rung`,
  `SocCorr`, `ChainAns`, the `DispIn` bits, the μ-event bit), each constrained by a contract sheet
  (condition 4). "Constructors" in §3 are the arms of these functions plus the inductive tags
  (`Verdict`, `AccEv`, `Chain`, `StepClass`); each carries a label (condition 1, see
  `../contracts/ipm-driver-conformance-labels.md`), an anchor range and an invalidation line.
- **Exhaustiveness** (condition 3) is match-completeness of those functions (by construction);
  model↔code completeness rests on the census in the labels file (17 dispatch code leaves ↔ 23
  `StepClass` leaves; 18 chain returns; 6 `accTest` returns; 3 rung outcomes + loop exit) plus the
  Linux replay.
- **Exact arithmetic over ℝ**, `WithTop ℝ` for the funnel width's `+inf` sentinel. Every gap is
  in `../contracts/ipm-floating-point.md` (IFP rows); a P1 docstring that cites a row repeats its
  gap (PROCESS rule 7). In particular the ladder's α is `(1/d)^j` in the model and a repeated
  division in the code (IFP-1, exact for `d = 2^k`), and the cap floor is a `pow` (IFP-2).
- **Relation to the design's state record (§1.2).** `AccS` is the design's `AccS` without the
  `opaque` arm (classic/merit is out of P1). `FBook` is the design's `FilterBook` (`F`, `succ`,
  `nres`, `lastF`). `Core` is the design's `SwitchCore` with `θmin/θmax` and `inFeas` moved in.
  The retraction copy is explicit (`ret` / `τret`). The rollback fields `RollS` become `CapS`.
  Per-iteration scratch (`LadderRes`, `SubRes`, `ChainOut`, `DispIn`) is not state, as the design
  required. `RecS` is `ChainSt` (`A`, the watchdog `W`, the soft counter); the snapshot vector is
  opaque (P1 never reads it).

## 1. Scope cuts inside P1 (each is a HELD-phase item, not a gap in P1's statements)

- The restoration **iterations** (resume tests, the nested exit sequence, the stall door at
  IS:4020-4046) are P2. P1 sees restoration only as reads (`DispIn.active/nestedActive/recentered/
  permitted`, `ChainIn.active/entries`) and as the `AccEv.enter`/`AccEv.resume` events.
- The rollback **trigger** (a failed screen of the committed point, IS:3226-3283) is P2; P1 has the
  cap arithmetic (`CapS`) and the `AccEv.retract` event.
- The **stall entry door** (IS:4031) is the one entry that does not pass through the P1 dispatch;
  `GatedEnters` is a named hypothesis for it until P2 (DP-4).
- Composition of iterations into a phase trace (which events occur in which order across
  iterations) is P2. P1's IF-1 theorem is stated over **any** acceptance-event trace, and
  `step_trace` shows each iteration contributes the trace segment P1 says it does.

## 2. Definitions (the state records and the transcribed sub-machines)

Verbatim from the type-checked scratch, minus the scratch-only `WdStub` namespace (in the module,
`WdStub.W`/`WdStub.step` are `IpmWatchdog.W`/`IpmWatchdog.step`). Each definition carries its anchor
in a comment; §3 tabulates guards and invalidation lines.

```lean
namespace IpmDriverP1

open scoped Classical

noncomputable section

/-! ## 0. Constants (transcribed; SA = switching_acceptance.h, FA = filter_acceptance.h,
FU = funnel_acceptance.h, ISOC = soc.h, WD = watchdog.h, FSR = feasibility_switch_recovery.h,
IRS = restoration.h) -/

def kThetaMinFact : ℝ := 1e-4      -- SA:23
def kThetaMaxFact : ℝ := 1e4       -- SA:24
def kSwDelta : ℝ := 1              -- SA:13
def kSPhi : ℝ := 2.3               -- SA:14
def kSTheta : ℝ := 1.1             -- SA:15
def kEtaPhi : ℝ := 1e-8            -- SA:19
def kGammaTheta : ℝ := 1e-5        -- FA:17
def kGammaPhi : ℝ := 1e-8          -- FA:20
def kObjMaxInc : ℝ := 5            -- FA:24
def kResetTrigger : ℕ := 5         -- FA:27
def kMaxResets : ℕ := 5            -- FA:30
def kTauBar : ℝ := 1               -- FU:15
def kKappaBar : ℝ := 1.5           -- FU:17
def kBeta : ℝ := 0.9999            -- FU:20
def kKappa : ℝ := 0.5              -- FU:23
def kSocDecrease : ℝ := 0.99       -- ISOC:21
def kWdT : ℕ := 10                 -- WD:25
def kWdM : ℕ := 3                  -- WD:26
def kMaxSoft : ℕ := 10             -- FSR:24
def kNearFeas : ℝ := 0.1           -- IRS:25

/-! ## 1. Configuration (P1 subset) -/

inductive AccMode | filter | funnel
  deriving DecidableEq
inductive RestoMode | off | prox | nested
  deriving DecidableEq

structure Cfg where
  acc : AccMode
  m : ℕ            -- max_line_search_backtracks (OPT:257, ≥ 0)
  d : ℝ            -- backtrack_divisor (OPT:260; OCI:320 finite, > 1)
  soc : ℕ          -- max_second_order_corrections (OPT:236)
  ext : ℕ          -- max_extended_backtracks (OPT:244)
  wd : Bool        -- watchdog (OPT:248)
  resto : RestoMode -- restoration_mode (OPT:223)
  Mr : ℕ           -- max_restoration_entries (OPT:255)
  lsNone : Bool    -- line-search mode kNone for this phase
  feasTol : ℝ      -- common.feasibility_tol

def Cfg.valid (c : Cfg) : Prop := 1 < c.d ∧ 0 < c.feasTol

/-! ## 2. Measures and the acceptance state -/

structure Meas where
  θ : ℝ
  f : ℝ
  aux : ℝ

def Meas.φ (p : Meas) : ℝ := p.f + p.aux

/-- A margined filter entry `(φ, θ)` (FA:36-60). -/
abbrev Entry := ℝ × ℝ

def filterAcceptable (F : List Entry) (φ θ : ℝ) : Prop := ∀ e ∈ F, ¬ (e.1 < φ ∧ e.2 < θ)

def filterAugment (F : List Entry) (φc θc : ℝ) : List Entry :=
  let a : Entry := (φc - kGammaPhi * θc, (1 - kGammaTheta) * θc)
  F.filter (fun e => !decide (a.1 ≤ e.1 ∧ a.2 ≤ e.2)) ++ [a]

structure FBook where
  F : List Entry
  succ : ℕ
  nres : ℕ
  lastF : Bool

def FBook.empty : FBook := ⟨[], 0, 0, false⟩

structure Core where
  init : Bool
  armed : Bool
  θmin : ℝ
  θmax : ℝ
  inFeas : Bool

inductive AccS
  | filter (c : Core) (live stash ret : FBook)
  | funnel (c : Core) (τ τstash τret : WithTop ℝ)

def AccS.core : AccS → Core
  | .filter c _ _ _ => c
  | .funnel c _ _ _ => c

def AccS.withCore (A : AccS) (c : Core) : AccS :=
  match A with
  | .filter _ l s r => .filter c l s r
  | .funnel _ t ts tr => .funnel c t ts tr

/-- `k · w` for `k > 0`, with `k · ⊤ = ⊤` (IEEE `k·inf = inf`). -/
def wscale (k : ℝ) : WithTop ℝ → WithTop ℝ
  | ⊤ => ⊤
  | (r : ℝ) => ((k * r : ℝ) : WithTop ℝ)

/-- `convex_combination(a, b, κ) = κ·a + (1−κ)·b` (FU:161-164), `⊤` absorbing in `a`. -/
def wconv (κ : ℝ) : WithTop ℝ → ℝ → WithTop ℝ
  | ⊤, _ => ⊤
  | (a : ℝ), b => ((κ * a + (1 - κ) * b : ℝ) : WithTop ℝ)

/-! ## 3. The acceptance test `is_iterate_acceptable` (IG:1818-1892) -/

structure TestIn where
  cur : Meas
  trial : Meas
  predF : ℝ   -- m_f = -α·dirderiv (IG:1071)
  α : ℝ

inductive Cause | ceiling | membership | armijo | hprog
  deriving DecidableEq

inductive Verdict | accF | accH | rej (c : Cause)
  deriving DecidableEq

def Verdict.isAcc : Verdict → Bool
  | .accF => true | .accH => true | .rej _ => false

/-- Eq. (19), IG:1795-1807. -/
def switching (c : Core) (t : TestIn) : Prop :=
  t.cur.θ ≤ c.θmin ∧ 0 < t.predF ∧
    kSwDelta * t.cur.θ ^ kSTheta < t.α * (t.predF / t.α) ^ kSPhi

/-- Eq. (20), IG:1809-1816. -/
def armijo (t : TestIn) : Prop := t.trial.φ ≤ t.cur.φ - kEtaPhi * t.predF

/-- Filter acceptable-to-current (IG:2072-2088). -/
def accToCurrent (φt θt φc θc : ℝ) : Prop :=
  ¬ (φc < φt ∧ kObjMaxInc + (if 10 < |φc| then Real.logb 10 |φc| else 1) < Real.logb 10 (φt - φc))
  ∧ (θt ≤ (1 - kGammaTheta) * θc ∨ φt - φc ≤ -kGammaPhi * θc)

/-- Membership (IG:2090-2099 filter; IG:1919-1925 funnel). -/
def member : AccS → TestIn → Prop
  | .filter _ l _ _, t => filterAcceptable l.F t.trial.φ t.trial.θ
  | .funnel _ τ _ _, t => ((t.trial.θ : ℝ) : WithTop ℝ) ≤ τ

/-- H-type progress (IG:2101-2109 filter; IG:1927-1933 funnel). -/
def hprog : AccS → TestIn → Prop
  | .filter _ _ _ _, t => accToCurrent t.trial.φ t.trial.θ t.cur.φ t.cur.θ
  | .funnel _ τ _ _, t => ((t.trial.θ : ℝ) : WithTop ℝ) ≤ wscale kBeta τ

/-- Lazy init (IG:1831-1837) with `initialize_bounds` (IG:1900-1903 / IG:2039-2048). -/
def lazyInit (A : AccS) (θ0 : ℝ) : AccS :=
  if A.core.init then A else
    let c : Core := { A.core with init := true, θmin := kThetaMinFact * max 1 θ0,
                                  θmax := kThetaMaxFact * max 1 θ0 }
    match A with
    | .filter _ _ s r => .filter c FBook.empty s r
    | .funnel _ _ ts tr => .funnel c ((max kTauBar (kKappaBar * θ0) : ℝ) : WithTop ℝ) ts tr

/-- `notify_trial_rejected` (IG:2111-2131); the funnel's is the default no-op (SA:150-153). -/
def noteRej (A : AccS) (cause : Cause) (spec : Bool) : AccS :=
  match A, cause with
  | .filter c l s r, .membership => .filter c { l with lastF := spec } s r
  | .filter c l s r, .armijo => .filter c { l with lastF := false } s r
  | .filter c l s r, .hprog => .filter c { l with lastF := false } s r
  | A, _ => A

/-- `save_acceptance_state` (IG:1955 / IG:2169-2174). -/
def save : AccS → AccS
  | .filter c l s _ => .filter c l s l
  | .funnel c τ ts _ => .funnel c τ ts τ

/-- Filter reset heuristic + augmentation (IG:2133-2163). Returns the book and `cleared`. -/
def filterRegister (b : FBook) (cur : Meas) (h : Bool) : FBook × Bool :=
  let p : FBook × Bool :=
    if b.nres < kMaxResets then
      if b.lastF then
        if kResetTrigger ≤ b.succ + 1 then ({ b with F := [], nres := b.nres + 1, succ := 0 }, true)
        else ({ b with succ := b.succ + 1 }, false)
      else ({ b with succ := 0 }, false)
    else (b, false)
  let b2 : FBook := { p.1 with lastF := false }
  ((if h then { b2 with F := filterAugment b2.F cur.φ cur.θ } else b2), p.2)

/-- Funnel width update (IG:1935-1950). -/
def funnelRegister (τ : WithTop ℝ) (θc θt : ℝ) (h : Bool) : WithTop ℝ :=
  if h then (if θt ≤ θc then max (wscale kBeta τ) (((kKappa * θc + (1 - kKappa) * θt : ℝ)) : WithTop ℝ)
             else wscale kBeta τ)
  else τ

/-- `register_accepted_step` then `retraction_armed_ := true` (IG:1871-1873 / IG:1888-1890). -/
def registerArm (A : AccS) (t : TestIn) (h : Bool) : AccS × Bool :=
  match A with
  | .filter c l s r =>
      let p := filterRegister l t.cur h
      (.filter { c with armed := true } p.1 s r, p.2)
  | .funnel c τ ts tr => (.funnel { c with armed := true } (funnelRegister τ t.cur.θ t.trial.θ h) ts tr, false)

/-- **The acceptance test**, transcribed (IG:1818-1892). Returns the verdict, the new state and
whether the filter reset heuristic cleared the filter (`clear`). -/
def accTest (A : AccS) (t : TestIn) : Verdict × AccS × Bool :=
  let A0 := A.withCore { A.core with armed := false }                 -- IG:1827
  let A1 := lazyInit A0 t.cur.θ                                        -- IG:1831-1837
  if A1.core.θmax < t.trial.θ then (.rej .ceiling, A1, false)          -- IG:1842-1845
  else if ¬ member A1 t then                                           -- IG:1849-1863
    let spec : Bool := decide (if switching A1.core t then armijo t else hprog A1 t)
    (.rej .membership, noteRej A1 .membership spec, false)
  else if switching A1.core t then                                     -- IG:1866-1879
    if armijo t then
      let p := registerArm (save A1) t false
      (.accF, p.1, p.2)
    else (.rej .armijo, noteRej A1 .armijo false, false)
  else if hprog A1 t then                                              -- IG:1883-1891
    let p := registerArm (save A1) t true
    (.accH, p.1, p.2)
  else (.rej .hprog, noteRej A1 .hprog false, false)

/-! ## 4. Epoch operations on the acceptance state -/

/-- `SwitchingAcceptance::reset` (IG:1772-1776) + `reset_bounds` (IG:1905-1917 / IG:2050-2070). -/
def resetOp (A : AccS) : AccS :=
  let c : Core := { A.core with init := false, armed := false }
  match A with
  | .filter oc _ s r => .filter c FBook.empty (if oc.inFeas then s else FBook.empty) r
  | .funnel oc _ ts tr => .funnel c ⊤ (if oc.inFeas then ts else ⊤) tr

/-- `notify_switch_to_feasibility` (IG:1982-2005 / IG:2221-2254); `none` = the `logic_error`. -/
def enterOp (A : AccS) (e : Meas) : Option AccS :=
  if A.core.inFeas then none else
  match A with
  | .filter c l _ r =>
      let l' : FBook := { l with F := filterAugment l.F e.φ e.θ }
      some (resetOp (.filter { c with inFeas := true } l' l' r))
  | .funnel c τ _ tr => some (resetOp (.funnel { c with inFeas := true } τ τ tr))

/-- `notify_switch_to_optimality` (IG:2007-2031 / IG:2256-2295); `init` is NOT touched. -/
def resumeOp (A : AccS) (x : Meas) : Option AccS :=
  if ¬ A.core.inFeas then none else
  let c : Core := { A.core with inFeas := false, armed := false }
  match A with
  | .filter _ _ s r => some (.filter c { s with F := filterAugment s.F x.φ x.θ } s r)
  | .funnel _ _ ts tr => some (.funnel c (wconv kKappa ts x.θ) ts tr)

/-- `retract_last_acceptance` (IG:1778-1783, IG:1957, IG:2176-2181). -/
def retractOp (A : AccS) : AccS :=
  if ¬ A.core.armed then A else
  match A with
  | .filter c _ s r => .filter { c with armed := false } r s r
  | .funnel c _ ts tr => .funnel { c with armed := false } tr ts tr

inductive AccEv
  | test (t : TestIn)      -- one is_iterate_acceptable call (main, SOC or extended ladder)
  | muReset                -- IS:4454-4456
  | enter (e : Meas)       -- IS:1593 (every entry door)
  | resume (x : Meas)      -- IS:1675 (every exit, incl. locally-infeasible and teardown)
  | retract                -- IS:3279

def AccEv.isMu : AccEv → Bool | .muReset => true | _ => false
def AccEv.isEnter : AccEv → Bool | .enter _ => true | _ => false
def AccEv.isRetract : AccEv → Bool | .retract => true | _ => false

/-- One event; the `ℕ` is the number of heuristic clears it performed (0 or 1). -/
def accStep (A : AccS) : AccEv → Option (AccS × ℕ)
  | .test t => let r := accTest A t; some (r.2.1, if r.2.2 then 1 else 0)
  | .muReset => some (resetOp A, 0)
  | .enter e => (enterOp A e).map (fun B => (B, 0))
  | .resume x => (resumeOp A x).map (fun B => (B, 0))
  | .retract => some (retractOp A, 0)

def accRun : AccS → List AccEv → Option (AccS × ℕ)
  | A, [] => some (A, 0)
  | A, e :: es => match accStep A e with
    | none => none
    | some (B, k) => (accRun B es).map (fun p => (p.1, p.2 + k))

/-- A phase starts from `reset()` outside the feasibility phase (IS:7004; IS:5277-5310 teardown). -/
def PhaseFresh (A : AccS) : Prop := ∃ B, B.core.inFeas = false ∧ A = resetOp B

def nMu (es : List AccEv) : ℕ := (es.filter AccEv.isMu).length
def nEnter (es : List AccEv) : ℕ := (es.filter AccEv.isEnter).length
def nRetract (es : List AccEv) : ℕ := (es.filter AccEv.isRetract).length

/-- Every `enter` is preceded by a permitting budget check: fewer than `Mr` earlier entries in
the phase (IRS:93-101; entries_ zeroed only at the phase reset, IG:2511/2578 via IS:7030). -/
def GatedEnters (Mr : ℕ) (es : List AccEv) : Prop :=
  ∀ k (hk : k < es.length), (es.get ⟨k, hk⟩).isEnter = true → nEnter (es.take k) < Mr

/-! ## 5. The ladder (IG:1025-1095) and the cap (IS:3041-3058, 3255-3282, 5183-5197) -/

inductive Rung
  | uneval
  | judged (trial : Meas)

/-- Which direction a tested trial lies on: the main (FTB-scaled, capped) direction at an
absolute fraction, or correction `k` of the SOC link. -/
inductive DirTag
  | main
  | soc (k : ℕ)
  deriving DecidableEq

structure LadderRes where
  acc : Option (ℕ × Verdict)   -- some (j, v): accepted at rung j (Citer.accepted, ls_iters = j)
  A : AccS
  α : ℝ                        -- returned alpha (relative to the ladder's direction)
  firstRej : Option ℕ          -- Citer.first_rejection_iter
  θFirstRej : Option ℝ         -- Citer.theta_at_first_rejection (judged rejections only)
  uneval : ℕ                   -- eval_error_log_ delta
  clears : ℕ
  tested : List (ℝ × Verdict)  -- (relative α, verdict) per judged rung
  tests : List TestIn          -- the accTest calls, in order (links to the AccEv trace)

def LadderRes.start (A : AccS) : LadderRes := ⟨none, A, 1, none, none, 0, 0, [], []⟩

/-- The rung loop, by structural recursion on the rungs left (IG:1045-1094). -/
def ladderGo (d : ℝ) (cur : Meas) (dd : ℝ) (ans : ℕ → Rung) :
    ℕ → ℕ → ℝ → LadderRes → LadderRes
  | 0, _, _, r => r
  | k + 1, j, α, r =>
    match ans j with
    | .uneval =>                                                         -- IG:1058-1065
        ladderGo d cur dd ans k (j + 1) (α / d)
          { r with α := α / d, uneval := r.uneval + 1,
                   firstRej := r.firstRej.orElse (fun _ => some j) }
    | .judged tr =>
        let t : TestIn := ⟨cur, tr, -α * dd, α⟩
        let o := accTest r.A t
        if o.1.isAcc then                                                 -- IG:1078-1081
          { r with acc := some (j, o.1), A := o.2.1, α := α,
                   clears := r.clears + (if o.2.2 then 1 else 0),
                   tested := r.tested ++ [(α, o.1)], tests := r.tests ++ [t] }
        else                                                              -- IG:1082-1092
          ladderGo d cur dd ans k (j + 1) (α / d)
            { r with A := o.2.1, α := α / d,
                     θFirstRej := if r.firstRej.isNone then some tr.θ else r.θFirstRej,
                     firstRej := r.firstRej.orElse (fun _ => some j),
                     tested := r.tested ++ [(α, o.1)], tests := r.tests ++ [t] }

/-- `run_acceptance_backtrack` on the generic path (IG:999-1018, 1025-1095). -/
def ladder (d : ℝ) (m : ℕ) (lsNone : Bool) (cur : Meas) (dd : ℝ) (ans : ℕ → Rung) (A : AccS) :
    LadderRes :=
  if lsNone then { LadderRes.start A with acc := some (0, .accF) }       -- IG:1007-1011
  else ladderGo d cur dd ans m 0 1 (LadderRes.start A)

structure CapS where
  cap : ℝ
  pending : Bool
  rbValid : Bool
  rbα : ℝ
  rbCap : ℝ

def capFloor (cfg : Cfg) : ℝ := (1 / cfg.d) ^ cfg.m          -- IS:3057-3058

/-- The commit's rollback snapshot (IS:5183-5197). -/
def capCommit (s : CapS) (α : ℝ) (active : Bool) : CapS :=
  let v := decide (0 < α) && !active
  { s with rbValid := v, rbα := if v then α else s.rbα, rbCap := if v then s.cap else s.rbCap,
           pending := decide (0 < α) }

/-- A clean screen of the committed point (IS:3253-3259). -/
def capClean (s : CapS) : CapS :=
  if s.pending then { s with cap := 1, pending := false } else s

/-- The rollback at a failed screen (IS:3261-3282); `none` = refused → phase abort. -/
def capRollback (cfg : Cfg) (s : CapS) : Option CapS :=
  let next := s.rbCap * s.rbα / cfg.d
  if ¬ s.rbValid ∨ next < capFloor cfg then none
  else some { s with rbValid := false, pending := false, cap := next }

/-! ## 6. Recovery chain (IS:1240-1285; IG:1384-1764) and the dispatch (IS:4733-4963) -/

inductive Action | asIs | retry | switchFeas | soft | giveUp
  deriving DecidableEq
inductive Depth | soc | ext | wd | unresolved | resto
  deriving DecidableEq

inductive Chain
  | noop
  | chained (soc ext : Bool)
  | watchdog (inner : Chain)
  | feasSwitch (inner : Chain)

/-- The chain shape is a function of the configuration (IS:1256-1285). -/
def chainShape (cfg : Cfg) : Chain :=
  let base : Chain :=
    if 0 < cfg.soc ∨ 0 < cfg.ext then .chained (decide (0 < cfg.soc)) (decide (0 < cfg.ext)) else .noop
  let w : Chain := if cfg.wd then .watchdog base else base
  if cfg.resto ≠ .off then .feasSwitch w else w

/-- Oracle answers for one SOC correction (KD-8, TE-9, SC rows). -/
inductive SocCorr
  | nonfiniteDir                                       -- IG:1452-1453
  | dir (dd : ℝ) (inner : ℕ → Rung) (accumOk : Bool)   -- dirderiv on dsoc; inner rungs;
                                                       -- accumulation eval (false = uneval)

structure ChainAns where
  socSeedOk : Bool               -- false = seed un-evaluable (IG:1430-1438)
  socCorr : ℕ → SocCorr
  ext : ℕ → ℕ → Rung             -- extended call k, internal rung i

structure ChainIn where
  cur : Meas
  dd : ℝ                         -- main dirderiv (IG:1043)
  lad : LadderRes                -- the main ladder's result (exhausted)
  θc : ℝ                         -- ‖RHS.tail(ncons)‖₁ (IG:1409-1411 = IG:1736)
  μ : ℝ                          -- step_mu (IS:4782)
  merit : ℝ                      -- prim_obj + barr_obj (IG:1592)
  active : Bool                  -- restoration_->is_active()
  entries : ℕ

structure ChainSt where
  A : AccS
  w : WdStub.W
  soft : ℕ

/-- Result of the SOC or extended sub-loop. -/
structure SubRes where
  retry : Option (DirTag × ℝ)   -- accepted: direction and α on it
  A : AccS
  uneval : ℕ
  clears : ℕ
  tested : List (DirTag × ℝ × Verdict)
  tests : List TestIn
  steps : ℕ

def SubRes.start (A : AccS) : SubRes := ⟨none, A, 0, 0, [], [], 0⟩

def SubRes.absorb (r : SubRes) (lad : LadderRes) (tag : DirTag) (scale : ℝ) : SubRes :=
  { r with A := lad.A, uneval := r.uneval + lad.uneval, clears := r.clears + lad.clears,
           tested := r.tested ++ lad.tested.map (fun p => (tag, scale * p.1, p.2)),
           tests := r.tests ++ lad.tests }

/-- The extended-backtracking loop (IG:1557-1577): call k re-drives the ladder on
`scale·DXSL`, `scale` continuing from the live α. -/
def extGo (cfg : Cfg) (cur : Meas) (dd : ℝ) (ans : ℕ → ℕ → Rung) :
    ℕ → ℕ → ℝ → SubRes → SubRes
  | 0, _, _, r => r
  | n + 1, k, scale, r =>
    let lad := ladder cfg.d cfg.m false cur (scale * dd) (ans k) r.A
    let r' := r.absorb lad .main scale
    match lad.acc with
    | some _ => { r' with retry := some (.main, scale * lad.α) }          -- IG:1565-1568
    | none => extGo cfg cur dd ans n (k + 1) (lad.α * scale) r'           -- IG:1575

/-- The SOC correction loop (IG:1442-1521; ISOC:62-104). Fuel = `max_soc`. -/
def socGo (cfg : Cfg) (cur : Meas) (ans : ℕ → SocCorr) : ℕ → ℕ → ℝ → SubRes → SubRes
  | 0, _, _, r => r
  | n + 1, k, prev, r =>
    match ans k with
    | .nonfiniteDir => { r with steps := r.steps + 1 }
    | .dir dd inner accumOk =>
      let lad := ladder cfg.d cfg.m false cur dd inner r.A
      let r' := { r.absorb lad (.soc k) 1 with steps := r.steps + 1 }
      match lad.acc with
      | some _ => { r' with retry := some (.soc k, lad.α) }               -- IG:1494-1496
      | none =>
        match lad.θFirstRej with
        | none => r'                                                       -- IG:1501-1503
        | some θt =>
          if accumOk then
            (if θt ≤ kSocDecrease * prev then socGo cfg cur ans n (k + 1) θt r' else r')
          else { r' with uneval := r'.uneval + 1 }                         -- IG:1510-1514

/-- SOC link (IG:1384-1531). -/
def socLink (cfg : Cfg) (i : ChainIn) (a : ChainAns) (A : AccS) : SubRes :=
  if ¬ (i.lad.firstRej = some 0 ∧ ∃ θ, i.lad.θFirstRej = some θ ∧ 0 ≤ θ ∧ i.θc ≤ θ) then
    SubRes.start A                                                         -- IG:1412-1413
  else if !a.socSeedOk then { SubRes.start A with uneval := 1 }            -- IG:1430-1438
  else socGo cfg i.cur a.socCorr cfg.soc 0 (i.lad.θFirstRej.getD 0) (SubRes.start A)

structure ChainOut where
  act : Action
  depth : Depth
  α : ℝ                     -- α on `dir` (absolute on the capped FTB main direction)
  dir : DirTag
  st : ChainSt
  uneval : ℕ
  clears : ℕ
  tested : List (DirTag × ℝ × Verdict)
  tests : List TestIn
  wdOut : Option WdStub.Out

def entryPermitted (cfg : Cfg) (θ : ℝ) (entries : ℕ) : Prop :=   -- IRS:83-101
  ¬ (θ ≤ kNearFeas * cfg.feasTol) ∧ entries < cfg.Mr

/-- **The recovery chain**, by structural recursion on its shape (deterministic given the oracle
answers; nondeterminism lives in `ChainAns` only). -/
def chainRun (cfg : Cfg) : Chain → ChainIn → ChainAns → ChainSt → ChainOut
  | .noop, i, _, s => ⟨.asIs, .unresolved, i.lad.α, .main, s, 0, 0, [], [], none⟩   -- NR:39
  | .chained so eo, i, a, s =>                                                       -- IG:1665-1691
    let rs := if so then socLink cfg i a s.A else SubRes.start s.A
    match rs.retry with
    | some (dir, α) => ⟨.retry, .soc, α, dir, { s with A := rs.A }, rs.uneval, rs.clears,
                         rs.tested, rs.tests, none⟩
    | none =>
      let re := if eo then extGo cfg i.cur i.dd a.ext cfg.ext 0 i.lad.α rs else rs
      match re.retry with
      | some (dir, α) => ⟨.retry, .ext, α, dir, { s with A := re.A }, re.uneval, re.clears,
                           re.tested, re.tests, none⟩
      | none => ⟨.asIs, .unresolved, i.lad.α, .main, { s with A := re.A }, re.uneval, re.clears,
                  re.tested, re.tests, none⟩
  | .watchdog inner, i, a, s =>                                                       -- IG:1582-1660
    let p := WdStub.step kWdT kWdM s.w i.μ i.merit
    match p.2 with
    | .accumulate => { chainRun cfg inner i a { s with w := p.1 } with wdOut := some .accumulate }
    | .progress => { chainRun cfg inner i a { s with w := p.1 } with wdOut := some .progress }
    | .armedO => ⟨.asIs, .wd, i.lad.α, .main, { s with w := p.1 }, 0, 0, [], [], some .armedO⟩
    | .relax => ⟨.asIs, .wd, i.lad.α, .main, { s with w := p.1 }, 0, 0, [], [], some .relax⟩
    | .revert => ⟨.retry, .wd, 0, .main, { s with w := p.1 }, 0, 0, [], [], some .revert⟩
  | .feasSwitch inner, i, a, s =>                                                     -- IG:1697-1764
    let o := chainRun cfg inner i a s
    if o.act ≠ .asIs ∨ o.depth ≠ .unresolved ∨ i.active = true ∨
        ¬ entryPermitted cfg i.θc i.entries then o
    else if cfg.resto = .nested ∧ s.soft + 1 ≤ kMaxSoft then
      { o with act := .soft, depth := .resto, st := { o.st with soft := s.soft + 1 } }
    else
      { o with act := .switchFeas, depth := .resto,
               st := { o.st with soft := if cfg.resto = .nested then s.soft + 1 else s.soft } }

/-! The driver-side step classes (IS:4644-4646, IS:4733-4963). -/

inductive StepClass
  | strategyAccept (j : ℕ) | lsNoneAccept
  | exhaustCommit | wdArmCommit | wdRelaxCommit
  | socAccept | extAccept | wdRevert
  | switchEntry | softStep | softEscalate
  | asIsRecenter | unevalAcceptableStop | unevalEntry | unevalAbort
  | inertiaAcceptableStop | inertiaRecenter | inertiaEntry | noNumericsAbort | singularAbort
  | noDirNonfinite | noDirHard | giveUp
  deriving DecidableEq

structure DispIn where
  noNum : Bool           -- kkt_no_numerics (IS:4305, 4501-4504)
  numeric : Bool         -- info == NumericalIssue (IS:4518-4519)
  finiteDir : Bool       -- isfinite(DXSL.squaredNorm()) (IS:4528)
  exhausted : Bool       -- kkt_exhausted (IS:4281-4285, 4482-4484)
  lad : LadderRes        -- the main ladder (meaningful iff good)
  active : Bool          -- restoration_->is_active() at IS:4736/4754/4849/4854
  nestedActive : Bool    -- the IS:4375 snapshot
  recentered : Bool      -- resto_recentered_ (IS:1833-1839)
  acceptable : Bool      -- interior_point_iterate_acceptable(Citer) (IS:102-108)
  resto : RestoMode
  permitted : Bool       -- entry_permitted at IS:4755 / IS:4855
  softReduced : Bool     -- try_soft_feasibility_step (IS:1865-1927)

def DispIn.good (x : DispIn) : Bool := !x.noNum && x.finiteDir

structure DispOut where
  cls : StepClass
  α : ℝ
  dir : DirTag
  accepted : Bool        -- Citer.accepted after the dispatch
  notify : Bool          -- recovery_->notify_step_accepted() (IS:4962)
  enter : Bool           -- dispatch_restoration_entry ran

/-- **The dispatch**, a total function (match-complete; condition 3). `o` is the chain's answer,
read only on the dispatched arm. -/
def dispatch (cfg : Cfg) (x : DispIn) (o : ChainOut) : DispOut :=
  if (x.exhausted && x.good) || (x.noNum && x.numeric) then                       -- IS:4733
    if x.noNum && x.numeric && !x.active && x.acceptable then
      ⟨.inertiaAcceptableStop, 0, .main, false, false, false⟩                        -- IS:4735-4741
    else if x.nestedActive && !x.recentered then
      ⟨.inertiaRecenter, 0, .main, false, false, false⟩                              -- IS:4742-4751
    else if x.resto ≠ .off && !x.active && x.permitted then
      ⟨.inertiaEntry, 0, .main, false, false, true⟩                                  -- IS:4753-4763
    else if x.noNum && x.numeric then
      ⟨.noNumericsAbort, 0, .main, false, false, false⟩                              -- IS:4764-4768
    else ⟨.singularAbort, 0, .main, false, false, false⟩                              -- IS:4769-4774
  else if !x.good then
    if x.noNum then ⟨.noDirHard, 0, .main, false, false, false⟩                      -- IS:4520, 5077
    else ⟨.noDirNonfinite, 0, .main, false, false, false⟩                            -- IS:4644, 5041
  else
    match x.lad.acc with
    | some (j, _) =>                                                                -- IS:4955-4963
      if cfg.lsNone then ⟨.lsNoneAccept, 1, .main, true, true, false⟩
      else ⟨.strategyAccept j, x.lad.α, .main, true, true, false⟩
    | none =>                                                                       -- IS:4777-4954
      match o.act with
      | .asIs =>
        if x.nestedActive && o.depth = .unresolved && !x.recentered then
          ⟨.asIsRecenter, 0, .main, false, false, false⟩                             -- IS:4807-4810
        else if 0 < x.lad.uneval + o.uneval then
          if !x.active && x.acceptable then
            ⟨.unevalAcceptableStop, 0, .main, false, false, false⟩                   -- IS:4849-4853
          else if x.resto ≠ .off && !x.active && x.permitted then
            ⟨.unevalEntry, 0, .main, false, false, true⟩                             -- IS:4854-4864
          else ⟨.unevalAbort, 0, .main, false, false, false⟩                         -- IS:4865-4884
        else if o.depth = .wd then
          (if o.wdOut = some .armedO then ⟨.wdArmCommit, o.α, .main, true, false, false⟩
           else ⟨.wdRelaxCommit, o.α, .main, true, false, false⟩)                    -- IS:4786, 4886
        else ⟨.exhaustCommit, o.α, .main, false, false, false⟩                        -- IS:4786, 4886
      | .retry =>                                                                   -- IS:4887-4890
        if o.depth = .soc then ⟨.socAccept, o.α, o.dir, true, false, false⟩
        else if o.depth = .ext then ⟨.extAccept, o.α, o.dir, true, false, false⟩
        else ⟨.wdRevert, 0, .main, true, false, false⟩
      | .switchFeas => ⟨.switchEntry, 0, .main, false, false, true⟩                   -- IS:4891-4913
      | .soft =>
        if x.softReduced then ⟨.softStep, 1, .main, true, false, false⟩               -- IS:4933-4938
        else ⟨.softEscalate, 0, .main, false, false, true⟩                            -- IS:4939-4944
      | .giveUp => ⟨.giveUp, 0, .main, false, false, false⟩                           -- IS:4947-4950

/-- The whole of one iteration's step selection, given oracle answers. -/
structure StepIn where
  cfg : Cfg
  cur : Meas
  dd : ℝ
  ans : ℕ → Rung
  chainAns : ChainAns
  chainIn : LadderRes → ChainIn
  st : ChainSt
  disp : LadderRes → DispIn

def StepIn.lad (z : StepIn) : LadderRes := ladder z.cfg.d z.cfg.m z.cfg.lsNone z.cur z.dd z.ans z.st.A
def StepIn.out (z : StepIn) : ChainOut :=
  chainRun z.cfg (chainShape z.cfg) (z.chainIn z.lad) z.chainAns { z.st with A := z.lad.A }
def StepIn.res (z : StepIn) : DispOut := dispatch z.cfg (z.disp z.lad) z.out

/-- Well-formedness of a step input: the dispatch reads the same ladder, the chain reads the
same ladder, and the iteration has a usable direction when the ladder is read. -/
def StepIn.wf (z : StepIn) : Prop :=
  z.cfg.valid ∧ (z.disp z.lad).lad = z.lad ∧ (z.chainIn z.lad).lad = z.lad ∧
  (z.chainIn z.lad).cur = z.cur ∧ (z.chainIn z.lad).dd = z.dd ∧
  (z.chainIn z.lad).active = (z.disp z.lad).active ∧ (z.cfg.resto = .off → (z.disp z.lad).active = false)

def testedMain (z : StepIn) : List (ℝ × Verdict) :=
  z.lad.tested ++ (z.out.tested.filterMap fun p => if p.1 = .main then some p.2 else none)

/-- The acceptance state the iteration leaves behind (before any entry notification). -/
def StepIn.finalA (z : StepIn) : AccS :=
  match z.lad.acc with
  | some _ => z.lad.A
  | none => z.out.st.A

/-- The iteration's acceptance events, in order (main ladder, then the chain if dispatched). -/
def StepIn.events (z : StepIn) : List AccEv :=
  z.lad.tests.map AccEv.test ++
    (match z.lad.acc with | some _ => [] | none => z.out.tests.map AccEv.test)

/-- The shipped defaults relevant to P1 (OPT:187, 223, 236, 244, 248, 255, 257, 260). -/
def defaultCfg (tol : ℝ) : Cfg :=
  ⟨.filter, 2, 2, 0, 0, false, .off, 2, false, tol⟩

end

end IpmDriverP1
```

## 3. Constructor list: labels, anchors, guards, reads/writes, invalidation

Label numbers refer to `../contracts/ipm-driver-conformance-labels.md`. "Invalidated by" is the
one-line answer to "what code change makes this arm stop describing the code" (condition 2).

### 3.1 The acceptance test `accTest` (IG:1818-1892) and its helpers

| arm | label | anchor | guard | reads → writes | invalidated by |
|---|---|---|---|---|---|
| disarm | — | IG:1827 | every call | → `armed := false` | moving the disarm below a return, or a test that does not disarm |
| `lazyInit` | 6 | IG:1831-1837; IG:1900-1903 (funnel), IG:2039-2048 (filter) | `¬init` | `cur.θ` → `init, θmin, θmax`; funnel `τ := max(1, 1.5θ₀)`; filter live book := empty | a change to `kThetaMin/MaxFact`, to `initialize_bounds`, or a second init trigger |
| ceiling | 3 `/CEILING` | IG:1842-1845 | `θmax < trial.θ` | → `rej ceiling`; `lastF` untouched (IG:2128-2129) | reordering ceiling after membership; touching `lastF` on a ceiling |
| membership | 3 `/MEMBERSHIP` | IG:1849-1863; IG:2090-2099, FA:41-48 (filter); IG:1919-1925 (funnel) | `¬member` | `spec := switching ? armijo : hprog` → filter `lastF := spec` | changing the speculative-T1 attribution or the dominance test |
| F-type accept | 4 `/F` | IG:1866-1875 | `member ∧ switching ∧ armijo` | → `save`; `register(h=false)`; `armed := true` | a change to Eq. (19)/(20) (IG:1795-1816) or to the save/register order |
| F-type reject | 3 `/ARMIJO` | IG:1877-1878 | `member ∧ switching ∧ ¬armijo` | → filter `lastF := false` | as above |
| H-type accept | 4 `/H` | IG:1883, 1888-1891 | `member ∧ ¬switching ∧ hprog` | → `save`; `register(h=true)`; `armed := true` | a change to `is_h_type_progress_acceptable` (IG:2101-2109 / IG:1927-1933) |
| H-type reject | 3 `/HPROG` | IG:1883-1886 | `member ∧ ¬switching ∧ ¬hprog` | → filter `lastF := false` | as above |
| `filterRegister` | 4 `·CLEAR`, 7 | IG:2133-2163 | on any accept | `nres < 5 ∧ lastF` → `succ+1`; at 5: `F := [], nres+1, succ := 0`; else `succ := 0`; then `lastF := false`; `h` → augment with the **current** pair | a change to the trigger/cap constants (FA:27, 30) or to the order clear → augment |
| `funnelRegister` | 4 | IG:1935-1950 | on any accept | `h ∧ θt ≤ θc` → `τ := max(βτ, κθc + (1−κ)θt)`; `h ∧ θt > θc` → `τ := βτ`; `¬h` → unchanged | a change to Uno strategy 1 or to `kFunnelBeta/Kappa` |

### 3.2 Epoch operations and the `AccEv` alphabet

| constructor | label | anchor | guard | writes | invalidated by |
|---|---|---|---|---|---|
| `AccEv.test` / `accTest` | 2–7 | IG:1818-1892 | each judged rung, any ladder (main, SOC, extended) | §3.1 | a new caller of `is_iterate_acceptable` outside the three ladders |
| `AccEv.muReset` / `resetOp` | 43 | IS:4454-4456 → IG:1772-1776, 1905-1917, 2050-2070 | `mu_event` (BG-2, BG-3) | `init, armed := false`; live := fresh; stash dropped iff `¬inFeas` | a new `acceptance_->reset()` site (BG-7 census) or a phase-aware change to `reset_bounds` |
| `PhaseFresh` | 44 | IS:7004 | phase start, `¬inFeas` (teardown, IS:5277-5310) | as `resetOp` | carrying acceptance state across phases |
| `AccEv.enter` / `enterOp` | 45 | IS:1593 → IG:1982-2005 / 2221-2254 | an entry (DP-4); `none` iff `inFeas` (the `logic_error`) | funnel `τstash := τ`; filter augment(entry) then stash := live; `inFeas := true`; `reset()` | augmenting after stashing, or not calling `reset()` |
| `AccEv.resume` / `resumeOp` | 46 | IS:1675 → IG:2007-2031 / 2256-2295 | an exit (DP-5); `none` iff `¬inFeas` | funnel `τ := κ·τstash + (1−κ)θ`; filter live := stash, augment(exit); `armed := false`; `inFeas := false`; **`init` untouched** | re-arming lazy init at the exit (that would remove F-2) |
| `AccEv.retract` / `retractOp` | 47 | IS:3279 → IG:1778-1783, 1957, 2176-2181 | `armed` | live := `ret` (filter book / funnel width); `armed := false` | saving less than `register` moves; a second retraction caller (DP-12) |

### 3.3 The ladder (`ladderGo`, `ladder`; IG:999-1095)

| arm | label | anchor | guard | reads → writes | invalidated by |
|---|---|---|---|---|---|
| `lsNone` | 1 | IG:1007-1011 | `lsmode = kNone` | → accepted, α = 1, no test | a line search under `kNone` |
| `.uneval` | 2 | IG:1051-1065 | `j < m`, the rung threw | → `α := α/d`, `uneval+1`, `firstRej := j` if unset; no test; `θFirstRej` unset | catching more than `EvaluationError`; recording θ on an un-evaluable rung |
| judged accept | 4 | IG:1066-1081 | `j < m`, `accTest` accepts | `(cur, trial, −α·dd, α)` → `acc := (j, v)`, `α` kept, `A` | dividing before the break; a different `pred` (IG:1070-1072) |
| judged reject | 3 | IG:1082-1092 | `j < m`, `accTest` rejects | → `α := α/d`, `A`, `θFirstRej` iff first | a change to the self-referential first-rejection selects |
| exhaust | 5 | IG:1046, 1094 | fuel 0 | → `α = (1/d)^m` (IFP-1), `acc = none` | a different return on exhaustion (e.g. 0, or the last tested rung) |

### 3.4 The cap (`CapS`; IS:3041-3058, 3253-3283, 5183-5197)

| op | label | anchor | guard | writes | invalidated by |
|---|---|---|---|---|---|
| `capCommit` | — | IS:5183-5197 | every commit | `rbValid := α > 0 ∧ ¬active`; snapshot `rbα, rbCap`; `pending := α > 0` | snapshotting on restoration steps; a cap that ignores α |
| `capClean` | 50 | IS:3253-3259 | clean screen ∧ `pending` | `cap := 1` | keeping the cap after a clean screen |
| `capRollback` some | 48 | IS:3261-3282 | `rbValid ∧ rbCap·rbα/d ≥ floor` | `cap := next`, `rbValid := false` | a different `next_cap` or floor (IFP-2) |
| `capRollback` none | 49 | IS:3263-3268 | `¬rbValid ∨ next < floor` | phase abort (P2) | as above |

### 3.5 The recovery chain (`chainRun`; IS:1256-1285, IG:1384-1764)

| arm | label | anchor | guard | writes | invalidated by |
|---|---|---|---|---|---|
| `.noop` | — | NR:39 | shape `Noop` | asIs, unresolved | a stateful Noop |
| `socLink` skip | 8 | IG:1412-1413, 1430-1438 | `¬socTrigger` / seed un-evaluable | asIs (seed: `uneval := 1`) | a different trigger (ISOC:49-56) |
| `socGo` accept | 9 | IG:1494-1496 | correction `k`'s ladder accepts | retry, `dir := soc k`, `α := α_soc` | committing anything but `(dsoc, α_soc)` |
| `socGo` stop | 10 | IG:1452-1453, 1501-1503, 1512-1514; ISOC:62-67 | non-finite / no θ / accumulation un-evaluable / stagnation / cap | asIs | a change to `kSocViolationDecrease` or the loop driver |
| `extGo` accept | 11 | IG:1565-1568 | call `k`'s ladder accepts | retry, `α := scale_k·α_k`, main | restarting `scale` at 1, or re-applying FTB |
| `extGo` exhausted | 12 | IG:1575-1577 | fuel 0 | asIs, **`α` untouched** | writing `alpha` on exhaustion (F-1 would change) |
| `.chained` | — | IG:1665-1691 | SOC then extended | first non-asIs wins (depth 0/1); else unresolved | reordering the links |
| `.watchdog` forward | 13 | IG:1593-1603, 1622-1631 | `step` gives `accumulate`/`progress` | `W := step…`; inner chain | feeding the machine after delegating |
| `.watchdog` armed / relax | 14, 15 | IG:1605-1620 | `armedO` / `relax` | `W`; asIs, depth wd, **inner chain not consulted** | consulting the inner chain while armed (F-7 would change) |
| `.watchdog` revert | 16 | IG:1633-1656 | `revert` | `W`; retry, α := 0 (snapshot installed: opaque) | restoring A, μ or R at revert |
| `.feasSwitch` pass | 17 | IG:1722-1741 | resolved, or active, or `¬entryPermitted` | inner answer unchanged | a different discriminator than `resolved_depth` |
| `.feasSwitch` soft | 18 | IG:1755-1758 | nested ∧ `soft+1 ≤ 10` | `soft+1`; act soft, depth resto | `kMaxSoftRestoIters`; soft for proximal |
| `.feasSwitch` switch | 19 | IG:1747, 1763 | proximal ∨ `soft+1 > 10` | act switch, depth resto | as above |

### 3.6 The dispatch leaves (`StepClass`; IS:4644-4963)

| constructor | label | anchor | guard (model) | α / writes | invalidated by |
|---|---|---|---|---|---|
| `strategyAccept j` | 20 | IS:4955-4963 | good, `¬exhausted`, ladder accepted at `j`, `¬lsNone` | `α = (1/d)^j`; notify | forcing rejection elsewhere, or notifying on rescues |
| `lsNoneAccept` | 21 | IS:4955-4963 | as 20 with `lsNone` | α = 1; notify | — |
| `exhaustCommit` | 22 | IS:4786-4886 | chain asIs, unresolved, no re-centre, `ue = 0` | `α = lad.α`, accepted false | any new arm between IS:4786 and IS:4886 |
| `wdArmCommit` / `wdRelaxCommit` | 23 / 24 | IS:4786-4886 | asIs, depth wd, `ue = 0`; `wdOut = armedO` / `relax` | `α = lad.α`, accepted true | as 22 |
| `socAccept` / `extAccept` / `wdRevert` | 25 / 26 / 27 | IS:4887-4890 | retry by depth soc / ext / wd | link's α (revert: 0) | a post-`kRetry` check (e.g. on eval errors) |
| `switchEntry` | 28 | IS:4891-4913 | act switch | α := 0; entry | — |
| `softStep` / `softEscalate` | 29 / 30 | IS:4914-4945 | act soft; `softReduced` / not | α := 1, accepted / α := 0; entry | a strategy test on the soft step |
| `asIsRecenter` | 31 | IS:4807-4810 | asIs, nested-active snapshot, unresolved, `¬recentered` | α := 0 | the re-centre budget (IS:1833-1839) |
| `unevalAcceptableStop` / `unevalEntry` / `unevalAbort` | 32 / 33 / 34 | IS:4811-4884 | asIs, `ue > 0`, then acceptable-outside-restoration / entry permitted / neither | α := 0 | the eval-error window (TE-12) or the order stop → entry → abort |
| `inertiaAcceptableStop` | 35 | IS:4735-4741 | `numeric no-numerics ∧ ¬active ∧ acceptable` | α := 0 | — |
| `inertiaRecenter` | 36 | IS:4742-4751 | `(exhausted ∧ good) ∨ numeric`, nested-active snapshot, `¬recentered` | α := 0 (**A keeps any phantom registration**) | undoing or skipping the ladder on an exhausted factorization |
| `inertiaEntry` | 37 | IS:4752-4763 | as 36 without re-centre, restoration inactive, permitted | α := 0; entry (stashes the phantom-registered A) | as 36 |
| `noNumericsAbort` / `singularAbort` | 38 / 39 | IS:4764-4774 | as 37 refused; numeric / exhausted | α := 0; halt (P2) | — |
| `noDirNonfinite` / `noDirHard` | 40 / 41 | IS:4644-4646, 4520 | `¬good`, outside the inertia arm; finite-dir failure / hard backend | α := 0 (no dispatch) | dispatching on a non-finite direction |
| `giveUp` | 42 | IS:4947-4950 | act giveUp | throws (unreachable, `chain_never_gives_up`) | a link that gives up |

## 4. Theorem signatures P1 will prove (41; verbatim, type-checked with `sorry` bodies)

```lean
-- ── IF-1: the acceptance sub-machines and the sharpened clear budget ──

theorem nres_le_max (A0 : AccS) (h0 : PhaseFresh A0) (es : List AccEv) (A : AccS) (n : ℕ)
    (hr : accRun A0 es = some (A, n)) :
    ∀ c l s r, A = .filter c l s r → l.nres ≤ kMaxResets ∧ s.nres ≤ kMaxResets := …

theorem clear_only_on_filter_accept (A : AccS) (t : TestIn) (h : (accTest A t).2.2 = true) :
    (accTest A t).1.isAcc = true ∧ ∃ c l s r, (accTest A t).2.1 = .filter c l s r := …

theorem retract_restores_saved (A : AccS) (ha : A.core.armed = true) (c : Core) (l s r : FBook)
    (hA : A = .filter c l s r) : retractOp A = .filter { c with armed := false } r s r := …

theorem funnel_no_clears (A0 : AccS) (τ τs τr : WithTop ℝ) (c : Core)
    (h0 : A0 = .funnel c τ τs τr) (es : List AccEv) (A : AccS) (n : ℕ)
    (hr : accRun A0 es = some (A, n)) : n = 0 := …

/-- F-2 as a lemma: a resume that finds `init = false` (no test since the last reset) is wiped
by the next test's lazy init — the restored filter is emptied (reset counter zeroed) or the
re-based funnel width is replaced by `max(1, 1.5·θ₀)`. -/
theorem lazy_wipe_after_testless_episode (A B : AccS) (x : Meas) (θ0 : ℝ)
    (hr : resumeOp A x = some B) (hinit : A.core.init = false) :
    (lazyInit B θ0).core.init = true ∧
    (∀ c l s r, lazyInit B θ0 = .filter c l s r → l = FBook.empty) ∧
    (∀ c τ ts tr, lazyInit B θ0 = .funnel c τ ts tr →
      τ = ((max kTauBar (kKappaBar * θ0) : ℝ) : WithTop ℝ)) := …

/-- F-3 mechanism: a μ-event reset followed by an entry with no intervening test stashes the
funnel width `⊤`, and the exit re-base keeps it `⊤`. -/
theorem funnel_inf_stash_persists (c : Core) (τ τs τr : WithTop ℝ) (hc : c.inFeas = false)
    (e x : Meas) (B C : AccS) (hB : enterOp (resetOp (.funnel c τ τs τr)) e = some B)
    (hC : resumeOp B x = some C) :
    ∃ c' τr', C = .funnel c' ⊤ ⊤ τr' := …

theorem enter_logic_error_iff (A : AccS) (e : Meas) : enterOp A e = none ↔ A.core.inFeas = true := …

theorem resume_logic_error_iff (A : AccS) (x : Meas) :
    resumeOp A x = none ↔ A.core.inFeas = false := …

theorem enters_le_budget (Mr : ℕ) (es : List AccEv) (h : GatedEnters Mr es) : nEnter es ≤ Mr := …

/-- **IF-1 sharpened, trace form.** Clears in one phase ≤ 5·(1 + E_μ + E_f) + R. -/
theorem if1_clears_le (A0 : AccS) (h0 : PhaseFresh A0) (es : List AccEv) (A : AccS) (n : ℕ)
    (hr : accRun A0 es = some (A, n)) :
    n ≤ 5 * (1 + nMu es + nEnter es) + nRetract es := …

/-- **IF-1 sharpened, budget form**: E_f ≤ Mr. -/
theorem if1_sharpened (Mr : ℕ) (A0 : AccS) (h0 : PhaseFresh A0) (es : List AccEv)
    (hg : GatedEnters Mr es) (A : AccS) (n : ℕ) (hr : accRun A0 es = some (A, n)) :
    n ≤ 5 * (1 + nMu es + Mr) + nRetract es := …

/-- The old IpmFilterBudget shape follows (V1/V2 no longer hypotheses): with
`m := E_μ + E_f + R` the clears are ≤ 5·(m + 1). -/
theorem if1_implies_budget_form (A0 : AccS) (h0 : PhaseFresh A0) (es : List AccEv) (A : AccS)
    (n : ℕ) (hr : accRun A0 es = some (A, n)) :
    n ≤ 5 * ((nMu es + nEnter es + nRetract es) + 1) := …

-- ── The ladder ──

theorem ladder_trace (d : ℝ) (m : ℕ) (cur : Meas) (dd : ℝ) (ans : ℕ → Rung) (A : AccS) :
    accRun A ((ladder d m false cur dd ans A).tests.map AccEv.test) =
      some ((ladder d m false cur dd ans A).A, (ladder d m false cur dd ans A).clears) := …

theorem ladder_accept_rung (cfg : Cfg) (hv : cfg.valid) (cur : Meas) (dd : ℝ) (ans : ℕ → Rung)
    (A : AccS) (j : ℕ) (v : Verdict) (h : (ladder cfg.d cfg.m false cur dd ans A).acc = some (j, v)) :
    j < cfg.m ∧ v.isAcc = true ∧ (ladder cfg.d cfg.m false cur dd ans A).α = (1 / cfg.d) ^ j ∧
    ∀ i < j, ans i = .uneval ∨
      ∃ tr c, ans i = .judged tr ∧ ((1 / cfg.d) ^ i, Verdict.rej c) ∈
        (ladder cfg.d cfg.m false cur dd ans A).tested := …

theorem ladder_exhaust_alpha (cfg : Cfg) (hv : cfg.valid) (cur : Meas) (dd : ℝ) (ans : ℕ → Rung)
    (A : AccS) (h : (ladder cfg.d cfg.m false cur dd ans A).acc = none) :
    (ladder cfg.d cfg.m false cur dd ans A).α = (1 / cfg.d) ^ cfg.m ∧
    ∀ p ∈ (ladder cfg.d cfg.m false cur dd ans A).tested, p.2.isAcc = false := …

theorem ladder_tested_alphas (cfg : Cfg) (hv : cfg.valid) (cur : Meas) (dd : ℝ) (ans : ℕ → Rung)
    (A : AccS) (p : ℝ × Verdict) (hp : p ∈ (ladder cfg.d cfg.m false cur dd ans A).tested) :
    ∃ i < cfg.m, p.1 = (1 / cfg.d) ^ i ∧ ∃ tr, ans i = .judged tr := …

theorem ladder_exhaust_disarmed (cfg : Cfg) (cur : Meas) (dd : ℝ) (ans : ℕ → Rung) (A : AccS)
    (h : (ladder cfg.d cfg.m false cur dd ans A).acc = none)
    (hj : (ladder cfg.d cfg.m false cur dd ans A).tested ≠ []) :
    (ladder cfg.d cfg.m false cur dd ans A).A.core.armed = false := …

theorem ladder_all_uneval_frame (cfg : Cfg) (cur : Meas) (dd : ℝ) (ans : ℕ → Rung) (A : AccS)
    (h : ∀ i < cfg.m, ans i = .uneval) :
    (ladder cfg.d cfg.m false cur dd ans A).A = A ∧
    (ladder cfg.d cfg.m false cur dd ans A).uneval = cfg.m ∧
    (ladder cfg.d cfg.m false cur dd ans A).θFirstRej = none := …

/-- SOC's trigger needs a JUDGED rung-0 rejection (an un-evaluable rung 0 leaves θ unset). -/
theorem soc_needs_judged_rung0 (cfg : Cfg) (cur : Meas) (dd : ℝ) (ans : ℕ → Rung) (A : AccS)
    (θ : ℝ) (h0 : (ladder cfg.d cfg.m false cur dd ans A).firstRej = some 0)
    (hθ : (ladder cfg.d cfg.m false cur dd ans A).θFirstRej = some θ) :
    ∃ tr, ans 0 = .judged tr ∧ tr.θ = θ := …

-- ── The cap ──

theorem cap_bounds_inv (cfg : Cfg) (hv : cfg.valid) (s : CapS)
    (hrb : s.rbValid = true → s.rbCap ≤ 1 ∧ 0 < s.rbα ∧ s.rbα ≤ 1) (s' : CapS)
    (h : capRollback cfg s = some s') : capFloor cfg ≤ s'.cap ∧ s'.cap ≤ 1 := …

theorem rollback_admitted_after_accept (cfg : Cfg) (hv : cfg.valid) (s : CapS) (hc : s.cap = 1)
    (j : ℕ) (hj : j < cfg.m) : capRollback cfg (capCommit s ((1 / cfg.d) ^ j) false) ≠ none := …

/-- An exhaustion-type commit (α = d^{-m}) is never rolled back (exact over ℝ; IFP-2 for FP). -/
theorem rollback_refused_after_exhaust (cfg : Cfg) (hv : cfg.valid) (s : CapS) (hc : s.cap ≤ 1)
    (hc0 : 0 < s.cap) : capRollback cfg (capCommit s ((1 / cfg.d) ^ cfg.m) false) = none := …

-- ── The chain and the dispatch ──

theorem chain_trace (cfg : Cfg) (c : Chain) (i : ChainIn) (a : ChainAns) (s : ChainSt) :
    accRun s.A ((chainRun cfg c i a s).tests.map AccEv.test) =
      some ((chainRun cfg c i a s).st.A, (chainRun cfg c i a s).clears) := …

/-- No link produces `kGiveUp` (DP-13): the dispatch's `giveUp` arm is unreachable. -/
theorem chain_never_gives_up (cfg : Cfg) (c : Chain) (i : ChainIn) (a : ChainAns) (s : ChainSt) :
    (chainRun cfg c i a s).act ≠ .giveUp := …

theorem step_trace (z : StepIn) (hz : z.wf) (hls : z.cfg.lsNone = false) :
    ∃ n, accRun z.st.A z.events = some (z.finalA, n) := …

/-- The exhausted-inertia dispatch never commits (α = 0 on every arm). -/
theorem inertia_dispatch_alpha_zero (cfg : Cfg) (x : DispIn) (o : ChainOut)
    (h : ((x.exhausted && x.good) || (x.noNum && x.numeric)) = true) :
    (dispatch cfg x o).α = 0 := …

/-- With line-search mode `kNone` the chain is never dispatched: every usable, non-exhausted
iteration is a plain (notified) accept at α = 1 (IpmStepRules Y3, `kNone_dispatch_never`). -/
theorem lsNone_never_dispatches (z : StepIn) (hz : z.wf) (hls : z.cfg.lsNone = true)
    (hg : (z.disp z.lad).good = true) (hk : (z.disp z.lad).exhausted = false)
    (hn : ((z.disp z.lad).noNum && (z.disp z.lad).numeric) = false) :
    z.res.cls = .lsNoneAccept ∧ z.res.α = 1 ∧ z.res.notify = true := …

/-- `notify_step_accepted` fires exactly on a plain accept: SOC/extended/watchdog rescues and
soft steps are never notified (F-7; IR-4 W2 refinement). -/
theorem notify_iff_plain_accept (cfg : Cfg) (x : DispIn) (o : ChainOut) :
    (dispatch cfg x o).notify = true ↔
      ((∃ j, (dispatch cfg x o).cls = .strategyAccept j) ∨
        (dispatch cfg x o).cls = .lsNoneAccept) := …

/-- A SOC- or extended-rescued iteration with the watchdog on stepped the machine (accumulate or
progress) and was not notified (F-7). -/
theorem rescue_fed_not_notified (z : StepIn) (hz : z.wf) (hwd : z.cfg.wd = true)
    (h : z.res.cls = .socAccept ∨ z.res.cls = .extAccept) :
    (z.out.wdOut = some .accumulate ∨ z.out.wdOut = some .progress) ∧ z.res.notify = false := …

/-- Retraction alignment (the P1 half of design `retract_aligns`): after a commit that moved
the point, the retraction is armed exactly when that commit was strategy-judged — provided
the main ladder made at least one judged test this iteration. -/
theorem armed_after_commit (z : StepIn) (hz : z.wf) (hls : z.cfg.lsNone = false)
    (htest : z.lad.tests ≠ []) (hα : 0 < z.res.α) :
    z.finalA.core.armed = true ↔
      ((∃ j, z.res.cls = .strategyAccept j) ∨ z.res.cls = .socAccept ∨
        z.res.cls = .extAccept) := …

-- ── IC-1 / F3: the exhaustion-commit exposure, both regimes ──

/-- Commit-α census (design `commit_alpha_cases`). -/
theorem commit_alpha_cases (z : StepIn) (hz : z.wf) (hα : 0 < z.res.α) :
    (∃ j < z.cfg.m, z.res.cls = .strategyAccept j ∧ z.res.α = (1 / z.cfg.d) ^ j) ∨
    (z.res.cls = .lsNoneAccept ∧ z.res.α = 1) ∨
    ((z.res.cls = .exhaustCommit ∨ z.res.cls = .wdArmCommit ∨ z.res.cls = .wdRelaxCommit) ∧
      z.res.α = (1 / z.cfg.d) ^ z.cfg.m ∧ z.res.dir = .main) ∨
    (z.res.cls = .socAccept ∧ ∃ k < z.cfg.soc, z.res.dir = .soc k) ∨
    (z.res.cls = .extAccept ∧ z.res.dir = .main ∧
      ∃ k < z.cfg.ext, ∃ j < z.cfg.m, z.res.α = (1 / z.cfg.d) ^ (z.cfg.m * (k + 1) + j)) ∨
    (z.res.cls = .softStep ∧ z.res.α = 1) := …

/-- **Regime (i), `max_extended_backtracks = 0` (the shipped default): the exhaustion commit
installs d^{-m} on the main direction and that point was never examined.** -/
theorem exhaust_commit_untested_ext0 (z : StepIn) (hz : z.wf) (hext : z.cfg.ext = 0)
    (h : z.res.cls = .exhaustCommit) :
    z.res.α = (1 / z.cfg.d) ^ z.cfg.m ∧ z.res.dir = .main ∧ z.res.accepted = false ∧
    ∀ p ∈ testedMain z, p.1 ≠ (1 / z.cfg.d) ^ z.cfg.m := …

/-- **Regime (ii), `max_extended_backtracks ≥ 1`, `m ≥ 1`: the committed point WAS examined —
at extended call 0, internal rung 0 — was evaluable, and was REJECTED.** -/
theorem exhaust_commit_tested_rejected (z : StepIn) (hz : z.wf) (hext : 1 ≤ z.cfg.ext)
    (hm : 1 ≤ z.cfg.m) (h : z.res.cls = .exhaustCommit) :
    z.res.α = (1 / z.cfg.d) ^ z.cfg.m ∧ z.lad.uneval + z.out.uneval = 0 ∧
    ∃ c, ((1 / z.cfg.d) ^ z.cfg.m, Verdict.rej c) ∈ testedMain z := …

/-- `m = 0`: the commit is α = 1 and nothing on the main direction was examined, in either
regime (IFP-10's edge; IpmConformed X1). -/
theorem exhaust_commit_m0 (z : StepIn) (hz : z.wf) (hm : z.cfg.m = 0)
    (h : z.res.cls = .exhaustCommit) : z.res.α = 1 ∧ testedMain z = [] := …

/-- The watchdog's relaxed commits bypass the inner chain in BOTH regimes (F-7). -/
theorem wd_commit_untested (z : StepIn) (hz : z.wf)
    (h : z.res.cls = .wdArmCommit ∨ z.res.cls = .wdRelaxCommit) :
    z.res.α = (1 / z.cfg.d) ^ z.cfg.m ∧ z.out.tested = [] ∧
    ∀ p ∈ testedMain z, p.1 ≠ (1 / z.cfg.d) ^ z.cfg.m := …

/-- No fallback-type commit follows an un-evaluable trial anywhere in the iteration. -/
theorem fallback_commit_no_uneval (z : StepIn)
    (h : z.res.cls = .exhaustCommit ∨ z.res.cls = .wdArmCommit ∨ z.res.cls = .wdRelaxCommit) :
    (z.disp z.lad).lad.uneval + z.out.uneval = 0 := …

/-- **F3 (ii) quantified**: with restoration configured, the untested fallback commit needs a
refusal — an active phase (nested with the one-shot re-centre spent, or proximal), or an inactive
phase whose entry was refused (near-feasible or budget). -/
theorem exhaust_needs_refusal (z : StepIn) (hz : z.wf) (hres : z.cfg.resto ≠ .off)
    (hsnap : (z.disp z.lad).nestedActive = true → (z.disp z.lad).active = true)
    (h : z.res.cls = .exhaustCommit) :
    ((z.disp z.lad).active = true ∧
      ((z.disp z.lad).nestedActive = false ∨ (z.disp z.lad).recentered = true)) ∨
    ((z.disp z.lad).active = false ∧
      ¬ entryPermitted z.cfg (z.chainIn z.lad).θc (z.chainIn z.lad).entries) := …

/-- **F3: the shipped restore trigger is ladder exhaustion** (not WB05 (18)). -/
theorem chain_entry_needs_exhaustion (z : StepIn) (hz : z.wf)
    (h : z.res.cls = .switchEntry ∨ z.res.cls = .softStep ∨ z.res.cls = .softEscalate) :
    (z.disp z.lad).good = true ∧ (z.disp z.lad).exhausted = false ∧ z.lad.acc = none ∧
    z.out.depth = .resto ∧ entryPermitted z.cfg (z.chainIn z.lad).θc (z.chainIn z.lad).entries := …

-- ── Findings stated as witnesses (RULE-LEVEL) and rule-5 consistency ──

/-- **Phantom registration (RULE-LEVEL).** On an exhausted inertia ladder the line search still
runs and may register an H-type accept; the verdict is then forced false and α := 0. The funnel
width can drop below the θ of the (unmoved) current point. -/
theorem phantom_register_breaks_membership :
    ∃ (c : Core) (τ τs τr : WithTop ℝ) (t : TestIn),
      (accTest (.funnel c τ τs τr) t).1 = .accH ∧ ((t.cur.θ : ℝ) : WithTop ℝ) ≤ τ ∧
      ∃ c' τ', (accTest (.funnel c τ τs τr) t).2.1 = .funnel c' τ' τs τ ∧
        τ' < ((t.cur.θ : ℝ) : WithTop ℝ) := …

/-- At the shipped defaults, a well-formed step input reaching the untested exhaustion commit
exists (DEGENERATE witness: every rung judged and rejected at the θ_max ceiling). -/
theorem consistency_default_exhaust (tol : ℝ) (htol : 0 < tol) :
    ∃ z : StepIn, z.wf ∧ z.cfg = defaultCfg tol ∧ z.res.cls = .exhaustCommit := …

/-- Regime (ii) is inhabited: extended backtracking on, the committed point tested and rejected. -/
theorem consistency_ext_exhaust (tol : ℝ) (htol : 0 < tol) :
    ∃ z : StepIn, z.wf ∧ z.cfg = { defaultCfg tol with ext := 1 } ∧
      z.res.cls = .exhaustCommit := …
```

### 4.1 What the IF-1 and IC-1/F3 signatures say, in words

- **`if1_clears_le`**: on any acceptance-event trace of one phase that the operations accept
  (no `logic_error`), the number of heuristic filter clears is at most
  `5·(1 + E_μ + E_f) + R` (μ-resets, entries, retractions counted on the trace). The proof is a
  credit invariant: `clears + credit(live) + [inFeas]·(5 − stash.nres) ≤ 5·(opened) + R`, where
  `credit(live) = 5 − live.nres` if `init`, else `5`. The `else 5` term is what absorbs the
  post-resume lazy wipe (design correction 3). **`if1_sharpened`** replaces `E_f` by `Mr` under
  `GatedEnters` (DP-3/DP-4; the stall door is the named hypothesis until P2). **`if1_implies_budget_form`**
  recovers `IpmFilterBudget`'s `5·(m + 1)` with `m = E_μ + E_f + R` and no epoch/cap hypotheses.
- **`exhaust_commit_untested_ext0`** (regime (i), the shipped default `max_extended_backtracks = 0`):
  the exhaustion commit installs `(1/d)^m` on the main direction and no acceptance test of the
  iteration examined that point. **`exhaust_commit_tested_rejected`** (regime (ii), `ext ≥ 1`,
  `m ≥ 1`): the iteration had **no** un-evaluable trial, and `((1/d)^m, rej c)` is among the main
  direction's tested points: extended call 0, rung 0, evaluated and rejected. **`exhaust_commit_m0`**:
  at `m = 0` the commit is α = 1 and nothing was tested. **`wd_commit_untested`**: the watchdog's
  relaxed commits install `(1/d)^m` untested in both regimes. **`exhaust_needs_refusal`** and
  **`chain_entry_needs_exhaustion`** are F3(ii): the untested commit needs a refusal, and the shipped
  restore trigger is ladder exhaustion. **`rollback_refused_after_exhaust`**: a commit at `(1/d)^m`
  can never be rolled back, so a failed screen of that point ends the phase.

## 5. Existing theorems each P1 theorem discharges or restates

| P1 theorem(s) | existing theorem (module) | effect |
|---|---|---|
| `if1_clears_le`, `if1_sharpened`, `if1_implies_budget_form`, `enters_le_budget` | `budgeted_clears_bound`, `clears_eventually_stop` (IpmFilterBudget) | **V1 (`hepoch`) and V2 (`hcap`) are no longer hypotheses**: the bound is derived from the transcribed filter. Sharper: a retraction costs 1 clear, not a fresh 5-clear epoch as V1 counts it. `clears_eventually_stop` still needs `E_μ` and `R` finite, i.e. a finite phase (μ-events and rollbacks are ≤ 1 per iteration: BG-10, DP-12; the per-iteration composition is P2) |
| `nres_le_max`, `clear_only_on_filter_accept`, `retract_restores_saved` | IpmFilterBudget V2's reading of `filter_acceptance.h:17-30` | V2 becomes a lemma |
| `exhaust_commit_untested_ext0`, `exhaust_commit_tested_rejected`, `exhaust_commit_m0`, `commit_alpha_cases` | `committed_not_tested`, `committed_rung_tested_iff` (IpmConformed) | **X1** (the exhaustion return and what is committed) becomes a driver fact; regime (ii)'s "(rejected, or un-evaluable)" is sharpened to "rejected" (design correction 1); `m ≥ 1` stays explicit (`exhaust_commit_m0` covers `m = 0`) |
| `wd_commit_untested`, `rescue_fed_not_notified`, `notify_iff_plain_accept` | IpmWatchdog **W2** (the feeding discipline) and its F-7 refinement | W2's "fed = dispatched full/forced rejections" is stated as the chain's semantics: rescued iterations are fed and never notified; relaxed commits skip the inner chain |
| `chain_entry_needs_exhaustion`, `exhaust_needs_refusal` | FilterCriticality **IL6R** (trigger shape) and finding **F3** | the trigger is exhaustion, proved; F3(ii)'s commit-as-is needs a refusal, quantified. `wb_cap_cost_theta_stall_exists`'s `commitFb` clause gets its driver-side meaning (`exhaustCommit`, α = `(1/d)^m`); the run-level restatement is P4 (HELD) |
| `ladder_accept_rung`, `ladder_exhaust_alpha`, `ladder_tested_alphas` | FilterCriticality **IL6**, `hΔ1` (ladder from 1, first accepted rung, `α ≤ 1`); **F7** (un-evaluable rungs absorbed as rejections) | derived for the ladder; the run-level `CriticalityRun` coherence is P4 (HELD) |
| `lsNone_never_dispatches` | `kNone_dispatch_never` (IpmStepRules), hypothesis **Y3** | Y3 derived from `ladder`'s `lsNone` arm and the dispatch |
| `lazy_wipe_after_testless_episode` | `mu_tied_wipe_theorem1` / IpmWipe **W2** ("every wipe is an advance wipe") | a non-advance wipe exists (F-2): W2 is refuted in general (design §5); the theorem is the acceptance-level half, the episode route is P2 |
| `funnel_inf_stash_persists` | — (design F-3) | the mechanism, at the acceptance level |
| `armed_after_commit` | design `retract_aligns` (for IU-3, P4) | the P1 half: which commits leave the retraction armed |
| `phantom_register_breaks_membership` | IpmConformed **IU-3** exposure (c) (breaker list) | a breaker the design's "proved complete" list misses (design correction 2); RULE-LEVEL |
| `cap_bounds_inv`, `rollback_*` | — (M8 B5 rollback; no existing theorem) | new |

Nothing in IpmWatchdog is restated: P1 imports its machine and its `revert_characterized` /
`snapshot_invariant_along_relax` stay as they are.

## 6. Hypotheses that remain, and the consistency model (PROCESS rule 5)

**Named hypotheses carried by P1 theorems** (none is an oracle contract):

- `Cfg.valid` (`1 < d`, `0 < feasTol`): validation (OCI:320; common options).
- `StepIn.wf`: the dispatch and the chain read the same ladder, current measures and restoration
  activity (DP-9 is the code-side evidence), and `resto = off → ¬active`.
- `PhaseFresh A0`: the phase starts from `reset()` outside the feasibility phase (IS:7004; the
  teardown IS:5277-5310 guarantees `¬inFeas`).
- `GatedEnters Mr es`: every `enter` on the trace was permitted by the budget. P1's dispatch
  discharges it for the four doors it owns (IS:4760, 4856, 4908, 4940); the stall door (IS:4031)
  is P2.
- `htest` in `armed_after_commit`: the main ladder made a judged test this iteration.
- The integer reading of IFP-10 (`m, soc, ext ≤ INT_MAX`) and the exact-arithmetic reading of
  every IFP row, repeated in the docstrings.

**Consistency model.** `consistency_default_exhaust` exhibits a well-formed step at the shipped
defaults (filter, `m = 2`, `d = 2`, SOC/extended/watchdog off, restoration off) that reaches the
untested exhaustion commit; it is **degenerate** (every rung rejected at the θ_max ceiling).
`consistency_ext_exhaust` does the same with `ext = 1`. Regimes **not** exercised by these witnesses:
the funnel; any accept; SOC with a triggered correction; the watchdog armed; restoration
configured or active (so `exhaust_needs_refusal`'s refusal branches and the soft pre-stage);
the capped path (`step_cap < 1`); `m = 0`; every FP edge (IFP). A non-degenerate witness for the
funnel (`phantom_register_breaks_membership`'s data) is part of the statements.

## 7. Size estimate

| block | Lean lines |
|---|---|
| definitions (§2; the scratch's 640 lines include comments; the watchdog is imported) | ≈ 600 |
| acceptance and epoch lemmas (`nres_le_max` … `resume_logic_error_iff`) | ≈ 110 |
| IF-1 credit invariant and the three bounds (+ `enters_le_budget`) | ≈ 170 |
| ladder lemmas (one generalized `ladderGo` invariant, then the seven corollaries) | ≈ 140 |
| cap | ≈ 40 |
| chain and dispatch lemmas (trace, give-up, notify, rescue, armed, inertia, lsNone) | ≈ 120 |
| IC-1/F3 (the `extGo` scale lemma, the regime theorems, refusal, entry) | ≈ 150 |
| witnesses (phantom, two consistency models) | ≈ 60 |
| **total** | **≈ 1,390 (range 1,200–1,550)** |

This is above the design's 800 for P1 and at or above the 2026-12-14 budget's ≈ 1,200 for P0 + P1 (P0 came
out as Markdown, so the whole budget is P1 Lean). Two trims are available, each a statement
change: (a) make the SOC correction loop an oracle (`socLink` returns a `SubRes` constrained by
SC rows instead of transcribing `socGo`): about −120; (b) move the cap (`CapS` and its three
theorems) to P2, beside the rollback trigger: about −90. With both, ≈ 1,180.

## 8. Findings and design corrections (summary; details in `../contracts/README.md`)

1. IpmConformed's F-1 wording "(rejected, or un-evaluable)" is over-broad: at an exhaustion
   commit nothing in the iteration was un-evaluable, so regime (ii)'s point was evaluated and
   rejected (`exhaust_commit_tested_rejected`).
2. **Phantom registration**: on `kkt_exhausted ∧ GoodStep` the ladder registers accepts that are
   then discarded with α = 0; the funnel width can fall below the unmoved point's θ, and an
   inertia entry stashes it. Missing from design §3.1's breaker list. RULE-LEVEL; reproduce on
   Linux before calling it a defect.
3. IF-1's epoch openings must include the post-resume lazy wipe (F-2); the bound survives via
   the credit invariant.
4. An un-evaluable rung 0 disables SOC (`θ_first` is never written by an un-evaluable rung).
5. Entry-counter anchors: IG:2551 (unreachable from the driver), resets at IG:2511 and IG:2578.
6. SOC corrections ignore the post-rollback step cap.
7. **F-9**: the filter's restoration exit test reads a restoration-phase φ against true-objective
   entries (IS:3545-3547, 3628-3629; IG:2196-2218); the IS:3546 comment holds for the funnel only.
8. The soft step can commit an unevaluated point when the current primal-dual error is exactly 0.
9. Release builds are fast-math (SAFER_FAST); trial/commit bit-identity is codegen-dependent.
10. Integer narrowing of `m`, `max_soc`, `max_extended` (validation checks only `≥ 0`).
11. A no-numerics verdict from the dense guard's re-run comes after the governor ran (μ may
    have moved, a μ-event may have fired), unlike the design's `muUpdate.noNumerics` row (KD-4).

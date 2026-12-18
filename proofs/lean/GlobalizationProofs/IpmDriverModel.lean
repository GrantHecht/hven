import GlobalizationProofs.IpmWatchdog

/-!
# IPM driver model, P1: the acceptance sub-machines (definitions)

**Status: DEFINITIONS ONLY. REVIEWED 2026-12-17. No theorem is stated or proved here** (the §4 theorems
on these definitions are in `IpmDriverModelProofs`). The definitions of
`notes/ipm-driver-p1-statements.md` §2.0–§2.3 (statements note pinned to code `907091f84`),
type-checked. The ladder, the cap, the recovery chain and the dispatch (§2.4–§2.7) are in
`IpmDriverStep`. File abbreviations (IS, IG, SA, FA, FU, AM, ISOC, WD, FSR, IRS, OPT) are in
`contracts/README.md` (IPM section); every anchor is at `907091f84` (re-anchored 2026-12-17 from `d1b883faf`; `contracts/README.md`, IPM section, records the re-anchor).

**Scope.** `acceptance_mode ∈ {kFilter, kFunnel}`, every experimental key at its resolved 0.2.1
default (`ipm.line_search_alpha_min` and `ipm.monotone_barrier` on). The objects are total
functions of their state and of oracle answers; nondeterminism lives in the oracle answers only.

**Tolerance gaps (PROCESS rule 7).** Exact arithmetic over ℝ, with `WithTop ℝ` for the funnel
width's `+∞` sentinel. The code's acceptance comparisons carry the round-off relaxation
`lhs − rhs ≤ 10ε|base|` (WB06 §3.10), which this model does not (IFP-12); every other gap is a
row of `contracts/ipm-floating-point.md`. Papers: WB06 = Wächter and Biegler 2006; KLV 2026 =
Kiessling, Leyffer and Vanaret 2026 (cited by equation number).
-/

namespace GlobalizationProofs

namespace IpmDriver

open scoped Classical

noncomputable section

/-! ## §2.0 Constants (values unchanged from the `f651ed1f8` text; anchors at `907091f84`) -/

def kThetaMinFact : ℝ := 1e-4      -- SA:27
def kThetaMaxFact : ℝ := 1e4       -- SA:31
def kSwDelta : ℝ := 1              -- SA:17
def kSPhi : ℝ := 2.3               -- SA:18
def kSTheta : ℝ := 1.1             -- SA:19
def kEtaPhi : ℝ := 1e-8            -- SA:23
def kGammaTheta : ℝ := 1e-5        -- FA:17
def kGammaPhi : ℝ := 1e-8          -- FA:20
def kObjMaxInc : ℝ := 5            -- FA:29
def kResetTrigger : ℕ := 5         -- FA:32
def kMaxResets : ℕ := 5            -- FA:35
def kBeta : ℝ := 0.9999            -- FU:20
def kKappa : ℝ := 0.5              -- FU:23
def kSocDecrease : ℝ := 0.99       -- ISOC:21
def kWdT : ℕ := 10                 -- WD:25
def kWdM : ℕ := 3                  -- WD:26
def kMaxSoft : ℕ := 10             -- FSR:27
def kNearFeas : ℝ := 0.1           -- IRS:25

/-! ## §2.1 Constants under the key, configuration -/

def kTauBarPub : ℝ := 100          -- FU:29   (KLV 2026 Table 1)
def kKappaBarPub : ℝ := 1.25       -- FU:30
def kKlvDelta : ℝ := 0.999         -- SA:30   (KLV 2026 (10))
def kAlphaMinFrac : ℝ := 0.05      -- FA:25   (WB06 (23))
def kAlphaMinFloor : ℝ := 1e-12    -- AM:39
def kMaxTrials : ℕ := 100          -- AM:48
def kAlmostFeas : ℝ := 1e-2        -- IRS:33  (nested strategy, key)

inductive AccMode | filter | funnel
  deriving DecidableEq

inductive RestoMode | off | prox | nested
  deriving DecidableEq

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

/-! ## Measures, the filter book, the acceptance state -/

structure Meas where
  θ : ℝ
  f : ℝ
  aux : ℝ

def Meas.φ (p : Meas) : ℝ := p.f + p.aux

/-- A margined filter entry `(φ, θ)` (FA:46-63). -/
abbrev Entry := ℝ × ℝ

/-- Filter membership (FA:46-52). -/
def filterAcceptable (F : List Entry) (φ θ : ℝ) : Prop := ∀ e ∈ F, ¬ (e.1 < φ ∧ e.2 < θ)

/-- Augmentation with the margined pair and the dominance prune (FA:57-63). -/
def filterAugment (F : List Entry) (φc θc : ℝ) : List Entry :=
  let a : Entry := (φc - kGammaPhi * θc, (1 - kGammaTheta) * θc)
  F.filter (fun e => !decide (a.1 ≤ e.1 ∧ a.2 ≤ e.2)) ++ [a]

structure FBook where
  F : List Entry
  succ : ℕ
  nres : ℕ
  lastF : Bool

def FBook.empty : FBook := ⟨[], 0, 0, false⟩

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

/-- `k · w` for `k > 0`, with `k · ⊤ = ⊤` (IEEE `k·inf = inf`; IFP-7). -/
def wscale (k : ℝ) : WithTop ℝ → WithTop ℝ
  | ⊤ => ⊤
  | (r : ℝ) => ((k * r : ℝ) : WithTop ℝ)

/-- `κ·a + (1−κ)·b`, `⊤` absorbing in `a` (IFP-7). -/
def wconv (κ : ℝ) : WithTop ℝ → ℝ → WithTop ℝ
  | ⊤, _ => ⊤
  | (a : ℝ), b => ((κ * a + (1 - κ) * b : ℝ) : WithTop ℝ)

/-! ## §2.2 The acceptance test `is_iterate_acceptable` (IG:2266-2361) -/

structure TestIn where
  cur : Meas
  trial : Meas
  predF : ℝ   -- m_f
  α : ℝ       -- the ABSOLUTE step `aMax·α` (IG:1288)

inductive Cause | ceiling | membership | armijo | hprog
  deriving DecidableEq

inductive Verdict | accF | accH | rej (c : Cause)
  deriving DecidableEq

def Verdict.isAcc : Verdict → Bool
  | .accF => true | .accH => true | .rej _ => false

/-- (20). The round-off relaxation is not modelled (IFP-12). -/
def armijo (t : TestIn) : Prop := t.trial.φ ≤ t.cur.φ - kEtaPhi * t.predF

/-- Filter acceptable-to-current (IG:2625-2671). The round-off relaxation is not modelled
(IFP-12). -/
def accToCurrent (φt θt φc θc : ℝ) : Prop :=
  ¬ (φc < φt ∧ kObjMaxInc + (if 10 < |φc| then Real.logb 10 |φc| else 1) < Real.logb 10 (φt - φc))
  ∧ (θt ≤ (1 - kGammaTheta) * θc ∨ φt - φc ≤ -kGammaPhi * θc)

/-- Membership (FA:46-52 filter; IG:2409-2415 funnel). -/
def member : AccS → TestIn → Prop
  | .filter _ l _ _, t => filterAcceptable l.F t.trial.φ t.trial.θ
  | .funnel _ τ _ _, t => ((t.trial.θ : ℝ) : WithTop ℝ) ≤ τ

/-- H-type progress (IG:2625-2671 filter; IG:2422 funnel, `θ_t ≤ β·τ`). -/
def hprog : AccS → TestIn → Prop
  | .filter _ _ _ _, t => accToCurrent t.trial.φ t.trial.θ t.cur.φ t.cur.θ
  | .funnel _ τ _ _, t => ((t.trial.θ : ℝ) : WithTop ℝ) ≤ wscale kBeta τ

/-- `notify_trial_rejected` (IG:2673-2693); the funnel's is the default no-op. -/
def noteRej (A : AccS) (cause : Cause) (spec : Bool) : AccS :=
  match A, cause with
  | .filter c l s r, .membership => .filter c { l with lastF := spec } s r
  | .filter c l s r, .armijo => .filter c { l with lastF := false } s r
  | .filter c l s r, .hprog => .filter c { l with lastF := false } s r
  | A, _ => A

/-- `save_acceptance_state` (IG:2737-2749). -/
def save : AccS → AccS
  | .filter c l s _ => .filter c l s l
  | .funnel c τ ts _ => .funnel c τ ts τ

/-- Filter reset heuristic + augmentation (IG:2703-2730). Returns the book and `cleared`. The
`h` argument is the augmentation bit (the A-7 verdict, IG:2726-2730). -/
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

/-- `retract_last_acceptance` (IG:2204-2209, 2744-2749). `prep` sits in `Core` and is not
restored. -/
def retractOp (A : AccS) : AccS :=
  if ¬ A.core.armed then A else
  match A with
  | .filter c _ s r => .filter { c with armed := false } r s r
  | .funnel c _ ts tr => .funnel { c with armed := false } tr ts tr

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

/-- **The acceptance test**, transcribed (IG:2266-2361). Returns the verdict, the new state and
whether the filter reset heuristic cleared the filter. Exact arithmetic; the round-off relaxation
is not modelled (IFP-12). -/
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

/-! ## §2.3 Epoch operations, the event alphabet, and the trace hypotheses -/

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

/-- A μ-event (IS:5282, 5290). -/
def resetOp (A : AccS) : AccS := resetCore false A

/-- `reset_phase` (IS:8454; IG:2199-2202, 2482-2486). -/
def resetPhaseOp (A : AccS) : AccS :=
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

def AccEv.isMu : AccEv → Bool | .muReset => true | _ => false
def AccEv.isEnter : AccEv → Bool | .enter _ => true | _ => false
def AccEv.isRetract : AccEv → Bool | .retract => true | _ => false
def AccEv.isRet : AccEv → Bool | .resume _ true => true | _ => false

/-- One event; the `ℕ` is the number of heuristic clears it performed (0 or 1). -/
def accStep (A : AccS) : AccEv → Option (AccS × ℕ)
  | .test t => let r := accTest A t; some (r.2.1, if r.2.2 then 1 else 0)
  | .muReset => some (resetOp A, 0)
  | .enter e => (enterOp A e).map (fun B => (B, 0))
  | .resume x _ => (resumeOp A x).map (fun B => (B, 0))
  | .retract => some (retractOp A, 0)
  | .prep x => some (prepOp A x, 0)
  | .unchecked => some (uncheckedOp A, 0)

/-- The fold of `accStep`, summing the clears; `none` if some event is a `logic_error`. -/
def accRun : AccS → List AccEv → Option (AccS × ℕ)
  | A, [] => some (A, 0)
  | A, e :: es => match accStep A e with
    | none => none
    | some (B, k) => (accRun B es).map (fun p => (p.1, p.2 + k))

/-- A phase starts from `reset_phase()` outside the feasibility phase (IS:8454; the teardown
IS:6561 guarantees `¬inFeas`). -/
def PhaseFresh (A : AccS) : Prop := ∃ B, B.core.inFeas = false ∧ A = resetPhaseOp B

def nMu (es : List AccEv) : ℕ := (es.filter AccEv.isMu).length
def nEnter (es : List AccEv) : ℕ := (es.filter AccEv.isEnter).length
def nRetract (es : List AccEv) : ℕ := (es.filter AccEv.isRetract).length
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

end

end IpmDriver

end GlobalizationProofs

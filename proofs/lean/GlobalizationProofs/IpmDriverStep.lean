import GlobalizationProofs.IpmDriverModel

/-!
# IPM driver model, P1: the ladder, the cap, the recovery chain and the dispatch (definitions)

**Status: DEFINITIONS ONLY. UNREVIEWED. No theorem is stated or proved here.** The definitions of
`notes/ipm-driver-p1-statements.md` §2.4–§2.7 (statements note re-pinned to code `d1b883faf`),
type-checked, over the acceptance state of `IpmDriverModel`. The watchdog machine (`W`, `step`,
`reset0`, `Out`) is `IpmWatchdog`'s, reused verbatim. File abbreviations are in
`contracts/README.md` (IPM section); every anchor is at `d1b883faf`.

**Tolerance gaps (PROCESS rule 7).** Exact arithmetic over ℝ. The rung α is `(1/d)^j` here and a
repeated division in the code (IFP-1); α_min's floor and powers are FP (IFP-1, IFP-8); the cap
floor is the constant `10⁻¹²` (IFP-2); the code's acceptance comparisons carry a round-off
relaxation this model does not (IFP-12).
-/

namespace GlobalizationProofs

namespace IpmDriver

open scoped Classical

noncomputable section

/-! ## §2.4 The ladder (IG:1121-1335) with its first-trial SOC (IG:1312-1329, 1638-1847) -/

inductive Rung | uneval | judged (trial : Meas)

/-- One correction's oracle answer (KD-9, TE-9, SC-4, SC-6). -/
inductive SocCorr
  | nonfiniteDir                          -- IG:1747-1748
  | dir (trial : Rung) (accumOk : Bool)   -- the ONE corrected trial; the accumulation (IG:1819-1825)

inductive DirTag | main | soc (k : ℕ)
  deriving DecidableEq

/-- What the ladder accepted. -/
inductive Acc
  | main (j : ℕ) (v : Verdict)            -- rung j (IG:1286-1290)
  | soc (k : ℕ) (v : Verdict)             -- correction k (IG:1323-1327)
  | tiny                                  -- the tiny step (IG:1262-1269)

inductive Exit | accepted | alphaMin | bound
  deriving DecidableEq

structure LadderIn where
  cur : Meas       -- IG:1157-1166
  dd : ℝ           -- the slope on the FTB-scaled (capped) direction (IG:1177-1179)
  aMax : ℝ         -- ladder_primal_fraction_ (IG:1093; IS:5569); also SOC's α_{k,0} (IG:1725)
  tiny : Bool      -- ctx.tiny_step_ (IS:5544-5554)
  socOn : Bool     -- the first-trial SOC is wired and may act (IG:1312-1313, 1653-1654; SC-1)
  θc : ℝ           -- SOC's trigger θ, ‖RHS.tail(ncons)‖₁ (IG:1667-1671)
  socSeedOk : Bool -- IG:1695-1704
  socCorr : ℕ → SocCorr
  capped : Bool    -- step_cap < 1: the capped path (IS:5555-5576), whose run_acceptance_backtrack
                   -- runs outside compute_step, so no first-trial SOC is wired (IG:1106-1111; SC-1,
                   -- KD-8). Added 2026-12-17; read only by `StepIn.wf`.

structure LadderRes where
  acc : Option Acc
  A : AccS
  α : ℝ                                 -- the returned alpha (relative)
  rungs : ℕ                             -- rungs_tested (IG:1237)
  αmin : ℝ                              -- report.alpha_min (0 until computed, IG:1226-1227)
  exit : Option Exit                    -- none only if the fuel ran out (unreachable)
  firstRej : Option ℕ
  θFirstRej : Option ℝ
  uneval : ℕ                            -- log entries: rungs, SOC seed, corrected trials, accumulations
  clears : ℕ
  tested : List (DirTag × ℝ × Verdict)  -- (direction, relative α, verdict) per test
  events : List AccEv                   -- the acceptance events, in order

def LadderRes.start (A : AccS) : LadderRes := ⟨none, A, 1, 0, 0, none, none, none, 0, 0, [], []⟩

/-- `minimum_step_length` (IG:2531-2545 filter, WB06 (23); FU:147-151 funnel), read after rung 0.
Exact reals; the code's floor and powers are FP (IFP-1, IFP-8). -/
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

/-- The correction loop (IG:1737-1834; ISOC:72-77, 108-123). Correction `k` tests ONE point at the
reference step `aMax` and slope `sl` (IG:1203-1209, 1722-1735, 1791-1800). Fuel = `max_soc`. -/
def socGo (L : LadderIn) (sl : ℝ) : ℕ → ℕ → ℝ → LadderRes → LadderRes
  | 0, _, _, r => r
  | n + 1, k, prev, r =>
    match L.socCorr k with
    | .nonfiniteDir => r
    | .dir .uneval _ => { r with uneval := r.uneval + 1 }                  -- IG:1809-1811
    | .dir (.judged tr) accumOk =>
      let t : TestIn := ⟨L.cur, tr, L.aMax * (-sl), L.aMax⟩                 -- IG:1279, 1287
      let o := accTest r.A t
      let r' := { r with A := o.2.1, tested := r.tested ++ [(.soc k, 1, o.1)],
                         events := r.events ++ [.test t] }
      if o.1.isAcc then
        { r' with acc := some (.soc k o.1), α := 1, exit := some .accepted,
                  clears := r.clears + (if o.2.2 then 1 else 0) }           -- IG:1802-1804
      else if ¬ accumOk then { r' with uneval := r'.uneval + 1 }            -- IG:1819-1825
      else if tr.θ ≤ kSocDecrease * prev then socGo L sl n (k + 1) tr.θ r'  -- ISOC:72-77
      else r'

/-- The rung loop (IG:1217-1331). Fuel `kMaxTrials + 1` suffices: the bound exit fires at
j = 100. -/
def ladderGo (cfg : Cfg) (L : LadderIn) (ans : ℕ → Rung) : ℕ → ℕ → ℝ → LadderRes → LadderRes
  | 0, _, _, r => r
  | n + 1, j, α, r =>
    let sl := if 0 < L.aMax then L.dd / L.aMax else L.dd                     -- IG:1210-1213
    let am := if 0 < j ∧ r.αmin = 0 then alphaMin r.A L.cur sl else r.αmin    -- IG:1226-1227
    if 0 < j ∧ L.aMax * α < am then
      { r with αmin := am, α := α, exit := some .alphaMin }                    -- IG:1228-1231
    else if 0 < j ∧ kMaxTrials ≤ j then
      { r with αmin := am, α := α, exit := some .bound }                       -- IG:1232-1235
    else
    let r := { r with αmin := am, rungs := r.rungs + 1 }                       -- IG:1237
    match ans j with
    | .uneval =>                                                               -- IG:1249-1256
        ladderGo cfg L ans n (j + 1) (α / cfg.d)
          { r with α := α / cfg.d, uneval := r.uneval + 1,
                   firstRej := r.firstRej.orElse (fun _ => some j) }
    | .judged tr =>
      if L.tiny ∧ j = 0 then                                                   -- IG:1262-1269
        { r with acc := some .tiny, A := uncheckedOp r.A, α := α, exit := some .accepted,
                 events := r.events ++ [.unchecked] }
      else
      let t : TestIn := ⟨L.cur, tr, -α * L.dd, L.aMax * α⟩                     -- IG:1278-1287
      let o := accTest r.A t
      if o.1.isAcc then                                                        -- IG:1288-1290
        { r with acc := some (.main j o.1), A := o.2.1, α := α, exit := some .accepted,
                 clears := r.clears + (if o.2.2 then 1 else 0),
                 tested := r.tested ++ [(.main, α, o.1)], events := r.events ++ [.test t] }
      else
        let r' := { r with                                                     -- IG:1291-1300
                    A := o.2.1, α := α / cfg.d,
                    θFirstRej := if r.firstRej.isNone then some tr.θ else r.θFirstRej,
                    firstRej := r.firstRej.orElse (fun _ => some j),
                    tested := r.tested ++ [(.main, α, o.1)], events := r.events ++ [.test t] }
        if j = 0 ∧ L.socOn ∧ 0 ≤ tr.θ ∧ L.θc ≤ tr.θ then                     -- IG:1312; ISOC:49-56
          if ¬ L.socSeedOk then
            ladderGo cfg L ans n 1 (α / cfg.d) { r' with uneval := r'.uneval + 1 }   -- IG:1695-1704
          else
            let s := socGo L sl cfg.soc 0 tr.θ r'                              -- θ_old = θ(trial 0)
            match s.acc with
            | some _ => s                                                      -- IG:1323-1327
            | none => ladderGo cfg L ans n 1 (α / cfg.d) { s with α := α / cfg.d }   -- SC-10
        else ladderGo cfg L ans n (j + 1) (α / cfg.d) r'

/-- `run_acceptance_backtrack` on the generic path (IG:1121-1140). -/
def ladder (cfg : Cfg) (L : LadderIn) (ans : ℕ → Rung) (A : AccS) : LadderRes :=
  if cfg.lsNone then { LadderRes.start A with acc := some (.main 0 .accF), exit := some .accepted }
  else ladderGo cfg L ans (kMaxTrials + 1) 0 1 (LadderRes.start A)

/-! ## §2.5 The cap -/

structure CapS where
  cap : ℝ
  pending : Bool
  rbValid : Bool
  rbα : ℝ
  rbCap : ℝ

/-- The floor under the key: the constant `kLineSearchAlphaMinFloor` (IS:3690-3693; IFP-2).
`cfg` is kept as an argument so the cap statements keep their text. -/
def capFloor (_cfg : Cfg) : ℝ := kAlphaMinFloor

/-- The commit's rollback snapshot (IS:6344-6357). -/
def capCommit (s : CapS) (α : ℝ) (active : Bool) : CapS :=
  let v := decide (0 < α) && !active
  { s with rbValid := v, rbα := if v then α else s.rbα, rbCap := if v then s.cap else s.rbCap,
           pending := decide (0 < α) }

/-- A clean screen of the committed point (IS:3918-3925). -/
def capClean (s : CapS) : CapS :=
  if s.pending then { s with cap := 1, pending := false } else s

/-- The rollback at a failed screen (IS:3926-3944); `none` = refused → phase abort. Exact reals;
`next_cap` is a rounded product and quotient in the code (IFP-2). -/
def capRollback (cfg : Cfg) (s : CapS) : Option CapS :=
  let next := s.rbCap * s.rbα / cfg.d
  if ¬ s.rbValid ∨ next < capFloor cfg then none
  else some { s with rbValid := false, pending := false, cap := next }

/-! ## §2.6 The recovery chain (IS:1339-1370; IG:1622-2163) in scope -/

inductive Action | asIs | retry | switchFeas | soft | giveUp
  deriving DecidableEq

inductive Depth | soc | ext | wd | unresolved | resto
  deriving DecidableEq

inductive Chain
  | noop
  | chained (soc ext : Bool)
  | watchdog (inner : Chain)
  | feasSwitch (inner : Chain)

/-- The chain shape is a function of the configuration (IS:1339-1370). -/
def chainShape (cfg : Cfg) : Chain :=
  let base : Chain :=
    if 0 < cfg.soc ∨ 0 < cfg.ext then .chained (decide (0 < cfg.soc)) (decide (0 < cfg.ext)) else .noop
  let w : Chain := if cfg.wd then .watchdog base else base
  if cfg.resto ≠ .off then .feasSwitch w else w

structure ChainIn where
  μ : ℝ                 -- step_mu (IS:5796)
  merit : ℝ             -- prim_obj + barr_obj (IG:1938)
  active : Bool         -- restoration_->is_active()
  nestedActive : Bool   -- IG:1928-1930 (live; equals the IS:5083 snapshot, DP-9)
  θc : ℝ                -- ‖RHS.tail(ncons)‖₁ (IG:2100; DP-2)
  entries : ℕ
  returned : ℕ

structure ChainSt where
  w : IpmWatchdog.W
  soft : ℕ
  prog : Bool           -- progress_unresolved_ (IG:1924, 1975)

structure ChainOut where
  act : Action
  depth : Depth
  st : ChainSt
  accepted : Bool       -- Citer.accepted after the chain
  wdOut : Option IpmWatchdog.Out
  cancelled : Bool      -- the feasibility switch cancelled the watchdog (IG:2110-2114, 2136-2140)

/-- `entry_permitted` (IRS:101-126), in scope. -/
def entryPermitted (cfg : Cfg) (θ : ℝ) (entries returned : ℕ) : Prop :=
  if cfg.resto = .nested then ¬ (θ ≤ kAlmostFeas * cfg.feasTol) ∧ entries - returned < cfg.Mr
  else ¬ (θ ≤ kNearFeas * cfg.feasTol) ∧ entries < cfg.Mr

/-- `cancel_watchdog`'s answer (IG:2010-2012). -/
def cancels (s : ChainSt) : Bool := s.w.armed || s.prog

/-- **The recovery chain**, by structural recursion on its shape. -/
def chainRun (cfg : Cfg) : Chain → ChainIn → ChainSt → ChainOut
  | .noop, _, s => ⟨.asIs, .unresolved, s, false, none, false⟩                          -- NR:39
  | .chained _ _, _, s => ⟨.asIs, .unresolved, s, false, none, false⟩                   -- IG:1631-1632, 1866-1867, 2054
  | .watchdog inner, i, s =>
    if i.nestedActive then chainRun cfg inner i { s with prog := false }                -- IG:1924-1934
    else
    let p := IpmWatchdog.step kWdT kWdM s.w i.μ i.merit                                  -- IG:1939
    match p.2 with
    | .accumulate =>
      { chainRun cfg inner i { s with w := p.1, prog := false } with wdOut := some .accumulate }
    | .progress =>
      { chainRun cfg inner i { s with w := p.1, prog := true } with wdOut := some .progress }
    | .armedO => ⟨.asIs, .wd, { s with w := p.1, prog := false }, true, some .armedO, false⟩   -- IG:1951-1966
    | .relax => ⟨.asIs, .wd, { s with w := p.1, prog := false }, true, some .relax, false⟩
    | .revert => ⟨.retry, .wd, { s with w := p.1, prog := false }, true, some .revert, false⟩  -- IG:1981-2004
  | .feasSwitch inner, i, s =>
    let o := chainRun cfg inner i s
    let cancel : ChainOut := { o with act := .retry, depth := .wd, accepted := true, cancelled := true,
                                      st := { o.st with w := IpmWatchdog.reset0, prog := false } }
    if o.act ≠ .asIs ∨ o.depth ≠ .unresolved ∨ i.active then o                          -- IG:2086-2094
    else if cfg.resto = .nested then                                                     -- IG:2109-2123 (key)
      if cancels o.st then cancel
      else if o.st.soft + 1 ≤ kMaxSoft then
        { o with act := .soft, depth := .resto, st := { o.st with soft := o.st.soft + 1 } }
      else if ¬ entryPermitted cfg i.θc i.entries i.returned then
        { o with st := { o.st with soft := o.st.soft + 1 } }
      else { o with act := .switchFeas, depth := .resto, st := { o.st with soft := o.st.soft + 1 } }
    else                                                                                 -- IG:2127-2163 (proximal)
      if ¬ entryPermitted cfg i.θc i.entries i.returned then o
      else if cancels o.st then cancel
      else { o with act := .switchFeas, depth := .resto }

/-! ## §2.7 The dispatch (IS:5713-6106) and one iteration's step selection -/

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
  tinyFloor : Bool       -- tiny_step_floor (IS:5101-5175, 5713)
  (noNum numeric finiteDir exhausted : Bool)   -- `Dir` (KD rows)
  lad : LadderRes        -- the main ladder
  (active nestedActive recentered : Bool)      -- DP-8, DP-9
  acceptable : Bool      -- iterate_acceptable(Citer) (DP-6)
  resto : RestoMode
  permitted : Bool       -- entry_permitted at the door (DP-1, DP-2)
  cw : Bool              -- cancel_watchdog's answer at the door (IG:2010-2024)
  softReduced : Bool     -- try_soft_feasibility_step (TE-10)

def DispIn.good (x : DispIn) : Bool := !x.noNum && x.finiteDir

structure DispOut where
  cls : StepClass
  α : ℝ
  dir : DirTag
  accepted : Bool        -- Citer.accepted after the dispatch
  notify : Bool          -- recovery_->notify_step_accepted() (IS:6098-6106)
  enter : Bool           -- dispatch_restoration_entry ran
  prep : Bool            -- prepare_restoration_start ran (IS:6028-6034)

/-- **The dispatch**, a total function (match-complete; condition 3). `o` is the chain's answer,
read only on the dispatched arm. -/
def dispatch (cfg : Cfg) (x : DispIn) (o : ChainOut) : DispOut :=
  let z0 (c : StepClass) (acc en pr : Bool) : DispOut := ⟨c, 0, .main, acc, false, en, pr⟩
  if x.tinyFloor then                                                                   -- IS:5713-5738
    if x.acceptable then z0 .tinyFloorAcceptableStop false false false
    else z0 .tinyFloorStall false false false
  else if (x.exhausted && x.good) || (x.noNum && x.numeric) then                         -- IS:5739-5790
    if x.noNum && x.numeric && !x.active && x.acceptable then
      z0 .inertiaAcceptableStop false false false
    else if x.nestedActive && !x.recentered then z0 .inertiaRecenter false false false
    else if x.resto ≠ .off && !x.active && x.permitted && x.cw then
      z0 .inertiaWdCancel false false false
    else if x.resto ≠ .off && !x.active && x.permitted then z0 .inertiaEntry false true false
    else if x.noNum && x.numeric then z0 .noNumericsAbort false false false
    else z0 .singularAbort false false false
  else if !x.good then
    (if x.noNum then z0 .noDirHard false false false else z0 .noDirNonfinite false false false)
  else match x.lad.acc with
    | some (.main j _) =>                                                                -- IS:6098-6106
      if cfg.lsNone then ⟨.lsNoneAccept, 1, .main, true, true, false, false⟩
      else ⟨.strategyAccept j, x.lad.α, .main, true, true, false, false⟩
    | some (.soc k _) => ⟨.socAccept k, 1, .soc k, true, true, false, false⟩
    | some .tiny => ⟨.tinyAccept, 1, .main, true, true, false, false⟩
    | none =>
      match o.act with
      | .asIs =>
        if x.nestedActive && o.depth = .unresolved && !x.recentered then
          z0 .asIsRecenter false false false                                             -- IS:5821-5824
        else if 0 < x.lad.uneval then                                                    -- IS:5825-5906
          if !x.active && x.acceptable then z0 .unevalAcceptableStop false false false
          else if x.resto ≠ .off && !x.active && x.permitted && x.cw then
            z0 .unevalWdCancel false false false
          else if x.resto ≠ .off && !x.active && x.permitted then z0 .unevalEntry false true false
          else z0 .unevalAbort false false false
        else if o.depth = .unresolved then                                               -- IS:5907-5949
          (if !x.active && x.acceptable then z0 .lsFailAcceptableStop false false false
           else z0 .lsFailStall false false false)
        else                                                                             -- IS:5950-5961
          ⟨if o.wdOut = some .armedO then .wdArmCommit else .wdRelaxCommit,
           if 0 < x.lad.rungs then 1 else 0, .main, true, false, false, false⟩
      | .retry =>                                                                        -- IS:5963-5966
        if o.cancelled then z0 .wdCancel true false false else z0 .wdRevert true false false
      | .switchFeas =>
        if cfg.resto = .nested ∧ x.acceptable then
          z0 .switchAcceptableStop false false false                                     -- IS:5984-5996
        else z0 .switchEntry false true false                                            -- IS:5997-6001
      | .soft =>                                                                         -- IS:6003-6089
        if x.softReduced then ⟨.softStep, 1, .main, true, false, false, true⟩
        else if x.acceptable then z0 .softAcceptableStop false false true
        else if ¬ x.permitted then z0 .softRefusedStop false false true
        else z0 .softEscalate false true true
      | .giveUp => z0 .giveUp false false false                                          -- IS:6090-6093

/-- The whole of one iteration's step selection, given oracle answers. -/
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

/-- The pre-stage's measures: (θ at the door, prim_obj, barr_obj) (IS:6029-6032; DP-2). -/
def StepIn.prepMeas (z : StepIn) : Meas := ⟨z.chainIn.θc, z.L.cur.f, z.L.cur.aux⟩

/-- The acceptance state the iteration leaves (before any entry notification). -/
def StepIn.finalA (z : StepIn) : AccS := if z.res.prep then prepOp z.lad.A z.prepMeas else z.lad.A

def StepIn.events (z : StepIn) : List AccEv :=
  z.lad.events ++ (if z.res.prep then [.prep z.prepMeas] else [])

/-- Well-formedness: the dispatch reads the iteration's ladder; the chain and the dispatch read
the same restoration state and the same θ at every door (DP-2, DP-9); the SOC arm is wired only
with corrections on, outside a nested phase (IG:1653-1654), with no watchdog window open
(IG:1312-1313: `in_watchdog()` is the watchdog's `armed`, read at IS:5545 from the incoming state)
and off the capped path (IS:5555-5576; IG:1106-1111) (SC-1); `cw` is `cancels` of the watchdog
state the door sees (the incoming one on the inertia arm, the chain's after it otherwise); without a
good direction no ladder runs, so the ladder records no event (IS:5577-5590: `!GoodStep` runs
neither the ladder nor the chain, the no-numerics inertia leaves that do not end the phase
included); outside a nested phase the ladder's current θ, SOC's trigger θ and the θ at the door are
one quantity, `‖c‖₁` of the current point's constraint block (IS:2056; IG:1157-1166, 1667-1671,
2100). Amended 2026-12-17: the last two clauses and the SOC clause's watchdog and cap guards are
added (review riders). -/
def StepIn.wf (z : StepIn) : Prop :=
  z.cfg.valid ∧ (z.disp z.lad).lad = z.lad ∧
  z.chainIn.active = (z.disp z.lad).active ∧ z.chainIn.nestedActive = (z.disp z.lad).nestedActive ∧
  (z.cfg.resto = .off → (z.disp z.lad).active = false) ∧ (z.disp z.lad).resto = z.cfg.resto ∧
  ((z.disp z.lad).permitted = true ↔
    entryPermitted z.cfg z.chainIn.θc z.chainIn.entries z.chainIn.returned) ∧
  (z.L.socOn = true → 0 < z.cfg.soc ∧ z.chainIn.nestedActive = false ∧
    (z.cfg.wd = true → z.st.w.armed = false) ∧ z.L.capped = false) ∧
  (z.disp z.lad).cw = cancels
    (if ((z.disp z.lad).exhausted && (z.disp z.lad).good) ||
        ((z.disp z.lad).noNum && (z.disp z.lad).numeric)
     then z.st else z.out.st) ∧
  ((z.disp z.lad).good = false → z.lad.events = []) ∧
  (z.chainIn.nestedActive = false → z.L.θc = z.L.cur.θ ∧ z.chainIn.θc = z.L.cur.θ)

/-- The 0.2.1 defaults relevant to P1 (OPT:193, 231, 243, 252, 256, 267, 275). -/
def defaultCfg (tol : ℝ) : Cfg := ⟨.filter, 2, 4, 0, false, .nested, 2, false, tol⟩

end

end IpmDriver

end GlobalizationProofs

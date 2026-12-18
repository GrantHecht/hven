import GlobalizationProofs.IpmDriverStep
import GlobalizationProofs.IpmDriverModelProofs

/-!
# IPM driver model, P1: the ladder, cap, chain, dispatch and commit-census theorems

**Status: PROVED; REVIEWED 2026-12-17.** The §4 items of `notes/ipm-driver-p1-statements.md` (pin
`907091f84`) that live on the definitions of `IpmDriverStep`: items (13)–(18), (20), (21),
(24)–(28), (30), (31), (35)–(38) and the consistency model (40), twenty theorems. With the
seventeen of `IpmDriverModelProofs` they are the 37 of §4. Each carries its §4 signature verbatim,
except for hypotheses dropped (all dated 2026-12-17). Five are dropped because the proofs do not read
them: `hv` in `ladder_accept_rung` (14), `ladder_exhaust_alpha` (15) and `ladder_tested_alphas` (16),
`hz` in `step_trace` (25), `hsnap` in `ls_failure_needs_refusal` (37). Five more are dropped at the
review's fix round: `hls` in (15) and (16) (implied by `h`, `hp`), `hn` in
`lsNone_never_dispatches` (27) (implied by `hg`), `hls` in `armed_after_commit` (30) (implied by
`htest`), and `hls` in (14), which is not implied but not needed (the statement also holds under
`kNone`). No side condition is added to any signature. At the same fix round `StepIn.wf` was
strengthened (the SOC clause's watchdog and cap guards, no ladder event without a good direction,
one θ outside a nested phase): of the §4 proofs only (40)'s changed for it (re-witnessed); the drops
changed the proofs of (14)–(16), (27), (30) and one call in (31). One witness is added:
`consistency_ls_failure_refused`. File abbreviations (IS, IG, ISOC, IRS, FSR, OPT) are in
`contracts/README.md` (IPM section); every anchor is at `907091f84` (re-anchored 2026-12-17 from `d1b883faf`; `contracts/README.md`, IPM section, records the re-anchor). Kind (A) where a theorem
reads a transcribed code expression (`ladder`, `chainRun`, `dispatch`, the cap operations), kind
(B) otherwise: theorems about the transcription, not claims that a solver run does anything.

**What is proved.**
* The ladder, (13)–(18): `ladder_trace`, `ladder_accept_rung`, `ladder_exhaust_alpha`,
  `ladder_tested_alphas`, `ladder_exhaust_disarmed`, `ladder_all_uneval_frame`.
* The cap, (20), (21): `cap_bounds_inv`, `rollback_admitted_after_accept`.
* The chain and the dispatch, (24)–(28), (30): `chain_never_gives_up`, `step_trace`,
  `inertia_dispatch_alpha_zero`, `lsNone_never_dispatches`, `notify_iff_plain_accept`,
  `armed_after_commit`.
* The commit census and the failure exit, (31), (35)–(38): `commit_alpha_cases`,
  `wd_commit_first_trial`, `fallback_commit_no_uneval`, `ls_failure_needs_refusal`,
  `chain_entry_needs_exhaustion`.
* (40) `consistency_default_v021`, the PROCESS rule-5 model, four witnesses (below), and the
  non-degenerate failure stall `consistency_ls_failure_refused`.

**How.** One invariant of the rung loop: `LEntry` holds at every entry of `ladderGo` and gives
`LRes` at its return (`ladderGo_spec`), with the correction loop's own (`socGo_spec`); the six
ladder statements are corollaries (`ladder_spec`, `ladder_lsNone`). The fuel `kMaxTrials + 1` is
shown to suffice inside `LEntry` (`n + j = kMaxTrials + 1`, `j ≤ kMaxTrials`), so the fuel-out
branch is unreachable. The chain: `noFS_act`, `chainShape_cases`, `feasSwitch_entry`,
`feasSwitch_fail`. The dispatch: the leaf characterizations `dispatch_pos`, `dispatch_wd`,
`dispatch_lsFail`, `dispatch_entry`.

**Relation to merged modules (§5).** The §5 rows are bridges: each theorem here is the code side,
for the transcribed driver, of a merged rule-level statement (`Commit.ladderF/H`'s `hmin` and
`hfirst`, `Commit`/`NamedExc` and `commit_none_ref` in IpmV021Commit; `lsOut_ladder_commit`,
`LSOut.restore`, `no_soc_after_eval_error` in IpmLineSearchTermination; `SocReached`,
`CommitS.socF/socH` in IpmV021Soc; `committed_not_tested`, `committed_rung_tested_iff` in
IpmConformed; `commit_conform` in IpmV021Conform; IpmWatchdog's W2; `kNone_dispatch_never` in
IpmStepRules; FilterCriticality's IL6R). Those statements live on their own model types, so none
is a lemma here; the watchdog machine (`IpmWatchdog.step`, `reset0`) is reused through the
definitions, and nothing in IpmWatchdog is restated.

**Named hypotheses.** `Cfg.valid`; `StepIn.wf`, the model's wiring (§6: one ladder, one
restoration state and one θ at every door, and one θ for the ladder, SOC's trigger and the door
outside a nested phase; the SOC arm wired only with corrections on, outside a nested phase, with no
watchdog window open and off the capped path; `cw` read off the watchdog state the door sees; no
ladder event without a good direction), which the consistency witnesses satisfy; `htest`
(`armed_after_commit`) and `htf` (`lsNone_never_dispatches`), scope conditions checkable on the
iteration itself. None of them is the hard part of its theorem, so no theorem here is a
conditional schema in PROCESS rule 3's sense. No hypothesis is carried unread, and the implied
ones found at the review are dropped (above); no linter switch is used.

**Consistency (PROCESS rules 5 and 6).** `consistency_default_v021` reaches, at the 0.2.1 defaults,
through the transcribed ladder, chain and dispatch: (i) a plain strategy accept; (ii) the
in-ladder SOC accept; (iii) the soft step; (iv) the failure stall (DEGENERATE: restoration flags
set by hand). `consistency_ls_failure_refused` reaches the failure stall outside restoration with
no flag set by hand: an almost-feasible door, the soft budget spent, `ls_failure_needs_refusal`'s
second disjunct. Data and the regimes not exercised are in their docstrings.

**Tolerance gaps (PROCESS rule 7).** Exact arithmetic over ℝ. The rung α is `(1/d)^j` here and a
repeated division in the code (IFP-1); α_min's floor and powers are FP (IFP-1, IFP-8); the cap's
`next_cap` is a rounded product and quotient against the constant floor `10⁻¹²` (IFP-2); the
code's acceptance comparisons carry the round-off relaxation `lhs − rhs ≤ 10ε|base|` (WB06 §3.10),
which this model does not (IFP-12). Every statement here except the witnesses holds for every verdict the
acceptance test returns, so relaxed acceptance comparisons would leave it unchanged (an argument,
not a Lean theorem); the α_min test and the cap's floor test are read in exact reals (IFP-1, IFP-2,
IFP-8). Papers: WB06 = Wächter and Biegler 2006 (cited by section number).
-/

namespace GlobalizationProofs

namespace IpmDriver

open scoped Classical

/-! ## Traces and the acceptance test -/

/-- A trace extended by one event. -/
theorem accRun_snoc (A : AccS) (es : List AccEv) (B : AccS) (n : ℕ) (e : AccEv) (C : AccS)
    (k : ℕ) (h1 : accRun A es = some (B, n)) (h2 : accStep B e = some (C, k)) :
    accRun A (es ++ [e]) = some (C, n + k) := by
  induction es generalizing A n with
  | nil =>
    simp only [accRun, Option.some.injEq, Prod.mk.injEq] at h1
    obtain ⟨rfl, rfl⟩ := h1
    simp [accRun, h2]
  | cons e' es ih =>
    simp only [accRun] at h1
    cases hs : accStep A e' with
    | none => simp [hs] at h1
    | some p =>
      obtain ⟨B', k'⟩ := p
      rw [hs] at h1
      simp only [Option.map_eq_some_iff] at h1
      obtain ⟨⟨A', n'⟩, hr', heq⟩ := h1
      simp only [Prod.mk.injEq] at heq
      obtain ⟨rfl, rfl⟩ := heq
      simp only [List.cons_append, accRun, hs, ih B' n' hr', Option.map_some, Option.some.injEq,
        Prod.mk.injEq, true_and]
      omega

/-- Replacing the core reads back the new core. -/
theorem withCore_core (A : AccS) (c : Core) : (A.withCore c).core = c := by
  cases A <;> rfl

/-- The lazy init keeps the arming flag. -/
theorem lazyInit_armed (A : AccS) (θ0 : ℝ) : (lazyInit A θ0).core.armed = A.core.armed := by
  cases A with
  | filter c l s r =>
    obtain ⟨c', l', h, -, -, ha, -⟩ := lazyInit_filter c l s r θ0
    rw [h]; exact ha
  | funnel c τ ts tr =>
    obtain ⟨c', τ', h, -, ha, -⟩ := lazyInit_funnel c τ ts tr θ0
    rw [h]; exact ha

/-- `notify_trial_rejected` keeps the core. -/
theorem noteRej_core (A : AccS) (cause : Cause) (spec : Bool) :
    (noteRej A cause spec).core = A.core := by
  cases A <;> cases cause <;> rfl

/-- The register arms (`retraction_armed_ := true`). -/
theorem registerArm_armed (A : AccS) (t : TestIn) (h aug : Bool) :
    (registerArm A t h aug).1.core.armed = true := by
  cases A <;> rfl

/-- A rejection clears nothing and leaves the state disarmed (IG:2275). -/
theorem accTest_rej (A : AccS) (t : TestIn) (h : (accTest A t).1.isAcc = false) :
    (accTest A t).2.2 = false ∧ (accTest A t).2.1.core.armed = false := by
  rcases accTest_cases A t with ⟨hk, -, hres⟩ | ⟨hacc, -⟩
  · refine ⟨hk, ?_⟩
    rcases hres with hres | ⟨cause, spec, hres⟩ <;> rw [hres]
    · rw [lazyInit_armed, withCore_core]
    · rw [noteRej_core, lazyInit_armed, withCore_core]
  · rw [h] at hacc; exact absurd hacc (by simp)

/-- An accept leaves the state armed. -/
theorem accTest_acc_armed (A : AccS) (t : TestIn) (h : (accTest A t).1.isAcc = true) :
    (accTest A t).2.1.core.armed = true := by
  rcases accTest_cases A t with ⟨-, hk, -⟩ | ⟨-, hh, aug, hres⟩
  · rw [h] at hk; exact absurd hk (by simp)
  · rw [hres]; exact registerArm_armed _ _ _ _

/-- A verdict that does not accept is a rejection. -/
theorem verdict_rej (v : Verdict) (h : v.isAcc = false) : ∃ c, v = .rej c := by
  cases v <;> simp_all [Verdict.isAcc]

/-- α_min is positive: at least the floor `10⁻¹²` (IG:2563; FU:147-151). -/
theorem alphaMin_pos (A : AccS) (cur : Meas) (sl : ℝ) : 0 < alphaMin A cur sl := by
  have : (0 : ℝ) < kAlphaMinFloor := by norm_num [kAlphaMinFloor]
  cases A <;> simp only [alphaMin] <;> first | exact this | exact lt_max_of_lt_right this

/-! ## The correction loop -/

/-- The correction loop (`socGo`), from a state the ladder hands it: the trace stays aligned, the
rung count and `αmin` are kept, the `tested` list grows by corrections only, and either nothing was
accepted (every test rejected, `α` kept, the state disarmed once tested) or a correction `k' <
max_soc` was accepted on an armed state. -/
theorem socGo_spec (A0 : AccS) (L : LadderIn) (sl : ℝ) (S : ℕ) :
    ∀ (n k : ℕ) (prev : ℝ) (r : LadderRes), k + n = S → r.acc = none →
    accRun A0 r.events = some (r.A, r.clears) →
    (∀ p ∈ r.tested, p.2.2.isAcc = false) →
    (r.tested ≠ [] → r.A.core.armed = false) →
    ((∃ t, AccEv.test t ∈ r.events) → r.tested ≠ []) →
    accRun A0 (socGo L sl n k prev r).events =
        some ((socGo L sl n k prev r).A, (socGo L sl n k prev r).clears) ∧
    (socGo L sl n k prev r).rungs = r.rungs ∧ (socGo L sl n k prev r).αmin = r.αmin ∧
    r.uneval ≤ (socGo L sl n k prev r).uneval ∧
    (∀ p ∈ r.tested, p ∈ (socGo L sl n k prev r).tested) ∧
    (∀ p ∈ (socGo L sl n k prev r).tested, p ∈ r.tested ∨ ∃ k' < S, p.1 = .soc k' ∧ p.2.1 = 1) ∧
    ((∃ t, AccEv.test t ∈ (socGo L sl n k prev r).events) → (socGo L sl n k prev r).tested ≠ []) ∧
    (((socGo L sl n k prev r).acc = none ∧ (socGo L sl n k prev r).α = r.α ∧
        (∀ p ∈ (socGo L sl n k prev r).tested, p.2.2.isAcc = false) ∧
        ((socGo L sl n k prev r).tested ≠ [] → (socGo L sl n k prev r).A.core.armed = false)) ∨
     (∃ k' v, (socGo L sl n k prev r).acc = some (.soc k' v) ∧ k' < S ∧
        (socGo L sl n k prev r).A.core.armed = true)) := by
  intro n
  induction n with
  | zero =>
    intro k prev r _ hacc htr hrej harm hev
    rw [socGo.eq_1]
    exact ⟨htr, rfl, rfl, le_refl _, fun p hp => hp, fun p hp => Or.inl hp, hev,
      Or.inl ⟨hacc, rfl, hrej, harm⟩⟩
  | succ n ih =>
    intro k prev r hk hacc htr hrej harm hev
    rw [socGo.eq_2]
    cases hc : L.socCorr k with
    | nonfiniteDir =>
      exact ⟨htr, rfl, rfl, le_refl _, fun p hp => hp, fun p hp => Or.inl hp, hev,
        Or.inl ⟨hacc, rfl, hrej, harm⟩⟩
    | dir tr accumOk =>
      cases tr with
      | uneval =>
        exact ⟨htr, rfl, rfl, Nat.le_succ _, fun p hp => hp, fun p hp => Or.inl hp, hev,
          Or.inl ⟨hacc, rfl, hrej, harm⟩⟩
      | judged tr =>
        dsimp only
        set t : TestIn := ⟨L.cur, tr, L.aMax * (-sl), L.aMax⟩ with ht
        have hkS : k < S := by omega
        have htr' (k0 : ℕ) (hk0 : (accTest r.A t).2.2 = true → k0 = 1)
            (hk1 : (accTest r.A t).2.2 = false → k0 = 0) :
            accRun A0 (r.events ++ [AccEv.test t]) = some ((accTest r.A t).2.1, r.clears + k0) := by
          apply accRun_snoc _ _ _ _ _ _ _ htr
          simp only [accStep, Option.some.injEq, Prod.mk.injEq, true_and]
          cases h : (accTest r.A t).2.2
          · rw [hk1 h]; rfl
          · rw [hk0 h]; rfl
        have hev' : (∃ t', AccEv.test t' ∈ r.events ++ [AccEv.test t]) →
            r.tested ++ [(DirTag.soc k, (1 : ℝ), (accTest r.A t).1)] ≠ [] := by
          intro _; simp
        have hsub : ∀ p ∈ r.tested ++ [(DirTag.soc k, (1 : ℝ), (accTest r.A t).1)],
            p ∈ r.tested ∨ ∃ k' < S, p.1 = .soc k' ∧ p.2.1 = 1 := by
          intro p hp
          rcases List.mem_append.mp hp with hp | hp
          · exact Or.inl hp
          · simp only [List.mem_singleton] at hp; subst hp; exact Or.inr ⟨k, hkS, rfl, rfl⟩
        by_cases hA : (accTest r.A t).1.isAcc = true
        · rw [ite_eq_left hA]
          refine ⟨?_, rfl, rfl, le_refl _, fun p hp => List.mem_append_left _ hp, hsub, ?_,
            Or.inr ⟨k, _, rfl, hkS, accTest_acc_armed _ _ hA⟩⟩
          · exact htr' _ (fun h => by simp [h]) (fun h => by simp [h])
          · intro _; simp
        · have hA' : (accTest r.A t).1.isAcc = false := by simpa using hA
          obtain ⟨hk2, harm2⟩ := accTest_rej _ _ hA'
          rw [ite_eq_right hA]
          have htr2 := htr' 0 (fun h => by rw [hk2] at h; exact absurd h (by simp)) (fun _ => rfl)
          rw [Nat.add_zero] at htr2
          have hrej2 : ∀ p ∈ r.tested ++ [(DirTag.soc k, (1 : ℝ), (accTest r.A t).1)],
              p.2.2.isAcc = false := by
            intro p hp
            rcases List.mem_append.mp hp with hp | hp
            · exact hrej p hp
            · simp only [List.mem_singleton] at hp; subst hp; exact hA'
          by_cases h1 : ¬ accumOk = true
          · rw [ite_eq_left h1]
            exact ⟨htr2, rfl, rfl, Nat.le_succ _, fun p hp => List.mem_append_left _ hp, hsub,
              hev', Or.inl ⟨hacc, rfl, hrej2, fun _ => harm2⟩⟩
          · rw [ite_eq_right h1]
            by_cases h2 : tr.θ ≤ kSocDecrease * prev
            · rw [ite_eq_left h2]
              obtain ⟨i1, i2, i3, i4, i5, i6, i7, i8⟩ := ih (k + 1) tr.θ
                { r with A := (accTest r.A t).2.1,
                         tested := r.tested ++ [(DirTag.soc k, (1 : ℝ), (accTest r.A t).1)],
                         events := r.events ++ [AccEv.test t] }
                (by omega) hacc htr2 hrej2 (fun _ => harm2) hev'
              refine ⟨i1, i2, i3, i4, fun p hp => i5 p (List.mem_append_left _ hp), ?_, i7, i8⟩
              intro p hp
              rcases i6 p hp with hp' | hp'
              · exact hsub p hp'
              · exact Or.inr hp'
            · rw [ite_eq_right h2]
              exact ⟨htr2, rfl, rfl, le_refl _, fun p hp => List.mem_append_left _ hp, hsub,
                hev', Or.inl ⟨hacc, rfl, hrej2, fun _ => harm2⟩⟩

/-! ## The rung loop -/

/-- A `tested` record in the shape `ladder_tested_alphas` states, against a running `αmin`: a main
rung `i < kMaxTrials` that was judged, at `(1/d)^i`, the first rung or one at or above `αmin`
(then positive); or a correction `k < max_soc` at the reference step. -/
def TestedOk (cfg : Cfg) (L : LadderIn) (ans : ℕ → Rung) (αm : ℝ)
    (p : DirTag × ℝ × Verdict) : Prop :=
  (p.1 = .main ∧ ∃ i < kMaxTrials, p.2.1 = (1 / cfg.d) ^ i ∧ (∃ tr, ans i = .judged tr) ∧
     (i = 0 ∨ (0 < αm ∧ αm ≤ L.aMax * (1 / cfg.d) ^ i))) ∨
  (∃ k < cfg.soc, p.1 = .soc k ∧ p.2.1 = 1)

theorem testedOk_mono (cfg : Cfg) (L : LadderIn) (ans : ℕ → Rung) (αm am : ℝ)
    (h : 0 < αm → am = αm) (p : DirTag × ℝ × Verdict) (hp : TestedOk cfg L ans αm p) :
    TestedOk cfg L ans am p := by
  rcases hp with ⟨h1, i, hi, h2, h3, h4 | ⟨h4, h5⟩⟩ | h'
  · exact Or.inl ⟨h1, i, hi, h2, h3, Or.inl h4⟩
  · rw [h h4]; exact Or.inl ⟨h1, i, hi, h2, h3, Or.inr ⟨h4, h5⟩⟩
  · exact Or.inr h'

/-- The rung loop's invariant at the entry of `ladderGo` with fuel `n`, rung `j`, relative step
`α`: the fuel suffices, `α = (1/d)^j`, `j` rungs counted, nothing accepted, the trace aligned with
the state, every test so far rejected and of the `TestedOk` shape, every earlier rung un-evaluable
or tested and rejected, the state disarmed once tested. -/
def LEntry (cfg : Cfg) (L : LadderIn) (ans : ℕ → Rung) (A0 : AccS) (n j : ℕ) (α : ℝ)
    (r : LadderRes) : Prop :=
  n + j = kMaxTrials + 1 ∧ j ≤ kMaxTrials ∧ α = (1 / cfg.d) ^ j ∧ r.rungs = j ∧ r.acc = none ∧
  0 ≤ r.αmin ∧ accRun A0 r.events = some (r.A, r.clears) ∧
  (∀ p ∈ r.tested, TestedOk cfg L ans r.αmin p ∧ p.2.2.isAcc = false) ∧
  (∀ i < j, ans i = .uneval ∨ ∃ tr c, ans i = .judged tr ∧
      (DirTag.main, (1 / cfg.d) ^ i, Verdict.rej c) ∈ r.tested) ∧
  (∀ i < j, ans i = .uneval → 0 < r.uneval) ∧
  (r.tested ≠ [] → r.A.core.armed = false) ∧
  ((∃ t, AccEv.test t ∈ r.events) → r.tested ≠ [])

/-- What the rung loop returns: the facts the §4 ladder statements read. -/
def LRes (cfg : Cfg) (L : LadderIn) (ans : ℕ → Rung) (A0 : AccS) (res : LadderRes) : Prop :=
  accRun A0 res.events = some (res.A, res.clears) ∧
  (∀ p ∈ res.tested, TestedOk cfg L ans res.αmin p) ∧
  ((∃ t, AccEv.test t ∈ res.events) → res.tested ≠ []) ∧
  (res.acc = none → res.tested ≠ [] → res.A.core.armed = false) ∧
  (∀ j v, res.acc = some (.main j v) → v.isAcc = true ∧ res.α = (1 / cfg.d) ^ j ∧
    (j = 0 ∨ (j < kMaxTrials ∧ res.αmin ≤ L.aMax * (1 / cfg.d) ^ j)) ∧
    (∀ i < j, ans i = .uneval ∨ ∃ tr c, ans i = .judged tr ∧
      (DirTag.main, (1 / cfg.d) ^ i, Verdict.rej c) ∈ res.tested) ∧
    res.A.core.armed = true) ∧
  (∀ k v, res.acc = some (.soc k v) → k < cfg.soc ∧ res.A.core.armed = true) ∧
  (res.acc = some .tiny → res.A.core.armed = false) ∧
  (res.acc = none → 1 ≤ res.rungs ∧ res.α = (1 / cfg.d) ^ res.rungs ∧
    ((res.exit = some .alphaMin ∧ L.aMax * (1 / cfg.d) ^ res.rungs < res.αmin) ∨
     (res.exit = some .bound ∧ res.rungs = kMaxTrials)) ∧
    (∀ p ∈ res.tested, p.2.2.isAcc = false) ∧
    (res.uneval = 0 → ∃ c, (DirTag.main, (1 : ℝ), Verdict.rej c) ∈ res.tested))

/-- An exit (the α_min test or the trial bound) from a rung `j > 0`. -/
theorem lres_exit (cfg : Cfg) (L : LadderIn) (ans : ℕ → Rung) (A0 : AccS) (n j : ℕ) (α : ℝ)
    (r : LadderRes) (h : LEntry cfg L ans A0 n j α r) (hj : 0 < j) (am : ℝ)
    (ham : 0 < r.αmin → am = r.αmin) (e : Exit)
    (he : (e = .alphaMin ∧ L.aMax * α < am) ∨ (e = .bound ∧ j = kMaxTrials)) :
    LRes cfg L ans A0 { r with αmin := am, α := α, exit := some e } := by
  obtain ⟨-, -, hα, hrung, hacc, -, htr, htest, hprev, hunev, harm, hev⟩ := h
  refine ⟨htr, fun p hp => testedOk_mono cfg L ans _ _ ham p (htest p hp).1, hev,
    fun _ => harm, fun j v h => by simp [hacc] at h, fun k v h => by simp [hacc] at h,
    fun h => by simp [hacc] at h, fun _ => ⟨?_, ?_, ?_, fun p hp => (htest p hp).2, ?_⟩⟩
  · show 1 ≤ r.rungs; omega
  · show α = (1 / cfg.d) ^ r.rungs; rw [hrung, hα]
  · show (some e = some Exit.alphaMin ∧ L.aMax * (1 / cfg.d) ^ r.rungs < am) ∨
      (some e = some Exit.bound ∧ r.rungs = kMaxTrials)
    rw [hrung, ← hα]
    rcases he with ⟨rfl, h1⟩ | ⟨rfl, h1⟩
    · exact Or.inl ⟨rfl, h1⟩
    · exact Or.inr ⟨rfl, h1⟩
  · intro hu
    rcases hprev 0 hj with h0 | ⟨tr, c, -, hc⟩
    · have := hunev 0 hj h0
      change 0 < r.uneval at this
      change r.uneval = 0 at hu
      omega
    · exact ⟨c, by simpa using hc⟩

/-- **The rung loop's invariant**: from an entry satisfying `LEntry`, `ladderGo` returns a result
satisfying `LRes`. -/
theorem ladderGo_spec (cfg : Cfg) (L : LadderIn) (ans : ℕ → Rung) (A0 : AccS) :
    ∀ n j α r, LEntry cfg L ans A0 n j α r → LRes cfg L ans A0 (ladderGo cfg L ans n j α r) := by
  intro n
  induction n with
  | zero =>
    intro j α r h
    obtain ⟨h1, h2, -⟩ := h
    simp only [kMaxTrials] at h1 h2
    omega
  | succ n ih =>
    intro j α r h
    have hE := h
    obtain ⟨hfuel, hjle, hα, hrung, hacc, hαm0, htr, htest, hprev, hunev, harm, hev⟩ := h
    rw [ladderGo.eq_2]
    dsimp only
    set sl := (if 0 < L.aMax then L.dd / L.aMax else L.dd) with hsl
    set am := (if 0 < j ∧ r.αmin = 0 then alphaMin r.A L.cur sl else r.αmin) with ham
    have ham1 : 0 < r.αmin → am = r.αmin := fun h => by
      rw [ham, ite_eq_right (fun h' => h.ne' h'.2)]
    have ham2 : 0 ≤ am := by
      rw [ham]; split_ifs
      · exact (alphaMin_pos _ _ _).le
      · exact hαm0
    have ham3 : 0 < j → 0 < am := fun hj => by
      rw [ham]; split_ifs with h'
      · exact alphaMin_pos _ _ _
      · exact lt_of_le_of_ne hαm0 (fun h0 => h' ⟨hj, h0.symm⟩)
    by_cases hx1 : 0 < j ∧ L.aMax * α < am
    · rw [ite_eq_left hx1]
      exact lres_exit cfg L ans A0 (n + 1) j α r hE hx1.1 am ham1 .alphaMin (Or.inl ⟨rfl, hx1.2⟩)
    rw [ite_eq_right hx1]
    by_cases hx2 : 0 < j ∧ kMaxTrials ≤ j
    · rw [ite_eq_left hx2]
      exact lres_exit cfg L ans A0 (n + 1) j α r hE hx2.1 am ham1 .bound
        (Or.inr ⟨rfl, le_antisymm hjle hx2.2⟩)
    rw [ite_eq_right hx2]
    have hjlt : j < kMaxTrials := by
      rcases Nat.eq_zero_or_pos j with h0 | h0
      · rw [h0]; norm_num [kMaxTrials]
      · exact lt_of_not_ge (fun h' => hx2 ⟨h0, h'⟩)
    have hadm : j = 0 ∨ (0 < am ∧ am ≤ L.aMax * α) := by
      rcases Nat.eq_zero_or_pos j with h0 | h0
      · exact Or.inl h0
      · exact Or.inr ⟨ham3 h0, le_of_not_gt (fun h' => hx1 ⟨h0, h'⟩)⟩
    have htestAm : ∀ p ∈ r.tested, TestedOk cfg L ans am p :=
      fun p hp => testedOk_mono cfg L ans _ _ ham1 p (htest p hp).1
    have hαd : α / cfg.d = (1 / cfg.d) ^ (j + 1) := by rw [hα, pow_succ]; ring
    have hfuel' : n + (j + 1) = kMaxTrials + 1 := by omega
    cases hj : ans j with
    | uneval =>
      dsimp only
      apply ih
      refine ⟨hfuel', by omega, hαd, by show r.rungs + 1 = j + 1; omega, hacc, ham2, htr,
        fun p hp => ⟨htestAm p hp, (htest p hp).2⟩, ?_, ?_, harm, hev⟩
      · intro i hi
        rcases Nat.lt_succ_iff_lt_or_eq.mp hi with hi | rfl
        · exact hprev i hi
        · exact Or.inl hj
      · intro i _ _; show 0 < r.uneval + 1; omega
    | judged tr =>
      dsimp only
      by_cases htiny : L.tiny = true ∧ j = 0
      · rw [ite_eq_left htiny]
        refine ⟨?_, fun p hp => htestAm p hp, ?_, fun h => by simp at h, fun j v h => by simp at h,
          fun k v h => by simp at h, fun _ => ?_, fun h => by simp at h⟩
        · show accRun A0 (r.events ++ [AccEv.unchecked]) = some (uncheckedOp r.A, r.clears)
          have := accRun_snoc A0 r.events r.A r.clears AccEv.unchecked (uncheckedOp r.A) 0 htr rfl
          simpa using this
        · rintro ⟨t, ht⟩
          show r.tested ≠ []
          apply hev
          refine ⟨t, ?_⟩
          rcases List.mem_append.mp ht with ht | ht
          · exact ht
          · simp at ht
        · show (uncheckedOp r.A).core.armed = false
          simp [uncheckedOp, withCore_core]
      rw [ite_eq_right htiny]
      set t : TestIn := { cur := L.cur, trial := tr, predF := -α * L.dd, α := L.aMax * α } with ht
      have hnew : TestedOk cfg L ans am (DirTag.main, α, (accTest r.A t).1) := by
        refine Or.inl ⟨rfl, j, hjlt, hα, ⟨tr, hj⟩, ?_⟩
        rcases hadm with h0 | h0
        · exact Or.inl h0
        · exact Or.inr ⟨h0.1, by rw [← hα]; exact h0.2⟩
      have htestAll : ∀ p ∈ r.tested ++ [(DirTag.main, α, (accTest r.A t).1)],
          TestedOk cfg L ans am p := by
        intro p hp
        rcases List.mem_append.mp hp with hp | hp
        · exact htestAm p hp
        · simp only [List.mem_singleton] at hp; subst hp; exact hnew
      by_cases hA : (accTest r.A t).1.isAcc = true
      · rw [ite_eq_left hA]
        refine ⟨accRun_snoc _ _ _ _ _ _ _ htr rfl, htestAll, fun _ => by simp, fun h => by simp at h,
          ?_, fun k v h => by simp at h, fun h => by simp at h, fun h => by simp at h⟩
        intro j' v h
        simp only [Option.some.injEq, Acc.main.injEq] at h
        obtain ⟨rfl, rfl⟩ := h
        refine ⟨hA, hα, ?_, ?_, accTest_acc_armed _ _ hA⟩
        · rcases hadm with h0 | h0
          · exact Or.inl h0
          · exact Or.inr ⟨hjlt, by rw [← hα]; exact h0.2⟩
        · intro i hi
          rcases hprev i hi with h1 | ⟨tr', c, h1, h2⟩
          · exact Or.inl h1
          · exact Or.inr ⟨tr', c, h1, List.mem_append_left _ h2⟩
      have hA' : (accTest r.A t).1.isAcc = false := by simpa using hA
      obtain ⟨hk2, harm2⟩ := accTest_rej _ _ hA'
      rw [ite_eq_right hA]
      have htr2 : accRun A0 (r.events ++ [AccEv.test t]) = some ((accTest r.A t).2.1, r.clears) := by
        have := accRun_snoc A0 r.events r.A r.clears (AccEv.test t) (accTest r.A t).2.1 0 htr
          (by simp [accStep, hk2])
        simpa using this
      obtain ⟨c0, hc0⟩ := verdict_rej _ hA'
      have hrej2 : ∀ p ∈ r.tested ++ [(DirTag.main, α, (accTest r.A t).1)],
          TestedOk cfg L ans am p ∧ p.2.2.isAcc = false := by
        intro p hp
        refine ⟨htestAll p hp, ?_⟩
        rcases List.mem_append.mp hp with hp | hp
        · exact (htest p hp).2
        · simp only [List.mem_singleton] at hp; subst hp; exact hA'
      have hprev2 : ∀ i < j + 1, ans i = .uneval ∨ ∃ tr c, ans i = .judged tr ∧
          (DirTag.main, (1 / cfg.d) ^ i, Verdict.rej c) ∈
            r.tested ++ [(DirTag.main, α, (accTest r.A t).1)] := by
        intro i hi
        rcases Nat.lt_succ_iff_lt_or_eq.mp hi with hi | rfl
        · rcases hprev i hi with h1 | ⟨tr', c, h1, h2⟩
          · exact Or.inl h1
          · exact Or.inr ⟨tr', c, h1, List.mem_append_left _ h2⟩
        · exact Or.inr ⟨tr, c0, hj, by rw [← hα, ← hc0]; simp⟩
      have hunev2 : ∀ i < j + 1, ans i = .uneval → 0 < r.uneval := by
        intro i hi hu
        rcases Nat.lt_succ_iff_lt_or_eq.mp hi with hi | rfl
        · exact hunev i hi hu
        · rw [hj] at hu; exact absurd hu (by simp)
      have hev2 : (∃ t', AccEv.test t' ∈ r.events ++ [AccEv.test t]) →
          r.tested ++ [(DirTag.main, α, (accTest r.A t).1)] ≠ [] := fun _ => by simp
      by_cases hsoc : j = 0 ∧ L.socOn = true ∧ 0 ≤ tr.θ ∧ L.θc ≤ tr.θ
      · rw [ite_eq_left hsoc]
        obtain ⟨rfl, -⟩ := hsoc
        by_cases hseed : ¬ L.socSeedOk = true
        · rw [ite_eq_left hseed]
          apply ih
          exact ⟨hfuel', by norm_num [kMaxTrials], hαd, by show r.rungs + 1 = 1; omega, hacc, ham2,
            htr2, hrej2, hprev2, fun i hi hu => by show 0 < r.uneval + 1; omega,
            fun _ => harm2, hev2⟩
        rw [ite_eq_right hseed]
        set R : LadderRes :=
          { acc := r.acc, A := (accTest r.A t).2.1, α := α / cfg.d,
            rungs := r.rungs + 1, αmin := am, exit := r.exit,
            firstRej := r.firstRej.orElse fun _ => some 0,
            θFirstRej := if r.firstRej.isNone = true then some tr.θ else r.θFirstRej,
            uneval := r.uneval, clears := r.clears,
            tested := r.tested ++ [(DirTag.main, α, (accTest r.A t).1)],
            events := r.events ++ [AccEv.test t] } with hR
        obtain ⟨s1, s2, s3, s4, s5, s6, s7, s8⟩ := socGo_spec A0 L sl cfg.soc cfg.soc 0 tr.θ R
          (by simp) hacc htr2 (fun p hp => (hrej2 p hp).2) (fun _ => harm2) hev2
        rcases s8 with ⟨hn, hsα, hsrej, hsarm⟩ | ⟨k', v, hsome, hk', hsarm⟩
        · rw [hn]
          dsimp only
          apply ih
          refine ⟨hfuel', by norm_num [kMaxTrials], hαd, by rw [s2]; show r.rungs + 1 = 1; omega, rfl,
            by rw [s3]; exact ham2, s1, ?_, ?_, ?_, fun h => hsarm h, s7⟩
          · intro p hp
            refine ⟨?_, hsrej p hp⟩
            rw [s3]
            rcases s6 p hp with hp' | ⟨k, hk, h1, h2⟩
            · exact (hrej2 p hp').1
            · exact Or.inr ⟨k, hk, h1, h2⟩
          · intro i hi
            rcases hprev2 i hi with h1 | ⟨tr', c, h1, h2⟩
            · exact Or.inl h1
            · exact Or.inr ⟨tr', c, h1, s5 _ h2⟩
          · intro i hi hu
            have : i = 0 := by omega
            subst this
            rw [hj] at hu; exact absurd hu (by simp)
        · rw [hsome]
          dsimp only
          refine ⟨s1, ?_, s7, fun h => by rw [hsome] at h; simp at h, fun j v h => by
            rw [hsome] at h; simp at h, ?_, fun h => by rw [hsome] at h; simp at h,
            fun h => by rw [hsome] at h; simp at h⟩
          · intro p hp
            rw [s3]
            rcases s6 p hp with hp' | ⟨k, hk, h1, h2⟩
            · exact (hrej2 p hp').1
            · exact Or.inr ⟨k, hk, h1, h2⟩
          · intro k v' h
            rw [hsome] at h
            simp only [Option.some.injEq, Acc.soc.injEq] at h
            obtain ⟨rfl, -⟩ := h
            exact ⟨hk', hsarm⟩
      rw [ite_eq_right hsoc]
      apply ih
      exact ⟨hfuel', by omega, hαd, by show r.rungs + 1 = j + 1; omega, hacc, ham2,
        htr2, hrej2, hprev2, hunev2, fun _ => harm2, hev2⟩

/-- The ladder's start satisfies the rung loop's entry invariant. -/
theorem lentry_start (cfg : Cfg) (L : LadderIn) (ans : ℕ → Rung) (A : AccS) :
    LEntry cfg L ans A (kMaxTrials + 1) 0 1 (LadderRes.start A) := by
  refine ⟨rfl, Nat.zero_le _, by simp, rfl, rfl, le_refl _, rfl, ?_, fun i hi => absurd hi (by omega),
    fun i hi => absurd hi (by omega), fun h => absurd rfl h, ?_⟩
  · intro p hp; simp [LadderRes.start] at hp
  · rintro ⟨t, ht⟩; simp [LadderRes.start] at ht

/-- The ladder off `kNone` returns what the rung loop returns. -/
theorem ladder_spec (cfg : Cfg) (hls : cfg.lsNone = false) (L : LadderIn) (ans : ℕ → Rung)
    (A : AccS) : LRes cfg L ans A (ladder cfg L ans A) := by
  unfold ladder
  rw [ite_eq_right (by simp [hls])]
  exact ladderGo_spec cfg L ans A _ _ _ _ (lentry_start cfg L ans A)

/-- The ladder under `kNone`: accepted at once, no test, nothing changed. -/
theorem ladder_lsNone (cfg : Cfg) (hls : cfg.lsNone = true) (L : LadderIn) (ans : ℕ → Rung)
    (A : AccS) :
    ladder cfg L ans A = { LadderRes.start A with acc := some (.main 0 .accF), exit := some .accepted } := by
  unfold ladder
  rw [ite_eq_left (by simp [hls])]

/-! ## The ladder (§4 (13)–(18)) -/

/-- **(13)** The ladder's acceptance events replay, from the incoming state, to the state and the
clear count the ladder returns: every test is an `is_iterate_acceptable` call (IG:1279-1291,
IG:1792-1805), the tiny step its `notify_unchecked_step` (IG:1268), and nothing else touches the
acceptance state. Exact arithmetic; the round-off relaxation of the acceptance comparisons is not
modelled (IFP-12) and changes verdicts, not the trace's shape. -/
theorem ladder_trace (cfg : Cfg) (L : LadderIn) (ans : ℕ → Rung) (A : AccS) :
    accRun A (ladder cfg L ans A).events =
      some ((ladder cfg L ans A).A, (ladder cfg L ans A).clears) := by
  cases hls : cfg.lsNone
  · exact (ladder_spec cfg hls L ans A).1
  · rw [ladder_lsNone cfg hls]; rfl

/-- **(14)** An accepted main rung: the first rung, or an admitted rung (below the trial bound,
the absolute rung at or above α_min, IG:1223-1237); every earlier rung un-evaluable or tested and
rejected. Bridges the merged `Commit.ladderF/H` `hmin`, `hfirst` (IpmV021Commit) and
`lsOut_ladder_commit` (IpmLineSearchTermination): the code side, for the transcribed ladder. The
rung `α` is `(1/d)^j` in exact reals; the code divides repeatedly (IFP-1), and its acceptance
comparisons carry a round-off relaxation this model does not (IFP-12). The hypothesis `hv`
(`cfg.valid`) of the approved text is dropped (2026-12-17): the proof does not read it. The
hypothesis `hls` (`cfg.lsNone = false`) is dropped too (2026-12-17): it is NOT implied by the other
hypotheses, but the statement also holds without it (under `kNone` the ladder accepts rung 0
untested with `α = 1 = (1/d)^0`, and the other conjuncts hold at `j = 0`). -/
theorem ladder_accept_rung (cfg : Cfg) (L : LadderIn)
    (ans : ℕ → Rung) (A : AccS) (j : ℕ) (v : Verdict)
    (h : (ladder cfg L ans A).acc = some (.main j v)) :
    v.isAcc = true ∧ (ladder cfg L ans A).α = (1 / cfg.d) ^ j ∧
    (j = 0 ∨ (j < kMaxTrials ∧ (ladder cfg L ans A).αmin ≤ L.aMax * (1 / cfg.d) ^ j)) ∧
    ∀ i < j, ans i = .uneval ∨
      ∃ tr c, ans i = .judged tr ∧ (DirTag.main, (1 / cfg.d) ^ i, Verdict.rej c) ∈
        (ladder cfg L ans A).tested := by
  cases hls : cfg.lsNone
  · obtain ⟨h1, h2, h3, h4, -⟩ := (ladder_spec cfg hls L ans A).2.2.2.2.1 j v h
    exact ⟨h1, h2, h3, h4⟩
  · rw [ladder_lsNone cfg hls] at h ⊢
    simp only [Option.some.injEq, Acc.main.injEq] at h
    obtain ⟨rfl, rfl⟩ := h
    exact ⟨rfl, by simp [LadderRes.start], Or.inl rfl, fun i hi => absurd hi (Nat.not_lt_zero i)⟩

/-- **(15)** An exhausted ladder: every test rejected, and the exit is the α_min test
(IG:1227-1232) or the trial bound (IG:1233-1236), with `α = (1/d)^rungs`. The α_min exit is the
merged restore precondition (`LSOut.restore`, `lsOut_restore_hrej`); the 100-trial exit is not
covered by the merged `CommitA7.restore` and is stated here. Exact arithmetic: α and α_min are FP
in the code (IFP-1, IFP-8), the comparisons carry a round-off relaxation (IFP-12). The drafted
hypothesis `hv` was not read and is dropped (2026-12-17); `hls` (`cfg.lsNone = false`) is dropped
too (2026-12-17): it is implied by `h` (under `kNone` the ladder accepts). -/
theorem ladder_exhaust_alpha (cfg : Cfg) (L : LadderIn)
    (ans : ℕ → Rung) (A : AccS) (h : (ladder cfg L ans A).acc = none) :
    1 ≤ (ladder cfg L ans A).rungs ∧
    (ladder cfg L ans A).α = (1 / cfg.d) ^ (ladder cfg L ans A).rungs ∧
    (((ladder cfg L ans A).exit = some .alphaMin ∧
        L.aMax * (1 / cfg.d) ^ (ladder cfg L ans A).rungs < (ladder cfg L ans A).αmin) ∨
     ((ladder cfg L ans A).exit = some .bound ∧ (ladder cfg L ans A).rungs = kMaxTrials)) ∧
    ∀ p ∈ (ladder cfg L ans A).tested, p.2.2.isAcc = false := by
  have hls : cfg.lsNone = false := by
    cases hls : cfg.lsNone
    · rfl
    · rw [ladder_lsNone cfg hls] at h; simp at h
  obtain ⟨h1, h2, h3, h4, -⟩ := (ladder_spec cfg hls L ans A).2.2.2.2.2.2.2 h
  exact ⟨h1, h2, h3, h4⟩

/-- **(16)** Every test the ladder records: a main rung `i < 100` that was judged, at
`α = (1/d)^i`, the first rung or one at or above α_min (IG:1223-1237, 1279-1291); or a correction
`k < max_soc` at the reference step (relative α = 1, IG:1723-1736, 1792-1801). The code side of
`Commit.ladderF/H`'s `hmin` (IpmV021Commit). Exact arithmetic (IFP-1, IFP-8, IFP-12). The
drafted hypothesis `hv` was not read and is dropped (2026-12-17); `hls` (`cfg.lsNone = false`) is
dropped too (2026-12-17): it is implied by `hp` (under `kNone` nothing is tested). -/
theorem ladder_tested_alphas (cfg : Cfg) (L : LadderIn)
    (ans : ℕ → Rung) (A : AccS) (p : DirTag × ℝ × Verdict)
    (hp : p ∈ (ladder cfg L ans A).tested) :
    (p.1 = .main ∧ ∃ i < kMaxTrials, p.2.1 = (1 / cfg.d) ^ i ∧ (∃ tr, ans i = .judged tr) ∧
       (i = 0 ∨ (ladder cfg L ans A).αmin ≤ L.aMax * (1 / cfg.d) ^ i)) ∨
    (∃ k < cfg.soc, p.1 = .soc k ∧ p.2.1 = 1) := by
  have hls : cfg.lsNone = false := by
    cases hls : cfg.lsNone
    · rfl
    · rw [ladder_lsNone cfg hls] at hp; simp [LadderRes.start] at hp
  rcases (ladder_spec cfg hls L ans A).2.1 p hp with ⟨h1, i, hi, h2, h3, h4⟩ | h'
  · exact Or.inl ⟨h1, i, hi, h2, h3, h4.imp_right (fun h => h.2)⟩
  · exact Or.inr h'

/-- **(17)** An exhausted ladder that made a test leaves the acceptance state disarmed: every
rejection runs the test's disarm (IG:2275) and arms nothing. No arithmetic tolerance enters (a
flag; IFP-12 changes which verdict, not that a rejection disarms). -/
theorem ladder_exhaust_disarmed (cfg : Cfg) (L : LadderIn) (ans : ℕ → Rung) (A : AccS)
    (h : (ladder cfg L ans A).acc = none) (hj : (ladder cfg L ans A).tested ≠ []) :
    (ladder cfg L ans A).A.core.armed = false := by
  cases hls : cfg.lsNone
  · exact (ladder_spec cfg hls L ans A).2.2.2.1 h hj
  · rw [ladder_lsNone cfg hls] at h; simp at h

/-- The rung loop on a ladder whose every rung is un-evaluable: no test, no event, one
un-evaluable entry per rung. -/
theorem ladderGo_all_uneval (cfg : Cfg) (L : LadderIn) (ans : ℕ → Rung)
    (h : ∀ i, ans i = .uneval) :
    ∀ n j α r, (ladderGo cfg L ans n j α r).A = r.A ∧ (ladderGo cfg L ans n j α r).acc = r.acc ∧
      (ladderGo cfg L ans n j α r).θFirstRej = r.θFirstRej ∧
      (ladderGo cfg L ans n j α r).events = r.events ∧
      (r.uneval = r.rungs →
        (ladderGo cfg L ans n j α r).uneval = (ladderGo cfg L ans n j α r).rungs) := by
  intro n
  induction n with
  | zero => intro j α r; rw [ladderGo.eq_1]; exact ⟨rfl, rfl, rfl, rfl, id⟩
  | succ n ih =>
    intro j α r
    rw [ladderGo.eq_2]
    dsimp only
    set am := (if 0 < j ∧ r.αmin = 0 then
      alphaMin r.A L.cur (if 0 < L.aMax then L.dd / L.aMax else L.dd) else r.αmin)
    by_cases hx1 : 0 < j ∧ L.aMax * α < am
    · rw [ite_eq_left hx1]; exact ⟨rfl, rfl, rfl, rfl, id⟩
    rw [ite_eq_right hx1]
    by_cases hx2 : 0 < j ∧ kMaxTrials ≤ j
    · rw [ite_eq_left hx2]; exact ⟨rfl, rfl, rfl, rfl, id⟩
    rw [ite_eq_right hx2]
    rw [h j]
    dsimp only
    obtain ⟨h1, h2, h3, h4, h5⟩ := ih (j + 1) (α / cfg.d)
      { r with αmin := am, rungs := r.rungs + 1, α := α / cfg.d, uneval := r.uneval + 1,
               firstRej := r.firstRej.orElse (fun _ => some j) }
    exact ⟨h1, h2, h3, h4, fun hu => h5 (by show r.uneval + 1 = r.rungs + 1; omega)⟩

/-- **(18)** A ladder whose every rung is un-evaluable leaves the acceptance state as it was, with
no acceptance and no event, one un-evaluable entry per rung counted (IG:1250-1257), and no
first-rejection θ. Restates `no_soc_after_eval_error` (IpmLineSearchTermination) and N1 at the
ladder. No arithmetic tolerance enters (no comparison is read). -/
theorem ladder_all_uneval_frame (cfg : Cfg) (hls : cfg.lsNone = false) (L : LadderIn)
    (ans : ℕ → Rung) (A : AccS) (h : ∀ i, ans i = .uneval) :
    (ladder cfg L ans A).A = A ∧ (ladder cfg L ans A).acc = none ∧
    (ladder cfg L ans A).uneval = (ladder cfg L ans A).rungs ∧
    (ladder cfg L ans A).θFirstRej = none ∧ (ladder cfg L ans A).events = [] := by
  unfold ladder
  rw [ite_eq_right (by simp [hls])]
  obtain ⟨h1, h2, h3, h4, h5⟩ := ladderGo_all_uneval cfg L ans h (kMaxTrials + 1) 0 1
    (LadderRes.start A)
  exact ⟨h1, h2, h5 rfl, h3, h4⟩

/-! ## The cap (§4 (20), (21)) -/

/-- **(20)** A rollback that is admitted leaves a cap in `[10⁻¹², 1]`, given the snapshot it
reads was taken from a cap `≤ 1` and an accepted relative step in `(0, 1]` (IS:3940-3963).
Exact reals; `next_cap` is a rounded product and quotient in the code (IFP-2). -/
theorem cap_bounds_inv (cfg : Cfg) (hv : cfg.valid) (s : CapS)
    (hrb : s.rbValid = true → s.rbCap ≤ 1 ∧ 0 < s.rbα ∧ s.rbα ≤ 1) (s' : CapS)
    (h : capRollback cfg s = some s') : capFloor cfg ≤ s'.cap ∧ s'.cap ≤ 1 := by
  simp only [capRollback] at h
  split_ifs at h with hc
  simp only [Option.some.injEq] at h
  subst h
  push Not at hc
  obtain ⟨hvalid, hfloor⟩ := hc
  obtain ⟨h1, h2, h3⟩ := hrb hvalid
  refine ⟨hfloor, ?_⟩
  show s.rbCap * s.rbα / cfg.d ≤ 1
  have hd : 1 < cfg.d := hv.1
  rw [div_le_one (by linarith)]
  by_cases hc0 : s.rbCap ≤ 0
  · nlinarith
  · push Not at hc0
    nlinarith

/-- **(21)** The floor is the constant `10⁻¹²` (IS:3699-3702), compared with the RELATIVE
`rbCap·rbα/d` (IS:3940-3942): a rollback of an accepted rung `j` of an uncapped iteration is
admitted iff `(1/d)^(j+1) ≥ 10⁻¹²` (for `d = 2`: `j ≤ 38`). The ladder's α_min (≥ 10⁻¹²,
IG:2563) bounds the ABSOLUTE rung `aMax·(1/d)^j ≤ (1/d)^j`, so an accepted rung can be refused a
rollback. Exact reals; the code's `next_cap` is rounded (IFP-2). -/
theorem rollback_admitted_after_accept (cfg : Cfg) (hv : cfg.valid) (s : CapS) (hc : s.cap = 1)
    (j : ℕ) : capRollback cfg (capCommit s ((1 / cfg.d) ^ j) false) ≠ none ↔
      capFloor cfg ≤ (1 / cfg.d) ^ (j + 1) := by
  have hd : 0 < cfg.d := by linarith [hv.1]
  have hpos : (0 : ℝ) < (1 / cfg.d) ^ j := pow_pos (by positivity) j
  have hnext : 1 * (1 / cfg.d) ^ j / cfg.d = (1 / cfg.d) ^ (j + 1) := by
    rw [pow_succ]; ring
  simp only [capRollback, capCommit, hpos, decide_true, Bool.not_false, Bool.and_self, ite_true,
    hc, hnext]
  constructor
  · intro h
    by_contra h'
    exact h (ite_eq_left (Or.inr (lt_of_not_ge h')))
  · intro h
    rw [ite_eq_right (fun h' => h'.elim (fun h1 => h1 trivial) (fun h1 => absurd h (not_le.mpr h1)))]
    exact Option.some_ne_none _

/-! ## The recovery chain -/

/-- A chain with no feasibility-switch link. -/
def Chain.noFS : Chain → Prop
  | .noop => True
  | .chained _ _ => True
  | .watchdog c => c.noFS
  | .feasSwitch _ => False

/-- A chain without the feasibility switch answers as-is or retry. -/
theorem noFS_act (cfg : Cfg) (c : Chain) (hc : c.noFS) (i : ChainIn) (s : ChainSt) :
    (chainRun cfg c i s).act = .asIs ∨ (chainRun cfg c i s).act = .retry := by
  induction c generalizing s with
  | noop => simp [chainRun]
  | chained _ _ => simp [chainRun]
  | watchdog inner ih =>
    simp only [Chain.noFS] at hc
    simp only [chainRun]
    split_ifs
    · exact ih hc _
    · split
      · exact ih hc _
      · exact ih hc _
      all_goals simp
  | feasSwitch inner _ => exact absurd hc (by simp [Chain.noFS])

/-- The chain's shape (IS:1339-1370): without restoration, no feasibility switch; with it, the
switch outermost over a chain without one. -/
theorem chainShape_cases (cfg : Cfg) :
    (cfg.resto = .off ∧ (chainShape cfg).noFS) ∨
    (cfg.resto ≠ .off ∧ ∃ w, w.noFS ∧ chainShape cfg = .feasSwitch w) := by
  unfold chainShape
  by_cases h : cfg.resto = .off
  · refine Or.inl ⟨h, ?_⟩
    rw [ite_eq_right (by simp [h])]
    split_ifs <;> simp [Chain.noFS]
  · refine Or.inr ⟨h, _, ?_, ite_eq_left h⟩
    split_ifs <;> simp [Chain.noFS]

/-- The feasibility switch's entry and soft answers: restoration inactive, depth `resto`; the
switch only when `entry_permitted`, the soft step only under the nested strategy. -/
theorem feasSwitch_entry (cfg : Cfg) (w : Chain) (hw : w.noFS) (i : ChainIn) (s : ChainSt)
    (h : (chainRun cfg (.feasSwitch w) i s).act = .switchFeas ∨
      (chainRun cfg (.feasSwitch w) i s).act = .soft) :
    i.active = false ∧ (chainRun cfg (.feasSwitch w) i s).depth = .resto ∧
    ((chainRun cfg (.feasSwitch w) i s).act = .switchFeas →
      entryPermitted cfg i.θc i.entries i.returned) ∧
    ((chainRun cfg (.feasSwitch w) i s).act = .soft → cfg.resto = .nested) := by
  have hw' := noFS_act cfg w hw i s
  simp only [chainRun] at h ⊢
  rcases hw' with hw' | hw' <;> split_ifs at h ⊢ <;> simp_all

/-- The feasibility switch passes an unresolved as-is answer outside restoration only when the
entry is refused, and, for the nested strategy, once the soft budget is spent (IG:2128-2148). -/
theorem feasSwitch_fail (cfg : Cfg) (w : Chain) (i : ChainIn) (s : ChainSt)
    (hi : i.active = false)
    (ha : (chainRun cfg (.feasSwitch w) i s).act = .asIs)
    (hd : (chainRun cfg (.feasSwitch w) i s).depth = .unresolved) :
    ¬ entryPermitted cfg i.θc i.entries i.returned ∧
    (cfg.resto = .nested → kMaxSoft < (chainRun cfg (.feasSwitch w) i s).st.soft) := by
  simp only [chainRun] at ha hd ⊢
  split_ifs at ha hd ⊢ <;> simp_all

/-! ## The dispatch leaves -/

/-- The dispatch's leaves that move the point (α > 0). -/
theorem dispatch_pos (cfg : Cfg) (x : DispIn) (o : ChainOut) (h : 0 < (dispatch cfg x o).α) :
    (∃ j v, x.lad.acc = some (.main j v) ∧
      ((cfg.lsNone = false ∧ (dispatch cfg x o).cls = .strategyAccept j ∧
          (dispatch cfg x o).α = x.lad.α) ∨
       (cfg.lsNone = true ∧ (dispatch cfg x o).cls = .lsNoneAccept ∧ (dispatch cfg x o).α = 1)) ∧
      (dispatch cfg x o).dir = .main ∧ (dispatch cfg x o).prep = false) ∨
    (∃ k v, x.lad.acc = some (.soc k v) ∧ (dispatch cfg x o).cls = .socAccept k ∧
      (dispatch cfg x o).α = 1 ∧ (dispatch cfg x o).dir = .soc k ∧ (dispatch cfg x o).prep = false) ∨
    (x.lad.acc = some .tiny ∧ (dispatch cfg x o).cls = .tinyAccept ∧ (dispatch cfg x o).α = 1 ∧
      (dispatch cfg x o).dir = .main ∧ (dispatch cfg x o).prep = false) ∨
    (x.lad.acc = none ∧ (dispatch cfg x o).cls = .softStep ∧ (dispatch cfg x o).α = 1 ∧
      (dispatch cfg x o).dir = .main ∧ (dispatch cfg x o).prep = true) ∨
    (x.lad.acc = none ∧
      ((dispatch cfg x o).cls = .wdArmCommit ∨ (dispatch cfg x o).cls = .wdRelaxCommit) ∧
      (dispatch cfg x o).α = 1 ∧ (dispatch cfg x o).dir = .main ∧ (dispatch cfg x o).prep = false) := by
  generalize hd : dispatch cfg x o = d at h ⊢
  unfold dispatch at hd
  repeat' split at hd
  all_goals (subst hd; simp_all [DispIn.good])

/-- The dispatch's watchdog-commit leaves (IS:5969-5980). -/
theorem dispatch_wd (cfg : Cfg) (x : DispIn) (o : ChainOut)
    (h : (dispatch cfg x o).cls = .wdArmCommit ∨ (dispatch cfg x o).cls = .wdRelaxCommit) :
    x.tinyFloor = false ∧ x.lad.acc = none ∧ x.lad.uneval = 0 ∧
    (dispatch cfg x o).α = (if 0 < x.lad.rungs then 1 else 0) ∧ (dispatch cfg x o).dir = .main := by
  generalize hd : dispatch cfg x o = d at h ⊢
  unfold dispatch at hd
  repeat' split at hd
  all_goals (subst hd; simp_all [DispIn.good])

/-- The dispatch's failure-exit leaves (IS:5926-5968). -/
theorem dispatch_lsFail (cfg : Cfg) (x : DispIn) (o : ChainOut)
    (h : (dispatch cfg x o).cls = .lsFailAcceptableStop ∨ (dispatch cfg x o).cls = .lsFailStall) :
    o.act = .asIs ∧ o.depth = .unresolved ∧ (x.nestedActive = false ∨ x.recentered = true) := by
  generalize hd : dispatch cfg x o = d at h ⊢
  unfold dispatch at hd
  repeat' split at hd
  all_goals (subst hd; simp_all [DispIn.good])
  all_goals (cases hn : x.nestedActive <;> simp_all)

/-- The dispatch's switch and soft leaves (IS:6003-6118). -/
theorem dispatch_entry (cfg : Cfg) (x : DispIn) (o : ChainOut)
    (h : (dispatch cfg x o).cls = .switchEntry ∨ (dispatch cfg x o).cls = .softStep ∨
      (dispatch cfg x o).cls = .softEscalate) :
    x.tinyFloor = false ∧ x.good = true ∧ x.exhausted = false ∧ x.lad.acc = none ∧
    ((dispatch cfg x o).cls = .switchEntry → o.act = .switchFeas) ∧
    ((dispatch cfg x o).cls = .softStep ∨ (dispatch cfg x o).cls = .softEscalate →
      o.act = .soft) ∧
    ((dispatch cfg x o).cls = .softEscalate → x.permitted = true) := by
  generalize hd : dispatch cfg x o = d at h ⊢
  unfold dispatch at hd
  repeat' split at hd
  all_goals (subst hd; simp_all [DispIn.good])

/-- The pre-stage keeps the arming flag. -/
theorem prepOp_armed (A : AccS) (x : Meas) : (prepOp A x).core.armed = A.core.armed := by
  cases A with
  | filter c l s r => simp only [prepOp]; split_ifs <;> rfl
  | funnel c τ ts tr => rfl

/-! ## The chain and the dispatch (§4 (24)–(30)) -/

/-- **(24)** No chain link gives up (IS:6119-6122 is unreachable in scope): every arm of
`chainRun` answers as-is, retry, switch or soft. Structural; no arithmetic tolerance enters. -/
theorem chain_never_gives_up (cfg : Cfg) (c : Chain) (i : ChainIn) (s : ChainSt) :
    (chainRun cfg c i s).act ≠ .giveUp := by
  induction c generalizing s with
  | noop => simp [chainRun]
  | chained _ _ => simp [chainRun]
  | watchdog inner ih =>
    simp only [chainRun]
    split_ifs
    · exact ih _
    · split
      · exact ih _
      · exact ih _
      all_goals simp
  | feasSwitch inner ih =>
    simp only [chainRun]
    have := ih s
    split_ifs <;> simp_all

/-- **(25)** One iteration's acceptance events (the ladder's, then the pre-stage's if the soft arm
ran it) replay, from the incoming state, to the state the iteration leaves; the chain contributes
no event (no link tests a trial under the key, IG:1632-1633, 1867-1868). The hypothesis `hz`
(`z.wf`) of the approved text is dropped (2026-12-17): the proof does not read it. Exact
arithmetic (IFP-12). -/
theorem step_trace (z : StepIn) :
    ∃ n, accRun z.A z.events = some (z.finalA, n) := by
  have h : accRun z.A z.lad.events = some (z.lad.A, z.lad.clears) :=
    ladder_trace z.cfg z.L z.ans z.A
  unfold StepIn.events StepIn.finalA
  by_cases hp : z.res.prep = true
  · rw [ite_eq_left hp, ite_eq_left hp]
    exact ⟨_, accRun_snoc _ _ _ _ _ _ _ h rfl⟩
  · rw [ite_eq_right hp, ite_eq_right hp, List.append_nil]
    exact ⟨_, h⟩

/-- **(26)** The inertia arm (IS:5758-5809) never moves the point: every leaf has `α = 0`.
Structural; no arithmetic tolerance enters. -/
theorem inertia_dispatch_alpha_zero (cfg : Cfg) (x : DispIn) (o : ChainOut)
    (h : ((x.exhausted && x.good) || (x.noNum && x.numeric)) = true) :
    (dispatch cfg x o).α = 0 := by
  generalize hd : dispatch cfg x o = d
  unfold dispatch at hd
  repeat' split at hd
  all_goals (subst hd; simp_all [DispIn.good])

/-- **(27)** Under `kNone` the ladder accepts at once (IG:1129-1134), so off the tiny floor and the
inertia arm, with a good direction, the dispatch takes the `kNone` accept with α = 1 and notifies
(IS:6127-6135); no chain arm is reached. Derives Y3 (`kNone_dispatch_never`, IpmStepRules) with
`tinyFloor = false`. The approved text's `hn` (`(noNum && numeric) = false`) is dropped
(2026-12-17): it is implied by `hg` (a good direction has `noNum = false`). Structural; no
arithmetic tolerance enters. -/
theorem lsNone_never_dispatches (z : StepIn) (hz : z.wf) (hls : z.cfg.lsNone = true)
    (htf : (z.disp z.lad).tinyFloor = false) (hg : (z.disp z.lad).good = true)
    (hk : (z.disp z.lad).exhausted = false) :
    z.res.cls = .lsNoneAccept ∧ z.res.α = 1 ∧ z.res.notify = true := by
  have hn : ((z.disp z.lad).noNum && (z.disp z.lad).numeric) = false := by
    unfold DispIn.good at hg
    cases h1 : (z.disp z.lad).noNum
    · rfl
    · rw [h1] at hg; simp at hg
  have hl : (z.disp z.lad).lad = z.lad := hz.2.1
  have hacc : (z.disp z.lad).lad.acc = some (.main 0 .accF) := by
    rw [hl]; show (ladder z.cfg z.L z.ans z.A).acc = _; rw [ladder_lsNone _ hls]
  have hres : z.res = dispatch z.cfg (z.disp z.lad) z.out := rfl
  rw [hres]
  unfold dispatch
  simp [htf, hk, hn, hg, hacc, hls]

/-- **(28)** `notify_step_accepted` fires exactly on a ladder accept (IS:6127-6135): a rung, `kNone`,
the in-ladder SOC accept (SC-7) or the tiny step; never on a chain or dispatch arm. The W2 reading
of IpmWatchdog and its F-7 refinement: with no chain rescue left, the fed rejections are the
dispatched ones. Structural; no arithmetic tolerance enters. -/
theorem notify_iff_plain_accept (cfg : Cfg) (x : DispIn) (o : ChainOut) :
    (dispatch cfg x o).notify = true ↔
      ((∃ j, (dispatch cfg x o).cls = .strategyAccept j) ∨ (dispatch cfg x o).cls = .lsNoneAccept ∨
       (∃ k, (dispatch cfg x o).cls = .socAccept k) ∨ (dispatch cfg x o).cls = .tinyAccept) := by
  generalize hd : dispatch cfg x o = d
  unfold dispatch at hd
  repeat' split at hd
  all_goals (subst hd; simp)

/-- **(30)** Retraction alignment (the P1 half of the design's `retract_aligns`): after a commit that
moved the point, the retraction is armed exactly when the commit was strategy-judged (a rung or the
in-ladder SOC accept), provided the main ladder made a judged test this iteration (`htest`; without
it, a soft step after an all-un-evaluable ladder leaves an earlier arming in place, §9 (9)).
`htest` restricts the scope and is checkable on the iteration's own trace. The approved text's
`hls` (`z.cfg.lsNone = false`) is dropped (2026-12-17): it is implied by `htest` (under `kNone` the
ladder records no event). No arithmetic tolerance enters (a flag). -/
theorem armed_after_commit (z : StepIn) (hz : z.wf)
    (htest : z.lad.events.any (fun e => match e with | .test _ => true | _ => false) = true)
    (hα : 0 < z.res.α) :
    z.finalA.core.armed = true ↔
      ((∃ j, z.res.cls = .strategyAccept j) ∨ ∃ k, z.res.cls = .socAccept k) := by
  have hls : z.cfg.lsNone = false := by
    cases hls : z.cfg.lsNone
    · rfl
    · have he : z.lad.events = [] := by
        show (ladder z.cfg z.L z.ans z.A).events = []
        rw [ladder_lsNone _ hls]; rfl
      rw [he] at htest; simp at htest
  have hl : (z.disp z.lad).lad = z.lad := hz.2.1
  have spec : LRes z.cfg z.L z.ans z.A z.lad := ladder_spec z.cfg hls z.L z.ans z.A
  have hT : z.lad.tested ≠ [] := by
    apply spec.2.2.1
    obtain ⟨e, he, hm⟩ := List.any_eq_true.mp htest
    cases e with
    | test t => exact ⟨t, he⟩
    | _ => simp at hm
  have hres : z.res = dispatch z.cfg (z.disp z.lad) z.out := rfl
  have hfin : z.finalA = if z.res.prep then prepOp z.lad.A z.prepMeas else z.lad.A := rfl
  rw [hfin, hres]
  rw [hres] at hα
  rcases dispatch_pos _ _ _ hα with ⟨j, v, hacc, hcase, -, hprep⟩ | ⟨k, v, hacc, hcls, -, -, hprep⟩ |
    ⟨hacc, hcls, -, -, hprep⟩ | ⟨hacc, hcls, -, -, hprep⟩ | ⟨hacc, hcls, -, -, hprep⟩ <;>
    rw [hl] at hacc
  · rcases hcase with ⟨-, hcls, -⟩ | ⟨h1, -⟩
    · rw [hprep, hcls, ite_eq_right (by simp)]
      exact iff_of_true (spec.2.2.2.2.1 j v hacc).2.2.2.2 (Or.inl ⟨j, rfl⟩)
    · rw [hls] at h1; exact absurd h1 (by simp)
  · rw [hprep, hcls, ite_eq_right (by simp)]
    exact iff_of_true (spec.2.2.2.2.2.1 k v hacc).2 (Or.inr ⟨k, rfl⟩)
  · rw [hprep, hcls, ite_eq_right (by simp)]
    exact iff_of_false (by rw [spec.2.2.2.2.2.2.1 hacc]; simp) (by simp)
  · rw [hprep, hcls, ite_eq_left rfl]
    exact iff_of_false (by rw [prepOp_armed, spec.2.2.2.1 hacc hT]; simp) (by simp)
  · rw [hprep, ite_eq_right (by simp)]
    rcases hcls with hcls | hcls <;> rw [hcls] <;>
      exact iff_of_false (by rw [spec.2.2.2.1 hacc hT]; simp) (by simp)

/-! ## The commit census and the failure exit (§4 (31), (35)–(38)) -/

/-- **(31)** Commit-α census (the IC-1 successor at `907091f84`): no arm commits an untested rung.
Every commit with α > 0 is a tested and accepted rung (`j = 0` or admitted), the `kNone` step, the
tiny step (untested by design, WB06 §3.9), the soft step (WB06 §3.3.2), a tested and accepted
correction `k < max_soc`, or the watchdog's relaxed commit of the first trial; there is no
exhaustion commit. The code side of the merged `Commit`/`NamedExc` (IpmV021Commit) and of
`committed_not_tested`, `committed_rung_tested_iff` (IpmConformed); on each tested arm the
committed point is `post` of the tested one (`commit_conform`, IpmV021Conform). Exact arithmetic:
α is `(1/d)^j` in reals and a repeated division in the code (IFP-1); the round-off relaxation of
the acceptance comparisons is not modelled (IFP-12). -/
theorem commit_alpha_cases (z : StepIn) (hz : z.wf) (hα : 0 < z.res.α) :
    (∃ j, z.res.cls = .strategyAccept j ∧ z.res.α = (1 / z.cfg.d) ^ j ∧ z.res.dir = .main ∧
       (j = 0 ∨ (j < kMaxTrials ∧ z.lad.αmin ≤ z.L.aMax * (1 / z.cfg.d) ^ j))) ∨
    ((z.res.cls = .lsNoneAccept ∨ z.res.cls = .tinyAccept ∨ z.res.cls = .softStep) ∧
       z.res.α = 1 ∧ z.res.dir = .main) ∨
    (∃ k < z.cfg.soc, z.res.cls = .socAccept k ∧ z.res.α = 1 ∧ z.res.dir = .soc k) ∨
    ((z.res.cls = .wdArmCommit ∨ z.res.cls = .wdRelaxCommit) ∧ z.res.α = 1 ∧ z.res.dir = .main) := by
  have hl : (z.disp z.lad).lad = z.lad := hz.2.1
  have hres : z.res = dispatch z.cfg (z.disp z.lad) z.out := rfl
  rw [hres] at hα ⊢
  rcases dispatch_pos _ _ _ hα with ⟨j, v, hacc, hcase, hdir, -⟩ |
    ⟨k, v, hacc, hcls, h1, hdir, -⟩ | ⟨-, hcls, h1, hdir, -⟩ | ⟨-, hcls, h1, hdir, -⟩ |
    ⟨-, hcls, h1, hdir, -⟩
  · rw [hl] at hacc
    rcases hcase with ⟨-, hcls, h1⟩ | ⟨-, hcls, h1⟩
    · obtain ⟨-, h2, h3, -⟩ := ladder_accept_rung z.cfg z.L z.ans z.A j v hacc
      refine Or.inl ⟨j, hcls, ?_, hdir, h3⟩
      rw [h1, hl]; exact h2
    · exact Or.inr (Or.inl ⟨Or.inl hcls, h1, hdir⟩)
  · rw [hl] at hacc
    have hk : k < z.cfg.soc := by
      cases hls : z.cfg.lsNone
      · exact ((ladder_spec z.cfg hls z.L z.ans z.A).2.2.2.2.2.1 k v hacc).1
      · have := ladder_lsNone z.cfg hls z.L z.ans z.A
        change (ladder z.cfg z.L z.ans z.A).acc = _ at hacc
        rw [this] at hacc; simp at hacc
    exact Or.inr (Or.inr (Or.inl ⟨k, hk, hcls, h1, hdir⟩))
  · exact Or.inr (Or.inl ⟨Or.inr (Or.inl hcls), h1, hdir⟩)
  · exact Or.inr (Or.inl ⟨Or.inr (Or.inr hcls), h1, hdir⟩)
  · exact Or.inr (Or.inr (Or.inr ⟨hcls, h1, hdir⟩))

/-- Off `kNone` the ladder is the rung loop; an unaccepted ladder is not `kNone`'s. -/
theorem lsNone_false_of_none (z : StepIn) (h : z.lad.acc = none) : z.cfg.lsNone = false := by
  cases hls : z.cfg.lsNone
  · rfl
  · have := ladder_lsNone z.cfg hls z.L z.ans z.A
    change (ladder z.cfg z.L z.ans z.A).acc = _ at h
    rw [this] at h; simp at h

/-- **(35)** The watchdog's relaxed commit takes the FIRST trial (α = 1 on the main direction,
IS:5969-5980), which was evaluated and rejected; the inner chain was not consulted. Exact
arithmetic; the rejection's comparisons carry a round-off relaxation in the code (IFP-12). -/
theorem wd_commit_first_trial (z : StepIn) (hz : z.wf)
    (h : z.res.cls = .wdArmCommit ∨ z.res.cls = .wdRelaxCommit) :
    z.res.α = 1 ∧ z.res.dir = .main ∧ z.lad.uneval = 0 ∧
    ∃ c, (DirTag.main, (1 : ℝ), Verdict.rej c) ∈ z.lad.tested := by
  have hl : (z.disp z.lad).lad = z.lad := hz.2.1
  obtain ⟨-, hacc, hun, hα, hdir⟩ := dispatch_wd _ _ _ h
  rw [hl] at hacc hun hα
  have hls := lsNone_false_of_none z hacc
  obtain ⟨h1, -, -, -, h5⟩ := (ladder_spec z.cfg hls z.L z.ans z.A).2.2.2.2.2.2.2 hacc
  refine ⟨?_, hdir, hun, h5 hun⟩
  have h1' : 0 < z.lad.rungs := h1
  change (dispatch z.cfg (z.disp z.lad) z.out).α = 1
  rw [hα, ite_eq_left h1']

/-- **(36)** The watchdog's relaxed commit is reached only with no un-evaluable entry (IS:5844
precedes IS:5969). Structural; no arithmetic tolerance enters. -/
theorem fallback_commit_no_uneval (z : StepIn)
    (h : z.res.cls = .wdArmCommit ∨ z.res.cls = .wdRelaxCommit) :
    (z.disp z.lad).lad.uneval = 0 :=
  (dispatch_wd _ _ _ h).2.2.1

/-- **(37)** Under the key an exhausted ladder nothing resolved is not committed: the phase stops
there (IS:5926-5968). With restoration configured that needs a refusal: restoration active (nested
with the one-shot re-centre spent, or proximal), or, inactive, the entry refused — for the nested
strategy only once the soft pre-stage's budget is spent (IG:2135-2140). The successor of F3: the
trigger is still exhaustion (FilterCriticality IL6R), and F3(ii)'s untested commit is gone. The
hypothesis `hsnap` of the approved text is dropped (2026-12-17): the proof does not read it (in the
active case the dispatch's re-centre guard gives the first disjunct; in the inactive case the
second does not read `nestedActive`). Structural; θ at the door is compared in exact reals (the
code's comparison is FP, IFP-12). -/
theorem ls_failure_needs_refusal (z : StepIn) (hz : z.wf) (hres : z.cfg.resto ≠ .off)
    (h : z.res.cls = .lsFailAcceptableStop ∨ z.res.cls = .lsFailStall) :
    ((z.disp z.lad).active = true ∧
      ((z.disp z.lad).nestedActive = false ∨ (z.disp z.lad).recentered = true)) ∨
    ((z.disp z.lad).active = false ∧
      ¬ entryPermitted z.cfg z.chainIn.θc z.chainIn.entries z.chainIn.returned ∧
      (z.cfg.resto = .nested → kMaxSoft < z.out.st.soft)) := by
  obtain ⟨hact, hdep, hnr⟩ := dispatch_lsFail _ _ _ h
  cases ha : (z.disp z.lad).active
  · refine Or.inr ⟨rfl, ?_⟩
    have hi : z.chainIn.active = false := by rw [hz.2.2.1, ha]
    rcases chainShape_cases z.cfg with ⟨hoff, -⟩ | ⟨-, w, -, hw⟩
    · exact absurd hoff hres
    · have := feasSwitch_fail z.cfg w z.chainIn z.st hi (by rw [← hw]; exact hact)
        (by rw [← hw]; exact hdep)
      rw [← hw] at this
      exact this
  · exact Or.inl ⟨rfl, hnr⟩

/-- **(38)** The restore trigger is still ladder exhaustion (the α_min exit or the trial bound;
`LSOut.restore`, `Commit.restore`'s `hrej`, FilterCriticality IL6R). The switch and the escalation
are gated by `entry_permitted`; the soft step is NOT (IG:2135-2137), and it exists only for the
nested strategy. Structural; θ at the door is compared in exact reals (IFP-12). -/
theorem chain_entry_needs_exhaustion (z : StepIn) (hz : z.wf)
    (h : z.res.cls = .switchEntry ∨ z.res.cls = .softStep ∨ z.res.cls = .softEscalate) :
    (z.disp z.lad).tinyFloor = false ∧ (z.disp z.lad).good = true ∧
    (z.disp z.lad).exhausted = false ∧ z.lad.acc = none ∧ z.out.depth = .resto ∧
    (z.disp z.lad).active = false ∧
    (z.res.cls = .switchEntry ∨ z.res.cls = .softEscalate →
      entryPermitted z.cfg z.chainIn.θc z.chainIn.entries z.chainIn.returned) ∧
    (z.res.cls = .softStep ∨ z.res.cls = .softEscalate → z.cfg.resto = .nested) := by
  obtain ⟨-, hl, hact, -, -, -, hperm, -, -⟩ := hz
  obtain ⟨htf, hg, hex, hacc, hsw, hsoft, hpe⟩ := dispatch_entry _ _ _ h
  rw [hl] at hacc
  have hout : z.out.act = .switchFeas ∨ z.out.act = .soft := by
    rcases h with h | h | h
    · exact Or.inl (hsw h)
    · exact Or.inr (hsoft (Or.inl h))
    · exact Or.inr (hsoft (Or.inr h))
  rcases chainShape_cases z.cfg with ⟨-, hno⟩ | ⟨-, w, hw, hsh⟩
  · rcases noFS_act z.cfg _ hno z.chainIn z.st with h1 | h1 <;>
      (change z.out.act = _ at h1; rcases hout with h2 | h2 <;> rw [h1] at h2 <;> simp at h2)
  have hout' : (chainRun z.cfg (.feasSwitch w) z.chainIn z.st).act = .switchFeas ∨
      (chainRun z.cfg (.feasSwitch w) z.chainIn z.st).act = .soft := by
    rw [← hsh]; exact hout
  obtain ⟨hi, hdep, hep, hnest⟩ := feasSwitch_entry z.cfg w hw z.chainIn z.st hout'
  rw [← hsh] at hdep hep hnest
  refine ⟨htf, hg, hex, hacc, hdep, by rw [← hact]; exact hi, ?_, ?_⟩
  · rintro (h1 | h1)
    · exact hep (hsw h1)
    · exact hperm.mp (hpe h1)
  · rintro (h1 | h1)
    · exact hnest (hsoft (Or.inl h1))
    · exact hnest (hsoft (Or.inr h1))

/-! ## The consistency model (§4 (40), §6) -/

/-- The ladder's first rung, judged and accepted (not the tiny step). -/
theorem ladder_first_accept (cfg : Cfg) (hls : cfg.lsNone = false) (L : LadderIn)
    (ans : ℕ → Rung) (A : AccS) (tr : Meas) (hL : L.tiny = false) (h0 : ans 0 = .judged tr)
    (hacc : (accTest A ⟨L.cur, tr, -1 * L.dd, L.aMax * 1⟩).1.isAcc = true) :
    (ladder cfg L ans A).acc = some (.main 0 (accTest A ⟨L.cur, tr, -1 * L.dd, L.aMax * 1⟩).1) := by
  unfold ladder
  rw [ite_eq_right (by simp [hls]), ladderGo.eq_2]
  simp only [LadderRes.start, lt_self_iff_false, false_and, ↓reduceIte, h0, hL, Bool.false_eq_true,
    hacc]

/-- The ladder's first rung judged and rejected, then correction 0 accepted (IG:1313-1330). -/
theorem ladder_first_soc_accept (cfg : Cfg) (hls : cfg.lsNone = false) (L : LadderIn)
    (ans : ℕ → Rung) (A : AccS) (tr tr1 : Meas) (b : Bool) (hL : L.tiny = false)
    (h0 : ans 0 = .judged tr)
    (hrej : (accTest A ⟨L.cur, tr, -1 * L.dd, L.aMax * 1⟩).1.isAcc = false)
    (hsoc : L.socOn = true) (hθ0 : 0 ≤ tr.θ) (hθc : L.θc ≤ tr.θ) (hseed : L.socSeedOk = true)
    (hS : 0 < cfg.soc) (hc : L.socCorr 0 = .dir (.judged tr1) b)
    (hacc : (accTest (accTest A ⟨L.cur, tr, -1 * L.dd, L.aMax * 1⟩).2.1
      ⟨L.cur, tr1, L.aMax * (-(if 0 < L.aMax then L.dd / L.aMax else L.dd)), L.aMax⟩).1.isAcc =
        true) :
    ∃ v, (ladder cfg L ans A).acc = some (.soc 0 v) := by
  obtain ⟨m, hm⟩ : ∃ m, cfg.soc = m + 1 := ⟨cfg.soc - 1, by omega⟩
  unfold ladder
  rw [ite_eq_right (by simp [hls]), ladderGo.eq_2]
  simp only [LadderRes.start, lt_self_iff_false, false_and, ↓reduceIte, h0, hL, Bool.false_eq_true,
    hrej, hsoc, hθ0, hθc, hseed, and_self, not_true_eq_false, hm, socGo, hc, hacc]
  exact ⟨_, rfl⟩

/-- A filter state past its lazy init rejects a trial above the ceiling, disarmed, and keeps
everything else (IG:2275, 2297-2300). Exact comparison (IFP-12). -/
theorem accTest_ceiling (c : Core) (l s r : FBook) (t : TestIn) (hi : c.init = true)
    (hθ : c.θinit = true) (hmax : c.θmax < t.trial.θ) :
    accTest (.filter c l s r) t = (.rej .ceiling, .filter { c with armed := false } l s r, false) := by
  simp [accTest, lazyInit, AccS.core, AccS.withCore, hi, hθ, hmax]

/-- The correction loop when every correction's back-solve is non-finite (IG:1748-1749): nothing
changes. -/
theorem socGo_nonfinite (L : LadderIn) (sl : ℝ) (h : ∀ k, L.socCorr k = .nonfiniteDir) :
    ∀ n k prev r, socGo L sl n k prev r = r := by
  intro n k prev r
  cases n with
  | zero => rfl
  | succ n => rw [socGo.eq_2, h k]

/-- The rung loop on a ladder whose every trial is above a filter state's ceiling, with the
first-trial SOC off or every correction's back-solve non-finite: nothing is accepted and no
un-evaluable entry is counted. Restated 2026-12-17 (the SOC case added; the old statement is the
first disjunct of `hsoc`). -/
theorem ladderGo_ceiling (cfg : Cfg) (L : LadderIn) (ans : ℕ → Rung) (hL : L.tiny = false)
    (hsoc : L.socOn = false ∨ (L.socSeedOk = true ∧ ∀ k, L.socCorr k = .nonfiniteDir)) (M : ℝ)
    (hans : ∀ j, ∃ tr, ans j = .judged tr ∧ M < tr.θ) :
    ∀ n j α r, (∃ c l s rr, r.A = .filter c l s rr ∧ c.init = true ∧ c.θinit = true ∧ c.θmax = M) →
      r.acc = none →
      (ladderGo cfg L ans n j α r).acc = none ∧ (ladderGo cfg L ans n j α r).uneval = r.uneval := by
  intro n
  induction n with
  | zero => intro j α r _ h; rw [ladderGo.eq_1]; exact ⟨h, rfl⟩
  | succ n ih =>
    intro j α r hA h
    rw [ladderGo.eq_2]
    dsimp only
    set am := (if 0 < j ∧ r.αmin = 0 then
      alphaMin r.A L.cur (if 0 < L.aMax then L.dd / L.aMax else L.dd) else r.αmin)
    by_cases hx1 : 0 < j ∧ L.aMax * α < am
    · rw [ite_eq_left hx1]; exact ⟨h, rfl⟩
    rw [ite_eq_right hx1]
    by_cases hx2 : 0 < j ∧ kMaxTrials ≤ j
    · rw [ite_eq_left hx2]; exact ⟨h, rfl⟩
    rw [ite_eq_right hx2]
    obtain ⟨tr, htr, hθ⟩ := hans j
    rw [htr]
    dsimp only
    rw [ite_eq_right (fun h' => by simp [hL] at h')]
    obtain ⟨c, l, s, rr, hAe, hi, hθi, hm⟩ := hA
    have hT := accTest_ceiling c l s rr ⟨L.cur, tr, -α * L.dd, L.aMax * α⟩ hi hθi
      (by rw [hm]; exact hθ)
    rw [hAe, hT]
    dsimp only
    rw [ite_eq_right (by simp [Verdict.isAcc])]
    by_cases hS : j = 0 ∧ L.socOn = true ∧ 0 ≤ tr.θ ∧ L.θc ≤ tr.θ
    · rw [ite_eq_left hS]
      rcases hsoc with hsoc | ⟨hseed, hnf⟩
      · have hon := hS.2.1
        rw [hsoc] at hon; exact absurd hon (by simp)
      rw [ite_eq_right (by simp [hseed]), socGo_nonfinite L _ hnf]
      dsimp only
      simp only [h]
      exact ih 1 (α / cfg.d) _ ⟨{ c with armed := false }, l, s, rr, rfl, hi, hθi, hm⟩ rfl
    · rw [ite_eq_right hS]
      exact ih (j + 1) (α / cfg.d) _ ⟨{ c with armed := false }, l, s, rr, rfl, hi, hθi, hm⟩ h

/-- Consistency data: a filter state in mid-phase, lazily initialized at `θ = 1` (θ bounds
`10⁻⁴`, `10⁴`), the filter list empty, nothing armed, outside the feasibility phase. -/
noncomputable def witCoreD : Core :=
  ⟨true, true, false, 1e-4, 1e4, false, (false, 0, 0), false, false, false⟩

/-- Consistency data: the acceptance state. -/
noncomputable def witAD : AccS := .filter witCoreD FBook.empty FBook.empty FBook.empty

/-- Consistency data: the current point (`θ = 1`, `φ = 0`). -/
noncomputable def witCur : Meas := ⟨1, 0, 0⟩

/-- Consistency data: an almost-feasible current point, `θ = tol/1000 ≤ 10⁻²·tol`, `φ = 0`
(added 2026-12-17). -/
noncomputable def witCurF (tol : ℝ) : Meas := ⟨tol / 1000, 0, 0⟩

/-- Consistency data: a trial that removes the infeasibility at the same `φ`. -/
noncomputable def witGood : Meas := ⟨0, 0, 0⟩

/-- Consistency data: a trial that doubles the infeasibility at the same `φ`. -/
noncomputable def witBad : Meas := ⟨2, 0, 0⟩

/-- Consistency data: a trial above the ceiling `θ_max = 10⁴`. -/
noncomputable def witHuge : Meas := ⟨2e4, 0, 0⟩

/-- Consistency data: every correction's trial is `witGood`, evaluable, its accumulation too. -/
noncomputable def witCorrGood : ℕ → SocCorr := fun _ => .dir (.judged witGood) true

/-- Consistency data: every correction's back-solve is non-finite (KD-9; added 2026-12-17). -/
def witCorrNF : ℕ → SocCorr := fun _ => .nonfiniteDir

/-- Consistency data: the ladder input at the current point `cur`. A descent slope (`dd = −1`),
the full step to the boundary (`aMax = 1`), no tiny step, the uncapped path, SOC's trigger θ the
current θ (`StepIn.wf`: one θ outside a nested phase), the seed evaluable, the corrections `corr`.
Amended 2026-12-17: `cur`, `corr` and the uncapped path are arguments or fields; SOC's trigger θ is
the current θ. -/
noncomputable def witL (cur : Meas) (socOn : Bool) (corr : ℕ → SocCorr) : LadderIn :=
  ⟨cur, -1, 1, false, socOn, cur.θ, true, corr, false⟩

/-- Consistency data: the chain's input; restoration active (and nested) iff `act`; `θ` at the
door; no entry yet. Amended 2026-12-17: the door's θ is an argument. -/
noncomputable def witChainIn (act : Bool) (θ : ℝ) : ChainIn := ⟨0, 0, act, act, θ, 0, 0⟩

/-- Consistency data: the chain's state: the watchdog reset, `soft` soft steps in a row. Amended
2026-12-17: the soft count is an argument. -/
noncomputable def witSt (soft : ℕ) : ChainSt := ⟨IpmWatchdog.reset0, soft, false⟩

/-- Consistency data: the dispatch's input: no tiny floor, a good direction with numerics, the
factorization not exhausted, not acceptable, `entry_permitted` read at the door's θ (no entry yet),
the soft step reduced iff `soft`; with `act`, restoration active, nested and the re-centre spent.
Amended 2026-12-17: the permission is read off the door (it was `false`). -/
noncomputable def witDisp (tol θ : ℝ) (act soft : Bool) (r : LadderRes) : DispIn :=
  ⟨false, false, false, true, false, r, act, act, act, false, .nested,
    decide (entryPermitted (defaultCfg tol) θ 0 0), false, soft⟩

/-- Consistency data: one iteration at the 0.2.1 defaults. -/
noncomputable def witStep (tol : ℝ) (L : LadderIn) (ans : ℕ → Rung) (act soft : Bool) (θ : ℝ)
    (s : ℕ) : StepIn :=
  ⟨defaultCfg tol, L, ans, witAD, witChainIn act θ, witSt s, witDisp tol θ act soft⟩

/-- The chain's shape at the defaults: the feasibility switch over the chained SOC link (no
watchdog, no extended link). -/
theorem witShape (tol : ℝ) : chainShape (defaultCfg tol) = .feasSwitch (.chained true false) := by
  simp [chainShape, defaultCfg]

/-- The chain at the defaults, restoration inactive, no soft step yet: the nested soft step
(IG:2135-2137). -/
theorem witOut_inactive (tol θ : ℝ) :
    chainRun (defaultCfg tol) (chainShape (defaultCfg tol)) (witChainIn false θ) (witSt 0) =
      ⟨.soft, .resto, witSt 1, false, none, false⟩ := by
  simp [chainShape, defaultCfg, chainRun, witChainIn, witSt, cancels, IpmWatchdog.reset0, kMaxSoft]

/-- The chain at the defaults, restoration active: the unresolved as-is answer (IG:2105-2113). -/
theorem witOut_active (tol θ : ℝ) (s : ℕ) :
    chainRun (defaultCfg tol) (chainShape (defaultCfg tol)) (witChainIn true θ) (witSt s) =
      ⟨.asIs, .unresolved, witSt s, false, none, false⟩ := by
  simp [chainShape, defaultCfg, chainRun, witChainIn, witSt]

/-- The chain at the defaults, restoration inactive, the soft budget spent (`soft = 10`) and the
entry refused: the unresolved as-is answer passes, the soft count at 11 (IG:2135, 2139-2140). Added
2026-12-17. -/
theorem witOut_spent (tol θ : ℝ) (h : ¬ entryPermitted (defaultCfg tol) θ 0 0) :
    chainRun (defaultCfg tol) (chainShape (defaultCfg tol)) (witChainIn false θ) (witSt kMaxSoft) =
      ⟨.asIs, .unresolved, witSt (kMaxSoft + 1), false, none, false⟩ := by
  rw [witShape]
  simp only [chainRun]
  have hn : (defaultCfg tol).resto = .nested := rfl
  simp [hn, witChainIn, witSt, cancels, IpmWatchdog.reset0, kMaxSoft, h]

/-- The chain at the defaults never answers with a cancelling watchdog state (the watchdog is off).
Added 2026-12-17. -/
theorem witOut_cancels (tol θ : ℝ) (act : Bool) (s : ℕ) :
    cancels (chainRun (defaultCfg tol) (chainShape (defaultCfg tol)) (witChainIn act θ)
      (witSt s)).st = false := by
  cases act
  · rw [witShape]
    simp only [chainRun]
    have hn : (defaultCfg tol).resto = .nested := rfl
    simp only [hn, witChainIn, witSt, cancels, IpmWatchdog.reset0]
    by_cases h1 : s + 1 ≤ kMaxSoft
    · simp [h1]
    · by_cases h2 : entryPermitted (defaultCfg tol) θ 0 0 <;> simp [h1, h2]
  · rw [witOut_active]; rfl

/-- The consistency steps are well formed. Amended 2026-12-17 for the strengthened `StepIn.wf`:
SOC wired only off a nested phase and off the capped path (the watchdog is off at the defaults),
one θ outside a nested phase, the permission read off the door. -/
theorem witStep_wf (tol : ℝ) (htol : 0 < tol) (L : LadderIn) (ans : ℕ → Rung) (act soft : Bool)
    (θ : ℝ) (s : ℕ) (hsoc : L.socOn = true → act = false) (hcap : L.capped = false)
    (hθ : act = false → L.θc = L.cur.θ ∧ θ = L.cur.θ) : (witStep tol L ans act soft θ s).wf := by
  refine ⟨⟨show (1 : ℝ) < 2 by norm_num, htol⟩, rfl, rfl, rfl,
    fun h => by simp [witStep, defaultCfg] at h, rfl, decide_eq_true_iff,
    fun h => ⟨show 0 < 4 by norm_num, hsoc h, fun h' => by simp [witStep, defaultCfg] at h', hcap⟩,
    ?_, fun h => by simp [witStep, witDisp, DispIn.good] at h, hθ⟩
  show false = cancels (if ((false && true) || (false && false)) = true then witSt s
    else (witStep tol L ans act soft θ s).out.st)
  simp only [Bool.false_and, Bool.or_self, Bool.false_eq_true, ite_false]
  exact (witOut_cancels tol θ act s).symm

/-- The witnesses' acceptance tests, evaluated: `witGood` from `witAD` is an H-type accept;
`witBad` is rejected (H-progress fails); after that rejection, the correction's `witGood` is an
H-type accept. The switching condition is gated off (`θ = 1 > θ_min = 10⁻⁴`). -/
theorem wit_tests :
    (accTest witAD ⟨witCur, witGood, -1 * -1, 1 * 1⟩).1.isAcc = true ∧
    (accTest witAD ⟨witCur, witBad, -1 * -1, 1 * 1⟩).1.isAcc = false ∧
    (accTest (accTest witAD ⟨witCur, witBad, -1 * -1, 1 * 1⟩).2.1
      ⟨witCur, witGood, 1 * (-(if (0 : ℝ) < 1 then -1 / 1 else -1)), 1⟩).1.isAcc = true := by
  refine ⟨?_, ?_, ?_⟩ <;>
    norm_num [accTest, lazyInit, AccS.core, AccS.withCore, witAD, witCoreD, witCur, witGood, witBad,
      member, filterAcceptable, FBook.empty, switching, hprog, accToCurrent, Meas.φ, noteRej,
      Verdict.isAcc, kGammaTheta, kGammaPhi]

/-- The ladder on `witHuge` from `witAD`: nothing accepted, no un-evaluable entry. -/
theorem wit_ceiling_ladder (tol : ℝ) (cur : Meas) (socOn : Bool) (corr : ℕ → SocCorr)
    (hsoc : socOn = false ∨ ∀ k, corr k = .nonfiniteDir) :
    (ladder (defaultCfg tol) (witL cur socOn corr) (fun _ => .judged witHuge) witAD).acc = none ∧
    (ladder (defaultCfg tol) (witL cur socOn corr) (fun _ => .judged witHuge) witAD).uneval = 0 := by
  have hls : (defaultCfg tol).lsNone = false := rfl
  have hlad := ladderGo_ceiling (defaultCfg tol) (witL cur socOn corr) (fun _ => .judged witHuge)
    rfl (hsoc.imp id (fun h => ⟨rfl, h⟩)) 1e4 (fun _ => ⟨witHuge, rfl, by norm_num [witHuge]⟩)
    (kMaxTrials + 1) 0 1 (LadderRes.start witAD) ⟨witCoreD, _, _, _, rfl, rfl, rfl, rfl⟩ rfl
  unfold ladder
  rw [ite_eq_right (by simp [hls])]
  exact hlad

/-- **(40) The rule-5 consistency model** (PROCESS rule 5; rule 6: `StepIn.wf` is satisfiable at
the shipped defaults), at the 0.2.1 defaults (filter, nested restoration, `soc = 4`, no extended
backtracking, watchdog off, `Mr = 2`, `d = 2`): well-formed iterations reaching (i) a plain strategy
accept (rung 0, H-type: `θ` 1 → 0 at the same `φ`); (ii) the in-ladder SOC accept (rung 0 rejected,
`θ` 1 → 2 ≥ SOC's trigger θ 1; correction 0 accepted, H-type); (iii) the soft step (every rung above
the ceiling `θ_max = 10⁴`, so the ladder exhausts, the first-trial SOC running and every correction's
back-solve non-finite; restoration inactive, the soft budget unspent, the soft step reducing); (iv)
the failure stall (the same exhausted ladder with the SOC off; restoration active and nested with the
one-shot re-centre spent; **DEGENERATE**: the restoration flags are set by hand, as the `f651ed1f8`
witness's were). Each witness is reached through the transcribed ladder, chain and dispatch, none
vacuously. Re-witnessed 2026-12-17 for the strengthened `StepIn.wf`: in (i)–(iii) the ladder's θ,
SOC's trigger θ and the door's θ are one quantity (1), the SOC is wired wherever the code wires it
((i)–(iii); not inside the nested phase of (iv)), and the door's permission is read off
`entry_permitted` (no leaf reached reads it). The non-degenerate failure stall outside restoration
is `consistency_ls_failure_refused`. Regimes **not** exercised: the funnel at a step level; the
watchdog; the proximal switch; the capped path; the tiny step and the tiny floor; the inertia arm; an
F-type accept and a membership or Armijo rejection; an un-evaluable rung; an un-evaluable SOC seed or
correction, an accumulation failure, SOC stagnation; an entry permitted at the door and read by the
dispatch; a nested-active phase beyond (iv); every FP edge (IFP). Exact arithmetic; the data's
margins (θ 0, 1, 2 against `θ_min = 10⁻⁴`, the `10⁻⁵` H-progress margin, `θ_max = 10⁴` against
`2·10⁴`) are far from round-off (IFP-12). -/
theorem consistency_default_v021 (tol : ℝ) (htol : 0 < tol) :
    (∃ z : StepIn, z.wf ∧ z.cfg = defaultCfg tol ∧ ∃ j, z.res.cls = .strategyAccept j) ∧
    (∃ z : StepIn, z.wf ∧ z.cfg = defaultCfg tol ∧ ∃ k, z.res.cls = .socAccept k) ∧
    (∃ z : StepIn, z.wf ∧ z.cfg = defaultCfg tol ∧ z.res.cls = .softStep) ∧
    (∃ z : StepIn, z.wf ∧ z.cfg = defaultCfg tol ∧ z.res.cls = .lsFailStall) := by
  obtain ⟨t1, t2, t3⟩ := wit_tests
  have hls : (defaultCfg tol).lsNone = false := rfl
  refine ⟨⟨witStep tol (witL witCur true witCorrGood) (fun _ => .judged witGood) false false 1 0,
      witStep_wf tol htol _ _ _ _ _ _ (fun _ => rfl) rfl (fun _ => ⟨rfl, rfl⟩), rfl, 0, ?_⟩,
    ⟨witStep tol (witL witCur true witCorrGood) (fun _ => .judged witBad) false false 1 0,
      witStep_wf tol htol _ _ _ _ _ _ (fun _ => rfl) rfl (fun _ => ⟨rfl, rfl⟩), rfl, 0, ?_⟩,
    ⟨witStep tol (witL witCur true witCorrNF) (fun _ => .judged witHuge) false true 1 0,
      witStep_wf tol htol _ _ _ _ _ _ (fun _ => rfl) rfl (fun _ => ⟨rfl, rfl⟩), rfl, ?_⟩,
    ⟨witStep tol (witL witCur false witCorrGood) (fun _ => .judged witHuge) true false 1 0,
      witStep_wf tol htol _ _ _ _ _ _ (fun h => by simp [witL] at h) rfl
        (fun h => absurd h (by simp)), rfl, ?_⟩⟩
  · have hacc := ladder_first_accept (defaultCfg tol) hls (witL witCur true witCorrGood)
      (fun _ => .judged witGood) witAD witGood rfl rfl t1
    show (dispatch (defaultCfg tol) (witDisp tol 1 false false
      (ladder (defaultCfg tol) (witL witCur true witCorrGood) (fun _ => .judged witGood) witAD))
      _).cls = _
    simp [dispatch, witDisp, DispIn.good, hacc, hls]
  · obtain ⟨v, hacc⟩ := ladder_first_soc_accept (defaultCfg tol) hls (witL witCur true witCorrGood)
      (fun _ => .judged witBad) witAD witBad witGood true rfl rfl t2 rfl
      (by norm_num [witBad]) (by norm_num [witL, witCur, witBad]) rfl (by norm_num [defaultCfg])
      rfl t3
    show (dispatch (defaultCfg tol) (witDisp tol 1 false false
      (ladder (defaultCfg tol) (witL witCur true witCorrGood) (fun _ => .judged witBad) witAD))
      _).cls = _
    simp [dispatch, witDisp, DispIn.good, hacc]
  · obtain ⟨hacc, -⟩ := wit_ceiling_ladder tol witCur true witCorrNF (Or.inr fun _ => rfl)
    show (dispatch (defaultCfg tol) (witDisp tol 1 false true
      (ladder (defaultCfg tol) (witL witCur true witCorrNF) (fun _ => .judged witHuge) witAD))
      (chainRun (defaultCfg tol) (chainShape (defaultCfg tol)) (witChainIn false 1)
        (witSt 0))).cls = _
    rw [witOut_inactive]
    simp [dispatch, witDisp, DispIn.good, hacc]
  · obtain ⟨hacc, hun⟩ := wit_ceiling_ladder tol witCur false witCorrGood (Or.inl rfl)
    show (dispatch (defaultCfg tol) (witDisp tol 1 true false
      (ladder (defaultCfg tol) (witL witCur false witCorrGood) (fun _ => .judged witHuge) witAD))
      (chainRun (defaultCfg tol) (chainShape (defaultCfg tol)) (witChainIn true 1)
        (witSt 0))).cls = _
    rw [witOut_active]
    simp [dispatch, witDisp, DispIn.good, hacc, hun]

/-- The almost-feasible door refuses the entry: `tol/1000 ≤ 10⁻²·tol`. Added 2026-12-17. -/
theorem witCurF_refused (tol : ℝ) (htol : 0 < tol) :
    ¬ entryPermitted (defaultCfg tol) (tol / 1000) 0 0 := by
  have h : tol / 1000 ≤ kAlmostFeas * tol := by
    rw [show kAlmostFeas = 1 / 100 by norm_num [kAlmostFeas]]; linarith
  simp only [entryPermitted, defaultCfg, ite_true, not_and, not_lt]
  intro h'
  exact absurd h h'

/-- **The failure stall outside restoration, non-degenerate** (PROCESS rule 5 for (37)'s second
disjunct; rule 6: `StepIn.wf` is satisfiable there at the shipped defaults). At the 0.2.1 defaults,
restoration inactive, an almost-feasible current point (`θ = tol/1000`, so `θ ≤ 10⁻²·tol` at the
door, one θ as `StepIn.wf` asks), the soft budget spent (`soft = kMaxSoft = 10` on entry), every
rung above the ceiling (the ladder exhausts, the first-trial SOC running with every correction's
back-solve non-finite): the chain's nested feasibility switch passes the unresolved as-is answer
(the soft budget spent, the entry refused at the door, IG:2135, 2139-2140) and the dispatch stalls
(IS:5926-5968). Every conjunct of `ls_failure_needs_refusal`'s second disjunct holds, its
`kMaxSoft < soft` included; no flag is set by hand (restoration is inactive). RULE-LEVEL
consistency witness; added and REVIEWED 2026-12-17. Exact arithmetic; θ at the door is compared in
exact reals (the code's comparison is FP, IFP-12), at a margin of a factor 10 from the guard. -/
theorem consistency_ls_failure_refused (tol : ℝ) (htol : 0 < tol) :
    ∃ z : StepIn, z.wf ∧ z.cfg = defaultCfg tol ∧ z.res.cls = .lsFailStall ∧
      (z.disp z.lad).active = false ∧ (z.disp z.lad).nestedActive = false ∧ z.L.socOn = true ∧
      z.lad.acc = none ∧ z.lad.uneval = 0 ∧
      0 < z.chainIn.θc ∧ z.chainIn.θc ≤ kAlmostFeas * z.cfg.feasTol ∧ z.st.soft = kMaxSoft ∧
      ¬ entryPermitted z.cfg z.chainIn.θc z.chainIn.entries z.chainIn.returned ∧
      kMaxSoft < z.out.st.soft := by
  have hnp := witCurF_refused tol htol
  obtain ⟨hacc, hun⟩ := wit_ceiling_ladder tol (witCurF tol) true witCorrNF (Or.inr fun _ => rfl)
  refine ⟨witStep tol (witL (witCurF tol) true witCorrNF) (fun _ => .judged witHuge) false false
      (tol / 1000) kMaxSoft,
    witStep_wf tol htol _ _ _ _ _ _ (fun _ => rfl) rfl (fun _ => ⟨rfl, rfl⟩), rfl, ?_, rfl, rfl,
    rfl, hacc, hun, ?_, ?_, rfl, hnp, ?_⟩
  · show (dispatch (defaultCfg tol) (witDisp tol (tol / 1000) false false
      (ladder (defaultCfg tol) (witL (witCurF tol) true witCorrNF) (fun _ => .judged witHuge)
        witAD))
      (chainRun (defaultCfg tol) (chainShape (defaultCfg tol)) (witChainIn false (tol / 1000))
        (witSt kMaxSoft))).cls = _
    rw [witOut_spent tol _ hnp]
    simp [dispatch, witDisp, DispIn.good, hacc, hun]
  · show (0 : ℝ) < tol / 1000
    positivity
  · show tol / 1000 ≤ kAlmostFeas * tol
    rw [show kAlmostFeas = 1 / 100 by norm_num [kAlmostFeas]]; linarith
  · show kMaxSoft < (chainRun (defaultCfg tol) (chainShape (defaultCfg tol))
      (witChainIn false (tol / 1000)) (witSt kMaxSoft)).st.soft
    rw [witOut_spent tol _ hnp]
    show kMaxSoft < kMaxSoft + 1
    omega

end IpmDriver

end GlobalizationProofs

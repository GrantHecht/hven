import GlobalizationProofs.IpmDriverModel

/-!
# IPM driver model, P1: the acceptance, epoch and IF-1 theorems

**Status: PROVED; REVIEWED 2026-12-17.** The §4 items of `notes/ipm-driver-p1-statements.md` (pin
`f6d11276a`) that live on the acceptance sub-machines of `IpmDriverModel`: items (1)–(12) and the
witness (39), seventeen theorems, each with its §4 signature verbatim. The ladder, cap, chain and
dispatch items are not here. File abbreviations (IS, IG, SA, FA, FU, IRS) are in
`contracts/README.md` (IPM section); every anchor is at `f6d11276a` (re-anchored 2026-12-17 from `d1b883faf`; `contracts/README.md`, IPM section, records the re-anchor). Kind (A) where a theorem
reads a transcribed code expression (`accTest`, the epoch operations), kind (B) otherwise:
theorems about the transcription, not claims that a solver run does anything.

**What is proved.**
* (1)–(5), (7), (8): the acceptance sub-machines: `nres_le_max`, `clear_only_on_filter_accept`,
  `retract_restores_saved`, `funnel_no_clears`, `lazy_wipe_after_testless_episode`,
  `enter_logic_error_iff`, `resume_logic_error_iff`.
* (6) `funnel_inf_stash_persists` (the amended two-conjunct form), with the two witnesses
  `funnel_inf_stash_persists_init_witness` and `funnel_inf_stash_persists_keep_witness`.
* (9) `enters_le_budget`, `enters_le_iters`, `enters_P0_form_fails` (a counter-family: for every
  `N`, a gated nested trace with `Mr = 1` and at least `N` entries).
* IF-1, (10)–(12): `if1_clears_le` by the credit invariant of §4.1 (`FInv`, `credit`,
  `finv_step`); `if1_sharpened`, `if1_sharpened_prox`, `enter_fresh_budget`,
  `if1_implies_budget_form`.
* (39) `phantom_register_breaks_membership`, at the §6 data.

**Relation to merged modules (§5).** IF-1 is proved directly on the transcribed operations:
`IpmFilterBudget.budgeted_clears_bound`'s `hepoch`/`hcap` are not hypotheses anywhere here, and
its V2 reading of the per-book cap is `nres_le_max`. `lazy_wipe_after_testless_episode` restates
IpmWipe's W2 reading at the pin; `phantom_register_breaks_membership` is IpmConformed's IU-3
exposure (c) at the acceptance-test level. No merged theorem is needed as a lemma.

**Named hypotheses.** `PhaseFresh` (a phase starts from `reset_phase()` outside the feasibility
phase); the trace hypotheses `GatedEntersC` and `PerIter`, which stand for code facts that P2
discharges by composing iterations. The theorems that take one of the two trace hypotheses are
**conditional schemas** on it (PROCESS rule 3) and are titled so. No hypothesis bounds the number
of entries: the bounds of §1B read the iteration count through `PerIter` only.

**Amendment (2026-12-17).** `PerIter`'s clause `nMu s ≤ 1` (BG-10) is dropped from its
definition in `IpmDriverModel`: no theorem reads it. Every §4 signature is otherwise unchanged and
carries no added side condition.

**Additions.** Helpers: the counting lemmas `nEnter_append`, `nRetract_append`, `nRet_append`,
`nEnter_single`, `nRetract_single`, `nRet_single`, `clearWeight_sum`, `gatedEntersC_snoc`,
`retracts_le_iters`; the trace inductions `accRun_credit`, `accRun_inv`; the structure of the
acceptance test `accTest_cases`, `lazyInit_filter`, `lazyInit_funnel`, `wconv_ne_top`,
`filterRegister_nres`, `accTest_filter`, `accTest_funnel`, `accStep_funnel`; the credit
invariant `FInv`, `credit`, `clearWeight`, `finv_step`, `phaseFresh_finv`; `phaseFresh_funnel`;
the witness data `witCore0`, `witCoreF`, `witMeas`, `witTest` and `funnel_witness_setup`.

**Tolerance gaps (PROCESS rule 7).** Exact arithmetic over ℝ, `WithTop ℝ` for the funnel width's
`+∞` (IFP-7). The code's acceptance comparisons carry the round-off relaxation
`lhs − rhs ≤ 10ε|base|` (WB06 §3.10), which the model does not (IFP-12). The proofs of (1)–(12)
use only the branch structure of the test, never which branch a comparison selects, so a test with
relaxed comparisons would satisfy them unchanged (an argument, not a Lean theorem);
`phantom_register_breaks_membership`'s data are exact, with margins (`1/2` against `9/10`) far
from round-off. Papers: WB06 = Wächter and
Biegler 2006; KLV 2026 = Kiessling, Leyffer and Vanaret 2026 (cited by equation number).
-/

namespace GlobalizationProofs

namespace IpmDriver

open scoped Classical

/-! ## Counting -/

/-- Counting over an append. -/

theorem nEnter_append (a b : List AccEv) : nEnter (a ++ b) = nEnter a + nEnter b := by
  simp [nEnter, List.filter_append]

/-- Counting over an append. -/
theorem nRetract_append (a b : List AccEv) : nRetract (a ++ b) = nRetract a + nRetract b := by
  simp [nRetract, List.filter_append]

/-- Counting over an append. -/
theorem nRet_append (a b : List AccEv) : nRet (a ++ b) = nRet a + nRet b := by
  simp [nRet, List.filter_append]

/-- Counting a single event. -/
theorem nEnter_single (e : AccEv) : nEnter [e] = if e.isEnter then 1 else 0 := by
  cases h : e.isEnter <;> simp [nEnter, h]

/-- Counting a single event. -/
theorem nRetract_single (e : AccEv) : nRetract [e] = if e.isRetract then 1 else 0 := by
  cases h : e.isRetract <;> simp [nRetract, h]

/-- Counting a single event. -/
theorem nRet_single (e : AccEv) : nRet [e] = if e.isRet then 1 else 0 := by
  cases h : e.isRet <;> simp [nRet, h]

/-! ## Traces -/

/-- A potential argument over a trace: if every event keeps `P` and pays its clears out of the
potential `Φ` plus the event's weight `w`, the whole trace does. -/
theorem accRun_credit (P : AccS → Prop) (Φ : AccS → ℕ) (w : AccEv → ℕ)
    (hstep : ∀ A e B k, P A → accStep A e = some (B, k) → P B ∧ k + Φ B ≤ Φ A + w e) :
    ∀ (es : List AccEv) (A0 A : AccS) (n : ℕ), P A0 → accRun A0 es = some (A, n) →
      P A ∧ n + Φ A ≤ Φ A0 + (es.map w).sum := by
  intro es
  induction es with
  | nil =>
    intro A0 A n h0 hr
    simp only [accRun, Option.some.injEq, Prod.mk.injEq] at hr
    obtain ⟨rfl, rfl⟩ := hr
    simpa using h0
  | cons e es ih =>
    intro A0 A n h0 hr
    simp only [accRun] at hr
    cases hs : accStep A0 e with
    | none => simp [hs] at hr
    | some p =>
      obtain ⟨B, k⟩ := p
      rw [hs] at hr
      simp only [Option.map_eq_some_iff] at hr
      obtain ⟨⟨A', n'⟩, hr', heq⟩ := hr
      simp only [Prod.mk.injEq] at heq
      obtain ⟨rfl, rfl⟩ := heq
      obtain ⟨hB, hk⟩ := hstep A0 e B k h0 hs
      obtain ⟨hA, hn⟩ := ih B A' n' hB hr'
      refine ⟨hA, ?_⟩
      simp only [List.map_cons, List.sum_cons]
      omega

/-! ## The acceptance test, structurally -/

/-- The acceptance test's outcomes, structurally: a rejection (no clear) leaves the lazily
initialized state or its `noteRej`; an accept is a `registerArm` of the saved state. -/
theorem accTest_cases (A : AccS) (t : TestIn) :
    ((accTest A t).2.2 = false ∧ (accTest A t).1.isAcc = false ∧
      ((accTest A t).2.1 = lazyInit (A.withCore { A.core with armed := false }) t.cur.θ ∨
       ∃ cause spec, (accTest A t).2.1 =
         noteRej (lazyInit (A.withCore { A.core with armed := false }) t.cur.θ) cause spec)) ∨
    ((accTest A t).1.isAcc = true ∧ ∃ h aug, (accTest A t).2 =
      registerArm (save (lazyInit (A.withCore { A.core with armed := false }) t.cur.θ)) t h aug) := by
  unfold accTest
  dsimp only
  split_ifs <;>
    first
    | exact Or.inl ⟨rfl, rfl, Or.inl rfl⟩
    | exact Or.inl ⟨rfl, rfl, Or.inr ⟨_, _, rfl⟩⟩
    | exact Or.inr ⟨rfl, _, _, rfl⟩

/-- The filter's lazy init keeps the clear count, the stash, the saved book and the episode
flags, and sets `θinit`. -/
theorem lazyInit_filter (c : Core) (l s r : FBook) (θ0 : ℝ) :
    ∃ c' l', lazyInit (.filter c l s r) θ0 = .filter c' l' s r ∧ l'.nres = l.nres ∧
      c'.θinit = true ∧ c'.armed = c.armed ∧ c'.inFeas = c.inFeas ∧ c'.θs = c.θs := by
  unfold lazyInit
  by_cases h1 : c.init <;> by_cases h2 : c.θinit <;> simp [AccS.core, AccS.withCore, h1, h2]

/-- The funnel's lazy init sets `init`, keeps the stash, the saved width and the episode flags,
keeps the width once initialized, and leaves a finite width when it re-derives it. -/
theorem lazyInit_funnel (c : Core) (τ ts tr : WithTop ℝ) (θ0 : ℝ) :
    ∃ c' τ', lazyInit (.funnel c τ ts tr) θ0 = .funnel c' τ' ts tr ∧ c'.init = true ∧
      c'.armed = c.armed ∧ c'.inFeas = c.inFeas ∧ c'.θs = c.θs ∧
      (c.init = true → τ' = τ) ∧ (c.init = false → c.keep = false → τ' ≠ ⊤) := by
  unfold lazyInit
  by_cases h1 : c.init <;> by_cases h2 : c.θinit <;> simp [AccS.core, AccS.withCore, h1, h2] <;>
    intro hk <;> simp [hk, max_eq_top] <;> rw [← WithTop.coe_mul] <;> exact WithTop.coe_ne_top

/-- The width update of a finite width is finite. -/
theorem wconv_ne_top (κ : ℝ) (a : WithTop ℝ) (b : ℝ) (h : a ≠ ⊤) : wconv κ a b ≠ ⊤ := by
  cases a with
  | top => exact absurd rfl h
  | coe a => exact WithTop.coe_ne_top

/-- The register's clear moves the count by one and only below the cap. -/
theorem filterRegister_nres (b : FBook) (cur : Meas) (h : Bool) :
    (filterRegister b cur h).1.nres = b.nres + (if (filterRegister b cur h).2 then 1 else 0) ∧
      ((filterRegister b cur h).2 = true → b.nres < kMaxResets) := by
  unfold filterRegister
  split_ifs <;> simp_all

/-- One test on a filter state: the stash is kept, `θinit` is set, the live count moves by the
clear, and an armed result saved the incoming live book. -/
theorem accTest_filter (c : Core) (l s r : FBook) (t : TestIn) :
    ∃ c' l' r', (accTest (.filter c l s r) t).2.1 = .filter c' l' s r' ∧ c'.θinit = true ∧
      c'.inFeas = c.inFeas ∧ c'.θs = c.θs ∧
      l'.nres = l.nres + (if (accTest (.filter c l s r) t).2.2 then 1 else 0) ∧
      ((accTest (.filter c l s r) t).2.2 = true → l.nres < kMaxResets) ∧
      (c'.armed = true → r'.nres = l.nres) := by
  obtain ⟨c1, l1, hL, hn, hθ, ha, hf, hs⟩ := lazyInit_filter { c with armed := false } l s r t.cur.θ
  have hA0 : (AccS.filter c l s r).withCore { (AccS.filter c l s r).core with armed := false } =
      .filter { c with armed := false } l s r := rfl
  rcases accTest_cases (.filter c l s r) t with ⟨hk, -, hres⟩ | ⟨-, h, aug, hres⟩
  · rw [hA0, hL] at hres
    rcases hres with hres | ⟨cause, spec, hres⟩
    · exact ⟨c1, l1, r, hres, hθ, hf, hs, by simp [hk, hn], by simp [hk], by simp [ha]⟩
    · cases cause <;> simp only [noteRej] at hres <;>
        exact ⟨c1, _, r, hres, hθ, hf, hs, by simp [hk, hn], by simp [hk], by simp [ha]⟩
  · rw [hA0, hL] at hres
    obtain ⟨hreg1, hreg2⟩ := filterRegister_nres l1 t.cur aug
    have h1 : (accTest (.filter c l s r) t).2.1 =
        .filter { c1 with armed := true, prep := false } (filterRegister l1 t.cur aug).1 s l1 := by
      rw [hres]; rfl
    have h2 : (accTest (.filter c l s r) t).2.2 = (filterRegister l1 t.cur aug).2 := by
      rw [hres]; rfl
    refine ⟨_, _, _, h1, hθ, hf, hs, ?_, ?_, ?_⟩
    · rw [h2, hreg1, hn]
    · rw [h2, ← hn]; exact hreg2
    · intro _; exact hn

/-- One test on a funnel state: no clear, the stash is kept, `init` is set, and a test that ran
the lazy init without the keep flag leaves a finite width. -/
theorem accTest_funnel (c : Core) (τ ts tr : WithTop ℝ) (t : TestIn) :
    (accTest (.funnel c τ ts tr) t).2.2 = false ∧
    ∃ c' τ' tr', (accTest (.funnel c τ ts tr) t).2.1 = .funnel c' τ' ts tr' ∧ c'.init = true ∧
      c'.inFeas = c.inFeas ∧ c'.θs = c.θs ∧ (c.init = false → c.keep = false → τ' ≠ ⊤) := by
  obtain ⟨c1, τ1, hL, hi, ha, hf, hs, -, hτ⟩ :=
    lazyInit_funnel { c with armed := false } τ ts tr t.cur.θ
  have hA0 : (AccS.funnel c τ ts tr).withCore { (AccS.funnel c τ ts tr).core with armed := false } =
      .funnel { c with armed := false } τ ts tr := rfl
  rcases accTest_cases (.funnel c τ ts tr) t with ⟨hk, -, hres⟩ | ⟨-, h, aug, hres⟩
  · rw [hA0, hL] at hres
    refine ⟨hk, ?_⟩
    rcases hres with hres | ⟨cause, spec, hres⟩
    · exact ⟨c1, τ1, tr, hres, hi, hf, hs, hτ⟩
    · cases cause <;> simp only [noteRej] at hres <;> exact ⟨c1, τ1, tr, hres, hi, hf, hs, hτ⟩
  · rw [hA0, hL] at hres
    have h2 : (accTest (.funnel c τ ts tr) t).2.2 = false := by rw [hres]; rfl
    refine ⟨h2, { c1 with armed := true }, (if h then wconv kKappa τ1 t.trial.θ else τ1), τ1,
      by rw [hres]; rfl, hi, hf, hs, ?_⟩
    intro h1 h3
    have := hτ h1 h3
    split_ifs
    · exact wconv_ne_top _ _ _ this
    · exact this

/-! ## One event on a funnel state -/

/-- One event on a funnel state: no clear, a funnel state again, and outside an entry the
stash is kept whenever the result is inside a feasibility episode. -/
theorem accStep_funnel (c : Core) (τ ts tr : WithTop ℝ) (e : AccEv) (B : AccS) (k : ℕ)
    (h : accStep (.funnel c τ ts tr) e = some (B, k)) :
    k = 0 ∧ ∃ c' τ' ts' tr', B = .funnel c' τ' ts' tr' ∧
      (e.isEnter = false → c'.inFeas = true → c.inFeas = true ∧ ts' = ts) := by
  cases e with
  | test t =>
    obtain ⟨hk, c', τ', tr', hB, -, hf, -, -⟩ := accTest_funnel c τ ts tr t
    simp only [accStep, hk, Option.some.injEq, Prod.mk.injEq] at h
    obtain ⟨rfl, rfl⟩ := h
    exact ⟨by simp, c', τ', ts, tr', hB, fun _ h1 => ⟨hf ▸ h1, rfl⟩⟩
  | muReset =>
    simp only [accStep, resetOp, resetCore, AccS.core, Option.some.injEq, Prod.mk.injEq] at h
    obtain ⟨rfl, rfl⟩ := h
    refine ⟨rfl, ?_⟩
    split_ifs <;> exact ⟨_, _, _, _, rfl, fun _ h2 => ⟨h2, by simp_all⟩⟩
  | enter e =>
    by_cases h1 : c.inFeas = true <;> simp [accStep, enterOp, AccS.core, h1] at h
    obtain ⟨rfl, rfl⟩ := h
    refine ⟨rfl, ?_⟩
    simp only [resetCore]
    split_ifs <;> exact ⟨_, _, _, _, rfl, fun h2 => by simp [AccEv.isEnter] at h2⟩
  | resume x ret =>
    by_cases h1 : c.inFeas = true <;> simp [accStep, resumeOp, AccS.core, h1] at h
    obtain ⟨rfl, rfl⟩ := h
    exact ⟨rfl, _, _, _, _, rfl, fun _ h2 => by simp at h2⟩
  | retract =>
    simp only [accStep, Option.some.injEq, Prod.mk.injEq] at h
    obtain ⟨rfl, rfl⟩ := h
    refine ⟨rfl, ?_⟩
    by_cases ha : c.armed = true <;> simp [retractOp, AccS.core, ha]
  | prep x =>
    simp only [accStep, prepOp, Option.some.injEq, Prod.mk.injEq] at h
    obtain ⟨rfl, rfl⟩ := h
    exact ⟨rfl, _, _, _, _, rfl, fun _ h2 => ⟨h2, rfl⟩⟩
  | unchecked =>
    simp only [accStep, uncheckedOp, AccS.core, AccS.withCore, Option.some.injEq,
      Prod.mk.injEq] at h
    obtain ⟨rfl, rfl⟩ := h
    exact ⟨rfl, _, _, _, _, rfl, fun _ h2 => ⟨h2, rfl⟩⟩

/-! ## IF-1: the credit invariant (§4.1) -/

/-- The side invariant of the IF-1 credit argument (§4.1), on a filter state: every clear counter
is at most `kMaxResets`; while armed, the saved book is within one clear of the live one and the θ
bounds are set; `θinit = false` forces a zero live count, and, inside a feasibility episode, a
stashed `θinit = false` forces a zero stashed count. The funnel carries none. -/
def FInv : AccS → Prop
  | .filter c l s r => l.nres ≤ kMaxResets ∧ s.nres ≤ kMaxResets ∧
      (c.armed = true → r.nres ≤ kMaxResets ∧ l.nres ≤ r.nres + 1 ∧ c.θinit = true) ∧
      (c.θinit = false → l.nres = 0) ∧
      (c.inFeas = true → c.θs.1 = false → s.nres = 0)
  | .funnel _ _ _ _ => True

/-- The clears still available: the live book's, plus the stashed book's inside an episode. -/
def credit : AccS → ℕ
  | .filter c l s _ => (kMaxResets - l.nres) + (if c.inFeas then kMaxResets - s.nres else 0)
  | .funnel _ _ _ _ => 0

/-- What an event may add to the credit: a fresh budget per entry, one clear per retraction. -/
def clearWeight (e : AccEv) : ℕ :=
  5 * (if e.isEnter then 1 else 0) + (if e.isRetract then 1 else 0)

/-- One event keeps `FInv` and pays its clears out of `credit` plus `clearWeight`. -/
theorem finv_step (A : AccS) (e : AccEv) (B : AccS) (k : ℕ) (hA : FInv A)
    (h : accStep A e = some (B, k)) : FInv B ∧ k + credit B ≤ credit A + clearWeight e := by
  cases A with
  | funnel c τ ts tr =>
    obtain ⟨rfl, c', τ', ts', tr', rfl, -⟩ := accStep_funnel c τ ts tr e B k h
    simp [FInv, credit]
  | filter c l s r =>
    obtain ⟨h1, h2, h3, h4, h5⟩ := hA
    simp only [kMaxResets] at h1 h2 h3
    cases e with
    | test t =>
      obtain ⟨c', l', r', hB, hθ, hf, hs, hn, hlt, hr⟩ := accTest_filter c l s r t
      simp only [accStep, Option.some.injEq, Prod.mk.injEq] at h
      obtain ⟨rfl, rfl⟩ := h
      rw [hB]
      simp only [kMaxResets] at hlt
      have hl5 : l'.nres ≤ 5 := by
        rw [hn]; split_ifs with hk
        · have := hlt hk; omega
        · omega
      simp only [FInv, kMaxResets]
      refine ⟨⟨hl5, h2, fun ha => ?_, fun h0 => by simp [hθ] at h0, fun hi hs1 => ?_⟩, ?_⟩
      · rw [hr ha]; exact ⟨h1, by rw [hn]; split_ifs <;> omega, hθ⟩
      · rw [hf] at hi; rw [hs] at hs1; exact h5 hi hs1
      · simp only [credit, clearWeight, AccEv.isEnter, AccEv.isRetract, hf, kMaxResets]
        rw [hn]; split_ifs with hk <;> (try have := hlt hk) <;> omega
    | muReset =>
      simp only [accStep, resetOp, resetCore, AccS.core, Option.some.injEq, Prod.mk.injEq] at h
      obtain ⟨rfl, rfl⟩ := h
      by_cases hθ : c.θinit = true <;> by_cases hfe : c.inFeas = true <;>
        simp_all [FInv, credit, clearWeight, FBook.empty, AccEv.isEnter, AccEv.isRetract,
          kMaxResets]
    | enter e =>
      by_cases hfe : c.inFeas = true <;> simp [accStep, enterOp, AccS.core, hfe] at h
      obtain ⟨rfl, rfl⟩ := h
      by_cases hp : c.prep = true <;> by_cases hθ : c.θinit = true <;>
        simp_all [FInv, credit, clearWeight, resetCore, AccS.core, AccEv.isEnter,
          AccEv.isRetract, kMaxResets] <;> omega
    | resume x ret =>
      by_cases hfe : c.inFeas = true <;> simp [accStep, resumeOp, AccS.core, hfe] at h
      obtain ⟨rfl, rfl⟩ := h
      by_cases hnr : c.nr = true <;> by_cases hθ : c.θs.1 = true <;>
        simp_all [FInv, credit, clearWeight, AccEv.isEnter, AccEv.isRetract, kMaxResets]
    | retract =>
      simp only [accStep, Option.some.injEq, Prod.mk.injEq] at h
      obtain ⟨rfl, rfl⟩ := h
      by_cases ha : c.armed = true
      · simp_all [retractOp, FInv, credit, clearWeight, AccS.core, AccEv.isEnter,
          AccEv.isRetract, kMaxResets]
        omega
      · simp_all [retractOp, FInv, credit, clearWeight, AccS.core, AccEv.isEnter,
          AccEv.isRetract, kMaxResets]
    | prep x =>
      simp only [accStep, Option.some.injEq, Prod.mk.injEq] at h
      obtain ⟨rfl, rfl⟩ := h
      by_cases hp : c.prep = true <;>
        simp_all [prepOp, FInv, credit, clearWeight, AccEv.isEnter, AccEv.isRetract, kMaxResets]
    | unchecked =>
      simp only [accStep, Option.some.injEq, Prod.mk.injEq] at h
      obtain ⟨rfl, rfl⟩ := h
      simp_all [uncheckedOp, FInv, credit, clearWeight, AccS.core, AccS.withCore, AccEv.isEnter,
        AccEv.isRetract, kMaxResets]

/-- A phase start satisfies `FInv` with at most one budget of credit. -/
theorem phaseFresh_finv (A0 : AccS) (h0 : PhaseFresh A0) : FInv A0 ∧ credit A0 ≤ 5 := by
  obtain ⟨B, hB, rfl⟩ := h0
  cases B <;> simp_all [resetPhaseOp, resetCore, AccS.withCore, AccS.core, FInv, credit,
    FBook.empty, kMaxResets]

/-- The weights of a trace sum to `5·E_f + R`. -/
theorem clearWeight_sum (es : List AccEv) :
    (es.map clearWeight).sum = 5 * nEnter es + nRetract es := by
  induction es with
  | nil => simp [nEnter, nRetract]
  | cons e es ih =>
    have h1 := nEnter_append [e] es
    have h2 := nRetract_append [e] es
    simp only [List.singleton_append] at h1 h2
    rw [List.map_cons, List.sum_cons, ih, h1, h2, nEnter_single, nRetract_single, clearWeight]
    split_ifs <;> omega

/-- An invariant over a trace whose events all satisfy `Q`. -/
theorem accRun_inv (Q : AccEv → Prop) (P : AccS → Prop)
    (hstep : ∀ A e B k, Q e → P A → accStep A e = some (B, k) → P B) :
    ∀ (es : List AccEv) (A0 A : AccS) (n : ℕ), (∀ e ∈ es, Q e) → P A0 →
      accRun A0 es = some (A, n) → P A := by
  intro es
  induction es with
  | nil =>
    intro A0 A n _ h0 hr
    simp only [accRun, Option.some.injEq, Prod.mk.injEq] at hr
    exact hr.1 ▸ h0
  | cons e es ih =>
    intro A0 A n hq h0 hr
    simp only [accRun] at hr
    cases hs : accStep A0 e with
    | none => simp [hs] at hr
    | some p =>
      obtain ⟨B, k⟩ := p
      rw [hs] at hr
      simp only [Option.map_eq_some_iff] at hr
      obtain ⟨⟨A', n'⟩, hr', heq⟩ := hr
      simp only [Prod.mk.injEq] at heq
      obtain ⟨rfl, rfl⟩ := heq
      exact ih B A' n' (fun e' he' => hq e' (List.mem_cons_of_mem e he'))
        (hstep A0 e B k (hq e List.mem_cons_self) h0 hs) hr'

/-! ## The acceptance sub-machines (§4 (1)–(8)) -/

/-- **(1)** Every clear counter stays at most `kMaxResets = 5` on every acceptance trace of a phase:
the live book's and the stashed book's (IG:2703-2710; the copies at IG:2824-2827, 2875-2878). Exact
arithmetic; the round-off relaxation of the acceptance comparisons is not modelled (IFP-12) and
does not touch a counter. -/
theorem nres_le_max (A0 : AccS) (h0 : PhaseFresh A0) (es : List AccEv) (A : AccS) (n : ℕ)
    (hr : accRun A0 es = some (A, n)) :
    ∀ c l s r, A = .filter c l s r → l.nres ≤ kMaxResets ∧ s.nres ≤ kMaxResets := by
  obtain ⟨hI, -⟩ := phaseFresh_finv A0 h0
  have hA := (accRun_credit FInv credit clearWeight finv_step es A0 A n hI hr).1
  rintro c l s r rfl
  exact ⟨hA.1, hA.2.1⟩

/-- **(2)** The heuristic clear happens only in `register_accepted_step` (IG:2706-2710): a test
that clears accepted the trial, and the state is a filter. Exact arithmetic; the round-off
relaxation (IFP-12) changes verdicts, and this reads only where the clear sits. -/
theorem clear_only_on_filter_accept (A : AccS) (t : TestIn) (h : (accTest A t).2.2 = true) :
    (accTest A t).1.isAcc = true ∧ ∃ c l s r, (accTest A t).2.1 = .filter c l s r := by
  rcases accTest_cases A t with ⟨hk, -, -⟩ | ⟨hacc, hh, aug, hres⟩
  · rw [hk] at h; exact absurd h (by simp)
  · refine ⟨hacc, ?_⟩
    generalize lazyInit (A.withCore { A.core with armed := false }) t.cur.θ = A1 at hres
    cases A1 with
    | filter c l s r => rw [hres]; exact ⟨_, _, _, _, rfl⟩
    | funnel c τ ts tr => rw [hres] at h; exact absurd h (by simp [save, registerArm])

/-- **(3)** A retraction of an armed filter puts the saved book back as the live one and disarms
(IG:2204-2209, 2737-2749); `prep` sits in `Core` and is not restored, as in the code. No
arithmetic tolerance enters (state copies only). -/
theorem retract_restores_saved (A : AccS) (ha : A.core.armed = true) (c : Core) (l s r : FBook)
    (hA : A = .filter c l s r) : retractOp A = .filter { c with armed := false } r s r := by
  subst hA
  simp only [AccS.core] at ha
  simp [retractOp, AccS.core, ha]

/-- **(4)** The funnel has no heuristic clear: on every trace from a funnel state the clear count
is zero. No arithmetic tolerance enters (the clear count is structural). -/
theorem funnel_no_clears (A0 : AccS) (τ τs τr : WithTop ℝ) (c : Core)
    (h0 : A0 = .funnel c τ τs τr) (es : List AccEv) (A : AccS) (n : ℕ)
    (hr : accRun A0 es = some (A, n)) : n = 0 := by
  have key := accRun_credit (fun X => ∃ c τ ts tr, X = .funnel c τ ts tr) (fun _ => 0)
    (fun _ => 0) (by
      rintro X e B k ⟨c, τ, ts, tr, rfl⟩ h
      obtain ⟨rfl, c', τ', ts', tr', rfl, -⟩ := accStep_funnel c τ ts tr e B k h
      exact ⟨⟨_, _, _, _, rfl⟩, le_refl _⟩) es A0 A n ⟨c, τ, τs, τr, h0⟩ hr
  simpa using key.2

/-- **(5)** F-2 at `f6d11276a`: a resume that finds `init = false` is followed, at the next test,
by the lazy initialization. The filter's LIST, success counter and attribution flag are emptied
but its clear budget is KEPT (IG:2571-2576: `θinit` was set just before, IG:2283-2288,
SA:213-215); the funnel's re-based width is replaced by `max(100, 1.25·θ₀)` (IG:2376-2378) unless
a μ-event of the episode left the keep flag set (IG:2371-2374). Relation to IpmWipe W2: F-2 wipes
the filter's list, not its budget, and the funnel's width unless kept. Exact arithmetic (IFP-12). -/
theorem lazy_wipe_after_testless_episode (A B : AccS) (x : Meas) (θ0 : ℝ)
    (hr : resumeOp A x = some B) (hinit : A.core.init = false) :
    (lazyInit B θ0).core.init = true ∧
    (∀ c l s r, B = .filter c l s r → ∀ c' l' s' r', lazyInit B θ0 = .filter c' l' s' r' →
      l'.F = [] ∧ l'.succ = 0 ∧ l'.lastF = false ∧ l'.nres = l.nres) ∧
    (∀ c τ ts tr, B = .funnel c τ ts tr → ∀ c' τ' ts' tr', lazyInit B θ0 = .funnel c' τ' ts' tr' →
      τ' = if c.keep then τ else ((max kTauBarPub (kKappaBarPub * θ0) : ℝ) : WithTop ℝ)) := by
  cases A with
  | filter cA lA sA rA =>
    by_cases hf : cA.inFeas = true <;> simp [resumeOp, AccS.core, hf] at hr
    subst hr
    simp only [AccS.core] at hinit
    refine ⟨?_, ?_, ?_⟩
    · simp [lazyInit, AccS.core, hinit]
    · rintro c l s r h c' l' s' r' h'
      simp only [AccS.filter.injEq] at h
      obtain ⟨rfl, rfl, rfl, rfl⟩ := h
      simp only [lazyInit, AccS.core, hinit] at h'
      simp at h'
      obtain ⟨-, rfl, -, -⟩ := h'
      simp
    · rintro c τ ts tr h
      exact absurd h (by simp)
  | funnel cA τA tsA trA =>
    by_cases hf : cA.inFeas = true <;> simp [resumeOp, AccS.core, hf] at hr
    subst hr
    simp only [AccS.core] at hinit
    refine ⟨?_, ?_, ?_⟩
    · simp [lazyInit, AccS.core, hinit]
    · rintro c l s r h
      exact absurd h (by simp)
    · rintro c τ ts tr h c' τ' ts' tr' h'
      simp only [AccS.funnel.injEq] at h
      obtain ⟨rfl, rfl, rfl, rfl⟩ := h
      simp only [lazyInit, AccS.core, hinit] at h'
      simp at h'
      obtain ⟨-, rfl, -, -⟩ := h'
      simp

/-- A funnel phase start has width and stash `⊤` and is outside the feasibility phase. -/
theorem phaseFresh_funnel (c : Core) (τ τs τr : WithTop ℝ) (h0 : PhaseFresh (.funnel c τ τs τr)) :
    τ = ⊤ ∧ τs = ⊤ ∧ c.inFeas = false := by
  obtain ⟨B, hB, hA⟩ := h0
  cases B with
  | filter c0 l s r => simp [resetPhaseOp, resetCore, AccS.withCore] at hA
  | funnel c0 τ0 ts0 tr0 =>
    simp only [AccS.core] at hB
    simp [resetPhaseOp, resetCore, AccS.withCore, AccS.core, hB] at hA
    obtain ⟨rfl, rfl, rfl, -⟩ := hA
    simp

/-- **(6)** F-3 at `f6d11276a`. The μ-event route is closed: a μ-event keeps a finite width
(IG:2391-2394). The route left: an entry before the phase's first test stashes `⊤` (the phase
reset set it, IG:2398), the episode keeps the stash, and the exit re-base keeps `⊤`
(IG:2535-2536). The `⊤` is read after the exit when the episode left `init` set (it made a test)
or `keep` set (a μ-event inside the episode kept a finite width). This is the open funnel point
registered for the follow-up funnel release (v0.2.4), not a defect of the default search (the
default acceptance mode is the filter). Both routes of the second conjunct are reached:
`funnel_inf_stash_persists_init_witness` (one test inside the episode, `init = true`) and
`funnel_inf_stash_persists_keep_witness` (a test, then a μ-event, `init = false`,
`keep = true`). Exact arithmetic; `⊤` is the IEEE `+inf` of the code (IFP-7). -/
theorem funnel_inf_stash_persists (A0 : AccS) (h0 : PhaseFresh A0) (c : Core) (τ τs τr : WithTop ℝ)
    (hA : A0 = .funnel c τ τs τr) (e x : Meas) (B : AccS) (hB : enterOp A0 e = some B)
    (es : List AccEv) (hes : nEnter es = 0) (B' : AccS) (k : ℕ) (hrun : accRun B es = some (B', k))
    (C : AccS) (hC : resumeOp B' x = some C) :
    (∃ c' τr', C = .funnel c' ⊤ ⊤ τr') ∧
    ((B'.core.init = true ∨ B'.core.keep = true) →
      ∀ θ0, ∃ c'' τr'', lazyInit C θ0 = .funnel c'' ⊤ ⊤ τr'') := by
  subst hA
  obtain ⟨rfl, rfl, hcf⟩ := phaseFresh_funnel c τ τs τr h0
  simp [enterOp, AccS.core, hcf] at hB
  subst hB
  have hq : ∀ e ∈ es, e.isEnter = false := by
    simpa [nEnter, List.filter_eq_nil_iff] using hes
  have hP := accRun_inv (fun e => e.isEnter = false)
    (fun X => ∃ cX τX tsX trX, X = .funnel cX τX tsX trX ∧ (cX.inFeas = true → tsX = ⊤))
    (by
      rintro X e Y k he ⟨cX, τX, tsX, trX, rfl, hX⟩ h
      obtain ⟨-, c', τ', ts', tr', rfl, h'⟩ := accStep_funnel cX τX tsX trX e Y k h
      refine ⟨c', τ', ts', tr', rfl, fun hi => ?_⟩
      obtain ⟨h1, h2⟩ := h' he hi
      rw [h2, hX h1])
    es _ B' k hq (by simp [resetCore, AccS.core]) hrun
  obtain ⟨c', τ', ts', tr', rfl, hts⟩ := hP
  by_cases hi : c'.inFeas = true
  · have := hts hi
    subst this
    simp [resumeOp, AccS.core, hi] at hC
    subst hC
    refine ⟨⟨_, _, rfl⟩, ?_⟩
    intro hik θ0
    simp only [AccS.core] at hik
    rcases hik with h1 | h1
    · simp [lazyInit, AccS.core, AccS.withCore, h1, wconv]
    · by_cases h2 : c'.init = true
      · simp [lazyInit, AccS.core, AccS.withCore, h2, wconv]
      · simp [lazyInit, AccS.core, h1, h2, wconv]
  · simp [resumeOp, AccS.core, hi] at hC

/-- **(7)** `notify_switch_to_feasibility` throws (`logic_error`) exactly inside a feasibility
episode (IG:2493-2497, 2803-2807). No arithmetic tolerance enters (a flag). -/
theorem enter_logic_error_iff (A : AccS) (e : Meas) : enterOp A e = none ↔ A.core.inFeas = true := by
  cases A <;> rename_i c _ _ _ <;> by_cases h : c.inFeas = true <;> simp [enterOp, AccS.core, h]

/-- **(8)** `notify_switch_to_optimality` throws (`logic_error`) exactly outside a feasibility
episode (IG:2521-2525, 2851-2855). No arithmetic tolerance enters (a flag). -/
theorem resume_logic_error_iff (A : AccS) (x : Meas) :
    resumeOp A x = none ↔ A.core.inFeas = false := by
  cases A <;> rename_i c _ _ _ <;> by_cases h : c.inFeas = true <;> simp [resumeOp, AccS.core, h]

/-! ## Entries (§4 (9)) -/

/-- `GatedEntersC` on a trace extended by one event. -/
theorem gatedEntersC_snoc (nested : Bool) (Mr : ℕ) (es : List AccEv) (a : AccEv) :
    GatedEntersC nested Mr (es ++ [a]) ↔ GatedEntersC nested Mr es ∧
      (a.isEnter = true → (if nested then nEnter es - nRet es else nEnter es) < Mr) := by
  unfold GatedEntersC
  constructor
  · intro h
    refine ⟨fun k hk he => ?_, fun he => ?_⟩
    · have h1 : k < (es ++ [a]).length := by simp; omega
      have := h k h1 (by simpa [List.getElem_append_left hk] using he)
      simpa [List.take_append_of_le_length hk.le] using this
    · have := h es.length (by simp) (by simpa using he)
      simpa using this
  · rintro ⟨h1, h2⟩ k hk he
    simp only [List.length_append, List.length_singleton] at hk
    rcases Nat.lt_succ_iff_lt_or_eq.mp hk with hk' | rfl
    · have := h1 k hk' (by simpa [List.getElem_append_left hk'] using he)
      simpa [List.take_append_of_le_length hk'.le] using this
    · have := h2 (by simpa using he)
      simpa using this

/-- **(9a) Conditional schema** (on `GatedEntersC`, a named hypothesis: the code facts behind it
are the permitting checks at the dispatch's doors, DP-1, DP-3, DP-4, and the stall door, P2). The
counted bound (IRS:119-123; IS:2041): on a gated trace, the entries that did not
return are at most `Mr` for the nested strategy, and all entries are at most `Mr` for the proximal
switch. The P0 form `nEnter es ≤ Mr` is false for the nested strategy (`enters_P0_form_fails`).
Counts only; no arithmetic tolerance enters. -/
theorem enters_le_budget (nested : Bool) (Mr : ℕ) (es : List AccEv)
    (h : GatedEntersC nested Mr es) :
    (if nested then nEnter es - nRet es else nEnter es) ≤ Mr := by
  induction es using List.reverseRecOn with
  | nil => simp [nEnter]
  | append_singleton es a ih =>
    rw [gatedEntersC_snoc] at h
    obtain ⟨h1, h2⟩ := h
    have h3 := ih h1
    rw [nEnter_append, nRet_append, nEnter_single, nRet_single]
    rcases a with _ | _ | _ | ⟨x, _ | _⟩ | _ | _ | _ <;> cases nested <;>
      simp_all [AccEv.isEnter, AccEv.isRet] <;> omega

/-- **(9b) Conditional schema** (on `PerIter`, a named hypothesis until P2 composes
iterations). What bounds the nested entries: the iteration budget. With the trace cut into its
iterations (`PerIter`, at most one entry per loop pass, DP-4), the entries are at most the number
of iterations. Counts only; no arithmetic tolerance enters. -/
theorem enters_le_iters (segs : List (List AccEv)) (h : PerIter segs) :
    nEnter segs.flatten ≤ segs.length := by
  induction segs with
  | nil => simp [nEnter]
  | cons s ss ih =>
    rw [List.flatten_cons, nEnter_append, List.length_cons]
    have h1 := (h s List.mem_cons_self).1
    have h2 := ih (fun s' hs' => h s' (List.mem_cons_of_mem s hs'))
    omega

/-- The retraction half of `enters_le_iters` (DP-12: at most one retraction per loop pass); a
conditional schema on `PerIter`, as there. -/
theorem retracts_le_iters (segs : List (List AccEv)) (h : PerIter segs) :
    nRetract segs.flatten ≤ segs.length := by
  induction segs with
  | nil => simp [nRetract]
  | cons s ss ih =>
    rw [List.flatten_cons, nRetract_append, List.length_cons]
    have h1 := (h s List.mem_cons_self).2
    have h2 := ih (fun s' hs' => h s' (List.mem_cons_of_mem s hs'))
    omega

/-- **(9c)** The P0 bound `nEnter es ≤ Mr` fails for the nested strategy: with `Mr = 1`, for
every `N` a gated nested trace with at least `N` entries. **RULE-LEVEL** (a statement about the
gate `GatedEntersC` only): the trace is `N` episodes `enter, resume (returned)`, so the counted
entries `entries − returned` are `0` at every entry. The measures carried by the events are
immaterial (the gate reads counts only). The code side is §1B: a returned nested phase is not
counted (IRS:119-123; IS:2041). Counts only; no arithmetic tolerance enters. -/
theorem enters_P0_form_fails (N : ℕ) :
    ∃ es : List AccEv, GatedEntersC true 1 es ∧ N ≤ nEnter es := by
  have key : ∀ N, ∃ es : List AccEv, GatedEntersC true 1 es ∧ nEnter es = N ∧ nRet es = N := by
    intro N
    induction N with
    | zero => exact ⟨[], by simp [GatedEntersC], by simp [nEnter], by simp [nRet]⟩
    | succ N ih =>
      obtain ⟨es, h1, h2, h3⟩ := ih
      refine ⟨es ++ [.enter ⟨0, 0, 0⟩] ++ [.resume ⟨0, 0, 0⟩ true], ?_, ?_, ?_⟩
      · rw [gatedEntersC_snoc, gatedEntersC_snoc]
        refine ⟨⟨h1, fun _ => ?_⟩, fun h => by simp [AccEv.isEnter] at h⟩
        simp [h2, h3]
      · rw [nEnter_append, nEnter_append, nEnter_single, nEnter_single]
        simp [AccEv.isEnter, h2]
      · rw [nRet_append, nRet_append, nRet_single, nRet_single]
        simp [AccEv.isRet, h3]
  obtain ⟨es, h1, h2, -⟩ := key N
  exact ⟨es, h1, h2.ge⟩

/-! ## IF-1 (§4 (10)–(12)) -/

/-- **IF-1 at `f6d11276a`, trace form (10).** Clears in one phase ≤ 5·(1 + E_f) + R. μ-events
no longer open an epoch (the budget is the phase's: IG:2573-2575, 2584-2593; SA:213-215; `θinit`
survives a μ-event, IG:2193-2194); each entry opens one fresh budget (SA:186-191 → IG:2592-2593);
a resume puts the stashed one back (IG:2877); a retraction gives back at most one (IG:2744-2749).
Proved by the credit invariant of §4.1 (`FInv`, `credit`, `finv_step`); `IpmFilterBudget`'s
`hepoch`/`hcap` are not hypotheses here. Exact arithmetic; the round-off relaxation of the
acceptance comparisons is not modelled (IFP-12) and moves no counter. -/
theorem if1_clears_le (A0 : AccS) (h0 : PhaseFresh A0) (es : List AccEv) (A : AccS) (n : ℕ)
    (hr : accRun A0 es = some (A, n)) :
    n ≤ 5 * (1 + nEnter es) + nRetract es := by
  obtain ⟨hI, hc⟩ := phaseFresh_finv A0 h0
  have := (accRun_credit FInv credit clearWeight finv_step es A0 A n hI hr).2
  rw [clearWeight_sum] at this
  omega

/-- **(11a) Conditional schema** (on `PerIter`, a named hypothesis until P2 composes
iterations). The iteration-budget form of IF-1: `T` iterations, each with at most one entry and
one retraction (`PerIter`), give at most `5·(1 + T) + T` clears. The P0 form `5·(1 + E_μ + Mr) + R`
is false for the nested strategy (`enters_P0_form_fails`, `enter_fresh_budget`). Exact
arithmetic (IFP-12). -/
theorem if1_sharpened (A0 : AccS) (h0 : PhaseFresh A0) (segs : List (List AccEv))
    (hseg : PerIter segs) (A : AccS) (n : ℕ) (hr : accRun A0 segs.flatten = some (A, n)) :
    n ≤ 5 * (1 + segs.length) + segs.length := by
  have h1 := if1_clears_le A0 h0 segs.flatten A n hr
  have h2 := enters_le_iters segs hseg
  have h3 := retracts_le_iters segs hseg
  omega

/-- **(11b) Conditional schema** (on `GatedEntersC`, as in (9a)). The proximal switch keeps the
gated form: every entry is counted against `Mr`.
Exact arithmetic (IFP-12). -/
theorem if1_sharpened_prox (Mr : ℕ) (A0 : AccS) (h0 : PhaseFresh A0) (es : List AccEv)
    (hg : GatedEntersC false Mr es) (A : AccS) (n : ℕ) (hr : accRun A0 es = some (A, n)) :
    n ≤ 5 * (1 + Mr) + nRetract es := by
  have h1 := if1_clears_le A0 h0 es A n hr
  have h2 := enters_le_budget false Mr es hg
  simp only [Bool.false_eq_true, ite_false] at h2
  omega

/-- **(11c)** The mechanism that breaks the P0 form: every entry leaves a filter whose live clear
budget is zero, whatever was spent before (the stash clears `θinit`, SA:186-191, so the entry's
reset zeroes the count, IG:2592-2593). No arithmetic tolerance enters (a counter). -/
theorem enter_fresh_budget (A B : AccS) (e : Meas) (h : enterOp A e = some B) :
    ∀ c l s r, B = .filter c l s r → l.nres = 0 := by
  rintro c l s r rfl
  cases A with
  | filter cA lA sA rA =>
    by_cases hf : cA.inFeas = true <;> simp [enterOp, AccS.core, hf, resetCore] at h
    obtain ⟨-, rfl, -, -⟩ := h
    rfl
  | funnel cA τ ts tr =>
    by_cases hf : cA.inFeas = true <;> simp [enterOp, AccS.core, hf, resetCore] at h

/-- **(12)** `IpmFilterBudget`'s shape `5·(m + 1)` with `m := E_f + R` (entries and retractions);
`hepoch`/`hcap` are not hypotheses. A corollary of `if1_clears_le`. Exact arithmetic (IFP-12). -/
theorem if1_implies_budget_form (A0 : AccS) (h0 : PhaseFresh A0) (es : List AccEv) (A : AccS)
    (n : ℕ) (hr : accRun A0 es = some (A, n)) :
    n ≤ 5 * ((nEnter es + nRetract es) + 1) := by
  have := if1_clears_le A0 h0 es A n hr
  omega

/-! ## Witnesses -/

/-- **(39)** A funnel H-type accept can register a width below the current θ, so the current
point leaves the funnel it was in: membership is not preserved by the register. **RULE-LEVEL**
(the acceptance test only; that the dispatch then discards the step, the phantom registration of
KD-6, is the code side, IpmConformed IU-3 exposure (c)). The §6 data at the published width
update KLV 2026 (13): `κ = 1/2`, `τ = 1`, `θ_c = 9/10`, `θ_t = 0`, `predF = 0` (so KLV 2026 (10)
fails), `init = θinit = true`, `θmax = 0`: `τ' = κτ + (1−κ)θ_t = 1/2 < 9/10`. Exact arithmetic
(IFP-12). -/
theorem phantom_register_breaks_membership :
    ∃ (c : Core) (τ τs τr : WithTop ℝ) (t : TestIn),
      (accTest (.funnel c τ τs τr) t).1 = .accH ∧ ((t.cur.θ : ℝ) : WithTop ℝ) ≤ τ ∧
      ∃ c' τ', (accTest (.funnel c τ τs τr) t).2.1 = .funnel c' τ' τs τ ∧
        τ' < ((t.cur.θ : ℝ) : WithTop ℝ) := by
  let c : Core := ⟨true, true, false, 0, 0, false, (false, 0, 0), false, false, false⟩
  let t : TestIn := ⟨⟨9 / 10, 0, 0⟩, ⟨0, 0, 0⟩, 0, 1⟩
  have hT : accTest (.funnel c ((1 : ℝ) : WithTop ℝ) ⊤ ⊤) t =
      (.accH, .funnel { c with armed := true } ((1 / 2 : ℝ) : WithTop ℝ) ⊤ ((1 : ℝ) : WithTop ℝ),
        false) := by
    have hb : (0 : ℝ) ≤ kBeta := by norm_num [kBeta]
    simp [accTest, lazyInit, AccS.core, AccS.withCore, member, switching, hprog, wscale, save,
      registerArm, wconv, kKappa, c, t, hb]
    norm_num
  refine ⟨c, ((1 : ℝ) : WithTop ℝ), ⊤, ⊤, t, by rw [hT], ?_, _, _, by rw [hT], ?_⟩
  · simp only [t]; exact WithTop.coe_le_coe.mpr (by norm_num)
  · simp only [t]; exact WithTop.coe_lt_coe.mpr (by norm_num)

/-- Witness data for (6): the core of a funnel state outside the feasibility phase, every flag
cleared. -/
def witCore0 : Core := ⟨false, false, false, 0, 0, false, (false, 0, 0), false, false, false⟩

/-- Witness data for (6): `witCore0` inside the feasibility phase (the entry's result). -/
def witCoreF : Core := ⟨false, false, false, 0, 0, true, (false, 0, 0), false, false, false⟩

/-- Witness data for (6): the §6 phantom data's measures (`θ_c = 9/10`). -/
noncomputable def witMeas : Meas := ⟨9 / 10, 0, 0⟩

/-- Witness data for (6): the §6 phantom data's test (`θ_c = 9/10`, `θ_t = 0`, `predF = 0`,
`α = 1`). Its verdict is immaterial to the witnesses. -/
noncomputable def witTest : TestIn := ⟨⟨9 / 10, 0, 0⟩, ⟨0, 0, 0⟩, 0, 1⟩

/-- The common start of the two witnesses of (6): a funnel phase start (`resetPhaseOp` of a funnel
state outside the feasibility phase) whose first event is an entry. -/
theorem funnel_witness_setup :
    PhaseFresh (.funnel witCore0 ⊤ ⊤ ⊤) ∧
      enterOp (.funnel witCore0 ⊤ ⊤ ⊤) witMeas = some (.funnel witCoreF ⊤ ⊤ ⊤) := by
  refine ⟨⟨.funnel witCore0 ⊤ ⊤ ⊤, rfl, ?_⟩, ?_⟩
  · simp [resetPhaseOp, resetCore, AccS.withCore, AccS.core, witCore0]
  · simp [enterOp, resetCore, AccS.core, witCore0, witCoreF]

/-- **Witness for (6), the `init` route.** A funnel phase whose first event is an entry; one test
inside the episode sets `init`; the exit keeps the stashed `⊤`, and the next lazy init keeps it, so
the next test admits every trial θ (membership `θ ≤ ⊤`). The second conjunct of
`funnel_inf_stash_persists` is not vacuous. **RULE-LEVEL** (the acceptance sub-machine only; the
doors that reach an entry before the phase's first test are §9 (2)'s). Data: the §6 phantom
data's test point (`witTest`); the test's verdict is immaterial. -/
theorem funnel_inf_stash_persists_init_witness :
    ∃ (A0 : AccS) (c : Core) (τ τs τr : WithTop ℝ) (e x : Meas) (B : AccS) (es : List AccEv)
      (B' : AccS) (k : ℕ) (C : AccS),
      PhaseFresh A0 ∧ A0 = .funnel c τ τs τr ∧ enterOp A0 e = some B ∧ nEnter es = 0 ∧
      accRun B es = some (B', k) ∧ resumeOp B' x = some C ∧
      (∃ t, es = [.test t]) ∧ B'.core.init = true ∧ ∀ θ0 t', member (lazyInit C θ0) t' := by
  obtain ⟨h0, hB⟩ := funnel_witness_setup
  obtain ⟨hk, c', τ', tr', hB', hi, hf, -, -⟩ := accTest_funnel witCoreF ⊤ ⊤ ⊤ witTest
  have hf' : c'.inFeas = true := by rw [hf]; rfl
  obtain ⟨C, hC⟩ : ∃ C, resumeOp (.funnel c' τ' ⊤ tr') witMeas = some C := by
    simp [resumeOp, AccS.core, hf']
  refine ⟨_, witCore0, ⊤, ⊤, ⊤, witMeas, witMeas, _, [.test witTest], .funnel c' τ' ⊤ tr', 0, C,
    h0, rfl, hB, by simp [nEnter, AccEv.isEnter], ?_, hC, ⟨witTest, rfl⟩, hi, ?_⟩
  · simp [accRun, accStep, hB', hk]
  · intro θ0 t'
    obtain ⟨-, h2⟩ := funnel_inf_stash_persists _ h0 witCore0 ⊤ ⊤ ⊤ rfl witMeas witMeas _ hB
      [.test witTest] (by simp [nEnter, AccEv.isEnter]) _ 0 (by simp [accRun, accStep, hB', hk]) C hC
    obtain ⟨c'', τr'', h3⟩ := h2 (Or.inl hi) θ0
    rw [h3]
    exact le_top

/-- **Witness for (6), the `keep` route.** As `funnel_inf_stash_persists_init_witness`, then a
μ-event inside the episode: the test left a finite width (the lazy init's `max(100, 1.25·θ₀)`, then
at most the H-type update), so the μ-event keeps it, sets `keep` (IG:2391-2394) and clears
`init`; the exit keeps the stashed `⊤`, and the next lazy init keeps it once. **RULE-LEVEL**, as
above. -/
theorem funnel_inf_stash_persists_keep_witness :
    ∃ (A0 : AccS) (c : Core) (τ τs τr : WithTop ℝ) (e x : Meas) (B : AccS) (es : List AccEv)
      (B' : AccS) (k : ℕ) (C : AccS),
      PhaseFresh A0 ∧ A0 = .funnel c τ τs τr ∧ enterOp A0 e = some B ∧ nEnter es = 0 ∧
      accRun B es = some (B', k) ∧ resumeOp B' x = some C ∧
      (∃ t, es = [.test t, .muReset]) ∧ B'.core.init = false ∧ B'.core.keep = true ∧
      ∀ θ0 t', member (lazyInit C θ0) t' := by
  obtain ⟨h0, hB⟩ := funnel_witness_setup
  obtain ⟨hk, c', τ', tr', hB', -, hf, -, hτ⟩ := accTest_funnel witCoreF ⊤ ⊤ ⊤ witTest
  have hτ' : τ' ≠ ⊤ := hτ rfl rfl
  have hf' : c'.inFeas = true := by rw [hf]; rfl
  have hrun : accRun (.funnel witCoreF ⊤ ⊤ ⊤) [.test witTest, .muReset] =
      some (.funnel { c' with init := false, armed := false, keep := true } τ' ⊤ tr', 0) := by
    simp [accRun, accStep, hB', hk, resetOp, resetCore, AccS.core, hτ']
  obtain ⟨C, hC⟩ : ∃ C, resumeOp (.funnel { c' with init := false, armed := false, keep := true }
      τ' ⊤ tr') witMeas = some C := by
    simp [resumeOp, AccS.core, hf']
  refine ⟨_, witCore0, ⊤, ⊤, ⊤, witMeas, witMeas, _, [.test witTest, .muReset], _, 0, C,
    h0, rfl, hB, by simp [nEnter, AccEv.isEnter], hrun, hC, ⟨witTest, rfl⟩, rfl, rfl, ?_⟩
  intro θ0 t'
  obtain ⟨-, h2⟩ := funnel_inf_stash_persists _ h0 witCore0 ⊤ ⊤ ⊤ rfl witMeas witMeas _ hB
    [.test witTest, .muReset] (by simp [nEnter, AccEv.isEnter]) _ 0 hrun C hC
  obtain ⟨c'', τr'', h3⟩ := h2 (Or.inr rfl) θ0
  rw [h3]
  exact le_top

end IpmDriver

end GlobalizationProofs

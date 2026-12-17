import GlobalizationProofs.IpmV021Soc

/-!
# The θ_min gate of WB06 Case I, in the v0.2.1 line search and commit relations

**Status: PROVED; UNREVIEWED (PROCESS rule 2).** Repair round 2026-12-17, findings F1/F2 of the
review of `09e676d70`. Statements: `notes/ipm-ls-termination-statements.md`, section "Repair
round 2026-12-17". Kind (B): theorems about ABSTRACT rules; the gate itself is transcribed from
the code @ `a0a8f9b14` (anchors below).

**The gate.** WB06 Algorithm A, A-5.4 (and A-5.8 for a corrected point): Case I (the switching
condition (19) selects the f-type test (20)) applies only when `θ(x_k) ≤ θ_min` AND (19) hold;
otherwise Case II ((18) and the filter, the filter augmented on acceptance). hven:
`src/ipm/ipm_solver_globalization.cpp:2219-2224` (`compute_switching_holds`: (19) tested only
when `current.infeasibility <= theta_min_` and `m_f > 0`, else false), `:2298-2315` (switching
true → Armijo, false → h-type). W&B05 (9) has no gate (W&B05 Remark 4 discusses the variant).
`gswitching g` is (19) with the gate: `g = none` is W&B05 (no gate), `g = some θmin` WB06.

**θ_min is one positive constant per barrier subproblem** under `ipm.line_search_alpha_min`:
`θ_min = 10⁻⁴·max(1, θ₀)` (`ipm_solver_globalization.cpp:2260-2264`,
`switching_acceptance.h:27`), fixed for the phase (`ipm_solver.cpp:1250`;
`ipm_solver_globalization.cpp:2170-2176`) and put back at a restoration return
(`ipm_solver.cpp:1256-1258`). In Lean it is the parameter `θmin`, with `0 ≤ θmin` or `0 < θmin`
where a theorem needs it.

**How the gate enters the relations.** `LSData.gated (some θmin) D` keeps `D`'s measures and
trials and replaces the model value by `D.model x α` where the gate is open and by `α·|D.model x 1|`
(nonnegative for `α ≥ 0`) where it is closed — a PROOF DEVICE whose only effect is that (19)
fails above θ_min. The reading lemmas (`gated_switching_iff`, `acceptable_gated_iff`,
`accPt_gated_iff`, `commitSG_none_cases`) show that every test of `LSOut`, `Commit` and `CommitS`
on gated data is WB06's gated test on `D`: Case I with `D`'s model only below θ_min, Case II
otherwise. So `LSOut P η (D.gated (some θmin)) …`, `Commit P η (D.gated (some θmin)) …` and
`CommitS P η (D.gated (some θmin)) …` ARE the gated line search, commit relation and SOC commits.
The ungated rule is the special case `g = none` (`gated_none`, `gstrategy_none`); the reviewed
ungated statements are unchanged.

**What is proved for the gated rule** (hypotheses on the ORIGINAL data): termination with the
explicit bound and the floored/capped corollaries (the termination theorems are generic in the
data); restoration only at `θ > 0` for (23); the window at a feasible point; T1, no cycling,
`θ → 0`, and WB05 Theorem 2 end to end (`v021SG_theorem2`, `v021G_theorem2`). None fails.
The argument behind the transfer: above θ_min every accepted step is h-type; IL2 is read only at
`θ ≤ min(ε₁, θ_min)`, where the gate is open; IL7φ survives because the closed-gate model value
predicts no more decrease than the real one (`−α|s| ≤ −αs`).

**Tolerance gaps (rule 7).** Exact reals. The code compares `θ ≤ θ_min` and evaluates (19) in
floating point (`std::pow`, `:2220-2223`) and uses the roundoff-relaxed Armijo test under the key
(`:2234-2238`); θ_min's lazy derivation from θ₀ is not modelled. One μ-phase (F9).
-/

namespace GlobalizationProofs

/-- **The θ_min gate** of WB06 A-5.4: `none` is no gate (W&B05 (9)), `some t` is `θ ≤ t`. -/
def gateOpen : Option ℝ → ℝ → Prop
  | none, _ => True
  | some t, θ => θ ≤ t

/-- **The gated switching condition** (WB06 A-5.4 Case I): `θ(x_k) ≤ θ_min` and (19). With
`g = none` it is W&B05 (9) (`FilterParams.switching`). Exact reals (rule 7); code
`ipm_solver_globalization.cpp:2219-2224` @ `a0a8f9b14` compares in floating point. -/
def FilterParams.gswitching (P : FilterParams) (g : Option ℝ) (cur : Meas) (m α : ℝ) : Prop :=
  gateOpen g cur.θ ∧ P.switching cur m α

/-- The filter strategy with the gated switching condition. -/
def FilterParams.gstrategy (P : FilterParams) (g : Option ℝ) (region : Meas → Set (ℝ × ℝ)) :
    Strategy (Set (ℝ × ℝ)) :=
  { P.strategy region with switching := P.gswitching g }

/-- **The ungated rule is the special case `g = none`.** -/
theorem FilterParams.gstrategy_none (P : FilterParams) (region : Meas → Set (ℝ × ℝ)) :
    P.gstrategy none region = P.strategy region := by
  have h : P.gswitching none = P.switching := by
    funext cur m α; simp [FilterParams.gswitching, gateOpen]
  unfold FilterParams.gstrategy
  rw [h]
  rfl

/-- **Gated data (PROOF DEVICE).** Same measures and trials; the model value is `D.model x α`
where the gate is open at `x` and `α·|D.model x 1|` where it is closed. -/
noncomputable def LSData.gated {X : Type} (g : Option ℝ) (D : LSData X) : LSData X :=
  match g with
  | none => D
  | some t => ⟨D.meas, D.trial, fun x α =>
      if (D.meas x).θ ≤ t then D.model x α else α * |D.model x 1|⟩

/-- Gated oracle data (PROOF DEVICE): the same transformation on `pred = −model`. -/
noncomputable def SqpCriticality.CritData.gated {X : Type} (t : ℝ)
    (Dc : SqpCriticality.CritData X) : SqpCriticality.CritData X where
  meas := Dc.meas
  trial := Dc.trial
  pred := fun x α => if (Dc.meas x).θ ≤ t then Dc.pred x α else -(α * |Dc.pred x 1|)
  crit := Dc.crit
  crit_nonneg := Dc.crit_nonneg

namespace IpmV021

namespace Gate

open Filter Topology SqpQuadratic SqpCriticality LSTerm SocCommit

variable {X : Type} (P : FilterParams) (η : ℝ) (D : LSData X)

/-- The ungated data is the special case `g = none`. -/
theorem gated_none : D.gated none = D := rfl

theorem gated_model_of_open {t : ℝ} {x : X} (h : (D.meas x).θ ≤ t) (α : ℝ) :
    (D.gated (some t)).model x α = D.model x α := by
  simp [LSData.gated, h]

/-- **Reading lemma: (19) on gated data is the gated (19) on `D`** (for `α ≥ 0`). -/
theorem gated_switching_iff (t : ℝ) (x : X) {α : ℝ} (hα : 0 ≤ α) :
    P.switching (D.meas x) ((D.gated (some t)).model x α) α ↔
      P.gswitching (some t) (D.meas x) (D.model x α) α := by
  simp only [LSData.gated, FilterParams.gswitching, gateOpen]
  split_ifs with h
  · exact ⟨fun hs => ⟨h, hs⟩, fun hs => hs.2⟩
  · exact ⟨fun hs => absurd hs.1 (not_lt.mpr (mul_nonneg hα (abs_nonneg _))),
      fun hs => absurd hs.1 h⟩

theorem gated_curM {t : ℝ} (st : FSt X) : curM (D.gated (some t)) st = curM D st := rfl

theorem gated_trialM {t : ℝ} (st : FSt X) (α : ℝ) :
    trialM (D.gated (some t)) st α = trialM D st α := rfl

/-- **Reading lemma: acceptance on gated data is the gated acceptance on `D`** (WB06 A-5.4:
Case I only below θ_min, with `D`'s model; Case II otherwise). -/
theorem acceptable_gated_iff (t : ℝ) (R : Meas → Set (ℝ × ℝ)) (st : FSt X) {α : ℝ}
    (hα : 0 ≤ α) :
    Acceptable (P.strategy R) η (D.gated (some t)) st α ↔
      Acceptable (P.gstrategy (some t) R) η D st α := by
  have hsw := gated_switching_iff P D t st.x hα
  have hmodel : P.switching (D.meas st.x) ((D.gated (some t)).model st.x α) α →
      (D.gated (some t)).model st.x α = D.model st.x α :=
    fun hs => gated_model_of_open D (hsw.mp hs).1 α
  constructor
  · rintro (⟨hm, hs, harm⟩ | ⟨hm, hns, hp⟩)
    · have h' : armijo η (curM D st) (trialM D st α) ((D.gated (some t)).model st.x α) := harm
      rw [hmodel hs] at h'
      exact Or.inl ⟨hm, hsw.mp hs, h'⟩
    · exact Or.inr ⟨hm, fun hg => hns (hsw.mpr hg), hp⟩
  · rintro (⟨hm, hg, harm⟩ | ⟨hm, hng, hp⟩)
    · have hs := hsw.mpr hg
      have h' : armijo η (curM D st) (trialM D st α) ((D.gated (some t)).model st.x α) := by
        rw [hmodel hs]; exact harm
      exact Or.inl ⟨hm, hs, h'⟩
    · exact Or.inr ⟨hm, fun hs => hng (hsw.mp hs), hp⟩

/-- **Reading lemma for a corrected point** (WB06 A-5.8 with A-5.4's gate): `AccPt` on gated data
is the filter test on `y` with the GATED switching condition and the Armijo test on `D`'s model at
`α`, or ¬(gated switching) and (18). -/
theorem accPt_gated_iff (t : ℝ) (st : FSt X) {α : ℝ} (hα : 0 ≤ α) (y : X) :
    AccPt P η (D.gated (some t)) st α y ↔
      ((D.meas y).pair ∉ st.s ∧ P.gswitching (some t) (curM D st) (D.model st.x α) α ∧
          armijo η (curM D st) (D.meas y) (D.model st.x α)) ∨
      ((D.meas y).pair ∉ st.s ∧ ¬ P.gswitching (some t) (curM D st) (D.model st.x α) α ∧
          P.suffRed (curM D st) (D.meas y)) := by
  have hsw := gated_switching_iff P D t st.x hα
  have hmodel : P.switching (D.meas st.x) ((D.gated (some t)).model st.x α) α →
      (D.gated (some t)).model st.x α = D.model st.x α :=
    fun hs => gated_model_of_open D (hsw.mp hs).1 α
  constructor
  · rintro (⟨hm, hs, harm⟩ | ⟨hm, hns, hp⟩)
    · have h' : armijo η (curM D st) (D.meas y) ((D.gated (some t)).model st.x α) := harm
      rw [hmodel hs] at h'
      exact Or.inl ⟨hm, hsw.mp hs, h'⟩
    · exact Or.inr ⟨hm, fun hg => hns (hsw.mpr hg), hp⟩
  · rintro (⟨hm, hg, harm⟩ | ⟨hm, hng, hp⟩)
    · have hs := hsw.mpr hg
      have h' : armijo η (curM D st) (D.meas y) ((D.gated (some t)).model st.x α) := by
        rw [hmodel hs]; exact harm
      exact Or.inl ⟨hm, hs, h'⟩
    · exact Or.inr ⟨hm, fun hs => hng (hsw.mp hs), hp⟩

/-- **Reading lemma for the gated SOC-enabled commit relation.** An unlabelled commit of
`CommitS` on gated data is a ladder or restoration commit of the gated `Commit`, an f-type SOC
accept ONLY at `θ(x_k) ≤ θ_min` with (19) and (20) read on `D`'s model at `α_{k,0}`, or an h-type
SOC accept with ¬(gated (19)) and (18) on the corrected point (filter augmented). WB06 A-5.8 with
A-5.4's gate; code `ipm_solver_globalization.cpp:2219-2224`, `:2298-2315` @ `a0a8f9b14`. -/
theorem commitSG_none_cases {t r : ℝ} {αtop αmin : X → ℝ} {S : SocRule X}
    {ExcOK : Exc → FSt X → FSt X → Prop} (hαtop : ∀ x, 0 ≤ αtop x) {st st' : FSt X}
    (h : CommitS P η (D.gated (some t)) r αtop αmin S ExcOK none st st') :
    Commit P η (D.gated (some t)) r αtop αmin ExcOK none st st' ∨
    (∃ p, SocReached P η (D.gated (some t)) αtop S st p ∧ S.ev (S.pt st.x p) ∧
        (D.meas (S.pt st.x p)).pair ∉ st.s ∧ (curM D st).θ ≤ t ∧
        P.switching (curM D st) (D.model st.x (αtop st.x)) (αtop st.x) ∧
        armijo η (curM D st) (D.meas (S.pt st.x p)) (D.model st.x (αtop st.x)) ∧
        st' = ⟨S.pt st.x p, st.s⟩) ∨
    (∃ p, SocReached P η (D.gated (some t)) αtop S st p ∧ S.ev (S.pt st.x p) ∧
        (D.meas (S.pt st.x p)).pair ∉ st.s ∧
        ¬ P.gswitching (some t) (curM D st) (D.model st.x (αtop st.x)) (αtop st.x) ∧
        P.suffRed (curM D st) (D.meas (S.pt st.x p)) ∧
        st' = ⟨S.pt st.x p, st.s ∪ P.openRegion (curM D st)⟩) := by
  have hsw := gated_switching_iff P D t st.x (hαtop st.x)
  cases h with
  | ladderF _ j hmin hfirst hf => exact Or.inl (.ladderF _ j hmin hfirst hf)
  | ladderH _ j hmin hfirst hh => exact Or.inl (.ladderH _ j hmin hfirst hh)
  | restore _ y hθ hrej hm hp => exact Or.inl (.restore _ y hθ hrej hm hp)
  | socF _ p _ hreach hm hs harm hev =>
    have hg := hsw.mp hs
    have hmod := gated_model_of_open D hg.1 (αtop st.x)
    refine Or.inr (Or.inl ⟨p, hreach, hev, hm, hg.1, hg.2, ?_, rfl⟩)
    have harm' : armijo η (curM D st) (D.meas (S.pt st.x p))
        ((D.gated (some t)).model st.x (αtop st.x)) := harm
    rwa [hmod] at harm'
  | socH _ p _ hreach hm hns hp hev =>
    exact Or.inr (Or.inr ⟨p, hreach, hev, hm, fun hg => hns (hsw.mpr hg), hp, rfl⟩)

/-! ## Transfer of the hypotheses from `D` to the gated data -/

/-- Linear data stay linear under the gate, with slope `s` where the gate is open and `|s|` where
it is closed. -/
theorem gated_linear {t : ℝ} {s : X → ℝ} (hlin : D.Linear s) :
    (D.gated (some t)).Linear (fun x => if (D.meas x).θ ≤ t then s x else |s x|) := by
  intro x α
  simp only [LSData.gated]
  split_ifs
  · exact hlin x α
  · rw [hlin x 1, one_mul]

theorem gated_slope_abs {t : ℝ} (s : X → ℝ) (x : X) :
    |(if (D.meas x).θ ≤ t then s x else |s x|)| = |s x| := by
  split_ifs <;> simp

/-- IL4 (W&B05 Lemma 4 (28)) transfers: at `θ = 0 ≤ θ_min` the gate is open. -/
theorem gated_L4 {t : ℝ} (ht : 0 ≤ t) {x : X} {α : ℝ}
    (hL4 : (D.meas x).θ = 0 → D.model x α < 0) :
    (D.meas x).θ = 0 → (D.gated (some t)).model x α < 0 := by
  intro h0
  rw [gated_model_of_open D (h0 ▸ ht) α]
  exact hL4 h0

theorem critGated_toLS (t : ℝ) (Dc : CritData X) :
    (Dc.gated t).toLS = Dc.toLS.gated (some t) := by
  show (⟨Dc.meas, Dc.trial, fun x α =>
      -(if (Dc.meas x).θ ≤ t then Dc.pred x α else -(α * |Dc.pred x 1|))⟩ : LSData X) =
    ⟨Dc.meas, Dc.trial, fun x α =>
      if (Dc.meas x).θ ≤ t then -(Dc.pred x α) else α * |-(Dc.pred x 1)|⟩
  congr 1
  funext x α
  split_ifs <;> simp [abs_neg]

/-! ## The line search with the gate (PART 1) -/

/-- **Termination with the explicit bound, for the GATED rule** (WB06 A-5.1–A-5.10, A-9 with
A-5.4's gate). As `ls_terminates_alphaMin` (the termination theorems read acceptance only
through excluded middle, so the gate does not change them): with `0 < r < 1`, `αtop > 0` and
`α_min > 0`, exactly one terminating trace, at most `1 + pmax + Jmin` trials. Exact reals
(rule 7). -/
theorem ls_terminates_alphaMin_gated {θmin r : ℝ} {αtop αmin : X → ℝ} (S : SocRule X)
    (st : FSt X) (hr0 : 0 < r) (hr1 : r < 1) (hαtop : 0 < αtop st.x) (hαmin : 0 < αmin st.x) :
    Nonempty (LSOut P η (D.gated (some θmin)) r αtop αmin S st) ∧
      (∀ o₁ o₂ : LSOut P η (D.gated (some θmin)) r αtop αmin S st, o₁ = o₂) ∧
      ∀ o : LSOut P η (D.gated (some θmin)) r αtop αmin S st,
        o.trials ≤ 1 + S.pmax + Jmin r (αtop st.x) (αmin st.x) :=
  ⟨(ls_terminates_alphaMin S st hr0 hr1 hαtop hαmin).1, lsOut_unique,
    (ls_terminates_alphaMin S st hr0 hr1 hαtop hαmin).2⟩

/-- **The floored rule with the hard rung cap, for the GATED rule.** As `ls_capped_floored`. -/
theorem ls_capped_floored_gated {θmin r : ℝ} {αtop αmin : X → ℝ} (S : SocRule X) (st : FSt X)
    {N : ℕ} (hN : 1 ≤ N) (hr0 : 0 < r) (hr1 : r < 1) (hαtop : 0 < αtop st.x) {floor : ℝ}
    (hfl : 0 < floor) (hfloor : floor ≤ αmin st.x) :
    Nonempty (LSOutCap P η (D.gated (some θmin)) N r αtop αmin S st) ∧
      ∀ c : LSOutCap P η (D.gated (some θmin)) N r αtop αmin S st,
        c.rungs ≤ min (1 + Jmin r (αtop st.x) floor) N ∧
        c.trials ≤ S.pmax + min (1 + Jmin r (αtop st.x) floor) N ∧
        (1 + Jmin r (αtop st.x) floor ≤ N → ¬ c.IsCapped) :=
  ls_capped_floored S st hN hr0 hr1 hαtop hfl hfloor

/-- **Restoration only at `θ > 0`, for the GATED rule with WB06 (23) at the gate's θ_min** (the
code reads the same θ_min in (23), `ipm_solver_globalization.cpp:2516` @ `a0a8f9b14`). Un-floored
only (`floored_restore_at_feasible`). Exact reals (rule 7). -/
theorem lsOut_restore_theta_pos23_gated {θmin r : ℝ} {αtop : X → ℝ} {S : SocRule X}
    {st : FSt X} {γα : ℝ} {gd : X → ℝ}
    (hL4 : (curM D st).θ = 0 → gd st.x < 0) (hr0 : 0 < r) (hαtop : 0 < αtop st.x)
    (o : LSOut P η (D.gated (some θmin)) r αtop
      (fun x => alphaMin23 P γα θmin (D.meas x).θ (gd x)) S st)
    (hres : o.IsRestore) : 0 < (curM D st).θ :=
  lsOut_restore_theta_pos23 (D := D.gated (some θmin)) hL4 hr0 hαtop o hres

/-- **CONDITIONAL SCHEMA: the window at a feasible point, for the GATED rule.** At `θ = 0` the
gate is open (`0 ≤ θ_min`), so `window_at_feasible`'s hypotheses on `D` give the window for the
gated acceptance. Exact reals (rule 7). -/
theorem window_at_feasible_gated {θmin : ℝ} (hθmin : 0 ≤ θmin) (hη1 : η < 1) {st : FSt X}
    (hθ0 : (curM D st).θ = 0) {s : ℝ} (hs : s < 0) (hlin : ∀ α, D.model st.x α = α * s)
    {Cθ Cφ : ℝ} (hCθ : 0 < Cθ) (hCφ : 0 < Cφ)
    (h7θ : ∀ α, 0 < α → α ≤ 1 → (trialM D st α).θ ≤ Cθ * α ^ 2)
    (h7φ : ∀ α, 0 < α → α ≤ 1 → (trialM D st α).φ ≤ (curM D st).φ + α * s + Cφ * α ^ 2)
    (hup : FilterParams.UpClosed st.s) {τ : ℝ} (hτ : 0 < τ)
    (hmargin : (τ, (curM D st).φ) ∉ st.s) :
    ∃ ᾱ > 0, ∀ α, 0 < α → α ≤ ᾱ →
      Acceptable (P.gstrategy (some θmin) P.openRegion) η D st α := by
  have hopen : (D.meas st.x).θ ≤ θmin := by
    have : (D.meas st.x).θ = 0 := hθ0
    rw [this]; exact hθmin
  obtain ⟨ᾱ, hᾱ, hw⟩ := window_at_feasible (P := P) (η := η) (D := D.gated (some θmin)) hη1
    hθ0 hs
    (fun α => by rw [gated_model_of_open D hopen α]; exact hlin α) hCθ hCφ h7θ h7φ hup hτ hmargin
  exact ⟨ᾱ, hᾱ, fun α hα hle =>
    (acceptable_gated_iff P η D θmin P.openRegion st hα.le).mp (hw α hα hle)⟩

/-! ## The commit relations with the gate (PART 2) -/

/-- **T1 for gated SOC-enabled runs.** As `v021S_T1`. -/
theorem v021SG_T1 {θmin r : ℝ} {αtop αmin : X → ℝ} {S : SocRule X}
    {ExcOK : Exc → FSt X → FSt X → Prop} (hr0 : 0 < r) (hαtop : ∀ x, 0 < αtop x)
    (hshape : ShapeOK P ExcOK) {lab : ℕ → Option Exc} {seq : ℕ → FSt X}
    (hrun : LRunS P η (D.gated (some θmin)) r αtop αmin S ExcOK lab seq)
    (h0 : FilterInit P D (seq 0)) (k : ℕ) :
    FilterParams.UpClosed (seq k).s ∧ P.F0 ⊆ (seq k).s ∧
      (lab k = none → (curM D (seq (k + 1))).pair ∉ (seq (k + 1)).s ∧
        (curM D (seq (k + 1))).θ < P.θmax) :=
  v021S_T1 P η (D.gated (some θmin)) hr0 hαtop hshape hrun h0 k

/-- **No cycling for gated SOC-enabled runs (conditional on `hfin`).** As `v021S_no_cycle`, with
IL4 on `D` and `0 ≤ θ_min`. Exact reals (rule 7). -/
theorem v021SG_no_cycle {θmin : ℝ} (hθmin : 0 ≤ θmin) (hη : 0 < η) {r : ℝ} (hr0 : 0 < r)
    {αtop αmin : X → ℝ} (hαtop : ∀ x, 0 < αtop x) {S : SocRule X}
    {ExcOK : Exc → FSt X → FSt X → Prop} {lab : ℕ → Option Exc} {seq : ℕ → FSt X}
    (hrun : LRunS P η (D.gated (some θmin)) r αtop αmin S ExcOK lab seq)
    (hfin : ∃ K, ∀ k ≥ K, lab k = none)
    (hL4 : ∀ k, (curM D (seq k)).θ = 0 → ∀ α, 0 < α → D.model (seq k).x α < 0) :
    ¬ ∃ K p, 0 < p ∧ ∀ k ≥ K, (curM D (seq (k + p))).pair = (curM D (seq k)).pair :=
  v021S_no_cycle P η (D.gated (some θmin)) hη hr0 hαtop hrun hfin
    (fun k h0 α hα => gated_L4 D hθmin (fun h => hL4 k h α hα) h0)

/-- **θ → 0 for gated SOC-enabled runs (conditional on `hfin`).** As `v021S_theta_tendsto`, with
IL1 and IL3 (linear model, bounded slope) on `D`. Exact reals (rule 7). -/
theorem v021SG_theta_tendsto {θmin : ℝ} (hη : 0 < η) {M : ℝ} (hM : 0 < M) {s : X → ℝ}
    (hlin : D.Linear s) {r : ℝ} (hr0 : 0 < r) {αtop αmin : X → ℝ} (hαtop : ∀ x, 0 < αtop x)
    {S : SocRule X} {ExcOK : Exc → FSt X → FSt X → Prop} (hshape : ShapeOK P ExcOK)
    {lab : ℕ → Option Exc} {seq : ℕ → FSt X}
    (hrun : LRunS P η (D.gated (some θmin)) r αtop αmin S ExcOK lab seq)
    (h0 : FilterInit P D (seq 0))
    (hfin : ∃ K, ∀ k ≥ K, lab k = none) (hbdd : ∃ L, ∀ k, L ≤ (curM D (seq k)).φ)
    (hslope : ∀ k, |s (seq k).x| ≤ M) :
    Tendsto (hSeq D seq) atTop (𝓝 0) :=
  v021S_theta_tendsto P η (D.gated (some θmin)) hη hM (gated_linear D hlin) hr0 hαtop hshape
    hrun h0 hfin hbdd (fun k => by split_ifs <;> simpa using hslope k)

/-- **WB05 Theorem 2 end to end for all-`none` GATED SOC-enabled runs at `αtop ≡ 1`** ((51a)
`θ → 0`, (51b) `liminf χ = 0`). The hypotheses are exactly `v021S_theorem2`'s, read on the
ORIGINAL oracle data `Dc` (IL1, IL2, IL3, IL4, IL7θ, IL7φ), plus `0 < θ_min`; the run is one of
the GATED relation (Case I only below θ_min). Proof: `v021S_theorem2` on the gated oracle data;
IL2 is re-established with `ε₁' = min(ε₁, θ_min)` (the gate is open there), IL4 at `θ = 0 ≤ θ_min`,
IL3 with slope `|s|` above θ_min, IL7φ because the closed-gate model predicts no more decrease
(`−α|s| ≤ −αs`). A **conditional schema**, as `wb_theorem2`. Stated at `αtop ≡ 1`, for the
reason recorded at `v021_criticality_run`. One μ-phase (F9); IL7θ vs `δ_c > 0` disclosed as in
`wb_theorem2`. Exact reals (rule 7). -/
theorem v021SG_theorem2 (Dc : CritData X) (hη0 : 0 < η) (hη1 : η < 1) {θmin : ℝ}
    (hθmin : 0 < θmin) {r : ℝ} (hr0 : 0 < r) (hr1 : r < 1) {αmin : X → ℝ} {S : SocRule X}
    {ExcOK : Exc → FSt X → FSt X → Prop} {seq : ℕ → FSt X}
    (hrun : LRunS P η (Dc.toLS.gated (some θmin)) r (fun _ => 1) αmin S ExcOK (fun _ => none)
      seq)
    (h0 : FilterInit P Dc.toLS (seq 0))
    {L : ℝ} (hL1 : ∀ k, L ≤ (curM Dc.toLS (seq k)).φ)
    {M : ℝ} (hM : 0 < M) {s : X → ℝ} (hlin : Dc.toLS.Linear s)
    (hslope : ∀ k, |s (seq k).x| ≤ M)
    (hL4 : ∀ k, (curM Dc.toLS (seq k)).θ = 0 →
      ∀ α, 0 < α → α ≤ 1 → Dc.toLS.model (seq k).x α < 0)
    (hIL2 : ∀ ε, 0 < ε → ∃ ε₁ ε₂, 0 < ε₁ ∧ 0 < ε₂ ∧
      (∀ k α, ε ≤ Dc.crit (seq k).x → (curM Dc.toLS (seq k)).θ ≤ ε₁ →
        0 < α → α ≤ 1 → ε₂ * α ≤ Dc.pred (seq k).x α) ∧
      (∀ k, ε ≤ Dc.crit (seq k).x → (curM Dc.toLS (seq k)).θ ≤ ε₁ →
        αmin (seq k).x ≤ P.δ * (curM Dc.toLS (seq k)).θ ^ P.sθ / ε₂ ^ P.sφ))
    {Cθ Cφ : ℝ} (hCθ : 0 < Cθ) (hCφ : 0 < Cφ)
    (hIL7θ : ∀ k α, 0 < α → α ≤ 1 →
      (trialM Dc.toLS (seq k) α).θ ≤ (1 - α) * (curM Dc.toLS (seq k)).θ + Cθ * α ^ 2)
    (hIL7φ : ∀ k α, 0 < α → α ≤ 1 →
      (trialM Dc.toLS (seq k) α).φ ≤
        (curM Dc.toLS (seq k)).φ - Dc.pred (seq k).x α + Cφ * α ^ 2) :
    Tendsto (hSeq Dc.toLS seq) atTop (𝓝 0) ∧
      Filter.liminf (fun k => Dc.crit (seq k).x) atTop = 0 := by
  set G := Dc.gated θmin with hG
  have hGls : G.toLS = Dc.toLS.gated (some θmin) := critGated_toLS θmin Dc
  have hrun' : LRunS P η G.toLS r (fun _ => 1) αmin S ExcOK (fun _ => none) seq := by
    rw [hGls]; exact hrun
  -- the slope at `α = 1`: `pred x 1 = −s x`
  have hp1 : ∀ x, Dc.pred x 1 = -(s x) := fun x => by
    have h : -(Dc.pred x 1) = 1 * s x := hlin x 1
    linarith
  have hlin' : G.toLS.Linear (fun x => if (Dc.meas x).θ ≤ θmin then s x else |s x|) := by
    rw [hGls]; exact gated_linear Dc.toLS hlin
  have hpred_open : ∀ x α, (Dc.meas x).θ ≤ θmin → G.pred x α = Dc.pred x α := fun x α h => by
    show (if (Dc.meas x).θ ≤ θmin then Dc.pred x α else -(α * |Dc.pred x 1|)) = Dc.pred x α
    simp only [h, ↓reduceIte]
  have hpred_le : ∀ x α, 0 ≤ α → G.pred x α ≤ Dc.pred x α := fun x α hα => by
    by_cases h : (Dc.meas x).θ ≤ θmin
    · rw [hpred_open x α h]
    · have hl : -(Dc.pred x α) = α * s x := hlin x α
      show (if (Dc.meas x).θ ≤ θmin then Dc.pred x α else -(α * |Dc.pred x 1|)) ≤ Dc.pred x α
      simp only [h, ↓reduceIte, hp1, abs_neg]
      nlinarith [mul_le_mul_of_nonneg_left (le_abs_self (s x)) hα]
  have hres := v021S_theorem2 P η G hη0 hη1 hr0 hr1 hrun' h0 hL1 hM hlin'
    (fun k => by split_ifs <;> simpa using hslope k)
    (fun k h0 α hα hα1 => by
      have hopen : (Dc.meas (seq k).x).θ ≤ θmin := by
        have : (Dc.meas (seq k).x).θ = 0 := h0
        rw [this]; exact hθmin.le
      have h4 : -(Dc.pred (seq k).x α) < 0 := hL4 k h0 α hα hα1
      show -(G.pred (seq k).x α) < 0
      rw [hpred_open _ _ hopen]; exact h4)
    (fun ε hε => by
      obtain ⟨ε₁, ε₂, h1, h2, hcert, hbnd⟩ := hIL2 ε hε
      refine ⟨min ε₁ θmin, ε₂, lt_min h1 hθmin, h2, fun k α hc hθ hα hα1 => ?_,
        fun k hc hθ => hbnd k hc (hθ.trans (min_le_left _ _))⟩
      have hopen : (Dc.meas (seq k).x).θ ≤ θmin := hθ.trans (min_le_right _ _)
      rw [hpred_open _ _ hopen]
      exact hcert k α hc (hθ.trans (min_le_left _ _)) hα hα1)
    hCθ hCφ hIL7θ
    (fun k α hα hα1 => (hIL7φ k α hα hα1).trans (by
      have := hpred_le (seq k).x α hα.le
      show (curM Dc.toLS (seq k)).φ - Dc.pred (seq k).x α + Cφ * α ^ 2 ≤
        (curM Dc.toLS (seq k)).φ - G.pred (seq k).x α + Cφ * α ^ 2
      linarith))
  exact hres

/-- **WB05 Theorem 2 end to end for all-`none` GATED `Commit` runs at `αtop ≡ 1`** — the gated
counterpart of `v021_criticality_run` composed with `wb_theorem2`: a gated `Commit` run is a gated
`CommitS` run (`commit_toS`, any SOC rule), so `v021SG_theorem2` applies. Same hypotheses. A
**conditional schema**. Exact reals (rule 7). -/
theorem v021G_theorem2 (Dc : CritData X) (hη0 : 0 < η) (hη1 : η < 1) {θmin : ℝ}
    (hθmin : 0 < θmin) {r : ℝ} (hr0 : 0 < r) (hr1 : r < 1) {αmin : X → ℝ}
    {ExcOK : Exc → FSt X → FSt X → Prop} {seq : ℕ → FSt X}
    (hrun : LRun P η (Dc.toLS.gated (some θmin)) r (fun _ => 1) αmin ExcOK (fun _ => none) seq)
    (h0 : FilterInit P Dc.toLS (seq 0))
    {L : ℝ} (hL1 : ∀ k, L ≤ (curM Dc.toLS (seq k)).φ)
    {M : ℝ} (hM : 0 < M) {s : X → ℝ} (hlin : Dc.toLS.Linear s)
    (hslope : ∀ k, |s (seq k).x| ≤ M)
    (hL4 : ∀ k, (curM Dc.toLS (seq k)).θ = 0 →
      ∀ α, 0 < α → α ≤ 1 → Dc.toLS.model (seq k).x α < 0)
    (hIL2 : ∀ ε, 0 < ε → ∃ ε₁ ε₂, 0 < ε₁ ∧ 0 < ε₂ ∧
      (∀ k α, ε ≤ Dc.crit (seq k).x → (curM Dc.toLS (seq k)).θ ≤ ε₁ →
        0 < α → α ≤ 1 → ε₂ * α ≤ Dc.pred (seq k).x α) ∧
      (∀ k, ε ≤ Dc.crit (seq k).x → (curM Dc.toLS (seq k)).θ ≤ ε₁ →
        αmin (seq k).x ≤ P.δ * (curM Dc.toLS (seq k)).θ ^ P.sθ / ε₂ ^ P.sφ))
    {Cθ Cφ : ℝ} (hCθ : 0 < Cθ) (hCφ : 0 < Cφ)
    (hIL7θ : ∀ k α, 0 < α → α ≤ 1 →
      (trialM Dc.toLS (seq k) α).θ ≤ (1 - α) * (curM Dc.toLS (seq k)).θ + Cθ * α ^ 2)
    (hIL7φ : ∀ k α, 0 < α → α ≤ 1 →
      (trialM Dc.toLS (seq k) α).φ ≤
        (curM Dc.toLS (seq k)).φ - Dc.pred (seq k).x α + Cφ * α ^ 2) :
    Tendsto (hSeq Dc.toLS seq) atTop (𝓝 0) ∧
      Filter.liminf (fun k => Dc.crit (seq k).x) atTop = 0 :=
  v021SG_theorem2 P η Dc hη0 hη1 hθmin hr0 hr1
    (S := ⟨0, 0, fun x _ => x, fun _ => True⟩) (lrun_toS P η _ hrun) h0 hL1 hM hlin hslope hL4
    hIL2 hCθ hCφ hIL7θ hIL7φ

/-- WB06 (23) at `θ ≤ θ_min` is W&B05 (18) (so `alphaMin_le_IL2` covers it on the gated
rule's IL2 range `θ ≤ min(ε₁, θ_min)`). -/
theorem alphaMin23_of_le {γα θmin θ gd : ℝ} (h : θ ≤ θmin) :
    alphaMin23 P γα θmin θ gd = P.alphaMin γα θ gd := by
  simp only [alphaMin23, FilterParams.alphaMin, h, ↓reduceIte]

end Gate

end IpmV021

end GlobalizationProofs

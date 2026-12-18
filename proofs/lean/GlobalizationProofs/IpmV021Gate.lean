import GlobalizationProofs.IpmV021Soc

/-!
# The θ_min gate of WB06 Case I, in the v0.2.1 line search

**Status: PROVED; REVIEWED 2026-12-17 (independent review, signed off, no blocking finding; six wording points fixed in the repair commit; PROCESS rule 2; `GlobalizationProofs/README.md`, review record 2026-12-17).** Repair round 2026-12-17, findings F1/F2 of the
review of `09e676d70`. Statements: `notes/ipm-ls-termination-statements.md`, section "Repair
round 2026-12-17"; repair round 2 (same day, review finding B1) removed the commit-relation
part (below). Kind (B): theorems about ABSTRACT rules; the gate itself is transcribed from
the code @ `a0a8f9b14` (anchors below).

**The gate.** WB06 Algorithm A, A-5.4 (and A-5.8 for a corrected point): Case I (the switching
condition (19) selects the f-type test (20)) applies only when `θ(x_k) ≤ θ_min` AND (19) hold;
otherwise Case II ((18) and the filter test). Acceptance only: the filter update is A-7's
separate test (below). hven:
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

**How the gate enters the line search.** `LSData.gated (some θmin) D` keeps `D`'s measures and
trials and replaces the model value by `D.model x α` where the gate is open and by `α·|D.model x 1|`
(nonnegative for `α ≥ 0`) where it is closed — a PROOF DEVICE whose only effect is that (19)
fails above θ_min. The reading lemmas (`gated_switching_iff`, `acceptable_gated_iff`,
`accPt_gated_iff`) show that every ACCEPTANCE test of `LSOut` on gated data is WB06's gated test
on `D` (A-5.4/A-5.8): Case I with `D`'s model only below θ_min, Case II otherwise. So
`LSOut P η (D.gated (some θmin)) …` IS the gated line search; its termination results are below
(the termination theorems are generic in the data). The ungated acceptance is the special case
`g = none` (`gated_none`, `gstrategy_none`).

**The filter update is NOT here.** WB06 A-7 (and Ipopt) augment the filter unless (19) WITHOUT
the gate and (20) hold at the accepted step — a test separate from the acceptance branch. The
commit relations `Commit`/`CommitS` read on gated data augment on every Case-II accept, which is
neither WB06's rule nor any hven code path (review finding B1, repair round 2; off the
experimental key hven has no `α_min` test and commits a capped ladder's untested rung): the
theorems stated on them (`v021SG_*`, `v021G_theorem2`, `commitSG_none_cases`) and their transfer
lemmas were REMOVED in repair round 2. The conformed rule, with its T1, no cycling, `θ → 0` and
Theorem 2, is `IpmV021A7.CommitA7`. **[Updated 2026-12-17: augmenting on every Case-II accept
is again a code path, as an option: `ipm.filter_augment_above_theta_min` (experimental key 27,
off by default; the stricter update), with `ipm.line_search_alpha_min` on (A-7 stays the default;
anchor at `b9d121bbd`: `src/ipm/ipm_solver.cpp:1269-1278` selects the rule, and the key is
refused without `ipm.line_search_alpha_min`, `src/ipm/ipm_options.cpp:373-380`). Its relation is
`IpmV021Gated.CommitGated`, on `CommitA7`'s acceptance, not the removed relations; its T1, no
cycling, `θ → 0` and Theorem 2 are there.]**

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

/-- WB06 (23) at `θ ≤ θ_min` is W&B05 (18) (so `alphaMin_le_IL2` covers it wherever the gate
is open). -/
theorem alphaMin23_of_le {γα θmin θ gd : ℝ} (h : θ ≤ θmin) :
    alphaMin23 P γα θmin θ gd = P.alphaMin γα θ gd := by
  simp only [alphaMin23, FilterParams.alphaMin, h, ↓reduceIte]

end Gate

end IpmV021

end GlobalizationProofs

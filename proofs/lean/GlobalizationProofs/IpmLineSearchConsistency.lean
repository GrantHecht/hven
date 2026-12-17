import GlobalizationProofs.IpmLineSearchTermination

/-!
# Consistency models (PROCESS rule 5) for line-search termination

**Status: PROVED; REVIEWED 2026-12-17 (independent review, signed off, no blocking finding; six wording points fixed in the repair commit; PROCESS rule 2; `GlobalizationProofs/README.md`, review record 2026-12-17).** Class: RULE-LEVEL consistency witnesses —
concrete data for the abstract line-search rule of `IpmLineSearchTermination`, not solver runs,
and no claim about hven code. Exact reals (rule 7).

**Three witnesses, each attaining its bound.**
1. `ls_bound_attained` (the approved draft's witness; hypotheses of `ls_terminates_alphaMin`):
   `X = ℕ`; `γ_θ = γ_φ = 1/2`, `δ = 1`, `s_θ = 2`, `s_φ = 1`; `η = 1/2`; `r = 1/2`;
   `αtop = 1/2`; linear model of slope `−8`; `α_min` = W&B05 (18) with `γ_α = 1/2`, value `1/32`,
   so `Jmin = 4`; `θ(x₀) = 1`, `φ(x₀) = 0`; every trial point has `θ = 1`, `φ = 1`; SOC point `p` has
   `θ = 2⁻ᵖ`, `φ = 1`; `κ_soc = 1/2`; `pmax = 2`. The first trial (switching holds, Armijo fails)
   → two SOC trials (admissible, κ-decrease, Armijo fails) → rungs `1..4` rejected (rung 1 by
   Armijo with switching; rungs 2–4 by (8) without switching) → `1/64 < 1/32` → restore.
   Trials `7 = 1 + 2 + 4`.
2. `ls_window_attained` (hypotheses of `ls_terminates_window` and `window_at_feasible`): the smooth
   feasible data of `floored_restore_at_feasible` (`θ ≡ 0`, `φ(y) = −y + 4y²`, slope `−1`, WB06
   default constants, `pmax = 4`, `κ_soc = 0.99`, `αtop = 1`) with the UN-FLOORED W&B05 (18)
   (`α_min = 0`): window `ᾱ = (1 − η)/4`, `Jwin = 3`; first trial and four SOC trials rejected,
   rungs `1/2`, `1/4` rejected, rung `1/8` accepted f-type. Trials `8 = 1 + 4 + 3`.
3. `ls_floored_attained` (hypotheses of `ls_terminates_floored`, `ls_capped_floored` and, at once,
   `ls_terminates_min`): the same data with the floor `1/4`: restore at `θ = 0`, trials
   `7 = 1 + 4 + Jmin(1/4) = 1 + 4 + 2 = 1 + 4 + min(Jmin, Jwin)`, rungs `3 = 1 + Jmin(1/4)`; with
   the rung cap `N = 2` the cap fires after `2 = min(3, 2)` rungs and `6 = 4 + min(3, 2)` points;
   with `N = 3` the cap is dead (`ls_cap_dead`).
`ls_consistent_fires` applies `ls_terminates_alphaMin`, `ls_terminates_window`,
`ls_terminates_min`, `ls_terminates_floored`, `ls_capped_floored`, `ls_cap_dead` and
`window_at_feasible` to them.

**NOT exercised.** An accepted FIRST trial; an SOC ACCEPT (every SOC point is rejected; how SOC
accepts enter the commit relation is `IpmV021Soc`, whose witness exercises them); an h-type ACCEPT (only h-type rejections, in
witness 1); a filter REJECTION (every filter here is `∅`, so the filter test always passes, and
`hmargin`/`hup` are met trivially); an SOC loop stopped by the `κ_soc` test or the filter
(A-5.9 aborts), and the stricter `SocReachedA57` rule; `pmax = 0`; `soc_one_trial_htype_A57`'s
regime (switching fails at `αtop`; `soc_two_trials_htype_main` is a countermodel, not a witness);
the window together with a restore (witness 3 restores, but its window lies below the floor);
`θ > 0` together with the window; `lsOut_restore_theta_pos23` (WB06 (23) with a `θ_min`); a cap
that fires on an EMPTY `LSOut` (the non-terminating case, `ls_no_outcome_without_window`'s data
with a cap); `r ≠ 1/2`; `αtop` depending on `x`; eval errors (modelled only as rejections; every
witness here has `ev ≡ True`). Added in the repair round 2026-12-17 (finding F5): `α_min ≥ αtop`
(so `Jmin = 0`, `Jmin_eq_zero_of_le`: after the first trial and the corrections the search
restores at rung `1` unevaluated); the cap `N = 0` and `N = 1` (both are the one-rung cap,
`capIdx_zero`; every capped witness here has `N ≥ 2`); and these generic declarations, which
`ls_consistent_fires` does not apply: `lsOut_unique`, `ls_exists_of_event`,
`ls_terminates_flooredRule`, `ls_capped_terminates`, `lsOut_not_endsBy_le`,
`lsOut_restore_alphaMin_pos`, `lsOut_restore_theta_pos`, `lsOut_restore_theta_pos23`,
`lsOut_restore_hrej`, `lsOut_ladder_commit`, `soc_one_trial_htype_A57`,
`socReachedA57_socReached`, `socCount_of_soc_accept`, `lsOut_soc_evaluable`,
`no_soc_after_eval_error`. The conformed rule's witnesses (gate, A-7, an SOC accept) are in `IpmV021A7Consistency`.
DEGENERATE in places: trials do not depend on `α` in witness 1 (the top rung enters only through
the switching test, `Jmin` and the rung arithmetic), and all SOC points coincide in witnesses 2–3.
-/

namespace GlobalizationProofs

namespace IpmV021

namespace LSTerm

namespace Consistency

open Classical

/-- `socCount = pmax` when every `p ∈ [1, pmax]` is reached. -/
theorem socCount_eq_pmax {X : Type} {P : FilterParams} {η : ℝ} {D : LSData X} {αtop : X → ℝ}
    {S : SocRule X} {st : FSt X}
    (h : ∀ p, 1 ≤ p → p ≤ S.pmax → SocReached P η D αtop S st p) :
    socCount P η D αtop S st = S.pmax := by
  unfold socCount
  rw [Finset.filter_true_of_mem (fun p hp => by
    rw [Finset.mem_Icc] at hp; exact h p hp.1 hp.2)]
  simp

/-! ## Witness 1: the approved draft's witness (`ls_terminates_alphaMin`) -/

/-- Filter constants `γ_θ = γ_φ = 1/2`, `δ = 1`, `s_θ = 2`, `s_φ = 1`, `θ_max = 10`. -/
noncomputable def bP : FilterParams where
  γθ := 1 / 2
  γφ := 1 / 2
  δ := 1
  sθ := 2
  sφ := 1
  θmax := 10
  hγθ0 := by norm_num
  hγθ1 := by norm_num
  hγφ0 := by norm_num
  hγφ1 := by norm_num
  hδ := by norm_num
  hsθ := by norm_num
  hsφ := by norm_num

/-- `x₀ = 0`: `θ = 1`, `φ = 0`; point `n ≥ 1`: `θ = 2^{−(n−1)}`, `φ = 1`. -/
noncomputable def bMeas (n : ℕ) : Meas :=
  if n = 0 then ⟨1, 0, zero_le_one⟩ else ⟨(1 / 2) ^ (n - 1), 1, by positivity⟩

/-- Every trial point is the point `1`; linear model of slope `−8`. -/
noncomputable def bD : LSData ℕ := LSData.ofSlope bMeas (fun _ _ => 1) (fun _ => -8)

def bSt : FSt ℕ := ⟨0, ∅⟩

/-- `pmax = 2`, `κ_soc = 1/2`, SOC point `p` is `p + 1`. -/
noncomputable def bS : SocRule ℕ := ⟨2, 1 / 2, fun _ p => p + 1, fun _ => True⟩

noncomputable def bαtop : ℕ → ℝ := fun _ => 1 / 2

/-- W&B05 (18) with `γ_α = 1/2` on the slope `−8`. -/
noncomputable def bαmin : ℕ → ℝ := fun x => bP.alphaMin (1 / 2) (bMeas x).θ (-8)

theorem b_curθ : (curM bD bSt).θ = 1 := by simp [curM, bD, LSData.ofSlope, bMeas, bSt]

theorem b_curφ : (curM bD bSt).φ = 0 := by simp [curM, bD, LSData.ofSlope, bMeas, bSt]

theorem b_model (x : ℕ) (α : ℝ) : bD.model x α = α * -8 := rfl

theorem b_measθ (n : ℕ) : (bD.meas (n + 1)).θ = (1 / 2) ^ n := by
  simp [bD, LSData.ofSlope, bMeas]

theorem b_measφ (n : ℕ) : (bD.meas (n + 1)).φ = 1 := by
  simp [bD, LSData.ofSlope, bMeas]

theorem b_trialθ (α : ℝ) : (trialM bD bSt α).θ = 1 := by
  have h := b_measθ 0
  rw [pow_zero] at h
  exact h

theorem b_trialφ (α : ℝ) : (trialM bD bSt α).φ = 1 := b_measφ 0

theorem b_αmin : bαmin bSt.x = 1 / 32 := by
  simp only [bαmin, bP, FilterParams.alphaMin, bSt, bMeas, ↓reduceIte]
  norm_num [Real.one_rpow, Real.rpow_one]

/-- Every trial is rejected: Armijo fails (`φ = 1 > −4α`) and (8) fails (`θ = 1`, `φ = 1`). -/
theorem b_rej {α : ℝ} (hα : 0 < α) : ¬ Acceptable (bP.strategy bP.openRegion) (1 / 2) bD bSt α := by
  rintro (⟨_, _, harm⟩ | ⟨_, _, hp⟩)
  · have h : (trialM bD bSt α).φ ≤ (curM bD bSt).φ + 1 / 2 * bD.model bSt.x α := harm
    rw [b_trialφ, b_curφ, b_model] at h
    linarith
  · have h : (trialM bD bSt α).θ ≤ (1 - bP.γθ) * (curM bD bSt).θ ∨
        (trialM bD bSt α).φ ≤ (curM bD bSt).φ - bP.γφ * (curM bD bSt).θ := hp
    rw [b_trialθ, b_trialφ, b_curθ, b_curφ] at h
    simp only [bP] at h
    norm_num at h

/-- The switching condition holds at the first trial `α = 1/2` (`1 < 8·(1/2)`). -/
theorem b_switch : bP.switching (curM bD bSt) (bD.model bSt.x (1 / 2)) (1 / 2) := by
  unfold FilterParams.switching
  rw [b_curθ, b_model]
  simp only [bP]
  norm_num [Real.one_rpow, Real.rpow_one]

/-- Every SOC point is rejected at the first trial (switching holds there, Armijo fails). -/
theorem b_soc_rej (p : ℕ) : ¬ AccPt bP (1 / 2) bD bSt (bαtop bSt.x) (bS.pt bSt.x p) := by
  rintro (⟨_, _, harm⟩ | ⟨_, hns, _⟩)
  · have h : (bD.meas (p + 1)).φ ≤ (curM bD bSt).φ + 1 / 2 * bD.model bSt.x (1 / 2) := harm
    rw [b_measφ, b_curφ, b_model] at h
    linarith
  · exact hns b_switch

theorem b_reached (p : ℕ) (h1 : 1 ≤ p) (h2 : p ≤ bS.pmax) :
    SocReached bP (1 / 2) bD bαtop bS bSt p := by
  refine ⟨h1, h2, ⟨trivial, ?_⟩, fun q hq hqp => ⟨b_soc_rej q, trivial, ?_⟩⟩
  · show (curM bD bSt).θ ≤ (trialM bD bSt (bαtop bSt.x)).θ
    rw [b_curθ, b_trialθ]
  · have hq1 : q = 1 := by simp only [bS] at h2; omega
    subst hq1
    show (bD.meas (1 + 1)).θ ≤ 1 / 2 * socθold bD bαtop bS bSt.x 1
    simp only [socθold, le_refl, ↓reduceIte]
    rw [b_measθ]
    have : (bD.meas (bD.trial bSt.x (bαtop bSt.x))).θ = 1 := b_trialθ _
    rw [this]; norm_num

/-- The restore outcome at rung `5` (`1/64 < 1/32`). -/
noncomputable def bOut : LSOut bP (1 / 2) bD (1 / 2) bαtop bαmin bS bSt :=
  .restore 5 (by norm_num) (fun h => b_rej (by norm_num [bαtop]) h.2)
    (fun p _ h => b_soc_rej p h.2)
    (fun i hi hlt => by
      rw [b_αmin]; simp only [bαtop]
      interval_cases i <;> norm_num)
    (fun i hi _ h => b_rej (by simp only [bαtop]; positivity) h.2)
    (by rw [b_αmin]; norm_num [bαtop])

theorem b_Jmin : Jmin (1 / 2) (bαtop bSt.x) (bαmin bSt.x) = 4 := by
  rw [b_αmin]
  have h4 := (rung_ge_iff (r := 1 / 2) (a := 1 / 2) (m := 1 / 32) (by norm_num) (by norm_num)
    (by norm_num) (by norm_num) (j := 4) (by norm_num)).mp (by norm_num)
  have h5 : ¬ 5 ≤ Jmin (1 / 2) (1 / 2) (1 / 32) := fun h =>
    absurd ((rung_ge_iff (r := 1 / 2) (a := 1 / 2) (m := 1 / 32) (by norm_num) (by norm_num)
      (by norm_num) (by norm_num) (j := 5) (by norm_num)).mpr h) (by norm_num)
  simp only [bαtop]
  omega

/-- **Satisfiability + tightness witness for `ls_terminates_alphaMin`** (the approved draft's
witness): every hypothesis at once, `pmax > 0`, `Jmin > 0`, and the bound `1 + pmax + Jmin`
attained (`7 = 1 + 2 + 4`). `α_min` is W&B05 (18). RULE-LEVEL; exact reals (rule 7). -/
theorem ls_bound_attained :
    ∃ (P : FilterParams) (η : ℝ) (D : LSData ℕ) (st : FSt ℕ) (S : SocRule ℕ)
      (αtop αmin : ℕ → ℝ) (o : LSOut P η D (1 / 2) αtop αmin S st),
      0 < η ∧ 0 < αtop st.x ∧ αtop st.x < 1 ∧ 0 < αmin st.x ∧ 0 < S.pmax ∧
      0 < Jmin (1 / 2) (αtop st.x) (αmin st.x) ∧
      o.trials = 1 + S.pmax + Jmin (1 / 2) (αtop st.x) (αmin st.x) := by
  refine ⟨bP, 1 / 2, bD, bSt, bS, bαtop, bαmin, bOut, by norm_num, by norm_num [bαtop],
    by norm_num [bαtop], by rw [b_αmin]; norm_num, by norm_num [bS], by rw [b_Jmin]; norm_num, ?_⟩
  rw [b_Jmin]
  show 1 + socCount bP (1 / 2) bD bαtop bS bSt + (5 - 1) = 1 + bS.pmax + 4
  rw [socCount_eq_pmax b_reached]

/-! ## Witnesses 2 and 3: the smooth feasible data, un-floored and floored -/

/-- The un-floored W&B05 (18), `γ_α = 0.05`, on `fmD` (value `0` at `θ = 0`). -/
noncomputable def fmUnfloored : ℝ → ℝ := fun x => wbP.alphaMin (1 / 20) (fmD.meas x).θ (-1)

theorem fm_unfloored_val : fmUnfloored fmSt.x = 0 :=
  alphaMin_feasible wbP _ (by norm_num)

theorem fm_reached (p : ℕ) (h1 : 1 ≤ p) (h2 : p ≤ fmS.pmax) :
    SocReached wbP wbη fmD (fun _ => 1) fmS fmSt p := by
  refine ⟨h1, h2, ⟨trivial, le_refl _⟩, fun q _ _ => ⟨fm_soc_reject q, trivial, ?_⟩⟩
  simp only [socθold]
  split_ifs <;> simp [fmD, LSData.ofSlope, fmMeas]

theorem fm_socCount : socCount wbP wbη fmD (fun _ => 1) fmS fmSt = 4 :=
  socCount_eq_pmax fm_reached

/-- The window of the smooth data: `ᾱ = (1 − η)/4` (every trial evaluable, `fmS.ev ≡ True`). -/
theorem fm_window : ∀ α, 0 < α → α ≤ (1 - wbη) / 4 →
    AccE wbP wbη fmD fmS fmSt α := fun _ hα hle => ⟨trivial, fm_accept hα hle⟩

theorem fm_Jwin : Jwin (1 / 2) 1 ((1 - wbη) / 4) = 3 := by
  have hpos : (0 : ℝ) < (1 - wbη) / 4 := by norm_num [wbη]
  have h3 := (window_le_iff (r := 1 / 2) (a := 1) (by norm_num) (by norm_num) one_pos hpos 3).mpr
    (by norm_num [wbη])
  have h2 : ¬ Jwin (1 / 2) 1 ((1 - wbη) / 4) ≤ 2 := fun h =>
    absurd ((window_le_iff (r := 1 / 2) (a := 1) (by norm_num) (by norm_num) one_pos hpos 2).mp h)
      (by norm_num [wbη])
  omega

theorem fm_Jmin : Jmin (1 / 2) 1 (1 / 4) = 2 := by
  have h2 := (rung_ge_iff (r := 1 / 2) (a := 1) (m := 1 / 4) (by norm_num) (by norm_num)
    (by norm_num) (by norm_num) (j := 2) (by norm_num)).mp (by norm_num)
  have h3 : ¬ 3 ≤ Jmin (1 / 2) 1 (1 / 4) := fun h =>
    absurd ((rung_ge_iff (r := 1 / 2) (a := 1) (m := 1 / 4) (by norm_num) (by norm_num)
      (by norm_num) (by norm_num) (j := 3) (by norm_num)).mpr h) (by norm_num)
  omega

/-- The un-floored outcome: rung `3` (`α = 1/8`) accepted f-type. -/
noncomputable def fmRung : LSOut wbP wbη fmD (1 / 2) (fun _ => 1) fmUnfloored fmS fmSt :=
  .rung 3 (by norm_num) (fun h => fm_reject (by norm_num) h.2) (fun p _ h => fm_soc_reject p h.2)
    (fun i _ _ => by rw [fm_unfloored_val]; positivity)
    (fun i hi hlt h => fm_reject (by interval_cases i <;> norm_num) h.2)
    ⟨trivial, fm_accept (by norm_num) (by norm_num [wbη])⟩

/-- **Witness for `ls_terminates_window` (CONDITIONAL SCHEMA) and `window_at_feasible`.** At a
feasible point with the UN-FLOORED W&B05 (18) (`α_min = 0`, so the `α_min` exit cannot fire), the
window `(0, (1 − η)/4]` holds, the outcome is the rung `1/8`, accepted f-type after four SOC
trials and two rejected rungs, and the window bound `1 + pmax + Jwin = 1 + 4 + 3` is attained.
`window_at_feasible`'s rows hold with `Cθ = 1`, `Cφ = 4`, `τ = 1`. Same data as
`floored_restore_at_feasible`: the floor turns this accept into a restore. RULE-LEVEL; exact reals
(rule 7). -/
theorem ls_window_attained :
    (curM fmD fmSt).θ = 0 ∧ fmUnfloored fmSt.x = 0 ∧
      (∀ α, 0 < α → α ≤ (1 - wbη) / 4 → AccE wbP wbη fmD fmS fmSt α) ∧
      ¬ fmRung.IsRestore ∧ Jwin (1 / 2) 1 ((1 - wbη) / 4) = 3 ∧
      fmRung.trials = 1 + fmS.pmax + Jwin (1 / 2) 1 ((1 - wbη) / 4) := by
  refine ⟨fm_theta, fm_unfloored_val, fm_window, fun h => h, fm_Jwin, ?_⟩
  rw [fm_Jwin]
  show 1 + socCount wbP wbη fmD (fun _ => 1) fmS fmSt + 3 = 1 + 4 + 3
  rw [fm_socCount]

/-- The rung-capped floored search with `N = 2`: the cap fires at rung `2` (the uncapped trace
restores at rung `3`, after evaluating rungs `0, 1, 2`). -/
noncomputable def fmCapped : LSOutCap wbP wbη fmD 2 (1 / 2) (fun _ => 1) fmFloored fmS fmSt :=
  .capped (fun o => by
    rw [lsOut_unique o fmRestore]
    show ¬ 3 ≤ capIdx 2
    decide)

/-- **Witness for the floored corollary (i)/(ii) and, at once, `ls_terminates_min`.** The floored
search on the smooth feasible data restores at `θ = 0` after `7 = 1 + pmax + Jmin(floor)`
trials, which is also `1 + pmax + min(Jmin, Jwin)` (`Jmin = 2`, `Jwin = 3`, and the window holds),
and `3 = 1 + Jmin(floor)` rungs: every bound is attained. With the rung cap `N = 2` the cap fires,
after `2 = min(3, 2)` rungs and `6 = pmax + min(3, 2)` points (both capped bounds attained).
RULE-LEVEL; exact reals (rule 7). -/
theorem ls_floored_attained :
    fmFloored fmSt.x = 1 / 4 ∧ fmRestore.IsRestore ∧ Jmin (1 / 2) 1 (1 / 4) = 2 ∧
      fmRestore.trials = 1 + fmS.pmax + Jmin (1 / 2) 1 (1 / 4) ∧
      fmRestore.trials = 1 + fmS.pmax + min (Jmin (1 / 2) 1 (fmFloored fmSt.x))
        (Jwin (1 / 2) 1 ((1 - wbη) / 4)) ∧
      fmRestore.rungs = 1 + Jmin (1 / 2) 1 (1 / 4) ∧ fmCapped.IsCapped ∧
      fmCapped.rungs = min (1 + Jmin (1 / 2) 1 (1 / 4)) 2 ∧
      fmCapped.trials = fmS.pmax + min (1 + Jmin (1 / 2) 1 (1 / 4)) 2 := by
  have ht : fmRestore.trials = 7 := by
    show 1 + socCount wbP wbη fmD (fun _ => 1) fmS fmSt + (3 - 1) = 7
    rw [fm_socCount]
  refine ⟨fm_floored_val, trivial, fm_Jmin, ?_, ?_, ?_, trivial, ?_, ?_⟩
  · rw [ht, fm_Jmin]; rfl
  · rw [ht, fm_floored_val, fm_Jmin, fm_Jwin]; rfl
  · rw [fm_Jmin]; rfl
  · rw [fm_Jmin]; rfl
  · show socCount wbP wbη fmD (fun _ => 1) fmS fmSt + capIdx 2 = _
    rw [fm_socCount, fm_Jmin]; rfl

/-- **The main theorems FIRE on the witnesses**: `ls_terminates_alphaMin` on witness 1,
`ls_terminates_window` and `window_at_feasible` on witness 2, `ls_terminates_floored`,
`ls_capped_floored` (rung cap `2`), `ls_cap_dead` (rung cap `3`) and `ls_terminates_min` on
witness 3, every hypothesis discharged.
RULE-LEVEL; exact reals (rule 7). -/
theorem ls_consistent_fires :
    Nonempty (LSOut bP (1 / 2) bD (1 / 2) bαtop bαmin bS bSt) ∧
      Nonempty (LSOut wbP wbη fmD (1 / 2) (fun _ => 1) fmUnfloored fmS fmSt) ∧
      Nonempty (LSOut wbP wbη fmD (1 / 2) (fun _ => 1) fmFloored fmS fmSt) ∧
      Nonempty (LSOutCap wbP wbη fmD 2 (1 / 2) (fun _ => 1) fmFloored fmS fmSt) ∧
      (∀ c : LSOutCap wbP wbη fmD 3 (1 / 2) (fun _ => 1) fmFloored fmS fmSt, ¬ c.IsCapped) ∧
      (∀ o : LSOut wbP wbη fmD (1 / 2) (fun _ => 1) fmFloored fmS fmSt,
        o.trials ≤ 1 + fmS.pmax + Jmin (1 / 2) 1 (1 / 4)) ∧
      (∃ ᾱ > 0, ∀ α, 0 < α → α ≤ ᾱ → Acceptable (wbP.strategy wbP.openRegion) wbη fmD fmSt α) := by
  have hwin := fm_window
  have hᾱ : (0 : ℝ) < (1 - wbη) / 4 := by norm_num [wbη]
  refine ⟨(ls_terminates_alphaMin bS bSt (by norm_num) (by norm_num) (by norm_num [bαtop])
      (by rw [b_αmin]; norm_num)).1,
    (ls_terminates_window fmS fmSt (by norm_num) (by norm_num) one_pos hᾱ hwin).1,
    (ls_terminates_min fmS fmSt (by norm_num) (by norm_num) one_pos
      (by rw [fm_floored_val]; norm_num) hᾱ hwin).1,
    (ls_capped_floored fmS fmSt (N := 2) (by norm_num) (by norm_num) (by norm_num) one_pos
      (floor := 1 / 4) (by norm_num) (by rw [fm_floored_val])).1,
    ls_cap_dead fmS fmSt (N := 3) (by norm_num) (by norm_num) one_pos (floor := 1 / 4)
      (by norm_num) (by rw [fm_floored_val]) (by rw [fm_Jmin]),
    fun o => ((ls_terminates_floored (P := wbP) (η := wbη) (D := fmD) (αmin := fmFloored) fmS fmSt
      (r := 1 / 2) (αtop := fun _ => 1) (by norm_num) (by norm_num) one_pos (floor := 1 / 4)
      (by norm_num) (by rw [fm_floored_val])).2 o).2, ?_⟩
  · exact window_at_feasible (P := wbP) (by norm_num [wbη]) fm_theta (s := -1) (by norm_num)
      (fun α => rfl) (Cθ := 1) (Cφ := 4) one_pos (by norm_num)
      (fun α _ _ => by simp [trialM, fmD, LSData.ofSlope, fmMeas]; positivity)
      (fun α _ _ => by simp [trialM, curM, fmD, LSData.ofSlope, fmMeas, fmSt])
      (fun _ hp => hp.elim) one_pos (fun h => h)

end Consistency

end LSTerm

end IpmV021

end GlobalizationProofs

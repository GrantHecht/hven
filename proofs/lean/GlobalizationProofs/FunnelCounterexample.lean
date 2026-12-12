import GlobalizationProofs.Funnel
import GlobalizationProofs.Example

/-!
# F2: "commit after all trials are rejected" under the funnel

hven's IPM runs the funnel through the same capped loop as the filter
(`BacktrackingLineSearch::generic_line_search`; both `FilterAcceptance` and `FunnelAcceptance`
derive from `SwitchingAcceptance` and report `drives_classic_path() == false`), so the commit
fallback applies under the funnel too. On the one-dimensional problem of `Example`, with hven's
funnel constants (τ̄ = 1, κ̄ = 1.5, β = 0.9999, κ = 0.5) and δ = 1, from `x_0 = 19/20`:
* both rungs `α = 1, 1/2` land outside the funnel (h ≈ 45.9 and 3.16 > τ_0 = 1) and are rejected;
* the commit at `α = 1/4` lands at `x_1 = −19331/13040` with `h_1 ≈ 2.90 > τ_1 = 1`: the iterate is
  OUTSIDE the funnel (`F2_outside_funnel`, the negation of F1's `h_k ≤ τ_k`);
* the next iteration accepts an h-type step at `α = 1` (h_2 ≈ 0.51 ≤ βτ_1), and under the
  max-form update hven ships the width GROWS, `τ_2 ≈ 1.70 > τ_1 = 1` (`F2_width_grows`, the
  negation of F1's monotonicity — the "residual edge" funnel_acceptance.h discloses);
* under the published update (13) the same step does not widen the funnel
  (`FunnelParams.klv_update_le_any`): the published rule tolerates an out-of-funnel iterate as far
  as monotonicity goes, but not the membership invariant.
Same caveat as T2: the hypotheses of KLV24's analysis fail on a legitimate run; nothing is claimed
about hven's behaviour on a problem.
-/

namespace GlobalizationProofs.Example

noncomputable section

/-- hven's funnel constants (funnel_acceptance.h): τ̄ = 1, κ̄ = 1.5, β = 0.9999, κ = 0.5; δ = 1
(hven's `kSwitchingDelta`). Simplified: hven's funnel uses the W&B05 (9)-form switching shared by
`SwitchingAcceptance`; the KLV24 (10) form is used here. In this instance the model slope is 0, so
the switching condition fails under either form. -/
def hvenFunnelP : FunnelParams where
  τbar := 1
  κbar := 3 / 2
  β := 9999 / 10000
  κ := 1 / 2
  δ := 1
  hτbar := by norm_num
  hκbar := by norm_num
  hβ0 := by norm_num
  hβ1 := by norm_num
  hκ0 := by norm_num
  hκ1 := by norm_num
  hδ := by norm_num

/-- The funnel strategy with hven's shipped (max-form) update. -/
abbrev σU : Strategy ℝ := hvenFunnelP.strategy hvenFunnelP.maxUpdate

def fx0 : ℝ := 19 / 20
def fx1 : ℝ := D.trial fx0 ((1 / 2) ^ 2)
def fx2 : ℝ := D.trial fx1 ((1 / 2) ^ 0)

theorem h_fx0 : |c fx0| = 31719 / 64000 := by
  rw [abs_of_pos (by norm_num [fx0, c])]; norm_num [fx0, c]

theorem h_trial0 : 1 < |c (D.trial fx0 ((1 / 2) ^ 0))| := by
  refine lt_abs.mpr (Or.inr ?_)
  norm_num [D_trial, fx0, dir, c, c']

theorem h_trial1 : 1 < |c (D.trial fx0 ((1 / 2) ^ 1))| := by
  refine lt_abs.mpr (Or.inl ?_)
  norm_num [D_trial, fx0, dir, c, c']

theorem fx1_eq : fx1 = -19331 / 13040 := by
  norm_num [fx1, D_trial, fx0, dir, c, c']

theorem h_fx1 : 2 < |c fx1| := by
  refine lt_abs.mpr (Or.inl ?_)
  rw [fx1_eq]; norm_num [c]

theorem h_fx2_pos : 0 < c fx2 := by
  rw [fx2, D_trial, fx1_eq]; norm_num [dir, c, c']

theorem h_fx2 : |c fx2| ≤ 1 / 2 + 1 / 100 := by
  rw [abs_of_pos h_fx2_pos, fx2, D_trial, fx1_eq]; norm_num [dir, c, c']

/-- The initial state: `x_0 = 19/20` with `τ_0 = max(1, 1.5 h_0) = 1`. -/
def fs0 : St ℝ ℝ := ⟨fx0, 1⟩

theorem fs0_init : FunnelInit hvenFunnelP D fs0 := by
  show (1 : ℝ) = max 1 (3 / 2 * |c fx0|)
  rw [h_fx0]; norm_num

/-- Iteration 0: both rungs rejected (outside the funnel), commit at `α = 1/4`. -/
theorem F2_step0 (η : ℝ) :
    CapStep σU η D 2 (1 / 2) (commitFb D 2 (1 / 2)) fs0 ⟨fx1, 1⟩ := by
  have hrej : ∀ j < 2, ¬ Acceptable σU η D fs0 ((1 / 2 : ℝ) ^ j) := by
    intro j hj
    have hout : ¬ (trialM D fs0 ((1 / 2 : ℝ) ^ j)).θ ≤ 1 := by
      interval_cases j
      · exact not_le.mpr h_trial0
      · exact not_le.mpr h_trial1
    rintro (hf | hh)
    · exact hout hf.1
    · exact hout hh.1
  exact CapStep.fallback _ _ hrej rfl

/-- **F2 (invariant fails).** The committed iterate lies outside the funnel: `h_1 > τ_1`. -/
theorem F2_outside_funnel : 1 < (curM D (⟨fx1, 1⟩ : St ℝ ℝ)).θ :=
  lt_trans (by norm_num) h_fx1

/-- Iteration 1: an h-type acceptance at `α = 1`, updating the width by the max-form rule. -/
theorem F2_step1 (η : ℝ) :
    CapStep σU η D 2 (1 / 2) (commitFb D 2 (1 / 2)) ⟨fx1, 1⟩
      ⟨fx2, hvenFunnelP.maxUpdate 1 (meas fx1) (meas fx2)⟩ := by
  have hH : HStep σU D ⟨fx1, 1⟩ ((1 / 2 : ℝ) ^ 0) := by
    refine ⟨?_, ?_, ?_⟩
    · show |c fx2| ≤ 1
      linarith [h_fx2]
    · show ¬ (1 * |c fx1| ^ 2 ≤ -((1 / 2 : ℝ) ^ 0 * 0))
      have := h_fx1
      nlinarith
    · show |c fx2| ≤ 9999 / 10000 * 1
      linarith [h_fx2]
  exact CapStep.h (σ := σU) (η := η) (D := D) (N := 2) (r := 1 / 2)
    (Fb := commitFb D 2 (1 / 2)) ⟨fx1, 1⟩ 0 (by norm_num)
    (fun i hi => absurd hi (Nat.not_lt_zero i)) hH

/-- **F2 (width grows).** Under hven's max-form update the width after iteration 1 exceeds the
width before it: `τ_2 > τ_1 = 1` (in fact `τ_2 ≥ h_1 / 2 > 1`). -/
theorem F2_width_grows : 1 < hvenFunnelP.maxUpdate 1 (meas fx1) (meas fx2) := by
  have h1 := h_fx1
  have h2 := h_fx2
  have h2n := abs_nonneg (c fx2)
  have hle : (meas fx2).θ ≤ (meas fx1).θ := by
    show |c fx2| ≤ |c fx1|; linarith
  unfold FunnelParams.maxUpdate
  simp only [hle, ↓reduceIte]
  refine lt_max_of_lt_right ?_
  show 1 < 1 / 2 * |c fx1| + (1 - 1 / 2) * |c fx2|
  linarith

/-- **F2 (summary).** A run prefix of hven's capped relation under the funnel, from a legitimate
initial state, whose second iterate lies outside the funnel and whose third state has a wider
funnel than the second. Hence the commit fallback is not sound for the funnel either
(`F2_commit_not_sound`). -/
theorem F2_run (η : ℝ) :
    FunnelInit hvenFunnelP D fs0 ∧
      CapStep σU η D 2 (1 / 2) (commitFb D 2 (1 / 2)) fs0 ⟨fx1, 1⟩ ∧
      CapStep σU η D 2 (1 / 2) (commitFb D 2 (1 / 2)) ⟨fx1, 1⟩
        ⟨fx2, hvenFunnelP.maxUpdate 1 (meas fx1) (meas fx2)⟩ ∧
      (1 : ℝ) < (curM D (⟨fx1, 1⟩ : St ℝ ℝ)).θ ∧
      (1 : ℝ) < hvenFunnelP.maxUpdate 1 (meas fx1) (meas fx2) :=
  ⟨fs0_init, F2_step0 η, F2_step1 η, F2_outside_funnel, F2_width_grows⟩

theorem F2_commit_not_sound (η : ℝ) : ¬ FallbackSound σU η D (commitFb D 2 (1 / 2)) := by
  intro hs
  have hv : σU.member 1 (curM D fs0) := by
    show |c fx0| ≤ 1
    rw [h_fx0]; norm_num
  rcases hs fs0 ⟨fx1, 1⟩ rfl with hR | hS
  · exact absurd (refStep_preserves hvenFunnelP.max_lawful hv hR).1 (not_le.mpr F2_outside_funnel)
  · have := congrArg St.x hS
    simp only [fs0] at this
    rw [fx1_eq, fx0] at this
    norm_num at this

end

end GlobalizationProofs.Example

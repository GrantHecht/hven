import GlobalizationProofs.Filter
import GlobalizationProofs.Funnel

/-!
# T3 / F3: when is "no trial is accepted" legitimate? The minimum step size, per strategy

W&B05 section 2.3 requires of any rule that sends the line search to restoration: (a) restoration
is not entered while the switching condition (9) holds for some `α ≤ α_{k,l}`, and (b) the
backtracking is finite. (18) is their rule. We prove (a) and (b) for (18), and that below (18) the
linear models (17) predict that neither half of (8) can hold. For the funnel, KLV24 Algorithm 4
switches to restoration "if α < α_min" but does not define α_min; we derive the funnel's analogue
from its own tests (10) and (12) and prove the corresponding statements. The two differ in
substance — see `funnelAlphaMin` and the README.
-/

namespace GlobalizationProofs

/-- If `0 < γ ≤ 1`, `0 < α` and `α < γ X`, then `α < X` (used to strip the safety factor γ_α). -/
theorem lt_of_lt_safety {γ α X : ℝ} (hγ0 : 0 < γ) (hγ1 : γ ≤ 1) (hα : 0 < α) (h : α < γ * X) :
    α < X := by
  rcases le_or_gt X 0 with hX | hX
  · exact absurd (lt_trans hα h) (not_lt.mpr (mul_nonpos_of_nonneg_of_nonpos hγ0.le hX))
  · exact lt_of_lt_of_le h (by nlinarith)

namespace FilterParams

variable (P : FilterParams)

/-- W&B05 (18), the minimal trial step size:
`α_min = γ_α · min{γ_θ, γ_f θ/(−gᵀd), δ θ^{s_θ}/(−gᵀd)^{s_f}}` if `gᵀd < 0`, else `γ_α γ_θ`.
Exact transcription, with `gd` the model slope of `LSData` (so it must be derived from the SAME
model the switching test uses — audit entry 29's remark). -/
noncomputable def alphaMin (γα θ gd : ℝ) : ℝ :=
  if gd < 0 then γα * min P.γθ (min (P.γφ * θ / (-gd)) (P.δ * θ ^ P.sθ / (-gd) ^ P.sφ))
  else γα * P.γθ

/-- On a descent model the switching condition (9) at step `α` reads `δ θ^{s_θ} < α (−gᵀd)^{s_f}`
(W&B05 (16)): `(−α gᵀd)^{s_f} α^{1−s_f} = α (−gᵀd)^{s_f}`. -/
theorem switching_iff (cur : Meas) (gd α : ℝ) (hα : 0 < α) (hg : gd < 0) :
    P.switching cur (α * gd) α ↔ P.δ * cur.θ ^ P.sθ < α * (-gd) ^ P.sφ := by
  have hneg : -(α * gd) = α * (-gd) := by ring
  have key : (-(α * gd)) ^ P.sφ * α ^ (1 - P.sφ) = α * (-gd) ^ P.sφ := by
    rw [hneg, Real.mul_rpow hα.le (by linarith), mul_comm (α ^ P.sφ), mul_assoc,
      ← Real.rpow_add hα, add_sub_cancel, Real.rpow_one, mul_comm]
  unfold switching
  rw [key]
  exact ⟨fun h => h.2, fun h => ⟨by nlinarith, h⟩⟩

/-- **T3 (α_min legitimacy, W&B05 section 2.3 requirement (a)).** Below `α_min` (18), the
switching condition (9) fails at the current trial step size and at every smaller one: entering
restoration there never skips a step size at which an f-type acceptance was still possible. -/
theorem alphaMin_no_switching {γα : ℝ} (hγα0 : 0 < γα) (hγα1 : γα ≤ 1) (cur : Meas) (gd α : ℝ)
    (hα : 0 < α) (hlt : α < P.alphaMin γα cur.θ gd) :
    ∀ α', 0 < α' → α' ≤ α → ¬ P.switching cur (α' * gd) α' := by
  intro α' hα' hle
  by_cases hg : gd < 0
  · rw [P.switching_iff cur gd α' hα' hg]
    have hpos : 0 < (-gd) ^ P.sφ := Real.rpow_pos_of_pos (by linarith) _
    have h1 : α < γα * (P.δ * cur.θ ^ P.sθ / (-gd) ^ P.sφ) := by
      refine lt_of_lt_of_le hlt ?_
      unfold alphaMin; simp only [hg, ↓reduceIte]
      exact mul_le_mul_of_nonneg_left (le_trans (min_le_right _ _) (min_le_right _ _)) hγα0.le
    have h2 := lt_of_lt_safety hγα0 hγα1 hα h1
    rw [lt_div_iff₀ hpos] at h2
    nlinarith
  · rintro ⟨hm, _⟩
    have : 0 ≤ α' * gd := mul_nonneg hα'.le (not_lt.mp hg)
    linarith

/-- **T3 (α_min and the linearized h-type test).** Below `α_min`, with `θ > 0`, the linear models
W&B05 (17a) `θ̃ = (1−α)θ` and (17b) `f̃ = φ + α gᵀd` satisfy neither (8a) nor (8b): the h-type test
is predicted to fail at every such step size. -/
theorem alphaMin_models_fail {γα : ℝ} (hγα0 : 0 < γα) (hγα1 : γα ≤ 1) (cur : Meas) (gd α : ℝ)
    (hα : 0 < α) (hθ : 0 < cur.θ) (hlt : α < P.alphaMin γα cur.θ gd) :
    ¬ ((1 - α) * cur.θ ≤ (1 - P.γθ) * cur.θ) ∧ ¬ (cur.φ + α * gd ≤ cur.φ - P.γφ * cur.θ) := by
  have hγθ : α < P.γθ := by
    refine lt_of_lt_safety hγα0 hγα1 hα (lt_of_lt_of_le hlt ?_)
    unfold alphaMin; split_ifs
    · exact mul_le_mul_of_nonneg_left (min_le_left _ _) hγα0.le
    · exact le_rfl
  refine ⟨fun h => by nlinarith, fun h => ?_⟩
  by_cases hg : gd < 0
  · have h1 : α < P.γφ * cur.θ / (-gd) := by
      refine lt_of_lt_safety hγα0 hγα1 hα (lt_of_lt_of_le hlt ?_)
      unfold alphaMin; simp only [hg, ↓reduceIte]
      exact mul_le_mul_of_nonneg_left (le_trans (min_le_right _ _) (min_le_left _ _)) hγα0.le
    rw [lt_div_iff₀ (by linarith)] at h1
    nlinarith
  · nlinarith [P.hγφ0, not_lt.mp hg]

/-- `α_min > 0` whenever `θ > 0` (W&B05 Remark 1). -/
theorem alphaMin_pos {γα : ℝ} (hγα0 : 0 < γα) (θ gd : ℝ) (hθ : 0 < θ) : 0 < P.alphaMin γα θ gd := by
  unfold alphaMin
  split_ifs with hg
  · have hgd : 0 < -gd := by linarith
    refine mul_pos hγα0 (lt_min P.hγθ0 (lt_min (div_pos (mul_pos P.hγφ0 hθ) hgd)
      (div_pos (mul_pos P.hδ (Real.rpow_pos_of_pos hθ _)) (Real.rpow_pos_of_pos hgd _))))
  · exact mul_pos hγα0 P.hγθ0

end FilterParams

/-- **T3 (finiteness, W&B05 section 2.3 requirement (b) / Remark 1).** Backtracking by a factor
`r ∈ (0,1)` from `α = 1` reaches any positive `α_min` after finitely many trials. -/
theorem backtracking_finite {r a : ℝ} (hr0 : 0 < r) (hr1 : r < 1) (ha : 0 < a) :
    ∃ l : ℕ, r ^ l < a := by
  have _ := hr0
  exact exists_pow_lt_of_lt_one ha hr1

namespace FunnelParams

variable (P : FunnelParams)

/-- The funnel's minimum step size for the LINEARIZED LINE-SEARCH MODEL `m(α) = α gᵀd` (KLV24
does not define α_min, and KLV24's own objective model (5b)/(6b) is quadratic,
`m(α) = α gᵀd + (α²/2) dᵀWd`; this threshold is derived from the linear model, not from KLV24's;
`funnelAlphaMin_no_switching_quad` and `quad_switching_negcurv` say what carries over).
Two thresholds: the switching condition (10) `δh² ≤ −α gᵀd` needs `α ≥ δh²/(−gᵀd)`
(only when `gᵀd < 0`; otherwise (10) never holds for `h > 0`), and the linearized sufficient
reduction (12), `(1−α)h ≤ βτ` (with W&B05 (17a)'s model `θ̃ = (1−α)θ`), needs
`α ≥ 1 − βτ/h`. With a safety factor `γ_α ∈ (0,1]`:
`α_min^funnel = γ_α · min{δh²/(−gᵀd), 1 − βτ/h}` (first term only if `gᵀd < 0`).
Unlike W&B05 (18) the h-type threshold is relative to the WIDTH `τ`, not to `h_k`; it is `≤ 0`
whenever `h_k ≤ βτ_k`. -/
noncomputable def funnelAlphaMin (γα h τ gd : ℝ) : ℝ :=
  if gd < 0 then γα * min (P.δ * h ^ 2 / (-gd)) (1 - P.β * τ / h) else γα * (1 - P.β * τ / h)

/-- **F3 (α_min legitimacy for the funnel).** Below the funnel's `α_min`, the switching condition
(10) fails at the trial step size and at every smaller one (for `h > 0`). -/
theorem funnelAlphaMin_no_switching {γα : ℝ} (hγα0 : 0 < γα) (hγα1 : γα ≤ 1) (cur : Meas)
    (τ gd α : ℝ) (hα : 0 < α) (hh : 0 < cur.θ) (hlt : α < P.funnelAlphaMin γα cur.θ τ gd) :
    ∀ α', 0 < α' → α' ≤ α → ¬ P.switching cur (α' * gd) α' := by
  intro α' hα' hle hsw
  unfold switching at hsw
  have hh2 : 0 < P.δ * cur.θ ^ 2 := mul_pos P.hδ (by positivity)
  by_cases hg : gd < 0
  · have h1 : α < P.δ * cur.θ ^ 2 / (-gd) := by
      refine lt_of_lt_safety hγα0 hγα1 hα (lt_of_lt_of_le hlt ?_)
      unfold funnelAlphaMin; simp only [hg, ↓reduceIte]
      exact mul_le_mul_of_nonneg_left (min_le_left _ _) hγα0.le
    rw [lt_div_iff₀ (by linarith)] at h1
    nlinarith
  · nlinarith [mul_nonneg hα'.le (not_lt.mp hg)]

/-- **F3 with KLV24's quadratic model, convex case.** If the model curvature is nonnegative,
`q = dᵀWd ≥ 0`, the quadratic switching test `δh² ≤ −(α gᵀd + (α²/2) q)` also fails below the
linearized `α_min`: the quadratic prediction is no larger than the linear one. -/
theorem funnelAlphaMin_no_switching_quad {γα : ℝ} (hγα0 : 0 < γα) (hγα1 : γα ≤ 1) (cur : Meas)
    (τ gd q α : ℝ) (hq : 0 ≤ q) (hα : 0 < α) (hh : 0 < cur.θ)
    (hlt : α < P.funnelAlphaMin γα cur.θ τ gd) :
    ∀ α', 0 < α' → α' ≤ α → ¬ P.switching cur (α' * gd + α' ^ 2 / 2 * q) α' := by
  intro α' hα' hle hsw
  apply P.funnelAlphaMin_no_switching hγα0 hγα1 cur τ gd α hα hh hlt α' hα' hle
  unfold switching at hsw ⊢
  nlinarith [mul_nonneg (sq_nonneg α') hq]

/-- **... and without convexity the linearized threshold says nothing.** For every `h > 0` and
every trial `α' > 0` there is a negative curvature `q` for which the quadratic switching test
holds at `α'` with `gᵀd = 0` — where the linear test never holds for `h > 0`. So a funnel α_min
for KLV24's quadratic model needs curvature information (a sign or a bound on `dᵀWd`). -/
theorem quad_switching_negcurv (cur : Meas) (α' : ℝ) (hα' : 0 < α') :
    ∃ q < 0, P.switching cur (α' * 0 + α' ^ 2 / 2 * q) α' := by
  refine ⟨-(2 * (P.δ * cur.θ ^ 2) / α' ^ 2) - 1, ?_, ?_⟩
  · have : 0 ≤ 2 * (P.δ * cur.θ ^ 2) / α' ^ 2 := by
      have := P.hδ; positivity
    linarith
  · unfold switching
    have hα2 : 0 < α' ^ 2 := by positivity
    have e : α' ^ 2 / 2 * (-(2 * (P.δ * cur.θ ^ 2) / α' ^ 2) - 1) =
        -(P.δ * cur.θ ^ 2) - α' ^ 2 / 2 := by field_simp
    rw [mul_zero, zero_add, e]
    nlinarith

/-- **F3 (α_min and the linearized funnel test).** Below the funnel's `α_min` (`h > 0`), the
linearized sufficient reduction (12), `(1−α)h ≤ βτ`, fails. -/
theorem funnelAlphaMin_model_fails {γα : ℝ} (hγα0 : 0 < γα) (hγα1 : γα ≤ 1) (cur : Meas)
    (τ gd α : ℝ) (hα : 0 < α) (hh : 0 < cur.θ) (hlt : α < P.funnelAlphaMin γα cur.θ τ gd) :
    ¬ ((1 - α) * cur.θ ≤ P.β * τ) := by
  have h1 : α < 1 - P.β * τ / cur.θ := by
    refine lt_of_lt_safety hγα0 hγα1 hα (lt_of_lt_of_le hlt ?_)
    unfold funnelAlphaMin; split_ifs
    · exact mul_le_mul_of_nonneg_left (min_le_right _ _) hγα0.le
    · exact le_rfl
  intro h
  have : P.β * τ / cur.θ < 1 - α := by linarith
  rw [div_lt_iff₀ hh] at this
  linarith

/-- **F3 (the structural difference).** When the current point is well inside the funnel
(`h_k ≤ βτ_k`), the funnel's `α_min` is non-positive: no trial step size is "too small" by the
linear models, so an `α_min` test alone never ends a failing backtracking loop there. A funnel
line search therefore needs an explicit floor or iteration cap whose exhaustion is handled by a
sound fallback (`FallbackSound`: a reference step — restoration is one — or an unchanged modelled
state, e.g. a stop or a hand-off to an outer loop) — never by a commit. The filter's `α_min` (18) is positive whenever `θ > 0`
(`FilterParams.alphaMin_pos`). -/
theorem funnelAlphaMin_nonpos_inside {γα : ℝ} (hγα0 : 0 < γα) (h τ gd : ℝ) (hh : 0 < h)
    (hin : h ≤ P.β * τ) : P.funnelAlphaMin γα h τ gd ≤ 0 := by
  have hthr : 1 - P.β * τ / h ≤ 0 := by
    rw [sub_nonpos, le_div_iff₀ hh]; linarith
  unfold funnelAlphaMin
  split_ifs
  · exact mul_nonpos_of_nonneg_of_nonpos hγα0.le (le_trans (min_le_right _ _) hthr)
  · exact mul_nonpos_of_nonneg_of_nonpos hγα0.le hthr

end FunnelParams

end GlobalizationProofs

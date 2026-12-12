import Mathlib

/-!
# T4: the model-consistency bound with hven's Lagrangian model (W&B05 Lemma 3, (27b))

W&B05's switching/Armijo model is `m_k(α) = α g_kᵀd_k` (10), with `g = ∇φ` in the barrier setting
(section 4.3), and Lemma 3 (27b) bounds its error by `C_f α² ‖d_k‖²`. hven's line search uses the
slope `g_kᵀd_k + λ_kᵀ(A_kᵀd_k)`, which by the Newton linearization `A_kᵀd_k = −c_k` (W&B05 (3)) is
`g_kᵀd_k − λ_kᵀc_k`: the linear part of W&B05 (56), the Lagrangian model at FIXED multipliers
(audit entry 30, Appendix A.2). This file works at the abstract level: the true-model error `E`
is a real function of `α`, `λ` and `c` are finite vectors.

Proved:
* `lagr_error_bound`: the Lagrangian model's error is at most the true-model error plus
  `α |λᵀc|`;
* `holder_l1`: `|λᵀc| ≤ Λ ‖c‖₁` when `‖λ‖∞ ≤ Λ` (θ is the ℓ1 norm in hven);
* `T4_bounded_multipliers`: with (27b) for the true model and `‖λ_k‖∞ ≤ Λ`, the Lagrangian model
  satisfies `|err| ≤ C α² ‖d‖² + Λ α θ_k` — (27b) plus a first-order term proportional to θ_k;
* `T4_27b_fails`: (27b) itself (an O(α²) bound for small α) holds for the Lagrangian model only if
  `λᵀc = 0` — so W&B05 Lemma 3 fails as stated whenever the iterate is infeasible and the
  multipliers do not annihilate `c`;
* `T4_lemma1`: the Lagrangian model obeys W&B05 Lemma 1's `|m(α)| ≤ M α` with
  `M = M_g + Λ θ_max` under bounded multipliers (θ_k < θ_max is T1 (iv));
* `T4_lemma4`: at feasible points (`c = 0`) the two models agree (W&B05 Lemma 4's setting).
Stated, not proved: the convergence claim at the end of this file.
-/

namespace GlobalizationProofs

open Finset

/-- The ℓ1-ℓ∞ Hölder inequality: `|∑ λ_i c_i| ≤ Λ ∑ |c_i|` when every `|λ_i| ≤ Λ`. -/
theorem holder_l1 {m : ℕ} (lam c : Fin m → ℝ) {Λ : ℝ} (hΛ : ∀ i, |lam i| ≤ Λ) :
    |∑ i, lam i * c i| ≤ Λ * ∑ i, |c i| := by
  calc |∑ i, lam i * c i| ≤ ∑ i, |lam i * c i| := abs_sum_le_sum_abs _ _
    _ ≤ ∑ i, Λ * |c i| := by
        refine sum_le_sum fun i _ => ?_
        rw [abs_mul]; exact mul_le_mul_of_nonneg_right (hΛ i) (abs_nonneg _)
    _ = Λ * ∑ i, |c i| := by rw [mul_sum]

/-- The Lagrangian model's error. If `Δφ(α) − α s = E(α)` for the true slope `s = gᵀd`, then with
the Lagrangian slope `s − e` (`e = λᵀc`), `|Δφ(α) − α (s − e)| ≤ |E(α)| + α |e|` for `α ≥ 0`. -/
theorem lagr_error_bound (dφ s e E α : ℝ) (hα : 0 ≤ α) (hE : dφ - α * s = E) :
    |dφ - α * (s - e)| ≤ |E| + α * |e| := by
  have : dφ - α * (s - e) = E + α * e := by rw [← hE]; ring
  rw [this]
  calc |E + α * e| ≤ |E| + |α * e| := abs_add_le _ _
    _ = |E| + α * |e| := by rw [abs_mul, abs_of_nonneg hα]

/-- **T4 (with the boundedness hypothesis explicit).** Suppose W&B05 (27b) holds for the true
barrier model, `|φ(x+αd) − φ(x) − α gᵀd| ≤ C α² ‖d‖²`, and the multipliers are bounded,
`‖λ‖∞ ≤ Λ`. Then for hven's Lagrangian model `α (gᵀd − λᵀc)`:
`|φ(x+αd) − φ(x) − α (gᵀd − λᵀc)| ≤ C α² ‖d‖² + Λ α ‖c‖₁`. -/
theorem T4_bounded_multipliers {m : ℕ} (lam c : Fin m → ℝ) {Λ C dnorm dφ s α : ℝ} (hα : 0 ≤ α)
    (hΛ : ∀ i, |lam i| ≤ Λ) (h27b : |dφ - α * s| ≤ C * α ^ 2 * dnorm ^ 2) :
    |dφ - α * (s - ∑ i, lam i * c i)| ≤ C * α ^ 2 * dnorm ^ 2 + Λ * α * ∑ i, |c i| := by
  have h1 := lagr_error_bound dφ s (∑ i, lam i * c i) (dφ - α * s) α hα rfl
  have h2 := holder_l1 lam c hΛ
  have h3 : α * |∑ i, lam i * c i| ≤ α * (Λ * ∑ i, |c i|) := mul_le_mul_of_nonneg_left h2 hα
  linarith

/-- **T4 (27b fails for the Lagrangian model).** If the true-model error is `O(α²)` and the
Lagrangian-model error is `O(α²)` on `(0, 1]`, then `λᵀc = 0`. Equivalently: at an infeasible
iterate with `λᵀc ≠ 0`, no constant makes W&B05 (27b) hold for hven's model; its error is first
order in `α`. -/
theorem T4_27b_fails {E : ℝ → ℝ} {e C C' : ℝ}
    (hE : ∀ α, 0 < α → α ≤ 1 → |E α| ≤ C * α ^ 2)
    (hL : ∀ α, 0 < α → α ≤ 1 → |E α + α * e| ≤ C' * α ^ 2) : e = 0 := by
  by_contra hne
  have he : 0 < |e| := abs_pos.mpr hne
  have hC : 0 ≤ C := by have := hE 1 one_pos le_rfl; nlinarith [abs_nonneg (E 1)]
  have hC' : 0 ≤ C' := by have := hL 1 one_pos le_rfl; nlinarith [abs_nonneg (E 1 + 1 * e)]
  set K := C + C' + 1 with hK
  have hKpos : 0 < K := by linarith
  set α := min 1 (|e| / (2 * K)) with hαdef
  have hα0 : 0 < α := lt_min one_pos (div_pos he (by linarith))
  have hα1 : α ≤ 1 := min_le_left _ _
  have hαe : α ≤ |e| / (2 * K) := min_le_right _ _
  -- α|e| = |(E α + α e) − E α| ≤ (C + C') α²
  have hdiff : α * |e| ≤ (C + C') * α ^ 2 := by
    have h1 := hE α hα0 hα1
    have h2 := hL α hα0 hα1
    have : |α * e| ≤ |E α + α * e| + |E α| := by
      calc |α * e| = |(E α + α * e) - E α| := by ring_nf
        _ ≤ |E α + α * e| + |E α| := abs_sub _ _
    rw [abs_mul, abs_of_pos hα0] at this
    linarith
  have h3 : |e| ≤ (C + C') * α := by
    have : α * |e| ≤ α * ((C + C') * α) := by nlinarith
    exact le_of_mul_le_mul_left this hα0
  have h4 : (C + C') * α ≤ K * α := by nlinarith
  have h5 : K * α ≤ |e| / 2 := by
    calc K * α ≤ K * (|e| / (2 * K)) := mul_le_mul_of_nonneg_left hαe hKpos.le
      _ = |e| / 2 := by field_simp
  linarith

/-- **T4 (W&B05 Lemma 1 for the Lagrangian model).** If `|gᵀd| ≤ M_g`, `‖λ‖∞ ≤ Λ` and
`‖c‖₁ ≤ θ_max`, then `|α (gᵀd − λᵀc)| ≤ (M_g + Λ θ_max) α` for `α ≥ 0`. -/
theorem T4_lemma1 {m : ℕ} (lam c : Fin m → ℝ) {Λ Mg θmax s α : ℝ} (hα : 0 ≤ α)
    (hΛ : ∀ i, |lam i| ≤ Λ) (hs : |s| ≤ Mg) (hθ : ∑ i, |c i| ≤ θmax) (hΛ0 : 0 ≤ Λ) :
    |α * (s - ∑ i, lam i * c i)| ≤ (Mg + Λ * θmax) * α := by
  have h2 := holder_l1 lam c hΛ
  have h3 : Λ * ∑ i, |c i| ≤ Λ * θmax := mul_le_mul_of_nonneg_left hθ hΛ0
  rw [abs_mul, abs_of_nonneg hα]
  have : |s - ∑ i, lam i * c i| ≤ Mg + Λ * θmax := by
    calc |s - ∑ i, lam i * c i| ≤ |s| + |∑ i, lam i * c i| := abs_sub _ _
      _ ≤ Mg + Λ * θmax := by linarith
  nlinarith

/-- **T4 (W&B05 Lemma 4's setting).** At a feasible point (`c = 0`) the Lagrangian slope equals
the true slope, so (28) carries over unchanged. -/
theorem T4_lemma4 {m : ℕ} (lam c : Fin m → ℝ) (hc : ∀ i, c i = 0) (s : ℝ) :
    s - ∑ i, lam i * c i = s := by
  simp [hc]

/-! ## Stated, not proved

The audit's claim (A.3, entry 30) is that, under uniformly bounded multipliers, W&B05's global
convergence analysis survives hven's Lagrangian model with changed constants. The theorems above
prove the per-iterate inequalities that claim rests on. The claim itself — W&B05 Algorithm I
(barrier version, section 4.3, Assumptions B) with the model `α (g_kᵀd_k − λ_kᵀc_k)` and the
measure `φ_μ`, plus `sup_k ‖λ_k‖∞ < ∞`, still yields `θ(x_k) → 0` and `liminf χ(x_k) = 0`
(Theorems 1–2) — is NOT formalized here; its proof obligations are listed in the README. -/

end GlobalizationProofs

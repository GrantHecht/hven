import QpKernelProofs.VecNorm

/-!
# 10c. BRIDGE-1/2: from the basis to `σ_min(A_W)` (T-R2 r5 §7; PO-BRIDGE)

Exact statements, formalized as the design states them. `σ_min` of a full-row-rank `w × n` working
matrix is `min_{‖y‖=1} ‖A_Wᵀy‖`, so `σ ≤ σ_min(A_W)` is encoded as `σ‖y‖ ≤ ‖A_Wᵀy‖` for all `y`. The
working matrix is given in its block form after the column permutation, and `A_Wᵀy` is written out
block by block (Euclidean norms, `vn`).
-/

namespace QpKernelProofs

open Matrix

set_option linter.unusedSectionVars false

/-- **BRIDGE-1** (T-R2 r5 §7): with `A_W = [B_W S_W]` after a column permutation,
`σ_min(A_W) ≥ σ_min(B_W)`: `‖A_Wᵀy‖² = ‖B_Wᵀy‖² + ‖S_Wᵀy‖² ≥ σ²‖y‖²`. Proved (statement under
review). -/
theorem bridge1 {w k : Type*} [Fintype w] [Fintype k] (B : Matrix w w ℝ) (S : Matrix w k ℝ)
    {σ : ℝ} (hB : ∀ y, σ * vn y ≤ vn (Bᵀ *ᵥ y)) (y : w → ℝ) :
    σ * vn y ≤ √(vn (Bᵀ *ᵥ y) ^ 2 + vn (Sᵀ *ᵥ y) ^ 2) := by
  calc σ * vn y ≤ vn (Bᵀ *ᵥ y) := hB y
    _ = √(vn (Bᵀ *ᵥ y) ^ 2) := (Real.sqrt_sq (vn_nonneg _)).symm
    _ ≤ _ := Real.sqrt_le_sqrt (by nlinarith [sq_nonneg (vn (Sᵀ *ᵥ y))])

/-- The scalar core of BRIDGE-2: with `a = ‖y₁‖`, `b = ‖y₂‖` and `c ≥ b − νa`, `c ≥ 0`:
`σ²/(1 + σ² + ν²)·(a² + b²) ≤ σ²a² + c²`. -/
theorem bridge2_scalar {σ ν a b c : ℝ} (hb : 0 ≤ b) (hc : b - ν * a ≤ c) :
    σ ^ 2 / (1 + σ ^ 2 + ν ^ 2) * (a ^ 2 + b ^ 2) ≤ σ ^ 2 * a ^ 2 + c ^ 2 := by
  have hD : 0 < 1 + σ ^ 2 + ν ^ 2 := by positivity
  rw [div_mul_eq_mul_div, div_le_iff₀ hD]
  rcases le_or_gt b (ν * a) with h | h
  · -- b ≤ νa: b² ≤ ν²a²
    have hb2 : b ^ 2 ≤ ν ^ 2 * a ^ 2 := by
      have := pow_le_pow_left₀ hb h 2; nlinarith
    nlinarith [sq_nonneg σ, sq_nonneg c, mul_nonneg (sq_nonneg σ) (sq_nonneg a),
      mul_nonneg (sq_nonneg σ) (sq_nonneg c)]
  · -- c ≥ b − νa > 0: the 2×2 form [[σ² + ν² − λ, −ν], [−ν, 1 − λ]] is PSD
    have hc2 : (b - ν * a) ^ 2 ≤ c ^ 2 := pow_le_pow_left₀ (by linarith) hc 2
    have key : σ ^ 2 * (a ^ 2 + b ^ 2) ≤ (σ ^ 2 * a ^ 2 + (b - ν * a) ^ 2) * (1 + σ ^ 2 + ν ^ 2) := by
      nlinarith [sq_nonneg (σ ^ 2 * a), sq_nonneg (ν * b + (σ ^ 2 + ν ^ 2) * a - ν * (ν * a)),
        sq_nonneg (σ * b - σ * ν * a), sq_nonneg (σ ^ 2 * a - ν * b + ν ^ 2 * a),
        sq_nonneg (ν * (b - ν * a) - σ ^ 2 * a), mul_nonneg (sq_nonneg σ) (sq_nonneg a)]
    nlinarith [mul_le_mul_of_nonneg_right hc2 hD.le]

/-- **BRIDGE-2** (T-R2 r5 §7, slack form, mode A): for `A_W = [B S N; 0 0 I]` (after a column
permutation; `B` the `m × m` basis, `N` the nonbasic columns, the identity block the bounds), with
`σ ≤ σ_min(B)` and `ν ≥ ‖N‖₂`: `σ_min(A_W) ≥ σ/√(1 + σ² + ν²)`, i.e. for all `y = (y₁, y₂)`,
`σ/√(1 + σ² + ν²)·‖y‖ ≤ ‖A_Wᵀy‖` with `‖A_Wᵀy‖² = ‖Bᵀy₁‖² + ‖Sᵀy₁‖² + ‖Nᵀy₁ + y₂‖²`. TRUE as
written (the review's verdict confirmed). Proved (statement under review). -/
theorem bridge2 {m k l : Type*} [Fintype m] [Fintype k] [Fintype l] (B : Matrix m m ℝ)
    (S : Matrix m k ℝ) (N : Matrix m l ℝ) {σ ν : ℝ} (hσ : 0 ≤ σ)
    (hB : ∀ y, σ * vn y ≤ vn (Bᵀ *ᵥ y)) (hN : ∀ y, vn (Nᵀ *ᵥ y) ≤ ν * vn y)
    (y₁ : m → ℝ) (y₂ : l → ℝ) :
    σ / √(1 + σ ^ 2 + ν ^ 2) * √(vn y₁ ^ 2 + vn y₂ ^ 2) ≤
      √(vn (Bᵀ *ᵥ y₁) ^ 2 + vn (Sᵀ *ᵥ y₁) ^ 2 + vn (Nᵀ *ᵥ y₁ + y₂) ^ 2) := by
  set a := vn y₁
  set b := vn y₂
  set c := vn (Nᵀ *ᵥ y₁ + y₂)
  have hc : b - ν * a ≤ c := by
    have h1 : vn y₂ ≤ vn (Nᵀ *ᵥ y₁ + y₂) + vn (Nᵀ *ᵥ y₁) := by
      have := vn_sub_le (Nᵀ *ᵥ y₁ + y₂) (Nᵀ *ᵥ y₁)
      rwa [add_sub_cancel_left] at this
    linarith [hN y₁]
  have hsc := bridge2_scalar (σ := σ) (vn_nonneg y₂) hc
  have hBy : σ ^ 2 * a ^ 2 ≤ vn (Bᵀ *ᵥ y₁) ^ 2 := by
    rw [← mul_pow]; exact pow_le_pow_left₀ (mul_nonneg hσ (vn_nonneg _)) (hB y₁) 2
  have hD : 0 < 1 + σ ^ 2 + ν ^ 2 := by positivity
  set X := vn (Bᵀ *ᵥ y₁) ^ 2 + vn (Sᵀ *ᵥ y₁) ^ 2 + c ^ 2
  have hX : σ ^ 2 * (a ^ 2 + b ^ 2) ≤ X * (1 + σ ^ 2 + ν ^ 2) := by
    have h1 := mul_le_mul_of_nonneg_right hsc hD.le
    rw [div_mul_eq_mul_div, div_mul_cancel₀ _ hD.ne'] at h1
    have h2 : σ ^ 2 * a ^ 2 + c ^ 2 ≤ X := by
      simp only [X]; nlinarith [sq_nonneg (vn (Sᵀ *ᵥ y₁))]
    nlinarith [mul_le_mul_of_nonneg_right h2 hD.le]
  rw [div_mul_eq_mul_div, div_le_iff₀ (Real.sqrt_pos.mpr hD),
    ← Real.sqrt_mul (by positivity : (0 : ℝ) ≤ X)]
  rw [show σ * √(a ^ 2 + b ^ 2) = √(σ ^ 2 * (a ^ 2 + b ^ 2)) by
    rw [Real.sqrt_mul (sq_nonneg σ), Real.sqrt_sq hσ]]
  exact Real.sqrt_le_sqrt hX

/-- **BRIDGE-2, monotonicity** (T-R2 r5 §7): `σ ↦ σ/√(1 + σ² + ν²)` is nondecreasing on `σ ≥ 0`, so a
lower bound `σ_lo ≤ σ_min(B)` may be substituted for `σ`. -/
theorem bridge2_mono {σ' σ ν : ℝ} (h0 : 0 ≤ σ') (h : σ' ≤ σ) :
    σ' / √(1 + σ' ^ 2 + ν ^ 2) ≤ σ / √(1 + σ ^ 2 + ν ^ 2) := by
  have hD' : 0 < √(1 + σ' ^ 2 + ν ^ 2) := Real.sqrt_pos.mpr (by positivity)
  have hD : 0 < √(1 + σ ^ 2 + ν ^ 2) := Real.sqrt_pos.mpr (by positivity)
  rw [div_le_div_iff₀ hD' hD]
  have hσ : 0 ≤ σ := h0.trans h
  have lhs : σ' * √(1 + σ ^ 2 + ν ^ 2) = √(σ' ^ 2 * (1 + σ ^ 2 + ν ^ 2)) := by
    rw [Real.sqrt_mul (sq_nonneg _), Real.sqrt_sq h0]
  have rhs : σ * √(1 + σ' ^ 2 + ν ^ 2) = √(σ ^ 2 * (1 + σ' ^ 2 + ν ^ 2)) := by
    rw [Real.sqrt_mul (sq_nonneg _), Real.sqrt_sq hσ]
  rw [lhs, rhs]
  apply Real.sqrt_le_sqrt
  have : σ' ^ 2 ≤ σ ^ 2 := pow_le_pow_left₀ h0 h 2
  nlinarith [sq_nonneg ν]

end QpKernelProofs

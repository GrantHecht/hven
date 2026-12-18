import QpKernelProofs.FpSigma

/-!
# Round-5 proof obligations (r5-proof-obligations.md, B1–B3): the selected obligations

* **PO-RANK-NEED** (r5 PO B1; T-R2 r5 §1.2): `rank_need_counterexample_vacuous`,
  `rank_need_counterexample` (rank-deficient `A_P`: positive curvature on admissible null vectors
  does not give `H ≻ 0` on `null(A_P)`), and `rank_need_perturbation` (the Frobenius-norm form of
  `‖ẐᵀHẐ − ZᵀHZ‖ ≤ ‖H‖e(2‖Z‖ + e)`; the `σ_min(A_P) ≥ σ_lo > 0` hypothesis of the statement is NOT
  needed for this inequality — it is what bounds `e`).
-/

namespace QpKernelProofs

open Matrix

set_option linter.unusedSectionVars false

/-! ## PO-RANK-NEED -/

/-- `H` is positive definite on `null(A)`. -/
def PDOnNull {k n : Type*} [Fintype n] (A : Matrix k n ℝ) (H : Matrix n n ℝ) : Prop :=
  ∀ p, A *ᵥ p = 0 → p ≠ 0 → 0 < p ⬝ᵥ (H *ᵥ p)

/-- `ZᵀHZ ≻ 0` for the `m` columns of `Z`. -/
def PDReduced {n m : Type*} [Fintype n] [Fintype m] (Z : Matrix n m ℝ) (H : Matrix n n ℝ) : Prop :=
  ∀ v, v ≠ 0 → 0 < v ⬝ᵥ ((Zᵀ * H * Z) *ᵥ v)

/-- **PO-RANK-NEED, two variables** (T-R2 r5 §1.2 (i)): `A_P` has the two equal rows `e₁ᵀ`
(`|P| = 2`, rank 1), so `n − |P| = 0` and the only admissible `Z` is empty; `ZᵀHZ ≻ 0` holds
vacuously, yet `H = diag(0, −1)` is not positive definite on `null(A_P) = span(e₂)`. -/
theorem rank_need_counterexample_vacuous :
    let A : Matrix (Fin 2) (Fin 2) ℝ := !![1, 0; 1, 0]
    let H : Matrix (Fin 2) (Fin 2) ℝ := !![0, 0; 0, -1]
    (∀ Z : Matrix (Fin 2) (Fin 0) ℝ, A * Z = 0 → PDReduced Z H) ∧ ¬ PDOnNull A H := by
  intro A H
  refine ⟨fun Z _ v hv => absurd (funext fun i => i.elim0) hv, fun h => ?_⟩
  have := h ![0, 1] (by ext i; fin_cases i <;> simp [A]) (by
    intro h0; have := congrFun h0 1; simp at this)
  simp [H, dotProduct, Fin.sum_univ_two] at this
  linarith

/-- **PO-RANK-NEED, a non-vacuous instance**: `n = 3`, `A_P` = two equal rows `e₁ᵀ` (rank 1 < 2), so
`n − |P| = 1`; the null vector `z = e₂` has `zᵀHz = 1 > 0`, yet `H = diag(0, 1, −1)` is not positive
definite on `null(A_P) = span(e₂, e₃)`: the implication fails. Proved (statement under review). -/
theorem rank_need_counterexample :
    let A : Matrix (Fin 2) (Fin 3) ℝ := !![1, 0, 0; 1, 0, 0]
    let H : Matrix (Fin 3) (Fin 3) ℝ := !![0, 0, 0; 0, 1, 0; 0, 0, -1]
    let Z : Matrix (Fin 3) (Fin 1) ℝ := !![0; 1; 0]
    A * Z = 0 ∧ PDReduced Z H ∧ ¬ PDOnNull A H := by
  intro A H Z
  refine ⟨by ext i j; fin_cases i <;> fin_cases j <;> simp [A, Z, Matrix.mul_apply, Fin.sum_univ_three],
    fun v hv => ?_, fun h => ?_⟩
  · have hv0 : v 0 ≠ 0 := fun h0 => hv (funext fun i => by fin_cases i; exact h0)
    have : v ⬝ᵥ ((Zᵀ * H * Z) *ᵥ v) = v 0 * v 0 := by
      simp [Z, H, dotProduct, Matrix.mulVec, Matrix.mul_apply, Fin.sum_univ_three]
    rw [this]; exact mul_self_pos.mpr hv0
  · have := h ![0, 0, 1] (by ext i; fin_cases i <;> simp [A, Matrix.mulVec, dotProduct,
      Fin.sum_univ_three]) (by intro h0; have := congrFun h0 2; simp at this)
    simp [H, dotProduct, Matrix.mulVec, Fin.sum_univ_three] at this
    linarith

/-- `‖AB‖_F ≤ ‖A‖_F‖B‖_F`. -/
theorem frob_mul_le {n k m : Type*} [Fintype n] [Fintype k] [Fintype m] (A : Matrix n k ℝ)
    (B : Matrix k m ℝ) : frob (A * B) ≤ frob A * frob B := by
  refine le_trans ?_ (FPModel.frob_absmul_le A B)
  apply Real.sqrt_le_sqrt
  simp only [frobSq, Matrix.mul_apply, Matrix.of_apply]
  refine Finset.sum_le_sum fun i _ => Finset.sum_le_sum fun l _ => ?_
  have h := Finset.abs_sum_le_sum_abs (fun j => A i j * B j l) Finset.univ
  rw [← sq_abs]
  exact pow_le_pow_left₀ (abs_nonneg _) h 2

/-- **PO-RANK-NEED, the perturbation bound** (T-R2 r5 §1.2 (ii)), Frobenius norm: for any `Z`,
`Ẑ` with `‖Ẑ − Z‖_F ≤ e`, `‖ẐᵀHẐ − ZᵀHZ‖_F ≤ ‖H‖_F·e·(2‖Z‖_F + e)`. No rank hypothesis is used.
Proved (statement under review). -/
theorem rank_need_perturbation {n m : Type*} [Fintype n] [Fintype m] (H : Matrix n n ℝ)
    (Z Zh : Matrix n m ℝ) {e : ℝ} (he : frob (Zh - Z) ≤ e) :
    frob (Zhᵀ * H * Zh - Zᵀ * H * Z) ≤ frob H * e * (2 * frob Z + e) := by
  set D := Zh - Z
  have hZh : Zh = Z + D := by simp [D]
  have hexp : Zhᵀ * H * Zh - Zᵀ * H * Z = Dᵀ * H * Z + Zᵀ * H * D + Dᵀ * H * D := by
    rw [hZh, transpose_add]
    simp only [Matrix.add_mul, Matrix.mul_add]
    abel
  have hD : frob Dᵀ = frob D := FPModel.frob_transpose D
  have hZ : frob Zᵀ = frob Z := FPModel.frob_transpose Z
  have hD0 := frob_nonneg D
  have hH0 := frob_nonneg H
  have hZ0 := frob_nonneg Z
  have t1 : frob (Dᵀ * H * Z) ≤ frob D * frob H * frob Z :=
    (frob_mul_le _ _).trans (mul_le_mul_of_nonneg_right ((frob_mul_le _ _).trans (by rw [hD]))
      hZ0)
  have t2 : frob (Zᵀ * H * D) ≤ frob Z * frob H * frob D :=
    (frob_mul_le _ _).trans (mul_le_mul_of_nonneg_right ((frob_mul_le _ _).trans (by rw [hZ]))
      hD0)
  have t3 : frob (Dᵀ * H * D) ≤ frob D * frob H * frob D :=
    (frob_mul_le _ _).trans (mul_le_mul_of_nonneg_right ((frob_mul_le _ _).trans (by rw [hD]))
      hD0)
  rw [hexp]
  have hsum : frob (Dᵀ * H * Z + Zᵀ * H * D + Dᵀ * H * D) ≤
      frob (Dᵀ * H * Z) + frob (Zᵀ * H * D) + frob (Dᵀ * H * D) := by
    have h1 := FPModel.frob_add_le (Dᵀ * H * Z + Zᵀ * H * D) (Dᵀ * H * D)
    have h2 := FPModel.frob_add_le (Dᵀ * H * Z) (Zᵀ * H * D)
    linarith
  have he0 : 0 ≤ e := hD0.trans he
  calc frob (Dᵀ * H * Z + Zᵀ * H * D + Dᵀ * H * D)
      ≤ frob (Dᵀ * H * Z) + frob (Zᵀ * H * D) + frob (Dᵀ * H * D) := hsum
    _ ≤ frob H * frob D * (2 * frob Z + frob D) := by nlinarith
    _ ≤ frob H * e * (2 * frob Z + e) := by
        have := mul_le_mul_of_nonneg_left he hH0
        nlinarith [mul_nonneg hH0 hZ0]

end QpKernelProofs

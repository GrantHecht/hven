import QpKernelProofs.FpModel
import QpKernelProofs.Transitions

/-!
# Group 14k. CONG-FP (PO-1(a)): the executable mode-A swap curvature bound

PO-1(a) (r5 proof obligations): given computed `π̂_p`, `ŷ = fl(Sᵀπ̂_p)`, residual bound
`ρ_π ≥ ‖Bᵀπ̂_p − e_p‖`, `β ≥ ‖B⁻¹‖₂`, `ν_S ≥ ‖S‖₂`, with `e_y := ν_S·β·ρ_π + E_dot`, a computed
`λ′_lo` from `λ_lo` and the readings is a lower bound of Theorem CONG/MS78(22)'s
`λ′ = λ/(1 + ‖y + e_q‖)²` (exact core `swap_lambda`, `Transitions.lean`).

The transcription follows the lead's general rules (2026-12-14), which are binding on every FP
procedure: the design text's single division by the up-rounded square `(·)²up` is replaced by
SEQUENTIAL down-rounded division by the up-rounded denominator `D := 1 +up (‖ŷ + e_q‖_hi +up e_y)`
(rule (i): no bound is ever divided by a rounded product of bounds), so
`λ′_lo := (λ_lo /dn D) /dn D`.

Split as elsewhere: `cong_err` proves the `ν_S·β·ρ_π` propagation piece of `e_y` exactly
(`‖Sᵀπ_p − Sᵀπ̂_p‖ ≤ ν_S·β·ρ_π`); the main theorem takes the TOTAL error `‖y − ŷ‖ ≤ e_y`
(propagation plus the `fl`-dot `E_dot` term) as one hypothesis — the per-component BK-DOT
aggregation is the same `dotFl_err`/`eDot` pattern proved in groups 9, 14b and 14i and is not
repeated here. ADDED HYPOTHESIS `0 ≤ λ_lo`: the exact core requires `0 ≤ λ`, and a negative
computed `λ_lo` divided by a LARGER denominator would move the quotient the wrong way — a
`λ_lo < 0` reading must be refused, not converted. As everywhere in groups 9–14, the theorems
cover executions in which no floating-point operation overflows.
-/

namespace QpKernelProofs

open Matrix

set_option linter.unusedSectionVars false

/-- The `ν_S·β·ρ_π` propagation piece of `e_y`: with `π_p := B⁻ᵀe_p` the true dual direction and
`π̂_p` any computed one, `‖Sᵀπ_p − Sᵀπ̂_p‖ ≤ ν_S·(β·ρ_π)`. Proved (statement under review). -/
theorem cong_err {m' k : Type*} [Fintype m'] [Fintype k] [DecidableEq m']
    (S : Matrix m' k ℝ) (B : Matrix m' m' ℝ) (hB : IsUnit B.det) (p : m') (πh : m' → ℝ)
    {νS β ρπ : ℝ} (hνS0 : 0 ≤ νS) (hβ0 : 0 ≤ β)
    (hνS : ∀ v, vn (Sᵀ *ᵥ v) ≤ νS * vn v)
    (hβ : ∀ v, vn (B⁻¹ᵀ *ᵥ v) ≤ β * vn v)
    (hρ : vn (Bᵀ *ᵥ πh - Pi.single p 1) ≤ ρπ) :
    vn (Sᵀ *ᵥ (B⁻¹ᵀ *ᵥ Pi.single p 1) - Sᵀ *ᵥ πh) ≤ νS * (β * ρπ) := by
  have hBt : IsUnit Bᵀ.det := by rwa [Matrix.det_transpose]
  have hπ : B⁻¹ᵀ *ᵥ Pi.single p 1 - πh = B⁻¹ᵀ *ᵥ (Pi.single p 1 - Bᵀ *ᵥ πh) := by
    rw [mulVec_sub]
    congr 1
    rw [Matrix.transpose_nonsing_inv, mulVec_mulVec, nonsing_inv_mul _ hBt, one_mulVec]
  have h1 : Sᵀ *ᵥ (B⁻¹ᵀ *ᵥ Pi.single p 1) - Sᵀ *ᵥ πh =
      Sᵀ *ᵥ (B⁻¹ᵀ *ᵥ (Pi.single p 1 - Bᵀ *ᵥ πh)) := by
    rw [← mulVec_sub, hπ]
  rw [h1]
  have h2 := hνS (B⁻¹ᵀ *ᵥ (Pi.single p 1 - Bᵀ *ᵥ πh))
  have h3 := hβ (Pi.single p 1 - Bᵀ *ᵥ πh)
  have h4 : vn (Pi.single p 1 - Bᵀ *ᵥ πh) ≤ ρπ := by
    rw [← vn_neg, neg_sub]
    exact hρ
  calc vn (Sᵀ *ᵥ (B⁻¹ᵀ *ᵥ (Pi.single p 1 - Bᵀ *ᵥ πh)))
      ≤ νS * vn (B⁻¹ᵀ *ᵥ (Pi.single p 1 - Bᵀ *ᵥ πh)) := h2
    _ ≤ νS * (β * vn (Pi.single p 1 - Bᵀ *ᵥ πh)) :=
        mul_le_mul_of_nonneg_left h3 hνS0
    _ ≤ νS * (β * ρπ) := by
        have h5 : β * vn (Pi.single p 1 - Bᵀ *ᵥ πh) ≤ β * ρπ :=
          mul_le_mul_of_nonneg_left h4 hβ0
        exact mul_le_mul_of_nonneg_left h5 hνS0

namespace FPModel

variable (M : FPModel)

/-- The ruled CONG-FP denominator `D := 1 +up (‖ŷ + e_q‖_hi +up e_y)` and value
`λ′_lo := (λ_lo /dn D) /dn D` (sequential division, rule (i)). -/
noncomputable def congLam (lamlo zhi ey : ℝ) : ℝ :=
  M.divDn (M.divDn lamlo (M.addUp 1 (M.addUp zhi ey))) (M.addUp 1 (M.addUp zhi ey))

/-- **CONG-FP, the scalar bound**: on valid readings (`λ_lo ≤ λ` with the ADDED `0 ≤ λ_lo`,
`‖y − ŷ‖ ≤ e_y`, `‖ŷ + e_q‖ ≤ z_hi`), the computed `λ′_lo` is a lower bound of the exact
`λ/(1 + ‖y + e_q‖)²`. Proved (statement under review). -/
theorem congLam_le {k : Type*} [Fintype k] [DecidableEq k] {lam lamlo : ℝ}
    (hlam0 : 0 ≤ lamlo) (hlamle : lamlo ≤ lam) (y yh : k → ℝ) (q : k)
    {ey zhi : ℝ} (hey : vn (y - yh) ≤ ey) (hz : vn (yh + Pi.single q 1) ≤ zhi) :
    M.congLam lamlo zhi ey ≤ lam / (1 + vn (y + Pi.single q 1)) ^ 2 := by
  set D := M.addUp 1 (M.addUp zhi ey) with hD_def
  set Dex := 1 + vn (y + Pi.single q 1) with hDex_def
  have hDex0 : 0 < Dex := by
    rw [hDex_def]
    linarith [vn_nonneg (y + Pi.single q 1)]
  have hDexD : Dex ≤ D := by
    have h1 : y + Pi.single q 1 = (yh + Pi.single q 1) + (y - yh) := by abel
    have h2 : vn (y + Pi.single q 1) ≤ vn (yh + Pi.single q 1) + vn (y - yh) := by
      rw [h1]
      exact vn_add_le _ _
    have h3 := M.addUp_ge zhi ey
    have h4 := M.addUp_ge 1 (M.addUp zhi ey)
    rw [hDex_def, hD_def]
    linarith
  have hD0 : 0 < D := lt_of_lt_of_le hDex0 hDexD
  have h5 := M.divDn_le lamlo D
  have h6 := M.divDn_le (M.divDn lamlo D) D
  have h7 : M.divDn lamlo D / D ≤ lamlo / D / D := div_le_div_of_nonneg_right h5 hD0.le
  have s1 : lamlo / D ≤ lamlo / Dex := div_le_div_of_nonneg_left hlam0 hDex0 hDexD
  have s2 : lamlo / D / D ≤ lamlo / D / Dex :=
    div_le_div_of_nonneg_left (div_nonneg hlam0 hD0.le) hDex0 hDexD
  have s3 : lamlo / D / Dex ≤ lamlo / Dex / Dex := div_le_div_of_nonneg_right s1 hDex0.le
  have s4 : lamlo / Dex / Dex ≤ lam / Dex / Dex :=
    div_le_div_of_nonneg_right (div_le_div_of_nonneg_right hlamle hDex0.le) hDex0.le
  have hsq : lam / Dex / Dex = lam / Dex ^ 2 := by rw [pow_two, ← div_div]
  simp only [congLam, ← hD_def]
  linarith

/-- **CONG-FP against the exact core** (`swap_lambda`, MS78 (22)): under Theorem CONG's exact
hypotheses (`λ ≥ 0` a valid curvature bound for `M_s`, pivot `y_q ≠ 0`) and the FP readings, the
computed `λ′_lo` is a valid curvature bound for the swapped reduced Hessian
`(G⁻¹)ᵀM_sG⁻¹`-form `GᵀM_sG` with `G = msG y q`. Proved (statement under review). -/
theorem cong_fp_sound {k : Type*} [Fintype k] [DecidableEq k] (Ms : Matrix k k ℝ)
    {lam lamlo : ℝ} (hlam0 : 0 ≤ lamlo) (hlamle : lamlo ≤ lam)
    (hM : ∀ v, lam * (v ⬝ᵥ v) ≤ v ⬝ᵥ (Ms *ᵥ v)) (y yh : k → ℝ) (q : k) (hq : y q ≠ 0)
    {ey zhi : ℝ} (hey : vn (y - yh) ≤ ey) (hz : vn (yh + Pi.single q 1) ≤ zhi) (x : k → ℝ) :
    M.congLam lamlo zhi ey * (x ⬝ᵥ x) ≤ x ⬝ᵥ (((msG y q)ᵀ * Ms * msG y q) *ᵥ x) := by
  have h1 := M.congLam_le hlam0 hlamle y yh q hey hz
  have h2 := swap_lambda Ms (hlam0.trans hlamle) hM y q hq x
  have h3 : M.congLam lamlo zhi ey * (x ⬝ᵥ x) ≤
      lam / (1 + vn (y + Pi.single q 1)) ^ 2 * (x ⬝ᵥ x) :=
    mul_le_mul_of_nonneg_right h1 (dot_self_nonneg x)
  linarith

end FPModel

end QpKernelProofs

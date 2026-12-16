import QpKernelProofs.FpModel

/-!
# Group 14c. Rung r1's corrected FP conversion `Φ_hi := (m /up σ) /up σ`

T-LU r4 §3 rung r1 converts a certified `σ_lo^{r1} ≤ σ_min(B)` into `Φ_hi ≥ ‖B⁻¹‖_F²`. The lead's
design sweep (ruling 2026-12-14) found the original shape `m /up (σ_lo^{r1})²` SUSPECT — a divisor
that is a rounded square of a lower bound, the FROB-TRACK-FP/`c_hi` defect pattern — and PO-L1's
`σ_lo^{r1} := 1/up(ℓ·υ) −dn ε_E` can be `≤ 0` on an overflow path with no guard. The ruling:
`σ_lo^{r1}` is DEFINED only if finite and `> 0` (an overflowing `ℓ·υ`, or `σ_lo^{r1} ≤ 0` after
the `−dn ε_E`, FAILs the rung to UNRESOLVED, liveness only), and the conversion is
`Φ_hi := (m /up σ) /up σ`, refused if non-finite or `≤ 0` — sequential up-rounded division by the
positive lower bound, per the general transcription rule (never divide by a rounded product of
bounds; test every computed-lower-bound divisor `> 0` before use).

Only the conversion is formalized here; the exact part of PO-L1 (the factor bound itself) stays
open by ruling. The finiteness refusals have no counterpart in the no-overflow model
(`FpModel.lean` module docstring); the `≤ 0` refusals are the `if` guards of `r1Convert`. As
everywhere in groups 9–14, the theorems cover executions in which no floating-point operation
overflows.
-/

namespace QpKernelProofs

open Matrix

set_option linter.unusedSectionVars false

/-- A positive lower bound on the singular values forces nonsingularity. -/
theorem isUnit_of_sigma_pos {n : Type*} [Fintype n] [DecidableEq n] {B : Matrix n n ℝ} {σ : ℝ}
    (hσ0 : 0 < σ) (hσ : ∀ v, σ * vn v ≤ vn (B *ᵥ v)) : IsUnit B.det := by
  rw [← isUnit_iff_isUnit_det, ← mulVec_injective_iff_isUnit]
  intro u w huw
  have hz0 : B *ᵥ (u - w) = 0 := by rw [mulVec_sub, huw, sub_self]
  have h1 := hσ (u - w)
  rw [hz0, show vn (0 : n → ℝ) = 0 by simp [vn]] at h1
  have h2 : vn (u - w) = 0 := le_antisymm (by nlinarith [vn_nonneg (u - w)]) (vn_nonneg _)
  exact sub_eq_zero.mp (vn_eq_zero.mp h2)

namespace FPModel

variable (M : FPModel)

/-- Rung r1's corrected conversion (lead ruling 2026-12-14): `Φ_hi := (m /up σ) /up σ`, refused
(`none`, liveness only) when `σ ≤ 0` or when the result is `≤ 0`; the ruling's non-finiteness
refusals are outside the no-overflow model. -/
noncomputable def r1Convert (m : ℕ) (σ : ℝ) : Option ℝ :=
  if σ ≤ 0 then none
  else if M.divUp (M.divUp (m : ℝ) σ) σ ≤ 0 then none
  else some (M.divUp (M.divUp (m : ℝ) σ) σ)

/-- **The corrected r1 conversion is sound**: if `σ` is a valid lower bound on the singular values
of `B` (positivity is the conversion's own guard) and the conversion does not refuse, then `B` is
nonsingular and the returned `Φ_hi ≥ ‖B⁻¹‖_F²` — through `σ²‖B⁻¹‖_F² ≤ m`
(`sq_mul_frobSq_inv_le`, the `√m` looseness bound), then two sequential up-rounded divisions by
the positive `σ` (Claim OUT twice; the quotient is an upper bound of `m/σ²`). Proved (statement
under review). -/
theorem r1Convert_sound {n : Type*} [Fintype n] [DecidableEq n] (B : Matrix n n ℝ) {σ Φ : ℝ}
    (hσ : ∀ v, σ * vn v ≤ vn (B *ᵥ v))
    (hconv : M.r1Convert (Fintype.card n) σ = some Φ) :
    IsUnit B.det ∧ frobSq B⁻¹ ≤ Φ := by
  simp only [r1Convert] at hconv
  split_ifs at hconv with h1 h2
  have hσ0 : 0 < σ := not_le.mp h1
  obtain rfl : M.divUp (M.divUp ((Fintype.card n : ℕ) : ℝ) σ) σ = Φ := Option.some.inj hconv
  have hB := isUnit_of_sigma_pos hσ0 hσ
  refine ⟨hB, ?_⟩
  have hm := sq_mul_frobSq_inv_le hB hσ0.le hσ
  have hfs : frobSq B⁻¹ ≤ (Fintype.card n : ℝ) / σ / σ := by
    rw [div_div, le_div_iff₀ (by positivity)]
    calc frobSq B⁻¹ * (σ * σ) = σ ^ 2 * frobSq B⁻¹ := by ring
      _ ≤ _ := hm
  have h3 := M.divUp_ge ((Fintype.card n : ℕ) : ℝ) σ
  have h4 : (Fintype.card n : ℝ) / σ / σ ≤ M.divUp ((Fintype.card n : ℕ) : ℝ) σ / σ :=
    div_le_div_of_nonneg_right h3 hσ0.le
  have h5 := M.divUp_ge (M.divUp ((Fintype.card n : ℕ) : ℝ) σ) σ
  linarith

end FPModel

end QpKernelProofs

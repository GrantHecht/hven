import QpKernelProofs.FpModel
import QpKernelProofs.RankRepair

/-!
# Group 14h. COP-FP test S (T-CC r4 §3): the sign enclosure, with the ruled divisor guard

T-CC r4 §3's test S clears a nonempty index set `J` (`Ψ_JJ` nonsingular and `y := Ψ_JJ⁻¹1` has a
component `≥ 0`) from ANY computed `X̂ ≈ Ψ_JJ⁻¹` and ANY `ŷ`: with `ρ_hi ≥ ‖X̂Ψ_JJ − I‖_∞`,
`ρ_hi < 1`, and `δ_hi ≥ ‖X̂(1 − Ψ_JJŷ)‖_∞ /↑ (1 −↓ ρ_hi)`, the set is cleared iff
`ŷ_i −↓ δ_hi ≥ 0` for some `i`. The lead's ruled guard (2026-12-14, general transcription rule):
the divisor `1 −dn ρ_hi` is tested `> 0` before the division — `ρ_hi < 1` is NOT taken as given;
it FOLLOWS from the guard.

Encoding: the ∞-norms are componentwise, as the design computes them — `‖M‖_∞` as "every absolute
row sum `≤ ρ_hi`", `‖w‖_∞` as "every `|w_i| ≤ r`" (the design: "an ∞-norm bound is a
componentwise bound with one radius"). The core is the ∞-norm Neumann argument
`y − ŷ = (X̂Ψ)⁻¹X̂(1 − Ψŷ)` with `‖(X̂Ψ)⁻¹‖_∞ ≤ 1/(1 − ρ)`, done bare-hands on `Finset.sup'`.
No accuracy of `X̂` or `ŷ` is assumed. As everywhere in groups 9–14, the theorems cover executions
in which no floating-point operation overflows; the design's non-finite refusals (UNDECIDED) are
outside the model.
-/

namespace QpKernelProofs

open Matrix

set_option linter.unusedSectionVars false

section LinfNeumann

variable {J : Type*} [Fintype J] [DecidableEq J] [Nonempty J]

/-- The componentwise sup `‖u‖_∞` as a `Finset.sup'`. -/
noncomputable def linf (u : J → ℝ) : ℝ :=
  Finset.univ.sup' Finset.univ_nonempty fun k => |u k|

theorem le_linf (u : J → ℝ) (k : J) : |u k| ≤ linf u := by
  unfold linf
  exact Finset.le_sup' (fun k => |u k|) (Finset.mem_univ k)

theorem linf_nonneg (u : J → ℝ) : 0 ≤ linf u :=
  (abs_nonneg _).trans (le_linf u (Classical.arbitrary J))

theorem linf_attained (u : J → ℝ) : ∃ k, linf u = |u k| := by
  obtain ⟨k, _, hk⟩ := Finset.exists_mem_eq_sup' Finset.univ_nonempty fun k => |u k|
  exact ⟨k, hk⟩

/-- `|a − b| ≤ |a| + |b|`. -/
theorem abs_sub_le_abs_add_abs (a b : ℝ) : |a - b| ≤ |a| + |b| := by
  calc |a - b| = |a + -b| := by rw [sub_eq_add_neg]
    _ ≤ |a| + |-b| := abs_add_le _ _
    _ = |a| + |b| := by rw [abs_neg]

/-- A row-sum bound is an `∞`-operator bound: `|(Eu)_i| ≤ ρ·‖u‖_∞`. -/
theorem linf_mulVec_le {E : Matrix J J ℝ} {ρ : ℝ} (hE : ∀ i, ∑ k, |E i k| ≤ ρ)
    (u : J → ℝ) (i : J) : |(E *ᵥ u) i| ≤ ρ * linf u := by
  calc |(E *ᵥ u) i| = |∑ k, E i k * u k| := by simp [Matrix.mulVec, dotProduct]
    _ ≤ ∑ k, |E i k * u k| := Finset.abs_sum_le_sum_abs _ _
    _ = ∑ k, |E i k| * |u k| := Finset.sum_congr rfl fun k _ => abs_mul _ _
    _ ≤ ∑ k, |E i k| * linf u :=
        Finset.sum_le_sum fun k _ => mul_le_mul_of_nonneg_left (le_linf u k) (abs_nonneg _)
    _ = (∑ k, |E i k|) * linf u := (Finset.sum_mul _ _ _).symm
    _ ≤ ρ * linf u := mul_le_mul_of_nonneg_right (hE i) (linf_nonneg u)

/-- The Neumann injectivity: a residual `X̂A − I` with absolute row sums `≤ ρ < 1` makes `X̂A`
(hence `A`) nonsingular. -/
theorem isUnit_of_linf_residual {A Xh : Matrix J J ℝ} {ρ : ℝ}
    (hρ : ∀ i, ∑ k, |(Xh * A - 1) i k| ≤ ρ) (hρ1 : ρ < 1) : IsUnit A.det := by
  have hC : IsUnit (Xh * A).det := by
    rw [← isUnit_iff_isUnit_det, ← mulVec_injective_iff_isUnit]
    intro u w huw
    have hCv : (Xh * A) *ᵥ (u - w) = 0 := by rw [mulVec_sub, huw, sub_self]
    have h1 : (Xh * A - 1) *ᵥ (u - w) = -(u - w) := by
      rw [sub_mulVec, one_mulVec, hCv, zero_sub]
    have hv0 : linf (u - w) ≤ ρ * linf (u - w) := by
      obtain ⟨k, hk⟩ := linf_attained (u - w)
      have h2 := linf_mulVec_le hρ (u - w) k
      rw [h1, Pi.neg_apply, abs_neg] at h2
      calc linf (u - w) = |(u - w) k| := hk
        _ ≤ ρ * linf (u - w) := h2
    have hlz : linf (u - w) ≤ 0 := by
      by_contra hpos
      push Not at hpos
      have h3 : ρ * linf (u - w) < 1 * linf (u - w) := mul_lt_mul_of_pos_right hρ1 hpos
      rw [one_mul] at h3
      linarith
    funext k
    have h4 : |(u - w) k| ≤ 0 := (le_linf (u - w) k).trans hlz
    have h5 : (u - w) k = 0 := abs_eq_zero.mp (le_antisymm h4 (abs_nonneg _))
    have h6 : u k - w k = 0 := by rw [← Pi.sub_apply u w k]; exact h5
    linarith
  rw [det_mul] at hC
  exact isUnit_iff_ne_zero.mpr (right_ne_zero_of_mul (isUnit_iff_ne_zero.mp hC))

end LinfNeumann

namespace FPModel

variable (M : FPModel)

/-- **COP-FP test S** (T-CC r4 §3, design name `cop_sign_enclosure`), with the lead's ruled
divisor guard `1 −dn ρ_hi > 0` (2026-12-14): on valid readings — every absolute row sum of
`X̂A − I` at most `ρ_hi`, every component of `X̂(1 − Aŷ)` at most `r` in absolute value — `A` is
nonsingular and every component of `y := A⁻¹1` satisfies
`y_i ≥ ŷ_i −dn (r /up (1 −dn ρ_hi))`, so the set is cleared (`y_i ≥ 0`) whenever the computed
`ŷ_i −dn δ_hi` is `≥ 0`. `ρ_hi < 1` is not assumed: the guard implies it. No accuracy of `X̂` or
`ŷ` is assumed. Proved (statement under review). -/
theorem cop_sign_enclosure {J : Type*} [Fintype J] [DecidableEq J] [Nonempty J]
    (A Xh : Matrix J J ℝ) (yh : J → ℝ) {ρ r : ℝ}
    (hρ : ∀ i, ∑ k, |(Xh * A - 1) i k| ≤ ρ)
    (hguard : 0 < M.subDn 1 ρ)
    (hr : ∀ i, |(Xh *ᵥ ((fun _ => 1) - A *ᵥ yh)) i| ≤ r) :
    IsUnit A.det ∧ ∀ i,
      M.subDn (yh i) (M.divUp r (M.subDn 1 ρ)) ≤ (A⁻¹ *ᵥ fun _ => 1) i := by
  have hsub := M.subDn_le 1 ρ
  have hρ1 : ρ < 1 := by linarith
  have hA : IsUnit A.det := isUnit_of_linf_residual hρ hρ1
  refine ⟨hA, fun i => ?_⟩
  set y : J → ℝ := A⁻¹ *ᵥ fun _ => 1 with hy_def
  set w : J → ℝ := Xh *ᵥ ((fun _ => 1) - A *ᵥ yh) with hw_def
  set u : J → ℝ := y - yh with hu_def
  have hr0 : 0 ≤ r := (abs_nonneg _).trans (hr (Classical.arbitrary J))
  have hAy : A *ᵥ y = fun _ => 1 := by
    rw [hy_def, mulVec_mulVec, mul_nonsing_inv _ hA, one_mulVec]
  have hCu : (Xh * A) *ᵥ u = w := by
    rw [hu_def, mulVec_sub, hw_def, mulVec_sub]
    congr 1
    · rw [← mulVec_mulVec, hAy]
    · rw [← mulVec_mulVec]
  have hueq : u = w - (Xh * A - 1) *ᵥ u := by
    have h1 : (Xh * A - 1) *ᵥ u = w - u := by rw [sub_mulVec, one_mulVec, hCu]
    rw [h1]
    abel
  -- the ∞-norm contraction: ‖u‖ ≤ r + ρ‖u‖
  have hulinf : linf u ≤ r + ρ * linf u := by
    obtain ⟨k, hk⟩ := linf_attained u
    have hcomp : u k = w k - ((Xh * A - 1) *ᵥ u) k := by
      have h := congrFun hueq k
      simpa using h
    calc linf u = |u k| := hk
      _ = |w k - ((Xh * A - 1) *ᵥ u) k| := by rw [hcomp]
      _ ≤ |w k| + |((Xh * A - 1) *ᵥ u) k| := abs_sub_le_abs_add_abs _ _
      _ ≤ r + ρ * linf u := add_le_add (hr k) (linf_mulVec_le hρ u k)
  have hcontr : (1 - ρ) * linf u ≤ r := by nlinarith [hulinf]
  have hδ : linf u ≤ M.divUp r (M.subDn 1 ρ) := by
    have h1ρ : 0 < 1 - ρ := by linarith
    have h2 : linf u ≤ r / (1 - ρ) := by
      rw [le_div_iff₀ h1ρ]
      calc linf u * (1 - ρ) = (1 - ρ) * linf u := mul_comm _ _
        _ ≤ r := hcontr
    have h3 : r / (1 - ρ) ≤ r / M.subDn 1 ρ := div_le_div_of_nonneg_left hr0 hguard hsub
    have h4 := M.divUp_ge r (M.subDn 1 ρ)
    linarith
  -- per component
  have h5 : |y i - yh i| ≤ M.divUp r (M.subDn 1 ρ) := by
    have h6 := le_linf u i
    rw [show u i = y i - yh i by rw [hu_def, Pi.sub_apply]] at h6
    exact h6.trans hδ
  have h7 := neg_le_of_abs_le h5
  have h8 := M.subDn_le (yh i) (M.divUp r (M.subDn 1 ρ))
  linarith

/-- The clearing verdict of test S: a nonnegative computed `ŷ_i −dn δ_hi` certifies `A`
nonsingular with `(A⁻¹1)_i ≥ 0` (Lemma COP's clearing condition for the set). Proved (statement
under review). -/
theorem cop_test_s_clears {J : Type*} [Fintype J] [DecidableEq J] [Nonempty J]
    (A Xh : Matrix J J ℝ) (yh : J → ℝ) {ρ r : ℝ}
    (hρ : ∀ i, ∑ k, |(Xh * A - 1) i k| ≤ ρ)
    (hguard : 0 < M.subDn 1 ρ)
    (hr : ∀ i, |(Xh *ᵥ ((fun _ => 1) - A *ᵥ yh)) i| ≤ r)
    {i : J} (hi : 0 ≤ M.subDn (yh i) (M.divUp r (M.subDn 1 ρ))) :
    IsUnit A.det ∧ 0 ≤ (A⁻¹ *ᵥ fun _ => 1) i := by
  obtain ⟨hA, h⟩ := cop_sign_enclosure M A Xh yh hρ hguard hr
  exact ⟨hA, hi.trans (h i)⟩

end FPModel

end QpKernelProofs

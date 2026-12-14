import QpKernelProofs.BandFp
import QpKernelProofs.CongFp

/-!
# Group 16c. Consistency models and the logical-model witness for group 16 (G16 review fix round)

[CHANGED 2026-12-14, G16 review] PROCESS rule 5: every large hypothesis set comes with an explicit
consistency model plus the list of regimes that model does NOT exercise. This file exhibits, for
each group-16 headline theorem, small concrete data in the model inhabitant `trivialModel` that
satisfies EVERY hypothesis, and invokes the theorem on it. `trivialModel` rounds EXACTLY
(`fl = id`) and moves `succ`/`pred` by `η`; it is a consistency witness for the abstract model,
not a binary64 execution.

* **PO-L2a, guarded** (`po_l2a_guarded_consistent`): `m = 1`, `B = X̂ = [1]`, computed residual
  `r̂ = [0]` with error reading `ê = [0]`, `a = b = 0`, `ξ = 1`; the GUARDED conversion returns
  `some σ` with `σ > 0` (`σ = (1 − 2η − √(η² + 2η)) / (√(1 + 2η) + η) − η`).
* **PO-L2a, concrete residual** (`po_l2a_guarded_concrete_consistent`): same `B`, `X̂`; the
  computed residual is the design's `fl(dot − 1) = 0`, its reading `ê = E_dot(2, 2)` with
  `P = |1·1| + 1 = 2`; `a = 0`, `b = E_dot(2, 2)`, `ξ = 1`; the guarded conversion returns
  `some σ`, `σ > 0`.
* **CONG** (`cong_fp_constructed_consistent`, the review's suggested model): `m = k = 1`,
  `B = S = M_s = [1]`, `p = q = 0`, `π̂ = [1]`, `P = 1`, `ν_S = β = 1`, `ρ_π = 0`,
  `λ_lo = λ = 1`, `z_hi = 2` (`ŷ = fl(1·1) = 1`, `‖ŷ + e_q‖ = 2`).
* **CONG, stored `fl(ŷ_q + 1)`** (`cong_fp_constructed_stored_consistent`): the same data with
  `z_w = 2 ≥ ‖w‖`, `w = [fl(1 + 1)] = [2]`.

NOT EXERCISED by any of these models: genuine rounding (`trivialModel` rounds exactly, so every
reading is off only by the `±η` of `succ`/`pred`); binary64 underflow and subnormal accumulation
(the review's binary64 hand check covers one such run, outside Lean); `m > 1` / `k > 1` — the row
streaming over several rows, the ℓ1 aggregation over several components, the off-diagonal
residual entries (`rowResidFl`'s off-diagonal branch); NONZERO residuals (`r̂ = 0`, `ρ_π = 0`) and
nonzero exact residual errors; loose norm readings (every norm reading here is tight up to `η`);
a non-identity basis and a non-trivial swap matrix `msG`; the final guard's REFUSAL path for
PO-L2a (exercised separately by `streamSigmaLo_unguarded_neg`); `λ_lo = 0` and the
`λ_lo < 0` caller refusal; the positivity of CONG's `λ′_lo` (not computed); overflow (outside
the model).

* **`streamSigmaLo_unguarded_neg`** — classification **LOGICAL COUNTERMODEL** (PROCESS rule 4):
  in `trivialModel`, valid readings (`B = [η]`, `X̂ = [η⁻¹]` exactly, `ρ_acc = 0`,
  `ξ_acc = η⁻²`) make the UNGUARDED `streamSigmaLo` return `some σ` with `σ < 0`: the positive
  quotient `(1 − 2η)/(η⁻¹ + η)` is below `η`, and `divDn` subtracts `η`. The guarded form refuses.
  In binary64 without overflow this run cannot happen (`ξ_acc = η⁻²` overflows; see the group-16c
  docstring in `BandFp.lean` for the binary64 overflow path `ξ_acc = +∞ ⇒ σ_lo = −η`, which is
  hand reasoning, not formalized). There is no C++ rF at the pin, so no SHIPPED-BEHAVIOUR claim is
  made.
-/

namespace QpKernelProofs

open Matrix FPModel

set_option linter.unusedSectionVars false
-- `trivialModel` carries `η = (1/2)^1074`; unfolding it exceeds the default recursion depth
set_option maxRecDepth 20000

/-- In `trivialModel`, one streamed row with reading `a ∈ [0, ⅛]` and `ξ`-reading `1` passes ALL
FOUR guards of the guarded conversion. -/
theorem triv_guarded_one_row {a : ℝ} (ha0 : 0 ≤ a) (ha : a ≤ 1 / 8) :
    ∃ σ, trivialModel.streamSigmaLoGuarded (trivialModel.sqStream [a])
      (trivialModel.sqStream [1]) = some σ := by
  have hη := triv_η_pos
  have hηs := triv_η_small
  have hρ : trivialModel.sqStream [a] = a * a + 2 * trivialModel.η := by
    simp only [sqStream, sqStreamFrom, List.foldl_cons, List.foldl_nil, addUp, mulUp, triv_fl,
      triv_succ]
    ring
  have hξ : trivialModel.sqStream [1] = 1 + 2 * trivialModel.η := by
    simp only [sqStream, sqStreamFrom, List.foldl_cons, List.foldl_nil, addUp, mulUp, triv_fl,
      triv_succ]
    ring
  have hsρ : √(a * a + 2 * trivialModel.η) ≤ 1 / 4 := by
    rw [Real.sqrt_le_left (by norm_num)]
    nlinarith
  have hsξ : √(1 + 2 * trivialModel.η) ≤ 2 := by
    rw [Real.sqrt_le_left (by norm_num)]
    nlinarith
  have hsρ0 := Real.sqrt_nonneg (a * a + 2 * trivialModel.η)
  have hsξ0 := Real.sqrt_nonneg (1 + 2 * trivialModel.η)
  have hnum : trivialModel.subDn 1 (trivialModel.sqrtUp (a * a + 2 * trivialModel.η)) =
      1 - (√(a * a + 2 * trivialModel.η) + trivialModel.η) - trivialModel.η := by
    simp only [subDn, sqrtUp, triv_fl, triv_succ, triv_pred]
  have hden : trivialModel.sqrtUp (1 + 2 * trivialModel.η) =
      √(1 + 2 * trivialModel.η) + trivialModel.η := by
    simp only [sqrtUp, triv_fl, triv_succ]
  have hden0 : 0 < √(1 + 2 * trivialModel.η) + trivialModel.η := by linarith
  have hq : 1 / 6 ≤ (1 - (√(a * a + 2 * trivialModel.η) + trivialModel.η) - trivialModel.η) /
      (√(1 + 2 * trivialModel.η) + trivialModel.η) := by
    rw [le_div_iff₀ hden0]
    nlinarith
  have hdiv : trivialModel.divDn
      (1 - (√(a * a + 2 * trivialModel.η) + trivialModel.η) - trivialModel.η)
      (√(1 + 2 * trivialModel.η) + trivialModel.η) =
      (1 - (√(a * a + 2 * trivialModel.η) + trivialModel.η) - trivialModel.η) /
        (√(1 + 2 * trivialModel.η) + trivialModel.η) - trivialModel.η := by
    simp only [divDn, triv_fl, triv_pred]
  have g1 : ¬ (1 + 2 * trivialModel.η ≤ 0) := by linarith
  have g2 : ¬ (1 - (√(a * a + 2 * trivialModel.η) + trivialModel.η) - trivialModel.η ≤ 0) := by
    linarith
  have g3 : ¬ (√(1 + 2 * trivialModel.η) + trivialModel.η ≤ 0) := by linarith
  have g4 : ¬ ((1 - (√(a * a + 2 * trivialModel.η) + trivialModel.η) - trivialModel.η) /
      (√(1 + 2 * trivialModel.η) + trivialModel.η) - trivialModel.η ≤ 0) := by linarith
  rw [hρ, hξ]
  unfold streamSigmaLoGuarded
  rw [hnum, hden, hdiv]
  simp only [g1, g2, g3, g4, ↓reduceIte]
  exact ⟨_, rfl⟩

/-- **Consistency model for `po_l2a_guarded_sound`** (PROCESS rule 5): `trivialModel`, `m = 1`,
`B = X̂ = [1]`, `r̂ = ê = [0]`, `a = b = 0`, `ξ = 1` satisfy every hypothesis, the GUARDED
conversion returns `some σ` with `σ > 0`, and the theorem applies. Unexercised regimes: see the
module docstring. Proved (statement under review). -/
theorem po_l2a_guarded_consistent :
    ∃ σ : ℝ,
      trivialModel.streamSigmaLoGuarded
        (trivialModel.sqStream (List.ofFn fun _ : Fin 1 => trivialModel.addUp 0 0))
        (trivialModel.sqStream (List.ofFn fun _ : Fin 1 => (1 : ℝ))) = some σ ∧
      0 < σ ∧ IsUnit (1 : Matrix (Fin 1) (Fin 1) ℝ).det ∧
        ∀ v, σ * vn v ≤ vn ((1 : Matrix (Fin 1) (Fin 1) ℝ) *ᵥ v) := by
  have hη := triv_η_pos
  have hηs := triv_η_small
  have ha : trivialModel.addUp 0 0 = trivialModel.η := by
    simp only [addUp, triv_fl, triv_succ]; ring
  obtain ⟨σ, hσ⟩ := triv_guarded_one_row (a := trivialModel.addUp 0 0) (by rw [ha]; linarith)
    (by rw [ha]; linarith)
  have hσ' : trivialModel.streamSigmaLoGuarded
      (trivialModel.sqStream (List.ofFn fun _ : Fin 1 => trivialModel.addUp 0 0))
      (trivialModel.sqStream (List.ofFn fun _ : Fin 1 => (1 : ℝ))) = some σ := by
    simpa using hσ
  refine ⟨σ, hσ', ?_⟩
  refine trivialModel.po_l2a_guarded_sound 1 1 (fun _ _ => 0) (fun _ _ => 0) (fun _ => 0)
    (fun _ => 0) (fun _ => 1) ?_ ?_ ?_ ?_ hσ'
  · intro j k
    have hj : j = 0 := Subsingleton.elim _ _
    have hk : k = 0 := Subsingleton.elim _ _
    subst hj hk
    simp
  · intro j
    simp [vn]
  · intro j
    simp [vn]
  · intro j
    have hj : j = 0 := Subsingleton.elim _ _
    subst hj
    simp [vn, dotProduct]

/-- **Consistency model for `po_l2a_guarded_concrete`** (PROCESS rule 5): `trivialModel`, `m = 1`,
`B = X̂ = [1]`, `P = [[2]]`; the design's computed residual `fl(fl(1·1) − 1) = 0`, its reading
`E_dot(2, 2)`; `a = 0`, `b = E_dot(2, 2)`, `ξ = 1`. Every hypothesis holds, the guarded conversion
returns `some σ`, `σ > 0`. Unexercised regimes: see the module docstring (here in addition the
off-diagonal residual branch is not reached, `m = 1`). Proved (statement under review). -/
theorem po_l2a_guarded_concrete_consistent :
    ∃ σ : ℝ, 0 < σ ∧ IsUnit (1 : Matrix (Fin 1) (Fin 1) ℝ).det ∧
      ∀ v, σ * vn v ≤ vn ((1 : Matrix (Fin 1) (Fin 1) ℝ) *ᵥ v) := by
  have hη := triv_η_pos
  have hηs := triv_η_small
  set e := trivialModel.eDot (1 + 1) 2 with he_def
  -- `E_dot(2, 2)` is tiny and non-negative
  have he0 : 0 ≤ e := by
    have := trivialModel.eDot_ge (N := 1 + 1) (by norm_num) (T := 0) (P := 2) le_rfl
      (by norm_num)
    have hθ := trivialModel.θ_nonneg 2
    have : (0 : ℝ) ≤ (1 + trivialModel.θ 2) * (2 * (trivialModel.η / 2)) := by positivity
    simp only [he_def]
    norm_num at *
    linarith
  have hele : e ≤ 1 / 16 := by
    have hg := (trivialModel.gammaUp_bounds (k := 2) (by norm_num)).2
    have hg0 : trivialModel.gammaUp 2 ≤ 1 / 1024 := hg.trans (by norm_num)
    simp only [he_def, eDot, addUp, mulUp, triv_fl, triv_succ]
    push_cast
    nlinarith
  have ha : trivialModel.addUp 0 e = e + trivialModel.η := by
    simp only [addUp, triv_fl, triv_succ, zero_add]
  obtain ⟨σ, hσ⟩ := triv_guarded_one_row (a := trivialModel.addUp 0 e) (by rw [ha]; linarith)
    (by rw [ha]; linarith)
  refine ⟨σ, trivialModel.po_l2a_guarded_concrete (by norm_num) 1 1 (fun _ _ => 2) ?_
    (fun _ => 0) (fun _ => e) (fun _ => 1) ?_ ?_ ?_ (by simpa using hσ)⟩
  · intro j k
    have hj : j = 0 := Subsingleton.elim _ _
    have hk : k = 0 := Subsingleton.elim _ _
    subst hj hk
    norm_num
  · intro j
    have hj : j = 0 := Subsingleton.elim _ _
    subst hj
    have h0 : (fun k : Fin 1 => trivialModel.rowResidFl (1 : Matrix (Fin 1) (Fin 1) ℝ)
        ((1 : Matrix (Fin 1) (Fin 1) ℝ) 0) 0 k) = 0 := by
      funext k
      have hk : k = 0 := Subsingleton.elim _ _
      subst hk
      have hd : trivialModel.dotFl (fun l => (1 : Matrix (Fin 1) (Fin 1) ℝ) l 0)
          ((1 : Matrix (Fin 1) (Fin 1) ℝ) 0) = 1 := by
        simp [dotFl, flSumFrom, triv_fl]
      simp only [rowResidFl, ite_true, hd, triv_fl, sub_self, Pi.zero_apply]
    rw [h0]
    simp [vn]
  · intro j
    have hj : j = 0 := Subsingleton.elim _ _
    subst hj
    have h1 : (fun k : Fin 1 => trivialModel.rowResidErr 1 ((fun _ _ => (2 : ℝ)) (0 : Fin 1) k)
        (0 : Fin 1) k) = fun _ => e := by
      funext k
      have hk : k = 0 := Subsingleton.elim _ _
      subst hk
      simp [rowResidErr, he_def]
    rw [h1]
    simp only [vn, dotProduct, Finset.univ_unique, Finset.sum_singleton]
    rw [Real.sqrt_mul_self he0]
  · intro j
    have hj : j = 0 := Subsingleton.elim _ _
    subst hj
    simp [vn, dotProduct]

/-- **Consistency model for `cong_fp_constructed`** (PROCESS rule 5; the review's suggested
model): `trivialModel`, `m = k = 1`, `B = S = M_s = [1]`, `p = q = 0`, `π̂ = [1]`, `P = 1`,
`ν_S = β = 1`, `ρ_π = 0`, `λ_lo = λ = 1`, `z_hi = 2`. Every hypothesis holds and the theorem
applies at every test vector `x`. Unexercised regimes: see the module docstring. Proved
(statement under review). -/
theorem cong_fp_constructed_consistent (x : Fin 1 → ℝ) :
    trivialModel.congLam 1 2 (trivialModel.congEy 1 1 0 fun _ : Fin 1 => trivialModel.eDot 1 1) *
        (x ⬝ᵥ x) ≤
      x ⬝ᵥ (((msG ((1 : Matrix (Fin 1) (Fin 1) ℝ)ᵀ *ᵥ
        ((1 : Matrix (Fin 1) (Fin 1) ℝ)⁻¹ᵀ *ᵥ Pi.single 0 1)) 0)ᵀ * 1 *
        msG ((1 : Matrix (Fin 1) (Fin 1) ℝ)ᵀ *ᵥ
          ((1 : Matrix (Fin 1) (Fin 1) ℝ)⁻¹ᵀ *ᵥ Pi.single 0 1)) 0) *ᵥ x) := by
  refine trivialModel.cong_fp_constructed (mN := 1) (kN := 1) (by norm_num) 1 1 (by simp) 0
    (fun _ => 1) (fun _ => 1) ?_ 1 (lam := 1) (lamlo := 1) (by norm_num) le_rfl ?_ 0 ?_
    (νS := 1) (β := 1) (ρπ := 0) (zhi := 2) (by norm_num) (by norm_num) ?_ ?_ ?_ ?_ x
  · intro i
    have hi : i = 0 := Subsingleton.elim _ _
    subst hi
    simp
  · intro v
    simp
  · simp
  · intro v
    simp
  · intro v
    simp
  · have h0 : (1 : Matrix (Fin 1) (Fin 1) ℝ)ᵀ *ᵥ (fun _ => (1 : ℝ)) - Pi.single 0 1 = 0 := by
      funext i
      have hi : i = 0 := Subsingleton.elim _ _
      subst hi
      simp
    rw [h0]
    simp [vn]
  · have h2 : ((fun i => trivialModel.dotFl (fun l => (1 : Matrix (Fin 1) (Fin 1) ℝ) l i)
        (fun _ => (1 : ℝ))) + Pi.single 0 1 : Fin 1 → ℝ) = fun _ => 2 := by
      funext i
      have hi : i = 0 := Subsingleton.elim _ _
      subst hi
      simp [dotFl, flSumFrom, triv_fl]
      norm_num
    rw [h2]
    simp only [vn, dotProduct, Finset.univ_unique, Finset.sum_singleton]
    rw [Real.sqrt_mul_self (by norm_num)]

/-- **Consistency model for `cong_fp_constructed_stored`** (PROCESS rule 5): the CONG data above
with the stored vector `w = [fl(fl(1·1) + 1)] = [2]` and its reading `z_w = 2`. Unexercised
regimes: see the module docstring. Proved (statement under review). -/
theorem cong_fp_constructed_stored_consistent (x : Fin 1 → ℝ) :
    trivialModel.congLam 1
        (trivialModel.congZhi 2 (trivialModel.fl (trivialModel.dotFl
          (fun l => (1 : Matrix (Fin 1) (Fin 1) ℝ) l 0) (fun _ => (1 : ℝ)) + 1)))
        (trivialModel.congEy 1 1 0 fun _ : Fin 1 => trivialModel.eDot 1 1) * (x ⬝ᵥ x) ≤
      x ⬝ᵥ (((msG ((1 : Matrix (Fin 1) (Fin 1) ℝ)ᵀ *ᵥ
        ((1 : Matrix (Fin 1) (Fin 1) ℝ)⁻¹ᵀ *ᵥ Pi.single 0 1)) 0)ᵀ * 1 *
        msG ((1 : Matrix (Fin 1) (Fin 1) ℝ)ᵀ *ᵥ
          ((1 : Matrix (Fin 1) (Fin 1) ℝ)⁻¹ᵀ *ᵥ Pi.single 0 1)) 0) *ᵥ x) := by
  refine trivialModel.cong_fp_constructed_stored (mN := 1) (kN := 1) (by norm_num) 1 1 (by simp) 0
    (fun _ => 1) (fun _ => 1) ?_ 1 (lam := 1) (lamlo := 1) (by norm_num) le_rfl ?_ 0 ?_
    (νS := 1) (β := 1) (ρπ := 0) (zw := 2) (by norm_num) (by norm_num) ?_ ?_ ?_ ?_ x
  · intro i
    have hi : i = 0 := Subsingleton.elim _ _
    subst hi
    simp
  · intro v
    simp
  · simp
  · intro v
    simp
  · intro v
    simp
  · have h0 : (1 : Matrix (Fin 1) (Fin 1) ℝ)ᵀ *ᵥ (fun _ => (1 : ℝ)) - Pi.single 0 1 = 0 := by
      funext i
      have hi : i = 0 := Subsingleton.elim _ _
      subst hi
      simp
    rw [h0]
    simp [vn]
  · have h2 : (Function.update (fun i => trivialModel.dotFl
        (fun l => (1 : Matrix (Fin 1) (Fin 1) ℝ) l i) (fun _ => (1 : ℝ))) 0
        (trivialModel.fl (trivialModel.dotFl (fun l => (1 : Matrix (Fin 1) (Fin 1) ℝ) l 0)
          (fun _ => (1 : ℝ)) + 1)) : Fin 1 → ℝ) = fun _ => 2 := by
      funext i
      have hi : i = 0 := Subsingleton.elim _ _
      subst hi
      simp [dotFl, flSumFrom, triv_fl]
      norm_num
    rw [h2]
    simp only [vn, dotProduct, Finset.univ_unique, Finset.sum_singleton]
    rw [Real.sqrt_mul_self (by norm_num)]

/-- **The unguarded PO-L2a conversion can return a NEGATIVE `σ_lo`** — LOGICAL COUNTERMODEL
(PROCESS rule 4; the review's logical-model case): in `trivialModel`, valid readings
`ρ_acc = 0 ≥ ‖X̂B − I‖_F²`, `ξ_acc = η⁻² ≥ ‖X̂‖_F²` for `B = [η]`, `X̂ = [η⁻¹]` make
`streamSigmaLo` return `some σ` with `σ < 0` (the positive quotient `(1 − 2η)/(η⁻¹ + η) < η` is
moved below zero by `divDn`), and the GUARDED conversion refuses. Not a binary64 execution
(`ξ_acc = η⁻²` overflows); the binary64 analogue is the overflow path `ξ_acc = +∞`, argued in the
group-16c docstring of `BandFp.lean`. Proved (statement under review). -/
theorem streamSigmaLo_unguarded_neg :
    ∃ (B Xh : Matrix (Fin 1) (Fin 1) ℝ) (ρacc ξacc σ : ℝ),
      frobSq (Xh * B - 1) ≤ ρacc ∧ frobSq Xh ≤ ξacc ∧
      trivialModel.streamSigmaLo ρacc ξacc = some σ ∧ σ < 0 ∧
      trivialModel.streamSigmaLoGuarded ρacc ξacc = none := by
  set η := trivialModel.η with hη_def
  have hη0 : 0 < η := triv_η_pos
  have hη1 : η ≤ 1 / 1024 := triv_η_small
  have hηne : η ≠ 0 := hη0.ne'
  have hinv0 : 0 < η⁻¹ := inv_pos.mpr hη0
  have hsq : √(η⁻¹ * η⁻¹) = η⁻¹ := Real.sqrt_mul_self hinv0.le
  have hs : trivialModel.streamSigmaLo 0 (η⁻¹ * η⁻¹) =
      some ((1 - (0 + η) - η) / (η⁻¹ + η) - η) := by
    unfold streamSigmaLo
    have hnum : trivialModel.subDn 1 (trivialModel.sqrtUp 0) = 1 - (0 + η) - η := by
      simp only [subDn, sqrtUp, triv_fl, triv_succ, triv_pred, Real.sqrt_zero, ← hη_def]
    have hden : trivialModel.sqrtUp (η⁻¹ * η⁻¹) = η⁻¹ + η := by
      simp only [sqrtUp, triv_fl, triv_succ, ← hη_def, hsq]
    have g1 : ¬ (η⁻¹ * η⁻¹ ≤ 0) := not_le.mpr (by positivity)
    have g2 : ¬ (1 - (0 + η) - η ≤ 0) := by linarith
    rw [hnum, hden]
    simp only [g1, g2, ↓reduceIte, divDn, triv_fl, triv_pred, ← hη_def]
  have hneg : (1 - (0 + η) - η) / (η⁻¹ + η) - η < 0 := by
    have hd : 0 < η⁻¹ + η := by positivity
    have : (1 - (0 + η) - η) / (η⁻¹ + η) < η := by
      rw [div_lt_iff₀ hd, mul_add, mul_inv_cancel₀ hηne]
      nlinarith
    linarith
  refine ⟨Matrix.of fun _ _ => η, Matrix.of fun _ _ => η⁻¹, 0, η⁻¹ * η⁻¹, _, ?_, ?_, hs, hneg,
    trivialModel.streamSigmaLoGuarded_refuses hs hneg.le⟩
  · have hXB : (Matrix.of fun _ _ => η⁻¹) * (Matrix.of fun _ _ => η) =
        (1 : Matrix (Fin 1) (Fin 1) ℝ) := by
      ext i j
      rw [Matrix.mul_apply, Fin.sum_univ_one]
      simp only [Matrix.of_apply, Matrix.one_apply, Subsingleton.elim i j, ite_true]
      exact inv_mul_cancel₀ hηne
    rw [hXB, sub_self]
    simp [frobSq]
  · simp [frobSq, sq]

end QpKernelProofs

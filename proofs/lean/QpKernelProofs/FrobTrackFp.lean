import QpKernelProofs.FpRank
import QpKernelProofs.FpNecessity
import QpKernelProofs.RankRepair

/-!
# Group 13d. FROB-TRACK-FP (T-LU r5 §3.3) as written is REFUTED

Statement (T-LU r5 §3.3, Theorem FROB-TRACK-FP; PO FROB-TRACK-FP): "If the step does not FAIL then
`B′` is nonsingular and `Φ′_hi ≥ ‖B′⁻¹‖_F²`." The 7-step procedure is transcribed below
(`FT.step`), every operation as written; the step FAILs only on `a_lo ≤ 0` (there is no NaN/`+∞`
in the no-overflow model).

The proof's step "`(1 + ‖α₋‖²)‖z‖²/α_j² ≤ T₂` (numerator up, denominator down, all positive)" fails:
the denominator `a_lo ×dn a_lo` is NOT positive when `a_lo²` underflows — the same mechanism as the
`c_hi` defect fixed at `61aad73a5` (`chi_term_wrong_sign`): in EVERY model, `fl(a_lo·a_lo) = 0`
gives `a_lo ×dn a_lo = −η` and `T₂ < 0` (`ft_T2_wrong_sign`; in binary64 this happens for every
`0 < a_lo < 2⁻⁵³⁷·⁵`). A negative `T₂` is finite, so the step does not FAIL.

`ft_counterexample`: a complete run (`m = 1`, `B = [1]`, `a = [3η]`, exact inputs and zero residual
bounds, all valid) in the inhabitant `trivialModel`, where `a_lo = η`, `a_lo ×dn a_lo = η² − η < 0`,
and the step returns `Φ′_hi < 0 < ‖B′⁻¹‖_F²`. The fix the code already uses for `c_hi`:
`T₂ := ((1 +up A_hi) ×up (ζ_hi ×up ζ_hi)) /up a_lo /up a_lo` (two up-rounded quotients by the
positive `a_lo`), or FAIL when `a_lo ×dn a_lo ≤ 0`. The soundness of a corrected step is NOT proved
here.
-/

namespace QpKernelProofs

open Matrix

set_option linter.unusedSectionVars false
set_option linter.constructorNameAsVariable false
-- `trivialModel` carries `η = (1/2)^1074`; unfolding it exceeds the default recursion depth
set_option maxRecDepth 20000

namespace FPModel

variable (M : FPModel)

/-- `nrm2_hi` of a stored list. -/
noncomputable def nrm2HiL (xs : List ℝ) : ℝ := M.nrm2Hi (M.sumSquares xs) xs.length
/-- `nrm2_lo` of a stored list. -/
noncomputable def nrm2LoL (xs : List ℝ) : ℝ := M.nrm2Lo (M.sumSquares xs) xs.length

/-- The inputs of one FROB-TRACK-FP step (T-LU r5 §3.3): `Φ_hi`, the computed `α̂, ẑ, û`, the
residual bounds `ρ_α, ρ_z, ρ_u`, the exchanged column `j`. -/
structure FT (m : ℕ) where
  j : Fin m
  αh : Fin m → ℝ
  zh : Fin m → ℝ
  uh : Fin m → ℝ
  Φ : ℝ
  ρα : ℝ
  ρz : ℝ
  ρu : ℝ

namespace FT

variable {M} {m : ℕ} (I : FT m)

/-- Step 1: `β := sqrt_up(Φ_hi)`; `e_α := β ×up ρ_α`; `e_z := β ×up ρ_z`;
`e_u := β ×up (ρ_u +up e_z)`. -/
noncomputable def β (M : FPModel) : ℝ := M.sqrtUp I.Φ
noncomputable def eα (M : FPModel) : ℝ := M.mulUp (I.β M) I.ρα
noncomputable def ez (M : FPModel) : ℝ := M.mulUp (I.β M) I.ρz
noncomputable def eu (M : FPModel) : ℝ := M.mulUp (I.β M) (M.addUp I.ρu (I.ez M))
/-- Step 2: `ζ_lo := max(0, nrm2_lo(ẑ) −dn e_z)`; `ζ_hi := nrm2_hi(ẑ) +up e_z`. -/
noncomputable def ζlo (M : FPModel) : ℝ := max 0 (M.subDn (M.nrm2LoL (List.ofFn I.zh)) (I.ez M))
noncomputable def ζhi (M : FPModel) : ℝ := M.addUp (M.nrm2HiL (List.ofFn I.zh)) (I.ez M)
/-- Step 3: `a_lo := |α̂_j| −dn e_α`; `a_hi := |α̂_j| +up e_α`; `s := sign(α̂_j)`. -/
noncomputable def alo (M : FPModel) : ℝ := M.subDn |I.αh I.j| (I.eα M)
noncomputable def ahi (M : FPModel) : ℝ := M.addUp |I.αh I.j| (I.eα M)
noncomputable def s : ℝ := if 0 ≤ I.αh I.j then 1 else -1
/-- `α̂₋`, `û₋`: the entries other than `j`, in index order. -/
def am : List ℝ := ((List.finRange m).filter (· ≠ I.j)).map I.αh
def um : List ℝ := ((List.finRange m).filter (· ≠ I.j)).map I.uh
/-- Step 4: `n_α`, `n_u`, `A_hi := (n_α +up e_α) ×up (n_α +up e_α)`. -/
noncomputable def nα (M : FPModel) : ℝ := M.nrm2HiL I.am
noncomputable def nu (M : FPModel) : ℝ := M.nrm2HiL I.um
noncomputable def Ahi (M : FPModel) : ℝ :=
  M.mulUp (M.addUp (I.nα M) (I.eα M)) (M.addUp (I.nα M) (I.eα M))
/-- Step 5: `ŷ := fl(α̂₋ᵀû₋)`; `Y_lo := ((s·ŷ) −dn E_dot(m−1, n_α ×up n_u)) −dn
((n_α ×up e_u) +up (n_u ×up e_α) +up (e_α ×up e_u))`. -/
noncomputable def yh (M : FPModel) : ℝ :=
  M.flSumFrom 0 (List.zipWith (fun x y => M.fl (x * y)) I.am I.um)
noncomputable def Ylo (M : FPModel) : ℝ :=
  M.subDn (M.subDn (I.s * I.yh M) (M.eDot (m - 1) (M.mulUp (I.nα M) (I.nu M))))
    (M.addUp (M.addUp (M.mulUp (I.nα M) (I.eu M)) (M.mulUp (I.nu M) (I.eα M)))
      (M.mulUp (I.eα M) (I.eu M)))
/-- Step 6: `T₁ := Φ_hi −up (ζ_lo ×dn ζ_lo)`;
`T₂ := ((1 +up A_hi) ×up (ζ_hi ×up ζ_hi)) /up (a_lo ×dn a_lo)`;
`T₃ := −((2Y_lo) /dn a_hi)` if `Y_lo ≥ 0`, else `(−2Y_lo) /up a_lo`. -/
noncomputable def T1 (M : FPModel) : ℝ := M.subUp I.Φ (M.mulDn (I.ζlo M) (I.ζlo M))
noncomputable def N2 (M : FPModel) : ℝ := M.mulUp (M.addUp 1 (I.Ahi M)) (M.mulUp (I.ζhi M) (I.ζhi M))
noncomputable def T2 (M : FPModel) : ℝ := M.divUp (I.N2 M) (M.mulDn (I.alo M) (I.alo M))
noncomputable def T3 (M : FPModel) : ℝ :=
  if 0 ≤ I.Ylo M then -(M.divDn (2 * I.Ylo M) (I.ahi M)) else M.divUp (-2 * I.Ylo M) (I.alo M)
/-- Step 7 and the FAIL test of step 3: `Φ′_hi := (T₁ +up T₂) +up T₃`, `none` = FAIL. -/
noncomputable def step (M : FPModel) : Option ℝ :=
  if I.alo M ≤ 0 then none else some (M.addUp (M.addUp (I.T1 M) (I.T2 M)) (I.T3 M))

end FT

/-- **FROB-TRACK-FP, the wrong-signed denominator, in EVERY model**: if `a_lo²` rounds to `0`
(binary64: `0 < a_lo < 2⁻⁵³⁷·⁵`) and the numerator is `≥ η`, then `a_lo ×dn a_lo = −η` and
`T₂ < 0`, while the step does not FAIL (`a_lo > 0`). Proved (statement under review). -/
theorem ft_T2_wrong_sign {m : ℕ} (I : FT m) (h0 : M.fl (I.alo M * I.alo M) = 0)
    (hN : M.η ≤ I.N2 M) : M.mulDn (I.alo M) (I.alo M) = -M.η ∧ I.T2 M < 0 :=
  M.chi_term_wrong_sign h0 hN

end FPModel

section Counterexample

open FPModel

/-- The counterexample's inputs: `m = 1`, `j = 0`, `α̂ = [3η]`, `ẑ = û = [1]`, `Φ_hi = 1`, all
residual bounds `0`. -/
noncomputable def ftCx : FT 1 :=
  { j := 0, αh := fun _ => 3 * trivialModel.η, zh := fun _ => 1, uh := fun _ => 1, Φ := 1,
    ρα := 0, ρz := 0, ρu := 0 }

theorem triv_η_pos : 0 < trivialModel.η := trivialModel.η_pos
theorem triv_η_small : trivialModel.η ≤ 1 / 1024 :=
  trivialModel.η_le_u.trans ((trivialModel.u_le_pow (j := 10) (by norm_num)).trans (by norm_num))

/-- In `trivialModel` rounding is exact and `succ`/`pred` move by `η`. -/
theorem triv_fl (x : ℝ) : trivialModel.fl x = x := rfl
theorem triv_succ (x : ℝ) : trivialModel.succ x = x + trivialModel.η := rfl
theorem triv_pred (x : ℝ) : trivialModel.pred x = x - trivialModel.η := rfl

theorem triv_nrm2HiL_nonneg (xs : List ℝ) : 0 ≤ trivialModel.nrm2HiL xs := by
  simp only [nrm2HiL, nrm2Hi]
  exact (Real.sqrt_nonneg _).trans (trivialModel.sqrtUp_ge _)

theorem triv_gamma0 : trivialModel.gammaUp 0 = trivialModel.η := by
  simp [gammaUp, divUp, subDn, triv_fl, triv_succ, triv_pred]

theorem triv_nrm2HiL_nil : trivialModel.nrm2HiL [] ≤ 1 := by
  have hη := triv_η_pos
  have hη16 := triv_η_small
  simp only [nrm2HiL, nrm2Hi, sumSquares, List.map_nil, flSumFrom_nil, List.length_nil, triv_gamma0,
    sqrtUp, divUp, addUp, subDn, triv_fl, triv_succ, triv_pred, Nat.cast_zero, zero_mul, add_zero]
  have hD : 1 / 2 ≤ 1 - trivialModel.η - trivialModel.η := by linarith
  have h1 : (trivialModel.η) / (1 - trivialModel.η - trivialModel.η) ≤ 2 * trivialModel.η := by
    rw [div_le_iff₀ (by linarith)]; nlinarith
  have h2 : √((trivialModel.η) / (1 - trivialModel.η - trivialModel.η) + trivialModel.η) ≤ 1 / 2 := by
    rw [Real.sqrt_le_left (by norm_num)]; nlinarith
  have e : (0 : ℝ) + trivialModel.η = trivialModel.η := zero_add _
  rw [e]
  linarith

/-- **FROB-TRACK-FP REFUTED** (T-LU r5 §3.3): with valid inputs — `B = [1]`, `‖B⁻¹‖_F² = 1 ≤ Φ_hi`,
`α̂ = B⁻¹a`, `ẑ = B⁻ᵀe_0`, `û = B⁻¹ẑ` exactly (so the residual bounds `0` are valid), `a = [3η]` —
the step in `trivialModel` does NOT FAIL and returns `Φ′_hi < 0 < ‖B′⁻¹‖_F²`, `B′ = [3η]`.
Proved (statement under review). -/
theorem ft_counterexample :
    let B : Matrix (Fin 1) (Fin 1) ℝ := 1
    let a : Fin 1 → ℝ := fun _ => 3 * trivialModel.η
    frobSq B⁻¹ ≤ ftCx.Φ ∧ vn (B *ᵥ ftCx.αh - a) ≤ ftCx.ρα ∧
      vn (Bᵀ *ᵥ ftCx.zh - Pi.single ftCx.j 1) ≤ ftCx.ρz ∧ vn (B *ᵥ ftCx.uh - ftCx.zh) ≤ ftCx.ρu ∧
      ∃ Φ', ftCx.step trivialModel = some Φ' ∧ Φ' < 0 ∧ 0 < frobSq (B.updateCol ftCx.j a)⁻¹ := by
  intro B a
  have hη := triv_η_pos
  have hη16 := triv_η_small
  have hBinv : B⁻¹ = 1 := inv_one
  refine ⟨?_, ?_, ?_, ?_, ?_⟩
  · rw [hBinv]; simp [frobSq, ftCx]
  · simp [B, a, ftCx, vn]
  · have : (Bᵀ *ᵥ ftCx.zh - Pi.single ftCx.j 1) = 0 := by
      funext i; fin_cases i; simp [B, ftCx]
    rw [this]; simp [vn, ftCx]
  · simp [B, ftCx, vn]
  have h3 : |3 * trivialModel.η| = 3 * trivialModel.η := abs_of_pos (by linarith)
  -- the step, quantity by quantity
  have hβ : ftCx.β trivialModel = 1 + trivialModel.η := by
    simp [FT.β, ftCx, sqrtUp, triv_fl, triv_succ]
  have heα : ftCx.eα trivialModel = trivialModel.η := by
    simp [FT.eα, ftCx, mulUp, triv_fl, triv_succ]
  have hez : ftCx.ez trivialModel = trivialModel.η := by
    simp [FT.ez, ftCx, mulUp, triv_fl, triv_succ]
  have heu : ftCx.eu trivialModel = (1 + trivialModel.η) * (2 * trivialModel.η) + trivialModel.η := by
    simp only [FT.eu, mulUp, addUp, triv_fl, triv_succ]; rw [hβ, hez]; simp only [ftCx]; ring
  have halo : ftCx.alo trivialModel = trivialModel.η := by
    simp only [FT.alo, heα, subDn, triv_fl, triv_pred]
    simp only [ftCx, h3]; ring
  have hahi : ftCx.ahi trivialModel = 5 * trivialModel.η := by
    simp only [FT.ahi, heα, addUp, triv_fl, triv_succ]
    simp only [ftCx, h3]; ring
  have ham : ftCx.am = [] := by simp [FT.am, ftCx]
  have hum : ftCx.um = [] := by simp [FT.um, ftCx]
  have hnα : ftCx.nα trivialModel ≤ 1 := by simp only [FT.nα, ham]; exact triv_nrm2HiL_nil
  have hnu : ftCx.nu trivialModel ≤ 1 := by simp only [FT.nu, hum]; exact triv_nrm2HiL_nil
  have hnα0 : 0 ≤ ftCx.nα trivialModel := triv_nrm2HiL_nonneg _
  have hnu0 : 0 ≤ ftCx.nu trivialModel := triv_nrm2HiL_nonneg _
  have hyh : ftCx.yh trivialModel = 0 := by simp [FT.yh, ham, hum]
  -- ζ_hi ≥ 1 (BK-NRM upper bound for ẑ = [1])
  have hζhi : 1 ≤ ftCx.ζhi trivialModel := by
    have h := (trivialModel.nrm2_sound (List.ofFn ftCx.zh) (fun _ _ => trivial) (by simp)).2
    have hz : √((List.ofFn ftCx.zh).map (fun v => v * v)).sum = 1 := by simp [ftCx]
    rw [hz] at h
    simp only [FT.ζhi, hez, addUp, triv_fl, triv_succ, nrm2HiL]
    simp only [List.length_ofFn] at h ⊢
    linarith
  have hAhi : 0 ≤ ftCx.Ahi trivialModel := by
    simp only [FT.Ahi, mulUp, addUp, triv_fl, triv_succ]
    nlinarith [mul_self_nonneg (ftCx.nα trivialModel + ftCx.eα trivialModel + trivialModel.η)]
  have hN2 : 1 ≤ ftCx.N2 trivialModel := by
    simp only [FT.N2, mulUp, addUp, triv_fl, triv_succ]
    nlinarith [mul_le_mul hζhi hζhi zero_le_one (by linarith)]
  -- T₂ ≤ −1/η + η
  have hT2 : ftCx.T2 trivialModel ≤ -(1 / trivialModel.η) + trivialModel.η := by
    simp only [FT.T2, halo, mulDn, divUp, triv_fl, triv_succ, triv_pred]
    have hd : trivialModel.η * trivialModel.η - trivialModel.η < 0 := by nlinarith
    have : ftCx.N2 trivialModel / (trivialModel.η * trivialModel.η - trivialModel.η) ≤
        -(1 / trivialModel.η) := by
      rw [div_le_iff_of_neg hd]
      have : -(1 / trivialModel.η) * (trivialModel.η * trivialModel.η - trivialModel.η) =
          1 - trivialModel.η := by field_simp; ring
      rw [this]; linarith
    linarith
  -- T₁ ≤ 1 + 2η
  have hT1 : ftCx.T1 trivialModel ≤ 1 + 2 * trivialModel.η := by
    simp only [FT.T1, FPModel.subUp, mulDn, triv_fl, triv_succ, triv_pred]
    simp only [ftCx]
    nlinarith [mul_self_nonneg (ftCx.ζlo trivialModel)]
  -- T₃ ≤ 34 + η
  have hE0 : 0 ≤ trivialModel.eDot (1 - 1)
      (trivialModel.mulUp (ftCx.nα trivialModel) (ftCx.nu trivialModel)) := by
    simp only [show (1 : ℕ) - 1 = 0 from rfl, eDot, triv_gamma0, addUp, mulUp, triv_fl, triv_succ,
      Nat.cast_zero, zero_mul, add_zero]
    nlinarith [mul_nonneg hnα0 hnu0]
  have hE : trivialModel.eDot (1 - 1)
      (trivialModel.mulUp (ftCx.nα trivialModel) (ftCx.nu trivialModel)) ≤ 4 * trivialModel.η := by
    simp only [show (1 : ℕ) - 1 = 0 from rfl, eDot, triv_gamma0, addUp, mulUp, triv_fl, triv_succ,
      Nat.cast_zero, zero_mul, add_zero]
    nlinarith [mul_le_mul hnα hnu hnu0 zero_le_one,
      mul_le_mul_of_nonneg_left (show ftCx.nα trivialModel * ftCx.nu trivialModel + trivialModel.η ≤ 2
        by nlinarith [mul_le_mul hnα hnu hnu0 zero_le_one]) hη.le]
  have hW : trivialModel.addUp (trivialModel.addUp
      (trivialModel.mulUp (ftCx.nα trivialModel) (ftCx.eu trivialModel))
      (trivialModel.mulUp (ftCx.nu trivialModel) (ftCx.eα trivialModel)))
      (trivialModel.mulUp (ftCx.eα trivialModel) (ftCx.eu trivialModel)) ≤ 11 * trivialModel.η ∧
      0 ≤ trivialModel.addUp (trivialModel.addUp
      (trivialModel.mulUp (ftCx.nα trivialModel) (ftCx.eu trivialModel))
      (trivialModel.mulUp (ftCx.nu trivialModel) (ftCx.eα trivialModel)))
      (trivialModel.mulUp (ftCx.eα trivialModel) (ftCx.eu trivialModel)) := by
    simp only [addUp, mulUp, triv_fl, triv_succ, heu, heα]
    have he : (1 + trivialModel.η) * (2 * trivialModel.η) + trivialModel.η ≤ 4 * trivialModel.η := by
      nlinarith
    have he0 : 0 ≤ (1 + trivialModel.η) * (2 * trivialModel.η) + trivialModel.η := by positivity
    constructor
    · nlinarith [mul_le_mul hnα he he0 zero_le_one, mul_le_mul_of_nonneg_right hnu hη.le,
        mul_le_mul_of_nonneg_left he hη.le]
    · nlinarith [mul_nonneg hnα0 he0, mul_nonneg hnu0 hη.le, mul_nonneg hη.le he0]
  have hYlo : ftCx.Ylo trivialModel ≤ 0 ∧ -2 * ftCx.Ylo trivialModel ≤ 34 * trivialModel.η := by
    simp only [FT.Ylo, hyh, mul_zero, subDn, triv_fl, triv_pred]
    constructor <;> nlinarith [hW.1, hW.2]
  have hT3 : ftCx.T3 trivialModel ≤ 34 + trivialModel.η := by
    simp only [FT.T3]
    split_ifs with h
    · have : ftCx.Ylo trivialModel = 0 := le_antisymm hYlo.1 h
      simp only [this, mul_zero, divDn, triv_fl, triv_pred, zero_div, zero_sub, neg_neg]
      linarith
    · simp only [halo, divUp, triv_fl, triv_succ]
      have : -2 * ftCx.Ylo trivialModel / trivialModel.η ≤ 34 := by
        rw [div_le_iff₀ hη]; linarith [hYlo.2]
      linarith
  refine ⟨trivialModel.addUp (trivialModel.addUp (ftCx.T1 trivialModel) (ftCx.T2 trivialModel))
    (ftCx.T3 trivialModel), ?_, ?_, ?_⟩
  · simp only [FT.step, halo, not_le.mpr hη, ite_false]
  · simp only [addUp, triv_fl, triv_succ]
    have : (1024 : ℝ) ≤ 1 / trivialModel.η := by rw [le_div_iff₀ hη]; linarith
    linarith
  · -- B′ = [3η] is nonsingular and ‖B′⁻¹‖_F² > 0
    have hB' : B.updateCol ftCx.j a = Matrix.of fun _ _ => 3 * trivialModel.η := by
      ext i k; fin_cases i; fin_cases k; simp [B, a, ftCx, Matrix.updateCol_apply]
    rw [hB']
    have hinv : (Matrix.of fun (_ : Fin 1) (_ : Fin 1) => 3 * trivialModel.η)⁻¹ =
        Matrix.of fun _ _ => (3 * trivialModel.η)⁻¹ := by
      rw [Matrix.inv_eq_left_inv]
      ext i k; fin_cases i; fin_cases k
      simp [Matrix.mul_apply]; field_simp
    rw [hinv]
    simp only [frobSq, Matrix.of_apply, Finset.univ_unique, Finset.sum_singleton]
    have : (0 : ℝ) < (3 * trivialModel.η)⁻¹ := by positivity
    positivity

end Counterexample

end QpKernelProofs

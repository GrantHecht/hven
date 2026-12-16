import QpKernelProofs.FrobTrackFp

/-!
# Group 14b. The corrected FROB-TRACK-FP step is SOUND

The lead's corrected step (ruling 2026-12-14; the shape of the `c_hi` fix at `61aad73a5`): `T₂`
divides SEQUENTIALLY by the positive lower bound `a_lo` —
`T₂ := (((1 +up A_hi) ×up (ζ_hi ×up ζ_hi)) /up a_lo) /up a_lo` — never by the down-rounded square
`a_lo ×dn a_lo`, whose underflow to `pred(0) = −η` refuted the design step (`ft_T2_wrong_sign`,
`ft_counterexample`). The corrected step FAILS (liveness only) when `a_lo ≤ 0` or when any reported
upper bound (`Φ_hi`, `ρ_α`, `ρ_z`, `ρ_u`) is `≤ 0`. The ruling's "or non-finite" refusals have no
counterpart in the no-overflow model (`FpModel.lean` module docstring): they further narrow the
defined cases of the real code and cannot make a defined case unsound, so the theorem covers, as
everywhere in groups 9–13, executions in which no floating-point operation overflows.

`stepFix_sound`: on VALID inputs — `Φ_hi ≥ ‖B⁻¹‖_F²`, true residual bounds
(`ρ_α ≥ ‖Bα̂ − a‖`, `ρ_z ≥ ‖Bᵀẑ − e_j‖`, `ρ_u ≥ ‖Bû − ẑ‖`), entries of `α̂, ẑ, û` finite doubles,
`m ≤ 2²⁶` — a non-FAIL corrected step certifies `B′` (= `B` with column `j` replaced by `a`)
nonsingular and returns `Φ′_hi ≥ ‖B′⁻¹‖_F²`: Theorem FROB-TRACK-FP (T-LU r5 §3.3) with the
corrected `T₂` and FAIL set. `T₁`, `T₃` and every other operation are the design's, unchanged
(`FrobTrackFp.lean`).

The binary64 instance of the group 13d refutation (`B = [2³⁰]`, `a = [2⁻⁵¹⁰]`) is NOT formalized:
it needs a model inhabitant with genuine binary64 underflow (`fl(2⁻¹⁰⁸⁰) = 0`), which the abstract
model deliberately leaves unpinned; `ft_T2_wrong_sign` states the mechanism for every model with
`fl(a_lo²) = 0`.
-/

namespace QpKernelProofs

open Matrix

set_option linter.unusedSectionVars false

/-! ### Coordinate `j` dropped: T-LU's erased sums `Σ_{i≠j}` as plain `vn`/`⬝ᵥ` facts -/

section Dropj

variable {m : ℕ}

/-- `v` with coordinate `j` zeroed: the erased sums over `α₋, u₋` become `vn`/`⬝ᵥ` of `dropj j v`,
inheriting the triangle inequality and Cauchy–Schwarz from `VecNorm`. -/
def dropj (j : Fin m) (v : Fin m → ℝ) : Fin m → ℝ := fun i => if i = j then 0 else v i

theorem dropj_dot (j : Fin m) (f g : Fin m → ℝ) :
    dropj j f ⬝ᵥ dropj j g = ∑ i ∈ Finset.univ.erase j, f i * g i := by
  simp only [dotProduct]
  rw [← Finset.add_sum_erase Finset.univ (fun i => dropj j f i * dropj j g i)
    (Finset.mem_univ j)]
  have h0 : dropj j f j * dropj j g j = 0 := by simp [dropj]
  rw [h0, zero_add]
  refine Finset.sum_congr rfl fun i hi => ?_
  have hij := Finset.ne_of_mem_erase hi
  simp [dropj, hij]

theorem dropj_sub (j : Fin m) (f g : Fin m → ℝ) :
    dropj j f - dropj j g = dropj j (f - g) := by
  funext i
  simp only [dropj, Pi.sub_apply]
  split_ifs <;> simp

theorem vn_dropj_le (j : Fin m) (v : Fin m → ℝ) : vn (dropj j v) ≤ vn v := by
  show √(dropj j v ⬝ᵥ dropj j v) ≤ √(v ⬝ᵥ v)
  apply Real.sqrt_le_sqrt
  simp only [dotProduct]
  refine Finset.sum_le_sum fun i _ => ?_
  by_cases h : i = j
  · simp [dropj, h, mul_self_nonneg]
  · simp [dropj, h]

theorem abs_apply_le_vn {n : Type*} [Fintype n] (v : n → ℝ) (i : n) : |v i| ≤ vn v := by
  rw [← Real.sqrt_mul_self_eq_abs]
  show √(v i * v i) ≤ √(v ⬝ᵥ v)
  apply Real.sqrt_le_sqrt
  simp only [dotProduct]
  exact Finset.single_le_sum (f := fun k => v k * v k)
    (fun k _ => mul_self_nonneg (v k)) (Finset.mem_univ i)

theorem filterNe_toFinset (j : Fin m) :
    ((List.finRange m).filter (· ≠ j)).toFinset = Finset.univ.erase j := by
  ext i
  simp [List.mem_filter, Finset.mem_erase]

theorem filterNe_length (j : Fin m) :
    ((List.finRange m).filter (· ≠ j)).length = m - 1 := by
  have hnd : ((List.finRange m).filter (· ≠ j)).Nodup := (List.nodup_finRange m).filter _
  rw [← List.toFinset_card_of_nodup hnd, filterNe_toFinset,
    Finset.card_erase_of_mem (Finset.mem_univ j)]
  simp

theorem filterNe_map_sum (j : Fin m) (g : Fin m → ℝ) :
    (((List.finRange m).filter (· ≠ j)).map g).sum = ∑ i ∈ Finset.univ.erase j, g i := by
  have hnd : ((List.finRange m).filter (· ≠ j)).Nodup := (List.nodup_finRange m).filter _
  rw [← List.sum_toFinset _ hnd, filterNe_toFinset]

theorem zipWith_map_same {α β γ δ : Type*} (f : β → γ → δ) (g : α → β) (h : α → γ) :
    ∀ l : List α, List.zipWith f (l.map g) (l.map h) = l.map fun x => f (g x) (h x)
  | [] => rfl
  | a :: l => by
    simp only [List.map_cons, List.zipWith_cons_cons, zipWith_map_same f g h l]

theorem sum_map_const {α : Type*} (c : ℝ) :
    ∀ l : List α, (l.map fun _ => c).sum = l.length * c
  | [] => by simp
  | a :: l => by
    simp only [List.map_cons, List.sum_cons, List.length_cons, sum_map_const c l]
    push_cast
    ring

end Dropj

namespace FPModel

namespace FT

variable {m : ℕ} (I : FT m)

/-- The corrected `T₂` (lead ruling 2026-12-14; the `c_hi` fix shape): sequential up-rounded
division by the positive lower bound `a_lo`, never by the down-rounded `a_lo ×dn a_lo`. -/
noncomputable def T2fix (M : FPModel) : ℝ := M.divUp (M.divUp (I.N2 M) (I.alo M)) (I.alo M)

/-- The corrected step: FAIL (`none`, liveness only) when `a_lo ≤ 0` or when any reported upper
bound is `≤ 0`; the ruling's non-finiteness refusals are outside the no-overflow model. Otherwise
`Φ′_hi := (T₁ +up T₂fix) +up T₃` with the design's `T₁`, `T₃`. -/
noncomputable def stepFix (M : FPModel) : Option ℝ :=
  if I.alo M ≤ 0 ∨ I.Φ ≤ 0 ∨ I.ρα ≤ 0 ∨ I.ρz ≤ 0 ∨ I.ρu ≤ 0 then none
  else some (M.addUp (M.addUp (I.T1 M) (I.T2fix M)) (I.T3 M))

end FT

variable (M : FPModel)

/-- **The corrected FROB-TRACK-FP step is sound** (T-LU r5 §3.3 with the lead's corrected `T₂` and
FAIL set, ruling 2026-12-14): on valid inputs — `B` nonsingular, `Φ_hi ≥ ‖B⁻¹‖_F²`, true residual
bounds, entries of `α̂, ẑ, û` finite doubles, `m ≤ 2²⁶` — a non-FAIL step certifies `B′`
nonsingular and returns `Φ′_hi ≥ ‖B′⁻¹‖_F²`. No-overflow executions only (module docstring).
Proved (statement under review). -/
theorem stepFix_sound {m : ℕ} (I : FT m) {B : Matrix (Fin m) (Fin m) ℝ} (hB : IsUnit B.det)
    (a : Fin m → ℝ) (hm : m ≤ 2 ^ 26)
    (hrepα : ∀ i, M.rep (I.αh i)) (hrepz : ∀ i, M.rep (I.zh i)) (hrepu : ∀ i, M.rep (I.uh i))
    (hΦ : frobSq B⁻¹ ≤ I.Φ)
    (hρα : vn (B *ᵥ I.αh - a) ≤ I.ρα)
    (hρz : vn (Bᵀ *ᵥ I.zh - Pi.single I.j 1) ≤ I.ρz)
    (hρu : vn (B *ᵥ I.uh - I.zh) ≤ I.ρu)
    {Φ' : ℝ} (hstep : I.stepFix M = some Φ') :
    IsUnit (B.updateCol I.j a).det ∧ frobSq (B.updateCol I.j a)⁻¹ ≤ Φ' := by
  classical
  have hm1 : m - 1 ≤ 2 ^ 26 := le_trans (Nat.sub_le m 1) hm
  -- unpack the step
  simp only [FT.stepFix] at hstep
  split_ifs at hstep with hfail
  push Not at hfail
  obtain ⟨halo, -, -, -, -⟩ := hfail
  have hΦ'eq : M.addUp (M.addUp (I.T1 M) (I.T2fix M)) (I.T3 M) = Φ' := Option.some.inj hstep
  -- the true vectors of the exact identity
  set α : Fin m → ℝ := B⁻¹ *ᵥ a with hα_def
  set z : Fin m → ℝ := B⁻¹ᵀ *ᵥ Pi.single I.j 1 with hz_def
  set u : Fin m → ℝ := B⁻¹ *ᵥ z with hu_def
  -- β ≥ ‖B⁻¹‖_F
  have hβ : frob B⁻¹ ≤ I.β M := by
    have h1 : frob B⁻¹ ≤ √I.Φ := by rw [frob]; exact Real.sqrt_le_sqrt hΦ
    exact h1.trans (M.sqrtUp_ge _)
  have hβ0 : 0 ≤ I.β M := (frob_nonneg _).trans hβ
  -- the three error-vector bounds (Claim OUT on each product and sum)
  have herrα : vn (α - I.αh) ≤ I.eα M := by
    have he : α - I.αh = B⁻¹ *ᵥ (a - B *ᵥ I.αh) := by
      rw [mulVec_sub, mulVec_mulVec, nonsing_inv_mul _ hB, one_mulVec, ← hα_def]
    calc vn (α - I.αh) = vn (B⁻¹ *ᵥ (a - B *ᵥ I.αh)) := by rw [he]
      _ ≤ frob B⁻¹ * vn (a - B *ᵥ I.αh) := vn_mulVec_le _ _
      _ = frob B⁻¹ * vn (B *ᵥ I.αh - a) := by rw [← neg_sub (B *ᵥ I.αh) a, vn_neg]
      _ ≤ I.β M * I.ρα := mul_le_mul hβ hρα (vn_nonneg _) hβ0
      _ ≤ I.eα M := M.mulUp_ge _ _
  have heα0 : 0 ≤ I.eα M := (vn_nonneg _).trans herrα
  have herrz : vn (z - I.zh) ≤ I.ez M := by
    have hTinv : B⁻¹ᵀ * Bᵀ = 1 := by
      rw [← transpose_mul, mul_nonsing_inv _ hB, transpose_one]
    have he : z - I.zh = B⁻¹ᵀ *ᵥ (Pi.single I.j 1 - Bᵀ *ᵥ I.zh) := by
      rw [mulVec_sub, mulVec_mulVec, hTinv, one_mulVec, ← hz_def]
    have hfrobT : frob B⁻¹ᵀ = frob B⁻¹ := by
      rw [frob, frob]
      congr 1
      simp only [frobSq, transpose_apply]
      exact Finset.sum_comm.symm
    calc vn (z - I.zh) = vn (B⁻¹ᵀ *ᵥ (Pi.single I.j 1 - Bᵀ *ᵥ I.zh)) := by rw [he]
      _ ≤ frob B⁻¹ᵀ * vn (Pi.single I.j 1 - Bᵀ *ᵥ I.zh) := vn_mulVec_le _ _
      _ = frob B⁻¹ * vn (Bᵀ *ᵥ I.zh - Pi.single I.j 1) := by
          rw [hfrobT, ← neg_sub (Bᵀ *ᵥ I.zh) (Pi.single I.j 1), vn_neg]
      _ ≤ I.β M * I.ρz := mul_le_mul hβ hρz (vn_nonneg _) hβ0
      _ ≤ I.ez M := M.mulUp_ge _ _
  have hez0 : 0 ≤ I.ez M := (vn_nonneg _).trans herrz
  have herru : vn (u - I.uh) ≤ I.eu M := by
    have hcomb : (I.zh - B *ᵥ I.uh) + (z - I.zh) = z - B *ᵥ I.uh := by abel
    have hBBi : B⁻¹ *ᵥ (B *ᵥ I.uh) = I.uh := by
      rw [mulVec_mulVec, nonsing_inv_mul _ hB, one_mulVec]
    have he : u - I.uh = B⁻¹ *ᵥ (z - B *ᵥ I.uh) := by
      rw [mulVec_sub, hBBi, ← hu_def]
    calc vn (u - I.uh) = vn (B⁻¹ *ᵥ ((I.zh - B *ᵥ I.uh) + (z - I.zh))) := by rw [hcomb, ← he]
      _ ≤ frob B⁻¹ * vn ((I.zh - B *ᵥ I.uh) + (z - I.zh)) := vn_mulVec_le _ _
      _ ≤ frob B⁻¹ * (vn (I.zh - B *ᵥ I.uh) + vn (z - I.zh)) :=
          mul_le_mul_of_nonneg_left (vn_add_le _ _) (frob_nonneg _)
      _ ≤ I.β M * (I.ρu + I.ez M) := by
          have h1 : vn (I.zh - B *ᵥ I.uh) ≤ I.ρu := by
            rw [← neg_sub (B *ᵥ I.uh) I.zh, vn_neg]; exact hρu
          exact mul_le_mul hβ (add_le_add h1 herrz)
            (add_nonneg (vn_nonneg _) (vn_nonneg _)) hβ0
      _ ≤ I.β M * M.addUp I.ρu (I.ez M) :=
          mul_le_mul_of_nonneg_left (M.addUp_ge _ _) hβ0
      _ ≤ I.eu M := M.mulUp_ge _ _
  have heu0 : 0 ≤ I.eu M := (vn_nonneg _).trans herru
  -- BK-NRM on the stored ẑ
  have hzlist := M.nrm2_sound (List.ofFn I.zh)
    (fun x hx => by obtain ⟨i, rfl⟩ := List.mem_ofFn.mp hx; exact hrepz i)
    (by simpa using hm)
  have hzsum : (((List.ofFn I.zh).map fun v => v * v).sum) = I.zh ⬝ᵥ I.zh := by
    rw [List.map_ofFn, List.sum_ofFn]
    simp [Function.comp_def, dotProduct]
  have hnzLo : M.nrm2LoL (List.ofFn I.zh) ≤ vn I.zh := by
    have h := hzlist.1
    rw [hzsum] at h
    exact h
  have hnzHi : vn I.zh ≤ M.nrm2HiL (List.ofFn I.zh) := by
    have h := hzlist.2
    rw [hzsum] at h
    exact h
  -- ζ_lo ≤ ‖z‖ ≤ ζ_hi
  have hvnz_ub : vn z ≤ vn I.zh + I.ez M := by
    have h1 := vn_add_le I.zh (z - I.zh)
    have h2 : I.zh + (z - I.zh) = z := by abel
    rw [h2] at h1
    linarith [herrz]
  have hvnzh_ub : vn I.zh ≤ vn z + I.ez M := by
    have h1 := vn_add_le z (I.zh - z)
    have h2 : z + (I.zh - z) = I.zh := by abel
    have h3 : vn (I.zh - z) ≤ I.ez M := by rw [← neg_sub z I.zh, vn_neg]; exact herrz
    rw [h2] at h1
    linarith
  have hvz0 : 0 ≤ vn z := vn_nonneg z
  have hζlo : I.ζlo M ≤ vn z := by
    show max 0 (M.subDn (M.nrm2LoL (List.ofFn I.zh)) (I.ez M)) ≤ vn z
    apply max_le hvz0
    have h1 := M.subDn_le (M.nrm2LoL (List.ofFn I.zh)) (I.ez M)
    linarith [hnzLo, hvnzh_ub]
  have hζlo0 : 0 ≤ I.ζlo M := le_max_left _ _
  have hζhi : vn z ≤ I.ζhi M := by
    have h1 : M.nrm2HiL (List.ofFn I.zh) + I.ez M ≤ I.ζhi M := M.addUp_ge _ _
    linarith [hnzHi, hvnz_ub]
  -- α_j: the two-sided bound and the sign
  have habsj : |α I.j - I.αh I.j| ≤ I.eα M := by
    have h1 : |(α - I.αh) I.j| ≤ vn (α - I.αh) := abs_apply_le_vn _ _
    simp only [Pi.sub_apply] at h1
    exact h1.trans herrα
  have halo_le : I.alo M ≤ |α I.j| := by
    have h1 : I.alo M ≤ |I.αh I.j| - I.eα M := M.subDn_le _ _
    have h3 := abs_sub_abs_le_abs_sub (I.αh I.j) (α I.j)
    have h4 : |I.αh I.j - α I.j| ≤ I.eα M := by rw [abs_sub_comm]; exact habsj
    linarith
  have hαj_pos : 0 < |α I.j| := lt_of_lt_of_le halo halo_le
  have hαj_ne : α I.j ≠ 0 := fun h => by
    rw [h, abs_zero] at hαj_pos
    exact lt_irrefl 0 hαj_pos
  have hahi_ge : |α I.j| ≤ I.ahi M := by
    have h1 : |I.αh I.j| + I.eα M ≤ I.ahi M := M.addUp_ge _ _
    have h3 := abs_sub_abs_le_abs_sub (α I.j) (I.αh I.j)
    linarith [habsj]
  have heα_lt : I.eα M < |I.αh I.j| := by
    have h1 : I.alo M ≤ |I.αh I.j| - I.eα M := M.subDn_le _ _
    linarith
  have hsign : I.s * α I.j = |α I.j| := by
    simp only [FT.s]
    split_ifs with h
    · have h3 : I.eα M < I.αh I.j := by rwa [abs_of_nonneg h] at heα_lt
      have h4 := (abs_le.mp habsj).1
      have h2 : 0 < α I.j := by linarith
      rw [one_mul, abs_of_pos h2]
    · have hneg : I.αh I.j < 0 := not_le.mp h
      have h3 : I.eα M < -I.αh I.j := by rwa [abs_of_neg hneg] at heα_lt
      have h4 := (abs_le.mp habsj).2
      have h2 : α I.j < 0 := by linarith
      rw [abs_of_neg h2]
      ring
  have hs_sq : I.s * I.s = 1 := by simp only [FT.s]; split_ifs <;> norm_num
  have hs_ne : I.s ≠ 0 := fun h => by rw [h, zero_mul] at hs_sq; exact zero_ne_one hs_sq
  have hs_abs : |I.s| = 1 := by simp only [FT.s]; split_ifs <;> simp
  -- the erased-index lists am, um: norms through BK-NRM
  have hamrep : ∀ x ∈ I.am, M.rep x := fun x hx => by
    obtain ⟨i, -, rfl⟩ := List.mem_map.mp hx
    exact hrepα i
  have humrep : ∀ x ∈ I.um, M.rep x := fun x hx => by
    obtain ⟨i, -, rfl⟩ := List.mem_map.mp hx
    exact hrepu i
  have hamlen : I.am.length = m - 1 := by
    simp only [FT.am, List.length_map]
    exact filterNe_length I.j
  have humlen : I.um.length = m - 1 := by
    simp only [FT.um, List.length_map]
    exact filterNe_length I.j
  have hamsq : ((I.am.map fun v => v * v).sum) = dropj I.j I.αh ⬝ᵥ dropj I.j I.αh := by
    rw [dropj_dot]
    simp only [FT.am, List.map_map, Function.comp_def]
    exact filterNe_map_sum I.j fun i => I.αh i * I.αh i
  have humsq : ((I.um.map fun v => v * v).sum) = dropj I.j I.uh ⬝ᵥ dropj I.j I.uh := by
    rw [dropj_dot]
    simp only [FT.um, List.map_map, Function.comp_def]
    exact filterNe_map_sum I.j fun i => I.uh i * I.uh i
  have hnα : vn (dropj I.j I.αh) ≤ I.nα M := by
    have h := (M.nrm2_sound I.am hamrep (by rw [hamlen]; exact hm1)).2
    rw [hamsq] at h
    exact h
  have hnu : vn (dropj I.j I.uh) ≤ I.nu M := by
    have h := (M.nrm2_sound I.um humrep (by rw [humlen]; exact hm1)).2
    rw [humsq] at h
    exact h
  have hnα0 : 0 ≤ I.nα M := (vn_nonneg _).trans hnα
  have hnu0 : 0 ≤ I.nu M := (vn_nonneg _).trans hnu
  have herrαE : vn (dropj I.j (α - I.αh)) ≤ I.eα M := (vn_dropj_le _ _).trans herrα
  have herruE : vn (dropj I.j (u - I.uh)) ≤ I.eu M := (vn_dropj_le _ _).trans herru
  -- A_hi ≥ ‖α₋‖²
  have hdropα : vn (dropj I.j α) ≤ I.nα M + I.eα M := by
    have h1 : dropj I.j α = dropj I.j I.αh + dropj I.j (α - I.αh) := by
      have h2 := dropj_sub I.j α I.αh
      funext i
      have h3 := congrFun h2 i
      simp only [Pi.sub_apply] at h3
      simp only [Pi.add_apply]
      linarith
    rw [h1]
    exact (vn_add_le _ _).trans (add_le_add hnα herrαE)
  have hS2sum0 : 0 ≤ ∑ i ∈ Finset.univ.erase I.j, α i ^ 2 :=
    Finset.sum_nonneg fun i _ => sq_nonneg _
  have hS2 : ∑ i ∈ Finset.univ.erase I.j, α i ^ 2 ≤ I.Ahi M := by
    have h1 : ∑ i ∈ Finset.univ.erase I.j, α i ^ 2 = vn (dropj I.j α) ^ 2 := by
      rw [vn_sq, dropj_dot]
      exact Finset.sum_congr rfl fun i _ => pow_two (α i)
    have h2 := M.addUp_ge (I.nα M) (I.eα M)
    have h4 : vn (dropj I.j α) ≤ M.addUp (I.nα M) (I.eα M) := by linarith [hdropα]
    have h5 := vn_nonneg (dropj I.j α)
    have h6 := M.mulUp_ge (M.addUp (I.nα M) (I.eα M)) (M.addUp (I.nα M) (I.eα M))
    rw [h1]
    show vn (dropj I.j α) ^ 2 ≤
      M.mulUp (M.addUp (I.nα M) (I.eα M)) (M.addUp (I.nα M) (I.eα M))
    have h7 : vn (dropj I.j α) ^ 2 ≤
        M.addUp (I.nα M) (I.eα M) * M.addUp (I.nα M) (I.eα M) := by
      rw [pow_two]
      exact mul_le_mul h4 h4 h5 (h5.trans h4)
    linarith [h6, h7]
  have hAhi0 : 0 ≤ I.Ahi M := hS2sum0.trans hS2
  -- N₂ ≥ (1 + ‖α₋‖²)‖z‖²
  have hzz0 : 0 ≤ z ⬝ᵥ z := dot_self_nonneg z
  have hzz : z ⬝ᵥ z ≤ M.mulUp (I.ζhi M) (I.ζhi M) := by
    have h1 : z ⬝ᵥ z = vn z * vn z := by rw [← vn_sq z, pow_two]
    have h2 : vn z * vn z ≤ I.ζhi M * I.ζhi M :=
      mul_le_mul hζhi hζhi hvz0 (hvz0.trans hζhi)
    have h6 := M.mulUp_ge (I.ζhi M) (I.ζhi M)
    linarith [h1, h2, h6]
  have hN2 : (1 + ∑ i ∈ Finset.univ.erase I.j, α i ^ 2) * (z ⬝ᵥ z) ≤ I.N2 M := by
    have hone : 1 + ∑ i ∈ Finset.univ.erase I.j, α i ^ 2 ≤ M.addUp 1 (I.Ahi M) := by
      have := M.addUp_ge 1 (I.Ahi M)
      linarith [hS2]
    have h6 := M.mulUp_ge (M.addUp 1 (I.Ahi M)) (M.mulUp (I.ζhi M) (I.ζhi M))
    have hmul : (1 + ∑ i ∈ Finset.univ.erase I.j, α i ^ 2) * (z ⬝ᵥ z) ≤
        M.addUp 1 (I.Ahi M) * M.mulUp (I.ζhi M) (I.ζhi M) :=
      mul_le_mul hone hzz hzz0 (by linarith [hS2sum0])
    show (1 + ∑ i ∈ Finset.univ.erase I.j, α i ^ 2) * (z ⬝ᵥ z) ≤
      M.mulUp (M.addUp 1 (I.Ahi M)) (M.mulUp (I.ζhi M) (I.ζhi M))
    linarith
  have hN20 : 0 ≤ I.N2 M :=
    le_trans (mul_nonneg (by linarith [hS2sum0]) hzz0) hN2
  -- T₁ ≥ ‖B⁻¹‖_F² − ‖z‖²
  have hT1 : frobSq B⁻¹ - z ⬝ᵥ z ≤ I.T1 M := by
    have h1 := M.mulDn_le (I.ζlo M) (I.ζlo M)
    have h2 : I.ζlo M * I.ζlo M ≤ z ⬝ᵥ z := by
      have h3 : z ⬝ᵥ z = vn z * vn z := by rw [← vn_sq z, pow_two]
      have h4 : I.ζlo M * I.ζlo M ≤ vn z * vn z := mul_le_mul hζlo hζlo hζlo0 hvz0
      linarith [h3, h4]
    have h3 : I.Φ - M.mulDn (I.ζlo M) (I.ζlo M) ≤ I.T1 M := M.subUp_ge _ _
    linarith
  -- T₂fix ≥ (1 + ‖α₋‖²)‖z‖²/α_j²
  have hαj2_pos : 0 < α I.j ^ 2 := by
    rw [← sq_abs]
    exact pow_pos hαj_pos 2
  have halo2 : I.alo M * I.alo M ≤ α I.j ^ 2 := by
    rw [← sq_abs (α I.j), pow_two]
    exact mul_le_mul halo_le halo_le halo.le (halo.le.trans halo_le)
  have hT2 : (1 + ∑ i ∈ Finset.univ.erase I.j, α i ^ 2) * (z ⬝ᵥ z) / α I.j ^ 2 ≤
      I.T2fix M := by
    have hq1 : (1 + ∑ i ∈ Finset.univ.erase I.j, α i ^ 2) * (z ⬝ᵥ z) / α I.j ^ 2 ≤
        I.N2 M / (I.alo M * I.alo M) := by
      rw [div_le_div_iff₀ hαj2_pos (mul_pos halo halo)]
      exact mul_le_mul hN2 halo2 (mul_pos halo halo).le hN20
    have hq2 : I.N2 M / (I.alo M * I.alo M) ≤ I.T2fix M := by
      rw [← div_div]
      have h2 := M.divUp_ge (I.N2 M) (I.alo M)
      have h3 : I.N2 M / I.alo M / I.alo M ≤ M.divUp (I.N2 M) (I.alo M) / I.alo M :=
        div_le_div_of_nonneg_right h2 halo.le
      have h4 : M.divUp (I.N2 M) (I.alo M) / I.alo M ≤ I.T2fix M :=
        M.divUp_ge (M.divUp (I.N2 M) (I.alo M)) (I.alo M)
      linarith
    exact hq1.trans hq2
  -- BK-DOT: |ŷ − α̂₋ᵀû₋| ≤ E_dot(m−1, n_α ×up n_u)
  set L : List (ℝ × ℝ × ℝ) :=
    ((List.finRange m).filter (· ≠ I.j)).map
      fun i => (I.αh i * I.uh i, M.fl (I.αh i * I.uh i), M.η / 2) with hL
  have hLabs : ∀ t ∈ L, M.AbsTerm t := by
    intro t ht
    rw [hL] at ht
    obtain ⟨i, -, rfl⟩ := List.mem_map.mp ht
    exact ⟨M.fl_rep _, M.fl_err _, by linarith [M.η_pos]⟩
  have hLlen : L.length = m - 1 := by
    rw [hL, List.length_map, filterNe_length]
  have hyh_eq : I.yh M = M.flSumFrom 0 (L.map fun t => t.2.1) := by
    rw [hL]
    simp only [FT.yh, FT.am, FT.um, List.map_map, Function.comp_def]
    rw [zipWith_map_same]
  have hmap_t1 : (L.map fun t => t.1).sum =
      ∑ i ∈ Finset.univ.erase I.j, I.αh i * I.uh i := by
    rw [hL, List.map_map]
    exact filterNe_map_sum I.j fun i => I.αh i * I.uh i
  have hmap_abs : (L.map fun t => |t.1|).sum =
      ∑ i ∈ Finset.univ.erase I.j, |I.αh i * I.uh i| := by
    rw [hL, List.map_map]
    exact filterNe_map_sum I.j fun i => |I.αh i * I.uh i|
  have hmap_e : (L.map fun t => t.2.2).sum = ((m - 1 : ℕ) : ℝ) * (M.η / 2) := by
    rw [hL, List.map_map]
    have h1 : ((List.finRange m).filter (· ≠ I.j)).map
        ((fun t : ℝ × ℝ × ℝ => t.2.2) ∘
          fun i => (I.αh i * I.uh i, M.fl (I.αh i * I.uh i), M.η / 2)) =
        ((List.finRange m).filter (· ≠ I.j)).map fun _ => M.η / 2 := rfl
    rw [h1, sum_map_const, filterNe_length]
  have hT0 : 0 ≤ ∑ i ∈ Finset.univ.erase I.j, |I.αh i * I.uh i| :=
    Finset.sum_nonneg fun i _ => abs_nonneg _
  have habs_vn : ∀ v : Fin m → ℝ, vn (dropj I.j fun i => |v i|) = vn (dropj I.j v) := by
    intro v
    show √((dropj I.j fun i => |v i|) ⬝ᵥ (dropj I.j fun i => |v i|)) =
      √(dropj I.j v ⬝ᵥ dropj I.j v)
    congr 1
    simp only [dotProduct]
    refine Finset.sum_congr rfl fun i _ => ?_
    by_cases h : i = I.j
    · simp [dropj, h]
    · simp [dropj, h, abs_mul_abs_self]
  have hTP : ∑ i ∈ Finset.univ.erase I.j, |I.αh i * I.uh i| ≤
      M.mulUp (I.nα M) (I.nu M) := by
    have h1 : ∑ i ∈ Finset.univ.erase I.j, |I.αh i * I.uh i| =
        (dropj I.j fun i => |I.αh i|) ⬝ᵥ (dropj I.j fun i => |I.uh i|) := by
      rw [dropj_dot]
      exact Finset.sum_congr rfl fun i _ => abs_mul _ _
    have h2 : (dropj I.j fun i => |I.αh i|) ⬝ᵥ (dropj I.j fun i => |I.uh i|) ≤
        vn (dropj I.j I.αh) * vn (dropj I.j I.uh) := by
      calc (dropj I.j fun i => |I.αh i|) ⬝ᵥ (dropj I.j fun i => |I.uh i|)
          ≤ |(dropj I.j fun i => |I.αh i|) ⬝ᵥ (dropj I.j fun i => |I.uh i|)| := le_abs_self _
        _ ≤ vn (dropj I.j fun i => |I.αh i|) * vn (dropj I.j fun i => |I.uh i|) :=
            abs_dot_le _ _
        _ = vn (dropj I.j I.αh) * vn (dropj I.j I.uh) := by rw [habs_vn, habs_vn]
    have h5 : vn (dropj I.j I.αh) * vn (dropj I.j I.uh) ≤ I.nα M * I.nu M :=
      mul_le_mul hnα hnu (vn_nonneg _) hnα0
    have h4 := M.mulUp_ge (I.nα M) (I.nu M)
    linarith
  have hyerr : |I.yh M - ∑ i ∈ Finset.univ.erase I.j, I.αh i * I.uh i| ≤
      M.eDot (m - 1) (M.mulUp (I.nα M) (I.nu M)) := by
    have h1 := M.flSum_abs L hLabs
    rw [hmap_t1, hmap_abs, hmap_e, hLlen, ← hyh_eq] at h1
    have h2 := M.eDot_ge (N := m - 1) hm1 hT0 hTP
    linarith
  -- |α₋ᵀu₋ − α̂₋ᵀû₋| ≤ W
  set W : ℝ := M.addUp (M.addUp (M.mulUp (I.nα M) (I.eu M)) (M.mulUp (I.nu M) (I.eα M)))
      (M.mulUp (I.eα M) (I.eu M)) with hW_def
  have hdot_err : |(∑ i ∈ Finset.univ.erase I.j, α i * u i) -
      ∑ i ∈ Finset.univ.erase I.j, I.αh i * I.uh i| ≤ W := by
    have hsplit : (∑ i ∈ Finset.univ.erase I.j, α i * u i) -
        ∑ i ∈ Finset.univ.erase I.j, I.αh i * I.uh i =
        dropj I.j I.αh ⬝ᵥ dropj I.j (u - I.uh) + dropj I.j (α - I.αh) ⬝ᵥ dropj I.j I.uh +
          dropj I.j (α - I.αh) ⬝ᵥ dropj I.j (u - I.uh) := by
      rw [dropj_dot, dropj_dot, dropj_dot, ← Finset.sum_add_distrib, ← Finset.sum_add_distrib,
        ← Finset.sum_sub_distrib]
      refine Finset.sum_congr rfl fun i _ => ?_
      simp only [Pi.sub_apply]
      ring
    have t1 : |dropj I.j I.αh ⬝ᵥ dropj I.j (u - I.uh)| ≤ I.nα M * I.eu M :=
      (abs_dot_le _ _).trans (mul_le_mul hnα herruE (vn_nonneg _) hnα0)
    have t2 : |dropj I.j (α - I.αh) ⬝ᵥ dropj I.j I.uh| ≤ I.nu M * I.eα M := by
      rw [mul_comm]
      exact (abs_dot_le _ _).trans (mul_le_mul herrαE hnu (vn_nonneg _) heα0)
    have t3 : |dropj I.j (α - I.αh) ⬝ᵥ dropj I.j (u - I.uh)| ≤ I.eα M * I.eu M :=
      (abs_dot_le _ _).trans (mul_le_mul herrαE herruE (vn_nonneg _) heα0)
    rw [hsplit]
    have habs2 := abs_add_le (dropj I.j I.αh ⬝ᵥ dropj I.j (u - I.uh))
      (dropj I.j (α - I.αh) ⬝ᵥ dropj I.j I.uh)
    have habs3 := abs_add_le (dropj I.j I.αh ⬝ᵥ dropj I.j (u - I.uh) +
      dropj I.j (α - I.αh) ⬝ᵥ dropj I.j I.uh) (dropj I.j (α - I.αh) ⬝ᵥ dropj I.j (u - I.uh))
    have g1 := M.mulUp_ge (I.nα M) (I.eu M)
    have g2 := M.mulUp_ge (I.nu M) (I.eα M)
    have g3 := M.mulUp_ge (I.eα M) (I.eu M)
    have g4 := M.addUp_ge (M.mulUp (I.nα M) (I.eu M)) (M.mulUp (I.nu M) (I.eα M))
    have g5 := M.addUp_ge (M.addUp (M.mulUp (I.nα M) (I.eu M)) (M.mulUp (I.nu M) (I.eα M)))
      (M.mulUp (I.eα M) (I.eu M))
    rw [hW_def]
    linarith
  -- Y_lo ≤ s·α₋ᵀu₋
  set S1 : ℝ := ∑ i ∈ Finset.univ.erase I.j, α i * u i with hS1_def
  have hYlo_le : I.Ylo M ≤ I.s * S1 := by
    have h1 := M.subDn_le (I.s * I.yh M) (M.eDot (m - 1) (M.mulUp (I.nα M) (I.nu M)))
    have h2 := M.subDn_le
      (M.subDn (I.s * I.yh M) (M.eDot (m - 1) (M.mulUp (I.nα M) (I.nu M)))) W
    have e1 : I.s * I.yh M - I.s * (∑ i ∈ Finset.univ.erase I.j, I.αh i * I.uh i) ≤
        M.eDot (m - 1) (M.mulUp (I.nα M) (I.nu M)) := by
      have h3 : I.s * I.yh M - I.s * (∑ i ∈ Finset.univ.erase I.j, I.αh i * I.uh i) =
          I.s * (I.yh M - ∑ i ∈ Finset.univ.erase I.j, I.αh i * I.uh i) := by ring
      rw [h3]
      calc I.s * (I.yh M - ∑ i ∈ Finset.univ.erase I.j, I.αh i * I.uh i)
          ≤ |I.s * (I.yh M - ∑ i ∈ Finset.univ.erase I.j, I.αh i * I.uh i)| := le_abs_self _
        _ = |I.yh M - ∑ i ∈ Finset.univ.erase I.j, I.αh i * I.uh i| := by
            rw [abs_mul, hs_abs, one_mul]
        _ ≤ _ := hyerr
    have e2 : I.s * (∑ i ∈ Finset.univ.erase I.j, I.αh i * I.uh i) - I.s * S1 ≤ W := by
      have h3 : I.s * (∑ i ∈ Finset.univ.erase I.j, I.αh i * I.uh i) - I.s * S1 =
          -(I.s * (S1 - ∑ i ∈ Finset.univ.erase I.j, I.αh i * I.uh i)) := by ring
      rw [h3]
      calc -(I.s * (S1 - ∑ i ∈ Finset.univ.erase I.j, I.αh i * I.uh i))
          ≤ |I.s * (S1 - ∑ i ∈ Finset.univ.erase I.j, I.αh i * I.uh i)| := neg_le_abs _
        _ = |S1 - ∑ i ∈ Finset.univ.erase I.j, I.αh i * I.uh i| := by
            rw [abs_mul, hs_abs, one_mul]
        _ ≤ W := by rw [hS1_def]; exact hdot_err
    show M.subDn (M.subDn (I.s * I.yh M) (M.eDot (m - 1) (M.mulUp (I.nα M) (I.nu M))))
      (M.addUp (M.addUp (M.mulUp (I.nα M) (I.eu M)) (M.mulUp (I.nu M) (I.eα M)))
        (M.mulUp (I.eα M) (I.eu M))) ≤ I.s * S1
    rw [← hW_def]
    linarith
  -- T₃ ≥ −2α_j(α₋ᵀu₋)/α_j²
  have hterm3 : -(2 * α I.j * S1) / α I.j ^ 2 = -(2 * (I.s * S1)) / |α I.j| := by
    rw [← hsign]
    field_simp
  have hT3 : -(2 * α I.j * S1) / α I.j ^ 2 ≤ I.T3 M := by
    rw [hterm3]
    show -(2 * (I.s * S1)) / |α I.j| ≤
      if 0 ≤ I.Ylo M then -(M.divDn (2 * I.Ylo M) (I.ahi M))
      else M.divUp (-2 * I.Ylo M) (I.alo M)
    split_ifs with hYl
    · have h2 : -(2 * (I.s * S1)) ≤ -(2 * I.Ylo M) := by linarith [hYlo_le]
      calc -(2 * (I.s * S1)) / |α I.j|
          ≤ -(2 * I.Ylo M) / |α I.j| := div_le_div_of_nonneg_right h2 hαj_pos.le
        _ = -(2 * I.Ylo M / |α I.j|) := neg_div _ _
        _ ≤ -(2 * I.Ylo M / I.ahi M) := by
            have h3 : 2 * I.Ylo M / I.ahi M ≤ 2 * I.Ylo M / |α I.j| :=
              div_le_div_of_nonneg_left (by linarith) hαj_pos hahi_ge
            linarith
        _ ≤ -(M.divDn (2 * I.Ylo M) (I.ahi M)) := by
            have h4 := M.divDn_le (2 * I.Ylo M) (I.ahi M)
            linarith
    · push Not at hYl
      have h2 : -(2 * (I.s * S1)) ≤ -2 * I.Ylo M := by linarith [hYlo_le]
      calc -(2 * (I.s * S1)) / |α I.j|
          ≤ -2 * I.Ylo M / |α I.j| := div_le_div_of_nonneg_right h2 hαj_pos.le
        _ ≤ -2 * I.Ylo M / I.alo M :=
            div_le_div_of_nonneg_left (by linarith) halo halo_le
        _ ≤ M.divUp (-2 * I.Ylo M) (I.alo M) := M.divUp_ge _ _
  -- nonsingularity and the exact identity
  have hunit : IsUnit (B.updateCol I.j a).det :=
    (frob_track_nonsingular_iff hB I.j a).mpr hαj_ne
  refine ⟨hunit, ?_⟩
  have hid : frobSq (B.updateCol I.j a)⁻¹ =
      frobSq B⁻¹ - z ⬝ᵥ z +
        ((1 + ∑ i ∈ Finset.univ.erase I.j, α i ^ 2) * (z ⬝ᵥ z) -
          2 * α I.j * S1) / α I.j ^ 2 :=
    frob_track_identity hB I.j a hαj_ne
  rw [hid]
  have hsplitq : ((1 + ∑ i ∈ Finset.univ.erase I.j, α i ^ 2) * (z ⬝ᵥ z) -
      2 * α I.j * S1) / α I.j ^ 2 =
      (1 + ∑ i ∈ Finset.univ.erase I.j, α i ^ 2) * (z ⬝ᵥ z) / α I.j ^ 2 +
        -(2 * α I.j * S1) / α I.j ^ 2 := by
    ring
  rw [hsplitq, ← hΦ'eq]
  have hfin1 := M.addUp_ge (I.T1 M) (I.T2fix M)
  have hfin2 := M.addUp_ge (M.addUp (I.T1 M) (I.T2fix M)) (I.T3 M)
  linarith [hT1, hT2, hT3]

end FPModel

end QpKernelProofs

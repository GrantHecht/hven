import QpKernelProofs.FpKernels
import QpKernelProofs.RankRepair

/-!
# Group 14f. PO-WEYL-FP: the executable WEYL-S bound

The adopted transcription (2026-12-14) of Theorem WEYL-S (T-LU r5 §2.3, exact form `weyl_s`
in `RankRepair.lean`) into directed floating point, per the general transcription rules (never
divide by a rounded product of bounds — divide sequentially; test every computed divisor `> 0`;
refuse a reported bound that is non-finite or `≤ 0`):

* `s := ρ_s ×dn γ_s`, required finite and `> 0` (else no bound);
* `Φ̃_hi := (Φ_old /up s) /up s` (sequential, never `Φ_old /up s²`);
* `t := sqrt_up(Φ̃_hi) ×up ε`, required `< 1` (else no bound);
* `d := 1 −dn t`, required `> 0` (else no bound);
* `bound := (Φ̃_hi /up d) /up d`, refused if non-finite or `≤ 0`.

`weylBound_sound` proves a non-refused `bound` valid: it upper-bounds the exact WEYL-S bound
`Φ̃/(1 − √Φ̃·ε)²` with `Φ̃ := Φ_old/(ρ_sγ_s)²`, the FP guard `t < 1` implies WEYL-S's premise
`√Φ̃·ε < 1`, and so `B_new` is nonsingular with `‖B_new⁻¹‖_F² ≤ bound`. The finiteness refusals
have no counterpart in the no-overflow model; the `≤ 0`/`< 1` refusals are the `if` guards of
`weylBound`. As everywhere in groups 9–14, the theorem covers executions in which no
floating-point operation overflows.

`weylAt` is the same computation with the scale factor `s` as an argument. `weylAt_sound` proves it
for **every** `s` with `0 < s ≤ ρ_sγ_s`: the proof uses nothing else about `s`. `weylBound` is the
instance `s = ρ_s ×dn γ_s`. The instance `s = ρ_sγ_s` is the bound of a program whose scale factors
are powers of two, so that it has the product exactly. That bound does not follow from
`weylBound_sound`: `×dn` steps down also when the product is exact, so it uses a smaller `s`.

`diff_norm` gives the `ε` of these theorems from the differences of the two matrices, as a program
computes it.
-/

namespace QpKernelProofs

open Matrix

set_option linter.unusedSectionVars false

namespace FPModel

variable (M : FPModel)

/-- The executable WEYL-S bound with the scale factor `s` as an argument, in the operations of the
module docstring from `Φ̃_hi` on: `Φt = (Φ_old /up s) /up s`, `t = sqrt_up(Φt) ×up ε`,
`d = 1 −dn t`, and the result `(Φt /up d) /up d`. `none` is "no bound" (liveness only). How `s` was
computed is not part of the definition; `weylAt_sound` asks for `s ≤ ρ_sγ_s`. -/
noncomputable def weylAt (Φold s ε : ℝ) : Option ℝ :=
  let Φt := M.divUp (M.divUp Φold s) s
  let t := M.mulUp (M.sqrtUp Φt) ε
  let d := M.subDn 1 t
  if s ≤ 0 then none
  else if 1 ≤ t then none
  else if d ≤ 0 then none
  else if M.divUp (M.divUp Φt d) d ≤ 0 then none
  else some (M.divUp (M.divUp Φt d) d)

/-- The adopted executable WEYL-S bound; `none` is "no bound" (liveness only). It is `weylAt` with
`s := ρ_s ×dn γ_s`. -/
noncomputable def weylBound (Φold ρs γs ε : ℝ) : Option ℝ :=
  M.weylAt Φold (M.mulDn ρs γs) ε

/-- **The WEYL-S bound is sound for every scale factor `0 < s ≤ ρ_sγ_s`**, against the exact
`weyl_s`: under WEYL-S's data hypotheses (old basis nonsingular with `Φ_old ≥ ‖B_old⁻¹‖_F²`,
positive scalings, `ρ_s ≤ min R_new/R_old`, `γ_s ≤ min C_new/C_old`, `ε ≥ ‖E‖₂` with `ε ≥ 0`), a
non-refused `weylAt` certifies `B_new` nonsingular and `‖B_new⁻¹‖_F² ≤ bound`. `0 < s` is no
hypothesis: the first test of `weylAt` gives it. The guard `t < 1` implies the exact premise
`√Φ̃·ε < 1`, and the bound is not below the exact `Φ̃/(1 − √Φ̃·ε)²`, `Φ̃ = Φ_old/(ρ_sγ_s)²`, by
Claim OUT at each directed operation. Proved. -/
theorem weylAt_sound {n : Type*} [Fintype n] [DecidableEq n]
    (rO rN cO cN : n → ℝ) (hrO : ∀ i, 0 < rO i) (hrN : ∀ i, 0 < rN i)
    (hcO : ∀ i, 0 < cO i) (hcN : ∀ i, 0 < cN i) (AO AN : Matrix n n ℝ)
    (hBO : IsUnit (diagonal rO * AO * diagonal cO).det) {Φold : ℝ}
    (hΦ : frobSq (diagonal rO * AO * diagonal cO)⁻¹ ≤ Φold)
    {ρs γs s : ℝ} (hρs : 0 < ρs) (hγs : 0 < γs) (hρle : ∀ i, ρs ≤ rN i / rO i)
    (hγle : ∀ i, γs ≤ cN i / cO i) (hs : s ≤ ρs * γs) {ε : ℝ} (hε0 : 0 ≤ ε)
    (hε : ∀ v, vn ((diagonal rN * (AN - AO) * diagonal cN) *ᵥ v) ≤ ε * vn v)
    {bnd : ℝ} (hb : M.weylAt Φold s ε = some bnd) :
    IsUnit (diagonal rN * AN * diagonal cN).det ∧
      frobSq (diagonal rN * AN * diagonal cN)⁻¹ ≤ bnd := by
  simp only [weylAt] at hb
  split_ifs at hb with hg1 hg2 hg3 hg4
  obtain rfl := Option.some.inj hb
  have hs0 : 0 < s := not_le.mp hg1
  have ht1 := not_le.mp hg2
  have hd0 := not_le.mp hg3
  clear hg1 hg2 hg3 hg4
  set Φt := M.divUp (M.divUp Φold s) s
  set t := M.mulUp (M.sqrtUp Φt) ε
  set d := M.subDn 1 t
  have hP : 0 < ρs * γs := mul_pos hρs hγs
  have hΦ0 : 0 ≤ Φold := (frobSq_nonneg _).trans hΦ
  -- Φ̃_exact ≤ Φ̃_hi
  have hΦt : Φold / (ρs * γs) ^ 2 ≤ Φt := by
    calc Φold / (ρs * γs) ^ 2 ≤ Φold / s ^ 2 :=
          div_le_div_of_nonneg_left hΦ0 (by positivity) (pow_le_pow_left₀ hs0.le hs 2)
      _ = Φold / s / s := by rw [pow_two, div_div]
      _ ≤ M.divUp Φold s / s := div_le_div_of_nonneg_right (M.divUp_ge Φold s) hs0.le
      _ ≤ Φt := M.divUp_ge _ _
  -- the FP guard implies the exact smallness premise
  have hx : √(Φold / (ρs * γs) ^ 2) * ε ≤ t :=
    (mul_le_mul_of_nonneg_right ((Real.sqrt_le_sqrt hΦt).trans (M.sqrtUp_ge Φt)) hε0).trans
      (M.mulUp_ge _ _)
  -- the exact WEYL-S
  obtain ⟨hunit, hexact⟩ := weyl_s rO rN cO cN hrO hrN hcO hcN AO AN hBO hΦ hρs hγs hρle hγle hε
    (lt_of_le_of_lt hx ht1)
  refine ⟨hunit, hexact.trans ?_⟩
  -- the exact bound ≤ the computed bound
  have hd : d ≤ 1 - √(Φold / (ρs * γs) ^ 2) * ε := by linarith [M.subDn_le 1 t]
  have hΦt0 : 0 ≤ Φt := le_trans (by positivity) hΦt
  calc Φold / (ρs * γs) ^ 2 / (1 - √(Φold / (ρs * γs) ^ 2) * ε) ^ 2
      ≤ Φt / d ^ 2 := div_le_div₀ hΦt0 hΦt (by positivity) (pow_le_pow_left₀ hd0.le hd 2)
    _ = Φt / d / d := by rw [pow_two, div_div]
    _ ≤ M.divUp Φt d / d := div_le_div_of_nonneg_right (M.divUp_ge Φt d) hd0.le
    _ ≤ M.divUp (M.divUp Φt d) d := M.divUp_ge _ _

/-- **PO-WEYL-FP is sound** against the exact `weyl_s`: under WEYL-S's data hypotheses (old basis
nonsingular with `Φ_old ≥ ‖B_old⁻¹‖_F²`, positive scalings, `ρ_s ≤ min R_new/R_old`,
`γ_s ≤ min C_new/C_old`, `ε ≥ ‖E‖₂` with `ε ≥ 0`), a non-refused `weylBound` certifies `B_new`
nonsingular and `‖B_new⁻¹‖_F² ≤ bound`: the FP guard `t < 1` implies the exact premise
`√Φ̃·ε < 1`, and the bound upper-bounds the exact `Φ̃/(1 − √Φ̃·ε)²` by Claim OUT at each directed
operation. Proved. -/
theorem weylBound_sound {n : Type*} [Fintype n] [DecidableEq n]
    (rO rN cO cN : n → ℝ) (hrO : ∀ i, 0 < rO i) (hrN : ∀ i, 0 < rN i)
    (hcO : ∀ i, 0 < cO i) (hcN : ∀ i, 0 < cN i) (AO AN : Matrix n n ℝ)
    (hBO : IsUnit (diagonal rO * AO * diagonal cO).det) {Φold : ℝ}
    (hΦ : frobSq (diagonal rO * AO * diagonal cO)⁻¹ ≤ Φold)
    {ρs γs : ℝ} (hρs : 0 < ρs) (hγs : 0 < γs) (hρle : ∀ i, ρs ≤ rN i / rO i)
    (hγle : ∀ i, γs ≤ cN i / cO i) {ε : ℝ} (hε0 : 0 ≤ ε)
    (hε : ∀ v, vn ((diagonal rN * (AN - AO) * diagonal cN) *ᵥ v) ≤ ε * vn v)
    {bnd : ℝ} (hb : M.weylBound Φold ρs γs ε = some bnd) :
    IsUnit (diagonal rN * AN * diagonal cN).det ∧
      frobSq (diagonal rN * AN * diagonal cN)⁻¹ ≤ bnd :=
  M.weylAt_sound rO rN cO cN hrO hrN hcO hcN AO AN hBO hΦ hρs hγs hρle hγle (M.mulDn_le ρs γs) hε0
    hε hb

/-- **The computed norm of the differences bounds `‖T − S‖₂`.** `L` lists every place where `T` and
`S` differ, no place twice, and has at most `2²⁶` places; it may contain places where they agree.
The size of each difference is stepped up, and the norm of these numbers is computed with `nrm2_hi`.
`T` and `S` are the exact matrices: if `S` is a scaled matrix, its entries must have been computed
without rounding. An entry stored in several parts is not one place. -/
theorem diff_norm {n : Type*} [Fintype n] [DecidableEq n] (T S : Matrix n n ℝ)
    (L : List (n × n)) (hL : L.Nodup) (hc : ∀ i j, T i j ≠ S i j → (i, j) ∈ L)
    (hN : L.length ≤ 2 ^ 26) (v : n → ℝ) :
    vn ((T - S) *ᵥ v) ≤ M.nrm2Hi (M.sumSquares
      (L.map fun p => M.succ |M.fl (T p.1 p.2 - S p.1 p.2)|)) L.length * vn v := by
  refine (vn_mulVec_le _ _).trans (mul_le_mul_of_nonneg_right ?_ (vn_nonneg v))
  have h := M.nrm2Hi_any (L.map fun p => M.succ |M.fl (T p.1 p.2 - S p.1 p.2)|) (by simpa using hN)
  rw [List.length_map] at h
  refine le_trans (Real.sqrt_le_sqrt ?_) h
  have e1 : frobSq (T - S) = ∑ p ∈ L.toFinset, (T p.1 p.2 - S p.1 p.2) ^ 2 := by
    rw [frobSq, ← Finset.sum_product']
    symm
    apply Finset.sum_subset (Finset.subset_univ _)
    intro p _ hp
    have : T p.1 p.2 = S p.1 p.2 := by
      by_contra hne
      exact hp (List.mem_toFinset.mpr (hc _ _ hne))
    simp [this]
  rw [e1, List.sum_toFinset _ hL, List.map_map]
  refine List.sum_le_sum fun p _ => ?_
  have h0 := M.abs_sub_le_succ (T p.1 p.2) (S p.1 p.2)
  simp only [Function.comp]
  rw [← sq_abs, pow_two]
  exact mul_self_le_mul_self (abs_nonneg _) h0

end FPModel

end QpKernelProofs

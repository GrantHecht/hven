import QpKernelProofs.FpModel
import QpKernelProofs.RankRepair

/-!
# Group 14f. PO-WEYL-FP: the executable WEYL-S bound

The lead's ruled transcription (2026-12-14) of Theorem WEYL-S (T-LU r5 §2.3, exact form `weyl_s`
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
-/

namespace QpKernelProofs

open Matrix

set_option linter.unusedSectionVars false

namespace FPModel

variable (M : FPModel)

/-- The ruled executable WEYL-S bound; `none` is "no bound" (liveness only). -/
noncomputable def weylBound (Φold ρs γs ε : ℝ) : Option ℝ :=
  if M.mulDn ρs γs ≤ 0 then none
  else if 1 ≤ M.mulUp (M.sqrtUp (M.divUp (M.divUp Φold (M.mulDn ρs γs)) (M.mulDn ρs γs))) ε then
    none
  else if M.subDn 1
      (M.mulUp (M.sqrtUp (M.divUp (M.divUp Φold (M.mulDn ρs γs)) (M.mulDn ρs γs))) ε) ≤ 0 then
    none
  else if M.divUp (M.divUp (M.divUp (M.divUp Φold (M.mulDn ρs γs)) (M.mulDn ρs γs))
        (M.subDn 1
          (M.mulUp (M.sqrtUp (M.divUp (M.divUp Φold (M.mulDn ρs γs)) (M.mulDn ρs γs))) ε)))
      (M.subDn 1
        (M.mulUp (M.sqrtUp (M.divUp (M.divUp Φold (M.mulDn ρs γs)) (M.mulDn ρs γs))) ε)) ≤ 0 then
    none
  else some (M.divUp (M.divUp (M.divUp (M.divUp Φold (M.mulDn ρs γs)) (M.mulDn ρs γs))
      (M.subDn 1
        (M.mulUp (M.sqrtUp (M.divUp (M.divUp Φold (M.mulDn ρs γs)) (M.mulDn ρs γs))) ε)))
    (M.subDn 1
      (M.mulUp (M.sqrtUp (M.divUp (M.divUp Φold (M.mulDn ρs γs)) (M.mulDn ρs γs))) ε)))

/-- **PO-WEYL-FP is sound** against the exact `weyl_s`: under WEYL-S's data hypotheses (old basis
nonsingular with `Φ_old ≥ ‖B_old⁻¹‖_F²`, positive scalings, `ρ_s ≤ min R_new/R_old`,
`γ_s ≤ min C_new/C_old`, `ε ≥ ‖E‖₂` with `ε ≥ 0`), a non-refused `weylBound` certifies `B_new`
nonsingular and `‖B_new⁻¹‖_F² ≤ bound`: the FP guard `t < 1` implies the exact premise
`√Φ̃·ε < 1`, and the bound upper-bounds the exact `Φ̃/(1 − √Φ̃·ε)²` by Claim OUT at each directed
operation. Proved (statement under review). -/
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
      frobSq (diagonal rN * AN * diagonal cN)⁻¹ ≤ bnd := by
  simp only [weylBound] at hb
  split_ifs at hb with hg1 hg2 hg3 hg4
  obtain rfl := Option.some.inj hb
  have hs0 : 0 < M.mulDn ρs γs := not_le.mp hg1
  have ht1 : M.mulUp (M.sqrtUp (M.divUp (M.divUp Φold (M.mulDn ρs γs)) (M.mulDn ρs γs))) ε < 1 :=
    not_le.mp hg2
  have hd0 : 0 < M.subDn 1
      (M.mulUp (M.sqrtUp (M.divUp (M.divUp Φold (M.mulDn ρs γs)) (M.mulDn ρs γs))) ε) :=
    not_le.mp hg3
  clear hg1 hg2 hg3 hg4
  set s := M.mulDn ρs γs with hs_def
  set Φt := M.divUp (M.divUp Φold s) s with hΦt_def
  set t := M.mulUp (M.sqrtUp Φt) ε with ht_def
  set d := M.subDn 1 t with hd_def
  -- the exact quantities
  set Φex := Φold / (ρs * γs) ^ 2 with hΦex_def
  set dex := 1 - √Φex * ε with hdex_def
  have hΦ0 : 0 ≤ Φold := (frobSq_nonneg _).trans hΦ
  have hsle : s ≤ ρs * γs := M.mulDn_le ρs γs
  have hrg0 : 0 < ρs * γs := mul_pos hρs hγs
  -- Φ̃_exact ≤ Φ̃_hi
  have hΦex_eq : Φex = Φold / (ρs * γs) / (ρs * γs) := by
    rw [hΦex_def, pow_two, ← div_div]
  have hΦex0 : 0 ≤ Φex := div_nonneg hΦ0 (by positivity)
  have hΦt_ge : Φex ≤ Φt := by
    have ha : Φold / (ρs * γs) ≤ Φold / s := div_le_div_of_nonneg_left hΦ0 hs0 hsle
    have hb1 : Φold / (ρs * γs) / (ρs * γs) ≤ Φold / (ρs * γs) / s :=
      div_le_div_of_nonneg_left (div_nonneg hΦ0 hrg0.le) hs0 hsle
    have hb2 : Φold / (ρs * γs) / s ≤ Φold / s / s := div_le_div_of_nonneg_right ha hs0.le
    have hc1 : Φold / s / s ≤ M.divUp Φold s / s :=
      div_le_div_of_nonneg_right (M.divUp_ge Φold s) hs0.le
    have hc2 := M.divUp_ge (M.divUp Φold s) s
    rw [hΦex_eq]
    calc Φold / (ρs * γs) / (ρs * γs) ≤ Φold / (ρs * γs) / s := hb1
      _ ≤ Φold / s / s := hb2
      _ ≤ M.divUp Φold s / s := hc1
      _ ≤ Φt := hc2
  -- the FP guard implies the exact smallness premise
  have hsext : √Φex * ε ≤ t := by
    have h1 : √Φex ≤ √Φt := Real.sqrt_le_sqrt hΦt_ge
    have h2 : √Φt ≤ M.sqrtUp Φt := M.sqrtUp_ge Φt
    have h3 : √Φex * ε ≤ M.sqrtUp Φt * ε :=
      mul_le_mul_of_nonneg_right (h1.trans h2) hε0
    exact h3.trans (M.mulUp_ge _ _)
  have hsmall : √Φex * ε < 1 := lt_of_le_of_lt hsext ht1
  -- the exact WEYL-S
  obtain ⟨hunit, hexact⟩ :=
    weyl_s rO rN cO cN hrO hrN hcO hcN AO AN hBO hΦ hρs hγs hρle hγle hε hsmall
  refine ⟨hunit, hexact.trans ?_⟩
  -- the exact bound ≤ the computed bound
  have hdex0 : 0 < dex := by rw [hdex_def]; linarith
  have hdle : d ≤ dex := by
    have h1 := M.subDn_le 1 t
    rw [hdex_def]
    linarith
  have hnum0 : 0 ≤ Φex / dex := div_nonneg hΦex0 hdex0.le
  have hsplit : Φex / dex ^ 2 = Φex / dex / dex := by rw [pow_two, ← div_div]
  have ha1 : Φex / dex / dex ≤ Φex / dex / d := div_le_div_of_nonneg_left hnum0 hd0 hdle
  have ha2 : Φex / dex ≤ Φex / d := div_le_div_of_nonneg_left hΦex0 hd0 hdle
  have ha3 : Φex / dex / d ≤ Φex / d / d := div_le_div_of_nonneg_right ha2 hd0.le
  have ha4 : Φex / d ≤ Φt / d := div_le_div_of_nonneg_right hΦt_ge hd0.le
  have ha5 : Φex / d / d ≤ Φt / d / d := div_le_div_of_nonneg_right ha4 hd0.le
  have ha6 : Φt / d / d ≤ M.divUp Φt d / d :=
    div_le_div_of_nonneg_right (M.divUp_ge Φt d) hd0.le
  have ha7 := M.divUp_ge (M.divUp Φt d) d
  calc Φold / (ρs * γs) ^ 2 / (1 - √(Φold / (ρs * γs) ^ 2) * ε) ^ 2
      = Φex / dex ^ 2 := by rw [hΦex_def, hdex_def]
    _ = Φex / dex / dex := hsplit
    _ ≤ Φex / dex / d := ha1
    _ ≤ Φex / d / d := ha3
    _ ≤ Φt / d / d := ha5
    _ ≤ M.divUp Φt d / d := ha6
    _ ≤ M.divUp (M.divUp Φt d) d := ha7

end FPModel

end QpKernelProofs

import QpKernelProofs.VecNorm

/-!
# T-LU r4: the basis rank certificate, tracking and repair (exact statements)

Design document "T-LU r4: the basis rank certificate — exact theorem, amortized cost, tracking,
repair, which LU" (cited **T-LU §n**), round 4. Exact real arithmetic only; the floating-point forms
(FROB-TRACK-FP, INV-FP, r1) are out of scope.

* §2.1 Theorem INV (the factor-free rank theorem): `theoremINV`, `theoremINV_band`.
* §1 / §2.2: `σ_min(B) ≥ 1/‖B⁻¹‖_F` and its `√m` looseness (`VecNorm.lean`: `vn_le_frob_inv`,
  `sq_mul_frobSq_inv_le`).
* §2.2 Theorem FROB-TRACK: the nonsingularity criterion and the EXACT identity for `‖B′⁻¹‖_F²` after
  one column exchange: `frob_track_nonsingular_iff`, `frob_track_identity`.
* §2.3 Theorem WEYL-S: `weyl_s`.
* §5.1 Lemma REP-DET (`rep_det`) and its two sign examples, Lemma REP-LU (`rep_lu`); §5.3
  conditional/counting fragments of REPAIR-TERM-r4: the potential (a) and the reading-schedule
  fragment of (b) (`repair_potential`, `repair_schedule`).

## Encoding

Matrices are `Matrix n n ℝ` over a finite index type; vectors `n → ℝ` with the Euclidean norm `vn`;
`‖·‖_F` is `frob`. `σ ≤ σ_min(B)` is `∀ v, σ·vn v ≤ vn (B v)`; `ε ≥ ‖E‖₂` is `∀ v, vn (E v) ≤ ε·vn v`.
Column exchange is `Matrix.updateCol`; `e_j` is `Pi.single j 1`.
-/

namespace QpKernelProofs

open Matrix

set_option linter.unusedSectionVars false

variable {n : Type*} [Fintype n] [DecidableEq n]

/-! ### Theorem INV (T-LU §2.1) -/

/-- **Theorem INV** (T-LU §2.1), parts (a), (b) and (c): for ARBITRARY `X̂` with
`ρ ≥ ‖X̂B − I‖_F`, `ρ < 1`: (a) `B` is nonsingular; (b) `‖B⁻¹‖_F ≤ ‖X̂‖_F/(1 − ρ)` and
`σ_min(B) ≥ σ^F := (1 − ρ)/‖X̂‖_F`; (c) for every `σ ≤ σ_min(B)` (in particular `σ_min(B)` itself),
`σ^F ≥ σ(1 − ρ)/((1 + ρ)√m)`. Proved. -/
theorem theoremINV (B Xh : Matrix n n ℝ) {ρ : ℝ} (hρ : frob (Xh * B - 1) ≤ ρ) (hρ1 : ρ < 1) :
    IsUnit B.det ∧ frob B⁻¹ ≤ frob Xh / (1 - ρ) ∧
    (∀ v, (1 - ρ) / frob Xh * vn v ≤ vn (B *ᵥ v)) ∧
    (∀ σ, 0 ≤ σ → (∀ v, σ * vn v ≤ vn (B *ᵥ v)) →
      σ * (1 - ρ) / ((1 + ρ) * √(Fintype.card n)) ≤ (1 - ρ) / frob Xh) := by
  set E := Xh * B - 1
  have h1ρ : 0 < 1 - ρ := by linarith
  have hρ0 : 0 ≤ ρ := (frob_nonneg E).trans hρ
  -- the key inequality (1 − ρ)‖w‖ ≤ ‖X̂Bw‖ ≤ (1 + ρ)‖w‖
  have hXB : ∀ w, (Xh * B) *ᵥ w = w + E *ᵥ w := fun w => by
    simp [E, sub_mulVec]
  have hEw : ∀ w, vn (E *ᵥ w) ≤ ρ * vn w := fun w =>
    (vn_mulVec_le E w).trans (mul_le_mul_of_nonneg_right hρ (vn_nonneg w))
  have hlow : ∀ w, (1 - ρ) * vn w ≤ vn ((Xh * B) *ᵥ w) := fun w => by
    rw [hXB]
    have h := vn_sub_le (w + E *ᵥ w) (E *ᵥ w)
    rw [add_sub_cancel_right] at h
    linarith [hEw w]
  have hup : ∀ w, vn ((Xh * B) *ᵥ w) ≤ (1 + ρ) * vn w := fun w => by
    rw [hXB]; linarith [vn_add_le w (E *ᵥ w), hEw w]
  -- (a)
  have hB : IsUnit B.det := by
    rw [← isUnit_iff_isUnit_det, ← mulVec_injective_iff_isUnit]
    intro u w huw
    have h0 : B *ᵥ (u - w) = 0 := by rw [mulVec_sub, huw, sub_self]
    have := hlow (u - w)
    rw [← mulVec_mulVec, h0, mulVec_zero] at this
    have hz : vn (u - w) = 0 := by
      have : vn (0 : n → ℝ) = 0 := by simp [vn]
      nlinarith [vn_nonneg (u - w)]
    exact sub_eq_zero.mp (vn_eq_zero.mp hz)
  -- columns c_k = B⁻¹ e_k satisfy (X̂B) c_k = X̂ e_k
  have hcol : ∀ k : n, (Xh * B) *ᵥ (B⁻¹ *ᵥ Pi.single k 1) = Xh *ᵥ Pi.single k 1 := fun k => by
    rw [mulVec_mulVec, Matrix.mul_assoc, mul_nonsing_inv _ hB, Matrix.mul_one]
  -- (1−ρ)²‖B⁻¹‖_F² ≤ ‖X̂‖_F² ≤ (1+ρ)²‖B⁻¹‖_F²
  have hfrob : (1 - ρ) ^ 2 * frobSq B⁻¹ ≤ frobSq Xh := by
    rw [frobSq_eq_sum_cols B⁻¹, frobSq_eq_sum_cols Xh, Finset.mul_sum]
    refine Finset.sum_le_sum fun k _ => ?_
    have h := hlow (B⁻¹ *ᵥ Pi.single k 1)
    rw [hcol] at h
    have h2 := pow_le_pow_left₀ (mul_nonneg h1ρ.le (vn_nonneg _)) h 2
    rwa [mul_pow, vn_sq, vn_sq] at h2
  have hfrob' : frobSq Xh ≤ (1 + ρ) ^ 2 * frobSq B⁻¹ := by
    rw [frobSq_eq_sum_cols B⁻¹, frobSq_eq_sum_cols Xh, Finset.mul_sum]
    refine Finset.sum_le_sum fun k _ => ?_
    have h := hup (B⁻¹ *ᵥ Pi.single k 1)
    rw [hcol] at h
    have h2 := pow_le_pow_left₀ (vn_nonneg _) h 2
    rwa [mul_pow, vn_sq, vn_sq] at h2
  have hb : frob B⁻¹ ≤ frob Xh / (1 - ρ) := by
    rw [le_div_iff₀ h1ρ, frob, frob, mul_comm, ← Real.sqrt_sq h1ρ.le,
      ← Real.sqrt_mul (sq_nonneg _)]
    exact Real.sqrt_le_sqrt hfrob
  refine ⟨hB, hb, fun v => ?_, fun σ hσ hlb => ?_⟩
  · rcases (frob_nonneg Xh).eq_or_lt with h0 | h0
    · rw [← h0, div_zero, zero_mul]; exact vn_nonneg _
    · have h1 := vn_le_frob_inv hB v
      have h2 : frob B⁻¹ * vn (B *ᵥ v) ≤ frob Xh / (1 - ρ) * vn (B *ᵥ v) :=
        mul_le_mul_of_nonneg_right hb (vn_nonneg _)
      rw [div_mul_eq_mul_div, div_le_iff₀ h0]
      have : vn v * (1 - ρ) ≤ frob Xh * vn (B *ᵥ v) := by
        have := h1.trans h2
        rwa [div_mul_eq_mul_div, le_div_iff₀ h1ρ] at this
      linarith
  · -- σ²‖X̂‖_F² ≤ (1+ρ)² m
    have hm := sq_mul_frobSq_inv_le hB hσ hlb
    have hX : σ ^ 2 * frobSq Xh ≤ (1 + ρ) ^ 2 * Fintype.card n := by
      calc σ ^ 2 * frobSq Xh ≤ σ ^ 2 * ((1 + ρ) ^ 2 * frobSq B⁻¹) := by gcongr
        _ = (1 + ρ) ^ 2 * (σ ^ 2 * frobSq B⁻¹) := by ring
        _ ≤ (1 + ρ) ^ 2 * Fintype.card n := by gcongr
    have hσX : σ * frob Xh ≤ (1 + ρ) * √(Fintype.card n) := by
      have hl : σ * frob Xh = √(σ ^ 2 * frobSq Xh) := by
        rw [Real.sqrt_mul (sq_nonneg σ), Real.sqrt_sq hσ, frob]
      have hr : (1 + ρ) * √(Fintype.card n) = √((1 + ρ) ^ 2 * Fintype.card n) := by
        rw [Real.sqrt_mul (sq_nonneg _), Real.sqrt_sq (by linarith)]
      rw [hl, hr]; exact Real.sqrt_le_sqrt hX
    rcases (frob_nonneg Xh).eq_or_lt with h0 | h0
    · -- X̂ = 0 forces m = 0
      have hm0 : (Fintype.card n : ℝ) = 0 := by
        have hfz : frobSq B⁻¹ = 0 := by
          have : frobSq Xh = 0 := by rw [← frob_sq, ← h0]; ring
          nlinarith [frobSq_nonneg B⁻¹, sq_pos_of_pos h1ρ]
        have hone : (1 : Matrix n n ℝ) = 0 := by
          have hz : B⁻¹ = 0 := by
            ext i k
            have : B⁻¹ i k ^ 2 = 0 := by
              have := Finset.sum_eq_zero_iff_of_nonneg (fun _ _ => Finset.sum_nonneg
                fun _ _ => sq_nonneg _) |>.1 hfz i (Finset.mem_univ _)
              exact (Finset.sum_eq_zero_iff_of_nonneg (fun _ _ => sq_nonneg _)).1 this k
                (Finset.mem_univ _)
            simpa using this
          rw [← nonsing_inv_mul _ hB, hz, Matrix.zero_mul]
        by_contra hne
        have : Nonempty n := by
          rw [← Fintype.card_pos_iff]; exact_mod_cast Nat.pos_of_ne_zero (by exact_mod_cast hne)
        obtain ⟨i⟩ := this
        have := congrFun (congrFun hone i) i
        simp at this
      rw [hm0, Real.sqrt_zero, mul_zero, div_zero, ← h0, div_zero]
    · rcases (Real.sqrt_nonneg (Fintype.card n : ℝ)).eq_or_lt with hs | hs
      · rw [← hs, mul_zero, div_zero]; exact div_nonneg h1ρ.le h0.le
      · rw [div_le_div_iff₀ (by positivity) h0]
        nlinarith [mul_le_mul_of_nonneg_left hσX h1ρ.le]

/-- **Theorem INV, the `ρ < ½` clause** (T-LU §2.1(c)): `σ_min(B)/(3√m) < σ^F ≤ σ_min(B)`, i.e. for
every `0 < σ ≤ σ_min(B)` (and `m > 0`), `σ/(3√m) < σ^F`, and `σ^F` is a lower bound on `σ_min(B)`.
Proved. -/
theorem theoremINV_band [Nonempty n] (B Xh : Matrix n n ℝ) {ρ : ℝ} (hρ : frob (Xh * B - 1) ≤ ρ)
    (hρ2 : ρ < 1 / 2) {σ : ℝ} (hσ : 0 < σ) (hlb : ∀ v, σ * vn v ≤ vn (B *ᵥ v)) :
    σ / (3 * √(Fintype.card n)) < (1 - ρ) / frob Xh ∧
      ∀ v, (1 - ρ) / frob Xh * vn v ≤ vn (B *ᵥ v) := by
  obtain ⟨_, _, hlow, hc⟩ := theoremINV B Xh hρ (by linarith)
  refine ⟨?_, hlow⟩
  have hρ0 : 0 ≤ ρ := (frob_nonneg _).trans hρ
  have hm : 0 < √(Fintype.card n : ℝ) := Real.sqrt_pos.mpr (by exact_mod_cast Fintype.card_pos)
  refine lt_of_lt_of_le ?_ (hc σ hσ.le hlb)
  rw [div_lt_div_iff₀ (by positivity) (by positivity)]
  nlinarith [mul_pos hσ hm]

/-- **Corollary COL** (T-LU r4/r5 §3.1): for ANY vector `ẑ ≠ 0`, any `j`, with
`r := Bᵀẑ − e_j` (any accuracy — nothing is assumed of `r`), every lower bound `σ` on the singular
values of `B` satisfies `σ ≤ (1 + ‖r‖)/‖ẑ‖`; in particular `σ_min(B) ≤ (1 + ‖r‖)/‖ẑ‖`. `B` need not
be assumed nonsingular (for `σ > 0` the hypothesis forces it). Proved. -/
theorem corollary_col {B : Matrix n n ℝ} (j : n) {zh : n → ℝ} (hz : zh ≠ 0) {σ : ℝ}
    (hσ : ∀ v, σ * vn v ≤ vn (B *ᵥ v)) :
    σ ≤ (1 + vn (Bᵀ *ᵥ zh - Pi.single j 1)) / vn zh := by
  set r := Bᵀ *ᵥ zh - Pi.single j 1 with hr
  have hzn : 0 < vn zh :=
    (vn_nonneg zh).lt_of_ne fun h => hz (vn_eq_zero.mp h.symm)
  have hrn : 0 ≤ vn r := vn_nonneg r
  rcases le_or_gt σ 0 with h0 | h0
  · exact h0.trans (div_nonneg (by linarith) hzn.le)
  -- σ > 0 forces B nonsingular
  have hB : IsUnit B.det := by
    rw [← isUnit_iff_isUnit_det, ← mulVec_injective_iff_isUnit]
    intro u w huw
    have hz0 : B *ᵥ (u - w) = 0 := by rw [mulVec_sub, huw, sub_self]
    have h1 := hσ (u - w)
    rw [hz0, show vn (0 : n → ℝ) = 0 by simp [vn]] at h1
    have : vn (u - w) = 0 := le_antisymm (by nlinarith [vn_nonneg (u - w)]) (vn_nonneg _)
    exact sub_eq_zero.mp (vn_eq_zero.mp this)
  -- ‖B⁻¹ẑ‖ ≤ ‖ẑ‖/σ
  have hBi : σ * vn (B⁻¹ *ᵥ zh) ≤ vn zh := by
    have := hσ (B⁻¹ *ᵥ zh)
    rwa [mulVec_mulVec, mul_nonsing_inv _ hB, one_mulVec] at this
  -- ‖ẑ‖² = (Bᵀẑ)ᵀ(B⁻¹ẑ) ≤ ‖Bᵀẑ‖‖B⁻¹ẑ‖ (Cauchy–Schwarz), so σ‖ẑ‖ ≤ ‖Bᵀẑ‖
  have hdot : zh ⬝ᵥ zh = (Bᵀ *ᵥ zh) ⬝ᵥ (B⁻¹ *ᵥ zh) := by
    rw [mulVec_transpose, ← dotProduct_mulVec, mulVec_mulVec, mul_nonsing_inv _ hB, one_mulVec]
  have hkey : σ * vn zh ≤ vn (Bᵀ *ᵥ zh) := by
    have hcs : zh ⬝ᵥ zh ≤ vn (Bᵀ *ᵥ zh) * vn (B⁻¹ *ᵥ zh) :=
      hdot ▸ (le_abs_self _).trans (abs_dot_le _ _)
    have h2 : σ * (zh ⬝ᵥ zh) ≤ vn (Bᵀ *ᵥ zh) * vn zh := by
      calc σ * (zh ⬝ᵥ zh) ≤ σ * (vn (Bᵀ *ᵥ zh) * vn (B⁻¹ *ᵥ zh)) :=
            mul_le_mul_of_nonneg_left hcs h0.le
        _ = vn (Bᵀ *ᵥ zh) * (σ * vn (B⁻¹ *ᵥ zh)) := by ring
        _ ≤ vn (Bᵀ *ᵥ zh) * vn zh := mul_le_mul_of_nonneg_left hBi (vn_nonneg _)
    have h3 : zh ⬝ᵥ zh = vn zh ^ 2 := (vn_sq zh).symm
    nlinarith [vn_nonneg (Bᵀ *ᵥ zh)]
  -- ‖Bᵀẑ‖ ≤ 1 + ‖r‖
  have htri : vn (Bᵀ *ᵥ zh) ≤ 1 + vn r := by
    have he : Bᵀ *ᵥ zh = r + Pi.single j 1 := by rw [hr, sub_add_cancel]
    have h4 := vn_add_le r (Pi.single j (1 : ℝ))
    rw [vn_single] at h4
    rw [he]; linarith
  rw [le_div_iff₀ hzn]
  linarith

/-! ### SLACK-RED (T-LU r5 §3.1/§3.6) — group 14j -/

section SlackRed

variable {n₂ : Type*} [Fintype n₂] [DecidableEq n₂]

theorem frobSq_fromBlocks (A : Matrix n n ℝ) (B : Matrix n n₂ ℝ) (C : Matrix n₂ n ℝ)
    (D : Matrix n₂ n₂ ℝ) :
    frobSq (Matrix.fromBlocks A B C D) = frobSq A + frobSq B + frobSq C + frobSq D := by
  simp only [frobSq, Fintype.sum_sum_type, Matrix.fromBlocks_apply₁₁, Matrix.fromBlocks_apply₁₂,
    Matrix.fromBlocks_apply₂₁, Matrix.fromBlocks_apply₂₂, Finset.sum_add_distrib]
  ring

theorem frobSq_one : frobSq (1 : Matrix n₂ n₂ ℝ) = (Fintype.card n₂ : ℝ) := by
  simp only [frobSq, Matrix.one_apply]
  have h1 : ∀ i : n₂, ∑ j, (if i = j then (1 : ℝ) else 0) ^ 2 = 1 := by
    intro i
    rw [Finset.sum_eq_single i]
    · simp
    · intro b _ hb; simp [Ne.symm hb]
    · intro hi; exact absurd (Finset.mem_univ i) hi
  calc ∑ i, ∑ j, (if i = j then (1 : ℝ) else 0) ^ 2 = ∑ _i : n₂, (1 : ℝ) :=
        Finset.sum_congr rfl fun i _ => h1 i
    _ = (Fintype.card n₂ : ℝ) := by simp [Finset.card_univ]

theorem frobSq_neg {m' : Type*} [Fintype m'] (A : Matrix n m' ℝ) : frobSq (-A) = frobSq A := by
  simp [frobSq, Matrix.neg_apply]

/-- `‖NM‖_F² ≤ ν²‖M‖_F²` when `ν` bounds `N` in the operator 2-norm. -/
theorem frobSq_mul_le {N : Matrix n₂ n ℝ} {ν : ℝ} (hν0 : 0 ≤ ν)
    (hν : ∀ v, vn (N *ᵥ v) ≤ ν * vn v) (Mx : Matrix n n ℝ) :
    frobSq (N * Mx) ≤ ν ^ 2 * frobSq Mx := by
  rw [frobSq_eq_sum_cols, frobSq_eq_sum_cols, Finset.mul_sum]
  refine Finset.sum_le_sum fun k _ => ?_
  rw [← Matrix.mulVec_mulVec]
  set c := Mx *ᵥ Pi.single k 1
  have h1 : vn (N *ᵥ c) ≤ ν * vn c := hν c
  have h2 : vn (N *ᵥ c) ^ 2 ≤ (ν * vn c) ^ 2 := by
    rw [pow_two, pow_two]
    exact mul_le_mul h1 h1 (vn_nonneg _) (mul_nonneg hν0 (vn_nonneg _))
  have h3 := vn_sq (N *ᵥ c)
  have h4 := vn_sq c
  nlinarith

/-- **SLACK-RED** (T-LU r5 §3.1, used by §3.6's nucleus conversion): for the slack-reduced basis
`B = [[B₁₁, 0], [B₂₁, I]]` with nonsingular nucleus `B₁₁` and `ν ≥ ‖B₂₁‖₂`,
`B` is nonsingular and `‖B⁻¹‖_F² ≤ (1 + ν²)‖B₁₁⁻¹‖_F² + (m − m_s)` — the slack block contributes
its count, the coupling block at most `ν²` times the nucleus bound. Proved. -/
theorem slack_red (B11 : Matrix n n ℝ) (B21 : Matrix n₂ n ℝ) (hB : IsUnit B11.det)
    {ν : ℝ} (hν0 : 0 ≤ ν) (hν : ∀ v, vn (B21 *ᵥ v) ≤ ν * vn v) :
    IsUnit (Matrix.fromBlocks B11 0 B21 (1 : Matrix n₂ n₂ ℝ)).det ∧
      frobSq (Matrix.fromBlocks B11 0 B21 (1 : Matrix n₂ n₂ ℝ))⁻¹ ≤
        (1 + ν ^ 2) * frobSq B11⁻¹ + (Fintype.card n₂ : ℝ) := by
  have hdet : (Matrix.fromBlocks B11 0 B21 (1 : Matrix n₂ n₂ ℝ)).det = B11.det := by
    rw [Matrix.det_fromBlocks_zero₁₂, Matrix.det_one, mul_one]
  have hunit : IsUnit (Matrix.fromBlocks B11 0 B21 (1 : Matrix n₂ n₂ ℝ)).det := by
    rw [hdet]; exact hB
  refine ⟨hunit, ?_⟩
  have hinv : (Matrix.fromBlocks B11 0 B21 (1 : Matrix n₂ n₂ ℝ))⁻¹ =
      Matrix.fromBlocks B11⁻¹ (0 : Matrix n n₂ ℝ) (-(B21 * B11⁻¹)) (1 : Matrix n₂ n₂ ℝ) := by
    apply Matrix.inv_eq_right_inv
    rw [Matrix.fromBlocks_multiply]
    have h1 : B11 * B11⁻¹ = 1 := Matrix.mul_nonsing_inv _ hB
    simp only [Matrix.mul_zero, Matrix.zero_mul, Matrix.mul_one, Matrix.one_mul, add_zero,
      zero_add, h1, Matrix.mul_neg, add_neg_cancel, neg_zero, Matrix.fromBlocks_one]
  rw [hinv, frobSq_fromBlocks, frobSq_neg, frobSq_one]
  have h2 : frobSq (B21 * B11⁻¹) ≤ ν ^ 2 * frobSq B11⁻¹ := frobSq_mul_le hν0 hν B11⁻¹
  have h3 : frobSq (0 : Matrix n n₂ ℝ) = 0 := by simp [frobSq]
  rw [h3]
  ring_nf
  nlinarith [frobSq_nonneg B11⁻¹]

end SlackRed

/-! ### FROB-TRACK (T-LU §2.2) -/

/-- `B′ = B·E` with `E = I + (α − e_j)e_jᵀ` (the identity with column `j` replaced by `α`). -/
theorem updateCol_eq_mul {B : Matrix n n ℝ} (hB : IsUnit B.det) (j : n) (a : n → ℝ) :
    B.updateCol j a = B * (1 : Matrix n n ℝ).updateCol j (B⁻¹ *ᵥ a) := by
  ext i k
  simp only [Matrix.mul_apply]
  by_cases hk : k = j
  · subst hk
    simp only [updateCol_self]
    have : (B *ᵥ (B⁻¹ *ᵥ a)) i = a i := by
      rw [mulVec_mulVec, mul_nonsing_inv _ hB, one_mulVec]
    rw [← this]; simp [mulVec, dotProduct]
  · simp only [updateCol_ne hk]
    rw [Finset.sum_eq_single k]
    · simp
    · intro l _ hl; simp [hl]
    · simp

/-- **FROB-TRACK, nonsingularity** (T-LU §2.2): `det B′ = det B · α_j`, `α = B⁻¹a`. -/
theorem frob_track_det {B : Matrix n n ℝ} (hB : IsUnit B.det) (j : n) (a : n → ℝ) :
    (B.updateCol j a).det = B.det * (B⁻¹ *ᵥ a) j := by
  rw [updateCol_eq_mul hB, det_mul, ← cramer_apply, cramer_one]
  rfl

/-- **FROB-TRACK** (T-LU §2.2): `B′` is nonsingular iff `α_j ≠ 0`. Proved. -/
theorem frob_track_nonsingular_iff {B : Matrix n n ℝ} (hB : IsUnit B.det) (j : n) (a : n → ℝ) :
    IsUnit (B.updateCol j a).det ↔ (B⁻¹ *ᵥ a) j ≠ 0 := by
  rw [frob_track_det hB, isUnit_iff_ne_zero]
  have h := isUnit_iff_ne_zero.mp hB
  exact ⟨fun h' => right_ne_zero_of_mul h', fun h' => mul_ne_zero h h'⟩

/-- **FROB-TRACK, the exact identity** (T-LU §2.2): with `α := B⁻¹a`, `z := B⁻ᵀe_j`, `u := B⁻¹z`,
`α₋`, `u₋` these vectors without component `j`, and `α_j ≠ 0`:
`‖B′⁻¹‖_F² = ‖B⁻¹‖_F² − ‖z‖² + [(1 + ‖α₋‖²)‖z‖² − 2α_j(α₋ᵀu₋)]/α_j²`. TRUE as written.
Proved. -/
theorem frob_track_identity {B : Matrix n n ℝ} (hB : IsUnit B.det) (j : n) (a : n → ℝ)
    (hα : (B⁻¹ *ᵥ a) j ≠ 0) :
    let α := B⁻¹ *ᵥ a
    let z := B⁻¹ᵀ *ᵥ Pi.single j 1
    let u := B⁻¹ *ᵥ z
    frobSq (B.updateCol j a)⁻¹ =
      frobSq B⁻¹ - z ⬝ᵥ z +
        ((1 + ∑ i ∈ Finset.univ.erase j, α i ^ 2) * (z ⬝ᵥ z) -
          2 * α j * ∑ i ∈ Finset.univ.erase j, α i * u i) / α j ^ 2 := by
  intro α z u
  have hαj : α j ≠ 0 := hα
  -- E⁻¹ = I − (α − e_j)e_jᵀ/α_j, acting on the left as X ↦ X − c·(row j of X)
  set c : n → ℝ := fun i => (α i - if i = j then 1 else 0) / α j
  set F : Matrix n n ℝ := Matrix.of fun i k => (if i = k then 1 else 0) - if k = j then c i else 0
  have hFX : ∀ (X : Matrix n n ℝ) i k, (F * X) i k = X i k - c i * X j k := fun X i k => by
    rw [Matrix.mul_apply]
    simp [F, sub_mul, Finset.sum_sub_distrib, ite_mul]
  have hFE : F * (1 : Matrix n n ℝ).updateCol j α = 1 := by
    ext i k
    rw [hFX]
    by_cases hk : k = j
    · subst hk
      simp only [updateCol_self, c]
      split_ifs with h
      · subst h; field_simp; simp
      · field_simp; simp [h]
    · simp [updateCol_ne hk, Ne.symm hk]
  have hinv : (B.updateCol j a)⁻¹ = F * B⁻¹ := by
    apply inv_eq_left_inv
    rw [updateCol_eq_mul hB, ← Matrix.mul_assoc, Matrix.mul_assoc F, nonsing_inv_mul _ hB,
      Matrix.mul_one, hFE]
  have hz : ∀ k, z k = B⁻¹ j k := fun k => by
    simp [z]
  have hentry : ∀ i k, (F * B⁻¹) i k = B⁻¹ i k - c i * z k := fun i k => by
    rw [hFX, hz]
  have hu : ∀ i, u i = ∑ k, B⁻¹ i k * z k := fun i => rfl
  have huj : u j = z ⬝ᵥ z := by rw [hu]; simp [dotProduct, hz]
  rw [hinv]
  have hsum : frobSq (F * B⁻¹) =
      frobSq B⁻¹ - 2 * ∑ i, c i * u i + (∑ i, c i ^ 2) * (z ⬝ᵥ z) := by
    simp only [frobSq, hentry, sub_sq, Finset.sum_add_distrib, Finset.sum_sub_distrib]
    have e1 : ∑ i, ∑ k, 2 * B⁻¹ i k * (c i * z k) = 2 * ∑ i, c i * u i := by
      rw [Finset.mul_sum]
      refine Finset.sum_congr rfl fun i _ => ?_
      rw [hu, Finset.mul_sum, Finset.mul_sum]
      refine Finset.sum_congr rfl fun k _ => ?_
      ring
    have e2 : ∑ i, ∑ k, (c i * z k) ^ 2 = (∑ i, c i ^ 2) * (z ⬝ᵥ z) := by
      rw [Finset.sum_mul]
      refine Finset.sum_congr rfl fun i _ => ?_
      simp only [dotProduct, Finset.mul_sum]
      refine Finset.sum_congr rfl fun k _ => ?_
      ring
    rw [e1, e2]
  have hc_ne : ∀ i ∈ Finset.univ.erase j, c i = α i / α j := fun i hi => by
    simp [c, Finset.ne_of_mem_erase hi]
  have hcj : c j = (α j - 1) / α j := by simp [c]
  set S1 := ∑ i ∈ Finset.univ.erase j, α i * u i
  set S2 := ∑ i ∈ Finset.univ.erase j, α i ^ 2
  have hA : ∑ i, c i * u i = (α j - 1) / α j * (z ⬝ᵥ z) + S1 / α j := by
    rw [← Finset.add_sum_erase _ _ (Finset.mem_univ j), hcj, huj, Finset.sum_div]
    congr 1
    refine Finset.sum_congr rfl fun i hi => ?_
    rw [hc_ne i hi]; ring
  have hB2 : ∑ i, c i ^ 2 = ((α j - 1) / α j) ^ 2 + S2 / α j ^ 2 := by
    rw [← Finset.add_sum_erase _ _ (Finset.mem_univ j), hcj, Finset.sum_div]
    congr 1
    refine Finset.sum_congr rfl fun i hi => ?_
    rw [hc_ne i hi]; ring
  rw [hsum, hA, hB2]
  field_simp
  ring

/-! ### WEYL-S (T-LU §2.3) -/

/-- **Theorem WEYL-S** (T-LU §2.3): `B_old = R_old Ā_old C_old` nonsingular with
`Φ_old ≥ ‖B_old⁻¹‖_F²`; new data `Ā_new` and scaling `R_new`, `C_new` (positive diagonals) on the
same labels; `ρ_s ≤ min R_new/R_old`, `γ_s ≤ min C_new/C_old` (any positive lower bounds, in
particular the minima), `Φ̃ := Φ_old/(ρ_sγ_s)²`, `E := R_new(Ā_new − Ā_old)C_new`, `ε ≥ ‖E‖₂`. If
`√Φ̃·ε < 1` then `B_new` is nonsingular and `‖B_new⁻¹‖_F² ≤ Φ̃/(1 − √Φ̃·ε)²`. TRUE as written.
Proved. -/
theorem weyl_s (rO rN cO cN : n → ℝ) (hrO : ∀ i, 0 < rO i) (hrN : ∀ i, 0 < rN i)
    (hcO : ∀ i, 0 < cO i) (hcN : ∀ i, 0 < cN i) (AO AN : Matrix n n ℝ)
    (hBO : IsUnit (diagonal rO * AO * diagonal cO).det) {Φold : ℝ}
    (hΦ : frobSq (diagonal rO * AO * diagonal cO)⁻¹ ≤ Φold)
    {ρs γs : ℝ} (hρs : 0 < ρs) (hγs : 0 < γs) (hρle : ∀ i, ρs ≤ rN i / rO i)
    (hγle : ∀ i, γs ≤ cN i / cO i) {ε : ℝ}
    (hε : ∀ v, vn ((diagonal rN * (AN - AO) * diagonal cN) *ᵥ v) ≤ ε * vn v)
    (hsmall : √(Φold / (ρs * γs) ^ 2) * ε < 1) :
    IsUnit (diagonal rN * AN * diagonal cN).det ∧
      frobSq (diagonal rN * AN * diagonal cN)⁻¹ ≤
        Φold / (ρs * γs) ^ 2 / (1 - √(Φold / (ρs * γs) ^ 2) * ε) ^ 2 := by
  set BO := diagonal rO * AO * diagonal cO
  set Bt := diagonal rN * AO * diagonal cN
  set BN := diagonal rN * AN * diagonal cN
  set E := diagonal rN * (AN - AO) * diagonal cN
  set Φt := Φold / (ρs * γs) ^ 2
  set s := √Φt
  have hs0 : 0 ≤ s := Real.sqrt_nonneg _
  -- the candidate inverse of B̃
  set Ct : Matrix n n ℝ := diagonal (fun i => cO i / cN i) * BO⁻¹ * diagonal (fun k => rO k / rN k)
  have hCtBt : Ct * Bt = 1 := by
    have hdiag1 : diagonal (fun k => rO k / rN k) * diagonal rN = diagonal rO := by
      rw [diagonal_mul_diagonal]; congr 1; funext k; field_simp [(hrN k).ne']
    have hdc : diagonal cO * diagonal (fun i => (cO i)⁻¹) = (1 : Matrix n n ℝ) := by
      rw [diagonal_mul_diagonal, ← diagonal_one]; congr 1; funext i; field_simp [(hcO i).ne']
    have hRA : diagonal rO * AO = BO * diagonal (fun i => (cO i)⁻¹) := by
      simp only [BO]; rw [Matrix.mul_assoc (diagonal rO * AO), hdc, Matrix.mul_one]
    have hBOinv : BO⁻¹ * diagonal rO * AO = diagonal (fun i => (cO i)⁻¹) := by
      rw [Matrix.mul_assoc, hRA, ← Matrix.mul_assoc, nonsing_inv_mul _ hBO, Matrix.one_mul]
    calc Ct * Bt = diagonal (fun i => cO i / cN i) * (BO⁻¹ * (diagonal (fun k => rO k / rN k) *
          diagonal rN) * AO) * diagonal cN := by
            simp only [Ct, Bt, Matrix.mul_assoc]
      _ = diagonal (fun i => cO i / cN i) * (BO⁻¹ * diagonal rO * AO) * diagonal cN := by
            rw [hdiag1]
      _ = diagonal (fun i => cO i / cN i) * diagonal (fun i => (cO i)⁻¹) * diagonal cN := by
            rw [hBOinv]
      _ = 1 := by
            rw [diagonal_mul_diagonal, diagonal_mul_diagonal, ← diagonal_one]
            congr 1; funext i; field_simp [(hcO i).ne', (hcN i).ne']
  have hBt : IsUnit Bt.det := by
    have := congrArg det hCtBt
    rw [det_mul, det_one] at this
    exact isUnit_iff_ne_zero.2 fun h => by rw [h, mul_zero] at this; exact zero_ne_one this
  have hBtinv : Bt⁻¹ = Ct := inv_eq_left_inv hCtBt
  -- ‖B̃⁻¹‖_F² ≤ Φ̃
  have hfrobCt : frobSq Ct ≤ Φt := by
    have hentry : ∀ i k, Ct i k = cO i / cN i * BO⁻¹ i k * (rO k / rN k) := fun i k => by
      simp [Ct, diagonal_mul, mul_diagonal]
    have hle : ∀ i k, Ct i k ^ 2 ≤ BO⁻¹ i k ^ 2 / (ρs * γs) ^ 2 := fun i k => by
      rw [hentry]
      have h1 : cO i / cN i ≤ 1 / γs := by
        rw [div_le_div_iff₀ (hcN i) hγs, one_mul]
        have := hγle i; rw [le_div_iff₀ (hcO i)] at this; linarith
      have h2 : rO k / rN k ≤ 1 / ρs := by
        rw [div_le_div_iff₀ (hrN k) hρs, one_mul]
        have := hρle k; rw [le_div_iff₀ (hrO k)] at this; linarith
      have h1' : 0 ≤ cO i / cN i := div_nonneg (hcO i).le (hcN i).le
      have h2' : 0 ≤ rO k / rN k := div_nonneg (hrO k).le (hrN k).le
      have hp : (cO i / cN i * (rO k / rN k)) ^ 2 ≤ (1 / (ρs * γs)) ^ 2 := by
        apply pow_le_pow_left₀ (mul_nonneg h1' h2')
        calc cO i / cN i * (rO k / rN k) ≤ 1 / γs * (1 / ρs) :=
              mul_le_mul h1 h2 h2' (by positivity)
          _ = 1 / (ρs * γs) := by field_simp
      calc (cO i / cN i * BO⁻¹ i k * (rO k / rN k)) ^ 2
          = (cO i / cN i * (rO k / rN k)) ^ 2 * BO⁻¹ i k ^ 2 := by ring
        _ ≤ (1 / (ρs * γs)) ^ 2 * BO⁻¹ i k ^ 2 := by gcongr
        _ = BO⁻¹ i k ^ 2 / (ρs * γs) ^ 2 := by field_simp
    calc frobSq Ct ≤ ∑ i, ∑ k, BO⁻¹ i k ^ 2 / (ρs * γs) ^ 2 :=
          Finset.sum_le_sum fun i _ => Finset.sum_le_sum fun k _ => hle i k
      _ = frobSq BO⁻¹ / (ρs * γs) ^ 2 := by
          simp only [frobSq, Finset.sum_div]
      _ ≤ Φt := div_le_div_of_nonneg_right hΦ (by positivity)
  have hfrobCt' : frob Ct ≤ s := Real.sqrt_le_sqrt hfrobCt
  have hBNsplit : BN = Bt + E := by
    simp only [BN, Bt, E, Matrix.mul_sub, Matrix.sub_mul]; abel
  -- ‖w‖ ≤ ‖B̃⁻¹‖_F‖B̃w‖ and B̃w = B_new w − Ew
  have hkey : ∀ w y : n → ℝ, BN *ᵥ w = y → (1 - s * ε) * vn w ≤ vn (Ct *ᵥ y) := by
    intro w y hy
    have h1 : w = Ct *ᵥ y - Ct *ᵥ (E *ᵥ w) := by
      rw [← mulVec_sub, ← hy, hBNsplit, add_mulVec, add_sub_cancel_right, mulVec_mulVec, hCtBt,
        one_mulVec]
    have h2 : vn (Ct *ᵥ (E *ᵥ w)) ≤ s * (ε * vn w) :=
      (vn_mulVec_le Ct _).trans (mul_le_mul hfrobCt' (hε w) (vn_nonneg _) hs0)
    have h3 := vn_sub_le (Ct *ᵥ y) (Ct *ᵥ (E *ᵥ w))
    rw [← h1] at h3
    nlinarith
  have hpos : 0 < 1 - s * ε := by linarith
  have hBN : IsUnit BN.det := by
    rw [← isUnit_iff_isUnit_det, ← mulVec_injective_iff_isUnit]
    intro u w huw
    have h := hkey (u - w) 0 (by rw [mulVec_sub, huw, sub_self])
    rw [mulVec_zero, show vn (0 : n → ℝ) = 0 by simp [vn]] at h
    have : vn (u - w) = 0 := by nlinarith [vn_nonneg (u - w)]
    exact sub_eq_zero.mp (vn_eq_zero.mp this)
  refine ⟨hBN, ?_⟩
  rw [le_div_iff₀ (by positivity), mul_comm]
  calc (1 - s * ε) ^ 2 * frobSq BN⁻¹
      = ∑ k, (1 - s * ε) ^ 2 * ((BN⁻¹ *ᵥ Pi.single k 1) ⬝ᵥ (BN⁻¹ *ᵥ Pi.single k 1)) := by
        rw [frobSq_eq_sum_cols, Finset.mul_sum]
    _ ≤ ∑ k, (Ct *ᵥ Pi.single k 1) ⬝ᵥ (Ct *ᵥ Pi.single k 1) := by
        refine Finset.sum_le_sum fun k _ => ?_
        have h := hkey (BN⁻¹ *ᵥ Pi.single k 1) (Pi.single k 1)
          (by rw [mulVec_mulVec, mul_nonsing_inv _ hBN, one_mulVec])
        have h2 := pow_le_pow_left₀ (mul_nonneg hpos.le (vn_nonneg _)) h 2
        rwa [mul_pow, vn_sq, vn_sq] at h2
    _ = frobSq Ct := (frobSq_eq_sum_cols Ct).symm
    _ ≤ Φt := hfrobCt

/-! ### Repair (T-LU §5) -/

/-- **Lemma REP-DET** (T-LU §5.1): replacing the columns `J` of a nonsingular `B` by `C_sel` gives
`det B′ = det B · det G`, `G := Z_JᵀC_sel`, `G_{ab} = z_aᵀc_b` with `z_a = B⁻ᵀe_a` (signed entries).
Proved. -/
theorem rep_det {B : Matrix n n ℝ} (hB : IsUnit B.det) (J : Finset n) (Csel : Matrix n J ℝ) :
    let B' : Matrix n n ℝ := fun i k => if h : k ∈ J then Csel i ⟨k, h⟩ else B i k
    let G : Matrix J J ℝ := fun a b => (B⁻¹ᵀ *ᵥ Pi.single (a : n) 1) ⬝ᵥ (fun i => Csel i b)
    B'.det = B.det * G.det := by
  intro B' G
  set M := B⁻¹ * B'
  have hBM : B * M = B' := by
    simp only [M, ← Matrix.mul_assoc, mul_nonsing_inv _ hB, Matrix.one_mul]
  have hG : ∀ a b, G a b = (B⁻¹ * Csel) a b := fun a b => by
    simp only [G, dotProduct, mulVec, transpose_apply, Pi.single_apply]
    refine Finset.sum_congr rfl fun i _ => ?_
    simp [Finset.sum_ite_eq']
  have hMcol : ∀ i k, M i k =
      if h : k ∈ J then (B⁻¹ * Csel) i ⟨k, h⟩ else (if i = k then 1 else 0) := by
    intro i k
    by_cases hk : k ∈ J
    · simp only [hk, ↓reduceDIte]
      simp only [M, Matrix.mul_apply]
      refine Finset.sum_congr rfl fun l _ => ?_
      simp [B', hk]
    · simp only [hk, ↓reduceDIte]
      have : (B⁻¹ * B) i k = (1 : Matrix n n ℝ) i k := by rw [nonsing_inv_mul _ hB]
      rw [Matrix.one_apply] at this
      rw [← this]
      simp only [M, Matrix.mul_apply]
      refine Finset.sum_congr rfl fun l _ => ?_
      simp [B', hk]
  set e := Equiv.sumCompl (fun k : n => k ∈ J)
  have hblock : M.submatrix e e = Matrix.fromBlocks G 0 (Matrix.of fun (i : {k // k ∉ J}) (b : J) =>
      (B⁻¹ * Csel) i b) 1 := by
    ext x y
    rcases x with a | i <;> rcases y with b | k
    · simp [e, hMcol, b.2, hG, Matrix.fromBlocks_apply₁₁]
    · have : (a : n) ≠ k := fun h => k.2 (h ▸ a.2)
      simp [e, hMcol, k.2, this, Matrix.fromBlocks_apply₁₂]
    · simp [e, hMcol, b.2, Matrix.fromBlocks_apply₂₁]
    · simp [e, hMcol, k.2, Matrix.one_apply, Subtype.ext_iff, Matrix.fromBlocks_apply₂₂]
  have hdetM : M.det = G.det := by
    rw [← det_submatrix_equiv_self e, hblock, det_fromBlocks_zero₁₂, det_one, mul_one]
  rw [← hBM, det_mul, hdetM]

/-- REP-DET's warning, part 1 (T-LU §5.1): the signed selection `[[1,1],[1,−1]]` is nonsingular,
but its entrywise absolute value is singular. -/
theorem rep_det_abs_example_1 :
    (!![1, 1; 1, -1] : Matrix (Fin 2) (Fin 2) ℝ).det ≠ 0 ∧
      (!![1, 1; 1, 1] : Matrix (Fin 2) (Fin 2) ℝ).det = 0 := by
  simp [det_fin_two_of]; norm_num

/-- REP-DET's warning, part 2 (T-LU §5.1): rows `(1,1,0)`, `(1,0,1)`, `(0,1,−1)` are dependent, but
the entrywise absolute value has determinant `−2`. -/
theorem rep_det_abs_example_2 :
    (!![1, 1, 0; 1, 0, 1; 0, 1, -1] : Matrix (Fin 3) (Fin 3) ℝ).det = 0 ∧
      (!![1, 1, 0; 1, 0, 1; 0, 1, 1] : Matrix (Fin 3) (Fin 3) ℝ).det = -2 := by
  simp [det_fin_three]; norm_num

/-- **Lemma REP-LU** (T-LU §5.1): after `r` elimination pivots on rows `P̄` paired with columns `J̄`
(the pairing `piv : P̄ → J̄`), the basis that keeps the pivoted columns and inserts the slacks
`−e_p`, `p ∉ P̄`, has `det B′ = ± det B[P̄, J̄]`: it is nonsingular iff the pivoted nucleus is.
(The step "an LU factorization with nonzero pivots ⇒ nonsingular nucleus" is taken as the
hypothesis `IsUnit (det nucleus)`.) Proved. -/
theorem rep_lu (B : Matrix n n ℝ) (Pbar : Finset n) (piv : Pbar → n) :
    let B' : Matrix n n ℝ := Matrix.of fun i p => if h : p ∈ Pbar then B i (piv ⟨p, h⟩)
      else -(if i = p then 1 else 0)
    let N : Matrix Pbar Pbar ℝ := Matrix.of fun a b => B a (piv b)
    B'.det = N.det * (-1) ^ (Fintype.card {p // p ∉ Pbar}) := by
  intro B' N
  set e := Equiv.sumCompl (fun k : n => k ∈ Pbar)
  have hblock : B'.submatrix e e = Matrix.fromBlocks N 0
      (Matrix.of fun (i : {k // k ∉ Pbar}) (b : Pbar) => B i (piv b)) (-1) := by
    ext x y
    rcases x with a | i <;> rcases y with b | k
    · simp [e, B', N, b.2, Matrix.fromBlocks_apply₁₁, Matrix.submatrix_apply]
    · have : (a : n) ≠ k := fun h => k.2 (h ▸ a.2)
      simp [e, B', k.2, this, Matrix.fromBlocks_apply₁₂, Matrix.submatrix_apply]
    · simp [e, B', b.2, Matrix.fromBlocks_apply₂₁, Matrix.submatrix_apply]
    · simp [e, B', k.2, Matrix.one_apply, Subtype.ext_iff, Matrix.fromBlocks_apply₂₂,
        Matrix.submatrix_apply]
  rw [← det_submatrix_equiv_self e, hblock, det_fromBlocks_zero₁₂, det_neg, det_one, mul_one]

/-- **Theorem REPAIR-TERM-r4 (a), potential** (T-LU §5.3): if every round that does not return
INDEPENDENT removes a nonempty set `J_t` of structural columns and inserts none (`S_{t+1} = S_t ∖ J_t`,
`∅ ≠ J_t ⊆ S_t`), then `Ψ = |S|` strictly decreases, and after `T` such rounds `T ≤ Ψ₀`.
(The hypothesis `J_t ≠ ∅` presupposes `Ψ_t ≥ 1`: a round on the all-slack basis must read
INDEPENDENT.) Proved. -/
theorem repair_potential (S : ℕ → Finset n) (J : ℕ → Finset n) (T : ℕ)
    (hstep : ∀ t < T, J t ⊆ S t ∧ (J t).Nonempty ∧ S (t + 1) = S t \ J t) :
    (∀ t < T, (S (t + 1)).card < (S t).card) ∧ T ≤ (S 0).card := by
  have hdec : ∀ t < T, (S (t + 1)).card < (S t).card := fun t ht => by
    obtain ⟨hsub, hne, heq⟩ := hstep t ht
    rw [heq]
    exact Finset.card_lt_card (Finset.sdiff_ssubset hsub hne)
  refine ⟨hdec, ?_⟩
  have : ∀ t ≤ T, (S t).card + t ≤ (S 0).card := by
    intro t
    induction t with
    | zero => intro _; simp
    | succ t ih =>
      intro ht
      have := ih (Nat.le_of_succ_le ht)
      have := hdec t ht
      omega
  have := this T le_rfl
  omega

/-- A model of the READING SCHEDULE of Rule REPAIR-r4 only (T-LU §5.2): rounds 1–3 each make one
certification reading and stop on INDEPENDENT. `reading t` is the verdict of round `t`. Round 4 (the
all-slack basis), the removal rule, the exact certificate and the re-entry pass are NOT modelled here
(see `all_slack_certificate` for round 4's exact certificate). -/
def repairRun (reading : ℕ → Bool) : ℕ × Bool :=
  if reading 1 then (1, true) else if reading 2 then (2, true) else if reading 3 then (3, true)
  else (3, false)

/-- **The reading-schedule fragment of REPAIR-TERM-r4 (b)** (T-LU §5.3): at most 3 readings, and the
outcome is either a round whose reading returned INDEPENDENT or "all three failed". It does NOT prove
the design statement (b) itself — no round 4, no all-slack basis, no link to the removal rule, no
re-entry bound (`D` exchange attempts). Proved. -/
theorem repair_schedule (reading : ℕ → Bool) :
    (repairRun reading).1 ≤ 3 ∧
      ((repairRun reading).2 = true → reading (repairRun reading).1 = true) ∧
      ((repairRun reading).2 = false → reading 1 = false ∧ reading 2 = false ∧ reading 3 = false) := by
  unfold repairRun
  by_cases h1 : reading 1 <;> by_cases h2 : reading 2 <;> by_cases h3 : reading 3 <;> simp [h1, h2, h3]

/-- Round 4's exact certificate (T-LU §3 rung "exact", §5.2 round 4): the all-slack basis `B = −I`
has `‖B⁻¹‖_F² = m` exactly — the Frobenius identity is what this theorem states. The consequences
`Φ = m` and `σ_lo = 1/√m ≤ σ_min(B) = 1` (no arithmetic) are prose here; `σ_min(−I) = 1`, in the
form `1·‖v‖ ≤ ‖(−I)v‖`, is a conjunct of `RepairRule.run_sound`, not of this theorem. -/
theorem all_slack_certificate : frobSq ((-1 : Matrix n n ℝ)⁻¹) = Fintype.card n := by
  rw [show ((-1 : Matrix n n ℝ))⁻¹ = -1 by
    rw [Matrix.inv_eq_left_inv]; simp]
  simp [frobSq, Matrix.one_apply, sq]

/-! ### REPAIR-TERM against T-LU r5 §5.2 (rule REPAIR-r5, hypothesis H-SLACK) -/

/-- The data of rule REPAIR-r5 (T-LU r5 §5.2) on the set of structural basic columns: `accepted S`
says IND holds for the basis whose structural set is `S` (after the round's refactorization), and
`remove S` is the round's removal set (BASICLU-flagged ∪ certified-near columns, else the one of
smallest `|U_jj|`). Hypotheses: **H-SLACK** (the all-slack basis is always accepted, by definition:
T-LU r5 §5.2), removal sets are subsets, and nonempty when the basis is NOT accepted. "Nonempty
whenever there is a structural column" would be false of the rule: an accepted basis need not name
any column. Outside this structure: runs that end in a status, because no reading of a rejected basis
names a column, or because storage runs out. There `remove_ne` or `h_slack` fails. -/
structure RepairRule (n : Type*) [DecidableEq n] where
  accepted : Finset n → Prop
  remove : Finset n → Finset n
  h_slack : accepted ∅
  remove_sub : ∀ S, remove S ⊆ S
  remove_ne : ∀ S, ¬ accepted S → (remove S).Nonempty

namespace RepairRule

variable {n : Type*} [DecidableEq n] (R : RepairRule n)

/-- One round: remove the round's set; only slacks are inserted (structural columns never enter). -/
def round (S : Finset n) : Finset n := S \ R.remove S

theorem round_sub (S : Finset n) : R.round S ⊆ S := Finset.sdiff_subset

/-- **The potential decreases** (T-LU §5.3 (a), with H-SLACK): a round on a basis that is not
accepted removes at least one structural column and inserts none. -/
theorem round_card_lt (S : Finset n) (hS : ¬ R.accepted S) : (R.round S).card < S.card :=
  Finset.card_lt_card (Finset.sdiff_ssubset (R.remove_sub S) (R.remove_ne S hS))

open Classical in
/-- Rule REPAIR-r5: rounds 1–3 (each ends with a reading of the new basis, stop when accepted), then
round 4, the all-slack basis. Returns the final structural set and the number of rounds. -/
noncomputable def run (S₀ : Finset n) : Finset n × ℕ :=
  let S₁ := R.round S₀
  if R.accepted S₁ then (S₁, 1) else
  let S₂ := R.round S₁
  if R.accepted S₂ then (S₂, 2) else
  let S₃ := R.round S₂
  if R.accepted S₃ then (S₃, 3) else (∅, 4)

/-- **REPAIR-TERM against T-LU r5 §5.2/5.3: the REPAIR-r5 schedule (at most four rounds, ending at an
accepted basis; three readings by the shape of `run`) under H-SLACK with abstract acceptance and
removal rules.** The conjuncts: at most four rounds; the final basis is ACCEPTED and its structural
set is a subset of the original one; `|S₀ ∖ res.1| ≤ |S₀|` (the number of removed columns `D` is at
most `m_s = |S₀|` — the trivial cardinality bound); if round 4 is reached the basis is all-slack,
accepted by H-SLACK and certified exactly, for `m` rows of any index type `r` (`‖(−I)⁻¹‖_F² = m`, and `σ_min(−I) = 1` in the form
`1·‖v‖ ≤ ‖(−I)v‖`). "At most three readings" is not a conjunct: it follows from the shape of `run`
(three `accepted` tests). `accepted` and `remove` are abstract fields of `RepairRule`, not the
executable rule; the re-entry pass is not modelled. Proved. -/
theorem run_sound {r : Type*} [Fintype r] [DecidableEq r] (S₀ : Finset n) :
    let res := R.run S₀
    res.2 ≤ 4 ∧ R.accepted res.1 ∧ res.1 ⊆ S₀ ∧ (S₀ \ res.1).card ≤ S₀.card ∧
      (res.2 = 4 → res.1 = ∅ ∧ frobSq ((-1 : Matrix r r ℝ)⁻¹) = Fintype.card r ∧
        ∀ v : r → ℝ, 1 * vn v ≤ vn ((-1 : Matrix r r ℝ) *ᵥ v)) := by
  intro res
  have h1 := R.round_sub S₀
  have h2 := R.round_sub (R.round S₀)
  have h3 := R.round_sub (R.round (R.round S₀))
  have hcard : ∀ T : Finset n, (S₀ \ T).card ≤ S₀.card :=
    fun T => Finset.card_le_card Finset.sdiff_subset
  simp only [res, run]
  split_ifs with ha hb hc
  · exact ⟨by norm_num, ha, h1, hcard _, by norm_num⟩
  · exact ⟨by norm_num, hb, h2.trans h1, hcard _, by norm_num⟩
  · exact ⟨by norm_num, hc, h3.trans (h2.trans h1), hcard _, by norm_num⟩
  · refine ⟨le_rfl, R.h_slack, Finset.empty_subset _, hcard _, fun _ => ⟨rfl,
      all_slack_certificate, ?_⟩⟩
    intro v; rw [Matrix.neg_mulVec, Matrix.one_mulVec, vn_neg, one_mul]

/-- **The potential along a run** (T-LU §5.3 (a)): every round that is performed on a basis that is
not accepted strictly decreases `Ψ`. In `run` the second and third rounds are performed only on such
a basis; for the first it is the hypothesis `h₀`, the reason why repair was entered. -/
theorem run_potential (S₀ : Finset n) (h₀ : ¬ R.accepted S₀) :
    (R.round S₀).card < S₀.card ∧
      (¬ R.accepted (R.round S₀) → (R.round (R.round S₀)).card < (R.round S₀).card) ∧
      (¬ R.accepted (R.round (R.round S₀)) →
        (R.round (R.round (R.round S₀))).card < (R.round (R.round S₀)).card) :=
  ⟨R.round_card_lt S₀ h₀, R.round_card_lt _, R.round_card_lt _⟩

/-- With H-SLACK, a basis that is NOT accepted has a structural column: repair is never entered
from the all-slack basis. -/
theorem nonempty_of_not_accepted {S : Finset n} (h : ¬ R.accepted S) : S.Nonempty := by
  rcases S.eq_empty_or_nonempty with rfl | h'
  · exact absurd R.h_slack h
  · exact h'

end RepairRule

end QpKernelProofs

import QpKernelProofs.FpSigma
import QpKernelProofs.BandFp
import QpKernelProofs.FrobTrackFpFix
import QpKernelProofs.WeylFp
import QpKernelProofs.R1Fp
import QpKernelProofs.PhiConvert

/-!
# Basis certificates: signed slack block, the triangular-factor reading, and the refresh rule

* `slack_red_signed`: the slack-reduction bound for a slack block that is diagonal with entries `±1`
  (`slack_red` is the case `+I`; the kernel stores slack columns as `−e_i`).
* `nucleusConv_sound`: its outward-rounded form, which turns a bound for the nucleus into one for the
  whole basis.
* `po_l1_lusol`: a lower bound on `σ_min(B)` from computed triangular factors with a certified residual.
* `Refresh.Step`, `refresh_invariant`: a transition system over the events that set, keep, transform or
  drop a certified bound `Φ ≥ ‖B⁻¹‖_F²`; the invariant "a certified `Φ` is a true bound for the CURRENT
  basis" is inductive. A reading by approximate inverse rows has two events of its own
  (`freshRows`, `nucleusRows`): its conversion needs no factor for the dimension (`PhiConvert`).
  A bound carried to a changed matrix may use any scale factor `0 < s ≤ ρ_sγ_s` (`Step.warm`); the
  rounded and the exact product are instances (`Step.warm_rounded`, `Step.carried`), and
  `Step.carried_diff` has the `ε` that a program computes from the differences.
* `all_slack_order`, `Refresh.allSlack_order`: the record of the all-slack basis in any order of its
  columns.

Everything is over the abstract arithmetic model: executions in which no operation overflows. The
finiteness refusals of the rules are therefore not modelled; they only remove cases.
-/

namespace QpKernelProofs

open Matrix

/-! ### The slack block with signs -/

section SlackSigned

variable {n n₂ : Type*} [Fintype n] [DecidableEq n] [Fintype n₂] [DecidableEq n₂]

/-- Scaling rows by `±1` does not change the Frobenius norm. -/
theorem frobSq_diagonal_mul {m' : Type*} [Fintype m'] {d : n₂ → ℝ} (hd : ∀ i, |d i| = 1)
    (A : Matrix n₂ m' ℝ) : frobSq (diagonal d * A) = frobSq A := by
  simp only [frobSq, diagonal_mul]
  refine Finset.sum_congr rfl fun i _ => Finset.sum_congr rfl fun k _ => ?_
  rw [mul_pow, ← sq_abs (d i), hd i, one_pow, one_mul]

/-- **Slack reduction with a signed slack block**: for `B = [[B₁₁, 0], [B₂₁, D]]` with `B₁₁` nonsingular,
`D` diagonal with `|D_ii| = 1` and `ν ≥ ‖B₂₁‖₂`, `B` is nonsingular and
`‖B⁻¹‖_F² ≤ (1 + ν²)·‖B₁₁⁻¹‖_F² + (number of slacks)`. The bound is the one for `D = +I`. -/
theorem slack_red_signed (B11 : Matrix n n ℝ) (B21 : Matrix n₂ n ℝ) {d : n₂ → ℝ}
    (hd : ∀ i, |d i| = 1) (hB : IsUnit B11.det) {ν : ℝ} (hν0 : 0 ≤ ν)
    (hν : ∀ v, vn (B21 *ᵥ v) ≤ ν * vn v) :
    IsUnit (fromBlocks B11 0 B21 (diagonal d)).det ∧
      frobSq (fromBlocks B11 0 B21 (diagonal d))⁻¹ ≤
        (1 + ν ^ 2) * frobSq B11⁻¹ + (Fintype.card n₂ : ℝ) := by
  have hdd : diagonal d * diagonal d = (1 : Matrix n₂ n₂ ℝ) := by
    rw [diagonal_mul_diagonal, ← diagonal_one]
    congr 1; funext i
    rw [← abs_mul_abs_self, hd i, one_mul]
  have hinv : (fromBlocks B11 0 B21 (diagonal d))⁻¹ =
      fromBlocks B11⁻¹ (0 : Matrix n n₂ ℝ) (-(diagonal d * (B21 * B11⁻¹))) (diagonal d) := by
    refine inv_eq_right_inv ?_
    have h1 : B21 * B11⁻¹ + diagonal d * -(diagonal d * (B21 * B11⁻¹)) = 0 := by
      rw [Matrix.mul_neg, ← Matrix.mul_assoc, hdd, Matrix.one_mul, add_neg_cancel]
    rw [fromBlocks_multiply, h1, mul_nonsing_inv _ hB, hdd]
    simp only [Matrix.mul_zero, Matrix.zero_mul, add_zero, zero_add, fromBlocks_one]
  refine ⟨?_, ?_⟩
  · rw [det_fromBlocks_zero₁₂, det_diagonal]
    refine hB.mul (IsUnit.mk0 _ (Finset.prod_ne_zero_iff.mpr fun i _ h => ?_))
    have := hd i
    rw [h, abs_zero] at this
    exact zero_ne_one this
  · have h2 : frobSq (B21 * B11⁻¹) ≤ ν ^ 2 * frobSq B11⁻¹ := frobSq_mul_le hν0 hν B11⁻¹
    have h3 : frobSq (0 : Matrix n n₂ ℝ) = 0 := by simp [frobSq]
    have h4 : frobSq (diagonal d) = (Fintype.card n₂ : ℝ) := by
      rw [← frobSq_one, ← frobSq_diagonal_mul hd 1, Matrix.mul_one]
    rw [hinv, frobSq_fromBlocks, frobSq_neg, frobSq_diagonal_mul hd, h3, h4]
    linarith

/-- The kernel's case: the slack columns are stored as `−e_i`. -/
theorem slack_red_neg (B11 : Matrix n n ℝ) (B21 : Matrix n₂ n ℝ) (hB : IsUnit B11.det) {ν : ℝ}
    (hν0 : 0 ≤ ν) (hν : ∀ v, vn (B21 *ᵥ v) ≤ ν * vn v) :
    IsUnit (fromBlocks B11 0 B21 (-1 : Matrix n₂ n₂ ℝ)).det ∧
      frobSq (fromBlocks B11 0 B21 (-1 : Matrix n₂ n₂ ℝ))⁻¹ ≤
        (1 + ν ^ 2) * frobSq B11⁻¹ + (Fintype.card n₂ : ℝ) := by
  have e : (-1 : Matrix n₂ n₂ ℝ) = diagonal fun _ => -1 := by
    rw [← diagonal_one, diagonal_neg]
  rw [e]
  exact slack_red_signed B11 B21 (fun _ => by simp) hB hν0 hν

/-- `|D_ii| = 1` cannot be dropped to `D_ii ≠ 0` (LOGICAL COUNTERMODEL: by design the kernel
stores the slack columns as `−e_i`, `slack_red_neg`; no kernel code exists yet): with an empty
nucleus and `D = [1/2]`, `‖B⁻¹‖_F² = 4 > 1`. -/
theorem slack_red_needs_unit :
    ¬ frobSq (diagonal fun _ : Fin 1 => (1 / 2 : ℝ))⁻¹ ≤ (Fintype.card (Fin 1) : ℝ) := by
  have : (diagonal fun _ : Fin 1 => (1 / 2 : ℝ))⁻¹ = diagonal fun _ => 2 := by
    refine inv_eq_right_inv ?_
    rw [diagonal_mul_diagonal, ← diagonal_one]; congr 1; funext i; norm_num
  rw [this]; norm_num [frobSq]

/-- The Frobenius norm of the inverse does not see the order of rows and columns. -/
theorem frobSq_inv_submatrix {m : Type*} [Fintype m] [DecidableEq m] (B : Matrix n n ℝ)
    (e f : m ≃ n) : frobSq (B.submatrix e f)⁻¹ = frobSq B⁻¹ := by
  rw [inv_submatrix_equiv]
  simp only [frobSq, submatrix_apply]
  rw [Equiv.sum_comp f fun i => ∑ k, B⁻¹ i (e k) ^ 2]
  exact Finset.sum_congr rfl fun i _ => Equiv.sum_comp e fun k => B⁻¹ i k ^ 2

theorem isUnit_det_submatrix {m : Type*} [Fintype m] [DecidableEq m] (B : Matrix n n ℝ)
    (e f : m ≃ n) : IsUnit (B.submatrix e f).det ↔ IsUnit B.det := by
  rw [← isUnit_iff_isUnit_det, ← isUnit_iff_isUnit_det, isUnit_submatrix_equiv]

/-- **The record of the all-slack basis**, `−I` with its columns in any order `e` (`e` the identity
is `−I` itself): it is nonsingular, `‖B⁻¹‖_F²` is the dimension, and `‖Bv‖ = ‖v‖` for every `v`, so
`σ = 1` is a lower bound of its smallest singular value. Nothing is assumed about how this basis was
reached. -/
theorem all_slack_order (e : Equiv.Perm n) :
    IsUnit ((-1 : Matrix n n ℝ).submatrix id e).det ∧
      frobSq ((-1 : Matrix n n ℝ).submatrix id e)⁻¹ = Fintype.card n ∧
      ∀ v, vn ((-1 : Matrix n n ℝ).submatrix id e *ᵥ v) = vn v := by
  refine ⟨?_, ?_, fun v => ?_⟩
  · refine (isUnit_det_submatrix (-1 : Matrix n n ℝ) (Equiv.refl n) e).mpr ?_
    rw [det_neg, det_one, mul_one]
    exact (isUnit_one.neg).pow _
  · exact (frobSq_inv_submatrix (-1 : Matrix n n ℝ) (Equiv.refl n) e).trans all_slack_certificate
  · have h : (-1 : Matrix n n ℝ).submatrix id e *ᵥ v = -(v ∘ e.symm) := by
      have h1 := submatrix_mulVec_equiv (-1 : Matrix n n ℝ) v id e
      rw [h1, neg_mulVec, one_mulVec]
      rfl
    rw [h, vn_neg]
    simp only [vn, dotProduct, Function.comp]
    rw [Equiv.sum_comp e.symm fun i => v i * v i]

end SlackSigned

namespace FPModel

variable (M : FPModel)

/-- The outward-rounded slack reduction: `((1 +up (ν ×up ν)) ×up Φ₁₁) +up s`, `s` slacks. `ν` must bound
the 2-norm of the block of the nucleus columns in the slack rows; an outward-rounded Frobenius norm
of its entries does. -/
noncomputable def nucleusConv (ν Φ₁₁ : ℝ) (s : ℕ) : ℝ :=
  M.addUp (M.mulUp (M.addUp 1 (M.mulUp ν ν)) Φ₁₁) s

/-- **The nucleus conversion is sound**: a bound for the nucleus gives one for the basis. -/
theorem nucleusConv_sound {n n₂ : Type*} [Fintype n] [DecidableEq n] [Fintype n₂] [DecidableEq n₂]
    (B11 : Matrix n n ℝ) (B21 : Matrix n₂ n ℝ) {d : n₂ → ℝ} (hd : ∀ i, |d i| = 1)
    (hB : IsUnit B11.det) {ν : ℝ} (hν0 : 0 ≤ ν) (hν : ∀ v, vn (B21 *ᵥ v) ≤ ν * vn v) {Φ₁₁ : ℝ}
    (hΦ : frobSq B11⁻¹ ≤ Φ₁₁) :
    IsUnit (fromBlocks B11 0 B21 (diagonal d)).det ∧
      frobSq (fromBlocks B11 0 B21 (diagonal d))⁻¹ ≤
        M.nucleusConv ν Φ₁₁ (Fintype.card n₂) := by
  obtain ⟨h1, h2⟩ := slack_red_signed B11 B21 hd hB hν0 hν
  refine ⟨h1, h2.trans ?_⟩
  have h0 := frobSq_nonneg B11⁻¹
  have a1 := M.mulUp_ge ν ν
  have a2 := M.addUp_ge 1 (M.mulUp ν ν)
  have a3 : (1 + ν ^ 2) * frobSq B11⁻¹ ≤ M.addUp 1 (M.mulUp ν ν) * Φ₁₁ :=
    mul_le_mul (by nlinarith) hΦ h0 (by nlinarith [mul_nonneg hν0 hν0])
  have a4 := M.mulUp_ge (M.addUp 1 (M.mulUp ν ν)) Φ₁₁
  have a5 := M.addUp_ge (M.mulUp (M.addUp 1 (M.mulUp ν ν)) Φ₁₁) (Fintype.card n₂)
  unfold nucleusConv
  linarith

/-! ### The reading from triangular factors -/

/-- The lower bound from the factors: `(1 /dn (ℓ ×up υ)) −dn ε`. -/
noncomputable def luSigma (ℓ υ ε : ℝ) : ℝ := M.subDn (M.divDn 1 (M.mulUp ℓ υ)) ε

/-- **A lower bound on `σ_min(B)` from computed triangular factors.** `Lh`, `Uh` are the built factors
in pivot order, `p`, `q` the row and column orders. Hypotheses:

* (H1) `Lh` is lower triangular with unit diagonal, `Uh` upper triangular with nonzero diagonal: the
  only facts used about where the factors came from, and both are checked on the built arrays;
* (H2) `ê ≥ |B[p, q] − Lh·Uh|` entry by entry, and `ε ≥ ‖ê‖_F`;
* (H3) `ℓ ≥ ‖Lh⁻¹‖₂` and `υ ≥ ‖Uh⁻¹‖₂`, for the true inverses. How `ℓ`, `υ` are computed is NOT modelled;
* (H4) the computed bound is positive.

Nothing is assumed about the accuracy of the factors: entries dropped by the factorization are part of
the residual. -/
theorem po_l1_lusol {m : ℕ} (B Lh Uh Eh : Matrix (Fin m) (Fin m) ℝ) (p q : Equiv.Perm (Fin m))
    {ε ℓ υ : ℝ} (hL : ∀ i j, i < j → Lh i j = 0) (hL1 : ∀ i, Lh i i = 1)
    (hU : ∀ i j, j < i → Uh i j = 0) (hU0 : ∀ i, Uh i i ≠ 0)
    (hE : ∀ i j, |B (p i) (q j) - (Lh * Uh) i j| ≤ Eh i j) (hε : frob Eh ≤ ε)
    (hℓ : ∀ v, vn (Lh⁻¹ *ᵥ v) ≤ ℓ * vn v) (hυ : ∀ v, vn (Uh⁻¹ *ᵥ v) ≤ υ * vn v)
    (hσ : 0 < M.luSigma ℓ υ ε) :
    IsUnit B.det ∧ ∀ v, M.luSigma ℓ υ ε * vn v ≤ vn (B *ᵥ v) := by
  have hLu : IsUnit Lh.det := by
    rw [det_of_isLowerTriangular Lh fun i j h => hL i j h]; simp [hL1]
  have hUu : IsUnit Uh.det := by
    rw [det_of_isUpperTriangular fun i j h => hU i j h]
    exact IsUnit.mk0 _ (Finset.prod_ne_zero_iff.mpr fun i _ => hU0 i)
  set P := B.submatrix p q with hP
  set s := M.luSigma ℓ υ ε with hs
  -- the bound for the permuted matrix
  have hmain : ∀ v, s * vn v ≤ vn (P *ᵥ v) := by
    intro v
    rcases (vn_nonneg v).eq_or_lt with h0 | hv
    · rw [← h0, mul_zero]; exact vn_nonneg _
    have h1 : v = Uh⁻¹ *ᵥ (Lh⁻¹ *ᵥ ((Lh * Uh) *ᵥ v)) := by
      rw [mulVec_mulVec _ Lh⁻¹, ← Matrix.mul_assoc, nonsing_inv_mul _ hLu, Matrix.one_mul,
        mulVec_mulVec, nonsing_inv_mul _ hUu, one_mulVec]
    set w := (Lh * Uh) *ᵥ v
    -- `ℓ` and `υ` are positive, because `v ≠ 0`
    have h2 := hυ (Lh⁻¹ *ᵥ w)
    rw [← h1] at h2
    have h3 := hℓ w
    have hz : 0 < vn (Lh⁻¹ *ᵥ w) := by
      refine (vn_nonneg _).lt_of_ne fun h => ?_
      rw [← h, mul_zero] at h2; linarith
    have hυ0 : 0 < υ := pos_of_mul_pos_left (hv.trans_le h2) hz.le
    have hw : 0 < vn w := by
      refine (vn_nonneg _).lt_of_ne fun h => ?_
      rw [← h, mul_zero] at h3; linarith
    have hℓ0 : 0 < ℓ := pos_of_mul_pos_left (hz.trans_le h3) hw.le
    have hprod : 0 < ℓ * υ := mul_pos hℓ0 hυ0
    have h4 : vn v ≤ ℓ * υ * vn w := by
      calc vn v ≤ υ * vn (Lh⁻¹ *ᵥ w) := h2
        _ ≤ υ * (ℓ * vn w) := mul_le_mul_of_nonneg_left h3 hυ0.le
        _ = ℓ * υ * vn w := by ring
    -- the residual
    have h5 : vn ((P - Lh * Uh) *ᵥ v) ≤ ε * vn v := by
      refine (vn_mulVec_le _ v).trans (mul_le_mul_of_nonneg_right (le_trans ?_ hε) hv.le)
      refine Real.sqrt_le_sqrt (Finset.sum_le_sum fun i _ => Finset.sum_le_sum fun j _ => ?_)
      rw [← sq_abs ((P - Lh * Uh) i j)]
      exact pow_le_pow_left₀ (abs_nonneg _) (hE i j) 2
    have h6 : vn w ≤ vn (P *ᵥ v) + vn ((P - Lh * Uh) *ᵥ v) := by
      have := vn_sub_le (P *ᵥ v) ((P - Lh * Uh) *ᵥ v)
      rwa [← sub_mulVec, sub_sub_cancel] at this
    -- the computed bound is below `1/(ℓυ) − ε`
    have h7 : s ≤ 1 / (ℓ * υ) - ε := by
      have a1 := M.subDn_le (M.divDn 1 (M.mulUp ℓ υ)) ε
      have a2 := M.divDn_le 1 (M.mulUp ℓ υ)
      have a3 := one_div_le_one_div_of_le hprod (M.mulUp_ge ℓ υ)
      rw [hs, luSigma]; linarith
    have h8 : 1 / (ℓ * υ) * vn v ≤ vn w := by
      rw [one_div, inv_mul_le_iff₀ hprod]; exact h4
    calc s * vn v ≤ (1 / (ℓ * υ) - ε) * vn v := mul_le_mul_of_nonneg_right h7 hv.le
      _ = 1 / (ℓ * υ) * vn v - ε * vn v := by ring
      _ ≤ vn (P *ᵥ v) := by linarith
  -- undo the orders
  have hB : ∀ v, s * vn v ≤ vn (B *ᵥ v) := by
    intro v
    have e1 : vn (v ∘ q) = vn v := by
      simp only [vn, dotProduct, Function.comp]
      rw [Equiv.sum_comp q fun i => v i * v i]
    have e2 : P *ᵥ (v ∘ q) = (B *ᵥ v) ∘ p := by
      funext i
      simp only [hP, mulVec, dotProduct, submatrix_apply, Function.comp]
      exact Equiv.sum_comp q fun j => B (p i) j * v j
    have e3 : vn ((B *ᵥ v) ∘ p) = vn (B *ᵥ v) := by
      simp only [vn, dotProduct, Function.comp]
      rw [Equiv.sum_comp p fun i => (B *ᵥ v) i * (B *ᵥ v) i]
    have := hmain (v ∘ q)
    rwa [e1, e2, e3] at this
  exact ⟨isUnit_of_sigma_pos hσ hB, hB⟩

end FPModel

/-! ### The refresh rule as a transition system -/

namespace Refresh

variable (M : FPModel)

/-- The certified readings of a square matrix that return a lower bound `σ` on its smallest singular
value. Each constructor carries the hypotheses of its verifier's soundness theorem, and nothing about
the truth of `σ`. -/
inductive Reading : {k : ℕ} → Matrix (Fin k) (Fin k) ℝ → ℝ → Prop
  /-- Approximate inverse rows with streamed residuals, guarded conversion. -/
  | rows {k : ℕ} {B : Matrix (Fin k) (Fin k) ℝ} (Xh P : Fin k → Fin k → ℝ) (aρ bρ ξr : Fin k → ℝ)
      {σ : ℝ} (hk : k + 1 ≤ 2 ^ 26)
      (hP : ∀ j i, ∑ l, |B l i * Xh j l| + (if i = j then 1 else 0) ≤ P j i)
      (ha : ∀ j, vn (fun i => M.rowResidFl B (Xh j) j i) ≤ aρ j)
      (hb : ∀ j, vn (fun i => M.rowResidErr k (P j i) j i) ≤ bρ j)
      (hξ : ∀ j, vn (Xh j) ≤ ξr j)
      (hσ : M.streamSigmaLoGuarded (M.sqStream (List.ofFn fun j => M.addUp (aρ j) (bρ j)))
        (M.sqStream (List.ofFn ξr)) = some σ) : Reading B σ
  /-- The dense certificate. -/
  | dense {k : ℕ} {B : Matrix (Fin k) (Fin k) ℝ} (X : Matrix (Fin k) (Fin k) ℝ) (αF : ℝ)
      (hX : ∀ i l, M.rep (X i l)) (hkk : k * k ≤ 2 ^ 26) (hk : k + 1 ≤ 2 ^ 26) (hαF : frob B ≤ αF)
      (hdef1 : M.etaHi B X αF < 1) (hdef2 : 0 < M.sigmaLo B X αF) : Reading B (M.sigmaLo B X αF)
  /-- The triangular factors with a certified residual. The rule keeps this reading switched off; it is
  here so that the invariant also covers it if it is ever used. -/
  | factors {k : ℕ} {B : Matrix (Fin k) (Fin k) ℝ} (Lh Uh Eh : Matrix (Fin k) (Fin k) ℝ)
      (p q : Equiv.Perm (Fin k)) {ε ℓ υ : ℝ} (hL : ∀ i j, i < j → Lh i j = 0)
      (hL1 : ∀ i, Lh i i = 1) (hU : ∀ i j, j < i → Uh i j = 0) (hU0 : ∀ i, Uh i i ≠ 0)
      (hE : ∀ i j, |B (p i) (q j) - (Lh * Uh) i j| ≤ Eh i j) (hε : frob Eh ≤ ε)
      (hℓ : ∀ v, vn (Lh⁻¹ *ᵥ v) ≤ ℓ * vn v) (hυ : ∀ v, vn (Uh⁻¹ *ᵥ v) ≤ υ * vn v)
      (hσ : 0 < M.luSigma ℓ υ ε) : Reading B (M.luSigma ℓ υ ε)

variable {M}

theorem Reading.sound {k : ℕ} {B : Matrix (Fin k) (Fin k) ℝ} {σ : ℝ} (h : Reading M B σ) :
    ∀ v, σ * vn v ≤ vn (B *ᵥ v) := by
  cases h with
  | rows Xh P aρ bρ ξr hk hP ha hb hξ hσ =>
    exact (M.po_l2a_guarded_concrete hk B Xh P hP aρ bρ ξr ha hb hξ hσ).2.2
  | dense X αF hX hkk hk hαF hdef1 hdef2 =>
    exact M.certify_sigma_min_sound B X αF hX hkk hkk hk hαF hdef1 hdef2
  | factors Lh Uh Eh p q hL hL1 hU hU0 hE hε hℓ hυ hσ =>
    exact (M.po_l1_lusol B Lh Uh Eh p q hL hL1 hU hU0 hE hε hℓ hυ hσ).2

variable (M) {m : ℕ}

/-- What the rule stores: the current basis matrix and, when its status is CERTIFIED, the bound `Φ`.
`none` stands for every other status. -/
structure State (m : ℕ) where
  B : Matrix (Fin m) (Fin m) ℝ
  cert : Option ℝ

/-- One event. `B` in each constructor is the basis the event finds, and the new state names the basis
it leaves. No constructor assumes that a bound is true: the old bound `Φ` enters as a stored number, and
that it is a bound for the matrix the event reads is the invariant's job. -/
inductive Step : State m → State m → Prop
  /-- A fresh reading of the whole basis, converted. -/
  | fresh {B : Matrix (Fin m) (Fin m) ℝ} {c : Option ℝ} {σ Φ : ℝ} (hr : Reading M B σ)
      (hΦ : M.r1Convert m σ = some Φ) : Step ⟨B, c⟩ ⟨B, some Φ⟩
  /-- A fresh reading of the nucleus: up to the order of rows and columns the basis is
  `[[B₁₁, 0], [B₂₁, D]]`, `D` the signed slack block; the nucleus bound is converted to the basis. -/
  | freshNucleus {B : Matrix (Fin m) (Fin m) ℝ} {c : Option ℝ} {k s : ℕ}
      (e f : Fin k ⊕ Fin s ≃ Fin m) (B11 : Matrix (Fin k) (Fin k) ℝ) (B21 : Matrix (Fin s) (Fin k) ℝ)
      (d : Fin s → ℝ) (hd : ∀ i, |d i| = 1) (hB : B.submatrix e f = fromBlocks B11 0 B21 (diagonal d))
      {σ Φ₁₁ ν : ℝ} (hr : Reading M B11 σ) (hΦ : M.r1Convert k σ = some Φ₁₁) (hν0 : 0 ≤ ν)
      (hν : ∀ v, vn (B21 *ᵥ v) ≤ ν * vn v) : Step ⟨B, c⟩ ⟨B, some (M.nucleusConv ν Φ₁₁ s)⟩
  /-- A fresh reading of the whole basis by approximate inverse rows. It proves `σ·‖B⁻¹‖_F ≤ 1`,
  so the conversion needs no factor `m`: `Φ = (1 /up σ) /up σ`. -/
  | freshRows {B : Matrix (Fin m) (Fin m) ℝ} {c : Option ℝ} {σ : ℝ} (hr : M.RowReading B σ) :
      Step ⟨B, c⟩ ⟨B, some (M.rowPhi σ)⟩
  /-- The same reading of the nucleus, with the nucleus conversion of `freshNucleus`. -/
  | nucleusRows {B : Matrix (Fin m) (Fin m) ℝ} {c : Option ℝ} {k s : ℕ}
      (e f : Fin k ⊕ Fin s ≃ Fin m) (B11 : Matrix (Fin k) (Fin k) ℝ)
      (B21 : Matrix (Fin s) (Fin k) ℝ) (d : Fin s → ℝ) (hd : ∀ i, |d i| = 1)
      (hB : B.submatrix e f = fromBlocks B11 0 B21 (diagonal d)) {σ ν : ℝ}
      (hr : M.RowReading B11 σ) (hν0 : 0 ≤ ν) (hν : ∀ v, vn (B21 *ᵥ v) ≤ ν * vn v) :
      Step ⟨B, c⟩ ⟨B, some (M.nucleusConv ν (M.rowPhi σ) s)⟩
  /-- An exchange carried by the tracker: column `I.j` becomes `a`. The tracker reads the stored bound
  (`I.Φ`) and residual bounds formed from the current basis; it did not refuse. -/
  | exchange {B : Matrix (Fin m) (Fin m) ℝ} (I : FPModel.FT m) (a : Fin m → ℝ) (hm : m ≤ 2 ^ 26)
      (hrα : ∀ i, M.rep (I.αh i)) (hrz : ∀ i, M.rep (I.zh i)) (hru : ∀ i, M.rep (I.uh i))
      (hρα : vn (B *ᵥ I.αh - a) ≤ I.ρα) (hρz : vn (Bᵀ *ᵥ I.zh - Pi.single I.j 1) ≤ I.ρz)
      (hρu : vn (B *ᵥ I.uh - I.zh) ≤ I.ρu) {Φ' : ℝ} (hstep : I.stepFix M = some Φ') :
      Step ⟨B, some I.Φ⟩ ⟨B.updateCol I.j a, some Φ'⟩
  /-- A warm start: the same columns of a changed problem, with new row and column scalings, by the
  perturbation bound, which did not refuse. The scale factor `s` is any number not above `ρ_sγ_s`;
  the bound refuses `s ≤ 0`. -/
  | warm (rO rN cO cN : Fin m → ℝ) (hrO : ∀ i, 0 < rO i) (hrN : ∀ i, 0 < rN i) (hcO : ∀ i, 0 < cO i)
      (hcN : ∀ i, 0 < cN i) (AO AN : Matrix (Fin m) (Fin m) ℝ) {Φ ρs γs s ε Φ' : ℝ} (hρs : 0 < ρs)
      (hγs : 0 < γs) (hρ : ∀ i, ρs ≤ rN i / rO i) (hγ : ∀ i, γs ≤ cN i / cO i)
      (hs : s ≤ ρs * γs) (hε0 : 0 ≤ ε)
      (hε : ∀ v, vn ((diagonal rN * (AN - AO) * diagonal cN) *ᵥ v) ≤ ε * vn v)
      (hb : M.weylAt Φ s ε = some Φ') :
      Step ⟨diagonal rO * AO * diagonal cO, some Φ⟩ ⟨diagonal rN * AN * diagonal cN, some Φ'⟩
  /-- Nothing changes. This is also the event of an exchange that fails and leaves the old basis
  (the update lost the factors, and the new basis could not be factorized): the bound belongs to
  the matrix, not to its factors. The factors, the rank record and the labels are not part of the
  state. -/
  | keep (s : State m) : Step s s
  /-- Two events that leave the same basis with two bounds: keep the smaller. -/
  | best {s : State m} {B' : Matrix (Fin m) (Fin m) ℝ} {Φ₁ Φ₂ : ℝ} (h₁ : Step s ⟨B', some Φ₁⟩)
      (h₂ : Step s ⟨B', some Φ₂⟩) : Step s ⟨B', some (min Φ₁ Φ₂)⟩
  /-- The basis positions are reordered (before a factorization); the bound is kept. -/
  | reorder {B : Matrix (Fin m) (Fin m) ℝ} {c : Option ℝ} (e : Equiv.Perm (Fin m)) :
      Step ⟨B, c⟩ ⟨B.submatrix id e, c⟩
  /-- The all-slack basis `−I`, whatever was there before: `Φ = m`. -/
  | allSlack (s : State m) : Step s ⟨-1, some m⟩
  /-- A failed guard, a non-finite value or a refusal in the computation of a bound, a repair, a
  stability step or a basis change without a tracked bound: the status drops, with any new basis. A
  failed exchange that leaves the old basis is not such an event (`keep`). -/
  | drop (s : State m) (B' : Matrix (Fin m) (Fin m) ℝ) : Step s ⟨B', none⟩

variable {M}

/-- The invariant: a certified `Φ` bounds `‖B⁻¹‖_F²` for the CURRENT basis, which is nonsingular. -/
def Inv (s : State m) : Prop := ∀ Φ, s.cert = some Φ → IsUnit s.B.det ∧ frobSq s.B⁻¹ ≤ Φ

/-- **The invariant is inductive.** -/
theorem Step.inv {s s' : State m} (h : Step M s s') (hs : Inv s) : Inv s' := by
  induction h with
  | @fresh B c σ Φ hr hΦ =>
    rintro _ ⟨⟩
    exact M.r1Convert_sound B hr.sound (by rwa [Fintype.card_fin])
  | @freshNucleus B c k s e f B11 B21 d hd hB σ Φ₁₁ ν hr hΦ hν0 hν =>
    rintro _ ⟨⟩
    obtain ⟨h1, h2⟩ := M.r1Convert_sound B11 hr.sound (by rwa [Fintype.card_fin])
    obtain ⟨h3, h4⟩ := M.nucleusConv_sound B11 B21 hd h1 hν0 hν h2
    rw [← hB] at h3 h4
    rw [isUnit_det_submatrix] at h3
    rw [frobSq_inv_submatrix, Fintype.card_fin] at h4
    exact ⟨h3, h4⟩
  | freshRows hr =>
    rintro _ ⟨⟩
    obtain ⟨-, h1, -, h2⟩ := hr.sound
    exact ⟨h1, h2⟩
  | @nucleusRows B c k s e f B11 B21 d hd hB σ ν hr hν0 hν =>
    rintro _ ⟨⟩
    obtain ⟨-, h1, -, h2⟩ := hr.sound
    obtain ⟨h3, h4⟩ := M.nucleusConv_sound B11 B21 hd h1 hν0 hν h2
    rw [← hB] at h3 h4
    rw [isUnit_det_submatrix] at h3
    rw [frobSq_inv_submatrix, Fintype.card_fin] at h4
    exact ⟨h3, h4⟩
  | exchange I a hm hrα hrz hru hρα hρz hρu hstep =>
    rintro _ ⟨⟩
    obtain ⟨h1, h2⟩ := hs _ rfl
    exact FPModel.stepFix_sound M I h1 a hm hrα hrz hru h2 hρα hρz hρu hstep
  | warm rO rN cO cN hrO hrN hcO hcN AO AN hρs hγs hρ hγ hsle hε0 hε hb =>
    rintro _ ⟨⟩
    obtain ⟨h1, h2⟩ := hs _ rfl
    exact M.weylAt_sound rO rN cO cN hrO hrN hcO hcN AO AN h1 h2 hρs hγs hρ hγ hsle hε0 hε hb
  | keep s => exact hs
  | best h₁ h₂ ih₁ ih₂ =>
    rintro _ ⟨⟩
    obtain ⟨h1, h2⟩ := ih₁ hs _ rfl
    obtain ⟨_, h3⟩ := ih₂ hs _ rfl
    exact ⟨h1, le_min h2 h3⟩
  | @reorder B c e =>
    intro Φ hΦ
    obtain ⟨h1, h2⟩ := hs Φ hΦ
    have e1 := frobSq_inv_submatrix B (Equiv.refl _) e
    have e2 := isUnit_det_submatrix B (Equiv.refl _) e
    exact ⟨e2.mpr h1, e1.trans_le h2⟩
  | allSlack s =>
    rintro _ ⟨⟩
    refine ⟨?_, ?_⟩
    · show IsUnit (-1 : Matrix (Fin m) (Fin m) ℝ).det
      rw [det_neg, det_one, mul_one]
      exact (isUnit_one.neg).pow _
    · show frobSq (-1 : Matrix (Fin m) (Fin m) ℝ)⁻¹ ≤ _
      rw [all_slack_certificate, Fintype.card_fin]
  | drop s B' => rintro _ ⟨⟩

/-- **The refresh rule never holds a false certificate**: from a start without a certificate, after any
finite sequence of events, a certified `Φ` satisfies `Φ ≥ ‖B⁻¹‖_F²` for the current basis `B`, `B` is
nonsingular, and `‖v‖ ≤ √Φ·‖Bv‖`. When an event is taken is not modelled. -/
theorem refresh_invariant {B₀ : Matrix (Fin m) (Fin m) ℝ} {s : State m}
    (h : Relation.ReflTransGen (Step M) ⟨B₀, none⟩ s) {Φ : ℝ} (hΦ : s.cert = some Φ) :
    IsUnit s.B.det ∧ frobSq s.B⁻¹ ≤ Φ ∧ ∀ v, vn v ≤ √Φ * vn (s.B *ᵥ v) := by
  have hinv : Inv s := by
    clear hΦ
    induction h with
    | refl => rintro _ ⟨⟩
    | tail _ hst ih => exact hst.inv ih
  obtain ⟨h1, h2⟩ := hinv Φ hΦ
  exact ⟨h1, h2, fun v => (vn_le_frob_inv h1 v).trans
    (mul_le_mul_of_nonneg_right (Real.sqrt_le_sqrt h2) (vn_nonneg _))⟩

/-- The warm start with the scale factor rounded down, `s = ρ_s ×dn γ_s`, is an event `warm`. -/
theorem Step.warm_rounded (rO rN cO cN : Fin m → ℝ) (hrO : ∀ i, 0 < rO i) (hrN : ∀ i, 0 < rN i)
    (hcO : ∀ i, 0 < cO i) (hcN : ∀ i, 0 < cN i) (AO AN : Matrix (Fin m) (Fin m) ℝ)
    {Φ ρs γs ε Φ' : ℝ} (hρs : 0 < ρs) (hγs : 0 < γs) (hρ : ∀ i, ρs ≤ rN i / rO i)
    (hγ : ∀ i, γs ≤ cN i / cO i) (hε0 : 0 ≤ ε)
    (hε : ∀ v, vn ((diagonal rN * (AN - AO) * diagonal cN) *ᵥ v) ≤ ε * vn v)
    (hb : M.weylBound Φ ρs γs ε = some Φ') :
    Step M ⟨diagonal rO * AO * diagonal cO, some Φ⟩ ⟨diagonal rN * AN * diagonal cN, some Φ'⟩ :=
  .warm rO rN cO cN hrO hrN hcO hcN AO AN hρs hγs hρ hγ (M.mulDn_le ρs γs) hε0 hε hb

/-- **The carried bound with the exact scale factor is an event of the refresh rule.** `F` is the
basis matrix that the stored `Φ` belongs to, `T` the new one, `r` and `c` positive factors of the
rows and columns of `F`, `ρs` and `γs` not above the least of them, and
`ε ≥ ‖T − diag(r)·F·diag(c)‖₂`. The bound is computed with `s = ρs·γs`, not rounded. That a program
has this product exactly is a hypothesis on the program (it holds for powers of two in range), and
so is that its `ε` is such a bound. With `refresh_invariant`, a stored `Φ'` is a bound for `T`. -/
theorem Step.carried (F T : Matrix (Fin m) (Fin m) ℝ) (r c : Fin m → ℝ) (hr : ∀ i, 0 < r i)
    (hc : ∀ i, 0 < c i) {Φ ρs γs ε Φ' : ℝ} (hρs : 0 < ρs) (hγs : 0 < γs) (hρ : ∀ i, ρs ≤ r i)
    (hγ : ∀ i, γs ≤ c i) (hε0 : 0 ≤ ε)
    (hε : ∀ v, vn ((T - diagonal r * F * diagonal c) *ᵥ v) ≤ ε * vn v)
    (hb : M.weylAt Φ (ρs * γs) ε = some Φ') : Step M ⟨F, some Φ⟩ ⟨T, some Φ'⟩ := by
  have hinv : ∀ {d : Fin m → ℝ}, (∀ i, 0 < d i) →
      diagonal d * diagonal (fun i => (d i)⁻¹) = 1 ∧ diagonal (fun i => (d i)⁻¹) * diagonal d = 1 :=
    fun hd => by
      constructor <;> rw [diagonal_mul_diagonal, ← diagonal_one] <;> congr 1 <;> funext i
      · exact mul_inv_cancel₀ (hd i).ne'
      · exact inv_mul_cancel₀ (hd i).ne'
  set AN := diagonal (fun i => (r i)⁻¹) * T * diagonal (fun i => (c i)⁻¹)
  have hT : diagonal r * AN * diagonal c = T := by
    calc diagonal r * AN * diagonal c
        = (diagonal r * diagonal fun i => (r i)⁻¹) * T *
            ((diagonal fun i => (c i)⁻¹) * diagonal c) := by simp only [AN, Matrix.mul_assoc]
      _ = T := by rw [(hinv hr).1, (hinv hc).2, Matrix.one_mul, Matrix.mul_one]
  have hF : diagonal (fun _ => (1 : ℝ)) * F * diagonal (fun _ => (1 : ℝ)) = F := by
    rw [diagonal_one, Matrix.one_mul, Matrix.mul_one]
  have h := Step.warm (M := M) (fun _ => 1) r (fun _ => 1) c (fun _ => one_pos) hr
    (fun _ => one_pos) hc F AN hρs hγs (fun i => by rw [div_one]; exact hρ i)
    (fun i => by rw [div_one]; exact hγ i) le_rfl hε0
    (fun v => by rw [Matrix.mul_sub, Matrix.sub_mul, hT]; exact hε v) hb
  rwa [hF, hT] at h

/-- **The carried bound with the computed `ε`**: `Step.carried` with the computed norm of the
differences between `T` and the scaled matrix `S = diag(r)·F·diag(c)` (`FPModel.diff_norm`), so no
bound of a norm is left as a hypothesis. `L` lists every place where they differ, no place twice,
and has at most `2²⁶` places. That the program has the entries of `S` and the product `ρs·γs` exactly is
a hypothesis on the program: they stand here as exact numbers. -/
theorem Step.carried_diff (F T : Matrix (Fin m) (Fin m) ℝ) (r c : Fin m → ℝ) (hr : ∀ i, 0 < r i)
    (hc : ∀ i, 0 < c i) {Φ ρs γs Φ' : ℝ} (hρs : 0 < ρs) (hγs : 0 < γs) (hρ : ∀ i, ρs ≤ r i)
    (hγ : ∀ i, γs ≤ c i) (L : List (Fin m × Fin m)) (hL : L.Nodup)
    (hcov : ∀ i j, T i j ≠ (diagonal r * F * diagonal c) i j → (i, j) ∈ L)
    (hN : L.length ≤ 2 ^ 26)
    (hb : M.weylAt Φ (ρs * γs) (M.nrm2Hi (M.sumSquares (L.map fun p =>
      M.succ |M.fl (T p.1 p.2 - (diagonal r * F * diagonal c) p.1 p.2)|)) L.length) = some Φ') :
    Step M ⟨F, some Φ⟩ ⟨T, some Φ'⟩ :=
  .carried F T r c hr hc hρs hγs hρ hγ ((Real.sqrt_nonneg _).trans (M.sqrtUp_ge _))
    (M.diff_norm _ _ L hL hcov hN) hb

/-- The all-slack basis with its columns in any order is reached from every state, by `allSlack` and
`reorder`, with the bound `m`. So the bound does not depend on the event that led to this basis. -/
theorem allSlack_order (s : State m) (e : Equiv.Perm (Fin m)) :
    Relation.ReflTransGen (Step M) s ⟨(-1 : Matrix (Fin m) (Fin m) ℝ).submatrix id e, some m⟩ :=
  (Relation.ReflTransGen.single (Step.allSlack s)).tail (Step.reorder e)

end Refresh

/-! ### Consistency witnesses (exact arithmetic with `succ`, `pred` moved by `η`; dimension one) -/

/-- The underflow unit, kept opaque. -/
@[irreducible] noncomputable def eta : ℝ := (2 : ℝ) ^ (-1074 : ℤ)

theorem zpow_neg_half (n : ℕ) : (2 : ℝ) ^ (-(n : ℤ)) = (1 / 2) ^ n := by
  rw [_root_.zpow_neg, zpow_natCast, one_div, inv_pow]

theorem eta_eq : eta = (1 / 2 : ℝ) ^ 1074 := by
  unfold eta
  rw [show (-1074 : ℤ) = -((1074 : ℕ) : ℤ) by norm_num]
  exact zpow_neg_half 1074
theorem eta_pos : 0 < eta := by unfold eta; positivity
theorem half_pow_le (n : ℕ) (h : 10 ≤ n) : (1 / 2 : ℝ) ^ n ≤ 1 / 1024 :=
  (pow_le_pow_of_le_one (by norm_num) (by norm_num) h).trans (by norm_num)
theorem eta_small : eta ≤ 1 / 1024 :=
  eta_eq.trans_le (half_pow_le 1074 (Nat.le_of_ble_eq_true rfl))

/-- Exact arithmetic with `succ x = x + η` and `pred x = x − η`: a consistency witness for the abstract
model, not a binary64 execution. Degenerate: every real is representable and nothing is rounded. -/
noncomputable def exactModel : FPModel where
  u := (1 / 2 : ℝ) ^ 53
  η := eta
  hu := rfl
  hη := eta_eq
  rep := fun _ => True
  fl := fun x => x
  succ := fun x => x + eta
  pred := fun x => x - eta
  rep_zero := trivial
  rep_one := trivial
  rep_neg := fun _ _ => trivial
  rep_abs := fun _ _ => trivial
  fl_rep := fun _ => trivial
  fl_exact := fun _ _ => rfl
  fl_err := fun x => by
    rw [sub_self, abs_zero]
    exact add_nonneg (by positivity) (half_pos eta_pos).le
  fl_add_err := fun a b _ _ => by rw [sub_self, abs_zero]; positivity
  fl_mono := fun _ _ h => h
  out_up := fun x => by linarith [eta_pos]
  out_dn := fun x => by linarith [eta_pos]
  succ_le := fun x _ hx => by
    have : 0 ≤ x * (2 * (1 / 2 : ℝ) ^ 53) := by positivity
    linarith
  pred_ge := fun x _ hx => by
    have : 0 ≤ x * (2 * (1 / 2 : ℝ) ^ 53) := by positivity
    linarith
  rep_nat_u := fun _ _ => trivial
  rep_one_sub_nat_u := fun _ _ => trivial
  rep_nat_eta := fun _ _ => trivial
  rep_nat := fun _ _ => trivial
  succ_zero := zero_add _
  pred_eq := fun x => by ring
  fl_neg := fun _ => rfl

theorem exact_fl (x : ℝ) : exactModel.fl x = x := rfl
theorem exact_succ (x : ℝ) : exactModel.succ x = x + eta := rfl
theorem exact_pred (x : ℝ) : exactModel.pred x = x - eta := rfl

/-- The hypotheses of `po_l1_lusol` are met with `B = [2]`, `Lh = [1]`, `Uh = [2]`, zero residual,
`ℓ = 1`, `υ = 1/2`. A degenerate instance: dimension one, exact arithmetic, no factorization error,
trivial row and column orders. -/
theorem po_l1_lusol_consistent :
    ∃ σ, 0 < σ ∧ Refresh.Reading exactModel (diagonal fun _ : Fin 1 => (2 : ℝ)) σ := by
  have hη := eta_pos
  have hη' := eta_small
  have hinv : (diagonal fun _ : Fin 1 => (2 : ℝ))⁻¹ = (1 / 2 : ℝ) • (1 : Matrix (Fin 1) (Fin 1) ℝ) := by
    refine inv_eq_right_inv ?_
    ext i j; fin_cases i; fin_cases j; simp
  have hσ : 0 < exactModel.luSigma 1 (1 / 2) 0 := by
    simp only [FPModel.luSigma, FPModel.subDn, FPModel.divDn, FPModel.mulUp, exact_fl, exact_succ, exact_pred]
    have : (1 : ℝ) ≤ 1 / (1 * (1 / 2) + eta) := by
      rw [le_div_iff₀ (by linarith)]; linarith
    linarith
  refine ⟨_, hσ, Refresh.Reading.factors 1 (diagonal fun _ => 2) 0 1 1 ?_ ?_ ?_ ?_ ?_ ?_ ?_ ?_ hσ⟩
  · intro i j h; exact absurd h (by omega)
  · simp
  · intro i j h; exact absurd h (by omega)
  · simp
  · simp
  · simp [frob, frobSq]
  · intro v; simp
  · intro v
    rw [hinv, smul_mulVec, one_mulVec, vn_smul, abs_of_pos (by norm_num)]

/-- A run that certifies the all-slack basis `[−1]` and then carries the bound through one tracked
exchange to the basis `[2]`. A degenerate instance: dimension one, exact arithmetic, exact solves.
Not exercised: a fresh reading, the nucleus, a warm start, the smaller of two bounds, a reordering,
a drop and the trivial event `keep`. -/
theorem refresh_exchange_consistent : ∃ Φ,
    Relation.ReflTransGen (Refresh.Step exactModel) ⟨(1 : Matrix (Fin 1) (Fin 1) ℝ), none⟩
      ⟨(-1 : Matrix (Fin 1) (Fin 1) ℝ).updateCol 0 fun _ => 2, some Φ⟩ := by
  have hη := eta_pos
  have hη' := eta_small
  let I : FPModel.FT 1 := ⟨0, fun _ => -2, fun _ => -1, fun _ => 1, ((1 : ℕ) : ℝ), 1 / 8, 1 / 8, 1 / 8⟩
  have halo : 0 < I.alo exactModel := by
    simp only [I, FPModel.FT.alo, FPModel.FT.eα, FPModel.FT.β, FPModel.subDn, FPModel.mulUp,
      FPModel.sqrtUp, exact_fl, exact_succ, exact_pred, Nat.cast_one, Real.sqrt_one]
    rw [abs_neg, abs_of_pos (by norm_num)]
    linarith
  have h1 : vn ((-1 : Matrix (Fin 1) (Fin 1) ℝ) *ᵥ I.αh - fun _ => 2) = 0 := by
    rw [vn_eq_zero]; funext i; simp [I, neg_mulVec]
  have h2 : vn ((-1 : Matrix (Fin 1) (Fin 1) ℝ)ᵀ *ᵥ I.zh - Pi.single I.j 1) = 0 := by
    rw [vn_eq_zero]; funext i; fin_cases i; simp [I, neg_mulVec]
  have h3 : vn ((-1 : Matrix (Fin 1) (Fin 1) ℝ) *ᵥ I.uh - I.zh) = 0 := by
    rw [vn_eq_zero]; funext i; simp [I, neg_mulVec]
  have hstep : I.stepFix exactModel =
      some (exactModel.addUp (exactModel.addUp (I.T1 exactModel) (I.T2fix exactModel))
        (I.T3 exactModel)) := by
    rw [FPModel.FT.stepFix, ite_eq_right]
    rintro (h | h | h | h | h)
    · linarith
    all_goals simp only [I, Nat.cast_one] at h; norm_num at h
  refine ⟨_, (Relation.ReflTransGen.single (Refresh.Step.allSlack _)).tail
    (Refresh.Step.exchange I (fun _ => 2) (by norm_num) (fun _ => trivial) (fun _ => trivial)
      (fun _ => trivial) ?_ ?_ ?_ hstep)⟩
  · rw [h1]; norm_num [I]
  · rw [h2]; norm_num [I]
  · rw [h3]; norm_num [I]

/-- An event that reads the nucleus `[1]` of the basis `[[1, 0], [1, −1]]` by rows and stores the
bound of the basis. A degenerate instance: a nucleus of dimension one, one slack, no residual, no
rounding. Not exercised: `freshRows`, and what `rowReading_consistent` lists. -/
theorem refresh_rows_consistent : ∃ (B : Matrix (Fin 2) (Fin 2) ℝ) (Φ : ℝ),
    B 0 0 = 1 ∧ B 0 1 = 0 ∧ B 1 0 = 1 ∧ B 1 1 = -1 ∧
      Refresh.Step trivialModel ⟨B, none⟩ ⟨B, some Φ⟩ := by
  obtain ⟨σ, hσ⟩ := rowReading_consistent
  let N : Matrix (Fin 1 ⊕ Fin 1) (Fin 1 ⊕ Fin 1) ℝ := fromBlocks 1 0 1 (diagonal fun _ => -1)
  let e : Fin 1 ⊕ Fin 1 ≃ Fin 2 := finSumFinEquiv
  refine ⟨N.submatrix e.symm e.symm, _, ?_, ?_, ?_, ?_,
    .nucleusRows (ν := 1) e e 1 1 (fun _ => -1) (fun _ => by simp) ?_ hσ zero_le_one
      fun v => by rw [one_mulVec, one_mul]⟩
  · rw [submatrix_apply, show e.symm 0 = Sum.inl 0 from rfl]; simp [N]
  · rw [submatrix_apply, show e.symm 0 = Sum.inl 0 from rfl, show e.symm 1 = Sum.inr 0 from rfl]
    simp [N]
  · rw [submatrix_apply, show e.symm 0 = Sum.inl 0 from rfl, show e.symm 1 = Sum.inr 0 from rfl]
    simp [N]
  · rw [submatrix_apply, show e.symm 1 = Sum.inr 0 from rfl]; simp [N]
  · rw [submatrix_submatrix, Equiv.symm_comp_self, submatrix_id_id]

/-- A run that certifies the all-slack basis `[−1]` and then carries the bound to the matrix `[−3]`
with the exact scale factor: row factor `2`, column factor `1`, and `ε = 1` for the difference
between `[−3]` and the scaled matrix `[−2]`. A degenerate instance: dimension one, exact arithmetic.
Not exercised: rounding, factors that differ from row to row, an old scaling other than `1`, and a
scale factor below the exact one. -/
theorem refresh_carried_consistent : ∃ Φ,
    Relation.ReflTransGen (Refresh.Step exactModel) ⟨(1 : Matrix (Fin 1) (Fin 1) ℝ), none⟩
      ⟨diagonal fun _ => -3, some Φ⟩ := by
  have hη := eta_pos
  have hη' := eta_small
  have hb : ∃ Φ, exactModel.weylAt ((1 : ℕ) : ℝ) (2 * 1) 1 = some Φ := by
    simp only [FPModel.weylAt, FPModel.divUp, FPModel.mulUp, FPModel.sqrtUp, FPModel.subDn,
      exact_fl, exact_succ, exact_pred, Nat.cast_one, mul_one]
    set x := (1 / 2 + eta) / 2 + eta with hx
    have hx0 : 0 < x := by positivity
    have h1 : √x ≤ 3 / 5 := Real.sqrt_le_iff.mpr ⟨by norm_num, by rw [hx]; linarith⟩
    have hd : 0 < 1 - (√x + eta + eta) - eta := by linarith
    rw [ite_eq_right (by norm_num), ite_eq_right (by linarith), ite_eq_right (not_le.mpr hd),
      ite_eq_right (not_le.mpr (by positivity))]
    exact ⟨_, rfl⟩
  obtain ⟨Φ, hΦ⟩ := hb
  refine ⟨Φ, (Relation.ReflTransGen.single (Refresh.Step.allSlack _)).tail
    (Refresh.Step.carried (-1) _ (fun _ => 2) (fun _ => 1) (fun _ => two_pos) (fun _ => one_pos)
      two_pos one_pos (fun _ => le_rfl) (fun _ => le_rfl) zero_le_one (fun v => ?_) hΦ)⟩
  have h : (diagonal (fun _ : Fin 1 => (-3 : ℝ)) -
      diagonal (fun _ => 2) * (-1) * diagonal fun _ => 1) *ᵥ v = -v := by
    funext i
    fin_cases i
    simp [Matrix.mulVec, dotProduct]
    ring
  rw [h, vn_neg, one_mul]

/-- A run of dimension two that carries the bound of `−I` to `[[−2, 1/2], [0, −2]]` by
`Step.carried_diff`: row factors `2` and `4`, column factors `1` and `1/2`, so the scale factor is
`2·(1/2) = 1`, and one difference, outside the diagonal, with its computed norm as `ε`. Here the
least factor is not the only one. Not exercised: rounding (exact arithmetic with outward steps), several
differences, and a scale factor other than `1`. -/
theorem refresh_carried_two : ∃ Φ,
    Relation.ReflTransGen (Refresh.Step exactModel) ⟨(1 : Matrix (Fin 2) (Fin 2) ℝ), none⟩
      ⟨!![-2, 1 / 2; 0, -2], some Φ⟩ := by
  have hη := eta_pos
  have hη' := eta_small
  let S : Matrix (Fin 2) (Fin 2) ℝ := diagonal ![2, 4] * (-1) * diagonal ![1, 1 / 2]
  let T : Matrix (Fin 2) (Fin 2) ℝ := !![-2, 1 / 2; 0, -2]
  have hS : S = !![-2, 0; 0, -2] := by
    ext i j
    fin_cases i <;> fin_cases j <;> norm_num [S, Matrix.mul_apply, Matrix.diagonal]
  let L : List (Fin 2 × Fin 2) := [(0, 1)]
  set ε := exactModel.nrm2Hi (exactModel.sumSquares (L.map fun p =>
    exactModel.succ |exactModel.fl (T p.1 p.2 - S p.1 p.2)|)) L.length with hεdef
  have hε0 : 0 ≤ ε := (Real.sqrt_nonneg _).trans (exactModel.sqrtUp_ge _)
  have key : ∀ g t : ℝ, g ≤ 1 / 1024 → 0 < t → t ≤ 1 / 1024 →
      √(((1 / 2 + t) * (1 / 2 + t) + t + t) / (1 - g - t) + t) + t ≤ 11 / 20 := by
    intro g t hg ht ht'
    have h1 : ((1 / 2 + t) * (1 / 2 + t) + t + t) / (1 - g - t) ≤ 27 / 100 := by
      rw [div_le_iff₀ (by linarith)]
      nlinarith
    have h2 : √(((1 / 2 + t) * (1 / 2 + t) + t + t) / (1 - g - t) + t) ≤ 53 / 100 :=
      Real.sqrt_le_iff.mpr ⟨by norm_num, by linarith⟩
    linarith
  have hε : ε ≤ 11 / 20 := by
    have hg := (exactModel.gammaUp_bounds (k := 1) (by norm_num)).2
    have h1 : exactModel.η = eta := rfl
    have e : ε = √(((1 / 2 + eta) * (1 / 2 + eta) + eta + eta) /
        (1 - exactModel.gammaUp 1 - eta) + eta) + eta := by
      simp [hεdef, L, hS, T, FPModel.nrm2Hi, FPModel.sumSquares, FPModel.sqrtUp, FPModel.divUp,
        FPModel.addUp, FPModel.subDn, exact_fl, exact_succ, exact_pred, h1]
    exact e.trans_le (key _ _ (hg.trans (half_pow_le 20 (by norm_num))) hη hη')
  have hb : ∃ Φ, exactModel.weylAt ((2 : ℕ) : ℝ) (2 * (1 / 2)) ε = some Φ := by
    simp only [FPModel.weylAt, FPModel.divUp, FPModel.mulUp, FPModel.sqrtUp, FPModel.subDn,
      exact_fl, exact_succ, exact_pred, Nat.cast_ofNat]
    norm_num only [div_one]
    set x := 2 + eta + eta with hx
    have hx0 : 0 < x := by positivity
    have h1 : √x ≤ 3 / 2 := Real.sqrt_le_iff.mpr ⟨by norm_num, by rw [hx]; linarith⟩
    have h2 : (√x + eta) * ε ≤ (3 / 2 + eta) * (11 / 20) :=
      mul_le_mul (by linarith) hε hε0 (by linarith)
    have hd : 0 < 1 - ((√x + eta) * ε + eta) - eta := by linarith
    rw [ite_eq_right (by norm_num), ite_eq_right (by linarith), ite_eq_right (not_le.mpr hd),
      ite_eq_right (not_le.mpr (by positivity))]
    exact ⟨_, rfl⟩
  obtain ⟨Φ, hΦ⟩ := hb
  refine ⟨Φ, (Relation.ReflTransGen.single (Refresh.Step.allSlack _)).tail
    (Refresh.Step.carried_diff (-1) T ![2, 4] ![1, 1 / 2] ?_ ?_ two_pos (by norm_num) ?_ ?_ L
      (by simp [L]) ?_ (by norm_num [L]) hΦ)⟩
  · intro i; fin_cases i <;> norm_num
  · intro i; fin_cases i <;> norm_num
  · intro i; fin_cases i <;> norm_num
  · intro i; fin_cases i <;> norm_num
  · intro i j h
    change T i j ≠ S i j at h
    rw [hS] at h
    fin_cases i <;> fin_cases j <;> simp_all [L, T]

end QpKernelProofs

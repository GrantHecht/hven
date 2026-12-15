import QpKernelProofs.ExactAcc
import QpKernelProofs.TerminalOptimality
import QpKernelProofs.FpModel

/-!
# Group 13c. PO-SCALE: power-of-two scaling is exact, and local minimality is scale-invariant

Statement (`r5-proof-obligations.md`, PO-SCALE; T-R2 r5 §7 rule SCALE): with diagonal power-of-two
`R_s, C_s` and every scaled entry finite and normal-or-zero, (a) the scaled QP's stored data equal the
`R_s·C_s`-transforms exactly; (b) `x̃` is a (strict) local minimizer of the scaled QP iff `C_s x̃` is
one of the original. Also from rule SCALE: `H̃ ≻ 0` on `null(Ã_W)` iff `H ≻ 0` on `null(A_W)`.

(a) is stated in the decode model of `ExactAcc` (`Dec`, `decode_bounds`): a real is a finite double
when it is `±m·2^e` with `m < 2⁵³`, `−1074 ≤ e ≤ 971` (`IsDbl`; every finite word decodes to one,
`isDbl_of_decode`). `pow2_mul_isDbl`: a double times `2^k` whose result is zero or normal
(`|x| ≥ 2⁻¹⁰²²`) and finite (`|x| < 2¹⁰²⁴`) is again a double, so ONE correctly rounded multiplication
by `2^k` is exact (`fl_pow2_mul`, given that the model's `rep` contains the doubles). A product by
several powers of two, done as several multiplications, is exact when EVERY intermediate passes the
guard (`fl_pow2_mul` applied per step) — the review's point that intermediates must be checked.

(b) is stated for the `QProb` of `TerminalOptimality` with ANY linear automorphism `C` of `V` and
positive row scalings `r_i` (`H̃ = C*HC`, `c̃ = C*c`, `ã_i = r_i C*a_i`, `b̃_i = r_i b_i`; for the
design's diagonal `C_s` the adjoint `C*` is `C_s` itself).
-/

namespace QpKernelProofs

open scoped RealInnerProductSpace

set_option linter.unusedSectionVars false
set_option linter.constructorNameAsVariable false
-- elaborating `(2 : ℝ) ^ (±1075 : ℤ)` exceeds the default recursion depth
set_option maxRecDepth 20000

/-! ## (a) Exactness in the decode model -/

section Exact

open ExactAcc

/-- `x` is a finite binary64 value in the decoded form of `ExactAcc` (`ES.h:56-57` ranges). -/
def IsDbl (x : ℝ) : Prop := ∃ d : Dec, d.m < 2 ^ 53 ∧ -1074 ≤ d.e ∧ d.e ≤ 971 ∧ d.val = x

/-- Every finite word's IEEE value is `IsDbl` (`decode_val`, `decode_bounds`). -/
theorem isDbl_of_decode {b : ℕ} {d : Dec} (h : decode b = some d) : IsDbl (ieeeVal b) :=
  ⟨d, (decode_bounds h).1, (decode_bounds h).2.1, (decode_bounds h).2.2, decode_val h⟩

theorem Dec.abs_val (d : Dec) : |d.val| = d.m * (2 : ℝ) ^ d.e := by
  simp only [Dec.val]
  have h2 : (0 : ℝ) < (2 : ℝ) ^ d.e := zpow_pos (by norm_num) _
  split_ifs <;> simp [abs_mul, abs_of_pos h2]

/-- **PO-SCALE (a), one multiplication**: a double times `2^k` with a zero-or-normal, finite result
is a double. Proved (statement under review). -/
theorem pow2_mul_isDbl {v : ℝ} (hv : IsDbl v) (k : ℤ)
    (hnorm : v * (2 : ℝ) ^ k = 0 ∨ (2 : ℝ) ^ (-1022 : ℤ) ≤ |v * (2 : ℝ) ^ k|)
    (hfin : |v * (2 : ℝ) ^ k| < (2 : ℝ) ^ (1024 : ℤ)) : IsDbl (v * (2 : ℝ) ^ k) := by
  obtain ⟨d, hm, he1, he2, rfl⟩ := hv
  have h2 : ∀ z : ℤ, (0 : ℝ) < (2 : ℝ) ^ z := fun z => zpow_pos (by norm_num) z
  have hs : ∀ s : Bool, (if s then (-1 : ℝ) else 1) ^ 2 = 1 := fun s => by split_ifs <;> norm_num
  rcases hnorm with h0 | hn
  · exact ⟨⟨d.neg, 0, -1074⟩, by norm_num, le_rfl, by norm_num, by rw [h0]; simp [Dec.val]⟩
  · have hval : d.val * (2 : ℝ) ^ k = (if d.neg then -1 else 1) * d.m * (2 : ℝ) ^ (d.e + k) := by
      simp only [Dec.val]; rw [zpow_add₀ (by norm_num)]; ring
    have habs : |d.val * (2 : ℝ) ^ k| = d.m * (2 : ℝ) ^ (d.e + k) := by
      rw [abs_mul, Dec.abs_val, abs_of_pos (h2 k), mul_assoc, ← zpow_add₀ (by norm_num)]
    rw [habs] at hn hfin
    have hmR : (d.m : ℝ) < (2 : ℝ) ^ (53 : ℤ) := by
      have : (d.m : ℝ) < (2 : ℝ) ^ (53 : ℕ) := by exact_mod_cast hm
      rwa [← zpow_natCast] at this
    -- the exponent is ≥ −1074
    have hE : -1074 ≤ d.e + k := by
      by_contra hlt
      push Not at hlt
      have h1 : (2 : ℝ) ^ (d.e + k) ≤ (2 : ℝ) ^ (-1075 : ℤ) :=
        zpow_le_zpow_right₀ (by norm_num) (by omega)
      have h3 : (d.m : ℝ) * (2 : ℝ) ^ (d.e + k) < 2 ^ (53 : ℤ) * (2 : ℝ) ^ (-1075 : ℤ) :=
        lt_of_le_of_lt (mul_le_mul_of_nonneg_left h1 (Nat.cast_nonneg d.m))
          (mul_lt_mul_of_pos_right hmR (h2 (-1075)))
      have e : (2 : ℝ) ^ ((53 : ℤ) + -1075) = 2 ^ (53 : ℤ) * (2 : ℝ) ^ (-1075 : ℤ) :=
        zpow_add₀ two_ne_zero 53 (-1075)
      rw [← e, show (53 : ℤ) + -1075 = -1022 by norm_num] at h3
      exact absurd hn (not_le.mpr h3)
    by_cases hE2 : d.e + k ≤ 971
    · exact ⟨⟨d.neg, d.m, d.e + k⟩, hm, hE, hE2, by rw [hval]; rfl⟩
    · push Not at hE2
      set t := (d.e + k - 971).toNat
      have ht : ((t : ℕ) : ℤ) = d.e + k - 971 := Int.toNat_of_nonneg (by omega)
      have hsplit : (2 : ℝ) ^ (d.e + k) = (2 : ℝ) ^ t * (2 : ℝ) ^ (971 : ℤ) := by
        rw [← zpow_natCast, ← zpow_add₀ (by norm_num), ht]; ring_nf
      refine ⟨⟨d.neg, d.m * 2 ^ t, 971⟩, ?_, by norm_num, le_rfl, ?_⟩
      · -- m·2^t < 2⁵³ from |x| < 2¹⁰²⁴
        have e : (2 : ℝ) ^ ((53 : ℤ) + 971) = 2 ^ (53 : ℤ) * (2 : ℝ) ^ (971 : ℤ) :=
          zpow_add₀ two_ne_zero 53 971
        rw [show (53 : ℤ) + 971 = 1024 by norm_num] at e
        have hlt : ((d.m : ℝ) * (2 : ℝ) ^ t) * (2 : ℝ) ^ (971 : ℤ) <
            (2 : ℝ) ^ (53 : ℤ) * 2 ^ (971 : ℤ) := by
          rw [← e, mul_assoc, ← hsplit]; exact hfin
        have h4 : (d.m : ℝ) * (2 : ℝ) ^ t < (2 : ℝ) ^ (53 : ℤ) :=
          lt_of_mul_lt_mul_right hlt (h2 971).le
        have e53 : (2 : ℝ) ^ (53 : ℤ) = ((2 ^ 53 : ℕ) : ℝ) := by
          rw [Nat.cast_pow, Nat.cast_ofNat, ← zpow_natCast]; rfl
        rw [e53] at h4
        have h5 : ((d.m * 2 ^ t : ℕ) : ℝ) < ((2 ^ 53 : ℕ) : ℝ) := by
          rw [Nat.cast_mul, Nat.cast_pow, Nat.cast_ofNat]; exact h4
        exact Nat.cast_lt.mp h5
      · rw [hval, hsplit]; simp only [Dec.val, Nat.cast_mul, Nat.cast_pow, Nat.cast_ofNat]
        generalize (2 : ℝ) ^ (971 : ℤ) = Z
        ring

/-- In a model whose `rep` contains the doubles, ONE rounded multiplication of a double by `2^k` with
a zero-or-normal finite result is exact: `fl(v·2^k) = v·2^k`. -/
theorem fl_pow2_mul (M : FPModel) (hrep : ∀ x, IsDbl x → M.rep x) {v : ℝ} (hv : IsDbl v) (k : ℤ)
    (hnorm : v * (2 : ℝ) ^ k = 0 ∨ (2 : ℝ) ^ (-1022 : ℤ) ≤ |v * (2 : ℝ) ^ k|)
    (hfin : |v * (2 : ℝ) ^ k| < (2 : ℝ) ^ (1024 : ℤ)) : M.fl (v * (2 : ℝ) ^ k) = v * (2 : ℝ) ^ k :=
  M.fl_exact _ (hrep _ (pow2_mul_isDbl hv k hnorm hfin))

/-- Without the normal-or-zero guard the step is NOT exact: `(2⁵² + 1)·2⁻¹⁰⁷⁴` (a normal double)
halved is `(2⁵² + 1)·2⁻¹⁰⁷⁵`, which is no double (its odd mantissa would need exponent `−1075`). -/
theorem pow2_mul_needs_guard :
    IsDbl (((2 ^ 52 + 1 : ℕ) : ℝ) * (2 : ℝ) ^ (-1074 : ℤ)) ∧
      ¬ IsDbl (((2 ^ 52 + 1 : ℕ) : ℝ) * (2 : ℝ) ^ (-1074 : ℤ) * (2 : ℝ) ^ (-1 : ℤ)) := by
  refine ⟨⟨⟨false, 2 ^ 52 + 1, -1074⟩, by norm_num, le_rfl, by norm_num, by simp [Dec.val]⟩, ?_⟩
  rintro ⟨d, hm, he1, he2, hval⟩
  -- |value| = (2⁵² + 1)·2⁻¹⁰⁷⁵ = d.m·2^e with e ≥ −1074 ⇒ 2⁵² + 1 = 2·d.m·2^(e+1074): even, contradiction
  have h := congrArg (fun z => |z|) hval
  rw [Dec.abs_val] at h
  have h2 : ∀ z : ℤ, (0 : ℝ) < (2 : ℝ) ^ z := fun z => zpow_pos (by norm_num) z
  rw [abs_of_pos (by positivity)] at h
  set t := (d.e + 1074).toNat
  have ht : ((t : ℕ) : ℤ) = d.e + 1074 := Int.toNat_of_nonneg (by omega)
  have hz : (2 : ℝ) ^ d.e = (2 : ℝ) ^ t * (2 : ℝ) ^ (-1074 : ℤ) := by
    rw [← zpow_natCast, ← zpow_add₀ (by norm_num), ht]; ring_nf
  rw [hz, mul_assoc, ← zpow_add₀ (by norm_num : (2 : ℝ) ≠ 0)] at h
  have h' : ((2 ^ 52 + 1 : ℕ) : ℝ) = 2 * (d.m * 2 ^ t) := by
    have hne : (2 : ℝ) ^ (-1075 : ℤ) ≠ 0 := (h2 _).ne'
    have e1 : (2 : ℝ) ^ (-1074 : ℤ) = 2 * (2 : ℝ) ^ (-1075 : ℤ) := by
      rw [show (-1074 : ℤ) = 1 + -1075 by norm_num, zpow_add₀ (by norm_num)]; norm_num
    rw [e1, show (-1074 : ℤ) + -1 = -1075 by norm_num] at h
    apply mul_right_cancel₀ hne
    linarith [h]
  have h'' : (2 ^ 52 + 1 : ℕ) = 2 * (d.m * 2 ^ t) := by exact_mod_cast h'
  omega

end Exact

/-! ## (b) Local minimality under scaling -/

section Scaled

variable {V ι : Type*} [NormedAddCommGroup V] [InnerProductSpace ℝ V] [FiniteDimensional ℝ V]
  [Fintype ι]

/-- The scaled QP: variables `x̃` with `x = C x̃`, rows scaled by `r_i > 0`:
`c̃ = C*c`, `H̃ = C*HC`, `ã_i = r_i·C*a_i`, `b̃_i = r_i b_i`. -/
noncomputable def QProb.scale (P : QProb V ι) (C : V →ₗ[ℝ] V) (r : ι → ℝ) : QProb V ι where
  c := LinearMap.adjoint C P.c
  H := LinearMap.adjoint C ∘ₗ P.H ∘ₗ C
  a := fun i => r i • LinearMap.adjoint C (P.a i)
  b := fun i => r i * P.b i
  E := P.E

variable (P : QProb V ι) (C : V ≃ₗ[ℝ] V) {r : ι → ℝ}

theorem scale_q (r : ι → ℝ) (x : V) : (P.scale C r).q x = P.q (C x) := by
  simp [QProb.q, QProb.scale, LinearMap.adjoint_inner_left, LinearMap.adjoint_inner_right]

theorem scale_feasible (hr : ∀ i, 0 < r i) (x : V) :
    (P.scale C r).Feasible x ↔ P.Feasible (C x) := by
  simp only [QProb.Feasible, QProb.scale, inner_smul_left, LinearMap.adjoint_inner_left,
    RCLike.conj_to_real, LinearEquiv.coe_coe]
  refine forall_congr' fun i => ?_
  have hri := hr i
  constructor
  · rintro ⟨h1, h2⟩
    exact ⟨fun hi => mul_left_cancel₀ hri.ne' (h1 hi),
      fun hi => le_of_mul_le_mul_left (h2 hi) hri⟩
  · rintro ⟨h1, h2⟩
    exact ⟨fun hi => by rw [h1 hi], fun hi => mul_le_mul_of_nonneg_left (h2 hi) hri.le⟩

/-- A linear map of a finite-dimensional space is Lipschitz. -/
theorem lin_lip (L : V →ₗ[ℝ] V) : ∃ K, 0 < K ∧ ∀ x y, dist (L x) (L y) ≤ K * dist x y := by
  let Lc := LinearMap.toContinuousLinearMap L
  refine ⟨‖Lc‖ + 1, by positivity, fun x y => ?_⟩
  rw [dist_eq_norm, dist_eq_norm, ← map_sub]
  have := Lc.le_opNorm (x - y)
  have h0 := norm_nonneg (x - y)
  calc ‖L (x - y)‖ = ‖Lc (x - y)‖ := rfl
    _ ≤ ‖Lc‖ * ‖x - y‖ := this
    _ ≤ (‖Lc‖ + 1) * ‖x - y‖ := by nlinarith

/-- **PO-SCALE (b), local minimizers**: `x̃` is a local minimizer of the scaled QP iff `C x̃` is one
of the original (`C` any linear automorphism, `r_i > 0`). Proved (statement under review). -/
theorem scale_localMin_iff (hr : ∀ i, 0 < r i) (x : V) :
    (P.scale C r).IsLocalMin x ↔ P.IsLocalMin (C x) := by
  obtain ⟨K, hK, hKl⟩ := lin_lip (C : V →ₗ[ℝ] V)
  obtain ⟨K', hK', hK'l⟩ := lin_lip (C.symm : V →ₗ[ℝ] V)
  simp only [QProb.IsLocalMin, scale_feasible P C hr, scale_q]
  constructor
  · rintro ⟨hf, δ, hδ, h⟩
    refine ⟨hf, δ / K', by positivity, fun y hy hd => ?_⟩
    have := h (C.symm y) (by simpa using hy) (by
      have := hK'l y (C x)
      simp only [LinearEquiv.coe_coe, LinearEquiv.symm_apply_apply] at this
      calc dist (C.symm y) x ≤ K' * dist y (C x) := this
        _ < K' * (δ / K') := mul_lt_mul_of_pos_left hd hK'
        _ = δ := by field_simp)
    simpa using this
  · rintro ⟨hf, δ, hδ, h⟩
    refine ⟨hf, δ / K, by positivity, fun y hy hd => h (C y) hy ?_⟩
    calc dist (C y) (C x) ≤ K * dist y x := hKl y x
      _ < K * (δ / K) := mul_lt_mul_of_pos_left hd hK
      _ = δ := by field_simp

/-- **PO-SCALE (b), strict local minimizers**. Proved (statement under review). -/
theorem scale_strictLocalMin_iff (hr : ∀ i, 0 < r i) (x : V) :
    (P.scale C r).IsStrictLocalMin x ↔ P.IsStrictLocalMin (C x) := by
  obtain ⟨K, hK, hKl⟩ := lin_lip (C : V →ₗ[ℝ] V)
  obtain ⟨K', hK', hK'l⟩ := lin_lip (C.symm : V →ₗ[ℝ] V)
  simp only [QProb.IsStrictLocalMin, scale_feasible P C hr, scale_q]
  constructor
  · rintro ⟨hf, δ, hδ, h⟩
    refine ⟨hf, δ / K', by positivity, fun y hy hd hne => ?_⟩
    have := h (C.symm y) (by simpa using hy) (by
      have := hK'l y (C x)
      simp only [LinearEquiv.coe_coe, LinearEquiv.symm_apply_apply] at this
      calc dist (C.symm y) x ≤ K' * dist y (C x) := this
        _ < K' * (δ / K') := mul_lt_mul_of_pos_left hd hK'
        _ = δ := by field_simp) (fun h' => hne (by rw [← h']; simp))
    simpa using this
  · rintro ⟨hf, δ, hδ, h⟩
    refine ⟨hf, δ / K, by positivity, fun y hy hd hne => h (C y) hy ?_ (fun h' => hne (C.injective h'))⟩
    calc dist (C y) (C x) ≤ K * dist y x := hKl y x
      _ < K * (δ / K) := mul_lt_mul_of_pos_left hd hK
      _ = δ := by field_simp

/-- **Rule SCALE, curvature on the working null space**: `H̃ ≻ 0` on `null(Ã_W)` iff `H ≻ 0` on
`null(A_W)` (congruence by `C`; `W` any set of rows, `r_i ≠ 0`). -/
theorem scale_pd_null_iff (hr : ∀ i, r i ≠ 0) (W : Set ι) :
    (∀ p, (∀ i ∈ W, ⟪(P.scale C r).a i, p⟫ = 0) → p ≠ 0 → 0 < ⟪p, (P.scale C r).H p⟫) ↔
      ∀ p, (∀ i ∈ W, ⟪P.a i, p⟫ = 0) → p ≠ 0 → 0 < ⟪p, P.H p⟫ := by
  have hrow : ∀ p i, ⟪(P.scale C r).a i, p⟫ = 0 ↔ ⟪P.a i, C p⟫ = 0 := fun p i => by
    simp only [QProb.scale, inner_smul_left, LinearMap.adjoint_inner_left, RCLike.conj_to_real,
      LinearEquiv.coe_coe]
    exact ⟨fun h => (mul_eq_zero.mp h).resolve_left (hr i), fun h => by rw [h, mul_zero]⟩
  have hcurv : ∀ p, ⟪p, (P.scale C r).H p⟫ = ⟪C p, P.H (C p)⟫ := fun p => by
    simp [QProb.scale, LinearMap.adjoint_inner_right]
  constructor
  · intro h p hp hp0
    have := h (C.symm p) (fun i hi => by rw [hrow]; simpa using hp i hi)
      (fun h0 => hp0 (by simpa using congrArg C h0))
    rwa [hcurv, LinearEquiv.apply_symm_apply] at this
  · intro h p hp hp0
    rw [hcurv]
    exact h (C p) (fun i hi => (hrow p i).mp (hp i hi)) (fun h0 => hp0 (C.injective (by simpa using h0)))

end Scaled

end QpKernelProofs

import Mathlib

/-!
# Coordinate vector and Frobenius norms (helpers for the round-4 files)

Plain coordinate vectors `n → ℝ` carry the sup norm in Mathlib, so the Euclidean norm is defined here
explicitly, `vn v = √(vᵀv)`, and connected to `EuclideanSpace` to inherit the triangle and
Cauchy–Schwarz inequalities. `frobSq M = Σᵢₖ Mᵢₖ²` and `frob M = √(frobSq M)` are the Frobenius norm.
A bound `σ ≤ σ_min(B)` is written `∀ v, σ·vn v ≤ vn (B v)` (the variational characterisation).
-/

namespace QpKernelProofs

open Matrix

variable {n : Type*} [Fintype n]

/-- The Euclidean norm of a coordinate vector. -/
noncomputable def vn (v : n → ℝ) : ℝ := √(v ⬝ᵥ v)

/-- The squared Frobenius norm. -/
def frobSq {m : Type*} [Fintype m] (M : Matrix n m ℝ) : ℝ := ∑ i, ∑ k, M i k ^ 2

/-- The Frobenius norm. -/
noncomputable def frob {m : Type*} [Fintype m] (M : Matrix n m ℝ) : ℝ := √(frobSq M)

theorem dot_self_nonneg (v : n → ℝ) : 0 ≤ v ⬝ᵥ v :=
  Finset.sum_nonneg fun i _ => mul_self_nonneg (v i)

theorem vn_nonneg (v : n → ℝ) : 0 ≤ vn v := Real.sqrt_nonneg _

theorem vn_sq (v : n → ℝ) : vn v ^ 2 = v ⬝ᵥ v := Real.sq_sqrt (dot_self_nonneg v)

theorem frobSq_nonneg {m : Type*} [Fintype m] (M : Matrix n m ℝ) : 0 ≤ frobSq M :=
  Finset.sum_nonneg fun _ _ => Finset.sum_nonneg fun _ _ => sq_nonneg _

theorem frob_sq {m : Type*} [Fintype m] (M : Matrix n m ℝ) : frob M ^ 2 = frobSq M :=
  Real.sq_sqrt (frobSq_nonneg M)

theorem frob_nonneg {m : Type*} [Fintype m] (M : Matrix n m ℝ) : 0 ≤ frob M := Real.sqrt_nonneg _

theorem vn_eq_norm (v : n → ℝ) : vn v = ‖(WithLp.toLp 2 v : EuclideanSpace ℝ n)‖ := by
  rw [EuclideanSpace.norm_eq, vn, dotProduct]
  congr 1
  refine Finset.sum_congr rfl fun i _ => ?_
  simp [sq]

theorem vn_add_le (v w : n → ℝ) : vn (v + w) ≤ vn v + vn w := by
  simp only [vn_eq_norm, WithLp.toLp_add]; exact norm_add_le _ _

theorem vn_sub_le (v w : n → ℝ) : vn (v - w) ≤ vn v + vn w := by
  simp only [vn_eq_norm, WithLp.toLp_sub]; exact norm_sub_le _ _

theorem vn_smul (c : ℝ) (v : n → ℝ) : vn (c • v) = |c| * vn v := by
  simp only [vn_eq_norm, WithLp.toLp_smul, norm_smul, Real.norm_eq_abs]

theorem vn_neg (v : n → ℝ) : vn (-v) = vn v := by
  simp only [vn_eq_norm, WithLp.toLp_neg, norm_neg]

theorem vn_eq_zero {v : n → ℝ} : vn v = 0 ↔ v = 0 := by
  rw [vn_eq_norm, norm_eq_zero]
  constructor
  · intro h; simpa using congrArg WithLp.ofLp h
  · rintro rfl; simp

theorem abs_dot_le (v w : n → ℝ) : |v ⬝ᵥ w| ≤ vn v * vn w := by
  have h := abs_real_inner_le_norm (WithLp.toLp 2 v : EuclideanSpace ℝ n) (WithLp.toLp 2 w)
  rw [← vn_eq_norm, ← vn_eq_norm] at h
  have e : inner ℝ (WithLp.toLp 2 v : EuclideanSpace ℝ n) (WithLp.toLp 2 w) = v ⬝ᵥ w := by
    simp [PiLp.inner_apply, dotProduct, mul_comm]
  rwa [e] at h

/-- Row-wise Cauchy–Schwarz: `‖Mv‖² ≤ ‖M‖_F²‖v‖²`. -/
theorem dot_mulVec_le {m : Type*} [Fintype m] (M : Matrix n m ℝ) (v : m → ℝ) :
    (M *ᵥ v) ⬝ᵥ (M *ᵥ v) ≤ frobSq M * (v ⬝ᵥ v) := by
  simp only [dotProduct, frobSq, Finset.sum_mul]
  refine Finset.sum_le_sum fun i _ => ?_
  have := Finset.sum_mul_sq_le_sq_mul_sq Finset.univ (fun k => M i k) v
  simp only [mulVec, dotProduct] at *
  calc (∑ k, M i k * v k) * (∑ k, M i k * v k) = (∑ k, M i k * v k) ^ 2 := by ring
    _ ≤ (∑ k, M i k ^ 2) * ∑ k, v k ^ 2 := this
    _ = ∑ k, M i k ^ 2 * ∑ k, v k * v k := by simp [sq, Finset.sum_mul]

theorem vn_mulVec_le {m : Type*} [Fintype m] (M : Matrix n m ℝ) (v : m → ℝ) :
    vn (M *ᵥ v) ≤ frob M * vn v := by
  rw [vn, frob, vn, ← Real.sqrt_mul (frobSq_nonneg M)]
  exact Real.sqrt_le_sqrt (dot_mulVec_le M v)

variable [DecidableEq n]

/-- `frobSq M = Σ_k ‖M e_k‖²` (columns). -/
theorem frobSq_eq_sum_cols {m : Type*} [Fintype m] (M : Matrix m n ℝ) :
    frobSq M = ∑ k, (M *ᵥ Pi.single k 1) ⬝ᵥ (M *ᵥ Pi.single k 1) := by
  simp only [frobSq, dotProduct, mulVec_single_one]
  rw [Finset.sum_comm]
  refine Finset.sum_congr rfl fun k _ => Finset.sum_congr rfl fun i _ => ?_
  simp [Matrix.col, sq]

theorem dot_single (k : n) : (Pi.single k (1 : ℝ) : n → ℝ) ⬝ᵥ Pi.single k 1 = 1 := by
  simp [dotProduct, Pi.single_apply]

theorem vn_single (k : n) : vn (Pi.single k (1 : ℝ) : n → ℝ) = 1 := by
  rw [vn, dot_single, Real.sqrt_one]

/-- **`σ ≤ σ_min(B)` ⇒ `σ²‖B⁻¹‖_F² ≤ m`** (the `√m` looseness of `1/‖B⁻¹‖_F` as a lower bound on
`σ_min`; T-LU r4 §1). -/
theorem sq_mul_frobSq_inv_le {B : Matrix n n ℝ} (hB : IsUnit B.det) {σ : ℝ} (hσ : 0 ≤ σ)
    (hlb : ∀ v, σ * vn v ≤ vn (B *ᵥ v)) : σ ^ 2 * frobSq B⁻¹ ≤ Fintype.card n := by
  rw [frobSq_eq_sum_cols, Finset.mul_sum]
  calc ∑ k, σ ^ 2 * ((B⁻¹ *ᵥ Pi.single k 1) ⬝ᵥ (B⁻¹ *ᵥ Pi.single k 1))
      ≤ ∑ _k : n, (1 : ℝ) := by
        refine Finset.sum_le_sum fun k _ => ?_
        have h := hlb (B⁻¹ *ᵥ Pi.single k 1)
        rw [mulVec_mulVec, mul_nonsing_inv _ hB, one_mulVec, vn_single] at h
        have h2 : (σ * vn (B⁻¹ *ᵥ Pi.single k 1)) ^ 2 ≤ 1 :=
          by nlinarith [mul_nonneg hσ (vn_nonneg (B⁻¹ *ᵥ Pi.single k 1))]
        rw [mul_pow, vn_sq] at h2
        exact h2
    _ = Fintype.card n := by simp

/-- **`σ_min(B) ≥ 1/‖B⁻¹‖_F`**: `‖v‖ ≤ ‖B⁻¹‖_F‖Bv‖`. -/
theorem vn_le_frob_inv {B : Matrix n n ℝ} (hB : IsUnit B.det) (v : n → ℝ) :
    vn v ≤ frob B⁻¹ * vn (B *ᵥ v) := by
  have := vn_mulVec_le B⁻¹ (B *ᵥ v)
  rwa [mulVec_mulVec, nonsing_inv_mul _ hB, one_mulVec] at this

end QpKernelProofs

import Mathlib

/-!
# T1, T3, T4, T5: the exact rank certificates (design rev8 §5.2; §11 items T1, T3, T4, T5)

Exact (real-arithmetic) forms of rev8 §5.2's Theorem S (a `σ_min` lower bound from an arbitrary
approximate inverse factor `X`), Theorem R (the distance of a candidate row to the working row space,
bracketed through an ARBITRARY coefficient vector `c`), Theorem G (the grown set) and Lemma B (a
ratio-test pivot is a distance). The executable S-FP/R-FP/G-FP/B-FP layers are not modelled.

## Encoding

* rev8 §5.2 stores the working rows as the columns `a_k` of `A ∈ ℝ^{n×m}`. Here `A : E →L[ℝ] V`,
  with `V` (the free-variable space `ℝⁿ`) and `E` (the coefficient space `ℝᵐ`) arbitrary
  finite-dimensional real inner-product spaces. `Aᵀ` is the Hilbert adjoint `ContinuousLinearMap.adjoint`,
  and `‖X‖₂` is the operator norm, which for Euclidean spaces IS the spectral norm. No coordinates are
  needed, so none are chosen; the statements specialise to `EuclideanSpace ℝ (Fin n)`.
* `σ ≤ σ_min(A)` is encoded as `SigmaLB A σ : ∀ v, σ‖v‖ ≤ ‖Av‖`. For `A` with `m` columns this is the
  variational characterisation `σ_min(A) = min_{‖v‖=1} ‖Av‖`, which is exactly the property every rev8
  §5.2 proof uses; it avoids singular-value machinery and makes no full-rank assumption.
* `d* = dist(a, range A)` is `dStar A a = ‖a − P a‖` with `P` the orthogonal projection onto
  `range A` (Mathlib `Submodule.starProjection`); `dStar_eq_iInf` proves it is the distance.
  `c* = A⁺a` is taken as ANY `c*` with `A c* = P a` (it exists, `exists_cStar`; it is unique when `A` is
  injective). Every theorem below holds for every such `c*`, so the pseudo-inverse need not be built.
* `[A a]` (the grown matrix) is written out: `(v, t) ↦ A v + t a` with the Euclidean norm
  `√(‖v‖² + t²)` on `E × ℝ` (Mathlib's product norm is the sup norm, so it is not used).
-/

namespace QpKernelProofs

set_option linter.unusedSectionVars false

open scoped RealInnerProductSpace
open ContinuousLinearMap

variable {V E : Type*} [NormedAddCommGroup V] [InnerProductSpace ℝ V] [FiniteDimensional ℝ V]
  [NormedAddCommGroup E] [InnerProductSpace ℝ E] [FiniteDimensional ℝ E]

/-- `σ ≤ σ_min(A)` (rev8 §5.2), as `σ‖v‖ ≤ ‖Av‖` for every `v`. -/
def SigmaLB (A : E →L[ℝ] V) (σ : ℝ) : Prop := ∀ v, σ * ‖v‖ ≤ ‖A v‖

theorem abs_inner_self_le_opNorm (T : E →L[ℝ] E) (y : E) : |⟪T y, y⟫| ≤ ‖T‖ * ‖y‖ ^ 2 := by
  calc |⟪T y, y⟫| ≤ ‖T y‖ * ‖y‖ := abs_real_inner_le_norm _ _
    _ ≤ ‖T‖ * ‖y‖ * ‖y‖ := by gcongr; exact T.le_opNorm y
    _ = ‖T‖ * ‖y‖ ^ 2 := by ring

/-- From `x² ≤ y²` with `x, y ≥ 0`. -/
theorem le_of_sq_le_sq' {x y : ℝ} (hy : 0 ≤ y) (h : x ^ 2 ≤ y ^ 2) : x ≤ y :=
  abs_le_of_sq_le_sq' h hy |>.2

/-! ### Theorem S (rev8 §5.2; §11 T3) -/

/-- **Theorem S** (rev8 §5.2): for ANY `X` with `η = ‖(AX)ᵀ(AX) − I‖₂ < 1`, `A` has full column rank
and `σ_min(A) ≥ √(1−η)/‖X‖₂`. Proved (statement under review). -/
theorem theoremS (A : E →L[ℝ] V) (X : E →L[ℝ] E)
    (hη : ‖adjoint (A ∘L X) ∘L (A ∘L X) - 1‖ < 1) :
    Function.Injective A ∧
      SigmaLB A (√(1 - ‖adjoint (A ∘L X) ∘L (A ∘L X) - 1‖) / ‖X‖) := by
  set η := ‖adjoint (A ∘L X) ∘L (A ∘L X) - 1‖ with hηdef
  have key : ∀ y, (1 - η) * ‖y‖ ^ 2 ≤ ‖A (X y)‖ ^ 2 := by
    intro y
    have h1 : ‖A (X y)‖ ^ 2 = ⟪(adjoint (A ∘L X) ∘L (A ∘L X)) y, y⟫ := by
      rw [comp_apply, adjoint_inner_left, real_inner_self_eq_norm_sq]; rfl
    have h2 : ⟪(adjoint (A ∘L X) ∘L (A ∘L X) - 1) y, y⟫ =
        ⟪(adjoint (A ∘L X) ∘L (A ∘L X)) y, y⟫ - ‖y‖ ^ 2 := by
      rw [sub_apply, inner_sub_left, one_apply_eq_self, real_inner_self_eq_norm_sq]
    have h3 := abs_inner_self_le_opNorm (adjoint (A ∘L X) ∘L (A ∘L X) - 1) y
    rw [h2, ← h1] at h3
    have := (abs_le.mp h3).1
    nlinarith
  have hpos : 0 < 1 - η := by linarith
  have hXinj : Function.Injective X := by
    intro y₁ y₂ h
    have h0 : A (X (y₁ - y₂)) = 0 := by rw [map_sub, h, sub_self, map_zero]
    have := key (y₁ - y₂)
    rw [h0, norm_zero] at this
    have hn : ‖y₁ - y₂‖ ^ 2 ≤ 0 := by nlinarith
    have : ‖y₁ - y₂‖ = 0 := by nlinarith [norm_nonneg (y₁ - y₂)]
    exact sub_eq_zero.mp (norm_eq_zero.mp this)
  have hXsurj : Function.Surjective X := by
    have := (LinearMap.injective_iff_surjective (f := (X : E →ₗ[ℝ] E))).mp hXinj
    exact this
  refine ⟨?_, ?_⟩
  · intro v₁ v₂ h
    obtain ⟨y, hy⟩ := hXsurj (v₁ - v₂)
    have h0 : A (X y) = 0 := by rw [hy, map_sub, h, sub_self]
    have := key y
    rw [h0, norm_zero] at this
    have hn : ‖y‖ ^ 2 ≤ 0 := by nlinarith
    have hy0 : ‖y‖ = 0 := by nlinarith [norm_nonneg y]
    rw [norm_eq_zero.mp hy0, map_zero] at hy
    exact sub_eq_zero.mp hy.symm
  · intro v
    obtain ⟨y, rfl⟩ := hXsurj v
    have hsq : √(1 - η) * ‖y‖ ≤ ‖A (X y)‖ := by
      apply le_of_sq_le_sq' (norm_nonneg _)
      rw [mul_pow, Real.sq_sqrt hpos.le]
      exact key y
    rcases (norm_nonneg X).eq_or_lt with h0 | h0
    · rw [← h0, div_zero, zero_mul]; exact norm_nonneg _
    · calc √(1 - η) / ‖X‖ * ‖X y‖ ≤ √(1 - η) / ‖X‖ * (‖X‖ * ‖y‖) := by
            gcongr; exact X.le_opNorm y
        _ = √(1 - η) * ‖y‖ := by field_simp
        _ ≤ ‖A (X y)‖ := hsq

/-! ### The distance `d*` and the coefficient vector `c*` -/

/-- The working row space `range A` (rev8 §5.2). -/
abbrev rangeA (A : E →L[ℝ] V) : Submodule ℝ V := LinearMap.range (A : E →ₗ[ℝ] V)

/-- `d* = dist(a, range A)` (rev8 §5.2), as the norm of the projection residual. -/
noncomputable def dStar (A : E →L[ℝ] V) (a : V) : ℝ := ‖a - (rangeA A).starProjection a‖

theorem dStar_eq_iInf (A : E →L[ℝ] V) (a : V) :
    dStar A a = ⨅ x : rangeA A, ‖a - x‖ :=
  Submodule.starProjection_minimal a

theorem exists_cStar (A : E →L[ℝ] V) (a : V) : ∃ cs : E, A cs = (rangeA A).starProjection a := by
  obtain ⟨cs, hcs⟩ := (rangeA A).starProjection_apply_mem a
  exact ⟨cs, hcs⟩

/-- `d* ≤ ‖a − Ac‖` for every `c`. -/
theorem dStar_le (A : E →L[ℝ] V) (a : V) (c : E) : dStar A a ≤ ‖a - A c‖ := by
  rw [dStar_eq_iInf]
  exact ciInf_le ⟨0, by
    rintro _ ⟨x, rfl⟩; exact norm_nonneg _⟩ (⟨A c, c, rfl⟩ : rangeA A)

/-- `‖x − Px‖ ≤ ‖x‖`. -/
theorem norm_sub_proj_le (K : Submodule ℝ V) [K.HasOrthogonalProjection] (x : V) :
    ‖x - K.starProjection x‖ ≤ ‖x‖ := by
  have h : x - K.starProjection x = Kᗮ.starProjection x := by
    rw [Submodule.starProjection_orthogonal']; rfl
  rw [h]; exact Submodule.norm_starProjection_apply_le _ x

/-- `P(Ac) = Ac`. -/
theorem proj_A (A : E →L[ℝ] V) (c : E) : (rangeA A).starProjection (A c) = A c :=
  Submodule.starProjection_eq_self_iff.mpr ⟨c, rfl⟩

/-- `x − Px` is orthogonal to `Au`. -/
theorem inner_resid_A (A : E →L[ℝ] V) (x : V) (u : E) :
    ⟪x - (rangeA A).starProjection x, A u⟫ = 0 :=
  Submodule.starProjection_inner_eq_zero x (A u) ⟨u, rfl⟩

/-- The key estimate of Theorem R: `‖Px‖ ≤ ‖Aᵀx‖/σ`. -/
theorem norm_proj_le (A : E →L[ℝ] V) {σ : ℝ} (hσ : 0 < σ) (hA : SigmaLB A σ) (x : V) :
    ‖(rangeA A).starProjection x‖ ≤ ‖adjoint A x‖ / σ := by
  obtain ⟨u, hu⟩ := (rangeA A).starProjection_apply_mem x
  set Px := (rangeA A).starProjection x
  have hu' : A u = Px := hu
  have h1 : ‖Px‖ ^ 2 = ⟪u, adjoint A x⟫ := by
    have h0 := inner_resid_A A x u
    rw [hu', inner_sub_left] at h0
    rw [adjoint_inner_right, hu', ← real_inner_self_eq_norm_sq]
    have := real_inner_comm x Px
    linarith
  have h2 : ⟪u, adjoint A x⟫ ≤ ‖u‖ * ‖adjoint A x‖ := real_inner_le_norm _ _
  have h3 : σ * ‖u‖ ≤ ‖Px‖ := hu' ▸ hA u
  rw [le_div_iff₀ hσ]
  rcases (norm_nonneg Px).eq_or_lt with h0 | h0
  · rw [← h0, zero_mul]; exact norm_nonneg _
  · have : ‖Px‖ * (‖Px‖ * σ) ≤ ‖Px‖ * ‖adjoint A x‖ := by
      calc ‖Px‖ * (‖Px‖ * σ) = σ * ‖Px‖ ^ 2 := by ring
        _ ≤ σ * (‖u‖ * ‖adjoint A x‖) := by rw [h1]; exact mul_le_mul_of_nonneg_left h2 hσ.le
        _ = (σ * ‖u‖) * ‖adjoint A x‖ := by ring
        _ ≤ ‖Px‖ * ‖adjoint A x‖ := by gcongr
    exact le_of_mul_le_mul_left this h0

/-! ### Theorem R (rev8 §5.2; §11 T1) -/

/-- `d* = ‖r − Pr‖` for the residual `r = a − Ac` of ANY `c`. -/
theorem dStar_eq_resid (A : E →L[ℝ] V) (a : V) (c : E) :
    dStar A a = ‖(a - A c) - (rangeA A).starProjection (a - A c)‖ := by
  rw [dStar, map_sub, proj_A]
  congr 1; abel

/-- **Theorem R (R1)** (rev8 §5.2): `0 < σ ≤ σ_min(A)`, `c` ARBITRARY, `‖(a − Ac) − r̂‖ ≤ e_r` ⇒
`d* ≥ ‖r̂‖ − ‖Aᵀr̂‖/σ − e_r`. Proved (statement under review). -/
theorem theoremR1 (A : E →L[ℝ] V) {σ : ℝ} (hσ : 0 < σ) (hA : SigmaLB A σ) (a : V) (c : E)
    (rhat : V) (er : ℝ) (her : ‖(a - A c) - rhat‖ ≤ er) :
    ‖rhat‖ - ‖adjoint A rhat‖ / σ - er ≤ dStar A a := by
  set K := rangeA A
  set r := a - A c
  set δ := r - rhat
  have hP := norm_proj_le A hσ hA rhat
  have e1 : ‖rhat‖ ≤ ‖rhat - K.starProjection rhat‖ + ‖K.starProjection rhat‖ := by
    have := norm_add_le (rhat - K.starProjection rhat) (K.starProjection rhat)
    simpa using this
  have e2 : rhat - K.starProjection rhat = (r - K.starProjection r) - (δ - K.starProjection δ) := by
    simp only [δ, map_sub]; abel
  have e3 : ‖rhat - K.starProjection rhat‖ ≤ dStar A a + er := by
    rw [e2, dStar_eq_resid A a c]
    calc _ ≤ ‖r - K.starProjection r‖ + ‖δ - K.starProjection δ‖ := norm_sub_le _ _
      _ ≤ ‖r - K.starProjection r‖ + er := by
          gcongr; exact (norm_sub_proj_le K δ).trans her
  linarith

/-- **Theorem R (R2)** (rev8 §5.2): `d* ≤ ‖r̂‖ + e_r`. Proved (statement under review). -/
theorem theoremR2 (A : E →L[ℝ] V) (a : V) (c : E) (rhat : V) (er : ℝ)
    (her : ‖(a - A c) - rhat‖ ≤ er) : dStar A a ≤ ‖rhat‖ + er := by
  have h1 := dStar_le A a c
  have h2 : ‖a - A c‖ ≤ ‖rhat‖ + ‖(a - A c) - rhat‖ := by
    have := norm_add_le rhat ((a - A c) - rhat); simpa using this
  linarith

/-- **Theorem R (R3)** (rev8 §5.2): for any `c*` with `A c* = P a` (in particular `c* = A⁺a`),
`‖c* − c‖ ≤ ‖Aᵀr̂‖/σ² + e_r/σ`. Proved (statement under review). -/
theorem theoremR3 (A : E →L[ℝ] V) {σ : ℝ} (hσ : 0 < σ) (hA : SigmaLB A σ) (a : V) (c cs : E)
    (hcs : A cs = (rangeA A).starProjection a) (rhat : V) (er : ℝ)
    (her : ‖(a - A c) - rhat‖ ≤ er) :
    ‖cs - c‖ ≤ ‖adjoint A rhat‖ / σ ^ 2 + er / σ := by
  set K := rangeA A
  have hAc : A (cs - c) = K.starProjection rhat + K.starProjection ((a - A c) - rhat) := by
    have e : rhat + ((a - A c) - rhat) = a - A c := by abel
    rw [map_sub, hcs, ← map_add, e, map_sub, proj_A]
  have h1 : σ * ‖cs - c‖ ≤ ‖adjoint A rhat‖ / σ + er := by
    calc σ * ‖cs - c‖ ≤ ‖A (cs - c)‖ := hA _
      _ ≤ ‖K.starProjection rhat‖ + ‖K.starProjection ((a - A c) - rhat)‖ := by
          rw [hAc]; exact norm_add_le _ _
      _ ≤ ‖adjoint A rhat‖ / σ + er := by
          gcongr
          · exact norm_proj_le A hσ hA rhat
          · exact (Submodule.norm_starProjection_apply_le _ _).trans her
  have : ‖adjoint A rhat‖ / σ ^ 2 + er / σ = (‖adjoint A rhat‖ / σ + er) / σ := by
    field_simp
  rw [this, le_div_iff₀ hσ]
  linarith

/-! ### Theorem G (rev8 §5.2; §11 T4) -/

/-- The 2×2 pencil inequality of Theorem G's proof: for `p, q, κ ≥ 0` and `0 ≤ ν ≤ p + κq`,
`σ²d²/((1+κ²)σ² + d²) · (ν² + q²) ≤ σ²p² + d²q²` (signs of `p, q, κ` are not needed). -/
theorem pencil_bound (σ d κ p q ν : ℝ) (hν0 : 0 ≤ ν)
    (hν : ν ≤ p + κ * q) :
    σ ^ 2 * d ^ 2 / ((1 + κ ^ 2) * σ ^ 2 + d ^ 2) * (ν ^ 2 + q ^ 2) ≤
      σ ^ 2 * p ^ 2 + d ^ 2 * q ^ 2 := by
  set T := (1 + κ ^ 2) * σ ^ 2 + d ^ 2
  have hT : 0 ≤ T := by positivity
  rcases hT.eq_or_lt with h0 | h0
  · rw [← h0, div_zero, zero_mul]; positivity
  · have hν2 : ν ^ 2 ≤ (p + κ * q) ^ 2 := pow_le_pow_left₀ hν0 hν 2
    have hlam : 0 ≤ σ ^ 2 * d ^ 2 / T := by positivity
    calc σ ^ 2 * d ^ 2 / T * (ν ^ 2 + q ^ 2)
        ≤ σ ^ 2 * d ^ 2 / T * ((p + κ * q) ^ 2 + q ^ 2) := by gcongr
      _ ≤ σ ^ 2 * p ^ 2 + d ^ 2 * q ^ 2 := by
          rw [div_mul_eq_mul_div, div_le_iff₀ h0]
          -- T(σ²p² + d²q²) − σ²d²((p+κq)² + q²) = σ⁴p² + (κσ²p − d²q)²
          nlinarith [sq_nonneg (κ * σ ^ 2 * p - d ^ 2 * q), sq_nonneg (σ ^ 2 * p)]

/-- **Theorem G**, squared form: with `σ_min(A) ≥ σ ≥ 0`, any `c*` with `A c* = P a`, and
`κ = ‖c*‖`, `‖Av + ta‖² ≥ σ²d*²/((1+κ²)σ² + d*²) · (‖v‖² + t²)`. -/
theorem theoremG_sq (A : E →L[ℝ] V) {σ : ℝ} (hσ : 0 ≤ σ) (hA : SigmaLB A σ) (a : V) (cs : E)
    (hcs : A cs = (rangeA A).starProjection a) (v : E) (t : ℝ) :
    σ ^ 2 * dStar A a ^ 2 / ((1 + ‖cs‖ ^ 2) * σ ^ 2 + dStar A a ^ 2) * (‖v‖ ^ 2 + t ^ 2) ≤
      ‖A v + t • a‖ ^ 2 := by
  set K := rangeA A
  set w := v + t • cs
  set rs := a - K.starProjection a
  have hsplit : A v + t • a = A w + t • rs := by
    simp only [w, rs, map_add, map_smul, hcs, smul_sub]; abel
  have horth : ⟪A w, rs⟫ = 0 := by rw [real_inner_comm]; exact inner_resid_A A a w
  have hpyth : ‖A w + t • rs‖ ^ 2 = ‖A w‖ ^ 2 + t ^ 2 * dStar A a ^ 2 := by
    rw [@norm_add_sq_real, inner_smul_right, horth, mul_zero, mul_zero, add_zero, norm_smul,
      Real.norm_eq_abs, mul_pow, sq_abs]
    rfl
  have hAw : σ ^ 2 * ‖w‖ ^ 2 ≤ ‖A w‖ ^ 2 := by
    rw [← mul_pow]; exact pow_le_pow_left₀ (by positivity) (hA w) 2
  have hv : ‖v‖ ≤ ‖w‖ + ‖cs‖ * |t| := by
    have : v = w - t • cs := by simp [w]
    rw [this]
    calc ‖w - t • cs‖ ≤ ‖w‖ + ‖t • cs‖ := norm_sub_le _ _
      _ = ‖w‖ + ‖cs‖ * |t| := by rw [norm_smul, Real.norm_eq_abs, mul_comm]
  have hb := pencil_bound σ (dStar A a) ‖cs‖ ‖w‖ |t| ‖v‖ (norm_nonneg _) hv
  rw [sq_abs] at hb
  rw [hsplit, hpyth]
  nlinarith

/-- **Theorem G** (rev8 §5.2), as stated: with `s = d*/√(1+‖c*‖²)`,
`σ_min([A a]) ≥ σ s / hypot(σ, s)`, i.e. `(σs/√(σ²+s²)) · √(‖v‖²+t²) ≤ ‖Av + ta‖` for all `(v, t)`.
`σ ≥ 0` is an explicit hypothesis (rev8 maintains `σ_lo > 0`); at `σ = 0` the bound is trivially 0.
Proved (statement under review). -/
theorem theoremG (A : E →L[ℝ] V) {σ : ℝ} (hσ : 0 ≤ σ) (hA : SigmaLB A σ) (a : V) (cs : E)
    (hcs : A cs = (rangeA A).starProjection a) (v : E) (t : ℝ) :
    let s := dStar A a / √(1 + ‖cs‖ ^ 2)
    σ * s / √(σ ^ 2 + s ^ 2) * √(‖v‖ ^ 2 + t ^ 2) ≤ ‖A v + t • a‖ := by
  intro s
  have hd : 0 ≤ dStar A a := norm_nonneg _
  have h1 : 0 < 1 + ‖cs‖ ^ 2 := by positivity
  have hs : 0 ≤ s := by positivity
  have hsq : s ^ 2 = dStar A a ^ 2 / (1 + ‖cs‖ ^ 2) := by
    rw [div_pow, Real.sq_sqrt h1.le]
  have hlam : (σ * s / √(σ ^ 2 + s ^ 2)) ^ 2 =
      σ ^ 2 * dStar A a ^ 2 / ((1 + ‖cs‖ ^ 2) * σ ^ 2 + dStar A a ^ 2) := by
    rw [div_pow, Real.sq_sqrt (by positivity), mul_pow, hsq]
    rcases (sq_nonneg σ).eq_or_lt with h0 | h0
    · rw [← h0]; simp
    · field_simp
  apply le_of_sq_le_sq' (norm_nonneg _)
  rw [mul_pow, hlam, Real.sq_sqrt (by positivity)]
  exact theoremG_sq A hσ hA a cs hcs v t

/-- Maintenance of `σ_lo` under `dropRow`/`freePin` (rev8 §5.2, after G-FP): removing a column
cannot lower `σ_min` — a lower bound for `[A a]` is one for `A`. -/
theorem sigmaLB_of_grown (A : E →L[ℝ] V) (a : V) {σ : ℝ}
    (h : ∀ v (t : ℝ), σ * √(‖v‖ ^ 2 + t ^ 2) ≤ ‖A v + t • a‖) : SigmaLB A σ := by
  intro v
  have := h v 0
  simpa [Real.sqrt_sq (norm_nonneg v)] using this

/-- Pins-as-rows (rev8 §5.2): appending rows can only lengthen `Av` — if `‖Av‖ ≤ ‖A'v‖` for all `v`
(e.g. `A'` is `A` with rows appended), a lower bound for `A` is one for `A'`. -/
theorem sigmaLB_mono {V' : Type*} [NormedAddCommGroup V'] [InnerProductSpace ℝ V']
    (A : E →L[ℝ] V) (A' : E →L[ℝ] V') (hle : ∀ v, ‖A v‖ ≤ ‖A' v‖) {σ : ℝ}
    (h : SigmaLB A σ) : SigmaLB A' σ := fun v => (h v).trans (hle v)

/-! ### Lemma B (rev8 §5.2; §11 T5) -/

/-- **Lemma B** (rev8 §5.2): for `0 < σ ≤ σ_min(A)` and any `p ≠ 0`,
`d* ≥ (|aᵀp| − (‖a‖/σ)‖Aᵀp‖)/‖p‖`. Proved (statement under review). -/
theorem lemmaB (A : E →L[ℝ] V) {σ : ℝ} (hσ : 0 < σ) (hA : SigmaLB A σ) (a p : V) (hp : p ≠ 0) :
    (|⟪a, p⟫| - ‖a‖ / σ * ‖adjoint A p‖) / ‖p‖ ≤ dStar A a := by
  obtain ⟨cs, hcs⟩ := exists_cStar A a
  set K := rangeA A
  set rs := a - K.starProjection a
  have hpn : 0 < ‖p‖ := norm_pos_iff.mpr hp
  have hcsn : ‖cs‖ ≤ ‖a‖ / σ := by
    rw [le_div_iff₀ hσ, mul_comm]
    calc σ * ‖cs‖ ≤ ‖A cs‖ := hA cs
      _ = ‖K.starProjection a‖ := by rw [hcs]
      _ ≤ ‖a‖ := Submodule.norm_starProjection_apply_le _ _
  have hdecomp : ⟪rs, p⟫ = ⟪a, p⟫ - ⟪cs, adjoint A p⟫ := by
    rw [adjoint_inner_right, hcs, inner_sub_left]
  have h1 : |⟪cs, adjoint A p⟫| ≤ ‖a‖ / σ * ‖adjoint A p‖ :=
    (abs_real_inner_le_norm _ _).trans (by gcongr)
  have h2 : |⟪rs, p⟫| ≤ dStar A a * ‖p‖ := abs_real_inner_le_norm _ _
  have h3 : |⟪a, p⟫| ≤ |⟪rs, p⟫| + |⟪cs, adjoint A p⟫| := by
    rw [show ⟪a, p⟫ = ⟪rs, p⟫ + ⟪cs, adjoint A p⟫ by rw [hdecomp]; ring]
    exact abs_add_le _ _
  rw [div_le_iff₀ hpn]
  linarith

/-- The exact content of rev8 §5.2's "consequence" of Lemma B: with pivot `|aᵀp|/‖p‖ ≥ τ` and face
defect `‖Aᵀp‖/‖p‖ ≤ τσ/2`, `d* ≥ τ(1 − ‖a‖/2)`, which is `≥ τ/2` only when `‖a‖ ≤ 1`. -/
theorem lemmaB_consequence (A : E →L[ℝ] V) {σ : ℝ} (hσ : 0 < σ) (hA : SigmaLB A σ) (a p : V)
    (hp : p ≠ 0) {τ : ℝ} (hpiv : τ ≤ |⟪a, p⟫| / ‖p‖)
    (hdef : ‖adjoint A p‖ / ‖p‖ ≤ τ * σ / 2) :
    τ * (1 - ‖a‖ / 2) ≤ dStar A a := by
  have hB := lemmaB A hσ hA a p hp
  have hpn : 0 < ‖p‖ := norm_pos_iff.mpr hp
  have e : (|⟪a, p⟫| - ‖a‖ / σ * ‖adjoint A p‖) / ‖p‖ =
      |⟪a, p⟫| / ‖p‖ - ‖a‖ / σ * (‖adjoint A p‖ / ‖p‖) := by
    field_simp
  rw [e] at hB
  have h2 : ‖a‖ / σ * (‖adjoint A p‖ / ‖p‖) ≤ ‖a‖ / σ * (τ * σ / 2) := by gcongr
  have h3 : ‖a‖ / σ * (τ * σ / 2) = τ * (‖a‖ / 2) := by field_simp
  nlinarith

/-! #### Counterexample to the stated consequence of Lemma B when `‖a‖ > 1`

rev8 §5.2 states after B-FP: a blocker with pivot `|aᵀp|/‖p‖ ≥ τ_piv` is certified INDEPENDENT at
`τ_R = τ_piv/2` whenever the face defect `‖Aᵀp‖/‖p‖` is below `τ_piv σ_lo/2`, "up to the rounding
terms". `lemmaB_consequence` shows the exact guarantee is `τ(1 − ‖a‖/2)`, which is below `τ/2` when
`‖a‖ > 1`, and §5.2 SCALE stores rows with `‖a‖ ∈ [0.49, 1.01]` ("no formula below assumes that a norm
is at most 1"). The gap is an exact-arithmetic one (up to `0.005 τ_piv`), not a rounding term:
in `ℝ²` with `A = e₁` (`σ = σ_min = 1`), `a = (1.006, 0.0199)` (`‖a‖ < 1.01`), `p = (200, 9999)`
(`‖p‖ = 10001`), `τ = 0.04`: pivot `≈ 0.040014 ≥ τ`, defect `200/10001 < τσ/2 = 0.02`, yet
`d* = 0.0199 < τ/2`. So NO certificate can return INDEPENDENT at `τ/2` there (the verdict is BAND).
-/

/-- **Counterexample** to rev8 §5.2's consequence of Lemma B for stored rows with `1 < ‖a‖ ≤ 1.01`
(see the comment above). -/
theorem lemmaB_consequence_counterexample :
    let e0 : EuclideanSpace ℝ (Fin 2) := EuclideanSpace.single 0 1
    let A : ℝ →L[ℝ] EuclideanSpace ℝ (Fin 2) := ContinuousLinearMap.toSpanSingleton ℝ e0
    let a : EuclideanSpace ℝ (Fin 2) := !₂[503 / 500, 199 / 10000]
    let p : EuclideanSpace ℝ (Fin 2) := !₂[200, 9999]
    let τ : ℝ := 1 / 25
    SigmaLB A 1 ∧ ‖a‖ ≤ 101 / 100 ∧ p ≠ 0 ∧ τ ≤ |⟪a, p⟫| / ‖p‖ ∧
      ‖adjoint A p‖ / ‖p‖ < τ * 1 / 2 ∧ dStar A a < τ / 2 := by
  intro e0 A a p τ
  have he0 : ‖e0‖ = 1 := by simp [e0]
  have hnp : ‖p‖ = 10001 := by
    rw [EuclideanSpace.norm_eq]
    simp [p, Fin.sum_univ_two]
    rw [show (200 : ℝ) ^ 2 + 9999 ^ 2 = 10001 ^ 2 by norm_num]
    exact Real.sqrt_sq (by norm_num)
  have hadj : adjoint A p = 200 := by
    have h := adjoint_inner_right A (1 : ℝ) p
    simp only [A, ContinuousLinearMap.toSpanSingleton_apply, one_smul, e0,
      EuclideanSpace.inner_single_left] at h
    simpa [p] using h
  refine ⟨?_, ?_, ?_, ?_, ?_, ?_⟩
  · intro v
    simp [A, norm_smul, he0]
  · rw [EuclideanSpace.norm_eq]
    simp [a, Fin.sum_univ_two]
    rw [Real.sqrt_le_left (by norm_num)]
    norm_num
  · intro h
    have := congrArg (fun x : EuclideanSpace ℝ (Fin 2) => x 0) h
    simp [p] at this
  · rw [hnp]
    simp [a, p, EuclideanSpace.inner_eq_star_dotProduct, dotProduct, Fin.sum_univ_two, τ]
    rw [abs_of_pos (by norm_num), le_div_iff₀ (by norm_num)]
    norm_num
  · rw [hadj, hnp]; norm_num [τ]
  · calc dStar A a ≤ ‖a - A (503 / 500)‖ := dStar_le A a _
      _ = 199 / 10000 := by
          rw [EuclideanSpace.norm_eq]
          simp [a, A, e0, Fin.sum_univ_two]
          rw [Real.sqrt_sq (by norm_num)]
      _ < τ / 2 := by norm_num [τ]

end QpKernelProofs

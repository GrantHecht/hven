import Mathlib

/-!
# The damped quasi-Newton matrices stay positive definite; how far they can grow

The code is `LbfgsDamped` (`src/sqp/quasi_newton/lbfgs_damped.cpp`, a window of `m = 10` pairs) and
`DenseDampedBfgs` (`qn_models.cpp`, all pairs since the last reset). Both damp a pair as Powell did,
refuse it by the same tests, and apply the BFGS formula. The driver sets the two upper limits to
`1e8` times the start value `σ₀` (`SqpSolverImpl::build_qn_subproblem`).

A pair that is not refused has `c |s|² ≤ s'r` with `c = 1e-8` and `|r|² ≤ C s'r` with
`C = 1e8 σ₀` (`Good`).

* `damped_curvature`: the damped pair has `s'r ≥ 0.2 s'Bs`, so above 0.
* `upd_pos`: an update with `s'r > 0` keeps a positive definite matrix positive definite.
* `upd_upper`: it adds at most `C` to the largest eigenvalue; `upd_lower`: a lower bound `μ` of the
  smallest one becomes at least `c μ / (4 (2 C + μ))`.
* `window_bounds`: **the window model is positive definite and bounded**, with bounds that depend on
  the number of pairs in the window, on the limits and on the start scale `σ` of the replay, so on
  no number of steps: the code cuts `σ` to fixed limits (`sigma_min`, `sigma_max`).
* `truncated_bounds`: leaving out the small terms of the spectral form keeps such bounds.
* `dense_pos`, `dense_upper`: the full-memory model is positive definite, and after `k` updates
  since a reset its largest eigenvalue is at most `σmax + k C`. `kept_diagonal_bounds`: the diagonal
  that a reset keeps lies between the limits.
* `dense_grows`: RULE-LEVEL. **The full-memory model is not bounded.** From any start value an
  endless run of pairs with `|r|² / s'r ≤ 13/4`, none of them damped, scaled or refused, lets the
  matrix grow by more than 1.4 at each update. So the linear bound of `dense_upper` has the right
  order. A bound that grows linearly is what the convergence theory of trust-region methods after
  Powell (1984) still allows; a constant bound cannot be claimed.

**Gaps.** Exact numbers. The code forms the window matrix from its compact form and the full one by
the formula, both in double precision, and tests whether the matrix is positive definite. A window
matrix that fails is not declared convex (`positive_definite`); an update of the full model whose
Cholesky factorization fails is refused, and the matrix before it stays. **With
`lbfgs_nonlinear_only` (off by default) all of this is about the matrix of the variables that enter
nonlinearly.** The others get no curvature (`MaskedQnModel`), so the matrix of the subproblem is
then only positive semidefinite. The lower bound of `window_bounds` is positive and far too small to
be of use in practice. `dense_grows` was found by hand, and no solve was searched for such pairs;
whether the gradients of a smooth problem can give such pairs along a convergent run is not decided
here. The damped pair depends on the matrix it was formed with; when the window is replayed from
another start, only `Good` is used, which holds for each stored pair. -/

namespace GlobalizationProofs.SqpQuasiNewton

open Matrix Finset

variable {κ : Type*} [Fintype κ]

/-- The BFGS formula. -/
noncomputable def upd (B : Matrix κ κ ℝ) (s r : κ → ℝ) : Matrix κ κ ℝ :=
  B - (s ⬝ᵥ B *ᵥ s)⁻¹ • vecMulVec (B *ᵥ s) (B *ᵥ s) + (s ⬝ᵥ r)⁻¹ • vecMulVec r r

/-- Powell's factor: 1, or what makes the curvature of the pair 0.8 of that of the matrix. -/
noncomputable def powell (sBs sy : ℝ) : ℝ :=
  if sy < 1 / 5 * sBs then 4 / 5 * sBs / (sBs - sy) else 1

/-- The damped second vector. -/
noncomputable def damped (B : Matrix κ κ ℝ) (s y : κ → ℝ) : κ → ℝ :=
  powell (s ⬝ᵥ B *ᵥ s) (s ⬝ᵥ y) • y + (1 - powell (s ⬝ᵥ B *ᵥ s) (s ⬝ᵥ y)) • B *ᵥ s

/-- What the tests of an update leave: the step is not zero, and the two curvature tests hold. -/
structure Good (c C : ℝ) (s r : κ → ℝ) : Prop where
  step : s ≠ 0
  floor : c * (s ⬝ᵥ s) ≤ s ⬝ᵥ r
  cap : r ⬝ᵥ r ≤ C * (s ⬝ᵥ r)

/-- Every value of the quadratic form lies between `μ` and `M` times the square of the length. -/
def Between (μ M : ℝ) (B : Matrix κ κ ℝ) : Prop :=
  ∀ v : κ → ℝ, μ * (v ⬝ᵥ v) ≤ v ⬝ᵥ B *ᵥ v ∧ v ⬝ᵥ B *ᵥ v ≤ M * (v ⬝ᵥ v)

/-! ### Damping -/

theorem powell_curvature {sBs sy : ℝ} (h : 0 < sBs) :
    1 / 5 * sBs ≤ powell sBs sy * sy + (1 - powell sBs sy) * sBs := by
  unfold powell
  split_ifs with h1
  · have h2 : 0 < sBs - sy := by linarith
    have h3 : 4 / 5 * sBs / (sBs - sy) * (sBs - sy) = 4 / 5 * sBs := div_mul_cancel₀ _ h2.ne'
    linarith
  · linarith [not_lt.1 h1]

/-- **The damped pair has curvature**, whatever the given one had. -/
theorem damped_curvature {B : Matrix κ κ ℝ} {s : κ → ℝ} (y : κ → ℝ) (h : 0 < s ⬝ᵥ B *ᵥ s) :
    1 / 5 * (s ⬝ᵥ B *ᵥ s) ≤ s ⬝ᵥ damped B s y := by
  simp only [damped, dotProduct_add, dotProduct_smul, smul_eq_mul]
  exact powell_curvature h

/-! ### One update -/

theorem dot_self_pos {v : κ → ℝ} (h : v ≠ 0) : 0 < v ⬝ᵥ v :=
  lt_of_le_of_ne (sum_nonneg fun i _ => mul_self_nonneg (v i))
    fun h' => h (dotProduct_self_eq_zero.1 h'.symm)

theorem dot_self_nonneg (v : κ → ℝ) : 0 ≤ v ⬝ᵥ v := sum_nonneg fun i _ => mul_self_nonneg (v i)

theorem dot_sq_le (v w : κ → ℝ) : (v ⬝ᵥ w) ^ 2 ≤ (v ⬝ᵥ v) * (w ⬝ᵥ w) := by
  have := sum_mul_sq_le_sq_mul_sq univ v w
  simpa only [dotProduct, ← pow_two] using this

theorem Good.pos {c C : ℝ} {s r : κ → ℝ} (h : Good c C s r) (hc : 0 < c) : 0 < s ⬝ᵥ r :=
  (mul_pos hc (dot_self_pos h.step)).trans_le h.floor

theorem quad_vecMulVec (v a : κ → ℝ) : v ⬝ᵥ vecMulVec a a *ᵥ v = (v ⬝ᵥ a) ^ 2 := by
  rw [vecMulVec_mulVec, dotProduct_smul, dotProduct_comm a v]
  simp [pow_two]

theorem upd_quad (B : Matrix κ κ ℝ) (s r v : κ → ℝ) : v ⬝ᵥ upd B s r *ᵥ v =
    v ⬝ᵥ B *ᵥ v - (v ⬝ᵥ B *ᵥ s) ^ 2 / (s ⬝ᵥ B *ᵥ s) + (v ⬝ᵥ r) ^ 2 / (s ⬝ᵥ r) := by
  unfold upd
  rw [add_mulVec, sub_mulVec, smul_mulVec, smul_mulVec, dotProduct_add, dotProduct_sub,
    dotProduct_smul, dotProduct_smul, quad_vecMulVec, quad_vecMulVec, smul_eq_mul, smul_eq_mul,
    div_eq_inv_mul, div_eq_inv_mul]

theorem upd_symm {B : Matrix κ κ ℝ} (hB : B.IsSymm) (s r : κ → ℝ) : (upd B s r).IsSymm := by
  unfold upd
  refine ((hB.sub ?_).add ?_) <;> refine IsSymm.smul ?_ _ <;>
    exact IsSymm.ext fun i j => by simp [vecMulVec_apply, mul_comm]

theorem symm_dot {B : Matrix κ κ ℝ} (hB : B.IsSymm) (v w : κ → ℝ) :
    v ⬝ᵥ B *ᵥ w = w ⬝ᵥ B *ᵥ v := by
  rw [dotProduct_mulVec, ← mulVec_transpose, hB.eq, dotProduct_comm]

/-- The part of `v` that the first two terms see: `v` less its share along `s`. -/
theorem split_quad {B : Matrix κ κ ℝ} (hB : B.IsSymm) {s : κ → ℝ} (h : s ⬝ᵥ B *ᵥ s ≠ 0)
    (v : κ → ℝ) : ∃ (a : ℝ) (w : κ → ℝ), v = w + a • s ∧
      v ⬝ᵥ B *ᵥ v - (v ⬝ᵥ B *ᵥ s) ^ 2 / (s ⬝ᵥ B *ᵥ s) = w ⬝ᵥ B *ᵥ w := by
  refine ⟨(v ⬝ᵥ B *ᵥ s) / (s ⬝ᵥ B *ᵥ s), v - ((v ⬝ᵥ B *ᵥ s) / (s ⬝ᵥ B *ᵥ s)) • s, by simp, ?_⟩
  rw [mulVec_sub, mulVec_smul, sub_dotProduct, dotProduct_sub, dotProduct_sub, smul_dotProduct,
    smul_dotProduct, dotProduct_smul, dotProduct_smul, symm_dot hB s v]
  simp only [smul_eq_mul]
  field_simp
  ring

/-- **Positive definite stays positive definite.** -/
theorem upd_pos {B : Matrix κ κ ℝ} (hB : B.IsSymm) (hp : ∀ v, v ≠ 0 → 0 < v ⬝ᵥ B *ᵥ v)
    {s r : κ → ℝ} (hs : s ≠ 0) (hr : 0 < s ⬝ᵥ r) :
    ∀ v, v ≠ 0 → 0 < v ⬝ᵥ upd B s r *ᵥ v := by
  intro v hv
  obtain ⟨a, w, h1, h2⟩ := split_quad hB (hp s hs).ne' v
  rw [upd_quad, h2]
  by_cases hw : w = 0
  · subst hw
    have ha : a ≠ 0 := fun h => hv (by simp [h1, h])
    rw [h1, zero_add, smul_dotProduct, smul_eq_mul]
    have : 0 < (a * (s ⬝ᵥ r)) ^ 2 := by positivity
    simp only [zero_dotProduct, zero_add]
    positivity
  · exact add_pos_of_pos_of_nonneg (hp w hw) (div_nonneg (sq_nonneg _) hr.le)

/-- An update adds at most `C` to the upper bound. -/
theorem upd_upper {B : Matrix κ κ ℝ} {c C M : ℝ} (hc : 0 < c) {s r : κ → ℝ} (h : Good c C s r)
    (hs : 0 ≤ s ⬝ᵥ B *ᵥ s) (hM : ∀ v : κ → ℝ, v ⬝ᵥ B *ᵥ v ≤ M * (v ⬝ᵥ v)) (v : κ → ℝ) :
    v ⬝ᵥ upd B s r *ᵥ v ≤ (M + C) * (v ⬝ᵥ v) := by
  have hr := h.pos hc
  rw [upd_quad]
  have h1 : (v ⬝ᵥ r) ^ 2 / (s ⬝ᵥ r) ≤ C * (v ⬝ᵥ v) := by
    rw [div_le_iff₀ hr]
    calc (v ⬝ᵥ r) ^ 2 ≤ (v ⬝ᵥ v) * (r ⬝ᵥ r) := dot_sq_le v r
      _ ≤ (v ⬝ᵥ v) * (C * (s ⬝ᵥ r)) := mul_le_mul_of_nonneg_left h.cap (dot_self_nonneg v)
      _ = _ := by ring
  have h2 : 0 ≤ (v ⬝ᵥ B *ᵥ s) ^ 2 / (s ⬝ᵥ B *ᵥ s) := div_nonneg (sq_nonneg _) hs
  linarith [hM v]

/-- The lower bound after an update. -/
noncomputable def low (c C μ : ℝ) : ℝ := c * μ / (4 * (2 * C + μ))

theorem low_pos {c C μ : ℝ} (hc : 0 < c) (hC : 0 < C) (hμ : 0 < μ) : 0 < low c C μ := by
  unfold low; positivity

/-- **A positive lower bound stays one.** -/
theorem upd_lower {B : Matrix κ κ ℝ} (hB : B.IsSymm) {c C μ : ℝ} (hc : 0 < c) (hC : 0 < C)
    (hcC : c ≤ 2 * C) (hμ : 0 < μ) {s r : κ → ℝ} (h : Good c C s r)
    (hm : ∀ v : κ → ℝ, μ * (v ⬝ᵥ v) ≤ v ⬝ᵥ B *ᵥ v) (v : κ → ℝ) :
    low c C μ * (v ⬝ᵥ v) ≤ v ⬝ᵥ upd B s r *ᵥ v := by
  have hr := h.pos hc
  have hsB : 0 < s ⬝ᵥ B *ᵥ s := (mul_pos hμ (dot_self_pos h.step)).trans_le (hm s)
  obtain ⟨a, w, h1, h2⟩ := split_quad hB hsB.ne' v
  rw [upd_quad, h2]
  have hvr : v ⬝ᵥ r = w ⬝ᵥ r + a * (s ⬝ᵥ r) := by
    rw [h1, add_dotProduct, smul_dotProduct, smul_eq_mul]
  have hvv : v ⬝ᵥ v ≤ 2 * (w ⬝ᵥ w) + 2 * (a ^ 2 * (s ⬝ᵥ s)) := by
    have e : v ⬝ᵥ v = w ⬝ᵥ w + 2 * (a * (w ⬝ᵥ s)) + a ^ 2 * (s ⬝ᵥ s) := by
      rw [h1]
      simp only [add_dotProduct, dotProduct_add, smul_dotProduct, dotProduct_smul, smul_eq_mul]
      rw [dotProduct_comm s w]; ring
    have e' : 0 ≤ w ⬝ᵥ w - 2 * (a * (w ⬝ᵥ s)) + a ^ 2 * (s ⬝ᵥ s) := by
      have := dot_self_nonneg (w - a • s)
      simp only [sub_dotProduct, dotProduct_sub, smul_dotProduct, dotProduct_smul,
        smul_eq_mul] at this
      rw [dotProduct_comm s w] at this
      linarith
    linarith
  set q := s ⬝ᵥ r with hq
  set z := w ⬝ᵥ r with hz
  set t := w ⬝ᵥ w with ht
  have ht0 : 0 ≤ t := dot_self_nonneg w
  have hzz : z ^ 2 / q ≤ C * t := by
    rw [div_le_iff₀ hr]
    calc z ^ 2 ≤ t * (r ⬝ᵥ r) := dot_sq_le w r
      _ ≤ t * (C * q) := mul_le_mul_of_nonneg_left h.cap ht0
      _ = _ := by ring
  have hsum : a ^ 2 * q / 2 - C * t ≤ (z + a * q) ^ 2 / q := by
    have e : (z + a * q) ^ 2 / q = a ^ 2 * q / 2 - z ^ 2 / q + (2 * z + a * q) ^ 2 / (2 * q) := by
      field_simp; ring
    have : 0 ≤ (2 * z + a * q) ^ 2 / (2 * q) := by positivity
    linarith
  -- the share of the second term that is used
  set l := μ / (2 * C + μ) with hl
  have hl0 : 0 < l := by positivity
  have hl1 : l ≤ 1 := by rw [hl, div_le_one (by positivity)]; linarith
  have hlμ : l * (2 * C + μ) = μ := div_mul_cancel₀ _ (by positivity)
  have hlow : low c C μ = c * l / 4 := by rw [hl]; unfold low; field_simp
  have hge : l * (a ^ 2 * q / 2 - C * t) ≤ (z + a * q) ^ 2 / q := by
    have h0 : 0 ≤ (z + a * q) ^ 2 / q := by positivity
    calc l * (a ^ 2 * q / 2 - C * t) ≤ l * ((z + a * q) ^ 2 / q) :=
          mul_le_mul_of_nonneg_left hsum hl0.le
      _ ≤ 1 * ((z + a * q) ^ 2 / q) := mul_le_mul_of_nonneg_right hl1 h0
      _ = _ := one_mul _
  have hq2 : l * (a ^ 2 * (c * (s ⬝ᵥ s)) / 2) ≤ l * (a ^ 2 * q / 2) := by
    refine mul_le_mul_of_nonneg_left ?_ hl0.le
    have := mul_le_mul_of_nonneg_left h.floor (sq_nonneg a)
    linarith
  have hlt : l * (c / 2 * t) ≤ l * ((C + μ) * t) :=
    mul_le_mul_of_nonneg_left (mul_le_mul_of_nonneg_right (by linarith) ht0) hl0.le
  have hμt : μ * t = l * ((2 * C + μ) * t) := by rw [← mul_assoc, hlμ]
  rw [hvr, hlow]
  have hfin := mul_le_mul_of_nonneg_left hvv (show 0 ≤ c * l / 4 by positivity)
  have hw := hm w
  rw [← ht] at hw
  nlinarith [hfin, hge, hq2, hlt, hμt, hw]

/-! ### The window -/

/-- The window model: the pairs applied to `σ I`, the oldest first. -/
noncomputable def replay [DecidableEq κ] (σ : ℝ) : List ((κ → ℝ) × (κ → ℝ)) → Matrix κ κ ℝ
  | [] => σ • 1
  | p :: l => upd (replay σ l) p.1 p.2

theorem replay_symm [DecidableEq κ] (σ : ℝ) (l : List ((κ → ℝ) × (κ → ℝ))) :
    (replay σ l).IsSymm := by
  induction l with
  | nil => exact IsSymm.smul isSymm_one σ
  | cons p l ih => exact upd_symm ih _ _

theorem smul_one_quad [DecidableEq κ] (σ : ℝ) (v : κ → ℝ) :
    v ⬝ᵥ (σ • (1 : Matrix κ κ ℝ)) *ᵥ v = σ * (v ⬝ᵥ v) := by
  rw [smul_mulVec, one_mulVec, dotProduct_smul, smul_eq_mul]

theorem low_iterate_pos {c C μ : ℝ} (hc : 0 < c) (hC : 0 < C) (hμ : 0 < μ) (n : ℕ) :
    0 < (low c C)^[n] μ := by
  induction n with
  | zero => exact hμ
  | succ n ih => rw [Function.iterate_succ_apply']; exact low_pos hc hC ih

/-- **The window model is positive definite and bounded.** `σ` is any start scale of the replay and
the list holds the pairs of the window; both bounds depend on their number, on the limits and on
`σ`, which the code cuts to `[sigma_min, sigma_max]`. -/
theorem window_bounds [DecidableEq κ] {c C σ : ℝ} (hc : 0 < c) (hC : 0 < C) (hcC : c ≤ 2 * C)
    (hσ : 0 < σ) (l : List ((κ → ℝ) × (κ → ℝ))) (h : ∀ p ∈ l, Good c C p.1 p.2) :
    (replay σ l).IsSymm ∧ 0 < (low c C)^[l.length] σ ∧
      Between ((low c C)^[l.length] σ) (σ + l.length * C) (replay σ l) := by
  refine ⟨replay_symm σ l, low_iterate_pos hc hC hσ _, ?_⟩
  · induction l with
    | nil => intro v; simp [replay, smul_one_quad]
    | cons p l ih =>
      have hp := h p (by simp)
      have hl : ∀ p ∈ l, Good c C p.1 p.2 := fun q hq => h q (by simp [hq])
      have ih := ih hl
      have hsy := replay_symm σ l
      have hlow := low_iterate_pos hc hC hσ l.length
      intro v
      constructor
      · rw [List.length_cons, Function.iterate_succ_apply']
        exact upd_lower hsy hc hC hcC hlow hp (fun v => (ih v).1) v
      · have h0 : 0 ≤ p.1 ⬝ᵥ replay σ l *ᵥ p.1 :=
          (mul_nonneg hlow.le (dot_self_nonneg _)).trans (ih p.1).1
        have := upd_upper hc hp h0 (fun v => (ih v).2) v
        rw [List.length_cons, Nat.cast_succ]
        have e : σ + ((l.length : ℝ) + 1) * C = σ + l.length * C + C := by ring
        rw [e]; exact this

/-- With terms along orthonormal vectors the kept ones alone decide: a bound for `σ` and for every
kept `σ + θ i` is a bound for the matrix. -/
theorem truncated_bounds {E : Type*} [NormedAddCommGroup E] [InnerProductSpace ℝ E] {ι : Type*}
    {u : ι → E} (hu : Orthonormal ℝ u) (keep : Finset ι) {θ : ι → ℝ} {σ μ M : ℝ}
    (h1 : μ ≤ σ) (h2 : σ ≤ M) (h3 : ∀ i ∈ keep, μ ≤ σ + θ i ∧ σ + θ i ≤ M) (v : E) :
    μ * ‖v‖ ^ 2 ≤ σ * ‖v‖ ^ 2 + ∑ i ∈ keep, θ i * (inner ℝ (u i) v) ^ 2 ∧
      σ * ‖v‖ ^ 2 + ∑ i ∈ keep, θ i * (inner ℝ (u i) v) ^ 2 ≤ M * ‖v‖ ^ 2 := by
  have hb : ∑ i ∈ keep, (inner ℝ (u i) v) ^ 2 ≤ ‖v‖ ^ 2 := by
    have := hu.sum_inner_products_le (s := keep) v
    simpa only [Real.norm_eq_abs, sq_abs] using this
  have hl : (μ - σ) * ∑ i ∈ keep, (inner ℝ (u i) v) ^ 2 ≤
      ∑ i ∈ keep, θ i * (inner ℝ (u i) v) ^ 2 := by
    rw [mul_sum]
    exact sum_le_sum fun i hi =>
      mul_le_mul_of_nonneg_right (by linarith [(h3 i hi).1]) (sq_nonneg _)
  have hr : ∑ i ∈ keep, θ i * (inner ℝ (u i) v) ^ 2 ≤
      (M - σ) * ∑ i ∈ keep, (inner ℝ (u i) v) ^ 2 := by
    rw [mul_sum]
    exact sum_le_sum fun i hi =>
      mul_le_mul_of_nonneg_right (by linarith [(h3 i hi).2]) (sq_nonneg _)
  constructor
  · nlinarith [mul_le_mul_of_nonneg_left hb (sub_nonneg.2 h1)]
  · nlinarith [mul_le_mul_of_nonneg_left hb (sub_nonneg.2 h2)]

/-! ### All pairs since a reset -/

/-- What an update of the full-memory model does before the formula: nothing, a factor at most 1
(self-scaling), or for the first pair a new multiple of the identity. -/
inductive Prepared [DecidableEq κ] (σmax : ℝ) (first : Prop) (B : Matrix κ κ ℝ) :
    Matrix κ κ ℝ → Prop
  | same : Prepared σmax first B B
  | scaled {τ : ℝ} (h0 : 0 < τ) (h1 : τ ≤ 1) : Prepared σmax first B (τ • B)
  | rebased {σ : ℝ} (hf : first) (h0 : 0 < σ) (h1 : σ ≤ σmax) : Prepared σmax first B (σ • 1)

/-- The model after `k` updates since a reset that left the matrix `B₀`. -/
inductive Dense [DecidableEq κ] (c C σmax : ℝ) (B₀ : Matrix κ κ ℝ) : ℕ → Matrix κ κ ℝ → Prop
  | start : Dense c C σmax B₀ 0 B₀
  | step {k : ℕ} {B B' : Matrix κ κ ℝ} {s r : κ → ℝ} (h : Dense c C σmax B₀ k B)
      (hp : Prepared σmax (k = 0) B B') (hg : Good c C s r) :
      Dense c C σmax B₀ (k + 1) (upd B' s r)

omit [Fintype κ] in
theorem prepared_symm [DecidableEq κ] {σmax : ℝ} {f : Prop} {B B' : Matrix κ κ ℝ}
    (h : Prepared σmax f B B') (hB : B.IsSymm) : B'.IsSymm := by
  cases h with
  | same => exact hB
  | scaled _ _ => exact hB.smul _
  | rebased _ _ _ => exact isSymm_one.smul _

theorem prepared_pos [DecidableEq κ] {σmax : ℝ} {f : Prop} {B B' : Matrix κ κ ℝ}
    (h : Prepared σmax f B B') (hB : ∀ v, v ≠ 0 → 0 < v ⬝ᵥ B *ᵥ v) :
    ∀ v, v ≠ 0 → 0 < v ⬝ᵥ B' *ᵥ v := by
  intro v hv
  cases h with
  | same => exact hB v hv
  | scaled h0 _ =>
    rw [smul_mulVec, dotProduct_smul, smul_eq_mul]; exact mul_pos h0 (hB v hv)
  | rebased _ h0 _ => rw [smul_one_quad]; exact mul_pos h0 (dot_self_pos hv)

/-- **The full-memory model is positive definite**, however many pairs it has taken. -/
theorem dense_pos [DecidableEq κ] {c C σmax : ℝ} (hc : 0 < c) {B₀ : Matrix κ κ ℝ}
    (hs : B₀.IsSymm) (h0 : ∀ v, v ≠ 0 → 0 < v ⬝ᵥ B₀ *ᵥ v) {k : ℕ} {B : Matrix κ κ ℝ}
    (h : Dense c C σmax B₀ k B) : B.IsSymm ∧ ∀ v, v ≠ 0 → 0 < v ⬝ᵥ B *ᵥ v := by
  induction h with
  | start => exact ⟨hs, h0⟩
  | step _ hp hg ih =>
    exact ⟨upd_symm (prepared_symm hp ih.1) _ _,
      upd_pos (prepared_symm hp ih.1) (prepared_pos hp ih.2) hg.step (hg.pos hc)⟩

/-- Its largest eigenvalue grows by at most `C` with each update. -/
theorem dense_upper [DecidableEq κ] {c C σmax : ℝ} (hc : 0 < c) (hC : 0 ≤ C) (hσ : 0 ≤ σmax)
    {B₀ : Matrix κ κ ℝ} (hs : B₀.IsSymm) (h0 : ∀ v, v ≠ 0 → 0 < v ⬝ᵥ B₀ *ᵥ v)
    (hM : ∀ v : κ → ℝ, v ⬝ᵥ B₀ *ᵥ v ≤ σmax * (v ⬝ᵥ v)) {k : ℕ} {B : Matrix κ κ ℝ}
    (h : Dense c C σmax B₀ k B) (v : κ → ℝ) : v ⬝ᵥ B *ᵥ v ≤ (σmax + k * C) * (v ⬝ᵥ v) := by
  induction h generalizing v with
  | start => simpa using hM v
  | @step k B B' s r hd hp hg ih =>
    have hpos := prepared_pos hp (dense_pos hc hs h0 hd).2
    have hkC : 0 ≤ (k : ℝ) * C := mul_nonneg (Nat.cast_nonneg k) hC
    have hB' : ∀ v : κ → ℝ, v ⬝ᵥ B' *ᵥ v ≤ (σmax + k * C) * (v ⬝ᵥ v) := by
      intro v
      cases hp with
      | same => exact ih v
      | scaled t0 t1 =>
        rw [smul_mulVec, dotProduct_smul, smul_eq_mul]
        calc _ ≤ _ * ((σmax + k * C) * (v ⬝ᵥ v)) := mul_le_mul_of_nonneg_left (ih v) t0.le
          _ ≤ 1 * ((σmax + k * C) * (v ⬝ᵥ v)) :=
            mul_le_mul_of_nonneg_right t1 (mul_nonneg (by linarith) (dot_self_nonneg v))
          _ = _ := one_mul _
      | rebased _ _ t1 =>
        rw [smul_one_quad]
        exact mul_le_mul_of_nonneg_right (by linarith) (dot_self_nonneg v)
    have := upd_upper hc hg (hpos s hg.step).le hB' v
    push_cast
    have e : σmax + ((k : ℝ) + 1) * C = σmax + k * C + C := by ring
    rw [e]; exact this

/-- The diagonal that a reset keeps, each entry cut to the limits. -/
theorem kept_diagonal_bounds [DecidableEq κ] {σmin σmax : ℝ} (h : σmin ≤ σmax) (d : κ → ℝ) :
    Between σmin σmax (diagonal fun j => min (max (d j) σmin) σmax) := by
  intro v
  have e : v ⬝ᵥ diagonal (fun j => min (max (d j) σmin) σmax) *ᵥ v =
      ∑ j, min (max (d j) σmin) σmax * (v j * v j) := by
    simp only [dotProduct, mulVec_diagonal]
    exact sum_congr rfl fun j _ => by ring
  rw [e, dotProduct, mul_sum, mul_sum]
  exact ⟨sum_le_sum fun j _ => mul_le_mul_of_nonneg_right
      (le_min (le_max_right _ _) h) (mul_self_nonneg _),
    sum_le_sum fun j _ => mul_le_mul_of_nonneg_right (min_le_right _ _) (mul_self_nonneg _)⟩

/-! ### The full-memory model is not bounded -/

/-- The matrices of the example: `[[N, a], [a, 1]]` with `a = 3/5` or `-3/5`. -/
noncomputable def mat (N a : ℝ) : Matrix (Fin 2) (Fin 2) ℝ := !![N, a; a, 1]

/-- The pair that takes `mat N a` to `mat N' (-a)`. -/
noncomputable def stepS (N a : ℝ) : Fin 2 → ℝ := ![-a / N, 1]
noncomputable def stepR (N a : ℝ) : Fin 2 → ℝ :=
  ![-2 * a * (1 + a ^ 2 / N) / (1 - a ^ 2 / N), 1 + a ^ 2 / N]

/-- The next upper left entry. -/
noncomputable def next (N : ℝ) : ℝ := N + 36 / 25 / (1 - 9 / 25 / N)

theorem next_ge {N : ℝ} (h : 1 ≤ N) : N + 36 / 25 ≤ next N := by
  have h1 : 9 / 25 / N ≤ 9 / 25 := div_le_self (by norm_num) h
  have h2 : 0 < 9 / 25 / N := by positivity
  unfold next
  have : 36 / 25 ≤ 36 / 25 / (1 - 9 / 25 / N) := by
    rw [le_div_iff₀ (by linarith)]; nlinarith
  linarith

/-- One step of the example: the numbers of the tests, and the matrix after it. -/
theorem example_step {N a : ℝ} (hN : 1 ≤ N) (ha : a ^ 2 = 9 / 25) :
    stepS N a ⬝ᵥ mat N a *ᵥ stepS N a = 1 - 9 / 25 / N ∧
      stepS N a ⬝ᵥ stepR N a = (1 + 9 / 25 / N) ^ 2 / (1 - 9 / 25 / N) ∧
      stepR N a ⬝ᵥ stepR N a = (36 / 25 / (1 - 9 / 25 / N) + (1 - 9 / 25 / N)) *
        ((1 + 9 / 25 / N) ^ 2 / (1 - 9 / 25 / N)) ∧
      upd (mat N a) (stepS N a) (stepR N a) = mat (next N) (-a) := by
  have h0 : 0 < N := by linarith
  have h1 : 9 / 25 / N ≤ 9 / 25 := div_le_self (by norm_num) hN
  have h2 : 0 < 9 / 25 / N := by positivity
  have hb : 0 < 1 - 9 / 25 / N := by linarith
  have hb' : 1 - 9 / 25 / N ≠ 0 := hb.ne'
  have e1 : stepS N a ⬝ᵥ mat N a *ᵥ stepS N a = 1 - 9 / 25 / N := by
    simp only [stepS, mat, dotProduct, mulVec, Fin.sum_univ_two, of_apply, cons_val', cons_val_zero,
      cons_val_one, cons_val_fin_one, empty_val']
    field_simp
    linear_combination (-25 : ℝ) * ha
  have e2 : stepS N a ⬝ᵥ stepR N a = (1 + 9 / 25 / N) ^ 2 / (1 - 9 / 25 / N) := by
    simp only [stepS, stepR, dotProduct, Fin.sum_univ_two, cons_val_zero, cons_val_one,
      cons_val_fin_one, ha]
    have key : ∀ ρ : ℝ, 1 - ρ ≠ 0 → -a / N * (-2 * a * (1 + ρ) / (1 - ρ)) * (1 - ρ) =
        2 * (a ^ 2 / N) * (1 + ρ) := fun ρ hρ => by
      rw [mul_assoc, div_mul_cancel₀ _ hρ]; ring
    rw [eq_div_iff hb', add_mul, key _ hb', ha]
    ring
  have e3 : stepR N a ⬝ᵥ stepR N a = (36 / 25 / (1 - 9 / 25 / N) + (1 - 9 / 25 / N)) *
      ((1 + 9 / 25 / N) ^ 2 / (1 - 9 / 25 / N)) := by
    simp only [stepR, dotProduct, Fin.sum_univ_two, cons_val_zero, cons_val_one, cons_val_fin_one,
      ha]
    generalize 9 / 25 / N = ρ at hb' ⊢
    have : -2 * a * (1 + ρ) / (1 - ρ) * (-2 * a * (1 + ρ) / (1 - ρ)) =
        4 * a ^ 2 * (1 + ρ) ^ 2 / (1 - ρ) ^ 2 := by field_simp; ring
    rw [this, ha]
    field_simp
    ring
  refine ⟨e1, e2, e3, ?_⟩
  have hBs : mat N a *ᵥ stepS N a = ![0, 1 - 9 / 25 / N] := by
    ext i
    fin_cases i
    · simp [mat, stepS, mulVec, dotProduct, Fin.sum_univ_two]
      field_simp
      ring
    · simp [mat, stepS, mulVec, dotProduct, Fin.sum_univ_two]
      field_simp
      linear_combination (-25 : ℝ) * ha
  have hp : (1 + 9 / 25 / N) ≠ 0 := by positivity
  have entry : ∀ i j, upd (mat N a) (stepS N a) (stepR N a) i j = mat N a i j -
      (1 - 9 / 25 / N)⁻¹ * ((![0, 1 - 9 / 25 / N] : Fin 2 → ℝ) i *
        (![0, 1 - 9 / 25 / N] : Fin 2 → ℝ) j) +
      ((1 + 9 / 25 / N) ^ 2 / (1 - 9 / 25 / N))⁻¹ * (stepR N a i * stepR N a j) := fun i j => by
    unfold upd
    rw [e1, e2, hBs]
    rfl
  have hr0 : stepR N a 0 = -2 * a * (1 + 9 / 25 / N) / (1 - 9 / 25 / N) := by
    simp only [stepR, cons_val_zero, ha]
  have hr1 : stepR N a 1 = 1 + 9 / 25 / N := by
    simp only [stepR, cons_val_one, cons_val_fin_one, ha]
  -- the products of the pair, with `ρ = 9 / 25 / N`
  have s00 : ∀ ρ : ℝ, 1 - ρ ≠ 0 → 1 + ρ ≠ 0 → ((1 + ρ) ^ 2 / (1 - ρ))⁻¹ *
      (-2 * a * (1 + ρ) / (1 - ρ) * (-2 * a * (1 + ρ) / (1 - ρ))) = 4 * a ^ 2 / (1 - ρ) :=
    fun ρ h h' => by field_simp; ring
  have s01 : ∀ ρ : ℝ, 1 - ρ ≠ 0 → 1 + ρ ≠ 0 → ((1 + ρ) ^ 2 / (1 - ρ))⁻¹ *
      (-2 * a * (1 + ρ) / (1 - ρ) * (1 + ρ)) = -2 * a := fun ρ h h' => by field_simp
  have s11 : ∀ ρ : ℝ, 1 - ρ ≠ 0 → 1 + ρ ≠ 0 → ((1 + ρ) ^ 2 / (1 - ρ))⁻¹ *
      ((1 + ρ) * (1 + ρ)) = 1 - ρ := fun ρ h h' => by field_simp
  have t11 : ∀ ρ : ℝ, 1 - ρ ≠ 0 → (1 - ρ)⁻¹ * ((1 - ρ) * (1 - ρ)) = 1 - ρ :=
    fun ρ h => by field_simp
  refine Matrix.ext fun i j => ?_
  rw [entry]
  revert i j
  simp only [Fin.forall_fin_two, hr0, hr1]
  refine ⟨⟨?_, ?_⟩, ?_, ?_⟩
  · rw [s00 _ hb' hp]
    simp only [mat, next, of_apply, cons_val', cons_val_zero, cons_val_fin_one, mul_zero, sub_zero,
      ha]
    ring
  · rw [s01 _ hb' hp]
    simp only [mat, of_apply, cons_val', cons_val_zero, cons_val_one, cons_val_fin_one, zero_mul,
      mul_zero, sub_zero]
    ring
  · rw [mul_comm (1 + 9 / 25 / N), s01 _ hb' hp]
    simp only [mat, of_apply, cons_val', cons_val_zero, cons_val_one, cons_val_fin_one, mul_zero,
      sub_zero]
    ring
  · rw [s11 _ hb' hp]
    simp only [mat, of_apply, cons_val', cons_val_one, cons_val_fin_one]
    rw [t11 _ hb']
    ring

/-- The entries of the run. -/
noncomputable def entry : ℕ → ℝ
  | 0 => 1
  | k + 1 => next (entry k)

theorem entry_ge (k : ℕ) : 1 + 36 / 25 * (k : ℝ) ≤ entry k := by
  induction k with
  | zero => simp [entry]
  | succ k ih =>
    have h1 : 1 ≤ entry k := le_trans (by linarith [(Nat.cast_nonneg k : (0 : ℝ) ≤ k)]) ih
    have := next_ge h1
    simp only [entry]
    push_cast
    linarith

/-- RULE-LEVEL. **The full-memory model is not bounded.** `B 0` is what the first pair
`s = (3, -1)`, `y = (12/5, 4/5)` makes of any start value: it sets the scale `|y|² / s'y = 1` and is
applied to the identity. Each later pair has at least the curvature of the matrix, so it is neither
damped nor does it scale the matrix down; it passes both curvature tests with the limits `1/2` and
`13/4`, far inside those of the code; and the upper left entry grows by at least `36/25`. -/
theorem dense_grows : ∃ (B : ℕ → Matrix (Fin 2) (Fin 2) ℝ) (s y : ℕ → Fin 2 → ℝ),
    (![3, -1] ⬝ᵥ ![12 / 5, 4 / 5] : ℝ) = 32 / 5 ∧
      (![12 / 5, 4 / 5] ⬝ᵥ ![12 / 5, 4 / 5] : ℝ) = 32 / 5 ∧
      B 0 = upd 1 ![3, -1] ![12 / 5, 4 / 5] ∧
      (∀ k, B (k + 1) = upd (B k) (s k) (y k) ∧ Good (1 / 2) (13 / 4) (s k) (y k) ∧
        0 < s k ⬝ᵥ B k *ᵥ s k ∧ s k ⬝ᵥ B k *ᵥ s k ≤ s k ⬝ᵥ y k ∧ damped (B k) (s k) (y k) = y k) ∧
      ∀ k : ℕ, 1 + 36 / 25 * (k : ℝ) ≤ B k 0 0 := by
  let a : ℕ → ℝ := fun k => (-1) ^ k * (3 / 5)
  have ha : ∀ k, a k ^ 2 = 9 / 25 := fun k => by
    simp only [a, mul_pow, ← pow_mul, mul_comm k 2]; rw [pow_mul]; norm_num
  have hN : ∀ k, 1 ≤ entry k := fun k =>
    le_trans (by linarith [(Nat.cast_nonneg k : (0 : ℝ) ≤ k)]) (entry_ge k)
  refine ⟨fun k => mat (entry k) (a k), fun k => stepS (entry k) (a k),
    fun k => stepR (entry k) (a k), ?_, ?_, ?_, fun k => ?_, fun k => ?_⟩
  · simp [dotProduct, Fin.sum_univ_two]; norm_num
  · simp [dotProduct, Fin.sum_univ_two]; norm_num
  · unfold upd
    ext i j
    fin_cases i <;> fin_cases j <;>
      simp [mat, entry, a, dotProduct, Fin.sum_univ_two] <;> norm_num
  · obtain ⟨e1, e2, e3, e4⟩ := example_step (hN k) (ha k)
    have h1 : 9 / 25 / entry k ≤ 9 / 25 := div_le_self (by norm_num) (hN k)
    have h2 : 0 < 9 / 25 / entry k := by have := hN k; positivity
    have hb : 0 < 1 - 9 / 25 / entry k := by linarith
    have hq : 1 ≤ (1 + 9 / 25 / entry k) ^ 2 / (1 - 9 / 25 / entry k) := by
      rw [le_div_iff₀ hb]; nlinarith
    have hle : stepS (entry k) (a k) ⬝ᵥ mat (entry k) (a k) *ᵥ stepS (entry k) (a k) ≤
        stepS (entry k) (a k) ⬝ᵥ stepR (entry k) (a k) := by rw [e1, e2]; linarith
    have hss : stepS (entry k) (a k) ⬝ᵥ stepS (entry k) (a k) ≤ 2 := by
      have e : stepS (entry k) (a k) ⬝ᵥ stepS (entry k) (a k) = a k ^ 2 / entry k ^ 2 + 1 := by
        simp [stepS, dotProduct, Fin.sum_univ_two]; ring
      rw [e, ha]
      have : 9 / 25 / entry k ^ 2 ≤ 9 / 25 := div_le_self (by norm_num) (one_le_pow₀ (hN k))
      linarith
    refine ⟨?_, ⟨?_, ?_, ?_⟩, by rw [e1]; exact hb, hle, ?_⟩
    · have h : a (k + 1) = -a k := by simp only [a, pow_succ]; ring
      simp only [e4, h, entry]
    · intro h; have := congrFun h 1; simp [stepS] at this
    · rw [e2]; linarith
    · rw [e3, e2]
      refine mul_le_mul_of_nonneg_right ?_ (by linarith)
      have : 36 / 25 / (1 - 9 / 25 / entry k) ≤ 9 / 4 := by
        rw [div_le_iff₀ hb]; linarith
      linarith
    · have : powell (stepS (entry k) (a k) ⬝ᵥ mat (entry k) (a k) *ᵥ stepS (entry k) (a k))
          (stepS (entry k) (a k) ⬝ᵥ stepR (entry k) (a k)) = 1 := by
        unfold powell
        refine ite_eq_right (not_lt.2 ?_)
        rw [e1] at hle ⊢
        linarith
      unfold damped
      rw [this, sub_self, one_smul, zero_smul, add_zero]
  · simpa [mat] using entry_ge k

end GlobalizationProofs.SqpQuasiNewton

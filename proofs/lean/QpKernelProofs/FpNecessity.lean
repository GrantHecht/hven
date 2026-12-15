import QpKernelProofs.FpKernels

/-!
# Necessity witnesses for the underflow terms, and a wrong-sign composition in R-FP

Each lemma takes a model `M` plus the ONE rounding fact that real binary64 round-to-nearest
satisfies for the case (e.g. `fl(η/4) = 0`: `η/4 = 2⁻¹⁰⁷⁶` is below half the smallest subnormal),
and shows that dropping the code's `N·η` term breaks the bound. Code: `origin/qp-kernel` @
`a4a67e874`.
-/

namespace QpKernelProofs

namespace FPModel

variable (M : FPModel)

theorem flSumFrom_zeros (L : List ℝ) (h : ∀ q ∈ L, q = 0) : M.flSumFrom 0 L = 0 := by
  induction L with
  | nil => rfl
  | cons q qs ih =>
    rw [flSumFrom_cons, h q (List.mem_cons_self ..), add_zero, M.fl_zero]
    exact ih fun x hx => h x (List.mem_cons_of_mem _ hx)

/-- **The `N·η` term of `e_dot` is NECESSARY** (`FO.cpp:129-131`). With 64 products each equal to
`η/4` (rounded to 0 in binary64), the computed dot product is 0 while the exact one is `16η`; the
η-free bound `Γ(64)·Σ|a_k b_k|` is far below the error. -/
theorem eDot_needs_eta (h0 : M.fl (M.η / 4) = 0) :
    let a : Fin 64 → ℝ := fun _ => √M.η / 2
    M.gammaUp 64 * ∑ k, |a k * a k| <
      |M.flSumFrom 0 (List.ofFn fun k => M.fl (a k * a k)) - ∑ k, a k * a k| := by
  intro a
  have hη := M.η_pos
  have hsq : √M.η / 2 * (√M.η / 2) = M.η / 4 := by
    rw [div_mul_div_comm, Real.mul_self_sqrt hη.le]; ring
  have hz : M.flSumFrom 0 (List.ofFn fun k => M.fl (a k * a k)) = 0 :=
    M.flSumFrom_zeros _ (fun q hq => by
      obtain ⟨k, rfl⟩ := List.mem_ofFn.mp hq; simp only [a, hsq, h0])
  have hsum : ∑ k : Fin 64, a k * a k = 16 * M.η := by simp [a, hsq]; ring
  have habs : ∑ k : Fin 64, |a k * a k| = 16 * M.η := by
    simp only [a, hsq, abs_of_pos (by linarith : (0 : ℝ) < M.η / 4)]; simp; ring
  rw [hz, hsum, habs, zero_sub, abs_neg, abs_of_pos (by linarith)]
  have hg := (M.gammaUp_bounds (k := 64) (by norm_num)).2
  have : M.gammaUp 64 * (16 * M.η) ≤ (1 / 2) ^ 20 * (16 * M.η) :=
    mul_le_mul_of_nonneg_right hg (by linarith)
  have : (1 / 2 : ℝ) ^ 20 * (16 * M.η) < 16 * M.η := by
    have : (1 / 2 : ℝ) ^ 20 < 1 := by norm_num
    nlinarith
  linarith

/-- **The `N·η` term of `nrm2_hi` is NECESSARY** (`FO.cpp:133-141`). Sixty-four entries
`x = √η/2` have squares `η/4`, rounded to 0; then the η-free formula
`sqrt_up(div_up(add_up(ŝ, 0), sub_dn(1, Γ(64))))` stays below `‖x‖₂ = 4√η`. -/
theorem nrm2Hi_needs_eta (h0 : M.fl (M.η / 4) = 0) :
    let x : List ℝ := List.replicate 64 (√M.η / 2)
    M.sqrtUp (M.divUp (M.addUp (M.sumSquares x) 0) (M.subDn 1 (M.gammaUp 64))) <
      √((x.map fun v => v * v).sum) := by
  intro x
  have hη := M.η_pos
  have hu := M.u_pos
  have hu16 : M.u ≤ 1 / 16 := (M.u_le_pow (j := 4) (by norm_num)).trans (by norm_num)
  have hsq : √M.η / 2 * (√M.η / 2) = M.η / 4 := by
    rw [div_mul_div_comm, Real.mul_self_sqrt hη.le]; ring
  have hs0 : M.sumSquares x = 0 :=
    M.flSumFrom_zeros _ (fun q hq => by
      simp only [x, List.map_replicate, List.mem_replicate] at hq; rw [hq.2, hsq, h0])
  have hS : (x.map fun v => v * v).sum = 16 * M.η := by
    simp only [x, List.map_replicate, List.sum_replicate, hsq]; norm_num; ring
  rw [hs0, hS]
  -- add_up(0, 0) = succ(0) = η
  have ha : M.addUp 0 0 = M.η := by simp [addUp, M.fl_zero, M.succ_zero]
  rw [ha]
  -- the denominator is ≥ 1/4
  obtain ⟨hD0, _⟩ := M.denom_hi (N := 64) (by norm_num)
  set d := M.subDn 1 (M.gammaUp 64)
  have hd : 1 / 4 ≤ d := by
    obtain ⟨_, hg20⟩ := M.gammaUp_bounds (k := 64) (by norm_num)
    have hx : 15 / 16 ≤ 1 - M.gammaUp 64 := by
      have : (1 / 2 : ℝ) ^ 20 ≤ 1 / 16 := by norm_num
      linarith
    have hfl := M.fl_err (1 - M.gammaUp 64)
    rw [abs_of_nonneg (show (0 : ℝ) ≤ 1 - M.gammaUp 64 by linarith)] at hfl
    have hflx : 1 / 2 ≤ M.fl (1 - M.gammaUp 64) := by
      have h1 := (abs_le.mp hfl).1
      have h2 : M.u * (1 - M.gammaUp 64) ≤ 1 / 16 * (1 - M.gammaUp 64) :=
        mul_le_mul_of_nonneg_right hu16 (by linarith)
      have hη16 : M.η ≤ 1 / 16 := M.η_le_u.trans hu16
      nlinarith
    have hp := M.pred_ge _ (M.fl_rep _) (by linarith : 0 ≤ M.fl (1 - M.gammaUp 64))
    have hη16 : M.η ≤ 1 / 16 := M.η_le_u.trans hu16
    have : M.fl (1 - M.gammaUp 64) * (1 - 2 * M.u) ≥ M.fl (1 - M.gammaUp 64) * (7 / 8) :=
      mul_le_mul_of_nonneg_left (by linarith) (by linarith)
    simp only [d, subDn]; nlinarith
  -- div_up(η, d) ≤ 7η
  have hq : M.η / d ≤ 4 * M.η := by
    rw [div_le_iff₀ (by linarith)]; nlinarith
  have hq0 : 0 ≤ M.η / d := div_nonneg hη.le (by linarith)
  have hflq : M.fl (M.η / d) ≤ 5 * M.η := by
    have := (abs_le.mp (M.fl_err (M.η / d))).2
    rw [abs_of_nonneg hq0] at this
    nlinarith
  have hflq0 : 0 ≤ M.fl (M.η / d) := M.fl_nonneg_of_nonneg _ hq0
  have hdiv : M.divUp M.η d ≤ 7 * M.η := by
    have := M.succ_le _ (M.fl_rep _) hflq0
    simp only [divUp]; nlinarith
  have hdiv0 : 0 ≤ M.divUp M.η d := (M.divUp_ge M.η d).trans' hq0
  -- sqrt_up(≤ 7η) < 4√η
  set y := M.divUp M.η d
  have hsy : √y ≤ √(7 * M.η) := Real.sqrt_le_sqrt hdiv
  have hs7 : √(7 * M.η) = √7 * √M.η := Real.sqrt_mul (by norm_num) _
  have hsη : 0 < √M.η := Real.sqrt_pos.mpr hη
  have h7 : √(7 : ℝ) < 2.7 := by
    rw [Real.sqrt_lt' (by norm_num)]; norm_num
  have hflsy : M.fl (√y) ≤ √y * (1 + M.u) + M.η / 2 := by
    have := (abs_le.mp (M.fl_err (√y))).2
    rw [abs_of_nonneg (Real.sqrt_nonneg y)] at this; linarith
  have hflsy0 : 0 ≤ M.fl (√y) := M.fl_nonneg_of_nonneg _ (Real.sqrt_nonneg y)
  have hsucc := M.succ_le _ (M.fl_rep (√y)) hflsy0
  -- η ≤ √η · √η and √η ≤ 1/16: so η terms are tiny relative to √η
  have hηs : M.η = √M.η * √M.η := (Real.mul_self_sqrt hη.le).symm
  have hsη1 : √M.η ≤ 1 / 4 := by
    rw [Real.sqrt_le_left (by norm_num)]; have := M.η_le_u.trans hu16; nlinarith
  have hS4 : √(16 * M.η) = 4 * √M.η := by
    rw [Real.sqrt_mul (by norm_num), show (16 : ℝ) = 4 ^ 2 by norm_num, Real.sqrt_sq (by norm_num)]
  rw [hS4]
  simp only [sqrtUp]
  have hb1 : √y ≤ 2.7 * √M.η := by rw [hs7] at hsy; nlinarith
  have hb2 : M.fl (√y) ≤ 2.7 * √M.η * (1 + M.u) + M.η / 2 := by nlinarith
  nlinarith [mul_pos hsη hsη]

/-- **A wrong-sign composition in R-FP** (`RC.cpp:310-312`): `c_hi` uses `div_up(g_hi,
mul_dn(sigma_lo, sigma_lo))`. If `σ_lo²` underflows (`fl(σ·σ) = 0`, i.e. `σ_lo < 2⁻⁵³⁷·⁵`), then
`mul_dn(σ, σ) = pred(0) = −η < 0` and, for any `g_hi ≥ η`, the term meant as an UPPER bound of
`g_hi/σ_lo² > 0` is NEGATIVE. -/
theorem chi_term_wrong_sign {σ G : ℝ} (hσ : M.fl (σ * σ) = 0) (hG : M.η ≤ G) :
    M.mulDn σ σ = -M.η ∧ M.divUp G (M.mulDn σ σ) < 0 := by
  have hη := M.η_pos
  have hmd : M.mulDn σ σ = -M.η := by
    simp only [mulDn, hσ, M.pred_eq, neg_zero, M.succ_zero]
  refine ⟨hmd, ?_⟩
  rw [hmd]
  have hdiv : G / -M.η = -(G / M.η) := by rw [div_neg]
  have h1 : 1 ≤ G / M.η := by rw [le_div_iff₀ hη]; linarith
  have hfl1 : 1 ≤ M.fl (G / M.η) := by
    have := M.fl_mono h1; rwa [M.fl_exact 1 M.rep_one] at this
  have hp := M.pred_ge _ (M.fl_rep (G / M.η)) (by linarith)
  have hu16 : M.u ≤ 1 / 16 := (M.u_le_pow (j := 4) (by norm_num)).trans (by norm_num)
  have hη16 : M.η ≤ 1 / 16 := M.η_le_u.trans hu16
  have hpos : 0 < M.pred (M.fl (G / M.η)) := by nlinarith
  simp only [divUp, hdiv, M.fl_neg]
  have : M.succ (-M.fl (G / M.η)) = -M.pred (M.fl (G / M.η)) := by
    rw [M.pred_eq (M.fl (G / M.η)), neg_neg]
  rw [this]
  linarith

end FPModel

end QpKernelProofs

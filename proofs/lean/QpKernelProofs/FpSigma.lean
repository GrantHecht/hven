import QpKernelProofs.FpKernels

/-!
# 9c. S-FP as implemented: `certify_sigma_min` returns a true lower bound on `σ_min(A)`

Code: formalized against `origin/qp-kernel` @ `a4a67e874`, `src/qp/kernel/rank_certificate.cpp`
(cited `RC.cpp:L`; every `RC.cpp` line in this file is at `a4a67e874`), `sigma_body`
(`RC.cpp:181-253`) and `column_norms` (`RC.cpp:152-175`). Every computed quantity below transcribes
the code's formula.

**Transfer to `61aad73a5`** (there `sigma_body` is `RC.cpp:191-269` and `column_norms_body`
`RC.cpp:162-185`). `git diff a4a67e874 61aad73a5` leaves `column_norms` unchanged and changes
`sigma_body` only in comments and in its refusal: `!(isfinite(eta_hi) && eta_hi < 1 &&
isfinite(xi_hi))` (`RC.cpp:245` at `a4a67e874`) becomes `!positive_finite_all({e_b, e_g, beta_f,
g_f, eta_hi, xi_hi}) || !(eta_hi < 1)` (`RC.cpp:258` at `61aad73a5`). The new acceptance condition
implies the old one, and every computed value, the `sigma_lo` formula and its final
`isfinite && > 0` guard (`RC.cpp:264-266` at `61aad73a5`) are unchanged. So every certificate defined
at `61aad73a5` is defined at `a4a67e874` with the same value, and `certify_sigma_min_sound` holds of
the code at `61aad73a5` as well.

Preconditions (as in `FpModel`): `FpEnvGuard` is active (`RC.cpp:418`: round-to-nearest, FTZ/DAZ
clear), no overflow, every entry of `A` and `X̂` is a finite double (`finite_view`, `RC.cpp:187`),
and the term counts passed to `Γ` are `≤ 2²⁶` — otherwise `gamma_up` returns NaN (`FO.cpp:116-118`)
and the certificate is undefined (`RC.cpp:245`), so this hypothesis is implied by "defined" in the
code. `α_F ≥ ‖A‖_F` is `column_norms`' contract (proved in `columnNorms_sound`).

Scope: the theorems here take no no-overflow argument. They apply to the code only for executions
in which no floating-point operation overflows, under the modelling premise stated in `FpModel`
(that a finite binary64 result equals the unbounded-exponent one); `fl64_eq_of_finite` holds by
unfolding and does not discharge that premise.
-/

namespace QpKernelProofs

open Matrix

set_option linter.unusedSectionVars false

namespace FPModel

variable (M : FPModel)

/-! ### Matrix and vector facts -/

theorem vn_le_of_abs_le {ι : Type*} [Fintype ι] {a b : ι → ℝ} (h : ∀ i, |a i| ≤ b i) :
    vn a ≤ vn b := by
  apply Real.sqrt_le_sqrt
  simp only [dotProduct]
  refine Finset.sum_le_sum fun i _ => ?_
  have := h i
  have h0 : 0 ≤ b i := (abs_nonneg _).trans this
  nlinarith [abs_nonneg (a i), sq_abs (a i), abs_mul_abs_self (a i)]

theorem vn_const {ι : Type*} [Fintype ι] (c : ℝ) (hc : 0 ≤ c) :
    vn (fun _ : ι => c) = c * √(Fintype.card ι) := by
  rw [vn, show ((fun _ : ι => c) ⬝ᵥ fun _ => c) = c ^ 2 * Fintype.card ι by
    simp [dotProduct, Finset.sum_const, sq]; ring]
  rw [Real.sqrt_mul (sq_nonneg c), Real.sqrt_sq hc]

/-- `frob M` is the Euclidean norm of the flattened matrix. -/
theorem frob_eq_vn {n m : Type*} [Fintype n] [Fintype m] (D : Matrix n m ℝ) :
    frob D = vn (fun p : n × m => D p.1 p.2) := by
  rw [frob, vn, frobSq]
  congr 1
  rw [dotProduct, Fintype.sum_prod_type]
  simp [sq]

/-- Entrywise `|D| ≤ c·T + τ` gives `‖D‖_F ≤ c‖T‖_F + τ√(#entries)`. -/
theorem frob_le_of_entry {n m : Type*} [Fintype n] [Fintype m] (D T : Matrix n m ℝ) {c τ : ℝ}
    (hc : 0 ≤ c) (hτ : 0 ≤ τ) (h : ∀ i j, |D i j| ≤ c * T i j + τ) :
    frob D ≤ c * frob T + τ * √(Fintype.card n * Fintype.card m) := by
  rw [frob_eq_vn, frob_eq_vn]
  have h1 : vn (fun p : n × m => D p.1 p.2) ≤
      vn ((fun p : n × m => c * T p.1 p.2) + fun _ => τ) :=
    vn_le_of_abs_le fun p => by simpa using h p.1 p.2
  refine h1.trans ((vn_add_le _ _).trans ?_)
  rw [show (fun p : n × m => c * T p.1 p.2) = c • fun p : n × m => T p.1 p.2 by
    funext p; simp, vn_smul, abs_of_nonneg hc, vn_const τ hτ, Fintype.card_prod]
  push_cast; rfl

/-- `‖|A||X|‖_F ≤ ‖A‖_F‖X‖_F`. -/
theorem frob_absmul_le {n k m : Type*} [Fintype n] [Fintype k] [Fintype m] (A : Matrix n k ℝ)
    (X : Matrix k m ℝ) :
    frob (Matrix.of fun i l => ∑ j, |A i j * X j l|) ≤ frob A * frob X := by
  rw [frob, frob, frob, ← Real.sqrt_mul (frobSq_nonneg A)]
  apply Real.sqrt_le_sqrt
  simp only [frobSq, Matrix.of_apply]
  calc ∑ i, ∑ l, (∑ j, |A i j * X j l|) ^ 2
      ≤ ∑ i, ∑ l, (∑ j, A i j ^ 2) * (∑ j, X j l ^ 2) := by
        refine Finset.sum_le_sum fun i _ => Finset.sum_le_sum fun l _ => ?_
        have := Finset.sum_mul_sq_le_sq_mul_sq Finset.univ (fun j => |A i j|) (fun j => |X j l|)
        simpa [abs_mul, sq_abs] using this
    _ = (∑ i, ∑ j, A i j ^ 2) * ∑ j, ∑ l, X j l ^ 2 := by
        rw [Finset.sum_mul]
        refine Finset.sum_congr rfl fun i _ => ?_
        rw [← Finset.mul_sum, Finset.sum_comm]

/-- `|vᵀDv| ≤ ‖D‖_F‖v‖²`. -/
theorem abs_quad_le {m : Type*} [Fintype m] (D : Matrix m m ℝ) (v : m → ℝ) :
    |v ⬝ᵥ (D *ᵥ v)| ≤ frob D * (v ⬝ᵥ v) := by
  have h1 := abs_dot_le v (D *ᵥ v)
  have h2 := vn_mulVec_le D v
  rw [← vn_sq]
  nlinarith [vn_nonneg v, vn_nonneg (D *ᵥ v), frob_nonneg D]

/-- The Schur test: `‖Xv‖ ≤ √(c₁ r_∞)‖v‖` for `c₁ ≥ max column abs sum`, `r_∞ ≥ max row abs sum`
(`‖X‖₂ ≤ √(‖X‖₁‖X‖_∞)`, `RC.cpp:243-244`). -/
theorem schur_test {m : Type*} [Fintype m] (X : Matrix m m ℝ) {c₁ r : ℝ}
    (hc : ∀ l, ∑ k, |X k l| ≤ c₁) (hr : ∀ k, ∑ l, |X k l| ≤ r) (v : m → ℝ) :
    vn (X *ᵥ v) ≤ √(c₁ * r) * vn v := by
  have hr0 : ∀ k, 0 ≤ r := fun k => (Finset.sum_nonneg fun l _ => abs_nonneg (X k l)).trans (hr k)
  rw [vn, vn, ← Real.sqrt_mul' _ (dot_self_nonneg v)]
  apply Real.sqrt_le_sqrt
  simp only [dotProduct, mulVec]
  calc ∑ k, (∑ l, X k l * v l) * (∑ l, X k l * v l)
      ≤ ∑ k, r * ∑ l, |X k l| * (v l * v l) := by
        refine Finset.sum_le_sum fun k _ => ?_
        have hcs := Finset.sum_mul_sq_le_sq_mul_sq Finset.univ (fun l => √|X k l|)
          (fun l => √|X k l| * |v l|)
        have e1 : ∑ l, √|X k l| * (√|X k l| * |v l|) = ∑ l, |X k l| * |v l| := by
          refine Finset.sum_congr rfl fun l _ => ?_
          rw [← mul_assoc, Real.mul_self_sqrt (abs_nonneg _)]
        have e2 : ∑ l, √|X k l| ^ 2 = ∑ l, |X k l| := by
          refine Finset.sum_congr rfl fun l _ => Real.sq_sqrt (abs_nonneg _)
        have e3 : ∑ l, (√|X k l| * |v l|) ^ 2 = ∑ l, |X k l| * (v l * v l) := by
          refine Finset.sum_congr rfl fun l _ => ?_
          rw [mul_pow, Real.sq_sqrt (abs_nonneg _), sq_abs, sq]
        rw [e1, e2, e3] at hcs
        have habs : |∑ l, X k l * v l| ≤ ∑ l, |X k l| * |v l| :=
          (Finset.abs_sum_le_sum_abs _ _).trans (le_of_eq (by simp [abs_mul]))
        have hsq : (∑ l, X k l * v l) * (∑ l, X k l * v l) ≤ (∑ l, |X k l| * |v l|) ^ 2 := by
          rw [← sq, ← sq_abs]; exact pow_le_pow_left₀ (abs_nonneg _) habs 2
        have hnn : 0 ≤ ∑ l, |X k l| * (v l * v l) :=
          Finset.sum_nonneg fun l _ => mul_nonneg (abs_nonneg _) (mul_self_nonneg _)
        nlinarith [mul_le_mul_of_nonneg_right (hr k) hnn]
    _ = r * ∑ l, (∑ k, |X k l|) * (v l * v l) := by
        rw [← Finset.mul_sum, Finset.sum_comm]
        congr 1
        refine Finset.sum_congr rfl fun l _ => ?_
        rw [Finset.sum_mul]
    _ ≤ r * ∑ l, c₁ * (v l * v l) := by
        rcases isEmpty_or_nonempty m with h | ⟨⟨k0⟩⟩
        · simp
        · apply mul_le_mul_of_nonneg_left _ (hr0 k0)
          exact Finset.sum_le_sum fun l _ => mul_le_mul_of_nonneg_right (hc l) (mul_self_nonneg _)
    _ = c₁ * r * ∑ l, v l * v l := by rw [← Finset.mul_sum]; ring

/-! ### Dot products as the code computes them -/

/-- A plain dot product `s = 0; s += a_k * b_k` over `K` terms. -/
noncomputable def dotFl {K : ℕ} (a b : Fin K → ℝ) : ℝ :=
  M.flSumFrom 0 (List.ofFn fun k => M.fl (a k * b k))

theorem dotFl_err {K : ℕ} (a b : Fin K → ℝ) {K' : ℕ} (hKK : K ≤ K') (hK : K' ≤ 2 ^ 26) :
    |M.dotFl a b - ∑ k, a k * b k| ≤
      M.gammaUp K' * ∑ k, |a k * b k| + K * M.η := by
  let L := List.ofFn fun k : Fin K => (a k * b k, M.fl (a k * b k), M.η / 2)
  have hL : ∀ t ∈ L, M.AbsTerm t := by
    intro t ht
    obtain ⟨k, rfl⟩ := List.mem_ofFn.mp ht
    exact ⟨M.fl_rep _, M.fl_err _, by linarith [M.η_pos]⟩
  have h := M.flSum_abs L hL
  have e1 : (L.map fun t => t.2.1) = List.ofFn fun k => M.fl (a k * b k) := by
    simp [L, List.map_ofFn, Function.comp_def]
  have e2 : (L.map fun t => t.1).sum = ∑ k, a k * b k := by
    simp [L, List.map_ofFn, Function.comp_def, List.sum_ofFn]
  have e3 : (L.map fun t => |t.1|).sum = ∑ k, |a k * b k| := by
    simp [L, List.map_ofFn, Function.comp_def, List.sum_ofFn]
  have e4 : (L.map fun t => t.2.2).sum = K * (M.η / 2) := by
    simp [L, List.map_ofFn, Function.comp_def]
  have hlen : L.length = K := by simp [L]
  rw [e1, e2, e3, e4, hlen] at h
  have hθ := ((M.θ_mono hKK).trans (M.θ_le_gam (M.nat_mul_u_lt_one hK))).trans
    (M.gammaUp_bounds hK).1
  have hθ1 : M.θ K ≤ 1 := hθ.trans ((M.gammaUp_bounds hK).2.trans (by norm_num))
  have hT : 0 ≤ ∑ k, |a k * b k| := Finset.sum_nonneg fun _ _ => abs_nonneg _
  have hK0 : 0 ≤ (K : ℝ) * M.η := mul_nonneg (Nat.cast_nonneg K) M.η_pos.le
  simp only [dotFl]
  nlinarith [mul_le_mul_of_nonneg_right hθ hT, M.θ_nonneg K]

theorem flSumFrom_append (s : ℝ) (L₁ L₂ : List ℝ) :
    M.flSumFrom s (L₁ ++ L₂) = M.flSumFrom (M.flSumFrom s L₁) L₂ := by
  induction L₁ generalizing s with
  | nil => rfl
  | cons q qs ih => exact ih _

/-- The diagonal of `Ĝ`: `fl(dot − 1.0)` (`RC.cpp:210-212`): `K + 1` roundings. -/
theorem dotFl_sub_one_err {K : ℕ} (a b : Fin K → ℝ) (hK : K + 1 ≤ 2 ^ 26) :
    |M.fl (M.dotFl a b - 1) - (∑ k, a k * b k - 1)| ≤
      M.gammaUp (K + 1) * (∑ k, |a k * b k| + 1) + K * M.η := by
  let L := (List.ofFn fun k : Fin K => (a k * b k, M.fl (a k * b k), M.η / 2)) ++
    [((-1 : ℝ), (-1 : ℝ), (0 : ℝ))]
  have hL : ∀ t ∈ L, M.AbsTerm t := by
    intro t ht
    rcases List.mem_append.mp ht with ht | ht
    · obtain ⟨k, rfl⟩ := List.mem_ofFn.mp ht
      exact ⟨M.fl_rep _, M.fl_err _, by linarith [M.η_pos]⟩
    · simp only [List.mem_singleton] at ht; subst ht
      exact ⟨M.rep_neg 1 M.rep_one, by simp [M.u_pos.le], le_rfl⟩
  have h := M.flSum_abs L hL
  have e1 : M.flSumFrom 0 (L.map fun t => t.2.1) = M.fl (M.dotFl a b - 1) := by
    simp only [L, List.map_append, flSumFrom_append, dotFl, List.map_ofFn, Function.comp_def]
    simp [sub_eq_add_neg]
  have e2 : (L.map fun t => t.1).sum = ∑ k, a k * b k - 1 := by
    simp [L, List.map_ofFn, Function.comp_def, List.sum_ofFn, sub_eq_add_neg]
  have e3 : (L.map fun t => |t.1|).sum = ∑ k, |a k * b k| + 1 := by
    simp [L, List.map_ofFn, Function.comp_def, List.sum_ofFn]
  have e4 : (L.map fun t => t.2.2).sum = K * (M.η / 2) := by
    simp [L, List.map_ofFn, Function.comp_def]
  have hlen : L.length = K + 1 := by simp [L]
  rw [e1, e2, e3, e4, hlen] at h
  have hθ := (M.θ_le_gam (M.nat_mul_u_lt_one hK)).trans (M.gammaUp_bounds hK).1
  have hθ1 : M.θ (K + 1) ≤ 1 := hθ.trans ((M.gammaUp_bounds hK).2.trans (by norm_num))
  have hT : 0 ≤ ∑ k, |a k * b k| + 1 := by
    have := Finset.sum_nonneg fun k (_ : k ∈ Finset.univ) => abs_nonneg (a k * b k); linarith
  have hK0 : 0 ≤ (K : ℝ) * M.η := mul_nonneg (Nat.cast_nonneg K) M.η_pos.le
  nlinarith [mul_le_mul_of_nonneg_right hθ hT, M.θ_nonneg (K + 1)]

/-! ### Flattened matrices -/

/-- The column-major flattening `[M(·,0), M(·,1), …]` the code stores (`RC.cpp:191-199`). -/
def flatCols {n m : ℕ} (Mx : Matrix (Fin n) (Fin m) ℝ) : List ℝ :=
  (List.ofFn fun l : Fin m => List.ofFn fun i : Fin n => Mx i l).flatten

theorem flatCols_length {n m : ℕ} (Mx : Matrix (Fin n) (Fin m) ℝ) :
    (flatCols Mx).length = n * m := by
  simp [flatCols, List.length_flatten, List.map_ofFn, Function.comp_def, mul_comm]

theorem flatCols_sumsq {n m : ℕ} (Mx : Matrix (Fin n) (Fin m) ℝ) :
    ((flatCols Mx).map fun v => v * v).sum = frobSq Mx := by
  simp only [flatCols, List.map_flatten, List.sum_flatten, List.map_ofFn, Function.comp_def,
    List.sum_ofFn, frobSq, sq]
  rw [Finset.sum_comm]

theorem flatCols_rep {n m : ℕ} (Mx : Matrix (Fin n) (Fin m) ℝ) (h : ∀ i l, M.rep (Mx i l)) :
    ∀ x ∈ flatCols Mx, M.rep x := by
  intro x hx
  simp only [flatCols, List.mem_flatten, List.mem_ofFn] at hx
  obtain ⟨_, ⟨l, rfl⟩, hx⟩ := hx
  obtain ⟨i, rfl⟩ := List.mem_ofFn.mp hx
  exact h i l

/-- `nrm2_hi` of a flattened stored matrix bounds its Frobenius norm. -/
theorem frob_le_nrm2Hi {n m : ℕ} (Mx : Matrix (Fin n) (Fin m) ℝ) (h : ∀ i l, M.rep (Mx i l))
    (hN : n * m ≤ 2 ^ 26) : frob Mx ≤ M.nrm2Hi (M.sumSquares (flatCols Mx)) (n * m) := by
  have := (M.nrm2_sound (flatCols Mx) (M.flatCols_rep Mx h) (by rw [flatCols_length]; exact hN)).2
  rwa [flatCols_sumsq, flatCols_length] at this

/-! ### The S-FP computation (`RC.cpp:181-253`) -/

section SFP

variable {n m : ℕ}

/-- `B̂ = fl(A X̂)` by plain dot products (`RC.cpp:191-200`). -/
noncomputable def bhat (A : Matrix (Fin n) (Fin m) ℝ) (X : Matrix (Fin m) (Fin m) ℝ) :
    Matrix (Fin n) (Fin m) ℝ :=
  Matrix.of fun i l => M.dotFl (fun k => A i k) (fun k => X k l)

/-- `Ĝ = fl(B̂ᵀB̂ − I)`: the dot product, then one subtraction on the diagonal (`RC.cpp:201-215`). -/
noncomputable def ghat (A : Matrix (Fin n) (Fin m) ℝ) (X : Matrix (Fin m) (Fin m) ℝ) :
    Matrix (Fin m) (Fin m) ℝ :=
  Matrix.of fun k l =>
    if k = l then M.fl (M.dotFl (fun i => M.bhat A X i k) (fun i => M.bhat A X i l) - 1)
    else M.dotFl (fun i => M.bhat A X i k) (fun i => M.bhat A X i l)

/-- `x_sumsq += sum_squares(column l)` (`RC.cpp:216-219`). -/
noncomputable def xSumsq (X : Matrix (Fin m) (Fin m) ℝ) : ℝ :=
  M.flSumFrom 0 (List.ofFn fun l : Fin m => M.sumSquares (List.ofFn fun k => X k l))

/-- `x_col1 = max_l sum_abs_hi(column l)` (`RC.cpp:217-221`). -/
noncomputable def xCol1 (X : Matrix (Fin m) (Fin m) ℝ) : ℝ :=
  (List.ofFn fun l : Fin m => M.sumAbsHi (List.ofFn fun k => X k l)).foldl max 0

/-- `x_rowinf = max_k sum_abs_hi(row k)` (`RC.cpp:222-225`). -/
noncomputable def xRowInf (X : Matrix (Fin m) (Fin m) ℝ) : ℝ :=
  (List.ofFn fun k : Fin m => M.sumAbsHi (List.ofFn fun l => X k l)).foldl max 0

/-- `xi_f = nrm2_hi_from_sumsq(x_sumsq, m m)` (`RC.cpp:228`). -/
noncomputable def xiF (X : Matrix (Fin m) (Fin m) ℝ) : ℝ := M.nrm2Hi (M.xSumsq X) (m * m)

/-- `beta_f = nrm2_hi_from_sumsq(sum_squares(b, n m), n m)` (`RC.cpp:229`). -/
noncomputable def betaF (A : Matrix (Fin n) (Fin m) ℝ) (X : Matrix (Fin m) (Fin m) ℝ) : ℝ :=
  M.nrm2Hi (M.sumSquares (flatCols (M.bhat A X))) (n * m)

/-- `g_f = nrm2_hi_from_sumsq(g_sumsq, m m)` (`RC.cpp:202-213, 230`). -/
noncomputable def gF (A : Matrix (Fin n) (Fin m) ℝ) (X : Matrix (Fin m) (Fin m) ℝ) : ℝ :=
  M.nrm2Hi (M.sumSquares (flatCols (M.ghat A X))) (m * m)

/-- `e_B = add_up(mul_up(mul_up(gamma_up(m), alpha_f), xi_f), mul_up(eta_times(m), sqrt_up(n m)))`
(`RC.cpp:234-236`). -/
noncomputable def eB (X : Matrix (Fin m) (Fin m) ℝ) (n : ℕ) (αF : ℝ) : ℝ :=
  M.addUp (M.mulUp (M.mulUp (M.gammaUp m) αF) (M.xiF X))
    (M.mulUp (M.fl (m * M.η)) (M.sqrtUp (M.fl ((n * m : ℕ) : ℝ))))

/-- `e_G = add_up(mul_up(gamma_up(n+1), add_up(mul_up(beta_f, beta_f), sqrt_up(m))),
eta_times(2 n m))` (`RC.cpp:237-239`). -/
noncomputable def eG (A : Matrix (Fin n) (Fin m) ℝ) (X : Matrix (Fin m) (Fin m) ℝ) : ℝ :=
  M.addUp (M.mulUp (M.gammaUp (n + 1))
      (M.addUp (M.mulUp (M.betaF A X) (M.betaF A X)) (M.sqrtUp (M.fl (m : ℝ)))))
    (M.fl (((2 * (n * m) : ℕ) : ℝ) * M.η))

/-- `eta_hi = ((g_f +up e_G) +up ((2 *up beta_f) *up e_B)) +up (e_B *up e_B)` (`RC.cpp:240-242`). -/
noncomputable def etaHi (A : Matrix (Fin n) (Fin m) ℝ) (X : Matrix (Fin m) (Fin m) ℝ) (αF : ℝ) : ℝ :=
  M.addUp (M.addUp (M.addUp (M.gF A X) (M.eG A X))
    (M.mulUp (M.mulUp 2 (M.betaF A X)) (M.eB X n αF))) (M.mulUp (M.eB X n αF) (M.eB X n αF))

/-- `xi_hi = min(xi_f, sqrt_up(mul_up(x_col1, x_rowinf)))` (`RC.cpp:243-244`). -/
noncomputable def xiHi (X : Matrix (Fin m) (Fin m) ℝ) : ℝ :=
  min (M.xiF X) (M.sqrtUp (M.mulUp (M.xCol1 X) (M.xRowInf X)))

/-- `sigma_lo = div_dn(sqrt_dn(sub_dn(1.0, eta_hi)), xi_hi)` (`RC.cpp:248`). -/
noncomputable def sigmaLo (A : Matrix (Fin n) (Fin m) ℝ) (X : Matrix (Fin m) (Fin m) ℝ) (αF : ℝ) :
    ℝ :=
  M.divDn (M.sqrtDn (M.subDn 1 (M.etaHi A X αF))) (M.xiHi X)

end SFP

/-! ### The proof -/

theorem foldl_max_ge_init (L : List ℝ) : ∀ b : ℝ, b ≤ L.foldl max b := by
  induction L with
  | nil => intro b; simp
  | cons z zs ih => intro b; simp only [List.foldl_cons]; exact (le_max_left _ _).trans (ih _)

theorem foldl_max_ge (L : List ℝ) (a : ℝ) : ∀ x ∈ L, x ≤ L.foldl max a := by
  induction L generalizing a with
  | nil => simp
  | cons y ys ih =>
    intro x hx
    simp only [List.foldl_cons]
    rcases List.mem_cons.mp hx with rfl | hx
    · exact (le_max_right _ _).trans (foldl_max_ge_init _ _)
    · exact ih _ x hx

theorem frob_transpose {n m : Type*} [Fintype n] [Fintype m] (D : Matrix n m ℝ) :
    frob Dᵀ = frob D := by
  rw [frob, frob, frobSq, frobSq]; congr 1; rw [Finset.sum_comm]; rfl

theorem frob_one {m : ℕ} : frob (1 : Matrix (Fin m) (Fin m) ℝ) = √m := by
  rw [frob, frobSq]; congr 1
  simp [Matrix.one_apply, sq]

theorem quad_eq {n m : ℕ} (B : Matrix (Fin n) (Fin m) ℝ) (v : Fin m → ℝ) :
    v ⬝ᵥ ((Bᵀ * B - 1) *ᵥ v) = (B *ᵥ v) ⬝ᵥ (B *ᵥ v) - v ⬝ᵥ v := by
  rw [sub_mulVec, one_mulVec, dotProduct_sub, ← mulVec_mulVec, dotProduct_mulVec,
    vecMul_transpose]

/-- `‖X̂‖_F ≤ ξ_F` for the code's nested sum of column sums of squares (`RC.cpp:216-228`). -/
theorem frob_le_xiF {m : ℕ} (X : Matrix (Fin m) (Fin m) ℝ) (hX : ∀ k l, M.rep (X k l))
    (hmm : m * m ≤ 2 ^ 26) : frob X ≤ M.xiF X := by
  have hu := M.u_pos
  have hu1 : M.u ≤ 1 := (M.u_le_pow (j := 1) (by norm_num)).trans (by norm_num)
  have hm26 : m ≤ 2 ^ 26 := (Nat.le_mul_self m).trans hmm
  set sl : Fin m → ℝ := fun l => M.sumSquares (List.ofFn fun k => X k l)
  set Sl : Fin m → ℝ := fun l => ∑ k, X k l * X k l
  have hcol : ∀ l, (1 - m * M.u) * Sl l - m * (M.η / 2) ≤ sl l ∧ 0 ≤ sl l := by
    intro l
    have h := (M.sumSquares_bounds (List.ofFn fun k => X k l)
      (fun x hx => by obtain ⟨k, rfl⟩ := List.mem_ofFn.mp hx; exact hX k l)
      (by simpa using hm26)).1
    simp only [List.length_ofFn, List.map_ofFn, Function.comp_def, List.sum_ofFn] at h
    refine ⟨h, M.flSumFrom_nonneg_of _ ?_⟩
    intro q hq
    simp only [List.mem_map, List.mem_ofFn] at hq
    obtain ⟨_, ⟨k, rfl⟩, rfl⟩ := hq
    exact M.fl_nonneg_of_nonneg _ (mul_self_nonneg _)
  -- outer exact-term sum
  let L := List.ofFn fun l : Fin m => (sl l, sl l, (1 : ℝ), (0 : ℝ))
  have hL : ∀ t ∈ L, M.LowTerm t := by
    intro t ht
    obtain ⟨l, rfl⟩ := List.mem_ofFn.mp ht
    exact ⟨M.flSumFrom_rep _ _ M.rep_zero, (hcol l).2, (hcol l).2, by norm_num, le_rfl, by simp⟩
  have h := M.flSum_lower L hL
  have e1 : (L.map fun t => t.2.1) = List.ofFn sl := by simp [L, List.map_ofFn, Function.comp_def]
  have e2 : (L.map fun t => t.2.2.1 * t.1).sum = ∑ l, sl l := by
    simp [L, List.map_ofFn, Function.comp_def, List.sum_ofFn]
  have e3 : (L.map fun t => t.2.2.2).sum = 0 := by
    simp [L, List.map_ofFn, Function.comp_def]
  have hlen : L.length = m := by simp [L]
  rw [e1, e2, e3, hlen, sub_zero] at h
  have hx : M.xSumsq X = M.flSumFrom 0 (List.ofFn sl) := rfl
  set S := frobSq X
  have hS : S = ∑ l, Sl l := by
    simp only [S, frobSq, Sl, sq]; rw [Finset.sum_comm]
  have hS0 : 0 ≤ S := frobSq_nonneg X
  have hsum : (1 - m * M.u) * S - m * m * (M.η / 2) ≤ ∑ l, sl l := by
    have := Finset.sum_le_sum fun l (_ : l ∈ Finset.univ) => (hcol l).1
    simp only [Finset.sum_sub_distrib, ← Finset.mul_sum, Finset.sum_const, Finset.card_univ,
      Fintype.card_fin, nsmul_eq_mul] at this
    rw [hS]; nlinarith
  have hx0 : 0 ≤ M.xSumsq X := M.flSumFrom_nonneg_of _ (by
    intro q hq; obtain ⟨l, rfl⟩ := List.mem_ofFn.mp hq; exact (hcol l).2)
  have hlow : (1 - (m * m : ℕ) * M.u) * S - (m * m : ℕ) * (M.η / 2) ≤ M.xSumsq X := by
    push_cast
    set Y := (1 - m * M.u) * S - m * m * (M.η / 2)
    have hmu : (m : ℝ) * M.u ≤ m * m * M.u := by
      have : (m : ℝ) ≤ m * m := by exact_mod_cast Nat.le_mul_self m
      nlinarith
    rcases le_or_gt Y 0 with hY | hY
    · have : (1 - m * m * M.u) * S - m * m * (M.η / 2) ≤ Y := by
        simp only [Y]; nlinarith
      linarith
    · have hb : 1 - ((m - 1 : ℕ) : ℝ) * M.u ≤ (1 - M.u) ^ (m - 1) := by
        have := one_add_mul_le_pow (show (-2 : ℝ) ≤ -M.u by linarith) (m - 1)
        simpa [sub_eq_add_neg, mul_neg] using this
      have hm1 : 1 ≤ m := by
        rcases Nat.eq_zero_or_pos m with h0 | h0
        · subst h0; simp [Y, S, frobSq] at hY
        · exact h0
      have hc : ((m - 1 : ℕ) : ℝ) = m - 1 := by rw [Nat.cast_sub hm1]; simp
      rw [hc] at hb
      have h1 : (1 - (m - 1) * M.u) * Y ≤ (1 - M.u) ^ (m - 1) * ∑ l, sl l := by
        have := mul_le_mul_of_nonneg_right hb hY.le
        have h2 : (1 - M.u) ^ (m - 1) * Y ≤ (1 - M.u) ^ (m - 1) * ∑ l, sl l :=
          mul_le_mul_of_nonneg_left hsum (pow_nonneg (by linarith) _)
        linarith
      have h2 : (1 - m * m * M.u) * S - m * m * (M.η / 2) ≤ (1 - (m - 1) * M.u) * Y := by
        simp only [Y]
        have hm2 : (2 * m - 1 : ℝ) ≤ m * m := by nlinarith
        have hmu0 : 0 ≤ (m : ℝ) * M.u := by positivity
        have hmηnn : 0 ≤ (m : ℝ) * m * (M.η / 2) := by have := M.η_pos; positivity
        have hmu1 : ((m : ℝ) - 1) * M.u ≤ 1 := by
          have := M.nat_mul_u_lt_one hm26; nlinarith
        nlinarith [mul_nonneg hmu0 hS0, mul_nonneg (mul_nonneg hmu0 hmu0) hS0]
      rw [hx]; linarith
  have := M.nrm2Hi_ge hmm hS0 hlow
  simpa [frob, xiF] using this

/-- `‖AX̂ − B̂‖_F ≤ e_B` (`RC.cpp:234-236`). -/
theorem frob_E_le_eB {n m : ℕ} (A : Matrix (Fin n) (Fin m) ℝ) (X : Matrix (Fin m) (Fin m) ℝ)
    (αF : ℝ) (hX : ∀ k l, M.rep (X k l)) (hmm : m * m ≤ 2 ^ 26) (hnm : n * m ≤ 2 ^ 26)
    (hαF : frob A ≤ αF) : frob (A * X - M.bhat A X) ≤ M.eB X n αF := by
  have hm26 : m ≤ 2 ^ 26 := (Nat.le_mul_self m).trans hmm
  have hη := M.η_pos
  set T : Matrix (Fin n) (Fin m) ℝ := Matrix.of fun i l => ∑ k, |A i k * X k l|
  have hentry : ∀ i l, |(A * X - M.bhat A X) i l| ≤ M.gammaUp m * T i l + m * M.η := by
    intro i l
    have := M.dotFl_err (fun k => A i k) (fun k => X k l) le_rfl hm26
    rw [abs_sub_comm] at this
    simpa [bhat, T, Matrix.mul_apply] using this
  have hΓ : 0 ≤ M.gammaUp m := le_trans (by
    have := M.gam_ge_mul (M.nat_mul_u_lt_one hm26)
    exact le_trans (mul_nonneg (Nat.cast_nonneg m) M.u_pos.le) this) (M.gammaUp_bounds hm26).1
  have h1 := frob_le_of_entry (A * X - M.bhat A X) T hΓ (by positivity) hentry
  have hT : frob T ≤ αF * M.xiF X :=
    (frob_absmul_le A X).trans (mul_le_mul hαF (M.frob_le_xiF X hX hmm) (frob_nonneg X)
      ((frob_nonneg A).trans hαF))
  have hxi0 : 0 ≤ M.xiF X := (frob_nonneg X).trans (M.frob_le_xiF X hX hmm)
  have hα0 : 0 ≤ αF := (frob_nonneg A).trans hαF
  have hm53 : m < 2 ^ 53 := lt_of_le_of_lt hm26 (by norm_num)
  have hnm53 : n * m < 2 ^ 53 := lt_of_le_of_lt hnm (by norm_num)
  have hflm : M.fl (m * M.η) = m * M.η := M.fl_nat_eta hm53
  have hflnm : M.fl (((n * m : ℕ) : ℝ)) = ((n * m : ℕ) : ℝ) := M.fl_exact _ (M.rep_nat _ hnm53)
  have hs : √((n * m : ℕ) : ℝ) ≤ M.sqrtUp (M.fl ((n * m : ℕ) : ℝ)) := by
    have h := M.sqrtUp_ge (M.fl ((n * m : ℕ) : ℝ))
    calc √((n * m : ℕ) : ℝ) = √(M.fl ((n * m : ℕ) : ℝ)) := by rw [hflnm]
      _ ≤ _ := h
  have hmη0 : 0 ≤ (m : ℝ) * M.η := by positivity
  -- e_B ≥ Γ α ξ + m η √(nm)
  have hb1 : M.gammaUp m * αF * M.xiF X ≤ M.mulUp (M.mulUp (M.gammaUp m) αF) (M.xiF X) :=
    (mul_le_mul_of_nonneg_right (M.mulUp_ge _ _) hxi0).trans (M.mulUp_ge _ _)
  have hb2 : (m : ℝ) * M.η * √((n * m : ℕ) : ℝ) ≤
      M.mulUp (M.fl (m * M.η)) (M.sqrtUp (M.fl ((n * m : ℕ) : ℝ))) := by
    calc (m : ℝ) * M.η * √((n * m : ℕ) : ℝ) = M.fl (m * M.η) * √((n * m : ℕ) : ℝ) := by
          rw [hflm]
      _ ≤ M.fl (m * M.η) * M.sqrtUp (M.fl ((n * m : ℕ) : ℝ)) :=
          mul_le_mul_of_nonneg_left hs (by rw [hflm]; exact hmη0)
      _ ≤ _ := M.mulUp_ge _ _
  have hb3 := M.addUp_ge (M.mulUp (M.mulUp (M.gammaUp m) αF) (M.xiF X))
    (M.mulUp (M.fl (m * M.η)) (M.sqrtUp (M.fl ((n * m : ℕ) : ℝ))))
  have hcard : √((Fintype.card (Fin n) : ℝ) * Fintype.card (Fin m)) = √((n * m : ℕ) : ℝ) := by
    simp
  rw [hcard] at h1
  have hΓT : M.gammaUp m * frob T ≤ M.gammaUp m * αF * M.xiF X := by
    rw [mul_assoc]; exact mul_le_mul_of_nonneg_left hT hΓ
  simp only [eB]
  linarith

theorem frob_add_le {n m : Type*} [Fintype n] [Fintype m] (P Q : Matrix n m ℝ) :
    frob (P + Q) ≤ frob P + frob Q := by
  rw [frob_eq_vn, frob_eq_vn, frob_eq_vn]
  exact vn_add_le (fun p : n × m => P p.1 p.2) (fun p => Q p.1 p.2)

/-- `‖(B̂ᵀB̂ − I) − Ĝ‖_F ≤ e_G` (`RC.cpp:201-215, 237-239`). -/
theorem frob_D_le_eG {n m : ℕ} (A : Matrix (Fin n) (Fin m) ℝ) (X : Matrix (Fin m) (Fin m) ℝ)
    (hmm : m * m ≤ 2 ^ 26) (hnm : n * m ≤ 2 ^ 26) (hn1 : n + 1 ≤ 2 ^ 26) :
    frob ((M.bhat A X)ᵀ * M.bhat A X - 1 - M.ghat A X) ≤ M.eG A X := by
  have hη := M.η_pos
  set Bh := M.bhat A X
  have hBrep : ∀ i l, M.rep (Bh i l) := fun i l => M.flSumFrom_rep _ _ M.rep_zero
  set T0 : Matrix (Fin m) (Fin m) ℝ := Matrix.of fun k l => ∑ i, |Bh i k * Bh i l|
  set T' : Matrix (Fin m) (Fin m) ℝ := T0 + 1
  have hΓ : 0 ≤ M.gammaUp (n + 1) := le_trans (le_trans (mul_nonneg (Nat.cast_nonneg _)
    M.u_pos.le) (M.gam_ge_mul (M.nat_mul_u_lt_one hn1))) (M.gammaUp_bounds hn1).1
  have hentry : ∀ k l, |(Bhᵀ * Bh - 1 - M.ghat A X : Matrix (Fin m) (Fin m) ℝ) k l| ≤
      M.gammaUp (n + 1) * T' k l + n * M.η := by
    intro k l
    have hprod : (Bhᵀ * Bh) k l = ∑ i, Bh i k * Bh i l := by simp [Matrix.mul_apply]
    by_cases hkl : k = l
    · subst hkl
      have := M.dotFl_sub_one_err (fun i => Bh i k) (fun i => Bh i k) hn1
      rw [abs_sub_comm] at this
      simpa [T', T0, ghat, hprod, Matrix.one_apply, Bh, sub_sub] using this
    · have := M.dotFl_err (fun i => Bh i k) (fun i => Bh i l) (Nat.le_succ n) hn1
      rw [abs_sub_comm] at this
      simpa [T', T0, ghat, hprod, Matrix.one_apply, hkl, Bh] using this
  have hT'0 : ∀ k l, 0 ≤ T' k l := by
    intro k l
    simp only [T', T0, Matrix.add_apply, Matrix.of_apply, Matrix.one_apply]
    have := Finset.sum_nonneg fun i (_ : i ∈ Finset.univ) => abs_nonneg (Bh i k * Bh i l)
    split_ifs <;> linarith
  have h1 := frob_le_of_entry _ T' hΓ (by positivity) hentry
  have hcard : √((Fintype.card (Fin m) : ℝ) * Fintype.card (Fin m)) = m := by
    simp [Real.sqrt_mul_self (Nat.cast_nonneg m)]
  rw [hcard] at h1
  have hT0 : frob T0 ≤ frob Bh * frob Bh := by
    have := frob_absmul_le Bhᵀ Bh
    rw [frob_transpose] at this
    simpa [T0, Matrix.transpose_apply] using this
  have hβ : frob Bh ≤ M.betaF A X := M.frob_le_nrm2Hi Bh hBrep hnm
  have hT' : frob T' ≤ M.betaF A X * M.betaF A X + √m := by
    have := frob_add_le T0 1
    rw [frob_one] at this
    have : frob Bh * frob Bh ≤ M.betaF A X * M.betaF A X :=
      mul_le_mul hβ hβ (frob_nonneg _) ((frob_nonneg _).trans hβ)
    linarith
  -- e_G ≥ Γ(n+1)(β² + √m) + 2 n m η
  have hm53 : m < 2 ^ 53 := lt_of_le_of_lt ((Nat.le_mul_self m).trans hmm) (by norm_num)
  have hflm : M.fl (m : ℝ) = m := M.fl_exact _ (M.rep_nat _ hm53)
  have h2nm : 2 * (n * m) < 2 ^ 53 := by omega
  have hfl2 : M.fl (((2 * (n * m) : ℕ) : ℝ) * M.η) = ((2 * (n * m) : ℕ) : ℝ) * M.η :=
    M.fl_nat_eta h2nm
  have hs : √(m : ℝ) ≤ M.sqrtUp (M.fl (m : ℝ)) := by
    have h := M.sqrtUp_ge (M.fl (m : ℝ))
    calc √(m : ℝ) = √(M.fl (m : ℝ)) := by rw [hflm]
      _ ≤ _ := h
  have hin : M.betaF A X * M.betaF A X + √m ≤
      M.addUp (M.mulUp (M.betaF A X) (M.betaF A X)) (M.sqrtUp (M.fl (m : ℝ))) := by
    have := M.addUp_ge (M.mulUp (M.betaF A X) (M.betaF A X)) (M.sqrtUp (M.fl (m : ℝ)))
    have := M.mulUp_ge (M.betaF A X) (M.betaF A X)
    linarith
  have hout := M.mulUp_ge (M.gammaUp (n + 1))
    (M.addUp (M.mulUp (M.betaF A X) (M.betaF A X)) (M.sqrtUp (M.fl (m : ℝ))))
  have hfin := M.addUp_ge (M.mulUp (M.gammaUp (n + 1))
    (M.addUp (M.mulUp (M.betaF A X) (M.betaF A X)) (M.sqrtUp (M.fl (m : ℝ)))))
    (M.fl (((2 * (n * m) : ℕ) : ℝ) * M.η))
  have hΓT : M.gammaUp (n + 1) * frob T' ≤ M.gammaUp (n + 1) *
      M.addUp (M.mulUp (M.betaF A X) (M.betaF A X)) (M.sqrtUp (M.fl (m : ℝ))) :=
    mul_le_mul_of_nonneg_left (hT'.trans hin) hΓ
  have hnmη : (n : ℝ) * M.η * m ≤ ((2 * (n * m) : ℕ) : ℝ) * M.η := by
    push_cast; nlinarith [mul_nonneg (mul_nonneg (Nat.cast_nonneg n) (Nat.cast_nonneg m)) hη.le]
  simp only [eG]
  linarith

/-- `‖X̂v‖ ≤ ξ_hi‖v‖` (`RC.cpp:216-225, 243-244`). -/
theorem vn_X_le_xiHi {m : ℕ} (X : Matrix (Fin m) (Fin m) ℝ) (hX : ∀ k l, M.rep (X k l))
    (hmm : m * m ≤ 2 ^ 26) (v : Fin m → ℝ) : vn (X *ᵥ v) ≤ M.xiHi X * vn v := by
  have hm26 : m ≤ 2 ^ 26 := (Nat.le_mul_self m).trans hmm
  have ha : vn (X *ᵥ v) ≤ M.xiF X * vn v :=
    (vn_mulVec_le X v).trans (mul_le_mul_of_nonneg_right (M.frob_le_xiF X hX hmm) (vn_nonneg v))
  have hc : ∀ l, ∑ k, |X k l| ≤ M.xCol1 X := by
    intro l
    have h1 := M.sumAbsHi_ge (List.ofFn fun k => X k l)
      (fun x hx => by obtain ⟨k, rfl⟩ := List.mem_ofFn.mp hx; exact hX k l) (by simpa using hm26)
    simp only [List.map_ofFn, Function.comp_def, List.sum_ofFn] at h1
    exact h1.trans (foldl_max_ge _ 0 _ (List.mem_ofFn.mpr ⟨l, rfl⟩))
  have hr : ∀ k, ∑ l, |X k l| ≤ M.xRowInf X := by
    intro k
    have h1 := M.sumAbsHi_ge (List.ofFn fun l => X k l)
      (fun x hx => by obtain ⟨l, rfl⟩ := List.mem_ofFn.mp hx; exact hX k l) (by simpa using hm26)
    simp only [List.map_ofFn, Function.comp_def, List.sum_ofFn] at h1
    exact h1.trans (foldl_max_ge _ 0 _ (List.mem_ofFn.mpr ⟨k, rfl⟩))
  have hb : vn (X *ᵥ v) ≤ M.sqrtUp (M.mulUp (M.xCol1 X) (M.xRowInf X)) * vn v := by
    refine (schur_test X hc hr v).trans (mul_le_mul_of_nonneg_right ?_ (vn_nonneg v))
    exact (Real.sqrt_le_sqrt (M.mulUp_ge _ _)).trans (M.sqrtUp_ge _)
  simp only [xiHi]
  rcases le_total (M.xiF X) (M.sqrtUp (M.mulUp (M.xCol1 X) (M.xRowInf X))) with h | h
  · rw [min_eq_left h]; exact ha
  · rw [min_eq_right h]; exact hb

/-! ### `column_norms` (`RC.cpp:152-175`) -/

/-- `nu_k = nrm2_hi(column k)` (`RC.cpp:163`). -/
noncomputable def nuCol {n m : ℕ} (A : Matrix (Fin n) (Fin m) ℝ) (k : Fin m) : ℝ :=
  M.nrm2Hi (M.sumSquares (List.ofFn fun i => A i k)) n

/-- `acc = add_up(acc, mul_up(v, v))` over the columns, `alpha_f = sqrt_up(acc)` (`RC.cpp:160-168`). -/
noncomputable def alphaF {n m : ℕ} (A : Matrix (Fin n) (Fin m) ℝ) : ℝ :=
  M.sqrtUp ((List.ofFn fun k => M.nuCol A k).foldl (fun acc v => M.addUp acc (M.mulUp v v)) 0)

theorem foldl_addUp_ge (L : List ℝ) : ∀ acc : ℝ,
    acc + (L.map fun v => v * v).sum ≤ L.foldl (fun acc v => M.addUp acc (M.mulUp v v)) acc := by
  induction L with
  | nil => intro acc; simp
  | cons v vs ih =>
    intro acc
    simp only [List.foldl_cons, List.map_cons, List.sum_cons]
    have h1 := M.mulUp_ge v v
    have h2 := M.addUp_ge acc (M.mulUp v v)
    have h3 := ih (M.addUp acc (M.mulUp v v))
    linarith

/-- **`column_norms` is sound** (`RC.cpp:152-175`): `‖a_k‖ ≤ ν_k` and `‖A‖_F ≤ α_F` for
`n ≤ 2²⁶` (the code requires `n < 2²⁶`). Proved. -/
theorem columnNorms_sound {n m : ℕ} (A : Matrix (Fin n) (Fin m) ℝ) (hA : ∀ i k, M.rep (A i k))
    (hn : n ≤ 2 ^ 26) :
    (∀ k, √(∑ i, A i k * A i k) ≤ M.nuCol A k) ∧ frob A ≤ M.alphaF A := by
  have hcol : ∀ k, √(∑ i, A i k * A i k) ≤ M.nuCol A k := by
    intro k
    have := (M.nrm2_sound (List.ofFn fun i => A i k)
      (fun x hx => by obtain ⟨i, rfl⟩ := List.mem_ofFn.mp hx; exact hA i k) (by simpa using hn)).2
    simpa [List.map_ofFn, Function.comp_def, List.sum_ofFn, nuCol] using this
  refine ⟨hcol, ?_⟩
  have hsum : frobSq A ≤ ∑ k, M.nuCol A k * M.nuCol A k := by
    simp only [frobSq, sq]
    rw [Finset.sum_comm]
    refine Finset.sum_le_sum fun k _ => ?_
    have h := hcol k
    have h0 := Real.sqrt_nonneg (∑ i, A i k * A i k)
    have hS : 0 ≤ ∑ i, A i k * A i k := Finset.sum_nonneg fun i _ => mul_self_nonneg _
    have := mul_le_mul h h h0 (h0.trans h)
    rwa [Real.mul_self_sqrt hS] at this
  have hfold := M.foldl_addUp_ge (List.ofFn fun k => M.nuCol A k) 0
  simp only [List.map_ofFn, Function.comp_def, List.sum_ofFn, zero_add] at hfold
  rw [frob]
  exact (Real.sqrt_le_sqrt (hsum.trans hfold)).trans (M.sqrtUp_ge _)

/-- The S-FP argument from the component bounds: if `‖AX̂ − B̂‖_F ≤ e_B`, `‖(B̂ᵀB̂ − I) − Ĝ‖_F ≤ e_G`
and `g_F + e_G + 2β_F e_B + e_B² ≤ η_v < 1`, then `div_dn(sqrt_dn(sub_dn(1, η_v)), ξ_hi)` is a lower
bound on `σ_min(A)` when positive. Used by `certify_sigma_min_sound` and by the dropped-`η`
variants (`FpEta`). -/
theorem sigma_core {n m : ℕ} (A : Matrix (Fin n) (Fin m) ℝ)
    (X : Matrix (Fin m) (Fin m) ℝ) (hX : ∀ k l, M.rep (X k l)) (hmm : m * m ≤ 2 ^ 26)
    (hnm : n * m ≤ 2 ^ 26) {eBv eGv ηv : ℝ}
    (hE : frob (A * X - M.bhat A X) ≤ eBv)
    (hD : frob ((M.bhat A X)ᵀ * M.bhat A X - 1 - M.ghat A X) ≤ eGv)
    (hηsum : M.gF A X + eGv + 2 * M.betaF A X * eBv + eBv * eBv ≤ ηv)
    (hdef1 : ηv < 1) (hdef2 : 0 < M.divDn (M.sqrtDn (M.subDn 1 ηv)) (M.xiHi X))
    (w : Fin m → ℝ) :
    M.divDn (M.sqrtDn (M.subDn 1 ηv)) (M.xiHi X) * vn w ≤ vn (A *ᵥ w) := by
  have hu := M.u_pos
  have hη := M.η_pos
  set Bh := M.bhat A X
  set Gh := M.ghat A X
  have hBrep : ∀ i l, M.rep (Bh i l) := fun i l => M.flSumFrom_rep _ _ M.rep_zero
  have hGrep : ∀ k l, M.rep (Gh k l) := by
    intro k l; simp only [Gh, ghat, Matrix.of_apply]
    split_ifs
    · exact M.fl_rep _
    · exact M.flSumFrom_rep _ _ M.rep_zero
  -- (1) ‖X‖_F ≤ ξ_F (nested sum)
  have hxiF : frob X ≤ M.xiF X := M.frob_le_xiF X hX hmm
  -- (2) ‖AX − B̂‖_F ≤ e_B
  -- (3) ‖B̂‖_F ≤ β_F, ‖Ĝ‖_F ≤ g_F
  have hβ : frob Bh ≤ M.betaF A X := M.frob_le_nrm2Hi Bh hBrep hnm
  have hg : frob Gh ≤ M.gF A X := M.frob_le_nrm2Hi Gh hGrep hmm
  -- (4) ‖(B̂ᵀB̂ − I) − Ĝ‖_F ≤ e_G
  have hE0 : 0 ≤ eBv := (frob_nonneg _).trans hE
  have hβ0 : 0 ≤ M.betaF A X := (frob_nonneg _).trans hβ
  -- (5) the quadratic form of (AX)ᵀ(AX) − I
  have hquad : ∀ v, (1 - ηv) * (v ⬝ᵥ v) ≤ ((A * X) *ᵥ v) ⬝ᵥ ((A * X) *ᵥ v) := by
    intro v
    set E := A * X - Bh
    set D := Bhᵀ * Bh - 1 - Gh
    have hBv : (A * X) *ᵥ v = Bh *ᵥ v + E *ᵥ v := by simp [E, sub_mulVec]
    have hvv := dot_self_nonneg v
    have hexp : ((A * X) *ᵥ v) ⬝ᵥ ((A * X) *ᵥ v) =
        v ⬝ᵥ (Gh *ᵥ v) + v ⬝ᵥ (D *ᵥ v) + v ⬝ᵥ v + 2 * ((Bh *ᵥ v) ⬝ᵥ (E *ᵥ v)) +
          (E *ᵥ v) ⬝ᵥ (E *ᵥ v) := by
      have hq := quad_eq Bh v
      have hsplit : v ⬝ᵥ ((Bhᵀ * Bh - 1) *ᵥ v) = v ⬝ᵥ (Gh *ᵥ v) + v ⬝ᵥ (D *ᵥ v) := by
        rw [← dotProduct_add, ← add_mulVec]; simp [D]
      rw [hBv]
      simp only [dotProduct_add, add_dotProduct]
      rw [dotProduct_comm (E *ᵥ v) (Bh *ᵥ v)]
      linarith
    have hG' : |v ⬝ᵥ (Gh *ᵥ v)| ≤ M.gF A X * (v ⬝ᵥ v) :=
      (abs_quad_le Gh v).trans (mul_le_mul_of_nonneg_right hg hvv)
    have hD' : |v ⬝ᵥ (D *ᵥ v)| ≤ eGv * (v ⬝ᵥ v) :=
      (abs_quad_le D v).trans (mul_le_mul_of_nonneg_right hD hvv)
    have hcross : |(Bh *ᵥ v) ⬝ᵥ (E *ᵥ v)| ≤ M.betaF A X * eBv * (v ⬝ᵥ v) := by
      have h1 := abs_dot_le (Bh *ᵥ v) (E *ᵥ v)
      have h2 : vn (Bh *ᵥ v) ≤ M.betaF A X * vn v :=
        (vn_mulVec_le Bh v).trans (mul_le_mul_of_nonneg_right hβ (vn_nonneg v))
      have h3 : vn (E *ᵥ v) ≤ eBv * vn v :=
        (vn_mulVec_le E v).trans (mul_le_mul_of_nonneg_right hE (vn_nonneg v))
      have h4 := mul_le_mul h2 h3 (vn_nonneg _) (mul_nonneg hβ0 (vn_nonneg v))
      rw [← vn_sq]; nlinarith
    have hEE : (E *ᵥ v) ⬝ᵥ (E *ᵥ v) ≤ eBv * eBv * (v ⬝ᵥ v) := by
      have h3 : vn (E *ᵥ v) ≤ eBv * vn v :=
        (vn_mulVec_le E v).trans (mul_le_mul_of_nonneg_right hE (vn_nonneg v))
      have := pow_le_pow_left₀ (vn_nonneg _) h3 2
      rw [vn_sq, mul_pow, vn_sq] at this; nlinarith
    have hEE0 := dot_self_nonneg (E *ᵥ v)
    rw [hexp]
    have := mul_le_mul_of_nonneg_right hηsum hvv
    nlinarith [neg_abs_le (v ⬝ᵥ (Gh *ᵥ v)), neg_abs_le (v ⬝ᵥ (D *ᵥ v)),
      neg_abs_le ((Bh *ᵥ v) ⬝ᵥ (E *ᵥ v))]
  -- (6) ‖X̂ v‖ ≤ ξ_hi‖v‖
  have hxi : ∀ v, vn (X *ᵥ v) ≤ M.xiHi X * vn v := M.vn_X_le_xiHi X hX hmm
  -- (7) coordinate Theorem S and the final rounding
  have hpos : 0 < 1 - ηv := by linarith
  have hXinj : Function.Injective (X *ᵥ ·) := by
    intro y₁ y₂ h
    have h0 : X *ᵥ (y₁ - y₂) = 0 := by simp only at h; rw [mulVec_sub, h, sub_self]
    have := hquad (y₁ - y₂)
    rw [← mulVec_mulVec, h0, mulVec_zero, dotProduct_zero] at this
    have hz : (y₁ - y₂) ⬝ᵥ (y₁ - y₂) = 0 := by nlinarith [dot_self_nonneg (y₁ - y₂)]
    have : vn (y₁ - y₂) = 0 := by rw [vn, hz, Real.sqrt_zero]
    exact sub_eq_zero.mp (vn_eq_zero.mp this)
  have hXu : IsUnit X := mulVec_injective_iff_isUnit.mp hXinj
  have hXdet : IsUnit X.det := (isUnit_iff_isUnit_det X).mp hXu
  set y := X⁻¹ *ᵥ w
  have hXy : X *ᵥ y = w := by simp [y, mulVec_mulVec, mul_nonsing_inv _ hXdet]
  have hxi0 : 0 ≤ M.xiHi X := by
    have := hxi 0; simp at this
    simp only [xiHi]
    exact le_min ((frob_nonneg X).trans hxiF)
      ((Real.sqrt_nonneg _).trans (M.sqrtUp_ge _))
  have hxipos : 0 < M.xiHi X := by
    rcases hxi0.eq_or_lt with h0 | h0
    · exfalso
      have : M.divDn (M.sqrtDn (M.subDn 1 ηv)) (M.xiHi X) ≤ 0 := by
        have := M.divDn_le (M.sqrtDn (M.subDn 1 (ηv))) (M.xiHi X)
        have hz : M.sqrtDn (M.subDn 1 (ηv)) / M.xiHi X = 0 := by rw [← h0, div_zero]
        linarith
      linarith
    · exact h0
  have hσ : M.divDn (M.sqrtDn (M.subDn 1 ηv)) (M.xiHi X) ≤ √(1 - ηv) / M.xiHi X := by
    refine (M.divDn_le _ _).trans (div_le_div_of_nonneg_right ?_ hxipos.le)
    exact (M.sqrtDn_le _).trans (Real.sqrt_le_sqrt (M.subDn_le _ _))
  have hAy : √(1 - ηv) * vn y ≤ vn (A *ᵥ w) := by
    rw [← hXy, mulVec_mulVec]
    have := hquad y
    rw [← vn_sq, ← vn_sq] at this
    have h1 : √(1 - ηv) * vn y = √((1 - ηv) * vn y ^ 2) := by
      rw [Real.sqrt_mul hpos.le, Real.sqrt_sq (vn_nonneg y)]
    rw [h1, ← Real.sqrt_sq (vn_nonneg ((A * X) *ᵥ y))]
    exact Real.sqrt_le_sqrt this
  have hwy : vn w ≤ M.xiHi X * vn y := hXy ▸ hxi y
  calc M.divDn (M.sqrtDn (M.subDn 1 ηv)) (M.xiHi X) * vn w ≤ √(1 - ηv) / M.xiHi X * vn w :=
        mul_le_mul_of_nonneg_right hσ (vn_nonneg w)
    _ ≤ √(1 - ηv) / M.xiHi X * (M.xiHi X * vn y) :=
        mul_le_mul_of_nonneg_left hwy (div_nonneg (Real.sqrt_nonneg _) hxipos.le)
    _ = √(1 - ηv) * vn y := by field_simp
    _ ≤ vn (A *ᵥ w) := hAy

/-- **9c. S-FP as implemented is sound** (`certify_sigma_min`; `sigma_body` at `RC.cpp:181-253` @
`a4a67e874`, and at `RC.cpp:191-269` @ `61aad73a5`, to which it transfers: module docstring): under
the `FpEnvGuard` preconditions and the no-overflow model, with finite double entries of `X̂` (no
hypothesis on `A`'s entries), term counts within `Γ`'s range (`m·m, n·m, n + 1 ≤ 2²⁶`, else the
code is undefined by `gamma_up` = NaN), and `α_F ≥ ‖A‖_F`: if the certificate is DEFINED
(`eta_hi < 1` and `sigma_lo > 0`, `RC.cpp:245-251` @ `a4a67e874`) then `σ_lo·‖w‖ ≤ ‖Aw‖` for every
`w`, i.e. `σ_lo ≤ σ_min(A)`. `m ≥ 1` is not a hypothesis (at `m = 0` the bound is trivial). Applies
only to executions with no floating-point overflow (`FpModel`, Scope); the theorem takes no
no-overflow argument. **Caveat — two overflow paths of the code still return a DEFINED certificate
and are NOT covered by this theorem**: (1) the second arm of `xi_hi = min(xi_F,
sqrt_up(‖X‖₁-bound ×up ‖X‖_∞-bound))` overflows to `+∞` while `xi_F` stays finite, so
`xi_hi = xi_F` — sound by monotonicity (`xi_F` alone is a valid bound, `frob_le_xiF`); (2) the final
`div_dn` overflows and returns `pred(+∞) = DBL_MAX` — sound by monotonicity (the true quotient
exceeds `DBL_MAX`), and the code at `61aad73a5` argues it cannot arise, since
`xi_hi ≥ sqrt_up(η) ≈ 2⁻⁵³⁷` (`RC.cpp:261-263` @ `61aad73a5`). Both are argued, not formalized.
Proved. -/
theorem certify_sigma_min_sound {n m : ℕ} (A : Matrix (Fin n) (Fin m) ℝ)
    (X : Matrix (Fin m) (Fin m) ℝ) (αF : ℝ) (hX : ∀ k l, M.rep (X k l)) (hmm : m * m ≤ 2 ^ 26) (hnm : n * m ≤ 2 ^ 26)
    (hn1 : n + 1 ≤ 2 ^ 26) (hαF : frob A ≤ αF)
    (hdef1 : M.etaHi A X αF < 1) (hdef2 : 0 < M.sigmaLo A X αF) (w : Fin m → ℝ) :
    M.sigmaLo A X αF * vn w ≤ vn (A *ᵥ w) := by
  have hE := M.frob_E_le_eB A X αF hX hmm hnm hαF
  have hD := M.frob_D_le_eG A X hmm hnm hn1
  have hβ : frob (M.bhat A X) ≤ M.betaF A X :=
    M.frob_le_nrm2Hi _ (fun i l => M.flSumFrom_rep _ _ M.rep_zero) hnm
  have hE0 : 0 ≤ M.eB X n αF := (frob_nonneg _).trans hE
  have hβ0 : 0 ≤ M.betaF A X := (frob_nonneg _).trans hβ
  have hηsum : M.gF A X + M.eG A X + 2 * M.betaF A X * M.eB X n αF + M.eB X n αF * M.eB X n αF ≤
      M.etaHi A X αF := by
    have h1 := M.addUp_ge (M.gF A X) (M.eG A X)
    have h2 := M.mulUp_ge 2 (M.betaF A X)
    have h3 := M.mulUp_ge (M.mulUp 2 (M.betaF A X)) (M.eB X n αF)
    have h4 := M.addUp_ge (M.addUp (M.gF A X) (M.eG A X))
      (M.mulUp (M.mulUp 2 (M.betaF A X)) (M.eB X n αF))
    have h5 := M.mulUp_ge (M.eB X n αF) (M.eB X n αF)
    have h6 := M.addUp_ge (M.addUp (M.addUp (M.gF A X) (M.eG A X))
      (M.mulUp (M.mulUp 2 (M.betaF A X)) (M.eB X n αF))) (M.mulUp (M.eB X n αF) (M.eB X n αF))
    have h7 : 2 * M.betaF A X * M.eB X n αF ≤ M.mulUp 2 (M.betaF A X) * M.eB X n αF :=
      mul_le_mul_of_nonneg_right h2 hE0
    simp only [etaHi]
    linarith
  exact M.sigma_core A X hX hmm hnm hE hD hηsum hdef1 hdef2 w

end FPModel

end QpKernelProofs

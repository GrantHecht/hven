import QpKernelProofs.FpModel

/-!
# The floating-point layer: sequential sums and the bulk kernels BK-DOT, BK-NRM, BK-ABS

The code's sums are plain `s += q` loops started from `s = 0.0` (`FO.cpp:165-188`,
`rank_certificate.cpp` throughout), modelled by `flSumFrom 0`. The first addition `0 + q` is exact
(`fl_exact`), which is why `N` terms cost `Γ(N)` and not `Γ(N + 1)`.

Two kinds of error lemmas:
* one-sided, for sums of NON-NEGATIVE terms (sums of squares, sums of absolute values):
  `flSum_lower`, `flSum_upper`, with a per-term factor so exactly-added terms lose nothing;
* two-sided, for signed dot products: `flSum_abs` (`|ŝ − Σp| ≤ θ_K Σ|p| + (1 + θ_K) Σe`,
  `θ_K = (1 + u)^K − 1 ≤ γ_K`).
-/

namespace QpKernelProofs

namespace FPModel

variable (M : FPModel)

/-- The sequential sum `s ← fl(s + q)` over a list (the code's `s += q` loop). -/
noncomputable def flSumFrom : ℝ → List ℝ → ℝ
  | s, [] => s
  | s, q :: qs => flSumFrom (M.fl (s + q)) qs

@[simp] theorem flSumFrom_nil (s : ℝ) : M.flSumFrom s [] = s := rfl
@[simp] theorem flSumFrom_cons (s q : ℝ) (qs : List ℝ) :
    M.flSumFrom s (q :: qs) = M.flSumFrom (M.fl (s + q)) qs := rfl

theorem flSumFrom_rep (qs : List ℝ) : ∀ s : ℝ, M.rep s → M.rep (M.flSumFrom s qs) := by
  induction qs with
  | nil => intro s hs; exact hs
  | cons q qs ih => intro s _; exact ih _ (M.fl_rep _)

theorem flSumFrom_nonneg_aux (qs : List ℝ) (hq : ∀ q ∈ qs, 0 ≤ q) :
    ∀ s : ℝ, 0 ≤ s → 0 ≤ M.flSumFrom s qs := by
  induction qs with
  | nil => intro s hs; exact hs
  | cons q qs ih =>
    intro s hs
    exact ih (fun x hx => hq x (List.mem_cons_of_mem _ hx)) _
      (M.fl_nonneg_of_nonneg _ (by linarith [hq q (List.mem_cons_self ..)]))

/-- A sum of non-negative doubles is non-negative. -/
theorem flSumFrom_nonneg_of (qs : List ℝ) (hq : ∀ q ∈ qs, 0 ≤ q) : 0 ≤ M.flSumFrom 0 qs :=
  M.flSumFrom_nonneg_aux qs hq 0 le_rfl

/-- The first addition `fl(0 + q)` of a loop started at `0.0` is exact. -/
theorem flSumFrom_zero_cons (q : ℝ) (hq : M.rep q) (qs : List ℝ) :
    M.flSumFrom 0 (q :: qs) = M.flSumFrom q qs := by
  simp [M.fl_exact q hq]

/-! ### One-sided bounds for non-negative terms -/

/-- A term `(p, q, c, e)`: exact value `p ≥ 0`, computed double `q ≥ 0`, and `c·p − e ≤ q`. -/
def LowTerm (t : ℝ × ℝ × ℝ × ℝ) : Prop :=
  M.rep t.2.1 ∧ 0 ≤ t.1 ∧ 0 ≤ t.2.1 ∧ 0 ≤ t.2.2.1 ∧ 0 ≤ t.2.2.2 ∧
    t.2.2.1 * t.1 - t.2.2.2 ≤ t.2.1

theorem flSum_lower_aux : ∀ (L : List (ℝ × ℝ × ℝ × ℝ)) (j : ℕ) (s A E : ℝ),
    1 ≤ j → M.rep s → 0 ≤ s → (1 - M.u) ^ (j - 1) * A - E ≤ s → 0 ≤ A → 0 ≤ E →
    (∀ t ∈ L, M.LowTerm t) →
    (1 - M.u) ^ (j + L.length - 1) * (A + (L.map fun t => t.2.2.1 * t.1).sum) -
        (E + (L.map fun t => t.2.2.2).sum) ≤ M.flSumFrom s (L.map fun t => t.2.1) := by
  intro L
  induction L with
  | nil => intro j s A E _ _ _ h _ _ _; simpa using h
  | cons t L ih =>
    intro j s A E hj hrep hs0 hs hA hE hL
    obtain ⟨hqr, hp0, hq0, hc0, he0, hq⟩ := hL t (List.mem_cons_self ..)
    have hu := M.u_pos
    have hu1 : M.u ≤ 1 := (M.u_le_pow (j := 1) (by norm_num)).trans (by norm_num)
    -- s' = fl(s + q) ≥ (1 − u)(s + q)
    have hstep : (1 - M.u) * (s + t.2.1) ≤ M.fl (s + t.2.1) := by
      have := M.fl_add_err s t.2.1 hrep hqr
      rw [abs_of_nonneg (by linarith : 0 ≤ s + t.2.1)] at this
      linarith [(abs_le.mp this).1]
    have hpow : (1 - M.u) ^ (j + 1 - 1) = (1 - M.u) * (1 - M.u) ^ (j - 1) := by
      rw [show j + 1 - 1 = (j - 1) + 1 by omega, pow_succ]; ring
    have hpow_le : (1 - M.u) ^ (j + 1 - 1) ≤ 1 := pow_le_one₀ (by linarith) (by linarith)
    have hpow0 : 0 ≤ (1 - M.u) ^ (j + 1 - 1) := pow_nonneg (by linarith) _
    have hnew : (1 - M.u) ^ (j + 1 - 1) * (A + t.2.2.1 * t.1) - (E + t.2.2.2) ≤
        M.fl (s + t.2.1) := by
      refine le_trans ?_ hstep
      rw [hpow]
      have hpj : (1 - M.u) ^ (j - 1) ≤ 1 := pow_le_one₀ (by linarith) (by linarith)
      have hpj0 : 0 ≤ (1 - M.u) ^ (j - 1) := pow_nonneg (by linarith) _
      have h1 : (1 - M.u) * ((1 - M.u) ^ (j - 1) * (t.2.2.1 * t.1)) ≤ (1 - M.u) * t.2.2.1 * t.1 := by
        have : (1 - M.u) ^ (j - 1) * (t.2.2.1 * t.1) ≤ 1 * (t.2.2.1 * t.1) :=
          mul_le_mul_of_nonneg_right hpj (mul_nonneg hc0 hp0)
        nlinarith
      have h2 : (1 - M.u) * (E + t.2.2.2) ≤ E + t.2.2.2 := by nlinarith
      nlinarith
    have := ih (j + 1) (M.fl (s + t.2.1)) (A + t.2.2.1 * t.1) (E + t.2.2.2) (by omega)
      (M.fl_rep _) (M.fl_nonneg_of_nonneg _ (by linarith)) hnew
      (by have := mul_nonneg hc0 hp0; linarith) (by linarith)
      (fun x hx => hL x (List.mem_cons_of_mem _ hx))
    simp only [List.map_cons, List.sum_cons, List.length_cons, flSumFrom_cons] at this ⊢
    have e1 : j + 1 + L.length - 1 = j + (L.length + 1) - 1 := by omega
    rw [e1] at this
    linarith

/-- **Lower bound for a sum of non-negative terms**: with `K` terms,
`ŝ ≥ (1 − u)^{K−1} Σ c·p − Σ e` (the first addition is exact). -/
theorem flSum_lower (L : List (ℝ × ℝ × ℝ × ℝ)) (hL : ∀ t ∈ L, M.LowTerm t) :
    (1 - M.u) ^ (L.length - 1) * (L.map fun t => t.2.2.1 * t.1).sum -
        (L.map fun t => t.2.2.2).sum ≤ M.flSumFrom 0 (L.map fun t => t.2.1) := by
  cases L with
  | nil => simp
  | cons t L =>
    obtain ⟨hqr, hp0, hq0, hc0, he0, hq⟩ := hL t (List.mem_cons_self ..)
    simp only [List.map_cons]
    rw [M.flSumFrom_zero_cons _ hqr]
    have := M.flSum_lower_aux L 1 t.2.1 (t.2.2.1 * t.1) t.2.2.2 le_rfl hqr hq0
      (by simpa using hq) (mul_nonneg hc0 hp0) he0 (fun x hx => hL x (List.mem_cons_of_mem _ hx))
    simp only [List.sum_cons, List.length_cons] at this ⊢
    rw [show 1 + L.length - 1 = L.length + 1 - 1 by omega] at this
    linarith

/-- A term for the upper bound: `0 ≤ q ≤ c·p + e`. -/
def UpTerm (t : ℝ × ℝ × ℝ × ℝ) : Prop :=
  M.rep t.2.1 ∧ 0 ≤ t.1 ∧ 0 ≤ t.2.1 ∧ 0 ≤ t.2.2.1 ∧ 0 ≤ t.2.2.2 ∧
    t.2.1 ≤ t.2.2.1 * t.1 + t.2.2.2

theorem flSum_upper_aux : ∀ (L : List (ℝ × ℝ × ℝ × ℝ)) (j : ℕ) (s A : ℝ),
    1 ≤ j → M.rep s → 0 ≤ s → s ≤ (1 + M.u) ^ (j - 1) * A →
    (∀ t ∈ L, M.UpTerm t) →
    M.flSumFrom s (L.map fun t => t.2.1) ≤
      (1 + M.u) ^ (j + L.length - 1) *
        (A + (L.map fun t => t.2.2.1 * t.1 + t.2.2.2).sum) := by
  intro L
  induction L with
  | nil => intro j s A _ _ _ h _; simpa using h
  | cons t L ih =>
    intro j s A hj hrep hs0 hs hL
    obtain ⟨hqr, hp0, hq0, hc0, he0, hq⟩ := hL t (List.mem_cons_self ..)
    have hu := M.u_pos
    have hstep : M.fl (s + t.2.1) ≤ (1 + M.u) * (s + t.2.1) := by
      have := M.fl_add_err s t.2.1 hrep hqr
      rw [abs_of_nonneg (by linarith : 0 ≤ s + t.2.1)] at this
      linarith [(abs_le.mp this).2]
    have hpow : (1 + M.u) ^ (j + 1 - 1) = (1 + M.u) * (1 + M.u) ^ (j - 1) := by
      rw [show j + 1 - 1 = (j - 1) + 1 by omega, pow_succ]; ring
    have hpj : 1 ≤ (1 + M.u) ^ (j - 1) := one_le_pow₀ (by linarith)
    have hnew : M.fl (s + t.2.1) ≤ (1 + M.u) ^ (j + 1 - 1) * (A + (t.2.2.1 * t.1 + t.2.2.2)) := by
      refine hstep.trans ?_
      rw [hpow]
      have : t.2.1 ≤ (1 + M.u) ^ (j - 1) * (t.2.2.1 * t.1 + t.2.2.2) := by
        have h0 : 0 ≤ t.2.2.1 * t.1 + t.2.2.2 := by have := mul_nonneg hc0 hp0; linarith
        nlinarith
      nlinarith
    have := ih (j + 1) (M.fl (s + t.2.1)) (A + (t.2.2.1 * t.1 + t.2.2.2)) (by omega)
      (M.fl_rep _) (M.fl_nonneg_of_nonneg _ (by linarith)) hnew
      (fun x hx => hL x (List.mem_cons_of_mem _ hx))
    simp only [List.map_cons, List.sum_cons, List.length_cons, flSumFrom_cons] at this ⊢
    have e1 : j + 1 + L.length - 1 = j + (L.length + 1) - 1 := by omega
    rw [e1] at this
    linarith

/-- **Upper bound for a sum of non-negative terms**: `ŝ ≤ (1 + u)^{K−1} Σ (c·p + e)`. -/
theorem flSum_upper (L : List (ℝ × ℝ × ℝ × ℝ)) (hL : ∀ t ∈ L, M.UpTerm t) :
    M.flSumFrom 0 (L.map fun t => t.2.1) ≤
      (1 + M.u) ^ (L.length - 1) * (L.map fun t => t.2.2.1 * t.1 + t.2.2.2).sum := by
  cases L with
  | nil => simp
  | cons t L =>
    obtain ⟨hqr, hp0, hq0, hc0, he0, hq⟩ := hL t (List.mem_cons_self ..)
    simp only [List.map_cons]
    rw [M.flSumFrom_zero_cons _ hqr]
    have := M.flSum_upper_aux L 1 t.2.1 (t.2.2.1 * t.1 + t.2.2.2) le_rfl hqr hq0
      (by simpa using hq) (fun x hx => hL x (List.mem_cons_of_mem _ hx))
    simp only [List.sum_cons, List.length_cons] at this ⊢
    rw [show 1 + L.length - 1 = L.length + 1 - 1 by omega] at this
    exact this

end FPModel

end QpKernelProofs

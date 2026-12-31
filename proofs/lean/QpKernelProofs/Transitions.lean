import QpKernelProofs.VecNorm
import QpKernelProofs.InertiaStationarity

/-!
# T-R2 r4: the phase-2 state machine's proved transitions (exact statements)

Design document "T-R2 r4: the phase-2 state machine — classical default, proved transitions, honest
termination" (cited **T-R2 §n**), round 4. Papers cited by number only: Murtagh & Saunders, Math.
Programming 14 (1978) (**MS78**), §3.3.2 and eq. (22); Rump, BIT 46 (2006) (**Rump06**), Theorem 2.3,
Remark 2, Corollary 2.4.

* §5.2 Theorem APP (the 2×2 quadratic-form bound): `theoremAPP`, `theoremAPP_pos_iff`.
* §5.2 Theorem CONG and the mode-A swap via MS78 (22), with `λ′ = λ/(1 + ‖y + e_q‖)²`:
  `track_cong`, `ms22_basic_value`, `ms22_inverse`, `ms22_coord`, `swap_sigma_min`, `swap_lambda`.
* §3 Lemma ADD-K (add while a direction is carried): `add_k_vanish`, `add_k_general`.
* §3 Lemma RM (release-move with an independent blocker): `release_move`.
* §3 invariant I5 (temporaries leave only by THAW/THAW-APPEND): `temporaries_only_leave_by_thaw`.
* §5.1 PD-R, the exact core of the derivation from Rump06 Theorem 2.3: `pd_r_core`.
* §6 Theorem TERM-ND: the counting core (`term_nd_core`) and the arithmetic skeleton of the SWAP
  counterexample to TERM-ND as stated (the counterexample itself is independently checked, not a
  formal run) (`term_nd_swap_counterexample`).

Theorem MB (§7) is in `ModeB.lean`.
-/

namespace QpKernelProofs

open Matrix

set_option linter.unusedSectionVars false

/-! ### Theorem APP (T-R2 §5.2) -/

section APP

variable {k : Type*} [Fintype k]

/-- **Theorem APP** (T-R2 §5.2, coordinate form): if `yᵀM_Ry ≥ λ‖y‖²` and a vector is appended with
conjugacy defect `c` and curvature `κ`, then for all `(y, β)`:
`yᵀM_Ry + 2β yᵀc + β²κ ≥ λ′(‖y‖² + β²)`, `λ′ = ½(λ + κ − √((λ − κ)² + 4‖c‖²))`. TRUE.
Proved. -/
theorem theoremAPP (M : Matrix k k ℝ) {lam κ : ℝ} (hM : ∀ y, lam * (y ⬝ᵥ y) ≤ y ⬝ᵥ (M *ᵥ y))
    (c : k → ℝ) (y : k → ℝ) (β : ℝ) :
    (lam + κ - √((lam - κ) ^ 2 + 4 * (c ⬝ᵥ c))) / 2 * (y ⬝ᵥ y + β ^ 2) ≤
      y ⬝ᵥ (M *ᵥ y) + 2 * β * (y ⬝ᵥ c) + β ^ 2 * κ := by
  set C := vn c
  set p := vn y
  set D := (lam - κ) ^ 2 + 4 * (c ⬝ᵥ c)
  have hC2 : C ^ 2 = c ⬝ᵥ c := vn_sq c
  have hp2 : p ^ 2 = y ⬝ᵥ y := vn_sq y
  have hC0 : 0 ≤ C := vn_nonneg c
  have hp0 : 0 ≤ p := vn_nonneg y
  have hD : 0 ≤ D := by have := dot_self_nonneg c; simp only [D]; positivity
  set sD := √D
  have hsD2 : sD ^ 2 = D := Real.sq_sqrt hD
  have hsD0 : 0 ≤ sD := Real.sqrt_nonneg _
  have hsD_ge : |lam - κ| ≤ sD := by
    rw [← Real.sqrt_sq_eq_abs]
    exact Real.sqrt_le_sqrt (by simp only [D]; nlinarith [dot_self_nonneg c])
  have hcross : -(2 * |β| * p * C) ≤ 2 * β * (y ⬝ᵥ c) := by
    have := abs_dot_le y c
    have h2 : |2 * β * (y ⬝ᵥ c)| ≤ 2 * |β| * p * C := by
      rw [abs_mul, abs_mul, abs_two]
      calc 2 * |β| * |y ⬝ᵥ c| ≤ 2 * |β| * (p * C) := by gcongr
        _ = 2 * |β| * p * C := by ring
    linarith [neg_abs_le (2 * β * (y ⬝ᵥ c))]
  -- a = λ − λ′, b = κ − λ′, ab = C²
  set a := (lam - κ + sD) / 2
  set b := (κ - lam + sD) / 2
  have ha : 0 ≤ a := by have := neg_abs_le (lam - κ); simp only [a]; linarith
  have hb : 0 ≤ b := by have := le_abs_self (lam - κ); simp only [b]; linarith
  have hab : a * b = C ^ 2 := by
    simp only [a, b]; rw [hC2]
    have : (lam - κ + sD) / 2 * ((κ - lam + sD) / 2) = (sD ^ 2 - (lam - κ) ^ 2) / 4 := by ring
    rw [this, hsD2]; ring
  set q := |β|
  have hq2 : q ^ 2 = β ^ 2 := sq_abs β
  have hq0 : 0 ≤ q := abs_nonneg β
  -- a p² − 2 C p q + b q² ≥ 0
  have hquad : 0 ≤ a * p ^ 2 - 2 * C * p * q + b * q ^ 2 := by
    rcases ha.eq_or_lt with h0 | h0
    · have : C = 0 := by
        have : C ^ 2 = 0 := by rw [← hab, ← h0, zero_mul]
        exact pow_eq_zero_iff (n := 2) (by norm_num) |>.mp this
      rw [← h0, this]; nlinarith
    · have : 0 ≤ a * (a * p ^ 2 - 2 * C * p * q + b * q ^ 2) := by
        have e : a * (a * p ^ 2 - 2 * C * p * q + b * q ^ 2) = (a * p - C * q) ^ 2 := by
          have : a * b * q ^ 2 = C ^ 2 * q ^ 2 := by rw [hab]
          nlinarith [this]
        rw [e]; positivity
      exact (mul_nonneg_iff_of_pos_left h0).mp this
  have hlam : (lam + κ - sD) / 2 = lam - a := by simp only [a]; ring
  have hlam' : (lam + κ - sD) / 2 = κ - b := by simp only [b]; ring
  have hMy := hM y
  rw [← hp2] at hMy ⊢
  rw [← hq2]
  have : (lam + κ - sD) / 2 * (p ^ 2 + q ^ 2) = lam * p ^ 2 + κ * q ^ 2 -
      (a * p ^ 2 + b * q ^ 2) := by
    have e1 : (lam + κ - sD) / 2 * p ^ 2 = (lam - a) * p ^ 2 := by rw [hlam]
    have e2 : (lam + κ - sD) / 2 * q ^ 2 = (κ - b) * q ^ 2 := by rw [hlam']
    linear_combination e1 + e2
  rw [this]
  nlinarith [hcross, hquad]

/-- **Theorem APP, positivity** (T-R2 §5.2): for `λ > 0`, `λ′ > 0` iff `λκ > ‖c‖²`. -/
theorem theoremAPP_pos_iff {lam κ : ℝ} (hlam : 0 < lam) (c : k → ℝ) :
    0 < (lam + κ - √((lam - κ) ^ 2 + 4 * (c ⬝ᵥ c))) / 2 ↔ c ⬝ᵥ c < lam * κ := by
  have hc := dot_self_nonneg c
  have hD : 0 ≤ (lam - κ) ^ 2 + 4 * (c ⬝ᵥ c) := by positivity
  rw [div_pos_iff_of_pos_right two_pos, sub_pos]
  constructor
  · intro h
    have h0 : 0 ≤ lam + κ := (Real.sqrt_nonneg _).trans h.le
    have := (Real.sqrt_lt' (by linarith [Real.sqrt_nonneg ((lam - κ) ^ 2 + 4 * (c ⬝ᵥ c))])).mp h
    nlinarith
  · intro h
    have hκ : 0 < κ := by
      by_contra hk; push Not at hk; nlinarith [mul_nonpos_of_nonneg_of_nonpos hlam.le hk]
    rw [Real.sqrt_lt' (by linarith)]
    nlinarith

end APP

/-! ### Theorem CONG and the mode-A swap (T-R2 §5.2; MS78 §3.3.2, eq. (22)) -/

section CONG

variable {k : Type*} [Fintype k] [DecidableEq k]

/-- **Theorem CONG** (T-R2 §5.2): if `yᵀMy ≥ λ‖y‖²` (`λ ≥ 0`) and `σ ≤ σ_min(G)`, then
`M′ = GᵀMG ≥ λσ²`. -/
theorem track_cong (M G : Matrix k k ℝ) {lam σ : ℝ} (hlam : 0 ≤ lam) (hσ : 0 ≤ σ)
    (hM : ∀ y, lam * (y ⬝ᵥ y) ≤ y ⬝ᵥ (M *ᵥ y)) (hG : ∀ y, σ * vn y ≤ vn (G *ᵥ y)) (y : k → ℝ) :
    lam * σ ^ 2 * (y ⬝ᵥ y) ≤ y ⬝ᵥ ((Gᵀ * M * G) *ᵥ y) := by
  have e : y ⬝ᵥ ((Gᵀ * M * G) *ᵥ y) = (G *ᵥ y) ⬝ᵥ (M *ᵥ (G *ᵥ y)) := by
    rw [← mulVec_mulVec, ← mulVec_mulVec, dotProduct_mulVec, vecMul_transpose]
  rw [e]
  have h1 := hM (G *ᵥ y)
  have h2 := pow_le_pow_left₀ (mul_nonneg hσ (vn_nonneg y)) (hG y) 2
  rw [mul_pow, vn_sq, vn_sq] at h2
  nlinarith [mul_le_mul_of_nonneg_left h2 hlam]

/-- MS78 §3.3.2: the value of the `p`-th basic variable of the null-space vector `Z x_S`
(`Z = [−B⁻¹S; I]`) is `−yᵀx_S`, with `Bᵀπ_p = e_p`, `y = Sᵀπ_p`. This is what makes the new
superbasic coordinates "`x` with entry `q` replaced by `−yᵀx`". -/
theorem ms22_basic_value {m : Type*} [Fintype m] [DecidableEq m] (B : Matrix m m ℝ)
    (S : Matrix m k ℝ) (p : m) (x : k → ℝ) :
    (-(B⁻¹ * S) *ᵥ x) p = -((Sᵀ *ᵥ (B⁻¹ᵀ *ᵥ Pi.single p 1)) ⬝ᵥ x) := by
  rw [neg_mulVec, Pi.neg_apply, neg_inj, ← mulVec_mulVec, mulVec_transpose, ← dotProduct_mulVec,
    mulVec_transpose, ← dotProduct_mulVec]
  simp

/-- MS78 (22): `v = −(y + e_q)/y_q`. -/
noncomputable def msV (y : k → ℝ) (q : k) : k → ℝ := fun j => -(y j + if j = q then 1 else 0) / y q

/-- MS78 (22): `G = I + e_q vᵀ`. -/
noncomputable def msG (y : k → ℝ) (q : k) : Matrix k k ℝ :=
  Matrix.of fun i j => (if i = j then 1 else 0) + if i = q then msV y q j else 0

/-- T-R2 §5.2: `G⁻¹ = I − e_q(y + e_q)ᵀ` (Sherman–Morrison with `1 + v_q = −1/y_q`). -/
def msGinv (y : k → ℝ) (q : k) : Matrix k k ℝ :=
  Matrix.of fun i j => (if i = j then 1 else 0) - if i = q then y j + (if j = q then 1 else 0) else 0

/-- **MS78 (22) inverse** (T-R2 §5.2): for `y_q ≠ 0`, `G·G⁻¹ = G⁻¹·G = I` with the stated
`G⁻¹`. Proved. -/
theorem ms22_inverse (y : k → ℝ) (q : k) (hq : y q ≠ 0) :
    msG y q * msGinv y q = 1 ∧ msGinv y q * msG y q = 1 := by
  constructor
  · ext i j
    rw [Matrix.mul_apply, Matrix.one_apply]
    by_cases hi : i = q
    · subst hi
      simp only [msG, msGinv, Matrix.of_apply, add_mul, Finset.sum_add_distrib, ite_mul, one_mul,
        zero_mul, Finset.sum_ite_eq, Finset.mem_univ, ite_true]
      simp only [mul_sub, mul_ite, mul_zero, Finset.sum_sub_distrib, Finset.sum_ite_eq',
        Finset.mem_univ, ite_true]
      simp only [msV]
      by_cases hj : j = i <;> simp [hj, Ne.symm] <;> field_simp <;> ring
    · rw [Finset.sum_eq_single i]
      · simp [msG, msGinv, hi]
      · intro l _ hl; simp [msG, hi, Ne.symm hl]
      · simp
  · ext i j
    rw [Matrix.mul_apply, Matrix.one_apply]
    by_cases hi : i = q
    · subst hi
      simp only [msG, msGinv, Matrix.of_apply, sub_mul, Finset.sum_sub_distrib, ite_mul, one_mul,
        zero_mul, Finset.sum_ite_eq, Finset.mem_univ, ite_true]
      simp only [mul_add, mul_ite, mul_one, mul_zero, Finset.sum_add_distrib, Finset.sum_ite_eq',
        Finset.mem_univ, ite_true]
      simp only [msV]
      by_cases hj : j = i <;> simp [hj] <;> field_simp <;> ring
    · rw [Finset.sum_eq_single i]
      · simp [msG, msGinv, hi]
      · intro l _ hl; simp [msGinv, hi, Ne.symm hl]
      · simp

/-- **MS78 (22) in coordinates** (T-R2 §5.2): `G⁻¹x` is `x` with entry `q` replaced by `−yᵀx` — the
new superbasic coordinates of the same null-space vector — so `Z̄ = ZG`. -/
theorem ms22_coord (y : k → ℝ) (q : k) (x : k → ℝ) :
    msGinv y q *ᵥ x = Function.update x q (-(y ⬝ᵥ x)) := by
  ext i
  simp only [msGinv, mulVec, dotProduct, Matrix.of_apply, sub_mul, Finset.sum_sub_distrib,
    ite_mul, one_mul, zero_mul, Finset.sum_ite_eq, Finset.mem_univ, ite_true]
  by_cases hi : i = q
  · subst hi
    simp only [ite_true, Function.update_self, add_mul, Finset.sum_add_distrib, Finset.sum_ite_eq',
      Finset.mem_univ, ite_true, ite_mul, one_mul, zero_mul]
    ring
  · simp [hi]

/-- `‖G⁻¹w‖ ≤ (1 + ‖y + e_q‖)‖w‖`. -/
theorem msGinv_norm_le (y : k → ℝ) (q : k) (w : k → ℝ) :
    vn (msGinv y q *ᵥ w) ≤ (1 + vn (y + Pi.single q 1)) * vn w := by
  have e : msGinv y q *ᵥ w = w - ((y + Pi.single q 1) ⬝ᵥ w) • Pi.single q 1 := by
    rw [ms22_coord]
    ext i
    by_cases hi : i = q
    · subst hi
      simp [dotProduct, add_mul, Finset.sum_add_distrib, Pi.single_apply]
    · simp [hi]
  rw [e]
  refine (vn_sub_le _ _).trans ?_
  rw [vn_smul, vn_single, mul_one]
  have := abs_dot_le (y + Pi.single q 1) w
  linarith

/-- **The swap's `σ_min` bound** (T-R2 §5.2): `σ_min(G) ≥ 1/(1 + ‖y + e_q‖)`. -/
theorem swap_sigma_min (y : k → ℝ) (q : k) (hq : y q ≠ 0) (x : k → ℝ) :
    1 / (1 + vn (y + Pi.single q 1)) * vn x ≤ vn (msG y q *ᵥ x) := by
  have h := msGinv_norm_le y q (msG y q *ᵥ x)
  rw [mulVec_mulVec, (ms22_inverse y q hq).2, one_mulVec] at h
  have hpos : 0 < 1 + vn (y + Pi.single q 1) := by linarith [vn_nonneg (y + Pi.single q 1)]
  rw [div_mul_eq_mul_div, one_mul, div_le_iff₀ hpos]
  linarith

/-- **The mode-A swap bound, `λ′ = λ/(1 + ‖y + e_q‖)²`** (T-R2 §5.2): if `M ≥ λ ≥ 0` in the old
superbasic coordinates, then `M′ = GᵀMG ≥ λ/(1 + ‖y + e_q‖)²` in the new ones. TRUE as written.
Proved. -/
theorem swap_lambda (M : Matrix k k ℝ) {lam : ℝ} (hlam : 0 ≤ lam)
    (hM : ∀ v, lam * (v ⬝ᵥ v) ≤ v ⬝ᵥ (M *ᵥ v)) (y : k → ℝ) (q : k) (hq : y q ≠ 0) (x : k → ℝ) :
    lam / (1 + vn (y + Pi.single q 1)) ^ 2 * (x ⬝ᵥ x) ≤
      x ⬝ᵥ (((msG y q)ᵀ * M * msG y q) *ᵥ x) := by
  have hpos : 0 < 1 + vn (y + Pi.single q 1) := by linarith [vn_nonneg (y + Pi.single q 1)]
  have := track_cong M (msG y q) hlam (by positivity) hM (swap_sigma_min y q hq) x
  calc lam / (1 + vn (y + Pi.single q 1)) ^ 2 * (x ⬝ᵥ x)
      = lam * (1 / (1 + vn (y + Pi.single q 1))) ^ 2 * (x ⬝ᵥ x) := by field_simp
    _ ≤ _ := this

end CONG

/-! ### Lemma ADD-K (T-R2 §3) -/

section ADDK

variable {V : Type*} [NormedAddCommGroup V] [InnerProductSpace ℝ V] [FiniteDimensional ℝ V]

open scoped RealInnerProductSpace

/-- The hyperplane `a^⊥`. -/
noncomputable def perp (a : V) : Submodule ℝ V := LinearMap.ker (innerₗ V a)

theorem mem_perp {a v : V} : v ∈ perp a ↔ ⟪a, v⟫ = 0 := by
  simp [perp, innerₗ_apply_apply]

/-- **Lemma ADD-K, first case** (T-R2 §3): in state K with `F = R ⊕ span(d)`, adding a row `a` that
is independent of the rows defining `F` (`a` does not vanish on `F`) but vanishes on `R` gives
`F′ = F ∩ a^⊥ = R` (state P, `λ` kept). Proved. -/
theorem add_k_vanish {R : Submodule ℝ V} {d a : V}
    (hR : ∀ r ∈ R, ⟪a, r⟫ = 0) (hindep : ∃ f ∈ R ⊔ Submodule.span ℝ {d}, ⟪a, f⟫ ≠ 0) :
    (R ⊔ Submodule.span ℝ {d}) ⊓ perp a = R := by
  obtain ⟨f, hf, hfa⟩ := hindep
  have had : ⟪a, d⟫ ≠ 0 := by
    obtain ⟨r, hr, w, hw, rfl⟩ := Submodule.mem_sup.mp hf
    obtain ⟨t, rfl⟩ := Submodule.mem_span_singleton.mp hw
    intro h; apply hfa; rw [inner_add_right, hR r hr, inner_smul_right, h]; ring
  apply le_antisymm
  · intro x hx
    obtain ⟨hx1, hx2⟩ := Submodule.mem_inf.mp hx
    obtain ⟨r, hr, w, hw, rfl⟩ := Submodule.mem_sup.mp hx1
    obtain ⟨t, rfl⟩ := Submodule.mem_span_singleton.mp hw
    rw [mem_perp, inner_add_right, hR r hr, inner_smul_right, zero_add] at hx2
    have ht : t = 0 := by rcases mul_eq_zero.mp hx2 with h | h; exact h; exact absurd h had
    rw [ht, zero_smul, add_zero]; exact hr
  · intro r hr
    exact Submodule.mem_inf.mpr ⟨Submodule.mem_sup_left hr, mem_perp.mpr (hR r hr)⟩

/-- **Lemma ADD-K, second case** (T-R2 §3): if `aᵀr ≠ 0` for some `r ∈ R`, then with
`d′ = d − (aᵀd/aᵀr) r`: `d′ ∈ F′`, `d′ ∉ R′` (indeed `d′ ∉ R`), `F′ = R′ ⊕ span(d′)`,
`dim R′ = dim R − 1`, and `R′ ⊆ R` (so `H ≥ λ` on `R′`). Proved. -/
theorem add_k_general {R : Submodule ℝ V} {d a r : V} (hd : d ∉ R) (hr : r ∈ R)
    (har : ⟪a, r⟫ ≠ 0) :
    let d' := d - (⟪a, d⟫ / ⟪a, r⟫) • r
    d' ∈ (R ⊔ Submodule.span ℝ {d}) ⊓ perp a ∧ d' ∉ R ∧
      (R ⊔ Submodule.span ℝ {d}) ⊓ perp a = (R ⊓ perp a) ⊔ Submodule.span ℝ {d'} ∧
      Module.finrank ℝ (R ⊓ perp a : Submodule ℝ V) + 1 = Module.finrank ℝ R ∧
      R ⊓ perp a ≤ R := by
  intro d'
  have hd'a : ⟪a, d'⟫ = 0 := by
    simp only [d', inner_sub_right, inner_smul_right]; field_simp; ring
  have hd'F : d' ∈ R ⊔ Submodule.span ℝ {d} := by
    refine Submodule.sub_mem _ (Submodule.mem_sup_right (Submodule.mem_span_singleton_self d))
      (Submodule.smul_mem _ _ (Submodule.mem_sup_left hr))
  have hd'R : d' ∉ R := by
    intro h; apply hd
    have : d = d' + (⟪a, d⟫ / ⟪a, r⟫) • r := by simp [d']
    rw [this]; exact R.add_mem h (R.smul_mem _ hr)
  refine ⟨Submodule.mem_inf.mpr ⟨hd'F, mem_perp.mpr hd'a⟩, hd'R, ?_, ?_, inf_le_left⟩
  · apply le_antisymm
    · intro x hx
      obtain ⟨hx1, hx2⟩ := Submodule.mem_inf.mp hx
      obtain ⟨s, hs, w, hw, rfl⟩ := Submodule.mem_sup.mp hx1
      obtain ⟨t, rfl⟩ := Submodule.mem_span_singleton.mp hw
      -- s + t d = (s + t (aᵀd/aᵀr) r) + t d′
      have hsplit : s + t • d = (s + (t * (⟪a, d⟫ / ⟪a, r⟫)) • r) + t • d' := by
        simp only [d', smul_sub, smul_smul]; abel
      rw [hsplit]
      refine Submodule.add_mem_sup ?_ (Submodule.smul_mem _ _ (Submodule.mem_span_singleton_self _))
      refine Submodule.mem_inf.mpr ⟨R.add_mem hs (R.smul_mem _ hr), mem_perp.mpr ?_⟩
      have h0 := mem_perp.mp hx2
      rw [hsplit, inner_add_right, inner_smul_right, hd'a, mul_zero, add_zero] at h0
      exact h0
    · refine sup_le (inf_le_inf_right _ le_sup_left) ?_
      rw [Submodule.span_le, Set.singleton_subset_iff]
      exact Submodule.mem_inf.mpr ⟨hd'F, mem_perp.mpr hd'a⟩
  · -- R = (R ∩ a^⊥) ⊕ span(r)
    have hsup : (R ⊓ perp a) ⊔ Submodule.span ℝ {r} = R := by
      apply le_antisymm (sup_le inf_le_left (by
        rw [Submodule.span_le, Set.singleton_subset_iff]; exact hr))
      intro x hx
      have hsplit : x = (x - (⟪a, x⟫ / ⟪a, r⟫) • r) + (⟪a, x⟫ / ⟪a, r⟫) • r := by abel
      rw [hsplit]
      refine Submodule.add_mem_sup (Submodule.mem_inf.mpr ⟨R.sub_mem hx (R.smul_mem _ hr), ?_⟩)
        (Submodule.smul_mem _ _ (Submodule.mem_span_singleton_self _))
      rw [mem_perp, inner_sub_right, inner_smul_right]; field_simp; ring
    have hinf : (R ⊓ perp a) ⊓ Submodule.span ℝ {r} = ⊥ := by
      rw [eq_bot_iff]
      intro x hx
      obtain ⟨hx1, hxr⟩ := Submodule.mem_inf.mp hx
      obtain ⟨_, hxa⟩ := Submodule.mem_inf.mp hx1
      obtain ⟨t, rfl⟩ := Submodule.mem_span_singleton.mp hxr
      rw [mem_perp, inner_smul_right] at hxa
      rcases mul_eq_zero.mp hxa with h | h
      · rw [h, zero_smul]; exact Submodule.zero_mem _
      · exact absurd h har
    have hr0 : r ≠ 0 := by rintro rfl; simp at har
    have h1 := Submodule.finrank_sup_add_finrank_inf_eq (R ⊓ perp a) (Submodule.span ℝ {r})
    rw [hsup, hinf, finrank_bot, finrank_span_singleton hr0] at h1
    omega

end ADDK

/-! ### Lemma RM and invariant I5 (T-R2 §3) -/

section RM

variable {V : Type*} [NormedAddCommGroup V] [InnerProductSpace ℝ V] [FiniteDimensional ℝ V]
variable {ι : Type*} [DecidableEq ι]

open scoped RealInnerProductSpace

/-- **Lemma RM, held-row form** (T-R2 §3, release-move with an independent blocker): the document's
`A_W` is read as the full held row set `W ∪ T` (confirmed by T-R2 r5: the design note's section 0,
kept outside the repository). Rows `W ∪ T` hold at `x`; the
step `p` vanishes on every row of `(W ∪ T) ∖ J`, `J ⊆ W` the released set
(`A_{W∪T}p = Σ_{j∈J} v_j e_j`, FGM (3.2)); `x⁺ = x + αp`. Moving `J` from `W` to `T` with right-hand sides `a_jᵀx⁺` leaves the row set
`W ∪ T`, hence `F = null(A_{W∪T})` (and `R`, `σ_lo`, `λ`), unchanged, and `x⁺` satisfies every row of
the new `W ∪ T` with equality. Proved. -/
theorem release_move (a : ι → V) (b : ι → ℝ) (W T J : Finset ι) (hJ : J ⊆ W) (x p : V) (α : ℝ)
    (hx : ∀ i ∈ W ∪ T, ⟪a i, x⟫ = b i) (hp : ∀ i ∈ W ∪ T, i ∉ J → ⟪a i, p⟫ = 0) :
    let W' := W \ J
    let T' := T ∪ J
    let b' : ι → ℝ := fun i => if i ∈ J then ⟪a i, x + α • p⟫ else b i
    W' ∪ T' = W ∪ T ∧ rowNull a (W' ∪ T') = rowNull a (W ∪ T) ∧
      ∀ i ∈ W' ∪ T', ⟪a i, x + α • p⟫ = b' i := by
  intro W' T' b'
  have hset : W' ∪ T' = W ∪ T := by
    ext i; simp only [W', T', Finset.mem_union, Finset.mem_sdiff]
    constructor
    · rintro ((⟨h, _⟩) | h | h); exact Or.inl h; exact Or.inr h; exact Or.inl (hJ h)
    · rintro (h | h)
      · by_cases hi : i ∈ J; exact Or.inr (Or.inr hi); exact Or.inl ⟨h, hi⟩
      · exact Or.inr (Or.inl h)
  refine ⟨hset, by rw [hset], fun i hi => ?_⟩
  rw [hset] at hi
  by_cases hiJ : i ∈ J
  · simp [b', hiJ]
  · simp only [b', hiJ, ite_false]
    rw [inner_add_right, inner_smul_right, hp i hi hiJ, mul_zero, add_zero, hx i hi]

/-- The labels the transitions act on (T-R2 §3): working set `W` and temporaries `T`. -/
structure Labels (ι : Type*) where
  W : Finset ι
  T : Finset ι

/-- The transitions of T-R2 §3 (START excluded: it creates the initial labels). -/
inductive Trans (ι : Type*)
  | move | add (a : ι) | delete (s : ι) | thaw (τ : ι) | append | thawAppend (τ : ι) | swap
  | releaseMove (J : Finset ι) | escalate | reset

/-- The effect column of the T-R2 §3 table on `(W, T)`. -/
def Trans.effect : Trans ι → Labels ι → Labels ι
  | .move, s => s
  | .add a, s => ⟨insert a s.W, s.T⟩
  | .delete x, s => ⟨s.W.erase x, s.T⟩
  | .thaw τ, s => ⟨s.W, s.T.erase τ⟩
  | .append, s => s
  | .thawAppend τ, s => ⟨s.W, s.T.erase τ⟩
  | .swap, s => s
  | .releaseMove J, s => ⟨s.W \ J, s.T ∪ J⟩
  | .escalate, s => s
  | .reset, s => s

/-- **Invariant I5** (T-R2 §3, §10 item 4 `temporaries_only_leave_by_thaw`): a temporary row leaves
`T` only by THAW or THAW-APPEND. Proved. -/
theorem temporaries_only_leave_by_thaw (t : Trans ι) (s : Labels ι) {τ : ι} (hin : τ ∈ s.T)
    (hout : τ ∉ (t.effect s).T) : t = .thaw τ ∨ t = .thawAppend τ := by
  cases t with
  | move => exact absurd hin hout
  | add a => exact absurd hin hout
  | delete x => exact absurd hin hout
  | thaw τ' =>
    left
    have : τ = τ' := by
      by_contra h; exact hout (Finset.mem_erase.mpr ⟨h, hin⟩)
    rw [this]
  | append => exact absurd hin hout
  | thawAppend τ' =>
    right
    have : τ = τ' := by
      by_contra h; exact hout (Finset.mem_erase.mpr ⟨h, hin⟩)
    rw [this]
  | swap => exact absurd hin hout
  | releaseMove J => exact absurd (Finset.mem_union_left _ hin) hout
  | escalate => exact absurd hin hout
  | reset => exact absurd hin hout

end RM

/-! ### PD-R: the exact core of the derivation from Rump06 Theorem 2.3 (T-R2 §5.1) -/

section PDR

variable {n : Type*} [Fintype n] [DecidableEq n]

/-- **PD-R, exact core** (T-R2 §5.1, the "three-line" derivation; Rump06 Corollary 2.4 with a shift).
This is ONLY the exact algebra that follows once Rump's eigenvalue bound and the `Δ` monotonicity are
ASSUMED; it does not formalize Rump's floating-point Theorem 2.3 or Corollary 2.4.
Hypotheses: `Ã = M̂_s − diag(d)` with `d_i ≥ λ_t + c` (the shifted, downward-rounded diagonal);
Rump06 Theorem 2.3 for `Ã`, `λ_min(Ã) > −‖Δ(Ã)‖₂` (taken as a hypothesis, as T-R2 §10 item 1
prescribes); Rump06 Remark 2 / the proof of Corollary 2.4, `‖Δ(Ã)‖₂ ≤ c` (from `0 ≤ ã_ii ≤ m̂_ii`);
and `|xᵀ(M − M̂_s)x| ≤ e_M‖x‖²`. Conclusion: `λ_min(M̂_s) > λ_t` and `xᵀMx > (λ_t − e_M)‖x‖²` for
`x ≠ 0`; so `λ_lo := λ_t − e_M > 0` certifies `M ≻ 0`. TRUE.
Proved. -/
theorem pd_r_core (M Mh : Matrix n n ℝ) (dd : n → ℝ) {lt c ΔA eM : ℝ}
    (hdd : ∀ i, lt + c ≤ dd i)
    (hRump : ∀ x : n → ℝ, x ≠ 0 → -ΔA * (x ⬝ᵥ x) < x ⬝ᵥ ((Mh - diagonal dd) *ᵥ x))
    (hmono : ΔA ≤ c) (hE : ∀ x : n → ℝ, |x ⬝ᵥ ((M - Mh) *ᵥ x)| ≤ eM * (x ⬝ᵥ x)) :
    (∀ x : n → ℝ, x ≠ 0 → lt * (x ⬝ᵥ x) < x ⬝ᵥ (Mh *ᵥ x)) ∧
      (∀ x : n → ℝ, x ≠ 0 → (lt - eM) * (x ⬝ᵥ x) < x ⬝ᵥ (M *ᵥ x)) := by
  have hMh : ∀ x : n → ℝ, x ≠ 0 → lt * (x ⬝ᵥ x) < x ⬝ᵥ (Mh *ᵥ x) := by
    intro x hx
    have h1 := hRump x hx
    have hD : (lt + c) * (x ⬝ᵥ x) ≤ x ⬝ᵥ (diagonal dd *ᵥ x) := by
      simp only [dotProduct, mulVec_diagonal, Finset.mul_sum]
      refine Finset.sum_le_sum fun i _ => ?_
      nlinarith [mul_self_nonneg (x i), hdd i]
    rw [sub_mulVec, dotProduct_sub] at h1
    have hxx := dot_self_nonneg x
    nlinarith [mul_le_mul_of_nonneg_right hmono hxx]
  refine ⟨hMh, fun x hx => ?_⟩
  have h1 := hMh x hx
  have h2 := hE x
  rw [sub_mulVec, dotProduct_sub] at h2
  linarith [neg_abs_le (x ⬝ᵥ (M *ᵥ x) - x ⬝ᵥ (Mh *ᵥ x))]

end PDR

/-! ### Theorem TERM-ND (T-R2 §6) -/

/-- **TERM-ND, the counting core** (T-R2 §6 proof): consider an infinite run with `q`-values `f k`
and departure steps `D` (DELETE/THAW at a stationary point). If (b) departures happen at values in a
FINITE set `Sv` (the values of `q` at stationary points of the finitely many configurations), (c)
`q` strictly decreases between consecutive departures (T3 + `C_desc`), and (d) every window of
`B + 1` consecutive steps contains a departure (the proof's "between two visits at most `n` MOVE+ADD
groups, or a MOVE to `Σ`"), then no such infinite run exists. Proved. -/
theorem term_nd_core (f : ℕ → ℝ) (D : Set ℕ) (Sv : Finset ℝ) (B : ℕ)
    (hS : ∀ k ∈ D, f k ∈ Sv) (hdec : ∀ k ∈ D, ∀ k' ∈ D, k < k' → f k' < f k)
    (hwin : ∀ k, ∃ k' ∈ D, k ≤ k' ∧ k' ≤ k + B) : False := by
  classical
  choose g hgD hgl hgu using hwin
  -- departures g (i (B+1)) are strictly increasing in i
  let h : Fin (Sv.card + 1) → Sv := fun i => ⟨f (g (i * (B + 1))), hS _ (hgD _)⟩
  have hmono : ∀ i j : ℕ, i < j → g (i * (B + 1)) < g (j * (B + 1)) := fun i j hij => by
    have h1 := hgu (i * (B + 1))
    have h2 := hgl (j * (B + 1))
    have : i * (B + 1) + B < j * (B + 1) := by
      have : (i + 1) * (B + 1) ≤ j * (B + 1) := Nat.mul_le_mul_right _ hij
      nlinarith
    omega
  have hinj : Function.Injective h := by
    intro i j hij
    simp only [h, Subtype.mk.injEq] at hij
    by_contra hne
    rcases lt_or_gt_of_ne (Fin.val_ne_of_ne hne) with hlt | hlt
    · exact (hdec _ (hgD _) _ (hgD _) (hmono _ _ hlt)).ne' hij
    · exact (hdec _ (hgD _) _ (hgD _) (hmono _ _ hlt)).ne hij
  have := Fintype.card_le_of_injective h hinj
  simp at this

/-- **The arithmetic skeleton of the counterexample to Theorem TERM-ND as stated** (T-R2 r4 §6). This
lemma checks the guard NUMBERS of an alternating SWAP run; it is not a formal run of an encoded
round-4 transition relation. (T-R2 r5 removes SWAP as a transition and restates termination as
TERM-ND-r5.) TERM-ND restricts the machine to
START, MOVE, ADD, DELETE, THAW, THAW-APPEND, APPEND and SWAP and claims that after finitely many
transitions it reaches a point with `P_R∇q = 0`. SWAP's guard (T-R2 §3 table) is only `C_rank` of the
new basis and Theorem CONG's `λ′ > 0`; its effect is none on `F`, `R` or `x`; (T1)–(T4) do not
restrict it, and the proof never counts SWAPs. Instance (mode A): two variables, one row
`x₁ + x₂ = 1`, `H = I`, `c = (1, 0)`, `x = (1, 0)` feasible, so `g = c + Hx = (2, 0)`. Basis `{x₁}`
(`Z = (−1, 1)`) and basis `{x₂}` (`Z = (1, −1)`) are both `B = [1]` (`σ_min = 1`, `C_rank` holds with
`σ_lo = 1`); the reduced Hessian is `λ = ZᵀHZ = 2`; the swap pivot is `y = Sᵀπ_p = 1 ≠ 0`; CONG gives
`λ′ = λ/(1 + ‖y + e_q‖)² = 2/9 > 0`. These numbers, with the reduced gradient
`Zᵀg = ∓2 ≠ 0` at every step, are what this lemma checks. That the alternating run
`{x₁} → {x₂} → {x₁} → …` is a run of the round-4 machine that takes a guarded SWAP at every step and
never moves, so that the claimed terminal point is never reached, is the conclusion of the
independent check, not of this lemma. Repair (not applied): count SWAPs, e.g. allow a SWAP only as part of
the classical basis change that precedes an ADD (MS78 §3.3.2), or bound SWAPs between MOVEs.

Class: RULE-LEVEL (about the SWAP guard of round 4, a rule that was later removed; no code path). -/
theorem term_nd_swap_counterexample :
    let Z : ℕ → Fin 2 → ℝ := fun k => if k % 2 = 0 then ![-1, 1] else ![1, -1]
    let g : Fin 2 → ℝ := ![1 + 1, 0 + 0]
    let y : Fin 1 → ℝ := fun _ => 1
    ∀ k : ℕ, Z (k + 1) ≠ Z k ∧
      Z k ⬝ᵥ Z k = 2 ∧ y 0 ≠ 0 ∧
      (Z k ⬝ᵥ Z k) / (1 + vn (y + Pi.single 0 1)) ^ 2 = 2 / 9 ∧
      Z k ⬝ᵥ g ≠ 0 := by
  intro Z g y k
  have hv : vn (y + Pi.single 0 1) = 2 := by
    rw [vn]
    have : (y + Pi.single 0 1) ⬝ᵥ (y + Pi.single 0 1) = 4 := by
      simp [y, dotProduct]; norm_num
    rw [this, show (4 : ℝ) = 2 ^ 2 by norm_num, Real.sqrt_sq (by norm_num)]
  have hZ : ∀ k, Z k ⬝ᵥ Z k = 2 := fun k => by
    simp only [Z]; split_ifs <;> simp [dotProduct, Fin.sum_univ_two] <;> norm_num
  refine ⟨?_, hZ k, by simp [y], by rw [hZ, hv]; norm_num, ?_⟩
  · simp only [Z]
    rcases Nat.mod_two_eq_zero_or_one k with h | h
    · have h1 : (k + 1) % 2 = 1 := by omega
      simp only [h1, h]
      intro heq; have := congrFun heq 0; norm_num at this
    · have h1 : (k + 1) % 2 = 0 := by omega
      simp only [h1, h]
      intro heq; have := congrFun heq 0; norm_num at this
  · simp only [Z, g]; split_ifs <;> simp [dotProduct, Fin.sum_univ_two]

end QpKernelProofs

import QpKernelProofs.InertiaStationarity

/-!
# T-R2 r4 §7, Theorem MB: what an inexactly computed direction certifies (exact statements)

Mode B computes directions from an opaque KKT solve. Theorem MB (T-R2 §7) certifies, from EXPLICIT
residuals alone, (i) a projected-gradient bound for a step, (ii) membership, non-membership and the
conjugacy defect of the exact face vector `d̃` that an offered direction `d̂` represents, (iii) its
curvature, (iv) positive definiteness on the enlarged face via Theorem APP.

## Encoding

`V` is a finite-dimensional real inner-product space; the working rows are `a i`, `i ∈ W` (a
`Finset`); `R = null(A_W)`, `F = null(A_{W∖s})` (`rowNull`). `σ_min(A_W) ≥ σ_lo` (full row rank) is
`σ_lo·‖u‖_W ≤ ‖Σ_{i∈W} u_i a_i‖` for all `u` (`‖u‖_W = √(Σ_{i∈W} u_i²)`, `wn`). `η ≥ ‖H‖₂` is
`‖Hv‖ ≤ η‖v‖`, with `η ≥ 0`. The doc's `d̃ := d̂ − A_{W∖s}⁺(A_{W∖s}d̂)` is the orthogonal projection of
`d̂` onto `F` (`A⁺A` is the projector onto the row space `Fᗮ`); it is written `F.starProjection d̂`.
For an orthonormal basis `Z_R` of `R`, `‖Z_Rᵀw‖ = ‖P_R w‖`; the conjugacy defect is stated with `P_R`.
-/

namespace QpKernelProofs

open scoped RealInnerProductSpace

set_option linter.unusedSectionVars false

variable {V ι : Type*} [NormedAddCommGroup V] [InnerProductSpace ℝ V] [FiniteDimensional ℝ V]
  [DecidableEq ι]

/-- `‖u‖_W = √(Σ_{i∈W} u_i²)`. -/
noncomputable def wn (W : Finset ι) (u : ι → ℝ) : ℝ := √(∑ i ∈ W, u i ^ 2)

theorem wn_nonneg (W : Finset ι) (u : ι → ℝ) : 0 ≤ wn W u := Real.sqrt_nonneg _

theorem abs_le_wn {W : Finset ι} (u : ι → ℝ) {i : ι} (hi : i ∈ W) : |u i| ≤ wn W u := by
  rw [wn, ← Real.sqrt_sq_eq_abs]
  exact Real.sqrt_le_sqrt (Finset.single_le_sum (f := fun j => u j ^ 2) (fun _ _ => sq_nonneg _) hi)

theorem sum_mul_le_wn (W : Finset ι) (u v : ι → ℝ) : ∑ i ∈ W, u i * v i ≤ wn W u * wn W v := by
  have h := Finset.sum_mul_sq_le_sq_mul_sq W u v
  rw [wn, wn, ← Real.sqrt_mul (Finset.sum_nonneg fun _ _ => sq_nonneg _)]
  exact Real.le_sqrt_of_sq_le h

/-- A working row lies in `Rᗮ`. -/
theorem row_mem_orth {a : ι → V} {W : Finset ι} {i : ι} (hi : i ∈ W) : a i ∈ (rowNull a W)ᗮ := by
  rw [Submodule.mem_orthogonal']
  intro r hr; exact hr i hi

theorem proj_sum_rows (a : ι → V) (W : Finset ι) (μ : ι → ℝ) :
    (rowNull a W).starProjection (∑ i ∈ W, μ i • a i) = 0 := by
  rw [Submodule.starProjection_apply_eq_zero_iff]
  exact Submodule.sum_mem _ fun i hi => Submodule.smul_mem _ _ (row_mem_orth hi)

/-! ### (i) The step -/

/-- **The gradient part of Theorem MB (i)** (T-R2 §7): for ANY pair `(p̂, μ̂)`, with
`r₁ := Hp̂ + A_Wᵀμ̂ + g` (`g = c + Hx`): `∇q(x + p̂) = g + Hp̂ = r₁ − A_Wᵀμ̂`, the stationarity
identity `(c − r₁) + H(x + p̂) = −A_Wᵀμ̂` of the problem with `c` replaced by `c − r₁`, and
`‖P_R∇q(x + p̂)‖ ≤ ‖r₁‖`. This is WEAKER than MB (i): `r₂ = A_W p̂`, the shifted right-hand sides,
feasibility and a KKT predicate are not formalized. Proved (statement under review). -/
theorem mode_b_step (H : V →ₗ[ℝ] V) (a : ι → V) (W : Finset ι) (c x ph : V) (μh : ι → ℝ) :
    let g := c + H x
    let r₁ := H ph + ∑ i ∈ W, μh i • a i + g
    g + H ph = r₁ - ∑ i ∈ W, μh i • a i ∧
      (c - r₁) + H (x + ph) = -∑ i ∈ W, μh i • a i ∧
      ‖(rowNull a W).starProjection (g + H ph)‖ ≤ ‖r₁‖ := by
  intro g r₁
  have e1 : g + H ph = r₁ - ∑ i ∈ W, μh i • a i := by simp only [r₁]; abel
  refine ⟨e1, by simp only [r₁, g, map_add]; abel, ?_⟩
  rw [e1, map_sub, proj_sum_rows, sub_zero]
  exact Submodule.norm_starProjection_apply_le _ _

/-! ### (ii)–(iv) The released direction -/

/-- The row null space of `W ∖ {s}` is the orthogonal complement of the span of those rows. -/
theorem rowNull_eq_orth_span (a : ι → V) (W : Finset ι) :
    rowNull a W = (Submodule.span ℝ (Set.range fun i : W => a i))ᗮ := by
  ext v
  rw [Submodule.mem_orthogonal, mem_rowNull]
  constructor
  · intro h u hu
    refine Submodule.span_induction (fun w hw => ?_) (by simp) (fun x y _ _ hx hy => ?_)
      (fun t x _ hx => ?_) hu
    · obtain ⟨⟨i, hi⟩, rfl⟩ := hw; exact h i hi
    · rw [inner_add_left, hx, hy, add_zero]
    · rw [inner_smul_left, hx, mul_zero]
  · intro h i hi
    exact h _ (Submodule.subset_span ⟨⟨i, hi⟩, rfl⟩)

/-- The setting of Theorem MB (ii)–(iv). -/
structure MBData (V ι : Type*) [NormedAddCommGroup V] [InnerProductSpace ℝ V] where
  a : ι → V
  W : Finset ι
  s : ι
  H : V →ₗ[ℝ] V
  σ : ℝ
  η : ℝ
  dh : V
  νh : ι → ℝ

namespace MBData

variable (D : MBData V ι)

/-- `s₁ := Hd̂ + A_Wᵀν̂`. -/
def s₁ : V := D.H D.dh + ∑ i ∈ D.W, D.νh i • D.a i
/-- `s₂ := A_W d̂ − e_s`. -/
def s₂ : ι → ℝ := fun i => ⟪D.a i, D.dh⟫ - if i = D.s then 1 else 0
/-- `δ := ‖s₂‖/σ_lo`. -/
noncomputable def δ : ℝ := wn D.W D.s₂ / D.σ
/-- `R = null(A_W)`. -/
def R : Submodule ℝ V := rowNull D.a D.W
/-- `F = null(A_{W∖s})`. -/
def F : Submodule ℝ V := rowNull D.a (D.W.erase D.s)
/-- The exact face vector `d̃` (orthogonal projection of `d̂` onto `F`). -/
noncomputable def dt : V := D.F.starProjection D.dh

/-- The hypotheses of Theorem MB: `s ∈ W`, `σ_min(A_W) ≥ σ_lo > 0`, `‖H‖₂ ≤ η`, `H` symmetric. -/
structure Hyp : Prop where
  hs : D.s ∈ D.W
  hσ : 0 < D.σ
  hσmin : ∀ u : ι → ℝ, D.σ * wn D.W u ≤ ‖∑ i ∈ D.W, u i • D.a i‖
  hη : 0 ≤ D.η
  hH : ∀ v, ‖D.H v‖ ≤ D.η * ‖v‖
  hsym : D.H.IsSymmetric

variable {D}

theorem dt_mem : D.dt ∈ D.F := Submodule.starProjection_apply_mem _ _

/-- `‖d̂ − d̃‖ ≤ δ`. -/
theorem norm_dh_sub_dt_le (h : D.Hyp) : ‖D.dh - D.dt‖ ≤ D.δ := by
  set e := D.dh - D.dt
  set W' := D.W.erase D.s
  have heF : e ∈ D.Fᗮ := Submodule.sub_starProjection_mem_orthogonal _
  have hspan : e ∈ Submodule.span ℝ (Set.range fun i : W' => D.a i) := by
    have := heF
    rw [F, rowNull_eq_orth_span, Submodule.orthogonal_orthogonal] at this
    exact this
  obtain ⟨u, hu⟩ := (Submodule.mem_span_range_iff_exists_fun _).mp hspan
  set U : ι → ℝ := fun i => if hi : i ∈ W' then u ⟨i, hi⟩ else 0
  have hUs : U D.s = 0 := by simp [U, W']
  have hUsum : ∑ i ∈ D.W, U i • D.a i = e := by
    rw [← Finset.add_sum_erase _ _ h.hs, hUs, zero_smul, zero_add, ← hu,
      ← Finset.sum_coe_sort W']
    refine Finset.sum_congr rfl fun i _ => ?_
    simp [U, i.2]
  -- ‖e‖² = ⟪e, d̂⟫ = Σ U_i (s₂)_i ≤ ‖U‖‖s₂‖
  have hed : ⟪e, D.dt⟫ = 0 := by
    have := Submodule.inner_right_of_mem_orthogonal dt_mem heF
    rwa [real_inner_comm] at this
  have hee : ‖e‖ ^ 2 = ∑ i ∈ D.W, U i * D.s₂ i := by
    rw [← real_inner_self_eq_norm_sq]
    have : ⟪e, e⟫ = ⟪e, D.dh⟫ := by
      have : e = D.dh - D.dt := rfl
      conv_lhs => rw [this, inner_sub_right, hed, sub_zero]
    rw [this]
    conv_lhs => rw [← hUsum]
    rw [sum_inner]
    refine Finset.sum_congr rfl fun i hi => ?_
    rw [inner_smul_left, RCLike.conj_to_real]
    by_cases his : i = D.s
    · rw [his, hUs]; ring
    · simp [s₂, his]
  have h1 : ‖e‖ ^ 2 ≤ wn D.W U * wn D.W D.s₂ := hee ▸ sum_mul_le_wn _ _ _
  have h2 : D.σ * wn D.W U ≤ ‖e‖ := hUsum ▸ h.hσmin U
  rw [δ, le_div_iff₀ h.hσ]
  rcases (norm_nonneg e).eq_or_lt with h0 | h0
  · rw [← h0, zero_mul]; exact wn_nonneg _ _
  · have : ‖e‖ * (‖e‖ * D.σ) ≤ ‖e‖ * wn D.W D.s₂ := by
      calc ‖e‖ * (‖e‖ * D.σ) = D.σ * ‖e‖ ^ 2 := by ring
        _ ≤ D.σ * (wn D.W U * wn D.W D.s₂) := by gcongr; exact h.hσ.le
        _ = (D.σ * wn D.W U) * wn D.W D.s₂ := by ring
        _ ≤ ‖e‖ * wn D.W D.s₂ := by gcongr; exact wn_nonneg _ _
    exact le_of_mul_le_mul_left this h0

/-- **Theorem MB (ii)** (T-R2 §7): `d̃ ∈ F`; `‖d̂ − d̃‖ ≤ δ`; if `‖s₂‖ + ‖a_s‖δ < 1` then
`a_sᵀd̃ > 0`, so `d̃ ∉ R`; and the conjugacy defect `‖P_R H d̃‖ ≤ ‖s₁‖ + ηδ`.
Proved (statement under review). -/
theorem mode_b_conjugacy (h : D.Hyp) :
    D.dt ∈ D.F ∧ ‖D.dh - D.dt‖ ≤ D.δ ∧
      (wn D.W D.s₂ + ‖D.a D.s‖ * D.δ < 1 → 0 < ⟪D.a D.s, D.dt⟫ ∧ D.dt ∉ D.R) ∧
      ‖D.R.starProjection (D.H D.dt)‖ ≤ ‖D.s₁‖ + D.η * D.δ := by
  have he := norm_dh_sub_dt_le h
  refine ⟨dt_mem, he, fun hsmall => ?_, ?_⟩
  · have hpos : 0 < ⟪D.a D.s, D.dt⟫ := by
      have e1 : ⟪D.a D.s, D.dt⟫ = 1 + D.s₂ D.s - ⟪D.a D.s, D.dh - D.dt⟫ := by
        simp [s₂, inner_sub_right]
      have e2 := abs_le_wn D.s₂ h.hs
      have e3 : |⟪D.a D.s, D.dh - D.dt⟫| ≤ ‖D.a D.s‖ * D.δ :=
        (abs_real_inner_le_norm _ _).trans (mul_le_mul_of_nonneg_left he (norm_nonneg _))
      rw [e1]
      linarith [neg_abs_le (D.s₂ D.s), le_abs_self ⟪D.a D.s, D.dh - D.dt⟫]
    exact ⟨hpos, fun hR => by rw [hR D.s h.hs] at hpos; exact lt_irrefl 0 hpos⟩
  · have hdec : D.H D.dt = D.s₁ - ∑ i ∈ D.W, D.νh i • D.a i - D.H (D.dh - D.dt) := by
      simp only [s₁, map_sub]; abel
    rw [hdec, map_sub, map_sub, R, proj_sum_rows, sub_zero]
    refine (norm_sub_le _ _).trans ?_
    gcongr
    · exact Submodule.norm_starProjection_apply_le _ _
    · exact (Submodule.norm_starProjection_apply_le _ _).trans
        ((h.hH _).trans (mul_le_mul_of_nonneg_left he h.hη))

/-- **Theorem MB (iii)** (T-R2 §7): `|d̃ᵀHd̃ − d̂ᵀHd̂| ≤ ηδ(2‖d̂‖ + δ)`. Proved (statement under
review). -/
theorem mode_b_curvature (h : D.Hyp) :
    |⟪D.dt, D.H D.dt⟫ - ⟪D.dh, D.H D.dh⟫| ≤ D.η * D.δ * (2 * ‖D.dh‖ + D.δ) := by
  set e := D.dh - D.dt
  have he := norm_dh_sub_dt_le h
  have hdt : D.dt = D.dh - e := by simp [e]
  have hsym : ⟪e, D.H D.dh⟫ = ⟪D.dh, D.H e⟫ := by rw [← h.hsym, real_inner_comm]
  have hdiff : ⟪D.dt, D.H D.dt⟫ - ⟪D.dh, D.H D.dh⟫ = -2 * ⟪D.dh, D.H e⟫ + ⟪e, D.H e⟫ := by
    rw [hdt, map_sub, inner_sub_left, inner_sub_right, inner_sub_right, hsym]; ring
  rw [hdiff]
  have h1 : |⟪D.dh, D.H e⟫| ≤ ‖D.dh‖ * (D.η * D.δ) :=
    (abs_real_inner_le_norm _ _).trans (mul_le_mul_of_nonneg_left
      ((h.hH e).trans (mul_le_mul_of_nonneg_left he h.hη)) (norm_nonneg _))
  have h2 : |⟪e, D.H e⟫| ≤ D.δ * (D.η * D.δ) :=
    (abs_real_inner_le_norm _ _).trans (mul_le_mul he
      ((h.hH e).trans (mul_le_mul_of_nonneg_left he h.hη)) (norm_nonneg _)
      ((norm_nonneg e).trans he))
  calc |-2 * ⟪D.dh, D.H e⟫ + ⟪e, D.H e⟫| ≤ |-2 * ⟪D.dh, D.H e⟫| + |⟪e, D.H e⟫| := abs_add_le _ _
    _ = 2 * |⟪D.dh, D.H e⟫| + |⟪e, D.H e⟫| := by rw [abs_mul]; norm_num
    _ ≤ 2 * (‖D.dh‖ * (D.η * D.δ)) + D.δ * (D.η * D.δ) := by gcongr
    _ = D.η * D.δ * (2 * ‖D.dh‖ + D.δ) := by ring

/-- The scalar core of Theorem APP: `λp² − 2Cpq + κq² ≥ λ′(p² + q²)`. -/
theorem app_scalar (lam κ C p q : ℝ) :
    (lam + κ - √((lam - κ) ^ 2 + 4 * C ^ 2)) / 2 * (p ^ 2 + q ^ 2) ≤
      lam * p ^ 2 - 2 * C * p * q + κ * q ^ 2 := by
  set sD := √((lam - κ) ^ 2 + 4 * C ^ 2)
  have hsD2 : sD ^ 2 = (lam - κ) ^ 2 + 4 * C ^ 2 := Real.sq_sqrt (by positivity)
  have hsD_ge : |lam - κ| ≤ sD := by
    rw [← Real.sqrt_sq_eq_abs]; exact Real.sqrt_le_sqrt (by nlinarith [sq_nonneg C])
  set a := (lam - κ + sD) / 2
  set b := (κ - lam + sD) / 2
  have ha : 0 ≤ a := by have := neg_abs_le (lam - κ); simp only [a]; linarith
  have hab : a * b = C ^ 2 := by
    simp only [a, b]
    have : (lam - κ + sD) / 2 * ((κ - lam + sD) / 2) = (sD ^ 2 - (lam - κ) ^ 2) / 4 := by ring
    rw [this, hsD2]; ring
  have hquad : 0 ≤ a * p ^ 2 - 2 * C * p * q + b * q ^ 2 := by
    rcases ha.eq_or_lt with h0 | h0
    · have hC0 : C = 0 := by
        have : C ^ 2 = 0 := by rw [← hab, ← h0, zero_mul]
        exact pow_eq_zero_iff (n := 2) (by norm_num) |>.mp this
      have hb : 0 ≤ b := by have := le_abs_self (lam - κ); simp only [b]; linarith
      rw [← h0, hC0]; nlinarith [sq_nonneg q]
    · have : 0 ≤ a * (a * p ^ 2 - 2 * C * p * q + b * q ^ 2) := by
        have e : a * (a * p ^ 2 - 2 * C * p * q + b * q ^ 2) = (a * p - C * q) ^ 2 := by
          have : a * b * q ^ 2 = C ^ 2 * q ^ 2 := by rw [hab]
          nlinarith [this]
        rw [e]; positivity
      exact (mul_nonneg_iff_of_pos_left h0).mp this
  have e1 : (lam + κ - sD) / 2 = lam - a := by simp only [a]; ring
  have e2 : (lam + κ - sD) / 2 = κ - b := by simp only [b]; ring
  have : (lam + κ - sD) / 2 * (p ^ 2 + q ^ 2) = lam * p ^ 2 + κ * q ^ 2 -
      (a * p ^ 2 + b * q ^ 2) := by
    have h1 : (lam + κ - sD) / 2 * p ^ 2 = (lam - a) * p ^ 2 := by rw [e1]
    have h2 : (lam + κ - sD) / 2 * q ^ 2 = (κ - b) * q ^ 2 := by rw [e2]
    linear_combination h1 + h2
  rw [this]; linarith

/-- **Theorem MB (iv)** (T-R2 §7): with `H ≥ λ > 0` on `R`, `κ_lo ≤ d̂ᵀHd̂ − ηδ(2‖d̂‖ + δ)`,
`c_hi := ‖s₁‖ + ηδ`, `‖s₂‖ + ‖a_s‖δ < 1` and `λκ_lo > c_hi²`: every `f ∈ F` is `f = r + βd̃` with
`r ∈ R`, and `fᵀHf ≥ λ′(‖r‖² + β²)` with Theorem APP's `λ′ = ½(λ + κ_lo − √((λ − κ_lo)² + 4c_hi²))
> 0`; in particular `H ≻ 0` on `F`. Proved (statement under review). -/
theorem mode_b_consequence (h : D.Hyp) {lam κlo : ℝ} (hlam : 0 < lam)
    (hR : ∀ r ∈ D.R, lam * ‖r‖ ^ 2 ≤ ⟪r, D.H r⟫)
    (hκ : κlo ≤ ⟪D.dh, D.H D.dh⟫ - D.η * D.δ * (2 * ‖D.dh‖ + D.δ))
    (hsmall : wn D.W D.s₂ + ‖D.a D.s‖ * D.δ < 1)
    (hpd : (‖D.s₁‖ + D.η * D.δ) ^ 2 < lam * κlo) :
    ∀ f ∈ D.F, ∃ r ∈ D.R, ∃ β : ℝ, f = r + β • D.dt ∧
      (lam + κlo - √((lam - κlo) ^ 2 + 4 * (‖D.s₁‖ + D.η * D.δ) ^ 2)) / 2 * (‖r‖ ^ 2 + β ^ 2)
        ≤ ⟪f, D.H f⟫ ∧ (f ≠ 0 → 0 < ⟪f, D.H f⟫) := by
  obtain ⟨_, _, hsm, hconj⟩ := mode_b_conjugacy h
  obtain ⟨has, _⟩ := hsm hsmall
  have hcurv := mode_b_curvature h
  set chi := ‖D.s₁‖ + D.η * D.δ
  have hchi : 0 ≤ chi := by
    have : 0 ≤ D.δ := div_nonneg (wn_nonneg _ _) h.hσ.le
    exact add_nonneg (norm_nonneg _) (mul_nonneg h.hη this)
  have hκpos : 0 < κlo := by
    by_contra hk; push Not at hk
    nlinarith [mul_nonpos_of_nonneg_of_nonpos hlam.le hk, sq_nonneg chi]
  intro f hf
  set β := ⟪D.a D.s, f⟫ / ⟪D.a D.s, D.dt⟫
  set r := f - β • D.dt
  have hrR : r ∈ D.R := by
    intro i hi
    by_cases his : i = D.s
    · rw [his]; simp only [r, inner_sub_right, inner_smul_right, β]; field_simp; ring
    · have hi' : i ∈ D.W.erase D.s := Finset.mem_erase.mpr ⟨his, hi⟩
      simp only [r, inner_sub_right, inner_smul_right, hf i hi', dt_mem i hi', mul_zero, sub_zero]
  refine ⟨r, hrR, β, by simp [r], ?_⟩
  have hfeq : f = r + β • D.dt := by simp [r]
  -- fᵀHf = rᵀHr + 2β rᵀHd̃ + β² d̃ᵀHd̃
  have hexp : ⟪f, D.H f⟫ = ⟪r, D.H r⟫ + 2 * β * ⟪r, D.H D.dt⟫ + β ^ 2 * ⟪D.dt, D.H D.dt⟫ := by
    have hs : ⟪D.dt, D.H r⟫ = ⟪r, D.H D.dt⟫ := by rw [← h.hsym, real_inner_comm]
    rw [hfeq, map_add, map_smul, inner_add_left, inner_add_right, inner_add_right,
      inner_smul_left, inner_smul_right, inner_smul_left, inner_smul_right, hs]
    simp only [RCLike.conj_to_real]; ring
  -- rᵀHd̃ = rᵀP_R(Hd̃) ≥ −‖r‖c_hi
  have hcross : -(‖r‖ * chi) ≤ ⟪r, D.H D.dt⟫ := by
    have e : ⟪r, D.H D.dt⟫ = ⟪r, D.R.starProjection (D.H D.dt)⟫ := by
      rw [← Submodule.inner_starProjection_left_eq_right, Submodule.starProjection_eq_self_iff.mpr hrR]
    rw [e]
    have := abs_real_inner_le_norm r (D.R.starProjection (D.H D.dt))
    have := mul_le_mul_of_nonneg_left hconj (norm_nonneg r)
    linarith [neg_abs_le ⟪r, D.R.starProjection (D.H D.dt)⟫]
  have hκ' : κlo ≤ ⟪D.dt, D.H D.dt⟫ := by
    have := abs_le.mp hcurv
    linarith [this.1]
  have hrr := hR r hrR
  have hlow : lam * ‖r‖ ^ 2 - 2 * chi * ‖r‖ * |β| + κlo * |β| ^ 2 ≤ ⟪f, D.H f⟫ := by
    rw [hexp, sq_abs]
    have h2 : -(2 * chi * ‖r‖ * |β|) ≤ 2 * β * ⟪r, D.H D.dt⟫ := by
      rcases le_or_gt 0 β with hb | hb
      · rw [abs_of_nonneg hb]; nlinarith [mul_le_mul_of_nonneg_left hcross hb]
      · rw [abs_of_neg hb]
        have : ⟪r, D.H D.dt⟫ ≤ ‖r‖ * chi := by
          have e : ⟪r, D.H D.dt⟫ = ⟪r, D.R.starProjection (D.H D.dt)⟫ := by
            rw [← Submodule.inner_starProjection_left_eq_right,
              Submodule.starProjection_eq_self_iff.mpr hrR]
          rw [e]
          exact (le_abs_self _).trans ((abs_real_inner_le_norm _ _).trans
            (mul_le_mul_of_nonneg_left hconj (norm_nonneg r)))
        nlinarith
    nlinarith [mul_le_mul_of_nonneg_left hκ' (sq_nonneg β)]
  have happ := app_scalar lam κlo chi ‖r‖ |β|
  rw [sq_abs] at happ hlow
  refine ⟨happ.trans hlow, fun hf0 => ?_⟩
  -- λ′ > 0 and (r, β) ≠ 0
  have hlp : 0 < (lam + κlo - √((lam - κlo) ^ 2 + 4 * chi ^ 2)) / 2 := by
    rw [div_pos_iff_of_pos_right two_pos, sub_pos, Real.sqrt_lt' (by linarith)]
    nlinarith
  have hne : 0 < ‖r‖ ^ 2 + β ^ 2 := by
    by_contra h0; push Not at h0
    have hr0 : ‖r‖ = 0 := by nlinarith [sq_nonneg ‖r‖, sq_nonneg β, norm_nonneg r]
    have hb0 : β = 0 := by nlinarith [sq_nonneg ‖r‖, sq_nonneg β]
    apply hf0
    rw [hfeq, norm_eq_zero.mp hr0, hb0, zero_smul, add_zero]
  exact lt_of_lt_of_le (mul_pos hlp hne) (happ.trans hlow)

end MBData

/-! ### PO-6 (group 14l): the DenseBorder block-elimination formulas

For the bordered system `[[K₀, U], [Uᵀ, V]]` with Schur complement `C := V − UᵀK₀⁻¹U`: the
block-elimination solution `z := C⁻¹(c − UᵀK₀⁻¹b)`, `x := K₀⁻¹(b − Uz)` solves the system, and
the bordered matrix is nonsingular when `K₀` and `C` are. PO-6's second half — that Theorem MB's
residuals are evaluated on the ORIGINAL rows, so no property of `C` is needed for soundness — is
how MB is already stated above: `mb_gradient` and the `MBData` theorems take ANY computed pair and
only its explicit residuals. -/

section PO6

open Matrix

variable {n₁ n₂ : Type*} [Fintype n₁] [Fintype n₂] [DecidableEq n₁] [DecidableEq n₂]

/-- **PO-6, block elimination** (mode B's DenseBorder): with `K₀` and the Schur complement
`C = V − UᵀK₀⁻¹U` nonsingular, `z := C⁻¹(c − UᵀK₀⁻¹b)` and `x := K₀⁻¹(b − Uz)` satisfy
`K₀x + Uz = b` and `Uᵀx + Vz = c`, and the bordered matrix `[[K₀, U], [Uᵀ, V]]` is nonsingular.
Proved (statement under review). -/
theorem po6_block_elim (K : Matrix n₁ n₁ ℝ) (U : Matrix n₁ n₂ ℝ) (V : Matrix n₂ n₂ ℝ)
    (hK : IsUnit K.det) (hC : IsUnit (V - Uᵀ * K⁻¹ * U).det) (b : n₁ → ℝ) (c : n₂ → ℝ) :
    K *ᵥ (K⁻¹ *ᵥ (b - U *ᵥ ((V - Uᵀ * K⁻¹ * U)⁻¹ *ᵥ (c - Uᵀ *ᵥ (K⁻¹ *ᵥ b)))))
        + U *ᵥ ((V - Uᵀ * K⁻¹ * U)⁻¹ *ᵥ (c - Uᵀ *ᵥ (K⁻¹ *ᵥ b))) = b ∧
      Uᵀ *ᵥ (K⁻¹ *ᵥ (b - U *ᵥ ((V - Uᵀ * K⁻¹ * U)⁻¹ *ᵥ (c - Uᵀ *ᵥ (K⁻¹ *ᵥ b)))))
        + V *ᵥ ((V - Uᵀ * K⁻¹ * U)⁻¹ *ᵥ (c - Uᵀ *ᵥ (K⁻¹ *ᵥ b))) = c ∧
      IsUnit (Matrix.fromBlocks K U Uᵀ V).det := by
  set z : n₂ → ℝ := (V - Uᵀ * K⁻¹ * U)⁻¹ *ᵥ (c - Uᵀ *ᵥ (K⁻¹ *ᵥ b)) with hz_def
  have hKK : ∀ w : n₁ → ℝ, K *ᵥ (K⁻¹ *ᵥ w) = w := fun w => by
    rw [mulVec_mulVec, Matrix.mul_nonsing_inv _ hK, one_mulVec]
  have hCz : (V - Uᵀ * K⁻¹ * U) *ᵥ z = c - Uᵀ *ᵥ (K⁻¹ *ᵥ b) := by
    rw [hz_def, mulVec_mulVec, Matrix.mul_nonsing_inv _ hC, one_mulVec]
  refine ⟨?_, ?_, ?_⟩
  · rw [hKK]
    abel
  · -- Uᵀ(K⁻¹(b − Uz)) + Vz = UᵀK⁻¹b − UᵀK⁻¹Uz + Vz = UᵀK⁻¹b + Cz = c
    have h1 : Uᵀ *ᵥ (K⁻¹ *ᵥ (b - U *ᵥ z)) =
        Uᵀ *ᵥ (K⁻¹ *ᵥ b) - (Uᵀ * K⁻¹ * U) *ᵥ z := by
      rw [mulVec_sub, mulVec_sub, mulVec_mulVec, mulVec_mulVec, mulVec_mulVec,
        Matrix.mul_assoc]
    have h2 : (V - Uᵀ * K⁻¹ * U) *ᵥ z = V *ᵥ z - (Uᵀ * K⁻¹ * U) *ᵥ z := sub_mulVec _ _ _
    rw [h1]
    have h3 := hCz
    rw [h2] at h3
    have h4 : V *ᵥ z - (Uᵀ * K⁻¹ * U) *ᵥ z + Uᵀ *ᵥ (K⁻¹ *ᵥ b) = c := by
      rw [h3]
      abel
    calc Uᵀ *ᵥ (K⁻¹ *ᵥ b) - (Uᵀ * K⁻¹ * U) *ᵥ z + V *ᵥ z
        = V *ᵥ z - (Uᵀ * K⁻¹ * U) *ᵥ z + Uᵀ *ᵥ (K⁻¹ *ᵥ b) := by abel
      _ = c := h4
  · haveI := K.invertibleOfIsUnitDet hK
    rw [Matrix.det_fromBlocks₁₁, Matrix.invOf_eq_nonsing_inv]
    exact hK.mul hC

end PO6

end QpKernelProofs

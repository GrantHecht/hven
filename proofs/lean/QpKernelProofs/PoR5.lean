import QpKernelProofs.RankRepair
import QpKernelProofs.Transitions
import QpKernelProofs.FpModel

/-!
# Group 13b. Round-5 obligations, exact part: REP-EXIST, PO-3, PO-1(b) exact core

Statements from `r5-proof-obligations.md` (cited **PO**) and the design files T-LU r5 (§5.1) and
T-R2 r5 (cited by section).

* **REP-EXIST** (PO; T-LU r4/r5 §5.1, the remark after REP-DET): for `B` nonsingular and a set `J`
  of `q` columns there exist `q` nonbasic slack columns with `G = Z_JᵀC_sel` nonsingular
  (`rep_exist`). "Nonbasic" is read as "not the slack of a column that stays basic" (a column outside
  `J`); when `J` holds no slack column this is "nonbasic in `B`". With a basic slack inside `J`,
  the literal reading "nonbasic in `B`" is FALSE (`rep_exist_literal_counterexample`).
* **PO-3** (PO; T-R2 r5 §3–§4, the dependent blocker after RELEASE-MOVE): rows `r_i`, `i ∈ W ∪ T`,
  a blocker `a = Σ c_i r_i`, `j` with `c_j ≠ 0`; exchanging row `j` for `a` keeps the row space
  (`po3_span_eq`), hence the null space (`po3_null_iff`) and every curvature bound on it
  (`po3_curv_iff`: `R`, `λ` unchanged). The precise condition: with INDEPENDENT rows the row spaces
  coincide IFF `c_j ≠ 0` (`po3_span_eq_iff`); with dependent rows "only if" is false
  (`po3_only_if_needs_indep`). The new right-hand side `β_a`: the affine sets coincide iff
  `β_a = Σ c_i b_i` (`po3_affine_eq`), and at a point `x` of the old affine set this is exactly
  `aᵀx = β_a` — the activity `C_feas` certifies (`po3_rhs_iff_active`).
* **PO-1(b)** (PO; T-R2 r5, APP-FP): the exact core — `appMin λ κ c = ½(λ + κ − √((λ − κ)² + 4c²))`
  is the smaller eigenvalue of `[[λ, −c], [−c, κ]]` (`appMin_eig`, `appMin_rayleigh`), nondecreasing
  in `λ` and `κ`, nonincreasing in `|c|` (`appMin_mono_lam`, `appMin_mono_kappa`,
  `appMin_anti_abs`); the floating-point form `app_fp`, `app_fp_bound`.
-/

namespace QpKernelProofs

open Matrix

set_option linter.unusedSectionVars false

section RepExist

variable {n : Type*} [Fintype n] [DecidableEq n]

/-- **REP-EXIST** (PO; T-LU §5.1 after REP-DET): `B` nonsingular, `J` any set of `q` columns. There
are `q` distinct rows `f(b)`, none of which is the slack row `p` of a column `k ∉ J` with
`B e_k = −e_p` (a slack that stays basic), such that the slack replacements `C_sel = [−e_{f(b)}]`
give a nonsingular `G = Z_JᵀC_sel`, `G_{ab} = z_aᵀc_b`, `z_a = B⁻ᵀe_a` (REP-DET's signed `G`; so the
new basis is nonsingular by `rep_det`). The proof is the design's: the rows `z_aᵀ`, `a ∈ J`, are
independent and vanish on the rows of slacks that stay basic. Proved (statement under review). -/
theorem rep_exist {B : Matrix n n ℝ} (hB : IsUnit B.det) (J : Finset n) :
    ∃ f : J → n, Function.Injective f ∧
      (∀ b, ∀ k, k ∉ J → B *ᵥ Pi.single k 1 ≠ -Pi.single (f b) 1) ∧
      IsUnit (Matrix.of fun (a b : J) =>
        (B⁻¹ᵀ *ᵥ Pi.single (a : n) 1) ⬝ᵥ (-Pi.single (f b) (1 : ℝ))).det := by
  classical
  -- the slack rows of the columns that stay basic
  let S : n → Prop := fun p => ∃ k, k ∉ J ∧ B *ᵥ Pi.single k 1 = -Pi.single p 1
  let v : {p // ¬ S p} → (J → ℝ) := fun p a => B⁻¹ a p
  have hBB : B⁻¹ * B = 1 := nonsing_inv_mul _ hB
  have hBB' : B * B⁻¹ = 1 := mul_nonsing_inv _ hB
  -- columns of `B⁻¹` restricted to `J` vanish on `S`
  have hzero : ∀ p, S p → ∀ a : J, B⁻¹ a p = 0 := by
    rintro p ⟨k, hk, hcol⟩ a
    have h1 : B⁻¹ *ᵥ (B *ᵥ Pi.single k 1) = Pi.single k 1 := by
      rw [mulVec_mulVec, hBB, one_mulVec]
    rw [hcol, mulVec_neg] at h1
    have h2 : (B⁻¹ *ᵥ Pi.single p 1) a = B⁻¹ a p := by
      simp [mulVec, dotProduct, Pi.single_apply]
    have h3 := congrFun h1 a
    have hak : (a : n) ≠ k := fun h => hk (h ▸ a.2)
    rw [Pi.neg_apply, h2] at h3
    simp [hak] at h3
    exact h3
  -- the restricted columns span `ℝ^J`
  have hspan : Submodule.span ℝ (Set.range v) = ⊤ := by
    rw [eq_top_iff]
    intro w _
    rw [Submodule.mem_span_range_iff_exists_fun]
    let wt : n → ℝ := fun i => if h : i ∈ J then w ⟨i, h⟩ else 0
    let c := B *ᵥ wt
    refine ⟨fun p => c p, ?_⟩
    funext a
    have hfull : ∑ p, c p * B⁻¹ a p = w a := by
      have : (B⁻¹ *ᵥ c) a = w a := by
        simp only [c, mulVec_mulVec, hBB, one_mulVec, wt, a.2, dite_true]
      rw [← this]; simp [mulVec, dotProduct, mul_comm]
    rw [← hfull]
    simp only [Finset.sum_apply, Pi.smul_apply, smul_eq_mul, v]
    rw [← Fintype.sum_subtype_add_sum_subtype (fun p => ¬ S p) (fun p => c p * B⁻¹ a p)]
    have h0 : ∑ p : {p // ¬¬ S p}, c p * B⁻¹ a p = 0 :=
      Finset.sum_eq_zero fun p _ => by rw [hzero p (not_not.mp p.2) a, mul_zero]
    rw [h0, add_zero]
  obtain ⟨κ, ι, hι, hsp, hli⟩ := exists_linearIndependent' ℝ v
  rw [hspan] at hsp
  let bas : Module.Basis κ ℝ (J → ℝ) := Module.Basis.mk hli (by rw [hsp])
  have : Finite κ := Module.Finite.finite_basis bas
  haveI : Fintype κ := Fintype.ofFinite κ
  have hcard : Fintype.card J = Fintype.card κ := by
    rw [← Module.finrank_fintype_fun_eq_card (R := ℝ), Module.finrank_eq_card_basis bas]
  let e : J ≃ κ := Fintype.equivOfCardEq hcard
  refine ⟨fun b => (ι (e b)).1, ?_, ?_, ?_⟩
  · intro b b' h
    exact e.injective (hι (Subtype.val_injective h))
  · intro b k hk hcol
    exact (ι (e b)).2 ⟨k, hk, hcol⟩
  · let Gm : Matrix J J ℝ := Matrix.of fun a b => v (ι (e b)) a
    have hcolGm : Gm.col = (v ∘ ι) ∘ e := by funext b a; rfl
    have hGm : IsUnit Gm := by
      rw [← linearIndependent_col_iff_isUnit, hcolGm]
      exact hli.comp e e.injective
    have hG : (Matrix.of fun (a b : J) =>
        (B⁻¹ᵀ *ᵥ Pi.single (a : n) 1) ⬝ᵥ (-Pi.single ((ι (e b)).1) (1 : ℝ))) = -Gm := by
      ext a b
      simp [Gm, v, mulVec, dotProduct, Pi.single_apply, transpose_apply]
    rw [hG, det_neg]
    exact (IsUnit.pow _ isUnit_one.neg).mul ((isUnit_iff_isUnit_det Gm).mp hGm)

/-- **REP-EXIST, literal reading refuted when `J` holds a basic slack**: `B = [−1]` (the slack of row
`0` is basic), `J` = that column. Every slack column is basic in `B`, so no "nonbasic slack" exists
in `B` at all. (The intended reading — `J` structural, or "nonbasic" = not kept — is `rep_exist`.) -/
theorem rep_exist_literal_counterexample :
    let B : Matrix (Fin 1) (Fin 1) ℝ := -1
    IsUnit B.det ∧ ∀ p : Fin 1, ∃ k : Fin 1, B *ᵥ Pi.single k 1 = -Pi.single p 1 := by
  intro B
  refine ⟨by simp [B], fun p => ⟨p, ?_⟩⟩
  fin_cases p; ext i; fin_cases i; simp [B, mulVec, dotProduct]

end RepExist

/-! ## PO-3 -/

section PO3

variable {ι n : Type*} [Fintype ι] [DecidableEq ι] [Fintype n]

/-- **PO-3, the exchange keeps the row space**: `a = Σ c_i r_i` with `c_j ≠ 0` ⇒ replacing `r_j` by
`a` leaves `span{r_i}` unchanged. No independence needed. Proved (statement under review). -/
theorem po3_span_eq (r : ι → n → ℝ) (c : ι → ℝ) (j : ι) (hj : c j ≠ 0) :
    Submodule.span ℝ (Set.range (Function.update r j (∑ i, c i • r i))) =
      Submodule.span ℝ (Set.range r) := by
  set a := ∑ i, c i • r i
  have ha : a ∈ Submodule.span ℝ (Set.range r) :=
    Submodule.sum_mem _ fun i _ => Submodule.smul_mem _ _ (Submodule.subset_span ⟨i, rfl⟩)
  apply le_antisymm
  · rw [Submodule.span_le]
    rintro _ ⟨i, rfl⟩
    by_cases hi : i = j
    · subst hi; simpa using ha
    · simp only [Function.update_of_ne hi]; exact Submodule.subset_span ⟨i, rfl⟩
  · rw [Submodule.span_le]
    rintro _ ⟨i, rfl⟩
    set r' := Function.update r j a
    have hr' : ∀ k, k ≠ j → r k ∈ Submodule.span ℝ (Set.range r') := fun k hk => by
      have : r' k = r k := Function.update_of_ne hk _ _
      rw [← this]; exact Submodule.subset_span ⟨k, rfl⟩
    by_cases hi : i = j
    · subst hi
      have haS : a ∈ Submodule.span ℝ (Set.range r') :=
        Submodule.subset_span ⟨i, by simp [r']⟩
      have hsplit : a = c i • r i + ∑ k ∈ Finset.univ.erase i, c k • r k :=
        (Finset.add_sum_erase Finset.univ (fun k => c k • r k) (Finset.mem_univ i)).symm
      have hrest : ∑ k ∈ Finset.univ.erase i, c k • r k ∈ Submodule.span ℝ (Set.range r') :=
        Submodule.sum_mem _ fun k hk => Submodule.smul_mem _ _ (hr' k (Finset.ne_of_mem_erase hk))
      have : r i = (c i)⁻¹ • (a - ∑ k ∈ Finset.univ.erase i, c k • r k) := by
        rw [hsplit, add_sub_cancel_right, smul_smul, inv_mul_cancel₀ hj, one_smul]
      rw [this]
      exact Submodule.smul_mem _ _ (Submodule.sub_mem _ haS hrest)
    · exact hr' i hi

/-- **PO-3, the precise coefficient condition**: for INDEPENDENT rows, the exchange keeps the row
space iff the (unique) coefficient on `j` is nonzero. Proved (statement under review). -/
theorem po3_span_eq_iff (r : ι → n → ℝ) (hli : LinearIndependent ℝ r) (c : ι → ℝ) (j : ι) :
    Submodule.span ℝ (Set.range (Function.update r j (∑ i, c i • r i))) =
      Submodule.span ℝ (Set.range r) ↔ c j ≠ 0 := by
  refine ⟨fun h hj => ?_, po3_span_eq r c j⟩
  -- with `c_j = 0` the new span lies in `span{r_k : k ≠ j}`, which misses `r_j`
  have hsub : Submodule.span ℝ (Set.range (Function.update r j (∑ i, c i • r i))) ≤
      Submodule.span ℝ (r '' {k | k ≠ j}) := by
    rw [Submodule.span_le]
    rintro _ ⟨i, rfl⟩
    by_cases hi : i = j
    · subst hi
      simp only [Function.update_self]
      refine Submodule.sum_mem _ fun k _ => ?_
      by_cases hk : k = i
      · subst hk; rw [hj, zero_smul]; exact Submodule.zero_mem _
      · exact Submodule.smul_mem _ _ (Submodule.subset_span ⟨k, hk, rfl⟩)
    · simp only [Function.update_of_ne hi]; exact Submodule.subset_span ⟨i, hi, rfl⟩
  have hrj : r j ∈ Submodule.span ℝ (r '' {k | k ≠ j}) := by
    apply hsub; rw [h]; exact Submodule.subset_span ⟨j, rfl⟩
  exact hli.notMem_span_image (s := {k | k ≠ j}) (fun h' => h' rfl) hrj

/-- With DEPENDENT rows the "only if" fails: `r₀ = r₁ = e`, `a = 1·r₀ + 0·r₁`, exchanging row `1`
(coefficient `0`) keeps the row space. -/
theorem po3_only_if_needs_indep :
    let r : Fin 2 → Fin 1 → ℝ := fun _ => fun _ => 1
    let c : Fin 2 → ℝ := ![1, 0]
    c 1 = 0 ∧ Submodule.span ℝ (Set.range (Function.update r 1 (∑ i, c i • r i))) =
      Submodule.span ℝ (Set.range r) := by
  intro r c
  refine ⟨rfl, ?_⟩
  have : Function.update r 1 (∑ i, c i • r i) = r := by
    funext i; fin_cases i <;> simp [r, c, Fin.sum_univ_two]
  rw [this]

theorem dot_zero_iff_span (r : ι → n → ℝ) (p : n → ℝ) :
    (∀ i, r i ⬝ᵥ p = 0) ↔ ∀ w ∈ Submodule.span ℝ (Set.range r), w ⬝ᵥ p = 0 := by
  let φ : (n → ℝ) →ₗ[ℝ] ℝ :=
    { toFun := fun w => w ⬝ᵥ p, map_add' := fun _ _ => add_dotProduct _ _ _,
      map_smul' := fun _ _ => smul_dotProduct _ _ _ }
  constructor
  · intro h w hw
    have : Submodule.span ℝ (Set.range r) ≤ LinearMap.ker φ := by
      rw [Submodule.span_le]; rintro _ ⟨i, rfl⟩; exact h i
    exact this hw
  · intro h i; exact h _ (Submodule.subset_span ⟨i, rfl⟩)

/-- **PO-3, null space unchanged**: `null(A_{W∪T})` is the same before and after the exchange. -/
theorem po3_null_iff (r : ι → n → ℝ) (c : ι → ℝ) (j : ι) (hj : c j ≠ 0) (p : n → ℝ) :
    (∀ i, Function.update r j (∑ i, c i • r i) i ⬝ᵥ p = 0) ↔ ∀ i, r i ⬝ᵥ p = 0 := by
  rw [dot_zero_iff_span, dot_zero_iff_span, po3_span_eq r c j hj]

/-- **PO-3, `R` and `λ` unchanged**: every curvature statement on the null space (in particular
"`H ⪰ λ` on `null(A_{W∪T})`", and `H ≻ 0` there) is the same before and after the exchange. -/
theorem po3_curv_iff (r : ι → n → ℝ) (c : ι → ℝ) (j : ι) (hj : c j ≠ 0) (P : (n → ℝ) → Prop) :
    (∀ p, (∀ i, Function.update r j (∑ i, c i • r i) i ⬝ᵥ p = 0) → P p) ↔
      ∀ p, (∀ i, r i ⬝ᵥ p = 0) → P p := by
  simp only [po3_null_iff r c j hj]

/-- **PO-3, the new right-hand side**: with `c_j ≠ 0`, the affine set
`{x : r'_i x = b'_i}` (`r'_j = a`, `b'_j = β`) equals `{x : r_i x = b_i}` iff `β = Σ c_i b_i`
(given the old set is nonempty). Proved (statement under review). -/
theorem po3_affine_eq (r : ι → n → ℝ) (b c : ι → ℝ) (j : ι) (hj : c j ≠ 0) (β : ℝ)
    (hne : ∃ x, ∀ i, r i ⬝ᵥ x = b i) :
    {x | ∀ i, Function.update r j (∑ i, c i • r i) i ⬝ᵥ x = Function.update b j β i} =
        {x | ∀ i, r i ⬝ᵥ x = b i} ↔ β = ∑ i, c i * b i := by
  have hax : ∀ x, (∑ i, c i • r i) ⬝ᵥ x = ∑ i, c i * (r i ⬝ᵥ x) := fun x => by
    rw [sum_dotProduct]; simp [smul_dotProduct]
  constructor
  · intro h
    obtain ⟨x, hx⟩ := hne
    have : x ∈ {x | ∀ i, Function.update r j (∑ i, c i • r i) i ⬝ᵥ x = Function.update b j β i} := by
      rw [h]; exact hx
    have hj' := this j
    simp only [Function.update_self] at hj'
    rw [← hj', hax]; simp [hx]
  · intro hβ
    ext x
    simp only [Set.mem_ofPred_eq]
    constructor
    · intro h i
      by_cases hi : i = j
      · subst hi
        have h1 := h i
        simp only [Function.update_self] at h1
        rw [hax] at h1
        have hsplit := Finset.add_sum_erase Finset.univ (fun k => c k * (r k ⬝ᵥ x)) (Finset.mem_univ i)
        have hsplit2 := Finset.add_sum_erase Finset.univ (fun k => c k * b k) (Finset.mem_univ i)
        have hrest : ∑ k ∈ Finset.univ.erase i, c k * (r k ⬝ᵥ x) =
            ∑ k ∈ Finset.univ.erase i, c k * b k := Finset.sum_congr rfl fun k hk => by
          have := h k
          rw [Function.update_of_ne (Finset.ne_of_mem_erase hk),
            Function.update_of_ne (Finset.ne_of_mem_erase hk)] at this
          rw [this]
        have : c i * (r i ⬝ᵥ x) = c i * b i := by linarith
        exact mul_left_cancel₀ hj this
      · have := h i
        rwa [Function.update_of_ne hi, Function.update_of_ne hi] at this
    · intro h i
      by_cases hi : i = j
      · subst hi; simp only [Function.update_self]; rw [hax, hβ]; simp [h]
      · rw [Function.update_of_ne hi, Function.update_of_ne hi]; exact h i

/-- **PO-3, feasibility of the new right-hand side is `C_feas`'s statement**: at a point `x` of the
old affine set, `β = Σ c_i b_i` iff the blocker is active, `aᵀx = β`. -/
theorem po3_rhs_iff_active (r : ι → n → ℝ) (b c : ι → ℝ) (β : ℝ) (x : n → ℝ)
    (hx : ∀ i, r i ⬝ᵥ x = b i) : (∑ i, c i • r i) ⬝ᵥ x = β ↔ β = ∑ i, c i * b i := by
  rw [sum_dotProduct]; simp only [smul_dotProduct, hx, smul_eq_mul]
  exact eq_comm

end PO3

/-! ## PO-1(b): APP's smaller eigenvalue and its floating-point form -/

section PO1b

/-- `appMin λ κ c = ½(λ + κ − √((λ − κ)² + 4c²))`. -/
noncomputable def appMin (lam κ c : ℝ) : ℝ := (lam + κ - √((lam - κ) ^ 2 + 4 * c ^ 2)) / 2

theorem appMin_symm (lam κ c : ℝ) : appMin lam κ c = appMin κ lam c := by
  simp only [appMin]; ring_nf

/-- `appMin` is an eigenvalue of `[[λ, −c], [−c, κ]]`: `(λ − μ)(κ − μ) − c² = 0`. -/
theorem appMin_eig (lam κ c : ℝ) :
    (lam - appMin lam κ c) * (κ - appMin lam κ c) - c ^ 2 = 0 := by
  have hD : 0 ≤ (lam - κ) ^ 2 + 4 * c ^ 2 := by positivity
  have hs := Real.sq_sqrt hD
  simp only [appMin]
  nlinarith [hs]

/-- `appMin` is the SMALLER eigenvalue: it bounds the quadratic form from below,
`λp² − 2cpq + κq² ≥ appMin·(p² + q²)` (so it is the minimum of the Rayleigh quotient). -/
theorem appMin_rayleigh (lam κ c p q : ℝ) :
    appMin lam κ c * (p ^ 2 + q ^ 2) ≤ lam * p ^ 2 - 2 * c * p * q + κ * q ^ 2 := by
  set D := (lam - κ) ^ 2 + 4 * c ^ 2
  have hD : 0 ≤ D := by positivity
  set s := √D
  have hs2 : s ^ 2 = D := Real.sq_sqrt hD
  have hs0 : 0 ≤ s := Real.sqrt_nonneg _
  set A := (lam - κ + s) / 2
  set Bq := (κ - lam + s) / 2
  have hsl : |lam - κ| ≤ s := by
    rw [← Real.sqrt_sq_eq_abs]; exact Real.sqrt_le_sqrt (by simp only [D]; nlinarith)
  have hA : 0 ≤ A := by have := neg_abs_le (lam - κ); simp only [A]; linarith
  have hB : 0 ≤ Bq := by have := le_abs_self (lam - κ); simp only [Bq]; linarith
  have hAB : A * Bq = c ^ 2 := by
    simp only [A, Bq]
    have : (lam - κ + s) / 2 * ((κ - lam + s) / 2) = (s ^ 2 - (lam - κ) ^ 2) / 4 := by ring
    rw [this, hs2]; simp only [D]; ring
  -- A p² − 2cpq + B q² ≥ 0
  have hq : 0 ≤ A * p ^ 2 - 2 * c * p * q + Bq * q ^ 2 := by
    rcases hA.eq_or_lt with h0 | h0
    · have hc : c = 0 := by
        have : c ^ 2 = 0 := by rw [← hAB, ← h0, zero_mul]
        exact pow_eq_zero_iff (n := 2) (by norm_num) |>.mp this
      rw [← h0, hc]; nlinarith
    · have : 0 ≤ A * (A * p ^ 2 - 2 * c * p * q + Bq * q ^ 2) := by
        have e : A * (A * p ^ 2 - 2 * c * p * q + Bq * q ^ 2) = (A * p - c * q) ^ 2 := by
          have : A * Bq * q ^ 2 = c ^ 2 * q ^ 2 := by rw [hAB]
          nlinarith [this]
        rw [e]; positivity
      exact (mul_nonneg_iff_of_pos_left h0).mp this
  have e1 : appMin lam κ c = lam - A := by simp only [appMin, A, s, D]; ring
  have e2 : appMin lam κ c = κ - Bq := by simp only [appMin, Bq, s, D]; ring
  have : appMin lam κ c * (p ^ 2 + q ^ 2) = lam * p ^ 2 + κ * q ^ 2 - (A * p ^ 2 + Bq * q ^ 2) := by
    have h1 : appMin lam κ c * p ^ 2 = (lam - A) * p ^ 2 := by rw [e1]
    have h2 : appMin lam κ c * q ^ 2 = (κ - Bq) * q ^ 2 := by rw [e2]
    linear_combination h1 + h2
  rw [this]; linarith

/-- `x ↦ √(x² + C)` is 1-Lipschitz. -/
theorem sqrt_sq_add_lip {x y C : ℝ} (hC : 0 ≤ C) : √(y ^ 2 + C) - √(x ^ 2 + C) ≤ |y - x| := by
  have hx := Real.sqrt_nonneg (x ^ 2 + C)
  have hy := Real.sqrt_nonneg (y ^ 2 + C)
  have hx2 := Real.sq_sqrt (show 0 ≤ x ^ 2 + C by positivity)
  have hy2 := Real.sq_sqrt (show 0 ≤ y ^ 2 + C by positivity)
  have hxa : |x| ≤ √(x ^ 2 + C) := by
    rw [← Real.sqrt_sq_eq_abs]; exact Real.sqrt_le_sqrt (by linarith)
  have hya : |y| ≤ √(y ^ 2 + C) := by
    rw [← Real.sqrt_sq_eq_abs]; exact Real.sqrt_le_sqrt (by linarith)
  rcases le_or_gt (√(y ^ 2 + C)) (√(x ^ 2 + C)) with h | h
  · linarith [abs_nonneg (y - x)]
  · -- (√y' − √x')(√y' + √x') = y² − x² ≤ |y − x|(|y| + |x|) ≤ |y − x|(√y' + √x')
    have hsum : 0 < √(y ^ 2 + C) + √(x ^ 2 + C) := by linarith
    have hprod : (√(y ^ 2 + C) - √(x ^ 2 + C)) * (√(y ^ 2 + C) + √(x ^ 2 + C)) = y ^ 2 - x ^ 2 := by
      nlinarith [hx2, hy2]
    have hyx : y ^ 2 - x ^ 2 ≤ |y - x| * (|y| + |x|) := by
      have e : y ^ 2 - x ^ 2 = (y - x) * (y + x) := by ring
      rw [e]
      calc (y - x) * (y + x) ≤ |(y - x) * (y + x)| := le_abs_self _
        _ = |y - x| * |y + x| := abs_mul _ _
        _ ≤ |y - x| * (|y| + |x|) := mul_le_mul_of_nonneg_left (abs_add_le _ _) (abs_nonneg _)
    have : |y - x| * (|y| + |x|) ≤ |y - x| * (√(y ^ 2 + C) + √(x ^ 2 + C)) :=
      mul_le_mul_of_nonneg_left (by linarith) (abs_nonneg _)
    by_contra hcon
    push Not at hcon
    have := mul_lt_mul_of_pos_right hcon hsum
    linarith

/-- **PO-1(b) exact core, monotone in `λ`**. Proved (statement under review). -/
theorem appMin_mono_lam {lam lam' : ℝ} (κ c : ℝ) (h : lam ≤ lam') :
    appMin lam κ c ≤ appMin lam' κ c := by
  have := sqrt_sq_add_lip (x := lam - κ) (y := lam' - κ) (C := 4 * c ^ 2) (by positivity)
  rw [show lam' - κ - (lam - κ) = lam' - lam by ring, abs_of_nonneg (by linarith)] at this
  simp only [appMin]; linarith

/-- **PO-1(b) exact core, monotone in `κ`**. Proved (statement under review). -/
theorem appMin_mono_kappa (lam : ℝ) {κ κ' : ℝ} (c : ℝ) (h : κ ≤ κ') :
    appMin lam κ c ≤ appMin lam κ' c := by
  rw [appMin_symm lam κ, appMin_symm lam κ']; exact appMin_mono_lam lam c h

/-- **PO-1(b) exact core, antitone in `|c|`**. Proved (statement under review). -/
theorem appMin_anti_abs (lam κ : ℝ) {c c' : ℝ} (h : |c| ≤ |c'|) :
    appMin lam κ c' ≤ appMin lam κ c := by
  have h2 : c ^ 2 ≤ c' ^ 2 := by rw [← sq_abs c, ← sq_abs c']; exact pow_le_pow_left₀ (abs_nonneg _) h 2
  have := Real.sqrt_le_sqrt (show (lam - κ) ^ 2 + 4 * c ^ 2 ≤ (lam - κ) ^ 2 + 4 * c' ^ 2 by linarith)
  simp only [appMin]; linarith

variable (M : FPModel)

/-- **PO-1(b) APP-FP** (T-R2 r5; PO-1(b)): with `λ_lo ≤ λ` (a valid curvature bound on `R`),
`κ_lo ≤ κ`, `c_hi ≥ ‖c‖`, any `δ ≥ |λ_lo − κ_lo|` and any `sq ≥ δ² + 4c_hi²` (the squares and the
sum rounded up), every `h ≤ ½·((λ_lo +dn κ_lo) −dn sqrt_up(sq))` is a lower bound of Theorem APP's
`λ′ = ½(λ + κ − √((λ − κ)² + 4‖c‖²))`, and hence `h(‖y‖² + β²) ≤ yᵀM_Ry + 2βyᵀc + β²κ`.
ADDED HYPOTHESIS: the halving `½·` is exact or rounded down (`h ≤ x/2`); see the module note.
(2026-12-14: the halving was DECIDED to be the concrete `0.5 ×dn (bracket)` — see `appHalfDn`,
`app_fp_bound_half`, `app_fp_half` below, which discharge this hypothesis by Claim OUT.)
Proved (statement under review). -/
theorem app_fp_bound {k : Type*} [Fintype k] {lam lam_lo κ κ_lo chi δ sq h : ℝ} (c : k → ℝ)
    (hlam : lam_lo ≤ lam) (hκ : κ_lo ≤ κ) (hc : vn c ≤ chi) (hδ : |lam_lo - κ_lo| ≤ δ)
    (hsq : δ * δ + 4 * (chi * chi) ≤ sq)
    (hh : h ≤ M.subDn (M.addDn lam_lo κ_lo) (M.sqrtUp sq) / 2) :
    h ≤ (lam + κ - √((lam - κ) ^ 2 + 4 * (c ⬝ᵥ c))) / 2 := by
  have hcc : c ⬝ᵥ c = vn c ^ 2 := (vn_sq c).symm
  have hc0 := vn_nonneg c
  -- the exact value at the computed inputs
  have h1 : appMin lam_lo κ_lo chi ≤ appMin lam κ (vn c) := by
    calc appMin lam_lo κ_lo chi ≤ appMin lam_lo κ_lo (vn c) :=
          appMin_anti_abs _ _ (by rw [abs_of_nonneg hc0, abs_of_nonneg (hc0.trans hc)]; exact hc)
      _ ≤ appMin lam κ_lo (vn c) := appMin_mono_lam _ _ hlam
      _ ≤ appMin lam κ (vn c) := appMin_mono_kappa _ _ hκ
  have h2 : M.subDn (M.addDn lam_lo κ_lo) (M.sqrtUp sq) / 2 ≤ appMin lam_lo κ_lo chi := by
    have e1 := M.subDn_le (M.addDn lam_lo κ_lo) (M.sqrtUp sq)
    have e2 := M.addDn_le lam_lo κ_lo
    have e3 := M.sqrtUp_ge sq
    have hδ0 : 0 ≤ δ := (abs_nonneg _).trans hδ
    have e4 : (lam_lo - κ_lo) ^ 2 + 4 * chi ^ 2 ≤ sq := by
      have : (lam_lo - κ_lo) ^ 2 ≤ δ * δ := by
        rw [← sq_abs]; nlinarith [abs_nonneg (lam_lo - κ_lo)]
      nlinarith
    have e5 := Real.sqrt_le_sqrt e4
    simp only [appMin]; linarith
  have : appMin lam κ (vn c) = (lam + κ - √((lam - κ) ^ 2 + 4 * (c ⬝ᵥ c))) / 2 := by
    simp only [appMin, hcc]
  linarith

/-- **PO-1(b) APP-FP, the transition bound**: under `app_fp_bound`'s hypotheses and APP's
(`λ‖y‖² ≤ yᵀM_Ry`), `h(‖y‖² + β²) ≤ yᵀM_Ry + 2βyᵀc + β²κ` for all `(y, β)`. -/
theorem app_fp {k : Type*} [Fintype k] (Mr : Matrix k k ℝ) {lam lam_lo κ κ_lo chi δ sq h : ℝ}
    (hM : ∀ y, lam * (y ⬝ᵥ y) ≤ y ⬝ᵥ (Mr *ᵥ y)) (c : k → ℝ)
    (hlam : lam_lo ≤ lam) (hκ : κ_lo ≤ κ) (hc : vn c ≤ chi) (hδ : |lam_lo - κ_lo| ≤ δ)
    (hsq : δ * δ + 4 * (chi * chi) ≤ sq)
    (hh : h ≤ M.subDn (M.addDn lam_lo κ_lo) (M.sqrtUp sq) / 2) (y : k → ℝ) (β : ℝ) :
    h * (y ⬝ᵥ y + β ^ 2) ≤ y ⬝ᵥ (Mr *ᵥ y) + 2 * β * (y ⬝ᵥ c) + β ^ 2 * κ := by
  have hb := app_fp_bound M c hlam hκ hc hδ hsq hh
  have happ := theoremAPP (κ := κ) Mr hM c y β
  have h0 : 0 ≤ y ⬝ᵥ y + β ^ 2 := by have := dot_self_nonneg y; positivity
  nlinarith [mul_le_mul_of_nonneg_right hb h0]

/-- The squares and sum rounded up as the design writes them satisfy `app_fp`'s `sq` hypothesis:
`(δ ×up δ) +up (4 ×up (c_hi ×up c_hi)) ≥ δ² + 4c_hi²`. -/
theorem app_fp_sq (δ chi : ℝ) :
    δ * δ + 4 * (chi * chi) ≤ M.addUp (M.mulUp δ δ) (M.mulUp 4 (M.mulUp chi chi)) := by
  have h1 := M.mulUp_ge δ δ
  have h2 := M.mulUp_ge chi chi
  have h3 := M.mulUp_ge 4 (M.mulUp chi chi)
  have h4 := M.addUp_ge (M.mulUp δ δ) (M.mulUp 4 (M.mulUp chi chi))
  nlinarith

/-- **The adopted halving** (decided 2026-12-14; general transcription rule (iv): every halving
of a bound carries an explicit rounding direction): `h := 0.5 ×dn ((λ_lo +dn κ_lo) −dn sqrt_up(sq))`.
An unrounded `½·` on a LOWER bound is a defect in its own right (a bracket of `3η` would halve to
`2η > 1.5η` under round-to-nearest); the down-rounded multiply satisfies `h ≤ bracket/2` by Claim
OUT alone. -/
noncomputable def appHalfDn (lam_lo κ_lo sq : ℝ) : ℝ :=
  M.mulDn (1 / 2) (M.subDn (M.addDn lam_lo κ_lo) (M.sqrtUp sq))

theorem appHalfDn_le (lam_lo κ_lo sq : ℝ) :
    appHalfDn M lam_lo κ_lo sq ≤ M.subDn (M.addDn lam_lo κ_lo) (M.sqrtUp sq) / 2 := by
  have h := M.mulDn_le (1 / 2) (M.subDn (M.addDn lam_lo κ_lo) (M.sqrtUp sq))
  simp only [appHalfDn]
  linarith

/-- **PO-1(b) APP-FP with the adopted concrete halving** (group 14d): `app_fp_bound` with its added
"exact or rounded down" halving hypothesis DISCHARGED by the adopted `0.5 ×dn (bracket)`
(`appHalfDn_le`, Claim OUT). Proved (statement under review). -/
theorem app_fp_bound_half {k : Type*} [Fintype k] {lam lam_lo κ κ_lo chi δ sq : ℝ} (c : k → ℝ)
    (hlam : lam_lo ≤ lam) (hκ : κ_lo ≤ κ) (hc : vn c ≤ chi) (hδ : |lam_lo - κ_lo| ≤ δ)
    (hsq : δ * δ + 4 * (chi * chi) ≤ sq) :
    appHalfDn M lam_lo κ_lo sq ≤ (lam + κ - √((lam - κ) ^ 2 + 4 * (c ⬝ᵥ c))) / 2 :=
  app_fp_bound M c hlam hκ hc hδ hsq (appHalfDn_le M lam_lo κ_lo sq)

/-- **PO-1(b) APP-FP transition bound with the adopted concrete halving** (group 14d). Proved
(statement under review). -/
theorem app_fp_half {k : Type*} [Fintype k] (Mr : Matrix k k ℝ) {lam lam_lo κ κ_lo chi δ sq : ℝ}
    (hM : ∀ y, lam * (y ⬝ᵥ y) ≤ y ⬝ᵥ (Mr *ᵥ y)) (c : k → ℝ)
    (hlam : lam_lo ≤ lam) (hκ : κ_lo ≤ κ) (hc : vn c ≤ chi) (hδ : |lam_lo - κ_lo| ≤ δ)
    (hsq : δ * δ + 4 * (chi * chi) ≤ sq) (y : k → ℝ) (β : ℝ) :
    appHalfDn M lam_lo κ_lo sq * (y ⬝ᵥ y + β ^ 2) ≤
      y ⬝ᵥ (Mr *ᵥ y) + 2 * β * (y ⬝ᵥ c) + β ^ 2 * κ :=
  app_fp M Mr hM c hlam hκ hc hδ hsq (appHalfDn_le M lam_lo κ_lo sq) y β

end PO1b

end QpKernelProofs

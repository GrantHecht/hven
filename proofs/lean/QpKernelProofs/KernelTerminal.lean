import QpKernelProofs.Label
import QpKernelProofs.R1Fp

/-!
# Three statements at the end of the solve and at a skipped blocker

* `depblk_guard_sound` (exact reals): when the guard for skipping a blocking row side holds, that side's
  residual at the new point is within the working tolerance, with the budget to spare.
  `depblk_guard_fp`: the same conclusion from the guard as it is computed with outward rounding, for the
  computed rate and residual taken as given numbers. `depblk_zero_tol_fp`: with tolerance `0` the computed
  guard NEVER holds, not even for a step of length zero, because an outward product `0·rate` is the
  smallest positive double and not `0`.
* `snapped_kkt`: a variable whose two bounds were both moved to the point `v` carries a multiplier of
  either sign, split into its positive and negative parts.
* `label_sound_snapped`: infeasibility proved for a box holds for every box contained in it.
-/

namespace QpKernelProofs

open RealInnerProductSpace

/-! ### The guard for a skipped blocker -/

section Guard

variable {ι : Type*} [Fintype ι]

/-- **The guard, exact reals.** The side is `aᵀx ≤ β`, its residual `aᵀx − β`; `δ` is the working
tolerance, `dbud` the budget spent so far, `α` the step. The residual at `x + α·p` is at most
`max(0, residual at x) + α·rate`, and the guard bounds that by `δ − dbud`. -/
theorem depblk_guard_sound (a x p : ι → ℝ) (β α δ dbud : ℝ)
    (h : α * (a ⬝ᵥ p) + dbud + max 0 (a ⬝ᵥ x - β) ≤ δ) :
    a ⬝ᵥ (x + α • p) - β = (a ⬝ᵥ x - β) + α * (a ⬝ᵥ p) ∧
      (a ⬝ᵥ x - β) + α * (a ⬝ᵥ p) ≤ max 0 (a ⬝ᵥ x - β) + α * (a ⬝ᵥ p) ∧
      max 0 (a ⬝ᵥ x - β) + α * (a ⬝ᵥ p) ≤ δ - dbud := by
  refine ⟨?_, ?_, ?_⟩
  · rw [dotProduct_add, dotProduct_smul, smul_eq_mul]; ring
  · linarith [le_max_right 0 (a ⬝ᵥ x - β)]
  · linarith

/-- The zero-length skip: the point does not move, and its residual is within the tolerance. -/
theorem depblk_guard_zero {res δ dbud : ℝ} (h : dbud + max 0 res ≤ δ) :
    res ≤ max 0 res ∧ max 0 res ≤ δ - dbud :=
  ⟨le_max_right _ _, by linarith⟩

/-- The computed form of the zero-length skip: no product is formed, and the guard is
`max(0, res) +up dbud ≤ δ`. -/
theorem depblk_guard_zero_fp (M : FPModel) {res δ dbud : ℝ} (h : M.addUp (max 0 res) dbud ≤ δ) :
    res ≤ max 0 res ∧ max 0 res ≤ δ - dbud :=
  ⟨le_max_right _ _, by linarith [M.addUp_ge (max 0 res) dbud]⟩

/-- **Tolerance zero, exact reals**: the guard holds exactly when the step does not move the side, the
budget is unspent and the side is not violated. -/
theorem depblk_zero_tol {res rate α dbud : ℝ} (hα : 0 ≤ α) (hrate : 0 < rate) (hdbud : 0 ≤ dbud) :
    α * rate + dbud + max 0 res ≤ 0 ↔ α = 0 ∧ dbud = 0 ∧ res ≤ 0 := by
  have h1 := mul_nonneg hα hrate.le
  have h2 := le_max_left 0 res
  constructor
  · intro h
    have h3 : α * rate = 0 := by linarith
    refine ⟨(mul_eq_zero.mp h3).resolve_right hrate.ne', by linarith, ?_⟩
    linarith [le_max_right 0 res]
  · rintro ⟨rfl, rfl, h⟩
    rw [max_eq_left h]; simp

variable (M : FPModel)

/-- The computed guard's left side: `((α ×up rate) +up dbud) +up max(0, res)`. -/
noncomputable def FPModel.guardLhs (α rate dbud res : ℝ) : ℝ :=
  M.addUp (M.addUp (M.mulUp α rate) dbud) (max 0 res)

/-- **The computed guard implies the exact one**, for the stored numbers `rate` and `res`. That these are
themselves rounded values of the exact rate and residual is not covered. The updated budget is within the
tolerance as well. -/
theorem depblk_guard_fp {α rate dbud res δ : ℝ} (h : M.guardLhs α rate dbud res ≤ δ) :
    res + α * rate ≤ max 0 res + α * rate ∧ max 0 res + α * rate ≤ δ - dbud ∧
      M.addUp dbud (M.mulUp α rate) ≤ δ := by
  have h1 := M.mulUp_ge α rate
  have h2 := M.addUp_ge (M.mulUp α rate) dbud
  have h3 := M.addUp_ge (M.addUp (M.mulUp α rate) dbud) (max 0 res)
  have h4 := le_max_left 0 res
  have h5 : M.addUp dbud (M.mulUp α rate) = M.addUp (M.mulUp α rate) dbud := by
    rw [FPModel.addUp, FPModel.addUp, add_comm]
  unfold FPModel.guardLhs at h
  refine ⟨by linarith [le_max_right 0 res], by linarith, ?_⟩
  rw [h5]; linarith

/-- The outward product with a zero step is the smallest positive double. -/
theorem mulUp_zero_left (rate : ℝ) : M.mulUp 0 rate = M.η := by
  rw [FPModel.mulUp, zero_mul, M.fl_exact 0 M.rep_zero, M.succ_zero]

/-- **With tolerance zero the form without a product never holds either** (RULE-LEVEL refutation of
"a satisfied side with tolerance zero is skipped at a step of length zero"): the outward sum of two
zeros is the smallest positive double. So a side with tolerance zero is never skipped. -/
theorem depblk_guard_zero_tol_fp {res dbud : ℝ} (hd : 0 ≤ dbud) :
    ¬ M.addUp (max 0 res) dbud ≤ 0 := by
  intro h
  have h0 := le_max_left 0 res
  have h1 := M.addUp_ge (max 0 res) dbud
  have e1 : max 0 res = 0 := by linarith
  have e2 : dbud = 0 := by linarith
  rw [e1, e2, FPModel.addUp, add_zero, M.fl_exact 0 M.rep_zero, M.succ_zero] at h
  linarith [M.η_pos]

/-- **With tolerance zero the computed guard never holds**, for no step length `α ≥ 0`, zero
included. A RULE-LEVEL refutation: the exact guard does hold at length zero for a satisfied side
with an empty budget (`depblk_zero_tol`), the computed one does not. -/
theorem depblk_zero_tol_fp {α rate dbud res : ℝ} (hα : 0 ≤ α) (hrate : 0 ≤ rate) (hdbud : 0 ≤ dbud) :
    ¬ M.guardLhs α rate dbud res ≤ 0 := by
  intro h
  have h1 : 0 < M.mulUp α rate := by
    rcases (mul_nonneg hα hrate).eq_or_lt with h0 | h0
    · have e : M.mulUp α rate = M.mulUp 0 rate := by rw [FPModel.mulUp, FPModel.mulUp, ← h0, zero_mul]
      rw [e, mulUp_zero_left]; exact M.η_pos
    · exact h0.trans_le (M.mulUp_ge α rate)
  have h2 := M.addUp_ge (M.mulUp α rate) dbud
  have h3 := M.addUp_ge (M.addUp (M.mulUp α rate) dbud) (max 0 res)
  have h4 := le_max_left 0 res
  unfold FPModel.guardLhs at h
  linarith

end Guard

/-! ### The multiplier of a snapped variable -/

section Snapped

variable {V ι κ : Type*} [NormedAddCommGroup V] [InnerProductSpace ℝ V] [FiniteDimensional ℝ V]
  [Fintype ι]

/-- **A snapped variable's multiplier.** Rows are `a_iᵀx ≥ b_i`. For each snapped variable `k` the sides
`lo k` and `hi k` have opposite normals, both are in the working set `W`, and they carry the positive and the
negative part of a number `z k` of EITHER sign. The other rows satisfy the usual hypotheses. Then `x` with
`μ` is an exact KKT point of the perturbed problem; there the two sides are the single condition
`a_{lo k}ᵀx = v`, `v` the value at `x`; and together they contribute `z k • a_{lo k}` to stationarity.
`x` need not satisfy the original, crossed pair. -/
theorem snapped_kkt (P : QProb V ι) {x : V} {μ : ι → ℝ} (W : Set ι) (lo hi : κ → ι) (z : κ → ℝ)
    (hloW : ∀ k, lo k ∈ W) (hhiW : ∀ k, hi k ∈ W) (hopp : ∀ k, P.a (hi k) = -P.a (lo k))
    (hlo : ∀ k, μ (lo k) = max (z k) 0) (hhi : ∀ k, μ (hi k) = max (-z k) 0)
    (hrest : ∀ i, i ∉ W → (i ∈ P.E → ⟪P.a i, x⟫ = P.b i) ∧ (i ∉ P.E → P.b i ≤ ⟪P.a i, x⟫))
    (hsign : ∀ i, i ∉ P.E → (∀ k, i ≠ lo k ∧ i ≠ hi k) → 0 ≤ μ i) (hsupp : ∀ i, μ i ≠ 0 → i ∈ W) :
    (P.perturbed x μ W).KKT x μ ∧ ∀ k,
      μ (lo k) - μ (hi k) = z k ∧ 0 ≤ μ (lo k) ∧ 0 ≤ μ (hi k) ∧ μ (lo k) * μ (hi k) = 0 ∧
      μ (lo k) • P.a (lo k) + μ (hi k) • P.a (hi k) = z k • P.a (lo k) ∧
      (P.perturbed x μ W).b (lo k) = ⟪P.a (lo k), x⟫ ∧
      (P.perturbed x μ W).b (hi k) = -⟪P.a (lo k), x⟫ := by
  have hz : ∀ k, μ (lo k) - μ (hi k) = z k := fun k => by
    rw [hlo, hhi]
    rcases le_total 0 (z k) with h | h
    · rw [max_eq_left h, max_eq_right (by linarith)]; ring
    · rw [max_eq_right h, max_eq_left (by linarith)]; ring
  refine ⟨P.kkt_perturbed W hrest (fun i hi' => ?_) hsupp, fun k => ⟨hz k, ?_, ?_, ?_, ?_, ?_, ?_⟩⟩
  · by_cases h : ∀ k, i ≠ lo k ∧ i ≠ hi k
    · exact hsign i hi' h
    · push Not at h
      obtain ⟨k, hk⟩ := h
      by_cases h1 : i = lo k
      · rw [h1, hlo]; exact le_max_right _ _
      · rw [hk h1, hhi]; exact le_max_right _ _
  · rw [hlo]; exact le_max_right _ _
  · rw [hhi]; exact le_max_right _ _
  · rw [hlo, hhi]
    rcases le_total 0 (z k) with h | h
    · rw [max_eq_right (a := -z k) (by linarith), mul_zero]
    · rw [max_eq_right h, zero_mul]
  · rw [hopp, smul_neg, ← sub_eq_add_neg, ← sub_smul, hz]
  · simp [QProb.perturbed, hloW k]
  · simp [QProb.perturbed, hhiW k, hopp k]

/-- How far the two sides are moved: for a pair `l`, `u` with `u ≤ l` and a value `v ∈ [u, l]`, the lower
side's right-hand side `l` and the upper side's `−u` each move by at most `l − u`. -/
theorem snapped_perturbation {l u v : ℝ} (h1 : u ≤ v) (h2 : v ≤ l) :
    |v - l| ≤ l - u ∧ |-v - -u| ≤ l - u := by
  constructor <;> rw [abs_le] <;> constructor <;> linarith

/-- The hypotheses of `snapped_kkt` are met with a multiplier of the "wrong" sign for the lower side: on
the line, objective `−x`, lower side `x ≥ 1`, upper side `−x ≥ 0` (a crossed pair), `x = 1/2`,
`z = −1`. A degenerate instance: one variable, a linear objective, and no row besides the two
sides, so the hypotheses about other rows hold for want of any. -/
theorem snapped_kkt_consistent :
    let P : QProb ℝ Bool := ⟨-1, 0, fun i => if i then 1 else -1, fun i => if i then 1 else 0, ∅⟩
    let μ : Bool → ℝ := fun i => if i then 0 else 1
    (P.perturbed (1 / 2) μ Set.univ).KKT (1 / 2) μ ∧ P.grad (1 / 2) = ∑ i, μ i • P.a i ∧
      ¬ P.Feasible (1 / 2) := by
  intro P μ
  refine ⟨(snapped_kkt P (κ := Unit) Set.univ (fun _ => true) (fun _ => false) (fun _ => -1)
    (fun _ => trivial) (fun _ => trivial) ?_ ?_ ?_ ?_ ?_ (fun _ _ => trivial)).1, ?_, ?_⟩
  · simp [P]
  · simp [μ]
  · simp [μ]
  · intro i hi; exact absurd (Set.mem_univ i) hi
  · intro i _ h
    cases i
    · exact absurd rfl (h ()).2
    · exact absurd rfl (h ()).1
  · simp [P, μ, QProb.grad]
  · intro h
    have := (h true).2 (by simp [P])
    norm_num [P] at this

end Snapped

/-! ### Infeasibility for a larger box -/

section Hull

variable {ι κE κI : Type*} [Fintype ι] [Fintype κE] [Fintype κI]

/-- The same rows with another box. -/
def FSystem.withBox (P : FSystem ι κE κI) (lo hi : ι → Option ℝ) : FSystem ι κE κI :=
  { P with lo := lo, hi := hi }

omit [Fintype κE] [Fintype κI] in
/-- **Infeasibility goes down to every contained box**: if no point satisfies the rows and the box of `P`,
none satisfies the same rows and a box whose points all lie in the box of `P`. -/
theorem label_sound_snapped (P : FSystem ι κE κI) (lo hi : ι → Option ℝ)
    (hbox : ∀ j t, InLo (lo j) t → InHi (hi j) t → InLo (P.lo j) t ∧ InHi (P.hi j) t)
    (h : ¬ ∃ x, P.Feasible x) : ¬ ∃ x, (P.withBox lo hi).Feasible x := by
  rintro ⟨x, hb, hr⟩
  exact h ⟨x, fun j => hbox j (x j) (hb j).1 (hb j).2, hr⟩

/-- **The snapped case.** The verifier certifies the problem in which every snapped variable `j ∈ S` has the
hull `[u_j, l_j]` of its crossed pair and every other variable its box. Then the same rows are infeasible
with the point box `[v_j, v_j]`, `u_j ≤ v_j ≤ l_j`, that the solver worked on, and with the caller's crossed
pair `[l_j, u_j]` (which is empty, unless `l_j = u_j`). -/
theorem label_sound_hull (P : FSystem ι κE κI) (S : Set ι) (l u v : ι → ℝ)
    (hlo : ∀ j ∈ S, P.lo j = some (u j)) (hhi : ∀ j ∈ S, P.hi j = some (l j))
    (hv : ∀ j ∈ S, u j ≤ v j ∧ v j ≤ l j) (yE : κE → ℝ) (yI : κI → ℝ)
    (h : formA P yE yI = .certified) (lo hi : ι → Option ℝ)
    (hS : ∀ j ∈ S, (lo j = some (v j) ∧ hi j = some (v j)) ∨ (lo j = some (l j) ∧ hi j = some (u j)))
    (hrest : ∀ j ∉ S, lo j = P.lo j ∧ hi j = P.hi j) :
    ¬ ∃ x, (P.withBox lo hi).Feasible x := by
  refine label_sound_snapped P lo hi (fun j t h1 h2 => ?_) (theoremF_i P yE yI h)
  by_cases hj : j ∈ S
  · obtain ⟨h3, h4⟩ := hv j hj
    rw [hlo j hj, hhi j hj]
    rcases hS j hj with ⟨e1, e2⟩ | ⟨e1, e2⟩ <;> rw [e1] at h1 <;> rw [e2] at h2
    · have a1 := h1 _ rfl
      have a2 := h2 _ rfl
      exact ⟨fun _ e => by cases e; linarith, fun _ e => by cases e; linarith⟩
    · have a1 := h1 _ rfl
      have a2 := h2 _ rfl
      exact ⟨fun _ e => by cases e; linarith, fun _ e => by cases e; linarith⟩
  · rw [(hrest j hj).1] at h1
    rw [(hrest j hj).2] at h2
    exact ⟨h1, h2⟩

/-- The converse direction fails (RULE-LEVEL counterexample), which is why the hull and not the
point box is verified: the row `x ≤ 0` with the box `[0, 1]` is feasible, with the box `[1/2, 1/2]`
it is not. -/
theorem point_box_not_enough : ∃ P : FSystem (Fin 1) (Fin 0) (Fin 1),
    P.lo = (fun _ => some 0) ∧ P.hi = (fun _ => some 1) ∧ (∃ x, P.Feasible x) ∧
      ¬ ∃ x, (P.withBox (fun _ => some (1 / 2)) fun _ => some (1 / 2)).Feasible x := by
  refine ⟨⟨0, 0, 1, 0, 0, 0, fun _ => some 0, fun _ => some 1⟩, rfl, rfl, ⟨0, ?_, ?_, ?_⟩, ?_⟩
  · intro j
    exact ⟨fun _ e => by cases e; simp, fun _ e => by cases e; simp⟩
  · intro i; exact i.elim0
  · intro i; simp
  · rintro ⟨x, hb, _, hr⟩
    have h1 := (hb 0).1 _ rfl
    have h2 := hr 0
    simp only [FSystem.withBox, Matrix.one_mulVec, Pi.zero_apply, sub_zero] at h2
    linarith

end Hull

end QpKernelProofs

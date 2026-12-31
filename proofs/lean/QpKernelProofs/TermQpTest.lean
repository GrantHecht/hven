import QpKernelProofs.TermQp

/-!
# The tests of the active-set method are the predicates of the machine

Exact arithmetic. The constraints are the variables and the rows of `A x - s = 0`; the labels are
the variables and the slacks. One solve with the basis gives the reduced gradient (`redCost`).

* `nonbasic_independent`: with a nonsingular basis the rows of the nonbasic labels are independent.
  This says nothing about a basic label that is at its side (`dup_active_dependent`).
* `reduced_test_iff`, `multipliers_eq_redCost`: the reduced gradient vanishes on the superbasic
  labels exactly at a stationary point of the face; there it is the unique multiplier vector.
* `method_test_iff_done`: the test for stationarity is `done` of `qpTermModel`, for values of the
  nonbasic labels in the finite set.
* `method_tests`: in a state of the method the tests for stationarity, for a THAW and for a DELETE
  are the predicates of `QpData.model`.
* `line_min_stat`: the line minimizer in K is stationary on the whole face, under a hypothesis on
  the direction that inertia control has to supply.

The tests are exact: every threshold is zero. Not modelled: tolerances, rounding, how the basis is
chosen or factorized, how the inertia of the reduced Hessian is controlled.
-/

namespace QpKernelProofs

namespace QpLink

open Matrix

section Reduced

variable {κ ρ : Type*} [Fintype κ] [Fintype ρ] [DecidableEq κ] [DecidableEq ρ]

/-- The row of a label: a structural variable `j` has the unit row `e_j`, the slack of row `i` has
the row `A i`. -/
def lab (A : Matrix ρ κ ℝ) : κ ⊕ ρ → κ → ℝ := Sum.elim (fun j => Pi.single j 1) (fun i => A i)

/-- The slack form `A x - s = 0` as one matrix, columns indexed by the labels. -/
def slackForm (A : Matrix ρ κ ℝ) : Matrix ρ (κ ⊕ ρ) ℝ := fromCols A (-1)

/-- The basis matrix of the basic labels `e`. -/
def basisMat (A : Matrix ρ κ ℝ) (e : ρ → κ ⊕ ρ) : Matrix ρ ρ ℝ := (slackForm A).submatrix id e

/-- The multipliers from the solve with the basis, `Bᵀ π = c_B`; the cost of a slack is zero. -/
noncomputable def piOf (A : Matrix ρ κ ℝ) (e : ρ → κ ⊕ ρ) (c : κ → ℝ) : ρ → ℝ :=
  (basisMat A e)ᵀ⁻¹ *ᵥ (Sum.elim c 0 ∘ e)

/-- The reduced gradient of a label, `c_l - (column l)ᵀ π`. -/
noncomputable def redCost (A : Matrix ρ κ ℝ) (e : ρ → κ ⊕ ρ) (c : κ → ℝ) : κ ⊕ ρ → ℝ :=
  Sum.elim c 0 - (slackForm A)ᵀ *ᵥ piOf A e c

variable {A : Matrix ρ κ ℝ} {e : ρ → κ ⊕ ρ}

theorem slackForm_lab (d : κ → ℝ) : slackForm A *ᵥ (fun l => lab A l ⬝ᵥ d) = 0 := by
  have : (fun l => lab A l ⬝ᵥ d) = Sum.elim d (A *ᵥ d) := by
    ext l; cases l <;> simp [lab, mulVec]
  rw [this, slackForm, fromCols_mulVec]
  simp [neg_mulVec]

omit [Fintype κ] [DecidableEq κ] in
/-- The reduced gradient vanishes on the basic labels. -/
theorem redCost_basic (hB : IsUnit (basisMat A e).det) (c : κ → ℝ) (i : ρ) :
    redCost A e c (e i) = 0 := by
  have h : (basisMat A e)ᵀ *ᵥ piOf A e c = Sum.elim c 0 ∘ e := by
    rw [piOf, mulVec_mulVec, Matrix.mul_nonsing_inv _ (by rwa [det_transpose]), one_mulVec]
  have := congrFun h i
  simp only [redCost, Pi.sub_apply, sub_eq_zero]
  exact this.symm

/-- `cᵀd` is the sum of the reduced gradients times the label values of `d`. -/
theorem dot_eq_redCost (c d : κ → ℝ) :
    c ⬝ᵥ d = ∑ l, redCost A e c l * (lab A l ⬝ᵥ d) := by
  have h1 : redCost A e c ⬝ᵥ (fun l => lab A l ⬝ᵥ d) = c ⬝ᵥ d := by
    rw [redCost, sub_dotProduct, mulVec_transpose, ← dotProduct_mulVec, slackForm_lab,
      dotProduct_zero, sub_zero]
    have h2 : ∀ j, (Pi.single j 1 : κ → ℝ) ⬝ᵥ d = d j := fun j => by simp
    rw [dotProduct, Fintype.sum_sum_type]
    simp only [Sum.elim_inl, Sum.elim_inr, Pi.zero_apply, zero_mul, Finset.sum_const_zero,
      add_zero, lab, h2]
    rfl
  exact h1.symm

/-- The labels outside the basis can be given any values by a point. -/
theorem exists_values (hB : IsUnit (basisMat A e).det) (w : κ ⊕ ρ → ℝ) :
    ∃ d : κ → ℝ, ∀ l ∉ Set.range e, lab A l ⬝ᵥ d = w l := by
  classical
  let w' : κ ⊕ ρ → ℝ := fun l => if l ∈ Set.range e then 0 else w l
  let y : ρ → ℝ := -((basisMat A e)⁻¹ *ᵥ (slackForm A *ᵥ w'))
  let z : κ ⊕ ρ → ℝ := w' + ∑ i, y i • Pi.single (e i) 1
  have hz : slackForm A *ᵥ z = 0 := by
    have h2 : slackForm A *ᵥ (∑ i, y i • Pi.single (e i) (1 : ℝ)) = basisMat A e *ᵥ y := by
      rw [mulVec_sum]
      ext r
      simp only [mulVec_smul, mulVec_single_one, Finset.sum_apply, Pi.smul_apply, smul_eq_mul]
      simp [basisMat, mulVec, dotProduct, mul_comm]
    rw [mulVec_add, h2, mulVec_neg, mulVec_mulVec, Matrix.mul_nonsing_inv _ hB, one_mulVec,
      add_neg_cancel]
  refine ⟨z ∘ Sum.inl, fun l hl => ?_⟩
  have hzl : z l = w l := by
    have : ∀ i, (Pi.single (e i) (1 : ℝ) : κ ⊕ ρ → ℝ) l = 0 := fun i =>
      Pi.single_eq_of_ne (fun h => hl ⟨i, h.symm⟩) _
    have hw : w' l = w l := ite_eq_right hl
    simp [z, hw, this]
  rw [← hzl]
  cases l with
  | inl j => simp [lab]
  | inr i =>
    have h := congrFun hz i
    rw [← Sum.elim_comp_inl_inr z, slackForm, fromCols_mulVec] at h
    simp only [neg_mulVec, one_mulVec, Pi.add_apply, Pi.neg_apply, Pi.zero_apply,
      Function.comp_apply] at h
    simpa [lab, mulVec, sub_eq_zero] using (add_neg_eq_zero.mp h)

/-- **The rows of the labels outside a nonsingular basis are linearly independent.** -/
theorem nonbasic_independent (hB : IsUnit (basisMat A e).det) :
    LinearIndepOn ℝ (lab A) (Set.range e)ᶜ := by
  classical
  rw [LinearIndepOn, Fintype.linearIndependent_iff]
  intro v hv l₀
  obtain ⟨d, hd⟩ := exists_values hB (Pi.single l₀.1 1)
  have h := congrArg (· ⬝ᵥ d) hv
  simp only [sum_dotProduct, smul_dotProduct, zero_dotProduct, smul_eq_mul] at h
  rw [Finset.sum_eq_single l₀] at h
  · simpa [hd l₀.1 l₀.2] using h
  · intro l _ hl
    rw [hd l.1 l.2, Pi.single_eq_of_ne (fun h => hl (Subtype.ext h)), mul_zero]
  · simp

/-- **The test of the method.** `N` nonbasic, `S` superbasic, `e` basic with a nonsingular basis:
the reduced gradient vanishes on `S` exactly if `c` vanishes on all directions that keep the values
of the labels in `N`. -/
theorem reduced_test_iff (hB : IsUnit (basisMat A e).det) {N S : Finset (κ ⊕ ρ)}
    (hNS : Disjoint N S) (hN : ∀ l ∈ N, l ∉ Set.range e) (hS : ∀ l ∈ S, l ∉ Set.range e)
    (hall : ∀ l, l ∈ N ∨ l ∈ S ∨ l ∈ Set.range e) (c : κ → ℝ) :
    (∀ s ∈ S, redCost A e c s = 0) ↔ ∀ d, (∀ l ∈ N, lab A l ⬝ᵥ d = 0) → c ⬝ᵥ d = 0 := by
  classical
  constructor
  · intro h d hd
    rw [dot_eq_redCost (A := A) (e := e)]
    refine Finset.sum_eq_zero fun l _ => ?_
    rcases hall l with hl | hl | ⟨i, rfl⟩
    · rw [hd l hl, mul_zero]
    · rw [h l hl, zero_mul]
    · rw [redCost_basic hB, zero_mul]
  · intro h s hs
    obtain ⟨d, hd⟩ := exists_values hB (Pi.single s 1)
    have h0 := h d fun l hl => by
      rw [hd l (hN l hl), Pi.single_eq_of_ne]
      rintro rfl; exact Finset.disjoint_left.mp hNS hl hs
    rw [dot_eq_redCost (A := A) (e := e), Finset.sum_eq_single s] at h0
    · simpa [hd s (hS s hs)] using h0
    · intro l _ hl
      by_cases hr : l ∈ Set.range e
      · obtain ⟨i, rfl⟩ := hr
        rw [redCost_basic hB, zero_mul]
      · rw [hd l hr, Pi.single_eq_of_ne hl, mul_zero]
    · simp

/-- **The multipliers are the reduced gradients of the nonbasic labels.** If the test passes, `c` is
the combination of the rows in `N` with the reduced gradients as coefficients; they are the only
such coefficients. -/
theorem multipliers_eq_redCost (hB : IsUnit (basisMat A e).det) {N S : Finset (κ ⊕ ρ)}
    (hN : ∀ l ∈ N, l ∉ Set.range e) (hall : ∀ l, l ∈ N ∨ l ∈ S ∨ l ∈ Set.range e) (c : κ → ℝ)
    (h : ∀ s ∈ S, redCost A e c s = 0) :
    c = ∑ l ∈ N, redCost A e c l • lab A l ∧
      ∀ μ : κ ⊕ ρ → ℝ, c = ∑ l ∈ N, μ l • lab A l → ∀ l ∈ N, μ l = redCost A e c l := by
  classical
  have h1 : c = ∑ l ∈ N, redCost A e c l • lab A l := by
    refine dotProduct_eq _ _ fun d => ?_
    rw [dot_eq_redCost (A := A) (e := e), sum_dotProduct]
    simp only [smul_dotProduct, smul_eq_mul]
    symm
    refine Finset.sum_subset (Finset.subset_univ _) fun l _ hl => ?_
    rcases hall l with h' | h' | ⟨i, rfl⟩
    · exact absurd h' hl
    · rw [h l h', zero_mul]
    · rw [redCost_basic hB, zero_mul]
  refine ⟨h1, fun μ hμ l hl => ?_⟩
  obtain ⟨d, hd⟩ := exists_values hB (Pi.single l 1)
  have h2 := congrArg (· ⬝ᵥ d) (hμ.symm.trans h1)
  have key : ∀ ν : κ ⊕ ρ → ℝ, (∑ k ∈ N, ν k • lab A k) ⬝ᵥ d = ν l := fun ν => by
    rw [sum_dotProduct, Finset.sum_eq_single l]
    · simp [hd l (hN l hl)]
    · intro k hk hkl
      rw [smul_dotProduct, hd k (hN k hk), Pi.single_eq_of_ne hkl, smul_zero]
    · exact fun h => absurd hl h
  simpa [key] using h2

end Reduced

/-- **The test of the method means `done` of `qpTermModel`.** In a state in P whose nonbasic labels
are `W ∪ T`, with a nonsingular basis `e` and superbasic labels `S`: `done`, for right-hand sides
that take label by label a value of the finite set `R l`, holds exactly if (1) each nonbasic label
has at the point one of its listed values and (2) the reduced gradient computed with the basis
vanishes on `S`. No curvature condition. Part (1) is not a test of the method; `QpData.Good.mem_R`
proves it for the states of the method when shifts do not arise during the epoch, and
`minimum_step_rhs_outside` shows that a minimum step breaks it. -/
theorem method_test_iff_done {κ ρ : Type*} [Fintype κ] [Fintype ρ] [DecidableEq κ] [DecidableEq ρ]
    {H : Matrix κ κ ℝ} (hH : H.IsSymm) (g : κ → ℝ) {A : Matrix ρ κ ℝ} {e : ρ → κ ⊕ ρ}
    (hB : IsUnit (basisMat A e).det) {R : κ ⊕ ρ → Finset ℝ} (hR : ∀ l, (R l).Nonempty)
    (doneK : MState (κ ⊕ ρ) (κ → ℝ) → Prop)
    (o₁ o₂ o₃ : MState (κ ⊕ ρ) (κ → ℝ) → κ ⊕ ρ → Prop)
    (σ : MState (κ ⊕ ρ) (κ → ℝ)) (hcar : σ.car = false) {S : Finset (κ ⊕ ρ)}
    (hNS : Disjoint (σ.W ∪ σ.T) S) (hN : ∀ l ∈ σ.W ∪ σ.T, l ∉ Set.range e)
    (hS : ∀ l ∈ S, l ∉ Set.range e) (hall : ∀ l, l ∈ σ.W ∪ σ.T ∨ l ∈ S ∨ l ∈ Set.range e) :
    (qpTermModel hH g (lab A) (rhsSet_finite R) doneK o₁ o₂ o₃).done σ ↔
      (∀ l ∈ σ.W ∪ σ.T, lab A l ⬝ᵥ σ.x ∈ R l) ∧ ∀ s ∈ S, redCost A e (qGrad H g σ.x) s = 0 := by
  simp only [qpTermModel, hcar, Bool.false_eq_true, ↓reduceIte]
  rw [exists_rhs_iff hR, reduced_test_iff hB hNS hN hS hall]

section Tests

variable {κ ρ : Type*} [Fintype κ] [Fintype ρ] [DecidableEq κ] [DecidableEq ρ]
  {D : QpData κ (κ ⊕ ρ)} {A : Matrix ρ κ ℝ} {e : ρ → κ ⊕ ρ}
  {app : MState (κ ⊕ ρ) (κ → ℝ) → κ ⊕ ρ → Prop} {σ : MState (κ ⊕ ρ) (κ → ℝ)}
  {S : Finset (κ ⊕ ρ)}

/-- **All tests of rule C from one solve with the basis.** The labels are the variables and the
slacks; `e` is basic with a nonsingular basis, `S` superbasic, `W ∪ T` nonbasic. In a state of the
method: stationary means that the reduced gradient vanishes on the superbasic labels; then the
multiplier of a nonbasic label is its reduced gradient, so a temporary may be thawed exactly if its
reduced gradient is not zero, and a working label may be deleted exactly if its reduced gradient has
the wrong sign for its side and its sides are not equal. -/
theorem method_tests (hD : D.a = lab A) (hB : IsUnit (basisMat A e).det)
    (hNS : Disjoint (σ.W ∪ σ.T) S) (hN : ∀ l ∈ σ.W ∪ σ.T, l ∉ Set.range e)
    (hS : ∀ l ∈ S, l ∉ Set.range e) (hall : ∀ l, l ∈ σ.W ∪ σ.T ∨ l ∈ S ∨ l ∈ Set.range e)
    (h : D.Good σ) :
    ((D.model app).done σ ↔ ∀ s ∈ S, redCost A e (qGrad D.H D.g σ.x) s = 0) ∧
    ((D.model app).done σ →
      (∀ j ∈ σ.T, (D.model app).thawOk σ j ↔ redCost A e (qGrad D.H D.g σ.x) j ≠ 0) ∧
      ∀ j ∈ σ.W, (D.model app).delOk σ j ↔
        ((D.act σ.x j : EReal) = D.lo j ∧ (D.act σ.x j : EReal) < D.up j ∧
            redCost A e (qGrad D.H D.g σ.x) j < 0 ∨
          (D.act σ.x j : EReal) = D.up j ∧ D.lo j < (D.act σ.x j : EReal) ∧
            0 < redCost A e (qGrad D.H D.g σ.x) j)) := by
  have h1 : (D.model app).done σ ↔ ∀ s ∈ S, redCost A e (qGrad D.H D.g σ.x) s = 0 := by
    rw [h.done_iff, reduced_test_iff hB hNS hN hS hall, QpData.Stat, hD]
  refine ⟨h1, fun hd => ?_⟩
  obtain ⟨hr, hu⟩ := multipliers_eq_redCost hB hN hall _ (h1.mp hd)
  have hex : D.Mult σ.x (σ.W ∪ σ.T) fun l =>
      if l ∈ σ.W ∪ σ.T then redCost A e (qGrad D.H D.g σ.x) l else 0 := by
    refine ⟨fun i hi => ite_eq_right hi, ?_⟩
    rw [hD]
    simp only [ite_smul, zero_smul, Finset.sum_ite_mem, Finset.univ_inter]
    exact hr
  have huniq : ∀ {μ}, D.Mult σ.x (σ.W ∪ σ.T) μ → ∀ l ∈ σ.W ∪ σ.T,
      μ l = redCost A e (qGrad D.H D.g σ.x) l := fun {μ} hμ => hu μ (by
    rw [Finset.sum_subset (Finset.subset_univ _) fun i _ hi => by rw [hμ.1 i hi, zero_smul], ← hD]
    exact hμ.2)
  refine ⟨fun j hj => ⟨?_, fun hne => ⟨_, hex, ?_⟩⟩, fun j hj => ⟨?_, fun hs => ⟨_, hex, ?_⟩⟩⟩
  · rintro ⟨μ, hμ, hne⟩
    rwa [huniq hμ j (Finset.mem_union_right _ hj)] at hne
  · simpa only [Finset.mem_union_right _ hj, ↓reduceIte] using hne
  · rintro ⟨μ, hμ, hs⟩
    rwa [huniq hμ j (Finset.mem_union_left _ hj)] at hs
  · simpa only [Finset.mem_union_left _ hj, ↓reduceIte] using hs

end Tests

namespace QpData

variable {κ ι : Type*} [Fintype κ] [Fintype ι] [DecidableEq ι] {D : QpData κ ι}
  {app : MState ι (κ → ℝ) → ι → Prop}

omit [Fintype ι] [DecidableEq ι] in
/-- **The line minimizer in K is stationary on the whole face**, if the face is the span of a set of
directions on which the gradient vanishes and of `p`, and `H p` vanishes on that set. This is what
inertia control supplies; the machine does not need it otherwise. -/
theorem line_min_stat {x p : κ → ℝ} {J : Finset ι} {α : ℝ}
    (hR : ∀ d, (∀ i ∈ J, D.a i ⬝ᵥ d = 0) → ∃ (r : κ → ℝ) (t : ℝ), d = r + t • p ∧
      qGrad D.H D.g x ⬝ᵥ r = 0 ∧ (D.H *ᵥ p) ⬝ᵥ r = 0)
    (hα : α * (p ⬝ᵥ (D.H *ᵥ p)) = -(qGrad D.H D.g x ⬝ᵥ p)) : D.Stat (x + α • p) J := by
  intro d hd
  obtain ⟨r, t, rfl, h1, h2⟩ := hR d hd
  have h3 : qGrad D.H D.g (x + α • p) = qGrad D.H D.g x + α • (D.H *ᵥ p) := by
    rw [qGrad, qGrad, mulVec_add, mulVec_smul]; abel
  rw [h3]
  simp only [add_dotProduct, dotProduct_add, smul_dotProduct, dotProduct_smul, smul_eq_mul, h1, h2]
  rw [dotProduct_comm (D.H *ᵥ p) p]
  linear_combination t * hα

end QpData

end QpLink

end QpKernelProofs

import QpKernelProofs.TermQpRepeat

/-!
# Phase 1 in the finite mode: a stay is finite, and what its end says

Exact arithmetic. Phase 1 minimizes the sum of the infeasibilities of the violated labels. As long
as the violated set is fixed this is a linear program, so it is one epoch of the machine of `TermQp`
with `H = 0` (`P1.qp`).

* The data of an epoch (`P1`): one interval `[lo, up]` for each label, fixed for the epoch; the
  members `Vu`, `Vl` of the violated set, which lie above their upper or below their lower side; the
  superbasic labels `S` with their values `τ`. A member keeps its violated side as a breakpoint.
* A superbasic label is modelled as a working label with both sides at its value, so the machine
  never deletes it. When the method prices a superbasic label, the data change. So no rule about the
  order of superbasic and nonbasic labels is needed, and a superbasic label that may not be priced
  causes no difficulty. `iteration`: pricing a nonbasic label is two steps of the machine.
* `inf_le`: within an epoch the sum of the infeasibilities never rises.
* `phase1_finite`: a stay in phase 1 is finite under the repeat rule. The budget is made of the
  number of violated labels, the number of superbasic labels, and a number `c` that drops at every
  other change of the epoch, also when one label ceases to be violated and another becomes violated
  at the same step. That such a `c` exists is a HYPOTHESIS.
* `no_entry`: a label does not become violated if the allowance of its satisfied side is at most the
  tolerance with which this side is tested. `entry_from_allowance`: with a larger allowance one step
  inside an epoch makes a label violated, and the sum of the infeasibilities rises.
* `min_of_no_candidate`, `infeasible_of_no_candidate`: without a candidate the sum is minimal, and a
  positive sum means that the sides OF THE EPOCH have no common point; also the original sides, if
  the epoch only widened them (`infeasible_of_widened`). This fails if a label may never be priced
  (`never_priced_not_infeasible`) and if a side was tightened (`tightened_not_infeasible`).
  `infeasible_of_gap` is the exact condition on the original sides.

Not modelled: tolerances for the sign of a reduced cost or of a rate, minimum steps, rounding,
drift, the basis, repairs, how a run gets to the states of the examples. A step past a breakpoint is
not a step of the machine (`not_feas_past_breakpoint`); it leaves the violated set smaller, so it is
a change of the epoch.
-/

namespace QpKernelProofs

open Matrix

namespace QpLink

/-- One epoch of phase 1: rows `a`, the sides fixed for the epoch, the members of the violated set
above their upper side (`Vu`) and below their lower side (`Vl`), and the superbasic labels `S` with
their values. -/
structure P1 (κ ι : Type*) where
  a : ι → κ → ℝ
  lo : ι → EReal
  up : ι → EReal
  Vu : Finset ι
  Vl : Finset ι
  S : Finset ι
  τ : ι → ℝ
  ordered : ∀ i, lo i ≤ up i
  disj : Disjoint Vu Vl
  up_fin : ∀ i ∈ Vu, ((up i).toReal : EReal) = up i
  lo_fin : ∀ i ∈ Vl, ((lo i).toReal : EReal) = lo i
  super_up : ∀ i ∈ S, i ∉ Vu → (τ i : EReal) ≤ up i
  super_lo : ∀ i ∈ S, i ∉ Vl → lo i ≤ (τ i : EReal)

namespace P1

variable {κ ι : Type*} [Fintype κ] (P : P1 κ ι)

/-- The gradient of the sum of the infeasibilities. -/
def cost : κ → ℝ := ∑ i ∈ P.Vu, P.a i - ∑ i ∈ P.Vl, P.a i

/-- The sum of the infeasibilities of the members, continued linearly past their breakpoints. -/
noncomputable def inf (x : κ → ℝ) : ℝ :=
  ∑ i ∈ P.Vu, (P.a i ⬝ᵥ x - (P.up i).toReal) + ∑ i ∈ P.Vl, ((P.lo i).toReal - P.a i ⬝ᵥ x)

/-- The sides that a step of phase 1 respects: all but the violated sides of the members. -/
def Hard (x : κ → ℝ) : Prop :=
  (∀ i ∉ P.Vu, ((P.a i ⬝ᵥ x : ℝ) : EReal) ≤ P.up i) ∧
    ∀ i ∉ P.Vl, P.lo i ≤ ((P.a i ⬝ᵥ x : ℝ) : EReal)

/-- The number of violated and of superbasic labels. -/
def size : ℕ := P.Vu.card + P.Vl.card + P.S.card

/-- The sum of the infeasibilities is linear. -/
theorem inf_sub (x y : κ → ℝ) : P.inf y - P.inf x = P.cost ⬝ᵥ (y - x) := by
  simp only [inf, cost, sub_dotProduct, sum_dotProduct, dotProduct_sub, Finset.sum_sub_distrib]
  ring

section

variable [DecidableEq ι]

/-- **Phase 1 with a fixed violated set, as an epoch of the machine**: `H = 0`; a member may move on
the violated side of its breakpoint only; a superbasic label has both sides at its value. -/
noncomputable def qp : QpData κ ι where
  H := 0
  symm := Matrix.isSymm_zero
  g := P.cost
  a := P.a
  lo i := if i ∈ P.S then (P.τ i : EReal) else if i ∈ P.Vu then P.up i else
    if i ∈ P.Vl then ⊥ else P.lo i
  up i := if i ∈ P.S then (P.τ i : EReal) else if i ∈ P.Vu then ⊤ else
    if i ∈ P.Vl then P.lo i else P.up i
  T0 := ∅
  τ := P.τ

variable {P}

theorem qGrad_qp (x : κ → ℝ) : qGrad P.qp.H P.qp.g x = P.cost := by simp [qGrad, qp]

theorem act_qp (x : κ → ℝ) (i : ι) : P.qp.act x i = P.a i ⬝ᵥ x := rfl

/-- The objective of the machine is the sum of the infeasibilities up to a constant. -/
theorem qModel_sub (x y : κ → ℝ) :
    qModel P.qp.H P.qp.g y - qModel P.qp.H P.qp.g x = P.inf y - P.inf x := by
  rw [inf_sub, dotProduct_sub]
  simp [qModel, qp]

/-- A point that is feasible for the machine respects all sides that a step has to respect. -/
theorem hard_of_feas {x : κ → ℝ} (h : P.qp.Feas x) : P.Hard x := by
  refine ⟨fun i hi => ?_, fun i hi => ?_⟩ <;> have h1 := h i <;>
    simp only [qp, QpData.act] at h1 <;> by_cases hS : i ∈ P.S
  · simp only [hS, ite_true] at h1
    exact h1.2.trans (P.super_up i hS hi)
  · simp only [hS, hi, ite_false] at h1
    split_ifs at h1
    · exact h1.2.trans (P.ordered i)
    · exact h1.2
  · simp only [hS, ite_true] at h1
    exact (P.super_lo i hS hi).trans h1.1
  · simp only [hS, hi, ite_false] at h1
    split_ifs at h1
    · exact (P.ordered i).trans h1.1
    · exact h1.1

/-- A step past a breakpoint is not a step of the machine: its end is not feasible. -/
theorem not_feas_past_breakpoint {x : κ → ℝ} {i : ι} (hi : i ∈ P.Vu) (hS : i ∉ P.S)
    (hx : ((P.a i ⬝ᵥ x : ℝ) : EReal) < P.up i) : ¬ P.qp.Feas x := fun h => by
  have h1 := (h i).1
  simp only [qp, QpData.act, hS, hi, ite_false, ite_true] at h1
  exact absurd h1 (not_le.mpr hx)

end

section Machine

variable [Fintype ι] [DecidableEq ι] {P} {app : MState ι (κ → ℝ) → ι → Prop}

/-- **Within an epoch the sum of the infeasibilities never rises**, and it falls whenever the point
changes. -/
theorem inf_le {σ σ' : MState ι (κ → ℝ)} (h : (P.qp.model app).StepZ σ σ') :
    σ'.x = σ.x ∨ P.inf σ'.x < P.inf σ.x := by
  refine (TermModel.stepZ_q h).1.imp id fun h1 => ?_
  have h1 : qModel P.qp.H P.qp.g σ'.x < qModel P.qp.H P.qp.g σ.x := h1
  linarith [qModel_sub (P := P) σ.x σ'.x]

omit [Fintype ι] in
/-- If the working labels are as many as the variables, the point is stationary on its face. -/
theorem stat_of_card {W : Finset ι} {x : κ → ℝ} (hW : LinearIndepOn ℝ P.a (W : Set ι))
    (hc : W.card = Fintype.card κ) : P.qp.Stat x W := by
  intro d hd
  have hs : Submodule.span ℝ (P.a '' (W : Set ι)) = ⊤ := by
    have h1 := LinearIndependent.span_eq_top_of_card_eq_finrank' hW (by simpa using hc)
    rwa [Set.image_eq_range]
  have h0 : ∀ v : κ → ℝ, v ⬝ᵥ d = 0 := fun v => by
    have hv : v ∈ Submodule.span ℝ (P.a '' (W : Set ι)) := hs ▸ Submodule.mem_top
    refine Submodule.span_induction (p := fun v _ => v ⬝ᵥ d = 0) ?_ (zero_dotProduct _)
      (fun u v _ _ hu hv => by rw [add_dotProduct, hu, hv, add_zero])
      (fun c u _ hu => by rw [smul_dotProduct, hu, smul_zero]) hv
    rintro _ ⟨i, hi, rfl⟩
    exact hd i hi
  exact h0 _

/-- **One iteration that prices a nonbasic label is two steps of the machine**: DELETE of `j` with
the move, up to the first side or breakpoint `b`, and ADD of `b`. The length may be zero, and `b`
may be `j` itself, at its other side. The new state is again a state of the method with as many
working labels as variables. -/
theorem iteration {W : Finset ι} {x : κ → ℝ} (h : P.qp.Good ⟨W, ∅, x, false, none⟩)
    (hc : W.card = Fintype.card κ) {j : ι} (hj : j ∈ W)
    (hok : (P.qp.model app).delOk ⟨W, ∅, x, false, none⟩ j) {p : κ → ℝ}
    (hp : ∀ i ∈ W.erase j, P.a i ⬝ᵥ p = 0) (hd : P.cost ⬝ᵥ p < 0) {α : ℝ} (hα : 0 ≤ α)
    (hf : P.qp.Feas (x + α • p)) {b : ι} (hb : P.qp.Blocks (x + α • p) p b) :
    (P.qp.model app).StepZ ⟨W, ∅, x, false, none⟩
        ⟨W.erase j, ∅, x + α • p, false, some b⟩ ∧
      (P.qp.model app).StepZ ⟨W.erase j, ∅, x + α • p, false, some b⟩
        ⟨insert b (W.erase j), ∅, x + α • p, false, none⟩ ∧
      P.qp.Good ⟨insert b (W.erase j), ∅, x + α • p, false, none⟩ ∧
      (insert b (W.erase j)).card = Fintype.card κ := by
  have hi : LinearIndepOn ℝ P.a (W : Set ι) := by
    have h1 := h.indep
    rwa [Finset.union_empty] at h1
  have hs : P.qp.Stat x (W ∪ ∅) := by simpa using stat_of_card hi hc
  obtain ⟨h1, h2⟩ := QpData.delete_stepZ (app := app) h rfl rfl hs (by simp) (by simp) hj hok
    (p := p) (fun i hi' => hp i (by rwa [Finset.union_empty] at hi')) hα (by rwa [qGrad_qp])
    (by rw [qGrad_qp]; simp only [qp, zero_mulVec, dotProduct_zero, mul_zero]; linarith) hf
    (blk := some b) (fun b' h' => by cases h'; exact hb) (by simp) false
  obtain ⟨h3, h4, h5⟩ := h2.held b rfl
  have hbW : b ∉ W.erase j := fun h' => h4 (Finset.mem_union_left _ h')
  refine ⟨h1, .base (.add (car' := false) rfl (by simp)) (Or.inl rfl),
    ⟨by simp, by simp, h2.feas, fun i hi' => ?_, by simp, ?_, by simp⟩, ?_⟩
  · rcases Finset.mem_insert.mp hi' with rfl | hi'
    · exact h3
    · exact h2.face i hi'
  · simpa only [Finset.insert_union] using h5
  · rw [Finset.card_insert_of_notMem hbW, Finset.card_erase_add_one hj, hc]

/-- **A stay in phase 1 in the finite mode is finite.** At every index one of three things happens:
a step of the machine in the present epoch; or the violated and the superbasic labels together
become fewer; or `c` drops. In the second and the third case the step is arbitrary, provided the
new state satisfies the counting invariant. The second case covers a step that ends at or passes a
breakpoint, a label that ceases to be violated, and an iteration that prices a superbasic label, as
long as no label becomes violated at the same step (`no_entry`). `c` counts all other changes of the
epoch, also a step at which a label becomes violated; that it exists is a HYPOTHESIS. If only a
limit on the iterations supplies it, the theorem says no more than this limit. The key, the order
`rk` and the labels `X` that are never deleted in a stall are as in `budget_repeat_rank`. The rule
is about the deleted label and the blocker. -/
theorem phase1_finite {E K : Type*} [Finite K] (P : E → P1 κ ι)
    (app : E → MState ι (κ → ℝ) → ι → Prop) (rk : E → ι → ℕ)
    (hrk : ∀ e, Function.Injective (rk e)) (X : E → Set ι) (ep : ℕ → E) (c : ℕ → ℕ)
    (f : ℕ → MState ι (κ → ℝ)) (hI : ∀ k, ((P (ep k)).qp.model (app (ep k))).Inv (f k))
    (hs : ∀ k, (ep (k + 1) = ep k ∧ c (k + 1) = c k ∧
        ((P (ep k)).qp.model (app (ep k))).StepZ (f k) (f (k + 1))) ∨
      (c (k + 1) = c k ∧ (P (ep (k + 1))).size < (P (ep k)).size) ∨ c (k + 1) < c k)
    (key : ℕ → K)
    (hr : ∀ k, TermModel.InStall f (fun k => c k * (3 * Fintype.card ι + 1) + (P (ep k)).size)
        key k → ep (k + 1) = ep k → c (k + 1) = c k → (f (k + 1)).x = (f k).x →
      (P (ep k)).qp.LeastRank (app (ep k)) (rk (ep k)) (X (ep k)) (f k) (f (k + 1))) : False := by
  have hsz : ∀ e, (P e).size ≤ 3 * Fintype.card ι := fun e => by
    have h1 := (P e).Vu.card_le_univ
    have h2 := (P e).Vl.card_le_univ
    have h3 := (P e).S.card_le_univ
    simp only [size]; omega
  have hdrop : ∀ k, c (k + 1) < c k → c (k + 1) * (3 * Fintype.card ι + 1) +
      (P (ep (k + 1))).size < c k * (3 * Fintype.card ι + 1) + (P (ep k)).size := fun k hk => by
    have h1 := hsz (ep (k + 1))
    have h2 := Nat.mul_le_mul_right (3 * Fintype.card ι + 1) (Nat.succ_le_of_lt hk)
    rw [Nat.succ_mul] at h2
    omega
  refine QpData.budget_repeat_rank (fun e => (P e).qp) app rk hrk X ep
    (fun k => c k * (3 * Fintype.card ι + 1) + (P (ep k)).size) f hI (fun k => ?_) key
    fun k h hq => ?_
  · rcases hs k with ⟨h1, h2, h3⟩ | ⟨h1, h2⟩ | h
    · exact Or.inl ⟨h1, by simp only [h1, h2], h3⟩
    · exact Or.inr (by simp only [h1]; omega)
    · exact Or.inr (hdrop k h)
  · have h1 := hq.2
    rcases hs k with ⟨h2, h3, -⟩ | ⟨h2, h3⟩ | h3
    · exact hr k h h2 h3 hq.1
    · simp only [h2] at h1; omega
    · exact absurd h1 (hdrop k h3).ne

end Machine

/-! ### Who can become violated -/

section Entry

variable {P}

/-- **A label does not become violated**, wherever a step ends that respects the sides, if the
allowance of each of its satisfied sides is at most the tolerance with which "violated" is tested
against the original side: `δl i` below `lo₀ i`, `δu i` above `up₀ i`. So only a label with a larger
allowance can enter the violated set. If there is none, the set can only shrink until an allowance
or a tolerance changes. -/
theorem no_entry {lo₀ up₀ : ι → EReal} {δl δu : ι → ℝ} {x : κ → ℝ} (hx : P.Hard x) (i : ι)
    (hup : i ∉ P.Vu → P.up i ≤ up₀ i + δu i) (hlo : i ∉ P.Vl → lo₀ i - δl i ≤ P.lo i) :
    (up₀ i + δu i < ((P.a i ⬝ᵥ x : ℝ) : EReal) → i ∈ P.Vu) ∧
      (((P.a i ⬝ᵥ x : ℝ) : EReal) < lo₀ i - δl i → i ∈ P.Vl) :=
  ⟨fun h => by_contra fun hi => absurd h (not_lt.mpr ((hx.1 i hi).trans (hup hi))),
    fun h => by_contra fun hi => absurd h (not_lt.mpr ((hlo hi).trans (hx.2 i hi)))⟩

end Entry

/-! ### What the end of phase 1 says -/

section End

variable [Fintype ι] [DecidableEq ι] {P} {app : MState ι (κ → ℝ) → ι → Prop}

/-- The sum at `y` from the sum at `x`, by the multipliers of the working labels. -/
theorem inf_eq_add {x : κ → ℝ} {W : Finset ι} {μ : ι → ℝ} (hμ : P.qp.Mult x W μ) (y : κ → ℝ) :
    P.inf y = P.inf x + ∑ i ∈ W, μ i * (P.a i ⬝ᵥ y - P.a i ⬝ᵥ x) := by
  have h1 := hμ.2
  rw [qGrad_qp] at h1
  have h2 := P.inf_sub x y
  rw [h1, sum_dotProduct] at h2
  rw [← sub_eq_iff_eq_add', h2, ← Finset.sum_subset (Finset.subset_univ W)
    fun i _ hi => by rw [hμ.1 i hi, zero_smul, zero_dotProduct]]
  refine Finset.sum_congr rfl fun i _ => ?_
  rw [smul_dotProduct, smul_eq_mul, dotProduct_sub]
  rfl

omit [Fintype ι] [DecidableEq ι] in
/-- At a point that satisfies all sides the sum, continued linearly, is not positive. -/
theorem inf_nonpos {y : κ → ℝ} (hu : ∀ i ∈ P.Vu, ((P.a i ⬝ᵥ y : ℝ) : EReal) ≤ P.up i)
    (hl : ∀ i ∈ P.Vl, P.lo i ≤ ((P.a i ⬝ᵥ y : ℝ) : EReal)) : P.inf y ≤ 0 := by
  refine add_nonpos (Finset.sum_nonpos fun i hi => ?_) (Finset.sum_nonpos fun i hi => ?_)
  · have := hu i hi
    rw [← P.up_fin i hi, EReal.coe_le_coe_iff] at this
    linarith
  · have := hl i hi
    rw [← P.lo_fin i hi, EReal.coe_le_coe_iff] at this
    linarith

/-- **Without a candidate the sum of the infeasibilities is minimal.** No nonbasic label outside `X`
may be deleted, and every superbasic label outside `X` has multiplier zero. Then no point `y` has a
smaller sum that respects the sides and in which every working label of `X` keeps its value. The
labels of `X` are those that are never priced: barred ones, and equality rows. For an equality row
that sits at an allowance this value is not the right-hand side, so the points `y` do not satisfy
the original equality. A nonbasic label is not violated (`hV`). -/
theorem min_of_no_candidate {W : Finset ι} {x : κ → ℝ} (h : P.qp.Good ⟨W, ∅, x, false, none⟩)
    {μ : ι → ℝ} (hμ : P.qp.Mult x W μ) (hV : ∀ i ∈ W, i ∉ P.S → i ∉ P.Vu ∧ i ∉ P.Vl) (X : Set ι)
    (hW : ∀ j ∈ W, j ∉ X → ¬ (P.qp.model app).delOk ⟨W, ∅, x, false, none⟩ j)
    (hS : ∀ j ∈ P.S, j ∉ X → μ j = 0) {y : κ → ℝ} (hy : P.Hard y)
    (hX : ∀ i ∈ W, i ∈ X → P.a i ⬝ᵥ y = P.a i ⬝ᵥ x) : P.inf x ≤ P.inf y := by
  rw [inf_eq_add hμ y]
  refine le_add_of_nonneg_right (Finset.sum_nonneg fun i hi => ?_)
  by_cases hiX : i ∈ X
  · rw [hX i hi hiX, sub_self, mul_zero]
  by_cases hiS : i ∈ P.S
  · rw [hS i hiS hiX, zero_mul]
  obtain ⟨hu, hl⟩ := hV i hi hiS
  have elo : P.qp.lo i = P.lo i := by simp [qp, hiS, hu, hl]
  have eup : P.qp.up i = P.up i := by simp [qp, hiS, hu, hl]
  have hμ' : P.qp.Mult x (W ∪ ∅) μ := by simpa using hμ
  have hf := h.feas i
  have hdel := fun h' => hW i hi hiX ⟨μ, hμ', h'⟩
  have hyu := hy.1 i hu
  have hyl := hy.2 i hl
  rw [← eup] at hyu
  rw [← elo] at hyl
  rcases h.face i hi with h1 | h1
  · rcases hf.2.eq_or_lt with h2 | h2
    · -- both sides at the value
      rw [← h1] at hyl; rw [← h2] at hyu
      have : P.a i ⬝ᵥ y = P.a i ⬝ᵥ x :=
        le_antisymm (EReal.coe_le_coe_iff.mp hyu) (EReal.coe_le_coe_iff.mp hyl)
      rw [this, sub_self, mul_zero]
    · rw [← h1] at hyl
      exact mul_nonneg (not_lt.mp fun h3 => hdel (Or.inl ⟨h1, h2, h3⟩))
        (sub_nonneg.mpr (EReal.coe_le_coe_iff.mp hyl))
  · rcases hf.1.eq_or_lt with h2 | h2
    · rw [h2] at hyl; rw [← h1] at hyu
      have : P.a i ⬝ᵥ y = P.a i ⬝ᵥ x :=
        le_antisymm (EReal.coe_le_coe_iff.mp hyu) (EReal.coe_le_coe_iff.mp hyl)
      rw [this, sub_self, mul_zero]
    · rw [← h1] at hyu
      exact mul_nonneg_of_nonpos_of_nonpos (not_lt.mp fun h3 => hdel (Or.inr ⟨h1, h2, h3⟩))
        (sub_nonpos.mpr (EReal.coe_le_coe_iff.mp hyu))

/-- **Without a candidate a positive sum means that the sides of the epoch have no common
point**, or more exactly none in which the working labels of `X` keep their values. This is no
statement about the original sides. -/
theorem infeasible_of_no_candidate {W : Finset ι} {x : κ → ℝ}
    (h : P.qp.Good ⟨W, ∅, x, false, none⟩) {μ : ι → ℝ} (hμ : P.qp.Mult x W μ)
    (hV : ∀ i ∈ W, i ∉ P.S → i ∉ P.Vu ∧ i ∉ P.Vl) (X : Set ι)
    (hW : ∀ j ∈ W, j ∉ X → ¬ (P.qp.model app).delOk ⟨W, ∅, x, false, none⟩ j)
    (hS : ∀ j ∈ P.S, j ∉ X → μ j = 0) (hpos : 0 < P.inf x) :
    ¬ ∃ y : κ → ℝ, (∀ i, P.lo i ≤ ((P.a i ⬝ᵥ y : ℝ) : EReal) ∧
      ((P.a i ⬝ᵥ y : ℝ) : EReal) ≤ P.up i) ∧ ∀ i ∈ W, i ∈ X → P.a i ⬝ᵥ y = P.a i ⬝ᵥ x := by
  rintro ⟨y, hy, hX⟩
  have h1 := min_of_no_candidate h hμ hV X hW hS
    ⟨fun i _ => (hy i).2, fun i _ => (hy i).1⟩ hX
  linarith [inf_nonpos (P := P) (fun i _ => (hy i).2) fun i _ => (hy i).1]

/-- **Widening is harmless for the verdict**: if every label may be priced, a positive sum without a
candidate means that the original sides `lo₀`, `up₀` have no common point, provided that every
interval of the epoch contains the original one. -/
theorem infeasible_of_widened {W : Finset ι} {x : κ → ℝ} (h : P.qp.Good ⟨W, ∅, x, false, none⟩)
    {μ : ι → ℝ} (hμ : P.qp.Mult x W μ) (hV : ∀ i ∈ W, i ∉ P.S → i ∉ P.Vu ∧ i ∉ P.Vl)
    (hW : ∀ j ∈ W, ¬ (P.qp.model app).delOk ⟨W, ∅, x, false, none⟩ j) (hS : ∀ j ∈ P.S, μ j = 0)
    (hpos : 0 < P.inf x) {lo₀ up₀ : ι → EReal} (hw : ∀ i, P.lo i ≤ lo₀ i ∧ up₀ i ≤ P.up i) :
    ¬ ∃ y : κ → ℝ, ∀ i, lo₀ i ≤ ((P.a i ⬝ᵥ y : ℝ) : EReal) ∧
      ((P.a i ⬝ᵥ y : ℝ) : EReal) ≤ up₀ i := fun ⟨y, hy⟩ =>
  infeasible_of_no_candidate h hμ hV ∅ (fun j hj _ => hW j hj) (fun j hj _ => hS j hj) hpos
    ⟨y, fun i => ⟨(hw i).1.trans (hy i).1, (hy i).2.trans (hw i).2⟩, fun _ _ h' => h'.elim⟩

/-- **The exact condition on the original sides.** `β j` is a value with `μ j * β j ≤ μ j * aⱼᵀy`
for every `y` within the original sides: the upper side if `μ j ≤ 0`, the lower side if `0 ≤ μ j`,
the right-hand side of an equality row. If the sum of the infeasibilities is larger than
`∑ μ j * (aⱼᵀx - β j)`, the original sides have no common point. A label that was widened outwards
and has a multiplier of the right sign makes the gap larger; a label that was tightened makes it
smaller. No other hypothesis: `x` need not be an optimum. -/
theorem infeasible_of_gap {W : Finset ι} {x : κ → ℝ} {μ : ι → ℝ} (hμ : P.qp.Mult x W μ)
    {lo₀ up₀ : ι → EReal} (hu : ∀ i ∈ P.Vu, up₀ i ≤ P.up i) (hl : ∀ i ∈ P.Vl, P.lo i ≤ lo₀ i)
    {β : ι → ℝ} (hβ : ∀ y : κ → ℝ, (∀ i, lo₀ i ≤ ((P.a i ⬝ᵥ y : ℝ) : EReal) ∧
      ((P.a i ⬝ᵥ y : ℝ) : EReal) ≤ up₀ i) → ∀ j ∈ W, μ j * β j ≤ μ j * (P.a j ⬝ᵥ y))
    (hgap : ∑ j ∈ W, μ j * (P.a j ⬝ᵥ x - β j) < P.inf x) :
    ¬ ∃ y : κ → ℝ, ∀ i, lo₀ i ≤ ((P.a i ⬝ᵥ y : ℝ) : EReal) ∧
      ((P.a i ⬝ᵥ y : ℝ) : EReal) ≤ up₀ i := by
  rintro ⟨y, hy⟩
  have h1 := inf_nonpos (P := P) (y := y) (fun i hi => (hy i).2.trans (hu i hi))
    fun i hi => (hl i hi).trans (hy i).1
  rw [inf_eq_add hμ y] at h1
  have h2 : ∑ i ∈ W, μ i * (P.a i ⬝ᵥ y - P.a i ⬝ᵥ x) + ∑ j ∈ W, μ j * (P.a j ⬝ᵥ x - β j) =
      ∑ j ∈ W, (μ j * (P.a j ⬝ᵥ y) - μ j * β j) := by
    rw [← Finset.sum_add_distrib]
    exact Finset.sum_congr rfl fun _ _ => by ring
  have h3 := Finset.sum_nonneg fun j hj => sub_nonneg.mpr (hβ y hy j hj)
  linarith

end End

/-! ### Three small examples, one variable each -/

section Examples

variable (app : MState (Fin 3) (Fin 1 → ℝ) → Fin 3 → Prop)
  (app₂ : MState (Fin 2) (Fin 1 → ℝ) → Fin 2 → Prop)

/-- Label 0: `x ≤ 0` with the allowance `9/10`. Label 1: `x ≤ -5`, violated. Label 2: `7/10 ≤ x`. -/
noncomputable def allow : P1 (Fin 1) (Fin 3) where
  a _ := 1
  lo := ![⊥, ⊥, ((7 / 10 : ℝ) : EReal)]
  up := ![((9 / 10 : ℝ) : EReal), ((-5 : ℝ) : EReal), ⊤]
  Vu := {1}
  Vl := ∅
  S := ∅
  τ := 0
  ordered i := by fin_cases i <;> simp
  disj := by simp
  up_fin i hi := by obtain rfl := Finset.mem_singleton.mp hi; simp
  lo_fin i hi := by simp at hi
  super_up i hi := by simp at hi
  super_lo i hi := by simp at hi

theorem one_dot (x : Fin 1 → ℝ) : (1 : Fin 1 → ℝ) ⬝ᵥ x = x 0 := by simp [dotProduct]

/-- **A label can become violated inside an epoch, and the sum rises.** "Violated" is tested with
the tolerance `1/2`. The working label 0 sits at its allowance `9/10`. It is priced, because label 1
is violated, and leaves the working set; the step ends at label 2, at `7/10`, before the breakpoint.
Now label 0 is not working and is beyond its original side 0 by `7/10 > 1/2`, so by the test it is a
new member, and the sum over both members is larger than the sum before the step. Class: RULE-LEVEL,
for a rule that gives an allowance larger than the tolerance of the test and applies the test again
after each step. In units of the row tolerance `δ`: allowance `0.9 δ`, test at `0.5 δ`, as after a
reset that sets the counter of the expanding tolerance back but does not move the point. -/
theorem entry_from_allowance :
    allow.qp.Good ⟨{0}, ∅, fun _ => 9 / 10, false, none⟩ ∧
      (allow.qp.model app).StepZ ⟨{0}, ∅, fun _ => 9 / 10, false, none⟩
        ⟨∅, ∅, fun _ => 7 / 10, false, some 2⟩ ∧
      0 ∉ allow.Vu ∧ 1 / 2 < allow.a 0 ⬝ᵥ (fun _ => 7 / 10) ∧
      allow.inf (fun _ => 9 / 10) <
        allow.inf (fun _ => 7 / 10) + (allow.a 0 ⬝ᵥ (fun _ => 7 / 10) - 0) := by
  have hg : allow.qp.Good ⟨{0}, ∅, fun _ => 9 / 10, false, none⟩ := by
    refine ⟨by simp, by simp, fun i => ?_, fun i hi => ?_, by simp, ?_, by simp⟩
    · fin_cases i <;> simp [QpData.act, qp, allow, one_dot] <;> norm_cast <;> norm_num
    · obtain rfl := Finset.mem_singleton.mp hi
      right; simp [QpData.act, qp, allow, one_dot]
    · simp [qp, allow]
  have hm : allow.qp.Mult (fun _ => 9 / 10) ({0} ∪ ∅) ![1, 0, 0] := by
    refine ⟨fun i hi => ?_, ?_⟩
    · fin_cases i <;> simp at hi ⊢
    · rw [qGrad_qp]; simp [cost, qp, allow, Fin.sum_univ_succ]
  have h := iteration (app := app) hg (by simp) (j := 0) (by simp)
    ⟨_, hm, Or.inr ⟨by simp [QpData.act, qp, allow, one_dot],
      by simp [QpData.act, qp, allow], by simp⟩⟩
    (p := fun _ => -1) (by simp) (by simp [cost, allow, one_dot]) (α := 1 / 5) (by norm_num)
    (fun i => by
      fin_cases i <;> simp [QpData.act, qp, allow, one_dot] <;> norm_cast <;> norm_num) (b := 2)
    (Or.inr ⟨by simp [QpData.act, qp, allow, one_dot]; norm_cast; norm_num,
      by simp [qp, allow, one_dot]⟩)
  have e1 : (fun _ => 9 / 10 : Fin 1 → ℝ) + (1 / 5 : ℝ) • (fun _ => -1) = fun _ => 7 / 10 := by
    funext i; simp; norm_num
  have e2 : ({0} : Finset (Fin 3)).erase 0 = ∅ := by simp
  rw [e1, e2] at h
  refine ⟨hg, h.1, by simp [allow], ?_, ?_⟩ <;> simp [inf, allow, one_dot] <;> norm_num

/-- Label 0: the equality `x = 0` with the allowance 1 above. Label 1: `x ≤ 1/2`, violated at 1. -/
noncomputable def heldEq : P1 (Fin 1) (Fin 2) where
  a _ := 1
  lo := ![0, ⊥]
  up := ![1, ((1 / 2 : ℝ) : EReal)]
  Vu := {1}
  Vl := ∅
  S := ∅
  τ := 0
  ordered i := by fin_cases i <;> simp
  disj := by simp
  up_fin i hi := by obtain rfl := Finset.mem_singleton.mp hi; simp
  lo_fin i hi := by simp at hi
  super_up i hi := by simp at hi
  super_lo i hi := by simp at hi

/-- **A label that is never priced: a positive sum without a candidate, on a feasible problem.** The
working label 0 is an equality row that sits at its allowance. It is not priced, and there is no
other nonbasic label. The sum is `1/2`, but `0` satisfies the equality and the bound. The machine
could delete label 0. The hypothesis on `X` in `infeasible_of_no_candidate` cannot be dropped.
Class: RULE-LEVEL, for the rule that equality rows are never priced; the start is assumed. -/
theorem never_priced_not_infeasible :
    heldEq.qp.Good ⟨{0}, ∅, fun _ => 1, false, none⟩ ∧
      (heldEq.qp.model app₂).delOk ⟨{0}, ∅, fun _ => 1, false, none⟩ 0 ∧
      heldEq.inf (fun _ => 1) = 1 / 2 ∧
      heldEq.a 0 ⬝ᵥ (fun _ => (0 : ℝ)) = 0 ∧ heldEq.a 1 ⬝ᵥ (fun _ => (0 : ℝ)) ≤ 1 / 2 := by
  have hm : heldEq.qp.Mult (fun _ => 1) ({0} ∪ ∅) ![1, 0] := by
    refine ⟨fun i hi => ?_, ?_⟩
    · fin_cases i <;> simp at hi ⊢
    · rw [qGrad_qp]; simp [cost, qp, heldEq]
  refine ⟨⟨by simp, by simp, fun i => ?_, fun i hi => ?_, by simp, ?_, by simp⟩,
    ⟨_, hm, Or.inr ⟨by simp [QpData.act, qp, heldEq, one_dot],
      by simp [QpData.act, qp, heldEq, one_dot], by simp⟩⟩, ?_, ?_, ?_⟩
  · fin_cases i <;> simp [QpData.act, qp, heldEq, one_dot]
    norm_cast; norm_num
  · obtain rfl := Finset.mem_singleton.mp hi
    right; simp [QpData.act, qp, heldEq, one_dot]
  · simp [qp, heldEq]
  · simp [inf, heldEq, one_dot]; norm_num
  · simp [heldEq]
  · simp [heldEq]

/-- Label 0: `x ≤ 1`, tightened to `x ≤ 0`. Label 1: `1/2 ≤ x`, violated at 0. -/
noncomputable def tight : P1 (Fin 1) (Fin 2) where
  a _ := 1
  lo := ![⊥, ((1 / 2 : ℝ) : EReal)]
  up := ![0, ⊤]
  Vu := ∅
  Vl := {1}
  S := ∅
  τ := 0
  ordered i := by fin_cases i <;> simp
  disj := by simp
  up_fin i hi := by simp at hi
  lo_fin i hi := by obtain rfl := Finset.mem_singleton.mp hi; simp
  super_up i hi := by simp at hi
  super_lo i hi := by simp at hi

/-- **A side that was tightened: a positive sum without a candidate, on a feasible problem.** Every
label may be priced and none is a candidate; the sum is `1/2`; but `1/2` satisfies `x ≤ 1` and
`1/2 ≤ x`. In `infeasible_of_widened` the hypothesis on the intervals cannot be dropped. Class:
RULE-LEVEL, for a rule that keeps a negative shift as the side of the epoch; the start is
assumed. If such a shift is much smaller than the tolerance of its own row, label 1 has to be a
bound without tolerance, or a row with a smaller tolerance or a larger coefficient. -/
theorem tightened_not_infeasible :
    tight.qp.Good ⟨{0}, ∅, fun _ => 0, false, none⟩ ∧
      ¬ (tight.qp.model app₂).delOk ⟨{0}, ∅, fun _ => 0, false, none⟩ 0 ∧
      tight.inf (fun _ => 0) = 1 / 2 ∧
      tight.a 0 ⬝ᵥ (fun _ => (1 / 2 : ℝ)) ≤ 1 ∧ 1 / 2 ≤ tight.a 1 ⬝ᵥ (fun _ => (1 / 2 : ℝ)) := by
  refine ⟨⟨by simp, by simp, fun i => ?_, fun i hi => ?_, by simp, ?_, by simp⟩, ?_, ?_, ?_, ?_⟩
  · fin_cases i <;> simp [QpData.act, qp, tight]
  · obtain rfl := Finset.mem_singleton.mp hi
    right; simp [QpData.act, qp, tight]
  · simp [qp, tight]
  · rintro ⟨μ, hμ, h⟩
    have h1 : μ 1 = 0 := hμ.1 1 (by simp)
    have h2 := congrFun hμ.2 0
    rw [qGrad_qp] at h2
    simp [cost, qp, tight, h1] at h2
    rcases h with ⟨h3, -, -⟩ | ⟨-, -, h3⟩
    · simp [QpData.act, qp, tight] at h3
    · linarith
  · simp [inf, tight]
  · simp [tight, one_dot]; norm_num
  · simp [tight, one_dot]

end Examples

end P1

end QpLink

end QpKernelProofs
